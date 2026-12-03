// Named layouts of the duel arena (map 0) and the core kit of fixed robots: the data behind test duels and the
// tactical stand (docs/TACTICS.md). "classic" is DATA.arena itself; other layouts come from DATA.arenaLayouts and
// are built by the same ARobotArena::Build, from the same pieces.
//
// The geometry part answers the questions a layout has to pass (RobotArenaLayoutTest.cpp) straight from the data:
// the solid pieces as boxes with the sizes ARobotArena::Build gives them, whether a straight line between two points
// is blocked, and how long the AI's route between two points is on the route grid FRobotNav builds for the arena.
// Everything is in prototype metres: x across, z toward red, and heights above the floor.
#pragma once

#include "CoreMinimal.h"
#include "RobotDuelTypes.h"

struct ROBOTDUEL_API FRobotArenaLayout
{
	/** The id of DATA.arena. */
	static const TCHAR* Classic;
	/** "classic" or empty. FString comparison ignores case. */
	static bool IsClassic(const FString& Id) { return Id.IsEmpty() || Id == Classic; }
	/** The layout with this id; DATA.arena for "classic", "" or an id the data does not have. */
	static const FMapDef& Find(const FRobotDuelData& D, const FString& Id);
	/** The layout a match builds: Find, except that an online match (host or client) always plays DATA.arena, so the
	 *  two ends of a connection never build different arenas. */
	static const FMapDef& InPlay(const FRobotDuelData& D, const FString& Id, bool bOnline) { return bOnline ? D.Arena : Find(D, Id); }
	/** The data has this layout ("classic" always). */
	static bool Has(const FRobotDuelData& D, const FString& Id);
	/** "classic" first, then the data's layouts in id order. */
	static TArray<FString> Ids(const FRobotDuelData& D);
	/** What the menu calls a layout: its Name, else its id. */
	static FString Name(const FRobotDuelData& D, const FString& Id);
	/** A kit robot by id ("kit_scout_close") or by number ("2"), INDEX_NONE if neither fits. */
	static int32 KitIndex(const FRobotDuelData& D, const FString& IdOrIndex);
	/** A named place of a layout (FMapDef::Marks), or nullptr. */
	static const FWarZone* Mark(const FMapDef& M, const FString& MarkName);

	/** A solid piece: centre, half size along its own X and Y (ARobotArena::Solid's size axes), yaw in degrees, and the
	 *  heights it fills. Its own X axis points along (sin yaw, cos yaw) in (x, z): Unreal X is the prototype's z. */
	struct FBlock
	{
		FVector2D C = FVector2D::ZeroVector;
		FVector2D Half = FVector2D::ZeroVector;
		float YawDeg = 0.f;
		float Lo = 0.f, Hi = 0.f;
	};
	/** What ARobotArena::Build makes solid, with its sizes: pillars (3 x 3 x 7 m, turned 45 degrees), low walls
	 *  (1 m thick, 1.6 m high) and every container level (2.5 x 6.1 x 2.6 m). Crates and barrels are physics props
	 *  that robots push about, so they are left out. Keep in step with ARobotArena::Build. */
	static TArray<FBlock> Blocks(const FMapDef& M);
	/** Does the straight line A - B pass through a block? A and B are (x, z, height above the floor). */
	static bool SightBlocked(const TArray<FBlock>& Solids, const FVector& A, const FVector& B);
	/** Is (x, z) within Pad metres of a block whose top is above MinHeight? */
	static bool NearBlock(const TArray<FBlock>& Solids, const FVector2D& P, float Pad, float MinHeight = 0.5f);
	/** Length in metres of the AI's route from A to B, < 0 when there is none. The grid is the one FRobotNav builds for
	 *  the arena (2.5 m cells from the ring's edge, closed outside the ring less 2.5 m and wherever a box 1.9 m to each
	 *  side, from knee to head height, touches a solid piece), searched in eight directions without cutting corners. */
	static float RouteLength(const FMapDef& M, const TArray<FBlock>& Solids, const FVector2D& A, const FVector2D& B);
};
