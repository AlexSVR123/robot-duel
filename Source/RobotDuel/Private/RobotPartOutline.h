// Screen-space contour of a selected robot part: the outer boundary of its pieces' convex silhouettes.
//
// Pure geometry, shared by the HUD and the native tests. Nothing here reads the world: the caller
// projects the pieces and decides what is occluded.
#pragma once

#include "CoreMinimal.h"

namespace RobotPartOutline
{
	/** A contour vertex: its canvas position and the world point it stands for (occlusion tests only). */
	struct FPoint
	{
		FVector2D Screen = FVector2D::ZeroVector;
		FVector World = FVector::ZeroVector;
	};

	struct FLoop
	{
		TArray<FPoint> Points;
		bool bClosed = true;
	};

	/** Shoelace area. Positive for the winding Hull returns; a hole in a union comes out negative. */
	double Area(const TArray<FPoint>& Polygon);
	/** Convex hull, wound so that Area is positive. Fewer than three distinct points give an empty hull. */
	TArray<FPoint> Hull(TArray<FPoint> Points);
	/** Moves every edge of a hull outwards by Pixels. Sharp corners are cut instead of growing a spike. */
	TArray<FPoint> Grow(const TArray<FPoint>& Convex, double Pixels);
	/**
	 * Outer boundary of the union of hulls. Pieces that only touch must be grown first, so that they
	 * overlap. Holes between pieces and specks smaller than MinArea are dropped.
	 */
	TArray<FLoop> Union(const TArray<TArray<FPoint>>& Convex, double MinArea = 16.);
	/** Merges edges shorter than MinEdge into one corner: steps of a pixel or two read as noise, not shape. */
	FLoop Weld(const FLoop& Loop, double MinEdge);
	/** Replaces each corner by a short curve, so that line joins stay smooth at any width. */
	FLoop Round(const FLoop& Loop, double Radius);
	/** Inserts points until no span is longer than Step. */
	FLoop Resample(const FLoop& Loop, double Step);
}
