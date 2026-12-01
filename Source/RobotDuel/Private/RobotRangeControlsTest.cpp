// Integration checks against real emitter ticks, cooldowns and the manual lab trigger.
#include "RobotWeaponRange.h"
#include "RobotDuelGameMode.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FRangeControlsCheck
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<ARobotWeaponRange> Lab;
		TWeakObjectPtr<ARobotRangeEmitter> Emitter;
		FTimerHandle Timer;
		int32 Phase=0,Passed=0,Failed=0,SeenShots=0;
		float Started=0.f,PreviousShot=-1.f,LastGap=0.f,ReadyAt=0.f;
		bool bQuit=false;
		void Check(bool Good,const TCHAR* Name){Good?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("RANGE_CONTROLS_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Name);}
		void FindEmitter(){for(TActorIterator<ARobotRangeEmitter> I(World.Get());I;++I)if(!I->IsActorBeingDestroyed())Emitter=*I;SeenShots=0;PreviousShot=-1.f;}
		void End()
		{
			World->GetTimerManager().ClearTimer(Timer);
			UE_LOG(LogTemp,Display,TEXT("RANGE_CONTROLS_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);
			if(bQuit)FPlatformMisc::RequestExit(false);
		}
		void Step()
		{
			if(!World.IsValid() || !Lab.IsValid() || !Emitter.IsValid()){Check(false,TEXT("lab actors survive"));End();return;}
			const float Now=World->GetTimeSeconds();
			if(Emitter->Tally.Shots>SeenShots)
			{
				if(PreviousShot>=0.f)LastGap=Now-PreviousShot;
				PreviousShot=Now;SeenShots=Emitter->Tally.Shots;
			}
			if(Now<ReadyAt)return;
			if(Phase==0)
			{
				Started=Now;Lab->Fire();Lab->Fire();Phase=1;return;
			}
			if(Phase==1)
			{
				if(SeenShots<2 && Now-Started<.7f)return;
				Check(SeenShots==2,TEXT("two immediate manual commands produce two MG shots at 0.1x"));
				Check(Now-Started<.5f,TEXT("manual fire has no 2.4-second observation lockout"));
				Check(LastGap>=.095f,TEXT("queued shot respects native MG cooldown"));
				Lab->Fire();Phase=2;return;
			}
			if(Phase==2)
			{
				if(SeenShots<3 && Now-Started<1.f)return;
				Check(SeenShots==3,TEXT("click during native reload waits and fires instead of expiring"));
				Check(LastGap>=.095f,TEXT("third shot also preserves native cooldown"));
				ReadyAt=Now+.3f;Phase=3;return;
			}
			if(Phase==3)
			{
				Check(SeenShots==3 && !Emitter->Input.bFireL && !Emitter->Input.bFireR,TEXT("Single releases trigger and does not fire extra rounds"));
				Lab=ARobotWeaponRange::Open(World.Get(),{TEXT("railgun"),TEXT("single")});FindEmitter();
				World->GetAuthGameMode<ARobotDuelGameMode>()->SetSimulationSpeed(.1f);
				Started=Now;Lab->Fire();Lab->Fire();Phase=4;return;
			}
			if(Phase==4)
			{
				if(SeenShots<2 && Now-Started<4.f)return;
				const float NativeInterval=1.f/Emitter->Weapons[0].Fit.Def.FireRate;
				Check(SeenShots==2,TEXT("queued slow railgun shot survives a long native reload"));
				Check(LastGap>=NativeInterval-.01f,TEXT("railgun reload duration is unchanged"));
				End();
			}
		}
	};
	TSharedPtr<FRangeControlsCheck> ControlsCheck;
	void RunControlsCheck(const TArray<FString>& Args,UWorld* W)
	{
		if(!W)return;
		auto T=MakeShared<FRangeControlsCheck>();T->World=W;T->bQuit=Args.Contains(TEXT("quit"));
		T->Lab=ARobotWeaponRange::Open(W,{TEXT("mg"),TEXT("single")});T->FindEmitter();
		W->GetAuthGameMode<ARobotDuelGameMode>()->SetSimulationSpeed(.1f);T->ReadyAt=W->GetTimeSeconds()+.1f;
		ControlsCheck=T;W->GetTimerManager().SetTimer(T->Timer,[T]{T->Step();},.005f,true);
	}
	FAutoConsoleCommandWithWorldAndArgs ControlsTest(TEXT("rd.RangeControlsTest"),TEXT("Check manual slow-motion firing, input queue and native cooldowns. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunControlsCheck));
}
#endif
