// What sets off a crit (issue #82). The effects are the same in both modes (rules.crits: reactor breach, gyro damaged,
// ammo cook-off, cockpit jolt) and so are their numbers; only the trigger differs.
//
//   random  (default, as before) every hit on the core while it is below rules.critBelowCore rolls rules.critChance,
//           and a roll that comes up picks one of the effects at random.
//   zone    no roll. A direct hit that reaches a named weak zone sets off that zone's effect every time, if the part it
//           hit is below rules.critBelowCore of its own HP after the hit and the robot has not had that effect yet:
//             reactor  Reactor breach   the core, hit from behind (the round travels within 60 degrees of the way the
//                                       torso faces)
//             gyro     Gyro damaged     a leg, track or lift pod
//             ammo     Ammo cook-off    the ammo feed: a gun that fires rounds (not an energy gun), or the arm that
//                                       carries one
//             jolt     Cockpit jolt     the cockpit
//           "Reaches" means the round met the part itself, or pierced the plate in front of it; splash, fire and rams
//           never set off a zone crit. Each effect comes at most once per robot and life, so a breached reactor is not
//           breached again. The attacker's notice and the victim's log name the effect and the zone.
//
// The default comes from data (rules.critMode); rd.CritMode overrides it on this machine. Online, crits are decided on
// the host only, so the host's mode is the one in force for everyone (docs/DEVELOPMENT_NOTES.md).
#pragma once

#include "CoreMinimal.h"
#include "RobotDuelTypes.h"

class ARobotPawn;

enum class ERobotCritMode : uint8 { Random, Zone };

/** The weak zone a direct hit landed on, as far as crits are concerned. */
enum class ERobotCritZone : uint8 { None, RearHull, Leg, Ammo, Cockpit };

/** One direct hit on a robot, after its damage was applied. */
struct FRobotCritHit
{
	ERobotCritZone Zone = ERobotCritZone::None;
	/** The hit part's HP after the hit as a share of its max; 0 for a part this hit destroyed or a broken cockpit. */
	float PartHp01 = 1.f;
	/** The round got to the part: no live plate was in the way, or it pierced the plate. */
	bool bReached = false;
};

struct ROBOTDUEL_API FRobotCritZones
{
	/** A shot from behind travels within this cosine of the torso's facing (60 degrees). */
	static constexpr float RearCos = 0.5f;

	/** rules.critMode: "zone" (any case) is zone mode, anything else is random. */
	static ERobotCritMode FromData(const FString& Value)
	{
		return Value.TrimStartAndEnd().Equals(TEXT("zone"), ESearchCase::IgnoreCase) ? ERobotCritMode::Zone : ERobotCritMode::Random;
	}
	/** rd.CritMode: -1 (default) = the data value, 0 = random, 1 = zone. */
	static ERobotCritMode Resolve(int32 CVarValue, const FString& DataValue)
	{
		if (CVarValue == 0) return ERobotCritMode::Random;
		if (CVarValue == 1) return ERobotCritMode::Zone;
		return FromData(DataValue);
	}
	/** The mode in force in this world: rd.CritMode, else rules.critMode (RobotCritZones.cpp). */
	static ERobotCritMode Mode(const UObject* WorldContext);
	static const TCHAR* Name(ERobotCritMode Mode) { return Mode == ERobotCritMode::Zone ? TEXT("zone") : TEXT("random"); }

	/** Random mode, exactly as before: a hit that leaves the core alive below critBelowCore crits when Roll() (0..1) is
	 *  under critChance. Roll is only called once the core is below the line, so the random stream is used as before. */
	template <typename FRoll>
	static bool RandomRoll(float CoreHp, float CoreMaxHp, const FRulesDef& Rules, FRoll&& Roll)
	{
		return CoreHp > 0.f && CoreHp / CoreMaxHp < Rules.CritBelowCore && Roll() < Rules.CritChance;
	}

	/** The shot travels the way the torso faces: it hits the core from behind. ShotDir need not be normalised. */
	static bool IsBehind(const FVector& ShotDir, float TorsoYaw)
	{
		const FVector2D Dir = FVector2D(ShotDir.X, ShotDir.Y).GetSafeNormal();
		return !Dir.IsZero() && Dir.X * FMath::Cos(TorsoYaw) + Dir.Y * FMath::Sin(TorsoYaw) >= RearCos;
	}

	/** The id in rules.crits each zone sets off ("" for none). */
	static const TCHAR* EffectOf(ERobotCritZone Zone)
	{
		switch (Zone)
		{
		case ERobotCritZone::RearHull: return TEXT("reactor");
		case ERobotCritZone::Leg: return TEXT("gyro");
		case ERobotCritZone::Ammo: return TEXT("ammo");
		case ERobotCritZone::Cockpit: return TEXT("jolt");
		default: return TEXT("");
		}
	}
	static ERobotCritZone ZoneOfEffect(const FString& Id)
	{
		for (ERobotCritZone Z : { ERobotCritZone::RearHull, ERobotCritZone::Leg, ERobotCritZone::Ammo, ERobotCritZone::Cockpit })
			if (Id == EffectOf(Z)) return Z;
		return ERobotCritZone::None;
	}
	/** The zone as the notice and the log name it (English; the catalog translates it). */
	static const TCHAR* ZoneLabel(ERobotCritZone Zone)
	{
		switch (Zone)
		{
		case ERobotCritZone::RearHull: return TEXT("rear hull");
		case ERobotCritZone::Leg: return TEXT("leg");
		case ERobotCritZone::Ammo: return TEXT("ammo feed");
		case ERobotCritZone::Cockpit: return TEXT("cockpit");
		default: return TEXT("");
		}
	}

	/** The weak zone of part Key of Target for a round travelling along ShotDir (RobotCritZones.cpp). */
	static ERobotCritZone ZoneOfPart(const ARobotPawn& Target, FName Key, const FVector& ShotDir);

	static const FCritDef* Find(const FRulesDef& Rules, const FString& Id)
	{
		for (const FCritDef& C : Rules.Crits) if (C.Id == Id) return &C;
		return nullptr;
	}

	/** Zone mode: the crit this hit sets off, or nullptr. Taken: the ids this robot has had already. */
	static const FCritDef* ZoneEffect(const FRobotCritHit& Hit, const FRulesDef& Rules, const TArray<FString>& Taken)
	{
		if (Hit.Zone == ERobotCritZone::None || !Hit.bReached || !(Hit.PartHp01 < Rules.CritBelowCore)) return nullptr;
		const FString Id = EffectOf(Hit.Zone);
		if (Taken.Contains(Id)) return nullptr;
		return Find(Rules, Id);
	}

	/** Zone mode: a hit that reaches this part now sets off its effect (the AI aims for these). PartHp01 is the part's
	 *  HP share now; the next hit only takes it lower. */
	static bool Ripe(ERobotCritZone Zone, float PartHp01, const FRulesDef& Rules, const TArray<FString>& Taken)
	{
		if (Zone == ERobotCritZone::None || !(PartHp01 < Rules.CritBelowCore)) return false;
		const FString Id = EffectOf(Zone);
		return !Taken.Contains(Id) && Find(Rules, Id) != nullptr;
	}
};
