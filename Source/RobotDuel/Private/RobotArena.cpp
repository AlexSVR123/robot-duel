#include "RobotArena.h"
#include "HAL/IConsoleManager.h"
#include "RobotDuelGameMode.h"
#include "RobotNet.h"
#include "RobotBlastModel.h"

#include "RobotArt.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "RobotDuelData.h"
#include "RobotScars.h"
#include "RobotSound.h"
#include "RobotFx.h"
#include "RobotEnvironmentArt.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/CollisionProfile.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "EngineUtils.h"
#include "RobotPawn.h"
#include "Components/BoxComponent.h"
#include "RobotAtmosphere.h"
#include "RobotVillageScenery.h"
#include "RobotVillageBattle.h"
#include "RobotNav.h"
#include "RobotCityArt.h"

namespace
{
	FLinearColor Hex(const TCHAR* H) { return URobotDuelDataSubsystem::HexColor(H); }
	/** Point on a circle of radius Rm (metres) at prototype angle A (0 = +z), in Unreal cm. */
	FVector2D Rad(float A, float Rm) { return ARobotArena::ToUE(FMath::Sin(A) * Rm, FMath::Cos(A) * Rm); }

	// the looks used round the arena
	FRobotSurface LFloor(float SizeM) { return FRobotSurface(Hex(TEXT("#8c9092")), 0.05f, 0.85f).Base(TEXT("Panels"), SizeM / 6.f).Detail(TEXT("Grain"), SizeM / 1.7f, 0.6f); }
	FRobotSurface LApron(float SizeM) { return FRobotSurface(Hex(TEXT("#3c4042")), 0.f, 0.95f).Base(TEXT("Grain"), SizeM / 9.f); }
	FRobotSurface LWall() { return FRobotSurface(FLinearColor::White, 0.25f, 0.7f).Base(TEXT("Stripe")).Detail(TEXT("Grain"), 3.f, 0.5f); }
	FRobotSurface LDarkMetal() { return FRobotSurface(Hex(TEXT("#2b3034")), 0.75f, 0.38f).Detail(TEXT("Grain"), 2.f, 0.6f); }
	FRobotSurface LConcrete() { return FRobotSurface(Hex(TEXT("#9a9c9b")), 0.f, 0.9f).Base(TEXT("Grain"), 1.f).Detail(TEXT("Grain"), 6.f, 0.5f); }
	FRobotSurface LHazard() { return FRobotSurface(FLinearColor::White, 0.3f, 0.6f).Base(TEXT("Stripe"), 1.f); }
	FRobotSurface LYellow() { return FRobotSurface(Hex(TEXT("#d6a92a")), 0.35f, 0.5f).Detail(TEXT("Grain"), 2.f, 0.6f); }
	FRobotSurface LStands() { return FRobotSurface(Hex(TEXT("#2a3238")), 0.1f, 0.92f).Base(TEXT("Grain"), 2.f).Detail(TEXT("Panels"), 3.f, 0.4f); }
	FRobotSurface LPole() { return FRobotSurface(Hex(TEXT("#30363b")), 0.7f, 0.45f).Detail(TEXT("Grain"), 3.f, 0.5f); }
	FRobotSurface LLamp() { return FRobotSurface(Hex(TEXT("#fff6dd")), 0.f, 0.3f).Glow(Hex(TEXT("#fff1c8")), 30.f); }
	FRobotSurface LStrip(const FLinearColor& C, float S) { return FRobotSurface(Hex(TEXT("#1a1d20")), 0.f, 0.4f).Glow(C, S); }
	FRobotSurface LContainer(const FLinearColor& C) { return FRobotSurface(C, 0.4f, 0.55f).Base(TEXT("Ribs"), 3.f).Detail(TEXT("Grain"), 2.f, 0.5f); }
	FRobotSurface LCrate() { return FRobotSurface(Hex(TEXT("#c49460")), 0.05f, 0.8f).Base(TEXT("Crate")).Detail(TEXT("Grain"), 2.f, 0.4f); }
}

ARobotArena::ARobotArena()
{
	PrimaryActorTick.bCanEverTick = true; // only the village's trampling uses it
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

ARobotArena* ARobotArena::Find(const UObject* WorldContext)
{
	UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!W) return nullptr;
	for (TActorIterator<ARobotArena> It(W); It; ++It) return *It;
	return nullptr;
}

UMaterialInterface* ARobotArena::Mat(FName Key, const FRobotSurface& Look)
{
	if (TObjectPtr<UMaterialInterface>* M = Mats.Find(Key)) return *M;
	UMaterialInterface* M = FRobotArt::Surface(this, Look);
	Mats.Add(Key, M);
	return M;
}

UStaticMeshComponent* ARobotArena::Piece(UStaticMesh* Mesh, USceneComponent* Parent, const FVector& LocCm, const FRotator& Rot, const FVector& SizeM, UMaterialInterface* M, bool bCollide, bool bShadow)
{
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetStaticMesh(Mesh);
	C->SetMaterial(0, M);
	FString ImpactHint;for(const auto& Pair:Mats)if(Pair.Value==M){ImpactHint=Pair.Key.ToString();break;}FRobotFx::TagSurface(C,ImpactHint);
	C->SetMobility(EComponentMobility::Movable);
	C->SetupAttachment(Parent ? Parent : RootComponent.Get());
	if (Parent)
	{
		C->SetRelativeLocationAndRotation(LocCm, Rot);
		C->SetRelativeScale3D(SizeM);
	}
	else
	{
		C->SetWorldLocationAndRotation(LocCm, Rot);
		C->SetWorldScale3D(SizeM);
	}
	C->SetCollisionProfileName(bCollide ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
	if(!bCollide && C->ComponentHasTag(TEXT("ImpactGroundLayer")) && SizeM.Z<=.2f && SizeM.X>2.f && SizeM.Y>2.f && LocCm.Z>=-2.f && LocCm.Z<35.f)
	{
		C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);C->SetCollisionObjectType(ECC_WorldStatic);C->SetCollisionResponseToAllChannels(ECR_Ignore);C->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
	}
	if(!bCollide && Mesh==FRobotShapes::Cylinder() && C->ComponentHasTag(TEXT("ImpactMetal")) && SizeM.Z>.5f && SizeM.X<3.f && SizeM.Y<3.f)
	{
		C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);C->SetCollisionObjectType(ECC_WorldStatic);C->SetCollisionResponseToAllChannels(ECR_Ignore);C->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
	}
	C->SetCastShadow(bShadow);
	C->SetCanEverAffectNavigation(false);
	C->RegisterComponent();
	Pieces.Add(C);
	return C;
}

UStaticMeshComponent* ARobotArena::Solid(const FVector& LocCm, const FVector& SizeM, float YawDeg, UMaterialInterface* M, bool bBlock, bool bRingWall)
{
	UStaticMeshComponent* C = Piece(FRobotShapes::Cube(), nullptr, LocCm, FRotator(0.f, YawDeg, 0.f), SizeM, M, bBlock);
	if (bBlock)
	{
		FArenaBlock B;
		B.C = FVector2D(LocCm.X, LocCm.Y);
		B.Half = FVector2D(SizeM.X, SizeM.Y) * RD_M * 0.5f;
		B.Yaw = FMath::DegreesToRadians(YawDeg);
		B.bRingWall = bRingWall;
		Blocks.Add(B);
	}
	return C;
}

UStaticMeshComponent* ARobotArena::GlowRing(const FVector2D& XY, float RadiusM, float ZCm, const FLinearColor& Color, float Brightness)
{
	const FName Key(TEXT("fxring"));
	UMaterialInterface* M = nullptr;
	if (TObjectPtr<UMaterialInterface>* Found = Mats.Find(Key)) M = *Found;
	else { M = FRobotArt::FxAdd(this, TEXT("Ring"), false); Mats.Add(Key, M); }
	UStaticMeshComponent* C = Piece(FRobotShapes::Plane(), nullptr, FVector(XY.X, XY.Y, ZCm), FRotator::ZeroRotator, FVector(RadiusM * 2.f, RadiusM * 2.f, 1.f), M, false, false);
	C->SetCustomPrimitiveDataVector4(0, FVector4(Color.R * Brightness, Color.G * Brightness, Color.B * Brightness, 1.f));
	return C;
}

UStaticMeshComponent* ARobotArena::GlowShape(UStaticMesh* Shape, const FVector& LocCm, const FVector& SizeM, const FLinearColor& Color, float Brightness)
{
	UStaticMeshComponent* C = Piece(Shape, nullptr, LocCm, FRotator::ZeroRotator, SizeM, FRobotArt::FxAdd(this), false, false);
	C->SetCustomPrimitiveDataVector4(0, FVector4(Color.R * Brightness, Color.G * Brightness, Color.B * Brightness, 1.f));
	return C;
}

void ARobotArena::SpawnLights(bool bSunny)
{
	UWorld* W = GetWorld();
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	// only add sky / fog / grading if the level has none (a hand-made level keeps its own)
	bool bHasSun = false;
	for (TActorIterator<ADirectionalLight> It(W); It; ++It) { bHasSun = true; break; }
	if (!bHasSun)
	{
		// dusk, floodlit: low warm sun, cool sky. The city park: a high, bright midday sun
		if (ADirectionalLight* Sun = W->SpawnActor<ADirectionalLight>(FVector(0, 0, 5000), bSunny ? FRotator(-52.f, 40.f, 0.f) : FRotator(-24.f, 35.f, 0.f), P))
		{
			Sun->SetMobility(EComponentMobility::Movable);
			if (UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(Sun->GetLightComponent()))
			{
				L->SetIntensity(bSunny ? 10.f : 5.f);
				L->SetLightColor(Hex(bSunny ? TEXT("#fff4e2") : TEXT("#ffe2bf")));
				L->SetAtmosphereSunLight(true);
				L->SetVolumetricScatteringIntensity(1.2f);
			}
			Spawned.Add(Sun);
		}
		if (AActor* Sky = W->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, P))
		{
			USkyAtmosphereComponent* Atm = NewObject<USkyAtmosphereComponent>(Sky);
			Sky->SetRootComponent(Atm);
			Atm->RegisterComponent();
			Spawned.Add(Sky);
		}
		if (ASkyLight* SL = W->SpawnActor<ASkyLight>(FVector(0, 0, 1000), FRotator::ZeroRotator, P))
		{
			if (USkyLightComponent* C = SL->GetLightComponent())
			{
				C->SetMobility(EComponentMobility::Movable);
				C->SetIntensity(bSunny ? 1.5f : 1.1f);
				C->SetLightColor(Hex(bSunny ? TEXT("#d8e8f6") : TEXT("#c4d6e6")));
				C->RecaptureSky();
				// capture again once the sky has rendered a few frames
				TWeakObjectPtr<USkyLightComponent> WC = C;
				FTimerHandle H;
				W->GetTimerManager().SetTimer(H, [WC]() { if (WC.IsValid()) WC->RecaptureSky(); }, 0.6f, false);
			}
			Spawned.Add(SL);
		}
		if (AExponentialHeightFog* Fog = W->SpawnActor<AExponentialHeightFog>(FVector::ZeroVector, FRotator::ZeroRotator, P))
		{
			if (UExponentialHeightFogComponent* F = Fog->GetComponent())
			{
				F->SetFogDensity(bSunny ? 0.005f : 0.018f);
				F->SetFogHeightFalloff(0.18f);
				F->SetStartDistance(bSunny ? 4000.f : 1500.f);
				F->SetFogInscatteringColor(Hex(bSunny ? TEXT("#a9c6e0") : TEXT("#2a3a46")));
				F->SetVolumetricFog(true);
				F->SetVolumetricFogScatteringDistribution(0.55f);
				F->SetVolumetricFogExtinctionScale(0.6f);
			}
			Spawned.Add(Fog);
		}
	}
	bool bHasPP = false;
	for (TActorIterator<APostProcessVolume> It(W); It; ++It) { if (!It->Tags.Contains(TEXT("RobotVideoSettings"))) { bHasPP = true; break; } } // the settings volume sits on top, it is not the arena grade
	if (!bHasPP)
		if (APostProcessVolume* PP = W->SpawnActor<APostProcessVolume>(APostProcessVolume::StaticClass(), FTransform::Identity, P))
		{
			PP->bUnbound = true;
			FPostProcessSettings& S = PP->Settings;
			S.bOverride_BloomIntensity = true; S.BloomIntensity = 0.85f;
			S.bOverride_VignetteIntensity = true; S.VignetteIntensity = bSunny ? 0.25f : 0.45f;
			S.bOverride_ColorSaturation = true; S.ColorSaturation = bSunny ? FVector4(1.12f, 1.12f, 1.12f, 1.f) : FVector4(1.06f, 1.06f, 1.06f, 1.f);
			S.bOverride_ColorContrast = true; S.ColorContrast = FVector4(1.08f, 1.08f, 1.08f, 1.f);
			S.bOverride_ColorGain = true; S.ColorGain = FVector4(1.02f, 1.f, 0.97f, 1.f);
			S.bOverride_FilmGrainIntensity = true; S.FilmGrainIntensity = 0.05f;
			S.bOverride_SceneFringeIntensity = true; S.SceneFringeIntensity = 0.25f;
			S.bOverride_AmbientOcclusionIntensity = true; S.AmbientOcclusionIntensity = 0.6f;
			S.bOverride_LensFlareIntensity = true; S.LensFlareIntensity = 0.25f;
			Spawned.Add(PP);
		}
}

void ARobotArena::Build(const FMapDef& Map, bool bWar)
{
	MapDef = Map;
	bWarMap = bWar;
	FRobotNav::Clear(); // a map with mountains builds its own route grid (BuildWinter)
	const float R = Map.Radius;
	RadiusCm = R * RD_M;
	const bool bCity = Map.Theme == TEXT("city");
	const bool bVillage = Map.Theme == TEXT("village");
	const bool bWinter = Map.Theme == TEXT("winter");
	// Coral Cove shares the open-terrain rules of Cinderwake (real ground, hidden boundary wall, its own point markers)
	const bool bTropical = Map.Theme == TEXT("tropical");
	// MARS 2230 too: real ground, hidden boundary (the crater wall), its own point markers
	const bool bMars = Map.Theme == TEXT("mars");
	const bool bDesert = Map.Theme == TEXT("desert") || bTropical || bMars;
	SpawnLights(bCity || bVillage || bWinter || bDesert);

	// floor (top at Z = 0), painted markings and the apron outside the wall (the city park: lawn inside, streets outside)
	const float FloorM = (R + 2.f) * 2.f;
	const float ApronM = (R + 60.f) * 2.f;
	// Sunshine City: Afterlight stands on real ground too (crowned streets, gutters, the flooded court: RobotCityGround.cpp)
	ARobotVillageScenery* CityGround = bCity && FRobotCityArt::HasArt() ? ARobotVillageScenery::Create(this, Map) : nullptr;
	if (CityGround) Spawned.Add(CityGround);
	else if (bVillage || bWinter || bDesert)
	{
		// the village (and the winter mountains) lie on real ground: hills, a hollow with a pond, rolling fields (RobotVillageGround.cpp);
		// the flat meadow is only the fallback if the terrain could not be made
		if (AActor* Sc = ARobotVillageScenery::Create(this, Map)) Spawned.Add(Sc);
		else
		{
			Solid(FVector(0, 0, -50.f), FVector(FloorM, FloorM, 1.f), 0.f, RobotEnvironmentArt::Surface(this,TEXT("Grass"),FLinearColor(.83f,.86f,.74f),.8f,.97f), true);
			Solid(FVector(0, 0, -60.f), FVector(ApronM, ApronM, 1.f), 0.f, Mat(TEXT("fields"), FRobotSurface(Hex(TEXT("#8a8f4a")), 0.f, 0.95f).Base(TEXT("Ribs"), ApronM / 14.f).Detail(TEXT("Grain"), ApronM / 3.f, 0.6f)), false);
		}
	}
	else if (bCity)
	{
		Solid(FVector(0, 0, -50.f), FVector(FloorM, FloorM, 1.f), 0.f, RobotEnvironmentArt::Surface(this,TEXT("Grass"),FLinearColor(.84f,.9f,.78f),.9f,.96f), true);
		Solid(FVector(0, 0, -60.f), FVector(ApronM, ApronM, 1.f), 0.f, Mat(TEXT("street"), FRobotSurface(Hex(TEXT("#55585a")), 0.f, 0.9f).Base(TEXT("Grain"), ApronM / 8.f)), false);
	}
	else
	{
		Solid(FVector(0, 0, -50.f), FVector(FloorM, FloorM, 1.f), 0.f, Mat(TEXT("floor"), LFloor(FloorM)), true);
		Piece(FRobotShapes::Plane(), nullptr, FVector(0, 0, 1.f), FRotator::ZeroRotator, FVector((R + 0.6f) * 2.f, (R + 0.6f) * 2.f, 1.f),
			FRobotArt::Decal(this, TEXT("Markings"), FLinearColor::White, 0.7f), false, false);
		Solid(FVector(0, 0, -60.f), FVector(ApronM, ApronM, 1.f), 0.f, Mat(TEXT("apron"), LApron(ApronM)), false);
	}

	// ring wall: hazard-striped segments, a dark metal cap and a warm light strip along the inside
	const int32 N = bWar ? 96 : 44;
	const float Thick = bWar ? 1.2f : 1.1f, WH = Map.WallHeight;
	const float SegLen = 2.f * PI * (R + Thick) / N + 0.2f;
	// (the city park: a brick boundary wall with a stone coping, no light strip)
	UMaterialInterface* MWall = bVillage ? Mat(TEXT("planks"), FRobotSurface(Hex(TEXT("#6e5238")), 0.f, 0.9f).Base(TEXT("Ribs"), 6.f).Detail(TEXT("Grain"), 4.f, 0.6f)) : (bCity && FRobotCityArt::Mat(TEXT("MI_SC_KitConcrete"))) ? FRobotCityArt::Mat(TEXT("MI_SC_KitConcrete")) : bCity ? Mat(TEXT("brick"), FRobotSurface(Hex(TEXT("#9a5a40")), 0.f, 0.9f).Base(TEXT("Panels"), 4.f).Detail(TEXT("Grain"), 4.f, 0.6f)) : Mat(TEXT("wall"), LWall());
	UMaterialInterface* MCap = bVillage ? Mat(TEXT("fencecap"), FRobotSurface(Hex(TEXT("#4a3626")), 0.f, 0.85f)) : (bCity && FRobotCityArt::Mat(TEXT("MI_SC_KitMoss"))) ? FRobotCityArt::Mat(TEXT("MI_SC_KitMoss")) : bCity ? Mat(TEXT("coping"), FRobotSurface(Hex(TEXT("#cfc8b8")), 0.f, 0.8f).Detail(TEXT("Grain"), 3.f, 0.5f)) : Mat(TEXT("darkmetal"), LDarkMetal());
	UMaterialInterface* MStrip = Mat(TEXT("wallstrip"), LStrip(Hex(TEXT("#ffcf7a")), 8.f));
	for (int32 i = 0; i < N; ++i)
	{
		const float A = float(i) / N * 2.f * PI, Yaw = FMath::RadiansToDegrees(A);
		const FVector2D P = Rad(A, R + Thick);
		// on the village's ground the fence stands on the terrain and reaches down into it (0 on the flat maps)
		const float Gz = FRobotGround::Z(P.X, P.Y), Sink = FRobotGround::HasTerrain() ? 0.8f : 0.f;
		UStaticMeshComponent* Seg = Solid(FVector(P.X, P.Y, Gz + (WH - Sink) * 50.f), FVector(Thick, SegLen, WH + Sink), Yaw, MWall, true, true);
		// the mountains: the boundary is the foot of the cliffs (the terrain climbs steeply there, rocks line it); the wall only stops robots.
		// The village: BuildVillage stands its own fences, hedges and road barriers along the line (the streets carry on beyond)
		if (bWinter || bDesert || (bVillage && FRobotGround::HasTerrain())) { if (Seg) { Seg->SetVisibility(false); Seg->SetCastShadow(false); } continue; }
		Piece(FRobotShapes::Cube(), nullptr, FVector(P.X, P.Y, Gz + WH * 100.f + 8.f), FRotator(0.f, Yaw, 0.f), FVector(Thick + 0.25f, SegLen, 0.16f), MCap, false);
		if (bCity || bVillage) continue;
		const FVector2D S = Rad(A, R + Thick * 0.5f - 0.04f);
		Piece(FRobotShapes::Cube(), nullptr, FVector(S.X, S.Y, WH * 100.f - 30.f), FRotator(0.f, Yaw, 0.f), FVector(0.06f, SegLen * 0.86f, 0.07f), MStrip, false, false);
	}

	// pillars (cover the AI hides behind): concrete, a steel foot, a hazard-striped cap and a red warning lamp
	const float PH = bWar ? 8.f : 7.f;
	UMaterialInterface* MConc = Mat(TEXT("concrete"), LConcrete());
	UMaterialInterface* MHaz = Mat(TEXT("hazard"), LHazard());
	UMaterialInterface* MRed = Mat(TEXT("redlamp"), LStrip(Hex(TEXT("#ff3a2a")), 14.f));
	for (const FVector2D& Pp : Map.Pillars)
	{
		const FVector2D P = ToUE(Pp.X, Pp.Y);
		Pillars.Add(P);
		UStaticMeshComponent* Body = Solid(FVector(P.X, P.Y, PH * 50.f), FVector(3.f, 3.f, PH), 45.f, MConc);
		UStaticMeshComponent* Top = Piece(FRobotShapes::Cube(), nullptr, FVector(P.X, P.Y, PH * 100.f + 20.f), FRotator(0.f, 45.f, 0.f), FVector(3.3f, 3.3f, 0.4f), MHaz, false);
		Piece(FRobotShapes::Cube(), nullptr, FVector(P.X, P.Y, 30.f), FRotator(0.f, 45.f, 0.f), FVector(3.15f, 3.15f, 0.6f), MCap, false);
		UStaticMeshComponent* Lamp = Piece(FRobotShapes::Cube(), nullptr, FVector(P.X, P.Y, PH * 100.f + 52.f), FRotator(0.f, 45.f, 0.f), FVector(0.25f, 0.25f, 0.25f), MRed, false, false);
		Breakable(Body, 900.f, { Top, Lamp });
	}
	// low walls: protect legs only
	UMaterialInterface* MYel = Mat(TEXT("yellow"), LYellow());
	for (const FMapWall& Wl : Map.LowWalls)
	{
		const FVector2D P = ToUE(Wl.X, Wl.Z);
		UStaticMeshComponent* Body = Solid(FVector(P.X, P.Y, 80.f), FVector(1.f, Wl.Length, 1.6f), Wl.Rot, MConc);
		UStaticMeshComponent* Top = Piece(FRobotShapes::Cube(), nullptr, FVector(P.X, P.Y, 166.f), FRotator(0.f, Wl.Rot, 0.f), FVector(1.04f, Wl.Length + 0.04f, 0.12f), MYel, false);
		Breakable(Body, 420.f, { Top });
	}
	// shipping containers (war map)
	static const TCHAR* ContCols[] = { TEXT("#7a3b2a"), TEXT("#2f5a6e"), TEXT("#6d6a2c"), TEXT("#3f5f3a") };
	for (const FMapContainer& Cn : Map.Containers)
	{
		const FVector2D P = ToUE(Cn.X, Cn.Z);
		for (int32 k = 0; k < FMath::Max(1, Cn.Height); ++k)
		{
			const int32 Ci = (Cn.ColorIdx + k) % 4;
			if (UStaticMeshComponent* Box = Solid(FVector(P.X, P.Y, 130.f + k * 260.f), FVector(2.5f, 6.1f, 2.6f), Cn.Rot + k * Cn.Twist,
				Mat(FName(*FString::Printf(TEXT("container%d"), Ci)), LContainer(Hex(ContCols[Ci])))))
				Box->ComponentTags.Add(TEXT("Metal")); // steel: sparks, no chipped concrete
		}
	}

	if (bMars) BuildMars(Map, bWar);
	else if (bTropical) BuildTropical(Map, bWar);
	else if (bDesert) BuildDesert(Map, bWar);
	else if (bWinter) BuildWinter(Map, bWar);
	else if (bVillage) BuildVillage(Map, bWar);
	else if (bCity) BuildCity(Map, bWar);
	else BuildDressing(Map, bWar);

	SpawnProps();

	if (bWar)
	{
		const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
		const auto* Match=ARobotDuelGameMode::View(this);const bool bSector=Match && Match->IsSectorControl();
		// Income rings are replaced by the authoritative beacon radius in Sector Control.
		const TArray<FWarZone>& Zs = Map.Zones.Num() ? Map.Zones : D.War.Zones;
		for (int32 i = Zs.Num() - 1; i >= 0; --i)
		{
			const FWarZone& Z = Zs[i];
			if (!bSector && Z.HalfX <= 0.f && !bWinter && !bDesert) GlowRing(ToUE(Z.CX, Z.CZ), Z.R + 0.4f, 3.f + i * 0.5f, URobotDuelDataSubsystem::HexColor(Z.Color), 1.2f);
		}
		// centre pad with a faint light column
		if (!bCity && !bVillage && !bWinter && !bDesert)
		{
			Piece(FRobotShapes::Cylinder(), nullptr, FVector(0, 0, 12.f), FRotator::ZeroRotator, FVector(6.8f, 6.8f, 0.25f), MCap, false);
			Piece(FRobotShapes::Cylinder(), nullptr, FVector(0, 0, 27.f), FRotator::ZeroRotator, FVector(4.4f, 4.4f, 0.06f), Mat(TEXT("padglow"), LStrip(Hex(TEXT("#ffc53d")), 6.f)), false, false);
			if(!bSector)GlowShape(FRobotShapes::Cylinder(), FVector(0, 0, 2300.f), FVector(2.4f, 2.4f, 46.f), Hex(TEXT("#ffcf5a")), 0.25f);
		}
		// shops: a pad, a glowing edge, a faint dome, a kiosk and a beacon
		if (bVillage && RobotAlesino::Battle::Enabled()) BuildVillageCourtyardShops(Map);
		else for (const FVector2D& Sp : Map.Shops)
		{
			const FVector2D P = ToUE(Sp.X, Sp.Y);
			Shops.Add(P);
			const float Gs = FRobotGround::Z(P.X, P.Y);
			Piece(FRobotShapes::Cylinder(), nullptr, FVector(P.X, P.Y, Gs + 7.f), FRotator::ZeroRotator, FVector(D.War.ShopRadius * 2.f, D.War.ShopRadius * 2.f, 0.14f),
				Mat(TEXT("shoppad"), FRobotSurface(Hex(TEXT("#2b3a40")), 0.5f, 0.5f).Detail(TEXT("Grain"), 4.f, 0.5f)), false);
			GlowRing(P, D.War.ShopRadius, Gs + 16.f, Hex(TEXT("#59d8ff")), 2.f);
			GlowShape(FRobotShapes::Sphere(), FVector(P.X, P.Y, Gs), FVector(D.War.ShopRadius * 2.f), Hex(TEXT("#59d8ff")), 0.12f);
			const float Sx = FMath::Sign(Sp.X) != 0.f ? FMath::Sign(Sp.X) : 1.f;
			const FVector2D K = ToUE(Sp.X + Sx * (D.War.ShopRadius - 1.5f), Sp.Y);
			const float Gk = FRobotGround::Z(K.X, K.Y);
			if (UStaticMeshComponent* Kiosk = Solid(FVector(K.X, K.Y, Gk + 170.f), FVector(5.2f, 2.4f, 3.4f), 0.f, Mat(TEXT("kiosk"), FRobotSurface(Hex(TEXT("#3c454b")), 0.5f, 0.5f).Detail(TEXT("Panels"), 1.f, 0.5f))))
				Kiosk->ComponentTags.Add(TEXT("Metal"));
			Piece(FRobotShapes::Cube(), nullptr, FVector(K.X, K.Y, Gk + 350.f), FRotator::ZeroRotator, FVector(5.3f, 2.5f, 0.15f), Mat(TEXT("kioskglow"), LStrip(Hex(TEXT("#59d8ff")), 6.f)), false, false);
			GlowShape(FRobotShapes::Cylinder(), FVector(K.X, K.Y, Gk + (bTropical ? 600.f : 3500.f)), FVector(bTropical ? .3f : .9f, bTropical ? .3f : .9f, bTropical ? 12.f : 70.f), Hex(TEXT("#59d8ff")), bTropical ? .16f : .5f);
		}
	}
	// team spawn / base markers
	const FVector2D B0 = ToUE(0.f, -Map.SpawnDistance), B1 = ToUE(0.f, Map.SpawnDistance);
	GlowRing(B0, 5.f, FRobotGround::Z(B0.X, B0.Y) + 4.f, Hex(TEXT("#4b93d8")), 1.6f);
	GlowRing(B1, 5.f, FRobotGround::Z(B1.X, B1.Y) + 4.f, Hex(TEXT("#d65a40")), 1.6f);

	// Every map gets a route grid from its solid pieces (Frostpeak builds its own, with its mountains), so a pilot
	// walks round a building to where it is going instead of sliding along the wall in front of it.
	static TAutoConsoleVariable<int32> CVarRouteGrid(TEXT("rd.AI.RouteGrid"), 1, TEXT("Build a route grid for AI pilots on every map. 0 = only maps that build their own (takes effect when a map is next built)."));
	if (!FRobotNav::Has(this) && CVarRouteGrid.GetValueOnGameThread() != 0)
	{
		const float Edge = R + 2.5f;
		FRobotNav::Build(this, -Edge, Edge, -Edge, Edge, 2.5f, [R](float X, float Z, float Pad) { return X * X + Z * Z > FMath::Square(FMath::Max(1.f, R - Pad)); }, false);
		FRobotNav::RefineFromCollision(); // buildings, rubble, ramps, rocks: whatever really stands there
	}
}

void ARobotArena::EndPlay(const EEndPlayReason::Type Reason)
{
	for (AActor* A : Props) if (IsValid(A)) A->Destroy();
	for (AActor* A : Spawned) if (IsValid(A)) A->Destroy();
	for (AActor* A : Debris) if (IsValid(A)) A->Destroy();
	Debris.Reset();
	Props.Reset();
	Spawned.Reset();
	Super::EndPlay(Reason);
}

void ARobotArena::ResetProps()
{
	for (AActor* A : Props) if (IsValid(A)) A->Destroy();
	Props.Reset();
	SpawnProps();
	RestoreBreakables();
}

// ------------------------------------------------------------------ breakable concrete

int32 ARobotArena::Breakable(UStaticMeshComponent* C, float MaxHp, TArray<UStaticMeshComponent*> Tops)
{
	if (!C) return INDEX_NONE;
	FArenaBreakable B;
	B.C = C;
	B.BaseLoc = C->GetComponentLocation();
	B.BaseScale = C->GetComponentScale();
	B.BaseRot = C->GetComponentQuat();
	B.Whole = C->GetStaticMesh();
	B.Hp = B.MaxHp = MaxHp;
	for (UStaticMeshComponent* T : Tops) if (T) B.Tops.Add(T);
	C->ComponentTags.AddUnique(TEXT("Breakable"));
	return Breakables.Add(B);
}

void ARobotArena::RestoreBreakables()
{
	FRobotGround::Reset(); // the village's trees get their leaves back
	for (AActor* A : Debris) if (IsValid(A)) A->Destroy();
	Debris.Reset();
	for (FArenaBreakable& B : Breakables)
	{
		B.Hp = B.MaxHp;
		B.Stage = 0;
		if (UStaticMeshComponent* C = B.C.Get())
		{
			// a kit panel that was swapped for its broken stub gets its window or door back
			if (B.Broken.IsValid() && B.Whole.IsValid() && C->GetStaticMesh() != B.Whole.Get()) C->SetStaticMesh(B.Whole.Get());
			C->SetWorldScale3D(B.BaseScale); C->SetWorldLocation(B.BaseLoc);
			if (B.bFull) { C->SetVisibility(true); C->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics); }
		}
		if (Blocks.IsValidIndex(B.BlockIdx)) Blocks[B.BlockIdx].C = B.BlockC;
		for (const TWeakObjectPtr<UStaticMeshComponent>& T : B.Tops)
			if (UStaticMeshComponent* Tc = T.Get())
			{
				Tc->SetVisibility(true);
				if (Tc->ComponentHasTag(TEXT("TopSolid"))) Tc->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			}
	}
	for (FArenaHouse& H : Houses)
	{
		H.bDown = false; H.RoofHp = H.RoofMax;
		for (const TWeakObjectPtr<UStaticMeshComponent>& R : H.Roof) if (UStaticMeshComponent* Rc = R.Get()) { Rc->SetVisibility(true); if (Rc->ComponentHasTag(TEXT("RoofSolid"))) Rc->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics); }
	}
	RestoreProps(); // the cars stand up again, the poles and their wires too
}

void ARobotArena::HitStructure(UPrimitiveComponent* C, float Damage, const FVector& Pt, const FVector& Dir)
{
	if (!C || Damage <= 0.f) return;
	if (C->ComponentHasTag(TEXT("Roof")))
	{
		for (int32 H = 0; H < Houses.Num(); ++H)
		{
			FArenaHouse& Ho = Houses[H];
			if (Ho.bDown || !Ho.Roof.ContainsByPredicate([C](const TWeakObjectPtr<UStaticMeshComponent>& R) { return R.Get() == C; })) continue;
			Ho.RoofHp -= Damage;
			if (Ho.RoofHp <= 0.f) CollapseHouse(H, Dir);
			return;
		}
		return;
	}
	if (!C->ComponentHasTag(TEXT("Breakable"))) return;
	for (FArenaBreakable& B : Breakables)
	{
		if (B.C.Get() != C) continue;
		if (B.Stage >= 4) return;
		B.Hp -= Damage;
		const int32 S = FMath::Clamp(FMath::FloorToInt((1.f - FMath::Max(0.f, B.Hp) / B.MaxHp) * 4.f), 0, 4);
		if (S > B.Stage) BreakTo(B, S, Pt, Dir);
		return;
	}
}

void ARobotArena::BlastStructures(const FVector& Pos, float RadiusM, float Damage)
{
	if (Pos.ContainsNaN() || !FMath::IsFinite(Damage) || Damage <= 0.f) return;
	const float Rcm = FRobotBlastModel::Reach(RadiusM) * RD_M;
	if (Rcm <= 0.f) return;
	struct FStructureHit { int32 Index; float Damage; FVector Point, Direction; };
	struct FRoofHit { int32 Index; float Damage; FVector Direction; };
	TArray<FStructureHit> WallHits;
	TArray<FRoofHit> RoofHits;
	// Resolve every component's exposure before breaking anything. Otherwise a
	// wall broken early in this loop exposes the next house to the SAME blast.
	for (int32 I = 0; I < Breakables.Num(); ++I)
	{
		const FArenaBreakable& B = Breakables[I];
		UStaticMeshComponent* C = B.C.Get();
		if (!C || B.Stage >= 4) continue;
		const FBox Box = C->Bounds.GetBox();
		FVector Point = Box.GetClosestPointTo(Pos), Closest;
		if (C->GetClosestPointOnCollision(Pos, Closest) > 0.f) Point = Closest;
		const float D = FVector::Dist(Point, Pos);
		if (D >= Rcm) continue;
		const float Exposure = FRobotBlastModel::Exposure(GetWorld(), Pos, Point, nullptr, C);
		const float HitDamage = Damage * 1.6f * FRobotBlastModel::DamageScale(D / RD_M, RadiusM) * Exposure;
		if (HitDamage > 0.f) WallHits.Add({I, HitDamage, Point, (Box.GetCenter() - Pos).GetSafeNormal()});
	}
	for (int32 H = 0; H < Houses.Num(); ++H)
	{
		const FArenaHouse& Ho = Houses[H];
		if (Ho.bDown) continue;
		float Best = 0.f;
		for (const TWeakObjectPtr<UStaticMeshComponent>& R : Ho.Roof)
			if (const UStaticMeshComponent* Rc = R.Get()) if (Rc->ComponentHasTag(TEXT("Roof")))
			{
				FVector Point = Rc->Bounds.GetBox().GetClosestPointTo(Pos), Closest;
				if (Rc->GetClosestPointOnCollision(Pos, Closest) > 0.f) Point = Closest;
				const float D = FVector::Dist(Point, Pos);
				if (D < Rcm) Best = FMath::Max(Best, FRobotBlastModel::DamageScale(D / RD_M, RadiusM) *
					FRobotBlastModel::Exposure(GetWorld(), Pos, Point, nullptr, Rc));
			}
		if (Best > 0.f) RoofHits.Add({H, Damage * 1.3f * Best, (Ho.Center - Pos).GetSafeNormal()});
	}
	FRobotGround::Blast(Pos, RadiusM, Damage);
	for (const FStructureHit& H : WallHits)
	{
		FArenaBreakable& B = Breakables[H.Index];
		B.Hp -= H.Damage;
		const int32 S = FMath::Clamp(FMath::FloorToInt((1.f - FMath::Max(0.f, B.Hp) / B.MaxHp) * 4.f), 0, 4);
		if (S > B.Stage) BreakTo(B, S, H.Point, H.Direction);
	}
	for (const FRoofHit& H : RoofHits)
	{
		FArenaHouse& Ho = Houses[H.Index];
		if (Ho.bDown) continue;
		Ho.RoofHp -= H.Damage;
		if (Ho.RoofHp <= 0.f) CollapseHouse(H.Index, H.Direction);
	}
}

void ARobotArena::NetBreak(int32 Idx, int32 Stage, const FVector& Pt, const FVector& Dir)
{
	if (Breakables.IsValidIndex(Idx) && Stage > Breakables[Idx].Stage) BreakTo(Breakables[Idx], Stage, Pt, Dir);
}

void ARobotArena::NetCollapse(int32 H, const FVector& Dir)
{
	if (Houses.IsValidIndex(H) && !Houses[H].bDown) CollapseHouse(H, Dir);
}

void ARobotArena::BreakTo(FArenaBreakable& B, int32 Stage, const FVector& Pt, const FVector& Dir)
{
	// a pole keeps the way it fell in its stage (5..12 = eight compass points), so every client, and one that joins
	// later and only gets the stage, lays it down the same way
	if (B.Kind == 2 && Stage == 4)
	{
		FVector2D D2(Dir.X, Dir.Y);
		if (D2.SizeSquared() < 1e-4f) { const float A = FMath::DegreesToRadians(float(int32(&B - Breakables.GetData()) * 37 % 360)); D2 = FVector2D(FMath::Cos(A), FMath::Sin(A)); }
		Stage = 5 + (FMath::RoundToInt(FMath::RadiansToDegrees(FMath::Atan2(D2.Y, D2.X)) / 45.f) & 7);
	}
	// online: the clients break the same piece themselves (one reliable event), so its dust and rubble are not sent
	if (FRobotNet::HasRemotes(this))
		FRobotNet::Record(this, MoveTemp(FRobotNetEvent(ERobotNetEv::Break).SetU(uint16(&B - Breakables.GetData())).SetU2(uint8(Stage)).SetA(Pt).SetN(Dir)), true);
	FRobotNetMute NetLocal;
	UStaticMeshComponent* C = B.C.Get();
	B.Stage = Stage;
	if (!C) return;
	// a parked car crumples and a line pole falls over: no rubble, nothing left that stops a robot (RobotArenaProps.cpp)
	if (B.Kind != 0) { ReactProp(B, Stage, Pt, Dir); return; }
	// each stage knocks the top down a step, to a stump (the cover gets lower, the blocks stay where they are);
	// village walls, fences and greenhouses go all the way: the last stage knocks the whole piece down
	static const float Keep[] = { 1.f, 0.8f, 0.62f, 0.45f, 0.26f };
	static const float KeepFull[] = { 1.f, 0.72f, 0.48f, 0.24f, 0.f };
	// a kit wall panel loses its window or door with the first break: what stands is a ragged stub of the wall
	if (Stage >= 1 && B.Broken.IsValid() && C->GetStaticMesh() != B.Broken.Get()) C->SetStaticMesh(B.Broken.Get());
	const FVector Sc0 = C->GetComponentScale();
	const float NewH = B.BaseScale.Z * (B.bFull ? KeepFull : Keep)[FMath::Clamp(Stage, 0, 4)];
	if (NewH >= Sc0.Z - 0.01f) return;
	const float Bottom = B.BaseLoc.Z - B.BaseScale.Z * 50.f, SlabH = Sc0.Z - NewH;
	FVector L = C->GetComponentLocation();
	L.Z = Bottom + NewH * 50.f;
	if (NewH <= 0.01f)
	{
		C->SetVisibility(false);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		if (Blocks.IsValidIndex(B.BlockIdx)) Blocks[B.BlockIdx].C = FVector2D(1.e7f, 1.e7f); // the AI no longer steers round it
	}
	else
	{
		C->SetWorldScale3D(FVector(Sc0.X, Sc0.Y, NewH));
		C->SetWorldLocation(L);
	}
	for (const TWeakObjectPtr<UStaticMeshComponent>& T : B.Tops)
		if (UStaticMeshComponent* Tc = T.Get())
		{
			Tc->SetVisibility(false);
			// a top piece that was solid (the brick over a door) must not stay behind as an invisible wall
			if (Tc->GetCollisionEnabled() != ECollisionEnabled::NoCollision) { Tc->ComponentTags.AddUnique(TEXT("TopSolid")); Tc->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
		}

	// the broken-off slab tumbles away in a few chunks, pushed along the hit
	const FVector SlabMid(L.X, L.Y, Bottom + NewH * RD_M + SlabH * 50.f);
	const FQuat Q = C->GetComponentQuat();
	UMaterialInterface* M = C->GetMaterial(0);
	FVector Push = FVector(Dir.X, Dir.Y, 0.f).GetSafeNormal();
	if (Push.IsNearlyZero()) Push = FMath::VRand().GetSafeNormal2D();
	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const int32 N = 2 + FMath::RandRange(0, 2);
	for (int32 i = 0; i < N; ++i)
	{
		const FVector Size = FVector(FMath::Min(2.4f, Sc0.X * FMath::FRandRange(0.3f, 0.55f)), FMath::Min(2.4f, Sc0.Y * FMath::FRandRange(0.25f, 0.5f)), FMath::Min(2.f, SlabH * FMath::FRandRange(0.6f, 1.f))) * B.ChunkScale;
		const FVector Off = Q.RotateVector(FVector(FMath::FRandRange(-0.3f, 0.3f) * Sc0.X, FMath::FRandRange(-0.3f, 0.3f) * Sc0.Y, 0.f) * RD_M);
		const FTransform Tr(FRotator(FMath::FRandRange(-15.f, 15.f), Q.Rotator().Yaw + FMath::FRandRange(-25.f, 25.f), FMath::FRandRange(-15.f, 15.f)), SlabMid + Off + FVector(0, 0, 10.f), Size);
		AActor* Chunk = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), Tr, SP);
		if (!Chunk) continue;
		UStaticMeshComponent* Mc = NewObject<UStaticMeshComponent>(Chunk);
		Mc->SetStaticMesh(B.Chunk.IsValid() ? B.Chunk.Get() : C->GetStaticMesh().Get());
		Mc->SetMaterial(0, M);
		// kit pieces have an inside face too
		if (!B.Chunk.IsValid()) for (int32 Mi = 1; Mi < C->GetNumMaterials(); ++Mi) Mc->SetMaterial(Mi, C->GetMaterial(Mi));
		// Broken masonry keeps its building's wear context instead of inventing
		// a new foundation/eave band for every small falling chunk.
		const auto& PrimitiveData = C->GetCustomPrimitiveData().Data;
		for (int32 DataIndex = 0; DataIndex < PrimitiveData.Num(); ++DataIndex) Mc->SetCustomPrimitiveDataFloat(DataIndex, PrimitiveData[DataIndex]);
		Chunk->SetRootComponent(Mc);
		Mc->SetWorldTransform(Tr);
		Mc->SetMobility(EComponentMobility::Movable);
		Mc->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
		Mc->SetSimulatePhysics(true);
		Mc->SetMassOverrideInKg(NAME_None, FMath::Clamp(Size.X * Size.Y * Size.Z * 2200.f, B.ChunkScale.Z < 0.5f ? 6.f : 40.f, 800.f), true);
		Mc->RegisterComponent();
		Mc->AddImpulse((Push * FMath::FRandRange(1.5f, 4.5f) + FVector(0, 0, FMath::FRandRange(0.5f, 2.5f)) + FMath::VRand() * 0.8f) * RD_M, NAME_None, true);
		Mc->AddAngularImpulseInDegrees(FMath::VRand() * FMath::FRandRange(60.f, 240.f), NAME_None, true);
		Chunk->Tags.Add(TEXT("RobotDebris"));
		Debris.Add(Chunk);
		while (Debris.Num() > 60) { if (IsValid(Debris[0])) Debris[0]->Destroy(); Debris.RemoveAt(0); }
	}
	// dust, chips and a crack where it broke
	FRobotFx::Smoke(this, SlabMid, FMath::Max(Sc0.X, Sc0.Y) * 0.9f, 2.6f, 0.34f, FVector(Push.X, Push.Y, 0.6f));
	const bool bSoft = C->ComponentHasTag(TEXT("Soft")) || C->ComponentHasTag(TEXT("Metal"));
	if (!bSoft) if (ARobotScars* Sc = ARobotScars::Get(this)) Sc->AddChip(Pt, -Dir.GetSafeNormal(), Dir, 120.f);
	FRobotSound::Impact(this, bSoft ? ERobotSurface::Metal : ERobotSurface::Concrete, bSoft ? 60.f : 120.f, false, SlabMid);
	if (B.House != INDEX_NONE) CheckHouse(B.House, Pt, Dir);
}

void ARobotArena::SpawnChunk(UStaticMeshComponent* From, const FVector& Pos, const FVector& SizeM, const FVector& Push)
{
	if (!From) return;
	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FTransform Tr(FRotator(FMath::FRandRange(-25.f, 25.f), From->GetComponentRotation().Yaw + FMath::FRandRange(-30.f, 30.f), FMath::FRandRange(-25.f, 25.f)), Pos, SizeM);
	AActor* Chunk = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), Tr, SP);
	if (!Chunk) return;
	UStaticMeshComponent* Mc = NewObject<UStaticMeshComponent>(Chunk);
	Mc->SetStaticMesh(FRobotShapes::Cube());
	Mc->SetMaterial(0, From->GetMaterial(0));
	const auto& PrimitiveData = From->GetCustomPrimitiveData().Data;
	for (int32 DataIndex = 0; DataIndex < PrimitiveData.Num(); ++DataIndex) Mc->SetCustomPrimitiveDataFloat(DataIndex, PrimitiveData[DataIndex]);
	Chunk->SetRootComponent(Mc);
	Mc->SetWorldTransform(Tr);
	Mc->SetMobility(EComponentMobility::Movable);
	Mc->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
	Mc->SetSimulatePhysics(true);
	Mc->SetMassOverrideInKg(NAME_None, FMath::Clamp(SizeM.X * SizeM.Y * SizeM.Z * 900.f, 30.f, 900.f), true);
	Mc->RegisterComponent();
	Mc->AddImpulse((Push + FMath::VRand() * 0.8f) * RD_M, NAME_None, true);
	Mc->AddAngularImpulseInDegrees(FMath::VRand() * FMath::FRandRange(40.f, 200.f), NAME_None, true);
	Chunk->Tags.Add(TEXT("RobotDebris"));
	Debris.Add(Chunk);
	while (Debris.Num() > 160) { if (IsValid(Debris[0])) Debris[0]->Destroy(); Debris.RemoveAt(0); }
}

void ARobotArena::CheckHouse(int32 H, const FVector& Pt, const FVector& Dir)
{
	if (!Houses.IsValidIndex(H) || Houses[H].bDown) return;
	const FArenaHouse& Ho = Houses[H];
	int32 Gone = 0;
	for (int32 W : Ho.Walls) if (Breakables.IsValidIndex(W) && Breakables[W].Stage >= 3) ++Gone;
	// a third of the walls broken through: what is left cannot carry the roof
	if (Ho.Walls.Num() && Gone * 3 >= Ho.Walls.Num()) CollapseHouse(H, Dir);
}

void ARobotArena::CollapseHouse(int32 H, const FVector& Dir)
{
	if (!Houses.IsValidIndex(H) || Houses[H].bDown) return;
	Houses[H].bDown = true;
	if (FRobotNet::HasRemotes(this)) FRobotNet::Record(this, MoveTemp(FRobotNetEvent(ERobotNetEv::House).SetU(uint16(H)).SetN(Dir)), true);
	FRobotNetMute NetLocal;
	const FVector Center = Houses[H].Center;
	FVector Push = FVector(Dir.X, Dir.Y, 0.f).GetSafeNormal();
	if (Push.IsNearlyZero()) Push = FMath::VRand().GetSafeNormal2D();
	// the roof comes down in sheets and beams, mostly into the house
	for (const TWeakObjectPtr<UStaticMeshComponent>& R : Houses[H].Roof)
	{
		UStaticMeshComponent* Rc = R.Get();
		if (!Rc || !Rc->IsVisible()) continue;
		// most roof pieces are unit meshes sized by their scale (m); the church's vaults, drum and domes are real-size
		// meshes: their rubble is cut from their bounds
		const bool bReal = Rc->ComponentHasTag(TEXT("RealSize"));
		const FVector Sc = bReal ? Rc->Bounds.BoxExtent * 0.02f : Rc->GetComponentScale(), P = bReal ? Rc->Bounds.Origin : Rc->GetComponentLocation();
		const FQuat Rq = bReal ? FQuat::Identity : Rc->GetComponentQuat();
		const int32 N = FMath::Clamp(FMath::RoundToInt(Sc.X * Sc.Y / 12.f), 1, bReal ? 6 : 4);
		for (int32 i = 0; i < N; ++i)
		{
			const FVector Off = Rq.RotateVector(FVector(FMath::FRandRange(-0.3f, 0.3f) * Sc.X, FMath::FRandRange(-0.35f, 0.35f) * Sc.Y, 0.f) * RD_M);
			const FVector Sz(FMath::Clamp(Sc.X * FMath::FRandRange(0.35f, 0.6f), 0.3f, 3.2f), FMath::Clamp(Sc.Y * FMath::FRandRange(0.25f, 0.45f), 0.3f, 3.5f), FMath::Clamp(Sc.Z, 0.12f, 1.2f));
			SpawnChunk(Rc, P + Off, Sz, Push * FMath::FRandRange(0.3f, 1.5f) + (Center - P).GetSafeNormal2D() * 1.2f + FVector(0, 0, FMath::FRandRange(-1.f, 0.5f)));
		}
		Rc->SetVisibility(false);
		Rc->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	// the walls left standing are shaken loose
	for (int32 W : Houses[H].Walls)
	{
		if (!Breakables.IsValidIndex(W)) continue;
		FArenaBreakable& B = Breakables[W];
		if (B.Stage >= 4) continue;
		B.Hp -= B.MaxHp * 0.3f;
		const int32 S = FMath::Clamp(FMath::FloorToInt((1.f - FMath::Max(0.f, B.Hp) / B.MaxHp) * 4.f), 0, 4);
		if (S > B.Stage) { B.House = INDEX_NONE; BreakTo(B, S, B.BaseLoc, Push); B.House = H; }
	}
	FRobotFx::Smoke(this, Center + FVector(0, 0, 250.f), 9.f, 5.f, 0.38f, FVector(Push.X, Push.Y, 0.8f));
	FRobotFx::Smoke(this, Center + FVector(0, 0, 80.f), 7.f, 6.f, 0.42f, FVector(0, 0, 0.4f));
	if (auto* Air = URobotAtmosphereSubsystem::Get(this)) Air->AddCloud(ERobotAerosol::Dust, Center + FVector(0, 0, 200.f), 7.f, 0.5f, 8.f);
	FRobotSound::Impact(this, ERobotSurface::Concrete, 260.f, false, Center);
	if (URobotCombatSubsystem* Cs = URobotCombatSubsystem::Get(this)) { Cs->Shake = FMath::Max(Cs->Shake, 0.35f); Cs->Float(Center + FVector(0, 0, 500.f), TEXT("House collapsed"), FLinearColor(0.9f, 0.8f, 0.6f), 1.f); }
}

void ARobotArena::Tick(float Dt)
{
	Super::Tick(Dt);
	StepReacts(Dt); // cars crumpling, poles falling (every machine plays them itself)
	if (!Trample.Num() || FRobotNet::IsClient(this)) return; // online: the server tramples, clients get the breaks
	TrampleT -= Dt;
	if (TrampleT > 0.f) return;
	TrampleT = 0.12f;
	URobotCombatSubsystem* Cs = URobotCombatSubsystem::Get(this);
	if (!Cs) return;
	for (const ARobotPawn* R : Cs->AllRobots())
	{
		if (!IsValid(R) || R->IsOut()) continue;
		const FVector P = R->GetActorLocation();
		const float Rr = R->Body ? FMath::Max(R->Body->GetScaledBoxExtent().X, R->Body->GetScaledBoxExtent().Y) * 0.9f : 120.f;
		for (int32 I : Trample)
		{
			FArenaBreakable& B = Breakables[I];
			UStaticMeshComponent* C = B.C.Get();
			if (!C || B.Stage >= 4) continue;
			if (FVector::DistSquared2D(C->GetComponentLocation(), P) > FMath::Square(Rr + 700.f)) continue;
			// nearest point of the (rotated) piece to the robot, in the piece's own space
			const FTransform& T = C->GetComponentTransform();
			FVector Lp = T.InverseTransformPosition(FVector(P.X, P.Y, C->GetComponentLocation().Z));
			const FVector2D Half = B.TrampleHalf.IsZero() ? FVector2D(50.f, 50.f) : B.TrampleHalf;
			Lp = FVector(FMath::Clamp(Lp.X, -Half.X, Half.X), FMath::Clamp(Lp.Y, -Half.Y, Half.Y), 0.f);
			const FVector Wp = T.TransformPosition(Lp);
			if (FVector::Dist2D(Wp, P) > Rr) continue;
			B.Hp = 0.f;
			FVector V = R->Vel; V.Z = 0.f;
			BreakTo(B, 4, Wp, V.IsNearlyZero() ? (Wp - P).GetSafeNormal2D() : V.GetSafeNormal());
		}
	}
}

void ARobotArena::SpawnProps()
{
	// loose crates (physics props)
	FActorSpawnParameters SP;
	SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	UMaterialInterface* MCrate = Mat(TEXT("crate"), LCrate());
	for (const FMapCrate& Cr : MapDef.Crates)
	{
		const FVector2D P = ToUE(Cr.X, Cr.Z);
		const float S = 1.25f;
		const FTransform Tr(FRotator(0, FMath::FRandRange(0.f, 57.f), 0), FVector(P.X, P.Y, FRobotGround::Z(P.X, P.Y) + (S * 0.5f + (Cr.Stack ? S : 0.f)) * RD_M + 4.f), FVector(S));
		AActor* Crate = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), Tr, SP);
		if (!Crate) continue;
		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(Crate);
		M->SetStaticMesh(FRobotShapes::Cube());
		M->SetMaterial(0, MCrate);
		FRobotFx::TagSurface(M,TEXT("wood crate"));
		Crate->SetRootComponent(M);
		M->SetWorldTransform(Tr);
		M->SetMobility(EComponentMobility::Movable);
		M->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
		M->SetSimulatePhysics(true);
		M->SetMassOverrideInKg(NAME_None, 450.f, true);
		M->RegisterComponent();
		Props.Add(Crate);
	}
	for (const FVector2D& Bp : MapDef.Barrels)
	{
		const FVector2D P = ToUE(Bp.X, Bp.Y);
		if (ARobotBarrel* B = GetWorld()->SpawnActor<ARobotBarrel>(ARobotBarrel::StaticClass(), FVector(P.X, P.Y, FRobotGround::Z(P.X, P.Y) + 67.f), FRotator::ZeroRotator, SP))
		{
			B->Init(MapDef.Barrel);
			Props.Add(B);
		}
	}

	// online client: the server simulates them, this copy follows its positions
	if (FRobotNet::IsClient(this))
		for (AActor* A : Props)
			if (UPrimitiveComponent* Prim = IsValid(A) ? Cast<UPrimitiveComponent>(A->GetRootComponent()) : nullptr) Prim->SetSimulatePhysics(false);
}

void ARobotArena::BuildDressing(const FMapDef& Map, bool bWar)
{
	const float R = Map.Radius;
	// tiered stands round the outside with a cool light strip on each step, and a back wall
	UMaterialInterface* MSt = Mat(TEXT("stands"), LStands());
	UMaterialInterface* MStStrip = Mat(TEXT("standstrip"), LStrip(Hex(TEXT("#59c8ff")), 3.f));
	const int32 NS = bWar ? 64 : 36;
	const float Step = 3.2f, StepH = 2.4f, R0 = R + 5.f;
	for (int32 k = 0; k < 3; ++k)
	{
		const float Ri = R0 + k * Step;
		const float Len = 2.f * PI * (Ri + Step * 0.5f) / NS + 0.3f;
		for (int32 i = 0; i < NS; ++i)
		{
			const float A = (i + 0.5f) / NS * 2.f * PI, Yaw = FMath::RadiansToDegrees(A);
			const FVector2D P = Rad(A, Ri + Step * 0.5f);
			Piece(FRobotShapes::Cube(), nullptr, FVector(P.X, P.Y, (k + 1) * StepH * 50.f), FRotator(0.f, Yaw, 0.f), FVector(Step, Len, (k + 1) * StepH), MSt, false);
			const FVector2D Q = Rad(A, Ri + 0.04f);
			Piece(FRobotShapes::Cube(), nullptr, FVector(Q.X, Q.Y, (k + 1) * StepH * 100.f - 12.f), FRotator(0.f, Yaw, 0.f), FVector(0.08f, Len * 0.92f, 0.06f), MStStrip, false, false);
		}
	}
	{
		const float Rb = R0 + 3.f * Step + 0.5f;
		const float Len = 2.f * PI * Rb / NS + 0.3f;
		for (int32 i = 0; i < NS; ++i)
		{
			const float A = (i + 0.5f) / NS * 2.f * PI;
			const FVector2D P = Rad(A, Rb);
			Piece(FRobotShapes::Cube(), nullptr, FVector(P.X, P.Y, 750.f), FRotator(0.f, FMath::RadiansToDegrees(A), 0.f), FVector(1.f, Len, 15.f), MSt, false);
		}
	}

	// four floodlight towers: a steel mast, a lamp bank facing the centre and a volumetric spot light
	UMaterialInterface* MPole = Mat(TEXT("pole"), LPole());
	UMaterialInterface* MLamp = Mat(TEXT("lamp"), LLamp());
	const float Rt = R + 21.f, Ht = 28.f;
	for (int32 i = 0; i < 4; ++i)
	{
		const float A = (i + 0.5f) / 4.f * 2.f * PI;
		const FVector2D P = Rad(A, Rt);
		Piece(FRobotShapes::Cylinder(), nullptr, FVector(P.X, P.Y, Ht * 50.f), FRotator::ZeroRotator, FVector(1.0f, 1.0f, Ht), MPole, false);
		Piece(FRobotShapes::Cylinder(), nullptr, FVector(P.X, P.Y, 60.f), FRotator::ZeroRotator, FVector(2.2f, 2.2f, 1.2f), MPole, false);
		const FVector Head(P.X, P.Y, Ht * 100.f);
		const FRotator Aim = FVector(-P.X, -P.Y, -Ht * 100.f + 200.f).GetSafeNormal().Rotation();
		USceneComponent* Pivot = NewObject<USceneComponent>(this);
		Pivot->SetMobility(EComponentMobility::Movable);
		Pivot->SetupAttachment(RootComponent);
		Pivot->SetWorldLocationAndRotation(Head, Aim);
		Pivot->RegisterComponent();
		Piece(FRobotShapes::Cube(), Pivot, FVector(-30.f, 0.f, 0.f), FRotator::ZeroRotator, FVector(0.8f, 4.6f, 2.2f), MPole, false);
		for (int32 c = 0; c < 3; ++c)
			for (int32 r = 0; r < 2; ++r)
				Piece(FRobotShapes::Cube(), Pivot, FVector(12.f, (c - 1) * 140.f, (r - 0.5f) * 90.f), FRotator::ZeroRotator, FVector(0.1f, 1.2f, 0.75f), MLamp, false, false);
		USpotLightComponent* L = NewObject<USpotLightComponent>(this);
		L->SetMobility(EComponentMobility::Movable);
		L->SetupAttachment(Pivot);
		L->SetRelativeLocation(FVector(40.f, 0.f, 0.f));
		const float Dist = Head.Size() / RD_M;
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(3.f * Dist * Dist); // about 3 lux at the centre from each tower
		L->SetLightColor(Hex(TEXT("#fff1d8")));
		L->SetAttenuationRadius(Dist * 2.2f * RD_M);
		L->SetOuterConeAngle(FMath::RadiansToDegrees(FMath::Atan(R / Dist)) + 6.f);
		L->SetInnerConeAngle(FMath::RadiansToDegrees(FMath::Atan(R * 0.5f / Dist)));
		L->SetSourceRadius(150.f);
		L->SetCastShadows(true);
		L->SetVolumetricScatteringIntensity(2.f);
		L->RegisterComponent();
	}
}

// ------------------------------------------------------------------ barrel

ARobotBarrel::ARobotBarrel()
{
	PrimaryActorTick.bCanEverTick = false;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	RootComponent = Mesh;
	Mesh->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
}

void ARobotBarrel::Init(const FBarrelDef& InDef)
{
	Def = InDef;
	Hp = Def.Hp;
	Mesh->SetStaticMesh(FRobotShapes::Cylinder());
	Mesh->SetMaterial(0, FRobotArt::Surface(this, FRobotSurface(URobotDuelDataSubsystem::HexColor(TEXT("#b8342a")), 0.45f, 0.42f).Detail(TEXT("Grain"), 2.f, 0.6f)));
	Mesh->SetWorldScale3D(FVector(0.9f, 0.9f, 1.25f));
	// steel hoops and a hazard band (no collision; they ride on the barrel)
	auto Band = [this](float Z, float H, UMaterialInterface* M)
	{
		UStaticMeshComponent* B = NewObject<UStaticMeshComponent>(this);
		B->SetStaticMesh(FRobotShapes::Cylinder());
		B->SetMaterial(0, M);
		B->SetupAttachment(Mesh);
		B->SetRelativeLocation(FVector(0, 0, Z));
		B->SetRelativeScale3D(FVector(1.04f, 1.04f, H));
		B->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		B->RegisterComponent();
	};
	UMaterialInterface* Hoop = FRobotArt::Surface(this, FRobotSurface(URobotDuelDataSubsystem::HexColor(TEXT("#2a2d30")), 0.8f, 0.35f));
	UMaterialInterface* Haz = FRobotArt::Surface(this, FRobotSurface(URobotDuelDataSubsystem::HexColor(TEXT("#d6a92a")), 0.3f, 0.5f));
	Band(-32.f, 0.05f, Hoop);
	Band(32.f, 0.05f, Hoop);
	Band(8.f, 0.14f, Haz);
	Mesh->SetSimulatePhysics(true);
	Mesh->SetMassOverrideInKg(NAME_None, 300.f, true);
}

void ARobotBarrel::Push(const FVector& Dir, float Impulse)
{
	if (Mesh->IsSimulatingPhysics())
		Mesh->AddImpulse(Dir * FMath::Min(Impulse * 0.6f + 0.4f, 14.f) * 0.5f * RD_M, NAME_None, true);
}

void ARobotBarrel::TakeHit(float Dmg, ARobotPawn* Src)
{
	if (bExploding) return;
	Hp -= Dmg;
	if (Hp > 0.f) return;
	bExploding = true;
	const FVector Pos = GetActorLocation();
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
	{
		SetActorEnableCollision(false);
		SetActorHiddenInGame(true);
		C->Explode(Pos, Def.Radius, Def.Damage, 15.f, Def.Impulse, Src);
	}
	Destroy();
}
