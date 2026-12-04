// Match flow: main menu (mode, both robots, AI skill) with the two robots on show, then countdown, fight,
// results, rematch or back to the menu. The menu is drawn by ARobotDuelHUD and driven by ARobotPlayerController;
// the same choices can be set in World Settings / a Blueprint child, or with console commands
// (RdPlayer 3, RdEnemy 5, RdDifficulty hard, RdWatch, RdDuel, RdWar, RdArena, RdRestart, RdMenu).
// In AI vs AI the camera is a spectator camera that frames both robots (keys 1 / 2 follow one robot, 3 = overview).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "RobotDuelTypes.h"
#include "RobotDuelData.h"
#include "RobotRewards.h"
#include "RobotGarage.h"
#include "RobotDuelGameMode.generated.h"

class ARobotPawn;
class ARobotArena;
class ARobotAIController;
class ARobotWar;
class UStaticMesh;
class UMaterialInterface;
class ACameraActor;

UENUM(BlueprintType)
enum class ERobotMatchState : uint8 { Menu, Countdown, Fight, Over };

/** Rows of the main menu, top to bottom (keyboard focus). */
UENUM(BlueprintType)
enum class ERobotMenuRow : uint8 { Mode, Map, Objective, Rounds, BlueRobot, RedRobot, BlueGear, RedGear, BlueFusion, RedFusion, BlueSkill, RedSkill, Start };

/** Spectator camera in AI vs AI. */
UENUM(BlueprintType)
enum class ERobotBattleRule : uint8 { Elimination, SectorControl };

UENUM(BlueprintType)
enum class ERobotWatchCam : uint8 { Overview, FollowBlue, FollowRed, Free, FollowRobot };

UENUM(BlueprintType)
enum class ERobotMatchMode : uint8
{
	/** You against the AI. */
	VsAI,
	/** Watch two AI robots fight. */
	Watch,
	/** One human and two allied AI against three enemy AI; arena elimination. */
	Team3v3,
	/** Spectate six independent AI pilots, three on each team. */
	Team3v3Watch,
	/** One human and four allied AI against five enemy AI (single player). */
	Team5v5,
	/** Spectate ten independent AI pilots, five on each team. */
	Team5v5Watch
};

/** A perk pick on screen for the player: 1 of 3 random modules (battle start, or a war perk round). */
USTRUCT()
struct FRobotPerkPick
{
	GENERATED_BODY()
	UPROPERTY() bool bOpen = false;
	/** Salvage war round: the fight goes on while you choose; skipping pays credits instead of pilot health. */
	UPROPERTY() bool bWar = false;
	UPROPERTY() int32 Mk = 2;
	UPROPERTY() float T = 0.f;
	UPROPERTY() float Time = 5.f;
	UPROPERTY() TArray<FString> Ids;
	UPROPERTY() int32 Picked = -1;
};

UCLASS()
class ROBOTDUEL_API ARobotDuelGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	ARobotDuelGameMode();
	virtual void PreInitializeComponents() override;
	/** Local read-only match view for the shared HUD; never registered as the world's game mode. */
	bool bClientPresentation = false;
	static ARobotDuelGameMode* View(const UObject* Context);
	void TickPresentation(float Dt);
	ARobotPawn* LocalRobot() const;
	int32 LocalRobotIndex() const;
	virtual void StartPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	/** Index into DATA.presets for your robot (0 Skirmisher, 1 Line holder, 2 Siege tank, 3 Duelist, 4 Sniper, 5 Firestarter, 6 Inferno, 7 Bastion, 8 Panther, 9 Stalker, 10 Fortress, 11 Storm). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") int32 PlayerPreset = 1;
	/** The garage robot the local player flies (RobotGarage.h): its id, or empty for a plain preset. It is built on
	 *  PlayerPreset and fights with exactly that preset's numbers; only its name and look are its own. The game mode
	 *  never reads the profile: it knows the garage only through GaragePicks, which the garage copies in. */
	FString PlayerGarage;
	/** The local player's garage robots the menu can offer (FRobotGarage::Offer fills it; offline and host only). */
	TArray<FRobotGaragePick> GaragePicks;
	/** The garage robot chosen for the match, while its preset is the one chosen; else null. */
	const FRobotGaragePick* PlayerGaragePick() const;
	/** Choose the local player's robot: a preset (-1 = random), or a garage robot on its preset. Puts it on show. */
	void PickPlayerRobot(int32 Preset, const FString& Garage = FString());
	/** Step through the robot choices: the garage robots, Random, then every preset. */
	void StepPlayerRobot(int32 Dir);
	/** Index into DATA.presets for the opponent. -1 = random. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") int32 EnemyPreset = -1;
	/** easy, normal or hard: the enemy AI (and the red AI when watching) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") FString Difficulty = TEXT("normal");
	/** Skill of the blue AI when watching AI vs AI. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") FString BlueDifficulty = TEXT("normal");
	/** Duel gear level of each side (menu rows "Your gear" / "Enemy gear"): 0 = Common +0 ... 9 = Legendary +5.
	 *  Every gun, frame part and armour kit gets that grade and level, modules get MK1-MK3. Stands in for the
	 *  prototype's garage until it is ported. The Salvage war ignores it: there you upgrade by salvage and shop. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") int32 BlueGear = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") int32 RedGear = 0;
	static constexpr int32 GearSteps = 10;
	FItemState GearItem(int32 Step) const;
	FString GearName(int32 Step) const;
	FString GearInfo(int32 Step) const;
	FLinearColor GearColor(int32 Step) const;
	/** Duel weapon fusion per side: 0 = off, 1 = auto (the best recipe for the robot's hand guns), 2+ = recipe N-2 forced on both hands. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") int32 BlueFusion = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") int32 RedFusion = 1;
	int32 FusionSteps() const;
	/** The recipe a side's setting picks for this loadout, or nullptr (never in the Salvage war, which fuses in the shop). */
	const FFusionRecipe* PickFusion(const FRobotLoadout& Lo, int32 Team) const;
	/** The loadout with both hand guns rebuilt into the fused pair, if the side's setting picks one. */
	FRobotLoadout Fused(const FRobotLoadout& Lo, int32 Team) const;
	FString FusionName(int32 Team) const;
	FString FusionInfo(int32 Team) const;
	FLinearColor FusionColor(int32 Team) const;
	/** Start in the main menu (off = jump straight into a match, as before). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") bool bStartInMenu = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") ERobotMatchMode Mode = ERobotMatchMode::VsAI;
	/** Play a Salvage war on the large map instead of a duel in the small arena (works with both modes). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") bool bLargeMap = false;
	/** With bLargeMap: fight the Salvage war in the sunny city park instead of the salvage yard. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") bool bCityMap = false;
	/** The war map in play: the city park or the salvage yard. */
	const FMapDef& WarMapDef() const;
	/** The layout the duel arena (map 0) is built with: "" or "classic" = DATA.arena, else an id of DATA.arenaLayouts
	 *  (RobotArenaLayout.h). Set by test duels and bot runs; online always plays the classic arena. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") FString ArenaLayout;
	/** The duel arena as it is built now: DATA.arena, or the chosen layout offline. */
	const FMapDef& ArenaDef() const;
	/** The map in play: the war map on the large maps, else the arena layout. */
	const FMapDef& MapDefInPlay() const { return bLargeMap ? WarMapDef() : ArenaDef(); }
	/** Map card index: 0 arena duel, 1 Salvage war, 2 city park war. */
	/** The village map (from the satellite picture) instead of the salvage yard. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") bool bVillageMap = false;
	/** Frostpeak Pass: the big winter mountain map with control points and changing weather (RobotWinter.cpp). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") bool bWinterMap = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") bool bDesertMap = false;
	/** Coral Cove: the tropical lagoon and beach map with control points and passing squalls (RobotTropical.cpp). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") bool bTropicalMap = false;
	/** MARS 2230: the crater mining station under the mass driver, with dust fronts (RobotMars.cpp). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") bool bMarsMap = false;
	int32 MapChoice() const { return !bLargeMap ? 0 : bMarsMap ? 7 : bTropicalMap ? 6 : bDesertMap ? 5 : bWinterMap ? 4 : bVillageMap ? 3 : bCityMap ? 2 : 1; }
	void SetMapChoice(int32 Choice);
	static constexpr int32 MapChoices = 8;
	/** Salvage war rounds: kills needed to win (0 = the data file's KillTarget). The time limit scales with it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") int32 WarRounds = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") ERobotBattleRule BattleRule = ERobotBattleRule::SectorControl;
	bool IsSectorControl() const { return bLargeMap && BattleRule == ERobotBattleRule::SectorControl; }
	/** Sector Control beacons on the chosen map: the map's own count (FMapDef::SectorPoints), else 5 for 5v5 and 3 otherwise. */
	int32 SectorPointCount() const;
	/** Use these instead of presets when set (e.g. from a garage UI). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") bool bUseCustomLoadouts = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") FRobotLoadout PlayerLoadout;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") FRobotLoadout EnemyLoadout;

	UFUNCTION(BlueprintCallable, Category = "Robot Duel") void StartMatch();
	/** Back to the main menu (arena with both chosen robots on show). */
	UFUNCTION(BlueprintCallable, Category = "Robot Duel") void EnterMenu();
	/** Simulation clock only: inspection cameras and controls use real time. */
	UPROPERTY(BlueprintReadOnly, Category = "Robot Duel|Speed") float SimulationSpeed = 1.f;
	static TConstArrayView<float> SimulationSpeeds();
	UFUNCTION(BlueprintCallable, Category = "Robot Duel|Speed") void SetSimulationSpeed(float Multiplier);
	UFUNCTION(BlueprintCallable, Category = "Robot Duel|Speed") void ToggleSimulationPause();
	UFUNCTION(BlueprintPure, Category = "Robot Duel|Speed") bool IsSimulationPaused() const;
	void StepSimulationSpeed(int32 Direction);
	void ResetSimulationClock(bool bUseSelectedSpeed);

	// ---- menu ----
	/** Change a menu row by Dir steps (mode, robots, AI skill), wrapping round. */
	void MenuStep(ERobotMenuRow Row, int32 Dir);
	void SetMode(ERobotMatchMode NewMode);
	bool IsTeamBattle() const { return Mode == ERobotMatchMode::Team3v3 || Mode == ERobotMatchMode::Team3v3Watch || Mode == ERobotMatchMode::Team5v5 || Mode == ERobotMatchMode::Team5v5Watch; }
	bool IsWatchMode() const { return Mode == ERobotMatchMode::Watch || Mode == ERobotMatchMode::Team3v3Watch || Mode == ERobotMatchMode::Team5v5Watch; }
	bool IsBigTeams() const { return Mode == ERobotMatchMode::Team5v5 || Mode == ERobotMatchMode::Team5v5Watch; }
	/** Robots per team: 1 in a duel, 3 or 5 in a team battle. */
	int32 TeamSize() const { return IsBigTeams() ? 5 : IsTeamBattle() ? 3 : 1; }
	bool IsPlayerSpectating() const;
	int32 AliveOnTeam(int32 Team) const;
	ARobotPawn* TeamRobot(int32 Team) const;
	void SetLargeMap(bool bLarge);
	FString MapName(int32 Choice) const;
	/** Kills to win a Salvage war and its time limit in seconds, after the rounds selector. */
	int32 WarKillTarget() const;
	float WarTimeLimit() const;
	/** Short line under the map name: its size. */
	FString MapInfo(int32 Choice) const;
	/** Display names. */
	FString ModeName(ERobotMatchMode M) const;
	FString SkillName(const FString& Level) const;
	/** "Random" or the preset name. */
	FString PresetLabel(int32 Index) const;
	UPROPERTY(BlueprintReadWrite, Category = "Robot Duel") ERobotMenuRow MenuFocus = ERobotMenuRow::Start;
	/** How many times the menu was entered: the first entry opens the home screen, later ones the match setup. */
	int32 MenuEntries = 0;
	/** The side whose preview robot the menu camera frames (0 blue / you, 1 red / enemy). Follows the row being changed. */
	int32 MenuShowTeam = 0;
	/** Where the framed robot sits on screen, as a fraction of the width right of centre (the menu draws round it). */
	float MenuCamShift = 0.1f;
	/** Menu camera frames the whole map instead of a robot (map thumbnails). */
	bool bMenuMapOverview = false;
	/** Menu: dress the blue robot on show in the local player's cosmetics (RobotLook.cpp). Call after they change. */
	void RefreshPreviewLook();
	/** The presets actually on show / in the fight (random choices rolled). */
	int32 ShownA = 0, ShownB = 0;

	// ---- spectator camera (menu backdrop and AI vs AI) ----
	UPROPERTY(BlueprintReadWrite, Category = "Robot Duel") ERobotWatchCam WatchCam = ERobotWatchCam::Overview;
	float WatchYaw = 30.f;
	float WatchZoom = 1.f;
	void SetWatchCam(ERobotWatchCam Cam);
	void CycleInspectionRobot(int32 Direction);
	ARobotPawn* ViewedRobot() const;
	/** Spectators: watch the followed robot from inside its cabin (key 5 or the Cabin button; RobotCockpit.h). The
	 *  choice stays while you move to another robot (1, 2, N, V) and ends with the overview or the free camera. */
	bool bWatchCockpit = false;
	void ToggleWatchCockpit();
	/** The robot whose cabin the local spectator's picture comes from right now, or null (a pilot in the fight sees
	 *  their own robot; the menu, the results and the outside cameras see none). */
	ARobotPawn* WatchedCabin() const;
	ACameraActor* FreeInspectionCamera() const { return FreeCam; }
	FString InspectionCameraLabel() const;
	UFUNCTION(BlueprintCallable, Category = "Robot Duel") void EndMatch(ARobotPawn* Loser, const FString& Reason);

	UPROPERTY(BlueprintReadOnly, Category = "Robot Duel") ERobotMatchState State = ERobotMatchState::Menu;
	UPROPERTY(BlueprintReadOnly, Category = "Robot Duel") float Countdown = 3.f;
	UPROPERTY(BlueprintReadOnly, Category = "Robot Duel") TArray<TObjectPtr<ARobotPawn>> Robots;
	UPROPERTY(BlueprintReadOnly, Category = "Robot Duel") TObjectPtr<ARobotPawn> Winner;
	UPROPERTY(BlueprintReadOnly, Category = "Robot Duel") int32 WinningTeam = INDEX_NONE;
	UPROPERTY(BlueprintReadOnly, Category = "Robot Duel") FString EndReason;
	/** Pilot experience this match paid the local player (RobotRewards.h). */
	UPROPERTY(BlueprintReadOnly, Category = "Robot Duel") int32 Reward = 0;
	/** The local player's experience and rank for the results screen; not valid in watch mode, training or scripted runs. */
	FRobotMatchSummary Summary;
	/** Add the finished match to the local player's own profile, once. Host, offline and client views all call this for themselves. */
	void AwardLocalPlayer();
	/** Later tasks (codex, mastery) add to the profile and the summary here. */
	static FRobotMatchRewardHook OnLocalReward;
	// ---- contracts against bots (RobotContracts.h) ----
	/** The contract ladder rung being fought (an index into contracts.ladder), or INDEX_NONE for an ordinary match. */
	int32 ContractRung = INDEX_NONE;
	/** Set up and start a rung from the menu: its map, rules, team size, bot skill and enemy gear; the person's robot
	 *  stays on basic gear. Offline only. The menu's own setup is put back by EnterMenu. */
	bool StartContract(int32 Rung, bool bIgnoreLock = false);
	void EndContract();
	/** The running match still has the rung's settings (console commands did not change them). */
	bool ContractIntact() const;
	/** The menu should open on the contracts page: the last match was a contract. Cleared by the HUD. */
	bool bMenuOpenContracts = false;
	// ---- bot campaign (RobotCampaign.h, RobotCampaign.cpp) ----
	/** The campaign fight being fought (an index into its campaign's fights), or INDEX_NONE. */
	int32 CampaignFight = INDEX_NONE;
	/** Set up and start the open run's next fight from the menu. Offline only. EnterMenu puts the menu's setup back. */
	bool StartCampaignFight();
	/** EnterMenu: put the menu's setup back, and count a campaign fight that did not reach its end as lost. */
	void EndCampaign();
	/** The running match still has the campaign fight's settings (console commands did not change them). */
	bool CampaignIntact() const;
	/** In a campaign fight, leaving for the menu loses the fight: true on the second ask within a few seconds, or
	 *  whenever no campaign fight is under way. */
	bool AskLeaveCampaign();
	/** StartMatch hooks: before the war begins (carried economy, the bots' gear) and once its robots exist (damage). */
	void CampaignBeforeWar();
	void CampaignAfterWar();
	/** EndMatch hook: what the war left the robot goes back to the run; a loss ends the run. */
	void FinishCampaignFight();
	/** StartCampaignFight is starting the match (StartMatch would otherwise send a campaign fight back to the menu). */
	bool bCampaignBoarding = false;
	/** The menu should open on the campaign page: the last match was a campaign fight. Cleared by the HUD. */
	bool bMenuOpenCampaign = false;
	/** What the last run's end paid, for the campaign page (English; translated when drawn). */
	TArray<FString> CampaignNotice;
	double CampaignLeaveAsk = -100.;
	UPROPERTY(BlueprintReadOnly, Category = "Robot Duel") float MatchTime = 0.f;
	/** The Salvage war rules while a match runs on the large map (null in the arena). */
	UPROPERTY(BlueprintReadOnly, Category = "Robot Duel") TObjectPtr<ARobotWar> War;

	FString PresetName(int32 Index) const;

	// ---- test duels (RobotTestDuel.cpp, docs/TACTICS.md) ----
	/** A test duel is running: core kit robots (DATA.kitPresets) on an arena layout, no perks, fusion or gear steps,
	 *  nothing paid and the profile left alone. Offline only. Rematch keeps it; the menu ends it. */
	bool bTestDuel = false;
	/** The menu's choices for the next test duel (Workshop page): layout, kit robot per side (indexes into
	 *  DATA.kitPresets) and the bot level. */
	FString TestLayout = TEXT("proving");
	int32 TestBlueKit = 0, TestRedKit = 1;
	FString TestSkill = TEXT("normal");
	/** The kit robots of the test duel in play, INDEX_NONE outside one. */
	int32 TestKitInPlay[2] = { INDEX_NONE, INDEX_NONE };
	/** Start a test duel from the menu on map 0 with this layout, these kit robots and this level for the red bots.
	 *  InMode: VsAI or Watch (bot runs may ask for the team modes too). False when it cannot start: online, not in the
	 *  menu, a contract or training running, an unknown layout or kit robot; nothing is changed then. */
	bool StartTestDuel(ERobotMatchMode InMode, const FString& Layout, int32 BlueKit, int32 RedKit, const FString& Skill);
	/** The menu's test duel: TestLayout, TestBlueKit, TestRedKit, TestSkill, you against the bot. */
	bool StartMenuTestDuel() { return StartTestDuel(ERobotMatchMode::VsAI, TestLayout, TestBlueKit, TestRedKit, TestSkill); }
	/** The next round of a test duel in play, without going back to the menu (unattended runs: RobotTacticalLab.cpp):
	 *  the same mode and layout with these kit robots and bot levels. The arena is not rebuilt, only reset. False, with
	 *  nothing changed, outside a test duel or for an unknown kit robot or level. */
	bool RestartTestDuel(int32 BlueKit, int32 RedKit, const FString& BlueSkill, const FString& RedSkill);
	/** Put the menu's own setup back (EnterMenu calls this). */
	void EndTestDuel();

	// ---- rematch with a build change (issue #82, RobotRematch.cpp, RobotLossCause.h) ----
	/** rules.bRematchBuild, or rd.RematchBuild on this machine. Off: the results screen as before. */
	bool RematchBuildEnabled() const;
	/** The results screen may offer another robot for the rematch: the switch is on, the match is over and was an
	 *  offline duel against the AI (a test duel too) that is not a contract or training. */
	bool CanChangeRematchRobot() const;
	/** Pick the next (Dir > 0) or previous robot for the rematch: a preset, in a test duel a kit robot. The opponent,
	 *  its level, the map and the layout stay as they were. False when it cannot be changed. */
	bool StepRematchRobot(int32 Dir);
	/** The robot the rematch will give the player, and whether it differs from the one just played. */
	FString RematchRobotName() const;
	bool RematchRobotChanged() const;
	/** The line naming the main cause of the local player's loss (RobotLossCause.h); empty unless the switch is on,
	 *  they lost an offline match that was not a Salvage war, and the results are on screen. */
	FString LossCauseLine() const;
	/** The robot pick the finished match was played with (a preset, or a kit robot in a test duel). Set by EndMatch. */
	int32 RematchPlayed = INDEX_NONE;
	int32 RematchPick() const { return bTestDuel ? TestKitInPlay[0] : ShownA; }
	/** The kit robot's name, "?" when there is none. */
	FString KitName(int32 Index) const;

	// ---- perks (RobotPerks.cpp) ----
	/** The player's open perk offer (nothing open when bOpen is false). */
	FRobotPerkPick Perk;
	/** Up to DATA.rules.perk.choices random modules the robot does not have yet. */
	TArray<FString> PerkOffer(const ARobotPawn* R) const;
	/** Battle start (duels): AI pilots pick at random, the player gets the cards; the countdown waits. */
	void BeginDuelPerks();
	/** Show the player an offer at this MK (the war calls this every perkEvery seconds). */
	void BeginPerkOffer(bool bWarRound, int32 Mk);
	/** Take card Choice (0..2). */
	void PickPerk(int32 Choice);
	/** Close the offer; no pick = pilot +30% health (duel) or credits (war). */
	void FinishPerks();
	void TickPerks(float Dt);

	// ---- online (RobotOnlineMatch.cpp): this game is a listen server and friends are connected or can join ----
	bool IsOnlineHost() const;
	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;
	/** Lay out the slots for the mode (2 or 6), keeping every person in the match seated. */
	void BuildSlots();
	/** A person moves to another slot (only into one the AI holds) / steps their own robot preset. */
	void NetTakeSlot(APlayerState* PS, int32 Index);
	void NetStepPreset(APlayerState* PS, int32 Dir);
	/** A client picked a robot in the lobby (FRobotGarage::StepClient): its seat flies this preset (-1 = random). */
	void NetPickPreset(APlayerState* PS, int32 Preset);
	void NetSpectate(APlayerState* PS);
	/** Host, in the fight: a person with a seat but no robot takes over the seat's living robot from the AI.
	 *  False if they already fly a robot, have no seat, or the seat's robot is out or flown by a person. */
	bool NetSeatGuest(APlayerController* PC);
	/** Host: NetSeatGuest for every guest still waiting for a robot (joined during the countdown or while the
	 *  seat's robot was out). Called when the fight starts and after each war respawn. */
	void NetSeatWaitingGuests();
	void BeginOnlinePerks(bool bWarRound, int32 Mk);
	bool OnlinePerksPending() const;
	/** The robot preset a slot will fly (people: their pick, AI: the side's menu choice); -1 = random. */
	int32 SlotPreset(int32 Index) const;

	// ---- public lobbies (RobotOnlineLobby.cpp) ----
	/** Someone removed from this lobby is refused before they are let back in. */
	virtual void PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage) override;
	/** Host: the game deals the seats by rank instead of people picking a side. On by default in a public lobby. */
	bool bBalanceTeams = false;
	void SetBalanceTeams(bool bOn);
	/** Host: every pilot in this lobby's matches flies from the cockpit, with no camera behind the robot (docs/ONLINE.md).
	 *  Off by default. It can only be switched in the lobby, never during a fight or on the results screen. */
	bool bCockpitOnly = false;
	void SetCockpitOnly(bool bOn);
	/** Seat everyone who wants to fly so the sides have the same number of people (within one) and close rank
	 *  totals (FRobotLobbyBalance); the AI keeps every other seat. Seats are only dealt in the lobby and, with
	 *  bStarting, as a match starts: during a fight and on the results screen a seat still says whose robot is
	 *  whose, so a deal asked for then waits until the lobby. Leaving = someone on their way out, who gets no seat. */
	void BalanceSeats(const APlayerState* Leaving = nullptr, bool bStarting = false);
	/** A deal was asked for while a match or its results were on screen. */
	bool bSeatsDirty = false;
	/** Host: remove a person (by player id) from the lobby or the match, and keep them out until hosting stops.
	 *  Their robot stays in a running fight for the AI. Only the host's own game calls this: there is no RPC for it. */
	void NetRemovePlayer(int32 PlayerId);
	/** A person's pilot rank as this lobby knows it (their own game's word, bounded). */
	int32 PilotRankOf(const APlayerState* PS) const;

private:
	void StartOnlineMatch();
	void SyncNetState();
	/** Host: what the lobby list should say right now. */
	void SyncLobbyAdvert();
	double NextOnlineSync = 0.;
	ARobotAIController* MakeAIFor(ARobotPawn* R, ARobotPawn* Target, const FString& Level);
	void PickNearestEnemies();
	void ClearBattle();
	void EnsureArena();
	void ResolvePresets();
	void SpawnPreview();
	void UpdateSpectator(float Dt, bool bSnap = false);
	void ApplyViewTarget();
	UPROPERTY() TObjectPtr<class ACameraActor> SpecCam;
	UPROPERTY() TObjectPtr<ACameraActor> FreeCam;
	UPROPERTY() TWeakObjectPtr<ARobotPawn> InspectionRobot;
	UPROPERTY() TObjectPtr<AActor> LastView;
	float MenuOrbit = 0.f;
	ARobotPawn* SpawnRobot(int32 Team, const FRobotLoadout& Lo, const FString& Name, const FVector2D& XY, float Yaw);
	void OnRobotOut(ARobotPawn* Robot, const FString& Reason);
	FDelegateHandle OutHandle;
	UPROPERTY() TObjectPtr<ARobotArena> Arena;
	UPROPERTY() TArray<TObjectPtr<ARobotAIController>> AIs;
	/** Which map the arena actor was built for (MapChoice), -1 = none yet, and with which arena layout. */
	int32 ArenaBuiltFor = -1;
	FString ArenaBuiltLayout;
	int32 ArenaVillageLayer = -1;
	// Plain value data only: comparison cache has no UObject references to retain.
	mutable FMapDef VillageReviewMap;
	mutable bool bVillageReviewMapReady = false;
	mutable bool bVillageReviewTactics = true;

	// hard references so the engine shapes used by the placeholder art get cooked into packaged builds
	UPROPERTY() TObjectPtr<UStaticMesh> CubeRef;
	UPROPERTY() TObjectPtr<UStaticMesh> CylinderRef;
	UPROPERTY() TObjectPtr<UStaticMesh> SphereRef;
	UPROPERTY() TObjectPtr<UMaterialInterface> MaterialRef;
	UPROPERTY() TObjectPtr<UStaticMesh> PlaneRef;
	UPROPERTY() TObjectPtr<UStaticMesh> ConeRef;
	/** generated art kept loaded */
	UPROPERTY() TArray<TObjectPtr<UObject>> ArtRefs;
};
