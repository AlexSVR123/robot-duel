// What the results table (issue #161, RobotMatchScore.h) needs beyond the plain tally: assists, time on control
// points, time alive and in combat. The host (or the offline game) decides every figure into FRobotTally, which
// carries over refits and reaches online clients with the rest of the tally (FRobotNetHealth).
//
//  - Assist: a robot that dealt at least rules.matchScore.assistShare of an enemy's durability inside
//    rules.matchScore.assistWindow seconds before the enemy went out, and is not the one credited with the kill.
//  - Combat: a robot that is up is in combat while it dealt or took damage within rules.matchScore.combatWindow.
//  - Control points: ARobotWar::TickPoints adds the seconds a robot stands on a point (contested or not).
//
// Kill runs, streaks, the first kill, the last one standing and holding the line come from RobotHitCallouts.cpp.
#pragma once

#include "CoreMinimal.h"
#include "RobotMatchScore.h"

class ARobotDuelGameMode;
class ARobotPawn;
class UWorld;

/** One hit on a robot, for assists (game seconds). */
struct FRobotAssistHit
{
	FString Attacker;
	float Damage = 0.f;
	double At = 0.;
};

struct ROBOTDUEL_API FRobotMatchStats
{
	/** Src dealt Dealt to Victim (URobotCombatSubsystem::CreditSupers). */
	static void NoteDamage(ARobotPawn* Victim, ARobotPawn* Src, float Dealt);
	/** Victim went out; Killer (may be null) took the credit. Called once per elimination, before the hit list resets. */
	static void NoteKill(ARobotPawn* Killer, ARobotPawn* Victim);
	/** Robot stood on a control point for Dt seconds of the fight; bContested: an enemy was on it too. */
	static void NotePoint(ARobotPawn& Robot, float Dt, bool bContested);
	/** Every frame of the host or the offline game (URobotCombatSubsystem::Tick): time alive and in combat. */
	static void Tick(UWorld* World, float Dt);
	/** A new battle (ARobotDuelGameMode::ClearBattle). */
	static void Reset(UWorld* World);

	// ---- the finished match as the results table and the experience read it ----
	/** A robot of the match that is still there to rank. */
	static bool Counted(const ARobotPawn* Robot);
	static FRobotScoreLine LineOf(const ARobotPawn& Robot);
	static FRobotScoreMode ModeOf(const ARobotDuelGameMode& Match);
	/** One line per counted robot of Match.Robots, in that order (OutRobots gets the robots), so every PC ranks the
	 *  match the same way. */
	static TArray<FRobotScoreLine> Lines(const ARobotDuelGameMode& Match, TArray<const ARobotPawn*>* OutRobots = nullptr);

	// ---- the rules on their own, for tests ----
	/** Who of Hits earns an assist on a victim of Durability that went out at Now, apart from Killer. */
	static TArray<FString> Assisters(const TArray<FRobotAssistHit>& Hits, const FString& Killer, float Durability, double Now, float Share, float Window);
	/** A robot's full hit points: pilot, parts and plates. */
	static float Durability(const ARobotPawn& R);
	/** The id the facts keep a pilot by: a person's controller lasts through respawns, a bot keeps its team and name. */
	static FString Identity(const ARobotPawn& R);
};
