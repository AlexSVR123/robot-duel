// Fighting from cover in the duel arena (docs/AI.md, "Fighting from cover"). An AI pilot that holds its range or
// kites hides from its enemy behind a solid block and steps out across the line to the enemy to shoot: out when its
// main gun is ready and it is not running hot, back after a few seconds in the enemy's sight, at once when it is hurt
// on the way out or runs hot. After a long spell in which neither robot hurts the other it gives up the cover for a
// while and goes after the enemy, so that two careful pilots do not wait each other out.
//
// Everything here is plain geometry and timing on the arena's blocks as the data describes them
// (FRobotArenaLayout::Blocks), in prototype metres (x across, z toward red, heights above the floor), so that
// RobotCoverPlanTest.cpp checks it straight from the data. ARobotAIController turns it into steering.
#pragma once

#include "CoreMinimal.h"
#include "RobotArenaLayout.h"

/** A robot's body as cover has to hide it, in metres: half its width with the arms, its top, and the height it looks
 *  from and is looked at (its torso: RobotPerception traces from the torso to the torso, cockpit and arms). */
struct FRobotCoverBody
{
	float HalfW = 1.8f;
	float Top = 5.f;
	float Eye = 4.f;
};

/** A place to fight from: Hide is out of the enemy's sight, Peek a short step across the line to the enemy from where
 *  the enemy is in sight again. Score: lower is better (the walk to Hide, how far its range is from the one wanted,
 *  and the length of the step out). */
struct FRobotCoverSpot
{
	FVector2D Hide = FVector2D::ZeroVector;
	FVector2D Peek = FVector2D::ZeroVector;
	float Score = 0.f;
};

/** What a pilot asks of a spot, in metres. */
struct FRobotCoverAsk
{
	/** The ring's radius: spots stay FRobotCoverPlan::Edge inside it. */
	float Radius = 34.f;
	/** The range from Hide to the enemy: at least, at most, and the one it would like. */
	float MinRange = 10.f;
	float MaxRange = 60.f;
	float WantRange = 25.f;
	/** The longest walk from where the pilot stands to Hide. */
	float Search = 30.f;
};

enum class ERobotCoverStep : uint8
{
	/** Not fighting from cover. */
	Off,
	/** Behind the block (or on the way there). */
	Hide,
	/** Stepped out to shoot. */
	Out
};

/** The rhythm of fighting from a spot, for one pilot. Update it every frame; Step says where the pilot should be. */
struct ROBOTDUEL_API FRobotCoverRhythm
{
	struct FRules
	{
		/** The least time behind the block, after arriving, before the next peek. */
		float Rest = 1.f;
		/** Seconds in the enemy's sight on one peek before stepping back. */
		float Exposure = 2.f;
		/** The share of its health (Health01) lost on one peek that sends it back at once. */
		float Wound = 0.08f;
		/** The longest peek, in sight or not (the enemy may have moved away). */
		float OutTimeout = 5.f;
		/** Seconds in which neither robot hurts the other before it gives up the cover, and for how long it does. */
		float Quiet = 15.f;
		float Push = 8.f;
	};
	struct FInput
	{
		float Dt = 0.f;
		/** It stands at the hide spot. */
		bool bAtHide = false;
		/** Its main gun can fire now. */
		bool bReady = true;
		/** It is running hot (core or main gun). */
		bool bHot = false;
		/** The enemy is in its sight now, and so it is in the enemy's. */
		bool bSeen = false;
		float Health = 1.f;
		/** Either robot hurt the other since the last frame. */
		bool bHurt = false;
	};

	ERobotCoverStep Step = ERobotCoverStep::Off;
	float StepT = 0.f;
	float Exposed = 0.f;
	float HealthAtOut = 1.f;
	float QuietT = 0.f;
	float PushLeft = 0.f;
	/** How often it stepped out, the seconds it spent with a spot (hiding or out), the seconds of those it stood at the
	 *  hide spot, and how often its controller gave it another spot. */
	int32 Peeks = 0;
	float InCover = 0.f;
	float AtHide = 0.f;
	int32 Spots = 0;

	void Reset() { *this = FRobotCoverRhythm(); }
	/** One frame. False: it is not fighting from cover now (it gave the cover up after a quiet spell). */
	bool Update(const FInput& In, const FRules& Rules);
	/** Leaves the spot (no spot, or the pilot is doing something else); the counters stay. */
	void Drop()
	{
		Step = ERobotCoverStep::Off;
		StepT = 0.f;
		Exposed = 0.f;
	}
	bool Pushing() const { return PushLeft > 0.f; }
};

struct ROBOTDUEL_API FRobotCoverPlan
{
	/** Spots keep this far from every block, so the AI's nudge off a wall (inside 3.1 m) leaves them where they are. */
	static constexpr float Clear = 3.2f;
	/** Spots keep this far inside the ring. */
	static constexpr float Edge = 4.f;

	/** Every sampled point of Body standing at Spot (its middle from knee to top, both sides from half height to top) is
	 *  out of sight of an eye EnemyEye metres up at Enemy. */
	static bool Hidden(const TArray<FRobotArenaLayout::FBlock>& Solids, const FVector2D& Spot, const FRobotCoverBody& Body, const FVector2D& Enemy, float EnemyEye);
	/** The straight way from From to To keeps Pad metres from every block a robot cannot step over: it can be walked
	 *  without the route grid, which closes the cells beside a block, where the spots are. */
	static bool WalkClear(const TArray<FRobotArenaLayout::FBlock>& Solids, const FVector2D& From, const FVector2D& To, float Pad = 2.6f);
	/** From an eye EyeH metres up at From, a point AtH metres up at To is in sight. */
	static bool Sees(const TArray<FRobotArenaLayout::FBlock>& Solids, const FVector2D& From, float EyeH, const FVector2D& To, float AtH);
	/** The best spot to fight the enemy at Enemy from, for a pilot standing at Me, or none. Candidates stand behind each
	 *  block at least 2 m tall, on the far side from the enemy; the peek is the shortest step (2 to 7 m) across the line to
	 *  the enemy that is clear of blocks and brings the enemy's torso into sight. */
	static TOptional<FRobotCoverSpot> Pick(const TArray<FRobotArenaLayout::FBlock>& Solids, const FRobotCoverAsk& Ask, const FVector2D& Me, const FRobotCoverBody& Body, const FVector2D& Enemy, const FRobotCoverBody& EnemyBody);
};
