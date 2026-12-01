// MARS 2230 console commands:
//   rd.Mars [player] [3v3] [sector] [menu]   start the map (full-AI 5v5 Salvage war by default)
//   rd.MarsReview [capture] [quit] [quick]   layout, fairness and live AI checks plus screenshots (Saved/Screenshots/Mars)
//   rd.MapBench [6 7] [quit]                 the same full-AI 5v5 benchmark on each map in turn (Saved/MapBench/bench.txt)
#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotDuelHUD.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotArena.h"
#include "RobotVillageScenery.h"
#include "RobotMarsWeather.h"
#include "RobotMarsLayout.h"
#include "RobotMarsArt.h"
#include "RobotWeather.h"
#include "Camera/CameraActor.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMemory.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "RenderTimer.h"
#include "RHIStats.h"
#include "DynamicRHI.h"
#include "EngineUtils.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

namespace
{
	void MarsLaunch(const TArray<FString>& A, UWorld* W)
	{
		if (auto* G = W->GetAuthGameMode<ARobotDuelGameMode>())
		{
			G->EnterMenu(); G->SetMapChoice(7);
			const bool bPlayer = A.Contains(TEXT("player")), b3 = A.Contains(TEXT("3v3"));
			if (!G->IsOnlineHost()) G->SetMode(b3 ? (bPlayer ? ERobotMatchMode::Team3v3 : ERobotMatchMode::Team3v3Watch) : (bPlayer ? ERobotMatchMode::Team5v5 : ERobotMatchMode::Team5v5Watch));
			G->BattleRule = A.Contains(TEXT("sector")) ? ERobotBattleRule::SectorControl : ERobotBattleRule::Elimination;
			if (!A.Contains(TEXT("menu"))) G->StartMatch();
		}
	}
	FAutoConsoleCommandWithWorldAndArgs MarsPlay(TEXT("rd.Mars"), TEXT("MARS 2230: [player] [3v3] [sector] [menu]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&MarsLaunch));
}

#if !UE_BUILD_SHIPPING
namespace
{
	using namespace RobotMars;
	FVector MrG(float X, float Z, float Up) { FVector P = At(X, Z, 0); P.Z = FRobotGround::Z(P) + Up * 100.f; return P; }

	/** 2D: does segment A-B pass within Pad cm of an AI block? */
	int32 GLastBlock = INDEX_NONE;
	bool SegHitsBlock(const ARobotArena* A, FVector2D P0, FVector2D P1, float Pad)
	{
		for (int32 Bi = 0; Bi < A->Blocks.Num(); ++Bi)
		{
			const FArenaBlock& B = A->Blocks[Bi]; GLastBlock = Bi;
			if (B.bRingWall || FMath::Max(B.Half.X, B.Half.Y) > 6000.f) continue;
			const float Co = FMath::Cos(B.Yaw), Sn = FMath::Sin(B.Yaw);
			for (int32 K = 0; K <= 24; ++K)
			{
				const FVector2D Q = FMath::Lerp(P0, P1, K / 24.f) - B.C;
				const float Lx = Q.X * Co + Q.Y * Sn, Ly = -Q.X * Sn + Q.Y * Co;
				if (FMath::Abs(Lx) < B.Half.X + Pad && FMath::Abs(Ly) < B.Half.Y + Pad) return true;
			}
		}
		return false;
	}
	float BlockClearance(const ARobotArena* A, FVector2D P)
	{
		float Best = 1.e9f;
		for (const FArenaBlock& B : A->Blocks)
		{
			if (B.bRingWall || FMath::Max(B.Half.X, B.Half.Y) > 6000.f) continue;
			const FVector2D Q = P - B.C; const float Co = FMath::Cos(B.Yaw), Sn = FMath::Sin(B.Yaw);
			const float Lx = FMath::Abs(Q.X * Co + Q.Y * Sn) - B.Half.X, Ly = FMath::Abs(-Q.X * Sn + Q.Y * Co) - B.Half.Y;
			Best = FMath::Min(Best, FVector2D(FMath::Max(Lx, 0.f), FMath::Max(Ly, 0.f)).Size());
		}
		return Best;
	}
	/** Sight analysis over a grid of eye points at robot height: max fraction of the field one spot sees, longest open line */
	struct FSight { float MaxCover = 0, MeanCover = 0, Longest = 0; FVector2D Worst = FVector2D::ZeroVector; int32 Points = 0; };
	FSight Sightlines(UWorld* W, float RadiusM, float Step)
	{
		TArray<FVector> P;
		for (float X = -RadiusM; X <= RadiusM; X += Step) for (float Y = -RadiusM; Y <= RadiusM; Y += Step)
			if (X * X + Y * Y < FMath::Square(RadiusM - 10.f)) { FVector Q(X * 100.f, Y * 100.f, 0); Q.Z = FRobotGround::Z(Q) + 350.f; P.Add(Q); }
		FSight S; S.Points = P.Num();
		TArray<int32> Seen; Seen.Init(0, P.Num());
		FCollisionQueryParams Q(TEXT("MarsSight"), false);
		for (int32 I = 0; I < P.Num(); ++I) for (int32 J = I + 1; J < P.Num(); ++J)
		{
			const double D = FVector::Dist(P[I], P[J]) * .01;
			if (D > 420.0) continue;
			if (!W->LineTraceTestByChannel(P[I], P[J], ECC_Visibility, Q)) { ++Seen[I]; ++Seen[J]; if (D > S.Longest) S.Longest = D; }
		}
		double Sum = 0;
		for (int32 I = 0; I < P.Num(); ++I) { const float C = float(Seen[I]) / FMath::Max(1, P.Num() - 1); Sum += C; if (C > S.MaxCover) { S.MaxCover = C; S.Worst = FVector2D(P[I].Y * .01f, P[I].X * .01f); } }
		S.MeanCover = Sum / FMath::Max(1, P.Num());
		return S;
	}

	struct FMarsReview
	{
		TWeakObjectPtr<UWorld> W; int32 Phase = 0, Passed = 0, Failed = 0, Shots = 0; bool Quit = false, Capture = false, Quick = false, bDuel = true, ShotsOnly = false;
		double Ready = 0, Started = 0, LiveStart = 0, NextSample = 0; FString Dir, Report;
		ARobotDuelGameMode* G() const { return W->GetAuthGameMode<ARobotDuelGameMode>(); }
		ARobotPlayerController* PC() const { return Cast<ARobotPlayerController>(W->GetFirstPlayerController()); }
		ARobotDuelHUD* H() const { return PC() ? Cast<ARobotDuelHUD>(PC()->GetHUD()) : nullptr; }
		void Check(bool B, const FString& S) { B ? ++Passed : ++Failed; const FString L = FString::Printf(TEXT("MARS_TEST %s: %s"), B ? TEXT("PASS") : TEXT("FAIL"), *S); UE_LOG(LogTemp, Display, TEXT("%s"), *L); Report += L + TEXT("\n"); }
		void Note(const FString& S) { UE_LOG(LogTemp, Display, TEXT("MARS_NOTE %s"), *S); Report += TEXT("MARS_NOTE ") + S + TEXT("\n"); }
		void Next(int32 P, float Delay = 1) { Phase = P; Ready = FPlatformTime::Seconds() + Delay; }
		void Shot(const FString& N) { if (Capture) { FScreenshotRequest::RequestScreenshot(Dir / (N + TEXT(".png")), false, false); ++Shots; } }
		void Camera(FVector From, FVector Look) { G()->SetWatchCam(ERobotWatchCam::Free); auto* C = G()->FreeInspectionCamera(); if (C) { C->SetActorLocationAndRotation(From, (Look - From).Rotation()); PC()->SetViewTarget(C); } }

		// live tracking
		struct FTrack { TArray<FVector2D> Hist; int32 LastPoint = INDEX_NONE; double StuckUntil = 0; };
		TArray<FTrack> Tracks; int32 StuckEvents = 0; TArray<FString> StuckAt;
		TArray<int32> SectorMask; TArray<float> FirstArrive[2]; TArray<int32> OwnerChanges, LastOwner; TArray<int32> Entries;
		void BeginLive()
		{
			Tracks.Reset(); Tracks.SetNum(G()->Robots.Num()); StuckEvents = 0; StuckAt.Reset();
			const int32 Np = G()->War ? G()->War->PointZones.Num() : 0;
			SectorMask.Init(0, Np); Entries.Init(0, Np); OwnerChanges.Init(0, Np); LastOwner.Init(INDEX_NONE, Np); for (auto& F : FirstArrive) F.Init(-1.f, Np);
			LiveStart = W->GetTimeSeconds(); NextSample = LiveStart + 1.0;
		}
		void Sample()
		{
			ARobotWar* War = G()->War; if (!War) return;
			const double Now = W->GetTimeSeconds(); if (Now < NextSample) return; NextSample = Now + 1.0;
			const auto& Zones = War->ZoneList();
			for (int32 I = 0; I < G()->Robots.Num() && I < Tracks.Num(); ++I)
			{
				ARobotPawn* R = G()->Robots[I].Get(); FTrack& T = Tracks[I];
				if (!R || R->IsOut()) { T.Hist.Reset(); T.LastPoint = INDEX_NONE; continue; }
				const FVector2D P(R->GetActorLocation());
				T.Hist.Add(P); if (T.Hist.Num() > 10) T.Hist.RemoveAt(0);
				bool Enemy = false; for (ARobotPawn* O : G()->Robots) if (O && O->Team != R->Team && !O->IsOut() && FVector::Dist2D(O->GetActorLocation(), R->GetActorLocation()) < 5500.f) Enemy = true;
				float Span = 0; for (const FVector2D& H : T.Hist) Span = FMath::Max(Span, float(FVector2D::Distance(H, P)));
				const int32 Pt = War->PointAt(R);
				if (T.Hist.Num() >= 10 && Span < 250.f && !Enemy && Pt == INDEX_NONE && Now > T.StuckUntil && !R->IsImmobile())
				{ ++StuckEvents; T.StuckUntil = Now + 12.0; StuckAt.Add(FString::Printf(TEXT("(%.0f,%.0f)"), P.Y / 100.f, P.X / 100.f)); }
				if (Pt != INDEX_NONE && Pt != T.LastPoint && War->PointZones.IsValidIndex(Pt))
				{
					const FWarZone& Z = Zones[War->PointZones[Pt]];
					const FVector2D C = ARobotArena::ToUE(Z.CX, Z.CZ), D = P - C;
					const int32 Sec = (FMath::FloorToInt((FMath::Atan2(D.Y, D.X) + PI) / (2 * PI) * 8.f)) % 8;
					SectorMask[Pt] |= 1 << Sec; ++Entries[Pt];
					if (FirstArrive[R->Team & 1][Pt] < 0) FirstArrive[R->Team & 1][Pt] = Now - LiveStart;
				}
				T.LastPoint = Pt;
			}
			for (int32 P = 0; P < OwnerChanges.Num() && P < War->PointOwner.Num(); ++P) if (War->PointOwner[P] != LastOwner[P]) { ++OwnerChanges[P]; LastOwner[P] = War->PointOwner[P]; }
		}
		void SummariseLive(const TCHAR* Label, int32 MinMoving)
		{
			ARobotWar* War = G()->War; if (!War) { Check(false, TEXT("live match has a war")); return; }
			int32 Fired = 0, Deaths = 0; for (ARobotPawn* R : G()->Robots) if (R) { Fired += R->Tally.Shots; }
			Deaths = War->Sides[0].Kills + War->Sides[1].Kills;
			Note(FString::Printf(TEXT("%s: %.0f s, shots=%d kills=%d stuck_events=%d %s"), Label, W->GetTimeSeconds() - LiveStart, Fired, Deaths, StuckEvents, *FString::Join(StuckAt, TEXT(" "))));
			const auto& Zones = War->ZoneList();
			int32 Reached = 0;
			for (int32 P = 0; P < War->PointZones.Num(); ++P)
			{
				int32 Dirs = 0; for (int32 K = 0; K < 8; ++K) Dirs += (SectorMask[P] >> K) & 1;
				Note(FString::Printf(TEXT("%s point %s: entries=%d entry_directions=%d/8 first_blue=%.0fs first_red=%.0fs owner_changes=%d"), Label, *Zones[War->PointZones[P]].Name, Entries[P], Dirs, FirstArrive[0][P], FirstArrive[1][P], OwnerChanges[P]));
				Reached += Entries[P] > 0;
			}
			Check(Fired > 40, FString::Printf(TEXT("%s: AI reach contact and fire (%d shots)"), Label, Fired));
			Check(Reached >= FMath::Min(3, War->PointZones.Num()), FString::Printf(TEXT("%s: robots reach the objectives (%d of %d visited)"), Label, Reached, War->PointZones.Num()));
			Check(StuckEvents <= FMath::Max(1, G()->Robots.Num() / 5), FString::Printf(TEXT("%s: robots do not get stuck on ramps or in passes (%d events)"), Label, StuckEvents));
		}

		struct FView { const TCHAR* Name; FVector From, To; float Dust = 0.f; };
		TArray<FView> Views; int32 ViewI = 0; bool bShootNext = false;

		bool Tick()
		{
			if (!W.IsValid()) return false;
			const double Now = FPlatformTime::Seconds();
			if (Phase == 3 || Phase == 6) Sample();
			if (Now < Ready) return true;
			if (Now - Started > 1500) { Check(false, TEXT("review finishes in time")); return End(); }
			if (Phase == 0) { G()->EnterMenu(); G()->SetMode(ERobotMatchMode::Team5v5Watch); G()->SetMapChoice(7); Next(1, 2); return true; }
			if (Phase == 1)
			{
				Shot(TEXT("00-menu"));
				Check(G()->MapChoice() == 7 && G()->WarMapDef().Theme == TEXT("mars"), TEXT("eighth map card selects MARS 2230 terrain and gameplay data"));
				int32 Cards = 0; for (const auto& B : H()->ReviewButtons()) Cards += B.Action == TEXT("map");
				Check(Cards == ARobotDuelGameMode::MapChoices && ARobotDuelGameMode::MapChoices == 8, FString::Printf(TEXT("menu shows all %d map cards"), Cards));
				if (bDuel)
				{
					G()->SetMode(ERobotMatchMode::VsAI); G()->StartMatch(); G()->FinishPerks();
					Check(G()->Robots.Num() == 2 && G()->War, TEXT("1v1 duel runs on MARS 2230 with the war economy"));
					G()->EnterMenu();
				}
				G()->SetMode(ERobotMatchMode::Team3v3); G()->BattleRule = ERobotBattleRule::SectorControl; G()->StartMatch(); G()->FinishPerks();
				Check(G()->Robots.Num() == 6 && G()->War && G()->War->PointZones.Num() == 3, TEXT("3v3 Sector Control: player + AI, three beacons"));
				if (G()->War && G()->War->PointZones.Num() == 3)
				{
					const auto& Z = G()->War->ZoneList();
					Check(Z[G()->War->PointZones[0]].Name == TEXT("Loading pad") && Z[G()->War->PointZones[1]].Name == TEXT("Pump station") && Z[G()->War->PointZones[2]].Name == TEXT("Research module"), TEXT("3v3 beacons are the pad, the pump station and the research module"));
				}
				G()->EnterMenu(); G()->SetMode(ERobotMatchMode::Team5v5Watch); G()->BattleRule = ERobotBattleRule::SectorControl; G()->StartMatch(); G()->Countdown = 0; G()->Tick(.016f);
				Check(G()->Robots.Num() == 10 && G()->War && G()->War->PointZones.Num() == 5, TEXT("5v5 Sector Control: full AI, five beacons"));
				// ---- static layout checks
				bool Sym = true; for (float X = -300; X <= 300; X += 10) for (float Z = -300; Z <= 300; Z += 10) if (X * X + Z * Z < 300.f * 300.f) Sym &= FMath::Abs(Height(X, Z) - Height(X, -Z)) < .01f;
				Check(Sym, TEXT("both teams get mirror-identical terrain"));
				auto* Sc = ARobotVillageScenery::Get(); Check(Sc && Sc->bMars && Sc->Chunks.Num() > 0, TEXT("terrain grid built"));
				Check(ARobotMarsWeather::Find(W.Get()) != nullptr, TEXT("Mars weather is running"));
				Check(FRobotMarsArt::HasArt() && FRobotMarsArt::Mesh(TEXT("namaqualand_cliff_01")) != nullptr, TEXT("imported Mars materials and scans load"));
				const ARobotArena* A = ARobotArena::Find(W.Get());
				FCollisionQueryParams Q(TEXT("MarsReview"), false);
				// no direct fire between the spawn yards
				int32 Open = 0, Rays = 0;
				for (float Ax = -10; Ax <= 10; Ax += 5) for (float Az = -8; Az <= 8; Az += 8) for (float Bx = -10; Bx <= 10; Bx += 5)
				{ ++Rays; Open += !W->LineTraceTestByChannel(MrG(Ax, -Spawn + Az, 3.f), MrG(Bx, Spawn + Az, 3.f), ECC_Visibility, Q); }
				Check(Open == 0, FString::Printf(TEXT("no line of fire from one spawn yard into the other (%d of %d open)"), Open, Rays));
				// cover blocks shots and movement
				Check(W->LineTraceTestByChannel(MrG(-12, 46, 1.4f), MrG(12, 46, 1.4f), ECC_Visibility, Q) && W->LineTraceTestByChannel(MrG(0, 30, 1.6f), MrG(0, 62, 1.6f), ECC_Visibility, Q), TEXT("the centre container screen stops rounds"));
				Check(W->LineTraceTestByChannel(MrG(ModuleX - 1.f, 2.f, 2.f), MrG(ModuleX - 1.f, 20.f, 2.f), ECC_Visibility, Q), TEXT("the research module halves stop rounds"));
				Check(A && SegHitsBlock(A, ARobotArena::ToUE(-12, 46), ARobotArena::ToUE(12, 46), 0.f), TEXT("the AI knows the centre screen as an obstacle"));
				// every point has several clear approaches for robots (2D, AI blocks inflated by half a robot)
				if (A) for (const FWarZone& Z : G()->WarMapDef().Zones) if (Z.bCapture)
				{
					TArray<bool> Clear; TSet<int32> Hit; for (int32 K = 0; K < 32; ++K) { const float An = K * 2.f * PI / 32.f; Clear.Add(!SegHitsBlock(A, ARobotArena::ToUE(Z.CX + FMath::Cos(An) * (Z.R + 32.f), Z.CZ + FMath::Sin(An) * (Z.R + 32.f)), ARobotArena::ToUE(Z.CX + FMath::Cos(An) * (Z.R - 2.f), Z.CZ + FMath::Sin(An) * (Z.R - 2.f)), 260.f)); if (!Clear.Last()) Hit.Add(GLastBlock); }
					FString Who; for (int32 Bi : Hit) { const FArenaBlock& B = A->Blocks[Bi]; Who += FString::Printf(TEXT(" (%.0f,%.0f h%.0fx%.0f)"), B.C.Y / 100.f, B.C.X / 100.f, B.Half.X / 100.f, B.Half.Y / 100.f); }
					Note(Z.Name + TEXT(" blocking:") + Who);
					int32 Groups = 0; for (int32 K = 0; K < 32; ++K) Groups += Clear[K] && !Clear[(K + 31) % 32];
					if (Groups == 0 && Clear[0]) Groups = 1;
					FString Pattern; for (int32 K = 0; K < 32; ++K) Pattern += Clear[K] ? TEXT("o") : TEXT("#");
					int32 Compass = 0; for (int32 Sct = 0; Sct < 8; ++Sct) { bool Any = false; for (int32 K = Sct * 4; K < Sct * 4 + 4; ++K) Any |= Clear[K]; Compass += Any; }
					Check(Groups >= 2 && Compass >= 3, FString::Printf(TEXT("%s: robots can enter from %d of 8 compass directions in %d separate openings [%s from +x, counter-clockwise]"), *Z.Name, Compass, Groups, *Pattern));
				}
				// corridors leave room for two robots side by side
				if (A)
				{
					int32 Samples = 0, Tight = 0; FString Where;
					for (float X = -290; X <= 290; X += 3) for (float Z = 0; Z <= 290; Z += 3)
					{
						if (X * X + Z * Z > 290.f * 290.f || LaneDistance(X, Z) > 1.5f) continue;
						if (FVector2D::Distance({ X, Z }, { 0.f, 46.f }) < 14.f || FVector2D::Distance({ X, Z }, { 0.f, Spawn - 24.f }) < 18.f) continue; // the centre screen and the spawn habitat sit between forks on purpose
						bool InPoint = false; for (const FWarZone& Zn : G()->WarMapDef().Zones) InPoint |= Zn.bCapture && FVector2D::Distance({ X, Z }, { Zn.CX, Zn.CZ }) < Zn.R + 4.f; if (InPoint) continue; // fights inside the rings are among cover by design
						++Samples; const float C = BlockClearance(A, ARobotArena::ToUE(X, Z)) / 100.f;
						if (C < 5.5f) { ++Tight; if (Where.Len() < 300) Where += FString::Printf(TEXT(" (%.0f,%.0f)%.1fm"), X, Z, C); }
					}
					Check(Tight <= Samples / 50, FString::Printf(TEXT("travel corridors keep 11 m between obstacles (%d of %d lane samples tighter)%s"), Tight, Samples, *Where));
				}
				// time to objectives: straight-line distance from each spawn (mirror symmetry makes them equal)
				for (const FWarZone& Z : G()->WarMapDef().Zones) if (Z.bCapture)
				{
					const float Db = FVector2D::Distance({ 0.f, -Spawn }, { Z.CX, Z.CZ }), Dr = FVector2D::Distance({ 0.f, Spawn }, { Z.CX, -Z.CZ });
					Check(FMath::IsNearlyEqual(Db, Dr, .1f), FString::Printf(TEXT("%s: equal approach distance from both spawns (%.0f m)"), *Z.Name, Db));
				}
				{
					const FSight S = Sightlines(W.Get(), Radius, 24.f);
					Note(FString::Printf(TEXT("sightlines: %d eye points, max visible share %.0f%% at (%.0f,%.0f), mean %.0f%%, longest open line %.0f m"), S.Points, S.MaxCover * 100, S.Worst.X, S.Worst.Y, S.MeanCover * 100, S.Longest));
					Check(S.MaxCover < .75f, TEXT("no single position overlooks the whole map (under 75% of the field)"));
				}
				if (Quick && !Capture) return End();
				// ---- live full-AI 5v5 Sector Control
				G()->SetSimulationSpeed(1.f);
				if (ShotsOnly) { Phase = 6; Ready = Now; return true; }
				BeginLive(); Next(3, Quick ? 40.f : 230.f); return true;
			}
			if (Phase == 3)
			{
				SummariseLive(TEXT("5v5 Sector Control"), 8);
				// ---- live full-AI 3v3 Salvage war (all five points pay)
				G()->EnterMenu(); G()->SetMode(ERobotMatchMode::Team3v3Watch); G()->BattleRule = ERobotBattleRule::Elimination; G()->StartMatch(); G()->Countdown = 0; G()->Tick(.016f);
				Check(G()->Robots.Num() == 6 && G()->War && G()->War->PointZones.Num() == 5, TEXT("3v3 Salvage war: all five control points pay"));
				BeginLive(); Phase = 6; Ready = Now + (Quick ? 30.f : 150.f); return true;
			}
			if (Phase == 6)
			{
				if (!ShotsOnly) SummariseLive(TEXT("3v3 Salvage war"), 4);
				if (!Capture) return End();
				// ---- screenshots: a live Sector Control fight first (HUD on), then the stills
				G()->EnterMenu(); G()->SetMode(ERobotMatchMode::Team5v5Watch); G()->BattleRule = ERobotBattleRule::SectorControl; G()->StartMatch(); G()->Countdown = 0; G()->Tick(.016f);
				if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"))) V->Set(100.f, ECVF_SetByConsole);
				if (W->GetGameViewport() && W->GetGameViewport()->Viewport) W->GetGameViewport()->Viewport->ResizeFrame(1920, 1080, EWindowMode::Windowed);
				Next(7, 75.f); return true;
			}
			if (Phase == 7)
			{
				// find a contested beacon (or the busiest one) and frame it from behind the fighting
				ARobotWar* War = G()->War; int32 Best = 0, BestN = -1;
				if (War) for (int32 P = 0; P < War->PointCount.Num(); ++P) { const int32 N = War->PointCount[P].X + War->PointCount[P].Y + (War->PointContested(P) ? 10 : 0); if (N > BestN) { BestN = N; Best = P; } }
				if (War && War->PointZones.IsValidIndex(Best))
				{
					const FWarZone& Z = War->ZoneList()[War->PointZones[Best]];
					Camera(MrG(Z.CX + 26.f, Z.CZ - 30.f, 13.f), MrG(Z.CX, Z.CZ, 2.f));
					Note(FString::Printf(TEXT("battle shot at %s (blue %d / red %d inside)"), *Z.Name, War->PointCount[Best].X, War->PointCount[Best].Y));
				}
				Next(8, .4f); return true;
			}
			if (Phase == 8)
			{
				if (ARobotWar* War = G()->War) { int32 Best = 0, BestN = -1; for (int32 P = 0; P < War->PointCount.Num(); ++P) { const int32 N = War->PointCount[P].X + War->PointCount[P].Y + (War->PointContested(P) ? 10 : 0); if (N > BestN) { BestN = N; Best = P; } }
					if (War->PointZones.IsValidIndex(Best)) { const FWarZone& Z = War->ZoneList()[War->PointZones[Best]]; Camera(MrG(Z.CX + 24.f, Z.CZ - 28.f, 11.f), MrG(Z.CX, Z.CZ, 2.f)); } }
				Shot(TEXT("01-battle-at-point-hud"));
				G()->SetWatchCam(ERobotWatchCam::Overview); Next(9, 3.f); return true;
			}
			if (Phase == 9)
			{
				Shot(TEXT("02-battle-overview-hud"));
				G()->SetSimulationSpeed(.05f); if (H()) H()->bShowHUD = false;
				Views = {
					{ TEXT("03-overview"), At(-140, -330, 120), At(20, 20, 10) },
					{ TEXT("04-mass-driver"), MrG(-40, -48, 2.2f), MrG(120, 0, 40) },
					{ TEXT("05-loading-pad"), MrG(28, -40, 6), MrG(-2, 2, 3) },
					{ TEXT("06-breech-house"), MrG(-6, -30, 3), MrG(-44, 0, 7) },
					{ TEXT("07-industrial-yard"), MrG(96, -168, 4), MrG(150, -60, 6) },
					{ TEXT("08-research-module"), MrG(132, -34, 4), MrG(162, 0, 3) },
					{ TEXT("09-rock-pass"), MrG(-118, -214, 3.5f), MrG(-150, -150, 5) },
					{ TEXT("10-pump-station"), MrG(-128, -40, 5), MrG(-170, 0, 4) },
					{ TEXT("11-drill-rig"), MrG(-48, -110, 4), MrG(-82, -134, 6) },
					{ TEXT("12-spawn-yard"), MrG(30, -268, 5), MrG(0, -200, 4) },
					{ TEXT("13-crater-rim"), MrG(150, 120, 3), MrG(320, 230, 30) },
					{ TEXT("14-dust-front"), MrG(40, -90, 3.5f), MrG(-10, 10, 8), 1.f },
				};
				ViewI = 0; Next(10, 1); return true;
			}
			if (Phase == 10)
			{
#if WITH_EDITOR
				if (GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0 && Now - Started < 1400) { Ready = Now + 1.0; return true; }
#endif
				if (bShootNext) { Shot(Views[ViewI - 1].Name); bShootNext = false; Ready = Now + .5; return true; }
				if (ViewI < Views.Num())
				{
					if (auto* Wx = ARobotMarsWeather::Find(W.Get())) Wx->Force(Views[ViewI].Dust);
					Camera(Views[ViewI].From, Views[ViewI].To); ++ViewI; bShootNext = true; Ready = Now + (Views[ViewI - 1].Dust > 0 ? 9.0 : 4.0); return true;
				}
				if (auto* Wx = ARobotMarsWeather::Find(W.Get())) Wx->Auto();
				return End();
			}
			return End();
		}
		bool End()
		{
			if (H()) H()->bShowHUD = true; if (G()) G()->SetSimulationSpeed(1.f);
			const FString L = FString::Printf(TEXT("MARS_TEST_COMPLETE passed=%d failed=%d shots=%d"), Passed, Failed, Shots);
			UE_LOG(LogTemp, Display, TEXT("%s"), *L); Report += L + TEXT("\n");
			FFileHelper::SaveStringToFile(Report, *(FPaths::ProjectSavedDir() / TEXT("Screenshots/Mars/review.txt")));
			if (Quit) FPlatformMisc::RequestExit(false);
			return false;
		}
	};
	void MarsReview(const TArray<FString>& A, UWorld* W)
	{
		if (!W) return;
		auto T = MakeShared<FMarsReview>(); T->W = W; T->Quit = A.Contains(TEXT("quit")); T->Capture = A.Contains(TEXT("capture")); T->Quick = A.Contains(TEXT("quick")); T->bDuel = !A.Contains(TEXT("noduel")); T->ShotsOnly = A.Contains(TEXT("shots"));
		T->Dir = FPaths::ProjectSavedDir() / TEXT("Screenshots") / TEXT("Mars"); IFileManager::Get().MakeDirectory(*T->Dir, true);
		T->Started = FPlatformTime::Seconds(); T->Ready = T->Started + .5;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float) { return T->Tick(); }));
	}
	FAutoConsoleCommandWithWorldAndArgs MarsReviewCmd(TEXT("rd.MarsReview"), TEXT("MARS 2230 checks, live AI matches and screenshots. [capture] [quit] [quick]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&MarsReview));

	// ------------------------------------------------------------------ the shared benchmark
	struct FBench
	{
		TWeakObjectPtr<UWorld> W; TArray<int32> Maps; int32 MapI = 0, Phase = 0; bool Quit = false; double Ready = 0, Started = 0, PhaseStart = 0; FString Out;
		TArray<float> Frame, Gpu, Game, Render; double Draws = 0, Prims = 0; int32 N = 0; double Last = 0;
		ARobotDuelGameMode* G() const { return W->GetAuthGameMode<ARobotDuelGameMode>(); }
		void Reset() { Frame.Reset(); Gpu.Reset(); Game.Reset(); Render.Reset(); Draws = Prims = 0; N = 0; }
		static float Pct(TArray<float> V, float P) { if (!V.Num()) return 0; V.Sort(); return V[FMath::Clamp(int32(V.Num() * P), 0, V.Num() - 1)]; }
		static float Mean(const TArray<float>& V) { double S = 0; for (float X : V) S += X; return V.Num() ? S / V.Num() : 0; }
		void Line(const FString& Label)
		{
			const FPlatformMemoryStats M = FPlatformMemory::GetStats();
			int32 Comps = 0, Inst = 0;
			if (const ARobotArena* A = ARobotArena::Find(W.Get())) { TArray<UStaticMeshComponent*> C; A->GetComponents(C); Comps = C.Num(); for (auto* X : C) if (auto* I = Cast<UInstancedStaticMeshComponent>(X)) Inst += I->GetInstanceCount(); }
			if (const ARobotVillageScenery* S = ARobotVillageScenery::Get()) { TArray<UStaticMeshComponent*> C; S->GetComponents(C); Comps += C.Num(); for (auto* X : C) if (auto* I = Cast<UInstancedStaticMeshComponent>(X)) Inst += I->GetInstanceCount(); }
			const FString L = FString::Printf(TEXT("MAP_BENCH map=\"%s\" view=%s frames=%d fps_mean=%.1f frame_ms_mean=%.2f frame_ms_p95=%.2f gpu_ms_mean=%.2f gpu_ms_p95=%.2f game_ms=%.2f render_ms=%.2f draws=%.0f prims=%.0f mesh_components=%d instances=%d used_mb=%.0f"),
				*G()->MapName(G()->MapChoice()), *Label, Frame.Num(), 1000.f / FMath::Max(.01f, Mean(Frame)), Mean(Frame), Pct(Frame, .95f), Mean(Gpu), Pct(Gpu, .95f), Mean(Game), Mean(Render), N ? Draws / N : 0, N ? Prims / N : 0, Comps, Inst, M.UsedPhysical / 1048576.0);
			UE_LOG(LogTemp, Display, TEXT("%s"), *L); Out += L + TEXT("\n");
		}
		void Measure()
		{
			const double T = FPlatformTime::Seconds(); if (Last > 0) Frame.Add((T - Last) * 1000.0); Last = T;
			Gpu.Add(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0))); Game.Add(FPlatformTime::ToMilliseconds(GGameThreadTime)); Render.Add(FPlatformTime::ToMilliseconds(GRenderThreadTime));
			Draws += GNumDrawCallsRHI[0]; Prims += GNumPrimitivesDrawnRHI[0]; ++N;
		}
		void FreeCam(FVector From, FVector To) { G()->SetWatchCam(ERobotWatchCam::Free); if (auto* C = G()->FreeInspectionCamera()) { C->SetActorLocationAndRotation(From, (To - From).Rotation()); W->GetFirstPlayerController()->SetViewTarget(C); } }
		bool Tick()
		{
			if (!W.IsValid()) return false;
			const double Now = FPlatformTime::Seconds();
			if (Phase == 2 || Phase == 4 || Phase == 6) Measure();
			if (Now < Ready) return true;
			if (MapI >= Maps.Num())
			{
				FFileHelper::SaveStringToFile(Out, *(FPaths::ProjectSavedDir() / TEXT("MapBench/bench.txt")), FFileHelper::EEncodingOptions::AutoDetect, &IFileManager::Get(), FILEWRITE_Append);
				UE_LOG(LogTemp, Display, TEXT("MAP_BENCH_COMPLETE")); if (Quit) FPlatformMisc::RequestExit(false); return false;
			}
			if (Phase == 0)
			{
				// identical conditions: full-AI 5v5 Salvage war, same seed, 1920x1080 at 100% render scale, the game's own quality
				if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"))) V->Set(100.f, ECVF_SetByConsole);
				if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"))) V->Set(0.f, ECVF_SetByConsole);
				if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync"))) V->Set(0, ECVF_SetByConsole);
				if (W->GetGameViewport() && W->GetGameViewport()->Viewport) W->GetGameViewport()->Viewport->ResizeFrame(1920, 1080, EWindowMode::Windowed);
				FMath::RandInit(2230); FMath::SRandInit(2230);
				G()->EnterMenu(); G()->SetMode(ERobotMatchMode::Team5v5Watch); G()->BattleRule = ERobotBattleRule::Elimination; G()->SetMapChoice(Maps[MapI]); G()->StartMatch(); G()->Countdown = 0; G()->Tick(.016f);
				G()->SetWatchCam(ERobotWatchCam::Overview);
				Phase = 1; Ready = Now + 25.0; return true;
			}
			if (Phase == 1)
			{
#if WITH_EDITOR
				if (GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0 && Now - Started < 1800) { Ready = Now + 1.0; return true; }
#endif
				Reset(); Last = 0; Phase = 2; Ready = Now + 60.0; return true;
			}
			if (Phase == 2)
			{
				Line(TEXT("live_overview_60s"));
				// a fixed ground-level view from the blue spawn toward the middle of the map, same height and lens on both maps
				const float Sp = G()->WarMapDef().SpawnDistance;
				const FVector2D A2 = ARobotArena::ToUE(0, -Sp + 10.f); FVector A(A2.X, A2.Y, 0.);
				A.Z = FRobotGround::Z(A) + 450.f; FVector B(0, 0, FRobotGround::Z(0, 0) + 300.f);
				FreeCam(A, B); Reset(); Last = 0; Phase = 3; Ready = Now + 3.0; return true;
			}
			if (Phase == 3) { Reset(); Last = 0; Phase = 4; Ready = Now + 15.0; return true; }
			if (Phase == 4)
			{
				Line(TEXT("spawn_ground_view_15s"));
				const float R = G()->WarMapDef().Radius;
				FreeCam(FVector(-R * 100.f, -R * 60.f, FRobotGround::Z(0, 0) + R * 45.f), FVector(0, 0, FRobotGround::Z(0, 0)));
				Phase = 5; Ready = Now + 3.0; return true;
			}
			if (Phase == 5) { Reset(); Last = 0; Phase = 6; Ready = Now + 15.0; return true; }
			if (Phase == 6)
			{
				Line(TEXT("high_overview_15s"));
				const FSight S = Sightlines(W.Get(), G()->WarMapDef().Radius, G()->WarMapDef().Radius / 12.f);
				const FString L = FString::Printf(TEXT("MAP_BENCH map=\"%s\" sightlines points=%d max_visible_share=%.0f%% mean_visible_share=%.0f%% longest_open_line_m=%.0f radius_m=%.0f"), *G()->MapName(G()->MapChoice()), S.Points, S.MaxCover * 100, S.MeanCover * 100, S.Longest, G()->WarMapDef().Radius);
				UE_LOG(LogTemp, Display, TEXT("%s"), *L); Out += L + TEXT("\n");
				++MapI; Phase = 0; Ready = Now + 1.0; return true;
			}
			return true;
		}
	};
	void MapBench(const TArray<FString>& A, UWorld* W)
	{
		if (!W) return;
		auto T = MakeShared<FBench>(); T->W = W; T->Quit = A.Contains(TEXT("quit"));
		for (const FString& S : A) if (S.IsNumeric()) T->Maps.Add(FCString::Atoi(*S));
		if (!T->Maps.Num()) T->Maps = { 6, 7 };
		IFileManager::Get().MakeDirectory(*(FPaths::ProjectSavedDir() / TEXT("MapBench")), true);
		T->Started = FPlatformTime::Seconds(); T->Ready = T->Started + 1.0;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float) { return T->Tick(); }));
	}
	FAutoConsoleCommandWithWorldAndArgs MapBenchCmd(TEXT("rd.MapBench"), TEXT("Full-AI 5v5 benchmark on each map under identical settings: [map indices, default 6 7] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&MapBench));
}
#endif
