// Sculpted grenades, mortar bombs and bomblets on lobbed rounds (designs in RobotShellShapes.h).
#pragma once

#include "CoreMinimal.h"

struct FWeaponDef;
class AActor;
class USceneComponent;
class UStaticMeshComponent;
class UStaticMesh;

namespace RobotShellArt
{
	/** rd.SculptedShells (default 1); 0 puts the old plain block back on rounds fired afterwards. */
	bool Enabled();

	/** The model a lobbed round wears (RDShell::EModel), or -1 when it is not a shell. Decided from the weapon's
	 *  definition alone, so a client's copy of the round, which never hears the weapon key, picks the same one. */
	int32 ModelFor(const FWeaponDef& D, FName WeaponKey);

	/** The shared mesh of one material layer of a model (null when the layer is empty or the build failed). */
	UStaticMesh* LayerMesh(int32 Model, int32 Layer);

	struct FBuilt
	{
		/** rearmost point and largest radius of the model, cm */
		float BackCm = 0.f, RadiusCm = 0.f;
		/** roll rate in flight, degrees per second */
		float SpinDeg = 0.f;
		/** grenade-launcher rounds carry a base tracer; mortar bombs and bomblets do not */
		bool bTracer = false;
	};

	/** Hangs the model's layers under Parent (no collision, no shadows) and adds the components to OutParts. */
	bool Build(AActor* Round, USceneComponent* Parent, int32 Model, TArray<TObjectPtr<UStaticMeshComponent>>& OutParts, FBuilt& Out);
}
