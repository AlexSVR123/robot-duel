// Integration coverage for real team spawning, possession, native damage events,
// retargeting and match lifecycle. This never assigns robot HP to simulate deaths.
#include "RobotDuelGameMode.h"
#include "RobotPlayerController.h"
#include "RobotAIController.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "RobotArena.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FTeamBattleCheck
	{
		TWeakObjectPtr<UWorld> World;FTimerHandle Timer;
		int32 Phase=0,Passed=0,Failed=0;float ReadyAt=0,Started=0;
		bool bQuit=false,bCapture=false,bLive=false;FString Directory;TArray<FString> Lines;TArray<FVector> InitialPositions;
		ARobotDuelGameMode* G()const{return World->GetAuthGameMode<ARobotDuelGameMode>();}
		void Check(bool Good,const TCHAR* Name){Good?++Passed:++Failed;Lines.Add(FString::Printf(TEXT("%s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Name));UE_LOG(LogTemp,Display,TEXT("TEAM_BATTLE_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Name);}
		void Capture(const TCHAR* Name){if(bCapture)FScreenshotRequest::RequestScreenshot(Directory/(FString(Name)+TEXT(".png")),true,false);}
		void Quiet()
		{
			for(ARobotPawn* R:G()->Robots)if(R)
			{
				R->SetActorTickEnabled(false);R->Input=FRobotInput();
				if(auto* AI=Cast<ARobotAIController>(R->GetController()))AI->SetActorTickEnabled(false);
				if(auto* M=URobotModuleComponent::Of(R)){M->SetComponentTickEnabled(false);for(ARobotDrone* D:M->Drones)if(IsValid(D))D->Destroy();M->Drones.Reset();}
			}
		}
		int32 AICount()const{int32 N=0;for(ARobotPawn* R:G()->Robots)if(R && Cast<ARobotAIController>(R->GetController()))++N;return N;}
		void Fight(){G()->FinishPerks();G()->Countdown=0.f;G()->Tick(.016f);}
		void Kill(ARobotPawn* Target,ARobotPawn* Source)
		{
			FArmorResult Result;const FVector At=Target->TorsoPos();
			URobotCombatSubsystem::Get(World.Get())->DamagePart(Target,TEXT("torso"),Target->Torso().MaxHp*100.f,100000.f,-1.f,Source,&At,false,Result);
		}
		void End()
		{
			World->GetTimerManager().ClearTimer(Timer);
			Lines.Add(FString::Printf(TEXT("passed=%d failed=%d"),Passed,Failed));FFileHelper::SaveStringToFile(FString::Join(Lines,TEXT("\n"))+TEXT("\n"),*(Directory/TEXT("checks.txt")));
			UE_LOG(LogTemp,Display,TEXT("TEAM_BATTLE_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);
			if(bQuit){FTimerHandle Exit;World->GetTimerManager().SetTimer(Exit,[]{FPlatformMisc::RequestExit(false);},.35f,false);}
		}
		void Step()
		{
			if(!World.IsValid() || !G())return;auto* Mode=G();const float Now=World->GetTimeSeconds();if(Now<ReadyAt)return;
			if(Now-Started>40.f){Check(false,TEXT("team checks finish within the simulation timeout"));End();return;}
			auto* PC=World->GetFirstPlayerController();auto* Combat=URobotCombatSubsystem::Get(World.Get());
			if(Phase==10)
			{
				Check(Mode->Robots.Num()==6 && AICount()==5,TEXT("live team match retains five independent AI pilots"));
				int32 Firing=0,Shots=0,Moving=0;bool EnemiesOnly=true;
				for(int I=0;I<Mode->Robots.Num();++I)if(auto* R=Mode->Robots[I].Get())if(auto* AI=Cast<ARobotAIController>(R->GetController()))
				{
					Shots+=R->Tally.Shots;if(R->Tally.Shots>0)++Firing;if(FVector::Dist2D(R->GetActorLocation(),InitialPositions[I])>100.f)++Moving;
					if(!R->IsOut() && Mode->State==ERobotMatchState::Fight){AI->Tick(.01f);EnemiesOnly&=AI->Target.IsValid() && AI->Target->Team!=R->Team && !AI->Target->IsOut();}
				}
				Check(Shots>=10 && Firing>=3,TEXT("at least three AI pilots fire real weapons during live simulation"));
				if(Firing<3)for(ARobotPawn* R:Mode->Robots)if(R)if(auto* AI=Cast<ARobotAIController>(R->GetController()))if(auto* Target=AI->Target.Get())
				{
					UE_LOG(LogTemp,Display,TEXT("TEAM_LIVE_DIAG robot=%s pos=%s target=%s distance=%.1f safe=%d/%d yaw=%.2f/%.2f"),*R->RobotName,*R->GetActorLocation().ToString(),*Target->RobotName,FVector::Dist(R->GetActorLocation(),Target->GetActorLocation())/100.f,R->bSafe,Target->bSafe,R->HullYaw,R->TorsoYaw);
					for(const auto& Gun:R->Weapons)if(Gun.Muzzle)
					{
						FVector Aim;FName Zone;const bool Solved=AI->GetWeaponAim(Gun,Aim,Zone,false),Ready=AI->GetWeaponAim(Gun,Aim,Zone,true);FHitResult Hit;
						const FVector O=Gun.Muzzle->GetComponentLocation(),Ray=Target->TorsoPos()-O;Combat->FirstHit(O,Ray.GetSafeNormal(),Ray.Size()/100.f,R,Hit);
						UE_LOG(LogTemp,Display,TEXT("TEAM_LIVE_GUN id=%s range=%.1f solved=%d ready=%d obstruction=%s/%s"),*Gun.Fit.Id,Gun.Fit.Def.Range,Solved,Ready,*GetNameSafe(Hit.GetActor()),*GetNameSafe(Hit.GetComponent()));
					}
				}
				Check(Moving>=2,TEXT("AI wingmen maneuver independently in the arena"));
				Check(EnemiesOnly,TEXT("all surviving live AI maintain hostile living targets"));
				UE_LOG(LogTemp,Display,TEXT("TEAM_BATTLE_LIVE shots=%d firing_ai=%d moving_ai=%d blue=%d red=%d"),Shots,Firing,Moving,Mode->AliveOnTeam(0),Mode->AliveOnTeam(1));
				Capture(TEXT("01-live-team"));Phase=11;ReadyAt=Now+.2f;return;
			}
			if(Phase==11){Mode->EnterMenu();Mode->SetMode(ERobotMatchMode::Team3v3);End();return;}
			if(Phase==0)
			{
				Mode->StartMatch();
				Check(Mode->Robots.Num()==6 && Mode->AliveOnTeam(0)==3 && Mode->AliveOnTeam(1)==3,TEXT("exactly three living robots spawn on each team"));
				if(Mode->Robots.Num()!=6){End();return;}
				Check(PC && PC->GetPawn()==Mode->Robots[0] && AICount()==5,TEXT("player controls exactly one robot; the other five have AI controllers"));
				Check(Mode->Perk.bOpen && Mode->Robots[0]->PerkIds.IsEmpty(),TEXT("the human receives the perk choice instead of an automatic AI perk"));
				bool AIPerks=true,CountdownQuiet=true;
				for(ARobotPawn* R:Mode->Robots)if(auto* AI=Cast<ARobotAIController>(R->GetController())){AIPerks&=R->PerkIds.Num()==1;AI->Tick(.1f);CountdownQuiet&=!R->Input.bFireL && R->Input.Throttle==0.f;}
				Check(AIPerks && CountdownQuiet && !Combat->bFighting,TEXT("five AI select perks and remain still during the countdown"));
				bool Space=true,Inside=true;
				for(int I=0;I<6;++I)
				{
					const auto* R=Mode->Robots[I].Get();Inside&=R->GetActorLocation().Size2D()+R->Body->GetScaledBoxExtent().GetAbsMax()<3400.f;
					for(int J=I+1;J<6;++J)Space&=FVector::Dist2D(R->GetActorLocation(),Mode->Robots[J]->GetActorLocation())>800.f;
				}
				Check(Space && Inside,TEXT("six starting hulls have separate lanes and clearance inside the arena"));
				Fight();Check(Mode->State==ERobotMatchState::Fight && Combat->bFighting,TEXT("the normal perk/countdown transition starts the team fight"));
				Quiet();const float Before=Mode->Robots[2]->Torso().Hp;
				Combat->ApplyPartDamage(Mode->Robots[2],TEXT("torso"),20.f,Mode->Robots[0]);
				Check(Mode->Robots[2]->Torso().Hp==Before,TEXT("friendly team damage remains disabled"));
				Capture(TEXT("02-team-lineup"));ReadyAt=Now+.2f;Phase=1;return;
			}
			if(Phase==1)
			{
				auto* AllyAI=Cast<ARobotAIController>(Mode->Robots[2]->GetController());AllyAI->Target=Mode->Robots[1].Get();
				Kill(Mode->Robots[1],Mode->Robots[0]);
				Check(Mode->AliveOnTeam(1)==2 && Mode->State==ERobotMatchState::Fight,TEXT("the first enemy elimination does not finish the match"));
				AllyAI->RefreshTeamTarget();Check(AllyAI->Target.IsValid() && !AllyAI->Target->IsOut() && AllyAI->Target->Team==1,TEXT("AI replaces a destroyed target with a living enemy, never an ally"));
				Check(Mode->Robots[0]->Enemy.IsValid() && !Mode->Robots[0]->Enemy->IsOut(),TEXT("player homing and module fallback also move to a surviving enemy"));
				Kill(Mode->Robots[0],Mode->Robots[3]);
				Check(Mode->State==ERobotMatchState::Fight && Mode->AliveOnTeam(0)==2,TEXT("player elimination leaves both allied AI fighting"));
				Check(Mode->IsPlayerSpectating() && !PC->GetPawn() && Mode->ViewedRobot() && Mode->ViewedRobot()->Team==0 && !Mode->ViewedRobot()->IsOut(),TEXT("the eliminated player spectates a living teammate without possessing it"));
				Check(PC->GetViewTarget()!=Mode->Robots[0],TEXT("inspection camera leaves the player's wreck"));
				Kill(Mode->Robots[2],Mode->Robots[3]);Check(Mode->State==ERobotMatchState::Fight && Mode->ViewedRobot()==Mode->Robots[4],TEXT("spectator automatically follows the remaining teammate when the viewed wingman is out"));
				Kill(Mode->Robots[3],Mode->Robots[4]);Check(Mode->State==ERobotMatchState::Fight && Mode->AliveOnTeam(1)==1,TEXT("one surviving enemy keeps the team match active"));
				Kill(Mode->Robots[5],Mode->Robots[4]);
				Check(Mode->State==ERobotMatchState::Over && Mode->WinningTeam==0 && Mode->Winner && Mode->Winner->Team==0,TEXT("the surviving blue team wins even when its human robot is out"));
				Check(!Combat->bFighting && Mode->Reward>0,TEXT("team victory stops combat and grants the player's team result"));
				Capture(TEXT("03-team-victory"));ReadyAt=Now+.2f;Phase=2;return;
			}
			if(Phase==2)
			{
				Mode->StartMatch();Check(Mode->Robots.Num()==6 && AICount()==5 && Mode->AliveOnTeam(0)==3 && PC->GetPawn()==Mode->Robots[0] && Mode->WinningTeam==INDEX_NONE,TEXT("rematch creates fresh teams, resets victory and restores human possession"));
				Fight();Quiet();Kill(Mode->Robots[2],Mode->Robots[1]);Kill(Mode->Robots[4],Mode->Robots[1]);
				Check(Mode->State==ERobotMatchState::Fight,TEXT("surviving human keeps blue team alive after both wingmen are out"));
				Kill(Mode->Robots[0],Mode->Robots[1]);Check(Mode->State==ERobotMatchState::Over && Mode->WinningTeam==1,TEXT("red victory is declared only after all three blue robots are out"));
				Mode->SetMode(ERobotMatchMode::VsAI);Mode->StartMatch();Fight();Quiet();
				Check(Mode->Robots.Num()==2 && AICount()==1 && PC->GetPawn()==Mode->Robots[0],TEXT("the existing human-versus-AI duel still spawns two pilots correctly"));
				Kill(Mode->Robots[1],Mode->Robots[0]);Check(Mode->State==ERobotMatchState::Over && Mode->Winner==Mode->Robots[0],TEXT("legacy duel still ends on its single enemy elimination"));
				Mode->SetMode(ERobotMatchMode::Watch);Mode->StartMatch();Quiet();Check(Mode->Robots.Num()==2 && AICount()==2 && !PC->GetPawn() && !Mode->Perk.bOpen,TEXT("AI-versus-AI mode retains two AI and an unpossessed spectator"));
				Mode->EnterMenu();Mode->SetMode(ERobotMatchMode::Team3v3);Mode->SetMapChoice(1);
				Check(Mode->MapChoice()==1 && !Mode->War && Mode->Robots.Num()==2,TEXT("3v3 menu accepts another map and cleans up prior combatants"));
				Capture(TEXT("04-team-menu"));End();return;
			}
		}
	};
	TSharedPtr<FTeamBattleCheck> TeamCheck;
	void RunTeamCheck(const TArray<FString>& Args,UWorld* W)
	{
		if(!W)return;auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();if(!G)return;
		G->EnterMenu();G->SetMode(Args.Contains(TEXT("ai"))?ERobotMatchMode::Team3v3Watch:ERobotMatchMode::Team3v3);
		const int32 Map=Args.Contains(TEXT("village"))?3:Args.Contains(TEXT("city"))?2:Args.Contains(TEXT("yard"))?1:0;G->SetMapChoice(Map);
		if(Args.Contains(TEXT("menu")))return;
		auto T=MakeShared<FTeamBattleCheck>();T->World=W;T->Started=W->GetTimeSeconds();T->ReadyAt=T->Started+.5f;T->bQuit=Args.Contains(TEXT("quit"));T->bCapture=Args.Contains(TEXT("capture"));T->bLive=Args.Contains(TEXT("live"));
		T->Directory=FPaths::ProjectSavedDir()/(T->bLive?(Map>0?FString::Printf(TEXT("TeamBattle/live-map-%d"),Map):FString(TEXT("TeamBattle/live"))):FString(TEXT("TeamBattle/functional")));IFileManager::Get().MakeDirectory(*T->Directory,true);
		if(T->bLive){G->StartMatch();T->Fight();for(ARobotPawn* R:G->Robots)T->InitialPositions.Add(R->GetActorLocation());T->ReadyAt=T->Started+(Map>0?16.f:6.f);T->Phase=10;}else T->Capture(TEXT("01-team-menu"));
		TeamCheck=T;W->GetTimerManager().SetTimer(T->Timer,[T]{T->Step();},.05f,true);
	}
	FAutoConsoleCommandWithWorldAndArgs TeamTest(TEXT("rd.TeamBattleTest"),TEXT("Native 3v3 spawning, human possession, retargeting, elimination and legacy-mode checks. [capture] [quit]; [menu] only selects the mode."),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunTeamCheck));
}
#endif
