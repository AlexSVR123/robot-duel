// What a plasma bolt leaves where it lands, and the few burning grains a bullet sometimes takes out of the muzzle.
// Kept apart from RobotWeaponFx / RobotFx: these recipes belong to the round, not to the gun.
#pragma once

#include "CoreMinimal.h"

struct FHitResult;

struct FRobotPlasmaFx
{
	/**
	 * The bolt lands as a hot, thick mass rather than bursting: it flattens on the face, throws a few heavy
	 * drops, creeps down a steep surface, and leaves a print that glows from orange down to dull red while the
	 * melted patch under it cools. On a robot the melted patch rides on the struck part.
	 * SizeM = the bolt's diameter, Scale = the share of the bolt that landed here (1 = all of it).
	 * The server sends it to the clients as one event.
	 */
	static void Splat(const UObject* W, const FLinearColor& Col, float SizeM, const FHitResult& Hit, const FVector& Dir, float Scale, bool bRobot);
	/** A few droplets a loose lump of plasma sheds as it flies. Local only. */
	static void Shed(const UObject* W, const FLinearColor& Col, const FVector& Pos, const FVector& VelMs, float SizeM);
	/** Unburnt powder grains carried out of the muzzle with a bullet: one to three sparks that die within a few
	 *  metres. Local only (every machine draws its own from its own copy of the round). */
	static void MuzzleGrains(const UObject* W, const FVector& Muzzle, const FVector& Dir, float SpeedMs, float Damage);
};
