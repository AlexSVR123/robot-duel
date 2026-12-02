// Fusion codex: which fused guns, and which of the 85 recipes, this pilot has built.
//
// The codex is a collection goal and nothing else. Every recipe works in a match from the first minute; the codex
// only remembers what the person has already built, in the saved pilot profile (RobotProfile.h, field "codex").
//
//   Entries    "a+b=result" for a recipe the person used, or just "result" when the gun was seen on their robot but
//              the recipe could not be told apart. A gun counts as built when either form names it.
//   Recording  FRobotCodex::Observe runs every frame on the person's own PC (offline, host and client alike) and
//              looks only at their own robot. A fused gun that appears on it is written to the profile at once, so a
//              crash or an early quit keeps it. Bots, watch mode, isolated training and scripted runs record nothing.
//   Branches   codex.branches in RobotDuelData.json groups the 47 fused guns into eight lines, each with a cosmetic
//              reward id for completing it. The cosmetics themselves come with the mastery and cosmetics task.
#pragma once

#include "CoreMinimal.h"
#include "RobotDuelTypes.h"

class ARobotDuelGameMode;
struct FRobotProfile;

struct ROBOTDUEL_API FRobotCodex
{
	static FString RecipeKey(const FFusionRecipe& Recipe);
	static bool HasGun(const FRobotProfile& Profile, const FString& Gun);
	static bool HasRecipe(const FRobotProfile& Profile, const FFusionRecipe& Recipe);
	static int32 GunsBuilt(const FRobotDuelData& Data, const FRobotProfile& Profile);
	static int32 RecipesBuilt(const FRobotDuelData& Data, const FRobotProfile& Profile);
	/** Fused guns in the data (47). */
	static int32 GunCount(const FRobotDuelData& Data);
	static const FCodexBranch* BranchOf(const FRobotDuelData& Data, const FString& Gun);
	static int32 BranchBuilt(const FRobotProfile& Profile, const FCodexBranch& Branch);

	/** Add a fused gun, and the recipe when it is known (an index into Data.Fusions, or INDEX_NONE).
	    OutNew gets the gun id when the gun is new, and "branch:<id>" when that completed its branch.
	    Returns true when the profile changed. */
	static bool Record(const FRobotDuelData& Data, FRobotProfile& Profile, const FString& Gun, int32 Recipe, TArray<FString>* OutNew = nullptr);

	/** The local player asked the shop for a fusion; Observe uses it to tell which recipe built the gun. */
	static void NoteRequest(const UObject* Context, int32 Recipe);
	/** Called every frame by the game mode (host, offline) and by the client's match view. */
	static void Observe(ARobotDuelGameMode* G);
	/** A line for the results screen from an OutNew entry. OutGun is the gun whose icon goes beside it (empty for none). */
	static FString Describe(const FRobotDuelData& Data, const FString& Entry, FString& OutGun);
};
