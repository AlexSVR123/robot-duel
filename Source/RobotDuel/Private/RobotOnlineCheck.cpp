// Two real processes: rd.OnlineCheck server / client. No mock network connection.
#include "RobotOnline.h"
#include "RobotWar.h"
#include "RobotWarAI.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "RobotAIController.h"
#include "RobotArena.h"
#include "RobotCombat.h"
#include "GameFramework/PlayerState.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"

#if !UE_BUILD_SHIPPING
namespace
{
struct FOnlineCheck : TSharedFromThis<FOnlineCheck>
{
 TWeakObjectPtr<UWorld> World;FTimerHandle Timer;
 bool Server=false,Finished=false;int32 Phase=0,Case=0,Passed=0,Failed=0,ClientCase=-1;
 double Started=0,At=0;TWeakObjectPtr<ARobotPawn> Before;
 float Money=0,OtherMoney=0;FVector Position;bool SawDamage=false,SawOut=false,SawBuy=false;
 // rejoins (#3): case 0 reconnects into its living arena robot, case 1 while its war robot is out
 TWeakObjectPtr<APlayerController> FirstGuest;bool RejoinChecked=false,HeldRespawn=false,RejoinedAlive=false,RejoinedOut=false;double RejoinBy=0;
 void Check(bool Good,const TCHAR* Text){Good?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("ONLINE_TEST %s %s: %s"),Server?TEXT("SERVER"):TEXT("CLIENT"),Good?TEXT("PASS"):TEXT("FAIL"),Text);}
 void End()
 {
  if(World.IsValid())World->GetTimerManager().ClearTimer(Timer);
  Finished=true;
  UE_LOG(LogTemp,Display,TEXT("ONLINE_TEST_COMPLETE role=%s passed=%d failed=%d"),Server?TEXT("server"):TEXT("client"),Passed,Failed);
  FPlatformMisc::RequestExit(false);
 }
 ARobotPlayerController* Guest() const
 {for(FConstPlayerControllerIterator It=World->GetPlayerControllerIterator();It;++It)if(auto* P=Cast<ARobotPlayerController>(It->Get());P && !P->IsLocalController())return P;return nullptr;}
 void Damage(ARobotPawn* R,ARobotPawn* Source,float Fraction)
 {
  if(!R || !Source)return;
  R->bSafe=false;
  FArmorResult Result;const FVector Point=R->TorsoPos();
  URobotCombatSubsystem::Get(World.Get())->DamagePart(R,TEXT("torso"),R->Torso().MaxHp*Fraction,100000.f,-1.f,Source,&Point,false,Result);
 }
 void StepServer(double Now)
 {
  auto* G=World->GetAuthGameMode<ARobotDuelGameMode>();auto* GS=ARobotNetGameState::Get(World.Get());auto* PC=Guest();
  if(!G || !GS)return;
  if(Phase==0)
  {
   if(!PC)return;
   G->EnterMenu();G->SetMode(Case>=4?ERobotMatchMode::Team3v3:ERobotMatchMode::VsAI);G->SetMapChoice(Case%4);
   Phase=1;At=Now+1.;UE_LOG(LogTemp,Display,TEXT("ONLINE_TEST_CASE case=%d map=%d team=%d"),Case,Case%4,Case>=4);return;
  }
  if(Phase==1)
  {
   const int32 Want=Case>=4?4:1;if(!PC || GS->SlotOf(PC->PlayerState)!=Want || Now<At)return;
   GS->Slots[Want].Preset=1;
   G->StartMatch();Phase=2;return;
  }
  if(!PC)
  {
   if(Case==7 && Phase==8)
   {auto* R=G->Robots.IsValidIndex(3)?G->Robots[3].Get():nullptr;Check(R && Cast<ARobotWarAI>(R->GetController()),TEXT("disconnect hands a large-map human robot to economic AI"));End();}
   return;
  }
  auto* R=Cast<ARobotPawn>(PC->GetPawn());
  if(Phase==2)
  {
   if(auto* Host=Cast<ARobotPlayerController>(World->GetFirstPlayerController());Host && Host->NetPerk.bOpen)Host->ServerPickPerk(0);
   if(G->State!=ERobotMatchState::Fight || !R)return;
   Check(G->Robots.Num()==(Case>=4?6:2),TEXT("selected mode spawns the correct robot count"));
   Check(R->Team==1 && G->LocalRobotIndex()==0,TEXT("remote red seat and host blue seat use distinct stable indices"));
   Check(bool(G->War)==(Case%4!=0),TEXT("large maps run war rules; arena runs elimination"));
   for(ARobotPawn* Bot:G->Robots)if(Bot)
   {if(auto* AI=Cast<ARobotAIController>(Bot->GetController()))AI->SetActorTickEnabled(false);Bot->Input=FRobotInput();}
   Before=R;Position=R->GetActorLocation();FirstGuest=PC;
   if(G->War)
   {
    const int32 I=G->War->EconomyIndex(R);
    G->War->Economy(I).Pmk.Add(TEXT("arm:")+R->Loadout.Chassis,2);R=G->War->SwapRobot(I,false);Before=R;
    G->War->Economy(I).Credits=8000.f;Money=8000.f;OtherMoney=G->War->Economy(0).Credits;
    const auto Shop=G->War->Shops[0];R->Place(Shop,0.f);Phase=3;
   }
   else {Phase=5;At=Now+2.;}
   return;
  }
  if(Phase==3)
  {
   if(!R || R==Before.Get() || R->Loadout.Weapons.FindRef(TEXT("armL"))!=TEXT("mg"))return;
   const int32 I=G->War->EconomyIndex(R);
   Check(G->War->Economy(I).Credits<Money,TEXT("remote shop RPC debits its own wallet"));
   Check(G->War->Economy(0).Credits>=OtherMoney-1.f,TEXT("a teammate's purchase does not debit the host"));
   Check(R->NetSpawn.Pilot==PC->PlayerState->GetPlayerName(),TEXT("refit preserves pilot identity and possession"));
   Before=R;Phase=5;At=Now+2.;return;
  }
  if(Phase==5 && Now>=At && R)
  {
   if(!G->War)Check(FVector::Dist2D(Position,R->GetActorLocation())>60.f && R->NetMove.Ack>0,TEXT("real client inputs move the authoritative robot and receive acknowledgements"));
   if(G->War){auto& P=G->War->Economy(G->War->EconomyIndex(R));P.SpawnGraceUntil=P.SpawnBoostUntil=-1.f;}
   R->Place(ARobotArena::ToUE(20.f,10.f),0.f);Damage(R,G->Robots[0],.2f);
   Phase=6;At=Now+2.;return;
  }
  if(Phase==6 && Case==0 && !RejoinChecked)
  {
   // the client reconnects once it sees the damage (StepClient); the host hands the same living robot to the new connection
   if(RejoinBy==0)RejoinBy=Now+60.;
   if(PC==FirstGuest.Get() || !R)
   {if(Now>RejoinBy){Check(false,TEXT("a guest who rejoins mid-fight gets their living robot back"));RejoinChecked=true;}return;}
   Check(R==Before.Get() && !R->IsOut(),TEXT("a guest who rejoins mid-fight gets their living robot back"));
   Position=R->GetActorLocation();RejoinChecked=true;Phase=60;At=Now+3.;return;
  }
  if(Phase==60)
  {
   if(Now<At || !R)return;
   Check(FVector::Dist2D(Position,R->GetActorLocation())>60.f,TEXT("the rejoined guest's first inputs move that robot (the last pilot's acknowledgement does not block them)"));
   Phase=6;At=Now;return;
  }
  if(Phase==6 && Now>=At && R)
  {
   Damage(R,G->Robots[0],100.f);Check(R->IsOut(),TEXT("native damage knocks out the remote-controlled robot"));
   if(!G->War){Phase=7;At=Now+3.;}
   else {Before=R;Phase=7;At=Now+1.;}
   return;
  }
  if(Phase==7 && Case==1 && G->War && Now>=At)
  {
   // the client reconnects once it sees its knockout: the respawn waits until the new connection is in, so the guest
   // joins while the seat's robot is out and must get the robot the AI respawns (NetSeatWaitingGuests)
   ARobotWar* W=G->War.Get();const int32 I=1; // the remote red seat of a duel (checked below: EconomyIndex)
   if(!HeldRespawn){if(W->Economy(I).RespawnAt<0.f)return;W->Economy(I).RespawnAt=1e9f;HeldRespawn=true;RejoinBy=Now+60.;return;}
   if(W->Economy(I).RespawnAt>1e8f)
   {
    if(PC!=FirstGuest.Get() && !Cast<ARobotPawn>(PC->GetPawn())){W->Economy(I).RespawnAt=W->T;RejoinBy=Now+30.;}
    else if(Now>RejoinBy){Check(false,TEXT("the client rejoins while its war robot is out"));W->Economy(I).RespawnAt=W->T;RejoinBy=Now+30.;}
    return;
   }
   if(!R && Now>RejoinBy){Check(false,TEXT("a guest who rejoined while their robot was out flies its respawn"));Phase=8;At=Now;return;}
   if(R && R!=Before.Get() && !R->IsOut())Check(PC!=FirstGuest.Get(),TEXT("a guest who rejoined while their robot was out flies its respawn"));
  }
  if(Phase==7 && Now>=At)
  {
   if(G->War)
   {
    if(!R || R==Before.Get() || R->IsOut())return;
    Check(R->Loadout.Weapons.FindRef(TEXT("armL"))==TEXT("mg"),TEXT("server respawn restores that player's purchased loadout"));
    Check(G->War->EconomyIndex(R)==(Case>=4?3:1),TEXT("respawn preserves the remote player's economy slot"));
   }
   Phase=8;At=Now+2.;return;
  }
  if(Phase==8 && Case<7 && Now>=At){++Case;Phase=0;return;}
 }
 void StepClient(double Now)
 {
  auto* GS=ARobotNetGameState::Get(World.Get());auto* PC=Cast<ARobotPlayerController>(World->GetFirstPlayerController());
  if(!GS || !PC || !GS->bSceneReady || !GS->Presentation())return;
  const int32 ThisCase=(GS->bTeamMode?4:0)+GS->MapChoice;
  if(GS->MatchState==ERobotMatchState::Menu)
  {
   const int32 Want=GS->bTeamMode?4:1;
   if(GS->SlotOf(PC->PlayerState)!=Want && Now>=At){PC->ServerTakeSlot(Want);At=Now+.4;}
   return;
  }
  if(ClientCase!=ThisCase)
  {
   if(ClientCase>=0)Check(SawDamage && (ClientCase%4==0?SawOut:(SawBuy && Phase==2)),TEXT("previous map completes the entire client transaction and damage lifecycle"));
   ClientCase=ThisCase;Phase=0;Before=nullptr;SawDamage=SawOut=SawBuy=false;
   Check(World->GetAuthGameMode()==nullptr,TEXT("client presentation never becomes the authoritative game mode"));
   auto* A=ARobotArena::Find(World.Get());auto* V=GS->Presentation();
   Check(A && V->MapChoice()==GS->MapChoice && A->bWarMap==(GS->MapChoice!=0),TEXT("client reconstructs the host's selected map"));
  }
  if(PC->NetPerk.bOpen && PC->NetPerk.Picked<0)PC->ServerPickPerk(0);
  auto* R=Cast<ARobotPawn>(PC->GetPawn());
  if(R && !R->Parts.IsEmpty() && Phase==0 && !Before.IsValid())Before=R;
  if(!R || R->Parts.IsEmpty())return;
  PC->SetActorTickEnabled(false);
  auto* W=GS->Presentation()->War.Get();
  if(GS->MatchState==ERobotMatchState::Fight && !W && Phase==0)R->Input.Throttle=.7f;
  if(W && !SawBuy)
  {
   const int32 I=W->LocalEconomyIndex();
   if(I>=0 && R->bSafe && W->Economy(I).Credits>7000.f && Phase==0)
   {
    const auto Item=FWarItem::Gun(TEXT("armL"),TEXT("mg"));const auto Q=W->Quote(I,Item);
    Check(Q.bOk,TEXT("remote shop quote uses its own replicated credits and frame"));
    const auto* Arm=R->Parts.Find(TEXT("armL"));const auto& Salv=URobotDuelDataSubsystem::D(World.Get()).War.Salvage;Check(Arm && FMath::IsNearlyEqual(Arm->MaxHp,R->Stats.Hp.Arm*(1.f+Salv.PartHp*2),.2f),TEXT("structural salvage HP upgrades match the authoritative frame"));
    if(Q.bOk){W->Buy(I,Item);Phase=1;Money=W->Economy(I).Credits;}
   }
   if(Phase==1 && R!=Before.Get() && R->Loadout.Weapons.FindRef(TEXT("armL"))==TEXT("mg") && W->Economy(I).Credits<Money)
   {Check(true,TEXT("client receives the purchased weapon, new pawn and reduced wallet"));Check(W->Economy(I).Purchases.ContainsByPredicate([&](const FWarPurchaseNotice& N){return N.IconId==TEXT("mg") && N.Opacity(World->GetRealTimeSeconds())>.9f;}),TEXT("purchase receipts reach the client with a valid fading clock"));SawBuy=true;Before=R;}
  }
  if(R->Torso().Hp<R->Torso().MaxHp*.95f && !R->IsOut() && !SawDamage)
  {Check(true,TEXT("accepted damage replicates to the client's part health"));SawDamage=true;R->Input=FRobotInput();
   if(ClientCase==0 && !RejoinedAlive){RejoinedAlive=true;Rejoin(TEXT("living arena robot"));return;}}
  if(R->IsOut() && !SawOut){Check(true,TEXT("remote client sees its authoritative knockout"));SawOut=true;
   if(ClientCase==1 && !RejoinedOut){RejoinedOut=true;Rejoin(TEXT("war robot out"));return;}}
  if(SawOut && W && R!=Before.Get() && !R->IsOut())
  {
   Check(R->Loadout.Weapons.FindRef(TEXT("armL"))==TEXT("mg"),TEXT("client regains control of its refitted respawn"));
   Check(GS->Robots().Num()==(GS->bTeamMode?6:2),TEXT("old wrecks do not become extra active roster entries"));
   Check(R->NetSpawn.Pilot==PC->PlayerState->GetPlayerName() && R->RobotName==PC->PlayerState->GetPlayerName(),TEXT("client retains its own named pilot after respawning"));
   SawOut=false;Phase=2;
   if(ClientCase==7)
   {
    Check(SawBuy && SawDamage,TEXT("final large map completes purchases and damage before disconnect"));
    End();
   }
  }
 }
 void Rejoin(const TCHAR* Why)
 {
  // leave and come back on the same address (the engine's reconnect): a new connection, controller and player state
  UE_LOG(LogTemp,Display,TEXT("ONLINE_TEST CLIENT rejoining: %s"),Why);
  if(GEngine && World.IsValid())GEngine->Exec(World.Get(),TEXT("reconnect"));
 }
 void Step()
 {
  if(!World.IsValid())return;
  const double Now=World->GetRealTimeSeconds();
  if(Now-Started>300.){Check(false,TEXT("two-process checks complete within 300 seconds"));End();return;}
  if(Server)StepServer(Now);else StepClient(Now);
 }
};
TSharedPtr<FOnlineCheck> RunningOnlineCheck;
FAutoConsoleCommandWithWorldAndArgs OnlineCheckCommand(TEXT("rd.OnlineCheck"),TEXT("Development-only two-process online integration checks."),
 FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args,UWorld* W)
 {
  if(!W || Args.IsEmpty())return;
  RunningOnlineCheck=MakeShared<FOnlineCheck>();auto Test=RunningOnlineCheck;Test->World=W;Test->Server=Args[0]==TEXT("server");Test->Case=Args.IsValidIndex(1)?FMath::Clamp(FCString::Atoi(*Args[1]),0,7):0;Test->Started=W->GetRealTimeSeconds();
  UE_LOG(LogTemp,Display,TEXT("ONLINE_TEST_STARTED role=%s"),Test->Server?TEXT("server"):TEXT("client"));
  FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float)
  {
   if(!Test->Server && GEngine)for(const auto& Context:GEngine->GetWorldContexts())
    if(auto* NetWorld=Context.World();NetWorld && NetWorld->GetNetMode()==NM_Client && NetWorld->GetGameState<ARobotNetGameState>())
     if(Test->World!=NetWorld){Test->World=NetWorld;Test->Started=NetWorld->GetRealTimeSeconds();}
   Test->Step();return !Test->Finished;
  }),.1f);
 }));
}
#endif
