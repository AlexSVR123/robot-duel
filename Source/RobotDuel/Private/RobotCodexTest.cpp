#include "RobotCodex.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotProfile.h"
#include "RobotWeaponIconArt.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotCodexTest, "RobotDuel.Profile.Codex", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotCodexTest::RunTest(const FString&)
{
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;

	// ---- the tree the issue names: 85 recipes, 47 fused guns, every one in exactly one branch and with an icon
	TestEqual(TEXT("recipes"), D.Fusions.Num(), 85);
	TestEqual(TEXT("fused guns"), FRobotCodex::GunCount(D), 47);
	TMap<FString, int32> InBranches;
	for (const FCodexBranch& B : D.Codex.Branches)
	{
		TestTrue(*FString::Printf(TEXT("branch %s has a name and a cosmetic reward id"), *B.Id), !B.Id.IsEmpty() && !B.Name.IsEmpty() && !B.Reward.IsEmpty() && !B.RewardName.IsEmpty());
		for (const FString& Gun : B.Guns) ++InBranches.FindOrAdd(Gun);
	}
	TSet<FString> Results;
	for (const FFusionRecipe& F : D.Fusions)
	{
		Results.Add(F.Result);
		TestTrue(*FString::Printf(TEXT("recipe %s names real guns"), *FRobotCodex::RecipeKey(F)), D.Weapons.Contains(F.A) && D.Weapons.Contains(F.B) && D.Weapons.Contains(F.Result));
		TestTrue(*FString::Printf(TEXT("recipe key %s fits a profile id"), *FRobotCodex::RecipeKey(F)), FRobotCodex::RecipeKey(F).Len() <= 64);
	}
	TestEqual(TEXT("every fused gun has a recipe"), Results.Num(), 47);
	for (const TPair<FString, FWeaponDef>& W : D.Weapons)
	{
		TestTrue(*FString::Printf(TEXT("%s has an icon"), *W.Key), RobotIconArt::Find(TCHAR_TO_ANSI(*W.Key)) >= 0);
		if (W.Value.bFused) TestEqual(*FString::Printf(TEXT("%s is in exactly one branch"), *W.Key), InBranches.FindRef(W.Key), 1);
		else TestFalse(*FString::Printf(TEXT("shop gun %s is in no branch"), *W.Key), InBranches.Contains(W.Key));
	}
	TestEqual(TEXT("one icon per gun"), RobotIconArt::Count(), D.Weapons.Num());

	// ---- recording
	FRobotProfile P;
	const int32 Hellfire = D.Fusions.IndexOfByPredicate([](const FFusionRecipe& F) { return F.A == TEXT("vulcan") && F.B == TEXT("flamer") && F.Result == TEXT("hellfire"); });
	const int32 Hellfire2 = D.Fusions.IndexOfByPredicate([](const FFusionRecipe& F) { return F.A == TEXT("incMg") && F.Result == TEXT("hellfire"); });
	if (!TestTrue(TEXT("test recipes exist"), Hellfire >= 0 && Hellfire2 >= 0)) return false;
	TArray<FString> New;
	TestFalse(TEXT("a shop gun is not a codex entry"), FRobotCodex::Record(D, P, TEXT("mg"), INDEX_NONE, &New));
	TestFalse(TEXT("an unknown gun is not a codex entry"), FRobotCodex::Record(D, P, TEXT("nosuchgun"), INDEX_NONE, &New));
	TestTrue(TEXT("first fusion is recorded"), FRobotCodex::Record(D, P, TEXT("hellfire"), Hellfire, &New));
	TestTrue(TEXT("the gun and its recipe are known"), FRobotCodex::HasGun(P, TEXT("hellfire")) && FRobotCodex::HasRecipe(P, D.Fusions[Hellfire]) && !FRobotCodex::HasRecipe(P, D.Fusions[Hellfire2]));
	TestTrue(TEXT("it is reported as new once"), New.Num() == 1 && New[0] == TEXT("hellfire"));
	TestFalse(TEXT("the same fusion again changes nothing"), FRobotCodex::Record(D, P, TEXT("hellfire"), Hellfire, &New));
	TestTrue(TEXT("a second recipe for the same gun is recorded"), FRobotCodex::Record(D, P, TEXT("hellfire"), Hellfire2, &New));
	TestTrue(TEXT("but the gun is not new again"), New.Num() == 1 && FRobotCodex::GunsBuilt(D, P) == 1 && FRobotCodex::RecipesBuilt(D, P) == 2);
	TestFalse(TEXT("a recipe for another gun is not credited"), FRobotCodex::Record(D, P, TEXT("hellfire"), 0, &New));
	TestTrue(TEXT("a gun seen without its recipe is recorded by id"), FRobotCodex::Record(D, P, TEXT("typhoon"), INDEX_NONE, &New) && FRobotCodex::HasGun(P, TEXT("typhoon")) && P.Codex.Contains(TEXT("typhoon")));
	const int32 Typhoon = D.Fusions.IndexOfByPredicate([](const FFusionRecipe& F) { return F.Result == TEXT("typhoon"); });
	TestTrue(TEXT("learning its recipe later replaces the bare id"), FRobotCodex::Record(D, P, TEXT("typhoon"), Typhoon, &New) && !P.Codex.Contains(TEXT("typhoon")) && FRobotCodex::HasGun(P, TEXT("typhoon")));
	TestFalse(TEXT("a gun id that ends like another is not confused with it"), FRobotCodex::HasGun(P, TEXT("fire")));

	// ---- a whole branch reports its reward once
	const FCodexBranch* Arc = D.Codex.Branches.FindByPredicate([](const FCodexBranch& B) { return B.Id == TEXT("arc"); });
	if (TestNotNull(TEXT("arc branch"), Arc))
	{
		New.Reset();
		for (const FString& Gun : Arc->Guns) FRobotCodex::Record(D, P, Gun, INDEX_NONE, &New);
		TestTrue(TEXT("finishing a branch is reported after its last gun"), New.Num() == Arc->Guns.Num() + 1 && New.Last() == TEXT("branch:arc"));
		FString Icon;
		TestTrue(TEXT("the results line names the reward"), FRobotCodex::Describe(D, New.Last(), Icon).Contains(Arc->RewardName) && !Icon.IsEmpty());
		TestTrue(TEXT("the results line names a new gun"), FRobotCodex::Describe(D, New[0], Icon).Contains(D.Weapons[New[0]].Name) && Icon == New[0]);
	}

	// ---- survives a restart: through the same files the game writes
	const FString Dir = FPaths::ProjectIntermediateDir() / TEXT("CodexTest-") + FGuid::NewGuid().ToString();
	const int32 Guns = FRobotCodex::GunsBuilt(D, P), Recipes = FRobotCodex::RecipesBuilt(D, P);
	TestTrue(TEXT("save"), FRobotProfileStore::Save(Dir, P));
	FRobotProfile L;
	TestTrue(TEXT("load"), FRobotProfileStore::Load(Dir, L) == ERobotProfileLoad::Loaded);
	TestTrue(TEXT("the codex is the same after a restart"), L.Codex == P.Codex && FRobotCodex::GunsBuilt(D, L) == Guns && FRobotCodex::RecipesBuilt(D, L) == Recipes);
	IFileManager::Get().DeleteDirectory(*Dir, false, true);

	// ---- every recipe of the tree can be recorded, and that completes everything
	FRobotProfile All;
	for (int32 I = 0; I < D.Fusions.Num(); ++I) FRobotCodex::Record(D, All, D.Fusions[I].Result, I);
	TestTrue(TEXT("all 85 recipes and 47 guns"), FRobotCodex::RecipesBuilt(D, All) == 85 && FRobotCodex::GunsBuilt(D, All) == 47 && All.Codex.Num() == 85);
	for (const FCodexBranch& B : D.Codex.Branches) TestEqual(*FString::Printf(TEXT("branch %s complete"), *B.Id), FRobotCodex::BranchBuilt(All, B), B.Guns.Num());
	FRobotProfile Round;
	TestTrue(TEXT("a full codex round-trips through JSON"), FRobotProfile::FromJson(All.ToJson(), Round) && Round.Codex == All.Codex);
	return true;
}
#endif
