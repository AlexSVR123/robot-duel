// Issue #82, checked without a world (docs/DEVELOPMENT_NOTES.md, "Zone crits and the rematch with a build change"):
// both crit modes (RobotCritZones.h) with the shipped rules read from Content/Data/RobotDuelData.json, and the line
// that names the main cause of a loss (RobotLossCause.h), in English and Russian. rd.CritRematchReview plays the same
// through real hits and real rematches in the arena.
#include "RobotCritZones.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotDuelData.h"
#include "RobotLocale.h"
#include "RobotLossCause.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	bool LoadShippedData(FAutomationTestBase& Test, FRobotDuelData& D)
	{
		FString Json;
		return Test.TestTrue(TEXT("game data loads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json")))
			&& FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0));
	}

	FRobotCritHit CritHit(ERobotCritZone Zone, float PartHp01, bool bReached)
	{
		FRobotCritHit Hit;
		Hit.Zone = Zone; Hit.PartHp01 = PartHp01; Hit.bReached = bReached;
		return Hit;
	}

	FRobotCritTaken Taken(const TCHAR* Id, const TCHAR* Name, const TCHAR* Zone, float At)
	{
		FRobotCritTaken T;
		T.Id = Id; T.Name = Name; T.Zone = Zone; T.At = At;
		return T;
	}

	struct FLocaleGuard
	{
		FString Saved;
		FLocaleGuard() : Saved(FRobotLocale::Language()) {}
		~FLocaleGuard() { FRobotLocale::SetLanguage(Saved); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotCritZonesTest, "RobotDuel.Combat.CritZones", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotCritZonesTest::RunTest(const FString&)
{
	// ---- the switch: data first, the console variable on top
	TestTrue(TEXT("mode: \"random\" is random"), FRobotCritZones::FromData(TEXT("random")) == ERobotCritMode::Random);
	TestTrue(TEXT("mode: \"zone\" is zone"), FRobotCritZones::FromData(TEXT("zone")) == ERobotCritMode::Zone);
	TestTrue(TEXT("mode: case and spaces do not matter"), FRobotCritZones::FromData(TEXT(" Zone ")) == ERobotCritMode::Zone);
	TestTrue(TEXT("mode: empty is random"), FRobotCritZones::FromData(FString()) == ERobotCritMode::Random);
	TestTrue(TEXT("mode: an unknown value is random"), FRobotCritZones::FromData(TEXT("zones")) == ERobotCritMode::Random);
	TestTrue(TEXT("mode: rd.CritMode -1 follows the data"), FRobotCritZones::Resolve(-1, TEXT("zone")) == ERobotCritMode::Zone);
	TestTrue(TEXT("mode: rd.CritMode -1 follows the data (random)"), FRobotCritZones::Resolve(-1, TEXT("random")) == ERobotCritMode::Random);
	TestTrue(TEXT("mode: rd.CritMode 0 is random whatever the data"), FRobotCritZones::Resolve(0, TEXT("zone")) == ERobotCritMode::Random);
	TestTrue(TEXT("mode: rd.CritMode 1 is zone whatever the data"), FRobotCritZones::Resolve(1, TEXT("random")) == ERobotCritMode::Zone);
	TestEqual(TEXT("mode: names"), FString(FRobotCritZones::Name(ERobotCritMode::Zone)) + FRobotCritZones::Name(ERobotCritMode::Random), FString(TEXT("zonerandom")));

	// ---- the shipped data: today's behaviour by default, the same four effects and numbers
	FRobotDuelData D;
	if (!LoadShippedData(*this, D)) return false;
	const FRulesDef& R = D.Rules;
	TestTrue(TEXT("data: rules.critMode ships as random"), FRobotCritZones::FromData(R.CritMode) == ERobotCritMode::Random);
	TestFalse(TEXT("data: rules.bRematchBuild ships off"), R.bRematchBuild);
	TestTrue(TEXT("data: critChance 0.08 and critBelowCore 0.6 as before"), FMath::IsNearlyEqual(R.CritChance, 0.08f) && FMath::IsNearlyEqual(R.CritBelowCore, 0.6f));
	const FCritDef* Reactor = FRobotCritZones::Find(R, TEXT("reactor"));
	const FCritDef* Gyro = FRobotCritZones::Find(R, TEXT("gyro"));
	const FCritDef* Ammo = FRobotCritZones::Find(R, TEXT("ammo"));
	const FCritDef* Jolt = FRobotCritZones::Find(R, TEXT("jolt"));
	if (!TestTrue(TEXT("data: the four crits are there"), Reactor && Gyro && Ammo && Jolt)) return false;
	TestTrue(TEXT("data: reactor breach cools 30% slower"), FMath::IsNearlyEqual(Reactor->Cooling, 0.7f) && FMath::IsNearlyEqual(Reactor->Turn, 1.f));
	TestTrue(TEXT("data: gyro damage turns 30% slower"), FMath::IsNearlyEqual(Gyro->Turn, 0.7f) && FMath::IsNearlyEqual(Gyro->Cooling, 1.f));
	TestTrue(TEXT("data: ammo cook-off does 35 core damage"), FMath::IsNearlyEqual(Ammo->CoreDamage, 35.f));
	TestTrue(TEXT("data: cockpit jolt does 5 to the pilot"), FMath::IsNearlyEqual(Jolt->PilotDamage, 5.f));

	// ---- zones and effects
	struct FPair { ERobotCritZone Zone; const TCHAR* Id; const TCHAR* Label; };
	const FPair Pairs[] = {
		{ ERobotCritZone::RearHull, TEXT("reactor"), TEXT("rear hull") },
		{ ERobotCritZone::Leg, TEXT("gyro"), TEXT("leg") },
		{ ERobotCritZone::Ammo, TEXT("ammo"), TEXT("ammo feed") },
		{ ERobotCritZone::Cockpit, TEXT("jolt"), TEXT("cockpit") },
	};
	for (const FPair& P : Pairs)
	{
		TestEqual(FString::Printf(TEXT("zones: %s sets off %s"), P.Label, P.Id), FString(FRobotCritZones::EffectOf(P.Zone)), FString(P.Id));
		TestTrue(FString::Printf(TEXT("zones: %s comes from the %s"), P.Id, P.Label), FRobotCritZones::ZoneOfEffect(P.Id) == P.Zone);
		TestEqual(FString::Printf(TEXT("zones: label %s"), P.Label), FString(FRobotCritZones::ZoneLabel(P.Zone)), FString(P.Label));
		const FCritDef* Fired = FRobotCritZones::ZoneEffect(CritHit(P.Zone, 0.5f, true), R, {});
		TestTrue(FString::Printf(TEXT("zone: the %s below the line sets off %s"), P.Label, P.Id), Fired && Fired->Id == P.Id);
	}
	TestEqual(TEXT("zones: no zone, no effect"), FString(FRobotCritZones::EffectOf(ERobotCritZone::None)), FString());
	TestTrue(TEXT("zones: an unknown effect has no zone"), FRobotCritZones::ZoneOfEffect(TEXT("shield")) == ERobotCritZone::None);

	// ---- zone mode: no roll; reach, the line and once per effect decide
	for (int32 I = 0; I < 50; ++I)
		if (!FRobotCritZones::ZoneEffect(CritHit(ERobotCritZone::Leg, 0.5f, true), R, {})) { AddError(TEXT("zone: the same hit sets off the crit every time")); break; }
	TestNull(TEXT("zone: a round that did not reach the part sets off nothing"), FRobotCritZones::ZoneEffect(CritHit(ERobotCritZone::Leg, 0.5f, false), R, {}));
	TestNull(TEXT("zone: a part at the line is not below it"), FRobotCritZones::ZoneEffect(CritHit(ERobotCritZone::Leg, 0.6f, true), R, {}));
	TestNull(TEXT("zone: a part above the line sets off nothing"), FRobotCritZones::ZoneEffect(CritHit(ERobotCritZone::Cockpit, 0.95f, true), R, {}));
	TestNotNull(TEXT("zone: just below the line sets it off"), FRobotCritZones::ZoneEffect(CritHit(ERobotCritZone::Leg, 0.59f, true), R, {}));
	TestNotNull(TEXT("zone: the hit that destroys the part sets it off"), FRobotCritZones::ZoneEffect(CritHit(ERobotCritZone::Ammo, 0.f, true), R, {}));
	TestNull(TEXT("zone: no weak zone, nothing"), FRobotCritZones::ZoneEffect(CritHit(ERobotCritZone::None, 0.1f, true), R, {}));
	TestNull(TEXT("zone: once per effect and robot"), FRobotCritZones::ZoneEffect(CritHit(ERobotCritZone::Leg, 0.3f, true), R, { TEXT("gyro") }));
	TestNotNull(TEXT("zone: another effect still comes"), FRobotCritZones::ZoneEffect(CritHit(ERobotCritZone::Cockpit, 0.3f, true), R, { TEXT("gyro") }));
	{
		FRulesDef NoAmmo = R;
		NoAmmo.Crits.RemoveAll([](const FCritDef& C) { return C.Id == TEXT("ammo"); });
		TestNull(TEXT("zone: a zone whose crit the data leaves out sets off nothing"), FRobotCritZones::ZoneEffect(CritHit(ERobotCritZone::Ammo, 0.2f, true), NoAmmo, {}));
		TestFalse(TEXT("zone: and the AI does not aim for it"), FRobotCritZones::Ripe(ERobotCritZone::Ammo, 0.2f, NoAmmo, {}));
	}
	TestTrue(TEXT("ripe: a weak zone below the line"), FRobotCritZones::Ripe(ERobotCritZone::RearHull, 0.5f, R, {}));
	TestFalse(TEXT("ripe: not above the line"), FRobotCritZones::Ripe(ERobotCritZone::RearHull, 0.7f, R, {}));
	TestFalse(TEXT("ripe: not once taken"), FRobotCritZones::Ripe(ERobotCritZone::RearHull, 0.5f, R, { TEXT("reactor") }));
	TestFalse(TEXT("ripe: no zone"), FRobotCritZones::Ripe(ERobotCritZone::None, 0.1f, R, {}));

	// ---- from behind: the round travels within 60 degrees of the way the torso faces
	TestTrue(TEXT("behind: along the torso's facing"), FRobotCritZones::IsBehind(FVector(1.f, 0.f, 0.f), 0.f));
	TestFalse(TEXT("behind: head-on is the front"), FRobotCritZones::IsBehind(FVector(-1.f, 0.f, 0.f), 0.f));
	TestFalse(TEXT("behind: from the side is not"), FRobotCritZones::IsBehind(FVector(0.f, 1.f, 0.f), 0.f));
	TestTrue(TEXT("behind: 59 degrees off is"), FRobotCritZones::IsBehind(FVector(FMath::Cos(FMath::DegreesToRadians(59.f)), FMath::Sin(FMath::DegreesToRadians(59.f)), 0.f), 0.f));
	TestFalse(TEXT("behind: 61 degrees off is not"), FRobotCritZones::IsBehind(FVector(FMath::Cos(FMath::DegreesToRadians(61.f)), FMath::Sin(FMath::DegreesToRadians(61.f)), 0.f), 0.f));
	TestTrue(TEXT("behind: the torso turned 90 degrees"), FRobotCritZones::IsBehind(FVector(0.f, 5.f, -2.f), HALF_PI));
	TestFalse(TEXT("behind: straight down has no direction"), FRobotCritZones::IsBehind(FVector(0.f, 0.f, -1.f), 0.f));
	TestFalse(TEXT("behind: no direction"), FRobotCritZones::IsBehind(FVector::ZeroVector, 0.f));

	// ---- random mode, as before: the same answer as the old expression, and the roll only below the line
	int32 Rolls = 0, BelowLine = 0, Mismatch = 0;
	for (float Hp : { -5.f, 0.f, 1.f, 30.f, 59.f, 59.9f, 60.f, 75.f, 100.f })
		for (float Value : { 0.f, 0.05f, 0.0799f, 0.08f, 0.5f, 0.99f })
		{
			const bool bOld = Hp > 0.f && Hp / 100.f < R.CritBelowCore && Value < R.CritChance;
			BelowLine += Hp > 0.f && Hp / 100.f < R.CritBelowCore ? 1 : 0;
			const bool bNew = FRobotCritZones::RandomRoll(Hp, 100.f, R, [&] { ++Rolls; return Value; });
			Mismatch += bOld != bNew ? 1 : 0;
		}
	TestEqual(TEXT("random: every case gives the old answer"), Mismatch, 0);
	TestEqual(TEXT("random: the roll is drawn only when the core is below the line, as before"), Rolls, BelowLine);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotLossCauseTest, "RobotDuel.Results.LossCause", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotLossCauseTest::RunTest(const FString&)
{
	TestEqual(TEXT("clock: 0"), FRobotLossCause::Clock(0.f), FString(TEXT("0:00")));
	TestEqual(TEXT("clock: seconds round down"), FRobotLossCause::Clock(42.9f), FString(TEXT("0:42")));
	TestEqual(TEXT("clock: a minute"), FRobotLossCause::Clock(65.f), FString(TEXT("1:05")));
	TestEqual(TEXT("clock: long"), FRobotLossCause::Clock(725.f), FString(TEXT("12:05")));
	TestEqual(TEXT("clock: never below 0:00"), FRobotLossCause::Clock(-3.f), FString(TEXT("0:00")));

	// ---- each cause, and the priority between them
	FRobotMatchFacts F;
	F.Taken = 610.f;
	TestTrue(TEXT("cause: nothing else, the damage race"), FRobotLossCause::Pick(F) == ERobotLossCause::Outdamaged);
	TestEqual(TEXT("line: damage race"), FRobotLossCause::Line(F, 340.4f), FString(TEXT("Out-damaged: dealt 340, took 610")));
	F.Overheats = 2;
	TestTrue(TEXT("cause: two overheats are not named"), FRobotLossCause::Pick(F) == ERobotLossCause::Outdamaged);
	F.Crits.Add(Taken(TEXT("reactor"), TEXT("Reactor breach"), TEXT("rear hull"), 51.f));
	TestTrue(TEXT("cause: a crit"), FRobotLossCause::Pick(F) == ERobotLossCause::Crit);
	TestEqual(TEXT("line: zone crit"), FRobotLossCause::Line(F, 0.f), FString(TEXT("Reactor breach at 0:51 (rear hull hit)")));
	{
		FRobotMatchFacts Random;
		Random.Crits.Add(Taken(TEXT("gyro"), TEXT("Gyro damaged"), TEXT(""), 12.f));
		TestEqual(TEXT("line: random crit names no zone"), FRobotLossCause::Line(Random, 0.f), FString(TEXT("Gyro damaged at 0:12")));
		TestTrue(TEXT("facts: crit ids"), Random.HasCrit(TEXT("gyro")) && !Random.HasCrit(TEXT("ammo")) && Random.CritIds() == TArray<FString>({ TEXT("gyro") }));
	}
	F.Overheats = 3;
	TestTrue(TEXT("cause: three overheats come before a crit"), FRobotLossCause::Pick(F) == ERobotLossCause::Overheats);
	TestEqual(TEXT("line: overheats"), FRobotLossCause::Line(F, 0.f), FString(TEXT("Overheated 3 times")));
	F.ImmobilisedAt = 31.f;
	TestTrue(TEXT("cause: immobilised comes before overheats"), FRobotLossCause::Pick(F) == ERobotLossCause::Immobilised);
	TestEqual(TEXT("line: immobilised"), FRobotLossCause::Line(F, 0.f), FString(TEXT("Immobilised at 0:31")));
	F.MainGunLostAt = 42.f;
	TestTrue(TEXT("cause: the main gun comes before immobilised"), FRobotLossCause::Pick(F) == ERobotLossCause::MainGunLost);
	TestEqual(TEXT("line: main gun"), FRobotLossCause::Line(F, 0.f), FString(TEXT("Main gun lost at 0:42")));
	F.CockpitBrokenAt = 40.f; F.OutAt = 65.f;
	TestTrue(TEXT("cause: a broken cockpit is not named when the core went"), FRobotLossCause::Pick(F) == ERobotLossCause::MainGunLost);
	F.bPilotOut = true;
	TestTrue(TEXT("cause: cockpit, then the pilot"), FRobotLossCause::Pick(F) == ERobotLossCause::CockpitThenPilot);
	TestEqual(TEXT("line: cockpit then pilot"), FRobotLossCause::Line(F, 0.f), FString(TEXT("Cockpit broken open at 0:40, then the pilot was knocked out")));
	F.GunsAtEnd = 0; F.bGunsLockedAtEnd = true;
	TestTrue(TEXT("cause: no guns left is not a heat lock"), FRobotLossCause::Pick(F) == ERobotLossCause::CockpitThenPilot);
	F.GunsAtEnd = 2;
	TestTrue(TEXT("cause: every gun locked by heat comes first"), FRobotLossCause::Pick(F) == ERobotLossCause::GunsLocked);
	TestEqual(TEXT("line: heat lock, pilot out"), FRobotLossCause::Line(F, 0.f), FString(TEXT("Pilot knocked out at 1:05 while every gun was locked by heat")));
	F.bPilotOut = false;
	TestEqual(TEXT("line: heat lock, core destroyed"), FRobotLossCause::Line(F, 0.f), FString(TEXT("Core destroyed at 1:05 while every gun was locked by heat")));
	F.bGunsLockedAtEnd = false;
	TestTrue(TEXT("cause: guns left that could fire are no heat lock"), FRobotLossCause::Pick(F) == ERobotLossCause::MainGunLost);

	// ---- the same lines in Russian (Content/Data/Localization/ru.json)
	FLocaleGuard Guard;
	FRobotLocale::SetLanguage(TEXT("ru"));
	TestEqual(TEXT("ru: main gun"), FRobotLocale::Tr(TEXT("Main gun lost at 0:42")), FString(TEXT("Основное оружие потеряно на 0:42")));
	TestEqual(TEXT("ru: immobilised"), FRobotLocale::Tr(TEXT("Immobilised at 0:31")), FString(TEXT("Обездвижен на 0:31")));
	TestEqual(TEXT("ru: overheats"), FRobotLocale::Tr(TEXT("Overheated 3 times")), FString(TEXT("Перегревов за бой: 3")));
	TestEqual(TEXT("ru: zone crit"), FRobotLocale::Tr(TEXT("Reactor breach at 0:51 (rear hull hit)")), FString(TEXT("Пробой реактора на 0:51 (попадание в корму)")));
	TestEqual(TEXT("ru: random crit"), FRobotLocale::Tr(TEXT("Gyro damaged at 0:12")), FString(TEXT("Повреждён гироскоп на 0:12")));
	TestEqual(TEXT("ru: damage race"), FRobotLocale::Tr(TEXT("Out-damaged: dealt 340, took 610")), FString(TEXT("Проигран размен урона: нанесено 340, получено 610")));
	TestEqual(TEXT("ru: heat lock"), FRobotLocale::Tr(TEXT("Core destroyed at 1:05 while every gun was locked by heat")), FString(TEXT("Ядро уничтожено на 1:05, пока всё оружие было заблокировано перегревом")));
	TestEqual(TEXT("ru: the attacker's crit notice"), FRobotLocale::Tr(TEXT("Ammo cook-off (ammo feed hit)")), FString(TEXT("Детонация боекомплекта (попадание в подачу боепитания)")));
	TestEqual(TEXT("ru: the victim's log line"), FRobotLocale::Tr(TEXT("Bob: Cockpit jolt (cockpit hit)")), FString(TEXT("Bob: удар по кабине (попадание в кабину)")));
	return true;
}
#endif
