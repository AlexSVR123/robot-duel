#include "RobotCoreShapes.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "RobotModules.h"
#include "RobotDiagnostics.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FAegisReview
	{
		TWeakObjectPtr<UWorld> W;TWeakObjectPtr<ARobotPawn> Robot;FTimerHandle Timer;int32 Phase=0,Pass=0,Fail=0;bool Capture=false,Quit=false;double Ready=0.;FString Dir;
		void Check(bool Good,const TCHAR* Text){Good?++Pass:++Fail;UE_LOG(LogTemp,Display,TEXT("AEGIS_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Text);}
		void View(const FVector& Offset)
		{
			auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();G->SetWatchCam(ERobotWatchCam::Free);auto* Cam=G->FreeInspectionCamera();const FVector Target=Robot->TorsoPos()-FVector(0,0,85),Eye=Target+Offset;Cam->SetActorLocationAndRotation(Eye,(Target-Eye).Rotation());Cam->GetCameraComponent()->SetFieldOfView(43.f);W->GetFirstPlayerController()->SetViewTarget(Cam);
		}
		void Start()
		{
			auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();const auto& D=URobotDuelDataSubsystem::D(W.Get());const auto* Preset=D.Presets.FindByPredicate([](const FPresetDef& P){return P.Loadout.Chassis==TEXT("aegis");});
			Check(D.Chassis.Contains(TEXT("aegis")) && Preset,TEXT("Aegis is a selectable chassis and a complete menu preset"));if(!Preset){Phase=4;return;}
			Check(!URobotDuelDataSubsystem::ComputeStats(D,Preset->Loadout,[](const FString&,const FString&){return FItemState();}).bOverloaded,TEXT("the four-weapon Aegis preset fits its legal payload"));
			const auto Model=RDCore::BuildAegis();size_t Triangles=0;bool Finite=true;int32 Front=0;
			for(const auto& P:Model.Pieces){Triangles+=P.K.T.size();Front+=P.bFront;for(const auto& T:P.K.T)for(const auto& V:T.P)Finite&=std::isfinite(V.X)&&std::isfinite(V.Y)&&std::isfinite(V.Z);}
			Check(Finite && Triangles>10000 && Triangles<70000 && Model.Pieces.size()<100,TEXT("the detailed mesh is finite and within its geometry/component budget"));
			Check(Front==6,TEXT("six independently damageable chest plates match the 3-by-2 core grid"));
			FRobotDiagnostics::Event(W.Get(),TEXT("aegis_build_begin"),FString::Printf(TEXT("triangles=%llu pieces=%d"),uint64(Triangles),int32(Model.Pieces.size())));
			G->EnterMenu();G->SetMode(ERobotMatchMode::Watch);G->SetMapChoice(0);G->bUseCustomLoadouts=true;G->PlayerLoadout=Preset->Loadout;G->EnemyLoadout=Preset->Loadout;G->StartMatch();G->FinishPerks();G->Countdown=0.f;G->Tick(.016f);G->SetActorTickEnabled(false);
			Robot=G->Robots[0];Robot->Place(FVector2D::ZeroVector,0.f);for(ARobotPawn* R:G->Robots){R->SetActorTickEnabled(false);R->Input=FRobotInput();if(auto* C=R->GetController())C->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R)){M->SetComponentTickEnabled(false);for(ARobotDrone* Drone:M->Drones)if(IsValid(Drone))Drone->Destroy();}}
			G->Robots[1]->SetActorHiddenInGame(true);G->Robots[1]->Place(FVector2D(-5000,5000),0.f);
			int32 Art=0;bool Collision=true;TArray<UStaticMeshComponent*> Meshes;Robot->GetComponents(Meshes);for(auto* M:Meshes)if(M->ComponentHasTag(TEXT("AegisArt"))){++Art;Collision&=M->GetStaticMesh() && M->GetStaticMesh()->GetBodySetup()!=nullptr;}
			Check(Art>=40 && Collision && RDCore::IsSculpted("aegis"),TEXT("the game builds dedicated Aegis geometry with hit collision"));
			Check(Robot->Weapons.Num()==4,TEXT("both arm mounts and both shoulder mounts carry real weapons"));
			Check(Robot->Tiles.Num()==Robot->Stats.Tiles,TEXT("armour tile count matches the chassis stats and existing damage system"));
			const float CoreZ=Robot->TorsoPos().Z;Check(CoreZ>300.f && CoreZ<480.f,TEXT("AI torso aim is centred on the chest rather than the hip origin"));
			TArray<UStaticMesh*> FirstMeshes;for(auto* M:Meshes)if(M->ComponentHasTag(TEXT("AegisArt")))FirstMeshes.Add(M->GetStaticMesh());
			TArray<UStaticMeshComponent*> CopyMeshes;G->Robots[1]->GetComponents(CopyMeshes);bool Shared=true;for(auto* M:CopyMeshes)if(M->ComponentHasTag(TEXT("AegisArt")))Shared&=FirstMeshes.Contains(M->GetStaticMesh());Check(Shared,TEXT("additional Aegis robots reuse the generated meshes"));
			FRobotDiagnostics::Event(W.Get(),TEXT("aegis_build_end"),FString::Printf(TEXT("art_meshes=%d plates=%d weapons=%d"),Art,Robot->Tiles.Num(),Robot->Weapons.Num()));
			URobotCombatSubsystem::Get(W.Get())->bFighting=false;auto* PC=W->GetFirstPlayerController();PC->SetActorTickEnabled(false);PC->GetHUD()->bShowHUD=false;
			// A neutral display floor keeps arena cover from blocking the rear view.
			for(TActorIterator<ARobotArena> It(W.Get());It;++It){TArray<UStaticMeshComponent*> ArenaMeshes;It->GetComponents(ArenaMeshes);for(auto* Mesh:ArenaMeshes){Mesh->SetVisibility(false);Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);}}
			int32 Protected=0;for(const auto& Tile:Robot->Tiles)if(Tile.bFront && Tile.Mesh)
			{
				FHitResult Hit;const FVector Centre=Tile.Mesh->GetComponentLocation(),Forward=Robot->GetActorForwardVector();
				bool Armour=false;if(URobotCombatSubsystem::Get(W.Get())->FirstHit(Centre+Forward*800.f,-Forward,10.f,G->Robots[1],Hit))if(const auto* Zone=Robot->ZoneOf(Hit.GetComponent()))Armour=Zone->Tile!=INDEX_NONE;Protected+=Armour;
				if(!Armour){auto* Mesh=Cast<UStaticMeshComponent>(Hit.GetComponent());UE_LOG(LogTemp,Warning,TEXT("AEGIS_ARMOR_CONTACT centre=%s first=%s"),*Centre.ToString(),*GetNameSafe(Mesh?Mesh->GetStaticMesh():nullptr));}
			}
			Check(Protected==6,TEXT("incoming frontal rounds meet all six armour plates before the core shell"));
			auto* Stage=W->SpawnActor<AActor>();auto* Floor=NewObject<UStaticMeshComponent>(Stage);Stage->SetRootComponent(Floor);Stage->AddInstanceComponent(Floor);Floor->SetStaticMesh(FRobotShapes::Plane());Floor->SetMaterial(0,FRobotArt::Surface(Stage,FRobotSurface(FLinearColor(.07f,.085f,.105f),.18f,.62f).Detail(TEXT("Grain"),5.f,.2f)));Floor->RegisterComponent();Floor->SetWorldLocation(FVector(0,0,-2));Floor->SetWorldScale3D(FVector(40,40,1));
			for(const TCHAR* Name:{TEXT("r.ScreenPercentage"),TEXT("r.MotionBlurQuality"),TEXT("r.DepthOfFieldQuality")})if(auto* C=IConsoleManager::Get().FindConsoleVariable(Name))C->Set(FString(Name)==TEXT("r.ScreenPercentage")?100.f:0.f,ECVF_SetByConsole);
			View(FVector(1100,-1200,350));Ready=W->GetRealTimeSeconds()+(Capture?8.:.1);Phase=1;
		}
		void Step()
		{
			if(!W.IsValid() || W->GetRealTimeSeconds()<Ready)return;if(Phase==0){Start();return;}
			if(Capture && Phase==1){FScreenshotRequest::RequestScreenshot(Dir/TEXT("Aegis-front-quarter.png"),false,false);Phase=2;Ready=W->GetRealTimeSeconds()+.4;return;}
			if(Capture && Phase==2){View(FVector(-1050,1150,410));Phase=3;Ready=W->GetRealTimeSeconds()+1.2;return;}
			if(Capture && Phase==3){FScreenshotRequest::RequestScreenshot(Dir/TEXT("Aegis-rear-quarter.png"),false,false);Phase=4;Ready=W->GetRealTimeSeconds()+.4;return;}
			W->GetTimerManager().ClearTimer(Timer);FRobotDiagnostics::Snapshot();UE_LOG(LogTemp,Display,TEXT("AEGIS_TEST_COMPLETE passed=%d failed=%d"),Pass,Fail);if(Quit)FPlatformMisc::RequestExit(false);
		}
	};
	TSharedPtr<FAegisReview> Active;
	void Run(const TArray<FString>& Args,UWorld* W){if(!W)return;auto T=MakeShared<FAegisReview>();T->W=W;T->Capture=Args.Contains(TEXT("capture"));T->Quit=Args.Contains(TEXT("quit"));T->Dir=FPaths::ProjectSavedDir()/TEXT("AegisReview");IFileManager::Get().MakeDirectory(*T->Dir,true);Active=T;W->GetTimerManager().SetTimer(T->Timer,[T]{T->Step();},.055f,true);}
	FAutoConsoleCommandWithWorldAndArgs Command(TEXT("rd.AegisReview"),TEXT("Build/check the selectable Aegis assault chassis and capture its real in-game geometry. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
