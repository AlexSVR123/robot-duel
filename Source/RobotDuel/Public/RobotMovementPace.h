#pragma once
#include "CoreMinimal.h"

class UWorld;
struct FRobotDuelData;

/** Unscaled authored motion, captured once when the catalog loads. Every adjustment starts here. */
struct ROBOTDUEL_API FRobotMovementBaseline
{
	TMap<FString, FVector2D> Legs;
	float DashSpeed = 24.f, PounceRange = 18.f;
	void Capture(const FRobotDuelData& Data);
	void Apply(FRobotDuelData& Data, float Percent) const;
};

/** Developer-only balance preference, not slow motion. Online clients always follow the host. */
struct ROBOTDUEL_API FRobotMovementPace
{
	static constexpr float DefaultPercent = 85.f;
	static constexpr float MinPercent = 50.f;
	static constexpr float MaxPercent = 100.f;
	static constexpr float StepPercent = 5.f;
	static float Sanitize(float Percent);
	static float Resolve(bool bClient, float Preference, float HostPercent);
	static float PreferredPercent();
	static float ForWorld(const UWorld* World);
	static bool CanEdit(const UWorld* World);
	static void SetPreferredPercent(float Percent);
	static void Load();
	static void Save();
};
