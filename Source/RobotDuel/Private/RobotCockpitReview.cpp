// rd.CockpitReview [capture] [quit]: sits in every frame's cockpit in a real match, checks what the picture has to
// show and, with "capture", saves two screenshots of each to Saved/CockpitReview: at rest and with both arms firing.
#include "RobotCockpit.h"
#include "RobotCombat.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "RobotVideoSettings.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Containers/Ticker.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "InputCoreTypes.h"
#include "InputKeyEventArgs.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FCockpitReview
	{
		TWeakObjectPtr<UWorld> World;
		TArray<FRobotLoadout> Frames;
		int32 Index = -1, Step = 0, Passed = 0, Failed = 0;
		bool bCapture = false, bQuit = false, bWasCockpit = false, bWasCustom = false;
		double Ready = 0.0, Started = 0.0;
		FString Dir;

		ARobotPlayerController* PC() const { return Cast<ARobotPlayerController>(World->GetFirstPlayerController()); }
		ARobotDuelGameMode* G() const { return World->GetAuthGameMode<ARobotDuelGameMode>(); }
		void Check(bool bGood, const FString& Label)
		{
			bGood ? ++Passed : ++Failed;
			UE_LOG(LogTemp, Display, TEXT("COCKPIT_TEST %s: %s"), bGood ? TEXT("PASS") : TEXT("FAIL"), *Label);
		}
		void Key(const FKey& K, bool bDown)
		{
			if (UGameViewportClient* View = World->GetGameViewport())
				PC()->InputKey(FInputKeyEventArgs(View->Viewport, FInputDeviceId::CreateFromInternalId(0), K, bDown ? IE_Pressed : IE_Released, FPlatformTime::Cycles64()));
		}
		void Shoot(const FString& Name)
		{
			if (bCapture) FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("%02d-%s-%s.png"), Index + 1, *Frames[Index].Chassis, *Name), false, false);
		}

		void Seat()
		{
			const FRobotLoadout& Lo = Frames[Index];
			ARobotDuelGameMode* Game = G();
			Game->EnterMenu();
			Game->SetMode(ERobotMatchMode::VsAI);
			Game->SetMapChoice(0);
			Game->bUseCustomLoadouts = true;
			Game->PlayerLoadout = Lo;
			Game->EnemyLoadout = Frames[(Index + 5) % Frames.Num()];
			Game->StartMatch();
			Game->Perk.bOpen = false; PC()->NetPerk.bOpen = false;
			Game->State = ERobotMatchState::Fight; Game->MatchTime = 10.f;
			if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(World.Get())) C->bFighting = true;
			if (Game->Robots.Num() >= 2 && Game->Robots[0] && Game->Robots[1])
			{
				// the other robot stands still 45 m ahead, a little to the right, so there is something to look at
				Game->Robots[0]->Place(FVector2D(-2000.f, 0.f), 0.f);
				Game->Robots[1]->Place(FVector2D(2500.f, 700.f), PI);
				if (AController* Ai = Game->Robots[1]->GetController()) Ai->SetActorTickEnabled(false);
				Game->Robots[1]->Input = FRobotInput();
			}
			PC()->SetControlRotation(FRotator(-5.f, 0.f, 0.f));
		}

		void Look()
		{
			const FString Who = Frames[Index].Chassis;
			const ARobotPawn* P = Cast<ARobotPawn>(PC()->GetPawn());
			const URobotCockpitComponent* C = P ? P->FindComponentByClass<URobotCockpitComponent>() : nullptr;
			Check(C && C->IsEngaged(), Who + TEXT(": the picture is drawn from the cockpit"));
			if (!C || !C->IsEngaged()) return;
			Check(C->CabinPieces() > 20, Who + FString::Printf(TEXT(": a cabin is built round the pilot (%d pieces)"), C->CabinPieces()));
			const UCameraComponent* Eye = C->EyeCamera();
			const APlayerCameraManager* Cam = PC()->PlayerCameraManager.Get();
			Check(Eye && Eye->IsActive() && P->Camera && !P->Camera->IsActive(), Who + TEXT(": the cockpit camera has taken over from the chase camera"));
			Check(Eye && Cam && FVector::Dist(Cam->GetCameraLocation(), Eye->GetComponentLocation()) < 12.f, Who + TEXT(": the view is taken from the pilot's eye"));
			Check(Eye && P->TorsoPivot && FVector::Dist(Eye->GetComponentLocation(), P->TorsoPivot->GetComponentLocation()) < 600.f, Who + TEXT(": the eye sits in the torso"));
			int32 Vw = 0, Vh = 0;
			PC()->GetViewportSize(Vw, Vh);
			for (const FRobotWeapon& W : P->Weapons)
			{
				if (W.Group == 'S' || !W.Muzzle || Vw <= 0 || Vh <= 0) continue;
				FVector2D At;
				const bool bOn = PC()->ProjectWorldLocationToScreen(W.Muzzle->GetComponentLocation(), At) && At.X >= 0.f && At.X <= Vw && At.Y >= 0.f && At.Y <= Vh;
				Check(bOn, Who + FString::Printf(TEXT(": the end of the %s gun is in the picture (%.0f%%, %.0f%% of the screen)"), *W.Fit.Slot, At.X / Vw * 100.f, At.Y / Vh * 100.f));
				Check(bOn && At.Y > Vh * 0.5f, Who + FString::Printf(TEXT(": the %s gun ends in the lower half, clear of the target"), *W.Fit.Slot));
			}
		}

		bool Tick()
		{
			if (!World.IsValid() || !G() || !PC()) return false;
			const double Now = FPlatformTime::Seconds();
			if (Now < Ready) return true;
			if (Now - Started > 240.0) { Check(false, TEXT("the cockpit review finishes within four minutes")); return End(); }
			switch (Step)
			{
			case 0: // into the next frame; the view needs a moment to settle on the new robot
				if (++Index >= Frames.Num()) return End();
				Seat();
				Step = 1; Ready = Now + 1.6;
				return true;
			case 1:
				Look();
				Shoot(TEXT("rest"));
				Step = 2; Ready = Now + 0.3;
				return true;
			case 2: // both arms: recoil, muzzle blast and smoke are in the second picture
				Key(EKeys::LeftMouseButton, true); Key(EKeys::RightMouseButton, true);
				Step = 3; Ready = Now + 0.45;
				return true;
			case 3:
			{
				const ARobotPawn* P = Cast<ARobotPawn>(PC()->GetPawn());
				bool bFired = false;
				if (P) for (const FRobotWeapon& W : P->Weapons) bFired |= W.Group != 'S' && World->GetTimeSeconds() - W.LastShot < 1.f;
				Check(bFired, Frames[Index].Chassis + TEXT(": the arm guns fire from the cockpit"));
				Shoot(TEXT("firing"));
				Step = 4; Ready = Now + 0.3;
				return true;
			}
			default:
				Key(EKeys::LeftMouseButton, false); Key(EKeys::RightMouseButton, false);
				Step = 0; Ready = Now + 0.2;
				return true;
			}
		}

		bool End()
		{
			if (PC()) { Key(EKeys::LeftMouseButton, false); Key(EKeys::RightMouseButton, false); }
			FRobotVideo::Get().bCockpitView = bWasCockpit; // a review does not change the player's saved choice
			if (G()) { G()->bUseCustomLoadouts = bWasCustom; G()->EnterMenu(); }
			UE_LOG(LogTemp, Display, TEXT("COCKPIT_TEST_COMPLETE passed=%d failed=%d frames=%d pictures=%s"), Passed, Failed, Frames.Num(), bCapture ? *Dir : TEXT("none"));
			if (bQuit) FPlatformMisc::RequestExit(false);
			return false;
		}
	};

	void Run(const TArray<FString>& Args, UWorld* W)
	{
		ARobotDuelGameMode* Game = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
		if (!Game || !W->GetFirstPlayerController()) { UE_LOG(LogTemp, Warning, TEXT("rd.CockpitReview needs the game running as the host.")); return; }
		TSharedRef<FCockpitReview> T = MakeShared<FCockpitReview>();
		T->World = W;
		T->bCapture = Args.Contains(TEXT("capture"));
		T->bQuit = Args.Contains(TEXT("quit"));
		// every frame once: as its first preset where it has one, otherwise with a machine gun on each arm
		const FRobotDuelData& D = URobotDuelDataSubsystem::D(W);
		for (const TPair<FString, FChassisDef>& Entry : D.Chassis)
		{
			FRobotLoadout Lo;
			Lo.Chassis = Entry.Key;
			Lo.Weapons.Add(TEXT("armL"), TEXT("mg"));
			Lo.Weapons.Add(TEXT("armR"), TEXT("mg"));
			for (const FPresetDef& Preset : D.Presets)
				if (Preset.Loadout.Chassis == Entry.Key) { Lo = Preset.Loadout; break; }
			T->Frames.Add(Lo);
		}
		if (!T->Frames.Num()) return;
		T->bWasCockpit = FRobotVideo::Get().bCockpitView;
		T->bWasCustom = Game->bUseCustomLoadouts;
		FRobotVideo::Get().bCockpitView = true;
		T->Started = FPlatformTime::Seconds();
		T->Ready = T->Started + 0.4;
		T->Dir = FPaths::ProjectSavedDir() / TEXT("CockpitReview");
		IFileManager::Get().MakeDirectory(*T->Dir, true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float) { return T->Tick(); }));
	}
	FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.CockpitReview"),
		TEXT("Robot Duel: sit in every frame's cockpit, check the view and the arm guns in it. [capture] saves screenshots to Saved/CockpitReview, [quit] exits afterwards."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
