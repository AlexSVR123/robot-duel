// Server-authoritative large maps, per-player transactions and a read-only client HUD.
#include "RobotOnline.h"
#include "RobotDuelGameMode.h"
#include "RobotCodex.h"
#include "RobotAimZoom.h"
#include "RobotWar.h"
#include "RobotShopKeyboard.h"
#include "RobotWarAI.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotHitFeedback.h"
#include "RobotArena.h"
#include "RobotNet.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerState.h"
#include "Net/UnrealNetwork.h"
#include "Engine/World.h"

namespace
{
 // Small, bounded records. TMap is a local representation, never a reflected
 // replicated map property (the legacy Unreal net driver cannot serialize it).
 template<class V> void NetMap(FArchive& Ar,TMap<FString,V>& Values)
 {
  uint8 N=uint8(FMath::Min(Values.Num(),64));Ar<<N;
  if(Ar.IsLoading()){Values.Reset();for(uint8 I=0;I<N;++I){FString Key;V Value{};Ar<<Key;Ar<<Value;Values.Add(Key,Value);}}
  else{uint8 I=0;for(const auto& Pair:Values){if(I++>=N)break;FString Key=Pair.Key;V Value=Pair.Value;Ar<<Key;Ar<<Value;}}
 }
 void NetLoadout(FArchive& Ar,FRobotLoadout& Lo)
 {
  Ar<<Lo.Chassis;Ar<<Lo.Legs;Ar<<Lo.Reactor;Ar<<Lo.Armor;NetMap(Ar,Lo.Weapons);
  uint8 N=uint8(FMath::Min(Lo.Modules.Num(),32));Ar<<N;
  if(Ar.IsLoading())Lo.Modules.SetNum(N);
  for(uint8 I=0;I<N;++I)Ar<<Lo.Modules[I];
 }
}

bool FRobotNetEconomy::NetSerialize(FArchive& Ar,UPackageMap*,bool& bSuccess)
{
 NetLoadout(Ar,Lo);NetMap(Ar,Mk);NetMap(Ar,Salv);NetMap(Ar,Wl);NetMap(Ar,Pmk);
 Ar<<Credits;Ar<<Earned;Ar<<Rate;Ar<<RespawnAt;Ar<<BoostUntil;Ar<<GraceUntil;Ar<<Kills;Ar<<Hired;
 uint8 N=uint8(FMath::Min(Purchases.Num(),16));Ar<<N;
 if(Ar.IsLoading())Purchases.SetNum(N);
 for(uint8 I=0;I<N;++I){auto& P=Purchases[I];Ar<<P.Text;Ar<<P.IconId;Ar<<P.bModule;Ar<<P.Age;}
 bSuccess=!Ar.IsError();return true;
}

bool FRobotNetWarOffer::NetSerialize(FArchive& Ar,UPackageMap*,bool& bSuccess)
{
 Ar<<Name;Ar<<Tier;NetLoadout(Ar,Lo);Ar<<Price;bSuccess=!Ar.IsError();return true;
}

void ARobotDuelGameMode::PreInitializeComponents()
{
 // A presentation actor is never an authority: in particular, do not let
 // AGameModeBase replace the client's replicated GameState or NetworkManager.
 if(bClientPresentation){AActor::PreInitializeComponents();return;}
 Super::PreInitializeComponents();
}

ARobotDuelGameMode* ARobotDuelGameMode::View(const UObject* Context)
{
 UWorld* W=Context?Context->GetWorld():nullptr;
 if(!W)return nullptr;
 if(auto* G=W->GetAuthGameMode<ARobotDuelGameMode>())return G;
 if(auto* GS=ARobotNetGameState::Get(Context))return GS->Presentation();
 return nullptr;
}

int32 ARobotDuelGameMode::LocalRobotIndex() const
{
 APlayerController* PC=GetWorld()->GetFirstPlayerController();
 if(IsOnlineHost() || bClientPresentation)
 {
  auto* GS=ARobotNetGameState::Get(this);
  const int32 Slot=GS && PC?GS->SlotOf(PC->PlayerState):INDEX_NONE;
  return Slot<0?INDEX_NONE:GS->RobotIndexForSlot(Slot);
 }
 return IsWatchMode()?INDEX_NONE:0;
}

ARobotPawn* ARobotDuelGameMode::LocalRobot() const
{
 const int32 I=LocalRobotIndex();
 return Robots.IsValidIndex(I)?Robots[I].Get():nullptr;
}

void ARobotDuelGameMode::TickPresentation(float Dt)
{
 if(!bClientPresentation)return;
 FRobotCodex::Observe(this); // a client records its own fused guns in its own profile
 FRobotGarage::Observe(this); // and its own garage robot's record and shop steps
 if(!SpecCam)
 {
  SpecCam=GetWorld()->SpawnActor<ACameraActor>();
  FreeCam=GetWorld()->SpawnActor<ACameraActor>();
  for(ACameraActor* Camera:{SpecCam.Get(),FreeCam.Get()})if(Camera)
  {Camera->GetCameraComponent()->SetFieldOfView(62.f);Camera->GetCameraComponent()->SetConstraintAspectRatio(false);}
 }
 if(State==ERobotMatchState::Menu)MenuOrbit+=Dt*5.f;
 else if(WatchCam==ERobotWatchCam::Overview){auto* PC=Cast<ARobotPlayerController>(GetWorld()->GetFirstPlayerController());if(!PC || !FRobotAimZoom::Active(*PC))WatchYaw+=Dt*3.f;}
 UpdateSpectator(FMath::Clamp(Dt,0.f,.1f));
 ApplyViewTarget();
}

int32 ARobotWar::LocalEconomyIndex() const { return GM?GM->LocalRobotIndex():INDEX_NONE; }

void ARobotWar::InitClientView(ARobotDuelGameMode* InGM)
{
 GM=InGM;SetActorTickEnabled(false);
 const FMapDef& Map=GM->WarMapDef();
 Bases[0]=ARobotArena::ToUE(0.f,-Map.SpawnDistance);Bases[1]=ARobotArena::ToUE(0.f,Map.SpawnDistance);
 for(const FVector2D& P:Map.Shops)Shops.Add(ARobotArena::ToUE(P.X,P.Y));
}

void ARobotWar::ApplyClientState(const ARobotNetGameState* GS)
{
 if(!GS || !GM || !GM->bClientPresentation)return;
 T=GS->WarTime;bOver=GS->bWarOver;bWatch=LocalEconomyIndex()<0;
 if(GS->Control.Progress.Num()==GS->Control.Owner.Num() && GS->Control.Owner.Num()==GS->Control.Occupancy.Num())
 {
  if(SectorZones.Num()!=GS->Control.Zones.Num() || PointZones.Num()!=GS->Control.Owner.Num())
  {SectorZones=GS->Control.Zones;InitPoints();}
  PointProg=GS->Control.Progress;PointOwner=GS->Control.Owner;PointCount=GS->Control.Occupancy;
  Reserves[0]=GS->Control.Blue;Reserves[1]=GS->Control.Red;bSectorOvertime=GS->Control.bOvertime;RefreshPointVisuals(0.f);
 }
 Mercs.Reset();for(int32 I=2;I<GM->Robots.Num();++I)if(GM->Robots[I])Mercs.Add(GM->Robots[I]);
 for(int32 I=0;I<FMath::Min(6,GS->Economies.Num());++I)
 {
  auto& P=Economy(I);const auto& S=GS->Economies[I];
  P.Lo=S.Lo;P.Mk=S.Mk;P.Salv=S.Salv;P.Wl=S.Wl;P.Pmk=S.Pmk;
  P.Credits=S.Credits;P.Earned=S.Earned;P.Rate=S.Rate;P.RespawnAt=S.RespawnAt;
  P.Kills=S.Kills;P.Hired=S.Hired;P.SpawnBoostUntil=S.BoostUntil;P.SpawnGraceUntil=S.GraceUntil;
  P.Purchases.Reset();
  for(const auto& N:S.Purchases){auto& Q=P.Purchases.AddDefaulted_GetRef();Q.Text=N.Text;Q.IconId=N.IconId;Q.bModule=N.bModule;Q.AtReal=GetWorld()->GetRealTimeSeconds()-N.Age;}
 }
 Offers.Reset();
 for(const auto& S:GS->WarOffers){auto& O=Offers.AddDefaulted_GetRef();O.Name=S.Name;O.Tier=S.Tier;O.Lo=S.Lo;O.Price=S.Price;}
 // Reuse markers while positions match; only create/remove changed pickups.
 while(Loot.Num()>GS->Pickups.Num()){FreeMarker(Loot.Last().M);Loot.Pop();}
 for(int32 I=0;I<GS->Pickups.Num();++I)
 {
  const auto& S=GS->Pickups[I];
  if(!Loot.IsValidIndex(I))Loot.AddDefaulted();
  auto& Q=Loot[I];
  if(Q.M.Comps.IsEmpty() || !Q.Pos.Equals(S.Pos,1.f))
  {FreeMarker(Q.M);const bool Gun=S.Keys.Num() && S.Keys[0].StartsWith(TEXT("w:"));Q.M=MakeLootMarker(S.Pos,Gun?FLinearColor(1.f,.7f,.28f):FLinearColor(.5f,.9f,1.f),S.bField);}
  Q.Pos=S.Pos;Q.Keys=S.Keys;Q.T=S.T;Q.bField=S.bField;Q.bAlive=true;
 }
 while(Drops.Num()>GS->SupplyDrops.Num()){FreeMarker(Drops.Last().M);Drops.Pop();}
 const auto& DropDef=URobotDuelDataSubsystem::D(this).War.Drop;
 for(int32 I=0;I<GS->SupplyDrops.Num();++I)
 {
  const auto& S=GS->SupplyDrops[I];const FVector2D XY(S.Pos.X,S.Pos.Y);
  if(!Drops.IsValidIndex(I))Drops.AddDefaulted();
  auto& Q=Drops[I];
  if(Q.M.Comps.IsEmpty() || !Q.P.Equals(XY,1.f)){FreeMarker(Q.M);Q.M=MakeDropMarker(S.Pos);}
  Q.P=XY;Q.T=S.T;Q.Value=S.Value;Q.bLanded=S.bLanded;
  MoveMarker(Q.M,FVector(XY.X,XY.Y,Q.bLanded?0.f:4200.f*(1.f-FMath::Min(1.f,Q.T/FMath::Max(.1f,DropDef.Fall)))));
  if(Q.M.Comps.IsValidIndex(3) && Q.M.Comps[3].IsValid())Q.M.Comps[3]->SetVisibility(!Q.bLanded);
 }
 if(bShopOpen){auto* R=Commander(LocalEconomyIndex());if(!R || (bHangar?!(R->IsOut() || AtBase(R)):!CanUseArmory(R)))CloseShop();}
}

void ARobotWar::SetOnlinePilot(int32 Idx,APlayerController* PC,const FString& Name)
{
 auto* R=Commander(Idx);if(!R || !PC || !HasAuthority())return;
 if(auto* AI=PilotOf(R)){AI->UnPossess();Pilots.Remove(AI);AI->Destroy();}
 R->RobotName=Name;R->RefreshNetLoadout();R->SetNetPilot(Name);
 PC->Possess(R);
 const FRotator Look(-12.f,FMath::RadiansToDegrees(R->TorsoYaw),0.f);
 PC->SetControlRotation(Look);if(!PC->IsLocalController())PC->ClientSetRotation(Look,true);
}

void ARobotWar::TakeOverWithAI(ARobotPawn* R)
{
 if(!R || !HasAuthority() || PilotOf(R))return;
 const int32 I=EconomyIndex(R);
 if(I>=0)MakePilot(R,NearestHostile(R,100000.f),Economy(I).Skill,R->Team,false);
}

void ARobotPlayerController::PawnLeavingGame()
{
 if(auto* G=GetWorld()->GetAuthGameMode<ARobotDuelGameMode>();G && G->IsOnlineHost() && !GetWorld()->bIsTearingDown)
  if(auto* R=Cast<ARobotPawn>(GetPawn())){DepartingRobot=R;UnPossess();return;}
 Super::PawnLeavingGame();
}

void ARobotPlayerController::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
 Super::GetLifetimeReplicatedProps(OutLifetimeProps);
 DOREPLIFETIME_CONDITION(ARobotPlayerController,NetPerk,COND_OwnerOnly);
}

void ARobotPlayerController::ServerSpectate_Implementation()
{
 if(auto* G=GetWorld()->GetAuthGameMode<ARobotDuelGameMode>())G->NetSpectate(PlayerState);
}

void ARobotPlayerController::ServerWatchRobot_Implementation(ARobotPawn* Robot)
{
 // only where the host's effect events are centred (URobotNetSubsystem::Flush); it changes nothing in the fight
 NetWatched=IsValid(Robot) && Robot->GetWorld()==GetWorld() && !Robot->IsActorBeingDestroyed()?Robot:nullptr;
}

void ARobotDuelGameMode::NetSpectate(APlayerState* PS)
{
 if(!IsOnlineHost() || !PS || (State!=ERobotMatchState::Menu && State!=ERobotMatchState::Over))return;
 if(auto* GS=ARobotNetGameState::Get(this))
 {
  const int32 I=GS->SlotOf(PS);
  if(GS->Slots.IsValidIndex(I)){GS->Slots[I].Player=nullptr;GS->Slots[I].Name=TEXT("AI");}
 }
 PS->SetIsOnlyASpectator(true);
 if(auto* Host=GetWorld()->GetFirstPlayerController();Host && Host->PlayerState==PS)
  Mode=IsTeamBattle()?ERobotMatchMode::Team3v3Watch:ERobotMatchMode::Watch;
 if(bBalanceTeams)BalanceSeats();
}

void ARobotPlayerController::ServerShop_Implementation(uint8 Kind,const FString& Slot,const FString& Id)
{
 auto* G=GetWorld()->GetAuthGameMode<ARobotDuelGameMode>();
 auto* R=Cast<ARobotPawn>(GetPawn());ARobotWar* W=G?G->War.Get():nullptr;
 const int32 I=W?W->EconomyIndex(R):INDEX_NONE;
 if(!W || (G->State!=ERobotMatchState::Fight && !W->OpeningPurchasePhase()) || W->bOver || !W->CanUseArmory(R) || I<0 || Kind>uint8(EWarItem::Fix) || Slot.Len()>48 || Id.Len()>96)
 {ClientShopResult(false,TEXT("Purchase requires a living robot inside a shop dome."));return;}
 FWarItem Item;Item.T=EWarItem(Kind);Item.Slot=Slot;Item.Id=Id;
 const FString Name=W->ItemName(Item,I);const auto Q=W->Buy(I,Item);
 ClientShopResult(Q.bOk,Q.bOk?FString::Printf(TEXT("Bought: %s (%d credits)"),*Name,Q.Cost):Q.Why);
 if(auto* GS=ARobotNetGameState::Get(this))GS->ForceNetUpdate();
}

void ARobotPlayerController::ServerShopChecked_Implementation(uint8 Kind,const FString& Slot,const FString& Id,uint32 ExpectedLoadoutStamp,int32 ExpectedCost)
{
 auto* G=GetWorld()->GetAuthGameMode<ARobotDuelGameMode>();
 auto* R=Cast<ARobotPawn>(GetPawn());auto* W=G?G->War.Get():nullptr;
 const int32 I=W?W->EconomyIndex(R):INDEX_NONE;
 if(!W || (G->State!=ERobotMatchState::Fight && !W->OpeningPurchasePhase()) || W->bOver || !W->CanUseArmory(R)
  || I<0 || Kind>uint8(EWarItem::Fix) || Slot.Len()>48 || Id.Len()>96 || ExpectedCost<0)
 {ClientShopResult(false,TEXT("Purchase requires a living robot inside a shop dome."));return;}
 FWarItem Item;Item.T=EWarItem(Kind);Item.Slot=Slot;Item.Id=Id;
 const auto& Data=URobotDuelDataSubsystem::D(this);
 if((Item.T==EWarItem::Weapon && !Data.War.Prices.Weapons.Contains(Id))
  || ((Item.T==EWarItem::Module || Item.T==EWarItem::Mk) && !Data.War.Prices.Modules.Contains(Id)))
 {ClientShopResult(false,TEXT("Item is unavailable."));return;}
 const auto Quote=W->Quote(I,Item);
 if(FRobotShopKeyboardState::LoadoutStamp(W->Economy(I))!=ExpectedLoadoutStamp || Quote.Cost!=ExpectedCost)
 {ClientShopResult(false,TEXT("Equipment or price changed. Review the item and try again."));return;}
 if(!Quote.bOk){ClientShopResult(false,Quote.Why);return;}
 const FString Name=W->ItemName(Item,I);const auto Bought=W->Buy(I,Item);
 ClientShopResult(Bought.bOk,Bought.bOk?FString::Printf(TEXT("Bought: %s (%d credits)"),*Name,Bought.Cost):Bought.Why);
 if(auto* GS=ARobotNetGameState::Get(this))GS->ForceNetUpdate();
}

void ARobotPlayerController::ServerHire_Implementation(int32 Offer)
{
 auto* G=GetWorld()->GetAuthGameMode<ARobotDuelGameMode>();
 auto* R=Cast<ARobotPawn>(GetPawn());ARobotWar* W=G?G->War.Get():nullptr;
 if(!W || !R || G->State!=ERobotMatchState::Fight || W->HasFixedTeams() || !(R->IsOut() || W->AtBase(R)))return;
 const int32 I=W->EconomyIndex(R);if(I<0 || I>1)return;
 const auto Q=W->Hire(R->Team,Offer);ClientShopResult(Q.bOk,Q.bOk?TEXT("Robot hired"):Q.Why);
}

void ARobotPlayerController::ClientShopResult_Implementation(bool bOk,const FString& Message)
{
 if(auto* C=URobotCombatSubsystem::Get(this))C->Log(Message,bOk?FLinearColor(1.f,.88f,.54f):FLinearColor(1.f,.4f,.3f));
}

void ARobotPlayerController::OpenNetPerk(bool bWarRound,int32 Mk)
{
 NetPerk=FRobotPerkPick();
 auto* G=GetWorld()->GetAuthGameMode<ARobotDuelGameMode>();auto* R=Cast<ARobotPawn>(GetPawn());
 if(!G || !R)return;
 NetPerk.Ids=G->PerkOffer(R);if(NetPerk.Ids.IsEmpty())return;
 const auto& D=URobotDuelDataSubsystem::D(this);
 NetPerk.bOpen=true;NetPerk.bWar=bWarRound;NetPerk.Mk=Mk;
 NetPerk.Time=NetPerk.T=bWarRound?D.War.PerkTime:D.Rules.Perk.Time;
}

void ARobotPlayerController::ServerPickPerk_Implementation(int32 Choice)
{
 auto* G=GetWorld()->GetAuthGameMode<ARobotDuelGameMode>();auto* R=Cast<ARobotPawn>(GetPawn());
 if(!G || !R || !NetPerk.bOpen || NetPerk.Picked>=0 || !NetPerk.Ids.IsValidIndex(Choice))return;
 if(G->State!=ERobotMatchState::Countdown && G->State!=ERobotMatchState::Fight)return;
 NetPerk.Picked=Choice;const FString Id=NetPerk.Ids[Choice];R->AddPerk(Id,NetPerk.Mk);
 if(G->War)G->War->OnPerkPicked(G->War->EconomyIndex(R),Id,NetPerk.Mk);
 NetPerk.T=FMath::Min(NetPerk.T,.45f);
}

void ARobotPlayerController::TickNetPerk(float Dt)
{
 if(!NetPerk.bOpen)return;
 NetPerk.T-=Dt;if(NetPerk.T>0.f)return;
 NetPerk.bOpen=false;if(NetPerk.Picked>=0)return;
 auto* G=GetWorld()->GetAuthGameMode<ARobotDuelGameMode>();auto* R=Cast<ARobotPawn>(GetPawn());
 if(!G || !R)return;
 if(NetPerk.bWar){if(G->War)G->War->OnPerkSkipped(G->War->EconomyIndex(R));}
 else{R->PilotMax*=1.f+URobotDuelDataSubsystem::D(this).Rules.Perk.SkipPilotBonus;R->PilotHp=R->PilotMax;}
}

void ARobotDuelGameMode::BeginOnlinePerks(bool bWarRound,int32 Mk)
{
 for(ARobotPawn* R:Robots)if(R)
 {
  if(auto* PC=Cast<ARobotPlayerController>(R->GetController()))PC->OpenNetPerk(bWarRound,Mk);
  else{auto Offer=PerkOffer(R);if(Offer.Num()){const FString Id=Offer[FMath::RandRange(0,Offer.Num()-1)];R->AddPerk(Id,Mk);if(War)War->OnPerkPicked(War->EconomyIndex(R),Id,Mk);}}
 }
 if(auto* PC=Cast<ARobotPlayerController>(GetWorld()->GetFirstPlayerController()))Perk=PC->NetPerk;
}

bool ARobotDuelGameMode::OnlinePerksPending() const
{
 for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
  if(auto* PC=Cast<ARobotPlayerController>(It->Get());PC && PC->NetPerk.bOpen && !PC->NetPerk.bWar)return true;
 return false;
}

void ARobotPlayerController::ClientConfirmedHit_Implementation(ARobotPawn* Victim,float Amount,bool bShield)
{
 FRobotHitFeedback::Confirm(Cast<ARobotPawn>(GetPawn()),Victim,Amount,bShield);
}
