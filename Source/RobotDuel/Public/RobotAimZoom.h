// Local optical zoom. The camera pose, weapon simulation and HUD scale are untouched.
// The pilot's real arm/gun meshes are mirrored through an unzoomed owner-only
// projection so they remain a visual reference in cockpit and chase zoom.
#pragma once
#include "CoreMinimal.h"
class ARobotPlayerController;

struct ROBOTDUEL_API FRobotAimZoom
{
 static void Update(ARobotPlayerController& PC,float RealDt);
 static void Reset(ARobotPlayerController& PC);
 static bool Held(const ARobotPlayerController& PC);
 static bool Active(const ARobotPlayerController& PC);
 static float Magnification(const ARobotPlayerController& PC);
 static float MouseScale(const ARobotPlayerController& PC);
 static float Opacity(const ARobotPlayerController& PC);
#if !UE_BUILD_SHIPPING
 // Uses real engine key states and camera code, with a controllable focus flag for offscreen checks.
 static void ReviewStep(ARobotPlayerController& PC,float RealDt,bool Focused=true,int32 Wheel=0);
#endif
};
