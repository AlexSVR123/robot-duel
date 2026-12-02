// Contracts: set fights against bots for the person who is playing alone.
//
//   Ladder     contracts.ladder in RobotDuelData.json: one rung is a map, a rule set, a team size, a bot skill and an
//              enemy gear step. Rungs are cleared in order. Difficulty rises through bot skill first and only then
//              through enemy gear (FRobotContracts::Validate checks the data keeps to that).
//   Fairness   the person's own robot starts every contract on basic gear, like any other match: nothing saved in the
//              profile reaches the fight. Only the bots' side is given a higher gear step, with the same gear ladder
//              the host's private handicap setting uses, and only on the arena map.
//   Rewards    pilot experience and cosmetic ids (items whose unlock type is "grant"), paid once per rung. A cleared
//              rung can be replayed for the ordinary match experience. No currency, no random box, no strength.
//   Weekly     contracts.perWeek contracts of the pool are offered each week, in rotation. A week runs Monday to
//              Sunday by the PC's own clock, so it works offline; changing the clock changes the week and that is
//              accepted. An unfinished contract stays open for contracts.stackWeeks weeks, so a missed day or a
//              missed week loses nothing. What a finished contract paid is never taken back.
//   Progress   the pilot profile (RobotProfile.h, field "contracts"): "rung:<id>" = 1 for a cleared rung,
//              "week:<week>:<id>" = progress of a weekly contract, "weeklyDone" = weekly contracts finished so far.
//   Counting   on the person's own PC when their match ends (ARobotDuelGameMode::AwardLocalPlayer), offline matches
//              against bots only. Watch mode, training fixtures, online matches and scripted runs count nothing.
#pragma once

#include "CoreMinimal.h"
#include "RobotDuelTypes.h"
#include "RobotDuelGameMode.h"

struct FRobotProfile;
struct FRobotMatchResult;
struct FRobotMatchSummary;

/** The match a rung sets up. */
struct FRobotContractSetup
{
	bool bValid = false;
	ERobotMatchMode Mode = ERobotMatchMode::VsAI;
	int32 Map = 0;
	ERobotBattleRule Rule = ERobotBattleRule::Elimination;
	int32 Rounds = 0;
	FString Skill, AllySkill;
	/** Always 0: the person's robot is never given gear. */
	int32 PlayerGear = 0;
	int32 EnemyGear = 0;
	/** Index into the presets, or -1 for a random one. */
	int32 EnemyPreset = INDEX_NONE;
};

/** One weekly contract that is open, or that belongs to this week. */
struct FRobotWeeklyState
{
	int32 Week = 0;
	/** Index into contracts.weekly. */
	int32 Pool = INDEX_NONE;
	int32 Have = 0, Target = 1;
	bool bDone = false;
};

struct ROBOTDUEL_API FRobotContracts
{
	// ---- ladder
	static FString RungKey(const FContractRung& Rung);
	static bool Cleared(const FRobotProfile& Profile, const FContractRung& Rung);
	static int32 ClearedCount(const FRobotDuelData& Data, const FRobotProfile& Profile);
	/** The first rung not cleared yet; the number of rungs when the ladder is complete. */
	static int32 NextRung(const FRobotDuelData& Data, const FRobotProfile& Profile);
	/** Cleared rungs and the next one can be played. */
	static bool Unlocked(const FRobotDuelData& Data, const FRobotProfile& Profile, int32 Rung);
	/** 0 easy, 1 normal, 2 hard; -1 for a skill the game does not have. */
	static int32 SkillIndex(const FString& Skill);
	static FRobotContractSetup Setup(const FRobotDuelData& Data, const FContractRung& Rung);
	/** "Arena   |   3 vs 3   |   Ace bots   |   enemy gear Rare" */
	static FString Describe(const FRobotDuelData& Data, const FContractRung& Rung);
	static FString GearName(const FRobotDuelData& Data, int32 Step);
	/** False, with the reason, when the data breaks a rule above (ids, maps, skills, the order of difficulty, rewards). */
	static bool Validate(const FRobotDuelData& Data, FString* OutWhy = nullptr);
	/** A won fight on this rung. Pays only for the first clear of a rung that is open. Returns true when the profile changed. */
	static bool ClearRung(const FRobotDuelData& Data, FRobotProfile& Profile, int32 Rung, int32& OutExperience, TArray<FString>* OutLines = nullptr);

	// ---- weekly
	/** Whole weeks since Monday 5 January 1970, from a local date. */
	static int32 WeekIndex(const FDateTime& LocalNow);
	/** This week by the PC's clock. */
	static int32 ThisWeek();
	/** The pool entries offered in a week. */
	static TArray<int32> Offered(const FRobotDuelData& Data, int32 Week);
	static FString WeekKey(int32 Week, const FString& Id);
	/** This week's contracts (finished or not), then the unfinished ones of the weeks that still stack, newest first. */
	static TArray<FRobotWeeklyState> Active(const FRobotDuelData& Data, const FRobotProfile& Profile, int32 Week);
	/** What one finished match adds to a contract. */
	static int32 Gain(const FWeeklyContractDef& Def, const FRobotMatchResult& Result, bool bContractWin);
	/** Add a finished match to every open weekly contract and drop the weeks that no longer stack. */
	static bool AddWeekly(const FRobotDuelData& Data, FRobotProfile& Profile, int32 Week, const FRobotMatchResult& Result, bool bContractWin, int32& OutExperience, TArray<FString>* OutLines = nullptr, int32 MaxLines = 4);
	static int32 WeeklyDone(const FRobotProfile& Profile);

	// ---- the match
	/** The local player's finished match: called by ARobotDuelGameMode::AwardLocalPlayer before the profile is saved. */
	static void Award(ARobotDuelGameMode* G, FRobotProfile& Profile, FRobotMatchSummary& Summary, const FRobotMatchResult& Result);
};
