// Kneeling's price and the AI's choice (RobotKneel.h): a robot stops before it goes down, going down and getting up take
// the frame's time with no gun fired, the legs hold the hull meanwhile, and a pilot kneels only behind cover that hides
// part of its hull, for a target some way off, and gets up when the target closes in, goes out of sight or round the cover.
#include "RobotKneel.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotDuelTypes.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotKneelClockTest, "RobotDuel.Kneel.Price", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotKneelClockTest::RunTest(const FString&)
{
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	const FChassisDef* Brawler = D.Chassis.Find(TEXT("brawler"));
	if (!TestNotNull(TEXT("the brawler frame is in the data"), Brawler)) return false;
	const FKneelDef K = Brawler->Kneel;
	TestTrue(FString::Printf(TEXT("the brawler kneels, and it takes time both ways (down %.2f s, up %.2f s)"), K.Down, K.Up), K.Down >= 0.4f && K.Up >= 0.4f);
	for (const auto& Frame : D.Chassis)
		TestTrue(Frame.Key + TEXT(": a frame that kneels also takes time to get up"), Frame.Value.Kneel.Down <= 0.f || Frame.Value.Kneel.Up > 0.f);

	const float Dt = 1.f / 60.f;
	// moving: it stops before it goes down
	{
		FRobotKneel P;
		P.Step(Dt, true, true, 3.f, K.Down, K.Up);
		TestTrue(TEXT("a robot still walking does not go down"), P.T == 0.f && !P.Holds());
		P.Step(Dt, true, true, FRobotKneel::StopMs * 0.5f, K.Down, K.Up);
		TestTrue(TEXT("once it has stopped it starts down"), P.T > 0.f && P.Holds() && P.bGoingDown);
	}
	// down: it takes the frame's Down seconds, with no gun fired, and the legs hold the hull from the first moment
	{
		FRobotKneel P;
		float T = 0.f, Firing = 0.f;
		while (!P.IsDown() && T < 10.f)
		{
			P.Step(Dt, true, true, 0.f, K.Down, K.Up);
			T += Dt;
			if (!P.InMotion()) Firing += Dt;
			TestTrue(TEXT("on the way down the legs hold the hull"), P.Holds());
		}
		TestTrue(FString::Printf(TEXT("going down takes the frame's time (%.2f s for %.2f s)"), T, K.Down), FMath::Abs(T - K.Down) <= 2.f * Dt);
		TestTrue(FString::Printf(TEXT("no gun fires on the way down (%.2f s free)"), Firing), Firing <= Dt * 1.01f);
		TestTrue(TEXT("down on both knees: the guns fire again and the pose is whole"), P.IsDown() && !P.InMotion() && FMath::IsNearlyEqual(P.Weight(), 1.f));
		// up: the frame's Up seconds, again with no gun fired; standing, the legs are free
		float Up = 0.f;
		while (P.Holds() && Up < 10.f)
		{
			P.Step(Dt, false, true, 0.f, K.Down, K.Up);
			Up += Dt;
		}
		TestTrue(FString::Printf(TEXT("getting up takes the frame's time (%.2f s for %.2f s)"), Up, K.Up), FMath::Abs(Up - K.Up) <= 2.f * Dt);
		TestTrue(TEXT("standing again: the legs are free and the pose is gone"), !P.Holds() && !P.InMotion() && P.Weight() == 0.f);
	}
	// a robot that cannot kneel (a leg shot off, a leap, a frame without the timings) gets up, or never goes down
	{
		FRobotKneel P;
		P.T = 1.f;
		P.Step(Dt, true, false, 0.f, K.Down, K.Up);
		TestTrue(TEXT("one that can no longer kneel gets up"), P.T < 1.f && !P.bGoingDown);
		FRobotKneel Q;
		Q.Step(Dt, true, true, 0.f, 0.f, 0.f);
		TestTrue(TEXT("with no time to go down the posture would snap down at once, which is why ARobotPawn::CanKneel refuses a frame whose kneel.down is 0"), Q.T == 1.f);
	}
	// the round trip: a robot that ducks for a moment pays the whole time, both ways
	{
		FRobotKneel P;
		float Blind = 0.f;
		for (int32 I = 0; I < int32(0.3f / Dt); ++I) { P.Step(Dt, true, true, 0.f, K.Down, K.Up); if (P.InMotion()) Blind += Dt; }
		for (int32 I = 0; I < int32(5.f / Dt) && P.Holds(); ++I) { P.Step(Dt, false, true, 0.f, K.Down, K.Up); if (P.InMotion()) Blind += Dt; }
		TestTrue(FString::Printf(TEXT("ducking for 0.3 s and getting up again keeps the guns silent for %.2f s"), Blind), Blind >= 0.3f + 0.3f * K.Up / K.Down - 3.f * Dt);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotKneelRuleTest, "RobotDuel.Kneel.AiRule", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotKneelRuleTest::RunTest(const FString&)
{
	const FRobotKneelRule Rule;
	FRobotKneelFacts Good;
	Good.bCan = true; Good.bSees = true; Good.DistM = 30.f; Good.ReachM = 60.f; Good.bHullDown = true; Good.bHold = true;
	TestTrue(TEXT("behind cover that hides part of the hull, a target in sight 30 m off and in range: it kneels"), Rule.Want(Good));

	auto Without = [&](TFunctionRef<void(FRobotKneelFacts&)> Change, const TCHAR* What)
	{
		FRobotKneelFacts F = Good;
		Change(F);
		TestFalse(What, Rule.Want(F));
	};
	Without([](FRobotKneelFacts& F) { F.bCan = false; }, TEXT("a robot that cannot kneel does not"));
	Without([](FRobotKneelFacts& F) { F.bHullDown = false; }, TEXT("in the open (or behind cover that hides as much standing) it does not go down"));
	Without([&](FRobotKneelFacts& F) { F.DistM = Rule.MinM - 1.f; }, TEXT("a target too close: no time to pay for it"));
	Without([](FRobotKneelFacts& F) { F.DistM = 70.f; }, TEXT("a target out of range: nothing to shoot from down there"));
	Without([](FRobotKneelFacts& F) { F.bSees = false; }, TEXT("nothing in sight: it does not go down on a guess"));
	Without([](FRobotKneelFacts& F) { F.bHold = false; }, TEXT("rushing, flanking, kiting, fleeing or walking somewhere: it keeps its feet"));
	Without([](FRobotKneelFacts& F) { F.DistM = -1.f; }, TEXT("no idea where the target is: it stays up"));

	FRobotKneelFacts Down = Good;
	Down.bDown = true; Down.DownS = 3.f;
	TestTrue(TEXT("down: it stays down while the cover holds"), Rule.Want(Down));
	{
		FRobotKneelFacts F = Down;
		F.DistM = Rule.MinM - 2.f;
		TestTrue(TEXT("down: a target coming in, but not yet close, does not get it up"), F.DistM >= Rule.RiseM && Rule.Want(F));
		F.DistM = Rule.RiseM - 1.f;
		TestFalse(TEXT("down: a target closing in gets it up"), Rule.Want(F));
	}
	{
		FRobotKneelFacts F = Down;
		F.bSees = false; F.UnseenS = 1.f;
		TestTrue(TEXT("down: a target ducking out of sight for a moment does not get it up"), Rule.Want(F));
		F.UnseenS = Rule.LostS + 0.5f;
		TestFalse(TEXT("down: a target out of sight for long gets it up to go and look"), Rule.Want(F));
	}
	{
		FRobotKneelFacts F = Down;
		F.bHullDown = false;
		TestFalse(TEXT("down: when the target has gone round the cover it gets up"), Rule.Want(F));
		F.DownS = Rule.SettleS * 0.5f;
		TestTrue(TEXT("down: just after going down, a moment's doubt does not throw the time away"), Rule.Want(F));
	}
	{
		FRobotKneelFacts F = Down;
		F.bHold = false;
		TestFalse(TEXT("down: told to rush, flank or walk somewhere, it gets up"), Rule.Want(F));
		F = Down;
		F.bCan = false;
		TestFalse(TEXT("down: a leg shot off gets it up"), Rule.Want(F));
	}
	return true;
}

#endif
