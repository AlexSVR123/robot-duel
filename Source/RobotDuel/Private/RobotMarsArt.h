// MARS 2230 art: CC0 Poly Haven scans and textures imported into /Game/Mars by Tools/Mars/import_mars.py
// (sources and licences in Content/Mars/LICENSES.md), plus the Mars materials it builds (M_MR_*, MI_MR_*).
// Everything returns null when an asset is missing; the map then falls back to generated surface materials.
#pragma once
#include "CoreMinimal.h"

class UStaticMesh;
class UMaterialInterface;

struct FRobotMarsArt
{
	/** The Index-th biggest mesh imported from /Game/Mars/Meshes/<Id>. */
	static UStaticMesh* Mesh(const TCHAR* Id, int32 Index = 0);
	static int32 MeshCount(const TCHAR* Id);
	/** /Game/Mars/Materials/<Name> */
	static UMaterialInterface* Material(const TCHAR* Name);
	static bool HasArt();
};
