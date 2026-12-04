#include "RobotProfile.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Dom/JsonObject.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotProfileTest, "RobotDuel.Profile.SaveLoad", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotProfileTest::RunTest(const FString&)
{
	IFileManager& FM = IFileManager::Get();
	const FString Base = FPaths::ProjectIntermediateDir() / TEXT("ProfileTest-") + FGuid::NewGuid().ToString();
	auto Write = [](const FString& Path, const FString& Text) { return FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM); };
	auto Read = [](const FString& Path) { FString S; FFileHelper::LoadFileToString(S, *Path); return S; };

	// ---- save, load, backup ----
	{
		const FString Dir = Base / TEXT("roundtrip");
		FRobotProfile P;
		TestTrue(TEXT("no file is a new profile"), FRobotProfileStore::Load(Dir, P) == ERobotProfileLoad::Fresh);
		TestFalse(TEXT("loading writes nothing"), FRobotProfileStore::HasFiles(Dir));
		P.Experience = 5000000000LL; P.Rank = 7;
		P.Codex = { TEXT("plasmaH") };
		P.GunMastery.Add(TEXT("mg"), 42); P.FrameMastery.Add(TEXT("aegis"), 5); P.Contracts.Add(TEXT("daily-1"), 2);
		P.Cosmetics.Add(TEXT("paint"), TEXT("ember"));
		TestTrue(TEXT("first save"), FRobotProfileStore::Save(Dir, P));
		TestFalse(TEXT("no backup before a second save"), FM.FileExists(*(Dir / TEXT("profile.bak.json"))));

		FRobotProfile L;
		TestTrue(TEXT("saved file loads"), FRobotProfileStore::Load(Dir, L) == ERobotProfileLoad::Loaded);
		TestEqual(TEXT("experience above 32 bits"), L.Experience, P.Experience);
		TestEqual(TEXT("rank"), L.Rank, 7);
		TestTrue(TEXT("codex"), L.Codex == P.Codex);
		TestEqual(TEXT("gun mastery"), L.GunMastery.FindRef(TEXT("mg")), 42);
		TestEqual(TEXT("frame mastery"), L.FrameMastery.FindRef(TEXT("aegis")), 5);
		TestEqual(TEXT("contracts"), L.Contracts.FindRef(TEXT("daily-1")), 2);
		TestTrue(TEXT("cosmetics"), L.Cosmetics.FindRef(TEXT("paint")) == TEXT("ember"));
		TestEqual(TEXT("version"), L.Version, FRobotProfile::CurrentVersion);
		TestFalse(TEXT("created stamp"), L.Created.IsEmpty());

		L.Experience = 5000000100LL;
		TestTrue(TEXT("second save"), FRobotProfileStore::Save(Dir, L));
		TestFalse(TEXT("temporary file is gone"), FM.FileExists(*(Dir / TEXT("profile.json.tmp"))));

		// ---- a truncated file falls back to the backup, which holds the save before ----
		const FString Good = Read(Dir / TEXT("profile.json"));
		Write(Dir / TEXT("profile.json"), Good.Left(Good.Len() / 2));
		FRobotProfile B;
		TestTrue(TEXT("truncated file uses the backup"), FRobotProfileStore::Load(Dir, B) == ERobotProfileLoad::FromBackup);
		TestEqual(TEXT("backup is the previous save"), B.Experience, 5000000000LL);
		TestTrue(TEXT("damaged file is kept aside"), FM.FileExists(*(Dir / TEXT("profile.corrupt.json"))));
		B.Experience += 1;
		TestTrue(TEXT("save over a damaged file"), FRobotProfileStore::Save(Dir, B));
		FRobotProfile Kept;
		bool bMigrated = false;
		TestTrue(TEXT("a damaged file never replaces a good backup"), FRobotProfile::FromJson(Read(Dir / TEXT("profile.bak.json")), Kept, &bMigrated) && Kept.Experience == 5000000000LL);
		TestTrue(TEXT("repaired profile loads"), FRobotProfileStore::Load(Dir, Kept) == ERobotProfileLoad::Loaded && Kept.Experience == 5000000001LL);

		// ---- profile.json lost between the two moves of a save ----
		FM.Delete(*(Dir / TEXT("profile.json")));
		TestTrue(TEXT("missing file uses the backup"), FRobotProfileStore::Load(Dir, Kept) == ERobotProfileLoad::FromBackup);

		// ---- both damaged: a new profile, and play goes on ----
		Write(Dir / TEXT("profile.json"), TEXT("\x01\x02 not json {{{"));
		Write(Dir / TEXT("profile.bak.json"), TEXT(""));
		FRobotProfile N;
		N.Experience = 99;
		TestTrue(TEXT("two damaged files reset"), FRobotProfileStore::Load(Dir, N) == ERobotProfileLoad::Reset);
		TestEqual(TEXT("reset profile is empty"), N.Experience, 0LL);
		TestTrue(TEXT("save after reset"), FRobotProfileStore::Save(Dir, N));
		TestTrue(TEXT("load after reset"), FRobotProfileStore::Load(Dir, N) == ERobotProfileLoad::Loaded);
	}

	// ---- an empty file with no backup ----
	{
		const FString Dir = Base / TEXT("empty");
		Write(Dir / TEXT("profile.json"), TEXT(""));
		FRobotProfile P;
		TestTrue(TEXT("empty file resets"), FRobotProfileStore::Load(Dir, P) == ERobotProfileLoad::Reset);
	}

	// ---- an older version migrates and is rewritten as the current one; the old file becomes the backup ----
	{
		const FString Dir = Base / TEXT("migrate");
		Write(Dir / TEXT("profile.json"), TEXT("{\"experience\":1200,\"frames\":[\"scout\"],\"gunMastery\":{\"mg\":9}}"));
		FRobotProfile P;
		TestTrue(TEXT("unversioned file migrates"), FRobotProfileStore::Load(Dir, P) == ERobotProfileLoad::Migrated);
		TestEqual(TEXT("migrated version"), P.Version, FRobotProfile::CurrentVersion);
		TestEqual(TEXT("migrated experience"), P.Experience, 1200LL);
		TestEqual(TEXT("migrated mastery"), P.GunMastery.FindRef(TEXT("mg")), 9);
		TestTrue(TEXT("save migrated"), FRobotProfileStore::Save(Dir, P));
		TestTrue(TEXT("migrated file is current"), FRobotProfileStore::Load(Dir, P) == ERobotProfileLoad::Loaded && P.Experience == 1200);
		TestTrue(TEXT("old file kept as backup"), Read(Dir / TEXT("profile.bak.json")).Contains(TEXT("1200")));
	}

	// ---- a hand-edited file: wrong types and impossible values are repaired, the rest is kept ----
	{
		FRobotProfile P;
		bool bMigrated = true;
		const FString Edited = TEXT("{\"version\":2,\"experience\":-50,\"rank\":\"general\",\"tokens\":1e30,\"frames\":\"all\",")
			TEXT("\"codex\":[1,\"a\",\"a\",\"\"],\"gunMastery\":{\"mg\":-3,\"laser\":7.9,\"bad\":\"q\"},\"contracts\":[1,2],\"cosmetics\":{\"paint\":5,\"decal\":\"skull\"}}");
		TestTrue(TEXT("hand-edited file is readable"), FRobotProfile::FromJson(Edited, P, &bMigrated));
		TestFalse(TEXT("current version is not a migration"), bMigrated);
		TestEqual(TEXT("negative experience"), P.Experience, 0LL);
		TestEqual(TEXT("text rank"), P.Rank, 0);
		TestTrue(TEXT("codex keeps valid unique ids"), P.Codex.Num() == 1 && P.Codex[0] == TEXT("a"));
		TestEqual(TEXT("negative mastery"), P.GunMastery.FindRef(TEXT("mg")), 0);
		TestEqual(TEXT("fractional mastery"), P.GunMastery.FindRef(TEXT("laser")), 7);
		TestFalse(TEXT("text mastery dropped"), P.GunMastery.Contains(TEXT("bad")));
		TestEqual(TEXT("contracts of the wrong type"), P.Contracts.Num(), 0);
		TestTrue(TEXT("cosmetics keep valid entries"), P.Cosmetics.Num() == 1 && P.Cosmetics.FindRef(TEXT("decal")) == TEXT("skull"));
		TestFalse(TEXT("an array is not a profile"), FRobotProfile::FromJson(TEXT("[1,2]"), P));
		TestFalse(TEXT("a bare word is not a profile"), FRobotProfile::FromJson(TEXT("null"), P));
	}

	// ---- frames and tokens are retired (all 13 frames are open): an old profile that has them loads, and they are
	//      kept as fields this build does not know, written back as they were ----
	{
		const FString Dir = Base / TEXT("retired");
		Write(Dir / TEXT("profile.json"), TEXT("{\"version\":1,\"experience\":300,\"rank\":1,\"frames\":[\"scout\",\"aegis\"],\"tokens\":2,\"codex\":[\"mg\"]}"));
		FRobotProfile P;
		TestTrue(TEXT("a version 1 profile with frames and tokens migrates"), FRobotProfileStore::Load(Dir, P) == ERobotProfileLoad::Migrated);
		TestEqual(TEXT("retired fields survive the garage migration"), P.Version, FRobotProfile::CurrentVersion);
		TestEqual(TEXT("the rest of it is read"), P.Experience, 300LL);
		TestTrue(TEXT("codex beside the retired fields"), P.Codex.Num() == 1 && P.Codex[0] == TEXT("mg"));
		auto Kept = [this](const FRobotProfile& Q, const TCHAR* When)
		{
			const TArray<TSharedPtr<FJsonValue>>* Frames = nullptr;
			double Tokens = 0.;
			TestTrue(FString(TEXT("retired frames kept ")) + When, Q.Unknown.IsValid() && Q.Unknown->TryGetArrayField(TEXT("frames"), Frames) && Frames && Frames->Num() == 2);
			TestTrue(FString(TEXT("retired tokens kept ")) + When, Q.Unknown.IsValid() && Q.Unknown->TryGetNumberField(TEXT("tokens"), Tokens) && Tokens == 2.);
		};
		Kept(P, TEXT("on load"));
		TestTrue(TEXT("save with the retired fields"), FRobotProfileStore::Save(Dir, P));
		FRobotProfile Q;
		TestTrue(TEXT("reload with the retired fields"), FRobotProfileStore::Load(Dir, Q) == ERobotProfileLoad::Loaded);
		Kept(Q, TEXT("after a save"));
		const FString Fresh = FRobotProfile().ToJson();
		TestFalse(TEXT("a new profile writes no frames or tokens"), Fresh.Contains(TEXT("\"frames\"")) || Fresh.Contains(TEXT("\"tokens\"")));
		// a hand-edited value of either keeps its shape: this build does not read it
		FRobotProfile E;
		TestTrue(TEXT("odd retired values load"), FRobotProfile::FromJson(TEXT("{\"version\":1,\"tokens\":1e30,\"frames\":\"all\"}"), E));
		FString All;
		TestTrue(TEXT("odd retired values are kept as they were"), E.Unknown.IsValid() && E.Unknown->TryGetStringField(TEXT("frames"), All) && All == TEXT("all") && E.Unknown->HasField(TEXT("tokens")));
	}

	// ---- a file from a newer build keeps its version and the fields this build does not know ----
	{
		const FString Dir = Base / TEXT("newer");
		Write(Dir / TEXT("profile.json"), TEXT("{\"version\":99,\"experience\":10,\"seasonPass\":{\"tier\":3}}"));
		FRobotProfile P;
		TestTrue(TEXT("newer file loads"), FRobotProfileStore::Load(Dir, P) == ERobotProfileLoad::Loaded);
		TestEqual(TEXT("newer version kept"), P.Version, 99);
		P.Experience = 25;
		TestTrue(TEXT("save newer"), FRobotProfileStore::Save(Dir, P));
		FRobotProfile Q;
		TestTrue(TEXT("reload newer"), FRobotProfileStore::Load(Dir, Q) == ERobotProfileLoad::Loaded);
		TestEqual(TEXT("version survives a save"), Q.Version, 99);
		TestEqual(TEXT("own field updated"), Q.Experience, 25LL);
		const TSharedPtr<FJsonObject>* Pass = nullptr;
		TestTrue(TEXT("unknown field survives a save"), Q.Unknown.IsValid() && Q.Unknown->TryGetObjectField(TEXT("seasonPass"), Pass) && Pass && (*Pass)->GetIntegerField(TEXT("tier")) == 3);
	}

	FM.DeleteDirectory(*Base, false, true);
	return true;
}
#endif
