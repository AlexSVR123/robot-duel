#include "RobotFusionAssembly.h"
#include "RobotDuelData.h"

namespace RobotFusionAssembly
{
namespace
{
struct FOptions { TSharedPtr<FNode> Fresh,Used; };
struct FPlanner
{
    const FRobotDuelData& D;
    const FString& Existing;
    const TMap<FString,int32>& Levels;
    TMap<FString,FOptions> Cache;
    TSet<FString> Visiting;
    static void Best(TSharedPtr<FNode>& Into,const TSharedPtr<FNode>& Candidate)
    { if(Candidate && (!Into || Candidate->Cost()<Into->Cost() || (Candidate->Cost()==Into->Cost() && Candidate->Level>Into->Level)))Into=Candidate; }
    TSharedPtr<FNode> Combine(int32 Index,const TSharedPtr<FNode>& A,const TSharedPtr<FNode>& B)
    {
        if(!A || !B || (A->Reused && B->Reused))return nullptr;
        const auto& F=D.Fusions[Index];auto N=MakeShared<FNode>();N->Id=F.Result;N->Recipe=Index;N->A=A;N->B=B;
        N->Parts=A->Parts+B->Parts;N->Fees=A->Fees+B->Fees+URobotDuelDataSubsystem::FusionCost(D,F);
        N->Reused=A->Reused || B->Reused;
        N->Level=FMath::Max(Levels.FindRef(F.Result),URobotDuelDataSubsystem::FusedLevel(D,A->Level,B->Level));
        return N;
    }
    FOptions Build(const FString& Id,int32 Forced=INDEX_NONE)
    {
        if(Visiting.Contains(Id) || Visiting.Num()>12 || !D.Weapons.Contains(Id))return {};
        if(Forced==INDEX_NONE)if(const auto* Hit=Cache.Find(Id))return *Hit;
        FOptions Out;Visiting.Add(Id);
        if(Forced==INDEX_NONE)
        {
            if(const int32* Price=D.War.Prices.Weapons.Find(Id);Price && *Price>=0)
            {Out.Fresh=MakeShared<FNode>();Out.Fresh->Id=Id;Out.Fresh->Parts=*Price;Out.Fresh->Level=Levels.FindRef(Id);}
            if(!Existing.IsEmpty() && Id==Existing)
            {Out.Used=MakeShared<FNode>();Out.Used->Id=Id;Out.Used->Level=Levels.FindRef(Id);Out.Used->Reused=true;}
        }
        for(int32 I=0;I<D.Fusions.Num();++I)
        {
            const auto& F=D.Fusions[I];if(F.Result!=Id || (Forced!=INDEX_NONE && I!=Forced))continue;
            const auto A=Build(F.A),B=Build(F.B);
            Best(Out.Fresh,Combine(I,A.Fresh,B.Fresh));
            Best(Out.Used,Combine(I,A.Used,B.Fresh));Best(Out.Used,Combine(I,A.Fresh,B.Used));
        }
        Visiting.Remove(Id);if(Forced==INDEX_NONE)Cache.Add(Id,Out);return Out;
    }
};
}
TSharedPtr<FNode> Plan(const FRobotDuelData& D,int32 Recipe,const FString& Existing,const TMap<FString,int32>& Levels)
{
    if(!D.Fusions.IsValidIndex(Recipe))return nullptr;
    FPlanner P{D,Existing,Levels};const auto Options=P.Build(D.Fusions[Recipe].Result,Recipe);
    return Existing.IsEmpty()?Options.Fresh:Options.Used;
}
void Dependencies(const TSharedPtr<FNode>& N,TSet<FString>& Out)
{if(!N)return;Out.Add(N->Id);Dependencies(N->A,Out);Dependencies(N->B,Out);}
}
