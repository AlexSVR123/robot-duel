// The announcer (issue #146): short voice lines over the fight, spoken on this machine only.
// Lines are Content/Audio/Announcer/<id>.wav (Tools/make_announcer.py), read at first use like the rest of the game's
// sound. A missing file is not spoken. Lines go through a short queue: one at a time, the most important first, at most
// two from one moment, and a line that waited longer than rd.Hits.VoiceMaxAge is dropped instead of arriving late.
// The "Announcer" setting (FRobotVideo::AnnouncerLevel) is the volume on top of the sound volume; at 0 or below the
// announcer is silent.
#pragma once

#include "CoreMinimal.h"

class UWorld;

struct FRobotAnnouncer
{
	/** Queue line Id (priority: higher speaks first). Lines spoken within MomentSeconds of each other are one moment. */
	static void Say(UWorld* World, const FString& Id, int32 Priority);
	/** Speak Id now, past the queue (the settings preview). */
	static void SayNow(UWorld* World, const FString& Id);
	/** Start the next line when the last one is done. Cheap; call every frame. */
	static void Tick(UWorld* World);
	/** Drop what is waiting (a new battle). */
	static void Clear();
	/** The line exists on disk and reads as a 16-bit PCM wave. */
	static bool HasLine(const FString& Id);
	/** Seconds of speech in the line (without the hall's tail), 0 if it is missing. */
	static float SpokenSeconds(const FString& Id);
	static constexpr double MomentSeconds = .3;
};
