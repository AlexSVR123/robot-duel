// Local optical zoom. The camera pose, weapon simulation and HUD scale are untouched.
// Settings > Zoom levels: 1 holds the zoom while the RobotZoom key is down (the wheel
// picks 1.5x..6x); 2 or 3 make each fresh press step 2.5x, 4x, 6x and then back to normal.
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
 /** The saved Zoom levels setting, 1..FRobotVideo::MaxZoomLevels. */
 static int32 LevelCount();
 /** The step a press of the zoom key leads to: 0 is the normal lens, then 1..Count, then 0 again. Always 0 for a single (held) level. */
 static int32 NextCycleStep(int32 Current,int32 Count);
 /** The lens of a press step: 2.5x, 4x, 6x; 1 for step 0. */
 static float CycleMagnification(int32 Level);
 /** The press step the pilot has chosen, 0 when the lens is normal or the zoom is held (1 level). */
 static int32 CycleStep(const ARobotPlayerController& PC);
#if !UE_BUILD_SHIPPING
 // Uses real engine key states and camera code, with a controllable focus flag for offscreen checks.
 static void ReviewStep(ARobotPlayerController& PC,float RealDt,bool Focused=true,int32 Wheel=0);
#endif
};
