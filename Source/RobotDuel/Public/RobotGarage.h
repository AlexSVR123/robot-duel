// The garage: robots of the person's own, each with a name, a look, a history and a saved build.
//
//   Robots     up to garage.slots of them (RobotDuelData.json), kept in the pilot profile (RobotProfile.h, field
//              "garage"). Each is built on one of the presets: it has that preset's frame, legs and arena guns and
//              fights with exactly the numbers anyone who picks that preset gets, on basic gear. Every frame is
//              open to everyone, so any preset can be the base.
//   Name       as typed, shown to the other pilots beside the person's name, online too.
//   Look       its own paint, finish and gun skins, worn under the cosmetics rules (RobotCosmetics.h): only items
//              that are earned or owned right now. The banner and title belong to the pilot and every robot wears them.
//   Record     matches, wins, kills, parts destroyed and damage, added on the owner's own PC when a match ends, like
//              experience. Watch mode, training, test duels and scripted runs add nothing. Every garage.killsPerMark
//              kills puts a mark on the robot's name plate, up to garage.maxMarks.
//   Build      an ordered list of shop steps for the large-map wars (guns, modules, MK levels, fusions). The shop
//              points at the next step this robot can take; it never buys by itself, and nothing in a build changes
//              a price, the credits or a robot's numbers.
//
// BOUNDARY. The game mode only ever holds FRobotGaragePick: plain values copied out of the profile by this file
// (id, name, preset, marks), so the menu and the lobby can offer the robots. Combat code never reads the garage.
// Online, a client tells the host only the preset, the robot's name and its marks (shown, never stored); the host
// never writes anyone's garage.
#pragma once

#include "CoreMinimal.h"
#include "RobotDuelTypes.h"
#include "Templates/Function.h"

class ARobotDuelGameMode;
class ARobotPlayerController;
struct FRobotProfile;
struct FRobotGarageRobot;
struct FRobotGarageRecord;
struct IRobotEntitlements;
struct FWarItem;
struct FWarQuote;
struct FWarSide;

/** What the menu and the lobby know about one garage robot. */
struct ROBOTDUEL_API FRobotGaragePick
{
	FString Id, Name;
	/** Index into DATA.presets. */
	int32 Preset = INDEX_NONE;
	int32 Marks = 0;
	bool operator==(const FRobotGaragePick& O) const { return Id == O.Id && Name == O.Name && Preset == O.Preset && Marks == O.Marks; }
};

/** A finished match as the garage sees it. */
struct ROBOTDUEL_API FRobotGarageMatch
{
	/** The garage robot that was flown; empty for a preset. */
	FString Robot;
	bool bWon = false;
	int32 Kills = 0, Parts = 0;
	float Damage = 0.f;
	/** A match like this adds nothing to any record. */
	bool bWatch = false, bTraining = false, bTestDuel = false, bScripted = false;
};

/** One step of a saved build. Saved as a token: "gun:<mount>:<gun>", "mod:<module>", "mk:<module>",
 *  "fuse:<mount>:<a>+<b>=<result>". */
struct ROBOTDUEL_API FRobotBuildStep
{
	enum class EKind : uint8 { Gun, Module, Mk, Fuse };
	EKind Kind = EKind::Gun;
	/** Gun, Fuse: the mount. */
	FString Slot;
	/** Gun: the gun bought; Module, Mk: the module; Fuse: the fused gun. */
	FString Id;
	/** Fuse: the recipe's two guns. */
	FString A, B;
};

struct ROBOTDUEL_API FRobotGarage
{
	// ---- robots
	/** garage.slots, kept within 1..64. */
	static int32 Slots(const FRobotDuelData& Data);
	/** garage.nameLength, kept within 4..64. */
	static int32 NameLength(const FRobotDuelData& Data);
	/** garage.buildSteps, kept within 1..64. */
	static int32 BuildSteps(const FRobotDuelData& Data);
	/** Index into Profile.Garage, or INDEX_NONE. */
	static int32 Find(const FRobotProfile& Profile, const FString& Id);
	/** The preset a robot is built on: its id or name, else the first preset with the same frame and legs. */
	static int32 PresetIndex(const FRobotDuelData& Data, const FString& Key, const FString& Frame = FString(), const FString& Legs = FString());
	/** What a robot saves for a preset: the preset's id when it has one, else its name. */
	static FString PresetKey(const FRobotDuelData& Data, int32 Index);
	/** Printable characters only, spaces folded, trimmed and cut to MaxLength. */
	static FString CleanName(const FString& Typed, int32 MaxLength);
	/** A new robot on this preset, wearing what the pilot wears on its frame and guns today. Its id, or empty (with
	 *  the reason) when the garage is full or the preset is unknown. An empty name gives "<preset> <n>". */
	static FString Create(const FRobotDuelData& Data, FRobotProfile& Profile, int32 Preset, const FString& Name, FString* OutWhy = nullptr);
	static bool Rename(const FRobotDuelData& Data, FRobotProfile& Profile, const FString& Id, const FString& Name, FString* OutWhy = nullptr);
	/** Build the robot on another preset. Its name, look, record and build stay. */
	static bool Rebase(const FRobotDuelData& Data, FRobotProfile& Profile, const FString& Id, int32 Preset);
	static bool Remove(FRobotProfile& Profile, const FString& Id);
	/** The robots the menu can offer: those whose preset still exists, in garage order. */
	static TArray<FRobotGaragePick> Picks(const FRobotDuelData& Data, const FRobotProfile& Profile);

	// ---- choosing a robot (pure: the game mode and the lobby use these with the picks they were given)
	/** The menu's robot choices: every garage robot, then Random, then every preset. */
	static int32 ChoiceCount(const TArray<FRobotGaragePick>& Picks, int32 Presets);
	static int32 ChoiceIndex(const TArray<FRobotGaragePick>& Picks, int32 Presets, const FString& Garage, int32 Preset);
	static void ChoiceAt(const TArray<FRobotGaragePick>& Picks, int32 Presets, int32 Index, int32& OutPreset, FString& OutGarage);

	// ---- look
	/** A slot the robot keeps for itself: paint, finish or a gun skin. Banner and title are the pilot's. */
	static bool IsOwnSlot(const FString& Slot);
	/** What the robot wears: its own slots and the pilot's banner and title, each one checked like any worn item. */
	static TMap<FString, FString> Worn(const FRobotDuelData& Data, const FRobotProfile& Profile, const FString& Id, const IRobotEntitlements& Store);
	/** Put an item in one of the robot's own slots (an empty id clears it). Refused, with the reason, like FRobotCosmetics::Equip. */
	static bool Equip(const FRobotDuelData& Data, FRobotProfile& Profile, const FString& Id, const FString& Slot, const FString& ItemId, const IRobotEntitlements& Store, FString* OutWhy = nullptr);

	// ---- record
	/** False for watch mode, training, test duels, scripted runs and a preset robot. */
	static bool Counts(const FRobotGarageMatch& Match);
	/** Add a finished match to the robot that flew it. True when the profile changed. */
	static bool Record(FRobotProfile& Profile, const FRobotGarageMatch& Match);
	static int32 Marks(const FGarageRules& Rules, const FRobotGarageRecord& Record);

	// ---- saved build
	static FString StepToken(const FRobotBuildStep& Step);
	static bool ParseStep(const FString& Token, FRobotBuildStep& Out);
	/** The steps that took one side's shop loadout from Before to After: a gun that appeared on a mount, a module
	 *  fitted, an MK level bought. Repairs, salvage and perks are not shop steps and do not show. */
	static TArray<FString> Purchases(const FRobotDuelData& Data, const FWarSide& Before, const FWarSide& After);
	/** Replace the robot's build (cut to garage.buildSteps; tokens that do not parse are dropped). */
	static bool SaveBuild(const FRobotDuelData& Data, FRobotProfile& Profile, const FString& Id, const TArray<FString>& Steps);
	/** The side already has what this step buys. MkTarget is the MK the step leads to (Mk steps only). */
	static bool Done(const FRobotBuildStep& Step, const FWarSide& Side, int32 MkTarget = 0);
	/** The shop item for a step on this side's loadout. False when the data has no such recipe any more. */
	static bool ItemFor(const FRobotDuelData& Data, const FRobotBuildStep& Step, const FWarSide& Side, FWarItem& Out);
	/** The step the shop points at: the first one in order that the side has not taken yet and that the shop sells it
	 *  (affordable or not yet: OutQuote says). Steps the shop refuses outright are passed over. INDEX_NONE when the
	 *  build is done. Quote is asked and nothing else: this changes no price, no credits and no loadout. */
	static int32 NextStep(const FRobotDuelData& Data, const TArray<FString>& Build, const FWarSide& Side, TFunctionRef<FWarQuote(const FWarItem&)> Quote, FWarItem* OutItem = nullptr, FWarQuote* OutQuote = nullptr);
	/** A step for people, already in the player's language: "Left arm: Laser", "Module: Coolant", "Coolant: next MK",
	 *  "Fuse Inferno (Left arm)". */
	static FString Describe(const FRobotDuelData& Data, const FRobotBuildStep& Step);

	// ---- the person at this PC
	/** Copy the picks into the game mode's menu and keep its choice valid. Called every frame by Observe and after
	 *  every garage change. Offline and host only. */
	static void Offer(ARobotDuelGameMode* G);
	/** The picks from this PC's own profile (empty in scripted runs). */
	static TArray<FRobotGaragePick> LocalPicks(const UObject* Context);
	/** The garage robot the person at this PC flies, or is about to fly, now: its id, or empty for a preset, a test
	 *  duel, watch mode or a scripted run. Their look and their name plate follow it. */
	static FString LocalRobot(const UObject* Context);
	/** The name and marks other pilots see on that robot. False for none. */
	static bool LocalPlate(const UObject* Context, FString& OutName, int32& OutMarks);
	/** Called every frame by the game mode (offline, host) and by a client's match view: the robot in play, the
	 *  shop steps taken in a war, and the record when the match ends. */
	static void Observe(ARobotDuelGameMode* G);
	/** The saved build of the robot in play this match (empty for none). */
	static const TArray<FString>& BuildInPlay();
	static FString NameInPlay();
	/** The shop steps the person took in their last finished war match, and the robot they flew there. */
	static const TArray<FString>& LastPurchases();
	static FString LastPurchasesRobot();
	/** Online client in the lobby: step to the previous or next of this PC's robot choices and tell the host. */
	static void StepClient(ARobotPlayerController* PC, int32 Dir);
	/** Goes up whenever a garage robot is made, changed, removed or its record grows. */
	static int32 Revision;
};
