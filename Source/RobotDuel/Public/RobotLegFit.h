// How a stepping leg is built and posed, and the proof that it keeps out of its own foot and out of the hull.
//
// A walker's foot is not part of its leg. It hangs on an ankle of its own and lies flat where it was put down while
// the leg leans over it: forward and back with the stride, sideways in a strafe or on a slope, and round as the hull
// turns over a planted foot (RobotGait.h). In the swing it also tips, toes down as it peels off and toes up before it
// lands. Anything bolted to the lower leg therefore sweeps over the top of the foot, and a plate hung too low passes
// through it at every step.
//
// The hip does not move on the hull. The walk lets the body ride down over a reaching leg and lifts the other foot
// off the ground, so the foot is often much closer to its hip than the leg is long. A stiff leg then ran up into the
// hull, by up to a metre in hard moves. So the leg bends: a thigh hangs from the hip and a shin stands on the ankle,
// and the knee between them folds as far as it must for the top of the thigh to stay on the hip.
//
// This file is the one description of a stepping leg: its bones, knee, plates, guards and sole, and its pose.
// ARobotPawn::BuildModel builds the leg from it and ARobotPawn::UpdateGait poses it. RobotLegFitTest.cpp walks every
// frame on every set of legs through everything the game does to a leg (running, braking, turning on the spot,
// strafing, reversing, crawling, a dash, a shove, slopes, mud) and checks that no plate or guard comes within ClearCm
// of the sole, that plates above and below the knee never cut into each other, that the top of the leg stays on its
// hip, and that nothing on the leg rises into the hull further than HipRoomM. docs/ROBOT_ANIMATION.md says how to
// keep it that way when a robot is designed or changed.
//
// Pure: no world, no components.
#pragma once

#include "CoreMinimal.h"

namespace RobotLegFit
{
	enum class ELegs : uint8 { Walker, Strider, Paws, Tracks, Hover };

	/** Plates and guards must stay this far (cm) from the sole, and from the plates across the knee, in every pose the walk produces. */
	constexpr float ClearCm = 1.f;

	/** The top of the leg must stay this close (cm) to its hip whenever the foot is within the leg's reach. */
	constexpr float HipHoldCm = 0.5f;

	/**
	 * How far (m) anything on a stepping leg may rise above the hip (the underside of the hull) in any pose the walk
	 * produces. The thigh turns about the hip as the knee folds, so the corners at the top of the thigh, and of the
	 * plates on it, swing up at the front, the back or the side: about 0.2 m in a run on flat ground, 0.38 m in the
	 * hardest moves on a slope. A hull must leave this much room over each hip (a hip well, an open waist or a hip
	 * drum the thigh turns in); docs/ROBOT_ANIMATION.md says where. A stiff leg rose 0.7 to 1.45 m.
	 */
	constexpr float HipRoomM = 0.40f;

	/** A box on a leg or on its sole: centre and size in metres, in the straight leg's frame (the ankle at the origin, X ahead, Z up). */
	struct FShell
	{
		FVector LocM = FVector::ZeroVector;
		FVector SizeM = FVector::ZeroVector;
		FRotator Rot = FRotator::ZeroRotator;
		/** an armour tile (ARobotPawn::AddPlate: it can be shot off, and it lies square on the leg), not a fixed guard */
		bool bTile = true;
		/** rides on the thigh, above the knee (still placed in the straight leg's frame); otherwise on the shin */
		bool bThigh = false;
		const TCHAR* Name = TEXT("");
	};

	/**
	 * Lowest (metres over the ankle) that a plate or guard may come on a walker's or a strider's shin. The sole is a
	 * metre long and 22 cm deep whatever the robot, and the shin leans over it as the hull runs on and as the knee
	 * folds forward: up to about 75 degrees with the foot in the air, on a slope or in a hard sidestep. A plate on the
	 * front or the side of the shin any lower reaches down past the top of the foot. It is a height, not a share of
	 * the leg: the foot is the same size on every frame.
	 */
	constexpr float ShinFloorM = 0.75f;

	/** Where a stepping leg bends. */
	struct FKnee
	{
		/** height of the knee over the ankle on a straight leg (m) */
		float AtM = 1.25f;
		/** +1: the knee goes ahead of the leg as it folds (a person's), -1: behind it (a cat's hock) */
		float Way = 1.f;
		/** least gap (m) a plate keeps from the knee, above and below it */
		float GapM = 0.02f;
	};
	FKnee Knee(ELegs Legs, float HipM);

	/** The sole of a stepping leg (walker, strider, paws), on its own pivot at the ankle. */
	FShell Sole(ELegs Legs);
	/**
	 * The leg's own structure: the thigh and the shin (walker, strider) or the upper and lower leg of a paw. Built as
	 * the frame's leg meshes, or as boxes where those are missing. The thigh's top and the shin's foot are the hip and
	 * the ankle: the hull and the foot are built round them.
	 */
	void Bones(ELegs Legs, float HipM, TArray<FShell>& Out);
	/**
	 * Every plate and guard on one stepping leg (Side: -1 left, +1 right), in the straight leg's frame. Tracks and
	 * hover pods do not step: they have none here.
	 */
	void Shells(ELegs Legs, bool bAegis, float HipM, float Side, TArray<FShell>& Out);

	/** How a leg is drawn in one frame. */
	struct FPose
	{
		/** the leg pivot's rotation in its parent: the shin, from the ankle up to the knee */
		FQuat Shin = FQuat::Identity;
		/** the thigh's rotation under the shin, about the knee (a turn about the knee's own axis, the leg's Y) */
		FQuat Thigh = FQuat::Identity;
		/** the sole's rotation under the shin */
		FQuat Sole = FQuat::Identity;
		/** how far the knee is folded from straight (deg) */
		float BendDeg = 0.f;
		/** how far the top of the thigh ended from the hip (cm): only above zero when the foot is out of the leg's reach */
		float HipGapCm = 0.f;
	};

	/**
	 * Pose a leg as a thigh and a shin. FootToHipCm: from the ankle to the hip, in the frame of the leg's parent
	 * (whose rotation is ParentRot, and whose X is the hull's forward); SoleWorld: how the sole lies in the world.
	 * The knee folds in the plane of the leg and the hull's forward (behind it for Way -1).
	 */
	FPose Pose(const FVector& FootToHipCm, float HipCm, const FKnee& Knee, const FQuat& ParentRot, const FQuat& SoleWorld);

	/** Where a shell sits in the shin's frame (cm), and how it is turned, for a pose. */
	void Place(const FShell& Sh, const FKnee& Knee, const FPose& P, FVector& LocCm, FQuat& Rot);

	/**
	 * The gap (cm) between two boxes, centres and rotations in one frame: below zero, the depth one cuts into the other.
	 * (Separating-axis test: above zero it is a gap along some axis, so they do not touch.)
	 */
	float Gap(const FVector& LocA, const FQuat& RotA, const FVector& SizeA, const FVector& LocB, const FQuat& RotB, const FVector& SizeB);
	/** The gap (cm) between a shell on a straight leg and the sole turned by SoleInLeg about the ankle. */
	float Gap(const FShell& OnLeg, const FShell& SoleBox, const FQuat& SoleInLeg);

	/** Down on both knees, kneeling, nothing on the leg may come closer to the ground than this (cm). */
	constexpr float KneelFloorCm = 2.f;
	/** How high (cm) the foot is lifted half way down, so that it steps back to its kneeling place instead of sliding there. */
	constexpr float KneelLiftCm = 6.f;

	/**
	 * Down on both knees (docs/ROBOT_ANIMATION.md, "Kneeling"). The thigh hangs straight down from the hip to a knee just
	 * off the ground, the shin lies back from the knee to the ankle and the foot stands on its toe, heel up: the way a
	 * jointed leg with a forward knee and a long flat foot gets low, where a person's squat would push the knee out past
	 * the toe. Kneel finds it for one robot by search over the foot's tilt and the knee's height: the lowest hip at which
	 * no bone, plate or guard of the leg comes within KneelFloorCm of the ground. Positions are in the hull's frame, from
	 * the hip down: X ahead, Z up, the ground at Z 0.
	 */
	struct FKneelPose
	{
		/** walkers only: a strider's raked bones and a cat's hock fold another way */
		bool bCan = false;
		/** how far the hips come down (cm) */
		float DropCm = 0.f;
		/** the ankle: behind the hip and over the ground (cm) */
		float BackCm = 0.f, AnkleUpCm = 0.f;
		/** the sole stands on its toe: tilted toe down (deg), the toe this far ahead of the ankle (cm) */
		float ToeDownDeg = 0.f, ToeCm = 0.f;
		/** the knee's axis over the ground (cm) and how far it is folded (deg) */
		float KneeCm = 0.f, BendDeg = 0.f;
		/** the lowest any bone, plate or guard of the leg comes over the ground (cm), and which */
		float LowCm = 0.f;
		const TCHAR* LowPart = TEXT("");
	};
	FKneelPose Kneel(ELegs Legs, bool bAegis, float HipM);

	/** Part way down (K: 0 standing, 1 kneeling): the hips come down and the ankle goes back as the sole rolls onto its
	 *  toe, the toe kept on the ground (lifted KneelLiftCm half way, a step back rather than a slide). */
	struct FKneelStep
	{
		float DropCm = 0.f, BackCm = 0.f, AnkleUpCm = 0.f, ToeDownDeg = 0.f;
	};
	FKneelStep KneelAt(const FKneelPose& Pose, float K);

	/** A robot as the walk sees it. */
	struct FBuild
	{
		ELegs Legs = ELegs::Walker;
		bool bAegis = false;
		/** hip height, hull width and depth (m) */
		float HipM = 2.4f, WidthM = 2.f, DepthM = 1.8f;
		/** the legs' top speed (m/s), acceleration (m/s2), turn rate (deg/s), sidestep share and grip (RobotDuelData.json, legs) */
		float TopMs = 9.f, AccMs2 = 14.f, TurnDegS = 105.f, Strafe = 0.45f, Grip = 7.f;
		/** pose the leg as one stiff rod from the foot towards the hip, the way legs were drawn before they had knees */
		bool bStiff = false;
	};

	struct FFit
	{
		/** the smallest gap (cm) between any plate or guard and the sole; below zero it cut in */
		float GapCm = 1.e9f;
		/** the smallest gap (cm) between a plate or guard above the knee and one below it */
		float KneeGapCm = 1.e9f;
		/** the furthest the top of the leg came from its hip (cm) while the foot was within reach */
		float HipGapCm = 0.f;
		/** the highest anything on the leg rose above the hip (cm): what the hull must leave room for */
		float HipRiseCm = -1.e9f;
		/** the most the shin leaned over its sole, the thigh turned from the hull's upright, and the knee folded (deg) */
		float LeanDeg = 0.f, ThighDeg = 0.f, BendDeg = 0.f;
		const TCHAR* Shell = TEXT("");
		const TCHAR* Move = TEXT("");
		const TCHAR* KneeShells[2] = { TEXT(""), TEXT("") };
		const TCHAR* KneeMove = TEXT("");
		const TCHAR* HipPart = TEXT("");
		const TCHAR* HipMove = TEXT("");
		int32 Frames = 0;
	};

	/**
	 * Walk the robot through every move the game makes (several paces, frame rates, grounds and slopes), pose its legs
	 * each frame as ARobotPawn::UpdateGait does, and report how close any plate or guard came to the sole and to the
	 * plates across the knee, how far the top of the leg came from its hip, and how high the leg rose into the hull.
	 * Only: check these shells (on both legs) instead of the robot's own.
	 */
	FFit Walk(const FBuild& Build, const TArray<FShell>* Only = nullptr);
}
