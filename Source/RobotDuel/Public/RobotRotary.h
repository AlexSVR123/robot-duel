// Physical drive model shared by authority, prediction, presentation and automation.
#pragma once

#include "CoreMinimal.h"
#include "RobotDuelTypes.h"

struct FRobotRotarySpec
{
	int32 Barrels = 0;
	int32 Clusters = 1;
	float FullSpeedDegrees = 0.f;
	float SpinUpSeconds = 0.45f;
	float CoastSeconds = 0.9f;
	float ReadyFraction = 0.6f;
	bool IsRotary() const { return Barrels > 1; }
};

struct FRobotRotaryState
{
	float Speed01 = 0.f;
	float PhaseDegrees = 0.f;
	bool bDrive = false;
	void Tick(float Dt, bool bWantsDrive, const FRobotRotarySpec& Spec);
	bool IsReady(const FRobotRotarySpec& Spec) const { return !Spec.IsRotary() || Speed01 + KINDA_SMALL_NUMBER >= Spec.ReadyFraction; }
	void Reset() { Speed01 = PhaseDegrees = 0.f; bDrive = false; }
};

namespace RobotRotary
{
	/** Architecture, not fire rate: a fast precision MG is still a fixed barrel. */
	ROBOTDUEL_API FRobotRotarySpec Spec(const FWeaponDef& Def, const FString& Id);
	inline FRobotRotarySpec Spec(const FFittedWeapon& Fit) { return Spec(Fit.Def, Fit.Id); }
	inline int32 BarrelIndex(uint32 ShotSequence, int32 Count) { return Count > 0 ? int32(ShotSequence % uint32(Count)) : INDEX_NONE; }
	/** Bore passing the fixed upper firing station, including the phase accumulated during spin-up. */
	ROBOTDUEL_API int32 FiringBarrelIndex(float PhaseDegrees, int32 Count);
	ROBOTDUEL_API int32 ShotBarrelIndex(const FRobotRotarySpec& Spec, float PhaseDegrees, uint32 ShotSequence);
}
