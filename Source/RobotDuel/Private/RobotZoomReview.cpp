// Actual engine key states, camera projection, input contexts and a real refit.
#include "RobotAimZoom.h"
#include "RobotPlayerController.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerInput.h"
#include "GameFramework/InputSettings.h"
#include "InputKeyEventArgs.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "Kismet/GameplayStatics.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
 struct FZoomReview
 {
  TWeakObjectPtr<UWorld> World;TWeakObjectPtr<ACameraActor> Camera,SecondCamera;
  int32 Phase=0,Passed=0,Failed=0,Captured=-1;bool Capture=false,Quit=false;
  double Ready=0,Started=0;FString Dir;FVector Point,Right,RayOrigin,RayDirection;FTransform Pose;
  float NormalSpan=0;FIntPoint Size;
  ARobotPlayerController* PC()const{return Cast<ARobotPlayerController>(World->GetFirstPlayerController());}
  ARobotDuelGameMode* G()const{return World->GetAuthGameMode<ARobotDuelGameMode>();}
  APlayerCameraManager* M()const{return PC()->PlayerCameraManager.Get();}
  void Check(bool Good,const TCHAR* Label){Good?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("ZOOM_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Label);}
  void Key(const FKey& K,bool Down)
  {
   PC()->InputKey(FInputKeyEventArgs(World->GetGameViewport()->Viewport,FInputDeviceId::CreateFromInternalId(0),K,Down?IE_Pressed:IE_Released,FPlatformTime::Cycles64()));
   PC()->PlayerInput->ProcessInputStack(TArray<UInputComponent*>(),1.f/60.f,World->IsPaused());
  }
  void Frames(int32 N,float Dt=1.f/60.f){for(int32 I=0;I<N;++I){FRobotAimZoom::ReviewStep(*PC(),Dt);M()->UpdateCamera(Dt);}}
  void Release(){Key(EKeys::LeftShift,false);Key(EKeys::RightShift,false);Key(EKeys::ThumbMouseButton,false);Frames(45);}
  void Reset(){Release();FRobotAimZoom::Reset(*PC());M()->UpdateCamera(.016f);}
  float Span()
  {FVector2D A,B;PC()->ProjectWorldLocationToScreen(Point-Right*200,A);PC()->ProjectWorldLocationToScreen(Point+Right*200,B);return FVector2D::Distance(A,B);}
  void Quiet()
  {
   G()->SetActorTickEnabled(false);if(G()->War)G()->War->SetActorTickEnabled(false);PC()->SetActorTickEnabled(false);
   for(ARobotPawn* R:G()->Robots)if(R){R->SetActorTickEnabled(false);if(auto* C=R->GetController())C->SetActorTickEnabled(false);if(auto* Mod=URobotModuleComponent::Of(R))Mod->SetComponentTickEnabled(false);}
  }
  bool Tick()
  {
   if(!World.IsValid() || !G() || !PC())return false;
   const double Now=FPlatformTime::Seconds();if(Now<Ready)return true;
   if(Now-Started>80.){Check(false,TEXT("zoom review finishes within its real-time budget"));return End();}
   if(Capture && Phase>=1 && Phase<=3 && Captured!=Phase)
   {
    const TCHAR* Name=Phase==1?TEXT("01-normal"):Phase==2?TEXT("02-optical-2.5x"):TEXT("03-optical-6x");
    FScreenshotRequest::RequestScreenshot(Dir/(FString(Name)+TEXT(".png")),false,false);Captured=Phase;Ready=Now+.2;return true;
   }
   if(Phase==0)
   {
    G()->EnterMenu();G()->SetMode(ERobotMatchMode::VsAI);G()->SetMapChoice(0);G()->StartMatch();
    G()->Perk.bOpen=false;PC()->NetPerk.bOpen=false;G()->State=ERobotMatchState::Fight;G()->MatchTime=10.f;URobotCombatSubsystem::Get(World.Get())->bFighting=true;Quiet();
    ARobotPawn* Target=G()->Robots[1];Target->Place(FVector2D(0,0),PI);
    Camera=World->SpawnActor<ACameraActor>();Camera->GetCameraComponent()->SetFieldOfView(70.f);Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
    Point=Target->TorsoPos();const FVector Eye=Point+FVector(-2800,0,400);Camera->SetActorLocationAndRotation(Eye,(Point-Eye).Rotation());
    PC()->SetViewTarget(Camera.Get());PC()->CrosshairRobot=Target;PC()->bAimOnEnemy=true;PC()->AimPoint=Point;M()->UpdateCamera(.016f);
    Right=Camera->GetActorRightVector();PC()->GetViewportSize(Size.X,Size.Y);Pose=Camera->GetTransform();
    PC()->DeprojectScreenPositionToWorld(Size.X*.5f,Size.Y*.5f,RayOrigin,RayDirection);NormalSpan=Span();
    Check(NormalSpan>10.f && FMath::IsNearlyEqual(M()->GetFOVAngle(),70.f,.01f),TEXT("unzoomed view uses the real 70-degree camera projection"));
    Phase=1;Ready=Now+.3;return true;
   }
   if(Phase==1)
   {
    Key(EKeys::LeftShift,true);Check(FRobotAimZoom::Held(*PC()),TEXT("default Left Shift mapping reads the actual engine key state"));
    Frames(1);Check(FRobotAimZoom::Magnification(*PC())>1.f && FRobotAimZoom::Magnification(*PC())<1.2f,TEXT("zoom starts smoothly instead of snapping to its final FOV"));
    Frames(35);Check(FMath::IsNearlyEqual(FRobotAimZoom::Magnification(*PC()),2.5f,.002f),TEXT("held Shift settles at the default 2.5x optical magnification"));
    Check(FMath::IsNearlyEqual(Span()/NormalSpan,2.5f,.01f),TEXT("actual projected world detail grows 2.5 times without a digital crop"));
    FVector O,D;PC()->DeprojectScreenPositionToWorld(Size.X*.5f,Size.Y*.5f,O,D);
    Check(Pose.Equals(Camera->GetTransform(),.001f) && O.Equals(RayOrigin,.02f) && D.Equals(RayDirection,.0001f),TEXT("zoom preserves camera pose and the center aiming ray"));
    FIntPoint Current;PC()->GetViewportSize(Current.X,Current.Y);Check(Current==Size,TEXT("viewport and HUD dimensions are unchanged"));
    Check(FMath::IsNearlyEqual(FRobotAimZoom::MouseScale(*PC())*Span()/NormalSpan,1.f,.01f),TEXT("look sensitivity compensates the measured screen-space magnification"));
    Phase=2;Ready=Now+.35;return true;
   }
   if(Phase==2)
   {
    Check(FRobotAimZoom::Active(*PC()),TEXT("the zoom gesture consumes wheel input before spectator distance or speed controls"));
    FRobotAimZoom::ReviewStep(*PC(),.016f,true,1);Frames(30);Check(FMath::IsNearlyEqual(FRobotAimZoom::Magnification(*PC()),3.f,.002f),TEXT("Shift plus wheel advances to the next clean optical level"));
    for(int32 I=0;I<10;++I)FRobotAimZoom::ReviewStep(*PC(),.016f,true,1);Frames(35);
    Check(FMath::IsNearlyEqual(FRobotAimZoom::Magnification(*PC()),6.f,.002f),TEXT("zoom is bounded at 6x"));
    Phase=3;Ready=Now+.35;return true;
   }
   if(Phase==3)
   {
    Key(EKeys::LeftShift,false);Frames(1);Check(FRobotAimZoom::Magnification(*PC())>1.f,TEXT("release eases back out rather than popping"));
    Frames(45);Check(FMath::IsNearlyEqual(M()->GetFOVAngle(),70.f,.01f) && M()->GetLockedFOV()<=0.f,TEXT("release restores the original camera FOV and removes our override"));
    Reset();Key(EKeys::LeftShift,true);Frames(5,1.f/30.f);const float At30=FRobotAimZoom::Magnification(*PC());
    Reset();Key(EKeys::LeftShift,true);Frames(24,1.f/144.f);Check(FMath::IsNearlyEqual(At30,FRobotAimZoom::Magnification(*PC()),.0003f),TEXT("30 and 144 FPS produce the same intermediate zoom curve"));
    Reset();Key(EKeys::RightShift,true);Frames(35);Check(FMath::IsNearlyEqual(FRobotAimZoom::Magnification(*PC()),2.5f,.002f),TEXT("Right Shift is also bound by default"));
    PC()->bSettingsOpen=true;FRobotAimZoom::ReviewStep(*PC(),.016f);M()->UpdateCamera(.016f);
    Check(FRobotAimZoom::Magnification(*PC())==1.f && FMath::IsNearlyEqual(M()->GetFOVAngle(),70.f,.01f),TEXT("settings immediately restore the normal lens"));
    PC()->bSettingsOpen=false;Frames(35);Check(FRobotAimZoom::Magnification(*PC())==1.f,TEXT("closing an interface cannot leave zoom stuck on a held key"));
    Reset();Key(EKeys::LeftShift,true);Frames(35);FRobotAimZoom::ReviewStep(*PC(),.016f,false);Frames(20);
    Check(FRobotAimZoom::Magnification(*PC())==1.f,TEXT("lost focus cancels zoom and requires a fresh press"));
    Reset();G()->State=ERobotMatchState::Menu;Key(EKeys::LeftShift,true);Frames(35);Check(FRobotAimZoom::Magnification(*PC())==1.f,TEXT("Shift used in the menu never zooms the menu backdrop"));G()->State=ERobotMatchState::Fight;
    Reset();M()->SetFOV(55.f);Key(EKeys::LeftShift,true);Frames(35);Release();
    Check(FMath::IsNearlyEqual(M()->GetLockedFOV(),55.f,.01f),TEXT("an existing camera FOV override is restored after zoom"));M()->UnlockFOV();Reset();
    auto* Settings=GetMutableDefault<UInputSettings>();TArray<FInputActionKeyMapping> Original;Settings->GetActionMappingByName(TEXT("RobotZoom"),Original);
    for(const auto& B:Original)Settings->RemoveActionMapping(B,false);
    const FInputActionKeyMapping Remapped(TEXT("RobotZoom"),EKeys::ThumbMouseButton);Settings->AddActionMapping(Remapped,false);
    Key(EKeys::LeftShift,true);Check(!FRobotAimZoom::Held(*PC()),TEXT("remapping the action removes the old Shift binding"));
    Key(EKeys::ThumbMouseButton,true);Frames(35);Check(FRobotAimZoom::Magnification(*PC())>2.49f,TEXT("zoom follows a remapped engine input action"));
    Reset();Settings->RemoveActionMapping(Remapped,false);for(const auto& B:Original)Settings->AddActionMapping(B,false);
    Phase=4;Ready=Now+.2;return true;
   }
   if(Phase==4)
   {
    SecondCamera=World->SpawnActor<ACameraActor>();SecondCamera->GetCameraComponent()->SetFieldOfView(62.f);SecondCamera->SetActorTransform(Pose);
    G()->Mode=ERobotMatchMode::Watch;PC()->SetViewTarget(SecondCamera.Get());Key(EKeys::LeftShift,true);Frames(35);
    const float Expected=FMath::RadiansToDegrees(2.f*FMath::Atan(FMath::Tan(FMath::DegreesToRadians(31.f))/2.5f));
    Check(FMath::IsNearlyEqual(M()->GetFOVAngle(),Expected,.02f),TEXT("spectator cameras use their own base lens rather than the robot's FOV"));
    if(!G()->IsOnlineHost()){UGameplayStatics::SetGamePaused(World.Get(),true);Frames(35);Check(FRobotAimZoom::Magnification(*PC())>2.49f,TEXT("optical inspection remains responsive while the simulation is paused"));UGameplayStatics::SetGamePaused(World.Get(),false);}
    Release();Check(FMath::IsNearlyEqual(M()->GetFOVAngle(),62.f,.01f),TEXT("spectator release returns to its 62-degree lens"));
    Reset();G()->EnterMenu();G()->SetMode(ERobotMatchMode::VsAI);G()->SetMapChoice(1);G()->StartMatch();G()->State=ERobotMatchState::Fight;G()->MatchTime=10;Quiet();PC()->SetViewTarget(PC()->GetPawn());M()->UpdateCamera(.016f);
    Key(EKeys::LeftShift,true);Frames(35);ARobotPawn* Before=Cast<ARobotPawn>(PC()->GetPawn());G()->War->Economy(0).Credits=10000;Before->bSafe=true;
    const auto Q=G()->War->Buy(0,FWarItem::Gun(TEXT("armR"),TEXT("mg")));G()->Tick(.001f);Frames(20);
    Check(Q.bOk && PC()->GetPawn()!=Before && FRobotAimZoom::Magnification(*PC())>2.49f,TEXT("a real shop refit preserves held zoom on the replacement robot"));
    G()->War->bShopOpen=true;FRobotAimZoom::ReviewStep(*PC(),.016f);Check(FRobotAimZoom::Magnification(*PC())==1.f,TEXT("opening a shop releases the zoom override"));
    G()->War->bShopOpen=false;Reset();return End();
   }
   return true;
  }
  bool End()
  {
   if(PC()){Release();FRobotAimZoom::Reset(*PC());}
   UE_LOG(LogTemp,Display,TEXT("ZOOM_TEST_COMPLETE passed=%d failed=%d online=%d"),Passed,Failed,G() && G()->IsOnlineHost());
   if(Quit)FPlatformMisc::RequestExit(false);return false;
  }
 };
 void Run(const TArray<FString>& Args,UWorld* W)
 {
  if(!W)return;auto T=MakeShared<FZoomReview>();T->World=W;T->Capture=Args.Contains(TEXT("capture"));T->Quit=Args.Contains(TEXT("quit"));T->Started=FPlatformTime::Seconds();T->Ready=T->Started+.4;T->Dir=FPaths::ProjectSavedDir()/TEXT("AimZoomReview");IFileManager::Get().MakeDirectory(*T->Dir,true);
  FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float){return T->Tick();}));
 }
 FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.ZoomReview"),TEXT("Optical zoom, native input, projection, UI/focus gates, frame rates, remapping and refits. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
