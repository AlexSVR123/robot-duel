// Village (Alesino) console commands:
//   rd.Alesino [player] [duel] [3v3] [5v5] [elim] [menu]   start the map (full-AI 3v3 Sector Control by default)
//   rd.AlesinoWind [calm|gust|auto]                 hold the wind calm, hold one long gust, or let it blow
//   rd.AlesinoShots [folder] [world] [land] [calm|gust] [quit]
//                                                   fixed views without the HUD, robots hidden. world = the sixteen
//                                                   poses used before and after the autumn rework; land = the new
//                                                   map's landmarks (Saved/AlesinoReview/<folder>)
//   rd.AlesinoBench [label] [quit]                  full-AI 5v5 (ten robots): 40 s following a robot; then a fixed
//                                                   wide camera and the same camera zoomed in 2.5x, each 20 s in
//                                                   calm air and 20 s in a held gust: frame time median and p95,
//                                                   GPU / game / render thread, draws, primitives, memory, leaves
//                                                   in the air (appended to Saved/AlesinoReview/bench.txt)
#include "RobotDuelGameMode.h"
#include "RobotDuelHUD.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "RobotWar.h"
#include "RobotArena.h"
#include "RobotAutumnWind.h"
#include "RobotVillageScenery.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformMemory.h"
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
	void AlesinoLaunch(const TArray<FString>& A, UWorld* W)
	{
		if (auto* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr)
		{
			G->EnterMenu(); G->SetMapChoice(3);
			const bool bPlayer = A.Contains(TEXT("player")), b5 = A.Contains(TEXT("5v5")), b1 = A.Contains(TEXT("duel"));
			if (!G->IsOnlineHost())
				G->SetMode(b1 ? (bPlayer ? ERobotMatchMode::VsAI : ERobotMatchMode::Watch) : b5 ? (bPlayer ? ERobotMatchMode::Team5v5 : ERobotMatchMode::Team5v5Watch) : (bPlayer ? ERobotMatchMode::Team3v3 : ERobotMatchMode::Team3v3Watch));
			G->BattleRule = A.Contains(TEXT("elim")) ? ERobotBattleRule::Elimination : ERobotBattleRule::SectorControl;
			if (!A.Contains(TEXT("menu"))) G->StartMatch();
		}
	}
	FAutoConsoleCommandWithWorldAndArgs AlesinoPlay(TEXT("rd.Alesino"), TEXT("Village (Alesino): [player] [duel] [3v3] [5v5] [elim] [menu]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AlesinoLaunch));
}

#if !UE_BUILD_SHIPPING
namespace
{
	/** map metres (x up the street to the north-west, z across it toward the red base) lifted Up metres above the ground there */
	FVector AlG(float X, float Z, float Up) { FVector P(Z * 100.f, X * 100.f, 0.f); P.Z = FRobotGround::Z(P) + Up * 100.f; return P; }
	FString AlDir() { const FString D = FPaths::ProjectSavedDir() / TEXT("AlesinoReview"); IFileManager::Get().MakeDirectory(*D, true); return D; }
	void AlWind(UWorld* W, int32 Forced) { if (ARobotAutumnWind* Wn = ARobotAutumnWind::Find(W)) Wn->Forced = Forced; }

	void AlesinoWind(const TArray<FString>& A, UWorld* W)
	{
		AlWind(W, A.Contains(TEXT("calm")) ? 0 : A.Contains(TEXT("gust")) ? 1 : -1);
		if (const ARobotAutumnWind* Wn = ARobotAutumnWind::Find(W))
			UE_LOG(LogTemp, Display, TEXT("ALESINO_WIND forced=%d gust_clock=%.1f base=%.2f gust=%.2f leaves=%d budget=%.0f"), Wn->Forced, Wn->GustClock, Wn->BaseNow, Wn->GustNow, Wn->LeavesAlive(), Wn->LeafBudgetNow());
	}
	FAutoConsoleCommandWithWorldAndArgs AlesinoWindCmd(TEXT("rd.AlesinoWind"), TEXT("Village (Alesino): the wind. [calm|gust|auto]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AlesinoWind));

	struct FAlesinoBase
	{
		TWeakObjectPtr<UWorld> W; int32 Phase = 0; bool Quit = false; double Ready = 0, Started = 0;
		ARobotDuelGameMode* G() const { return W->GetAuthGameMode<ARobotDuelGameMode>(); }
		void Start(ERobotMatchMode Mode, bool bHud = false)
		{
			FMath::RandInit(4807); FMath::SRandInit(4807);
			G()->EnterMenu(); G()->SetMode(Mode); G()->BattleRule = ERobotBattleRule::SectorControl; G()->SetMapChoice(3); G()->StartMatch(); G()->Countdown = 0; G()->Tick(.016f);
			if (auto* PC = W->GetFirstPlayerController()) if (PC->GetHUD()) PC->GetHUD()->bShowHUD = bHud;
		}
		/** art shots: nobody on the map, nothing firing */
		void HideRobots()
		{
			if (auto* C = URobotCombatSubsystem::Get(W.Get())) C->bFighting = false;
			for (ARobotPawn* R : G()->Robots)
			{
				if (!R) continue;
				R->bSafe = true; R->SetActorTickEnabled(false); R->SetActorHiddenInGame(true);
				if (auto* M = URobotModuleComponent::Of(R)) { M->SetComponentTickEnabled(false); for (ARobotDrone* D : M->Drones) if (IsValid(D)) D->Destroy(); M->Drones.Reset(); }
			}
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

	// ------------------------------------------------------------------ shots
	struct FAlesinoView { const TCHAR* Name; FVector3f Eye, Look; float Fov; };
	/** World cameras: fixed poses in map metres, the same before and after the rework. */
	const FAlesinoView GWorldViews[] = {
		{ TEXT("w00-overview"), { -100.f, -85.f, 78.f }, { 0.f, 0.f, 3.f }, 65.f },
		{ TEXT("w01-street"), { 18.f, -7.f, 6.5f }, { -16.f, -27.f, 3.2f }, 70.f },
		{ TEXT("w02-courtyard"), { -45.f, 65.f, 6.5f }, { -29.f, 42.f, 3.5f }, 70.f },
		{ TEXT("w03-church-road"), { 40.f, 2.f, 5.f }, { 57.f, -13.f, 8.f }, 70.f },
		{ TEXT("w04-church-field"), { 20.f, -45.f, 7.f }, { 57.f, -13.f, 9.f }, 60.f },
		{ TEXT("w05-main-road-east"), { -50.f, 0.f, 6.f }, { 60.f, 0.f, 2.f }, 70.f },
		{ TEXT("w06-main-road-west"), { 70.f, 3.f, 6.f }, { -40.f, 0.f, 2.f }, 70.f },
		{ TEXT("w07-greenhouses"), { -20.f, 60.f, 6.f }, { 5.f, 43.f, 2.f }, 70.f },
		{ TEXT("w08-big-house"), { -50.f, 25.f, 6.f }, { -29.5f, 41.8f, 3.f }, 70.f },
		{ TEXT("w09-old-village"), { -75.f, -5.f, 6.f }, { -96.f, 15.f, 3.f }, 70.f },
		{ TEXT("w10-cottages-loop"), { 10.f, -25.f, 6.f }, { 33.f, -50.f, 2.f }, 70.f },
		{ TEXT("w11-tree-close"), { -48.f, -1.f, 3.f }, { -54.7f, -5.5f, 6.f }, 70.f },
		{ TEXT("w12-car-and-pole"), { 17.f, 3.f, 3.f }, { 27.f, -4.5f, 1.5f }, 60.f },
		{ TEXT("w13-blue-base"), { 0.f, -97.f, 8.f }, { 0.f, -40.f, 3.f }, 70.f },
		{ TEXT("w14-red-base"), { 0.f, 97.f, 8.f }, { 0.f, 40.f, 3.f }, 70.f },
		{ TEXT("w15-plan-top-down"), { 0.f, 0.5f, 265.f }, { 0.f, 0.f, 0.f }, 46.f },
	};
	/** Landmark cameras of the autumn map (map metres: x north-west along Tsentralnaya, z toward the red base). */
	const FAlesinoView GLandViews[] = {
		{ TEXT("l00-overview"), { 70.f, 100.f, 75.f }, { 0.f, -5.f, 0.f }, 62.f },
		{ TEXT("l01-church-photo"), { -37.5f, 7.5f, 1.8f }, { -26.5f, -13.5f, 7.5f }, 58.f },
		{ TEXT("l02-church-north-side"), { -7.f, -1.5f, 3.f }, { -27.f, -15.f, 6.5f }, 58.f },
		{ TEXT("l03-church-door"), { -29.5f, 3.f, 2.6f }, { -27.f, -9.f, 4.6f }, 65.f },
		{ TEXT("l04-street-north-west"), { -72.f, 1.2f, 2.3f }, { 10.f, 0.f, 2.6f }, 62.f },
		{ TEXT("l05-street-south-east"), { 78.f, -1.f, 2.3f }, { 0.f, 0.f, 2.2f }, 62.f },
		{ TEXT("l06-new-cottages"), { 20.f, -38.f, 3.f }, { 40.f, -31.f, 3.f }, 65.f },
		{ TEXT("l07-turning-loop"), { 22.f, -92.f, 6.f }, { 0.f, -72.f, 1.5f }, 65.f },
		{ TEXT("l08-greenhouse-farm"), { 30.f, 40.f, 5.f }, { 10.f, 52.f, 1.8f }, 65.f },
		{ TEXT("l09-greenhouse-close"), { 9.5f, 43.5f, 2.f }, { 17.f, 49.f, 1.6f }, 60.f },
		{ TEXT("l10-big-house"), { 62.f, 23.f, 5.f }, { 43.f, 50.f, 3.6f }, 56.f },
		{ TEXT("l11-old-house-yard"), { 83.f, 13.f, 2.2f }, { 74.f, 28.f, 2.6f }, 60.f },
		{ TEXT("l12-tree-close"), { 31.f, 2.5f, 1.8f }, { 26.f, 6.4f, 6.5f }, 62.f },
		{ TEXT("l13-road-and-leaves"), { 44.f, -1.2f, 1.3f }, { 33.f, 3.6f, 0.2f }, 58.f },
		{ TEXT("l14-car-and-pole"), { 9.f, 4.f, 2.f }, { -1.f, -4.5f, 2.f }, 62.f },
		{ TEXT("l15-red-base"), { -22.f, 97.f, 7.f }, { 0.f, 78.f, 1.5f }, 65.f },
		{ TEXT("l16-fire-pond"), { -40.f, -1.5f, 3.f }, { -51.5f, -12.f, 0.f }, 62.f },
		{ TEXT("l17-service-lane"), { -2.5f, 15.f, 2.f }, { -1.5f, 60.f, 1.f }, 62.f },
		{ TEXT("l18-house-wall-close"), { 13.f, 7.2f, 1.8f }, { 9.f, 12.4f, 1.9f }, 50.f },
		{ TEXT("l19-plan-top-down"), { 0.f, 0.5f, 265.f }, { 0.f, 0.f, 0.f }, 46.f },
		{ TEXT("l20-church-from-meadow"), { -62.f, -40.f, 3.f }, { -27.f, -15.f, 7.f }, 50.f },
		{ TEXT("l21-birch-close"), { -11.5f, -20.f, 1.8f }, { -15.4f, -26.3f, 7.f }, 62.f },
		{ TEXT("l22-leaves-on-the-ground"), { 34.f, 6.2f, 0.75f }, { 36.6f, 3.3f, 0.f }, 52.f },
	};

	struct FAlesinoShots : FAlesinoBase
	{
		int32 View = 0, Forced = -1; FString Dir; TArray<FAlesinoView> Views;
		void Use(const FAlesinoView& V) { Camera(AlG(V.Eye.X, V.Eye.Y, V.Eye.Z), AlG(V.Look.X, V.Look.Y, V.Look.Z), V.Fov); }
		void Shot(const FString& Name) { FScreenshotRequest::RequestScreenshot(Dir / (Name + TEXT(".png")), false, false); UE_LOG(LogTemp, Display, TEXT("ALESINO_SHOT %s"), *Name); }
		bool Tick()
		{
			if (!W.IsValid()) return false;
			const double Now = FPlatformTime::Seconds();
			if (Now < Ready) return true;
			switch (Phase)
			{
			case 0:
				if (W->GetGameViewport() && W->GetGameViewport()->Viewport) W->GetGameViewport()->Viewport->ResizeFrame(1920, 1080, EWindowMode::Windowed);
				Start(ERobotMatchMode::Team3v3Watch); HideRobots(); AlWind(W.Get(), Forced); Use(Views[0]); Phase = 1; Ready = Now + 12.0; return true;
			case 1: if (Compiling(Now)) { Ready = Now + 1.0; return true; } HideRobots(); AlWind(W.Get(), Forced); Phase = 2; Ready = Now + 5.0; return true;
			case 2: Shot(Views[View].Name); Phase = 3; Ready = Now + 0.7; return true;
			case 3:
				if (++View >= Views.Num()) { Phase = bLand ? 4 : 9; return true; }
				Use(Views[View]); Phase = 2; Ready = Now + 4.0; return true;
			case 4:
				// the van and the pole on the street after a robot has been through them: the wreck, the pole down, its wires on the ground
				if (ARobotArena* A = ARobotArena::Find(W.Get()))
				{
					const FVector At = AlG(0.2f, -3.7f, 0.f);
					for (int32 Kind : { 1, 2 })
					{
						int32 Best = INDEX_NONE; float Bd = 1e12f;
						for (int32 i = 0; i < A->NumBreakables(); ++i) if (A->BreakKind(i) == Kind) { const float D = FVector::DistSquared2D(A->BreakLoc(i), At); if (D < Bd) { Bd = D; Best = i; } }
						if (UStaticMeshComponent* C = A->BreakPiece(Best)) for (int32 k = 0; k < 4; ++k) A->HitStructure(C, 200.f, A->BreakLoc(Best) + FVector(0.f, 0.f, 80.f), FVector(0.f, -1.f, 0.f));
					}
				}
				Camera(AlG(9.f, 4.f, 2.f), AlG(-1.f, -4.5f, 2.f), 62.f); Phase = 5; Ready = Now + 5.0; return true;
			case 5: Shot(TEXT("l23-car-and-pole-after")); Phase = 6; Ready = Now + 0.7; return true;
			case 6: Camera(AlG(13.f, 9.f, 4.5f), AlG(-4.f, -4.5f, 0.5f), 55.f); Phase = 7; Ready = Now + 3.5; return true;
			case 7: Shot(TEXT("l24-wires-on-the-ground")); Phase = 8; Ready = Now + 0.7; return true;
			default: Done(TEXT("ALESINO_SHOTS_COMPLETE")); return false;
			}
		}
		bool bLand = false;
	};
	void AlesinoShots(const TArray<FString>& A, UWorld* W)
	{
		if (!W) return;
		auto T = MakeShared<FAlesinoShots>(); T->W = W; T->Quit = A.Contains(TEXT("quit"));
		static const TCHAR* Words[] = { TEXT("quit"), TEXT("world"), TEXT("land"), TEXT("calm"), TEXT("gust") };
		FString Folder = TEXT("shots");
		for (const FString& S : A) { bool bWord = false; for (const TCHAR* Wd : Words) bWord |= S == Wd; if (!bWord) { Folder = S; break; } }
		const bool bWorld = A.Contains(TEXT("world")), bLand = A.Contains(TEXT("land"));
		if (bWorld || !bLand) T->Views.Append(GWorldViews, UE_ARRAY_COUNT(GWorldViews));
		if (bLand || !bWorld) { T->Views.Append(GLandViews, UE_ARRAY_COUNT(GLandViews)); T->bLand = true; }
		T->Forced = A.Contains(TEXT("calm")) ? 0 : A.Contains(TEXT("gust")) ? 1 : -1;
		T->Dir = AlDir() / Folder;
		IFileManager::Get().MakeDirectory(*T->Dir, true);
		T->Started = FPlatformTime::Seconds(); T->Ready = T->Started + 1.0;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float) { return T->Tick(); }));
	}
	FAutoConsoleCommandWithWorldAndArgs AlesinoShotsCmd(TEXT("rd.AlesinoShots"), TEXT("Village (Alesino): fixed views without the HUD. [folder] [world] [land] [calm|gust] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AlesinoShots));

	// ------------------------------------------------------------------ bench
	struct FAlesinoBench : FAlesinoBase
	{
		TArray<float> Frame, Gpu, Game, Render; double Draws = 0, Prims = 0, Last = 0, Leaves = 0; int32 N = 0, LeavesMax = 0; FString Out, Label;
		static float Pct(TArray<float> V, float P) { if (!V.Num()) return 0; V.Sort(); return V[FMath::Clamp(int32(V.Num() * P), 0, V.Num() - 1)]; }
		void Reset() { Frame.Reset(); Gpu.Reset(); Game.Reset(); Render.Reset(); Draws = Prims = Leaves = 0; N = 0; LeavesMax = 0; Last = 0; }
		void Measure()
		{
			const double T = FPlatformTime::Seconds(); if (Last > 0) Frame.Add((T - Last) * 1000.0); Last = T;
			Gpu.Add(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0))); Game.Add(FPlatformTime::ToMilliseconds(GGameThreadTime)); Render.Add(FPlatformTime::ToMilliseconds(GRenderThreadTime));
			Draws += GNumDrawCallsRHI[0]; Prims += GNumPrimitivesDrawnRHI[0]; ++N;
			if (const ARobotAutumnWind* Wn = ARobotAutumnWind::Find(W.Get())) { const int32 L = Wn->LeavesAlive(); Leaves += L; LeavesMax = FMath::Max(LeavesMax, L); }
		}
		void Write(const TCHAR* What)
		{
			const FPlatformMemoryStats M = FPlatformMemory::GetStats();
			int32 Alive = 0; for (ARobotPawn* R : G()->Robots) if (R && !R->IsOut()) ++Alive;
			FIntPoint Size(0, 0); if (W->GetGameViewport() && W->GetGameViewport()->Viewport) Size = W->GetGameViewport()->Viewport->GetSizeXY();
			const ARobotAutumnWind* Wn = ARobotAutumnWind::Find(W.Get());
			const FString L = FString::Printf(TEXT("ALESINO_BENCH %s %s res=%dx%d frames=%d frame_ms_median=%.1f frame_ms_p95=%.1f fps_median=%.1f gpu_ms_median=%.1f gpu_ms_p95=%.1f game_ms_median=%.1f render_ms_median=%.1f draws=%.0f prims=%.0f used_mb=%.0f robots=%d alive=%d leaves_avg=%.0f leaves_max=%d wind=%.2f"),
				*Label, What, Size.X, Size.Y, Frame.Num(), Pct(Frame, .5f), Pct(Frame, .95f), 1000.f / FMath::Max(.01f, Pct(Frame, .5f)), Pct(Gpu, .5f), Pct(Gpu, .95f), Pct(Game, .5f), Pct(Render, .5f), N ? Draws / N : 0, N ? Prims / N : 0, M.UsedPhysical / 1048576.0, G()->Robots.Num(), Alive,
				N ? Leaves / N : 0, LeavesMax, Wn ? Wn->BaseNow + Wn->GustNow : 0.f);
			UE_LOG(LogTemp, Display, TEXT("%s"), *L); Out += L + TEXT("\n");
		}
		void Wide(float Fov) { Camera(AlG(-100.f, -85.f, 78.f), AlG(0.f, 0.f, 3.f), Fov); }
		bool Tick()
		{
			if (!W.IsValid()) return false;
			const double Now = FPlatformTime::Seconds();
			if (Phase == 3 || Phase == 5 || Phase == 7 || Phase == 9 || Phase == 11) Measure();
			if (Now < Ready) return true;
			switch (Phase)
			{
			case 0:
				if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"))) V->Set(100.f, ECVF_SetByConsole);
				if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS"))) V->Set(0.f, ECVF_SetByConsole);
				if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync"))) V->Set(0, ECVF_SetByConsole);
				if (W->GetGameViewport() && W->GetGameViewport()->Viewport) W->GetGameViewport()->Viewport->ResizeFrame(1920, 1080, EWindowMode::Windowed);
				Start(ERobotMatchMode::Team5v5Watch); G()->SetWatchCam(ERobotWatchCam::FollowBlue); Phase = 1; Ready = Now + 20.0; return true;
			case 1: if (Compiling(Now)) { Ready = Now + 1.0; return true; } Phase = 2; Ready = Now + 10.0; return true; // the teams close in
			case 2: Reset(); Phase = 3; Ready = Now + 40.0; return true;
			case 3: Write(TEXT("view=follow_robot_40s")); Wide(65.f); AlWind(W.Get(), 0); Phase = 4; Ready = Now + 8.0; return true;
			case 4: Reset(); Phase = 5; Ready = Now + 20.0; return true;
			case 5: Write(TEXT("view=fixed_wide_calm_20s")); AlWind(W.Get(), 1); Phase = 6; Ready = Now + 8.0; return true;
			case 6: Reset(); Phase = 7; Ready = Now + 20.0; return true;
			case 7: Write(TEXT("view=fixed_wide_gust_20s")); Wide(26.f); AlWind(W.Get(), 0); Phase = 8; Ready = Now + 8.0; return true;
			case 8: Reset(); Phase = 9; Ready = Now + 20.0; return true;
			case 9: Write(TEXT("view=fixed_zoom_2.5x_calm_20s")); AlWind(W.Get(), 1); Phase = 10; Ready = Now + 8.0; return true;
			case 10: Reset(); Phase = 11; Ready = Now + 20.0; return true;
			case 11: Write(TEXT("view=fixed_zoom_2.5x_gust_20s")); AlWind(W.Get(), -1); Phase = 12; return true;
			default:
				FFileHelper::SaveStringToFile(Out, *(AlDir() / TEXT("bench.txt")), FFileHelper::EEncodingOptions::AutoDetect, &IFileManager::Get(), FILEWRITE_Append);
				Done(TEXT("ALESINO_BENCH_COMPLETE")); return false;
			}
		}
	};
	void AlesinoBench(const TArray<FString>& A, UWorld* W)
	{
		if (!W) return;
		auto T = MakeShared<FAlesinoBench>(); T->W = W; T->Quit = A.Contains(TEXT("quit"));
		T->Label = A.Num() && A[0] != TEXT("quit") ? A[0] : FString(TEXT("run"));
		T->Started = FPlatformTime::Seconds(); T->Ready = T->Started + 1.0;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float) { return T->Tick(); }));
	}
	FAutoConsoleCommandWithWorldAndArgs AlesinoBenchCmd(TEXT("rd.AlesinoBench"), TEXT("Village (Alesino): full-AI 5v5 frame times from three cameras, calm and in a gust. [label] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AlesinoBench));
}
#endif
