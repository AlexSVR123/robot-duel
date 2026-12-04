// Fair information for the tactical stand's policies (RobotTacticalPolicy.h): the one place that turns what is true
// about the enemy into what a person at the controls could see or hear of it. The stand fills FRobotTacticalTruth from
// the robots and hands policies only Gate's answer; RobotDuel.Tactics.FairInformation checks that nothing else leaks.
#pragma once

#include "CoreMinimal.h"
#include "RobotTacticalPolicy.h"

/** How the observer reads the enemy's heat: the target panel (core and gun heat as numbers, the damage doll), or only
 *  what shows on the robot itself in the world (smoke, emitter glow, venting). */
enum class ERobotObserve : uint8 { Panel, Cues };

/** One enemy gun as it really is. */
struct FRobotTacticalTruthGun
{
	FString Id;
	FName Slot, Mount, Part;
	float Dps = 0.f, Range = 0.f;
	bool bEnergy = false;
	/** Its own heat 0..1 (FRobotWeapon::HeatFraction) and the thermal lock. */
	float Heat = 0.f;
	bool bLocked = false;
	/** The gun or the arm carrying it is destroyed or off. */
	bool bLost = false;
};

/** The enemy as it really is, and whether the observer has it in sight (its pilot's own perception). Only fields a
 *  person could ever see or hear are here: no hidden health, no plan, no aim. */
struct FRobotTacticalTruth
{
	/** In sight of the observer (line of sight and noticed: ARobotAIController::HasCurrentVisual). */
	bool bSees = false;
	/** Metres, and the position in the observer's scenario frame. */
	float Distance = 0.f;
	FVector2D Pos = FVector2D::ZeroVector;
	/** Seconds since any of its guns fired; large when never. */
	float LastShotAge = 1.e6f;
	/** Core heat 0..1 of its cap and the OVERHEAT state. */
	float CoreHeat = 0.f;
	bool bOverheated = false;
	/** Each part's health 0..1 (the damage doll), and the parts that are gone. */
	TMap<FName, float> Parts;
	TArray<FName> Lost;
	TArray<FRobotTacticalTruthGun> Guns;
};

namespace RobotTacticalSight
{
	/** Thresholds of the world cues, as RobotPawn.cpp (UpdateWeapons) draws them. */
	constexpr float SmokeAbove = 0.75f, GlowDull = 0.15f, GlowOrange = 0.5f, GlowWhite = 0.85f;
	/** A shot this recent counts as firing now; gunfire is heard this far (RobotVision.cpp, through walls). */
	constexpr float FiringS = 0.3f, GunfireM = 100.f;

	/** What the observer gets to know. */
	ROBOTDUEL_API FRobotTacticalEnemy Gate(const FRobotTacticalTruth& Truth, ERobotObserve Mode);
	/** Every field of a view, in a fixed order: two views that print the same carry the same information. */
	ROBOTDUEL_API FString Describe(const FRobotTacticalEnemy& Enemy);
	ROBOTDUEL_API const TCHAR* ObserveName(ERobotObserve Mode);
	/** panel, cues */
	ROBOTDUEL_API bool ParseObserve(const FString& Name, ERobotObserve& Out);
}
