// Hit feedback (issue #146): the rules behind the damage count, bursts, kill runs, streaks and holding the line, the
// hidden settings rows, and the announcer's lines on disk. RobotHitCallouts.h.
#include "RobotHitCallouts.h"
#include "RobotAnnouncer.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "HAL/IConsoleManager.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotHitCounterRulesTest, "RobotDuel.HitFeedback.Counter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotHitCounterRulesTest::RunTest(const FString&)
{
	FRobotHitTuning T; // the defaults: hold 2 s, fade 1 s, bursts 120/200/300 inside 1 s
	FRobotDamageCount C;
	TestEqual(TEXT("an empty count is not shown"), C.Visibility(0., T.Hold, T.Fade), 0.f);
	TestEqual(TEXT("a small hit calls no burst"), C.Add(20.f, 10., T), 0);
	TestEqual(TEXT("the total is the hit"), C.Total, 20.f);
	TestEqual(TEXT("the count holds for the hold time"), C.Visibility(11.9, T.Hold, T.Fade), 1.f);
	TestTrue(TEXT("then it fades"), FMath::IsNearlyEqual(C.Visibility(12.5, T.Hold, T.Fade), .5f, .001f));
	TestEqual(TEXT("and is gone after the fade"), C.Visibility(13.1, T.Hold, T.Fade), 0.f);
	// a hit while it fades brings the same count back
	C.Add(15.f, 12.6, T);
	TestEqual(TEXT("a hit while it fades keeps adding to the same count"), C.Total, 35.f);
	TestEqual(TEXT("and shows it fully again"), C.Visibility(12.7, T.Hold, T.Fade), 1.f);
	// once it is gone, the next hit starts again
	C.Shown = 35.f;
	C.Add(5.f, 20., T);
	TestEqual(TEXT("after it has faded out a new count starts"), C.Total, 5.f);
	TestEqual(TEXT("the shown figure rolls up from zero again"), C.Shown, 0.f);
	TestFalse(TEXT("nonsense amounts are ignored"), C.Add(-3.f, 20.1, T) != 0 || C.Add(std::numeric_limits<float>::quiet_NaN(), 20.2, T) != 0 || C.Total != 5.f);

	// bursts: the damage inside the sliding window, each tier once per count
	FRobotDamageCount B;
	TestEqual(TEXT("60 in the window is no burst"), B.Add(60.f, 1., T), 0);
	TestEqual(TEXT("120 in the window reaches tier 1"), B.Add(60.f, 1.5, T), 1);
	TestEqual(TEXT("staying at tier 1 does not call it again"), B.Add(10.f, 1.6, T), 0);
	TestEqual(TEXT("only the window counts: the first hit has left it"), B.Windowed(2.2, T.BurstWindow), 70.f);
	TestEqual(TEXT("tier 1 is not called twice in one count"), B.Add(60.f, 2.3, T), 0);
	TestEqual(TEXT("a jump straight past tier 2 calls tier 3"), B.Add(200.f, 2.4, T), 3);
	TestEqual(TEXT("tier 3 is not called twice in one count"), B.Add(400.f, 2.5, T), 0);
	TestEqual(TEXT("the tiers of a windowed figure"), FRobotDamageCount::TierOf(199.f, T) * 10 + FRobotDamageCount::TierOf(200.f, T), 12);
	TestEqual(TEXT("heat is cold at zero"), FRobotDamageCount::Heat(0.f, T), 0.f);
	TestTrue(TEXT("heat reaches 1 at tier 1"), FMath::IsNearlyEqual(FRobotDamageCount::Heat(120.f, T), 1.f, .001f));
	TestTrue(TEXT("heat lies between tiers between them"), FMath::IsNearlyEqual(FRobotDamageCount::Heat(160.f, T), 1.5f, .001f));
	TestEqual(TEXT("heat stops at 3"), FRobotDamageCount::Heat(5000.f, T), 3.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotHitKillRulesTest, "RobotDuel.HitFeedback.KillsAndStreaks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotHitKillRulesTest::RunTest(const FString&)
{
	FRobotHitTuning T; // multi-kill window 4 s, streaks 3/5/7
	FRobotKillChain K;
	TestEqual(TEXT("a first kill is a single"), K.Kill(10., T.MultiWindow), 1);
	TestEqual(TEXT("a second inside the window is a double"), K.Kill(13., T.MultiWindow), 2);
	TestEqual(TEXT("the window runs from the last kill"), K.Kill(16.5, T.MultiWindow), 3);
	TestEqual(TEXT("a kill after the window starts a new run"), K.Kill(30., T.MultiWindow), 1);
	TestEqual(TEXT("the streak counts every kill without dying"), K.Streak, 4);
	K.Died();
	TestEqual(TEXT("dying ends the streak"), K.Streak, 0);
	TestEqual(TEXT("and the run"), K.Kill(31., T.MultiWindow), 1);

	TestEqual(TEXT("no streak callout before the first threshold"), FRobotKillChain::StreakTier(2, T), 0);
	TestEqual(TEXT("HEAVY METAL at 3"), FRobotKillChain::StreakTier(3, T), 1);
	TestEqual(TEXT("nothing at 4"), FRobotKillChain::StreakTier(4, T), 0);
	TestEqual(TEXT("WAR MACHINE at 5"), FRobotKillChain::StreakTier(5, T), 2);
	TestEqual(TEXT("DOOMSDAY at 7"), FRobotKillChain::StreakTier(7, T), 3);
	TestEqual(TEXT("not at 8"), FRobotKillChain::StreakTier(8, T), 0);
	TestEqual(TEXT("DOOMSDAY again two kills later"), FRobotKillChain::StreakTier(9, T), 3);
	TestEqual(TEXT("and again"), FRobotKillChain::StreakTier(11, T), 3);
	TestEqual(TEXT("headline follows the tier"), FRobotHitCallouts::Headline(ERobotHitEvent::Streak, 9, T), FString(TEXT("DOOMSDAY")));
	TestEqual(TEXT("a double is DOUBLE SCRAP"), FRobotHitCallouts::Headline(ERobotHitEvent::Kill, 2, T), FString(TEXT("DOUBLE SCRAP")));
	TestEqual(TEXT("five in a run is still the top word"), FRobotHitCallouts::Headline(ERobotHitEvent::Kill, 5, T), FString(TEXT("SCRAP STORM")));
	TestTrue(TEXT("a bigger run outranks a smaller one in the announcer's queue"),
		FRobotHitCallouts::Priority(ERobotHitEvent::Kill, 3) > FRobotHitCallouts::Priority(ERobotHitEvent::Kill, 2)
		&& FRobotHitCallouts::Priority(ERobotHitEvent::Kill, 2) > FRobotHitCallouts::Priority(ERobotHitEvent::FirstKill, 1)
		&& FRobotHitCallouts::Priority(ERobotHitEvent::Victory, 0) > FRobotHitCallouts::Priority(ERobotHitEvent::Kill, 4));
	TestTrue(TEXT("a plain kill outranks the hits that led to it"),
		FRobotHitCallouts::Priority(ERobotHitEvent::Kill, 1) > FRobotHitCallouts::Priority(ERobotHitEvent::Burst, 3)
		&& FRobotHitCallouts::Priority(ERobotHitEvent::Kill, 1) > FRobotHitCallouts::Priority(ERobotHitEvent::Disarmed, 0));
	TestTrue(TEXT("stamps are bursts and parts, not match moments"),
		FRobotHitCallouts::IsStamp(ERobotHitEvent::Burst) && FRobotHitCallouts::IsStamp(ERobotHitEvent::CockpitBreach)
		&& !FRobotHitCallouts::IsStamp(ERobotHitEvent::Kill) && !FRobotHitCallouts::IsStamp(ERobotHitEvent::PointTaken));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotHitHeldLineTest, "RobotDuel.HitFeedback.HeldTheLine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotHitHeldLineTest::RunTest(const FString&)
{
	FRobotHitTuning T; // three attackers inside 8 s, then 4 quiet seconds
	int32 A = 0, B = 0, C = 0;
	FRobotOutnumbered O;
	O.Hit(&A, 1., T);
	O.Hit(&A, 2., T);
	O.Hit(&B, 3., T);
	TestFalse(TEXT("two attackers, one of them twice, are not three"), O.bArmed);
	TestEqual(TEXT("nothing to report while it is not armed"), O.Check(20., T), 0);
	TestEqual(TEXT("a quiet spell forgets the old attackers"), O.Attackers.Num(), 0);
	O.Hit(&A, 30., T);
	O.Hit(&B, 31., T);
	O.Hit(&C, 37.5, T);
	TestTrue(TEXT("three different attackers inside the window arm it"), O.bArmed);
	TestEqual(TEXT("still under fire: not held yet"), O.Check(39., T), 0);
	TestEqual(TEXT("quiet long enough: held off three"), O.Check(41.6, T), 3);
	TestFalse(TEXT("and it starts again"), O.bArmed || O.Attackers.Num() > 0);
	O.Hit(&A, 50., T);
	O.Hit(&B, 51., T);
	O.Hit(&C, 59.5, T);
	TestFalse(TEXT("an attacker who left the window does not count"), O.bArmed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotHitTuningRowsTest, "RobotDuel.HitFeedback.DevSettings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotHitTuningRowsTest::RunTest(const FString&)
{
	// every row is saved as it is changed: put back what the developer had
	float Before[int32(ERobotHitTune::Count)];
	for (int32 R = 0; R < int32(ERobotHitTune::Count); ++R) Before[R] = FRobotHitTuning::Get(ERobotHitTune(R));
	ON_SCOPE_EXIT { for (int32 R = 0; R < int32(ERobotHitTune::Count); ++R) FRobotHitTuning::Set(ERobotHitTune(R), Before[R]); };

	for (int32 R = 0; R < int32(ERobotHitTune::Count); ++R)
	{
		const ERobotHitTune Row = ERobotHitTune(R);
		TestTrue(FString::Printf(TEXT("row %d has a label, a hint and a console variable"), R),
			!FRobotHitTuning::Label(Row).IsEmpty() && !FRobotHitTuning::Hint(Row).IsEmpty() && FRobotHitTuning::ConsoleName(Row).StartsWith(TEXT("rd.Hits.")));
		TestNotNull(*FString::Printf(TEXT("%s is a console variable"), *FRobotHitTuning::ConsoleName(Row)),
			IConsoleManager::Get().FindConsoleVariable(*FRobotHitTuning::ConsoleName(Row)));
	}
	const FRobotHitTuning Defaults;
	FRobotHitTuning::Set(ERobotHitTune::Burst1, Defaults.Burst[0]);
	TestEqual(TEXT("the default burst tier 1 reads back"), FRobotHitTuning::Get(ERobotHitTune::Burst1), Defaults.Burst[0]);
	FRobotHitTuning::Step(ERobotHitTune::Burst1, 1);
	TestEqual(TEXT("a step up adds one step"), FRobotHitTuning::Get(ERobotHitTune::Burst1), Defaults.Burst[0] + 10.f);
	FRobotHitTuning::Set(ERobotHitTune::Burst1, 123.f);
	FRobotHitTuning::Step(ERobotHitTune::Burst1, -1);
	TestEqual(TEXT("a value off the grid snaps onto it"), FRobotHitTuning::Get(ERobotHitTune::Burst1), 110.f);
	FRobotHitTuning::Set(ERobotHitTune::Burst1, 1.e9f);
	TestEqual(TEXT("values are held inside the row's range"), FRobotHitTuning::Get(ERobotHitTune::Burst1), 2000.f);
	TestEqual(TEXT("and reach the rules"), FRobotHitTuning::Current().Burst[0], 2000.f);

	FRobotHitTuning::Set(ERobotHitTune::CounterPlace, 0.f);
	TestEqual(TEXT("the counter starts over the enemy"), FRobotHitTuning::Current().Place, ERobotCounterPlace::OverEnemy);
	FRobotHitTuning::Step(ERobotHitTune::CounterPlace, 1);
	TestEqual(TEXT("next: above the crosshair"), FRobotHitTuning::Current().Place, ERobotCounterPlace::AboveCrosshair);
	FRobotHitTuning::Step(ERobotHitTune::CounterPlace, 1);
	TestEqual(TEXT("next: off"), FRobotHitTuning::Current().Place, ERobotCounterPlace::Off);
	FRobotHitTuning::Step(ERobotHitTune::CounterPlace, 1);
	TestEqual(TEXT("and round again"), FRobotHitTuning::Current().Place, ERobotCounterPlace::OverEnemy);
	FRobotHitTuning::Step(ERobotHitTune::CounterPlace, -1);
	TestEqual(TEXT("backwards from the first is the last"), FRobotHitTuning::Current().Place, ERobotCounterPlace::Off);
	TestEqual(TEXT("the shown value names the choice"), FRobotHitTuning::Value(ERobotHitTune::CounterPlace), FString(TEXT("Off")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotHitAnnouncerLinesTest, "RobotDuel.HitFeedback.AnnouncerLines",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotHitAnnouncerLinesTest::RunTest(const FString&)
{
	// every kind with a headline has its words, and every line the game can ask for is on disk (Tools/make_announcer.py)
	const FRobotHitTuning T;
	TSet<FString> Asked;
	for (int32 K = 1; K < int32(ERobotHitEvent::Max); ++K)
		for (const int32 Count : { 0, 1, 2, 3, 4, 5, 7, 9 })
		{
			const ERobotHitEvent Kind = ERobotHitEvent(K);
			TestFalse(FString::Printf(TEXT("kind %d has a headline"), K), FRobotHitCallouts::Headline(Kind, Count, T).IsEmpty());
			const FString Id = FRobotHitCallouts::VoiceLine(Kind, Count, T);
			if (!Id.IsEmpty()) Asked.Add(Id);
		}
	TestTrue(TEXT("a light burst is text only"), FRobotHitCallouts::VoiceLine(ERobotHitEvent::Burst, 1, T).IsEmpty());
	TestEqual(TEXT("the game asks for 24 different lines"), Asked.Num(), 24);
	for (const FString& Id : Asked)
	{
		TestTrue(FString::Printf(TEXT("announcer line %s is on disk"), *Id), FRobotAnnouncer::HasLine(Id));
		const float Spoken = FRobotAnnouncer::SpokenSeconds(Id);
		TestTrue(FString::Printf(TEXT("announcer line %s is short (%.2f s of speech)"), *Id, Spoken), Spoken > .15f && Spoken < 1.6f);
	}
	return true;
}

#endif
