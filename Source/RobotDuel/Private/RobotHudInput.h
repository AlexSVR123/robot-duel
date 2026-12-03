#pragma once
#include "CoreMinimal.h"
class AHUD;
class ARobotPawn;
namespace RobotHudInput
{
const TCHAR* Label(TCHAR Group);
void Draw(AHUD& Hud,TCHAR Group,float X,float Y,float W,float H,const FLinearColor& Color);
FString PlayerName(const ARobotPawn& Robot);
/** Key hints belong only on the robot this player drives right now: not on an enemy, a teammate, or anything a spectator watches. */
bool ShowsKeys(const AHUD& Hud,const ARobotPawn& Robot);
}
