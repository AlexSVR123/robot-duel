#pragma once
#include "CoreMinimal.h"

struct FInfantryReward { int32 Account=INDEX_NONE,Credits=0; double Damage=0.; };

/** One victim/life. Caller supplies actual HP before/after resolution, never weapon-sheet damage. */
struct FInfantryRewardLedger
{
	int32 VictimTeam=INDEX_NONE;
	TMap<int32,double> Contributions;
	bool bSettled=false;
	void Record(int32 Account,int32 AttackerTeam,double Before,double After)
	{
		if(bSettled || Account<0 || VictimTeam<0 || VictimTeam>1 || AttackerTeam<0 || AttackerTeam>1 || AttackerTeam==VictimTeam || !FMath::IsFinite(Before) || !FMath::IsFinite(After))return;
		const double Actual=FMath::Max(0.,Before)-FMath::Max(0.,After);
		if(Actual>0.)Contributions.FindOrAdd(Account)+=Actual;
	}
	TArray<FInfantryReward> Settle(int32 Pool,int32 LastHitter)
	{
		TArray<FInfantryReward> Out;if(bSettled)return Out;bSettled=true;
		if(Pool<=0 || !Contributions.Num())return Out;
		TArray<int32> IDs;Contributions.GetKeys(IDs);IDs.Sort();
		double Total=0.;for(int32 Id:IDs)Total+=Contributions[Id];if(Total<=0.)return Out;
		// No player-owned killing blow (for example a lane soldier): keep the full pool in damage shares.
		const int32 Bonus=Contributions.Contains(LastHitter)?FMath::RoundToInt(Pool*.20):0;
		const int32 Shared=Pool-Bonus;TArray<double> Remainders;int32 Distributed=0;
		for(int32 Id:IDs){const double Exact=Shared*Contributions[Id]/Total;const int32 N=FMath::FloorToInt(Exact);Out.Add({Id,N+(Id==LastHitter?Bonus:0),Contributions[Id]});Remainders.Add(Exact-N);Distributed+=N;}
		// Largest-remainder apportionment conserves credits even for pools below five and odd totals.
		for(int32 N=Distributed;N<Shared;++N){int32 Best=0;for(int32 I=1;I<Remainders.Num();++I)if(Remainders[I]>Remainders[Best])Best=I;++Out[Best].Credits;Remainders[Best]=-1.;}
		return Out;
	}
};
