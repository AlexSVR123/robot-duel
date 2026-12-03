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
#include "UObject/Package.h"
#if !UE_BUILD_SHIPPING
#include "HAL/IConsoleManager.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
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

	struct FBank
	{
		bool bLoaded = false;
		TMap<FString, TArray<FClip>> Clips;
		TArray<double> Ends; // when each playing voice finishes
		TMap<FString, double> LastByName;
		TMap<FString, int32> LastTake;
		TMap<const void*, double> LastByKey;
		TMap<int32, USoundAttenuation*> Atten;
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
	K.Ends.RemoveAll([Now](double E) { return E < Now; });
	if (K.Ends.Num() >= (bImportant ? 96 : 60)) return nullptr;
	double& Last = K.LastByName.FindOrAdd(Name, -100.0);
	if (!bImportant && Now - Last < 0.018) return nullptr; // the same sound twice in one frame only adds mud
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
	const float Len = C.Dur / FMath::Max(0.5f, Pitch) + 0.1f;
	K.Ends.Add(Now + Len);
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
	Play(WorldContext, FString::Printf(TEXT("fire_%s_mk%d"), *Fam, Mk), Pos, Vol, Range, D.Kind == TEXT("bullet") ? 0.009f : Fam == TEXT("laser") ? 0.012f : 0.035f, Fam == TEXT("rail") || Fam == TEXT("mortar"));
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
	K.Ends.RemoveAll([Now](double E) { return E < Now; });
	return K.Ends.Num();
}

#if !UE_BUILD_SHIPPING
namespace
{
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
