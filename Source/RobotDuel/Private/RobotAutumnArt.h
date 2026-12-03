// Alesino (Village) art: the generated building kit, church, trees, cars and poles and the CC0 Poly Haven texture
// sets, imported into /Game/Alesino by Tools/Alesino (import_alesino.py for textures and materials, then
// rd.AlesinoImport for the meshes; sources and licences in Content/Alesino/LICENSES.md), plus the wind's
// parameter collection MPC_Autumn. Everything returns null when an asset is missing.
#pragma once
#include "CoreMinimal.h"

class UStaticMesh;
class UMaterialInterface;
class UMaterialParameterCollection;
class UNiagaraSystem;
class UMeshComponent;

struct FRobotAutumnArt
{
	/** /Game/Alesino/Meshes/SM_AL_<Name> */
	static UStaticMesh* Mesh(const TCHAR* Name);
	/** /Game/Alesino/Materials/<Name> */
	static UMaterialInterface* Mat(const TCHAR* Name);
	/** /Game/Alesino/FX/<Name> */
	static UNiagaraSystem* Fx(const TCHAR* Name);
	static UMaterialParameterCollection* Collection();
	static bool HasArt();
	/** Give a mesh component's named slot a material (nothing happens when either is missing). */
	static void Slot(UMeshComponent* C, const TCHAR* SlotName, UMaterialInterface* M);
	/** House-scale weathering, shared by live pieces and distant batches without making material instances.
	 *  World centimetres; CPD / building PICD 0..3 = foundation Z, eave Z, seed, valid. Only building batches. */
	static void Weathering(UMeshComponent* C, float BaseZcm, float EaveZcm, float Seed01, int32 InstanceIndex = INDEX_NONE);
	/** What the wind actor publishes to every material. */
	struct FWind
	{
		/** Unreal XY, unit: where the wind blows to */
		FVector2D Dir = FVector2D(0.86f, 0.5f);
		/** steady wind 0..1, the running clock (s), two gusts (strength, start on the clock, length), the front's speed (cm/s), wetness */
		float Base = 0.3f, Clock = 0.f, A0 = 0.f, T0 = -100.f, D0 = 5.f, A1 = 0.f, T1 = -100.f, D1 = 5.f, Speed = 1200.f, Wet = 0.55f;
	};
	static void SetWind(const UObject* World, const FWind& W);
};
