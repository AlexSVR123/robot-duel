// Hit feedback (issue #146): what a pilot is told about the damage their own fire does.
//
//  - Damage dealt: one running count per enemy you are hurting, drawn over that enemy or above the crosshair
//    (rd.Hits.CounterPlace). It rolls up to the true total and kicks on every hit. After rd.Hits.CounterHold seconds
//    without a hit it fades over rd.Hits.CounterFade; a hit while it still shows brings it back, and once it is gone
//    the next hit starts a new count.
//  - The count's colour (issue #157) is the health left on the part the latest hit landed on: light grey on a healthy
//    part, then yellow, orange and red, reached at rd.Hits.PartLow, below which the figure pulses. It also grows a
//    little as the part runs out, so the state never rests on colour alone. One hit that takes rd.Hits.BigHit of a
//    part's health or more flashes the figure big and bright, the more the bigger the share (most at 95%).
//  - Bursts: that windowed damage reaching rd.Hits.Burst1/2/3 stamps a callout on the count, once per tier per count.
//  - Parts your fire breaks (arm, leg, gun, the main gun, the cockpit) stamp the count too.
//  - Match moments get a banner: a kill, kills in a row inside rd.Hits.MultiWindow, kill streaks, the first kill of the
//    match, ending someone's streak, payback on whoever last took you out, the last one standing on your team, holding
//    off rd.Hits.OutnumberedBy attackers, and control points taken with you on them or lost by your team.
//  - The announcer (RobotAnnouncer.h) speaks the bigger ones; the "Announcer" setting can make it text only or off.
//
// The server (or the offline game) decides every part, kill and point: FRobotHitCallouts::Report* are called from
// combat and the war rules, and a pilot playing online is told through ARobotPlayerController::ClientHitEvent. Dealt
// damage comes from URobotCombatSubsystem::CreditSupers, the same figure as the "Damage dealt" stat; online it reaches
// the pilot as a running total per enemy (ClientDamageDealt, unreliable: a lost update is made good by the next).
// "One hit" is everything one attacker's fire did to one robot in one frame (a rocket's splash over three plates, a
// shotgun's pellets); the part that took most of it is the part the hit landed on. Online the server sends that part's
// health with the running total, and hits that took a fifth of a part or more in full (ClientHeavyHit), so the pilot's
// own rd.Hits.BigHit decides the flash. Bursts are judged where the count is drawn. The HUD keeps real time, so slow
// motion does not stretch it.
//
// Every threshold and window is a console variable rd.Hits.* and a row on a hidden page of the settings screen
// (Ctrl+Shift+H there), saved to GameUserSettings.ini, so they can be tuned without a rebuild. docs/HIT_FEEDBACK.md.
#pragma once

#include "CoreMinimal.h"

class ARobotPawn;
class AController;
class UWorld;

/** What happened. The order is part of the network message (ClientHitEvent): add new kinds at the end. */
enum class ERobotHitEvent : uint8
{
	None,
	/** Count: the burst tier, 1..3. */
	Burst,
	ArmOff, LegOff, GunOff,
	/** The enemy's main gun went (on its own or with the arm that carried it). */
	Disarmed,
	CockpitBreach,
	/** Count: kills in a row inside the multi-kill window, 1 for a single kill. */
	Kill,
	FirstKill,
	/** Count: the streak's length (kills without dying). */
	Streak,
	/** You ended an enemy's streak. Count: its length. */
	StreakEnded,
	Payback,
	LastStanding,
	/** Count: how many attackers you held off. */
	HeldLine,
	PointTaken,
	PointLost,
	Engage,
	Victory,
	Defeat,
	Max
};

/** The settings behind the feedback: console variables rd.Hits.<Name>, the hidden settings page and GameUserSettings.ini. */
enum class ERobotHitTune : uint8
{
	CounterPlace, CounterHold, CounterFade,
	PartLow, BigHit,
	BurstWindow, Burst1, Burst2, Burst3,
	MultiWindow, Streak1, Streak2, Streak3,
	OutnumberedBy, OutnumberedWindow, OutnumberedClear,
	CalloutTime, VoiceGap, VoiceMaxAge, Callouts,
	Count
};

/** Where the damage count is drawn (rd.Hits.CounterPlace). */
enum class ERobotCounterPlace : uint8 { OverEnemy, AboveCrosshair, Off };

/** The values in force, read once where they are needed (plain numbers, so the rules below can be tested alone). */
struct ROBOTDUEL_API FRobotHitTuning
{
	ERobotCounterPlace Place = ERobotCounterPlace::OverEnemy;
	float Hold = 2.f, Fade = 1.f;
	/** Health left on the hit part (0..1) where the count is red and pulses; share of a part one hit must take to flash. */
	float PartLow = .15f, BigHit = .4f;
	float BurstWindow = 1.f;
	float Burst[3] = { 120.f, 200.f, 300.f };
	float MultiWindow = 4.f;
	int32 Streak[3] = { 3, 5, 7 };
	int32 OutnumberedBy = 3;
	float OutnumberedWindow = 8.f, OutnumberedClear = 4.f;
	float CalloutTime = 2.4f, VoiceGap = .2f, VoiceMaxAge = 2.5f;
	bool bCallouts = true;

	/** The console variables now (game thread). */
	static FRobotHitTuning Current();

	// ---- the rows of the hidden settings page ----
	static float Get(ERobotHitTune Row);
	/** Clamped to the row's range and saved. */
	static void Set(ERobotHitTune Row, float Value);
	static void Step(ERobotHitTune Row, int32 Dir);
	static float Default(ERobotHitTune Row);
	/** English label, its value as shown, a one-line hint, the console variable. */
	static FString Label(ERobotHitTune Row);
	static FString Value(ERobotHitTune Row);
	static FString Hint(ERobotHitTune Row);
	static FString ConsoleName(ERobotHitTune Row);
	/** Every row back to its default, saved. */
	static void ResetAll();
	/** GameUserSettings.ini [RobotDuel.HitFeedback] into the console variables (once; FRobotVideo::LoadAndApply). */
	static void Load();
	static void Save();
};

/** One running damage count on one enemy (real seconds). */
struct ROBOTDUEL_API FRobotDamageCount
{
	float Total = 0.f;
	/** What the HUD shows: it rolls toward Total. */
	float Shown = 0.f;
	double First = -100., Last = -100.;
	float LastAmount = 0.f;
	/** The highest burst tier already called in this count. */
	int32 Tier = 0;
	/** (time, amount) of the hits inside the burst window. */
	TArray<FVector2D> Recent;
	/** Bumped by every hit, for the kick. */
	uint64 Hits = 0;
	/** Health left (0..1) on the part the latest hit landed on; 1 until a hit says which part. */
	float PartLeft = 1.f;
	/** The latest hit that took a large share of a part: the share (0..1+), its damage and when. */
	float HeavyShare = 0.f, HeavyAmount = 0.f;
	double HeavyAt = -100.;

	/** 1 while the count holds, then down to 0 over the fade. */
	float Visibility(double Now, float Hold, float Fade) const;
	bool IsLive(double Now, float Hold, float Fade) const { return Visibility(Now, Hold, Fade) > 0.f; }
	/** A hit of Amount at Now on a part with Left (0..1) of its health still on; Left < 0: no part (a shield). A count
	 *  that has faded out starts again. Returns the burst tier this hit reaches for the first time in the count (1..3),
	 *  else 0. */
	int32 Add(float Amount, double Now, const FRobotHitTuning& T, float Left = -1.f);
	/** The hit just added took Share of its part's health (Amount in all): the HUD flashes it when that is big. */
	void Heavy(float Share, float Amount, double Now);
	/** Damage inside the burst window that ends at Now. */
	float Windowed(double Now, float Window) const;
	/** 0..3: the tier a windowed figure reaches. */
	static int32 TierOf(float Windowed, const FRobotHitTuning& T);
	/** 0 (cool) .. 3 (the top tier), smooth between tiers: the burst meter's colour. */
	static float Heat(float Windowed, const FRobotHitTuning& T);
	/** 0 (a healthy part: grey) .. 3 (at or under PartLow: red), smooth: the count's colour and size. Unknown: 0. */
	static float Danger(float Left, const FRobotHitTuning& T);
	/** Under PartLow: the figure pulses. */
	static bool IsLow(float Left, const FRobotHitTuning& T);
	/** 0 when one hit took less than BigHit of its part; from there .25 up to 1 at 95% of the part. */
	static float BigPower(float Share, const FRobotHitTuning& T);
	/** The smallest share the server reports as a heavy hit; the pilot's BigHit can't go under it. */
	static constexpr float HeavyFloor = .2f;
};

/** Kills in a row and the streak of one pilot (game seconds). */
struct ROBOTDUEL_API FRobotKillChain
{
	double LastKill = -1.e9;
	int32 Chain = 0, Streak = 0;
	/** A kill at Now: the chain length (1 = a single kill). */
	int32 Kill(double Now, float Window)
	{
		Chain = Now - LastKill <= Window ? Chain + 1 : 1;
		LastKill = Now; ++Streak;
		return Chain;
	}
	void Died() { LastKill = -1.e9; Chain = 0; Streak = 0; }
	/** 1..3 when Streak just reached threshold 1..3 of T, 3 again at every further threshold-3 step, else 0. */
	static int32 StreakTier(int32 Streak, const FRobotHitTuning& T);
};

/** Holding off several attackers: every attacker who hurt the pilot recently (game seconds). */
struct ROBOTDUEL_API FRobotOutnumbered
{
	TArray<TPair<const void*, double>> Attackers;
	double LastHit = -1.e9;
	int32 Peak = 0;
	bool bArmed = false;
	/** Attacker hurt the pilot at Now. Arms once OutnumberedBy different attackers did inside OutnumberedWindow. */
	void Hit(const void* Attacker, double Now, const FRobotHitTuning& T);
	/** Armed and OutnumberedClear seconds without a hit: the number of attackers held off (and the state resets), else 0. */
	int32 Check(double Now, const FRobotHitTuning& T);
	void Reset() { Attackers.Reset(); LastHit = -1.e9; Peak = 0; bArmed = false; }
};

/** A callout on this machine's screen. */
struct FRobotHitCallout
{
	ERobotHitEvent Kind = ERobotHitEvent::None;
	int32 Count = 0;
	/** The enemy it is about (may be gone), and its name as the game shows it (or the control point's name). */
	TWeakObjectPtr<const ARobotPawn> Victim;
	FString Name;
	double At = -100.;
	/** Facts of the same moment that rode along with a banner ("FIRST STRIKE" under "DOUBLE SCRAP"). */
	TArray<ERobotHitEvent> Extras;
	TArray<int32> ExtraCounts;
};

/** A damage count as this machine draws it. */
struct FRobotHitCounter
{
	TWeakObjectPtr<const ARobotPawn> Victim;
	FString Name;
	FRobotDamageCount Count;
	/** Stamps on this count: bursts and broken parts, newest last. */
	TArray<FRobotHitCallout> Stamps;
	/** Screen anchor, smoothed (over-enemy mode). */
	FVector2D Anchor = FVector2D::ZeroVector;
	bool bAnchored = false;
	double AnchorAt = 0.;
};

/** This machine's feedback for one pilot (null: the preview on the hidden settings page). */
struct FRobotHitFeed
{
	TArray<FRobotHitCounter> Counters;
	/** Match moments, newest last. */
	TArray<FRobotHitCallout> Banners;
	/** Online: the running totals last received per enemy. */
	TMap<TWeakObjectPtr<const ARobotPawn>, float> NetTotals;
	double TouchedAt = 0.;
};

struct ROBOTDUEL_API FRobotHitCallouts
{
	// ---- server and offline: the facts ----
	/** Dealt damage Src did to Victim (URobotCombatSubsystem::CreditSupers), on Victim's part Zone (none: its shield).
	 *  The frame's damage is gathered into one hit and judged on the next tick. */
	static void ReportDealt(ARobotPawn* Src, ARobotPawn* Victim, float Dealt, FName Zone = NAME_None);
	/** Health left on a part, 0..1: none on a broken or lost part. */
	static float PartLeft(float Hp, float MaxHp, bool bBroken);
	/** Src's fire broke a part of Victim's: one of ArmOff, LegOff, GunOff, Disarmed, CockpitBreach. */
	static void ReportPart(ARobotPawn* Src, ARobotPawn* Victim, ERobotHitEvent Kind);
	/** Src was credited with taking Victim out (after Victim is out). */
	static void ReportKill(ARobotPawn* Src, ARobotPawn* Victim);
	/** Robot stood on point Name when its team took it. */
	static void ReportPointTaken(ARobotPawn* Robot, const FString& Name);
	/** Team lost point Name: every pilot on that team hears it. */
	static void ReportPointLost(UWorld* World, int32 Team, const FString& Name);
	/** A new battle: chains, streaks, the first kill, payback and every count start again (ARobotDuelGameMode::ClearBattle). */
	static void Reset(UWorld* World);
	/** Every frame on every machine (URobotCombatSubsystem::Tick): the last frame's hits, online damage totals, holding
	 *  the line, the announcer. */
	static void Tick(UWorld* World);

	// ---- this machine: what the pilot sees ----
	/** Pilot (on this machine) dealt Amount to Victim, on a part with Left of its health still on (< 0: unknown). Also
	 *  the online path, with the delta of the running total. */
	static void Count(const ARobotPawn* Pilot, const ARobotPawn* Victim, float Amount, float Left = -1.f);
	/** Online: a running total of what Pilot dealt to Victim, and the health left on the part it last hit. */
	static void CountTotal(const ARobotPawn* Pilot, const ARobotPawn* Victim, float Total, float Left = -1.f);
	/** The hit just counted took Share of its part's health, Amount in all (the count flashes when that is big). */
	static void Heavy(const ARobotPawn* Pilot, const ARobotPawn* Victim, float Share, float Amount);
	/** Health left on a part over the network: 0..250, 255 for none. */
	static uint8 PackLeft(float Left);
	static float UnpackLeft(uint8 Packed);
	/** Show (and speak) a callout to the pilot of this machine. */
	static void Show(const ARobotPawn* Pilot, ERobotHitEvent Kind, int32 Count, const ARobotPawn* Victim, const FString& Name);
	/** Engage, Victory and Defeat: no robot needed, only the announcer. */
	static void Cue(UWorld* World, ERobotHitEvent Kind, int32 Count = 0);
	/** The feed of Pilot on this machine (null: the settings preview). Never null for a valid call. */
	static FRobotHitFeed& Feed(const ARobotPawn* Pilot);
	static const FRobotHitFeed* Find(const ARobotPawn* Pilot);
	/** The preview feed starts empty. */
	static void ClearPreview();
	/** The settings preview: a hit on the made-up enemy Name (its part left with Left of its health, and Share of the
	 *  part taken by this hit), and a callout as if it happened now (spoken at once). */
	static void PreviewHit(UWorld* World, float Amount, const FString& Name, float Left = -1.f, float Share = 0.f);
	static void PreviewShow(UWorld* World, ERobotHitEvent Kind, int32 Count, const FString& Name);
	/** A burst, part or banner kind? */
	static bool IsStamp(ERobotHitEvent Kind) { return Kind == ERobotHitEvent::Burst || (Kind >= ERobotHitEvent::ArmOff && Kind <= ERobotHitEvent::CockpitBreach); }
	/** The callout's headline (English source, uppercase) and its line under it, or empty. */
	static FString Headline(ERobotHitEvent Kind, int32 Count, const FRobotHitTuning& T);
	/** Announcer line id (Content/Audio/Announcer/<id>.wav) and priority; empty id: no voice. */
	static FString VoiceLine(ERobotHitEvent Kind, int32 Count, const FRobotHitTuning& T);
	static int32 Priority(ERobotHitEvent Kind, int32 Count);
};
