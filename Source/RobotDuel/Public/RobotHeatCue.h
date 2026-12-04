// Heat and weapon loss that can be read across a fight (issue #80): what a gun's heat says to someone watching it.
//
// Today's heat rules stay as they are (RobotWeaponThermal.cpp): a gun is "locked" while its next pulse does not fit
// under its capacity, so a gun held on the trigger at its limit fires slower instead of stopping. The cue below turns
// that state into a few events a watcher can see and hear: a warning near the limit, a vent when it first locks, and a
// ready cue once it has stayed out of lock long enough to fire at its full rate again. A gun that keeps re-locking
// between shots stays in one vent episode, so a throttled gun reads as one long vent rather than a puff per shot.
//
// Pure data and arithmetic: the pawn (RobotHeatCues.cpp) feeds it the heat fraction and lock flag that every machine
// already has (online they arrive in FRobotNetHealth), so the cue is the same on the host and on every client.
#pragma once

#include "CoreMinimal.h"

struct ROBOTDUEL_API FRobotHeatCue
{
	enum EEvent : uint8 { None = 0, Warn = 1, Vent = 2, Ready = 4 };

	/** Warn once a gun climbs past this share of its heat; warn again only after it has cooled below the re-arm level. */
	static constexpr float WarnAt = .85f;
	static constexpr float WarnRearm = .6f;
	/** A vent episode ends with the ready cue once the gun has stayed unlocked this long (seconds), and at least
	 *  1.2 of its shot intervals, so a slow gun firing at its limit does not chirp between its shots... */
	static constexpr float ReadyAfter = .45f;
	/** ...and has been shown venting for at least this long, so a lock of one frame is still seen (seconds). */
	static constexpr float MinVent = .6f;

	bool bWarned = false;
	bool bVenting = false;
	/** Seconds since this vent episode began, and seconds the gun has been out of lock inside it. */
	float VentAge = 0.f;
	float Unlocked = 0.f;

	/** How long a gun firing a shot every ShotInterval seconds has to stay unlocked before it reads as ready. */
	static float ReadyDelay(float ShotInterval) { return FMath::Max(ReadyAfter, FMath::IsFinite(ShotInterval) ? 1.2f * ShotInterval : 0.f); }
	/** A gun whose store holds fewer than two pulses locks after every shot: for it the lock is its cadence, not an
	 *  overheat, so it gets no vent (a siege mortar, a mass driver). */
	static bool ShowsLock(float Capacity, float PulseHeat) { return PulseHeat <= 0.f || Capacity >= 2.f * PulseHeat; }

	/** Advance by Dt seconds. Returns the EEvent bits that happened in this step. Dt <= 0 (a paused game) changes nothing.
	 *  ShotInterval: seconds between this gun's shots at its full rate (0 for the core). */
	uint8 Step(float HeatFraction, bool bLocked, float Dt, float ShotInterval = 0.f)
	{
		if (!(Dt > 0.f) || !FMath::IsFinite(Dt)) return None;
		const float H = FMath::IsFinite(HeatFraction) ? FMath::Clamp(HeatFraction, 0.f, 1.f) : 0.f;
		uint8 Out = None;
		if (bLocked)
		{
			if (!bVenting) { bVenting = true; VentAge = 0.f; Out |= Vent; }
			bWarned = true; // a lock says more than the warning would; the warning re-arms only after cooling
			Unlocked = 0.f;
		}
		else if (bVenting) Unlocked += Dt;
		if (bVenting)
		{
			VentAge += Dt;
			if (!bLocked && Unlocked >= ReadyDelay(ShotInterval) && VentAge >= MinVent) { bVenting = false; Unlocked = 0.f; Out |= Ready; }
		}
		else
		{
			if (H < WarnRearm) bWarned = false;
			else if (!bWarned && H >= WarnAt) { bWarned = true; Out |= Warn; }
		}
		return Out;
	}

	/** How strongly a gun at this heat should glow so it reads at fighting distance, 0..1. It follows the heat
	 *  fraction from half heat up, and a locked gun never looks cooler than three quarters. Added on top of the
	 *  material's own glow (RobotGunFeel.cpp), never in place of it. */
	static float ReadGlow(float HeatFraction, bool bLocked)
	{
		const float H = FMath::IsFinite(HeatFraction) ? FMath::Clamp(HeatFraction, 0.f, 1.f) : 0.f;
		const float Glow = .8f * FMath::SmoothStep(.5f, 1.f, H);
		return FMath::Clamp(bLocked ? FMath::Max(Glow, .75f) : Glow, 0.f, 1.f);
	}

	/** rd.HeatCues (RobotHeatCues.cpp): 1 = the cues above, steam and sound; 0 = only what the game showed before. */
	static bool Enabled();
	/** Vent and ready events seen on this machine since start (all robots; for reviews and bot-match counters). */
	static uint32 VentEvents;
	static uint32 ReadyEvents;
	/** CPU seconds spent in ARobotPawn::TickHeatCues on this machine since start (all robots; for reviews). */
	static double CueSeconds;
};
