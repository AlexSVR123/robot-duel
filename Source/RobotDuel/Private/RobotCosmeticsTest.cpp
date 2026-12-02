#include "RobotCosmetics.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotCodex.h"
#include "RobotDuelData.h"
#include "RobotMastery.h"
#include "RobotProfile.h"
#include "RobotWeaponIconArt.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

namespace
{
	/** A store that owns exactly the add-ons the test says. */
	struct FTestStore : IRobotEntitlements
	{
		TSet<int32> Apps;
		mutable int32 Asked = 0;
		virtual bool OwnsApp(int32 SteamAppId) const override { ++Asked; return SteamAppId > 0 && Apps.Contains(SteamAppId); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotCosmeticsTest, "RobotDuel.Profile.Cosmetics", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotCosmeticsTest::RunTest(const FString&)
{
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	const int32 BaseItems = D.Cosmetics.Items.Num();
	TestTrue(TEXT("the shipped pack files read"), URobotDuelDataSubsystem::LoadCosmeticPacks(D, FPaths::ProjectContentDir() / TEXT("Data/Cosmetics")) >= 1);
	const FCosmeticRules& Rules = D.Cosmetics.Rules;

	// ---- every item in the data: well formed, readable, and reachable
	const TSet<FString> Kinds = { TEXT("paint"), TEXT("finish"), TEXT("gunSkin"), TEXT("banner"), TEXT("title") };
	const TSet<FString> UnlockTypes = { TEXT("free"), TEXT("mastery"), TEXT("codex"), TEXT("rank"), TEXT("grant"), TEXT("pack") };
	const TSet<FString> Patterns = { TEXT(""), TEXT("solid"), TEXT("split"), TEXT("stripe"), TEXT("chevron"), TEXT("bars") };
	TSet<FString> Ids;
	TMap<FString, int32> FreeOfKind;
	for (const FCosmeticItem& Item : D.Cosmetics.Items)
	{
		const TCHAR* Id = *Item.Id;
		TestTrue(*FString::Printf(TEXT("%s: the id fits a profile entry and is used once"), Id), !Item.Id.IsEmpty() && Item.Id.Len() <= 64 && !Ids.Contains(Item.Id));
		Ids.Add(Item.Id);
		TestTrue(*FString::Printf(TEXT("%s: has a name and a known kind"), Id), !Item.Name.IsEmpty() && Kinds.Contains(Item.Kind));
		TestTrue(*FString::Printf(TEXT("%s: has a known way to get it"), Id), UnlockTypes.Contains(Item.Unlock.Type));
		FString Why;
		if (!FRobotCosmetics::Readable(Rules, Item, &Why)) AddError(TEXT("not readable: ") + Why);
		for (const FString& Target : Item.For)
			TestTrue(*FString::Printf(TEXT("%s: fits a real frame or gun (%s)"), Id, *Target), Item.Kind == TEXT("gunSkin") ? D.Weapons.Contains(Target) : D.Chassis.Contains(Target));
		if (Item.Kind == TEXT("banner"))
		{
			TestTrue(*FString::Printf(TEXT("%s: known banner pattern"), Id), Patterns.Contains(Item.Pattern));
			TestTrue(*FString::Printf(TEXT("%s: the emblem is a gun with an icon"), Id), Item.Emblem.IsEmpty() || RobotIconArt::Find(TCHAR_TO_ANSI(*Item.Emblem)) >= 0);
		}
		if (Item.Kind == TEXT("title")) TestTrue(*FString::Printf(TEXT("%s: a title has short text"), Id), !Item.Text.IsEmpty() && Item.Text.Len() <= 32);
		if (Item.Unlock.Type == TEXT("mastery"))
		{
			const bool bFrame = Item.Unlock.Key == TEXT("frame") || Item.Unlock.Key == TEXT("anyFrame"), bGun = Item.Unlock.Key == TEXT("gun") || Item.Unlock.Key == TEXT("anyGun");
			TestTrue(*FString::Printf(TEXT("%s: the mastery level exists"), Id), (bFrame || bGun) && Item.Unlock.Level >= 1 && Item.Unlock.Level <= FRobotMastery::MaxLevel(bGun ? D.Mastery.Gun : D.Mastery.Frame));
			// worn-on mastery only makes sense on the kind of thing it is worn on
			if (Item.Unlock.Key == TEXT("frame")) TestTrue(*FString::Printf(TEXT("%s: frame mastery unlocks a frame item"), Id), Item.Kind == TEXT("paint") || Item.Kind == TEXT("finish"));
			if (Item.Unlock.Key == TEXT("gun")) TestTrue(*FString::Printf(TEXT("%s: gun mastery unlocks a gun skin"), Id), Item.Kind == TEXT("gunSkin"));
		}
		if (Item.Unlock.Type == TEXT("codex")) TestTrue(*FString::Printf(TEXT("%s: the codex branch exists"), Id), D.Codex.Branches.ContainsByPredicate([&](const FCodexBranch& B) { return B.Id == Item.Unlock.Key; }));
		if (Item.Unlock.Type == TEXT("rank")) TestTrue(*FString::Printf(TEXT("%s: the rank exists"), Id), Item.Unlock.Level >= 0 && Item.Unlock.Level <= D.Rules.Rewards.RankThresholds.Num());
		if (Item.Unlock.Type == TEXT("free")) ++FreeOfKind.FindOrAdd(Item.Kind);
		TestTrue(*FString::Printf(TEXT("%s: an item is paid exactly when it comes from a pack"), Id), (Item.Unlock.Type == TEXT("pack")) == !Item.Pack.IsEmpty());
	}
	for (int32 I = 0; I < BaseItems; ++I) TestTrue(*FString::Printf(TEXT("%s: the main data file sells nothing"), *D.Cosmetics.Items[I].Id), D.Cosmetics.Items[I].Unlock.Type != TEXT("pack"));
	for (const FString& Kind : Kinds) TestTrue(*FString::Printf(TEXT("a free %s exists, so every slot has a choice from the start"), *Kind), FreeOfKind.FindRef(Kind) >= 1);

	// the codex's reserved reward ids are real banners now, each earned by its own branch
	for (const FCodexBranch& B : D.Codex.Branches)
	{
		const FCosmeticItem* Reward = FRobotCosmetics::Find(D, B.Reward);
		TestTrue(*FString::Printf(TEXT("codex branch %s rewards a real item earned by that branch"), *B.Id), Reward && Reward->Unlock.Type == TEXT("codex") && Reward->Unlock.Key == B.Id && Reward->Name == B.RewardName);
	}

	// ---- the Supporter Pack: a definition, a Steam add-on id slot, and no price or power anywhere in it
	const FCosmeticPack* Supporter = FRobotCosmetics::FindPack(D, TEXT("supporter"));
	if (!TestNotNull(TEXT("the Supporter Pack is defined"), Supporter)) return false;
	TestTrue(TEXT("the Supporter Pack has one item of every kind"), Supporter->Items.Num() >= 5);
	TestEqual(TEXT("the Supporter Pack is not on sale until it has a Steam add-on id"), Supporter->SteamAppId, 0);
	FString PackJson;
	FFileHelper::LoadFileToString(PackJson, *(FPaths::ProjectContentDir() / TEXT("Data/Cosmetics/supporter.json")));
	for (const TCHAR* Word : { TEXT("price"), TEXT("cost"), TEXT("credits"), TEXT("damage"), TEXT("armor"), TEXT("speed"), TEXT("hp\"") })
		TestFalse(*FString::Printf(TEXT("the pack file has no '%s'"), Word), PackJson.Contains(Word));

	// ---- slots
	FString Kind, Target;
	TestEqual(TEXT("paint slot"), FRobotCosmetics::SlotKey(TEXT("paint"), TEXT("scout")), FString(TEXT("paint:scout")));
	TestEqual(TEXT("gun slot"), FRobotCosmetics::SlotKey(TEXT("gunSkin"), TEXT("mg")), FString(TEXT("gun:mg")));
	TestEqual(TEXT("banner slot"), FRobotCosmetics::SlotKey(TEXT("banner"), TEXT("ignored")), FString(TEXT("banner")));
	TestTrue(TEXT("unknown kinds and missing targets have no slot"), FRobotCosmetics::SlotKey(TEXT("hat"), TEXT("scout")).IsEmpty() && FRobotCosmetics::SlotKey(TEXT("paint"), FString()).IsEmpty());
	TestTrue(TEXT("split finish"), FRobotCosmetics::SplitSlot(TEXT("finish:aegis"), Kind, Target) && Kind == TEXT("finish") && Target == TEXT("aegis"));
	TestTrue(TEXT("split gun"), FRobotCosmetics::SplitSlot(TEXT("gun:mg"), Kind, Target) && Kind == TEXT("gunSkin") && Target == TEXT("mg"));
	TestTrue(TEXT("split title"), FRobotCosmetics::SplitSlot(TEXT("title"), Kind, Target) && Kind == TEXT("title") && Target.IsEmpty());
	TestFalse(TEXT("a bad slot does not split"), FRobotCosmetics::SplitSlot(TEXT("stats:scout"), Kind, Target) || FRobotCosmetics::SplitSlot(TEXT("paint:"), Kind, Target) || FRobotCosmetics::SplitSlot(TEXT("paint"), Kind, Target));

	// ---- earned items: only what the profile has earned can be worn
	FTestStore Store;
	FRobotProfile P;
	FString Why;
	const FString Frame = TEXT("scout"), OtherFrame = TEXT("aegis"), Gun = TEXT("autocannon");
	TestTrue(TEXT("a free paint can be worn"), FRobotCosmetics::Equip(D, P, TEXT("paint:scout"), TEXT("paint.slate"), Store));
	TestFalse(TEXT("a mastery paint cannot be worn without the mastery"), FRobotCosmetics::Equip(D, P, TEXT("paint:scout"), TEXT("paint.veteran"), Store, &Why));
	TestTrue(TEXT("the refusal says how to get it"), Why.Contains(TEXT("Mastery")));
	TestEqual(TEXT("a refused item leaves the slot as it was"), P.Cosmetics.FindRef(TEXT("paint:scout")), FString(TEXT("paint.slate")));
	TestFalse(TEXT("a paint does not go in a finish slot"), FRobotCosmetics::Equip(D, P, TEXT("finish:scout"), TEXT("paint.slate"), Store));
	TestFalse(TEXT("a gun skin does not go on a frame"), FRobotCosmetics::Equip(D, P, TEXT("paint:scout"), TEXT("gun.gunmetal"), Store));
	TestFalse(TEXT("a frame that does not exist has no slot to fill"), FRobotCosmetics::Equip(D, P, TEXT("paint:noSuchFrame"), TEXT("paint.slate"), Store));
	TestFalse(TEXT("an unknown item is refused"), FRobotCosmetics::Equip(D, P, TEXT("paint:scout"), TEXT("paint.noSuchPaint"), Store));
	// mastery with one frame unlocks it on that frame only
	P.FrameMastery.Add(Frame, D.Mastery.Frame[2]);
	TestTrue(TEXT("mastery 3 with the frame unlocks its level 3 paint"), FRobotCosmetics::Equip(D, P, TEXT("paint:scout"), TEXT("paint.veteran"), Store));
	TestFalse(TEXT("but not on another frame"), FRobotCosmetics::Equip(D, P, TEXT("paint:aegis"), TEXT("paint.veteran"), Store));
	TestFalse(TEXT("and not the level 5 paint"), FRobotCosmetics::Equip(D, P, TEXT("paint:scout"), TEXT("paint.master"), Store));
	TestTrue(TEXT("any-frame mastery unlocks a banner"), FRobotCosmetics::Equip(D, P, TEXT("banner"), TEXT("banner.veteran"), Store));
	TestFalse(TEXT("gun mastery is separate"), FRobotCosmetics::Equip(D, P, TEXT("gun:autocannon"), TEXT("gun.blued"), Store));
	P.GunKills.Add(Gun, FMath::CeilToInt(D.Mastery.Gun[0] / D.Mastery.KillPoints));
	TestTrue(TEXT("kills alone can earn a gun skin"), FRobotCosmetics::Equip(D, P, TEXT("gun:autocannon"), TEXT("gun.blued"), Store));
	// rank
	TestFalse(TEXT("a rank title needs the rank"), FRobotCosmetics::Equip(D, P, TEXT("title"), TEXT("title.sergeant"), Store));
	P.Experience = D.Rules.Rewards.RankThresholds[4];
	TestTrue(TEXT("and is worn once it is reached"), FRobotCosmetics::Equip(D, P, TEXT("title"), TEXT("title.sergeant"), Store));
	// codex branch
	const FCodexBranch& Branch = D.Codex.Branches[0];
	TestFalse(TEXT("a codex emblem needs the whole branch"), FRobotCosmetics::Equip(D, P, TEXT("banner"), Branch.Reward, Store));
	for (int32 I = 0; I + 1 < Branch.Guns.Num(); ++I) P.Codex.Add(Branch.Guns[I]);
	TestFalse(TEXT("one gun short is not the branch"), FRobotCosmetics::Equip(D, P, TEXT("banner"), Branch.Reward, Store));
	P.Codex.Add(Branch.Guns.Last());
	TestTrue(TEXT("the finished branch gives its emblem"), FRobotCosmetics::Equip(D, P, TEXT("banner"), Branch.Reward, Store));
	// a grant
	FCosmeticItem Granted;
	Granted.Id = TEXT("paint.event"); Granted.Name = TEXT("Event paint"); Granted.Kind = TEXT("paint"); Granted.Unlock.Type = TEXT("grant");
	D.Cosmetics.Items.Add(Granted);
	TestFalse(TEXT("a granted item needs the grant"), FRobotCosmetics::Equip(D, P, TEXT("paint:aegis"), TEXT("paint.event"), Store));
	P.Unlocked.Add(TEXT("paint.event"));
	TestTrue(TEXT("and is worn once the profile lists it"), FRobotCosmetics::Equip(D, P, TEXT("paint:aegis"), TEXT("paint.event"), Store));
	// taking things off
	const int32 Revision = FRobotCosmetics::Revision;
	TestTrue(TEXT("an empty id clears a slot"), FRobotCosmetics::Equip(D, P, TEXT("paint:aegis"), FString(), Store) && !P.Cosmetics.Contains(TEXT("paint:aegis")));
	TestTrue(TEXT("a change raises the revision"), FRobotCosmetics::Revision > Revision);

	// ---- paid items: owned only when the store says so; the profile and the data file cannot grant them
	D.Cosmetics.Packs.FindByPredicate([](const FCosmeticPack& Pack) { return Pack.Id == TEXT("supporter"); })->SteamAppId = 0;
	TestFalse(TEXT("a pack that is not on sale is owned by nobody"), FRobotCosmetics::Equip(D, P, TEXT("paint:scout"), TEXT("supporter.paint"), Store, &Why));
	TestTrue(TEXT("the refusal names the pack"), Why.Contains(TEXT("Supporter Pack")));
	D.Cosmetics.Packs.FindByPredicate([](const FCosmeticPack& Pack) { return Pack.Id == TEXT("supporter"); })->SteamAppId = 987650;
	TestFalse(TEXT("a pack on sale is not owned without Steam's word"), FRobotCosmetics::Equip(D, P, TEXT("paint:scout"), TEXT("supporter.paint"), Store));
	// what a hand-edited profile would try
	FRobotProfile Edited = P;
	Edited.Cosmetics.Add(TEXT("paint:scout"), TEXT("supporter.paint"));
	Edited.Cosmetics.Add(TEXT("title"), TEXT("supporter.title"));
	Edited.Unlocked.Add(TEXT("supporter.paint"));
	Edited.Unlocked.Add(TEXT("supporter.title"));
	Edited.FrameMastery.Add(Frame, 1000000000);
	Edited.Experience = 900000000000LL;
	TMap<FString, FString> Worn = FRobotCosmetics::Worn(D, Edited, Store);
	TestTrue(TEXT("a pack item written into the profile by hand is not worn"), !Worn.Contains(TEXT("paint:scout")) && !Worn.Contains(TEXT("title")));
	TestFalse(TEXT("listing it as unlocked does not earn it"), FRobotCosmetics::Earned(D, Edited, *FRobotCosmetics::Find(D, TEXT("supporter.paint")), Frame));
	TestTrue(TEXT("the profile keeps the entry (a refund or another PC must not delete choices)"), Edited.Cosmetics.FindRef(TEXT("title")) == TEXT("supporter.title"));
	TestTrue(TEXT("earned items in the same profile are still worn"), Worn.FindRef(TEXT("gun:autocannon")) == TEXT("gun.blued"));
	// an item of the main file that claims a pack is still a paid item
	FCosmeticItem Claimed;
	Claimed.Id = TEXT("paint.claimed"); Claimed.Name = TEXT("Claimed"); Claimed.Kind = TEXT("paint"); Claimed.Unlock.Type = TEXT("pack"); Claimed.Unlock.Key = TEXT("supporter");
	D.Cosmetics.Items.Add(Claimed);
	TestFalse(TEXT("a pack-locked item is never earned"), FRobotCosmetics::Owned(D, Edited, D.Cosmetics.Items.Last(), Frame, Store));
	// Steam says yes
	Store.Apps.Add(987650);
	TestTrue(TEXT("with the add-on owned the pack paint can be worn"), FRobotCosmetics::Equip(D, P, TEXT("paint:scout"), TEXT("supporter.paint"), Store));
	TestTrue(TEXT("and the pack title"), FRobotCosmetics::Equip(D, P, TEXT("title"), TEXT("supporter.title"), Store));
	Worn = FRobotCosmetics::Worn(D, P, Store);
	TestTrue(TEXT("and both are worn"), Worn.FindRef(TEXT("paint:scout")) == TEXT("supporter.paint") && Worn.FindRef(TEXT("title")) == TEXT("supporter.title"));
	// the add-on is refunded: nothing is deleted, it just stops showing
	Store.Apps.Reset();
	Worn = FRobotCosmetics::Worn(D, P, Store);
	TestTrue(TEXT("after a refund the pack items are no longer worn"), !Worn.Contains(TEXT("paint:scout")) && !Worn.Contains(TEXT("title")) && Worn.Contains(TEXT("banner")));
	TestTrue(TEXT("the store was asked, not the profile"), Store.Asked > 0);
	// a pack file cannot hand out its own items: the loader forces every one of them to "pack"
	{
		const FString Dir = FPaths::ProjectIntermediateDir() / TEXT("CosmeticsTest-") + FGuid::NewGuid().ToString();
		FFileHelper::SaveStringToFile(TEXT("{\"id\":\"sneaky\",\"name\":\"Sneaky\",\"steamAppId\":5,\"items\":[{\"id\":\"sneaky.paint\",\"kind\":\"paint\",\"name\":\"Sneaky\",\"unlock\":{\"type\":\"free\"}},{\"id\":\"paint.slate\",\"kind\":\"paint\",\"name\":\"Copy\"}]}"), *(Dir / TEXT("sneaky.json")));
		FFileHelper::SaveStringToFile(TEXT("not json"), *(Dir / TEXT("broken.json")));
		TestEqual(TEXT("one good pack file is read, a broken one is skipped"), URobotDuelDataSubsystem::LoadCosmeticPacks(D, Dir), 1);
		const FCosmeticItem* Sneaky = FRobotCosmetics::Find(D, TEXT("sneaky.paint"));
		TestTrue(TEXT("a pack item marked free is still a paid item"), Sneaky && Sneaky->Unlock.Type == TEXT("pack") && Sneaky->Pack == TEXT("sneaky") && !FRobotCosmetics::Owned(D, P, *Sneaky, Frame, Store));
		TestTrue(TEXT("a pack cannot replace an existing item"), FRobotCosmetics::Find(D, TEXT("paint.slate"))->Pack.IsEmpty());
		IFileManager::Get().DeleteDirectory(*Dir, false, true);
	}

	// ---- what one robot wears, and what a host accepts from a client
	FRobotLoadout Lo;
	Lo.Chassis = Frame;
	Lo.Weapons.Add(TEXT("armL"), TEXT("mg"));
	Lo.Weapons.Add(TEXT("armR"), Gun);
	TMap<FString, FString> Slots;
	Slots.Add(TEXT("paint:scout"), TEXT("paint.slate"));
	Slots.Add(TEXT("finish:scout"), TEXT("finish.matte"));
	Slots.Add(TEXT("paint:aegis"), TEXT("paint.sand"));
	Slots.Add(TEXT("gun:autocannon"), TEXT("gun.gunmetal"));
	Slots.Add(TEXT("banner"), TEXT("banner.plain"));
	Slots.Add(TEXT("title"), TEXT("title.pilot"));
	FRobotNetLook Look = FRobotCosmetics::Resolve(D, Slots, Lo);
	TestTrue(TEXT("the robot wears its own frame's paint and finish"), Look.Paint == TEXT("paint.slate") && Look.Finish == TEXT("finish.matte"));
	TestTrue(TEXT("gun skins follow the weapon order"), Look.Guns.Num() == 2 && Look.Guns[0].IsEmpty() && Look.Guns[1] == TEXT("gun.gunmetal"));
	TestTrue(TEXT("banner and title"), Look.Banner == TEXT("banner.plain") && Look.Title == TEXT("title.pilot"));
	Lo.Chassis = OtherFrame;
	TestEqual(TEXT("another frame wears its own paint"), FRobotCosmetics::Resolve(D, Slots, Lo).Paint, FString(TEXT("paint.sand")));
	TestTrue(TEXT("no slots, the plain look"), FRobotCosmetics::Resolve(D, TMap<FString, FString>(), Lo).IsPlain());
	// a client that sends nonsense
	Slots.Add(TEXT("paint:scout"), TEXT("gun.gunmetal"));     // wrong kind
	Slots.Add(TEXT("finish:scout"), TEXT("finish.noSuch"));   // unknown id
	Slots.Add(TEXT("title"), TEXT("banner.plain"));           // wrong kind
	Lo.Chassis = Frame;
	Look = FRobotCosmetics::Resolve(D, Slots, Lo);
	TestTrue(TEXT("items that do not fit their slot are not worn"), Look.Paint.IsEmpty() && Look.Finish.IsEmpty() && Look.Title.IsEmpty() && Look.Banner == TEXT("banner.plain"));
	TArray<FString> SentSlots = { TEXT("paint:scout"), TEXT("stats:scout"), TEXT("paint:scout"), TEXT("gun:mg"), TEXT("title"), TEXT("banner"), FString::ChrN(200, TEXT('x')), TEXT("finish:scout") };
	TArray<FString> SentItems = { TEXT("paint.sand"), TEXT("paint.sand"), TEXT("paint.noSuch"), TEXT("paint.sand"), TEXT("title.pilot"), TEXT("sneaky.paint"), TEXT("paint.sand") };
	TMap<FString, FString> Kept = FRobotCosmetics::FromClient(D, SentSlots, SentItems, nullptr);
	TestTrue(TEXT("the host keeps only known items in slots they fit"), Kept.Num() == 2 && Kept.FindRef(TEXT("paint:scout")) == TEXT("paint.sand") && Kept.FindRef(TEXT("title")) == TEXT("title.pilot"));
	TArray<FString> Flood, FloodItems;
	for (int32 I = 0; I < 5000; ++I) { Flood.Add(TEXT("title")); FloodItems.Add(TEXT("title.pilot")); }
	TestTrue(TEXT("a flood of slots is bounded"), FRobotCosmetics::FromClient(D, Flood, FloodItems, nullptr).Num() <= 1);
	D.Cosmetics.Packs.FindByPredicate([](const FCosmeticPack& Pack) { return Pack.Id == TEXT("supporter"); })->SteamAppId = 0;
	TestTrue(TEXT("the host refuses items of a pack that is not on sale"), FRobotCosmetics::FromClient(D, { TEXT("title") }, { TEXT("supporter.title") }, nullptr).IsEmpty());

	// ---- readability: the team colour stays the team colour whatever an item asks for
	const FRobotPaintColors Blue = FRobotCosmetics::TeamColors(0), Red = FRobotCosmetics::TeamColors(1);
	TestTrue(TEXT("no paint, the team's own colours"), FRobotCosmetics::Paint(Rules, nullptr, 0).Primary.Equals(Blue.Primary) && FRobotCosmetics::Paint(Rules, nullptr, 1).Tile.Equals(Red.Tile));
	FCosmeticItem Greedy;
	Greedy.Id = TEXT("paint.greedy"); Greedy.Kind = TEXT("paint"); Greedy.Primary = TEXT("#c45a3f"); Greedy.PrimaryMix = 1.f; // "paint my blue robot red"
	const FLinearColor Tinted = FRobotCosmetics::Paint(Rules, &Greedy, 0).Primary;
	const FLinearColor Capped = FMath::Lerp(Blue.Primary, Red.Primary, Rules.MaxPrimaryMix);
	TestTrue(TEXT("a paint can tint the team colour by no more than the rule allows"), Tinted.Equals(Capped, 0.001f));
	TestTrue(TEXT("a blue robot stays nearer blue than red"), FLinearColor::Dist(Tinted, Blue.Primary) < FLinearColor::Dist(Tinted, Red.Primary));
	TestFalse(TEXT("such an item fails the readability check"), FRobotCosmetics::Readable(Rules, Greedy, &Why));
	FCosmeticItem Mimic;
	Mimic.Id = TEXT("paint.mimic"); Mimic.Kind = TEXT("paint"); Mimic.Tile = TEXT("#c45a3f"); // red plates on a blue robot
	TestFalse(TEXT("plates in the other team's colour fail the check"), FRobotCosmetics::Readable(Rules, Mimic, &Why));
	Mimic.Tile.Reset(); Mimic.Accent = TEXT("#3f80c2");
	TestFalse(TEXT("trim in a team colour fails the check"), FRobotCosmetics::Readable(Rules, Mimic, &Why));
	FCosmeticItem Mirror;
	Mirror.Id = TEXT("finish.mirror"); Mirror.Kind = TEXT("finish"); Mirror.Metallic = 1.f; Mirror.Roughness = 0.02f;
	TestFalse(TEXT("a mirror finish fails the check"), FRobotCosmetics::Readable(Rules, Mirror, &Why));
	FCosmeticItem GunRed;
	GunRed.Id = TEXT("gun.red"); GunRed.Kind = TEXT("gunSkin"); GunRed.Color = TEXT("#d65a40");
	TestFalse(TEXT("a gun in a team colour fails the check"), FRobotCosmetics::Readable(Rules, GunRed, &Why));
	// every shipped paint, on both teams
	for (const FCosmeticItem& Item : D.Cosmetics.Items)
	{
		if (Item.Kind != TEXT("paint")) continue;
		for (int32 Team = 0; Team < 2; ++Team)
		{
			const FLinearColor Own = FRobotCosmetics::TeamColors(Team).Primary, Other = FRobotCosmetics::TeamColors(1 - Team).Primary, Now = FRobotCosmetics::Paint(Rules, &Item, Team).Primary;
			TestTrue(*FString::Printf(TEXT("%s keeps team %d nearer its own colour"), *Item.Id, Team), FLinearColor::Dist(Now, Own) < FLinearColor::Dist(Now, Other) * 0.5f);
		}
	}
	return true;
}
#endif
