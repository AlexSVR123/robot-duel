// How a walking robot puts its feet down.
//
// A foot that is on the ground belongs to the ground: it is kept at one spot of the world (and at one heading) while
// the hull travels and turns over it, and the leg is then drawn from that spot up to the hip. Nothing is worked out
// from the hull's speed, so a planted foot cannot drift when the robot speeds up, brakes, turns, is shoved, stops,
// or (online) is moved by the network. On asphalt, concrete, brick, metal and wood that is the whole story.
//
// Soft and slick ground gives a little, and by how much depends on the ground (FRobotFootingDef):
//   - a foot coming down skids on a few centimetres before it bites (more when the robot is braking);
//   - a foot pushing off slips back as its leg drives the robot on (more when the robot is speeding up);
//   - a foot the hull turns over is twisted round part of the way.
// What it slid through is reported when the foot leaves the ground, so the print can be drawn smeared the same way.
//
// The walk itself: two groups of feet half a cycle apart (a biped's two legs; a quadruped's diagonals, a trot). The
// cycle is driven by the ground the hips cover, not by time, so the stride always matches the travel. A swinging foot
// is carried from where it left the ground to where its hip will need it; that spot is corrected all the way down.
// When the robot stops, the foot in the air finishes its step under its hip, and a foot left far from its hip takes
// one more step to stand square. A foot the hull has outrun steps at once instead of being dragged.
//
// Pure: no world, no components (ARobotPawn::UpdateGait feeds it and poses the legs; RobotGaitTest.cpp walks it).
#pragma once

#include "CoreMinimal.h"

/** How the ground holds a foot. */
enum class ERobotFooting : uint8 { Firm, Turf, Mud, Sand, Snow, Ice };

/** What one kind of ground lets a foot do. Lengths are for a sole one metre long under a middling robot. */
struct FRobotFootingDef
{
	/** cm a landing foot skids on before it holds */
	float SkidCm = 0.f;
	/** cm a foot slips back while it pushes off */
	float PushCm = 0.f;
	/** share of the hull's turn that a planted foot is twisted along with */
	float Twist = 0.f;
	/** seconds the landing skid takes to die */
	float SkidSec = 0.1f;
	/** soft enough to keep the shape of what stood on it */
	bool bPrint = false;

	static const FRobotFootingDef& Of(ERobotFooting Footing);
	static const TCHAR* Name(ERobotFooting Footing);
};

/** The map, as far as a foot cares. */
struct FRobotGaitGround
{
	virtual ~FRobotGaitGround() {}
	/** world cm of the ground at At (world cm) */
	virtual float Height(const FVector2D& At) const = 0;
	virtual ERobotFooting Footing(const FVector2D& At) const = 0;
};

struct FRobotGaitFoot
{
	// ---- the build
	/** the spot under its hip, in the hull's frame (cm) */
	FVector2D Rest = FVector2D::ZeroVector;
	/** which half of the cycle it swings in: group 0 lands as the phase wraps, group 1 half a cycle later */
	int32 Group = 0;

	// ---- where it is drawn (world cm, radians)
	FVector2D Pos = FVector2D::ZeroVector;
	/** height of the sole: the ground while it is down, above it in the swing */
	float Z = 0.f;
	float Yaw = 0.f;
	/** toes down (below zero) as it peels off, toes up before the heel comes down */
	float Pitch = 0.f;
	bool bDown = true;

	// ---- the contact in hand
	ERobotFooting Footing = ERobotFooting::Firm;
	/** where it stood when the landing skid had died and before it pushed off */
	FVector2D Skidded = FVector2D::ZeroVector, Pushed = FVector2D::ZeroVector;
	FVector2D SkidLeft = FVector2D::ZeroVector;
	float PushPlan = 0.f, PushDone = 0.f, Twisted = 0.f;

	// ---- the swing in hand
	FVector2D From = FVector2D::ZeroVector;
	/** Swing: 0 as it leaves the ground .. 1 as it lands; Swing0: where in its turn it left (a late start is a shorter step) */
	float FromZ = 0.f, FromYaw = 0.f, Swing = 0.f, Swing0 = 0.f, LiftCm = 0.f;
	/** stepping out of turn (the hull outran it), on a clock of its own */
	bool bFree = false;
	/** carried under the hull: in the air, or a wreck */
	bool bHang = false;

	// ---- its hip (world cm), the way it is travelling, how fast (cm/s)
	FVector2D Hip = FVector2D::ZeroVector, Dir = FVector2D(1.f, 0.f);
	float Speed = 0.f;
};

struct FRobotGaitEvent
{
	enum EKind : uint8 { Land, Lift };
	EKind Kind = Land;
	int32 Foot = 0;
	/** Land: where it came down. Lift: where it had stood (after its landing skid, before it pushed off). World cm. */
	FVector2D Pos = FVector2D::ZeroVector;
	float Z = 0.f, Yaw = 0.f;
	ERobotFooting Footing = ERobotFooting::Firm;
	/** Land: how far it is about to skid (world cm). Lift: how far it did. */
	FVector2D Skid = FVector2D::ZeroVector;
	/** Lift: how far it slipped back pushing off (world cm), and how far it was twisted round (radians) */
	FVector2D Push = FVector2D::ZeroVector;
	float Twist = 0.f;
	/** a step (not a foot taken up for a leap or set down after one) */
	bool bStride = true;
};

struct FRobotGait
{
	static constexpr int32 MaxFeet = 4;
	static constexpr int32 MaxEvents = 16;

	struct FInput
	{
		/** the hull's origin as it is drawn: on the ground under the hips, world cm */
		FVector Hull = FVector::ZeroVector;
		/** radians */
		float Yaw = 0.f;
		float Dt = 0.f;
		/** fit to walk (false: it stands where it is) */
		bool bWalk = true;
		/** in the air or a wreck: the legs hang under the hips */
		bool bHang = false;
	};

	// ---- the build
	int32 NumFeet = 0;
	FRobotGaitFoot Feet[MaxFeet];
	/** leg length, hip to sole (cm) */
	float HipCm = 240.f;
	/** how far the sole reaches ahead of and behind the ankle (cm): bounds how far it can tip in the swing */
	float ToeCm = 65.f, HeelCm = 35.f;
	/** scales every slip: 1 for a middling robot, more for a heavy one */
	float SlipK = 1.f;

	void Setup(float InHipCm, float InToeCm, float InHeelCm, float InSlipK);
	void AddFoot(const FVector2D& RestCm, int32 Group);
	/** Stand square at the next Update (a new model, a respawn). */
	void Reset() { bInit = false; }

	void Update(const FInput& In, const FRobotGaitGround& Ground);

	// ---- the result
	/** 0..1; group 0's feet land as it wraps, group 1's as it passes one half */
	float Phase = 0.f;
	/** 0 standing .. 1 walking */
	float Weight = 0.f;
	/** height of the hips over the hull's origin (cm): the legs are stiff, so the body rides down over a reaching leg */
	float BodyCm = 240.f;
	/** footfalls a second at this pace */
	float StepsPerSec = 0.f;
	/** seconds a swing takes at this pace */
	float SwingSec = 0.3f;
	/** ground speed of the fastest hip (cm/s, smoothed) */
	float Speed = 0.f;
	int32 NumEvents = 0;
	FRobotGaitEvent Events[MaxEvents];

	/** The half stride (cm) a robot of this leg length takes at Speed (cm/s). */
	static float HalfStride(float HipCm, float SpeedCmS);
	/** The longest a swing may last (s): long legs swing slower. */
	static float SwingMaxSec(float HipCm);
	/** Furthest a planted foot may be from its hip (cm) before it steps out of turn. */
	float ReachMaxCm() const { return HipCm * 0.72f; }

private:
	bool bInit = false, bGo = false;
	FVector PrevHull = FVector::ZeroVector, StepHull = FVector::ZeroVector;
	/** set by Step: the share of it after which the first foot was due to lift or land (0: none was passed) */
	float Cut = 0.f;
	float PrevYaw = 0.f, StepYaw = 0.f, Accel = 0.f, Duty = 1.f, Idle = 0.f;
	int32 Settle = INDEX_NONE;

	void Stand(const FInput& In, const FRobotGaitGround& Ground);
	void Advance(const FVector& Hull, float Yaw, float Dt, const FInput& In, const FRobotGaitGround& Ground, int32 Depth);
	void Step(const FVector& Hull, float Yaw, float Dt, const FInput& In, const FRobotGaitGround& Ground);
	FVector2D Aim(const FRobotGaitFoot& F, float Aref, float SwingMax, float Win) const;
	void Carry(FRobotGaitFoot& F, float Aref, float SwingMax, float Win, float Yaw, const FRobotGaitGround& Ground);
	void Pose(FRobotGaitFoot& F, const FVector2D& Target, float Yaw, const FRobotGaitGround& Ground);
	void Body(const FVector& Hull, float Dt);
	void LiftFoot(int32 I, bool bStride);
	void LandFoot(int32 I, const FVector2D& At, float Yaw, const FRobotGaitGround& Ground, bool bStride);
	void Emit(const FRobotGaitEvent& E) { if (NumEvents < MaxEvents) Events[NumEvents++] = E; }
	/** The phase at which group G lands (1 = the wrap). */
	static float LandPhase(int32 G) { return G == 0 ? 1.f : 0.5f; }
};
