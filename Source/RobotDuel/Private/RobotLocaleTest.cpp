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
	TestEqual(TEXT("credits rate"), FRobotLocale::Format(TEXT("%d cr +%.0f/s"), 12, 5.0).Text, FString(TEXT("12 кр. +5 кр./с")));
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
	TestEqual(TEXT("city beacon"), FRobotLocale::Tr(TEXT("West yard")), FString(TEXT("Западный двор")));
	// The battle log stores the English line; the point's name is drawn in Russian (DUEL-003.3.4).
	TestEqual(TEXT("log: point captured"), FRobotLocale::Tr(TEXT("Red captured West relay")), FString(TEXT("Красные захватили точку «Западный маяк»")));
	TestEqual(TEXT("log: point lost"), FRobotLocale::Tr(TEXT("Blue team lost Water tower")), FString(TEXT("Синие потеряли точку «Водонапорная башня»")));
	TestEqual(TEXT("log: unknown point is copied"), FRobotLocale::Tr(TEXT("Red team lost Point 9")), FString(TEXT("Красные потеряли точку «Point 9»")));
	TestEqual(TEXT("log: robot hired"), FRobotLocale::Tr(TEXT("You hired Scrapper (300 credits)")), FString(TEXT("Вы наняли робота «Утильщик» (300 кр.)")));
	TestEqual(TEXT("log: squad of hired robots"), FRobotLocale::Tr(TEXT("Your hired robots attacks together (2 robots)")), FString(TEXT("Ваши нанятые роботы атакуют единым строем (роботов: 2)")));
	TestEqual(TEXT("log: team plan"), FRobotLocale::Tr(TEXT("Red team moves up")), FString(TEXT("Команда красных выдвигается вперёд")));
	TestEqual(TEXT("city beacon in the capture panel"), FRobotLocale::Format(TEXT("%s  /  %s"), TEXT("B"), *FRobotLocale::Tr(TEXT("Skybridge crossing"))).Text, FString(TEXT("B  /  Переход по надземному мосту")));
	TestEqual(TEXT("city beacon in the badge tooltip"), FRobotLocale::Format(TEXT("%s - %s\n%s%s"), TEXT("A"), *FRobotLocale::Tr(TEXT("East yard")), *FRobotLocale::Tr(TEXT("Blue control")), TEXT("")).Text, FString(TEXT("A — Восточный двор\nКонтроль синих")));
	TestEqual(TEXT("the frame"), FRobotLocale::Tr(TEXT("Bastion")), FString(TEXT("Бастион")));
	TestEqual(TEXT("the energy wall of another frame"), FRobotLocale::Tr(TEXT("Bulwark")), FString(TEXT("Оплот")));
	TestEqual(TEXT("the energy wall, ready"), FRobotLocale::Tr(TEXT("Bulwark: READY (F)")), FString(TEXT("Оплот: ГОТОВ (F)")));
	TestEqual(TEXT("fusion tier"), FRobotLocale::Tr(TEXT("TIER II")), FString(TEXT("УРОВЕНЬ II")));
	TestEqual(TEXT("pilot rank"), FRobotLocale::Tr(TEXT("Staff Sergeant")), FString(TEXT("Штаб-сержант")));
	TestEqual(TEXT("sector result names the side that ran out"), FRobotLocale::Tr(TEXT("Sector Control: Red team's reserves ran out")), FString(TEXT("Контроль секторов: резерв красных исчерпан")));
	TestEqual(TEXT("elimination result names the side wiped out"), FRobotLocale::Tr(TEXT("Blue team wiped out")), FString(TEXT("Команда синих уничтожена")));
	TestEqual(TEXT("duel result"), FRobotLocale::Tr(TEXT("Core destroyed")), FString(TEXT("Ядро уничтожено")));
	TestEqual(TEXT("timed result keeps both scores"), FRobotLocale::Tr(TEXT("Time up: 5 kills to 3")), FString(TEXT("Время вышло: счёт убийств 5:3")));
	TestEqual(TEXT("winner line keeps the name"), FRobotLocale::Tr(TEXT("Scout wins: Core destroyed")), FString(TEXT("Победитель: Scout (ядро уничтожено)")));
	TestEqual(TEXT("a name that is a catalog word is copied"), FRobotLocale::Tr(TEXT("Core: core destroyed")), FString(TEXT("Core: ядро уничтожено")));
	TestEqual(TEXT("shop button keeps the price"), FRobotLocale::Tr(TEXT("Buy / 120 cr")), FString(TEXT("Купить / 120 кр.")));

	// Shop, hangar, codex and the weapon tooltip. The number, the price and the MK stay as printed.
	// A gear sentence translates a name that is a catalog entry. A person's name does not.
	TestEqual(TEXT("a person's name that is also a gun"), FRobotLocale::Tr(TEXT("Machine gun joined")), FString(TEXT("Machine gun подключился")));
	TestEqual(TEXT("fusion preview"), FRobotLocale::Tr(TEXT("Machine gun + Flamethrower = Incendiary MG (tier I), 45 dps in the right hand, one MK lower")),
		FString(TEXT("Пулемёт + Огнемёт = Зажигательный пулемёт (уровень I), 45 ед. урона/с в правой руке, на один MK ниже")));
	TestEqual(TEXT("other hand"), FRobotLocale::Tr(TEXT("Other hand kept: Machine gun")), FString(TEXT("Оружие в другой руке сохранено: пулемёт")));
	TestEqual(TEXT("tier keeps the roman numeral"), FRobotLocale::Format(TEXT("Tier %s: %s"), TEXT("II"), TEXT("Shredder")).Text, FString(TEXT("Уровень II: Измельчитель")));
	TestEqual(TEXT("compare-card dps unit"), FRobotLocale::Format(TEXT("%s   %.0f dps, core %.0f"), *FRobotLocale::Tr(TEXT("Machine gun")), 90.0, 12.0).Text, FString(TEXT("Пулемёт   90 ед. урона/с, ядро 12")));
	TestEqual(TEXT("empty mount"), FRobotLocale::Tr(TEXT("Fit in empty Left arm")), FString(TEXT("Установить в свободный слот: левая рука")));
	TestEqual(TEXT("occupied mount"), FRobotLocale::Tr(TEXT("Fits EMPTY Right arm")), FString(TEXT("Свободный слот: правая рука")));
	TestEqual(TEXT("replacement"), FRobotLocale::Tr(TEXT("REPLACES Machine gun")), FString(TEXT("ЗАМЕНЯЕТ: пулемёт")));
	TestEqual(TEXT("assemble left"), FRobotLocale::Tr(TEXT("Assemble: Shredder (LMB)")), FString(TEXT("Собрать: Измельчитель (LMB)")));
	TestEqual(TEXT("assemble right"), FRobotLocale::Tr(TEXT("Assemble: Shredder (RMB)")), FString(TEXT("Собрать: Измельчитель (RMB)")));
	// A %s followed by a one-character separator that is also the last
	// character of the line once never returned (TeamCity timed out).
	TestEqual(TEXT("separator at the very end does not hang"), FRobotLocale::Tr(TEXT("Alpha - Beta\n")), FString(TEXT("Alpha - Beta\n")));
	TestEqual(TEXT("codex entry keeps MK"), FRobotLocale::Tr(TEXT("New in the codex: Shredder (tier II)")), FString(TEXT("Новое в кодексе: Измельчитель (уровень II)")));
	TestEqual(TEXT("reward"), FRobotLocale::Tr(TEXT("Reward: Reaper emblem")), FString(TEXT("Награда: эмблема «Жнец»")));
	TestEqual(TEXT("reward earned"), FRobotLocale::Tr(TEXT("Reward earned: Sun lance emblem")), FString(TEXT("Награда получена: эмблема «Солнечное копьё»")));
	TestEqual(TEXT("trade-in keeps the price"), FRobotLocale::Tr(TEXT("Trade-in: Machine gun / -40 cr")), FString(TEXT("Зачёт: Пулемёт / -40 кр.")));
	TestEqual(TEXT("reused part"), FRobotLocale::Tr(TEXT("Reuses: Machine gun")), FString(TEXT("Снова используется: Пулемёт")));
	TestEqual(TEXT("hangar refusal"), FRobotLocale::Format(TEXT("Not yours yet: %s"), *FRobotLocale::Tr(TEXT("Unknown slot"))).Text, FString(TEXT("Пока недоступно: Неизвестный слот")));
	TestEqual(TEXT("hangar reason as a whole sentence"), FRobotLocale::Tr(TEXT("Not yours yet: Unknown slot")), FString(TEXT("Пока недоступно: неизвестный слот")));
	TestEqual(TEXT("templates match case-sensitively"), FRobotLocale::Tr(TEXT("HEAT 45% | Ready to fire")), FString(TEXT("HEAT 45% | Готов стрелять")));
	TestEqual(TEXT("damage line keeps both numbers"), FRobotLocale::Tr(TEXT("Damage 12.0 x6 / hit | Penetration 3.0")), FString(TEXT("Урон 12.0 x6 / попадание | Пробитие 3.0")));
	TestEqual(TEXT("fire line keeps the rate and the dps"), FRobotLocale::Tr(TEXT("Fire 2.50/s x3 burst | Nominal DPS 90.0")), FString(TEXT("Скорострельность 2.50 выстр./с x3 в очереди | 90.0 ед. урона/с")));
	TestEqual(TEXT("heat line"), FRobotLocale::Tr(TEXT("Heat 45% | Ready to fire")), FString(TEXT("Нагрев 45% | Готов стрелять")));
	TestEqual(TEXT("heat wait keeps the seconds"), FRobotLocale::Tr(TEXT("Heat 45% | Cooling for next shot: 1.25 s")), FString(TEXT("Нагрев 45% | Остывание перед следующим выстрелом: 1.25 с")));
	TestEqual(TEXT("reach line"), FRobotLocale::Tr(TEXT("Best use 40 m | Unlimited reach | 80 m/s")), FString(TEXT("Опт. дальность 40 м | Дальность не ограничена | 80 м/с")));
	TestEqual(TEXT("codex stats keep both numbers"), FRobotLocale::Tr(TEXT("Kinetic   |   90 dps   |   40 m")), FString(TEXT("Кинетический урон   |   90 ед. урона/с   |   40 м")));
	TestEqual(TEXT("recipe not built"), FRobotLocale::Tr(TEXT("not yet")), FString(TEXT("Не собрано")));
	{
		const TArray<FString> Named = {TEXT("Machine gun")};
		const TArray<FString> None;
		TestEqual(TEXT("a person's name on the robot line of a gun tooltip"), FRobotLocale::TrLine(TEXT("Machine gun / Right arm"), Named, None), FString(TEXT("Machine gun / Правая рука")));
		TestEqual(TEXT("the gun line is still the catalog name"), FRobotLocale::Tr(TEXT("Machine gun  MK2")), FString(TEXT("Пулемёт  MK2")));
	}
	{
		FRobotLocale::SetLanguage(TEXT("en"));
		TestEqual(TEXT("english tier line"), FRobotLocale::Format(TEXT("Tier %s: %s"), TEXT("II"), TEXT("Shredder")).Text, FString(TEXT("Tier II: Shredder")));
		TestEqual(TEXT("english damage line"), FRobotLocale::Tr(TEXT("Damage 12.0 / hit | Penetration 3.0")), FString(TEXT("Damage 12.0 / hit | Penetration 3.0")));
		TestEqual(TEXT("english price"), FRobotLocale::Tr(TEXT("Trade-in: Machine gun / -40 cr")), FString(TEXT("Trade-in: Machine gun / -40 cr")));
		TestEqual(TEXT("english hangar note"), FRobotLocale::Format(TEXT("Not yours yet: %s"), *FRobotLocale::Tr(TEXT("Unknown slot"))).Text, FString(TEXT("Not yours yet: Unknown slot")));
		FRobotLocale::SetLanguage(TEXT("ru"));
		TestEqual(TEXT("hangar note follows the language"), FRobotLocale::Format(TEXT("Not yours yet: %s"), *FRobotLocale::Tr(TEXT("Unknown slot"))).Text, FString(TEXT("Пока недоступно: Неизвестный слот")));
	}
	TestEqual(TEXT("storm line keeps both numbers"), FRobotLocale::Tr(TEXT("WHITEOUT  45 s  sight 20 m")), FString(TEXT("ПУРГА  45 с  видимость 20 м")));
	TestEqual(TEXT("negative temperature"), FRobotLocale::Tr(TEXT("Clearing  -12 C  fresh snow")), FString(TEXT("Проясняется  -12 °C  свежий снег")));

	// Units of the Russian version: the number is kept as written, the unit is Russian.
	TestEqual(TEXT("temperature"), FRobotLocale::Tr(TEXT("Dry wind / 38 C")), FString(TEXT("Сухой ветер / 38 °C")));
	TestEqual(TEXT("metres"), FRobotLocale::Tr(TEXT("28 m")), FString(TEXT("28 м")));
	TestEqual(TEXT("tonnes"), FRobotLocale::Tr(TEXT("3.5 t")), FString(TEXT("3.5 т")));
	TestEqual(TEXT("payload"), FRobotLocale::Tr(TEXT("4.5 / 12.0 t")), FString(TEXT("4.5 / 12.0 т")));
	TestEqual(TEXT("shots per second"), FRobotLocale::Tr(TEXT("2.4 /s")), FString(TEXT("2.4 выстр./с")));
	TestEqual(TEXT("mass and speed"), FRobotLocale::Tr(TEXT("48 t   |   6.5 m/s")), FString(TEXT("48 т   |   6.5 м/с")));
	TestEqual(TEXT("seconds"), FRobotLocale::Tr(TEXT("12s")), FString(TEXT("12 с")));
	TestEqual(TEXT("frames per second"), FRobotLocale::Tr(TEXT("60 fps")), FString(TEXT("60 кадр/с")));
	TestEqual(TEXT("card income"), FRobotLocale::Tr(TEXT("+10/s")), FString(TEXT("+10/с")));
	TestEqual(TEXT("weapon card"), FRobotLocale::Tr(TEXT("Best 28m / 3.5t")), FString(TEXT("Опт. дальность: 28 м / 3.5 т")));
	TestEqual(TEXT("reticle range"), FRobotLocale::Tr(TEXT("120 m  /  best use 80 m")), FString(TEXT("120 м  /  опт. дальность 80 м")));

	// Wording from the visual review.
	TestEqual(TEXT("sockets"), FRobotLocale::Tr(TEXT("Sockets  0 / 3")), FString(TEXT("Слоты: 0/3")));
	TestEqual(TEXT("short of credits"), FRobotLocale::Tr(TEXT("Need 346 cr")), FString(TEXT("Требуется 346 кр.")));
	TestEqual(TEXT("health on a card"), FRobotLocale::Tr(TEXT("HP 64%")), FString(TEXT("Прочность: 64%")));
	TestEqual(TEXT("fit button"), FRobotLocale::Tr(TEXT("FIT TO MOUNT")), FString(TEXT("УСТАНОВИТЬ")));
	TestEqual(TEXT("mass of an item"), FRobotLocale::Tr(TEXT("Payload")), FString(TEXT("Масса")));
	TestEqual(TEXT("reach"), FRobotLocale::Tr(TEXT("Unlimited")), FString(TEXT("Не ограничена")));
	TestEqual(TEXT("guns of a frame"), FRobotLocale::Tr(TEXT("GUNS  2 / 4")), FString(TEXT("ОРУДИЯ  2 / 4")));
	// A prefix that ends in a space is not found before a Latin letter, so the notices have keys that end in the colon.
	TestEqual(TEXT("bought"), FRobotLocale::Tr(TEXT("Bought: Rotary cannon")), FString(TEXT("Куплено: Роторная пушка")));
	TestEqual(TEXT("bought, with the price"), FRobotLocale::Tr(TEXT("Bought: Rotary cannon (120 credits)")), FString(TEXT("Куплено: Роторная пушка (120 кр.)")));
	TestEqual(TEXT("salvage level of legs"), FRobotLocale::Tr(TEXT("Hover pod is now MK2")), FString(TEXT("Подвесные подушки теперь MK2")));
	TestEqual(TEXT("salvage level of an arm"), FRobotLocale::Tr(TEXT("Brawler arm is now MK2")), FString(TEXT("Рука рамы «Боец» теперь MK2")));
	TestEqual(TEXT("salvage level of a gun"), FRobotLocale::Tr(TEXT("Rotary cannon is now MK2")), FString(TEXT("Роторная пушка теперь MK2")));
	TestEqual(TEXT("spawn guard line"), FRobotLocale::Tr(TEXT("Spawn guard: +20% damage / 20% damage resistance")), FString(TEXT("Защита при возрождении: +20% к урону / 20% сопротивления урону")));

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

	// A name a person typed is shown as typed, even when it is a catalog word:
	// a rank, a part of the robot, a mastery grade. A label of the game is translated.
	{
		const TArray<FString> People = {TEXT("Major"), TEXT("General"), TEXT("Core"), TEXT("Commander"), TEXT("Recruit"), TEXT("Иван Петров"), TEXT("Ann Lee")};
		const TArray<FString> Labels = {TEXT("You"), TEXT("Red 2"), TEXT("Blue AI 1"), TEXT("Red 3"), TEXT("Your Scrapper"), TEXT("Enemy Hound")};
		const TArray<FString> Nobody;
		for (const FString& Person : People)
		{
			const FRobotDisplay Shown = FRobotLocale::Name(Person, true);
			TestEqual(TEXT("a person's name is not translated"), Shown.Text, Person);
			TestTrue(TEXT("a person's name is ready to draw"), Shown.bReady);
		}
		TestEqual(TEXT("the local robot"), FRobotLocale::Name(TEXT("You"), false).Text, FString(TEXT("Вы")));
		TestEqual(TEXT("a numbered bot"), FRobotLocale::Name(TEXT("Red 2"), false).Text, FString(TEXT("Красный 2")));
		TestEqual(TEXT("an online bot"), FRobotLocale::Name(TEXT("Blue AI 1"), false).Text, FString(TEXT("Синий ИИ 1")));
		TestTrue(TEXT("a label is ready to draw"), FRobotLocale::Name(TEXT("Red 2"), false).bReady);
		TestEqual(TEXT("a watched AI pilot"), FRobotLocale::Name(TEXT("Blue Veteran"), false).Text, FString(TEXT("Синий ветеран")));
		TestEqual(TEXT("the duel opponent"), FRobotLocale::Name(TEXT("Veteran AI"), false).Text, FString(TEXT("ИИ-ветеран")));
		TestEqual(TEXT("a wingman"), FRobotLocale::Name(TEXT("Blue wing 2"), false).Text, FString(TEXT("Синий ведомый 2")));
		TestEqual(TEXT("winner title keeps the name"), FRobotLocale::Format(TEXT("%s WINS"), TEXT("MAJOR")).Text, FString(TEXT("ПОБЕДИТЕЛЬ: MAJOR")));
		TestEqual(TEXT("lobby row keeps the name"), FRobotLocale::Format(TEXT("%s  (you)"), TEXT("Major")).Text, FString(TEXT("Major  (вы)")));
		TestEqual(TEXT("camera label keeps the name"), FRobotLocale::Format(TEXT("Camera: %s"), TEXT("Core")).Text, FString(TEXT("Камера: Core")));
		TestEqual(TEXT("cabin label keeps the name"), FRobotLocale::Format(TEXT("Cabin: %s"), TEXT("Core")).Text, FString(TEXT("Кабина: Core")));
		TestEqual(TEXT("observer hint keeps the name"),
			FRobotLocale::Format(TEXT("%s   |   1 blue   2 red   3 overview   4 free   5 cabin   Shift zoom   N / V robot   Tab menu"), TEXT("Recruit")).Text,
			FString(TEXT("Recruit   |   1 — синие   2 — красные   3 — общий вид   4 — свободная камера   5 — кабина   Shift — приближение   N / V — выбор робота   Tab — меню")));
		TestEqual(TEXT("the rank is still translated"), FRobotLocale::Tr(TEXT("Major")), FString(TEXT("Майор")));
		TestEqual(TEXT("the grade is still translated"), FRobotLocale::Tr(TEXT("Recruit")), FString(TEXT("Рекрут")));

		auto Line = [&](const TCHAR* Source) { return FRobotLocale::TrLine(Source, People, Labels); };
		TestEqual(TEXT("log: Major"), Line(TEXT("Major: core destroyed")), FString(TEXT("Major: ядро уничтожено")));
		TestEqual(TEXT("log: General"), Line(TEXT("General: Reactor breach")), FString(TEXT("General: пробой реактора")));
		TestEqual(TEXT("log: Core"), Line(TEXT("Core: core destroyed")), FString(TEXT("Core: ядро уничтожено")));
		TestEqual(TEXT("log: Commander"), Line(TEXT("Commander respawned")), FString(TEXT("Commander: возрождение")));
		TestEqual(TEXT("log: Recruit"), Line(TEXT("Recruit: Pilot knocked out")), FString(TEXT("Recruit: Пилот выведен из строя")));
		TestEqual(TEXT("log: cyrillic name with a space"), Line(TEXT("Иван Петров: core destroyed")), FString(TEXT("Иван Петров: ядро уничтожено")));
		TestEqual(TEXT("log: latin name with a space"), Line(TEXT("Ann Lee respawned")), FString(TEXT("Ann Lee: возрождение")));
		TestEqual(TEXT("kill feed: two people"), Line(TEXT("Ann Lee > Иван Петров")), FString(TEXT("Ann Lee > Иван Петров")));
		TestEqual(TEXT("log: a bot's label is translated"), Line(TEXT("Red 2: laser drone shot down")), FString(TEXT("Красный 2: лазерный дрон сбит")));
		TestEqual(TEXT("kill feed: bot and person"), Line(TEXT("Red 2 > Major")), FString(TEXT("Красный 2 > Major")));
		TestEqual(TEXT("kill feed: person and bot"), Line(TEXT("Major > Red 2")), FString(TEXT("Major > Красный 2")));
		TestEqual(TEXT("kill feed: two bots"), Line(TEXT("Blue AI 1 > Red 3")), FString(TEXT("Синий ИИ 1 > Красный 3")));
		TestEqual(TEXT("duel line: labels"), Line(TEXT("You (Bastion) vs Red 3 (Bastion)")), FString(TEXT("Вы (Бастион) — Красный 3 (Бастион)")));
		TestEqual(TEXT("duel line: people"), Line(TEXT("Major (Bastion) vs General (Bastion)")), FString(TEXT("Major (Бастион) — General (Бастион)")));
		TestEqual(TEXT("result line"), Line(TEXT("Major wins: Core destroyed")), FString(TEXT("Победитель: Major (ядро уничтожено)")));
		TestEqual(TEXT("result line of the local robot"), Line(TEXT("You wins: Time up: 5 kills to 3")), FString(TEXT("Победитель: Вы (время вышло, счёт убийств 5:3)")));
		TestEqual(TEXT("item tooltip"), Line(TEXT("Core: Rotary cannon MK2")), FString(TEXT("Core: Роторная пушка MK2")));
		TestEqual(TEXT("a bot that left the match"), Line(TEXT("Red 7 respawned")), FString(TEXT("Красный 7: возрождение")));
		TestEqual(TEXT("a line that is only a name"), Line(TEXT("Core")), FString(TEXT("Core")));
		TestEqual(TEXT("a sentence of the game"), Line(TEXT("Time up: 5 kills to 3")), FString(TEXT("Время вышло: счёт убийств 5:3")));
		TestEqual(TEXT("a name is not found inside a longer word"), Line(TEXT("Majority secured")), FString(TEXT("Majority secured")));
		TestEqual(TEXT("the same line twice"), Line(TEXT("Recruit: Pilot knocked out")), FString(TEXT("Recruit: Пилот выведен из строя")));

		// DUEL-003.3.4: the battle log. A part's name comes in lower case, a
		// gun's name too; a list after the colon is translated item by item.
		TestEqual(TEXT("log: arm"), Line(TEXT("Red 2: left arm destroyed")), FString(TEXT("Красный 2: левая рука уничтожена")));
		TestEqual(TEXT("log: arm and its gun"), Line(TEXT("Red 2: left arm destroyed, machine gun lost")), FString(TEXT("Красный 2: левая рука уничтожена, потеряно орудие «Пулемёт»")));
		TestEqual(TEXT("log: a person's arm and its gun"), Line(TEXT("Major: right arm destroyed, rotary cannon lost")), FString(TEXT("Major: правая рука уничтожена, потеряно орудие «Роторная пушка»")));
		TestEqual(TEXT("log: legs"), Line(TEXT("Red 2: right legs destroyed, immobilised")), FString(TEXT("Красный 2: правые ноги уничтожены, робот обездвижен")));
		TestEqual(TEXT("log: track"), Line(TEXT("Red 2: left track destroyed, immobilised")), FString(TEXT("Красный 2: левая гусеница уничтожена, робот обездвижен")));
		TestEqual(TEXT("log: gun"), Line(TEXT("Red 2: machine gun destroyed")), FString(TEXT("Красный 2: орудие «Пулемёт» уничтожено")));
		TestEqual(TEXT("log: unknown gun is copied"), Line(TEXT("General: unknown thing destroyed")), FString(TEXT("General: орудие «unknown thing» уничтожено")));
		TestEqual(TEXT("log: perk"), Line(TEXT("Red 2 took the perk: Coolant pump")), FString(TEXT("Красный 2: выбран перк «Насос охлаждения»")));
		TestEqual(TEXT("log: perk with its MK"), Line(TEXT("Major took the perk: Coolant pump MK2")), FString(TEXT("Major: выбран перк «Насос охлаждения» MK2")));
		TestEqual(TEXT("log: beam overheated"), Line(TEXT("Red 2: Beam lance overheated, emitter shut down to cool")), FString(TEXT("Красный 2: перегрев орудия «Лучевое копьё», излучатель отключён для охлаждения")));
		TestEqual(TEXT("log: the local robot launches a drone"), Line(TEXT("You launched a kamikaze drone")), FString(TEXT("Вы: запуск дрона-камикадзе")));
		TestEqual(TEXT("log: the local robot pops smoke"), Line(TEXT("You pops smoke")), FString(TEXT("Вы: дымовая завеса")));
		TestEqual(TEXT("log: purchases"), Line(TEXT("Red 2 bought repairs, Machine gun, Coolant pump MK2")), FString(TEXT("Красный 2: куплено — ремонт, Пулемёт, Насос охлаждения MK2")));
		TestEqual(TEXT("log: salvage"), Line(TEXT("Red 2: Machine gun salvage 2/3")), FString(TEXT("Красный 2: Пулемёт — утиль 2/3")));
		TestEqual(TEXT("log: salvage list"), Line(TEXT("Red 2: Machine gun salvage 2/3, Brawler arm salvage 1/3")), FString(TEXT("Красный 2: Пулемёт — утиль 2/3, Рука рамы «Боец» — утиль 1/3")));
		TestEqual(TEXT("log: level and salvage"), Line(TEXT("Red 2: Machine gun is now MK3, Autocannon salvage 1/3")), FString(TEXT("Красный 2: Пулемёт теперь MK3, Автопушка — утиль 1/3")));
		TestEqual(TEXT("log: salvage at the top MK"), Line(TEXT("Red 2: Machine gun (already MK6), Autocannon salvage 2/3")), FString(TEXT("Красный 2: Пулемёт (уже MK6), Автопушка — утиль 2/3")));
		TestEqual(TEXT("log: zone crit"), Line(TEXT("Red 2: Reactor breach (rear hull hit)")), FString(TEXT("Красный 2: пробой реактора (попадание в корму)")));
		TestEqual(TEXT("kill feed: a hired robot"), Line(TEXT("Red 2 > Your Scrapper")), FString(TEXT("Красный 2 > Ваш Утильщик")));
		TestEqual(TEXT("kill feed: two hired robots"), Line(TEXT("Your Scrapper > Enemy Hound")), FString(TEXT("Ваш Утильщик > Вражеский Пёс")));
		TestEqual(TEXT("log without the names: duel line"), FRobotLocale::TrLine(TEXT("Major (Scout frame) vs General (Raider frame)"), Nobody, Nobody), FString(TEXT("Major (Рама «Разведчик») — General (Рама «Рейдер»)")));
		TestEqual(TEXT("log without the names: perk"), FRobotLocale::Tr(TEXT("Major took the perk: Coolant pump")), FString(TEXT("Major: выбран перк «Насос охлаждения»")));
		TestEqual(TEXT("log without the names: purchase"), FRobotLocale::Tr(TEXT("Major bought Machine gun, repairs")), FString(TEXT("Major: куплено — Пулемёт, ремонт")));

		TestTrue(TEXT("a line led by a person"), FRobotLocale::LedByName(TEXT("Core / Left arm"), People, Labels));
		TestTrue(TEXT("a line led by a team tag"), FRobotLocale::LedByName(TEXT("Red 9 respawned"), Nobody, Nobody));
		TestFalse(TEXT("a line led by a longer word"), FRobotLocale::LedByName(TEXT("Majority secured"), People, Labels));
		TestFalse(TEXT("a line led by a weapon"), FRobotLocale::LedByName(TEXT("Rotary cannon  MK2"), People, Labels));
		TestEqual(TEXT("wallet of a bot"), Line(TEXT("Red 2: 4141 credits, +10/s")), FString(TEXT("Красный 2: 4141 кр., +10 кр./с")));
		TestEqual(TEXT("wallet of a person"), Line(TEXT("Major: 4141 credits, +10/s")), FString(TEXT("Major: 4141 кр., +10 кр./с")));
		TestEqual(TEXT("wallet of a cyrillic name"), Line(TEXT("Иван Петров: 12 credits, +5/s")), FString(TEXT("Иван Петров: 12 кр., +5 кр./с")));
		TestEqual(TEXT("log: a bot bought a gun"), Line(TEXT("Red 2: Bought: Rotary cannon")), FString(TEXT("Красный 2: Куплено: Роторная пушка")));
		TestEqual(TEXT("log: a person's part levelled"), Line(TEXT("Major: Brawler arm is now MK2")), FString(TEXT("Major: Рука рамы «Боец» теперь MK2")));
		TestEqual(TEXT("weapon tooltip: the robot's line"), Line(TEXT("Core / Left arm\nCore cooling for next shot")), FString(TEXT("Core / Левая рука\nЯдро остывает перед следующим выстрелом")));

		const TArray<FString> Bot = {TEXT("Red 2")};
		TestEqual(TEXT("a person may be called like a bot"), FRobotLocale::TrLine(TEXT("Red 2: core destroyed"), Bot, Nobody), FString(TEXT("Red 2: ядро уничтожено")));
		const TArray<FString> Time = {TEXT("Time")};
		TestEqual(TEXT("a sentence is not a line about a player"), FRobotLocale::TrLine(TEXT("Time up: 5 kills to 3"), Time, Nobody), FString(TEXT("Время вышло: счёт убийств 5:3")));
		const TArray<FString> Ivan = {TEXT("Иван")};
		TestEqual(TEXT("a short name inside a longer one"), FRobotLocale::TrLine(TEXT("Иванов: core destroyed"), Ivan, Nobody), FString(TEXT("Иванов: ядро уничтожено")));
		TestEqual(TEXT("without the names of the match"), FRobotLocale::TrLine(TEXT("Recruit: Pilot knocked out"), Nobody, Nobody), FString(TEXT("Рекрут: Пилот выведен из строя")));

		// Somebody who joins, leaves or is removed by the host is a person. Some
		// watch without a seat, so no robot carries the name. It may read like a
		// rank, a part of the robot or a label of the game, or hold a separator.
		const TCHAR* Visitors[] = {
			TEXT("Major"), TEXT("General"), TEXT("Core"), TEXT("Red 2"), TEXT("Blue AI 1"), TEXT("Red M-01"), TEXT("You"),
			TEXT("Ann Lee"), TEXT("Иван Петров"), TEXT("Ann: Bob"), TEXT("A > B"), TEXT("X vs Y"), TEXT("Neo (EU)"), TEXT("50% Off"),
			TEXT("Red 2 > Red 3"), TEXT("Red 2: boss"), TEXT("Blue AI 1 (EU)"), TEXT("Major General")};
		for (const TCHAR* Visitor : Visitors)
		{
			const FString Who(Visitor);
			const TArray<FString> Known = {Who};
			TArray<FString> Twin = Labels;
			Twin.Add(Who);
			auto Keeps = [&](const TCHAR* Case, const TArray<FString>& Typed, const TArray<FString>& Game)
			{
				TestEqual(*FString::Printf(TEXT("%s joins, %s"), *Who, Case), FRobotLocale::TrLine(Who + TEXT(" joined"), Typed, Game), Who + TEXT(" подключился"));
				TestEqual(*FString::Printf(TEXT("%s leaves, %s"), *Who, Case), FRobotLocale::TrLine(Who + TEXT(" left: the AI takes their robot"), Typed, Game), Who + TEXT(" вышел: его робота забирает ИИ"));
				TestEqual(*FString::Printf(TEXT("%s is removed, %s"), *Who, Case), FRobotLocale::TrLine(Who + TEXT(" was removed by the host"), Typed, Game), Who + TEXT(" удалён хостом"));
			};
			Keeps(TEXT("nobody known"), Nobody, Nobody);
			Keeps(TEXT("only the robots known"), Nobody, Labels);
			Keeps(TEXT("a robot of the same name"), Nobody, Twin);
			Keeps(TEXT("the person known"), Known, Labels);
			Keeps(TEXT("the person and a robot of the same name"), Known, Twin);
			Keeps(TEXT("other people known"), People, Labels);
		}
		const TArray<FString> Sentence = {TEXT("Bob joined")};
		TestEqual(TEXT("a kill line whose victim is called like a sentence"), FRobotLocale::TrLine(TEXT("Red 2 > Bob joined"), Sentence, Labels), FString(TEXT("Красный 2 > Bob joined")));
		TestEqual(TEXT("a robot of the game still respawns under its label"), FRobotLocale::TrLine(TEXT("Red 2 respawned"), Nobody, Labels), FString(TEXT("Красный 2: возрождение")));
		TestEqual(TEXT("removed: stored source"), FRobotLocale::Source(TEXT("%s was removed by the host"), TEXT("Major")), FString(TEXT("Major was removed by the host")));
		TestEqual(TEXT("removed: drawn without the names of the match"), FRobotLocale::Tr(TEXT("Major was removed by the host")), FString(TEXT("Major удалён хостом")));

		// The lobby list and the row of somebody watching hand the name over as
		// ready text. The same word as plain text is looked up in the catalog.
		TestEqual(TEXT("a host's name in the lobby list"), FRobotLocale::Shown(FRobotDisplay::Ready(TEXT("Major"))), FString(TEXT("Major")));
		TestEqual(TEXT("a watcher called like a bot"), FRobotLocale::Shown(FRobotDisplay::Ready(TEXT("Red 2"))), FString(TEXT("Red 2")));
		TestEqual(TEXT("a watcher called like the local robot"), FRobotLocale::Shown(FRobotDisplay::Ready(TEXT("You"))), FString(TEXT("You")));
		TestEqual(TEXT("plain text is still looked up"), FRobotLocale::Shown(FRobotDisplay(TEXT("Major"))), FString(TEXT("Майор")));

		FRobotLocale::SetLanguage(TEXT("en"));
		TestEqual(TEXT("english: joined"), FRobotLocale::TrLine(TEXT("Red 2 joined"), Nobody, Labels), FString(TEXT("Red 2 joined")));
		TestEqual(TEXT("english: removed"), FRobotLocale::TrLine(TEXT("Major was removed by the host"), Nobody, Nobody), FString(TEXT("Major was removed by the host")));
		TestEqual(TEXT("english line is untouched"), Line(TEXT("Red 2 > Major")), FString(TEXT("Red 2 > Major")));
		TestEqual(TEXT("english label is untouched"), FRobotLocale::Name(TEXT("Red 2"), false).Text, FString(TEXT("Red 2")));
		FRobotLocale::SetLanguage(TEXT("ru"));
	}

	{
		// Weapon lab (DUEL-008): every lab sentence is one literal. Numbers come
		// through as printed, and the English screen keeps its own sentence.
		TestEqual(TEXT("lab angle button"), FRobotLocale::Tr(TEXT("30 deg")), FString(TEXT("30°")));
		TestEqual(TEXT("lab rounds fired"), FRobotLocale::Format(TEXT("Ready | %d rounds fired"), 0).Text, FString(TEXT("Готово | выстрелов: 0")));
		TestEqual(TEXT("lab queued cooldown"), FRobotLocale::Format(TEXT("Shot queued | cooldown %.1f s at this speed | next trigger queued"), 2.5f).Text,
			FString(TEXT("Выстрел в очереди | перезарядка 2.5 с на этой скорости | следующий выстрел в очереди")));
		TestEqual(TEXT("lab suite line"), FRobotLocale::Format(TEXT("%s   case %d / %d   |   %s"), TEXT("0.25x"), 3, 20, TEXT("Ручная стрельба")).Text,
			FString(TEXT("0.25x   испытание 3 / 20   |   Ручная стрельба")));
		TestEqual(TEXT("lab weapon label"), FRobotLocale::Format(TEXT("%s  /  MK1 common"), *FRobotLocale::Tr(TEXT("Combined: mixed impact"))).Text,
			FString(TEXT("Комбинация: смешанный урон  /  MK1 обычный")));
		const FString LabRecorded = FRobotLocale::Source(TEXT("Recorded: plate -%.1f | structure -%.1f | %d rounds | mark aspect %.2fx"), 12.5f, 3.f, 7, 1.25f);
		TestEqual(TEXT("lab recorded source"), LabRecorded, FString(TEXT("Recorded: plate -12.5 | structure -3.0 | 7 rounds | mark aspect 1.25x")));
		TestEqual(TEXT("lab recorded drawn"), FRobotLocale::Tr(LabRecorded), FString(TEXT("Записано: плита -12.5 | основа -3.0 | выстрелов: 7 | соотношение сторон следа 1.25")));

		FRobotLocale::SetLanguage(TEXT("en"));
		TestEqual(TEXT("english lab rounds"), FRobotLocale::Format(TEXT("Ready | %d rounds fired"), 4).Text, FString(TEXT("Ready | 4 rounds fired")));
		TestEqual(TEXT("english lab angle"), FRobotLocale::Tr(TEXT("30 deg")), FString(TEXT("30 deg")));
		TestEqual(TEXT("english lab recorded"), FRobotLocale::Tr(LabRecorded), LabRecorded);
		FRobotLocale::SetLanguage(TEXT("ru"));
	}

	FString Long;
	for (int32 i = 0; i < 801; ++i) Long.AppendChar(TEXT('x'));
	TestEqual(TEXT("overlong line is not searched"), FRobotLocale::Tr(Long), Long);

	FRobotLocale::SetLanguage(Guard.Saved);
	TestEqual(TEXT("language restored"), FRobotLocale::Language(), Guard.Saved);
	return true;
}
#endif
