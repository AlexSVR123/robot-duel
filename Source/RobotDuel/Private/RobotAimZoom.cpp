#include "RobotAimZoom.h"
#include "RobotPlayerController.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotWeaponRange.h"
#include "RobotZoomWeaponView.h"
#include "RobotVideoSettings.h"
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
  int32 CycleStep=0; // Zoom levels 2 or 3: the press step, 0 = normal lens
  bool OwnsLock=false,Engaged=false,NeedsRelease=false,WasDown=false;
 };
 TMap<TWeakObjectPtr<const ARobotPlayerController>,FZoomState> States;
 const FName ZoomAction(TEXT("RobotZoom"));
 constexpr float Levels[]={1.5f,2.f,2.5f,3.f,4.f,6.f};
 // One per step of the press cycle: the held zoom's default, a middle lens, the held zoom's maximum.
 constexpr float CycleLevels[]={2.5f,4.f,6.f};
 static_assert(int32(UE_ARRAY_COUNT(CycleLevels))==FRobotVideo::MaxZoomLevels,"Every zoom level needs a lens");
 bool ModifiersDown(const ARobotPlayerController& PC,const FInputActionKeyMapping& B)
 {
  const bool Shift=PC.IsPilotKeyDown(EKeys::LeftShift)||PC.IsPilotKeyDown(EKeys::RightShift);
  const bool Ctrl=PC.IsPilotKeyDown(EKeys::LeftControl)||PC.IsPilotKeyDown(EKeys::RightControl);
  const bool Alt=PC.IsPilotKeyDown(EKeys::LeftAlt)||PC.IsPilotKeyDown(EKeys::RightAlt);
  const bool Cmd=PC.IsPilotKeyDown(EKeys::LeftCommand)||PC.IsPilotKeyDown(EKeys::RightCommand);
  return (!B.bShift||Shift) && (!B.bCtrl||Ctrl) && (!B.bAlt||Alt) && (!B.bCmd||Cmd);
 }
 // A press of the zoom key this frame, including a tap that went down and up between two ticks.
 bool Tapped(const ARobotPlayerController& PC)
 {
  TArray<FInputActionKeyMapping> Bindings;
  GetDefault<UInputSettings>()->GetActionMappingByName(ZoomAction,Bindings);
  for(const auto& B:Bindings)if(PC.WasInputKeyJustPressed(B.Key) && ModifiersDown(PC,B))return true;
  return false;
 }

 void Restore(FZoomState& S)
 {
  if(auto* View=S.WeaponView.Get())View->Restore();
  if(S.OwnsLock)if(auto* M=S.Manager.Get())
  {
   // Yield if another camera system has deliberately replaced our override.
   if(FMath::IsNearlyEqual(M->GetLockedFOV(),S.LastFov,.01f))
   {if(S.PreviousLock>0.f)M->SetFOV(S.PreviousLock);else M->UnlockFOV();}
  }
  S.OwnsLock=false;S.Engaged=false;S.LogMag=S.Velocity=0.f;S.ActualMag=1.f;S.CycleStep=0;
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
  // Edge for the press cycle; tracked before the gates so a key held through a menu is not a new press.
  const bool Pressed=!S.WasDown && (Down || Tapped(PC));
  S.WasDown=Down;
  if(!Down)S.NeedsRelease=false;
  if(!Allowed(PC,Focused))
  {Restore(S);S.NeedsRelease=Down;return;}
  if(S.Manager.Get()!=PC.PlayerCameraManager.Get()){Restore(S);S.Manager=PC.PlayerCameraManager.Get();}
  if(S.OwnsLock && !FMath::IsNearlyEqual(PC.PlayerCameraManager->GetLockedFOV(),S.LastFov,.01f))
  {Restore(S);S.NeedsRelease=Down;return;}
  const int32 Count=FRobotAimZoom::LevelCount();
  if(Count<=1)
  {
   S.CycleStep=0;
   S.Engaged=Down && !S.NeedsRelease;
   if(S.Engaged && Wheel)
   {
    if(Wheel>0){for(float V:Levels)if(V>S.ChosenMag+.01f){S.ChosenMag=V;break;}}
    else{for(int32 I=UE_ARRAY_COUNT(Levels)-1;I>=0;--I)if(Levels[I]<S.ChosenMag-.01f){S.ChosenMag=Levels[I];break;}}
   }
  }
  else
  {
   S.CycleStep=FMath::Clamp(S.CycleStep,0,Count);
   if(Pressed)S.CycleStep=FRobotAimZoom::NextCycleStep(S.CycleStep,Count);
   // The wheel moves between the chosen levels but never leaves the zoom.
   if(S.CycleStep>0 && Wheel)S.CycleStep=FMath::Clamp(S.CycleStep+(Wheel>0?1:-1),1,Count);
   S.Engaged=S.CycleStep>0;
  }
  if(!S.OwnsLock && !S.Engaged)return;
  if(!S.OwnsLock)
  {S.PreviousLock=PC.PlayerCameraManager->GetLockedFOV();S.OwnsLock=true;}
  S.BaseFov=S.PreviousLock>0.f?S.PreviousLock:ViewFov(PC);
  const float Goal=S.Engaged?FMath::Loge(Count<=1?S.ChosenMag:FRobotAimZoom::CycleMagnification(S.CycleStep)):0.f;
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
 for(const auto& B:Bindings)if(PC.IsPilotKeyDown(B.Key) && ModifiersDown(PC,B))return true;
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
int32 FRobotAimZoom::LevelCount(){return FRobotVideo::SanitizeZoomLevels(FRobotVideo::Get().ZoomLevels);}
int32 FRobotAimZoom::NextCycleStep(int32 Current,int32 Count)
{
 if(Count<=1)return 0;
 Count=FMath::Min(Count,int32(FRobotVideo::MaxZoomLevels));
 return Current>=0 && Current<Count?Current+1:0;
}
float FRobotAimZoom::CycleMagnification(int32 Level){return Level<=0?1.f:CycleLevels[FMath::Min(Level,int32(UE_ARRAY_COUNT(CycleLevels)))-1];}
int32 FRobotAimZoom::CycleStep(const ARobotPlayerController& PC){const auto* S=States.Find(&PC);return S && S->Engaged?S->CycleStep:0;}
#if !UE_BUILD_SHIPPING
void FRobotAimZoom::ReviewStep(ARobotPlayerController& PC,float Dt,bool Focused,int32 Wheel){Step(PC,Dt,Focused,Wheel);}
#endif
