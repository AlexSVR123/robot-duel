// Player controls (custom pilot bindings are saved in RobotVideoSettings):
//   Arcade WASD movement; Classic W/S throttle, A/D turn, Z/X sidestep; mouse aims the torso.
//   Left mouse = left arm, right mouse = right arm, Space = shoulder guns, J = ability by default.
//   Auto aim: Y hold, Q/E targets, R/T/F/G/C/V major parts by default.
//   Tab or M = back to the main menu.
// Main menu: mouse, or arrow keys / W S to pick a row, A D / left right to change it, Enter to start.
// Watching AI vs AI: 1 follow blue, 2 follow red, 3 overview (C cycles), mouse turns the overview, wheel zooms.
// Salvage war: B opens the shop inside a blue dome, or the hangar at your base / while you wait to respawn (B, Esc or Tab closes).
// Results: Enter = rematch, Tab / M = menu.
// Discrete pilot bindings are read from the settings; no input assets are needed.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "RobotNet.h"
#include "RobotDuelGameMode.h"
#include "RobotPartLock.h"
#include "RobotLeaveAsk.h"
#include "RobotPlayerController.generated.h"

class ARobotPawn;
struct FHudButton;

UCLASS()
class ROBOTDUEL_API ARobotPlayerController : public APlayerController
{
	GENERATED_BODY()
public:
	ARobotPlayerController();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void PlayerTick(float DeltaTime) override;
	virtual bool InputKey(const FInputKeyEventArgs& Params) override;
	virtual void FlushPressedKeys() override;
	/** Poll gameplay keys only after a fresh press following a control handover. */
	bool IsPilotKeyDown(const FKey& Key) const;
	/** Server respawn: discard cached inputs on the owning client as well as locally. */
	UFUNCTION(Client, Reliable) void ClientResetPilotInput();
	virtual void PawnLeavingGame() override;
	/** Retained until Logout hands the pawn to AI; the engine normally destroys it first. */
	TWeakObjectPtr<ARobotPawn> DepartingRobot;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Robot Duel") float MouseSensitivity = 0.15f;

	/** Where the crosshair points (world cm) and what is under it. */
	FVector AimPoint = FVector::ZeroVector;
	FString AimLabel;
	bool bAimOnEnemy = false;
	/** Living hostile robot currently under the crosshair, including a targeted drone's owner. */
	TWeakObjectPtr<ARobotPawn> CrosshairRobot;
	/** Local experimental fire-control selection. Only normal aim intent reaches the host. */
	FRobotPartLockState PartLock;
#if !UE_BUILD_SHIPPING
	/** Scoped by the explicit disposable-profile input review, never by ordinary offscreen launch. */
	bool bPartLockReviewInput = false;
#endif
	ARobotPawn* TargetedEnemy() const;
	/** Inspect the wreck after a match without the results card covering it. */
	bool bInspectResults = false;
	float FreeCameraSpeed = 1000.f;
	/** Remains available as a compact button when the camera/speed panel is folded. */
	bool bInspectionControlsVisible = true;
	UFUNCTION(Exec) void RdControls();
	/** Settings screen (Esc or O in a match, O or the Settings button in the menu). */
	bool bSettingsOpen = false;
	int32 SettingsRow = 0;
	bool bAimSettingsOpen = false;
	int32 AimSettingsRow = 0;
	/** Hidden hit-feedback tuning page (Ctrl+Shift+H on the settings screen, RobotHitCallouts.h). */
	bool bHitsDevOpen = false;
	int32 HitsDevRow = 0;
	bool bRebindingPartLock = false;
	int32 PartLockRebindAction = 0;
	FString PartLockBindMessage;
	void BeginAimKeyBinding(int32 Binding);
	void OpenSettings();
	void CloseSettings();
	/** Issue #168: the settings screen asks "Leave the match?" before a match in progress is left (RobotLeaveAsk.h). */
	FRobotLeaveAsk LeaveAsk;
	/** Tab held during a match: the table of every pilot so far (issue #168). Set by a press nothing else took. */
	bool bLiveTable = false;
	/** The countdown or the fight (on an online client, the host's); a finished match is left without a question. */
	bool MatchInProgress() const;
	/** Opens the settings with the question on top; outside a match in progress it leaves at once. */
	void AskLeaveMatch(bool bFromFight);
	/** Leaves now: the host or an offline game goes to the menu, an online client disconnects. */
	void LeaveMatch();
	/** Mouse position in HUD canvas pixels, excluding camera bars and safe zones. */
	FVector2D MousePos = FVector2D::ZeroVector;

	// ---- console commands (press ` in game) ----
	/** RdPlayer <preset index> */
	UFUNCTION(Exec) void RdPlayer(int32 Preset);
	/** RdEnemy <preset index, -1 random> */
	UFUNCTION(Exec) void RdEnemy(int32 Preset);
	/** RdDifficulty easy|normal|hard */
	UFUNCTION(Exec) void RdDifficulty(const FString& Level);
	/** Watch two AI robots fight. */
	UFUNCTION(Exec) void RdWatch();
	/** Play against the AI again. */
	UFUNCTION(Exec) void RdDuel();
	/** Start an arena team-elimination match: you + two AI versus three AI. */
	UFUNCTION(Exec) void RdTeam3v3();
	/** Next matches on the large Salvage war map (either mode; full war rules come in a later port step). */
	UFUNCTION(Exec) void RdWar();
	/** Start a Salvage war on the sunny city park map. */
	UFUNCTION(Exec) void RdCity();
	/** Start a war on the village map. */
	UFUNCTION(Exec) void RdVillage();
	/** 5 vs 5 on Frostpeak Pass, the winter mountain map. */
	UFUNCTION(Exec) void RdWinter();
	/** Next matches in the small arena. */
	UFUNCTION(Exec) void RdArena();
	/** RdUiScale 1.3: size of the menu and HUD text (1 = the old small size). */
	UFUNCTION(Exec) void RdUiScale(float Scale);
	/** RdSpeed 0 pauses; positive values resume at 0.1 to 2 times normal speed. */
	UFUNCTION(Exec) void RdSpeed(float Multiplier);
	UFUNCTION(Exec) void RdPause();
	UFUNCTION(Exec) void RdCamera(const FString& Mode);
	UFUNCTION(Exec) void RdRestart();
	/** Back to the main menu. */
	UFUNCTION(Exec) void RdMenu();
	/** Open the video / sound settings. */
	UFUNCTION(Exec) void RdSettings();
	/** List the presets in the log. */
	UFUNCTION(Exec) void RdPresets();

	// ---- online ----
	/** Effect events from the server: batched 30 times a second (may drop under load) / map changes (always arrive). */
	UFUNCTION(Client, Unreliable) void ClientNetEvents(const TArray<FRobotNetEvent>& Events);
	UFUNCTION(Client, Reliable) void ClientNetEventsReliable(const TArray<FRobotNetEvent>& Events);
	/** Crates and barrels that moved. */
	UFUNCTION(Client, Unreliable) void ClientNetProps(const TArray<FRobotNetProp>& Props);
	/** Lobby: move to another slot / change your robot. */
	UFUNCTION(Server, Reliable) void ServerTakeSlot(int32 Index);
	UFUNCTION(Server, Reliable) void ServerStepPreset(int32 Dir);
	/** Lobby, from a client's own garage (RobotGarage.h): fly this preset (-1 = random), under this robot name with
	 *  this many marks (empty for a plain preset). The host checks the preset and only shows the name and marks; it
	 *  keeps nothing of anyone's garage and nothing here changes a robot's numbers. */
	UFUNCTION(Server, Reliable) void ServerPickRobot(int32 Preset, const FString& Robot, uint8 Marks);
	/** The garage robot name and marks of this controller's person: this PC's own garage, else what their game sent. */
	FString PilotRobot() const;
	int32 PilotMarks() const;
	/** Host: a remote person's garage robot, already cleaned and bounded. */
	FString NetGarageName;
	int32 NetGarageMarks = 0;
	/** Client: the garage revision last told to the host (-1 = nothing told yet). */
	int32 SentGarage = -1;
	/** Client: the garage robot its look was last worked out for. */
	FString LookRobot;
	UFUNCTION(Server, Reliable) void ServerSpectate();
	/** A spectator's game tells the host which robot it follows (null: the overview or the free camera), so the host
	 *  culls the effect and sound events round that robot rather than round the spectator's own wreck. */
	UFUNCTION(Server, Reliable) void ServerWatchRobot(ARobotPawn* Robot);
	/** Host: the robot this remote spectator follows. Client: the one last sent. */
	TWeakObjectPtr<ARobotPawn> NetWatched;
	bool bSentWatched = false;
	/** Item identifiers are re-quoted against this controller's own wallet on the server. */
	UFUNCTION(Server, Reliable) void ServerShop(uint8 Kind, const FString& Slot, const FString& Id);
	/** Quick buy is conditional on the displayed equipment and price, so stale clients never replace a new gun. */
	UFUNCTION(Server, Reliable) void ServerShopChecked(uint8 Kind, const FString& Slot, const FString& Id, uint32 ExpectedLoadoutStamp, int32 ExpectedCost);
	UFUNCTION(Server, Reliable) void ServerHire(int32 Offer);
	UFUNCTION(Client, Reliable) void ClientShopResult(bool bOk, const FString& Message);
	UPROPERTY(Replicated) FRobotPerkPick NetPerk;
	void OpenNetPerk(bool bWarRound, int32 Mk);
	void TickNetPerk(float Dt);
	UFUNCTION(Server, Reliable) void ServerPickPerk(int32 Choice);
	UFUNCTION(Client, Unreliable) void ClientConfirmedHit(ARobotPawn* Victim, float Amount, bool bShield);
	/** Your fire destroyed an enemy's gun (RobotLossFeedback.h): the HUD names it. Gun and Arm are catalogue labels. */
	UFUNCTION(Client, Reliable) void ClientPartLost(const FString& Victim, const FString& Gun, const FString& Arm, bool bMainGun);
	/** Your hit on an enemy's weak zone set off a crit (zone mode, RobotCritZones.h): the HUD names the crit and the zone. */
	UFUNCTION(Client, Reliable) void ClientCritDealt(const FString& Victim, const FString& Crit, const FString& Zone);
	/** Running total of the damage your fire has dealt to Victim (RobotHitCallouts.h), and the health left on the part
	 *  your latest hit landed on (FRobotHitCallouts::PackLeft). Cumulative, so a lost update is made good by the next. */
	UFUNCTION(Client, Unreliable) void ClientDamageDealt(ARobotPawn* Victim, float Total, uint8 PartLeft);
	/** The same, for a hit that took Share (a fifth or more) of a part's health, Amount in all: never lost, so the
	 *  count can flash for it (issue #157). */
	UFUNCTION(Client, Reliable) void ClientHeavyHit(ARobotPawn* Victim, float Total, uint8 PartLeft, float Share, float Amount);
	/** A hit-feedback fact about your fight: Kind is an ERobotHitEvent, Count its number (multi-kill, streak,
	 *  burst tier...), Name the enemy or point it names. */
	UFUNCTION(Client, Reliable) void ClientHitEvent(uint8 Kind, int32 Count, ARobotPawn* Victim, const FString& Name);
	/** Cosmetics (RobotCosmetics.h). A client tells the host which slots it wears; the host checks every id against
	 *  its own data before any robot is dressed in them. Looks only: nothing here reaches a robot's numbers. */
	UFUNCTION(Server, Reliable) void ServerSetCosmetics(const TArray<FString>& Slots, const TArray<FString>& Items);
	/** The slots this controller's person wears: the local profile for the person at this PC, else what their game sent. */
	TMap<FString, FString> PilotCosmetics() const;
	/** Host: a remote person's slots, already checked. */
	TMap<FString, FString> NetCosmetics;
	/** Client: the cosmetics revision last sent to the host (-1 = nothing sent yet). */
	int32 SentCosmetics = -1;
	/** Public lobbies (RobotOnlineLobby.cpp). A client tells the host its pilot rank: one bounded number, shown
	 *  beside the name and used to split people across teams. Nobody checks it and it never changes a robot. */
	UFUNCTION(Server, Reliable) void ServerSetPilotRank(int32 Rank);
	/** The rank of this controller's person: the local profile at this PC, else what their game sent. */
	int32 PilotRank() const;
	/** Host: a remote person's rank, already bounded. Client: the rank last sent (-1 = nothing sent yet). */
	int32 NetRank = 0, SentRank = -1;
	/** Host: when this person's rank last changed, so a game that keeps changing it cannot keep reshuffling the lobby. */
	double NetRankAt = -100.;
	/** The host is about to close this person's connection, and why (ERobotSessionEnd): their menu says it plainly. */
	UFUNCTION(Client, Reliable) void ClientSessionEnded(uint8 Why);
	/** Host: the Remove button asks twice. The player id it was pressed for, and when. */
	int32 RemoveAsk = INDEX_NONE;
	double RemoveAskAt = -100.;
	/** The Join box in the menu has the keyboard. */
	bool bTypingAddress = false;
	/** Online buttons (host menu, client lobby, results). Returns true when it handled the action. */
	bool DoNetButton(const FHudButton& B);

private:
	/** Online client: lobby, waiting and results screens. Returns true when the frame's input is used up. */
	bool TickClient(float Dt);
	void TickAddressBox();
	class ARobotDuelGameMode* GM() const;
	void SetUIMode(bool bUI);
	void TickMenu(ARobotDuelGameMode* G);
	void TickResults(ARobotDuelGameMode* G);
	void TickWatch(ARobotDuelGameMode* G, float Dt);
	void TickSettings(ARobotDuelGameMode* G);
	/** The leave question's Stay: back to the settings, or to the fight when M opened it there. */
	void StayInMatch();
	/** Arcade steering: camera-relative W/A/S/D turned into throttle, turn and sidestep for the robot. */
	void ArcadeSteer(ARobotPawn* P, float Fwd, float Side, float CamYawDeg);
	bool bPausedForSettings = false;
	void DoButton(ARobotDuelGameMode* G, const FHudButton& B);
	/** Clicked menu button under the mouse this frame, if any. */
	const FHudButton* ClickedButton();
	bool bUIMode = false;
	bool bUIModeSet = false;
	void ResetPilotInput(bool bResetViewControls = true);
	void RefreshPilotInputContext();
	TSet<FKey> PilotKeysNeedPress;
	/** Fresh numeric/navigation events in arrival order; retain category -> item taps across a rendered page. */
	TArray<TPair<int32,double>> ShopInputQueue;
	int32 TakeShopInput(bool bPageReady = true);
	uint16 PilotInputContext = 0;
	bool bPilotInputContextSet = false;
	bool bPartLockMatchActive = false;
	/** Open the starter armory once for this match, including a replicated client view. */
	TWeakObjectPtr<class ARobotWar> OpeningShopSeen;
	bool bOpeningShopWasActive = false;
};
