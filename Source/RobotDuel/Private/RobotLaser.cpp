#include "RobotCombat.h"
#include "RobotNet.h"
#include "RobotAtmosphere.h"
#include "RobotPawn.h"
#include "RobotFx.h"
#include "RobotScars.h"
#include "RobotBallistics.h"
#include "RobotSound.h"
#include "Components/PrimitiveComponent.h"
#include "Engine/World.h"

namespace
{
	float LRand(float A, float B) { return FMath::FRandRange(A, B); }
	/** Random direction within a cone of half-angle ~Spread (radians-ish) round Axis. */
	FVector LCone(const FVector& Axis, float Spread) { return (Axis.GetSafeNormal() + FMath::VRand() * Spread).GetSafeNormal(); }

	/**
	 * What a held beam does to the spot it sits on, at heat K (0 just arrived .. 1 fully soaked).
	 * Physics, roughly: the spot melts and boils off. The vapour plume leaves along the surface normal (it is
	 * pushed off the surface, not drawn up the beam), tipped a little back toward the gun, and then rises as hot
	 * smoke. Molten metal is blown out of the pool by that vapour pressure as a spray of droplets, which arc down
	 * under gravity; on a wall the melt also runs down. The surface round the spot heats and soots, and the burn
	 * is stretched along the beam's line over the surface, longer the more slanted the hit.
	 */
	void HeldSpotFx(const UObject* W, const FVector& Pt, const FVector& N, const FVector& Dir, const FLinearColor& Col, float K, bool bMetal, float& FxT, float Dt)
	{
		ARobotFxHost* H = ARobotFxHost::Get(W);
		if (!H) return;
		const FVector Back = -Dir.GetSafeNormal();
		const FVector PlumeAxis = (N + Back * 0.3f).GetSafeNormal();
		// white-hot spot where the beam sits
		FRobotParticle Spot;
		Spot.Pos = Pt + N * 1.5f;
		Spot.Size0 = FVector(0.07f + 0.1f * K);
		Spot.Size1 = Spot.Size0 * 0.7f;
		Spot.Color0 = FLinearColor(1.f, 0.85f, 0.6f) * (8.f + 10.f * K);
		Spot.Color1 = FLinearColor(1.f, 0.45f, 0.15f) * 4.f;
		Spot.Life = 0.09f;
		H->Spawn(Spot);
		// halo of the glowing pool, the beam's colour fading into hot orange
		FRobotParticle Pool = Spot;
		Pool.Size0 = FVector(0.16f + 0.22f * K);
		Pool.Size1 = Pool.Size0;
		Pool.Color0 = FMath::Lerp(Col, FLinearColor(1.f, 0.4f, 0.1f), 0.6f) * (1.5f + 2.5f * K);
		Pool.Color1 = Pool.Color0 * 0.3f;
		Pool.Alpha0 = 0.6f;
		Pool.Life = 0.12f;
		H->Spawn(Pool);
		// droplets of melt blown out of the pool (metal) / glowing grit (concrete)
		const int32 Drops = FMath::RandRange(0, 1) + FMath::RoundToInt(K * 3.f);
		for (int32 I = 0; I < Drops; ++I)
		{
			FRobotParticle D;
			D.Shape = ERobotFxShape::Sphere;
			D.Pos = Pt + N * 2.f;
			D.Vel = LCone(N + Back * 0.15f, 0.9f) * LRand(1.5f, 4.5f + 3.f * K);
			D.Gravity = 9.8f; D.Drag = 0.6f; D.bFloor = true;
			D.Size0 = FVector(LRand(0.018f, 0.035f));
			D.Size1 = D.Size0 * 0.6f;
			D.Stretch = 0.02f;
			D.Color0 = (bMetal ? FLinearColor(1.f, 0.7f, 0.3f) : FLinearColor(1.f, 0.5f, 0.2f)) * 9.f;
			D.Color1 = FLinearColor(0.9f, 0.18f, 0.03f) * 2.f;
			D.Life = LRand(0.35f, 0.8f);
			H->Spawn(D);
		}
		// melt running down a wall
		if (bMetal && N.Z < 0.5f && K > 0.45f && FMath::FRand() < Dt * 5.f)
		{
			FRobotParticle Run;
			Run.Pos = Pt + N * 1.f;
			Run.Vel = FVector(0, 0, -LRand(0.15f, 0.35f));
			Run.Drag = 0.f;
			Run.Size0 = FVector(0.03f); Run.Size1 = FVector(0.018f, 0.018f, 0.06f);
			Run.Color0 = FLinearColor(1.f, 0.55f, 0.18f) * 6.f; Run.Color1 = FLinearColor(0.6f, 0.1f, 0.02f) * 1.f;
			Run.Life = LRand(0.8f, 1.4f);
			H->Spawn(Run);
		}
		// plume: a light local smoke, thicker as the spot boils; leaves along the normal, then rises
		FxT -= Dt;
		if (FxT <= 0.f)
		{
			FxT = FMath::Lerp(0.22f, 0.08f, K);
			const FVector Vel = PlumeAxis * (0.6f + 1.4f * K) + FVector(0, 0, 0.5f);
			FRobotFx::Smoke(W, Pt + N * (8.f + 10.f * K), 0.2f + 0.35f * K, 0.9f + 1.1f * K, bMetal ? 0.22f : 0.3f, Vel);
			// a lick of flame from burning paint / coatings once the spot is properly hot
			if (K > 0.3f && FMath::FRand() < 0.55f)
			{
				FRobotParticle F;
				F.Pos = Pt + N * 5.f;
				F.Vel = PlumeAxis * LRand(0.8f, 1.6f) + FVector(0, 0, 0.6f);
				F.Gravity = -1.5f; F.Drag = 1.f;
				F.Size0 = FVector(0.06f + 0.08f * K); F.Size1 = FVector(0.16f + 0.18f * K);
				F.Color0 = FLinearColor(1.f, 0.55f, 0.15f) * 5.f; F.Color1 = FLinearColor(0.8f, 0.15f, 0.03f) * 0.8f;
				F.Life = LRand(0.25f, 0.45f);
				H->Spawn(F);
			}
			if (K > 0.15f) H->Flash(Pt + N * 25.f, FLinearColor(1.f, 0.55f, 0.25f), 0.8f + 1.6f * K, 4.f + 3.f * K, 0.25f);
		}
	}
}

float FRobotWeapon::DwellHeat() const
{
	const FWeaponDef& D = Fit.Def;
	if (!D.bHold || D.HoldTime <= 0.f) return 0.f;
	const float T = FMath::Clamp(DwellT / D.HoldTime, 0.f, 1.f);
	return T * T * (3.f - 2.f * T);
}

void URobotCombatSubsystem::LaserShot(ARobotPawn* Owner, const FRobotShot& Shot, const FVector& Origin, const FVector& Direction, const FHitResult& Hit, bool bHit)
{
	if (FRobotNet::IsClient(this)) return; // online client: the server decides
	const FWeaponDef& D = Shot.Def;
	const FVector End=bHit?FVector(Hit.ImpactPoint):Origin+Direction*FRobotBallistics::SceneReachM(this,Origin)*RD_M;
	FRobotBeamTransport Path;
	if (auto* Air = URobotAtmosphereSubsystem::Get(this))
		Path = Air->Transport(Origin, End, Shot.Damage, D.BeamFocusRangeM > 0.f ? D.BeamFocusRangeM : D.Range);
	else
	{
		Path.SpotArea = 1.f + FMath::Square(FVector::Dist(Origin, End) / RD_M / FMath::Max(1.f, D.Range));
		Path.Irradiance = 1.f / Path.SpotArea;
		Path.Sections.Add({ Origin, End, 1.f, 1.f, Path.SpotArea });
	}
	FRobotWeapon* Gun = nullptr;
	if (Owner)
		for (FRobotWeapon& W : Owner->Weapons) if (W.PartKey == Shot.WeaponKey)
		{ W.LastBeamEfficiency = Path.Irradiance; W.LastDustTransmission = FMath::Exp(-Path.DustOpticalDepth); Gun = &W; break; }
	const bool bHold = D.bHold && Gun;
	// ---- continuous beam: how long it has stayed on this spot ----
	float HoldK = 0.f, DwellDt = 0.f;
	if (bHold)
	{
		const float Now = float(GetWorld()->GetTimeSeconds());
		UPrimitiveComponent* Comp = bHit ? Hit.GetComponent() : nullptr;
		const float Gap = Now - Gun->DwellLast;
		bool bSame = false;
		if (Comp && Gun->DwellComp.Get() == Comp && Gap < 0.25f)
		{
			const FVector Anchor = Comp->GetComponentTransform().TransformPosition(Gun->DwellLocal);
			// the spot is about a hand wide; wandering further off starts a fresh spot
			bSame = FVector::Dist(Anchor, Hit.ImpactPoint) < 35.f;
			if (bSame)
			{
				DwellDt = FMath::Min(Gap, 0.25f);
				Gun->DwellT += DwellDt;
				// the anchor creeps after the aim, so slow tracking jitter does not reset the heat
				Gun->DwellLocal = FMath::Lerp(Gun->DwellLocal, Comp->GetComponentTransform().InverseTransformPosition(Hit.ImpactPoint), 0.15f);
			}
		}
		if (!bSame)
		{
			// off the old spot: the heat drains quickly rather than all at once
			Gun->DwellT = Gap < 0.25f ? Gun->DwellT * 0.35f : 0.f;
			Gun->DwellComp = Comp;
			if (Comp) Gun->DwellLocal = Comp->GetComponentTransform().InverseTransformPosition(Hit.ImpactPoint);
			DwellDt = FMath::Min(Gap, 0.1f);
		}
		if (Gap >= 0.25f) { Gun->DwellShown = 0.f; Gun->DwellShowT = 0.f; }
		Gun->DwellLast = Now;
		HoldK = Gun->DwellHeat();
		// the cutter's own sound: the emitter hum and the burn on the spot, heating with it (the clients get it too)
		const AActor* HitActor = bHit ? Hit.GetActor() : nullptr;
		const bool bMetalSpot = Cast<ARobotPawn>(HitActor) || (Comp && Comp->ComponentHasTag(TEXT("Metal")));
		FRobotSound::Beam(Owner, int32(Gun - Owner->Weapons.GetData()), Shot.Mk - 1, D.HoldTime, D.FuseTier >= 1, Origin, End, bHit, bMetalSpot, HoldK);
	}
	const FLinearColor Color = URobotDuelDataSubsystem::HexColor(D.Col, FLinearColor(1.f, 0.35f, 0.29f));
	const float Width = (D.BeamW > 0.f ? D.BeamW : 0.09f) * (bHold ? 1.f + 0.6f * HoldK + 0.12f * FMath::Sin(Time * 47.f) + 0.5f * FMath::Square(Gun->HeatFraction()) : 1.f); // a hot emitter's beam spreads
	// a held beam is redrawn every tick; each piece lives a little longer than the tick so it reads as one beam
	const float BeamLife = bHold ? FMath::Clamp(1.7f / FMath::Max(1.f, D.FireRate), 0.06f, 0.16f) : 0.12f;
	// Keep beam drawing bounded even when many overlapping aerosol cells split the optical path.
	const float DrawLength = FMath::Max(1.f, float(FVector::Dist(Origin, End)) / 18.f);
	FVector Start = Origin;
	float StartPower = 1.f;
	for (int32 I = 0; I < Path.Sections.Num(); ++I)
	{
		const FRobotBeamSection& S = Path.Sections[I];
		if (FVector::Dist(Start, S.B) < DrawLength && I + 1 < Path.Sections.Num()) continue;
		FRobotFx::Beam(this, Start, S.B, Color, Width * FMath::Sqrt(S.SpotArea), BeamLife, (StartPower + S.PowerOut) * 0.5f / S.SpotArea, false);
		if(D.Fx==TEXT("fusion"))FRobotFx::Beam(this,Start,S.B,FLinearColor::White,Width*.25f,BeamLife,(StartPower+S.PowerOut)*.5f/S.SpotArea,false);
		Start = S.B; StartPower = S.PowerOut;
	}
	if (!bHit || Shot.Damage * Path.Irradiance <= KINDA_SMALL_NUMBER) return;
	FRobotShot Delivered = Shot;
	Delivered.Damage *= Path.Irradiance; Delivered.Pen *= Path.Irradiance;
	Delivered.Def.Burn.Dps *= Path.Irradiance; Delivered.Def.Incend.Dps *= Path.Irradiance;
	if (!bHold) { Impact(Owner, Delivered, Hit, Direction, Delivered.Damage, false); return; }

	// held on one spot the metal heats through: more damage, and it melts deeper into the armour.
	// A hot emitter lases less efficiently and its optics defocus (thermal lensing): up to 35% less power near the limit.
	const float GunHeat = Gun->HeatFraction();
	const float Ramp = (1.f + (FMath::Max(1.f, D.HoldMax) - 1.f) * HoldK) * (1.f - 0.35f * GunHeat * GunHeat);
	Delivered.Damage *= Ramp;
	Delivered.Pen *= 1.f + 1.2f * HoldK;
	const float Before = Owner->Tally.Dmg;
	bMuteFloat = true; // fifteen tiny numbers a second would bury the HUD; one running total is shown instead
	Impact(Owner, Delivered, Hit, Direction, Delivered.Damage, false);
	bMuteFloat = false;
	const FVector N = Hit.ImpactNormal.GetSafeNormal();
	ARobotPawn* Victim = Cast<ARobotPawn>(Hit.GetActor());
	Gun->DwellShown += Owner->Tally.Dmg - Before;
	Gun->DwellShowT -= DwellDt;
	if (Victim && Gun->DwellShown >= 1.f && Gun->DwellShowT <= 0.f)
	{
		Gun->DwellShowT = 0.4f;
		Float(Hit.ImpactPoint + N * 20.f, FString::Printf(TEXT("%.0f"), Gun->DwellShown), FMath::Lerp(FLinearColor(1.f, 0.75f, 0.45f), FLinearColor(1.f, 0.35f, 0.15f), HoldK), 0.85f + 0.4f * HoldK);
		Gun->DwellShown = 0.f;
	}
	// what it leaves: a glowing pool, spray, a little smoke, and a lasting scar of melted metal
	if (Victim && (Victim->bSafe || Victim->bDead || Friendly(Victim, Owner))) return;
	UPrimitiveComponent* Surf = Hit.GetComponent();
	const bool bMetal = Victim || (Surf && Surf->ComponentHasTag(TEXT("Metal")));
	HeldSpotFx(this, Hit.ImpactPoint, N, Direction, Color, HoldK, bMetal, Gun->HoldFxT, FMath::Max(DwellDt, 0.03f));
	if (Surf && !(Surf->ComponentHasTag(TEXT("Soft"))))
		if (ARobotScars* Sc = ARobotScars::Get(this))
			Sc->AddMelt(Surf, Hit.ImpactPoint, N, Direction, HoldK, FMath::Max(DwellDt, 0.03f), bMetal);
}
