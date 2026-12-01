// Plain-value geometry work for URobotCoreArmor. Safe to build from a snapshot
// on a worker: no scene objects, materials, components or collision cooking.
#pragma once

#include "CoreMinimal.h"
#include "DynamicMesh/DynamicMesh3.h"

struct FRobotCoreArmorSnapshot
{
	int32 NY=24,NZ=24,Revision=0,Generation=0;
	float Width=1.f,Height=1.f,Thickness=1.f;
	TArray<float> Front,Back,PreviousFront,PreviousBack;
};

struct FRobotCoreArmorBuild
{
	UE::Geometry::FDynamicMesh3 Mesh,Fragment;
	TArray<float> Front,Back;
	int32 Revision=0,Generation=0,Holes=0;
	double BuildMs=0.,RemovedCm3=0.;
};

void BuildRobotCoreArmorMesh(const FRobotCoreArmorSnapshot& Snapshot,FRobotCoreArmorBuild& Out);
