// Balance (docs/BALANCE.md): the load-time fusion compression keeps every fusion a step up from its inputs, also once MK
// levels apply, and switched off it gives back the authored numbers.
#include "RobotDuelData.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotBalanceFusionTest, "RobotDuel.Balance.Fusion", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotBalanceFusionTest::RunTest(const FString&)
{
	using FData = URobotDuelDataSubsystem;
	FString Json;
	FRobotDuelData Authored;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &Authored, 0, 0))) return false;

	FRobotDuelData D = Authored;
	FData::CompressFusionGains(D);
	TestTrue(TEXT("the data turns the compression on"), D.FusionRules.GainKeep < 1.f);
	TestTrue(TEXT("the compression leaves the MK rates as authored"), D.Weapons.FindChecked(TEXT("laser")).AuthoredLowDps == 1 && D.Weapons.FindChecked(TEXT("lance")).AuthoredLowDps == 0);
	int32 Weaker = 0;
	for (const FFusionRecipe& F : D.Fusions)
	{
		const FWeaponDef* R = D.Weapons.Find(F.Result);
		const FWeaponDef* A = D.Weapons.Find(F.A);
		const FWeaponDef* B = D.Weapons.Find(F.B);
		if (!TestTrue(*FString::Printf(TEXT("recipe %s + %s -> %s names real guns"), *F.A, *F.B, *F.Result), R && A && B)) continue;
		const float In = FMath::Max(FData::WeaponDps(*A), FData::WeaponDps(*B));
		TestTrue(*FString::Printf(TEXT("%s + %s -> %s does at least MinGain more than its stronger input"), *F.A, *F.B, *F.Result), FData::WeaponDps(*R) >= In * D.FusionRules.MinGain - .01f);
		// both inputs at one level and the fused gun at FusedLevel (one MK lower): never weaker than the stronger input
		for (int32 Level = 1; Level <= D.Upgrades.MaxLevel; ++Level)
		{
			FItemState Input, Fused;
			Input.Level = Level;
			Fused.Level = FData::FusedLevel(D, Level, Level);
			const float InAtLevel = FMath::Max(FData::WeaponDps(*A) * FData::WeaponDamageMult(D, *A, Input), FData::WeaponDps(*B) * FData::WeaponDamageMult(D, *B, Input));
			if (FData::WeaponDps(*R) * FData::WeaponDamageMult(D, *R, Fused) < InAtLevel * .999f)
			{
				AddError(FString::Printf(TEXT("%s + %s -> %s is weaker than its input at level %d"), *F.A, *F.B, *F.Result, Level));
				++Weaker;
				break;
			}
		}
	}
	TestEqual(TEXT("fusions weaker than an input at some MK level"), Weaker, 0);

	// the compression shrinks the gain: the median fused gun is well under its authored damage
	TArray<float> Scales;
	for (const TPair<FString, FWeaponDef>& W : D.Weapons)
		if (W.Value.FuseTier > 0) Scales.Add(W.Value.Damage / FMath::Max(.01f, Authored.Weapons.FindChecked(W.Key).Damage));
	Scales.Sort();
	TestTrue(TEXT("fused guns are compressed"), Scales.Num() > 0 && Scales[Scales.Num() / 2] < .9f);

	// switched off, every number is the authored one and the MK rate is decided by DPS as before
	FRobotDuelData Off = Authored;
	Off.FusionRules.GainKeep = Off.FusionRules.GainKeepHeavy = 1.f;
	FData::CompressFusionGains(Off);
	for (const TPair<FString, FWeaponDef>& W : Off.Weapons)
	{
		const FWeaponDef& Was = Authored.Weapons.FindChecked(W.Key);
		TestTrue(*FString::Printf(TEXT("%s keeps its authored damage and heat when the compression is off"), *W.Key), W.Value.Damage == Was.Damage && W.Value.Heat == Was.Heat && W.Value.AuthoredLowDps == -1);
	}
	return true;
}
#endif
