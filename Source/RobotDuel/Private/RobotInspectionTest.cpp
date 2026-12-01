#include "RobotDuelGameMode.h"
#include "RobotPlayerController.h"
#include "RobotDuelHUD.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "Camera/CameraActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FInspectionCheck : TSharedFromThis<FInspectionCheck>
	{
		TWeakObjectPtr<ARobotDuelGameMode> Game;
		TWeakObjectPtr<ARobotPlayerController> Player;
		TWeakObjectPtr<AActor> Probe;
		FTimerHandle Timer;
		int32 Phase = 0, Passed = 0, Failed = 0, TimerCount = 0, PausedTimerCount = 0;
		double PhaseStart = 0, RealStart = 0, WorldStart = 0;
		float MatchStart = 0.f, CombatStart = 0.f;
		bool bSampling = false, bQuit = false, bCapture = false;
		FVector ProbeStart, CameraStart, FreePosition;
		void Check(bool Ok, const FString& Label)
		{
			if (Ok) ++Passed; else ++Failed;
			UE_LOG(LogTemp, Display, TEXT("INSPECTION_TEST %s: %s"), Ok ? TEXT("PASS") : TEXT("FAIL"), *Label);
		}
		void Next()
		{
			++Phase; PhaseStart = FPlatformTime::Seconds(); bSampling = false;
		}
		bool Tick()
		{
			if (!Game.IsValid() || !Player.IsValid()) return false;
			ARobotDuelGameMode* G = Game.Get(); UWorld* W = G->GetWorld();
			const double Now = FPlatformTime::Seconds();
			const auto Speeds = ARobotDuelGameMode::SimulationSpeeds();
			if (Phase < Speeds.Num())
			{
				if (!bSampling)
				{
					G->SetSimulationSpeed(Speeds[Phase]);
					if (Now - PhaseStart < 0.25) return true;
					RealStart = Now; WorldStart = W->GetTimeSeconds(); bSampling = true; return true;
				}
				if (Now - RealStart < 1.2) return true;
				const double Ratio = (W->GetTimeSeconds() - WorldStart) / (Now - RealStart);
				Check(FMath::Abs(Ratio - Speeds[Phase]) < FMath::Max(0.04, double(Speeds[Phase]) * 0.2), FString::Printf(TEXT("%.2gx advances the world clock at the selected rate (measured %.3g)"), Speeds[Phase], Ratio));
				Next();
				if (Phase == Speeds.Num())
				{
					G->SetSimulationSpeed(0.25f);
					AActor* A = W->SpawnActor<AActor>(); Probe = A;
					auto* Body = NewObject<UBoxComponent>(A); A->SetRootComponent(Body);
					Body->SetBoxExtent(FVector(10.f)); Body->SetWorldLocation(FVector(0.f, 0.f, 1500.f));
					Body->SetCollisionProfileName(TEXT("PhysicsActor")); Body->RegisterComponent(); Body->SetSimulatePhysics(true); Body->SetPhysicsLinearVelocity(FVector(300.f, 0.f, 0.f));
					TWeakPtr<FInspectionCheck> Weak = AsShared();
					W->GetTimerManager().SetTimer(Timer, [Weak]() { if (auto T = Weak.Pin()) ++T->TimerCount; }, 0.1f, true);
					Player->RdPause();
					WorldStart = W->GetTimeSeconds(); MatchStart = G->MatchTime; CombatStart = URobotCombatSubsystem::Get(G)->Time;
					ProbeStart = A->GetActorLocation(); PausedTimerCount = TimerCount;
					CameraStart = Player->PlayerCameraManager->GetCameraLocation();
					G->SetWatchCam(ERobotWatchCam::FollowRed); G->WatchYaw += 35.f;
				}
				return true;
			}
			if (Now - PhaseStart < 1.2) return true;
			if (Phase == 5)
			{
				Check(G->IsSimulationPaused() && FMath::Abs(W->GetTimeSeconds() - WorldStart) < 0.0001 && G->MatchTime == MatchStart, TEXT("pause freezes the world and match clocks"));
				Check(Probe.IsValid() && Probe->GetActorLocation().Equals(ProbeStart, 0.1f), TEXT("pause freezes a moving physics body"));
				Check(TimerCount == PausedTimerCount && URobotCombatSubsystem::Get(G)->Time == CombatStart, TEXT("pause freezes gameplay timers and the combat subsystem"));
				Check(FVector::Dist(CameraStart, Player->PlayerCameraManager->GetCameraLocation()) > 100.f && G->ViewedRobot() == G->Robots[1], TEXT("the camera switches to another robot and moves while paused"));
				if (auto* Hud = Cast<ARobotDuelHUD>(Player->GetHUD()))
				{
					int32 Width = 0, Height = 0; Player->GetViewportSize(Width, Height);
					const float S = FMath::Min(FMath::Clamp(Height / 1080.f, 0.6f, 2.5f) * Hud->UiScale, Width / 650.f);
					const FVector2D Button((Width - 500.f * S) / 2.f + 68.f * S, Height - 208.f * S + 82.f * S);
					const FHudButton* Found = Hud->ButtonAt(Button);
					Check(Found && Found->Action == TEXT("pause"), TEXT("the visible speed toolbar is clickable while paused"));
				}
				if (bCapture) FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/InspectionPaused.png"), false, false);
				G->SetWatchCam(ERobotWatchCam::FollowBlue); G->CycleInspectionRobot(1);
				Check(G->ViewedRobot() == G->Robots[1], TEXT("next robot selects the other robot"));
				G->CycleInspectionRobot(1);
				Check(G->ViewedRobot() == G->Robots[0], TEXT("robot selection wraps through the available robots"));
				Player->RdCamera(TEXT("free"));
				FreePosition = Player->PlayerCameraManager->GetCameraLocation() + FVector(200.f, -200.f, 100.f);
				G->FreeInspectionCamera()->SetActorLocation(FreePosition);
				Next(); return true;
			}
			if (Phase == 6)
			{
				Check(Player->GetViewTarget() == G->FreeInspectionCamera() && Player->PlayerCameraManager->GetCameraLocation().Equals(FreePosition, 5.f), TEXT("the rendered free camera updates its position while paused"));
				if (bCapture) FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/InspectionFree.png"), false, false);
				Next(); return true;
			}
			if (Phase == 7)
			{
				Player->RdPause();
				Check(!G->IsSimulationPaused() && FMath::IsNearlyEqual(W->GetWorldSettings()->TimeDilation, 0.25f), TEXT("resume restores the previous slow-motion speed"));
				Player->RdSpeed(0.f); G->EnterMenu();
				Check(!G->IsSimulationPaused() && W->GetWorldSettings()->TimeDilation == 1.f, TEXT("returning to the menu clears pause and restores normal menu time"));
				G->StartMatch();
				Check(!G->IsSimulationPaused() && W->GetWorldSettings()->TimeDilation == 0.25f, TEXT("rematch preserves the selected simulation speed without remaining paused"));
				MatchStart = G->Countdown; Next(); return true;
			}
			Check(MatchStart - G->Countdown > 0.8f && MatchStart - G->Countdown < 1.8f, TEXT("slow motion retains a real-time pre-match countdown"));
			W->GetTimerManager().ClearTimer(Timer); if (Probe.IsValid()) Probe->Destroy();
			UE_LOG(LogTemp, Display, TEXT("INSPECTION_TEST_COMPLETE passed=%d failed=%d"), Passed, Failed);
			if (bQuit) FPlatformMisc::RequestExit(false);
			return false;
		}
	};
	void RunInspectionTest(const TArray<FString>& Args, UWorld* W)
	{
		auto* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
		auto* P = W ? Cast<ARobotPlayerController>(W->GetFirstPlayerController()) : nullptr;
		if (!G || !P) return;
		G->bLargeMap = false; G->Mode = ERobotMatchMode::Watch; G->StartMatch();
		G->State = ERobotMatchState::Fight;
		for (ARobotPawn* R : G->Robots) R->bSafe = true;
		auto Test = MakeShared<FInspectionCheck>(); Test->Game = G; Test->Player = P;
		Test->PhaseStart = FPlatformTime::Seconds(); Test->bQuit = Args.Contains(TEXT("quit")); Test->bCapture = Args.Contains(TEXT("capture"));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float) { return Test->Tick(); }));
	}
	FAutoConsoleCommandWithWorldAndArgs TestCommand(TEXT("rd.InspectionTest"), TEXT("Integration check for simulation speeds, pause, physics, cameras and UI; optional capture and quit."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunInspectionTest));
}
#endif
