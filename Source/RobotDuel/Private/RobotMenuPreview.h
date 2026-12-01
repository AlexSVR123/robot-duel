#pragma once
#include "CoreMinimal.h"
class ARobotPawn;
struct FMapDef;
namespace RobotMenuPreview
{
    FBox Bounds(const ARobotPawn* Robot);
    bool Place(ARobotPawn* A,ARobotPawn* B,const FMapDef& Map);
    bool Clear(const ARobotPawn* Robot,const ARobotPawn* Other,const FMapDef& Map,FString* Why=nullptr);
    bool CameraClear(const ARobotPawn* Robot,const FVector& Eye);
}
