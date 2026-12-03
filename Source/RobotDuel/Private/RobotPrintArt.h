// The shape a foot leaves in soft ground, as a height field: painted for ARobotScars::AddPrint (RobotPrints.cpp).
//
// A foot that stood still leaves its own shape: the pressed floor with the tread standing in it, a short wall, and the
// rim of ground squeezed out round it. A foot that slid leaves what it swept:
//   - a landing skid: a shallow trough from where it first touched to where it came to rest, scored along the slide,
//     and the ground it pushed ahead of itself piled up in front of the toes;
//   - a push-off: the print scraped back over, its tread rubbed out but for the strip the toes left last, and what the
//     foot kicked back heaped behind the heel;
//   - a twist: the print fanned out round the ankle.
// Pure (no engine objects), so the shapes are tested without a world.
#pragma once

#include "CoreMinimal.h"

namespace RobotPrintArt
{
	/** How the foot moved while it stood, in the print's own frame (cm; +X = toward the toes, radians). */
	struct FSmear
	{
		/** from where it touched to where it came to rest */
		FVector2D Skid = FVector2D::ZeroVector;
		/** from where it rested to where it left the ground */
		FVector2D Push = FVector2D::ZeroVector;
		/** how far it was turned on the spot before it left (the print is drawn as it was at the end) */
		float Twist = 0.f;
		bool IsNone() const { return Skid.IsZero() && Push.IsZero() && Twist == 0.f; }
	};

	/** 0 = a walker's sole (heel block, sole, two toe plates), 1 = a feline pad with four toes. */
	constexpr int32 KindSole = 0, KindPad = 1;

	/** Half size (cm) of the picture of an unsmeared print of this kind; the foot's ankle is AnkleCm behind its centre. */
	void Extent(int32 Kind, float& HalfAlongCm, float& HalfAcrossCm, float& AnkleCm);

	/**
	 * Rounds a smear to one of a few steps (so that prints share pictures) and gives the margin (cm) the picture
	 * needs round the plain print to hold what was swept. Slides too small to see come out as none.
	 */
	FSmear Quantize(const FSmear& In, float& MarginCm);

	struct FPicture
	{
		int32 Size = 0;
		/** cm of ground from the picture's centre to its edge, along and across */
		float HalfAlongCm = 0.f, HalfAcrossCm = 0.f;
		/** -1 = pressed to the full depth .. 0 = untouched ground .. above 0 = piled up */
		TArray<float> Height;
		/** 0..1 how much of the ground's own look the print replaces */
		TArray<float> Cover;
		/** 0..1 shade of the print's colour (packed ground darker, loose ground paler) */
		TArray<float> Shade;
	};

	/** Paints a print of Kind with this smear into Size x Size texels (row = across, column = along, heel first). */
	void Paint(int32 Kind, const FSmear& Smear, float MarginCm, int32 Size, FPicture& Out);
}
