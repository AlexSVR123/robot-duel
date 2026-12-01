#include "RobotDuelGameMode.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotModules.h"
#include "RobotCombat.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING
namespace
{
	void Run(const TArray<FString>& Args,UWorld* W)
	{
		if(!W)return;int32 Passed=0,Failed=0;auto Check=[&](bool Ok,const TCHAR* Name){Ok?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("REFIT_MOVEMENT_TEST %s: %s"),Ok?TEXT("PASS"):TEXT("FAIL"),Name);};
		auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();G->EnterMenu();G->SetMode(ERobotMatchMode::Team3v3);G->SetMapChoice(3);G->StartMatch();G->Countdown=0;G->Tick(.016f);G->SetActorTickEnabled(false);G->War->SetActorTickEnabled(false);G->War->T=10;G->War->Sides[0].Credits=10000;
		for(ARobotPawn* R:G->Robots){R->SetActorTickEnabled(false);if(auto* C=R->GetController())C->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R))M->SetComponentTickEnabled(false);}
		auto* Old=G->Robots[0].Get();auto* PC=Cast<ARobotPlayerController>(W->GetFirstPlayerController());Old->Place(FVector2D(50000,50000),.4f);Old->AddActorWorldOffset(FVector(0,0,800));Old->Vel=FVector(3,2,4);Old->Input.Throttle=1;Old->Input.Turn=.25f;Old->Input.Strafe=.5f;Old->bSafe=true;
		PC->SetControlRotation(FRotator(-18,73,0));const FRotator View=PC->GetControlRotation();const FVector Location=Old->GetActorLocation(),Velocity=Old->Vel;const float Feet=Location.Z-Old->HalfHeightM*RD_M;
		const auto Q=G->War->Buy(0,FWarItem::Gun(TEXT("armR"),TEXT("mg")));auto* R=G->Robots[0].Get();R->SetActorTickEnabled(false);
		Check(Q.bOk && R!=Old && PC->GetPawn()==R,TEXT("an actual shop transaction refits the player robot"));
		Check(FVector2D(R->GetActorLocation()).Equals(FVector2D(Location),.01) && FMath::IsNearlyEqual(float(R->GetActorLocation().Z)-R->HalfHeightM*RD_M,Feet,.01f),TEXT("refit preserves horizontal position and airborne foot height"));
		Check(R->Vel.Equals(Velocity,.001),TEXT("refit preserves movement and vertical momentum"));
		Check(R->Input.Throttle==1 && R->Input.Turn==.25f && R->Input.Strafe==.5f,TEXT("refit preserves held movement controls"));
		Check(PC->GetControlRotation().Equals(View,.01f),TEXT("refit preserves player camera aim instead of resetting it to the hull"));
		R->Place(FVector2D(50000,50000),0);R->Vel=FVector::ZeroVector;R->Input=FRobotInput();R->Input.Throttle=1;const FVector Start=R->GetActorLocation();bool Smooth=true;float PreviousX=Start.X;
		for(int32 I=0;I<180;++I){R->Tick(1.f/60.f);const float X=R->GetActorLocation().X;Smooth&=X>=PreviousX-.01f && X-PreviousX<=R->Stats.Speed*RD_M/60.f+1.f;PreviousX=X;}
		Check(R->GetActorLocation().X-Start.X>500.f && Smooth,TEXT("held forward input walks continuously without position resets after refit"));
		UE_LOG(LogTemp,Display,TEXT("REFIT_MOVEMENT_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);if(Args.Contains(TEXT("quit")))FPlatformMisc::RequestExit(false);
	}
	FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.RefitMovementTest"),TEXT("Check real refit purchase preserves pose, view, momentum, controls and forward movement. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
