#pragma once
#include "CoreMinimal.h"
class AHUD;class UCanvas;class ARobotPawn;class ARobotPlayerController;struct FRobotWeapon;
namespace RobotWeaponReticles
{
	struct FReadiness { float Fraction=0;bool Broken=false,Empty=false,Hot=false; };
	FReadiness Readiness(const ARobotPawn& Robot,const FRobotWeapon* Gun);
	void Draw(AHUD& Hud,UCanvas& Canvas,ARobotPawn& Robot,ARobotPlayerController& PC,float Scale,float FontScale);
}
