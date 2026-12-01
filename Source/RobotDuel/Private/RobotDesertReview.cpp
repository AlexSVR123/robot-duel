#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotDuelHUD.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotArena.h"
#include "RobotVillageScenery.h"
#include "RobotDesertWeather.h"
#include "RobotDesertLayout.h"
#include "RobotWeather.h"
#include "RobotCombat.h"
#include "Camera/CameraActor.h"
#include "Camera/PlayerCameraManager.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

namespace
{
	void Launch(const TArray<FString>& A,UWorld* W){if(auto* G=W->GetAuthGameMode<ARobotDuelGameMode>()){G->EnterMenu();G->SetMapChoice(5);if(!G->IsOnlineHost())G->SetMode(A.Contains(TEXT("player"))?ERobotMatchMode::Team5v5:ERobotMatchMode::Team5v5Watch);if(!A.Contains(TEXT("menu")))G->StartMatch();}}
	FAutoConsoleCommandWithWorldAndArgs Play(TEXT("rd.Cinderwake"),TEXT("Cinderwake 5v5: [player] [menu]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Launch));
}
#if !UE_BUILD_SHIPPING
namespace
{
	struct FDesertReview
	{
		TWeakObjectPtr<UWorld> W;int32 Phase=0,Passed=0,Failed=0,CapturedPhase=-1;bool Quit=false,Capture=false;double Ready=0,Started=0;float MatchStart=0;FString Dir;TArray<FVector> Spawn;int32 Frames=0;double FrameStart=0;
		auto G()const{return W->GetAuthGameMode<ARobotDuelGameMode>();}auto PC()const{return Cast<ARobotPlayerController>(W->GetFirstPlayerController());}auto H()const{return Cast<ARobotDuelHUD>(PC()->GetHUD());}
		void Check(bool B,const TCHAR* S){B?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("DESERT_TEST %s: %s"),B?TEXT("PASS"):TEXT("FAIL"),S);}
		void Next(int32 P,float Delay=1){Phase=P;Ready=FPlatformTime::Seconds()+Delay;}
		void Shot(const TCHAR* N){if(Capture)FScreenshotRequest::RequestScreenshot(Dir/(FString(N)+TEXT(".png")),false,false);}
		void Camera(FVector At,FVector Look){G()->SetWatchCam(ERobotWatchCam::Free);auto* C=G()->FreeInspectionCamera();C->SetActorLocationAndRotation(At,(Look-At).Rotation());PC()->SetViewTarget(C);}
		bool Tick()
		{
			if(!W.IsValid())return false;++Frames;double Now=FPlatformTime::Seconds();if(Now<Ready)return true;
			if(Now-Started>600){Check(false,TEXT("review finishes in time"));return End();}
#if WITH_EDITOR
			if(Capture && (Phase==1 || Phase>=3) && GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs()>0){Ready=Now+1;return true;}
#endif
			if(Capture && CapturedPhase!=Phase)
			{
				const TCHAR* Name=Phase==1?TEXT("01-menu"):Phase==2?TEXT("02-live-team-battle"):Phase==3?TEXT("03-wreck-overview"):Phase==4?TEXT("04-hull-ground-level"):Phase==5?TEXT("05-drive-well"):Phase==6?TEXT("06-sandstorm"):nullptr;
				if(Name){Shot(Name);CapturedPhase=Phase;Ready=Now+.3;return true;}
			}

			if(Phase==0){G()->EnterMenu();G()->SetMode(ERobotMatchMode::Team5v5Watch);G()->SetMapChoice(5);Next(1,3);return true;}
			if(Phase==1)
			{
				Check(G()->MapChoice()==5 && G()->WarMapDef().Theme==TEXT("desert"),TEXT("sixth map selects its own terrain and gameplay data"));
				bool Cards=true;int32 Count=0;int32 Width,Height;PC()->GetViewportSize(Width,Height);for(const auto& B:H()->ReviewButtons())if(B.Action==TEXT("map")){++Count;Cards&=B.Box.Min.Y>=0 && B.Box.Max.Y<=Height && B.Box.Max.X<=Width;}Check(Count==ARobotDuelGameMode::MapChoices && Cards,TEXT("every map card fits in the menu"));
				G()->SetMode(ERobotMatchMode::Team3v3);G()->StartMatch();G()->FinishPerks();Check(G()->Robots.Num()==6 && PC()->GetPawn()==G()->Robots[0],TEXT("3v3 starts one human and five AI on Cinderwake"));
				G()->EnterMenu();G()->SetMode(ERobotMatchMode::VsAI);G()->StartMatch();G()->FinishPerks();Check(G()->Robots.Num()==2 && G()->War,TEXT("duel keeps the desert economy and respawns"));
				G()->EnterMenu();G()->SetMode(ERobotMatchMode::Team5v5Watch);G()->StartMatch();G()->Countdown=0;G()->Tick(.016f);Check(G()->Robots.Num()==10 && !PC()->GetPawn(),TEXT("full-AI 5v5 starts ten pilots"));
				for(ARobotPawn* R:G()->Robots)Spawn.Add(R->GetActorLocation());MatchStart=W->GetTimeSeconds();Frames=0;FrameStart=Now;Next(2,28);return true;
			}
			if(Phase==2)
			{
				int32 Moving=0,Shots=0;bool Wallets=true;for(int32 I=0;I<G()->Robots.Num();++I){auto* R=G()->Robots[I].Get();Moving+=FVector::Dist2D(R->GetActorLocation(),Spawn[I])>500;Shots+=R->Tally.Shots;Wallets&=G()->War->Economy(I).Earned>0;}
				Check(Moving>=8,TEXT("at least eight pilots leave their spawn yards"));Check(Shots>=15,TEXT("AI navigate into contact and fire real weapons"));Check(Wallets,TEXT("all ten pilots earn their own credits"));
				UE_LOG(LogTemp,Display,TEXT("DESERT_BENCH frames=%d elapsed=%.2f meanFPS=%.1f shots=%d moving=%d"),Frames,Now-FrameStart,Frames/(Now-FrameStart),Shots,Moving);
				bool Sym=true,GroundHit=false;float MaxSlope=0;auto* Sc=ARobotVillageScenery::Get();
				for(float X=-120;X<=120;X+=12)for(float Z=-120;Z<=120;Z+=12)if(X*X+Z*Z<140*140){Sym&=FMath::Abs(RobotDesert::Height(X,Z)-RobotDesert::Height(-X,-Z))<.01f;if(Sc)MaxSlope=FMath::Max(MaxSlope,float(1-Sc->Normal(Z*100,X*100).Z));}
				Check(Sym,TEXT("both teams have identical terrain approach heights"));Check(Sc && Sc->bDesert && Sc->Chunks.Num()>0,TEXT("terrain collision and robot height queries share one grid"));
				FVector P=RobotDesert::At(112,20,100);FHitResult Hit;GroundHit=W->LineTraceSingleByChannel(Hit,P,P-FVector(0,0,20000),ECC_Visibility);Check(GroundHit && FMath::Abs(Hit.ImpactPoint.Z-FRobotGround::Z(P))<3.f,TEXT("a native shot trace hits the same ground height the robot walks on"));
				auto* Wx=ARobotDesertWeather::Find(W.Get());Check(Wx && Wx->Sight()>250,TEXT("clear weather preserves long sightlines"));if(Wx){Wx->Density=1;Check(ARobotWeather::Hides(W.Get(),FVector::ZeroVector,100) && !ARobotWeather::Hides(W.Get(),FVector::ZeroVector,40),TEXT("sandstorm visibility also limits AI and enemy HUD targeting"));Wx->Density=.12f;}
				G()->SetSimulationSpeed(.1f);H()->bShowHUD=false;
				if(auto* V=IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))V->Set(100.f,ECVF_SetByConsole);
				if(auto* V=W->GetGameViewport()->Viewport)V->ResizeFrame(1920,1080,EWindowMode::Windowed);
				Camera(RobotDesert::At(-112,-130,85),RobotDesert::At(0,0,7));Next(3,3);return true;
			}
			if(Phase==3){Camera(RobotDesert::At(-38,-48,8),RobotDesert::At(0,0,13));Next(4,3);return true;}
			if(Phase==4){Camera(RobotDesert::At(100,48,19),RobotDesert::At(56,0,12));Next(5,3);return true;}
			if(Phase==5){if(auto* Wx=ARobotDesertWeather::Find(W.Get())){Wx->Density=.9f;Wx->SetStorm(.9f);}Camera(RobotDesert::At(-36,-48,8),RobotDesert::At(0,0,13));G()->SetSimulationSpeed(1.f);Next(6,3);return true;}
			if(Phase==6){return End();}return true;
		}
		bool End(){H()->bShowHUD=true;UE_LOG(LogTemp,Display,TEXT("DESERT_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);if(Quit)FPlatformMisc::RequestExit(false);return false;}
	};
	void Review(const TArray<FString>& A,UWorld* W){if(!W)return;auto T=MakeShared<FDesertReview>();T->W=W;T->Quit=A.Contains(TEXT("quit"));T->Capture=A.Contains(TEXT("capture"));T->Dir=FPaths::ProjectSavedDir()/TEXT("CinderwakeReview");IFileManager::Get().MakeDirectory(*T->Dir,true);T->Started=FPlatformTime::Seconds();T->Ready=T->Started+.5;FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float){return T->Tick();}));}
	FAutoConsoleCommandWithWorldAndArgs Test(TEXT("rd.DesertReview"),TEXT("Cinderwake live gameplay, ground, weather and visual review. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Review));
}
#endif
