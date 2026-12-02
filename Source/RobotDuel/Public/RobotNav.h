// A small grid navigator for maps whose walls are mountains (Frostpeak Pass). The AI's own steering only slides
// along the block in front of it; on a map cut up by massifs and canyons it needs a route. The map hands in a
// "can a robot stand here" function and its solid blocks, this builds a cost grid, and Steer() answers with the
// next point to walk to (the farthest corner of the shortest path that can be reached in a straight line).
// Maps that never call Build() have no grid: Steer() returns false and the AI behaves exactly as before.
#pragma once

#include "CoreMinimal.h"

class ARobotArena;

struct ROBOTDUEL_API FRobotNav
{
	/** Bounds in map metres (x across, z toward red), cell size in metres. Blocked(x, z, pad). Arena blocks are rasterised too,
	 *  unless bRasterBlocks is off (then RefineFromCollision is expected to find them). */
	static void Build(const ARobotArena* Arena, float MinX, float MaxX, float MinZ, float MaxZ, float CellM, TFunctionRef<bool(float, float, float)> Blocked, bool bRasterBlocks = true);
	/** Before the grid is first used, check every open cell against the map's real collision: a robot-sized box that
	 *  touches anything a robot cannot walk through closes the cell. The block list only knows boxes; rubble, ramps,
	 *  shafts and kit pieces are found this way. Deferred to first use so that every piece is in the physics scene. */
	static void RefineFromCollision();
	/** The grid of this world was checked against real collision: a route it hands out can be walked as it is. */
	static bool FromCollision(const UObject* World);
	static void Clear();
	static bool Has(const UObject* World);
	/** Unreal cm in and out. Asker keys a per-pilot path cache. */
	static bool Steer(const UObject* Asker, const FVector2D& FromCm, const FVector2D& ToCm, FVector2D& OutCm);
	/** Length of the shortest walk in metres (< 0: no way), and the path's corners if asked for. */
	static float PathLength(const UObject* World, const FVector2D& FromCm, const FVector2D& ToCm, TArray<FVector2D>* OutPath = nullptr);
	static bool IsBlocked(const UObject* World, const FVector2D& Cm);
	/** Can a robot walk the straight line A - B? */
	static bool Walkable(const UObject* World, const FVector2D& ACm, const FVector2D& BCm);
};
