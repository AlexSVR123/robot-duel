// How much the target panel tells about an enemy (issue #80). "full" is the panel as it has always been: the enemy's
// heat bar and percentages, OVERHEAT, each gun's heat and the weakest part's share. "cues" hides those exact readings
// for enemies, so a pilot has to read heat and damage off the robot itself (steam, glow, smoke, missing parts). The
// tactical stand and playtests compare the two. The panel still shows what can be seen anyway: the frame, the damage
// picture, which guns are gone, plates and modules. Your own robot, your allies and watch mode always get the full panel.
//
// The default comes from data (rules.targetPanel, "full" or "cues"); rd.TargetPanel overrides it on this machine.
#pragma once

#include "CoreMinimal.h"

enum class ERobotTargetPanel : uint8 { Full, Cues };

struct ROBOTDUEL_API FRobotTargetPanel
{
	/** rules.targetPanel: "cues" (any case) hides the readings, anything else is the full panel. */
	static ERobotTargetPanel FromData(const FString& Value)
	{
		return Value.TrimStartAndEnd().Equals(TEXT("cues"), ESearchCase::IgnoreCase) ? ERobotTargetPanel::Cues : ERobotTargetPanel::Full;
	}
	/** rd.TargetPanel: -1 (default) = the data value, 0 = cues only, 1 = full. */
	static ERobotTargetPanel Resolve(int32 CVarValue, const FString& DataValue)
	{
		if (CVarValue == 0) return ERobotTargetPanel::Cues;
		if (CVarValue == 1) return ERobotTargetPanel::Full;
		return FromData(DataValue);
	}
	/** Does the panel hide exact heat and part numbers for this robot? Only for an enemy of the viewer, and never
	 *  for someone watching (watch mode, spectating, the results screen). */
	static bool HidesExact(ERobotTargetPanel Panel, bool bEnemyOfViewer, bool bObserver)
	{
		return Panel == ERobotTargetPanel::Cues && bEnemyOfViewer && !bObserver;
	}
	/** The mode in force in this world: rd.TargetPanel, else rules.targetPanel (RobotHeatCues.cpp). */
	static ERobotTargetPanel Mode(const UObject* WorldContext);
	static const TCHAR* Name(ERobotTargetPanel Panel) { return Panel == ERobotTargetPanel::Cues ? TEXT("cues") : TEXT("full"); }
};
