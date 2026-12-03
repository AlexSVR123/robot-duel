#include "RobotWeaponFx.h"
#include "RobotNet.h"
#include "RobotVillageScenery.h"

#include "RobotCombat.h"
#include "RobotDuelData.h"
#include "RobotFx.h"
#include "RobotScars.h"
#include "RobotNiagaraFire.h"
#include "RobotGunFeel.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/HitResult.h"
#include "Engine/World.h"

// See RobotWeaponFx.h for what each style shows. Units: positions in cm, sizes in metres, velocities in m/s.

namespace
{
	float R(float A, float B) { return FMath::FRandRange(A, B); }
	bool Chance(float P) { return FMath::FRand() < P; }
	FLinearColor Hot(const FLinearColor& C, float WhiteMix, float Bright)
	{
		FLinearColor O = FMath::Lerp(C, FLinearColor::White, WhiteMix) * Bright;
		O.A = 1.f;
		return O;
	}
	FLinearColor GunCol(const FWeaponDef& D, const FLinearColor& Fallback) { return URobotDuelDataSubsystem::HexColor(D.Col, Fallback); }
	void Basis(const FVector& Dir, FVector& Right, FVector& Up)
	{
		Right = FVector::CrossProduct(FVector::UpVector, Dir);
		if (Right.SizeSquared() < 1e-4f) Right = FVector::RightVector;
		Right.Normalize();
		Up = FVector::CrossProduct(Dir, Right).GetSafeNormal();
	}
	FVector Cone(const FVector& Dir, float HalfDeg) { return FMath::VRandCone(Dir.GetSafeNormal(), FMath::DegreesToRadians(HalfDeg)); }

	/** A glowing puff. */
	void Glow(ARobotFxHost* H, const FVector& Pos, const FVector& Vel, float S0, float S1, const FLinearColor& C0, const FLinearColor& C1, float Life,
		float Drag = 0.f, float Gravity = 0.f, bool bFloor = false)
	{
		FRobotParticle P;
		P.Pos = Pos; P.Vel = Vel; P.Drag = Drag; P.Gravity = Gravity; P.bFloor = bFloor;
		P.Size0 = FVector(S0); P.Size1 = FVector(S1);
		P.Color0 = C0; P.Color1 = C1; P.Life = Life;
		H->Spawn(P);
	}
	/** A spark or droplet smeared along its velocity. */
	void Streak(ARobotFxHost* H, const FVector& Pos, const FVector& Vel, float Th, const FLinearColor& C0, const FLinearColor& C1, float Life,
		float Gravity = 9.8f, float Drag = 1.f, float Stretch = 0.016f, bool bFloor = true)
	{
		FRobotParticle P;
		P.Shape = ERobotFxShape::Cube;
		P.Pos = Pos; P.Vel = Vel; P.Gravity = Gravity; P.Drag = Drag; P.bFloor = bFloor;
		P.Size0 = FVector(Th * 2.5f, Th, Th); P.Size1 = FVector(Th, Th * 0.4f, Th * 0.4f);
		P.Stretch = Stretch;
		P.Color0 = C0; P.Color1 = C1; P.Life = Life;
		H->Spawn(P);
	}
	/** A tongue of flame or gas from Base along Dir: grows from L0 to L1 metres while it fades. */
	void Jet(ARobotFxHost* H, const FVector& Base, const FVector& Dir, float L0, float L1, float W0, float W1, const FLinearColor& C0, const FLinearColor& C1, float Life, bool bRound = false)
	{
		FRobotParticle P;
		P.Shape = bRound ? ERobotFxShape::Sphere : ERobotFxShape::Cube;
		P.Pos = Base + Dir * (L0 + L1) * 0.25f * RD_M;
		P.Rot = FRotationMatrix::MakeFromX(Dir).ToQuat() * FQuat(FVector::ForwardVector, R(-PI, PI));
		P.Size0 = FVector(L0, W0, W0); P.Size1 = FVector(L1, W1, W1);
		P.Color0 = C0; P.Color1 = C1; P.Life = Life;
		H->Spawn(P);
	}
	/** A ring on a plane facing Normal (shock fronts, magnetic flashes, smoke rings' glow). */
	void Ring(ARobotFxHost* H, const FVector& Pos, const FVector& Normal, float R0, float R1, const FLinearColor& C, float Life, float Alpha = 1.f)
	{
		FRobotParticle P;
		P.Look = ERobotFxLook::Ring; P.Shape = ERobotFxShape::Plane;
		P.Pos = Pos; P.Rot = FRotationMatrix::MakeFromZ(Normal.GetSafeNormal()).ToQuat();
		P.Size0 = FVector(R0 * 2.f, R0 * 2.f, 1.f); P.Size1 = FVector(R1 * 2.f, R1 * 2.f, 1.f);
		P.Color0 = C; P.Color1 = C * 0.2f; P.Alpha0 = Alpha; P.Life = Life;
		H->Spawn(P);
	}
	/** A tumbling bit of steel: spent brass, sabot petals, fragments, spall. */
	void Chip(ARobotFxHost* H, const FVector& Pos, const FVector& Vel, const FVector& Size, float Life, const FLinearColor& Tint = FLinearColor(0.42f, 0.43f, 0.45f))
	{
		FRobotParticle P;
		P.Look = ERobotFxLook::Metal; P.Shape = ERobotFxShape::Cube;
		P.Pos = Pos; P.Vel = Vel; P.Gravity = 9.8f; P.Drag = 0.15f; P.bFloor = true;
		P.Size0 = Size; P.Size1 = Size * 0.8f;
		P.Rot = FRotator(R(0, 360), R(0, 360), R(0, 360)).Quaternion();
		P.Spin = R(-20.f, 20.f); P.Life = Life;
		P.Color0 = P.Color1 = Tint; P.Alpha0 = P.Alpha1 = 1.f;
		H->Spawn(P);
	}
	/** A smoke puff that is a little brown (earth) or grey. */
	void Dust(const UObject* W, const FVector& Pos, float SizeM, float Life, float Dark, const FVector& Vel) { FRobotFx::Smoke(W, Pos, SizeM, Life, Dark, Vel); }

	/** A jagged bolt from A to B by midpoint displacement; draws it and returns its points. */
	void Bolt(const UObject* W, const FVector& A, const FVector& B, const FLinearColor& C, float WidthM, float Life, float Jag, TArray<FVector>* Out)
	{
		TArray<FVector> Pts = { A, B };
		const float Len = FVector::Dist(A, B);
		float Off = Len * Jag;
		for (int32 Pass = 0; Pass < 5 && Pts.Num() < 48; ++Pass, Off *= 0.5f)
		{
			TArray<FVector> Next;
			for (int32 i = 0; i + 1 < Pts.Num(); ++i)
			{
				Next.Add(Pts[i]);
				const FVector M = (Pts[i] + Pts[i + 1]) * 0.5f;
				const FVector Seg = (Pts[i + 1] - Pts[i]).GetSafeNormal();
				FVector Rt, Up; Basis(Seg, Rt, Up);
				Next.Add(M + (Rt * R(-1.f, 1.f) + Up * R(-1.f, 1.f)) * Off);
			}
			Next.Add(Pts.Last());
			Pts = MoveTemp(Next);
		}
		for (int32 i = 0; i + 1 < Pts.Num(); ++i)
			FRobotFx::Beam(W, Pts[i], Pts[i + 1], C, WidthM * R(0.7f, 1.2f), Life, 1.f, false);
		if (Out) *Out = MoveTemp(Pts);
	}

	/** A melt or burn scar where the round struck (glows while hot, then cools; rides along on robots). */
	void MeltMark(const UObject* W, const FHitResult& Hit, const FVector& Dir, float K, float Dt, bool bRobot)
	{
		UPrimitiveComponent* C = Hit.GetComponent();
		if (!C) return;
		const bool bMetal = bRobot || C->ComponentHasTag(TEXT("Metal"));
		if (ARobotScars* S = ARobotScars::Get(W)) S->AddMelt(C, Hit.ImpactPoint, Hit.ImpactNormal, Dir, FMath::Clamp(K, 0.f, 1.f), Dt, bMetal);
	}

	URobotCombatSubsystem* Combat(const UObject* W) { return URobotCombatSubsystem::Get(W); }
	void Shake(const UObject* W, float K) { if (URobotCombatSubsystem* C = Combat(W)) C->Shake = FMath::Max(C->Shake, K); }
	bool LowToGround(const UObject* W, const FVector& Pos, float MaxCm, FVector& Ground) { return FRobotFx::GroundUnder(W, Pos, MaxCm, Ground); }
}

ERobotGunFx FRobotWeaponFx::Style(const FWeaponDef& D)
{
	const FString& F = D.Fx;
	if (F.IsEmpty()) return ERobotGunFx::None;
	if (F == TEXT("thermite")) return ERobotGunFx::Thermite;
	if (F == TEXT("precision")) return ERobotGunFx::Precision;
	if (F == TEXT("rotary")) return ERobotGunFx::Rotary;
	if (F == TEXT("dragon")) return ERobotGunFx::Dragon;
	if (F == TEXT("inferno")) return ERobotGunFx::Inferno;
	if (F == TEXT("phoenix")) return ERobotGunFx::Phoenix;
	if (F == TEXT("he")) return ERobotGunFx::HighExplosive;
	if (F == TEXT("rail")) return ERobotGunFx::Rail;
	if (F == TEXT("plasma")) return ERobotGunFx::Plasma;
	if (F == TEXT("fusion")) return ERobotGunFx::Fusion;
	if (F == TEXT("storm")) return ERobotGunFx::Storm;
	if (F == TEXT("missile")) return ERobotGunFx::Missile;
	if (F == TEXT("artillery")) return ERobotGunFx::Artillery;
	return ERobotGunFx::None;
}

float FRobotWeaponFx::Power(const FWeaponDef& D)
{
	return D.FuseTier >= 3 ? 1.45f : D.FuseTier == 2 ? 1.f : 0.8f;
}

// ------------------------------------------------------------------ muzzle

bool FRobotWeaponFx::Muzzle(const UObject* W, const FWeaponDef& D, const FVector& O, const FVector& InDir)
{
	TOptional<FRobotNetFxScope> NetRec; if (Style(D) != ERobotGunFx::None || D.Kind==TEXT("flame")) NetRec.Emplace(W, [&]{ FRobotNetEvent E(ERobotNetEv::GunMuzzle); FRobotNet::PackWeapon(W, D, E); E.SetA(O).SetN(InDir); return E; });
	if(D.Kind==TEXT("flame") && RobotNiagaraFire::Jet(W,D,O,InDir))return true;
	const ERobotGunFx S = Style(D);
	ARobotFxHost* H = S != ERobotGunFx::None ? ARobotFxHost::Get(W) : nullptr;
	if (!H) return false;
	FRobotGunFeel::Shot(W, O, InDir, &D, 1.f, D.IsEnergy()); // the gun slides back and the air shimmers; the blast itself is drawn below
	const float P = Power(D), Sq = FMath::Sqrt(P);
	const FVector Dir = InDir.GetSafeNormal();
	FVector Rt, Up; Basis(Dir, Rt, Up);
	const FLinearColor C = GunCol(D, FLinearColor(1.f, 0.75f, 0.4f));
	const FLinearColor Fire(1.f, 0.55f, 0.18f), WhiteHot(1.f, 0.92f, 0.75f), Brass(0.78f, 0.56f, 0.24f);
	switch (S)
	{
	case ERobotGunFx::Thermite:
	case ERobotGunFx::Rotary:
	{
		// a rotary flash is a star: a short forward cone plus petals out of the brake ports, a new roll each shot
		const bool bTherm = S == ERobotGunFx::Thermite;
		const FLinearColor Fc = bTherm ? FLinearColor(1.f, 0.62f, 0.25f) : FLinearColor(1.f, 0.78f, 0.42f);
		Glow(H, O + Dir * 8.f, Dir * 2.f, 0.28f * Sq, 0.1f, Hot(Fc, 0.6f, 14.f), Hot(Fc, 0.f, 3.f), 0.045f);
		Jet(H, O, Dir, 0.25f * Sq, (bTherm ? 0.9f : 1.2f) * Sq, 0.14f * Sq, 0.05f, Hot(Fc, 0.45f, 11.f), Hot(Fc, 0.f, 2.f), 0.05f);
		const int32 Petals = S == ERobotGunFx::Rotary ? 5 : 4;
		const float Roll0 = R(0.f, 2.f * PI);
		for (int32 i = 0; i < Petals; ++i)
		{
			const float A = Roll0 + i * 2.f * PI / Petals;
			const FVector Side = (Rt * FMath::Cos(A) + Up * FMath::Sin(A)) * 0.8f + Dir * 0.6f;
			Jet(H, O + Dir * 4.f, Side.GetSafeNormal(), 0.12f * Sq, 0.42f * Sq, 0.06f, 0.02f, Hot(Fc, 0.3f, 8.f), Hot(Fc, 0.f, 1.5f), 0.04f);
		}
		// spent brass kicked out to the side and up, tumbling, bouncing on the floor
		const int32 NBrass = S == ERobotGunFx::Rotary ? 2 : (Chance(0.6f) ? 1 : 0);
		for (int32 i = 0; i < NBrass; ++i)
			Chip(H, O - Dir * 60.f * Sq + Up * 6.f, (Rt * R(2.5f, 4.f) + Up * R(1.5f, 3.f) - Dir * R(0.f, 1.f)), FVector(0.045f, 0.014f, 0.014f) * Sq, R(1.2f, 2.2f), Brass);
		if (bTherm && Chance(0.5f)) // thermite flecks shed at the muzzle
			for (int32 i = 0; i < 3; ++i) Streak(H, O + Dir * 10.f, Cone(Dir, 25.f) * R(4.f, 9.f), 0.012f, Hot(WhiteHot, 0.5f, 12.f), Hot(Fire, 0.f, 3.f), R(0.2f, 0.4f));
		if (Chance(0.25f)) FRobotFx::Smoke(W, O + Dir * 20.f, 0.25f * Sq, 0.7f, 0.2f, Dir * 1.2f + FVector(0, 0, 0.6f)); // barrel haze
		FRobotFx::Flash(W, O, Fc, 2.f * P, 8.f);
		return true;
	}
	case ERobotGunFx::Precision:
	{
		// muzzle brake: most of the gas goes out sideways in two flat jets, a small flash ahead, a ring of shocked air
		Glow(H, O + Dir * 6.f, FVector::ZeroVector, 0.22f, 0.08f, Hot(C, 0.7f, 14.f), Hot(C, 0.f, 3.f), 0.04f);
		for (float Sd : { -1.f, 1.f })
		{
			const FVector Side = (Rt * Sd + Dir * 0.25f).GetSafeNormal();
			Jet(H, O + Dir * 4.f, Side, 0.2f, 0.75f, 0.12f, 0.04f, Hot(C, 0.4f, 10.f), Hot(C, 0.f, 1.5f), 0.05f);
			FRobotFx::Smoke(W, O + Side * 30.f, 0.35f, 0.9f, 0.2f, Side * 2.5f + FVector(0, 0, 0.4f));
		}
		Jet(H, O, Dir, 0.2f, 0.6f, 0.1f, 0.03f, Hot(C, 0.5f, 9.f), Hot(C, 0.f, 1.5f), 0.04f);
		Ring(H, O + Dir * 25.f, Dir, 0.1f, 0.9f, Hot(C, 0.8f, 1.2f), 0.12f, 0.6f);
		FVector G;
		if (LowToGround(W, O, 260.f, G)) // the blast lifts dust off the ground under the gun
			for (int32 i = 0; i < 3; ++i) Dust(W, G + Rt * R(-80.f, 80.f), R(0.5f, 0.8f), 1.6f, 0.32f, (Rt * R(-2.f, 2.f) + Dir * 1.f) + FVector(0, 0, 0.5f));
		if (Chance(0.5f)) Chip(H, O - Dir * 70.f + Up * 8.f, Rt * R(2.f, 3.f) + Up * R(1.5f, 2.5f), FVector(0.07f, 0.02f, 0.02f), 1.8f, Brass);
		FRobotFx::Flash(W, O, C, 2.6f, 9.f);
		return true;
	}
	case ERobotGunFx::Dragon:
	{
		// Torn burning-fuel tongues, with a short hot root and cooler smoke.
		FRobotFx::Flame(W,O+Dir*35.f,Dir*4.f,Dir,.45f,1.1f,.14f,2.f);
		for (int32 i = 0; i < 3; ++i)
		{
			const FVector V = Cone(Dir, 18.f) * R(8.f, 16.f);
			FRobotFx::Flame(W,O+Dir*20.f,V,V.GetSafeNormal(),.3f,.7f,R(.12f,.22f),1.7f);
		}
		for (int32 i = 0; i < 3; ++i) FRobotFx::Smoke(W, O + Dir * R(40.f, 120.f), R(0.5f, 0.8f), R(1.2f, 1.8f), 0.6f, Dir * R(1.f, 3.f) + FVector(0, 0, 0.8f));
		for (int32 i = 0; i < 5; ++i) Streak(H, O + Dir * 20.f, Cone(Dir, 35.f) * R(5.f, 12.f), 0.014f, Hot(Fire, 0.5f, 10.f), Hot(Fire, 0.f, 2.f), R(0.3f, 0.7f)); // embers
		Chip(H, O - Dir * 50.f + Up * 8.f, Rt * R(2.f, 3.f) + Up * R(2.f, 3.f), FVector(0.06f, 0.035f, 0.035f), 1.8f, FLinearColor(0.5f, 0.12f, 0.08f)); // the spent shell (red plastic hull)
		FRobotFx::Flash(W, O, Fire, 4.f, 12.f);
		Shake(W, 0.12f);
		return true;
	}
	case ERobotGunFx::Inferno:
	case ERobotGunFx::Phoenix:
	{
		// the igniter: a small blue pilot flame that never goes out, and a hot, clean core where the jet leaves the nozzle
		const bool bPh = S == ERobotGunFx::Phoenix;
		Glow(H, O, FVector::ZeroVector, 0.1f, 0.06f, FLinearColor(0.25f, 0.45f, 1.f) * 6.f, FLinearColor(0.2f, 0.35f, 1.f) * 2.f, 0.08f);
		FRobotFx::Flame(W,O+Dir*40.f,Dir*3.f,Dir,.26f,bPh?1.6f:1.f,.1f,2.f);
		if (Chance(0.3f)) FRobotFx::Smoke(W, O + Dir * 120.f, 0.5f, 1.2f, 0.5f, Dir * 2.f + FVector(0, 0, 1.f)); // black, oily smoke off the jet
		if (bPh && Chance(0.35f)) // burning gel drips off the jet and keeps burning where it lands
			Streak(H,O+Dir*R(80.f,200.f),Dir*R(2.f,5.f),.012f,Hot(Fire,0.f,3.f),FLinearColor(.15f,.02f,.001f),R(.5f,.9f));
		if (Chance(0.25f)) FRobotFx::Flash(W, O + Dir * 80.f, Fire, 1.5f * P, 7.f);
		return true;
	}
	case ERobotGunFx::HighExplosive:
	{
		// a heavy gun: a fireball out of the brake, gas jets to the sides, a smoke ring rolling forward, a dust skirt
		Glow(H, O + Dir * 15.f, Dir * 3.f, 0.45f * Sq, 1.1f * Sq, Hot(Fire, 0.6f, 14.f), Hot(FLinearColor(0.7f, 0.2f, 0.05f), 0.f, 1.f), 0.09f, 4.f);
		Jet(H, O, Dir, 0.5f * Sq, 1.8f * Sq, 0.25f * Sq, 0.1f, Hot(Fire, 0.5f, 10.f), Hot(Fire, 0.f, 1.5f), 0.07f);
		for (float Sd : { -1.f, 1.f }) Jet(H, O + Dir * 5.f, (Rt * Sd + Dir * 0.15f).GetSafeNormal(), 0.3f, 1.1f * Sq, 0.18f, 0.06f, Hot(Fire, 0.4f, 9.f), Hot(Fire, 0.f, 1.f), 0.06f);
		for (int32 i = 0; i < 10; ++i)
		{
			const float A = i * 2.f * PI / 10.f;
			const FVector Out = Rt * FMath::Cos(A) + Up * FMath::Sin(A);
			FRobotFx::Smoke(W, O + Dir * 40.f + Out * 25.f, 0.4f * Sq, R(1.4f, 2.2f), 0.35f, Out * 1.4f + Dir * 3.f + FVector(0, 0, 0.3f));
		}
		Ring(H, O + Dir * 30.f, Dir, 0.2f, 2.2f * Sq, Hot(Fire, 0.7f, 1.5f), 0.14f, 0.7f);
		FVector G;
		if (LowToGround(W, O, 320.f, G))
		{
			FRobotFx::ShockRing(W, G + FVector(0, 0, 3.f), 2.5f * Sq, FLinearColor(0.6f, 0.5f, 0.4f));
			for (int32 i = 0; i < 6; ++i) { const float A = R(0.f, 2.f * PI); const FVector Out(FMath::Cos(A), FMath::Sin(A), 0.f); Dust(W, G + Out * 60.f, R(0.7f, 1.1f) * Sq, 2.2f, 0.34f, Out * R(2.f, 4.f) + FVector(0, 0, 0.5f)); }
		}
		Chip(H, O - Dir * 80.f + Up * 10.f, Rt * R(1.5f, 2.5f) + Up * R(2.f, 3.f), FVector(0.14f, 0.05f, 0.05f) * Sq, 2.5f, Brass);
		FRobotFx::Flash(W, O, Fire, 5.f * P, 14.f);
		Shake(W, 0.18f * P);
		return true;
	}
	case ERobotGunFx::Rail:
	{
		// the slug leaves inside a ball of plasma (the armature burning away); sabot petals peel off; the air rings
		const FLinearColor Rc = GunCol(D, FLinearColor(0.6f, 0.88f, 1.f));
		Glow(H, O + Dir * 10.f, Dir * 2.f, 0.35f * Sq, 1.4f * Sq, Hot(Rc, 0.8f, 18.f), Hot(Rc, 0.f, 1.f), 0.12f, 5.f);
		Ring(H, O + Dir * 20.f, Dir, 0.15f, 1.6f * Sq, Hot(Rc, 0.6f, 3.f), 0.16f);
		Ring(H, O + Dir * 120.f, Dir, 0.1f, 1.f * Sq, Hot(Rc, 0.8f, 1.5f), 0.22f, 0.6f);
		for (int32 i = 0; i < 3; ++i) // sabot petals
		{
			const float A = R(0.f, 2.f * PI);
			Chip(H, O + Dir * 30.f, Dir * R(14.f, 22.f) + (Rt * FMath::Cos(A) + Up * FMath::Sin(A)) * R(3.f, 6.f), FVector(0.1f, 0.05f, 0.012f) * Sq, R(0.8f, 1.4f));
		}
		for (int32 i = 0; i < 8; ++i) Streak(H, O + Dir * 15.f, Cone(Dir, 30.f) * R(10.f, 25.f), 0.012f, Hot(Rc, 0.7f, 14.f), Hot(Rc, 0.f, 3.f), R(0.15f, 0.35f), 2.f, 2.f);
		FRobotFx::Smoke(W, O + Dir * 40.f, 0.5f * Sq, 2.2f, 0.12f, Dir * 1.5f + FVector(0, 0, 0.5f));
		FRobotFx::Flash(W, O, Rc, 6.f * P, 14.f);
		Shake(W, 0.15f * P);
		return true;
	}
	case ERobotGunFx::Plasma:
	{
		// the magnetic sheath closes round the bolt: a bright ring at the muzzle, vented plasma curling off
		Ring(H, O + Dir * 10.f, Dir, 0.08f, 0.6f, Hot(C, 0.6f, 6.f), 0.1f);
		Glow(H, O + Dir * 8.f, FVector::ZeroVector, 0.25f, 0.45f, Hot(C, 0.7f, 12.f), Hot(C, 0.f, 1.f), 0.07f);
		for (int32 i = 0; i < 4; ++i)
			Glow(H, O + Dir * 10.f, (Rt * R(-1.f, 1.f) + Up * R(-0.3f, 1.f)).GetSafeNormal() * R(1.f, 3.f), 0.08f, 0.2f, Hot(C, 0.4f, 6.f), Hot(C, 0.f, 0.5f), R(0.2f, 0.4f), 2.f, -1.f);
		FRobotFx::Flash(W, O, C, 2.8f, 9.f);
		return true;
	}
	case ERobotGunFx::Fusion:
	{
		// lens flare: a hot point with a four-armed star across the emitter's aperture
		Glow(H, O + Dir * 5.f, FVector::ZeroVector, 0.3f * Sq, 0.12f, Hot(C, 0.8f, 16.f), Hot(C, 0.2f, 3.f), 0.08f);
		for (int32 i = 0; i < 2; ++i)
		{
			const FVector Ax = i == 0 ? Rt : Up;
			FRobotParticle Pz;
			Pz.Shape = ERobotFxShape::Cube;
			Pz.Pos = O + Dir * 5.f;
			Pz.Rot = FRotationMatrix::MakeFromX(Ax).ToQuat();
			Pz.Size0 = FVector(1.4f * Sq, 0.02f, 0.02f); Pz.Size1 = FVector(0.4f, 0.01f, 0.01f);
			Pz.Color0 = Hot(C, 0.7f, 8.f); Pz.Color1 = Hot(C, 0.f, 1.f); Pz.Life = 0.09f;
			H->Spawn(Pz);
		}
		Ring(H, O + Dir * 6.f, Dir, 0.05f, 0.35f, Hot(C, 0.5f, 3.f), 0.1f);
		FRobotFx::Flash(W, O, C, 2.f * P, 8.f);
		return true;
	}
	case ERobotGunFx::Storm:
	{
		// corona: short arcs crawl over the terminal as it charges, then the main bolt leaves
		const FLinearColor Ac = GunCol(D, FLinearColor(0.78f, 0.66f, 1.f));
		for (int32 i = 0; i < 3 + int32(P * 2.f); ++i)
		{
			const FVector A = O + (Rt * R(-1.f, 1.f) + Up * R(-1.f, 1.f)).GetSafeNormal() * R(8.f, 20.f);
			const FVector B = O + Cone(Dir, 70.f) * R(30.f, 70.f);
			Bolt(W, A, B, Ac, 0.02f, 0.06f, 0.25f, nullptr);
		}
		Glow(H, O, FVector::ZeroVector, 0.35f * Sq, 0.15f, Hot(Ac, 0.7f, 10.f), Hot(Ac, 0.f, 2.f), 0.1f);
		FRobotFx::Flash(W, O, Ac, 3.f * P, 10.f);
		return true;
	}
	case ERobotGunFx::Missile:
	{
		// backblast: the motor lights in the tube, the blast goes out of the back as a cloud of smoke and dust
		const FLinearColor Ex(1.f, 0.82f, 0.55f);
		Glow(H, O, Dir * 2.f, 0.3f * Sq, 0.6f, Hot(Ex, 0.7f, 12.f), Hot(Fire, 0.f, 1.f), 0.08f, 3.f);
		const FVector Back = -Dir;
		Jet(H, O - Dir * 90.f, Back, 0.3f, 1.2f * Sq, 0.2f, 0.4f, Hot(Fire, 0.4f, 8.f), Hot(Fire, 0.f, 1.f), 0.1f, true);
		for (int32 i = 0; i < 4; ++i) FRobotFx::Smoke(W, O - Dir * R(100.f, 220.f), R(0.6f, 1.f) * Sq, R(2.f, 3.f), 0.25f, Back * R(2.f, 4.f) + FVector(R(-1.f, 1.f), R(-1.f, 1.f), 0.6f));
		FVector G;
		if (LowToGround(W, O - Dir * 150.f, 400.f, G)) for (int32 i = 0; i < 3; ++i) Dust(W, G + FVector(R(-60.f, 60.f), R(-60.f, 60.f), 0.f), R(0.7f, 1.f) * Sq, 2.5f, 0.32f, Back * 2.f + FVector(0, 0, 0.5f));
		FRobotFx::Flash(W, O, Ex, 3.f * P, 10.f);
		return true;
	}
	case ERobotGunFx::Artillery:
	{
		// a mortar's thump: flame up the barrel, a fat cloud rolling out, the ground round the robot jumps
		Glow(H, O + Dir * 20.f, Dir * 3.f, 0.5f * Sq, 1.4f * Sq, Hot(Fire, 0.6f, 12.f), Hot(FLinearColor(0.6f, 0.18f, 0.05f), 0.f, 0.8f), 0.1f, 4.f);
		Jet(H, O, Dir, 0.4f, 1.6f * Sq, 0.3f, 0.12f, Hot(Fire, 0.5f, 9.f), Hot(Fire, 0.f, 1.f), 0.08f);
		for (int32 i = 0; i < 6; ++i) FRobotFx::Smoke(W, O + Dir * R(20.f, 80.f), R(0.6f, 1.f) * Sq, R(2.5f, 3.5f), 0.3f, Cone(Dir, 50.f) * R(1.f, 3.f));
		FVector G;
		if (LowToGround(W, O, 600.f, G))
		{
			FRobotFx::ShockRing(W, G + FVector(0, 0, 3.f), 3.f * Sq, FLinearColor(0.55f, 0.45f, 0.35f));
			for (int32 i = 0; i < 8; ++i) { const float A = i * PI / 4.f; const FVector Out(FMath::Cos(A), FMath::Sin(A), 0.f); Dust(W, G + Out * 120.f, R(0.8f, 1.2f) * Sq, 2.6f, 0.34f, Out * R(1.5f, 3.f) + FVector(0, 0, 0.3f)); }
		}
		FRobotFx::Flash(W, O, Fire, 5.f * P, 14.f);
		Shake(W, 0.22f * P);
		return true;
	}
	default: return false;
	}
}

// ------------------------------------------------------------------ flight

void FRobotWeaponFx::Trail(const UObject* W, const FWeaponDef& D, const FVector& Pos, const FVector& VelMs, float Dt, float& Timer)
{
	const ERobotGunFx S = Style(D);
	if (S == ERobotGunFx::None) return;
	Timer -= Dt;
	if (Timer > 0.f) return;
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H) return;
	const float P = Power(D);
	const float Sp = VelMs.Size();
	const FVector Dir = Sp > 0.1f ? VelMs / Sp : FVector::ForwardVector;
	const FLinearColor C = GunCol(D, FLinearColor(1.f, 0.7f, 0.35f));
	const FLinearColor Fire(1.f, 0.55f, 0.18f);
	switch (S)
	{
	case ERobotGunFx::Thermite:
		// burning thermite sheds sparks that fall away behind the round
		Timer = 0.035f;
		Streak(H, Pos - Dir * 30.f, VelMs * 0.15f + FMath::VRand() * 3.f, 0.012f, Hot(FLinearColor(1.f, 0.85f, 0.6f), 0.5f, 12.f), Hot(Fire, 0.f, 2.f), R(0.25f, 0.5f));
		break;
	case ERobotGunFx::Dragon:
		// each burning slug drags a thin line of smoke
		Timer = 0.05f;
		FRobotFx::Smoke(W, Pos - Dir * 20.f, 0.18f, 0.7f, 0.5f, FVector(0, 0, 0.6f));
		FRobotFx::Flame(W,Pos,VelMs*.1f,Dir,.18f,.38f,.12f,1.6f);
		break;
	case ERobotGunFx::Inferno:
	case ERobotGunFx::Phoenix:
		// embers spun out of the burning cloud; the Phoenix's are white-hot and fly further
		Timer = S == ERobotGunFx::Phoenix ? 0.04f : 0.07f;
		Streak(H, Pos, VelMs * 0.4f + FMath::VRand() * 4.f + FVector(0, 0, 2.f), 0.012f, Hot(S == ERobotGunFx::Phoenix ? FLinearColor(1.f, 0.9f, 0.7f) : Fire, 0.4f, 10.f), Hot(Fire, 0.f, 1.5f), R(0.4f, 0.8f), 3.f, 1.5f);
		break;
	case ERobotGunFx::HighExplosive:
		// a shell's base-bleed glow and a faint smoke line
		Timer = 0.05f;
		Glow(H, Pos - Dir * 25.f, FVector::ZeroVector, 0.14f * P, 0.05f, Hot(Fire, 0.5f, 8.f), Hot(Fire, 0.f, 1.f), 0.12f);
		if (Chance(0.5f)) FRobotFx::Smoke(W, Pos - Dir * 40.f, 0.2f, 0.9f, 0.25f, FVector(0, 0, 0.3f));
		break;
	case ERobotGunFx::Plasma:
		// the sheath leaks: ionised wisps curl off and wink out
		Timer = 0.025f;
		Glow(H, Pos - Dir * 15.f, FMath::VRand() * R(0.5f, 2.f), 0.12f, 0.03f, Hot(C, 0.3f, 6.f), Hot(C, 0.f, 0.5f), R(0.12f, 0.25f), 3.f);
		break;
	case ERobotGunFx::Missile:
		// the big motors leave a few heavier, slower-fading puffs along the rocket's own thin trail
		// (the flame itself is drawn on the rocket); the bigger the missile the longer they stay
		Timer = 0.07f;
		FRobotFx::Smoke(W, Pos - Dir * 90.f, R(0.45f, 0.65f) * P, R(2.5f, 3.5f) * P, 0.55f, FMath::VRand() * 0.2f + FVector(0, 0, 0.25f));
		break;
	case ERobotGunFx::Artillery:
		Timer = 0.06f;
		FRobotFx::Smoke(W, Pos - Dir * 40.f, 0.3f * P, 1.2f, 0.3f, FVector(0, 0, 0.3f));
		break;
	default:
		Timer = 1.f;
		break;
	}
}

// ------------------------------------------------------------------ hitscan

bool FRobotWeaponFx::Hitscan(const UObject* W, const FWeaponDef& D, const FVector& O, const FVector& End, bool bHit, const FHitResult& Hit)
{
	TOptional<FRobotNetFxScope> NetRec; if (Style(D) != ERobotGunFx::None) NetRec.Emplace(W, [&]{ FRobotNetEvent E(ERobotNetEv::GunHitscan); FRobotNet::PackWeapon(W, D, E); E.SetA(O).SetB(End).SetFlag(FRobotNetEvent::FB1, bHit); if (bHit) E.SetN(Hit.ImpactNormal); return E; });
	if (FRobotGround::HasTerrain()) FRobotGround::AirPass(O, End, FRobotGround::PassStrength(D)); // trees along the shot sway
	const ERobotGunFx S = Style(D);
	ARobotFxHost* H = S != ERobotGunFx::None ? ARobotFxHost::Get(W) : nullptr;
	if (!H) return false;
	const float P = Power(D), Sq = FMath::Sqrt(P);
	const FVector Path = End - O;
	const float Len = Path.Size();
	if (Len < 10.f) return false;
	const FVector Dir = Path / Len;
	FVector Rt, Up; Basis(Dir, Rt, Up);
	const FLinearColor C = GunCol(D, FLinearColor(0.62f, 0.89f, 1.f));
	if (S == ERobotGunFx::Rail)
	{
		// the slug itself is a white line; round it the air it tore through glows in a corkscrew, then a vapour trail
		// hangs where it went, drifting and spreading for a few seconds
		FRobotFx::Beam(W, O, End, C, 0.12f * Sq, 0.3f, 1.2f, false);
		FRobotFx::Beam(W, O, End, FLinearColor::White, 0.04f * Sq, 0.18f, 1.5f, false);
		const float Step = 35.f, Rad = 9.f * Sq, Turn = 2.f * PI / (110.f * Sq);
		const int32 N = FMath::Min(220, FMath::FloorToInt(Len / Step));
		for (int32 i = 1; i < N; ++i)
		{
			const float T = i * Step, A = T * Turn;
			const FVector At = O + Dir * T + (Rt * FMath::Cos(A) + Up * FMath::Sin(A)) * Rad;
			const float Fade = 1.f - float(i) / N * 0.5f;
			Glow(H, At, FVector::ZeroVector, 0.07f * Sq, 0.02f, Hot(C, 0.5f, 7.f * Fade), Hot(C, 0.f, 0.5f), R(0.25f, 0.5f));
		}
		for (float T = 80.f; T < Len; T += FMath::Max(Len/40.f,R(90.f,150.f)/Sq))
			FRobotFx::Smoke(W, O + Dir * T, R(0.18f, 0.3f) * Sq, R(2.5f, 4.f) * Sq, 0.06f, FVector(R(-0.2f, 0.2f), R(-0.2f, 0.2f), R(0.1f, 0.35f)));
		// supersonic shock rings every few metres, fading down the line
		for (float T = 300.f; T < Len; T += FMath::Max(500.f,Len/24.f)) Ring(H, O + Dir * T, Dir, 0.2f, 0.9f * Sq, Hot(C, 0.8f, 0.8f), 0.15f, 0.35f);
		if(bHit)FRobotFx::Flash(W,End,C,4.f*P,10.f);
		return true;
	}
	if (S == ERobotGunFx::Storm)
	{
		// a main channel with forks; then it re-strikes down a slightly different path two or three times
		const FLinearColor Ac = GunCol(D, FLinearColor(0.78f, 0.66f, 1.f));
		auto Strike = [W, O, End, Ac, P, Dir, Len](float Width)
		{
			TArray<FVector> Pts;
			Bolt(W, O, End, Ac, Width, 0.09f, 0.12f, &Pts);
			FRobotFx::Beam(W, O, End, Ac, Width * 6.f, 0.06f, 0.25f, false); // the glow of the ionised air round it
			const int32 Forks = 2 + int32(P * 2.f);
			for (int32 f = 0; f < Forks && Pts.Num() > 4; ++f)
			{
				const FVector From = Pts[FMath::RandRange(1, Pts.Num() - 2)];
				const FVector To = From + Cone(Dir, 60.f) * R(0.12f, 0.3f) * Len;
				TArray<FVector> Sub;
				Bolt(W, From, To, Ac, Width * 0.5f, 0.07f, 0.2f, &Sub);
				if (Sub.Num() > 3 && Chance(0.5f)) Bolt(W, Sub[Sub.Num() / 2], Sub[Sub.Num() / 2] + FMath::VRand() * R(40.f, 120.f), Ac, Width * 0.3f, 0.06f, 0.25f, nullptr);
			}
		};
		Strike(0.06f * Sq);
		if (URobotCombatSubsystem* Cb = Combat(W))
		{
			const int32 Re = P > 1.2f ? 3 : 2;
			for (int32 k = 1; k <= Re; ++k) Cb->Later(0.035f * k, [Strike, Sq]() { Strike(0.045f * Sq); });
		}
		if(bHit){Glow(H, End, FVector::ZeroVector, 0.5f * Sq, 0.2f, Hot(Ac, 0.8f, 12.f), Hot(Ac, 0.f, 2.f), 0.15f);FRobotFx::Flash(W,End,Ac,5.f*P,14.f);}
		FRobotFx::Flash(W, O + Path * 0.5f, Ac, 2.5f * P, 12.f);
		return true;
	}
	if (S == ERobotGunFx::Fusion)
	{
		if(D.Kind==TEXT("beam"))return false; // LaserShot draws the core with actual optical attenuation.
		// drawn on top of the laser's own beam: a white-hot core and a shimmering, slightly offset hot channel
		FRobotFx::Beam(W, O, End, FLinearColor::White, 0.035f * Sq, 0.1f, 1.4f, false);
		for (int32 i = 0; i < 2; ++i)
		{
			const FVector J = (Rt * R(-1.f, 1.f) + Up * R(-1.f, 1.f)) * 3.f;
			FRobotFx::Beam(W, O + J, End + J, C, 0.3f * Sq, 0.14f, 0.25f, false);
		}
		for (float T = 150.f; T < Len; T += FMath::Max(Len/32.f,R(150.f,260.f)))
			Glow(H, O + Dir * T, FVector(0, 0, R(0.3f, 0.8f)), 0.12f * Sq, 0.3f, Hot(C, 0.2f, 1.2f), Hot(C, 0.f, 0.1f), R(0.3f, 0.6f)); // heat haze
		return false; // the laser has drawn its beam already; this only added to it
	}
	return false;
}

// ------------------------------------------------------------------ impact

void FRobotWeaponFx::Impact(const UObject* W, const FWeaponDef& D, const FHitResult& Hit, const FVector& InDir, float Dmg, bool bRobot, bool bPerforated)
{
	TOptional<FRobotNetFxScope> NetRec; if (Style(D) != ERobotGunFx::None) NetRec.Emplace(W, [&]{ FRobotNetEvent E(ERobotNetEv::GunImpact); FRobotNet::PackWeapon(W, D, E); E.SetA(Hit.ImpactPoint).SetN(Hit.ImpactNormal).SetB(InDir.GetSafeNormal() * 1000.f).SetF(0, Dmg).SetFlag(FRobotNetEvent::FB1, bRobot).SetFlag(FRobotNetEvent::FB2, bPerforated); return E; });
	const ERobotGunFx S = Style(D);
	ARobotFxHost* H = S != ERobotGunFx::None ? ARobotFxHost::Get(W) : nullptr;
	if (!H) return;
	const float P = Power(D), Sq = FMath::Sqrt(P);
	const FVector Pt = Hit.ImpactPoint;
	const FVector N = Hit.ImpactNormal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	const FVector Dir = InDir.GetSafeNormal();
	const FVector Refl = FMath::GetReflectionVector(Dir, N);
	const bool bGround = !bRobot && N.Z > 0.7f;
	const FLinearColor C = GunCol(D, FLinearColor(1.f, 0.7f, 0.35f));
	const FLinearColor Fire(1.f, 0.55f, 0.18f), WhiteHot(1.f, 0.9f, 0.7f);
	ARobotScars* Sc = ARobotScars::Get(W);
	switch (S)
	{
	case ERobotGunFx::Thermite:
	{
		// thermite: a white-hot splash; molten droplets spray out, fall and bounce; a glowing pock that cools
		Glow(H, Pt + N * 4.f, FVector::ZeroVector, 0.22f * Sq, 0.1f, Hot(WhiteHot, 0.7f, 16.f), Hot(Fire, 0.f, 3.f), 0.07f);
		for (int32 i = 0; i < 6; ++i) Streak(H, Pt + N * 3.f, (Refl * 0.6f + N * 0.4f + FMath::VRand() * 0.6f).GetSafeNormal() * R(3.f, 9.f), 0.016f, Hot(WhiteHot, 0.5f, 14.f), Hot(Fire, 0.f, 2.f), R(0.4f, 0.9f), 9.8f, 0.6f);
		Glow(H, Pt + N * 2.f, FVector::ZeroVector, 0.1f * Sq, 0.07f, Hot(Fire, 0.3f, 6.f), Hot(FLinearColor(0.5f, 0.08f, 0.02f), 0.f, 0.5f), R(0.6f, 1.1f)); // burning residue
		if (Chance(0.35f)) FRobotFx::Smoke(W, Pt + N * 15.f, 0.25f, 1.2f, 0.35f, N * 0.6f + FVector(0, 0, 0.8f));
		if (Chance(bRobot ? 0.7f : 0.4f)) MeltMark(W, Hit, Dir, 0.55f * P, 0.1f, bRobot);
		break;
	}
	case ERobotGunFx::Precision:
	{
		// a hard punch: a tight flash, a cone of chips or sparks off the face, a hot rim round the hole; when it goes
		// through, a spray of spall out of the far side
		Glow(H, Pt + N * 3.f, FVector::ZeroVector, 0.16f, 0.06f, Hot(C, 0.8f, 12.f), Hot(C, 0.f, 2.f), 0.05f);
		for (int32 i = 0; i < 6; ++i) Streak(H, Pt, (Refl + FMath::VRand() * 0.4f).GetSafeNormal() * R(6.f, 14.f), 0.012f, Hot(C, 0.6f, 10.f), Hot(C, 0.f, 2.f), R(0.15f, 0.35f));
		if (bRobot)
		{
			if (Chance(0.5f)) MeltMark(W, Hit, Dir, 0.2f, 0.05f, true);
			if (bPerforated)
				for (int32 i = 0; i < 6; ++i)
				{
					const FVector Exit = Pt + Dir * 45.f;
					Streak(H, Exit, Cone(Dir, 25.f) * R(6.f, 14.f), 0.014f, Hot(Fire, 0.5f, 10.f), Hot(Fire, 0.f, 1.f), R(0.2f, 0.45f));
					if (i < 2) Chip(H, Exit, Cone(Dir, 30.f) * R(4.f, 8.f), FVector(0.03f, 0.02f, 0.01f), 1.f);
				}
		}
		else
		{
			Dust(W, Pt + N * 20.f, 0.4f, 1.4f, 0.3f, Refl * 1.5f + N * 0.8f);
			if (Sc && !bGround) Sc->AddChip(Pt, N, Dir, Dmg * 1.5f);
		}
		break;
	}
	case ERobotGunFx::Rotary:
	{
		// a hail: many small hits close together
		for (int32 i = 0; i < 3; ++i) Streak(H, Pt, (Refl + FMath::VRand() * 0.6f).GetSafeNormal() * R(4.f, 11.f), 0.01f, Hot(C, 0.5f, 9.f), Hot(C, 0.f, 2.f), R(0.12f, 0.3f));
		if (!bRobot && bGround && Chance(0.35f)) Dust(W, Pt + N * 10.f, 0.35f, 1.f, 0.32f, N * 1.2f + Refl * 0.6f); // dirt fountains
		break;
	}
	case ERobotGunFx::Dragon:
	{
		// a burning slug: a splash of fire that clings, smoke, and on the ground a scorch dot that may keep burning
		FRobotFx::Flame(W,Pt+N*15.f,N+FVector(0,0,.5f),FVector::UpVector+N*.3f,.4f,.7f,.3f,1.7f);
		for (int32 i = 0; i < 3; ++i) Streak(H, Pt + N * 3.f, (N + FMath::VRand() * 0.7f).GetSafeNormal() * R(2.f, 5.f), 0.014f, Hot(Fire, 0.4f, 10.f), Hot(Fire, 0.f, 1.5f), R(0.4f, 0.8f));
		if (Chance(0.3f)) FRobotFx::Smoke(W, Pt + N * 20.f, 0.3f, 1.2f, 0.55f, FVector(0, 0, 1.f));
		if (bRobot && Chance(0.3f)) MeltMark(W, Hit, Dir, 0.3f, 0.06f, true);
		if (!bRobot && Sc && Chance(0.12f)) Sc->AddFire(Pt, N, 0.35f, 2.5f, 6.f);
		break;
	}
	case ERobotGunFx::Inferno:
	case ERobotGunFx::Phoenix:
	{
		// burning gel sticks to what it hits and keeps burning there
		const bool bPh = S == ERobotGunFx::Phoenix;
		if (Chance(0.4f)) FRobotFx::Flame(W,Pt+N*15.f,N*.5f+FVector(0,0,.5f),FVector::UpVector+N*.2f,.5f,.9f,.4f,bPh?2.f:1.5f);
		if (!bRobot && Sc && Chance(bPh ? 0.18f : 0.1f)) Sc->AddFire(Pt, N, bPh ? 0.6f : 0.45f, bPh ? 5.f : 3.5f, 10.f);
		if (bRobot && bPh && Chance(0.12f)) MeltMark(W, Hit, Dir, 0.45f, 0.08f, true);
		break;
	}
	case ERobotGunFx::HighExplosive:
	{
		// the shell bursts on the face (the blast itself is Explode's): fragments fly, the plate is scorched and holed
		for (int32 i = 0; i < 4; ++i) Chip(H, Pt + N * 5.f, (N + FMath::VRand() * 0.8f).GetSafeNormal() * R(5.f, 12.f), FVector(R(0.03f, 0.07f), R(0.02f, 0.05f), 0.012f) * Sq, R(0.8f, 1.4f));
		if (bRobot) MeltMark(W, Hit, Dir, 0.35f, 0.1f, true);
		break;
	}
	case ERobotGunFx::Rail:
	{
		// an incandescent flash; the hole glows; molten metal or rock sprays out of the far side and back out of the
		// entry; on the ground it tears a long gouge, on a wall it blows out a deep crater
		const FLinearColor Rc = GunCol(D, FLinearColor(0.6f, 0.88f, 1.f));
		Glow(H, Pt + N * 5.f, FVector::ZeroVector, 0.5f * Sq, 0.15f, Hot(Rc, 0.9f, 18.f), Hot(Rc, 0.f, 2.f), 0.1f);
		Ring(H, Pt + N * 4.f, N, 0.1f, 1.2f * Sq, Hot(Rc, 0.7f, 2.f), 0.15f);
		for (int32 i = 0; i < 10; ++i) Streak(H, Pt + N * 3.f, (Refl * 0.7f + FMath::VRand() * 0.7f).GetSafeNormal() * R(6.f, 18.f), 0.016f, Hot(WhiteHot, 0.5f, 14.f), Hot(Fire, 0.f, 2.f), R(0.3f, 0.8f));
		if (bRobot)
		{
			MeltMark(W, Hit, Dir, 1.f, 0.3f * P, true);
			if (bPerforated)
			{
				const FVector Exit = Pt + Dir * 60.f;
				Jet(H, Exit, Dir, 0.3f, 1.4f * Sq, 0.2f, 0.08f, Hot(WhiteHot, 0.6f, 12.f), Hot(Fire, 0.f, 1.f), 0.12f, true);
				for (int32 i = 0; i < 12; ++i) Streak(H, Exit, Cone(Dir, 30.f) * R(8.f, 20.f), 0.018f, Hot(WhiteHot, 0.5f, 14.f), Hot(Fire, 0.f, 2.f), R(0.4f, 1.f));
			}
			FRobotFx::Smoke(W, Pt + N * 20.f, 0.4f * Sq, 1.8f, 0.3f, N * 1.f + FVector(0, 0, 0.7f));
		}
		else
		{
			if (Sc)
			{
				if (bGround) Sc->AddGouge(Pt, N, Dir, 2.5f * P, 0.35f * Sq);
				else Sc->AddChip(Pt, N, Dir, Dmg * 2.5f * P);
			}
			MeltMark(W, Hit, Dir, 0.8f, 0.2f, false);
			for (int32 i = 0; i < 4; ++i) Dust(W, Pt + N * 20.f + FVector::VectorPlaneProject(Dir, N) * R(0.f, 150.f) * P, R(0.5f, 0.9f) * Sq, R(2.f, 3.f), 0.3f, Refl * R(1.f, 3.f) + N * 1.f);
		}
		FRobotFx::Flash(W, Pt + N * 30.f, Rc, 5.f * P, 12.f);
		Shake(W, 0.1f * P);
		break;
	}
	case ERobotGunFx::Plasma:
	{
		// the sheath breaks and the plasma flattens on the face: a hot splash, molten droplets, a glassy melt
		Ring(H, Pt + N * 4.f, N, 0.1f, 0.9f, Hot(C, 0.6f, 4.f), 0.12f);
		for (int32 i = 0; i < 6; ++i) Streak(H, Pt + N * 3.f, (N + FMath::VRand() * 0.8f).GetSafeNormal() * R(3.f, 8.f), 0.014f, Hot(C, 0.6f, 12.f), Hot(Fire, 0.f, 2.f), R(0.3f, 0.7f));
		MeltMark(W, Hit, Dir, 0.75f, 0.15f, bRobot);
		break;
	}
	case ERobotGunFx::Fusion:
	{
		// where the beam bites: metal flashes to vapour and jets back out along the normal; a pool of melt
		Jet(H, Pt, N, 0.2f, 0.9f * Sq, 0.12f, 0.3f, Hot(C, 0.6f, 9.f), Hot(C, 0.f, 0.5f), 0.12f, true);
		for (int32 i = 0; i < 4; ++i) Streak(H, Pt + N * 3.f, (N + FMath::VRand() * 0.7f).GetSafeNormal() * R(3.f, 8.f), 0.012f, Hot(WhiteHot, 0.5f, 12.f), Hot(Fire, 0.f, 2.f), R(0.3f, 0.6f));
		if (Chance(0.4f)) FRobotFx::Smoke(W, Pt + N * 25.f, 0.35f, 1.4f, 0.25f, N * 1.2f + FVector(0, 0, 0.5f));
		MeltMark(W, Hit, Dir, 0.8f * P, 0.12f, bRobot);
		break;
	}
	case ERobotGunFx::Storm:
	{
		// the strike spreads over the surface: short arcs crawl out from the point; armour pits, the ground and
		// walls take a branching Lichtenberg burn
		const FLinearColor Ac = GunCol(D, FLinearColor(0.78f, 0.66f, 1.f));
		for (int32 i = 0; i < 4; ++i)
		{
			const FVector Along = FVector::VectorPlaneProject(FMath::VRand(), N).GetSafeNormal();
			Bolt(W, Pt + N * 3.f, Pt + N * 3.f + Along * R(40.f, 110.f) * Sq, Ac, 0.018f, 0.08f, 0.2f, nullptr);
		}
		for (int32 i = 0; i < 6; ++i) Streak(H, Pt + N * 3.f, (N + FMath::VRand() * 0.8f).GetSafeNormal() * R(4.f, 10.f), 0.01f, Hot(Ac, 0.7f, 12.f), Hot(Ac, 0.f, 2.f), R(0.15f, 0.35f));
		if (Chance(0.4f)) FRobotFx::Smoke(W, Pt + N * 20.f, 0.3f, 1.4f, 0.12f, FVector(0, 0, 0.6f)); // ozone haze
		if (bRobot) MeltMark(W, Hit, Dir, 0.3f, 0.06f, true);
		else if (Sc) Sc->AddLichtenberg(Pt, N, Dir, 1.1f * Sq);
		break;
	}
	default: break;
	}
}

// ------------------------------------------------------------------ blasts

void FRobotWeaponFx::Blast(const UObject* W, const FWeaponDef& D, const FVector& Pos, float RadiusM, const FVector& Normal, bool bGround)
{
	TOptional<FRobotNetFxScope> NetRec; if (Style(D) != ERobotGunFx::None) NetRec.Emplace(W, [&]{ FRobotNetEvent E(ERobotNetEv::GunBlast); FRobotNet::PackWeapon(W, D, E); E.SetA(Pos).SetF(0, RadiusM).SetN(Normal).SetFlag(FRobotNetEvent::FB1, bGround); return E; });
	const ERobotGunFx S = Style(D);
	ARobotFxHost* H = S != ERobotGunFx::None ? ARobotFxHost::Get(W) : nullptr;
	if (!H) return;
	const float P = Power(D), Sq = FMath::Sqrt(P);
	const FVector N = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	const float Rr = FMath::Max(1.f, RadiusM);
	const FLinearColor Fire(1.f, 0.55f, 0.18f);
	switch (S)
	{
	case ERobotGunFx::Missile:
	case ERobotGunFx::HighExplosive:
	{
		// the shock front races out ahead of the fireball; fragments go out in a ring; a second, deeper flash
		Ring(H, Pos + N * 10.f, N, 0.3f, Rr * 1.6f * Sq, Hot(FLinearColor(1.f, 0.9f, 0.8f), 0.6f, 1.6f), 0.18f, 0.55f);
		for (int32 i = 0; i < 6 + int32(P * 4.f); ++i)
			Streak(H, Pos + N * 10.f, (N * 0.4f + FMath::VRand()).GetSafeNormal() * R(12.f, 28.f), 0.02f, Hot(Fire, 0.5f, 10.f), Hot(Fire, 0.f, 1.f), R(0.3f, 0.7f), 9.8f, 0.3f);
		if (S == ERobotGunFx::Missile && P > 1.2f) FRobotFx::Smoke(W, Pos + N * 100.f, 1.4f * Rr * 0.5f, 4.f, 0.55f, N * 1.5f + FVector(0, 0, 1.f)); // a dark mushroom over a big hit
		break;
	}
	case ERobotGunFx::Artillery:
	{
		// a column of earth thrown straight up, a ring of dust rolling out, clods raining back down
		if (bGround)
		{
			for (int32 i = 0; i < 5; ++i)
				FRobotFx::Smoke(W, Pos + FVector(R(-40.f, 40.f), R(-40.f, 40.f), 60.f + i * 70.f * Sq), R(0.8f, 1.3f) * Sq, R(3.f, 4.5f), 0.4f, FVector(R(-0.4f, 0.4f), R(-0.4f, 0.4f), R(3.f, 6.f) * Sq));
			for (int32 i = 0; i < 10; ++i)
			{
				const float A = i * 2.f * PI / 10.f;
				const FVector Out(FMath::Cos(A), FMath::Sin(A), 0.f);
				FRobotFx::Smoke(W, Pos + Out * Rr * 40.f + FVector(0, 0, 30.f), R(0.9f, 1.3f) * Sq, R(3.f, 4.f), 0.36f, Out * R(3.f, 6.f) * Sq + FVector(0, 0, 0.3f));
			}
			FRobotFx::ShockRing(W, Pos + FVector(0, 0, 4.f), Rr * 2.f * Sq, FLinearColor(0.7f, 0.6f, 0.45f));
			for (int32 i = 0; i < 8; ++i)
			{
				FRobotParticle Clod;
				Clod.Look = ERobotFxLook::Smoke;
				Clod.Pos = Pos + FVector(0, 0, 40.f);
				Clod.Vel = (FVector(0, 0, 1.6f) + FMath::VRand()).GetSafeNormal() * R(8.f, 16.f) * Sq;
				Clod.Gravity = 9.8f; Clod.Drag = 0.4f;
				Clod.Size0 = FVector(0.35f); Clod.Size1 = FVector(0.6f);
				Clod.Color0 = Clod.Color1 = FLinearColor(0.18f, 0.14f, 0.1f);
				Clod.Alpha0 = 0.8f; Clod.Life = R(1.f, 1.6f);
				H->Spawn(Clod);
			}
		}
		Shake(W, 0.25f * P);
		break;
	}
	case ERobotGunFx::Plasma:
		Ring(H, Pos + N * 10.f, N, 0.2f, Rr * 1.3f, Hot(GunCol(D, FLinearColor(0.5f, 0.9f, 1.f)), 0.5f, 3.f), 0.16f);
		break;
	default: break;
	}
}
