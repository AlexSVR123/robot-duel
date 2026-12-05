// Unattended AI vs AI matches for looking at what the bots do, not only who wins.
//   Editor / development builds, console:
//     rd.BotMatch [map=0+2+5|all] [size=1+3+5] [rule=sector|elim] [skill=normal] [blue=normal] [time=240] [speed=4] [seed=1] [repeat=1] [preset=same|menu|N]
//                 [layout=proving] [bluekit=<kit id|N>] [redkit=<kit id|N>] [cover=0|1|2|3] [kneel=0|1|2|3] [quit]
//   player: the first robot is the local player's, standing still (for looking at the HUD while it is shot at:
//   a rendered run saves pictures while incoming-fire arcs are up).
//   preset=same (the default) gives both sides the same random robot each match, so a result says something
//   about the pilots; with rd.AI.TeamBrain 2 or 3 only one side has the team brain.
//   layout=, bluekit=, redkit= make every map 0 match a test duel (RobotTestDuel.cpp, docs/TACTICS.md): that arena layout
//   (DATA.arenaLayouts, default classic) and a core kit robot per side (DATA.kitPresets); a side without a kit gets the
//   other side's, and with neither both sides get the same random kit robot each match. Kits replace preset=, and the
//   large maps ignore all three. The menu's own setup comes back after each match.
//   cover= sets rd.AI.Cover for the run (fighting from cover in arena duels, RobotCoverPlan.h: 0 off, 1 both sides,
//   2 blue only, 3 red only); each line then says the share of pilot time spent with a spot (cover=) and of it standing
//   at the hide spot (hide=), the steps out (peeks=) and how often a pilot was given another spot (spots=).
//   kneel= sets rd.AI.Kneel for the run (kneeling behind low cover, RobotKneel.h: 0 off, 1 both sides, 2 blue only,
//   3 red only); each line then says the share of pilot time spent down on both knees or on the way (kneel=) and how
//   often pilots went down (kneels=).
//   Any build, including the packaged Shipping game, command line (the game quits when the matches are done):
//     -RDBotMatch=map=2+5,size=3,time=240
// One line per match: time to the first sighting and the first damage, time spent pushing against something,
// the plans each side used, the result; in Sector Control also how often beacons were taken, how often one changed
// sides and how often the majority did; and the balance counters (kill times, tier at each kill, heat lock).
// The lines go to the game log (BOT_MATCH) and to the session's
// diagnostics log (event=bot_match), which a Shipping build writes too. A rendered run also saves a picture
// of each match under Saved/BotMatch. Maps: 0 arena, 1 salvage yard, 2 Sunshine City, 3 village, 4 Frostpeak,
// 5 Cinderwake, 6 Coral Cove, 7 Mars.
#include "RobotDuelGameMode.h"
#include "RobotAIController.h"
#include "RobotArenaLayout.h"
#include "RobotCombat.h"
#include "RobotDiagnostics.h"
#include "RobotDuelData.h"
#include "RobotModules.h"
#include "RobotWar.h"
#include "RobotWarAI.h"
#include "RobotNav.h"
#include "RobotPawn.h"
#include "RobotPerception.h"
#include "RobotTeamBrain.h"
#include "Engine/World.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

namespace
{
	struct FBotMatchCase { int32 Map = 0, Size = 1; };
	struct FBotMatchRun
	{
		TWeakObjectPtr<UWorld> World; FTimerHandle Timer;
		TArray<FBotMatchCase> Cases; int32 Index = -1, Waited = 0, Done = 0;
		bool bQuit = false, bSector = true, bPending = true, bPictured = false;
		/** trace: every ten seconds one BOT_TRACE line per robot (where it is, what it is doing, what it shoots at). */
		bool bTrace = false; float NextTrace = 0.f;
		/** player: the local player has the first robot and does nothing; up to three pictures per match of its incoming-fire arcs. */
		bool bPlayer = false; int32 ArcShots = 0; double ArcShotAt = -1.e9;
		/** -1: the same random robot on both sides, -2: whatever the menu has, else that preset on both sides. */
		int32 Preset = -1, Wins[2] = { 0, 0 }, Leads[2] = { 0, 0 }, Unfinished = 0;
		float Limit = 240.f, Speed = 4.f;
		FString Blue = TEXT("normal"), Red = TEXT("normal");
		/** Test duels on map 0: the layout and the kit robot per side (INDEX_NONE: the other side's, or a random one). */
		bool bTest = false; FString Layout; int32 Kit[2] = { INDEX_NONE, INDEX_NONE };
		double T0 = -1., Last = 0.;
		float FirstSight = -1.f, FirstDamage = -1.f, Stuck = 0.f;
		TMap<FString, float> StuckBy;
		float PlanTime[2][int32(ERobotTeamPlan::Count)] = {};
		/** How much of a side shoots the same enemy, averaged over the fight (1 = everybody on one target). */
		float ShareSum[2] = { 0.f, 0.f }, ShareTime[2] = { 0.f, 0.f };
		/** Per side, in pilot-seconds: alive, with a trigger down, with the target in sight; and how often pilots changed target. */
		float PilotTime[2] = { 0.f, 0.f }, Firing[2] = { 0.f, 0.f }, Sight[2] = { 0.f, 0.f };
		int32 Retargets[2] = { 0, 0 };
		/** Fighting from cover (RobotCoverPlan.h): pilot-seconds with a spot, and each pilot's peeks, seconds at its hide
		 *  spot and spot changes so far. */
		float CoverTime[2] = { 0.f, 0.f };
		/** Kneeling (RobotKneel.h): pilot-seconds down or on the way, and each pilot's posture last step and times down. */
		float KneelTime[2] = { 0.f, 0.f };
		int32 Kneels[2] = { 0, 0 };
		TMap<const void*, bool> WasDown;
		TMap<const void*, int32> PeekBy[2], SpotBy[2];
		TMap<const void*, float> HideBy[2];
		TMap<TWeakObjectPtr<const ARobotAIController>, TWeakObjectPtr<const ARobotPawn>> LastTarget;
		/** Sector Control: beacons taken per side, beacons that went from one side to the other, changes of the side holding the majority. */
		int32 Taken[2] = { 0, 0 }, Flips = 0, MajorityChanges = 0, LastMajority = INDEX_NONE;
		TArray<int32> PointNow, PointLastSide;
		/** Balance counters, per robot life. A life is keyed by side and robot name, so a war refit (a new pawn that keeps its
		 *  damage) continues it and the pawn after a death starts a new one. FirstHit: the first loss of any part, plate or pilot
		 *  hit point; LastHealthy: the last time Health01 was at or above 75%. A kill gives two times: from the first hit and
		 *  from the last healthy moment (the decisive exchange). */
		struct FLife { TWeakObjectPtr<const ARobotPawn> Pawn; float FirstHit = -1.f, LastHealthy = 0.f, Prev = 0.f; int32 Team = 0, Tier = 0, Kills = 0; bool bOut = false; };
		TMap<FString, FLife> Lives;
		TArray<float> KillSpan, KillBurst;
		/** kills with the killer's best tier above, equal to and below the victim's; kills within 1 s of the first hit */
		int32 TierUp = 0, TierEven = 0, TierDown = 0, Quick = 0, FirstKill = INDEX_NONE;
		/** pilot-seconds with a trigger down while the core or a gun is overheated; first time a side carries tier 1, 2, 3 */
		float Hot[2] = { 0.f, 0.f }, TierAt[2][3] = { { -1.f, -1.f, -1.f }, { -1.f, -1.f, -1.f } };

		static int32 BestTier(const ARobotPawn* R)
		{
			int32 Best = 0;
			for (const FRobotWeapon& Wp : R->Weapons) Best = FMath::Max(Best, Wp.Fit.Def.FuseTier);
			return Best;
		}
		static float Integrity(const ARobotPawn* R)
		{
			float Sum = FMath::Max(0.f, R->PilotHp);
			for (const TPair<FName, FRobotPart>& P : R->Parts) Sum += FMath::Max(0.f, P.Value.Hp);
			for (const FArmorTile& X : R->Tiles) if (X.bAlive) Sum += FMath::Max(0.f, X.Hp);
			return Sum;
		}
		static float Median(TArray<float> V)
		{
			if (V.IsEmpty()) return -1.f;
			V.Sort();
			return V.Num() % 2 ? V[V.Num() / 2] : .5f * (V[V.Num() / 2 - 1] + V[V.Num() / 2]);
		}
		void TrackLives(float T)
		{
			ARobotDuelGameMode* M = G();
			TArray<FString> Fallen, Scorers;
			for (ARobotPawn* R : M->Robots)
			{
				if (!R || R->Team < 0 || R->Team > 1) continue;
				const FString Key = FString::Printf(TEXT("%d:%s"), R->Team, *R->RobotName);
				FLife* L = Lives.Find(Key);
				if (!L || (L->bOut && L->Pawn.Get() != R && !R->IsOut()))
				{
					L = &Lives.Add(Key, FLife());
					L->Pawn = R; L->Team = R->Team; L->Kills = R->Tally.Kills; L->LastHealthy = T; L->Prev = Integrity(R);
				}
				if (R->Tally.Kills > L->Kills) Scorers.Add(Key);
				L->Kills = R->Tally.Kills; // a new pawn may start its tally again
				if (L->bOut) continue;
				const float H = Integrity(R);
				if (L->Pawn.Get() != R) L->Pawn = R; // a refit: the new pawn's parts and plates differ, so no hit is read from the change
				else if (H < L->Prev - .01f && L->FirstHit < 0.f) L->FirstHit = T;
				L->Prev = H;
				L->Tier = FMath::Max(L->Tier, BestTier(R));
				for (int32 K = 0; K < 3; ++K) if (L->Tier > K && TierAt[R->Team][K] < 0.f) TierAt[R->Team][K] = T;
				if (R->Health01() >= .75f) L->LastHealthy = T;
				if (R->IsOut()) { L->bOut = true; if (L->FirstHit >= 0.f) Fallen.Add(Key); }
			}
			for (const FString& K : Fallen)
			{
				const FLife& L = Lives.FindChecked(K);
				KillSpan.Add(T - L.FirstHit); KillBurst.Add(T - FMath::Max(L.FirstHit, L.LastHealthy));
				if (T - L.FirstHit <= 1.f) ++Quick;
				// the killer: an enemy whose tally rose in this step. A death no enemy scored (own splash, the map) counts for the
				// kill times only, and a step in which two enemies scored is left out of the tier comparison.
				const FLife* By = nullptr; int32 N = 0;
				for (const FString& S : Scorers) if (const FLife& X = Lives.FindChecked(S); X.Team != L.Team) { By = &X; ++N; }
				if (N == 0) continue;
				if (FirstKill == INDEX_NONE) FirstKill = By->Team;
				if (N != 1) continue;
				if (By->Tier > L.Tier) ++TierUp; else if (By->Tier == L.Tier) ++TierEven; else ++TierDown;
			}
		}
		ARobotDuelGameMode* G() const { return World.IsValid() ? World->GetAuthGameMode<ARobotDuelGameMode>() : nullptr; }
		/** The kit robot's id on that side in a test duel, "-" outside one. */
		static FString KitId(const ARobotDuelGameMode* M, int32 Team)
		{
			const TArray<FPresetDef>& Kits = URobotDuelDataSubsystem::D(M).KitPresets;
			return M->bTestDuel && Kits.IsValidIndex(M->TestKitInPlay[Team]) ? Kits[M->TestKitInPlay[Team]].Id : FString(TEXT("-"));
		}

		void Next()
		{
			bPending = false;
			ARobotDuelGameMode* M = G();
			if (!M) return;
			if (++Index >= Cases.Num())
			{
				World->GetTimerManager().ClearTimer(Timer);
				const FString Sum = FString::Printf(TEXT("matches=%d blue_wins=%d red_wins=%d unfinished=%d blue_ahead=%d red_ahead=%d"), Done, Wins[0], Wins[1], Unfinished, Leads[0], Leads[1]);
				UE_LOG(LogTemp, Display, TEXT("BOT_MATCH_COMPLETE %s"), *Sum);
				FRobotDiagnostics::Event(World.Get(), TEXT("bot_match_complete"), Sum);
				if (bQuit) { FTimerHandle Exit; World->GetTimerManager().SetTimer(Exit, [] { FPlatformMisc::RequestExit(false); }, .35f, false); }
				return;
			}
			const FBotMatchCase& Case = Cases[Index];
			M->EnterMenu();
			if (bPlayer) M->SetMode(Case.Size >= 5 ? ERobotMatchMode::Team5v5 : Case.Size >= 3 ? ERobotMatchMode::Team3v3 : ERobotMatchMode::VsAI);
			else M->SetMode(Case.Size >= 5 ? ERobotMatchMode::Team5v5Watch : Case.Size >= 3 ? ERobotMatchMode::Team3v3Watch : ERobotMatchMode::Watch);
			M->SetMapChoice(Case.Map);
			M->BattleRule = bSector ? ERobotBattleRule::SectorControl : ERobotBattleRule::Elimination;
			M->Difficulty = Red; M->BlueDifficulty = Blue;
			if (const int32 Count = URobotDuelDataSubsystem::D(World.Get()).Presets.Num(); Preset != -2 && Count > 0)
			{
				const int32 Pick = Preset >= 0 ? FMath::Min(Preset, Count - 1) : FMath::RandRange(0, Count - 1);
				M->bUseCustomLoadouts = false;
				M->PlayerPreset = M->EnemyPreset = M->ShownA = M->ShownB = Pick;
			}
			const FRobotDuelData& D = URobotDuelDataSubsystem::D(World.Get());
			if (bTest && Case.Map == 0 && D.KitPresets.Num() > 0)
			{
				const int32 Any = FMath::RandRange(0, D.KitPresets.Num() - 1);
				const int32 BlueKit = Kit[0] >= 0 ? Kit[0] : Kit[1] >= 0 ? Kit[1] : Any, RedKit = Kit[1] >= 0 ? Kit[1] : BlueKit;
				if (!M->StartTestDuel(M->Mode, Layout, BlueKit, RedKit, Red)) M->StartMatch(); // logged as TEST_DUEL refused
			}
			else M->StartMatch();
			M->FinishPerks();
			M->Countdown = 0.f;
			T0 = -1.; Waited = 0; FirstSight = FirstDamage = -1.f; Stuck = 0.f; StuckBy.Reset(); bPictured = false; NextTrace = 0.f; ArcShots = 0; ArcShotAt = -1.e9;
			FMemory::Memzero(PlanTime);
			ShareSum[0] = ShareSum[1] = ShareTime[0] = ShareTime[1] = 0.f;
			for (int32 Team = 0; Team < 2; ++Team) { PilotTime[Team] = Firing[Team] = Sight[Team] = CoverTime[Team] = KneelTime[Team] = 0.f; Retargets[Team] = Kneels[Team] = 0; PeekBy[Team].Reset(); SpotBy[Team].Reset(); HideBy[Team].Reset(); }
			WasDown.Reset();
			LastTarget.Reset();
			Taken[0] = Taken[1] = Flips = MajorityChanges = 0; LastMajority = INDEX_NONE; PointNow.Reset(); PointLastSide.Reset();
			Lives.Reset(); KillSpan.Reset(); KillBurst.Reset();
			if (URobotModulesSubsystem* MS = URobotModulesSubsystem::Get(World.Get())) MS->Downs.Reset();
			TierUp = TierEven = TierDown = Quick = 0; FirstKill = INDEX_NONE;
			for (int32 Team = 0; Team < 2; ++Team) { Hot[Team] = 0.f; for (int32 K = 0; K < 3; ++K) TierAt[Team][K] = -1.f; }
		}

		void Finish(const FString& Result, float T)
		{
			ARobotDuelGameMode* M = G();
			const FBotMatchCase& Case = Cases[Index];
			int32 Kills[2] = { 0, 0 }, Shots[2] = { 0, 0 }, Hits[2] = { 0, 0 }; float Dealt[2] = { 0.f, 0.f };
			for (ARobotPawn* R : M->Robots) if (R && R->Team >= 0 && R->Team < 2) { Kills[R->Team] += R->Tally.Kills; Dealt[R->Team] += R->Tally.Dmg; Shots[R->Team] += R->Tally.Shots; Hits[R->Team] += R->Tally.Hits; }
			float Worst = 0.f; FString WorstName;
			for (const TPair<FString, float>& S : StuckBy) if (S.Value > Worst) { Worst = S.Value; WorstName = S.Key; }
			FString Plans[2];
			for (int32 Team = 0; Team < 2; ++Team)
				for (int32 P = 0; P < int32(ERobotTeamPlan::Count); ++P)
					if (PlanTime[Team][P] > 0.5f) Plans[Team] += FString::Printf(TEXT("%s%s:%.0f"), Plans[Team].IsEmpty() ? TEXT("") : TEXT(","), FRobotTeamBrain::PlanName(ERobotTeamPlan(P)), PlanTime[Team][P]);
			// who is ahead when the clock stops a match: beacons' reserves, then kills, then robots left
			float Score[2] = { float(Kills[0]), float(Kills[1]) };
			if (M->War && M->IsSectorControl()) { Score[0] = M->War->Reserves[0]; Score[1] = M->War->Reserves[1]; }
			else if (!M->War) { Score[0] = float(M->AliveOnTeam(0)); Score[1] = float(M->AliveOnTeam(1)); }
			const int32 Lead = FMath::IsNearlyEqual(Score[0], Score[1], 0.01f) ? INDEX_NONE : Score[0] > Score[1] ? 0 : 1;
			if (Result == TEXT("blue")) ++Wins[0]; else if (Result == TEXT("red")) ++Wins[1]; else { ++Unfinished; if (Lead >= 0) ++Leads[Lead]; }
			FString Line = FString::Printf(TEXT("map=%d name=\"%s\" size=%d rule=%s skill=%s/%s robot=\"%s\" layout=%s blue_kit=%s red_kit=%s result=%s lead=%s score=%.0f/%.0f duration_s=%.0f first_sight_s=%.1f first_damage_s=%.1f stuck_s=%.1f worst_stuck_s=%.1f worst=\"%s\" kills=%d/%d alive=%d/%d damage=%.0f/%.0f shots=%d/%d hit_share=%.2f/%.2f same_target=%.2f/%.2f firing=%.2f/%.2f in_sight=%.2f/%.2f retargets_min=%.1f/%.1f plans_blue=[%s] plans_red=[%s] beacons_taken=%d/%d beacon_flips=%d majority_changes=%d"),
				Case.Map, *M->MapName(Case.Map), Case.Size, Case.Map == 0 ? TEXT("duel") : bSector ? TEXT("sector") : TEXT("elim"), *Blue, *Red,
				M->bTestDuel ? *M->KitName(M->TestKitInPlay[0]) : *M->PresetName(M->ShownA), Case.Map != 0 ? TEXT("-") : M->ArenaLayout.IsEmpty() ? FRobotArenaLayout::Classic : *M->ArenaLayout,
				*KitId(M, 0), *KitId(M, 1), *Result,
				Lead == 0 ? TEXT("blue") : Lead == 1 ? TEXT("red") : TEXT("even"), Score[0], Score[1], T, FirstSight, FirstDamage, Stuck, Worst, *WorstName,
				Kills[0], Kills[1], M->AliveOnTeam(0), M->AliveOnTeam(1), Dealt[0], Dealt[1], Shots[0], Shots[1],
				float(Hits[0]) / FMath::Max(1, Shots[0]), float(Hits[1]) / FMath::Max(1, Shots[1]),
				ShareSum[0] / FMath::Max(0.01f, ShareTime[0]), ShareSum[1] / FMath::Max(0.01f, ShareTime[1]),
				Firing[0] / FMath::Max(0.01f, PilotTime[0]), Firing[1] / FMath::Max(0.01f, PilotTime[1]), Sight[0] / FMath::Max(0.01f, PilotTime[0]), Sight[1] / FMath::Max(0.01f, PilotTime[1]),
				Retargets[0] * 60.f / FMath::Max(0.01f, PilotTime[0]), Retargets[1] * 60.f / FMath::Max(0.01f, PilotTime[1]), *Plans[0], *Plans[1], Taken[0], Taken[1], Flips, MajorityChanges);
			// fighting from cover (RobotCoverPlan.h): the share of pilot time with a spot and of it standing at the hide
			// spot, the steps out of it, and how often a pilot was given another spot
			int32 Peeks[2] = { 0, 0 }, SpotChanges[2] = { 0, 0 };
			float HideTime[2] = { 0.f, 0.f };
			for (int32 Team = 0; Team < 2; ++Team)
			{
				for (const TPair<const void*, int32>& Pk : PeekBy[Team]) Peeks[Team] += Pk.Value;
				for (const TPair<const void*, int32>& Sp : SpotBy[Team]) SpotChanges[Team] += Sp.Value;
				for (const TPair<const void*, float>& Hd : HideBy[Team]) HideTime[Team] += Hd.Value;
			}
			Line += FString::Printf(TEXT(" cover=%.2f/%.2f peeks=%d/%d hide=%.2f/%.2f spots=%d/%d"), CoverTime[0] / FMath::Max(0.01f, PilotTime[0]), CoverTime[1] / FMath::Max(0.01f, PilotTime[1]), Peeks[0], Peeks[1],
				HideTime[0] / FMath::Max(0.01f, PilotTime[0]), HideTime[1] / FMath::Max(0.01f, PilotTime[1]), SpotChanges[0], SpotChanges[1]);
			// kneeling behind low cover (RobotKneel.h): the share of pilot time down or on the way, and the times down
			Line += FString::Printf(TEXT(" kneel=%.2f/%.2f kneels=%d/%d"), KneelTime[0] / FMath::Max(0.01f, PilotTime[0]), KneelTime[1] / FMath::Max(0.01f, PilotTime[1]), Kneels[0], Kneels[1]);
			// drone armour (docs/BALANCE.md): drones shot down by an enemy, how long they lasted from the first hit and from
			// launch, their hit points, and the time from the first hit by the killer's best gun tier
			if (const URobotModulesSubsystem* MS = URobotModulesSubsystem::Get(World.Get()))
			{
				int32 Lost[2] = { 0, 0 };
				TArray<float> Ttk, Life, Hp, ByTier[4];
				for (const URobotModulesSubsystem::FDroneDown& Dd : MS->Downs)
				{
					if (Dd.Team >= 0 && Dd.Team < 2) ++Lost[Dd.Team];
					Ttk.Add(Dd.Ttk); Life.Add(Dd.Life); Hp.Add(Dd.MaxHp);
					ByTier[FMath::Clamp(Dd.KillerTier, 0, 3)].Add(Dd.Ttk);
				}
				FString Tiers;
				for (int32 K = 0; K < 4; ++K) Tiers += FString::Printf(TEXT("%st%d:%.1f/%d"), K ? TEXT(",") : TEXT(""), K, Median(ByTier[K]), ByTier[K].Num());
				Line += FString::Printf(TEXT(" drones_down=%d/%d drone_ttk_median_s=%.1f drone_life_median_s=%.1f drone_hp_median=%.0f drone_ttk_by_tier=[%s]"),
					Lost[0], Lost[1], Median(Ttk), Median(Life), Median(Hp), *Tiers);
			}
			// balance: how long kills take, whether tiers decide them, whether heat ever binds (docs/BALANCE.md)
			FString Times;
			// the list is capped: the Shipping diagnostics log keeps 1600 characters of a line
			for (int32 I = 0; I < FMath::Min(KillSpan.Num(), 25); ++I) Times += FString::Printf(TEXT("%s%.1f/%.1f"), I ? TEXT(",") : TEXT(""), KillSpan[I], KillBurst[I]);
			if (KillSpan.Num() > 25) Times += FString::Printf(TEXT(",+%d"), KillSpan.Num() - 25);
			Line += FString::Printf(TEXT(" timed_kills=%d ttk_median_s=%.1f ttk_burst_median_s=%.1f quick_kills=%d tier_kills=%d/%d/%d first_kill=%s hot=%.3f/%.3f tier1_s=%.0f/%.0f tier2_s=%.0f/%.0f tier3_s=%.0f/%.0f kill_times=[%s]"),
				KillSpan.Num(), Median(KillSpan), Median(KillBurst), Quick, TierUp, TierEven, TierDown, FirstKill == 0 ? TEXT("blue") : FirstKill == 1 ? TEXT("red") : TEXT("none"),
				Hot[0] / FMath::Max(0.01f, Firing[0]), Hot[1] / FMath::Max(0.01f, Firing[1]),
				TierAt[0][0], TierAt[1][0], TierAt[0][1], TierAt[1][1], TierAt[0][2], TierAt[1][2], *Times);
			UE_LOG(LogTemp, Display, TEXT("BOT_MATCH %s"), *Line);
			FRobotDiagnostics::Event(World.Get(), TEXT("bot_match"), Line);
			++Done;
			UGameplayStatics::SetGlobalTimeDilation(World.Get(), 1.f);
			M->EnterMenu();
			bPending = true;
		}

		void Step()
		{
			ARobotDuelGameMode* M = G();
			if (!M) return;
			if (bPending) { Next(); return; }
			UWorld* W = World.Get();
			const double Now = W->GetTimeSeconds();
			if (T0 < 0.)
			{
				if (M->State == ERobotMatchState::Countdown) M->Countdown = 0.f;
				if (M->State == ERobotMatchState::Fight) { T0 = Last = Now; UGameplayStatics::SetGlobalTimeDilation(W, Speed); }
				else if (++Waited > 400) Finish(TEXT("no_start"), 0.f);
				return;
			}
			const float Dt = float(Now - Last), T = float(Now - T0);
			Last = Now;
			if (M->State == ERobotMatchState::Fight)
			{
				float Dmg = 0.f;
				for (ARobotPawn* R : M->Robots)
				{
					if (!R) continue;
					Dmg += R->Tally.Dmg;
					if (!R->IsOut() && !R->bSafe && Cast<ARobotAIController>(R->GetController()) && FMath::Abs(R->Input.Throttle) > 0.5f && R->Vel.Size2D() < 0.6f)
					{
						Stuck += Dt; StuckBy.FindOrAdd(R->RobotName) += Dt;
					}
				}
				if (FirstDamage < 0.f && Dmg > 0.f) FirstDamage = T;
				TrackLives(T);
				if (FirstSight < 0.f)
					for (ARobotPawn* A : M->Robots)
					{
						if (!A || A->IsOut()) continue;
						for (ARobotPawn* B : M->Robots)
							if (B && B->Team != A->Team && !B->IsOut() && RobotPerception::VisibleTarget(A, B)) { FirstSight = T; break; }
						if (FirstSight >= 0.f) break;
					}
				for (int32 Team = 0; Team < 2; ++Team)
					if (const FRobotTeamBrain* B = FRobotTeamBrain::Peek(W, Team)) PlanTime[Team][int32(B->Plan)] += Dt;
				for (int32 Team = 0; Team < 2; ++Team)
				{
					TMap<const ARobotPawn*, int32> Shot; int32 Pilots = 0, Most = 0;
					for (ARobotPawn* R : M->Robots)
						if (R && R->Team == Team && !R->IsOut())
							if (const ARobotAIController* AI = Cast<ARobotAIController>(R->GetController()))
								if (const ARobotPawn* Tg = AI->Target.Get(); Tg && !Tg->IsOut()) { ++Pilots; Most = FMath::Max(Most, ++Shot.FindOrAdd(Tg)); }
					if (Pilots >= 2) { ShareSum[Team] += Dt * Most / Pilots; ShareTime[Team] += Dt; }
				}
				for (ARobotPawn* R : M->Robots)
				{
					const ARobotAIController* AI = R && !R->IsOut() && !R->bSafe && R->Team >= 0 && R->Team < 2 ? Cast<ARobotAIController>(R->GetController()) : nullptr;
					if (!AI) continue;
					PilotTime[R->Team] += Dt;
					if (R->Input.bFireL || R->Input.bFireR || R->Input.bFireS)
					{
						Firing[R->Team] += Dt;
						if (R->bOverheated || R->Weapons.ContainsByPredicate([](const FRobotWeapon& Wp) { return Wp.bThermalLocked; })) Hot[R->Team] += Dt;
					}
					if (AI->HasCurrentVisual()) Sight[R->Team] += Dt;
					if (AI->Cover.Step != ERobotCoverStep::Off) CoverTime[R->Team] += Dt;
					if (R->Kneel.Holds()) KneelTime[R->Team] += Dt;
					bool& Down = WasDown.FindOrAdd(static_cast<const void*>(R));
					if (R->Kneel.IsDown() && !Down) ++Kneels[R->Team];
					Down = R->Kneel.IsDown();
					PeekBy[R->Team].FindOrAdd(static_cast<const void*>(AI)) = AI->Cover.Peeks;
					SpotBy[R->Team].FindOrAdd(static_cast<const void*>(AI)) = AI->Cover.Spots;
					HideBy[R->Team].FindOrAdd(static_cast<const void*>(AI)) = AI->Cover.AtHide;
					TWeakObjectPtr<const ARobotPawn>& Was = LastTarget.FindOrAdd(AI);
					if (Was.IsValid() && AI->Target.IsValid() && Was.Get() != AI->Target.Get()) ++Retargets[R->Team];
					Was = AI->Target.Get();
				}
				if (const ARobotWar* Sector = M->IsSectorControl() ? M->War : nullptr)
				{
					const int32 N = Sector->PointOwner.Num();
					if (PointNow.Num() != N) { PointNow.Init(INDEX_NONE, N); PointLastSide.Init(INDEX_NONE, N); }
					for (int32 I = 0; I < N; ++I)
					{
						const int32 Owner = Sector->PointOwner[I];
						if (Owner == PointNow[I]) continue;
						PointNow[I] = Owner;
						if (Owner < 0 || Owner > 1) continue;
						++Taken[Owner];
						if (PointLastSide[I] != INDEX_NONE && PointLastSide[I] != Owner) ++Flips;
						PointLastSide[I] = Owner;
					}
					const int32 Need = N / 2 + 1, Major = Sector->PointsHeld(0) >= Need ? 0 : Sector->PointsHeld(1) >= Need ? 1 : INDEX_NONE;
					if (Major != INDEX_NONE && Major != LastMajority) { if (LastMajority != INDEX_NONE) ++MajorityChanges; LastMajority = Major; }
				}
				if (bTrace && T >= NextTrace)
				{
					NextTrace = T + 10.f;
					static const TCHAR* Modes[] = { TEXT("farm"), TEXT("fight"), TEXT("shop"), TEXT("base"), TEXT("retreat"), TEXT("loot"), TEXT("drop"), TEXT("squad") };
					if (const ARobotWar* War = M->War)
					{
						FString Points;
						const TArray<FWarZone>& Zones = War->ZoneList();
						for (int32 I = 0; I < War->PointZones.Num(); ++I)
							if (Zones.IsValidIndex(War->PointZones[I]) && War->PointOwner.IsValidIndex(I) && War->PointCount.IsValidIndex(I))
							{
								const FWarZone& Z = Zones[War->PointZones[I]];
								Points += FString::Printf(TEXT(" %s(%.0f,%.0f r%.0f owner=%d on=%d/%d)"), *Z.Name, Z.CZ, Z.CX, Z.R, War->PointOwner[I], War->PointCount[I].X, War->PointCount[I].Y);
							}
						UE_LOG(LogTemp, Display, TEXT("BOT_TRACE t=%.0f points:%s"), T, *Points);
					}
					for (int32 I = 0; I < M->Robots.Num(); ++I)
					{
						const ARobotPawn* R = M->Robots[I];
						if (!R) continue;
						const ARobotAIController* AI = Cast<ARobotAIController>(R->GetController());
						const ARobotWarAI* WarAI = Cast<ARobotWarAI>(AI);
						const ARobotPawn* Tg = AI ? AI->Target.Get() : nullptr;
						const FVector P = R->GetActorLocation();
						FString Goal = TEXT("none");
						if (AI && AI->Goal.IsSet()) Goal = FString::Printf(TEXT("(%.0f,%.0f) %.0fm route=%.0fm"), AI->Goal->X / RD_M, AI->Goal->Y / RD_M, FVector2D::Distance(AI->Goal.GetValue(), FVector2D(P)) / RD_M,
							FRobotNav::PathLength(World.Get(), FVector2D(P), AI->Goal.GetValue()));
						UE_LOG(LogTemp, Display, TEXT("BOT_TRACE t=%.0f %s%s pos=(%.0f,%.0f) v=%.1f hp=%.0f%% mode=%s tactic=%s goal=%s target=%s %.0fm sees=%d fire=%d safe=%d guns=%d reach=%.0f credits=%.0f"),
							T, *R->RobotName, R->IsOut() ? TEXT(" OUT") : TEXT(""), P.X / RD_M, P.Y / RD_M, R->Vel.Size2D(), R->Health01() * 100.f,
							WarAI ? Modes[FMath::Clamp(int32(WarAI->Mode), 0, 7)] : TEXT("-"), AI ? *AI->Tactic : TEXT("-"), *Goal,
							Tg ? *Tg->RobotName : TEXT("none"), Tg ? FVector::Dist2D(P, Tg->GetActorLocation()) / RD_M : 0.f, AI && AI->HasCurrentVisual() ? 1 : 0,
							R->Input.bFireL || R->Input.bFireR || R->Input.bFireS ? 1 : 0, R->bSafe ? 1 : 0, R->Weapons.Num(), R->Reach(),
							M->War && M->War->EconomyIndex(R) != INDEX_NONE ? M->War->Economy(M->War->EconomyIndex(R)).Credits : 0.f);
					}
				}
				// player mode: a picture while the player's incoming-fire arcs are up (RobotIncomingHUD.cpp)
				if (bPlayer && ArcShots < 3 && Now - ArcShotAt > 2.)
					if (const APlayerController* PC = W->GetFirstPlayerController())
						if (const ARobotPawn* Me = Cast<ARobotPawn>(PC->GetPawn()); Me && !Me->IsOut() && Me->IncomingAt > T0 && Now - Me->IncomingAt < 0.4)
						{
							ArcShotAt = Now; ++ArcShots;
							const FVector D = Me->IncomingOrigin - Me->GetActorLocation();
							UE_LOG(LogTemp, Display, TEXT("BOT_MATCH_ARC map=%d t=%.1f traced=%d from=%s bearing_deg=%.0f camera_yaw_deg=%.0f"), Cases[Index].Map, T, Me->bIncomingTraced ? 1 : 0,
								Me->IncomingFrom.IsValid() ? *Me->IncomingFrom->RobotName : TEXT("?"), FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)), PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraRotation().Yaw : 0.f);
							if (!FParse::Param(FCommandLine::Get(), TEXT("nullrhi")))
							{
								const FString Dir = FPaths::ProjectSavedDir() / TEXT("BotMatch");
								IFileManager::Get().MakeDirectory(*Dir, true);
								FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("arc-map-%d-%d.png"), Cases[Index].Map, ArcShots), true, false);
							}
						}
				// a rendered run keeps one picture of each match, taken once the sides have met (or after a while)
				if (!bPictured && !FParse::Param(FCommandLine::Get(), TEXT("nullrhi")) && (T > 45.f || (FirstDamage >= 0.f && T > FirstDamage + 6.f)))
				{
					bPictured = true;
					const FString Dir = FPaths::ProjectSavedDir() / TEXT("BotMatch");
					IFileManager::Get().MakeDirectory(*Dir, true);
					FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("map-%d-size-%d.png"), Cases[Index].Map, Cases[Index].Size), false, false);
				}
			}
			if (M->State == ERobotMatchState::Over)
			{
				if (T0 >= 0.) TrackLives(T); // the deciding kill ends the fight in the same frame: count it here
				const int32 Won = M->WinningTeam >= 0 ? M->WinningTeam : M->Winner ? M->Winner->Team : INDEX_NONE;
				Finish(Won == 0 ? TEXT("blue") : Won == 1 ? TEXT("red") : TEXT("draw"), T);
			}
			else if (M->State == ERobotMatchState::Menu) Finish(TEXT("aborted"), T);
			else if (T > Limit) Finish(TEXT("timeout"), T);
		}
	};
	TSharedPtr<FBotMatchRun> BotRun;

	void StartBotMatches(UWorld* W, const FString& Line, bool bQuit)
	{
		if (!W || !W->GetAuthGameMode<ARobotDuelGameMode>()) return;
		if (BotRun.IsValid() && BotRun->World.IsValid()) BotRun->World->GetTimerManager().ClearTimer(BotRun->Timer);
		TSharedRef<FBotMatchRun> Run = MakeShared<FBotMatchRun>();
		Run->World = W;
		FString Maps = TEXT("0"), Sizes = TEXT("3"), Rule, Skill, PresetArg, KitArg[2];
		int32 Seed = 1, Repeat = 1;
		// -ExecCmds splits on commas, so lists are written with +: map=0+2+5
		FParse::Value(*Line, TEXT("map="), Maps, false); FParse::Value(*Line, TEXT("size="), Sizes, false);
		Maps.ReplaceInline(TEXT("+"), TEXT(",")); Sizes.ReplaceInline(TEXT("+"), TEXT(","));
		if (FParse::Value(*Line, TEXT("rule="), Rule)) Run->bSector = !Rule.StartsWith(TEXT("elim"));
		if (FParse::Value(*Line, TEXT("skill="), Skill)) Run->Blue = Run->Red = Skill;
		FParse::Value(*Line, TEXT("blue="), Run->Blue);
		FParse::Value(*Line, TEXT("time="), Run->Limit); FParse::Value(*Line, TEXT("speed="), Run->Speed); FParse::Value(*Line, TEXT("seed="), Seed);
		Run->Speed = FMath::Clamp(Run->Speed, 0.25f, 8.f);
		FParse::Value(*Line, TEXT("repeat="), Repeat);
		if (FParse::Value(*Line, TEXT("preset="), PresetArg)) Run->Preset = PresetArg == TEXT("menu") ? -2 : PresetArg.IsNumeric() ? FCString::Atoi(*PresetArg) : -1;
		// test duels: none of these names holds another argument's name ("blue=", "preset=")
		const FRobotDuelData& D = URobotDuelDataSubsystem::D(W);
		Run->bTest |= FParse::Value(*Line, TEXT("layout="), Run->Layout);
		Run->bTest |= FParse::Value(*Line, TEXT("bluekit="), KitArg[0]);
		Run->bTest |= FParse::Value(*Line, TEXT("redkit="), KitArg[1]);
		for (int32 Team = 0; Team < 2; ++Team)
		{
			Run->Kit[Team] = FRobotArenaLayout::KitIndex(D, KitArg[Team]);
			if (!KitArg[Team].IsEmpty() && Run->Kit[Team] == INDEX_NONE) UE_LOG(LogTemp, Warning, TEXT("BOT_MATCH no kit robot '%s' (DATA.kitPresets ids or numbers); using a random one"), *KitArg[Team]);
		}
		// cover=0|1|2|3: rd.AI.Cover for the run (fighting from cover in arena duels: off, both, blue only, red only)
		FString CoverArg;
		if (FParse::Value(*Line, TEXT("cover="), CoverArg))
			if (IConsoleVariable* CoverVar = IConsoleManager::Get().FindConsoleVariable(TEXT("rd.AI.Cover"))) CoverVar->Set(FCString::Atoi(*CoverArg), ECVF_SetByConsole);
		// kneel=0|1|2|3: rd.AI.Kneel for the run (kneeling behind low cover: off, both, blue only, red only)
		FString KneelArg;
		if (FParse::Value(*Line, TEXT("kneel="), KneelArg))
			if (IConsoleVariable* KneelVar = IConsoleManager::Get().FindConsoleVariable(TEXT("rd.AI.Kneel"))) KneelVar->Set(FCString::Atoi(*KneelArg), ECVF_SetByConsole);
		if (Run->bTest && !FRobotArenaLayout::Has(D, Run->Layout)) { UE_LOG(LogTemp, Warning, TEXT("BOT_MATCH no arena layout '%s'; using classic"), *Run->Layout); Run->Layout.Reset(); }
		Run->bQuit = bQuit;
		Run->bTrace = Line.Contains(TEXT("trace"));
		Run->bPlayer = Line.Contains(TEXT("player"));
		if (Maps == TEXT("all")) Maps = TEXT("0,1,2,3,4,5,6,7");
		TArray<FString> MapList, SizeList;
		Maps.ParseIntoArray(MapList, TEXT(","));
		Sizes.ParseIntoArray(SizeList, TEXT(","));
		for (int32 Pass = 0; Pass < FMath::Clamp(Repeat, 1, 100); ++Pass) for (const FString& Map : MapList) for (const FString& Size : SizeList)
		{
			FBotMatchCase Case; Case.Map = FMath::Clamp(FCString::Atoi(*Map), 0, 7); Case.Size = FCString::Atoi(*Size);
			Run->Cases.Add(Case);
		}
		FMath::RandInit(Seed); FMath::SRandInit(Seed);
		BotRun = Run;
		W->GetTimerManager().SetTimer(Run->Timer, [Run] { Run->Step(); }, .2f, true);
	}
}

// Called every frame by the packaged-build checks (RobotDiagnostics.cpp). True: -RDBotMatch= was given, and this run belongs to it.
bool RobotBotMatchPackageRun(UWorld* World)
{
	static int32 Asked = -1; static FString Spec; static bool bStarted = false; static double At = 0.;
	if (Asked < 0) Asked = FParse::Value(FCommandLine::Get(), TEXT("RDBotMatch="), Spec, false) ? 1 : 0;
	if (Asked != 1) return false;
	if (!bStarted && World)
	{
		const double Now = FPlatformTime::Seconds();
		if (At == 0.) At = Now;
		if (Now - At > 1. && World->GetAuthGameMode<ARobotDuelGameMode>())
		{
			bStarted = true;
			Spec.ReplaceInline(TEXT(","), TEXT(" "));
			StartBotMatches(World, Spec, true);
		}
	}
	return true;
}

#if !UE_BUILD_SHIPPING
namespace
{
	FAutoConsoleCommandWithWorldAndArgs BotMatch(TEXT("rd.BotMatch"), TEXT("Unattended AI vs AI matches with behaviour counters. [map=0+2|all] [size=1+3+5] [rule=sector|elim] [skill=..] [blue=..] [time=240] [speed=4] [seed=1] [repeat=1] [preset=same|menu|N] [layout=proving] [bluekit=<kit id|N>] [redkit=<kit id|N>] [cover=0|1|2|3] [kneel=0|1|2|3] [quit]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W) { StartBotMatches(W, FString::Join(Args, TEXT(" ")), Args.Contains(TEXT("quit"))); }));
}
#endif
