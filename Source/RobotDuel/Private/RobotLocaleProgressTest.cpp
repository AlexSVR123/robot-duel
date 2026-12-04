#include "RobotLocale.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

// DUEL-003.4.1: sentences that contracts, mastery, the weather line and the
// module status build in code. A %s there is a name of the game (a contract,
// a gun, a map, a level) and is shown in Russian; numbers are copied as they are.
// Tools/check_dynamic_locale.py runs the same cases against its Python copy.

namespace
{
	struct FProgressLocaleGuard
	{
		FString Saved;
		FProgressLocaleGuard() : Saved(FRobotLocale::Language()) {}
		~FProgressLocaleGuard() { FRobotLocale::SetLanguage(Saved); }
	};

	struct FProgressLocaleCase
	{
		const TCHAR* Source;
		const TCHAR* Russian;
	};

	const FProgressLocaleCase ProgressLocaleCases[] = {
		{ TEXT("Contract 3 cleared: Wing work"), TEXT("Контракт 3 выполнен: Работа крыла") },
		{ TEXT("Contract 12 not cleared: Legend breaker. It stays open."), TEXT("Контракт 12 не выполнен: Сокрушитель легенды. Он остаётся открытым.") },
		{ TEXT("Contract 1: Shakedown. Your robot is on basic gear."), TEXT("Контракт 1: Обкатка. Ваш робот на базовом снаряжении.") },
		{ TEXT("Next contract: Yard rights"), TEXT("Следующий контракт: Права на Свалку") },
		{ TEXT("Weekly: Win 3 matches   2 / 3"), TEXT("Неделя: Выиграть 3 матча   2 / 3") },
		{ TEXT("Weekly contract done: Win 3 matches"), TEXT("Недельный контракт выполнен: Выиграть 3 матча") },
		{ TEXT("Arena   |   1 vs 1 Duel   |   Rookie bots"), TEXT("Арена   |   1 на 1, Дуэль   |   Боты: Новичок") },
		{ TEXT("Arena   |   3 vs 3 Team elimination   |   Ace bots   |   enemy gear Rare +5"), TEXT("Арена   |   3 на 3, Уничтожение команды   |   Боты: Ас   |   Снаряжение врага: Редкий +5") },
		{ TEXT("Machine gun mastery 3: Veteran"), TEXT("Пулемёт: мастерство 3 — Ветеран") },
		{ TEXT("Aegis mastery +1240   (level 5, top)"), TEXT("Эгида: мастерство +1240   (уровень 5, максимум)") },
		{ TEXT("Unranked"), TEXT("Без уровня") },
		{ TEXT("Overcast  -12 C  breeze"), TEXT("Пасмурно  -12 °C  ветер") },
		{ TEXT("Clear  -3 C  gale  |  whiteout 4:05"), TEXT("Ясно  -3 °C  сильный ветер  |  пурга через 4:05") },
		{ TEXT("Sunset 18:40 / squall"), TEXT("Закат 18:40 / шквал") },
		{ TEXT("Laser x2"), TEXT("Лазерные x2") },
		{ TEXT("Smoke 4s"), TEXT("Дым через 4 с") },
		{ TEXT("Drone rebuild 40% / 12s (2 queued)"), TEXT("Сборка дрона 40% / 12 с (в очереди: 2)") },
		{ TEXT("Online 3 vs 3 / Frostpeak Pass: 2 humans, 4 AI"), TEXT("Сеть 3 на 3 / Ледяной перевал: людей 2, ИИ 4") },
		{ TEXT("Fire line complete: Phoenix emblem"), TEXT("Огненная ветвь завершена: Эмблема «Феникс»") },
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotLocaleProgressTest, "RobotDuel.Locale.Progress", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotLocaleProgressTest::RunTest(const FString&)
{
	FProgressLocaleGuard Guard;

	FRobotLocale::SetLanguage(TEXT("en"));
	for (const FProgressLocaleCase& Item : ProgressLocaleCases)
		TestEqual(*(FString(TEXT("english stays: ")) + Item.Source), FRobotLocale::Tr(Item.Source), FString(Item.Source));

	FRobotLocale::SetLanguage(TEXT("ru"));
	for (const FProgressLocaleCase& Item : ProgressLocaleCases)
		TestEqual(*(FString(TEXT("russian: ")) + Item.Source), FRobotLocale::Tr(Item.Source), FString(Item.Russian));
	TestEqual(TEXT("a name that is no catalog entry is copied"), FRobotLocale::Tr(TEXT("Unlocked: My own paint")), FString(TEXT("Открыто: My own paint")));
	TestEqual(TEXT("a weather word is not substituted inside a sentence"), FRobotLocale::Tr(TEXT("Clear the contracts before it")), FString(TEXT("Clear the contracts before it")));

	FRobotLocale::SetLanguage(Guard.Saved);
	TestEqual(TEXT("language restored"), FRobotLocale::Language(), Guard.Saved);
	return true;
}
#endif
