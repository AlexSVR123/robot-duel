#include "RobotOnline.h"
#include "RobotWar.h"
#include "RobotPlayerController.h"
#include "RobotNet.h"
#include "RobotPawn.h"
#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotCombat.h"
#include "RobotFx.h"
#include "RobotScars.h"
#include "RobotModules.h"
#include "RobotAtmosphere.h"
#include "RobotDuelData.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"
#include "OnlineSubsystem.h"
#include "OnlineSessionSettings.h"
#include "Interfaces/OnlineExternalUIInterface.h"
#include "Interfaces/OnlineIdentityInterface.h"
#include "SocketSubsystem.h"
#include "IPAddress.h"
#include "Containers/Ticker.h"

// ================================================================== game state

ARobotNetGameState::ARobotNetGameState()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	SetNetUpdateFrequency(10.f);
}

void ARobotNetGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ARobotNetGameState, MapChoice);
	DOREPLIFETIME(ARobotNetGameState, bSceneReady);
	DOREPLIFETIME(ARobotNetGameState, WarRounds);
	DOREPLIFETIME(ARobotNetGameState, BattleRule);
	DOREPLIFETIME(ARobotNetGameState, Control);
	DOREPLIFETIME(ARobotNetGameState, Weather);
	DOREPLIFETIME(ARobotNetGameState, Combatants);
	DOREPLIFETIME(ARobotNetGameState, Economies);
	DOREPLIFETIME(ARobotNetGameState, WarOffers);
	DOREPLIFETIME(ARobotNetGameState, WarTime);
	DOREPLIFETIME(ARobotNetGameState, bWarOver);
	DOREPLIFETIME(ARobotNetGameState, BreakStages);
	DOREPLIFETIME(ARobotNetGameState, CollapsedHouses);
	DOREPLIFETIME(ARobotNetGameState, Pickups);
	DOREPLIFETIME(ARobotNetGameState, SupplyDrops);
	DOREPLIFETIME(ARobotNetGameState, Slots);
	DOREPLIFETIME(ARobotNetGameState, MatchState);
	DOREPLIFETIME(ARobotNetGameState, bTeamMode);
	DOREPLIFETIME(ARobotNetGameState, Countdown);
	DOREPLIFETIME(ARobotNetGameState, MatchTime);
	DOREPLIFETIME(ARobotNetGameState, WinningTeam);
	DOREPLIFETIME(ARobotNetGameState, EndReason);
	DOREPLIFETIME(ARobotNetGameState, Skill);
	DOREPLIFETIME(ARobotNetGameState, GearLabel);
	DOREPLIFETIME(ARobotNetGameState, bWaitingForPerk);
	DOREPLIFETIME(ARobotNetGameState, bPublicLobby);
	DOREPLIFETIME(ARobotNetGameState, bBalanced);
	DOREPLIFETIME(ARobotNetGameState, bCockpitOnly);
	DOREPLIFETIME(ARobotNetGameState, MovementPacePercent);
}

ARobotNetGameState* ARobotNetGameState::Get(const UObject* W)
{
	const UWorld* World = W ? W->GetWorld() : nullptr;
	return World ? World->GetGameState<ARobotNetGameState>() : nullptr;
}

int32 ARobotNetGameState::SlotOf(const APlayerState* PS) const
{
	if (!PS) return INDEX_NONE;
	for (int32 i = 0; i < Slots.Num(); ++i) if (Slots[i].Player == PS) return i;
	return INDEX_NONE;
}

TArray<ARobotPawn*> ARobotNetGameState::Robots() const
{
 TArray<ARobotPawn*> Out;for(ARobotPawn* R:Combatants)if(IsValid(R) && !R->IsActorBeingDestroyed() && R->Parts.Num())Out.Add(R);return Out;
}

void ARobotNetGameState::Tick(float Dt)
{
	Super::Tick(Dt);
	if (GetNetMode() == NM_Client) ClientTick(Dt);
	else URobotDuelDataSubsystem::Get(this); // publish a changed host pace even in an empty lobby
}

void ARobotNetGameState::OnRep_MovementPace() { URobotDuelDataSubsystem::Get(this); }

void ARobotNetGameState::EndPlay(const EEndPlayReason::Type Reason)
{
	if (ClientArena) ClientArena->Destroy();
	if (ClientCam) ClientCam->Destroy();
	if(ClientView){if(ClientView->War)ClientView->War->Destroy();ClientView->Destroy();}
	Super::EndPlay(Reason);
}

void ARobotNetGameState::ClientTick(float Dt)
{
 if(!bSceneReady)return;
 auto* DS=URobotDuelDataSubsystem::Get(this);
 if(!DS || !DS->IsLoaded())return;
 UWorld* W=GetWorld();
 if(!ClientView)
 {
  if(UMaterialInterface* M=FRobotArt::SurfaceMaterial())ArtRefs.Add(M);
  if(UMaterialInterface* M=FRobotArt::DecalMaterial())ArtRefs.Add(M);
  if(UMaterialInterface* M=FRobotArt::FxAddMaterial())ArtRefs.Add(M);
  if(UMaterialInterface* M=FRobotArt::FxSmokeMaterial())ArtRefs.Add(M);
  ClientView=W->SpawnActorDeferred<ARobotDuelGameMode>(ARobotDuelGameMode::StaticClass(),FTransform::Identity);
  if(!ClientView)return;
  ClientView->bClientPresentation=true;
  ClientView->FinishSpawning(FTransform::Identity);
  ClientView->SetActorTickEnabled(false);
 }
 if(MatchState!=SeenState){OnClientState(SeenState,MatchState);SeenState=MatchState;}
 if(ClientMap!=MapChoice)
 {
  if(ClientArena)ClientArena->Destroy();
  if(ClientView->War){ClientView->War->Destroy();ClientView->War=nullptr;}
  ClientView->bLargeMap=MapChoice!=0;ClientView->bCityMap=MapChoice==2;ClientView->bVillageMap=MapChoice==3;ClientView->bWinterMap=MapChoice==4;ClientView->bDesertMap=MapChoice==5;ClientView->bTropicalMap=MapChoice==6;ClientView->bMarsMap=MapChoice==7;
  ClientArena=W->SpawnActor<ARobotArena>();
  if(ClientArena)ClientArena->Build(MapChoice?ClientView->WarMapDef():ClientView->ArenaDef(),MapChoice!=0); // a client view always has the classic arena
  ClientMap=MapChoice;
 }
 ClientView->State=MatchState;ClientView->Countdown=Countdown;ClientView->MatchTime=MatchTime;
 ClientView->Robots=Combatants;ClientView->WinningTeam=WinningTeam;ClientView->EndReason=EndReason;
 ClientView->WarRounds=WarRounds;ClientView->BattleRule=BattleRule;
 APlayerController* PC=W->GetFirstPlayerController();
 const bool bWatching=!PC || SlotOf(PC->PlayerState)==INDEX_NONE;
 ClientView->Mode=bTeamMode?(bWatching?ERobotMatchMode::Team3v3Watch:ERobotMatchMode::Team3v3):(bWatching?ERobotMatchMode::Watch:ERobotMatchMode::VsAI);
 if(auto* RPC=Cast<ARobotPlayerController>(PC))ClientView->Perk=RPC->NetPerk;
 if(MapChoice && MatchState!=ERobotMatchState::Menu)
 {
  if(!ClientView->War){ClientView->War=W->SpawnActor<ARobotWar>();ClientView->War->InitClientView(ClientView);}
  ClientView->War->ApplyClientState(this);
 }
 else if(ClientView->War){ClientView->War->Destroy();ClientView->War=nullptr;}
 if(ClientArena)
 {
  for(int32 I=0;I<BreakStages.Num();++I)if(ClientArena->Breakables.IsValidIndex(I))
   ClientArena->NetBreak(I,BreakStages[I],ClientArena->Breakables[I].BaseLoc,FVector::UpVector);
  for(int32 I=0;I<CollapsedHouses.Num();++I)if(CollapsedHouses[I])ClientArena->NetCollapse(I,FVector::UpVector);
 }
 if(auto* C=URobotCombatSubsystem::Get(this))C->bFighting=MatchState==ERobotMatchState::Fight;
 // Each person adds the match to their own profile on their own PC; the host never writes it. Only someone who
 // had a robot in the fight is paid, and a second passes first so the final tallies have arrived.
 if(MatchState==ERobotMatchState::Fight){if(ClientView->LocalRobot())bClientFought=true;}
 if(MatchState==ERobotMatchState::Over){ClientOverFor+=Dt;if(bClientFought && ClientOverFor>1.f){bClientFought=false;ClientView->AwardLocalPlayer();}}
 else
 {
  ClientOverFor=0.f;
  if(MatchState!=ERobotMatchState::Fight)bClientFought=false;
  if(ClientView->Summary.bValid){ClientView->Summary=FRobotMatchSummary();ClientView->Reward=0;}
 }
 ClientView->TickPresentation(Dt);
}


void ARobotNetGameState::OnClientState(ERobotMatchState From, ERobotMatchState To)
{
	// a new match (or back to the lobby): start from a clean arena, like the host does
	if (To == ERobotMatchState::Countdown || To == ERobotMatchState::Menu)
	{
		UWorld* W = GetWorld();
		if (URobotNetSubsystem* Net = URobotNetSubsystem::Get(this)) Net->ResetMatch();
		if (ClientArena) ClientArena->ResetProps();
		if (auto* Air = URobotAtmosphereSubsystem::Get(this)) Air->Clear();
		for (TActorIterator<AActor> It(W); It; ++It) if (It->ActorHasTag(TEXT("RobotDamageDebris"))) It->Destroy();
		if (ARobotFxHost* H = ARobotFxHost::Get(this)) H->Clear();
		if (ARobotScars* Sc = ARobotScars::Find(this)) Sc->Clear();
		if (auto* MS = URobotModulesSubsystem::Get(this)) MS->Clear();
		if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this)) C->Floaters.Reset();
	}
}

// ================================================================== online subsystem

namespace
{
	const FName SteamName(TEXT("STEAM"));
	void SelectTransport(bool bSteam){if(!GEngine)return;for(auto& Def:GEngine->NetDriverDefinitions)if(Def.DefName==NAME_GameNetDriver){Def.DriverClassName=bSteam?FName(TEXT("/Script/SteamSockets.SteamSocketsNetDriver")):FName(TEXT("/Script/OnlineSubsystemUtils.IpNetDriver"));Def.DriverClassNameFallback=FName(TEXT("/Script/OnlineSubsystemUtils.IpNetDriver"));}}
	FString MapToOpen(const UWorld* W)
	{
		// the level we are in (PIE prefixes removed), so hosting reloads the same map as a listen server
		const FString Name = W ? UGameplayStatics::GetCurrentLevelName(W, true) : FString();
		return Name.IsEmpty() ? FString(TEXT("/Game/Maps/Arena")) : Name;
	}
}

URobotOnlineSubsystem* URobotOnlineSubsystem::Get(const UObject* W)
{
	const UWorld* World = W ? W->GetWorld() : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<URobotOnlineSubsystem>() : nullptr;
}

IOnlineSessionPtr URobotOnlineSubsystem::Sessions() const
{
	IOnlineSubsystem* OSS = IOnlineSubsystem::Get();
	return OSS ? OSS->GetSessionInterface() : nullptr;
}

void URobotOnlineSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	SelectTransport(HasSteam());
	if (IOnlineSessionPtr S = Sessions())
	{
		CreateH = S->AddOnCreateSessionCompleteDelegate_Handle(FOnCreateSessionCompleteDelegate::CreateUObject(this, &URobotOnlineSubsystem::OnCreateSession));
		JoinH = S->AddOnJoinSessionCompleteDelegate_Handle(FOnJoinSessionCompleteDelegate::CreateUObject(this, &URobotOnlineSubsystem::OnJoinSession));
		InviteH = S->AddOnSessionUserInviteAcceptedDelegate_Handle(FOnSessionUserInviteAcceptedDelegate::CreateUObject(this, &URobotOnlineSubsystem::OnInviteAccepted));
		DestroyH = S->AddOnDestroySessionCompleteDelegate_Handle(FOnDestroySessionCompleteDelegate::CreateUObject(this, &URobotOnlineSubsystem::OnDestroySession));
		FindH = S->AddOnFindSessionsCompleteDelegate_Handle(FOnFindSessionsCompleteDelegate::CreateUObject(this, &URobotOnlineSubsystem::OnFindSessions));
	}
	if (GEngine) GEngine->OnNetworkFailure().AddUObject(this, &URobotOnlineSubsystem::OnNetFailure);
}

void URobotOnlineSubsystem::Deinitialize()
{
	if (IOnlineSessionPtr S = Sessions())
	{
		S->ClearOnCreateSessionCompleteDelegate_Handle(CreateH);
		S->ClearOnJoinSessionCompleteDelegate_Handle(JoinH);
		S->ClearOnSessionUserInviteAcceptedDelegate_Handle(InviteH);
		S->ClearOnDestroySessionCompleteDelegate_Handle(DestroyH);
		S->ClearOnFindSessionsCompleteDelegate_Handle(FindH);
	}
	if (GEngine) GEngine->OnNetworkFailure().RemoveAll(this);
	PendingInvite.Reset();
	Search.Reset();
	Lobbies.Reset();
	Super::Deinitialize();
}

bool URobotOnlineSubsystem::HasSteam() const
{
	IOnlineSubsystem* OSS = IOnlineSubsystem::Get();
	if (!OSS || OSS->GetSubsystemName() != SteamName) return false;
	IOnlineIdentityPtr Id = OSS->GetIdentityInterface();
	return Id.IsValid() && Id->GetLoginStatus(0) == ELoginStatus::LoggedIn;
}

void URobotOnlineSubsystem::Host(ARobotDuelGameMode* G, bool bSteam)
{
	if(G && G->IsBigTeams()){Status=TEXT("Online supports 1 vs 1 and 3 vs 3. Select 3 vs 3 to host, or keep 5 vs 5 for offline play.");return;}
	bSteamTransport=bSteam && HasSteam();
	if (G)
	{
		// remember the menu: the listen server is a fresh load of the map
		Setup.bSet = true;
		Setup.Mode = G->Mode; Setup.Map=G->MapChoice(); Setup.Rounds=G->WarRounds;Setup.BattleRule=G->BattleRule;
		Setup.PlayerPreset = G->PlayerPreset; Setup.PlayerGarage = G->PlayerGarage; Setup.EnemyPreset = G->EnemyPreset;
		Setup.BlueGear = G->BlueGear; Setup.RedGear = G->RedGear;
		Setup.BlueFusion = G->BlueFusion; Setup.RedFusion = G->RedFusion;
		Setup.Difficulty = G->Difficulty; Setup.BlueDifficulty = G->BlueDifficulty;
		Removed.Reset(); // a new lobby: nobody is kept out of it yet
	}
	bAdvertised = false;
	if (!bSteam) { Status = TEXT("Hosting by IP (UDP port 7777)"); OpenListen(); return; }
	IOnlineSessionPtr S = Sessions();
	if (!S.IsValid() || !HasSteam())
	{
		bSteamTransport=false;
		Status = TEXT("Steam is not running: hosting by IP instead");
		OpenListen();
		return;
	}
	if (S->GetNamedSession(NAME_GameSession)) { bPendingSteamHost = true; S->DestroySession(NAME_GameSession); return; }
	FOnlineSessionSettings Set;
	Set.NumPublicConnections = 8; // six pilots plus a hosting spectator and one additional spectator
	Set.NumPrivateConnections = 0;
	Set.bShouldAdvertise = true;
	Set.bAllowJoinInProgress = true;
	Set.bIsLANMatch = false;
	Set.bUsesPresence = true;
	Set.bAllowJoinViaPresence = true;
	Set.bAllowJoinViaPresenceFriendsOnly = false;
	Set.bAllowInvites = true;
	Set.bUseLobbiesIfAvailable = true;
	Set.Set(FName(TEXT("ROBOTDUEL")), FString(TEXT("1")), EOnlineDataAdvertisementType::ViaOnlineServiceAndPing);
	// public or friends-only, and what the lobby list shows (RobotOnlineLobby.cpp)
	const FRobotLobbyInfo Info = SetupInfo();
	WriteLobby(Set, Info);
	Status = TEXT("Creating the Steam session...");
	if (!S->CreateSession(0, NAME_GameSession, Set)) { bSteamTransport=false; Status = TEXT("Steam session failed: hosting by IP instead"); OpenListen(); return; }
	Advertised = Info; bAdvertised = true; NextAdvertAt = FPlatformTime::Seconds() + 2.;
}

void URobotOnlineSubsystem::OnCreateSession(FName, bool bOk)
{
	bSteamTransport=bOk;
	if (!bOk) bAdvertised = false;
	Status = !bOk ? TEXT("Steam session failed: hosting by IP instead") : bPublicLobby ? TEXT("Hosting a public lobby on Steam") : TEXT("Hosting on Steam: invite a friend");
	OpenListen();
}

void URobotOnlineSubsystem::OpenListen()
{
	UWorld* W = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!W) return;
	if (W->GetNetMode() == NM_ListenServer) return; // already hosting (e.g. "Play As Listen Server" in the editor)
	SelectTransport(bSteamTransport);
	UGameplayStatics::OpenLevel(W, FName(*MapToOpen(W)), true, TEXT("listen"));
}

void URobotOnlineSubsystem::JoinIP(APlayerController* PC, const FString& Address)
{
	FString A = Address.TrimStartAndEnd();
	if (!PC || A.IsEmpty()) { Status = TEXT("Type the host's address first"); return; }
	Setup.bSet = false;
	Status = FString::Printf(TEXT("Joining %s ..."), *A);
	bSteamTransport=false;SelectTransport(false);
	PC->ClientTravel(A, TRAVEL_Absolute);
}

void URobotOnlineSubsystem::ShowInvite()
{
	IOnlineSubsystem* OSS = IOnlineSubsystem::Get();
	IOnlineExternalUIPtr UI = OSS ? OSS->GetExternalUIInterface() : nullptr;
	if (!HasSteam() || !UI.IsValid() || !UI->ShowInviteUI(0, NAME_GameSession))
		Status = FString::Printf(TEXT("No Steam overlay. Friends can join by IP: %s"), *LocalAddresses());
}

void URobotOnlineSubsystem::OnInviteAccepted(bool bOk, int32, FUniqueNetIdPtr, const FOnlineSessionSearchResult& Invite)
{
	IOnlineSessionPtr S = Sessions();
	if (!bOk || !S.IsValid()) { Status = TEXT("Could not accept the invite"); return; }
	JoinFound(Invite, TEXT("Joining your friend..."));
}

void URobotOnlineSubsystem::JoinFound(const FOnlineSessionSearchResult& Found, const FString& Text)
{
	IOnlineSessionPtr S = Sessions();
	if (!S.IsValid()) { Status = TEXT("Could not join the Steam session"); return; }
	PendingInvite=MakeShared<FOnlineSessionSearchResult>(Found);
	PendingJoinText=Text;
	if (S->GetNamedSession(NAME_GameSession)) { if(!S->DestroySession(NAME_GameSession)){PendingInvite.Reset();Status=TEXT("Could not leave the current Steam session");} return; }
	PendingInvite.Reset();
	Setup.bSet = false;
	Status = Text;
	bSteamTransport=true;SelectTransport(true);
	S->JoinSession(0, NAME_GameSession, Found);
}

void URobotOnlineSubsystem::OnJoinSession(FName Name, EOnJoinSessionCompleteResult::Type Result)
{
	IOnlineSessionPtr S = Sessions();
	FString Url;
	if (Result != EOnJoinSessionCompleteResult::Success || !S.IsValid() || !S->GetResolvedConnectString(Name, Url))
	{
		Status = TEXT("Could not join the Steam session");
		return;
	}
	UWorld* W = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr) PC->ClientTravel(Url, TRAVEL_Absolute);
}

void URobotOnlineSubsystem::OnDestroySession(FName, bool bOk)
{
	if(PendingInvite){auto Invite=PendingInvite;PendingInvite.Reset();if(bOk){Setup.bSet=false;bSteamTransport=true;SelectTransport(true);Status=PendingJoinText.IsEmpty()?FString(TEXT("Joining your friend...")):PendingJoinText;if(auto S=Sessions())S->JoinSession(0,NAME_GameSession,*Invite);}else Status=TEXT("Could not leave the current Steam session");return;}
	if (bPendingSteamHost) { bPendingSteamHost = false; Host(nullptr, true); }
}

void URobotOnlineSubsystem::Leave(APlayerController* PC)
{
	PendingInvite.Reset();bPendingSteamHost=false;
	UWorld* W = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	// A host with guests tells them first and closes a moment later, so the words arrive before the connection drops.
	if (W && W->GetNetMode() == NM_ListenServer && W->GetNumPlayerControllers() > 1 && !bLeaving)
	{
		TellGuests(W, ERobotSessionEnd::HostLeft);
		Status = TEXT("Closing the lobby...");
		bLeaving = true;
		// real time: the match clock may be paused or slowed
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float) { if (bLeaving) FinishLeave(); return false; }), 0.3f);
		return;
	}
	FinishLeave();
}

void URobotOnlineSubsystem::FinishLeave()
{
	bLeaving=false;
	bSteamTransport=false;bAdvertised=false;
	Setup.bSet = false;
	Removed.Reset();
	if (IOnlineSessionPtr S = Sessions()) if (S->GetNamedSession(NAME_GameSession)) S->DestroySession(NAME_GameSession);
	UWorld* W = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (!W) return;
	Status = TEXT("Left the online match");
	UGameplayStatics::OpenLevel(W, FName(*MapToOpen(W)), true); // a plain single player load
}

FString URobotOnlineSubsystem::LocalAddresses() const
{
	ISocketSubsystem* SS = ISocketSubsystem::Get(PLATFORM_SOCKETSUBSYSTEM);
	if (!SS) return FString();
	TArray<TSharedPtr<FInternetAddr>> Addrs;
	if (!SS->GetLocalAdapterAddresses(Addrs)) return FString();
	TArray<FString> Out;
	for (const TSharedPtr<FInternetAddr>& A : Addrs)
	{
		if (!A.IsValid() || A->GetProtocolType() != FNetworkProtocolTypes::IPv4) continue;
		const FString S = A->ToString(false);
		if (!S.StartsWith(TEXT("127.")) && !S.StartsWith(TEXT("169.254"))) Out.AddUnique(S);
	}
	return FString::Join(Out, TEXT(", "));
}
