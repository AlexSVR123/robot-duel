#include "RobotAimZoom.h"
#include "RobotPlayerController.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotWeaponRange.h"
#include "RobotZoomWeaponView.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/InputSettings.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Console.h"
#include "UnrealClient.h"
#include "InputCoreTypes.h"

namespace
{
 struct FZoomState
 {
  TWeakObjectPtr<APlayerCameraManager> Manager;
  TWeakObjectPtr<URobotZoomWeaponView> WeaponView;
  float PreviousLock=0.f,BaseFov=70.f,LastFov=70.f;
  float LogMag=0.f,Velocity=0.f,ChosenMag=2.5f,ActualMag=1.f;
  bool OwnsLock=false,Engaged=false,NeedsRelease=false;
 };
 TMap<TWeakObjectPtr<const ARobotPlayerController>,FZoomState> States;
 const FName ZoomAction(TEXT("RobotZoom"));
 constexpr float Levels[]={1.5f,2.f,2.5f,3.f,4.f,6.f};

 void Restore(FZoomState& S)
 {
  if(auto* View=S.WeaponView.Get())View->Restore();
  if(S.OwnsLock)if(auto* M=S.Manager.Get())
  {
   // Yield if another camera system has deliberately replaced our override.
   if(FMath::IsNearlyEqual(M->GetLockedFOV(),S.LastFov,.01f))
   {if(S.PreviousLock>0.f)M->SetFOV(S.PreviousLock);else M->UnlockFOV();}
  }
  S.OwnsLock=false;S.Engaged=false;S.LogMag=S.Velocity=0.f;S.ActualMag=1.f;
 }
 UCameraComponent* ViewCamera(const ARobotPlayerController& PC)
 {
  const AActor* View=PC.GetViewTarget();
  if(!IsValid(View) || View->IsActorBeingDestroyed())View=PC.GetPawn();
  if(View)
  {
   TInlineComponentArray<UCameraComponent*> Cameras;View->GetComponents(Cameras);
   for(auto* C:Cameras)if(C && C->IsActive())return C;
  }
  return nullptr;
 }
 float ViewFov(const ARobotPlayerController& PC)
 {
  if(const auto* Camera=ViewCamera(PC))return FMath::Clamp(Camera->FieldOfView,5.f,140.f);
  return PC.PlayerCameraManager?PC.PlayerCameraManager->DefaultFOV:70.f;
 }
 bool Allowed(const ARobotPlayerController& PC,bool Focused)
 {
  const auto* G=ARobotDuelGameMode::View(&PC);
  const auto* GV=PC.GetWorld()?PC.GetWorld()->GetGameViewport():nullptr;
  if(GV && GV->ViewportConsole && GV->ViewportConsole->ConsoleActive())return false;
  if(!PC.IsLocalController() || !PC.PlayerCameraManager || !Focused || !G || G->State!=ERobotMatchState::Fight ||
     PC.bSettingsOpen || PC.bTypingAddress || (G->War && G->War->bShopOpen) || ARobotWeaponRange::Find(&PC))return false;
  if(const auto* R=Cast<ARobotPawn>(PC.GetPawn());R && R->IsOut() && !G->IsPlayerSpectating() && !G->IsWatchMode())return false;
  return IsValid(PC.GetViewTarget()) || IsValid(PC.GetPawn());
 }
 void Step(ARobotPlayerController& PC,float Dt,bool Focused,int32 Wheel)
 {
  if(!PC.IsLocalController())return;
  if(States.Num()>8)for(auto It=States.CreateIterator();It;++It)if(!It.Key().IsValid())It.RemoveCurrent();
  auto& S=States.FindOrAdd(&PC);
  const bool Down=FRobotAimZoom::Held(PC);
  if(!Down)S.NeedsRelease=false;
  if(!Allowed(PC,Focused))
  {Restore(S);S.NeedsRelease=Down;return;}
  if(S.Manager.Get()!=PC.PlayerCameraManager.Get()){Restore(S);S.Manager=PC.PlayerCameraManager.Get();}
  if(S.OwnsLock && !FMath::IsNearlyEqual(PC.PlayerCameraManager->GetLockedFOV(),S.LastFov,.01f))
  {Restore(S);S.NeedsRelease=Down;return;}
  S.Engaged=Down && !S.NeedsRelease;
  if(S.Engaged && Wheel)
  {
   if(Wheel>0){for(float V:Levels)if(V>S.ChosenMag+.01f){S.ChosenMag=V;break;}}
   else{for(int32 I=UE_ARRAY_COUNT(Levels)-1;I>=0;--I)if(Levels[I]<S.ChosenMag-.01f){S.ChosenMag=Levels[I];break;}}
  }
  if(!S.OwnsLock && !S.Engaged)return;
  if(!S.OwnsLock)
  {S.PreviousLock=PC.PlayerCameraManager->GetLockedFOV();S.OwnsLock=true;}
  S.BaseFov=S.PreviousLock>0.f?S.PreviousLock:ViewFov(PC);
  const float Goal=S.Engaged?FMath::Loge(S.ChosenMag):0.f;
  // Exact critically damped spring in log magnification: smooth reversals and
  // the same transition at 30, 60 or 144 FPS, including paused inspection.
  Dt=FMath::Clamp(Dt,0.f,.1f);
  const float Omega=S.Engaged?26.f:30.f,Offset=S.LogMag-Goal,J=S.Velocity+Omega*Offset,E=FMath::Exp(-Omega*Dt);
  S.LogMag=FMath::Clamp(Goal+(Offset+J*Dt)*E,0.f,FMath::Loge(6.f));
  S.Velocity=(S.Velocity-Omega*J*Dt)*E;
  const float BaseTan=FMath::Tan(FMath::DegreesToRadians(S.BaseFov*.5f));
  S.LastFov=FMath::Clamp(FMath::RadiansToDegrees(2.f*FMath::Atan(BaseTan/FMath::Exp(S.LogMag))),5.f,140.f);
  S.ActualMag=BaseTan/FMath::Tan(FMath::DegreesToRadians(S.LastFov*.5f));
  PC.PlayerCameraManager->SetFOV(S.LastFov);
  ARobotPawn* Robot=Cast<ARobotPawn>(PC.GetPawn());
  if(Robot && PC.GetViewTarget()==Robot && !Robot->IsOut())
  {
   auto* View=S.WeaponView.Get();
   if(!View)View=PC.FindComponentByClass<URobotZoomWeaponView>();
   if(!View)
   {
    View=NewObject<URobotZoomWeaponView>(&PC,NAME_None,RF_Transient);
    PC.AddInstanceComponent(View);View->RegisterComponent();
   }
   S.WeaponView=View;
   View->UpdateView(Robot,ViewCamera(PC),S.BaseFov);
  }
  else if(auto* View=S.WeaponView.Get())View->Restore();
  if(!S.Engaged && S.LogMag<.0001f && FMath::Abs(S.Velocity)<.001f)Restore(S);
 }
}

bool FRobotAimZoom::Held(const ARobotPlayerController& PC)
{
 TArray<FInputActionKeyMapping> Bindings;
 GetDefault<UInputSettings>()->GetActionMappingByName(ZoomAction,Bindings);
 const bool Shift=PC.IsPilotKeyDown(EKeys::LeftShift)||PC.IsPilotKeyDown(EKeys::RightShift);
 const bool Ctrl=PC.IsPilotKeyDown(EKeys::LeftControl)||PC.IsPilotKeyDown(EKeys::RightControl);
 const bool Alt=PC.IsPilotKeyDown(EKeys::LeftAlt)||PC.IsPilotKeyDown(EKeys::RightAlt);
 const bool Cmd=PC.IsPilotKeyDown(EKeys::LeftCommand)||PC.IsPilotKeyDown(EKeys::RightCommand);
 for(const auto& B:Bindings)if(PC.IsPilotKeyDown(B.Key) && (!B.bShift||Shift) && (!B.bCtrl||Ctrl) && (!B.bAlt||Alt) && (!B.bCmd||Cmd))return true;
 return false;
}

void FRobotAimZoom::Update(ARobotPlayerController& PC,float Dt)
{
 const auto* GV=PC.GetWorld()?PC.GetWorld()->GetGameViewport():nullptr;
 const bool Focused=GV && GV->Viewport && GV->Viewport->HasFocus() && GV->Viewport->IsForegroundWindow();
 const int32 Wheel=int32(PC.WasInputKeyJustPressed(EKeys::MouseScrollUp))-int32(PC.WasInputKeyJustPressed(EKeys::MouseScrollDown));
 Step(PC,Dt,Focused,Wheel);
}
void FRobotAimZoom::Reset(ARobotPlayerController& PC){if(auto* S=States.Find(&PC))Restore(*S);States.Remove(&PC);}
bool FRobotAimZoom::Active(const ARobotPlayerController& PC){const auto* S=States.Find(&PC);return S && S->Engaged;}
float FRobotAimZoom::Magnification(const ARobotPlayerController& PC){const auto* S=States.Find(&PC);return S?S->ActualMag:1.f;}
float FRobotAimZoom::MouseScale(const ARobotPlayerController& PC){return 1.f/Magnification(PC);}
float FRobotAimZoom::Opacity(const ARobotPlayerController& PC){return FMath::Clamp((Magnification(PC)-1.f)*2.f,0.f,1.f);}
#if !UE_BUILD_SHIPPING
void FRobotAimZoom::ReviewStep(ARobotPlayerController& PC,float Dt,bool Focused,int32 Wheel){Step(PC,Dt,Focused,Wheel);}
#endif
