#include "RobotRewards.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotRewardsTest, "RobotDuel.Profile.Rewards", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotRewardsTest::RunTest(const FString&)
{
	// ---- fixed rules, so the formula is checked apart from tuning ----
	FRewardRules R;
	R.Win = 350.f; R.Loss = 120.f; R.PerDamage = 0.4f; R.PerPartDestroyed = 30.f;
	R.SalvageWar.WinPerMinute = 150.f; R.SalvageWar.LossPerMinute = 50.f; R.SalvageWar.MaxMinutes = 20.f;
	R.SalvageWar.PerKill = 150.f; R.SalvageWar.PerCapture = 100.f; R.SalvageWar.PerCredit = 0.25f;
	R.SectorControl = R.SalvageWar;
	R.SectorControl.PerKill = 100.f; R.SectorControl.PerCapture = 250.f;
	R.RankThresholds = { 100, 300 };
	R.RankNames = { TEXT("Recruit"), TEXT("Cadet"), TEXT("Pilot") };

	FRobotMatchResult M;
	M.Damage = 1000.f; M.Parts = 3; M.Kills = 4; M.Captures = 2; M.Credits = 6000.f; M.Seconds = 600.f;

	// arena: the reward the game always calculated; kills, captures and credits do not exist there
	M.Mode = ERobotRewardMode::Arena; M.bWon = true;
	TArray<FRobotRewardLine> Lines;
	TestEqual(TEXT("arena win"), FRobotRewards::Experience(R, M, &Lines), 350 + 400 + 90);
	int32 Sum = 0; for (const FRobotRewardLine& L : Lines) Sum += L.Experience;
	TestEqual(TEXT("lines add up to the total"), Sum, 840);
	M.bWon = false;
	TestEqual(TEXT("arena loss"), FRobotRewards::Experience(R, M), 120 + 400 + 90);

	// salvage war: result bonus by the minute, kills, captures, credits earned
	M.Mode = ERobotRewardMode::SalvageWar; M.bWon = true;
	TestEqual(TEXT("salvage war win"), FRobotRewards::Experience(R, M), 1500 + 600 + 200 + 1500);
	M.bWon = false;
	TestEqual(TEXT("salvage war loss"), FRobotRewards::Experience(R, M), 500 + 600 + 200 + 1500);

	// sector control: its own rates
	M.Mode = ERobotRewardMode::SectorControl; M.bWon = true;
	TestEqual(TEXT("sector control win"), FRobotRewards::Experience(R, M), 1500 + 400 + 500 + 1500);
	M.bWon = false;
	TestEqual(TEXT("sector control loss"), FRobotRewards::Experience(R, M), 500 + 400 + 500 + 1500);

	// a stalled match cannot be farmed for the result bonus, and nothing can go negative
	M.bWon = true; M.Seconds = 7200.f; M.Kills = 0; M.Captures = 0; M.Credits = 0.f;
	TestEqual(TEXT("result bonus stops at the minute cap"), FRobotRewards::Experience(R, M), 3000);
	M.Seconds = -5.f; M.Credits = -100.f;
	TestEqual(TEXT("no negative experience"), FRobotRewards::Experience(R, M), 0);

	// ---- rank: follows total experience only ----
	TestEqual(TEXT("rank at zero"), FRobotRewards::Rank(R, 0), 0);
	TestEqual(TEXT("rank below the first threshold"), FRobotRewards::Rank(R, 99), 0);
	TestEqual(TEXT("rank at a threshold"), FRobotRewards::Rank(R, 100), 1);
	TestEqual(TEXT("top rank"), FRobotRewards::Rank(R, 2000000000000LL), 2);
	TestEqual(TEXT("negative experience"), FRobotRewards::Rank(R, -5), 0);
	int64 From = -1, To = -1;
	TestTrue(TEXT("span of the middle rank"), FRobotRewards::RankSpan(R, 1, From, To) && From == 100 && To == 300);
	TestFalse(TEXT("top rank has no next rank"), FRobotRewards::RankSpan(R, 2, From, To));
	TestTrue(TEXT("rank names"), FRobotRewards::RankName(R, 1) == TEXT("Cadet") && FRobotRewards::RankName(R, 7) == TEXT("Rank 8"));
	FRewardRules Bad = R;
	Bad.RankThresholds = { 100, 50, 400 };
	TestEqual(TEXT("a threshold that does not rise ends the ladder"), FRobotRewards::Rank(Bad, 1000), 1);

	// ---- the shipped numbers ----
	FString Json;
	FRobotDuelData Data;
	if (TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &Data, 0, 0)))
	{
		const FRewardRules& D = Data.Rules.Rewards;
		auto Third = [](float Win, float Loss) { return Win > 0.f && Loss / Win > 0.28f && Loss / Win < 0.4f; };
		TestTrue(TEXT("arena: a loss pays about a third of a win"), Third(D.Win, D.Loss));
		TestTrue(TEXT("salvage war: a loss pays about a third of a win"), Third(D.SalvageWar.WinPerMinute, D.SalvageWar.LossPerMinute));
		TestTrue(TEXT("sector control: a loss pays about a third of a win"), Third(D.SectorControl.WinPerMinute, D.SectorControl.LossPerMinute));
		TestTrue(TEXT("war modes pay for kills, captures and credits"), D.SalvageWar.PerKill > 0.f && D.SalvageWar.PerCredit > 0.f && D.SectorControl.PerKill > 0.f && D.SectorControl.PerCapture > 0.f && D.SectorControl.PerCredit > 0.f);
		TestTrue(TEXT("rank ladder exists"), D.RankThresholds.Num() >= 5);
		TestEqual(TEXT("one name per rank"), D.RankNames.Num(), D.RankThresholds.Num() + 1);
		bool bRising = true;
		for (int32 I = 0; I < D.RankThresholds.Num(); ++I) bRising &= D.RankThresholds[I] > (I ? D.RankThresholds[I - 1] : 0);
		TestTrue(TEXT("rank thresholds rise"), bRising);
		TestEqual(TEXT("every threshold is reachable"), FRobotRewards::Rank(D, 2000000000LL), D.RankThresholds.Num());
	}
	return true;
}
#endif
