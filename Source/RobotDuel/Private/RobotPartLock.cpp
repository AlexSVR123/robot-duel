#include "RobotPartLock.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotBallistics.h"
#include "RobotVideoSettings.h"
#include "RobotModules.h"
#include "RobotPerception.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "HAL/IConsoleManager.h"
#include "SceneView.h"

namespace
{
	TAutoConsoleVariable<int32> CVarPartLock(TEXT("rd.PartLock"), -1,
		TEXT("Experimental player part lock: -1 saved setting (default off), 0 force off, 1 force on. Uses the saved activation mode/key."));
	TAutoConsoleVariable<float> CVarGesture(TEXT("rd.PartLock.GesturePixels"), -1.f,
		TEXT("Raw relative mouse travel per part change: -1 uses saved part-switch sensitivity, positive values override it. Independent of look sensitivity, resolution and zoom."));
	TAutoConsoleVariable<float> CVarFollow(TEXT("rd.PartLock.FollowSpeed"), 90.f,
		TEXT("Maximum camera following degrees/s, also bounded by the pilot's existing torso turn rate."));
	TAutoConsoleVariable<float> CVarGrace(TEXT("rd.PartLock.Grace"), .25f,
		TEXT("Seconds of hidden selected part before release. Hidden movement is never followed during grace."));
	TAutoConsoleVariable<float> CVarAcquire(TEXT("rd.PartLock.AcquireRadius"), .22f,
		TEXT("Held-key acquisition radius as a fraction of the smaller viewport dimension, not a weapon range."));
	TAutoConsoleVariable<float> CVarAutoAcquire(TEXT("rd.PartLock.AutoAcquireRadius"), .08f,
		TEXT("Automatic acquisition radius as a fraction of the smaller viewport dimension."));
	TAutoConsoleVariable<float> CVarAutoHz(TEXT("rd.PartLock.AutoAcquireHz"), 10.f,
		TEXT("Maximum empty-space automatic searches per real second."));
	TAutoConsoleVariable<float> CVarAutoRearm(TEXT("rd.PartLock.AutoRearmDelay"), .35f,
		TEXT("Minimum real seconds before automatic reacquisition after release, flick or control handover."));
	TAutoConsoleVariable<float> CVarAutoQuiet(TEXT("rd.PartLock.AutoQuietTime"), .12f,
		TEXT("Quiet real-time input period required to rearm automatic acquisition after release."));
	TAutoConsoleVariable<float> CVarAutoQuietSpeed(TEXT("rd.PartLock.AutoQuietSpeed"), 80.f,
		TEXT("Maximum raw relative mouse counts/real second treated as quiet input for automatic rearming."));
	TAutoConsoleVariable<float> CVarFlickSpeed(TEXT("rd.PartLock.FlickSpeed"), 1200.f,
		TEXT("Directional mouse speed in raw relative counts/real second that releases lock."));
	TAutoConsoleVariable<float> CVarFlickTravel(TEXT("rd.PartLock.FlickTravel"), 48.f,
		TEXT("Minimum net directional travel in the real-time flick window; rejects small fast mouse jitter."));
	TAutoConsoleVariable<float> CVarFlickWindow(TEXT("rd.PartLock.FlickWindow"), .08f,
		TEXT("Real seconds used for directional flick detection; independent of game speed and frame rate."));
	const FName Torso(TEXT("torso")), Cockpit(TEXT("cockpit"));
	const FName ArmL(TEXT("armL")), ArmR(TEXT("armR")), LegL(TEXT("legL")), LegR(TEXT("legR"));

	bool AlivePart(const ARobotPawn& Target, FName Key)
	{
		const FRobotPart* Part = Target.Part(Key);
		return FRobotPartLock::IsMajorPart(Key) && Part && !Part->bDestroyed && !Part->bDetached && Part->Hp > 0.f;
	}
	bool Hostile(const ARobotPawn* Pilot, const ARobotPawn* Target)
	{
		return Pilot && IsValid(Target) && Target != Pilot && Target->GetWorld() == Pilot->GetWorld()
			&& !Target->IsActorBeingDestroyed() && !Target->IsOut() && Target->Team != Pilot->Team;
	}
	bool Adjacent(FName A, FName B)
	{
		if (A == B) return false;
		if (A == Torso || B == Torso) return true;
		const bool ALeg = A == LegL || A == LegR, BLeg = B == LegL || B == LegR;
		if (ALeg || BLeg) return ALeg && BLeg;
		return true; // cabin and shoulders form the other small neighbourhood
	}
	bool ViewRect(const ARobotPlayerController& PC, FIntRect& Out)
	{
		const ULocalPlayer* Player = PC.GetLocalPlayer();
		if (!Player || !Player->ViewportClient || !Player->ViewportClient->Viewport) return false;
		FSceneViewProjectionData Projection;
		if (!Player->GetProjectionData(Player->ViewportClient->Viewport, Projection)) return false;
		Out = Projection.GetConstrainedViewRect();
		return Out.Width() > 0 && Out.Height() > 0;
	}
	bool Inside(const FIntRect& Rect, const FVector2D& Point)
	{
		return Point.X >= Rect.Min.X && Point.Y >= Rect.Min.Y && Point.X < Rect.Max.X && Point.Y < Rect.Max.Y;
	}
	bool Project(const ARobotPlayerController& PC, const FVector& Point, FVector2D& Out)
	{
		FIntRect Rect;
		// false keeps the view origin: every candidate, acquisition centre and clipping
		// rectangle is expressed in the same full-viewport coordinates.
		return ViewRect(PC, Rect) && PC.ProjectWorldLocationToScreen(Point, Out, false) && Inside(Rect, Out);
	}
	FBox PartBounds(const ARobotPawn& Target, FName Key)
	{
		FBox Bounds(ForceInit);
		if (const FRobotPart* Part = Target.Part(Key)) for (const UStaticMeshComponent* Mesh : Part->Meshes)
			if (Mesh && Mesh->IsVisible() && Mesh->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
				Bounds += Mesh->Bounds.GetBox();
		for (const FArmorTile& Tile : Target.Tiles)
			if (Tile.Zone == Key && Tile.bAlive && Tile.Mesh && Tile.Mesh->IsVisible()
				&& Tile.Mesh->GetCollisionEnabled() != ECollisionEnabled::NoCollision) Bounds += Tile.Mesh->Bounds.GetBox();
		return Bounds;
	}
	bool VisibleSurface(const ARobotPlayerController& PC, ARobotPawn& Target, FName Key,
		const FVector& Sample, FVector& Surface)
	{
		const auto* Pilot = Cast<ARobotPawn>(PC.GetPawn());
		if (!Pilot || !PC.PlayerCameraManager) return false;
		const FVector Eye = PC.PlayerCameraManager->GetCameraLocation();
		// Reuse camouflage, weather and foliage visibility rules; the second trace additionally
		// requires this assembly, so a visible core cannot reveal an arm behind a wall or its body.
		if (!RobotPerception::VisiblePoint(Pilot, &Target, Eye, Sample)) return false;
		if (const auto* Screens = URobotModulesSubsystem::Get(Pilot))
		{
			if (Screens->InSmoke(Eye) || Screens->InSmoke(Sample)) return false;
			for (const auto& Smoke : Screens->Smokes)
				if (Smoke.T > 0.f && Smoke.Delay <= 0.f && FMath::PointDistToSegment(
					FVector(Smoke.Pos.X, Smoke.Pos.Y, 0.), FVector(Eye.X, Eye.Y, 0.), FVector(Sample.X, Sample.Y, 0.)) < Smoke.RadiusCm)
					return false;
		}
		const auto* Combat = URobotCombatSubsystem::Get(Pilot);
		const FVector Ray = Sample - Eye;
		FHitResult Hit;
		if (!Combat || Ray.IsNearlyZero() || !Combat->FirstHit(Eye, Ray.GetSafeNormal(), float(Ray.Size()) / RD_M + .05f, Pilot, Hit)
			|| Hit.GetActor() != &Target) return false;
		const FHitZoneRef* Zone = Target.ZoneOf(Hit.GetComponent());
		if (!Zone || FRobotPartLock::MajorPart(Zone->Zone) != Key) return false;
		Surface = Hit.ImpactPoint;
		return true;
	}
	void Release(FRobotPartLockState& S, const TCHAR* Why)
	{
		S.Target.Reset(); S.Key = NAME_None; S.bVisible = false;
		S.bNeedsRelease = true; S.ReleaseReason = FName(Why);
		S.Gesture = FVector2D::ZeroVector; S.ObservedVelocity = FVector::ZeroVector; S.LastObservedAt = -1.;
		S.FlickSamples.Reset();
		FRobotPartLock::InhibitAutomatic(S, CVarAutoRearm.GetValueOnGameThread());
	}
	void Select(ARobotPlayerController& PC, ARobotPawn& Target, const FRobotPartLockCandidate& Part)
	{
		auto& S = PC.PartLock;
		S.Target = &Target; S.Key = Part.Key; S.bVisible = true;
		S.LastVisiblePoint = Part.Point;
		// Only a robot with a visible selected part can provide an observation anchor.
		S.LastVisibleTorso = Target.TorsoPos(); S.LastObservedPoint = S.LastVisibleTorso;
		S.LastObservedAt = PC.GetWorld()->GetTimeSeconds(); S.ObservedVelocity = FVector::ZeroVector;
		S.HiddenSeconds = 0.f; S.Gesture = FVector2D::ZeroVector; S.GestureCooldown = S.GestureQuiet = 0.f;
		S.FlickSamples.Reset(); S.ReleaseReason = NAME_None;
		S.bNeedsRelease = false;
		S.bAutoNeedsQuiet = false;
	}
	bool MightAcquire(const ARobotPlayerController& PC, const ARobotPawn& Target, const FIntRect& Rect,
		const FVector2D& Centre, float Radius)
	{
		// Projection is cheap. Reject distant screen candidates before any foliage/occlusion
		// traces; use all major assembly bounds so a large nearby robot is not rejected by
		// its torso being outside the small automatic circle.
		for (const FName Key : {Torso, Cockpit, ArmL, ArmR, LegL, LegR})
		{
			if (!AlivePart(Target, Key)) continue;
			const FBox Bounds = PartBounds(Target, Key);
			if (!Bounds.IsValid) continue;
			FVector2D Screen;
			if (PC.ProjectWorldLocationToScreen(Bounds.GetCenter(), Screen, false) && Inside(Rect, Screen)
				&& FVector2D::DistSquared(Screen, Centre) <= FMath::Square(Radius)) return true;
		}
		return false;
	}
	bool Acquire(ARobotPlayerController& PC, ARobotPawn& Pilot, bool Automatic)
	{
		FIntRect Rect;
		if (!PC.PlayerCameraManager || !ViewRect(PC, Rect)) return false;
		const FVector2D Centre((Rect.Min.X + Rect.Max.X) * .5, (Rect.Min.Y + Rect.Max.Y) * .5);
		const float RadiusFraction = FMath::Clamp(Automatic ? CVarAutoAcquire.GetValueOnGameThread() : CVarAcquire.GetValueOnGameThread(), .02f, .5f);
		const float Radius = RadiusFraction * FMath::Min(Rect.Width(), Rect.Height());
		const auto* Combat = URobotCombatSubsystem::Get(&Pilot);
		if (!Combat) return false;
		ARobotPawn* BestRobot = nullptr; FRobotPartLockCandidate BestPart;
		float BestDistance = Radius;
		// A part directly under the ray wins over a nearby projected part's centre.
		const FVector Eye = PC.PlayerCameraManager->GetCameraLocation();
		const FVector Forward = PC.PlayerCameraManager->GetCameraRotation().Vector();
		FHitResult Hit;
		if (Combat->FirstHit(Eye, Forward, FRobotBallistics::SceneReachM(&PC, Eye), &Pilot, Hit))
			if (auto* Target = Cast<ARobotPawn>(Hit.GetActor()); Hostile(&Pilot, Target))
				if (const FHitZoneRef* Zone = Target->ZoneOf(Hit.GetComponent()))
				{
					const FName Key = FRobotPartLock::MajorPart(Zone->Zone);
					FVector Surface; FVector2D Screen;
					if (AlivePart(*Target, Key) && VisibleSurface(PC, *Target, Key, Hit.ImpactPoint + Forward * 2.f, Surface)
						&& Project(PC, Surface, Screen)) { BestRobot = Target; BestPart = {Key, Screen, Surface}; }
				}
		if (!BestRobot) for (ARobotPawn* Target : Combat->AllRobots())
		{
			if (!Hostile(&Pilot, Target) || !MightAcquire(PC, *Target, Rect, Centre, Radius)) continue;
			const auto Parts = FRobotPartLock::Candidates(PC, *Target);
			const FName NearestKey = FRobotPartLock::NearestInView(Parts, Rect, RadiusFraction);
			for (const auto& Part : Parts) if (Part.Key == NearestKey)
			{
				const float Distance = float(FVector2D::Distance(Part.Screen, Centre));
				if (Distance < BestDistance) { BestDistance = Distance; BestRobot = Target; BestPart = Part; }
			}
		}
		if (!BestRobot) return false;
		Select(PC, *BestRobot, BestPart);
		return true;
	}
}

bool FRobotPartLock::Enabled()
{
	const int32 V = CVarPartLock.GetValueOnGameThread();
	return V < 0 ? FRobotVideo::Get().bPartLock : V > 0;
}

bool FRobotPartLock::AlwaysMode()
{
	return Enabled() && FRobotVideo::Get().bPartLockAlways;
}

FName FRobotPartLock::MajorPart(FName Zone)
{
	if (IsMajorPart(Zone)) return Zone;
	if (Zone == TEXT("w_armL")) return ArmL;
	if (Zone == TEXT("w_armR")) return ArmR;
	if (Zone == TEXT("w_shoulderL") || Zone == TEXT("w_shoulderR")) return Torso;
	return NAME_None;
}

bool FRobotPartLock::IsMajorPart(FName Key)
{
	return Key == Torso || Key == Cockpit || Key == ArmL || Key == ArmR || Key == LegL || Key == LegR;
}

TArray<FRobotPartLockCandidate> FRobotPartLock::Candidates(const ARobotPlayerController& PC, ARobotPawn& Target)
{
	TArray<FRobotPartLockCandidate> Out;
	const auto* Pilot = Cast<ARobotPawn>(PC.GetPawn());
	if (!Hostile(Pilot, &Target) || !PC.PlayerCameraManager) return Out;
	const FVector Eye = PC.PlayerCameraManager->GetCameraLocation();
	const FRotationMatrix CameraAxes(PC.PlayerCameraManager->GetCameraRotation());
	const FVector Right = CameraAxes.GetUnitAxis(EAxis::Y), Up = CameraAxes.GetUnitAxis(EAxis::Z);
	for (const FName Key : {Torso, Cockpit, ArmL, ArmR, LegL, LegR})
	{
		if (!AlivePart(Target, Key)) continue;
		const FBox Bounds = PartBounds(Target, Key);
		if (!Bounds.IsValid) continue;
		const FVector Centre = Bounds.GetCenter(), Extent = Bounds.GetExtent();
		const FVector Samples[] = {Centre, Centre + Up * Extent.Z * .55f, Centre - Up * Extent.Z * .55f,
			Centre + Right * Extent.Size2D() * .35f, Centre - Right * Extent.Size2D() * .35f};
		for (const FVector& Sample : Samples)
		{
			FVector2D Screen; FVector Surface;
			if (FVector::DotProduct(Sample - Eye, PC.PlayerCameraManager->GetCameraRotation().Vector()) <= 0.
				|| !Project(PC, Sample, Screen) || !VisibleSurface(PC, Target, Key, Sample, Surface)) continue;
			// Gesture geometry uses the assembly centre, rather than wandering among visible edges.
			FVector2D CentreScreen;
			if (Project(PC, Centre, CentreScreen)) Screen = CentreScreen;
			Out.Add({Key, Screen, Surface}); break;
		}
	}
	return Out;
}

FName FRobotPartLock::Nearest(const TArray<FRobotPartLockCandidate>& Parts, const FVector2D& Point, float MaxPixels)
{
	FName Best; double Distance = FMath::Square(FMath::Max(0.f, MaxPixels));
	for (const auto& Part : Parts) if (IsMajorPart(Part.Key))
	{
		const double D = FVector2D::DistSquared(Part.Screen, Point);
		if (D <= Distance) { Distance = D; Best = Part.Key; }
	}
	return Best;
}

FName FRobotPartLock::NearestInView(const TArray<FRobotPartLockCandidate>& Parts, const FIntRect& Rect, float RadiusFraction)
{
	if (Rect.Width() <= 0 || Rect.Height() <= 0) return NAME_None;
	TArray<FRobotPartLockCandidate> Visible;
	for (const auto& Part : Parts) if (Inside(Rect, Part.Screen)) Visible.Add(Part);
	const FVector2D Centre((Rect.Min.X + Rect.Max.X) * .5, (Rect.Min.Y + Rect.Max.Y) * .5);
	return Nearest(Visible, Centre, FMath::Max(0.f, RadiusFraction) * FMath::Min(Rect.Width(), Rect.Height()));
}

FName FRobotPartLock::Neighbour(const TArray<FRobotPartLockCandidate>& Parts, FName Current, const FVector2D& Direction)
{
	const auto* Origin = Parts.FindByPredicate([Current](const auto& P) { return P.Key == Current; });
	if (!Origin || Direction.IsNearlyZero()) return NAME_None;
	const FVector2D Dir = Direction.GetSafeNormal();
	FName Best; double Score = TNumericLimits<double>::Max();
	for (const auto& Part : Parts)
	{
		if (!IsMajorPart(Part.Key) || !Adjacent(Current, Part.Key)) continue;
		const FVector2D Offset = Part.Screen - Origin->Screen;
		const double Distance = Offset.Size();
		if (Distance < .5) continue;
		const double Alignment = FVector2D::DotProduct(Offset / Distance, Dir);
		if (Alignment < .4) continue;
		const double Value = Distance * (1. + 4. * (1. - Alignment));
		if (Value < Score) { Score = Value; Best = Part.Key; }
	}
	return Best;
}

int32 FRobotPartLock::DirectionalTarget(const TArray<FVector2D>& Centres, const FVector2D& Origin, int32 Direction)
{
	if (Direction == 0 || Origin.ContainsNaN()) return INDEX_NONE;
	const double Sign = Direction < 0 ? -1. : 1.;
	int32 Best = INDEX_NONE;
	double BestHorizontal = TNumericLimits<double>::Max(), BestVertical = TNumericLimits<double>::Max();
	for (int32 I = 0; I < Centres.Num(); ++I)
	{
		if (Centres[I].ContainsNaN()) continue;
		const double Horizontal = (Centres[I].X - Origin.X) * Sign;
		if (Horizontal <= .5) continue; // directly above/below is neither left nor right
		const double Vertical = FMath::Abs(Centres[I].Y - Origin.Y);
		if (Horizontal < BestHorizontal || (Horizontal == BestHorizontal && Vertical < BestVertical))
		{
			Best = I; BestHorizontal = Horizontal; BestVertical = Vertical;
		}
	}
	return Best;
}

float FRobotPartLock::GestureThreshold(float Sensitivity, float Override)
{
	if (FMath::IsFinite(Override) && Override > 0.f) return FMath::Max(4.f, Override);
	return 16.f / FMath::Clamp(FMath::IsFinite(Sensitivity) ? Sensitivity : 1.f, .5f, 2.f);
}

void FRobotPartLock::InhibitAutomatic(FRobotPartLockState& S, float DelaySeconds)
{
	S.AutoInhibitSeconds = FMath::Clamp(FMath::IsFinite(DelaySeconds) ? DelaySeconds : .35f, 0.f, 5.f);
	S.AutoRetrySeconds = S.AutoQuietSeconds = 0.f;
	S.bAutoNeedsQuiet = true;
}

bool FRobotPartLock::AdvanceAutomatic(FRobotPartLockState& S, const FVector2D& Delta, float RealDt, bool HasTarget,
	float RetrySeconds, float QuietSeconds, float QuietSpeed)
{
	if (!FMath::IsFinite(RealDt) || RealDt <= 0.f || Delta.ContainsNaN()) return false;
	// Do not count a suspended window or an input hitch as an observed quiet period.
	const float Dt = FMath::Min(RealDt, .25f);
	S.AutoRetrySeconds = FMath::Max(0.f, S.AutoRetrySeconds - Dt);
	S.AutoInhibitSeconds = FMath::Max(0.f, S.AutoInhibitSeconds - Dt);
	if (RealDt <= .25f && Delta.Size() <= FMath::Max(0.f, QuietSpeed) * Dt + .05f)
		S.AutoQuietSeconds += Dt;
	else S.AutoQuietSeconds = 0.f;
	if (HasTarget || S.AutoRetrySeconds > .0001f || S.AutoInhibitSeconds > .0001f
		|| (S.bAutoNeedsQuiet && S.AutoQuietSeconds + .0001f < FMath::Max(0.f, QuietSeconds))) return false;
	S.AutoRetrySeconds = FMath::Max(.05f, RetrySeconds);
	// A failed search does not finish rearming: if the player turns again before
	// finding a target, a new quiet period is still required.
	return true;
}

bool FRobotPartLock::HoldAcquisitionAllowed(const FRobotPartLockState& S, bool Held, bool WasHeld)
{
	return Held && !WasHeld && !S.bNeedsRelease;
}

bool FRobotPartLock::ConsumeGesture(FRobotPartLockState& S, const FVector2D& Delta, float Dt,
	FVector2D& Direction, float Threshold, float RepeatDelay)
{
	Dt = FMath::Clamp(Dt, 0.f, .25f);
	S.GestureCooldown = FMath::Max(0.f, S.GestureCooldown - Dt);
	if (Delta.IsNearlyZero(.05))
	{
		S.GestureQuiet += Dt;
		if (S.GestureQuiet > .18f) S.Gesture = FVector2D::ZeroVector;
		return false;
	}
	S.GestureQuiet = 0.f;
	if (S.GestureCooldown > 0.f) return false;
	S.Gesture += Delta;
	if (S.Gesture.SizeSquared() < FMath::Square(FMath::Max(4.f, Threshold))) return false;
	Direction = S.Gesture.GetSafeNormal();
	S.Gesture = FVector2D::ZeroVector; // discard excess: one packet cannot skip several parts
	S.GestureCooldown = FMath::Max(0.f, RepeatDelay);
	return true;
}

bool FRobotPartLock::ConsumeFlick(FRobotPartLockState& S, const FVector2D& Delta, float RealDt,
	float Speed, float MinTravel, float WindowSeconds)
{
	if (!FMath::IsFinite(RealDt) || Delta.ContainsNaN()) { S.FlickSamples.Reset(); return false; }
	const float Dt = FMath::Max(.0001f, RealDt);
	const float Window = FMath::Clamp(WindowSeconds, .02f, .3f);
	S.FlickSamples.Add({Delta, Dt});
	// At 240 Hz the default window is fewer than twenty samples. This extra cap
	// bounds storage even when a caller reports thousands of zero-time packets.
	if (S.FlickSamples.Num() > 128) S.FlickSamples.RemoveAt(0, S.FlickSamples.Num() - 128, EAllowShrinking::No);
	float Seconds = 0.f;
	for (const auto& Sample : S.FlickSamples) Seconds += Sample.Seconds;
	while (S.FlickSamples.Num() > 0 && Seconds > Window)
	{
		auto& Oldest = S.FlickSamples[0];
		const float Excess = Seconds - Window;
		if (Oldest.Seconds <= Excess + .000001f)
		{
			Seconds -= Oldest.Seconds;
			S.FlickSamples.RemoveAt(0, 1, EAllowShrinking::No);
		}
		else
		{
			const float Kept = Oldest.Seconds - Excess;
			Oldest.Delta *= Kept / Oldest.Seconds;
			Oldest.Seconds = Kept;
			Seconds = Window;
		}
	}
	FVector2D Travel = FVector2D::ZeroVector;
	for (const auto& Sample : S.FlickSamples) Travel += Sample.Delta;
	const double Distance = Travel.Size();
	if (Distance < FMath::Max(4.f, MinTravel) || Distance / FMath::Max(.0001f, Seconds) < FMath::Max(1.f, Speed)) return false;
	Release(S, TEXT("mouse_flick"));
	return true;
}

bool FRobotPartLock::AdvanceVisibility(FRobotPartLockState& S, bool Visible, float Dt, float Grace)
{
	S.bVisible = Visible;
	if (Visible) { S.HiddenSeconds = 0.f; S.TrackingSeconds += FMath::Max(0.f, Dt); return false; }
	S.HiddenSeconds += FMath::Max(0.f, Dt);
	S.ObservedVelocity = FVector::ZeroVector; S.LastObservedAt = -1.; S.Gesture = FVector2D::ZeroVector;
	return S.HiddenSeconds >= FMath::Max(0.f, Grace);
}

bool FRobotPartLock::Update(ARobotPlayerController& PC, float Dt, const FVector2D& Gesture, bool Held, float RealInputDt)
{
	auto& S = PC.PartLock;
	S.bFlickReleasedThisUpdate = false;
	const float InputDt = RealInputDt >= 0.f ? RealInputDt : Dt;
	Dt = FMath::Clamp(Dt, 0.f, .1f);
	const bool WasHeld = S.bWasHeld;
	S.bWasHeld = Held;
	const bool Automatic = AlwaysMode();
	if (S.bActivationKnown && S.bAutomaticMode != Automatic) Reset(PC, TEXT("activation_changed"));
	S.bActivationKnown = true; S.bAutomaticMode = Automatic;
	if (!Automatic && !Held)
	{
		if (S.Active()) Reset(PC, TEXT("released"));
		S.FlickSamples.Reset();
		S.bWasHeld = S.bNeedsRelease = false;
		return false;
	}
	auto* Pilot = Cast<ARobotPawn>(PC.GetPawn());
	if (!Enabled() || !PC.IsLocalController() || !PC.GetWorld() || !PC.PlayerCameraManager || !Pilot || Pilot->IsOut())
	{
		Reset(PC, TEXT("unavailable")); return false;
	}
	const bool AutoDue = Automatic && AdvanceAutomatic(S, Gesture, InputDt, S.Active(),
		1.f / FMath::Clamp(CVarAutoHz.GetValueOnGameThread(), 1.f, 20.f),
		CVarAutoQuiet.GetValueOnGameThread(), CVarAutoQuietSpeed.GetValueOnGameThread());
	if (!S.Active())
	{
		if (Automatic ? !AutoDue : !HoldAcquisitionAllowed(S, Held, WasHeld)) return false;
		if (!Acquire(PC, *Pilot, Automatic))
		{
			if (!Automatic) S.bNeedsRelease = true;
			S.ReleaseReason = TEXT("no_visible_target"); return false;
		}
	}
	// Test before gesture switching or camera following. Returning false preserves
	// the parent's complete mouse delta for an immediate free camera turn this frame.
	if (ConsumeFlick(S, Gesture, InputDt, CVarFlickSpeed.GetValueOnGameThread(),
		CVarFlickTravel.GetValueOnGameThread(), CVarFlickWindow.GetValueOnGameThread()))
	{
		S.bFlickReleasedThisUpdate = true;
		Pilot->Input.bPartLock = false; Pilot->Input.PartLockVelocity = FVector::ZeroVector;
		Pilot->AimTarget = FRobotAimTarget();
		return false;
	}
	ARobotPawn* Target = S.Target.Get();
	if (!Hostile(Pilot, Target)) { Release(S, TEXT("target_lost")); return true; }
	if (!AlivePart(*Target, S.Key)) { Release(S, TEXT("part_destroyed")); return true; }

	const auto Parts = Candidates(PC, *Target);
	const auto* Selected = Parts.FindByPredicate([&S](const auto& P) { return P.Key == S.Key; });
	if (AdvanceVisibility(S, Selected != nullptr, Dt, CVarGrace.GetValueOnGameThread()))
	{
		Release(S, TEXT("visibility_lost")); return true;
	}
	if (!Selected) return true; // grace retains intent, never a hidden pose or lead estimate

	FVector2D Direction;
	if (ConsumeGesture(S, Gesture, InputDt, Direction,
		GestureThreshold(FRobotVideo::Get().PartLockSensitivity, CVarGesture.GetValueOnGameThread())))
	{
		const FName Next = Neighbour(Parts, S.Key, Direction);
		if (!Next.IsNone())
		{
			S.Key = Next; ++S.Switches; S.ObservedVelocity = FVector::ZeroVector; S.LastObservedAt = -1.;
			Selected = Parts.FindByPredicate([Next](const auto& P) { return P.Key == Next; });
		}
	}
	const double Now = PC.GetWorld()->GetTimeSeconds();
	// A ray's contact slides across a stationary surface as the camera follows. Estimate
	// travel from the observed body anchor instead, only after selected-part visibility passed.
	const FVector ObservedTorso = Target->TorsoPos();
	if (S.LastObservedAt >= 0. && Now > S.LastObservedAt + .0001)
	{
		const float SampleDt = float(Now - S.LastObservedAt);
		if (SampleDt <= .25f)
		{
			const FVector Velocity = ((ObservedTorso - S.LastObservedPoint) / (SampleDt * RD_M)).GetClampedToMaxSize(100.);
			S.ObservedVelocity = FMath::Lerp(S.ObservedVelocity, Velocity, 1.f - FMath::Exp(-12.f * SampleDt));
		}
		else S.ObservedVelocity = FVector::ZeroVector;
	}
	S.LastVisiblePoint = Selected->Point;
	S.LastObservedPoint = ObservedTorso;
	S.LastObservedAt = Now;
	S.LastVisibleTorso = ObservedTorso;

	const FVector Eye = PC.PlayerCameraManager->GetCameraLocation();
	const FRotator Want = (S.LastVisibleTorso - Eye).Rotation();
	FRotator Rotation = PC.GetControlRotation();
	const float Rate = FMath::Min(FMath::Clamp(CVarFollow.GetValueOnGameThread(), 1.f, 360.f),
		FMath::Max(0.f, Pilot->Stats.TwistRate * Pilot->FxTurn));
	const float Ease = 1.f - FMath::Exp(-10.f * Dt);
	Rotation.Yaw += FMath::Clamp(FMath::FindDeltaAngleDegrees(Rotation.Yaw, Want.Yaw) * Ease, -Rate * Dt, Rate * Dt);
	Rotation.Pitch = FMath::Clamp(Rotation.Pitch + FMath::Clamp(FMath::FindDeltaAngleDegrees(Rotation.Pitch, Want.Pitch) * Ease, -Rate * Dt, Rate * Dt), -55.f, 30.f);
	Rotation.Roll = 0.f;
	PC.SetControlRotation(Rotation);
	return true;
}

bool FRobotPartLock::CycleTarget(ARobotPlayerController& PC, int32 Direction)
{
	auto& S = PC.PartLock;
	auto* Pilot = Cast<ARobotPawn>(PC.GetPawn());
	FIntRect Rect;
	if (!Direction || !Enabled() || !PC.IsLocalController() || !PC.GetWorld() || !PC.PlayerCameraManager
		|| !Pilot || Pilot->IsOut() || !ViewRect(PC, Rect)) return false;
	// An explicit cycle is meaningful while tracking or activating assistance. A held
	// key after a flick/loss remains blocked until its fresh-press barrier is cleared.
	if (!AlwaysMode() && !S.Active() && (!S.bWasHeld
		|| (S.bNeedsRelease && S.ReleaseReason != TEXT("no_visible_target")))) return false;
	const auto* Combat = URobotCombatSubsystem::Get(Pilot);
	if (!Combat) return false;
	const FVector2D Centre((Rect.Min.X + Rect.Max.X) * .5, (Rect.Min.Y + Rect.Max.Y) * .5);
	FVector2D Origin = Centre;
	ARobotPawn* Reference = S.Active() ? S.Target.Get() : nullptr;
	if (Reference)
	{
		// During grace the reference remains the last observed location, never the
		// hidden robot's current transform.
		FVector2D ReferenceScreen;
		if (PC.ProjectWorldLocationToScreen(S.LastVisibleTorso, ReferenceScreen, false)) Origin = ReferenceScreen;
	}
	else if (ARobotPawn* Crosshair = PC.CrosshairRobot.Get(); Hostile(Pilot, Crosshair))
	{
		if (!Candidates(PC, *Crosshair).IsEmpty() && Project(PC, Crosshair->TorsoPos(), Origin)) Reference = Crosshair;
		else Origin = Centre;
	}
	struct FChoice { ARobotPawn* Robot; TArray<FRobotPartLockCandidate> Parts; };
	TArray<FChoice> Choices;
	TArray<FVector2D> Centres;
	for (ARobotPawn* Target : Combat->AllRobots())
	{
		if (Target == Reference || !Hostile(Pilot, Target)) continue;
		// Reject robots off the requested side using projection, before expensive
		// visibility candidates. Each explicit key press performs at most one scan.
		FVector2D Screen;
		if (!Project(PC, Target->TorsoPos(), Screen) || (Screen.X - Origin.X) * (Direction < 0 ? -1. : 1.) <= .5) continue;
		auto Parts = Candidates(PC, *Target);
		if (Parts.IsEmpty()) continue;
		Centres.Add(Screen); Choices.Add({Target, MoveTemp(Parts)});
	}
	const int32 Index = DirectionalTarget(Centres, Origin, Direction);
	if (!Choices.IsValidIndex(Index)) return false;
	auto& Choice = Choices[Index];
	const auto* Part = Choice.Parts.FindByPredicate([&S](const auto& P) { return P.Key == S.Key; });
	if (!Part)
	{
		const FName Key = Nearest(Choice.Parts, Centre, float(FMath::Max(Rect.Width(), Rect.Height())) * 2.f);
		Part = Choice.Parts.FindByPredicate([Key](const auto& P) { return P.Key == Key; });
	}
	if (!Part) return false;
	Select(PC, *Choice.Robot, *Part);
	S.AutoInhibitSeconds = S.AutoQuietSeconds = 0.f; S.bAutoNeedsQuiet = false;
	++S.TargetSwitches;
	return true;
}

bool FRobotPartLock::SelectPart(ARobotPlayerController& PC, FName Key)
{
	auto& S = PC.PartLock;
	auto* Pilot = Cast<ARobotPawn>(PC.GetPawn());
	ARobotPawn* Target = S.Target.Get();
	if (!Enabled() || !PC.IsLocalController() || !PC.GetWorld() || !Pilot || Pilot->IsOut()
		|| !S.Active() || !Hostile(Pilot, Target) || !AlivePart(*Target, Key)) return false;
	const auto Parts = Candidates(PC, *Target);
	const auto* Part = Parts.FindByPredicate([Key](const auto& P) { return P.Key == Key; });
	if (!Part) return false;
	const bool Changed = S.Key != Key;
	Select(PC, *Target, *Part);
	Pilot->Input.PartLockVelocity = FVector::ZeroVector;
	if (Changed) ++S.Switches;
	return true;
}

bool FRobotPartLock::ApplyAim(ARobotPlayerController& PC, ARobotPawn& Pilot)
{
	Pilot.Input.bPartLock = false; Pilot.Input.PartLockVelocity = FVector::ZeroVector;
	const auto& S = PC.PartLock;
	if (!S.Active()) return false;
	Pilot.AimTarget = FRobotAimTarget();
	if (!S.bVisible)
	{
		PC.CrosshairRobot.Reset(); PC.bAimOnEnemy = false; PC.AimLabel.Reset();
		return false;
	}
	PC.AimPoint = S.LastVisiblePoint;
	PC.CrosshairRobot = S.Target; PC.bAimOnEnemy = true;
	if (const auto* Part = S.Target->Part(S.Key)) PC.AimLabel = Part->Label;
	Pilot.AimTarget.Robot = S.Target; Pilot.AimTarget.Key = S.Key;
	Pilot.Input.bPartLock = true; Pilot.Input.PartLockVelocity = S.ObservedVelocity;
	return true;
}

void FRobotPartLock::Reset(ARobotPlayerController& PC, const TCHAR* Reason)
{
	auto& S = PC.PartLock;
	S.bFlickReleasedThisUpdate = false;
	const bool WasHeld = S.bWasHeld;
	Release(S, Reason);
	S.bWasHeld = WasHeld; S.bNeedsRelease = WasHeld;
	if (auto* Pilot = Cast<ARobotPawn>(PC.GetPawn()))
	{
		Pilot->Input.bPartLock = false; Pilot->Input.PartLockVelocity = FVector::ZeroVector;
		Pilot->AimTarget = FRobotAimTarget();
	}
}
