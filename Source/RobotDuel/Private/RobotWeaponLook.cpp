// The look of the tier II/III fusion guns on the robot: each line gets the hardware its shot needs, built from the
// same bevelled boxes and cylinders as the rest of the robot, plus glowing parts that heat up as it fires.
// Positions are in metres along the mount (X forward to the muzzle at Front, Y to the side, Z up), before scale Sc.
#include "RobotPawn.h"

#include "RobotArt.h"
#include "RobotDuelData.h"
#include "RobotProjectile.h" // FRobotShapes
#include "RobotWeaponFx.h"
#include "RobotSound.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"

namespace
{
	FLinearColor LookHex(const TCHAR* H) { return URobotDuelDataSubsystem::HexColor(H, FLinearColor::Gray); }
}

USceneComponent* FRobotWeapon::ShotMuzzle() const
{
	const FRobotRotarySpec Spec = RobotRotary::Spec(Fit);
	const int32 Index = Spec.IsRotary() ? RobotRotary::ShotBarrelIndex(Spec, Rotary.PhaseDegrees, ShotSequence)
		: RobotRotary::BarrelIndex(ShotSequence, BarrelMuzzles.Num());
	return BarrelMuzzles.IsValidIndex(Index) && IsValid(BarrelMuzzles[Index].Get()) ? BarrelMuzzles[Index].Get() : Muzzle.Get();
}

FVector FRobotWeapon::ShotOrigin() const { const auto* Tip = ShotMuzzle(); return Tip ? Tip->GetComponentLocation() : FVector::ZeroVector; }
FVector FRobotWeapon::ShotDirection() const { const auto* Tip = ShotMuzzle(); return Tip ? Tip->GetForwardVector() : FVector::ForwardVector; }

void ARobotPawn::BuildRotaryWeapon(const FFittedWeapon& W, USceneComponent* Mount, FName Zone, float Sc)
{
	const FRobotRotarySpec Spec = RobotRotary::Spec(W);
	const bool Salvage = W.Id == TEXT("basicMg"), Top = W.Def.FuseTier >= 3, Triple = Spec.Clusters > 1;
	const FLinearColor Steel = LookHex(TEXT("#454d57")), Dark = LookHex(TEXT("#191e24")), Worn = LookHex(TEXT("#777d84"));
	const FLinearColor Accent = W.Def.Col.IsEmpty() ? Pal.Accent : URobotDuelDataSubsystem::HexColor(W.Def.Col, Pal.Accent);
	const float Front = Salvage ? 1.42f : Top ? 2.02f : 1.78f;
	const float Radius = Triple ? 0.07f : Salvage ? 0.105f : Top ? 0.17f : 0.14f;
	const float BoreRadius = Triple ? 0.026f : Salvage ? 0.038f : Top ? 0.042f : 0.035f;
	const float Start = 0.52f, Length = Front - Start;
	auto Box = [&](USceneComponent* P, const FVector& At, const FVector& Size, const FLinearColor& Col)
	{ return AddBox(P, At * Sc, Size * Sc, Col, Zone); };
	auto Cyl = [&](USceneComponent* P, const FVector& At, float RadiusM, float LengthM, const FLinearColor& Col)
	{ return AddCyl(P, At * Sc, RadiusM * Sc, LengthM * Sc, Col, Zone); };
	// The receiver, cradle, belt chute and electric motor never rotate. No monolithic
	// gun mesh is put under the carrier: only the actual barrels and their clamps move.
	UStaticMeshComponent* Receiver = Box(Mount, FVector(0.03f, 0, 0), FVector(0.86f, Triple ? 0.64f : 0.46f, Triple ? 0.64f : 0.49f), W.Def.bFused ? Accent : Pal.Primary);
	NotePaint(Receiver, EPaintRole::GunBody, W.Def.bFused ? 0.f : 1.f);
	Box(Mount, FVector(-0.12f, 0, 0.27f), FVector(0.5f, 0.34f, 0.055f), W.Def.bFused ? Accent : Steel);
	Cyl(Mount, FVector(0.38f, 0, 0), Triple ? 0.29f : Radius + 0.085f, 0.25f, Steel);
	Cyl(Mount, FVector(-0.17f, 0.31f, -0.07f), Salvage ? 0.21f : 0.26f, 0.43f, Dark);
	Cyl(Mount, FVector(-0.21f, -0.3f, 0.08f), 0.1f, 0.51f, Worn);
	Box(Mount, FVector(0.05f, 0.28f, -0.18f), FVector(0.4f, 0.18f, 0.13f), Steel);
	Box(Mount, FVector(-0.04f, 0, -0.29f), FVector(0.58f, 0.27f, 0.12f), Dark);
	for (int32 I = 0; I < 3; ++I)
		Box(Mount, FVector(-0.22f + I * 0.17f, -0.236f, 0.07f), FVector(0.08f, 0.02f, 0.19f), Dark);
	TArray<TObjectPtr<USceneComponent>>& Tips = GunBarrelMuzzles.FindOrAdd(Zone);
	const int32 PerCluster = Spec.Barrels / Spec.Clusters;
	for (int32 Cluster = 0; Cluster < Spec.Clusters; ++Cluster)
	{
		// Shredder's three small cannons turn on parallel shafts linked to one drive;
		// their centres stay on the receiver rather than orbiting with a single rotor.
		const float ClusterAngle = PI * 0.5f + Cluster * 2.f * PI / Spec.Clusters;
		const FVector Centre = Triple ? FVector(Start, FMath::Cos(ClusterAngle) * 0.16f, FMath::Sin(ClusterAngle) * 0.16f) : FVector(Start, 0, 0);
		USceneComponent* Carrier = AddPivot(Mount, Centre * Sc, FName(*FString::Printf(TEXT("%s_spin_%d"), *Zone.ToString(), Cluster)));
		GunSpinners.FindOrAdd(Zone).Add(Carrier);
		for (int32 I = 0; I < PerCluster; ++I)
		{
			const float Angle = I * 2.f * PI / PerCluster;
			const FVector Radial(0, FMath::Cos(Angle) * Radius, FMath::Sin(Angle) * Radius);
			if (auto* Barrel = Cyl(Carrier, FVector(Length * 0.5f, 0, 0) + Radial, BoreRadius, Length, Dark)) Barrel->ComponentTags.Add(TEXT("RotaryBarrel"));
			Cyl(Carrier, FVector(Length - 0.075f, 0, 0) + Radial, BoreRadius * 1.22f, 0.15f, I == 0 ? Worn : Steel);
			// Bore face and tip share the same plane and inherit carrier spin and recoil.
			Cyl(Carrier, FVector(Length + 0.002f, 0, 0) + Radial, BoreRadius * 0.68f, 0.004f, FLinearColor(0.004f, 0.005f, 0.006f));
			Tips.Add(AddPivot(Carrier, (FVector(Length + 0.004f, 0, 0) + Radial) * Sc,
				FName(*FString::Printf(TEXT("%s_barrel_%d"), *Zone.ToString(), Cluster * PerCluster + I))));
			if (W.Def.Fx == TEXT("thermite"))
				AddGlowPart(Carrier, 1, (FVector(Length - 0.16f, 0, 0) + Radial) * Sc, FVector(BoreRadius * 2.5f, BoreRadius * 2.5f, 0.035f) * Sc,
					FLinearColor(1.f, 0.22f, 0.035f), Zone, 0.9f);
		}
		Cyl(Carrier, FVector(Length - 0.23f, 0, 0), Radius + BoreRadius + 0.018f, 0.065f, Steel);
		Cyl(Carrier, FVector(Length * 0.36f, 0, 0), Radius + BoreRadius + 0.012f, 0.055f, Worn);
		Cyl(Carrier, FVector(0.04f, 0, 0), Radius + BoreRadius + 0.025f, 0.12f, Dark);
		// A single index rib breaks radial symmetry so acceleration remains visible.
		Box(Carrier, FVector(Length * 0.4f, Radius + BoreRadius + 0.02f, 0), FVector(0.19f, 0.035f, 0.055f), Accent);
	}
	AddPivot(Mount, FVector(Front + 0.004f, 0, 0) * Sc, FName(*(TEXT("muzzle_") + W.Slot)));
}

void ARobotPawn::UpdateRotaryWeapon(FRobotWeapon& W, float Dt, bool bDrive, bool bOperational)
{
	const FRobotRotarySpec Spec = RobotRotary::Spec(W.Fit);
	if (!Spec.IsRotary()) return;
	if (!bOperational)
	{
		// Broken mounts and stopped matches cannot leave a powered motor behind.
		W.Rotary.Speed01 = 0.f; W.Rotary.bDrive = false;
		FRobotSound::StopRotary(W.Muzzle.Get());
		return;
	}
	W.Rotary.Tick(Dt, bDrive, Spec);
	if (const auto* Carriers = GunSpinners.Find(W.PartKey))
		for (const auto& Weak : *Carriers) if (USceneComponent* Carrier = Weak.Get())
			Carrier->SetRelativeRotation(FQuat(FVector::ForwardVector, FMath::DegreesToRadians(W.Rotary.PhaseDegrees)));
	FRobotSound::UpdateRotary(this, W.Fit.Def, W.Muzzle ? W.Muzzle->GetComponentLocation() : TorsoPos(), W.Muzzle.Get(), W.Rotary.Speed01, Dt);
}

void ARobotPawn::BuildTwinWeapon(const FFittedWeapon& W, USceneComponent* Mount, FName Zone, float Sc)
{
	const FLinearColor Steel = LookHex(TEXT("#48515a")), Dark = LookHex(TEXT("#1b2026"));
	const FLinearColor Accent = URobotDuelDataSubsystem::HexColor(W.Def.Col, Pal.Accent);
	UStaticMeshComponent* Receiver = AddBox(Mount, FVector(0.08f, 0, 0) * Sc, FVector(0.9f, 0.62f, 0.42f) * Sc, Accent, Zone);
	NotePaint(Receiver, EPaintRole::GunBody, 0.f);
	AddBox(Mount, FVector(0.02f, 0, 0.24f) * Sc, FVector(0.62f, 0.61f, 0.045f) * Sc, Accent, Zone);
	TArray<TObjectPtr<USceneComponent>>& Tips = GunBarrelMuzzles.FindOrAdd(Zone);
	for (int32 I = 0; I < 2; ++I)
	{
		const float Y = I == 0 ? -0.17f : 0.17f;
		if (auto* Barrel = AddCyl(Mount, FVector(1.08f, Y, 0) * Sc, 0.063f * Sc, 1.36f * Sc, Dark, Zone)) Barrel->ComponentTags.Add(TEXT("PhysicalBarrel"));
		AddCyl(Mount, FVector(1.7f, Y, 0) * Sc, 0.078f * Sc, 0.16f * Sc, Steel, Zone);
		AddCyl(Mount, FVector(1.782f, Y, 0) * Sc, 0.045f * Sc, 0.004f * Sc, FLinearColor(0.004f, 0.005f, 0.006f), Zone);
		Tips.Add(AddPivot(Mount, FVector(1.784f, Y, 0) * Sc, FName(*FString::Printf(TEXT("%s_barrel_%d"), *Zone.ToString(), I))));
		AddBox(Mount, FVector(-0.1f, Y * 2.f, -0.18f) * Sc, FVector(0.48f, 0.22f, 0.3f) * Sc, Steel, Zone);
	}
	AddBox(Mount, FVector(0.6f, 0, 0) * Sc, FVector(0.1f, 0.49f, 0.2f) * Sc, Steel, Zone);
	AddPivot(Mount, FVector(1.784f, 0, 0) * Sc, FName(*(TEXT("muzzle_") + W.Slot)));
}

void ARobotPawn::StopWeaponMotion()
{
	for (FRobotWeapon& W : Weapons)
	{
		W.Rotary.Speed01 = 0.f; W.Rotary.bDrive = false;
		FRobotSound::StopRotary(W.Muzzle.Get());
	}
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

void ARobotPawn::BuildFusedLook(const FFittedWeapon& Wp, USceneComponent* Mount, FName Zone, float Sc, float Front)
{
	const FWeaponDef& D = Wp.Def;
	const ERobotGunFx S = FRobotWeaponFx::Style(D);
	const bool bTop = D.FuseTier >= 3;
	const FLinearColor Steel = LookHex(TEXT("#3b4148")), Dark = LookHex(TEXT("#1d2024")), Worn = LookHex(TEXT("#5a6068"));
	const FLinearColor Acc = D.Col.IsEmpty() ? Pal.Accent : URobotDuelDataSubsystem::HexColor(D.Col, Pal.Accent);
	const float F = Front;
	auto Box = [&](USceneComponent* P, const FVector& L, const FVector& Sz, const FLinearColor& C) { return AddBox(P, L * Sc, Sz * Sc, C, Zone); };
	auto Cyl = [&](USceneComponent* P, const FVector& L, float Rad, float Len, const FLinearColor& C) { return AddCyl(P, L * Sc, Rad * Sc, Len * Sc, C, Zone); };
	auto Ring = [&](USceneComponent* P, float X, float Rad, float Th, const FLinearColor& C, float Bright) { return AddGlowPart(P, 1, FVector(X, 0, 0) * Sc, FVector(Rad * 2.f, Rad * 2.f, Th) * Sc, C, Zone, Bright); };
	switch (S)
	{
	case ERobotGunFx::Thermite:
	case ERobotGunFx::Rotary:
		// These complete weapons are constructed once by BuildRotaryWeapon.
		break;
	case ERobotGunFx::Precision:
	{
		// a long fluted barrel with cooling fins, a slotted muzzle brake, a sight with a lit lens
		Cyl(Mount, FVector(F * 0.5f + 0.25f, 0, 0), 0.05f, F * 0.95f, Dark);
		for (int32 i = 0; i < 4; ++i) Box(Mount, FVector(0.6f + i * 0.14f, 0, 0), FVector(0.025f, 0.15f, 0.15f), Steel);
		Box(Mount, FVector(F + 0.2f, 0, 0), FVector(0.22f, 0.17f, 0.11f), Steel);
		for (float Sd : { -1.f, 1.f }) Box(Mount, FVector(F + 0.2f, Sd * 0.086f, 0), FVector(0.14f, 0.01f, 0.07f), Dark);
		Box(Mount, FVector(0.1f, 0, 0.27f), FVector(0.5f, 0.09f, 0.09f), Steel);
		AddGlowPart(Mount, 1, FVector(0.36f, 0, 0.27f) * Sc, FVector(0.07f, 0.07f, 0.02f) * Sc, Acc, Zone, 3.f);
		break;
	}
	case ERobotGunFx::Dragon:
	{
		// a flared bell muzzle, a drum magazine, an igniter with a pilot flame under the muzzle
		Cyl(Mount, FVector(F + 0.05f, 0, 0), 0.13f, 0.2f, Steel);
		Cyl(Mount, FVector(F + 0.16f, 0, 0), 0.155f, 0.04f, Dark);
		AddCyl(Mount, FVector(0.15f, 0, -0.3f) * Sc, 0.19f * Sc, 0.16f * Sc, Steel, Zone, false);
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
			Ring(Mount, F + 0.05f, 0.09f, 0.04f, FLinearColor(1.f, 0.7f, 0.35f), 1.5f);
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
		AddGlowPart(Mount, 0, FVector(-0.1f, 0, 0.24f) * Sc, FVector(0.04f, 0.04f, 0.02f) * Sc, FLinearColor(1.f, 0.6f, 0.15f), Zone, 2.f);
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
			AddGlowPart(Mount, 0, FVector(-0.1f, Sd * 0.302f, 0) * Sc, FVector(0.38f, 0.01f, 0.03f) * Sc, Acc, Zone, 2.f);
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
		AddGlowPart(Mount, 1, FVector(F + 0.065f, 0, 0) * Sc, FVector(0.16f, 0.16f, 0.01f) * Sc, Acc, Zone, 3.f);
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
		for (int32 i = 0; i < Discs; ++i) Ring(Mount, 0.45f + i * 0.13f, 0.2f - i * 0.022f, 0.035f, Acc, 1.3f);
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
		AddGlowPart(Mount, 0, FVector(0.2f, 0.232f, 0.12f) * Sc, FVector(0.02f, 0.01f, 0.03f) * Sc, FLinearColor(1.f, 0.6f, 0.15f), Zone, 2.f);
		break;
	}
	default: break;
	}
}

void ARobotPawn::TickFusedLook(const FRobotWeapon& W, float /*Dt*/)
{
	const FRobotPart* Part = Parts.Find(W.PartKey);
	const bool bAlive = Part && !Part->bDestroyed && !Part->bDetached;
	const float Now = GetWorld() ? float(GetWorld()->GetTimeSeconds()) : 0.f;
	const float Since = Now - W.LastShot;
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
