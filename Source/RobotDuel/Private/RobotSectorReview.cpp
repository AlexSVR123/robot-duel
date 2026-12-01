#include "RobotDuelGameMode.h"
#include "RobotDuelHUD.h"
#include "RobotPlayerController.h"
#include "RobotWar.h"
#include "RobotWarAI.h"
#include "RobotPawn.h"
#include "RobotArena.h"
#include "RobotCombat.h"
#include "RobotOnline.h"
#include "RobotVillageScenery.h"
#include "Camera/CameraActor.h"
#include "Components/SceneComponent.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
	void Play(const TArray<FString>& Args,UWorld* W)
	{
		if(auto* G=W->GetAuthGameMode<ARobotDuelGameMode>())
		{
			G->EnterMenu();G->SetMapChoice(6);G->BattleRule=ERobotBattleRule::SectorControl;
			G->SetMode(Args.Contains(TEXT("watch"))?ERobotMatchMode::Team3v3Watch:ERobotMatchMode::Team3v3);
			G->StartMatch();
		}
	}
	FAutoConsoleCommandWithWorldAndArgs Launch(TEXT("rd.Sectors"),TEXT("Start Sector Control on Coral Cove. [watch]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Play));
}

#if !UE_BUILD_SHIPPING
struct FRobotSectorReview
{
	TWeakObjectPtr<UWorld> World;int32 Phase=0,Passed=0,Failed=0;double Next=0,AiDeadline=0;bool Capture=false,Quit=false,Quick=false;
	ARobotDuelGameMode* G()const{return World->GetAuthGameMode<ARobotDuelGameMode>();}
	ARobotWar* War()const{return G()->War;}
	ARobotPlayerController* PC()const{return Cast<ARobotPlayerController>(World->GetFirstPlayerController());}
	void Check(bool Ok,const TCHAR* Name){Ok?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("SECTOR_TEST %s: %s"),Ok?TEXT("PASS"):TEXT("FAIL"),Name);}
	void Shot(const TCHAR* Name){if(Capture)FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("Screenshots/Sectors")/(FString(Name)+TEXT(".png")),false,false);}
	void Freeze()
	{
		G()->MatchTime=10;
		G()->SetActorTickEnabled(false);War()->SetActorTickEnabled(false);
		for(ARobotWarAI* P:War()->Pilots)if(P)P->SetActorTickEnabled(false);
		for(ARobotPawn* R:G()->Robots)if(R)R->SetActorTickEnabled(false);
		if(auto* C=URobotCombatSubsystem::Get(World.Get()))C->bFighting=false;
	}
	void Home(){for(int32 I=0;I<G()->Robots.Num();++I)if(auto* R=G()->Robots[I].Get())R->Place(War()->Bases[R->Team]+FVector2D(0,(I/2)*400),0);}
	void On(int32 Robot,int32 Point)
	{
		const auto& Z=War()->ZoneList()[War()->PointZones[Point]];G()->Robots[Robot]->Place(ARobotArena::ToUE(Z.CX,Z.CZ)+FVector2D(0,Robot*30),0);
	}
	void ViewPoint(int32 P)
	{
		const auto& Z=War()->ZoneList()[War()->PointZones[P]];const auto XY=ARobotArena::ToUE(Z.CX,Z.CZ);
		const FVector At(XY,FRobotGround::Z(XY.X,XY.Y)+300),From=At+FVector(-2400,-2000,1400);
		G()->SetWatchCam(ERobotWatchCam::Free);auto* C=G()->FreeInspectionCamera();C->SetActorLocationAndRotation(From,(At-From).Rotation());PC()->SetViewTarget(C);
	}
	void AimChecks()
	{
		// Human fixture: intact left shoulder, damaged right shoulder, yawed hull,
		// direct energy weapons. Compare actual muzzle forward vectors with the sight.
		FActorSpawnParameters P;P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		auto* R=World->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(),FTransform::Identity,P);
		FRobotLoadout Lo;Lo.Weapons.Add(TEXT("armL"),TEXT("laser"));Lo.Weapons.Add(TEXT("armR"),TEXT("laser"));
		R->InitRobot(0,Lo,FItemStateFn(),TEXT("Servo fixture"));R->Place(FVector2D(25000,20000),.8f);R->SetActorTickEnabled(false);
		if(R->Weapons.Num()!=2){Check(false,TEXT("two direct-fire weapons available for servo fixture"));R->Destroy();return;}
		R->Input.bHasAim=true;R->HullYaw=R->TorsoYaw=.8f;
		for(float Elevation:{0.f,1500.f})
		{
			R->Parts.FindChecked(TEXT("armR")).JointAngle=FVector(7,-18,4);
			R->Input.Aim=R->TorsoPos()+FVector(FMath::Cos(.8f)*12000,FMath::Sin(.8f)*12000,Elevation);
			for(int32 I=0;I<120;++I)R->SyncVisual(1.f/60.f);
			for(const auto& Gun:R->Weapons)
			{
				const FVector Ray=(R->Input.Aim-Gun.Muzzle->GetComponentLocation()).GetSafeNormal();
				const float Dot=FVector::DotProduct(Ray,Gun.Muzzle->GetForwardVector());
				Check(Dot>.9995f,Elevation==0?TEXT("both muzzles converge at 120m despite asymmetric shoulder sag"):TEXT("both muzzles follow an elevated distant target"));
			}
		}
		R->Parts.FindChecked(TEXT("armR")).JointAngle=FVector::ZeroVector;
		for(int32 I=0;I<120;++I)R->SyncVisual(1.f/60.f);
		Check(FVector::DotProduct((R->Input.Aim-R->Weapons[1].Muzzle->GetComponentLocation()).GetSafeNormal(),R->Weapons[1].Muzzle->GetForwardVector())>.9995f,TEXT("repaired shoulder returns to normal aim without a stale offset"));
		R->Destroy();
	}
	bool Tick()
	{
		if(!World.IsValid())return false;const double Now=FPlatformTime::Seconds();if(Now<Next)return true;Next=Now+2;
		if(Phase==0)
		{
			G()->EnterMenu();G()->SetMapChoice(6);G()->SetMode(ERobotMatchMode::Team3v3);G()->BattleRule=ERobotBattleRule::SectorControl;
			Shot(TEXT("01-menu"));Phase=1;return true;
		}
		if(Phase==1)
		{
			G()->StartMatch();G()->FinishPerks();G()->Countdown=0;G()->State=ERobotMatchState::Fight;Freeze();Home();
			Check(War()->PointZones.Num()==3,TEXT("3v3 creates three objectives on the authored map"));
			Check(G()->WarTimeLimit()==720,TEXT("objective mode uses its own 12 minute time limit"));
			Check(War()->PointOwner[0]==INDEX_NONE && War()->Reserves[0]==400,TEXT("new round has neutral beacons and fresh reserves"));
			On(0,0);G()->State=ERobotMatchState::Countdown;War()->TickPoints(5);
			Check(War()->PointProg[0]==0,TEXT("countdown cannot capture a beacon"));G()->State=ERobotMatchState::Fight;
			War()->TickPoints(5);Check(FMath::IsNearlyEqual(War()->PointProg[0],-.45f,1.e-4f),TEXT("one pilot captures a neutral beacon over time"));
			ViewPoint(0);Phase=10;return true;
		}
		if(Phase==10){Shot(TEXT("02-capturing"));Phase=12;return true;}
		if(Phase==12){PC()->bInspectionControlsVisible=false;Phase=13;return true;}
		if(Phase==13){Shot(TEXT("02b-capturing-controls-hidden"));Phase=14;return true;}
		if(Phase==14){PC()->bInspectionControlsVisible=true;Phase=2;return true;}
		if(Phase==2)
		{
			On(1,0);const float Before=War()->PointProg[0];War()->TickPoints(10);
			Check(War()->PointContested(0) && War()->PointProg[0]==Before,TEXT("opposing presence freezes capture even when outnumbered"));
			Shot(TEXT("03-contested"));Phase=3;return true;
		}
		if(Phase==3)
		{
			G()->Robots[1]->bDead=true;War()->TickPoints(0);Check(!War()->PointContested(0),TEXT("dead enemies do not contest capture"));G()->Robots[1]->bDead=false;
			G()->Robots[1]->Place(War()->Bases[1],0);On(2,0);War()->TickPoints(4);
			Check(War()->PointOwner[0]==0,TEXT("allied pilots accelerate and complete capture"));
			Home();On(1,0);War()->TickPoints(6);Check(War()->PointOwner[0]==0,TEXT("enemy must neutralize an owned beacon first"));
			War()->TickPoints(6);Check(War()->PointOwner[0]==INDEX_NONE,TEXT("ownership is removed on crossing neutral"));
			War()->TickPoints(12);Check(War()->PointOwner[0]==1,TEXT("enemy completes the second capture stage"));
			Home();War()->PointOwner={0,0,INDEX_NONE};War()->PointProg={-1,-1,0};War()->TickPoints(0);
			const float Before=War()->Reserves[1];War()->Tick(10);
			Check(War()->Reserves[1]==Before-10 && War()->Reserves[0]==400,TEXT("majority drains only opposing reserves, linearly in simulation time"));
			War()->PointOwner={0,1,INDEX_NONE};const float Tie=War()->Reserves[1];War()->TickSector(10);
			Check(War()->Reserves[1]==Tie,TEXT("equal control does not drain reserves"));
			G()->WarRounds=1000;War()->Sides[1].Kills=999;War()->Down(G()->Robots[0],TEXT("fixture"));
			Check(!War()->bOver && G()->State==ERobotMatchState::Fight,TEXT("reaching the old kill target cannot end Sector Control"));
			AimChecks();
			War()->Reserves[0]=War()->Reserves[1]=400;War()->T=720;War()->TickSector(0);
			Check(War()->bSectorOvertime && !War()->bOver,TEXT("tied reserves at time limit start overtime"));
			War()->PointOwner={0,0,1};War()->TickSector(0);
			Check(War()->bOver && G()->WinningTeam==0,TEXT("securing majority resolves overtime"));
			G()->SetActorTickEnabled(true);G()->EnterMenu();G()->SetMode(ERobotMatchMode::Team5v5Watch);G()->StartMatch();G()->State=ERobotMatchState::Fight;Freeze();Home();
			Check(War()->PointZones.Num()==5,TEXT("5v5 creates five capture points"));
			War()->PointOwner={0,0,INDEX_NONE,1,1};Check(War()->DrainRate(1)==0,TEXT("two of five beacons are insufficient for majority"));
			War()->PointOwner={0,0,0,1,1};War()->PointProg={-1,-1,-1,1,1};
			Check(War()->DrainRate(1)==1,TEXT("three of five beacons drain reserves"));
			War()->Reserves[1]=.5f;War()->TickSector(1);
			Check(War()->Reserves[1]==0 && War()->bOver && G()->WinningTeam==0,TEXT("reserve exhaustion ends the match without negative values"));
			G()->SetActorTickEnabled(true);G()->EnterMenu();G()->SetMode(ERobotMatchMode::Team5v5Watch);G()->StartMatch();G()->State=ERobotMatchState::Fight;Freeze();Home();
			War()->PointOwner={0,0,INDEX_NONE,1,1};War()->PointProg={-1,-1,0,1,1};On(0,2);On(1,2);War()->TickPoints(0);ViewPoint(2);
			Phase=4;return true;
		}
		if(Phase==4){Shot(TEXT("04-five-beacons"));Phase=11;return true;}
		if(Phase==11 && !Quick)
		{
			G()->SetActorTickEnabled(true);G()->EnterMenu();G()->SetMode(ERobotMatchMode::Team3v3Watch);G()->StartMatch();G()->Countdown=0;G()->Tick(.016f);
			// Isolate objective navigation from a legitimate 1v1 stalemate inside
			// a contested beacon. Enemies stay at their bases for this fixture.
			for(ARobotWarAI* P:War()->Pilots)if(P && P->Team==1)P->SetActorTickEnabled(false);
			for(ARobotPawn* R:G()->Robots)if(R && R->Team==1)R->SetActorTickEnabled(false);
			Next=Now+50;AiDeadline=Now+110;Phase=5;return true;
		}
		if(Phase==5)
		{
			if(War()->PointsHeld(0)==0 && Now<AiDeadline){Next=Now+5;return true;}
			int32 Assigned=0,Moving=0;for(ARobotWarAI* P:War()->Pilots)if(P && P->Team==0 && P->ObjectiveDestination().IsSet())++Assigned;
			for(ARobotPawn* R:G()->Robots)if(R && R->Team==0 && FVector2D::Distance(FVector2D(R->GetActorLocation()),War()->Bases[0])>500)++Moving;
			Check(Assigned>=2 && Moving>=2,TEXT("live allied objective AI assigns destinations and leaves spawn"));
			UE_LOG(LogTemp,Display,TEXT("SECTOR_AI assigned=%d moving=%d blue_owned=%d red_owned=%d"),Assigned,Moving,War()->PointsHeld(0),War()->PointsHeld(1));
			Check(War()->PointsHeld(0)>0,TEXT("live AI navigates the actual terrain and captures an uncontested beacon"));
			Shot(TEXT("05-live-ai"));Phase=6;return true;
		}
		UE_LOG(LogTemp,Display,TEXT("SECTOR_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);
		if(Quit)FPlatformMisc::RequestExit(false);return false;
	}
};
namespace
{
	void Run(const TArray<FString>& Args,UWorld* W)
	{
		auto T=MakeShared<FRobotSectorReview>();T->World=W;T->Capture=Args.Contains(TEXT("capture"));T->Quit=Args.Contains(TEXT("quit"));T->Quick=Args.Contains(TEXT("quick"));T->Next=FPlatformTime::Seconds()+1;
		IFileManager::Get().MakeDirectory(*(FPaths::ProjectSavedDir()/TEXT("Screenshots/Sectors")),true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float){return T->Tick();}));
	}
	FAutoConsoleCommandWithWorldAndArgs Review(TEXT("rd.SectorReview"),TEXT("Sector capture, contest, victory and human arm servo integration checks. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
