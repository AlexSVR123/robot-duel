// Bake Epic's local 3D gas simulation into a reusable HDR atlas. No runtime fluid grid.
#if WITH_EDITOR
#include "NiagaraSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraFunctionLibrary.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "RobotDuelGameMode.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "ShaderCompiler.h"
#include "Engine/World.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Containers/Ticker.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "ImageUtils.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "Misc/App.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#include "RenderingThread.h"
#include "UnrealClient.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
struct FFireBake : TSharedFromThis<FFireBake>
{
    TWeakObjectPtr<UWorld> World;TWeakObjectPtr<AActor> Actor;TWeakObjectPtr<UNiagaraComponent> Fire;TWeakObjectPtr<USceneCaptureComponent2D> Camera;
    TStrongObjectPtr<UTextureRenderTarget2D> Target;TArray<FFloat16Color> Atlas;int32 Tick=0,Frame=0,Wait=0,LitFrames=0,LitPixels=0;bool Quit=false,Burst=false,Activated=false,RenderWarmed=false;FString Name;TWeakObjectPtr<ACameraActor> ViewCamera;
    static constexpr int32 Size=256,Columns=8,Frames=64;
    void Start(UWorld* W,const TArray<FString>& Args)
    {
        World=W;Quit=Args.Contains(TEXT("quit"));Burst=Args.Contains(TEXT("burst"));Name=Burst?TEXT("T_RD_NiagaraFuelBurstV1"):TEXT("T_RD_NiagaraFireV1");
        if(auto* G=W->GetAuthGameMode<ARobotDuelGameMode>()){G->SetSimulationSpeed(1);G->SetActorTickEnabled(false);}
        auto* V=W->SpawnActor<ACameraActor>();ViewCamera=V;V->GetCameraComponent()->SetFieldOfView(35);
        if(auto* PC=W->GetFirstPlayerController()){PC->SetActorTickEnabled(false);if(PC->GetHUD())PC->GetHUD()->bShowHUD=false;PC->SetViewTarget(V);}
        const FString Source=Args.Contains(TEXT("burst"))?TEXT("/NiagaraFluids/Templates/Gas/3D/Systems/Grid3D_Gas_Explosion.Grid3D_Gas_Explosion"):TEXT("/NiagaraFluids/Templates/Gas/3D/Systems/Grid3D_Gas_Fire.Grid3D_Gas_Fire");
        auto* System=LoadObject<UNiagaraSystem>(nullptr,*Source);if(!System){UE_LOG(LogTemp,Error,TEXT("NIAGARA_FIRE_BAKE missing %s"),*Source);if(Quit)FPlatformMisc::RequestExit(false);return;}
        FActorSpawnParameters P;P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        auto* A=W->SpawnActor<AActor>(AActor::StaticClass(),FTransform::Identity,P);Actor=A;
        auto* N=NewObject<UNiagaraComponent>(A);A->SetRootComponent(N);A->AddInstanceComponent(N);N->SetAsset(System);N->SetAutoActivate(false);N->RegisterComponent();N->SetForceSolo(true);
        if(!Burst)
        {
            // Give the source sampler explicit geometry inside the gas volume,
            // independent of template mesh fallback data or preview-only attachments.
            auto* SourceMesh=NewObject<UStaticMeshComponent>(A);A->AddInstanceComponent(SourceMesh);SourceMesh->SetupAttachment(N);
            SourceMesh->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));
            SourceMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);SourceMesh->SetHiddenInGame(true);SourceMesh->RegisterComponent();SourceMesh->SetRelativeLocation(FVector(0,0,35));SourceMesh->SetRelativeScale3D(FVector(.35,.35,.2));
            UNiagaraFunctionLibrary::OverrideSystemUserVariableStaticMeshComponent(N,TEXT("User.StaticMesh"),SourceMesh);
        }
        FApp::SetUseFixedTimeStep(true);FApp::SetFixedDeltaTime(Burst?1./60.:1./30.);
        N->SetAllowScalability(false);N->SetVariableInt(TEXT("User.ResolutionMaxAxis"),96);N->Activate(true);Fire=N;
        auto* C=NewObject<USceneCaptureComponent2D>(A);A->AddInstanceComponent(C);C->RegisterComponent();Camera=C;
        Target.Reset(NewObject<UTextureRenderTarget2D>(GetTransientPackage()));Target->ClearColor=FLinearColor(0,0,0,1);Target->InitCustomFormat(Size,Size,PF_FloatRGBA,true);Target->UpdateResourceImmediate(true);
        C->TextureTarget=Target.Get();C->CaptureSource=SCS_SceneColorHDR;C->PrimitiveRenderMode=ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;C->ShowOnlyActors.Add(A);
        C->bCaptureEveryFrame=false;C->bCaptureOnMovement=false;C->ProjectionType=ECameraProjectionMode::Perspective;C->FOVAngle=35;
        C->SetWorldLocationAndRotation(FVector(0,-700,Burst?0:160),FRotator(0,90,0));C->ShowFlags.SetAtmosphere(false);C->ShowFlags.SetFog(false);C->ShowFlags.SetLighting(false);
        Atlas.SetNumZeroed(Size*Columns*Size*Columns);
        UE_LOG(LogTemp,Display,TEXT("NIAGARA_FIRE_BAKE_BEGIN %s"),*Name);
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self=AsShared()](float){return Self->Step();}));
    }
    bool Step()
    {
        if(!World.IsValid() || !Fire.IsValid() || !Camera.IsValid())return false;
        // Wait for asynchronous Niagara shader compilation, then warm the physical simulation.
        if(!Fire->GetAsset()->IsReadyToRun()){if(++Wait>1800){UE_LOG(LogTemp,Error,TEXT("NIAGARA_FIRE_BAKE shader timeout"));if(Quit)FPlatformMisc::RequestExit(false);return false;}return true;}
        // Let Niagara complete deferred PSO activation and use its normal world tick.
        // The fixed frame step makes both the GPU simulation and the capture repeatable.
        if(!Activated)
        {
            Fire->Activate(true);
            if(!Fire->GetSystemInstanceController().IsValid())return true;
            Fire->SetComponentTickEnabled(true);Activated=true;
        }
        if(Tick++<(Burst?4:100))return true;
        const auto Bounds=Fire->Bounds;const float Distance=FMath::Max(Bounds.BoxExtent.X,Bounds.BoxExtent.Z)*1.18f/FMath::Tan(FMath::DegreesToRadians(17.5f));
        Camera->SetWorldLocation(Bounds.Origin-FVector(0,FMath::Max(500.f,Distance),0));
        Camera->ShowOnlyActors.Reset();Camera->ShowOnlyComponents.Reset();Camera->ShowOnlyComponents.Add(Fire.Get());
        TArray<USceneComponent*> Children;Fire->GetChildrenComponents(true,Children);for(auto* Child:Children)if(auto* Primitive=Cast<UPrimitiveComponent>(Child))Camera->ShowOnlyComponents.Add(Primitive);
        if(ViewCamera.IsValid())ViewCamera->SetActorLocationAndRotation(Camera->GetComponentLocation(),Camera->GetComponentRotation());
        if(!RenderWarmed)
        {
            Camera->CaptureScene();FlushRenderingCommands();if(GShaderCompilingManager)GShaderCompilingManager->FinishAllCompilation();
            Fire->ReinitializeSystem();RenderWarmed=true;Tick=0;return true;
        }
        Camera->CaptureScene();FlushRenderingCommands();TArray<FFloat16Color> Pixels;
        FReadSurfaceDataFlags Flags(RCM_MinMax);Flags.SetLinearToGamma(false);
        Target->GameThread_GetRenderTargetResource()->ReadFloat16Pixels(Pixels,Flags);
        if(Pixels.Num()!=Size*Size){UE_LOG(LogTemp,Error,TEXT("NIAGARA_FIRE_BAKE invalid readback"));return false;}
        float Maximum=0,MaximumAlpha=0;TArray<FColor> Preview;Preview.SetNumUninitialized(Pixels.Num());
        const float BackgroundAlpha=(float(Pixels[0].A)+float(Pixels[Size-1].A)+float(Pixels.Last().A))*(1.f/3.f);
        for(int32 Y=0;Y<Size;++Y)for(int32 X=0;X<Size;++X)
        {
            const auto& In=Pixels[Y*Size+X];const float DensityAlpha=BackgroundAlpha>.5f?1.f-float(In.A):float(In.A);
            const float Radiance=FMath::Max3(float(In.R),float(In.G),float(In.B));
            if(Radiance>.02f)++LitPixels;
            const float Alpha=FMath::Clamp(FMath::Max(DensityAlpha,1.f-FMath::Exp(-Radiance*.35f)),0.f,1.f);
            const FLinearColor Col(float(In.R),float(In.G),float(In.B),Alpha);Maximum=FMath::Max(Maximum,Col.GetMax());MaximumAlpha=FMath::Max(MaximumAlpha,Alpha);
            const FLinearColor Straight=Alpha>.002f?FLinearColor(Col.R/Alpha,Col.G/Alpha,Col.B/Alpha,Alpha):FLinearColor::Transparent;
            Atlas[((Frame/Columns)*Size+Y)*Size*Columns+(Frame%Columns)*Size+X]=FFloat16Color(Straight);
            Preview[Y*Size+X]=FLinearColor(1.f-FMath::Exp(-Col.R),1.f-FMath::Exp(-Col.G),1.f-FMath::Exp(-Col.B),1).ToFColorSRGB();
        }
        LitFrames+=Maximum>.1f;
        if(Frame%8==0)
        {
            const FString Directory=FPaths::ProjectSavedDir()/TEXT("NiagaraFireBake");IFileManager::Get().MakeDirectory(*Directory,true);
            TArray64<uint8> PNG;FImageUtils::PNGCompressImageArray(Size,Size,Preview,PNG);FFileHelper::SaveArrayToFile(PNG,*(Directory/(Name+FString::Printf(TEXT("_%02d.png"),Frame))));
            UE_LOG(LogTemp,Display,TEXT("NIAGARA_FIRE_BAKE_FRAME frame=%d max=%.3f alpha=%.3f bounds=%s"),Frame,Maximum,MaximumAlpha,*Fire->Bounds.ToString());
            if(auto* Instance=Fire->GetSystemInstanceController()->GetSystemInstance_Unsafe())
            {
                UE_LOG(LogTemp,Display,TEXT("NIAGARA_FIRE_BAKE_SIM age=%.3f state=%d world_dt=%.5f paused=%d"),Instance->GetAge(),int32(Instance->GetActualExecutionState()),World->GetDeltaSeconds(),World->IsPaused());
                for(const auto& E:Instance->GetEmitters())UE_LOG(LogTemp,Display,TEXT("NIAGARA_FIRE_BAKE_EMITTER particles=%d state=%d"),E->GetNumParticles(),int32(E->GetExecutionState()));
            }
            if(Frame==16)FScreenshotRequest::RequestScreenshot(Directory/TEXT("main-view.png"),false,false);
        }
        if(++Frame<Frames)return true;
        if(LitFrames<8 || LitPixels<4000){UE_LOG(LogTemp,Error,TEXT("NIAGARA_FIRE_BAKE_EMPTY lit_frames=%d lit_pixels=%d"),LitFrames,LitPixels);Actor->Destroy();if(Quit)FPlatformMisc::RequestExit(false);return false;}
        const FString PackageName=TEXT("/Game/RobotDuel/NiagaraFire/")+Name;
        auto* Texture=NewObject<UTexture2D>(CreatePackage(*PackageName),*Name,RF_Public|RF_Standalone);
        Texture->Source.Init(Size*Columns,Size*Columns,1,1,TSF_RGBA16F,reinterpret_cast<const uint8*>(Atlas.GetData()));Texture->SRGB=false;Texture->CompressionSettings=TC_HDR;
        Texture->MipGenSettings=TMGS_NoMipmaps;Texture->LODGroup=TEXTUREGROUP_Effects;Texture->AddressX=Texture->AddressY=TA_Clamp;Texture->PostEditChange();FAssetRegistryModule::AssetCreated(Texture);Texture->GetPackage()->MarkPackageDirty();
        FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;UPackage::SavePackage(Texture->GetPackage(),Texture,*FPackageName::LongPackageNameToFilename(PackageName,FPackageName::GetAssetPackageExtension()),Args);
        Actor->Destroy();Target.Reset();UE_LOG(LogTemp,Display,TEXT("NIAGARA_FIRE_BAKE_COMPLETE %s frames=%d"),*PackageName,Frame);if(Quit)FPlatformMisc::RequestExit(false);return false;
    }
};
void Run(const TArray<FString>& Args,UWorld* World){if(World)MakeShared<FFireBake>()->Start(World,Args);}
FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.NiagaraFireBake"),TEXT("Bake local physical gas fire to an HDR sprite atlas. [burst] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
