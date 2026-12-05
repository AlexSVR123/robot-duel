// The announcer's queue and playback (RobotAnnouncer.h, issue #146).
#include "RobotAnnouncer.h"
#include "RobotHitCallouts.h"
#include "RobotSound.h"
#include "RobotVideoSettings.h"
#include "Sound/SoundWaveProcedural.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

namespace
{
	struct FLine
	{
		bool bLoaded = false;
		TArray<uint8> Pcm; // 16-bit little-endian
		int32 Rate = 44100;
		int32 Channels = 1;
		float Seconds = 0.f, Spoken = 0.f;
	};

	struct FPending
	{
		FString Id;
		int32 Priority = 0;
		double Queued = 0.; // platform seconds
		double Moment = 0.;
	};

	struct FPlaying
	{
		TWeakObjectPtr<UAudioComponent> Audio;
		double End = 0.;
	};

	struct FState
	{
		TMap<FString, FLine> Lines;
		TArray<FPending> Queue;
		TArray<FPlaying> Playing;
		double SpeakingUntil = -100.; // the end of the speech in the last line (platform seconds)
		double LastMoment = -100.;   // when the newest moment began
		int32 MomentPlayed = 0;      // lines of that moment already spoken
	};

	/** Lines about a kill: they outrank what was said about the hits that led to it. */
	bool KillLine(const FString& Id)
	{
		static const TCHAR* Ids[] = { TEXT("kill"), TEXT("multi2"), TEXT("multi3"), TEXT("multi4"), TEXT("first"), TEXT("streak3"),
			TEXT("streak5"), TEXT("streak7"), TEXT("streak_end"), TEXT("payback"), TEXT("last_standing") };
		for (const TCHAR* K : Ids) if (Id == K) return true;
		return false;
	}

	/** Lines about a hit: a burst or a broken part. Old news once the enemy is out. */
	bool HitLine(const FString& Id)
	{
		return Id.StartsWith(TEXT("burst")) || Id == TEXT("arm_off") || Id == TEXT("leg_off") || Id == TEXT("gun_off")
			|| Id == TEXT("disarmed") || Id == TEXT("cockpit");
	}

	FState& State()
	{
		static FState S;
		return S;
	}

	const FLine& Line(const FString& Id)
	{
		FLine& L = State().Lines.FindOrAdd(Id);
		if (L.bLoaded) return L;
		L.bLoaded = true;
		const FString File = FPaths::ProjectContentDir() / TEXT("Audio/Announcer") / (Id + TEXT(".wav"));
		if (!FRobotSound::LoadWav(File, L.Pcm, L.Rate, L.Channels) || L.Rate <= 0 || L.Channels <= 0)
		{
			L.Pcm.Reset();
			return L;
		}
		const int32 Frames = L.Pcm.Num() / (2 * L.Channels);
		L.Seconds = float(Frames) / float(L.Rate);
		// The hall rings on under the next line; the queue waits only for the voice itself: the last frame above a
		// fifth of the peak.
		const int16* Samples = reinterpret_cast<const int16*>(L.Pcm.GetData());
		int32 Peak = 0;
		for (int32 I = 0; I < Frames * L.Channels; ++I) Peak = FMath::Max(Peak, FMath::Abs(int32(Samples[I])));
		int32 LastLoud = 0;
		for (int32 I = 0; I < Frames * L.Channels; ++I) if (FMath::Abs(int32(Samples[I])) * 5 >= Peak) LastLoud = I / L.Channels;
		L.Spoken = FMath::Min(L.Seconds, float(LastLoud) / float(L.Rate) + .05f);
		return L;
	}

	float Level()
	{
		return FMath::Clamp(FRobotVideo::Get().AnnouncerLevel, 0.f, 1.f);
	}

	bool Play(UWorld* World, const FLine& L, bool bUi)
	{
		if (!World || !World->IsGameWorld() || World->GetNetMode() == NM_DedicatedServer || !GEngine || !GEngine->UseSound()) return false;
		const float Gain = .8f * Level() * FRobotSound::Volume;
		if (L.Pcm.Num() == 0 || Gain <= .002f) return false;
		USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(GetTransientPackage());
		Wave->SetSampleRate(L.Rate);
		Wave->NumChannels = L.Channels;
		Wave->Duration = L.Seconds;
		Wave->SoundGroup = SOUNDGROUP_Voice;
		Wave->bLooping = false;
		Wave->QueueAudio(L.Pcm.GetData(), L.Pcm.Num());
		// in your head, not in the world: no distance, no cabin muffle
		UAudioComponent* AC = UGameplayStatics::SpawnSound2D(World, Wave, FMath::Min(Gain, 1.5f), 1.f);
		if (!AC) return false;
		AC->bIsUISound = bUi; // the settings preview plays over a paused match
		// a procedural wave never reports its end by itself: Tick stops it in real time (a paused match keeps no timers)
		FPlaying P;
		P.Audio = AC;
		P.End = FPlatformTime::Seconds() + L.Seconds + .05;
		State().Playing.Add(P);
		return true;
	}
}

bool FRobotAnnouncer::HasLine(const FString& Id)
{
	return !Id.IsEmpty() && Line(Id).Pcm.Num() > 0;
}

float FRobotAnnouncer::SpokenSeconds(const FString& Id)
{
	return Id.IsEmpty() ? 0.f : Line(Id).Spoken;
}

void FRobotAnnouncer::Say(UWorld* World, const FString& Id, int32 Priority)
{
	if (Id.IsEmpty() || Level() <= 0.f || !World || World->GetNetMode() == NM_DedicatedServer) return;
	FState& S = State();
	const double Now = FPlatformTime::Seconds();
	// one moment (a kill that is also a payback and a first strike) says at most two things: the most important
	if (Now - S.LastMoment > MomentSeconds) { S.LastMoment = Now; S.MomentPlayed = 0; }
	const double Moment = S.LastMoment;
	const bool bKill = KillLine(Id);
	// a kill outranks the hits that led to it, and a plain "Scrapped!" gives way to anything more said about it
	for (const FPending& Q : S.Queue)
		if (Q.Moment == Moment && KillLine(Q.Id) && (HitLine(Id) || (Id == TEXT("kill") && Q.Id != TEXT("kill")))) return;
	if (bKill)
		S.Queue.RemoveAll([&](const FPending& Q)
			{ return Q.Moment == Moment && (HitLine(Q.Id) || (Id != TEXT("kill") && Q.Id == TEXT("kill"))); });
	TArray<int32> Same;
	for (int32 I = 0; I < S.Queue.Num(); ++I) if (S.Queue[I].Moment == Moment) Same.Add(I);
	FPending P;
	P.Id = Id; P.Priority = Priority; P.Queued = Now; P.Moment = Moment;
	if (Same.Num() + S.MomentPlayed >= 2)
	{
		// full: the newcomer replaces the least important line of this moment that is still waiting
		int32 Low = INDEX_NONE;
		for (const int32 I : Same) if (Low == INDEX_NONE || S.Queue[I].Priority < S.Queue[Low].Priority) Low = I;
		if (Low == INDEX_NONE || S.Queue[Low].Priority >= Priority) return;
		S.Queue[Low] = P;
	}
	else S.Queue.Add(P);
	// never more than four lines behind
	while (S.Queue.Num() > 4)
	{
		int32 Low = 0;
		for (int32 I = 1; I < S.Queue.Num(); ++I) if (S.Queue[I].Priority < S.Queue[Low].Priority) Low = I;
		S.Queue.RemoveAt(Low);
	}
	// Tick speaks it on the next frame, once every fact of this moment has arrived
}

void FRobotAnnouncer::SayNow(UWorld* World, const FString& Id)
{
	if (Id.IsEmpty()) return;
	FState& S = State();
	for (FPlaying& P : S.Playing) if (UAudioComponent* A = P.Audio.Get()) A->Stop();
	S.Playing.Reset();
	S.Queue.Reset();
	const FLine& L = Line(Id);
	if (Play(World, L, true)) S.SpeakingUntil = FPlatformTime::Seconds() + L.Spoken;
}

void FRobotAnnouncer::Tick(UWorld* World)
{
	FState& S = State();
	const double Now = FPlatformTime::Seconds();
	for (int32 I = S.Playing.Num() - 1; I >= 0; --I)
	{
		UAudioComponent* A = S.Playing[I].Audio.Get();
		if (!A) { S.Playing.RemoveAtSwap(I); continue; }
		if (Now >= S.Playing[I].End) { A->Stop(); S.Playing.RemoveAtSwap(I); }
	}
	if (S.Queue.Num() == 0 || !World) return;
	const FRobotHitTuning T = FRobotHitTuning::Current();
	if (Now < S.SpeakingUntil + T.VoiceGap) return;
	S.Queue.RemoveAll([&](const FPending& P) { return Now - P.Queued > T.VoiceMaxAge; });
	if (S.Queue.Num() == 0) return;
	int32 Best = 0;
	for (int32 I = 1; I < S.Queue.Num(); ++I)
		if (S.Queue[I].Priority > S.Queue[Best].Priority || (S.Queue[I].Priority == S.Queue[Best].Priority && S.Queue[I].Queued < S.Queue[Best].Queued)) Best = I;
	const FPending P = S.Queue[Best];
	S.Queue.RemoveAt(Best);
	if (P.Moment == S.LastMoment) ++S.MomentPlayed;
	const FLine& L = Line(P.Id);
	if (Play(World, L, false)) S.SpeakingUntil = Now + L.Spoken;
}

void FRobotAnnouncer::Clear()
{
	FState& S = State();
	S.Queue.Reset();
	S.LastMoment = -100.;
	S.MomentPlayed = 0;
}
