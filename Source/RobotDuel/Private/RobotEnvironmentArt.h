#pragma once
#include "CoreMinimal.h"
class UStaticMesh;
class UMaterialInterface;
/** Original map assets, authored in metres, separate from the robot surface atlas. */
namespace RobotEnvironmentArt
{
	UStaticMesh* Mesh(const TCHAR* Name);
	UMaterialInterface* Surface(UObject* Owner,const TCHAR* Texture,const FLinearColor& Color=FLinearColor::White,float Tiling=1.f,float Roughness=.85f);
}
