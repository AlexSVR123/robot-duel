#include "RobotRewards.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotRewardsTest, "RobotDuel.Profile.Rewards", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotRewardsTest::RunTest(const FString&)
{
	// ---- fixed rules, so the formula is checked apart from tuning ----
	FRewardRules R;
	R.Win = 350.f; R.Loss = 120.f; R.PerScore = 2.f;
	R.Recognition.MinPilots = 4; R.Recognition.First = 0.15f; R.Recognition.Second = 0.1f; R.Recognition.Third = 0.05f;
	R.Recognition.PerAward = 0.03f; R.Recognition.MaxAwards = 4;
	R.SalvageWar.WinPerMinute = 100.f; R.SalvageWar.LossPerMinute = 35.f; R.SalvageWar.MaxMinutes = 20.f; R.SalvageWar.PerScore = 3.f;
	R.SectorControl = R.SalvageWar;
	R.SectorControl.PerScore = 2.5f;
	R.RankThresholds = { 100, 300 };
	R.RankNames = { TEXT("Recruit"), TEXT("Cadet"), TEXT("Pilot") };

	// the pilot's row on the results table: 400 points, first of six, two awards; damage and kills only reach the
	// experience through the score
	FRobotMatchResult M;
	M.Damage = 1000.f; M.Parts = 3; M.Kills = 4; M.Captures = 2; M.Seconds = 600.f;
	M.Score = 400.f; M.Place = 1; M.Pilots = 6; M.Awards = 2;

	// arena: the result, twice the score, then 15% of that for first place and 3% for each award
	M.Mode = ERobotRewardMode::Arena; M.bWon = true;
	TArray<FRobotRewardLine> Lines;
	TestEqual(TEXT("arena win"), FRobotRewards::Experience(R, M, &Lines), 350 + 800 + 120 + 48);
	int32 Sum = 0; for (const FRobotRewardLine& L : Lines) Sum += L.Experience;
	TestEqual(TEXT("lines add up to the total"), Sum, 1318);
	TestTrue(TEXT("one line each: result, score, place, awards"), Lines.Num() == 4 && Lines[1].Label == TEXT("Match score") && Lines[1].Experience == 800 && Lines[2].Label == TEXT("1st place"));
	M.bWon = false;
	TestEqual(TEXT("arena loss: the same play, a smaller result"), FRobotRewards::Experience(R, M), 120 + 800 + 120 + 48);
	M.bWon = true; M.Place = 2;
	TestEqual(TEXT("second place"), FRobotRewards::Experience(R, M), 350 + 800 + 80 + 48);
	M.Place = 3;
	TestEqual(TEXT("third place"), FRobotRewards::Experience(R, M), 350 + 800 + 40 + 48);
	M.Place = 4; M.Awards = 9;
	TestEqual(TEXT("no place bonus past third; awards count up to the cap"), FRobotRewards::Experience(R, M), 350 + 800 + 96);
	M.Place = 1; M.Awards = 2; M.Pilots = 2;
	TestEqual(TEXT("a duel has no recognition: first place there only repeats the result"), FRobotRewards::Experience(R, M), 350 + 800);
	M.Pilots = 6;

	// large maps: the result by the minute, their own rate per point
	M.Mode = ERobotRewardMode::SalvageWar; M.bWon = true;
	TestEqual(TEXT("salvage war win"), FRobotRewards::Experience(R, M), 1000 + 1200 + 180 + 72);
	M.bWon = false;
	TestEqual(TEXT("salvage war loss"), FRobotRewards::Experience(R, M), 350 + 1200 + 180 + 72);
	M.Mode = ERobotRewardMode::SectorControl; M.bWon = true;
	TestEqual(TEXT("sector control: its own rate"), FRobotRewards::Experience(R, M), 1000 + 1000 + 150 + 60);

	// a stalled match cannot be farmed for the result, and nothing can go negative or break on a bad number
	M.Seconds = 7200.f; M.Score = 0.f;
	TestEqual(TEXT("result stops at the minute cap"), FRobotRewards::Experience(R, M), 2000);
	M.Seconds = -5.f; M.Score = -100.f;
	TestEqual(TEXT("no negative experience"), FRobotRewards::Experience(R, M), 0);
	M.Mode = ERobotRewardMode::Arena; M.Score = std::numeric_limits<float>::quiet_NaN();
	TestEqual(TEXT("a bad score pays only the result"), FRobotRewards::Experience(R, M), 350);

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
		TestTrue(TEXT("every mode pays for the match score"), D.PerScore > 0.f && D.SalvageWar.PerScore > 0.f && D.SectorControl.PerScore > 0.f);
		const FRewardRecognition& Rec = D.Recognition;
		TestTrue(TEXT("places pay in order"), Rec.First >= Rec.Second && Rec.Second >= Rec.Third && Rec.Third >= 0.f);
		TestTrue(TEXT("recognition stays a small part of the score experience (at most 30%)"), Rec.PerAward >= 0.f && Rec.MaxAwards >= 0 && Rec.First + Rec.PerAward * Rec.MaxAwards <= 0.3f);
		TestTrue(TEXT("recognition needs a real table, never a duel"), Rec.MinPilots >= 3);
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
