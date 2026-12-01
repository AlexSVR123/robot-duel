#pragma once

#include "CoreMinimal.h"

struct FWeaponDef;

/** Shared flight and delivery model. Authored Range is an effective-use distance, never a kill radius.
 * Drag is a linearized game approximation; damage follows remaining kinetic energy, not metres alone. */
struct ROBOTDUEL_API FRobotBallistics
{
	static bool Unlimited(const FWeaponDef& D);
	static float BurnSeconds(const FWeaponDef& D);
	static bool Powered(const FWeaponDef& D,float Age);
	/** Metres, m/s, simulation seconds. Splits a step at rocket motor burnout. */
	static void Advance(const FWeaponDef& D,float Age,float Dt,FVector& Position,FVector& Velocity);
	/** Initial-velocity distance and gravitational drop used by the same intercept/cover solver. */
	static void Trajectory(const FWeaponDef& D,float Time,float& Distance,float& Drop);
	static float EnergyEfficiency(const FWeaponDef& D,float DistanceM);
	static float KineticEfficiency(const FWeaponDef& D,float DistanceM);
	/** Query reaches the loaded scene and all combatants; independent of weapon effective range. */
	static float SceneReachM(const UObject* Context,const FVector& Origin);
	/** Remove only missed rounds travelling irreversibly away from the loaded combat area. */
	static bool OutsideScene(const UObject* Context,const FVector& Position,const FVector& Velocity,bool Homing);
};
