#include "RobotMenuSession.h"
#include "RobotWeaponRange.h"
#include "RobotDuelGameMode.h"
#include "RobotDuelHUD.h"
#include "RobotDiagnostics.h"
#include "RobotOnline.h"
#include "RobotPawn.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
namespace {
struct FMenuReview : TSharedFromThis<FMenuReview> {
 TWeakObjectPtr<UWorld> World;int32 Phase=0,Pass=0,Fail=0,A=0,B=0;double At=0;float Hp=0;
 void Check(bool Ok,const TCHAR* Msg){Ok?++Pass:++Fail;FRobotDiagnostics::Event(World.Get(),Ok?TEXT("menu_flow_pass"):TEXT("menu_flow_fail"),Msg);}
 bool Step(){
  if(!World.IsValid())return false;
  auto* G=World->GetAuthGameMode<ARobotDuelGameMode>();if(!G)return false;
  auto* PC=World->GetFirstPlayerController();auto* H=PC?Cast<ARobotDuelHUD>(PC->GetHUD()):nullptr;if(!H)return true;
  auto* Core=IConsoleManager::Get().FindConsoleVariable(TEXT("rd.CoreDynamicArmor"));
  if(Phase==0){
   G->Mode=ERobotMatchMode::Team3v3Watch;G->bLargeMap=true;G->bTropicalMap=true;G->PlayerPreset=0;G->EnemyPreset=-1;G->EnterMenu();
   G->MenuShowTeam=1;H->MenuPage=3;H->MenuTab=1;A=G->ShownA;B=G->ShownB;Core->Set(0,ECVF_SetByConsole);
   auto* Lab=ARobotWeaponRange::Open(World.Get());Check(Lab && G->State==ERobotMatchState::Fight,TEXT("lab starts in native Shipping"));
   if(Lab)Lab->Destroy();G->EnterMenu();
   Check(G->Mode==ERobotMatchMode::Team3v3Watch && G->MapChoice()==6,TEXT("lab restores 3v3 spectator and Coral map"));
   Check(G->PlayerPreset==0 && G->EnemyPreset==-1 && G->ShownA==A && G->ShownB==B,TEXT("lab preserves chosen and random preview robots"));
   Check(H->MenuPage==3 && H->MenuTab==1 && H->MenuSeenEntries==G->MenuEntries && G->MenuShowTeam==1,TEXT("lab returns to original workshop page and side"));
   RobotCoreDemo::Open(World.Get(),{TEXT("gauss"),TEXT("dynamic")});
   Check(G->State==ERobotMatchState::Fight && Core->GetInt()==1 && RobotMenuSession::Active(G),TEXT("core demo starts directly without Shipping console"));
   Hp=G->Robots.Num()>1?G->Robots[1]->Torso().Hp:0;At=FPlatformTime::Seconds();Phase=1;return true;
  }
  if(Phase==1){
   const auto* R=G->Robots.Num()>1?G->Robots[1].Get():nullptr;
   if(R && R->Torso().Hp>Hp*.5f && FPlatformTime::Seconds()-At<65.)return true;
   Check(R && R->Torso().Hp<Hp,TEXT("core demo produces real native damage"));
   Check(G->State==ERobotMatchState::Fight && !G->Perk.bOpen,TEXT("training target does not produce battle rewards/results"));
   G->EnterMenu();
   Check(!RobotMenuSession::Active(G) && Core->GetInt()==0,TEXT("demo restores experimental armour setting and stops session"));
   Check(G->Mode==ERobotMatchMode::Team3v3Watch && G->MapChoice()==6 && H->MenuPage==3 && G->ShownB==B,TEXT("demo restores mode/map/workshop/random preview"));
   auto* On=URobotOnlineSubsystem::Get(World.Get());G->Mode=ERobotMatchMode::Team5v5Watch;
   if(On){const bool Set=On->Setup.bSet;On->Host(G,false);Check(G->Mode==ERobotMatchMode::Team5v5Watch && World->GetNetMode()==NM_Standalone && On->Setup.bSet==Set && On->Status.Contains(TEXT("3 vs 3")),TEXT("online 5v5 is rejected explicitly without travel or coercion"));}
   G->Mode=ERobotMatchMode::VsAI;G->bLargeMap=false;G->bTropicalMap=false;G->EnterMenu();H->MenuPage=0;
   FRobotDiagnostics::Event(World.Get(),TEXT("menu_flow_complete"),FString::Printf(TEXT("passed=%d failed=%d"),Pass,Fail));FPlatformMisc::RequestExit(false);return false;
  }return true;
 }
};
}
void RobotMenuFlowPackageReview(UWorld* W){static TWeakObjectPtr<UWorld> Started;if(!W || Started.Get()==W)return;Started=W;auto T=MakeShared<FMenuReview>();T->World=W;FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float){return T->Step();}));}
