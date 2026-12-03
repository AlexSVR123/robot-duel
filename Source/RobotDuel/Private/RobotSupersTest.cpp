// Superpowers: the recharge clock (charges, action credit) and the data every frame's power is built from.
#include "RobotSuperClock.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotDuelTypes.h"
#include "RobotLocale.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotSuperClockTest, "RobotDuel.Supers.Clock", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotSuperClockTest::RunTest(const FString&)
{
	// one charge: real time alone, then banked seconds spent at most as fast again
	{
		float Cd = 10.f, Credit = 0.f; int32 Charges = 0;
		FRobotSuperClock::Step(1.f, 30.f, 1, 1.f, Cd, Charges, Credit);
		TestEqual(TEXT("time alone"), Cd, 9.f);
		FRobotSuperClock::Earn(200.f, 40.f, 10.f, Cd, Charges, 1, Credit);
		TestEqual(TEXT("200 damage dealt banks 5 s"), Credit, 5.f);
		FRobotSuperClock::Step(1.f, 30.f, 1, 1.f, Cd, Charges, Credit);
		TestEqual(TEXT("at most twice as fast"), Cd, 7.f);
		TestEqual(TEXT("one banked second spent"), Credit, 4.f);
		FRobotSuperClock::Earn(10000.f, 40.f, 10.f, Cd, Charges, 1, Credit);
		TestEqual(TEXT("the bank is capped"), Credit, 10.f);
		FRobotSuperClock::Step(10.f, 30.f, 1, 1.f, Cd, Charges, Credit);
		TestTrue(TEXT("ready"), FRobotSuperClock::Ready(Cd, Charges, 1));
		TestEqual(TEXT("ready clears what is left in the bank"), Credit, 0.f);
		FRobotSuperClock::Earn(400.f, 40.f, 10.f, Cd, Charges, 1, Credit);
		TestEqual(TEXT("nothing is banked while the power waits"), Credit, 0.f);
		FRobotSuperClock::Spend(30.f, 1, Cd, Charges);
		TestEqual(TEXT("use starts the full cooldown"), Cd, 30.f);
		TestFalse(TEXT("not ready after use"), FRobotSuperClock::Ready(Cd, Charges, 1));
	}
	// two charges (Afterburner dash): the second recharges while the first waits
	{
		float Cd = 12.f * 0.4f, Credit = 0.f; int32 Charges = 0;
		TestFalse(TEXT("starts empty"), FRobotSuperClock::Ready(Cd, Charges, 2));
		FRobotSuperClock::Step(4.8f, 12.f, 2, 1.f, Cd, Charges, Credit);
		TestEqual(TEXT("first charge"), Charges, 1);
		TestTrue(TEXT("one charge is ready"), FRobotSuperClock::Ready(Cd, Charges, 2));
		TestTrue(TEXT("second charge is on its way"), Cd > 11.f && Cd <= 12.f);
		FRobotSuperClock::Spend(12.f, 2, Cd, Charges);
		TestEqual(TEXT("spent"), Charges, 0);
		TestTrue(TEXT("the running clock is kept"), Cd > 11.f && Cd <= 12.f);
		FRobotSuperClock::Step(12.f, 12.f, 2, 1.f, Cd, Charges, Credit);
		FRobotSuperClock::Step(12.f, 12.f, 2, 1.f, Cd, Charges, Credit);
		TestEqual(TEXT("both charges back"), Charges, 2);
		TestTrue(TEXT("full"), FRobotSuperClock::Full(Cd, Charges, 2));
		FRobotSuperClock::Step(5.f, 12.f, 2, 1.f, Cd, Charges, Credit);
		TestEqual(TEXT("never more than two"), Charges, 2);
		FRobotSuperClock::Spend(12.f, 2, Cd, Charges);
		FRobotSuperClock::Spend(12.f, 2, Cd, Charges);
		TestEqual(TEXT("two dashes chained"), Charges, 0);
		TestEqual(TEXT("clock started on the first"), Cd, 12.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotSuperDataTest, "RobotDuel.Supers.Data", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotSuperDataTest::RunTest(const FString&)
{
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;

	TMap<FString, TArray<FString>> Users;
	for (const TPair<FString, FChassisDef>& Ch : D.Chassis)
	{
		TestTrue(*FString::Printf(TEXT("%s has a power that exists"), *Ch.Key), D.Supers.Contains(Ch.Value.SuperId));
		Users.FindOrAdd(Ch.Value.SuperId).Add(Ch.Key);
	}
	for (const TPair<FString, FSuperDef>& S : D.Supers)
	{
		TestTrue(*FString::Printf(TEXT("%s is flown by some frame"), *S.Key), Users.Contains(S.Key));
		TestTrue(*FString::Printf(TEXT("%s has a name, a description and a cooldown"), *S.Key), !S.Value.Name.IsEmpty() && !S.Value.Desc.IsEmpty() && S.Value.Cooldown > 0.f && S.Value.Charges >= 1);
	}
	// every frame has a power of its own
	for (const TPair<FString, TArray<FString>>& U : Users) TestEqual(*FString::Printf(TEXT("%s belongs to one frame"), *U.Key), U.Value.Num(), 1);
	TestEqual(TEXT("Heron is the Spotter"), D.Chassis.FindRef(TEXT("heron")).SuperId, FString(TEXT("spotter")));
	TestEqual(TEXT("Anvil slams"), D.Chassis.FindRef(TEXT("anvil")).SuperId, FString(TEXT("slam")));
	TestEqual(TEXT("Aegis raises the Bulwark"), D.Chassis.FindRef(TEXT("aegis")).SuperId, FString(TEXT("bulwark")));
	TestEqual(TEXT("Corvid throws a Decoy"), D.Chassis.FindRef(TEXT("corvid")).SuperId, FString(TEXT("decoy")));
	TestTrue(TEXT("Raider's dash has two charges"), D.Supers.FindRef(TEXT("dash")).Charges == 2);

	const FSuperDef Spot = D.Supers.FindRef(TEXT("spotter"));
	TestTrue(TEXT("spotter reaches, lasts and marks"), Spot.Range > 50.f && Spot.Time > 0.f && Spot.Mark > 1.f && Spot.Mark < 1.5f);
	const FSuperDef Slam = D.Supers.FindRef(TEXT("slam"));
	TestTrue(TEXT("slam hits, shoves, slows and cracks"), Slam.Radius > 0.f && Slam.Damage > 0.f && Slam.Shove > 0.f && Slam.Slow > 0.f && Slam.Slow < 1.f && Slam.SlowTime > 0.f && Slam.Crack > 0.f && Slam.Crack < 1.f && Slam.Windup > 0.f);
	const FSuperDef Wall = D.Supers.FindRef(TEXT("bulwark"));
	TestTrue(TEXT("bulwark has a size, a place, a life and a soak"), Wall.Width > 0.f && Wall.Height > 0.f && Wall.Ahead > 0.f && Wall.Time > 0.f && Wall.Soak > 0.f);
	const FSuperDef Copy = D.Supers.FindRef(TEXT("decoy"));
	TestTrue(TEXT("decoy lives, can be popped and fools some pilots"), Copy.Time > 0.f && Copy.Soak > 0.f && Copy.Fool > 0.f && Copy.Fool <= 1.f);
	const FSuperChargeRules& R = D.Rules.SuperCharge;
	TestTrue(TEXT("action credit is on and capped"), R.PerDealt > 0.f && R.PerTaken > 0.f && R.Boost > 0.f && R.Boost <= 1.f && R.Bank > 0.f);

	// every power reads in Russian
	const FString Was = FRobotLocale::Language();
	FRobotLocale::SetLanguage(TEXT("ru"));
	for (const TPair<FString, FSuperDef>& S : D.Supers)
	{
		TestNotEqual(*FString::Printf(TEXT("%s name in Russian"), *S.Key), FRobotLocale::Tr(S.Value.Name), S.Value.Name);
		TestNotEqual(*FString::Printf(TEXT("%s description in Russian"), *S.Key), FRobotLocale::Tr(S.Value.Desc), S.Value.Desc);
	}
	for (const TCHAR* Word : { TEXT("Spotted"), TEXT("Marked"), TEXT("Staggered") })
		TestNotEqual(*FString::Printf(TEXT("%s in Russian"), Word), FRobotLocale::Tr(Word), FString(Word));
	FRobotLocale::SetLanguage(Was);
	return true;
}
#endif
