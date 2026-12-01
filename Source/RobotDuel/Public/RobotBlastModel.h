#pragma once

#include "CoreMinimal.h"
#include "Engine/World.h"
#include "Components/PrimitiveComponent.h"

/** Shared gameplay approximation: compact blast core plus weak, linearly fading
 * fragments/pressure out to five authored radii. This is not an SI blast solver. */
struct FRobotBlastModel
{
	static float Reach(float CoreRadiusM)
	{
		return FMath::IsFinite(CoreRadiusM) ? FMath::Max(0.f, CoreRadiusM) * 5.f : 0.f;
	}
	static float DamageScale(float DistanceM, float CoreRadiusM)
	{
		if (!FMath::IsFinite(DistanceM) || !FMath::IsFinite(CoreRadiusM) || CoreRadiusM <= 0.f) return 0.f;
		const float X = FMath::Max(0.f, DistanceM) / CoreRadiusM;
		// Preserve the central peak and approximately the former half-radius
		// strength. The broad outer band never carries full warhead damage.
		if (X < .5f) return FMath::Lerp(1.f, .35f, X * 2.f);
		if (X < 1.f) return FMath::Lerp(.35f, .2f, (X - .5f) * 2.f);
		return .2f * FMath::Clamp((5.f - X) / 4.f, 0.f, 1.f);
	}
	static float PressureScale(float DistanceM, float CoreRadiusM, float InnerReach = 1.6f)
	{
		const float Damage = DamageScale(DistanceM, CoreRadiusM);
		if (Damage <= 0.f) return 0.f;
		const float Core = FMath::Square(FMath::Max(0.f, 1.f - DistanceM / (CoreRadiusM * InnerReach)));
		return FMath::Max(Core, Damage * .04f);
	}
	/** Ignore only the receiving object. Ignoring an arena actor would also
	 * ignore every other wall owned by that actor and let damage pass through. */
	static float Exposure(UWorld* World, const FVector& Origin, const FVector& Point,
		const AActor* Target = nullptr, const UPrimitiveComponent* ReceivingSurface = nullptr)
	{
		if (!World || Origin.ContainsNaN() || Point.ContainsNaN()) return 0.f;
		const FVector To = Point - Origin;
		if (To.SizeSquared() < 1.f) return 1.f;
		FVector U, V; To.GetSafeNormal().FindBestAxisVectors(U, V);
		const float Span = FMath::Min(20.f, float(To.Size()) * .04f);
		const FVector Offsets[] = {FVector::ZeroVector, U * Span, -U * Span, V * Span, -V * Span};
		FCollisionQueryParams Q(SCENE_QUERY_STAT(RobotBlastCover), true);
		if (ReceivingSurface) Q.AddIgnoredComponent(ReceivingSurface);
		else if (Target) Q.AddIgnoredActor(Target);
		float Visible = 0.f;
		for (const FVector& Offset : Offsets)
		{
			FHitResult Block;
			if (!World->LineTraceSingleByChannel(Block, Origin, Point + Offset, ECC_Visibility, Q)) Visible += .2f;
		}
		return FMath::Clamp(Visible, 0.f, 1.f);
	}
};
