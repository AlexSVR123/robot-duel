// A plasma bolt as a body with a size: how its shape settles in flight, and how a bolt that only clips a robot
// with its edge divides. Pure numbers (no world, no randomness), shared by the projectile and its checks.
//
//   Shape   the bolt is pinched off at the muzzle as a drop with a tail. The sheath pulls it round within a
//           fraction of a second, with a small, quickly damped wobble. Its volume stays the same throughout.
//   Graze   the bolt is sampled at its centre and at four points on its rim. The share of samples that meet the
//           robot stays on it; the rest flies on as a loose spray. Breaking the sheath costs energy, so the spray
//           always carries less than the part that missed.
#pragma once

#include "CoreMinimal.h"

namespace RobotPlasma
{
	/** Seconds for the drop to draw most of the way into a ball. */
	constexpr float SettleSeconds = 0.16f;
	/** Rim sample distance from the centre line, as a fraction of the bolt's radius. */
	constexpr float RimFraction = 0.8f;
	/** Samples across the bolt: its centre and four rim points. */
	constexpr int32 Samples = 5;
	/** Share of the missing part's energy that survives the sheath breaking and flies on. */
	constexpr float SprayKeeps = 0.7f;

	struct FShape
	{
		/** Along the flight and across it, as multiples of the settled ball's diameter. */
		float Length = 1.f, Width = 1.f;
		/** 1 = the full tail of a drop that has just left the muzzle, 0 = none. */
		float Tail = 0.f;
	};

	/** The bolt's shape this long after it left the muzzle. Length x Width x Width is always 1. */
	inline FShape ShapeAt(float AgeSeconds)
	{
		const float Age = FMath::Max(0.f, AgeSeconds);
		FShape S;
		S.Tail = FMath::Exp(-Age / SettleSeconds);
		const float Wobble = 0.07f * FMath::Exp(-Age / 0.3f) * FMath::Sin(Age * 30.f);
		S.Length = FMath::Max(0.8f, 1.f + 0.85f * S.Tail + Wobble);
		S.Width = 1.f / FMath::Sqrt(S.Length);
		return S;
	}

	/** A loose spray never settles: it keeps pulsing as it comes apart. Phase tells the lumps apart. */
	inline FShape SprayShapeAt(float AgeSeconds, float Phase)
	{
		FShape S;
		S.Length = 1.f + 0.3f * FMath::Sin(FMath::Max(0.f, AgeSeconds) * 38.f + Phase);
		S.Width = 1.f / FMath::Sqrt(S.Length);
		return S;
	}

	/** Bolt radius in metres from the gun's authored bolt size (a diameter). */
	inline float RadiusM(float SizeM) { return FMath::Clamp(SizeM * 0.5f, 0.05f, 0.6f); }

	struct FSplit
	{
		/** Share of the bolt's energy left on the robot it clipped. */
		float Stuck = 1.f;
		/** Share that flies on as spray. Stuck + Carried is at most 1. */
		float Carried = 0.f;
		bool bGraze = false;
	};

	/** Hits = how many of the samples met the robot (0 = a clean miss, Samples = a full hit). */
	inline FSplit Split(int32 Hits)
	{
		FSplit S;
		const int32 H = FMath::Clamp(Hits, 0, Samples);
		if (H == 0) { S.Stuck = 0.f; return S; }
		if (H == Samples) return S;
		S.bGraze = true;
		S.Stuck = float(H) / float(Samples);
		S.Carried = (1.f - S.Stuck) * SprayKeeps;
		return S;
	}
}
