#include "RobotDuelGameMode.h"
#include "RobotDuelHUD.h"
#include "RobotPawn.h"
#include "RobotModules.h"
#include "RobotProjectile.h"
#include "RobotScars.h"
#include "RobotArt.h"
#include "Engine/World.h"
#include "Engine/Texture.h"
#include "EngineUtils.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/DecalComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FVisualReview
	{
		TWeakObjectPtr<UWorld> World;FTimerHandle Timer;bool bScar=false,bQuit=false;int32 Phase=0,Passed=0,Failed=0;
		double Ready=0.,Started=0.;FString Directory;TWeakObjectPtr<ARobotDrone> Drone;
		void Check(bool Good,const TCHAR* Text){Good?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("COMBAT_VISUAL_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Text);}
		void End(){World->GetTimerManager().ClearTimer(Timer);UE_LOG(LogTemp,Display,TEXT("COMBAT_VISUAL_TEST_COMPLETE kind=%s passed=%d failed=%d"),bScar?TEXT("scars"):TEXT("drone"),Passed,Failed);if(bQuit)FPlatformMisc::RequestExit(false);}
		void Camera(const FVector& Eye,const FVector& Target)
		{
			auto* G=World->GetAuthGameMode<ARobotDuelGameMode>();G->SetWatchCam(ERobotWatchCam::Free);G->SetActorTickEnabled(false);
			auto* Cam=G->FreeInspectionCamera();Cam->SetActorLocationAndRotation(Eye,(Target-Eye).Rotation());Cam->GetCameraComponent()->SetFieldOfView(65.f);
			auto* PC=World->GetFirstPlayerController();PC->SetActorTickEnabled(false);PC->SetViewTarget(Cam);PC->GetHUD()->bShowHUD=false;
		}
		void Step()
		{
			if(!World.IsValid())return;const double Now=World->GetRealTimeSeconds();if(Now<Ready)return;
			auto* G=World->GetAuthGameMode<ARobotDuelGameMode>();auto* C=URobotCombatSubsystem::Get(World.Get());
			if(Phase==0)
			{
				G->EnterMenu();G->SetMode(ERobotMatchMode::VsAI);G->SetMapChoice(0);
				FRobotLoadout Lo;Lo.Chassis=TEXT("brawler");Lo.Legs=TEXT("walker");Lo.Reactor=TEXT("standard");Lo.Armor=TEXT("light");Lo.Weapons.Add(TEXT("armL"),TEXT("basicMg"));
				G->bUseCustomLoadouts=true;G->PlayerLoadout=G->EnemyLoadout=Lo;G->StartMatch();G->FinishPerks();G->Countdown=0.f;G->Tick(.016f);G->MatchTime=12.f;
				for(ARobotPawn* R:G->Robots){R->SetActorTickEnabled(false);if(R->GetController())R->GetController()->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R)){M->SetComponentTickEnabled(false);for(ARobotDrone* D:M->Drones)if(IsValid(D))D->Destroy();M->Drones.Reset();}}
				if(bScar)
				{
					for(ARobotPawn* R:G->Robots)R->SetActorHiddenInGame(true);C->bFighting=false;
					auto* Stand=World->SpawnActor<AActor>();auto* Floor=NewObject<UStaticMeshComponent>(Stand);Stand->SetRootComponent(Floor);Stand->AddInstanceComponent(Floor);Floor->SetStaticMesh(FRobotShapes::Cube());Floor->SetCollisionEnabled(ECollisionEnabled::NoCollision);Floor->SetCastShadow(false);Floor->SetMaterial(0,FRobotArt::Surface(Stand,FRobotSurface(FLinearColor(.35f,.40f,.30f),0.f,.96f).Base(TEXT("Grain"),12.f)));Floor->RegisterComponent();Floor->SetWorldLocation(FVector(0,0,775));Floor->SetWorldScale3D(FVector(40,26,.5));
					auto* Sc=ARobotScars::Get(World.Get());Sc->Clear();FMath::RandInit(47219);
					for(int32 Row=0;Row<3;++Row)for(int32 Col=0;Col<4;++Col)
					{
						const float Angle=FMath::DegreesToRadians(Row==0?0.f:Row==1?45.f:75.f);
						Check(Sc->AddBlast(FVector((Row-1)*600.f,(Col-1.5f)*600.f,800.f),FVector::UpVector,FVector(FMath::Sin(Angle),0,-FMath::Cos(Angle)),2.5f,true),TEXT("angle-specific scar art is available"));
					}
					TArray<UDecalComponent*> Decals;Sc->GetComponents(Decals);int32 Craters=0;TSet<FString> Textures;bool Direction=true;
					for(auto* D:Decals)if(D->SortOrder==3)
					{
						++Craters;UTexture* T=nullptr;if(auto* M=Cast<UMaterialInstanceDynamic>(D->GetDecalMaterial()))if(M->GetTextureParameterValue(FMaterialParameterInfo(TEXT("BaseTex")),T) && T){Textures.Add(T->GetName());if(!T->GetName().Contains(TEXT("ScarBlast_0_")))Direction&=FVector::DotProduct(D->GetUpVector(),FVector::ForwardVector)>.98f;}
					}
					Check(Craters==12 && Textures.Num()>=4,TEXT("repeated hits select multiple baked contour variants"));Check(Direction,TEXT("oblique crater axes follow the actual incoming direction"));Camera(FVector(0,0,4000),FVector(0,0,800));Ready=Now+8.;Phase=2;return;
				}
				G->Robots[0]->Place(FVector2D(-600,0),0.f);G->Robots[1]->Place(FVector2D(600,0),PI);
				const auto* Def=URobotDuelDataSubsystem::D(World.Get()).Modules.Find(TEXT("rocketDrone"));if(!Def || Def->Mk.IsEmpty()){Check(false,TEXT("rocket-drone module exists"));End();return;}
				auto* D=World->SpawnActor<ARobotDrone>();D->SetActorLocation(G->Robots[1]->TorsoPos()+FVector(0,-400,300));D->Init(G->Robots[0],ERobotDroneKind::Rocket,Def->Mk[0],0);Drone=D;Started=Now;Phase=1;return;
			}
			if(Phase==1)
			{
				ARobotProjectile* Small=nullptr;for(TActorIterator<ARobotProjectile> It(World.Get());It;++It)if(It->Shot.WeaponKey==TEXT("drone_rocket") && !It->IsActorBeingDestroyed()){Small=*It;break;}
				if(!Small){if(Now-Started<6.)return;Check(false,TEXT("real rocket drone launches a tagged projectile"));End();return;}
				Drone->SetActorTickEnabled(false);Small->SetActorTickEnabled(false);Small->SetActorLocationAndRotation(FVector(0,-480,900),FRotator(0,90,0));
				FRobotShot Shot=Small->Shot;Shot.WeaponKey=NAME_None;auto* Normal=C->SpawnProjectile(G->Robots[0],Shot,FVector(0,-310,900),FVector::RightVector);Normal->SetActorTickEnabled(false);
				Check(FMath::IsNearlyEqual(Small->Mesh->GetComponentScale().X/Normal->Mesh->GetComponentScale().X,.4f),TEXT("drone missile body is 40% of the standard rocket's dimensions"));
				Check(FMath::IsNearlyEqual(Small->Vel.Size(),44.f,.01f) && Small->Shot.Damage==Drone->M.Damage && Small->Shot.Pen==Drone->M.Pen && Small->Shot.Def.Splash==Drone->M.Splash,TEXT("actual drone firing preserves speed, damage, penetration and splash balance"));
				Check(Small->Light->AttenuationRadius<Normal->Light->AttenuationRadius && Small->Glow->GetComponentScale().X<Normal->Glow->GetComponentScale().X,TEXT("micro-rocket exhaust and light are smaller as well"));
				C->bFighting=false;Camera(FVector(-350,-400,1100),FVector(0,-400,900));Ready=Now+6.;Phase=2;return;
			}
			if(Phase==2){FScreenshotRequest::RequestScreenshot(Directory/(bScar?TEXT("craters-0-45-75.png"):TEXT("drone-vs-standard.png")),false,false);Ready=Now+.4;Phase=3;return;}
			End();
		}
	};
	TSharedPtr<FVisualReview> Active;
	void Run(const TArray<FString>& Args,UWorld* W,bool Scar)
	{
		if(!W)return;auto T=MakeShared<FVisualReview>();T->World=W;T->bScar=Scar;T->bQuit=Args.Contains(TEXT("quit"));T->Ready=W->GetRealTimeSeconds()+.2;T->Directory=FPaths::ProjectSavedDir()/TEXT("CombatVisualReview");IFileManager::Get().MakeDirectory(*T->Directory,true);Active=T;W->GetTimerManager().SetTimer(T->Timer,[T]{T->Step();},.016f,true);
	}
	void DroneCheck(const TArray<FString>& A,UWorld* W){Run(A,W,false);}void ScarCheck(const TArray<FString>& A,UWorld* W){Run(A,W,true);}
	FAutoConsoleCommandWithWorldAndArgs DroneCmd(TEXT("rd.DroneRocketCheck"),TEXT("Real drone launch, micro-rocket dimensions and preserved ballistics. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&DroneCheck));
	FAutoConsoleCommandWithWorldAndArgs ScarCmd(TEXT("rd.BlastScarPreview"),TEXT("Baked crater variants at normal, 45 and 75 degree incidence on a native test surface. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ScarCheck));
}
#endif
