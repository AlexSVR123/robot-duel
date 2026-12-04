// The bot campaign page of the main menu: the fights of the run on the left; on the right, before a run, the campaign
// and the start button, and between fights what the robot carries, the repair price and the next enemy. Drawn in the
// menu's design units (RobotMenuHUD.cpp). The run is read from the pilot profile for display; every change goes
// through FRobotCampaign (RobotCampaign.h).
#include "RobotDuelHUD.h"
#include "RobotCampaign.h"
#include "RobotCosmetics.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotLocale.h"
#include "RobotPlayerController.h"
#include "RobotProfile.h"
#include "RobotVideoSettings.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

namespace
{
	const FLinearColor KFill(0.03f, 0.04f, 0.05f, 0.9f);
	const FLinearColor KFillSel(0.1f, 0.14f, 0.18f, 0.96f);
	const FLinearColor KEdge(0.4f, 0.47f, 0.53f, 0.38f);
	const FLinearColor KInk(0.93f, 0.95f, 0.96f);
	const FLinearColor KMute(0.66f, 0.71f, 0.75f);
	const FLinearColor KDim(0.42f, 0.46f, 0.5f);
	const FLinearColor KAccent(0.9f, 0.68f, 0.14f);
	const FLinearColor KGreen(0.37f, 0.9f, 0.58f);
	const FLinearColor KWarn(1.f, 0.45f, 0.3f);

	float CampaignFont(float Px) { return Px * FMath::Clamp(FRobotVideo::Get().HudTextScale, .8f, 1.4f); }
	FString Number(int64 N) { return FText::AsNumber(N).ToString(); }

	/** "Brawler: Machine gun, Rocket pod" in the active language. */
	FString RobotLine(const FRobotDuelData& D, const FRobotLoadout& Lo)
	{
		const FChassisDef* Ch = D.Chassis.Find(Lo.Chassis);
		FString Guns;
		for (const TPair<FString, FString>& G : Lo.Weapons)
			if (const FWeaponDef* W = D.Weapons.Find(G.Value)) Guns += (Guns.IsEmpty() ? TEXT("") : TEXT(", ")) + FRobotLocale::Tr(W->Name);
		const FString Frame = FRobotLocale::Tr(Ch ? Ch->Name : Lo.Chassis);
		return Guns.IsEmpty() ? Frame : Frame + TEXT(": ") + Guns;
	}

	int32 RewardCount(const FCampaignDef& C)
	{
		int32 N = C.Rewards.Num();
		for (const FCampaignFight& F : C.Fights) N += F.Rewards.Num();
		return N;
	}

#if !UE_BUILD_SHIPPING
	/** rd.CampaignPreview <won>: show the page as if a run had won that many fights, with a damaged robot. Display only. */
	TAutoConsoleVariable<int32> CampaignPreview(TEXT("rd.CampaignPreview"), -1, TEXT("Campaign page review: pretend a run of the first campaign has won N fights (-1 = the real profile)."), ECVF_Default);
#endif
}

void ARobotDuelHUD::DrawMenuCampaign(ARobotDuelGameMode* G)
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	MenuBackdrop(1.f);
	MenuRect(FLinearColor(0.01f, 0.015f, 0.02f, 0.78f), 0.f, 0.f, MDW, MDH);
	MenuHeader(TEXT("CAMPAIGN"), TEXT("A run of fights against bots. Your robot keeps its guns, upgrades, credits and damage from fight to fight; a loss ends the run. It pays experience and looks."), MDW - 284.f);
	if (D.Campaigns.IsEmpty()) { MenuText(TEXT("The data file has no campaigns."), 64.f, 140.f, KMute, 20.f); return; }

	const FRobotProfile& Profile = FRobotCampaign::Store(this);
	FRobotCampaignRun Run;
	bool bRun = FRobotCampaign::Read(D, Profile, Run);
#if !UE_BUILD_SHIPPING
	if (const int32 N = CampaignPreview.GetValueOnGameThread(); N >= 0 && D.Presets.Num() > 0)
	{
		Run = FRobotCampaignRun();
		Run.Campaign = D.Campaigns[0].Id;
		Run.Won = FMath::Clamp(N, 0, D.Campaigns[0].Fights.Num() - 1);
		Run.Preset = D.Presets[0].Name;
		Run.bCarry = Run.Won > 0;
		Run.Robot.Lo = D.Presets[0].Loadout;
		Run.Robot.Credits = 640;
		Run.Robot.Repair = 180;
		Run.Robot.Pilot = 0.7f;
		bRun = true;
	}
#endif
	if (bRun) CampaignSelection = FRobotCampaign::Find(D, Run.Campaign);
	CampaignSelection = FMath::Clamp(CampaignSelection, 0, D.Campaigns.Num() - 1);
	const FCampaignDef& C = D.Campaigns[CampaignSelection];
	const int32 Fights = C.Fights.Num();
	const int32 Best = Profile.Campaigns.FindRef(FRobotCampaign::BestKey(C.Id)), Done = Profile.Campaigns.FindRef(FRobotCampaign::DoneKey(C.Id));
	MenuText(FRobotLocale::Format(TEXT("BEST RUN  %d / %d"), FMath::Min(Best, Fights), Fights), MDW - 64.f, 34.f, Done > 0 ? KGreen : KInk, 24.f, 2);

	// ---- the fights of the run, the first at the top
	const float L = 64.f, Top = 128.f, ListW = FMath::Min(880.f, MDW * 0.46f), Gap = 6.f;
	const float RowH = FMath::Clamp((MDH - Top - 70.f - Gap * (Fights - 1)) / FMath::Max(1, Fights), 44.f, 96.f);
	const float NameY = RowH >= 60.f ? 10.f : 4.f, SubY = NameY + CampaignFont(20.f) * 1.2f;
	for (int32 I = 0; I < Fights; ++I)
	{
		const FCampaignFight& F = C.Fights[I];
		const float Y = Top + I * (RowH + Gap);
		const bool bWon = bRun && I < Run.Won, bNext = bRun ? I == Run.Won : I == 0;
		const FLinearColor State = bWon ? KGreen : bNext ? KAccent : KDim;
		MenuPanel(L, Y, ListW, RowH, bNext ? KFillSel : KFill, bNext ? FLinearColor(KAccent.R, KAccent.G, KAccent.B, 0.95f) : KEdge);
		MenuRect(State, L, Y, 5.f, RowH);
		MenuText(FString::Printf(TEXT("%02d"), I + 1), L + 20.f, Y + (RowH - CampaignFont(28.f) * 1.12f) * 0.5f, State, 28.f);
		const float TextW = ListW - 76.f - 170.f;
		MenuText(F.Name, L + 76.f, Y + NameY, bWon || bNext ? KInk : KMute, 20.f, 0, TextW);
		if (RowH >= 56.f) MenuText(FRobotCampaign::Describe(D, F), L + 76.f, Y + SubY, bNext ? KMute : KDim, 14.f, 0, TextW);
		MenuText(bWon ? TEXT("WON") : bNext ? TEXT("NEXT") : TEXT("AHEAD"), L + ListW - 18.f, Y + NameY + 2.f, State, 16.f, 2);
		if (RowH >= 56.f) MenuText(FRobotLocale::Format(TEXT("+%s XP"), *Number(F.Experience)), L + ListW - 18.f, Y + SubY, F.Rewards.IsEmpty() ? KMute : KAccent, 14.f, 2); // gold: the fight unlocks a look too
	}

	// ---- the right panel
	const float RX = L + ListW + 18.f, RW = FMath::Max(360.f, MDW - 64.f - RX), RY = Top, RH = MDH - 70.f - Top;
	MenuPanel(RX, RY, RW, RH, KFill, KEdge);
	MenuRect(bRun ? KAccent : KGreen, RX, RY, RW, 4.f);
	float Y = RY + 18.f;
	auto Fact = [&](const TCHAR* Label, const FRobotDisplay& Value, const FLinearColor& Col)
	{
		MenuText(Label, RX + 20.f, Y, KDim, 15.f);
		const TArray<FString> Lines = MenuWrapLines(FRobotLocale::Shown(Value), 16.f, RW - 210.f);
		for (int32 I = 0; I < FMath::Min(2, Lines.Num()); ++I) { MenuText(FRobotDisplay::Ready(Lines[I]), RX + 190.f, Y, Col, 16.f, 0, RW - 210.f); Y += CampaignFont(16.f) * 1.3f; }
		Y += CampaignFont(16.f) * 0.25f;
	};
	const bool bOnline = G->IsOnlineHost();
	const float By = RY + RH - 70.f;

	if (bRun)
	{
		const FCampaignFight& Next = C.Fights[FMath::Clamp(Run.Won, 0, Fights - 1)];
		const FRobotContractSetup Setup = FRobotCampaign::Setup(D, Next); // not S: that is the HUD's scale
		const FRobotRunRobot& R = Run.Robot;
		MenuText(FRobotLocale::Format(TEXT("RUN   |   FIGHT %d OF %d"), Run.Won + 1, Fights), RX + 20.f, Y, KAccent, 15.f, 0, RW - 40.f);
		Y += CampaignFont(15.f) * 1.5f;
		MenuText(C.Name, RX + 20.f, Y, KInk, 30.f, 0, RW - 40.f);
		Y += CampaignFont(30.f) * 1.4f;
		Fact(TEXT("YOUR ROBOT"), Run.bCarry ? FRobotDisplay::Ready(RobotLine(D, R.Lo)) : FRobotLocale::Format(TEXT("%s: a bare frame and the opening credits, as every war starts"), *FRobotLocale::Tr(Run.Preset)), KInk);
		if (Run.bCarry)
		{
			Fact(TEXT("CREDITS"), FRobotLocale::Format(TEXT("%s credits, kept for the next fight"), *Number(R.Credits)), KInk);
			Fact(TEXT("CONDITION"), R.Repair > 0 ? FRobotLocale::Format(TEXT("Damaged: a full repair costs %s credits"), *Number(R.Repair)) : FRobotDisplay(TEXT("Whole")), R.Repair > 0 ? KWarn : KGreen);
		}
		Y += 8.f;
		Fact(TEXT("NEXT FIGHT"), FRobotDisplay::Ready(FRobotLocale::Tr(Next.Name) + TEXT(". ")) + FRobotCampaign::Describe(D, Next), KInk);
		Fact(TEXT("ENEMY ROBOT"), D.Presets.IsValidIndex(Setup.EnemyPreset) ? FRobotDisplay(D.Presets[Setup.EnemyPreset].Name) : FRobotDisplay(TEXT("Random")), KInk);
		Fact(TEXT("ENEMY GEAR"), Setup.EnemyGear > 0 ? FRobotLocale::Format(TEXT("At least %s on everything the bots hold"), *FRobotLocale::Tr(FRobotContracts::GearName(D, Setup.EnemyGear))) : FRobotDisplay(TEXT("What the bots buy in the fight")), Setup.EnemyGear > 0 ? KAccent : KInk);
		Fact(TEXT("A WIN PAYS"), FRobotLocale::Format(TEXT("%s credits for the run now, %s XP when the run ends"), *Number(Next.Credits), *Number(Next.Experience)), KAccent);
		if (!Next.Desc.IsEmpty())
		{
			Y += 6.f;
			for (const FString& Line : MenuWrapLines(FRobotLocale::Tr(Next.Desc), 15.f, RW - 40.f)) { if (Y > By - 70.f) break; MenuText(FRobotDisplay::Ready(Line), RX + 20.f, Y, KMute, 15.f, 0, RW - 40.f); Y += CampaignFont(15.f) * 1.3f; }
		}

		// leave the run, asked twice
		const bool bAsk = GetWorld()->GetRealTimeSeconds() - CampaignAbandonAsk < 6.;
		const float Ay = By - 62.f;
		if (bAsk)
		{
			MenuPanel(RX + 20.f, Ay, RW - 40.f, 50.f, FLinearColor(0.1f, 0.13f, 0.17f, 0.94f), FLinearColor(KWarn.R, KWarn.G, KWarn.B, 0.8f));
			MenuText(TEXT("End the run now? It pays what it has won so far."), RX + 36.f, Ay + 14.f, KInk, 17.f, 0, RW - 330.f);
			MenuButton(RX + RW - 272.f, Ay + 6.f, 120.f, 38.f, TEXT("End run"), TEXT("menu_campaign_abandon"), 1, 0, false, true, 17.f);
			MenuButton(RX + RW - 144.f, Ay + 6.f, 120.f, 38.f, TEXT("Keep going"), TEXT("menu_campaign_abandon"), 0, 0, false, true, 17.f);
		}
		else MenuButton(RX + 20.f, Ay, 220.f, 44.f, TEXT("End the run"), TEXT("menu_campaign_abandon"), 1, 2, false, !Run.bInFight && !bOnline, 17.f);

		const bool bCanRepair = Run.bCarry && R.Repair > 0 && R.Credits > 0 && !Run.bInFight && !bOnline;
		const float RepW = FMath::Min(380.f, RW * 0.45f);
		// English here: the button translates its label when it draws it
		const FString RepairLabel = !Run.bCarry || R.Repair <= 0 ? FString(TEXT("NOTHING TO REPAIR"))
			: R.Credits >= R.Repair ? FString::Printf(TEXT("REPAIR  %s CR."), *Number(R.Repair))
			: R.Credits > 0 ? FString::Printf(TEXT("REPAIR PART  %s CR."), *Number(R.Credits)) : FString(TEXT("NO CREDITS TO REPAIR"));
		MenuButton(RX + 20.f, By, RepW, 50.f, RepairLabel, TEXT("menu_campaign_repair"), 0, 0, false, bCanRepair, 20.f);
		const float Sx = RX + 20.f + RepW + 18.f;
		MenuButton(Sx, By, RX + RW - 20.f - Sx, 50.f, bOnline ? TEXT("OFFLINE ONLY") : TEXT("NEXT FIGHT"), TEXT("menu_campaign_next"), 0, 1, !Run.bInFight && !bOnline, !Run.bInFight && !bOnline, 24.f);
		MenuText(TEXT("Enter starts the next fight, R repairs, Esc goes back. The run waits here if you quit the game."), L, MDH - 30.f, KDim, 14.f, 0, ListW);
	}
	else
	{
		MenuText(D.Campaigns.Num() > 1 ? FRobotLocale::Format(TEXT("CAMPAIGN %d OF %d"), CampaignSelection + 1, D.Campaigns.Num()) : FRobotDisplay(TEXT("NO RUN OPEN")), RX + 20.f, Y, KGreen, 15.f, 0, RW - 40.f);
		Y += CampaignFont(15.f) * 1.5f;
		MenuText(C.Name, RX + 20.f, Y, KInk, 30.f, 0, RW - 40.f);
		Y += CampaignFont(30.f) * 1.4f;
		for (const FString& Line : MenuWrapLines(FRobotLocale::Tr(C.Desc), 16.f, RW - 40.f)) { MenuText(FRobotDisplay::Ready(Line), RX + 20.f, Y, KMute, 16.f, 0, RW - 40.f); Y += CampaignFont(16.f) * 1.3f; }
		Y += 10.f;
		int32 Xp = C.Experience;
		for (const FCampaignFight& F : C.Fights) Xp += F.Experience;
		Fact(TEXT("FIGHTS"), FRobotLocale::Format(TEXT("%d wars on the large maps; a loss ends the run"), Fights), KInk);
		Fact(TEXT("YOUR GEAR"), TEXT("A bare frame and the opening credits in the first fight; after that, what you kept"), KInk);
		Fact(TEXT("REPAIR"), FMath::IsNearlyEqual(C.RepairPrice, 1.f) ? FRobotDisplay(TEXT("Between fights, at the war's own repair price")) : FRobotLocale::Format(TEXT("Between fights, at %.1f times the war's repair price"), C.RepairPrice), KInk);
		Fact(TEXT("WHOLE RUN"), FRobotLocale::Format(TEXT("%s XP and %d cosmetics, paid when the run ends"), *Number(Xp), RewardCount(C)), KAccent);
		Fact(TEXT("RECORD"), FRobotLocale::Format(TEXT("Best run %d of %d fights. Runs won: %d"), FMath::Min(Best, Fights), Fights, Done), KInk);
		if (G->CampaignNotice.Num() > 0)
		{
			Y += 6.f;
			MenuText(TEXT("LAST RUN"), RX + 20.f, Y, KDim, 15.f);
			Y += CampaignFont(15.f) * 1.4f;
			for (const FString& Line : G->CampaignNotice) { if (Y > By - 60.f) break; MenuText(Line, RX + 20.f, Y, Line.StartsWith(TEXT("Unlocked")) || Line.StartsWith(TEXT("+")) ? KAccent : KMute, 15.f, 0, RW - 40.f); Y += CampaignFont(15.f) * 1.3f; }
		}

		// your robot and the start button
		const float Arrow = 46.f, RobotW = FMath::Min(360.f, RW * 0.42f);
		MenuText(TEXT("YOUR ROBOT"), RX + 20.f, By - CampaignFont(14.f) * 1.4f, KDim, 14.f);
		MenuButton(RX + 20.f, By, Arrow, 50.f, TEXT("<"), TEXT("menu_campaign_robot"), -1, 0, false, !bOnline, 21.f);
		MenuPanel(RX + 20.f + Arrow + 4.f, By, RobotW - Arrow * 2.f - 8.f, 50.f, FLinearColor(0.02f, 0.03f, 0.04f, 0.7f), KEdge);
		MenuText(G->PresetLabel(G->PlayerPreset), RX + 20.f + RobotW * 0.5f, By + (50.f - CampaignFont(20.f) * 1.12f) * 0.5f, KInk, 20.f, 1, RobotW - Arrow * 2.f - 20.f);
		MenuButton(RX + 20.f + RobotW - Arrow, By, Arrow, 50.f, TEXT(">"), TEXT("menu_campaign_robot"), 1, 0, false, !bOnline, 21.f);
		const float Sx = RX + 20.f + RobotW + 18.f;
		MenuButton(Sx, By, RX + RW - 20.f - Sx, 50.f, bOnline ? TEXT("OFFLINE ONLY") : TEXT("START RUN"), TEXT("menu_campaign_start"), CampaignSelection, 1, !bOnline, !bOnline, 24.f);
		MenuText(D.Campaigns.Num() > 1 ? TEXT("Up and Down choose a campaign, Left and Right your robot, Enter starts a run, Esc goes back.") : TEXT("Left and Right choose your robot, Enter starts a run, Esc goes back."), L, MDH - 30.f, KDim, 14.f, 0, ListW);
	}
	G->MenuCamShift = 0.17f;
}

void ARobotDuelHUD::CampaignKeys(ARobotPlayerController* PC, ARobotDuelGameMode* G, int32 DirX, int32 DirY, bool bGo)
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	if (!G || D.Campaigns.IsEmpty()) return;
	FRobotCampaignRun Run;
	const bool bRun = FRobotCampaign::Read(D, FRobotCampaign::Store(this), Run);
	if (!bRun)
	{
		if (DirY) CampaignSelection = (FMath::Clamp(CampaignSelection, 0, D.Campaigns.Num() - 1) + DirY + D.Campaigns.Num()) % D.Campaigns.Num();
		if (DirX) MenuAction(TEXT("menu_campaign_robot"), DirX);
		if (bGo) MenuAction(TEXT("menu_campaign_start"), CampaignSelection);
		return;
	}
	if (PC && PC->WasInputKeyJustPressed(EKeys::R)) MenuAction(TEXT("menu_campaign_repair"), 0);
	if (bGo) MenuAction(TEXT("menu_campaign_next"), 0);
}
