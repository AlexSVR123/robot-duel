#include "RobotFx.h"
#include "RobotArt.h"
#include "RobotDiagnostics.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotProjectile.h"
#include "RobotModules.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Materials/Material.h"
#include "MaterialShared.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FFireReview
	{
		TWeakObjectPtr<UWorld> W;FTimerHandle Timer;bool Capture=false,Quit=false;int32 Phase=0,Pass=0,Fail=0;double Ready=0.;FString Dir;
		void Check(bool Good,const TCHAR* Label){Good?++Pass:++Fail;UE_LOG(LogTemp,Display,TEXT("FIRE_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Label);}
		void Prop(const FVector& At,const FVector& Size,const FLinearColor& Color)
		{
			auto* A=W->SpawnActor<AActor>();auto* C=NewObject<UStaticMeshComponent>(A);A->SetRootComponent(C);A->AddInstanceComponent(C);C->SetStaticMesh(FRobotShapes::Cube());C->SetMaterial(0,FRobotArt::Surface(A,FRobotSurface(Color,.15f,.88f).Detail(TEXT("Grain"),4.f,.4f)));C->SetCollisionEnabled(ECollisionEnabled::NoCollision);C->RegisterComponent();C->SetWorldLocation(At);C->SetWorldScale3D(Size);
		}
		void Start()
		{
			auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();G->EnterMenu();G->SetMode(ERobotMatchMode::Watch);G->SetMapChoice(0);G->StartMatch();G->FinishPerks();G->Countdown=0.f;G->Tick(.016f);G->SetActorTickEnabled(false);
			for(ARobotPawn* R:G->Robots){R->SetActorTickEnabled(false);R->SetActorHiddenInGame(true);R->Place(FVector2D(-5000,R->Team?5000:-5000),0.f);if(auto* C=R->GetController())C->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R))M->SetComponentTickEnabled(false);}
			auto* H=ARobotFxHost::Get(W.Get());H->SetActorTickEnabled(false);H->Clear();FMath::RandInit(15235);
			for(int32 I=0;I<24;++I)FRobotFx::Fire(W.Get(),FVector(0,0,150),1.f);
			int32 Flames=0,Smoke=0,Embers=0;bool Cards=true,NoSpheres=true;
			for(const auto& P:H->ReviewParticles()){if(P.Look==ERobotFxLook::Flame){++Flames;Cards&=P.Shape==ERobotFxShape::Plane && P.Comp->GetMaterial(0)==FRobotArt::FlameMaterial() && P.FlameAxis.Z>.7f;}if(P.Look==ERobotFxLook::Smoke)++Smoke;if(P.Look==ERobotFxLook::Glow)++Embers;NoSpheres&=P.Shape!=ERobotFxShape::Sphere;}
			Check(Flames>=24 && Cards && NoSpheres,TEXT("burning parts emit turbulent flame cards and no glowing sphere geometry"));
			Check(Smoke>0 && Embers>0,TEXT("fire has separate rising soot and small falling embers"));
			H->Tick(.12f);bool Animated=true;for(const auto& P:H->ReviewParticles())if(P.Look==ERobotFxLook::Flame)Animated&=FMath::IsNearlyEqual(P.Comp->GetCustomPrimitiveData().Data[5],.12f);
			Check(Animated,TEXT("flipbook animation uses the particle simulation age"));
			H->Tick(0.f);bool Frozen=true;for(const auto& P:H->ReviewParticles())if(P.Look==ERobotFxLook::Flame)Frozen&=FMath::IsNearlyEqual(P.Age,.12f) && FMath::IsNearlyEqual(P.Comp->GetCustomPrimitiveData().Data[5],.12f);
			Check(Frozen,TEXT("zero simulation time freezes flame movement and texture animation"));
			H->Clear();auto* Combat=URobotCombatSubsystem::Get(W.Get());FRobotShot S;S.Def=Combat->Data().Weapons.FindChecked(TEXT("flamer"));S.Damage=S.Def.Damage;S.Pen=S.Def.Pen;
			auto* Fuel=Combat->SpawnProjectile(G->Robots[0],S,FVector(-1500,0,3000),FVector::ForwardVector);Fuel->Tick(.04f);
			Check(!Fuel->Mesh->GetStaticMesh() && Fuel->Vel.Size()>0.f && H->ParticleCount()>0,TEXT("real flame projectiles retain motion while replacing their visible sphere with animated gas"));Fuel->Destroy();
			H->Clear();const int32 Limit=H->MaxParticles;H->MaxParticles=48;for(int32 I=0;I<90;++I)FRobotFx::Fire(W.Get(),FVector(0,0,100),1.f);
			Check(H->ParticleCount()<=48 && H->FineDetail()<=.51f,TEXT("many simultaneous fires respect the particle cap and reduce fine detail"));H->MaxParticles=Limit;H->Clear();
			FRobotDiagnostics::Event(W.Get(),TEXT("fire_review"),TEXT("native flame and pooling checks complete"));FRobotDiagnostics::Snapshot();FString Diagnostic;
			Check(FFileHelper::LoadFileToString(Diagnostic,*FRobotDiagnostics::LogPath()) && Diagnostic.Contains(TEXT("fire_review")) && Diagnostic.Contains(TEXT("fx_live=")) && Diagnostic.Contains(TEXT("process_mb=")),TEXT("diagnostic breadcrumbs and memory/effect snapshots are flushed to disk"));
			Combat->bFighting=false;auto* PC=W->GetFirstPlayerController();PC->SetActorTickEnabled(false);PC->GetHUD()->bShowHUD=false;
			G->SetWatchCam(ERobotWatchCam::Free);auto* Cam=G->FreeInspectionCamera();const FVector Eye(1200,-1150,540),Target(0,0,170);Cam->SetActorLocationAndRotation(Eye,(Target-Eye).Rotation());Cam->GetCameraComponent()->SetFieldOfView(49.f);PC->SetViewTarget(Cam);
			for(int32 I=-1;I<=1;++I)
			{
				Prop(FVector(0,I*310.f,50),FVector(1.2f,1.3f,1.f),FLinearColor(.035f,.03f,.025f));
				Prop(FVector(20,I*310.f,112),FVector(.9f,.95f,.22f),FLinearColor(.08f,.065f,.04f));
			}
			if(auto* C=IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))C->Set(100.f,ECVF_SetByConsole);
			Ready=W->GetRealTimeSeconds()+(Capture?7.:.2);Phase=1;
		}
		void Step()
		{
			if(!W.IsValid())return;if(Phase==0){Start();return;}
			auto* H=ARobotFxHost::Get(W.Get());H->Tick(.055f);
			if(Capture)for(int32 I=-1;I<=1;++I)FRobotFx::Fire(W.Get(),FVector(10,I*310.f,122),I==0?1.5f:1.f);
			if(W->GetRealTimeSeconds()<Ready)return;
			if(Capture && Phase==1){FScreenshotRequest::RequestScreenshot(Dir/TEXT("fire-ground-view.png"),false,false);Phase=2;Ready=W->GetRealTimeSeconds()+.5;return;}
			if(Capture && Phase==2){auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();auto* Cam=G->FreeInspectionCamera();const FVector Eye(420,-500,1750),Target(0,0,100);Cam->SetActorLocationAndRotation(Eye,(Target-Eye).Rotation());Phase=3;Ready=W->GetRealTimeSeconds()+1.;return;}
			if(Capture && Phase==3){FScreenshotRequest::RequestScreenshot(Dir/TEXT("fire-overhead-view.png"),false,false);Phase=4;Ready=W->GetRealTimeSeconds()+.3;return;}
			bool ShaderGood=FRobotArt::FlameMaterial()!=nullptr;if(ShaderGood)if(auto* R=FRobotArt::FlameMaterial()->GetMaterial()->GetMaterialResource(SP_PCD3D_SM5)){ShaderGood=R->GetCompileErrors().IsEmpty();for(const auto& E:R->GetCompileErrors())UE_LOG(LogTemp,Error,TEXT("FIRE_TEST shader: %s"),*E);}
			Check(ShaderGood,TEXT("flame material compiles without shader errors"));
			W->GetTimerManager().ClearTimer(Timer);UE_LOG(LogTemp,Display,TEXT("FIRE_TEST_COMPLETE passed=%d failed=%d"),Pass,Fail);if(Quit)FPlatformMisc::RequestExit(false);
		}
	};
	TSharedPtr<FFireReview> Active;
	void Run(const TArray<FString>& Args,UWorld* W){if(!W)return;auto T=MakeShared<FFireReview>();T->W=W;T->Capture=Args.Contains(TEXT("capture"));T->Quit=Args.Contains(TEXT("quit"));T->Dir=FPaths::ProjectSavedDir()/TEXT("FireReview");IFileManager::Get().MakeDirectory(*T->Dir,true);Active=T;W->GetTimerManager().SetTimer(T->Timer,[T]{T->Step();},.055f,true);}
	FAutoConsoleCommandWithWorldAndArgs Command(TEXT("rd.FireReview"),TEXT("Verify flame silhouettes, travelling fuel, pause, particle cap and local crash diagnostics. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
