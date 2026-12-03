#include "RobotLocale.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

namespace
{
	// SetLanguage only changes the in-memory table. Put the previous language back
	// even when an assertion fails, and do not touch saved video or profile settings.
	struct FLocaleGuard
	{
		FString Saved;
		FLocaleGuard() : Saved(FRobotLocale::Language()) {}
		~FLocaleGuard() { FRobotLocale::SetLanguage(Saved); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotLocaleDynamicTest, "RobotDuel.Locale.Dynamic", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotLocaleDynamicTest::RunTest(const FString&)
{
	FLocaleGuard Guard;

	FRobotLocale::SetLanguage(TEXT("en"));
	{
		const FRobotDisplay Goal = FRobotLocale::Format(TEXT("Goal %d"), 5);
		TestTrue(TEXT("english format is display text"), Goal.bReady);
		TestEqual(TEXT("english goal"), Goal.Text, FString(TEXT("Goal 5")));
		TestEqual(TEXT("english source stays english"), FRobotLocale::Source(TEXT("%s joined"), TEXT("Goal")), FString(TEXT("Goal joined")));
	}

	FRobotLocale::SetLanguage(TEXT("ru"));
	TestEqual(TEXT("language is russian for the test only"), FRobotLocale::Language(), FString(TEXT("ru")));

	{
		const FRobotDisplay Goal = FRobotLocale::Format(TEXT("Goal %d"), -2);
		TestTrue(TEXT("russian format is ready"), Goal.bReady);
		TestEqual(TEXT("negative goal"), Goal.Text, FString(TEXT("Цель -2")));
		TestFalse(TEXT("no word-joiner mark"), Goal.Text.Contains(TEXT("\u2060")));
	}
	TestEqual(TEXT("goal zero"), FRobotLocale::Format(TEXT("Goal %d"), 0).Text, FString(TEXT("Цель 0")));
	TestEqual(TEXT("goal one"), FRobotLocale::Format(TEXT("Goal %d"), 1).Text, FString(TEXT("Цель 1")));

	{
		const FString Num = FString::Printf(TEXT("%02d"), 1);
		TestEqual(TEXT("padded contract uses %02d"), Num, FString(TEXT("01")));
		TestEqual(TEXT("open contract"), FRobotLocale::Format(TEXT("CONTRACT %02d   |   OPEN"), 1).Text, FString(TEXT("КОНТРАКТ ")) + Num + TEXT("   |   ОТКРЫТО"));
	}
	{
		const FString Num = FString::Printf(TEXT("%.2g"), 1.2);
		TestEqual(TEXT("speed splice"), FRobotLocale::Format(TEXT("%.2gx SPEED"), 1.2).Text, Num + TEXT("x СКОРОСТЬ"));
		const FString Whole = FString::Printf(TEXT("%.2g"), 12.0);
		TestEqual(TEXT("whole speed splice"), FRobotLocale::Format(TEXT("%.2gx SPEED"), 12.0).Text, Whole + TEXT("x СКОРОСТЬ"));
	}
	TestEqual(TEXT("credits rate"), FRobotLocale::Format(TEXT("%d cr +%.0f/s"), 12, 5.0).Text, FString(TEXT("12 кр. +5/с")));
	TestEqual(TEXT("neutral credits"), FRobotLocale::Format(TEXT("%d credits"), 1).Text, FString(TEXT("1 кр.")));
	TestEqual(TEXT("allies"), FRobotLocale::Format(TEXT("You and %d AI allies"), 1).Text, FString(TEXT("Союзники под управлением ИИ: 1.")));
	TestEqual(TEXT("war module lasts the war"),
		FRobotLocale::Format(TEXT("MK%d module for the rest of the war, no socket needed. Skip: +%d credits"), 2, 40).Text,
		FString(TEXT("Модуль MK2 до конца войны, не занимает слот. Отказ от выбора: +40 кр.")));

	const FString Marked = FString(TEXT("Go")) + TEXT("\u2060") + TEXT("al");
	{
		const FRobotDisplay Joined = FRobotLocale::Format(TEXT("%s joined"), *Marked);
		TestEqual(TEXT("word joiner in a name is kept"), Joined.Text, Marked + TEXT(" подключился"));
		TestTrue(TEXT("joined line is ready"), Joined.bReady);
	}
	TestEqual(TEXT("catalog word used as a name"), FRobotLocale::Format(TEXT("%s joined"), TEXT("Goal")).Text, FString(TEXT("Goal подключился")));
	TestEqual(TEXT("empty name"), FRobotLocale::Format(TEXT("%s joined"), TEXT("")).Text, FString(TEXT(" подключился")));
	TestEqual(TEXT("machine gun name"), FRobotLocale::Format(TEXT("%s joined"), TEXT("Machine gun")).Text, FString(TEXT("Machine gun подключился")));
	TestEqual(TEXT("name containing the separator"), FRobotLocale::Tr(FString(TEXT("Ann: Bob: Reactor breach"))), FString(TEXT("Ann: Bob: пробой реактора")));

	TestEqual(TEXT("literal percent in a template"),
		FRobotLocale::Format(TEXT("An extra module at MK%d for this battle only. Click a card or press 1, 2 or 3. No pick: your pilot starts with +%d%% health."), 2, 5).Text,
		FString(TEXT("Дополнительный модуль уровня MK2 только на этот бой. Выберите карточку или нажмите 1, 2 или 3. Без выбора пилот получает +5% к прочности")));

	{
		const FRobotDisplay Tip = FRobotLocale::Format(TEXT("%s - %s\n%s%s"), TEXT("A"), TEXT("West"), TEXT("Blue"), TEXT(""));
		TestTrue(TEXT("adjacent strings stay in order"), Tip.Text.Contains(TEXT("A")) && Tip.Text.Contains(TEXT("West")) && Tip.Text.Contains(TEXT("Blue")));
		TestTrue(TEXT("tooltip is ready so it is not translated again"), Tip.bReady);
	}

	TestEqual(TEXT("unknown template stays english"), FRobotLocale::Format(TEXT("zz %d no-such"), 4).Text, FString(TEXT("zz 4 no-such")));
	TestEqual(TEXT("stored source is not translated"), FRobotLocale::Source(TEXT("%s joined"), TEXT("Goal")), FString(TEXT("Goal joined")));
	TestEqual(TEXT("drawing the stored source translates once"), FRobotLocale::Tr(FRobotLocale::Source(TEXT("%s joined"), TEXT("Goal"))), FString(TEXT("Goal подключился")));
	TestEqual(TEXT("kill feed names are not phrase-replaced"), FRobotLocale::Tr(TEXT("Scout > Red")), FString(TEXT("Scout > Red")));
	TestEqual(TEXT("floated credits stay english until drawn"), FRobotLocale::Source(TEXT("+%d credits"), 5), FString(TEXT("+5 credits")));
	TestEqual(TEXT("floated credits translate at draw"), FRobotLocale::Tr(FRobotLocale::Source(TEXT("+%d credits"), 5)), FString(TEXT("+5 кр.")));

	// Complete strings that are drawn as they are: mode names, zone names, ranks, match results.
	TestEqual(TEXT("mode name"), FRobotLocale::Tr(TEXT("Elimination")), FString(TEXT("Уничтожение")));
	TestEqual(TEXT("mode rules use the same name"),
		FRobotLocale::Tr(TEXT("Elimination: the first side to 5 kills wins. Robots respawn. 12 minute limit.")),
		FString(TEXT("Уничтожение: первая сторона до 5 убийств побеждает. Роботы возрождаются. Лимит 12 мин.")));
	TestEqual(TEXT("match setting"), FRobotLocale::Tr(TEXT("Objective")), FString(TEXT("Цель боя")));
	TestEqual(TEXT("fallback capture point"), FRobotLocale::Tr(TEXT("West relay")), FString(TEXT("Западный маяк")));
	TestEqual(TEXT("contested capture point"), FRobotLocale::Tr(TEXT("West relay !")), FString(TEXT("Западный маяк !")));
	TestEqual(TEXT("winter capture point"), FRobotLocale::Tr(TEXT("Avalanche Relay")), FString(TEXT("Лавинный маяк")));
	TestEqual(TEXT("fusion tier"), FRobotLocale::Tr(TEXT("TIER II")), FString(TEXT("УРОВЕНЬ II")));
	TestEqual(TEXT("pilot rank"), FRobotLocale::Tr(TEXT("Staff Sergeant")), FString(TEXT("Штаб-сержант")));
	TestEqual(TEXT("sector result"), FRobotLocale::Tr(TEXT("Sector Control: enemy reserves exhausted")), FString(TEXT("Контроль секторов: резерв врага исчерпан")));
	TestEqual(TEXT("duel result"), FRobotLocale::Tr(TEXT("Core destroyed")), FString(TEXT("Ядро уничтожено")));
	TestEqual(TEXT("timed result keeps both scores"), FRobotLocale::Tr(TEXT("Time up: 5 kills to 3")), FString(TEXT("Время вышло: счёт убийств 5:3")));
	TestEqual(TEXT("winner line keeps the name"), FRobotLocale::Tr(TEXT("Scout wins: Core destroyed")), FString(TEXT("Scout побеждает: ядро уничтожено")));
	TestEqual(TEXT("a name that is a catalog word is copied"), FRobotLocale::Tr(TEXT("Core: core destroyed")), FString(TEXT("Core: ядро уничтожено")));
	TestEqual(TEXT("shop button keeps the price"), FRobotLocale::Tr(TEXT("Buy / 120 cr")), FString(TEXT("Купить / 120 кр.")));
	TestEqual(TEXT("storm line keeps both numbers"), FRobotLocale::Tr(TEXT("WHITEOUT  45 s  sight 20 m")), FString(TEXT("ПУРГА  45 с  видимость 20 м")));
	TestEqual(TEXT("negative temperature"), FRobotLocale::Tr(TEXT("Clearing  -12 C  fresh snow")), FString(TEXT("Проясняется  -12 C  свежий снег")));

	// Approved map names, with the case ending the sentence needs.
	TestEqual(TEXT("winter map"), FRobotLocale::Tr(TEXT("Frostpeak Pass")), FString(TEXT("Ледяной перевал")));
	TestEqual(TEXT("desert map"), FRobotLocale::Tr(TEXT("Cinderwake")), FString(TEXT("Пепельная пустошь")));
	TestEqual(TEXT("map name in the genitive"), FRobotLocale::Tr(TEXT("Frostpeak relay")), FString(TEXT("Маяк Ледяного перевала")));
	TestEqual(TEXT("map name in the prepositional"), FRobotLocale::Tr(TEXT("Arena duel")), FString(TEXT("Дуэль на Арене")));
	TestEqual(TEXT("mars keeps its capitals"), FRobotLocale::Tr(TEXT("MARS 2230")), FString(TEXT("МАРС 2230")));

	// Two keys that differ only by case are two entries. The second and third
	// calls would return the first answer if the cache ignored case.
	TestEqual(TEXT("label keeps its capital"), FRobotLocale::Tr(TEXT("Damage")), FString(TEXT("Урон")));
	TestEqual(TEXT("word after a number stays lower case"), FRobotLocale::Tr(TEXT("damage")), FString(TEXT("урона")));
	TestEqual(TEXT("label is not replaced by the lower-case entry"), FRobotLocale::Tr(TEXT("Damage")), FString(TEXT("Урон")));
	TestEqual(TEXT("heading stays in capitals"), FRobotLocale::Tr(TEXT("VICTORY")), FString(TEXT("ПОБЕДА")));
	TestEqual(TEXT("same word in a sentence"), FRobotLocale::Tr(TEXT("Victory")), FString(TEXT("Победа")));
	TestEqual(TEXT("team heading"), FRobotLocale::Tr(TEXT("BLUE")), FString(TEXT("СИНИЕ")));
	TestEqual(TEXT("team colour"), FRobotLocale::Tr(TEXT("Blue")), FString(TEXT("Синий")));
	TestEqual(TEXT("menu heading"), FRobotLocale::Tr(TEXT("SETTINGS")), FString(TEXT("НАСТРОЙКИ")));
	TestEqual(TEXT("menu item"), FRobotLocale::Tr(TEXT("Settings")), FString(TEXT("Настройки")));
	TestEqual(TEXT("control hint"), FRobotLocale::Tr(TEXT("settings")), FString(TEXT("настройки")));

	FString Long;
	for (int32 i = 0; i < 801; ++i) Long.AppendChar(TEXT('x'));
	TestEqual(TEXT("overlong line is not searched"), FRobotLocale::Tr(Long), Long);

	FRobotLocale::SetLanguage(Guard.Saved);
	TestEqual(TEXT("language restored"), FRobotLocale::Language(), Guard.Saved);
	return true;
}
#endif
