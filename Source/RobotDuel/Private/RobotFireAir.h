// One wind for everything that burns (RobotFireAir.cpp). Flames, smoke, soot and embers all ask here, so a
// fire on a robot, a burning tree and the flamethrower's stream lean the same way in the same gust.
#pragma once
#include "CoreMinimal.h"

namespace RobotFireAir
{
	/** The map's mean wind now: m/s, world axes, level. Looked up once per frame. */
	FVector Wind(const UObject* Context);
	/** The wind at a world point (cm): the mean wind with gusts, veering and small eddies; on Alesino the
	 *  village's own gust fronts and the shelter behind its buildings. m/s, level. */
	FVector WindAt(const UObject* Context, const FVector& WorldCm);
}
