// Sunshine City: Afterlight art (/Game/City): the generated architecture kit, lifts, railway, tower and growth
// (Tools/City/city_*.py, built by rd.CityImport) and the materials (Tools/City/import_city.py). Sources and
// licences: Content/City/LICENSES.md. Everything returns null when an asset is missing.
#pragma once
#include "CoreMinimal.h"

class UStaticMesh;
class UMaterialInterface;
class UNiagaraSystem;

struct FRobotCityArt
{
	/** /Game/City/Meshes/SM_SC_<Name> */
	static UStaticMesh* Mesh(const TCHAR* Name);
	/** /Game/City/Materials/<Name> */
	static UMaterialInterface* Mat(const TCHAR* Name);
	/** /Game/City/FX/<Name> */
	static UNiagaraSystem* Fx(const TCHAR* Name);
	static bool HasArt();
};
