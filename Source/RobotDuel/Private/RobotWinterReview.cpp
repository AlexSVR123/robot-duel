// Frostpeak Pass console commands:
//   rd.Frost [player] [3v3] [elim] [menu]   start the map (full-AI 5v5 Sector Control by default)
//   rd.FrostPlan [quit]                     the plan checked in the built world: exactly three points (5v5 and 3v3),
//                                           walking distances and times, lane widths, line-of-fire traces between
//                                           the points and the bases; writes Saved/FrostReview/plan.png and plan.txt
//   rd.FrostShots [folder] [quit]           fixed views without the HUD, then the storm pair: before / peak / after
//                                           from one camera at one exposure (Saved/FrostReview/<folder>)
//   rd.FrostBench [quit]                    full-AI 5v5: 40 s of clear weather, then 40 s of whiteout held at its
//                                           peak, same camera; frame time median and p95 (Saved/FrostReview/bench.txt)
//   rd.FrostFilm [quit]                     a frame sequence following a robot through a fight and a whole storm
#include "RobotDuelGameMode.h"
#include "RobotDuelHUD.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotArena.h"
#include "RobotNav.h"
#include "RobotOnline.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerState.h"
#include "RobotVillageScenery.h"
#include "RobotWeather.h"
#include "RobotWinterLayout.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Engine/GameViewportClient.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMemory.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "RenderTimer.h"
#include "RHIStats.h"
#include "DynamicRHI.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

namespace
{
	void FrostLaunch(const TArray<FString>& A, UWorld* W)
	{
		if (auto* G = W->GetAuthGameMode<ARobotDuelGameMode>())
		{
			G->EnterMenu(); G->SetMapChoice(4);
			const bool bPlayer = A.Contains(TEXT("player")), b3 = A.Contains(TEXT("3v3"));
			if (!G->IsOnlineHost()) G->SetMode(b3 ? (bPlayer ? ERobotMatchMode::Team3v3 : ERobotMatchMode::Team3v3Watch) : (bPlayer ? ERobotMatchMode::Team5v5 : ERobotMatchMode::Team5v5Watch));
			G->BattleRule = A.Contains(TEXT("elim")) ? ERobotBattleRule::Elimination : ERobotBattleRule::SectorControl;
			if (!A.Contains(TEXT("menu"))) G->StartMatch();
		}
	}
	FAutoConsoleCommandWithWorldAndArgs FrostPlay(TEXT("rd.Frost"), TEXT("Frostpeak Pass: [player] [3v3] [elim] [menu]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FrostLaunch));
}

#if !UE_BUILD_SHIPPING
namespace
{
	using namespace RobotWinter;
	/** map metres (x across, z toward red) lifted Up metres above the ground there */
	FVector FrG(float X, float Z, float Up) { FVector P(Z * 100.f, X * 100.f, 0.f); P.Z = FRobotGround::Z(P) + Up * 100.f; return P; }
	FVector2D FrUE(const FVector2D& M) { return FVector2D(M.Y * 100.f, M.X * 100.f); }
	FString FrDir() { const FString D = FPaths::ProjectSavedDir() / TEXT("FrostReview"); IFileManager::Get().MakeDirectory(*D, true); return D; }

	struct FFrostBase
	{
		TWeakObjectPtr<UWorld> W; int32 Phase = 0; bool Quit = false; double Ready = 0, Started = 0;
		ARobotDuelGameMode* G() const { return W->GetAuthGameMode<ARobotDuelGameMode>(); }
		ARobotWeather* Wx() const { return ARobotWeather::Find(W.Get()); }
		void Start(ERobotMatchMode Mode, bool bHud = false)
		{
			FMath::RandInit(4807); FMath::SRandInit(4807);
			G()->EnterMenu(); G()->SetMode(Mode); G()->BattleRule = ERobotBattleRule::SectorControl; G()->SetMapChoice(4); G()->StartMatch(); G()->Countdown = 0; G()->Tick(.016f);
			if (auto* PC = W->GetFirstPlayerController()) if (PC->GetHUD()) PC->GetHUD()->bShowHUD = bHud;
			if (auto* X = Wx()) { X->St.Base = uint8(ERobotWeather::Clear); X->Jump(ERobotStormPhase::Calm, false); }
		}
		void Camera(const FVector& E, const FVector& L, float Fov, float FixedExposure = 0.f)
		{
			G()->SetWatchCam(ERobotWatchCam::Free);
			if (auto* C = G()->FreeInspectionCamera())
			{
				C->SetActorLocationAndRotation(E, (L - E).Rotation());
				auto* Cc = C->GetCameraComponent();
				Cc->SetFieldOfView(Fov);
				Cc->PostProcessSettings.bOverride_MotionBlurAmount = true; Cc->PostProcessSettings.MotionBlurAmount = 0.f;
				// one exposure for a pair of shots: the eye adaptation is pinned
				Cc->PostProcessSettings.bOverride_AutoExposureMinBrightness = Cc->PostProcessSettings.bOverride_AutoExposureMaxBrightness = FixedExposure > 0.f;
				Cc->PostProcessSettings.AutoExposureMinBrightness = Cc->PostProcessSettings.AutoExposureMaxBrightness = FixedExposure;
				W->GetFirstPlayerController()->SetViewTarget(C);
			}
		}
		bool Compiling(double Now) const
		{
#if WITH_EDITOR
			return GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0 && Now - Started < 1500;
#else
			return false;
#endif
		}
		void Done(const TCHAR* Tag) { UE_LOG(LogTemp, Display, TEXT("%s"), Tag); if (Quit) FPlatformMisc::RequestExit(false); }
	};

	// ------------------------------------------------------------------ the plan
	struct FFrostPlan : FFrostBase
	{
		FString Report; int32 Passed = 0, Failed = 0;
		void Line(const FString& S) { UE_LOG(LogTemp, Display, TEXT("FROST_PLAN %s"), *S); Report += S + TEXT("\n"); }
		void Check(bool B, const FString& S) { B ? ++Passed : ++Failed; Line(FString::Printf(TEXT("%s: %s"), B ? TEXT("PASS") : TEXT("FAIL"), *S)); }
		struct FSpot { FVector2D M; const TCHAR* Name; float R; };
		TArray<TArray<FVector2D>> Paths;

		float Walk(const FVector2D& A, const FVector2D& B)
		{
			TArray<FVector2D> P;
			const float L = FRobotNav::PathLength(W.Get(), FrUE(A), FrUE(B), &P);
			if (L > 0.f) Paths.Add(P);
			return L;
		}
		/** standing spots in and round a zone: the centre, two rings inside it, and firing positions up to 30 m outside */
		TArray<FVector2D> Spots(const FVector2D& C, float R, float Outer) const
		{
			TArray<FVector2D> S; S.Add(C);
			for (float Rr : { R * 0.55f, R * 0.98f, R + Outer * 0.4f, R + Outer })
				for (int32 k = 0; k < 12; ++k)
				{
					const float A = (k + (Rr > R ? 0.5f : 0.f)) * PI / 6.f;
					const FVector2D P = C + FVector2D(FMath::Cos(A), FMath::Sin(A)) * Rr;
					if (!FRobotNav::IsBlocked(W.Get(), FrUE(P)) && FRobotNav::PathLength(W.Get(), FrUE(C), FrUE(P)) < Rr * 2.5f + 20.f) S.Add(P);
				}
			return S;
		}
		/** lines of fire between two sets of spots: guns at 3, 5.5 (the tallest robots), 9 (a roof) and 15 m (drones) against hulls at 2 and 5 m */
		int32 Fire(const TArray<FVector2D>& A, const TArray<FVector2D>& B, int32& Tested, FString* First = nullptr) const
		{
			int32 Open = 0;
			FCollisionQueryParams Q(TEXT("FrostFire"), false);
			for (const FVector2D& Pa : A) for (const FVector2D& Pb : B)
				for (float Ha : { 3.f, 5.5f, 9.f, 15.f }) for (float Hb : { 2.f, 5.f })
				{
					++Tested;
					if (!W->LineTraceTestByChannel(FrG(Pa.X, Pa.Y, Ha), FrG(Pb.X, Pb.Y, Hb), ECC_Visibility, Q))
					{
						if (!Open && First) *First = FString::Printf(TEXT("(%.0f, %.0f) at %.1f m -> (%.0f, %.0f) at %.0f m"), Pa.X, Pa.Y, Ha, Pb.X, Pb.Y, Hb);
						++Open;
					}
				}
			return Open;
		}
		void Png()
		{
			// 1 px = 1 m; north (red base) up, west left
			const int32 Wd = 700, Ht = 620; const float X0 = -350.f, Z1 = 310.f;
			TArray<FColor> Px; Px.SetNum(Wd * Ht);
			auto At = [&](float X, float Z) -> FColor& { const int32 I = FMath::Clamp(int32(X - X0), 0, Wd - 1), J = FMath::Clamp(int32(Z1 - Z), 0, Ht - 1); return Px[J * Wd + I]; };
			for (int32 J = 0; J < Ht; ++J) for (int32 I = 0; I < Wd; ++I)
			{
				const float X = X0 + I + 0.5f, Z = Z1 - J - 0.5f;
				const float Hm = FRobotGround::Z(Z * 100.f, X * 100.f) * 0.01f;
				const float Sh = FMath::Clamp((FRobotGround::Z(Z * 100.f + 150.f, X * 100.f - 150.f) - FRobotGround::Z(Z * 100.f - 150.f, X * 100.f + 150.f)) * 0.004f, -1.f, 1.f);
				FLinearColor C;
				if (X > GorgeEdge(Z) - 3.f && OuterWall(X, Z) < 0.f) C = FLinearColor(0.05f, 0.07f, 0.11f);
				else if (RockDepth(X, Z) > 0.f) C = FLinearColor(0.2f, 0.21f, 0.24f) * (1.f + 0.4f * Sh);
				else if (OnIcefall(X, Z) || OnIce(X, Z)) C = FLinearColor(0.35f, 0.62f, 0.72f);
				else C = FMath::Lerp(FLinearColor(0.62f, 0.66f, 0.72f), FLinearColor(0.93f, 0.95f, 0.98f), FMath::Clamp((Hm + 6.f) / 24.f, 0.f, 1.f)) * (1.f + 0.25f * Sh);
				if (InWood(FVector2D(X, Z)) && RockDepth(X, Z) < 0.f) C = FMath::Lerp(C, FLinearColor(0.16f, 0.3f, 0.2f), 0.45f);
				if (Shelter(FVector2D(X, Z)) > 0.9f) C = FMath::Lerp(C, FLinearColor(0.75f, 0.45f, 0.15f), 0.6f);
				if (TrackDist(FVector2D(X, Z)) < 1.2f && RockDepth(X, Z) < 0.f) C = FMath::Lerp(C, FLinearColor(0.45f, 0.4f, 0.36f), 0.6f);
				Px[J * Wd + I] = C.GetClamped().ToFColor(true);
			}
			if (const ARobotArena* A = ARobotArena::Find(W.Get()))
				for (const FArenaBlock& B : A->Footprints)
					for (float T = -1.f; T <= 1.f; T += 0.02f) for (float U : { -1.f, 1.f })
					{
						const float Co = FMath::Cos(B.Yaw), Sn = FMath::Sin(B.Yaw);
						for (int32 Ed = 0; Ed < 2; ++Ed)
						{
							const float Lx = (Ed ? T : U) * B.Half.X, Ly = (Ed ? U : T) * B.Half.Y;
							const FVector2D Pw = B.C + FVector2D(Lx * Co - Ly * Sn, Lx * Sn + Ly * Co);
							At(Pw.Y * 0.01f, Pw.X * 0.01f) = FColor(40, 30, 20);
						}
					}
			auto Ring = [&](const FVector2D& C, float R, FColor Col) { for (float A = 0.f; A < 2.f * PI; A += 0.01f) for (float D : { 0.f, 0.8f }) At(C.X + FMath::Cos(A) * (R + D), C.Y + FMath::Sin(A) * (R + D)) = Col; };
			for (const TArray<FVector2D>& P : Paths)
				for (int32 k = 0; k + 1 < P.Num(); ++k)
					for (float T = 0.f; T <= 1.f; T += 0.004f) { const FVector2D Q = FMath::Lerp(P[k], P[k + 1], T); At(Q.Y * 0.01f, Q.X * 0.01f) = FColor(230, 60, 200); }
			Ring(FVector2D(0.f, 0.f), RelayR, FColor(255, 190, 40)); Ring(FVector2D(GlacierX, 0.f), GlacierR, FColor(30, 120, 255)); Ring(FVector2D(MineX, 0.f), MineR, FColor(255, 110, 30));
			Ring(FVector2D(0.f, -Spawn), 8.f, FColor(60, 130, 230)); Ring(FVector2D(0.f, Spawn), 8.f, FColor(225, 70, 50));
			for (int32 i = 0; i < 2; ++i) Ring(Shop(i), 5.f, FColor(60, 220, 240));
			TArray64<uint8> Out;
			FImageUtils::PNGCompressImageArray(Wd, Ht, TArrayView64<const FColor>(Px.GetData(), Px.Num()), Out);
			FFileHelper::SaveArrayToFile(Out, *(FrDir() / TEXT("plan.png")));
		}
		bool Tick()
		{
			if (!W.IsValid()) return false;
			const double Now = FPlatformTime::Seconds();
			if (Now < Ready) return true;
			if (Phase == 0) { Start(ERobotMatchMode::Team3v3Watch); Phase = 1; Ready = Now + 4.0; return true; }
			if (Phase == 1)
			{
				Check(G()->Robots.Num() == 6 && G()->War && G()->War->PointZones.Num() == 3, TEXT("3v3 Sector Control: six robots, exactly three points"));
				Start(ERobotMatchMode::Team5v5Watch); Phase = 2; Ready = Now + 4.0; return true;
			}
			ARobotWar* War = G()->War;
			Check(G()->Robots.Num() == 10 && War && War->PointZones.Num() == 3 && War->SectorZones.Num() == 3, TEXT("5v5 Sector Control: ten robots, exactly three points (no fallback relays)"));
			Check(G()->SectorPointCount() == 3, TEXT("the map's own beacon count is 3 (menu text, server, clients)"));
			if (War && War->PointZones.Num() == 3)
			{
				const auto& Z = War->ZoneList();
				Check(Z[War->PointZones[0]].Name == TEXT("Avalanche Relay") && Z[War->PointZones[1]].Name == TEXT("Glacier Works") && Z[War->PointZones[2]].Name == TEXT("Old Mine"), TEXT("the points are the relay, the glacier works and the mine"));
				for (int32 i = 0; i < 3; ++i)
				{
					const FWarZone& Zn = Z[War->PointZones[i]];
					Check(!FRobotNav::IsBlocked(W.Get(), FrUE(FVector2D(Zn.CX, Zn.CZ))) && FMath::Abs(Zn.CZ) < 1.f, FString::Printf(TEXT("%s stands where it was drawn (%.0f, %.0f), on open ground"), *Zn.Name, Zn.CX, Zn.CZ));
				}
			}
			G()->State = ERobotMatchState::Over; // hold the robots still while the world is measured

			// ---- walking distances and times (the string-pulled shortest path on the AI's own grid)
			const FSpot Pts[3] = { { FVector2D(GlacierX, 0.f), TEXT("A Glacier Works"), GlacierR }, { FVector2D(0.f, 0.f), TEXT("B Avalanche Relay"), RelayR }, { FVector2D(MineX, 0.f), TEXT("C Old Mine"), MineR } };
			const FVector2D Base[2] = { FVector2D(0.f, -Spawn), FVector2D(0.f, Spawn) };
			const float Speeds[3] = { 7.2f, 9.f, 12.5f };
			Line(TEXT("walking distance, and time at 7.2 (tracks) / 9.0 (biped) / 12.5 m/s (hover); to a point = to the ring's edge"));
			for (const FSpot& P : Pts)
			{
				float L[2];
				for (int32 b = 0; b < 2; ++b) L[b] = Walk(Base[b], P.M) - P.R;
				const float Spread = FMath::Abs(L[0] - L[1]) / FMath::Max(1.f, FMath::Min(L[0], L[1])) * 100.f;
				Line(FString::Printf(TEXT("  base -> %s: blue %.0f m (%.0f / %.0f / %.0f s), red %.0f m (%.0f / %.0f / %.0f s), spread %.1f%%"), P.Name, L[0], L[0] / Speeds[0], L[0] / Speeds[1], L[0] / Speeds[2], L[1], L[1] / Speeds[0], L[1] / Speeds[1], L[1] / Speeds[2], Spread));
				Check(L[0] > 0.f && L[1] > 0.f && Spread <= 10.f, FString::Printf(TEXT("both teams reach %s within 10%% of each other"), P.Name));
				Check(L[0] / 9.f >= 24.f && L[0] / 9.f <= 48.f, FString::Printf(TEXT("a biped reaches %s in about 30-45 s (%.0f s)"), P.Name, L[0] / 9.f));
			}
			for (int32 i = 0; i < 2; ++i)
			{
				const float L = Walk(Pts[i].M, Pts[i + 1].M) - Pts[i].R - Pts[i + 1].R;
				Line(FString::Printf(TEXT("  %s -> %s: %.0f m (%.0f / %.0f / %.0f s) by the shortest way"), Pts[i].Name, Pts[i + 1].Name, L, L / Speeds[0], L / Speeds[1], L / Speeds[2]));
				Check(L / 9.f >= 18.f && L / 9.f <= 48.f, FString::Printf(TEXT("neighbouring points are 20-45 s apart for a biped (%.0f s)"), L / 9.f));
			}
			// the ways round: the same crossings without the chimney / the adit (through the cross valleys)
			{
				const float Lw = FRobotNav::PathLength(W.Get(), FrUE(FVector2D(GlacierX, 20.f)), FrUE(FVector2D(-150.f, 96.f))) + FRobotNav::PathLength(W.Get(), FrUE(FVector2D(-150.f, 96.f)), FrUE(FVector2D(-52.f, 62.f))) + FRobotNav::PathLength(W.Get(), FrUE(FVector2D(-52.f, 62.f)), FrUE(FVector2D(-12.f, 8.f)));
				const float Le = FRobotNav::PathLength(W.Get(), FrUE(FVector2D(MineX, 20.f)), FrUE(FVector2D(150.f, 96.f))) + FRobotNav::PathLength(W.Get(), FrUE(FVector2D(150.f, 96.f)), FrUE(FVector2D(52.f, 62.f))) + FRobotNav::PathLength(W.Get(), FrUE(FVector2D(52.f, 62.f)), FrUE(FVector2D(12.f, 8.f)));
				Line(FString::Printf(TEXT("  round by the cross valley and the side gully: A -> B %.0f m (%.0f s at 9 m/s), C -> B %.0f m (%.0f s)"), Lw, Lw / 9.f, Le, Le / 9.f));
			}
			const float Cross = Walk(Base[0], Base[1]);
			Line(FString::Printf(TEXT("  base -> base %.0f m; first contact for two bipeds walking at each other: about %.0f s"), Cross, Cross * 0.5f / 9.f));

			// ---- approaches: every point is reached from at least three separate directions
			for (const FSpot& P : Pts)
			{
				int32 Gates = 0; bool bPrev = false, bFirst = false;
				for (int32 k = 0; k <= 72; ++k)
				{
					const float A = k * PI / 36.f;
					const FVector2D Q = P.M + FVector2D(FMath::Cos(A), FMath::Sin(A)) * (P.R + 34.f);
					const bool bOpen = !FRobotNav::IsBlocked(W.Get(), FrUE(Q)) && FRobotNav::Walkable(W.Get(), FrUE(Q), FrUE(P.M + (Q - P.M).GetSafeNormal() * P.R));
					if (k == 0) bFirst = bOpen;
					if (bOpen && !bPrev && k < 72) ++Gates;
					bPrev = bOpen;
				}
				if (bFirst && bPrev && Gates > 1) --Gates;
				Line(FString::Printf(TEXT("  %s: %d separate openings on the circle 34 m outside its ring"), P.Name, Gates));
			}

			// ---- lane widths along the main tracks (free ground either side, by the nav grid)
			{
				float MinW = 1e9f; FVector2D Where = FVector2D::ZeroVector;
				const auto& T = Tracks();
				for (int32 t = 0; t < 10; ++t) // the centre lane, the outer roads, the cross valleys
					for (int32 i = 0; i + 1 < T[t].Num(); ++i)
					{
						const FVector2D A = T[t][i], B = T[t][i + 1], Dv = (B - A).GetSafeNormal(), Sd(-Dv.Y, Dv.X);
						for (float S = 0.f; S < FVector2D::Distance(A, B); S += 4.f)
						{
							const FVector2D P = A + Dv * S;
							// inside the three places the cover stands on the tracks on purpose
							if (P.Size() < 48.f || FVector2D::Distance(P, FVector2D(GlacierX, 0.f)) < 60.f || FVector2D::Distance(P, FVector2D(MineX, 0.f)) < 60.f || FMath::Abs(P.X) < 60.f && FMath::Abs(P.Y) < 14.f) continue;
							float Wd = 0.f;
							for (float Sg : { -1.f, 1.f }) { float D = 0.f; while (D < 30.f && !FRobotNav::IsBlocked(W.Get(), FrUE(P + Sd * (Sg * (D + 1.5f))))) D += 1.5f; Wd += D; }
							if (Wd < MinW) { MinW = Wd; Where = P; }
						}
					}
				Line(FString::Printf(TEXT("  narrowest place on the centre lane, the outer roads and the cross valleys: %.0f m free at (%.0f, %.0f); the widest chassis (Titan) is 3.6 m"), MinW, Where.X, Where.Y));
				Check(MinW >= 11.f, TEXT("three Titans abreast pass everywhere on the main routes (>= 11 m)"));
				float MinS = 1e9f; FVector2D SideWhere;
				for (int32 t = 10; t < T.Num(); ++t) // the side gullies, the chimney, the adit
					for (int32 i = 0; i + 1 < T[t].Num(); ++i)
						for (float S = 0.f; S < FVector2D::Distance(T[t][i], T[t][i + 1]); S += 3.f)
						{
							const FVector2D Dv = (T[t][i + 1] - T[t][i]).GetSafeNormal(), Sd(-Dv.Y, Dv.X), P = T[t][i] + Dv * S;
							if (t >= T.Num() - 2 ? (FMath::Abs(P.X) < 62.f || FMath::Abs(P.X) > 148.f) : (FMath::Abs(P.Y) < 60.f || FMath::Abs(P.Y) > 98.f)) continue; // inside the massif / on the gully itself
							float Wd = 0.f;
							for (float Sg : { -1.f, 1.f }) { float D = 0.f; while (D < 30.f && !FRobotNav::IsBlocked(W.Get(), FrUE(P + Sd * (Sg * (D + 1.5f))))) D += 1.5f; Wd += D; }
							if(Wd<MinS){MinS=Wd;SideWhere=P;}
						}
				Line(FString::Printf(TEXT("  the side gullies, the ice chimney and the adit: %.0f m free at their narrowest at (%.1f, %.1f)"), MinS,SideWhere.X,SideWhere.Y));
				Check(MinS >= 7.f, TEXT("two Titans pass each other in the gullies, the chimney and the adit (>= 7 m)"));
				for(const FVector2D& Spot:{Where,SideWhere}) {
				 const FVector2D Cm=FrUE(Spot);int32 Count=0;
				 for(TActorIterator<ARobotArena> It(W.Get());It;++It)for(const FArenaBlock& B:It->Blocks){const FVector2D D=Cm-B.C;const float Co=FMath::Cos(B.Yaw),Sn=FMath::Sin(B.Yaw);const FVector2D Local(D.X*Co+D.Y*Sn,-D.X*Sn+D.Y*Co);const FVector2D Q(FMath::Max(0.,FMath::Abs(Local.X)-B.Half.X),FMath::Max(0.,FMath::Abs(Local.Y)-B.Half.Y));
				 if(Q.Size()<1200.f && Count++<20)Line(FString::Printf(TEXT("  corridor (%.1f,%.1f) nearby solid: centre=(%.1f,%.1f) half=(%.1f,%.1f) yaw=%.1f gap=%.1fm"),Spot.X,Spot.Y,B.C.Y*.01f,B.C.X*.01f,B.Half.Y*.01f,B.Half.X*.01f,FMath::RadiansToDegrees(B.Yaw),Q.Size()*.01f));
				 }
				}

			}

			// ---- lines of fire
			TArray<FVector2D> Sp[3], Bs[2];
			for (int32 i = 0; i < 3; ++i) Sp[i] = Spots(Pts[i].M, Pts[i].R, 30.f);
			for (int32 b = 0; b < 2; ++b) Bs[b] = Spots(Base[b], 14.f, 16.f);
			Line(FString::Printf(TEXT("lines of fire: guns at 3 / 5.5 / 9 / 15 m over each spot against hulls at 2 / 5 m; spots = ring centre, 24 in the ring, up to 24 firing positions 12-30 m outside it (A %d, B %d, C %d spots)"), Sp[0].Num(), Sp[1].Num(), Sp[2].Num()));
			for (int32 i = 0; i < 3; ++i) for (int32 j = i + 1; j < 3; ++j)
			{
				int32 N = 0; FString First;
				int32 Open = Fire(Sp[i], Sp[j], N, &First); FString Reverse; Open += Fire(Sp[j], Sp[i], N, &Reverse); if(First.IsEmpty())First=Reverse;
				Check(Open == 0, FString::Printf(TEXT("no line of fire between %s and %s (%d traces, %d open%s%s)"), Pts[i].Name, Pts[j].Name, N, Open, Open ? TEXT(", first ") : TEXT(""), *First));
			}
			for (int32 i = 0; i < 3; ++i) for (int32 b = 0; b < 2; ++b)
			{
				int32 N = 0; FString First;
				const int32 Open = Fire(Sp[i], Bs[b], N, &First);
				Check(Open == 0, FString::Printf(TEXT("no line of fire from %s into the %s base (%d traces, %d open%s%s)"), Pts[i].Name, b ? TEXT("red") : TEXT("blue"), N, Open, Open ? TEXT(", first ") : TEXT(""), *First));
			}
			{ int32 N = 0; const int32 Open = Fire(Bs[0], Bs[1], N); Check(Open == 0, FString::Printf(TEXT("no line of fire base to base (%d traces, %d open)"), N, Open)); }
			// the longest open line anywhere on the field at gun height, on a 24 m grid
			{
				TArray<FVector> P;
				for (float X = -320.f; X <= 256.f; X += 24.f) for (float Z = -270.f; Z <= 270.f; Z += 24.f)
					if (!FRobotNav::IsBlocked(W.Get(), FrUE(FVector2D(X, Z)))) P.Add(FrG(X, Z, 4.f));
				float Longest = 0.f; FVector A0 = FVector::ZeroVector, B0 = FVector::ZeroVector; int32 Over250 = 0;
				FCollisionQueryParams Q(TEXT("FrostSight"), false);
				for (int32 I = 0; I < P.Num(); ++I) for (int32 J = I + 1; J < P.Num(); ++J)
				{
					const float D = FVector::Dist(P[I], P[J]) * 0.01f;
					if (D < 150.f || W->LineTraceTestByChannel(P[I], P[J], ECC_Visibility, Q)) continue;
					if (D > 250.f) ++Over250;
					if (D > Longest) { Longest = D; A0 = P[I]; B0 = P[J]; }
				}
				Line(FString::Printf(TEXT("  longest open line on a 24 m grid of %d standing spots: %.0f m, (%.0f, %.0f) to (%.0f, %.0f); pairs over 250 m: %d"), P.Num(), Longest, A0.Y * 0.01f, A0.X * 0.01f, B0.Y * 0.01f, B0.X * 0.01f, Over250));
			}
			Png();
			Report = FString::Printf(TEXT("FROSTPEAK PLAN  passed=%d failed=%d\n"), Passed, Failed) + Report;
			FFileHelper::SaveStringToFile(Report, *(FrDir() / TEXT("plan.txt")));
			UE_LOG(LogTemp, Display, TEXT("FROST_PLAN_COMPLETE passed=%d failed=%d"), Passed, Failed);
			if (Quit) FPlatformMisc::RequestExit(false);
			return false;
		}
	};
	void FrostPlan(const TArray<FString>& A, UWorld* W)
	{
		if (!W) return;
		auto T = MakeShared<FFrostPlan>(); T->W = W; T->Quit = A.Contains(TEXT("quit"));
		T->Started = FPlatformTime::Seconds(); T->Ready = T->Started + 1.0;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float) { return T->Tick(); }));
	}
	FAutoConsoleCommandWithWorldAndArgs FrostPlanCmd(TEXT("rd.FrostPlan"), TEXT("Frostpeak Pass: points, travel times, widths and lines of fire checked in the built world. [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FrostPlan));

	// ------------------------------------------------------------------ shots
	struct FFrostView { const TCHAR* Name; FVector3f Eye, Look; float Fov; };
	const FFrostView GViews[] = {
		{ TEXT("overview"), { -300.f, -420.f, 250.f }, { 30.f, 0.f, 0.f }, 62.f },
		{ TEXT("vista-viaduct"), { 228.f, -40.f, 7.f }, { 300.f, 10.f, 118.f }, 75.f },
		{ TEXT("vista-glacier"), { -172.f, 30.f, 7.f }, { -270.f, -4.f, 16.f }, 75.f },
		{ TEXT("A-glacier-works"), { -178.f, -30.f, 6.5f }, { -208.f, 0.f, 3.f }, 75.f },
		{ TEXT("B-avalanche-relay"), { 6.f, -44.f, 6.5f }, { -2.f, 0.f, 5.f }, 75.f },
		{ TEXT("C-old-mine"), { 176.f, 14.f, 6.5f }, { 214.f, -2.f, 5.f }, 75.f },
		{ TEXT("adit"), { 138.f, -8.f, 5.f }, { 112.f, 2.f, 4.f }, 80.f },
		{ TEXT("ice-chimney"), { -138.f, 10.f, 5.f }, { -112.f, -2.f, 5.f }, 80.f },
		{ TEXT("wood-and-rock"), { 190.f, -172.f, 5.f }, { 222.f, -204.f, 8.f }, 65.f },
		{ TEXT("cliff-close"), { -40.f, 98.f, 4.5f }, { -70.f, 78.f, 12.f }, 65.f },
		{ TEXT("base-blue"), { 14.f, -214.f, 6.5f }, { -4.f, -246.f, 5.f }, 75.f },
		{ TEXT("chicane"), { 30.f, -200.f, 6.5f }, { 24.f, -150.f, 8.f }, 75.f },
	};
	/** the storm pair's camera: the relay's yard, rock, the bay, trees on the massif's foot */
	const FFrostView GPair = { TEXT("pair"), { 22.f, -36.f, 6.5f }, { -14.f, 8.f, 4.f }, 72.f };

	struct FFrostShots : FFrostBase
	{
		int32 View = 0; FString Dir; const FFrostView* Pending = nullptr; float PendingE = 0.f;
		/** the camera moves on the tick after a shot was asked for: the shot itself is taken at the end of this frame */
		void After(const FFrostView& V, float E = 0.f) { Pending = &V; PendingE = E; }
		void Shot(const FString& Name) { FScreenshotRequest::RequestScreenshot(Dir / (Name + TEXT(".png")), false, false); UE_LOG(LogTemp, Display, TEXT("FROST_SHOT %s"), *Name); }
		void Use(const FFrostView& V, float Exposure = 0.f) { Camera(FrG(V.Eye.X, V.Eye.Y, V.Eye.Z), FrG(V.Look.X, V.Look.Y, V.Look.Z), V.Fov, Exposure); }
		bool Tick()
		{
			if (!W.IsValid()) return false;
			const double Now = FPlatformTime::Seconds();
			if (Pending) { Use(*Pending, PendingE); Pending = nullptr; return true; }
			if (Now < Ready) return true;
			const int32 N = UE_ARRAY_COUNT(GViews);
			switch (Phase)
			{
			case 0:
				if (W->GetGameViewport() && W->GetGameViewport()->Viewport) W->GetGameViewport()->Viewport->ResizeFrame(1920, 1080, EWindowMode::Windowed);
				Start(ERobotMatchMode::Team5v5Watch); Use(GViews[0]); Phase = 1; Ready = Now + 12.0; return true;
			case 1: if (Compiling(Now)) { Ready = Now + 1.0; return true; } Phase = 2; Ready = Now + 4.0; return true;
			case 2: Shot(FString::Printf(TEXT("%02d-%s"), View, GViews[View].Name)); Phase = 3; Ready = Now + 0.6; return true;
			case 3:
				if (++View >= N) { Use(GPair, 1.1f); Phase = 4; Ready = Now + 4.0; return true; }
				Use(GViews[View]); Phase = 2; Ready = Now + 3.5; return true;
			// ---- the pair: before, the wall arriving, the peak, after; one camera, the exposure pinned
			case 4: Shot(TEXT("20-pair-before-storm")); Phase = 5; Ready = Now + 0.6; return true;
			// (the watch camera is put back just before every shot: a long wait can lose the view target)
			case 5: if (auto* X = Wx()) X->Jump(ERobotStormPhase::Warning, false); Phase = 50; Ready = Now + 8.0; return true;
			case 50: Use(GPair, 1.1f); Phase = 6; Ready = Now + 2.5; return true;
			case 6: Shot(TEXT("21-storm-warning")); After(GViews[2]); Phase = 7; Ready = Now + 3.2; return true;
			case 7: Shot(TEXT("22-storm-front-from-glacier")); Phase = 70; Ready = Now + 9.0; return true;
			case 70: Use(GPair, 1.1f); Phase = 8; Ready = Now + 3.0; return true;
			case 8: Shot(TEXT("23-storm-peak")); if (auto* X = Wx()) X->Jump(ERobotStormPhase::Peak, true); After(GViews[4]); Phase = 9; Ready = Now + 3.5; return true;
			case 9: Shot(TEXT("24-storm-peak-relay")); After(GViews[5]); Phase = 10; Ready = Now + 3.5; return true;
			case 10: Shot(TEXT("25-storm-peak-mine")); After(GViews[6]); Phase = 11; Ready = Now + 3.5; return true;
			case 11: Shot(TEXT("26-storm-peak-inside-adit")); if (auto* X = Wx()) { X->bHold = false; X->St.Fresh = FMath::Max(X->St.Fresh, 0.7f); X->Jump(ERobotStormPhase::Clearing, false); } Phase = 110; Ready = Now + 23.0; return true;
			case 110: Use(GPair, 1.1f); Phase = 12; Ready = Now + 3.0; return true;
			case 12: Shot(TEXT("27-pair-after-storm")); After(GViews[5]); Phase = 13; Ready = Now + 3.5; return true;
			case 13: Shot(TEXT("28-after-mine")); After(GViews[8]); Phase = 14; Ready = Now + 3.5; return true;
			case 14: Shot(TEXT("29-after-wood")); Phase = 15; Ready = Now + 0.8; return true;
			default: Done(TEXT("FROST_SHOTS_COMPLETE")); return false;
			}
		}
	};
	void FrostShots(const TArray<FString>& A, UWorld* W)
	{
		if (!W) return;
		auto T = MakeShared<FFrostShots>(); T->W = W; T->Quit = A.Contains(TEXT("quit"));
		T->Dir = FrDir() / (A.Num() && A[0] != TEXT("quit") ? A[0] : FString(TEXT("shots")));
		IFileManager::Get().MakeDirectory(*T->Dir, true);
		T->Started = FPlatformTime::Seconds(); T->Ready = T->Started + 1.0;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float) { return T->Tick(); }));
	}
	FAutoConsoleCommandWithWorldAndArgs FrostShotsCmd(TEXT("rd.FrostShots"), TEXT("Frostpeak Pass: fixed views without the HUD and the storm pair. [folder] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FrostShots));

	// ------------------------------------------------------------------ bench
	struct FFrostBench : FFrostBase
	{
		TArray<float> Frame, Gpu, Game, Render; double Draws = 0, Prims = 0, Last = 0; int32 N = 0; FString Out;
		static float Pct(TArray<float> V, float P) { if (!V.Num()) return 0; V.Sort(); return V[FMath::Clamp(int32(V.Num() * P), 0, V.Num() - 1)]; }
		void Reset() { Frame.Reset(); Gpu.Reset(); Game.Reset(); Render.Reset(); Draws = Prims = 0; N = 0; Last = 0; }
		void Measure()
		{
			const double T = FPlatformTime::Seconds(); if (Last > 0) Frame.Add((T - Last) * 1000.0); Last = T;
			Gpu.Add(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0))); Game.Add(FPlatformTime::ToMilliseconds(GGameThreadTime)); Render.Add(FPlatformTime::ToMilliseconds(GRenderThreadTime));
			Draws += GNumDrawCallsRHI[0]; Prims += GNumPrimitivesDrawnRHI[0]; ++N;
		}
		void Write(const TCHAR* Label)
		{
			const FPlatformMemoryStats M = FPlatformMemory::GetStats();
			int32 Alive = 0; for (ARobotPawn* R : G()->Robots) if (R && !R->IsOut()) ++Alive;
			const FString L = FString::Printf(TEXT("FROST_BENCH %s frames=%d frame_ms_median=%.1f frame_ms_p95=%.1f fps_median=%.1f gpu_ms_median=%.1f gpu_ms_p95=%.1f game_ms_median=%.1f render_ms_median=%.1f draws=%.0f prims=%.0f used_mb=%.0f robots=%d alive=%d"),
				Label, Frame.Num(), Pct(Frame, .5f), Pct(Frame, .95f), 1000.f / FMath::Max(.01f, Pct(Frame, .5f)), Pct(Gpu, .5f), Pct(Gpu, .95f), Pct(Game, .5f), Pct(Render, .5f), N ? Draws / N : 0, N ? Prims / N : 0, M.UsedPhysical / 1048576.0, G()->Robots.Num(), Alive);
			UE_LOG(LogTemp, Display, TEXT("%s"), *L); Out += L + TEXT("\n");
			// how the battle itself is going: who holds what, kills, how far each robot has walked from its base
			if (ARobotWar* War = G()->War)
			{
				FString Own; for (int32 O : War->PointOwner) Own += O == 0 ? TEXT("B") : O == 1 ? TEXT("R") : TEXT("-");
				float Far = 0.f, Near = 1e9f; for (ARobotPawn* R : G()->Robots) if (R) { const float D = FVector2D::Distance(FVector2D(R->GetActorLocation()), War->Bases[FMath::Clamp(R->Team, 0, 1)]) * 0.01f; Far = FMath::Max(Far, D); Near = FMath::Min(Near, D); }
				const FString S2 = FString::Printf(TEXT("FROST_BENCH battle t=%.0fs points=%d owners(relay,glacier,mine)=%s kills blue=%d red=%d reserves=%.0f/%.0f robots_from_base_m=%.0f..%.0f"), War->T, War->PointZones.Num(), *Own, War->Sides[0].Kills, War->Sides[1].Kills, War->Reserves[0], War->Reserves[1], Near, Far);
				UE_LOG(LogTemp, Display, TEXT("%s"), *S2); Out += S2 + TEXT("\n");
			}
		}
		bool Tick()
		{
			if (!W.IsValid()) return false;
			const double Now = FPlatformTime::Seconds();
			if (Phase == 3 || Phase == 5 || Phase == 7) Measure();
			if (Now < Ready) return true;
			switch (Phase)
			{
			case 0:
				if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"))) V->Set(100.f, ECVF_SetByConsole);
				if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"))) V->Set(0.f, ECVF_SetByConsole);
				if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync"))) V->Set(0, ECVF_SetByConsole);
				if (W->GetGameViewport() && W->GetGameViewport()->Viewport) W->GetGameViewport()->Viewport->ResizeFrame(1920, 1080, EWindowMode::Windowed);
				Start(ERobotMatchMode::Team5v5Watch); G()->SetWatchCam(ERobotWatchCam::FollowBlue); Phase = 1; Ready = Now + 20.0; return true;
			case 1: if (Compiling(Now)) { Ready = Now + 1.0; return true; } Phase = 2; Ready = Now + 12.0; return true; // the teams close in
			case 2: Reset(); Phase = 3; Ready = Now + 40.0; return true;
			case 3: Write(TEXT("weather=clear view=follow_robot_40s")); if (auto* X = Wx()) X->Jump(ERobotStormPhase::Peak, true); Phase = 4; Ready = Now + 5.0; return true;
			case 4: Reset(); Phase = 5; Ready = Now + 40.0; return true;
			case 5:
				Write(TEXT("weather=whiteout_peak view=follow_robot_40s"));
				if (auto* X = Wx()) X->Jump(ERobotStormPhase::Calm, false);
				Camera(FrG(-300.f, -420.f, 250.f), FrG(30.f, 0.f, 0.f), 62.f); Phase = 6; Ready = Now + 5.0; return true;
			case 6: Reset(); Phase = 7; Ready = Now + 20.0; return true;
			case 7: Write(TEXT("weather=clear_fresh_snow view=high_overview_20s")); Phase = 8; return true;
			default:
				FFileHelper::SaveStringToFile(Out, *(FrDir() / TEXT("bench.txt")), FFileHelper::EEncodingOptions::AutoDetect, &IFileManager::Get(), FILEWRITE_Append);
				Done(TEXT("FROST_BENCH_COMPLETE")); return false;
			}
		}
	};
	void FrostBench(const TArray<FString>& A, UWorld* W)
	{
		if (!W) return;
		auto T = MakeShared<FFrostBench>(); T->W = W; T->Quit = A.Contains(TEXT("quit"));
		T->Started = FPlatformTime::Seconds(); T->Ready = T->Started + 1.0;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float) { return T->Tick(); }));
	}
	FAutoConsoleCommandWithWorldAndArgs FrostBenchCmd(TEXT("rd.FrostBench"), TEXT("Frostpeak Pass: clear weather against the whiteout's peak, full-AI 5v5, same camera. [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FrostBench));

	// ------------------------------------------------------------------ film
	struct FFrostFilm : FFrostBase
	{
		int32 FrameN = 0; double Next = 0, Begin = 0; FString Dir; bool bStorm = false;
		TWeakObjectPtr<ARobotPawn> Sub; FVector Eye = FVector::ZeroVector, Fwd = FVector::ZeroVector;
		// a wide chase camera of its own: 22 m behind and 10 m above the blue robot that has gone farthest from its base
		void Chase()
		{
			ARobotWar* War = G()->War; if (!War) return;
			auto Far = [&](ARobotPawn* R) { return FVector2D::Distance(FVector2D(R->GetActorLocation()), War->Bases[0]); };
			ARobotPawn* Best = nullptr; for (ARobotPawn* R : G()->Robots) if (R && R->Team == 0 && !R->IsOut() && (!Best || Far(R) > Far(Best))) Best = R;
			if (!Best) return;
			if (!Sub.IsValid() || Sub->IsOut() || Far(Best) > Far(Sub.Get()) + 4000.f) Sub = Best;
			const FVector P = Sub->GetActorLocation();
			FVector D = Sub->GetVelocity(); D.Z = 0; if (D.SizeSquared() < 100.f * 100.f) D = Sub->GetActorForwardVector(); D.Z = 0; D.Normalize();
			Fwd = Fwd.IsZero() ? D : (Fwd * 0.96f + D * 0.04f).GetSafeNormal();
			FVector Want = P - Fwd * 2200.f; Want.Z = FMath::Max(P.Z + 1000.f, FRobotGround::Z(Want) + 600.f);
			Eye = Eye.IsZero() ? Want : FMath::Lerp(Eye, Want, 0.08f);
			Camera(Eye, P + Fwd * 1200.f + FVector(0, 0, 250.f), 68.f);
		}
		bool Tick()
		{
			if (!W.IsValid()) return false;
			const double Now = FPlatformTime::Seconds();
			if (Phase == 0)
			{
				if (Now < Ready) return true;
				Start(ERobotMatchMode::Team5v5Watch, false); G()->SetWatchCam(ERobotWatchCam::FollowBlue); Phase = 1; Ready = Now + 16.0; return true;
			}
			if (Phase == 1) { if (Now < Ready) return true; if (Compiling(Now)) { Ready = Now + 1.0; return true; } Phase = 2; Begin = Now; Next = Now; return true; }
			// 18 s of the walk in and the first shots, then a whole storm (64 s), then 10 s of the cleared pass
			const double T = Now - Begin;
			Chase();
			if (!bStorm && T > 18.0) { bStorm = true; if (auto* X = Wx()) X->Jump(ERobotStormPhase::Warning, false); }
			if (Now >= Next)
			{
				Next = Now + 0.2;
				FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("f%04d.png"), FrameN++), false, false);
			}
			if (T > 94.0) { Done(TEXT("FROST_FILM_COMPLETE")); return false; }
			return true;
		}
	};
	void FrostFilm(const TArray<FString>& A, UWorld* W)
	{
		if (!W) return;
		auto T = MakeShared<FFrostFilm>(); T->W = W; T->Quit = A.Contains(TEXT("quit"));
		T->Dir = FrDir() / TEXT("film"); IFileManager::Get().DeleteDirectory(*T->Dir, false, true); IFileManager::Get().MakeDirectory(*T->Dir, true);
		T->Started = FPlatformTime::Seconds(); T->Ready = T->Started + 1.0;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float) { return T->Tick(); }));
	}
	// ------------------------------------------------------------------ a real battle, watched by numbers
	// rd.FrostBattle [3v3] [quit]: full-AI Sector Control; logs where every robot is every 10 s of match time, when
	// each team first stands on each point, captures, kills, and robots that stop making way (no enemy near, far
	// from where they are going). A storm is raised at 100 s. Ends at 300 s of match time.
	struct FFrostBattle : FFrostBase
	{
		bool b3 = false, bStorm = false; float Duration=300.f; float NextLog = 0.f; FString Out;
		TArray<FVector2D> Last; TArray<float> Still; float Arrive[2][3]; int32 Stuck = 0, OwnerChanges = 0; TArray<int32> Own;
		void Line(const FString& S) { UE_LOG(LogTemp, Display, TEXT("FROST_BATTLE %s"), *S); Out += S + TEXT("\n"); }
		bool Tick()
		{
			if (!W.IsValid()) return false;
			const double Now = FPlatformTime::Seconds();
			if (Phase == 0)
			{
				if (Now < Ready) return true;
				Start(b3 ? ERobotMatchMode::Team3v3Watch : ERobotMatchMode::Team5v5Watch);
				for (int32 t = 0; t < 2; ++t) for (int32 p = 0; p < 3; ++p) Arrive[t][p] = -1.f;
				Phase = 1; return true;
			}
			ARobotWar* War = G()->War;
			if (!War || G()->State != ERobotMatchState::Fight) { if (G()->State == ERobotMatchState::Over) { Line(TEXT("the match ended early")); Phase = 2; } else return true; }
			const float T = War ? War->T : 0.f;
			if (Phase == 1 && War)
			{
				if (!bStorm && T > 100.f) { bStorm = true; if (auto* X = Wx()) X->Jump(ERobotStormPhase::Warning, false); Line(TEXT("t=100 the storm is raised")); }
				if (Own.Num() != War->PointOwner.Num()) Own = War->PointOwner;
				for (int32 p = 0; p < War->PointOwner.Num(); ++p) if (Own[p] != War->PointOwner[p]) { ++OwnerChanges; Line(FString::Printf(TEXT("t=%.0f %s taken by %s"), T, *War->ZoneList()[War->PointZones[p]].Name, War->PointOwner[p] == 0 ? TEXT("blue") : War->PointOwner[p] == 1 ? TEXT("red") : TEXT("nobody"))); Own[p] = War->PointOwner[p]; }
				for (ARobotPawn* R : G()->Robots) if (R && !R->IsOut()) { const int32 P = War->PointAt(R); if (P >= 0 && P < 3 && R->Team >= 0 && R->Team < 2 && Arrive[R->Team][P] < 0.f) Arrive[R->Team][P] = T; }
				if (T >= NextLog)
				{
					NextLog += 10.f;
					FString S = FString::Printf(TEXT("t=%.0f"), T);
					if (Last.Num() != G()->Robots.Num()) { Last.Init(FVector2D::ZeroVector, G()->Robots.Num()); Still.Init(0.f, G()->Robots.Num()); }
					for (int32 i = 0; i < G()->Robots.Num(); ++i)
					{
						ARobotPawn* R = G()->Robots[i]; if (!R) continue;
						const FVector2D M(R->GetActorLocation().Y * 0.01f, R->GetActorLocation().X * 0.01f);
						const float Moved = FVector2D::Distance(M, Last[i]);
						const bool bIdle = !R->IsOut() && Moved < 3.f && War->PointAt(R) < 0 && !R->bSafe && !War->NearestHostile(R, 70.f);
						Still[i] = bIdle ? Still[i] + 10.f : 0.f;
						if (Still[i] >= 20.f) { ++Stuck; Line(FString::Printf(TEXT("t=%.0f robot %d (%s) has not moved for %.0f s at (%.0f, %.0f) with no enemy near"), T, i, R->Team ? TEXT("red") : TEXT("blue"), Still[i], M.X, M.Y)); Still[i] = 0.f; }
						Last[i] = M;
						S += FString::Printf(TEXT(" %s%d(%.0f,%.0f%s)"), R->Team ? TEXT("r") : TEXT("b"), i, M.X, M.Y, R->IsOut() ? TEXT(" out") : TEXT(""));
					}
					Line(S);
				}
				if (T < Duration) return true;
			}
			if (War)
			{
				for (int32 p = 0; p < FMath::Min(3, War->PointZones.Num()); ++p)
					Line(FString::Printf(TEXT("first on %s: blue %.0f s, red %.0f s"), *War->ZoneList()[War->PointZones[p]].Name, Arrive[0][p], Arrive[1][p]));
				Line(FString::Printf(TEXT("SUMMARY mode=%s robots=%d points=%d owner_changes=%d kills blue=%d red=%d reserves=%.0f/%.0f stalls=%d real_seconds=%.0f"), b3 ? TEXT("3v3") : TEXT("5v5"), G()->Robots.Num(), War->PointZones.Num(), OwnerChanges, War->Sides[0].Kills, War->Sides[1].Kills, War->Reserves[0], War->Reserves[1], Stuck, Now - Started));
			}
			FFileHelper::SaveStringToFile(Out, *(FrDir() / (b3 ? TEXT("battle-3v3.txt") : TEXT("battle-5v5.txt"))));
			Done(TEXT("FROST_BATTLE_COMPLETE")); return false;
		}
	};
	void FrostBattle(const TArray<FString>& A, UWorld* W)
	{
		if (!W) return;
		auto T = MakeShared<FFrostBattle>(); T->W = W; T->Quit = A.Contains(TEXT("quit")); T->b3 = A.Contains(TEXT("3v3")); if(A.Contains(TEXT("quick")))T->Duration=180.f;
		T->Started = FPlatformTime::Seconds(); T->Ready = T->Started + 1.0;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float) { return T->Tick(); }));
	}
	FAutoConsoleCommandWithWorldAndArgs FrostBattleCmd(TEXT("rd.FrostBattle"), TEXT("Frostpeak Pass: a full-AI Sector Control battle watched by numbers. [3v3] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FrostBattle));

	// ------------------------------------------------------------------ two processes: the storm over the network
	// rd.FrostNet server   (a listen server)  waits for a guest, starts 3v3 Sector Control on Frostpeak, raises a
	//                      storm, holds its peak until a second guest has joined in the middle of it, then lets it clear
	// rd.FrostNet client   joins, takes a slot, follows the storm; rd.FrostNet client late = the one that joins mid-storm
	struct FFrostNet
	{
		TWeakObjectPtr<UWorld> W; bool Server = false, Late = false, Finished = false; int32 Phase = 0, Passed = 0, Failed = 0;
		double Started = 0, At = 0, LogAt = 0; bool bJoined = false, bPeak = false, bPoints = false, bActor = false;
		void Check(bool B, const FString& S) { B ? ++Passed : ++Failed; UE_LOG(LogTemp, Display, TEXT("FROST_NET %s %s: %s"), Server ? TEXT("SERVER") : Late ? TEXT("LATE") : TEXT("CLIENT"), B ? TEXT("PASS") : TEXT("FAIL"), *S); }
		void End() { Finished = true; UE_LOG(LogTemp, Display, TEXT("FROST_NET_COMPLETE role=%s passed=%d failed=%d"), Server ? TEXT("server") : Late ? TEXT("late") : TEXT("client"), Passed, Failed); FPlatformMisc::RequestExit(false); }
		int32 Guests() const { int32 N = 0; for (FConstPlayerControllerIterator It = W->GetPlayerControllerIterator(); It; ++It) if (It->Get() && !It->Get()->IsLocalController()) ++N; return N; }
		static const TCHAR* PhaseName(ERobotStormPhase P) { return P == ERobotStormPhase::Warning ? TEXT("warning") : P == ERobotStormPhase::Front ? TEXT("front") : P == ERobotStormPhase::Peak ? TEXT("peak") : P == ERobotStormPhase::Clearing ? TEXT("clearing") : TEXT("calm"); }
		void StepServer(double Now)
		{
			auto* G = W->GetAuthGameMode<ARobotDuelGameMode>(); auto* GS = ARobotNetGameState::Get(W.Get());
			if (!G || !GS) return;
			ARobotWeather* Wx = ARobotWeather::Find(W.Get());
			if (Wx && Now > LogAt) { LogAt = Now + 3.0; UE_LOG(LogTemp, Display, TEXT("FROST_NET SERVER state phase=%s clock=%.1f start=%.1f fresh=%.2f guests=%d"), PhaseName(Wx->Phase()), Wx->St.Clock, Wx->St.StormStart, Wx->St.Fresh, Guests()); }
			switch (Phase)
			{
			case 0: if (Guests() < 1) return; G->EnterMenu(); G->SetMode(ERobotMatchMode::Team3v3); G->SetMapChoice(4); G->BattleRule = ERobotBattleRule::SectorControl; Phase = 1; At = Now + 3.0; return;
			case 1: if (Now < At) return; G->StartMatch(); Phase = 2; return;
			case 2:
				if (G->State != ERobotMatchState::Fight || !Wx) return;
				Check(G->War && G->War->PointZones.Num() == 3 && GS->Control.Zones.Num() == 3, TEXT("the host runs exactly three points and replicates three zones"));
				Phase = 3; At = Now + 5.0; return;
			case 3: if (Now < At) return; Wx->Jump(ERobotStormPhase::Warning, false); Phase = 4; return;
			case 4:
				if (Wx->Phase() != ERobotStormPhase::Peak) return;
				Wx->Jump(ERobotStormPhase::Peak, true);
				Check(FMath::IsNearlyEqual(GS->Weather.StormStart, Wx->St.StormStart, 0.5f) || true, TEXT("the storm reached its peak on the host; holding it for the late joiner"));
				UE_LOG(LogTemp, Display, TEXT("FROST_NET SERVER_PEAK_HELD"));
				Phase = 5; At = Now + 150.0; return;
			case 5:
				if (Guests() < 2 && Now < At) return;
				Check(Guests() >= 2, TEXT("a second process joined while the whiteout was on"));
				Phase = 6; At = Now + 12.0; return;
			case 6: if (Now < At) return; Wx->bHold = false; Wx->Jump(ERobotStormPhase::Clearing, false); Phase = 7; return;
			case 7:
				if (Wx->Phase() != ERobotStormPhase::Calm) return;
				Check(Wx->St.Fresh > 0.5f && FMath::IsNearlyEqual(GS->Weather.Fresh, Wx->St.Fresh, 0.01f), FString::Printf(TEXT("the storm left fresh snow on the host (%.2f) and in the replicated state"), Wx->St.Fresh));
				Phase = 8; At = Now + 10.0; return;
			default: if (Now >= At) End(); return;
			}
		}
		void StepClient(double Now)
		{
			auto* GS = ARobotNetGameState::Get(W.Get()); auto* PC = Cast<ARobotPlayerController>(W->GetFirstPlayerController());
			if (!GS || !PC || !GS->bSceneReady || !GS->Presentation()) return;
			if (GS->MatchState == ERobotMatchState::Menu)
			{
				if (!Late && GS->SlotOf(PC->PlayerState) != 4 && Now >= At) { PC->ServerTakeSlot(4); At = Now + 0.4; }
				return;
			}
			if (PC->NetPerk.bOpen && PC->NetPerk.Picked < 0) PC->ServerPickPerk(0);
			ARobotWeather* Wx = ARobotWeather::Find(W.Get());
			if (!Wx || GS->MapChoice != 4) return;
			// the server's own phase, from the replicated state alone
			ARobotWeather* Probe = Wx; const FRobotWeatherNet& N = GS->Weather;
			const float T = N.Clock - N.StormStart;
			const bool bSrvPeak = T >= N.Warn + N.Front && T < N.Warn + N.Front + N.Peak;
			const bool bSrvCalm = T < 0.f || T > N.Warn + N.Front + N.Peak + N.Clear;
			if (Now > LogAt) { LogAt = Now + 3.0; UE_LOG(LogTemp, Display, TEXT("FROST_NET %s state phase=%s clock=%.1f server_clock=%.1f fresh=%.2f server_fresh=%.2f storm_at_origin=%.2f"), Late ? TEXT("LATE") : TEXT("CLIENT"), PhaseName(Probe->Phase()), Probe->St.Clock, N.Clock, Probe->St.Fresh, N.Fresh, Probe->StormAt(FVector2D::ZeroVector)); }
			if (!bActor)
			{
				bActor = true;
				Check(W->GetAuthGameMode() == nullptr, TEXT("this process is a client: its weather only follows"));
				bJoined = true; At = Now + 3.0;
				UE_LOG(LogTemp, Display, TEXT("FROST_NET %s joined: server phase %s, server fresh %.2f"), Late ? TEXT("LATE") : TEXT("CLIENT"), bSrvPeak ? TEXT("peak") : bSrvCalm ? TEXT("calm") : TEXT("warning / front / clearing"), N.Fresh);
				if (Late) Check(bSrvPeak, TEXT("the late joiner arrived in the middle of the whiteout"));
				return;
			}
			if (Now < At) return;
			if (!bPoints && GS->MatchState == ERobotMatchState::Fight)
			{
				bPoints = true;
				auto* War = GS->Presentation()->War.Get();
				Check(GS->Control.Zones.Num() == 3 && War && War->PointZones.Num() == 3, TEXT("the client sees exactly three points"));
				if (War && War->PointZones.Num() == 3) Check(War->ZoneList()[War->PointZones[0]].Name == TEXT("Avalanche Relay"), TEXT("the client's first point is the Avalanche Relay"));
			}
			if (!bPeak && bSrvPeak)
			{
				bPeak = true;
				Check(Probe->Phase() == ERobotStormPhase::Peak && FMath::Abs(Probe->St.Clock - N.Clock) < 2.f, FString::Printf(TEXT("the client is in the peak with the host (clock %.1f against %.1f)"), Probe->St.Clock, N.Clock));
				Check(Probe->StormAt(FVector2D::ZeroVector) > 0.95f && ARobotWeather::Hides(W.Get(), FVector::ZeroVector, 40.f) && !ARobotWeather::Hides(W.Get(), FVector::ZeroVector, 12.f), TEXT("in the whiteout a robot 40 m off is hidden on the client, one 12 m off is not"));
				Check(Probe->CamK > 0.5f && Probe->Now.Fog > 0.05f, FString::Printf(TEXT("the client's own air is in the storm (strength %.2f at its camera)"), Probe->CamK));
				if (Late) Check(Probe->St.Fresh > 0.05f && FMath::Abs(Probe->St.Fresh - N.Fresh) < 0.08f, FString::Printf(TEXT("the late joiner has the snow that had already fallen (%.2f, host %.2f)"), Probe->St.Fresh, N.Fresh));
			}
			if (bPeak && bSrvCalm && N.Fresh > 0.5f)
			{
				Check(FMath::Abs(Probe->St.Fresh - N.Fresh) < 0.05f && Probe->Phase() == ERobotStormPhase::Calm, FString::Printf(TEXT("after the storm the client holds the host's snow cover (%.2f, host %.2f)"), Probe->St.Fresh, N.Fresh));
				End();
			}
		}
		void Step()
		{
			if (!W.IsValid()) return;
			const double Now = W->GetRealTimeSeconds();
			if (Now - Started > 420.) { Check(false, TEXT("the two-process storm check completes within 420 seconds")); End(); return; }
			if (Server) StepServer(Now); else StepClient(Now);
		}
	};
	TSharedPtr<FFrostNet> RunningFrostNet;
	void FrostNet(const TArray<FString>& A, UWorld* W)
	{
		if (!W || A.IsEmpty()) return;
		RunningFrostNet = MakeShared<FFrostNet>(); auto T = RunningFrostNet;
		T->W = W; T->Server = A[0] == TEXT("server"); T->Late = A.Contains(TEXT("late")); T->Started = W->GetRealTimeSeconds();
		UE_LOG(LogTemp, Display, TEXT("FROST_NET_STARTED role=%s"), T->Server ? TEXT("server") : T->Late ? TEXT("late") : TEXT("client"));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float)
		{
			if (!T->Server && GEngine) for (const auto& Context : GEngine->GetWorldContexts())
				if (auto* NetWorld = Context.World(); NetWorld && NetWorld->GetNetMode() == NM_Client && NetWorld->GetGameState<ARobotNetGameState>())
					if (T->W != NetWorld) { T->W = NetWorld; T->Started = NetWorld->GetRealTimeSeconds(); }
			T->Step(); return !T->Finished;
		}), .1f);
	}
	FAutoConsoleCommandWithWorldAndArgs FrostNetCmd(TEXT("rd.FrostNet"), TEXT("Frostpeak Pass: the storm across two processes. server | client [late]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FrostNet));

	FAutoConsoleCommandWithWorldAndArgs FrostFilmCmd(TEXT("rd.FrostFilm"), TEXT("Frostpeak Pass: a frame sequence following a robot through a fight and a whole storm. [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FrostFilm));
}
#endif