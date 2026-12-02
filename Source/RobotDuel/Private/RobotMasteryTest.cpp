#include "RobotMastery.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotDuelData.h"
#include "RobotProfile.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotMasteryTest, "RobotDuel.Profile.Mastery", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotMasteryTest::RunTest(const FString&)
{
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	const FMasteryRules& R = D.Mastery;

	// ---- the data: five rising levels for guns and for frames, each with a name
	for (const TArray<int32>* Steps : { &R.Gun, &R.Frame })
	{
		TestEqual(TEXT("five levels"), Steps->Num(), 5);
		TestEqual(TEXT("every threshold counts (they rise)"), FRobotMastery::MaxLevel(*Steps), Steps->Num());
		TestTrue(TEXT("the first level needs play"), Steps->Num() > 0 && (*Steps)[0] > 0);
	}
	TestEqual(TEXT("a name per level"), R.LevelNames.Num(), 5);
	TestTrue(TEXT("a kill is worth points"), R.KillPoints > 0.f);

	// ---- levels
	TestEqual(TEXT("no points, no level"), FRobotMastery::Level(R.Gun, 0), 0);
	TestEqual(TEXT("just under the first threshold"), FRobotMastery::Level(R.Gun, R.Gun[0] - 1), 0);
	TestEqual(TEXT("at the first threshold"), FRobotMastery::Level(R.Gun, R.Gun[0]), 1);
	TestEqual(TEXT("at the last threshold"), FRobotMastery::Level(R.Gun, R.Gun.Last()), 5);
	TestEqual(TEXT("far past the top stays at the top"), FRobotMastery::Level(R.Gun, 4000000000LL), 5);
	TestEqual(TEXT("a threshold that does not rise ends the ladder"), FRobotMastery::Level({ 100, 300, 200, 900 }, 5000), 2);
	TestEqual(TEXT("an empty ladder has no levels"), FRobotMastery::Level({}, 5000), 0);
	TestEqual(TEXT("kills add points"), FRobotMastery::Points(R, 1000, 2), int64(1000) + FMath::RoundToInt64(2. * R.KillPoints));
	TestEqual(TEXT("negative counts are nothing"), FRobotMastery::Points(R, -50, -3), int64(0));
	int64 From = 0, To = 0;
	TestTrue(TEXT("level 0 spans to the first threshold"), FRobotMastery::LevelSpan(R.Gun, 0, From, To) && From == 0 && To == R.Gun[0]);
	TestTrue(TEXT("level 2 spans to the third threshold"), FRobotMastery::LevelSpan(R.Gun, 2, From, To) && From == R.Gun[1] && To == R.Gun[2]);
	TestFalse(TEXT("the top level has no next"), FRobotMastery::LevelSpan(R.Gun, 5, From, To));
	TestEqual(TEXT("level names"), FRobotMastery::LevelName(R, 1), R.LevelNames[0]);

	// ---- adding a match to a profile
	const FString Gun = TEXT("autocannon"), Frame = TEXT("scout");
	if (!TestTrue(TEXT("the test's gun and frame exist"), D.Weapons.Contains(Gun) && D.Chassis.Contains(Frame))) return false;
	FRobotProfile P;
	TMap<FString, FRobotItemTally> Match;
	Match.Add(TEXT("gun:") + Gun, { float(R.Gun[0]) - 400.f, 1 }); // 400 short on damage: a kill worth that much covers it
	Match.Add(TEXT("frame:") + Frame, { 1234.4f, 1 });
	Match.Add(TEXT("gun:noSuchGun"), { 5000.f, 3 });
	Match.Add(TEXT("frame:noSuchFrame"), { 5000.f, 3 });
	Match.Add(TEXT("banner:plain"), { 5000.f, 3 });
	Match.Add(TEXT("gun:mg"), { 0.f, 0 });
	TArray<FString> Lines;
	TestTrue(TEXT("a match changes the profile"), FRobotMastery::Add(D, P, Match, &Lines));
	TestEqual(TEXT("gun damage is saved"), P.GunMastery.FindRef(Gun), R.Gun[0] - 400);
	TestEqual(TEXT("gun kills are saved"), P.GunKills.FindRef(Gun), 1);
	TestEqual(TEXT("frame damage is rounded"), P.FrameMastery.FindRef(Frame), 1234);
	TestEqual(TEXT("frame kills are saved"), P.FrameKills.FindRef(Frame), 1);
	TestTrue(TEXT("ids the data does not have are ignored"), !P.GunMastery.Contains(TEXT("noSuchGun")) && !P.FrameMastery.Contains(TEXT("noSuchFrame")) && P.GunMastery.Num() == 1 && P.FrameMastery.Num() == 1);
	TestEqual(TEXT("the kill carried the gun to level 1"), FRobotMastery::GunLevel(R, P, Gun), R.KillPoints >= 400.f ? 1 : 0);
	TestTrue(TEXT("the results screen gets a line per item"), Lines.Num() >= 2 && Lines.Num() <= 4);
	if (R.KillPoints >= 400.f) TestTrue(TEXT("the level-up comes first"), Lines.Num() > 0 && Lines[0].Contains(TEXT("mastery 1")));

	// a second match accumulates and levels the frame up
	Match.Reset();
	Match.Add(TEXT("frame:") + Frame, { float(R.Frame[1]), 0 });
	Lines.Reset();
	const int32 Before = FRobotMastery::FrameLevel(R, P, Frame);
	TestTrue(TEXT("second match"), FRobotMastery::Add(D, P, Match, &Lines));
	TestEqual(TEXT("damage accumulates"), P.FrameMastery.FindRef(Frame), 1234 + R.Frame[1]);
	TestTrue(TEXT("the frame levelled up"), FRobotMastery::FrameLevel(R, P, Frame) >= 2 && FRobotMastery::FrameLevel(R, P, Frame) > Before);
	TestTrue(TEXT("what the level unlocked is named"), Lines.ContainsByPredicate([](const FString& L) { return L.StartsWith(TEXT("Unlocked for ")); }));

	// nothing done, nothing changed; huge and broken numbers stay inside the profile's limits
	Match.Reset();
	Match.Add(TEXT("gun:") + Gun, { 0.f, 0 });
	TestFalse(TEXT("an empty match changes nothing"), FRobotMastery::Add(D, P, Match));
	Match.Reset();
	Match.Add(TEXT("gun:") + Gun, { 3.0e12f, 2000000000 });
	Match.Add(TEXT("frame:") + Frame, { std::numeric_limits<float>::quiet_NaN(), 0 });
	FRobotMastery::Add(D, P, Match);
	FRobotMastery::Add(D, P, Match);
	TestTrue(TEXT("counts are capped"), P.GunMastery.FindRef(Gun) == 1000000000 && P.GunKills.FindRef(Gun) == 1000000000);
	TestEqual(TEXT("a broken number adds nothing"), P.FrameMastery.FindRef(Frame), 1234 + R.Frame[1]);
	TestEqual(TEXT("the top level holds"), FRobotMastery::GunLevel(R, P, Gun), 5);

	// many items in one match: the summary stays short
	Match.Reset();
	int32 N = 0;
	for (const TPair<FString, FWeaponDef>& W : D.Weapons) if (N++ < 12) Match.Add(TEXT("gun:") + W.Key, { 50.f, 0 });
	Lines.Reset();
	FRobotProfile Many;
	FRobotMastery::Add(D, Many, Match, &Lines, 4);
	TestTrue(TEXT("at most four lines, the last one counts the rest"), Lines.Num() == 4 && Lines.Last().Contains(TEXT("more")));

	// ---- the profile keeps it: save, load, and an older file without the new fields
	const FString Dir = FPaths::ProjectIntermediateDir() / TEXT("MasteryTest-") + FGuid::NewGuid().ToString();
	FRobotProfile Saved;
	Saved.GunMastery.Add(Gun, 7000); Saved.GunKills.Add(Gun, 9); Saved.FrameMastery.Add(Frame, 21000); Saved.FrameKills.Add(Frame, 4);
	Saved.Unlocked = { TEXT("paint.event") };
	TestTrue(TEXT("save"), FRobotProfileStore::Save(Dir, Saved));
	FRobotProfile Loaded;
	TestTrue(TEXT("load"), FRobotProfileStore::Load(Dir, Loaded) == ERobotProfileLoad::Loaded);
	TestTrue(TEXT("mastery survives a restart"), Loaded.GunMastery.FindRef(Gun) == 7000 && Loaded.GunKills.FindRef(Gun) == 9 && Loaded.FrameMastery.FindRef(Frame) == 21000 && Loaded.FrameKills.FindRef(Frame) == 4);
	TestTrue(TEXT("granted items survive a restart"), Loaded.Unlocked == Saved.Unlocked);
	TestEqual(TEXT("levels come back the same"), FRobotMastery::GunLevel(R, Loaded, Gun), FRobotMastery::GunLevel(R, Saved, Gun));
	FRobotProfile Old;
	TestTrue(TEXT("a profile from before mastery kills reads"), FRobotProfile::FromJson(TEXT("{\"version\":1,\"experience\":10,\"gunMastery\":{\"mg\":42}}"), Old));
	TestTrue(TEXT("and has no kills or grants"), Old.GunMastery.FindRef(TEXT("mg")) == 42 && Old.GunKills.IsEmpty() && Old.FrameKills.IsEmpty() && Old.Unlocked.IsEmpty());
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}
#endif
