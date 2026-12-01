// Coral Cove art: CC0 meshes, textures and the generated palm parts imported into /Game/Tropical by
// Tools/Tropical/import_tropical.py (see Content/Tropical/LICENSES.md). Everything here returns null when an
// asset is missing; the map then falls back to engine shapes and the generated surface materials.
#pragma once
#include "CoreMinimal.h"

class UStaticMesh;
class UMaterialInterface;
class UTextureCube;

struct FRobotTropicalArt
{
	/** The main mesh imported from a Poly Haven model folder (/Game/Tropical/Meshes/<Id>): the biggest one, or the
	 *  Index-th biggest when the model holds several parts (rock sets, plant sets). */
	static UStaticMesh* Mesh(const TCHAR* Id, int32 Index = 0);
	static int32 MeshCount(const TCHAR* Id);
	/** /Game/Tropical/Materials/<Name> */
	static UMaterialInterface* Material(const TCHAR* Name);
	static UStaticMesh* PalmTrunk();
	static UStaticMesh* PalmFrond();
	static UTextureCube* BeachSky();
	static bool HasArt();
};
