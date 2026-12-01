#pragma once
#include "CoreMinimal.h"
class UMaterialInterface;
struct FRobotDesertArt
{
	static void EnsureGenerated();
	static UMaterialInterface* Ground();
	static UMaterialInterface* Rock();
	static UMaterialInterface* Dust();
};
