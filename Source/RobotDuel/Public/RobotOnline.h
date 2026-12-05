// Online play with friends: hosting, joining, the lobby and the replicated match state.
//
//   Host       the main menu's Online panel: "Host on Steam" (friends join through a Steam invite or your Steam
//              profile) or "Host by IP" (friends type your address; UDP port 7777 must reach your PC).
//              Either way your game becomes a listen server: you play on it, it runs every robot and the AI.
//   Lobby      duel = 2 slots (blue, red), 3 vs 3 = 6 slots (three a side). Every slot is a person or an AI.
//              A friend who joins takes a free AI slot; anyone can click another AI slot to move there, so two
//              people can share a team against AI, or play on opposite teams, in any mix. The host picks the mode,
//              the AI skill and the gear; each person picks their own robot. Empty slots are flown by the AI.
//   Leaving    a friend who drops mid-match hands their robot to the AI; the slot is free again in the lobby.
//   Public     a Steam host can list the lobby for everyone (RobotLobby.h, RobotOnlineLobby.cpp): the Play online
//              page shows the public lobbies with map, mode, open seats and the host's rank. In a public lobby
//              the host's game seats people by rank, and the host can remove a player. When the host leaves,
//              every guest is told so in plain words: the match cannot go on without the host's PC.
// Arena elimination and all large-map war modes share the same human/AI slots.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameStateBase.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Interfaces/OnlineSessionInterface.h"
#include "OnlineSessionSettings.h"
#include "Engine/EngineBaseTypes.h"
#include "RobotDuelGameMode.h"
#include "RobotLobby.h"
#include "RobotWeather.h"
#include "RobotOnline.generated.h"

class ARobotArena;
class ACameraActor;
class APlayerState;
class ARobotPawn;
class UPackageMap;
class UNetDriver;

USTRUCT()
struct FRobotNetPurchase
{
	GENERATED_BODY()
	UPROPERTY() FString Text;
	UPROPERTY() FString IconId;
	UPROPERTY() bool bModule = false;
	UPROPERTY() float Age = 0.f;
};

/** A display snapshot. Only the server owns and changes the actual wallet. */
USTRUCT()
struct FRobotNetEconomy
{
	GENERATED_BODY()
	UPROPERTY() FRobotLoadout Lo;
	UPROPERTY() TMap<FString,int32> Mk;
	UPROPERTY() TMap<FString,int32> Salv;
	UPROPERTY() TMap<FString,int32> Wl;
	UPROPERTY() TMap<FString,int32> Pmk;
	UPROPERTY() float Credits = 0.f;
	/** match total, for each person's own pilot experience */
	UPROPERTY() float Earned = 0.f;
	UPROPERTY() float Rate = 0.f;
	UPROPERTY() float RespawnAt = -1.f;
	UPROPERTY() float BoostUntil = -1.f;
	UPROPERTY() float GraceUntil = -1.f;
	UPROPERTY() int32 Kills = 0;
	UPROPERTY() int32 Hired = 0;
	UPROPERTY() TArray<FRobotNetPurchase> Purchases;
	bool NetSerialize(FArchive& Ar, UPackageMap* PackageMap, bool& bSuccess);
};
template<> struct TStructOpsTypeTraits<FRobotNetEconomy> : TStructOpsTypeTraitsBase2<FRobotNetEconomy> { enum { WithNetSerializer = true }; };

USTRUCT()
struct FRobotNetWarOffer
{
	GENERATED_BODY()
	UPROPERTY() FString Name;
	UPROPERTY() FString Tier;
	UPROPERTY() FRobotLoadout Lo;
	UPROPERTY() int32 Price = 0;
	bool NetSerialize(FArchive& Ar, UPackageMap* PackageMap, bool& bSuccess);
};
template<> struct TStructOpsTypeTraits<FRobotNetWarOffer> : TStructOpsTypeTraitsBase2<FRobotNetWarOffer> { enum { WithNetSerializer = true }; };

USTRUCT()
struct FRobotNetPickup
{
	GENERATED_BODY()
	UPROPERTY() FVector Pos = FVector::ZeroVector;
	UPROPERTY() TArray<FString> Keys;
	UPROPERTY() float T = 0.f;
	UPROPERTY() float Value = 0.f;
	UPROPERTY() bool bField = false;
	UPROPERTY() bool bLanded = false;
};

/** One place in an online match. */
USTRUCT()
struct ROBOTDUEL_API FRobotNetSlot
{
	GENERATED_BODY()
	UPROPERTY() int8 Team = 0;
	/** null = the AI flies this robot */
	UPROPERTY() TObjectPtr<APlayerState> Player;
	UPROPERTY() FString Name;
	/** robot preset; -1 = random */
	UPROPERTY() int32 Preset = -1;
	/** The person's pilot rank as their own game reported it (-1 for the AI). Shown in the lobby and used to
	 *  split teams; it is not checked and never changes a robot. */
	UPROPERTY() int32 Rank = -1;
	/** Rank as it stood until the match ended: the results table shows a promotion arrow when Rank has gone past it. */
	UPROPERTY() int32 StartRank = -1;
	/** The name of the person's garage robot (RobotGarage.h) as their own game sent it; empty for a preset. Shown only. */
	UPROPERTY() FString Robot;
	bool IsHuman() const { return Player != nullptr; }
};

/** The match as every client sees it (the host's game mode fills it in). */
USTRUCT()
struct FRobotControlSnapshot
{
	GENERATED_BODY()
	UPROPERTY() TArray<FWarZone> Zones;
	UPROPERTY() TArray<float> Progress;
	UPROPERTY() TArray<int32> Owner;
	UPROPERTY() TArray<FIntPoint> Occupancy;
	UPROPERTY() float Blue=400.f;
	UPROPERTY() float Red=400.f;
	UPROPERTY() bool bOvertime=false;
};

UCLASS()
class ROBOTDUEL_API ARobotNetGameState : public AGameStateBase
{
	GENERATED_BODY()
public:
	ARobotNetGameState();
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	virtual void Tick(float Dt) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	UPROPERTY(Replicated) TArray<FRobotNetSlot> Slots;
	UPROPERTY(Replicated) ERobotMatchState MatchState = ERobotMatchState::Menu;
	UPROPERTY(Replicated) bool bTeamMode = false;
	UPROPERTY(Replicated) int32 MapChoice = 0;
	UPROPERTY(Replicated) bool bSceneReady = false;
	UPROPERTY(Replicated) int32 WarRounds = 0;
	UPROPERTY(Replicated) ERobotBattleRule BattleRule=ERobotBattleRule::Elimination;
	UPROPERTY(Replicated) FRobotControlSnapshot Control;
	/** Frostpeak Pass: the storm's schedule, phase clock, wind and snow cover (ARobotWeather; the server writes it). */
	UPROPERTY(Replicated) FRobotWeatherNet Weather;
	/** Stable, interleaved blue/red economy indices; excludes old wrecks. */
	UPROPERTY(Replicated) TArray<TObjectPtr<ARobotPawn>> Combatants;
	UPROPERTY(Replicated) TArray<FRobotNetEconomy> Economies;
	UPROPERTY(Replicated) TArray<FRobotNetWarOffer> WarOffers;
	UPROPERTY(Replicated) float WarTime = 0.f;
	UPROPERTY(Replicated) bool bWarOver = false;
	UPROPERTY(Replicated) TArray<uint8> BreakStages;
	UPROPERTY(Replicated) TArray<uint8> CollapsedHouses;
	UPROPERTY(Replicated) TArray<FRobotNetPickup> Pickups;
	UPROPERTY(Replicated) TArray<FRobotNetPickup> SupplyDrops;
	UPROPERTY(Replicated) float Countdown = 0.f;
	UPROPERTY(Replicated) float MatchTime = 0.f;
	UPROPERTY(Replicated) int32 WinningTeam = INDEX_NONE;
	UPROPERTY(Replicated) FString EndReason;
	UPROPERTY(Replicated) FString Skill;
	UPROPERTY(Replicated) FString GearLabel;
	/** a perk choice is open on the host: clients wait (they get a random perk) */
	UPROPERTY(Replicated) bool bWaitingForPerk = false;
	/** The lobby is in the public list / the host's game deals the seats by rank (people cannot pick a side). */
	UPROPERTY(Replicated) bool bPublicLobby = false;
	UPROPERTY(Replicated) bool bBalanced = false;
	/** The host locked every pilot into the cockpit view for this lobby's matches (FRobotCockpit::Forced). */
	UPROPERTY(Replicated) bool bCockpitOnly = false;
	/** Host-authoritative locomotion percentage, including late joiners; never a client's saved preference. */
	UPROPERTY(ReplicatedUsing=OnRep_MovementPace) float MovementPacePercent = 85.f;
	UFUNCTION() void OnRep_MovementPace();

	static ARobotNetGameState* Get(const UObject* WorldContext);
	/** The slot this player state sits in, or INDEX_NONE. */
	int32 SlotOf(const APlayerState* PS) const;
	/** Robots in the world (replicated pawns), blue first. */
	TArray<ARobotPawn*> Robots() const;
	int32 RobotIndexForSlot(int32 Slot) const { return bTeamMode ? (Slot % 3) * 2 + (Slot / 3) : Slot; }
	ARobotDuelGameMode* Presentation() const { return ClientView; }

private:
	// ---- client side ----
	void ClientTick(float Dt);
	void OnClientState(ERobotMatchState From, ERobotMatchState To);
	UPROPERTY() TObjectPtr<ARobotArena> ClientArena;
	UPROPERTY() TObjectPtr<ACameraActor> ClientCam;
	UPROPERTY() TObjectPtr<ARobotDuelGameMode> ClientView;
	int32 ClientMap = -1;
	UPROPERTY() TArray<TObjectPtr<UObject>> ArtRefs;
	ERobotMatchState SeenState = ERobotMatchState::Menu;
	bool bClientSetup = false;
	/** Pilot experience: this person had a robot in the fight, and how long the result has been on screen. */
	bool bClientFought = false;
	float ClientOverFor = 0.f;
	float Orbit = 0.f;
	TWeakObjectPtr<AActor> LastView;
};

/** What the host had chosen in the menu, carried over the reload into the listen server. */
struct FRobotHostSetup
{
	bool bSet = false;
	ERobotMatchMode Mode = ERobotMatchMode::VsAI;
	int32 PlayerPreset = 1, EnemyPreset = -1, BlueGear = 0, RedGear = 0, BlueFusion = 1, RedFusion = 1;
	/** The host's garage robot (RobotGarage.h): its id only; the host's own game reads the rest from its profile. */
	FString PlayerGarage;
	FString Difficulty = TEXT("normal"), BlueDifficulty = TEXT("normal");
	int32 Map = 0, Rounds = 0;
	ERobotBattleRule BattleRule=ERobotBattleRule::SectorControl;
};

/** Why an online match ended for a guest. The host says it just before the connection closes. */
enum class ERobotSessionEnd : uint8 { None, HostLeft, Removed };

/** One public lobby in the list. */
struct FRobotLobbyRow
{
	FRobotLobbyInfo Info;
	FString Host;
	FOnlineSessionSearchResult Result;
};

/** Hosting and joining (Steam sessions with invites, or a plain IP address). Lives as long as the game. */
UCLASS()
class ROBOTDUEL_API URobotOnlineSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	static URobotOnlineSubsystem* Get(const UObject* WorldContext);

	/** Steam is running and signed in (else only IP play works). */
	bool HasSteam() const;
	/** Host a match: bSteam = a Steam session friends can join by invite; otherwise a listen server on port 7777. */
	void Host(ARobotDuelGameMode* G, bool bSteam);
	/** Join a host by address ("1.2.3.4" or "1.2.3.4:7777"). */
	void JoinIP(APlayerController* PC, const FString& Address);
	/** Open the Steam overlay's invite list (host). */
	void ShowInvite();
	/** Leave the online match (host: ends it for everyone) and go back to the single player menu. */
	void Leave(APlayerController* PC);

	/** Address typed into the Join box. */
	FString JoinAddress;
	/** One line for the menu: what the online side is doing / what went wrong. */
	FString Status;
	bool bSteamTransport = false;
	/** The menu choices the host made, re-applied after the listen server loads. */
	FRobotHostSetup Setup;
	/** This PC's local IPv4 addresses (for "tell your friend this address"). */
	FString LocalAddresses() const;

	// ---- public lobbies (RobotOnlineLobby.cpp) ----
	/** The host's choice: listed for everyone on Steam, or friends and invited people only. Friends-only until
	 *  the host says otherwise; it can be switched while the lobby is open. Hosting by IP is never listed. */
	bool bPublicLobby = false;
	void SetPublicLobby(bool bPublic) { bPublicLobby = bPublic; }
	/** Host: keep the Steam lobby's listing in step with the match (called often; writes only on a change). */
	void Advertise(const FRobotLobbyInfo& Info);
	/** Ask Steam for the public lobbies. The answer fills Lobbies. */
	void FindLobbies();
	bool IsSearching() const;
	/** Join row Index of Lobbies. */
	void JoinLobby(int32 Index);
	TArray<FRobotLobbyRow> Lobbies;
	/** What the list is doing, or why it is empty. */
	FString BrowserStatus;
	/** FPlatformTime::Seconds of the last search, for the page's own refresh. */
	double LastSearchAt = -1000.;
	/** Review only (rd.LobbyPreview): Lobbies holds sample rows, so the page draws them and does not search. */
	bool bLobbyPreview = false;
	/** A message the menu shows over every page until the person closes it (the host left, you were removed). */
	FString Notice;
	/** Guest: the host said why the match is ending. Leaves the match and puts the reason on the menu. */
	void SessionEnded(APlayerController* PC, ERobotSessionEnd Why);
	static FString EndText(ERobotSessionEnd Why);
	/** Host: the game is about to quit from its menu. The guests are told why their match ends before it does. */
	void HostClosing();
	/** Host: a removed person stays out until hosting stops. Id = their account id, Address = where they connected from. */
	void RememberRemoved(const FString& Id, const FString& Address);
	bool WasRemoved(const FString& Id, const FString& Address) const;

private:
	void OnCreateSession(FName Name, bool bOk);
	void OnJoinSession(FName Name, EOnJoinSessionCompleteResult::Type Result);
	void OnInviteAccepted(bool bOk, int32 ControllerId, FUniqueNetIdPtr UserId, const FOnlineSessionSearchResult& Invite);
	void OnDestroySession(FName Name, bool bOk);
	void OnFindSessions(bool bOk);
	void OnNetFailure(UWorld* World, UNetDriver* Driver, ENetworkFailure::Type Type, const FString& Error);
	/** Join a session found by an invite or in the list, leaving the current one first. */
	void JoinFound(const FOnlineSessionSearchResult& Found, const FString& Text);
	/** The lobby's public flag and packed description, written into session settings. */
	void WriteLobby(FOnlineSessionSettings& Set, const FRobotLobbyInfo& Info) const;
	/** What the lobby is before its listen server has loaded: the menu choices carried in Setup. */
	FRobotLobbyInfo SetupInfo() const;
	/** Host: tell every guest why the match is ending, and push that out before the connection closes. */
	void TellGuests(UWorld* W, ERobotSessionEnd Why);
	void FinishLeave();
	void OpenListen();
	IOnlineSessionPtr Sessions() const;
	FDelegateHandle CreateH, JoinH, InviteH, DestroyH, FindH;
	bool bPendingSteamHost = false;
	FString PendingJoinAfterDestroy;
	TSharedPtr<FOnlineSessionSearchResult> PendingInvite;
	FString PendingJoinText;
	TSharedPtr<FOnlineSessionSearch> Search;
	FRobotLobbyInfo Advertised;
	bool bAdvertised = false;
	double NextAdvertAt = 0.;
	double NoticeAt = -1000.;
	TSet<FString> Removed;
	/** Host: the guests were told and the lobby closes in a moment. */
	bool bLeaving = false;
};
