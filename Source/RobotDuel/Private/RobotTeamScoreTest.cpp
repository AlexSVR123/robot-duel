#include "RobotTeamTable.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "RobotWar.h"
#include "RobotWarAI.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING
namespace
{
	void Run(const TArray<FString>& Args,UWorld* W)
	{
		if(!W)return;int32 Passed=0,Failed=0;auto Check=[&](bool Ok,const TCHAR* Name){Ok?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("TEAM_SCORE_TEST %s: %s"),Ok?TEXT("PASS"):TEXT("FAIL"),Name);};
		auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();G->EnterMenu();G->SetMode(ERobotMatchMode::Team3v3Watch);G->SetMapChoice(3);G->WarRounds=20;G->BattleRule=ERobotBattleRule::Elimination;G->StartMatch();G->Countdown=0;G->Tick(.016f);G->SetActorTickEnabled(false);G->War->SetActorTickEnabled(false);G->War->T=10;
		for(ARobotPawn* R:G->Robots){R->SetActorTickEnabled(false);if(auto* C=R->GetController())C->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R))M->SetComponentTickEnabled(false);R->bSafe=false;}
		auto* Combat=URobotCombatSubsystem::Get(W);auto* A=G->Robots[0].Get();auto* B=G->Robots[2].Get();auto* E=G->Robots[1].Get();FArmorResult Result;
		Combat->DamagePart(E,TEXT("torso"),30.f,100000.f,-1.f,A,nullptr,false,Result);
		Check(A->Tally.Dmg>0 && FRobotTeamTable::Rows(G,0)[0].Robot==A,TEXT("real hostile damage updates the team damage leader"));
		const float Before=A->Tally.Dmg;Combat->DamagePart(B,TEXT("torso"),10000.f,100000.f,-1.f,A,nullptr,false,Result);
		Check(A->Tally.Dmg==Before && A->Tally.Kills==0 && B->Tally.Deaths==0,TEXT("friendly hits create no score damage, kills or deaths"));
		Combat->DamagePart(E,TEXT("torso"),100000.f,100000.f,-1.f,B,nullptr,false,Result);
		Check(B->Tally.Kills==1 && A->Tally.Kills==0 && E->Tally.Deaths==1,TEXT("the actual final attacker receives a kill and the victim one death"));
		Combat->DestroyRobot(E,A);Check(E->Tally.Deaths==1 && A->Tally.Kills==0 && B->Tally.Kills==1,TEXT("repeated destruction cannot duplicate kill/death credit"));
		auto* PilotVictim=G->Robots[3].Get();Combat->HurtPilot(PilotVictim,10000.f,A);Combat->DestroyRobot(PilotVictim,B);
		Check(PilotVictim->Tally.Deaths==1 && A->Tally.Kills==1 && B->Tally.Kills==1,TEXT("pilot knockout followed by core breakup is a single credited elimination"));
		auto* Self=G->Robots[4].Get();Combat->DestroyRobot(Self,Self);Check(Self->Tally.Deaths==1 && Self->Tally.Kills==0,TEXT("self-destruction counts a death without awarding a self-kill"));
		auto* Env=G->Robots[5].Get();Combat->DestroyRobot(Env,nullptr);Check(Env->Tally.Deaths==1 && A->Tally.Kills==1 && B->Tally.Kills==1,TEXT("environmental destruction does not invent a personal killer"));
		const auto Saved=A->Tally;G->War->Sides[0].Credits=10000;A->bSafe=true;const auto Buy=G->War->Buy(0,FWarItem::Gun(TEXT("armR"),TEXT("mg")));A=G->Robots[0];
		Check(Buy.bOk && A->Tally.Dmg==Saved.Dmg && A->Tally.Kills==Saved.Kills && A->Tally.Deaths==Saved.Deaths,TEXT("real weapon refit preserves the robot's match score"));
		G->War->SwapRobot(1,true);E=G->Robots[1];Check(!E->IsOut() && E->Tally.Deaths==1,TEXT("respawn restores a living robot while retaining its death total"));
		for(ARobotPawn* R:G->Robots)if(R->Team==0){R->Tally.Dmg=500;R->Tally.Kills=3;R->Tally.Deaths=1;}
		A->Tally.Kills=2;B->Tally.Deaths=4;auto Rows=FRobotTeamTable::Rows(G,0);
		Check(Rows.Num()==3 && Rows[0].Slot==4 && Rows[1].Slot==2 && Rows[2].Slot==0,TEXT("equal damage ranks by more kills then fewer deaths"));
		A->Tally.Dmg=600;Check(FRobotTeamTable::Rows(G,0)[0].Robot==A,TEXT("damage takes precedence over the kill/death tiebreakers"));
		for(ARobotPawn* R:G->Robots)if(R->Team==0){R->Tally.Dmg=500;R->Tally.Kills=3;R->Tally.Deaths=1;}
		Rows=FRobotTeamTable::Rows(G,0);Check(Rows[0].Slot==0 && Rows[1].Slot==2 && Rows[2].Slot==4 && Rows[2].Rank==3,TEXT("exact ties keep a stable starting order and contiguous team ranks"));
		G->StartMatch();bool Fresh=true,AI=true;for(ARobotPawn* R:G->Robots){Fresh&=R->Tally.Dmg==0 && R->Tally.Kills==0 && R->Tally.Deaths==0;AI&=Cast<ARobotWarAI>(R->GetController())!=nullptr;}
		Check(Fresh,TEXT("a new match resets every personal score"));Check(AI && G->Robots.Num()==6 && !W->GetFirstPlayerController()->GetPawn() && G->War->bWatch,TEXT("Village spectator 3v3 starts six independent war AI and no player pawn"));
		G->War->BeginWarPerk();bool Perks=true;for(int32 I=0;I<G->Robots.Num();++I)Perks&=G->War->Economy(I).Perks.Num()==1;
		Check(Perks && !G->Perk.bOpen,TEXT("all six war AI choose persistent perks without waiting for human input"));
		for(int32 Map=0;Map<4;++Map)
		{
			G->EnterMenu();G->SetMapChoice(Map);G->SetMode(ERobotMatchMode::Team3v3Watch);G->StartMatch();int32 Pilots=0;for(ARobotPawn* R:G->Robots)Pilots+=R->GetController() && !R->IsPlayerControlled();
			Check(Pilots==6 && G->AliveOnTeam(0)==3 && G->AliveOnTeam(1)==3 && !W->GetFirstPlayerController()->GetPawn() && !G->Perk.bOpen && (Map==0?!G->War:G->War && G->War->bWatch),*FString::Printf(TEXT("map %d starts full AI 3v3 with the correct arena/war rules"),Map));
		}
		UE_LOG(LogTemp,Display,TEXT("TEAM_SCORE_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);if(Args.Contains(TEXT("quit")))FPlatformMisc::RequestExit(false);
	}
	FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.TeamScoreTest"),TEXT("Actual damage, final-attacker K/D, duplicate defeat, refit/respawn score persistence, rank ties and six-AI war perks. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
