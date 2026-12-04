#include "RobotCosmetics.h"

#include "RobotCodex.h"
#include "RobotDuelData.h"
#include "RobotGarage.h"
#include "RobotMastery.h"
#include "RobotProfile.h"
#include "RobotRewards.h"
#include "GameFramework/PlayerState.h"

#if RD_STEAM_API
// The Steamworks SDK itself, for the one question the online subsystem does not ask: is this add-on owned?
#pragma push_macro("ARRAY_COUNT")
#undef ARRAY_COUNT
THIRD_PARTY_INCLUDES_START
#include "steam/steam_api.h"
THIRD_PARTY_INCLUDES_END
#pragma pop_macro("ARRAY_COUNT")
#endif

int32 FRobotCosmetics::Revision = 0;

namespace
{
	const TCHAR* KPaint = TEXT("paint");
	const TCHAR* KFinish = TEXT("finish");
	const TCHAR* KGunSkin = TEXT("gunSkin");
	const TCHAR* KBanner = TEXT("banner");
	const TCHAR* KTitle = TEXT("title");
	const int32 MaxSlots = 160;   // 13 frames x 2 + 63 guns + 2, with room for more of each
	const int32 MaxIdLength = 64; // the profile's own limit for an id

	FLinearColor Hex(const FString& H, const FLinearColor& Fallback) { return URobotDuelDataSubsystem::HexColor(H, Fallback); }

	float HueGap(float A, float B)
	{
		const float D = FMath::Abs(A - B);
		return FMath::Min(D, 360.f - D);
	}

	/** Steam is running and this person is signed in. Only then is the Steam library loaded, so nothing below may
	    touch it otherwise (it is delay-loaded, and a call without it would end the game). */
	bool SteamSignedIn()
	{
		return FRobotProfileStore::AccountKey() != TEXT("local");
	}

	struct FSteamStore : IRobotEntitlements
	{
		virtual bool OwnsApp(int32 SteamAppId) const override
		{
			if (SteamAppId <= 0) return false; // not on sale yet
#if RD_STEAM_API
			if (!SteamSignedIn()) return false;
			ISteamApps* Apps = SteamApps();
			return Apps && Apps->BIsDlcInstalled(AppId_t(SteamAppId));
#else
			return false;
#endif
		}
	};

	/** Host: Steam says outright that this player has no licence for the add-on. "Cannot tell" is not a no: the
	    host only gets an answer for players Steam has authenticated to it. */
	bool HostKnowsNotOwned(const APlayerState* Player, int32 SteamAppId)
	{
#if RD_STEAM_API
		if (!Player || SteamAppId <= 0 || !SteamSignedIn()) return false;
		const FUniqueNetIdRepl& NetId = Player->GetUniqueId();
		if (!NetId.IsValid() || NetId.GetType() != FName(TEXT("STEAM"))) return false;
		const FString Text = NetId->ToString();
		if (Text.IsEmpty() || Text.Len() > 20) return false;
		for (const TCHAR C : Text) if (!FChar::IsDigit(C)) return false;
		ISteamUser* User = SteamUser();
		return User && User->UserHasLicenseForApp(CSteamID(uint64(FCString::Strtoui64(*Text, nullptr, 10))), AppId_t(SteamAppId)) == k_EUserHasLicenseResultDoesNotHaveLicense;
#else
		return false;
#endif
	}
}

// ------------------------------------------------------------------ slots

FString FRobotCosmetics::SlotKey(const FString& Kind, const FString& Target)
{
	if (Kind == KBanner || Kind == KTitle) return Kind;
	if (Target.IsEmpty()) return FString();
	if (Kind == KPaint || Kind == KFinish) return Kind + TEXT(":") + Target;
	if (Kind == KGunSkin) return TEXT("gun:") + Target;
	return FString();
}

bool FRobotCosmetics::SplitSlot(const FString& Slot, FString& OutKind, FString& OutTarget)
{
	OutKind.Reset(); OutTarget.Reset();
	if (Slot == KBanner || Slot == KTitle) { OutKind = Slot; return true; }
	FString Prefix;
	if (!Slot.Split(TEXT(":"), &Prefix, &OutTarget) || OutTarget.IsEmpty()) return false;
	if (Prefix == KPaint || Prefix == KFinish) OutKind = Prefix;
	else if (Prefix == TEXT("gun")) OutKind = KGunSkin;
	return !OutKind.IsEmpty();
}

// ------------------------------------------------------------------ the catalogue

const FCosmeticItem* FRobotCosmetics::Find(const FRobotDuelData& Data, const FString& Id)
{
	if (Id.IsEmpty()) return nullptr;
	return Data.Cosmetics.Items.FindByPredicate([&](const FCosmeticItem& I) { return I.Id == Id; });
}

const FCosmeticPack* FRobotCosmetics::FindPack(const FRobotDuelData& Data, const FString& Id)
{
	return Data.Cosmetics.Packs.FindByPredicate([&](const FCosmeticPack& P) { return P.Id == Id; });
}

bool FRobotCosmetics::Fits(const FRobotDuelData& Data, const FCosmeticItem& Item, const FString& Kind, const FString& Target)
{
	if (Item.Kind != Kind) return false;
	if (Kind == KBanner || Kind == KTitle) return true;
	const bool bFrame = Kind == KPaint || Kind == KFinish;
	if (!bFrame && Kind != KGunSkin) return false;
	if (bFrame ? !Data.Chassis.Contains(Target) : !Data.Weapons.Contains(Target)) return false;
	return Item.For.IsEmpty() || Item.For.Contains(Target);
}

bool FRobotCosmetics::Earned(const FRobotDuelData& Data, const FRobotProfile& Profile, const FCosmeticItem& Item, const FString& Target)
{
	const FCosmeticUnlock& U = Item.Unlock;
	if (U.Type == TEXT("pack") || !Item.Pack.IsEmpty()) return false; // paid: only the store can say
	if (U.Type == TEXT("free")) return true;
	if (Profile.Unlocked.Contains(Item.Id)) return true; // granted outright
	const FMasteryRules& M = Data.Mastery;
	if (U.Type == TEXT("mastery"))
	{
		if (U.Key == TEXT("frame")) return FRobotMastery::FrameLevel(M, Profile, Target) >= U.Level;
		if (U.Key == TEXT("gun")) return FRobotMastery::GunLevel(M, Profile, Target) >= U.Level;
		if (U.Key == TEXT("anyFrame")) { for (const TPair<FString, FChassisDef>& C : Data.Chassis) if (FRobotMastery::FrameLevel(M, Profile, C.Key) >= U.Level) return true; return false; }
		if (U.Key == TEXT("anyGun")) { for (const TPair<FString, FWeaponDef>& W : Data.Weapons) if (FRobotMastery::GunLevel(M, Profile, W.Key) >= U.Level) return true; return false; }
		return false;
	}
	if (U.Type == TEXT("codex"))
	{
		for (const FCodexBranch& B : Data.Codex.Branches)
			if (B.Id == U.Key) return B.Guns.Num() > 0 && FRobotCodex::BranchBuilt(Profile, B) == B.Guns.Num();
		return false;
	}
	if (U.Type == TEXT("rank")) return FRobotRewards::Rank(Data.Rules.Rewards, Profile.Experience) >= U.Level;
	return false; // "grant" not in the profile, or a kind this build does not know
}

bool FRobotCosmetics::Owned(const FRobotDuelData& Data, const FRobotProfile& Profile, const FCosmeticItem& Item, const FString& Target, const IRobotEntitlements& InStore)
{
	if (Item.Unlock.Type == TEXT("pack") || !Item.Pack.IsEmpty())
	{
		const FCosmeticPack* Pack = FindPack(Data, Item.Pack.IsEmpty() ? Item.Unlock.Key : Item.Pack);
		return Pack && Pack->SteamAppId > 0 && InStore.OwnsApp(Pack->SteamAppId);
	}
	return Earned(Data, Profile, Item, Target);
}

FString FRobotCosmetics::UnlockText(const FRobotDuelData& Data, const FCosmeticItem& Item)
{
	const FCosmeticUnlock& U = Item.Unlock;
	if (U.Type == TEXT("pack") || !Item.Pack.IsEmpty())
	{
		const FCosmeticPack* Pack = FindPack(Data, Item.Pack.IsEmpty() ? U.Key : Item.Pack);
		if (!Pack) return TEXT("Steam add-on");
		return Pack->Name + (Pack->SteamAppId > 0 ? TEXT(" (Steam add-on)") : TEXT(" (not on sale yet)"));
	}
	if (U.Type == TEXT("free")) return TEXT("Free");
	if (U.Type == TEXT("mastery"))
	{
		const FString Level = FString::Printf(TEXT("%d (%s)"), U.Level, *FRobotMastery::LevelName(Data.Mastery, U.Level));
		if (U.Key == TEXT("frame")) return TEXT("Mastery ") + Level + TEXT(" with this frame");
		if (U.Key == TEXT("gun")) return TEXT("Mastery ") + Level + TEXT(" with this gun");
		if (U.Key == TEXT("anyFrame")) return TEXT("Mastery ") + Level + TEXT(" with any frame");
		return TEXT("Mastery ") + Level + TEXT(" with any gun");
	}
	if (U.Type == TEXT("codex"))
	{
		for (const FCodexBranch& B : Data.Codex.Branches) if (B.Id == U.Key) return TEXT("Codex: build every gun of the ") + B.Name;
		return TEXT("Codex branch");
	}
	if (U.Type == TEXT("rank")) return TEXT("Pilot rank: ") + FRobotRewards::RankName(Data.Rules.Rewards, U.Level);
	return TEXT("Awarded by contracts and events");
}

// ------------------------------------------------------------------ wearing

bool FRobotCosmetics::Equip(const FRobotDuelData& Data, FRobotProfile& Profile, const FString& Slot, const FString& ItemId, const IRobotEntitlements& InStore, FString* OutWhy)
{
	auto Refuse = [OutWhy](const FString& Why) { if (OutWhy) *OutWhy = Why; return false; };
	FString Kind, Target;
	if (!SplitSlot(Slot, Kind, Target)) return Refuse(TEXT("Unknown slot"));
	if (ItemId.IsEmpty())
	{
		if (Profile.Cosmetics.Remove(Slot) > 0) ++Revision;
		return true;
	}
	const FCosmeticItem* Item = Find(Data, ItemId);
	if (!Item) return Refuse(TEXT("Unknown item"));
	if (!Fits(Data, *Item, Kind, Target)) return Refuse(TEXT("Does not fit here"));
	if (!Owned(Data, Profile, *Item, Target, InStore)) return Refuse(UnlockText(Data, *Item));
	if (Profile.Cosmetics.FindRef(Slot) != ItemId) { Profile.Cosmetics.Add(Slot, ItemId); ++Revision; }
	return true;
}

TMap<FString, FString> FRobotCosmetics::Worn(const FRobotDuelData& Data, const FRobotProfile& Profile, const IRobotEntitlements& InStore)
{
	// The profile keeps whatever it holds (a newer build may know items this one does not); what is worn is decided
	// here every time, so an entry added by hand, or a pack that was refunded, simply does not show.
	TMap<FString, FString> Out;
	for (const TPair<FString, FString>& Slot : Profile.Cosmetics)
	{
		FString Kind, Target;
		const FCosmeticItem* Item = SplitSlot(Slot.Key, Kind, Target) ? Find(Data, Slot.Value) : nullptr;
		if (Item && Fits(Data, *Item, Kind, Target) && Owned(Data, Profile, *Item, Target, InStore) && Out.Num() < MaxSlots) Out.Add(Slot.Key, Slot.Value);
	}
	return Out;
}

FRobotNetLook FRobotCosmetics::Resolve(const FRobotDuelData& Data, const TMap<FString, FString>& Slots, const FRobotLoadout& Loadout)
{
	FRobotNetLook Look;
	if (Slots.IsEmpty()) return Look;
	auto Pick = [&](const TCHAR* Kind, const FString& Target) -> FString
	{
		const FString* Id = Slots.Find(SlotKey(Kind, Target));
		const FCosmeticItem* Item = Id ? Find(Data, *Id) : nullptr;
		return Item && Fits(Data, *Item, Kind, Target) ? *Id : FString();
	};
	Look.Paint = Pick(KPaint, Loadout.Chassis);
	Look.Finish = Pick(KFinish, Loadout.Chassis);
	Look.Banner = Pick(KBanner, FString());
	Look.Title = Pick(KTitle, FString());
	bool bAnyGun = false;
	for (const TPair<FString, FString>& W : Loadout.Weapons) { Look.Guns.Add(Pick(KGunSkin, W.Value)); bAnyGun |= !Look.Guns.Last().IsEmpty(); }
	if (!bAnyGun) Look.Guns.Reset(); // nothing to send
	return Look;
}

TMap<FString, FString> FRobotCosmetics::FromClient(const FRobotDuelData& Data, const TArray<FString>& Slots, const TArray<FString>& Items, const APlayerState* Player)
{
	TMap<FString, FString> Out;
	const int32 N = FMath::Min3(Slots.Num(), Items.Num(), MaxSlots);
	for (int32 I = 0; I < N; ++I)
	{
		if (Slots[I].Len() > MaxIdLength || Items[I].Len() > MaxIdLength) continue;
		FString Kind, Target;
		const FCosmeticItem* Item = SplitSlot(Slots[I], Kind, Target) ? Find(Data, Items[I]) : nullptr;
		if (!Item || !Fits(Data, *Item, Kind, Target)) continue;
		if (Item->Unlock.Type == TEXT("pack") || !Item->Pack.IsEmpty())
		{
			// A paid item: the owner's own game asked Steam before sending it. The host cannot grant it, and it
			// refuses it when the pack is not on sale or Steam tells the host this player has no licence.
			const FCosmeticPack* Pack = FindPack(Data, Item->Pack.IsEmpty() ? Item->Unlock.Key : Item->Pack);
			if (!Pack || Pack->SteamAppId <= 0 || HostKnowsNotOwned(Player, Pack->SteamAppId)) continue;
		}
		Out.Add(Slots[I], Items[I]);
	}
	return Out;
}

// ------------------------------------------------------------------ readability

FRobotPaintColors FRobotCosmetics::TeamColors(int32 Team)
{
	FRobotPaintColors C;
	const FLinearColor W = FLinearColor::White;
	if (Team == 0) { C.Primary = Hex(TEXT("#3f80c2"), W); C.Dark = Hex(TEXT("#2a333d"), W); C.Accent = Hex(TEXT("#e4e9ee"), W); C.Tile = Hex(TEXT("#a7b4bf"), W); }
	else { C.Primary = Hex(TEXT("#c45a3f"), W); C.Dark = Hex(TEXT("#3a2f2b"), W); C.Accent = Hex(TEXT("#f0e5d6"), W); C.Tile = Hex(TEXT("#b9a596"), W); }
	return C;
}

FRobotPaintColors FRobotCosmetics::Paint(const FCosmeticRules& Rules, const FCosmeticItem* Item, int32 Team)
{
	FRobotPaintColors C = TeamColors(Team);
	if (!Item || Item->Kind != KPaint) return C;
	// the team colour is only ever tinted, and never by more than the rule allows, whatever the item asks for
	const float Mix = FMath::Clamp(Item->PrimaryMix, 0.f, FMath::Clamp(Rules.MaxPrimaryMix, 0.f, 1.f));
	if (!Item->Primary.IsEmpty() && Mix > 0.f) C.Primary = FMath::Lerp(C.Primary, Hex(Item->Primary, C.Primary), Mix);
	if (!Item->Dark.IsEmpty()) C.Dark = Hex(Item->Dark, C.Dark);
	if (!Item->Accent.IsEmpty()) C.Accent = Hex(Item->Accent, C.Accent);
	if (!Item->Tile.IsEmpty()) C.Tile = Hex(Item->Tile, C.Tile);
	C.Primary.A = C.Dark.A = C.Accent.A = C.Tile.A = 1.f;
	return C;
}

bool FRobotCosmetics::Readable(const FCosmeticRules& Rules, const FCosmeticItem& Item, FString* OutWhy)
{
	auto Fail = [OutWhy, &Item](const FString& Why) { if (OutWhy) *OutWhy = Item.Id + TEXT(": ") + Why; return false; };
	const float TeamHue[2] = { TeamColors(0).Primary.LinearRGBToHSV().R, TeamColors(1).Primary.LinearRGBToHSV().R };

	// 1. a body colour may not look like either team's colour
	auto Guarded = [&](const FString& HexText, const TCHAR* Field) -> bool
	{
		if (HexText.IsEmpty()) return true;
		const FLinearColor Hsv = Hex(HexText, FLinearColor::Gray).LinearRGBToHSV();
		if (Hsv.G <= Rules.GuardSaturation || Hsv.B < 0.06f) return true; // greys, pale metals and very dark colours carry no team
		for (int32 T = 0; T < 2; ++T)
			if (HueGap(Hsv.R, TeamHue[T]) < Rules.TeamHueGuard)
				return Fail(FString::Printf(TEXT("%s %s is too close to the %s team colour"), Field, *HexText, T == 0 ? TEXT("blue") : TEXT("red")));
		return true;
	};
	if (Item.Kind == KPaint)
	{
		if (!Guarded(Item.Dark, TEXT("dark")) || !Guarded(Item.Accent, TEXT("accent")) || !Guarded(Item.Tile, TEXT("tile"))) return false;
		if (Item.PrimaryMix > Rules.MaxPrimaryMix + KINDA_SMALL_NUMBER) return Fail(TEXT("primaryMix is above cosmetics.rules.maxPrimaryMix"));
		// 2. after the tint each team must still be plainly its own colour, and not much darker
		for (int32 T = 0; T < 2; ++T)
		{
			const FLinearColor Was = TeamColors(T).Primary.LinearRGBToHSV(), Now = Paint(Rules, &Item, T).Primary.LinearRGBToHSV();
			if (HueGap(Now.R, TeamHue[T]) > Rules.TeamHueGuard * 0.5f || HueGap(Now.R, TeamHue[T]) >= HueGap(Now.R, TeamHue[1 - T]))
				return Fail(FString::Printf(TEXT("the tint moves the %s team colour too far"), T == 0 ? TEXT("blue") : TEXT("red")));
			if (Now.B < Was.B * 0.6f || Now.G < Was.G * 0.6f) return Fail(FString::Printf(TEXT("the tint washes out the %s team colour"), T == 0 ? TEXT("blue") : TEXT("red")));
		}
	}
	else if (Item.Kind == KGunSkin)
	{
		if (!Guarded(Item.Color, TEXT("color"))) return false;
	}
	else if (Item.Kind != KFinish && Item.Kind != KBanner && Item.Kind != KTitle) return Fail(TEXT("unknown kind ") + Item.Kind);
	// 3. a finish may not turn a robot into a mirror or a light: effects and damage tints must still read on it
	if (Item.Metallic > 1.f || Item.Roughness > 1.f || (Item.Roughness >= 0.f && Item.Roughness < 0.15f)) return Fail(TEXT("metallic and roughness must stay within 0..1, roughness not under 0.15"));
	if (Item.DetailAmount < 0.f || Item.DetailAmount > 0.6f) return Fail(TEXT("detailAmount must stay within 0..0.6"));
	return true;
}

// ------------------------------------------------------------------ this PC

const IRobotEntitlements& FRobotCosmetics::Store()
{
	static const FSteamStore Steam;
	return Steam;
}

TMap<FString, FString> FRobotCosmetics::LocalWorn(const UObject* Context)
{
	if (FRobotRewards::Blocked()) return TMap<FString, FString>();
	URobotDuelDataSubsystem* DataSystem = URobotDuelDataSubsystem::Get(Context);
	URobotProfileSubsystem* ProfileSystem = URobotProfileSubsystem::Get(Context);
	if (!DataSystem || !DataSystem->IsLoaded() || !ProfileSystem) return TMap<FString, FString>();
	// a garage robot in play wears its own paint, finish and gun skins (RobotGarage.h); a preset wears the pilot's
	const FString Robot = FRobotGarage::LocalRobot(Context);
	if (!Robot.IsEmpty()) return FRobotGarage::Worn(DataSystem->GetData(), ProfileSystem->Profile(), Robot, Store());
	return Worn(DataSystem->GetData(), ProfileSystem->Profile(), Store());
}
