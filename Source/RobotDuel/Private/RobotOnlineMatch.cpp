// The host's side of an online match: who sits in which slot, and spawning the robots for people and AI.
#include "RobotDuelGameMode.h"
#include "RobotLocale.h"
#include "RobotOnline.h"
#include "RobotWar.h"
#include "RobotOpeningLoadout.h"
#include "RobotWarAI.h"
#include "RobotNet.h"
#include "RobotPawn.h"
#include "RobotArena.h"
#include "RobotCombat.h"
#include "RobotAIController.h"
#include "RobotPlayerController.h"
#include "RobotDuelData.h"
#include "GameFramework/PlayerState.h"
#include "Engine/World.h"

namespace
{
	const FLinearColor NetCol(0.55f, 0.8f, 1.f);
	int32 WrapI(int32 V, int32 N) { return N > 0 ? ((V % N) + N) % N : 0; }
	FString PersonName(const APlayerState* PS) { return PS ? PS->GetPlayerName() : FString(TEXT("Player")); }
}

bool ARobotDuelGameMode::IsOnlineHost() const
{
	return GetNetMode() == NM_ListenServer;
}

void ARobotDuelGameMode::BuildSlots()
{
	ARobotNetGameState* GS = GetGameState<ARobotNetGameState>();
	if (!GS) return;
	const TArray<FRobotNetSlot> Old = GS->Slots;
	const bool bTeam = IsTeamBattle();
	const int32 N = bTeam ? 6 : 2;
	TArray<FRobotNetSlot> New;
	New.SetNum(N);
	for (int32 i = 0; i < N; ++i) { New[i].Team = int8(bTeam ? (i < 3 ? 0 : 1) : i); New[i].Name = TEXT("AI"); }

	// everyone connected: the host first, then the others in the order they joined
	TArray<APlayerState*> People;
	if (APlayerController* Host = GetWorld()->GetFirstPlayerController()) if (Host->PlayerState) People.Add(Host->PlayerState);
	for (APlayerState* PS : GS->PlayerArray) if (IsValid(PS) && !PS->IsInactive()) People.AddUnique(PS);
	auto Seat = [&](APlayerState* PS, int32 Want, int32 WantTeam, int32 Preset)
	{
		int32 At = New.IsValidIndex(Want) && !New[Want].IsHuman() ? Want : INDEX_NONE;
		for (int32 i = 0; At == INDEX_NONE && i < N; ++i) if (!New[i].IsHuman() && New[i].Team == WantTeam) At = i;
		for (int32 i = 0; At == INDEX_NONE && i < N; ++i) if (!New[i].IsHuman()) At = i;
		if (At == INDEX_NONE) return; // a full match: this person watches
		New[At].Player = PS; New[At].Name = PersonName(PS); New[At].Preset = Preset;
	};
	for (APlayerState* PS : People)
	{
		if(PS->IsOnlyASpectator() || (IsWatchMode() && People.Num() && PS==People[0]))continue;
		int32 OldIdx = INDEX_NONE;
		for (int32 i = 0; i < Old.Num(); ++i) if (Old[i].Player == PS) OldIdx = i;
		if (OldIdx != INDEX_NONE)
		{
			// same team and position when switching between the duel and 3 vs 3
			const int32 Team = Old[OldIdx].Team;
			const int32 Pos = Old.Num() == 6 ? OldIdx % 3 : 0;
			Seat(PS, bTeam ? Team * 3 + Pos : Team, Team, Old[OldIdx].Preset);
		}
		else
		{
			const bool bHost = People.Num() && PS == People[0];
			// a newcomer: the other side in a duel, beside the host in 3 vs 3 (they can move by clicking a slot)
			int32 Side = bHost ? 0 : (bTeam ? 0 : 1);
			if (bBalanceTeams && !bHost)
			{
				// seats dealt by the game: the side with fewer people (a fight in progress keeps this seat until it ends)
				int32 Humans[2] = { 0, 0 };
				for (const FRobotNetSlot& S : New) if (S.IsHuman()) ++Humans[S.Team ? 1 : 0];
				Side = Humans[1] < Humans[0] ? 1 : 0;
			}
			Seat(PS, bHost ? 0 : INDEX_NONE, Side, bHost ? PlayerPreset : -1);
		}
	}
	GS->Slots = MoveTemp(New);
	if (bBalanceTeams) BalanceSeats(); // in the lobby rank decides the sides; otherwise the deal waits for it
}

void ARobotDuelGameMode::PostLogin(APlayerController* NewPlayer)
{
	Super::PostLogin(NewPlayer);
	if (!IsOnlineHost() || !NewPlayer) return;
	ARobotNetGameState* GS = GetGameState<ARobotNetGameState>();
	if (!GS || GS->Slots.Num() == 0) return; // the lobby is laid out when the game starts (StartPlay)
	if (GS->SlotOf(NewPlayer->PlayerState) == INDEX_NONE) BuildSlots();
	NetSeatGuest(NewPlayer); // join in progress: the seat's living robot, now (or when the fight starts or it respawns)
	if (!NewPlayer->IsLocalController())
		if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
		{
			C->Log(FRobotLocale::Source(TEXT("%s joined"), *PersonName(NewPlayer->PlayerState)), NetCol);
			if (State != ERobotMatchState::Menu)
			{
				const bool bLater = State == ERobotMatchState::Countdown || (War && State == ERobotMatchState::Fight && GS->SlotOf(NewPlayer->PlayerState) != INDEX_NONE);
				C->Log(NewPlayer->GetPawn() ? TEXT("They take over their AI slot now.") : bLater ? TEXT("They take over their robot when it is back in the fight.") : TEXT("They join the next match (Rematch or Lobby)."), NetCol);
			}
		}
}

void ARobotDuelGameMode::Logout(AController* Exiting)
{
	if (IsOnlineHost())
	{
		ARobotPlayerController* PC = Cast<ARobotPlayerController>(Exiting);
		if (ARobotNetGameState* GS = GetGameState<ARobotNetGameState>())
		{
			const int32 I = PC ? GS->SlotOf(PC->PlayerState) : INDEX_NONE;
			if (GS->Slots.IsValidIndex(I)) { GS->Slots[I].Player = nullptr; GS->Slots[I].Name = TEXT("AI"); GS->Slots[I].Rank = -1; }
			if (bBalanceTeams && PC) BalanceSeats(PC->PlayerState); // the people who stay are dealt again
		}
		// the robot stays in the fight: the AI takes it over (otherwise the engine would delete it with the controller)
		if (ARobotPawn* R = PC ? (PC->GetPawn()?Cast<ARobotPawn>(PC->GetPawn()):PC->DepartingRobot.Get()) : nullptr)
		{
			PC->UnPossess();
			if (State != ERobotMatchState::Menu) {if(War)War->TakeOverWithAI(R);else if(!R->IsOut())MakeAIFor(R, R->Enemy.Get(), R->Team == 0 ? BlueDifficulty : Difficulty);}
			R->SetNetPilot(FString());
		}
		if (PC)
			if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
				C->Log(FRobotLocale::Source(TEXT("%s left: the AI takes their robot"), *PersonName(PC->PlayerState)), NetCol);
	}
	Super::Logout(Exiting);
}

bool ARobotDuelGameMode::NetSeatGuest(APlayerController* PC)
{
	ARobotNetGameState* GS = GetGameState<ARobotNetGameState>();
	if (!IsOnlineHost() || !GS || !PC || !PC->PlayerState || State != ERobotMatchState::Fight || Cast<ARobotPawn>(PC->GetPawn())) return false;
	const int32 Slot = GS->SlotOf(PC->PlayerState);
	const int32 Index = Slot < 0 ? INDEX_NONE : GS->RobotIndexForSlot(Slot);
	ARobotPawn* R = Robots.IsValidIndex(Index) ? Robots[Index].Get() : nullptr;
	if (!R || R->IsOut() || Cast<APlayerController>(R->GetController())) return false;
	const FString Name = PC->PlayerState->GetPlayerName();
	if (War) War->SetOnlinePilot(Index, PC, Name);
	else
	{
		if (auto* AI = Cast<ARobotAIController>(R->GetController())) { AI->UnPossess(); AIs.Remove(AI); AI->Destroy(); }
		PC->Possess(R);
		R->RobotName = Name; R->SetNetPilot(Name); R->RefreshNetLoadout();
		PC->ClientSetRotation(FRotator(-12.f, FMath::RadiansToDegrees(R->TorsoYaw), 0.f), true);
	}
	if (PC->GetPawn() != R) return false;
	if (auto* RPC = Cast<ARobotPlayerController>(PC); RPC && !RPC->IsLocalController()) RPC->ClientResetPilotInput(); // keys held while waiting need a fresh press
	return true;
}

void ARobotDuelGameMode::NetSeatWaitingGuests()
{
	if (!IsOnlineHost() || State != ERobotMatchState::Fight) return;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		if (APlayerController* PC = It->Get(); PC && !PC->IsLocalController() && NetSeatGuest(PC))
			if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
				C->Log(FRobotLocale::Source(TEXT("%s takes over their robot"), *PersonName(PC->PlayerState)), NetCol);
}

void ARobotDuelGameMode::NetTakeSlot(APlayerState* PS, int32 Index)
{
	ARobotNetGameState* GS = GetGameState<ARobotNetGameState>();
	if (!GS || !PS || !GS->Slots.IsValidIndex(Index) || GS->Slots[Index].IsHuman()) return;
	if (State != ERobotMatchState::Menu && State != ERobotMatchState::Over) return; // seats change between matches
	if (bBalanceTeams && GS->SlotOf(PS) != INDEX_NONE) return; // seats are dealt by rank: only someone watching can step in
	PS->SetIsOnlyASpectator(false);
	if(auto* Host=GetWorld()->GetFirstPlayerController();Host && Host->PlayerState==PS && IsWatchMode())Mode=IsTeamBattle()?ERobotMatchMode::Team3v3:ERobotMatchMode::VsAI;
	const int32 From = GS->SlotOf(PS);
	int32 Preset = -1;
	if (GS->Slots.IsValidIndex(From)) { Preset = GS->Slots[From].Preset; GS->Slots[From].Player = nullptr; GS->Slots[From].Name = TEXT("AI"); }
	GS->Slots[Index].Player = PS;
	GS->Slots[Index].Name = PersonName(PS);
	GS->Slots[Index].Preset = Preset;
	if (bBalanceTeams) BalanceSeats();
}

void ARobotDuelGameMode::NetStepPreset(APlayerState* PS, int32 Dir)
{
	ARobotNetGameState* GS = GetGameState<ARobotNetGameState>();
	const int32 I = GS ? GS->SlotOf(PS) : INDEX_NONE;
	if (!GS || !GS->Slots.IsValidIndex(I)) return;
	if (APlayerController* Host = GetWorld()->GetFirstPlayerController())
		if (Host->PlayerState == PS)
		{
			// the host's own pick is the menu's "your robot", garage robots included
			StepPlayerRobot(Dir);
			GS->Slots[I].Preset = PlayerPreset;
			return;
		}
	const int32 N = URobotDuelDataSubsystem::D(this).Presets.Num();
	GS->Slots[I].Preset = WrapI(GS->Slots[I].Preset + 1 + Dir, N + 1) - 1; // -1 = random
}

void ARobotDuelGameMode::NetPickPreset(APlayerState* PS, int32 Preset)
{
	ARobotNetGameState* GS = GetGameState<ARobotNetGameState>();
	const int32 I = GS ? GS->SlotOf(PS) : INDEX_NONE;
	if (!GS || !GS->Slots.IsValidIndex(I)) return;
	const int32 N = URobotDuelDataSubsystem::D(this).Presets.Num();
	GS->Slots[I].Preset = FMath::Clamp(Preset, -1, N - 1);
}

int32 ARobotDuelGameMode::SlotPreset(int32 Index) const
{
	const ARobotNetGameState* GS = GetGameState<ARobotNetGameState>();
	if (!GS || !GS->Slots.IsValidIndex(Index)) return -1;
	const FRobotNetSlot& S = GS->Slots[Index];
	if (S.IsHuman()) return S.Preset;
	return S.Team == 0 ? ShownA : ShownB; // AI: the side's robot from the menu
}

void ARobotDuelGameMode::SyncNetState()
{
 const double Now=GetWorld()->GetRealTimeSeconds();if(Now<NextOnlineSync)return;NextOnlineSync=Now+.1;
 auto* GS=GetGameState<ARobotNetGameState>();if(!GS)return;
 GS->MatchState=State;GS->Countdown=Countdown;GS->MatchTime=MatchTime;GS->WinningTeam=WinningTeam;GS->EndReason=EndReason;
 GS->bTeamMode=IsTeamBattle();GS->MapChoice=MapChoice();GS->WarRounds=WarRounds;GS->BattleRule=BattleRule;
 GS->Skill=SkillName(Difficulty);GS->GearLabel=GearName(BlueGear)+TEXT(" / ")+GearName(RedGear);
 GS->bWaitingForPerk=State==ERobotMatchState::Countdown && OnlinePerksPending();
 if(GS->Slots.Num()!=(IsTeamBattle()?6:2))BuildSlots();
 for(auto& S:GS->Slots)
 {
  if(S.Player && (!IsValid(S.Player) || S.Player->IsActorBeingDestroyed())){S.Player=nullptr;S.Name=TEXT("AI");}
  if(S.Player)S.Name=S.Player->GetPlayerName();
  S.Rank=S.Player?PilotRankOf(S.Player):-1;
  if(State!=ERobotMatchState::Over)S.StartRank=S.Rank; // frozen over the results, when each player's game reports its new rank
  {const auto* PC=S.Player?Cast<ARobotPlayerController>(S.Player->GetOwner()):nullptr;S.Robot=PC?PC->PilotRobot():FString();} // a garage robot's name, shown in the lobby
 }
 SyncLobbyAdvert();
 if(auto* Host=GetWorld()->GetFirstPlayerController())
 {const int32 I=GS->SlotOf(Host->PlayerState);if(GS->Slots.IsValidIndex(I))GS->Slots[I].Preset=PlayerPreset;}
 GS->Combatants=Robots;
 GS->Control=FRobotControlSnapshot();
 if(War){GS->Control.Zones=War->ZoneList();GS->Control.Progress=War->PointProg;GS->Control.Owner=War->PointOwner;GS->Control.Occupancy=War->PointCount;GS->Control.Blue=War->Reserves[0];GS->Control.Red=War->Reserves[1];GS->Control.bOvertime=War->bSectorOvertime;}
 GS->WarTime=War?War->T:0.f;GS->bWarOver=War && War->bOver;
 GS->Economies.Reset();GS->WarOffers.Reset();GS->Pickups.Reset();GS->SupplyDrops.Reset();
 if(War)
 {
  for(int32 I=0;I<FMath::Min(6,Robots.Num());++I)
  {
   const auto& P=War->Economy(I);auto& S=GS->Economies.AddDefaulted_GetRef();
   S.Lo=P.Lo;S.Mk=P.Mk;S.Salv=P.Salv;S.Wl=P.Wl;S.Pmk=P.Pmk;S.Credits=P.Credits;S.Earned=P.Earned;S.Rate=P.Rate;
   S.RespawnAt=P.RespawnAt;S.BoostUntil=P.SpawnBoostUntil;S.GraceUntil=P.SpawnGraceUntil;S.Kills=P.Kills;S.Hired=P.Hired;
   for(const auto& N:P.Purchases){const float Age=float(Now-N.AtReal);if(Age<7.f){auto& Q=S.Purchases.AddDefaulted_GetRef();Q.Text=N.Text;Q.IconId=N.IconId;Q.bModule=N.bModule;Q.Age=Age;}}
  }
  for(const auto& O:War->Offers){auto& S=GS->WarOffers.AddDefaulted_GetRef();S.Name=O.Name;S.Tier=O.Tier;S.Lo=O.Lo;S.Price=O.Price;}
  for(const auto& Q:War->Loot)if(Q.bAlive){auto& S=GS->Pickups.AddDefaulted_GetRef();S.Pos=Q.Pos;S.Keys=Q.Keys;S.T=Q.T;S.bField=Q.bField;}
  for(const auto& Q:War->Drops){auto& S=GS->SupplyDrops.AddDefaulted_GetRef();S.Pos=FVector(Q.P.X,Q.P.Y,0);S.T=Q.T;S.Value=Q.Value;S.bLanded=Q.bLanded;}
 }
 GS->BreakStages.Reset();GS->CollapsedHouses.Reset();
 if(Arena){for(const auto& B:Arena->Breakables)GS->BreakStages.Add(uint8(B.Stage));for(const auto& H:Arena->Houses)GS->CollapsedHouses.Add(H.bDown?1:0);}
 GS->bSceneReady=true;
}


ARobotAIController* ARobotDuelGameMode::MakeAIFor(ARobotPawn* R, ARobotPawn* Target, const FString& Level)
{
	if (!R) return nullptr;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ARobotAIController* AI = GetWorld()->SpawnActor<ARobotAIController>(ARobotAIController::StaticClass(), FTransform::Identity, P);
	if (!AI) return nullptr;
	AI->Possess(R);
	AI->Setup(Target, Level);
	AI->SetControlRotation(FRotator(-12.f, FMath::RadiansToDegrees(R->TorsoYaw), 0.f));
	AIs.Add(AI);
	return AI;
}

void ARobotDuelGameMode::PickNearestEnemies()
{
	for (ARobotPawn* R : Robots)
	{
		if (!R) continue;
		ARobotPawn* Best = nullptr;
		double BestD = TNumericLimits<double>::Max();
		for (ARobotPawn* O : Robots)
			if (O && O->Team != R->Team && !O->IsOut())
			{
				const double D = FVector::DistSquared2D(R->GetActorLocation(), O->GetActorLocation());
				if (D < BestD) { BestD = D; Best = O; }
			}
		R->Enemy = Best;
	}
}

void ARobotDuelGameMode::StartOnlineMatch()
{
 auto* GS=GetGameState<ARobotNetGameState>();if(!GS)return;
 ResetSimulationClock(false);ClearBattle();EnsureArena();
 const auto& D=URobotDuelDataSubsystem::D(this);if(D.Presets.IsEmpty())return;
 ResolvePresets();const bool bTeam=IsTeamBattle();
 GS->bTeamMode=bTeam;
 if(GS->Slots.Num()!=(bTeam?6:2))BuildSlots();
 if(bBalanceTeams)BalanceSeats(nullptr,true); // seats by rank are dealt once more before every match (the arena is empty here)
 TArray<FRobotLoadout> Frames;Frames.SetNum(GS->Slots.Num());
 auto Index=[&](int32 Slot){return bTeam?(Slot%3)*2+Slot/3:Slot;};
 auto Name=[&](int32 Slot){const auto& S=GS->Slots[Slot];return S.IsHuman()?S.Name:FString::Printf(TEXT("%s AI %d"),S.Team?TEXT("Red"):TEXT("Blue"),bTeam?Slot%3+1:1);};
 for(int32 Slot=0;Slot<GS->Slots.Num();++Slot)
 {const int32 Preset=SlotPreset(Slot);Frames[Index(Slot)]=D.Presets[D.Presets.IsValidIndex(Preset)?Preset:FMath::RandRange(0,D.Presets.Num()-1)].Loadout;}
 if(bLargeMap)
 {
  War=GetWorld()->SpawnActor<ARobotWar>();
  if(!War){EnterMenu();return;}
  War->Begin(this,true,Frames[0],Frames[1],BlueDifficulty,Difficulty,Name(0),Name(bTeam?3:1),&Frames);
  War->bWatch=IsWatchMode();
 }
 else
 {
  const auto& M=ArenaDef(); // online: always the classic arena
  for(int32 I=0;I<Frames.Num();++I)
  {
   const int32 Team=I%2,Pos=I/2,Slot=bTeam?Team*3+Pos:Team;
   const float Sign=Team?1.f:-1.f;
   SpawnRobot(Team,Frames[I],Name(Slot),ARobotArena::ToUE(Pos?(Pos==1?-10.f:10.f)*(Team?-1.f:1.f):0.f,Sign*(M.SpawnDistance+(Pos?1.f:0.f))),Team?PI:0.f);
  }
 }
 if(Robots.Num()!=Frames.Num()){UE_LOG(LogTemp,Error,TEXT("ONLINE could not spawn all slots"));EnterMenu();return;}
 PickNearestEnemies();
 for(int32 Slot=0;Slot<GS->Slots.Num();++Slot)
 {
  const auto& S=GS->Slots[Slot];const int32 I=Index(Slot);ARobotPawn* R=Robots[I];
  if(!R)continue;
  R->RobotName=Name(Slot);R->RefreshNetLoadout();
  auto* PC=S.Player?Cast<APlayerController>(S.Player->GetOwner()):nullptr;
  if(PC)
  {
   if(War)War->SetOnlinePilot(I,PC,S.Name);
   else
   {
    PC->Possess(R);const FRotator Look(-12.f,FMath::RadiansToDegrees(R->TorsoYaw),0.f);
    PC->SetControlRotation(Look);if(!PC->IsLocalController())PC->ClientSetRotation(Look,true);
    R->SetNetPilot(S.Name);
   }
   if(auto* RPC=Cast<ARobotPlayerController>(PC)){RPC->bInspectResults=false;RPC->NetPerk=FRobotPerkPick();}
  }
  else if(!War)MakeAIFor(R,R->Enemy.Get(),S.Team?Difficulty:BlueDifficulty);
 }
 State=ERobotMatchState::Countdown;Countdown=War?FRobotOpeningLoadout::PreparationSeconds(URobotDuelDataSubsystem::D(this).War):3.f;MatchTime=0.f;
 if(auto* C=URobotCombatSubsystem::Get(this))
 {
  C->bFighting=false;C->LogLines.Reset();C->Floaters.Reset();
  int32 Humans=0;for(const auto& S:GS->Slots)Humans+=S.IsHuman()?1:0;
  C->Log(FString::Printf(TEXT("Online %s / %s: %d humans, %d AI"),bTeam?TEXT("3 vs 3"):TEXT("duel"),*MapName(MapChoice()),Humans,GS->Slots.Num()-Humans),NetCol);
 }
 WatchCam=ERobotWatchCam::Overview;bWatchCockpit=false;UpdateSpectator(0.f,true);ApplyViewTarget();
 if(!War)BeginDuelPerks();
 NextOnlineSync=0.;SyncNetState();GS->ForceNetUpdate();
}
