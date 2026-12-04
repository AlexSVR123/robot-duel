// The attacker's side of a weapon loss (issue #80): when your fire destroys an enemy gun, or the arm that carries it,
// the HUD names what you took out. Server side, URobotCombatSubsystem::DestroyPart reports it; a friend playing online
// is told through ARobotPlayerController::ClientPartLost. The HUD draws the newest notice for the robot it is flying
// (ARobotDuelHUD::DrawLossNotice, RobotHeatCues.cpp). Real time, so slow motion does not stretch it.
// Zone crits (issue #82, RobotCritZones.h) tell the attacker the same way, in a notice of their own under it: the crit
// and the weak zone it came from (URobotCombatSubsystem::ApplyCrit, ARobotPlayerController::ClientCritDealt).
#pragma once

#include "CoreMinimal.h"

class ARobotPawn;

struct FRobotLossNotice
{
	/** The enemy's name as the game shows it, the gun's catalogue label (English), the arm's label when the
	 *  whole arm went (else empty). */
	FString Victim, Gun, Arm;
	/** It was the enemy's main gun: the one that does the most damage. */
	bool bMainGun = false;
	/** A crit notice: the crit's name (rules.crits) and the weak zone's label, both English. */
	FString Crit, Zone;
	double AtReal = -100.;
	uint64 Serial = 0;
};

struct ROBOTDUEL_API FRobotLossFeedback
{
	/** How long the notice stays up (real seconds). */
	static constexpr float ShowSeconds = 2.8f;
	/** Server and offline: Source destroyed a gun of Victim's. A human source is told (directly, or through its
	 *  controller online); bots are not. */
	static void Report(ARobotPawn* Source, const ARobotPawn* Victim, const FString& Gun, const FString& Arm, bool bMainGun);
	/** This machine: show the notice to the pilot of Source. */
	static void Show(const ARobotPawn* Source, const FString& Victim, const FString& Gun, const FString& Arm, bool bMainGun);
	static FRobotLossNotice Latest(const ARobotPawn* Source);
	/** Server and offline, zone mode: Source's hit on a weak zone of Victim's set off crit Crit. Told like Report. */
	static void ReportCrit(ARobotPawn* Source, const ARobotPawn* Victim, const FString& Crit, const FString& Zone);
	static void ShowCrit(const ARobotPawn* Source, const FString& Victim, const FString& Crit, const FString& Zone);
	static FRobotLossNotice LatestCrit(const ARobotPawn* Source);
	/** 0..1: how visible the notice is at real time Now. */
	static float Opacity(const FRobotLossNotice& Notice, double Now)
	{
		if (!Notice.Serial) return 0.f;
		const float Age = float(Now - Notice.AtReal);
		if (Age < 0.f || Age >= ShowSeconds) return 0.f;
		return FMath::Clamp((ShowSeconds - Age) / .6f, 0.f, 1.f) * FMath::Clamp(Age / .06f, 0.f, 1.f);
	}
};
