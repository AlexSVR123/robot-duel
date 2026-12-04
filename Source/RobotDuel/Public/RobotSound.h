// Game sound: plays Content/Audio (recorded ballistic guns plus procedural effects).
// The .wav files are read at runtime (no import step) and played as 3D one-shots with
// distance falloff and distance muffling. A voice cap keeps fights with many guns clean.
#pragma once

#include "CoreMinimal.h"

class UAudioComponent;
class USceneComponent;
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

	/** Play a random take of Content/Audio/<Name>[_vN].wav at Pos. RangeM: how far it carries. Pitch retunes the take
	 *  (1 = as recorded) before the jitter. */
	static UAudioComponent* Play(const UObject* WorldContext, const FString& Name, const FVector& Pos, float Vol = 1.f, float RangeM = 120.f, float PitchJitter = 0.03f, bool bImportant = false, float Pitch = 1.f);
	/** Content/Audio/<Name>.wav going round and round on Parent (a reactor's hum, tracks). It starts somewhere inside the
	 *  loop, so two of the same never run in step. The caller keeps it: SetVolumeMultiplier (LoopGain says what a
	 *  volume comes to), SetPitchMultiplier, and Stop + DestroyComponent when it is no longer wanted. Null if it cannot play. */
	static UAudioComponent* Loop(USceneComponent* Parent, const FString& Name, float Vol, float RangeM, float Pitch = 1.f);
	/** One-shots playing right now: small extras stay out when the fight is already loud. */
	static int32 Voices();

	/** Read a 16-bit PCM .wav file: raw little-endian samples, its rate and its channel count. False for anything else. */
	static bool LoadWav(const FString& File, TArray<uint8>& Pcm, int32& Rate, int32& Channels);

	/** Sound family of a gun: mg, minigun, hmg, cannon, shotgun, rocket, mortar, grenade, rail, laser, flame, arc, plasma. */
	static FString GunFamily(const FWeaponDef& D);
	/** A gun going off. Level is the gun's MK level (0 = MK1): higher MKs sound heavier and deeper.
	 *  Key (usually the muzzle) throttles guns that fire faster than their sound can follow. */
	static void Fire(const UObject* WorldContext, const FWeaponDef& D, int32 Level, const FVector& Pos, const void* Key);
	/** One positional motor per stable weapon key. Speed01 is the actual barrel speed,
	 *  including coast-down; call every tick on both local and replicated robots. */
	static void UpdateRotary(const UObject* WorldContext, const FWeaponDef& D, const FVector& Pos, const void* Key, float Speed01, float Dt);
	/** Release a removed/replaced weapon immediately. Pauses, stale owners and world teardown are also guarded centrally. */
	static void StopRotary(const void* Key);
	static void StopAllRotary(const UObject* WorldContext = nullptr);
	static void Impact(const UObject* WorldContext, ERobotSurface Surface, float Damage, bool bRicochet, const FVector& Pos);
	/** Blast: "plasma" / "fire" / anything else = high explosive. Family is the gun family that delivered it
	 *  (GunFamily: rocket, grenade, mortar, plasma); empty for blasts no gun made (barrels, drones), sized by radius. */
	static void Explosion(const UObject* WorldContext, float RadiusM, const FString& Blast, const FVector& Pos, const FString& Family = FString());
	/** The bank a blast plays from: expl_rocket, expl_grenade, expl_plasma(heavy), expl_fire, or expl_small/medium/large. */
	static FString BlastSound(float RadiusM, const FString& Blast, const FString& Family);
	/** A held beam (the Cutter): call on every shot while the trigger is held, on each machine that draws the shot.
	 *  Owner and Slot (the gun's index on it) name one emitter. Spot is where the beam ends, bSpot when it touches
	 *  something, bMetal when that is armour or steel. Heat01 is the spot's dwell heat (0..1); below 0 it is estimated
	 *  here from how still the spot stays over HoldTime. The emitter hum plays at the muzzle and the burn at the spot
	 *  as continuous loops; when the calls stop the beam powers down by itself with its own cut-off sound. */
	static void Beam(const UObject* Owner, int32 Slot, int32 Level, float HoldTime, bool bTwin, const FVector& Muzzle, const FVector& Spot, bool bSpot, bool bMetal, float Heat01 = -1.f);
	/** Silence held beams at once (no power-down sound): all of them, or only those of one world. */
	static void StopAllBeams(const UObject* WorldContext = nullptr);
	/** Held beams sounding right now. */
	static int32 Beams();
	static void PartDestroyed(const UObject* WorldContext, const FVector& Pos);
	static void RobotDestroyed(const UObject* WorldContext, const FVector& Pos);
	/** Flight noise of a rocket: move it with the rocket, FadeOut when it ends. */
	static UAudioComponent* RocketLoop(const UObject* WorldContext, const FVector& Pos);
};
