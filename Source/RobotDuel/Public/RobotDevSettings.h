#pragma once
#include "CoreMinimal.h"
#include "RobotHitCallouts.h"

class UWorld;

/** Shared hidden developer page from #148: hit-feedback rows followed by match movement pace. */
struct ROBOTDUEL_API FRobotDevSettings
{
	static int32 RowCount() { return int32(ERobotHitTune::Count) + 1; }
	static int32 MovementRow() { return int32(ERobotHitTune::Count); }
	static FString Label(int32 Row);
	static FString Value(const UWorld* World, int32 Row);
	static FString Hint(const UWorld* World, int32 Row);
	static FString ConsoleName(int32 Row);
	static bool Changed(const UWorld* World, int32 Row);
	static bool CanEdit(const UWorld* World, int32 Row);
	static void Step(UWorld* World, int32 Row, int32 Dir);
	static void ResetAll(UWorld* World);
};
