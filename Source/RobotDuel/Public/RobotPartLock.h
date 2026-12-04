// Experimental local fire-control assistance. The authoritative gun and damage paths stay unchanged.
#pragma once

#include "CoreMinimal.h"

class ARobotPawn;
class ARobotPlayerController;

struct ROBOTDUEL_API FRobotPartLockCandidate
{
	FName Key;
	FVector2D Screen = FVector2D::ZeroVector;
	/** Visible collision surface, not the hidden centre of a part. */
	FVector Point = FVector::ZeroVector;
};

struct FRobotPartLockMotionSample
{
	FVector2D Delta = FVector2D::ZeroVector;
	float Seconds = 0.f;
};

/** Kept by the owning controller. No target transform is copied into this state unless it is visible. */
struct ROBOTDUEL_API FRobotPartLockState
{
	TWeakObjectPtr<ARobotPawn> Target;
	FName Key;
	bool bVisible = false;
	bool bNeedsRelease = false;
	bool bWasHeld = false;
	/** One Update result only: explicit key actions must not swallow that frame's released mouse delta. */
	bool bFlickReleasedThisUpdate = false;
	FVector LastVisiblePoint = FVector::ZeroVector;
	FVector LastVisibleTorso = FVector::ZeroVector;
	/** Body anchor sampled only when the selected part is visible; avoids contact-point sliding as camera moves. */
	FVector LastObservedPoint = FVector::ZeroVector;
	/** Estimated only from consecutive visible observations, metres per second. */
	FVector ObservedVelocity = FVector::ZeroVector;
	double LastObservedAt = -1.;
	FVector2D Gesture = FVector2D::ZeroVector;
	float GestureQuiet = 0.f;
	float GestureCooldown = 0.f;
	/** Short real-time input window; independent of slow motion and the game's tick rate. */
	TArray<FRobotPartLockMotionSample> FlickSamples;
	float HiddenSeconds = 0.f;
	float TrackingSeconds = 0.f;
	int32 Switches = 0;
	/** Explicit left/right robot changes, separate from part-selection gestures. */
	int32 TargetSwitches = 0;
	bool bActivationKnown = false;
	bool bAutomaticMode = false;
	bool bAutoNeedsQuiet = false;
	float AutoRetrySeconds = 0.f;
	float AutoInhibitSeconds = 0.f;
	float AutoQuietSeconds = 0.f;
	FName ReleaseReason;
	bool Active() const { return Target.IsValid() && !Key.IsNone(); }
};

struct ROBOTDUEL_API FRobotPartLock
{
	/** rd.PartLock -1 uses the saved setting (off by default), 0 forces off, 1 forces on. */
	static bool Enabled();
	/** Enabled automatic mode; otherwise the configured physical activation key must be held. */
	static bool AlwaysMode();
	/** ScreenGesture is raw relative mouse travel, positive Y down. Returns whether look was consumed. */
	static bool Update(ARobotPlayerController& PC, float GameDt, const FVector2D& ScreenGesture, bool Held, float RealInputDt = -1.f);
	/** Explicit left/right visible robot selection. No wrap, no hidden target or automatic hopping. */
	static bool CycleTarget(ARobotPlayerController& PC, int32 Direction);
	/** Select a live visible major part on the current robot, without acquiring or changing robots. */
	static bool SelectPart(ARobotPlayerController& PC, FName Key);
	/** Apply after the normal camera ray. Hidden/grace frames never receive an assisted aim or homing target. */
	static bool ApplyAim(ARobotPlayerController& PC, ARobotPawn& Pilot);
	static void Reset(ARobotPlayerController& PC, const TCHAR* Reason);

	/** Projected, visible major parts. Weapons and plates map to their assembly, never extra gesture choices. */
	static TArray<FRobotPartLockCandidate> Candidates(const ARobotPlayerController& PC, ARobotPawn& Target);
	static FName MajorPart(FName HitZone);
	static bool IsMajorPart(FName Key);
	/** Pure geometry/state helpers, shared by runtime, native tests and the rendered review. */
	static FName Nearest(const TArray<FRobotPartLockCandidate>& Parts, const FVector2D& Point, float MaxPixels);
	/** Full-viewport coordinates clipped to the camera's constrained view, including letterbox/splitscreen origin. */
	static FName NearestInView(const TArray<FRobotPartLockCandidate>& Parts, const FIntRect& ViewRect, float RadiusFraction);
	static FName Neighbour(const TArray<FRobotPartLockCandidate>& Parts, FName Current, const FVector2D& Direction);
	/** Closest horizontal neighbour strictly on the requested side; candidates must already be visible. */
	static int32 DirectionalTarget(const TArray<FVector2D>& Centres, const FVector2D& Origin, int32 Direction);
	static float GestureThreshold(float Sensitivity, float Override = -1.f);
	static bool ConsumeGesture(FRobotPartLockState& State, const FVector2D& Delta, float Dt,
		FVector2D& Direction, float ThresholdPixels = 16.f, float RepeatDelay = .10f);
	/** A strong directional flick releases selection and requires a fresh press. Small reversing jitter does not. */
	static bool ConsumeFlick(FRobotPartLockState& State, const FVector2D& Delta, float RealDt,
		float Speed = 1200.f, float MinTravel = 48.f, float WindowSeconds = .08f);
	/** Called once per eligible automatic frame; empty-space searches are throttled in real time. */
	static bool AdvanceAutomatic(FRobotPartLockState& State, const FVector2D& Delta, float RealDt, bool HasTarget,
		float RetrySeconds = .10f, float QuietSeconds = .12f, float QuietSpeed = 80.f);
	static void InhibitAutomatic(FRobotPartLockState& State, float DelaySeconds = .35f);
	static bool HoldAcquisitionAllowed(const FRobotPartLockState& State, bool Held, bool WasHeld);
	/** Updates visibility age only; true means the grace period expired. */
	static bool AdvanceVisibility(FRobotPartLockState& State, bool Visible, float Dt, float Grace);
};
