#include "RobotMenuSession.h"
#include "RobotDuelGameMode.h"
#include "RobotDuelHUD.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
namespace {
struct FSession {
 TWeakObjectPtr<ARobotDuelGameMode> Owner;
 ERobotMatchMode Mode; ERobotMenuRow Focus;
 int32 A=0,B=0,ShownA=0,ShownB=0,Page=0,Tab=0,Show=0,Core=0;
 bool Large=false,City=false,Village=false,Winter=false,Desert=false,Tropical=false,Mars=false,Custom=false,Armed=false;
} Saved;
}
void RobotMenuSession::Begin(ARobotDuelGameMode* G) {
 if(Saved.Owner.Get()!=G) {
  Saved=FSession(); Saved.Owner=G; Saved.Mode=G->Mode; Saved.Focus=G->MenuFocus;
  Saved.A=G->PlayerPreset;Saved.B=G->EnemyPreset;Saved.ShownA=G->ShownA;Saved.ShownB=G->ShownB;Saved.Show=G->MenuShowTeam;
  Saved.Large=G->bLargeMap;Saved.City=G->bCityMap;Saved.Village=G->bVillageMap;Saved.Winter=G->bWinterMap;Saved.Desert=G->bDesertMap;Saved.Tropical=G->bTropicalMap;Saved.Mars=G->bMarsMap;Saved.Custom=G->bUseCustomLoadouts;
  if(auto* V=IConsoleManager::Get().FindConsoleVariable(TEXT("rd.CoreDynamicArmor")))Saved.Core=V->GetInt();
  if(auto* PC=G->GetWorld()->GetFirstPlayerController())if(auto* H=Cast<ARobotDuelHUD>(PC->GetHUD())){Saved.Page=H->MenuPage;Saved.Tab=H->MenuTab;}
 }
 Saved.Armed=false;
}
void RobotMenuSession::Arm(ARobotDuelGameMode* G){if(Saved.Owner.Get()==G)Saved.Armed=true;}
bool RobotMenuSession::Active(const ARobotDuelGameMode* G){return Saved.Owner.Get()==G && Saved.Armed;}
bool RobotMenuSession::Restore(ARobotDuelGameMode* G) {
 if(!Active(G))return false;
 G->Mode=Saved.Mode;G->MenuFocus=Saved.Focus;G->PlayerPreset=Saved.A;G->EnemyPreset=Saved.B;G->ShownA=Saved.ShownA;G->ShownB=Saved.ShownB;G->MenuShowTeam=Saved.Show;
 G->bLargeMap=Saved.Large;G->bCityMap=Saved.City;G->bVillageMap=Saved.Village;G->bWinterMap=Saved.Winter;G->bDesertMap=Saved.Desert;G->bTropicalMap=Saved.Tropical;G->bMarsMap=Saved.Mars;G->bUseCustomLoadouts=Saved.Custom;
 if(auto* V=IConsoleManager::Get().FindConsoleVariable(TEXT("rd.CoreDynamicArmor")))V->Set(Saved.Core,ECVF_SetByConsole);
 if(auto* PC=G->GetWorld()->GetFirstPlayerController())if(auto* H=Cast<ARobotDuelHUD>(PC->GetHUD())){H->MenuPage=Saved.Page;H->MenuTab=Saved.Tab;H->MenuSeenEntries=G->MenuEntries+1;}
 Saved=FSession();return true;
}
