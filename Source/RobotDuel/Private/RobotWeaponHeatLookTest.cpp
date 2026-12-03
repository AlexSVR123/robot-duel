#include "RobotWeaponHeatLook.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotWeaponHeatLookTest, "RobotDuel.Weapons.HeatPresentation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotWeaponHeatLookTest::RunTest(const FString&)
{
	FRobotDuelData Data; FString Json;
	if (!TestTrue(TEXT("actual weapon catalogue loads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json")))
		&& FJsonObjectConverter::JsonObjectStringToUStruct(Json, &Data, 0, 0))) return false;
	for (const auto& Entry : Data.Weapons)
	{
		const auto& Def = Entry.Value;
		for (float Invalid : {0.f, -1.f, std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()})
		{
			const auto S = FRobotWeaponHeatLook::Sample(Def, Invalid);
			TestTrue(Entry.Key + TEXT(": cold/invalid heat produces no visual load"), S.SourceHeat == 0.f && S.Strength == 0.f && S.SizeM == 0.f && S.Glow == 0.f && S.Life == 0.f);
		}
		FRobotWeaponHeatLook Previous; bool Monotonic = true, Bounded = true;
		for (int32 I = 0; I <= 100; ++I)
		{
			const auto S = FRobotWeaponHeatLook::Sample(Def, I / 100.f);
			Monotonic &= S.SourceHeat >= Previous.SourceHeat && S.Strength >= Previous.Strength && S.Glow >= Previous.Glow;
			Bounded &= FMath::IsFinite(S.SourceHeat) && FMath::IsFinite(S.SizeM) && FMath::IsFinite(S.Strength) && FMath::IsFinite(S.Glow) && FMath::IsFinite(S.Life) && FMath::IsFinite(S.RiseMs)
				&& S.SourceHeat >= 0.f && S.SourceHeat <= 1.f && S.Glow >= 0.f && S.Glow <= 1.f && S.Strength >= 0.f && S.Strength <= .12f;
			if (S.Strength > 0.f) Bounded &= S.SizeM >= .6f && S.SizeM <= 1.5f && S.Life > 0.f && S.Life < .7f && S.RiseMs > 0.f && S.RiseMs < 1.2f;
			Previous = S;
		}
		TestTrue(Entry.Key + TEXT(": heating never makes haze/glow run backwards"), Monotonic);
		TestTrue(Entry.Key + TEXT(": broad soft haze stays finite, short-lived and low-strength"), Bounded);
		const auto Full = FRobotWeaponHeatLook::Sample(Def, 1.f), Excess = FRobotWeaponHeatLook::Sample(Def, 100.f);
		TestTrue(Entry.Key + TEXT(": overrange heat cannot exceed the full-heat envelope"), Full.SourceHeat == Excess.SourceHeat && Full.Strength == Excess.Strength && Full.SizeM == Excess.SizeM && Full.Glow == Excess.Glow);
	}
	const auto Bullet = FRobotWeaponHeatLook::Sample(Data.Weapons.FindChecked(TEXT("mg")), .75f);
	const auto Plasma = FRobotWeaponHeatLook::Sample(Data.Weapons.FindChecked(TEXT("plasmaL")), .75f);
	TestTrue(TEXT("equal thermal fractions retain distinct source loads: plasma exceeds MG in heat, breadth and haze strength"),
		Plasma.SourceHeat > Bullet.SourceHeat && Plasma.SizeM > Bullet.SizeM && Plasma.Strength > Bullet.Strength && Plasma.Glow > Bullet.Glow);
	for (const TCHAR* Kind : {TEXT("beam"), TEXT("rail"), TEXT("arc"), TEXT("flame")})
	{
		FWeaponDef Def; Def.Kind = Kind; const auto S = FRobotWeaponHeatLook::Sample(Def, .75f);
		TestTrue(FString(Kind) + TEXT(": its authored hot surface is distinct from a ballistic receiver"), S.SourceHeat > Bullet.SourceHeat && S.Strength > Bullet.Strength);
	}
	FWeaponDef Rocket; Rocket.Kind = TEXT("rocket");
	TestTrue(TEXT("a hot rocket launcher has a lower sustained surface load than a hot MG"), FRobotWeaponHeatLook::Sample(Rocket, .75f).SourceHeat < Bullet.SourceHeat);
	return true;
}
#endif
