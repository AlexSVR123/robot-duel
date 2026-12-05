// Pilot rank insignia and match award badges for the results table (issue #161), drawn with lines and filled shapes
// on the canvas so they stay sharp at any UI scale. Every design sits in a 30 x 30 square, written as SVG path data
// (M, L, H, V, C, Q, A, Z, absolute coordinates): steel chevrons for the first ranks, bronze chevrons with rockers for
// the sergeants, silver bars for the junior officers, rhombi for the senior officers, gold stars for the generals and
// wings for the aces. An award is a ring in its metal (bronze I, silver II, gold III) around its glyph.
#pragma once

#include "CoreMinimal.h"
#include "RobotMatchScore.h"

class UCanvas;

struct ROBOTDUEL_API FRobotInsignia
{
	/** Pilot rank 0..20 in a square of side Size at X, Y (top left). A rank past the ladder draws the top insignia. */
	static void Rank(UCanvas& Canvas, int32 Rank, float X, float Y, float Size, float Alpha = 1.f);
	/** A match award: a ring in the metal of its tier and the award's glyph. */
	static void Award(UCanvas& Canvas, ERobotMatchAward Kind, int32 Tier, float X, float Y, float Size, float Alpha = 1.f);
	/** Bronze, silver or gold by tier; MVP and Immortal are gold, the other awards without tiers silver. */
	static FLinearColor AwardColor(ERobotMatchAward Kind, int32 Tier);
	/** A chip for a robot the AI flies, where a person's rank would be. The caller writes the AI's level beside it. */
	static void Bot(UCanvas& Canvas, float X, float Y, float Size, const FLinearColor& Color);
	/** The green arrow of a rank gained in this match. */
	static void Promoted(UCanvas& Canvas, float X, float Y, float Size);
	static FLinearColor PromotedColor();
	/** A filled disc of radius R around Cx, Cy: the medal under the first three places. */
	static void Disc(UCanvas& Canvas, float Cx, float Cy, float R, const FLinearColor& Color);
	/** Path data to polylines; false when it holds anything else. For the designs above and their test. */
	static bool ParsePath(const TCHAR* Path, TArray<TArray<FVector2D>>& OutLines, TArray<bool>& OutClosed);
	/** Triangles that fill a simple polygon (ear clipping), as indices into Points; empty when it has no area. */
	static TArray<int32> Triangulate(const TArray<FVector2D>& Points);
};
