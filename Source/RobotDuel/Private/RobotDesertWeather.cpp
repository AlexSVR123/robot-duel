#include "RobotDesertWeather.h"
#include "RobotArt.h"
#include "RobotDesertArt.h"
#include "RobotFx.h"
#include "RobotProjectile.h"
#include "RobotVillageScenery.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/GameStateBase.h"
#include "HAL/IConsoleManager.h"

ARobotDesertWeather::ARobotDesertWeather(){PrimaryActorTick.bCanEverTick=true;RootComponent=CreateDefaultSubobject<USceneComponent>(TEXT("Root"));}
ARobotDesertWeather* ARobotDesertWeather::Find(const UObject* C){if(C && C->GetWorld())for(TActorIterator<ARobotDesertWeather> I(C->GetWorld());I;++I)if(!I->IsActorBeingDestroyed())return *I;return nullptr;}
void ARobotDesertWeather::BeginPlay()
{
	Super::BeginPlay();
	auto Batch=[&](UStaticMesh* Shape,UMaterialInterface* Mat){auto* M=NewObject<UInstancedStaticMeshComponent>(this);M->SetupAttachment(RootComponent);M->SetStaticMesh(Shape);M->SetMaterial(0,Mat);M->SetMobility(EComponentMobility::Movable);M->SetCollisionEnabled(ECollisionEnabled::NoCollision);M->SetCastShadow(false);M->bAffectDistanceFieldLighting=false;M->SetCanEverAffectNavigation(false);M->RegisterComponent();return M;};
	Dust=Batch(FRobotShapes::Sphere(),FRobotDesertArt::Dust());Dust->SetCustomPrimitiveDataVector4(0,FVector4(.47f,.30f,.14f,.07f));Dust->SetCustomPrimitiveDataVector4(4,FVector4(2,0,3,0));
	Motes=Batch(FRobotShapes::Cube(),FRobotArt::Surface(this,FRobotSurface(FLinearColor(.65f,.45f,.22f),0.f,.8f)));
	Clouds.Init(FTransform(FVector(0,0,-100000)),84);Grains.Init(FTransform(FVector(0,0,-100000)),380);Dust->AddInstances(Clouds,false,true);Motes->AddInstances(Grains,false,true);Apply();
}
FString ARobotDesertWeather::Label()const{return Density>.65f?FString::Printf(TEXT("Sandstorm / sight %.0fm"),Sight()):Density>.3f?FString(TEXT("Blowing dust / gusts")):FString(TEXT("Dry wind / 38 C"));}
void ARobotDesertWeather::Apply()
{
	for(TActorIterator<ADirectionalLight>I(GetWorld());I;++I){I->SetActorRotation(FRotator(-23.f,116.f,0));if(auto* L=Cast<UDirectionalLightComponent>(I->GetLightComponent())){L->SetIntensity(FMath::Lerp(8.f,3.5f,Density));L->SetLightColor(FLinearColor(1,.78f,.53f));L->SetLightSourceAngle(.8f);}}
	for(TActorIterator<ASkyLight>I(GetWorld());I;++I){auto* L=I->GetLightComponent();L->SetIntensity(.95f);L->SetLightColor(FLinearColor(.68f,.78f,1.f));}
	for(TActorIterator<AExponentialHeightFog>I(GetWorld());I;++I){auto* F=I->GetComponent();F->SetFogDensity(FMath::Lerp(.004f,.038f,Density));F->SetFogHeightFalloff(.025f);F->SetStartDistance(FMath::Lerp(4500.f,600.f,Density));F->SetFogInscatteringColor(FLinearColor(.57f,.36f,.18f));F->SetVolumetricFog(true);F->SetVolumetricFogScatteringDistribution(.65f);F->SetVolumetricFogExtinctionScale(.6f);}
	for(TActorIterator<APostProcessVolume>I(GetWorld());I;++I){if(I->Tags.Contains(TEXT("RobotVideoSettings")))continue;auto& S=I->Settings;S.bOverride_BloomIntensity=true;S.BloomIntensity=.22f;S.bOverride_ColorSaturation=true;S.ColorSaturation=FVector4(.96f,.96f,.96f,1);S.bOverride_VignetteIntensity=true;S.VignetteIntensity=.18f;}
}
void ARobotDesertWeather::Tick(float Dt)
{
	Super::Tick(Dt);Clock+=Dt;NextIn-=Dt;
	if(NextIn<=0){Target=Target>.5f?.12f:.85f;NextIn=Target>.5f?85.f:180.f;}
	Density=FMath::FInterpConstantTo(Density,Target,Dt,.012f);ApplyIn-=Dt;if(ApplyIn<=0){Apply();ApplyIn=.4f;}
	// The online copies reconstruct the same storm from the authoritative world clock, including late joins.
	if(GetNetMode()!=NM_Standalone)if(auto* G=GetWorld()->GetGameState()){float P=FMath::Fmod(G->GetServerWorldTimeSeconds(),330.f);auto S=[](float A,float B,float X){float T=FMath::Clamp((X-A)/(B-A),0.f,1.f);return T*T*(3-2*T);};Density=.12f+.78f*S(150,200,P)*(1-S(265,330,P));}
	if(FMath::Fmod(Clock,1.1f)<Dt && GetNetMode()!=NM_DedicatedServer)FRobotFx::Smoke(this,FVector(750,0,FRobotGround::Z(750,0)+300),.55f,4.f,.28f,FVector(1.8f,.6f,.65f));
	FVector Cam=FVector::ZeroVector;if(auto* P=GetWorld()->GetFirstPlayerController())if(P->PlayerCameraManager)Cam=P->PlayerCameraManager->GetCameraLocation();
	// Cloud banks live in world space, so a spectator camera cannot teleport the weather.
	for(int32 I=0;I<Clouds.Num();++I){float X=FMath::Fmod(I*37.27f+Clock*(2.f+Density*8.f)+310.f,620.f)-310.f;float Y=FMath::Fmod(I*81.13f+Clock*.65f+310.f,620.f)-310.f;FVector P(X*100,Y*100,0);P.Z=FRobotGround::Z(P)+130.f+90.f*FMath::Sin(I*7.1f+Clock*.18f);const float A=.65f+.35f*FMath::Sin(Clock*.23f+I);Clouds[I]=FTransform(FRotator(8,25+I*17.f,0),P,FVector(17.f,5.5f,1.1f)*(A*(.7f+Density)));}
	Dust->SetCustomPrimitiveDataFloat(3,.045f+Density*.09f);Dust->SetCustomPrimitiveDataFloat(5,Clock);Dust->BatchUpdateInstancesTransforms(0,Clouds,true,true);
	for(int32 I=0;I<Grains.Num();++I){const float X=FMath::Fmod(I*233.7f+Clock*(330.f+Density*850.f),5000.f)-2500.f,Y=FMath::Fmod(I*617.3f+Clock*120.f,5000.f)-2500.f;FVector P(Cam.X+X,Cam.Y+Y,0);P.Z=FRobotGround::Z(P)+25.f+FMath::Fmod(I*177.1f+Clock*80.f,300.f+Density*900.f);Grains[I]=FTransform(FRotator(0,18,0),P,FVector(.055f,.009f,.009f)*(.7f+Density));}
	Motes->BatchUpdateInstancesTransforms(0,Grains,true,true);
}
namespace{void Sand(const TArray<FString>& A,UWorld* W){if(auto* D=ARobotDesertWeather::Find(W))D->SetStorm(A.Contains(TEXT("storm"))?1.f:0.f);}FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.Sand"),TEXT("Cinderwake weather: clear | storm"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Sand));}
