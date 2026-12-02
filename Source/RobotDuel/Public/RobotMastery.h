// Mastery: a long-term goal per gun and per frame.
//
// Every gun and every frame collects the damage its pilot dealt with it and the kills they made with it, over the
// whole career, in the saved pilot profile (RobotProfile.h). Points = damage + kills x mastery.killPoints; the
// thresholds in mastery.gun / mastery.frame of RobotDuelData.json turn points into levels (five by default).
//
// Mastery is display and cosmetics only. It is added on the person's own PC when their match ends, host and client
// alike (ARobotDuelGameMode::AwardLocalPlayer), from their own robot's tallies; nothing in a match reads it.
//
//   Guns     damage and kills are credited to the gun that fired the shot (FRobotGunCredit around the shot's
//            resolution). Fire that keeps burning after the hit, drones, rams and supers are not a gun's work: they
//            count for the frame only.
//   Frames   everything the robot did while it was this frame. A Salvage war refit that changes the frame banks the
//            old frame's share first (ARobotPawn::InheritTallies).
//   Online   the host keeps the tallies and sends each pilot only their own (ARobotPawn::NetMastery).
#pragma once

#include "CoreMinimal.h"
#include "RobotDuelTypes.h"

class ARobotPawn;
class ARobotDuelGameMode;
struct FRobotProfile;
struct FRobotMatchSummary;
struct FRobotShot;

/** Damage and kills with one gun or one frame in one match. */
struct FRobotItemTally
{
	float Dmg = 0.f;
	int32 Kills = 0;
};

struct ROBOTDUEL_API FRobotMastery
{
	static int64 Points(const FMasteryRules& Rules, int64 Damage, int64 Kills);
	/** 0 = no level yet; the number of thresholds is the top level. A threshold that does not rise ends the ladder. */
	static int32 Level(const TArray<int32>& Thresholds, int64 Points);
	static int32 MaxLevel(const TArray<int32>& Thresholds);
	/** Points where this level starts and where the next one starts. False at the top level. */
	static bool LevelSpan(const TArray<int32>& Thresholds, int32 Level, int64& OutFrom, int64& OutTo);
	static FString LevelName(const FMasteryRules& Rules, int32 Level);

	static int64 GunPoints(const FMasteryRules& Rules, const FRobotProfile& Profile, const FString& Gun);
	static int64 FramePoints(const FMasteryRules& Rules, const FRobotProfile& Profile, const FString& Frame);
	static int32 GunLevel(const FMasteryRules& Rules, const FRobotProfile& Profile, const FString& Gun);
	static int32 FrameLevel(const FMasteryRules& Rules, const FRobotProfile& Profile, const FString& Frame);

	/** Add one match ("gun:<id>" / "frame:<id>" -> tally) to the profile. Ids the data does not have are ignored.
	    OutLines gets the lines for the results screen: level-ups and what they unlocked first, then the largest gains. */
	static bool Add(const FRobotDuelData& Data, FRobotProfile& Profile, const TMap<FString, FRobotItemTally>& Match, TArray<FString>* OutLines = nullptr, int32 MaxLines = 4);
	/** The local player's finished match: called by ARobotDuelGameMode::AwardLocalPlayer before the profile is saved. */
	static void Award(ARobotDuelGameMode* G, FRobotProfile& Profile, FRobotMatchSummary& Summary);
};

/** Credits what a robot's tally gains while this is alive to the gun that fired the shot. Only the outermost one
 *  counts, so a blast inside an impact is not added twice. Server and offline only. */
struct ROBOTDUEL_API FRobotGunCredit
{
	FRobotGunCredit(ARobotPawn* InOwner, const FRobotShot& Shot);
	~FRobotGunCredit();
	FRobotGunCredit(const FRobotGunCredit&) = delete;
	FRobotGunCredit& operator=(const FRobotGunCredit&) = delete;
private:
	TWeakObjectPtr<ARobotPawn> Owner;
	FName WeaponKey;
	float Dmg = 0.f;
	int32 Kills = 0;
	bool bOuter = false;
	static int32 Depth;
};
