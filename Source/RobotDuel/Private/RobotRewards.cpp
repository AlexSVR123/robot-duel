#include "RobotRewards.h"
#include "RobotContracts.h"
#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotMastery.h"
#include "RobotMenuSession.h"
#include "RobotPawn.h"
#include "RobotProfile.h"
#include "RobotWar.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/CoreMisc.h"
#include "Misc/Parse.h"

int32 FRobotRewards::Experience(const FRewardRules& Rules, const FRobotMatchResult& Result, TArray<FRobotRewardLine>* OutLines)
{
	int32 Total = 0;
	auto Add = [&](const TCHAR* Label, float Value)
	{
		const int32 N = FMath::Max(0, FMath::RoundToInt(Value));
		Total += N;
		if (OutLines && N > 0) OutLines->Add({ Label, N });
	};
	const TCHAR* Outcome = Result.bWon ? TEXT("Victory") : TEXT("Defeat");
	if (Result.Mode == ERobotRewardMode::Arena)
	{
		Add(Outcome, Result.bWon ? Rules.Win : Rules.Loss);
		Add(TEXT("Damage"), Result.Damage * Rules.PerDamage);
		Add(TEXT("Parts"), Result.Parts * Rules.PerPartDestroyed);
		return Total;
	}
	// Large maps run five to ten times longer than an arena duel, so the result bonus is paid by the minute.
	const FWarRewardRules& W = Result.Mode == ERobotRewardMode::SectorControl ? Rules.SectorControl : Rules.SalvageWar;
	const float Minutes = FMath::Clamp(Result.Seconds / 60.f, 0.f, FMath::Max(0.f, W.MaxMinutes));
	Add(Outcome, (Result.bWon ? W.WinPerMinute : W.LossPerMinute) * Minutes);
	Add(TEXT("Kills"), Result.Kills * W.PerKill);
	Add(TEXT("Captures"), Result.Captures * W.PerCapture);
	Add(TEXT("Credits earned"), Result.Credits * W.PerCredit);
	return Total;
}

int32 FRobotRewards::Rank(const FRewardRules& Rules, int64 Experience)
{
	int32 R = 0;
	int64 Last = 0;
	for (const int32 Threshold : Rules.RankThresholds)
	{
		if (Threshold <= Last || Experience < Threshold) break; // thresholds must rise; a bad entry ends the ladder
		Last = Threshold;
		++R;
	}
	return R;
}

FString FRobotRewards::RankName(const FRewardRules& Rules, int32 Rank)
{
	return Rules.RankNames.IsValidIndex(Rank) ? Rules.RankNames[Rank] : FString::Printf(TEXT("Rank %d"), Rank + 1);
}

bool FRobotRewards::RankSpan(const FRewardRules& Rules, int32 Rank, int64& OutFrom, int64& OutTo)
{
	OutFrom = Rank > 0 && Rules.RankThresholds.IsValidIndex(Rank - 1) ? Rules.RankThresholds[Rank - 1] : 0;
	OutTo = OutFrom;
	if (!Rules.RankThresholds.IsValidIndex(Rank) || Rules.RankThresholds[Rank] <= OutFrom) return false;
	OutTo = Rules.RankThresholds[Rank];
	return true;
}

bool FRobotRewards::Blocked()
{
	static const bool bScripted = []()
	{
		if (FApp::IsUnattended() || IsRunningCommandlet() || FParse::Param(FCommandLine::Get(), TEXT("NullRHI"))) return true;
		FString Exec;
		if (FParse::Value(FCommandLine::Get(), TEXT("ExecCmds="), Exec, false) && Exec.Contains(TEXT("rd."))) return true;
		TArray<FString> Tokens, Switches;
		FCommandLine::Parse(FCommandLine::Get(), Tokens, Switches);
		for (const FString& S : Switches)
			if (S.StartsWith(TEXT("RD")) && !S.StartsWith(TEXT("RDProfileDir"))) return true; // -RDNetSyncReview, -RDPackHost, ...
		return false;
	}();
	return bScripted || GIsAutomationTesting;
}

FRobotMatchRewardHook ARobotDuelGameMode::OnLocalReward;

void ARobotDuelGameMode::AwardLocalPlayer()
{
	if (Summary.bValid || State != ERobotMatchState::Over || IsWatchMode() || RobotMenuSession::Active(this) || bTestDuel) return; // a test duel pays nothing
	const ARobotPawn* Me = LocalRobot();
	URobotDuelDataSubsystem* DataSystem = URobotDuelDataSubsystem::Get(this);
	URobotProfileSubsystem* ProfileSystem = URobotProfileSubsystem::Get(this);
	if (!Me || !DataSystem || !DataSystem->IsLoaded() || !ProfileSystem) return;
	const FRewardRules& Rules = URobotDuelDataSubsystem::D(this).Rules.Rewards;

	FRobotMatchResult Result;
	Result.Mode = !War ? ERobotRewardMode::Arena : War->IsSectorControl() ? ERobotRewardMode::SectorControl : ERobotRewardMode::SalvageWar;
	Result.bWon = WinningTeam == Me->Team;
	Result.Damage = Me->Tally.Dmg;
	Result.Parts = Me->Tally.Parts;
	Result.Kills = Me->Tally.Kills;
	Result.Captures = Me->Tally.Captures;
	Result.Seconds = MatchTime;
	const int32 Economy = War ? LocalRobotIndex() : INDEX_NONE;
	if (War && Economy >= 0 && Economy < ARobotWar::MaxEconomies) Result.Credits = War->Economy(Economy).Earned;

	Summary = FRobotMatchSummary();
	Summary.Gained = FRobotRewards::Experience(Rules, Result, &Summary.Lines);
	Reward = Summary.Gained;
	if (FRobotRewards::Blocked()) return; // scripted review and test runs see the number but never touch a profile or show the summary

	// The profile is read here only to add to it and to show it; nothing above or in the match reads it.
	FRobotProfile& Profile = ProfileSystem->Profile();
	Summary.Before = Profile.Experience;
	Summary.After = Summary.Before + Summary.Gained;
	Summary.RankBefore = FRobotRewards::Rank(Rules, Summary.Before);
	Summary.RankAfter = FRobotRewards::Rank(Rules, Summary.After);
	Summary.bValid = true;
	Profile.Experience = Summary.After;
	Profile.Rank = Summary.RankAfter;
	FRobotMastery::Award(this, Profile, Summary); // career damage and kills per gun and per frame
	FRobotContracts::Award(this, Profile, Summary, Result); // contract ladder and weekly contracts: experience and looks only
	Reward = Summary.Gained;
	OnLocalReward.Broadcast(this, Profile, Summary);
	ProfileSystem->Save();
}
