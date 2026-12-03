// What a stepping leg carries below the hips, and the proof that none of it ever cuts into the leg's own foot.
//
// A walker's foot is not part of its leg. It hangs on an ankle of its own and lies flat where it was put down while
// the leg leans over it: forward and back with the stride, sideways in a strafe or on a slope, and round as the hull
// turns over a planted foot (RobotGait.h). In the swing it also tips, toes down as it peels off and toes up before it
// lands. Anything bolted to the lower leg therefore sweeps over the top of the foot, and a plate hung too low passes
// through it at every step.
//
// This file is the one description of the plates and guards on a stepping leg and of its sole. ARobotPawn::BuildModel
// builds the leg from it, and RobotLegFitTest.cpp walks every frame on every set of legs through everything the game
// does to a leg (running, braking, turning on the spot, strafing, reversing, crawling, a dash, a shove, slopes, mud)
// and checks that no plate or guard ever comes within ClearCm of the sole. docs/ROBOT_ANIMATION.md says how to keep
// it that way when a robot is designed or changed.
//
// Pure: no world, no components.
#pragma once

#include "CoreMinimal.h"

namespace RobotLegFit
{
	enum class ELegs : uint8 { Walker, Strider, Paws, Tracks, Hover };

	/** Plates and guards must stay this far (cm) from the sole in every pose the walk produces. */
	constexpr float ClearCm = 1.f;

	/** A box on a leg or on its sole: centre and size in metres, in its parent's frame (the ankle at the origin, X ahead, Z up). */
	struct FShell
	{
		FVector LocM = FVector::ZeroVector;
		FVector SizeM = FVector::ZeroVector;
		FRotator Rot = FRotator::ZeroRotator;
		/** an armour tile (ARobotPawn::AddPlate: it can be shot off, and it lies square on the leg), not a fixed guard */
		bool bTile = true;
		const TCHAR* Name = TEXT("");
	};

	/**
	 * Lowest (metres over the ankle) that a plate or guard may come on a walker's or a strider's shin. The sole is a
	 * metre long and 22 cm deep whatever the robot, and the walk leans a leg up to about 45 degrees over a planted foot
	 * (left behind as the hull runs on) and further over one in the air or on a slope: a plate on the front of the
	 * shin any lower reaches down past the top of the toes. Walk finds 0.65 to 0.69 m enough on every frame; the rest
	 * is margin. It is a height, not a share of the leg: the foot is the same size on every frame.
	 */
	constexpr float ShinFloorM = 0.72f;

	/** The sole of a stepping leg (walker, strider, paws), on its own pivot at the ankle. */
	FShell Sole(ELegs Legs);
	/**
	 * Every plate and guard on one stepping leg (Side: -1 left, +1 right), in the leg's frame. The leg's own structure
	 * (thigh, shin, the cat's strut) is left out: its foot of the shin is the ankle, and the foot is built round it.
	 * Tracks and hover pods do not step: they have none here.
	 */
	void Shells(ELegs Legs, bool bAegis, float HipM, float Side, TArray<FShell>& Out);

	/**
	 * How a leg and its sole are drawn. UpInParent: the leg's axis from foot to hip, in the frame of the leg's parent
	 * (whose rotation is ParentRot); SoleWorld: how the sole lies in the world. Out: the leg's rotation in its parent,
	 * and the sole's rotation under the leg.
	 */
	void Pose(const FVector& UpInParent, const FQuat& ParentRot, const FQuat& SoleWorld, FQuat& Lean, FQuat& SoleInLeg);

	/**
	 * The gap (cm) between a shell on the leg and the sole turned by SoleInLeg about the ankle: below zero, the depth it
	 * cuts in. (Separating-axis test on the two boxes: above zero it is a gap along some axis, so they do not touch.)
	 */
	float Gap(const FShell& OnLeg, const FShell& SoleBox, const FQuat& SoleInLeg);

	/** A robot as the walk sees it. */
	struct FBuild
	{
		ELegs Legs = ELegs::Walker;
		bool bAegis = false;
		/** hip height, hull width and depth (m) */
		float HipM = 2.4f, WidthM = 2.f, DepthM = 1.8f;
		/** the legs' top speed (m/s), acceleration (m/s2), turn rate (deg/s), sidestep share and grip (RobotDuelData.json, legs) */
		float TopMs = 9.f, AccMs2 = 14.f, TurnDegS = 105.f, Strafe = 0.45f, Grip = 7.f;
	};

	struct FFit
	{
		/** the smallest gap (cm) between any plate or guard and the sole; below zero it cut in */
		float GapCm = 1.e9f;
		/** the most the leg leaned over its sole (deg) */
		float LeanDeg = 0.f;
		const TCHAR* Shell = TEXT("");
		const TCHAR* Move = TEXT("");
		int32 Frames = 0;
	};

	/**
	 * Walk the robot through every move the game makes (several paces, frame rates, grounds and slopes), pose its legs
	 * each frame as ARobotPawn::UpdateGait does, and report the closest any plate or guard came to the sole. Only: check
	 * these shells (on both legs) instead of the robot's own.
	 */
	FFit Walk(const FBuild& Build, const TArray<FShell>* Only = nullptr);
}
