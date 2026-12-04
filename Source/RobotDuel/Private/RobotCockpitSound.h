// What the pilot hears inside the cabin (RobotCockpit.h). Everything here is made at run time: one mono loop
// (reactor hum, servos, tracks or lift fans, wind through a broken canopy, the overheat tone) that is topped up
// a little ahead of the audio engine every frame, and a few short one-shots (recoil through the frame, a hit
// ringing on the hull, a footfall) that are played panned to the side they came from. No sound files.
// The clips can also be played out in the world (PlayAt): the gun code uses that for the knock of a heavy
// gun's recoil and the clack of its barrel coming home (RobotGunFeel.cpp).
#pragma once

#include "CoreMinimal.h"

class AActor;
class UAudioComponent;
class USoundWaveProcedural;
class UWorld;

/** What the loop should sound like right now. Rates and levels are 0..1. */
struct FRobotCabinMix
{
	/** How hard the drive works: throttle and speed. */
	float Power = 0.f;
	/** Torso twist and view tilt servos, and the legs turning the hull. */
	float TorsoRate = 0.f, HullRate = 0.f;
	float Speed = 0.f;
	bool bTracks = false, bHover = false;
	/** Overheated: the warning tone. */
	bool bAlarm = false;
	/** Canopy broken: wind comes in. */
	bool bBreach = false;
};

/** Running state of the loop: oscillator phases, filters and the smoothed mix. */
struct FRobotCabinLoop
{
	double Phase[8] = { 0, 0, 0, 0, 0, 0, 0, 0 };
	float Low[6] = { 0, 0, 0, 0, 0, 0 };
	float Power = 0.f, Torso = 0.f, Hull = 0.f, Speed = 0.f, Tracks = 0.f, Hover = 0.f, Alarm = 0.f, Breach = 0.f;
	uint32 Seed = 0x1234567u;
	/** Adds Samples of the loop to Out (16-bit mono, 44.1 kHz), easing toward Mix. */
	void Render(const FRobotCabinMix& Mix, int32 Samples, TArray<int16>& Out);
};

/** Vent: a hot gun or core blowing off steam as it locks (RobotHeatCues.cpp). Ready: the two-note chirp of a gun
 *  that has cooled enough to fire at its full rate again. */
enum class ERobotCabinShot : uint8 { ThumpSmall, ThumpMedium, ThumpLarge, Clang, Glass, Step, Breech, Vent, Ready, Count };

struct FRobotCabinSound
{
	static constexpr int32 Rate = 44100;
	/** The loop starts silent on Owner (the robot); it is destroyed with it. */
	static TSharedPtr<FRobotCabinSound> Make(AActor* Owner);
	~FRobotCabinSound();
	/** Once a frame while the pilot is in the cabin. */
	void Update(const FRobotCabinMix& Mix);
	void Stop();
	/** A gun of yours going off: Strength 0..1, Pan -1 left .. 1 right. */
	void Thump(float Strength, float Pan);
	/** A hit on your hull, or on the canopy. */
	void Clang(float Strength, float Pan, bool bGlass);
	void Step(float Strength, float Pan);
	/** A short in the wiring of a damaged cabin: a thin, high crackle. */
	void Crackle(float Pan);
	/** The one-shots, made once (16-bit mono). */
	static const TArray<int16>& Shot(ERobotCabinShot Kind);
	/** One of the one-shots as a sound at a place in the world, heard up to some 70 m away. It is made on this
	 *  machine only (nothing is sent to other players), and from inside a cabin a distant one is dulled. */
	static void PlayAt(UWorld* World, ERobotCabinShot Kind, const FVector& Pos, float Volume, float Pitch);

private:
	void Play(ERobotCabinShot Kind, float Volume, float Pan, float Pitch);
	TWeakObjectPtr<AActor> Owner;
	TWeakObjectPtr<UAudioComponent> Voice;
	TWeakObjectPtr<USoundWaveProcedural> Wave;
	FRobotCabinLoop Loop;
	TArray<double> Ends;
};
