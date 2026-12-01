#include "RobotModules.h"
#include "RobotPawn.h"
#include "RobotDuelGameMode.h"
#include "RobotWar.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING
namespace
{
	void DroneCheck(const TArray<FString>& Args,UWorld* W)
	{
		if(!W)return;int32 Passed=0,Failed=0;auto Check=[&](bool Good,const TCHAR* Name){Good?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("DRONE_SERVICE_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Name);};
		auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();G->EnterMenu();G->SetMode(ERobotMatchMode::Team3v3);G->SetMapChoice(3);FRobotLoadout Lo;Lo.Chassis=TEXT("brawler");Lo.Legs=TEXT("walker");Lo.Reactor=TEXT("standard");Lo.Armor=TEXT("light");Lo.Weapons.Add(TEXT("armL"),TEXT("mg"));G->bUseCustomLoadouts=true;G->PlayerLoadout=G->EnemyLoadout=Lo;G->StartMatch();G->Countdown=0;G->Tick(.016f);G->SetActorTickEnabled(false);G->War->SetActorTickEnabled(false);G->War->T=10.f;
		for(ARobotPawn* R:G->Robots){R->SetActorTickEnabled(false);if(auto* C=R->GetController())C->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R))M->SetComponentTickEnabled(false);}
		auto* C=URobotCombatSubsystem::Get(W);auto* Source=G->Robots[0].Get();auto* Enemy=G->Robots[1].Get();Source->bSafe=Enemy->bSafe=false;Source->Place(FVector2D(40000,0),0);Enemy->Place(FVector2D(44000,0),0);FModuleMk M;M.Hp=40.f;
		for(int32 Kind=0;Kind<6;++Kind)for(int32 Gun=0;Gun<2;++Gun)
		{
			auto* D=W->SpawnActor<ARobotDrone>();D->Init(Enemy,ERobotDroneKind(Kind),M,0);D->SetActorTickEnabled(false);D->SetActorLocation(FVector(42000,0,1500));const FVector Origin(40000,0,1500),Dir=FVector::ForwardVector;const int32 Before=Source->Tally.Drones;
			FRobotShot Shot;Shot.Def=C->Data().Weapons.FindChecked(Gun?TEXT("laser"):TEXT("mg"));Shot.Damage=200.f;Shot.Pen=50.f;Shot.bNoMods=true;FHitResult Hit;
			Check(C->FirstHit(Origin,Dir,30.f,Source,Hit) && Hit.GetActor()==D,TEXT("enemy drone has a real shootable collision target"));
			if(Gun)C->Hitscan(Source,Shot,Origin,Dir);else {auto* P=C->SpawnProjectile(Source,Shot,Origin,Dir);for(int32 I=0;I<1000 && !P->IsActorBeingDestroyed();++I)P->Tick(.001f);}
			Check(!D->bAlive || D->IsActorBeingDestroyed(),TEXT("native bullet/laser can shoot down this drone kind"));Check(Source->Tally.Drones==Before+1,TEXT("one shot-down drone increments the shooter's drone tally once"));
		}
		Enemy->bSafe=true;FRobotShot Probe;Probe.Def=C->Data().Weapons.FindChecked(TEXT("mg"));Probe.Damage=5.f;Probe.Pen=20.f;Probe.bNoMods=true;
		auto* Remote=W->SpawnActor<ARobotDrone>();Remote->Init(Enemy,ERobotDroneKind::Gun,M,0);Remote->SetActorTickEnabled(false);Remote->SetActorLocation(FVector(42000,0,1500));C->Hitscan(Source,Probe,FVector(40000,0,1500),FVector::ForwardVector);Check(Remote->Hp<Remote->MaxHp,TEXT("a drone outside the dome stays shootable when its owner is shopping"));Remote->Destroy();
		const FVector Shop(G->War->Shops[0],1500.f);Remote=W->SpawnActor<ARobotDrone>();Remote->Init(Enemy,ERobotDroneKind::Gun,M,0);Remote->SetActorTickEnabled(false);Remote->SetActorLocation(Shop);C->Hitscan(Source,Probe,Shop-FVector(3000,0,0),FVector::ForwardVector);Check(Remote->Hp==Remote->MaxHp,TEXT("a drone physically inside a shop dome retains the dome's protection"));Remote->Destroy();
		Remote=W->SpawnActor<ARobotDrone>();Remote->Init(Source,ERobotDroneKind::Gun,M,0);Remote->SetActorTickEnabled(false);Remote->SetActorLocation(FVector(42000,0,1500));C->Hitscan(Source,Probe,FVector(40000,0,1500),FVector::ForwardVector);Check(Remote->Hp==Remote->MaxHp,TEXT("friendly drones do not take friendly fire"));Remote->Destroy();Enemy->bSafe=false;
		Source->Place(G->War->Bases[0],0);Source->Vel=FVector::ZeroVector;auto* MC=URobotModuleComponent::Of(Source);FFittedModule Fleet;Fleet.Id=TEXT("attackDrone");Fleet.S.Hp=40.f;Fleet.S.Count=2;Fleet.S.Damage=5.f;MC->AddModule(Fleet);
		// The fitted module must exist in the loadout too, so an actual refit rebuilds its sockets.
		G->War->Sides[0].Lo.Modules.Add(TEXT("attackDrone"));Source->Loadout.Modules.Add(TEXT("attackDrone"));
		for(ARobotDrone* D:MC->Drones)if(IsValid(D))D->Hurt(1000.f,Enemy);
		auto Advance=[&](float Seconds){const int32 Steps=FMath::CeilToInt(Seconds/.05f);for(int32 I=0;I<Steps;++I)MC->TickComponent(Seconds/Steps,LEVELTICK_All,nullptr);};
		Advance(19.8f);Check(MC->LiveDrones()==0 && MC->MissingDrones()==2,TEXT("standing at base cannot rebuild before twenty seconds"));Advance(.3f);Check(MC->LiveDrones()==1 && MC->MissingDrones()==1,TEXT("twenty seconds at base rebuilds one drone, not the entire fleet"));Advance(20.f);Check(MC->LiveDrones()==2 && MC->MissingDrones()==0,TEXT("the second drone uses its own subsequent service interval"));
		for(ARobotDrone* D:MC->Drones)if(IsValid(D) && D->bAlive){D->Hurt(1000.f,Enemy);break;}
		Source->Place(FVector2D::ZeroVector,0);Source->Vel=FVector::ZeroVector;Advance(89.8f);Check(MC->MissingDrones()==1,TEXT("field rebuild cannot complete before ninety simulation seconds"));Advance(.3f);Check(MC->MissingDrones()==0,TEXT("ninety simulation seconds rebuilds a drone in the field"));
		for(ARobotDrone* D:MC->Drones)if(IsValid(D) && D->bAlive){D->Hurt(1000.f,Enemy);break;}Advance(40.f);const float Progress=MC->DroneRebuildFraction();
		G->War->SwapRobot(0,false);Source=G->Robots[0];Source->SetActorTickEnabled(false);MC=URobotModuleComponent::Of(Source);MC->SetComponentTickEnabled(false);
		Check(MC->MissingDrones()>0 && FMath::IsNearlyEqual(MC->DroneRebuildFraction(),Progress,.0001f),TEXT("a real refit retains missing drones and the existing rebuild progress"));
		Source->Place(G->War->Bases[0],0);Source->Vel=FVector(3,0,0);const float BeforeMove=MC->DroneRebuildFraction();Advance(1.f);Check(FMath::IsNearlyEqual(MC->DroneRebuildFraction()-BeforeMove,1.f/90.f,.0001f),TEXT("moving at base receives the field rate, not the standing service rate"));Source->Vel=FVector::ZeroVector;
		const float BeforePause=MC->DroneRebuildFraction();G->ToggleSimulationPause();Advance(1.f);Check(MC->DroneRebuildFraction()==BeforePause,TEXT("pause freezes the drone rebuild timer"));G->ToggleSimulationPause();Advance(20.1f);Check(MC->MissingDrones()==0,TEXT("service resumes after pause and spawns a live drone"));
		bool Full=true;for(ARobotDrone* D:MC->Drones)if(IsValid(D) && D->bAlive)Full&=D->Hp==D->MaxHp;Check(Full,TEXT("rebuilt drones spawn at full HP"));
		UE_LOG(LogTemp,Display,TEXT("DRONE_SERVICE_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);if(Args.Contains(TEXT("quit")))FPlatformMisc::RequestExit(false);
	}
	FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.DroneServiceTest"),TEXT("Actual shoot-down of six drone kinds with bullets/lasers, twenty/ninety second sequential service, refits and pause. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&DroneCheck));
}
#endif
