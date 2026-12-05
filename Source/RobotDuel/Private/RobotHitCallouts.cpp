// Hit feedback (RobotHitCallouts.h, issue #146): the settings, the rules, the server's facts and this machine's feed.
#include "RobotHitCallouts.h"
#include "RobotAnnouncer.h"
#include "RobotCombat.h"
#include "RobotNet.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "RobotVideoSettings.h"
#include "CoreGlobals.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/ConfigCacheIni.h"

// ------------------------------------------------------------------ settings

namespace
{
	enum class ETuneKind : uint8 { Seconds, Damage, Count, Toggle, Place, Percent };

	struct FTuneRow
	{
		ERobotHitTune Row;
		const TCHAR* Name;
		const TCHAR* Label;
		const TCHAR* Hint;
		float Default, Min, Max, Step;
		ETuneKind Kind;
	};

	// The order follows ERobotHitTune. Labels and hints are English source (Content/Data/Localization/ru.json).
	const FTuneRow Rows[] =
	{
		{ ERobotHitTune::CounterPlace, TEXT("CounterPlace"), TEXT("Damage counter"), TEXT("Where the running damage count is drawn: over the enemy you hit, or above the crosshair. Off hides it."), 0.f, 0.f, 2.f, 1.f, ETuneKind::Place },
		{ ERobotHitTune::CounterHold, TEXT("CounterHold"), TEXT("Counter hold"), TEXT("Seconds the count stays up after your last hit before it starts to fade."), 2.f, .5f, 8.f, .25f, ETuneKind::Seconds },
		{ ERobotHitTune::CounterFade, TEXT("CounterFade"), TEXT("Counter fade"), TEXT("Seconds the count takes to fade. A hit on the same enemy while it fades brings it back."), 1.f, .2f, 4.f, .1f, ETuneKind::Seconds },
		{ ERobotHitTune::PartLow, TEXT("PartLow"), TEXT("Part nearly gone"), TEXT("Health left on the part you hit at which the count is red and starts to pulse. Above it the colour runs from grey through yellow and orange."), .15f, .05f, .5f, .05f, ETuneKind::Percent },
		{ ERobotHitTune::BigHit, TEXT("BigHit"), TEXT("Big hit"), TEXT("Share of a part's health one hit must take to flash the count. The bigger the share, the bigger the flash, up to the most at 95%."), .4f, .2f, 1.f, .05f, ETuneKind::Percent },
		{ ERobotHitTune::BurstWindow, TEXT("BurstWindow"), TEXT("Burst window"), TEXT("Bursts add up the damage on one enemy inside this sliding window."), 1.f, .25f, 4.f, .25f, ETuneKind::Seconds },
		{ ERobotHitTune::Burst1, TEXT("Burst1"), TEXT("Burst tier 1"), TEXT("Damage inside the window for HEAVY FIRE (text only)."), 120.f, 10.f, 2000.f, 10.f, ETuneKind::Damage },
		{ ERobotHitTune::Burst2, TEXT("Burst2"), TEXT("Burst tier 2"), TEXT("Damage inside the window for SHREDDING, with the voice."), 200.f, 10.f, 2000.f, 10.f, ETuneKind::Damage },
		{ ERobotHitTune::Burst3, TEXT("Burst3"), TEXT("Burst tier 3"), TEXT("Damage inside the window for MELTDOWN, with the voice."), 300.f, 10.f, 2000.f, 10.f, ETuneKind::Damage },
		{ ERobotHitTune::MultiWindow, TEXT("MultiWindow"), TEXT("Multi-kill window"), TEXT("Most seconds between two kills of one run: DOUBLE SCRAP, TRIPLE SCRAP, SCRAP STORM."), 4.f, 1.f, 15.f, .5f, ETuneKind::Seconds },
		{ ERobotHitTune::Streak1, TEXT("Streak1"), TEXT("Streak 1"), TEXT("Kills without dying for HEAVY METAL."), 3.f, 2.f, 30.f, 1.f, ETuneKind::Count },
		{ ERobotHitTune::Streak2, TEXT("Streak2"), TEXT("Streak 2"), TEXT("Kills without dying for WAR MACHINE."), 5.f, 2.f, 30.f, 1.f, ETuneKind::Count },
		{ ERobotHitTune::Streak3, TEXT("Streak3"), TEXT("Streak 3"), TEXT("Kills without dying for DOOMSDAY. It comes again after as many kills as lie between streak 2 and streak 3."), 7.f, 2.f, 30.f, 1.f, ETuneKind::Count },
		{ ERobotHitTune::OutnumberedBy, TEXT("OutnumberedBy"), TEXT("Held the line: attackers"), TEXT("Different enemies that must hurt you inside the window for HELD THE LINE."), 3.f, 2.f, 8.f, 1.f, ETuneKind::Count },
		{ ERobotHitTune::OutnumberedWindow, TEXT("OutnumberedWindow"), TEXT("Held the line: window"), TEXT("Seconds in which those attackers must all hit you."), 8.f, 2.f, 30.f, 1.f, ETuneKind::Seconds },
		{ ERobotHitTune::OutnumberedClear, TEXT("OutnumberedClear"), TEXT("Held the line: quiet time"), TEXT("Seconds alive without taking a hit before it counts as held."), 4.f, 1.f, 15.f, .5f, ETuneKind::Seconds },
		{ ERobotHitTune::CalloutTime, TEXT("CalloutTime"), TEXT("Callout time"), TEXT("Seconds a banner or a stamp stays up."), 2.4f, 1.f, 6.f, .2f, ETuneKind::Seconds },
		{ ERobotHitTune::VoiceGap, TEXT("VoiceGap"), TEXT("Pause between lines"), TEXT("Seconds of silence between two announcer lines."), .2f, 0.f, 1.5f, .05f, ETuneKind::Seconds },
		{ ERobotHitTune::VoiceMaxAge, TEXT("VoiceMaxAge"), TEXT("Line expires after"), TEXT("A line that waited longer than this is dropped, so the voice never talks about old news."), 2.5f, .5f, 6.f, .25f, ETuneKind::Seconds },
		{ ERobotHitTune::Callouts, TEXT("Callouts"), TEXT("Callouts"), TEXT("Banners and stamps on screen. Off leaves the damage count and the voice."), 1.f, 0.f, 1.f, 1.f, ETuneKind::Toggle },
	};
	static_assert(UE_ARRAY_COUNT(Rows) == int32(ERobotHitTune::Count), "every setting needs its row");

	const TCHAR* IniSection = TEXT("RobotDuel.HitFeedback");

	struct FTuneVars
	{
		IConsoleVariable* Vars[int32(ERobotHitTune::Count)] = {};
		FTuneVars()
		{
			for (const FTuneRow& R : Rows)
			{
				const FString Name = FString(TEXT("rd.Hits.")) + R.Name;
				const FString Help = FString(TEXT("Robot Duel hit feedback (issue #146): ")) + R.Label + TEXT(". ") + R.Hint;
				IConsoleVariable* Existing = IConsoleManager::Get().FindConsoleVariable(*Name);
				Vars[int32(R.Row)] = Existing ? Existing : IConsoleManager::Get().RegisterConsoleVariable(*Name, R.Default, *Help, ECVF_Default);
			}
		}
	};

	FTuneVars& Vars()
	{
		static FTuneVars V;
		return V;
	}

	// registered at start, so the console knows rd.Hits.* before the first hit
	struct FRegisterAtStart { FRegisterAtStart() { Vars(); } } RegisterAtStart;

	const FTuneRow& RowOf(ERobotHitTune Row) { return Rows[FMath::Clamp(int32(Row), 0, int32(ERobotHitTune::Count) - 1)]; }

	float Raw(ERobotHitTune Row)
	{
		const IConsoleVariable* V = Vars().Vars[int32(Row)];
		const FTuneRow& R = RowOf(Row);
		const float Value = V ? V->GetFloat() : R.Default;
		return FMath::IsFinite(Value) ? FMath::Clamp(Value, R.Min, R.Max) : R.Default;
	}
}

FRobotHitTuning FRobotHitTuning::Current()
{
	FRobotHitTuning T;
	T.Place = ERobotCounterPlace(FMath::Clamp(FMath::RoundToInt(Raw(ERobotHitTune::CounterPlace)), 0, 2));
	T.Hold = Raw(ERobotHitTune::CounterHold);
	T.Fade = Raw(ERobotHitTune::CounterFade);
	T.PartLow = Raw(ERobotHitTune::PartLow);
	T.BigHit = Raw(ERobotHitTune::BigHit);
	T.BurstWindow = Raw(ERobotHitTune::BurstWindow);
	T.Burst[0] = Raw(ERobotHitTune::Burst1);
	T.Burst[1] = Raw(ERobotHitTune::Burst2);
	T.Burst[2] = Raw(ERobotHitTune::Burst3);
	T.MultiWindow = Raw(ERobotHitTune::MultiWindow);
	T.Streak[0] = FMath::RoundToInt(Raw(ERobotHitTune::Streak1));
	T.Streak[1] = FMath::RoundToInt(Raw(ERobotHitTune::Streak2));
	T.Streak[2] = FMath::RoundToInt(Raw(ERobotHitTune::Streak3));
	T.OutnumberedBy = FMath::RoundToInt(Raw(ERobotHitTune::OutnumberedBy));
	T.OutnumberedWindow = Raw(ERobotHitTune::OutnumberedWindow);
	T.OutnumberedClear = Raw(ERobotHitTune::OutnumberedClear);
	T.CalloutTime = Raw(ERobotHitTune::CalloutTime);
	T.VoiceGap = Raw(ERobotHitTune::VoiceGap);
	T.VoiceMaxAge = Raw(ERobotHitTune::VoiceMaxAge);
	T.bCallouts = Raw(ERobotHitTune::Callouts) >= .5f;
	return T;
}

float FRobotHitTuning::Get(ERobotHitTune Row) { return Raw(Row); }
float FRobotHitTuning::Default(ERobotHitTune Row) { return RowOf(Row).Default; }
FString FRobotHitTuning::Label(ERobotHitTune Row) { return RowOf(Row).Label; }
FString FRobotHitTuning::Hint(ERobotHitTune Row) { return RowOf(Row).Hint; }
FString FRobotHitTuning::ConsoleName(ERobotHitTune Row) { return FString(TEXT("rd.Hits.")) + RowOf(Row).Name; }

void FRobotHitTuning::Set(ERobotHitTune Row, float Value)
{
	const FTuneRow& R = RowOf(Row);
	if (!FMath::IsFinite(Value)) Value = R.Default;
	Value = FMath::Clamp(Value, R.Min, R.Max);
	if (IConsoleVariable* V = Vars().Vars[int32(Row)]) V->Set(Value, ECVF_SetByConsole);
	Save();
}

void FRobotHitTuning::Step(ERobotHitTune Row, int32 Dir)
{
	const FTuneRow& R = RowOf(Row);
	const float Now = Get(Row);
	if (R.Kind == ETuneKind::Place) { Set(Row, float((FMath::RoundToInt(Now) + (Dir < 0 ? 2 : 1)) % 3)); return; }
	if (R.Kind == ETuneKind::Toggle) { Set(Row, Now >= .5f ? 0.f : 1.f); return; }
	// whole steps from the bottom of the range, so a value typed in the console snaps back onto the grid
	const float Steps = FMath::RoundToFloat((Now - R.Min) / R.Step) + (Dir < 0 ? -1.f : 1.f);
	Set(Row, R.Min + Steps * R.Step);
}

FString FRobotHitTuning::Value(ERobotHitTune Row)
{
	const FTuneRow& R = RowOf(Row);
	const float V = Get(Row);
	switch (R.Kind)
	{
	case ETuneKind::Place:
	{
		const int32 P = FMath::Clamp(FMath::RoundToInt(V), 0, 2);
		return P == 0 ? TEXT("Over the enemy") : P == 1 ? TEXT("Above the crosshair") : TEXT("Off");
	}
	case ETuneKind::Toggle: return V >= .5f ? TEXT("On") : TEXT("Off");
	case ETuneKind::Count: return FString::FromInt(FMath::RoundToInt(V));
	case ETuneKind::Damage: return FString::FromInt(FMath::RoundToInt(V));
	case ETuneKind::Percent: return FString::Printf(TEXT("%d%%"), FMath::RoundToInt(V * 100.f));
	default: return FString::Printf(TEXT("%.2f s"), V);
	}
}

void FRobotHitTuning::ResetAll()
{
	for (const FTuneRow& R : Rows)
		if (IConsoleVariable* V = Vars().Vars[int32(R.Row)]) V->Set(R.Default, ECVF_SetByConsole);
	if (GConfig)
	{
		GConfig->EmptySection(IniSection, GGameUserSettingsIni);
		GConfig->Flush(false, GGameUserSettingsIni);
	}
}

void FRobotHitTuning::Load()
{
	static bool bLoaded = false;
	if (bLoaded || !GConfig) return;
	bLoaded = true;
	for (const FTuneRow& R : Rows)
	{
		float Value = 0.f;
		if (GConfig->GetFloat(IniSection, R.Name, Value, GGameUserSettingsIni) && FMath::IsFinite(Value))
			if (IConsoleVariable* V = Vars().Vars[int32(R.Row)]) V->Set(FMath::Clamp(Value, R.Min, R.Max), ECVF_SetByConsole);
	}
}

void FRobotHitTuning::Save()
{
	if (!GConfig) return;
	// only what differs from the default is kept, so a later change of a default reaches everyone who never touched it
	for (const FTuneRow& R : Rows)
	{
		const float V = Get(R.Row);
		if (FMath::IsNearlyEqual(V, R.Default, R.Step * .01f)) GConfig->RemoveKey(IniSection, R.Name, GGameUserSettingsIni);
		else GConfig->SetFloat(IniSection, R.Name, V, GGameUserSettingsIni);
	}
	GConfig->Flush(false, GGameUserSettingsIni);
}

// ------------------------------------------------------------------ the rules

float FRobotDamageCount::Visibility(double Now, float Hold, float Fade) const
{
	if (Hits == 0) return 0.f;
	const double Age = Now - Last;
	if (Age <= Hold) return 1.f; // also a clock that went back
	if (Fade <= 0.f) return 0.f;
	return FMath::Clamp(1.f - float(Age - Hold) / Fade, 0.f, 1.f);
}

float FRobotDamageCount::Windowed(double Now, float Window) const
{
	float Sum = 0.f;
	for (const FVector2D& R : Recent) if (Now - R.X <= Window && Now >= R.X - .001) Sum += float(R.Y);
	return Sum;
}

int32 FRobotDamageCount::TierOf(float W, const FRobotHitTuning& T)
{
	return W >= T.Burst[2] ? 3 : W >= T.Burst[1] ? 2 : W >= T.Burst[0] ? 1 : 0;
}

float FRobotDamageCount::Heat(float W, const FRobotHitTuning& T)
{
	if (W <= 0.f) return 0.f;
	const float Edges[4] = { 0.f, T.Burst[0], FMath::Max(T.Burst[0], T.Burst[1]), FMath::Max3(T.Burst[0], T.Burst[1], T.Burst[2]) };
	for (int32 I = 0; I < 3; ++I)
		if (W < Edges[I + 1]) return float(I) + (W - Edges[I]) / FMath::Max(1.f, Edges[I + 1] - Edges[I]);
	return 3.f;
}

float FRobotDamageCount::Danger(float Left, const FRobotHitTuning& T)
{
	if (!(Left >= 0.f)) return 0.f; // no part known (or nonsense): the healthy grey
	const float Low = FMath::Clamp(T.PartLow, 0.f, .95f);
	const float P = FMath::Min(Left, 1.f);
	if (P <= Low) return 3.f;
	return 3.f * (1.f - P) / (1.f - Low);
}

bool FRobotDamageCount::IsLow(float Left, const FRobotHitTuning& T)
{
	return Left >= 0.f && Left < T.PartLow;
}

float FRobotDamageCount::BigPower(float Share, const FRobotHitTuning& T)
{
	constexpr float Top = .95f;
	const float From = FMath::Max(T.BigHit, HeavyFloor);
	if (!(Share >= From)) return 0.f;
	if (From >= Top) return 1.f;
	return .25f + .75f * FMath::Clamp((Share - From) / (Top - From), 0.f, 1.f);
}

void FRobotDamageCount::Heavy(float Share, float Amount, double Now)
{
	if (!(Share > 0.f) || !FMath::IsFinite(Share)) return;
	HeavyShare = Share;
	HeavyAmount = FMath::IsFinite(Amount) ? FMath::Max(0.f, Amount) : 0.f;
	HeavyAt = Now;
}

int32 FRobotDamageCount::Add(float Amount, double Now, const FRobotHitTuning& T, float Left)
{
	if (!(Amount > 0.f) || !FMath::IsFinite(Amount)) return 0;
	if (!IsLive(Now, T.Hold, T.Fade))
	{
		Total = 0.f; Shown = 0.f; Tier = 0; Recent.Reset(); First = Now;
		PartLeft = 1.f; HeavyShare = 0.f; HeavyAmount = 0.f; HeavyAt = -100.;
	}
	if (Left >= 0.f) PartLeft = FMath::Min(Left, 1.f); // a shield hit (or nonsense) leaves the colour as it was
	Total += Amount;
	LastAmount = Amount;
	Last = Now;
	++Hits;
	Recent.RemoveAll([&](const FVector2D& R) { return Now - R.X > T.BurstWindow; });
	Recent.Add(FVector2D(Now, Amount));
	const int32 Reached = TierOf(Windowed(Now, T.BurstWindow), T);
	if (Reached > Tier) { Tier = Reached; return Reached; }
	return 0;
}

int32 FRobotKillChain::StreakTier(int32 Streak, const FRobotHitTuning& T)
{
	if (Streak <= 0) return 0;
	if (Streak == T.Streak[2]) return 3;
	if (Streak == T.Streak[1]) return 2;
	if (Streak == T.Streak[0]) return 1;
	const int32 Step = FMath::Max(1, T.Streak[2] - T.Streak[1]);
	return Streak > T.Streak[2] && (Streak - T.Streak[2]) % Step == 0 ? 3 : 0;
}

void FRobotOutnumbered::Hit(const void* Attacker, double Now, const FRobotHitTuning& T)
{
	if (!Attacker) return;
	Attackers.RemoveAll([&](const TPair<const void*, double>& A) { return Now - A.Value > T.OutnumberedWindow; });
	if (auto* Known = Attackers.FindByPredicate([&](const TPair<const void*, double>& A) { return A.Key == Attacker; })) Known->Value = Now;
	else Attackers.Add(TPair<const void*, double>(Attacker, Now));
	LastHit = Now;
	Peak = FMath::Max(Peak, Attackers.Num());
	if (Attackers.Num() >= T.OutnumberedBy) bArmed = true;
}

int32 FRobotOutnumbered::Check(double Now, const FRobotHitTuning& T)
{
	if (!bArmed)
	{
		if (Attackers.Num() && Now - LastHit > T.OutnumberedWindow) Reset();
		return 0;
	}
	if (Now - LastHit < T.OutnumberedClear) return 0;
	const int32 Held = Peak;
	Reset();
	return Held;
}

// ------------------------------------------------------------------ words and voice

FString FRobotHitCallouts::Headline(ERobotHitEvent Kind, int32 Count, const FRobotHitTuning& T)
{
	switch (Kind)
	{
	case ERobotHitEvent::Burst: return Count >= 3 ? TEXT("MELTDOWN") : Count == 2 ? TEXT("SHREDDING") : TEXT("HEAVY FIRE");
	case ERobotHitEvent::ArmOff: return TEXT("ARM OFF");
	case ERobotHitEvent::LegOff: return TEXT("LEG DOWN");
	case ERobotHitEvent::GunOff: return TEXT("GUN DOWN");
	case ERobotHitEvent::Disarmed: return TEXT("DISARMED");
	case ERobotHitEvent::CockpitBreach: return TEXT("COCKPIT BREACH");
	case ERobotHitEvent::Kill: return Count >= 4 ? TEXT("SCRAP STORM") : Count == 3 ? TEXT("TRIPLE SCRAP") : Count == 2 ? TEXT("DOUBLE SCRAP") : TEXT("SCRAPPED");
	case ERobotHitEvent::FirstKill: return TEXT("FIRST STRIKE");
	case ERobotHitEvent::Streak: return Count >= T.Streak[2] ? TEXT("DOOMSDAY") : Count >= T.Streak[1] ? TEXT("WAR MACHINE") : TEXT("HEAVY METAL");
	case ERobotHitEvent::StreakEnded: return TEXT("STREAK BROKEN");
	case ERobotHitEvent::Payback: return TEXT("PAYBACK");
	case ERobotHitEvent::LastStanding: return TEXT("LAST ONE STANDING");
	case ERobotHitEvent::HeldLine: return TEXT("HELD THE LINE");
	case ERobotHitEvent::PointTaken: return TEXT("POINT SECURED");
	case ERobotHitEvent::PointLost: return TEXT("POINT LOST");
	case ERobotHitEvent::Engage: return TEXT("ENGAGE");
	case ERobotHitEvent::Victory: return TEXT("VICTORY");
	case ERobotHitEvent::Defeat: return TEXT("DEFEAT");
	default: return FString();
	}
}

FString FRobotHitCallouts::VoiceLine(ERobotHitEvent Kind, int32 Count, const FRobotHitTuning& T)
{
	switch (Kind)
	{
	case ERobotHitEvent::Burst: return Count >= 3 ? TEXT("burst3") : Count == 2 ? TEXT("burst2") : FString();
	case ERobotHitEvent::ArmOff: return TEXT("arm_off");
	case ERobotHitEvent::LegOff: return TEXT("leg_off");
	case ERobotHitEvent::GunOff: return TEXT("gun_off");
	case ERobotHitEvent::Disarmed: return TEXT("disarmed");
	case ERobotHitEvent::CockpitBreach: return TEXT("cockpit");
	case ERobotHitEvent::Kill: return Count >= 4 ? TEXT("multi4") : Count == 3 ? TEXT("multi3") : Count == 2 ? TEXT("multi2") : TEXT("kill");
	case ERobotHitEvent::FirstKill: return TEXT("first");
	case ERobotHitEvent::Streak: return Count >= T.Streak[2] ? TEXT("streak7") : Count >= T.Streak[1] ? TEXT("streak5") : TEXT("streak3");
	case ERobotHitEvent::StreakEnded: return TEXT("streak_end");
	case ERobotHitEvent::Payback: return TEXT("payback");
	case ERobotHitEvent::LastStanding: return TEXT("last_standing");
	case ERobotHitEvent::HeldLine: return TEXT("held_line");
	case ERobotHitEvent::PointTaken: return TEXT("point_taken");
	case ERobotHitEvent::PointLost: return TEXT("point_lost");
	case ERobotHitEvent::Engage: return TEXT("engage");
	case ERobotHitEvent::Victory: return TEXT("victory");
	case ERobotHitEvent::Defeat: return TEXT("defeat");
	default: return FString();
	}
}

int32 FRobotHitCallouts::Priority(ERobotHitEvent Kind, int32 Count)
{
	switch (Kind)
	{
	case ERobotHitEvent::Victory: case ERobotHitEvent::Defeat: return 100;
	case ERobotHitEvent::Engage: return 95;
	case ERobotHitEvent::LastStanding: return 90;
	case ERobotHitEvent::Kill: return Count >= 4 ? 85 : Count == 3 ? 80 : Count == 2 ? 70 : 40;
	case ERobotHitEvent::Streak: return 60 + FMath::Clamp(Count, 0, 20);
	case ERobotHitEvent::Payback: return 65;
	case ERobotHitEvent::StreakEnded: return 55;
	case ERobotHitEvent::FirstKill: return 50;
	case ERobotHitEvent::HeldLine: return 50;
	case ERobotHitEvent::PointTaken: return 45;
	case ERobotHitEvent::PointLost: return 44;
	case ERobotHitEvent::Disarmed: return 38;
	case ERobotHitEvent::CockpitBreach: return 36;
	case ERobotHitEvent::Burst: return Count >= 3 ? 35 : 25;
	case ERobotHitEvent::ArmOff: case ERobotHitEvent::LegOff: return 32;
	case ERobotHitEvent::GunOff: return 30;
	default: return 0;
	}
}

// ------------------------------------------------------------------ the server's facts

namespace
{
	struct FPilotFacts
	{
		FRobotKillChain Chain;
		FRobotOutnumbered Pressed;
		/** Who took this pilot out last (Identity), for payback. */
		FString LastKiller;
	};

	struct FNetTotal
	{
		TWeakObjectPtr<ARobotPlayerController> PC;
		TWeakObjectPtr<ARobotPawn> Victim;
		float Total = 0.f;
		/** Health left on the part the latest hit landed on, < 0 while no hit has said. */
		float Left = -1.f;
		bool bDirty = false;
		double Sent = -100.;
	};

	/** One attacker's damage on one robot in one frame: one hit, judged once the frame is over. */
	struct FPendingHit
	{
		TWeakObjectPtr<ARobotPawn> Src, Victim;
		uint64 Frame = 0;
		float Total = 0.f;
		/** Damage per part of Victim's (none: its shield). */
		TMap<FName, float> Zones;
	};

	struct FWorldFacts
	{
		/** By Identity: a person's controller lasts through respawns; a bot keeps its name. */
		TMap<FString, FPilotFacts> Pilots;
		bool bFirstKill = false;
		TArray<FNetTotal> Net;
		TArray<FPendingHit> Hits;
	};

	TMap<TWeakObjectPtr<UWorld>, FWorldFacts>& AllFacts()
	{
		static TMap<TWeakObjectPtr<UWorld>, FWorldFacts> Facts;
		return Facts;
	}

	FWorldFacts& Facts(UWorld* World)
	{
		auto& All = AllFacts();
		if (All.Num() > 4) for (auto It = All.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();
		return All.FindOrAdd(World);
	}

	FString Identity(const ARobotPawn& R)
	{
		const AController* C = R.GetController();
		if (C && C->IsPlayerController()) return C->GetPathName();
		return FString::Printf(TEXT("robot:%d:%s"), R.Team, *R.RobotName);
	}

	ARobotPlayerController* RemotePilot(const ARobotPawn* Pilot)
	{
		if (!Pilot || Pilot->GetNetMode() == NM_Client) return nullptr;
		auto* PC = Cast<ARobotPlayerController>(Pilot->GetController());
		return PC && !PC->IsLocalController() ? PC : nullptr;
	}

	/** Tell Pilot (a person's robot): on this machine, or through its controller online. */
	void Deliver(ARobotPawn* Pilot, ERobotHitEvent Kind, int32 Count, const ARobotPawn* Victim, const FString& Name)
	{
		if (!IsValid(Pilot) || !Pilot->IsPlayerControlled()) return;
		if (ARobotPlayerController* PC = RemotePilot(Pilot))
		{
			PC->ClientHitEvent(uint8(Kind), Count, const_cast<ARobotPawn*>(Victim), Name);
			return;
		}
		FRobotHitCallouts::Show(Pilot, Kind, Count, Victim, Name);
	}

	bool Hostile(const ARobotPawn* A, const ARobotPawn* B)
	{
		return IsValid(A) && IsValid(B) && A != B && A->Team != B->Team && A->GetWorld() == B->GetWorld();
	}

	/** This machine's feeds, one per pilot. */
	TMap<TWeakObjectPtr<const ARobotPawn>, FRobotHitFeed>& RobotHitFeeds()
	{
		static TMap<TWeakObjectPtr<const ARobotPawn>, FRobotHitFeed> Feeds;
		return Feeds;
	}
}

void FRobotHitCallouts::ReportDealt(ARobotPawn* Src, ARobotPawn* Victim, float Dealt, FName Zone)
{
	if (!Hostile(Src, Victim) || !(Dealt > 0.f) || !FMath::IsFinite(Dealt)) return;
	UWorld* World = Src->GetWorld();
	if (!World || FRobotNet::IsClient(World)) return;
	FWorldFacts& F = Facts(World);
	// the victim's side: who is hurting it, for holding the line (bots too: the results table counts it for everyone)
	F.Pilots.FindOrAdd(Identity(*Victim)).Pressed.Hit(Src, World->GetTimeSeconds(), FRobotHitTuning::Current());
	if (!Src->IsPlayerControlled()) return;
	// gathered into this frame's hit; Tick judges it once the frame is over
	FPendingHit* H = F.Hits.FindByPredicate([&](const FPendingHit& E) { return E.Frame == GFrameCounter && E.Src.Get() == Src && E.Victim.Get() == Victim; });
	if (!H) { H = &F.Hits.AddDefaulted_GetRef(); H->Src = Src; H->Victim = Victim; H->Frame = GFrameCounter; }
	H->Total += Dealt;
	H->Zones.FindOrAdd(Zone) += Dealt;
}

float FRobotHitCallouts::PartLeft(float Hp, float MaxHp, bool bBroken)
{
	if (bBroken || !(MaxHp > 0.f) || !FMath::IsFinite(Hp)) return 0.f;
	return FMath::Clamp(Hp / MaxHp, 0.f, 1.f);
}

uint8 FRobotHitCallouts::PackLeft(float Left)
{
	return Left >= 0.f ? uint8(FMath::RoundToInt(FMath::Min(Left, 1.f) * 250.f)) : uint8(255);
}

float FRobotHitCallouts::UnpackLeft(uint8 Packed)
{
	return Packed > 250 ? -1.f : float(Packed) / 250.f;
}

void FRobotHitCallouts::ReportPart(ARobotPawn* Src, ARobotPawn* Victim, ERobotHitEvent Kind)
{
	// a wreck losing parts is no news: the kill already said it
	if (!Hostile(Src, Victim) || Victim->IsOut() || !Src->IsPlayerControlled() || !IsStamp(Kind) || Kind == ERobotHitEvent::Burst) return;
	if (FRobotNet::IsClient(Src)) return;
	Deliver(Src, Kind, 0, Victim, Victim->RobotName);
}

void FRobotHitCallouts::ReportKill(ARobotPawn* Src, ARobotPawn* Victim)
{
	if (!IsValid(Victim)) return;
	UWorld* World = Victim->GetWorld();
	if (!World || FRobotNet::IsClient(World)) return;
	FWorldFacts& F = Facts(World);
	const FRobotHitTuning T = FRobotHitTuning::Current();
	const double Now = World->GetTimeSeconds();
	const bool bFirst = !F.bFirstKill;
	F.bFirstKill = true;
	const bool bCredited = Hostile(Src, Victim);
	int32 VictimStreak = 0;
	{
		FPilotFacts& V = F.Pilots.FindOrAdd(Identity(*Victim));
		VictimStreak = V.Chain.Streak;
		V.Chain.Died();
		V.Pressed.Reset();
		if (bCredited) V.LastKiller = Identity(*Src);
	}
	if (!bCredited) return;
	FPilotFacts& K = F.Pilots.FindOrAdd(Identity(*Src)); // after the victim's entry: adding may move the map's storage
	const int32 Chain = K.Chain.Kill(Now, T.MultiWindow);
	const int32 Streak = K.Chain.Streak;
	const bool bPayback = !K.LastKiller.IsEmpty() && K.LastKiller == Identity(*Victim);
	if (bPayback) K.LastKiller.Reset();
	// the last one standing: alone on a team of two or more, and the enemy has nobody left up
	bool bLastStanding = false;
	if (const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(World))
	{
		int32 Mates = 0, MatesUp = 0, EnemiesUp = 0;
		for (const ARobotPawn* R : C->AllRobots())
		{
			if (!IsValid(R)) continue;
			if (R->Team == Src->Team) { ++Mates; MatesUp += R->IsOut() ? 0 : 1; }
			else if (R->Team == Victim->Team && !R->IsOut()) ++EnemiesUp;
		}
		bLastStanding = Mates >= 2 && MatesUp == 1 && !Src->IsOut() && EnemiesUp == 0;
	}
	// the results table's match achievements (RobotMatchScore.h), for bots and people alike
	Src->Tally.BestChain = FMath::Max(Src->Tally.BestChain, Chain);
	Src->Tally.BestStreak = FMath::Max(Src->Tally.BestStreak, Streak);
	Src->Tally.bFirstKill |= bFirst;
	Src->Tally.LastStanding += bLastStanding ? 1 : 0;
	if (!Src->IsPlayerControlled()) return;
	const FString& Name = Victim->RobotName;
	Deliver(Src, ERobotHitEvent::Kill, Chain, Victim, Name);
	if (bFirst) Deliver(Src, ERobotHitEvent::FirstKill, 1, Victim, Name);
	if (FRobotKillChain::StreakTier(Streak, T)) Deliver(Src, ERobotHitEvent::Streak, Streak, Victim, Name);
	if (VictimStreak >= T.Streak[0]) Deliver(Src, ERobotHitEvent::StreakEnded, VictimStreak, Victim, Name);
	if (bPayback) Deliver(Src, ERobotHitEvent::Payback, 1, Victim, Name);
	if (bLastStanding) Deliver(Src, ERobotHitEvent::LastStanding, 1, Victim, Name);
}

void FRobotHitCallouts::ReportPointTaken(ARobotPawn* Robot, const FString& Name)
{
	if (!IsValid(Robot) || !Robot->IsPlayerControlled() || FRobotNet::IsClient(Robot)) return;
	Deliver(Robot, ERobotHitEvent::PointTaken, 0, nullptr, Name);
}

void FRobotHitCallouts::ReportPointLost(UWorld* World, int32 Team, const FString& Name)
{
	if (!World || FRobotNet::IsClient(World)) return;
	if (const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(World))
		for (ARobotPawn* R : C->AllRobots())
			if (IsValid(R) && R->Team == Team && R->IsPlayerControlled()) Deliver(R, ERobotHitEvent::PointLost, 0, nullptr, Name);
}

void FRobotHitCallouts::Reset(UWorld* World)
{
	if (!World) return;
	AllFacts().Remove(World);
	FRobotAnnouncer::Clear();
	// this machine's counts and banners for robots of that world
	for (auto It = RobotHitFeeds().CreateIterator(); It; ++It)
		if (!It.Key().IsValid() || It.Key()->GetWorld() == World) It.RemoveCurrent();
}

void FRobotHitCallouts::Tick(UWorld* World)
{
	if (!World) return;
	if (World->GetNetMode() != NM_DedicatedServer) FRobotAnnouncer::Tick(World);
	if (FRobotNet::IsClient(World)) return; // the facts are the server's
	FWorldFacts* F = AllFacts().Find(World);
	if (!F) return;
	// holding the line: armed, then a quiet spell with the robot still up
	const FRobotHitTuning T = FRobotHitTuning::Current();
	const double Now = World->GetTimeSeconds();
	if (const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(World))
		for (ARobotPawn* R : C->AllRobots())
			if (IsValid(R) && !R->IsOut())
				if (FPilotFacts* P = F->Pilots.Find(Identity(*R)))
					if (const int32 Held = P->Pressed.Check(Now, T))
					{
						++R->Tally.HeldLine; // the results table counts it for bots too; only a person is told
						Deliver(R, ERobotHitEvent::HeldLine, Held, nullptr, FString());
					}
	const double Real = FPlatformTime::Seconds();
	// the hits of frames that are over: which part each landed on, how much of it, and who is told
	for (int32 I = 0; I < F->Hits.Num(); ++I)
	{
		const FPendingHit Hit = F->Hits[I];
		if (Hit.Frame == GFrameCounter) continue; // this frame may still add to it
		F->Hits.RemoveAt(I--);
		ARobotPawn* Src = Hit.Src.Get();
		ARobotPawn* Victim = Hit.Victim.Get();
		if (!IsValid(Src) || !IsValid(Victim) || !Src->IsPlayerControlled()) continue;
		// the part that took most of it is the part the hit landed on
		FName Zone = NAME_None;
		float Most = 0.f;
		for (const TPair<FName, float>& Z : Hit.Zones)
			if (!Z.Key.IsNone() && Z.Value > Most) { Most = Z.Value; Zone = Z.Key; }
		float Left = -1.f, Share = 0.f;
		if (const FRobotPart* Part = Zone.IsNone() ? nullptr : Victim->Part(Zone))
		{
			Left = PartLeft(Part->Hp, Part->MaxHp, Part->bDestroyed || Part->bDetached);
			Share = Most / FMath::Max(1.f, Part->MaxHp);
		}
		const bool bHeavy = Share >= FRobotDamageCount::HeavyFloor;
		if (ARobotPlayerController* PC = RemotePilot(Src))
		{
			FNetTotal* N = F->Net.FindByPredicate([&](const FNetTotal& E) { return E.PC.Get() == PC && E.Victim.Get() == Victim; });
			if (!N) { N = &F->Net.AddDefaulted_GetRef(); N->PC = PC; N->Victim = Victim; }
			N->Total += Hit.Total;
			if (Left >= 0.f) N->Left = Left;
			N->bDirty = true;
			if (bHeavy)
			{
				// a big share of a part: at once, and never lost, so the pilot's own threshold can flash it
				PC->ClientHeavyHit(Victim, N->Total, PackLeft(N->Left), Share, Hit.Total);
				N->Sent = Real;
				N->bDirty = false;
			}
			continue;
		}
		Count(Src, Victim, Hit.Total, Left);
		if (bHeavy) Heavy(Src, Victim, Share, Hit.Total);
	}
	// online pilots: the running totals, at most fifteen times a second each
	for (int32 I = F->Net.Num() - 1; I >= 0; --I)
	{
		FNetTotal& N = F->Net[I];
		ARobotPlayerController* PC = N.PC.Get();
		if (!PC || !N.Victim.IsValid()) { F->Net.RemoveAtSwap(I); continue; }
		if (!N.bDirty || Real - N.Sent < 1. / 15.) continue;
		PC->ClientDamageDealt(N.Victim.Get(), N.Total, PackLeft(N.Left));
		N.Sent = Real;
		N.bDirty = false;
	}
}

// ------------------------------------------------------------------ this machine

namespace
{
	FRobotHitFeed& PreviewFeed()
	{
		static FRobotHitFeed Feed;
		return Feed;
	}

	bool CalloutsOn(const FRobotHitTuning& T)
	{
		return T.bCallouts && FRobotVideo::Get().AnnouncerLevel >= 0.f;
	}

	FRobotHitCounter* CounterOf(FRobotHitFeed& F, const ARobotPawn* Victim)
	{
		return Victim ? F.Counters.FindByPredicate([Victim](const FRobotHitCounter& C) { return C.Victim.Get() == Victim; }) : nullptr;
	}

	void Stamp(FRobotHitCounter& C, ERobotHitEvent Kind, int32 Count, double Now)
	{
		FRobotHitCallout S;
		S.Kind = Kind; S.Count = Count; S.Victim = C.Victim; S.Name = C.Name; S.At = Now;
		C.Stamps.Add(S);
		if (C.Stamps.Num() > 3) C.Stamps.RemoveAt(0);
	}

	void AddBanner(FRobotHitFeed& F, ERobotHitEvent Kind, int32 Count, const ARobotPawn* Victim, const FString& Name, double Now, const FRobotHitTuning& T)
	{
		using H = FRobotHitCallouts;
		FRobotHitCallout B;
		B.Kind = Kind; B.Count = Count; B.Victim = Victim; B.Name = Name; B.At = Now;
		// one moment, one banner: the biggest fact leads and the others ride under it
		if (F.Banners.Num())
		{
			FRobotHitCallout& Last = F.Banners.Last();
			if (Now - Last.At <= FRobotAnnouncer::MomentSeconds && !H::IsStamp(Last.Kind) && !H::IsStamp(Kind))
			{
				if (H::Priority(Kind, Count) > H::Priority(Last.Kind, Last.Count))
				{
					B.Extras = Last.Extras; B.ExtraCounts = Last.ExtraCounts;
					B.Extras.Insert(Last.Kind, 0); B.ExtraCounts.Insert(Last.Count, 0);
					if (B.Name.IsEmpty()) B.Name = Last.Name;
					if (!B.Victim.IsValid()) B.Victim = Last.Victim;
					B.At = Last.At;
					Last = B;
				}
				else { Last.Extras.Add(Kind); Last.ExtraCounts.Add(Count); }
				return;
			}
		}
		// a bigger run of kills replaces the banner of the smaller one still up
		if (Kind == ERobotHitEvent::Kill && F.Banners.Num() && F.Banners.Last().Kind == ERobotHitEvent::Kill && Now - F.Banners.Last().At < T.CalloutTime)
			F.Banners.Pop();
		F.Banners.Add(B);
		if (F.Banners.Num() > 3) F.Banners.RemoveAt(0);
	}
}

FRobotHitFeed& FRobotHitCallouts::Feed(const ARobotPawn* Pilot)
{
	if (!Pilot) return PreviewFeed();
	auto& Feeds = RobotHitFeeds();
	if (Feeds.Num() > 8) for (auto It = Feeds.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();
	return Feeds.FindOrAdd(Pilot);
}

const FRobotHitFeed* FRobotHitCallouts::Find(const ARobotPawn* Pilot)
{
	return Pilot ? RobotHitFeeds().Find(Pilot) : &PreviewFeed();
}

void FRobotHitCallouts::ClearPreview()
{
	PreviewFeed() = FRobotHitFeed();
}

void FRobotHitCallouts::Count(const ARobotPawn* Pilot, const ARobotPawn* Victim, float Amount, float Left)
{
	if (!(Amount > 0.f) || !FMath::IsFinite(Amount) || !Victim) return;
	UWorld* World = Pilot ? Pilot->GetWorld() : Victim->GetWorld();
	if (!World) return;
	const double Now = World->GetRealTimeSeconds();
	const FRobotHitTuning T = FRobotHitTuning::Current();
	FRobotHitFeed& F = Feed(Pilot);
	F.TouchedAt = Now;
	FRobotHitCounter* C = CounterOf(F, Victim);
	if (!C)
	{
		// the oldest count gives way
		if (F.Counters.Num() >= 6)
		{
			int32 Oldest = 0;
			for (int32 I = 1; I < F.Counters.Num(); ++I) if (F.Counters[I].Count.Last < F.Counters[Oldest].Count.Last) Oldest = I;
			F.Counters.RemoveAt(Oldest);
		}
		C = &F.Counters.AddDefaulted_GetRef();
		C->Victim = Victim;
	}
	C->Name = Victim->RobotName;
	if (!C->Count.IsLive(Now, T.Hold, T.Fade)) { C->Stamps.Reset(); C->bAnchored = false; }
	const int32 Tier = C->Count.Add(Amount, Now, T, Left);
	if (Tier <= 0) return;
	FRobotAnnouncer::Say(World, VoiceLine(ERobotHitEvent::Burst, Tier, T), Priority(ERobotHitEvent::Burst, Tier));
	if (CalloutsOn(T)) Stamp(*C, ERobotHitEvent::Burst, Tier, Now);
}

void FRobotHitCallouts::CountTotal(const ARobotPawn* Pilot, const ARobotPawn* Victim, float Total, float Left)
{
	if (!IsValid(Pilot) || !IsValid(Victim) || !FMath::IsFinite(Total)) return;
	FRobotHitFeed& F = Feed(Pilot);
	float& Last = F.NetTotals.FindOrAdd(Victim, 0.f);
	// a smaller total is a new battle on the host: it counts from zero again
	const float Delta = Total >= Last ? Total - Last : Total;
	Last = Total;
	if (Delta > 0.f) { Count(Pilot, Victim, Delta, Left); return; }
	// nothing new to add, but the part's health may be newer than what the count shows
	if (FRobotHitCounter* C = Left >= 0.f ? CounterOf(F, Victim) : nullptr) C->Count.PartLeft = FMath::Min(Left, 1.f);
}

void FRobotHitCallouts::Heavy(const ARobotPawn* Pilot, const ARobotPawn* Victim, float Share, float Amount)
{
	if (!Victim || !(Share > 0.f)) return;
	UWorld* World = Pilot ? Pilot->GetWorld() : Victim->GetWorld();
	if (!World) return;
	const FRobotHitTuning T = FRobotHitTuning::Current();
	const double Now = World->GetRealTimeSeconds();
	// only on a count that shows: a hit whose total never arrived has nothing to flash
	if (FRobotHitCounter* C = CounterOf(Feed(Pilot), Victim); C && C->Count.IsLive(Now, T.Hold, T.Fade))
		C->Count.Heavy(Share, Amount, Now);
}

void FRobotHitCallouts::Show(const ARobotPawn* Pilot, ERobotHitEvent Kind, int32 Count, const ARobotPawn* Victim, const FString& Name)
{
	UWorld* World = Pilot ? Pilot->GetWorld() : Victim ? Victim->GetWorld() : nullptr;
	if (!World || Kind == ERobotHitEvent::None || Kind >= ERobotHitEvent::Max) return;
	const FRobotHitTuning T = FRobotHitTuning::Current();
	FRobotAnnouncer::Say(World, VoiceLine(Kind, Count, T), Priority(Kind, Count));
	if (!CalloutsOn(T)) return;
	FRobotHitFeed& F = Feed(Pilot);
	const double Now = World->GetRealTimeSeconds();
	F.TouchedAt = Now;
	// a broken part or a burst sits on the count of that enemy, when it shows
	if (IsStamp(Kind) && T.Place != ERobotCounterPlace::Off)
		if (FRobotHitCounter* C = CounterOf(F, Victim); C && C->Count.IsLive(Now, T.Hold, T.Fade))
		{
			Stamp(*C, Kind, Count, Now);
			return;
		}
	AddBanner(F, Kind, Count, Victim, Name, Now, T);
}

void FRobotHitCallouts::PreviewHit(UWorld* World, float Amount, const FString& Name, float Left, float Share)
{
	if (!World || !(Amount > 0.f)) return;
	const double Now = World->GetRealTimeSeconds();
	const FRobotHitTuning T = FRobotHitTuning::Current();
	FRobotHitFeed& F = PreviewFeed();
	if (F.Counters.Num() == 0) F.Counters.AddDefaulted();
	FRobotHitCounter& C = F.Counters[0];
	C.Name = Name;
	if (!C.Count.IsLive(Now, T.Hold, T.Fade)) { C.Stamps.Reset(); C.bAnchored = false; }
	const int32 Tier = C.Count.Add(Amount, Now, T, Left);
	C.Count.Heavy(Share, Amount, Now);
	if (Tier <= 0) return;
	FRobotAnnouncer::SayNow(World, VoiceLine(ERobotHitEvent::Burst, Tier, T));
	if (CalloutsOn(T)) Stamp(C, ERobotHitEvent::Burst, Tier, Now);
}

void FRobotHitCallouts::PreviewShow(UWorld* World, ERobotHitEvent Kind, int32 Count, const FString& Name)
{
	if (!World || Kind == ERobotHitEvent::None || Kind >= ERobotHitEvent::Max) return;
	const double Now = World->GetRealTimeSeconds();
	const FRobotHitTuning T = FRobotHitTuning::Current();
	FRobotAnnouncer::SayNow(World, VoiceLine(Kind, Count, T));
	if (Kind == ERobotHitEvent::Engage || Kind == ERobotHitEvent::Victory || Kind == ERobotHitEvent::Defeat || !CalloutsOn(T)) return; // voice only
	FRobotHitFeed& F = PreviewFeed();
	if (IsStamp(Kind) && T.Place != ERobotCounterPlace::Off)
	{
		// a stamp sits on a count: one small hit on the made-up enemy if none shows
		if (F.Counters.Num() == 0 || !F.Counters[0].Count.IsLive(Now, T.Hold, T.Fade))
		{
			if (F.Counters.Num() == 0) F.Counters.AddDefaulted();
			FRobotHitCounter& C = F.Counters[0];
			C.Name = Name; C.Stamps.Reset(); C.bAnchored = false;
			C.Count = FRobotDamageCount();
			C.Count.Add(FMath::Max(1.f, FMath::Min(18.f, T.Burst[0] * .5f)), Now, T);
		}
		Stamp(F.Counters[0], Kind, Count, Now);
		return;
	}
	AddBanner(F, Kind, Count, nullptr, Name, Now, T);
}

void FRobotHitCallouts::Cue(UWorld* World, ERobotHitEvent Kind, int32 Count)
{
	if (!World) return;
	FRobotAnnouncer::Say(World, VoiceLine(Kind, Count, FRobotHitTuning::Current()), Priority(Kind, Count));
}

// ------------------------------------------------------------------ online

void ARobotPlayerController::ClientDamageDealt_Implementation(ARobotPawn* Victim, float Total, uint8 PartLeft)
{
	FRobotHitCallouts::CountTotal(Cast<ARobotPawn>(GetPawn()), Victim, Total, FRobotHitCallouts::UnpackLeft(PartLeft));
}

void ARobotPlayerController::ClientHeavyHit_Implementation(ARobotPawn* Victim, float Total, uint8 PartLeft, float Share, float Amount)
{
	const ARobotPawn* Pilot = Cast<ARobotPawn>(GetPawn());
	FRobotHitCallouts::CountTotal(Pilot, Victim, Total, FRobotHitCallouts::UnpackLeft(PartLeft));
	if (IsValid(Pilot) && FMath::IsFinite(Share)) FRobotHitCallouts::Heavy(Pilot, Victim, Share, Amount);
}

void ARobotPlayerController::ClientHitEvent_Implementation(uint8 Kind, int32 Count, ARobotPawn* Victim, const FString& Name)
{
	if (Kind == 0 || Kind >= uint8(ERobotHitEvent::Max)) return;
	const ARobotPawn* Pilot = Cast<ARobotPawn>(GetPawn());
	if (!Pilot)
	{
		// a robot that is out still hears its team lose a point; with no pawn at all, only the voice is left
		FRobotHitCallouts::Cue(GetWorld(), ERobotHitEvent(Kind), Count);
		return;
	}
	FRobotHitCallouts::Show(Pilot, ERobotHitEvent(Kind), Count, Victim, Name);
}
