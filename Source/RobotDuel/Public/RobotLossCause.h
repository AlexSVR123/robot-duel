// The one line on the results screen that names the main cause of a loss (issue #82), and the facts it is taken from.
//
// A loss should point at a decision. The match already knows most of what decided it; the robot keeps a few cheap
// facts (FRobotMatchFacts, ARobotPawn::Facts) as they happen, and the results screen picks the main one by priority:
//
//   1  out while every gun it still had was locked by heat   "Core destroyed at 1:05 while every gun was locked by heat"
//   2  pilot knocked out after the cockpit broke open         "Cockpit broken open at 0:40, then the pilot was knocked out"
//   3  main gun lost                                          "Main gun lost at 0:42"
//   4  immobilised (a leg, track or pod destroyed)            "Immobilised at 0:31"
//   5  overheated three times or more                         "Overheated 3 times"
//   6  the first crit taken                                   "Reactor breach at 0:51 (rear hull hit)"
//   7  none of these: the damage race                         "Out-damaged: dealt 340, took 610"
//
// Shown with rules.bRematchBuild / rd.RematchBuild only, for the person at this PC when they lose, offline or as the
// host (the facts are written where the fight is decided). The line is English; the HUD translates it (ru.json).
#pragma once

#include "CoreMinimal.h"

class ARobotPawn;

/** One crit a robot took. Id and Name as in rules.crits; Zone is the weak zone's label, empty in random mode. */
struct FRobotCritTaken
{
	FString Id, Name, Zone;
	float At = 0.f;
};

/** What a match remembers about one robot. Kept on the robot, so a rematch, which builds new robots, starts with none.
 *  Written by the server or the offline game only. Times are match seconds (the game mode's clock), -1 = never. */
struct FRobotMatchFacts
{
	float MainGunLostAt = -1.f;
	float ImmobilisedAt = -1.f;
	float CockpitBrokenAt = -1.f;
	/** Each time the core overheated (weapons locked) or a gun locked from its own heat. */
	int32 Overheats = 0;
	TArray<FRobotCritTaken> Crits;
	/** Damage this robot took, as its attackers' tallies count what they dealt. */
	float Taken = 0.f;
	/** When it went out (core destroyed or pilot knocked out), and how. */
	float OutAt = -1.f;
	bool bPilotOut = false;
	/** Guns it still had when it went out, and whether every one of them was locked by heat then. */
	int32 GunsAtEnd = 0;
	bool bGunsLockedAtEnd = false;

	bool HasCrit(const FString& Id) const { return Crits.ContainsByPredicate([&Id](const FRobotCritTaken& C) { return C.Id == Id; }); }
	TArray<FString> CritIds() const { TArray<FString> Ids; for (const FRobotCritTaken& C : Crits) Ids.Add(C.Id); return Ids; }
};

enum class ERobotLossCause : uint8 { None, GunsLocked, CockpitThenPilot, MainGunLost, Immobilised, Overheats, Crit, Outdamaged };

struct ROBOTDUEL_API FRobotLossCause
{
	/** Overheating this often is named as the cause. */
	static constexpr int32 ManyOverheats = 3;

	/** The main cause for the robot that lost, by the priority above. */
	static ERobotLossCause Pick(const FRobotMatchFacts& Facts)
	{
		if (Facts.OutAt >= 0.f && Facts.GunsAtEnd > 0 && Facts.bGunsLockedAtEnd) return ERobotLossCause::GunsLocked;
		if (Facts.OutAt >= 0.f && Facts.bPilotOut && Facts.CockpitBrokenAt >= 0.f) return ERobotLossCause::CockpitThenPilot;
		if (Facts.MainGunLostAt >= 0.f) return ERobotLossCause::MainGunLost;
		if (Facts.ImmobilisedAt >= 0.f) return ERobotLossCause::Immobilised;
		if (Facts.Overheats >= ManyOverheats) return ERobotLossCause::Overheats;
		if (Facts.Crits.Num()) return ERobotLossCause::Crit;
		return ERobotLossCause::Outdamaged;
	}

	/** Match seconds as the results screen shows them: "0:42", "12:05". */
	static FString Clock(float Seconds)
	{
		const int32 S = FMath::Max(0, FMath::FloorToInt(Seconds));
		return FString::Printf(TEXT("%d:%02d"), S / 60, S % 60);
	}

	/** The line, in English. Dealt: the damage this robot dealt in the match. */
	static FString Line(const FRobotMatchFacts& Facts, float Dealt)
	{
		switch (Pick(Facts))
		{
		case ERobotLossCause::GunsLocked:
			return Facts.bPilotOut ? FString::Printf(TEXT("Pilot knocked out at %s while every gun was locked by heat"), *Clock(Facts.OutAt))
				: FString::Printf(TEXT("Core destroyed at %s while every gun was locked by heat"), *Clock(Facts.OutAt));
		case ERobotLossCause::CockpitThenPilot:
			return FString::Printf(TEXT("Cockpit broken open at %s, then the pilot was knocked out"), *Clock(Facts.CockpitBrokenAt));
		case ERobotLossCause::MainGunLost: return FString::Printf(TEXT("Main gun lost at %s"), *Clock(Facts.MainGunLostAt));
		case ERobotLossCause::Immobilised: return FString::Printf(TEXT("Immobilised at %s"), *Clock(Facts.ImmobilisedAt));
		case ERobotLossCause::Overheats: return FString::Printf(TEXT("Overheated %d times"), Facts.Overheats);
		case ERobotLossCause::Crit:
		{
			const FRobotCritTaken& C = Facts.Crits[0];
			return C.Zone.IsEmpty() ? FString::Printf(TEXT("%s at %s"), *C.Name, *Clock(C.At))
				: FString::Printf(TEXT("%s at %s (%s hit)"), *C.Name, *Clock(C.At), *C.Zone);
		}
		default: return FString::Printf(TEXT("Out-damaged: dealt %d, took %d"), FMath::RoundToInt(Dealt), FMath::RoundToInt(Facts.Taken));
		}
	}

	// ---- recording (RobotLossCause.cpp) ----
	/** Match seconds now: the game mode's clock, 0 outside a match. */
	static float Now(const UObject* WorldContext);
	/** Robot is going out (bPilot: its pilot was knocked out, else its core broke). Call before its parts are torn off. */
	static void NoteOut(ARobotPawn& Robot, bool bPilot);
};
