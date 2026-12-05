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
	TAutoConsoleVariable<float> CVarSweepSteps(TEXT("rd.PartLock.SweepSteps"), 5.f,
		TEXT("A one-direction mouse movement this many part-switch gestures long releases lock even when it is not fast. 0 disables."));
	TAutoConsoleVariable<float> CVarSweepWindow(TEXT("rd.PartLock.SweepWindow"), .35f,
		TEXT("Real seconds in which that long movement has to happen."));
	TAutoConsoleVariable<float> CVarSettle(TEXT("rd.PartLock.Settle"), .2f,
		TEXT("Real seconds after acquiring or choosing a part in which hand movement does not step away from it."));
	TAutoConsoleVariable<int32> CVarEdgeSteps(TEXT("rd.PartLock.EdgeSteps"), 2,
		TEXT("Part gestures past the edge of the robot (no part on that side) that release lock at any speed, before the release sensitivity setting. 0 disables."));
	TAutoConsoleVariable<float> CVarEdgeWindow(TEXT("rd.PartLock.EdgeWindow"), 1.f,
		TEXT("Real seconds allowed between those pushes."));
	TAutoConsoleVariable<int32> CVarFallback(TEXT("rd.PartLock.Fallback"), 1,
		TEXT("1: when the selected part is hidden or destroyed, continue on another visible part of the same robot. 0: release the lock."));
	const FName Torso(TEXT("torso")), Cockpit(TEXT("cockpit"));
	const FName ArmL(TEXT("armL")), ArmR(TEXT("armR")), LegL(TEXT("legL")), LegR(TEXT("legR"));
	const FName NoVisibleTarget(TEXT("no_visible_target"));
	/** Release reason of the drop target key. A held hold key may lock again after it, like Always mode. */
	const FName Dropped(TEXT("dismount"));
	/** Seconds the wanted part must stay in view before selection returns to it from a fallback. */
	const float ReturnSeconds = .2f;

	FName Sibling(FName Key)
	{
		return Key == ArmL ? ArmR : Key == ArmR ? ArmL : Key == LegL ? LegR : Key == LegR ? LegL : FName();
	}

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
		S.Wanted = NAME_None; S.WantedSeenSeconds = S.SettleSeconds = 0.f; S.Label.Reset();
		S.FlickSamples.Reset(); S.SweepSamples.Reset();
		S.EdgePushes = 0; S.LastEdgeAt = -1.;
		FRobotPartLock::InhibitAutomatic(S, CVarAutoRearm.GetValueOnGameThread());
	}
	/**
	 * A release the player asked for by hand. The robot is remembered, so that acquisition does not take
	 * it straight back while the crosshair is still on it or near it.
	 */
	void Dismiss(FRobotPartLockState& S, const TCHAR* Why)
	{
		const TWeakObjectPtr<ARobotPawn> Robot = S.Target;
		Release(S, Why);
		S.Dismissed = Robot;
	}
	void Select(ARobotPlayerController& PC, ARobotPawn& Target, const FRobotPartLockCandidate& Part)
	{
		auto& S = PC.PartLock;
		// The lead estimate describes the robot, so it survives a change of part on that robot.
		const bool SameRobot = S.Target.Get() == &Target && S.LastObservedAt >= 0.;
		S.Target = &Target; S.Key = S.Wanted = Part.Key; S.WantedSeenSeconds = 0.f; S.bVisible = true;
		S.LastVisiblePoint = Part.Point;
		// Only a robot with a visible selected part can provide an observation anchor.
		S.LastVisibleTorso = Target.TorsoPos();
		if (!SameRobot)
		{
			S.LastObservedPoint = S.LastVisibleTorso;
			S.LastObservedAt = PC.GetWorld()->GetTimeSeconds(); S.ObservedVelocity = FVector::ZeroVector;
		}
		S.HiddenSeconds = 0.f; S.Gesture = FVector2D::ZeroVector; S.GestureQuiet = 0.f;
		// The hand is usually still moving when a lock or a part key lands. Without this pause
		// that leftover movement immediately stepped the selection on to a neighbour.
		S.GestureCooldown = S.SettleSeconds = FMath::Clamp(CVarSettle.GetValueOnGameThread(), 0.f, 1.f);
		S.FlickSamples.Reset(); S.SweepSamples.Reset(); S.ReleaseReason = NAME_None;
		S.EdgePushes = 0; S.LastEdgeAt = -1.;
		S.bNeedsRelease = false;
		S.bAutoNeedsQuiet = false;
		S.ChangedAt = FPlatformTime::Seconds();
		// Only an explicit choice can select a dismissed robot; after that it is an ordinary target.
		if (S.Dismissed.Get() == &Target) S.Dismissed.Reset();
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
	/** Acquisition radius as a fraction of the smaller view dimension, with the saved lock-on radius applied. */
	float AcquireFraction(bool Automatic)
	{
		const float Base = Automatic ? CVarAutoAcquire.GetValueOnGameThread() : CVarAcquire.GetValueOnGameThread();
		return FMath::Clamp(Base * FRobotPartLock::RadiusScale(FRobotVideo::Get().PartLockRadius), .02f, .5f);
	}
	/** The hostile robot the camera ray strikes first, if any. */
	ARobotPawn* UnderCrosshair(const ARobotPlayerController& PC, ARobotPawn& Pilot, FHitResult& Hit)
	{
		const auto* Combat = URobotCombatSubsystem::Get(&Pilot);
		if (!Combat || !PC.PlayerCameraManager) return nullptr;
		const FVector Eye = PC.PlayerCameraManager->GetCameraLocation();
		const FVector Forward = PC.PlayerCameraManager->GetCameraRotation().Vector();
		if (!Combat->FirstHit(Eye, Forward, FRobotBallistics::SceneReachM(&PC, Eye), &Pilot, Hit)) return nullptr;
		auto* Target = Cast<ARobotPawn>(Hit.GetActor());
		return Hostile(&Pilot, Target) ? Target : nullptr;
	}
	/**
	 * Whether the crosshair is still on a robot or within the acquisition radius of it. Projection only:
	 * a robot that steps behind cover in front of the crosshair has not been left.
	 */
	bool StillAimedAt(const ARobotPlayerController& PC, ARobotPawn& Pilot, const ARobotPawn& Robot, bool Automatic)
	{
		FIntRect Rect;
		if (!ViewRect(PC, Rect)) return false;
		const FVector2D Centre((Rect.Min.X + Rect.Max.X) * .5, (Rect.Min.Y + Rect.Max.Y) * .5);
		if (MightAcquire(PC, Robot, Rect, Centre, AcquireFraction(Automatic) * FMath::Min(Rect.Width(), Rect.Height()))) return true;
		FHitResult Hit;
		return UnderCrosshair(PC, Pilot, Hit) == &Robot;
	}
	bool Acquire(ARobotPlayerController& PC, ARobotPawn& Pilot, bool Automatic)
	{
		FIntRect Rect;
		if (!PC.PlayerCameraManager || !ViewRect(PC, Rect)) return false;
		const FVector2D Centre((Rect.Min.X + Rect.Max.X) * .5, (Rect.Min.Y + Rect.Max.Y) * .5);
		const float RadiusFraction = AcquireFraction(Automatic);
		const float Radius = RadiusFraction * FMath::Min(Rect.Width(), Rect.Height());
		const auto* Combat = URobotCombatSubsystem::Get(&Pilot);
		if (!Combat) return false;
		// The robot the player let go of by hand is passed over until the crosshair has left it.
		const ARobotPawn* Skip = PC.PartLock.Dismissed.Get();
		ARobotPawn* BestRobot = nullptr; FRobotPartLockCandidate BestPart;
		float BestDistance = Radius;
		// A part directly under the ray wins over a nearby projected part's centre.
		const FVector Forward = PC.PlayerCameraManager->GetCameraRotation().Vector();
		FHitResult Hit;
		if (auto* Target = UnderCrosshair(PC, Pilot, Hit); Target && Target != Skip)
			if (const FHitZoneRef* Zone = Target->ZoneOf(Hit.GetComponent()))
			{
				const FName Key = FRobotPartLock::MajorPart(Zone->Zone);
				FVector Surface; FVector2D Screen;
				if (AlivePart(*Target, Key) && VisibleSurface(PC, *Target, Key, Hit.ImpactPoint + Forward * 2.f, Surface)
					&& Project(PC, Surface, Screen)) { BestRobot = Target; BestPart = {Key, Screen, Surface}; }
			}
		if (!BestRobot) for (ARobotPawn* Target : Combat->AllRobots())
		{
			if (Target == Skip || !Hostile(&Pilot, Target) || !MightAcquire(PC, *Target, Rect, Centre, Radius)) continue;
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
	/** The robot an explicit part key may act on, or null. */
	ARobotPawn* Tracked(const ARobotPlayerController& PC)
	{
		const auto& S = PC.PartLock;
		const auto* Pilot = Cast<ARobotPawn>(PC.GetPawn());
		ARobotPawn* Target = S.Target.Get();
		return FRobotPartLock::Enabled() && PC.IsLocalController() && PC.GetWorld() && Pilot && !Pilot->IsOut()
			&& S.Active() && Hostile(Pilot, Target) ? Target : nullptr;
	}
	bool Choose(ARobotPlayerController& PC, ARobotPawn& Target, const TArray<FRobotPartLockCandidate>& Parts, FName Key)
	{
		const auto* Part = Parts.FindByPredicate([Key](const auto& P) { return P.Key == Key; });
		if (!Part) return false;
		const bool Changed = PC.PartLock.Key != Key;
		Select(PC, Target, *Part);
		if (Changed) ++PC.PartLock.Switches;
		return true;
	}
	/**
	 * Adds one packet and keeps exactly the latest Window seconds. A partly expired packet is
	 * scaled, so the result does not depend on how the same movement was split into frames.
	 */
	FVector2D WindowTravel(TArray<FRobotPartLockMotionSample>& Samples, const FVector2D& Delta, float Dt,
		float Window, int32 MaxSamples, float& Seconds)
	{
		Samples.Add({Delta, Dt});
		if (Samples.Num() > MaxSamples) Samples.RemoveAt(0, Samples.Num() - MaxSamples, EAllowShrinking::No);
		Seconds = 0.f;
		for (const auto& Sample : Samples) Seconds += Sample.Seconds;
		while (Samples.Num() > 0 && Seconds > Window)
		{
			auto& Oldest = Samples[0];
			const float Excess = Seconds - Window;
			if (Oldest.Seconds <= Excess + .000001f)
			{
				Seconds -= Oldest.Seconds;
				Samples.RemoveAt(0, 1, EAllowShrinking::No);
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
		for (const auto& Sample : Samples) Travel += Sample.Delta;
		return Travel;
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

float FRobotPartLock::ReleaseScale(float Sensitivity)
{
	return FMath::IsFinite(Sensitivity) ? FMath::Clamp(Sensitivity, .5f, 2.f) : 1.f;
}

float FRobotPartLock::RadiusScale(float Setting)
{
	return FMath::IsFinite(Setting) ? FMath::Clamp(Setting, .5f, 3.f) : 1.f;
}

int32 FRobotPartLock::EdgeSteps(int32 Base, float ReleaseSensitivity)
{
	if (Base <= 0) return 0;
	return FMath::Clamp(FMath::RoundToInt(float(FMath::Min(Base, 20)) / ReleaseScale(ReleaseSensitivity)), 1, 40);
}

float FRobotPartLock::GestureInputScale(bool bFovScaling, float FovDegrees, float ReferenceFovDegrees)
{
	if (!bFovScaling || !FMath::IsFinite(FovDegrees) || FovDegrees < 1.f
		|| !FMath::IsFinite(ReferenceFovDegrees) || ReferenceFovDegrees < 1.f) return 1.f;
	return FMath::Clamp(ReferenceFovDegrees / FovDegrees, .25f, 40.f);
}

FName FRobotPartLock::SidePart(const TArray<FRobotPartLockCandidate>& Visible, bool Legs, int32 Side)
{
	const FName Left = Legs ? LegL : ArmL, Right = Legs ? LegR : ArmR;
	const auto* L = Visible.FindByPredicate([Left](const auto& P) { return P.Key == Left; });
	const auto* R = Visible.FindByPredicate([Right](const auto& P) { return P.Key == Right; });
	if (!Side) return NAME_None;
	if (!L || !R) return L ? Left : R ? Right : FName();
	// A robot facing the player has its own left arm on the right of the screen. The keys follow
	// the screen, exactly like the gestures; edge-on, the robot's own sides decide.
	const double Gap = R->Screen.X - L->Screen.X;
	if (FMath::Abs(Gap) < 1.) return Side < 0 ? Left : Right;
	return (Gap > 0.) == (Side < 0) ? Left : Right;
}

FName FRobotPartLock::FallbackPart(const TArray<FRobotPartLockCandidate>& Visible, const FVector2D& LastScreen)
{
	FName Best; double Distance = TNumericLimits<double>::Max();
	for (const auto& Part : Visible)
	{
		if (!IsMajorPart(Part.Key)) continue;
		if (Part.Key == Torso) return Torso; // the core is the neutral place to wait
		const double D = LastScreen.ContainsNaN() || Part.Screen.ContainsNaN() ? 0. : FVector2D::DistSquared(Part.Screen, LastScreen);
		if (D < Distance) { Distance = D; Best = Part.Key; }
	}
	return Best;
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

bool FRobotPartLock::HoldRetryDue(FRobotPartLockState& S, bool Held, bool WasHeld, float RealDt, float RetrySeconds)
{
	if (!Held || !WasHeld || S.Active() || !S.bNeedsRelease || S.ReleaseReason != NoVisibleTarget
		|| !FMath::IsFinite(RealDt) || RealDt <= 0.f) return false;
	S.AutoRetrySeconds = FMath::Max(0.f, S.AutoRetrySeconds - FMath::Min(RealDt, .25f));
	if (S.AutoRetrySeconds > .0001f) return false;
	S.AutoRetrySeconds = FMath::Max(.05f, RetrySeconds);
	return true;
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
	// At 240 Hz the default window is fewer than twenty samples. The cap of 128
	// bounds storage even when a caller reports thousands of zero-time packets.
	float Seconds = 0.f;
	const double Distance = WindowTravel(S.FlickSamples, Delta, FMath::Max(.0001f, RealDt),
		FMath::Clamp(WindowSeconds, .02f, .3f), 128, Seconds).Size();
	if (Distance < FMath::Max(4.f, MinTravel) || Distance / FMath::Max(.0001f, Seconds) < FMath::Max(1.f, Speed)) return false;
	Dismiss(S, TEXT("mouse_flick"));
	return true;
}

bool FRobotPartLock::ConsumeSweep(FRobotPartLockState& S, const FVector2D& Delta, float RealDt,
	float Travel, float WindowSeconds)
{
	if (!FMath::IsFinite(RealDt) || Delta.ContainsNaN() || !FMath::IsFinite(Travel) || Travel <= 0.f)
	{
		S.SweepSamples.Reset(); return false;
	}
	// Net travel: the hand's small corrections and a reversed gesture cancel out, a steady
	// movement in one direction adds up. 512 packets cover the window beyond 1000 Hz.
	float Seconds = 0.f;
	const double Distance = WindowTravel(S.SweepSamples, Delta, FMath::Max(.0001f, RealDt),
		FMath::Clamp(WindowSeconds, .1f, 1.f), 512, Seconds).Size();
	if (Distance < FMath::Max(8.f, Travel)) return false;
	Dismiss(S, TEXT("mouse_sweep"));
	return true;
}

bool FRobotPartLock::ConsumeEdge(FRobotPartLockState& S, const FVector2D& Direction, double Now, int32 Steps, float WindowSeconds)
{
	if (Steps <= 0 || Direction.IsNearlyZero() || Direction.ContainsNaN() || !FMath::IsFinite(Now))
	{
		S.EdgePushes = 0; S.LastEdgeAt = -1.; return false;
	}
	const FVector2D Push = Direction.GetSafeNormal();
	// A pause or a change of direction starts a new count: two stray nudges on different sides,
	// or seconds apart while tracking, are not a request to leave.
	const bool Continues = S.EdgePushes > 0 && S.LastEdgeAt >= 0. && Now >= S.LastEdgeAt
		&& Now - S.LastEdgeAt <= FMath::Clamp(WindowSeconds, .1f, 5.f) && FVector2D::DotProduct(Push, S.EdgeDirection) >= .5;
	S.EdgePushes = Continues ? S.EdgePushes + 1 : 1;
	S.EdgeDirection = Push; S.LastEdgeAt = Now;
	if (S.EdgePushes < Steps) return false;
	Dismiss(S, TEXT("mouse_edge"));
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

bool FRobotPartLock::Update(ARobotPlayerController& PC, float Dt, const FVector2D& Mouse, bool Held, float RealInputDt,
	const FVector2D& Stick)
{
	auto& S = PC.PartLock;
	S.bFlickReleasedThisUpdate = false;
	const float InputDt = RealInputDt >= 0.f ? RealInputDt : Dt;
	// Either device steps between parts and breaks the quiet needed for automatic rearming.
	// Only the mouse can flick or sweep away: a held stick would otherwise always leave.
	const FVector2D Gesture = Mouse + Stick;
	Dt = FMath::Clamp(Dt, 0.f, .1f);
	const bool WasHeld = S.bWasHeld;
	S.bWasHeld = Held;
	const bool Automatic = AlwaysMode();
	if (S.bActivationKnown && S.bAutomaticMode != Automatic) Reset(PC, TEXT("activation_changed"));
	S.bActivationKnown = true; S.bAutomaticMode = Automatic;
	if (!Automatic && !Held)
	{
		if (S.Active()) Reset(PC, TEXT("released"));
		S.FlickSamples.Reset(); S.SweepSamples.Reset();
		S.bWasHeld = S.bNeedsRelease = false;
		return false;
	}
	auto* Pilot = Cast<ARobotPawn>(PC.GetPawn());
	if (!Enabled() || !PC.IsLocalController() || !PC.GetWorld() || !PC.PlayerCameraManager || !Pilot || Pilot->IsOut())
	{
		Reset(PC, TEXT("unavailable")); return false;
	}
	const float Retry = 1.f / FMath::Clamp(CVarAutoHz.GetValueOnGameThread(), 1.f, 20.f);
	// A robot let go of by hand is passed over until the crosshair has left it once. Checked every
	// frame, so leaving it during a fast turn counts even though no search runs while the hand moves.
	if (ARobotPawn* Away = S.Dismissed.Get())
	{
		if (!Hostile(Pilot, Away) || !StillAimedAt(PC, *Pilot, *Away, Automatic)) S.Dismissed.Reset();
	}
	else S.Dismissed.Reset();
	// After the drop target key a hold key that stays down keeps looking under the automatic
	// rules: a short pause and quiet hands first, and the dropped robot only after it was left.
	const bool HeldRearm = !Automatic && Held && WasHeld && !S.Active() && S.ReleaseReason == Dropped;
	const bool AutoDue = (Automatic || HeldRearm) && AdvanceAutomatic(S, Gesture, InputDt, S.Active(), Retry,
		CVarAutoQuiet.GetValueOnGameThread(), CVarAutoQuietSpeed.GetValueOnGameThread());
	if (!S.Active())
	{
		// A new press is an explicit request: it may take the robot that was let go of, too.
		const bool Fresh = !Automatic && HoldAcquisitionAllowed(S, Held, WasHeld);
		if (Fresh) S.Dismissed.Reset();
		// A key pressed a moment before the enemy came into reach keeps looking while it is
		// held. Only that empty first search retries; a broken lock still needs a fresh press.
		if ((Automatic || HeldRearm) ? !AutoDue : !(Fresh || HoldRetryDue(S, Held, WasHeld, InputDt, Retry)))
			return false;
		if (!Acquire(PC, *Pilot, Automatic))
		{
			if (HeldRearm) return false; // keeps waiting under the automatic throttle
			if (!Automatic) { S.bNeedsRelease = true; S.AutoRetrySeconds = FMath::Max(.05f, Retry); }
			S.ReleaseReason = NoVisibleTarget; return false;
		}
	}
	// Test before gesture switching or camera following. Returning false preserves
	// the parent's complete mouse delta for an immediate free camera turn this frame.
	S.SettleSeconds = FMath::Max(0.f, S.SettleSeconds - FMath::Clamp(InputDt, 0.f, .25f));
	const float Threshold = GestureThreshold(FRobotVideo::Get().PartLockSensitivity, CVarGesture.GetValueOnGameThread());
	// The saved release sensitivity divides every threshold for leaving: flick, sweep and edge.
	const float Leave = ReleaseScale(FRobotVideo::Get().PartLockReleaseSensitivity);
	const float SweepSteps = CVarSweepSteps.GetValueOnGameThread();
	bool Escaped = ConsumeFlick(S, Mouse, InputDt, CVarFlickSpeed.GetValueOnGameThread() / Leave,
		CVarFlickTravel.GetValueOnGameThread() / Leave, CVarFlickWindow.GetValueOnGameThread());
	if (!Escaped)
	{
		// The movement that was under way when a selection landed is not a request to leave.
		if (SweepSteps > 0.f && S.SettleSeconds <= 0.f)
			Escaped = ConsumeSweep(S, Mouse, InputDt, FMath::Clamp(SweepSteps, 2.f, 20.f) * Threshold / Leave,
				CVarSweepWindow.GetValueOnGameThread());
		else S.SweepSamples.Reset();
	}
	const auto HandBack = [&S, Pilot]
	{
		S.bFlickReleasedThisUpdate = true;
		Pilot->Input.bPartLock = false; Pilot->Input.PartLockVelocity = FVector::ZeroVector;
		Pilot->AimTarget = FRobotAimTarget();
	};
	if (Escaped) { HandBack(); return false; }
	ARobotPawn* Target = S.Target.Get();
	if (!Hostile(Pilot, Target)) { Release(S, TEXT("target_lost")); return true; }
	const bool Fallback = CVarFallback.GetValueOnGameThread() != 0;
	const bool Destroyed = !AlivePart(*Target, S.Key);
	if (Destroyed && !Fallback) { Release(S, TEXT("part_destroyed")); return true; }
	if (S.Wanted.IsNone()) S.Wanted = S.Key;

	const auto Parts = Candidates(PC, *Target);
	const auto Find = [&Parts](FName Key) { return Parts.FindByPredicate([Key](const auto& P) { return P.Key == Key; }); };
	const float Grace = FMath::Max(0.f, CVarGrace.GetValueOnGameThread());
	const FRobotPartLockCandidate* Selected = Destroyed ? nullptr : Find(S.Key);
	if (Fallback && !Selected && (Destroyed || S.HiddenSeconds + Dt >= Grace))
	{
		// The robot is still in view, so carry on with what can be seen of it instead of
		// dropping the lock. A destroyed part moves on at once. A hidden one moves after the
		// usual grace and stays the player's wish: selection returns when it shows again.
		FVector2D LastScreen = FVector2D::ZeroVector;
		PC.ProjectWorldLocationToScreen(S.LastVisiblePoint, LastScreen, false);
		if (const auto* Part = Find(FallbackPart(Parts, LastScreen)))
		{
			if (Destroyed || !AlivePart(*Target, S.Wanted)) S.Wanted = Part->Key;
			S.Key = Part->Key; S.WantedSeenSeconds = 0.f; Selected = Part; ++S.Fallbacks;
			S.Gesture = FVector2D::ZeroVector; S.ChangedAt = FPlatformTime::Seconds();
		}
	}
	if (Destroyed && !Selected) { Release(S, TEXT("part_destroyed")); return true; }
	if (AdvanceVisibility(S, Selected != nullptr, Dt, Grace))
	{
		Release(S, TEXT("visibility_lost")); return true;
	}
	if (!Selected) return true; // grace retains intent, never a hidden pose or lead estimate

	if (S.Wanted != S.Key)
	{
		// Resting on a fallback. Return once the wanted part has stayed in view long enough
		// not to flicker at the edge of cover.
		const bool WantedAlive = AlivePart(*Target, S.Wanted);
		const auto* Back = WantedAlive ? Find(S.Wanted) : nullptr;
		if (!WantedAlive) { S.Wanted = S.Key; S.WantedSeenSeconds = 0.f; }
		else if (!Back) S.WantedSeenSeconds = 0.f;
		else if ((S.WantedSeenSeconds += Dt) >= ReturnSeconds)
		{
			S.Key = S.Wanted; Selected = Back; S.WantedSeenSeconds = 0.f;
			S.Gesture = FVector2D::ZeroVector; S.ChangedAt = FPlatformTime::Seconds();
		}
	}

	FVector2D Direction;
	if (ConsumeGesture(S, Gesture, InputDt, Direction, Threshold))
	{
		const FName Next = Neighbour(Parts, S.Key, Direction);
		if (const auto* Part = Next.IsNone() ? nullptr : Find(Next))
		{
			// The lead estimate describes the robot's motion, so it carries over to the new part.
			S.Key = S.Wanted = Next; S.WantedSeenSeconds = 0.f; ++S.Switches;
			S.ChangedAt = FPlatformTime::Seconds();
			S.EdgePushes = 0; S.LastEdgeAt = -1.;
			Selected = Part;
		}
		// Nothing on that side: the hand is moving off the robot. A slow turn used to stop here
		// for good, because only speed could leave; now going past the edge leaves at any speed.
		else if (ConsumeEdge(S, Direction, FPlatformTime::Seconds(),
			EdgeSteps(CVarEdgeSteps.GetValueOnGameThread(), FRobotVideo::Get().PartLockReleaseSensitivity),
			CVarEdgeWindow.GetValueOnGameThread()))
		{
			HandBack(); return false;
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

bool FRobotPartLock::Dismount(ARobotPlayerController& PC)
{
	auto& S = PC.PartLock;
	if (!S.Active()) return false;
	Dismiss(S, TEXT("dismount"));
	if (auto* Pilot = Cast<ARobotPawn>(PC.GetPawn()))
	{
		Pilot->Input.bPartLock = false; Pilot->Input.PartLockVelocity = FVector::ZeroVector;
		Pilot->AimTarget = FRobotAimTarget();
	}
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
		|| (S.bNeedsRelease && S.ReleaseReason != NoVisibleTarget && S.ReleaseReason != Dropped))) return false;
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
	// Keep aiming at the same kind of part on the next robot: the one asked for, even if a
	// fallback is selected right now.
	const FName Preferred = S.Wanted.IsNone() ? S.Key : S.Wanted;
	const auto* Part = Choice.Parts.FindByPredicate([Preferred](const auto& P) { return P.Key == Preferred; });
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
	ARobotPawn* Target = Tracked(PC);
	return Target && AlivePart(*Target, Key) && Choose(PC, *Target, Candidates(PC, *Target), Key);
}

bool FRobotPartLock::SelectSide(ARobotPlayerController& PC, bool Legs, int32 Side)
{
	ARobotPawn* Target = Tracked(PC);
	if (!Target || !Side) return false;
	const auto Parts = Candidates(PC, *Target);
	const FName Key = SidePart(Parts, Legs, Side);
	return !Key.IsNone() && Choose(PC, *Target, Parts, Key);
}

FString FRobotPartLock::ScreenLabel(const ARobotPlayerController& PC, const ARobotPawn& Target, FName Key)
{
	const FRobotPart* Part = Target.Part(Key);
	if (!Part) return FString();
	const FName Other = Sibling(Key);
	const FRobotPart* OtherPart = Other.IsNone() ? nullptr : Target.Part(Other);
	const FBox Bounds = OtherPart ? PartBounds(Target, Key) : FBox(ForceInit);
	if (!Bounds.IsValid) return Part->Label;
	// Same comparison as SidePart, so the name agrees with the key that selects the part. With
	// the other arm or leg gone, the side is taken relative to the body.
	const FBox OtherBounds = AlivePart(Target, Other) ? PartBounds(Target, Other) : FBox(ForceInit);
	FVector2D Mine, Reference;
	if (!PC.ProjectWorldLocationToScreen(Bounds.GetCenter(), Mine, false)
		|| !PC.ProjectWorldLocationToScreen(OtherBounds.IsValid ? OtherBounds.GetCenter() : Target.TorsoPos(), Reference, false))
		return Part->Label;
	const double Offset = Mine.X - Reference.X;
	if (FMath::Abs(Offset) < 1.) return Part->Label;
	const bool OnLeft = Offset < 0., NamedLeft = Key == ArmL || Key == LegL;
	return OnLeft == NamedLeft ? Part->Label : OtherPart->Label;
}

bool FRobotPartLock::ApplyAim(ARobotPlayerController& PC, ARobotPawn& Pilot)
{
	Pilot.Input.bPartLock = false; Pilot.Input.PartLockVelocity = FVector::ZeroVector;
	auto& S = PC.PartLock;
	if (!S.Active()) return false;
	Pilot.AimTarget = FRobotAimTarget();
	if (!S.bVisible)
	{
		PC.CrosshairRobot.Reset(); PC.bAimOnEnemy = false; PC.AimLabel.Reset();
		return false;
	}
	PC.AimPoint = S.LastVisiblePoint;
	PC.CrosshairRobot = S.Target; PC.bAimOnEnemy = true;
	// Arms and legs are named by the side of the screen they are on, like the keys that select them.
	S.Label = ScreenLabel(PC, *S.Target, S.Key);
	PC.AimLabel = S.Label;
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
