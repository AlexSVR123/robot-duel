#include "RobotPlasmaFx.h"

#include "RobotDuelTypes.h"
#include "RobotFx.h"
#include "RobotNet.h"
#include "RobotScars.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/HitResult.h"

// Units: positions in cm, sizes in metres, velocities in m/s (as in RobotFx).

namespace
{
	float Rnd(float A, float B) { return FMath::FRandRange(A, B); }
	FLinearColor Lit(const FLinearColor& C, float WhiteMix, float Bright)
	{
		FLinearColor O = FMath::Lerp(C, FLinearColor::White, WhiteMix) * Bright;
		O.A = 1.f;
		return O;
	}
	// what a cooling melt looks like on its way out: orange, then dull red
	const FLinearColor Orange(1.f, 0.42f, 0.08f), DullRed(0.75f, 0.1f, 0.02f);
}

void FRobotPlasmaFx::Splat(const UObject* W, const FLinearColor& Col, float SizeM, const FHitResult& Hit, const FVector& InDir, float Scale, bool bRobot)
{
	FRobotNetFxScope NetRec(W, [&]{
		FRobotNetEvent E(ERobotNetEv::PlasmaSplat);
		E.SetA(Hit.ImpactPoint).SetN(Hit.ImpactNormal).SetB(InDir.GetSafeNormal() * 1000.f).SetCol(Col).SetF(0, Scale).SetF(1, SizeM).SetFlag(FRobotNetEvent::FB1, bRobot);
		return E; });
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H) return;
	const float K = FMath::Clamp(Scale, 0.1f, 1.f);
	// the landed mass, as a diameter: a part of the bolt is a smaller lump
	const float S = FMath::Clamp(SizeM, 0.1f, 1.2f) * FMath::Pow(K, 1.f / 3.f);
	const FVector N = FVector(Hit.ImpactNormal).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	const FVector Dir = InDir.GetSafeNormal(UE_SMALL_NUMBER, -N);
	const FVector Pt = FVector(Hit.ImpactPoint);
	const float Slant = 1.f - FMath::Clamp(float(-FVector::DotProduct(Dir, N)), 0.f, 1.f); // 0 head-on, 1 skimming
	FVector Along = FVector::VectorPlaneProject(Dir, N).GetSafeNormal();
	if (Along.IsNearlyZero()) Along = FVector::CrossProduct(N, FMath::Abs(N.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
	const FVector Side = FVector::CrossProduct(N, Along).GetSafeNormal();
	const FQuat Flat = FRotationMatrix::MakeFromZX(N, Along).ToQuat(); // Z out of the surface, X along the flight over it
	const float Detail = H->FineDetail();

	// the ball flattens against the face and smears on in the direction it was going
	{
		FRobotParticle P;
		P.Pos = Pt + N * (S * 18.f) + Along * (Slant * S * 30.f);
		P.Rot = Flat;
		P.Size0 = FVector(S * 0.9f, S * 0.9f, S * 0.8f);
		P.Size1 = FVector(S * (2.3f + 1.4f * Slant), S * 2.3f, S * 0.1f);
		P.Color0 = Lit(Col, 0.65f, 9.f);
		P.Color1 = Lit(Orange, 0.f, 2.5f);
		P.Alpha0 = 0.95f; P.Hold = 0.2f;
		P.Life = 0.34f;
		H->Spawn(P);
	}
	// the print it leaves: bright at first, then orange, then a dull red that takes a few seconds to go out.
	// On a robot the melted patch below does this instead, because it has to ride on the moving part.
	if (!bRobot)
	{
		FRobotParticle P;
		P.Pos = Pt + N * 1.5f + Along * (Slant * S * 35.f);
		P.Rot = Flat;
		P.Size0 = FVector(S * (2.f + 1.2f * Slant), S * 2.f, 0.012f);
		P.Size1 = FVector(S * (1.5f + 0.9f * Slant), S * 1.5f, 0.012f);
		P.Color0 = Lit(Orange, 0.15f, 3.2f);
		P.Color1 = Lit(DullRed, 0.f, 0.5f);
		P.Alpha0 = 0.85f; P.FadeIn = 0.08f; P.Hold = 0.15f;
		P.Life = Rnd(2.4f, 3.2f) * (0.6f + 0.4f * K);
		H->Spawn(P);
	}
	// heavy drops thrown off the edge: they arc, stretch into short strings and cool as they fall
	const int32 Drops = FMath::Clamp(FMath::RoundToInt((4.f + 5.f * K) * Detail), 2, 9);
	for (int32 I = 0; I < Drops; ++I)
	{
		const float A = Rnd(0.f, 2.f * PI);
		const FVector Out = (N * Rnd(0.5f, 1.3f) + (Along * FMath::Cos(A) + Side * FMath::Sin(A)) * Rnd(0.5f, 1.2f) + Along * (1.6f * Slant)).GetSafeNormal();
		FRobotParticle P;
		P.Pos = Pt + N * 4.f;
		P.Vel = Out * Rnd(1.8f, 5.5f);
		P.Gravity = 9.8f; P.Drag = 0.5f; P.bFloor = true;
		const float D = S * Rnd(0.1f, 0.22f);
		P.Size0 = FVector(D); P.Size1 = FVector(D * 0.45f);
		P.Stretch = 0.022f;
		P.Color0 = Lit(Col, 0.45f, 7.f);
		P.Color1 = Lit(DullRed, 0.f, 1.2f);
		P.Hold = 0.25f;
		P.Life = Rnd(0.5f, 1.05f);
		H->Spawn(P);
	}
	// on a wall or a robot's side some of it creeps down before it sets
	if (FMath::Abs(N.Z) < 0.6f)
	{
		const FVector Down = FVector::VectorPlaneProject(FVector(0.f, 0.f, -1.f), N).GetSafeNormal();
		const int32 Runs = FMath::Clamp(FMath::RoundToInt((1.f + 2.f * K) * Detail), 1, 3);
		for (int32 I = 0; I < Runs; ++I)
		{
			FRobotParticle P;
			P.Pos = Pt + N * 2.5f + Side * Rnd(-0.5f, 0.5f) * S * 60.f + Down * Rnd(0.f, 0.3f) * S * 60.f;
			P.Vel = Down * Rnd(0.15f, 0.45f);
			P.Drag = 0.9f;
			const float D = S * Rnd(0.1f, 0.16f);
			P.Size0 = FVector(D); P.Size1 = FVector(D * 0.4f);
			P.Stretch = 0.35f;
			P.Color0 = Lit(Col, 0.3f, 4.5f);
			P.Color1 = Lit(DullRed, 0.f, 0.6f);
			P.Hold = 0.2f;
			P.Life = Rnd(bRobot ? 0.6f : 1.1f, bRobot ? 1.f : 2.f);
			H->Spawn(P);
		}
	}
	// the melted patch: a centre and two lobes, so the mark is not a neat circle. It glows, cools and stays.
	if (UPrimitiveComponent* C = Hit.GetComponent())
		if (ARobotScars* Sc = ARobotScars::Get(W))
		{
			const bool bMetal = bRobot || C->ComponentHasTag(TEXT("Metal"));
			auto Patch = [&](const FVector& At, float Heat, float Grow)
			{
				Sc->AddMelt(C, At, N, Dir, Heat, 0.02f, bMetal); // starts the scar
				Sc->AddMelt(C, At, N, Dir, Heat, Grow, bMetal); // one dwell: it widens and heats through
			};
			Patch(Pt, 1.f, 0.9f * K + 0.2f);
			if (K > 0.3f)
			{
				const float A = Rnd(0.f, 2.f * PI), Reach = (bMetal ? 9.f : 12.f) * (0.8f + 0.5f * Slant);
				Patch(Pt + (Along * FMath::Cos(A) + Side * FMath::Sin(A)) * Reach + Along * (Slant * Reach), 0.7f, 0.6f * K);
				Patch(Pt - (Along * FMath::Cos(A + 1.1f) + Side * FMath::Sin(A + 1.1f)) * Reach * 0.9f, 0.6f, 0.45f * K);
			}
		}
	// a thin curl of smoke off the hot spot
	FRobotFx::Smoke(W, Pt + N * 15.f, 0.3f * S + 0.12f, 1.3f, 0.3f, N * 0.5f + FVector(0.f, 0.f, 0.7f));
	H->Flash(Pt + N * 25.f, Lit(Orange, 0.2f, 1.f), 1.2f * K, 2.5f, 0.45f);
}

void FRobotPlasmaFx::Shed(const UObject* W, const FLinearColor& Col, const FVector& Pos, const FVector& VelMs, float SizeM)
{
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H) return;
	FRobotParticle P;
	P.Pos = Pos;
	P.Vel = VelMs * Rnd(0.25f, 0.55f) + FMath::VRand() * Rnd(0.4f, 1.6f);
	P.Gravity = 5.f; P.Drag = 1.8f; P.bFloor = true;
	const float D = FMath::Max(0.015f, SizeM * Rnd(0.1f, 0.2f));
	P.Size0 = FVector(D); P.Size1 = FVector(D * 0.3f);
	P.Stretch = 0.012f;
	P.Color0 = Lit(Col, 0.4f, 6.f);
	P.Color1 = Lit(Orange, 0.f, 1.f);
	P.Life = Rnd(0.18f, 0.4f);
	H->Spawn(P);
}

void FRobotPlasmaFx::MuzzleGrains(const UObject* W, const FVector& Muzzle, const FVector& InDir, float SpeedMs, float Damage)
{
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H) return;
	const FVector Dir = InDir.GetSafeNormal();
	if (Dir.IsNearlyZero()) return;
	// a bigger charge leaves a little more unburnt powder
	const int32 Grains = FMath::Clamp(1 + int32(Rnd(0.f, 1.2f + FMath::Min(Damage, 80.f) / 40.f)), 1, 3);
	for (int32 I = 0; I < Grains; ++I)
	{
		FRobotParticle P;
		P.Shape = ERobotFxShape::Cube;
		P.Pos = Muzzle + Dir * Rnd(5.f, 25.f);
		// they leave with the gas, much slower than the bullet, and the air stops them within a few metres
		P.Vel = FMath::VRandCone(Dir, FMath::DegreesToRadians(Rnd(3.f, 9.f))) * FMath::Clamp(SpeedMs * Rnd(0.06f, 0.16f), 12.f, 60.f);
		P.Gravity = 9.8f; P.Drag = Rnd(5.f, 8.f); P.bFloor = true;
		const float Th = Rnd(0.006f, 0.011f);
		P.Size0 = FVector(Th * 2.5f, Th, Th); P.Size1 = FVector(Th, Th * 0.4f, Th * 0.4f);
		P.Stretch = 0.01f;
		P.Color0 = Lit(FLinearColor(1.f, 0.72f, 0.3f), 0.25f, 7.f);
		P.Color1 = Lit(FLinearColor(1.f, 0.25f, 0.04f), 0.f, 1.5f);
		P.Hold = 0.2f;
		P.Life = Rnd(0.14f, 0.38f);
		H->Spawn(P);
	}
}
