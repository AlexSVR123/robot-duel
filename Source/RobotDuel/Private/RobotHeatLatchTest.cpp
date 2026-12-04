// Issue #121, checked without a world (docs/DEVELOPMENT_NOTES.md, "Heat and weapon loss you can read at a distance";
// docs/AI.md, "Aim"): the overheat latch on a gun (rules.overheatResume), and the AI's aim spread while it settles after
// a sighting and while it moves, with the shipped numbers for each AI level read from Content/Data/RobotDuelData.json.
#include "RobotPawn.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotAIController.h"
#include "RobotDuelData.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	/** A gun with an authored heat store: 20 a pulse, 100 of store, cooling 10/s. */
	FRobotWeapon LatchTestGun(float Resume)
	{
		FRobotWeapon W;
		W.Fit.Def.Heat = 20.f; W.Fit.Def.LocalHeatCapacity = 100.f; W.Fit.Def.LocalCoolingRate = 10.f;
		W.Fit.Def.ShotRecovery = 0.f; W.Fit.Def.Salvo = 1; W.Fit.Mult = 1.f;
		W.HeatResume = Resume;
		return W;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotHeatLatchTest, "RobotDuel.Heat.Latch", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotHeatLatchTest::RunTest(const FString&)
{
	// ---- without the latch a lock is a throttle: one pulse of cooling unlocks
	{
		FRobotWeapon W = LatchTestGun(0.f);
		W.LocalHeat = 80.f; W.AddShotHeat();
		TestTrue(TEXT("throttle: the shot that fills the store locks the gun"), W.bThermalLocked && !W.bHeatLatched);
		W.CoolWeapon(2.f + 0.001f);
		TestTrue(TEXT("throttle: it unlocks once one pulse fits"), !W.bThermalLocked && W.HasShotHeatRoom());
	}
	// ---- with rules.overheatResume = 0.35 the same shot latches it until 35% heat
	{
		FRobotWeapon W = LatchTestGun(0.35f);
		W.LocalHeat = 60.f; W.AddShotHeat();
		TestTrue(TEXT("latch: a shot that leaves room for the next pulse does not latch"), !W.bHeatLatched && W.HasShotHeatRoom());
		W.AddShotHeat();
		TestTrue(TEXT("latch: the shot that leaves no room for the next pulse latches the gun"), W.bHeatLatched && W.bThermalLocked);
		TestTrue(TEXT("latch: it unlocks at 35 of 100"), FMath::IsNearlyEqual(W.LatchHeat(), 35.f) && W.LatchBites());
		W.CoolWeapon(2.f);
		TestTrue(TEXT("latch: still locked after one pulse of cooling"), W.bThermalLocked && !W.HasShotHeatRoom() && FMath::IsNearlyEqual(W.LocalHeat, 80.f));
		TestTrue(TEXT("latch: the wait shown is the time to the resume heat"), FMath::IsNearlyEqual(W.HeatWaitSeconds(), 4.5f, 0.001f));
		W.CoolWeapon(4.5f + 0.001f);
		TestTrue(TEXT("latch: it releases at the resume heat"), !W.bHeatLatched && !W.bThermalLocked && W.HasShotHeatRoom());
		W.LocalHeat = 90.f; W.bHeatLatched = true; W.HeatResume = 0.f; W.CoolWeapon(0.001f);
		TestTrue(TEXT("latch: turning the rule off mid-fight releases a latched gun to the throttle"), !W.bHeatLatched);
	}
	// ---- a gun that holds barely more than one pulse unlocks when its next shot fits, latch or not
	{
		FRobotWeapon W = LatchTestGun(0.35f);
		W.Fit.Def.LocalHeatCapacity = 25.f;
		TestTrue(TEXT("one-pulse store: the latch costs nothing extra"), !W.LatchBites() && FMath::IsNearlyEqual(W.LatchHeat(), 5.f));
	}

	// ---- aim spread: settling after a sighting, and moving
	FAIDef Level;
	Level.SettleAmp = 2.f; Level.SettleTime = 0.7f; Level.MoveBloom = 0.5f;
	TestTrue(TEXT("spread: settled and standing is the level's own aim error"), FMath::IsNearlyEqual(ARobotAIController::AimSpreadScale(Level, 10.f, 1.f, 0.f), 1.f, 0.01f));
	TestTrue(TEXT("spread: a full jump just after a sighting triples it"), FMath::IsNearlyEqual(ARobotAIController::AimSpreadScale(Level, 0.f, 1.f, 0.f), 3.f, 0.001f));
	TestTrue(TEXT("spread: the target where the aim already was costs no settling"), FMath::IsNearlyEqual(ARobotAIController::AimSpreadScale(Level, 0.f, 0.f, 0.f), 1.f, 0.001f));
	TestTrue(TEXT("spread: it settles with its time constant"), FMath::IsNearlyEqual(ARobotAIController::AimSpreadScale(Level, 0.7f, 1.f, 0.f), 1.f + 2.f / UE_EULERS_NUMBER, 0.001f));
	TestTrue(TEXT("spread: moving at full speed adds moveBloom"), FMath::IsNearlyEqual(ARobotAIController::AimSpreadScale(Level, 10.f, 0.f, 1.f), 1.5f, 0.01f));
	const FAIDef Neutral;
	TestTrue(TEXT("spread: the code's defaults change nothing"), FMath::IsNearlyEqual(ARobotAIController::AimSpreadScale(Neutral, 0.f, 1.f, 1.f), 1.f) && Neutral.PeekReaction == 1.f);

	// ---- the shipped numbers
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("game data loads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	TestTrue(TEXT("data: the latch is on (rules.overheatResume in (0, 1))"), D.Rules.OverheatResume > 0.f && D.Rules.OverheatResume < 1.f);
	for (const TCHAR* Id : { TEXT("easy"), TEXT("normal"), TEXT("hard") })
	{
		const FAIDef* A = D.Ai.Find(Id);
		if (!TestNotNull(*FString::Printf(TEXT("data: AI level %s"), Id), A)) continue;
		TestTrue(*FString::Printf(TEXT("data: %s has a prepared shot, aim settling and movement bloom"), Id),
			A->PeekReaction > 0.f && A->PeekReaction < 1.f && A->SettleAmp > 0.f && A->SettleTime > 0.f && A->MoveBloom > 0.f);
	}
	const FAIDef* Easy = D.Ai.Find(TEXT("easy"));
	const FAIDef* Hard = D.Ai.Find(TEXT("hard"));
	if (Easy && Hard)
		TestTrue(TEXT("data: a better pilot settles faster and reacts faster when prepared"), Hard->SettleTime < Easy->SettleTime && Hard->SettleAmp < Easy->SettleAmp && Hard->PeekReaction < Easy->PeekReaction);
	return true;
}
#endif
