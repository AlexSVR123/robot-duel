// The look of the tier II/III fusion guns on the robot: each line gets the hardware its shot needs, built from the
// same bevelled boxes and cylinders as the rest of the robot, plus glowing parts that heat up as it fires.
// Positions are in metres along the mount (X forward to the muzzle at Front, Y to the side, Z up), before scale Sc.
#include "RobotPawn.h"

#include "RobotArt.h"
#include "RobotDuelData.h"
#include "RobotProjectile.h" // FRobotShapes
#include "RobotWeaponFx.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"

namespace
{
	FLinearColor LookHex(const TCHAR* H) { return URobotDuelDataSubsystem::HexColor(H, FLinearColor::Gray); }
}

UStaticMeshComponent* ARobotPawn::AddGlowPart(USceneComponent* Parent, int32 Shape, const FVector& LocM, const FVector& SizeM, const FLinearColor& Color, FName Zone, float Bright)
{
	UStaticMesh* Mesh = Shape == 1 ? FRobotShapes::Cylinder() : Shape == 2 ? FRobotShapes::Sphere() : FRobotShapes::Cube();
	UStaticMeshComponent* M = AddShape(Mesh, Parent, LocM, SizeM, Color, Zone, INDEX_NONE, Shape == 1 ? FRotator(-90.f, 0.f, 0.f) : FRotator::ZeroRotator);
	if (!M) return nullptr;
	M->SetCastShadow(false);
	if (FRobotArt::HasArt())
	{
		M->SetMaterial(0, FRobotArt::FxAdd(this));
		M->SetCustomPrimitiveDataVector4(0, FVector4(Color.R * Bright, Color.G * Bright, Color.B * Bright, 1.f));
	}
	GunGlows.FindOrAdd(Zone).Add(FRobotGunGlow{ M, Color, Bright });
	return M;
}

void ARobotPawn::BuildFusedLook(const FFittedWeapon& Wp, USceneComponent* Mount, FName Zone, float Sc, float Front, bool bSculpted)
{
	const FWeaponDef& D = Wp.Def;
	const ERobotGunFx S = FRobotWeaponFx::Style(D);
	const bool bTop = D.FuseTier >= 3;
	const FLinearColor Steel = LookHex(TEXT("#3b4148")), Dark = LookHex(TEXT("#1d2024")), Worn = LookHex(TEXT("#5a6068"));
	const FLinearColor Acc = D.Col.IsEmpty() ? Pal.Accent : URobotDuelDataSubsystem::HexColor(D.Col, Pal.Accent);
	const float F = Front;
	// On a sculpted gun (RobotGunArt.cpp) the hardware is already modelled: only the parts that light up are added here,
	// moved where needed so they sit on the sculpted surfaces.
	auto Box = [&](USceneComponent* P, const FVector& L, const FVector& Sz, const FLinearColor& C) -> UStaticMeshComponent* { return bSculpted ? nullptr : AddBox(P, L * Sc, Sz * Sc, C, Zone); };
	auto Cyl = [&](USceneComponent* P, const FVector& L, float Rad, float Len, const FLinearColor& C) -> UStaticMeshComponent* { return bSculpted ? nullptr : AddCyl(P, L * Sc, Rad * Sc, Len * Sc, C, Zone); };
	auto Ring = [&](USceneComponent* P, float X, float Rad, float Th, const FLinearColor& C, float Bright) { return AddGlowPart(P, 1, FVector(X, 0, 0) * Sc, FVector(Rad * 2.f, Rad * 2.f, Th * (bSculpted ? 0.35f : 1.f)) * Sc, C, Zone, Bright); }; // thin light bands on sculpted guns
	switch (S)
	{
	case ERobotGunFx::Thermite:
	case ERobotGunFx::Rotary:
	{
		// a barrel cluster on a spinning carrier, a front clamp, an ammunition drum and feed chute; thermite guns
		// glow at the barrel tips as they heat
		USceneComponent* Spin = bSculpted ? GunSpinners.FindRef(Zone).Get() : nullptr; // the sculpted cluster already turns on its own pivot
		if (!Spin)
		{
			Spin = AddPivot(Mount, FVector(0.5f, 0, 0) * Sc, FName(*(Zone.ToString() + TEXT("_fusedSpin"))));
			GunSpinners.Add(Zone, Spin);
		}
		const int32 N = bTop ? 8 : 6;
		const float Len = FMath::Max(0.6f, F - 0.5f), Rad = bTop ? 0.12f : 0.1f;
		for (int32 i = 0; i < N; ++i)
		{
			const float A = i * 2.f * PI / N;
			Cyl(Spin, FVector(Len * 0.5f, FMath::Cos(A) * Rad, FMath::Sin(A) * Rad), 0.026f, Len, Dark);
		}
		Cyl(Spin, FVector(Len - 0.12f, 0, 0), Rad + 0.04f, 0.05f, Steel);
		Cyl(Spin, FVector(Len * 0.45f, 0, 0), Rad + 0.035f, 0.04f, Steel);
		Cyl(Spin, FVector(0.05f, 0, 0), Rad + 0.05f, 0.14f, Worn);
		if (S == ERobotGunFx::Thermite) Ring(Spin, Len - 0.03f, Rad + 0.03f, 0.05f, FLinearColor(1.f, 0.35f, 0.08f), 1.2f);
		Box(Mount, FVector(-0.15f, 0, -0.34f), FVector(0.55f, 0.36f, 0.3f), Steel);
		Box(Mount, FVector(0.12f, 0, -0.2f), FVector(0.18f, 0.12f, 0.16f), Dark);
		if (bTop) Box(Mount, FVector(-0.15f, 0, 0.34f), FVector(0.5f, 0.32f, 0.26f), Steel);
		break;
	}
	case ERobotGunFx::Precision:
	{
		// a long fluted barrel with cooling fins, a slotted muzzle brake, a sight with a lit lens
		Cyl(Mount, FVector(F * 0.5f + 0.25f, 0, 0), 0.05f, F * 0.95f, Dark);
		for (int32 i = 0; i < 4; ++i) Box(Mount, FVector(0.6f + i * 0.14f, 0, 0), FVector(0.025f, 0.15f, 0.15f), Steel);
		Box(Mount, FVector(F + 0.2f, 0, 0), FVector(0.22f, 0.17f, 0.11f), Steel);
		for (float Sd : { -1.f, 1.f }) Box(Mount, FVector(F + 0.2f, Sd * 0.086f, 0), FVector(0.14f, 0.01f, 0.07f), Dark);
		Box(Mount, FVector(0.1f, 0, 0.27f), FVector(0.5f, 0.09f, 0.09f), Steel);
		if (!bSculpted) AddGlowPart(Mount, 1, FVector(0.36f, 0, 0.27f) * Sc, FVector(0.07f, 0.07f, 0.02f) * Sc, Acc, Zone, 3.f); // the sculpted optic has its own lens
		break;
	}
	case ERobotGunFx::Dragon:
	{
		// a flared bell muzzle, a drum magazine, an igniter with a pilot flame under the muzzle
		Cyl(Mount, FVector(F + 0.05f, 0, 0), 0.13f, 0.2f, Steel);
		Cyl(Mount, FVector(F + 0.16f, 0, 0), 0.155f, 0.04f, Dark);
		if (!bSculpted) AddCyl(Mount, FVector(0.15f, 0, -0.3f) * Sc, 0.19f * Sc, 0.16f * Sc, Steel, Zone, false);
		AddGlowPart(Mount, 2, FVector(F, 0, -0.13f) * Sc, FVector(0.05f) * Sc, FLinearColor(1.f, 0.45f, 0.12f), Zone, 3.f);
		break;
	}
	case ERobotGunFx::Inferno:
	case ERobotGunFx::Phoenix:
	{
		// twin pressure tanks with hoses, a nozzle with a blue pilot light; the Phoenix adds a heat shield and a hot ring
		for (float Sd : { -1.f, 1.f })
		{
			Cyl(Mount, FVector(-0.2f, Sd * 0.17f, 0.14f), 0.1f, 0.65f, S == ERobotGunFx::Phoenix ? Worn : LookHex(TEXT("#7a2a14")));
			Box(Mount, FVector(0.25f, Sd * 0.12f, 0.12f), FVector(0.4f, 0.03f, 0.03f), Dark);
		}
		AddGlowPart(Mount, 2, FVector(F + 0.02f, 0, -0.09f) * Sc, FVector(0.045f) * Sc, FLinearColor(0.25f, 0.45f, 1.f), Zone, 4.f);
		if (S == ERobotGunFx::Phoenix)
		{
			for (int32 i = 0; i < 3; ++i) Cyl(Mount, FVector(F - 0.3f + i * 0.1f, 0, 0), 0.12f, 0.025f, Worn);
			Ring(Mount, F + (bSculpted ? -0.03f : 0.05f), 0.09f, 0.04f, FLinearColor(1.f, 0.7f, 0.35f), 1.5f);
		}
		break;
	}
	case ERobotGunFx::HighExplosive:
	{
		// a thick barrel, recoil cylinders on top, a heavy double-baffle brake; the Warhammer adds a bore evacuator
		Cyl(Mount, FVector(F * 0.5f + 0.25f, 0, 0), bTop ? 0.11f : 0.09f, F * 0.95f, Dark);
		for (float Sd : { -1.f, 1.f }) Cyl(Mount, FVector(0.35f, Sd * 0.08f, 0.16f), 0.035f, 0.6f, Worn);
		Box(Mount, FVector(F + 0.22f, 0, 0), FVector(0.26f, 0.3f, 0.16f), Steel);
		for (float Sd : { -1.f, 1.f }) Box(Mount, FVector(F + 0.22f, Sd * 0.152f, 0), FVector(0.18f, 0.01f, 0.1f), Dark);
		if (bTop) Cyl(Mount, FVector(F * 0.62f, 0, 0), 0.14f, 0.3f, Steel);
		AddGlowPart(Mount, 0, FVector(-0.1f, 0, bSculpted ? 0.166f : 0.24f) * Sc, FVector(0.04f, 0.04f, 0.02f) * Sc, FLinearColor(1.f, 0.6f, 0.15f), Zone, 2.f);
		break;
	}
	case ERobotGunFx::Rail:
	{
		// rails (four on the Starfall) through a row of coil rings that glow, capacitor banks with charge strips
		const int32 Rails = bTop ? 4 : 2;
		for (int32 i = 0; i < Rails; ++i)
		{
			const float A = PI * 0.5f + i * 2.f * PI / Rails;
			Box(Mount, FVector(F * 0.55f + 0.2f, FMath::Cos(A) * 0.08f, FMath::Sin(A) * 0.08f), FVector(F * 0.95f, 0.04f, 0.04f), Dark);
		}
		const int32 Rings = bTop ? 6 : D.FireRate > 1.f ? 3 : 4;
		for (int32 i = 0; i < Rings; ++i) Ring(Mount, 0.45f + (F - 0.45f) * (i + 0.5f) / Rings, 0.15f, 0.035f, Acc, 1.6f);
		for (float Sd : { -1.f, 1.f })
		{
			Box(Mount, FVector(-0.1f, Sd * 0.24f, 0), FVector(0.5f, 0.12f, 0.24f), Steel);
			if (!bSculpted) AddGlowPart(Mount, 0, FVector(-0.1f, Sd * 0.302f, 0) * Sc, FVector(0.38f, 0.01f, 0.03f) * Sc, Acc, Zone, 2.f); // sculpted capacitor banks have lit windows
		}
		break;
	}
	case ERobotGunFx::Plasma:
	{
		// magnetic accelerator rings round the barrel and a glowing containment bottle at the breech
		Cyl(Mount, FVector(F * 0.5f + 0.2f, 0, 0), 0.05f, F * 0.9f, Dark);
		for (int32 i = 0; i < 3; ++i) Ring(Mount, 0.55f + i * (F - 0.55f) / 3.f, 0.12f, 0.04f, Acc, 1.8f);
		AddGlowPart(Mount, 2, FVector(-0.05f, 0, 0.22f) * Sc, FVector(0.16f) * Sc, Acc, Zone, 1.4f);
		Box(Mount, FVector(-0.05f, 0, 0.13f), FVector(0.22f, 0.2f, 0.05f), Steel);
		break;
	}
	case ERobotGunFx::Fusion:
	{
		// a lens housing with focusing rings, cooling fins along the body, a small fusion cell that glows
		Cyl(Mount, FVector(F, 0, 0), 0.12f, 0.12f, Steel);
		AddGlowPart(Mount, 1, FVector(F + (bSculpted ? -0.03f : 0.065f), 0, 0) * Sc, FVector(bSculpted ? 0.11f : 0.16f, bSculpted ? 0.11f : 0.16f, 0.01f) * Sc, Acc, Zone, 3.f);
		for (int32 i = 0; i < 2; ++i) Ring(Mount, F - 0.25f - i * 0.2f, 0.11f, 0.03f, Acc, 1.5f);
		for (int32 i = 0; i < 5; ++i) Box(Mount, FVector(0.1f + i * 0.1f, 0, 0.23f), FVector(0.02f, 0.26f, 0.06f), Worn);
		AddGlowPart(Mount, 2, FVector(-0.15f, 0, -0.2f) * Sc, FVector(0.12f) * Sc, Acc, Zone, 1.6f);
		break;
	}
	case ERobotGunFx::Storm:
	{
		// a tesla stack: a central rod through glowing discs that shrink toward a spherical terminal
		Cyl(Mount, FVector(F * 0.5f + 0.2f, 0, 0), 0.03f, F * 0.95f, Worn);
		const int32 Discs = bTop ? 6 : 4;
		// sculpted: the discs shrink to sit between the insulators, inside the electrodes
		for (int32 i = 0; i < Discs; ++i) Ring(Mount, bSculpted ? 0.6925f + i * 0.065f : 0.45f + i * 0.13f, bSculpted ? 0.1f - i * 0.011f : 0.2f - i * 0.022f, 0.035f, Acc, 1.3f);
		AddGlowPart(Mount, 2, FVector(F + 0.08f, 0, 0) * Sc, FVector(bTop ? 0.2f : 0.16f) * Sc, Acc, Zone, 2.f);
		break;
	}
	case ERobotGunFx::Missile:
	{
		// a launcher box with a grid of tube mouths and a seeker eye
		const int32 Cols = D.Salvo == 3 || D.Salvo >= 6 ? 3 : 2, Rows = D.Salvo == 3 ? 1 : 2;
		Box(Mount, FVector(0.15f, 0, 0.05f), FVector(0.75f, 0.16f * Cols + 0.12f, 0.16f * Rows + 0.14f), Steel);
		for (int32 r = 0; r < Rows; ++r)
			for (int32 c = 0; c < Cols; ++c)
				Cyl(Mount, FVector(0.53f, (c - (Cols - 1) * 0.5f) * 0.16f, 0.05f + (r - (Rows - 1) * 0.5f) * 0.16f), 0.06f, 0.04f, Dark);
		AddGlowPart(Mount, 2, FVector(0.53f, (Cols * 0.16f + 0.12f) * 0.5f - 0.04f, 0.05f + (Rows * 0.16f + 0.14f) * 0.5f - 0.04f) * Sc, FVector(0.04f) * Sc, FLinearColor(1.f, 0.2f, 0.15f), Zone, 3.f);
		break;
	}
	case ERobotGunFx::Artillery:
	{
		// a fat short tube on a base ring with a sight; the Earthshaker is bigger and banded
		Cyl(Mount, FVector(F * 0.5f + 0.2f, 0, 0), bTop ? 0.17f : 0.14f, F * 0.85f, Dark);
		Cyl(Mount, FVector(0.25f, 0, 0), (bTop ? 0.21f : 0.18f), 0.1f, Steel);
		if (bTop) for (int32 i = 0; i < 2; ++i) Cyl(Mount, FVector(0.6f + i * 0.35f, 0, 0), 0.19f, 0.05f, Worn);
		Box(Mount, FVector(0.1f, 0.2f, 0.12f), FVector(0.2f, 0.06f, 0.08f), Steel);
		AddGlowPart(Mount, 0, FVector(0.2f, bSculpted ? 0.204f : 0.232f, 0.12f) * Sc, FVector(0.02f, 0.01f, 0.03f) * Sc, FLinearColor(1.f, 0.6f, 0.15f), Zone, 2.f);
		break;
	}
	default: break;
	}
}

void ARobotPawn::TickFusedLook(const FRobotWeapon& W, float Dt)
{
	const FRobotPart* Part = Parts.Find(W.PartKey);
	const bool bAlive = Part && !Part->bDestroyed && !Part->bDetached;
	const float Now = GetWorld() ? float(GetWorld()->GetTimeSeconds()) : 0.f;
	const float Since = Now - W.LastShot;
	// rotary barrels spin up while the trigger is held and coast down after
	if (TWeakObjectPtr<USceneComponent>* Sp = GunSpinners.Find(W.PartKey))
		if (USceneComponent* C = Sp->Get())
		{
			float& Rate = GunSpin.FindOrAdd(W.PartKey);
			const float Target = bAlive && Since < 0.2f ? 1600.f : 0.f;
			Rate = FMath::FInterpTo(Rate, Target, Dt, Target > Rate ? 9.f : 1.6f);
			if (Rate > 1.f) C->AddLocalRotation(FRotator(0.f, 0.f, Rate * Dt));
		}
	// glowing parts: a low idle glow, rising with the gun's heat, and a pulse with each shot
	if (TArray<FRobotGunGlow>* Gs = GunGlows.Find(W.PartKey))
	{
		if (!FRobotArt::HasArt()) return;
		const float GunHeat = FMath::Clamp(W.HeatFraction(), 0.f, 1.f);
		const float Pulse = FMath::Exp(-FMath::Max(0.f, Since) * 7.f);
		const float K = bAlive ? 0.45f + 1.1f * GunHeat + 1.8f * Pulse : 0.f;
		for (const FRobotGunGlow& G : *Gs)
			if (UStaticMeshComponent* M = G.Comp.Get())
			{
				const float B = G.Bright * K * (bAlive ? FMath::FRandRange(0.94f, 1.06f) : 0.f);
				M->SetCustomPrimitiveDataVector4(0, FVector4(G.Color.R * B, G.Color.G * B, G.Color.B * B, bAlive ? 1.f : 0.f));
			}
	}
}
