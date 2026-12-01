#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotProjectile.h"
#include "RobotCombat.h"
#include "RobotFx.h"
#include "RobotArt.h"
#include "RobotTracerArt.h"
#include "RobotTracerVisual.h"
#include "Materials/Material.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Engine/Canvas.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
struct FTracerReview:TSharedFromThis<FTracerReview>
{
    TWeakObjectPtr<UWorld> World;TWeakObjectPtr<ACameraActor> Camera;TWeakObjectPtr<UStaticMeshComponent> Backdrop;
    TArray<TWeakObjectPtr<ARobotProjectile>> Rounds;int32 Phase=0,Pass=0,Fail=0;double At=0;bool Capture=false,Quit=false;
    void Check(bool Good,const TCHAR* Name){Good?++Pass:++Fail;UE_LOG(LogTemp,Display,TEXT("TRACER_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Name);}
    ARobotDuelGameMode* G()const{return World->GetAuthGameMode<ARobotDuelGameMode>();}
    void Start(UWorld* W,const TArray<FString>& Args)
    {
        World=W;Capture=Args.Contains(TEXT("capture"));Quit=Args.Contains(TEXT("quit"));G()->EnterMenu();G()->SetMapChoice(0);G()->SetMode(ERobotMatchMode::Watch);G()->StartMatch();G()->FinishPerks();G()->State=ERobotMatchState::Fight;G()->SetActorTickEnabled(false);
        for(ARobotPawn* R:G()->Robots){R->SetActorTickEnabled(false);R->SetActorHiddenInGame(true);R->Place(FVector2D(-12000,12000),0);if(auto* C=R->GetController())C->SetActorTickEnabled(false);}
        auto* Combat=URobotCombatSubsystem::Get(W);Combat->bFighting=true;ARobotFxHost::Get(W)->Clear();
        const FVector Tip(0,0,10000),Eye(0,-7000,10000),Velocity(600,20,0);
        bool Footprint=true,Finite=true;for(float Fov:{25.f,70.f})for(int32 Width:{640,1280,1920})for(float Range:{25.f,70.f,150.f})
        {
            const auto T=RobotTracerVisual::Sample(Tip,Velocity,FVector(0,-Range*100,10000),FVector::UpVector,Fov,Width,.01f,20,600,.65f);
            const float Pixel=Range*2.f*FMath::Tan(FMath::DegreesToRadians(Fov*.5f))/Width;
            Footprint&=T.Width/Pixel>=FMath::Min(2.39f,.45f/Pixel)-.001f;Finite&=T.Length<=4.51f && T.Width<=.45f && T.Opacity>0 && T.Opacity<=.95f;
        }
        Check(Footprint,TEXT("finite traces retain coverage across range, zoom and render resolutions"));Check(Finite,TEXT("contrast and streak extent stay bounded"));
        const auto Normal=RobotTracerVisual::Sample(Tip,Velocity,Eye,FVector::UpVector,70,1280,.01f,20,600,.65f);
        const auto Zoom=RobotTracerVisual::Sample(Tip,Velocity,Eye,FVector::UpVector,25,1280,.01f,20,600,.65f);
        Check(Zoom.Opacity>Normal.Opacity && Zoom.Width<Normal.Width,TEXT("zoom improves contrast while reducing world-space thickness"));
        const auto EndOn=RobotTracerVisual::Sample(Tip,FVector(0,600,0),Eye,FVector::UpVector,25,1280,.01f,20,600,.65f);
        Check(EndOn.Length>0 && EndOn.Along.IsNormalized() && EndOn.Across.IsNormalized(),TEXT("end-on bullets retain a valid readable head"));
        const auto Off=RobotTracerVisual::Sample(Tip,Velocity,Eye,FVector::UpVector,25,1280,.01f,20,600,0);
        Check(Off.Opacity==0,TEXT("zero visibility suppresses the visual without changing flight"));
        FRobotShot Shot;Shot.Def=Combat->Data().Weapons.FindChecked(TEXT("mg"));Shot.Def.Speed=600;Shot.Damage=Shot.Def.Damage;Shot.Pen=Shot.Def.Pen;
        auto* A=Combat->SpawnProjectile(G()->Robots[0],Shot,FVector(-5000,-16000,1500),FVector(1,.2,.04).GetSafeNormal());
        auto* B=Combat->SpawnProjectile(G()->Robots[0],Shot,FVector(-5000,-16000,1500),FVector(1,.2,.04).GetSafeNormal());
        auto* Visibility=IConsoleManager::Get().FindConsoleVariable(TEXT("rd.BulletTraceVisibility"));const float Original=Visibility->GetFloat();
        bool Same=A && B;if(Same)for(int32 I=0;I<10;++I){Visibility->Set(0.f,ECVF_SetByConsole);A->Tick(.01f);Visibility->Set(1.f,ECVF_SetByConsole);B->Tick(.01f);Same&=A->GetActorLocation().Equals(B->GetActorLocation(),.001f) && A->Vel.Equals(B->Vel,.0001f);}
        Visibility->Set(Original,ECVF_SetByConsole);Check(Same,TEXT("native flight is identical with tracer rendering disabled and fully visible"));
        Check(RobotTracerArt::Material() && RobotTracerArt::Material()->GetMaterial()->TranslucencyPass==MTP_AfterDOF,TEXT("traces draw after focus blur so zoom cannot erase them"));
        Check(A && !A->Mesh->GetStaticMesh() && A->Glow->GetStaticMesh()==FRobotShapes::Plane(),TEXT("the visual is a child quad and the actor flight point is unchanged"));
        if(A)A->Destroy();if(B)B->Destroy();
        auto* PC=W->GetFirstPlayerController();PC->Possess(G()->Robots[0]);PC->SetActorTickEnabled(false);PC->GetHUD()->bShowHUD=false;
        auto* Cam=W->SpawnActor<ACameraActor>();Camera=Cam;Cam->SetActorLocationAndRotation(Eye,FRotator(0,90,0));PC->SetViewTarget(Cam);
        auto* Prop=W->SpawnActor<AActor>();auto* Box=NewObject<UStaticMeshComponent>(Prop);Prop->SetRootComponent(Box);Prop->AddInstanceComponent(Box);Box->SetStaticMesh(FRobotShapes::Cube());Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);Box->RegisterComponent();Box->SetWorldLocation(FVector(0,600,10000));Box->SetWorldScale3D(FVector(120,.1,80));Backdrop=Box;
        At=FPlatformTime::Seconds()+2.;FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self=AsShared()](float){return Self->Step();}));
    }
    bool Step()
    {
        if(!World.IsValid())return false;const double Now=FPlatformTime::Seconds();if(Now<At)return true;
        if(Phase<6)
        {
            for(auto& R:Rounds)if(R.IsValid())R->Destroy();Rounds.Reset();
            const FLinearColor Colors[]={FLinearColor(.035f,.04f,.045f),FLinearColor(.82f,.82f,.8f),FLinearColor(.08f,.2f,.045f)};
            Backdrop->SetMaterial(0,FRobotArt::Surface(Backdrop.Get(),FRobotSurface(Colors[Phase/2],0.f,.95f)));
            const float Fov=Phase%2?25.f:70.f;Camera->GetCameraComponent()->SetFieldOfView(Fov);
            if(auto* PC=World->GetFirstPlayerController();PC && PC->PlayerCameraManager){PC->PlayerCameraManager->SetFOV(Fov);PC->PlayerCameraManager->UpdateCamera(.001f);}
            auto* Combat=URobotCombatSubsystem::Get(World.Get());FRobotShot Shot;Shot.Def=Combat->Data().Weapons.FindChecked(TEXT("mg"));Shot.Def.Speed=600;Shot.Damage=Shot.Def.Damage;Shot.Pen=Shot.Def.Pen;
            for(int32 I=0;I<6;++I)
            {
                const FVector Dir=I<3?FVector(0,1,0):FVector(.8,.5,.04).GetSafeNormal();const FVector Goal((I%3-1)*220,0,10000+(I<3?-120:120));
                auto* P=Combat->SpawnProjectile(G()->Robots[0],Shot,Goal-Dir*1200,Dir);P->Tick(.02f);P->SetActorTickEnabled(false);Rounds.Add(P);
                if(I==0 || I==3)
                {
                    auto* PC=World->GetFirstPlayerController();FVector Eye;FRotator View;PC->GetPlayerViewPoint(Eye,View);FVector2D Screen;const bool OnScreen=PC->ProjectWorldLocationToScreen(P->GetActorLocation(),Screen);
                    UE_LOG(LogTemp,Display,TEXT("TRACER_FIXTURE case=%d round=%d alive=%d visible=%d eye=%s tip=%s quad=%s scale=%s opacity=%.3f on_screen=%d screen=%s"),Phase,I,!P->IsActorBeingDestroyed(),P->Glow->IsVisible(),*Eye.ToString(),*P->GetActorLocation().ToString(),*P->Glow->GetComponentLocation().ToString(),*P->Glow->GetComponentScale().ToString(),P->Glow->GetCustomPrimitiveData().Data.IsValidIndex(3)?P->Glow->GetCustomPrimitiveData().Data[3]:-1.f,OnScreen,*Screen.ToString());
                }
            }
            At=Now+1.;Phase+=10;return true;
        }
        if(Phase>=10 && Phase<16)
        {
            const int32 Case=Phase-10;const TCHAR* Backgrounds[]={TEXT("dark"),TEXT("daylight"),TEXT("grass")};
            if(Capture){const FString Dir=FPaths::ProjectSavedDir()/TEXT("TracerReview");IFileManager::Get().MakeDirectory(*Dir,true);FScreenshotRequest::RequestScreenshot(Dir/FString::Printf(TEXT("%s-%s.png"),Backgrounds[Case/2],Case%2?TEXT("zoom"):TEXT("normal")),false,false);}
            Phase=Case+1;At=Now+.35;return true;
        }
        UE_LOG(LogTemp,Display,TEXT("TRACER_TEST_COMPLETE passed=%d failed=%d"),Pass,Fail);if(Quit)FPlatformMisc::RequestExit(false);return false;
    }
};
void Run(const TArray<FString>& Args,UWorld* W){if(W)MakeShared<FTracerReview>()->Start(W,Args);}
FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.TracerReview"),TEXT("Native flight and dark/daylight/grass normal/zoom tracer review. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
