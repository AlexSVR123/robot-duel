// rd.SpectatorCockpitReview [capture] [quit]: a spectator's seat in a real 3 vs 3 AI vs AI match. Takes the seat with 5,
// checks that the picture is the followed robot's own eye looking where that robot aims, that its pin is hidden, that
// next robot moves the seat, that the head turns and swings back, that a worn canopy shows its cracks at once, that the
// overview and the free camera leave the cabin, that a pilot's own view is untouched and that after their robot is
// out they can sit in a teammate, the seat moving on when that one falls. With "capture" it saves the cabins to
// Saved/SpectatorCockpit. Online (a client following a host's robot) is checked by hand: see the notes.
#include "RobotCockpit.h"
#include "RobotCombat.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotDuelHUD.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "RobotVideoSettings.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Containers/Ticker.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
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
	struct FSpectatorCockpitReview
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<ARobotPawn> First, Second, Worn;
		int32 Step = 0, Passed = 0, Failed = 0, Shots = 0;
		bool bCapture = false, bQuit = false, bWasCockpit = false, bHoldLook = false;
		double Ready = 0.0, Started = 0.0;
		ERobotMatchMode WasMode = ERobotMatchMode::VsAI;
		FString Dir;

		ARobotPlayerController* PC() const { return Cast<ARobotPlayerController>(World->GetFirstPlayerController()); }
		ARobotDuelGameMode* G() const { return World->GetAuthGameMode<ARobotDuelGameMode>(); }
		const ARobotDuelHUD* H() const { return Cast<ARobotDuelHUD>(PC()->GetHUD()); }
		static URobotCockpitComponent* Cabin(const ARobotPawn* R) { return R ? R->FindComponentByClass<URobotCockpitComponent>() : nullptr; }
		void Check(bool bGood, const FString& Label)
		{
			bGood ? ++Passed : ++Failed;
			UE_LOG(LogTemp, Display, TEXT("SPECTATOR_COCKPIT_TEST %s: %s"), bGood ? TEXT("PASS") : TEXT("FAIL"), *Label);
		}
		void Key(const FKey& K, bool bDown)
		{
			if (UGameViewportClient* View = World->GetGameViewport())
				PC()->InputKey(FInputKeyEventArgs(View->Viewport, FInputDeviceId::CreateFromInternalId(0), K, bDown ? IE_Pressed : IE_Released, FPlatformTime::Cycles64()));
		}
		void Shoot(const TCHAR* Name)
		{
			if (bCapture) FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("%02d-%s.png"), ++Shots, Name), true, false);
		}
		int32 EngagedCabins() const
		{
			int32 N = 0;
			for (const ARobotPawn* R : G()->Robots) if (const URobotCockpitComponent* C = Cabin(R)) N += C->IsEngaged() ? 1 : 0;
			return N;
		}
		void Kill(ARobotPawn* Target)
		{
			FArmorResult Result; const FVector At = Target->TorsoPos();
			URobotCombatSubsystem::Get(World.Get())->DamagePart(Target, TEXT("torso"), Target->Torso().MaxHp * 100.f, 100000.f, -1.f, G()->TeamRobot(1 - Target->Team), &At, false, Result);
		}
		/** Start a fight in which nobody dies, so the same robots stay to be sat in. */
		void Fight(ERobotMatchMode Mode)
		{
			ARobotDuelGameMode* Game = G();
			Game->EnterMenu();
			Game->SetMode(Mode);
			Game->SetMapChoice(0);
			Game->StartMatch();
			Game->Perk.bOpen = false; PC()->NetPerk.bOpen = false;
			Game->State = ERobotMatchState::Fight; Game->MatchTime = 10.f;
			if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(World.Get())) C->bFighting = true;
			for (ARobotPawn* R : Game->Robots) if (R) R->bSafe = true;
		}

		/** The picture is the seated robot's own cabin, from its pilot's eye, looking where it aims. */
		void Seated(const ARobotPawn* R, const FString& Who)
		{
			ARobotPlayerController* P = PC();
			const URobotCockpitComponent* C = Cabin(R);
			Check(R && P->GetViewTarget() == R, Who + TEXT(": the seated robot is the spectator's view target"));
			Check(C && C->IsSpectated() && FRobotCockpit::Watching(*P) && FRobotCockpit::Active(*P), Who + TEXT(": its own cabin is engaged for the spectator"));
			Check(EngagedCabins() == 1, Who + FString::Printf(TEXT(": one cabin is engaged on this PC (%d)"), EngagedCabins()));
			if (!R || !C || !C->IsEngaged()) return;
			Check(C->CabinPieces() > 20, Who + FString::Printf(TEXT(": a cabin is built round the seat (%d pieces)"), C->CabinPieces()));
			const UCameraComponent* Eye = C->EyeCamera();
			const APlayerCameraManager* Cam = P->PlayerCameraManager.Get();
			Check(Eye && Eye->IsActive() && R->Camera && !R->Camera->IsActive(), Who + TEXT(": the cabin camera has taken over from the chase camera"));
			// the robots walk while the check runs: a frame's walk is allowed for
			Check(Eye && Cam && FVector::Dist(Cam->GetCameraLocation(), Eye->GetComponentLocation()) < 30.f, Who + TEXT(": the view is taken from the pilot's eye"));
			Check(Eye && R->TorsoPivot && FVector::Dist(Eye->GetComponentLocation(), R->TorsoPivot->GetComponentLocation()) < 600.f, Who + TEXT(": the eye sits in the robot's torso"));
			if (Cam)
			{
				const FRotator View = Cam->GetCameraRotation();
				const float Yaw = FRotator::NormalizeAxis(View.Yaw - FMath::RadiansToDegrees(R->TorsoYaw));
				const float Pitch = FRotator::NormalizeAxis(View.Pitch) - FMath::Clamp(FMath::RadiansToDegrees(R->Pitch), -80.f, 80.f);
				Check(FMath::Abs(Yaw) < 8.f && FMath::Abs(Pitch) < 8.f, Who + FString::Printf(TEXT(": the eye looks where the robot aims (yaw %+.1f, pitch %+.1f degrees off)"), Yaw, Pitch));
			}
			if (const ARobotDuelHUD* Hud = H())
			{
				int32 Living = 0;
				for (const ARobotPawn* Other : G()->Robots) Living += Other && !Other->IsOut() ? 1 : 0;
				const auto Pins = Hud->ReviewPinnedRobots();
				Check(!Pins.Contains(R) && Pins.Num() == Living - 1, Who + FString::Printf(TEXT(": every other robot keeps its pin, the seated one shows none (%d pins)"), Pins.Num()));
				Check(Hud->ReviewButtons().ContainsByPredicate([](const FHudButton& B) { return B.Action == TEXT("watchcabin") && B.bEnabled; }), Who + TEXT(": the camera panel offers the Cabin button"));
			}
		}

		bool Tick()
		{
			if (!World.IsValid() || !G() || !PC()) return false;
			const double Now = FPlatformTime::Seconds();
			if (bHoldLook)
				if (URobotCockpitComponent* C = Cabin(Second.Get())) C->TurnHead(0.f, 0.f); // as if the right mouse button stayed down
			if (Now < Ready) return true;
			if (Now - Started > 120.0) { Check(false, TEXT("the spectator cockpit review finishes within two minutes")); return End(); }
			ARobotDuelGameMode* Game = G();
			ARobotPlayerController* P = PC();
			switch (Step)
			{
			case 0:
				Fight(ERobotMatchMode::Team3v3Watch);
				Step = 1; Ready = Now + 1.2;
				return true;
			case 1: // from the overview, 5 sits the spectator down in a robot of the blue side
				Check(Game->IsWatchMode() && Game->Robots.Num() == 6 && !P->GetPawn(), TEXT("a 3 vs 3 AI vs AI match is running with an unseated spectator"));
				Check(!Game->bWatchCockpit && !FRobotCockpit::Watching(*P) && EngagedCabins() == 0, TEXT("the match starts outside every cabin"));
				Shoot(TEXT("overview"));
				Key(EKeys::Five, true);
				Step = 2; Ready = Now + 0.15;
				return true;
			case 2:
				Key(EKeys::Five, false);
				Step = 3; Ready = Now + 0.8;
				return true;
			case 3:
				First = Game->WatchedCabin();
				Check(First.IsValid() && First->Team == 0 && Game->ViewedRobot() == First.Get(), TEXT("5 from the overview sits the spectator in a blue robot"));
				Seated(First.Get(), TEXT("first seat"));
				Shoot(TEXT("seat-blue"));
				Game->CycleInspectionRobot(1); // N
				Step = 4; Ready = Now + 0.8;
				return true;
			case 4:
			{
				Second = Game->WatchedCabin();
				const URobotCockpitComponent* Old = Cabin(First.Get());
				Check(Second.IsValid() && Second.Get() != First.Get() && Game->bWatchCockpit, TEXT("next robot moves the seat to another robot"));
				Check(!Old || !Old->IsEngaged(), TEXT("the cabin left behind is switched off"));
				Seated(Second.Get(), TEXT("next robot"));
				Shoot(TEXT("seat-next"));
				if (URobotCockpitComponent* C = Cabin(Second.Get())) { C->TurnHead(-35.f, 4.f); bHoldLook = true; }
				Step = 5; Ready = Now + 0.35;
				return true;
			}
			case 5:
			{
				const URobotCockpitComponent* C = Cabin(Second.Get());
				const APlayerCameraManager* Cam = P->PlayerCameraManager.Get();
				const float Off = Cam && Second.IsValid() ? FRotator::NormalizeAxis(Cam->GetCameraRotation().Yaw - FMath::RadiansToDegrees(Second->TorsoYaw)) : 0.f;
				Check(C && C->IsLookingAround() && FMath::Abs(Off + 35.f) < 8.f, FString::Printf(TEXT("the spectator's head turns in the cabin while the button is held (%+.1f degrees from the aim)"), Off));
				Shoot(TEXT("look-left"));
				bHoldLook = false;
				Step = 6; Ready = Now + 0.8;
				return true;
			}
			case 6:
			{
				const URobotCockpitComponent* C = Cabin(Second.Get());
				Check(C && !C->IsLookingAround(), TEXT("the head swings back to the aim when the button is let go"));
				// a robot nobody has sat in yet, its canopy worn to 40%: the seat moves there with V and the glass is already cracked
				for (ARobotPawn* R : Game->Robots)
					if (R && !Cabin(R)) { Worn = R; break; }
				if (FRobotPart* Canopy = Worn.IsValid() ? Worn->Part(FName(TEXT("cockpit"))) : nullptr) Canopy->Hp = Canopy->MaxHp * 0.4f;
				for (int32 I = 0; Worn.IsValid() && I < Game->Robots.Num() && Game->ViewedRobot() != Worn.Get(); ++I) Game->CycleInspectionRobot(-1);
				Step = 7; Ready = Now + 0.8;
				return true;
			}
			case 7:
			{
				const URobotCockpitComponent* C = Cabin(Worn.Get());
				Check(Worn.IsValid() && Game->WatchedCabin() == Worn.Get() && C && C->IsSpectated(), TEXT("previous robot moves the seat too"));
				Check(C && C->CrackStars() >= 3, FString::Printf(TEXT("a worn canopy shows its cracks the moment the spectator sits down (%d stars)"), C ? C->CrackStars() : 0));
				Shoot(TEXT("worn-canopy"));
				Game->SetWatchCam(ERobotWatchCam::Overview); // 3
				Step = 8; Ready = Now + 0.6;
				return true;
			}
			case 8:
				Check(!Game->bWatchCockpit && !Game->WatchedCabin() && !FRobotCockpit::Watching(*P) && EngagedCabins() == 0, TEXT("the overview leaves the cabin"));
				Check(P->GetViewTarget() != Worn.Get(), TEXT("the overview takes the view back from the robot"));
				P->RdCamera(TEXT("cabin"));
				Check(Game->bWatchCockpit && Game->WatchedCabin(), TEXT("RdCamera cabin takes the seat again"));
				Game->SetWatchCam(ERobotWatchCam::Free); // 4
				Step = 9; Ready = Now + 0.6;
				return true;
			case 9:
				Check(!Game->bWatchCockpit && P->GetViewTarget() == Game->FreeInspectionCamera() && !FRobotCockpit::Watching(*P) && EngagedCabins() == 0, TEXT("the free camera leaves the cabin"));
				Game->SetWatchCam(ERobotWatchCam::FollowRed); // 2, then 5
				Game->ToggleWatchCockpit();
				Step = 10; Ready = Now + 0.8;
				return true;
			case 10:
			{
				ARobotPawn* Red = Game->WatchedCabin();
				Check(Red && Red->Team == 1 && Red == Game->TeamRobot(1), TEXT("following red then 5 sits the spectator in the red robot"));
				Seated(Red, TEXT("red seat"));
				Shoot(TEXT("seat-red"));
				Game->ToggleWatchCockpit(); // 5 again
				Step = 11; Ready = Now + 0.6;
				return true;
			}
			case 11:
				Check(!Game->bWatchCockpit && Game->WatchCam == ERobotWatchCam::FollowRed && EngagedCabins() == 0 && P->GetViewTarget() != Game->TeamRobot(1),
					TEXT("5 again steps back out to the camera that follows the robot"));
				// a pilot: the seat is never offered while they fly, whatever was left switched on
				Fight(ERobotMatchMode::Team3v3);
				Check(!Game->bWatchCockpit, TEXT("a new match starts outside the cabins"));
				Game->bWatchCockpit = true;
				Game->SetWatchCam(ERobotWatchCam::FollowRobot);
				Game->CycleInspectionRobot(1);
				Step = 12; Ready = Now + 0.8;
				return true;
			case 12:
			{
				ARobotPawn* Mine = Cast<ARobotPawn>(P->GetPawn());
				Check(Mine && !Game->WatchedCabin() && P->GetViewTarget() == Mine, TEXT("a pilot in the fight keeps the view of their own robot"));
				Check(!FRobotCockpit::Watching(*P) && !FRobotCockpit::Active(*P) && EngagedCabins() == 0, TEXT("no cabin is engaged for a pilot with the pilot view switched off"));
				Shoot(TEXT("pilot"));
				// the pilot's robot is destroyed: they watch a teammate, and 5 sits them in its cabin
				Game->bWatchCockpit = false;
				if (Mine) { Mine->bSafe = false; Kill(Mine); }
				Check(Game->IsPlayerSpectating() && !P->GetPawn() && Game->ViewedRobot() && Game->ViewedRobot()->Team == 0, TEXT("a pilot whose robot is out watches a living teammate"));
				Game->ToggleWatchCockpit();
				Step = 13; Ready = Now + 0.8;
				return true;
			}
			case 13:
			{
				First = Game->WatchedCabin();
				Check(First.IsValid() && First->Team == 0 && !First->IsOut() && First.Get() != P->GetPawn(), TEXT("5 after your robot is out sits you in the teammate you watch"));
				Seated(First.Get(), TEXT("teammate seat"));
				Shoot(TEXT("teammate-seat"));
				if (First.IsValid()) { First->bSafe = false; Kill(First.Get()); }
				Step = 14; Ready = Now + 0.8;
				return true;
			}
			default:
			{
				ARobotPawn* NextSeat = Game->WatchedCabin();
				Check(Game->State == ERobotMatchState::Fight && NextSeat && NextSeat != First.Get() && NextSeat->Team == 0 && !NextSeat->IsOut(), TEXT("when the robot sat in is destroyed, the seat moves to the teammate the camera follows next"));
				Seated(NextSeat, TEXT("next teammate"));
				Shoot(TEXT("teammate-next"));
				return End();
			}
			}
		}

		bool End()
		{
			if (PC()) Key(EKeys::Five, false);
			FRobotVideo::Get().bCockpitView = bWasCockpit; // a review does not change the player's saved choice
			if (G()) { G()->bWatchCockpit = false; G()->EnterMenu(); G()->SetMode(WasMode); }
			UE_LOG(LogTemp, Display, TEXT("SPECTATOR_COCKPIT_TEST_COMPLETE passed=%d failed=%d pictures=%s"), Passed, Failed, bCapture ? *Dir : TEXT("none"));
			if (bQuit) FPlatformMisc::RequestExit(false);
			return false;
		}
	};

	void Run(const TArray<FString>& Args, UWorld* W)
	{
		ARobotDuelGameMode* Game = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
		if (!Game || !W->GetFirstPlayerController()) { UE_LOG(LogTemp, Warning, TEXT("rd.SpectatorCockpitReview needs the game running as the host.")); return; }
		TSharedRef<FSpectatorCockpitReview> T = MakeShared<FSpectatorCockpitReview>();
		T->World = W;
		T->bCapture = Args.Contains(TEXT("capture"));
		T->bQuit = Args.Contains(TEXT("quit"));
		// the pilot view stays off: a spectator's seat must not depend on it
		T->bWasCockpit = FRobotVideo::Get().bCockpitView;
		T->WasMode = Game->Mode;
		FRobotVideo::Get().bCockpitView = false;
		if (ARobotPlayerController* P = Cast<ARobotPlayerController>(W->GetFirstPlayerController())) P->bInspectionControlsVisible = true; // the Cabin button is checked
		T->Started = FPlatformTime::Seconds();
		T->Ready = T->Started + 0.2;
		T->Dir = FPaths::ProjectSavedDir() / TEXT("SpectatorCockpit");
		IFileManager::Get().MakeDirectory(*T->Dir, true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float) { return T->Tick(); }));
	}
	FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.SpectatorCockpitReview"),
		TEXT("Robot Duel: sit a spectator in the cabins of a 3 vs 3 AI vs AI match and check the view. [capture] saves screenshots to Saved/SpectatorCockpit, [quit] exits afterwards."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
