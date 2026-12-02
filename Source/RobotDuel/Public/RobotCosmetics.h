// Cosmetics: what a pilot's robot, guns and name plate look like. Looks only.
//
//   Slots      a paint scheme and a surface finish per frame, a skin per gun, one banner and one title. The pilot
//              profile maps a slot ("paint:<frame>", "finish:<frame>", "gun:<gun>", "banner", "title") to an item id.
//   Items      cosmetics.items in RobotDuelData.json (free and earned), plus every pack file in
//              Content/Data/Cosmetics (paid). An item is a few colours and surface values on the meshes a robot
//              already has, a banner pattern or a line of text: it cannot add a mesh, move a hit zone or touch a stat.
//   Earned     free, by mastery (RobotMastery.h), by a finished codex branch, by pilot rank, or granted in the
//              profile. These are decided from the person's own profile on their own PC.
//   Paid       an item of a pack is owned only while Steam reports the pack's add-on as owned by the signed-in
//              account. The profile cannot say so and neither can a host: a pack item written into a profile by
//              hand is simply not worn. There is no in-game currency, no random box and no timer.
//   Readable   the team colour stays the main colour of every robot (a paint may only tint it a little), the glow
//              of lights and canopies is never changed, and saturated colours must keep away from both team hues.
//              FRobotCosmetics::Readable checks an item; the RobotDuel.Profile.Cosmetics test runs it on all data.
//   Online     a client sends the slots it wears to the host once (ARobotPlayerController::ServerSetCosmetics); the
//              host checks every id against the data and puts the result in the robot's spawn record
//              (FRobotNetLook), so everyone draws the same robot. Bots wear nothing.
#pragma once

#include "CoreMinimal.h"
#include "RobotDuelTypes.h"
#include "RobotNet.h"

struct FRobotProfile;
class APlayerState;

/** Asks the store whether the person at this PC owns an add-on. Tests put their own in. */
struct ROBOTDUEL_API IRobotEntitlements
{
	virtual ~IRobotEntitlements() {}
	virtual bool OwnsApp(int32 SteamAppId) const = 0;
};

/** The four body colours a paint can change. Glow (lights, canopy) is not among them on purpose. */
struct ROBOTDUEL_API FRobotPaintColors
{
	FLinearColor Primary = FLinearColor::Gray, Dark = FLinearColor::Gray, Accent = FLinearColor::Gray, Tile = FLinearColor::Gray;
};

struct ROBOTDUEL_API FRobotCosmetics
{
	// ---- slots
	/** "paint" + "scout" -> "paint:scout"; banner and title have no target. Empty when the kind is unknown. */
	static FString SlotKey(const FString& Kind, const FString& Target);
	static bool SplitSlot(const FString& Slot, FString& OutKind, FString& OutTarget);

	// ---- the catalogue
	static const FCosmeticItem* Find(const FRobotDuelData& Data, const FString& Id);
	static const FCosmeticPack* FindPack(const FRobotDuelData& Data, const FString& Id);
	/** The item is of this kind and may be worn on this frame or gun (which must exist in the data). */
	static bool Fits(const FRobotDuelData& Data, const FCosmeticItem& Item, const FString& Kind, const FString& Target);
	/** Unlocked by play, from the profile alone. Always false for a pack item. */
	static bool Earned(const FRobotDuelData& Data, const FRobotProfile& Profile, const FCosmeticItem& Item, const FString& Target);
	/** Earned, or for a pack item: the store says the pack is owned. The profile is never asked about a pack item. */
	static bool Owned(const FRobotDuelData& Data, const FRobotProfile& Profile, const FCosmeticItem& Item, const FString& Target, const IRobotEntitlements& Store);
	/** How to get it, for the hangar: "Frame mastery 3", "Supporter Pack (Steam add-on)"... */
	static FString UnlockText(const FRobotDuelData& Data, const FCosmeticItem& Item);

	// ---- wearing
	/** Put an item in a slot (an empty id clears the slot). Refused, with the reason, when the item does not fit or is not owned. */
	static bool Equip(const FRobotDuelData& Data, FRobotProfile& Profile, const FString& Slot, const FString& ItemId, const IRobotEntitlements& Store, FString* OutWhy = nullptr);
	/** The slots of the profile that are really worn: known items that fit and are owned right now. */
	static TMap<FString, FString> Worn(const FRobotDuelData& Data, const FRobotProfile& Profile, const IRobotEntitlements& Store);
	/** What one robot wears out of a set of slots. Every id is checked against the data, so this is also how a
	    host cleans what a client sent. */
	static FRobotNetLook Resolve(const FRobotDuelData& Data, const TMap<FString, FString>& Slots, const FRobotLoadout& Loadout);
	/** A client's slots as the host keeps them: bounded, known ids only, and pack items dropped when Steam tells
	    the host that this player does not own the pack. */
	static TMap<FString, FString> FromClient(const FRobotDuelData& Data, const TArray<FString>& Slots, const TArray<FString>& Items, const APlayerState* Player);

	// ---- readability
	/** The team's own colours (0 blue, 1 red). */
	static FRobotPaintColors TeamColors(int32 Team);
	/** The colours a robot of this team has with this paint (null = none). */
	static FRobotPaintColors Paint(const FCosmeticRules& Rules, const FCosmeticItem* Item, int32 Team);
	/** False, with the reason, when the item would blur which team a robot is on. */
	static bool Readable(const FCosmeticRules& Rules, const FCosmeticItem& Item, FString* OutWhy = nullptr);

	// ---- this PC
	/** Steam, when it is running and signed in; otherwise nothing is owned. */
	static const IRobotEntitlements& Store();
	/** The slots the person at this PC wears. Empty in scripted review and test runs, so their pictures stay the same. */
	static TMap<FString, FString> LocalWorn(const UObject* Context);
	/** Goes up whenever the local player changes a slot, so the menu preview and an online session can follow. */
	static int32 Revision;
};
