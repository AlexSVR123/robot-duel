#pragma once
#include "CoreMinimal.h"
class ARobotPawn;
namespace RobotPerception
{
	bool VisiblePoint(const ARobotPawn* Observer,const ARobotPawn* Target,const FVector& Origin,const FVector& Point);
	bool VisibleTarget(const ARobotPawn* Observer,const ARobotPawn* Target,FVector* SeenPoint=nullptr);
}
