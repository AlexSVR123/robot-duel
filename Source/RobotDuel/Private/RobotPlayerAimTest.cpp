#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotAIController.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "RobotModules.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING
namespace
{
	void PlayerAimCheck(const TArray<FString>& Args,UWorld* World)
	{
		if(!World)return;int32 Pass=0,Fail=0;auto Check=[&](bool Good,const FString& Label){Good?++Pass:++Fail;UE_LOG(LogTemp,Display,TEXT("PLAYER_AIM_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),*Label);};
		auto* C=URobotCombatSubsystem::Get(World);const bool Before=C->bFighting;C->bFighting=true;
		const TCHAR* Guns[]={TEXT("mg"),TEXT("mortar"),TEXT("laser"),TEXT("cwLaser"),TEXT("arc"),TEXT("gauss")};
		for(const TCHAR* Id:Guns)for(int32 Sample=0;Sample<(FString(Id)==TEXT("mortar")?2:3);++Sample)
		{
			FRobotLoadout Lo;Lo.Chassis=TEXT("brawler");Lo.Legs=TEXT("walker");Lo.Reactor=TEXT("standard");Lo.Armor=TEXT("light");Lo.Weapons.Add(TEXT("armL"),Id);
			FActorSpawnParameters Spawn;Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			auto* R=World->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(),FTransform::Identity,Spawn);R->InitRobot(0,Lo,FItemStateFn(),TEXT("Player aiming fixture"));R->Place(FVector2D(40000,7000),0);R->SetActorTickEnabled(false);R->SuperId.Reset();
			auto* T=World->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(),FTransform::Identity,Spawn);T->InitRobot(1,Lo,FItemStateFn(),TEXT("Aim target"));T->SetActorTickEnabled(false);T->SuperId.Reset();
			auto& W=R->Weapons[0];W.Fit.Def.Spread=0.f;W.Cd=100000.f;const float Range=W.Fit.Def.Range;const float Distance=Range*(Sample==2?2.f:Sample?.9f:.4f);
			T->Place(FVector2D(40000+Distance*RD_M,7000),PI);if(Sample)T->AddActorWorldOffset(FVector(0,0,220.f));for(auto& Part:T->Parts){Part.Value.Hp=Part.Value.MaxHp=100000.f;}T->PilotHp=T->PilotMax=100000.f;
			R->Input=FRobotInput();R->Input.bHasAim=true;R->Input.Aim=T->TorsoPos();
			for(int32 I=0;I<150;++I)R->Tick(1.f/120.f);
			FVector Aim;float Flight=0.f;const FVector Muzzle=W.Muzzle->GetComponentLocation();const bool Solved=ARobotAIController::SolveIntercept(Muzzle,R->Input.Aim,FVector::ZeroVector,W.Fit.Def,0.f,Aim,Flight);
			const FVector Expected=(Aim-Muzzle).GetSafeNormal();const float Alignment=FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Expected,W.Muzzle->GetForwardVector()),-1.f,1.f)));
			Check(Solved && Alignment<.15f,FString::Printf(TEXT("%s %.1fm: the physical human gun converges to its own ballistic/direct aim (%.3f deg)"),Id,Distance,Alignment));
			auto Health=[&](){double Total=T->PilotHp;for(const auto& P:T->Parts)Total+=P.Value.Hp;for(const auto& P:T->Tiles)Total+=P.Hp;return Total;};const double Hp=Health();W.Cd=0.f;R->Input.bFireL=true;R->Tick(1.f/120.f);R->Input.bFireL=false;
			if(!W.Fit.Def.IsHitscan())
			{
				TArray<ARobotProjectile*> Rounds;for(TActorIterator<ARobotProjectile> It(World);It;++It)if(It->ShotOwner.Get()==R && !It->IsActorBeingDestroyed())Rounds.Add(*It);
				for(auto* P:Rounds)for(int32 I=0;I<6000 && !P->IsActorBeingDestroyed();++I)P->Tick(.001f);
			}
			Check(Health()<Hp-.01,FString::Printf(TEXT("%s %.1fm: actual player firing hits the elevated/distant robot instead of the ground"),Id,Distance));
			R->Destroy();T->Destroy();
		}
		C->bFighting=Before;UE_LOG(LogTemp,Display,TEXT("PLAYER_AIM_TEST_COMPLETE passed=%d failed=%d"),Pass,Fail);if(Args.Contains(TEXT("quit")))FPlatformMisc::RequestExit(false);
	}
	FAutoConsoleCommandWithWorldAndArgs Command(TEXT("rd.PlayerAimTest"),TEXT("Actual human gun poses and native shots: MG, mortar, laser, held laser, arc and gauss at near/far elevated targets. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&PlayerAimCheck));
}
#endif


#if !UE_BUILD_SHIPPING
namespace
{
	void MissileLaunchCheck(const TArray<FString>& Args,UWorld* World)
	{
		if(!World)return;
		int32 Pass=0,Fail=0;
		auto Check=[&](bool Good,const FString& Label){Good?++Pass:++Fail;UE_LOG(LogTemp,Display,TEXT("MISSILE_LAUNCH_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),*Label);};
		auto* C=URobotCombatSubsystem::Get(World);const bool Before=C->bFighting;C->bFighting=true;
		for(const TCHAR* Id:{TEXT("atgm"),TEXT("tandem")})
		for(const TCHAR* Slot:{TEXT("armL"),TEXT("shoulderR")})
		for(float Distance:{40.f,180.f})
		{
			FRobotLoadout Lo;Lo.Chassis=TEXT("brawler");Lo.Legs=TEXT("walker");Lo.Reactor=TEXT("standard");Lo.Armor=TEXT("light");Lo.Weapons.Add(Slot,Id);
			FActorSpawnParameters Spawn;Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			auto* R=World->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(),FTransform::Identity,Spawn);
			R->InitRobot(0,Lo,FItemStateFn(),TEXT("Manual missile fixture"));R->Place(FVector2D(40000,7000),0);R->SetActorTickEnabled(false);R->SuperId.Reset();R->Enemy.Reset();
			if(R->Weapons.Num()!=1){Check(false,TEXT("fixture has its fitted missile launcher"));R->Destroy();continue;}
			auto& W=R->Weapons[0];W.Fit.Def.Spread=0.f;W.Cd=100000.f;
			R->Input=FRobotInput();R->Input.bHasAim=true;
			R->Input.Aim=W.Muzzle->GetComponentLocation()+FVector(Distance*RD_M,0,0);
			for(int32 I=0;I<150;++I)R->Tick(1.f/120.f);
			const FVector O=W.Muzzle->GetComponentLocation();
			const FVector Expected=(R->Input.Aim-O).GetSafeNormal();
			const float Alignment=FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Expected,W.Muzzle->GetForwardVector()),-1.f,1.f)));
			const FString Label=FString::Printf(TEXT("%s %s %.0fm"),Id,Slot,Distance);
			Check(Alignment<.15f,Label+FString::Printf(TEXT(": unlocked physical launcher points down the crosshair line (error %.3f deg)"),Alignment));
			W.Cd=0.f;R->Input.bFireL=FString(Slot)==TEXT("armL");R->Input.bFireS=FString(Slot)==TEXT("shoulderR");R->Tick(1.f/120.f);R->Input.bFireL=R->Input.bFireS=false;
			TArray<ARobotProjectile*> Rounds;
			for(TActorIterator<ARobotProjectile> It(World);It;++It)if(It->ShotOwner.Get()==R && !It->IsActorBeingDestroyed())Rounds.Add(*It);
			Check(Rounds.Num()==1 && FVector::DotProduct(Rounds[0]->Vel.GetSafeNormal(),(R->Input.Aim-Rounds[0]->GetActorLocation()).GetSafeNormal())>FMath::Cos(.2f*PI/180.f),
				Label+TEXT(": actual missile launches along the crosshair without a mortar-style loft"));
			if(FString(Id)==TEXT("tandem"))
			{
				for(int32 I=0;I<38;++I)R->Tick(1.f/120.f);
				Rounds.Reset();bool Aligned=true;
				for(TActorIterator<ARobotProjectile> It(World);It;++It)if(It->ShotOwner.Get()==R && !It->IsActorBeingDestroyed())
				{
					Rounds.Add(*It);
					Aligned &= FVector::DotProduct(It->Vel.GetSafeNormal(),(R->Input.Aim-It->GetActorLocation()).GetSafeNormal())>FMath::Cos(.2f*PI/180.f);
				}
				Check(Rounds.Num()==2 && Aligned,Label+TEXT(": both real delayed Tandem rounds retain direct launch without a target lock"));
			}
			for(auto* P:Rounds)P->Destroy();
			R->Destroy();
		}

		// Exercise guidance itself, then remove its target. Losing lock must continue
		// the existing physical flight, rather than acquiring an upward waypoint.
		FRobotLoadout Lo;Lo.Chassis=TEXT("brawler");Lo.Legs=TEXT("walker");Lo.Reactor=TEXT("standard");Lo.Armor=TEXT("light");
		FActorSpawnParameters Spawn;Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		auto* Source=World->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(),FTransform::Identity,Spawn);
		Source->InitRobot(0,Lo,FItemStateFn(),TEXT("Guidance source"));Source->Place(FVector2D(40000,7000),0);Source->SetActorTickEnabled(false);
		auto* Target=World->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(),FTransform::Identity,Spawn);
		Target->InitRobot(1,Lo,FItemStateFn(),TEXT("Guidance target"));Target->Place(FVector2D(47000,9000),0);Target->AddActorWorldOffset(FVector(0,0,20000));Target->SetActorTickEnabled(false);
		for(const TCHAR* Id:{TEXT("atgm"),TEXT("tandem")})
		{
			FRobotShot Shot;Shot.Def=C->Data().Weapons.FindChecked(Id);Shot.Damage=1.f;Shot.Pen=0.f;Shot.bNoMods=true;
			const FVector O(40000,7000,Target->TorsoPos().Z);
			auto* P=C->SpawnProjectile(Source,Shot,O,FVector::ForwardVector,Target,TEXT("torso"),75.f,FMath::Cos(65.f*PI/180.f));
			if(!P){Check(false,FString(Id)+TEXT(": missile exists"));continue;}
			P->SetActorTickEnabled(false);
			P->Tick(.1f);
			Check(P->Vel.Y>1.f,FString(Id)+TEXT(": valid homing still steers toward a real off-axis target"));
			P->ClearHoming();const FVector BeforeLoss=P->Vel.GetSafeNormal();
			P->Tick(.1f);
			Check(FVector::DotProduct(BeforeLoss,P->Vel.GetSafeNormal())>.9999f && P->Vel.Z<0.f,
				FString(Id)+TEXT(": lock loss continues the current flight without a skyward turn"));
			P->Destroy();
			P=C->SpawnProjectile(Source,Shot,O,FVector::ForwardVector);
			P->SetActorTickEnabled(false);
			for(int32 I=0;I<132 && !P->IsActorBeingDestroyed();++I)P->Tick(1.f/60.f);
			Check(!P->IsActorBeingDestroyed() && P->Vel.X>37.9f && P->Vel.Z>-.6f,
				FString(Id)+TEXT(": added fuel keeps the real 38 m/s motor burning at 2.2 seconds (old burnout was 1.78 s)"));
			for(int32 I=132;I<300 && !P->IsActorBeingDestroyed();++I)P->Tick(1.f/60.f);
			Check(!P->IsActorBeingDestroyed() && P->Vel.Z<-15.f && P->Vel.X<Shot.Def.Speed,
				FString(Id)+TEXT(": an unlocked missile still falls and loses speed after motor burnout"));
			P->Destroy();
		}
		Source->Destroy();Target->Destroy();C->bFighting=Before;
		UE_LOG(LogTemp,Display,TEXT("MISSILE_LAUNCH_TEST_COMPLETE passed=%d failed=%d"),Pass,Fail);
		if(Args.Contains(TEXT("quit")))FPlatformMisc::RequestExit(false);
	}
	FAutoConsoleCommandWithWorldAndArgs MissileCommand(TEXT("rd.MissileLaunchTest"),TEXT("Actual guided/Tandem manual launches from arm and shoulder, delayed salvo, lock loss and motor burnout. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&MissileLaunchCheck));
}
#endif
