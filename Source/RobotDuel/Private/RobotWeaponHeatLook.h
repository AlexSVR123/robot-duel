// Presentation heat is distinct from a weapon's remaining thermal headroom.
// These authored relative surface loads are not a temperature/combustion solver.
#pragma once
#include "CoreMinimal.h"
#include "RobotDuelTypes.h"

struct FRobotWeaponHeatLook
{
	float SourceHeat = 0.f;
	float SizeM = 0.f;
	float Strength = 0.f;
	float Life = 0.f;
	float RiseMs = 0.f;
	float Glow = 0.f;

	static FRobotWeaponHeatLook Sample(const FWeaponDef& D, float Fraction)
	{
		FRobotWeaponHeatLook Out;
		if (!FMath::IsFinite(Fraction)) return Out;
		const float H = FMath::Clamp(Fraction, 0.f, 1.f);
		if (H <= 0.f) return Out;
		float Peak = .58f, Spread = 1.f;
		if (D.Kind == TEXT("plasma")) { Peak = 1.f; Spread = 1.12f; }
		else if (D.Kind == TEXT("beam")) { Peak = .86f; Spread = 1.04f; }
		else if (D.Kind == TEXT("rail")) { Peak = .88f; Spread = 1.03f; }
		else if (D.Kind == TEXT("arc")) { Peak = .82f; Spread = 1.06f; }
		else if (D.Kind == TEXT("flame")) { Peak = .80f; Spread = 1.08f; }
		else if (D.Kind == TEXT("shell")) Peak = .66f;
		else if (D.Kind == TEXT("rocket")) { Peak = .28f; Spread = .85f; }
		Out.SourceHeat = Peak * FMath::Pow(H, 1.25f);
		const float Air = FMath::SmoothStep(.10f, 1.f, Out.SourceHeat);
		if (Air > .002f)
		{
			Out.SizeM = (.64f + .48f * FMath::Sqrt(Out.SourceHeat)) * Spread;
			Out.Strength = .014f + .078f * Air;
			Out.Life = .32f + .24f * Air;
			Out.RiseMs = .28f + .62f * Air;
		}
		Out.Glow = FMath::SmoothStep(.22f, .96f, Out.SourceHeat);
		return Out;
	}
};
