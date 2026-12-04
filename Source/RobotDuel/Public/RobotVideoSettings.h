// Video / sound settings: picture (brightness, gamma, contrast, bloom, motion blur),
// display (quality, resolution, window mode, render scale, VSync, frame cap), UI size and volume.
// The picture options drive one high-priority unbound post-process volume; display options go
// through UGameUserSettings. Everything is saved to GameUserSettings.ini and restored on start.
#pragma once

#include "CoreMinimal.h"

class UWorld;

enum class ERobotVideoRow : uint8
{
	Brightness, Gamma, Contrast, Bloom, MotionBlur,
	Quality, Resolution, WindowMode, RenderScale, VSync, FrameLimit,
	UiSize, HudText, Volume, MusicVolume, AmbienceVolume, Controls, MouseSens, View, CockpitMotion, Language, PartLock,
	Count
};

struct ROBOTDUEL_API FRobotVideo
{
	// picture
	float Brightness = -0.5f; // exposure bias in stops (EV); the arena is bright, so start a bit darker
	float Gamma = 0.92f;      // < 1 darker mid-tones, > 1 brighter
	float Contrast = 1.f;     // on top of the arena's own grade
	float Bloom = 0.8f;       // on top of the arena's own bloom
	bool bMotionBlur = false;
	// display
	int32 Quality = 3;        // 0 low .. 4 cinematic
	FIntPoint Resolution = FIntPoint(0, 0); // 0 = keep the current one
	int32 WindowMode = 1;     // 0 fullscreen, 1 windowed fullscreen, 2 windowed
	float RenderScale = 1.f;  // 0.5 .. 1
	bool bVSync = true;
	int32 FrameLimit = 0;     // 0 unlimited
	// interface / sound
	float UiScale = 1.35f;
	float HudTextScale = 1.f;
	float Volume = 1.f;          // everything
	float MusicVolume = 0.7f;    // the menu theme, on top of Volume
	float AmbienceVolume = 0.7f; // the menu's hangar ambience, on top of Volume
	// controls
	/** Arcade: W/A/S/D move relative to the camera and the legs turn by themselves. Off = classic tank steering. */
	bool bArcadeControls = true;
	float MouseSens = 1.f;    // multiplier on the mouse look speed
	/** Experimental hold-T target/part selection; CVar rd.PartLock can override this. */
	bool bPartLock = false;
	/** Fly from inside the cabin (RobotCockpit.h). V switches in a fight. Off = the camera behind the robot. */
	bool bCockpitView = false;
	/** How much the cabin throws the pilot's head about: 0 = a steady picture, 1 = as designed, up to 1.5. */
	float CockpitMotion = 1.f;
	/** "en" or "ru". Empty until the saved value or the system language is read. */
	FString Language;

	static FRobotVideo& Get();
	/** Read the saved values (once) and apply them to this world. */
	static void LoadAndApply(UWorld* World);
	/** Picture options only (cheap; call after every change and when a new arena spawns). */
	static void ApplyPicture(UWorld* World);
	/** Display options (resolution, window, quality...). */
	static void ApplyDisplay();
	static void Save();
	static void ResetDefaults(UWorld* World);

	static FString RowName(ERobotVideoRow Row);
	static FString RowValue(ERobotVideoRow Row);
	static FString RowHint(ERobotVideoRow Row);
	/** Change one row by Dir (-1 / +1), apply and save. */
	static void Step(UWorld* World, ERobotVideoRow Row, int32 Dir);

private:
	static TArray<FIntPoint> Resolutions();
	bool bLoaded = false;
};
