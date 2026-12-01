#include "RobotAIController.h"
#include "RobotPerception.h"
#include "RobotVillageScenery.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING
struct FRobotPerceptionReview
{
	static void Run(const TArray<FString>& Args,UWorld* W)
	{
		int32 Pass=0,Fail=0;auto Check=[&](bool B,const TCHAR* Name){B?++Pass:++Fail;UE_LOG(LogTemp,Display,TEXT("SIGHT_TEST %s: %s"),B?TEXT("PASS"):TEXT("FAIL"),Name);};
		auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();G->EnterMenu();G->SetMode(ERobotMatchMode::Watch);G->SetMapChoice(3);G->SetActorTickEnabled(false);
		auto* Sc=ARobotVillageScenery::Get();auto* C=URobotCombatSubsystem::Get(W);C->bFighting=true;
		FRobotLoadout Lo;Lo.Weapons.Add(TEXT("armL"),TEXT("mg"));FActorSpawnParameters P;P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		auto* R=W->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(),FTransform::Identity,P);auto* T=W->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(),FTransform::Identity,P);
		R->InitRobot(0,Lo,FItemStateFn(),TEXT("Observer"));T->InitRobot(1,Lo,FItemStateFn(),TEXT("Hidden target"));R->Place(FVector2D(50000,50000),0);T->Place(FVector2D(54000,50000),PI);R->SetActorTickEnabled(false);T->SetActorTickEnabled(false);
		auto* AI=W->SpawnActor<ARobotAIController>();AI->Possess(R);AI->SetActorTickEnabled(false);AI->Setup(T,TEXT("normal"));
		FVector Aim;FName Zone;Check(AI->GetWeaponAim(R->Weapons[0],Aim,Zone,false),TEXT("unobstructed enemy can be aimed at"));AI->ObserveTarget();
		const FVector Mid=(R->TorsoPos()+T->TorsoPos())*.5f;
		auto Dense=[&](){Sc->AddFoliageScreen(Mid,FVector(500,1600,2000),.8f);};Dense();
		Check(Sc->FoliageTransmission(R->TorsoPos(),T->TorsoPos())<.25f,TEXT("a dense intervening canopy blocks optical visibility"));
		FHitResult Hit;const FVector Ray=T->TorsoPos()-R->TorsoPos();const bool Impact=C->FirstHit(R->TorsoPos(),Ray.GetSafeNormal(),Ray.Size()/100+1,R,Hit);
		Check(!Impact || Hit.GetActor()==T,TEXT("optical leaf cover does not become a bulletproof wall"));
		Check(!AI->GetWeaponAim(R->Weapons[0],Aim,Zone,false),TEXT("normal AI cannot aim through dense leaves even after seeing the target"));
		const auto Registered=C->AllRobots();for(auto* Other:Registered)if(Other!=R && Other!=T)C->UnregisterRobot(Other);
		AI->Target.Reset();AI->MemoryTarget.Reset();AI->RefreshTeamTarget();AI->Goal=FVector2D(50000,54000);AI->TacT=1;
		AI->Tick(.1f);Check(AI->Target.Get()==T && FMath::Abs(R->Input.Throttle)+FMath::Abs(R->Input.Turn)+FMath::Abs(R->Input.Strafe)>0 && !R->Input.bFireL && !R->Input.bFireR,TEXT("without sight or memory, AI still travels to its objective without firing at the hidden enemy"));
		for(auto* Other:Registered)if(Other!=R && Other!=T)C->RegisterRobot(Other);
		AI->Setup(T,TEXT("hard"));AI->ObserveTarget();Check(!AI->GetWeaponAim(R->Weapons[0],Aim,Zone,false),TEXT("Ace cannot fire at a target it has never seen"));
		Sc->FoliageScreens.Reset();AI->ObserveTarget();const FVector Remembered=AI->LastSeenPoint;
		Dense();T->Place(FVector2D(54000,50800),PI);AI->ObserveTarget();
		Check(AI->LastSeenPoint.Equals(Remembered,.001f),TEXT("hidden movement never updates last-seen coordinates"));
		Check(AI->GetWeaponAim(R->Weapons[0],Aim,Zone,false) && Zone.IsNone(),TEXT("Ace can briefly suppress a last-seen area without a homing lock"));
		Check(FVector::Dist(Aim,T->TorsoPos())>500,TEXT("blind fire does not track the enemy's new hidden position"));
		AI->LastSeenAt-=3;Check(!AI->GetWeaponAim(R->Weapons[0],Aim,Zone,false),TEXT("the blind-fire window expires"));
		Sc->FoliageScreens.Reset();AI->ObserveTarget();Check(AI->GetWeaponAim(R->Weapons[0],Aim,Zone,false),TEXT("a target becomes aimable again when actually visible"));
		ARobotVillageScenery::FTree Tree;Tree.Base=Mid-FVector(0,0,300);Tree.Pivot=Tree.Crown=Mid;Tree.CrownR=600;Tree.Height=1000;Tree.Look=3;
		ARobotVillageScenery::FCluster Cluster;Cluster.Rest=Mid;Cluster.Radius=600;Tree.Clusters.Add(Cluster);Sc->Trees.Add(Tree);
		Check(Sc->FoliageTransmission(R->TorsoPos(),T->TorsoPos())<.25f,TEXT("the real tree-cluster representation provides sight cover"));
		Sc->Trees.Last().Clusters[0].bGone=true;Check(Sc->FoliageTransmission(R->TorsoPos(),T->TorsoPos())>.99f,TEXT("stripped foliage no longer hides the target"));
		Sc->Trees.Last().Clusters[0].bGone=false;Sc->Trees.Last().bBurnt=true;Check(Sc->FoliageTransmission(R->TorsoPos(),T->TorsoPos())>.99f,TEXT("burned-out trees no longer provide leaf concealment"));
		Sc->Trees.Last().bBurnt=false;Check(Sc->FoliageTransmission(R->TorsoPos()+FVector(0,0,3000),T->TorsoPos()+FVector(0,0,3000))>.99f,TEXT("sight above the crown remains open"));
		AI->UnPossess();AI->Destroy();R->Destroy();T->Destroy();
		UE_LOG(LogTemp,Display,TEXT("SIGHT_TEST_COMPLETE passed=%d failed=%d"),Pass,Fail);if(Args.Contains(TEXT("quit")))FPlatformMisc::RequestExit(false);
	}
};
namespace {FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.VisibilityReview"),TEXT("Leaf visibility and fair Ace last-seen suppression. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FRobotPerceptionReview::Run));}
#endif
