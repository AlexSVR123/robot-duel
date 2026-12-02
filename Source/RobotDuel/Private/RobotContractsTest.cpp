#include "RobotContracts.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotCosmetics.h"
#include "RobotDuelData.h"
#include "RobotProfile.h"
#include "RobotRewards.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

namespace
{
	struct FNoStore : IRobotEntitlements { virtual bool OwnsApp(int32) const override { return false; } };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotContractsTest, "RobotDuel.Profile.Contracts", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotContractsTest::RunTest(const FString&)
{
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	const FContractsDef& C = D.Contracts;
	const TArray<FContractRung>& L = C.Ladder;

	// ---- the data: at least ten rungs, harder by bot skill first and by enemy gear after, looks-only rewards
	FString Why;
	TestTrue(TEXT("the contracts data keeps the rules: ") + Why, FRobotContracts::Validate(D, &Why));
	if (!TestTrue(TEXT("at least ten rungs"), L.Num() >= 10)) return false;
	TestEqual(TEXT("the ladder starts on the lowest bot skill"), FRobotContracts::SkillIndex(L[0].Skill), 0);
	TestEqual(TEXT("and with no enemy gear"), L[0].EnemyGear, 0);
	TestEqual(TEXT("the top rung is on the top bot skill"), FRobotContracts::SkillIndex(L.Last().Skill), 2);
	TestTrue(TEXT("the top rung gives the enemy better gear"), L.Last().EnemyGear > 0);
	int32 FirstGear = INDEX_NONE, LastBelowTop = INDEX_NONE, Granted = 0;
	for (int32 I = 0; I < L.Num(); ++I)
	{
		const FRobotContractSetup S = FRobotContracts::Setup(D, L[I]);
		TestTrue(TEXT("every rung sets a match up: ") + L[I].Id, S.bValid);
		TestEqual(TEXT("the person's robot is never given gear: ") + L[I].Id, S.PlayerGear, 0);
		TestTrue(TEXT("enemy gear is inside the gear ladder: ") + L[I].Id, S.EnemyGear >= 0 && S.EnemyGear < ARobotDuelGameMode::GearSteps);
		TestTrue(TEXT("a contract is never a watch match: ") + L[I].Id, S.Mode == ERobotMatchMode::VsAI || S.Mode == ERobotMatchMode::Team3v3 || S.Mode == ERobotMatchMode::Team5v5);
		if (L[I].EnemyGear > 0 && FirstGear == INDEX_NONE) FirstGear = I;
		if (FRobotContracts::SkillIndex(L[I].Skill) < 2) LastBelowTop = I;
		for (const FString& Reward : L[I].Rewards)
		{
			const FCosmeticItem* Item = FRobotCosmetics::Find(D, Reward);
			TestTrue(TEXT("a reward is a cosmetic that is only granted: ") + Reward, Item && Item->Unlock.Type == TEXT("grant") && Item->Pack.IsEmpty());
			++Granted;
		}
	}
	TestTrue(TEXT("bot skill rises before enemy gear does"), FirstGear > LastBelowTop);
	TestTrue(TEXT("the ladder grants cosmetics"), Granted > 0);

	// a broken ladder is caught
	{
		FRobotDuelData Bad = D;
		Bad.Contracts.Ladder[0].EnemyGear = 3;
		TestFalse(TEXT("gear before the top skill is refused"), FRobotContracts::Validate(Bad));
		Bad = D;
		Bad.Contracts.Ladder.Last().Skill = TEXT("easy");
		Bad.Contracts.Ladder.Last().EnemyGear = 0;
		TestFalse(TEXT("a skill that drops is refused"), FRobotContracts::Validate(Bad));
		Bad = D;
		Bad.Contracts.Ladder[1].Rewards = { TEXT("paint.slate") };
		TestFalse(TEXT("a reward that is not a grant item is refused"), FRobotContracts::Validate(Bad));
		Bad = D;
		Bad.Contracts.Ladder[1].Id = Bad.Contracts.Ladder[0].Id;
		TestFalse(TEXT("a repeated id is refused"), FRobotContracts::Validate(Bad));
		FContractRung War = L[0];
		War.Map = 4; War.Rule = TEXT("sectorControl"); War.EnemyGear = 5;
		TestEqual(TEXT("a large map ignores enemy gear"), FRobotContracts::Setup(D, War).EnemyGear, 0);
		War.Rule = TEXT("elimination");
		TestFalse(TEXT("a large map needs a war rule"), FRobotContracts::Setup(D, War).bValid);
	}

	// ---- playing the ladder from the first rung to the last
	FRobotProfile P;
	FNoStore Store;
	TestEqual(TEXT("a new pilot is on the first rung"), FRobotContracts::NextRung(D, P), 0);
	TestTrue(TEXT("the first rung is open"), FRobotContracts::Unlocked(D, P, 0));
	TestFalse(TEXT("the second is locked"), FRobotContracts::Unlocked(D, P, 1));
	int32 Xp = 0;
	TArray<FString> Lines;
	TestFalse(TEXT("a locked rung cannot be cleared"), FRobotContracts::ClearRung(D, P, 1, Xp, &Lines));
	TestTrue(TEXT("and pays nothing"), Xp == 0 && Lines.IsEmpty() && P.Contracts.IsEmpty() && P.Unlocked.IsEmpty());
	TestFalse(TEXT("a rung that does not exist cannot be cleared"), FRobotContracts::ClearRung(D, P, L.Num(), Xp) || FRobotContracts::ClearRung(D, P, -1, Xp));

	int64 Total = 0;
	for (int32 I = 0; I < L.Num(); ++I)
	{
		Lines.Reset();
		TestTrue(TEXT("the next rung clears: ") + L[I].Id, FRobotContracts::ClearRung(D, P, I, Xp, &Lines));
		TestEqual(TEXT("it pays its experience: ") + L[I].Id, Xp, L[I].Experience);
		Total += Xp;
		TestTrue(TEXT("it is recorded: ") + L[I].Id, FRobotContracts::Cleared(P, L[I]) && FRobotContracts::ClearedCount(D, P) == I + 1 && FRobotContracts::NextRung(D, P) == I + 1);
		TestTrue(TEXT("the summary names it"), Lines.Num() >= 2 && Lines[0].Contains(L[I].Name));
		for (const FString& Reward : L[I].Rewards)
		{
			const FCosmeticItem* Item = FRobotCosmetics::Find(D, Reward);
			TestTrue(TEXT("the reward is in the profile: ") + Reward, P.Unlocked.Contains(Reward));
			TestTrue(TEXT("the reward can be worn: ") + Reward, Item && FRobotCosmetics::Earned(D, P, *Item, Item->Kind == TEXT("gunSkin") ? TEXT("mg") : TEXT("scout")));
			TestTrue(TEXT("the summary names the reward: ") + Reward, Item && Lines.Contains(TEXT("Unlocked: ") + Item->Name));
		}
		// a replay pays nothing more
		int32 Again = 0;
		const int32 Grants = P.Unlocked.Num();
		TestFalse(TEXT("a cleared rung does not pay twice: ") + L[I].Id, FRobotContracts::ClearRung(D, P, I, Again));
		TestTrue(TEXT("nothing is added by the replay"), Again == 0 && P.Unlocked.Num() == Grants);
		TestTrue(TEXT("a cleared rung can be replayed"), FRobotContracts::Unlocked(D, P, I));
	}
	TestTrue(TEXT("the ladder is complete"), FRobotContracts::NextRung(D, P) == L.Num() && Lines.Last().Contains(TEXT("complete")));
	TestTrue(TEXT("the ladder paid experience"), Total > 0);
	// rewards are looks and experience: the profile holds nothing else from the ladder
	TestTrue(TEXT("the ladder leaves no frames, tokens or mastery"), P.Frames.IsEmpty() && P.Tokens == 0 && P.GunMastery.IsEmpty() && P.FrameMastery.IsEmpty());

	// ---- weeks: Monday to Sunday by the local date
	const int32 Mon = FRobotContracts::WeekIndex(FDateTime(2026, 11, 30, 0, 0, 0)); // a Monday
	TestEqual(TEXT("Sunday night is the week before"), FRobotContracts::WeekIndex(FDateTime(2026, 11, 29, 23, 59, 59)), Mon - 1);
	TestEqual(TEXT("the week lasts to Sunday"), FRobotContracts::WeekIndex(FDateTime(2026, 12, 6, 23, 59, 59)), Mon);
	TestEqual(TEXT("the next Monday is the next week"), FRobotContracts::WeekIndex(FDateTime(2026, 12, 7)), Mon + 1);
	TestEqual(TEXT("week 0 starts on Monday 5 January 1970"), FRobotContracts::WeekIndex(FDateTime(1970, 1, 5)), 0);
	TestEqual(TEXT("a clock before that is week 0"), FRobotContracts::WeekIndex(FDateTime(1960, 1, 1)), 0);

	// ---- rotation: three a week, never the same three two weeks running
	if (!TestTrue(TEXT("three weekly contracts, stacking for three weeks"), C.PerWeek == 3 && C.StackWeeks == 3 && C.Weekly.Num() >= 6)) return false;
	const int32 W = Mon;
	const TArray<int32> Now = FRobotContracts::Offered(D, W), Then = FRobotContracts::Offered(D, W + 1);
	TestEqual(TEXT("three are offered"), Now.Num(), 3);
	TestTrue(TEXT("they are different contracts"), Now.Num() == 3 && Now[0] != Now[1] && Now[1] != Now[2] && Now[0] != Now[2]);
	TestTrue(TEXT("the same week always offers the same ones"), Now == FRobotContracts::Offered(D, W));
	TestTrue(TEXT("the next week rotates new ones in"), Then.Num() == 3 && !Now.Contains(Then[0]) && !Now.Contains(Then[1]) && !Now.Contains(Then[2]));
	TSet<int32> Seen;
	for (int32 I = 0; I < C.Weekly.Num(); ++I) Seen.Append(FRobotContracts::Offered(D, W + I));
	TestEqual(TEXT("every contract of the pool comes round"), Seen.Num(), C.Weekly.Num());

	// ---- weekly progress with a small pool of our own, so the numbers are known
	FRobotDuelData T = D;
	T.Contracts.Weekly.Reset();
	auto AddWeekly = [&T](const TCHAR* Id, const TCHAR* Metric, const TCHAR* Mode, int32 Target, int32 Experience)
	{
		FWeeklyContractDef Def;
		Def.Id = Id; Def.Name = Id; Def.Metric = Metric; Def.Mode = Mode; Def.Target = Target; Def.Experience = Experience;
		T.Contracts.Weekly.Add(Def);
	};
	AddWeekly(TEXT("a.wins"), TEXT("wins"), TEXT(""), 2, 100);
	AddWeekly(TEXT("a.damage"), TEXT("damage"), TEXT(""), 1000, 200);
	AddWeekly(TEXT("a.contracts"), TEXT("contracts"), TEXT(""), 1, 300);
	AddWeekly(TEXT("b.war"), TEXT("wins"), TEXT("war"), 1, 400);
	AddWeekly(TEXT("b.captures"), TEXT("captures"), TEXT("sector"), 3, 500);
	AddWeekly(TEXT("b.matches"), TEXT("matches"), TEXT("arena"), 2, 600);
	T.Contracts.WeeklyMilestones.Reset();
	FContractMilestone Milestone;
	Milestone.Count = 2; Milestone.Reward = TEXT("title.regular");
	T.Contracts.WeeklyMilestones.Add(Milestone);
	TestTrue(TEXT("the test pool is valid"), FRobotContracts::Validate(T, &Why));
	const int32 A = 100; // an even week: offers a.*; the odd weeks offer b.*
	TestTrue(TEXT("week A offers the first three"), FRobotContracts::Offered(T, A) == TArray<int32>({ 0, 1, 2 }) && FRobotContracts::Offered(T, A + 1) == TArray<int32>({ 3, 4, 5 }));

	// one week on its own first: no older weeks open
	FRobotDuelData One = T;
	One.Contracts.StackWeeks = 1;
	FRobotProfile Q;
	FRobotMatchResult Win;
	Win.Mode = ERobotRewardMode::Arena; Win.bWon = true; Win.Damage = 600.4f; Win.Parts = 3; Win.Kills = 1;
	FRobotMatchResult Loss = Win;
	Loss.bWon = false; Loss.Damage = 150.f;
	Lines.Reset();
	TestTrue(TEXT("a won arena match moves the week on"), FRobotContracts::AddWeekly(One, Q, A, Win, false, Xp, &Lines));
	TestEqual(TEXT("nothing is finished yet"), Xp, 0);
	TestEqual(TEXT("one win"), Q.Contracts.FindRef(FRobotContracts::WeekKey(A, TEXT("a.wins"))), 1);
	TestEqual(TEXT("damage is rounded"), Q.Contracts.FindRef(FRobotContracts::WeekKey(A, TEXT("a.damage"))), 600);
	TestFalse(TEXT("an ordinary win is not a contract win"), Q.Contracts.Contains(FRobotContracts::WeekKey(A, TEXT("a.contracts"))));
	TestEqual(TEXT("two progress lines"), Lines.Num(), 2);
	TestTrue(TEXT("a lost match still counts its damage"), FRobotContracts::AddWeekly(One, Q, A, Loss, false, Xp) && Xp == 0 && Q.Contracts.FindRef(FRobotContracts::WeekKey(A, TEXT("a.damage"))) == 750 && Q.Contracts.FindRef(FRobotContracts::WeekKey(A, TEXT("a.wins"))) == 1);

	// a contract fight won: finishes two contracts at once and reaches the milestone
	Lines.Reset();
	TestTrue(TEXT("a won contract fight"), FRobotContracts::AddWeekly(One, Q, A, Win, true, Xp, &Lines));
	TestEqual(TEXT("wins, damage and contracts are all finished and paid"), Xp, 100 + 200 + 300);
	TestEqual(TEXT("progress stops at the target"), Q.Contracts.FindRef(FRobotContracts::WeekKey(A, TEXT("a.damage"))), 1000);
	TestEqual(TEXT("finished contracts are counted"), FRobotContracts::WeeklyDone(Q), 3);
	TestTrue(TEXT("the milestone cosmetic is granted once"), Q.Unlocked == TArray<FString>({ TEXT("title.regular") }));
	TestTrue(TEXT("the summary says so"), Lines.ContainsByPredicate([](const FString& S) { return S.StartsWith(TEXT("Weekly contract done")); }) && Lines.ContainsByPredicate([](const FString& S) { return S.StartsWith(TEXT("Unlocked for 2 weekly contracts")); }));
	TestTrue(TEXT("a finished week pays nothing more"), !FRobotContracts::AddWeekly(One, Q, A, Win, true, Xp) && Xp == 0 && FRobotContracts::WeeklyDone(Q) == 3);
	TArray<FRobotWeeklyState> States = FRobotContracts::Active(One, Q, A);
	TestTrue(TEXT("this week's finished contracts stay on show"), States.Num() == 3 && States[0].bDone && States[1].bDone && States[2].bDone);

	// ---- stacking: a missed week is not lost
	FRobotProfile S;
	FRobotContracts::AddWeekly(T, S, A, Loss, false, Xp); // 150 damage in week A
	TestEqual(TEXT("a new pilot is offered every week that still stacks"), FRobotContracts::Active(T, FRobotProfile(), A).Num(), 9);
	States = FRobotContracts::Active(T, S, A + 1);
	TestEqual(TEXT("next week: three new ones on top of what is left open"), States.Num(), 9);
	TestTrue(TEXT("this week's come first"), States.Num() == 9 && States[0].Week == A + 1 && States[3].Week == A && States[4].Have == 150);
	States = FRobotContracts::Active(T, S, A + 2);
	TestEqual(TEXT("two weeks on, three weeks are open"), States.Num(), 9);
	FRobotMatchResult Sector;
	Sector.Mode = ERobotRewardMode::SectorControl; Sector.bWon = true; Sector.Damage = 900.f; Sector.Captures = 3;
	Lines.Reset();
	TestTrue(TEXT("a match two weeks later"), FRobotContracts::AddWeekly(T, S, A + 2, Sector, false, Xp, &Lines));
	TestEqual(TEXT("the first week's damage contract is finished from where it stood"), S.Contracts.FindRef(FRobotContracts::WeekKey(A, TEXT("a.damage"))), 1000);
	TestEqual(TEXT("both open weeks of the same contract move"), S.Contracts.FindRef(FRobotContracts::WeekKey(A + 2, TEXT("a.damage"))), 900);
	TestEqual(TEXT("wins count for every open week"), S.Contracts.FindRef(FRobotContracts::WeekKey(A, TEXT("a.wins"))) + S.Contracts.FindRef(FRobotContracts::WeekKey(A + 2, TEXT("a.wins"))), 2);
	TestTrue(TEXT("last week's large-map contracts are finished"), S.Contracts.FindRef(FRobotContracts::WeekKey(A + 1, TEXT("b.war"))) == 1 && S.Contracts.FindRef(FRobotContracts::WeekKey(A + 1, TEXT("b.captures"))) == 3);
	TestFalse(TEXT("an arena-only contract ignores a large map"), S.Contracts.Contains(FRobotContracts::WeekKey(A + 1, TEXT("b.matches"))));
	TestEqual(TEXT("three contracts paid"), Xp, 200 + 400 + 500);
	TestTrue(TEXT("the summary stays short"), Lines.Num() <= 5);
	TestTrue(TEXT("a finished older contract leaves the list"), !FRobotContracts::Active(T, S, A + 2).ContainsByPredicate([&](const FRobotWeeklyState& St) { return St.Week == A && T.Contracts.Weekly[St.Pool].Id == TEXT("a.damage"); }));

	// the fourth week: the first one no longer stacks; what it paid stays
	const int32 DoneBefore = FRobotContracts::WeeklyDone(S);
	const TArray<FString> UnlockedBefore = S.Unlocked;
	States = FRobotContracts::Active(T, S, A + 3);
	TestTrue(TEXT("week A is gone from the list"), !States.ContainsByPredicate([&](const FRobotWeeklyState& St) { return St.Week == A; }));
	FRobotMatchResult Nothing;
	Nothing.Mode = ERobotRewardMode::SalvageWar;
	TestTrue(TEXT("its progress is dropped from the profile"), FRobotContracts::AddWeekly(T, S, A + 3, Nothing, false, Xp) && !S.Contracts.Contains(FRobotContracts::WeekKey(A, TEXT("a.wins"))) && !S.Contracts.Contains(FRobotContracts::WeekKey(A, TEXT("a.damage"))));
	TestTrue(TEXT("newer weeks are kept"), S.Contracts.Contains(FRobotContracts::WeekKey(A + 2, TEXT("a.damage"))) && S.Contracts.Contains(FRobotContracts::WeekKey(A + 1, TEXT("b.war"))));
	TestTrue(TEXT("what was earned is never taken back"), FRobotContracts::WeeklyDone(S) == DoneBefore && S.Unlocked == UnlockedBefore);
	// the clock set back: nothing breaks and nothing ahead of the clock is thrown away
	TestTrue(TEXT("a clock set back keeps later weeks"), !FRobotContracts::AddWeekly(T, S, A - 5, Nothing, false, Xp) && S.Contracts.Contains(FRobotContracts::WeekKey(A + 2, TEXT("a.damage"))));
	TestEqual(TEXT("and still offers its weeks"), FRobotContracts::Active(T, S, A - 5).Num(), 9);

	// broken numbers stay inside the limits
	FRobotMatchResult Broken;
	Broken.Damage = std::numeric_limits<float>::quiet_NaN(); Broken.Kills = -4; Broken.Parts = -1; Broken.Captures = -9;
	FRobotProfile B;
	TestFalse(TEXT("a broken result adds nothing"), FRobotContracts::AddWeekly(One, B, A, Broken, false, Xp) || Xp != 0);

	// ---- the profile keeps it
	const FString Dir = FPaths::ProjectIntermediateDir() / TEXT("ContractsTest-") + FGuid::NewGuid().ToString();
	TestTrue(TEXT("save"), FRobotProfileStore::Save(Dir, S) && FRobotProfileStore::Save(Dir, S));
	FRobotProfile Loaded;
	TestTrue(TEXT("load"), FRobotProfileStore::Load(Dir, Loaded) == ERobotProfileLoad::Loaded);
	TestTrue(TEXT("weekly progress survives a restart"), Loaded.Contracts.OrderIndependentCompareEqual(S.Contracts) && Loaded.Unlocked == S.Unlocked);
	TestTrue(TEXT("save the ladder"), FRobotProfileStore::Save(Dir, P));
	TestTrue(TEXT("the ladder survives a restart"), FRobotProfileStore::Load(Dir, Loaded) == ERobotProfileLoad::Loaded && FRobotContracts::NextRung(D, Loaded) == L.Num() && Loaded.Unlocked == P.Unlocked);
	FRobotProfile Old;
	TestTrue(TEXT("a profile from before contracts starts the ladder"), FRobotProfile::FromJson(TEXT("{\"version\":1,\"experience\":10}"), Old) && FRobotContracts::NextRung(D, Old) == 0 && FRobotContracts::Active(D, Old, W).Num() == C.PerWeek * C.StackWeeks);
	IFileManager::Get().DeleteDirectory(*Dir, false, true);
	return true;
}
#endif
