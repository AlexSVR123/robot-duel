#include "RobotCockpitSound.h"
#include "RobotSound.h"
#include "Sound/SoundWaveProcedural.h"
#include "Sound/SoundAttenuation.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "GameFramework/Actor.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "TimerManager.h"
#include "HAL/PlatformTime.h"
#include "UObject/Package.h"

namespace
{
	constexpr float TwoPi = 2.f * PI;
	constexpr int32 SampleRate = FRobotCabinSound::Rate;
	/** How much of the loop is kept queued ahead of the audio engine, and the most one frame may add (seconds). */
	constexpr float LoopLead = 0.14f, LoopMaxAdd = 0.30f;

	struct FNoise
	{
		uint32 Seed;
		explicit FNoise(uint32 In) : Seed(In) {}
		float Next() { Seed = Seed * 1664525u + 1013904223u; return float((Seed >> 8) & 0xFFFFu) / 32768.f - 1.f; }
	};

	int16 ToPcm(float S) { return int16(FMath::RoundToInt(FMath::Clamp(S, -1.f, 1.f) * 30000.f)); }

	/** Recoil carried through the frame: a falling low note, the clack of the breech and, for big guns, loose things settling. */
	void MakeThump(TArray<int16>& Out, float Dur, float F0, float F1, float Rattle)
	{
		const int32 N = int32(Dur * SampleRate);
		Out.SetNumUninitialized(N);
		FNoise Noise(0x51ED270Bu);
		double Phase = 0.0;
		float Low = 0.f;
		for (int32 I = 0; I < N; ++I)
		{
			const float T = float(I) / SampleRate;
			const float F = F1 + (F0 - F1) * FMath::Exp(-T * 7.f / Dur);
			Phase += F / SampleRate;
			const float A = float(Phase - FMath::FloorToDouble(Phase)) * TwoPi;
			const float Env = FMath::Exp(-T * 5.5f / Dur) * (1.f - FMath::Exp(-T * 900.f));
			float S = FMath::Sin(A) * Env * 0.80f + FMath::Sin(2.f * A + 0.4f) * Env * Env * 0.30f;
			const float Wn = Noise.Next();
			Low += (Wn - Low) * 0.22f;
			S += Low * FMath::Exp(-T * 70.f) * 0.45f;
			for (float Delay : { 0.045f, 0.085f, 0.130f })
				if (T > Delay) S += (Wn - Low) * FMath::Exp(-(T - Delay) * 130.f) * 0.10f * Rattle;
			// fade the tail so the clip ends at zero
			Out[I] = ToPcm(S * FMath::Min(1.f, float(N - I) / 400.f));
		}
	}

	/** Struck metal: a handful of partials that are not multiples of each other, the high ones dying first. */
	void MakeRing(TArray<int16>& Out, float Dur, const float* Freqs, const float* Decays, int32 Count, float Click)
	{
		const int32 N = int32(Dur * SampleRate);
		Out.SetNumUninitialized(N);
		FNoise Noise(0x2F6B11C3u);
		for (int32 I = 0; I < N; ++I)
		{
			const float T = float(I) / SampleRate;
			float S = 0.f;
			for (int32 K = 0; K < Count; ++K)
				S += FMath::Sin(TwoPi * Freqs[K] * T + K * 1.3f) * FMath::Exp(-T * Decays[K]) / (1.f + K * 0.45f);
			S = S * 0.30f + Noise.Next() * FMath::Exp(-T * 170.f) * Click;
			Out[I] = ToPcm(S * (1.f - FMath::Exp(-T * 2500.f)) * FMath::Min(1.f, float(N - I) / 400.f));
		}
	}

	/** A heavy gun's barrel coming home: steel meets the stop, and the lock drops in behind it a moment later. */
	void MakeClack(TArray<int16>& Out)
	{
		const int32 N = int32(0.24f * SampleRate);
		Out.SetNumUninitialized(N);
		FNoise Noise(0x7A3C91E5u);
		const float Freqs[] = { 310.f, 523.f, 871.f, 1390.f, 2260.f }, Decays[] = { 30.f, 38.f, 50.f, 66.f, 85.f };
		float Low = 0.f;
		for (int32 I = 0; I < N; ++I)
		{
			const float T = float(I) / SampleRate;
			Low += (Noise.Next() - Low) * 0.35f;
			float S = 0.f;
			// two strikes: the heavy one, then a lighter and brighter one
			for (int32 Hit = 0; Hit < 2; ++Hit)
			{
				const float Th = T - (Hit == 0 ? 0.f : 0.055f);
				if (Th < 0.f) continue;
				const float Gain = Hit == 0 ? 1.f : 0.55f, Tune = Hit == 0 ? 1.f : 1.37f;
				float Ring = 0.f;
				for (int32 K = 0; K < 5; ++K)
					Ring += FMath::Sin(TwoPi * Freqs[K] * Tune * Th + K * 1.9f) * FMath::Exp(-Th * Decays[K]) / (1.f + K * 0.35f);
				S += Gain * (Ring * 0.20f + Low * FMath::Exp(-Th * 120.f) * 0.7f) * (1.f - FMath::Exp(-Th * 3000.f));
			}
			// the weight of it: a low knock under the first strike
			S += FMath::Sin(TwoPi * 92.f * T) * FMath::Exp(-T * 38.f) * 0.4f * (1.f - FMath::Exp(-T * 900.f));
			Out[I] = ToPcm(S * FMath::Min(1.f, float(N - I) / 400.f));
		}
	}

	/** A hot gun venting as it locks: a burst of steam through a valve, bright at first, then duller as the pressure
	 *  falls. Band-limited noise only, so it never sounds like a gun or an impact. */
	void MakeVent(TArray<int16>& Out)
	{
		const float Dur = 0.85f;
		const int32 N = int32(Dur * SampleRate);
		Out.SetNumUninitialized(N);
		FNoise Noise(0x3C6EF372u);
		float Low = 0.f, Lower = 0.f, Body = 0.f;
		for (int32 I = 0; I < N; ++I)
		{
			const float T = float(I) / SampleRate;
			const float Wn = Noise.Next();
			const float Cut = FMath::Lerp(0.55f, 0.22f, FMath::Min(1.f, T / Dur));
			Low += (Wn - Low) * Cut;
			Lower += (Low - Lower) * 0.06f; // the low part is taken out: a hiss, not a roar
			Body += (Wn - Body) * 0.02f;    // the thud of the valve opening
			const float Env = (1.f - FMath::Exp(-T * 160.f)) * (0.35f + 0.65f * FMath::Exp(-T * 2.6f)) * FMath::Exp(-FMath::Max(0.f, T - 0.45f) * 6.f);
			const float S = (Low - Lower) * Env * 0.9f + Body * FMath::Exp(-T * 18.f) * 1.4f;
			Out[I] = ToPcm(S * FMath::Min(1.f, float(N - I) / 600.f));
		}
	}

	/** A gun ready to fire at its full rate again: the latch, then two rising notes. */
	void MakeReady(TArray<int16>& Out)
	{
		const int32 N = int32(0.24f * SampleRate);
		Out.SetNumUninitialized(N);
		FNoise Noise(0x1B873593u);
		for (int32 I = 0; I < N; ++I)
		{
			const float T = float(I) / SampleRate;
			float S = Noise.Next() * FMath::Exp(-T * 600.f) * 0.5f;
			for (int32 K = 0; K < 2; ++K)
			{
				const float Tk = T - (0.02f + K * 0.085f);
				if (Tk < 0.f) continue;
				const float F = K ? 1980.f : 1320.f;
				S += (FMath::Sin(TwoPi * F * Tk) + 0.3f * FMath::Sin(TwoPi * F * 2.01f * Tk)) * FMath::Exp(-Tk * 28.f) * (1.f - FMath::Exp(-Tk * 2000.f)) * 0.45f;
			}
			Out[I] = ToPcm(S * FMath::Min(1.f, float(N - I) / 400.f));
		}
	}

	struct FShots
	{
		TArray<int16> Clip[int32(ERobotCabinShot::Count)];
		FShots()
		{
			MakeThump(Clip[int32(ERobotCabinShot::ThumpSmall)], 0.13f, 150.f, 72.f, 0.f);
			MakeThump(Clip[int32(ERobotCabinShot::ThumpMedium)], 0.26f, 108.f, 48.f, 0.6f);
			MakeThump(Clip[int32(ERobotCabinShot::ThumpLarge)], 0.46f, 80.f, 33.f, 1.f);
			const float HullF[] = { 263.f, 419.f, 687.f, 1021.f, 1543.f, 2210.f }, HullD[] = { 7.f, 9.f, 12.f, 16.f, 22.f, 30.f };
			MakeRing(Clip[int32(ERobotCabinShot::Clang)], 0.55f, HullF, HullD, 6, 0.55f);
			const float GlassF[] = { 2350.f, 3120.f, 4410.f, 5630.f, 7200.f }, GlassD[] = { 28.f, 36.f, 44.f, 52.f, 60.f };
			MakeRing(Clip[int32(ERobotCabinShot::Glass)], 0.17f, GlassF, GlassD, 5, 0.35f);
			MakeThump(Clip[int32(ERobotCabinShot::Step)], 0.22f, 74.f, 36.f, 0.25f);
			MakeClack(Clip[int32(ERobotCabinShot::Breech)]);
			MakeVent(Clip[int32(ERobotCabinShot::Vent)]);
			MakeReady(Clip[int32(ERobotCabinShot::Ready)]);
		}
	};

	/** How a clip played out in the world fades with distance: a gun's action carries across a street, not across the map. */
	USoundAttenuation* WorldFalloff()
	{
		static TWeakObjectPtr<USoundAttenuation> Made;
		if (USoundAttenuation* A = Made.Get()) return A;
		USoundAttenuation* A = NewObject<USoundAttenuation>(GetTransientPackage());
		A->AddToRoot();
		FSoundAttenuationSettings& S = A->Attenuation;
		S.bAttenuate = true;
		S.bSpatialize = true;
		S.bEnableReverbSend = false;
		S.AttenuationShape = EAttenuationShape::Sphere;
		S.AttenuationShapeExtents = FVector(400.f, 0.f, 0.f); // full volume close by
		S.FalloffDistance = 7000.f;
		S.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
		S.dBAttenuationAtMax = -48.f;
		Made = A;
		return A;
	}
}

const TArray<int16>& FRobotCabinSound::Shot(ERobotCabinShot Kind)
{
	static const FShots Shots;
	return Shots.Clip[FMath::Clamp(int32(Kind), 0, int32(ERobotCabinShot::Count) - 1)];
}

void FRobotCabinLoop::Render(const FRobotCabinMix& Mix, int32 Samples, TArray<int16>& Out)
{
	if (Samples <= 0) return;
	const int32 Base = Out.AddUninitialized(Samples);
	const float Inv = 1.f / SampleRate;
	const float WantPower = FMath::Clamp(Mix.Power, 0.f, 1.f), WantTorso = FMath::Clamp(Mix.TorsoRate, 0.f, 1.f), WantHull = FMath::Clamp(Mix.HullRate, 0.f, 1.f);
	const float WantSpeed = FMath::Clamp(Mix.Speed, 0.f, 1.f);
	// each oscillator keeps its phase in cycles, so a change of pitch never clicks
	auto Turn = [this, Inv](int32 I, float Freq) { Phase[I] += double(Freq * Inv); if (Phase[I] >= 1.0) Phase[I] -= FMath::FloorToDouble(Phase[I]); return float(Phase[I]) * TwoPi; };
	for (int32 I = 0; I < Samples; ++I)
	{
		const float Ease = 0.0016f; // about 15 ms
		Power += (WantPower - Power) * Ease; Torso += (WantTorso - Torso) * Ease; Hull += (WantHull - Hull) * Ease; Speed += (WantSpeed - Speed) * Ease;
		Tracks += ((Mix.bTracks ? 1.f : 0.f) - Tracks) * Ease; Hover += ((Mix.bHover ? 1.f : 0.f) - Hover) * Ease;
		Alarm += ((Mix.bAlarm ? 1.f : 0.f) - Alarm) * Ease; Breach += ((Mix.bBreach ? 1.f : 0.f) - Breach) * Ease;
		Seed = Seed * 1664525u + 1013904223u;
		const float Wn = float((Seed >> 8) & 0xFFFFu) / 32768.f - 1.f;

		// reactor: a low chord that rises with the load, and the air it moves
		const float HumF = 46.f + 30.f * Power;
		const float A0 = Turn(0, HumF), A1 = Turn(1, HumF * 1.506f);
		float S = (0.50f * FMath::Sin(A0) + 0.22f * FMath::Sin(2.f * A0 + 0.3f) + 0.07f * FMath::Sin(5.f * A0 + 1.1f) + 0.12f * FMath::Sin(A1)) * (0.085f + 0.10f * Power);
		Low[0] += (Wn - Low[0]) * 0.045f;
		S += Low[0] * (0.10f + 0.10f * Power);

		// torso twist and view tilt: a geared whine whose pitch follows how fast it turns
		const float A2 = Turn(2, 360.f + 620.f * Torso), A3 = Turn(3, 29.f);
		S += (FMath::Sin(A2) + 0.35f * FMath::Sin(2.f * A2) + 0.18f * FMath::Sin(3.f * A2 + 0.5f)) * (0.78f + 0.22f * FMath::Sin(A3))
			* (0.030f * FMath::Min(1.f, Torso * 5.f) + 0.050f * Torso);
		// legs turning the hull: the same idea an octave and a half lower
		const float A4 = Turn(4, 110.f + 150.f * Hull);
		S += (FMath::Sin(A4) + 0.30f * FMath::Sin(2.f * A4) + 0.20f * FMath::Sin(4.f * A4)) * (0.028f * FMath::Min(1.f, Hull * 4.f) + 0.035f * Hull);

		// tracks: rumble and the clatter of the links
		Low[1] += (Wn - Low[1]) * 0.012f;
		Low[2] += (Wn - Low[2]) * 0.30f;
		Turn(5, 5.f + 26.f * Speed);
		S += Tracks * Speed * (Low[1] * 1.5f + (Phase[5] < 0.14 ? (Wn - Low[2]) * 0.07f : 0.f));
		// lift fans
		const float A6 = Turn(6, 240.f + 260.f * Power);
		S += Hover * ((FMath::Sin(A6) * 0.5f + FMath::Sin(2.01f * A6) * 0.25f) * (0.035f + 0.040f * Power) + (Wn - Low[2]) * 0.012f * (0.5f + Power));
		// canopy broken: wind
		Low[3] += (Wn - Low[3]) * 0.12f;
		Low[4] += (Low[3] - Low[4]) * 0.02f;
		S += Breach * (Low[3] - Low[4]) * (0.10f + 0.5f * Speed);
		// overheated: a soft two-note-a-second warning
		Turn(7, 2.6f);
		if (Phase[7] < 0.3) S += Alarm * FMath::Sin(float(Phase[7]) / 0.3f * PI) * FMath::Sin(float(Phase[7]) * TwoPi * 340.f) * 0.05f;

		Out[Base + I] = ToPcm(S);
	}
}

TSharedPtr<FRobotCabinSound> FRobotCabinSound::Make(AActor* InOwner)
{
	TSharedPtr<FRobotCabinSound> Out = MakeShared<FRobotCabinSound>();
	Out->Owner = InOwner;
	return Out;
}

FRobotCabinSound::~FRobotCabinSound() { Stop(); }

void FRobotCabinSound::Stop()
{
	if (UAudioComponent* V = Voice.Get()) { V->Stop(); V->DestroyComponent(); }
	Voice.Reset();
	Wave.Reset();
}

void FRobotCabinSound::Update(const FRobotCabinMix& Mix)
{
	AActor* A = Owner.Get();
	UWorld* World = A ? A->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer || !GEngine || !GEngine->UseSound()) return;
	if (!Voice.IsValid() || !Wave.IsValid())
	{
		Stop();
		USoundWaveProcedural* W = NewObject<USoundWaveProcedural>(GetTransientPackage());
		W->SetSampleRate(Rate);
		W->NumChannels = 1;
		W->Duration = 10000.f; // the engine's value for "plays until stopped"
		W->SoundGroup = SOUNDGROUP_Effects;
		W->bLooping = false;
		UAudioComponent* V = NewObject<UAudioComponent>(A);
		V->bAutoActivate = false;
		V->bAllowSpatialization = false;
		V->bAutoDestroy = false;
		V->SetSound(W);
		V->RegisterComponent();
		Wave = W;
		Voice = V;
		Loop = FRobotCabinLoop();
	}
	UAudioComponent* V = Voice.Get();
	USoundWaveProcedural* W = Wave.Get();
	V->SetVolumeMultiplier(FMath::Max(0.001f, 0.55f * FRobotSound::Volume));
	// keep a little sound queued ahead; a long frame adds more, a hitch simply leaves a short silence
	const int32 Queued = W->GetAvailableAudioByteCount() / int32(sizeof(int16));
	const int32 Add = FMath::Min(int32(LoopLead * Rate) - Queued, int32(LoopMaxAdd * Rate));
	if (Add > 0)
	{
		TArray<int16> Pcm;
		Pcm.Reserve(Add);
		Loop.Render(Mix, Add, Pcm);
		W->QueueAudio(reinterpret_cast<const uint8*>(Pcm.GetData()), Pcm.Num() * int32(sizeof(int16)));
	}
	if (!V->IsPlaying()) V->Play();
}

void FRobotCabinSound::Play(ERobotCabinShot Kind, float Volume, float Pan, float Pitch)
{
	AActor* A = Owner.Get();
	UWorld* World = A ? A->GetWorld() : nullptr;
	Volume *= FRobotSound::Volume;
	if (!World || World->GetNetMode() == NM_DedicatedServer || Volume <= 0.002f) return;
	const double Now = FPlatformTime::Seconds();
	Ends.RemoveAll([Now](double E) { return E < Now; });
	if (Ends.Num() >= 10) return; // a minigun does not need more voices than this
	const TArray<int16>& Mono = Shot(Kind);
	if (Mono.Num() == 0) return;
	// equal-power pan into a stereo clip, so a shot from the left arm is heard from the left
	const float Angle = (FMath::Clamp(Pan, -1.f, 1.f) + 1.f) * PI * 0.25f;
	const float L = FMath::Cos(Angle), R = FMath::Sin(Angle);
	TArray<int16> Stereo;
	Stereo.SetNumUninitialized(Mono.Num() * 2);
	for (int32 I = 0; I < Mono.Num(); ++I)
	{
		Stereo[I * 2] = int16(float(Mono[I]) * L);
		Stereo[I * 2 + 1] = int16(float(Mono[I]) * R);
	}
	const float Dur = float(Mono.Num()) / Rate;
	USoundWaveProcedural* W = NewObject<USoundWaveProcedural>(GetTransientPackage());
	W->SetSampleRate(Rate);
	W->NumChannels = 2;
	W->Duration = Dur;
	W->SoundGroup = SOUNDGROUP_Effects;
	W->bLooping = false;
	W->QueueAudio(reinterpret_cast<const uint8*>(Stereo.GetData()), Stereo.Num() * int32(sizeof(int16)));
	Pitch = FMath::Clamp(Pitch, 0.5f, 2.f);
	UAudioComponent* AC = UGameplayStatics::SpawnSound2D(World, W, FMath::Min(Volume, 1.5f), Pitch);
	if (!AC) return;
	// a procedural wave never reports its end by itself: stop it when the clip is done
	const float Len = Dur / Pitch + 0.1f;
	Ends.Add(Now + Len);
	TWeakObjectPtr<UAudioComponent> Weak = AC;
	FTimerHandle Handle;
	World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([Weak]() { if (UAudioComponent* C = Weak.Get()) C->Stop(); }), Len, false);
}

void FRobotCabinSound::PlayAt(UWorld* World, ERobotCabinShot Kind, const FVector& Pos, float Volume, float Pitch)
{
	Volume *= FRobotSound::Volume;
	if (!World || !World->IsGameWorld() || World->GetNetMode() == NM_DedicatedServer || !GEngine || !GEngine->UseSound() || Volume <= 0.002f) return;
	static TArray<double> Ends; // when each of these voices finishes
	const double Now = FPlatformTime::Seconds();
	Ends.RemoveAll([Now](double E) { return E < Now; });
	if (Ends.Num() >= 6) return;
	const TArray<int16>& Mono = Shot(Kind);
	if (Mono.Num() == 0) return;
	// in the cabin your own guns are heard through the frame; anything further off comes through armour and glass
	const bool bDull = FRobotSound::CabinMuffle > 0.f && FVector::DistSquared(Pos, FRobotSound::CabinPos) > FMath::Square(700.f);
	if (bDull) Volume *= 1.f - 0.5f * FRobotSound::CabinMuffle;
	const float Dur = float(Mono.Num()) / Rate;
	USoundWaveProcedural* W = NewObject<USoundWaveProcedural>(GetTransientPackage());
	W->SetSampleRate(Rate);
	W->NumChannels = 1;
	W->Duration = Dur;
	W->SoundGroup = SOUNDGROUP_Effects;
	W->bLooping = false;
	W->QueueAudio(reinterpret_cast<const uint8*>(Mono.GetData()), Mono.Num() * int32(sizeof(int16)));
	Pitch = FMath::Clamp(Pitch, 0.5f, 2.f);
	UAudioComponent* AC = UGameplayStatics::SpawnSoundAtLocation(World, W, Pos, FRotator::ZeroRotator, FMath::Min(Volume, 1.5f), Pitch, 0.f, WorldFalloff(), nullptr, true);
	if (!AC) return;
	if (bDull) { AC->SetLowPassFilterEnabled(true); AC->SetLowPassFilterFrequency(FMath::Lerp(16000.f, 2400.f, FRobotSound::CabinMuffle)); }
	// a procedural wave never reports its end by itself: stop it when the clip is done
	const float Len = Dur / Pitch + 0.1f;
	Ends.Add(Now + Len);
	TWeakObjectPtr<UAudioComponent> Weak = AC;
	FTimerHandle Handle;
	World->GetTimerManager().SetTimer(Handle, FTimerDelegate::CreateLambda([Weak]() { if (UAudioComponent* C = Weak.Get()) C->Stop(); }), Len, false);
}

void FRobotCabinSound::Thump(float Strength, float Pan)
{
	Strength = FMath::Clamp(Strength, 0.f, 1.f);
	const ERobotCabinShot Kind = Strength > 0.55f ? ERobotCabinShot::ThumpLarge : Strength > 0.16f ? ERobotCabinShot::ThumpMedium : ERobotCabinShot::ThumpSmall;
	Play(Kind, 0.30f + 0.70f * Strength, Pan * 0.7f, 1.f + FMath::FRandRange(-0.05f, 0.05f));
}

void FRobotCabinSound::Clang(float Strength, float Pan, bool bGlass)
{
	Strength = FMath::Clamp(Strength, 0.f, 1.3f);
	if (bGlass) Play(ERobotCabinShot::Glass, 0.25f + 0.45f * Strength, Pan * 0.5f, 1.f + FMath::FRandRange(-0.12f, 0.12f));
	// a light hit rings high and short, a heavy one low
	Play(ERobotCabinShot::Clang, 0.16f + 0.60f * Strength, Pan * 0.8f, 1.35f - 0.5f * FMath::Min(1.f, Strength) + FMath::FRandRange(-0.06f, 0.06f));
}

void FRobotCabinSound::Step(float Strength, float Pan)
{
	Play(ERobotCabinShot::Step, 0.22f + 0.5f * FMath::Clamp(Strength, 0.f, 1.3f), Pan * 0.5f, 1.15f - 0.25f * FMath::Clamp(Strength, 0.f, 1.f) + FMath::FRandRange(-0.04f, 0.04f));
}

void FRobotCabinSound::Crackle(float Pan)
{
	Play(ERobotCabinShot::Glass, 0.14f, Pan, 1.7f + FMath::FRandRange(-0.2f, 0.2f)); // the glass tick, pitched up and quiet
}
