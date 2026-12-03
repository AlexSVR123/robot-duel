// Main menu sound: the theme, the hangar ambience and the interface sounds.
// Everything is read from Content/Audio/Menu at runtime (16-bit .wav, no import step), so a
// sound is replaced by dropping a file with the same name there; docs/MENU_AUDIO.md lists them.
//
//  - theme_lead.wav + theme_bed.wav: two stems of the same length, looped together. The bed
//    plays on every page; the lead (the tune: piano and organ) is full on the home page and is turned
//    down and muffled on the working pages. A single theme.wav is used when there are no stems.
//  - amb_bed.wav: a looping air bed. amb_<group>_vN.wav: one-shots (artillery, gunfire, machine,
//    metal, radio, flyby, siren) played at random times, pans and levels; how often depends on
//    the page, so the workshop sounds like a workshop.
//  - ui_*.wav: hover, step, click, page, back, deploy.
//
// It runs by itself: a ticker watches the local HUD (menu state, page, hovered button, keys),
// so the menu code has no calls into it. The theme and the ambience are one stream that the
// audio device pulls on its own thread, so a slow frame cannot make it stutter. Nothing is
// sent to other players.
#pragma once

#include "CoreMinimal.h"

struct ROBOTDUEL_API FRobotMenuAudio
{
	/** Theme level, 0..1, on top of FRobotSound::Volume. Saved through Settings. */
	static float MusicVolume;
	/** Ambience bed and events, 0..1, on top of FRobotSound::Volume. Saved through Settings. */
	static float AmbienceVolume;

	/** Play Content/Audio/Menu/<Name>.wav as a flat interface sound (it also plays while the match is paused). */
	static void Ui(const UObject* WorldContext, const FString& Name, float Vol = 1.f);

	/** What the mixer is doing now, for reviews and tests. */
	struct FStatus
	{
		bool bLoaded = false, bPlaying = false;
		int32 ThemeFrames = 0, BedFrames = 0, AmbFrames = 0, Groups = 0, Events = 0, UiSounds = 0, Voices = 0, Page = -1;
		float Fade = 0.f, Lead = 0.f, Bed = 0.f, Amb = 0.f, LeadCutoff = 0.f;
		/** Seconds of mix the audio device has taken since the menu sound last started. */
		float Played = 0.f;
	};
	static FStatus Status();

	/** Level and tone of the layers on a menu page (0 home .. 6 contracts). */
	struct FPageMix { float Lead, LeadCutoff, Bed, Amb; };
	static FPageMix PageMix(int32 Page);
	/** How much more or less often an event group plays on a page (1 = its normal rate). */
	static float EventRate(const FString& Group, int32 Page);
	/** Convert 16-bit PCM of any rate and channel count to interleaved stereo at 44.1 kHz. */
	static void ToStereo(const TArray<uint8>& Pcm, int32 Rate, int32 Channels, TArray<int16>& Out);
};
