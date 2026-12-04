// Bot campaign: a run of fights against bots in which the robot keeps what it earned, for the person playing alone.
//
//   Data       "campaigns" in RobotDuelData.json. A fight is written like a contract rung (map, rule, team size, bot
//              skill, enemy gear step, enemy preset, kills to win) plus the run credits a win pays. 5 to 7 fights.
//   Maps       wars only: the large maps, with Salvage war or Sector Control. What a run carries is the war's own
//              economy, so the arena (fixed loadouts, no shop) has no place in it.
//   Carry      from one fight to the next the robot keeps its loadout (frame, guns, fused guns, modules), module MK,
//              gun levels and arm and leg MK from salvage, salvage toward the next MK, perk modules, credits, and
//              the damage on its parts, plates and pilot. The next fight starts it from that state instead of a bare
//              frame and the opening credits (ARobotWar::CarriedStart). A robot that was destroyed and respawned in
//              a fight comes back whole, as respawns do in every war.
//   Repair     between fights credits buy the damage back at the war's repair price times the campaign's
//              repairPrice. Credits short of the price buy back that share of the damage.
//   Enemies    grow by bot skill and then by the gear ladder (ARobotDuelGameMode::GearItem); from fight to fight
//              neither steps down. The gear step is a floor under every item the bots' side holds (FWarSide::Gear).
//   Loss       a lost fight ends the run. So does a fight that never reached its end: leaving it for the menu (the
//              game asks twice), quitting the game in it, or a crash. Between fights the run survives a quit and
//              waits on the campaign page.
//   Rewards    once, when the run ends: the experience and cosmetics of each fight the run won, and the campaign's
//              own for a run that won them all. No currency and no strength outlives the run. Every fight is also an
//              ordinary match against bots, with its match experience, mastery and weekly contract progress.
//   Profile    the run is the profile's "campaignRun" (RobotProfile.h): read only by this file, the campaign page and
//              their test, and removed when the run ends. "campaigns" keeps runs started, the best run and runs won.
//              Scripted runs and tests use a scratch profile that is never saved, and they pay nothing.
//   Co-op      not yet: a run holds one robot, the local player's. A second seat would add a second FRobotRunRobot.
#pragma once

#include "CoreMinimal.h"
#include "RobotDuelTypes.h"
#include "RobotContracts.h"
#include "RobotLocale.h"

class ARobotDuelGameMode;
class ARobotPawn;
class FJsonObject;
struct FRobotProfile;
struct FWarSide;

/** The robot a run carries from one fight to the next. */
struct ROBOTDUEL_API FRobotRunRobot
{
	FRobotLoadout Lo;
	/** What the war's economy held for it: module MK bought, gun level, arm and leg MK, salvage toward the next MK. */
	TMap<FString, int32> Mk, Wl, Pmk, Salv;
	/** Perk modules taken in perk rounds (id, MK). */
	TArray<TPair<FString, int32>> Perks;
	int32 Credits = 0;
	/** Health left on a part as a share of full, by part key. A part not listed is whole. */
	TMap<FString, float> Parts;
	/** Health left on each armour plate as a share (0 = lost). Empty when every plate is whole. */
	TArray<float> Plates;
	/** Pilot health as a share. */
	float Pilot = 1.f;
	/** Credits a full repair costs now (the campaign's repairPrice already applied). 0 = whole. */
	int32 Repair = 0;
};

/** The run in progress: the profile's "campaignRun". */
struct ROBOTDUEL_API FRobotCampaignRun
{
	/** Campaign id; empty = no run. */
	FString Campaign;
	/** Fights won so far, which is also the index of the next fight. */
	int32 Won = 0;
	/** The preset the run flies; its frame starts the first fight. (A garage robot can take its place later.) */
	FString Preset;
	/** A fight was started and has not ended yet: if the game finds this with no fight running, the fight is lost. */
	bool bInFight = false;
	/** Robot holds what the last fight left (false before the first fight: that one starts on a bare frame). */
	bool bCarry = false;
	FRobotRunRobot Robot;
	/** ISO 8601 UTC when the run started; fight time so far; credits spent on repairs between fights. */
	FString Started;
	float Seconds = 0.f;
	int32 Repaired = 0;

	bool IsOpen() const { return !Campaign.IsEmpty(); }
};

/** What a run's end paid, and the lines that say so. */
struct ROBOTDUEL_API FRobotCampaignEnd
{
	bool bEnded = false;
	bool bComplete = false;
	bool bPaid = false;
	int32 Won = 0, Fights = 0;
	int32 Experience = 0;
	/** Names of the cosmetics this end unlocked (the profile did not have them yet). */
	TArray<FString> Unlocked;
	/** English, translated when drawn. */
	TArray<FString> Lines;
};

struct ROBOTDUEL_API FRobotCampaign
{
	// ---- data
	static int32 Find(const FRobotDuelData& Data, const FString& Id);
	/** The match a fight sets up: a contract rung's setup, except that the enemy gear step holds on a large map. */
	static FRobotContractSetup Setup(const FRobotDuelData& Data, const FCampaignFight& Fight);
	/** "Village, 1 vs 1 Salvage war. Bots: Veteran, gear Uncommon" for the menu (display text). */
	static FRobotDisplay Describe(const FRobotDuelData& Data, const FCampaignFight& Fight);
	/** False, with the reason, when the data breaks a rule above (ids, 5 to 7 war fights, rising difficulty, rewards). */
	static bool Validate(const FRobotDuelData& Data, FString* OutWhy = nullptr);

	// ---- the run in the profile
	/** The open run, checked against the data; false when there is none or it belongs to a campaign the data lost. */
	static bool Read(const FRobotDuelData& Data, const FRobotProfile& Profile, FRobotCampaignRun& Out);
	/** Store the run as a new object (an empty Campaign removes it). */
	static void Write(FRobotProfile& Profile, const FRobotCampaignRun& Run);
	static TSharedPtr<FJsonObject> ToJson(const FRobotCampaignRun& Run);
	/** Every value is checked and bounded; false when the object is not a run at all. */
	static bool FromJson(const FJsonObject& Object, FRobotCampaignRun& Out);

	// ---- the steps of a run; pure, so the test can drive them on a scratch profile
	/** A new run of this campaign flying this preset. False while another run is open. */
	static bool StartRun(const FRobotDuelData& Data, FRobotProfile& Profile, int32 Campaign, const FString& Preset, const FString& NowIso);
	/** The next fight starts: from here leaving it, a quit or a crash loses it. False with no run, or with a fight under way. */
	static bool BeginFight(const FRobotDuelData& Data, FRobotProfile& Profile);
	/** A fight under way gave up before it started (the match could not be set up): nothing is lost. */
	static bool CancelFight(const FRobotDuelData& Data, FRobotProfile& Profile);
	/** The fight under way ended. A win carries Robot (what the war left it) on, with the fight's run credits added, and
	 *  ends the run after the last fight; a loss ends it. bPay: the end may pay (not a scripted run or a changed fight). */
	static bool AfterFight(const FRobotDuelData& Data, FRobotProfile& Profile, bool bWon, const FRobotRunRobot& Robot, float Seconds, bool bPay, FRobotCampaignEnd* OutEnd = nullptr);
	/** A fight found under way with no fight running (the game quit or crashed in it): lost. False when there is none. */
	static bool Settle(const FRobotDuelData& Data, FRobotProfile& Profile, bool bPay, FRobotCampaignEnd* OutEnd = nullptr);
	/** The person ends the run between fights. It pays what the run has won so far. */
	static bool Abandon(const FRobotDuelData& Data, FRobotProfile& Profile, bool bPay, FRobotCampaignEnd* OutEnd = nullptr);
	/** Pay for the repair between fights: all of it when the credits reach, else the share they buy. Returns credits spent. */
	static int32 Repair(const FRobotDuelData& Data, FRobotProfile& Profile);
	/** Mend this share (0..1) of every missing bit of health, and the price with it. */
	static void Mend(FRobotRunRobot& Robot, float Share);

	// ---- hand-off with the war
	/** The economy part of what a war left a side. */
	static FRobotRunRobot FromWarSide(const FWarSide& Side);
	/** The economy a carried robot starts the next war with, bounded by the data. */
	static FWarSide ToWarSide(const FRobotDuelData& Data, const FRobotRunRobot& Robot, const FString& Skill);
	/** The loadout still fits the data (frame, legs, reactor, armour, guns on real slots, modules in the sockets). */
	static bool Fits(const FRobotDuelData& Data, const FRobotLoadout& Lo);
	/** Read the damage off a robot at the end of a fight (a destroyed part counts as 10%, as in a war refit). */
	static void TakeDamage(const ARobotPawn& Pawn, FRobotRunRobot& Out);
	/** Put carried damage on a robot that has just been spawned with the carried economy. */
	static void ApplyDamage(const FRobotRunRobot& Robot, ARobotPawn& Pawn);

	// ---- records that outlive a run (the profile's "campaigns")
	static FString RunsKey(const FString& Id);
	static FString BestKey(const FString& Id);
	static FString DoneKey(const FString& Id);

	// ---- the game
	/** The profile a campaign step uses: the person's own, or for scripted runs and tests a scratch one never saved. */
	static FRobotProfile& Store(const UObject* WorldContext, bool* bOutScratch = nullptr);
	static void Save(const UObject* WorldContext);
	/** A run's end may pay rewards only outside scripted runs and tests. */
	static bool MayPay();
	/** Menu: start a run of this campaign with the robot chosen in the menu, and its first fight. */
	static bool MenuStart(ARobotDuelGameMode* G, int32 Campaign);
	static int32 MenuRepair(ARobotDuelGameMode* G);
	static bool MenuAbandon(ARobotDuelGameMode* G);
};
