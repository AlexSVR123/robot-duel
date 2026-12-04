// Muzzle flashes (RobotMuzzleFlash.cpp). A real flash is not a ball of light: it is a short tongue of burning gas out
// of the bore with a few uneven petals round it (a star seen from the front), gone within a frame or two, a little
// different every shot, and it leaves a wisp of smoke. Powder guns draw it from the turbulent flame cards
// (M_RD_FlowFlameV3), so every petal has a torn edge and its own shape; energy guns, which burn nothing, throw a spiky
// corona of thin rays instead. Nothing here is round. Everything is drawn locally: no network event of its own (the
// callers' muzzle events already reach every machine) and no sensor-blocking smoke.
#pragma once

#include "CoreMinimal.h"

class ARobotFxHost;

/** What one gun's flash looks like before the per-shot variation. Sizes in metres, life in seconds. */
struct ROBOTDUEL_API FRobotMuzzleFlash
{
	FLinearColor Color = FLinearColor(1.f, 0.74f, 0.38f);
	/** The central tongue along the bore. */
	float Length = 0.45f;
	/** Width of a flame card; the flame drawn on it is about half as wide. */
	float Width = 0.2f;
	/** Petals round the tongue (one more or one fewer at random each shot), PetalAngle degrees off the bore. */
	int32 Petals = 4;
	float PetalAngle = 50.f;
	/** A petal's length as a share of the tongue's. */
	float PetalLength = 0.55f;
	/** Muzzle-brake ports in the muzzle's frame (X along the bore, Y to the right, Z up), each throwing a jet PortLength long. */
	TArray<FVector, TInlineAllocator<4>> Ports;
	float PortLength = 0.f;
	float Bright = 7.f;
	float Life = 0.05f;
	/** 0 no smoke .. 1 a heavy gun's puff. */
	float Smoke = 0.5f;
	/** The gun's own velocity (m/s), so the flash stays on the muzzle of a robot on the move. */
	FVector Carry = FVector::ZeroVector;
};

namespace RobotMuzzleFlash
{
	/** One flame card of a shot: its axis out of the muzzle, size, brightness and life. */
	struct FCard
	{
		FVector Axis = FVector::ForwardVector;
		float Length = 0.f, Width = 0.f, Bright = 0.f, Life = 0.f;
		/** How far ahead of the muzzle the card's root sits (m). */
		float Root = 0.f;
		/** 0 the tongue, 1 its white-hot inner core, 2 a petal, 3 a brake jet. */
		uint8 Part = 0;
	};

	/** The shape of one shot, chosen afresh: a weak or strong flash, the tongue's length, the petals' count, roll,
	 *  angles and lengths, the brake jets. Pure numbers (tested in RobotMuzzleFlashTest.cpp). */
	ROBOTDUEL_API void Plan(const FRobotMuzzleFlash& F, const FVector& Dir, FRandomStream& Rng, TArray<FCard>& Out);

	/** A powder gun's flash at the muzzle O, firing along Dir: flame cards and a wisp of smoke. */
	ROBOTDUEL_API void Draw(const UObject* W, const FVector& O, const FVector& Dir, const FRobotMuzzleFlash& F);

	/** An energy gun's discharge: Rays thin rays of uneven length (up to SizeM) mostly forward, a new pattern each shot. */
	ROBOTDUEL_API void Corona(const UObject* W, const FVector& O, const FVector& Dir, const FLinearColor& Color, float SizeM, int32 Rays, float Life, float Bright, const FVector& Carry = FVector::ZeroVector);

	/** One turbulent flame card from Root along Axis (Length grows by half while it fades). False when the flame
	 *  material is missing, in which case nothing was drawn. */
	ROBOTDUEL_API bool Card(ARobotFxHost* H, const FVector& Root, const FVector& Axis, float Length, float Width, const FLinearColor& C0, const FLinearColor& C1, float Life, const FVector& Carry = FVector::ZeroVector);

	/** A plain powder gun's flash, sized by its recoil kick (0 a light machine gun .. 1 a heavy cannon). */
	ROBOTDUEL_API FRobotMuzzleFlash ForKick(float Kick);

	/** The gun's velocity when W is the robot that fired (m/s), else zero. */
	ROBOTDUEL_API FVector CarryOf(const UObject* W);
}
