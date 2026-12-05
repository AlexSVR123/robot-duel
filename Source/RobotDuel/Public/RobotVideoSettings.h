// Video / sound settings: picture (brightness, gamma, contrast, bloom, motion blur),
// display (quality, resolution, window mode, render scale, VSync, frame cap), UI size and volume.
// The picture options drive one high-priority unbound post-process volume; display options go
// through UGameUserSettings. Everything is saved to GameUserSettings.ini and restored on start.
#pragma once

#include "CoreMinimal.h"
#include "InputCoreTypes.h"

class UWorld;

enum class ERobotAimBinding : uint8
{
	Activate, LeftTarget, RightTarget, Dismount, Cockpit, Core, LeftArm, RightArm, LeftLeg, RightLeg,
	Power, CockpitView, FreeLook, Shop, Count
};

enum class ERobotVideoRow : uint8
{
	Brightness, Gamma, Contrast, Bloom, MotionBlur,
	Quality, Resolution, WindowMode, RenderScale, VSync, FrameLimit,
	UiSize, HudText, Volume, MusicVolume, AmbienceVolume, Announcer, Controls, MouseSens, ZoomLevels, View, CockpitMotion, Language, PartLock,
	PartLockKey, PartLockLeftKey, PartLockRightKey, PartLockSensitivity, PartLockRelease, PartLockRadius,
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
	/** Fight callouts (RobotHitCallouts.h): -1 off, 0 text only, above 0 the announcer's volume on top of Volume. */
	float AnnouncerLevel = 1.f;
	// controls
	/** Arcade: W/A/S/D move relative to the camera and the legs turn by themselves. Off = classic tank steering. */
	bool bArcadeControls = true;
	float MouseSens = 1.f;    // multiplier on the mouse look speed
	/** Optical zoom steps on the zoom key (RobotAimZoom.h): 1 = hold to zoom, 2 or 3 = each press steps 2.5x, 4x, 6x, then normal. */
	int32 ZoomLevels = 1;
	/** Local target/part selection; CVar rd.PartLock can override the enabled flag. */
	bool bPartLock = false;
	bool bPartLockAlways = false;
	FName PartLockKeyName = FName(TEXT("Y"));
	FName PartLockLeftKeyName = FName(TEXT("Q"));
	FName PartLockRightKeyName = FName(TEXT("E"));
	/** Optional and unassigned by default (NAME_None): drops the current target, see FRobotPartLock::Dismount. */
	FName PartLockDismountKeyName;
	FName PartLockCockpitKeyName = FName(TEXT("R"));
	FName PartLockCoreKeyName = FName(TEXT("T"));
	FName PartLockLeftArmKeyName = FName(TEXT("F"));
	FName PartLockRightArmKeyName = FName(TEXT("G"));
	FName PartLockLeftLegKeyName = FName(TEXT("C"));
	FName PartLockRightLegKeyName = FName(TEXT("V"));
	FName PowerKeyName = FName(TEXT("J"));
	FName CockpitViewKeyName = FName(TEXT("K"));
	FName FreeLookKeyName = FName(TEXT("N"));
	FName ShopKeyName = FName(TEXT("B"));
	/** Mouse gesture gain for choosing another part, independent of camera sensitivity. */
	float PartLockSensitivity = 1.f;
	/** How easily a mouse movement leaves the lock: divides the flick, sweep and edge thresholds. 0.5 .. 2. */
	float PartLockReleaseSensitivity = 1.f;
	/** Factor on how far from the crosshair an enemy is locked, in Hold and Always mode alike. 0.5 .. 3. */
	float PartLockRadius = 1.f;
	/** Fly from inside the cabin (RobotCockpit.h). CockpitView binding switches in a fight. */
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
	static FKey BindingKey(ERobotAimBinding Binding);
	static FKey PartLockKey() { return BindingKey(ERobotAimBinding::Activate); }
	static constexpr int32 BindingCount() { return int32(ERobotAimBinding::Count); }
	static constexpr int32 MainRowCount() { return int32(ERobotVideoRow::PartLock) + 1; }
	static constexpr int32 MaxZoomLevels = 3;
	/** Saved input is untrusted: anything outside 1..MaxZoomLevels means the default single held zoom. */
	static int32 SanitizeZoomLevels(int32 Levels) { return Levels >= 1 && Levels <= MaxZoomLevels ? Levels : 1; }
	/** Mode, every binding, then the three sliders: part switch, release and lock-on radius. */
	static constexpr int32 AimRowCount() { return BindingCount() + 4; }
	/** The setting on a row of the auto aim page, or ERobotVideoRow::Count for a key row. */
	static ERobotVideoRow AimRowSetting(int32 Row);
	/** The binding on a row of the auto aim page; false for the mode and slider rows. */
	static bool AimRowBinding(int32 Row, ERobotAimBinding& Binding);
	/** The auto aim page row that shows a setting, or INDEX_NONE. */
	static int32 AimRowOf(ERobotVideoRow Row);
	static FString BindingName(ERobotAimBinding Binding);
	static FString BindingHint(ERobotAimBinding Binding);
	/** An optional binding may stay unassigned; BindingKey is then an invalid key. */
	static bool IsOptionalBinding(ERobotAimBinding Binding);
	/** The key as the settings page shows it: its name, or "Not set" for an unassigned optional binding. */
	static FString BindingValue(ERobotAimBinding Binding);
	/** Unassign an optional binding and save. False for a required one. */
	static bool ClearAimKey(ERobotAimBinding Binding);
	/** Reject existing gameplay/menu controls and duplicate aim bindings. */
	static bool IsAllowedAimKey(const FKey& Key, ERobotAimBinding Binding);
	/** Save immediately if accepted. Invalid/conflicting assignments leave the old binding intact. */
	static bool SetAimKey(const FKey& Key, ERobotAimBinding Binding);
	/** Saved input is untrusted: invalid or conflicting sets revert to the safe defaults. No I/O. */
	static void SanitizeAimBindings(FRobotVideo& Settings);

	static FString RowName(ERobotVideoRow Row);
	static FString RowValue(ERobotVideoRow Row);
	static FString RowHint(ERobotVideoRow Row);
	/** Change one row by Dir (-1 / +1), apply and save. */
	static void Step(UWorld* World, ERobotVideoRow Row, int32 Dir);

private:
	static TArray<FIntPoint> Resolutions();
	bool bLoaded = false;
};
