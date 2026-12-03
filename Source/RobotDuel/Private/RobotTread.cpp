#include "RobotTread.h"
#include "RobotPawn.h"
#include "RobotSound.h"
#include "RobotFx.h"
#include "RobotScars.h"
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

void FRobotTread::Footfall(ARobotPawn& Robot, const FVector& Foot, float StepsPerSec)
{
	UWorld* World = Robot.GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !World->IsGameWorld()) return;
	const float MassT = Robot.Stats.Mass;
	const FString& Legs = Robot.Loadout.Legs;
	const FRobotTreadMix::FLayer G = FRobotTreadMix::GroundLayer(MassT, Robot.Loadout.Chassis, StepsPerSec);
	const bool bHeard = UGameplayStatics::AreAnyListenersWithinRange(World, Foot, G.RangeM * 100.f);
	const bool bSeen = Seen(World, Foot, PrintSightCm);
	if (!bHeard && !bSeen) return;

	FHitResult Hit;
	const bool bGround = GroundUnder(Robot, Foot, Hit);
	// standing on another machine (or on nothing the map knows): steel, and no print
	const bool bOnRobot = bGround && Cast<ARobotPawn>(Hit.GetActor()) != nullptr;
	const ERobotImpactSurface Surface = !bGround ? ERobotImpactSurface::Concrete : bOnRobot ? ERobotImpactSurface::Metal : FRobotFx::SurfaceAt(Hit);
	const FVector At = bGround ? FVector(Hit.ImpactPoint) : Foot;

	if (bHeard)
	{
		FRobotSound::Play(&Robot, FString::Printf(TEXT("step_%s_%s"), FRobotTreadMix::GroundName(FRobotTreadMix::Ground(Surface)), FRobotTreadMix::Weight(MassT)),
			At, G.Vol, G.RangeM, 0.05f, false, G.Pitch);
		// the foot's own mechanism is a detail: only close by, and not when the fight already fills the mix
		const FRobotTreadMix::FLayer M = FRobotTreadMix::MechLayer(MassT, Robot.Loadout.Chassis, StepsPerSec);
		if (FRobotSound::Voices() < 40 && UGameplayStatics::AreAnyListenersWithinRange(World, Foot, M.RangeM * 100.f))
			FRobotSound::Play(&Robot, FString::Printf(TEXT("step_mech_%s"), FRobotTreadMix::LegsName(Legs)), At, M.Vol, M.RangeM, 0.04f, false, M.Pitch);
	}

	if (bSeen && bGround && !bOnRobot && FRobotTreadMix::TakesPrint(Surface))
		if (ARobotScars* Scars = ARobotScars::Get(&Robot))
		{
			const FVector Fwd(FMath::Cos(Robot.HullYaw), FMath::Sin(Robot.HullYaw), 0.f);
			const FVector N = FVector(Hit.ImpactNormal).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			const bool bSnow = Surface == ERobotImpactSurface::Snow;
			if (Legs == TEXT("paws"))
			{
				// a front and a rear foot on this side (ARobotPawn::BuildModel): each is traced, the ground may differ
				const FChassisDef* Ch = URobotDuelDataSubsystem::D(&Robot).Chassis.Find(Robot.Loadout.Chassis);
				const float Dp = Ch ? Ch->Size.D : 2.f;
				for (const float Sign : { 1.f, -1.f })
				{
					FHitResult H2;
					const FVector P = Foot + Fwd * ((Sign * Dp * 0.35f + 0.15f) * RD_M);
					if (GroundUnder(Robot, P, H2) && FRobotTreadMix::TakesPrint(FRobotFx::SurfaceAt(H2)))
						Scars->AddPrint(ERobotPrint::Pad, H2.ImpactPoint, H2.ImpactNormal, Fwd, 33.f, 26.f, FRobotFx::SurfaceAt(H2) == ERobotImpactSurface::Snow);
				}
			}
			else Scars->AddPrint(ERobotPrint::Sole, At + Fwd * 15.f, N, Fwd, 52.f, 35.f, bSnow); // the sole is 1.0 x 0.65 m, set a little ahead of the ankle
		}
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
			Scars->AddPrint(ERobotPrint::Tread, Hit.ImpactPoint, Hit.ImpactNormal, Move.GetSafeNormal2D(), Len * 0.5f + 6.f, 45.f, Surface == ERobotImpactSurface::Snow);
	}
}
