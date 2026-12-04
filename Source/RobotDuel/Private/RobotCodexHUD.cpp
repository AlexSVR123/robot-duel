// The fusion codex page of the main menu: the whole fusion tree on one screen, one row per branch and one group per
// tier. A gun the pilot has built is shown in colour, one they have not is an outline; its recipes are always shown.
// Drawn in the menu's design units (RobotMenuHUD.cpp), so it keeps its layout at any resolution and UI scale.
#include "RobotDuelHUD.h"
#include "RobotCodex.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotProfile.h"
#include "RobotVideoSettings.h"
#include "RobotWeaponIcons.h"
#include "Engine/Canvas.h"
#include "HAL/IConsoleManager.h"

namespace
{
	const FLinearColor CFill(0.03f, 0.04f, 0.05f, 0.9f);
	const FLinearColor CEdge(0.4f, 0.47f, 0.53f, 0.38f);
	const FLinearColor CInk(0.93f, 0.95f, 0.96f);
	const FLinearColor CMute(0.66f, 0.71f, 0.75f);
	const FLinearColor CDim(0.42f, 0.46f, 0.5f);
	const FLinearColor CAccent(0.9f, 0.68f, 0.14f);
	const FLinearColor CGreen(0.37f, 0.9f, 0.58f);
	const FLinearColor COutline(0.55f, 0.68f, 0.78f, 0.9f);
	const FLinearColor TierColors[] = { FLinearColor(0.32f, 0.78f, 0.95f), FLinearColor(0.68f, 0.62f, 1.f), FLinearColor(1.f, 0.77f, 0.28f) };

	float CodexFont(float Px) { return Px * FMath::Clamp(FRobotVideo::Get().HudTextScale, .8f, 1.4f); }

	/** The guns of a branch, lowest tier first. */
	TArray<FString> BranchGuns(const FRobotDuelData& D, const FCodexBranch& B)
	{
		TArray<FString> Out;
		for (int32 Tier = 1; Tier <= 3; ++Tier)
			for (const FString& Id : B.Guns)
				if (const FWeaponDef* W = D.Weapons.Find(Id); W && FMath::Clamp(W->FuseTier, 1, 3) == Tier) Out.Add(Id);
		return Out;
	}

	/** The button argument that selects a gun: its index in the icon set. */
	int32 IconIndex(const FString& Id) { for (int32 I = 0; I < FRobotWeaponIcons::Count(); ++I) if (FRobotWeaponIcons::Id(I) == Id) return I; return 0; }

	FString KindName(const FWeaponDef& W)
	{
		const TCHAR* Names[][2] = { { TEXT("bullet"), TEXT("Kinetic") }, { TEXT("rocket"), TEXT("Rocket") }, { TEXT("shell"), TEXT("Shell") }, { TEXT("rail"), TEXT("Rail") }, { TEXT("beam"), TEXT("Beam") }, { TEXT("flame"), TEXT("Flame") }, { TEXT("arc"), TEXT("Arc") }, { TEXT("plasma"), TEXT("Plasma") } };
		for (const auto& N : Names) if (W.Kind == N[0]) return N[1];
		return W.Kind;
	}

#if !UE_BUILD_SHIPPING
	/** rd.CodexPreview <recipes>: show the page as if the first N recipes were built. Display only; no profile is touched. */
	TAutoConsoleVariable<int32> CodexPreview(TEXT("rd.CodexPreview"), -1, TEXT("Codex page review: pretend the first N recipes are built (-1 = the real profile)."), ECVF_Default);
#endif
}

void ARobotDuelHUD::DrawMenuCodex(ARobotDuelGameMode* G)
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	MenuBackdrop(1.f);
	MenuRect(FLinearColor(0.01f, 0.015f, 0.02f, 0.78f), 0.f, 0.f, MDW, MDH);
	MenuHeader(TEXT("FUSION CODEX"), TEXT("Every recipe works from your first match. The codex only remembers what you have built."), MDW - 284.f);

	// the pilot's own profile, read for display only
	static const FRobotProfile Empty;
	const FRobotProfile* Profile = &Empty;
	if (URobotProfileSubsystem* System = URobotProfileSubsystem::Get(this)) Profile = &System->Profile();
#if !UE_BUILD_SHIPPING
	static FRobotProfile Preview;
	if (const int32 N = CodexPreview.GetValueOnGameThread(); N >= 0)
	{
		Preview = FRobotProfile();
		for (int32 I = 0; I < FMath::Min(N, D.Fusions.Num()); ++I) FRobotCodex::Record(D, Preview, D.Fusions[I].Result, I);
		Profile = &Preview;
	}
#endif

	const int32 Guns = FRobotCodex::GunCount(D), Built = FRobotCodex::GunsBuilt(D, *Profile);
	MenuText(FString::Printf(TEXT("GUNS  %d / %d"), Built, Guns), MDW - 330.f, 34.f, Built == Guns && Guns > 0 ? CGreen : CInk, 24.f, 2);
	MenuText(FString::Printf(TEXT("RECIPES  %d / %d"), FRobotCodex::RecipesBuilt(D, *Profile), D.Fusions.Num()), MDW - 64.f, 34.f, CMute, 24.f, 2);

	if (D.Codex.Branches.IsEmpty()) { MenuText(TEXT("The data file has no codex branches."), 64.f, 140.f, CMute, 20.f); return; }
	if (!D.Weapons.Contains(CodexSelection) || !FRobotCodex::BranchOf(D, CodexSelection))
		for (const FCodexBranch& B : D.Codex.Branches) if (const TArray<FString> Ids = BranchGuns(D, B); Ids.Num()) { CodexSelection = Ids[0]; break; }

	// ---- the tree: one row per branch, tiers left to right
	const float L = 64.f, Top = 128.f, LabelW = 262.f, Tile = 84.f, Gap = 8.f, TierGap = 18.f;
	const int32 Rows = D.Codex.Branches.Num();
	const float RowGap = 6.f, RowH = FMath::Clamp((MDH - Top - 36.f - RowGap * (Rows - 1)) / Rows, Tile + 12.f, 112.f);
	int32 MaxTier[3] = { 1, 1, 1 };
	for (const FCodexBranch& B : D.Codex.Branches)
	{
		int32 N[3] = { 0, 0, 0 };
		for (const FString& Id : B.Guns) if (const FWeaponDef* W = D.Weapons.Find(Id)) ++N[FMath::Clamp(W->FuseTier, 1, 3) - 1];
		for (int32 T = 0; T < 3; ++T) MaxTier[T] = FMath::Max(MaxTier[T], N[T]);
	}
	float TierX[3];
	TierX[0] = L + LabelW;
	TierX[1] = TierX[0] + MaxTier[0] * (Tile + Gap) + TierGap;
	TierX[2] = TierX[1] + MaxTier[1] * (Tile + Gap) + TierGap;
	const float TreeW = TierX[2] + MaxTier[2] * (Tile + Gap) + 4.f - L;
	const TCHAR* TierNames[] = { TEXT("TIER I"), TEXT("TIER II"), TEXT("TIER III") };
	for (int32 T = 0; T < 3; ++T) MenuText(TierNames[T], TierX[T], Top - 24.f, TierColors[T], 16.f);

	FString HotName; float HotX = 0.f, HotY = 0.f;
	for (int32 R = 0; R < Rows; ++R)
	{
		const FCodexBranch& B = D.Codex.Branches[R];
		const float Y = Top + R * (RowH + RowGap);
		const int32 Have = FRobotCodex::BranchBuilt(*Profile, B), Need = B.Guns.Num();
		const bool bDone = Need > 0 && Have == Need;
		MenuPanel(L, Y, TreeW, RowH, CFill, CEdge);
		MenuRect(bDone ? CGreen : Have > 0 ? CAccent : CDim, L, Y, 5.f, RowH);
		MenuText(B.Name, L + 18.f, Y + 9.f, CInk, 21.f, 0, LabelW - 30.f);
		MenuText(FString::Printf(TEXT("%d / %d built"), Have, Need), L + 18.f, Y + 12.f + CodexFont(21.f) * 1.15f, bDone ? CGreen : CMute, 15.f, 0, LabelW - 30.f);
		{
			// The row stays the height of its neighbours. A reward that would drop below 85% of 14px wraps once; shrinking further is only for a row too short for that second line.
			const FString RewardSource = (bDone ? FString(TEXT("Reward earned: ")) : FString(TEXT("Reward: "))) + B.RewardName;
			const float RewardY = Y + 14.f + CodexFont(21.f) * 1.15f + CodexFont(15.f) * 1.25f;
			const float RewardW = LabelW - 30.f;
			const float BarY = Y + RowH - 12.f;
			const FString RewardShown = FRobotLocale::Tr(RewardSource);
			const bool bFits = MenuMeasure(FRobotDisplay::Ready(RewardShown), 14.f) <= RewardW / 0.85f;
			if (bFits) MenuText(RewardSource, L + 18.f, RewardY, bDone ? CAccent : CDim, 14.f, 0, RewardW);
			else
			{
				const TArray<FString> RewardLines = MenuWrapLines(RewardShown, 14.f, RewardW);
				const float RewardLh = CodexFont(14.f) * 1.25f;
				const int32 RewardN = RewardLines.Num() > 1 && RewardY + RewardLh + CodexFont(14.f) < BarY - 2.f ? FMath::Min(2, RewardLines.Num()) : 1;
				for (int32 I = 0; I < RewardN && I < RewardLines.Num(); ++I)
					MenuText(FRobotDisplay::Ready(RewardLines[I]), L + 18.f, RewardY + I * RewardLh, bDone ? CAccent : CDim, 14.f, 0, RewardW);
				if (RewardN < RewardLines.Num() && MenuHot(L + 18.f, RewardY, RewardW, RewardN * RewardLh)) { HotName = RewardSource; HotX = L + 18.f + RewardW * 0.5f; HotY = RewardY - 8.f; }
			}
		}
		MenuRect(FLinearColor(1.f, 1.f, 1.f, 0.09f), L + 18.f, Y + RowH - 12.f, LabelW - 40.f, 5.f);
		if (Need > 0) MenuRect(bDone ? CGreen : CAccent, L + 18.f, Y + RowH - 12.f, (LabelW - 40.f) * Have / Need, 5.f);

		int32 InTier[3] = { 0, 0, 0 };
		for (const FString& Id : BranchGuns(D, B))
		{
			const FWeaponDef& W = D.Weapons.FindChecked(Id);
			const int32 T = FMath::Clamp(W.FuseTier, 1, 3) - 1;
			const float X = TierX[T] + InTier[T]++ * (Tile + Gap), Ty = Y + (RowH - Tile) * 0.5f;
			const bool bHave = FRobotCodex::HasGun(*Profile, Id), bSel = Id == CodexSelection, bHot = MenuHot(X, Ty, Tile, Tile);
			MenuPanel(X, Ty, Tile, Tile, bSel ? FLinearColor(0.1f, 0.14f, 0.18f, 0.96f) : bHot ? FLinearColor(0.09f, 0.11f, 0.14f, 0.96f) : FLinearColor(0.045f, 0.06f, 0.075f, 0.94f),
				bSel ? FLinearColor(CAccent.R, CAccent.G, CAccent.B, 0.95f) : bHot ? FLinearColor(1.f, 1.f, 1.f, 0.6f) : bHave ? FLinearColor(TierColors[T].R, TierColors[T].G, TierColors[T].B, 0.55f) : CEdge);
			if (bSel) MenuPanel(X - 3.f, Ty - 3.f, Tile + 6.f, Tile + 6.f, FLinearColor(0.f, 0.f, 0.f, 0.f), FLinearColor(1.f, 1.f, 1.f, 0.75f));
			const float Pad = 6.f;
			FRobotWeaponIcons::Draw(Canvas, Id, (X + Pad) * MU, (Ty + Pad) * MU, (Tile - Pad * 2.f) * MU, bHave ? FLinearColor::White : COutline, bHave ? ERobotIconStyle::Color : ERobotIconStyle::Line);
			if (bHave) MenuRect(TierColors[T], X + 1.f, Ty + Tile - 4.f, Tile - 2.f, 3.f);
			MenuHit(X, Ty, Tile, Tile, TEXT("menu_codex"), IconIndex(Id));
			if (bHot) { HotName = W.Name; HotX = X + Tile * 0.5f; HotY = Ty - 26.f; }
		}
	}
	const float TreeBottom = Top + Rows * (RowH + RowGap) - RowGap;
	MenuText(TEXT("Outline: not built yet.   Click a gun for its recipes.   Arrow keys move, Esc goes back."), L, TreeBottom + 8.f, CDim, 15.f, 0, TreeW);

	// ---- the selected gun
	const float RX = L + TreeW + 18.f, RW = FMath::Max(360.f, MDW - 64.f - RX), RY = Top, RH = TreeBottom - Top;
	MenuPanel(RX, RY, RW, RH, CFill, CEdge);
	if (const FWeaponDef* W = D.Weapons.Find(CodexSelection))
	{
		const bool bHave = FRobotCodex::HasGun(*Profile, CodexSelection);
		const int32 T = FMath::Clamp(W->FuseTier, 1, 3) - 1;
		const FCodexBranch* Branch = FRobotCodex::BranchOf(D, CodexSelection);
		const float Big = FMath::Min(200.f, RW * 0.36f), Tx = RX + 36.f + Big, Tw = RX + RW - 18.f - Tx;
		MenuRect(TierColors[T], RX, RY, RW, 4.f);
		MenuPanel(RX + 18.f, RY + 20.f, Big, Big, FLinearColor(0.045f, 0.06f, 0.075f, 0.94f), bHave ? FLinearColor(TierColors[T].R, TierColors[T].G, TierColors[T].B, 0.6f) : CEdge);
		FRobotWeaponIcons::Draw(Canvas, CodexSelection, (RX + 18.f + 8.f) * MU, (RY + 20.f + 8.f) * MU, (Big - 16.f) * MU, bHave ? FLinearColor::White : COutline, bHave ? ERobotIconStyle::Color : ERobotIconStyle::Line);
		float Y = RY + 20.f;
		const TArray<FString> NameLines = MenuWrapLines(FRobotLocale::Tr(W->Name), 28.f, Tw);
		const float NameLh = CodexFont(28.f) * 1.15f;
		const float MetaH = 4.f + CodexFont(16.f) * 1.5f + CodexFont(18.f) * 1.5f + CodexFont(15.f) * 1.35f;
		const int32 NameFit = FMath::Max(1, FMath::FloorToInt((Big - MetaH) / FMath::Max(NameLh, 1.f)));
		const int32 NameShown = FMath::Min(NameLines.Num(), NameFit);
		for (int32 I = 0; I < NameShown; ++I) { MenuText(FRobotDisplay::Ready(NameLines[I]), Tx, Y, CInk, 28.f, 0, Tw); Y += NameLh; }
		if (NameShown < NameLines.Num() && MenuHot(Tx, RY + 20.f, Tw, NameShown * NameLh)) { HotName = W->Name; HotX = Tx + Tw * 0.5f; HotY = RY + 8.f; }
		Y += 4.f;
		MenuText(FString::Printf(TEXT("TIER%s"), *URobotDuelDataSubsystem::TierLabel(W->FuseTier)) + (Branch ? TEXT("   |   ") + Branch->Name : FString()), Tx, Y, TierColors[T], 16.f, 0, Tw);
		Y += CodexFont(16.f) * 1.5f;
		MenuText(bHave ? TEXT("BUILT") : TEXT("NOT BUILT YET"), Tx, Y, bHave ? CGreen : CDim, 18.f, 0, Tw);
		Y += CodexFont(18.f) * 1.5f;
		MenuText(FString::Printf(TEXT("%s   |   %.0f dps   |   %.0f m"), *KindName(*W), W->Damage * FMath::Max(1, W->Pellets) * FMath::Max(1, W->Salvo) * W->FireRate, W->Range), Tx, Y, CMute, 15.f, 0, Tw);

		// every recipe that makes it, with the ones this pilot has used marked
		TArray<int32> Recipes, UsedIn;
		for (int32 I = 0; I < D.Fusions.Num(); ++I)
		{
			if (D.Fusions[I].Result == CodexSelection) Recipes.Add(I);
			else if (D.Fusions[I].A == CodexSelection || D.Fusions[I].B == CodexSelection) UsedIn.AddUnique(I);
		}
		TArray<FString> Next;
		for (int32 I : UsedIn) Next.AddUnique(D.Fusions[I].Result);
		const float NextH = Next.IsEmpty() ? 0.f : 56.f + CodexFont(17.f) * 1.5f + 14.f;
		const float Lh = CodexFont(16.f) * 1.3f;
		const float DescTop = RY + 20.f + Big + 14.f;
		const TArray<FString> Desc = MenuWrapLines(FRobotLocale::Tr(W->Desc), 16.f, RW - 36.f);
		// Recipes keep a readable row. The description takes the room above that, and a hover shows anything that still does not fit.
		const float DescBottom = RY + RH - 14.f - NextH - CodexFont(17.f) * 1.5f - Recipes.Num() * 50.f - 10.f;
		const int32 DescFit = FMath::Max(Desc.Num() > 0 ? 1 : 0, FMath::FloorToInt((DescBottom - DescTop) / FMath::Max(Lh, 1.f)));
		const int32 DescShown = FMath::Min(Desc.Num(), DescFit);
		Y = DescTop;
		for (int32 I = 0; I < DescShown; ++I) { MenuText(FRobotDisplay::Ready(Desc[I]), RX + 18.f, Y, CMute, 16.f, 0, RW - 36.f); Y += Lh; }
		if (DescShown < Desc.Num() && MenuHot(RX + 18.f, DescTop, RW - 36.f, FMath::Max(Lh, DescShown * Lh))) { HotName = W->Desc; HotX = RX + RW * 0.5f; HotY = DescTop - 8.f; }
		Y += 10.f;
		MenuText(FString::Printf(TEXT("RECIPES  (%d)"), Recipes.Num()), RX + 18.f, Y, CInk, 17.f);
		Y += CodexFont(17.f) * 1.5f;
		const float Room = RY + RH - 14.f - NextH - Y, RowH2 = FMath::Clamp(Room / FMath::Max(1, Recipes.Num()) - 6.f, 44.f, 68.f), Ic = RowH2 - 10.f;
		auto Part = [&](const FString& Id, float X, float Py)
		{
			const FWeaponDef* P = D.Weapons.Find(Id);
			const bool bFused = P && P->bFused, bOk = !bFused || FRobotCodex::HasGun(*Profile, Id);
			MenuPanel(X, Py, Ic, Ic, FLinearColor(0.045f, 0.06f, 0.075f, 0.94f), bFused && MenuHot(X, Py, Ic, Ic) ? FLinearColor(1.f, 1.f, 1.f, 0.6f) : CEdge);
			FRobotWeaponIcons::Draw(Canvas, Id, (X + 3.f) * MU, (Py + 3.f) * MU, (Ic - 6.f) * MU, bOk ? FLinearColor::White : COutline, bOk ? ERobotIconStyle::Color : ERobotIconStyle::Line);
			if (bFused) MenuHit(X, Py, Ic, Ic, TEXT("menu_codex"), IconIndex(Id)); // step back down the tree
		};
		for (int32 I : Recipes)
		{
			const FFusionRecipe& F = D.Fusions[I];
			const bool bUsed = FRobotCodex::HasRecipe(*Profile, F);
			MenuPanel(RX + 18.f, Y, RW - 36.f, RowH2, FLinearColor(0.02f, 0.03f, 0.04f, 0.7f), bUsed ? FLinearColor(CGreen.R, CGreen.G, CGreen.B, 0.5f) : CEdge);
			const float Px = RX + 23.f, Py = Y + 5.f;
			Part(F.A, Px, Py);
			MenuText(TEXT("+"), Px + Ic + 10.f, Py + (Ic - CodexFont(22.f) * 1.12f) * 0.5f, CMute, 22.f, 1);
			Part(F.B, Px + Ic + 20.f, Py);
			const float Nx = Px + Ic * 2.f + 34.f, Nw = RX + RW - 18.f - 96.f - Nx;
			const FWeaponDef* A = D.Weapons.Find(F.A); const FWeaponDef* B2 = D.Weapons.Find(F.B);
			MenuText(A ? A->Name : F.A, Nx, Y + RowH2 * 0.5f - CodexFont(15.f) * 1.2f, CInk, 15.f, 0, Nw);
			MenuText(TEXT("+ ") + (B2 ? B2->Name : F.B), Nx, Y + RowH2 * 0.5f + 1.f, CInk, 15.f, 0, Nw);
			MenuText(bUsed ? TEXT("BUILT") : TEXT("not yet"), RX + RW - 30.f, Y + (RowH2 - CodexFont(15.f) * 1.12f) * 0.5f, bUsed ? CGreen : CDim, 15.f, 2);
			Y += RowH2 + 6.f;
		}
		if (!Next.IsEmpty())
		{
			Y = RY + RH - 14.f - NextH + 8.f;
			MenuText(TEXT("BUILDS INTO"), RX + 18.f, Y, CInk, 17.f);
			Y += CodexFont(17.f) * 1.5f;
			float X = RX + 18.f;
			for (const FString& Id : Next)
			{
				if (X + 56.f > RX + RW - 18.f) break;
				const bool bOk = FRobotCodex::HasGun(*Profile, Id);
				MenuPanel(X, Y, 56.f, 56.f, FLinearColor(0.045f, 0.06f, 0.075f, 0.94f), MenuHot(X, Y, 56.f, 56.f) ? FLinearColor(1.f, 1.f, 1.f, 0.6f) : CEdge);
				FRobotWeaponIcons::Draw(Canvas, Id, (X + 4.f) * MU, (Y + 4.f) * MU, 48.f * MU, bOk ? FLinearColor::White : COutline, bOk ? ERobotIconStyle::Color : ERobotIconStyle::Line);
				MenuHit(X, Y, 56.f, 56.f, TEXT("menu_codex"), IconIndex(Id));
				if (MenuHot(X, Y, 56.f, 56.f)) if (const FWeaponDef* N = D.Weapons.Find(Id)) { HotName = N->Name; HotX = X + 28.f; HotY = Y - 26.f; }
				X += 64.f;
			}
		}
	}

	if (!HotName.IsEmpty())
	{
		const float Px = 16.f;
		bool bShown = false;
		for (const TCHAR C : HotName) if (C > 127) { bShown = true; break; }
		const FString Tip = bShown ? HotName : FRobotLocale::Tr(HotName);
		const float MaxInner = FMath::Min(480.f, MDW - 40.f);
		TArray<FString> TipRows = MenuWrapLines(Tip, Px, MaxInner);
		const int32 FitRows = FMath::Max(1, FMath::FloorToInt((MDH - 24.f) / FMath::Max(CodexFont(Px) * 1.3f, 1.f)));
		if (TipRows.Num() > FitRows) TipRows.SetNum(FitRows);
		if (TipRows.Num() == 0) TipRows.Add(Tip);
		float Widest = 48.f;
		for (const FString& Row : TipRows) Widest = FMath::Max(Widest, MenuMeasure(FRobotDisplay::Ready(Row), Px));
		const float Wd = FMath::Clamp(Widest + 16.f, 120.f, FMath::Min(520.f, MDW - 16.f));
		const float LineH = CodexFont(Px) * 1.3f;
		const float Th = TipRows.Num() * LineH + 8.f;
		const float X = FMath::Clamp(HotX - Wd * 0.5f, 8.f, MDW - Wd - 8.f);
		const float Ty = FMath::Clamp(HotY - Th, 8.f, MDH - Th - 8.f);
		MenuPanel(X, Ty, Wd, Th, FLinearColor(0.02f, 0.03f, 0.04f, 0.97f), FLinearColor(1.f, 1.f, 1.f, 0.5f));
		for (int32 I = 0; I < TipRows.Num(); ++I) MenuText(FRobotDisplay::Ready(TipRows[I]), X + Wd * 0.5f, Ty + 4.f + I * LineH, CInk, Px, 1, Wd - 16.f);
	}
	G->MenuCamShift = 0.17f;
}

void ARobotDuelHUD::CodexKeys(int32 DirX, int32 DirY)
{
	if (!DirX && !DirY) return;
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	TArray<TArray<FString>> Rows;
	for (const FCodexBranch& B : D.Codex.Branches) Rows.Add(BranchGuns(D, B));
	int32 Row = 0, At = 0;
	for (int32 R = 0; R < Rows.Num(); ++R) if (const int32 I = Rows[R].Find(CodexSelection); I != INDEX_NONE) { Row = R; At = I; }
	if (Rows.IsEmpty()) return;
	Row = (Row + DirY + Rows.Num()) % Rows.Num();
	if (Rows[Row].IsEmpty()) return;
	At = DirY ? FMath::Min(At, Rows[Row].Num() - 1) : (At + DirX + Rows[Row].Num()) % Rows[Row].Num();
	CodexSelection = Rows[Row][At];
}
