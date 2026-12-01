#pragma once
#include "CoreMinimal.h"
class AHUD;
class ARobotPawn;
namespace RobotHudInput
{
const TCHAR* Label(TCHAR Group);
void Draw(AHUD& Hud,TCHAR Group,float X,float Y,float W,float H,const FLinearColor& Color);
FString PlayerName(const ARobotPawn& Robot);
}
