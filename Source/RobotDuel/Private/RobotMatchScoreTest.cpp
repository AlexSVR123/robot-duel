#include "RobotMatchScore.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotDuelTypes.h"
#include "RobotDuelData.h"
#include "RobotMatchStats.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include <limits>

namespace
{
	FMatchScoreRules FixedScore()
	{
		FMatchScoreRules R;
		R.PerDamage = 0.1f; R.PerKill = 50.f; R.PerAssist = 20.f; R.PerPart = 10.f; R.PerCapture = 40.f;
		R.PerPointSecond = 0.5f; R.PerContestSecond = 1.f; R.PerLoot = 10.f; R.PerDeath = -15.f;
		R.AssistShare = 0.1f; R.AssistWindow = 15.f; R.CombatWindow = 5.f; R.PerActivity = 100.f;
		R.Activity = FMatchActivityWeights(); // kill participation 3, damage share 2, distance 1, pursuit 1, time up 2, combat 1, points 1.5 + 1.5, salvage 1
		return R;
	}

	FMatchAwardRules FixedAwards()
	{
		FMatchAwardRules A;
		A.MinPilots = 4; A.MaxShown = 4; A.ImmortalShare = 0.5f;
		A.TierRatios = { 1.5f, 2.f, 3.f };
		A.AssassinMinKills = 3; A.SurgeonMinParts = 5;
		A.GuardianSeconds = { 120.f, 240.f, 360.f };
		A.ConquerorMinCaptures = 3; A.WingmanMinAssists = 3; A.MarksmanMinShots = 40; A.MarksmanMinAccuracy = 0.5f;
		A.Streaks = { 3, 5, 7 }; A.Chains = { 2, 3, 4 };
		return A;
	}

	FRobotScoreLine Line(int32 Team, float Damage, int32 Kills, int32 Assists, int32 Deaths, int32 Parts = 0, int32 Captures = 0, float Point = 0.f, float Contest = 0.f)
	{
		FRobotScoreLine L;
		L.Team = Team; L.Damage = Damage; L.Kills = Kills; L.Assists = Assists; L.Deaths = Deaths; L.Parts = Parts;
		L.Captures = Captures; L.PointTime = Point; L.ContestTime = Contest;
		return L;
	}

	const FRobotAwardWon* Find(const TArray<FRobotAwardWon>& Awards, ERobotMatchAward Kind)
	{
		return Awards.FindByPredicate([Kind](const FRobotAwardWon& W) { return W.Kind == Kind; });
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotMatchScoreTest, "RobotDuel.MatchScore.Score", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotMatchScoreTest::RunTest(const FString&)
{
	const FMatchScoreRules R = FixedScore();
	const FRobotScoreMode Sector{ true, true }, Arena{ false, false };

	// the mock-up's top row: 4870 damage, 5 kills, 1 assist, 2 deaths, 7 parts, 2 captures, 3:10 on points (0:40 contested)
	const FRobotScoreLine Ace = Line(0, 4870.f, 5, 1, 2, 7, 2, 190.f, 40.f);
	TArray<FRobotScoreTerm> Terms;
	TestEqual(TEXT("every term adds up"), FMath::RoundToInt(FRobotMatchScore::Score(R, Ace, Sector, 0.f, &Terms)), 487 + 250 + 20 + 70 + 80 + (75 + 40) - 30);
	float Sum = 0.f; for (const FRobotScoreTerm& T : Terms) Sum += T.Points;
	TestEqual(TEXT("the tooltip's terms are the score"), FMath::RoundToInt(Sum), 992);
	TestTrue(TEXT("a death costs points only where robots come back"), FRobotMatchScore::Score(R, Ace, Arena) > FRobotMatchScore::Score(R, Ace, Sector));
	TestEqual(TEXT("contested time counts more than a quiet point"), FRobotMatchScore::Score(R, Line(0, 0.f, 0, 0, 0, 0, 0, 100.f, 100.f), Sector), 100.f);
	TestEqual(TEXT("a quiet point"), FRobotMatchScore::Score(R, Line(0, 0.f, 0, 0, 0, 0, 0, 100.f, 0.f), Sector), 50.f);
	TestEqual(TEXT("the score never goes below zero"), FRobotMatchScore::Score(R, Line(0, 0.f, 0, 0, 9), Sector), 0.f);
	TestEqual(TEXT("bad damage counts as none"), FRobotMatchScore::Score(R, Line(0, std::numeric_limits<float>::quiet_NaN(), 0, 0, 0), Arena), 0.f);
	FRobotScoreLine Collector = Line(0, 0.f, 0, 0, 0);
	Collector.Loot = 12;
	TestEqual(TEXT("salvage picked up scores in salvage war"), FRobotMatchScore::Score(R, Collector, FRobotScoreMode{ true, false, true }), 120.f);
	TestEqual(TEXT("and nowhere else"), FRobotMatchScore::Score(R, Collector, Sector), 0.f);

	const FRobotScoreLine Idle = Line(0, 0.f, 0, 0, 0);
	TestEqual(TEXT("half the match's activity is worth half the activity points"), FRobotMatchScore::Score(R, Idle, Arena, 0.5f), 50.f);
	TestEqual(TEXT("activity never pays more than its full points"), FRobotMatchScore::Score(R, Idle, Arena, 3.f), 100.f);
	TestEqual(TEXT("bad activity counts as none"), FRobotMatchScore::Score(R, Idle, Arena, std::numeric_limits<float>::quiet_NaN()), 0.f);
	TArray<FRobotScoreTerm> Active;
	FRobotMatchScore::Score(R, Ace, Sector, 0.25f, &Active);
	TestTrue(TEXT("activity is a term of its own in the tooltip"), Active.ContainsByPredicate([](const FRobotScoreTerm& T) { return FCString::Strcmp(T.Label, TEXT("Activity")) == 0 && FMath::IsNearlyEqual(T.Points, 25.f); }));

	FRobotScoreLine Busy; Busy.AliveTime = 200.f; Busy.CombatTime = 150.f;
	TestEqual(TEXT("combat share is time in combat over time up"), FRobotMatchScore::CombatShare(Busy), 0.75f);
	TestEqual(TEXT("no time up, no combat share"), FRobotMatchScore::CombatShare(FRobotScoreLine()), 0.f);

	// issue #172: the team line counts what decides the mode, never the sum of the pilots' scores
	TestTrue(TEXT("sector control: the team line shows reserves"), FRobotMatchScore::TeamFigure(Sector) == ERobotTeamFigure::Reserves);
	TestTrue(TEXT("salvage war: the team line shows kills"), FRobotMatchScore::TeamFigure(FRobotScoreMode{ true, false, true }) == ERobotTeamFigure::Kills);
	TestTrue(TEXT("an elimination: the team line shows robots standing"), FRobotMatchScore::TeamFigure(Arena) == ERobotTeamFigure::Standing);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotMatchActivityTest, "RobotDuel.MatchScore.Activity", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotMatchActivityTest::RunTest(const FString&)
{
	const FMatchScoreRules R = FixedScore();
	const FRobotScoreMode Arena{ false, false, false }, Sector{ true, true, false }, Salvage{ true, false, true };
	// two pilots of one team: the first leads every part, the second has half of each
	FRobotScoreLine Lead = Line(0, 600.f, 2, 0, 0), Half = Line(0, 300.f, 0, 1, 0);
	Lead.Distance = 1000.f; Half.Distance = 500.f;
	Lead.PursuitTime = 60.f; Half.PursuitTime = 30.f;
	Lead.AliveTime = 200.f; Half.AliveTime = 100.f;
	Lead.CombatTime = 100.f; Half.CombatTime = 25.f;
	TArray<TArray<FRobotActivityPart>> Parts;
	TArray<float> Act = FRobotMatchScore::Activities(R, { Lead, Half }, Arena, &Parts);
	TestTrue(TEXT("the leader of every part has full activity"), Act.Num() == 2 && FMath::IsNearlyEqual(Act[0], 1.f, 0.001f));
	TestTrue(TEXT("half of every part is half the activity"), Act.Num() == 2 && FMath::IsNearlyEqual(Act[1], 0.5f, 0.001f));
	TestTrue(TEXT("six parts in the arena, each against the best"), Parts.Num() == 2 && Parts[1].Num() == 6 && Parts[1].ContainsByPredicate([](const FRobotActivityPart& P) { return FCString::Strcmp(P.Label, TEXT("Distance covered")) == 0 && FMath::IsNearlyEqual(P.Of, 0.5f, 0.001f); }));
	TestTrue(TEXT("a part nobody did is left out instead of counting as zero"), FMath::IsNearlyEqual(FRobotMatchScore::Activities(R, { Lead, Half }, Sector)[1], 0.5f, 0.001f));

	// time near the points counts only where there are points
	Half.NearPointTime = 100.f;
	Act = FRobotMatchScore::Activities(R, { Lead, Half }, Sector);
	TestTrue(TEXT("near the points: 10 of 11.5 weight for the leader, 6.5 for the pilot on the point"), FMath::IsNearlyEqual(Act[0], 10.f / 11.5f, 0.001f) && FMath::IsNearlyEqual(Act[1], 6.5f / 11.5f, 0.001f));
	TestTrue(TEXT("no points, no point parts"), FMath::IsNearlyEqual(FRobotMatchScore::Activities(R, { Lead, Half }, Arena)[1], 0.5f, 0.001f));
	Half.Loot = 4;
	TestTrue(TEXT("salvage counts only in salvage war"), FMath::IsNearlyEqual(FRobotMatchScore::Activities(R, { Lead, Half }, Salvage)[1], 6.f / 11.f, 0.001f)
		&& FMath::IsNearlyEqual(FRobotMatchScore::Activities(R, { Lead, Half }, Arena)[1], 0.5f, 0.001f));

	// kill participation and damage share are within the pilot's own team
	const TArray<float> Teams = FRobotMatchScore::Activities(R, { Line(0, 100.f, 1, 0, 0), Line(1, 900.f, 3, 0, 0) }, Arena);
	TestTrue(TEXT("a pilot who made all of a small team's kills and damage is as active as one who made all of a big one's"), FMath::IsNearlyEqual(Teams[0], Teams[1], 0.001f));
	TestTrue(TEXT("nothing done, no activity"), FRobotMatchScore::Activities(R, { FRobotScoreLine(), FRobotScoreLine() }, Arena) == TArray<float>{ 0.f, 0.f });
	TestTrue(TEXT("bad numbers count as none"), FMath::IsNearlyEqual(FRobotMatchScore::Activities(R, { Line(0, std::numeric_limits<float>::quiet_NaN(), 0, 0, 0), Line(0, 100.f, 0, 0, 0) }, Arena)[0], 0.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotMatchRankTest, "RobotDuel.MatchScore.Rank", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotMatchRankTest::RunTest(const FString&)
{
	const FMatchScoreRules R = FixedScore();
	const FMatchAwardRules A = FixedAwards();
	const FRobotScoreMode Sector{ true, true };
	// the mock-up's match: blue 0, 1, 5 and red 2, 3, 4
	TArray<FRobotScoreLine> L = {
		Line(0, 4870.f, 5, 1, 2, 7, 2, 190.f, 40.f),
		Line(0, 2950.f, 2, 4, 0, 3, 3, 262.f, 90.f),
		Line(1, 4310.f, 4, 0, 3, 6, 1, 65.f, 30.f),
		Line(1, 2640.f, 2, 2, 3, 4, 0, 40.f, 20.f),
		Line(1, 1500.f, 0, 2, 2, 1, 2, 150.f, 20.f),
		Line(0, 1900.f, 1, 1, 4, 2, 1, 70.f, 10.f) };
	const TArray<FRobotScoreRow> Rows = FRobotMatchScore::Rank(R, A, L, Sector);
	TestEqual(TEXT("one row per pilot"), Rows.Num(), 6);
	TArray<int32> Order; for (const FRobotScoreRow& Row : Rows) Order.Add(Row.Source);
	TestTrue(TEXT("sorted by score across both teams"), Order == TArray<int32>{ 0, 1, 2, 3, 4, 5 });
	for (int32 I = 0; I < Rows.Num(); ++I) TestEqual(TEXT("places count from one"), Rows[I].Place, I + 1);
	float Share[2] = { 0.f, 0.f };
	for (const FRobotScoreRow& Row : Rows) Share[L[Row.Source].Team] += Row.Share;
	TestTrue(TEXT("each team's shares make the whole team"), FMath::IsNearlyEqual(Share[0], 1.f, 0.001f) && FMath::IsNearlyEqual(Share[1], 1.f, 0.001f));
	TestEqual(TEXT("the top pilot's share of blue"), FMath::RoundToInt(Rows[0].Share * 100.f), 47);

	// awards of the mock-up
	TestNotNull(TEXT("MVP for the first place"), Find(Rows[0].Awards, ERobotMatchAward::MVP));
	TestTrue(TEXT("MVP leads the row"), Rows[0].Awards.Num() > 0 && Rows[0].Awards[0].Kind == ERobotMatchAward::MVP);
	const FRobotAwardWon* Assassin = Find(Rows[0].Awards, ERobotMatchAward::Assassin);
	TestTrue(TEXT("5 kills against an average of 2.3 is Assassin II"), Assassin && Assassin->Tier == 2);
	const FRobotAwardWon* Wrecker = Find(Rows[0].Awards, ERobotMatchAward::Wrecker);
	TestTrue(TEXT("4870 damage against an average of 3028 is Wrecker I"), Wrecker && Wrecker->Tier == 1);
	TestNotNull(TEXT("the most parts, at least five: Surgeon"), Find(Rows[0].Awards, ERobotMatchAward::Surgeon));
	TestNotNull(TEXT("no death and a fair score: Immortal"), Find(Rows[1].Awards, ERobotMatchAward::Immortal));
	const FRobotAwardWon* Guardian = Find(Rows[1].Awards, ERobotMatchAward::Guardian);
	TestTrue(TEXT("4:22 on points is Guardian II"), Guardian && Guardian->Tier == 2);
	TestNotNull(TEXT("the most assists: Wingman"), Find(Rows[1].Awards, ERobotMatchAward::Wingman));
	TestNotNull(TEXT("the most captures: Conqueror"), Find(Rows[1].Awards, ERobotMatchAward::Conqueror));
	TestNull(TEXT("no Immortal after a death"), Find(Rows[2].Awards, ERobotMatchAward::Immortal));
	TestEqual(TEXT("last place has no award"), Rows[5].Awards.Num(), 0);
	for (const FRobotScoreRow& Row : Rows)
		for (int32 I = 1; I < Row.Awards.Num(); ++I) TestTrue(TEXT("most prestigious first"), FRobotMatchScore::Prestige(Row.Awards[I - 1]) >= FRobotMatchScore::Prestige(Row.Awards[I]));

	// points awards need control points
	const TArray<FRobotScoreRow> NoPoints = FRobotMatchScore::Rank(R, A, L, FRobotScoreMode{ true, false });
	for (const FRobotScoreRow& Row : NoPoints) TestTrue(TEXT("no Guardian or Conqueror without control points"), !Find(Row.Awards, ERobotMatchAward::Guardian) && !Find(Row.Awards, ERobotMatchAward::Conqueror));

	// a duel: no MVP, Immortal or "most of the match" awards, but streaks still count
	TArray<FRobotScoreLine> Duel = { Line(0, 3000.f, 4, 0, 0, 6), Line(1, 500.f, 0, 0, 4) };
	Duel[0].BestStreak = 4; Duel[0].BestChain = 2; Duel[0].bFirstKill = true;
	const TArray<FRobotScoreRow> DuelRows = FRobotMatchScore::Rank(R, A, Duel, FRobotScoreMode{ true, false });
	const TArray<FRobotAwardWon>& Win = DuelRows[0].Awards;
	TestTrue(TEXT("a duel has no MVP, Immortal, Assassin, Wrecker, Surgeon or First strike"), !Find(Win, ERobotMatchAward::MVP) && !Find(Win, ERobotMatchAward::Immortal)
		&& !Find(Win, ERobotMatchAward::Assassin) && !Find(Win, ERobotMatchAward::Wrecker) && !Find(Win, ERobotMatchAward::Surgeon) && !Find(Win, ERobotMatchAward::FirstStrike));
	const FRobotAwardWon* Streak = Find(Win, ERobotMatchAward::Streak);
	TestTrue(TEXT("4 in a row without dying is Heavy metal"), Streak && Streak->Tier == 1);
	const FRobotAwardWon* Chain = Find(Win, ERobotMatchAward::MultiKill);
	TestTrue(TEXT("two quick kills is Double scrap"), Chain && Chain->Tier == 1);
	TestEqual(TEXT("in a duel each side is its whole team"), DuelRows[0].Share, 1.f);

	// ties: kills, then damage, then fewer deaths, then the input order
	TArray<FRobotScoreLine> Even = { Line(0, 0.f, 0, 0, 1), Line(1, 100.f, 0, 0, 0), Line(0, 100.f, 0, 0, 0), Line(1, 0.f, 0, 0, 0) };
	const TArray<FRobotScoreRow> EvenRows = FRobotMatchScore::Rank(R, A, Even, FRobotScoreMode{ false, false });
	TArray<int32> EvenOrder; for (const FRobotScoreRow& Row : EvenRows) EvenOrder.Add(Row.Source);
	TestTrue(TEXT("an exact tie keeps the input order; a death in the arena costs nothing but ranks lower"), EvenOrder == TArray<int32>{ 1, 2, 3, 0 });

	// tiers: Assassin III needs three times the average; a lone kill is never an Assassin
	TArray<FRobotScoreLine> Rampage = { Line(0, 900.f, 9, 0, 0), Line(0, 300.f, 1, 0, 1), Line(1, 300.f, 1, 0, 3), Line(1, 300.f, 1, 0, 3) };
	const TArray<FRobotAwardWon> Top = FRobotMatchScore::AwardsFor(A, Rampage, { 100.f, 80.f, 30.f, 30.f }, 0, 1, FRobotScoreMode{});
	const FRobotAwardWon* Three = Find(Top, ERobotMatchAward::Assassin);
	TestTrue(TEXT("9 kills against an average of 3 is Assassin III"), Three && Three->Tier == 3);
	TArray<FRobotScoreLine> Quiet = { Line(0, 100.f, 1, 0, 0), Line(0, 0.f, 0, 0, 0), Line(1, 0.f, 0, 0, 1), Line(1, 0.f, 0, 0, 0) };
	TestNull(TEXT("one kill is never an Assassin"), Find(FRobotMatchScore::AwardsFor(A, Quiet, { 60.f, 0.f, 0.f, 0.f }, 0, 1, FRobotScoreMode{}), ERobotMatchAward::Assassin));
	TestNull(TEXT("no MVP with no score"), Find(FRobotMatchScore::AwardsFor(A, Quiet, { 0.f, 0.f, 0.f, 0.f }, 1, 1, FRobotScoreMode{}), ERobotMatchAward::MVP));

	// Marksman: enough shots, at least half of them hit, at least average damage, the best of those
	TArray<FRobotScoreLine> Aim = { Line(0, 1000.f, 0, 0, 0), Line(0, 1000.f, 0, 0, 0), Line(1, 100.f, 0, 0, 0), Line(1, 100.f, 0, 0, 0) };
	Aim[0].Shots = 60; Aim[0].Hits = 40; Aim[1].Shots = 60; Aim[1].Hits = 30; Aim[2].Shots = 10; Aim[2].Hits = 10; Aim[3].Shots = 100; Aim[3].Hits = 90;
	const TArray<float> AimScores = { 100.f, 100.f, 10.f, 10.f };
	TestNotNull(TEXT("the best aim with enough damage"), Find(FRobotMatchScore::AwardsFor(A, Aim, AimScores, 0, 1, FRobotScoreMode{}), ERobotMatchAward::Marksman));
	TestNull(TEXT("a worse aim"), Find(FRobotMatchScore::AwardsFor(A, Aim, AimScores, 1, 2, FRobotScoreMode{}), ERobotMatchAward::Marksman));
	TestNull(TEXT("too few shots"), Find(FRobotMatchScore::AwardsFor(A, Aim, AimScores, 2, 3, FRobotScoreMode{}), ERobotMatchAward::Marksman));
	TestNull(TEXT("below average damage"), Find(FRobotMatchScore::AwardsFor(A, Aim, AimScores, 3, 4, FRobotScoreMode{}), ERobotMatchAward::Marksman));

	// every award has a name and a reason
	for (int32 K = 0; K < int32(ERobotMatchAward::Count); ++K)
		for (int32 T = 0; T <= 3; ++T)
		{
			const FRobotAwardWon W{ ERobotMatchAward(K), T, 3.f, 1.f };
			TestFalse(TEXT("every award has a name"), FRobotMatchScore::AwardName(W).IsEmpty());
			TestFalse(TEXT("every award says why"), FRobotMatchScore::AwardReason(A, W).IsEmpty());
		}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotMatchAssistTest, "RobotDuel.MatchScore.Assists", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotMatchAssistTest::RunTest(const FString&)
{
	// a victim of 1000 durability that went out at t = 100; 10% inside 15 s earns an assist
	const TArray<FRobotAssistHit> Hits = {
		{ TEXT("old"), 500.f, 80. },     // too long ago
		{ TEXT("helper"), 60.f, 90. },
		{ TEXT("helper"), 50.f, 95. },   // 110 in all: enough
		{ TEXT("scratch"), 99.f, 96. },  // just short
		{ TEXT("killer"), 400.f, 99. } };
	TestTrue(TEXT("enough recent damage earns an assist; the killer and old or small damage do not"),
		FRobotMatchStats::Assisters(Hits, TEXT("killer"), 1000.f, 100., 0.1f, 15.f) == TArray<FString>{ TEXT("helper") });
	TestTrue(TEXT("with no killer credited, every helper counts"),
		FRobotMatchStats::Assisters(Hits, FString(), 1000.f, 100., 0.1f, 15.f) == TArray<FString>{ TEXT("helper"), TEXT("killer") });
	TestTrue(TEXT("a longer window reaches older damage"),
		FRobotMatchStats::Assisters(Hits, TEXT("killer"), 1000.f, 100., 0.1f, 30.f) == TArray<FString>{ TEXT("helper"), TEXT("old") });
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotMatchScoreDataTest, "RobotDuel.MatchScore.Data", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotMatchScoreDataTest::RunTest(const FString&)
{
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	const FMatchScoreRules& S = D.Rules.MatchScore;
	const FMatchAwardRules& A = D.Rules.MatchAwards;
	TestTrue(TEXT("damage, kills, assists and objectives all score"), S.PerDamage > 0.f && S.PerKill > 0.f && S.PerAssist > 0.f && S.PerPart > 0.f && S.PerCapture > 0.f && S.PerPointSecond > 0.f);
	TestTrue(TEXT("a contested second is worth at least a quiet one"), S.PerContestSecond >= S.PerPointSecond);
	// issue #172: beacons win sector control, so holding one pays like fighting (a real match dealt about 15 damage a
	// second of time up) and taking one pays like a kill
	TestTrue(TEXT("a second on a point pays at least a second of fighting's damage"), S.PerPointSecond >= 15.f * S.PerDamage);
	TestTrue(TEXT("a capture is worth at least a kill"), S.PerCapture >= S.PerKill);
	TestTrue(TEXT("salvage picked up scores, less than a kill"), S.PerLoot > 0.f && S.PerLoot < S.PerKill);
	TestTrue(TEXT("a death never adds points"), S.PerDeath <= 0.f);
	TestTrue(TEXT("an assist is worth less than a kill"), S.PerAssist < S.PerKill);
	TestTrue(TEXT("assist and combat windows are sensible"), S.AssistShare > 0.f && S.AssistShare < 1.f && S.AssistWindow >= 1.f && S.CombatWindow >= 1.f);
	auto Rising = [](const auto& List) { if (List.Num() != 3) return false; for (int32 I = 1; I < List.Num(); ++I) if (!(List[I] > List[I - 1])) return false; return true; };
	TestTrue(TEXT("three rising Assassin / Wrecker tiers above the average"), Rising(A.TierRatios) && A.TierRatios[0] > 1.f);
	TestTrue(TEXT("three rising Guardian tiers"), Rising(A.GuardianSeconds));
	TestTrue(TEXT("three rising streak and multi-kill tiers"), Rising(A.Streaks) && Rising(A.Chains) && A.Chains[0] >= 2);
	TestTrue(TEXT("a row shows at least three badges"), A.MaxShown >= 3);
	return true;
}
#endif
