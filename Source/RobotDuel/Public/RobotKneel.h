// Going down on both knees (docs/ROBOT_ANIMATION.md, "Kneeling"; docs/AI.md, "Kneeling behind low cover").
//
// A walker can kneel: the thigh hangs straight down to a knee just off the ground, the shin lies back and the foot stands
// on its toe (RobotLegFit::Kneel), so the hips come down by about a third of the leg, 0.9 m on a Brawler. Everything on
// the hull comes down with them: the hit zones, the guns and the eyes. Behind a block at its waist that hides part of the
// hull a standing robot shows.
//
// It is not free. A robot that wants to kneel stops first. Going down and getting up take the frame's FKneelDef Down and
// Up seconds (0.8 s and 1 s on a Brawler), and no gun fires meanwhile. While it is down its legs hold the hull: it cannot
// walk, sidestep or turn its legs, only twist its torso. So it pays where there is time to pay: behind cover, against an
// enemy some way off; in a close fight it costs a robot its feet.
//
// FRobotKneel is the posture's clock and FRobotKneelRule the AI's choice (rd.AI.Kneel); both are pure and tested in
// RobotKneelTest.cpp. Offline only for now: the posture is not sent to the clients.
#pragma once

#include "CoreMinimal.h"

/** The posture: how far down a robot is, and which way it is going. */
struct ROBOTDUEL_API FRobotKneel
{
	/** A robot that wants to kneel goes down only below this speed over the ground (m/s): faster, it stops first. */
	static constexpr float StopMs = 0.6f;
	/** 0 standing, 1 down on both knees. */
	float T = 0.f;
	/** Going down (true) or getting up. */
	bool bGoingDown = false;

	/** One step of Dt seconds. bWant: the pilot wants to be down. bCan false (it cannot kneel now): it gets up, or stays
	 *  up. SpeedMs: over the ground. DownS, UpS: the frame's FKneelDef. */
	void Step(float Dt, bool bWant, bool bCan, float SpeedMs, float DownS, float UpS);
	/** Down or on the way: the legs hold the hull, which neither walks nor turns. */
	bool Holds() const { return T > 0.f; }
	bool IsDown() const { return T >= 1.f; }
	/** Going down or getting up: no gun fires. */
	bool InMotion() const { return T > 0.f && T < 1.f; }
	/** How far into the kneeling pose the legs and the hull are drawn, eased in and out (0..1). */
	float Weight() const { return FMath::SmoothStep(0.f, 1.f, T); }
};

/** What an AI pilot knows when it decides whether to kneel. */
struct FRobotKneelFacts
{
	/** The robot can kneel now (its frame, walker legs, both legs, on the ground, offline). */
	bool bCan = false;
	/** It is down, or on its way down. */
	bool bDown = false;
	/** Its target is in sight. */
	bool bSees = false;
	/** To its target (m); below zero: not known. */
	float DistM = -1.f;
	/** Its main gun's range (m). */
	float ReachM = 0.f;
	/** Where it stands, kneeling would hide part of its hull from the target that standing shows, and a gun would still
	 *  shoot over the cover (ARobotAIController::KneelHelps). */
	bool bHullDown = false;
	/** Its tactic holds a place: not rushing, closing, flanking, kiting, healing, fleeing or walking somewhere. */
	bool bHold = true;
	/** Seconds since the target was last in sight. */
	float UnseenS = 0.f;
	/** Seconds it has been fully down. */
	float DownS = 0.f;
};

/** When a pilot kneels and when it gets up again. */
struct ROBOTDUEL_API FRobotKneelRule
{
	/** It goes down only for a target at least this far off (m): closer, the target is round the cover before the time
	 *  paid comes back. */
	float MinM = 18.f;
	/** It gets up when the target comes this close (m) ... */
	float RiseM = 14.f;
	/** ... or has been out of sight this long (s) ... */
	float LostS = 4.f;
	/** ... or the cover stops hiding the hull once it has been down at least this long (s): a moment's doubt right after
	 *  going down does not throw away the time paid for it. */
	float SettleS = 1.5f;
	/** It also gets up when the target goes this far past its main gun's range (share of the range). */
	float BeyondReach = 1.15f;

	bool Want(const FRobotKneelFacts& F) const;
};
