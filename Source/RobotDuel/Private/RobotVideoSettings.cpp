#include "RobotVideoSettings.h"
#include "RobotLocale.h"
#include "RobotSound.h"
#include "RobotMenuAudio.h"
#include "RobotDuelHUD.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/PostProcessVolume.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/ConfigCacheIni.h"
#include "EngineUtils.h"

namespace
{
	const TCHAR* Section = TEXT("/Script/RobotDuel.VideoSettings");
	const FName PPTag(TEXT("RobotVideoSettings"));
	const TCHAR* QualityNames[] = { TEXT("Low"), TEXT("Medium"), TEXT("High"), TEXT("Epic"), TEXT("Cinematic") };
	const TCHAR* WindowNames[] = { TEXT("Fullscreen"), TEXT("Borderless window"), TEXT("Windowed") };
	const int32 FrameSteps[] = { 0, 30, 60, 90, 120, 144, 165, 240 };

	UGameUserSettings* Gus() { return GEngine ? GEngine->GetGameUserSettings() : nullptr; }

	float StepF(float V, float Step, float Lo, float Hi, int32 Dir) { return FMath::Clamp(FMath::RoundToFloat((V + Step * Dir) / Step) * Step, Lo, Hi); }

	/** Our own unbound volume, above the arena's (which keeps its look; we only add on top). */
	APostProcessVolume* SettingsVolume(UWorld* World)
	{
		for (TActorIterator<APostProcessVolume> It(World); It; ++It)
			if (It->Tags.Contains(PPTag)) return *It;
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		APostProcessVolume* V = World->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FTransform::Identity, P);
		if (!V) return nullptr;
		V->Tags.Add(PPTag);
		V->bUnbound = true;
		V->Priority = 1000.f;
		V->BlendWeight = 1.f;
		return V;
	}
}

FRobotVideo& FRobotVideo::Get()
{
	static FRobotVideo V;
	return V;
}

TArray<FIntPoint> FRobotVideo::Resolutions()
{
	TArray<FIntPoint> All, Out;
	UKismetSystemLibrary::GetSupportedFullscreenResolutions(All);
	for (const FIntPoint& R : All)
		if (R.X >= 1024 && R.Y >= 600) Out.AddUnique(R);
	if (UGameUserSettings* S = Gus()) Out.AddUnique(S->GetScreenResolution());
	Out.Sort([](const FIntPoint& A, const FIntPoint& B) { return A.X * A.Y < B.X * B.Y || (A.X * A.Y == B.X * B.Y && A.X < B.X); });
	return Out;
}

void FRobotVideo::LoadAndApply(UWorld* World)
{
	FRobotVideo& V = Get();
	if (!V.bLoaded)
	{
		V.bLoaded = true;
		if (GConfig)
		{
			GConfig->GetFloat(Section, TEXT("Brightness"), V.Brightness, GGameUserSettingsIni);
			GConfig->GetFloat(Section, TEXT("Gamma"), V.Gamma, GGameUserSettingsIni);
			GConfig->GetFloat(Section, TEXT("Contrast"), V.Contrast, GGameUserSettingsIni);
			GConfig->GetFloat(Section, TEXT("Bloom"), V.Bloom, GGameUserSettingsIni);
			GConfig->GetBool(Section, TEXT("MotionBlur"), V.bMotionBlur, GGameUserSettingsIni);
			GConfig->GetFloat(Section, TEXT("UiScale"), V.UiScale, GGameUserSettingsIni);
			GConfig->GetFloat(Section, TEXT("HudTextScale"), V.HudTextScale, GGameUserSettingsIni);
			GConfig->GetFloat(Section, TEXT("Volume"), V.Volume, GGameUserSettingsIni);
			GConfig->GetFloat(Section, TEXT("MusicVolume"), V.MusicVolume, GGameUserSettingsIni);
			GConfig->GetFloat(Section, TEXT("AmbienceVolume"), V.AmbienceVolume, GGameUserSettingsIni);
			GConfig->GetBool(Section, TEXT("ArcadeControls"), V.bArcadeControls, GGameUserSettingsIni);
			GConfig->GetFloat(Section, TEXT("MouseSens"), V.MouseSens, GGameUserSettingsIni);
			GConfig->GetBool(Section, TEXT("PartLock"), V.bPartLock, GGameUserSettingsIni);
			GConfig->GetBool(Section, TEXT("CockpitView"), V.bCockpitView, GGameUserSettingsIni);
			GConfig->GetFloat(Section, TEXT("CockpitMotion"), V.CockpitMotion, GGameUserSettingsIni);
			FString SavedLang;
			if (GConfig->GetString(Section, TEXT("Language"), SavedLang, GGameUserSettingsIni)
				&& (SavedLang == TEXT("en") || SavedLang == TEXT("ru")))
				V.Language = SavedLang;
		}
		if (V.Language.IsEmpty()) V.Language = FRobotLocale::DefaultLanguage();
		FRobotLocale::SetLanguage(V.Language);
		if (UGameUserSettings* S = Gus())
		{
			S->LoadSettings();
			const int32 Q = S->GetOverallScalabilityLevel(); // -1 = custom mix
			V.Quality = Q < 0 ? 3 : FMath::Min(Q, 4);
			V.Resolution = S->GetScreenResolution();
			V.WindowMode = FMath::Clamp(int32(S->GetFullscreenMode()), 0, 2);
			V.RenderScale = FMath::Clamp(S->GetResolutionScaleNormalized(), 0.5f, 1.f);
			V.bVSync = S->IsVSyncEnabled();
			V.FrameLimit = FMath::RoundToInt(S->GetFrameRateLimit());
		}
	}
	FRobotSound::Volume = V.Volume;
	FRobotMenuAudio::MusicVolume = FMath::Clamp(V.MusicVolume, 0.f, 1.f);
	FRobotMenuAudio::AmbienceVolume = FMath::Clamp(V.AmbienceVolume, 0.f, 1.f);
	ApplyPicture(World);
}

void FRobotVideo::ApplyPicture(UWorld* World)
{
	if (!World || !World->IsGameWorld()) return;
	const FRobotVideo& V = Get();
	if (APostProcessVolume* PV = SettingsVolume(World))
	{
		FPostProcessSettings& S = PV->Settings;
		S.bOverride_AutoExposureBias = true; S.AutoExposureBias = V.Brightness;
		S.bOverride_ColorGamma = true; S.ColorGamma = FVector4(V.Gamma, V.Gamma, V.Gamma, 1.f);
		const float C = 1.08f * V.Contrast; // the arena grade uses 1.08
		S.bOverride_ColorContrast = true; S.ColorContrast = FVector4(C, C, C, 1.f);
		S.bOverride_BloomIntensity = true; S.BloomIntensity = 0.85f * V.Bloom;
		S.bOverride_MotionBlurAmount = true; S.MotionBlurAmount = V.bMotionBlur ? 0.45f : 0.f;
	}
	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
		if (APlayerController* PC = It->Get())
			if (ARobotDuelHUD* H = Cast<ARobotDuelHUD>(PC->GetHUD())) { H->UiScale = V.UiScale; H->HudTextScale = FMath::Clamp(V.HudTextScale, 0.8f, 1.4f); }
	FRobotSound::Volume = V.Volume;
	FRobotMenuAudio::MusicVolume = FMath::Clamp(V.MusicVolume, 0.f, 1.f);
	FRobotMenuAudio::AmbienceVolume = FMath::Clamp(V.AmbienceVolume, 0.f, 1.f);
}

void FRobotVideo::ApplyDisplay()
{
	UGameUserSettings* S = Gus();
	if (!S) return;
	const FRobotVideo& V = Get();
	S->SetOverallScalabilityLevel(V.Quality);
	if (V.Resolution.X > 0 && V.Resolution.Y > 0) S->SetScreenResolution(V.Resolution);
	S->SetFullscreenMode(EWindowMode::ConvertIntToWindowMode(V.WindowMode));
	S->SetResolutionScaleNormalized(V.RenderScale);
	S->SetVSyncEnabled(V.bVSync);
	S->SetFrameRateLimit(float(V.FrameLimit));
	S->ApplySettings(false);
}

void FRobotVideo::Save()
{
	const FRobotVideo& V = Get();
	if (GConfig)
	{
		GConfig->SetFloat(Section, TEXT("Brightness"), V.Brightness, GGameUserSettingsIni);
		GConfig->SetFloat(Section, TEXT("Gamma"), V.Gamma, GGameUserSettingsIni);
		GConfig->SetFloat(Section, TEXT("Contrast"), V.Contrast, GGameUserSettingsIni);
		GConfig->SetFloat(Section, TEXT("Bloom"), V.Bloom, GGameUserSettingsIni);
		GConfig->SetBool(Section, TEXT("MotionBlur"), V.bMotionBlur, GGameUserSettingsIni);
		GConfig->SetFloat(Section, TEXT("UiScale"), V.UiScale, GGameUserSettingsIni);
		GConfig->SetFloat(Section, TEXT("HudTextScale"), V.HudTextScale, GGameUserSettingsIni);
		GConfig->SetFloat(Section, TEXT("Volume"), V.Volume, GGameUserSettingsIni);
		GConfig->SetFloat(Section, TEXT("MusicVolume"), V.MusicVolume, GGameUserSettingsIni);
		GConfig->SetFloat(Section, TEXT("AmbienceVolume"), V.AmbienceVolume, GGameUserSettingsIni);
		GConfig->SetBool(Section, TEXT("ArcadeControls"), V.bArcadeControls, GGameUserSettingsIni);
		GConfig->SetFloat(Section, TEXT("MouseSens"), V.MouseSens, GGameUserSettingsIni);
		GConfig->SetBool(Section, TEXT("PartLock"), V.bPartLock, GGameUserSettingsIni);
		GConfig->SetBool(Section, TEXT("CockpitView"), V.bCockpitView, GGameUserSettingsIni);
		GConfig->SetFloat(Section, TEXT("CockpitMotion"), V.CockpitMotion, GGameUserSettingsIni);
		GConfig->SetString(Section, TEXT("Language"), *V.Language, GGameUserSettingsIni);
	}
	if (UGameUserSettings* S = Gus()) S->SaveSettings(); // also flushes GameUserSettings.ini
	else if (GConfig) GConfig->Flush(false, GGameUserSettingsIni);
}

void FRobotVideo::ResetDefaults(UWorld* World)
{
	FRobotVideo& V = Get();
	const FIntPoint Res = V.Resolution;
	const int32 Win = V.WindowMode;
	V = FRobotVideo();
	V.bLoaded = true;
	V.Resolution = Res; // keep the screen as it is
	V.WindowMode = Win;
	V.Language = FRobotLocale::DefaultLanguage();
	FRobotLocale::SetLanguage(V.Language);
	ApplyPicture(World);
	ApplyDisplay();
	Save();
}

FString FRobotVideo::RowName(ERobotVideoRow Row)
{
	switch (Row)
	{
	case ERobotVideoRow::Brightness: return TEXT("Brightness");
	case ERobotVideoRow::Gamma: return TEXT("Gamma");
	case ERobotVideoRow::Contrast: return TEXT("Contrast");
	case ERobotVideoRow::Bloom: return TEXT("Glow (bloom)");
	case ERobotVideoRow::MotionBlur: return TEXT("Motion blur");
	case ERobotVideoRow::Quality: return TEXT("Graphics quality");
	case ERobotVideoRow::Resolution: return TEXT("Resolution");
	case ERobotVideoRow::WindowMode: return TEXT("Display mode");
	case ERobotVideoRow::RenderScale: return TEXT("Render scale");
	case ERobotVideoRow::VSync: return TEXT("VSync");
	case ERobotVideoRow::FrameLimit: return TEXT("Frame rate cap");
	case ERobotVideoRow::UiSize: return TEXT("Interface layout size");
	case ERobotVideoRow::HudText: return TEXT("Interface text size");
	case ERobotVideoRow::Volume: return TEXT("Sound volume");
	case ERobotVideoRow::MusicVolume: return TEXT("Music volume");
	case ERobotVideoRow::AmbienceVolume: return TEXT("Menu ambience volume");
	case ERobotVideoRow::Controls: return TEXT("Controls");
	case ERobotVideoRow::MouseSens: return TEXT("Mouse sensitivity");
	case ERobotVideoRow::View: return TEXT("Pilot view");
	case ERobotVideoRow::CockpitMotion: return TEXT("Cockpit motion");
	case ERobotVideoRow::Language: return TEXT("Language");
	case ERobotVideoRow::PartLock: return TEXT("Part targeting (prototype)");
	default: return FString();
	}
}

FString FRobotVideo::RowValue(ERobotVideoRow Row)
{
	const FRobotVideo& V = Get();
	switch (Row)
	{
	case ERobotVideoRow::Brightness: return FString::Printf(TEXT("%+.1f"), V.Brightness);
	case ERobotVideoRow::Gamma: return FString::Printf(TEXT("%.2f"), V.Gamma);
	case ERobotVideoRow::Contrast: return FString::Printf(TEXT("%d%%"), FMath::RoundToInt(V.Contrast * 100.f));
	case ERobotVideoRow::Bloom: return V.Bloom <= 0.f ? FString(TEXT("Off")) : FString::Printf(TEXT("%d%%"), FMath::RoundToInt(V.Bloom * 100.f));
	case ERobotVideoRow::MotionBlur: return V.bMotionBlur ? TEXT("On") : TEXT("Off");
	case ERobotVideoRow::Quality: return QualityNames[FMath::Clamp(V.Quality, 0, 4)];
	case ERobotVideoRow::Resolution:
	{
		FIntPoint R = V.Resolution;
		if (R.X <= 0) if (UGameUserSettings* S = Gus()) R = S->GetScreenResolution();
		return FString::Printf(TEXT("%d x %d"), R.X, R.Y);
	}
	case ERobotVideoRow::WindowMode: return WindowNames[FMath::Clamp(V.WindowMode, 0, 2)];
	case ERobotVideoRow::RenderScale: return FString::Printf(TEXT("%d%%"), FMath::RoundToInt(V.RenderScale * 100.f));
	case ERobotVideoRow::VSync: return V.bVSync ? TEXT("On") : TEXT("Off");
	case ERobotVideoRow::FrameLimit: return V.FrameLimit <= 0 ? FString(TEXT("Unlimited")) : FString::Printf(TEXT("%d fps"), V.FrameLimit);
	case ERobotVideoRow::UiSize: return FString::Printf(TEXT("%d%%"), FMath::RoundToInt(V.UiScale / 1.35f * 100.f));
	case ERobotVideoRow::HudText: return FString::Printf(TEXT("%d%%"), FMath::RoundToInt(V.HudTextScale * 100.f));
	case ERobotVideoRow::Volume: return FString::Printf(TEXT("%d%%"), FMath::RoundToInt(V.Volume * 100.f));
	case ERobotVideoRow::MusicVolume: return V.MusicVolume <= 0.f ? FString(TEXT("Off")) : FString::Printf(TEXT("%d%%"), FMath::RoundToInt(V.MusicVolume * 100.f));
	case ERobotVideoRow::AmbienceVolume: return V.AmbienceVolume <= 0.f ? FString(TEXT("Off")) : FString::Printf(TEXT("%d%%"), FMath::RoundToInt(V.AmbienceVolume * 100.f));
	case ERobotVideoRow::Controls: return V.bArcadeControls ? TEXT("Arcade") : TEXT("Classic (tank)");
	case ERobotVideoRow::MouseSens: return FString::Printf(TEXT("%d%%"), FMath::RoundToInt(V.MouseSens * 100.f));
	case ERobotVideoRow::View: return V.bCockpitView ? TEXT("Cockpit") : TEXT("Behind the robot");
	case ERobotVideoRow::CockpitMotion: return V.CockpitMotion < 0.05f ? FString(TEXT("Steady")) : FString::Printf(TEXT("%d%%"), FMath::RoundToInt(V.CockpitMotion * 100.f));
	case ERobotVideoRow::Language: return V.Language == TEXT("ru") ? TEXT("Russian") : TEXT("English");
	case ERobotVideoRow::PartLock: return V.bPartLock ? TEXT("On") : TEXT("Off");
	default: return FString();
	}
}

FString FRobotVideo::RowHint(ERobotVideoRow Row)
{
	switch (Row)
	{
	case ERobotVideoRow::UiSize: return TEXT("Menu and control layout. Robot status panels keep a compact width.");
	case ERobotVideoRow::HudText: return TEXT("Text size in robot panels, menus and the shop. Window dimensions stay the same.");
	case ERobotVideoRow::Brightness: return TEXT("Camera exposure in stops. Lower it if the scene looks washed out.");
	case ERobotVideoRow::Gamma: return TEXT("Mid-tone brightness. Below 1 is darker and moodier, above 1 lifts the shadows.");
	case ERobotVideoRow::Contrast: return TEXT("Difference between darks and lights.");
	case ERobotVideoRow::Bloom: return TEXT("Glow around bright lights, flashes and explosions.");
	case ERobotVideoRow::Resolution:
	case ERobotVideoRow::WindowMode: return TEXT("Applies in the standalone game. The editor's play window keeps its own size.");
	case ERobotVideoRow::RenderScale: return TEXT("Lower renders fewer pixels and runs faster, but looks softer.");
	case ERobotVideoRow::Quality: return TEXT("Shadows, effects, view distance and anti-aliasing in one setting.");
	case ERobotVideoRow::Volume: return TEXT("Everything you hear. The music and the menu ambience have their own levels under it.");
	case ERobotVideoRow::MusicVolume: return TEXT("The main menu theme.");
	case ERobotVideoRow::AmbienceVolume: return TEXT("Hangar air, distant guns, machinery and radio in the main menu.");
	case ERobotVideoRow::Controls: return TEXT("Arcade: W/S/A/D move where the camera looks and the legs turn by themselves; the mouse aims. Classic: A/D turn the legs, Q/E sidestep.");
	case ERobotVideoRow::MouseSens: return TEXT("How fast the camera and the crosshair follow the mouse.");
	case ERobotVideoRow::View: return TEXT("Cockpit: fly from inside the cabin, with the gun barrels in view. V switches during a fight.");
	case ERobotVideoRow::CockpitMotion: return TEXT("How much steps, recoil and hits throw the cockpit view about. Steady keeps the picture still.");
	case ERobotVideoRow::Language: return TEXT("Menus, battle text and gear names. Key labels such as WASD stay as printed on the keyboard.");
	case ERobotVideoRow::PartLock: return TEXT("Hold T to track an enemy part. Slow mouse gestures select parts; a sharp flick releases tracking for free look. Release and press T to acquire again. Experimental.");
	default: return FString();
	}
}

void FRobotVideo::Step(UWorld* World, ERobotVideoRow Row, int32 Dir)
{
	FRobotVideo& V = Get();
	bool bDisplay = false;
	switch (Row)
	{
	case ERobotVideoRow::Brightness: V.Brightness = StepF(V.Brightness, 0.25f, -4.f, 3.f, Dir); break;
	case ERobotVideoRow::Gamma: V.Gamma = StepF(V.Gamma, 0.04f, 0.5f, 1.6f, Dir); break;
	case ERobotVideoRow::Contrast: V.Contrast = StepF(V.Contrast, 0.05f, 0.7f, 1.4f, Dir); break;
	case ERobotVideoRow::Bloom: V.Bloom = StepF(V.Bloom, 0.1f, 0.f, 2.f, Dir); break;
	case ERobotVideoRow::MotionBlur: V.bMotionBlur = !V.bMotionBlur; break;
	case ERobotVideoRow::Quality: V.Quality = FMath::Clamp(V.Quality + Dir, 0, 4); bDisplay = true; break;
	case ERobotVideoRow::Resolution:
	{
		const TArray<FIntPoint> L = Resolutions();
		if (L.Num() == 0) break;
		int32 I = L.IndexOfByKey(V.Resolution);
		if (I == INDEX_NONE) I = L.Num() - 1;
		V.Resolution = L[FMath::Clamp(I + Dir, 0, L.Num() - 1)];
		bDisplay = true;
		break;
	}
	case ERobotVideoRow::WindowMode: V.WindowMode = (V.WindowMode + Dir + 3) % 3; bDisplay = true; break;
	case ERobotVideoRow::RenderScale: V.RenderScale = StepF(V.RenderScale, 0.05f, 0.5f, 1.f, Dir); bDisplay = true; break;
	case ERobotVideoRow::VSync: V.bVSync = !V.bVSync; bDisplay = true; break;
	case ERobotVideoRow::FrameLimit:
	{
		const int32 N = UE_ARRAY_COUNT(FrameSteps);
		int32 I = 0;
		for (int32 k = 0; k < N; ++k) if (FrameSteps[k] == V.FrameLimit) I = k;
		V.FrameLimit = FrameSteps[(I + Dir + N) % N];
		bDisplay = true;
		break;
	}
	case ERobotVideoRow::UiSize: V.UiScale = StepF(V.UiScale, 0.05f, 0.8f, 2.2f, Dir); break;
	case ERobotVideoRow::HudText: V.HudTextScale = StepF(V.HudTextScale, 0.1f, 0.8f, 1.4f, Dir); break;
	case ERobotVideoRow::Volume: V.Volume = StepF(V.Volume, 0.1f, 0.f, 1.5f, Dir); break;
	case ERobotVideoRow::MusicVolume: V.MusicVolume = StepF(V.MusicVolume, 0.1f, 0.f, 1.f, Dir); break;
	case ERobotVideoRow::AmbienceVolume: V.AmbienceVolume = StepF(V.AmbienceVolume, 0.1f, 0.f, 1.f, Dir); break;
	case ERobotVideoRow::Controls: V.bArcadeControls = !V.bArcadeControls; break;
	case ERobotVideoRow::MouseSens: V.MouseSens = StepF(V.MouseSens, 0.1f, 0.3f, 3.f, Dir); break;
	case ERobotVideoRow::PartLock: V.bPartLock = !V.bPartLock; break;
	case ERobotVideoRow::View: V.bCockpitView = !V.bCockpitView; break;
	case ERobotVideoRow::CockpitMotion: V.CockpitMotion = StepF(V.CockpitMotion, 0.25f, 0.f, 1.5f, Dir); break;
	case ERobotVideoRow::Language:
		V.Language = V.Language == TEXT("ru") ? TEXT("en") : TEXT("ru");
		FRobotLocale::SetLanguage(V.Language);
		break;
	default: break;
	}
	ApplyPicture(World);
	if (bDisplay) ApplyDisplay();
	Save();
}
