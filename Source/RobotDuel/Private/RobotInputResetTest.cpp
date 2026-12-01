// Reproduce held inputs across real death/respawn, UI handover and viewport key flushing.
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "GameFramework/PlayerInput.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "InputKeyEventArgs.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FInputResetCheck
	{
		UWorld* World; ARobotDuelGameMode* G; ARobotPlayerController* PC;
		int32 Passed=0,Failed=0;
		TArray<FKey> Held={EKeys::W,EKeys::LeftMouseButton,EKeys::RightMouseButton,EKeys::SpaceBar};
		ARobotPawn* Pawn()const{return Cast<ARobotPawn>(PC->GetPawn());}
		void Check(bool Good,const FString& Name)
		{
			Good?++Passed:++Failed;
			UE_LOG(LogTemp,Display,TEXT("INPUT_RESET_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),*Name);
		}
		void Key(const FKey& K,EInputEvent Event)
		{
			PC->InputKey(FInputKeyEventArgs(World->GetGameViewport()->Viewport,FInputDeviceId::CreateFromInternalId(0),K,Event,FPlatformTime::Cycles64()));
		}
		void Keys(EInputEvent Event){for(const auto& K:Held)Key(K,Event);}
		void Frame()
		{
			PC->PlayerInput->ProcessInputStack(TArray<UInputComponent*>(),1.f/60.f,World->IsPaused());
			if(auto* P=Pawn())PC->SetControlRotation(FRotator(-12.f,FMath::RadiansToDegrees(P->HullYaw),0.f));
			PC->PlayerTick(1.f/60.f);
		}
		void Quiet()
		{
			G->SetActorTickEnabled(false);if(G->War)G->War->SetActorTickEnabled(false);PC->SetActorTickEnabled(false);
			for(ARobotPawn* R:G->Robots)if(R)
			{
				R->SetActorTickEnabled(false);R->bSafe=false;
				if(auto* C=R->GetController();C && C!=PC)C->SetActorTickEnabled(false);
				if(auto* M=URobotModuleComponent::Of(R))M->SetComponentTickEnabled(false);
			}
		}
		bool Neutral()const
		{
			const auto* P=Pawn();return P && FMath::IsNearlyZero(P->Input.Throttle) && FMath::IsNearlyZero(P->Input.Turn) &&
				FMath::IsNearlyZero(P->Input.Strafe) && !P->Input.bFireL && !P->Input.bFireR && !P->Input.bFireS && !P->Input.bSuper;
		}
		bool DrivingAndFiring()const
		{
			const auto* P=Pawn();return P && P->Input.Throttle>.1f && P->Input.bFireL && P->Input.bFireR && P->Input.bFireS;
		}
		void Fresh(){Keys(IE_Released);Frame();Keys(IE_Pressed);Frame();}
		void Respawn(int32 Cycle)
		{
			auto* Old=Pawn();auto* War=G->War.Get();
			URobotCombatSubsystem::Get(World)->DestroyRobot(Old,G->TeamRobot(1));Frame();
			Check(Old->IsOut() && Neutral(),TEXT("death clears movement and every fire channel while spectating"));
			const float Deadline=War->Economy(0).RespawnAt;
			Check(Deadline>=0.f,TEXT("the real War death path schedules a respawn"));
			War->T=FMath::Max(War->T,Deadline)+.01f;War->Tick(.01f);Quiet();Frame();
			Check(Pawn() && Pawn()!=Old && Pawn()==G->LocalRobot() && !Pawn()->IsOut(),TEXT("the real respawn replaces the pawn and restores human possession"));
			Check(Neutral(),FString::Printf(TEXT("respawn %d does not inherit held movement or left/right/shoulder fire"),Cycle));
			Keys(IE_Repeat);Frame();
			Check(Neutral(),TEXT("keyboard/mouse repeats cannot reactivate pre-respawn input"));
			Fresh();Check(DrivingAndFiring(),TEXT("a genuine new press restores movement and all three fire channels"));
		}
		void Run()
		{
			G->EnterMenu();G->SetMode(ERobotMatchMode::Team3v3);G->SetMapChoice(1);G->StartMatch();G->FinishPerks();
			G->Countdown=0.f;G->Tick(.016f);Quiet();PC->FlushPressedKeys();Frame();
			Check(G->War && Pawn() && G->State==ERobotMatchState::Fight,TEXT("human War fixture is ready"));
			Fresh();Check(DrivingAndFiring(),TEXT("actual engine key states drive the human pawn before a handover"));
			auto* Before=Pawn();G->War->SwapRobot(0,false);Quiet();Frame();
			Check(Pawn()!=Before && DrivingAndFiring(),TEXT("a normal equipment refit preserves legitimately held controls"));
			Respawn(1);
			G->ToggleSimulationPause();Frame();Check(Neutral(),TEXT("pause clears pilot commands"));
			G->ToggleSimulationPause();Frame();Check(Neutral(),TEXT("resuming cannot inherit buttons held before pause"));
			Fresh();Key(EKeys::LeftAlt,IE_Pressed);Frame();Check(Neutral(),TEXT("Alt inspection consumes pilot input"));
			Key(EKeys::LeftAlt,IE_Released);Frame();Check(Neutral(),TEXT("leaving Alt inspection does not carry held firing into battle"));
			Fresh();PC->OpenSettings();Frame();PC->CloseSettings();Frame();
			Check(Neutral(),TEXT("closing Settings clears right fire and shoulder fire as well as left fire"));
			Fresh();PC->FlushPressedKeys();Frame();Keys(IE_Repeat);Frame();
			Check(Neutral(),TEXT("viewport focus-loss flushing also blocks stale auto-repeat"));
			Fresh();Check(DrivingAndFiring(),TEXT("controls respond normally after focus is restored and keys are pressed again"));
			Respawn(2);Respawn(3);
			Keys(IE_Released);Frame();Check(Neutral(),TEXT("releasing controls ends all movement and firing"));
			PC->FlushPressedKeys();PC->SetActorTickEnabled(true);G->SetActorTickEnabled(true);G->EnterMenu();
			UE_LOG(LogTemp,Display,TEXT("INPUT_RESET_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);
		}
	};
	FAutoConsoleCommandWithWorldAndArgs InputResetTest(TEXT("rd.InputResetTest"),
		TEXT("Actual engine key states through War refit, death/respawn, pause, Alt, Settings and focus-loss flush. [quit]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args,UWorld* W)
		{
			if(!W)return;auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();auto* PC=Cast<ARobotPlayerController>(W->GetFirstPlayerController());
			if(!G || !PC || !PC->PlayerInput)return;
			FInputResetCheck Test{W,G,PC};Test.Run();if(Args.Contains(TEXT("quit")))FPlatformMisc::RequestExit(false);
		}));
}
#endif
