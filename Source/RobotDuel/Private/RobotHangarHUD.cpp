// The hangar page of the main menu: mastery of every frame and gun, and the cosmetics worn on each.
//
//   Left     four tabs (frames, guns, pilot, garage) and the list of the tab: every frame or gun with its mastery
//            level. The garage tab, the person's own named robots, is drawn by RobotGarageHUD.cpp.
//   Middle   the selected frame or gun: mastery, career damage and kills, and its cosmetic slots as cards. A card
//            says whether the item is worn, can be worn, or how it is obtained. Clicking a card wears it.
//   Right    the menu's blue robot, dressed in what is worn; picking a frame or a gun puts a robot that has it on
//            show (the robot chosen for the match is put back when the page is left).
//
// Drawn in the menu's design units (RobotMenuHUD.cpp). The page only reads and writes the local player's own
// profile; nothing chosen here changes a robot's numbers.
#include "RobotDuelHUD.h"
#include "RobotLocale.h"

#include "RobotCosmetics.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotMastery.h"
#include "RobotNames.h"
#include "RobotPawn.h"
#include "RobotProfile.h"
#include "RobotRewards.h"
#include "RobotVideoSettings.h"
#include "RobotWeaponIcons.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"

namespace
{
	const FLinearColor HFill(0.03f, 0.04f, 0.05f, 0.9f);
	const FLinearColor HCard(0.045f, 0.06f, 0.075f, 0.94f);
	const FLinearColor HEdge(0.4f, 0.47f, 0.53f, 0.38f);
	const FLinearColor HInk(0.93f, 0.95f, 0.96f);
	const FLinearColor HMute(0.66f, 0.71f, 0.75f);
	const FLinearColor HDim(0.42f, 0.46f, 0.5f);
	const FLinearColor HAccent(0.9f, 0.68f, 0.14f);
	const FLinearColor HGreen(0.37f, 0.9f, 0.58f);
	/** Mastery levels 0..5: grey, then cool to warm. */
	const FLinearColor LevelColors[] = { FLinearColor(0.42f, 0.46f, 0.5f), FLinearColor(0.55f, 0.75f, 0.85f), FLinearColor(0.32f, 0.78f, 0.95f), FLinearColor(0.45f, 0.85f, 0.55f), FLinearColor(0.68f, 0.62f, 1.f), FLinearColor(1.f, 0.77f, 0.28f) };

	enum { TabFrames, TabGuns, TabPilot, TabGarage, TabCount };
	/** Arg of "menu_hangar_equip" that empties a slot of this kind. */
	const TCHAR* ClearKinds[] = { TEXT("paint"), TEXT("finish"), TEXT("gunSkin"), TEXT("banner"), TEXT("title") };

	float HangarFont(float Px) { return Px * FMath::Clamp(FRobotVideo::Get().HudTextScale, .8f, 1.4f); }
	FLinearColor LevelColor(int32 Level) { return LevelColors[FMath::Clamp(Level, 0, int32(UE_ARRAY_COUNT(LevelColors)) - 1)]; }
	FLinearColor HexOr(const FString& H, const FLinearColor& Fallback) { return URobotDuelDataSubsystem::HexColor(H, Fallback); }
	FString Num(int64 N) { return FText::AsNumber(N).ToString(); }

	const FRobotProfile& ShownProfile(const UObject* Context)
	{
		static const FRobotProfile Empty;
		URobotProfileSubsystem* System = URobotProfileSubsystem::Get(Context);
		return System ? System->Profile() : Empty;
	}

	/** The first preset robot built on this frame, or carrying this gun. */
	int32 PresetWith(const FRobotDuelData& D, const FString& Frame, const FString& Gun)
	{
		for (int32 I = 0; I < D.Presets.Num(); ++I)
		{
			const FRobotLoadout& Lo = D.Presets[I].Loadout;
			if (!Frame.IsEmpty() && Lo.Chassis == Frame) return I;
			if (!Gun.IsEmpty()) for (const TPair<FString, FString>& W : Lo.Weapons) if (W.Value == Gun) return I;
		}
		return INDEX_NONE;
	}
}

void ARobotDuelHUD::DrawBanner(const FCosmeticItem* Banner, float X, float Y, float W, float H, float Alpha)
{
	if (!Banner || Banner->Kind != TEXT("banner") || W <= 0.f || H <= 0.f) return;
	FLinearColor A = HexOr(Banner->Color, FLinearColor(0.16f, 0.2f, 0.24f)), B = HexOr(Banner->Color2, FLinearColor(0.6f, 0.65f, 0.7f));
	A.A = Alpha; B.A = Alpha;
	DrawRect(A, X, Y, W, H);
	const FString& P = Banner->Pattern;
	const float U = FMath::Max(1.f, H / 10.f);
	if (P == TEXT("split")) { FLinearColor Soft = B; Soft.A = Alpha * 0.28f; DrawRect(Soft, X + W * 0.62f, Y, W * 0.38f, H); DrawRect(B, X + W * 0.62f, Y, U, H); }
	else if (P == TEXT("stripe")) { for (int32 I = 0; I < 3; ++I) DrawRect(B, X + W - (I * 3.f + 4.f) * U, Y, U * 1.4f, H); }
	else if (P == TEXT("bars")) { DrawRect(B, X, Y, W, U * 1.4f); DrawRect(B, X, Y + H - U * 1.4f, W, U * 1.4f); }
	else if (P == TEXT("chevron"))
	{
		for (int32 I = 0; I < 2; ++I)
		{
			const float Cx = X + W - (I * 3.5f + 4.f) * U - H * 0.25f;
			DrawLine(Cx, Y + U, Cx + H * 0.25f, Y + H * 0.5f, B, U * 1.2f);
			DrawLine(Cx + H * 0.25f, Y + H * 0.5f, Cx, Y + H - U, B, U * 1.2f);
		}
	}
	else DrawRect(B, X, Y + H - U, W, U); // solid: a thin line of the second colour
	if (!Banner->Emblem.IsEmpty())
	{
		const float Size = H - 2.f * U;
		FRobotWeaponIcons::Draw(Canvas, Banner->Emblem, X + W * 0.62f - Size - 2.f * U, Y + U, Size, FLinearColor(1.f, 1.f, 1.f, Alpha));
	}
}

const FCosmeticItem* ARobotDuelHUD::RobotBanner(const ARobotPawn& R) const
{
	return R.Look().Banner.IsEmpty() ? nullptr : FRobotCosmetics::Find(URobotDuelDataSubsystem::D(this), R.Look().Banner);
}

FString ARobotDuelHUD::RobotTitle(const ARobotPawn& R) const
{
	const FCosmeticItem* Title = R.Look().Title.IsEmpty() ? nullptr : FRobotCosmetics::Find(URobotDuelDataSubsystem::D(this), R.Look().Title);
	return Title && Title->Kind == TEXT("title") ? Title->Text.Left(32) : FString();
}

FString ARobotDuelHUD::RobotPlate(const ARobotPawn& R) const
{
	// the pilot (or the game's robot label), then a garage robot's own name as typed, then the pilot's title
	FString Line = RobotNames::Shown(R);
	const FString Robot = R.Look().Robot.Left(64);
	if (!Robot.IsEmpty()) Line += TEXT("  |  ") + Robot;
	const FString Title = RobotTitle(R);
	if (!Title.IsEmpty()) Line += TEXT("  |  ") + FRobotLocale::Tr(Title);
	return Line;
}

float ARobotDuelHUD::DrawMarks(int32 Marks, float X, float Y, float H, const FLinearColor& Col)
{
	// tally strokes, every fifth one across the four before it
	const int32 N = FMath::Clamp(Marks, 0, 64);
	const float Step = FMath::Max(1.f, H * 0.42f), Thick = FMath::Max(1.f, H * 0.14f);
	float Cx = X;
	for (int32 I = 0; I < N; ++I)
	{
		if (I % 5 == 4) { DrawLine(Cx - Step * 4.4f, Y + H * 0.75f, Cx - Step * 0.4f, Y + H * 0.25f, Col, Thick); Cx += Step * 0.6f; continue; }
		DrawRect(Col, Cx, Y, Thick, H);
		Cx += Step;
	}
	return Cx - X;
}

void ARobotDuelHUD::DrawMenuHangar(ARobotDuelGameMode* G)
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FMasteryRules& Rules = D.Mastery;
	const FRobotProfile& Profile = ShownProfile(this);
	const IRobotEntitlements& Store = FRobotCosmetics::Store();
	MenuBackdrop(1.f);
	MenuHeader(TEXT("HANGAR"), TEXT("Mastery and looks. Nothing here changes a robot's numbers: every pilot fights with the same gear."));

	// ---- selection
	TArray<FString> Frames;
	D.Chassis.GetKeys(Frames);
	if (!D.Chassis.Contains(HangarFrame)) HangarFrame = Frames.Num() ? Frames[0] : FString();
	if (!D.Weapons.Contains(HangarGun)) HangarGun = FRobotWeaponIcons::Count() ? FRobotWeaponIcons::Id(0) : FString();

	// ---- tabs
	const float L = 64.f, Top = 150.f, LW = 430.f, Bottom = MDH - 36.f;
	{
		const TCHAR* Names[] = { TEXT("FRAMES"), TEXT("GUNS"), TEXT("PILOT"), TEXT("GARAGE") };
		const float Tw = (LW - 8.f * (TabCount - 1)) / TabCount;
		for (int32 I = 0; I < TabCount; ++I) MenuButton(L + I * (Tw + 8.f), 104.f, Tw, 38.f, Names[I], TEXT("menu_hangar_tab"), I, HangarTab == I ? 1 : 0, false, true, 16.f);
	}
	if (HangarTab == TabGarage) { DrawMenuGarage(G); return; } // the person's own robots (RobotGarageHUD.cpp)
	MenuPanel(L, Top, LW, Bottom - Top, HFill, HEdge);

	auto LevelBar = [&](float X, float Y, float W, const TArray<int32>& Steps, int64 Points, int32 Level)
	{
		int64 From = 0, To = 0;
		const bool bNext = FRobotMastery::LevelSpan(Steps, Level, From, To);
		MenuRect(FLinearColor(1.f, 1.f, 1.f, 0.09f), X, Y, W, 5.f);
		MenuRect(LevelColor(Level), X, Y, W * (bNext ? FMath::Clamp(float(double(Points - From) / double(FMath::Max<int64>(1, To - From))), 0.f, 1.f) : 1.f), 5.f);
	};

	FString HotName; float HotX = 0.f, HotY = 0.f;
	// Widths use ARobotDuelHUD::MenuMeasure, the same scale MenuText draws with.
	if (HangarTab == TabFrames)
	{
		const float RowH = FMath::Clamp((Bottom - Top - 16.f) / FMath::Max(1, Frames.Num()), 40.f, 62.f);
		for (int32 I = 0; I < Frames.Num(); ++I)
		{
			const FChassisDef& C = D.Chassis.FindChecked(Frames[I]);
			const float Y = Top + 8.f + I * RowH, X = L + 8.f, W = LW - 16.f, H = RowH - 5.f;
			const bool bSel = Frames[I] == HangarFrame, bHot = MenuHot(X, Y, W, H);
			const int32 Level = FRobotMastery::FrameLevel(Rules, Profile, Frames[I]);
			MenuPanel(X, Y, W, H, bSel ? FLinearColor(0.1f, 0.14f, 0.18f, 0.96f) : bHot ? FLinearColor(0.09f, 0.11f, 0.14f, 0.96f) : HCard, bSel ? FLinearColor(HAccent.R, HAccent.G, HAccent.B, 0.95f) : HEdge);
			MenuRect(LevelColor(Level), X, Y, 5.f, H);
			const FRobotDisplay LevelLine = Level > 0 ? FRobotLocale::Format(TEXT("%d  %s"), Level, *FRobotLocale::Tr(FRobotMastery::LevelName(Rules, Level))) : FRobotDisplay(TEXT("-"));
			const float LevelW = FMath::Clamp(MenuMeasure(LevelLine, 15.f) + 8.f, 36.f, W * 0.48f);
			MenuText(C.Name, X + 16.f, Y + 5.f, bSel ? HInk : FLinearColor(0.8f, 0.84f, 0.87f), 18.f, 0, FMath::Max(48.f, W - 28.f - LevelW));
			MenuText(LevelLine, X + W - 12.f, Y + 6.f, LevelColor(Level), 15.f, 2, LevelW);
			LevelBar(X + 16.f, Y + H - 10.f, W - 28.f, Rules.Frame, FRobotMastery::FramePoints(Rules, Profile, Frames[I]), Level);
			MenuHit(X, Y, W, H, TEXT("menu_hangar_sel"), I);
		}
	}
	else if (HangarTab == TabGuns)
	{
		const int32 PerRow = 7, Count = FRobotWeaponIcons::Count();
		const float Gap = 6.f, Tile = FMath::Min((LW - 16.f - Gap * (PerRow - 1)) / PerRow, (Bottom - Top - 16.f) / FMath::Max(1, (Count + PerRow - 1) / PerRow) - Gap);
		for (int32 I = 0; I < Count; ++I)
		{
			const FString Id = FRobotWeaponIcons::Id(I);
			const FWeaponDef* W = D.Weapons.Find(Id);
			if (!W) continue;
			const float X = L + 8.f + (I % PerRow) * (Tile + Gap), Y = Top + 8.f + (I / PerRow) * (Tile + Gap);
			const bool bSel = Id == HangarGun, bHot = MenuHot(X, Y, Tile, Tile);
			const int32 Level = FRobotMastery::GunLevel(Rules, Profile, Id);
			MenuPanel(X, Y, Tile, Tile, bSel ? FLinearColor(0.1f, 0.14f, 0.18f, 0.96f) : bHot ? FLinearColor(0.09f, 0.11f, 0.14f, 0.96f) : HCard,
				bSel ? FLinearColor(HAccent.R, HAccent.G, HAccent.B, 0.95f) : bHot ? FLinearColor(1.f, 1.f, 1.f, 0.6f) : HEdge);
			FRobotWeaponIcons::Draw(Canvas, Id, (X + 4.f) * MU, (Y + 3.f) * MU, (Tile - 8.f) * MU);
			// one pip per level reached
			const int32 Max = FMath::Max(1, FRobotMastery::MaxLevel(Rules.Gun));
			const float Pw = (Tile - 8.f) / Max;
			for (int32 P = 0; P < Max; ++P) MenuRect(P < Level ? LevelColor(Level) : FLinearColor(1.f, 1.f, 1.f, 0.1f), X + 4.f + P * Pw, Y + Tile - 6.f, Pw - 1.5f, 3.f);
			MenuHit(X, Y, Tile, Tile, TEXT("menu_hangar_sel"), I);
			if (bHot) { HotName = W->Name; HotX = X + Tile * 0.5f; HotY = Y - 26.f; }
		}
	}
	else
	{
		// the pilot: rank, and the sum of everything mastered
		const FRewardRules& Rewards = D.Rules.Rewards;
		const int32 Rank = FRobotRewards::Rank(Rewards, Profile.Experience);
		int32 FrameLevels = 0, GunLevels = 0, FrameTop = 0, GunTop = 0;
		int64 Damage = 0, Kills = 0;
		for (const FString& F : Frames) { const int32 Lv = FRobotMastery::FrameLevel(Rules, Profile, F); FrameLevels += Lv; FrameTop += Lv >= FRobotMastery::MaxLevel(Rules.Frame) && Lv > 0 ? 1 : 0; Damage += Profile.FrameMastery.FindRef(F); Kills += Profile.FrameKills.FindRef(F); }
		for (const TPair<FString, FWeaponDef>& W : D.Weapons) { const int32 Lv = FRobotMastery::GunLevel(Rules, Profile, W.Key); GunLevels += Lv; GunTop += Lv >= FRobotMastery::MaxLevel(Rules.Gun) && Lv > 0 ? 1 : 0; }
		float Y = Top + 18.f;
		MenuText(TEXT("PILOT"), L + 20.f, Y, HMute, 15.f); Y += HangarFont(15.f) * 1.6f;
		MenuText(FRobotRewards::RankName(Rewards, Rank), L + 20.f, Y, HInk, 30.f, 0, LW - 40.f); Y += HangarFont(30.f) * 1.3f;
		MenuText(FRobotLocale::Format(TEXT("%s XP"), *Num(Profile.Experience)), L + 20.f, Y, HAccent, 18.f, 0, LW - 40.f); Y += HangarFont(18.f) * 2.f;
		const FString Lines[] = {
			FRobotLocale::Source(TEXT("Frame mastery levels   %d / %d"), FrameLevels, Frames.Num() * FRobotMastery::MaxLevel(Rules.Frame)),
			FRobotLocale::Source(TEXT("Frames mastered   %d / %d"), FrameTop, Frames.Num()),
			FRobotLocale::Source(TEXT("Gun mastery levels   %d / %d"), GunLevels, D.Weapons.Num() * FRobotMastery::MaxLevel(Rules.Gun)),
			FRobotLocale::Source(TEXT("Guns mastered   %d / %d"), GunTop, D.Weapons.Num()),
			FRobotLocale::Source(TEXT("Career damage   %s"), *Num(Damage)),
			FRobotLocale::Source(TEXT("Career kills   %s"), *Num(Kills)) };
		for (const FString& Line : Lines) { MenuText(Line, L + 20.f, Y, HMute, 17.f, 0, LW - 40.f); Y += HangarFont(17.f) * 1.55f; }
		Y += 14.f;
		Y = MenuWrap(TEXT("Your banner and title are shown to the other pilots in a match, beside your robot's name."), L + 20.f, Y, LW - 40.f, HDim, 15.f, 19.f);
	}

	// ---- the selected frame, gun or pilot
	const float MX = L + LW + 18.f, MW = 660.f, MY = 104.f;
	MenuPanel(MX, MY, MW, Bottom - MY, HFill, HEdge);
	float Y = MY + 16.f;
	const float Pad = 20.f, Inner = MW - Pad * 2.f;
	FString Target; // the frame or gun the cards below are for
	if (HangarTab != TabPilot)
	{
		const bool bGun = HangarTab == TabGuns;
		Target = bGun ? HangarGun : HangarFrame;
		const FWeaponDef* Gun = bGun ? D.Weapons.Find(Target) : nullptr;
		const FChassisDef* Frame = bGun ? nullptr : D.Chassis.Find(Target);
		const TArray<int32>& Steps = bGun ? Rules.Gun : Rules.Frame;
		const int64 Points = bGun ? FRobotMastery::GunPoints(Rules, Profile, Target) : FRobotMastery::FramePoints(Rules, Profile, Target);
		const int32 Level = FRobotMastery::Level(Steps, Points), Max = FRobotMastery::MaxLevel(Steps);
		const float IconW = bGun ? 84.f : 0.f;
		if (bGun)
		{
			MenuPanel(MX + Pad, Y, 76.f, 76.f, HCard, HEdge);
			FRobotWeaponIcons::Draw(Canvas, Target, (MX + Pad + 4.f) * MU, (Y + 4.f) * MU, 68.f * MU);
		}
		MenuRect(LevelColor(Level), MX, MY, MW, 4.f);
		MenuText(Gun ? Gun->Name : Frame ? Frame->Name : Target, MX + Pad + IconW, Y, HInk, 28.f, 0, Inner - IconW);
		float Ty = Y + HangarFont(28.f) * 1.25f;
		const FString MasteryName = FRobotLocale::IsRussian() ? FRobotLocale::Tr(FRobotMastery::LevelName(Rules, Level)) : FRobotMastery::LevelName(Rules, Level).ToUpper();
		MenuText(Level > 0 ? FRobotLocale::Format(TEXT("MASTERY %d / %d   %s"), Level, Max, *MasteryName) : FRobotLocale::Format(TEXT("MASTERY 0 / %d"), Max), MX + Pad + IconW, Ty, LevelColor(Level), 17.f, 0, Inner - IconW);
		Ty += HangarFont(17.f) * 1.5f;
		int64 From = 0, To = 0;
		const bool bNext = FRobotMastery::LevelSpan(Steps, Level, From, To);
		MenuText(FRobotLocale::Format(TEXT("%s damage   |   %s kills   |   %s"), *Num(bGun ? Profile.GunMastery.FindRef(Target) : Profile.FrameMastery.FindRef(Target)), *Num(bGun ? Profile.GunKills.FindRef(Target) : Profile.FrameKills.FindRef(Target)),
			bNext ? *FRobotLocale::Format(TEXT("%s / %s points to level %d"), *Num(Points), *Num(To), Level + 1).Text : *FRobotLocale::Tr(TEXT("top level"))), MX + Pad + IconW, Ty, HMute, 15.f, 0, Inner - IconW);
		Y = FMath::Max(Ty + HangarFont(15.f) * 1.6f, Y + (bGun ? 84.f : 0.f));
		LevelBar(MX + Pad, Y, Inner, Steps, Points, Level);
		Y += 18.f;
	}
	else
	{
		MenuRect(HAccent, MX, MY, MW, 4.f);
		MenuText(TEXT("NAME PLATE"), MX + Pad, Y, HInk, 24.f, 0, 200.f);
		// how other pilots see it
		const FCosmeticItem* Banner = FRobotCosmetics::Find(D, Profile.Cosmetics.FindRef(TEXT("banner")));
		const FCosmeticItem* Title = FRobotCosmetics::Find(D, Profile.Cosmetics.FindRef(TEXT("title")));
		if (Banner && !FRobotCosmetics::Owned(D, Profile, *Banner, FString(), Store)) Banner = nullptr;
		if (Title && !FRobotCosmetics::Owned(D, Profile, *Title, FString(), Store)) Title = nullptr;
		const float Px = MX + Pad + 220.f, Pw = Inner - 220.f, Ph = 34.f;
		MenuPanel(Px, Y, Pw, Ph, FLinearColor(0.025f, 0.035f, 0.045f, 0.95f), HEdge);
		DrawBanner(Banner, Px * MU, Y * MU, Pw * MU, Ph * MU, 0.9f);
		MenuText(Title ? FRobotLocale::Format(TEXT("You  |  %s"), *FRobotLocale::Tr(Title->Text)) : FRobotDisplay(TEXT("You")), Px + 10.f, Y + (Ph - HangarFont(18.f) * 1.12f) * 0.5f, HInk, 18.f, 0, Pw * 0.56f);
		Y += Ph + 16.f;
	}

	// ---- the slots, as cards
	const float Gap = 10.f, Cw = (Inner - Gap * 2.f) / 3.f, Ch = HangarTab == TabPilot ? 78.f : 70.f;
	auto Section = [&](const TCHAR* Heading, const TCHAR* Kind, const FString& SlotTarget)
	{
		const FString Slot = FRobotCosmetics::SlotKey(Kind, SlotTarget);
		const FString WornId = Profile.Cosmetics.FindRef(Slot);
		const FCosmeticItem* WornItem = FRobotCosmetics::Find(D, WornId);
		const bool bWornOk = WornItem && FRobotCosmetics::Fits(D, *WornItem, Kind, SlotTarget) && FRobotCosmetics::Owned(D, Profile, *WornItem, SlotTarget, Store);
		MenuText(Heading, MX + Pad, Y, HMute, 15.f);
		Y += HangarFont(15.f) * 1.5f;
		int32 Col = 0;
		auto Card = [&](const FCosmeticItem* Item, int32 Arg)
		{
			const float X = MX + Pad + Col * (Cw + Gap);
			const bool bWorn = Item ? bWornOk && WornItem == Item : !bWornOk;
			const bool bOwned = !Item || FRobotCosmetics::Owned(D, Profile, *Item, SlotTarget, Store);
			const bool bHot = MenuHot(X, Y, Cw, Ch);
			MenuPanel(X, Y, Cw, Ch, bHot && bOwned ? FLinearColor(0.09f, 0.11f, 0.14f, 0.96f) : HCard, bWorn ? FLinearColor(HGreen.R, HGreen.G, HGreen.B, 0.85f) : bHot && bOwned ? FLinearColor(1.f, 1.f, 1.f, 0.6f) : HEdge);
			if (bWorn) MenuRect(HGreen, X, Y, 4.f, Ch);
			// a picture of the item
			const float Sx = X + 12.f, Sy = Y + 9.f, Sh = 20.f;
			const float Dim = bOwned ? 1.f : 0.45f;
			if (!Item) MenuPanel(Sx, Sy, 64.f, Sh, FLinearColor(0.f, 0.f, 0.f, 0.f), HDim);
			else if (Item->Kind == TEXT("paint"))
			{
				const FRobotPaintColors P = FRobotCosmetics::Paint(D.Cosmetics.Rules, Item, 0);
				const FLinearColor Sw[] = { P.Primary, P.Dark, P.Accent, P.Tile };
				for (int32 I = 0; I < 4; ++I) { FLinearColor C = Sw[I] * Dim; C.A = 1.f; MenuRect(C, Sx + I * 17.f, Sy, 15.f, Sh); }
			}
			else if (Item->Kind == TEXT("banner")) DrawBanner(Item, Sx * MU, Sy * MU, (Cw - 24.f) * MU, Sh * MU, Dim);
			else if (Item->Kind == TEXT("title")) MenuText(Item->Text, Sx, Sy + 1.f, bOwned ? HAccent : HMute, 19.f, 0, Cw - 24.f);
			else
			{
				// a finish or gun skin: its colour (or bare steel), brighter the more metallic, with a glint for a smooth surface
				FLinearColor C = HexOr(Item->Color, FLinearColor(0.35f, 0.4f, 0.45f)) * Dim; C.A = 1.f;
				MenuRect(C, Sx, Sy, 64.f, Sh);
				const float Shine = FMath::Clamp(Item->Metallic, 0.f, 1.f) * (1.f - FMath::Clamp(Item->Roughness, 0.f, 1.f));
				MenuRect(FLinearColor(1.f, 1.f, 1.f, 0.55f * Shine * Dim), Sx + 40.f, Sy, 8.f, Sh);
				MenuRect(FLinearColor(1.f, 1.f, 1.f, 0.25f * Shine * Dim), Sx + 50.f, Sy, 4.f, Sh);
			}
			// a banner fills the card's width, so its name goes underneath; a title is its own picture
			const bool bBanner = Item && Item->Kind == TEXT("banner"), bTitle = Item && Item->Kind == TEXT("title");
			const float Ny = bBanner ? Sy + Sh + 2.f : Sy - 2.f, Nx = bBanner ? Sx : Sx + 76.f, Nw = X + Cw - 8.f - Nx;
			if (!bTitle) MenuText(Item ? Item->Name : FString(TEXT("None")), Nx, Ny, bOwned ? HInk : HMute, bBanner ? 15.f : 16.f, 0, Nw);
			const FString State = bWorn ? FString(TEXT("WORN")) : bOwned ? FString(TEXT("Click to wear")) : FRobotCosmetics::UnlockText(D, *Item);
			MenuText(State, Sx, Y + Ch - HangarFont(13.f) * 1.25f - 5.f, bWorn ? HGreen : bOwned ? HMute : HDim, 13.f, 0, Cw - 22.f);
			MenuHit(X, Y, Cw, Ch, TEXT("menu_hangar_equip"), Arg);
			if (bHot && MenuMeasure(State, 13.f) > Cw - 22.f) { HotName = State; HotX = X + Cw * 0.5f; HotY = Y - 26.f; }
			if (bHot && Item && !Item->Desc.IsEmpty()) { HotName = Item->Desc; HotX = X + Cw * 0.5f; HotY = Y - 26.f; }
			if (++Col == 3) { Col = 0; Y += Ch + Gap; }
		};
		int32 Clear = 0;
		for (int32 I = 0; I < int32(UE_ARRAY_COUNT(ClearKinds)); ++I) if (FString(ClearKinds[I]) == Kind) Clear = -1 - I;
		Card(nullptr, Clear);
		for (int32 I = 0; I < D.Cosmetics.Items.Num(); ++I)
			if (FRobotCosmetics::Fits(D, D.Cosmetics.Items[I], Kind, SlotTarget)) Card(&D.Cosmetics.Items[I], I);
		if (Col) Y += Ch + Gap;
		Y += 6.f;
	};
	if (HangarTab == TabFrames) { Section(TEXT("PAINT"), TEXT("paint"), Target); Section(TEXT("FINISH"), TEXT("finish"), Target); }
	else if (HangarTab == TabGuns) Section(TEXT("SKIN"), TEXT("gunSkin"), Target);
	else { Section(TEXT("BANNER"), TEXT("banner"), FString()); Section(TEXT("TITLE"), TEXT("title"), FString()); }

	if (GetWorld()->GetRealTimeSeconds() - HangarNoteAt < 4. && !HangarNote.IsEmpty())
	{
		const FRobotDisplay Note = FRobotLocale::Format(TEXT("Not yours yet: %s"), *FRobotLocale::Tr(HangarNote));
		if (MenuMeasure(Note, 16.f) <= Inner)
			MenuText(Note, MX + MW * 0.5f, Bottom - HangarFont(16.f) * 1.4f - 8.f, HAccent, 16.f, 1, Inner);
		else
		{
			const TArray<FString> Rows = MenuWrapLines(FRobotLocale::Shown(Note), 16.f, Inner);
			const int32 N = FMath::Min(2, Rows.Num());
			float Ny = Bottom - HangarFont(16.f) * 1.35f * FMath::Max(1, N) - 8.f;
			for (int32 I = 0; I < N; ++I) { MenuText(FRobotDisplay::Ready(Rows[I]), MX + MW * 0.5f, Ny, HAccent, 16.f, 1, Inner); Ny += HangarFont(16.f) * 1.35f; }
		}
	}

	// ---- the robot on show wears it
	const float RX = MX + MW + 18.f, RW = MDW - 64.f - RX;
	if (RW > 160.f && HangarTab != TabPilot)
	{
		const ARobotPawn* Show = nullptr;
		for (const ARobotPawn* R : G->Robots) if (R && R->Team == 0) { Show = R; break; }
		bool bShows = Show && (HangarTab == TabFrames ? Show->Loadout.Chassis == HangarFrame : false);
		if (Show && HangarTab == TabGuns) for (const TPair<FString, FString>& W : Show->Loadout.Weapons) bShows |= W.Value == HangarGun;
		const FString Note = G->IsWatchMode() ? TEXT("The robot on show is not dressed while Spectate is chosen in the match setup.")
			: bShows ? TEXT("The robot on show wears what you pick.")
			: HangarTab == TabFrames ? TEXT("No preset robot is built on this frame, so the robot on show cannot preview it.")
			: TEXT("No preset robot carries this gun, so the robot on show cannot preview it. Fused guns are built in a match.");
		MenuWrap(Note, RX, 110.f, RW, bShows ? HMute : HDim, 15.f, 19.f);
	}
	if (!HotName.IsEmpty())
	{
		const float Px = 15.f;
		const FString Tip = FRobotLocale::Tr(HotName);
		const float MaxInner = FMath::Min(480.f, MDW - 24.f);
		TArray<FString> Rows = MenuWrapLines(Tip, Px, MaxInner);
		if (Rows.Num() > 3) Rows.SetNum(3);
		if (Rows.Num() == 0) Rows.Add(Tip);
		float Widest = 48.f;
		for (const FString& Row : Rows) Widest = FMath::Max(Widest, MenuMeasure(FRobotDisplay::Ready(Row), Px));
		const float Wd = FMath::Clamp(Widest + 16.f, 120.f, FMath::Min(520.f, MDW - 16.f));
		const float Hd = HangarFont(Px) * 1.35f * Rows.Num() + 8.f;
		const float X = FMath::Clamp(HotX - Wd * 0.5f, 8.f, MDW - Wd - 8.f);
		const float TipY = FMath::Clamp(HotY - (Hd - HangarFont(Px) * 1.5f), 8.f, MDH - Hd - 8.f);
		MenuPanel(X, TipY, Wd, Hd, FLinearColor(0.02f, 0.03f, 0.04f, 0.97f), FLinearColor(1.f, 1.f, 1.f, 0.5f));
		for (int32 I = 0; I < Rows.Num(); ++I) MenuText(FRobotDisplay::Ready(Rows[I]), X + 8.f, TipY + 4.f + I * HangarFont(Px) * 1.35f, HInk, Px, 0, Wd - 12.f);
	}
	G->MenuShowTeam = 0;
	G->MenuCamShift = 0.31f;
}

void ARobotDuelHUD::HangarShow(ARobotDuelGameMode* G)
{
	if (!G || G->bClientPresentation || G->State != ERobotMatchState::Menu) return;
	if (HangarTab == TabGarage) { GarageShow(G); return; }
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const int32 Preset = HangarTab == TabFrames ? PresetWith(D, HangarFrame, FString()) : HangarTab == TabGuns ? PresetWith(D, FString(), HangarGun) : INDEX_NONE;
	// these tabs dress the presets, so a preset goes on show, not a garage robot in its own look
	if (Preset == INDEX_NONE || (Preset == G->ShownA && !G->PlayerGaragePick())) return;
	if (HangarSavedPreset == MIN_int32) { HangarSavedPreset = G->PlayerPreset; HangarSavedGarage = G->PlayerGarage; } // put back when the page is left
	G->PickPlayerRobot(Preset);
}

void ARobotDuelHUD::HangarLeave(ARobotDuelGameMode* G)
{
	GarageTypingEnd();
	if (HangarSavedPreset == MIN_int32) return;
	const int32 Saved = HangarSavedPreset;
	const FString SavedGarage = HangarSavedGarage;
	HangarSavedPreset = MIN_int32;
	HangarSavedGarage.Reset();
	if (G && !G->bClientPresentation && G->State == ERobotMatchState::Menu) G->PickPlayerRobot(Saved, SavedGarage);
}

void ARobotDuelHUD::HangarAction(FName Action, int32 Arg)
{
	ARobotDuelGameMode* G = ARobotDuelGameMode::View(this);
	URobotDuelDataSubsystem* DataSystem = URobotDuelDataSubsystem::Get(this);
	if (!G || !DataSystem || !DataSystem->IsLoaded()) return;
	const FRobotDuelData& D = DataSystem->GetData();
	if (Action.ToString().StartsWith(TEXT("menu_hangar_garage"))) { GarageAction(Action, Arg); return; }
	GarageTypingEnd(); // any other click closes the name box without saving
	if (Action == TEXT("menu_hangar_tab")) { HangarTab = FMath::Clamp(Arg, 0, TabCount - 1); HangarShow(G); return; }
	if (Action == TEXT("menu_hangar_sel"))
	{
		if (HangarTab == TabFrames) { TArray<FString> Frames; D.Chassis.GetKeys(Frames); if (Frames.IsValidIndex(Arg)) HangarFrame = Frames[Arg]; }
		else if (HangarTab == TabGuns) HangarGun = FRobotWeaponIcons::Id(Arg);
		HangarShow(G);
		return;
	}
	if (Action != TEXT("menu_hangar_equip")) return;
	URobotProfileSubsystem* ProfileSystem = URobotProfileSubsystem::Get(this);
	if (!ProfileSystem) return;
	FRobotProfile& Profile = ProfileSystem->Profile();
	const FCosmeticItem* Item = D.Cosmetics.Items.IsValidIndex(Arg) ? &D.Cosmetics.Items[Arg] : nullptr;
	const FString Kind = Item ? Item->Kind : (Arg < 0 && -1 - Arg < int32(UE_ARRAY_COUNT(ClearKinds))) ? FString(ClearKinds[-1 - Arg]) : FString();
	const bool bFrame = Kind == TEXT("paint") || Kind == TEXT("finish");
	const FString Slot = FRobotCosmetics::SlotKey(Kind, bFrame ? HangarFrame : Kind == TEXT("gunSkin") ? HangarGun : FString());
	if (Slot.IsEmpty()) return;
	// clicking what is worn takes it off again
	const FString Id = Item && Profile.Cosmetics.FindRef(Slot) != Item->Id ? Item->Id : FString();
	FString Why;
	const int32 Before = FRobotCosmetics::Revision;
	if (!FRobotCosmetics::Equip(D, Profile, Slot, Id, FRobotCosmetics::Store(), &Why))
	{
		HangarNote = Why;
		HangarNoteAt = GetWorld()->GetRealTimeSeconds();
		return;
	}
	HangarNote.Reset();
	if (Before != FRobotCosmetics::Revision && !FRobotRewards::Blocked()) ProfileSystem->Save(); // scripted runs never write a profile
	G->RefreshPreviewLook();
}

void ARobotDuelHUD::HangarKeys(int32 DirX, int32 DirY)
{
	ARobotDuelGameMode* G = ARobotDuelGameMode::View(this);
	if (DirX) HangarAction(TEXT("menu_hangar_tab"), (HangarTab + DirX + TabCount) % TabCount);
	if (!DirY || !G) return;
	if (HangarTab == TabGarage) { GarageKeys(DirY); return; }
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	if (HangarTab == TabFrames)
	{
		TArray<FString> Frames; D.Chassis.GetKeys(Frames);
		if (Frames.Num()) HangarAction(TEXT("menu_hangar_sel"), (FMath::Max(0, Frames.Find(HangarFrame)) + DirY + Frames.Num()) % Frames.Num());
	}
	else if (HangarTab == TabGuns)
	{
		const int32 N = FRobotWeaponIcons::Count();
		int32 At = 0;
		for (int32 I = 0; I < N; ++I) if (FRobotWeaponIcons::Id(I) == HangarGun) At = I;
		if (N) HangarAction(TEXT("menu_hangar_sel"), (At + DirY + N) % N);
	}
}
