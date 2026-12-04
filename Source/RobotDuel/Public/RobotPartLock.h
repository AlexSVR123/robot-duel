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
	/** The part the player asked for. Key may rest on another visible part of the same robot while this one is hidden. */
	FName Wanted;
	float WantedSeenSeconds = 0.f;
	/** Real seconds after a selection in which hand movement neither steps away nor counts as a sweep. */
	float SettleSeconds = 0.f;
	/** Longer real-time window than FlickSamples: total unhurried travel that hands the view back. */
	TArray<FRobotPartLockMotionSample> SweepSamples;
	/** Real seconds of the latest selection change; the HUD emphasises a fresh selection briefly. */
	double ChangedAt = -1.;
	/** Automatic moves to another part of the same robot after the selected one was hidden or destroyed. */
	int32 Fallbacks = 0;
	/** Part name as it was last seen, by ScreenLabel. The HUD never projects a hidden part for it. */
	FString Label;
	/**
	 * The robot the player let go of by hand: a flick, a sweep, a push past its edge or the drop target
	 * key. Acquisition passes over it until the crosshair has left it once.
	 */
	TWeakObjectPtr<ARobotPawn> Dismissed;
	/** Part gestures in a row that found no part on their side of the robot. */
	int32 EdgePushes = 0;
	FVector2D EdgeDirection = FVector2D::ZeroVector;
	double LastEdgeAt = -1.;
	bool Active() const { return Target.IsValid() && !Key.IsNone(); }
};

struct ROBOTDUEL_API FRobotPartLock
{
	/** rd.PartLock -1 uses the saved setting (off by default), 0 forces off, 1 forces on. */
	static bool Enabled();
	/** Enabled automatic mode; otherwise the configured physical activation key must be held. */
	static bool AlwaysMode();
	/**
	 * MouseGesture is relative mouse travel, positive Y down, already multiplied by GestureInputScale.
	 * StickGesture steps between parts as well, but never counts as a flick or a sweep; held past the
	 * robot's edge it leaves like the mouse. Returns whether look was consumed.
	 */
	static bool Update(ARobotPlayerController& PC, float GameDt, const FVector2D& MouseGesture, bool Held,
		float RealInputDt = -1.f, const FVector2D& StickGesture = FVector2D::ZeroVector);
	/**
	 * Drop target key: lets go of the current robot so the player aims by hand. Acquisition takes it
	 * again only after the crosshair has left it and come back. Returns whether a lock was dropped.
	 */
	static bool Dismount(ARobotPlayerController& PC);
	/** Explicit left/right visible robot selection. No wrap, no hidden target or automatic hopping. */
	static bool CycleTarget(ARobotPlayerController& PC, int32 Direction);
	/** Select a live visible major part on the current robot, without acquiring or changing robots. */
	static bool SelectPart(ARobotPlayerController& PC, FName Key);
	/** Arm or leg by where it is on the screen (Side < 0 left), matching the gestures; see SidePart. */
	static bool SelectSide(ARobotPlayerController& PC, bool Legs, int32 Side);
	/** Part name for the HUD. Arms and legs are named by the side of the screen they are on, like the keys. */
	static FString ScreenLabel(const ARobotPlayerController& PC, const ARobotPawn& Target, FName Key);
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
	/**
	 * Saved "lock release sensitivity" as a divisor of the flick, sweep and edge thresholds:
	 * 2 leaves with half the movement, 0.5 needs twice as much. Invalid values mean 1.
	 */
	static float ReleaseScale(float Sensitivity);
	/** Saved "lock-on radius" as a factor on the hold and Always acquisition radii. Invalid values mean 1. */
	static float RadiusScale(float Setting);
	/** Pushes past the edge that release the lock at a release sensitivity; 0 when Base is 0 (off). */
	static int32 EdgeSteps(int32 Base, float ReleaseSensitivity);
	/**
	 * The engine multiplies mouse axes by the camera field of view when FOV scaling is enabled, so the
	 * same hand movement reports less travel while zoomed. Multiply by this to get zoom-independent travel.
	 */
	static float GestureInputScale(bool bFovScaling, float FovDegrees, float ReferenceFovDegrees = 70.f);
	/** Visible arm (or leg) on the requested side of the screen. A single visible one answers both sides. */
	static FName SidePart(const TArray<FRobotPartLockCandidate>& Visible, bool Legs, int32 Side);
	/** Where selection goes when its part is hidden or destroyed: the core, else the nearest visible part. */
	static FName FallbackPart(const TArray<FRobotPartLockCandidate>& Visible, const FVector2D& LastScreen);
	static bool ConsumeGesture(FRobotPartLockState& State, const FVector2D& Delta, float Dt,
		FVector2D& Direction, float ThresholdPixels = 16.f, float RepeatDelay = .10f);
	/** A strong directional flick releases selection and requires a fresh press. Small reversing jitter does not. */
	static bool ConsumeFlick(FRobotPartLockState& State, const FVector2D& Delta, float RealDt,
		float Speed = 1200.f, float MinTravel = 48.f, float WindowSeconds = .08f);
	/**
	 * A long movement in one direction hands the view back even when it is not fast: small movements
	 * step between parts, a large one leaves. Reversing or circling travel cancels itself out.
	 */
	static bool ConsumeSweep(FRobotPartLockState& State, const FVector2D& Delta, float RealDt,
		float Travel = 80.f, float WindowSeconds = .35f);
	/**
	 * A part gesture that found no part on its side of the robot. Steps of them in about the same
	 * direction, each within WindowSeconds of the last, leave the lock whatever the speed: small movements
	 * inside the robot switch parts, a movement past its edge hands the view back.
	 */
	static bool ConsumeEdge(FRobotPartLockState& State, const FVector2D& Direction, double NowSeconds,
		int32 Steps = 2, float WindowSeconds = 1.f);
	/** Called once per eligible automatic frame; empty-space searches are throttled in real time. */
	static bool AdvanceAutomatic(FRobotPartLockState& State, const FVector2D& Delta, float RealDt, bool HasTarget,
		float RetrySeconds = .10f, float QuietSeconds = .12f, float QuietSpeed = 80.f);
	static void InhibitAutomatic(FRobotPartLockState& State, float DelaySeconds = .35f);
	static bool HoldAcquisitionAllowed(const FRobotPartLockState& State, bool Held, bool WasHeld);
	/**
	 * A key pressed before any enemy was in reach keeps looking while it stays down, throttled in real
	 * time. A lock that was flicked away, swept away, pushed off its edge or lost still needs a fresh press.
	 */
	static bool HoldRetryDue(FRobotPartLockState& State, bool Held, bool WasHeld, float RealDt, float RetrySeconds = .10f);
	/** Updates visibility age only; true means the grace period expired. */
	static bool AdvanceVisibility(FRobotPartLockState& State, bool Visible, float Dt, float Grace);
};
