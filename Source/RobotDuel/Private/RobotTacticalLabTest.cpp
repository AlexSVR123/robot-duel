// The tactical stand, checked without a world (docs/TACTICS.md, "The tactical stand"):
//  - Data: Content/Data/Tactics/TacticalStand.json loads with no unknown key, checks against the game's data, and its
//    places do what the scenarios say on each scenario's layout (the cover hides the subject from the enemy's start, the
//    peek point sees it, every start is clear of the AI's wall nudge; TC05's parapet hides more of a kneeling hull than of
//    a standing one, and its guns still clear it);
//  - Verdict: the bootstrap and the PASS / FAIL / INCONCLUSIVE rule on made-up blocks;
//  - Ladder: a level ladder's rate and ceiling verdict on made-up blocks, the shipped TL01, and what a ladder may not be;
//  - Assault: the defence's band verdict (an edge, not a wall) on made-up blocks, the shipped TA01 on the outpost layout,
//    what an assault may not be, and the attackers' assault play;
//  - FairInformation: what a policy is told depends only on what a person could see or hear, and the policy files reach
//    nothing else (the same rule as Tools/check_repository.py);
//  - Policies: each policy does what its scenario needs from the view alone, and two copies fed the same views agree;
//  - Knobs: sweeps and overrides read and write the game's data by path and can put every value back;
//  - Launch: set= and vary= read as the docs say, a grid has every combination, launch values are checked against the
//    stand and the data, every listed knob resolves, and the AI and movement constants moved into the data (aiRules,
//    rules.movement) hold the values the code had, so moving them changed no fight.
#include "RobotTacticalLab.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotArenaLayout.h"
#include "RobotDuelData.h"
#include "RobotTacticalPolicy.h"
#include "RobotTacticalSight.h"
#include "RobotLegFit.h"
#include "Dom/JsonObject.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "UObject/UnrealType.h"

namespace RobotTacticalLabTest
{
	bool LoadGame(FAutomationTestBase& T, FRobotDuelData& D)
	{
		FString Json;
		const bool bOk = FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0);
		if (bOk) URobotDuelDataSubsystem::CompressFusionGains(D); // the numbers the game plays with
		return T.TestTrue(TEXT("game data loads"), bOk);
	}

	bool LoadStand(FAutomationTestBase& T, FTacticalStandDef& S)
	{
		FString Error;
		const bool bOk = FRobotTacticalLab::Load(FRobotTacticalLab::DataPath(), S, Error);
		if (!bOk) T.AddError(FString::Printf(TEXT("TacticalStand.json: %s"), *Error));
		return bOk;
	}

	FRobotTacticalBlock Block(int32 Seed, int32 WinsA, int32 WinsB, int32 Runs = 2)
	{
		FRobotTacticalBlock B;
		B.Seed = Seed; B.WinsA = WinsA; B.RunsA = Runs; B.WinsB = WinsB; B.RunsB = Runs;
		return B;
	}

	/** The enemy kit_brawler_rail as the stand describes it: autocannon on armR, railgun on armL, rockets on shoulderR. */
	FRobotTacticalTruth RailTruth()
	{
		FRobotTacticalTruth T;
		T.bSees = true; T.Distance = 36.f; T.Pos = FVector2D(24.f, 18.f);
		auto Gun = [&](const TCHAR* Id, const TCHAR* Slot, const TCHAR* Mount, float Dps, float Range, bool bEnergy)
		{
			FRobotTacticalTruthGun& G = T.Guns.AddDefaulted_GetRef();
			G.Id = Id; G.Slot = Slot; G.Mount = Mount; G.Part = FName(*(FString(TEXT("w_")) + Slot)); G.Dps = Dps; G.Range = Range; G.bEnergy = bEnergy;
		};
		Gun(TEXT("railgun"), TEXT("armL"), TEXT("armL"), 38.f, 130.f, false);
		Gun(TEXT("autocannon"), TEXT("armR"), TEXT("armR"), 57.6f, 60.f, false);
		Gun(TEXT("rockets"), TEXT("shoulderR"), TEXT("w_shoulderR"), 50.4f, 70.f, false);
		for (const TCHAR* P : { TEXT("cockpit"), TEXT("torso"), TEXT("armL"), TEXT("armR"), TEXT("legL"), TEXT("legR") }) T.Parts.Add(P, 1.f);
		return T;
	}

	FRobotTacticalView View(float Time, const FVector2D& Pos)
	{
		FRobotTacticalView V;
		V.Time = Time; V.Dt = 0.1f;
		V.Self.Pos = Pos;
		FRobotTacticalOwnGun& G = V.Self.Guns.AddDefaulted_GetRef();
		G.Id = TEXT("rockets"); G.Slot = TEXT("shoulderR"); G.bReady = true; G.Alpha = 120.f; G.Dps = 50.4f;
		return V;
	}

	FString Describe(const FRobotTacticalOrder& O)
	{
		return FString::Printf(TEXT("move=%s arrive=%.2f zone=%s hold=%d hot=%d kneel=%s"), O.MoveTo.IsSet() ? *O.MoveTo->ToString() : TEXT("-"), O.Arrive, *O.Zone.ToString(), O.bHoldFire ? 1 : 0, O.bIgnoreHeatLimit ? 1 : 0,
			O.Kneel.IsSet() ? (*O.Kneel ? TEXT("down") : TEXT("up")) : TEXT("-"));
	}

	/** Comments and string literals out: what is left is the code. */
	FString CodeOnly(const FString& Src)
	{
		FString Out;
		Out.Reserve(Src.Len());
		for (int32 I = 0; I < Src.Len(); ++I)
		{
			const TCHAR C = Src[I], N = I + 1 < Src.Len() ? Src[I + 1] : 0;
			if (C == '/' && N == '/') { while (I < Src.Len() && Src[I] != '\n') ++I; Out += TEXT("\n"); continue; }
			if (C == '/' && N == '*') { I += 2; while (I + 1 < Src.Len() && !(Src[I] == '*' && Src[I + 1] == '/')) ++I; ++I; Out += TEXT(" "); continue; }
			if (C == '"') { ++I; while (I < Src.Len() && Src[I] != '"') { if (Src[I] == '\\') ++I; ++I; } Out += TEXT("\"\""); continue; }
			Out.AppendChar(C);
		}
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotTacticalDataTest, "RobotDuel.Tactics.Data", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotTacticalDataTest::RunTest(const FString&)
{
	using namespace RobotTacticalLabTest;
	FRobotDuelData D;
	FTacticalStandDef S;
	if (!LoadGame(*this, D) || !LoadStand(*this, S)) return false;
	const TArray<FString> Problems = FRobotTacticalLab::Validate(S, D);
	for (const FString& P : Problems) AddError(P);
	TestTrue(TEXT("the stand's data checks against the game's data"), Problems.IsEmpty());
	// a fixed step keeps the machine's load out of the results (docs/TACTICS.md "Fixed step")
	TestTrue(TEXT("the stand runs with a fixed step"), S.TickRate >= 20 && S.TickRate <= 240);
	FTacticalStandDef Coarse = S;
	Coarse.TickRate = 5;
	TestFalse(TEXT("a tick rate too coarse to fight in is refused"), FRobotTacticalLab::Validate(Coarse, D).IsEmpty());

	FString Error;
	FTacticalStandDef Bad;
	TestFalse(TEXT("a misspelt key is refused, not dropped"), FRobotTacticalLab::Parse(TEXT("{\"version\":1,\"layuot\":\"proving\"}"), Bad, Error));
	TestTrue(TEXT("... and named"), Error.Contains(TEXT("layuot")));
	TestFalse(TEXT("a misspelt key deep inside is refused too"), FRobotTacticalLab::Parse(TEXT("{\"scenarios\":[{\"id\":\"X\",\"situations\":[{\"enemyCor\":0.3}]}]}"), Bad, Error));

	for (const TCHAR* Id : { TEXT("TC01"), TEXT("TC03"), TEXT("TC04"), TEXT("TC05") })
	{
		const FTacticalStandScenario* Sc = FRobotTacticalLab::FindScenario(S, Id);
		if (!TestNotNull(*FString::Printf(TEXT("scenario %s is in the data"), Id), Sc)) continue;
		FString Missing;
		TestTrue(*FString::Printf(TEXT("%s: every policy it names is in the code"), Id), FRobotTacticalLab::Implemented(*Sc, Missing));
		TestTrue(*FString::Printf(TEXT("%s: one own and one opposing situation"), Id), FRobotTacticalLab::FindSituation(*Sc, TEXT("own")) && FRobotTacticalLab::FindSituation(*Sc, TEXT("opposing")));
		TestTrue(*FString::Printf(TEXT("%s: one sweep"), Id), Sc->Sweeps.Num() >= 1);
	}
	TestTrue(TEXT("smoke is 16 blocks and decide 50"), S.Suites.Contains(TEXT("smoke")) && S.Suites[TEXT("smoke")].Blocks == 16 && S.Suites.Contains(TEXT("decide")) && S.Suites[TEXT("decide")].Blocks == 50);
	TestTrue(TEXT("PASS needs 20 points at Veteran with a 95% interval"), FMath::IsNearlyEqual(S.Verdict.Margin, 0.2f) && FMath::IsNearlyEqual(S.Verdict.Interval, 0.95f) && S.DecideLevel == TEXT("veteran") && S.Levels.FindRef(TEXT("veteran")) == TEXT("normal"));
	if (const FTacticalStandScenario* Tc04 = FRobotTacticalLab::FindScenario(S, TEXT("TC04")))
	{
		TestTrue(TEXT("TC04 is judged with the target panel and with world cues only"), Tc04->Observe.Contains(TEXT("panel")) && Tc04->Observe.Contains(TEXT("cues")));
		// v3: off the ceiling, the subject starts its own situation handicapped (the opposing one was not at the ceiling)
		const FTacticalStandSituation* Own = FRobotTacticalLab::FindSituation(*Tc04, TEXT("own"));
		const FTacticalStandSituation* Opp = FRobotTacticalLab::FindSituation(*Tc04, TEXT("opposing"));
		TestTrue(TEXT("TC04 v3 starts the subject's core handicapped in its own situation only"), Own && Opp && Own->SubjectCore > 0.f && Own->SubjectCore < 1.f && Opp->SubjectCore == 1.f && Tc04->Version >= 3);
	}

	// ---- each scenario uses its own layout (assault posts and starts: RobotDuel.Tactics.Assault)
	const float Eyes[] = { 3.4f, 3.9f, 4.4f, 4.7f }, Bodies[] = { 2.f, 3.f, 4.f, 5.f };
	// the AI pushes itself off a wall it stands within 1.9 + 1.2 m of (ARobotAIController::Tick): a mark closer than that
	// is never held
	const float Nudge = 3.1f;
	for (const FTacticalStandScenario& Sc : S.Scenarios)
	{
		if (FRobotTacticalLab::IsAssault(Sc)) continue;
		const TArray<FRobotArenaLayout::FBlock> B = FRobotArenaLayout::Blocks(FRobotArenaLayout::Find(D, FRobotTacticalLab::LayoutOf(S, Sc)));
		auto Lines = [&](const FVector2D& A, const FVector2D& C)
		{
			int32 Clear = 0;
			for (const float E : Eyes) for (const float H : Bodies) Clear += FRobotArenaLayout::SightBlocked(B, FVector(A.X, A.Y, E), FVector(C.X, C.Y, H)) ? 0 : 1;
			return Clear;
		};
		for (const FTacticalStandSituation& X : Sc.Situations)
		{
			const FVector2D Sub(X.Subject.X, X.Subject.Z), Foe(X.Enemy.X, X.Enemy.Z);
			TestFalse(*FString::Printf(TEXT("%s %s: the subject's start is %.1f m clear of every block"), *Sc.Id, *X.Role, Nudge), FRobotArenaLayout::NearBlock(B, Sub, Nudge));
			TestFalse(*FString::Printf(TEXT("%s %s: the enemy's start is %.1f m clear of every block"), *Sc.Id, *X.Role, Nudge), FRobotArenaLayout::NearBlock(B, Foe, Nudge));
			for (const FTacticalStandPolicy* P : { &Sc.A, &Sc.B })
			{
				if (!P->Params.Contains(TEXT("coverX"))) continue;
				const FVector2D Cover(P->Params[TEXT("coverX")], P->Params[TEXT("coverZ")]), Peek(P->Params[TEXT("peekX")], P->Params[TEXT("peekZ")]);
				TestEqual(*FString::Printf(TEXT("%s %s: the cover hides the subject from the enemy's start (clear lines)"), *Sc.Id, *X.Role), Lines(Cover, Foe), 0);
				TestTrue(*FString::Printf(TEXT("%s %s: the peek point sees the enemy's start (%d of 16 lines clear)"), *Sc.Id, *X.Role, Lines(Peek, Foe)), Lines(Peek, Foe) >= 12);
				TestFalse(*FString::Printf(TEXT("%s: cover and peek are %.1f m clear of every block"), *Sc.Id, Nudge), FRobotArenaLayout::NearBlock(B, Cover, Nudge) || FRobotArenaLayout::NearBlock(B, Peek, Nudge));
			}
			if (Sc.Id == TEXT("TC03")) TestTrue(TEXT("TC03 starts in sight of each other"), Lines(Sub, Foe) >= 12);
		}
	}

	// ---- TC05: the parapet is at the waist of the subject's frame. Where A kneels and B stands, the enemy at its start
	// sees the lower half of a standing hull and not of a kneeling one, and a kneeling robot's guns still clear it.
	if (const FTacticalStandScenario* Tc05 = FRobotTacticalLab::FindScenario(S, TEXT("TC05")))
	{
		TestEqual(TEXT("TC05 is played on the parapet line"), FRobotTacticalLab::LayoutOf(S, *Tc05), FString(TEXT("parapet")));
		TestTrue(TEXT("TC05: A kneels and B stands at the same place"), Tc05->A.Policy == TEXT("kneel") && Tc05->B.Policy == TEXT("stand")
			&& Tc05->A.Params.FindRef(TEXT("x")) == Tc05->B.Params.FindRef(TEXT("x")) && Tc05->A.Params.FindRef(TEXT("z")) == Tc05->B.Params.FindRef(TEXT("z")));
		const TArray<FRobotArenaLayout::FBlock> B = FRobotArenaLayout::Blocks(FRobotArenaLayout::Find(D, TEXT("parapet")));
		const FChassisDef* Ch = D.Chassis.Find(TEXT("brawler"));
		const FLegsDef* Lg = D.Legs.Find(TEXT("walker"));
		const FTacticalStandSituation* Own = FRobotTacticalLab::FindSituation(*Tc05, TEXT("own"));
		if (Ch && Lg && Own && TestTrue(TEXT("TC05's subject is a Brawler on walker legs"), Own->SubjectKit.StartsWith(TEXT("kit_brawler"))))
		{
			const float Hip = Ch->Hip * Lg->HipMult, H = Ch->Size.H;
			const RobotLegFit::FKneelPose K = RobotLegFit::Kneel(RobotLegFit::ELegs::Walker, false, Hip);
			const float Drop = K.DropCm / 100.f;
			const FVector2D Spot(Tc05->A.Params.FindRef(TEXT("x")), Tc05->A.Params.FindRef(TEXT("z"))), Foe(Own->Enemy.X, Own->Enemy.Z);
			const float EnemyEye = Hip + H * 0.7f; // TorsoPos of the same frame standing
			auto Seen = [&](float Height) { return !FRobotArenaLayout::SightBlocked(B, FVector(Foe.X, Foe.Y, EnemyEye), FVector(Spot.X, Spot.Y, Height)); };
			const float LowHull = Hip + H * 0.25f; // the lower half of the hull, as ARobotAIController::KneelHelps measures it
			TestTrue(FString::Printf(TEXT("TC05: standing, the lower hull (%.2f m) is in the enemy's sight over the parapet"), LowHull), Seen(LowHull));
			TestFalse(FString::Printf(TEXT("TC05: kneeling, it is behind the parapet (%.2f m)"), LowHull - Drop), Seen(LowHull - Drop));
			TestTrue(TEXT("TC05: kneeling, the cockpit is still in sight (the robot fights, it does not hide)"), Seen(Hip + H + 0.3f - Drop));
			// an arm gun's muzzle (ARobotPawn::BuildModel): 1.1 m over the hip and about 2.2 m ahead of it, the arm level
			TestFalse(TEXT("TC05: kneeling, an arm gun shoots over the parapet at the enemy's torso"), FRobotArenaLayout::SightBlocked(B, FVector(Spot.X, Spot.Y + 2.2f, Hip + 1.1f - Drop), FVector(Foe.X, Foe.Y, Hip + H * 0.5f)));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotTacticalVerdictTest, "RobotDuel.Tactics.Verdict", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotTacticalVerdictTest::RunTest(const FString&)
{
	using namespace RobotTacticalLabTest;
	FTacticalStandVerdict Rule; // 20 points, 95%, 4000 resamples, 10 blocks, 5 points tolerance
	auto Many = [](int32 N, int32 WinsA, int32 WinsB) { TArray<FRobotTacticalBlock> Out; for (int32 I = 0; I < N; ++I) Out.Add(Block(I, WinsA, WinsB)); return Out; };
	const TArray<FRobotTacticalBlock> Strong = Many(20, 2, 0), Even = Many(20, 1, 1), Reverse = Many(20, 0, 2);

	const FRobotTacticalCompare C = FRobotTacticalLab::Compare(Strong, Rule, 81);
	TestTrue(TEXT("rates and the mean block difference"), C.Blocks == 20 && C.RunsA == 40 && FMath::IsNearlyEqual(C.RateA, 1.f) && FMath::IsNearlyEqual(C.RateB, 0.f) && FMath::IsNearlyEqual(C.Diff, 1.f));
	TArray<FRobotTacticalBlock> Mixed;
	for (int32 I = 0; I < 12; ++I) Mixed.Add(I < 4 ? Block(I, 1, 0) : Block(I, 1, 1));
	const FRobotTacticalCompare M1 = FRobotTacticalLab::Compare(Mixed, Rule, 81), M2 = FRobotTacticalLab::Compare(Mixed, Rule, 81);
	TestTrue(TEXT("the interval holds the mean and is the same for the same seed"), M1.Lo <= M1.Diff && M1.Diff <= M1.Hi && M1.Lo == M2.Lo && M1.Hi == M2.Hi);
	TestTrue(*FString::Printf(TEXT("the interval has width on mixed blocks [%.2f, %.2f]"), M1.Lo, M1.Hi), M1.Hi - M1.Lo > 0.1f);
	TArray<FRobotTacticalBlock> Holed = Strong;
	Holed.Add(Block(99, 0, 0, 0));
	TestEqual(TEXT("a block without episodes is left out"), FRobotTacticalLab::Compare(Holed, Rule, 81).Blocks, 20);

	auto Verdict = [&](const TArray<FRobotTacticalBlock>& Own, const TArray<FRobotTacticalBlock>& Opp)
	{
		return FRobotTacticalLab::Judge(FRobotTacticalLab::Compare(Own, Rule, 81), FRobotTacticalLab::Compare(Opp, Rule, 81), Rule).Verdict;
	};
	TestTrue(TEXT("PASS: A far ahead in its own situation, even in the opposing one"), Verdict(Strong, Even) == ERobotTacticalVerdict::Pass);
	TestTrue(TEXT("PASS: B better in the opposing situation is what it should be"), Verdict(Strong, Reverse) == ERobotTacticalVerdict::Pass);
	TestTrue(TEXT("FAIL: no difference in A's own situation"), Verdict(Even, Even) == ERobotTacticalVerdict::Fail);
	TestTrue(TEXT("FAIL: A also far better where B should hold"), Verdict(Strong, Strong) == ERobotTacticalVerdict::Fail);
	TestTrue(TEXT("INCONCLUSIVE: a lead the blocks cannot settle"), Verdict(Mixed, Even) == ERobotTacticalVerdict::Inconclusive);
	TestTrue(TEXT("INCONCLUSIVE: too few blocks, whatever the numbers"), Verdict(Many(5, 2, 0), Many(5, 1, 1)) == ERobotTacticalVerdict::Inconclusive);
	const FRobotTacticalJudgement J = FRobotTacticalLab::Judge(FRobotTacticalLab::Compare(Even, Rule, 81), FRobotTacticalLab::Compare(Even, Rule, 81), Rule);
	TestTrue(TEXT("a verdict gives its cause with the numbers"), J.Cause.Contains(TEXT("not 20 points ahead")) && J.Cause.Contains(TEXT("own: A 50%")));
	TestEqual(TEXT("verdict names"), FString(FRobotTacticalLab::VerdictName(ERobotTacticalVerdict::NotImplemented)) + FRobotTacticalLab::VerdictName(ERobotTacticalVerdict::Pass), FString(TEXT("NOT_IMPLEMENTEDPASS")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotTacticalLadderTest, "RobotDuel.Tactics.Ladder", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotTacticalLadderTest::RunTest(const FString&)
{
	using namespace RobotTacticalLabTest;
	FTacticalStandVerdict Rule; // 95%, 4000 resamples, 10 blocks
	// a ladder block: every episode is the lower level's own play; Block(seed, wins of the A arm, wins of the B arm, 2 each)
	auto Many = [](int32 N, int32 WinsA, int32 WinsB) { TArray<FRobotTacticalBlock> Out; for (int32 I = 0; I < N; ++I) Out.Add(Block(I, WinsA, WinsB)); return Out; };

	const FRobotTacticalCompare None = FRobotTacticalLab::Rate(Many(16, 0, 0), Rule, 81);
	TestTrue(TEXT("rate: every episode of a block counts, whatever its arm"), None.Blocks == 16 && None.RunsA == 64 && None.RunsB == 0 && None.RateA == 0.f && None.Hi == 0.f);
	const FRobotTacticalCompare Half = FRobotTacticalLab::Rate(Many(16, 1, 1), Rule, 81);
	TestTrue(TEXT("rate: the pooled rate and the mean block rate"), FMath::IsNearlyEqual(Half.RateA, 0.5f) && FMath::IsNearlyEqual(Half.Diff, 0.5f));
	TArray<FRobotTacticalBlock> Rare;
	for (int32 I = 0; I < 16; ++I) Rare.Add(Block(I, I % 4 == 0 ? 1 : 0, 0)); // one win in 16 episodes
	const FRobotTacticalCompare R1 = FRobotTacticalLab::Rate(Rare, Rule, 81), R2 = FRobotTacticalLab::Rate(Rare, Rule, 81);
	TestTrue(*FString::Printf(TEXT("rate: the interval holds the mean and repeats for the same seed [%.3f, %.3f]"), R1.Lo, R1.Hi), R1.Lo <= R1.Diff && R1.Diff <= R1.Hi && R1.Lo == R2.Lo && R1.Hi == R2.Hi && R1.Hi > R1.Lo);
	TArray<FRobotTacticalBlock> Holed = Many(12, 0, 0);
	Holed.Add(Block(99, 0, 0, 0));
	TestEqual(TEXT("rate: a block without episodes is left out"), FRobotTacticalLab::Rate(Holed, Rule, 81).Blocks, 12);

	auto Verdict = [&](const TArray<FRobotTacticalBlock>& Blocks, float Ceiling) { return FRobotTacticalLab::JudgeCeiling(FRobotTacticalLab::Rate(Blocks, Rule, 81), Ceiling, Rule).Verdict; };
	TestTrue(TEXT("PASS: the lower level never wins"), Verdict(Many(16, 0, 0), 0.15f) == ERobotTacticalVerdict::Pass);
	TestTrue(TEXT("PASS: one win in sixteen stays under a 15% ceiling"), Verdict(Rare, 0.15f) == ERobotTacticalVerdict::Pass);
	TestTrue(TEXT("FAIL: the lower level wins half its duels"), Verdict(Many(16, 1, 1), 0.15f) == ERobotTacticalVerdict::Fail);
	TestTrue(TEXT("INCONCLUSIVE: a rate whose interval holds the ceiling"), Verdict(Rare, 0.0625f) == ERobotTacticalVerdict::Inconclusive);
	TestTrue(TEXT("INCONCLUSIVE: too few blocks, whatever the numbers"), Verdict(Many(5, 0, 0), 0.15f) == ERobotTacticalVerdict::Inconclusive);
	const FRobotTacticalJudgement J = FRobotTacticalLab::JudgeCeiling(FRobotTacticalLab::Rate(Many(16, 1, 1), Rule, 81), 0.15f, Rule);
	TestTrue(*FString::Printf(TEXT("a ladder verdict gives its cause with the numbers: %s"), *J.Cause), J.Cause.Contains(TEXT("wins too often")) && J.Cause.Contains(TEXT("50% of 64")));
	TestTrue(TEXT("ladder ranks"), FRobotTacticalLab::LadderRank(TEXT("rookie")) == 0 && FRobotTacticalLab::LadderRank(TEXT("Veteran")) == 1 && FRobotTacticalLab::LadderRank(TEXT("ace")) == 2 && FRobotTacticalLab::LadderRank(TEXT("easy")) == INDEX_NONE);

	// ---- the shipped ladder: Rookie against the next level up, the same robot on both sides
	FRobotDuelData D;
	FTacticalStandDef S;
	if (!LoadGame(*this, D) || !LoadStand(*this, S)) return false;
	const FTacticalStandScenario* Tl01 = FRobotTacticalLab::FindScenario(S, TEXT("TL01"));
	if (!TestNotNull(TEXT("TL01 is in the stand's data"), Tl01)) return false;
	FString Missing;
	TestTrue(TEXT("TL01 is a ladder of Rookie against Veteran"), FRobotTacticalLab::IsLadder(*Tl01) && Tl01->Level == TEXT("rookie") && Tl01->EnemyLevel == TEXT("veteran")
		&& S.Levels.FindRef(TEXT("rookie")) == TEXT("easy") && S.Levels.FindRef(TEXT("veteran")) == TEXT("normal"));
	TestTrue(TEXT("TL01: the lower level wins at most about one duel in ten (ceiling at most 20%) and a win means the enemy out"), Tl01->Ceiling > 0.f && Tl01->Ceiling <= 0.2f && Tl01->Metric == TEXT("won_alive"));
	TestTrue(TEXT("TL01: the plain AI on both sides, every policy in the code"), Tl01->A.Policy == TEXT("ai") && Tl01->B.Policy.IsEmpty() && FRobotTacticalLab::Implemented(*Tl01, Missing));
	TestTrue(TEXT("TL01: at least three duels"), Tl01->Situations.Num() >= 3);
	TSet<FString> Kits;
	for (const FTacticalStandSituation& X : Tl01->Situations)
	{
		TestTrue(*FString::Printf(TEXT("TL01 %s: a mirror match flown by the plain AI"), *X.Name), X.Role == TEXT("duel") && X.SubjectKit == X.EnemyKit && X.EnemyPolicy.Policy == TEXT("ai") && X.EnemyCore == 1.f && X.SubjectCore == 1.f);
		Kits.Add(X.SubjectKit);
	}
	TestEqual(TEXT("TL01: each duel has its own kit robot"), Kits.Num(), Tl01->Situations.Num());

	// ---- what a ladder may not be
	auto Refused = [&](TFunctionRef<void(FTacticalStandScenario&)> Break, const TCHAR* What)
	{
		FTacticalStandDef Bad = S;
		Break(*Bad.Scenarios.FindByPredicate([](const FTacticalStandScenario& X) { return X.Id == TEXT("TL01"); }));
		TestFalse(What, FRobotTacticalLab::Validate(Bad, D).IsEmpty());
	};
	Refused([](FTacticalStandScenario& X) { X.EnemyLevel = TEXT("rookie"); }, TEXT("a ladder against its own level is refused"));
	Refused([](FTacticalStandScenario& X) { X.Level = TEXT("ace"); }, TEXT("a ladder against a lower level is refused"));
	Refused([](FTacticalStandScenario& X) { X.Level = TEXT("easy"); }, TEXT("a ladder level that is not a stand level is refused"));
	Refused([](FTacticalStandScenario& X) { X.Ceiling = 0.f; }, TEXT("a ceiling of 0 is refused"));
	Refused([](FTacticalStandScenario& X) { X.B.Policy = TEXT("ai"); }, TEXT("a ladder with a B play is refused"));
	Refused([](FTacticalStandScenario& X) { X.Situations[0].Role = TEXT("own"); }, TEXT("a ladder situation that is not a duel is refused"));
	Refused([](FTacticalStandScenario& X) { X.Kind = TEXT("ladders"); }, TEXT("an unknown kind is refused"));
	FTacticalStandDef AbWithLevel = S;
	AbWithLevel.Scenarios[0].Level = TEXT("rookie");
	TestFalse(TEXT("an A/B scenario with a ladder's level is refused"), FRobotTacticalLab::Validate(AbWithLevel, D).IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotTacticalAssaultTest, "RobotDuel.Tactics.Assault", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotTacticalAssaultTest::RunTest(const FString&)
{
	using namespace RobotTacticalLabTest;
	FTacticalStandVerdict Rule; // 95%, 4000 resamples, 10 blocks
	// an assault block: the defence on blue and on red, Wins of the two won by the defence
	auto Blocks = [](int32 N, TFunctionRef<int32(int32)> Wins)
	{
		TArray<FRobotTacticalBlock> Out;
		for (int32 I = 0; I < N; ++I) { FRobotTacticalBlock B; B.Seed = I; B.RunsA = 2; B.WinsA = Wins(I); Out.Add(B); }
		return Out;
	};
	auto Band = [&](const TArray<FRobotTacticalBlock>& B) { return FRobotTacticalLab::JudgeBand(FRobotTacticalLab::Rate(B, Rule, 81), 0.5f, 0.8f, Rule); };
	// 65%: both won in three blocks of ten, one of the two in the rest
	const TArray<FRobotTacticalBlock> Edge = Blocks(50, [](int32 I) { return I % 10 == 0 || I % 10 == 4 || I % 10 == 7 ? 2 : 1; });
	const FRobotTacticalCompare R = FRobotTacticalLab::Rate(Edge, Rule, 81);
	TestTrue(*FString::Printf(TEXT("the defence's rate pools both sides [%.2f, %.2f]"), R.Lo, R.Hi), R.Blocks == 50 && R.RunsA == 100 && FMath::IsNearlyEqual(R.RateA, 0.65f) && R.Lo > 0.5f && R.Hi < 0.8f);
	const FRobotTacticalJudgement Pass = Band(Edge);
	TestTrue(*FString::Printf(TEXT("PASS: an edge that is not a wall (%s)"), *Pass.Cause), Pass.Verdict == ERobotTacticalVerdict::Pass && Pass.Cause.Contains(TEXT("has the edge")));
	const FRobotTacticalJudgement Even = Band(Blocks(20, [](int32) { return 1; }));
	TestTrue(*FString::Printf(TEXT("FAIL: an even split is no edge (%s)"), *Even.Cause), Even.Verdict == ERobotTacticalVerdict::Fail && Even.Cause.Contains(TEXT("no edge")));
	TestTrue(TEXT("FAIL: a defence that loses most of its fights"), Band(Blocks(20, [](int32 I) { return I % 2; })).Verdict == ERobotTacticalVerdict::Fail);
	const FRobotTacticalJudgement Wall = Band(Blocks(20, [](int32) { return 2; }));
	TestTrue(*FString::Printf(TEXT("FAIL: a defence that wins every fight is too strong (%s)"), *Wall.Cause), Wall.Verdict == ERobotTacticalVerdict::Fail && Wall.Cause.Contains(TEXT("too strong")));
	const FRobotTacticalJudgement Coin = Band(Blocks(16, [](int32 I) { return I % 2 ? 2 : 0; }));
	TestTrue(*FString::Printf(TEXT("INCONCLUSIVE: an interval across the floor (%s)"), *Coin.Cause), Coin.Verdict == ERobotTacticalVerdict::Inconclusive && Coin.Cause.Contains(TEXT("more blocks would settle it")));
	TestTrue(TEXT("INCONCLUSIVE: too few blocks, whatever the numbers"), Band(Blocks(5, [](int32) { return 2; })).Verdict == ERobotTacticalVerdict::Inconclusive);

	// ---- the shipped assault: the outpost's line held by 1, 3 and 5 robots against as many of the same robot
	FRobotDuelData D;
	FTacticalStandDef S;
	if (!LoadGame(*this, D) || !LoadStand(*this, S)) return false;
	const FTacticalStandScenario* Ta = FRobotTacticalLab::FindScenario(S, TEXT("TA01"));
	if (!TestNotNull(TEXT("TA01 is in the stand's data"), Ta)) return false;
	FString Missing;
	TestTrue(TEXT("TA01 is an assault on the outpost layout, judged by the defence's win rate"), FRobotTacticalLab::IsAssault(*Ta) && FRobotTacticalLab::LayoutOf(S, *Ta) == TEXT("outpost") && Ta->Metric == TEXT("defence"));
	TestTrue(TEXT("TA01: defenders hold their posts, attackers go for the objective, every policy in the code"), Ta->A.Policy == TEXT("anchor") && Ta->B.Policy.IsEmpty() && FRobotTacticalLab::Implemented(*Ta, Missing));
	TestTrue(TEXT("TA01: an edge is over half the fights, too strong is at most 85%, the objective falls in 10 s or so of a window of minutes"),
		Ta->Floor >= 0.5f && Ta->Ceiling > Ta->Floor && Ta->Ceiling <= 0.85f && Ta->Capture >= 5.f && Ta->Capture <= 20.f && Ta->Window >= 120.f);
	const FMapDef* Out = D.ArenaLayouts.Find(TEXT("outpost"));
	if (!TestNotNull(TEXT("DATA.arenaLayouts has \"outpost\""), Out)) return false;
	// on a mark: at its centre; in a mark: inside its circle
	auto OnMark = [&](const FString& Name, const FVector2D& P) { const FWarZone* Z = FRobotArenaLayout::Mark(*Out, Name); return Z && FVector2D::Distance(FVector2D(Z->CX, Z->CZ), P) < 0.01f; };
	auto InMark = [&](const FString& Name, const FVector2D& P) { const FWarZone* Z = FRobotArenaLayout::Mark(*Out, Name); return Z && FVector2D::Distance(FVector2D(Z->CX, Z->CZ), P) <= Z->R; };
	const FTacticalStandSituation* Five = Ta->Situations.FindByPredicate([](const FTacticalStandSituation& X) { return X.Size == 5; });
	if (!TestNotNull(TEXT("TA01 has a 5v5"), Five)) return false;
	TSet<int32> Sizes;
	for (const FTacticalStandSituation& X : Ta->Situations)
	{
		Sizes.Add(X.Size);
		TestTrue(*FString::Printf(TEXT("TA01 %dv%d: the same robot on both sides at full cores, the attack plays assault"), X.Size, X.Size),
			X.Role == TEXT("assault") && X.SubjectKit == X.EnemyKit && X.SubjectCore == 1.f && X.EnemyCore == 1.f && X.EnemyPolicy.Policy == TEXT("assault"));
		TestTrue(*FString::Printf(TEXT("TA01 %dv%d: the objective is the outpost's own"), X.Size, X.Size), OnMark(TEXT("objective_blue"), FVector2D(X.Zone.X, X.Zone.Z)) && FMath::IsNearlyEqual(X.Zone.R, FRobotArenaLayout::Mark(*Out, TEXT("objective_blue"))->R));
		bool bPosts = X.Posts.Num() == X.Size, bStarts = X.Starts.Num() == X.Size;
		for (int32 I = 0; I < X.Posts.Num(); ++I)
		{
			// a smaller team holds the 5v5's first posts: the centre, then outward in pairs
			bPosts &= Five->Posts.IsValidIndex(I) && FMath::IsNearlyEqual(X.Posts[I].X, Five->Posts[I].X) && FMath::IsNearlyEqual(X.Posts[I].Z, Five->Posts[I].Z);
			bPosts &= OnMark(FString::Printf(TEXT("post_blue_%d"), I + 1), FVector2D(X.Posts[I].X, X.Posts[I].Z));
		}
		for (const FTacticalStandPoint& P : X.Starts) bStarts &= InMark(TEXT("staging_red"), FVector2D(P.X, P.Z));
		TestTrue(*FString::Printf(TEXT("TA01 %dv%d: the defenders stand on the outpost's marked posts, the 5v5's first ones"), X.Size, X.Size), bPosts);
		TestTrue(*FString::Printf(TEXT("TA01 %dv%d: the attackers start in the far staging area"), X.Size, X.Size), bStarts);
	}
	TestTrue(TEXT("TA01: 1v1, 3v3 and 5v5"), Sizes.Num() == 3 && Sizes.Contains(1) && Sizes.Contains(3) && Sizes.Contains(5));
	TestTrue(TEXT("TA01: the AI's aim penalty for moving, rushing attackers and a looser leash are swept"),
		Ta->Sweeps.ContainsByPredicate([](const FTacticalStandSweep& W) { return W.Knob.EndsWith(TEXT(".moveBloom")); })
		&& Ta->Sweeps.ContainsByPredicate([](const FTacticalStandSweep& W) { return W.Knob == TEXT("enemy.rush"); })
		&& Ta->Sweeps.ContainsByPredicate([](const FTacticalStandSweep& W) { return W.Knob == TEXT("a.leash"); }));

	// ---- what an assault may not be: each break is refused, and named
	auto Refused = [&](TFunctionRef<void(FTacticalStandScenario&)> Break, const TCHAR* Expect, const TCHAR* What)
	{
		FTacticalStandDef Bad = S;
		Break(*Bad.Scenarios.FindByPredicate([](const FTacticalStandScenario& X) { return X.Id == TEXT("TA01"); }));
		const TArray<FString> E = FRobotTacticalLab::Validate(Bad, D);
		TestTrue(*FString::Printf(TEXT("%s (%s)"), What, E.Num() ? *E[0] : TEXT("no problem found")), E.ContainsByPredicate([&](const FString& P) { return P.Contains(Expect); }));
	};
	auto First = [](FTacticalStandScenario& X) -> FTacticalStandSituation& { return X.Situations[0]; };
	Refused([](FTacticalStandScenario& X) { X.Metric = TEXT("won_alive"); }, TEXT("metric is defence"), TEXT("an assault judged by another metric is refused"));
	Refused([](FTacticalStandScenario& X) { X.B.Policy = TEXT("ai"); }, TEXT("leave b out"), TEXT("an assault with a B play is refused"));
	Refused([](FTacticalStandScenario& X) { X.Level = TEXT("rookie"); }, TEXT("same level"), TEXT("an assault with a level per side is refused"));
	Refused([](FTacticalStandScenario& X) { X.Floor = 0.9f; }, TEXT("ceiling must be above floor"), TEXT("a floor over the ceiling is refused"));
	Refused([](FTacticalStandScenario& X) { X.Capture = X.Window; }, TEXT("capture must be"), TEXT("a capture as long as the window is refused"));
	Refused([](FTacticalStandScenario& X) { X.A.Policy = TEXT("peek"); }, TEXT("the defence plays anchor or ai"), TEXT("a defence that does not hold is refused"));
	Refused([](FTacticalStandScenario& X) { X.A.Params.Add(TEXT("x"), 0.f); }, TEXT("set by the stand"), TEXT("a defence that names its own post is refused"));
	Refused([&](FTacticalStandScenario& X) { First(X).EnemyPolicy.Params.Add(TEXT("r"), 9.f); }, TEXT("set by the stand"), TEXT("an attack that names its own objective is refused"));
	Refused([&](FTacticalStandScenario& X) { First(X).EnemyPolicy.Policy = TEXT("anchor"); }, TEXT("the attack plays assault or ai"), TEXT("an attack that holds its start is refused"));
	Refused([&](FTacticalStandScenario& X) { First(X).Role = TEXT("own"); }, TEXT("all assault"), TEXT("an assault situation of another role is refused"));
	Refused([&](FTacticalStandScenario& X) { First(X).Size = 2; }, TEXT("size must be 1, 3 or 5"), TEXT("a team size the game has no battle for is refused"));
	Refused([&](FTacticalStandScenario& X) { const FTacticalStandSituation Twin = X.Situations[0]; X.Situations.Add(Twin); }, TEXT("two situations of the same size"), TEXT("two situations of one size are refused"));
	Refused([&](FTacticalStandScenario& X) { const FTacticalStandPoint Extra = First(X).Starts[0]; First(X).Starts.Add(Extra); }, TEXT("one post and one start per robot"), TEXT("a start without its post is refused"));
	Refused([&](FTacticalStandScenario& X) { First(X).Posts[0].Z = -20.f; }, TEXT("within 3.1 m of a block"), TEXT("a post the AI's wall nudge would push it off is refused"));
	Refused([&](FTacticalStandScenario& X) { First(X).Zone.R = 1.f; }, TEXT("radius of 2 m"), TEXT("a pinpoint objective is refused"));
	Refused([&](FTacticalStandScenario& X) { First(X).Zone.Z = -24.f; }, TEXT("inside the objective"), TEXT("a post inside the objective is refused"));
	Refused([&](FTacticalStandScenario& X) { First(X).Starts[0].Z = 0.f; }, TEXT("less than 25 m"), TEXT("an attacker starting on top of the defence is refused"));
	Refused([](FTacticalStandScenario& X) { X.Sweeps[0].Knob = TEXT("a.x"); }, TEXT("swept by editing them"), TEXT("a sweep of a post is refused"));
	Refused([](FTacticalStandScenario& X) { X.Layout = TEXT("no_such_layout"); }, TEXT("is not in DATA.arenaLayouts"), TEXT("an unknown layout is refused"));
	FTacticalStandDef AbWithPosts = S;
	AbWithPosts.Scenarios[0].Situations[0].Size = 3;
	TestTrue(TEXT("an A/B situation with a team size is refused"), FRobotTacticalLab::Validate(AbWithPosts, D).ContainsByPredicate([](const FString& P) { return P.Contains(TEXT("are for an assault")); }));

	// ---- the attackers' play: walk to the objective unseen, fight where they are when they see a defender, hold it once in
	{
		const FVector2D Goal(0.f, -30.f);
		TSharedPtr<IRobotTacticalPolicy> P = RobotTacticalPolicies::Make(TEXT("assault"), { { TEXT("x"), 0.f }, { TEXT("z"), -30.f }, { TEXT("r"), 4.5f } });
		FRobotTacticalView V = View(1.f, FVector2D(0.f, 41.f));
		FRobotTacticalOrder O;
		P->Think(V, O);
		TestTrue(TEXT("assault: nobody in sight, it walks to the objective, into it"), O.MoveTo.IsSet() && O.MoveTo->Equals(Goal) && O.Arrive >= 1.f && O.Arrive < 4.5f);
		V.Time = 5.f; V.Self.Pos = FVector2D(0.f, 10.f); V.Enemy.bVisible = true; V.Enemy.Pos = FVector2D(0.f, -22.6f); V.Enemy.Dist = 32.6f;
		O = FRobotTacticalOrder(); P->Think(V, O);
		TestFalse(TEXT("assault: a defender in sight, it fights where it is, as the AI does"), O.MoveTo.IsSet());
		V.Time = 9.f; V.Self.Pos = FVector2D(1.f, -29.f);
		O = FRobotTacticalOrder(); P->Think(V, O);
		TestTrue(TEXT("assault: in the objective, it holds it whatever it sees"), O.MoveTo.IsSet() && O.MoveTo->Equals(Goal));
		TestTrue(*FString::Printf(TEXT("assault: notes when it first saw a defender and reached the objective (%s)"), *P->Notes()), P->Notes().Contains(TEXT("first_sight_s=5.0 reached_s=9.0")));
		TSharedPtr<IRobotTacticalPolicy> Rush = RobotTacticalPolicies::Make(TEXT("assault"), { { TEXT("x"), 0.f }, { TEXT("z"), -30.f }, { TEXT("r"), 4.5f }, { TEXT("rush"), 1.f } });
		V.Time = 5.f; V.Self.Pos = FVector2D(0.f, 10.f);
		O = FRobotTacticalOrder(); Rush->Think(V, O);
		TestTrue(TEXT("assault rush=1: it keeps walking under fire"), O.MoveTo.IsSet() && O.MoveTo->Equals(Goal));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotTacticalFairInformationTest, "RobotDuel.Tactics.FairInformation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotTacticalFairInformationTest::RunTest(const FString&)
{
	using namespace RobotTacticalLabTest;
	using RobotTacticalSight::Describe;
	using RobotTacticalSight::Gate;

	// ---- out of sight: only the public kit, and gunfire heard within 100 m
	{
		FRobotTacticalTruth A = RailTruth(), B = RailTruth();
		A.bSees = B.bSees = false;
		B.Pos = FVector2D(-30.f, 5.f); B.Distance = 50.f; B.CoreHeat = 0.95f; B.bOverheated = true; B.Parts[TEXT("armR")] = 0.1f; B.Lost.Add(TEXT("legL"));
		B.Guns[0].Heat = 0.99f; B.Guns[0].bLocked = true; B.Guns[1].bLost = true;
		for (const ERobotObserve Mode : { ERobotObserve::Panel, ERobotObserve::Cues })
			TestEqual(TEXT("out of sight, nothing of where it is, how hurt or how hot it is reaches the policy"), Describe(Gate(A, Mode)), Describe(Gate(B, Mode)));
		const FRobotTacticalEnemy E = Gate(A, ERobotObserve::Panel);
		TestTrue(TEXT("out of sight: no position, no panel, the kit is known"), !E.bVisible && E.Dist < 0.f && !E.bPanel && E.Parts.IsEmpty() && E.Guns.Num() == 3 && E.Guns[1].Id == TEXT("autocannon") && E.Guns[1].Heat < 0.f);
		A.LastShotAge = 0.1f; A.Distance = 80.f;
		TestTrue(TEXT("gunfire is heard through walls within 100 m, not seen"), Gate(A, ERobotObserve::Cues).bFiringHeard && !Gate(A, ERobotObserve::Cues).bFiringSeen);
		A.Distance = 120.f;
		TestFalse(TEXT("... and not heard past 100 m"), Gate(A, ERobotObserve::Cues).bFiringHeard);
	}

	// ---- in sight, world cues only: no numbers, only what shows on the robot
	{
		FRobotTacticalTruth A = RailTruth(), B = RailTruth();
		B.CoreHeat = 0.97f; B.bOverheated = true; B.Parts[TEXT("torso")] = 0.2f;
		A.Guns[1].Heat = 0.2f; B.Guns[1].Heat = 0.7f; // the same band: no smoke under 75%
		B.Guns[0].bLocked = true; // a locked ballistic gun vents nothing
		TestEqual(TEXT("cues: core heat, the damage doll and gun heat inside a band do not reach the policy"), Describe(Gate(A, ERobotObserve::Cues)), Describe(Gate(B, ERobotObserve::Cues)));
		TestTrue(TEXT("panel: the same differences are on the target panel"), Describe(Gate(A, ERobotObserve::Panel)) != Describe(Gate(B, ERobotObserve::Panel)));
		FRobotTacticalTruth L = RailTruth();
		L.Guns[0].bEnergy = true; L.Guns[0].Heat = 0.9f; L.Guns[0].bLocked = true; L.Guns[1].Heat = 0.8f; L.Guns[2].Heat = 0.4f;
		const FRobotTacticalEnemy E = Gate(L, ERobotObserve::Cues);
		TestTrue(TEXT("cues: a hot energy gun glows white and vents when locked"), E.Guns[0].Glow == 3 && E.Guns[0].bVent && E.Guns[0].bSmoke);
		TestTrue(TEXT("cues: a gun above 75% smokes, one below does not"), E.Guns[1].bSmoke && !E.Guns[2].bSmoke && E.Guns[2].Glow == 0);
		TestTrue(TEXT("cues: no heat numbers"), E.Guns[0].Heat < 0.f && E.CoreHeat < 0.f && !E.bPanel && E.Parts.IsEmpty());
		const FRobotTacticalEnemy P = Gate(L, ERobotObserve::Panel);
		TestTrue(TEXT("panel: heat numbers and the lock"), FMath::IsNearlyEqual(P.Guns[0].Heat, 0.9f) && P.Guns[0].bLocked && P.bPanel && P.Parts.Num() == 6);
		L.Guns[1].bLost = true;
		TestTrue(TEXT("a gun seen gone shows no heat and no smoke"), Gate(L, ERobotObserve::Panel).Guns[1].bLost && !Gate(L, ERobotObserve::Panel).Guns[1].bSmoke && Gate(L, ERobotObserve::Panel).Guns[1].Heat < 0.f);
	}

	// ---- the policy files reach nothing but the view (Tools/check_repository.py checks the same)
	const FString Dir = FPaths::GameSourceDir() / TEXT("RobotDuel");
	for (const FString& Rel : { FString(TEXT("Public/RobotTacticalPolicy.h")), FString(TEXT("Private/RobotTacticalPolicy.cpp")) })
	{
		FString Src;
		if (!FFileHelper::LoadFileToString(Src, *(Dir / Rel))) { AddError(FString::Printf(TEXT("cannot read %s"), *Rel)); continue; }
		TArray<FString> Lines;
		Src.ParseIntoArrayLines(Lines);
		for (const FString& Line : Lines)
		{
			const FString T = Line.TrimStart();
			if (!T.StartsWith(TEXT("#include"))) continue;
			TestTrue(*FString::Printf(TEXT("%s includes only CoreMinimal.h and RobotTacticalPolicy.h: %s"), *Rel, *T), T.Contains(TEXT("\"CoreMinimal.h\"")) || T.Contains(TEXT("\"RobotTacticalPolicy.h\"")));
		}
		const FString Code = RobotTacticalLabTest::CodeOnly(Src);
		for (const TCHAR* Name : { TEXT("ARobotPawn"), TEXT("ARobotAIController"), TEXT("ARobotDuelGameMode"), TEXT("URobotCombatSubsystem"), TEXT("URobotDuelDataSubsystem"),
			TEXT("FRobotDuelData"), TEXT("FRobotTacticalTruth"), TEXT("RobotPerception"), TEXT("UWorld"), TEXT("GetWorld"), TEXT("TActorIterator"), TEXT("UGameplayStatics"),
			TEXT("GEngine"), TEXT("GWorld"), TEXT("FindObject"), TEXT("PilotHp"), TEXT("Health01") })
			TestFalse(*FString::Printf(TEXT("%s does not name %s"), *Rel, Name), Code.Contains(Name, ESearchCase::CaseSensitive));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotTacticalPoliciesTest, "RobotDuel.Tactics.Policies", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotTacticalPoliciesTest::RunTest(const FString&)
{
	using namespace RobotTacticalLabTest;
	const FVector2D Cover(-7.5f, -20.5f), Peek(-3.5f, -20.5f);
	const TMap<FString, float> Corner = { { TEXT("coverX"), -7.5f }, { TEXT("coverZ"), -20.5f }, { TEXT("peekX"), -3.5f }, { TEXT("peekZ"), -20.5f } };
	for (const FString& Id : RobotTacticalPolicies::Ids())
		TestTrue(*FString::Printf(TEXT("policy %s can be made"), *Id), RobotTacticalPolicies::Make(Id, Corner).IsValid());
	TestFalse(TEXT("an unknown policy is not made"), RobotTacticalPolicies::Make(TEXT("teleport"), {}).IsValid());

	// peek: out when the main gun is ready, back once it has fired
	{
		TSharedPtr<IRobotTacticalPolicy> P = RobotTacticalPolicies::Make(TEXT("peek"), Corner);
		FRobotTacticalOrder O;
		FRobotTacticalView V = View(1.f, Cover);
		P->Think(V, O);
		TestTrue(TEXT("peek: in cover with the gun ready, it steps out"), O.MoveTo.IsSet() && O.MoveTo->Equals(Peek));
		V = View(1.5f, Peek); V.Enemy.bVisible = true; V.Self.Guns[0].bReady = false; V.Self.Guns[0].LastShot = 1.4f;
		O = FRobotTacticalOrder(); P->Think(V, O);
		V.Time = 1.8f; O = FRobotTacticalOrder(); P->Think(V, O);
		TestTrue(TEXT("peek: shortly after its shot it goes back"), O.MoveTo.IsSet() && O.MoveTo->Equals(Cover));
		TestTrue(TEXT("peek: notes count the peek and the shot"), P->Notes().Contains(TEXT("peeks=1 peek_shots=1")));
	}
	// peek timeTo = 1: timed to the biggest single round (the railgun), not the biggest pull (the rocket pod)
	{
		auto StepsOut = [&](float TimeTo)
		{
			TMap<FString, float> Params = Corner;
			Params.Add(TEXT("timeTo"), TimeTo);
			TSharedPtr<IRobotTacticalPolicy> P = RobotTacticalPolicies::Make(TEXT("peek"), Params);
			FRobotTacticalView V = View(1.f, Cover);
			V.Self.Guns[0].bReady = false; V.Self.Guns[0].Shot = 30.f;
			FRobotTacticalOwnGun& Rail = V.Self.Guns.AddDefaulted_GetRef();
			Rail.Id = TEXT("railgun"); Rail.Slot = TEXT("armL"); Rail.bReady = true; Rail.Alpha = 95.f; Rail.Shot = 95.f; Rail.Dps = 38.f;
			FRobotTacticalOrder O;
			P->Think(V, O);
			return O.MoveTo.IsSet() && O.MoveTo->Equals(Peek);
		};
		TestFalse(TEXT("peek timeTo=0: waits for the rocket pod"), StepsOut(0.f));
		TestTrue(TEXT("peek timeTo=1: steps out with the railgun ready"), StepsOut(1.f));
	}
	// push: at the enemy's start until it is seen, then at the enemy, stopping range metres short
	{
		TSharedPtr<IRobotTacticalPolicy> P = RobotTacticalPolicies::Make(TEXT("push"), { { TEXT("x"), -10.f }, { TEXT("z"), 11.5f }, { TEXT("range"), 12.f } });
		FRobotTacticalView V = View(0.5f, Cover);
		FRobotTacticalOrder O;
		P->Think(V, O);
		TestTrue(TEXT("push: unseen, it heads for where the enemy starts"), O.MoveTo.IsSet() && O.MoveTo->Equals(FVector2D(-10.f, 11.5f)) && FMath::IsNearlyEqual(O.Arrive, 12.f));
		V.Enemy.bVisible = true; V.Enemy.Pos = FVector2D(-6.f, 4.f); V.Enemy.Dist = 25.f;
		O = FRobotTacticalOrder(); P->Think(V, O);
		TestTrue(TEXT("push: in sight, it walks at the enemy"), O.MoveTo.IsSet() && O.MoveTo->Equals(FVector2D(-6.f, 4.f)) && !O.bHoldFire);
		V.Enemy.bVisible = false;
		O = FRobotTacticalOrder(); P->Think(V, O);
		TestTrue(TEXT("push: out of sight again, it goes where it last saw it"), O.MoveTo.IsSet() && O.MoveTo->Equals(FVector2D(-6.f, 4.f)));
	}
	// disarm: the main gun by damage per second in reach, through its arm; the core once it is gone
	{
		TSharedPtr<IRobotTacticalPolicy> P = RobotTacticalPolicies::Make(TEXT("disarm"), {});
		FRobotTacticalView V = View(0.5f, FVector2D(24.f, -18.f));
		V.Enemy = RobotTacticalSight::Gate(RailTruth(), ERobotObserve::Panel);
		FRobotTacticalOrder O;
		P->Think(V, O);
		TestTrue(TEXT("disarm: aims at the arm that carries the autocannon"), O.Zone == FName(TEXT("armR")));
		FRobotTacticalTruth Gone = RailTruth();
		Gone.Guns[1].bLost = true;
		V.Enemy = RobotTacticalSight::Gate(Gone, ERobotObserve::Panel);
		O = FRobotTacticalOrder(); P->Think(V, O);
		TestTrue(TEXT("disarm: then the core"), O.Zone == FName(TEXT("torso")));
		TSharedPtr<IRobotTacticalPolicy> G = RobotTacticalPolicies::Make(TEXT("disarm"), { { TEXT("aimAt"), 1.f } });
		V.Enemy = RobotTacticalSight::Gate(RailTruth(), ERobotObserve::Panel);
		O = FRobotTacticalOrder(); G->Think(V, O);
		TestTrue(TEXT("disarm aimAt=1: the gun itself"), O.Zone == FName(TEXT("w_armR")));
	}
	// core and anchor
	{
		FRobotTacticalOrder O;
		RobotTacticalPolicies::Make(TEXT("core"), {})->Think(View(0.f, FVector2D::ZeroVector), O);
		TestTrue(TEXT("core: the torso"), O.Zone == FName(TEXT("torso")));
		O = FRobotTacticalOrder();
		RobotTacticalPolicies::Make(TEXT("anchor"), { { TEXT("x"), -10.f }, { TEXT("z"), 11.5f }, { TEXT("wasteful"), 1.f } })->Think(View(0.f, FVector2D::ZeroVector), O);
		TestTrue(TEXT("anchor: holds its place and, wasteful, fires past the heat limit"), O.MoveTo.IsSet() && O.MoveTo->Equals(FVector2D(-10.f, 11.5f)) && O.bIgnoreHeatLimit);
	}
	// bait: shows itself until the enemy runs hot, then pushes (no more orders)
	{
		FRobotTacticalTruth Laser = RailTruth();
		for (FRobotTacticalTruthGun& G : Laser.Guns) { G.bEnergy = G.Slot != TEXT("shoulderR"); }
		auto Baits = [&](ERobotObserve Mode, float Heat, bool bOverheated, float Time)
		{
			TSharedPtr<IRobotTacticalPolicy> P = RobotTacticalPolicies::Make(TEXT("bait"), Corner);
			FRobotTacticalTruth T = Laser;
			T.CoreHeat = bOverheated ? 1.f : 0.3f; T.bOverheated = bOverheated;
			for (FRobotTacticalTruthGun& G : T.Guns) G.Heat = Heat;
			FRobotTacticalView V = View(Time, Cover);
			V.Enemy = RobotTacticalSight::Gate(T, Mode);
			FRobotTacticalOrder O;
			P->Think(V, O);
			return O.MoveTo.IsSet();
		};
		TestTrue(TEXT("bait: a cool enemy, it keeps to its baiting"), Baits(ERobotObserve::Panel, 0.2f, false, 2.f));
		TestFalse(TEXT("bait (panel): OVERHEAT on the panel, it pushes"), Baits(ERobotObserve::Panel, 0.2f, true, 2.f));
		TestTrue(TEXT("bait (cues): OVERHEAT is not on the robot itself, it keeps baiting"), Baits(ERobotObserve::Cues, 0.2f, true, 2.f));
		TestFalse(TEXT("bait (cues): guns smoking and glowing white, it pushes"), Baits(ERobotObserve::Cues, 0.95f, false, 2.f));
		TestFalse(TEXT("bait: after its time limit it pushes anyway"), Baits(ERobotObserve::Panel, 0.2f, false, 15.5f));
		// range > 0: the push walks at the enemy and fights it in the open
		TMap<FString, float> Ranged = Corner;
		Ranged.Add(TEXT("range"), 12.f);
		TSharedPtr<IRobotTacticalPolicy> P = RobotTacticalPolicies::Make(TEXT("bait"), Ranged);
		FRobotTacticalTruth Hot = Laser;
		Hot.CoreHeat = 1.f; Hot.bOverheated = true; Hot.bSees = true; Hot.Pos = FVector2D(-10.f, 11.5f);
		FRobotTacticalView V = View(2.f, Cover);
		V.Enemy = RobotTacticalSight::Gate(Hot, ERobotObserve::Panel);
		FRobotTacticalOrder O;
		P->Think(V, O);
		TestTrue(TEXT("bait range=12: OVERHEAT on the panel, it walks at the enemy"), O.MoveTo.IsSet() && O.MoveTo->Equals(FVector2D(-10.f, 11.5f)) && FMath::IsNearlyEqual(O.Arrive, 12.f));
		// shot at while it shows itself: back at once, or (flinch = 0) out the whole exposure; the notes keep the heat seen
		auto StaysOut = [&](float Flinch)
		{
			TMap<FString, float> Params = Corner;
			Params.Add(TEXT("flinch"), Flinch);
			TSharedPtr<IRobotTacticalPolicy> Bait = RobotTacticalPolicies::Make(TEXT("bait"), Params);
			FRobotTacticalOrder Step;
			Bait->Think(View(1.f, Cover), Step);
			FRobotTacticalTruth Warm = Laser;
			Warm.CoreHeat = 0.4f;
			for (FRobotTacticalTruthGun& G : Warm.Guns) G.Heat = 0.6f;
			FRobotTacticalView Shot = View(1.2f, Peek);
			Shot.Enemy = RobotTacticalSight::Gate(Warm, ERobotObserve::Panel);
			Shot.Self.UnderFireAge = 0.1f;
			Step = FRobotTacticalOrder();
			Bait->Think(Shot, Step);
			const bool bOut = Step.MoveTo.IsSet() && Step.MoveTo->Equals(Peek);
			const FString BaitNotes = Bait->Notes();
			TestTrue(*FString::Printf(TEXT("bait flinch=%.0f: notes carry the hottest gun and core seen (%s)"), Flinch, *BaitNotes), BaitNotes.Contains(TEXT("gun_heat_max=0.60 core_heat_max=0.40")));
			TestTrue(*FString::Printf(TEXT("bait flinch=%.0f: notes count the showings fire cut short (%s)"), Flinch, *BaitNotes), BaitNotes.Contains(Flinch > 0.5f ? TEXT("flinched=1") : TEXT("flinched=0")));
			return bOut;
		};
		TestFalse(TEXT("bait: shot at while out, it goes back"), StaysOut(1.f));
		TestTrue(TEXT("bait flinch=0: shot at while out, it stays out"), StaysOut(0.f));
	}
	// kneel: to its place, down once there; up for an enemy seen closer than rise, down again once it is further off
	{
		TSharedPtr<IRobotTacticalPolicy> P = RobotTacticalPolicies::Make(TEXT("kneel"), { { TEXT("x"), -10.5f }, { TEXT("z"), -20.5f }, { TEXT("rise"), 15.f } });
		FRobotTacticalView V = View(0.2f, FVector2D(-10.5f, -24.5f));
		FRobotTacticalOrder O;
		P->Think(V, O);
		TestTrue(TEXT("kneel: on the way to its place it walks and stays up"), O.MoveTo.IsSet() && O.MoveTo->Equals(FVector2D(-10.5f, -20.5f)) && O.Kneel.IsSet() && !*O.Kneel);
		V = View(1.5f, FVector2D(-10.5f, -20.8f));
		O = FRobotTacticalOrder(); P->Think(V, O);
		TestTrue(TEXT("kneel: at its place it goes down"), O.Kneel.IsSet() && *O.Kneel);
		V.Self.Kneel = 1.f; V.Enemy.bVisible = true; V.Enemy.Dist = 30.f;
		O = FRobotTacticalOrder(); P->Think(V, O);
		TestTrue(TEXT("kneel: an enemy far off keeps it down"), O.Kneel.IsSet() && *O.Kneel);
		V.Enemy.Dist = 12.f;
		O = FRobotTacticalOrder(); P->Think(V, O);
		TestTrue(TEXT("kneel: an enemy closer than rise gets it up"), O.Kneel.IsSet() && !*O.Kneel);
		V.Enemy.Dist = 16.f;
		O = FRobotTacticalOrder(); P->Think(V, O);
		TestTrue(TEXT("kneel: ... and it stays up until the enemy is well off again"), O.Kneel.IsSet() && !*O.Kneel);
		V.Enemy.Dist = 19.f;
		O = FRobotTacticalOrder(); P->Think(V, O);
		TestTrue(TEXT("kneel: then it goes down again"), O.Kneel.IsSet() && *O.Kneel);
		TestTrue(*FString::Printf(TEXT("kneel: notes count the time down and the rises (%s)"), *P->Notes()), P->Notes().Contains(TEXT("downs=1 rises=1")));
		FRobotTacticalOrder Stand;
		RobotTacticalPolicies::Make(TEXT("stand"), { { TEXT("x"), -10.5f }, { TEXT("z"), -20.5f } })->Think(V, Stand);
		TestFalse(TEXT("stand: never says anything about kneeling"), Stand.Kneel.IsSet());
	}
	// the same views give the same orders: a policy has nothing but its view and its own memory
	for (const FString& Id : RobotTacticalPolicies::Ids())
	{
		const TMap<FString, float> Place = { { TEXT("x"), 1.f }, { TEXT("z"), 2.f } };
		const TMap<FString, float>& Params = Id == TEXT("anchor") || Id == TEXT("stand") || Id == TEXT("kneel") ? Place : Corner;
		TSharedPtr<IRobotTacticalPolicy> A = RobotTacticalPolicies::Make(Id, Params);
		TSharedPtr<IRobotTacticalPolicy> B = RobotTacticalPolicies::Make(Id, Params);
		bool bSame = true;
		for (int32 K = 0; K < 60; ++K)
		{
			FRobotTacticalView V = View(K * 0.1f, FMath::Lerp(Cover, Peek, (K % 20) / 19.f));
			FRobotTacticalTruth T = RailTruth();
			T.bSees = (K / 7) % 2 == 1; T.LastShotAge = (K % 9) * 0.2f;
			for (FRobotTacticalTruthGun& G : T.Guns) G.Heat = (K % 13) / 12.f;
			V.Enemy = RobotTacticalSight::Gate(T, K % 2 ? ERobotObserve::Cues : ERobotObserve::Panel);
			V.Self.Guns[0].bReady = K % 5 != 0;
			V.Self.Guns[0].LastShot = K > 10 ? (K - 3) * 0.1f : -1.f;
			FRobotTacticalOrder Oa, Ob;
			A->Think(V, Oa);
			B->Think(V, Ob);
			bSame &= Describe(Oa) == Describe(Ob);
		}
		TestTrue(*FString::Printf(TEXT("policy %s: two copies fed the same views agree"), *Id), bSame && A->Notes() == B->Notes());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotTacticalKnobsTest, "RobotDuel.Tactics.Knobs", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotTacticalKnobsTest::RunTest(const FString&)
{
	using namespace RobotTacticalLabTest;
	FRobotDuelData D;
	if (!LoadGame(*this, D)) return false;
	FString Error;
	double V = 0.;
	TestTrue(TEXT("a number inside a map entry and a struct: chassis.brawler.hp.arm"), FRobotTacticalLab::GetKnob(D, TEXT("chassis.brawler.hp.arm"), V, Error) && FMath::IsNearlyEqual(V, double(D.Chassis[TEXT("brawler")].Hp.Arm)));
	const float Arm = D.Chassis[TEXT("brawler")].Hp.Arm;
	TestTrue(TEXT("set it"), FRobotTacticalLab::SetKnob(D, TEXT("chassis.brawler.hp.arm"), 60., Error) && FMath::IsNearlyEqual(D.Chassis[TEXT("brawler")].Hp.Arm, 60.f));
	TestTrue(TEXT("put it back"), FRobotTacticalLab::SetKnob(D, TEXT("chassis.brawler.hp.arm"), Arm, Error) && D.Chassis[TEXT("brawler")].Hp.Arm == Arm);
	const float Cap = D.Weapons[TEXT("laser")].LocalHeatCapacity;
	TestTrue(TEXT("weapons.laser.localHeatCapacity, case as in the JSON"), FRobotTacticalLab::SetKnob(D, TEXT("weapons.laser.localHeatCapacity"), 78., Error) && FMath::IsNearlyEqual(D.Weapons[TEXT("laser")].LocalHeatCapacity, 78.f));
	FRobotTacticalLab::SetKnob(D, TEXT("weapons.laser.localHeatCapacity"), Cap, Error);
	const float Crit = D.Rules.CritChance;
	TestTrue(TEXT("rules.critChance"), FRobotTacticalLab::SetKnob(D, TEXT("rules.critChance"), 0., Error) && D.Rules.CritChance == 0.f && FRobotTacticalLab::SetKnob(D, TEXT("rules.critChance"), Crit, Error) && D.Rules.CritChance == Crit);
	TestFalse(TEXT("an unknown map key is refused"), FRobotTacticalLab::GetKnob(D, TEXT("weapons.no_such_gun.damage"), V, Error));
	TestFalse(TEXT("a group is not a number"), FRobotTacticalLab::GetKnob(D, TEXT("rules"), V, Error));
	TestFalse(TEXT("nothing below a number"), FRobotTacticalLab::GetKnob(D, TEXT("rules.critChance.x"), V, Error));
	TestFalse(TEXT("a text field is not a knob"), FRobotTacticalLab::GetKnob(D, TEXT("weapons.laser.name"), V, Error));
	FString Who, Param;
	TestTrue(TEXT("policy knobs: a., b. and enemy."), FRobotTacticalLab::SplitPolicyKnob(TEXT("a.exposure"), Who, Param) && Who == TEXT("a") && Param == TEXT("exposure") && FRobotTacticalLab::SplitPolicyKnob(TEXT("enemy.leash"), Who, Param));
	TestFalse(TEXT("a data path is not a policy knob"), FRobotTacticalLab::SplitPolicyKnob(TEXT("weapons.laser.localHeatCapacity"), Who, Param));

	// the derived pulse-laser heat store the TC04 sweep is centred on (RobotWeaponThermal.cpp)
	const FWeaponDef& Laser = D.Weapons[TEXT("laser")];
	const float Derived = Laser.LocalHeatCapacity > 0.f ? Laser.LocalHeatCapacity : FMath::Max(24.f, FMath::Max(1.f, Laser.Heat * Laser.FireRate) * 2.5f);
	FTacticalStandDef S;
	if (LoadStand(*this, S))
		if (const FTacticalStandScenario* Tc04 = FRobotTacticalLab::FindScenario(S, TEXT("TC04")))
			TestTrue(*FString::Printf(TEXT("the TC04 sweep includes the laser's own heat store (%.0f)"), Derived), Tc04->Sweeps.Num() > 0 && Tc04->Sweeps[0].Values.ContainsByPredicate([&](float X) { return FMath::IsNearlyEqual(X, Derived, 0.5f); }));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotTacticalLaunchTest, "RobotDuel.Tactics.Launch", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotTacticalLaunchTest::RunTest(const FString&)
{
	using namespace RobotTacticalLabTest;
	FString Error;

	// set=: knob:value pairs joined by +, a value a number or a factor
	TArray<FRobotTacticalSet> Sets;
	TestTrue(TEXT("set= reads a data knob, a policy knob and a factor"), FRobotTacticalLab::ParseSets(TEXT("reactors.standard.cooling:22+a.exposure:1.2+weapons.laser.damage:x1.1"), Sets, Error));
	if (TestEqual(TEXT("three values"), Sets.Num(), 3))
	{
		TestTrue(TEXT("cooling 22"), Sets[0].Knob == TEXT("reactors.standard.cooling") && Sets[0].Value == 22. && !Sets[0].bScale);
		TestTrue(TEXT("exposure 1.2"), Sets[1].Knob == TEXT("a.exposure") && FMath::IsNearlyEqual(Sets[1].Value, 1.2));
		TestTrue(TEXT("laser damage times 1.1"), Sets[2].bScale && FMath::IsNearlyEqual(Sets[2].Value, 1.1) && Sets[2].ValueText() == TEXT("x1.1"));
		TestTrue(TEXT("a factor works on the value the knob holds"), FMath::IsNearlyEqual(FRobotTacticalLab::Resolve(Sets[2], 20.), 22.) && FRobotTacticalLab::Resolve(Sets[0], 28.) == 22.);
	}
	TestTrue(TEXT("negative values"), FRobotTacticalLab::ParseSets(TEXT("b.x:-4.5"), Sets, Error) && Sets.Num() == 1 && Sets[0].Value == -4.5);
	TestFalse(TEXT("a knob without a value is refused"), FRobotTacticalLab::ParseSets(TEXT("reactors.standard.cooling"), Sets, Error));
	TestFalse(TEXT("an empty value is refused"), FRobotTacticalLab::ParseSets(TEXT("a.exposure:"), Sets, Error));
	TestFalse(TEXT("a value that is not a number is refused"), FRobotTacticalLab::ParseSets(TEXT("a.exposure:long"), Sets, Error));
	TestFalse(TEXT("a knob given twice is refused"), FRobotTacticalLab::ParseSets(TEXT("a.exposure:1+A.Exposure:2"), Sets, Error));

	// vary=: one axis per knob, values by / or as a range lo..hi@n; the grid is every combination
	TArray<TArray<FRobotTacticalSet>> Axes;
	TestTrue(TEXT("vary= reads a list and a range"), FRobotTacticalLab::ParseGrid(TEXT("reactors.standard.cooling:28/22/18+a.exposure:1..2@3"), Axes, Error));
	if (TestEqual(TEXT("two axes"), Axes.Num(), 2) && TestEqual(TEXT("three values on each"), Axes[0].Num() + Axes[1].Num(), 6))
	{
		TestTrue(TEXT("the list in the order given"), Axes[0][0].Value == 28. && Axes[0][2].Value == 18.);
		TestTrue(TEXT("the range evenly from lo to hi, both included"), Axes[1][0].Value == 1. && FMath::IsNearlyEqual(Axes[1][1].Value, 1.5) && Axes[1][2].Value == 2.);
		const TArray<TArray<FRobotTacticalSet>> Grid = FRobotTacticalLab::GridPoints(Axes);
		if (TestEqual(TEXT("3 x 3 points"), Grid.Num(), 9))
		{
			TestTrue(TEXT("each point sets both knobs"), Grid[4].Num() == 2 && Grid[4][0].Knob == TEXT("reactors.standard.cooling") && Grid[4][1].Knob == TEXT("a.exposure"));
			TestTrue(TEXT("the last axis turns fastest"), Grid[0][0].Value == 28. && Grid[0][1].Value == 1. && FMath::IsNearlyEqual(Grid[1][1].Value, 1.5) && Grid[3][0].Value == 22. && Grid[8][0].Value == 18. && Grid[8][1].Value == 2.);
		}
	}
	TestTrue(TEXT("a factor range"), FRobotTacticalLab::ParseGrid(TEXT("legs.walker.speed:x0.8..x1.2@5"), Axes, Error) && Axes.Num() == 1 && Axes[0].Num() == 5 && Axes[0][0].bScale && Axes[0][4].bScale && FMath::IsNearlyEqual(Axes[0][2].Value, 1.));
	TestTrue(TEXT("lists and ranges mix"), FRobotTacticalLab::ParseGrid(TEXT("rules.overheatResume:0/0.2..0.6@3"), Axes, Error) && Axes.Num() == 1 && Axes[0].Num() == 4);
	TestFalse(TEXT("a range needs @n"), FRobotTacticalLab::ParseGrid(TEXT("a.exposure:1..2"), Axes, Error));
	TestFalse(TEXT("a range needs at least two values"), FRobotTacticalLab::ParseGrid(TEXT("a.exposure:1..2@1"), Axes, Error));
	TestFalse(TEXT("a range is numbers or factors at both ends"), FRobotTacticalLab::ParseGrid(TEXT("legs.walker.speed:x0.8..1.2@3"), Axes, Error));
	TestFalse(TEXT("an axis given twice is refused"), FRobotTacticalLab::ParseGrid(TEXT("a.exposure:1/2+a.exposure:3"), Axes, Error));
	TestFalse(*FString::Printf(TEXT("a grid of more than %d points is refused"), FRobotTacticalLab::MaxGridPoints), FRobotTacticalLab::ParseGrid(TEXT("a.exposure:1..2@64+a.rest:0..1@64"), Axes, Error));
	TestEqual(TEXT("no axes, no points"), FRobotTacticalLab::GridPoints(TArray<TArray<FRobotTacticalSet>>()).Num(), 0);

	// launch values are checked against the stand and the data before a run starts
	FRobotDuelData D;
	FTacticalStandDef S;
	if (!LoadGame(*this, D) || !LoadStand(*this, S)) return false;
	const FTacticalStandScenario* Tc01 = FRobotTacticalLab::FindScenario(S, TEXT("TC01"));
	const FTacticalStandScenario* Tl01 = FRobotTacticalLab::FindScenario(S, TEXT("TL01"));
	if (!TestNotNull(TEXT("TC01"), Tc01) || !TestNotNull(TEXT("TL01"), Tl01)) return false;
	const TArray<int32> OnTc01 = { int32(Tc01 - S.Scenarios.GetData()) }, OnTl01 = { int32(Tl01 - S.Scenarios.GetData()) };
	auto Checks = [&](const TCHAR* Spec, const TArray<int32>& On)
	{
		TArray<FRobotTacticalSet> Given;
		FString Why;
		return FRobotTacticalLab::ParseSets(Spec, Given, Why) && FRobotTacticalLab::CheckSets(S, On, Given, D).IsEmpty();
	};
	TestTrue(TEXT("data knobs, the shared AI rules, the movement rules and a console variable check"), Checks(TEXT("reactors.standard.cooling:22+aiRules.rushReach:30+rules.movement.reverse:0.7+ai.normal.peekReaction:x0.5+cvar.rd.MovementPercent:100"), OnTc01));
	TestTrue(TEXT("a policy parameter TC01's peek reads checks"), Checks(TEXT("a.exposure:1"), OnTc01));
	TestFalse(TEXT("a data path that does not resolve is refused"), Checks(TEXT("reactors.no_such.cooling:22"), OnTc01));
	TestFalse(TEXT("a console variable the game does not have is refused"), Checks(TEXT("cvar.rd.NoSuchVariable:1"), OnTc01));
	TestFalse(TEXT("a parameter the policy does not read is refused"), Checks(TEXT("a.no_such_param:1"), OnTc01));
	TestFalse(TEXT("a factor on a policy knob is refused"), Checks(TEXT("a.exposure:x1.2"), OnTc01));
	TestFalse(TEXT("b. in a ladder is refused"), Checks(TEXT("b.exposure:1"), OnTl01));
	// Assaults use the same launch grid while retaining their defence and attack policies.
	const FTacticalStandScenario* Ta01 = FRobotTacticalLab::FindScenario(S, TEXT("TA01"));
	if (TestNotNull(TEXT("TA01 is available to the configurator"), Ta01))
	{
		const TArray<int32> OnAssault = { int32(Ta01 - S.Scenarios.GetData()) };
		TestTrue(TEXT("assault launch values reach the defence's leash and the attack's rush"), Checks(TEXT("a.leash:2+enemy.rush:1"), OnAssault));
		TestFalse(TEXT("an assault has no B policy to configure"), Checks(TEXT("b.leash:2"), OnAssault));
		TestFalse(TEXT("an assault's posts are the stand's, not a launch value"), Checks(TEXT("a.x:0"), OnAssault));
		TestFalse(TEXT("an assault's objective is the stand's, not a launch value"), Checks(TEXT("enemy.r:9"), OnAssault));
		TArray<TArray<FRobotTacticalSet>> AssaultAxes;
		if (TestTrue(TEXT("an assault can vary both team policies"), FRobotTacticalLab::ParseGrid(TEXT("a.leash:1.5/5+enemy.rush:0/1"), AssaultAxes, Error)))
		{
			const TArray<TArray<FRobotTacticalSet>> AssaultGrid = FRobotTacticalLab::GridPoints(AssaultAxes);
			TestEqual(TEXT("both leash values with both rush values"), AssaultGrid.Num(), 4);
			for (const TArray<FRobotTacticalSet>& Point : AssaultGrid)
				TestTrue(TEXT("every assault grid point checks against its policies and game data"), FRobotTacticalLab::CheckSets(S, OnAssault, Point, D).IsEmpty());
		}
	}
	FTacticalStandDef WithCVar = S;
	WithCVar.Overrides.Add(TEXT("cvar.rd.MovementPercent"), 100.f);
	TestTrue(TEXT("the stand file's overrides may set a console variable"), FRobotTacticalLab::Validate(WithCVar, D).IsEmpty());
	FString Name;
	TestTrue(TEXT("cvar.<name> is a console variable"), FRobotTacticalLab::SplitCVarKnob(TEXT("cvar.rd.AI.Cover"), Name) && Name == TEXT("rd.AI.Cover"));
	TestFalse(TEXT("a data path is not"), FRobotTacticalLab::SplitCVarKnob(TEXT("reactors.standard.cooling"), Name));

	// every knob the list names resolves, and holds what the data holds
	TArray<TPair<FString, double>> Knobs;
	FRobotTacticalLab::ListKnobs(D, Knobs);
	TestTrue(TEXT("the list has the game data's numbers"), Knobs.Num() > 500);
	auto Listed = [&](const TCHAR* Path, double Want)
	{
		const TPair<FString, double>* K = Knobs.FindByPredicate([&](const TPair<FString, double>& P) { return P.Key.Equals(Path, ESearchCase::IgnoreCase); });
		return K && FMath::IsNearlyEqual(K->Value, Want, 1.e-4);
	};
	TestTrue(TEXT("reactors.standard.cooling is listed with its value"), Listed(TEXT("reactors.standard.cooling"), D.Reactors[TEXT("standard")].Cooling));
	TestTrue(TEXT("ai.normal.peekReaction is listed"), Listed(TEXT("ai.normal.peekReaction"), D.Ai[TEXT("normal")].PeekReaction));
	TestTrue(TEXT("aiRules.rushReach is listed"), Listed(TEXT("aiRules.rushReach"), D.AiRules.RushReach));
	TestTrue(TEXT("rules.movement.brake is listed"), Listed(TEXT("rules.movement.brake"), D.Rules.Movement.Brake));
	TestFalse(TEXT("the transient movement pace is not a knob"), Knobs.ContainsByPredicate([](const TPair<FString, double>& P) { return P.Key.Contains(TEXT("movementPace")); }));
	int32 Unresolved = 0;
	for (const TPair<FString, double>& K : Knobs) { double V = 0.; if (!FRobotTacticalLab::GetKnob(D, K.Key, V, Error)) ++Unresolved; }
	TestEqual(TEXT("every listed knob resolves"), Unresolved, 0);

	// the AI and movement constants came out of the code with the values it had: the data holds them, every one
	const FAIRulesDef CodeAi;
	int32 AiFields = 0;
	for (TFieldIterator<FFloatProperty> It(FAIRulesDef::StaticStruct()); It; ++It, ++AiFields)
		TestEqual(*FString::Printf(TEXT("aiRules.%s is the value the code had"), *It->GetName()), It->GetPropertyValue_InContainer(&D.AiRules), It->GetPropertyValue_InContainer(&CodeAi));
	const FMovementRules CodeMove;
	int32 MoveFields = 0;
	for (TFieldIterator<FFloatProperty> It(FMovementRules::StaticStruct()); It; ++It, ++MoveFields)
		TestEqual(*FString::Printf(TEXT("rules.movement.%s is the value the code had"), *It->GetName()), It->GetPropertyValue_InContainer(&D.Rules.Movement), It->GetPropertyValue_InContainer(&CodeMove));
	FString Json;
	TSharedPtr<FJsonObject> Root;
	const bool bRead = FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json")));
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
	if (bRead && FJsonSerializer::Deserialize(Reader, Root) && Root.IsValid())
	{
		const TSharedPtr<FJsonObject>* Ai = nullptr;
		const TSharedPtr<FJsonObject>* Rules = nullptr;
		const TSharedPtr<FJsonObject>* MoveJson = nullptr;
		TestTrue(TEXT("RobotDuelData.json writes every aiRules value"), Root->TryGetObjectField(TEXT("aiRules"), Ai) && Ai && (*Ai)->Values.Num() == AiFields);
		TestTrue(TEXT("RobotDuelData.json writes every rules.movement value"), Root->TryGetObjectField(TEXT("rules"), Rules) && Rules && (*Rules)->TryGetObjectField(TEXT("movement"), MoveJson) && MoveJson && (*MoveJson)->Values.Num() == MoveFields);
	}
	else AddError(TEXT("RobotDuelData.json does not read as JSON"));
	return true;
}
#endif
