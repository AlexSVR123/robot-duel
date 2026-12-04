#include "RobotCampaign.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotCosmetics.h"
#include "RobotDuelData.h"
#include "RobotProfile.h"
#include "RobotRewards.h"
#include "RobotWar.h"
#include "Dom/JsonObject.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	/** A robot as a won war might leave it: two guns, a bought module, salvage levels, a perk, credits and damage. */
	FRobotRunRobot SampleRobot(const FRobotDuelData& D)
	{
		FRobotRunRobot R;
		const FPresetDef* P = D.Presets.FindByPredicate([](const FPresetDef& X) { return X.Name == TEXT("Duelist"); });
		R.Lo = P ? P->Loadout : (D.Presets.Num() ? D.Presets[0].Loadout : FRobotLoadout());
		for (const TPair<FString, FModuleDef>& M : D.Modules)
			if (M.Value.Mk.Num() >= 2) { R.Mk.Add(M.Key, 2); R.Perks.Add(TPair<FString, int32>(M.Key, 1)); break; }
		for (const TPair<FString, FString>& G : R.Lo.Weapons) { R.Wl.Add(G.Value, 2); break; }
		R.Pmk.Add(TEXT("arm:") + R.Lo.Chassis, 1);
		R.Salv.Add(TEXT("leg:") + R.Lo.Legs, 2);
		R.Credits = 500;
		R.Parts.Add(TEXT("armL"), 0.5f);
		R.Plates = { 1.f, 0.5f, 0.f };
		R.Pilot = 0.6f;
		R.Repair = 300;
		return R;
	}

	bool SameRobot(const FRobotRunRobot& A, const FRobotRunRobot& B)
	{
		auto Near = [](float X, float Y) { return FMath::IsNearlyEqual(X, Y, 1.e-4f); };
		bool bParts = A.Parts.Num() == B.Parts.Num();
		for (const TPair<FString, float>& P : A.Parts) bParts &= B.Parts.Contains(P.Key) && Near(P.Value, B.Parts[P.Key]);
		bool bPlates = A.Plates.Num() == B.Plates.Num();
		for (int32 I = 0; bPlates && I < A.Plates.Num(); ++I) bPlates &= Near(A.Plates[I], B.Plates[I]);
		return A.Lo.Chassis == B.Lo.Chassis && A.Lo.Legs == B.Lo.Legs && A.Lo.Reactor == B.Lo.Reactor && A.Lo.Armor == B.Lo.Armor
			&& A.Lo.Weapons.OrderIndependentCompareEqual(B.Lo.Weapons) && A.Lo.Modules == B.Lo.Modules
			&& A.Mk.OrderIndependentCompareEqual(B.Mk) && A.Wl.OrderIndependentCompareEqual(B.Wl) && A.Pmk.OrderIndependentCompareEqual(B.Pmk) && A.Salv.OrderIndependentCompareEqual(B.Salv)
			&& A.Perks == B.Perks && A.Credits == B.Credits && bParts && bPlates && Near(A.Pilot, B.Pilot) && A.Repair == B.Repair;
	}

	/** Win the run's fights until this many are won. */
	void WinFights(const FRobotDuelData& D, FRobotProfile& P, int32 N, const FRobotRunRobot& Robot)
	{
		for (int32 I = 0; I < N; ++I) { FRobotCampaign::BeginFight(D, P); FRobotCampaign::AfterFight(D, P, true, Robot, 300.f, true); }
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotCampaignTest, "RobotDuel.Profile.Campaign", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotCampaignTest::RunTest(const FString&)
{
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;

	// ---- the data: 5 to 7 wars on the large maps, harder by bot skill and gear, looks-only rewards
	FString Why;
	const bool bValid = FRobotCampaign::Validate(D, &Why);
	TestTrue(TEXT("the campaign data keeps the rules: ") + Why, bValid);
	if (!TestTrue(TEXT("a sample campaign exists"), D.Campaigns.Num() >= 1)) return false;
	const FCampaignDef& C = D.Campaigns[0];
	const int32 Fights = C.Fights.Num();
	if (!TestTrue(TEXT("a run has 5 to 7 fights"), Fights >= 5 && Fights <= 7)) return false;
	int32 Credits = 0, Cosmetics = C.Rewards.Num();
	for (const FCampaignFight& F : C.Fights)
	{
		const FRobotContractSetup S = FRobotCampaign::Setup(D, F);
		TestTrue(TEXT("every fight is a war on a large map: ") + F.Id, S.bValid && S.Map != 0);
		TestEqual(TEXT("the bots' gear step holds on a large map: ") + F.Id, S.EnemyGear, F.EnemyGear);
		TestEqual(TEXT("the person's robot is never given a gear step: ") + F.Id, S.PlayerGear, 0);
		TestFalse(TEXT("the fight reads as a sentence: ") + F.Id, FRobotLocale::Shown(FRobotCampaign::Describe(D, F)).IsEmpty());
		Credits += F.Credits;
		Cosmetics += F.Rewards.Num();
	}
	TestTrue(TEXT("a contract on a large map still drops the gear step"), FRobotContracts::Setup(D, C.Fights.Last()).EnemyGear == 0 && C.Fights.Last().EnemyGear > 0);
	TestTrue(TEXT("wins pay run credits"), Credits > 0);
	TestTrue(TEXT("rewards grow with the run: more than one cosmetic"), Cosmetics >= 2);
	TestTrue(TEXT("the run opens at the lowest bot level (Rookie)"), FRobotContracts::SkillIndex(C.Fights[0].Skill) == 0);
	TestTrue(TEXT("the last fight has the top bot skill and a gear step"), FRobotContracts::SkillIndex(C.Fights.Last().Skill) == 2 && C.Fights.Last().EnemyGear > 0);
	{
		FRobotDuelData Bad = D;
		Bad.Campaigns[0].Fights[0].Map = 0; Bad.Campaigns[0].Fights[0].Rule = TEXT("elimination");
		TestFalse(TEXT("an arena fight is refused"), FRobotCampaign::Validate(Bad));
		Bad = D; Bad.Campaigns[0].Fights.SetNum(4);
		TestFalse(TEXT("four fights are too few"), FRobotCampaign::Validate(Bad));
		Bad = D; Bad.Campaigns[0].Fights.Last().Skill = TEXT("easy");
		TestFalse(TEXT("a bot skill that drops is refused"), FRobotCampaign::Validate(Bad));
		Bad = D; for (FCampaignFight& F : Bad.Campaigns[0].Fights) if (FRobotContracts::SkillIndex(F.Skill) == 0) F.Skill = TEXT("normal");
		TestFalse(TEXT("a run that does not open at the lowest bot level (Rookie) is refused"), FRobotCampaign::Validate(Bad));
		Bad = D; Bad.Campaigns[0].Fights.Last().EnemyGear = 0;
		TestFalse(TEXT("a gear step that drops is refused"), FRobotCampaign::Validate(Bad));
		Bad = D; Bad.Campaigns[0].Rewards = { TEXT("paint.default") };
		TestFalse(TEXT("a reward that is not a grant item is refused"), FRobotCampaign::Validate(Bad));
		Bad = D; Bad.Campaigns[0].RepairPrice = 0.f;
		TestFalse(TEXT("a free repair is refused"), FRobotCampaign::Validate(Bad));
		Bad = D; Bad.Campaigns.Add(D.Campaigns[0]);
		TestFalse(TEXT("a repeated campaign id is refused"), FRobotCampaign::Validate(Bad));
	}
	if (!bValid) return false;

	// ---- scripted runs and tests never reach the real profile, and never pay
	bool bScratch = false;
	FRobotCampaign::Store(nullptr, &bScratch);
	TestTrue(TEXT("a test plays on the scratch profile"), bScratch);
	TestFalse(TEXT("a test run pays nothing"), FRobotCampaign::MayPay());

	const FRobotRunRobot Robot = SampleRobot(D);
	const FString Now = TEXT("2026-12-04T12:00:00.000Z");

	// ---- a run starts, and a fight cannot end before it begins
	FRobotProfile P;
	P.Experience = 1000;
	TestTrue(TEXT("a run starts"), FRobotCampaign::StartRun(D, P, 0, TEXT("Duelist"), Now));
	FRobotCampaignRun Run;
	TestTrue(TEXT("the run is in the profile"), FRobotCampaign::Read(D, P, Run) && Run.Campaign == C.Id && Run.Won == 0 && !Run.bCarry && !Run.bInFight && Run.Preset == TEXT("Duelist"));
	TestEqual(TEXT("runs started are counted"), P.Campaigns.FindRef(FRobotCampaign::RunsKey(C.Id)), 1);
	TestFalse(TEXT("a second run cannot start over an open one"), FRobotCampaign::StartRun(D, P, 0, TEXT("Duelist"), Now));
	TestFalse(TEXT("a fight that never began cannot end"), FRobotCampaign::AfterFight(D, P, true, Robot, 10.f, true));
	TestTrue(TEXT("the first fight begins"), FRobotCampaign::BeginFight(D, P));
	TestFalse(TEXT("one fight at a time"), FRobotCampaign::BeginFight(D, P));
	TestTrue(TEXT("a fight that could not be set up is given back"), FRobotCampaign::CancelFight(D, P) && FRobotCampaign::Read(D, P, Run) && !Run.bInFight && Run.Won == 0);

	// ---- a win carries the robot on: guns, MK levels, salvage, perks, credits and damage
	FRobotCampaign::BeginFight(D, P);
	FRobotCampaignEnd End;
	TestTrue(TEXT("the first fight is won"), FRobotCampaign::AfterFight(D, P, true, Robot, 420.f, true, &End));
	TestFalse(TEXT("a won fight does not end the run"), End.bEnded);
	TestTrue(TEXT("the results name the next fight"), End.Lines.Contains(TEXT("Next fight: ") + C.Fights[1].Name));
	TestTrue(TEXT("the run reads back"), FRobotCampaign::Read(D, P, Run));
	FRobotRunRobot Expected = Robot;
	Expected.Credits += C.Fights[0].Credits;
	TestTrue(TEXT("one fight won, the robot carried"), Run.Won == 1 && Run.bCarry && !Run.bInFight);
	TestTrue(TEXT("the robot comes back as the war left it, with the fight's run credits"), SameRobot(Run.Robot, Expected));
	TestTrue(TEXT("fight time adds up"), FMath::IsNearlyEqual(Run.Seconds, 420.f));
	TestEqual(TEXT("nothing is paid before the run ends"), P.Experience, int64(1000));

	// the run survives a save and a load of the profile (quitting between fights)
	{
		FRobotProfile Loaded;
		TestTrue(TEXT("the profile with a run reads back"), FRobotProfile::FromJson(P.ToJson(), Loaded));
		FRobotCampaignRun Again;
		TestTrue(TEXT("the run survives a restart"), FRobotCampaign::Read(D, Loaded, Again) && Again.Won == 1 && Again.bCarry && SameRobot(Again.Robot, Expected));
		TestFalse(TEXT("the run is the campaign's own field, not an unknown one"), Loaded.Unknown.IsValid() && Loaded.Unknown->HasField(TEXT("campaignRun")));
	}

	// the war gets the carried economy, bounded by the data
	{
		const FWarSide Side = FRobotCampaign::ToWarSide(D, Run.Robot, TEXT("normal"));
		TestTrue(TEXT("the war starts from the carried loadout and credits"), Side.Lo.Chassis == Expected.Lo.Chassis && Side.Lo.Weapons.OrderIndependentCompareEqual(Expected.Lo.Weapons) && FMath::IsNearlyEqual(Side.Credits, float(Expected.Credits)));
		TestTrue(TEXT("module MK, gun levels, salvage and perks come along"), Side.Mk.OrderIndependentCompareEqual(Expected.Mk) && Side.Wl.OrderIndependentCompareEqual(Expected.Wl) && Side.Pmk.OrderIndependentCompareEqual(Expected.Pmk) && Side.Salv.OrderIndependentCompareEqual(Expected.Salv) && Side.Perks == Expected.Perks);
		TestTrue(TEXT("and back again"), SameRobot(FRobotCampaign::FromWarSide(Side), [&] { FRobotRunRobot E = Expected; E.Parts.Reset(); E.Plates.Reset(); E.Pilot = 1.f; E.Repair = 0; return E; }()));
		FRobotRunRobot Wild = Expected;
		Wild.Credits = -50;
		Wild.Mk.Add(TEXT("noSuchModule"), 3);
		for (TPair<FString, int32>& M : Wild.Mk) if (M.Key != TEXT("noSuchModule")) M.Value = 99;
		const FWarSide Tamed = FRobotCampaign::ToWarSide(D, Wild, TEXT("normal"));
		TestTrue(TEXT("credits never go below zero"), Tamed.Credits == 0.f);
		TestFalse(TEXT("a module the data does not have is dropped"), Tamed.Mk.Contains(TEXT("noSuchModule")));
		bool bCapped = true;
		for (const TPair<FString, int32>& M : Tamed.Mk) bCapped &= M.Value <= D.Upgrades.MaxMk;
		TestTrue(TEXT("module MK stays inside the data's limit"), bCapped);
		TestTrue(TEXT("a preset loadout fits"), FRobotCampaign::Fits(D, Expected.Lo));
		FRobotLoadout Odd = Expected.Lo;
		Odd.Chassis = TEXT("noSuchFrame");
		TestFalse(TEXT("an unknown frame does not fit"), FRobotCampaign::Fits(D, Odd));
		Odd = Expected.Lo;
		Odd.Weapons.Add(TEXT("noSuchSlot"), TEXT("basicMg"));
		TestFalse(TEXT("a gun on a slot the frame does not have does not fit"), FRobotCampaign::Fits(D, Odd));
	}

	// ---- repair takes credits: all of it when they reach, a share when they do not
	{
		const int32 Before = Run.Robot.Credits, Price = Run.Robot.Repair;
		const int32 Paid = FRobotCampaign::Repair(D, P);
		FRobotCampaign::Read(D, P, Run);
		TestEqual(TEXT("a full repair costs its price"), Paid, Price);
		TestEqual(TEXT("the credits pay for it"), Run.Robot.Credits, Before - Price);
		TestTrue(TEXT("the robot is whole"), Run.Robot.Parts.IsEmpty() && Run.Robot.Plates.IsEmpty() && FMath::IsNearlyEqual(Run.Robot.Pilot, 1.f) && Run.Robot.Repair == 0);
		TestEqual(TEXT("spent on repairs"), Run.Repaired, Price);
		TestEqual(TEXT("a whole robot costs nothing"), FRobotCampaign::Repair(D, P), 0);

		FRobotRunRobot Poor = Robot;
		Poor.Credits = 100; Poor.Repair = 400;
		Run.Robot = Poor;
		FRobotCampaign::Write(P, Run);
		TestEqual(TEXT("short of the price, every credit goes"), FRobotCampaign::Repair(D, P), 100);
		FRobotCampaign::Read(D, P, Run);
		// a quarter of the price buys back a quarter of what is missing; float sums are compared with a tolerance
		TestEqual(TEXT("the credits are spent"), Run.Robot.Credits, 0);
		TestEqual(TEXT("three quarters of the price is left"), Run.Robot.Repair, 300);
		TestEqual(TEXT("a part gets a quarter of its missing health back"), Run.Robot.Parts.FindRef(TEXT("armL")), 0.625f, 1.e-4f);
		TestTrue(TEXT("a lost plate gets a quarter back"), Run.Robot.Plates.IsValidIndex(2) && FMath::IsNearlyEqual(Run.Robot.Plates[2], 0.25f, 1.e-4f));
		TestEqual(TEXT("the pilot gets a quarter of the missing health back"), Run.Robot.Pilot, 0.7f, 1.e-4f);
		TestEqual(TEXT("no credits, no repair"), FRobotCampaign::Repair(D, P), 0);
	}

	// ---- a loss ends the run, pays once for the fights won, and leaves nothing of the run behind
	{
		FRobotCampaign::BeginFight(D, P);
		FRobotCampaignEnd Lost;
		TestTrue(TEXT("the second fight is lost"), FRobotCampaign::AfterFight(D, P, false, FRobotRunRobot(), 200.f, true, &Lost));
		TestTrue(TEXT("a loss ends the run"), Lost.bEnded && !Lost.bComplete && Lost.bPaid && Lost.Won == 1);
		TestFalse(TEXT("the run is gone"), FRobotCampaign::Read(D, P, Run));
		TestFalse(TEXT("nothing of the run remains in the profile"), P.CampaignRun.IsValid());
		TestFalse(TEXT("nor in the saved file"), P.ToJson().Contains(TEXT("campaignRun")));
		TestEqual(TEXT("the fight won pays its experience"), Lost.Experience, C.Fights[0].Experience);
		TestEqual(TEXT("into the profile"), P.Experience, int64(1000 + C.Fights[0].Experience));
		TestEqual(TEXT("the rank follows"), P.Rank, FRobotRewards::Rank(D.Rules.Rewards, P.Experience));
		for (const FString& Id : C.Fights[0].Rewards) TestTrue(TEXT("the fight won unlocks its looks: ") + Id, P.Unlocked.Contains(Id));
		for (const FString& Id : C.Fights[1].Rewards) TestFalse(TEXT("the fight lost unlocks nothing: ") + Id, P.Unlocked.Contains(Id));
		TestEqual(TEXT("the best run is kept"), P.Campaigns.FindRef(FRobotCampaign::BestKey(C.Id)), 1);
		TestEqual(TEXT("not a run won"), P.Campaigns.FindRef(FRobotCampaign::DoneKey(C.Id)), 0);
		const FRobotProfile After = P;
		TestFalse(TEXT("an ended run cannot end again"), FRobotCampaign::AfterFight(D, P, false, FRobotRunRobot(), 1.f, true) || FRobotCampaign::Settle(D, P, true) || FRobotCampaign::Abandon(D, P, true));
		TestTrue(TEXT("so it is paid once"), P.Experience == After.Experience && P.Unlocked == After.Unlocked);
	}

	// ---- a run that pays nothing (a scripted run, or a fight whose settings were changed)
	{
		FRobotProfile Q;
		Q.Experience = 500;
		FRobotCampaign::StartRun(D, Q, 0, TEXT("Duelist"), Now);
		WinFights(D, Q, 2, Robot);
		FRobotCampaign::BeginFight(D, Q);
		FRobotCampaignEnd Unpaid;
		FRobotCampaign::AfterFight(D, Q, false, FRobotRunRobot(), 10.f, false, &Unpaid);
		TestTrue(TEXT("an unpaid end still ends the run"), Unpaid.bEnded && !Unpaid.bPaid && !Q.CampaignRun.IsValid());
		TestTrue(TEXT("and pays nothing"), Q.Experience == 500 && Q.Unlocked.IsEmpty() && Unpaid.Experience == 0 && !Q.Campaigns.Contains(FRobotCampaign::BestKey(C.Id)));
	}

	// ---- the whole run: every fight won pays every reward, once, and nothing of the run remains
	{
		FRobotProfile Q;
		FRobotCampaign::StartRun(D, Q, 0, TEXT("Duelist"), Now);
		WinFights(D, Q, Fights - 1, Robot);
		TestTrue(TEXT("the run is on its last fight"), FRobotCampaign::Read(D, Q, Run) && Run.Won == Fights - 1);
		FRobotCampaign::BeginFight(D, Q);
		FRobotCampaignEnd Won;
		FRobotCampaign::AfterFight(D, Q, true, Robot, 500.f, true, &Won);
		int32 Xp = C.Experience;
		TArray<FString> Looks = C.Rewards;
		for (const FCampaignFight& F : C.Fights) { Xp += F.Experience; Looks.Append(F.Rewards); }
		TestTrue(TEXT("the last win completes the run"), Won.bEnded && Won.bComplete && Won.bPaid && Won.Won == Fights);
		TestEqual(TEXT("it pays the experience of every fight and of the campaign"), Won.Experience, Xp);
		TestEqual(TEXT("into the profile"), Q.Experience, int64(Xp));
		for (const FString& Id : Looks) TestTrue(TEXT("every look is unlocked: ") + Id, Q.Unlocked.Contains(Id));
		TestEqual(TEXT("a run won is counted"), Q.Campaigns.FindRef(FRobotCampaign::DoneKey(C.Id)), 1);
		TestEqual(TEXT("best run is the whole campaign"), Q.Campaigns.FindRef(FRobotCampaign::BestKey(C.Id)), Fights);
		TestFalse(TEXT("nothing of the run remains: no credits, no robot"), Q.CampaignRun.IsValid() || Q.ToJson().Contains(TEXT("campaignRun")));
		const int64 Xp1 = Q.Experience;
		FRobotCampaign::StartRun(D, Q, 0, TEXT("Duelist"), Now);
		TestTrue(TEXT("a new run starts from nothing"), FRobotCampaign::Read(D, Q, Run) && Run.Won == 0 && !Run.bCarry && Run.Robot.Credits == 0);
		WinFights(D, Q, Fights, Robot);
		TestEqual(TEXT("cosmetics already earned are not granted twice"), Q.Unlocked.Num(), TSet<FString>(Looks).Num());
		TestEqual(TEXT("a second run won pays its experience again"), Q.Experience, Xp1 + Xp);
		TestEqual(TEXT("two runs started"), Q.Campaigns.FindRef(FRobotCampaign::RunsKey(C.Id)), 2);
	}

	// ---- a fight found under way (the game quit or crashed in it) is lost; ending a run between fights pays what it won
	{
		FRobotProfile Q;
		FRobotCampaign::StartRun(D, Q, 0, TEXT("Duelist"), Now);
		WinFights(D, Q, 1, Robot);
		FRobotCampaign::BeginFight(D, Q);
		FRobotProfile Restarted;
		FRobotProfile::FromJson(Q.ToJson(), Restarted);
		TestFalse(TEXT("ending a run is refused while a fight is under way"), FRobotCampaign::Abandon(D, Restarted, true));
		FRobotCampaignEnd Left;
		TestTrue(TEXT("the unfinished fight is settled after a restart"), FRobotCampaign::Settle(D, Restarted, true, &Left));
		TestTrue(TEXT("as a loss that ends the run"), Left.bEnded && Left.Won == 1 && !Restarted.CampaignRun.IsValid() && Restarted.Experience == C.Fights[0].Experience);
		TestFalse(TEXT("there is nothing more to settle"), FRobotCampaign::Settle(D, Restarted, true));

		FRobotProfile A;
		FRobotCampaign::StartRun(D, A, 0, TEXT("Duelist"), Now);
		WinFights(D, A, 2, Robot);
		FRobotCampaignEnd Ended;
		TestTrue(TEXT("a run can be ended between fights"), FRobotCampaign::Abandon(D, A, true, &Ended));
		TestTrue(TEXT("it pays the two fights won"), Ended.Won == 2 && A.Experience == C.Fights[0].Experience + C.Fights[1].Experience && !A.CampaignRun.IsValid());
	}

	// ---- a hand-edited or damaged run is bounded or refused, and an old profile without one still loads
	{
		FRobotProfile Old;
		TestTrue(TEXT("a profile from before campaigns loads"), FRobotProfile::FromJson(TEXT("{\"version\":1,\"experience\":12}"), Old) && !Old.CampaignRun.IsValid() && Old.Campaigns.IsEmpty());
		FRobotProfile Odd;
		const FString Text = TEXT("{\"version\":1,\"campaignRun\":{\"campaign\":\"") + C.Id + TEXT("\",\"won\":1,\"carry\":true,\"inFight\":\"yes\",\"robot\":{\"chassis\":\"brawler\",\"credits\":-40,\"pilot\":7,\"parts\":{\"armL\":-2},\"plates\":[2,\"x\",0.5]}}}");
		TestTrue(TEXT("an odd run reads"), FRobotProfile::FromJson(Text, Odd) && FRobotCampaign::Read(D, Odd, Run));
		TestTrue(TEXT("its values are bounded"), Run.Robot.Credits == 0 && Run.Robot.Pilot == 1.f && Run.Robot.Parts.FindRef(TEXT("armL")) == 0.f && Run.Robot.Plates == TArray<float>({ 1.f, 0.5f }) && !Run.bInFight);
		FRobotProfile Lost;
		FRobotProfile::FromJson(TEXT("{\"campaignRun\":{\"campaign\":\"noSuchCampaign\",\"won\":0}}"), Lost);
		TestFalse(TEXT("a run of a campaign the data lost is not read"), FRobotCampaign::Read(D, Lost, Run));
		TestTrue(TEXT("and a new run can start over it"), FRobotCampaign::StartRun(D, Lost, 0, TEXT("Duelist"), Now) && FRobotCampaign::Read(D, Lost, Run) && Run.Campaign == C.Id);
		FRobotProfile Far;
		FRobotProfile::FromJson(TEXT("{\"campaignRun\":{\"campaign\":\"") + C.Id + TEXT("\",\"won\":99}}"), Far);
		TestFalse(TEXT("a run past the last fight is not read"), FRobotCampaign::Read(D, Far, Run));
	}

	// ---- mending a share
	{
		FRobotRunRobot M = Robot;
		FRobotCampaign::Mend(M, 0.5f);
		TestTrue(TEXT("half a repair mends half of each missing bit"), FMath::IsNearlyEqual(M.Parts.FindRef(TEXT("armL")), 0.75f, 1.e-4f) && M.Plates.IsValidIndex(2) && FMath::IsNearlyEqual(M.Plates[2], 0.5f, 1.e-4f) && FMath::IsNearlyEqual(M.Pilot, 0.8f, 1.e-4f) && M.Repair == 150);
		FRobotCampaign::Mend(M, 1.f);
		TestTrue(TEXT("a full repair leaves nothing to mend"), M.Parts.IsEmpty() && M.Plates.IsEmpty() && M.Pilot == 1.f && M.Repair == 0);
	}

	// ---- combat code takes the carried robot from the war actor only: the war never reads the profile (#130)
	for (const TCHAR* Name : { TEXT("Private/RobotWar.cpp"), TEXT("Private/RobotWarAI.cpp"), TEXT("Public/RobotWar.h"), TEXT("Private/RobotPawn.cpp"), TEXT("Private/RobotCombat.cpp") })
	{
		FString Source;
		if (!FFileHelper::LoadFileToString(Source, *(FPaths::GameSourceDir() / TEXT("RobotDuel") / Name))) { AddInfo(FString(TEXT("source not found, not checked: ")) + Name); continue; }
		TestFalse(FString(TEXT("combat code does not read the profile: ")) + Name, Source.Contains(TEXT("#include \"RobotProfile.h\"")) || Source.Contains(TEXT("#include \"RobotCampaign.h\"")) || Source.Contains(TEXT("URobotProfileSubsystem")));
	}
	return true;
}

#endif
