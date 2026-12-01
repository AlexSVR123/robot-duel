#include "RobotMarsWeather.h"
#include "RobotArt.h"
#include "RobotDesertArt.h"
#include "RobotFx.h"
#include "RobotProjectile.h"
#include "RobotVillageScenery.h"
#include "RobotArena.h"
#include "RobotDuelGameMode.h"
#include "RobotWar.h"
#include "RobotMarsLayout.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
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

ARobotMarsWeather::ARobotMarsWeather() { PrimaryActorTick.bCanEverTick = true; RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root")); }
ARobotMarsWeather* ARobotMarsWeather::Find(const UObject* C)
{ if (C && C->GetWorld()) for (TActorIterator<ARobotMarsWeather> I(C->GetWorld()); I; ++I) if (!I->IsActorBeingDestroyed()) return *I; return nullptr; }

float ARobotMarsWeather::FrontAt(float T)
{
	using RobotMars::Smooth;
	// a 260 s cycle: two minutes calm, a front builds over 35 s, holds, and clears; the first front comes at ~2 min
	const float P = FMath::Fmod(FMath::Max(0.f, T), 260.f);
	return Smooth(120.f, 155.f, P) * (1.f - Smooth(195.f, 235.f, P));
}

void ARobotMarsWeather::BeginPlay()
{
	Super::BeginPlay();
	auto Batch = [&](UStaticMesh* Shape, UMaterialInterface* Mat, int32 N, TArray<FTransform>& X)
	{
		auto* M = NewObject<UInstancedStaticMeshComponent>(this); M->SetupAttachment(RootComponent); M->SetStaticMesh(Shape); M->SetMaterial(0, Mat);
		M->SetMobility(EComponentMobility::Movable); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->SetCastShadow(false);
		M->bAffectDistanceFieldLighting = false; M->SetCanEverAffectNavigation(false); M->RegisterComponent();
		X.Init(FTransform(FVector(0, 0, -100000)), N); M->AddInstances(X, false, true); return M;
	};
	UMaterialInterface* DustM = FRobotDesertArt::Dust();
	if (!DustM) DustM = FRobotArt::SmokeCloudMaterial();
	Streams = Batch(FRobotShapes::Sphere(), DustM, 110, StreamX);
	// iron-oxide dust: warm, low opacity (custom data rgb + alpha, then the cloud animation inputs)
	Streams->SetCustomPrimitiveDataVector4(0, FVector4(.52f, .29f, .16f, .05f)); Streams->SetCustomPrimitiveDataVector4(4, FVector4(2, 0, 3, 0));
	Devils = Batch(FRobotShapes::Sphere(), DustM, 2 * 12, DevilX);
	Devils->SetCustomPrimitiveDataVector4(0, FVector4(.5f, .28f, .15f, .06f)); Devils->SetCustomPrimitiveDataVector4(4, FVector4(2, 0, 3, 0));
	Grains = Batch(FRobotShapes::Cube(), FRobotArt::Surface(this, FRobotSurface(FLinearColor(.48f, .26f, .13f), 0.f, .9f)), 260, GrainX);
	Apply();
}

FString ARobotMarsWeather::Label() const
{
	if (Density > .6f) return FString::Printf(TEXT("Dust front / sight %.0f m"), Sight());
	if (Density > .2f) return TEXT("Gusting regolith / -41 C");
	return TEXT("Thin wind / -38 C / 7 mbar");
}

void ARobotMarsWeather::Apply()
{
	UWorld* W = GetWorld(); if (!W) return;
	const float D = Density;
	for (TActorIterator<ADirectionalLight> I(W); I; ++I)
	{
		// low warm sun from the south-west quarter: long shadows across the lanes, the driver rail side-lit
		I->SetActorRotation(FRotator(-11.5f, 62.f, 0.f));
		if (auto* L = Cast<UDirectionalLightComponent>(I->GetLightComponent()))
		{
			L->SetIntensity(FMath::Lerp(10.f, 4.2f, D)); L->SetLightColor(FMath::Lerp(FLinearColor(1.f, .76f, .52f), FLinearColor(1.f, .66f, .42f), D));
			// a smaller solar disc than Earth's: crisp shadow edges that still keep detail in the shade
			L->SetLightSourceAngle(.38f); L->SetAtmosphereSunLight(true); L->SetVolumetricScatteringIntensity(.9f);
			L->SetEnableLightShaftOcclusion(true); L->SetEnableLightShaftBloom(D < .4f); L->SetBloomScale(.03f); L->SetBloomThreshold(6.f);
		}
	}
	for (TActorIterator<AActor> I(W); I; ++I)
		if (auto* A = I->FindComponentByClass<USkyAtmosphereComponent>())
		{
			// thin CO2 air with suspended dust: little Rayleigh scattering, strong warm Mie scattering and absorption
			A->SetRayleighScatteringScale(.0075f); A->SetRayleighScattering(FLinearColor(.62f, .4f, .24f)); A->SetRayleighExponentialDistribution(11.f);
			A->SetMieScatteringScale(FMath::Lerp(.0085f, .018f, D)); A->SetMieScattering(FLinearColor(1.f, .7f, .45f));
			A->SetMieAbsorptionScale(.0035f); A->SetMieAbsorption(FLinearColor(.18f, .34f, .55f));
			A->SetMieAnisotropy(.72f); A->SetMieExponentialDistribution(FMath::Lerp(4.5f, 6.5f, D));
			A->SetGroundAlbedo(FColor(118, 64, 36)); A->SetMultiScatteringFactor(1.f);
		}
	for (TActorIterator<ASkyLight> I(W); I; ++I) if (auto* L = I->GetLightComponent())
	{
		if (!L->bRealTimeCapture) L->SetRealTimeCaptureEnabled(true);
		L->SetIntensity(FMath::Lerp(.8f, 1.15f, D)); L->SetLightColor(FLinearColor(1.f, .84f, .7f));
		L->bLowerHemisphereIsBlack = false; L->SetLowerHemisphereColor(FLinearColor(.2f, .1f, .055f));
	}
	for (TActorIterator<AExponentialHeightFog> I(W); I; ++I) if (auto* F = I->GetComponent())
	{
		F->SetFogDensity(FMath::Lerp(.0026f, .019f, D)); F->SetFogHeightFalloff(FMath::Lerp(.045f, .07f, D)); F->SetStartDistance(FMath::Lerp(5500.f, 1600.f, D));
		F->SetFogInscatteringColor(FMath::Lerp(FLinearColor(.5f, .3f, .18f), FLinearColor(.56f, .32f, .18f), D));
		F->SetDirectionalInscatteringColor(FLinearColor(.75f, .42f, .2f)); F->SetDirectionalInscatteringExponent(6.f);
		F->SetFogMaxOpacity(FMath::Lerp(.82f, .95f, D));
		F->SetVolumetricFog(true); F->SetVolumetricFogScatteringDistribution(.7f); F->SetVolumetricFogExtinctionScale(FMath::Lerp(.25f, .6f, D));
		F->SetVolumetricFogAlbedo(FColor(230, 170, 130));
	}
	for (TActorIterator<APostProcessVolume> I(W); I; ++I) if (!I->Tags.Contains(TEXT("RobotVideoSettings")))
	{
		auto& S = I->Settings;
		S.bOverride_ColorSaturation = true; S.ColorSaturation = FVector4(.97f, .97f, .97f, .97f);
		S.bOverride_ColorContrast = true; S.ColorContrast = FVector4(1.08f, 1.08f, 1.08f, 1.08f);
		S.bOverride_ColorGain = true; S.ColorGain = FVector4(1.02f, 1.f, .98f, 1.f);
		S.bOverride_ColorGainShadows = true; S.ColorGainShadows = FVector4(.97f, .99f, 1.04f, 1.f); // cool shade keeps robots legible
		S.bOverride_BloomIntensity = true; S.BloomIntensity = .22f;
		S.bOverride_VignetteIntensity = true; S.VignetteIntensity = .2f;
		S.bOverride_AmbientOcclusionIntensity = true; S.AmbientOcclusionIntensity = .8f;
		S.bOverride_AutoExposureMinBrightness = true; S.AutoExposureMinBrightness = .7f;
		S.bOverride_AutoExposureMaxBrightness = true; S.AutoExposureMaxBrightness = 2.4f;
		S.bOverride_LumenSceneLightingQuality = true; S.LumenSceneLightingQuality = 1.5f;
		S.bOverride_LumenFinalGatherQuality = true; S.LumenFinalGatherQuality = 1.5f;
		S.bOverride_FilmGrainIntensity = true; S.FilmGrainIntensity = .03f;
		S.bOverride_SceneFringeIntensity = true; S.SceneFringeIntensity = .1f;
	}
}

void ARobotMarsWeather::FindStation()
{
	bStationFound = true;
	ARobotArena* A = ARobotArena::Find(this); if (!A) return;
	TArray<UInstancedStaticMeshComponent*> Isms; A->GetComponents(Isms);
	for (auto* C : Isms) if (C->ComponentHasTag(TEXT("MarsCoils")))
	{
		Coils = C; CoilX.Reset();
		for (int32 I = 0; I < C->GetInstanceCount(); ++I) { FTransform X; C->GetInstanceTransform(I, X, true); CoilX.Add(X.GetLocation().Y * .01f); }
	}
	TArray<UPointLightComponent*> Lights; A->GetComponents(Lights);
	for (auto* L : Lights) if (L->ComponentHasTag(TEXT("MarsBreech"))) { BreechLight = L; BreechBase = L->Intensity; }
	TArray<UStaticMeshComponent*> Meshes; A->GetComponents(Meshes);
	for (auto* M : Meshes)
	{
		if (M->ComponentHasTag(TEXT("MarsRadar"))) Radar.Add(M);
		if (M->ComponentHasTag(TEXT("MarsPumpBeam"))) PumpBeam.Add(M);
	}
	TArray<USceneComponent*> Scenes; A->GetComponents(Scenes);
	for (auto* S : Scenes) if (S->ComponentHasTag(TEXT("MarsVent"))) Vents.Add(S->GetComponentLocation());
}

void ARobotMarsWeather::Tick(float Dt)
{
	Super::Tick(Dt);
	Clock += Dt;
	if (!bStationFound && Clock > .2f) FindStation();
	// the front follows the authoritative match clock, so every online copy agrees, including late joins
	float MatchT = Clock;
	if (auto* G = GetWorld()->GetAuthGameMode<ARobotDuelGameMode>()) { if (G->War) MatchT = G->War->T; }
	else if (auto* GS = GetWorld()->GetGameState()) MatchT = GS->GetServerWorldTimeSeconds();
	const float Want = Forced >= 0.f ? Forced : FrontAt(MatchT);
	Density = FMath::FInterpConstantTo(Density, Want, Dt, Forced >= 0.f ? .5f : .03f);
	ApplyIn -= Dt; if (ApplyIn <= 0.f) { Apply(); ApplyIn = .5f; }

	// ---- the station: a charge sweep up the rail every 28 s
	CoilPhase = FMath::Fmod(GetWorld()->GetTimeSeconds(), 28.f);
	if (Coils.IsValid() && CoilX.Num())
	{
		const float Sweep = (CoilPhase - 3.f) / 3.2f; // 0..1 while the pulse runs from breech to muzzle
		const float Front = RobotMars::RailX0 + Sweep * (RobotMars::RailEnd - RobotMars::RailX0);
		const float Build = RobotMars::Smooth(0.f, 3.f, CoilPhase) * (1.f - RobotMars::Smooth(3.f, 4.f, CoilPhase));
		for (int32 I = 0; I < CoilX.Num(); ++I)
		{
			const float X = CoilX[I];
			float V = .03f + .02f * FMath::Sin(GetWorld()->GetTimeSeconds() * 1.3f + X * .05f);
			V += Build * FMath::Exp(-(X - RobotMars::RailX0) / 40.f) * .8f;
			if (Sweep > 0.f && Sweep < 1.2f) V += FMath::Exp(-FMath::Square((X - Front) / 28.f)) * 1.1f;
			Coils->SetCustomDataValue(I, 0, V, false);
		}
		Coils->MarkRenderStateDirty();
	}
	if (BreechLight.IsValid())
	{
		const float Build = RobotMars::Smooth(0.f, 3.f, CoilPhase) * (1.f - RobotMars::Smooth(3.f, 4.5f, CoilPhase));
		BreechLight->SetIntensity(BreechBase * (.35f + 2.6f * Build + .08f * FMath::Sin(Clock * 31.f)));
	}
	for (auto& R : Radar) if (R.IsValid()) R->AddLocalRotation(FRotator(0.f, 14.f * Dt, 0.f));
	for (auto& B : PumpBeam) if (B.IsValid()) { FRotator Rr = B->GetRelativeRotation(); Rr.Pitch = 16.f * FMath::Sin(Clock * .85f); B->SetRelativeRotation(Rr); }
	VentIn -= Dt;
	if (VentIn <= 0.f && GetNetMode() != NM_DedicatedServer)
	{
		VentIn = FMath::FRandRange(5.f, 9.f);
		// thin air: a short pale puff that spreads and falls out within seconds
		for (const FVector& V : Vents) FRobotFx::Smoke(this, V, .9f, 2.2f, .05f, FVector(.4f, .2f, .5f));
	}

	ParticleIn -= Dt; if (ParticleIn > 0.f) return; ParticleIn = .05f;
	FVector Cam = FVector::ZeroVector;
	if (auto* P = GetWorld()->GetFirstPlayerController()) if (P->PlayerCameraManager) Cam = P->PlayerCameraManager->GetCameraLocation();
	const float T = Clock, Wind = 4.f + 9.f * Density;
	const FVector2D WindDir = FVector2D(.82f, .57f);
	// low dust streams over the whole crater in world space (a spectator jump never teleports the weather)
	for (int32 I = 0; I < StreamX.Num(); ++I)
	{
		const float Life = 14.f + (I % 5) * 2.f, Age = FMath::Fmod(T + I * 3.71f, Life), K = Age / Life;
		const float Span = 2.f * RobotMars::Radius;
		const float U = FMath::Fmod(I * 97.31f + (T - Age) * 3.3f, Span) - Span * .5f, V = FMath::Fmod(I * 53.17f + 7.f, Span) - Span * .5f;
		FVector2D P = FVector2D(U, V) + WindDir * (Age * Wind);
		FVector Pw(P.Y * 100.f, P.X * 100.f, 0.f); Pw.Z = FRobotGround::Z(Pw) + 60.f + 50.f * K;
		const float A = FMath::Sin(K * PI) * (.55f + Density * .9f);
		StreamX[I] = FTransform(FRotator(0.f, FMath::RadiansToDegrees(FMath::Atan2(WindDir.X, WindDir.Y)), 0.f), Pw, FVector(9.f + 6.f * K, 2.4f + K * 1.5f, .55f + .45f * K) * A);
	}
	Streams->SetCustomPrimitiveDataFloat(3, .035f + .07f * Density); Streams->SetCustomPrimitiveDataFloat(5, T);
	Streams->BatchUpdateInstancesTransforms(0, StreamX, true, true);
	// two dust devils wander the open ground for ~40 s out of every two minutes
	for (int32 Dv = 0; Dv < 2; ++Dv)
	{
		const float Cy = FMath::Fmod(T + Dv * 61.f, 120.f), On = RobotMars::Smooth(0.f, 6.f, Cy) * (1.f - RobotMars::Smooth(34.f, 42.f, Cy));
		const float Sx = Dv ? 70.f : -40.f, Sz = Dv ? -150.f : 160.f;
		const FVector2D C(Sx + 30.f * FMath::Sin(T * .05f + Dv) + Cy * 1.2f, Sz + 25.f * FMath::Cos(T * .04f + Dv * 2.f) - Cy * .8f * (Dv ? -1.f : 1.f));
		for (int32 J = 0; J < 12; ++J)
		{
			const float H = J / 11.f, Ang = T * (3.f - H) + J * .9f;
			FVector P(C.Y * 100.f, C.X * 100.f, 0.f); P.Z = FRobotGround::Z(P) + 50.f + H * 2600.f;
			P += FVector(FMath::Cos(Ang), FMath::Sin(Ang), 0.f) * (40.f + H * 220.f);
			DevilX[Dv * 12 + J] = FTransform(FRotator(0.f, FMath::RadiansToDegrees(Ang), 0.f), P, FVector(1.f + H * 5.f, 1.f + H * 5.f, 1.2f + H * .8f) * On * (1.f - .35f * H));
		}
	}
	Devils->SetCustomPrimitiveDataFloat(5, T); Devils->BatchUpdateInstancesTransforms(0, DevilX, true, true);
	// grains streaking past the camera while it gusts (hidden when calm)
	const int32 Live = FMath::RoundToInt(GrainX.Num() * FMath::Clamp((Density - .15f) / .6f, 0.f, 1.f));
	for (int32 I = 0; I < GrainX.Num(); ++I)
	{
		if (I >= Live) { GrainX[I] = FTransform(FVector(0, 0, -100000)); continue; }
		const float X = FMath::Fmod(I * 233.7f + T * (500.f + Density * 900.f), 5000.f) - 2500.f, Y = FMath::Fmod(I * 617.3f + T * 340.f, 5000.f) - 2500.f;
		FVector P(Cam.X + X, Cam.Y + Y, 0.f); P.Z = FRobotGround::Z(P) + 20.f + FMath::Fmod(I * 177.1f + T * 60.f, 260.f + Density * 500.f);
		GrainX[I] = FTransform(FRotator(0.f, 35.f, 0.f), P, FVector(.05f, .008f, .008f) * (.7f + Density));
	}
	Grains->BatchUpdateInstancesTransforms(0, GrainX, true, true);
}

namespace
{
	void MarsDust(const TArray<FString>& A, UWorld* W)
	{
		if (auto* M = ARobotMarsWeather::Find(W))
		{
			if (A.Contains(TEXT("front"))) M->Force(1.f); else if (A.Contains(TEXT("calm"))) M->Force(0.f); else M->Auto();
		}
	}
	FAutoConsoleCommandWithWorldAndArgs MarsDustCmd(TEXT("rd.MarsDust"), TEXT("MARS 2230 weather: calm | front | auto"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&MarsDust));
}
