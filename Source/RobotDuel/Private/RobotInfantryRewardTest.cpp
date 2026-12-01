#include "RobotInfantryRewards.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInfantryRewardsTest,"RobotDuel.Infantry.Rewards",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FInfantryRewardsTest::RunTest(const FString&)
{
	FInfantryRewardLedger L;L.VictimTeam=1;L.Record(0,0,160,40);L.Record(1,0,40,-900);
	auto P=L.Settle(30,1);TestEqual(TEXT("two contributors"),P.Num(),2);if(P.Num()==2){TestEqual(TEXT("75% damage earns 18"),P[0].Credits,18);TestEqual(TEXT("25% damage plus killing blow earns 12"),P[1].Credits,12);TestEqual(TEXT("overkill clipped to actual remaining health"),P[1].Damage,40.);}
	TestEqual(TEXT("death settles once"),L.Settle(30,1).Num(),0);L.Record(2,0,50,0);TestFalse(TEXT("late damage ignored"),L.Contributions.Contains(2));
	for(int32 Pool=1;Pool<=101;++Pool){FInfantryRewardLedger R;R.VictimTeam=1;R.Record(7,0,100,89);R.Record(8,0,89,56);R.Record(9,0,56,0);auto Q=R.Settle(Pool,8);int32 Sum=0;for(const auto& V:Q)Sum+=V.Credits;TestEqual(TEXT("integer shares conserve fixed pool"),Sum,Pool);}
	FInfantryRewardLedger F;F.VictimTeam=1;F.Record(0,1,160,0);F.Record(-1,0,160,0);F.Record(3,0,80,100);TestEqual(TEXT("friendly, invalid and healing give nothing"),F.Contributions.Num(),0);
	F.Record(3,0,80,0);auto Q=F.Settle(30,INDEX_NONE);TestEqual(TEXT("no eligible last hitter: all to damage contributors"),Q[0].Credits,30);
	return true;
}
#endif
