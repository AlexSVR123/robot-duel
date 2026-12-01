#pragma once
#include "CoreMinimal.h"

/** Local crash breadcrumbs. No network telemetry; written under Saved/Diagnostics. */
struct ROBOTDUEL_API FRobotDiagnostics
{
	static void Start(UWorld* World);
	static void Event(const UObject* Context,const TCHAR* Category,const FString& Detail);
	static void Snapshot();
	static FString LogPath();
};
