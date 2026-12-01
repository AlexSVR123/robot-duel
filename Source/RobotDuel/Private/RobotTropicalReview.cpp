// Coral Cove console commands:
//   rd.CoralCove [player] [menu]      start the map (full-AI 5v5 by default)
//   rd.TropicalReview [capture] [quit] map/gameplay checks and screenshots in Saved/Screenshots/Tropical
#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotDuelHUD.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotArena.h"
#include "RobotVillageScenery.h"
#include "RobotTropicalWeather.h"
#include "RobotTropicalLayout.h"
#include "RobotWeather.h"
#include "Camera/CameraActor.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

namespace
{
	void Launch(const TArray<FString>& A, UWorld* W)
	{
		if (auto* G = W->GetAuthGameMode<ARobotDuelGameMode>())
		{
			G->EnterMenu(); G->SetMapChoice(6);
			if (!G->IsOnlineHost()) G->SetMode(A.Contains(TEXT("player")) ? ERobotMatchMode::Team5v5 : ERobotMatchMode::Team5v5Watch);
			if (!A.Contains(TEXT("menu"))) G->StartMatch();
		}
	}
	FAutoConsoleCommandWithWorldAndArgs Play(TEXT("rd.CoralCove"), TEXT("Coral Cove 5v5: [player] [menu]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Launch));
}
#if !UE_BUILD_SHIPPING
namespace
{
	using namespace RobotTropical;
	struct FCoveReview
	{
		TWeakObjectPtr<UWorld> W; int32 Phase = 0, Passed = 0, Failed = 0, Shots = 0; bool Quit = false, Capture = false, Quick = false; double Ready = 0, Started = 0; FString Dir; TArray<FVector> Spawn;
		ARobotDuelGameMode* G() const { return W->GetAuthGameMode<ARobotDuelGameMode>(); }
		ARobotPlayerController* PC() const { return Cast<ARobotPlayerController>(W->GetFirstPlayerController()); }
		ARobotDuelHUD* H() const { return Cast<ARobotDuelHUD>(PC()->GetHUD()); }
		void Check(bool B, const TCHAR* S) { B ? ++Passed : ++Failed; UE_LOG(LogTemp, Display, TEXT("TROPICAL_TEST %s: %s"), B ? TEXT("PASS") : TEXT("FAIL"), S); }
		void Next(int32 P, float Delay = 1) { Phase = P; Ready = FPlatformTime::Seconds() + Delay; }
		void Shot(const FString& N) { if (Capture) { FScreenshotRequest::RequestScreenshot(Dir / (N + TEXT(".png")), false, false); ++Shots; } }
		void Camera(FVector From, FVector Look) { G()->SetWatchCam(ERobotWatchCam::Free); auto* C = G()->FreeInspectionCamera(); C->SetActorLocationAndRotation(From, (Look - From).Rotation()); PC()->SetViewTarget(C); }
		// the views: from the sea over the lagoon, along the beach, the huts, the jungle lookout, the pier, a squall
		struct FView { const TCHAR* Name; FVector From, To; float Day=.25f; };
		TArray<FView> Views;
		int32 ViewI = 0;
		bool bShootNext = false;
		bool Tick()
		{
			if (!W.IsValid()) return false;
			const double Now = FPlatformTime::Seconds();
			if (Now < Ready) return true;
			if (Now - Started > 720) { Check(false, TEXT("review finishes in time")); return End(); }
			if (Phase == 0) { G()->EnterMenu(); G()->SetMode(ERobotMatchMode::Team5v5Watch); G()->SetMapChoice(6); Next(1, 2); return true; }
			if (Phase == 1)
			{
				Shot(TEXT("00-menu"));
				Check(G()->MapChoice() == 6 && G()->WarMapDef().Theme == TEXT("tropical"), TEXT("seventh map selects Coral Cove terrain and gameplay data"));
				G()->SetMode(ERobotMatchMode::VsAI); G()->StartMatch(); G()->FinishPerks();
				Check(G()->Robots.Num() == 2 && G()->War, TEXT("1v1 duel runs on Coral Cove with the war economy"));
				G()->EnterMenu(); G()->SetMode(ERobotMatchMode::Team5v5Watch); G()->StartMatch(); G()->Countdown = 0; G()->Tick(.016f);
				Check(G()->Robots.Num() == 10, TEXT("5v5 starts ten pilots"));
				for (ARobotPawn* R : G()->Robots) Spawn.Add(R->GetActorLocation());
				Next(2, Quick && Capture ? 1.f : 25.f); return true;
			}
			if (Phase == 2)
			{
				int32 Moving = 0, Fired = 0;
				for (int32 I = 0; I < G()->Robots.Num() && I < Spawn.Num(); ++I) if (ARobotPawn* R = G()->Robots[I].Get()) { Moving += FVector::Dist2D(R->GetActorLocation(), Spawn[I]) > 500; Fired += R->Tally.Shots; }
				if(!(Quick && Capture))Check(Moving >= 6, TEXT("pilots leave their spawn yards"));
				UE_LOG(LogTemp, Display, TEXT("TROPICAL_BENCH shots=%d moving=%d"), Fired, Moving);
				bool Sym = true;
				for (float X = -130; X <= 130; X += 10) for (float Z = -130; Z <= 130; Z += 10) Sym &= FMath::Abs(Height(X, Z) - Height(X, -Z)) < .01f;
				Check(Sym, TEXT("both teams have mirror-identical terrain"));
				auto* Sc = ARobotVillageScenery::Get();
				Check(Sc && Sc->bTropical && Sc->Chunks.Num() > 0, TEXT("terrain grid built"));
				Check(ARobotTropicalWeather::Find(W.Get()) != nullptr, TEXT("tropical weather is running"));
				Check(G()->War && G()->War->PointZones.Num() == 5, TEXT("five strategic control points"));
				const ARobotArena* A = ARobotArena::Find(W.Get());
				int32 Walls = 0; if (A) Walls = A->Footprints.Num();
				Check(Walls >= 9, TEXT("destructible huts placed"));
				if(auto* Wx=ARobotTropicalWeather::Find(W.Get()))
                {
                    Check(ARobotTropicalWeather::ProgressFor(0,900,0,8)==0.f,TEXT("round starts in morning"));
                    Check(ARobotTropicalWeather::ProgressFor(900,900,0,8)==1.f,TEXT("time limit reaches night"));
                    Check(ARobotTropicalWeather::ProgressFor(25,900,8,8)==1.f,TEXT("short score-limited rounds also reach night"));
                    Check(ARobotTropicalWeather::ProgressFor(0,0,0,0)==0.f,TEXT("empty clocks are safe"));
                    Wx->SetDayPreview(0);Check(Wx->Label().Contains(TEXT("Morning")),TEXT("morning label"));
                    Wx->SetDayPreview(1);Check(Wx->Label().Contains(TEXT("Night")),TEXT("night label"));Wx->SetDayPreview(-1);
                }
                if(Quick && !Capture)return End();
				G()->SetSimulationSpeed(.05f); H()->bShowHUD = false;
				if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"))) V->Set(100.f, ECVF_SetByConsole);
				if (W->GetGameViewport() && W->GetGameViewport()->Viewport) W->GetGameViewport()->Viewport->ResizeFrame(1920, 1080, EWindowMode::Windowed);
				auto G2 = [](float X, float Z, float Up) { FVector P = At(X, Z, 0); P.Z = FRobotGround::Z(P) + Up * 100.f; return P; };
                Views = {
                    {TEXT("01-morning-harbour"),G2(100,-50,6),G2(57,0,3),0.f},
                    {TEXT("02-day-temple"),G2(-42,-30,5),G2(-74,0,7),.3f},
                    {TEXT("03-mangrove-sluice"),G2(-7,-86,5),G2(-35,-66,2.6f),.4f},
                    {TEXT("04-relay-market"),G2(25,-27,5),G2(1,4,7),.5f},
                    {TEXT("05-sunset-harbour"),G2(32,-30,4),G2(91,0,5),.77f},
                    {TEXT("06-blue-hour"),At(142,-125,65),At(-12,0,3),.86f},
                    {TEXT("07-night-temple"),G2(-42,-30,5),G2(-74,0,7),1.f},
                    {TEXT("08-night-harbour"),G2(32,-30,4),G2(91,0,5),1.f},
                    {TEXT("09-island-overview"),At(100,-150,80),At(-10,0,3),.3f}
                };
				ViewI = 0; Next(3, 2); return true;
			}
			if (Phase == 3)
			{
				// new materials compile their shaders on first sight: hold each view until the compiler is idle
#if WITH_EDITOR
				if (GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0 && Now - Started < 600) { Ready = Now + 1.0; return true; }
#endif
				if (bShootNext) { Shot(Views[ViewI - 1].Name); bShootNext = false; Ready = Now + .5; return true; }
				if (ViewI < Views.Num()) { if(auto* Wx=ARobotTropicalWeather::Find(W.Get())){Wx->Rain=0;Wx->SetSquall(0);Wx->SetDayPreview(Views[ViewI].Day);} Camera(Views[ViewI].From, Views[ViewI].To); ++ViewI; bShootNext = true; Ready = Now + 5.0; return true; }
				if (auto* Wx = ARobotTropicalWeather::Find(W.Get())) { Wx->Rain = .95f; Wx->SetSquall(.95f); Wx->SetDayPreview(.4f); }
				Camera(At(84, -50, 3.5f) + FVector(0, 0, FRobotGround::Z(At(84, -50, 0))), At(40, 20, 3));
				G()->SetSimulationSpeed(1.f);
				Next(4, 6); return true;
			}
			if (Phase == 4) { Shot(TEXT("08-squall")); Next(5, 2); return true; }
			return End();
		}
		bool End() { if (H()) H()->bShowHUD = true; UE_LOG(LogTemp, Display, TEXT("TROPICAL_TEST_COMPLETE passed=%d failed=%d shots=%d"), Passed, Failed, Shots); if (Quit) FPlatformMisc::RequestExit(false); return false; }
	};
	void Review(const TArray<FString>& A, UWorld* W)
	{
		if (!W) return;
		auto T = MakeShared<FCoveReview>(); T->W = W; T->Quit = A.Contains(TEXT("quit")); T->Capture = A.Contains(TEXT("capture")); T->Quick=A.Contains(TEXT("quick"));
		T->Dir = FPaths::ProjectSavedDir() / TEXT("Screenshots") / TEXT("Tropical"); IFileManager::Get().MakeDirectory(*T->Dir, true);
		T->Started = FPlatformTime::Seconds(); T->Ready = T->Started + .5;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float) { return T->Tick(); }));
	}
	FAutoConsoleCommandWithWorldAndArgs Test(TEXT("rd.TropicalReview"), TEXT("Coral Cove gameplay checks and visual captures. [capture] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Review));
}
#endif
