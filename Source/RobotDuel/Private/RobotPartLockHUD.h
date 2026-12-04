#pragma once
#include "CoreMinimal.h"
class AHUD;
class UCanvas;
class ARobotPlayerController;

namespace RobotPartLockHUD
{
	/** The composite sight follows the selected visible part while the camera frames the body. */
	FVector2D AimScreen(const UCanvas& Canvas,const ARobotPlayerController& PC);
	/** Local selection contour; no replicated mesh/material state or through-wall overlay. */
	void Draw(AHUD& HUD,UCanvas& Canvas,ARobotPlayerController& PC,float Scale,float FontScale);
}
