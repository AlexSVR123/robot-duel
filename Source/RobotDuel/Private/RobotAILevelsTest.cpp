// Issue #145, checked without a world (docs/AI.md, "Levels"): the three bot levels are ordered in aim and in how they go
// after the map's goals, Rookie is the one that lacks precision and is slow to its goals, and a level's goal pacing does
// what it says. Whether Rookie then loses to Veteran is the tactical stand's TL01 (docs/TACTICS.md, "Level ladder").
#include "RobotAIController.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotDuelData.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotAILevelsTest, "RobotDuel.AI.Levels", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotAILevelsTest::RunTest(const FString&)
{
	using Ai = ARobotAIController;

	// ---- goal pacing, on made-up levels
	const FAIDef Neutral;
	TestTrue(TEXT("the code's defaults change nothing: a decision every 0.5 s, at full throttle"),
		FMath::IsNearlyEqual(Ai::GoalThinkOf(Neutral), 0.5f) && Ai::GoalPaceOf(Neutral) == 1.f && Ai::PaceFor(Neutral, true, false, false) == 1.f);
	FAIDef Slow;
	Slow.GoalThink = 2.f; Slow.GoalPace = 0.8f;
	TestTrue(TEXT("walking to a map goal with no enemy in sight goes at the level's pace"), FMath::IsNearlyEqual(Ai::PaceFor(Slow, true, false, false), 0.8f));
	TestTrue(TEXT("... with an enemy in sight, while fleeing, or with no map goal: full throttle"),
		Ai::PaceFor(Slow, true, true, false) == 1.f && Ai::PaceFor(Slow, true, false, true) == 1.f && Ai::PaceFor(Slow, false, false, false) == 1.f);
	FAIDef Wild;
	Wild.GoalThink = 30.f; Wild.GoalPace = 0.1f;
	TestTrue(TEXT("pacing stays within what the AI can carry out: at most 4 s between decisions, at least 0.6 throttle"),
		FMath::IsNearlyEqual(Ai::GoalThinkOf(Wild), 4.f) && FMath::IsNearlyEqual(Ai::GoalPaceOf(Wild), 0.6f));
	Wild.GoalThink = 0.f; Wild.GoalPace = 3.f;
	TestTrue(TEXT("... and never more often than every 0.5 s or above full throttle"), FMath::IsNearlyEqual(Ai::GoalThinkOf(Wild), 0.5f) && Ai::GoalPaceOf(Wild) == 1.f);

	// ---- the shipped levels
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("game data loads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	const FAIDef* Rookie = D.Ai.Find(TEXT("easy"));
	const FAIDef* Veteran = D.Ai.Find(TEXT("normal"));
	const FAIDef* Ace = D.Ai.Find(TEXT("hard"));
	if (!TestTrue(TEXT("Rookie, Veteran and Ace are DATA.ai easy, normal and hard"), Rookie && Veteran && Ace)) return false;
	TestTrue(TEXT("their names"), Rookie->Name == TEXT("Rookie") && Veteran->Name == TEXT("Veteran") && Ace->Name == TEXT("Ace"));

	// aim: each level is less precise than the one above it, and Rookie by far the least
	TestTrue(TEXT("aim error grows down the ladder"), Ace->AimError < Veteran->AimError && Veteran->AimError < Rookie->AimError);
	TestTrue(*FString::Printf(TEXT("Rookie's aim error (%.2f) is at least twice Veteran's (%.2f)"), Rookie->AimError, Veteran->AimError), Rookie->AimError >= 2.f * Veteran->AimError);
	TestTrue(TEXT("Rookie leads no moving target and aims only at the torso"), Rookie->Lead == 0.f && Rookie->ZoneSmart == 0.f);
	TestTrue(TEXT("Rookie settles slowest after a sighting and blooms most on the move"),
		Rookie->SettleAmp > Veteran->SettleAmp && Rookie->SettleTime > Veteran->SettleTime && Rookie->MoveBloom > Veteran->MoveBloom);
	TestTrue(TEXT("at the same moment of a fight Rookie's spread is wider than Veteran's"),
		Rookie->AimError * Ai::AimSpreadScale(*Rookie, 0.5f, 1.f, 0.5f) > 2.f * Veteran->AimError * Ai::AimSpreadScale(*Veteran, 0.5f, 1.f, 0.5f));

	// map goals: only Rookie is slower; Veteran and Ace keep the pace they had
	TestTrue(TEXT("Rookie decides about the map less often and walks to its goals more slowly"),
		Ai::GoalThinkOf(*Rookie) > Ai::GoalThinkOf(*Veteran) && Ai::GoalPaceOf(*Rookie) < 1.f);
	for (const FAIDef* L : { Veteran, Ace })
		TestTrue(*FString::Printf(TEXT("%s keeps a decision every 0.5 s at full throttle"), *L->Name), FMath::IsNearlyEqual(Ai::GoalThinkOf(*L), 0.5f) && Ai::GoalPaceOf(*L) == 1.f);
	return true;
}
#endif
