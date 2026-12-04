#pragma once

#include "CoreMinimal.h"

class ARobotPawn;
class ARobotPlayerController;
struct FRobotShot;

/** Diagnostics, not combat rules. A discharge counts once even when it has many pellets. */
struct ROBOTDUEL_API FRobotPartLockCounts
{
	double LockSeconds = 0., VisibleSeconds = 0.;
	int32 Acquisitions = 0, Switches = 0;
	int32 AcceptedDiscreteShots = 0, AcceptedHeldUpdates = 0;
	int32 SettledDiscreteShots = 0, SettledHeldUpdates = 0;
	int32 SelectedDiscreteHits = 0, SelectedHeldHits = 0;
	int32 PendingDiscreteShots = 0, PendingHeldUpdates = 0;
	int32 PartDestructions = 0;
};

/** Per-discharge deduplication. Primary rounds may contact twice after a ricochet or penetration. */
struct ROBOTDUEL_API FRobotPartLockShotSample
{
	int32 ExpectedRounds = 1;
	TSet<int32> FinishedRounds;
	bool bSelectedContact = false;
	void Contact(int32 Round, bool bSelected);
	/** True only on the first transition to all primary rounds having finished. */
	bool Finish(int32 Round);
};

struct ROBOTDUEL_API FRobotPartLockTelemetry
{
	/** Called once per local pilot frame; Dt is game time, so slow motion does not inflate exposure. */
	static void Observe(ARobotPlayerController& PC, float Dt, ARobotPawn* Target, FName Key, bool bVisible);
	/** Actual accepted Fire(), before its pellet loop. Clients' cosmetic prediction is not counted. */
	static void AcceptedShot(ARobotPawn& Source, FRobotShot& Shot);
	/** Authority-only primary direct contact with armour/part, after shield/safe/friendly rejection. */
	static void Contact(ARobotPawn* Source, const FRobotShot& Shot, ARobotPawn* Target, FName ActualZone);
	/** Hitscan completion or primary travelling round EndPlay. Idempotent per pellet. */
	static void FinishedRound(const FRobotShot& Shot);
	/** Actual part destruction observed after it was selected; not an assertion about who caused it. */
	static void PartDestroyed(ARobotPawn* Target, FName Key, ARobotPawn* Source);
	static FRobotPartLockCounts Snapshot(const ARobotPlayerController& PC);
	/** Flush after the current damage/firing stack unwinds; a new match invalidates the callback. */
	static void ReportMatchEnd(ARobotPlayerController& PC);
	static void Report(ARobotPlayerController& PC, const TCHAR* Reason);
	static void Clear(ARobotPlayerController& PC);
	/** Same major-region grouping used by acquisition: weapon meshes belong to their arm or core. */
	static FName MajorRegion(FName Zone);
};
