// Unattended AI vs AI matches for looking at what the bots do, not only who wins:
//   rd.BotMatch [map=0+2+5|all] [size=1+3+5] [rule=sector|elim] [skill=normal] [blue=normal] [time=240] [speed=4] [seed=1] [quit]
// One line per match: time to the first sighting and the first damage, time spent pushing against something,
// the plans each side used, the result. Maps: 0 arena, 1 salvage yard, 2 Sunshine City, 3 village, 4 Frostpeak,
// 5 Cinderwake, 6 Coral Cove, 7 Mars.
#include "RobotDuelGameMode.h"
#include "RobotAIController.h"
#include "RobotCombat.h"
#include "RobotPawn.h"
#include "RobotPerception.h"
#include "RobotTeamBrain.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Parse.h"
#include "TimerManager.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FBotMatchCase { int32 Map = 0, Size = 1; };
	struct FBotMatchRun
	{
		TWeakObjectPtr<UWorld> World; FTimerHandle Timer;
		TArray<FBotMatchCase> Cases; int32 Index = -1, Waited = 0, Done = 0;
		bool bQuit = false, bSector = true, bPending = true;
		float Limit = 240.f, Speed = 4.f;
		FString Blue = TEXT("normal"), Red = TEXT("normal");
		double T0 = -1., Last = 0.;
		float FirstSight = -1.f, FirstDamage = -1.f, Stuck = 0.f;
		TMap<FString, float> StuckBy;
		float PlanTime[2][int32(ERobotTeamPlan::Count)] = {};

		ARobotDuelGameMode* G() const { return World.IsValid() ? World->GetAuthGameMode<ARobotDuelGameMode>() : nullptr; }

		void Next()
		{
			bPending = false;
			ARobotDuelGameMode* M = G();
			if (!M) return;
			if (++Index >= Cases.Num())
			{
				World->GetTimerManager().ClearTimer(Timer);
				UE_LOG(LogTemp, Display, TEXT("BOT_MATCH_COMPLETE matches=%d"), Done);
				if (bQuit) { FTimerHandle Exit; World->GetTimerManager().SetTimer(Exit, [] { FPlatformMisc::RequestExit(false); }, .35f, false); }
				return;
			}
			const FBotMatchCase& Case = Cases[Index];
			M->EnterMenu();
			M->SetMode(Case.Size >= 5 ? ERobotMatchMode::Team5v5Watch : Case.Size >= 3 ? ERobotMatchMode::Team3v3Watch : ERobotMatchMode::Watch);
			M->SetMapChoice(Case.Map);
			M->BattleRule = bSector ? ERobotBattleRule::SectorControl : ERobotBattleRule::Elimination;
			M->Difficulty = Red; M->BlueDifficulty = Blue;
			M->StartMatch();
			M->Countdown = 0.f;
			T0 = -1.; Waited = 0; FirstSight = FirstDamage = -1.f; Stuck = 0.f; StuckBy.Reset();
			FMemory::Memzero(PlanTime);
		}

		void Finish(const FString& Result, float T)
		{
			ARobotDuelGameMode* M = G();
			const FBotMatchCase& Case = Cases[Index];
			int32 Kills[2] = { 0, 0 };
			for (ARobotPawn* R : M->Robots) if (R && R->Team >= 0 && R->Team < 2) Kills[R->Team] += R->Tally.Kills;
			float Worst = 0.f; FString WorstName;
			for (const TPair<FString, float>& S : StuckBy) if (S.Value > Worst) { Worst = S.Value; WorstName = S.Key; }
			FString Plans[2];
			for (int32 Team = 0; Team < 2; ++Team)
				for (int32 P = 0; P < int32(ERobotTeamPlan::Count); ++P)
					if (PlanTime[Team][P] > 0.5f) Plans[Team] += FString::Printf(TEXT("%s%s:%.0f"), Plans[Team].IsEmpty() ? TEXT("") : TEXT(","), FRobotTeamBrain::PlanName(ERobotTeamPlan(P)), PlanTime[Team][P]);
			UE_LOG(LogTemp, Display, TEXT("BOT_MATCH map=%d name=\"%s\" size=%d rule=%s skill=%s/%s result=%s duration_s=%.0f first_sight_s=%.1f first_damage_s=%.1f stuck_s=%.1f worst_stuck_s=%.1f worst=\"%s\" kills=%d/%d alive=%d/%d plans_blue=[%s] plans_red=[%s]"),
				Case.Map, *M->MapName(Case.Map), Case.Size, Case.Map == 0 ? TEXT("duel") : bSector ? TEXT("sector") : TEXT("elim"), *Blue, *Red, *Result, T, FirstSight, FirstDamage, Stuck, Worst, *WorstName,
				Kills[0], Kills[1], M->AliveOnTeam(0), M->AliveOnTeam(1), *Plans[0], *Plans[1]);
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
			}
			if (M->State == ERobotMatchState::Over)
			{
				const int32 Won = M->WinningTeam >= 0 ? M->WinningTeam : M->Winner ? M->Winner->Team : INDEX_NONE;
				Finish(Won == 0 ? TEXT("blue") : Won == 1 ? TEXT("red") : TEXT("draw"), T);
			}
			else if (M->State == ERobotMatchState::Menu) Finish(TEXT("aborted"), T);
			else if (T > Limit) Finish(TEXT("timeout"), T);
		}
	};
	TSharedPtr<FBotMatchRun> BotRun;

	void RunBotMatch(const TArray<FString>& Args, UWorld* W)
	{
		if (!W || !W->GetAuthGameMode<ARobotDuelGameMode>()) return;
		if (BotRun.IsValid() && BotRun->World.IsValid()) BotRun->World->GetTimerManager().ClearTimer(BotRun->Timer);
		auto Run = MakeShared<FBotMatchRun>();
		Run->World = W;
		const FString Line = FString::Join(Args, TEXT(" "));
		FString Maps = TEXT("0"), Sizes = TEXT("3"), Rule, Skill;
		int32 Seed = 1;
		// -ExecCmds splits on commas, so lists may be written with + as well: map=0+2+5
		FParse::Value(*Line, TEXT("map="), Maps, false); FParse::Value(*Line, TEXT("size="), Sizes, false);
		Maps.ReplaceInline(TEXT("+"), TEXT(",")); Sizes.ReplaceInline(TEXT("+"), TEXT(","));
		if (FParse::Value(*Line, TEXT("rule="), Rule)) Run->bSector = !Rule.StartsWith(TEXT("elim"));
		if (FParse::Value(*Line, TEXT("skill="), Skill)) Run->Blue = Run->Red = Skill;
		FParse::Value(*Line, TEXT("blue="), Run->Blue);
		FParse::Value(*Line, TEXT("time="), Run->Limit); FParse::Value(*Line, TEXT("speed="), Run->Speed); FParse::Value(*Line, TEXT("seed="), Seed);
		Run->Speed = FMath::Clamp(Run->Speed, 0.25f, 8.f);
		Run->bQuit = Args.Contains(TEXT("quit"));
		if (Maps == TEXT("all")) Maps = TEXT("0,1,2,3,4,5,6,7");
		TArray<FString> MapList, SizeList;
		Maps.ParseIntoArray(MapList, TEXT(","));
		Sizes.ParseIntoArray(SizeList, TEXT(","));
		for (const FString& Map : MapList) for (const FString& Size : SizeList)
		{
			FBotMatchCase Case; Case.Map = FMath::Clamp(FCString::Atoi(*Map), 0, ARobotDuelGameMode::MapChoices - 1); Case.Size = FCString::Atoi(*Size);
			Run->Cases.Add(Case);
		}
		FMath::RandInit(Seed); FMath::SRandInit(Seed);
		BotRun = Run;
		W->GetTimerManager().SetTimer(Run->Timer, [Run] { Run->Step(); }, .2f, true);
	}
	FAutoConsoleCommandWithWorldAndArgs BotMatch(TEXT("rd.BotMatch"), TEXT("Unattended AI vs AI matches with behaviour counters. [map=0+2|all] [size=1+3+5] [rule=sector|elim] [skill=..] [blue=..] [time=240] [speed=4] [seed=1] [quit]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunBotMatch));
}
#endif
