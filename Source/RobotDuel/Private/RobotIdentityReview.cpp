// Real actors, both team palettes, selected paint and thermal cooling assemblies; no beauty-render substitutes.
#include "RobotPawn.h"
#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotCombat.h"
#include "RobotPlayerController.h"
#include "RobotVideoSettings.h"
#include "RobotArena.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicsEngine/BodySetup.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "HAL/PlatformTime.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
struct FIdentityReview
{
 TWeakObjectPtr<UWorld> World;
 TWeakObjectPtr<ACameraActor> Camera;
 TWeakObjectPtr<ARobotPawn> Robot;
 TArray<FString> Frames;
 int32 Index=-1, Step=0, Passed=0, Failed=0;
 bool Capture=false, Quit=false, WasCockpit=false, WasCustom=false;
 double Ready=0., Began=0.;
 FString Dir;
 TMap<TWeakObjectPtr<UStaticMeshComponent>, FRotator> ColdRotors;
 FLinearColor BeforePaint=FLinearColor::Transparent, BeforeDamage=FLinearColor::Transparent;
 ARobotDuelGameMode* Game() const { return World.IsValid()?World->GetAuthGameMode<ARobotDuelGameMode>():nullptr; }
 APlayerController* PC() const { return World.IsValid()?World->GetFirstPlayerController():nullptr; }
 void Check(bool Good,const FString& Text)
 {
  Good?++Passed:++Failed;
  UE_LOG(LogTemp,Display,TEXT("IDENTITY_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),*Text);
 }
 void View(bool Rear)
 {
  if(!Robot.IsValid() || !PC()) return;
  if(!Camera.IsValid()) Camera=World->SpawnActor<ACameraActor>();
  const FChassisDef* Ch=URobotDuelDataSubsystem::D(World.Get()).Chassis.Find(Frames[Index]);
  const float Scale=Ch?FMath::Max(1.f,Ch->Size.W/2.4f):1.f;
  const FVector Target=Robot->TorsoPos()-FVector(0,0,60);
  const FVector Eye=Target+FVector(Rear?-1050.f:1050.f,Rear?950.f:-950.f,320.f)*Scale;
  Camera->SetActorLocationAndRotation(Eye,(Target-Eye).Rotation());
  Camera->GetCameraComponent()->SetFieldOfView(43.f);
  PC()->SetViewTarget(Camera.Get());
  PC()->SetActorTickEnabled(false);
  if(PC()->GetHUD()) PC()->GetHUD()->bShowHUD=false;
 }
 void Shot(const TCHAR* Name)
 {
  if(Capture) FScreenshotRequest::RequestScreenshot(Dir/FString::Printf(TEXT("%02d-%s-%s.png"),Index+1,*Frames[Index],Name),false,false);
 }
 FLinearColor GuardColor() const
 {
  if(!Robot.IsValid())return FLinearColor::Transparent;
  TArray<UStaticMeshComponent*> Meshes;Robot->GetComponents(Meshes);
  for(auto* M:Meshes)if(M->ComponentHasTag(TEXT("RDHullGuard")))
   if(auto* MID=Cast<UMaterialInstanceDynamic>(M->GetMaterial(0)))return MID->K2_GetVectorParameterValue(TEXT("Color"));
  return FLinearColor::Transparent;
 }
 void Inspect()
 {
  TArray<UStaticMeshComponent*> Meshes; Robot->GetComponents(Meshes);
  int32 Detail=0, Fans=0, Guards=0; bool ProperCollision=true, Finite=true, Torso=true, GuardTrace=false;
  ColdRotors.Empty();
  for(auto* M:Meshes) if(M->ComponentHasTag(TEXT("RDHullDetail")))
  {
   ++Detail;
   if(M->ComponentHasTag(TEXT("RDHullGuard")))
   {
    ++Guards;const auto* Zone=Robot->ZoneOf(M);
    ProperCollision&=M->GetCollisionEnabled()==ECollisionEnabled::QueryOnly && Zone && Zone->Zone==TEXT("torso") && Zone->Tile==INDEX_NONE;
    if(M->GetStaticMesh())if(const UBodySetup* Body=M->GetStaticMesh()->GetBodySetup())
     if(Body->AggGeom.BoxElems.Num())
     {
      const auto& Box=Body->AggGeom.BoxElems[0];
      const FVector Centre=M->GetComponentTransform().TransformPosition(Box.Center);
      const FVector Axis=M->GetForwardVector();FHitResult Hit;
      GuardTrace=M->LineTraceComponent(Hit,Centre+Axis*(Box.X*.5f+200.f),Centre,FCollisionQueryParams(SCENE_QUERY_STAT(IdentityGuard),false));
     }
   }
   else ProperCollision&=M->GetCollisionEnabled()==ECollisionEnabled::NoCollision;
   Finite&=M->GetStaticMesh()!=nullptr && !M->GetComponentLocation().ContainsNaN() && !M->GetComponentScale().ContainsNaN();
   Torso&=M->IsAttachedTo(Robot->TorsoPivot);
   if(M->ComponentHasTag(TEXT("RDHullFan"))) { ++Fans; ColdRotors.Add(M,M->GetRelativeRotation()); }
  }
  Check(Detail>=5 && Detail<=8,Frames[Index]+FString::Printf(TEXT(": bounded batched detail components=%d"),Detail));
  Check(Fans>=1 && Fans<=2,Frames[Index]+FString::Printf(TEXT(": actual rotating fan components=%d"),Fans));
  Check(ProperCollision && Guards==1 && Finite && Torso,Frames[Index]+TEXT(": guards use existing torso hit zone; fine fittings remain collisionless and all follow torso"));
  Check(GuardTrace,Frames[Index]+TEXT(": a real native query hits the authored guard collision"));
  Check(Robot->Tiles.Num()==Robot->Stats.Tiles,Frames[Index]+TEXT(": armour tile and gameplay stats preserved"));
  TArray<USpotLightComponent*> Lights;Robot->GetComponents(Lights);int32 Lamps=0;bool Shadowless=true;
  for(auto* L:Lights)if(L->ComponentHasTag(TEXT("RDHullHeadlight"))){++Lamps;Shadowless&=!L->CastShadows;}
  const int32 ExpectedLamps=Frames[Index]==TEXT("raider")?1:Frames[Index]==TEXT("scout") || Frames[Index]==TEXT("warden")?2:0;
  Check(Lamps==ExpectedLamps && Shadowless,Frames[Index]+TEXT(": role-specific protected headlights are real bounded shadowless light sources"));
 }
 void StartFrame()
 {
  auto* G=Game(); PC()->SetActorTickEnabled(true);G->SetActorTickEnabled(true);G->EnterMenu();
  FRobotLoadout Lo; Lo.Chassis=Frames[Index];Lo.Weapons.Add(TEXT("armL"),TEXT("mg"));Lo.Weapons.Add(TEXT("armR"),TEXT("mg"));
  const auto& D=URobotDuelDataSubsystem::D(World.Get());
  if(const auto* Preset=D.Presets.FindByPredicate([&](const FPresetDef& P){return P.Loadout.Chassis==Frames[Index];})) Lo=Preset->Loadout;
  G->SetMode(ERobotMatchMode::Watch);G->SetMapChoice(0);G->bUseCustomLoadouts=true;G->PlayerLoadout=Lo;G->EnemyLoadout=Lo;
  G->StartMatch();G->FinishPerks();G->State=ERobotMatchState::Fight;G->Countdown=0.f;G->SetActorTickEnabled(false);
  for(TActorIterator<ARobotArena> It(World.Get());It;++It)
  {
   TArray<UStaticMeshComponent*> ArenaMeshes;It->GetComponents(ArenaMeshes);
   for(auto* M:ArenaMeshes)if(M->Bounds.GetBox().Max.Z>35.f)M->SetVisibility(false); // retain the floor and markings, clear obstructing cover
  }
  if(auto* Combat=URobotCombatSubsystem::Get(World.Get())) Combat->bFighting=false;
  if(G->Robots.Num()<2 || !G->Robots[0]) { Check(false,TEXT("two actual robots exist"));return; }
  Robot=G->Robots[0];Robot->Place(FVector2D::ZeroVector,0.f);
  for(ARobotPawn* R:G->Robots) if(R)
  {
   R->Input=FRobotInput();if(auto* C=R->GetController()) C->SetActorTickEnabled(false);
   if(R!=Robot.Get()){R->SetActorHiddenInGame(true);R->SetActorTickEnabled(false);}
  }
  Robot->Heat=0.f;View(false);
 }
 bool End()
 {
  if(Camera.IsValid()) Camera->Destroy();
  FRobotVideo::Get().bCockpitView=WasCockpit;
  if(PC()){PC()->SetActorTickEnabled(true);if(PC()->GetHUD())PC()->GetHUD()->bShowHUD=true;}
  if(Game()){Game()->SetActorTickEnabled(true);Game()->bUseCustomLoadouts=WasCustom;Game()->EnterMenu();}
  UE_LOG(LogTemp,Display,TEXT("IDENTITY_TEST_COMPLETE passed=%d failed=%d frames=%d"),Passed,Failed,Frames.Num());
  if(Quit) FPlatformMisc::RequestExit(false);
  return false;
 }
 bool Tick()
 {
  if(!World.IsValid() || !Game() || !PC())return false;
  const double Now=FPlatformTime::Seconds();
  if(Now-Began>300.){Check(false,TEXT("review completes within five minutes"));return End();}
  // Hold thermal input while the live pawn continues cooling/animating normally.
  if(Robot.IsValid())Robot->Heat=Step>=3 && Step<=4?Robot->Stats.HeatCap*.95f:0.f;
  if(Now<Ready)return true;
  switch(Step)
  {
  case 0:
   if(++Index>=Frames.Num())return End();StartFrame();Step=1;Ready=Now+2.;break;
  case 1:
   if(!Robot.IsValid()){Step=0;break;}Inspect();Shot(TEXT("blue-front-cold"));Step=2;Ready=Now+.5;break;
  case 2:
   View(true);Step=3;Ready=Now+3.;break;
  case 3:
  {
   bool Moved=ColdRotors.Num()>0;
   for(const auto& Pair:ColdRotors)Moved&=Pair.Key.IsValid() && !Pair.Key->GetRelativeRotation().Equals(Pair.Value,.2f);
   Check(Moved && Robot->HullFanRpm()>100.f,Frames[Index]+TEXT(": real fan blades rotate under sustained core heat"));
   Shot(TEXT("blue-rear-hot"));Step=4;Ready=Now+.5;break;
  }
  case 4:
  {
   const auto Lo=Robot->Loadout;Robot->InitRobot(1,Lo,FItemStateFn(),TEXT("Identity red"));Robot->Place(FVector2D::ZeroVector,0.f);View(false);
   Step=5;Ready=Now+1.5;break;
  }
  case 5:
   Check(Robot->Team==1,Frames[Index]+TEXT(": same construction works on the red team"));Shot(TEXT("red-front"));Step=6;Ready=Now+.5;break;
  case 6:
  {
   BeforePaint=GuardColor();FRobotNetLook Look;Look.Paint=TEXT("paint.veteran");Robot->SetLook(Look);View(true);Step=7;Ready=Now+1.;break;
  }
  case 7:
   Check(Robot->Look().Paint==TEXT("paint.veteran") && GuardColor().A>0.f && !GuardColor().Equals(BeforePaint,.001f),Frames[Index]+TEXT(": selected paint actually recolours new guard material"));Shot(TEXT("custom-paint-rear"));Step=8;Ready=Now+.5;break;
  case 8:
   BeforeDamage=GuardColor();Robot->bSafe=false;
   if(auto* Torso=Robot->Parts.Find(TEXT("torso")))
    if(auto* Combat=URobotCombatSubsystem::Get(World.Get()))Combat->ApplyPartDamage(Robot.Get(),TEXT("torso"),Torso->MaxHp*.75f,nullptr);
   View(false);Step=9;Ready=Now+1.;break;
  default:
   Check(Robot->Torso().Hp<Robot->Torso().MaxHp*.5f && !GuardColor().Equals(BeforeDamage,.001f),Frames[Index]+TEXT(": real torso damage changes authored guard material"));
   Shot(TEXT("damaged-front"));Step=0;Ready=Now+.5;break;
  }
  return true;
 }
};
void RunIdentity(const TArray<FString>& Args,UWorld* W)
{
 if(!W || !W->GetAuthGameMode<ARobotDuelGameMode>() || !W->GetFirstPlayerController())return;
 auto T=MakeShared<FIdentityReview>();T->World=W;T->Capture=Args.Contains(TEXT("capture"));T->Quit=Args.Contains(TEXT("quit"));
 URobotDuelDataSubsystem::D(W).Chassis.GetKeys(T->Frames);T->Frames.Sort();
 T->WasCockpit=FRobotVideo::Get().bCockpitView;FRobotVideo::Get().bCockpitView=false;T->WasCustom=T->Game()->bUseCustomLoadouts;
 T->Dir=FPaths::ProjectSavedDir()/TEXT("IdentityReview");IFileManager::Get().MakeDirectory(*T->Dir,true);
 T->Began=FPlatformTime::Seconds();T->Ready=T->Began+.5;
 FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float){return T->Tick();}));
}
FAutoConsoleCommandWithWorldAndArgs IdentityCommand(TEXT("rd.IdentityReview"),TEXT("Real per-frame exterior/thermal/paint acceptance. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunIdentity));
}
#endif
