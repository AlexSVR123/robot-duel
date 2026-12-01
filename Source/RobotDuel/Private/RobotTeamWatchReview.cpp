#include "RobotTeamTable.h"
#include "RobotDuelHUD.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotWarAI.h"
#include "RobotAIController.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "Camera/CameraActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FTeamWatchReview
	{
		TWeakObjectPtr<UWorld> World;int32 Phase=0,Passed=0,Failed=0,Captured=-1;bool Quit=false,Capture=false,BigTeams=false,Winter=false,LayoutOnly=false;
		double Ready=0,Started=0,PauseTime=0;float TextBefore=1;FString Dir;TArray<FVector> Positions;FIntPoint OriginalSize;FVector CameraPosition;
		ARobotDuelGameMode* G()const{return World->GetAuthGameMode<ARobotDuelGameMode>();}
		ARobotPlayerController* PC()const{return Cast<ARobotPlayerController>(World->GetFirstPlayerController());}
		ARobotDuelHUD* H()const{return Cast<ARobotDuelHUD>(PC()->GetHUD());}
		void Check(bool Ok,const TCHAR* Name){Ok?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("TEAM_WATCH_TEST %s: %s"),Ok?TEXT("PASS"):TEXT("FAIL"),Name);}
		void Next(int32 P,double Delay=.35){Phase=P;Ready=FPlatformTime::Seconds()+Delay;}
		int32 AICount()const{int32 N=0;for(ARobotPawn* R:G()->Robots)N+=R->GetController() && !R->IsPlayerControlled();return N;}
		void CheckRows(bool ExpectWide)
		{
			const auto& Regions=H()->ReviewTeamRegions();bool Match=true,Inside=true,Separated=true,Layout=true;int32 Width=0,Height=0;PC()->GetViewportSize(Width,Height);
			for(int32 I=0;I<Regions.Num();++I)
			{
				const auto& A=Regions[I];const auto& R=*A.Row.Robot;Match&=A.Row.Damage==R.Tally.Dmg && A.Row.Kills==R.Tally.Kills && A.Row.Deaths==R.Tally.Deaths;
				Inside&=A.Box.Min.X>=0 && A.Box.Min.Y>=0 && A.Box.Max.X<=Width && A.Box.Max.Y<=Height;Layout&=A.Wide==ExpectWide;
				for(int32 J=I+1;J<Regions.Num();++J){const auto& B=Regions[J];Separated&=A.Box.Max.X<=B.Box.Min.X+.01 || B.Box.Max.X<=A.Box.Min.X+.01 || A.Box.Max.Y<=B.Box.Min.Y+.01 || B.Box.Max.Y<=A.Box.Min.Y+.01;}
			}
			Check(Regions.Num()==G()->Robots.Num() && Match,TEXT("all six displayed rows use the robots' actual damage and K/D totals"));
			Check(Inside && Separated,TEXT("team rows remain within the viewport without overlapping each other"));
			Check(Layout,ExpectWide?TEXT("large viewport uses aligned rank/name/K-D/damage/HP columns"):TEXT("small viewport uses readable two-line team rows"));
		}
		bool Tick()
		{
			if(!World.IsValid())return false;const double Now=FPlatformTime::Seconds();if(Now<Ready)return true;
			if(Now-Started>60){Check(false,TEXT("review completes within its real-time limit"));return End();}
			if(Capture && Captured!=Phase)
			{
				const TCHAR* Name=Phase==1?TEXT("01-ai-team-menu"):Phase==2?TEXT("02-live-six-ai"):Phase==3?TEXT("03-compact-scoreboard"):Phase==4?TEXT("04-score-hover"):Phase==5?TEXT("05-wide-scoreboard"):Phase==6?TEXT("06-paused-free-camera"):nullptr;
				if(Name){FScreenshotRequest::RequestScreenshot(Dir/(FString(Name)+TEXT(".png")),false,false);Captured=Phase;Ready=Now+.15;return true;}
			}
			if(Phase==0)
			{
				G()->EnterMenu();G()->SetMode(BigTeams?ERobotMatchMode::Team5v5Watch:ERobotMatchMode::Team3v3Watch);G()->SetMapChoice(Winter?4:3);TextBefore=H()->HudTextScale;H()->HudTextScale=1.2f;PC()->GetViewportSize(OriginalSize.X,OriginalSize.Y);Next(1,1.);return true;
			}
			if(Phase==1)
			{
				bool Watch=false,Human=false;for(const auto& B:H()->ReviewButtons())if(B.Action==TEXT("mode")){Watch|=B.Arg==int32(ERobotMatchMode::Team3v3Watch);Human|=B.Arg==int32(ERobotMatchMode::Team3v3);}
				Check(Watch && Human,TEXT("3v3 menu exposes separate player and full-AI spectator options"));G()->StartMatch();G()->Countdown=0;G()->Tick(.016f);
				Check(G()->IsWatchMode() && G()->IsTeamBattle() && AICount()==G()->TeamSize()*2 && !PC()->GetPawn() && !G()->Perk.bOpen,TEXT("full-AI 3v3 starts six AI pilots without a player or human perk prompt"));
				for(ARobotPawn* R:G()->Robots)Positions.Add(R->GetActorLocation());Next(2,LayoutOnly?1.:16.);return true;
			}
			if(Phase==2)
			{
				int32 Shots=0,Firing=0,Moving=0;bool Wallets=true;for(int32 I=0;I<G()->Robots.Num();++I){const auto* R=G()->Robots[I].Get();Shots+=R->Tally.Shots;Firing+=R->Tally.Shots>0;Moving+=FVector::Dist2D(R->GetActorLocation(),Positions[I])>100.f;Wallets&=G()->War->Economy(I).Earned>0;}
				Check(AICount()==G()->TeamSize()*2 && !PC()->GetPawn(),TEXT("all six live robots keep their own AI controller"));if(!LayoutOnly)Check(Shots>=10 && Firing>=3 && Moving>=4,TEXT("at least three AI fire real weapons and four maneuver during the live Village match"));if(!LayoutOnly)Check(Wallets,TEXT("all six AI retain independent earning economies"));
				G()->SetActorTickEnabled(false);G()->War->SetActorTickEnabled(false);for(ARobotPawn* R:G()->Robots){R->SetActorTickEnabled(false);R->bSafe=true;if(auto* C=R->GetController())C->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R))M->SetComponentTickEnabled(false);}
				// Controlled layout fixture; live gameplay is captured separately above.
				int32 I=0;for(ARobotPawn* R:G()->Robots){R->Tally.Dmg=(I+1)*425.f;R->Tally.Kills=I%3;R->Tally.Deaths=(I+1)%2;++I;}URobotCombatSubsystem::Get(World.Get())->LogLines.Reset();Next(3);return true;
			}
			if(Phase==3){CheckRows(true);if(!H()->ReviewTeamRegions().IsEmpty())H()->ReviewMouse=H()->ReviewTeamRegions()[0].Box.GetCenter();Next(4);return true;}
			if(Phase==4)
			{
				Check(H()->ReviewTooltip().Contains(TEXT("team rank #1")) && H()->ReviewTooltip().Contains(TEXT("Damage dealt:")) && H()->ReviewTooltip().Contains(TEXT("Kills:")) && H()->ReviewTooltip().Contains(TEXT("Deaths:")),TEXT("hover reveals exact totals and the team ranking rule"));H()->ReviewMouse.Reset();
				if(auto* Viewport=World->GetGameViewport()->Viewport)Viewport->ResizeFrame(1920,1080,EWindowMode::Windowed);Next(5,1.);return true;
			}
			if(Phase==5)
			{
				CheckRows(true);G()->ToggleSimulationPause();G()->SetWatchCam(ERobotWatchCam::Free);PauseTime=World->GetTimeSeconds();CameraPosition=G()->FreeInspectionCamera()->GetActorLocation()+FVector(0,0,250);G()->FreeInspectionCamera()->SetActorLocation(CameraPosition);Next(6,1.);return true;
			}
			if(Phase==6)
			{
				Check(G()->IsOnlineHost()?(!G()->IsSimulationPaused() && World->GetTimeSeconds()>PauseTime):(G()->IsSimulationPaused() && World->GetTimeSeconds()==PauseTime),G()->IsOnlineHost()?TEXT("online spectator keeps the authoritative match clock unpaused"):TEXT("spectator pause freezes the actual match clock"));Check(PC()->GetViewTarget()==G()->FreeInspectionCamera() && PC()->PlayerCameraManager->GetCameraLocation().Equals(CameraPosition,2.f),TEXT("free inspection camera remains usable during six-AI inspection"));
				Check(H()->ReviewPinnedRobots().Num()==G()->AliveOnTeam(0)+G()->AliveOnTeam(1),TEXT("spectator pins cover every living robot on both teams"));G()->ToggleSimulationPause();
				G()->EnterMenu();G()->SetMode(ERobotMatchMode::Team3v3);G()->StartMatch();Check(AICount()==5 && PC()->GetPawn()==G()->Robots[0],TEXT("switching back to player 3v3 restores one human and five AI"));return End();
			}
			return true;
		}
		bool End()
		{
			H()->HudTextScale=TextBefore;H()->ReviewMouse.Reset();if(auto* Viewport=World->GetGameViewport()->Viewport)Viewport->ResizeFrame(OriginalSize.X,OriginalSize.Y,EWindowMode::Windowed);
			UE_LOG(LogTemp,Display,TEXT("TEAM_WATCH_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);if(Quit)FPlatformMisc::RequestExit(false);return false;
		}
	};
	void Run(const TArray<FString>& Args,UWorld* W){if(!W)return;auto T=MakeShared<FTeamWatchReview>();T->World=W;T->Quit=Args.Contains(TEXT("quit"));T->Capture=Args.Contains(TEXT("capture"));T->BigTeams=Args.Contains(TEXT("5v5"));T->Winter=Args.Contains(TEXT("winter"));T->LayoutOnly=Args.Contains(TEXT("layout"));T->Dir=FPaths::ProjectSavedDir()/TEXT("TeamWatchReview");IFileManager::Get().MakeDirectory(*T->Dir,true);T->Started=FPlatformTime::Seconds();T->Ready=T->Started+.2;FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float){return T->Tick();}));}
	FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.TeamWatchReview"),TEXT("Live six-AI Village game, visible ranking/hover, compact/wide layout, pause/free camera, player-mode return. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
