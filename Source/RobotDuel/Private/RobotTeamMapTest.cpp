// Native coverage of menu selection, rule-set switching and six-hull spawns.
#include "RobotDuelGameMode.h"
#include "RobotDuelHUD.h"
#include "RobotPawn.h"
#include "RobotAIController.h"
#include "RobotArena.h"
#include "RobotCombat.h"
#include "RobotWar.h"
#include "RobotWarAI.h"
#include "RobotModules.h"
#include "RobotVillageScenery.h"
#include "RobotFx.h"
#include "ProceduralMeshComponent.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "RobotProjectile.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FTeamMapCheck
	{
		TWeakObjectPtr<UWorld> World;FTimerHandle Timer;int32 Map=0,Phase=0,Passed=0,Failed=0;float Ready=0;
		bool bCapture=false,bQuit=false,bCards=false,bLive=false,bDamage=false;FString Directory;
		double PreviewStart=0.;
		bool FarmSeen[6]={},ShopSeen[6]={};
		float LiveStart=0.f;
		void Check(bool Good,const FString& Label){Good?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("TEAM_MAP_TEST %s map=%d: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Map,*Label);}
		void VillageChecks(ARobotDuelGameMode* G)
		{
			auto* Scenery=ARobotVillageScenery::Get();Check(Scenery && FRobotGround::HasTerrain(),TEXT("Village creates the transferred terrain and living scenery"));if(!Scenery)return;
			float Min=MAX_flt,Max=-MAX_flt;for(int32 X=-15000;X<=15000;X+=3000)for(int32 Y=-15000;Y<=15000;Y+=3000){const float Z=FRobotGround::Z(X,Y);Min=FMath::Min(Min,Z);Max=FMath::Max(Max,Z);}
			Check(Max-Min>100.f,TEXT("Village has real relief rather than a flat collision floor"));
			bool Feet=true;for(const ARobotPawn* R:G->Robots)if(R)Feet&=FMath::Abs(R->GetActorLocation().Z-FRobotGround::Z(R->GetActorLocation())-R->HalfHeightM*RD_M-2.f)<3.f;
			Check(Feet,TEXT("all six robot spawn heights follow the actual terrain"));
			TArray<UProceduralMeshComponent*> Meshes;Scenery->GetComponents(Meshes);int32 Ground=0,Roads=0;bool Tagged=true,RoadHit=false,TopFaces=true;
			for(auto* P:Meshes)
			{
				if(const auto* S=P->GetProcMeshSection(0))if(S->ProcIndexBuffer.Num()>=3){const FVector A=S->ProcVertexBuffer[S->ProcIndexBuffer[0]].Position,B=S->ProcVertexBuffer[S->ProcIndexBuffer[1]].Position,C=S->ProcVertexBuffer[S->ProcIndexBuffer[2]].Position;TopFaces&=FVector::CrossProduct(B-A,C-A).Z<0.f;}
				if(P->ComponentHasTag(TEXT("Ground"))){++Ground;Tagged&=P->ComponentHasTag(TEXT("ImpactSoil"));}
				if(!P->ComponentHasTag(TEXT("ImpactAsphalt")))continue;++Roads;
				const auto* Section=P->GetProcMeshSection(0);if(!Section || RoadHit)continue;
				for(int32 I=2;I<Section->ProcVertexBuffer.Num() && !RoadHit;I+=FMath::Max(5,Section->ProcVertexBuffer.Num()/16))
				{
					const FVector At=P->GetComponentTransform().TransformPosition(Section->ProcVertexBuffer[I].Position);FHitResult Hit;FCollisionQueryParams Q(SCENE_QUERY_STAT(VillageRoadReview),true);
					RoadHit=World->LineTraceSingleByChannel(Hit,At+FVector(0,0,500),At-FVector(0,0,500),ECC_Visibility,Q) && Hit.GetComponent()==P && FRobotFx::SurfaceAt(Hit)==ERobotImpactSurface::Asphalt;
				}
			}
			Check(Ground>0 && Tagged,TEXT("sloped terrain contacts retain the soil impact material"));
			Check(TopFaces,TEXT("terrain, road and pond triangles face the camera from above"));
			Check(Roads>0 && RoadHit,TEXT("native shots hit the visible asphalt road and recognize its material"));
			TArray<UInstancedStaticMeshComponent*> Instances;Scenery->GetComponents(Instances);bool Wood=false;for(auto* I:Instances)Wood|=I->GetCollisionEnabled()!=ECollisionEnabled::NoCollision && I->ComponentHasTag(TEXT("ImpactWood"));
			Check(Wood,TEXT("collidable Village tree trunks create wood impacts"));
		}
		void EconomyChecks(ARobotDuelGameMode* G)
		{
			auto* W=G->War.Get();if(!W)return;auto* C=URobotCombatSubsystem::Get(World.Get());auto* PC=World->GetFirstPlayerController();
			W->T=1.f;W->bHasSquad[0]=W->bHasSquad[1]=false;
			bool Farm=true,Shop=true,Purchases=true,Separate=true;
			for(int32 I=1;I<6;++I)
			{
				auto* R=G->Robots[I].Get();auto* AI=Cast<ARobotWarAI>(R->GetController());auto& P=W->Economy(I);
				P.Credits=0.f;P.ShopCd=0.f;P.bPlanMade=true;P.Plan={FWarItem::Gun(TEXT("armR"),TEXT("mg"))};
				if(!AI){Farm=Shop=Purchases=false;continue;}
				AI->Tick(.6f);
				const FWarZone* Z=AI->Goal.IsSet()?W->ZoneAt(FVector(AI->Goal.GetValue(),0.f)):nullptr;
				Farm&=AI->Mode==EWarAIMode::Farm && Z && Z->Rate>URobotDuelDataSubsystem::D(World.Get()).War.BaseRate;
				P.Credits=5000.f;AI->Tick(.6f);float Sd=0.f;const FVector2D Dest=W->NearestShop(R,Sd);
				Shop&=AI->Mode==EWarAIMode::Shop && AI->Goal.IsSet() && FVector2D::Distance(AI->Goal.GetValue(),Dest)<1.f;
				R->Place(Dest,R->HullYaw);R->bSafe=true;
				float Before[6];for(int32 J=0;J<6;++J)Before[J]=W->Economy(J).Credits;
				AI->Tick(.6f);auto* New=G->Robots[I].Get();New->SetActorTickEnabled(false);
				Purchases&=New!=R && New->bSafe && New->Loadout.Weapons.FindRef(TEXT("armR"))==TEXT("mg") && P.Credits<Before[I] && AI->GetPawn()==New;
				for(int32 J=0;J<6;++J)if(I!=J)Separate&=FMath::IsNearlyEqual(W->Economy(J).Credits,Before[J]);
			}
			Check(Farm,TEXT("all five economic AI choose earning zones when poor and unthreatened"));
			Check(Shop,TEXT("all five AI choose the nearest shop when their next purchase is affordable"));
			Check(Purchases && Separate,TEXT("all five AI buy real mounted weapons using only their own balances"));
			bool Notices=true;for(int32 I=1;I<6;++I){const auto& N=W->Economy(I).Purchases;Notices&=N.Num()>0 && N.Last().Text.Contains(TEXT("Bought")) && N.Last().Opacity(N.Last().AtReal+2.)==1.f && FMath::IsNearlyEqual(N.Last().Opacity(N.Last().AtReal+5.5),.5f) && N.Last().Opacity(N.Last().AtReal+7.)==0.f;}
			Check(Notices,TEXT("real AI purchases create per-robot receipts with a four-second hold and three-second fade"));
			// Different positions produce different income; no bank account aliases another robot.
			for(int32 I=0;I<6;++I)
			{
				auto* R=G->Robots[I].Get();R->Place(I==1?W->Shops[0]:I==2?FVector2D(100.f,100.f):W->Bases[R->Team],R->HullYaw);
				W->Economy(I).LastDmg=R->Tally.Dmg;W->Economy(I).LastDrones=R->Tally.Drones;
			}
			float Credits[6];for(int32 I=0;I<6;++I)Credits[I]=W->Economy(I).Credits;W->Tick(1.f);
			bool Income=true;for(int32 I=0;I<6;++I)Income&=FMath::IsNearlyEqual(W->Economy(I).Credits-Credits[I],W->RateOf(G->Robots[I]),.01f);
			Check(Income && W->Economy(1).Rate==0.f && W->Economy(2).Rate>W->Economy(0).Rate,TEXT("six independent wallets receive local income; shop occupants earn zero"));
			auto* Protected=G->Robots[1].Get();const float Hp=Protected->Torso().Hp;C->ApplyPartDamage(Protected,TEXT("torso"),20.f,G->Robots[0]);
			Check(Protected->bSafe && Protected->Torso().Hp==Hp,TEXT("shop protection applies to economic robots"));
			auto* Wing=G->Robots[3].Get();auto* Pilot=Wing->GetController();const FString Gun=Wing->Loadout.Weapons.FindRef(TEXT("armR"));
			const float LeaderMoney=W->Economy(0).Credits,KillerMoney=W->Economy(2).Credits;
			FArmorResult Result;const FVector Hit=Wing->TorsoPos();C->DamagePart(Wing,TEXT("torso"),Wing->Torso().MaxHp*100.f,100000.f,-1.f,G->Robots[2],&Hit,false,Result);
			Check(Wing->IsOut() && W->Sides[0].Kills==1 && W->Economy(3).RespawnAt>W->T && G->State==ERobotMatchState::Fight,TEXT("wingman death scores a team kill and schedules its own respawn"));
			Check(W->Economy(2).Credits>KillerMoney && W->Economy(0).Credits==LeaderMoney,TEXT("kill bounty goes to the actual killer's wallet, not its commander"));
			const float Retained=W->Economy(3).Credits;W->T=W->Economy(3).RespawnAt+.01f;W->Tick(.01f);
			auto* Back=G->Robots[3].Get();Back->SetActorTickEnabled(false);
			Check(Back!=Wing && !Back->IsOut() && Back->GetController()==Pilot && Back->Loadout.Weapons.FindRef(TEXT("armR"))==Gun && W->Economy(3).Credits>=Retained && W->Mercs.Num()==4 && G->Robots.Num()==6,TEXT("wingman respawns with its purchased loadout, wallet and AI without adding a fourth team member"));
			Check(!W->MercQuote(0,0).bOk,TEXT("fixed teams cannot hire a fourth robot while one is respawning"));
			const float SpawnTime=W->T,CoreBefore=Back->Torso().Hp,PilotBefore=Back->PilotHp;
			C->ApplyPartDamage(Back,TEXT("torso"),100000.f,G->Robots[0]);C->HurtPilot(Back,100000.f,G->Robots[0]);
			Check(Back->Torso().Hp==CoreBefore && Back->PilotHp==PilotBefore && W->SpawnDamageTaken(Back)==0.f,TEXT("fresh respawn survives an immediate lethal body/pilot volley during its one-second grace"));
			auto* Shield=URobotModuleComponent::Of(Back);FFittedModule ShieldMod;ShieldMod.Id=TEXT("shield");ShieldMod.S.Hp=300.f;Shield->AddModule(ShieldMod);
			const float GraceShield=Shield->ShieldHp;const float GracePass=Shield->ShieldHit(G->Robots[0],TEXT("bullet"),Back->TorsoPos(),100.f);
			Check(GracePass==0.f && Shield->ShieldHp==GraceShield,TEXT("one-second grace also prevents shield energy loss"));
			W->T=SpawnTime+1.01f;const float BeforeResist=Back->Torso().Hp;C->ApplyPartDamage(Back,TEXT("torso"),100.f,G->Robots[0]);
			Check(FMath::IsNearlyEqual(BeforeResist-Back->Torso().Hp,80.f,.01f) && FMath::IsNearlyEqual(ARobotWar::SpawnWeaponMultiplier(Back),1.2f),TEXT("after grace, spawn boost gives exactly 20% incoming resistance and 20% outgoing weapon damage"));
			const auto& ShieldRules=C->Data().Rules.Shield;const float Drain=FMath::Max(.001f,ShieldRules.Drain.FindRef(TEXT("bullet"))),PassShare=ShieldRules.Pass.FindRef(TEXT("bullet"));
			Shield->ShieldHp=Shield->ShieldMax;const float ShieldBefore=Shield->ShieldHp;Shield->ShieldHit(G->Robots[0],TEXT("bullet"),Back->TorsoPos(),10.f);
			Check(FMath::IsNearlyEqual(ShieldBefore-Shield->ShieldHp,8.f*(1.f-PassShare)*Drain,.01f),TEXT("spawn resistance reduces shield drain by exactly 20 percent"));
			Shield->ShieldHp=1.f;const float Overflow=Shield->ShieldHit(G->Robots[0],TEXT("bullet"),Back->TorsoPos(),100.f);
			Back->Part(TEXT("torso"))->Hp=Back->Torso().MaxHp;const float OverflowBefore=Back->Torso().Hp;C->ApplyPartDamage(Back,TEXT("torso"),Overflow,G->Robots[0]);
			Check(FMath::IsNearlyEqual(OverflowBefore-Back->Torso().Hp,80.f-1.f/Drain,.01f),TEXT("a collapsed shield's overflow receives spawn resistance once, not twice"));
			Back->Part(TEXT("torso"))->Hp=Back->Torso().MaxHp;
			FArmorResult GuardResult;const float BeforeNested=Back->Torso().Hp;C->DamagePart(Back,TEXT("torso"),20.f,100000.f,-1.f,G->Robots[0],nullptr,false,GuardResult);
			Check(FMath::IsNearlyEqual(BeforeNested-Back->Torso().Hp,GuardResult.Dmg,.01f),TEXT("nested armor/body calls do not apply spawn resistance twice"));
			const float Until=W->Economy(3).SpawnBoostUntil;W->SwapRobot(3,false);Back=G->Robots[3];Back->SetActorTickEnabled(false);
			Check(W->Economy(3).SpawnBoostUntil==Until,TEXT("refitting preserves the existing spawn deadline without refreshing it"));
			// Isolate the expiry check from random low-Core critical secondary damage.
			Back->Part(TEXT("torso"))->Hp=Back->Torso().MaxHp;Back->bSafe=false;
			W->T=SpawnTime+5.01f;const float ExpiredHp=Back->Torso().Hp;C->ApplyPartDamage(Back,TEXT("torso"),10.f,G->Robots[0]);
			Check(FMath::IsNearlyEqual(ExpiredHp-Back->Torso().Hp,10.f,.01f) && ARobotWar::SpawnWeaponMultiplier(Back)==1.f && W->SpawnProtectionRemaining(Back)==0.f,TEXT("both bonuses expire after five simulation seconds"));
			// A team win must work with other enemies still alive (not Arena's elimination guard).
			W->Sides[0].Kills=W->KillTarget()-1;auto* Last=G->Robots[5].Get();Last->bSafe=false;
			const FVector LastHit=Last->TorsoPos();C->DamagePart(Last,TEXT("torso"),Last->Torso().MaxHp*100.f,100000.f,-1.f,G->Robots[0],&LastHit,false,Result);
			Check(G->State==ERobotMatchState::Over && G->WinningTeam==0 && !C->bFighting && G->AliveOnTeam(1)>0,TEXT("reaching the team kill target ends War even while enemies remain alive"));
			Check(PC->GetPawn()==G->Robots[0],TEXT("AI shopping and respawning never transfer human possession"));
		}
		void CardPreview(ARobotDuelGameMode* G)
		{
			const double Now=World->GetRealTimeSeconds();auto* PC=World->GetFirstPlayerController();
			if(Phase==0)
			{
				G->EnterMenu();G->SetMode(ERobotMatchMode::Team3v3);G->SetMapChoice(3);
				FRobotLoadout Lo;Lo.Chassis=TEXT("brawler");Lo.Legs=TEXT("walker");Lo.Reactor=TEXT("standard");Lo.Armor=TEXT("light");
				G->bUseCustomLoadouts=true;G->PlayerLoadout=G->EnemyLoadout=Lo;G->StartMatch();G->Countdown=0.f;G->Tick(.016f);
				auto* W=G->War.Get();W->SetActorTickEnabled(false);W->T=10.f;G->MatchTime=12.f;
				for(int32 I=2;I<=4;I+=2)
				{
					W->Economy(I).Credits=4000.f;
					Check(W->Buy(I,FWarItem::Gun(TEXT("armR"),I==2?TEXT("autocannon"):TEXT("laser"))).bOk,TEXT("preview buys an actual weapon"));
					Check(W->Buy(I,FWarItem::Mod(I==2?TEXT("coolant"):TEXT("apRounds"))).bOk,TEXT("preview buys an actual module"));
					if(I==2)Check(W->Buy(I,FWarItem::MkUp(TEXT("coolant"))).bOk,TEXT("preview buys a real MK2 upgrade"));
					G->Robots[I]->Place(FVector2D(-2100.f+(I-2)*400.f,-400.f),0.f);
				}
				for(ARobotPawn* R:G->Robots){R->SetActorTickEnabled(false);R->Input=FRobotInput();if(auto* Ctl=R->GetController())Ctl->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R))M->SetComponentTickEnabled(false);}
				G->SetActorTickEnabled(false);G->Robots[0]->Place(FVector2D(-2100.f,400.f),0.f);
				G->SetWatchCam(ERobotWatchCam::Free);auto* Cam=G->FreeInspectionCamera();const FVector Eye(-700,1800,1000),Target(-2700,-1600,320);
				Cam->SetActorLocationAndRotation(Eye,(Target-Eye).Rotation());Cam->GetCameraComponent()->SetFieldOfView(70.f);PC->SetViewTarget(Cam);
				PreviewStart=Now;Phase=100;return;
			}
			if(Phase==100)
			{
				if(Now-PreviewStart<6.)return;
				for(int32 I=0;I<6;++I)for(auto& N:G->War->Economy(I).Purchases)N.AtReal=Now;
				PreviewStart=Now;Phase=1;return;
			}
			const double Age=Now-PreviewStart;
			if((Phase==1 && Age>=2.) || (Phase==2 && Age>=5.5) || (Phase==3 && Age>=7.5))
			{
				if(Phase==1 && bDamage)
				{
					auto* C=URobotCombatSubsystem::Get(World.Get());const float LightHp=G->Robots[0]->Part(TEXT("armL"))->Hp,HeavyHp=G->Robots[0]->Part(TEXT("armR"))->Hp;
					C->ApplyPartDamage(G->Robots[0],TEXT("armL"),10.f,G->Robots[1]);C->ApplyPartDamage(G->Robots[0],TEXT("armR"),70.f,G->Robots[1]);
					C->ApplyPartDamage(G->Robots[2],TEXT("torso"),90.f,G->Robots[1]);C->ApplyPartDamage(G->Robots[4],TEXT("legL"),40.f,G->Robots[1]);
					Check(FMath::IsNearlyEqual(LightHp-G->Robots[0]->Part(TEXT("armL"))->Hp,10.f) && FMath::IsNearlyEqual(HeavyHp-G->Robots[0]->Part(TEXT("armR"))->Hp,70.f),TEXT("damage preview applies real light/heavy hits to separate body parts"));
				}
				FScreenshotRequest::RequestScreenshot(Directory/FString::Printf(TEXT("teammates-%s.png"),Phase==1?TEXT("purchase"):Phase==2?TEXT("fading"):TEXT("settled")),true,false);
				UE_LOG(LogTemp,Display,TEXT("TEAM_CARDS_CAPTURE phase=%d age=%.2f"),Phase,Age);++Phase;return;
			}
			if(Phase==4 && Age>=8.)
			{
				World->GetTimerManager().ClearTimer(Timer);UE_LOG(LogTemp,Display,TEXT("TEAM_CARDS_COMPLETE passed=%d failed=%d"),Passed,Failed);
				if(bQuit)FPlatformMisc::RequestExit(false);
			}
		}
		void LiveEconomy(ARobotDuelGameMode* G)
		{
			if(Phase==0){G->EnterMenu();G->SetMode(ERobotMatchMode::Team3v3);G->SetMapChoice(Map?Map:3);Map=G->MapChoice();G->WarRounds=20;G->BattleRule=ERobotBattleRule::Elimination;G->StartMatch();G->Countdown=0.f;G->Tick(.016f);LiveStart=World->GetTimeSeconds();Phase=1;return;}
			auto* W=G->War.Get();if(!W)return;int32 Farming=0,Shopping=0,Bought=0,Shots=0;
			for(int32 I=1;I<6;++I)if(auto* R=G->Robots[I].Get())
			{
				bool PaidPurchase=false;for(const auto& N:W->Economy(I).Purchases)PaidPurchase|=N.Text.StartsWith(TEXT("Bought:")) || N.Text.StartsWith(TEXT("Upgrade:")) || N.Text==TEXT("Full repair");
				FarmSeen[I]|=W->Economy(I).Rate>URobotDuelDataSubsystem::D(World.Get()).War.BaseRate;
				ShopSeen[I]|=R->bSafe || PaidPurchase; // a purchase can replace the pawn in the very frame it enters the dome
				Farming+=FarmSeen[I];Shopping+=ShopSeen[I];Bought+=PaidPurchase;Shots+=R->Tally.Shots;
			}
			if(World->GetTimeSeconds()-LiveStart<180.f && G->State!=ERobotMatchState::Over)return;
			Check(Farming>=4,TEXT("at least four AI physically reached higher-income zones during an unmodified live match"));
			Check(Shopping>=3 && Bought>=3,TEXT("at least three AI reached shop domes and purchased upgrades during live play"));
			Check(Shots>=10 && G->Robots.Num()==6,TEXT("economic AI continue real combat while maintaining six participants"));
			UE_LOG(LogTemp,Display,TEXT("TEAM_ECONOMY_LIVE map=%d farmed=%d shopped=%d bought=%d shots=%d elapsed=%.1f"),Map,Farming,Shopping,Bought,Shots,World->GetTimeSeconds()-LiveStart);
			for(int32 I=0;I<6;++I)
			{
				auto* AI=Cast<ARobotWarAI>(G->Robots[I]->GetController());int32 Cost=0;const auto* Next=W->NextBuy(I,&Cost);
				UE_LOG(LogTemp,Display,TEXT("TEAM_ECONOMY_ROBOT idx=%d credits=%.0f earned=%.0f purchases=%d mode=%d next=%s cost=%d location=%s"),I,W->Economy(I).Credits,W->Economy(I).Earned,W->Economy(I).Purchases.Num(),AI?int32(AI->Mode):-1,Next?*W->ItemName(*Next,I):TEXT("none"),Cost,*G->Robots[I]->GetActorLocation().ToString());
				float ShopDistance=0.f;W->NearestShop(G->Robots[I],ShopDistance);UE_LOG(LogTemp,Display,TEXT("TEAM_ECONOMY_TRAVEL idx=%d health=%.2f immobile=%d shop=%.1fm velocity=%.1f"),I,G->Robots[I]->Health01(),G->Robots[I]->IsImmobile(),ShopDistance,G->Robots[I]->Vel.Size2D());
				for(const auto& N:W->Economy(I).Purchases)UE_LOG(LogTemp,Display,TEXT("TEAM_ECONOMY_RECEIPT idx=%d %s"),I,*N.Text);
			}
			World->GetTimerManager().ClearTimer(Timer);UE_LOG(LogTemp,Display,TEXT("TEAM_ECONOMY_LIVE_COMPLETE passed=%d failed=%d"),Passed,Failed);
			if(bQuit)FPlatformMisc::RequestExit(false);
		}
		void Step()
		{
			if(!World.IsValid() || World->GetTimeSeconds()<Ready)return;auto* G=World->GetAuthGameMode<ARobotDuelGameMode>();auto* PC=World->GetFirstPlayerController();if(!G || !PC)return;
			if(bCards){CardPreview(G);return;}
			if(bLive){LiveEconomy(G);return;}
			const float Now=World->GetTimeSeconds();
			if(Phase==0)
			{
				G->EnterMenu();G->SetMode(ERobotMatchMode::Team3v3);G->SetMapChoice(Map);
				Check(G->MapChoice()==Map && G->IsTeamBattle(),TEXT("map selection is accepted in 3v3"));
				G->MenuStep(ERobotMenuRow::Map,1);Check(G->MapChoice()==(Map+1)%G->MapChoices,TEXT("keyboard map stepping works"));G->SetMapChoice(Map);
				Phase=1;Ready=Now+.3f;return;
			}
			if(Phase==1)
			{
				if(bCapture)
				{
					int32 Width=0,Height=0;PC->GetViewportSize(Width,Height);TSet<int32> Cards;
					if(auto* H=Cast<ARobotDuelHUD>(PC->GetHUD()))for(int32 Y=6;Y<Height;Y+=12)for(int32 X=6;X<Width;X+=12)if(const auto* B=H->ButtonAt(FVector2D(X,Y)))if(B->Action==TEXT("map") && B->bEnabled)Cards.Add(B->Arg);
					Check(Cards.Num()==4,TEXT("all four rendered map cards have enabled mouse hit targets"));
					FScreenshotRequest::RequestScreenshot(Directory/FString::Printf(TEXT("map-%d-menu.png"),Map),true,false);
				}
				Phase=2;Ready=Now+.15f;return;
			}
			if(Phase==2)
			{
				G->StartMatch();auto* Arena=ARobotArena::Find(World.Get());int32 AI=0;for(ARobotPawn* R:G->Robots)if(R && Cast<ARobotAIController>(R->GetController()))++AI;
				Check(G->MapChoice()==Map && G->IsTeamBattle(),TEXT("starting the match preserves selected map and mode"));
				Check(G->Robots.Num()==6 && G->AliveOnTeam(0)==3 && G->AliveOnTeam(1)==3 && AI==5 && PC->GetPawn()==G->Robots[0],TEXT("one human and five AI spawn as two teams of three"));
				Check(Map>0 ? (G->War && Arena && Arena->bWarMap && !Arena->Shops.IsEmpty()) : (!G->War && Arena && !Arena->bWarMap && Arena->Shops.IsEmpty()),TEXT("large maps use economic War rules; Arena uses elimination"));
				bool Clear=true,Separated=true,Inside=true;
				for(int32 I=0;I<G->Robots.Num();++I)if(auto* R=G->Robots[I].Get())
				{
					FCollisionQueryParams Q(SCENE_QUERY_STAT(TeamMapSpawns),false,R);const FVector Size=R->Body->GetScaledBoxExtent();
					const bool Blocked=World->OverlapBlockingTestByChannel(R->GetActorLocation(),R->GetActorQuat(),ECC_Pawn,FCollisionShape::MakeBox(Size-FVector(1.f)),Q);
					if(Blocked)UE_LOG(LogTemp,Warning,TEXT("TEAM_MAP_TEST blocked spawn map=%d robot=%s position=%s"),Map,*R->RobotName,*R->GetActorLocation().ToString());Clear&=!Blocked;
					if(Blocked){TArray<FOverlapResult> Overlaps;World->OverlapMultiByChannel(Overlaps,R->GetActorLocation(),R->GetActorQuat(),ECC_Pawn,FCollisionShape::MakeBox(Size-FVector(1.f)),Q);for(const auto& O:Overlaps)if(O.bBlockingHit)UE_LOG(LogTemp,Warning,TEXT("TEAM_MAP_TEST spawn obstruction %s/%s"),*GetNameSafe(O.GetActor()),*GetNameSafe(O.GetComponent()));}
					Inside&=Arena && R->GetActorLocation().Size2D()+FMath::Max(Size.X,Size.Y)<Arena->RadiusCm;
					for(int32 J=I+1;J<G->Robots.Num();++J)Separated&=FVector::Dist2D(R->GetActorLocation(),G->Robots[J]->GetActorLocation())>700.f;
				}
				Check(Clear && Separated && Inside,TEXT("all six hulls are separated, inside the boundary and clear of physical cover"));
				if(Map==3)VillageChecks(G);
				Check(G->Robots[0]->Weapons.Num()>0 && (Map>0?!G->Perk.bOpen:G->Perk.bOpen),TEXT("large maps start with economy frames and timed perks; Arena keeps battle-start perks"));
				G->FinishPerks();G->Countdown=0.f;G->Tick(.016f);Check(G->State==ERobotMatchState::Fight && URobotCombatSubsystem::Get(World.Get())->bFighting,TEXT("normal countdown starts the selected map fight"));
				for(ARobotPawn* R:G->Robots){R->SetActorTickEnabled(false);if(auto* C=R->GetController())C->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R))M->SetComponentTickEnabled(false);}
				if(G->War)G->War->SetActorTickEnabled(false);
				if(bCapture)FScreenshotRequest::RequestScreenshot(Directory/FString::Printf(TEXT("map-%d-lineup.png"),Map),true,false);
				Phase=3;Ready=Now+.15f;return;
			}
			if(bCapture)
			{
				TArray<UInstancedStaticMeshComponent*> Rings;int32 Visible=0;if(auto* H=Cast<ARobotDuelHUD>(PC->GetHUD())){H->GetComponents(Rings);for(auto* Ring:Rings)if(Ring->ComponentHasTag(TEXT("RobotGroundMarker")) && Ring->IsVisible() && Ring->GetInstanceCount()>0 && Ring->IsRegistered())++Visible;Check(!H->IsHidden() && Visible>=G->Robots.Num()*3,TEXT("team, health track and health fill meshes have a visible owner and registered world instances"));}
			}
			if(Map>0)EconomyChecks(G);
			if(++Map<4){Phase=0;Ready=Now+.1f;return;}
			G->EnterMenu();G->SetMode(ERobotMatchMode::VsAI);G->StartMatch();
			Check(G->MapChoice()==3 && G->War && ARobotArena::Find(World.Get())->bWarMap,TEXT("switching to 1v1 on the same large map restores Salvage War rules"));
			// Hired robots in the original War mode use the same individual economy.
			G->War->Sides[0].Kills=1;G->War->Sides[0].Credits=10000.f;const auto Hired=G->War->Hire(0,0);
			auto* Recruit=G->Robots.IsValidIndex(2)?G->Robots[2].Get():nullptr;
			Check(Hired.bOk && Recruit && G->War->EconomyIndex(Recruit)==2 && Cast<ARobotWarAI>(Recruit->GetController()) && !Cast<ARobotWarAI>(Recruit->GetController())->bMerc && G->War->Economy(2).Credits==URobotDuelDataSubsystem::D(World.Get()).War.StartCredits,TEXT("hired robots in other War modes also own a separate wallet and economic AI"));
			G->EnterMenu();G->SetMode(ERobotMatchMode::Team3v3);G->StartMatch();
			Check(G->MapChoice()==3 && G->War && G->Robots.Num()==6 && ARobotArena::Find(World.Get())->bWarMap,TEXT("switching back to 3v3 preserves Village economy and creates six participants"));
			G->EnterMenu();World->GetTimerManager().ClearTimer(Timer);UE_LOG(LogTemp,Display,TEXT("TEAM_MAP_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);
			if(bQuit){FTimerHandle Exit;World->GetTimerManager().SetTimer(Exit,[]{FPlatformMisc::RequestExit(false);},.3f,false);}
		}
	};
	TSharedPtr<FTeamMapCheck> ActiveTeamMaps;
	void RunTeamMaps(const TArray<FString>& Args,UWorld* W)
	{
		if(!W)return;auto T=MakeShared<FTeamMapCheck>();T->World=W;T->bCapture=Args.Contains(TEXT("capture"));T->bQuit=Args.Contains(TEXT("quit"));T->bDamage=Args.Contains(TEXT("damage"));T->bCards=Args.Contains(TEXT("cards")) || T->bDamage;T->bLive=Args.Contains(TEXT("live"));T->Map=Args.Contains(TEXT("city"))?2:Args.Contains(TEXT("yard"))?1:0;T->Ready=W->GetTimeSeconds()+.3f;T->Directory=FPaths::ProjectSavedDir()/(T->bCards?(T->bDamage?TEXT("TeamBattle/damage-feedback"):TEXT("TeamBattle/cards")):TEXT("TeamBattle/maps"));IFileManager::Get().MakeDirectory(*T->Directory,true);ActiveTeamMaps=T;W->GetTimerManager().SetTimer(T->Timer,[T]{T->Step();},.05f,true);
	}
	FAutoConsoleCommandWithWorldAndArgs TeamMaps(TEXT("rd.TeamMapTest"),TEXT("Checks all 3v3 map choices, rendered map hit targets and physical spawns. [capture] [quit]."),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunTeamMaps));
}
#endif
