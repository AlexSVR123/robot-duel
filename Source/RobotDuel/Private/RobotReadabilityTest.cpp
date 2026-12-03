// Automation for issue #80: heat cues on the real thermal code, the disarmed-pilot rule and the target panel setting.
// Rendered evidence (captures at 20, 40 and 60 m, lost arms from three sides, 3v3 frame time) is rd.HeatLossReview.
#include "RobotHeatCue.h"
#include "RobotDisarmPlan.h"
#include "RobotTargetPanel.h"
#include "RobotLossFeedback.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotPawn.h"
#include "RobotDuelData.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include <limits>

namespace
{
	bool LoadData(FRobotDuelData& Data)
	{
		FString Json;
		return FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json")))
			&& FJsonObjectConverter::JsonObjectStringToUStruct(Json, &Data, 0, 0);
	}

	/** A gun held on the trigger for HoldS seconds and then let go, through the same cooling, heat and cadence gates
	 *  ARobotPawn::UpdateWeapons uses, with the heat cue read after each step as TickHeatCues reads it. */
	struct FHeldFire
	{
		int32 Shots = 0, VentsHeld = 0, VentsAfter = 0, ReadyHeld = 0, Warns = 0;
		float FirstVent = -1.f, ReadyAfterRelease = -1.f, Throttled = 0.f;
		/** Seconds the gun had been out of lock when the ready cue came (-1: no ready cue after letting go). */
		float UnlockedBeforeReady = -1.f;
	};
	FHeldFire HoldTrigger(const FWeaponDef& Def, float HoldS, float AfterS)
	{
		FRobotWeapon W; W.Fit.Def = Def; W.Fit.Mult = 1.f;
		FHeldFire Out;
		const float Dt = 1.f / 120.f, Interval = 1.f / FMath::Max(0.01f, Def.FireRate);
		float Cd = 0.f, LastShot = -1.f, LateSum = 0.f, UnlockedSince = -1.f; int32 Late = 0;
		const int32 Steps = FMath::CeilToInt((HoldS + AfterS) / Dt);
		for (int32 I = 0; I < Steps; ++I)
		{
			const float T = I * Dt;
			const bool bHeld = T < HoldS;
			Cd -= Dt;
			W.CoolWeapon(Dt);
			if (bHeld && Cd <= 0.f && W.RecoveryLeft <= 0.f && W.HasShotHeatRoom())
			{
				W.AddShotHeat(); Cd = Interval; ++Out.Shots;
				if (LastShot >= 0.f && T > HoldS - 10.f) { LateSum += T - LastShot; ++Late; }
				LastShot = T;
			}
			if (W.bThermalLocked) UnlockedSince = -1.f;
			else if (UnlockedSince < 0.f) UnlockedSince = T;
			const uint8 Ev = W.HeatCue.Step(W.HeatFraction(), W.bThermalLocked, Dt, Interval);
			if (Ev & FRobotHeatCue::Warn) ++Out.Warns;
			if (Ev & FRobotHeatCue::Vent) { ++(bHeld ? Out.VentsHeld : Out.VentsAfter); if (Out.FirstVent < 0.f) Out.FirstVent = T; }
			if (Ev & FRobotHeatCue::Ready)
			{
				if (bHeld) ++Out.ReadyHeld;
				else if (Out.ReadyAfterRelease < 0.f) { Out.ReadyAfterRelease = T - HoldS; Out.UnlockedBeforeReady = UnlockedSince >= 0.f ? T - UnlockedSince : -1.f; }
			}
		}
		Out.Throttled = Late ? LateSum / Late : 0.f;
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotHeatCueTest, "RobotDuel.Readability.HeatCue", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotHeatCueTest::RunTest(const FString&)
{
	const float Dt = 1.f / 60.f;
	{
		FRobotHeatCue C; int32 Warns = 0;
		for (int32 I = 0; I <= 100; ++I) Warns += (C.Step(I / 100.f, false, Dt) & FRobotHeatCue::Warn) ? 1 : 0;
		for (int32 I = 0; I < 30; ++I) Warns += (C.Step(.9f, false, Dt) & FRobotHeatCue::Warn) ? 1 : 0;
		TestEqual(TEXT("climbing past 85% warns once, staying hot does not repeat it"), Warns, 1);
		C.Step(.7f, false, Dt);
		TestEqual(TEXT("no second warning before cooling below the re-arm level"), int32(C.Step(.9f, false, Dt) & FRobotHeatCue::Warn), 0);
		C.Step(.5f, false, Dt);
		TestTrue(TEXT("after cooling below 60% the warning is armed again"), (C.Step(.9f, false, Dt) & FRobotHeatCue::Warn) != 0);
	}
	{
		FRobotHeatCue C; int32 Vents = 0, Readies = 0;
		Vents += (C.Step(1.f, true, Dt) & FRobotHeatCue::Vent) ? 1 : 0;
		TestTrue(TEXT("a lock starts a vent episode at once"), Vents == 1 && C.bVenting);
		// a gun held at its limit: unlocked for one step, fires, locked again, again and again
		for (int32 I = 0; I < 600; ++I)
		{
			const bool bLocked = I % 20 != 0;
			const uint8 E = C.Step(.98f, bLocked, Dt, .4f);
			Vents += (E & FRobotHeatCue::Vent) ? 1 : 0; Readies += (E & FRobotHeatCue::Ready) ? 1 : 0;
		}
		TestTrue(TEXT("re-locking between shots stays one vent episode, with no ready cue"), Vents == 1 && Readies == 0 && C.bVenting);
		float Waited = 0.f;
		while (Waited < 5.f && !(C.Step(.8f, false, Dt, .4f) & FRobotHeatCue::Ready)) Waited += Dt;
		TestTrue(FString::Printf(TEXT("let go, it reads ready after the ready delay (%.2f s)"), Waited), Waited >= FRobotHeatCue::ReadyDelay(.4f) - 2.f * Dt && Waited <= FRobotHeatCue::ReadyDelay(.4f) + 2.f * Dt);
		TestFalse(TEXT("the episode is over"), C.bVenting);
	}
	{
		FRobotHeatCue C; C.Step(1.f, true, Dt);
		uint8 Seen = 0; float T = 0.f;
		while (T < FRobotHeatCue::MinVent + .2f) { Seen |= C.Step(.9f, false, Dt); T += Dt; if (Seen & FRobotHeatCue::Ready) break; }
		TestTrue(FString::Printf(TEXT("a one-frame lock is still shown for at least %.2f s (ready after %.2f s)"), FRobotHeatCue::MinVent, T), (Seen & FRobotHeatCue::Ready) && T >= FRobotHeatCue::MinVent - 2.f * Dt);
	}
	{
		FRobotHeatCue C; C.Step(1.f, true, Dt);
		const FRobotHeatCue Before = C;
		const uint8 E = C.Step(0.f, false, 0.f) | C.Step(0.f, false, -1.f) | C.Step(0.f, false, std::numeric_limits<float>::quiet_NaN());
		TestTrue(TEXT("a paused or invalid step changes nothing"), E == 0 && C.bVenting == Before.bVenting && C.VentAge == Before.VentAge && C.Unlocked == Before.Unlocked);
		TestEqual(TEXT("invalid heat reads as cold"), int32(FRobotHeatCue().Step(std::numeric_limits<float>::quiet_NaN(), false, Dt)), 0);
	}
	{
		float Last = 0.f; bool Monotonic = true, Bounded = true;
		for (int32 I = 0; I <= 100; ++I)
		{
			const float G = FRobotHeatCue::ReadGlow(I / 100.f, false);
			Monotonic &= G >= Last; Bounded &= G >= 0.f && G <= 1.f; Last = G;
		}
		TestTrue(TEXT("readable glow rises with heat and stays 0..1"), Monotonic && Bounded);
		TestTrue(TEXT("no readable glow below half heat"), FRobotHeatCue::ReadGlow(.49f, false) == 0.f);
		TestTrue(TEXT("a locked gun never glows less than three quarters"), FRobotHeatCue::ReadGlow(0.f, true) >= .75f && FRobotHeatCue::ReadGlow(1.f, true) >= FRobotHeatCue::ReadGlow(1.f, false));
		TestTrue(TEXT("a gun whose store holds one pulse gets no vent; two pulses do"), !FRobotHeatCue::ShowsLock(30.f, 30.f) && FRobotHeatCue::ShowsLock(60.f, 30.f) && FRobotHeatCue::ShowsLock(10.f, 0.f));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotHeatCueGunsTest, "RobotDuel.Readability.HeatCueOnRealGuns", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotHeatCueGunsTest::RunTest(const FString&)
{
	FRobotDuelData Data;
	if (!TestTrue(TEXT("actual weapon catalogue loads"), LoadData(Data))) return false;
	for (const TCHAR* Id : { TEXT("autocannon"), TEXT("laser") })
	{
		const FWeaponDef* Def = Data.Weapons.Find(Id);
		if (!TestNotNull(FString::Printf(TEXT("%s is in the catalogue"), Id), Def)) continue;
		const FHeldFire F = HoldTrigger(*Def, 40.f, 4.f);
		const float Interval = 1.f / FMath::Max(.01f, Def->FireRate);
		AddInfo(FString::Printf(TEXT("%s: first lock after %.1f s of fire, %.2f s between shots at its limit (%.2f s cold), ready %.2f s after the trigger is let go, %d shots"),
			Id, F.FirstVent, F.Throttled, Interval, F.ReadyAfterRelease, F.Shots));
		TestTrue(FString::Printf(TEXT("%s: 40 s on the trigger make one vent episode, no ready cue while held"), Id), F.VentsHeld == 1 && F.ReadyHeld == 0 && F.VentsAfter == 0);
		// Let go at its limit, a gun stays locked until its last pulse has cooled off; the ready delay counts from then.
		TestTrue(FString::Printf(TEXT("%s: it reads ready within a second of letting go (%.2f s)"), Id, F.ReadyAfterRelease), F.ReadyAfterRelease > 0.f && F.ReadyAfterRelease <= 1.f);
		const float Delay = FRobotHeatCue::ReadyDelay(Interval);
		TestTrue(FString::Printf(TEXT("%s: ready comes its ready delay after the lock lifts (%.3f s after, delay %.3f s)"), Id, F.UnlockedBeforeReady, Delay),
			F.UnlockedBeforeReady >= 0.f && FMath::Abs(F.UnlockedBeforeReady - Delay) <= 2.f / 120.f + 1e-3f);
		TestTrue(FString::Printf(TEXT("%s: at its limit it fires slower than cold (rules unchanged)"), Id), F.Throttled > Interval * 1.3f);
	}
	const FWeaponDef* Ballistic = Data.Weapons.Find(TEXT("autocannon"));
	const FWeaponDef* Energy = Data.Weapons.Find(TEXT("laser"));
	if (Ballistic && Energy)
	{
		const float B = HoldTrigger(*Ballistic, 40.f, 1.f).FirstVent, E = HoldTrigger(*Energy, 40.f, 1.f).FirstVent;
		TestTrue(FString::Printf(TEXT("the energy gun locks long before the ballistic one (%.1f s against %.1f s)"), E, B), E > 0.f && B > 0.f && E < 6.f && B > 10.f && B < 25.f);
	}
	// every single-shot gun in the catalogue: holding the trigger never strobes vent and ready
	int32 Guns = 0;
	for (const auto& Entry : Data.Weapons)
	{
		const FWeaponDef& Def = Entry.Value;
		if (Def.bHold || Def.Salvo > 1) continue;
		FRobotWeapon Probe; Probe.Fit.Def = Def; Probe.Fit.Mult = 1.f;
		const FRobotThermalProfile P = Probe.ThermalProfile();
		if (!FRobotHeatCue::ShowsLock(P.Capacity, P.PulseHeat)) continue;
		const float Interval = 1.f / FMath::Max(.01f, Def.FireRate);
		const FHeldFire F = HoldTrigger(Def, 40.f, FMath::Max(4.f, 3.f * Interval));
		++Guns;
		TestTrue(Entry.Key + TEXT(": held at its limit it vents once and only reads ready after it is let go"),
			F.VentsHeld <= 1 && F.ReadyHeld == 0 && F.VentsAfter == 0 && (F.VentsHeld == 0 || F.ReadyAfterRelease > 0.f));
	}
	TestTrue(FString::Printf(TEXT("the sweep covered the catalogue's guns (%d)"), Guns), Guns >= 20);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotDisarmPlanTest, "RobotDuel.AI.DisarmedPlan", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotDisarmPlanTest::RunTest(const FString&)
{
	using R = FRobotDisarmRules;
	FRobotDisarmFacts Armed; Armed.EnemyDistM = 20.f; Armed.ShortGunRangeM = 28.f; Armed.AllyDistM = 10.f;
	TestTrue(TEXT("with its main gun a pilot keeps its usual tactics"), R::Choose(Armed) == ERobotDisarmPlan::None && R::Choose(Armed, ERobotDisarmPlan::Cover) == ERobotDisarmPlan::None);

	FRobotDisarmFacts Lost; Lost.bMainGunLost = true; Lost.EnemyDistM = 30.f;
	TestTrue(TEXT("nothing short left and nobody near: back off to cover"), R::Choose(Lost) == ERobotDisarmPlan::Cover);
	Lost.AllyDistM = 40.f;
	TestTrue(TEXT("an ally within 60 m: guard it"), R::Choose(Lost) == ERobotDisarmPlan::Guard);
	Lost.ShortGunRangeM = 28.f;
	TestTrue(TEXT("a short-range gun left and the enemy within 45 m: close in with it"), R::Choose(Lost) == ERobotDisarmPlan::Close);
	Lost.EnemyDistM = 55.f;
	TestTrue(TEXT("too far to close from: guard instead"), R::Choose(Lost) == ERobotDisarmPlan::Guard);
	TestTrue(TEXT("already closing in, it keeps at it out to 60 m"), R::Choose(Lost, ERobotDisarmPlan::Close) == ERobotDisarmPlan::Close);
	Lost.EnemyDistM = 30.f; Lost.Health01 = .4f;
	TestTrue(TEXT("too hurt to start closing in"), R::Choose(Lost) == ERobotDisarmPlan::Guard);
	TestTrue(TEXT("but hurt while closing in, it keeps going down to 30%"), R::Choose(Lost, ERobotDisarmPlan::Close) == ERobotDisarmPlan::Close);
	Lost.Health01 = .25f;
	TestTrue(TEXT("below 30% it stops closing in"), R::Choose(Lost, ERobotDisarmPlan::Close) == ERobotDisarmPlan::Guard);
	Lost.ShortGunRangeM = 0.f; Lost.AllyDistM = 70.f;
	TestTrue(TEXT("a guard keeps its ally out to 85 m, a new choice does not take one past 60 m"), R::Choose(Lost, ERobotDisarmPlan::Guard) == ERobotDisarmPlan::Guard && R::Choose(Lost) == ERobotDisarmPlan::Cover);
	Lost.AllyDistM = 1.e6f;
	TestTrue(TEXT("its ally gone, a guard backs off to cover"), R::Choose(Lost, ERobotDisarmPlan::Guard) == ERobotDisarmPlan::Cover);
	TestTrue(TEXT("each plan has its own tactic name for the log"), FString(R::Tactic(ERobotDisarmPlan::Cover)) == TEXT("cover") && FString(R::Tactic(ERobotDisarmPlan::Guard)) == TEXT("guard") && FString(R::Tactic(ERobotDisarmPlan::Close)) == TEXT("close") && FString(R::Tactic(ERobotDisarmPlan::None)).IsEmpty());

	// what decided before this change: ARobotPawn::Reach() skips broken guns, and RobotAIController's Decide rushed
	// at a reach of 24 m or less. A pilot with nothing left (reach 0) therefore rushed; the plan sends it to cover.
	FRobotDisarmFacts Unarmed; Unarmed.bMainGunLost = true; Unarmed.EnemyDistM = 20.f;
	TestTrue(TEXT("a pilot with no gun left no longer rushes: it backs off"), R::Choose(Unarmed) == ERobotDisarmPlan::Cover);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotTargetPanelTest, "RobotDuel.HUD.TargetPanelSetting", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotTargetPanelTest::RunTest(const FString&)
{
	FRobotDuelData Data;
	if (!TestTrue(TEXT("data loads"), LoadData(Data))) return false;
	TestTrue(TEXT("the data default is the full panel, as before"), FRobotTargetPanel::FromData(Data.Rules.TargetPanel) == ERobotTargetPanel::Full);
	TestTrue(TEXT("the struct default is the full panel too"), FRobotTargetPanel::FromData(FRulesDef().TargetPanel) == ERobotTargetPanel::Full);
	TestTrue(TEXT("rd.TargetPanel -1 follows the data"), FRobotTargetPanel::Resolve(-1, Data.Rules.TargetPanel) == ERobotTargetPanel::Full);
	TestTrue(TEXT("data \"cues\" (any case, spaces) hides the readings"), FRobotTargetPanel::Resolve(-1, TEXT(" Cues ")) == ERobotTargetPanel::Cues);
	TestTrue(TEXT("rd.TargetPanel 0 forces world cues only"), FRobotTargetPanel::Resolve(0, TEXT("full")) == ERobotTargetPanel::Cues);
	TestTrue(TEXT("rd.TargetPanel 1 forces the full panel"), FRobotTargetPanel::Resolve(1, TEXT("cues")) == ERobotTargetPanel::Full);
	TestTrue(TEXT("an unknown data value is the full panel"), FRobotTargetPanel::FromData(TEXT("minimal")) == ERobotTargetPanel::Full);
	TestTrue(TEXT("full never hides anything"), !FRobotTargetPanel::HidesExact(ERobotTargetPanel::Full, true, false));
	TestTrue(TEXT("cues hides an enemy's numbers from its opponent"), FRobotTargetPanel::HidesExact(ERobotTargetPanel::Cues, true, false));
	TestTrue(TEXT("cues never hides your own side or what an observer sees"), !FRobotTargetPanel::HidesExact(ERobotTargetPanel::Cues, false, false) && !FRobotTargetPanel::HidesExact(ERobotTargetPanel::Cues, true, true));

	FRobotLossNotice N; N.Serial = 1; N.AtReal = 10.;
	TestTrue(TEXT("the attacker's notice fades in, holds and is gone after its time"), FRobotLossFeedback::Opacity(N, 10.) == 0.f && FRobotLossFeedback::Opacity(N, 11.) > .99f
		&& FRobotLossFeedback::Opacity(N, 10. + FRobotLossFeedback::ShowSeconds) == 0.f && FRobotLossFeedback::Opacity(FRobotLossNotice(), 11.) == 0.f);
	return true;
}
#endif
