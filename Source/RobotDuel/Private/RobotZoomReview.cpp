// Actual engine key states, camera projection, input contexts and a real refit.
#include "RobotAimZoom.h"
#include "RobotPlayerController.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "RobotCockpit.h"
#include "RobotVideoSettings.h"
#include "RobotDuelData.h"
#include "RobotZoomWeaponView.h"
#include "Components/StaticMeshComponent.h"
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
  float NormalSpan=0;FIntPoint Size;int32 SavedZoomLevels=1;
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
    // The hold checks need the default single level, whatever the pilot saved; End() puts it back without saving.
    SavedZoomLevels=FRobotVideo::Get().ZoomLevels;FRobotVideo::Get().ZoomLevels=1;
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
    // Zoom levels 2 and 3: each fresh press steps the lens; the press after the last level returns to normal.
    auto& Video=FRobotVideo::Get();
    auto Press=[this](const FKey& K){Key(K,true);Frames(2);Key(K,false);Frames(40);};
    auto At=[this](int32 Want,float Mag){return FRobotAimZoom::CycleStep(*PC())==Want && FMath::IsNearlyEqual(FRobotAimZoom::Magnification(*PC()),Mag,.002f);};
    auto Normal=[this]{return !FRobotAimZoom::Active(*PC()) && FRobotAimZoom::Magnification(*PC())==1.f && FMath::IsNearlyEqual(M()->GetFOVAngle(),70.f,.01f) && M()->GetLockedFOV()<=0.f;};
    Reset();Video.ZoomLevels=3;Frames(1);
    Press(EKeys::LeftShift);Check(FRobotAimZoom::Active(*PC()) && At(1,2.5f),TEXT("3 levels: the first press settles at 2.5x and stays after the key is released"));
    Press(EKeys::LeftShift);Check(At(2,4.f),TEXT("3 levels: the second press steps to 4x"));
    Press(EKeys::LeftShift);Check(At(3,6.f) && FMath::IsNearlyEqual(Span()/NormalSpan,6.f,.02f),TEXT("3 levels: the third press steps to a real 6x projection"));
    Press(EKeys::LeftShift);Check(Normal(),TEXT("3 levels: the press after the last level restores the normal lens and removes our override"));
    Key(EKeys::LeftShift,true);Frames(40);Check(At(1,2.5f),TEXT("the step changes on the press, not on the release"));
    Frames(40);Check(At(1,2.5f),TEXT("holding the key does not repeat the step"));Key(EKeys::LeftShift,false);Frames(5);
    FRobotAimZoom::ReviewStep(*PC(),.016f,true,1);Frames(40);Check(At(2,4.f),TEXT("the wheel moves to the next chosen level"));
    for(int32 I=0;I<5;++I)FRobotAimZoom::ReviewStep(*PC(),.016f,true,1);Frames(40);Check(At(3,6.f),TEXT("the wheel stops at the last chosen level"));
    for(int32 I=0;I<5;++I)FRobotAimZoom::ReviewStep(*PC(),.016f,true,-1);Frames(40);Check(At(1,2.5f),TEXT("the wheel stops at the first level and never leaves the zoom"));
    Check(FRobotAimZoom::Active(*PC()),TEXT("a stepped zoom consumes the wheel before spectator distance or speed controls"));
    PC()->bSettingsOpen=true;FRobotAimZoom::ReviewStep(*PC(),.016f);M()->UpdateCamera(.016f);
    Check(FRobotAimZoom::Magnification(*PC())==1.f && FRobotAimZoom::CycleStep(*PC())==0,TEXT("settings return a stepped zoom to the normal lens at once"));
    PC()->bSettingsOpen=false;Frames(35);Check(Normal(),TEXT("closing an interface does not bring the old level back"));
    Press(EKeys::LeftShift);Check(At(1,2.5f),TEXT("after an interface the next press starts again at the first level"));
    FRobotAimZoom::ReviewStep(*PC(),.016f,false);Frames(20);Check(Normal(),TEXT("lost focus returns a stepped zoom to the normal lens"));
    Press(EKeys::RightShift);Check(At(1,2.5f),TEXT("Right Shift steps the levels too"));
    Reset();Check(Normal(),TEXT("a zoom reset clears the step"));
    Video.ZoomLevels=2;Frames(1);
    Press(EKeys::LeftShift);Check(At(1,2.5f),TEXT("2 levels: the first press settles at 2.5x"));
    Press(EKeys::LeftShift);Check(At(2,4.f),TEXT("2 levels: the second press steps to 4x"));
    Press(EKeys::LeftShift);Check(Normal(),TEXT("2 levels: the third press restores the normal lens"));
    Video.ZoomLevels=1;Reset();Key(EKeys::LeftShift,true);Frames(35);
    Check(FMath::IsNearlyEqual(FRobotAimZoom::Magnification(*PC()),2.5f,.002f) && FRobotAimZoom::CycleStep(*PC())==0,TEXT("back on 1 level the key holds the zoom again"));
    Key(EKeys::LeftShift,false);Frames(45);Check(Normal(),TEXT("back on 1 level releasing the key ends the zoom"));
    Reset();
    Phase=5;Ready=Now+.2;return true;
   }
   if(Phase==5)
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
   FRobotVideo::Get().ZoomLevels=SavedZoomLevels;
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

 // Actual installed meshes, actual camera first-person projection, every frame,
 // both player views and every optical level. Captures are for rendered review;
 // projected bounds alone are deliberately not claimed as pixel acceptance.
 struct FZoomWeaponReview
 {
  TWeakObjectPtr<UWorld> World;
  TArray<FRobotLoadout> Frames;
  int32 Index=-1,View=0,Phase=0,Level=0,Passed=0,Failed=0;
  bool Capture=false,Quit=false,OldCockpit=false,OldCustom=false;
  float OldMotion=1.f;int32 OldZoomLevels=1;
  double Ready=0,Started=0;
  FString Dir;
  TArray<FTransform> Muzzles;
  FTransform CameraPose;
  static constexpr float Levels[]={1.5f,2.f,2.5f,3.f,4.f,6.f};
  ARobotPlayerController* PC()const{return Cast<ARobotPlayerController>(World->GetFirstPlayerController());}
  ARobotDuelGameMode* G()const{return World->GetAuthGameMode<ARobotDuelGameMode>();}
  ARobotPawn* P()const{return Cast<ARobotPawn>(PC()->GetPawn());}
  APlayerCameraManager* M()const{return PC()->PlayerCameraManager.Get();}
  void Check(bool Good,const FString& Label){Good?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("ZOOM_WEAPON %s: %s %s"),Good?TEXT("PASS"):TEXT("FAIL"),*Frames[Index].Chassis,*Label);}
  void Key(bool Down)
  {
   PC()->InputKey(FInputKeyEventArgs(World->GetGameViewport()->Viewport,FInputDeviceId::CreateFromInternalId(0),EKeys::LeftShift,Down?IE_Pressed:IE_Released,FPlatformTime::Cycles64()));
   PC()->PlayerInput->ProcessInputStack(TArray<UInputComponent*>(),1.f/60.f,false);
  }
  void Steps(int32 Count){for(int32 I=0;I<Count;++I){FRobotAimZoom::ReviewStep(*PC(),1.f/60.f);M()->UpdateCamera(1.f/60.f);}}
  TArray<UStaticMeshComponent*> Copies()const
  {
   TArray<UStaticMeshComponent*> Out;
   if(P()){TInlineComponentArray<UStaticMeshComponent*> Meshes;P()->GetComponents(Meshes);for(auto* Mesh:Meshes)if(Mesh->ComponentHasTag(TEXT("RobotZoomReference")))Out.Add(Mesh);}
   return Out;
  }
  void Shot(const FString& Suffix)
  {
   if(Capture)FScreenshotRequest::RequestScreenshot(Dir/FString::Printf(TEXT("%02d-%s-%s-%s.png"),Index,*Frames[Index].Chassis,View?TEXT("cockpit"):TEXT("chase"),*Suffix),false,false);
  }
  void Inspect()
  {
   const FString Context=FString::Printf(TEXT("%s %.1fx"),View?TEXT("cockpit"):TEXT("chase"),Levels[Level]);
   Check(FMath::IsNearlyEqual(FRobotAimZoom::Magnification(*PC()),Levels[Level],.003f),Context+TEXT(" optical lens reaches chosen level"));
   const FMinimalViewInfo& POV=M()->GetCameraCacheView();
   Check(POV.bUseFirstPersonParameters,Context+TEXT(" renderer uses separate weapon projection"));
   Check(FTransform(POV.Rotation,POV.Location).Equals(CameraPose,.05f),Context+TEXT(" camera pose stays fixed"));
   int32 W=0,H=0;PC()->GetViewportSize(W,H);
   const auto Refs=Copies();
   Check(Refs.Num()>0,Context+TEXT(" installed arms and gun surfaces exist as local references"));
   bool OnScreen=false,Mirrors=true,NoCollision=true;
   for(auto* Ref:Refs)
   {
    auto* Source=Cast<UStaticMeshComponent>(Ref->GetAttachParent());
    Mirrors&=Source && Ref->GetStaticMesh()==Source->GetStaticMesh() && Ref->GetComponentTransform().Equals(Source->GetComponentTransform(),.01f);
    NoCollision&=Ref->GetCollisionEnabled()==ECollisionEnabled::NoCollision && Ref->bOnlyOwnerSee && !Ref->CastShadow && P()->ZoneOf(Ref)==nullptr;
    if(Source)for(int32 Slot=0;Slot<Source->GetNumMaterials();++Slot)Mirrors&=Ref->GetMaterial(Slot)==Source->GetMaterial(Slot);
    if(Ref->IsVisible() && !Ref->bHiddenInGame)
    {
     const FBox Box=Ref->Bounds.GetBox();
     for(int32 Corner=0;Corner<8;++Corner)
     {
      const FVector Point((Corner&1)?Box.Max.X:Box.Min.X,(Corner&2)?Box.Max.Y:Box.Min.Y,(Corner&4)?Box.Max.Z:Box.Min.Z);
      FVector2D At;
      OnScreen|=PC()->ProjectWorldLocationToScreen(POV.TransformWorldToFirstPerson(Point,false),At) && At.X>0 && At.X<W && At.Y>H*.45f && At.Y<H;
     }
    }
   }
   Check(OnScreen,Context+TEXT(" real weapon surface bounds intersect the lower picture"));
   int32 FunctionalGuns=0;
   for(const FRobotWeapon& Gun:P()->Weapons)
   {
    const FRobotPart* Part=P()->Part(Gun.PartKey);
    const FRobotPart* Arm=P()->Part(FName(*Gun.Fit.Slot));
    if(Gun.Group=='S' || !Part || Part->bDetached || Part->bDestroyed || !Arm || Arm->bDetached || Arm->bDestroyed)continue;
    ++FunctionalGuns;bool GunOnScreen=false;
    for(auto* Ref:Refs)
    {
     auto* Source=Cast<UStaticMeshComponent>(Ref->GetAttachParent());
     if(!Part->Meshes.Contains(Source) || !Ref->IsVisible() || Ref->bHiddenInGame)continue;
     const FBox Box=Ref->Bounds.GetBox();
     for(int32 Corner=0;Corner<8;++Corner)
     {
      const FVector Point((Corner&1)?Box.Max.X:Box.Min.X,(Corner&2)?Box.Max.Y:Box.Min.Y,(Corner&4)?Box.Max.Z:Box.Min.Z);
      FVector2D At;
      GunOnScreen|=PC()->ProjectWorldLocationToScreen(POV.TransformWorldToFirstPerson(Point,false),At) && At.X>0 && At.X<W && At.Y>H*.45f && At.Y<H;
     }
    }
    Check(GunOnScreen,Context+TEXT(" actual ")+Gun.Fit.Slot+TEXT(" gun surface bounds intersect the lower picture independently of the arm"));
   }
   Check(FunctionalGuns==2,Context+TEXT(" both fitted arm guns participate in the visibility test"));
   Check(Mirrors,Context+TEXT(" references preserve source transforms meshes and live materials"));
   Check(NoCollision,Context+TEXT(" references are owner-only and cannot take hits or cast extra shadows"));
   bool SameMuzzles=Muzzles.Num()==P()->Weapons.Num();
   for(int32 I=0;I<Muzzles.Num() && I<P()->Weapons.Num();++I)
    if(P()->Weapons[I].Muzzle)SameMuzzles&=Muzzles[I].Equals(P()->Weapons[I].Muzzle->GetComponentTransform(),.01f);
   Check(SameMuzzles,Context+TEXT(" original ballistic muzzle transforms stay unchanged"));
   Shot(FString::Printf(TEXT("%.1fx-reference"),Levels[Level]));
  }
  bool Tick()
  {
   if(!World.IsValid() || !G() || !PC())return false;
   const double Now=FPlatformTime::Seconds();if(Now<Ready)return true;
   if(Now-Started>300.){Check(false,TEXT("weapon-reference review finishes within five minutes"));return End();}
   if(Phase==0)
   {
    if(View==0){if(++Index>=Frames.Num())return End();}
    Key(false);FRobotAimZoom::Reset(*PC());
    FRobotVideo::Get().bCockpitView=View!=0;FRobotVideo::Get().CockpitMotion=0.f;FRobotVideo::Get().ZoomLevels=1; // held zoom, wheel-chosen levels
    G()->SetActorTickEnabled(true);PC()->SetActorTickEnabled(true);G()->EnterMenu();G()->SetMode(ERobotMatchMode::VsAI);G()->SetMapChoice(0);
    G()->bUseCustomLoadouts=true;G()->PlayerLoadout=Frames[Index];G()->EnemyLoadout=Frames[(Index+1)%Frames.Num()];G()->StartMatch();
    G()->Perk.bOpen=false;PC()->NetPerk.bOpen=false;G()->State=ERobotMatchState::Fight;G()->MatchTime=10;
    URobotCombatSubsystem::Get(World.Get())->bFighting=true;
    for(ARobotPawn* R:G()->Robots)if(R){R->Input=FRobotInput();if(R->GetController()!=PC() && R->GetController())R->GetController()->SetActorTickEnabled(false);}
    PC()->SetControlRotation(FRotator(-5.f,0.f,0.f));
    Phase=1;Ready=Now+1.8;return true;
   }
   if(!P())return End();
   if(Phase==1)
   {
    G()->SetActorTickEnabled(false);PC()->SetActorTickEnabled(false);if(G()->War)G()->War->SetActorTickEnabled(false);
    for(ARobotPawn* R:G()->Robots)if(R)R->SetActorTickEnabled(false);
    if(auto* Seat=P()->FindComponentByClass<URobotCockpitComponent>())Seat->SetComponentTickEnabled(false);
    M()->UpdateCamera(.016f);CameraPose=FTransform(M()->GetCameraRotation(),M()->GetCameraLocation());
    Muzzles.Reset();for(const auto& Gun:P()->Weapons)Muzzles.Add(Gun.Muzzle?Gun.Muzzle->GetComponentTransform():FTransform::Identity);
    Key(true);FRobotAimZoom::ReviewStep(*PC(),.016f,true,-1);FRobotAimZoom::ReviewStep(*PC(),.016f,true,-1);Steps(45);Level=0;
    Inspect();Phase=2;Ready=Now+.25;return true;
   }
   if(Phase==2)
   {
    // An A/B frame at identical pose proves rendered coverage during screenshot
    // review, rather than treating projected bounds as a visible-pixel test.
    // Keep the runtime mirror from restoring Source->IsVisible before the
    // renderer actually services this deferred screenshot request.
    if(auto* ReferenceView=PC()->FindComponentByClass<URobotZoomWeaponView>())ReferenceView->SetComponentTickEnabled(false);
    for(auto* Ref:Copies())Ref->SetVisibility(false);
    Shot(FString::Printf(TEXT("%.1fx-without-reference"),Levels[Level]));
    Phase=3;Ready=Now+.25;return true;
   }
   if(Phase==3)
   {
    if(++Level<UE_ARRAY_COUNT(Levels))
    {FRobotAimZoom::ReviewStep(*PC(),.016f,true,1);Steps(40);Inspect();Phase=2;Ready=Now+.25;return true;}
    // Include real muzzle effects and a real shot in the acceptance images:
    // their world-space origin must not silently be mistaken for the separate
    // local reference projection when evaluating alignment.
    P()->bSafe=false;P()->Input.bFireL=P()->Input.bFireR=true;P()->Tick(.016f);
    bool Fired=false;for(const auto& Gun:P()->Weapons)Fired|=World->GetTimeSeconds()-Gun.LastShot<.1f;
    Check(Fired,TEXT("actual arm weapons fire while the zoom reference is present"));
    P()->Input=FRobotInput();Steps(1);Shot(TEXT("6.0x-firing"));
    Phase=4;Ready=Now+.15;return true;
   }
   if(Phase==4)
   {
    // A real detached gun must not leave a cosmetic copy on the arm.
    if(P()->Weapons.Num())if(auto* Part=P()->Part(P()->Weapons[0].PartKey))
    {
     const auto GunMeshes=Part->Meshes;Part->bDetached=true;Steps(1);
     bool Gone=true;for(auto* Ref:Copies())Gone&=!GunMeshes.Contains(Cast<UStaticMeshComponent>(Ref->GetAttachParent()));
     Check(Gone,TEXT("detaching the real gun removes its local optical reference"));Part->bDetached=false;
    }
    Key(false);Steps(50);Check(Copies().Num()==0,TEXT("release destroys all owner-only reference components"));
    Check(!M()->GetCameraCacheView().bUseFirstPersonParameters,TEXT("release restores camera projection settings"));
    // Exercise the real cockpit transition while the zoom snapshot owns the
    // same hull flags, in both directions, rather than testing cleanup alone.
    Key(true);Steps(35);
    FRobotVideo::Get().bCockpitView=View==0;FRobotCockpit::Update(*PC());
    if(auto* Seat=P()->FindComponentByClass<URobotCockpitComponent>())Seat->TickComponent(.016f,LEVELTICK_All,nullptr);
    M()->UpdateCamera(.016f);
    bool CorrectHull=true;
    for(const FName Zone:{FName(TEXT("torso")),FName(TEXT("cockpit"))})if(const auto* Part=P()->Part(Zone))
     for(UStaticMeshComponent* Mesh:Part->Meshes)if(Mesh)CorrectHull&=bool(Mesh->bOwnerNoSee)==(View==0);
    Check(Copies().Num()==0 && CorrectHull,TEXT("real cockpit switch during zoom restores correct hull visibility ownership"));
    FRobotVideo::Get().bCockpitView=View!=0;
    if(auto* Seat=P()->FindComponentByClass<URobotCockpitComponent>())Seat->TickComponent(.016f,LEVELTICK_All,nullptr);
    M()->UpdateCamera(.016f);Key(false);FRobotAimZoom::Reset(*PC());
    Key(true);Steps(35);FRobotAimZoom::ReviewStep(*PC(),.016f,false);M()->UpdateCamera(.016f);
    Check(Copies().Num()==0,TEXT("focus loss removes references immediately"));Key(false);FRobotAimZoom::Reset(*PC());
    View=1-View;Phase=0;Ready=Now+.1;return true;
   }
   return true;
  }
  bool End()
  {
   if(PC()){Key(false);FRobotAimZoom::Reset(*PC());PC()->SetActorTickEnabled(true);}
   FRobotVideo::Get().bCockpitView=OldCockpit;FRobotVideo::Get().CockpitMotion=OldMotion;FRobotVideo::Get().ZoomLevels=OldZoomLevels;
   if(G()){G()->SetActorTickEnabled(true);G()->bUseCustomLoadouts=OldCustom;G()->EnterMenu();}
   UE_LOG(LogTemp,Display,TEXT("ZOOM_WEAPON_TEST_COMPLETE passed=%d failed=%d frames=%d"),Passed,Failed,Frames.Num());
   if(Quit)FPlatformMisc::RequestExit(false);return false;
  }
 };
 void RunWeapons(const TArray<FString>& Args,UWorld* W)
 {
  if(!W || !W->GetAuthGameMode<ARobotDuelGameMode>() || !W->GetFirstPlayerController())return;
  auto T=MakeShared<FZoomWeaponReview>();T->World=W;T->Capture=Args.Contains(TEXT("capture"));T->Quit=Args.Contains(TEXT("quit"));
  T->OldCockpit=FRobotVideo::Get().bCockpitView;T->OldMotion=FRobotVideo::Get().CockpitMotion;T->OldZoomLevels=FRobotVideo::Get().ZoomLevels;T->OldCustom=T->G()->bUseCustomLoadouts;
  const auto& Data=URobotDuelDataSubsystem::D(W);TArray<FString> Keys;Data.Chassis.GetKeys(Keys);Keys.Sort();
  for(const FString& Chassis:Keys){FRobotLoadout Load;Load.Chassis=Chassis;for(const auto& Preset:Data.Presets)if(Preset.Loadout.Chassis==Chassis){Load=Preset.Loadout;break;}Load.Weapons.Add(TEXT("armL"),TEXT("mg"));Load.Weapons.Add(TEXT("armR"),TEXT("mg"));T->Frames.Add(Load);}
  if(!T->Frames.Num())return;
  T->Dir=FPaths::ProjectSavedDir()/TEXT("ZoomWeaponReview");IFileManager::Get().MakeDirectory(*T->Dir,true);T->Started=FPlatformTime::Seconds();
  FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float){return T->Tick();}));
 }
 FAutoConsoleCommandWithWorldAndArgs WeaponCmd(TEXT("rd.ZoomWeaponReview"),TEXT("Real installed gun references in every frame, both views and every zoom level. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunWeapons));
}
#endif
