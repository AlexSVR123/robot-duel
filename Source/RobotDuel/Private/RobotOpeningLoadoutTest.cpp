#include "RobotOpeningLoadout.h"
#include "RobotFusionAssembly.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotOpeningFundingTest, "RobotDuel.Shop.OpeningFunding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotOpeningFundingTest::RunTest(const FString&)
{
	FRobotDuelData D;
	FString Json;
	if (!TestTrue(TEXT("authored game data loads"), FFileHelper::LoadFileToString(Json,
		*(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json")))
		&& FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	TestTrue(TEXT("original pilots have an opening choice beyond the recruit wallet"),
		D.War.OpeningCredits > D.War.StartCredits && D.War.StartCredits == 150.f);
	TestTrue(TEXT("the starter has positive damage/fire rate and no replacement sellback value"),
		D.Weapons.Contains(TEXT("basicMg")) && D.Weapons[TEXT("basicMg")].Damage > 0.f
		&& D.Weapons[TEXT("basicMg")].FireRate > 0.f
		&& URobotDuelDataSubsystem::WeaponPrice(D, TEXT("basicMg")) == 0);
	int32 CheapestFusion = MAX_int32, EarlyRecipes = 0;
	for (int32 Recipe = 0; Recipe < D.Fusions.Num(); ++Recipe)
	{
		const auto* Weapon = D.Weapons.Find(D.Fusions[Recipe].Result);
		if (!Weapon || Weapon->FuseTier != 1) continue;
		const auto Plan = RobotFusionAssembly::Plan(D, Recipe, TEXT("basicMg"), TMap<FString, int32>());
		// A starter is not a recipe ingredient. Assembly on an empty hand has
		// the same bill because the free starter also yields no trade-in credit.
		const auto Empty = RobotFusionAssembly::Plan(D, Recipe, FString(), TMap<FString, int32>());
		if (Empty) { CheapestFusion = FMath::Min(CheapestFusion, Empty->Cost()); ++EarlyRecipes; }
		TestTrue(TEXT("free starter cannot reduce the first Fusion recipe bill"),
			!Plan || (Empty && Plan->Cost() == Empty->Cost()));
	}
	TestTrue(TEXT("every first-tier Fusion requires earning beyond the opening budget"),
		EarlyRecipes > 0 && CheapestFusion > D.War.OpeningCredits);
	for (const auto& Preset : D.Presets)
	{
		const FRobotLoadout& Frame = Preset.Loadout;
		const FChassisDef* Chassis = D.Chassis.Find(Frame.Chassis);
		if (!Chassis || Chassis->Slots.IsEmpty()) continue;
		const auto Opening = FRobotOpeningLoadout::NewParticipant(D, Frame, TEXT("hard"), ERobotWarEntry::Original);
		TestTrue(TEXT("each preset keeps only its chosen frame and one free first-slot MG"),
			Opening.Lo.Chassis == Frame.Chassis && Opening.Lo.Legs == Frame.Legs
			&& Opening.Lo.Reactor == Frame.Reactor && Opening.Lo.Armor == Frame.Armor
			&& Opening.Lo.Weapons.Num() == 1 && Opening.Lo.Weapons.FindRef(Chassis->Slots[0]) == TEXT("basicMg")
			&& Opening.Lo.Modules.IsEmpty() && Opening.Credits == D.War.OpeningCredits && Opening.Skill == TEXT("hard"));
		const auto Hired = FRobotOpeningLoadout::NewParticipant(D, Frame, TEXT("normal"), ERobotWarEntry::Hired);
		TestTrue(TEXT("a paid recruit keeps advertised weapons/modules with the separate smaller wallet"),
			Hired.Credits == D.War.StartCredits && Hired.Lo.Weapons.OrderIndependentCompareEqual(Frame.Weapons)
			&& Hired.Lo.Modules == Frame.Modules && Hired.Skill == TEXT("normal"));
	}
	if (D.Presets.IsEmpty()) return false;
	FWarSide Player = FRobotOpeningLoadout::NewParticipant(D, D.Presets[0].Loadout, TEXT("normal"), ERobotWarEntry::Original);
	FWarSide Ai = FRobotOpeningLoadout::NewParticipant(D, D.Presets[0].Loadout, TEXT("normal"), ERobotWarEntry::Original);
	Player.Credits -= D.War.Prices.Weapons.FindRef(TEXT("mg"));
	Player.Earned = 120.f; Player.Hired = 2; Player.Kills = 7; Player.RespawnAt = 5.f;
	Player.Wl.Add(TEXT("mg"), 3); Player.Mk.Add(TEXT("coolant"), 3);
	Player.Pmk.Add(TEXT("arm:brawler"), 2); Player.Salv.Add(TEXT("w:mg"), 2);
	Player.Perks.Add(TPair<FString, int32>(TEXT("coolant"), 1)); Player.bPlanMade = true; Player.bOpeningBought = true;
	TestEqual(TEXT("spending one original wallet cannot spend another"), Ai.Credits, D.War.OpeningCredits);
	Player = FRobotOpeningLoadout::NewParticipant(D, D.Presets[0].Loadout, TEXT("normal"), ERobotWarEntry::Original);
	TestTrue(TEXT("a fresh match clears previous money, death/upgrade/perk progress and does not count grant as earnings"),
		Player.Credits == D.War.OpeningCredits && Player.Earned == 0.f && Player.Kills == 0 && Player.Hired == 0
		&& Player.RespawnAt < 0.f && Player.Wl.IsEmpty() && Player.Mk.IsEmpty()
		&& Player.Pmk.IsEmpty() && Player.Salv.IsEmpty() && Player.Perks.IsEmpty() && !Player.bPlanMade && !Player.bOpeningBought);
	D.War.OpeningCredits = 777.f; D.War.StartCredits = 13.f;
	D.War.OpeningSeconds = 20.f;
	TestEqual(TEXT("offline and online use the same authored preparation length"), FRobotOpeningLoadout::PreparationSeconds(D.War), 20.f);
	D.War.OpeningSeconds = 1000.f;
	TestEqual(TEXT("preparation cannot keep a server waiting for an unbounded period"), FRobotOpeningLoadout::PreparationSeconds(D.War), 60.f);
	D.War.OpeningSeconds = std::numeric_limits<float>::quiet_NaN();
	TestEqual(TEXT("invalid preparation duration falls back to the ordinary countdown"), FRobotOpeningLoadout::PreparationSeconds(D.War), 3.f);
	TestEqual(TEXT("the two data settings remain independent"),
		FRobotOpeningLoadout::Credits(D.War, ERobotWarEntry::Original), 777.f);
	TestEqual(TEXT("changing opening funding leaves recruit funding independent"),
		FRobotOpeningLoadout::Credits(D.War, ERobotWarEntry::Hired), 13.f);
	D.War.OpeningCredits = -1.f;
	TestEqual(TEXT("negative authored opening funds cannot create debt"),
		FRobotOpeningLoadout::Credits(D.War, ERobotWarEntry::Original), 0.f);
	D.War.OpeningCredits = std::numeric_limits<float>::quiet_NaN();
	TestEqual(TEXT("nonfinite authored funds cannot enter an economy"),
		FRobotOpeningLoadout::Credits(D.War, ERobotWarEntry::Original), 0.f);
	return true;
}
#endif
