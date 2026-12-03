#include "RobotTread.h"
#include "RobotPawn.h"
#include "RobotSound.h"
#include "RobotFx.h"
#include "RobotScars.h"
#include "RobotPrintArt.h"
#include "RobotVillageScenery.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotDuelTypes.h"
#include "Components/AudioComponent.h"
#include "Components/SceneComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "Engine/HitResult.h"
#include "CollisionQueryParams.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"

// ------------------------------------------------------------------ the mix

float FRobotTreadMix::MassK(float MassT) { return FMath::Clamp((MassT - 20.f) / 70.f, 0.f, 1.f); }

const TCHAR* FRobotTreadMix::Weight(float MassT) { return MassT < 38.f ? TEXT("l") : MassT < 60.f ? TEXT("m") : TEXT("h"); }

float FRobotTreadMix::Within(float MassT)
{
	const float Lo = MassT < 38.f ? 20.f : MassT < 60.f ? 38.f : 60.f, Hi = MassT < 38.f ? 38.f : MassT < 60.f ? 60.f : 90.f;
	return FMath::Clamp((MassT - Lo) / (Hi - Lo), 0.f, 1.f);
}

float FRobotTreadMix::Voice(const FString& Chassis)
{
	uint32 H = 0;
	for (const TCHAR C : Chassis) H = (H * 31u + uint32(C)) & 0xffffu;
	return 0.94f + 0.12f * float(H % 1000u) / 999.f;
}

float FRobotTreadMix::CadenceGain(float StepsPerSec) { return FMath::Clamp(1.15f - 0.06f * StepsPerSec, 0.7f, 1.f); }

ERobotGround FRobotTreadMix::Ground(ERobotImpactSurface Surface)
{
	switch (Surface)
	{
	case ERobotImpactSurface::Soil: case ERobotImpactSurface::Wood: return ERobotGround::Soil;
	case ERobotImpactSurface::Snow: return ERobotGround::Snow;
	case ERobotImpactSurface::Metal: return ERobotGround::Metal;
	default: return ERobotGround::Hard; // concrete, brick, asphalt, glass, ice
	}
}

const TCHAR* FRobotTreadMix::GroundName(ERobotGround Ground)
{
	return Ground == ERobotGround::Soil ? TEXT("soil") : Ground == ERobotGround::Snow ? TEXT("snow") : Ground == ERobotGround::Metal ? TEXT("metal") : TEXT("hard");
}

bool FRobotTreadMix::TakesPrint(ERobotImpactSurface Surface) { return Surface == ERobotImpactSurface::Soil || Surface == ERobotImpactSurface::Snow; }

ERobotFooting FRobotTreadMix::Footing(ERobotImpactSurface Surface, bool bSandy, float Mud01)
{
	switch (Surface)
	{
	case ERobotImpactSurface::Soil: return bSandy ? ERobotFooting::Sand : Mud01 >= 0.5f ? ERobotFooting::Mud : ERobotFooting::Turf;
	case ERobotImpactSurface::Snow: return ERobotFooting::Snow;
	case ERobotImpactSurface::Ice: return ERobotFooting::Ice;
	default: return ERobotFooting::Firm; // asphalt, concrete, brick, metal, wood, glass
	}
}

const TCHAR* FRobotTreadMix::LegsName(const FString& Legs) { return Legs == TEXT("strider") ? TEXT("strider") : Legs == TEXT("paws") ? TEXT("paws") : TEXT("walker"); }

FRobotTreadMix::FLayer FRobotTreadMix::GroundLayer(float MassT, const FString& Chassis, float StepsPerSec)
{
	const float K = MassK(MassT);
	FLayer L;
	L.Vol = (0.30f + 0.34f * K) * CadenceGain(StepsPerSec);
	L.Pitch = Voice(Chassis) * (1.05f - 0.10f * Within(MassT));
	L.RangeM = 34.f + 34.f * K;
	return L;
}

FRobotTreadMix::FLayer FRobotTreadMix::MechLayer(float MassT, const FString& Chassis, float StepsPerSec)
{
	const float K = MassK(MassT);
	FLayer L;
	L.Vol = (0.20f + 0.16f * K) * CadenceGain(StepsPerSec);
	L.Pitch = Voice(Chassis) * (1.14f - 0.30f * K);
	L.RangeM = 30.f + 12.f * K;
	return L;
}

FRobotTreadMix::FLayer FRobotTreadMix::ServoLayer(float MassT, const FString& Chassis, const FString& Legs, float SwingSec)
{
	const float K = MassK(MassT);
	// the clip is one swing long; a quicker swing plays it faster, so a sprinting scout whines and a titan groans
	const float Base = Legs == TEXT("strider") ? 0.22f : Legs == TEXT("paws") ? 0.16f : 0.26f;
	FLayer L;
	L.Vol = 0.10f + 0.08f * K;
	L.Pitch = Voice(Chassis) * FMath::Clamp(Base / FMath::Max(0.02f, SwingSec), 0.75f, 1.5f) * (1.08f - 0.20f * K);
	L.RangeM = 22.f + 10.f * K;
	return L;
}

FRobotTreadMix::FLayer FRobotTreadMix::HumLayer(float MassT, const FString& Chassis, float Load)
{
	const float K = MassK(MassT);
	Load = FMath::Clamp(Load, 0.f, 1.f);
	FLayer L;
	L.Vol = (0.16f + 0.14f * K) * (0.6f + 0.4f * Load);
	L.Pitch = Voice(Chassis) * (1.12f - 0.24f * K) * (0.94f + 0.14f * Load);
	L.RangeM = 24.f + 20.f * K;
	return L;
}

FRobotTreadMix::FLayer FRobotTreadMix::GearLayer(float MassT, const FString& Chassis, const FString& Legs, float Speed01)
{
	const float K = MassK(MassT);
	Speed01 = FMath::Clamp(Speed01, 0.f, 1.f);
	FLayer L;
	if (Legs == TEXT("tracks"))
	{
		L.Vol = (0.16f + 0.18f * K) * FMath::Pow(Speed01, 0.8f); // standing tracks are silent
		L.Pitch = Voice(Chassis) * (0.6f + 0.6f * Speed01);       // the links go by faster
		L.RangeM = 40.f + 25.f * K;
	}
	else if (Legs == TEXT("hover"))
	{
		L.Vol = (0.13f + 0.08f * K) * (0.55f + 0.45f * Speed01);  // the pods hold it up even at rest
		L.Pitch = Voice(Chassis) * (1.05f - 0.15f * K) * (0.9f + 0.25f * Speed01);
		L.RangeM = 34.f + 10.f * K;
	}
	return L;
}

// ------------------------------------------------------------------ in the world

namespace
{
	/** Prints are laid only where a camera is near enough to see them. */
	constexpr float PrintSightCm = 14000.f;
	/** A rut is laid each time a track has rolled this far (m). */
	constexpr float RutStepM = 1.6f;

	struct FDriveState
	{
		TWeakObjectPtr<UAudioComponent> Hum, Gear;
		FString HumName;
		/** when a loop that would not start may be tried again (world seconds) */
		double HumRetry = 0.0, GearRetry = 0.0;
		float Load = 0.f, Speed = 0.f;
		FVector RutFrom[2] = { FVector::ZeroVector, FVector::ZeroVector };
		bool bRut = false;
	};

	TMap<TWeakObjectPtr<ARobotPawn>, FDriveState>& Drives()
	{
		static TMap<TWeakObjectPtr<ARobotPawn>, FDriveState> Map;
		return Map;
	}

	void Silence(TWeakObjectPtr<UAudioComponent>& Loop)
	{
		if (UAudioComponent* A = Loop.Get()) { A->Stop(); A->DestroyComponent(); }
		Loop.Reset();
	}

	/** Is a local camera within RangeCm of P? (Prints do not depend on there being a sound card.) */
	bool Seen(const UWorld* World, const FVector& P, float RangeCm)
	{
		for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* Pc = It->Get();
			if (Pc && Pc->IsLocalController() && Pc->PlayerCameraManager && FVector::DistSquared(Pc->PlayerCameraManager->GetCameraLocation(), P) < FMath::Square(RangeCm)) return true;
		}
		return false;
	}

	/** The ground under P: what it is made of and exactly where. False over a hole in the map. */
	bool GroundUnder(const ARobotPawn& Robot, const FVector& P, FHitResult& Hit)
	{
		FCollisionQueryParams Q(SCENE_QUERY_STAT(RobotTread), false, &Robot);
		return Robot.GetWorld()->LineTraceSingleByChannel(Hit, P + FVector(0.f, 0.f, 150.f), P - FVector(0.f, 0.f, 300.f), ECC_Visibility, Q) && Hit.GetComponent();
	}

	/** Own machinery is heard through the frame in the cockpit view (which has its own cabin hum); the rest is dulled by armour. */
	void CabinTone(UAudioComponent& Loop, const FVector& At, float& Gain)
	{
		const float Muffle = FRobotSound::CabinMuffle;
		if (Muffle <= 0.f) { Loop.SetLowPassFilterEnabled(false); return; }
		const bool bOwn = FVector::DistSquared(At, FRobotSound::CabinPos) < FMath::Square(700.f);
		Gain *= bOwn ? 1.f - 0.7f * Muffle : 1.f - 0.3f * Muffle;
		Loop.SetLowPassFilterEnabled(true);
		Loop.SetLowPassFilterFrequency(FMath::Lerp(16000.f, bOwn ? 900.f : 2400.f, Muffle));
	}

	/** Start, retune or drop one loop so that it only runs while somebody can hear it. */
	void RunLoop(ARobotPawn& Robot, TWeakObjectPtr<UAudioComponent>& Loop, double& RetryAt, const FString& Name, const FRobotTreadMix::FLayer& L)
	{
		UWorld* World = Robot.GetWorld();
		const FVector At = Robot.GetActorLocation();
		const bool bPlaying = Loop.IsValid();
		// a little further out before it is dropped than before it is started, so it does not flutter at the edge
		const bool bWanted = L.Vol > 0.004f && FRobotSound::Volume > 0.f && UGameplayStatics::AreAnyListenersWithinRange(World, At, L.RangeM * 100.f * (bPlaying ? 1.2f : 1.f));
		if (!bWanted) { Silence(Loop); return; }
		if (!bPlaying)
		{
			const double Now = World->GetTimeSeconds();
			if (Now < RetryAt) return;
			Loop = FRobotSound::Loop(Robot.GetRootComponent(), Name, L.Vol, L.RangeM, L.Pitch);
			if (!Loop.IsValid()) { RetryAt = Now + 2.0; return; } // no clip, no free voice: do not ask again every frame
		}
		float Gain = L.Vol * FRobotSound::Volume;
		CabinTone(*Loop, At, Gain);
		Loop->SetVolumeMultiplier(FMath::Max(0.001f, Gain));
		Loop->SetPitchMultiplier(FMath::Clamp(L.Pitch, 0.4f, 2.5f));
	}
}

namespace
{
	/** What the ground under a foot is, as a foot cares. False over a hole in the map or on another machine. */
	bool FootingUnder(const ARobotPawn& Robot, const FVector& Foot, FHitResult& Hit, ERobotFooting& Footing)
	{
		Footing = ERobotFooting::Firm;
		if (!GroundUnder(Robot, Foot, Hit) || Cast<ARobotPawn>(Hit.GetActor())) return false;
		const UPrimitiveComponent* C = Hit.GetComponent();
		// the two villages paint bare, wet earth into their terrain (worn paths, verges, beds): the same mask says where it is mud
		const float Mud = C->ComponentHasTag(TEXT("FootMud")) ? 1.f : C->ComponentHasTag(TEXT("Ground")) ? FRobotGround::Mud(float(Hit.ImpactPoint.X), float(Hit.ImpactPoint.Y)) : 0.f;
		Footing = FRobotTreadMix::Footing(FRobotFx::SurfaceAt(Hit), C->ComponentHasTag(TEXT("FootSand")), Mud);
		return true;
	}

	ERobotPrintGround PrintGround(ERobotFooting Footing)
	{
		return Footing == ERobotFooting::Snow ? ERobotPrintGround::Snow : Footing == ERobotFooting::Mud ? ERobotPrintGround::Mud : Footing == ERobotFooting::Sand ? ERobotPrintGround::Sand : ERobotPrintGround::Earth;
	}

	/**
	 * What a sliding foot throws: clods (or lumps of snow, chips of ice) and a low puff, from At along Dir (flat, unit).
	 * Amount 0..1 = how far it slid against the most this ground allows.
	 */
	void Spray(const ARobotPawn& Robot, ERobotFooting Footing, const FVector& At, const FVector& Dir, float Amount, float HalfWidthCm)
	{
		ARobotFxHost* Host = ARobotFxHost::Get(&Robot);
		if (!Host || Amount <= 0.f) return;
		const bool bSnow = Footing == ERobotFooting::Snow, bIce = Footing == ERobotFooting::Ice, bSand = Footing == ERobotFooting::Sand, bMud = Footing == ERobotFooting::Mud;
		const FVector Side(-Dir.Y, Dir.X, 0.f);
		const float Heavy = FMath::Lerp(0.8f, 1.3f, FRobotTreadMix::MassK(Robot.Stats.Mass));
		// sand flies as a sheet of grains, ice gives only a few chips, mud and snow come off in lumps
		const int32 Clods = bIce ? FMath::RoundToInt(4.f * Amount) : bSand ? FMath::RoundToInt(5.f * Amount) : FMath::RoundToInt((bMud || bSnow ? 12.f : 7.f) * Amount);
		for (int32 I = 0; I < Clods; ++I)
		{
			FRobotParticle P;
			P.Look = bSnow ? ERobotFxLook::Snow : bIce ? ERobotFxLook::Ice : ERobotFxLook::Soil;
			P.Shape = ERobotFxShape::Shard;
			P.Pos = At + Side * FMath::FRandRange(-HalfWidthCm, HalfWidthCm) + FVector(0.f, 0.f, FMath::FRandRange(2.f, 7.f));
			const FVector Throw = (Dir + Side * FMath::FRandRange(-0.45f, 0.45f)).GetSafeNormal();
			P.Vel = Throw * FMath::FRandRange(1.2f, 3.6f) * (0.6f + 0.6f * Amount) + FVector(0.f, 0.f, FMath::FRandRange(0.9f, 2.6f) * (0.6f + 0.5f * Amount));
			P.Gravity = 9.8f; P.Drag = FMath::FRandRange(0.3f, 0.9f);
			P.bFloor = true; P.Restitution = bIce ? 0.3f : 0.08f; P.SurfaceFriction = bIce ? 0.15f : 0.6f;
			const float Size = FMath::FRandRange(0.035f, 0.10f) * Heavy * (bIce ? 0.6f : 1.f);
			P.Size0 = FVector(Size * FMath::FRandRange(0.8f, 1.4f), Size * FMath::FRandRange(0.6f, 1.1f), Size * (bIce ? 0.2f : FMath::FRandRange(0.4f, 0.8f)));
			P.Size1 = P.Size0 * 0.9f;
			P.Life = FMath::FRandRange(0.7f, 1.3f); P.Hold = 0.7f;
			P.Rot = FMath::VRand().ToOrientationQuat(); P.Spin = FMath::FRandRange(-14.f, 14.f);
			Host->Spawn(P);
		}
		if (bIce || bMud) return; // nothing fine and dry to hang in the air
		const FLinearColor Dust = bSnow ? FLinearColor(0.9f, 0.93f, 0.98f) : bSand ? FLinearColor(0.62f, 0.52f, 0.38f) : FLinearColor(0.43f, 0.33f, 0.21f);
		const int32 Puffs = FMath::RoundToInt((bSand || bSnow ? 4.f : 2.f) * Amount);
		for (int32 I = 0; I < Puffs; ++I)
		{
			FRobotParticle P;
			P.Look = ERobotFxLook::Smoke;
			P.Pos = At + Side * FMath::FRandRange(-HalfWidthCm, HalfWidthCm) + FVector(0.f, 0.f, 8.f);
			P.Vel = Dir * FMath::FRandRange(0.6f, 1.8f) + FVector(0.f, 0.f, FMath::FRandRange(0.15f, 0.5f));
			P.Drag = 3.f; P.Gravity = 0.3f; P.WindBorne = 0.6f;
			const float S = Heavy * FMath::FRandRange(0.8f, 1.2f);
			P.Size0 = FVector(0.22f, 0.18f, 0.12f) * S;
			P.Size1 = FVector(0.75f, 0.6f, 0.35f) * S;
			P.Color0 = Dust * FMath::FRandRange(0.8f, 0.95f); P.Color1 = Dust;
			P.Alpha0 = (bSand || bSnow ? 0.42f : 0.28f) * FMath::Lerp(0.6f, 1.f, Amount); P.FadeIn = 0.1f; P.Hold = 0.2f;
			P.Life = FMath::FRandRange(0.6f, 1.f);
			Host->Spawn(P);
		}
	}

	/** Dirt is thrown only where somebody stands near enough to see it fly. */
	constexpr float SpraySightCm = 6000.f;
}

ERobotFooting FRobotTread::FootingAt(const ARobotPawn& Robot, const FVector& Foot)
{
	const UWorld* World = Robot.GetWorld();
	// the walk is drawn on each machine for itself: where nobody is watching it is plain
	if (!World || World->GetNetMode() == NM_DedicatedServer || !World->IsGameWorld()) return ERobotFooting::Firm;
	FHitResult Hit;
	ERobotFooting Footing;
	FootingUnder(Robot, Foot, Hit, Footing);
	return Footing;
}

void FRobotTread::Footfall(ARobotPawn& Robot, const FVector& Foot, float StepsPerSec, float Gain)
{
	UWorld* World = Robot.GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !World->IsGameWorld()) return;
	const float MassT = Robot.Stats.Mass;
	const FString& Legs = Robot.Loadout.Legs;
	const FRobotTreadMix::FLayer G = FRobotTreadMix::GroundLayer(MassT, Robot.Loadout.Chassis, StepsPerSec);
	if (!UGameplayStatics::AreAnyListenersWithinRange(World, Foot, G.RangeM * 100.f)) return;

	FHitResult Hit;
	const bool bGround = GroundUnder(Robot, Foot, Hit);
	// standing on another machine (or on nothing the map knows): steel
	const bool bOnRobot = bGround && Cast<ARobotPawn>(Hit.GetActor()) != nullptr;
	const ERobotImpactSurface Surface = !bGround ? ERobotImpactSurface::Concrete : bOnRobot ? ERobotImpactSurface::Metal : FRobotFx::SurfaceAt(Hit);
	const FVector At = bGround ? FVector(Hit.ImpactPoint) : Foot;
	Gain = FMath::Clamp(Gain, 0.f, 1.f);
	FRobotSound::Play(&Robot, FString::Printf(TEXT("step_%s_%s"), FRobotTreadMix::GroundName(FRobotTreadMix::Ground(Surface)), FRobotTreadMix::Weight(MassT)),
		At, G.Vol * Gain, G.RangeM, 0.05f, false, G.Pitch);
	// the foot's own mechanism is a detail: only close by, and not when the fight already fills the mix
	const FRobotTreadMix::FLayer M = FRobotTreadMix::MechLayer(MassT, Robot.Loadout.Chassis, StepsPerSec);
	if (FRobotSound::Voices() < 40 && UGameplayStatics::AreAnyListenersWithinRange(World, Foot, M.RangeM * 100.f))
		FRobotSound::Play(&Robot, FString::Printf(TEXT("step_mech_%s"), FRobotTreadMix::LegsName(Legs)), At, M.Vol * Gain, M.RangeM, 0.04f, false, M.Pitch);
}

void FRobotTread::Skid(ARobotPawn& Robot, const FRobotGaitEvent& Land)
{
	const float Len = float(Land.Skid.Size());
	if (Len < 2.5f) return;
	UWorld* World = Robot.GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !World->IsGameWorld()) return;
	const FVector Foot(Land.Pos.X, Land.Pos.Y, Land.Z);
	if (!Seen(World, Foot, SpraySightCm)) return;
	const FRobotFootingDef& Def = FRobotFootingDef::Of(Land.Footing);
	const FVector Dir(Land.Skid.X / Len, Land.Skid.Y / Len, 0.f);
	// it ploughs with its leading edge: the toes when it slides on forward
	const FVector Fwd(FMath::Cos(Land.Yaw), FMath::Sin(Land.Yaw), 0.f);
	const float Along = FMath::Abs(float(FVector::DotProduct(Dir, Fwd)));
	Spray(Robot, Land.Footing, Foot + Fwd * 15.f + Dir * FMath::Lerp(32.f, 50.f, Along), Dir, FMath::Clamp(Len / FMath::Max(1.f, Def.SkidCm * 1.6f), 0.f, 1.f), FMath::Lerp(40.f, 26.f, Along));
}

void FRobotTread::Print(ARobotPawn& Robot, const FRobotGaitEvent& Lift, bool bPad)
{
	UWorld* World = Robot.GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !World->IsGameWorld()) return;
	const FRobotFootingDef& Def = FRobotFootingDef::Of(Lift.Footing);
	const float PushLen = float(Lift.Push.Size());
	if (!Def.bPrint && PushLen < 2.5f) return;
	float HalfAlong, HalfAcross, Ankle;
	RobotPrintArt::Extent(bPad ? RobotPrintArt::KindPad : RobotPrintArt::KindSole, HalfAlong, HalfAcross, Ankle);
	const FVector Fwd(FMath::Cos(Lift.Yaw), FMath::Sin(Lift.Yaw), 0.f);
	// the middle of the foot where it stood at rest: the sole is set ahead of the ankle
	const FVector Mid = FVector(Lift.Pos.X, Lift.Pos.Y, Lift.Z) + Fwd * Ankle;
	if (PushLen >= 2.5f && Seen(World, Mid, SpraySightCm))
	{
		// what the foot kicked back as it drove the robot on, off its trailing edge
		const FVector Dir(Lift.Push.X / PushLen, Lift.Push.Y / PushLen, 0.f);
		Spray(Robot, Lift.Footing, Mid + Dir * (HalfAlong * 0.8f + PushLen), Dir, FMath::Clamp(PushLen / FMath::Max(1.f, Def.PushCm * 1.6f), 0.f, 1.f) * 0.8f, HalfAcross * 0.8f);
	}
	if (!Def.bPrint || !Seen(World, Mid, PrintSightCm)) return;
	// the ground is asked again where the print goes: a foot may have landed across the edge of a road
	FHitResult Hit;
	ERobotFooting Under;
	if (!FootingUnder(Robot, Mid, Hit, Under) || !FRobotFootingDef::Of(Under).bPrint) return;
	if (ARobotScars* Scars = ARobotScars::Get(&Robot))
		Scars->AddFootPrint(bPad ? ERobotPrint::Pad : ERobotPrint::Sole, Hit.ImpactPoint, Hit.ImpactNormal, Fwd, PrintGround(Under), Lift.Skid, Lift.Push, Lift.Twist);
}

void FRobotTread::Swing(ARobotPawn& Robot, const FVector& Foot, float SwingSec)
{
	UWorld* World = Robot.GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !World->IsGameWorld()) return;
	const FRobotTreadMix::FLayer S = FRobotTreadMix::ServoLayer(Robot.Stats.Mass, Robot.Loadout.Chassis, Robot.Loadout.Legs, SwingSec);
	const FVector Knee = Foot + FVector(0.f, 0.f, Robot.HipM * 0.5f * RD_M);
	if (FRobotSound::Voices() >= 40 || !UGameplayStatics::AreAnyListenersWithinRange(World, Knee, S.RangeM * 100.f)) return;
	FRobotSound::Play(&Robot, FString::Printf(TEXT("leg_servo_%s"), FRobotTreadMix::LegsName(Robot.Loadout.Legs)), Knee, S.Vol, S.RangeM, 0.03f, false, S.Pitch);
}

void FRobotTread::Drive(ARobotPawn& Robot, float Dt, const FVector Feet[2])
{
	UWorld* World = Robot.GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !World->IsGameWorld()) return;
	if (Robot.Stats.Mass < 5.f) return; // a mule is not a walking power station
	TMap<TWeakObjectPtr<ARobotPawn>, FDriveState>& Map = Drives();
	// robots that are gone take their entries with them (their loops died with their components)
	static int32 Sweep = 0;
	if (++Sweep >= 600) { Sweep = 0; for (auto It = Map.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent(); }
	FDriveState& S = Map.FindOrAdd(&Robot);

	// a wreck is quiet, and so are the machines standing in the menu
	const ARobotDuelGameMode* Mode = World->GetAuthGameMode<ARobotDuelGameMode>();
	const bool bOut = Robot.IsOut() || (Mode && Mode->State == ERobotMatchState::Menu);
	const FString& Legs = Robot.Loadout.Legs;
	const float Speed01 = bOut ? 0.f : FMath::Clamp(float(Robot.Vel.Size2D()) / FMath::Max(1.f, Robot.Stats.Speed), 0.f, 1.f);
	const float Want = bOut ? 0.f : FMath::Clamp(0.75f * Speed01 + 0.25f * FMath::Abs(Robot.Input.Throttle), 0.f, 1.f);
	S.Load = FMath::FInterpTo(S.Load, Want, Dt, 3.f);   // a reactor takes a moment to answer the throttle
	S.Speed = FMath::FInterpTo(S.Speed, Speed01, Dt, 6.f);

	FRobotTreadMix::FLayer Hum = FRobotTreadMix::HumLayer(Robot.Stats.Mass, Robot.Loadout.Chassis, S.Load);
	if (bOut) Hum.Vol = 0.f;
	const FString& Reactor = Robot.Loadout.Reactor;
	const FString HumName = FString::Printf(TEXT("hum_%s"), Reactor == TEXT("light") ? TEXT("light") : Reactor == TEXT("heavy") ? TEXT("heavy") : TEXT("standard"));
	if (HumName != S.HumName) { Silence(S.Hum); S.HumName = HumName; } // refitted with another reactor
	RunLoop(Robot, S.Hum, S.HumRetry, HumName, Hum);

	FRobotTreadMix::FLayer Gear = FRobotTreadMix::GearLayer(Robot.Stats.Mass, Robot.Loadout.Chassis, Legs, S.Speed);
	if (bOut) Gear.Vol = 0.f;
	RunLoop(Robot, S.Gear, S.GearRetry, Legs == TEXT("tracks") ? TEXT("tracks_loop") : TEXT("hover_loop"), Gear);

	// tracks press a rut into soft ground, one length at a time
	if (Legs != TEXT("tracks") || bOut || !Feet) { S.bRut = false; return; }
	if (!S.bRut) { S.RutFrom[0] = Feet[0]; S.RutFrom[1] = Feet[1]; S.bRut = true; return; }
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FVector Move = Feet[Side] - S.RutFrom[Side];
		const float Len = float(Move.Size2D());
		if (Len < RutStepM * RD_M) continue;
		const FVector Mid = (Feet[Side] + S.RutFrom[Side]) * 0.5f;
		S.RutFrom[Side] = Feet[Side];
		if (Len > 4.f * RutStepM * RD_M) continue; // respawned or thrown: no rut across the map
		if (!Seen(World, Mid, PrintSightCm)) continue;
		FHitResult Hit;
		if (!GroundUnder(Robot, Mid, Hit) || Cast<ARobotPawn>(Hit.GetActor())) continue;
		const ERobotImpactSurface Surface = FRobotFx::SurfaceAt(Hit);
		if (!FRobotTreadMix::TakesPrint(Surface)) continue;
		if (ARobotScars* Scars = ARobotScars::Get(&Robot))
			Scars->AddPrint(ERobotPrint::Tread, Hit.ImpactPoint, Hit.ImpactNormal, Move.GetSafeNormal2D(), Len * 0.5f + 6.f, 45.f, Surface == ERobotImpactSurface::Snow ? ERobotPrintGround::Snow : ERobotPrintGround::Earth);
	}
}
