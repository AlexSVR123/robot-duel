// Cosmetic metal ejecta only. These bounded proxies never feed damage or ricochet decisions.
#pragma once
#include "CoreMinimal.h"
class UWorld;

namespace RobotMetalSparks
{
	struct FProfile
	{
		FVector Normal = FVector::UpVector, Axis = FVector::UpVector;
		float Incidence = 1.f, Grazing = 0.f;
		float MeanSpeed = 10.f, Life = .15f, Spread = .8f, Thickness = .003f;
		int32 Count = 6;
	};

	/** Direction is the incoming contact direction; SpeedMs is measured projectile
	 *  speed after drag/gravity, or zero for a hitscan/legacy event. DamageProxy is
	 *  delivered game energy, not joules or a second physical damage calculation. */
	inline FProfile Build(const FVector& Direction, const FVector& SurfaceNormal, float SpeedMs, float DamageProxy, bool bRicochet)
	{
		FProfile P;
		P.Normal = SurfaceNormal.ContainsNaN() ? FVector::UpVector : SurfaceNormal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
		FVector Dir = Direction.ContainsNaN() ? -P.Normal : Direction.GetSafeNormal(UE_SMALL_NUMBER, -P.Normal);
		if (FVector::DotProduct(Dir, P.Normal) > 0.f) P.Normal *= -1.f;
		P.Incidence = FMath::Clamp(float(-FVector::DotProduct(Dir, P.Normal)), 0.f, 1.f);
		P.Grazing = 1.f - P.Incidence * P.Incidence;
		FVector Tangent = FVector::VectorPlaneProject(Dir, P.Normal).GetSafeNormal();
		if (Tangent.IsNearlyZero()) Tangent = FVector::CrossProduct(P.Normal, FMath::Abs(P.Normal.Z) < .9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		const FVector Reflected = FMath::GetReflectionVector(Dir, P.Normal).GetSafeNormal();
		P.Axis = bRicochet ? Reflected : (Tangent * (1.8f * P.Grazing) + P.Normal * (1.f - .93f * P.Grazing)).GetSafeNormal();
		const float Energy = FMath::Sqrt(FMath::Clamp(FMath::IsFinite(DamageProxy) ? DamageProxy / 24.f : .12f, .06f, 4.f));
		// A measured speed changes the spray, with a sublinear response and hard
		// ceiling. Hitscan/old network events retain a bounded energy-only fallback.
		const float Speed = FMath::IsFinite(SpeedMs) && SpeedMs > 0.f ? FMath::Pow(FMath::Clamp(SpeedMs / 220.f, .08f, 5.f), .35f) : 1.f;
		P.MeanSpeed = FMath::Clamp((5.f + 9.f * Energy) * Speed * (.75f + .5f * P.Grazing), 2.f, 42.f);
		P.Life = FMath::Clamp(.09f + .055f * Energy + .025f * Speed + .025f * P.Grazing, .09f, .29f);
		P.Spread = bRicochet ? .08f + .10f * P.Incidence : FMath::Lerp(.95f, .12f, P.Grazing);
		P.Thickness = FMath::Clamp(.0025f * FMath::Sqrt(Energy), .0018f, .0045f);
		P.Count = FMath::Clamp(FMath::RoundToInt(3.f + 5.f * Energy + 4.f * P.Grazing), 4, 20);
		return P;
	}

	inline FVector SampleDirection(const FProfile& P, FRandomStream& Random)
	{
		FVector Right, Up;
		P.Axis.FindBestAxisVectors(Right, Up);
		const float Azimuth = Random.FRandRange(-PI, PI);
		const float Cos = FMath::Lerp(1.f, FMath::Cos(P.Spread), Random.FRand());
		const float Sin = FMath::Sqrt(FMath::Max(0.f, 1.f - Cos * Cos));
		FVector Out = P.Axis * Cos + (Right * FMath::Cos(Azimuth) + Up * FMath::Sin(Azimuth)) * Sin;
		const float Into = FVector::DotProduct(Out, P.Normal);
		if (Into < 0.f) Out -= 2.f * Into * P.Normal;
		return Out.GetSafeNormal(UE_SMALL_NUMBER, P.Normal);
	}

	void Spawn(const UObject* WorldContext, const FVector& Pos, const FVector& Direction, const FVector& Normal,
		float DamageProxy, bool bRicochet, float IncomingSpeedMs);
#if !UE_BUILD_SHIPPING
	/** A quiet review clears the host as well, so its local reservation ledger must start empty. */
	void ResetReviewBudget(UWorld* World);
	void Preview(UWorld* World, bool bCapture, bool bVideo, bool bQuit);
#endif
}
