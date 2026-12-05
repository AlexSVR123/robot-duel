// The tactical stand's policies (docs/TACTICS.md, "The tactical stand"): what a scripted pilot decides to do in a
// scenario, as opposed to how well it does it, which stays with the AI level that flies it (aim error, reaction).
//
// Fair information. A policy sees the fight only through FRobotTacticalView: its own robot as its own HUD shows it, and
// the enemy as a person at the controls could see or hear it (RobotTacticalSight.h builds that view and is tested).
// This header and RobotTacticalPolicy.cpp may include nothing but CoreMinimal.h and each other, and may not name the
// robot, the pilot, the world or the data; Tools/check_repository.py and RobotDuel.Tactics.FairInformation check that.
//
// Positions are in the situation's frame: prototype metres, x across and z toward the side the subject faces, as if the
// subject played blue. Both robots of an episode see the same frame; when the subject plays red the stand mirrors it.
#pragma once

#include "CoreMinimal.h"

/** One of the enemy's guns as the observer knows it. The kit is public (both robots are on show before a test duel), so
 *  the gun, where it sits and its codex numbers are always known; its state only while the enemy is in sight. */
struct FRobotTacticalGun
{
	FString Id;
	/** armL, armR, shoulderL, shoulderR */
	FName Slot;
	/** The part to shoot to take the gun away: the arm for a gun on an arm, else the gun itself. */
	FName Mount;
	/** The gun's own part (w_armL ...). */
	FName Part;
	/** Codex numbers: damage x pellets x salvo x rate per second, and the authored range in metres. */
	float Dps = 0.f, Range = 0.f;
	bool bEnergy = false;
	/** Seen gone: the gun or the arm carrying it is destroyed or off. Only set while the enemy is in sight. */
	bool bLost = false;
	/** The target panel's gun row (RobotHudIcons.cpp): heat 0..1 (< 0: no panel) and the red "locked" state. */
	float Heat = -1.f;
	bool bLocked = false;
	/** World cues (RobotPawn.cpp, UpdateWeapons): smoke at the muzzle above 75% heat; an energy gun's emitter glow
	 *  (0 none, 1 dull red, 2 orange, 3 white hot); the hot gas an energy gun vents while it is locked. */
	bool bSmoke = false;
	int32 Glow = 0;
	bool bVent = false;
};

/** The enemy as the observer sees and hears it now. */
struct FRobotTacticalEnemy
{
	/** In sight of the observer's own eyes (line of sight and noticed, RobotPerception). Everything below that is not
	 *  marked otherwise is only filled while it is. */
	bool bVisible = false;
	/** Situation frame, metres. */
	FVector2D Pos = FVector2D::ZeroVector;
	float Dist = -1.f;
	/** A shot left one of its guns in the last moment: seen (muzzle flash), or heard (gunfire carries about 100 m,
	 *  through walls; set whether or not it is in sight). */
	bool bFiringSeen = false, bFiringHeard = false;
	/** Every gun of its kit, in a fixed order (always filled; state as above). */
	TArray<FRobotTacticalGun> Guns;
	/** Parts seen gone (an arm, a leg, a gun). */
	TArray<FName> Lost;
	/** The target panel (RobotDuelHUD.cpp, DrawRobotPanel), in the "panel" observation only: core heat bar and the
	 *  OVERHEAT label, and the damage doll (each part's health 0..1). */
	bool bPanel = false;
	float CoreHeat = -1.f;
	bool bOverheated = false;
	TMap<FName, float> Parts;
};

/** One of the observer's own guns, as its own HUD shows it. */
struct FRobotTacticalOwnGun
{
	FString Id;
	FName Slot;
	bool bAlive = true;
	/** It would fire if the trigger were pulled now: cooled down, recovered, heat room in the gun and the core. */
	bool bReady = false;
	/** Seconds since the fight began when it last fired; < 0: not yet. */
	float LastShot = -1.f;
	float Heat = 0.f;
	/** Damage per trigger pull (damage x pellets x salvo) and per second. */
	float Alpha = 0.f, Dps = 0.f;
	/** Damage of one round (damage x pellets): what lands in the moment a peek is out. */
	float Shot = 0.f;
};

struct FRobotTacticalSelf
{
	FVector2D Pos = FVector2D::ZeroVector;
	bool bAlive = true;
	float Health = 1.f, Core = 1.f;
	/** Seconds since a round of the enemy hit it or passed close by; large when never. */
	float UnderFireAge = 1.e6f;
	TArray<FRobotTacticalOwnGun> Guns;
	/** Its frame and legs can kneel now, and how far down it is: 0 standing, 1 down on both knees (the pilot feels it). */
	bool bCanKneel = false;
	float Kneel = 0.f;
};

struct FRobotTacticalView
{
	/** Seconds since the fight began (< 0 before it), and this frame's step. */
	float Time = -1.f, Dt = 0.f;
	FRobotTacticalSelf Self;
	FRobotTacticalEnemy Enemy;
};

/** What the policy wants this frame. Unset fields leave the pilot's own choice. */
struct FRobotTacticalOrder
{
	/** Walk here (situation frame, metres) and stop within Arrive metres. The pilot still faces and fights the enemy
	 *  when it is in sight. */
	TOptional<FVector2D> MoveTo;
	float Arrive = 1.2f;
	/** The enemy's part to aim at (torso, armL, w_shoulderR ...); None: the pilot's own pick. */
	FName Zone = NAME_None;
	bool bHoldFire = false;
	/** Fire past the AI level's heat limit: long bursts until the guns lock. */
	bool bIgnoreHeatLimit = false;
	/** Go down on both knees (true) or get up (false). Unset: stand. A robot stops before it goes down, and its guns are
	 *  silent while it goes down or gets up. */
	TOptional<bool> Kneel;
};

class IRobotTacticalPolicy
{
public:
	virtual ~IRobotTacticalPolicy() = default;
	/** Every frame of the fight. Out starts empty. */
	virtual void Think(const FRobotTacticalView& View, FRobotTacticalOrder& Out) = 0;
	/** What it did in the episode, for the episode row: "peeks=3 first_peek_s=1.2". */
	virtual FString Notes() const { return FString(); }
};

namespace RobotTacticalPolicies
{
	/** ai (no orders: the plain AI), push (walks at the enemy and fights in the open), anchor, stand, peek, core,
	 *  disarm, bait, kneel, assault (an assault's attackers: go for the objective). */
	ROBOTDUEL_API TArray<FString> Ids();
	ROBOTDUEL_API bool Exists(const FString& Id);
	/** The parameters a policy reads; the stand's data check refuses any other. */
	ROBOTDUEL_API TArray<FString> ParamNames(const FString& Id);
	/** Parameters the policy cannot do without. */
	ROBOTDUEL_API TArray<FString> RequiredParams(const FString& Id);
	/** A fresh policy for one robot in one episode; null for an unknown id. */
	ROBOTDUEL_API TSharedPtr<IRobotTacticalPolicy> Make(const FString& Id, const TMap<FString, float>& Params);
}
