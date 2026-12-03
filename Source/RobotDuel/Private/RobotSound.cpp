#include "RobotSound.h"
#include "RobotNet.h"
#include "RobotDuelTypes.h"
#include "Sound/SoundWaveProcedural.h"
#include "Sound/SoundAttenuation.h"
#include "Components/AudioComponent.h"
#include "Components/SceneComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "TimerManager.h"
#include "Tickable.h"
#include "UObject/Package.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#if !UE_BUILD_SHIPPING
#include "HAL/IConsoleManager.h"
#include "Camera/PlayerCameraManager.h"
#endif

float FRobotSound::Volume = 1.f;
float FRobotSound::CabinMuffle = 0.f;
FVector FRobotSound::CabinPos = FVector::ZeroVector;

namespace
{
	struct FClip
	{
		TArray<uint8> Pcm; // 16-bit little-endian
		int32 Rate = 44100;
		int32 Channels = 1;
		float Dur = 0.f;
	};

	struct FPlayingVoice
	{
		double End = 0.0;
		TWeakObjectPtr<UAudioComponent> Audio;
		TWeakObjectPtr<UWorld> World;
		FVector Pos = FVector::ZeroVector;
		bool bBallistic = false;
		bool bLocalOwner = false;
	};

	struct FBank
	{
		bool bLoaded = false;
		TMap<FString, TArray<FClip>> Clips;
		TArray<FPlayingVoice> Ends; // expiry plus metadata for ballistic-only replacement
		TMap<FString, double> LastByName;
		TMap<FString, int32> LastTake;
		TMap<const void*, double> LastByKey;
		TMap<int32, USoundAttenuation*> Atten;
	};
	struct FRotaryVoice
	{
		TWeakObjectPtr<UAudioComponent> Audio;
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<const UObject> Owner;
		double Updated = 0.0;
		float Speed = 0.f;
		FVector Pos = FVector::ZeroVector;
		float ListenerDistanceSq = 0.f;
		bool bLocalOwner = false;
		FString Signature;
	};

	TMap<const void*, FRotaryVoice>& RotaryVoices()
	{
		static TMap<const void*, FRotaryVoice> Voices;
		return Voices;
	}

	bool RotaryListenerDistance(UWorld* World, const FVector& Pos, float& DistanceSq)
	{
		DistanceSq = TNumericLimits<float>::Max();
		if (!World || Pos.ContainsNaN()) return false;
		bool Found = false;
		for (auto It = World->GetPlayerControllerIterator(); It; ++It)
			if (const APlayerController* PC = It->Get(); PC && PC->IsLocalController())
			{
				FVector Listener; FRotator Rotation;
				PC->GetPlayerViewPoint(Listener, Rotation);
				DistanceSq = FMath::Min(DistanceSq, float(FVector::DistSquared(Pos, Listener)));
				Found = true;
			}
		return Found;
	}

	bool RotaryLocalOwner(const UObject* Owner)
	{
		const APawn* Pawn = Cast<APawn>(Owner);
		return Pawn && Pawn->IsPlayerControlled() && Pawn->IsLocallyControlled();
	}

	bool IsBallisticReport(const FString& Name)
	{
		for (const TCHAR* Prefix : {TEXT("fire_mg_mk"), TEXT("fire_minigun_mk"), TEXT("fire_hmg_mk"),
			TEXT("fire_cannon_mk"), TEXT("fire_shotgun_mk"), TEXT("fire_needler_mk")})
			if (Name.StartsWith(Prefix)) return true;
		return false;
	}

	int32 BallisticReplacement(const FBank& Bank, UWorld* World, bool bLocalOwner, const FVector& Pos)
	{
		float DistanceSq;
		if (!RotaryListenerDistance(World, Pos, DistanceSq)) return INDEX_NONE;
		int32 Worst = INDEX_NONE;
		float WorstDistanceSq = 0.f;
		for (int32 I = 0; I < Bank.Ends.Num(); ++I)
		{
			const FPlayingVoice& V = Bank.Ends[I];
			// Energy, impacts, UI, blasts and other worlds retain their existing
			// admission/lifetime behavior. Only another ballistic voice is eligible.
			if (!V.bBallistic || V.World.Get() != World) continue;
			if (!V.Audio.IsValid()) return I;
			float ExistingDistanceSq;
			if (!RotaryListenerDistance(World, V.Pos, ExistingDistanceSq)) continue;
			if (Worst == INDEX_NONE || (Bank.Ends[Worst].bLocalOwner && !V.bLocalOwner)
				|| (Bank.Ends[Worst].bLocalOwner == V.bLocalOwner && ExistingDistanceSq > WorstDistanceSq))
			{
				Worst = I;
				WorstDistanceSq = ExistingDistanceSq;
			}
		}
		if (Worst == INDEX_NONE || (!bLocalOwner && Bank.Ends[Worst].bLocalOwner)) return INDEX_NONE;
		if (bLocalOwner == Bank.Ends[Worst].bLocalOwner && DistanceSq >= WorstDistanceSq * .81f) return INDEX_NONE;
		return Worst;
	}

	bool CullRotaryVoice(FRotaryVoice& V, double Now)
	{
		UWorld* World = V.World.Get();
		return !World || !V.Owner.IsValid() || !V.Audio.IsValid() || UGameplayStatics::IsGamePaused(World)
			|| Now - V.Updated > 0.3 || FRobotSound::Volume <= 0.f
			|| !RotaryListenerDistance(World, V.Pos, V.ListenerDistanceSq)
			// Admission is at 70 m, retirement at 75 m: quiet distant motors do
			// not occupy the budget, and the boundary does not repeatedly restart.
			|| V.ListenerDistanceSq > FMath::Square(7500.f);
	}

	bool AdmitRotaryVoice(bool bLocalOwner, float DistanceSq)
	{
		const double Now = FPlatformTime::Seconds();
		const void* WorstKey = nullptr;
		FRotaryVoice* Worst = nullptr;
		for (auto It = RotaryVoices().CreateIterator(); It; ++It)
		{
			FRotaryVoice& V = It.Value();
			if (CullRotaryVoice(V, Now))
			{
				if (UAudioComponent* A = V.Audio.Get()) A->Stop();
				It.RemoveCurrent();
				continue;
			}
			if (!Worst || (Worst->bLocalOwner && !V.bLocalOwner)
				|| (Worst->bLocalOwner == V.bLocalOwner && V.ListenerDistanceSq > Worst->ListenerDistanceSq))
			{
				WorstKey = It.Key();
				Worst = &V;
			}
		}
		if (RotaryVoices().Num() < 16) return true;
		if (!Worst || (!bLocalOwner && Worst->bLocalOwner)) return false;
		// A local robot outranks remote motors. Otherwise demand a 10% distance
		// advantage to prevent the last two moving sources trading voices each tick.
		if (bLocalOwner == Worst->bLocalOwner && DistanceSq >= Worst->ListenerDistanceSq * .81f) return false;
		FRobotSound::StopRotary(WorstKey);
		return true;
	}

	// Actor ticks stop during pause. This small, pause-aware watchdog also catches
	// a removed remote pawn or a weapon that ceased updating without an EndPlay.
	class FRotaryMaintenance : public FTickableGameObject
	{
	public:
		FRotaryMaintenance()
		{
			FWorldDelegates::OnWorldCleanup.AddRaw(this, &FRotaryMaintenance::WorldCleanup);
		}
		~FRotaryMaintenance()
		{
			FWorldDelegates::OnWorldCleanup.RemoveAll(this);
		}
		virtual bool IsTickable() const override { return RotaryVoices().Num() > 0; }
		virtual bool IsTickableWhenPaused() const override { return true; }
		virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(FRotaryMaintenance, STATGROUP_Tickables); }
		virtual void Tick(float DeltaTime) override
		{
			const double Now = FPlatformTime::Seconds();
			for (auto It = RotaryVoices().CreateIterator(); It; ++It)
			{
				FRotaryVoice& V = It.Value();
				if (CullRotaryVoice(V, Now))
				{
					if (UAudioComponent* A = V.Audio.Get()) A->Stop();
					It.RemoveCurrent();
				}
			}
		}
	private:
		void WorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources)
		{
			FRobotSound::StopAllRotary(World);
		}
	};

	FBank& Bank()
	{
		static FBank B;
		return B;
	}

	int32 U32(const TArray<uint8>& B, int32 I) { return int32(B[I]) | (int32(B[I + 1]) << 8) | (int32(B[I + 2]) << 16) | (int32(B[I + 3]) << 24); }
	int32 U16(const TArray<uint8>& B, int32 I) { return int32(B[I]) | (int32(B[I + 1]) << 8); }

	bool ParseWav(const TArray<uint8>& B, FClip& Out)
	{
		if (B.Num() < 44 || FMemory::Memcmp(B.GetData(), "RIFF", 4) != 0 || FMemory::Memcmp(B.GetData() + 8, "WAVE", 4) != 0) return false;
		int32 Fmt = 0, Ch = 0, Bits = 0, Rate = 0;
		int32 P = 12;
		while (P + 8 <= B.Num())
		{
			const int32 Size = U32(B, P + 4), D = P + 8;
			if (Size < 0) return false;
			if (FMemory::Memcmp(B.GetData() + P, "fmt ", 4) == 0 && D + 16 <= B.Num())
			{
				Fmt = U16(B, D); Ch = U16(B, D + 2); Rate = U32(B, D + 4); Bits = U16(B, D + 14);
			}
			else if (FMemory::Memcmp(B.GetData() + P, "data", 4) == 0)
			{
				if (Fmt != 1 || Bits != 16 || Ch < 1 || Rate <= 0) return false;
				const int32 N = FMath::Min(Size, B.Num() - D) & ~1;
				Out.Pcm.Append(B.GetData() + D, N);
				Out.Rate = Rate;
				Out.Channels = Ch;
				Out.Dur = float(N) / (2.f * Ch * Rate);
				return N > 0;
			}
			P = D + Size + (Size & 1);
		}
		return false;
	}

	void LoadBank()
	{
		FBank& K = Bank();
		if (K.bLoaded) return;
		K.bLoaded = true;
		const FString Dir = FPaths::ProjectContentDir() / TEXT("Audio");
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.wav")), true, false);
		int32 Ok = 0;
		for (const FString& F : Files)
		{
			TArray<uint8> Bytes;
			if (!FFileHelper::LoadFileToArray(Bytes, *(Dir / F))) continue;
			FClip C;
			if (!ParseWav(Bytes, C)) continue;
			FString Base = FPaths::GetBaseFilename(F);
			int32 Us = INDEX_NONE;
			// "hit_metal_v2" -> take 2 of "hit_metal"
			if (Base.FindLastChar(TEXT('_'), Us) && Base.Mid(Us + 1, 1) == TEXT("v") && Base.Mid(Us + 2).IsNumeric()) Base = Base.Left(Us);
			K.Clips.FindOrAdd(Base).Add(MoveTemp(C));
			++Ok;
		}
		UE_LOG(LogTemp, Log, TEXT("RobotSound: loaded %d of %d sounds from %s"), Ok, Files.Num(), *Dir);
	}

	/** Shared 3D settings per range: natural falloff, and far sounds lose their top end like they do outdoors. */
	USoundAttenuation* Atten(float RangeM)
	{
		const int32 Key = FMath::Max(1, FMath::RoundToInt(RangeM / 10.f));
		FBank& K = Bank();
		if (USoundAttenuation** F = K.Atten.Find(Key)) if (IsValid(*F)) return *F;
		const float R = Key * 10.f * 100.f; // cm
		USoundAttenuation* A = NewObject<USoundAttenuation>(GetTransientPackage());
		A->AddToRoot();
		FSoundAttenuationSettings& S = A->Attenuation;
		S.bAttenuate = true;
		S.bSpatialize = true;
		// Blasts and laser discharges are dry source sounds. A global room send
		// would give open beaches/deserts an enclosed acoustic signature.
		S.bEnableReverbSend = false;
		S.AttenuationShape = EAttenuationShape::Sphere;
		S.AttenuationShapeExtents = FVector(FMath::Min(R * 0.06f, 1500.f), 0.f, 0.f); // full volume close by
		S.FalloffDistance = R;
		S.DistanceAlgorithm = EAttenuationDistanceModel::NaturalSound;
		S.dBAttenuationAtMax = -48.f;
		S.bAttenuateWithLPF = true;
		S.LPFRadiusMin = R * 0.12f;
		S.LPFRadiusMax = R;
		S.LPFFrequencyAtMin = 20000.f;
		S.LPFFrequencyAtMax = 2200.f;
		K.Atten.Add(Key, A);
		return A;
	}

	/** True when Key fired this family less than Gap seconds ago (and marks it otherwise). */
	bool Throttled(const void* Key, double Gap)
	{
		if (!Key || Gap <= 0.0) return false;
		const double Now = FPlatformTime::Seconds();
		double& Last = Bank().LastByKey.FindOrAdd(Key, -100.0);
		if (Now - Last < Gap) return true;
		Last = Now;
		return false;
	}
}

bool FRobotSound::LoadWav(const FString& File, TArray<uint8>& Pcm, int32& Rate, int32& Channels)
{
	TArray<uint8> Bytes;
	FClip C;
	if (!FFileHelper::LoadFileToArray(Bytes, *File, FILEREAD_Silent) || !ParseWav(Bytes, C)) return false;
	Pcm = MoveTemp(C.Pcm);
	Rate = C.Rate;
	Channels = C.Channels;
	return true;
}

UAudioComponent* FRobotSound::Play(const UObject* WorldContext, const FString& Name, const FVector& Pos, float Vol, float RangeM, float PitchJitter, bool bImportant, float BasePitch)
{
	// online: sounds the clients cannot make themselves are sent (footsteps, leg servos, rocket noise and menu beeps are local)
	TOptional<FRobotNetFxScope> NetRec;
	if (!Name.StartsWith(TEXT("step_")) && !Name.StartsWith(TEXT("leg_")) && Name != TEXT("rocket_loop") && !Name.StartsWith(TEXT("ui_")))
		NetRec.Emplace(WorldContext, [&]{
		FRobotNetEvent E(ERobotNetEv::SndPlay);
		E.SetStr(Name).SetA(Pos).SetF(0, Vol).SetF(1, RangeM).SetF(2, PitchJitter).SetFlag(FRobotNetEvent::FB1, bImportant);
		return E; });
	if (!GEngine || Volume <= 0.f || Vol <= 0.f) return nullptr;
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull);
	if (!World || World->GetNetMode() == NM_DedicatedServer || !World->IsGameWorld()) return nullptr;
	LoadBank();
	FBank& K = Bank();
	TArray<FClip>* Takes = K.Clips.Find(Name);
	if (!Takes || Takes->Num() == 0) return nullptr;

	// voice budget: drop small sounds first when the fight gets busy
	const double Now = FPlatformTime::Seconds();
	K.Ends.RemoveAll([Now](const FPlayingVoice& V) { return V.End < Now; });
	const bool bBallistic = IsBallisticReport(Name);
	const bool bLocalOwner = bBallistic && RotaryLocalOwner(WorldContext);
	if (K.Ends.Num() >= (bImportant ? 96 : 60))
	{
		const int32 Replace = bBallistic ? BallisticReplacement(K, World, bLocalOwner, Pos) : INDEX_NONE;
		if (Replace == INDEX_NONE) return nullptr;
		if (UAudioComponent* Old = K.Ends[Replace].Audio.Get()) Old->Stop();
		K.Ends.RemoveAtSwap(Replace);
	}
	double& Last = K.LastByName.FindOrAdd(Name, -100.0);
	// Actual shots have already passed their weapon's cadence gate. A global
	// family gate erased rounds from fast rotary guns and alternating mounts.
	if (!bImportant && !Name.StartsWith(TEXT("fire_")) && Now - Last < 0.018) return nullptr;
	Last = Now;

	int32 Take = FMath::RandRange(0, Takes->Num() - 1);
	if (Takes->Num() > 1)
		if (const int32* Previous = K.LastTake.Find(Name); Previous && *Previous == Take)
			Take = (Take + FMath::RandRange(1, Takes->Num() - 1)) % Takes->Num();
	K.LastTake.Add(Name, Take);
	const FClip& C = (*Takes)[Take];
	USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(GetTransientPackage());
	Wave->SetSampleRate(C.Rate);
	Wave->NumChannels = C.Channels;
	Wave->Duration = C.Dur;
	Wave->SoundGroup = SOUNDGROUP_Effects;
	Wave->bLooping = false;
	Wave->QueueAudio(C.Pcm.GetData(), C.Pcm.Num());

	const float Pitch = FMath::Clamp(BasePitch, 0.4f, 2.5f) * (1.f + FMath::FRandRange(-PitchJitter, PitchJitter));
	// cockpit view: the robot's own guns and feet come through its frame, the rest of the fight through armour
	float CabinGain = 1.f, CabinLowPass = 0.f;
	if (CabinMuffle > 0.f && !Name.StartsWith(TEXT("ui_")))
	{
		const bool bAmbient = Name.StartsWith(TEXT("al_")) || Name.StartsWith(TEXT("wind_"));
		if (!bAmbient && FVector::DistSquared(Pos, CabinPos) < FMath::Square(700.f)) CabinGain = 1.f + 0.25f * CabinMuffle;
		else { CabinGain = 1.f - 0.3f * CabinMuffle; CabinLowPass = FMath::Lerp(16000.f, 2400.f, CabinMuffle); }
	}
	UAudioComponent* AC = UGameplayStatics::SpawnSoundAtLocation(World, Wave, Pos, FRotator::ZeroRotator, Vol * Volume * CabinGain, Pitch, 0.f, Atten(RangeM), nullptr, true);
	if (!AC) return nullptr;
	if (CabinLowPass > 0.f) { AC->SetLowPassFilterEnabled(true); AC->SetLowPassFilterFrequency(CabinLowPass); }
	// a procedural wave never reports its end by itself: stop it when the clip is done
	const float Len = C.Dur / FMath::Max(0.5f, Pitch) + 0.025f;
	FPlayingVoice Voice;
	Voice.End = Now + Len;
	Voice.Audio = AC;
	Voice.World = World;
	Voice.Pos = Pos;
	Voice.bBallistic = bBallistic;
	Voice.bLocalOwner = bLocalOwner;
	K.Ends.Add(MoveTemp(Voice));
	TWeakObjectPtr<UAudioComponent> WA = AC;
	FTimerHandle H;
	World->GetTimerManager().SetTimer(H, FTimerDelegate::CreateLambda([WA]() { if (UAudioComponent* A = WA.Get()) A->Stop(); }), Len, false);
	return AC;
}

FString FRobotSound::GunFamily(const FWeaponDef& D)
{
	const FString& K = D.Kind;
	if (K == TEXT("rocket")) return TEXT("rocket");
	if (K == TEXT("shell")) return D.Damage >= 55.f ? TEXT("mortar") : TEXT("grenade");
	if (K == TEXT("rail")) return TEXT("rail");
	if (K == TEXT("beam")) return TEXT("laser");
	if (K == TEXT("flame")) return TEXT("flame");
	if (K == TEXT("arc")) return TEXT("arc");
	if (K == TEXT("plasma")) return TEXT("plasma");
	// bullets
	// Fusion can cross damage thresholds: the physical rotary still has to sound
	// like a rotary instead of becoming an autocannon at the next upgrade.
	if (D.Fx == TEXT("rotary") || D.FuseBase == TEXT("minigun")) return TEXT("minigun");
	if (D.Pellets > 1) return TEXT("shotgun");
	if (D.Damage >= 20.f) return TEXT("cannon");
	if (D.Salvo > 1 && D.Speed >= 220.f) return TEXT("needler");
	if (D.FireRate >= 13.f) return TEXT("minigun");
	if (D.Damage >= 9.f) return TEXT("hmg");
	return TEXT("mg");
}

void FRobotSound::Fire(const UObject* WorldContext, const FWeaponDef& D, int32 Level, const FVector& Pos, const void* Key)
{
	const FString Fam = GunFamily(D);
	// Every ballistic clip is exactly one shot. Throttling rotary guns at 40 ms
	// skipped alternate reports above 25 rounds/s and broke the audible cadence.
	const double Gap = Fam == TEXT("flame") ? 0.16 : Fam == TEXT("laser") ? 0.09 : 0.0;
	if (Throttled(Key, Gap)) return;
	const int32 Mk = FMath::Clamp(Level + 1, 1, 6);
	float Vol = 0.8f, Range = 160.f;
	if (Fam == TEXT("mg")) { Vol = 0.62f; Range = 140.f; }
	else if (Fam == TEXT("needler")) { Vol = 0.64f; Range = 155.f; }
	else if (Fam == TEXT("minigun")) { Vol = 0.55f; Range = 140.f; }
	else if (Fam == TEXT("hmg")) { Vol = 0.72f; Range = 170.f; }
	else if (Fam == TEXT("cannon") || Fam == TEXT("shotgun")) { Vol = 0.9f; Range = 220.f; }
	else if (Fam == TEXT("mortar") || Fam == TEXT("rail")) { Vol = 1.f; Range = 240.f; }
	else if (Fam == TEXT("laser")) { Vol = 0.70f + (Mk-1)*0.025f; Range = 145.f + (Mk-1)*8.f; }
	else if (Fam == TEXT("arc")) { Vol = 0.6f; Range = 110.f; }
	else if (Fam == TEXT("flame")) { Vol = 0.7f; Range = 90.f; }
	FString Name = FString::Printf(TEXT("fire_%s_mk%d"), *Fam, Mk);
	if (D.Kind == TEXT("bullet") && D.FuseTier >= 2)
		Name += FString::Printf(TEXT("_tier%d"), FMath::Min(D.FuseTier, 3));
	Play(WorldContext, Name, Pos, Vol, Range, D.Kind == TEXT("bullet") ? 0.009f : Fam == TEXT("laser") ? 0.012f : 0.035f, Fam == TEXT("rail") || Fam == TEXT("mortar"));
}

void FRobotSound::StopRotary(const void* Key)
{
	if (FRotaryVoice* Voice = RotaryVoices().Find(Key))
	{
		if (UAudioComponent* A = Voice->Audio.Get()) A->Stop();
		RotaryVoices().Remove(Key);
	}
}

void FRobotSound::StopAllRotary(const UObject* WorldContext)
{
	UWorld* World = WorldContext && GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	for (auto It = RotaryVoices().CreateIterator(); It; ++It)
		if (!WorldContext || It.Value().World.Get() == World)
		{
			if (UAudioComponent* A = It.Value().Audio.Get()) A->Stop();
			It.RemoveCurrent();
		}
}

void FRobotSound::UpdateRotary(const UObject* WorldContext, const FWeaponDef& D, const FVector& Pos, const void* Key, float Speed01, float Dt)
{
	if (!Key) return;
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull) : nullptr;
	const float Speed = FMath::IsFinite(Speed01) ? FMath::Clamp(Speed01, 0.f, 1.f) : 0.f;
	if (!GEngine || !GEngine->UseSound() || !World || !World->bAllowAudioPlayback
		|| !World->IsGameWorld() || World->GetNetMode() == NM_DedicatedServer
		|| UGameplayStatics::IsGamePaused(World) || Volume <= 0.f || Speed <= 0.004f)
	{
		StopRotary(Key);
		return;
	}
	float DistanceSq = 0.f;
	if (!RotaryListenerDistance(World, Pos, DistanceSq) || DistanceSq > FMath::Square(7500.f))
	{
		StopRotary(Key);
		return;
	}
	static FRotaryMaintenance Maintenance;
	LoadBank();
	const bool Heavy = D.Damage >= 16.f || D.FuseTier >= 3;
	const bool bLocalOwner = RotaryLocalOwner(WorldContext);
	const FString Signature = FString::Printf(TEXT("%s:%d:%s"), *D.Name, D.FuseTier, *D.Fx);
	FRotaryVoice* Existing = RotaryVoices().Find(Key);
	if (Existing && (Existing->World.Get() != World || Existing->Owner.Get() != WorldContext || Existing->Signature != Signature || !Existing->Audio.IsValid()))
	{
		StopRotary(Key);
		Existing = nullptr;
	}
	if (!Existing)
	{
		// Motors have their own small budget, leaving the one-shot budget for the
		// actual reports. They are local continuous sources, never network events.
		if (DistanceSq > FMath::Square(7000.f) || !AdmitRotaryVoice(bLocalOwner, DistanceSq)) return;
		const TArray<FClip>* Takes = Bank().Clips.Find(Heavy ? TEXT("rotary_motor_heavy") : TEXT("rotary_motor"));
		if (!Takes || Takes->IsEmpty()) return;
		const FClip& Clip = (*Takes)[0];
		USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(GetTransientPackage());
		Wave->SetSampleRate(Clip.Rate);
		Wave->NumChannels = Clip.Channels;
		Wave->Duration = INDEFINITELY_LOOPING_DURATION;
		Wave->SoundGroup = SOUNDGROUP_Effects;
		Wave->bLooping = false; // the seamless PCM is refilled, not respawned
		const auto Pcm = MakeShared<TArray<uint8>, ESPMode::ThreadSafe>(Clip.Pcm);
		Wave->OnSoundWaveProceduralUnderflow.BindLambda([Pcm](USoundWaveProcedural* InWave, int32 SamplesRequired)
		{
			const int32 BytesNeeded = FMath::Max(1, SamplesRequired) * int32(sizeof(int16));
			for (int32 Bytes = 0; Bytes < BytesNeeded; Bytes += Pcm->Num())
				InWave->QueueAudio(Pcm->GetData(), Pcm->Num());
		});
		Wave->QueueAudio(Pcm->GetData(), Pcm->Num());
		UAudioComponent* Audio = UGameplayStatics::SpawnSoundAtLocation(World, Wave, Pos, FRotator::ZeroRotator,
			0.001f, 0.35f + 0.9f * Speed, 0.f, Atten(65.f), nullptr, true);
		if (!Audio) return;
		FRotaryVoice Voice;
		Voice.Audio = Audio;
		Voice.World = World;
		Voice.Owner = WorldContext;
		Voice.Speed = Speed;
		Voice.Pos = Pos;
		Voice.ListenerDistanceSq = DistanceSq;
		Voice.bLocalOwner = bLocalOwner;
		Voice.Signature = Signature;
		Existing = &RotaryVoices().Add(Key, MoveTemp(Voice));
	}
	FRotaryVoice& Voice = *Existing;
	Voice.Updated = FPlatformTime::Seconds();
	Voice.Pos = Pos;
	Voice.ListenerDistanceSq = DistanceSq;
	Voice.bLocalOwner = bLocalOwner;
	// Smooth quantized remote snapshots, but keep the audible rise and fall
	// locked to the mechanism instead of introducing a second spin-up timer.
	Voice.Speed = FMath::FInterpTo(Voice.Speed, Speed, FMath::Clamp(Dt, 0.f, 0.1f), 24.f);
	UAudioComponent* Audio = Voice.Audio.Get();
	if (!Audio) return;
	Audio->SetWorldLocation(Pos);
	Audio->SetPitchMultiplier((Heavy ? 0.31f : 0.38f) + 0.92f * Voice.Speed);
	const bool Own = CabinMuffle > 0.f && FVector::DistSquared(Pos, CabinPos) < FMath::Square(700.f);
	const float CabinGain = Own ? 1.f + 0.1f * CabinMuffle : 1.f - 0.3f * CabinMuffle;
	Audio->SetVolumeMultiplier(Volume * CabinGain * (Heavy ? 0.25f : 0.21f) * FMath::Pow(Voice.Speed, 0.75f));
	Audio->SetLowPassFilterEnabled(CabinMuffle > 0.f && !Own);
	if (CabinMuffle > 0.f && !Own) Audio->SetLowPassFilterFrequency(FMath::Lerp(16000.f, 2400.f, CabinMuffle));
}

void FRobotSound::Impact(const UObject* WorldContext, ERobotSurface Surface, float Damage, bool bRicochet, const FVector& Pos)
{
	const float Vol = FMath::Clamp(0.45f + Damage / 60.f, 0.45f, 1.f);
	if (bRicochet) { Play(WorldContext, TEXT("ricochet"), Pos, Vol * 0.7f, 70.f, 0.04f); return; }
	const bool bHeavy = Damage >= 22.f;
	switch (Surface)
	{
	case ERobotSurface::Metal: Play(WorldContext, bHeavy ? TEXT("hit_metalheavy") : TEXT("hit_metal"), Pos, Vol * 0.9f, bHeavy ? 110.f : 80.f, 0.035f); break;
	case ERobotSurface::Concrete: Play(WorldContext, bHeavy ? TEXT("hit_concreteheavy") : TEXT("hit_concrete"), Pos, Vol, bHeavy ? 90.f : 60.f, 0.08f); break;
	default: Play(WorldContext, TEXT("hit_dirt"), Pos, Vol * 0.85f, 55.f, 0.1f); break;
	}
}

void FRobotSound::Explosion(const UObject* WorldContext, float RadiusM, const FString& Blast, const FVector& Pos)
{
	FString Name = Blast == TEXT("plasma") ? TEXT("expl_plasma") : Blast == TEXT("fire") ? TEXT("expl_fire")
		: RadiusM < 2.2f ? TEXT("expl_small") : RadiusM < 4.5f ? TEXT("expl_medium") : TEXT("expl_large");
	Play(WorldContext, Name, Pos, FMath::Clamp(0.65f + RadiusM * 0.08f, 0.65f, 1.f), 320.f, 0.06f, true);
}

void FRobotSound::PartDestroyed(const UObject* WorldContext, const FVector& Pos)
{
	Play(WorldContext, TEXT("part_destroyed"), Pos, 0.9f, 220.f, 0.06f, true);
}

void FRobotSound::RobotDestroyed(const UObject* WorldContext, const FVector& Pos)
{
	Play(WorldContext, TEXT("robot_destroyed"), Pos, 1.f, 400.f, 0.03f, true);
}

UAudioComponent* FRobotSound::RocketLoop(const UObject* WorldContext, const FVector& Pos)
{
	static double LastT = -100.0;
	static int32 Burst = 0;
	const double Now = FPlatformTime::Seconds();
	if (Now - LastT > 0.25) Burst = 0;
	LastT = Now;
	if (++Burst > 4) return nullptr; // a swarm salvo: a few loops already sound like many
	return Play(WorldContext, TEXT("rocket_loop"), Pos, 0.75f, 110.f, 0.06f, true);
}

UAudioComponent* FRobotSound::Loop(USceneComponent* Parent, const FString& Name, float Vol, float RangeM, float Pitch)
{
	if (!GEngine || !Parent || Volume <= 0.f) return nullptr;
	UWorld* World = Parent->GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer || !World->IsGameWorld()) return nullptr;
	LoadBank();
	const TArray<FClip>* Takes = Bank().Clips.Find(Name);
	if (!Takes || Takes->Num() == 0) return nullptr;
	// the bank is loaded once and never changed, so the audio thread may read the clip for as long as the game runs
	const FClip& C = (*Takes)[0];
	const uint8* Data = C.Pcm.GetData();
	const int32 Bytes = C.Pcm.Num(), Frame = 2 * C.Channels;
	if (Bytes < Frame * 64) return nullptr;
	USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(GetTransientPackage());
	Wave->SetSampleRate(C.Rate);
	Wave->NumChannels = C.Channels;
	Wave->Duration = 10000.f; // the engine's value for "goes on until stopped"
	Wave->SoundGroup = SOUNDGROUP_Effects;
	Wave->bLooping = false;
	const int32 Start = FMath::RandRange(0, Bytes / Frame - 1) * Frame;
	Wave->QueueAudio(Data + Start, Bytes - Start);
	// whenever the mixer runs dry it is handed the whole loop again
	Wave->OnSoundWaveProceduralUnderflow.BindLambda([Data, Bytes](USoundWaveProcedural* W, int32) { W->QueueAudio(Data, Bytes); });
	return UGameplayStatics::SpawnSoundAttached(Wave, Parent, NAME_None, FVector::ZeroVector, FRotator::ZeroRotator, EAttachLocation::KeepRelativeOffset,
		true, FMath::Max(0.001f, Vol * Volume), FMath::Clamp(Pitch, 0.4f, 2.5f), 0.f, Atten(RangeM), nullptr, false);
}

int32 FRobotSound::Voices()
{
	FBank& K = Bank();
	const double Now = FPlatformTime::Seconds();
	K.Ends.RemoveAll([Now](const FPlayingVoice& V) { return V.End < Now; });
	return K.Ends.Num();
}

#if !UE_BUILD_SHIPPING
namespace
{
	void WeaponAudioReview(const TArray<FString>& Args, UWorld* World)
	{
		if (!World) return;
		LoadBank();
		int32 Passed = 0, Failed = 0, Clips = 0;
		auto Check = [&](bool Good, const TCHAR* Label)
		{
			Good ? ++Passed : ++Failed;
			UE_LOG(LogTemp, Display, TEXT("WEAPON_AUDIO_TEST %s: %s"), Good ? TEXT("PASS") : TEXT("FAIL"), Label);
		};
		bool BankValid = true;
		for (const TCHAR* Family : {TEXT("mg"), TEXT("minigun"), TEXT("hmg"), TEXT("cannon"), TEXT("shotgun"), TEXT("needler")})
			for (int32 Mk = 1; Mk <= 6; ++Mk)
				for (int32 Tier : {0, 2, 3})
				{
					FString Name = FString::Printf(TEXT("fire_%s_mk%d"), Family, Mk);
					if (Tier) Name += FString::Printf(TEXT("_tier%d"), Tier);
					const TArray<FClip>* Takes = Bank().Clips.Find(Name);
					BankValid &= Takes && Takes->Num() == (Tier ? 2 : 4);
					if (!Takes) continue;
					for (const FClip& C : *Takes)
					{
						++Clips;
						BankValid &= C.Rate == 44100 && C.Channels == 1 && C.Dur >= .1f && C.Dur <= .45f;
						const int16* Samples = reinterpret_cast<const int16*>(C.Pcm.GetData());
						for (int32 I = 0; I < C.Pcm.Num() / 2; ++I) BankValid &= FMath::Abs(int32(Samples[I])) <= 27853;
					}
				}
		Check(BankValid && Clips == 288, TEXT("288 ballistic reports load with separate MK and fusion tiers, short tails and headroom"));
		bool MotorsValid = true;
		for (const TCHAR* Name : {TEXT("rotary_motor"), TEXT("rotary_motor_heavy")})
		{
			const TArray<FClip>* Takes = Bank().Clips.Find(Name);
			MotorsValid &= Takes && Takes->Num() == 1;
			if (!Takes || Takes->IsEmpty()) continue;
			const FClip& C = (*Takes)[0];
			MotorsValid &= C.Rate == 44100 && C.Channels == 1 && FMath::IsNearlyEqual(C.Dur, 2.f);
			if (C.Pcm.Num() >= 4)
			{
				const int16* Samples = reinterpret_cast<const int16*>(C.Pcm.GetData());
				MotorsValid &= FMath::Abs(int32(Samples[0]) - int32(Samples[C.Pcm.Num() / 2 - 1])) < 164;
			}
		}
		Check(MotorsValid, TEXT("both positional drive loops load with continuous sample boundaries"));
		FWeaponDef D; D.Name = TEXT("Audio review rotary"); D.Kind = TEXT("bullet"); D.FuseBase = TEXT("minigun"); D.Damage = 60.f; D.FuseTier = 3;
		Check(FRobotSound::GunFamily(D) == TEXT("minigun"), TEXT("upgrading rotary damage does not change its report into a cannon"));
		static int32 ReviewKey = 0;
		FVector Pos = FVector::ZeroVector;
		if (auto* PC = World->GetFirstPlayerController()) if (PC->PlayerCameraManager) Pos = PC->PlayerCameraManager->GetCameraLocation();
		const float PreviousVolume = FRobotSound::Volume;
		FRobotSound::Volume = .02f;
		FRobotSound::UpdateRotary(World, D, Pos, &ReviewKey, .1f, .016f);
		UAudioComponent* Initial = RotaryVoices().Contains(&ReviewKey) ? RotaryVoices()[&ReviewKey].Audio.Get() : nullptr;
		const float SlowPitch = Initial ? Initial->PitchMultiplier : 0.f;
		for (int32 I = 0; I < 60; ++I) FRobotSound::UpdateRotary(World, D, Pos, &ReviewKey, 1.f, .016f);
		UAudioComponent* Fast = RotaryVoices().Contains(&ReviewKey) ? RotaryVoices()[&ReviewKey].Audio.Get() : nullptr;
		Check(Initial && Fast == Initial && Fast->IsPlaying() && Fast->PitchMultiplier > SlowPitch, TEXT("60 speed updates retain one playing voice and raise its pitch"));
		for (int32 I = 0; I < 30; ++I) FRobotSound::UpdateRotary(World, D, Pos, &ReviewKey, .12f, .016f);
		Check(Fast && Fast->PitchMultiplier < .5f, TEXT("coasting lowers the same motor voice with the actual rotor"));
		FRobotSound::UpdateRotary(World, D, Pos, &ReviewKey, 0.f, .016f);
		Check(!RotaryVoices().Contains(&ReviewKey), TEXT("a stationary rotor releases its procedural voice"));
		// Run in a quiet review world: this bounded stress test retires the current
		// world's motors, which active robots can recreate on their next update.
		FRobotSound::StopAllRotary(World);
		static int32 BudgetKeys[18] = {};
		for (int32 I = 0; I < 16; ++I)
			FRobotSound::UpdateRotary(World, D, Pos + FVector(4000.f + I * 100.f, 0.f, 0.f), &BudgetKeys[I], 1.f, .016f);
		const int32 FullCount = RotaryVoices().Num();
		FRobotSound::UpdateRotary(World, D, Pos + FVector(6900.f, 0.f, 0.f), &BudgetKeys[16], 1.f, .016f);
		FRobotSound::UpdateRotary(World, D, Pos + FVector(10000.f, 0.f, 0.f), &BudgetKeys[17], 1.f, .016f);
		Check(FullCount == 16 && RotaryVoices().Num() == 16 && !RotaryVoices().Contains(&BudgetKeys[16]) && !RotaryVoices().Contains(&BudgetKeys[17]),
			TEXT("16-motor budget rejects a seventeenth distant source and an inaudible source"));
		FRobotSound::UpdateRotary(World, D, Pos, &ReviewKey, .8f, .016f);
		UAudioComponent* Near = RotaryVoices().Contains(&ReviewKey) ? RotaryVoices()[&ReviewKey].Audio.Get() : nullptr;
		Check(Near && RotaryVoices().Num() == 16 && !RotaryVoices().Contains(&BudgetKeys[15]),
			TEXT("a close motor replaces the farthest budgeted source"));
		FRobotSound::UpdateRotary(World, D, Pos, &ReviewKey, .9f, .016f);
		Check(Near && RotaryVoices().Contains(&ReviewKey) && RotaryVoices()[&ReviewKey].Audio.Get() == Near,
			TEXT("distance admission retains the same near voice across updates"));
		FRobotSound::UpdateRotary(World, D, Pos + FVector(8000.f, 0.f, 0.f), &BudgetKeys[0], 1.f, .016f);
		Check(!RotaryVoices().Contains(&BudgetKeys[0]), TEXT("an existing motor releases its slot after leaving audible range"));
		for (const int32& Key : BudgetKeys) FRobotSound::StopRotary(&Key);
		FRobotSound::StopRotary(&ReviewKey);
		// Exercise the actual report path, not a synthetic priority model. Use the
		// long cannon take so every voice remains live throughout this bounded test.
		for (const FPlayingVoice& Voice : Bank().Ends) if (UAudioComponent* A = Voice.Audio.Get()) A->Stop();
		Bank().Ends.Reset();
		UAudioComponent* Protected = FRobotSound::Play(World, TEXT("fire_laser_mk6"), Pos, .1f, 160.f, 0.f, true);
		TArray<TWeakObjectPtr<UAudioComponent>> FarReports;
		for (int32 I = 0; I < 59; ++I)
			FarReports.Add(FRobotSound::Play(World, TEXT("fire_cannon_mk6_tier3"), Pos + FVector(3000.f + I * 20.f, 0.f, 0.f), .1f, 220.f, 0.f));
		Check(Protected && Bank().Ends.Num() == 60 && FarReports.Num() == 59 && FarReports.Last().IsValid(),
			TEXT("normal report admission stays at 60 voices with one protected energy report"));
		UAudioComponent* FarRejected = FRobotSound::Play(World, TEXT("fire_cannon_mk6_tier3"), Pos + FVector(10000.f, 0.f, 0.f), .1f, 220.f, 0.f);
		UAudioComponent* EnergyRejected = FRobotSound::Play(World, TEXT("fire_laser_mk1"), Pos, .1f, 160.f, 0.f);
		Check(!FarRejected && !EnergyRejected && Bank().Ends.Num() == 60,
			TEXT("a farther ballistic and a normal energy report cannot grow or steal the full budget"));
		APawn* LocalPawn = nullptr;
		for (auto It = World->GetPlayerControllerIterator(); It; ++It)
			if (APlayerController* PC = It->Get(); PC && PC->IsLocalController()) { LocalPawn = PC->GetPawn(); break; }
		const bool LocalPriority = RotaryLocalOwner(LocalPawn);
		// With a possessed player, place its shot farther than the remote shots to
		// prove owner priority wins. In a menu review world, verify nearest fallback.
		const UObject* PriorityContext = LocalPriority ? static_cast<const UObject*>(LocalPawn) : static_cast<const UObject*>(World);
		UAudioComponent* PriorityReport = FRobotSound::Play(PriorityContext, TEXT("fire_cannon_mk6_tier3"), Pos + FVector(LocalPriority ? 6000.f : 0.f, 0.f, 0.f), .1f, 220.f, 0.f);
		auto Tracked = [](UAudioComponent* Audio)
		{
			return Audio && Bank().Ends.ContainsByPredicate([Audio](const FPlayingVoice& Voice) { return Voice.Audio.Get() == Audio; });
		};
		UAudioComponent* Evicted = FarReports.Last().Get();
		Check(Tracked(PriorityReport) && Bank().Ends.Num() == 60 && !Tracked(Evicted) && (!Evicted || !Evicted->IsPlaying()),
			TEXT("a local-owner or nearest report stops and replaces the exact lower-priority ballistic voice"));
		if (!LocalPriority) UE_LOG(LogTemp, Display, TEXT("WEAPON_AUDIO_TEST_NOTE local owner assertion uses nearest fallback: no possessed local pawn"));
		UAudioComponent* NearReport = FRobotSound::Play(World, TEXT("fire_cannon_mk6_tier3"), Pos, .1f, 220.f, 0.f);
		FRobotSound::Play(World, TEXT("fire_cannon_mk6_tier3"), Pos + FVector(10000.f, 0.f, 0.f), .1f, 220.f, 0.f);
		Check(Tracked(NearReport) && Tracked(PriorityReport) && Tracked(Protected) && Protected->IsPlaying() && Bank().Ends.Num() == 60,
			TEXT("near and player-priority reports remain admitted while the nonballistic voice is protected"));
		for (const FPlayingVoice& Voice : Bank().Ends) if (UAudioComponent* A = Voice.Audio.Get()) A->Stop();
		Bank().Ends.Reset();
		FRobotSound::Volume = PreviousVolume;
		UE_LOG(LogTemp, Display, TEXT("WEAPON_AUDIO_TEST_COMPLETE passed=%d failed=%d"), Passed, Failed);
		if (Args.Contains(TEXT("quit"))) { FTimerHandle H; World->GetTimerManager().SetTimer(H, [] { FPlatformMisc::RequestExit(false); }, 1.f, false); }
	}
	FAutoConsoleCommandWithWorldAndArgs WeaponAudioReviewCommand(TEXT("rd.WeaponAudioReview"), TEXT("Validate ballistic bank and continuous rotary voice lifecycle. [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&WeaponAudioReview));

	void SoundReview(const TArray<FString>& Args,UWorld* World)
	{
		if(!World)return;
		LoadBank();int32 Passed=0,Failed=0,Clips=0;bool Format=true,Bounds=true,Lasers=true;
		auto Check=[&](bool Good,const TCHAR* Label){Good?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("SOUND_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Label);};
		for(int32 Mk=1;Mk<=6;++Mk){const auto* Takes=Bank().Clips.Find(FString::Printf(TEXT("fire_laser_mk%d"),Mk));Lasers&=Takes && Takes->Num()==2;}
		for(const auto& Group:Bank().Clips)
		{
			const bool Laser=Group.Key.StartsWith(TEXT("fire_laser_mk"));
			if(!Laser && !Group.Key.StartsWith(TEXT("expl_")) && Group.Key!=TEXT("part_destroyed") && Group.Key!=TEXT("robot_destroyed"))continue;
			for(const FClip& C:Group.Value)
			{
				++Clips;Format&=C.Channels==1 && C.Rate==44100 && C.Pcm.Num()>0 && C.Pcm.Num()%2==0;
				Bounds&=C.Dur>0 && C.Dur<=(Laser?.6f:1.7f);
				const int16* Samples=reinterpret_cast<const int16*>(C.Pcm.GetData());
				for(int32 I=0;I<C.Pcm.Num()/2;++I)Bounds&=FMath::Abs(int32(Samples[I]))<=30000;
			}
		}
		Check(Clips==24 && Format,TEXT("all 24 replacement clips load as mono 44.1kHz 16-bit PCM"));
		Check(Lasers,TEXT("every laser MK tier has two runtime variants"));
		Check(Bounds,TEXT("new reports have short tails and retain digital headroom"));
		const auto& Spatial=Atten(160.f)->Attenuation;
		Check(!Spatial.bEnableReverbSend,TEXT("outdoor one-shots do not send to a global room reverb"));
		Check(Spatial.bSpatialize && Spatial.bAttenuate && Spatial.bAttenuateWithLPF,TEXT("3D positioning, distance falloff and distant muffling remain enabled"));
		FVector P=FVector::ZeroVector;if(auto* PC=World->GetFirstPlayerController())if(PC->PlayerCameraManager)P=PC->PlayerCameraManager->GetCameraLocation();
		const float PreviousVolume=FRobotSound::Volume;FRobotSound::Volume=.02f;
		int32 Playing=0;
		for(const TCHAR* Name:{TEXT("fire_laser_mk1"),TEXT("fire_laser_mk3"),TEXT("fire_laser_mk6"),TEXT("expl_small"),TEXT("expl_large"),TEXT("robot_destroyed")})
			if(auto* A=FRobotSound::Play(World,Name,P,.5f,160.f,0.f,true))Playing+=A->IsPlaying();
		FRobotSound::Volume=PreviousVolume;
		Check(Playing==6,TEXT("the audio engine starts laser and explosion voices from the new bank"));
		UE_LOG(LogTemp,Display,TEXT("SOUND_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);
		if(Args.Contains(TEXT("quit"))){FTimerHandle H;World->GetTimerManager().SetTimer(H,[]{FPlatformMisc::RequestExit(false);},2.f,false);}
	}
	FAutoConsoleCommandWithWorldAndArgs SoundReviewCommand(TEXT("rd.SoundReview"),TEXT("Check dry blast/laser bank and quiet audio-engine playback. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&SoundReview));
}
#endif
