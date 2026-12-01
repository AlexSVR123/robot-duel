#include "RobotTropicalWeather.h"
#include "RobotArt.h"
#include "RobotProjectile.h"
#include "RobotTropicalArt.h"
#include "RobotTropicalLayout.h"
#include "RobotVillageScenery.h"
#include "RobotArena.h"
#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotWar.h"
#include "RobotOnline.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
 float Ease(float A,float B,float X){return RobotTropical::Smooth(A,B,X);}
 struct FDayKey { float P,Elevation,Yaw,Sun,Ambient;FLinearColor Color; };
 FDayKey Day(float P)
 {
  static const FDayKey K[]={
   {0.f,14,270,7.2f,1.45f,{1.f,.84f,.65f}},
   {.2f,43,310,10.5f,1.25f,{1.f,.94f,.83f}},
   {.46f,54,370,11.f,1.2f,{1.f,.94f,.85f}},
   {.66f,13,435,5.4f,.9f,{1.f,.64f,.31f}},
   {.77f,1.8f,460,1.8f,.62f,{1.f,.36f,.16f}},
   {.86f,-5,467,.03f,.36f,{.64f,.42f,.65f}},
   {1.f,-18,482,0.f,.23f,{.4f,.52f,.85f}}};
  for(int I=1;I<UE_ARRAY_COUNT(K);++I)if(P<=K[I].P)
  {
   const auto& A=K[I-1];const auto& B=K[I];const float T=Ease(A.P,B.P,P);
   return {P,FMath::Lerp(A.Elevation,B.Elevation,T),FMath::Lerp(A.Yaw,B.Yaw,T),FMath::Lerp(A.Sun,B.Sun,T),FMath::Lerp(A.Ambient,B.Ambient,T),FMath::Lerp(A.Color,B.Color,T)};
  }
  return K[UE_ARRAY_COUNT(K)-1];
 }
}
ARobotTropicalWeather::ARobotTropicalWeather(){PrimaryActorTick.bCanEverTick=true;RootComponent=CreateDefaultSubobject<USceneComponent>(TEXT("Root"));}
ARobotTropicalWeather* ARobotTropicalWeather::Find(const UObject* C)
{if(C&&C->GetWorld())for(TActorIterator<ARobotTropicalWeather> I(C->GetWorld());I;++I)if(!I->IsActorBeingDestroyed())return *I;return nullptr;}
float ARobotTropicalWeather::ProgressFor(float Seconds,float Limit,int32 Kills,int32 Goal)
{return FMath::Clamp(FMath::Max(Seconds/FMath::Max(1.f,Limit),float(Kills)/FMath::Max(1,Goal)),0.f,1.f);}
void ARobotTropicalWeather::SetDayPreview(float Value)
{Preview=Value<0?-1.f:FMath::Clamp(Value,0.f,1.f);if(Preview>=0)CycleProgress=Preview;Apply();}

void ARobotTropicalWeather::BeginPlay()
{
 Super::BeginPlay();
 auto MakeInstances=[&](UStaticMesh* Mesh,UMaterialInterface* Mat,int32 Count,bool Shadows=false)
 {
  auto* C=NewObject<UInstancedStaticMeshComponent>(this);C->SetupAttachment(RootComponent);C->SetMobility(EComponentMobility::Movable);C->SetStaticMesh(Mesh);C->SetMaterial(0,Mat);
  C->SetCollisionEnabled(ECollisionEnabled::NoCollision);C->SetCastShadow(Shadows);C->bAffectDistanceFieldLighting=false;C->SetCanEverAffectNavigation(false);C->RegisterComponent();
  TArray<FTransform> Hidden;Hidden.Init(FTransform(FVector(0,0,-100000)),Count);C->AddInstances(Hidden,false,true);return C;
 };
 Drops=MakeInstances(FRobotShapes::Cube(),FRobotArt::Surface(this,FRobotSurface(FLinearColor(.65f,.76f,.87f),0,.15f)),700);Drops->SetVisibility(false);Streaks.Init(FTransform(FVector(0,0,-100000)),700);
 if(auto* M=FRobotTropicalArt::Material(TEXT("M_TC_Mist")))
 {MistMaterial=UMaterialInstanceDynamic::Create(M,this);Mist=MakeInstances(FRobotShapes::Plane(),MistMaterial,20);}
 FireflyMaterial=FRobotArt::Surface(this,FRobotSurface(FLinearColor(.1f,.14f,.02f),0,1).Glow(FLinearColor(.55f,1.f,.22f),2.f));
 Fireflies=MakeInstances(FRobotShapes::Sphere(),FireflyMaterial,36);Fireflies->SetVisibility(false);
 if(auto* M=FRobotTropicalArt::Material(TEXT("M_TC_NightStars")))
 {
  Stars=UMaterialInstanceDynamic::Create(M,this);StarDome=NewObject<UStaticMeshComponent>(this);StarDome->SetupAttachment(RootComponent);
  StarDome->SetStaticMesh(FRobotShapes::Sphere());StarDome->SetMaterial(0,Stars);StarDome->SetWorldScale3D(FVector(22000.f));StarDome->SetCollisionEnabled(ECollisionEnabled::NoCollision);
  StarDome->SetCastShadow(false);StarDome->bAffectDistanceFieldLighting=false;StarDome->SetCanEverAffectNavigation(false);StarDome->RegisterComponent();StarDome->SetVisibility(false);
 }
 FActorSpawnParameters P;P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
 Moon=GetWorld()->SpawnActor<ADirectionalLight>(FVector(0,0,4000),FRotator(-32,-36,0),P);
 if(Moon)
 {
  Moon->Tags.Add(TEXT("TropicalMoon"));auto* L=Cast<UDirectionalLightComponent>(Moon->GetLightComponent());L->SetMobility(EComponentMobility::Movable);L->SetAtmosphereSunLight(true);L->AtmosphereSunLightIndex=1;
  L->SetLightSourceAngle(.55f);L->SetLightColor(FLinearColor(.54f,.7f,1.f));L->SetIntensity(0);L->SetVolumetricScatteringIntensity(.65f);Extra.Add(Moon);
 }
 if(AActor* A=GetWorld()->SpawnActor<AActor>(AActor::StaticClass(),FTransform::Identity,P))
 {
  auto* C=NewObject<UVolumetricCloudComponent>(A);A->SetRootComponent(C);C->SetLayerBottomAltitude(1.8f);C->SetLayerHeight(3.f);
  if(auto* M=LoadObject<UMaterialInterface>(nullptr,TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst")))C->SetMaterial(M);
  C->RegisterComponent();A->Tags.Add(TEXT("TropicalClouds"));Extra.Add(A);
 }
 Apply();
}
void ARobotTropicalWeather::EndPlay(const EEndPlayReason::Type Reason)
{for(AActor* A:Extra)if(IsValid(A))A->Destroy();Extra.Reset();Super::EndPlay(Reason);}
FString ARobotTropicalWeather::Label() const
{
 const TCHAR* Time=CycleProgress<.16f?TEXT("Morning"):CycleProgress<.6f?TEXT("Daylight"):CycleProgress<.8f?TEXT("Sunset"):CycleProgress<.9f?TEXT("Dusk"):TEXT("Night");
 return FString::Printf(TEXT("%s %02d:%02d / %s"),Time,FMath::FloorToInt(Hour()),FMath::FloorToInt(FMath::Frac(Hour())*60),Rain>.6f?TEXT("squall"):Rain>.2f?TEXT("sea gusts"):TEXT("sea breeze"));
}
void ARobotTropicalWeather::Apply()
{
 UWorld* W=GetWorld();if(!W)return;const auto K=Day(CycleProgress);const float Twilight=Ease(.56f,.79f,CycleProgress),MoonFade=Ease(.62f,.86f,CycleProgress);const float Night=Ease(.79f,.94f,CycleProgress),Morning=1.f-Ease(.05f,.23f,CycleProgress);const float Sunset=Ease(.55f,.69f,CycleProgress)*(1.f-Ease(.81f,.9f,CycleProgress))*(1.f-Rain);
 for(TActorIterator<ADirectionalLight> I(W);I;++I)if(!I->Tags.Contains(TEXT("TropicalMoon")))
 {
  I->SetActorRotation(FRotator(-K.Elevation,K.Yaw,0));
  if(auto* L=Cast<UDirectionalLightComponent>(I->GetLightComponent()))
  {L->SetIntensity(K.Sun*FMath::Lerp(1.f,.3f,Rain));L->SetLightColor(FMath::Lerp(K.Color,FLinearColor(.68f,.77f,.9f),Rain*.65f));L->SetLightSourceAngle(.65f);L->SetAtmosphereSunLight(true);L->SetVolumetricScatteringIntensity(1.1f);L->SetEnableLightShaftOcclusion(true);L->SetEnableLightShaftBloom(CycleProgress<.81f&&Rain<.3f);L->SetBloomScale(.035f);L->SetBloomThreshold(6.f);L->bCastCloudShadows=Rain>.4f;}
 }
 if(Moon)if(auto* L=Cast<UDirectionalLightComponent>(Moon->GetLightComponent()))L->SetIntensity(.38f*MoonFade*FMath::Lerp(1.f,.5f,Rain));
 for(TActorIterator<ASkyLight> I(W);I;++I)if(auto* L=I->GetLightComponent())
 {if(!L->bRealTimeCapture)L->SetRealTimeCaptureEnabled(true);L->SetIntensity(FMath::Max(K.Ambient,.95f*Sunset)*FMath::Lerp(1.f,.76f,Rain));L->SetLightColor(FMath::Lerp(FMath::Lerp(FLinearColor(.9f,.96f,1.f),FLinearColor(1.f,.7f,.46f),Sunset*.7f),FLinearColor(.38f,.52f,.82f),Night));L->SetLowerHemisphereColor(FMath::Lerp(FLinearColor(.15f,.2f,.16f),FLinearColor(.025f,.04f,.07f),Night));L->bLowerHemisphereIsBlack=false;}
 for(TActorIterator<AExponentialHeightFog> I(W);I;++I)if(auto* F=I->GetComponent())
 {
  F->SetFogDensity(FMath::Lerp(.0026f+Morning*.002f,.028f,Rain));F->SetFogHeightFalloff(.24f);F->SetStartDistance(FMath::Lerp(4800.f,900.f,Rain));
  const FLinearColor Base=FMath::Lerp(FLinearColor(.51f,.69f,.76f),FLinearColor(.025f,.045f,.085f),Night);
  F->SetFogInscatteringColor(FMath::Lerp(FMath::Lerp(Base,FLinearColor(.68f,.35f,.23f),Sunset*.8f),FLinearColor(.28f,.35f,.43f),Rain*.7f));F->SetVolumetricFog(true);F->SetVolumetricFogScatteringDistribution(.58f);F->SetVolumetricFogExtinctionScale(.25f+Rain*.6f+Morning*.12f);
 }
 for(AActor* A:Extra)if(IsValid(A))if(auto* C=A->FindComponentByClass<UVolumetricCloudComponent>())
 {C->SetLayerBottomAltitude(FMath::Lerp(1.8f,.9f,Rain));C->SetLayerHeight(FMath::Lerp(3.f,7.f,Rain));C->SetGroundAlbedo(FColor(105,135,122));}
 for(TActorIterator<APostProcessVolume> I(W);I;++I)if(!I->Tags.Contains(TEXT("RobotVideoSettings")))
 {
  auto& S=I->Settings;S.bOverride_ColorSaturation=true;S.ColorSaturation=FVector4(1.02f,1.02f,1.02f,FMath::Lerp(1.02f,.88f,Night));
  S.bOverride_ColorContrast=true;S.ColorContrast=FVector4(1.02f,1.02f,1.02f,1.025f);S.bOverride_ColorGain=true;S.ColorGain=FVector4(1.01f+Sunset*.07f,1,.99f-Sunset*.06f,1);
  S.bOverride_ColorGainShadows=true;S.ColorGainShadows=FVector4(.98f,1,1.015f,1);S.bOverride_WhiteTemp=true;S.WhiteTemp=FMath::Lerp(6500.f,7200.f,Night);
  S.bOverride_BloomIntensity=true;S.BloomIntensity=.23f;S.bOverride_VignetteIntensity=true;S.VignetteIntensity=.16f;
  S.bOverride_AutoExposureMinBrightness=true;S.AutoExposureMinBrightness=FMath::Lerp(.8f,.18f,Twilight);S.bOverride_AutoExposureMaxBrightness=true;S.AutoExposureMaxBrightness=FMath::Lerp(3.f,.55f,Twilight);
  S.bOverride_AmbientOcclusionIntensity=true;S.AmbientOcclusionIntensity=.75f;S.bOverride_LumenSceneLightingQuality=true;S.LumenSceneLightingQuality=2.f;
  S.bOverride_LumenFinalGatherQuality=true;S.LumenFinalGatherQuality=2.f;S.bOverride_LumenReflectionQuality=true;S.LumenReflectionQuality=2.f;
  S.bOverride_FilmGrainIntensity=true;S.FilmGrainIntensity=0;
 }
 if(NightLights.IsEmpty())if(auto* A=ARobotArena::Find(this))
 {
  TArray<UPointLightComponent*> Lights;A->GetComponents(Lights);for(auto* L:Lights)if(L->ComponentHasTag(TEXT("TropicalNightLamp")))NightLights.Add(L,L->Intensity);
  TArray<UStaticMeshComponent*> Meshes;A->GetComponents(Meshes);for(auto* C:Meshes)if(C->ComponentHasTag(TEXT("TropicalNightLens")))if(auto* M=Cast<UMaterialInstanceDynamic>(C->GetMaterial(0)))NightLenses.AddUnique(M);
 }
 const float Lamps=Ease(.68f,.86f,CycleProgress);
 for(const auto& Pair:NightLights)if(Pair.Key.IsValid())Pair.Key->SetIntensity(Pair.Value*Lamps);
 for(const auto& M:NightLenses)if(M.IsValid())M->SetScalarParameterValue(TEXT("EmissiveStrength"),.12f+Lamps*3.f);
 if(Stars){Stars->SetScalarParameterValue(TEXT("Night"),Night*(1.f-Rain*.92f));StarDome->SetVisibility(Night>.001f);}
 if(MistMaterial)MistMaterial->SetScalarParameterValue(TEXT("Amount"),.14f*Morning+.035f*Rain);
 if(FireflyMaterial)FireflyMaterial->SetScalarParameterValue(TEXT("EmissiveStrength"),2.5f*Night);
 if(Fireflies)Fireflies->SetVisibility(Night>.15f);
 if(Water)Water->SetScalarParameterValue(TEXT("WaveScale"),FMath::Lerp(.8f,1.65f,Rain));
}
void ARobotTropicalWeather::Tick(float Dt)
{
 Super::Tick(Dt);float MatchSeconds=0,Desired=0;ERobotMatchState State=ERobotMatchState::Menu;
 if(auto* G=GetWorld()->GetAuthGameMode<ARobotDuelGameMode>())
 {State=G->State;if(G->War){MatchSeconds=G->War->T;Desired=G->War->BattleProgress();}}
 else if(auto* GS=ARobotNetGameState::Get(this))
 {
  State=GS->MatchState;MatchSeconds=GS->WarTime;const auto& D=URobotDuelDataSubsystem::D(this);const int Goal=GS->WarRounds>0?GS->WarRounds:D.War.KillTarget;
  const int K=GS->Economies.Num()>1?FMath::Max(GS->Economies[0].Kills,GS->Economies[1].Kills):0;
  Desired=GS->BattleRule==ERobotBattleRule::SectorControl?FMath::Max(FMath::Clamp(MatchSeconds/720.f,0.f,1.f),1.f-FMath::Min(GS->Control.Blue,GS->Control.Red)/ARobotWar::StartingReserves):ProgressFor(MatchSeconds,FMath::Max(300.f,D.War.TimeLimit*Goal/FMath::Max(1,D.War.KillTarget)),K,Goal);
 }
 if(State==ERobotMatchState::Over)Desired=1.f;
 if(Preview>=0)CycleProgress=Preview;
 else if(State==ERobotMatchState::Menu||State==ERobotMatchState::Countdown){CycleProgress=0.f;bClockReady=false;Rain=Target=NextIn=0.f;}
 else if(!bClockReady){CycleProgress=Desired;bClockReady=true;}
 else CycleProgress=FMath::FInterpConstantTo(CycleProgress,Desired,Dt,.12f);
 Clock=MatchSeconds;NextIn-=Dt;
 if(NextIn<=0)
 {
  // Deterministic squall windows: late joiners see the same weather phase.
  const float T=FMath::Fmod(MatchSeconds,300.f);
  Target=Ease(145.f,180.f,T)*(1.f-Ease(220.f,270.f,T))*.82f;
 }
 Rain=FMath::FInterpConstantTo(Rain,Target,Dt,.035f);ApplyIn-=Dt;if(ApplyIn<=0){Apply();ApplyIn=.6f;}
 FVector Cam=FVector::ZeroVector;if(auto* P=GetWorld()->GetFirstPlayerController())if(P->PlayerCameraManager)Cam=P->PlayerCameraManager->GetCameraLocation();
 const int Live=FMath::RoundToInt(Streaks.Num()*FMath::Clamp((Rain-.25f)/.6f,0.f,1.f));
 if(Live||LastRainCount)
 {
  Drops->SetVisibility(Live>0);
  for(int I=0;I<FMath::Max(Live,LastRainCount);++I)
  {
   if(I>=Live){Streaks[I]=FTransform(FVector(0,0,-100000));continue;}
   const float X=FMath::Fmod(I*233.7f+Clock*90,4400.f)-2200,Y=FMath::Fmod(I*617.3f-Clock*260+8800,4400.f)-2200;
   FVector P(Cam.X+X,Cam.Y+Y,0);P.Z=FMath::Max(FRobotGround::Z(P),float(Cam.Z)-300)+1500-FMath::Fmod(I*177.1f+Clock*1300,1600.f);
   Streaks[I]=FTransform(FRotator(-12,90,0),P,FVector(.006f,.006f,.55f));
  }
  Drops->BatchUpdateInstancesTransforms(0,Streaks,true,true);LastRainCount=Live;
 }
 ParticleIn-=Dt;if(ParticleIn>0)return;ParticleIn=.12f;
 if(Mist)
 {
  TArray<FTransform> P;
  for(int I=0;I<20;++I)
  {
   const float Z=(I<12?(I-6)*22.f:((I%2)?66.f:-66.f)+FMath::Sin(I*5.f)*11.f),X=I<12?RobotTropical::ShoreX(Z)-12.f:-42.f;
   FVector At=RobotTropical::At(X,Z,0);At.Z=FRobotGround::Z(At)+75+FMath::Sin(Clock*.15f+I)*12;
   P.Add(FTransform(FRotationMatrix::MakeFromZ((Cam-At).GetSafeNormal()).Rotator(),At,FVector(8.f+(I%3)*3.f,2.f,1)));
  }
  Mist->BatchUpdateInstancesTransforms(0,P,true,true);
 }
 if(Fireflies&&CycleProgress>.8f)
 {
  TArray<FTransform> P;
  for(int I=0;I<36;++I)
  {
   const float X=-48.f-18.f*FMath::Sin(I*3.17f),Z=FMath::Sin(I*2.73f)*89.f;
   FVector At=RobotTropical::At(X+FMath::Sin(Clock*.3f+I)*1.6f,Z+FMath::Cos(Clock*.4f+I)*1.6f,0);At.Z=FRobotGround::Z(At)+100+FMath::Sin(Clock*.6f+I)*55;
   P.Add(FTransform(FRotator::ZeroRotator,At,FVector(.016f+.02f*FMath::Pow(FMath::Max(0.f,FMath::Sin(Clock*1.7f+I*4.f)),8))));
  }
  Fireflies->BatchUpdateInstancesTransforms(0,P,true,true);
 }
}
namespace
{
 void Squall(const TArray<FString>& A,UWorld* W){if(auto* T=ARobotTropicalWeather::Find(W))T->SetSquall(A.Contains(TEXT("rain"))||A.Contains(TEXT("squall"))?1.f:0.f);}
 void TimeOfDay(const TArray<FString>& A,UWorld* W){if(auto* T=ARobotTropicalWeather::Find(W))T->SetDayPreview(A.Num()?FCString::Atof(*A[0]):-1.f);}
 FAutoConsoleCommandWithWorldAndArgs C1(TEXT("rd.Squall"),TEXT("Coral Cove weather: sun | squall"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Squall));
 FAutoConsoleCommandWithWorldAndArgs C2(TEXT("rd.CoveTime"),TEXT("Coral Cove preview: 0 morning, .7 golden hour, .8 sunset, 1 night; -1 automatic"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TimeOfDay));
}
