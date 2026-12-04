// The contracts page of the main menu: the ladder of bot fights on the left, the selected rung and the weekly
// contracts on the right. Drawn in the menu's design units (RobotMenuHUD.cpp). The pilot profile is read here for
// display and to decide which rung may be started; nothing of it reaches a fight.
#include "RobotDuelHUD.h"
#include "RobotLocale.h"
#include "RobotContracts.h"
#include "RobotCosmetics.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotProfile.h"
#include "RobotVideoSettings.h"
#include "Engine/Canvas.h"
#include "HAL/IConsoleManager.h"

namespace
{
	const FLinearColor KFill(0.03f, 0.04f, 0.05f, 0.9f);
	const FLinearColor KFillSel(0.1f, 0.14f, 0.18f, 0.96f);
	const FLinearColor KFillHot(0.09f, 0.11f, 0.14f, 0.96f);
	const FLinearColor KEdge(0.4f, 0.47f, 0.53f, 0.38f);
	const FLinearColor KInk(0.93f, 0.95f, 0.96f);
	const FLinearColor KMute(0.66f, 0.71f, 0.75f);
	const FLinearColor KDim(0.42f, 0.46f, 0.5f);
	const FLinearColor KAccent(0.9f, 0.68f, 0.14f);
	const FLinearColor KGreen(0.37f, 0.9f, 0.58f);

	float ContractFont(float Px) { return Px * FMath::Clamp(FRobotVideo::Get().HudTextScale, .8f, 1.4f); }
	FString Number(int64 N) { return FText::AsNumber(N).ToString(); }

	FString RewardNames(const FRobotDuelData& D, const TArray<FString>& Ids)
	{
		FString Out;
		for (const FString& Id : Ids)
			if (const FCosmeticItem* Item = FRobotCosmetics::Find(D, Id)) Out += (Out.IsEmpty() ? TEXT("") : TEXT(", ")) + Item->Name;
		return Out;
	}

#if !UE_BUILD_SHIPPING
	/** rd.ContractPreview <rungs>: show the page as if the first N rungs were cleared. Display only; no profile is touched. */
	TAutoConsoleVariable<int32> ContractPreview(TEXT("rd.ContractPreview"), -1, TEXT("Contracts page review: pretend the first N rungs are cleared and some weekly progress exists (-1 = the real profile)."), ECVF_Default);
#endif
}

void ARobotDuelHUD::DrawMenuContracts(ARobotDuelGameMode* G)
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	MenuBackdrop(1.f);
	MenuRect(FLinearColor(0.01f, 0.015f, 0.02f, 0.78f), 0.f, 0.f, MDW, MDH);
	MenuHeader(TEXT("CONTRACTS"), TEXT("Set fights against bots. Your robot always starts on basic gear; contracts pay experience and looks, never strength."), MDW - 284.f);

	static const FRobotProfile Empty;
	const FRobotProfile* Profile = &Empty;
	if (URobotProfileSubsystem* System = URobotProfileSubsystem::Get(this)) Profile = &System->Profile();
	const int32 Week = FRobotContracts::ThisWeek();
	const TArray<FContractRung>& Ladder = D.Contracts.Ladder;
#if !UE_BUILD_SHIPPING
	static FRobotProfile Preview;
	if (const int32 N = ContractPreview.GetValueOnGameThread(); N >= 0)
	{
		Preview = FRobotProfile();
		for (int32 I = 0; I < FMath::Min(N, Ladder.Num()); ++I) Preview.Contracts.Add(FRobotContracts::RungKey(Ladder[I]), 1);
		// one finished, one half way, and one left over from last week
		const TArray<int32> Now = FRobotContracts::Offered(D, Week), Last = FRobotContracts::Offered(D, Week - 1);
		if (Now.Num() > 0) Preview.Contracts.Add(FRobotContracts::WeekKey(Week, D.Contracts.Weekly[Now[0]].Id), D.Contracts.Weekly[Now[0]].Target);
		if (Now.Num() > 1) Preview.Contracts.Add(FRobotContracts::WeekKey(Week, D.Contracts.Weekly[Now[1]].Id), D.Contracts.Weekly[Now[1]].Target / 2);
		for (int32 I = 1; I < Last.Num(); ++I) Preview.Contracts.Add(FRobotContracts::WeekKey(Week - 1, D.Contracts.Weekly[Last[I]].Id), D.Contracts.Weekly[Last[I]].Target);
		Preview.Contracts.Add(TEXT("weeklyDone"), N);
		Profile = &Preview;
	}
#endif

	if (Ladder.IsEmpty()) { MenuText(TEXT("The data file has no contracts."), 64.f, 140.f, KMute, 20.f); return; }
	const int32 Next = FRobotContracts::NextRung(D, *Profile), Cleared = FRobotContracts::ClearedCount(D, *Profile);
	if (!Ladder.IsValidIndex(ContractSelection)) ContractSelection = FMath::Min(Next, Ladder.Num() - 1);
	MenuText(FRobotLocale::Format(TEXT("CLEARED  %d / %d"), Cleared, Ladder.Num()), MDW - 64.f, 34.f, Cleared == Ladder.Num() ? KGreen : KInk, 24.f, 2);
	FString HotName; float HotX = 0.f, HotY = 0.f;

	// ---- the ladder: one row per rung, the first at the top
	const float L = 64.f, Top = 128.f, ListW = FMath::Min(880.f, MDW * 0.46f), Gap = 6.f;
	const int32 Rows = Ladder.Num();
	const float RowH = FMath::Clamp((MDH - Top - 40.f - Gap * (Rows - 1)) / Rows, 40.f, 78.f);
	const float NameY = RowH >= 60.f ? 9.f : 4.f, SubY = NameY + ContractFont(20.f) * 1.2f;
	for (int32 I = 0; I < Rows; ++I)
	{
		const FContractRung& R = Ladder[I];
		const float Y = Top + I * (RowH + Gap);
		const bool bCleared = FRobotContracts::Cleared(*Profile, R), bOpen = I <= Next, bSel = I == ContractSelection, bHot = MenuHot(L, Y, ListW, RowH);
		const FLinearColor State = bCleared ? KGreen : bOpen ? KAccent : KDim;
		MenuPanel(L, Y, ListW, RowH, bSel ? KFillSel : bHot ? KFillHot : KFill, bSel ? FLinearColor(KAccent.R, KAccent.G, KAccent.B, 0.95f) : bHot ? FLinearColor(1.f, 1.f, 1.f, 0.6f) : KEdge);
		MenuRect(State, L, Y, 5.f, RowH);
		MenuText(FString::Printf(TEXT("%02d"), I + 1), L + 20.f, Y + (RowH - ContractFont(28.f) * 1.12f) * 0.5f, State, 28.f);
		const float CardTextW = ListW - 76.f - 170.f;
		MenuText(R.Name, L + 76.f, Y + NameY, bOpen ? KInk : KMute, 20.f, 0, CardTextW);
		if (MenuMeasure(R.Name, 20.f) > CardTextW / 0.85f && MenuHot(L + 76.f, Y + NameY, CardTextW, ContractFont(20.f) * 1.2f)) { HotName = R.Name; HotX = L + 76.f + CardTextW * 0.5f; HotY = Y; }
		if (RowH >= 52.f)
		{
			const FString CardSub = FRobotContracts::Describe(D, R);
			MenuText(CardSub, L + 76.f, Y + SubY, bOpen ? KMute : KDim, 14.f, 0, CardTextW);
			if (MenuMeasure(CardSub, 14.f) > CardTextW / 0.85f && MenuHot(L + 76.f, Y + SubY, CardTextW, ContractFont(14.f) * 1.2f)) { HotName = CardSub; HotX = L + 76.f + CardTextW * 0.5f; HotY = Y + SubY - 8.f; }
		}
		MenuText(bCleared ? TEXT("CLEARED") : bOpen ? TEXT("OPEN") : TEXT("LOCKED"), L + ListW - 18.f, Y + NameY + 2.f, State, 16.f, 2);
		if (RowH >= 52.f) MenuText(FRobotLocale::Format(TEXT("+%s XP"), *Number(R.Experience)), L + ListW - 18.f, Y + SubY, bCleared ? KDim : KMute, 14.f, 2);
		MenuHit(L, Y, ListW, RowH, TEXT("menu_contract"), I);
	}

	// ---- the selected rung
	const float RX = L + ListW + 18.f, RW = FMath::Max(360.f, MDW - 64.f - RX), RY = Top, RH = 420.f;
	const FContractRung& Sel = Ladder[ContractSelection];
	const FRobotContractSetup Setup = FRobotContracts::Setup(D, Sel);
	const bool bSelCleared = FRobotContracts::Cleared(*Profile, Sel), bSelOpen = ContractSelection <= Next;
	MenuPanel(RX, RY, RW, RH, KFill, KEdge);
	MenuRect(bSelCleared ? KGreen : bSelOpen ? KAccent : KDim, RX, RY, RW, 4.f);
	float Y = RY + 18.f;
	MenuText(bSelCleared ? FRobotLocale::Format(TEXT("CONTRACT %02d   |   CLEARED"), ContractSelection + 1) : bSelOpen ? FRobotLocale::Format(TEXT("CONTRACT %02d   |   OPEN"), ContractSelection + 1) : FRobotLocale::Format(TEXT("CONTRACT %02d   |   LOCKED: clear the contracts before it"), ContractSelection + 1), RX + 20.f, Y, bSelCleared ? KGreen : bSelOpen ? KAccent : KDim, 15.f, 0, RW - 40.f);
	Y += ContractFont(15.f) * 1.5f;
	MenuText(Sel.Name, RX + 20.f, Y, KInk, 30.f, 0, RW - 40.f);
	Y += ContractFont(30.f) * 1.25f;
	const float DescLh = ContractFont(16.f) * 1.3f;
	const float DescTop = Y;
	const TArray<FString> Desc = MenuWrapLines(FRobotLocale::Tr(Sel.Desc), 16.f, RW - 40.f);
	// Five fact rows and the robot line stay put. The description uses the gap above them; the rest is on hover.
	const float FactsH = 8.f + 5.f * ContractFont(16.f) * 1.45f;
	const float RobotLabel = (RY + RH - 70.f) - ContractFont(14.f) * 1.4f;
	const float DescBottom = RobotLabel - 8.f - FactsH;
	const int32 DescFit = FMath::Max(Desc.Num() > 0 ? 1 : 0, FMath::FloorToInt((DescBottom - DescTop) / FMath::Max(DescLh, 1.f)));
	const int32 DescShown = FMath::Min(Desc.Num(), DescFit);
	for (int32 I = 0; I < DescShown; ++I) { MenuText(FRobotDisplay::Ready(Desc[I]), RX + 20.f, Y, KMute, 16.f, 0, RW - 40.f); Y += DescLh; }
	if (DescShown < Desc.Num() && MenuHot(RX + 20.f, DescTop, RW - 40.f, FMath::Max(DescLh, DescShown * DescLh))) { HotName = Sel.Desc; HotX = RX + RW * 0.5f; HotY = DescTop - 8.f; }
	Y += 8.f;
	auto Fact = [&](const TCHAR* Label, const FRobotDisplay& Value, const FLinearColor& Col)
	{
		const float ValueW = RW - 210.f;
		MenuText(Label, RX + 20.f, Y, KDim, 15.f);
		MenuText(Value, RX + 190.f, Y, Col, 16.f, 0, ValueW);
		const FString ValueShown = FRobotLocale::Shown(Value);
		if (MenuMeasure(FRobotDisplay::Ready(ValueShown), 16.f) > ValueW / 0.85f && MenuHot(RX + 190.f, Y, ValueW, ContractFont(16.f) * 1.3f)) { HotName = ValueShown; HotX = RX + 190.f + ValueW * 0.5f; HotY = Y - 8.f; }
		Y += ContractFont(16.f) * 1.45f;
	};
	Fact(TEXT("FIGHT"), FRobotContracts::Describe(D, Sel), KInk);
	Fact(TEXT("ENEMY ROBOT"), D.Presets.IsValidIndex(Setup.EnemyPreset) ? D.Presets[Setup.EnemyPreset].Name : FString(TEXT("Random")), KInk);
	Fact(TEXT("ENEMY GEAR"), Setup.EnemyGear > 0 ? FRobotContracts::GearName(D, Setup.EnemyGear) + TEXT(" (bots only)") : Sel.Map != 0 ? FString(TEXT("Bare frames: everyone shops in the match")) : FString(TEXT("Basic, the same as yours")), Setup.EnemyGear > 0 ? KAccent : KInk);
	Fact(TEXT("YOUR GEAR"), Sel.Map != 0 ? TEXT("Bare frame and starting credits, as in every war") : TEXT("Basic, as in every match"), KInk);
	const FString Rewards = RewardNames(D, Sel.Rewards);
	Fact(bSelCleared ? TEXT("PAID") : TEXT("FIRST CLEAR"), FRobotLocale::Format(TEXT("+%s XP"), *Number(Sel.Experience)) + (Rewards.IsEmpty() ? FString() : TEXT("   |   ") + FRobotLocale::Tr(Rewards)), bSelCleared ? KDim : KAccent);

	// your robot and the start button
	const bool bOnline = G->IsOnlineHost();
	const float By = RY + RH - 70.f, Arrow = 46.f, RobotW = FMath::Min(360.f, RW * 0.42f);
	MenuText(TEXT("YOUR ROBOT"), RX + 20.f, By - ContractFont(14.f) * 1.4f, KDim, 14.f);
	MenuButton(RX + 20.f, By, Arrow, 50.f, TEXT("<"), TEXT("menu_contract_robot"), -1, 0, false, !bOnline, 21.f);
	MenuPanel(RX + 20.f + Arrow + 4.f, By, RobotW - Arrow * 2.f - 8.f, 50.f, FLinearColor(0.02f, 0.03f, 0.04f, 0.7f), KEdge);
	const FRobotGaragePick* Garage = G->PlayerGaragePick(); // your own garage robot goes by its own name
	MenuText(Garage ? FRobotDisplay::Ready(Garage->Name) : FRobotDisplay(G->PresetLabel(G->PlayerPreset)), RX + 20.f + RobotW * 0.5f, By + (50.f - ContractFont(20.f) * 1.12f) * 0.5f, KInk, 20.f, 1, RobotW - Arrow * 2.f - 20.f);
	MenuButton(RX + 20.f + RobotW - Arrow, By, Arrow, 50.f, TEXT(">"), TEXT("menu_contract_robot"), 1, 0, false, !bOnline, 21.f);
	const float Sx = RX + 20.f + RobotW + 18.f;
	MenuButton(Sx, By, RX + RW - 20.f - Sx, 50.f, bOnline ? TEXT("OFFLINE ONLY") : !bSelOpen ? TEXT("LOCKED") : bSelCleared ? TEXT("PLAY AGAIN") : TEXT("START CONTRACT"), TEXT("menu_contract_start"), ContractSelection, 1, bSelOpen && !bOnline, bSelOpen && !bOnline, 24.f);

	// ---- weekly contracts
	const float WY = RY + RH + 18.f, WH = MDH - 40.f - WY;
	MenuPanel(RX, WY, RW, WH, KFill, KEdge);
	MenuText(TEXT("WEEKLY CONTRACTS"), RX + 20.f, WY + 14.f, KInk, 22.f);
	const int32 Stack = FMath::Max(1, D.Contracts.StackWeeks), DoneCount = FRobotContracts::WeeklyDone(*Profile);
	MenuText(FRobotLocale::Format(TEXT("%s finished"), *Number(DoneCount)), RX + RW - 20.f, WY + 18.f, KMute, 16.f, 2);
	const FRobotDisplay Intro = FRobotLocale::Format(TEXT("New ones every Monday. An unfinished contract stays open for %d weeks. They count in any offline match against bots."), Stack);
	const TArray<FString> IntroLines = MenuWrapLines(FRobotLocale::Shown(Intro), 14.f, RW - 40.f);
	const float IntroY = WY + 16.f + ContractFont(22.f) * 1.25f, IntroLh = ContractFont(14.f) * 1.35f;
	const int32 IntroN = FMath::Min(2, IntroLines.Num());
	for (int32 I = 0; I < IntroN; ++I) MenuText(FRobotDisplay::Ready(IntroLines[I]), RX + 20.f, IntroY + I * IntroLh, KDim, 14.f, 0, RW - 40.f);
	if (IntroLines.Num() > IntroN && MenuHot(RX + 20.f, IntroY, RW - 40.f, IntroN * IntroLh)) { HotName = Intro.Text; HotX = RX + RW * 0.5f; HotY = IntroY - 8.f; }
	float Wy = WY + 26.f + ContractFont(22.f) * 1.25f + ContractFont(14.f) * 1.4f + (IntroN > 1 ? (IntroN - 1) * IntroLh : 0.f);
	const TArray<FRobotWeeklyState> States = FRobotContracts::Active(D, *Profile, Week);
	const FContractMilestone* NextMilestone = D.Contracts.WeeklyMilestones.FindByPredicate([&](const FContractMilestone& M) { return M.Count > DoneCount; });
	FString MilestoneShown;
	TArray<FString> MilestoneLines;
	if (NextMilestone)
		if (const FCosmeticItem* Item = FRobotCosmetics::Find(D, NextMilestone->Reward))
		{
			MilestoneShown = FRobotLocale::Shown(FRobotLocale::Format(TEXT("%d weekly contracts finished unlock: %s"), NextMilestone->Count, *FRobotLocale::Tr(Item->Name)));
			MilestoneLines = MenuWrapLines(MilestoneShown, 14.f, RW - 40.f);
		}
	const int32 MilestoneN = FMath::Min(2, MilestoneLines.Num());
	const float FootH = MilestoneN > 0 ? ContractFont(14.f) * 1.4f * MilestoneN + 10.f : 6.f;
	const float WRow = FMath::Clamp((WY + WH - FootH - Wy) / FMath::Max(1, States.Num()) - 5.f, 30.f, 52.f);
	for (const FRobotWeeklyState& Wk : States)
	{
		if (Wy + WRow > WY + WH - FootH + 1.f) break;
		const FWeeklyContractDef& Def = D.Contracts.Weekly[Wk.Pool];
		const int32 Age = Week - Wk.Week;
		MenuPanel(RX + 20.f, Wy, RW - 40.f, WRow, FLinearColor(0.02f, 0.03f, 0.04f, 0.7f), Wk.bDone ? FLinearColor(KGreen.R, KGreen.G, KGreen.B, 0.5f) : KEdge);
		const float Ty = Wy + (WRow - ContractFont(17.f) * 1.12f) * 0.5f, BarW = FMath::Min(220.f, RW * 0.24f), BarX = RX + RW - 30.f - BarW;
		MenuText(Def.Name, RX + 32.f, Ty, Wk.bDone ? KMute : KInk, 17.f, 0, BarX - RX - 32.f - 250.f);
		MenuText(Age == 0 ? FRobotDisplay(TEXT("this week")) : Age == 1 ? FRobotDisplay(TEXT("from last week")) : FRobotLocale::Format(TEXT("from %d weeks ago"), Age), BarX - 130.f, Ty + 2.f, Age == 0 ? KDim : KAccent, 13.f, 2);
		MenuText(FRobotLocale::Format(TEXT("+%s XP"), *Number(Def.Experience)), BarX - 18.f, Ty + 1.f, Wk.bDone ? KDim : KMute, 14.f, 2);
		MenuRect(FLinearColor(1.f, 1.f, 1.f, 0.09f), BarX, Wy + WRow - 9.f, BarW, 4.f);
		MenuRect(Wk.bDone ? KGreen : KAccent, BarX, Wy + WRow - 9.f, BarW * float(Wk.Have) / float(Wk.Target), 4.f);
		MenuText(Wk.bDone ? FString(TEXT("DONE")) : FString::Printf(TEXT("%s / %s"), *Number(Wk.Have), *Number(Wk.Target)), BarX + BarW, Wy + (WRow - 9.f - ContractFont(15.f) * 1.12f) * 0.5f, Wk.bDone ? KGreen : KInk, 15.f, 2, BarW);
		Wy += WRow + 5.f;
	}
	if (MilestoneN > 0)
	{
		const float MileY = WY + WH - FootH;
		const float MileLh = ContractFont(14.f) * 1.4f;
		for (int32 I = 0; I < MilestoneN; ++I) MenuText(FRobotDisplay::Ready(MilestoneLines[I]), RX + 20.f, MileY + I * MileLh, KAccent, 14.f, 0, RW - 40.f);
		if (MilestoneLines.Num() > MilestoneN && MenuHot(RX + 20.f, MileY, RW - 40.f, MilestoneN * MileLh)) { HotName = MilestoneShown; HotX = RX + RW * 0.5f; HotY = MileY - 8.f; }
	}
	MenuText(TEXT("Up and Down choose a contract, Left and Right your robot, Enter starts, Esc goes back."), L, MDH - 30.f, KDim, 14.f, 0, ListW);
	if (!HotName.IsEmpty())
	{
		const float Px = 16.f;
		bool bShown = false;
		for (const TCHAR C : HotName) if (C > 127) { bShown = true; break; }
		const FString Tip = bShown ? HotName : FRobotLocale::Tr(HotName);
		const float MaxInner = FMath::Min(480.f, MDW - 40.f);
		TArray<FString> TipRows = MenuWrapLines(Tip, Px, MaxInner);
		const int32 FitRows = FMath::Max(1, FMath::FloorToInt((MDH - 24.f) / FMath::Max(ContractFont(Px) * 1.3f, 1.f)));
		if (TipRows.Num() > FitRows) TipRows.SetNum(FitRows);
		if (TipRows.Num() == 0) TipRows.Add(Tip);
		float Widest = 48.f;
		for (const FString& Row : TipRows) Widest = FMath::Max(Widest, MenuMeasure(FRobotDisplay::Ready(Row), Px));
		const float Wd = FMath::Clamp(Widest + 16.f, 120.f, FMath::Min(520.f, MDW - 16.f));
		const float LineH = ContractFont(Px) * 1.3f;
		const float Th = TipRows.Num() * LineH + 8.f;
		const float X = FMath::Clamp(HotX - Wd * 0.5f, 8.f, MDW - Wd - 8.f);
		const float Ty = FMath::Clamp(HotY - Th, 8.f, MDH - Th - 8.f);
		MenuPanel(X, Ty, Wd, Th, FLinearColor(0.02f, 0.03f, 0.04f, 0.97f), FLinearColor(1.f, 1.f, 1.f, 0.5f));
		for (int32 I = 0; I < TipRows.Num(); ++I) MenuText(FRobotDisplay::Ready(TipRows[I]), X + Wd * 0.5f, Ty + 4.f + I * LineH, KInk, Px, 1, Wd - 16.f);
	}
	G->MenuCamShift = 0.17f;
}

void ARobotDuelHUD::ContractKeys(ARobotDuelGameMode* G, int32 DirX, int32 DirY, bool bGo)
{
	const int32 Rungs = URobotDuelDataSubsystem::D(this).Contracts.Ladder.Num();
	if (!G || Rungs == 0) return;
	if (DirY) ContractSelection = FMath::Clamp(ContractSelection + DirY, 0, Rungs - 1);
	if (DirX) MenuAction(TEXT("menu_contract_robot"), DirX);
	if (bGo) MenuAction(TEXT("menu_contract_start"), ContractSelection);
}
