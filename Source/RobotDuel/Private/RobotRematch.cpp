// Rematch with a build change (issue #82): from the results screen of an offline duel against the AI the player can
// pick another robot and play the same opponent again on the same map and layout, and a loss is named in one line
// (RobotLossCause.h). Both sit behind rules.bRematchBuild / rd.RematchBuild; off, the results screen is as before.
//
// The rematch is the ordinary one (Enter, StartMatch): it builds both robots anew, so HP, heat, crits, the match facts
// and the pilot's held input start clean, and the duel pays no credits. Only the player's pick changes: ShownA (a preset)
// or, in a test duel, the blue kit robot. The menu keeps its own choices; EnterMenu resolves them again.
//
// Offline only. An online rematch is the host's lobby flow, where each person's robot is their seat's pick; the host's
// results screen says so when the switch is on.
#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotLossCause.h"
#include "RobotMenuSession.h"
#include "RobotPawn.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<int32> CVarRematchBuild(TEXT("rd.RematchBuild"), -1,
		TEXT("Robot Duel: rematch with a build change. -1 = rules.bRematchBuild from the data (default off), 0 = off (the results screen as before), 1 = on: the results screen of an offline duel against the AI offers another robot for the rematch (Left/Right) and names the main cause of a loss."), ECVF_Default);

	int32 WrapPick(int32 Index, int32 Dir, int32 Count)
	{
		if (Count <= 0) return INDEX_NONE;
		const int32 From = Index >= 0 && Index < Count ? Index : 0;
		return ((From + Dir) % Count + Count) % Count;
	}
}

bool ARobotDuelGameMode::RematchBuildEnabled() const
{
	const int32 Value = CVarRematchBuild.GetValueOnGameThread();
	if (Value == 0) return false;
	if (Value > 0) return true;
	return URobotDuelDataSubsystem::D(this).Rules.bRematchBuild;
}

bool ARobotDuelGameMode::CanChangeRematchRobot() const
{
	if (!RematchBuildEnabled() || bClientPresentation || IsOnlineHost() || State != ERobotMatchState::Over) return false;
	if (Mode != ERobotMatchMode::VsAI || bLargeMap || War || ContractRung != INDEX_NONE || RobotMenuSession::Active(this)) return false;
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	if (bTestDuel) return D.KitPresets.Num() > 1;
	return !bUseCustomLoadouts && D.Presets.Num() > 1;
}

bool ARobotDuelGameMode::StepRematchRobot(int32 Dir)
{
	if (Dir == 0 || !CanChangeRematchRobot()) return false;
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const int32 Step = Dir > 0 ? 1 : -1;
	if (bTestDuel)
	{
		const int32 Kit = WrapPick(TestKitInPlay[0], Step, D.KitPresets.Num());
		if (!D.KitPresets.IsValidIndex(Kit)) return false;
		TestKitInPlay[0] = Kit;
		PlayerLoadout = D.KitPresets[Kit].Loadout; // StartMatch builds a test duel's robots from the custom loadouts
	}
	else
	{
		const int32 Preset = WrapPick(ShownA, Step, D.Presets.Num());
		if (!D.Presets.IsValidIndex(Preset)) return false;
		ShownA = Preset; // StartMatch keeps the rolled picks, so the opponent (ShownB) stays
	}
	UE_LOG(LogTemp, Display, TEXT("REMATCH_BUILD robot=%s changed=%d"), *RematchRobotName(), RematchRobotChanged() ? 1 : 0);
	return true;
}

FString ARobotDuelGameMode::RematchRobotName() const
{
	return bTestDuel ? KitName(TestKitInPlay[0]) : PresetName(ShownA);
}

bool ARobotDuelGameMode::RematchRobotChanged() const
{
	return RematchPlayed != INDEX_NONE && RematchPick() != RematchPlayed;
}

FString ARobotDuelGameMode::LossCauseLine() const
{
	if (!RematchBuildEnabled() || bClientPresentation || IsOnlineHost() || State != ERobotMatchState::Over) return FString();
	if (War || IsWatchMode() || ContractRung != INDEX_NONE || RobotMenuSession::Active(this)) return FString();
	const ARobotPawn* Me = LocalRobot();
	if (!Me) return FString();
	const bool bLost = IsTeamBattle() ? WinningTeam != Me->Team : Winner != Me;
	return bLost ? FRobotLossCause::Line(Me->Facts, Me->Tally.Dmg) : FString();
}
