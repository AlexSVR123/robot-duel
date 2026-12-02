#include "RobotMenuAudio.h"
#include "RobotSound.h"
#include "RobotDuelHUD.h"
#include "RobotDuelGameMode.h"
#include "RobotPlayerController.h"
#include "Sound/SoundWaveProcedural.h"
#include "Components/AudioComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Containers/Ticker.h"
#include "UObject/GCObject.h"
#include "UObject/Package.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "HAL/PlatformMisc.h"
#include "HAL/CriticalSection.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeLock.h"
#include "Misc/Paths.h"
#include "Misc/AutomationTest.h"

float FRobotMenuAudio::MusicVolume = 0.7f;
float FRobotMenuAudio::AmbienceVolume = 0.7f;

// A named namespace: its names stay out of the way of the other files' helpers.
namespace RobotMenuAudioImpl
{
	const int32 MixRate = 44100;
	const float MusicLevel = 0.8f, AmbBedLevel = 0.55f;
	const float OpenCutoff = 18000.f; // at and above this the lead is not filtered at all
	const int32 MaxVoices = 6;

	struct FTrack { TArray<int16> Pcm; int32 Frames() const { return Pcm.Num() / 2; } };
	struct FGroup { FString Name; TArray<FTrack> Takes; float Next = 10.f, Gain = 0.4f, MinGap = 20.f, MaxGap = 45.f; int32 Last = -1; };
	struct FVoice { const FTrack* Track = nullptr; int32 Pos = 0; float L = 0.f, R = 0.f; };
	struct FUiClip { TArray<uint8> Pcm; int32 Rate = MixRate, Channels = 1; float Dur = 0.f; };
	struct FOneShot { TWeakObjectPtr<UAudioComponent> Comp; double End = 0.; };

	/** How loud a group is and how long it waits between plays at its normal rate. */
	void GroupSetup(FGroup& G)
	{
		struct FRow { const TCHAR* Name; float Gain, MinGap, MaxGap; };
		static const FRow Rows[] = {
			{ TEXT("artillery"), 0.55f, 14.f, 32.f }, { TEXT("gunfire"), 0.4f, 18.f, 45.f }, { TEXT("machine"), 0.42f, 9.f, 20.f }, { TEXT("metal"), 0.4f, 10.f, 26.f },
			{ TEXT("radio"), 0.3f, 16.f, 40.f }, { TEXT("flyby"), 0.45f, 50.f, 110.f }, { TEXT("siren"), 0.25f, 150.f, 300.f } };
		for (const FRow& R : Rows) if (G.Name == R.Name) { G.Gain = R.Gain; G.MinGap = R.MinGap; G.MaxGap = R.MaxGap; break; }
		// the first one of each comes sooner than a full gap, and the guns are heard within seconds
		G.Next = G.Name == TEXT("artillery") ? FMath::FRandRange(3.f, 8.f) : FMath::FRandRange(0.3f, 0.9f) * G.MaxGap * (G.MaxGap > 100.f ? 0.5f : 1.f);
	}

	struct FMenuAudio : FGCObject
	{
		TObjectPtr<UAudioComponent> Comp;
		TObjectPtr<USoundWaveProcedural> Wave;
		bool bLoaded = false;
		// read once, never changed afterwards: the mixer reads them without a lock
		FTrack Lead, Bed, Amb;
		TArray<FGroup> Groups;
		TMap<FString, FUiClip> UiClips;
		// ---- the mixer. The audio device pulls from it on its own thread (Pull), so a slow frame of the
		// game cannot make the music stutter. Everything in this block is touched only under MixLock.
		FCriticalSection MixLock;
		USoundWaveProcedural* PullWave = nullptr; // the wave Pull serves now; only compared, never used through this pointer
		int32 PosLead = 0, PosBed = 0, PosAmb = 0;
		int64 Pulled = 0; // frames the device has taken since the stream started
		FRobotMenuAudio::FPageMix Mix = { 0.f, OpenCutoff, 0.f, 0.f }; // the page mix, eased by the game thread
		float CurLead = 0.f, CurBed = 0.f, CurAmb = 0.f, CurEvents = 0.f, CurLp = 1.f; // what the last mixed frame used
		float Lz[2] = { 0.f, 0.f };
		TArray<FVoice> Voices;
		TArray<float> Work;
		TArray<int16> Out;
		// ---- game thread only
		int32 Page = -1;
		float Fade = 0.f, MenuFor = 0.f, CompVolume = -1.f;
		// interface sounds
		TArray<FOneShot> Shots;
		uint32 HoverKey = 0;
		FName HoverAction;
		int32 LastPage = -1, LastTab = -1;
		bool bWasMenu = false, bWasSettings = false;
		double LastUi = -100., LastClick = -100.;

		virtual void AddReferencedObjects(FReferenceCollector& C) override { C.AddReferencedObject(Comp); C.AddReferencedObject(Wave); }
		virtual FString GetReferencerName() const override { return TEXT("FRobotMenuAudio"); }

		void Load()
		{
			if (bLoaded) return;
			bLoaded = true;
			const double T0 = FPlatformTime::Seconds();
			const FString Dir = FPaths::ProjectContentDir() / TEXT("Audio/Menu");
			auto Read = [&Dir](const TCHAR* File, FTrack& T)
			{
				TArray<uint8> Pcm; int32 Rate = 0, Channels = 0;
				if (FRobotSound::LoadWav(Dir / File, Pcm, Rate, Channels)) FRobotMenuAudio::ToStereo(Pcm, Rate, Channels, T.Pcm);
				return T.Frames() > 0;
			};
			const bool bLead = Read(TEXT("theme_lead.wav"), Lead), bBed = Read(TEXT("theme_bed.wav"), Bed);
			if (!bLead && !bBed) Read(TEXT("theme.wav"), Bed); // one file instead of stems: it plays at the same level on every page
			Read(TEXT("amb_bed.wav"), Amb);
			TArray<FString> Files;
			IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.wav")), true, false);
			Files.Sort();
			int32 EventFiles = 0;
			for (const FString& F : Files)
			{
				const FString Base = FPaths::GetBaseFilename(F);
				if (Base.StartsWith(TEXT("ui_")))
				{
					FUiClip C;
					if (FRobotSound::LoadWav(Dir / F, C.Pcm, C.Rate, C.Channels)) { C.Dur = float(C.Pcm.Num()) / (2.f * C.Channels * C.Rate); UiClips.Add(Base, MoveTemp(C)); }
				}
				else if (Base.StartsWith(TEXT("amb_")) && Base != TEXT("amb_bed"))
				{
					FString Name = Base.Mid(4); // "artillery_v2" -> "artillery"
					int32 Us = INDEX_NONE;
					if (Name.FindLastChar(TEXT('_'), Us) && Name.Mid(Us + 1, 1) == TEXT("v") && Name.Mid(Us + 2).IsNumeric()) Name = Name.Left(Us);
					FTrack T;
					if (!Read(*F, T)) continue;
					FGroup* G = Groups.FindByPredicate([&Name](const FGroup& X) { return X.Name == Name; });
					if (!G) { G = &Groups.AddDefaulted_GetRef(); G->Name = Name; GroupSetup(*G); }
					G->Takes.Add(MoveTemp(T));
					++EventFiles;
				}
			}
			UE_LOG(LogTemp, Log, TEXT("RobotMenuAudio: theme %.1f s (lead %d, bed %d), air %.1f s, %d events in %d groups, %d interface sounds, read in %.0f ms"),
				float(FMath::Max(Lead.Frames(), Bed.Frames())) / MixRate, int32(bLead), int32(bBed), float(Amb.Frames()) / MixRate, EventFiles, Groups.Num(), UiClips.Num(), (FPlatformTime::Seconds() - T0) * 1000.);
		}

		void Stop()
		{
			{
				FScopeLock Lock(&MixLock);
				PullWave = nullptr; // a pull that is still on its way finds nothing to serve
				Voices.Reset();
				Mix.Lead = 0.f;
			}
			if (Comp) Comp->Stop();
			Comp = nullptr; Wave = nullptr; CompVolume = -1.f;
		}

		bool Start(UWorld* World)
		{
			USoundWaveProcedural* NewWave = NewObject<USoundWaveProcedural>(GetTransientPackage());
			NewWave->SetSampleRate(MixRate);
			NewWave->NumChannels = 2;
			NewWave->Duration = 10000.f; // the engine's value for a sound that never ends
			NewWave->SoundGroup = SOUNDGROUP_Music;
			NewWave->bLooping = true;
			// this object lives until exit, so the audio thread may always call into it
			NewWave->OnSoundWaveProceduralUnderflow = FOnSoundWaveProceduralUnderflow::CreateLambda([this](USoundWaveProcedural* For, int32 Samples) { Pull(For, Samples); });
			UAudioComponent* NewComp = UGameplayStatics::CreateSound2D(World, NewWave, 0.0001f, 1.f, 0.f, nullptr, false, false);
			if (!NewComp) return false;
			NewComp->bIsUISound = true; // the menu is not a paused game, but the settings screen over a paused match must not cut it
			NewComp->bAllowSpatialization = false;
			{
				FScopeLock Lock(&MixLock);
				PullWave = NewWave;
				Pulled = 0;
				PosLead = PosBed = 0; // the theme starts from its quiet opening every time the menu comes back
				CurLead = CurBed = CurAmb = CurEvents = 0.f;
				Lz[0] = Lz[1] = 0.f;
				Voices.Reset();
			}
			Wave = NewWave; Comp = NewComp; CompVolume = -1.f;
			NewComp->Play();
			return true;
		}

		/** The audio device has no queued sound left: mix the next stretch for it. Runs on an audio thread. */
		void Pull(USoundWaveProcedural* For, int32 Samples)
		{
			FScopeLock Lock(&MixLock);
			if (!For || For != PullWave || Samples <= 0) return; // a stream that was stopped a moment ago
			// The request counts samples of both channels. A whole frame for each never leaves the device short,
			// and what is left over is played before it asks again.
			const int32 Frames = FMath::Clamp(Samples, 256, 8192);
			MixFrames(Frames);
			For->QueueAudio(reinterpret_cast<const uint8*>(Out.GetData()), Frames * 4);
			Pulled += Frames;
		}

		/** Mix the next Frames of every layer into Out. Called under MixLock. */
		void MixFrames(int32 Frames)
		{
			const float EndLead = Mix.Lead * MusicLevel * FRobotMenuAudio::MusicVolume, EndBed = Mix.Bed * MusicLevel * FRobotMenuAudio::MusicVolume;
			const float EndEvents = Mix.Amb * FRobotMenuAudio::AmbienceVolume, EndAmb = EndEvents * AmbBedLevel;
			const float EndLp = Mix.LeadCutoff >= OpenCutoff ? 1.f : 1.f - FMath::Exp(-2.f * PI * Mix.LeadCutoff / MixRate);
			Work.SetNumUninitialized(Frames * 2, EAllowShrinking::No);
			const int32 NL = Lead.Frames(), NB = Bed.Frames(), NA = Amb.Frames();
			const int16* PL = Lead.Pcm.GetData(); const int16* PB = Bed.Pcm.GetData(); const int16* PA = Amb.Pcm.GetData();
			const float K = 1.f / 32768.f, Step = 1.f / Frames;
			if (PosLead >= NL) PosLead = 0;
			if (PosBed >= NB) PosBed = 0;
			if (PosAmb >= NA) PosAmb = 0;
			for (int32 i = 0; i < Frames; ++i)
			{
				const float T = (i + 1) * Step;
				const float GL = FMath::Lerp(CurLead, EndLead, T), GB = FMath::Lerp(CurBed, EndBed, T), GA = FMath::Lerp(CurAmb, EndAmb, T), Lp = FMath::Lerp(CurLp, EndLp, T);
				float L = 0.f, R = 0.f;
				if (NL > 0)
				{
					Lz[0] += Lp * (PL[PosLead * 2] * K - Lz[0]); Lz[1] += Lp * (PL[PosLead * 2 + 1] * K - Lz[1]);
					L += Lz[0] * GL; R += Lz[1] * GL;
					if (++PosLead >= NL) PosLead = 0;
				}
				if (NB > 0) { L += PB[PosBed * 2] * K * GB; R += PB[PosBed * 2 + 1] * K * GB; if (++PosBed >= NB) PosBed = 0; }
				if (NA > 0) { L += PA[PosAmb * 2] * K * GA; R += PA[PosAmb * 2 + 1] * K * GA; if (++PosAmb >= NA) PosAmb = 0; }
				Work[i * 2] = L; Work[i * 2 + 1] = R;
			}
			for (int32 v = Voices.Num() - 1; v >= 0; --v)
			{
				FVoice& V = Voices[v];
				const int32 N = FMath::Min(Frames, V.Track->Frames() - V.Pos);
				const int16* P = V.Track->Pcm.GetData() + V.Pos * 2;
				for (int32 i = 0; i < N; ++i)
				{
					const float G = FMath::Lerp(CurEvents, EndEvents, (i + 1) * Step) * K;
					Work[i * 2] += P[i * 2] * G * V.L; Work[i * 2 + 1] += P[i * 2 + 1] * G * V.R;
				}
				V.Pos += N;
				if (V.Pos >= V.Track->Frames()) Voices.RemoveAtSwap(v);
			}
			CurLead = EndLead; CurBed = EndBed; CurAmb = EndAmb; CurEvents = EndEvents; CurLp = EndLp;
			Out.SetNumUninitialized(Frames * 2, EAllowShrinking::No);
			for (int32 i = 0; i < Frames * 2; ++i)
			{
				float X = Work[i];
				const float A = FMath::Abs(X);
				if (A > 0.8f) X = FMath::Sign(X) * (0.8f + 0.2f * FMath::Tanh((A - 0.8f) * 5.f)); // only a pile-up of events reaches this
				Out[i] = int16(FMath::RoundToInt(X * 32767.f));
			}
		}

		/** Start the random one-shots that are due. Called under MixLock. */
		void Events(float Dt)
		{
			for (FGroup& G : Groups)
			{
				G.Next -= Dt * FRobotMenuAudio::EventRate(G.Name, Page);
				if (G.Next > 0.f || G.Takes.Num() == 0) continue;
				G.Next = FMath::FRandRange(G.MinGap, G.MaxGap);
				if (Voices.Num() >= MaxVoices) continue;
				int32 Take = FMath::RandRange(0, G.Takes.Num() - 1);
				if (G.Takes.Num() > 1 && Take == G.Last) Take = (Take + FMath::RandRange(1, G.Takes.Num() - 1)) % G.Takes.Num();
				G.Last = Take;
				const float Angle = (FMath::FRandRange(-0.85f, 0.85f) + 1.f) * PI / 4.f, Level = G.Gain * FMath::FRandRange(0.55f, 1.f);
				FVoice V; V.Track = &G.Takes[Take]; V.L = FMath::Cos(Angle) * Level * 1.41f; V.R = FMath::Sin(Angle) * Level * 1.41f;
				Voices.Add(V);
			}
		}

		void PlayUi(UWorld* World, const FString& Name, float Vol)
		{
			if (!World || FRobotSound::Volume <= 0.f || Vol <= 0.f) return;
			Load();
			const FUiClip* C = UiClips.Find(Name);
			if (!C || C->Pcm.Num() == 0) return;
			const double Now = FPlatformTime::Seconds();
			EndShots(Now);
			if (Shots.Num() >= 8) return;
			USoundWaveProcedural* W = NewObject<USoundWaveProcedural>(GetTransientPackage());
			W->SetSampleRate(C->Rate);
			W->NumChannels = C->Channels;
			W->Duration = C->Dur;
			W->SoundGroup = SOUNDGROUP_UI;
			W->bLooping = false;
			W->QueueAudio(C->Pcm.GetData(), C->Pcm.Num());
			UAudioComponent* A = UGameplayStatics::CreateSound2D(World, W, Vol * FRobotSound::Volume, 1.f, 0.f, nullptr, false, true);
			if (!A) return;
			A->bIsUISound = true;
			A->bAllowSpatialization = false;
			A->Play();
			FOneShot Shot; Shot.Comp = A; Shot.End = Now + C->Dur + 0.1; // a procedural wave never ends by itself
			Shots.Add(Shot);
			LastUi = Now;
		}

		void EndShots(double Now)
		{
			for (int32 i = Shots.Num() - 1; i >= 0; --i)
			{
				UAudioComponent* A = Shots[i].Comp.Get();
				if (A && Now < Shots[i].End) continue;
				if (A) A->Stop();
				Shots.RemoveAtSwap(i);
			}
		}

		/** Interface sounds from what the HUD and the keys did this frame: no calls are needed from the menu code. */
		void Interface(UWorld* World, ARobotDuelHUD* Hud, ARobotPlayerController* PC, bool bMenu)
		{
			const double Now = FPlatformTime::Seconds();
			EndShots(Now);
			const bool bSettings = PC->bSettingsOpen, bActive = bMenu || bSettings;
			const TCHAR* Sound = nullptr; float Vol = 1.f;
			auto Pick = [&Sound, &Vol](const TCHAR* Name, float V) { Sound = Name; Vol = V; };
			auto Hit = [PC](const FKey& K) { return PC->WasInputKeyJustPressed(K); };

			// the button under the pointer, as the last drawn frame laid it out
			FVector2D Pointer(-1., -1.);
			const FHudButton* B = bActive && Hud->CanvasMousePosition(Pointer) ? Hud->ButtonAt(Pointer) : nullptr;
			const uint32 Key = B ? (HashCombine(HashCombine(GetTypeHash(B->Action), GetTypeHash(B->Arg)), GetTypeHash(uint8(B->Row))) | 1u) : 0u;
			if (bActive && bWasMenu == bMenu && bWasSettings == bSettings)
			{
				if (Key && Key != HoverKey && Now - LastUi > 0.05 && Now - LastClick > 0.15) Pick(TEXT("ui_hover"), 0.5f);
				if (Hit(EKeys::Up) || Hit(EKeys::Down) || Hit(EKeys::W) || Hit(EKeys::S)) Pick(TEXT("ui_hover"), 0.8f);
				// left and right change a value everywhere except on the home page, which is a plain list
				if ((bSettings || Hud->MenuPage != 0) && (Hit(EKeys::Left) || Hit(EKeys::Right) || Hit(EKeys::A) || Hit(EKeys::D))) Pick(TEXT("ui_step"), 0.8f);
				if (Hit(EKeys::Enter) || Hit(EKeys::SpaceBar)) Pick(TEXT("ui_click"), 0.8f);
				if (Hit(EKeys::Escape) || Hit(EKeys::BackSpace)) Pick(TEXT("ui_back"), 0.8f);
				// a click acted on the button that was under the pointer before this frame was drawn
				if (Hit(EKeys::LeftMouseButton) && HoverKey)
				{
					const FString Act = HoverAction.ToString();
					const bool bStep = Act == TEXT("step") || Act == TEXT("vset") || Act == TEXT("map") || Act == TEXT("mode") || Act == TEXT("menu_show") || Act == TEXT("menu_codex") || Act == TEXT("menu_contract") || Act == TEXT("menu_contract_robot") || Act.StartsWith(TEXT("menu_hangar"));
					Pick(bStep ? TEXT("ui_step") : TEXT("ui_click"), bStep ? 0.8f : 0.85f);
					LastClick = Now;
				}
			}
			if (bMenu && bWasMenu && (Hud->MenuPage != LastPage || (Hud->MenuPage == 1 && Hud->MenuTab != LastTab))) Pick(Hud->MenuPage == 0 ? TEXT("ui_back") : TEXT("ui_page"), 0.85f);
			if (bSettings != bWasSettings) Pick(bSettings ? TEXT("ui_page") : TEXT("ui_back"), 0.85f);
			if (bWasMenu && !bMenu && MenuFor > 1.f) Pick(TEXT("ui_deploy"), 1.f); // a match (or a training room) was started from a menu the person was really in
			if (Sound) PlayUi(World, Sound, Vol);
			HoverKey = Key; HoverAction = B ? B->Action : NAME_None;
			LastPage = Hud->MenuPage; LastTab = Hud->MenuTab;
			bWasMenu = bMenu; bWasSettings = bSettings;
		}

		void Tick(float Dt)
		{
			if (!GEngine) return;
			UWorld* World = nullptr; ARobotDuelHUD* Hud = nullptr; ARobotPlayerController* PC = nullptr;
			for (const FWorldContext& C : GEngine->GetWorldContexts())
			{
				UWorld* W = C.World();
				if (!W || !W->IsGameWorld() || W->GetNetMode() == NM_DedicatedServer) continue;
				PC = Cast<ARobotPlayerController>(W->GetFirstPlayerController());
				Hud = PC ? Cast<ARobotDuelHUD>(PC->GetHUD()) : nullptr;
				if (Hud) { World = W; break; }
			}
			if (!World || !GEngine->UseSound() || !World->GetAudioDeviceRaw())
			{
				if (Comp) Stop();
				Fade = MenuFor = 0.f; bWasMenu = bWasSettings = false; HoverKey = 0;
				return;
			}
			Dt = FMath::Clamp(Dt, 0.f, 0.25f);
			const ARobotDuelGameMode* G = ARobotDuelGameMode::View(Hud);
			const bool bMenu = G && G->State == ERobotMatchState::Menu && !Hud->bMenuHidden;
			Interface(World, Hud, PC, bMenu);

			// a menu that is only passed through (a review command starting a match at once) loads and plays nothing
			MenuFor = bMenu ? MenuFor + Dt : 0.f;
			const bool bWant = bMenu && MenuFor > 0.4f && FRobotSound::Volume > 0.f;
			Fade = FMath::Clamp(Fade + Dt / (bWant ? 2.5f : -0.6f), 0.f, 1.f);
			if (Comp && Comp->GetWorld() != World) Stop();
			if (!bWant && Fade <= 0.f) { if (Comp) Stop(); return; }
			if (bWant && !Comp)
			{
				Load();
				if (Lead.Frames() + Bed.Frames() + Amb.Frames() == 0 || !Start(World)) { Fade = 0.f; return; }
			}
			if (!Comp) return;

			Page = Hud->MenuPage;
			const FRobotMenuAudio::FPageMix Target = FRobotMenuAudio::PageMix(Page);
			const float Ease = 1.f - FMath::Exp(-Dt / 0.5f);
			{
				FScopeLock Lock(&MixLock);
				Mix.Lead += (Target.Lead - Mix.Lead) * Ease; Mix.Bed += (Target.Bed - Mix.Bed) * Ease; Mix.Amb += (Target.Amb - Mix.Amb) * Ease;
				Mix.LeadCutoff *= FMath::Pow(Target.LeadCutoff / FMath::Max(Mix.LeadCutoff, 50.f), Ease); // a filter sweeps evenly in octaves
				if (bWant) Events(Dt);
			}
			// the fade is on the component, not in the mix, so leaving the menu is heard at once
			const float Volume = FMath::Max(0.0001f, FRobotSound::Volume * Fade * Fade);
			if (!FMath::IsNearlyEqual(Volume, CompVolume, 0.002f)) { Comp->SetVolumeMultiplier(Volume); CompVolume = Volume; }
		}

		void WorldGone(UWorld* World) { if (Comp && Comp->GetWorld() == World) { Stop(); Fade = 0.f; } }
	};

	FMenuAudio& Menu()
	{
		static FMenuAudio* Instance = new FMenuAudio; // never deleted: the audio thread and the collector may call it until the very end
		return *Instance;
	}

	struct FMenuAudioDriver
	{
		FTSTicker::FDelegateHandle Ticker;
		FMenuAudioDriver()
		{
			Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float Dt)
			{
				if (!UObjectInitialized() || IsEngineExitRequested()) return true;
				// hooked here, not in the constructor: the engine's own statics are ready by the first tick
				static bool bHooked = false;
				if (!bHooked) { bHooked = true; FWorldDelegates::OnWorldCleanup.AddLambda([](UWorld* W, bool, bool) { if (UObjectInitialized()) Menu().WorldGone(W); }); }
				Menu().Tick(Dt);
				return true;
			}));
		}
		~FMenuAudioDriver() { FTSTicker::RemoveTicker(Ticker); }
	} MenuAudioDriver;
}

void FRobotMenuAudio::Ui(const UObject* WorldContext, const FString& Name, float Vol)
{
	if (!GEngine || !GEngine->UseSound()) return;
	UWorld* World = GEngine->GetWorldFromContextObject(WorldContext, EGetWorldErrorMode::ReturnNull);
	if (World && World->IsGameWorld() && World->GetNetMode() != NM_DedicatedServer && World->GetAudioDeviceRaw()) RobotMenuAudioImpl::Menu().PlayUi(World, Name, Vol);
}

FRobotMenuAudio::FStatus FRobotMenuAudio::Status()
{
	RobotMenuAudioImpl::FMenuAudio& M = RobotMenuAudioImpl::Menu();
	FStatus S;
	S.bLoaded = M.bLoaded; S.bPlaying = M.Comp && M.Comp->IsPlaying();
	S.ThemeFrames = M.Lead.Frames(); S.BedFrames = M.Bed.Frames(); S.AmbFrames = M.Amb.Frames();
	S.Groups = M.Groups.Num(); for (const RobotMenuAudioImpl::FGroup& G : M.Groups) S.Events += G.Takes.Num();
	S.UiSounds = M.UiClips.Num(); S.Page = M.Page; S.Fade = M.Fade;
	FScopeLock Lock(&M.MixLock);
	S.Voices = M.Voices.Num(); S.Played = float(double(M.Pulled) / RobotMenuAudioImpl::MixRate);
	S.Lead = M.Mix.Lead; S.Bed = M.Mix.Bed; S.Amb = M.Mix.Amb; S.LeadCutoff = M.Mix.LeadCutoff;
	return S;
}

FRobotMenuAudio::FPageMix FRobotMenuAudio::PageMix(int32 Page)
{
	switch (Page)
	{
	case 0: return { 1.f, RobotMenuAudioImpl::OpenCutoff, 1.f, 0.75f };   // home: the whole theme
	case 1: return { 0.55f, 2600.f, 1.f, 0.9f };      // match setup: the theme steps back
	case 2: return { 0.5f, 2200.f, 0.95f, 0.9f };     // play online: more radio
	case 3: return { 0.25f, 900.f, 0.85f, 1.f };      // workshop: the hangar in front
	case 4: return { 0.3f, 1200.f, 0.8f, 0.7f };      // codex: quiet, for reading
	case 5: return { 0.3f, 1000.f, 0.9f, 1.f };       // hangar
	case 6: return { 0.7f, 4000.f, 1.f, 0.85f };      // contracts: closer to the front
	default: return { 0.6f, 3000.f, 1.f, 0.8f };
	}
}

float FRobotMenuAudio::EventRate(const FString& Group, int32 Page)
{
	const bool bShop = Page == 3 || Page == 5, bQuiet = Page == 4;
	if (Group == TEXT("machine") || Group == TEXT("metal")) return bShop ? 1.7f : 0.5f;
	if (Group == TEXT("radio")) return Page == 2 ? 1.8f : Page == 6 ? 1.5f : Page == 1 ? 1.f : 0.55f;
	if (Group == TEXT("artillery") || Group == TEXT("gunfire")) return bShop || bQuiet ? 0.45f : Page == 6 ? 1.1f : Page == 0 ? 1.f : 0.8f;
	return bShop || bQuiet ? 0.6f : 1.f;
}

void FRobotMenuAudio::ToStereo(const TArray<uint8>& Pcm, int32 Rate, int32 Channels, TArray<int16>& Out)
{
	Out.Reset();
	if (Rate <= 0 || Channels <= 0) return;
	const int32 In = Pcm.Num() / (2 * Channels);
	if (In <= 0) return;
	const int16* S = reinterpret_cast<const int16*>(Pcm.GetData());
	const int32 Right = Channels > 1 ? 1 : 0;
	const int32 OutRate = RobotMenuAudioImpl::MixRate;
	if (Rate == OutRate)
	{
		Out.SetNumUninitialized(In * 2);
		for (int32 i = 0; i < In; ++i) { Out[i * 2] = S[i * Channels]; Out[i * 2 + 1] = S[i * Channels + Right]; }
		return;
	}
	const int32 N = int32(int64(In) * OutRate / Rate);
	Out.SetNumUninitialized(N * 2);
	const double Step = double(Rate) / OutRate;
	for (int32 i = 0; i < N; ++i)
	{
		const double P = i * Step;
		const int32 A = FMath::Min(int32(P), In - 1), B = FMath::Min(A + 1, In - 1);
		const float F = float(P - A);
		Out[i * 2] = int16(FMath::RoundToInt(FMath::Lerp(float(S[A * Channels]), float(S[B * Channels]), F)));
		Out[i * 2 + 1] = int16(FMath::RoundToInt(FMath::Lerp(float(S[A * Channels + Right]), float(S[B * Channels + Right]), F)));
	}
}

#if !UE_BUILD_SHIPPING
namespace RobotMenuAudioImpl
{
	/** rd.MenuAudio review [quit]: play the menu at a whisper, change the page, start a match and come back, checking the mixer at each step. */
	struct FMenuAudioReview
	{
		TWeakObjectPtr<UWorld> World;
		int32 Phase = 0, Passed = 0, Failed = 0;
		double Next = 0., Deadline = 0.;
		float SavedVolume = 1.f, Mark = 0.f;
		bool bQuit = false;

		void Check(bool bGood, const TCHAR* Label)
		{
			bGood ? ++Passed : ++Failed;
			UE_LOG(LogTemp, Display, TEXT("MENU_AUDIO_TEST %s: %s"), bGood ? TEXT("PASS") : TEXT("FAIL"), Label);
		}
		void Wait(double Seconds) { Next = FPlatformTime::Seconds() + Seconds; ++Phase; }
		bool End()
		{
			if (Phase > 0) FRobotSound::Volume = SavedVolume;
			const FRobotMenuAudio::FStatus S = FRobotMenuAudio::Status();
			UE_LOG(LogTemp, Display, TEXT("MENU_AUDIO_REVIEW_COMPLETE passed=%d failed=%d theme=%.1fs events=%d ui=%d"), Passed, Failed, float(S.ThemeFrames) / 44100.f, S.Events, S.UiSounds);
			if (bQuit) FPlatformMisc::RequestExit(false);
			return false;
		}
		bool Step()
		{
			const double Now = FPlatformTime::Seconds();
			UWorld* W = World.Get();
			if (!W || Now > Deadline) { Check(false, TEXT("the game world and its menu were there to review")); return End(); }
			if (Now < Next) return true;
			APlayerController* PC = W->GetFirstPlayerController();
			ARobotDuelHUD* Hud = PC ? Cast<ARobotDuelHUD>(PC->GetHUD()) : nullptr;
			ARobotDuelGameMode* G = W->GetAuthGameMode<ARobotDuelGameMode>();
			if (!Hud || !G) return true; // still starting up
			const FRobotMenuAudio::FStatus S = FRobotMenuAudio::Status();
			switch (Phase)
			{
			case 0:
				SavedVolume = FRobotSound::Volume; FRobotSound::Volume = 0.02f; // the build host has speakers
				if (G->State != ERobotMatchState::Menu) G->EnterMenu();
				Hud->MenuPage = 0;
				Menu().Stop(); Menu().Fade = 0.f; Menu().MenuFor = 0.f; // whatever was playing: start from nothing
				Wait(7.);
				return true;
			case 1:
				Check(S.bLoaded && S.ThemeFrames > 0 && S.ThemeFrames == S.BedFrames && S.AmbFrames > 0, TEXT("both theme stems and the air bed are read, and the stems have one length"));
				Check(S.Groups >= 5 && S.Events >= 10 && S.UiSounds >= 6, TEXT("the event groups and the interface sounds are read"));
				Check(S.bPlaying && S.Fade > 0.95f, TEXT("the menu stream is playing and has faded in"));
				Check(S.Played > 5.f && S.Played < 7.5f, TEXT("the audio device takes the mix at the speed of real time"));
				Check(S.Lead > 0.9f && S.LeadCutoff > 15000.f, TEXT("home plays the lead in full and open"));
				UE_LOG(LogTemp, Display, TEXT("MENU_AUDIO home: played=%.2fs fade=%.2f lead=%.2f cutoff=%.0f bed=%.2f amb=%.2f voices=%d"), S.Played, S.Fade, S.Lead, S.LeadCutoff, S.Bed, S.Amb, S.Voices);
				Mark = S.Played; Hud->MenuPage = 3;
				Wait(3.);
				return true;
			case 2:
				Check(S.Page == 3 && S.Lead < 0.4f && S.LeadCutoff < 1500.f, TEXT("the workshop pulls the lead back and muffles it"));
				Check(S.Played - Mark > 2.5f && S.Played - Mark < 3.5f, TEXT("the mix keeps running across a page change"));
				UE_LOG(LogTemp, Display, TEXT("MENU_AUDIO workshop: played=%.2fs lead=%.2f cutoff=%.0f bed=%.2f amb=%.2f voices=%d"), S.Played, S.Lead, S.LeadCutoff, S.Bed, S.Amb, S.Voices);
				FRobotMenuAudio::Ui(W, TEXT("ui_page"));
				G->StartMatch();
				Wait(2.5);
				return true;
			case 3:
				Check(G->State != ERobotMatchState::Menu && !S.bPlaying && S.Fade <= 0.f, TEXT("starting a match fades the menu sound out and stops it"));
				G->EnterMenu(); Hud->MenuPage = 0;
				Wait(5.);
				return true;
			default:
				Check(S.bPlaying && S.Played > 3.f && S.Played < 5.5f, TEXT("back in the menu the theme starts again from its opening"));
				return End();
			}
		}
	};

	/** rd.MenuAudio: print what the menu mixer is doing. rd.MenuAudio ui <name>: play one interface sound. rd.MenuAudio review [quit]: the timed check above. */
	void MenuAudioCmd(const TArray<FString>& Args, UWorld* World)
	{
		if (Args.Num() >= 2 && Args[0] == TEXT("ui")) { FRobotMenuAudio::Ui(World, Args[1]); return; }
		if (Args.Num() >= 1 && Args[0] == TEXT("review"))
		{
			TSharedRef<FMenuAudioReview> Review = MakeShared<FMenuAudioReview>();
			Review->World = World; Review->bQuit = Args.Contains(TEXT("quit")); Review->Deadline = FPlatformTime::Seconds() + 180.;
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Review](float) { return Review->Step(); }));
			return;
		}
		const FRobotMenuAudio::FStatus S = FRobotMenuAudio::Status();
		const float Hz = float(RobotMenuAudioImpl::MixRate);
		UE_LOG(LogTemp, Display, TEXT("MENU_AUDIO loaded=%d playing=%d page=%d fade=%.2f played=%.1fs lead=%.2f cutoff=%.0f bed=%.2f amb=%.2f voices=%d theme=%.1fs/%.1fs air=%.1fs events=%d groups=%d ui=%d music=%.2f ambience=%.2f master=%.2f"),
			int32(S.bLoaded), int32(S.bPlaying), S.Page, S.Fade, S.Played, S.Lead, S.LeadCutoff, S.Bed, S.Amb, S.Voices, S.ThemeFrames / Hz, S.BedFrames / Hz, S.AmbFrames / Hz, S.Events, S.Groups, S.UiSounds,
			FRobotMenuAudio::MusicVolume, FRobotMenuAudio::AmbienceVolume, FRobotSound::Volume);
	}
	FAutoConsoleCommandWithWorldAndArgs MenuAudioCommand(TEXT("rd.MenuAudio"), TEXT("Log the state of the main menu theme and ambience. 'ui <name>' plays one interface sound, e.g. ui ui_deploy. 'review [quit]' runs a timed check of the mixer."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&MenuAudioCmd));
}
#endif

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotMenuAudioTest, "RobotDuel.Audio.Menu", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotMenuAudioTest::RunTest(const FString&)
{
	// the page mix: the whole theme at home, the lead pulled back and muffled where the player works
	const FRobotMenuAudio::FPageMix Home = FRobotMenuAudio::PageMix(0);
	TestTrue(TEXT("home plays the lead in full and unfiltered"), Home.Lead == 1.f && Home.LeadCutoff >= 18000.f);
	for (int32 Page = 1; Page <= 6; ++Page)
	{
		const FRobotMenuAudio::FPageMix M = FRobotMenuAudio::PageMix(Page);
		TestTrue(FString::Printf(TEXT("page %d keeps the bed and pulls the lead back"), Page), M.Lead < Home.Lead && M.LeadCutoff < Home.LeadCutoff && M.Bed >= 0.8f && M.Amb > 0.f);
	}
	TestTrue(TEXT("the workshop and the hangar bring the machinery forward"), FRobotMenuAudio::EventRate(TEXT("machine"), 3) > FRobotMenuAudio::EventRate(TEXT("machine"), 0) && FRobotMenuAudio::EventRate(TEXT("metal"), 5) > FRobotMenuAudio::EventRate(TEXT("metal"), 1));
	TestTrue(TEXT("the online page has the most radio"), FRobotMenuAudio::EventRate(TEXT("radio"), 2) > FRobotMenuAudio::EventRate(TEXT("radio"), 0));
	TestTrue(TEXT("the guns are furthest away in the workshop"), FRobotMenuAudio::EventRate(TEXT("artillery"), 3) < FRobotMenuAudio::EventRate(TEXT("artillery"), 0));
	TestTrue(TEXT("a group the code does not know still plays"), FRobotMenuAudio::EventRate(TEXT("thunder"), 0) > 0.f);

	// conversion: mono is doubled, another rate is resampled to the mixer's
	TArray<uint8> Mono; Mono.SetNumZeroed(8);
	{ int16* Samples = reinterpret_cast<int16*>(Mono.GetData()); Samples[0] = 100; Samples[1] = 200; Samples[2] = 300; Samples[3] = 400; }
	TArray<int16> Out;
	FRobotMenuAudio::ToStereo(Mono, 44100, 1, Out);
	TestTrue(TEXT("mono becomes two equal channels"), Out.Num() == 8 && Out[0] == 100 && Out[1] == 100 && Out[6] == 400 && Out[7] == 400);
	FRobotMenuAudio::ToStereo(Mono, 44100, 2, Out);
	TestTrue(TEXT("stereo is kept"), Out.Num() == 4 && Out[0] == 100 && Out[1] == 200 && Out[2] == 300 && Out[3] == 400);
	FRobotMenuAudio::ToStereo(Mono, 22050, 1, Out);
	TestTrue(TEXT("half the rate gives twice the frames, interpolated"), Out.Num() == 16 && Out[0] == 100 && Out[2] == 150 && Out[4] == 200);
	FRobotMenuAudio::ToStereo(Mono, 0, 1, Out);
	TestTrue(TEXT("a broken header gives nothing"), Out.Num() == 0);

	// the shipped files, when the checkout has them (a Git LFS pointer is not a .wav and is skipped)
	const FString Dir = FPaths::ProjectContentDir() / TEXT("Audio/Menu");
	TArray<uint8> Lead, Bed; int32 RateL = 0, RateB = 0, ChL = 0, ChB = 0;
	if (FRobotSound::LoadWav(Dir / TEXT("theme_lead.wav"), Lead, RateL, ChL) && FRobotSound::LoadWav(Dir / TEXT("theme_bed.wav"), Bed, RateB, ChB))
	{
		TestTrue(TEXT("the stems are stereo at the mixer's rate"), RateL == 44100 && RateB == 44100 && ChL == 2 && ChB == 2);
		TestTrue(TEXT("the stems have the same length, so they loop together"), Lead.Num() == Bed.Num() && Lead.Num() > 44100 * 4 * 30);
		int32 Peak = 0; const int16* LeadPcm = reinterpret_cast<const int16*>(Lead.GetData()); const int16* BedPcm = reinterpret_cast<const int16*>(Bed.GetData());
		for (int32 i = 0; i < FMath::Min(Lead.Num(), Bed.Num()) / 2; ++i) Peak = FMath::Max(Peak, FMath::Abs(int32(LeadPcm[i]) + int32(BedPcm[i])));
		TestTrue(TEXT("the stems add up without clipping"), Peak > 8000 && Peak <= 32767);
		for (const TCHAR* Name : { TEXT("amb_bed"), TEXT("amb_artillery_v1"), TEXT("amb_machine_v1"), TEXT("amb_radio_v1"), TEXT("ui_hover"), TEXT("ui_step"), TEXT("ui_click"), TEXT("ui_page"), TEXT("ui_back"), TEXT("ui_deploy") })
		{
			TArray<uint8> Pcm; int32 Rate = 0, Channels = 0;
			TestTrue(FString::Printf(TEXT("%s.wav reads as 16-bit PCM"), Name), FRobotSound::LoadWav(Dir / (FString(Name) + TEXT(".wav")), Pcm, Rate, Channels) && Pcm.Num() > 0);
		}
	}
	else AddInfo(TEXT("Content/Audio/Menu is not checked out as audio here; the file checks were skipped"));
	return true;
}
#endif
