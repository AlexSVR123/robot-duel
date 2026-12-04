#include "RobotWeaponAim.h"
#include "RobotWeaponReticles.h"
#include "RobotControlHints.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeExit.h"

#if !UE_BUILD_SHIPPING
namespace
{
 void Run(const TArray<FString>& Args,UWorld* World)
 {
  if(!World)return;
  int32 Pass=0,Fail=0;
  auto Check=[&](bool Good,const FString& Label){Good?++Pass:++Fail;UE_LOG(LogTemp,Display,TEXT("CONTROLS_FIX_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),*Label);};
  const auto Offline=RobotControlHints::Pilot(true,false,false),Online=RobotControlHints::Pilot(true,true,true);
  Check(Offline.Contains(TEXT("WASD move")) && Online.Contains(TEXT("WASD move")) && !Online.Contains(TEXT("A/D turn")),TEXT("online and offline Arcade hints agree with movement"));
  Check(RobotControlHints::Pilot(false,false,false).Contains(TEXT("A/D turn")) && RobotControlHints::Pilot(false,true,true).Contains(TEXT("Z/X sidestep")),TEXT("both Classic hints describe tank steering with the fixed strafe keys"));
  Check(Online.Contains(RobotControlHints::Key(ERobotAimBinding::Shop)+TEXT(" shop")) && Online.Contains(TEXT("Esc settings")) && Offline.Contains(TEXT("Tab menu")),TEXT("hints retain mode-specific menu and the configured shop key"));
  const FRobotVideo VideoBefore=FRobotVideo::Get();ON_SCOPE_EXIT{FRobotVideo::Get()=VideoBefore;};
  FRobotVideo::Get().PowerKeyName=EKeys::U.GetFName();FRobotVideo::Get().CockpitViewKeyName=EKeys::Y.GetFName();FRobotVideo::Get().FreeLookKeyName=EKeys::L.GetFName();FRobotVideo::Get().ShopKeyName=EKeys::G.GetFName();
  const auto RemappedHints=RobotControlHints::Pilot(false,true,true);
  Check(RemappedHints.Contains(TEXT("U power")) && RemappedHints.Contains(TEXT("Y cockpit")) && RemappedHints.Contains(TEXT("L/MMB look around")) && RemappedHints.Contains(TEXT("G shop")),TEXT("pilot hints read remapped ability/view/free-look/shop keys without saving settings"));
  Check(!RobotControlHints::Pilot(true,false,true,true).Contains(TEXT("Y cockpit")),TEXT("cockpit-only matches omit the configured but unavailable view-switch action"));
  FRobotVideo::Get()=VideoBefore;
  auto* Settings=GetMutableDefault<UInputSettings>();TArray<FInputActionKeyMapping> Original;
  Settings->GetActionMappingByName(TEXT("RobotZoom"),Original);
  for(const auto& B:Original)Settings->RemoveActionMapping(B,false);
  const FInputActionKeyMapping Remap(TEXT("RobotZoom"),EKeys::Z,false,true,false,false);Settings->AddActionMapping(Remap,false);
  Check(RobotControlHints::Pilot(true,false,false).Contains(TEXT("Ctrl+Z zoom")) && RobotControlHints::Pilot(true,true,true).Contains(TEXT("Ctrl+Z zoom")),TEXT("both pilot hints follow a remapped zoom chord"));
  Settings->RemoveActionMapping(Remap,false);
  Check(RobotControlHints::Zoom()==TEXT("Zoom unbound"),TEXT("unbound zoom is not advertised as Shift"));
  for(const auto& B:Original)Settings->AddActionMapping(B,false);

  auto* Combat=URobotCombatSubsystem::Get(World);const bool Before=Combat->bFighting;Combat->bFighting=true;
  ON_SCOPE_EXIT{Combat->bFighting=Before;};
  FRobotLoadout Lo;Lo.Chassis=TEXT("brawler");Lo.Legs=TEXT("walker");Lo.Reactor=TEXT("standard");Lo.Armor=TEXT("light");
  Lo.Weapons.Add(TEXT("armL"),TEXT("laser"));Lo.Weapons.Add(TEXT("armR"),TEXT("laser"));Lo.Weapons.Add(TEXT("shoulderR"),TEXT("atgm"));
  FActorSpawnParameters Spawn;Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
  auto* R=World->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(),FTransform::Identity,Spawn);
  R->InitRobot(0,Lo,FItemStateFn(),TEXT("Aim feedback fixture"));R->Place(FVector2D(40000,7000),0);R->SetActorTickEnabled(false);R->SuperId.Reset();R->bSafe=false;
  ON_SCOPE_EXIT{R->Destroy();};
  Check(R->Weapons.Num()==3,TEXT("fixture fits two arm lasers and a guided shoulder"));
  auto Aim=[&](const FVector& Offset,bool Settle)
  {
   R->Input=FRobotInput();R->Input.bHasAim=true;R->Input.Aim=R->TorsoPos()+Offset;
   for(auto& W:R->Weapons)W.Cd=100000;
   if(Settle)for(int32 I=0;I<240;++I)R->Tick(1.f/120.f);
  };
  Aim(FVector(4000,0,0),true);
  for(const auto& W:R->Weapons){const auto A=RobotWeaponAim::Solve(*R,W,R->Input.Aim);Check(A.Solved && !A.Limited && !A.Converging() && A.ErrorDegrees<.1f,W.Fit.Slot+TEXT(" level target aligns without a warning"));}
  Aim(FVector(4000,0,1800),false);
  for(const auto& W:R->Weapons)Check(RobotWeaponAim::Solve(*R,W,R->Input.Aim).Converging(),W.Fit.Slot+TEXT(" detects servo convergence separately from an aim limit"));
  Aim(FVector(4000,0,1800),true);
  for(const auto& W:R->Weapons){const auto A=RobotWeaponAim::Solve(*R,W,R->Input.Aim);Check(!A.Limited && !A.Converging() && A.ErrorDegrees<.1f,W.Fit.Slot+TEXT(" convergence clears after the physical barrel settles"));}
  Aim(FVector(4000,0,2200),true);
  for(const auto& W:R->Weapons){const auto A=RobotWeaponAim::Solve(*R,W,R->Input.Aim);Check(A.Limited==(W.Group!='S'),W.Fit.Slot+TEXT(" elevated target reports each mount's own arc"));}
  for(const float Z:{3500.f,-4000.f})
  {
   Aim(FVector(4000,0,Z),true);
   for(const auto& W:R->Weapons){const auto A=RobotWeaponAim::Solve(*R,W,R->Input.Aim);Check(A.Limited && !A.Converging(),W.Fit.Slot+FString::Printf(TEXT(" steep %.0fcm target reports a mechanical limit"),Z));}
  }
  auto& Damaged=R->Parts.FindChecked(TEXT("armR"));Damaged.Hp=Damaged.MaxHp*.3f;
  Aim(FVector(4000,0,1000),true);
  Check(R->Parts.FindChecked(TEXT("armR")).JointAngle.Size()>1.f,TEXT("damaged parent remains deflected during the geometry check"));
  for(const auto& W:R->Weapons)Check(RobotWeaponAim::Solve(*R,W,R->Input.Aim).ErrorDegrees<.1f,W.Fit.Slot+TEXT(" aim uses the damaged articulated parent frame"));
  UE_LOG(LogTemp,Display,TEXT("CONTROLS_FIX_TEST_COMPLETE passed=%d failed=%d"),Pass,Fail);
  if(Args.Contains(TEXT("quit")))FPlatformMisc::RequestExit(false);
 }
 FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.ControlsFixTest"),TEXT("Pilot hint bindings and both-hand/shoulder aim-limit feedback. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
