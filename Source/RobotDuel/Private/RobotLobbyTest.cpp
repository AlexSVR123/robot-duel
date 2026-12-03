// Public lobby rules that need no Steam and no second PC: the text a lobby puts in the list, and the team split.
#include "RobotLobby.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotLobbyTest, "RobotDuel.Online.Lobby", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotLobbyTest::RunTest(const FString&)
{
	// ---- what a lobby advertises survives the trip through the session text
	FRobotLobbyInfo A;
	A.bPublic = true; A.Version = TEXT("0.1.2026.12.01.2"); A.Map = 4; A.bTeam = true; A.bSector = true;
	A.Seats = 6; A.Humans = 2; A.HostRank = 7; A.bInMatch = true; A.bCockpitOnly = true;
	FRobotLobbyInfo B;
	TestTrue(TEXT("a packed lobby unpacks"), FRobotLobbyInfo::Unpack(A.Pack(), B));
	B.bPublic = true; // the public flag travels as its own session value
	TestTrue(TEXT("and comes back the same"), A == B);
	TestEqual(TEXT("open seats"), B.OpenSeats(), 4);
	FRobotLobbyInfo Duel;
	TestTrue(TEXT("a default duel lobby unpacks"), FRobotLobbyInfo::Unpack(Duel.Pack(), B));
	TestTrue(TEXT("duel: two seats, one open, no version needed"), B.Seats == 2 && B.OpenSeats() == 1 && !B.bTeam && B.Version.IsEmpty());
	TestTrue(TEXT("the arena has no sector objective, whatever the text says"), FRobotLobbyInfo::Unpack(TEXT("2|v|0|0|1|2|1|0|0|0"), B) && !B.bSector);
	TestTrue(TEXT("a cockpit-only lobby says so in the list"), FRobotLobbyInfo::Unpack(TEXT("2|v|3|1|0|6|2|4|0|1"), B) && B.bCockpitOnly);
	TestTrue(TEXT("an ordinary lobby leaves the view free"), FRobotLobbyInfo::Unpack(Duel.Pack(), B) && !B.bCockpitOnly);
	FRobotLobbyInfo C = A;
	C.Humans = 3;
	TestTrue(TEXT("a change in seats is a change to advertise"), C != A);
	FRobotLobbyInfo D = A;
	D.bCockpitOnly = false;
	TestTrue(TEXT("switching the cockpit rule is a change to advertise"), D != A);

	// ---- text written by a stranger's game is taken whole or not at all
	const TCHAR* Bad[] = {
		TEXT(""),
		TEXT("2|v|0|0|0|2|1|0"),      // a value missing
		TEXT("2|v|0|0|0|2|1|0|0|0|9"),  // one too many
		TEXT("3|v|0|0|0|2|1|0|0|0"),    // another format
		TEXT("2|v|8|0|0|2|1|0|0|0"),    // no such map
		TEXT("2|v|0|0|0|6|1|0|0|0"),    // a duel with six seats
		TEXT("2|v|0|1|0|2|1|0|0|0"),    // 3 vs 3 with two seats
		TEXT("2|v|0|1|0|10|1|0|0|0"),   // 5 vs 5 does not exist online
		TEXT("2|v|0|1|0|6|7|0|0|0"),    // more people than seats
		TEXT("2|v|0|0|0|2|-1|0|0|0"),   // signs are not digits
		TEXT("2|v|0|0|0|2|1|100|0|0"),  // rank above the bound
		TEXT("2|v|0|0|0|2|1|0|2|0"),    // not yes or no
		TEXT("2|v v|0|0|0|2|1|0|0|0"),  // a version with a space
		TEXT("2|v|00000|0|0|2|1|0|0|0"),// too long for a number
		TEXT("2|v| 0|0|0|2|1|0|0|0"),   // padding
		TEXT("2|v|0|0|0|2|1|0|0|0\n"),  // trailing junk
		TEXT("2|v|0|0|0|2|1|0|0|2"),  // cockpit rule not yes or no
		TEXT("1|v|0|0|0|2|1|0|0"),    // the format before the cockpit rule
	};
	for (const TCHAR* Text : Bad)
	{
		FRobotLobbyInfo Keep;
		Keep.Map = 3;
		TestFalse(*FString::Printf(TEXT("rejected: \"%s\""), Text), FRobotLobbyInfo::Unpack(Text, Keep));
		TestEqual(TEXT("a rejected lobby leaves the output alone"), Keep.Map, 3);
	}
	TestFalse(TEXT("over-long text is rejected before it is split"), FRobotLobbyInfo::Unpack(FString::ChrN(200, TEXT('|')), B));

	// ---- names and versions shown from the list
	TestEqual(TEXT("control characters leave a name"), FRobotLobbyInfo::CleanName(TEXT("  a\nb\t ")), FString(TEXT("ab")));
	TestEqual(TEXT("an empty name still reads as someone"), FRobotLobbyInfo::CleanName(TEXT(" \r\n ")), FString(TEXT("Player")));
	TestEqual(TEXT("a name is at most 32 characters"), FRobotLobbyInfo::CleanName(FString::ChrN(80, TEXT('x'))).Len(), 32);
	TestEqual(TEXT("a version keeps letters, digits and . - _"), FRobotLobbyInfo::CleanVersion(TEXT("main-3_a.1|x y\"")), FString(TEXT("main-3_a.1xy")));
	TestEqual(TEXT("rank is bounded below"), FRobotLobbyInfo::CleanRank(-5), 0);
	TestEqual(TEXT("rank is bounded above"), FRobotLobbyInfo::CleanRank(1000000), FRobotLobbyInfo::MaxRank);

	// ---- team split
	auto Count = [](const TArray<int32>& T, int32 Team) { int32 N = 0; for (const int32 V : T) N += V == Team ? 1 : 0; return N; };
	auto Weight = [](const TArray<int32>& Ranks, const TArray<int32>& T, int32 Team) { int32 S = 0; for (int32 i = 0; i < T.Num(); ++i) if (T[i] == Team) S += FRobotLobbyInfo::CleanRank(Ranks[i]) + 1; return S; };
	TestEqual(TEXT("nobody: nothing to split"), FRobotLobbyBalance::Split({}, 3).Num(), 0);
	TestTrue(TEXT("one person flies for blue"), FRobotLobbyBalance::Split({ 5 }, 3) == TArray<int32>({ 0 }));
	TestTrue(TEXT("a duel puts two people on opposite sides"), FRobotLobbyBalance::Split({ 5, 5 }, 1) == TArray<int32>({ 0, 1 }));
	TestTrue(TEXT("a third person in a duel watches"), FRobotLobbyBalance::Split({ 5, 9, 2 }, 1) == TArray<int32>({ 0, 1, INDEX_NONE }));
	// one veteran and two newcomers: the newcomers share a side, which is closer than veteran + newcomer against one
	TestTrue(TEXT("3 vs 3, three people: the veteran faces the two newcomers"), FRobotLobbyBalance::Split({ 9, 0, 0 }, 3) == TArray<int32>({ 0, 1, 1 }));
	{
		const TArray<int32> Ranks = { 3, 3, 3, 3 };
		const TArray<int32> T = FRobotLobbyBalance::Split(Ranks, 3);
		TestTrue(TEXT("four equals: two a side"), Count(T, 0) == 2 && Count(T, 1) == 2 && T[0] == 0);
	}
	{
		const TArray<int32> Ranks = { 10, 8, 6, 4, 2, 0 };
		const TArray<int32> T = FRobotLobbyBalance::Split(Ranks, 3);
		TestTrue(TEXT("a full lobby: three a side"), Count(T, 0) == 3 && Count(T, 1) == 3);
		// weights 11 9 7 5 3 1: no three of them make 18, so 19 against 17 is the closest there is
		TestEqual(TEXT("a full lobby: the closest totals"), FMath::Abs(Weight(Ranks, T, 0) - Weight(Ranks, T, 1)), 2);
	}
	{
		const TArray<int32> T = FRobotLobbyBalance::Split({ 1, 2, 3, 4, 5, 6, 7, 8 }, 3);
		TestTrue(TEXT("more people than seats: the first six fly, the rest watch"), Count(T, 0) == 3 && Count(T, 1) == 3 && T[6] == INDEX_NONE && T[7] == INDEX_NONE);
	}
	TestTrue(TEXT("wild ranks are bounded, not trusted"), FRobotLobbyBalance::Split({ -5, 2000000000 }, 3) == TArray<int32>({ 0, 1 }));
	// every lobby of up to six people with ranks from a small set: sides within one person, never more than three,
	// the first person on blue, the same answer every time, and no legal split closer than the one chosen
	const int32 Set[] = { 0, 2, 5, 11 };
	int32 Checked = 0, Wrong = 0;
	for (int32 N = 1; N <= 6; ++N)
		for (int32 Code = 0; Code < (1 << (2 * N)); ++Code)
		{
			TArray<int32> Ranks;
			for (int32 i = 0; i < N; ++i) Ranks.Add(Set[(Code >> (2 * i)) & 3]);
			const TArray<int32> T = FRobotLobbyBalance::Split(Ranks, 3);
			bool bOk = T.Num() == N && T[0] == 0 && FMath::Abs(Count(T, 0) - Count(T, 1)) <= 1 && Count(T, 0) + Count(T, 1) == N && T == FRobotLobbyBalance::Split(Ranks, 3);
			const int32 Diff = FMath::Abs(Weight(Ranks, T, 0) - Weight(Ranks, T, 1));
			for (int32 Mask = 0; bOk && Mask < (1 << N); ++Mask)
			{
				TArray<int32> Other;
				for (int32 i = 0; i < N; ++i) Other.Add((Mask >> i) & 1);
				if (FMath::Abs(Count(Other, 0) - Count(Other, 1)) > 1) continue;
				if (FMath::Abs(Weight(Ranks, Other, 0) - Weight(Ranks, Other, 1)) < Diff) bOk = false;
			}
			++Checked;
			if (!bOk) ++Wrong;
		}
	TestEqual(TEXT("every small lobby splits evenly, the same way, and as closely as possible"), Wrong, 0);
	TestTrue(TEXT("the sweep ran"), Checked > 5000);
	return true;
}
#endif
