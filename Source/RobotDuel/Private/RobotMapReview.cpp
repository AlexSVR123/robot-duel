// Repeatable native views for reviewing map art at gameplay and overview scales.
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "RobotArena.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

#if !UE_BUILD_SHIPPING
namespace
{
	struct FMapReview
	{
		TWeakObjectPtr<UWorld> World; FTimerHandle Timer;
		FString Directory; bool bVillage=false,bCapture=false,bQuit=false,bPhysics=false;
		int32 View=0; float ReadyAt=0.f; bool bNextView=false;
		void Physics()
		{
			auto* A=ARobotArena::Find(World.Get());int32 Passed=0,Failed=0;
			auto Check=[&](bool Good,const TCHAR* Label){Good?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("ENVIRONMENT_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Label);};
			TArray<UStaticMeshComponent*> Components;if(A)A->GetComponents(Components);UStaticMeshComponent* Panel=nullptr;
			for(auto* C:Components)if(auto* Trees=Cast<UInstancedStaticMeshComponent>(C))if(Trees->GetStaticMesh() && Trees->GetStaticMesh()->GetName().StartsWith(TEXT("SM_Oak")) && Trees->GetCollisionEnabled()!=ECollisionEnabled::NoCollision && Trees->GetInstanceCount()>0)
			{
				FTransform T;Trees->GetInstanceTransform(0,T,true);FHitResult Hit;FCollisionQueryParams Q(SCENE_QUERY_STAT(EnvironmentTrees),true);
				Check(Trees->LineTraceComponent(Hit,T.TransformPosition(FVector(-70,0,150)),T.TransformPosition(FVector(70,0,150)),Q),TEXT("complex ballistic traces still hit the tree trunk"));
				Check(!Trees->LineTraceComponent(Hit,T.TransformPosition(FVector(-350,0,600)),T.TransformPosition(FVector(350,0,600)),Q),TEXT("leaf cards never become invisible armour against complex bullet traces"));
				break;
			}
			for(auto* C:Components)if(C && C->GetStaticMesh() && C->GetStaticMesh()->GetName()==TEXT("SM_WallWindow"))
			{
				const FVector At=C->GetComponentTransform().TransformPosition(FVector(0,12,0)),N=C->GetForwardVector();FHitResult Hit;FCollisionQueryParams Q(SCENE_QUERY_STAT(EnvironmentGlassSelection),false);
				if(World->LineTraceSingleByChannel(Hit,At+N*28.f,At-N*28.f,ECC_Visibility,Q) && Hit.GetComponent() && Hit.GetComponent()->ComponentHasTag(TEXT("VillageWindowGlass"))){Panel=C;break;}
			}
			Check(Panel!=nullptr,TEXT("village uses the authored window aperture mesh"));
			if(Panel)
			{
				const FTransform T=Panel->GetComponentTransform();const FVector Normal=Panel->GetForwardVector();
				const FVector Opening=T.TransformPosition(FVector(0,12,0)),Pier=T.TransformPosition(FVector(0,40,0));
				FCollisionQueryParams Q(SCENE_QUERY_STAT(EnvironmentApertures),false);FHitResult Hit;
				auto Trace=[&](const FVector& At,bool Complex){Q.bTraceComplex=Complex;return World->LineTraceSingleByChannel(Hit,At+Normal*28.f,At-Normal*28.f,ECC_Visibility,Q);};
				const bool GlassHit=Trace(Opening,false);UPrimitiveComponent* Pane=GlassHit?Hit.GetComponent():nullptr;
				Check(Pane && Pane->ComponentHasTag(TEXT("VillageWindowGlass")),TEXT("intact glazing stops a native collision trace at the opening"));
				if(Pane && Pane!=Panel)A->HitStructure(Pane,1000.f,Hit.ImpactPoint,-Normal);
				const bool StillBlocked=Trace(Opening,false);
				if(StillBlocked)UE_LOG(LogTemp,Warning,TEXT("ENVIRONMENT_TEST opening obstruction after pane break: %s"),*GetNameSafe(Hit.GetComponent()));
				Check(!StillBlocked,TEXT("breaking glazing opens its real simple-collision aperture"));
				Check(!Trace(Opening,true),TEXT("complex bullet traces also pass through the broken window"));
				Check(Trace(Pier,false) && Hit.GetComponent()==Panel,TEXT("solid masonry beside the opening still blocks shots"));
				UStaticMeshComponent* Roof=nullptr;float Best=MAX_flt;
				for(auto* C:Components)if(C && C->ComponentHasTag(TEXT("Roof"))){const float D=C->Bounds.GetBox().ComputeSquaredDistanceToPoint(Opening);if(D<Best){Best=D;Roof=C;}}
				Check(Roof!=nullptr,TEXT("the rebuilt house retains a destructible roof"));
				if(Roof){A->BlastStructures(Roof->GetComponentLocation(),1.f,100000.f);Check(!Roof->IsVisible() && Roof->GetCollisionEnabled()==ECollisionEnabled::NoCollision,TEXT("native blast damage collapses the roof and removes its collision"));}
				A->ResetProps();Check(Trace(Opening,false),TEXT("match reset restores glazing and collision"));
				Check(!Roof || Roof->IsVisible(),TEXT("match reset restores the collapsed roof"));
			}
			UE_LOG(LogTemp,Display,TEXT("ENVIRONMENT_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);
			World->GetTimerManager().ClearTimer(Timer);
			if(bQuit){FTimerHandle Exit;World->GetTimerManager().SetTimer(Exit,[]{FPlatformMisc::RequestExit(false);},.3f,false);}
		}
		void Camera()
		{
			auto* G=World->GetAuthGameMode<ARobotDuelGameMode>();auto* C=G->FreeInspectionCamera();if(!C)return;
			FVector Eye,Target;
			if(View==0){Eye=FVector(-8500,-10000,7800);Target=FVector(0,0,300);}
			else if(bVillage && View==1){Eye=FVector(-700,1800,650);Target=FVector(-2700,-1600,320);}
			else if(bVillage){Eye=FVector(6500,-4500,650);Target=FVector(4200,-2900,350);}
			else if(View==1){Eye=FVector(-500,-3500,650);Target=FVector(-1700,1200,650);}
			else{Eye=FVector(-3700,-2000,650);Target=FVector(-4300,-5200,600);}
			C->SetActorLocationAndRotation(Eye,(Target-Eye).Rotation());C->GetCameraComponent()->SetFieldOfView(View==0?65.f:70.f);
			C->GetCameraComponent()->PostProcessSettings.bOverride_MotionBlurAmount=true;C->GetCameraComponent()->PostProcessSettings.MotionBlurAmount=0.f;
			ReadyAt=World->GetTimeSeconds()+3.f;
		}
		void Step()
		{
			if(!World.IsValid() || World->GetTimeSeconds()<ReadyAt)return;
			if(bPhysics){Physics();return;}
			if(bNextView){bNextView=false;++View;Camera();return;}
#if WITH_EDITOR
			if(GShaderCompilingManager && GShaderCompilingManager->IsCompiling())return;
#endif
			if(bCapture)FScreenshotRequest::RequestScreenshot(Directory/FString::Printf(TEXT("%02d-%s.png"),View,View==0?TEXT("overview"):View==1?TEXT("street"):TEXT("courtyard")),false,false);
			UE_LOG(LogTemp,Display,TEXT("MAP_REVIEW map=%s view=%d"),bVillage?TEXT("village"):TEXT("city"),View);
			// Screenshot requests render at the end of the frame: keep this camera
			// through that frame before advancing to the next pose.
			if(View<2){bNextView=true;ReadyAt=World->GetTimeSeconds()+.15f;return;}
			World->GetTimerManager().ClearTimer(Timer);
			if(bQuit){FTimerHandle Exit;World->GetTimerManager().SetTimer(Exit,[]{FPlatformMisc::RequestExit(false);},.5f,false);}
		}
	};
	TSharedPtr<FMapReview> Review;
	void ReviewMap(const TArray<FString>& Args,UWorld* W)
	{
		auto* G=W?W->GetAuthGameMode<ARobotDuelGameMode>():nullptr;if(!G)return;
		G->EnterMenu();G->SetMode(ERobotMatchMode::Watch);G->SetMapChoice(Args.Contains(TEXT("village"))?3:2);
		G->State=ERobotMatchState::Fight;G->SetSimulationSpeed(1.f);URobotCombatSubsystem::Get(W)->bFighting=false;
		for(ARobotPawn* R:G->Robots)
		{
			if(!R)continue;R->bSafe=true;R->SetActorTickEnabled(false);R->SetActorHiddenInGame(true);
			if(auto* M=URobotModuleComponent::Of(R)){M->SetComponentTickEnabled(false);for(ARobotDrone* D:M->Drones)if(IsValid(D))D->Destroy();M->Drones.Reset();}
		}
		G->SetWatchCam(ERobotWatchCam::Free);
		if(auto* PC=W->GetFirstPlayerController())if(PC->GetHUD())PC->GetHUD()->bShowHUD=false;
		auto R=MakeShared<FMapReview>();R->World=W;R->bVillage=Args.Contains(TEXT("village"));R->bCapture=Args.Contains(TEXT("capture"));R->bQuit=Args.Contains(TEXT("quit"));R->bPhysics=Args.Contains(TEXT("physics"));
		R->Directory=FPaths::ProjectSavedDir()/TEXT("MapReview")/(R->bVillage?TEXT("village"):TEXT("city"));IFileManager::Get().MakeDirectory(*R->Directory,true);
		Review=R;R->Camera();W->GetTimerManager().SetTimer(R->Timer,[R]{R->Step();},.05f,true);
	}
	FAutoConsoleCommandWithWorldAndArgs MapReview(TEXT("rd.MapReview"),TEXT("Native map art review: village|city [capture] [quit]. Three fixed camera poses."),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ReviewMap));
}
#endif
