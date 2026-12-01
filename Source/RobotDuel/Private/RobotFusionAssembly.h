#pragma once
#include "CoreMinimal.h"
struct FRobotDuelData;

namespace RobotFusionAssembly
{
struct FNode
{
    FString Id;
    int32 Recipe=INDEX_NONE,Level=0,Parts=0,Fees=0;
    bool Reused=false;
    TSharedPtr<FNode> A,B;
    int32 Cost() const { return Parts+Fees; }
};
/** Use at most one existing gun, from the explicitly selected hand only. */
TSharedPtr<FNode> Plan(const FRobotDuelData& Data,int32 Recipe,const FString& Existing,const TMap<FString,int32>& Levels);
void Dependencies(const TSharedPtr<FNode>& Node,TSet<FString>& Out);
}
