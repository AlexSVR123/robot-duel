// Drone armour (docs/BALANCE.md, rules.droneArmor): drone hit points follow the median gun DPS of each fusion tier, so a
// drone lasts about as long against tier III guns as against tier 0 ones, and the robot's deflector, reactive armour and
// energy shield cover its drones with the same rules as its plates and field.
#include "RobotModules.h"
#include "RobotDuelData.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotDroneArmorTest, "RobotDuel.Balance.DroneArmor", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotDroneArmorTest::RunTest(const FString&)
{
	using FData = URobotDuelDataSubsystem;
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	FData::CompressFusionGains(D); // the numbers the game plays with
	const FDroneArmorRules& A = D.Rules.DroneArmor;

	// the tier factors: one per tier, rising, starting at 1, and close to the median gun DPS growth of each tier
	if (!TestEqual(TEXT("one hit point factor per fusion tier 0..III"), A.TierHp.Num(), 4)) return false;
	TestEqual(TEXT("tier 0 drones keep their authored hit points"), A.TierHp[0], 1.f);
	TArray<float> Dps[4];
	for (const TPair<FString, FWeaponDef>& W : D.Weapons) Dps[FMath::Clamp(W.Value.FuseTier, 0, 3)].Add(FData::WeaponDps(W.Value));
	auto Median = [](TArray<float> V) { V.Sort(); return V.Num() ? (V.Num() % 2 ? V[V.Num() / 2] : .5f * (V[V.Num() / 2 - 1] + V[V.Num() / 2])) : 0.f; };
	const float Base = Median(Dps[0]);
	for (int32 T = 1; T < 4; ++T)
	{
		TestTrue(*FString::Printf(TEXT("tier %d factor is not below tier %d"), T, T - 1), A.TierHp[T] >= A.TierHp[T - 1]);
		const float Growth = Median(Dps[T]) / FMath::Max(1.f, Base);
		AddInfo(FString::Printf(TEXT("tier %d: median gun DPS x%.2f of tier 0, drone hit points x%.2f"), T, Growth, A.TierHp[T]));
		TestTrue(*FString::Printf(TEXT("tier %d drone hit points follow the median gun DPS growth within 15%%"), T), Dps[T].Num() > 0 && FMath::Abs(A.TierHp[T] / Growth - 1.f) <= .15f);
	}

	// the gear factor: tier, then the gun's MK / grade bonus, never below 1 or above MaxScale
	TestEqual(TEXT("a tier 0 gun at MK0 gives the authored hit points"), ARobotDrone::GearScale(A, 0, 1.f), 1.f);
	TestTrue(TEXT("a tier III gun gives the tier III factor"), FMath::IsNearlyEqual(ARobotDrone::GearScale(A, 3, 1.f), FMath::Min(A.TierHp[3], A.MaxScale), .001f));
	TestTrue(TEXT("MK levels add their damage bonus"), FMath::IsNearlyEqual(ARobotDrone::GearScale(A, 1, 1.2f), FMath::Min(A.TierHp[1] * (1.f + .2f * A.LevelFollow), A.MaxScale), .001f));
	TestTrue(TEXT("a tier past the table uses the last entry"), FMath::IsNearlyEqual(ARobotDrone::GearScale(A, 7, 1.f), ARobotDrone::GearScale(A, 3, 1.f), .001f));
	TestEqual(TEXT("the factor is capped"), ARobotDrone::GearScale(A, 3, 100.f), FMath::Max(1.f, A.MaxScale));
	TestEqual(TEXT("a damage malus never makes drones weaker"), ARobotDrone::GearScale(A, 0, .5f), 1.f);
	FDroneArmorRules Empty;
	TestEqual(TEXT("no tier table: factor 1"), ARobotDrone::GearScale(Empty, 3, 1.f), 1.f);

	const FRulesDef& R = D.Rules;
	// no defensive modules: every point reaches the hull
	{
		ARobotDrone::FGuard G;
		const ARobotDrone::FHitSplit H = ARobotDrone::Filter(R, G, TEXT("bullet"), 30.f, 0.f);
		TestTrue(TEXT("unguarded drone takes the full hit"), H.Hull == 30.f && H.Field == 0.f && !H.bGlance && !H.bReactive);
	}
	// deflector: bullets and rails may glance and only scrape; beams never glance
	{
		ARobotDrone::FGuard G; G.Glance = .3f;
		const ARobotDrone::FHitSplit Hit = ARobotDrone::Filter(R, G, TEXT("bullet"), 40.f, .1f);
		TestTrue(TEXT("a lucky bullet glances off for the scrape share"), Hit.bGlance && FMath::IsNearlyEqual(Hit.Hull, 40.f * R.Ricochet.Scrape, .01f));
		TestFalse(TEXT("a roll above the glance chance hits fully"), ARobotDrone::Filter(R, G, TEXT("rail"), 40.f, .5f).bGlance);
		TestFalse(TEXT("a beam never glances"), ARobotDrone::Filter(R, G, TEXT("beam"), 40.f, 0.f).bGlance);
	}
	// reactive armour: one charge, spent by the first heavy hit only
	{
		ARobotDrone::FGuard G; G.Cut = .5f;
		const ARobotDrone::FHitSplit Light = ARobotDrone::Filter(R, G, TEXT("bullet"), R.DroneArmor.ReactiveMin * .5f, 1.f);
		TestTrue(TEXT("a light hit does not set the charge off"), !Light.bReactive && !G.bReactiveSpent);
		const ARobotDrone::FHitSplit Heavy = ARobotDrone::Filter(R, G, TEXT("shell"), 60.f, 1.f);
		TestTrue(TEXT("the first heavy hit is cut by the module's share"), Heavy.bReactive && G.bReactiveSpent && FMath::IsNearlyEqual(Heavy.Hull, 30.f, .01f));
		TestEqual(TEXT("the next heavy hit lands in full"), ARobotDrone::Filter(R, G, TEXT("shell"), 60.f, 1.f).Hull, 60.f);
	}
	// the field: soaks with the robot field's pass and drain rules, overflow reaches the hull
	{
		ARobotDrone::FGuard G; G.FieldHp = 10.f;
		const ARobotDrone::FHitSplit Small = ARobotDrone::Filter(R, G, TEXT("shell"), 6.f, 1.f);
		TestTrue(TEXT("the field soaks a small blast completely"), Small.Hull == 0.f && FMath::IsNearlyEqual(Small.Field, 6.f, .01f) && FMath::IsNearlyEqual(G.FieldHp, 4.f, .01f));
		const ARobotDrone::FHitSplit Big = ARobotDrone::Filter(R, G, TEXT("shell"), 30.f, 1.f);
		TestTrue(TEXT("a hit bigger than the field breaks through with the rest"), FMath::IsNearlyEqual(Big.Field, 4.f, .01f) && FMath::IsNearlyEqual(Big.Hull, 26.f, .01f) && G.FieldHp <= 0.f);
		ARobotDrone::FGuard Fire; Fire.FieldHp = 50.f;
		const float* FlamePass = R.Shield.Pass.Find(TEXT("flame"));
		if (FlamePass && *FlamePass >= 1.f) TestTrue(TEXT("flames pass the field as they pass the robot's"), ARobotDrone::Filter(R, Fire, TEXT("flame"), 20.f, 1.f).Hull == 20.f && Fire.FieldHp == 50.f);
		ARobotDrone::FGuard Rail; Rail.FieldHp = 500.f;
		const float* RailPass = R.Shield.Pass.Find(TEXT("rail"));
		const ARobotDrone::FHitSplit Through = ARobotDrone::Filter(R, Rail, TEXT("rail"), 100.f, 1.f);
		TestTrue(TEXT("rails partly burn through a full field"), FMath::IsNearlyEqual(Through.Hull, 100.f * FMath::Clamp(RailPass ? *RailPass : 0.f, 0.f, 1.f), .01f));
	}
	TestTrue(TEXT("each drone's field is a share of the robot's field"), A.FieldShare > 0.f && A.FieldShare < 1.f);
	return true;
}
#endif
