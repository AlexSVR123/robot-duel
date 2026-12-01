// Opt-in visual regression scene: actual travelling rounds, actual camera FOV and actual surface contacts.
#if !UE_BUILD_SHIPPING
#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "RobotModules.h"
#include "RobotFx.h"
#include "RobotArt.h"
#include "RobotWar.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

namespace
{
struct FCombatReadability : TSharedFromThis<FCombatReadability>
{
    TWeakObjectPtr<UWorld> World;TWeakObjectPtr<ACameraActor> Camera;TWeakObjectPtr<ARobotPawn> Shooter;
    FString Dir;bool Video=false,Quit=false;int32 Phase=0,Warm=0,Frame=0,Shots=0,MaxClods=0,MaxDust=0,MaxRounds=0,MaxContactTraces=0;
    float Time=0,NextShot=0;double Began=0;FVector Origin=FVector(0,0,10000);
    UWorld* W()const{return World.Get();}
    void Box(const FVector& At,const FVector& Size,const FLinearColor& Color,const FString& Surface)
    {
        auto* A=W()->SpawnActor<AActor>();auto* C=NewObject<UStaticMeshComponent>(A);A->SetRootComponent(C);A->AddInstanceComponent(C);
        C->SetStaticMesh(FRobotShapes::Cube());C->SetMaterial(0,FRobotArt::Surface(A,FRobotSurface(Color,0.f,.95f).Detail(TEXT("Grain"),2.f,.35f)));
        C->SetCollisionProfileName(TEXT("BlockAll"));C->SetCastShadow(false);C->RegisterComponent();C->SetWorldLocation(At);C->SetWorldScale3D(Size);FRobotFx::TagSurface(C,Surface);
    }
    bool Tick()
    {
        if(!W())return false;
        auto* G=W()->GetAuthGameMode<ARobotDuelGameMode>();auto* PC=W()->GetFirstPlayerController();if(!G || !PC)return true;
        if(Phase==0)
        {
            G->EnterMenu();G->SetMapChoice(0);G->SetMode(ERobotMatchMode::VsAI);G->StartMatch();G->FinishPerks();G->State=ERobotMatchState::Fight;
            G->Countdown=0;G->SetActorTickEnabled(false);if(G->War)G->War->SetActorTickEnabled(false);
            Shooter=G->Robots[0];PC->Possess(Shooter.Get());PC->SetActorTickEnabled(false);if(PC->GetHUD())PC->GetHUD()->bShowHUD=false;
            for(TActorIterator<ARobotPawn> It(W());It;++It)
            {
                It->SetActorTickEnabled(false);It->SetActorHiddenInGame(true);It->Input=FRobotInput();
                if(It->GetController())It->GetController()->SetActorTickEnabled(false);
                if(auto* Mod=URobotModuleComponent::Of(*It)){Mod->SetComponentTickEnabled(false);for(ARobotDrone* D:Mod->Drones)if(IsValid(D))D->Destroy();}
            }
            Shooter->SetActorLocation(Origin+FVector(-400,0,200));
            Box(Origin+FVector(4000,0,-50),FVector(140,65,1),FLinearColor(.25f,.18f,.105f),TEXT("soil"));
            Box(Origin+FVector(7000,1600,180),FVector(.2f,12,3.6f),FLinearColor(.48f,.47f,.43f),TEXT("concrete"));
            Camera=W()->SpawnActor<ACameraActor>();Camera->GetCameraComponent()->bConstrainAspectRatio=false;
            Camera->GetCameraComponent()->PostProcessSettings.bOverride_MotionBlurAmount=true;Camera->GetCameraComponent()->PostProcessSettings.MotionBlurAmount=0;
            PC->SetViewTarget(Camera.Get());URobotCombatSubsystem::Get(W())->bFighting=true;ARobotFxHost::Get(W())->Clear();
            Dir=FPaths::ProjectSavedDir()/TEXT("CombatReadability");IFileManager::Get().MakeDirectory(*(Dir/TEXT("frames")),true);
            FFileHelper::SaveStringToFile(TEXT(""),*(Dir/TEXT("frames.tsv")));Phase=1;return true;
        }
#if WITH_EDITOR
        if(Phase==1 && GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs()>0 && FPlatformTime::Seconds()-Began<240)return true;
#endif
        if(Phase==1 && ++Warm<35)return true;Phase=2;
        const float Dt=W()->GetDeltaSeconds();if(Dt<=0)return true;
        const bool Concrete=Time>=9.f;const float Mag=Time<3.f?1.f:Time<6.f?2.5f:6.f;
        const FVector Target=Origin+(Concrete?FVector(6990,1600,150):FVector(7000,0,2));
        const FVector Eye=Origin+FVector(-100,45,330),Muzzle=Origin+FVector(40,-20,300);
        const float Fov=FMath::RadiansToDegrees(2.f*FMath::Atan(FMath::Tan(FMath::DegreesToRadians(35.f))/Mag));
        Camera->SetActorLocationAndRotation(Eye,(Target-Eye).Rotation());Camera->GetCameraComponent()->SetFieldOfView(Fov);
        PC->PlayerCameraManager->SetFOV(Fov);PC->PlayerCameraManager->UpdateCamera(Dt);
        auto* C=URobotCombatSubsystem::Get(W());
        if(Time>=NextShot)
        {
            NextShot=Time+.1f;
            if(FMath::Fmod(Time,2.7f)<1.5f)
            {
                FRobotShot S;S.Def=C->Data().Weapons.FindChecked(TEXT("mg"));S.Damage=S.Def.Damage;S.Pen=S.Def.Pen;S.bNoMods=true;
                const FVector Aim=Target+FVector(0,90.f*FMath::Sin(Time*6.7f),Concrete?35.f*FMath::Sin(Time*4.1f):0.f);
                C->SpawnProjectile(Shooter.Get(),S,Muzzle,(Aim-Muzzle).GetSafeNormal());++Shots;
            }
        }
        int32 Clods=0,Dust=0,Rounds=0,Contacts=0;
        for(const auto& P:ARobotFxHost::Get(W())->ReviewParticles()){Clods+=P.Look==ERobotFxLook::Soil;Dust+=P.Look==ERobotFxLook::Smoke;Contacts+=P.Look==ERobotFxLook::Glow && P.Shape==ERobotFxShape::Plane;}
        for(TActorIterator<ARobotProjectile> It(W());It;++It)Rounds+=It->Glow && It->Glow->IsVisible();
        MaxClods=FMath::Max(MaxClods,Clods);MaxDust=FMath::Max(MaxDust,Dust);MaxRounds=FMath::Max(MaxRounds,Rounds);MaxContactTraces=FMath::Max(MaxContactTraces,Contacts);
        if(Video)
        {
            const FString Label=Concrete?TEXT("Concrete | 6x zoom"):Mag<2?TEXT("Soft ground | normal view"):Mag<4?TEXT("Soft ground | 2.5x zoom"):TEXT("Soft ground | 6x zoom");
            FScreenshotRequest::RequestScreenshot(Dir/TEXT("frames")/FString::Printf(TEXT("f%05d.png"),Frame),false,false);
            FFileHelper::SaveStringToFile(FString::Printf(TEXT("%d\t%.6f\t%s\n"),Frame,Time,*Label),*(Dir/TEXT("frames.tsv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,&IFileManager::Get(),FILEWRITE_Append);++Frame;
        }
        Time+=Dt;if(Time<12.f)return true;
        const bool Good=Shots>20 && MaxClods>10 && MaxDust>5 && MaxRounds>0 && MaxContactTraces>0;
        UE_LOG(LogTemp,Display,TEXT("COMBAT_READABILITY_COMPLETE passed=%d shots=%d max_soil_clods=%d max_dust=%d visible_rounds=%d contact_traces=%d frames=%d"),Good,Shots,MaxClods,MaxDust,MaxRounds,MaxContactTraces,Frame);
        if(Quit)FPlatformMisc::RequestExit(false);return false;
    }
};
void Run(const TArray<FString>& Args,UWorld* W)
{
    if(!W)return;auto R=MakeShared<FCombatReadability>();R->World=W;R->Video=Args.Contains(TEXT("video"));R->Quit=Args.Contains(TEXT("quit"));R->Began=FPlatformTime::Seconds();
    FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([R](float){return R->Tick();}));
}
FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.CombatReadabilityReview"),TEXT("Native machine-gun flight and earth/concrete contacts at normal, 2.5x and 6x optical FOV. [video] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
