#include "RobotAIController.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "RobotProjectile.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING
namespace
{
	void Run(const TArray<FString>& Args,UWorld* W)
	{
		if(!W)return;int32 Passed=0,Failed=0;auto Check=[&](bool Ok,const FString& Name){Ok?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("ANTI_DRONE_TEST %s: %s"),Ok?TEXT("PASS"):TEXT("FAIL"),*Name);};
		auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();G->EnterMenu();G->SetMapChoice(0);G->SetMode(ERobotMatchMode::Watch);G->bUseCustomLoadouts=true;
		FRobotLoadout Lo;Lo.Chassis=TEXT("brawler");Lo.Legs=TEXT("walker");Lo.Reactor=TEXT("standard");Lo.Armor=TEXT("light");Lo.Weapons.Add(TEXT("armL"),TEXT("mg"));G->PlayerLoadout=G->EnemyLoadout=Lo;G->StartMatch();G->Countdown=0;G->Tick(.016f);G->SetActorTickEnabled(false);
		auto* Combat=URobotCombatSubsystem::Get(W);auto* R=G->Robots[0].Get();auto* T=G->Robots[1].Get();auto* AI=Cast<ARobotAIController>(R->GetController());
		for(ARobotPawn* P:G->Robots){P->SetActorTickEnabled(false);P->bSafe=false;if(auto* C=P->GetController())C->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(P))M->SetComponentTickEnabled(false);}
		for(TActorIterator<ARobotDrone> It(W);It;++It)It->Destroy();
		R->Place(FVector2D(50000,50000),0);T->Place(FVector2D(52500,50000),PI);R->Stats.Speed=R->Stats.Accel=0;R->SuperCd=100000;
		auto* Cover=W->SpawnActor<AActor>();auto* Wall=NewObject<UBoxComponent>(Cover);Cover->SetRootComponent(Wall);Wall->SetBoxExtent(FVector(100,900,1500));Wall->SetCollisionEnabled(ECollisionEnabled::QueryOnly);Wall->SetCollisionObjectType(ECC_WorldStatic);Wall->SetCollisionResponseToAllChannels(ECR_Block);Wall->RegisterComponent();Cover->SetActorLocation(R->TorsoPos()+FVector(1250,0,0));
		const FVector DroneSpot=R->TorsoPos()+FVector(900,650,120);FModuleMk Module;Module.Hp=30;
		auto Spawn=[&](ARobotPawn* Owner,const FVector& At){auto* Dr=W->SpawnActor<ARobotDrone>();Dr->Init(Owner,ERobotDroneKind::Gun,Module,0);Dr->SetActorTickEnabled(false);Dr->SetActorLocation(At);return Dr;};
		auto Reset=[&](){R->Input=FRobotInput();R->Vel=FVector::ZeroVector;R->Heat=0;R->bOverheated=false;AI->Setup(T,TEXT("hard"));AI->L.Reaction=.03f;AI->L.AimError=0;AI->L.Lead=1;AI->L.HeatLimit=1;};
		auto Step=[&](ARobotDrone* Drone,float Seconds)
		{
			for(int32 I=0;I<FMath::CeilToInt(Seconds*120);++I)
			{
				AI->Tick(1.f/120.f);R->Tick(1.f/120.f);if(Drone && Drone->bAlive)Drone->AddActorWorldOffset(Drone->Vel*(RD_M/120.f));
				TArray<ARobotProjectile*> Rounds;for(TActorIterator<ARobotProjectile> It(W);It;++It)if(!It->IsActorBeingDestroyed())Rounds.Add(*It);for(auto* P:Rounds)if(IsValid(P) && !P->IsActorBeingDestroyed())P->Tick(1.f/120.f);
			}
		};
		TArray<FString> Guns={TEXT("mg"),TEXT("laser"),TEXT("arc")};const auto& D=URobotDuelDataSubsystem::D(W);
		for(const auto& Pair:D.Weapons)if(Pair.Value.Kind==TEXT("rocket") && Pair.Value.bGuided && !Pair.Value.bHasCluster && Pair.Value.Splash<5.f){Guns.Add(Pair.Key);break;}
		for(const FString& Id:Guns)
		{
			for(TActorIterator<ARobotProjectile> It(W);It;++It)It->Destroy();auto& Gun=R->Weapons[0];Gun.Fit.Def=D.Weapons.FindChecked(Id);Gun.Fit.Def.Spread=0;Gun.Fit.Damage=FMath::Max(30.f,Gun.Fit.Def.Damage);Gun.Fit.Pen=Gun.Fit.Def.Pen;Gun.LocalHeat=Gun.RecoveryLeft=Gun.Cd=0;Gun.bThermalLocked=false;
			Reset();auto* Drone=Spawn(T,DroneSpot);if(Id==TEXT("mg"))Drone->Vel=FVector(0,.7f,0);const int32 Shots=R->Tally.Shots;Step(Drone,4.f);
			Check(R->Tally.Shots>Shots && !Drone->bAlive,Id+TEXT(": native AI fire shoots down an exposed drone while the robot remains behind a wall"));
			Check(AI->Target.Get()==T,Id+TEXT(": tactical drone attack retains the strategic robot target"));Drone->Destroy();
		}
		auto& Gun=R->Weapons[0];Gun.Fit.Def=D.Weapons.FindChecked(TEXT("mg"));Gun.Fit.Damage=30;Gun.Fit.Def.Spread=0;Gun.LocalHeat=Gun.RecoveryLeft=Gun.Cd=0;Gun.bThermalLocked=false;
		Reset();auto* Friendly=Spawn(R,DroneSpot);Step(Friendly,.8f);Check(!AI->DroneTarget.IsValid() && Friendly->Hp==Friendly->MaxHp,TEXT("friendly drone is never selected or damaged"));Friendly->Destroy();
		Reset();auto* Hidden=Spawn(T,T->TorsoPos()+FVector(0,100,100));Step(Hidden,.8f);Check(!AI->DroneTarget.IsValid() && Hidden->Hp==Hidden->MaxHp,TEXT("occluded enemy drone does not bypass wall clearance"));Hidden->Destroy();
		Reset();auto* Exposed=Spawn(T,DroneSpot);AI->Tick(.1f);Check(AI->DroneTarget.Get()==Exposed,TEXT("visible drone is acquired while the body is blocked"));
		Wall->SetCollisionEnabled(ECollisionEnabled::NoCollision);Step(Exposed,.5f);Check(!AI->DroneTarget.IsValid() && AI->Target.Get()==T,TEXT("AI returns to the robot when a clear body shot becomes available"));Exposed->Destroy();Cover->Destroy();
		UE_LOG(LogTemp,Display,TEXT("ANTI_DRONE_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);if(Args.Contains(TEXT("quit")))FPlatformMisc::RequestExit(false);
	}
	FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.AntiDroneTest"),TEXT("Real AI pose, trigger and projectile/hitscan drone kills with an occluded robot, friendly/blocked drone rejection, and return to robot fire. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
