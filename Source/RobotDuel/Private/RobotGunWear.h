// Gun wear: a sculpted gun shows its age. Paint chipped at the edges and scuffed along the housing, grime in blotches
// (heavier underneath), dust that settles on what faces up, soot from the muzzle back.
//
// The look is one generated master material, M_RD_WornGunV3 (built by the editor like the other generated art; until
// it exists every gun layer keeps M_RD_Surface and simply looks new). It has every parameter of M_RD_Surface, so paint,
// gun skins and damage tint work unchanged, plus Wear, Dust, Soot (0..1), SootFrom/SootTo (where along the gun, in the
// model's own cm), Paint (1 = painted: chips show bare steel), Seed (moves the pattern so two guns differ) and DustColor.
//
// How used a gun looks, display only (nothing in a match reads it):
//   Wear   a new gun starts at about 0.06: clean, but with handling smudges and an uneven sheen, never a perfect
//          surface. Your own guns carry their career: the more damage you have dealt with that gun (its mastery points
//          in the saved profile) the more worn it is, up to about 0.6. A gun bought or fitted during a match is new.
//          Other pilots' guns get a used look of their own. Every shot adds a little.
//   Dust   starts each match nearly clean and settles over the match, faster while walking and on dusty maps
//          (desert, Mars), slower in snow. Its colour follows the map.
//   Soot   builds up shot by shot from the muzzle back; heavy guns (shells, rockets) soot faster.
#pragma once

#include "CoreMinimal.h"

class ARobotPawn;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UObject;
struct FRobotSurface;
struct FWeaponDef;

struct FRobotGunWear
{
	/** The worn-metal master material; null until the editor has generated it. */
	static UMaterialInterface* Material();
	/** Builds the master material if it is missing (editor only; called from FRobotArt::EnsureGenerated). */
	static void EnsureGenerated();

	/** A gun layer's material: the worn master with this surface's colour and finish, or FRobotArt::Surface when the
	 *  master is missing or rd.GunWear is 0. Paint 1 = painted (its chips show bare steel). SootFrom/SootTo: where soot
	 *  begins and is heaviest along the layer's own X, in model cm. */
	static UMaterialInstanceDynamic* Make(UObject* Outer, const FRobotSurface& S, float Paint, float SootFrom, float SootTo, float Seed);
	static bool IsWorn(const UMaterialInstanceDynamic* M);

	/** Follows the layers of one gun on a robot from now on (a rebuild of the same gun keeps its wear). */
	static void Track(ARobotPawn* Robot, FName Part, const FString& GunId, const TArray<UMaterialInstanceDynamic*>& Layers);
	/** The gun fired: a little soot and a little wear. Display only; called from FRobotGunFeel::Shot. */
	static void Shot(const ARobotPawn* Robot, FName Part, const FWeaponDef& Def);

	/** Review: every tracked gun shows these values and keeps them (Wear < 0 = back to normal). */
	static void Force(float Wear, float Dust, float Soot);
	/** What a gun with this many mastery points looks like at the start of a match (0.06 new .. about 0.62). */
	static float CareerWear(int64 Points);
	/** Soot a single shot of this weapon leaves (0..1 of the remaining clean metal). */
	static float SootPerShot(const FWeaponDef& Def);
	/** Current values of the gun on Robot's Part, for checks; false when it is not tracked. */
	static bool Current(const ARobotPawn* Robot, FName Part, float& OutWear, float& OutDust, float& OutSoot);
};
