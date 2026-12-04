#pragma once
#include "CoreMinimal.h"
#include "RobotCosmetics.h"
namespace RobotHullDetail
{
	/** Factory coatings are available without unlocks. They preserve blue/red hue and selected paints override them. */
	FRobotPaintColors FactoryPaint(const FString& Chassis, int32 Team);
}
