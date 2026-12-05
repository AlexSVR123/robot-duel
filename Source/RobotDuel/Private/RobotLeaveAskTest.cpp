#include "RobotLeaveAsk.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotDuelGameMode.h"
#include "RobotLocale.h"
#include "Misc/AutomationTest.h"

namespace
{
	struct FLeaveLocaleGuard
	{
		FString Saved;
		FLeaveLocaleGuard() : Saved(FRobotLocale::Language()) {}
		~FLeaveLocaleGuard() { FRobotLocale::SetLanguage(Saved); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotLeaveAskTest, "RobotDuel.Match.LeaveAsk", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotLeaveAskTest::RunTest(const FString&)
{
	// ---- which states ask: a match in progress, never the menu or a finished match
	TestTrue(TEXT("the countdown asks"), FRobotLeaveAsk::Asks(ERobotMatchState::Countdown));
	TestTrue(TEXT("the fight asks"), FRobotLeaveAsk::Asks(ERobotMatchState::Fight));
	TestFalse(TEXT("a finished match is left without a question"), FRobotLeaveAsk::Asks(ERobotMatchState::Over));
	TestFalse(TEXT("the menu has nothing to leave"), FRobotLeaveAsk::Asks(ERobotMatchState::Menu));

	// ---- M from the fight: the settings open under the question, and Stay goes back to the fight
	FRobotLeaveAsk Ask;
	TestTrue(TEXT("M with the settings closed opens them under the question"), Ask.Open(false, true));
	TestTrue(TEXT("the question is up and remembers the fight"), Ask.bOpen && Ask.bFromFight);
	TestTrue(TEXT("Stay after M closes the settings too"), Ask.Stay());
	TestTrue(TEXT("Stay leaves nothing behind"), !Ask.bOpen && !Ask.bFromFight);

	// ---- the settings' Leave match button: Stay goes back to the settings
	TestFalse(TEXT("the button finds the settings already open"), Ask.Open(true, false));
	TestTrue(TEXT("the question is up, not from the fight"), Ask.bOpen && !Ask.bFromFight);
	TestFalse(TEXT("Stay after the button keeps the settings open"), Ask.Stay());
	TestFalse(TEXT("a fight key with the settings already open is the settings' question"), Ask.Open(true, true) || Ask.bFromFight);
	Ask.Reset();
	TestFalse(TEXT("a second Stay with no question changes nothing"), Ask.Stay() || Ask.bOpen);

	// ---- what leaving costs: the campaign run first, then an online client, the online host, offline
	const FString Campaign = FRobotLeaveAsk::Cost(true, false, false), Client = FRobotLeaveAsk::Cost(false, true, false);
	const FString Host = FRobotLeaveAsk::Cost(false, false, true), Offline = FRobotLeaveAsk::Cost(false, false, false);
	TestEqual(TEXT("a campaign fight says the run ends, whatever else is true"), FString(FRobotLeaveAsk::Cost(true, true, true)), Campaign);
	TestEqual(TEXT("an online client is told about its robot before anything the host would hear"), FString(FRobotLeaveAsk::Cost(false, true, true)), Client);
	TestTrue(TEXT("the four cases say four different things"), Campaign != Client && Campaign != Host && Campaign != Offline && Client != Host && Client != Offline && Host != Offline);
	TestTrue(TEXT("each line names its cost"), Campaign.Contains(TEXT("campaign")) && Client.Contains(TEXT("AI")) && Host.Contains(TEXT("lobby")) && Offline.Contains(TEXT("experience")));

	// ---- the question reads in Russian (Content/Data/Localization/ru.json)
	FLeaveLocaleGuard Guard;
	FRobotLocale::SetLanguage(TEXT("ru"));
	for (const FString& Line : { Campaign, Client, Host, Offline })
		TestNotEqual(*FString::Printf(TEXT("ru: %s"), *Line), FRobotLocale::Tr(Line), Line);
	TestEqual(TEXT("ru: the title"), FRobotLocale::Tr(TEXT("LEAVE THE MATCH?")), FString(TEXT("ПОКИНУТЬ МАТЧ?")));
	TestEqual(TEXT("ru: the live table's title"), FRobotLocale::Tr(TEXT("MATCH SO FAR")), FString(TEXT("ПОЛОЖЕНИЕ В МАТЧЕ")));
	return true;
}
#endif
