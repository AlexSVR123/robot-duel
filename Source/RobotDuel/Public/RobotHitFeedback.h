#pragma once
#include "CoreMinimal.h"

class ARobotPawn;
struct FRobotHitSignal
{
	double Started=-100.;float Strength=0.f;uint64 Serial=0;bool Shield=false;
};
struct FRobotHitPulse{float Beat=0.f,Opacity=0.f;bool Shield=false;};

/** Confirmed combat contacts for the current human pilot. Uses real time for a readable HUD beat in slow motion. */
struct ROBOTDUEL_API FRobotHitFeedback
{
	static void Confirm(ARobotPawn* Source,const ARobotPawn* Enemy,float Amount,bool Shield=false);
	static FRobotHitSignal Signal(const ARobotPawn* Source);
	static FRobotHitPulse Sample(const FRobotHitSignal& Signal,double Now);
};
