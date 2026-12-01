#include "RobotMenuSession.h"
// Controlled native-robot severity sample: heavy plasma until the actual core
// reaches half health. No HP assignment or pre-cut cosmetic wound is used.
#include "RobotWeaponRange.h"
#include "RobotCombat.h"
#include "RobotDuelGameMode.h"
#include "RobotModules.h"
#include "RobotFx.h"
#include "RobotArt.h"
#include "RobotProjectile.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

namespace
{
	struct FCoreDamagePreview : TSharedFromThis<FCoreDamagePreview>
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<ARobotPawn> Target;
		TWeakObjectPtr<ARobotRangeEmitter> Source;
		TArray<TWeakObjectPtr<AActor>> Props;
		FTimerHandle Timer;
		FString Dir, WeaponId=TEXT("plasmaH");
		float CoreMax=1.f, Started=0.f, ThresholdAt=-1.f;
		bool bCapture=false,bQuit=false,bFiring=false,bHot=false,bDone=false;
		bool bReadability=false; int32 ReadabilityPhase=0;
		void Capture(const TCHAR* Phase)
		{
			if(bCapture)FScreenshotRequest::RequestScreenshot(Dir/FString::Printf(TEXT("Core50_%s.png"),Phase),true,false);
		}
		void End()
		{
			if(auto* W=World.Get())W->GetTimerManager().ClearTimer(Timer);
			if(auto* S=Source.Get())S->Input.bFireL=S->Input.bFireR=S->Input.bFireS=false;
			if(bQuit)FPlatformMisc::RequestExit(false);
		}
		void Tick()
		{
			auto* W=World.Get();auto* R=Target.Get();auto* S=Source.Get();
			if(!W || !R || !S){if(S)S->Destroy();for(auto A:Props)if(A.IsValid())A->Destroy();End();return;}
			auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();
			if(!G || G->State!=ERobotMatchState::Fight){S->Destroy();for(auto A:Props)if(A.IsValid())A->Destroy();End();return;}
			if(bDone)return;
			const float Now=W->GetTimeSeconds(), Age=Now-Started;
			if(!bFiring)
			{
#if WITH_EDITOR
				if(GShaderCompilingManager && GShaderCompilingManager->IsCompiling())return;
#endif
				if(Age>(bReadability?3.f:.8f)){if(bReadability)ARobotFxHost::Get(W)->Clear();Capture(TEXT("Before"));bFiring=true;S->Input.bFireL=S->Input.bFireR=S->Input.bFireS=true;}
			}
			if(bReadability)
			{
				// One real shot, with identical timing at close and overview distances.
				// This fixture changes neither hit resolution nor robot health directly.
				if(S->Tally.Shots>0)
				{
					S->Input.bFireL=S->Input.bFireR=S->Input.bFireS=false;
					if(ReadabilityPhase==0){Capture(TEXT("Muzzle"));ReadabilityPhase=1;}
				}
				if(ThresholdAt<0.f && R->Torso().ImpactTime>=Started && (S->Tally.Hits>0 || R->Tally.Rics>0))ThresholdAt=Now;
				if(ThresholdAt>=0.f && Now-ThresholdAt>=.06f && ReadabilityPhase==1){Capture(TEXT("Impact"));ReadabilityPhase=2;}
				if(ThresholdAt>=0.f && Now-ThresholdAt>=.14f && ReadabilityPhase==2)
				{
					Capture(TEXT("Sparks"));ReadabilityPhase=3;
					TArray<UStaticMeshComponent*> Meshes;ARobotFxHost::Get(W)->GetComponents(Meshes);int32 Hot=0;float MinWidth=100.f;
					for(auto* M:Meshes)if(M && M->IsVisible())
					{
						const auto& Values=M->GetCustomPrimitiveData().Data;
						if(Values.Num()>=4 && Values[0]>1.f && Values[3]>.1f){++Hot;MinWidth=FMath::Min(MinWidth,float(M->GetComponentScale().Y));}
					}
					UE_LOG(LogTemp,Display,TEXT("FX_READABILITY_SPARKS hot_visible=%d min_width_m=%.4f"),Hot,Hot?MinWidth:0.f);
				}
				if((ThresholdAt>=0.f && Now-ThresholdAt>1.f) || Age>5.f)
				{
					Capture(TEXT("After"));bDone=true;
					UE_LOG(LogTemp,Display,TEXT("FX_READABILITY_COMPLETE weapon=%s shots=%d hits=%d ricochets=%d contact=%s"),*WeaponId,S->Tally.Shots,S->Tally.Hits,R->Tally.Rics,ThresholdAt>=0.f?TEXT("yes"):TEXT("NO"));
					if(bQuit){bQuit=false;End();FTimerHandle Exit;W->GetTimerManager().SetTimer(Exit,[]{FPlatformMisc::RequestExit(false);},.4f,false);}
					else G->ToggleSimulationPause();
				}
				return;
			}
			if(ThresholdAt<0.f && (R->Torso().Hp<=CoreMax*.5f || R->IsOut() || Age>60.f))
			{
				ThresholdAt=Now;S->Input.bFireL=S->Input.bFireR=S->Input.bFireS=false;
				UE_LOG(LogTemp,Display,TEXT("CORE_PREVIEW threshold weapon=%s core=%.2f/%.2f ratio=%.4f rounds=%d marks=%d"),*WeaponId,R->Torso().Hp,CoreMax,R->Torso().Hp/CoreMax,S->Tally.Shots,R->DamageMarkCount());
				URobotCombatSubsystem::Get(W)->Log(FString::Printf(TEXT("Core: %.0f / %.0f (%.0f%%), after %d rounds (%s)"),R->Torso().Hp,CoreMax,100.f*R->Torso().Hp/CoreMax,S->Tally.Shots,*WeaponId),FLinearColor(1.f,.7f,.3f));
			}
			if(ThresholdAt>=0.f && !bHot && Now-ThresholdAt>=.075f){Capture(TEXT("Impact"));bHot=true;}
			if(ThresholdAt>=0.f && Now-ThresholdAt>2.5f)
			{
				Capture(TEXT("After"));
				int32 Alive=0;for(const auto& T:R->Tiles)if(T.bAlive)++Alive;
				const FString Csv=FString::Printf(TEXT("weapon,core_max,core_remaining,core_fraction,rounds,plates_remaining,plates_total,marks\n%s,%.3f,%.3f,%.4f,%d,%d,%d,%d\n"),*WeaponId,CoreMax,R->Torso().Hp,R->Torso().Hp/CoreMax,S->Tally.Shots,Alive,R->Tiles.Num(),R->DamageMarkCount());
				FFileHelper::SaveStringToFile(Csv,*(Dir/TEXT("core50.csv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
				UE_LOG(LogTemp,Display,TEXT("CORE_PREVIEW_COMPLETE fraction=%.4f rounds=%d plates=%d/%d actual_native_damage=yes"),R->Torso().Hp/CoreMax,S->Tally.Shots,Alive,R->Tiles.Num());
				// Leave one rendered frame for the final screenshot before exiting.
				bDone=true;
				if(bQuit){bQuit=false;End();FTimerHandle Exit;W->GetTimerManager().SetTimer(Exit,[]{FPlatformMisc::RequestExit(false);},.4f,false);}
				else G->ToggleSimulationPause();
			}
		}
	};
	TSharedPtr<FCoreDamagePreview> CorePreview;
	void RunCorePreview(const TArray<FString>& Args,UWorld* W)
	{
		auto* G=W?W->GetAuthGameMode<ARobotDuelGameMode>():nullptr;if(!G || W->GetNetMode()!=NM_Standalone || URobotDuelDataSubsystem::D(W).Presets.Num()<2)return;
		RobotCoreDemo::Close(W);
		RobotMenuSession::Begin(G);
		if(auto* Lab=ARobotWeaponRange::Find(W))Lab->Destroy();
		G->bUseCustomLoadouts=false;G->Mode=ERobotMatchMode::Watch;G->bLargeMap=false;G->PlayerPreset=G->EnemyPreset=1;G->ShownA=G->ShownB=1;G->EnterMenu();G->State=ERobotMatchState::Fight;G->SetSimulationSpeed(1.f);
		if(G->Robots.Num()<2){RobotMenuSession::Arm(G);G->EnterMenu();return;}
		auto Test=MakeShared<FCoreDamagePreview>();Test->World=W;Test->Target=G->Robots[1];Test->bCapture=Args.Contains(TEXT("capture"));Test->bQuit=Args.Contains(TEXT("quit"));
		Test->bReadability=Args.Contains(TEXT("readability"));
		for(const FString& A:Args)if(URobotDuelDataSubsystem::D(W).Weapons.Contains(A))Test->WeaponId=A;
		Test->Dir=FPaths::ProjectSavedDir()/TEXT("WeaponRange")/(Test->WeaponId==TEXT("plasmaH")?TEXT("core50"):TEXT("core50-")+Test->WeaponId);IFileManager::Get().MakeDirectory(*Test->Dir,true);
		if(Test->bReadability){Test->Dir=FPaths::ProjectSavedDir()/TEXT("FxReadability")/Test->WeaponId/(Args.Contains(TEXT("overview"))?TEXT("overview"):TEXT("close"));IFileManager::Get().MakeDirectory(*Test->Dir,true);}
		for(ARobotPawn* R:G->Robots)
		{
			if(auto* C=R->GetController()){C->SetActorTickEnabled(false);C->UnPossess();}
			R->SetActorTickEnabled(false);R->Stats.Modules.Reset();R->SuperId.Reset();R->Input=FRobotInput();
			if(auto* M=URobotModuleComponent::Of(R))
			{
				M->SetComponentTickEnabled(false);if(M->ShieldUp())M->CollapseShield();
				// Setup has already spawned drones; disabling the module tick alone
				// does not stop their independent repairs from changing the sample.
				for(ARobotDrone* D:M->Drones)if(IsValid(D))D->Destroy();
				M->Drones.Reset();
			}
		}
		G->Robots[0]->bSafe=true;G->Robots[0]->SetActorHiddenInGame(true);G->Robots[0]->SetActorEnableCollision(false);
		auto* R=Test->Target.Get();R->bSafe=false;R->RobotName=TEXT("Core 50% test / ")+Test->WeaponId;R->Place(FVector2D(0,-18000),-PI*.5f);
		const FVector Centre=R->TorsoPos();Test->CoreMax=R->Torso().MaxHp;
		FVector Aim=Centre,Origin=Centre+FVector(0,-800,0);
		if(Args.Contains(TEXT("dynamic")))
		{
			if(auto* V=IConsoleManager::Get().FindConsoleVariable(TEXT("rd.CoreDynamicArmor")))V->Set(1,ECVF_SetByConsole);
			// Target real plating rather than the seam between the authored tiles.
			float Best=TNumericLimits<float>::Max();
			for(const auto& Tile:R->Tiles)if(Tile.Zone==TEXT("torso") && Tile.bFront && Tile.Mesh)
			{
				const float Distance=FVector::DistSquared(Tile.Mesh->Bounds.Origin,Centre);
				if(Distance<Best){Best=Distance;Aim=Tile.Mesh->Bounds.Origin;Origin=Aim+Tile.Mesh->GetForwardVector()*800.f;}
			}
		}
		FActorSpawnParameters P;P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		auto* S=W->SpawnActor<ARobotRangeEmitter>(ARobotRangeEmitter::StaticClass(),FTransform::Identity,P);Test->Source=S;
		S->BuildEmitter(Origin,Aim,{Test->WeaponId});S->AimTarget.Robot=R;S->AimTarget.Key=TEXT("torso");
		auto* Floor=W->SpawnActor<AActor>();Test->Props.Add(Floor);auto* M=NewObject<UStaticMeshComponent>(Floor);Floor->SetRootComponent(M);Floor->AddInstanceComponent(M);
		M->SetMobility(EComponentMobility::Movable);M->SetStaticMesh(FRobotShapes::Cube());M->SetWorldScale3D(FVector(24,24,.2f));M->SetMaterial(0,FRobotArt::Surface(Floor,FRobotSurface(FLinearColor(.14f,.16f,.18f),.1f,.8f)));M->SetCollisionProfileName(TEXT("BlockAll"));M->RegisterComponent();M->SetWorldLocation(FVector(0,-18000,-10));
		auto* LightActor=W->SpawnActor<AActor>();Test->Props.Add(LightActor);auto* L=NewObject<UPointLightComponent>(LightActor);LightActor->SetRootComponent(L);L->SetMobility(EComponentMobility::Movable);L->SetIntensityUnits(ELightUnits::Candelas);L->SetIntensity(1800.f);L->SetAttenuationRadius(2500.f);L->SetSourceRadius(120.f);L->SetCastShadows(false);L->RegisterComponent();L->SetWorldLocation(Centre+FVector(400,-600,700));
		URobotCombatSubsystem::Get(W)->bFighting=true;G->SetWatchCam(ERobotWatchCam::Free);
		if(auto* C=G->FreeInspectionCamera())
		{
			const FVector Offset=Test->bReadability && Args.Contains(TEXT("overview"))?FVector(1800,-4800,2400):FVector(450,-1000,260);
			const FVector Eye=Centre+Offset;C->SetActorLocationAndRotation(Eye,(Centre-Eye).Rotation());C->GetCameraComponent()->SetFieldOfView(Test->bReadability?70.f:48.f);
			C->GetCameraComponent()->PostProcessSettings.bOverride_MotionBlurAmount=true;C->GetCameraComponent()->PostProcessSettings.MotionBlurAmount=0.f;
		}
		Test->Started=W->GetTimeSeconds();CorePreview=Test;
		RobotMenuSession::Arm(G);
		if(Test->bReadability)
		{
			// Load/compile the actual effect materials before the timed shot.
			FRobotFx::Muzzle(W,Centre+FVector(0,0,-3000),FVector::ForwardVector,FLinearColor::Yellow,1.f);
			FRobotFx::ImpactDebris(W,Centre+FVector(0,0,-3000),FVector(0,1,0),FVector(0,-1,0),30.f,false,false,ERobotBlastSurface::Metal);
		}
		W->GetTimerManager().SetTimer(Test->Timer,[Test]{Test->Tick();},.03f,true);
		UE_LOG(LogTemp,Display,TEXT("CORE_PREVIEW start native %s; core_max=%.1f; target_fraction=.5; no artificial HP reduction"),*Test->WeaponId,Test->CoreMax);
	}
#if !UE_BUILD_SHIPPING
	FAutoConsoleCommandWithWorldAndArgs CoreCommand(TEXT("rd.CoreDamagePreview"),TEXT("Native weapon against a robot until Core<=50%; [weaponId] [capture] [quit]. Default plasmaH. No direct HP edits; 60-second simulation limit."),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunCorePreview));
#endif
}
void RobotCoreDemo::Open(UWorld* W,const TArray<FString>& Args){RunCorePreview(Args,W);}
void RobotCoreDemo::Close(UWorld* W){
 if(!CorePreview.IsValid() || CorePreview->World.Get()!=W)return;
 auto Old=CorePreview;CorePreview.Reset();Old->bQuit=false;Old->End();
 if(Old->Source.IsValid())Old->Source->Destroy();
 for(auto A:Old->Props)if(A.IsValid())A->Destroy();
}

