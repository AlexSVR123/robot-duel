// Public lobbies: listing a hosted lobby on Steam, the lobby list, seating people by rank, removing a player,
// and telling guests in plain words why a match ended. The rules that need no engine are in RobotLobby.h.
//
// Authority. The host's game decides everything here. A guest sends one thing, its pilot rank, which is bounded,
// shown and used for seating only. Removing a player has no RPC at all: only the host's own menu calls it.
// What the lobby list shows was written by strangers' games and is read through FRobotLobbyInfo::Unpack.
#include "RobotOnline.h"
#include "RobotDuelGameMode.h"
#include "RobotPlayerController.h"
#include "RobotProfile.h"
#include "RobotRewards.h"
#include "RobotDuelData.h"
#include "RobotCombat.h"
#include "RobotLocale.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/NetConnection.h"
#include "Containers/Ticker.h"
#include "OnlineSubsystem.h"
#include "OnlineSessionSettings.h"
#include "HAL/IConsoleManager.h"

namespace
{
	/** "1" on a public lobby: the list asks Steam for exactly this, so other games on the same Steam app never show. */
	const FName PublicKey(TEXT("RDPUBLIC"));
	/** FRobotLobbyInfo::Pack */
	const FName InfoKey(TEXT("RDINFO"));
	/** SEARCH_LOBBIES in Online/OnlineSessionNames.h: search Steam lobbies, not dedicated servers. */
	const FName LobbySearchKey(TEXT("LOBBYSEARCH"));
	const FLinearColor LobbyCol(0.55f, 0.8f, 1.f);

	/** The rank the saved experience has reached, as the hangar shows it. */
	int32 ProfileRank(const UGameInstance* GI)
	{
		URobotProfileSubsystem* P = GI ? GI->GetSubsystem<URobotProfileSubsystem>() : nullptr;
		const URobotDuelDataSubsystem* DS = GI ? GI->GetSubsystem<URobotDuelDataSubsystem>() : nullptr;
		if (!P) return 0;
		return FRobotLobbyInfo::CleanRank(DS && DS->IsLoaded() ? FRobotRewards::Rank(DS->GetData().Rules.Rewards, P->Profile().Experience) : P->Profile().Rank);
	}
}

// ================================================================== listing (host)

FRobotLobbyInfo URobotOnlineSubsystem::SetupInfo() const
{
	FRobotLobbyInfo I;
	I.bPublic = bPublicLobby;
	I.Version = FRobotLobbyInfo::LocalVersion();
	I.Map = FMath::Clamp(Setup.Map, 0, FRobotLobbyInfo::Maps - 1);
	const bool bWatch = Setup.Mode == ERobotMatchMode::Watch || Setup.Mode == ERobotMatchMode::Team3v3Watch || Setup.Mode == ERobotMatchMode::Team5v5Watch;
	I.bTeam = Setup.Mode != ERobotMatchMode::VsAI && Setup.Mode != ERobotMatchMode::Watch;
	I.bSector = I.Map != 0 && Setup.BattleRule == ERobotBattleRule::SectorControl;
	I.Seats = I.bTeam ? 6 : 2;
	I.Humans = bWatch ? 0 : 1;
	I.HostRank = ProfileRank(GetGameInstance());
	return I;
}

void URobotOnlineSubsystem::WriteLobby(FOnlineSessionSettings& Set, const FRobotLobbyInfo& Info) const
{
	// Steam decides the kind of lobby from these (BuildLobbyType in the engine's OnlineSessionAsyncLobbySteam.cpp):
	// advertised with friends-only presence is a friends-only lobby, which friends and invited people can join
	// and no list shows; advertised without it is a public lobby.
	Set.bShouldAdvertise = true;
	Set.bAllowJoinViaPresence = true;
	Set.bAllowJoinViaPresenceFriendsOnly = !Info.bPublic;
	Set.Set(PublicKey, FString(Info.bPublic ? TEXT("1") : TEXT("0")), EOnlineDataAdvertisementType::ViaOnlineService);
	Set.Set(InfoKey, Info.Pack(), EOnlineDataAdvertisementType::ViaOnlineService);
}

void URobotOnlineSubsystem::Advertise(const FRobotLobbyInfo& Info)
{
	if (!bSteamTransport || (bAdvertised && Info == Advertised)) return;
	// a friends-only lobby is in no list, so its description is not kept fresh: Steam is only told when it turns public
	if (bAdvertised && !Info.bPublic && !Advertised.bPublic) return;
	const double Now = FPlatformTime::Seconds();
	if (Now < NextAdvertAt) return; // Steam limits how often lobby data may change: at most one write every two seconds
	IOnlineSessionPtr S = Sessions();
	FNamedOnlineSession* Named = S.IsValid() ? S->GetNamedSession(NAME_GameSession) : nullptr;
	FOnlineSessionSettings* Live = S.IsValid() ? S->GetSessionSettings(NAME_GameSession) : nullptr;
	if (!Named || !Named->bHosting || !Live) return;
	FOnlineSessionSettings Set = *Live; // the update replaces every setting, so start from what the session has
	WriteLobby(Set, Info);
	NextAdvertAt = Now + 2.;
	if (S->UpdateSession(NAME_GameSession, Set, true)) { Advertised = Info; bAdvertised = true; }
}

// ================================================================== the lobby list

bool URobotOnlineSubsystem::IsSearching() const
{
	return Search.IsValid() && Search->SearchState == EOnlineAsyncTaskState::InProgress;
}

void URobotOnlineSubsystem::FindLobbies()
{
	LastSearchAt = FPlatformTime::Seconds();
	IOnlineSessionPtr S = Sessions();
	if (!S.IsValid() || !HasSteam()) { Lobbies.Reset(); BrowserStatus = TEXT("Steam is not running. The lobby list needs Steam."); return; }
	if (IsSearching()) return;
	Search = MakeShared<FOnlineSessionSearch>();
	Search->bIsLanQuery = false;
	Search->MaxSearchResults = 50;
	Search->QuerySettings.Set(LobbySearchKey, true, EOnlineComparisonOp::Equals);
	Search->QuerySettings.Set(PublicKey, FString(TEXT("1")), EOnlineComparisonOp::Equals);
	BrowserStatus = TEXT("Looking for public lobbies...");
	if (!S->FindSessions(0, Search.ToSharedRef())) { Search.Reset(); BrowserStatus = TEXT("The lobby search could not start. Try again in a moment."); }
}

void URobotOnlineSubsystem::OnFindSessions(bool bOk)
{
	if (!Search.IsValid()) return; // not a search this page started
	Lobbies.Reset();
	for (const FOnlineSessionSearchResult& R : Search->SearchResults)
	{
		FString Packed;
		FRobotLobbyRow Row;
		if (!R.IsValid() || !R.Session.SessionSettings.Get(InfoKey, Packed) || !FRobotLobbyInfo::Unpack(Packed, Row.Info)) continue;
		Row.Info.bPublic = true;
		Row.Host = FRobotLobbyInfo::CleanName(R.Session.OwningUserName);
		Row.Result = R;
		Lobbies.Add(MoveTemp(Row));
	}
	// lobbies you can walk into first, then matches already running, then full ones
	auto Order = [](const FRobotLobbyRow& L) { return L.Info.OpenSeats() == 0 ? 2 : L.Info.bInMatch ? 1 : 0; };
	Lobbies.StableSort([&](const FRobotLobbyRow& A, const FRobotLobbyRow& B) { return Order(A) != Order(B) ? Order(A) < Order(B) : A.Host < B.Host; });
	BrowserStatus = !bOk ? TEXT("The lobby search failed. Check the connection and try again.") : Lobbies.IsEmpty() ? TEXT("No public lobbies right now. Host one and other players can find it here.") : TEXT("");
	Search.Reset();
}

void URobotOnlineSubsystem::JoinLobby(int32 Index)
{
	if (!Lobbies.IsValidIndex(Index)) return;
	const FOnlineSessionSearchResult Found = Lobbies[Index].Result; // a copy: the list may refresh while we join
	JoinFound(Found, TEXT("Joining the lobby..."));
}

// ================================================================== why a match ended

FString URobotOnlineSubsystem::EndText(ERobotSessionEnd Why)
{
	switch (Why)
	{
	case ERobotSessionEnd::HostLeft: return TEXT("The host left, so the match is over. Online matches run on the host's PC and cannot go on without it.");
	case ERobotSessionEnd::Removed: return TEXT("The host removed you from the lobby.");
	default: return FString();
	}
}

void URobotOnlineSubsystem::SessionEnded(APlayerController* PC, ERobotSessionEnd Why)
{
	if (!PC || PC->GetNetMode() != NM_Client || Why == ERobotSessionEnd::None) return;
	Leave(PC); // out of the Steam lobby and back to the single player menu
	Notice = Status = EndText(Why);
	NoticeAt = FPlatformTime::Seconds();
}

void URobotOnlineSubsystem::TellGuests(UWorld* W, ERobotSessionEnd Why)
{
	if (!W) return;
	for (FConstPlayerControllerIterator It = W->GetPlayerControllerIterator(); It; ++It)
	{
		ARobotPlayerController* PC = Cast<ARobotPlayerController>(It->Get());
		if (!PC || PC->IsLocalController()) continue;
		PC->ClientSessionEnded(uint8(Why));
		if (UNetConnection* C = PC->GetNetConnection()) C->FlushNet();
	}
}

void URobotOnlineSubsystem::HostClosing()
{
	// By the time the engine shuts down, the connections are already gone: this is called before the quit instead.
	UWorld* W = GetGameInstance() ? GetGameInstance()->GetWorld() : nullptr;
	if (W && W->GetNetMode() == NM_ListenServer) TellGuests(W, ERobotSessionEnd::HostLeft);
}

void URobotOnlineSubsystem::OnNetFailure(UWorld* World, UNetDriver*, ENetworkFailure::Type Type, const FString& Error)
{
	// A host hears about each guest's broken connection here too. Logout already says who left.
	if (World && World->GetNetMode() == NM_ListenServer) return;
	const double Now = FPlatformTime::Seconds();
	if (!Notice.IsEmpty() && Now - NoticeAt < 5.) return; // the host already said why; the dropped connection adds nothing
	const bool bWasIn = World && World->GetNetMode() == NM_Client && World->GetGameState<ARobotNetGameState>() != nullptr;
	FString Text;
	switch (Type)
	{
	case ENetworkFailure::OutdatedClient:
	case ENetworkFailure::OutdatedServer:
		Text = TEXT("This lobby runs another version of the game. Update the game and try again.");
		break;
	case ENetworkFailure::FailureReceived:
	case ENetworkFailure::PendingConnectionFailure:
		// the host's own words when it turned us away (removed earlier, or the lobby is full)
		Text = Error.IsEmpty() ? FString(TEXT("Could not connect to the host")) : Error;
		break;
	case ENetworkFailure::ConnectionLost:
	case ENetworkFailure::ConnectionTimeout:
		Text = bWasIn ? FString(TEXT("Lost the connection to the host. If the host closed the game, the match is over: online matches run on the host's PC."))
			: FString(TEXT("Could not connect to the host"));
		break;
	default:
		Text = FString::Printf(TEXT("Connection lost: %s"), *Error);
		break;
	}
	Notice = Status = Text;
	NoticeAt = Now;
	// still a member of the host's Steam lobby: leave it, or this PC keeps a place there
	bSteamTransport = false;
	if (IOnlineSessionPtr S = Sessions()) if (S->GetNamedSession(NAME_GameSession)) S->DestroySession(NAME_GameSession);
}

// ================================================================== removed players

void URobotOnlineSubsystem::RememberRemoved(const FString& Id, const FString& Address)
{
	// Both the account and where they connected from. Over Steam the two name the same account; by IP without
	// Steam the id is only as stable as that game's own word, so the address is what holds.
	if (!Id.IsEmpty()) Removed.Add(TEXT("id:") + Id);
	if (!Address.IsEmpty()) Removed.Add(TEXT("ip:") + Address);
}

bool URobotOnlineSubsystem::WasRemoved(const FString& Id, const FString& Address) const
{
	return (!Id.IsEmpty() && Removed.Contains(TEXT("id:") + Id)) || (!Address.IsEmpty() && Removed.Contains(TEXT("ip:") + Address));
}

void ARobotDuelGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
	Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
	if (!ErrorMessage.IsEmpty()) return;
	if (const URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(this))
		if (On->WasRemoved(UniqueId.IsValid() ? UniqueId.ToString() : FString(), Address))
			ErrorMessage = URobotOnlineSubsystem::EndText(ERobotSessionEnd::Removed);
}

void ARobotDuelGameMode::NetRemovePlayer(int32 PlayerId)
{
	if (!IsOnlineHost()) return;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		ARobotPlayerController* PC = Cast<ARobotPlayerController>(It->Get());
		if (!PC || PC->IsLocalController() || !PC->PlayerState || PC->PlayerState->GetPlayerId() != PlayerId) continue;
		const FUniqueNetIdRepl& Id = PC->PlayerState->GetUniqueId();
		if (URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(this)) On->RememberRemoved(Id.IsValid() ? Id.ToString() : FString(), PC->GetPlayerNetworkAddress());
		if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this)) C->Log(FRobotLocale::Source(TEXT("%s was removed by the host"), *PC->PlayerState->GetPlayerName()), LobbyCol);
		PC->ClientSessionEnded(uint8(ERobotSessionEnd::Removed));
		if (UNetConnection* Conn = PC->GetNetConnection()) Conn->FlushNet();
		// Their own game leaves when it hears that. One that does not is cut off a second later (in real time: the
		// match clock may be paused). Either way Logout frees the seat and, in a fight, hands the robot to the AI,
		// exactly as for anyone who drops.
		const TWeakObjectPtr<ARobotPlayerController> Weak(PC);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [Weak](float)
		{
			if (ARobotPlayerController* P = Weak.Get()) if (UNetConnection* C = P->GetNetConnection()) C->Close();
			return false;
		}), 1.f);
		return;
	}
}

// ================================================================== rank and seats

int32 ARobotPlayerController::PilotRank() const
{
	return IsLocalController() ? ProfileRank(GetGameInstance()) : NetRank;
}

void ARobotPlayerController::ServerSetPilotRank_Implementation(int32 Rank)
{
	const int32 Clean = FRobotLobbyInfo::CleanRank(Rank);
	const double Now = FPlatformTime::Seconds();
	if (Clean == NetRank || Now - NetRankAt < 5.) return;
	NetRank = Clean;
	NetRankAt = Now;
	if (ARobotDuelGameMode* G = GetWorld()->GetAuthGameMode<ARobotDuelGameMode>()) if (G->bBalanceTeams) G->BalanceSeats();
}

void ARobotPlayerController::ClientSessionEnded_Implementation(uint8 Why)
{
	if (URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(this))
		On->SessionEnded(this, Why == uint8(ERobotSessionEnd::Removed) ? ERobotSessionEnd::Removed : ERobotSessionEnd::HostLeft);
}

int32 ARobotDuelGameMode::PilotRankOf(const APlayerState* PS) const
{
	const ARobotPlayerController* PC = PS ? Cast<ARobotPlayerController>(PS->GetOwner()) : nullptr;
	return PC ? PC->PilotRank() : 0;
}

void ARobotDuelGameMode::SetBalanceTeams(bool bOn)
{
	bBalanceTeams = bOn;
	if (bOn) BalanceSeats();
}

void ARobotDuelGameMode::SetCockpitOnly(bool bOn)
{
	if (State != ERobotMatchState::Menu) return; // a match keeps the rule it started with
	bCockpitOnly = bOn;
	if (ARobotNetGameState* GS = GetGameState<ARobotNetGameState>()) GS->bCockpitOnly = bOn;
}

void ARobotDuelGameMode::BalanceSeats(const APlayerState* Leaving, bool bStarting)
{
	ARobotNetGameState* GS = GetGameState<ARobotNetGameState>();
	if (!IsOnlineHost() || !GS || GS->Slots.Num() < 2) return;
	// A seat is also how each game finds its own robot (LocalRobotIndex): moving people while robots stand in the
	// arena would hand them someone else's results. So the deal waits for the lobby, or for the next start.
	if (State != ERobotMatchState::Menu && !bStarting) { bSeatsDirty = true; return; }
	bSeatsDirty = false;
	const int32 N = GS->Slots.Num(), PerTeam = N / 2;
	const APlayerController* HostPC = GetWorld()->GetFirstPlayerController();
	const APlayerState* HostPS = HostPC ? HostPC->PlayerState : nullptr;
	// Everyone who wants to fly, in the order they joined (player ids only grow, the host has the lowest),
	// so the same lobby always splits the same way.
	TArray<APlayerState*> People;
	for (APlayerState* PS : GS->PlayerArray)
	{
		if (!IsValid(PS) || PS == Leaving || PS->IsInactive() || PS->IsOnlyASpectator() || !Cast<APlayerController>(PS->GetOwner())) continue;
		if (IsWatchMode() && PS == HostPS) continue; // the host chose to watch
		People.Add(PS);
	}
	People.Sort([](const APlayerState& A, const APlayerState& B) { return A.GetPlayerId() < B.GetPlayerId(); });
	TArray<int32> Ranks;
	for (const APlayerState* PS : People) Ranks.Add(PilotRankOf(PS));
	const TArray<int32> Teams = FRobotLobbyBalance::Split(Ranks, PerTeam);

	const TArray<FRobotNetSlot> Old = GS->Slots;
	TArray<FRobotNetSlot> New;
	New.SetNum(N);
	for (int32 i = 0; i < N; ++i) { New[i].Team = Old[i].Team; New[i].Name = TEXT("AI"); }
	auto SeatIn = [&Old](const APlayerState* PS) { for (int32 i = 0; i < Old.Num(); ++i) if (Old[i].Player == PS) return i; return int32(INDEX_NONE); };
	// first the people already on the right side keep their seat, then the others take that side's free seats
	for (int32 Pass = 0; Pass < 2; ++Pass)
		for (int32 p = 0; p < People.Num(); ++p)
		{
			if (Teams[p] == INDEX_NONE) continue; // more people than seats: this one watches
			APlayerState* PS = People[p];
			const int32 Was = SeatIn(PS);
			const bool bStays = Was != INDEX_NONE && Old[Was].Team == Teams[p];
			if (bStays != (Pass == 0)) continue;
			int32 At = bStays ? Was : INDEX_NONE;
			for (int32 i = 0; At == INDEX_NONE && i < N; ++i) if (!New[i].IsHuman() && New[i].Team == Teams[p]) At = i;
			if (At == INDEX_NONE) continue;
			New[At].Player = PS;
			New[At].Name = PS->GetPlayerName();
			New[At].Preset = Was != INDEX_NONE ? Old[Was].Preset : PS == HostPS ? PlayerPreset : -1;
			New[At].Rank = Ranks[p];
			New[At].StartRank = Was != INDEX_NONE ? Old[Was].StartRank : Ranks[p];
		}
	GS->Slots = MoveTemp(New);
}

void ARobotDuelGameMode::SyncLobbyAdvert()
{
	ARobotNetGameState* GS = GetGameState<ARobotNetGameState>();
	URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(this);
	if (!GS || !On) return;
	GS->bPublicLobby = On->bPublicLobby && On->bSteamTransport;
	GS->bBalanced = bBalanceTeams;
	GS->bCockpitOnly = bCockpitOnly;
	if (bBalanceTeams && bSeatsDirty && State == ERobotMatchState::Menu) BalanceSeats(); // back in the lobby: the deal that waited
	if (!On->bSteamTransport) return;
	FRobotLobbyInfo I;
	I.bPublic = On->bPublicLobby;
	I.Version = FRobotLobbyInfo::LocalVersion();
	I.Map = MapChoice();
	I.bTeam = IsTeamBattle();
	I.bSector = IsSectorControl();
	I.Seats = GS->Slots.Num();
	I.Humans = 0;
	for (const FRobotNetSlot& S : GS->Slots) I.Humans += S.IsHuman() ? 1 : 0;
	const APlayerController* Host = GetWorld()->GetFirstPlayerController();
	I.HostRank = Host ? PilotRankOf(Host->PlayerState) : 0;
	I.bInMatch = State != ERobotMatchState::Menu;
	I.bCockpitOnly = bCockpitOnly;
	On->Advertise(I);
}

// ================================================================== review commands

#if !UE_BUILD_SHIPPING
namespace
{
	/** rd.LobbyPreview [rows]: fill the Play online page's list with sample lobbies (screenshots and layout checks; no Steam needed). 0 clears. */
	void LobbyPreviewCmd(const TArray<FString>& Args, UWorld* W)
	{
		URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(W);
		if (!On) return;
		const int32 Rows = Args.Num() ? FMath::Clamp(FCString::Atoi(*Args[0]), 0, 40) : 6;
		const TCHAR* Names[] = { TEXT("Ironclad Vera"), TEXT("mk2_pilot"), TEXT("\u0421\u0442\u0430\u0440\u044b\u0439 \u041b\u0438\u0441"), TEXT("A very long Steam persona name that goes on"), TEXT("Juno"), TEXT("rustbucket") };
		On->Lobbies.Reset();
		On->bLobbyPreview = Rows > 0;
		On->BrowserStatus.Reset();
		for (int32 i = 0; i < Rows; ++i)
		{
			FRobotLobbyRow Row;
			Row.Info.bPublic = true;
			Row.Info.Version = FRobotLobbyInfo::LocalVersion();
			Row.Info.Map = i % FRobotLobbyInfo::Maps;
			Row.Info.bTeam = i % 3 != 0;
			Row.Info.bSector = Row.Info.Map != 0 && i % 2 == 0;
			Row.Info.Seats = Row.Info.bTeam ? 6 : 2;
			Row.Info.Humans = FMath::Min(Row.Info.Seats, 1 + i % 6);
			Row.Info.HostRank = (i * 3) % 12;
			Row.Info.bInMatch = i % 4 == 3;
			Row.Info.bCockpitOnly = i % 3 == 1;
			Row.Host = FRobotLobbyInfo::CleanName(Names[i % UE_ARRAY_COUNT(Names)]);
			On->Lobbies.Add(MoveTemp(Row));
		}
	}
	FAutoConsoleCommandWithWorldAndArgs LobbyPreviewCommand(TEXT("rd.LobbyPreview"), TEXT("Fill the public lobby list with [rows] sample lobbies for review (0 clears)."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&LobbyPreviewCmd));

	/** rd.LobbyNotice <0 host left|1 removed|2 clear>: show the message a guest sees when an online match ends. */
	void LobbyNoticeCmd(const TArray<FString>& Args, UWorld* W)
	{
		URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(W);
		if (!On) return;
		const int32 Which = Args.Num() ? FCString::Atoi(*Args[0]) : 0;
		On->Notice = Which == 2 ? FString() : URobotOnlineSubsystem::EndText(Which == 1 ? ERobotSessionEnd::Removed : ERobotSessionEnd::HostLeft);
	}
	FAutoConsoleCommandWithWorldAndArgs LobbyNoticeCommand(TEXT("rd.LobbyNotice"), TEXT("Show the online notice: 0 the host left, 1 removed by the host, 2 clear."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&LobbyNoticeCmd));

	/** rd.LobbyBalance <0|1>: host only, turn seating by rank off or on (the lobby tab's switch). */
	void LobbyBalanceCmd(const TArray<FString>& Args, UWorld* W)
	{
		if (ARobotDuelGameMode* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr) if (G->IsOnlineHost()) G->SetBalanceTeams(!Args.Num() || FCString::Atoi(*Args[0]) != 0);
	}
	/** rd.LobbyCockpit <0|1>: host only, in the lobby: lock every pilot into the cockpit view (the lobby tab's switch). */
	void LobbyCockpitCmd(const TArray<FString>& Args, UWorld* W)
	{
		if (ARobotDuelGameMode* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr) if (G->IsOnlineHost()) G->SetCockpitOnly(!Args.Num() || FCString::Atoi(*Args[0]) != 0);
	}
	FAutoConsoleCommandWithWorldAndArgs LobbyCockpitCommand(TEXT("rd.LobbyCockpit"), TEXT("Host, in the lobby: cockpit view only for everyone, 0 off or 1 on."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&LobbyCockpitCmd));
	FAutoConsoleCommandWithWorldAndArgs LobbyBalanceCommand(TEXT("rd.LobbyBalance"), TEXT("Host: seat people by rank, 0 off or 1 on."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&LobbyBalanceCmd));
}
#endif
