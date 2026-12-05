// The tactical stand (docs/TACTICS.md, "The tactical stand"): unattended A/B experiments on the proving ground that ask
// whether one way of playing a situation beats another, with the real combat code, the core kit robots and the AI
// levels as the hands that carry the plan out, level ladders that ask whether a bot level loses to the one above, and
// assaults that ask whether a team holding a position beats as many attackers with the same robots. Scenarios, seeds, thresholds and sweeps live in
// Content/Data/Tactics/TacticalStand.json; RobotTacticalLab.cpp runs them, RobotTacticalStats.cpp judges them.
//
// The stand measures the game, it never changes it: a sweep or an override changes a loaded value for the run and puts it
// back, and nothing is written to the game's data, the player's profile or the rewards.
#pragma once

#include "CoreMinimal.h"
#include "RobotDuelTypes.h"
#include "RobotTacticalLab.generated.h"

/** A place on the proving ground in the situation's frame: prototype metres, x across and z toward red, as if the
 *  subject played blue (the stand mirrors z for the episodes where it plays red). Policy parameters that are places use
 *  the same frame, the enemy's too. Yaw: degrees from facing +z, turning toward +x. */
USTRUCT()
struct FTacticalStandPoint
{
	GENERATED_BODY()
	UPROPERTY() float X = 0.f;
	UPROPERTY() float Z = 0.f;
	UPROPERTY() float Yaw = 0.f;
};

/** A round place in the situation's frame: the objective an assault is fought over. */
USTRUCT()
struct FTacticalStandZone
{
	GENERATED_BODY()
	UPROPERTY() float X = 0.f;
	UPROPERTY() float Z = 0.f;
	/** Metres. */
	UPROPERTY() float R = 0.f;
};

/** A policy (RobotTacticalPolicy.h) and its parameters. */
USTRUCT()
struct FTacticalStandPolicy
{
	GENERATED_BODY()
	UPROPERTY() FString Policy;
	UPROPERTY() TMap<FString, float> Params;
};

/** One situation of a scenario: who stands where with which kit robot, and how the enemy plays. */
USTRUCT()
struct FTacticalStandSituation
{
	GENERATED_BODY()
	/** "own": the situation A is for, where A must beat B. "opposing": the one where A should not help, where B must be
	 *  as good or better. "duel": one of a ladder scenario's matches (all of them count together). "assault": one team
	 *  size of an assault scenario (each is judged on its own). */
	UPROPERTY() FString Role;
	UPROPERTY() FString Name;
	UPROPERTY() FString SubjectKit;
	UPROPERTY() FTacticalStandPoint Subject;
	UPROPERTY() FString EnemyKit;
	UPROPERTY() FTacticalStandPoint Enemy;
	UPROPERTY() FTacticalStandPolicy EnemyPolicy;
	/** The enemy's core (torso) starts at this share of its hit points; 1 = untouched. */
	UPROPERTY() float EnemyCore = 1.f;
	/** The subject's own core starts at this share: a handicap that keeps a situation off the 100% ceiling, so that the
	 *  play that takes less fire has room to show it. 1 = untouched. */
	UPROPERTY() float SubjectCore = 1.f;

	// ---- an assault (kind "assault"): the subject is the defending team, the enemy the attacking one. SubjectKit and
	// EnemyKit are the robot of every defender and every attacker; Subject, Enemy and their yaws are not used.
	/** Robots per team: 1, 3 or 5. */
	UPROPERTY() int32 Size = 0;
	/** The defenders' posts, one per defender: each stands on its own and holds it (policy A gets its x and z). */
	UPROPERTY() TArray<FTacticalStandPoint> Posts;
	/** Where the attackers start, one per attacker. */
	UPROPERTY() TArray<FTacticalStandPoint> Starts;
	/** The objective: the attack takes it by holding it with no living defender in it for the scenario's Capture seconds. */
	UPROPERTY() FTacticalStandZone Zone;
};

/** A sweep: one knob through a list of values, the scenario run at each, to see where the answer flips. The knob is a
 *  policy parameter ("a.exposure", "b.x", "enemy.leash"), a value of the game data by its JSON path
 *  ("weapons.laser.localHeatCapacity", "chassis.brawler.hp.arm", "rules.critChance", "aiRules.rushReach") or a console
 *  variable ("cvar.rd.AI.Cover", "cvar.rd.MovementPercent"). */
USTRUCT()
struct FTacticalStandSweep
{
	GENERATED_BODY()
	UPROPERTY() FString Name;
	UPROPERTY() FString Knob;
	UPROPERTY() TArray<float> Values;
	UPROPERTY() int32 Blocks = 16;
	UPROPERTY() int32 FirstSeed = 9001;
	UPROPERTY() FString Level = TEXT("veteran");
};

USTRUCT()
struct FTacticalStandScenario
{
	GENERATED_BODY()
	UPROPERTY() FString Id;
	UPROPERTY() int32 Version = 1;
	UPROPERTY() FString Name;
	UPROPERTY() FString Question;
	/** DATA.arenaLayouts id this scenario is played on; empty: the stand's layout. Places are on this layout. */
	UPROPERTY() FString Layout;
	/** "ab" (also when left out): policy A against policy B, in one own and one opposing situation.
	 *  "ladder": a level against a higher one (Level against EnemyLevel) in one or more "duel" situations. The subject
	 *  plays A in every episode and B is left out; the verdict is on the lower level's success rate against Ceiling
	 *  (docs/TACTICS.md, "Level ladder").
	 *  "assault": a team holding posts (policy A) against as many attackers (each situation's enemyPolicy) with the same
	 *  robots and the same level, one team size per "assault" situation. B is left out; the verdict is on the defence's
	 *  win rate between Floor and Ceiling (docs/TACTICS.md, "Assault"). */
	UPROPERTY() FString Kind;
	/** Ladder: the subject's level and its enemy's, stand levels (rookie, veteran, ace). A ladder always runs at these,
	 *  whatever level= says. */
	UPROPERTY() FString Level;
	UPROPERTY() FString EnemyLevel;
	/** Ladder: PASS needs the top of the interval of the lower level's success rate at or under this share; FAIL when
	 *  even the bottom of the interval is above it.
	 *  Assault: the defence is too strong when it wins this share of fights or more (FAIL when even the bottom of the
	 *  interval reaches it); PASS needs the top of the interval under it. */
	UPROPERTY() float Ceiling = 0.15f;
	/** Assault: the defence has the edge when it wins more than this share of fights (PASS needs the bottom of the
	 *  interval above it; FAIL when even the top is at or under it). */
	UPROPERTY() float Floor = 0.5f;
	/** Assault: seconds the attack must hold the objective, with no living defender in it, to take it. */
	UPROPERTY() float Capture = 10.f;
	/** alive_core: alive at the end of the window having taken at least CoreShare of the enemy core's hit points.
	 *  trade: as alive_core, and the share of the enemy core taken is larger than the share of its own core lost.
	 *  won_alive: the enemy is out within the window and the subject is not.
	 *  defence (an assault's own): the defence wins: every attacker is out, or the window runs out before the attack has
	 *  put every defender out or taken the objective. */
	UPROPERTY() FString Metric;
	/** Seconds of fight. */
	UPROPERTY() float Window = 12.f;
	UPROPERTY() float CoreShare = 0.2f;
	/** How the subject reads the enemy (RobotTacticalSight.h): "panel", "cues"; each one is judged on its own. */
	UPROPERTY() TArray<FString> Observe;
	UPROPERTY() FTacticalStandPolicy A;
	UPROPERTY() FTacticalStandPolicy B;
	UPROPERTY() TArray<FTacticalStandSituation> Situations;
	UPROPERTY() TArray<FTacticalStandSweep> Sweeps;
	UPROPERTY() FString Notes;
};

USTRUCT()
struct FTacticalStandSuite
{
	GENERATED_BODY()
	/** One block per seed: A and B, each from both sides, in each situation. */
	UPROPERTY() int32 Blocks = 16;
	UPROPERTY() int32 FirstSeed = 1;
};

USTRUCT()
struct FTacticalStandVerdict
{
	GENERATED_BODY()
	/** PASS needs A ahead of B by this share of episodes at the deciding level ... */
	UPROPERTY() float Margin = 0.2f;
	/** ... with the lower end of this bootstrap interval over blocks above zero ... */
	UPROPERTY() float Interval = 0.95f;
	UPROPERTY() int32 Resamples = 4000;
	UPROPERTY() int32 BootstrapSeed = 81;
	/** ... and B at least as good in the opposing situation: A no more than EqualTolerance ahead there. */
	UPROPERTY() float EqualTolerance = 0.05f;
	/** Fewer blocks than this: INCONCLUSIVE whatever the numbers say. */
	UPROPERTY() int32 MinBlocks = 10;
};

/** Content/Data/Tactics/TacticalStand.json */
USTRUCT()
struct FTacticalStandDef
{
	GENERATED_BODY()
	UPROPERTY() int32 Version = 0;
	UPROPERTY() FString About;
	/** DATA.arenaLayouts id. */
	UPROPERTY() FString Layout;
	/** Stand level -> DATA.ai key: rookie -> easy ... */
	UPROPERTY() TMap<FString, FString> Levels;
	/** The level the verdict is taken at. */
	UPROPERTY() FString DecideLevel;
	/** The level the enemy flies at in every episode; empty: the subject's level. */
	UPROPERTY() FString EnemyLevel;
	UPROPERTY() TMap<FString, FTacticalStandSuite> Suites;
	UPROPERTY() FTacticalStandVerdict Verdict;
	/** Time dilation while a fight runs; used only when TickRate is 0. */
	UPROPERTY() float Speed = 4.f;
	/** Game ticks per game second during a run. Every tick then advances exactly 1/TickRate s of game time however
	 *  busy the machine is, and the run goes as fast as the CPU allows, so a build beside it (or a faster PC) no longer
	 *  changes the tick. Fights still differ from run to run: work finished on other threads (the core armor's mesh
	 *  rebuild) lands on a load-dependent frame. 0: the old way, real frame time times Speed. */
	UPROPERTY() int32 TickRate = 0;
	/** Data knobs and console variables (cvar.<name>) set for every run (and put back after it), recorded in the manifest. */
	UPROPERTY() TMap<FString, float> Overrides;
	UPROPERTY() TArray<FTacticalStandScenario> Scenarios;
};

/** One block's result for one situation: successes and episodes of A and of B. */
struct FRobotTacticalBlock
{
	int32 Seed = 0;
	int32 WinsA = 0, RunsA = 0, WinsB = 0, RunsB = 0;
	/** A's rate less B's in this block; 0 when either has no episode. */
	float Diff() const;
};

/** A against B over blocks: success rates, the mean of the block differences and its bootstrap interval. */
struct FRobotTacticalCompare
{
	int32 Blocks = 0, RunsA = 0, RunsB = 0;
	float RateA = 0.f, RateB = 0.f, Diff = 0.f, Lo = 0.f, Hi = 0.f;
};

enum class ERobotTacticalVerdict : uint8 { Pass, Fail, Inconclusive, NotImplemented };

/** A value given when a run is launched (docs/TACTICS.md, "Launch values"): a knob, as a sweep names one, and either the
 *  value itself or, with bScale ("x1.2"), a factor on the value the knob holds when it is set. set= gives a list of these
 *  for the whole run; vary= gives one axis of them per knob, and the run plays every point of their grid. */
struct ROBOTDUEL_API FRobotTacticalSet
{
	FString Knob;
	double Value = 0.;
	bool bScale = false;
	/** "1.5" or "x1.2" */
	FString ValueText() const;
	/** "reactors.standard.cooling=22.0" */
	FString Label() const { return Knob + TEXT("=") + ValueText(); }
};

struct FRobotTacticalJudgement
{
	ERobotTacticalVerdict Verdict = ERobotTacticalVerdict::Inconclusive;
	/** Why, in a sentence, with the numbers. */
	FString Cause;
};

struct ROBOTDUEL_API FRobotTacticalLab
{
	/** Content/Data/Tactics/TacticalStand.json */
	static FString DataPath();
	static bool Parse(const FString& Json, FTacticalStandDef& Out, FString& Error);
	static bool Load(const FString& Path, FTacticalStandDef& Out, FString& Error);
	/** Everything wrong with the stand's data against the game's data; empty when it can run. A policy the code does
	 *  not have is not an error here: that scenario is reported NOT_IMPLEMENTED. */
	static TArray<FString> Validate(const FTacticalStandDef& Def, const FRobotDuelData& Data);
	static const FTacticalStandScenario* FindScenario(const FTacticalStandDef& Def, const FString& Id);
	static const FTacticalStandSituation* FindSituation(const FTacticalStandScenario& S, const TCHAR* Role);
	/** The layout a scenario is played on: its own, else the stand's. */
	static const FString& LayoutOf(const FTacticalStandDef& Def, const FTacticalStandScenario& S) { return S.Layout.IsEmpty() ? Def.Layout : S.Layout; }
	/** Every policy the scenario names exists in code (RobotTacticalPolicies); otherwise the first missing one. */
	static bool Implemented(const FTacticalStandScenario& S, FString& Missing);

	/** Rates and the percentile bootstrap interval (Rule.Interval, Rule.Resamples) of the mean block difference. */
	static FRobotTacticalCompare Compare(const TArray<FRobotTacticalBlock>& Blocks, const FTacticalStandVerdict& Rule, uint32 Seed);
	/** PASS: Own.Diff >= Margin, Own.Lo > 0, and in the opposing situation A no better than B (Opp.Diff <= EqualTolerance and
	 *  Opp.Hi < Margin). FAIL: Own.Hi < Margin (A cannot be Margin ahead), or Opp.Lo > EqualTolerance (A is surely better
	 *  where it should not be). Otherwise, or with too few blocks, INCONCLUSIVE. */
	static FRobotTacticalJudgement Judge(const FRobotTacticalCompare& Own, const FRobotTacticalCompare& Opposing, const FTacticalStandVerdict& Rule);
	/** The scenario is a level ladder (Kind "ladder"). */
	static bool IsLadder(const FTacticalStandScenario& S);
	/** Ladder levels in order of skill: rookie 0, veteran 1, ace 2; INDEX_NONE for anything else. */
	static int32 LadderRank(const FString& Level);
	/** A ladder's success rate over blocks, every episode of a block counted whatever its arm: RunsA and RateA are all the
	 *  episodes and their pooled rate, Diff is the mean of the block rates and Lo, Hi its percentile bootstrap interval
	 *  (Rule.Interval, Rule.Resamples). RunsB and RateB stay 0. */
	static FRobotTacticalCompare Rate(const TArray<FRobotTacticalBlock>& Blocks, const FTacticalStandVerdict& Rule, uint32 Seed);
	/** A ladder's verdict. PASS: Rate.Hi <= Ceiling (the lower level wins at most that share). FAIL: Rate.Lo > Ceiling.
	 *  Otherwise, or with fewer than Rule.MinBlocks blocks, INCONCLUSIVE. */
	static FRobotTacticalJudgement JudgeCeiling(const FRobotTacticalCompare& Rate, float Ceiling, const FTacticalStandVerdict& Rule);
	/** The scenario is an assault (Kind "assault"). */
	static bool IsAssault(const FTacticalStandScenario& S);
	/** An assault's verdict on the defence's win rate (Rate over blocks). PASS: Floor < Rate.Lo and Rate.Hi < Ceiling (the
	 *  defence has the edge and is not too strong). FAIL: Rate.Hi <= Floor (no edge), or Rate.Lo >= Ceiling (too strong).
	 *  Otherwise, or with fewer than Rule.MinBlocks blocks, INCONCLUSIVE. */
	static FRobotTacticalJudgement JudgeBand(const FRobotTacticalCompare& Rate, float Floor, float Ceiling, const FTacticalStandVerdict& Rule);
	static const TCHAR* VerdictName(ERobotTacticalVerdict Verdict);

	/** "a.exposure" -> ("a", "exposure"); also b. and enemy. False for a data knob. */
	static bool SplitPolicyKnob(const FString& Knob, FString& Who, FString& Param);
	/** "cvar.rd.AI.Cover" -> "rd.AI.Cover": a console variable, set for the run and put back after it. */
	static bool SplitCVarKnob(const FString& Knob, FString& Name);
	/** A number of the game data by its JSON path, read and written through reflection: struct fields, map entries by key,
	 *  float / int / bool values. Case is ignored, as the data loader ignores it. */
	static bool GetKnob(const FRobotDuelData& Data, const FString& Path, double& Out, FString& Error);
	static bool SetKnob(FRobotDuelData& Data, const FString& Path, double Value, FString& Error);
	/** Every number of the game data a knob reaches, by its JSON path, with its loaded value, in the data's order: struct
	 *  fields and map entries (a list is not a knob). Transient values are left out. */
	static void ListKnobs(const FRobotDuelData& Data, TArray<TPair<FString, double>>& Out);

	/** The most points one vary= grid may have. */
	static constexpr int32 MaxGridPoints = 1024;
	/** set=: "knob:value+knob:value", each value a number or "x" and a factor. False, with the reason, on anything else
	 *  or on a knob given twice. */
	static bool ParseSets(const FString& Spec, TArray<FRobotTacticalSet>& Out, FString& Error);
	/** vary=: "knob:v1/v2/v3+knob:v1/v2". A value is a number, a factor ("x0.9"), or a range "lo..hi@n": n values evenly
	 *  spaced from lo to hi, both included (n from 2 to 64; a factor range is "x0.8..x1.2@5"). One axis per knob, its
	 *  values in the order given; at most MaxGridPoints points in all. */
	static bool ParseGrid(const FString& Spec, TArray<TArray<FRobotTacticalSet>>& Axes, FString& Error);
	/** Every point of the grid: one value of each axis, the last axis turning fastest. */
	static TArray<TArray<FRobotTacticalSet>> GridPoints(const TArray<TArray<FRobotTacticalSet>>& Axes);
	/** Everything wrong with launch values for these scenarios (indices into Def.Scenarios): a data knob that does not
	 *  resolve, a console variable the game does not have, a policy knob for a parameter the policy it reaches does not
	 *  read (b. in a ladder or assault), an assault's places (x, z, r: the stand sets them), a factor on a policy knob.
	 *  Empty when they can run. */
	static TArray<FString> CheckSets(const FTacticalStandDef& Def, const TArray<int32>& Scenarios, const TArray<FRobotTacticalSet>& Sets, const FRobotDuelData& Data);
	/** What a launch value gives a knob that holds Current. */
	static double Resolve(const FRobotTacticalSet& Set, double Current) { return Set.bScale ? Current * Set.Value : Set.Value; }
};
