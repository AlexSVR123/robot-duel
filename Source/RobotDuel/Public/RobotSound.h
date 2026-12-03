// Game sound: plays Content/Audio (recorded ballistic guns plus procedural effects).
// The .wav files are read at runtime (no import step) and played as 3D one-shots with
// distance falloff and distance muffling. A voice cap keeps fights with many guns clean.
#pragma once

#include "CoreMinimal.h"

class UAudioComponent;
struct FWeaponDef;

/** Impact material: dense armor and barrels, brittle concrete, or soft ground. */
enum class ERobotSurface : uint8 { Metal, Concrete, Dirt };

struct ROBOTDUEL_API FRobotSound
{
	/** Master volume for every game sound (0..1+). */
	static float Volume;
	/** Cockpit view (RobotCockpit.cpp): 0 = listening in the open, 1 = behind armour and glass. Sounds made within a
	 *  few metres of CabinPos are the robot's own and come through its frame; everything further away is dulled. */
	static float CabinMuffle;
	static FVector CabinPos;

	/** Play a random take of Content/Audio/<Name>[_vN].wav at Pos. RangeM: how far it carries. */
	static UAudioComponent* Play(const UObject* WorldContext, const FString& Name, const FVector& Pos, float Vol = 1.f, float RangeM = 120.f, float PitchJitter = 0.03f, bool bImportant = false);

	/** Sound family of a gun: mg, minigun, hmg, cannon, shotgun, rocket, mortar, grenade, rail, laser, flame, arc, plasma. */
	static FString GunFamily(const FWeaponDef& D);
	/** A gun going off. Level is the gun's MK level (0 = MK1): higher MKs sound heavier and deeper.
	 *  Key (usually the muzzle) throttles guns that fire faster than their sound can follow. */
	static void Fire(const UObject* WorldContext, const FWeaponDef& D, int32 Level, const FVector& Pos, const void* Key);
	static void Impact(const UObject* WorldContext, ERobotSurface Surface, float Damage, bool bRicochet, const FVector& Pos);
	/** Blast: "plasma" / "fire" / anything else = high explosive, sized by radius. */
	static void Explosion(const UObject* WorldContext, float RadiusM, const FString& Blast, const FVector& Pos);
	static void PartDestroyed(const UObject* WorldContext, const FVector& Pos);
	static void RobotDestroyed(const UObject* WorldContext, const FVector& Pos);
	/** Flight noise of a rocket: move it with the rocket, FadeOut when it ends. */
	static UAudioComponent* RocketLoop(const UObject* WorldContext, const FVector& Pos);
	/** A foot landing. MassT: robot mass in tonnes. */
	static void Step(const UObject* WorldContext, float MassT, const FVector& Pos);
};
