#include "RobotWeaponReticles.h"
#include "RobotWeaponAim.h"
#include "RobotDuelGameMode.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FReticleReview
	{
		TWeakObjectPtr<UWorld> World;int32 Phase=0,Pass=0,Fail=0;double At=0;bool Capture=false,Quit=false;FRobotWeapon* Left=nullptr;FRobotWeapon* Right=nullptr;
		ARobotDuelGameMode* G()const{return World->GetAuthGameMode<ARobotDuelGameMode>();}
		ARobotPawn* R()const{return G()->Robots[0];}
		void Check(bool B,const TCHAR* S){B?++Pass:++Fail;UE_LOG(LogTemp,Display,TEXT("RETICLE_TEST %s: %s"),B?TEXT("PASS"):TEXT("FAIL"),S);}
		void Shot(const TCHAR* Name){if(Capture)FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("ReticleReview")/(FString(Name)+TEXT(".png")),false,false);}
		bool Tick()
		{
			if(!World.IsValid())return false;if(FPlatformTime::Seconds()<At)return true;At=FPlatformTime::Seconds()+2;
			if(Phase==0)
			{
				G()->EnterMenu();G()->SetMapChoice(0);G()->SetMode(ERobotMatchMode::VsAI);
				FRobotLoadout Lo;Lo.Weapons.Add(TEXT("armL"),TEXT("mg"));Lo.Weapons.Add(TEXT("armR"),TEXT("laser"));G()->bUseCustomLoadouts=true;G()->PlayerLoadout=G()->EnemyLoadout=Lo;
				G()->StartMatch();G()->FinishPerks();G()->State=ERobotMatchState::Fight;G()->MatchTime=10;G()->SetActorTickEnabled(false);
				for(ARobotPawn* P:G()->Robots){P->SetActorTickEnabled(false);if(auto* C=P->GetController())if(!C->IsPlayerController())C->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(P))M->SetComponentTickEnabled(false);}
				R()->Place(FVector2D(-1800,0),0);G()->Robots[1]->Place(FVector2D(1800,0),PI);
				for(auto& W:R()->Weapons){if(W.Group=='L')Left=&W;if(W.Group=='R')Right=&W;}
				if(!Left || !Right){Check(false,TEXT("both hand weapons exist"));return End();}
				R()->bSafe=false;R()->bOverheated=false;R()->JamT=0;Left->Cd=Right->Cd=0;Left->LocalHeat=Right->LocalHeat=0;Left->RecoveryLeft=Right->RecoveryLeft=0;
				Check(RobotWeaponReticles::Readiness(*R(),Left).Fraction==1,TEXT("ready weapon is fully bright"));
				Left->Cd=.5f/Left->Fit.Def.FireRate;Check(FMath::IsNearlyEqual(RobotWeaponReticles::Readiness(*R(),Left).Fraction,.5f,.001f),TEXT("shot-cycle progress is half filled at half reload"));Left->Cd=0;
				Right->RecoveryLeft=Right->ThermalProfile().Recovery*.5f;Check(FMath::IsNearlyEqual(RobotWeaponReticles::Readiness(*R(),Right).Fraction,.5f,.001f),TEXT("energy pulse cooldown contributes to readiness"));Right->RecoveryLeft=0;
				Right->bThermalLocked=true;Right->LocalHeat=Right->ThermalProfile().Capacity-Right->ThermalProfile().PulseHeat*.5f;Check(FMath::IsNearlyEqual(RobotWeaponReticles::Readiness(*R(),Right).Fraction,.5f,.001f),TEXT("overheated weapon fills toward enough headroom for one pulse"));Right->bThermalLocked=false;Right->LocalHeat=0;
				R()->Parts.FindChecked(Right->PartKey).bDestroyed=true;Check(RobotWeaponReticles::Readiness(*R(),Right).Broken,TEXT("destroyed weapon gets a red disabled marker"));R()->Parts.FindChecked(Right->PartKey).bDestroyed=false;
				R()->Parts.FindChecked(TEXT("armR")).bDestroyed=true;Check(RobotWeaponReticles::Readiness(*R(),Right).Broken,TEXT("broken arm disables only its own half of the composite reticle"));R()->Parts.FindChecked(TEXT("armR")).bDestroyed=false;
				Check(RobotWeaponReticles::Readiness(*R(),nullptr).Empty && !RobotWeaponReticles::Readiness(*R(),nullptr).Broken,TEXT("empty hand is distinct from a broken weapon"));
				R()->bSafe=true;Check(RobotWeaponReticles::Readiness(*R(),Left).Fraction==0,TEXT("safe-zone weapons are not falsely shown as ready to fire"));R()->bSafe=false;
				auto* PC=Cast<ARobotPlayerController>(World->GetFirstPlayerController());PC->SetActorTickEnabled(false);PC->bInspectionControlsVisible=false;PC->AimPoint=G()->Robots[1]->TorsoPos();PC->AimLabel=TEXT("Core");
				R()->Input.bHasAim=true;R()->Input.Aim=PC->AimPoint;URobotCombatSubsystem::Get(World.Get())->bFighting=true;
				for(int32 I=0;I<100;++I)R()->Tick(1.f/120.f);
				URobotCombatSubsystem::Get(World.Get())->bFighting=false;
				G()->SetWatchCam(ERobotWatchCam::Free);auto* Cam=G()->FreeInspectionCamera();const FVector From=R()->TorsoPos()+FVector(-850,280,220);Cam->SetActorLocationAndRotation(From,(PC->AimPoint-From).Rotation());Cam->GetCameraComponent()->SetFieldOfView(55);PC->SetViewTarget(Cam);
				Left->Cd=.65f/Left->Fit.Def.FireRate;Right->RecoveryLeft=Right->ThermalProfile().Recovery*.3f;
				Phase=1;return true;
			}
			if(Phase==1){Shot(TEXT("01-independent-progress"));Phase=2;return true;}
			if(Phase==2){Left->Cd=0;Right->RecoveryLeft=0;Phase=3;return true;}
			if(Phase==3){Shot(TEXT("02-ready"));Phase=4;return true;}
			if(Phase==4){Right->bThermalLocked=true;Right->LocalHeat=Right->ThermalProfile().Capacity-Right->ThermalProfile().PulseHeat*.3f;Phase=5;return true;}
			if(Phase==5){Shot(TEXT("03-cooling"));Phase=6;return true;}
			if(Phase==6){Right->bThermalLocked=false;R()->Parts.FindChecked(TEXT("armR")).bDestroyed=true;Phase=7;return true;}
			if(Phase==7){Shot(TEXT("04-broken-right"));Phase=8;return true;}
			if(Phase==8)
			{
				R()->Parts.FindChecked(TEXT("armR")).bDestroyed=false;
				auto* PC=Cast<ARobotPlayerController>(World->GetFirstPlayerController());PC->AimPoint=R()->TorsoPos()+FVector(4000,0,2200);PC->AimLabel.Reset();R()->Input.Aim=PC->AimPoint;
				auto* Combat=URobotCombatSubsystem::Get(World.Get());Combat->bFighting=true;for(int32 I=0;I<240;++I)R()->Tick(1.f/120.f);Combat->bFighting=false;
				Check(RobotWeaponAim::Solve(*R(),*Right,PC->AimPoint).Limited,TEXT("elevated camera target has an aim-limit cue for the right-hand laser"));
				Phase=9;return true;
			}
			if(Phase==9){Shot(TEXT("05-aim-limit"));Phase=10;return true;}
			return End();
		}
		bool End(){UE_LOG(LogTemp,Display,TEXT("RETICLE_TEST_COMPLETE passed=%d failed=%d"),Pass,Fail);if(Quit)FPlatformMisc::RequestExit(false);return false;}
	};
	void Run(const TArray<FString>& A,UWorld* W)
	{auto T=MakeShared<FReticleReview>();T->World=W;T->Capture=A.Contains(TEXT("capture"));T->Quit=A.Contains(TEXT("quit"));T->At=FPlatformTime::Seconds()+1;IFileManager::Get().MakeDirectory(*(FPaths::ProjectSavedDir()/TEXT("ReticleReview")),true);FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float){return T->Tick();}));}
	FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.ReticleReview"),TEXT("Dual hand aim/readiness, cooldown and disabled weapon checks. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
