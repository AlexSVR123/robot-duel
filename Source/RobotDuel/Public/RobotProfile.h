// The saved pilot profile: the one thing besides video settings that survives a restart.
//
//   Where      %LOCALAPPDATA%/RobotDuel/Profiles/<account>/profile.json, with profile.bak.json beside it.
//              <account> is the 64-bit Steam ID when Steam is signed in, otherwise "local" (offline and by-IP play).
//              The folder does not depend on the build or the install path, so a reinstall and the demo find it,
//              and Steam Auto-Cloud can mirror it (see docs/PROFILE.md). -UserDir= or -RDProfileDir= move it,
//              which keeps test runs and a second instance on the same PC away from the real profile.
//   Format     JSON with a "version". Older files are migrated forward on load; fields this build does not know
//              (written by a newer build or the full game after the demo) are kept and written back untouched.
//   Damage     a missing, truncated or hand-edited file never stops play: the backup is used, else a new profile.
//
// BOUNDARY. The profile belongs to the person at this PC. It is read and written only on their own machine,
// is never replicated, and no host or RPC can write it. Match rules that decide combat (damage, prices,
// starting credits, loadouts, AI) must never read it: everything here is progress and display only.
// The rule and its table are in docs/PROFILE.md; Tools/check_repository.py lets only the files in its PROFILE_USERS
// name this header or its types, and fails when a file that decides a fight starts to read the profile.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "RobotProfile.generated.h"

class FJsonObject;

/** What one garage robot has done (RobotGarage.h). Added on the owner's own PC when a match ends, like experience. */
struct ROBOTDUEL_API FRobotGarageRecord
{
	int32 Matches = 0, Wins = 0, Kills = 0, Parts = 0;
	int64 Damage = 0;
};

/** A robot of the person's own (RobotGarage.h): a name, a look, a history and a shopping list. It fights with the
 *  numbers of the preset it is built on, exactly as anyone who picks that preset. */
struct ROBOTDUEL_API FRobotGarageRobot
{
	/** "r1", "r2"...: unique in the profile and never given to another robot, even after this one is deleted. */
	FString Id;
	/** As the person typed it. */
	FString Name;
	/** The preset it is built on: the preset's id when it has one, else its name. Frame, legs and arena guns come from it. */
	FString Preset;
	/** The preset's frame and legs when the robot was built or last changed: shown in the garage, and used to find
	 *  the robot a preset again if the data renames its own. */
	FString Frame, Legs;
	/** Its own look: "paint:<frame>", "finish:<frame>", "gun:<gun>" -> item id (RobotCosmetics.h). Banner and title
	 *  belong to the pilot and stay in FRobotProfile::Cosmetics. */
	TMap<FString, FString> Look;
	FRobotGarageRecord Record;
	/** The saved build: shop steps in order (FRobotGarage::StepToken). A plan the shop points at, never gear. */
	TArray<FString> Build;
	/** ISO 8601 UTC. */
	FString Created;
	/** Fields of this robot that this build does not know; written back as they were. */
	TSharedPtr<FJsonObject> Unknown;
};

struct ROBOTDUEL_API FRobotProfile
{
	/** Raise this and add a step to the migration table in RobotProfile.cpp when a saved field changes meaning.
	    Adding a new optional field needs neither.
	    2: the garage. "cosmetics" is now the pilot's own look (banner, title) and the look of preset robots; a garage
	       robot keeps its own paint, finish and gun skins. */
	static constexpr int32 CurrentVersion = 2;

	int32 Version = CurrentVersion;
	/** Pilot experience and the rank it has reached (rank thresholds live in RobotDuelData.json). */
	int64 Experience = 0;
	int32 Rank = 0;
	/** Codex entries seen. */
	TArray<FString> Codex;
	/** Mastery per gun id and per frame id: career damage dealt with it, and career kills (RobotMastery.h). */
	TMap<FString, int32> GunMastery;
	TMap<FString, int32> FrameMastery;
	TMap<FString, int32> GunKills;
	TMap<FString, int32> FrameKills;
	/** Contract id -> progress. */
	TMap<FString, int32> Contracts;
	/** Cosmetic slot -> equipped item id. Slots: "paint:<frame>", "finish:<frame>", "gun:<gun>", "banner", "title"
	    (RobotCosmetics.h). An entry is only worn while the item is still earned or, for a paid item, owned on Steam. */
	TMap<FString, FString> Cosmetics;
	/** Earned cosmetic ids granted outright (contracts, events). Never lists a paid item: those are asked of Steam. */
	TArray<FString> Unlocked;
	/** The garage: the person's own robots, in the order they were built (RobotGarage.h). */
	TArray<FRobotGarageRobot> Garage;
	/** The number the next garage robot's id gets. */
	int32 GarageNext = 1;
	/** The bot campaign run in progress, as the campaign wrote it (RobotCampaign.h); null when no run is open. Only the
	    campaign reads it, and only for its own fights against bots; it is cleared when the run ends. The campaign
	    replaces the object and never changes it in place, so a copy of the profile keeps the run it was copied with. */
	TSharedPtr<FJsonObject> CampaignRun;
	/** Campaign records that outlive a run: "runs:<id>" runs started, "best:<id>" most fights won, "done:<id>" runs won. */
	TMap<FString, int32> Campaigns;
	/** ISO 8601 UTC, for support only. */
	FString Created, Saved;
	/** Top-level fields this build does not know; written back as they were. */
	TSharedPtr<FJsonObject> Unknown;

	FString ToJson() const;
	/** False when the text is not a profile at all (not JSON, or not an object). Wrong or out-of-range values
	    inside a readable file are repaired, not rejected. */
	static bool FromJson(const FString& Text, FRobotProfile& Out, bool* bOutMigrated = nullptr);
};

enum class ERobotProfileLoad : uint8
{
	/** no file yet: a new pilot */
	Fresh,
	Loaded,
	/** an older version, brought forward */
	Migrated,
	/** profile.json was damaged or missing; profile.bak.json was used */
	FromBackup,
	/** both files were damaged: a new profile (the damaged file is kept as profile.corrupt.json) */
	Reset
};

/** File handling for one profile folder. No engine state, so tests can point it at a scratch folder. */
struct ROBOTDUEL_API FRobotProfileStore
{
	static ERobotProfileLoad Load(const FString& Dir, FRobotProfile& Out);
	/** Writes a temporary file, keeps the previous good file as the backup, then swaps the new one in. */
	static bool Save(const FString& Dir, FRobotProfile& Profile);
	static bool HasFiles(const FString& Dir);
	static const TCHAR* Describe(ERobotProfileLoad Result);
	/** The folder that holds one sub-folder per account. */
	static FString Root();
	/** The signed-in Steam ID (digits), or "local". */
	static FString AccountKey();
};

/** The profile of the person playing on this PC. Loaded once when the game starts. */
UCLASS()
class ROBOTDUEL_API URobotProfileSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	static URobotProfileSubsystem* Get(const UObject* WorldContext);

	FRobotProfile& Profile() { EnsureLoaded(); return Data; }
	/** Call after changing the profile. A failed write is logged and never interrupts play. */
	bool Save();
	const FString& Directory() { EnsureLoaded(); return Dir; }
	ERobotProfileLoad LoadResult() { EnsureLoaded(); return Result; }

private:
	void EnsureLoaded();
	FRobotProfile Data;
	FString Dir;
	ERobotProfileLoad Result = ERobotProfileLoad::Fresh;
	bool bLoaded = false;
};
