// Superpower recharge: charges, cooldown and the bank of seconds earned by fighting.
// Kept free of engine state so RobotDuel.Supers.Clock can test it without a world.
#pragma once

#include "CoreMinimal.h"

struct FRobotSuperClock
{
	/** One stored use (or more for a power with several charges) is waiting. */
	static bool Ready(float Cd, int32 Charges, int32 MaxCharges)
	{
		return MaxCharges > 1 ? Charges > 0 : Cd <= 0.f;
	}

	/** Nothing left to recharge: action credit is not banked. */
	static bool Full(float Cd, int32 Charges, int32 MaxCharges)
	{
		return MaxCharges > 1 ? Charges >= MaxCharges : Cd <= 0.f;
	}

	/** The power was used: one charge goes, and the clock starts if it was not already running. */
	static void Spend(float Cooldown, int32 MaxCharges, float& Cd, int32& Charges)
	{
		if (MaxCharges > 1)
		{
			Charges = FMath::Max(0, Charges - 1);
			if (Cd <= 0.f) Cd = Cooldown;
		}
		else Cd = Cooldown;
	}

	/** Dt seconds pass. Banked credit is spent at up to Boost times real time, so the clock runs at most (1 + Boost) times as fast. */
	static void Step(float Dt, float Cooldown, int32 MaxCharges, float Boost, float& Cd, int32& Charges, float& Credit)
	{
		if (Dt <= 0.f) return;
		if (Full(Cd, Charges, MaxCharges)) { Credit = 0.f; Cd = FMath::Min(Cd, 0.f); return; }
		const float Bonus = FMath::Clamp(Credit, 0.f, Dt * FMath::Max(0.f, Boost));
		Credit -= Bonus;
		Cd -= Dt + Bonus;
		if (MaxCharges > 1 && Cd <= 0.f)
		{
			++Charges;
			// the next charge starts at once; time left over carries into it
			Cd = Charges < MaxCharges ? FMath::Max(0.01f, Cooldown + Cd) : 0.f;
			if (Charges >= MaxCharges) Credit = 0.f;
		}
		if (MaxCharges <= 1 && Cd <= 0.f) { Cd = 0.f; Credit = 0.f; }
	}

	/** Damage Amount was dealt or taken: bank Amount / Per seconds, up to Bank. */
	static void Earn(float Amount, float Per, float Bank, float Cd, int32 Charges, int32 MaxCharges, float& Credit)
	{
		if (Amount <= 0.f || Per <= 0.f || Full(Cd, Charges, MaxCharges)) return;
		Credit = FMath::Min(Credit + Amount / Per, FMath::Max(0.f, Bank));
	}
};
