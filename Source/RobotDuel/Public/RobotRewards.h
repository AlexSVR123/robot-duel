// Pilot experience and rank: what a finished match pays the person who played it.
//
// A match pays its result (a win or a loss; by the minute on the large maps), the pilot's match score from the results
// table times rules.rewards.perScore, and on a full table a share of that for places 1-3 and for each award
// (rules.rewards.recognition). docs/EXPERIENCE.md has the reasoning and Tools/xp_sim.py the test matches.
// The numbers live in RobotDuelData.json under rules.rewards. Experience is saved in the pilot profile
// (RobotProfile.h) and is display only: rank never changes stats, prices or starting credits.
// Every person earns for their own profile on their own PC, host and clients alike, from the match state they
// already see; nothing is paid in watch mode, isolated training, or scripted review and test runs.
#pragma once

#include "CoreMinimal.h"
#include "RobotDuelTypes.h"

enum class ERobotRewardMode : uint8
{
	/** duel or team elimination in the arena */
	Arena,
	/** large map, kill target */
	SalvageWar,
	/** large map, control points and reserves */
	SectorControl
};

/** One person's part in a finished match. */
struct FRobotMatchResult
{
	ERobotRewardMode Mode = ERobotRewardMode::Arena;
	bool bWon = false;
	float Damage = 0.f;
	int32 Parts = 0;
	int32 Kills = 0;
	int32 Captures = 0;
	float Seconds = 0.f;
	/** The pilot's row on the results table (RobotMatchScore.h): match score, place, pilots ranked, awards won. */
	float Score = 0.f;
	int32 Place = 0;
	int32 Pilots = 0;
	int32 Awards = 0;
};

struct FRobotRewardLine
{
	FString Label;
	int32 Experience = 0;
};

/** What the results screen shows the local player. Filled once, when their match ends. */
struct FRobotMatchSummary
{
	bool bValid = false;
	int32 Gained = 0;
	int64 Before = 0, After = 0;
	int32 RankBefore = 0, RankAfter = 0;
	TArray<FRobotRewardLine> Lines;
	/** Filled by later tasks through ARobotDuelGameMode::OnLocalReward: codex entries unlocked by this match. */
	TArray<FString> NewCodex;
	/** Filled by later tasks: one line per mastery track this match advanced. */
	TArray<FString> Mastery;
	/** Contract ladder and weekly contract lines (RobotContracts.h). */
	TArray<FString> Contracts;
};

class ARobotDuelGameMode;
struct FRobotProfile;
/** ARobotDuelGameMode::OnLocalReward. Runs on the local player's PC after their experience is added and before the
    profile is saved. Declared here, not with the game mode, because match rules never name the profile (docs/PROFILE.md). */
DECLARE_MULTICAST_DELEGATE_ThreeParams(FRobotMatchRewardHook, ARobotDuelGameMode*, FRobotProfile&, FRobotMatchSummary&);

struct ROBOTDUEL_API FRobotRewards
{
	/** Experience for a match; the lines add up to the result. */
	static int32 Experience(const FRewardRules& Rules, const FRobotMatchResult& Result, TArray<FRobotRewardLine>* OutLines = nullptr);
	/** 0 = the first rank. There is no decay: rank only follows total experience. */
	static int32 Rank(const FRewardRules& Rules, int64 Experience);
	static FString RankName(const FRewardRules& Rules, int32 Rank);
	/** Experience where this rank starts and where the next one starts. False at the top rank. */
	static bool RankSpan(const FRewardRules& Rules, int32 Rank, int64& OutFrom, int64& OutTo);
	/** Scripted runs (unattended, automation, -RD... review switches, rd. commands passed on the command line) pay nothing. */
	static bool Blocked();
};
