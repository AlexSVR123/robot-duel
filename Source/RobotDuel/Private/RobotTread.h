// What a robot's running gear sounds like and what it leaves on the ground.
//
// A footfall is played in layers, each tuned by the robot that makes it (clips: Tools/make_step_sounds.py):
//   leg_servo_<legs>      the actuator carrying the leg through its swing
//   step_mech_<legs>      the foot landing in stages (heel or claw, sole, toes) and its damper breathing
//   step_<ground>_<l|m|h> what the ground answers: hard, soil, snow or metal, for a light, middle or heavy machine
// Under them runs hum_<reactor>, and tracks / hover pods have a loop of their own instead of steps.
// Weight sets how loud, how low and how far; the frame retunes every layer a little, so no two builds sound alike.
// On soil, sand and snow, feet and tracks leave prints (ARobotScars::AddPrint). Soft and slick ground also lets a
// foot slide a little (RobotGait.h): where it does, it throws up what it slid through, and its print is smeared to match.
// All of it is made on each machine for itself; nothing is sent over the network.
#pragma once

#include "CoreMinimal.h"
#include "RobotGait.h"

class ARobotPawn;
enum class ERobotImpactSurface : uint8;

/** What a foot comes down on, as far as its sound goes. */
enum class ERobotGround : uint8 { Hard, Soil, Snow, Metal };

/** The numbers behind every layer. Pure (tested without a world); the same as class Mix in Tools/make_step_sounds.py. */
struct FRobotTreadMix
{
	struct FLayer { float Vol = 0.f, Pitch = 1.f, RangeM = 0.f; };

	/** 0 for a 20 t machine .. 1 for one of 90 t and more. */
	static float MassK(float MassT);
	/** Which bank of ground clips: "l" under 38 t, "m" under 60 t, "h" above. */
	static const TCHAR* Weight(float MassT);
	/** 0..1: where MassT sits inside its weight class. */
	static float Within(float MassT);
	/** Each frame is tuned a little differently: 0.94 .. 1.06, always the same for the same frame. */
	static float Voice(const FString& Chassis);
	/** A quick patter is quieter per step than a slow tread. */
	static float CadenceGain(float StepsPerSec);
	static ERobotGround Ground(ERobotImpactSurface Surface);
	static const TCHAR* GroundName(ERobotGround Ground);
	/** Soft enough to keep the shape of a foot. */
	static bool TakesPrint(ERobotImpactSurface Surface);
	/**
	 * How ground of this make holds a foot. Asphalt, concrete, brick, metal, wood and glass hold it fast. Soil is turf
	 * unless it is loose sand (bSandy) or mostly bare, wet earth (Mud01 from 0.5 up).
	 */
	static ERobotFooting Footing(ERobotImpactSurface Surface, bool bSandy, float Mud01);
	/** The clip family of a leg type: walker, strider or paws (anything unknown walks like a walker). */
	static const TCHAR* LegsName(const FString& Legs);

	static FLayer GroundLayer(float MassT, const FString& Chassis, float StepsPerSec);
	static FLayer MechLayer(float MassT, const FString& Chassis, float StepsPerSec);
	static FLayer ServoLayer(float MassT, const FString& Chassis, const FString& Legs, float SwingSec);
	/** Load 0 = standing, 1 = flat out. */
	static FLayer HumLayer(float MassT, const FString& Chassis, float Load);
	/** Tracks or hover pods; Speed01 = share of top speed. Vol 0 = this running gear has no loop. */
	static FLayer GearLayer(float MassT, const FString& Chassis, const FString& Legs, float Speed01);
};

struct FRobotTread
{
	/** How the ground under Foot (world cm) holds a foot. Firm where nobody is watching (a dedicated server) and on another machine. */
	static ERobotFooting FootingAt(const ARobotPawn& Robot, const FVector& Foot);
	/** A foot has just come down at Foot (world cm). StepsPerSec counts both legs; Gain below 1 for a careful half step. */
	static void Footfall(ARobotPawn& Robot, const FVector& Foot, float StepsPerSec, float Gain = 1.f);
	/** A foot has come down on ground that lets it skid on (Land.Skid): the dirt or snow it ploughs up ahead of itself. */
	static void Skid(ARobotPawn& Robot, const FRobotGaitEvent& Land);
	/** A foot has left the ground: the print it leaves on soft ground, smeared the way it slid, and what it kicked back pushing off. */
	static void Print(ARobotPawn& Robot, const FRobotGaitEvent& Lift, bool bPad);
	/** The leg whose foot is at Foot has just left the ground and will be in the air for SwingSec. */
	static void Swing(ARobotPawn& Robot, const FVector& Foot, float SwingSec);
	/** Once a frame: the reactor's hum, the noise of tracks or pods, and the ruts tracks press into soft ground.
	 *  Feet = where the two legs (tracks, pods) meet the ground, world cm. */
	static void Drive(ARobotPawn& Robot, float Dt, const FVector Feet[2]);
};
