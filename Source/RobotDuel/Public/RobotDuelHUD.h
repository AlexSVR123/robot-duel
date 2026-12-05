// HUD drawn with the Canvas (no widget assets needed):
//  - main menu: mode cards, robot pickers for both sides with a summary of each, AI skill, start / quit,
//    and name tags over the two robots on show;
//  - battle: a damage panel per robot in the top corners: a front-view robot profile with every part and gun
//    painted by its health (plate rim, fire outline, cross when destroyed), plus plates, pilot, heat, guns, superpower,
//    crosshair with the part under it, combat log, floating damage numbers, countdown;
//  - results: winner, one table of every pilot ranked by match score (RobotMatchTableHUD.cpp), experience, rematch / menu buttons.
// Every clickable thing is registered as an FHudButton while drawing; the player controller hit-tests them.
// Replace with UMG widgets when the art direction is set; all the data is on ARobotPawn and the game mode.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "RobotDuelGameMode.h"
#include "RobotCanvasInput.h"
#include "RobotTeamTable.h"
#include "RobotLocale.h"
#include "RobotDuelHUD.generated.h"

class ARobotPawn;
class UFont;
struct FRobotWeapon;
struct FRobotFusionShopCache;
struct FRobotShopKeyboardState;
struct FWarItem;

struct FRobotPartDamageFlash
{
	float PreviousHp=0.f,PreviousMax=0.f,Strength=0.f;
	double AtReal=-100.;
};
/** One direction incoming fire came from, for the arcs round the middle of the screen. */
struct FRobotIncomingArc { float Bearing = 0.f; double At = 0.; bool bTraced = false; };

/** A clickable area of the HUD (rebuilt every frame). */
struct FHudButton
{
	FBox2D Box = FBox2D(ForceInit);
	/** mode, step, start, rematch, menu, quit */
	FName Action;
	ERobotMenuRow Row = ERobotMenuRow::Start;
	int32 Arg = 0;
	bool bEnabled = true;
};

#if !UE_BUILD_SHIPPING
struct FRobotWeaponHudRegion
{
	FBox2D Box;
	TWeakObjectPtr<const ARobotPawn> Robot;
	FString Weapon;
};
#endif

UCLASS()
class ROBOTDUEL_API ARobotDuelHUD : public AHUD
{
	GENERATED_BODY()
public:
	virtual void DrawHUD() override;
	/** Overall size of the menu and HUD (text and panels) on top of the resolution scaling. RdUiScale changes it. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") float UiScale = 1.35f;
	/** Status text size independent of panel width; saved through Settings. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") float HudTextScale = 1.f;
	/** The enabled button under a screen point, or null. */
	const FHudButton* ButtonAt(const FVector2D& P) const;
	/** Read the pointer in the coordinate space of the last rendered buttons. */
	bool CanvasMousePosition(FVector2D& P) const;
	/** A preview button of the hidden hit feedback page (RobotHitCalloutsHUD.cpp). */
	void HitsPreview(int32 Index);
	/** Catalog navigation and ingredient purchases; all transactions use War::Quote/Buy. */
	void ShopAction(FName Action,int32 Arg);
	/** Numbered category -> item navigation. A true return consumes the key. */
	bool OpenShopCategory(int32 Category);
	bool ShopNumber(int32 Digit);
	bool ShopKeyboardReady() const;
	bool ShopBack();
	bool ShopConfirm();
	bool ShopKeyboardPage(int32 Direction);
	// ---- main menu (RobotMenuHUD.cpp): home screen, match setup, friends, workshop ----
	/** A "menu_*" button was clicked (page changes, tabs, quit confirmation). */
	void MenuAction(FName Action,int32 Arg);
	/** Keyboard navigation of the current menu page; called by the player controller every menu frame. */
	void MenuKeys(class ARobotPlayerController* PC,ARobotDuelGameMode* G);
	/** 0 home, 1 match setup, 2 play online (public lobbies, host, join), 3 workshop, 4 codex, 5 hangar, 6 contracts, 7 campaign. */
	int32 MenuPage=0;
	/** Hangar page: 0 frames, 1 guns, 2 pilot, 3 garage. */
	int32 HangarTab=0;
	/** Right panel of the match setup: 0 loadouts, 1 gear and fusion, 2 online lobby. */
	int32 MenuTab=0;
	int32 MenuSeenEntries=0;
	/** Draw nothing in the menu (map thumbnail capture). */
	bool bMenuHidden=false;
#if !UE_BUILD_SHIPPING
	const TArray<FHudButton>& ReviewButtons()const{return Buttons;}
	const FRobotCanvasInput& ReviewCanvasInput()const{return CanvasInput;}
	TArray<const ARobotPawn*> ReviewPinnedRobots() const;
	ARobotPawn* ReviewEnemyPanel(ARobotDuelGameMode* G) const{return EnemyPanelRobot(G);}
	FString ReviewWeaponInfo(const ARobotPawn& R,const FRobotWeapon& Gun) const{return WeaponInfo(R,Gun);}
	const TArray<FRobotWeaponHudRegion>& ReviewWeaponRegions() const{return WeaponRegions;}
	const TArray<FRobotTeamHudRegion>& ReviewTeamRegions() const{return TeamRegions;}
	const FString& ReviewTooltip() const{return ItemTooltip.Text;}
	const TArray<FString>& ReviewFeedMessages() const{return CombatFeedMessages;}
	int32 ReviewShopCategory() const;
	bool ReviewShopCategories() const;
	bool ReviewShopConfirmation() const;
	TArray<FString> ReviewShopNumberedIds() const;
	FString ReviewShopNumberedMount(int32 Index) const;
	TOptional<FVector2D> ReviewMouse;
	/** The spectator's view outline on the minimap as last drawn (screen points: top-left, top-right, bottom-right, bottom-left); empty when not shown. */
	TArray<FVector2D> ReviewMinimapView;
#endif

private:
	// ---- online (bottom of RobotDuelHUD.cpp) ----
	void DrawMenuHome(ARobotDuelGameMode* G);
	void DrawMenuPlay(ARobotDuelGameMode* G);
	void DrawMenuFriends(ARobotDuelGameMode* G);
	/** The public lobbies on the Play online page, and the message shown over the menu when an online match ended. */
	void DrawMenuLobbyList(class URobotOnlineSubsystem* On,float X,float Y,float W,float H);
	void DrawMenuNotice();
	int32 LobbyPage=0;
	void DrawMenuWorkshop(ARobotDuelGameMode* G);
	/** The fusion codex page (RobotCodexHUD.cpp): the whole tree by branch and tier, filled in from the pilot profile. */
	void DrawMenuCodex(ARobotDuelGameMode* G);
	void CodexKeys(int32 DirX,int32 DirY);
	FString CodexSelection;
	/** The contracts page (RobotContractsHUD.cpp): the ladder of bot fights and the weekly contracts. */
	void DrawMenuContracts(ARobotDuelGameMode* G);
	void ContractKeys(ARobotDuelGameMode* G,int32 DirX,int32 DirY,bool bGo);
	int32 ContractSelection=-1;
	/** The bot campaign page (RobotCampaignHUD.cpp): start a run, or between fights what the robot carries, the repair
	 *  and the next enemy. */
	void DrawMenuCampaign(ARobotDuelGameMode* G);
	void CampaignKeys(class ARobotPlayerController* PC,ARobotDuelGameMode* G,int32 DirX,int32 DirY,bool bGo);
	/** The campaign on show when no run is open (an index into DATA.campaigns), and the second press that abandons a run. */
	int32 CampaignSelection=0;
	double CampaignAbandonAsk=-100.;
	/** The hangar page (RobotHangarHUD.cpp): mastery of every frame and gun, and the cosmetics worn on each. */
	void DrawMenuHangar(ARobotDuelGameMode* G);
	void HangarAction(FName Action,int32 Arg);
	void HangarKeys(int32 DirX,int32 DirY);
	/** Put a preset robot with the selected frame or gun on show; HangarLeave puts the match's robot back. */
	void HangarShow(ARobotDuelGameMode* G);
	void HangarLeave(ARobotDuelGameMode* G);
	FString HangarFrame,HangarGun,HangarNote; // HangarNote is the English reason; it is translated when drawn.
	double HangarNoteAt=-100.;
	int32 HangarSavedPreset=MIN_int32;
	FString HangarSavedGarage;
	/** The hangar's garage tab (RobotGarageHUD.cpp): the person's own robots, with their names, looks, records and
	 *  saved builds. The selected robot is put on show; HangarLeave puts the match's robot back unless it was chosen. */
	void DrawMenuGarage(ARobotDuelGameMode* G);
	void GarageAction(FName Action,int32 Arg);
	void GarageKeys(int32 DirY);
	void GarageShow(ARobotDuelGameMode* G);
	/** Close the name box without saving. */
	void GarageTypingEnd();
	FString GarageSel,GarageNote; // GarageNote is English source; it is translated when drawn
	double GarageNoteAt=-100.,GarageDeleteAsk=-100.;
	/** A pilot's banner in a rectangle (pixels); nothing is drawn for null. The banner and title a robot wears. */
	void DrawBanner(const struct FCosmeticItem* Banner,float X,float Y,float W,float H,float Alpha=1.f);
	const struct FCosmeticItem* RobotBanner(const ARobotPawn& R) const;
	FString RobotTitle(const ARobotPawn& R) const;
	/** The name plate line, ready to draw: the pilot or robot name, a garage robot's own name, then the title. */
	FString RobotPlate(const ARobotPawn& R) const;
	/** A garage robot's marks (RobotGarage.h) as tally strokes from X to the right, in pixels. Returns the width used. */
	float DrawMarks(int32 Marks,float X,float Y,float H,const FLinearColor& Col);
	void DrawMenuRobotTag(ARobotDuelGameMode* G,float CenterX,float Bottom);
	/** Menu drawing works in design units (1920 x 1080 fitted inside the screen, MU pixels each) so no state can resize it. */
	float MenuText(const FRobotDisplay& Line,float X,float Y,const FLinearColor& Col,float Px,int32 Align=0,float MaxW=0.f,bool bLarge=false);
	/** Width of the line in menu design units, measured with the same font MenuText draws. */
	float MenuMeasure(const FRobotDisplay& Line,float Px) const;
	TArray<FString> MenuWrapLines(const FString& Str,float Px,float MaxW);
	/** Word-wrapped text; returns the Y under the last line. */
	float MenuWrap(const FRobotDisplay& Line,float X,float Y,float W,const FLinearColor& Col,float Px,float LineH=0.f);
	void MenuRect(const FLinearColor& Col,float X,float Y,float W,float H);
	void MenuPanel(float X,float Y,float W,float H,const FLinearColor& Fill,const FLinearColor& Edge);
	bool MenuHot(float X,float Y,float W,float H) const;
	FHudButton& MenuHit(float X,float Y,float W,float H,FName Action,int32 Arg=0,bool bEnabled=true);
	/** Style: 0 normal, 1 primary (accent), 2 quiet. */
	void MenuButton(float X,float Y,float W,float H,const FString& Label,FName Action,int32 Arg=0,int32 Style=0,bool bFocus=false,bool bEnabled=true,float Px=20.f);
	void MenuCard(float X,float Y,float W,float H,const FString& Title,const FRobotDisplay& Sub,bool bSelected,bool bFocus,FName Action,int32 Arg,bool bEnabled=true);
	/** "Label  < value >" with an optional wrapped note underneath. */
	void MenuStepper(float X,float Y,float W,float H,const FString& Label,const FLinearColor& LabelCol,const FRobotDisplay& Value,const FString& Note,ERobotMenuRow Row,bool bFocus,bool bEnabled=true,float LabelW=150.f);
	/** SubW wraps the subtitle in that width. Zero keeps the original single line with no limit. */
	void MenuHeader(const FString& Title,const FString& Sub,float SubW=0.f);
	void MenuBackdrop(float Strength);
	void MenuLoadThumbs();
	UPROPERTY() TArray<TObjectPtr<class UTexture2D>> MenuThumbs;
	bool bMenuThumbsLoaded=false;
	float MU=1.f,MDW=1920.f,MDH=1080.f;
	int32 MenuHomeSel=0,MenuFocusItem=0;
	double MenuQuitAsk=-100.;
	/** Online client: lobby, battle and results from the replicated match state (there is no game mode here). */
	void DrawNetClient(class ARobotNetGameState* GS);
	float DrawNetSlots(class ARobotNetGameState* GS, ARobotDuelGameMode* G, float X, float Y, float W);
	void DrawNetBattle(class ARobotNetGameState* GS);
	void DrawNetResults(class ARobotNetGameState* GS);
	void DrawMenu(ARobotDuelGameMode* G);
	void DrawBattle(ARobotDuelGameMode* G);
	void DrawInspectionControls(ARobotDuelGameMode* G);
	void DrawResults(ARobotDuelGameMode* G);
	/** Experience gained, rank progress, and the codex / mastery lines later tasks add. Height comes from ExperienceHeight. */
	void DrawExperience(const ARobotDuelGameMode* G, float X, float Y, float Width);
	float ExperienceHeight(const ARobotDuelGameMode* G) const;
	/** The results table (issue #161, RobotMatchTableHUD.cpp): every pilot of the match ranked by match score, with rank
	 *  insignia, the numbers behind the score, the team share and the match awards. Returns the height drawn; RowScale
	 *  below 1 squeezes the rows when the screen is short. */
	float DrawMatchTable(const ARobotDuelGameMode* G, float X, float Y, float W, float RowScale = 1.f);
	float MatchTableHeight(const ARobotDuelGameMode* G, float RowScale = 1.f) const;
	/** Online client: the results panel over the finished match (title, table, this person's experience). */
	void DrawClientResults(ARobotDuelGameMode* V);
	/** Issue #168: Tab held during a match shows the same table with the places so far, over the battle. */
	void DrawLiveTable(const ARobotDuelGameMode* G);
	/** Issue #168: "Leave the match?" over the settings, with what leaving costs; only its two buttons take clicks. */
	void DrawLeaveAsk(const ARobotDuelGameMode* G);
	/** The hover text box, drawn last; the results screen keeps its own tooltips although it blocks the rest. */
	void DrawTooltipBox();
	bool bResultsTooltip = false;
	/** Video / sound settings screen over everything else (main menu button, Esc or O in a match). */
	void DrawSettings(ARobotDuelGameMode* G, class ARobotPlayerController* PC);
	void DrawAimSettings(ARobotDuelGameMode* G, class ARobotPlayerController* PC);
	float DrawRobotPanel(ARobotPawn* R, float X, float Y, float W);
	/** While a panel is drawn for an enemy with rules.targetPanel / rd.TargetPanel "cues" (RobotTargetPanel.h): its
	 *  exact heat and part numbers are left out. */
	bool bPanelHidesExact = false;
	/** "Gun destroyed" under the crosshair for the pilot whose fire took it out (RobotLossFeedback.h, RobotHeatCues.cpp). */
	void DrawLossNotice(const class ARobotPawn* Pilot, float W, float H);
	// ---- hit feedback (RobotHitCallouts.h, RobotHitCalloutsHUD.cpp) ----
	/** Pilot's damage counts (over each enemy or above Sight, the crosshair), their stamps and the banners of match
	 *  moments centred on BannerX. Null Pilot: the preview of the hidden settings page, counts at FixedAnchor. */
	void DrawHitCallouts(const class ARobotPawn* Pilot, const FVector2D& Sight, float BannerX, const FVector2D* FixedAnchor = nullptr);
	void DrawHitCounter(struct FRobotHitCounter& C, const FVector2D& At, float Size, float Alpha, bool bName, double Now, const struct FRobotHitTuning& T);
	/** Text of Px pixels' height centred on Y, with a glow (0 none). Returns the height; OutWidth the width. */
	float HitsText(const FString& Shown, float X, float Y, const FLinearColor& Col, float Px, int32 Align, float Glow, float* OutWidth = nullptr);
	/** A world point on screen, held inside Margin of the edge when it is off screen or behind (bEdge). */
	FVector2D HitsScreenPoint(const FVector& World, float Margin, bool& bEdge);
	/** The announcer's "Engage!", "Victory!" and "Defeat!" as the match moves on (LocalTeam: INDEX_NONE when nobody here fights). */
	void HitsMatchCue(uint8 State, int32 LocalTeam, int32 WinningTeam);
	/** The hidden developer page of the settings screen (Ctrl+Shift+H there): every rd.Hits.* row and a preview stage. */
	void DrawHitsDev(class ARobotPlayerController* PC);
	uint8 HitsLastState = 0;
	double HitsDrawnAt = 0., HitsDemoStart = -100.;
	int32 HitsDemoStep = 0;
	void DrawCompactWeapon(const ARobotPawn& R, const FRobotWeapon& Gun, float X, float Y, float W, float Height);
	/** The robot picture of the damage panel, Height pixels square and centred on Cx (RobotBodyDoll.cpp). */
	void DrawBodyDoll(const ARobotPawn& R, float Cx, float Top, float Height);
	/** rd.BodyGallery 1: every frame's picture, healthy and damaged, for review. */
	bool DrawBodyGallery();
	FString WeaponInfo(const ARobotPawn& R,const FRobotWeapon& Gun) const;
	ARobotPawn* EnemyPanelRobot(ARobotDuelGameMode* G) const;
	float ModuleIconsHeight(const ARobotPawn& R, float Width) const;
	void DrawModuleIcons(const ARobotPawn& R, float X, float Y, float Width);
	void DrawTeamMates(ARobotDuelGameMode* G);
	float DrawTeamTable(ARobotDuelGameMode* G, float LeftTop, float RightTop, int32 LeftTeam);
	void DrawCombatFeed(ARobotDuelGameMode* G, int32 LocalTeam);
	void UpdatePartDamageFeedback(ARobotDuelGameMode* G);
	void DrawPartDamageFlash(const ARobotPawn& R,FName Part,float X,float Y,float W,float H,float SizeScale=1.f);
	TMap<TWeakObjectPtr<const ARobotPawn>,TMap<FName,FRobotPartDamageFlash>> PartDamageFlashes;
	/** Where incoming fire came from: one fading arc round the middle of the screen per direction (RobotIncomingHUD.cpp). */
	void DrawIncomingArcs(ARobotDuelGameMode* G);
	TArray<FRobotIncomingArc> IncomingArcs;
	TWeakObjectPtr<const ARobotPawn> IncomingRobot;
	double IncomingSeenAt = -1.e9;
	TArray<FString> CombatFeedMessages;
	/** A gun or module icon. Guns are painted pictures (RobotWeaponIcons.h): Color sets their opacity and an MK bar, or tints them when bTintWeapon is set. */
	void DrawLoadoutIcon(const FString& Id, bool bModule, float X, float Y, float Size, const FLinearColor& Color, bool bTintWeapon = false);
	bool DrawIconGallery();
	void DrawObserverMarkers(ARobotDuelGameMode* G);
	/** Depth-tested overhead pins: colored head/stem and a camera-facing health halo. */
	UPROPERTY() TArray<TObjectPtr<class UInstancedStaticMeshComponent>> RobotPinMeshes;
	TArray<TWeakObjectPtr<const ARobotPawn>> PinRobots;
	TArray<int32> PinHealth;
	TArray<uint64> PinFrame;
	void TidyRobotPins();
	static FLinearColor MkColor(int32 Mk);
	/** Perk cards: battle start (centre of the screen) or a war perk round (bottom right, the fight goes on). */
	void DrawPerks(ARobotDuelGameMode* G);
	/** Word-wrap to lines no wider than MaxW at this text scale. */
	TArray<FString> Wrap(const FRobotDisplay& Line, float Scale, float MaxW);
	// Salvage war: score / clock / credits bar, hint line, minimap, shop and hangar screens
	void DrawWar(ARobotDuelGameMode* G, class ARobotWar* War);
	void DrawObjectives(ARobotDuelGameMode* G,class ARobotWar* War);
	void DrawControlBadge(class ARobotWar* War,int32 Point,float X,float Y,float Radius,bool bSmall=false);
	void DrawMinimap(ARobotDuelGameMode* G, class ARobotWar* War, float Cx, float Cy, float Rpx);
	void DrawShop(class ARobotWar* War);
	/** A few understandable first purchases, with the full catalog always available. */
	void DrawShopStart(class ARobotWar* War,float Y0,float X,float Width);
	void DrawShopCategories(class ARobotWar* War,float Y0,float X,float Width);
	void DrawShopKeys(class ARobotWar* War,float X0,float Y0);
	/** Under the shop window: the next step of the saved build of the garage robot in play (RobotGarage.h). It
	 *  points; "shop_plan" opens that item in the catalog, and buying it is still the person's own click. */
	void DrawShopPlan(class ARobotWar* War,float X0,float Y,float W);
	bool ShopBuyExact(const FWarItem& Item,bool bConfirmed=false,int32 ExpectedCost=-1);
	TSharedPtr<FRobotShopKeyboardState> ShopKeys;
	void DrawFusionTree(class ARobotWar* War,float X0,float Y0,float CX,float CW,float RX,float RW);
	TSharedPtr<FRobotFusionShopCache> FusionCache;
	int32 ShopTab=5,ShopGroup=0,ShopPage=0,ShopSlot=-1;
	bool bShopAffordableOnly=false;
	bool bShopSlotExplicit=false;
	FString ShopLoadoutSignature;
	uint64 LastShopFrame=MAX_uint64;
	FString ShopSelection;
	TArray<FString> ShopCardIds;
	TArray<FString> ShopRecipeHistory;
	bool bShopFocusSelection=false;
	void DrawHangar(class ARobotWar* War);
	void Circle(float Cx, float Cy, float R, const FLinearColor& Col, float Thick = 1.f, int32 Segs = 48);
	/** Superpowers on screen: enemies a Spotter revealed to ViewTeam (through walls), and the flash and beep when Pilot's power is ready. */
	void DrawSuperSignals(class ARobotPawn* Pilot, int32 ViewTeam);
	TWeakObjectPtr<class ARobotPawn> SuperSignalRobot;
	int32 SuperSignalStock = 0;
	float SuperSignalAt = -100.f;

	// drawing helpers (sizes in pixels at 1080p, scaled by S)
	void Panel(float X, float Y, float W, float H, const FLinearColor& Fill, const FLinearColor& Edge);
	void Bar(float X, float Y, float W, float H, float Frac, const FLinearColor& Col);
	void Outline(float X, float Y, float W, float H, const FLinearColor& Col, float T = 1.f);
	/** Align: 0 left, 1 centre, 2 right. Normal text elides at MaxW. bShrink scales the line down to MaxW before that, for buttons and labels. */
	float Text(const FRobotDisplay& Line, float X, float Y, const FLinearColor& Col, float Scale = 1.f, int32 Align = 0, bool bBig = false, float MaxW = 0.f, bool bShrink = false);
	float TextFontScale(float RequestedScale, bool bBig = false);
	bool Hovered(float X, float Y, float W, float H) const;
	FHudButton& AddButton(float X, float Y, float W, float H, FName Action, int32 Arg = 0, bool bEnabled = true);
	/** Text button with a hover state. */
	void TextButton(float X, float Y, float W, float H, const FRobotDisplay& Label, FName Action, int32 Arg, const FLinearColor& Fill, const FLinearColor& Ink, float TextScale = 1.f);
	static FLinearColor HpColor(float F);

	TArray<FHudButton> Buttons;
#if !UE_BUILD_SHIPPING
	TArray<FRobotWeaponHudRegion> WeaponRegions;
	TArray<FRobotTeamHudRegion> TeamRegions;
#endif
	FRobotCanvasInput CanvasInput;
	FVector2D Mouse = FVector2D(-1.f, -1.f);
	float S = 1.f;
	bool bStatusText = false;
	FRobotDisplay ItemTooltip;
};
