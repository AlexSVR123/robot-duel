// Frostpeak Pass art: CC0 Poly Haven scans and textures and the generated conifers, imported into /Game/Winter by
// Tools/Winter/import_winter.py (sources and licences in Content/Winter/LICENSES.md), plus the winter materials it
// builds (M_FP_*, MI_FP_*) and the weather's parameter collection MPC_Frost.
// Everything returns null when an asset is missing; the map then falls back to generated surface materials.
#pragma once
#include "CoreMinimal.h"

class UStaticMesh;
class UMaterialInterface;
class UMaterialParameterCollection;

struct FRobotWinterArt
{
	/** The Index-th biggest mesh imported from /Game/Winter/Meshes/<Id> (or /Game/Mars/Meshes/<Id> for the shared scans). */
	static UStaticMesh* Mesh(const TCHAR* Id, int32 Index = 0);
	static int32 MeshCount(const TCHAR* Id);
	/** /Game/Winter/Meshes/conifer/SM_FP_<Variant>_<Part> (Part: trunk, needles, snow) */
	static UStaticMesh* Conifer(const TCHAR* Variant, const TCHAR* Part);
	/** /Game/Winter/Materials/<Name> */
	static UMaterialInterface* Material(const TCHAR* Name);
	static UMaterialParameterCollection* Collection();
	static bool HasArt();
	/** Drive the collection: fresh snow 0..1, storm 0..1, wind direction (Unreal XY, unit) and strength 0..1.5. */
	static void SetWeather(const UObject* World, float Fresh, float Storm, const FVector2D& WindUE, float WindK);
};
