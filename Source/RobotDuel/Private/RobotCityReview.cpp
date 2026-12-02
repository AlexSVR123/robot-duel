// Sunshine City: Afterlight - fixed views for looking at the art (development builds only).
//   rd.CityShots [quit] [only N]   loads the city with the robots put away and saves one picture per view to
//                                  Saved/CityReview/NN-name.png
//   rd.CityPoints [old] [quit]     Sector Control's layout measured in the built map: how far each base walks to each
//                                  beacon, how much of one beacon's ring can be seen from another's, how far one sees
//                                  along the boulevard from the crossing; then a picture from straight above
//                                  (Saved/CityReview/points-top.png). old measures the three beacons that stood in a
//                                  row on the road, with the falls taken out of the sight lines.
// Views are given in map metres (x along the boulevard, z toward the red base, h up).
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "RobotArena.h"
#include "RobotCityAir.h"
#include "RobotCityLayout.h"
#include "RobotFireAir.h"
#include "RobotVillageScenery.h"
#include "RobotNav.h"
#include "RobotWar.h"
#include "RobotWarAI.h"
#include "Components/PrimitiveComponent.h"
#include "RobotAutumnWind.h"
#include "EngineUtils.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

#if !UE_BUILD_SHIPPING
namespace
{
	struct FCityView { const TCHAR* Name; FVector Eye, Target; float Fov; };
	// (x, z, h)
	const FCityView GCityViews[] = {
		{ TEXT("overview"), FVector(-70.f, -150.f, 120.f), FVector(0.f, -5.f, 5.f), 62.f },
		{ TEXT("boulevard-east"), FVector(-62.f, -1.5f, 5.5f), FVector(60.f, 1.f, 9.f), 68.f },      // down the road to the broken gate
		{ TEXT("boulevard-west"), FVector(52.f, 2.f, 5.5f), FVector(-70.f, -1.f, 10.f), 68.f },      // into the light, to the station
		{ TEXT("section"), FVector(-48.f, 2.5f, 4.5f), FVector(-48.f, -14.f, 6.5f), 78.f },          // the representative facade, between two street trees
		{ TEXT("bridge"), FVector(-16.f, 4.f, 4.f), FVector(4.f, 0.f, 11.f), 70.f },
		{ TEXT("lift"), FVector(-31.5f, -37.f, 3.2f), FVector(-30.7f, -20.f, 9.f), 80.f },
		{ TEXT("botanical"), FVector(-1.5f, -57.5f, 2.8f), FVector(-2.f, -42.f, 5.5f), 85.f },        // from the flooded car park to the palm house
		{ TEXT("residential"), FVector(-22.f, -40.f, 8.f), FVector(-36.f, -58.f, 13.f), 75.f },
		{ TEXT("east-gate"), FVector(64.f, -3.f, 6.f), FVector(99.f, 4.f, 14.f), 70.f },
		{ TEXT("terrace"), FVector(-22.f, -17.4f, 14.6f), FVector(0.f, -16.8f, 13.4f), 85.f },       // standing on the blue terrace, looking along it
		{ TEXT("tower"), FVector(1.f, -6.f, 15.f), FVector(128.f, -196.f, 100.f), 40.f },               // from the bridge
		{ TEXT("road-close"), FVector(-20.f, -6.5f, 2.2f), FVector(-34.f, -9.5f, 0.2f), 60.f },
		{ TEXT("top"), FVector(0.f, -0.5f, 210.f), FVector(0.f, 0.f, 0.f), 60.f },
		{ TEXT("ramp"), FVector(17.f, -34.f, 5.f), FVector(3.f, -23.3f, 6.5f), 75.f },                // the hall's fallen end from the court
		{ TEXT("station"), FVector(-78.f, 7.f, 5.f), FVector(-99.f, -2.f, 17.f), 80.f },
		{ TEXT("hanging-car"), FVector(86.f, 15.f, 3.5f), FVector(99.f, 6.f, 9.5f), 75.f },
		{ TEXT("from-base"), FVector(0.f, -84.f, 6.f), FVector(0.f, -20.f, 14.f), 75.f },             // what the blue base sees
		{ TEXT("east-court"), FVector(54.f, -47.f, 4.f), FVector(40.f, -40.f, 3.f), 75.f },
		{ TEXT("court-top"), FVector(0.f, -45.5f, 55.f), FVector(0.f, -45.f, 0.f), 60.f },
		{ TEXT("west-court"), FVector(-55.f, -29.f, 4.f), FVector(-60.f, -48.f, 4.f), 78.f },
		{ TEXT("hall-front"), FVector(-13.f, 7.f, 6.f), FVector(-12.f, -14.f, 10.f), 80.f },
		{ TEXT("terrace-above"), FVector(-12.f, -48.f, 42.f), FVector(-12.f, -20.f, 12.f), 55.f },
		{ TEXT("bridge-deck"), FVector(-2.5f, -13.f, 14.8f), FVector(2.f, 14.f, 13.2f), 80.f },      // from the blue terrace across the bridge
		{ TEXT("pavement"), FVector(-70.f, -11.f, 2.4f), FVector(-40.f, -11.5f, 3.f), 70.f },         // a walker's view along the pavement
		{ TEXT("gutter"), FVector(24.f, -6.f, 1.3f), FVector(15.f, -8.4f, 0.1f), 55.f },              // kerb, gully and a settled bowl, close
		{ TEXT("alley"), FVector(11.f, -4.f, 4.f), FVector(11.f, -30.f, 8.f), 75.f },                 // into the east alley, under its gallery
		{ TEXT("red-side"), FVector(24.f, 42.f, 9.f), FVector(34.f, 60.f, 12.f), 78.f },              // the red half's own wound
		{ TEXT("station-stair"), FVector(-96.f, 40.f, 20.f), FVector(-112.f, 16.f, 10.f), 70.f },
		{ TEXT("flood"), FVector(-14.f, -47.f, 2.6f), FVector(4.f, -55.f, 0.4f), 75.f },              // the car park under water
		{ TEXT("outskirts"), FVector(0.f, 60.f, 70.f), FVector(0.f, 240.f, 10.f), 65.f },             // the street grid and blocks beyond the wall
		// Sector Control's layout: the falls across the boulevard, the yards, the passage past the west wing
		{ TEXT("fall-east"), FVector(20.f, -3.f, 5.f), FVector(43.f, -5.f, 3.f), 75.f },                // from the crossing's side: the road is shut
		{ TEXT("fall-gap"), FVector(52.f, -11.f, 4.5f), FVector(67.f, 6.f, 3.f), 78.f },                // between the two east falls, to the far one
		{ TEXT("east-yard"), FVector(53.f, -9.f, 6.f), FVector(58.f, -28.f, 2.f), 80.f },               // into the east yard from the road
		{ TEXT("west-fall"), FVector(-82.f, 6.f, 5.f), FVector(-67.f, -6.f, 3.f), 75.f },               // the west fall from the station end
		{ TEXT("west-passage"), FVector(-82.f, -17.f, 5.f), FVector(-66.f, -35.f, 3.f), 78.f },        // past the shortened wing into the west court
		{ TEXT("falls-top"), FVector(55.f, -0.5f, 75.f), FVector(55.f, 0.f, 0.f), 60.f },
	};	struct FCityReview
	{
		TWeakObjectPtr<UWorld> World; FTimerHandle Timer;
		FString Directory; bool bQuit = false; int32 View = 0, Only = -1; float ReadyAt = 0.f; bool bNext = false;
		void Camera()
		{
			auto* G = World->GetAuthGameMode<ARobotDuelGameMode>(); auto* C = G ? G->FreeInspectionCamera() : nullptr; if (!C) return;
			const FCityView& V = GCityViews[View];
			const FVector Eye(V.Eye.Y * 100.f, V.Eye.X * 100.f, V.Eye.Z * 100.f), Target(V.Target.Y * 100.f, V.Target.X * 100.f, V.Target.Z * 100.f);
			C->SetActorLocationAndRotation(Eye, (Target - Eye).Rotation()); C->GetCameraComponent()->SetFieldOfView(V.Fov);
			C->GetCameraComponent()->PostProcessSettings.bOverride_MotionBlurAmount = true; C->GetCameraComponent()->PostProcessSettings.MotionBlurAmount = 0.f;
			ReadyAt = World->GetTimeSeconds() + (View == 0 || Only >= 0 ? 6.f : 2.5f);
		}
		void Step()
		{
			if (!World.IsValid() || World->GetTimeSeconds() < ReadyAt) return;
			if (bNext) { bNext = false; ++View; Camera(); return; }
#if WITH_EDITOR
			if (GShaderCompilingManager && GShaderCompilingManager->IsCompiling()) return;
#endif
			FScreenshotRequest::RequestScreenshot(Directory / FString::Printf(TEXT("%02d-%s.png"), View, GCityViews[View].Name), false, false);
			UE_LOG(LogTemp, Display, TEXT("CITY_REVIEW view=%d %s"), View, GCityViews[View].Name);
			for (TActorIterator<ARobotCityAir> It(World.Get()); It; ++It)
			{
				int32 Act = 0; const int32 N = It->Alive(&Act);
				const ARobotAutumnWind* Wn = ARobotAutumnWind::Find(World.Get());
				UE_LOG(LogTemp, Display, TEXT("CITY_AIR view=%d sprites=%d emitters=%d leaves=%d"), View, N, Act, Wn ? Wn->LeavesAlive() : -1);
			}
			if (Only < 0 && View + 1 < int32(UE_ARRAY_COUNT(GCityViews))) { bNext = true; ReadyAt = World->GetTimeSeconds() + 0.2f; return; }
			World->GetTimerManager().ClearTimer(Timer);
			if (bQuit) { FTimerHandle Exit; World->GetTimerManager().SetTimer(Exit, [] { FPlatformMisc::RequestExit(false); }, 0.6f, false); }
		}
	};
	TSharedPtr<FCityReview> GCityReview;
	void CityShots(const TArray<FString>& Args, UWorld* W)
	{
		auto* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr; if (!G) return;
		G->EnterMenu(); G->SetMode(ERobotMatchMode::Watch); G->SetMapChoice(2);
		G->State = ERobotMatchState::Fight; G->SetSimulationSpeed(1.f); URobotCombatSubsystem::Get(W)->bFighting = false;
		for (ARobotPawn* R : G->Robots)
		{
			if (!R) continue; R->bSafe = true; R->SetActorTickEnabled(false); R->SetActorHiddenInGame(!Args.Contains(TEXT("robots")));
			if (auto* M = URobotModuleComponent::Of(R)) { M->SetComponentTickEnabled(false); for (ARobotDrone* D : M->Drones) if (IsValid(D)) D->Destroy(); M->Drones.Reset(); }
		}
		G->SetWatchCam(ERobotWatchCam::Free);
		if (auto* PC = W->GetFirstPlayerController()) if (PC->GetHUD()) PC->GetHUD()->bShowHUD = false;
		auto R = MakeShared<FCityReview>(); R->World = W; R->bQuit = Args.Contains(TEXT("quit"));
		const int32 Oi = Args.IndexOfByKey(TEXT("only"));
		if (Oi != INDEX_NONE && Args.IsValidIndex(Oi + 1)) { R->Only = FMath::Clamp(FCString::Atoi(*Args[Oi + 1]), 0, int32(UE_ARRAY_COUNT(GCityViews)) - 1); R->View = R->Only; }
		R->Directory = FPaths::ProjectSavedDir() / TEXT("CityReview"); IFileManager::Get().MakeDirectory(*R->Directory, true);
		GCityReview = R; R->Camera(); W->GetTimerManager().SetTimer(R->Timer, [R] { R->Step(); }, 0.05f, true);
	}
	// ---- rd.CityLive [seconds] [quit]: a full-AI 3v3 on the city, watched for robots that stop moving. Not a balance
	// test: it only shows whether the map's new solid things (lift shafts, ramp feet, gate piers) trap the AI.
	struct FCityLive
	{
		TWeakObjectPtr<UWorld> World; FTimerHandle Timer;
		float Until = 60.f, NextAt = 0.f, Started = 0.f; bool bQuit = false;
		TArray<FVector> Last; TArray<float> Still, StillMax;
		void Step()
		{
			if (!World.IsValid()) return;
			auto* G = World->GetAuthGameMode<ARobotDuelGameMode>(); if (!G) return;
			const float Now = World->GetTimeSeconds() - Started;
			if (Now < NextAt) return;
			NextAt += 4.f;
			int32 Shots = 0, Fired = 0, Alive = 0;
			for (int32 I = 0; I < G->Robots.Num(); ++I)
			{
				ARobotPawn* R = G->Robots[I].Get(); if (!R) continue;
				if (!Last.IsValidIndex(I)) { Last.SetNum(I + 1); Still.SetNum(I + 1); StillMax.SetNum(I + 1); Last[I] = R->GetActorLocation(); }
				const FVector P = R->GetActorLocation();
				const float Moved = FVector::Dist2D(P, Last[I]) * 0.01f;
				// the nearest living enemy: a robot that stands still in a fight is not stuck
				float Near = 1.e6f;
				for (const auto& O : G->Robots) if (O.Get() && O->Team != R->Team && !O->IsOut()) Near = FMath::Min(Near, FVector::Dist2D(P, O->GetActorLocation()) * 0.01f);
				if (!R->IsOut() && Moved < 1.5f && Near > 45.f) Still[I] += 4.f; else Still[I] = 0.f;
				StillMax[I] = FMath::Max(StillMax[I], Still[I]);
				Last[I] = P;
				Shots += R->Tally.Shots; if (R->Tally.Shots > 0) ++Fired; if (!R->IsOut()) ++Alive;
				UE_LOG(LogTemp, Display, TEXT("CITY_LIVE t=%.0f %s team=%d at=(%.0f, %.0f) moved=%.1f m enemy=%.0f m shots=%d%s%s"), Now, *R->RobotName, R->Team, P.Y * 0.01f, P.X * 0.01f, Moved, Near, R->Tally.Shots,
					R->IsOut() ? TEXT(" OUT") : TEXT(""), Still[I] >= 12.f ? TEXT(" STILL") : TEXT(""));
			}
			if (Now >= Until || Alive <= 3)
			{
				float Worst = 0.f; for (float S : StillMax) Worst = FMath::Max(Worst, S);
				UE_LOG(LogTemp, Display, TEXT("CITY_LIVE_COMPLETE seconds=%.0f shots=%d robots_that_fired=%d alive=%d longest_standstill_away_from_enemies=%.0f s"), Now, Shots, Fired, Alive, Worst);
				World->GetTimerManager().ClearTimer(Timer);
				if (bQuit) { FTimerHandle Exit; World->GetTimerManager().SetTimer(Exit, [] { FPlatformMisc::RequestExit(false); }, 0.4f, false); }
			}
		}
	};
	TSharedPtr<FCityLive> GCityLive;
	void CityLive(const TArray<FString>& Args, UWorld* W)
	{
		auto* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr; if (!G) return;
		G->EnterMenu(); G->SetMode(ERobotMatchMode::Team3v3Watch); G->SetMapChoice(2);
		G->StartMatch(); G->FinishPerks(); G->Countdown = 0.f; G->Tick(0.016f);
		auto T = MakeShared<FCityLive>(); T->World = W; T->bQuit = Args.Contains(TEXT("quit")); T->Started = W->GetTimeSeconds();
		for (const FString& A : Args) if (A.IsNumeric()) T->Until = FCString::Atof(*A);
		GCityLive = T; W->GetTimerManager().SetTimer(T->Timer, [T] { T->Step(); }, 0.25f, true);
	}
	// ---- rd.CityPoints [old] [quit]
	struct FCityPoint { FString Name; FVector2D C; float R; };
	struct FCityPoints
	{
		TWeakObjectPtr<UWorld> World; FTimerHandle Timer;
		bool bQuit = false, bShot = false; float ReadyAt = 0.f; FString File;
		void Step()
		{
			if (!World.IsValid() || World->GetTimeSeconds() < ReadyAt) return;
#if WITH_EDITOR
			if (GShaderCompilingManager && GShaderCompilingManager->IsCompiling()) return;
#endif
			if (!bShot)
			{
				bShot = true; ReadyAt = World->GetTimeSeconds() + 1.5f;
				if (!FParse::Param(FCommandLine::Get(), TEXT("nullrhi"))) FScreenshotRequest::RequestScreenshot(File, false, false);
				return;
			}
			World->GetTimerManager().ClearTimer(Timer);
			UE_LOG(LogTemp, Display, TEXT("CITY_POINTS_COMPLETE"));
			if (bQuit) { FTimerHandle Exit; World->GetTimerManager().SetTimer(Exit, [] { FPlatformMisc::RequestExit(false); }, 0.6f, false); }
		}
	};
	TSharedPtr<FCityPoints> GCityPoints;
	void CityPoints(const TArray<FString>& Args, UWorld* W)
	{
		auto* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr; if (!G) return;
		G->EnterMenu(); G->SetMode(ERobotMatchMode::Team3v3Watch); G->SetMapChoice(2); G->BattleRule = ERobotBattleRule::SectorControl;
		G->StartMatch(); G->FinishPerks(); G->Countdown = 0.f; G->Tick(0.016f);
		ARobotWar* War = G->War; if (!War) return;
		// everybody stays at home: this looks at the map, not at a match
		G->State = ERobotMatchState::Fight; G->SetSimulationSpeed(1.f); URobotCombatSubsystem::Get(W)->bFighting = false;
		for (ARobotWarAI* P : War->Pilots) if (P) P->SetActorTickEnabled(false);
		for (ARobotPawn* R : G->Robots) if (R) { R->bSafe = true; R->SetActorTickEnabled(false); R->SetActorHiddenInGame(true); }
		const bool bOld = Args.Contains(TEXT("old"));
		TArray<FCityPoint> Pts;
		if (bOld)
		{
			const float Across = G->WarMapDef().Radius * 0.48f; // what ARobotWar::BuildSectorZones put there before the map had beacons of its own
			Pts.Add({ TEXT("West relay"), FVector2D(-Across, 0.f), 12.f }); Pts.Add({ TEXT("Central relay"), FVector2D(0.f, 0.f), 12.f }); Pts.Add({ TEXT("East relay"), FVector2D(Across, 0.f), 12.f });
		}
		else
			for (int32 I = 0; I < War->PointZones.Num(); ++I)
				if (War->ZoneList().IsValidIndex(War->PointZones[I])) { const FWarZone& Z = War->ZoneList()[War->PointZones[I]]; Pts.Add({ Z.Name, FVector2D(Z.CX, Z.CZ), Z.R }); }
		// sight: straight lines at a robot's chest height; trees' leaves do not count (they hide, they do not stop a shot)
		FCollisionQueryParams Q(SCENE_QUERY_STAT(CityPoints), false);
		for (ARobotPawn* R : G->Robots) if (R) Q.AddIgnoredActor(R);
		int32 Falls = 0;
		if (ARobotArena* Arena = ARobotArena::Find(W))
		{
			TInlineComponentArray<UPrimitiveComponent*> Comps; Arena->GetComponents(Comps);
			for (UPrimitiveComponent* C : Comps) if (C && C->ComponentHasTag(TEXT("CityFall"))) { ++Falls; if (bOld) Q.AddIgnoredComponent(C); }
		}
		auto At = [](const FVector2D& P, float H) { const FVector2D U = ARobotArena::ToUE(P.X, P.Y); return FVector(U.X, U.Y, FRobotGround::Z(U.X, U.Y) + H * 100.f); };
		auto Sees = [&](const FVector2D& A, const FVector2D& B)
		{
			// a chest sees a chest or a cockpit
			return !W->LineTraceTestByChannel(At(A, 3.8f), At(B, 3.8f), ECC_Visibility, Q) || !W->LineTraceTestByChannel(At(A, 3.8f), At(B, 4.8f), ECC_Visibility, Q);
		};
		auto Standing = [&](const FCityPoint& P)
		{
			TArray<FVector2D> Out;
			for (int32 Ring = 0; Ring < 3; ++Ring)
			{
				const int32 N = Ring == 0 ? 1 : Ring == 1 ? 8 : 14; const float Rr = P.R * (Ring == 0 ? 0.f : Ring == 1 ? 0.5f : 0.92f);
				for (int32 K = 0; K < N; ++K)
				{
					const float A = K * 2.f * PI / N;
					const FVector2D S = P.C + FVector2D(FMath::Cos(A), FMath::Sin(A)) * Rr;
					if (!FRobotNav::IsBlocked(W, ARobotArena::ToUE(S.X, S.Y))) Out.Add(S);
				}
			}
			return Out;
		};
		UE_LOG(LogTemp, Display, TEXT("CITY_POINTS layout=%s beacons=%d fall_blocks=%d%s"), bOld ? TEXT("old") : TEXT("new"), Pts.Num(), Falls, bOld ? TEXT(" (left out of the sight lines)") : TEXT(""));
		for (const FCityPoint& P : Pts)
		{
			const FVector2D U = ARobotArena::ToUE(P.C.X, P.C.Y);
			UE_LOG(LogTemp, Display, TEXT("CITY_POINTS beacon \"%s\" at x=%.0f z=%.0f ring=%.0f m: walk from the blue base %.0f m, from the red base %.0f m"), *P.Name, P.C.X, P.C.Y, P.R,
				FRobotNav::PathLength(W, War->Bases[0], U), FRobotNav::PathLength(W, War->Bases[1], U));
		}
		for (int32 I = 0; I < Pts.Num(); ++I)
			for (int32 J = I + 1; J < Pts.Num(); ++J)
			{
				const TArray<FVector2D> A = Standing(Pts[I]), B = Standing(Pts[J]);
				int32 Clear = 0;
				for (const FVector2D& Pa : A) for (const FVector2D& Pb : B) if (Sees(Pa, Pb)) ++Clear;
				const int32 Total = A.Num() * B.Num();
				UE_LOG(LogTemp, Display, TEXT("CITY_POINTS sight \"%s\" <-> \"%s\": %d of %d lines clear (%.0f%%), walk between them %.0f m"), *Pts[I].Name, *Pts[J].Name, Clear, Total, Total ? 100.f * Clear / Total : 0.f,
					FRobotNav::PathLength(W, ARobotArena::ToUE(Pts[I].C.X, Pts[I].C.Y), ARobotArena::ToUE(Pts[J].C.X, Pts[J].C.Y)));
			}
		// how far one sees along the street from the crossing, on five lines across its width
		for (float Dir : { -1.f, 1.f })
		{
			FString Line;
			for (float Z : { -11.f, -5.f, 0.f, 5.f, 11.f })
			{
				FHitResult Hit;
				const FVector A = At(FVector2D(0.f, Z), 3.8f), B = At(FVector2D(Dir * 104.f, Z), 3.8f);
				const float Far = W->LineTraceSingleByChannel(Hit, A, B, ECC_Visibility, Q) ? Hit.Distance * 0.01f : 104.f;
				Line += FString::Printf(TEXT(" z=%.0f: %.0f m"), Z, Far);
			}
			UE_LOG(LogTemp, Display, TEXT("CITY_POINTS view along the road from the crossing to the %s:%s"), Dir < 0.f ? TEXT("west") : TEXT("east"), *Line);
		}
		// the picture from straight above (the beacons' rings are the map's own markers)
		G->SetWatchCam(ERobotWatchCam::Free);
		if (auto* PC = W->GetFirstPlayerController()) if (PC->GetHUD()) PC->GetHUD()->bShowHUD = false;
		if (auto* C = G->FreeInspectionCamera())
		{
			const FVector Eye(-50.f, 0.f, 21000.f);
			C->SetActorLocationAndRotation(Eye, (FVector::ZeroVector - Eye).Rotation()); C->GetCameraComponent()->SetFieldOfView(60.f);
			C->GetCameraComponent()->PostProcessSettings.bOverride_MotionBlurAmount = true; C->GetCameraComponent()->PostProcessSettings.MotionBlurAmount = 0.f;
		}
		auto T = MakeShared<FCityPoints>(); T->World = W; T->bQuit = Args.Contains(TEXT("quit")); T->ReadyAt = W->GetTimeSeconds() + 7.f;
		const FString Dir = FPaths::ProjectSavedDir() / TEXT("CityReview"); IFileManager::Get().MakeDirectory(*Dir, true);
		T->File = Dir / (bOld ? TEXT("points-top-old.png") : TEXT("points-top.png"));
		GCityPoints = T; W->GetTimerManager().SetTimer(T->Timer, [T] { T->Step(); }, 0.05f, true);
	}
	FAutoConsoleCommandWithWorldAndArgs CityPointsCmd(TEXT("rd.CityPoints"), TEXT("Sunshine City: measures the Sector Control layout (walks, sight between beacons, views along the road) and saves a picture from above. [old] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CityPoints));
	// ---- rd.CityPhysics [quit]: the shared systems on the city (no gameplay changes): the map's wind actor, the fire's
	// wind (RobotFireAir) following it, living trees registered, a tree catching fire from heat, a blast shaking leaves
	// off into the air. Run rendered (-RenderOffscreen): the flying leaves are Niagara particles.
	struct FCityPhysics
	{
		TWeakObjectPtr<UWorld> World; FTimerHandle Timer;
		bool bQuit = false; int32 Phase = 0, Passed = 0, Failed = 0, LeavesBefore = 0; float At = 0.f;
		void Check(bool bGood, const FString& What) { bGood ? ++Passed : ++Failed; UE_LOG(LogTemp, Display, TEXT("CITY_PHYSICS %s: %s"), bGood ? TEXT("PASS") : TEXT("FAIL"), *What); }
		void Step()
		{
			if (!World.IsValid()) return;
			UWorld* W = World.Get();
			const float Now = W->GetTimeSeconds();
			if (Now < At) return;
			ARobotVillageScenery* S = ARobotVillageScenery::Get();
			ARobotAutumnWind* Wind = ARobotAutumnWind::Find(W);
			// a pavement tree on the blue side: map (-54, -11.9)
			const FVector Tree(-1190.f, -5400.f, FRobotGround::Z(-1190.f, -5400.f));
			if (Phase == 0)
			{
				Check(S && S->bCity && S->bAutumn, TEXT("the city's ground is the shared scenery (bCity + bAutumn)"));
				Check(Wind != nullptr, TEXT("the shared wind actor (ARobotAutumnWind) runs on the city"));
				if (Wind)
				{
					const FVector2D Wd = RobotCity::WindDir(); const FVector Expect = FVector(Wd.Y, Wd.X, 0.f).GetSafeNormal();
					Check(FVector::DotProduct(Wind->Direction(), Expect) > 0.99f, FString::Printf(TEXT("it blows the city's way (dir %s)"), *Wind->Direction().ToString()));
					const FVector Fire = RobotFireAir::Wind(W);
					Check(Fire.Size() > 0.5f && FVector::DotProduct(Fire.GetSafeNormal(), Wind->Direction()) > 0.99f, FString::Printf(TEXT("fire and smoke take the same wind (RobotFireAir %.1f m/s)"), Fire.Size()));
					// open road vs the lee of the east boulevard block (map (33, -20) seen from the west)
					const float Open = Wind->StrengthAt(FVector(0.f, -2000.f, 200.f)), Lee = Wind->StrengthAt(FVector(-2000.f, 5000.f, 200.f));
					Check(Lee < Open, FString::Printf(TEXT("the blocks shelter what is behind them (open %.2f, lee %.2f)"), Open, Lee));
				}
				if (S)
				{
					TArray<ARobotVillageScenery::FLeafSource> Src; S->LeafSources(FVector::ZeroVector, 15000.f, Src);
					Check(Src.Num() > 60, FString::Printf(TEXT("living trees inside the wall: %d crowns in leaf"), Src.Num()));
				}
				// the camera near the test tree, so the leaves are drawn and simulated there
				if (auto* G = W->GetAuthGameMode<ARobotDuelGameMode>()) if (auto* C = G->FreeInspectionCamera())
					C->SetActorLocationAndRotation(Tree + FVector(900.f, 600.f, 500.f), (Tree + FVector(0.f, 0.f, 400.f) - (Tree + FVector(900.f, 600.f, 500.f))).Rotation());
				Phase = 1; At = Now + 4.f; return;
			}
			if (Phase == 1)
			{
				LeavesBefore = Wind ? Wind->LeavesAlive() : 0;
				// a heavy shell bursting at the tree's foot: leaves off the crown and up off the ground
				FRobotGround::Blast(Tree + FVector(150.f, 0.f, 60.f), 4.f, 400.f);
				Phase = 2; At = Now + 0.6f; return;
			}
			if (Phase == 2)
			{
				const int32 After = Wind ? Wind->LeavesAlive() : 0;
				Check(After > LeavesBefore, FString::Printf(TEXT("a blast throws leaves into the air (%d -> %d particles)"), LeavesBefore, After));
				const int32 Before = S ? S->BurningTrees() : 0;
				FRobotGround::Heat(Tree + FVector(0.f, 0.f, 200.f), 2.f, 5.f);
				Check(S && S->BurningTrees() > Before, FString::Printf(TEXT("flame sets a city tree alight (%d burning)"), S ? S->BurningTrees() : 0));
				Phase = 3; At = Now + 6.f; return;
			}
			if (Phase == 3)
			{
				Check(S && S->BurningTrees() > 0, TEXT("it is still burning six seconds later"));
				UE_LOG(LogTemp, Display, TEXT("CITY_PHYSICS_COMPLETE passed=%d failed=%d"), Passed, Failed);
				W->GetTimerManager().ClearTimer(Timer);
				if (bQuit) { FTimerHandle Exit; W->GetTimerManager().SetTimer(Exit, [] { FPlatformMisc::RequestExit(false); }, 0.4f, false); }
				Phase = 4;
			}
		}
	};
	TSharedPtr<FCityPhysics> GCityPhysics;
	void CityPhysics(const TArray<FString>& Args, UWorld* W)
	{
		auto* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr; if (!G) return;
		G->EnterMenu(); G->SetMode(ERobotMatchMode::Watch); G->SetMapChoice(2);
		G->State = ERobotMatchState::Fight; URobotCombatSubsystem::Get(W)->bFighting = false;
		for (ARobotPawn* R : G->Robots) if (R) { R->bSafe = true; R->SetActorTickEnabled(false); R->SetActorHiddenInGame(true); }
		G->SetWatchCam(ERobotWatchCam::Free);
		auto T = MakeShared<FCityPhysics>(); T->World = W; T->bQuit = Args.Contains(TEXT("quit")); T->At = W->GetTimeSeconds() + 3.f;
		GCityPhysics = T; W->GetTimerManager().SetTimer(T->Timer, [T] { T->Step(); }, 0.1f, true);
	}
	FAutoConsoleCommandWithWorldAndArgs CityPhysicsCmd(TEXT("rd.CityPhysics"), TEXT("Sunshine City: checks the shared wind, fire wind, living trees, tree fire and flying leaves on the city. [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CityPhysics));
	FAutoConsoleCommandWithWorldAndArgs CityLiveCmd(TEXT("rd.CityLive"), TEXT("Sunshine City: a full-AI 3v3 watched for robots that stop moving away from any enemy. [seconds] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CityLive));
	FAutoConsoleCommandWithWorldAndArgs CityShotsCmd(TEXT("rd.CityShots"), TEXT("Sunshine City: Afterlight art views: [quit] [only N] [robots]. Pictures go to Saved/CityReview."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CityShots));
}
#endif
