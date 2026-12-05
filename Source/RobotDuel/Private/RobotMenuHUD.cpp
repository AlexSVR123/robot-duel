// Main menu, drawn with the Canvas like the rest of the HUD.
//
//   Home       Play, Play with friends, Workshop, Settings, Quit.
//   Play       match setup in three fixed blocks (mode, map, rules) on the left, the robots on the right and the
//              robot being edited on show between them. Nothing here changes size when a choice changes.
//   Online     the public lobbies on Steam, host on Steam (public or friends-only) / by IP, or join by address.
//              A hosted lobby lives in the Play page's Lobby tab.
//   Workshop   the weapon lab, the experimental switches and the test duel (RobotTestDuel.cpp, docs/TACTICS.md).
//   Codex      the fusion tree and what this pilot has built (RobotCodexHUD.cpp).
//   Hangar     mastery of every frame and gun, and the cosmetics worn on each (RobotHangarHUD.cpp).
//   Contracts  the ladder of bot fights and the weekly contracts (RobotContractsHUD.cpp).
//
// Everything is laid out in design units: a 1920 x 1080 sheet fitted inside the screen (MU pixels per unit), wider or
// taller screens simply get more room (MDW x MDH). Text is sized in the same units, wraps instead of being cut, and
// only shrinks as a last resort. Buttons reuse the existing actions (mode, map, step, start, net*...) so the player
// controller and the review commands keep working; page changes use "menu_*" actions handled in MenuAction.
#include "RobotDuelHUD.h"
#include "RobotArenaLayout.h"
#include "RobotCampaign.h"
#include "RobotLocale.h"
#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotOnline.h"
#include "RobotVideoSettings.h"
#include "RobotControlHints.h"
#include "RobotWeaponRange.h"
#include "RobotWeaponIcons.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "ImageUtils.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

namespace
{
	const FLinearColor MFill(0.03f, 0.04f, 0.05f, 0.86f);
	const FLinearColor MFillHi(0.1f, 0.13f, 0.17f, 0.94f);
	const FLinearColor MEdge(0.4f, 0.47f, 0.53f, 0.38f);
	const FLinearColor MMute(0.66f, 0.71f, 0.75f);
	const FLinearColor MDim(0.42f, 0.46f, 0.5f);
	const FLinearColor MInk(0.93f, 0.95f, 0.96f);
	const FLinearColor MDark(0.05f, 0.05f, 0.05f);
	const FLinearColor MWarn(0.95f, 0.76f, 0.19f);
	const FLinearColor MAccent(0.9f, 0.68f, 0.14f);
	const FLinearColor MBlue(0.33f, 0.62f, 0.9f);
	const FLinearColor MRed(0.9f, 0.4f, 0.3f);
	const FLinearColor MTeal(0.16f, 0.3f, 0.4f, 0.95f);

	enum { PageHome, PagePlay, PageFriends, PageWorkshop, PageCodex, PageHangar, PageContracts, PageCampaign };
	/** Rows of the home screen, QUIT last. */
	constexpr int32 HomeRows = 9;
	enum { TabLoadout, TabGear, TabLobby };
	/** Keyboard focus on the Play page, in reading order. */
	enum { FSize, FPilot, FMap, FObjective, FRounds, FEnemyAI, FAllyAI, FBlue, FRed, FBlueGear, FRedGear, FBlueFusion, FRedFusion, FStart };

	const TCHAR* MapNames[] = { TEXT("Arena"), TEXT("Salvage Yard"), TEXT("Sunshine City"), TEXT("Village"), TEXT("Frostpeak Pass"), TEXT("Cinderwake"), TEXT("Coral Cove"), TEXT("MARS 2230") };
	const TCHAR* MapTexts[] = {
		TEXT("A small ring for a straight fight. No shops, no respawns."),
		TEXT("An industrial yard with cover everywhere. Earn credits, buy upgrades in the shops, respawn."),
		TEXT("Sunny streets round a park. Holding the main road pays the most."),
		TEXT("A real village. Houses fall down when they are hit hard enough."),
		TEXT("A snowy mountain pass. The weather turns and hides the high ground."),
		TEXT("Desert round the wreck of an alien ship. Sandstorms roll through."),
		TEXT("A tropical lagoon with beaches and a temple. Squalls pass over."),
		TEXT("A crater mine under a mass driver. Dust fronts cross the largest map.") };
	/** Fallback picture for a map without a thumbnail file: sky and ground colour. */
	const FLinearColor MapSky[] = { FLinearColor(0.2f, 0.23f, 0.27f), FLinearColor(0.3f, 0.32f, 0.36f), FLinearColor(0.36f, 0.55f, 0.8f), FLinearColor(0.45f, 0.6f, 0.75f), FLinearColor(0.62f, 0.7f, 0.78f), FLinearColor(0.75f, 0.6f, 0.4f), FLinearColor(0.3f, 0.65f, 0.85f), FLinearColor(0.6f, 0.36f, 0.25f) };
	const FLinearColor MapGround[] = { FLinearColor(0.34f, 0.32f, 0.28f), FLinearColor(0.25f, 0.23f, 0.2f), FLinearColor(0.3f, 0.45f, 0.22f), FLinearColor(0.35f, 0.42f, 0.2f), FLinearColor(0.85f, 0.88f, 0.92f), FLinearColor(0.7f, 0.52f, 0.3f), FLinearColor(0.85f, 0.78f, 0.55f), FLinearColor(0.45f, 0.2f, 0.12f) };

	const FMapDef& MapDefOf(const FRobotDuelData& D, int32 M)
	{
		switch (M)
		{
		case 1: return D.WarMap; case 2: return D.CityMap; case 3: return D.VillageMap; case 4: return D.WinterMap;
		case 5: return D.DesertMap; case 6: return D.TropicalMap; case 7: return D.MarsMap; default: return D.Arena;
		}
	}

	int32 SizeOf(ERobotMatchMode M) { return M == ERobotMatchMode::Team5v5 || M == ERobotMatchMode::Team5v5Watch ? 2 : M == ERobotMatchMode::Team3v3 || M == ERobotMatchMode::Team3v3Watch ? 1 : 0; }
	ERobotMatchMode ModeOf(int32 Size, bool bWatch)
	{
		if (Size == 2) return bWatch ? ERobotMatchMode::Team5v5Watch : ERobotMatchMode::Team5v5;
		if (Size == 1) return bWatch ? ERobotMatchMode::Team3v3Watch : ERobotMatchMode::Team3v3;
		return bWatch ? ERobotMatchMode::Watch : ERobotMatchMode::VsAI;
	}

	FString SetupSummary(const ARobotDuelGameMode* G)
	{
		const int32 N = G->TeamSize();
		const FString Map = FRobotLocale::Tr(MapNames[FMath::Clamp(G->MapChoice(), 0, 7)]);
		const FString Rule = FRobotLocale::Tr(G->IsSectorControl() ? TEXT("Sector Control") : TEXT("Elimination"));
		const FRobotDisplay Line = G->IsWatchMode()
			? FRobotLocale::Format(TEXT("%d vs %d AI   |   %s   |   %s"), N, N, *Map, *Rule)
			: FRobotLocale::Format(TEXT("%d vs %d   |   %s   |   %s"), N, N, *Map, *Rule);
		return Line.Text;
	}

	/** The Play page rows that can take the keyboard right now. */
	TArray<int32> PlayItems(const ARobotDuelGameMode* G, int32 Tab)
	{
		TArray<int32> Out = { FSize, FPilot, FMap };
		if (G->bLargeMap) { Out.Add(FObjective); if (!G->IsSectorControl()) Out.Add(FRounds); }
		Out.Add(FEnemyAI);
		if (G->IsWatchMode() || G->IsTeamBattle()) Out.Add(FAllyAI);
		if (Tab != TabLobby) Out.Append({ FBlue, FRed });
		if (Tab == TabGear && !G->bLargeMap) Out.Append({ FBlueGear, FRedGear, FBlueFusion, FRedFusion });
		Out.Add(FStart);
		return Out;
	}

	bool CoreArmorOn()
	{
		const auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("rd.CoreDynamicArmor"));
		return V && V->GetInt() != 0;
	}
}

namespace {
float MenuFont(float Px) { return Px * (Px >= 32.f ? 1.f : FMath::Clamp(FRobotVideo::Get().HudTextScale, .8f, 1.4f)); }
float MenuLine(float Px,float Base) {return FMath::Max(Base, MenuFont(Px)*1.25f);}
}
// ------------------------------------------------------------------ drawing helpers (design units)

void ARobotDuelHUD::MenuRect(const FLinearColor& Col, float X, float Y, float W, float H)
{
	DrawRect(Col, X * MU, Y * MU, W * MU, H * MU);
}

void ARobotDuelHUD::MenuPanel(float X, float Y, float W, float H, const FLinearColor& Fill, const FLinearColor& Edge)
{
	MenuRect(Fill, X, Y, W, H);
	const float T = FMath::Max(1.f, FMath::RoundToFloat(MU)) / MU;
	MenuRect(Edge, X, Y, W, T); MenuRect(Edge, X, Y + H - T, W, T); MenuRect(Edge, X, Y, T, H); MenuRect(Edge, X + W - T, Y, T, H);
}

bool ARobotDuelHUD::MenuHot(float X, float Y, float W, float H) const
{
	return Hovered(X * MU, Y * MU, W * MU, H * MU);
}

FHudButton& ARobotDuelHUD::MenuHit(float X, float Y, float W, float H, FName Action, int32 Arg, bool bEnabled)
{
	return AddButton(X * MU, Y * MU, W * MU, H * MU, Action, Arg, bEnabled);
}

float ARobotDuelHUD::MenuText(const FRobotDisplay& Line, float X, float Y, const FLinearColor& Col, float Px, int32 Align, float MaxW, bool bLarge)
{
	UFont* F = GEngine->GetMediumFont(); // the large engine font is a bitmap and blurs when scaled up
	float Bw = 0.f, Bh = 0.f;
	GetTextSize(TEXT("Ag"), Bw, Bh, F, 1.f);
	float Sc = MenuFont(Px) * MU / FMath::Max(Bh, 1.f);
	const FString Local = FRobotLocale::Shown(Line);
	float Tw = 0.f, Th = 0.f;
	GetTextSize(Local, Tw, Th, F, Sc);
	if (MaxW > 0.f && Tw > MaxW * MU) { Sc *= MaxW * MU / Tw; GetTextSize(Local, Tw, Th, F, Sc); } // last resort: smaller, never cut
	float Sx = X * MU;
	if (Align == 1) Sx -= Tw * 0.5f; else if (Align == 2) Sx -= Tw;
	const float Sy = Y * MU, Off = FMath::Max(1.f, 1.5f * MU);
	DrawText(Local, FLinearColor(0.f, 0.f, 0.f, 0.7f * Col.A), Sx + Off, Sy + Off, F, Sc);
	DrawText(Local, Col, Sx, Sy, F, Sc);
	return Tw / MU;
}

float ARobotDuelHUD::MenuMeasure(const FRobotDisplay& Line, float Px) const
{
	UFont* F = GEngine ? GEngine->GetMediumFont() : nullptr;
	if (!F) return 0.f;
	float Bw = 0.f, Bh = 0.f;
	GetTextSize(TEXT("Ag"), Bw, Bh, F, 1.f);
	const float Sc = MenuFont(Px) * MU / FMath::Max(Bh, 1.f);
	float Tw = 0.f, Th = 0.f;
	GetTextSize(FRobotLocale::Shown(Line), Tw, Th, F, Sc);
	return Tw / FMath::Max(MU, 0.001f);
}

TArray<FString> ARobotDuelHUD::MenuWrapLines(const FString& Str, float Px, float MaxW)
{
	UFont* F = GEngine->GetMediumFont();
	float Bw = 0.f, Bh = 0.f;
	GetTextSize(TEXT("Ag"), Bw, Bh, F, 1.f);
	const float Sc = MenuFont(Px) * MU / FMath::Max(Bh, 1.f);
	TArray<FString> Words, Lines;
	Str.ParseIntoArray(Words, TEXT(" "), true);
	FString Line;
	for (const FString& Word : Words)
	{
		const FString Try = Line.IsEmpty() ? Word : Line + TEXT(" ") + Word;
		float Tw = 0.f, Th = 0.f;
		GetTextSize(Try, Tw, Th, F, Sc);
		if (Tw > MaxW * MU && !Line.IsEmpty()) { Lines.Add(Line); Line = Word; }
		else Line = Try;
	}
	if (!Line.IsEmpty()) Lines.Add(Line);
	return Lines;
}

float ARobotDuelHUD::MenuWrap(const FRobotDisplay& Line, float X, float Y, float W, const FLinearColor& Col, float Px, float LineH)
{
	LineH = MenuLine(Px, LineH > 0.f ? LineH : Px * 1.25f);
	const FString Local = FRobotLocale::Shown(Line);
	for (const FString& Row : MenuWrapLines(Local, Px, W)) { MenuText(FRobotDisplay::Ready(Row), X, Y, Col, Px, 0, W); Y += LineH; }
	return Y;
}

void ARobotDuelHUD::MenuButton(float X, float Y, float W, float H, const FString& Label, FName Action, int32 Arg, int32 Style, bool bFocus, bool bEnabled, float Px)
{
	const bool bHot = bEnabled && MenuHot(X, Y, W, H);
	FLinearColor Fill = Style == 1 ? FLinearColor(MAccent.R, MAccent.G, MAccent.B, 0.96f) : Style == 2 ? FLinearColor(0.1f, 0.12f, 0.14f, 0.8f) : FLinearColor(0.13f, 0.16f, 0.19f, 0.94f);
	if (!bEnabled) Fill = FLinearColor(0.09f, 0.1f, 0.11f, 0.7f);
	else if (bHot) { Fill = FMath::Lerp(Fill, FLinearColor::White, Style == 1 ? 0.22f : 0.14f); Fill.A = 0.97f; }
	MenuPanel(X, Y, W, H, Fill, bHot ? FLinearColor(1.f, 1.f, 1.f, 0.6f) : MEdge);
	if (bFocus) { const float O = 3.f; MenuPanel(X - O, Y - O, W + O * 2.f, H + O * 2.f, FLinearColor(0.f, 0.f, 0.f, 0.f), FLinearColor(1.f, 1.f, 1.f, 0.8f)); }
	MenuText(Label, X + W * 0.5f, Y + (H - MenuFont(Px) * 1.12f) * 0.5f, !bEnabled ? MDim : Style == 1 ? MDark : MInk, Px, 1, W - 16.f);
	MenuHit(X, Y, W, H, Action, Arg, bEnabled);
}

void ARobotDuelHUD::MenuCard(float X, float Y, float W, float H, const FString& Title, const FRobotDisplay& Sub, bool bSelected, bool bFocus, FName Action, int32 Arg, bool bEnabled)
{
	const bool bHot = bEnabled && MenuHot(X, Y, W, H);
	FLinearColor Fill = bSelected ? MFillHi : MFill;
	if (bHot) Fill = FMath::Lerp(Fill, FLinearColor(0.3f, 0.35f, 0.4f, 0.95f), 0.35f);
	MenuPanel(X, Y, W, H, Fill, bSelected ? FLinearColor(MAccent.R, MAccent.G, MAccent.B, 0.9f) : MEdge);
	if (bSelected) MenuRect(MAccent, X, Y, 5.f, H);
	if (bSelected && bFocus) MenuPanel(X - 3.f, Y - 3.f, W + 6.f, H + 6.f, FLinearColor(0.f, 0.f, 0.f, 0.f), FLinearColor(1.f, 1.f, 1.f, 0.8f));
	MenuText(Title, X + 16.f, Y + 11.f, !bEnabled ? MDim : bSelected ? MInk : FLinearColor(0.8f, 0.84f, 0.87f), 23.f, 0, W - 28.f);
	MenuWrap(Sub, X + 16.f, Y + 14.f + MenuFont(23.f), W - 28.f, bEnabled ? MMute : MDim, 15.f, 18.f);
	MenuHit(X, Y, W, H, Action, Arg, bEnabled);
}

void ARobotDuelHUD::MenuStepper(float X, float Y, float W, float H, const FString& Label, const FLinearColor& LabelCol, const FRobotDisplay& Value, const FString& Note, ERobotMenuRow Row, bool bFocus, bool bEnabled, float LabelW)
{
	const float RowH = 42.f, Arrow = 42.f;
	const bool bBoxed = !Label.IsEmpty();
	if (bBoxed)
	{
		MenuPanel(X, Y, W, H, bFocus ? MFillHi : MFill, bFocus ? FLinearColor(MAccent.R, MAccent.G, MAccent.B, 0.85f) : MEdge);
		MenuRect(bEnabled ? LabelCol : MDim, X, Y, 4.f, H);
	}
	const float Ry = Note.IsEmpty() ? Y + (H - RowH) * 0.5f : Y + 8.f;
	if (bBoxed) MenuText(Label, X + 16.f, Ry + 10.f, bEnabled ? LabelCol : MDim, 19.f, 0, LabelW - 22.f);
	const float Vx = bBoxed ? X + LabelW : X, Vw = (bBoxed ? X + W - 10.f : X + W) - Vx;
	for (int32 k = 0; k < 2; ++k)
	{
		const float Ax = k == 0 ? Vx : Vx + Vw - Arrow;
		const bool bHot = bEnabled && MenuHot(Ax, Ry, Arrow, RowH);
		MenuRect(!bEnabled ? FLinearColor(0.1f, 0.11f, 0.12f, 0.6f) : bHot ? FLinearColor(0.34f, 0.4f, 0.46f, 0.97f) : FLinearColor(0.17f, 0.2f, 0.24f, 0.94f), Ax, Ry, Arrow, RowH);
		MenuText(k == 0 ? TEXT("<") : TEXT(">"), Ax + Arrow * 0.5f, Ry + 9.f, bEnabled ? MInk : MDim, 21.f, 1);
		FHudButton& B = MenuHit(Ax, Ry, Arrow, RowH, TEXT("step"), k == 0 ? -1 : 1, bEnabled);
		B.Row = Row;
	}
	if (!bBoxed && bFocus) MenuPanel(Vx + Arrow + 4.f, Ry, Vw - Arrow * 2.f - 8.f, RowH, FLinearColor(0.f, 0.f, 0.f, 0.f), FLinearColor(MAccent.R, MAccent.G, MAccent.B, 0.85f));
	MenuText(Value, Vx + Vw * 0.5f, Ry + 9.f, bEnabled ? MInk : MDim, 21.f, 1, Vw - Arrow * 2.f - 14.f);
	if (!Note.IsEmpty()) MenuWrap(Note, X + 16.f, Ry + RowH + 7.f, W - 30.f, MMute, 15.f, 18.f);
}

void ARobotDuelHUD::MenuBackdrop(float Strength)
{
	// darken the left of the scene so the columns read over any map
	const int32 Strips = 160;
	const float Span = MDW * 0.6f;
	for (int32 i = 0; i < Strips; ++i)
	{
		const float K = 1.f - float(i) / Strips;
		{ const float X0 = FMath::FloorToFloat(i * Span * MU / Strips), X1 = FMath::FloorToFloat((i + 1) * Span * MU / Strips); DrawRect(FLinearColor(0.01f, 0.015f, 0.02f, 0.8f * Strength * K * K), X0, 0.f, X1 - X0, Canvas->ClipY); } // whole pixels: no seams
	}
}

void ARobotDuelHUD::MenuHeader(const FString& Title, const FString& Sub, float SubW)
{
	MenuButton(64.f, 30.f, 130.f, 46.f, TEXT("<  Back"), TEXT("menu_page"), PageHome, 2, false, true, 19.f);
	MenuText(Title, 218.f, 24.f, MInk, 52.f, 0, 0.f, true);
	if (!Sub.IsEmpty())
	{
		if (SubW > 0.f) MenuWrap(Sub, 220.f, 76.f, SubW, MWarn, 16.f, 20.f);
		else MenuText(Sub, 220.f, 76.f, MWarn, 16.f);
	}
}

void ARobotDuelHUD::MenuLoadThumbs()
{
	if (bMenuThumbsLoaded) return;
	bMenuThumbsLoaded = true;
	MenuThumbs.SetNum(ARobotDuelGameMode::MapChoices);
	for (int32 m = 0; m < ARobotDuelGameMode::MapChoices; ++m)
	{
		const FString File = FPaths::ProjectContentDir() / FString::Printf(TEXT("Data/MenuMaps/map%d.png"), m);
		if (IFileManager::Get().FileExists(*File)) MenuThumbs[m] = FImageUtils::ImportFileAsTexture2D(File);
	}
}

void ARobotDuelHUD::DrawMenuRobotTag(ARobotDuelGameMode* G, float CenterX, float Bottom)
{
	const ARobotPawn* Show = nullptr;
	for (const ARobotPawn* R : G->Robots) if (R && R->Team == G->MenuShowTeam) { Show = R; break; }
	if (!Show) return;
	const bool bWatch = G->IsWatchMode();
	const FString Who = Show->Team == 0 ? (bWatch ? TEXT("BLUE ROBOT") : G->IsTeamBattle() ? TEXT("YOUR TEAM'S ROBOT") : TEXT("YOUR ROBOT")) : (bWatch ? TEXT("RED ROBOT") : G->IsTeamBattle() ? TEXT("ENEMY TEAM'S ROBOT") : TEXT("ENEMY ROBOT"));
	const float W = 340.f, H = 110.f, X = CenterX - W * 0.5f, Y = Bottom - H;
	const FLinearColor Col = Show->Team == 0 ? MBlue : MRed;
	MenuPanel(X, Y, W, H, FLinearColor(0.02f, 0.03f, 0.04f, 0.78f), FLinearColor(Col.R, Col.G, Col.B, 0.8f));
	MenuRect(Col, X, Y, W, 4.f);
	MenuText(Who, CenterX, Y + 10.f, Col, 15.f, 1, W - 20.f);
	// a garage robot on show goes by its own name, as typed (RobotGarage.h)
	const FRobotDisplay ShowName = Show->Team == 0 && !bWatch && !Show->Look().Robot.IsEmpty() ? FRobotDisplay::Ready(Show->Look().Robot) : FRobotDisplay(Show->RobotName);
	MenuText(ShowName, CenterX, Y + 12.f + MenuFont(15.f), MInk, 26.f, 1, W - 20.f);
	MenuText(FString::Printf(TEXT("%.0f t   |   %.1f m/s"), Show->Stats.Mass, Show->Stats.Speed), CenterX, Y + 16.f + MenuFont(15.f) + MenuFont(26.f), MMute, 15.f, 1, W - 20.f);
}

// ------------------------------------------------------------------ pages

void ARobotDuelHUD::DrawMenu(ARobotDuelGameMode* G)
{
	if (bMenuHidden) return;
	MU = FMath::Max(0.1f, FMath::Min(Canvas->ClipX / 1920.f, Canvas->ClipY / 1080.f));
	MDW = Canvas->ClipX / MU;
	MDH = Canvas->ClipY / MU;
	if (G->MenuEntries != MenuSeenEntries)
	{
		// the game opens on the home screen; coming back from a match returns to the setup that was played
		MenuSeenEntries = G->MenuEntries;
		if (G->IsOnlineHost()) { MenuPage = PagePlay; MenuTab = TabLobby; }
		else MenuPage = G->MenuEntries <= 1 ? PageHome : G->bMenuOpenContracts ? PageContracts : G->bMenuOpenCampaign ? PageCampaign : PagePlay; // back from a contract or a campaign fight: its page
		MenuFocusItem = FStart;
		G->bMenuOpenContracts = false;
		G->bMenuOpenCampaign = false;
	}
	if (G->IsOnlineHost() && MenuPage == PageFriends) { MenuPage = PagePlay; MenuTab = TabLobby; }
	if (MenuTab == TabLobby && !G->IsOnlineHost()) MenuTab = TabLoadout;
	MenuLoadThumbs();
	if (MenuPage != PageHangar) HangarLeave(G); // the hangar borrows the robot on show
	// MenuFont applies the saved text scale; panel/hit geometry stays in design units.
	switch (MenuPage)
	{
	case PagePlay: DrawMenuPlay(G); break;
	case PageFriends: DrawMenuFriends(G); break;
	case PageWorkshop: DrawMenuWorkshop(G); break;
	case PageCodex: DrawMenuCodex(G); break;
	case PageHangar: DrawMenuHangar(G); break;
	case PageContracts: DrawMenuContracts(G); break;
	case PageCampaign: DrawMenuCampaign(G); break;
	default: DrawMenuHome(G); break;
	}
	DrawMenuNotice();
}

void ARobotDuelHUD::DrawMenuNotice()
{
	// Why an online match ended (the host left, the host removed you, the connection dropped), over whatever page
	// the menu came back to. It takes every click until it is closed.
	URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(this);
	if (!On || On->Notice.IsEmpty()) return;
	MenuRect(FLinearColor(0.f, 0.f, 0.f, 0.62f), 0.f, 0.f, MDW, MDH);
	MenuHit(0.f, 0.f, MDW, MDH, TEXT("netnotice"));
	const float W = 760.f, X = (MDW - W) * 0.5f;
	const float TextH = MenuWrapLines(FRobotLocale::Tr(On->Notice), 22.f, W - 64.f).Num() * MenuLine(22.f, 28.f);
	const float H = 84.f + TextH + 88.f, Y = (MDH - H) * 0.5f;
	MenuPanel(X, Y, W, H, FLinearColor(0.04f, 0.05f, 0.06f, 0.98f), FLinearColor(MWarn.R, MWarn.G, MWarn.B, 0.85f));
	MenuRect(MWarn, X, Y, W, 5.f);
	MenuText(TEXT("ONLINE PLAY"), X + 32.f, Y + 26.f, MWarn, 24.f);
	MenuWrap(On->Notice, X + 32.f, Y + 76.f, W - 64.f, MInk, 22.f, 28.f);
	MenuButton(X + W - 32.f - 180.f, Y + H - 72.f, 180.f, 48.f, TEXT("OK"), TEXT("netnotice"), 0, 1, true, true, 20.f);
}

void ARobotDuelHUD::DrawMenuHome(ARobotDuelGameMode* G)
{
	MenuBackdrop(1.f);
	const float X = 96.f;
	MenuText(TEXT("ROBOT DUEL"), X, 96.f, MInk, 104.f, 0, 0.f, true);
	MenuRect(MAccent, X + 4.f, 214.f, 210.f, 6.f);
	MenuText(TEXT("Modular mech combat"), X + 4.f, 236.f, MMute, 26.f);

	const bool bHost = G->IsOnlineHost();
	const double Now = GetWorld()->GetRealTimeSeconds();
	const bool bAsk = Now - MenuQuitAsk < 6.;
	const TCHAR* Labels[] = { TEXT("PLAY"), TEXT("CAMPAIGN"), TEXT("CONTRACTS"), bHost ? TEXT("ONLINE LOBBY") : TEXT("PLAY ONLINE"), TEXT("WORKSHOP"), TEXT("CODEX"), TEXT("HANGAR"), TEXT("SETTINGS"), TEXT("QUIT") };
	const TCHAR* Subs[] = { TEXT("Duels and team battles against the AI"), TEXT("A run of bot fights; your robot keeps what it earns"), TEXT("A ladder of bot fights and weekly contracts"), bHost ? TEXT("You are hosting: seats, invites, start") : TEXT("Find a public lobby, or host and join with friends"), TEXT("Weapon lab and experiments"), TEXT("The fusion tree and what you have built"), TEXT("Mastery, paint, skins, banner and title"), TEXT("Picture, display, controls and sound"), TEXT("") };
	static_assert(UE_ARRAY_COUNT(Labels) == HomeRows && UE_ARRAY_COUNT(Subs) == HomeRows, "one label and one line per home row");
	const int32 QuitRow = HomeRows - 1;
	// the rows give up a little height when the screen is short, so the last-setup line under them stays on it
	const float Bw = 480.f, Gap = 8.f, Bh = FMath::Clamp((MDH - 312.f - 54.f - 64.f - Gap * QuitRow) / QuitRow, 54.f, 68.f);
	float Y = 312.f;
	for (int32 i = 0; i <= QuitRow; ++i)
	{
		const float H = i == QuitRow ? 54.f : Bh;
		if (i == QuitRow && bAsk)
		{
			MenuPanel(X, Y, Bw, H, MFillHi, FLinearColor(MWarn.R, MWarn.G, MWarn.B, 0.8f));
			MenuText(TEXT("Quit the game?"), X + 24.f, Y + 16.f, MInk, 22.f);
			MenuButton(X + Bw - 232.f, Y + 8.f, 108.f, H - 16.f, TEXT("Quit"), TEXT("quit"), 0, 1, false, true, 19.f);
			MenuButton(X + Bw - 116.f, Y + 8.f, 108.f, H - 16.f, TEXT("Stay"), TEXT("menu_quit"), 0, 0, false, true, 19.f);
			Y += H + Gap;
			break;
		}
		const bool bHot = MenuHot(X, Y, Bw, H), bPrimary = i == 0, bSel = MenuHomeSel == i;
		FLinearColor Fill = bPrimary ? FLinearColor(MAccent.R, MAccent.G, MAccent.B, 0.96f) : MFill;
		if (bHot) { Fill = FMath::Lerp(Fill, bPrimary ? FLinearColor::White : FLinearColor(0.3f, 0.35f, 0.4f, 0.95f), bPrimary ? 0.2f : 0.4f); Fill.A = 0.96f; }
		MenuPanel(X, Y, Bw, H, Fill, bHot ? FLinearColor(1.f, 1.f, 1.f, 0.6f) : MEdge);
		if (bSel) MenuPanel(X - 3.f, Y - 3.f, Bw + 6.f, H + 6.f, FLinearColor(0.f, 0.f, 0.f, 0.f), FLinearColor(1.f, 1.f, 1.f, 0.8f));
		if (!bPrimary) MenuRect(bSel || bHot ? MAccent : FLinearColor(0.4f, 0.47f, 0.53f, 0.6f), X, Y, 5.f, H);
		if (i == QuitRow) MenuText(Labels[i], X + 26.f, Y + 14.f, MMute, 23.f);
		else
		{
			MenuText(Labels[i], X + 26.f, Y + 6.f, bPrimary ? MDark : MInk, 28.f);
			MenuText(Subs[i], X + 27.f, Y + 7.f + MenuFont(28.f), bPrimary ? FLinearColor(0.16f, 0.13f, 0.05f) : MMute, 16.f, 0, Bw - 44.f);
		}
		MenuHit(X, Y, Bw, H, TEXT("menu_home"), i);
		Y += H + Gap;
	}
	MenuText(FRobotLocale::Format(TEXT("Last setup:   %s"), *SetupSummary(G)), X + 4.f, Y + 14.f, MDim, 16.f, 0, 700.f);

	// controls, matching the steering chosen in Settings
	const bool bArcade = FRobotVideo::Get().bArcadeControls;
	const FString Keys[] = { bArcade ? TEXT("W A S D") : TEXT("W S  /  A D"), bArcade ? TEXT("") : TEXT("Z X"), TEXT("Mouse"), TEXT("Shift"), TEXT("LMB / RMB"), TEXT("Space"),
		RobotControlHints::Key(ERobotAimBinding::Activate),RobotControlHints::Key(ERobotAimBinding::Power),RobotControlHints::Key(ERobotAimBinding::CockpitView),RobotControlHints::Key(ERobotAimBinding::FreeLook)+TEXT(" / MMB"),RobotControlHints::Key(ERobotAimBinding::Shop),TEXT("Tab"),TEXT("Esc / O") };
	const TCHAR* Does[] = { bArcade ? TEXT("move") : TEXT("drive / turn"), bArcade ? TEXT("") : TEXT("sidestep"), TEXT("aim"), TEXT("zoom"), TEXT("arm guns"), TEXT("shoulder guns"),TEXT("auto aim"),TEXT("superpower"),TEXT("cockpit view"),TEXT("look around"),TEXT("shop / hangar"),TEXT("match table (hold)"),TEXT("settings / leave match") };
	int32 Rows = 0;
	for (const auto& K : Keys) if (!K.IsEmpty()) ++Rows;
	const float Kw = 400.f, Kh = 52.f + Rows * MenuLine(17.f,25.f), Kx = MDW - 64.f - Kw, Ky = MDH - 56.f - Kh;
	MenuPanel(Kx, Ky, Kw, Kh, MFill, MEdge);
	MenuText(bArcade ? TEXT("CONTROLS  (arcade)") : TEXT("CONTROLS  (classic tank)"), Kx + 18.f, Ky + 14.f, MMute, 15.f);
	float Ly = Ky + 42.f;
	for (int32 i = 0; i < int32(UE_ARRAY_COUNT(Keys)); ++i)
	{
		if (Keys[i].IsEmpty()) continue;
		MenuText(FRobotDisplay::Ready(Keys[i]), Kx + 18.f, Ly, MAccent, 17.f,0,122.f);
		MenuText(Does[i], Kx + 150.f, Ly, MInk, 17.f);
		Ly += MenuLine(17.f,25.f);
	}

	G->MenuCamShift = 0.08f;
	DrawMenuRobotTag(G, MDW * 0.58f, MDH - 56.f);
}

void ARobotDuelHUD::DrawMenuPlay(ARobotDuelGameMode* G)
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const bool bHost = G->IsOnlineHost(), bWatch = G->IsWatchMode(), bTeam = G->IsTeamBattle(), bWar = G->bLargeMap;
	const float L = 64.f, CW = 820.f, RW = 460.f, RX = MDW - 64.f - RW, Gap = 10.f;
	const int32 Focus = MenuFocusItem;
	MenuBackdrop(0.9f);
	// a soft plate behind the right column too
	for (int32 i = 0; i < 96; ++i) { const float K = float(i + 1) / 96.f, X0 = FMath::FloorToFloat((RX - 120.f + i * (RW + 184.f) / 96.f) * MU), X1 = FMath::FloorToFloat((RX - 120.f + (i + 1) * (RW + 184.f) / 96.f) * MU); DrawRect(FLinearColor(0.01f, 0.015f, 0.02f, 0.55f * K * K), X0, 0.f, X1 - X0, Canvas->ClipY); }
	MenuHeader(TEXT("MATCH SETUP"), bHost ? TEXT("You are hosting online. Friends take the AI seats in the Lobby tab.") : TEXT(""));

	// ---- mode
	float Y = 108.f;
	MenuText(TEXT("MODE"), L, Y, MMute, 16.f);
	Y += 26.f;
	{
		const int32 Size = SizeOf(G->Mode);
		const TCHAR* Titles[] = { TEXT("1 vs 1"), TEXT("3 vs 3"), TEXT("5 vs 5") };
		const TCHAR* Subs[] = { TEXT("Duel"), TEXT("Squads"), TEXT("Full teams") };
		const float Cw = 132.f, Ch = 84.f;
		for (int32 i = 0; i < 3; ++i)
		{
			const bool bOk = !(i == 2 && bHost); // online lobbies seat six
			MenuCard(L + i * (Cw + Gap), Y, Cw, Ch, Titles[i], bOk ? Subs[i] : TEXT("Solo only"), Size == i, Focus == FSize, TEXT("mode"), int32(ModeOf(i, bWatch)), bOk);
			Buttons.Last().Row = ERobotMenuRow::Mode;
		}
		const float Tx = L + 3.f * (Cw + Gap) + 14.f, Tw = (L + CW - Tx - Gap) * 0.5f;
		MenuCard(Tx, Y, Tw, Ch, TEXT("Pilot"), Size == 0 ? FRobotDisplay(TEXT("You pilot Blue")) : FRobotLocale::Format(TEXT("You and %d AI allies"), G->TeamSize() - 1), !bWatch, Focus == FPilot, TEXT("mode"), int32(ModeOf(Size, false)));
		MenuCard(Tx + Tw + Gap, Y, Tw, Ch, TEXT("Spectate"), TEXT("All pilots are AI"), bWatch, Focus == FPilot, TEXT("mode"), int32(ModeOf(Size, true)));
		Y += Ch + 16.f;
	}

	// ---- map: a picture and one fixed name per card, the chosen map described in full underneath
	MenuText(TEXT("MAP"), L, Y, MMute, 16.f);
	Y += 26.f;
	{
		const int32 PerRow = 4, Sel = G->MapChoice();
		const float Cw = (CW - Gap * (PerRow - 1)) / PerRow, Th = 92.f, Ch = Th + 40.f;
		for (int32 m = 0; m < ARobotDuelGameMode::MapChoices; ++m)
		{
			const float Cx = L + (m % PerRow) * (Cw + Gap), Cy = Y + (m / PerRow) * (Ch + Gap);
			const bool bSel = Sel == m, bHot = MenuHot(Cx, Cy, Cw, Ch);
			UTexture2D* Tex = MenuThumbs.IsValidIndex(m) ? MenuThumbs[m].Get() : nullptr;
			if (Tex) DrawTexture(Tex, Cx * MU, Cy * MU, Cw * MU, Th * MU, 0.f, 0.f, 1.f, 1.f, bSel || bHot ? FLinearColor::White : FLinearColor(0.72f, 0.72f, 0.72f), BLEND_Opaque);
			else
			{
				const float Dim = bSel || bHot ? 1.f : 0.7f;
				FLinearColor Sky = MapSky[m] * Dim, Ground = MapGround[m] * Dim;
				Sky.A = Ground.A = 1.f;
				MenuRect(Sky, Cx, Cy, Cw, Th * 0.58f);
				MenuRect(Ground, Cx, Cy + Th * 0.58f, Cw, Th * 0.42f);
			}
			MenuRect(bSel ? MFillHi : bHot ? FLinearColor(0.14f, 0.17f, 0.2f, 0.96f) : FLinearColor(0.04f, 0.05f, 0.06f, 0.94f), Cx, Cy + Th, Cw, Ch - Th);
			MenuText(MapNames[m], Cx + Cw * 0.5f, Cy + Th + 9.f, bSel ? MInk : FLinearColor(0.8f, 0.84f, 0.87f), 19.f, 1, Cw - 14.f);
			MenuPanel(Cx, Cy, Cw, Ch, FLinearColor(0.f, 0.f, 0.f, 0.f), bSel ? MAccent : bHot ? FLinearColor(1.f, 1.f, 1.f, 0.55f) : MEdge);
			if (bSel)
			{
				MenuPanel(Cx + 1.f, Cy + 1.f, Cw - 2.f, Ch - 2.f, FLinearColor(0.f, 0.f, 0.f, 0.f), MAccent);
				MenuRect(MAccent, Cx, Cy + Ch - 4.f, Cw, 4.f);
				if (Focus == FMap) MenuPanel(Cx - 3.f, Cy - 3.f, Cw + 6.f, Ch + 6.f, FLinearColor(0.f, 0.f, 0.f, 0.f), FLinearColor(1.f, 1.f, 1.f, 0.8f));
			}
			FHudButton& B = MenuHit(Cx, Cy, Cw, Ch, TEXT("map"), m);
			B.Row = ERobotMenuRow::Map;
		}
		Y += 2.f * Ch + Gap + 10.f;
		const float Dh = 118.f;
		MenuPanel(L, Y, CW, Dh, MFill, MEdge);
		MenuRect(MAccent, L, Y, 4.f, Dh);
		MenuText(MapNames[Sel], L + 18.f, Y + 10.f, MInk, 24.f);
		MenuText(Sel == 0 ? FRobotLocale::Format(TEXT("%.0f m across"), MapDefOf(D, Sel).Radius * 2.f) : FRobotLocale::Format(TEXT("%.0f m across   |   shops and respawns"), MapDefOf(D, Sel).Radius * 2.f), L + CW - 16.f, Y + 15.f, MMute, 16.f, 2);
		MenuWrap(MapTexts[Sel], L + 18.f, Y + 44.f, CW - 36.f, MMute, 17.f, 20.f);
		Y += Dh + 16.f;
	}

	// ---- rules: always the same four cells, the ones that do not apply are greyed
	MenuText(TEXT("RULES"), L, Y, MMute, 16.f);
	Y += 26.f;
	{
		const float Cw = (CW - Gap) * 0.5f, Ch = 60.f;
		const bool bSector = G->IsSectorControl();
		MenuStepper(L, Y, Cw, Ch, TEXT("Objective"), MAccent, bSector ? TEXT("Sector Control") : TEXT("Elimination"), FString(), ERobotMenuRow::Objective, Focus == FObjective, bWar, 132.f);
		const bool bRounds = bWar && !bSector;
		MenuStepper(L + Cw + Gap, Y, Cw, Ch, TEXT("Kills to win"), MAccent, bRounds ? FString::Printf(TEXT("%d"), G->WarKillTarget()) : FString(TEXT("-")), FString(), ERobotMenuRow::Rounds, Focus == FRounds, bRounds, 150.f);
		Y += Ch + Gap;
		MenuStepper(L, Y, Cw, Ch, bWatch ? TEXT("Red AI") : TEXT("Enemy AI"), MRed, G->SkillName(G->Difficulty), FString(), ERobotMenuRow::RedSkill, Focus == FEnemyAI, true, 132.f);
		const bool bAlly = bWatch || bTeam;
		MenuStepper(L + Cw + Gap, Y, Cw, Ch, bWatch ? TEXT("Blue AI") : TEXT("Allied AI"), MBlue, bAlly ? G->SkillName(G->BlueDifficulty) : FString(TEXT("-")), FString(), ERobotMenuRow::BlueSkill, Focus == FAllyAI, bAlly, 150.f);
		Y += Ch + 12.f;
		FString Rule;
		if (bSector) Rule = FRobotLocale::Source(TEXT("Sector Control: hold most of the %d beacons to drain the enemy's reserves. 12 minute limit."), G->SectorPointCount());
		else if (bWar) Rule = FRobotLocale::Source(TEXT("Elimination: the first side to %d kills wins. Robots respawn. %d minute limit."), G->WarKillTarget(), FMath::RoundToInt(G->WarTimeLimit() / 60.f));
		else Rule = bTeam ? TEXT("Elimination: no respawns. The last team standing wins.") : TEXT("Elimination: no respawns. The last robot standing wins.");
		MenuWrap(Rule, L + 4.f, Y, CW - 8.f, MMute, 16.f, 20.f);
	}
	MenuText(TEXT("Arrows / WASD: select   |   Enter: confirm   |   Esc: back"), L, MDH - 44.f, MDim, 14.f, 0, CW);

	// ---- robots
	{
		const int32 Tabs = bHost ? 3 : 2;
		const TCHAR* TabNames[] = { TEXT("Loadouts"), TEXT("Gear and fusion"), TEXT("Lobby") };
		const float Tw = (RW - Gap * (Tabs - 1)) / Tabs, Ty = 104.f, Th = 40.f;
		for (int32 t = 0; t < Tabs; ++t)
		{
			const float Tx = RX + t * (Tw + Gap);
			const bool bSel = MenuTab == t, bHot = MenuHot(Tx, Ty, Tw, Th);
			MenuPanel(Tx, Ty, Tw, Th, bSel ? MFillHi : bHot ? FLinearColor(0.14f, 0.17f, 0.2f, 0.95f) : MFill, bSel ? FLinearColor(MAccent.R, MAccent.G, MAccent.B, 0.9f) : MEdge);
			if (bSel) MenuRect(MAccent, Tx, Ty + Th - 4.f, Tw, 4.f);
			MenuText(TabNames[t], Tx + Tw * 0.5f, Ty + 9.f, bSel ? MInk : MMute, 18.f, 1, Tw - 12.f);
			MenuHit(Tx, Ty, Tw, Th, TEXT("menu_tab"), t);
		}
	}
	auto Value = [&](int32 Preset, int32 Shown) -> FRobotDisplay
	{
		return Preset < 0 ? FRobotDisplay(FString::Printf(TEXT("Random (%s)"), *G->PresetName(Shown))) : FRobotDisplay(G->PresetName(Shown));
	};
	// your own garage robot: its name as you typed it, and the preset it is built on
	auto BlueValue = [&](int32 Shown) -> FRobotDisplay
	{
		const FRobotGaragePick* Pick = bWatch ? nullptr : G->PlayerGaragePick();
		return Pick ? FRobotLocale::Format(TEXT("%s (%s)"), *Pick->Name, *FRobotLocale::Tr(G->PresetName(Shown))) : Value(G->PlayerPreset, Shown);
	};
	auto RobotCard = [&](float Cy, int32 Team, bool bCompact) -> float
	{
		const float H = bCompact ? 92.f : FMath::Lerp(250.f,340.f,FMath::Clamp((FRobotVideo::Get().HudTextScale-1.f)/.4f,0.f,1.f));
		const FLinearColor Col = Team == 0 ? MBlue : MRed;
		const bool bShown = G->MenuShowTeam == Team, bHot = MenuHot(RX, Cy, RW, H);
		MenuPanel(RX, Cy, RW, H, bShown ? FLinearColor(0.06f, 0.08f, 0.1f, 0.92f) : MFill, bShown ? FLinearColor(Col.R, Col.G, Col.B, 0.9f) : bHot ? FLinearColor(1.f, 1.f, 1.f, 0.45f) : MEdge);
		MenuRect(Col, RX, Cy, 5.f, H);
		MenuHit(RX, Cy, RW, H, TEXT("menu_show"), Team); // the steppers added after it win where they overlap
		const TCHAR* Who = Team == 0 ? (bWatch ? TEXT("BLUE TEAM") : bTeam ? TEXT("YOUR TEAM") : TEXT("YOU")) : (bWatch ? TEXT("RED TEAM") : bTeam ? TEXT("ENEMY TEAM") : TEXT("ENEMY"));
		MenuText(Who, RX + 20.f, Cy + 11.f, Col, 16.f);
		MenuText(bShown ? TEXT("on camera") : TEXT("click to view"), RX + RW - 16.f, Cy + 12.f, bShown ? Col : MDim, 14.f, 2);
		const int32 Shown = Team == 0 ? G->ShownA : G->ShownB;
		MenuStepper(RX + 16.f, Cy + 38.f, RW - 32.f, 42.f, FString(), Col, Team == 0 ? BlueValue(Shown) : Value(G->EnemyPreset, Shown), FString(), Team == 0 ? ERobotMenuRow::BlueRobot : ERobotMenuRow::RedRobot, Focus == (Team == 0 ? FBlue : FRed));
		if (bCompact || !D.Presets.IsValidIndex(Shown)) return Cy + H;
		const FRobotLoadout Lo = G->Fused(D.Presets[Shown].Loadout, Team); // with the side's weapon fusion
		const FChassisDef* Ch = D.Chassis.Find(Lo.Chassis);
		const FLegsDef* Lg = D.Legs.Find(Lo.Legs);
		const FSuperDef* Sd = Ch ? D.Supers.Find(Ch->SuperId) : nullptr;
		FString Guns;
		for (const TPair<FString, FString>& Wp : Lo.Weapons)
			if (const FWeaponDef* Wd = D.Weapons.Find(Wp.Value)) { if (!Guns.IsEmpty()) Guns += TEXT(", "); Guns += Wd->Name; }
		float Ly = Cy + 96.f;
		auto Line = [&](const TCHAR* Key, const FString& Str)
		{
			MenuText(Key, RX + 20.f, Ly + 1.f, MDim, 15.f);
			Ly = MenuWrap(Str, RX + 104.f, Ly, RW - 122.f, MInk, 17.f, 22.f) + 3.f;
		};
		Line(TEXT("Frame"), Ch ? Ch->Name : FString(TEXT("?")));
		Line(TEXT("Legs"), Lg ? Lg->Name : FString(TEXT("?")));
		if (Sd) Line(TEXT("Super"), Sd->Name);
		// The list holds every fitted weapon, lasers and launchers too: Russian uses «Орудия» here, while the shop's
		// "Guns" filter keeps «Пушки». A separate catalog key keeps the two apart; English is unchanged.
		Line(FRobotLocale::IsRussian() ? TEXT("Guns fitted") : TEXT("Guns"), Guns.IsEmpty() ? FString(TEXT("none")) : Guns);
		return Cy + H;
	};
	float Ry = 156.f;
	if (MenuTab == TabLoadout)
	{
		Ry = RobotCard(Ry, 0, false) + 12.f;
		Ry = RobotCard(Ry, 1, false);
	}
	else if (MenuTab == TabGear)
	{
		Ry = RobotCard(Ry, 0, true) + Gap;
		Ry = RobotCard(Ry, 1, true) + 14.f;
		if (bWar)
		{
			MenuPanel(RX, Ry, RW, 174.f, MFill, MEdge);
			MenuWrap(TEXT("On the large maps every robot starts on basic gear. You earn credits in the match and buy upgrades and weapon fusions in the shops, so there is nothing to set here."), RX + 18.f, Ry + 14.f, RW - 36.f, MMute, 17.f, 21.f);
		}
		else
		{
			const float Sh = 116.f;
			MenuStepper(RX, Ry, RW, Sh, bWatch ? TEXT("Blue gear") : TEXT("Your gear"), G->GearColor(G->BlueGear), G->GearName(G->BlueGear), G->GearInfo(G->BlueGear), ERobotMenuRow::BlueGear, Focus == FBlueGear, true, 138.f); Ry += Sh + 8.f;
			MenuStepper(RX, Ry, RW, Sh, bWatch ? TEXT("Red gear") : TEXT("Enemy gear"), G->GearColor(G->RedGear), G->GearName(G->RedGear), G->GearInfo(G->RedGear), ERobotMenuRow::RedGear, Focus == FRedGear, true, 138.f); Ry += Sh + 8.f;
			const float Fh = 138.f;
			MenuStepper(RX, Ry, RW, Fh, bWatch ? TEXT("Blue fusion") : TEXT("Your fusion"), G->FusionColor(0), G->FusionName(0), G->FusionInfo(0), ERobotMenuRow::BlueFusion, Focus == FBlueFusion, true, 138.f); Ry += Fh + 8.f;
			MenuStepper(RX, Ry, RW, Fh, bWatch ? TEXT("Red fusion") : TEXT("Enemy fusion"), G->FusionColor(1), G->FusionName(1), G->FusionInfo(1), ERobotMenuRow::RedFusion, Focus == FRedFusion, true, 138.f); Ry += Fh;
		}
	}
	else if (ARobotNetGameState* GS = ARobotNetGameState::Get(this))
	{
		URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(this);
		const FString Addr = On ? On->LocalAddresses() : FString();
		// listed on Steam only when the Steam session is up: a lobby hosted by IP is never in the list
		const bool bSteamLobby = On && On->bSteamTransport, bPublic = bSteamLobby && On->bPublicLobby;
		const FRobotDisplay HostAddress = bPublic
			? FRobotDisplay(TEXT("Public lobby on Steam. Anyone on your game version can join from the lobby list."))
			: bSteamLobby ? FRobotDisplay(TEXT("Hosting on Steam. Friends join from your invite."))
			: FRobotLocale::Format(TEXT("Friends join by IP: %s  (UDP port 7777)"), Addr.IsEmpty() ? *FRobotLocale::Tr(TEXT("your public IP")) : *Addr);
		Ry = MenuWrap(HostAddress, RX + 2.f, Ry, RW - 4.f, MInk, 17.f, 21.f) + 8.f;
		{
			TGuardValue<float> SlotScale(S, MU);
			Ry = DrawNetSlots(GS, G, RX * MU, Ry * MU, RW * MU) / MU;
		}
		const float Hw = (RW - Gap) * 0.5f;
		// who can join, and who picks the sides: both can change while the lobby is open
		MenuButton(RX, Ry, Hw, 40.f, bPublic ? TEXT("Public lobby: on") : TEXT("Public lobby: off"), TEXT("netpublic"), bPublic ? 0 : 1, bPublic ? 1 : 0, false, bSteamLobby, 17.f);
		MenuButton(RX + Hw + Gap, Ry, Hw, 40.f, G->bBalanceTeams ? TEXT("Seats by rank: on") : TEXT("Seats by rank: off"), TEXT("netbalance"), G->bBalanceTeams ? 0 : 1, G->bBalanceTeams ? 1 : 0, false, true, 17.f);
		Ry += 48.f;
		// one view for everyone: nobody gets the wider look from behind the robot. Locked once a match starts.
		MenuButton(RX, Ry, RW, 40.f, G->bCockpitOnly ? TEXT("Cockpit view only: on") : TEXT("Cockpit view only: off"), TEXT("netcockpit"), G->bCockpitOnly ? 0 : 1, G->bCockpitOnly ? 1 : 0, false, G->State == ERobotMatchState::Menu, 17.f);
		Ry += 48.f;
		MenuButton(RX, Ry, Hw, 44.f, TEXT("Invite Steam friend"), TEXT("netinvite"), 0, 0, false, On && On->HasSteam(), 18.f);
		MenuButton(RX + Hw + Gap, Ry, Hw, 44.f, TEXT("Stop hosting"), TEXT("netleave"), 0, 0, false, true, 18.f);
		Ry += 54.f;
		Ry = MenuWrap(TEXT("Empty seats are flown by the AI, using the robots from the Loadouts tab. Press Start when everyone is in."), RX + 2.f, Ry, RW - 4.f, MMute, 15.f, 19.f);
		if (On && !On->Status.IsEmpty()) MenuWrap(On->Status, RX + 2.f, Ry + 4.f, RW - 4.f, MWarn, 15.f, 19.f);
	}

	// ---- start
	const float Sy = MDH - 124.f;
	MenuText(FRobotDisplay::Ready(SetupSummary(G)), RX + RW * 0.5f, Sy - 30.f, MMute, 16.f, 1, RW);
	MenuButton(RX, Sy, RW, 84.f, bWatch ? TEXT("WATCH MATCH") : TEXT("START MATCH"), TEXT("start"), 0, 1, Focus == FStart, true, 34.f);

	// the robot on show stands in the gap between the columns
	const float Mid = (L + CW + RX) * 0.5f;
	G->MenuCamShift = Mid / MDW - 0.5f;
	DrawMenuRobotTag(G, Mid, MDH - 40.f);
}

void ARobotDuelHUD::DrawMenuFriends(ARobotDuelGameMode* G)
{
	MenuBackdrop(1.f);
	MenuHeader(TEXT("PLAY ONLINE"), FString());
	URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(this);
	const ARobotPlayerController* PC = Cast<ARobotPlayerController>(GetOwningPlayerController());
	const float L = 64.f, W = 720.f;
	float Y = 118.f;
	if (!On) { MenuText(TEXT("Online play is not available in this session."), L, Y, MWarn, 20.f); return; }

	// Draw the fixed panel behind its measured contents.
	const bool bFive=G->IsBigTeams(),bSteam=On->HasSteam();
	const bool bPublic=bSteam && On->bPublicLobby; // only a Steam lobby can be listed
	const FString HostInfo=TEXT("Friends take AI seats on either team. Set the map and rules in the lobby before starting.");
	const FString PublicNote=TEXT("Public: listed for everyone on your game version. The game seats people by rank, and you can remove a player.");
	const FString FriendsNote=TEXT("Friends only: Steam friends and people you invite can join. Nobody else can find the lobby.");
	const float DescH=MenuWrapLines(HostInfo,17.f,W-48.f).Num()*MenuLine(17.f,22.f);
	// the same height for either choice, so the panel does not jump when the switch is pressed
	const float NoteH=FMath::Max(MenuWrapLines(FRobotLocale::Tr(PublicNote),16.f,W-48.f).Num(),MenuWrapLines(FRobotLocale::Tr(FriendsNote),16.f,W-48.f).Num())*MenuLine(16.f,20.f);
	const float SwitchH=52.f+NoteH+14.f;
	const float WarningH=bFive?MenuWrapLines(TEXT("Online supports 1 vs 1 and 3 vs 3. Keep 5 vs 5 for offline play, or select 3 vs 3 below."),17.f,W-48.f).Num()*MenuLine(17.f,22.f)+58.f:0.f;
	const float HostH=54.f+DescH+MenuLine(17.f,24.f)+24.f+SwitchH+WarningH+78.f;
	MenuPanel(L,Y,W,HostH,MFill,MEdge);MenuRect(MAccent,L,Y,5.f,HostH);
	MenuText(TEXT("HOST A MATCH"),L+24.f,Y+16.f,MInk,24.f);
	float Ty=MenuWrap(HostInfo,L+24.f,Y+54.f,W-48.f,MMute,17.f,22.f);
	MenuText(FRobotLocale::Format(TEXT("Current setup: %s"),*SetupSummary(G)),L+24.f,Ty+8.f,MInk,17.f,0,W-48.f);
	Ty+=MenuLine(17.f,24.f)+24.f;
	{
		// who can join: the host's choice, and it can still be changed in the lobby
		const float Sw=(W-48.f-10.f)*.5f;
		MenuButton(L+24.f,Ty,Sw,44.f,TEXT("Friends only"),TEXT("netpublic"),0,bPublic?0:1,false,true,19.f);
		MenuButton(L+24.f+Sw+10.f,Ty,Sw,44.f,TEXT("Public lobby"),TEXT("netpublic"),1,bPublic?1:0,false,bSteam,19.f);
		MenuWrap(bPublic?PublicNote:FriendsNote,L+24.f,Ty+52.f,W-48.f,MMute,16.f,20.f);
		Ty+=SwitchH;
	}
	if(bFive) {
	 Ty=MenuWrap(TEXT("Online supports 1 vs 1 and 3 vs 3. Keep 5 vs 5 for offline play, or select 3 vs 3 below."),L+24.f,Ty,W-48.f,MWarn,17.f,22.f);
	 MenuButton(L+24.f,Ty+8.f,300.f,44.f,TEXT("Select 3 vs 3"),TEXT("menu_online3"),0,0,false,true,20.f);
	}
	const float Bw=(W-62.f)*.5f,By=Y+HostH-78.f;
	MenuButton(L+24.f,By,Bw,56.f,!bSteam?TEXT("Steam is not running"):bPublic?TEXT("Host a public lobby"):TEXT("Host on Steam"),TEXT("nethoststeam"),0,bSteam?1:0,false,bSteam&&!bFive,20.f);
	MenuButton(L+24.f+Bw+14.f,By,Bw,56.f,TEXT("Host by IP address"),TEXT("nethostip"),0,bSteam?0:1,false,!bFive,22.f);
	Y+=HostH+18.f;

	// join
	MenuPanel(L, Y, W, 238.f, MFill, MEdge);
	MenuRect(MBlue, L, Y, 5.f, 238.f);
	MenuText(TEXT("JOIN A FRIEND"), L + 24.f, Y + 16.f, MInk, 24.f);
	const bool bTyping = PC && PC->bTypingAddress;
	const float Fw = W - 48.f - 174.f, Fy = Y + 58.f, Fh = 56.f;
	MenuPanel(L + 24.f, Fy, Fw, Fh, bTyping ? FLinearColor(0.08f, 0.1f, 0.12f, 0.96f) : FLinearColor(0.06f, 0.07f, 0.08f, 0.9f), bTyping ? MAccent : MenuHot(L + 24.f, Fy, Fw, Fh) ? FLinearColor(1.f, 1.f, 1.f, 0.55f) : MEdge);
	const bool bBlink = bTyping && FMath::Frac(GetWorld()->GetRealTimeSeconds() * 1.6f) < 0.5f;
	const bool bEmpty = On->JoinAddress.IsEmpty() && !bTyping;
	MenuText(bEmpty ? FString(TEXT("Host IP:port, e.g. 203.0.113.10:7777")) : On->JoinAddress + (bBlink ? TEXT("|") : TEXT("")), L + 40.f, Fy + 16.f, bEmpty ? MDim : MInk, 21.f, 0, Fw - 32.f);
	MenuHit(L + 24.f, Fy, Fw, Fh, TEXT("netaddress"));
	MenuButton(L + 24.f + Fw + 14.f, Fy, 160.f, Fh, TEXT("Join"), TEXT("netjoin"), 0, 1, false, !On->JoinAddress.IsEmpty(), 22.f);
	MenuWrap(TEXT("Ctrl+V pastes an address, Enter joins. Steam friends can also join straight from the host's invite."), L + 24.f, Fy + Fh + 14.f, W - 48.f, MMute, 16.f, 20.f);
	Y += 238.f + 16.f;
	if (!On->Status.IsEmpty()) MenuWrap(On->Status, L + 4.f, Y, W - 8.f, MWarn, 18.f, 22.f);

	// public lobbies fill the rest of the page (the robot on show stands behind the list)
	const float X2 = L + W + 28.f;
	DrawMenuLobbyList(On, X2, 118.f, MDW - 64.f - X2, MDH - 118.f - 56.f);
	G->MenuCamShift = 0.17f;
}

void ARobotDuelHUD::DrawMenuLobbyList(URobotOnlineSubsystem* On, float X, float Y, float W, float H)
{
	// Every public lobby on this game version: who hosts it and their rank, the map, the mode and the open seats.
	// What is drawn here was written by other people's games and has already been checked (FRobotLobbyInfo::Unpack).
	const FRewardRules& Ranks = URobotDuelDataSubsystem::D(this).Rules.Rewards;
	const bool bSteam = On->HasSteam() || On->bLobbyPreview, bBusy = On->IsSearching();
	const FLinearColor Green(0.45f, 0.8f, 0.4f);
	MenuPanel(X, Y, W, H, MFill, MEdge);
	MenuRect(Green, X, Y, 5.f, H);
	MenuText(TEXT("PUBLIC LOBBIES"), X + 24.f, Y + 16.f, MInk, 24.f);
	MenuButton(X + W - 24.f - 180.f, Y + 12.f, 180.f, 40.f, bBusy ? TEXT("Searching...") : TEXT("Refresh"), TEXT("netfind"), 0, 0, false, bSteam && !bBusy, 18.f);
	float Ty = MenuWrap(TEXT("Rank shows experience, not skill. There is no skill rating and no ranked queue: every match runs on its host's PC."), X + 24.f, Y + 60.f, W - 48.f, MMute, 16.f, 20.f) + 12.f;
	if (!bSteam)
	{
		MenuWrap(TEXT("Steam is not running. The lobby list needs Steam; joining by IP address still works."), X + 24.f, Ty + 8.f, W - 48.f, MWarn, 18.f, 23.f);
		return;
	}
	// the page keeps itself fresh while it is open: at once, then every 20 seconds
	if (!bBusy && !On->bLobbyPreview && FPlatformTime::Seconds() - On->LastSearchAt > 20.) On->FindLobbies();

	const float Ix = X + 24.f, Iw = W - 48.f, JoinW = 124.f;
	const float C0 = Ix + 16.f, C1 = Ix + Iw * 0.31f, C2 = Ix + Iw * 0.53f, C3 = Ix + Iw * 0.72f;
	MenuText(TEXT("HOST"), C0, Ty, MDim, 14.f);
	MenuText(TEXT("MAP"), C1, Ty, MDim, 14.f);
	MenuText(TEXT("MODE"), C2, Ty, MDim, 14.f);
	MenuText(TEXT("OPEN SEATS"), C3, Ty, MDim, 14.f);
	Ty += 26.f;
	const float RowH = 66.f, Foot = 52.f;
	const int32 PerPage = FMath::Max(1, FMath::FloorToInt((Y + H - Foot - Ty) / RowH));
	const int32 Pages = FMath::Max(1, (On->Lobbies.Num() + PerPage - 1) / PerPage);
	LobbyPage = FMath::Clamp(LobbyPage, 0, Pages - 1);
	for (int32 i = LobbyPage * PerPage; i < On->Lobbies.Num() && i < (LobbyPage + 1) * PerPage; ++i)
	{
		const FRobotLobbyRow& Row = On->Lobbies[i];
		const FRobotLobbyInfo& I = Row.Info;
		const int32 Open = I.OpenSeats();
		const float Rh = RowH - 8.f;
		MenuPanel(Ix, Ty, Iw, Rh, MenuHot(Ix, Ty, Iw, Rh) ? FLinearColor(0.1f, 0.13f, 0.16f, 0.94f) : FLinearColor(0.05f, 0.06f, 0.07f, 0.9f), MEdge);
		MenuText(FRobotDisplay::Ready(Row.Host), C0, Ty + 8.f, MInk, 20.f, 0, C1 - C0 - 16.f);
		MenuText(FRobotRewards::RankName(Ranks, I.HostRank), C0, Ty + 34.f, MMute, 14.f, 0, C1 - C0 - 16.f);
		MenuText(MapNames[FMath::Clamp(I.Map, 0, 7)], C1, Ty + 9.f, MInk, 18.f, 0, C2 - C1 - 12.f);
		MenuText(I.bInMatch ? TEXT("Match in progress") : TEXT("In the lobby"), C1, Ty + 34.f, I.bInMatch ? MWarn : MMute, 14.f, 0, C2 - C1 - 12.f);
		MenuText(I.bTeam ? TEXT("3 vs 3") : TEXT("1 vs 1"), C2, Ty + 9.f, MInk, 18.f, 0, C3 - C2 - 12.f);
		MenuText(FRobotDisplay::Ready(FRobotLocale::Tr(I.bSector ? TEXT("Sector Control") : TEXT("Elimination")) + (I.bCockpitOnly ? FString(TEXT(" \u00b7 ")) + FRobotLocale::Tr(TEXT("Cockpit only")) : FString())), C2, Ty + 34.f, I.bCockpitOnly ? MWarn : MMute, 14.f, 0, C3 - C2 - 12.f);
		MenuText(FString::Printf(TEXT("%d / %d"), Open, I.Seats), C3, Ty + 9.f, Open > 0 ? MInk : MDim, 18.f);
		MenuText(Open > 0 ? TEXT("the AI holds the rest") : TEXT("no free seat"), C3, Ty + 34.f, MMute, 14.f, 0, Ix + Iw - JoinW - 20.f - C3);
		MenuButton(Ix + Iw - JoinW - 8.f, Ty + 8.f, JoinW, Rh - 16.f, Open > 0 ? TEXT("Join") : TEXT("Lobby full"), TEXT("netjoinlobby"), i, Open > 0 ? 1 : 0, false, Open > 0, 19.f);
		Ty += RowH;
	}
	if (On->Lobbies.IsEmpty() && !On->BrowserStatus.IsEmpty()) MenuWrap(On->BrowserStatus, Ix + 4.f, Ty + 8.f, Iw - 8.f, bBusy ? MMute : MWarn, 18.f, 23.f);

	// foot: the version that decides what is listed, and the pages when the list is long
	const float Fy = Y + H - Foot + 8.f;
	MenuText(FRobotLocale::Tr(TEXT("Only lobbies on your game version are listed:")) + TEXT(" ") + FRobotLobbyInfo::LocalVersion(), Ix + 4.f, Fy + 8.f, MDim, 14.f, 0, Iw - 260.f);
	if (Pages > 1)
	{
		MenuButton(Ix + Iw - 220.f, Fy, 60.f, 36.f, TEXT("<"), TEXT("menu_lobbypage"), -1, 0, false, LobbyPage > 0, 18.f);
		MenuText(FString::Printf(TEXT("%d / %d"), LobbyPage + 1, Pages), Ix + Iw - 110.f, Fy + 8.f, MMute, 16.f, 1);
		MenuButton(Ix + Iw - 60.f, Fy, 60.f, 36.f, TEXT(">"), TEXT("menu_lobbypage"), 1, 0, false, LobbyPage < Pages - 1, 18.f);
	}
}

void ARobotDuelHUD::DrawMenuWorkshop(ARobotDuelGameMode* G)
{
	MenuBackdrop(1.f);
	MenuHeader(TEXT("WORKSHOP"), FString());
	const float L = 64.f, W = 720.f;
	float Y = 118.f;
	const bool bLocal=GetWorld()->GetNetMode()==NM_Standalone;

	MenuPanel(L, Y, W, 220.f, MFill, MEdge);
	MenuRect(MAccent, L, Y, 5.f, 220.f);
	MenuText(TEXT("WEAPON LAB"), L + 24.f, Y + 16.f, MInk, 24.f);
	MenuWrap(TEXT("An inspection bench that fires the real weapons at armour plates, so you can see how each gun behaves before a match."), L + 24.f, Y + 54.f, W - 48.f, MMute, 17.f, 22.f);
	MenuButton(L + 24.f, Y + 220.f - 68.f, 300.f, 50.f, TEXT("Open the weapon lab"), TEXT("weaponlab"), 0, 1, false, bLocal, 20.f);
	Y += 220.f + 18.f;

	const bool bOn = CoreArmorOn();
	MenuPanel(L, Y, W, 250.f, MFill, MEdge);
	MenuRect(bOn ? FLinearColor(0.45f, 0.8f, 0.4f) : MDim, L, Y, 5.f, 250.f);
	MenuText(TEXT("DYNAMIC CORE ARMOUR"), L + 24.f, Y + 16.f, MInk, 24.f);
	MenuText(TEXT("EXPERIMENTAL"), L + W - 24.f, Y + 22.f, MWarn, 15.f, 2);
	MenuWrap(TEXT("Experimental plates on the front of the Core for kinetic hits. Switching it keeps the damage a robot already has."), L + 24.f, Y + 54.f, W - 48.f, MMute, 17.f, 22.f);
	MenuButton(L + 24.f, Y + 250.f - 68.f, 300.f, 50.f, bOn ? TEXT("Dynamic Core:  ON") : TEXT("Dynamic Core:  OFF"), TEXT("corearmor"), 0, 0, false, true, 20.f);
	if (bOn) MenuRect(FLinearColor(0.45f, 0.8f, 0.4f), L + 24.f, Y + 250.f - 22.f, 300.f, 4.f);
	MenuButton(L + 24.f + 314.f, Y + 250.f - 68.f, 220.f, 50.f, TEXT("Run the Core demo"), TEXT("corearmordemo"), 0, 0, false, bLocal, 20.f);

	if(!bLocal)MenuWrap(TEXT("Training fixtures are available offline. Leave the online session to open them."),L+4.f,Y+266.f,W-8.f,MWarn,17.f,22.f);
	Y += 250.f + 18.f + (bLocal ? 0.f : 44.f);

	// test duel: a fixed core kit robot per side on an arena layout, nothing paid (RobotTestDuel.cpp); offline only
	{
		const FRobotDuelData& D = URobotDuelDataSubsystem::D(G);
		const bool bCan = bLocal && !G->IsOnlineHost() && D.KitPresets.Num() > 0;
		const float H = 384.f, StepX = L + 230.f, StepW = W - 230.f - 24.f;
		MenuPanel(L, Y, W, H, MFill, MEdge);
		MenuRect(MAccent, L, Y, 5.f, H);
		MenuText(TEXT("TEST DUEL"), L + 24.f, Y + 16.f, MInk, 24.f);
		MenuText(TEXT("PLAYTEST"), L + W - 24.f, Y + 22.f, MWarn, 15.f, 2);
		MenuWrap(TEXT("A fixed kit robot on each side, on a small mirrored layout. No perks, fusion or gear; nothing is paid and the profile is left alone."), L + 24.f, Y + 54.f, W - 48.f, MMute, 17.f, 22.f);
		float Ry = Y + 120.f;
		auto Row = [&](const TCHAR* Label, const FString& Value, FName Action)
		{
			MenuText(Label, L + 24.f, Ry + 8.f, MMute, 17.f);
			MenuButton(StepX, Ry, 44.f, 38.f, TEXT("<"), Action, -1, 0, false, bCan, 18.f);
			MenuText(FRobotDisplay(Value), StepX + StepW * 0.5f, Ry + 8.f, MInk, 17.f, 1, StepW - 100.f);
			MenuButton(StepX + StepW - 44.f, Ry, 44.f, 38.f, TEXT(">"), Action, 1, 0, false, bCan, 18.f);
			Ry += 46.f;
		};
		Row(TEXT("Layout"), FRobotArenaLayout::Name(D, G->TestLayout), TEXT("menu_test_layout"));
		Row(TEXT("Your robot"), G->KitName(G->TestBlueKit), TEXT("menu_test_blue"));
		Row(TEXT("Enemy robot"), G->KitName(G->TestRedKit), TEXT("menu_test_red"));
		Row(TEXT("Bot level"), G->SkillName(G->TestSkill), TEXT("menu_test_skill"));
		MenuButton(L + 24.f, Y + H - 68.f, 300.f, 50.f, TEXT("Start the test duel"), TEXT("menu_test_start"), 0, 1, false, bCan, 20.f);
		if (!bCan) MenuText(TEXT("Test duels are offline only."), L + 24.f + 314.f, Y + H - 54.f, MWarn, 17.f, 0, W - 24.f - 314.f - 24.f);
	}
	G->MenuCamShift = 0.17f;
	DrawMenuRobotTag(G, MDW * 0.67f, MDH - 56.f);
}

// ------------------------------------------------------------------ input

void ARobotDuelHUD::MenuAction(FName Action, int32 Arg)
{
	ARobotDuelGameMode* G = ARobotDuelGameMode::View(this);
	if (Action.ToString().StartsWith(TEXT("menu_hangar"))) HangarAction(Action, Arg);
	else if (Action == TEXT("menu_contract")) ContractSelection = Arg;
	else if (Action == TEXT("menu_contract_robot")) { if (G && !G->IsOnlineHost()) G->MenuStep(ERobotMenuRow::BlueRobot, Arg); }
	else if (Action == TEXT("menu_contract_start")) { if (G) { ContractSelection = Arg; G->StartContract(Arg); } }
	else if (Action.ToString().StartsWith(TEXT("menu_test_")))
	{
		// the Workshop's test duel: step a choice by Arg, or start it
		if (!G || G->IsOnlineHost()) return;
		const FRobotDuelData& D = URobotDuelDataSubsystem::D(G);
		const int32 Kits = D.KitPresets.Num();
		auto Step = [Arg](int32 I, int32 N) { return N > 0 ? (FMath::Clamp(I, 0, N - 1) + Arg % N + N) % N : 0; };
		if (Action == TEXT("menu_test_layout"))
		{
			const TArray<FString> Ids = FRobotArenaLayout::Ids(D);
			G->TestLayout = Ids[Step(Ids.IndexOfByKey(G->TestLayout), Ids.Num())];
		}
		else if (Action == TEXT("menu_test_blue")) G->TestBlueKit = Step(G->TestBlueKit, Kits);
		else if (Action == TEXT("menu_test_red")) G->TestRedKit = Step(G->TestRedKit, Kits);
		else if (Action == TEXT("menu_test_skill"))
		{
			const TCHAR* Levels[] = { TEXT("easy"), TEXT("normal"), TEXT("hard") };
			int32 I = 1;
			for (int32 K = 0; K < 3; ++K) if (G->TestSkill == Levels[K]) I = K;
			G->TestSkill = Levels[Step(I, 3)];
		}
		else if (Action == TEXT("menu_test_start")) G->StartMenuTestDuel();
	}
	else if (Action == TEXT("menu_campaign")) CampaignSelection = Arg;
	else if (Action == TEXT("menu_campaign_robot")) { if (G && !G->IsOnlineHost()) G->MenuStep(ERobotMenuRow::BlueRobot, Arg); }
	else if (Action == TEXT("menu_campaign_start")) { CampaignAbandonAsk = -100.; FRobotCampaign::MenuStart(G, Arg); }
	else if (Action == TEXT("menu_campaign_next")) { CampaignAbandonAsk = -100.; if (G) G->StartCampaignFight(); }
	else if (Action == TEXT("menu_campaign_repair")) FRobotCampaign::MenuRepair(G);
	else if (Action == TEXT("menu_campaign_abandon"))
	{
		// asked twice: the run ends and pays what it has won
		const double Now = GetWorld()->GetRealTimeSeconds();
		if (Arg && Now - CampaignAbandonAsk < 6.) { CampaignAbandonAsk = -100.; FRobotCampaign::MenuAbandon(G); }
		else CampaignAbandonAsk = Arg ? Now : -100.;
	}
	else if (Action == TEXT("menu_page")) { MenuPage = FMath::Clamp(Arg, 0, int32(PageCampaign)); MenuQuitAsk = -100.; if (MenuPage == PagePlay) MenuFocusItem = FStart; }
	else if (Action == TEXT("menu_online3")) { if(G)G->SetMode(G->IsWatchMode()?ERobotMatchMode::Team3v3Watch:ERobotMatchMode::Team3v3); }
	else if (Action == TEXT("menu_tab")) MenuTab = FMath::Clamp(Arg, 0, 2);
	else if (Action == TEXT("menu_lobbypage")) LobbyPage = FMath::Max(0, LobbyPage + Arg);
	else if (Action == TEXT("menu_show")) { if (G) G->MenuShowTeam = Arg ? 1 : 0; }
	else if (Action == TEXT("menu_codex")) CodexSelection = FRobotWeaponIcons::Id(Arg);
	else if (Action == TEXT("menu_quit")) MenuQuitAsk = Arg ? GetWorld()->GetRealTimeSeconds() : -100.;
	else if (Action == TEXT("menu_home"))
	{
		MenuHomeSel = FMath::Clamp(Arg, 0, HomeRows - 1);
		ARobotPlayerController* PC = Cast<ARobotPlayerController>(GetOwningPlayerController());
		switch (MenuHomeSel)
		{
		case 0: MenuPage = PagePlay; MenuFocusItem = FStart; break;
		case 1: MenuPage = PageCampaign; CampaignAbandonAsk = -100.; break;
		case 2: MenuPage = PageContracts; break;
		case 3: if (G && G->IsOnlineHost()) { MenuPage = PagePlay; MenuTab = TabLobby; } else MenuPage = PageFriends; break;
		case 4: MenuPage = PageWorkshop; break;
		case 5: MenuPage = PageCodex; break;
		case 6: MenuPage = PageHangar; HangarShow(G); break;
		case 7: if (PC) PC->RdSettings(); break;
		default: MenuQuitAsk = GetWorld()->GetRealTimeSeconds(); break;
		}
	}
}

void ARobotDuelHUD::MenuKeys(ARobotPlayerController* PC, ARobotDuelGameMode* G)
{
	if (!PC || !G) return;
	auto Hit = [&](const FKey& K) { return PC->WasInputKeyJustPressed(K); };
	const bool bUp = Hit(EKeys::Up) || Hit(EKeys::W), bDown = Hit(EKeys::Down) || Hit(EKeys::S);
	const int32 Dir = (Hit(EKeys::Right) || Hit(EKeys::D) ? 1 : 0) - (Hit(EKeys::Left) || Hit(EKeys::A) ? 1 : 0);
	const bool bGo = Hit(EKeys::Enter) || Hit(EKeys::SpaceBar), bBack = Hit(EKeys::Escape) || Hit(EKeys::BackSpace);
	// a notice about the online match is open: Enter or Esc closes it, nothing else gets the keys
	if (URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(this); On && !On->Notice.IsEmpty())
	{
		if (bGo || bBack) On->Notice.Reset();
		return;
	}
	if (MenuPage == PageHome)
	{
		const bool bAsk = GetWorld()->GetRealTimeSeconds() - MenuQuitAsk < 6.;
		if (bBack) { MenuQuitAsk = -100.; return; }
		if (bUp) MenuHomeSel = (MenuHomeSel + HomeRows - 1) % HomeRows;
		if (bDown) MenuHomeSel = (MenuHomeSel + 1) % HomeRows;
		if (bUp || bDown) MenuQuitAsk = -100.;
		if (bGo)
		{
			if (MenuHomeSel == HomeRows - 1 && bAsk) { if (URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(this)) On->HostClosing(); PC->ConsoleCommand(TEXT("quit")); }
			else MenuAction(TEXT("menu_home"), MenuHomeSel);
		}
		return;
	}
	if (bBack) { MenuPage = PageHome; return; }
	if (MenuPage == PageCodex) { CodexKeys(Dir, (bDown ? 1 : 0) - (bUp ? 1 : 0)); return; }
	if (MenuPage == PageHangar) { HangarKeys(Dir, (bDown ? 1 : 0) - (bUp ? 1 : 0)); return; }
	if (MenuPage == PageContracts) { ContractKeys(G, Dir, (bDown ? 1 : 0) - (bUp ? 1 : 0), bGo); return; }
	if (MenuPage == PageCampaign) { CampaignKeys(PC, G, Dir, (bDown ? 1 : 0) - (bUp ? 1 : 0), bGo); return; }
	if (MenuPage != PagePlay) return;

	const TArray<int32> Items = PlayItems(G, MenuTab);
	int32 I = Items.IndexOfByKey(MenuFocusItem);
	if (I == INDEX_NONE) I = Items.Num() - 1;
	// the map grid has two rows: up / down move inside it before leaving it
	const int32 Map = G->MapChoice(), PerRow = 4;
	if (Items[I] == FMap && bDown && Map + PerRow < ARobotDuelGameMode::MapChoices) G->SetMapChoice(Map + PerRow);
	else if (Items[I] == FMap && bUp && Map - PerRow >= 0) G->SetMapChoice(Map - PerRow);
	else if (bUp) I = (I + Items.Num() - 1) % Items.Num();
	else if (bDown) I = (I + 1) % Items.Num();
	MenuFocusItem = Items[I];
	if (Dir != 0)
	{
		const int32 Size = SizeOf(G->Mode);
		const int32 Sizes = G->IsOnlineHost() ? 2 : 3;
		switch (MenuFocusItem)
		{
		case FSize: G->SetMode(ModeOf(FMath::Clamp(Size + Dir, 0, Sizes - 1), G->IsWatchMode())); break;
		case FPilot: G->SetMode(ModeOf(Size, !G->IsWatchMode())); break;
		case FMap: G->MenuStep(ERobotMenuRow::Map, Dir); break;
		case FObjective: G->MenuStep(ERobotMenuRow::Objective, Dir); break;
		case FRounds: G->MenuStep(ERobotMenuRow::Rounds, Dir); break;
		case FEnemyAI: G->MenuStep(ERobotMenuRow::RedSkill, Dir); break;
		case FAllyAI: G->MenuStep(ERobotMenuRow::BlueSkill, Dir); break;
		case FBlue: G->MenuStep(ERobotMenuRow::BlueRobot, Dir); break;
		case FRed: G->MenuStep(ERobotMenuRow::RedRobot, Dir); break;
		case FBlueGear: G->MenuStep(ERobotMenuRow::BlueGear, Dir); break;
		case FRedGear: G->MenuStep(ERobotMenuRow::RedGear, Dir); break;
		case FBlueFusion: G->MenuStep(ERobotMenuRow::BlueFusion, Dir); break;
		case FRedFusion: G->MenuStep(ERobotMenuRow::RedFusion, Dir); break;
		default: break;
		}
	}
	if (bGo && MenuFocusItem == FStart) G->StartMatch();
	else if (Hit(EKeys::Enter)) MenuFocusItem = FStart; // Enter anywhere else jumps to Start instead of launching by surprise
}

// ------------------------------------------------------------------ review commands

#if !UE_BUILD_SHIPPING
namespace
{
	ARobotDuelHUD* MenuHud(UWorld* W)
	{
		APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		return PC ? Cast<ARobotDuelHUD>(PC->GetHUD()) : nullptr;
	}

	/** rd.MenuPage <0 home|1 play|2 friends|3 workshop> [tab] [team on camera]: open a menu page (screenshots, reviews). */
	void MenuPageCmd(const TArray<FString>& Args, UWorld* W)
	{
		ARobotDuelHUD* H = MenuHud(W);
		ARobotDuelGameMode* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
		if (!H || !G) return;
		H->MenuSeenEntries = G->MenuEntries;
		H->MenuPage = Args.Num() > 0 ? FMath::Clamp(FCString::Atoi(*Args[0]), 0, int32(PageCampaign)) : 1;
		if (Args.Num() > 1) H->MenuTab = FMath::Clamp(FCString::Atoi(*Args[1]), 0, 2);
		if (Args.Num() > 1 && H->MenuPage == PageHangar) H->HangarTab = FMath::Clamp(FCString::Atoi(*Args[1]), 0, 3); // hangar: 0 frames, 1 guns, 2 pilot, 3 garage
		if (Args.Num() > 2) G->MenuShowTeam = FCString::Atoi(*Args[2]) ? 1 : 0;
		if (Args.Num() > 3) G->SetMode(ERobotMatchMode(FMath::Clamp(FCString::Atoi(*Args[3]), 0, 5)));
		if (Args.Num() > 4) G->SetMapChoice(FCString::Atoi(*Args[4]));
	}
	FAutoConsoleCommandWithWorldAndArgs MenuPageCommand(TEXT("rd.MenuPage"), TEXT("Open a main menu page: 0 home, 1 play, 2 friends, 3 workshop, 4 codex, 5 hangar, 6 contracts, 7 campaign. [tab 0-2] [team on camera 0/1] [mode 0-5] [map 0-7]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&MenuPageCmd));

	/** rd.MenuShot <name> [seconds] [quit]: save Saved/MenuReview/<name>.png after a delay (works with -RenderOffscreen). */
	void MenuShotCmd(const TArray<FString>& Args, UWorld* W)
	{
		if (!W || Args.Num() == 0) return;
		const FString File = FPaths::ProjectSavedDir() / TEXT("MenuReview") / (Args[0] + TEXT(".png"));
		const float Delay = Args.Num() > 1 ? FMath::Max(0.1f, FCString::Atof(*Args[1])) : 20.f;
		const bool bQuit = Args.Contains(TEXT("quit"));
		FTimerHandle Shot, Quit;
		W->GetTimerManager().SetTimer(Shot, [File] { FScreenshotRequest::RequestScreenshot(File, false, false); }, Delay, false);
		if (bQuit) W->GetTimerManager().SetTimer(Quit, [] { FPlatformMisc::RequestExit(false); }, Delay + 2.f, false);
	}
	FAutoConsoleCommandWithWorldAndArgs MenuShotCommand(TEXT("rd.MenuShot"), TEXT("Save a screenshot of the current screen to Saved/MenuReview/<name>.png after [seconds], then [quit]."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&MenuShotCmd));

	/** rd.MenuThumbs [quit]: photograph every map from above into Saved/MenuThumbs (the source of Content/Data/MenuMaps). */
	struct FMenuThumbs
	{
		TWeakObjectPtr<UWorld> World; FTimerHandle Timer; int32 Map = -1; double Ready = 0.; bool bShot = false, bQuit = false; FString Dir;
		void Step()
		{
			UWorld* W = World.Get();
			if (!W || W->GetRealTimeSeconds() < Ready) return;
			ARobotDuelGameMode* G = W->GetAuthGameMode<ARobotDuelGameMode>();
			ARobotDuelHUD* H = MenuHud(W);
			if (!G || !H) return;
			if (Map >= 0 && !bShot)
			{
				FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("map%d.png"), Map), false, false);
				bShot = true; Ready = W->GetRealTimeSeconds() + 1.5; return;
			}
			if (++Map >= ARobotDuelGameMode::MapChoices)
			{
				W->GetTimerManager().ClearTimer(Timer);
				G->bMenuMapOverview = false; H->bMenuHidden = false; G->SetMapChoice(0);
				UE_LOG(LogTemp, Display, TEXT("MENU_THUMBS_COMPLETE dir=%s"), *Dir);
				if (bQuit) FPlatformMisc::RequestExit(false);
				return;
			}
			H->bMenuHidden = true; G->bMenuMapOverview = true;
			G->SetMode(ERobotMatchMode::VsAI);
			G->SetMapChoice(Map);
			for (ARobotPawn* R : G->Robots) if (R) R->SetActorHiddenInGame(true);
			bShot = false; Ready = W->GetRealTimeSeconds() + 9.;
		}
	};
	TSharedPtr<FMenuThumbs> ActiveThumbs;
	void MenuThumbsCmd(const TArray<FString>& Args, UWorld* W)
	{
		if (!W) return;
		auto T = MakeShared<FMenuThumbs>();
		T->World = W; T->bQuit = Args.Contains(TEXT("quit")); T->Dir = FPaths::ProjectSavedDir() / TEXT("MenuThumbs");
		IFileManager::Get().MakeDirectory(*T->Dir, true);
		T->Ready = W->GetRealTimeSeconds() + 1.;
		ActiveThumbs = T;
		W->GetTimerManager().SetTimer(T->Timer, [T] { T->Step(); }, 0.05f, true);
	}
	FAutoConsoleCommandWithWorldAndArgs MenuThumbsCommand(TEXT("rd.MenuThumbs"), TEXT("Photograph every map from above for the menu's map cards. [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&MenuThumbsCmd));
}
#endif
