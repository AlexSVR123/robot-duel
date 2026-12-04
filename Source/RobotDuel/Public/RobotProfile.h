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

struct ROBOTDUEL_API FRobotProfile
{
	/** Raise this and add a step to the migration table in RobotProfile.cpp when a saved field changes meaning.
	    Adding a new optional field needs neither. */
	static constexpr int32 CurrentVersion = 1;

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
