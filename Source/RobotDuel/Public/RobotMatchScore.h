// The results table (issue #161): every pilot of a finished match in one ranking by match score, with each pilot's
// share of their team's score and the match achievements they earned.
//
// The score adds up what helped the team win: damage dealt, kills, assists, parts destroyed, control point captures,
// seconds on the points (contested seconds count more), salvage picked up in salvage war and activity. A death costs
// points only where robots come back (salvage war, sector control). Activity is made of parts that each compare a pilot with the best of the match: kill
// participation, share of the team's damage, distance covered, closing in on enemies, time up, time in combat, and in
// sector control time near the points and pressure on them, in salvage war the salvage picked up. Every weight is in
// RobotDuelData.json (rules.matchScore) and every achievement threshold too (rules.matchAwards). The score changes no
// stats or prices; the experience a match pays follows it (RobotRewards.h, docs/EXPERIENCE.md).
//
// The figures come from FRobotTally (RobotMatchStats.h adds assists and the timers), so the host and online clients rank
// the same match the same way. This file is plain rules on numbers, so the tests can drive it alone.
#pragma once

#include "CoreMinimal.h"

struct FMatchScoreRules;
struct FMatchAwardRules;

/** Not saved or sent anywhere (clients work them out from the tally): new kinds may go anywhere. Prestige orders a row. */
enum class ERobotMatchAward : uint8
{
	MVP,
	Immortal,
	Assassin,
	Wrecker,
	Surgeon,
	Guardian,
	Conqueror,
	Wingman,
	Marksman,
	FirstStrike,
	Streak,
	MultiKill,
	LastStanding,
	HeldLine,
	Count
};

struct FRobotAwardWon
{
	ERobotMatchAward Kind = ERobotMatchAward::Count;
	/** 1..3 for tiered awards, 0 for the rest. */
	int32 Tier = 0;
	/** The figure that earned it (kills, damage, seconds, streak length...) and, for the "times the average" awards, the
	 *  match average it was compared with. */
	float Value = 0.f, Average = 0.f;
};

/** One pilot's match, as the table reads it. */
struct FRobotScoreLine
{
	int32 Team = 0;
	float Damage = 0.f;
	int32 Kills = 0, Assists = 0, Deaths = 0, Parts = 0, Captures = 0, Shots = 0, Hits = 0;
	float PointTime = 0.f, ContestTime = 0.f, AliveTime = 0.f, CombatTime = 0.f;
	int32 BestStreak = 0, BestChain = 0, LastStanding = 0, HeldLine = 0;
	bool bFirstKill = false;
	float Distance = 0.f, PursuitTime = 0.f, NearPointTime = 0.f, PressureTime = 0.f;
	int32 Loot = 0;
};

/** One part of a pilot's activity, for the tooltip. Label is English source; Shown is the pilot's own figure as text. */
struct FRobotActivityPart
{
	const TCHAR* Label = TEXT("");
	FString Shown;
	/** Against the best pilot of the match, 0..1. */
	float Of = 0.f;
	float Weight = 0.f;
};

/** One term of the score, for the tooltip ("Kills 5 x 50 -> 250"). Label is English source. */
struct FRobotScoreTerm
{
	const TCHAR* Label = TEXT("");
	float Amount = 0.f;
	float Points = 0.f;
};

/** How the match was played: robots come back (war, sector control), control points count (sector control), salvage
 *  lies about (salvage war). */
struct FRobotScoreMode
{
	bool bRespawns = false;
	bool bPoints = false;
	bool bLoot = false;
};

/** What the team line over the results table counts (issue #172): what decides the mode, so it always agrees with the
 *  result. The pilots' scores measure each one's own play, and a losing team can hold the top places. */
enum class ERobotTeamFigure : uint8 { Reserves, Kills, Standing };

struct FRobotScoreRow
{
	/** Index of the line in the input. */
	int32 Source = INDEX_NONE;
	/** 1-based place in the whole match. */
	int32 Place = 0;
	float Score = 0.f;
	/** Share of the team's score, 0..1 (0 when the team scored nothing). */
	float Share = 0.f;
	/** 0..1, see FRobotMatchScore::Activities. */
	float Activity = 0.f;
	/** Most prestigious first; all of them, the table shows the first rules.matchAwards.maxShown. */
	TArray<FRobotAwardWon> Awards;
};

struct ROBOTDUEL_API FRobotMatchScore
{
	/** The match score of one pilot with this activity (0..1), never below zero. OutTerms (optional) lists every term that
	 *  is not zero. */
	static float Score(const FMatchScoreRules& Rules, const FRobotScoreLine& Line, const FRobotScoreMode& Mode, float Activity = 0.f, TArray<FRobotScoreTerm>* OutTerms = nullptr);
	/** Every pilot's activity, 0..1: the weighted average of the parts that apply to the mode, each against the best of
	 *  the match. A part nobody scored on is left out. OutParts (optional) gets the parts of each pilot. */
	static TArray<float> Activities(const FMatchScoreRules& Rules, const TArray<FRobotScoreLine>& Lines, const FRobotScoreMode& Mode, TArray<TArray<FRobotActivityPart>>* OutParts = nullptr);
	/** Every pilot ranked: score, then kills, then damage, then fewer deaths, then input order. */
	static TArray<FRobotScoreRow> Rank(const FMatchScoreRules& Rules, const FMatchAwardRules& Awards, const TArray<FRobotScoreLine>& Lines, const FRobotScoreMode& Mode);
	/** The achievements of Lines[Index], most prestigious first (Rank fills FRobotScoreRow::Awards with this). */
	static TArray<FRobotAwardWon> AwardsFor(const FMatchAwardRules& Rules, const TArray<FRobotScoreLine>& Lines, const TArray<float>& Scores, int32 Index, int32 Place, const FRobotScoreMode& Mode);
	/** Share of the time up spent in combat, 0..1 (0 before any time up). */
	static float CombatShare(const FRobotScoreLine& Line);
	/** Sector control: reserves left; salvage war: kills; an elimination: robots still standing. */
	static ERobotTeamFigure TeamFigure(const FRobotScoreMode& Mode);
	/** Higher first in a row. */
	static int32 Prestige(const FRobotAwardWon& Award);
	/** English source: "Assassin II", "War machine". */
	static FString AwardName(const FRobotAwardWon& Award);
	/** English source, one or two lines: why it was earned and what the tiers are. */
	static FString AwardReason(const FMatchAwardRules& Rules, const FRobotAwardWon& Award);
	/** The rules' tier thresholds, or the shipped ones when the data leaves a list out. */
	static TArray<float> TierRatios(const FMatchAwardRules& Rules);
	static TArray<float> GuardianSeconds(const FMatchAwardRules& Rules);
	static TArray<int32> Streaks(const FMatchAwardRules& Rules);
	static TArray<int32> Chains(const FMatchAwardRules& Rules);
};
