// The village map's living scenery: instancing, trees that are pushed by shells and blasts, loose leaves, grass,
// the lighting mood. The terrain itself is in RobotVillageGround.cpp. See RobotVillageScenery.h.
#include "RobotVillageScenery.h"
#include "CollisionQueryParams.h"
#include "RobotBlastModel.h"

#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "RobotFireAir.h"
#include "RobotNiagaraFire.h"
#include "RobotScars.h"
#include "RobotNet.h"
#include "GameFramework/PlayerController.h"
#include "RobotVillageArt.h"
#include "RobotAutumnArt.h"
#include "RobotDuelData.h"
#include "RobotProjectile.h" // FRobotShapes
#include "ProceduralMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Math/RandomStream.h"

bool VillageInField(float X, float Z); // RobotVillageGround.cpp

namespace
{
	TWeakObjectPtr<ARobotVillageScenery> GScenery;
	FLinearColor SHex(const TCHAR* H) { return URobotDuelDataSubsystem::HexColor(H); }
	UStaticMesh* ConeMesh()
	{
		static TWeakObjectPtr<UStaticMesh> M;
		if (!M.IsValid()) M = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
		return M.IsValid() ? M.Get() : FRobotShapes::Cylinder();
	}
	FQuat TiltQuat(const FVector2D& T)
	{
		const float A = T.Size();
		if (A < 1e-5f) return FQuat::Identity;
		return FQuat(FVector(-T.Y, T.X, 0.f) / A, A);
	}
	/** foliage looks: leaf colours (two per look, mixed per instance), the opaque core colour, sway (cm) */
	struct FLeafLook { const TCHAR* C1; const TCHAR* C2; const TCHAR* Core; float Sway; bool bBlades; };
	const FLeafLook GLooks[] = {
		{ TEXT("#4a6a26"), TEXT("#62802e"), TEXT("#2f4419"), 3.5f, false }, // 0 broadleaf
		{ TEXT("#7a9a3a"), TEXT("#98b04a"), TEXT("#4b6326"), 4.5f, false }, // 1 birch
		{ TEXT("#557a2c"), TEXT("#6f9038"), TEXT("#34501c"), 3.f, false },  // 2 apple
		{ TEXT("#2e4a2a"), TEXT("#3c5a32"), TEXT("#22361f"), 1.5f, false }, // 3 spruce (cones)
		{ TEXT("#4f6e28"), TEXT("#5f7f31"), TEXT("#334a1b"), 3.f, false },  // 4 poplar
		{ TEXT("#5d7a30"), TEXT("#7a8f3c"), TEXT("#3a5020"), 3.f, false },  // 5 bush
		{ TEXT("#6f8a3a"), TEXT("#a5a058"), TEXT("#4a5e26"), 4.f, true },   // 6 grass
		{ TEXT("#4e6a2e"), TEXT("#7a8040"), TEXT("#344a20"), 7.f, true },   // 7 reeds
	};
	/** per species: crown base, total height, trunk radius, crown centre height, crown radii, clusters, cluster radius, sway frequency */
	struct FSpecies { float TrunkH, TotalH, TrunkR, CrownZ, Rx, Rz; int32 N; float Rc0, Rc1, Freq; };
	const FSpecies GSpecies[] = {
		{ 3.2f, 10.f, 0.30f, 6.4f, 4.2f, 3.2f, 13, 1.5f, 2.1f, 0.55f }, // broadleaf
		{ 4.f, 12.5f, 0.17f, 8.6f, 2.5f, 3.8f, 11, 1.1f, 1.5f, 0.85f }, // birch
		{ 1.4f, 5.f, 0.14f, 3.2f, 2.7f, 1.7f, 8, 1.0f, 1.35f, 1.15f },  // apple
		{ 1.2f, 13.f, 0.2f, 6.5f, 2.6f, 6.f, 6, 0.f, 0.f, 0.6f },        // spruce (cones)
		{ 2.4f, 14.f, 0.24f, 8.2f, 1.9f, 5.6f, 11, 1.1f, 1.45f, 0.7f }, // poplar
		{ 0.f, 2.2f, 0.f, 1.1f, 1.7f, 0.9f, 4, 0.8f, 1.1f, 1.6f },       // bush
	};
}

// ------------------------------------------------------------------ FRobotGround

float FRobotGround::Z(float X, float Y) { const ARobotVillageScenery* S = GScenery.Get(); return S ? S->HeightCm(X, Y) : 0.f; }
bool FRobotGround::HasTerrain() { return GScenery.IsValid(); }
float FRobotGround::Mud(float X, float Y) { const ARobotVillageScenery* S = GScenery.Get(); return S ? S->MudCm(X, Y) : 0.f; }
void FRobotGround::IgnoreTerrain(UPrimitiveComponent* Mover)
{
	ARobotVillageScenery* S = GScenery.Get();
	if (!S || !Mover) return;
	for (UProceduralMeshComponent* C : S->Chunks) if (C) Mover->IgnoreComponentWhenMoving(C, true);
}
void FRobotGround::IgnoreTerrain(FCollisionQueryParams& Query)
{
	if (ARobotVillageScenery* S = GScenery.Get()) for (UProceduralMeshComponent* C : S->Chunks) if (C) Query.AddIgnoredComponent(C);
}
void FRobotGround::AirPass(const FVector& A, const FVector& B, float Strength) { if (ARobotVillageScenery* S = GScenery.Get()) S->Push(A, B, Strength); }
void FRobotGround::Blast(const FVector& P, float RadiusM, float Damage) { if (ARobotVillageScenery* S = GScenery.Get()) S->Blast(P, RadiusM, Damage); }
void FRobotGround::Heat(const FVector& P, float RadiusM, float Amount) { if (ARobotVillageScenery* S = GScenery.Get()) S->Heat(P, RadiusM, Amount); }
void FRobotGround::Reset() { if (ARobotVillageScenery* S = GScenery.Get()) S->ResetTrees(); }
float FRobotGround::PassStrength(const FWeaponDef& D)
{
	return FMath::Clamp(0.25f * FMath::Sqrt(FMath::Max(D.Damage, 0.f)) * (D.Pellets > 1 ? 0.6f : 1.f) + D.Impulse * 0.02f + (D.bHeavy ? 0.4f : 0.f), 0.2f, 5.f);
}

// ------------------------------------------------------------------ actor

ARobotVillageScenery::ARobotVillageScenery()
{
	PrimaryActorTick.bCanEverTick = true;
	USceneComponent* Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	Root->SetMobility(EComponentMobility::Static);
	RootComponent = Root;
}

ARobotVillageScenery* ARobotVillageScenery::Get() { return GScenery.Get(); }

ARobotVillageScenery* ARobotVillageScenery::Create(ARobotArena* InArena, const FMapDef& Map)
{
	UWorld* W = InArena ? InArena->GetWorld() : nullptr;
	if (!W) return nullptr;
#if WITH_EDITOR
	FRobotVillageArt::EnsureGenerated();
	// the snow and rock textures and the winter terrain material (M_RD_WTerrain), made once in the editor
	if (Map.Theme == TEXT("winter")) FRobotVillageArt::EnsureWinterGenerated();
#endif
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ARobotVillageScenery* S = W->SpawnActor<ARobotVillageScenery>(ARobotVillageScenery::StaticClass(), FTransform::Identity, P);
	if (!S) return nullptr;
	S->Arena = InArena;
	S->Radius = Map.Radius;
	GScenery = S;
	if (Map.Theme == TEXT("desert"))
	{
		S->bDesert = true;
		S->BuildDesertTerrain(Map);
		return S;
	}
	if (Map.Theme == TEXT("mars"))
	{
		// MARS 2230: the light and the sky are the weather's (ARobotMarsWeather)
		S->bMars = true;
		S->BuildMarsTerrain(Map);
		return S;
	}
	if (Map.Theme == TEXT("tropical"))
	{
		// Coral Cove: the light and the sky are the weather's (ARobotTropicalWeather)
		S->bTropical = true;
		S->BuildTropicalTerrain(Map);
		return S;
	}
	if (Map.Theme == TEXT("city"))
	{
		// Sunshine City: Afterlight borrows the autumn machinery (trees, leaves, wind) on its own ground and light
		S->bCity = true; S->bAutumn = true;
		S->BuildCityTerrain(Map);
		S->TuneCityLight();
		return S;
	}
	if (Map.Theme == TEXT("winter"))
	{
		S->bWinter = true;
		S->BuildWinterTerrain(Map);
		S->TuneWinterLight();
		return S;
	}
	if (FRobotAutumnArt::HasArt())
	{
		// the village is Alesino in October (RobotAutumnScenery.cpp); without its art the old summer village stands in
		S->bAutumn = true;
		S->BuildAutumnTerrain(VillageGroundSpec(Map));
		S->TuneAutumnLight();
		return S;
	}
	S->BuildTerrain(VillageGroundSpec(Map));
	S->TuneLight();
	return S;
}

void ARobotVillageScenery::EndPlay(const EEndPlayReason::Type Reason)
{
	if (GScenery.Get() == this) GScenery.Reset();
	for (AActor* A : Extra) if (IsValid(A)) A->Destroy();
	Extra.Reset();
	Super::EndPlay(Reason);
}

void ARobotVillageScenery::TuneLight()
{
	// late afternoon: a low warm sun across the village, cumulus overhead, a soft haze down in the hollows
	UWorld* W = GetWorld();
	for (TActorIterator<ADirectionalLight> It(W); It; ++It)
	{
		It->SetActorRotation(FRotator(-27.f, 122.f, 0.f));
		if (UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
		{
			L->SetIntensity(9.5f);
			L->SetLightColor(SHex(TEXT("#ffe2bd")));
			L->SetLightSourceAngle(0.9f);
			L->SetVolumetricScatteringIntensity(1.6f);
			L->SetEnableLightShaftOcclusion(true);
			L->SetEnableLightShaftBloom(true);
			L->SetBloomScale(0.1f);
			L->SetBloomThreshold(4.f);
			L->ContactShadowLength = 0.025f;
			L->MarkRenderStateDirty();
		}
	}
	for (TActorIterator<ASkyLight> It(W); It; ++It)
		if (USkyLightComponent* C = It->GetLightComponent())
		{
			C->bRealTimeCapture = true;
			C->SetIntensity(1.25f);
			C->SetLightColor(SHex(TEXT("#dbe6f3")));
			C->MarkRenderStateDirty();
			C->RecaptureSky();
		}
	for (TActorIterator<AExponentialHeightFog> It(W); It; ++It)
		if (UExponentialHeightFogComponent* F = It->GetComponent())
		{
			F->SetFogDensity(0.009f);
			F->SetFogHeightFalloff(0.1f);
			F->SetStartDistance(2500.f);
			F->SetFogInscatteringColor(SHex(TEXT("#b6c9dd")));
			F->SetVolumetricFog(true);
			F->SetVolumetricFogScatteringDistribution(0.72f);
			F->SetVolumetricFogExtinctionScale(0.45f);
		}
	for (TActorIterator<APostProcessVolume> It(W); It; ++It)
	{
		if (It->Tags.Contains(TEXT("RobotVideoSettings"))) continue;
		FPostProcessSettings& S = It->Settings;
		S.bOverride_VignetteIntensity = true; S.VignetteIntensity = 0.3f;
		S.bOverride_ColorSaturation = true; S.ColorSaturation = FVector4(1.04f, 1.04f, 1.04f, 1.f);
		S.bOverride_ColorContrast = true; S.ColorContrast = FVector4(1.06f, 1.06f, 1.06f, 1.f);
		S.bOverride_ColorGain = true; S.ColorGain = FVector4(1.03f, 1.f, 0.95f, 1.f);
		S.bOverride_AmbientOcclusionIntensity = true; S.AmbientOcclusionIntensity = 0.75f;
		S.bOverride_AmbientOcclusionRadius = true; S.AmbientOcclusionRadius = 120.f;
		S.bOverride_BloomIntensity = true; S.BloomIntensity = 0.6f;
		S.bOverride_LumenSceneLightingQuality = true; S.LumenSceneLightingQuality = 2.f;
		S.bOverride_LumenSceneDetail = true; S.LumenSceneDetail = 2.f;
		S.bOverride_LumenFinalGatherQuality = true; S.LumenFinalGatherQuality = 2.f;
		S.bOverride_LumenReflectionQuality = true; S.LumenReflectionQuality = 2.f;
		S.bOverride_FilmGrainIntensity = true; S.FilmGrainIntensity = 0.03f;
	}
	// volumetric clouds (the engine's simple cloud material)
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AActor* A = W->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, P))
	{
		UVolumetricCloudComponent* C = NewObject<UVolumetricCloudComponent>(A);
		A->SetRootComponent(C);
		C->SetLayerBottomAltitude(1.8f);
		C->SetLayerHeight(5.f);
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst")))
			C->SetMaterial(M);
		C->RegisterComponent();
		Extra.Add(A);
	}
}

// ------------------------------------------------------------------ instancing

UInstancedStaticMeshComponent* ARobotVillageScenery::Ism(FName Key, UStaticMesh* Mesh, UMaterialInterface* M, bool bCollide, bool bShadow, float CullM, bool bHier)
{
	if (TObjectPtr<UInstancedStaticMeshComponent>* F = Isms.Find(Key)) return *F;
	UInstancedStaticMeshComponent* C = bHier ? NewObject<UHierarchicalInstancedStaticMeshComponent>(this) : NewObject<UInstancedStaticMeshComponent>(this);
	C->SetStaticMesh(Mesh);
	C->SetMaterial(0, M);
	FRobotFx::TagSurface(C,Key.ToString());
	C->SetMobility(EComponentMobility::Movable);
	C->SetupAttachment(RootComponent);
	C->SetCollisionProfileName(bCollide ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
	C->SetCastShadow(bShadow);
	C->SetCanEverAffectNavigation(false);
	if (CullM > 0.f) C->SetCullDistances(int32(CullM * 50.f), int32(CullM * 100.f));
	C->RegisterComponent();
	Isms.Add(Key, C);
	return C;
}

int32 ARobotVillageScenery::Add(FName Key, UStaticMesh* Mesh, UMaterialInterface* M, const FTransform& T, bool bCollide, bool bShadow, float CullM)
{
	if (!Mesh || !M) return INDEX_NONE;
	UInstancedStaticMeshComponent* C = Ism(Key, Mesh, M, bCollide, bShadow, CullM, false);
	return C ? C->AddInstance(T, true) : INDEX_NONE;
}

int32 ARobotVillageScenery::Box(FName Key, UStaticMesh* Mesh, UMaterialInterface* M, const FVector& WorldCm, const FRotator& Rot, const FVector& SizeM, bool bCollide, bool bShadow, float CullM)
{
	return Add(Key, Mesh, M, FTransform(Rot, WorldCm, SizeM), bCollide, bShadow, CullM);
}

void ARobotVillageScenery::Follow(UStaticMeshComponent* ParentPiece, FName Key, int32 Index)
{
	TObjectPtr<UInstancedStaticMeshComponent>* C = Isms.Find(Key);
	if (!ParentPiece || !C || !*C || Index == INDEX_NONE) return;
	FFollow F;
	F.Owner = ParentPiece; F.Ism = C->Get(); F.Index = Index;
	(*C)->GetInstanceTransform(Index, F.Rest, true);
	Follows.Add(F);
}

UMaterialInterface* ARobotVillageScenery::Surf(FName Key, const FRobotSurface& Look)
{
	if (TObjectPtr<UMaterialInterface>* F = Surfs.Find(Key)) return *F;
	UMaterialInterface* M = FRobotArt::Surface(this, Look);
	Surfs.Add(Key, M);
	return M;
}

UMaterialInterface* ARobotVillageScenery::LeafMat(int32 Look)
{
	UMaterialInterface* Base = FRobotVillageArt::FoliageMaterial();
	const int32 NLooks = int32(UE_ARRAY_COUNT(GLooks));
	if (!Base || Look < 0 || Look >= NLooks) return nullptr;
	if (Looks.Num() <= Look) Looks.SetNum(NLooks);
	if (Looks[Look]) return Looks[Look];
	const FLeafLook& L = GLooks[Look];
	UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
	if (UTexture* T = FRobotArt::Tex(L.bBlades ? TEXT("VBlades") : TEXT("VLeaves"))) M->SetTextureParameterValue(TEXT("LeafTex"), T);
	M->SetVectorParameterValue(TEXT("Color"), SHex(L.C1) * 1.6f);
	M->SetVectorParameterValue(TEXT("Color2"), SHex(L.C2) * 1.6f);
	M->SetVectorParameterValue(TEXT("Translucency"), L.bBlades ? FLinearColor(0.7f, 0.85f, 0.35f) : FLinearColor(0.95f, 1.15f, 0.4f));
	M->SetScalarParameterValue(TEXT("Sway"), L.Sway);
	M->SetScalarParameterValue(TEXT("SwaySpeed"), L.bBlades ? 0.6f : 0.4f);
	Looks[Look] = M;
	return M;
}

// ------------------------------------------------------------------ trees

int32 ARobotVillageScenery::TreeGroup(const FVector2D& P) const
{
	return FMath::FloorToInt((P.X + 400.f) / 40.f) + 40 * FMath::FloorToInt((P.Y + 400.f) / 40.f);
}

void ARobotVillageScenery::Tree(const FVector2D& P, int32 Species, float Sc, bool bSolid, bool bFar)
{
	Species = FMath::Clamp(Species, 0, int32(UE_ARRAY_COUNT(GSpecies)) - 1);
	const FSpecies& Sp = GSpecies[Species];
	FRandomStream Rng(int32(P.X * 131.f) ^ int32(P.Y * 977.f) ^ (Species * 7919));
	const FVector Base(P.Y * 100.f, P.X * 100.f, H(P) * 100.f - 8.f);
	const int32 G = bFar ? 5000 + FMath::FloorToInt((P.X + 2000.f) / 150.f) + 40 * FMath::FloorToInt((P.Y + 2000.f) / 150.f) : TreeGroup(P);
	auto K = [&](const TCHAR* Part, int32 Look) { return FName(*FString::Printf(TEXT("t%s%d_%d"), Part, Look, G)); };

	UStaticMesh* Cyl = FRobotShapes::Cylinder();
	UStaticMesh* Ball = FRobotShapes::Sphere();
	UStaticMesh* Card = FRobotShapes::Plane();
	const bool bBirch = Species == 1;
	UMaterialInterface* Bark = bBirch
		? Surf(TEXT("birch"), FRobotSurface(SHex(TEXT("#e9e6dc")), 0.f, 0.7f).Base(TEXT("VBirch"), 1.f).Detail(TEXT("Grain"), 3.f, 0.3f))
		: Surf(TEXT("bark"), FRobotSurface(SHex(TEXT("#6a5240")), 0.f, 0.95f).Base(TEXT("VBark"), 1.f).Detail(TEXT("Grain"), 3.f, 0.4f));
	// one material per look and key: cache through the instancing keys (Ism() keeps the first material it is given)
	const FLeafLook& Lk = GLooks[Species];
	UMaterialInterface* Leaf = bFar ? nullptr : LeafMat(Species);
	UMaterialInterface* Core = Surf(FName(*FString::Printf(TEXT("core%d_%d"), Species, Leaf ? 1 : 0)), FRobotSurface(SHex(Leaf ? Lk.Core : Lk.C1), 0.f, 0.9f).Base(TEXT("VLeaves"), 2.f).Detail(TEXT("Grain"), 5.f, 0.6f));
	// two needle tones, picked per tree, so a wood is not one flat green
	const bool bDarkTone = Rng.FRand() < 0.45f;
	UMaterialInterface* Needles = bWinter && WNeedles
		? static_cast<UMaterialInterface*>(bDarkTone && WNeedles2 ? WNeedles2 : WNeedles)
		: bDarkTone ? Surf(TEXT("needles2"), FRobotSurface(SHex(TEXT("#2a4130")), 0.f, 0.9f).Base(TEXT("VNeedles"), 3.f).Detail(TEXT("Grain"), 6.f, 0.5f))
		: Surf(TEXT("needles"), FRobotSurface(SHex(TEXT("#36523a")), 0.f, 0.9f).Base(TEXT("VNeedles"), 3.f).Detail(TEXT("Grain"), 6.f, 0.5f));
	const int32 Tone = bDarkTone ? 1 : 0;
	UMaterialInterface* SnowCap = bWinter ? SnowMat() : nullptr;
	// what is left of a tree once it has burnt: black wood
	UMaterialInterface* CharM = Surf(TEXT("char"), FRobotSurface(SHex(TEXT("#16120f")), 0.f, 0.97f).Base(TEXT("VBark"), 1.f).Detail(TEXT("Grain"), 4.f, 0.6f));

	FTree T;
	T.Base = Base; T.bFar = bFar; T.Look = Species;
	T.Height = Sp.TotalH * Sc * 100.f;
	T.Freq = Sp.Freq / FMath::Sqrt(Sc) * Rng.FRandRange(0.9f, 1.1f);
	T.Mass = Sc;
	const float PivotZ = FMath::Max(Sp.TrunkH * 0.6f, 0.3f) * Sc * 100.f;
	T.Pivot = Base + FVector(0.f, 0.f, PivotZ);
	T.Crown = Base + FVector(0.f, 0.f, Sp.CrownZ * Sc * 100.f);
	T.CrownR = FMath::Max(Sp.Rx, Sp.Rz) * Sc * 100.f;
	const float Lean = Rng.FRandRange(-4.f, 4.f), LeanYaw = Rng.FRandRange(0.f, 360.f);
	auto Part = [&](FName Key, UStaticMesh* Mesh, UMaterialInterface* M, const FTransform& X, int32 Cluster, bool bShadow, bool bCollide = false, uint8 Kind = 0)
	{
		// far trees never burn or shake: no charred parts for them
		if (Kind == 3 && bFar) return;
		// charred parts wait, shrunk to nothing, until the tree burns
		FTransform Shown = X;
		if (Kind == 3) Shown.SetScale3D(FVector(0.001f));
		const int32 I = Add(Key, Mesh, M, Shown, bCollide, bShadow);
		if (I == INDEX_NONE) return;
		if (TObjectPtr<UInstancedStaticMeshComponent>* C = Isms.Find(Key))
		{
			FPart Pt; Pt.Ism = C->Get(); Pt.Index = I; Pt.Rest = X; Pt.Cluster = Cluster; Pt.Kind = Kind;
			T.Parts.Add(Pt);
		}
	};

	// ---- trunk: a flared foot and the lower trunk stay put; the upper trunk moves with the crown
	const float R0 = Sp.TrunkR * Sc;
	if (R0 > 0.f)
	{
		const FRotator Tilt(Lean * FMath::Cos(FMath::DegreesToRadians(LeanYaw)), 0.f, Lean * FMath::Sin(FMath::DegreesToRadians(LeanYaw)));
		Add(K(TEXT("foot"), bBirch ? 1 : 0), Ball, Bark, FTransform(FRotator::ZeroRotator, Base + FVector(0, 0, 10.f), FVector(R0 * 3.2f, R0 * 3.2f, 0.7f)), false, !bFar);
		Add(K(bSolid ? TEXT("trunkC") : TEXT("trunk"), bBirch ? 1 : 0), Cyl, Bark, FTransform(Tilt, Base + FVector(0, 0, PivotZ * 0.5f), FVector(R0 * 2.f, R0 * 2.f, PivotZ / 100.f + 0.1f)), bSolid, true);
		const float TopZ = (Species == 3 ? Sp.TotalH * 0.85f : Sp.CrownZ + Sp.Rz * 0.25f) * Sc * 100.f;
		const float Up = TopZ - PivotZ;
		Part(K(TEXT("trunk"), bBirch ? 1 : 0), Cyl, Bark, FTransform(Tilt, T.Pivot + FVector(0, 0, Up * 0.5f - 5.f), FVector(R0 * 1.5f, R0 * 1.5f, Up / 100.f + 0.1f)), -1, true);
		// the charred skin the fire leaves on the trunk (hidden until then)
		Part(K(TEXT("char"), 0), Cyl, CharM, FTransform(Tilt, Base + FVector(0, 0, PivotZ * 0.5f), FVector(R0 * 2.12f, R0 * 2.12f, PivotZ / 100.f + 0.12f)), -2, true, false, 3);
		Part(K(TEXT("char"), 0), Cyl, CharM, FTransform(Tilt, T.Pivot + FVector(0, 0, Up * 0.5f - 5.f), FVector(R0 * 1.6f, R0 * 1.6f, Up / 100.f + 0.12f)), -1, true, false, 3);
	}

	// ---- crown
	if (Species == 3)
	{
		// spruce: tiers of needles up the trunk, each one a cluster that flutters on its own. Near trees: every tier is
		// a cone of dense needles with drooping boughs sticking out of it (the ragged silhouette of a real spruce), a
		// leader spike on top; in winter snow lies on each tier and along the boughs.
		const int32 NT = bFar ? 5 : 9;
		// a spruce is not a perfect cone: some are slim, some full, the crown kinks a little
		const float Slim = Rng.FRandRange(0.82f, 1.12f);
		const FVector Kink(Rng.FRandRange(-1.f, 1.f), Rng.FRandRange(-1.f, 1.f), 0.f);
		const float Top = Sp.TotalH * Sc;
		for (int32 k = 0; k < NT; ++k)
		{
			const float F = float(k) / NT; // 0 at the bottom tier
			const float Zk = (0.9f + F * (Sp.TotalH - 2.4f)) * Sc;
			const float Hk = (bFar ? 3.6f : 2.7f) * Sc * (1.f - 0.45f * F);
			const float Rk = Sp.Rx * Sc * Slim * FMath::Max(0.12f, 1.f - F * 0.95f) * Rng.FRandRange(0.88f, 1.1f);
			const FVector C = Base + Kink * (F * F * 25.f * Sc) + FVector(Rng.FRandRange(-6.f, 6.f), Rng.FRandRange(-6.f, 6.f), (Zk + Hk * 0.5f) * 100.f);
			FCluster Cl; Cl.Rest = C; Cl.Radius = Rk * 100.f;
			const int32 Ci = T.Clusters.Add(Cl);
			const float ConeYaw = Rng.FRandRange(0.f, 360.f);
			Part(K(TEXT("cone"), 3 + Tone * 10), ConeMesh(), Needles, FTransform(FRotator(Rng.FRandRange(-3.f, 3.f), ConeYaw, Rng.FRandRange(-3.f, 3.f)), C, FVector(Rk * 2.f, Rk * 2.f, Hk)), Ci, true, false, 1);
			if (SnowCap)
			{
				// snow lying on the tier: a flatter white cone over its upper part, and a heavy clump weighing a bough down
				const float Load = Rng.FRandRange(0.75f, 1.f);
				Part(K(TEXT("snowcap"), 3), ConeMesh(), SnowCap, FTransform(FRotator(0.f, ConeYaw + 37.f, 0.f), C + FVector(0, 0, Hk * 100.f * 0.16f), FVector(Rk * 1.82f * Load, Rk * 1.82f * Load, Hk * 0.62f)), Ci, true, false, 2);
				const float Ab = Rng.FRandRange(0.f, 2.f * PI);
				const FVector Lump = C + FVector(FMath::Cos(Ab) * Rk * 62.f, FMath::Sin(Ab) * Rk * 62.f, -Hk * 100.f * 0.22f);
				Part(K(TEXT("snowlump"), 3), Ball, SnowCap, FTransform(FRotator(0.f, FMath::RadiansToDegrees(Ab), 0.f), Lump, FVector(Rk * 0.55f, Rk * 0.38f, 0.16f * Sc)), Ci, false, false, 2);
			}
			if (bFar || k >= NT - 1) continue;
			// boughs: flattened needle sprays out from the trunk, drooping toward their tips
			const int32 NB = k < NT - 3 ? 5 : 3;
			const float B0 = Rng.FRandRange(0.f, 360.f);
			for (int32 b = 0; b < NB; ++b)
			{
				const float A = FMath::DegreesToRadians(B0 + b * 360.f / NB + Rng.FRandRange(-20.f, 20.f));
				const float Len = Rk * Rng.FRandRange(1.0f, 1.25f);
				const FVector Out(FMath::Cos(A), FMath::Sin(A), -Rng.FRandRange(0.2f, 0.45f));
				const FVector Dn = Out.GetSafeNormal();
				const FVector Root = Base + Kink * (F * F * 25.f * Sc) + FVector(0, 0, (Zk + Hk * 0.3f) * 100.f);
				const FVector Mid = Root + Dn * (Len * 50.f);
				// the cone's tip (+Z) points out along the bough, its flat side (X) faces up
				const FRotator Rb = FRotationMatrix::MakeFromZX(Dn, FVector::UpVector).Rotator();
				const float Wd = Rk * Rng.FRandRange(0.55f, 0.75f), Th = Wd * 0.32f;
				Part(K(TEXT("bough"), 3 + Tone * 10), ConeMesh(), Needles, FTransform(Rb, Mid, FVector(Th, Wd, Len)), Ci, true, false, 1);
				// the charred branch left when the needles have burnt
				Part(K(TEXT("char"), 1), Cyl, CharM, FTransform(Rb, Root + Dn * (Len * 38.f), FVector(0.05f * Sc + 0.03f, 0.05f * Sc + 0.03f, Len * 0.75f)), Ci, false, false, 3);
				if (SnowCap && b % 2 == 0)
				{
					const FVector UpL = Rb.RotateVector(FVector(1.f, 0.f, 0.f));
					Part(K(TEXT("boughsnow"), 3), Ball, SnowCap, FTransform(Rb, Mid + UpL * (Th * 38.f) - Dn * (Len * 8.f), FVector(Th * 0.8f, Wd * 0.75f, Len * 0.7f)), Ci, false, false, 2);
				}
			}
		}
		// the leader at the very top
		const FVector Tip = Base + Kink * (25.f * Sc) + FVector(0, 0, (Top - 0.9f * Sc) * 100.f);
		const int32 Ct = T.Clusters.Num() - 1;
		Part(K(TEXT("cone"), 3 + Tone * 10), ConeMesh(), Needles, FTransform(FRotator::ZeroRotator, Tip, FVector(0.35f * Sc, 0.35f * Sc, 1.9f * Sc)), Ct, true, false, 1);
		if (SnowCap) Part(K(TEXT("snowcap"), 3), ConeMesh(), SnowCap, FTransform(FRotator::ZeroRotator, Tip + FVector(0, 0, 35.f * Sc), FVector(0.3f * Sc, 0.3f * Sc, 0.9f * Sc)), Ct, false, false, 2);
	}
	else
	{
		const int32 N = bFar ? FMath::Max(3, Sp.N / 3) : Sp.N;
		for (int32 c = 0; c < N; ++c)
		{
			// spread over the crown's shell, more on top and toward the light
			FVector D = Rng.GetUnitVector();
			D.Z = D.Z * 0.75f + 0.25f;
			D.Normalize();
			const float Fr = Rng.FRandRange(0.4f, 0.85f) * (bFar ? 0.6f : 1.f);
			const FVector C = T.Crown + FVector(D.X * Sp.Rx, D.Y * Sp.Rx, D.Z * Sp.Rz) * Sc * Fr * 100.f;
			const float Rc = Rng.FRandRange(Sp.Rc0, Sp.Rc1) * Sc * (bFar ? 1.6f : 1.f);
			FCluster Cl; Cl.Rest = C; Cl.Radius = Rc * 100.f;
			const int32 Ci = T.Clusters.Add(Cl);
			if (Leaf)
			{
				Part(K(TEXT("core"), Species), Ball, Core, FTransform(FRotator::ZeroRotator, C, FVector(Rc * 1.25f, Rc * 1.25f, Rc * 1.05f)), Ci, true, false, 1);
				for (int32 q = 0; q < 3; ++q)
				{
					const FRotator Rr(Rng.FRandRange(-80.f, 80.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-80.f, 80.f));
					const FVector J = Rng.GetUnitVector() * Rc * 22.f;
					Part(K(TEXT("leaf"), Species), Card, Leaf, FTransform(Rr, C + J, FVector(Rc * 2.4f, Rc * 2.4f, 1.f)), Ci, true, false, 1);
				}
			}
			else
				Part(K(TEXT("blob"), Species), Ball, Core, FTransform(FRotator(0.f, Rng.FRandRange(0.f, 360.f), 0.f), C, FVector(Rc * 2.1f, Rc * 2.1f, Rc * 1.8f)), Ci, true, false, 1);
			// a branch out to the first clusters
			if (c < 5 && R0 > 0.f && !bFar)
			{
				const FVector From = Base + FVector(0, 0, FMath::Lerp(Sp.TrunkH, Sp.CrownZ, Rng.FRandRange(0.f, 0.6f)) * Sc * 100.f);
				const FVector To = FMath::Lerp(From, C, 0.85f);
				const FVector Dv = To - From;
				const float Len = Dv.Size();
				if (Len > 30.f)
					Part(K(TEXT("branch"), bBirch ? 1 : 0), Cyl, Bark, FTransform(FRotationMatrix::MakeFromZ(Dv / Len).Rotator(), (From + To) * 0.5f, FVector(R0 * 0.55f, R0 * 0.55f, Len / 100.f)), -1, true);
			}
		}
	}
	if (bFar) return; // far trees only stand there
	const int32 Ti = Trees.Add(MoveTemp(T));
	TreeCells.FindOrAdd(FIntPoint(FMath::FloorToInt(Base.X / 2000.f), FMath::FloorToInt(Base.Y / 2000.f))).Add(Ti);
}

void ARobotVillageScenery::Wake(int32 Ti)
{
	FTree& T = Trees[Ti];
	if (T.bActive) return;
	T.bActive = true;
	ActiveTrees.Add(Ti);
}

void ARobotVillageScenery::Push(const FVector& A, const FVector& B, float Strength)
{
	if (!Trees.Num() || Strength <= 0.f) return;
	const FVector Seg = B - A;
	const float L2 = FMath::Max(Seg.SizeSquared(), 1.f);
	const FVector Dir = Seg.GetSafeNormal();
	const float Reach = 900.f;
	const int32 X0 = FMath::FloorToInt((FMath::Min(A.X, B.X) - Reach - 600.f) / 2000.f), X1 = FMath::FloorToInt((FMath::Max(A.X, B.X) + Reach + 600.f) / 2000.f);
	const int32 Y0 = FMath::FloorToInt((FMath::Min(A.Y, B.Y) - Reach - 600.f) / 2000.f), Y1 = FMath::FloorToInt((FMath::Max(A.Y, B.Y) + Reach + 600.f) / 2000.f);
	if ((X1 - X0 + 1) * (Y1 - Y0 + 1) > 400) return;
	for (int32 Cx = X0; Cx <= X1; ++Cx)
		for (int32 Cy = Y0; Cy <= Y1; ++Cy)
		{
			const TArray<int32>* Cell = TreeCells.Find(FIntPoint(Cx, Cy));
			if (!Cell) continue;
			for (int32 Ti : *Cell)
			{
				FTree& T = Trees[Ti];
				// once per pass: only the frame whose segment holds the point of closest approach
				const float Tp = FVector::DotProduct(T.Crown - A, Seg) / L2;
				if (Tp <= 0.f || Tp > 1.f) continue;
				const FVector Q = A + Seg * Tp;
				const float D = FVector::Dist(Q, T.Crown);
				const float R = T.CrownR + Reach;
				if (D >= R) continue;
				const float K = Strength * FMath::Square(1.f - D / R);
				FVector Away = T.Crown - Q; Away.Z = 0.f;
				Away = Away.IsNearlyZero() ? FVector(-Dir.Y, Dir.X, 0.f) : Away.GetSafeNormal();
				const FVector Drag = FVector(Dir.X, Dir.Y, 0.f) * 0.35f;
				T.TiltV += FVector2D(Away.X + Drag.X, Away.Y + Drag.Y) * K * 0.05f / T.Mass;
				for (FCluster& C : T.Clusters)
				{
					const float Dc = FVector::Dist(C.Rest, Q);
					if (Dc > R) continue;
					const float Kc = K * (1.f - Dc / R);
					const FVector Ac = (C.Rest - Q).GetSafeNormal();
					C.Vel += (Ac + Dir * 0.4f + FMath::VRand() * 0.35f) * Kc * 75.f;
				}
				if (D < T.CrownR * 0.9f && !T.bFar)
					Shed(Q, 120.f, FMath::Clamp(int32(2.f + Strength * 2.5f), 1, 12), Dir * 2.f + Away, T.Look);
				// a round past the boughs shakes some of the snow loose: a few close passes clear the tree
				if (K > 0.12f) ShakeSnow(Ti, FMath::Clamp(0.06f + K * 0.12f, 0.f, 0.32f), Away * (1.f + K) + Dir * 0.8f);
				Wake(Ti);
			}
		}
}

void ARobotVillageScenery::Blast(const FVector& P, float RadiusM, float Damage)
{
	if (bAutumn && OnShed)
	{
		// a burst near the ground throws up the leaves lying there
		const float Lf = LeafFall(FVector2D(P.Y * 0.01f, P.X * 0.01f)), Gz = HeightCm(P.X, P.Y);
		if (Lf > 0.1f && P.Z < Gz + 250.f)
			OnShed(FVector(P.X, P.Y, Gz + 20.f), FMath::Clamp(RadiusM * 60.f, 80.f, 350.f), FMath::Clamp(int32(Lf * 30.f + RadiusM * 3.f), 6, 40), FVector(0.f, 0.f, 3.f), 0.55f + Lf * 0.3f);
	}
	if (!Trees.Num()) return;
	const float Reach = FMath::Max(RadiusM * 4.f, 8.f) * 100.f;
	const int32 X0 = FMath::FloorToInt((P.X - Reach - 600.f) / 2000.f), X1 = FMath::FloorToInt((P.X + Reach + 600.f) / 2000.f);
	const int32 Y0 = FMath::FloorToInt((P.Y - Reach - 600.f) / 2000.f), Y1 = FMath::FloorToInt((P.Y + Reach + 600.f) / 2000.f);
	const float Power = FMath::Sqrt(FMath::Max(Damage, 1.f)) * 0.12f + RadiusM * 0.3f;
	for (int32 Cx = X0; Cx <= X1; ++Cx)
		for (int32 Cy = Y0; Cy <= Y1; ++Cy)
		{
			const TArray<int32>* Cell = TreeCells.Find(FIntPoint(Cx, Cy));
			if (!Cell) continue;
			for (int32 Ti : *Cell)
			{
				FTree& T = Trees[Ti];
				const float D = FMath::Max(0.f, FVector::Dist(T.Crown, P) - T.CrownR * 0.5f);
				if (D >= Reach) continue;
				// Do not ignore this whole actor: it also owns the terrain.
				// Sample the receiving crown's front so the trunk cannot shadow itself.
				const FVector Receiving = T.Crown + (P - T.Crown).GetSafeNormal() * FMath::Min(200.f, T.CrownR * .5f);
				const float Exposure = FRobotBlastModel::Exposure(GetWorld(), P, Receiving);
				if (Exposure <= 0.f) continue;
				const float K = Power * FMath::Pow(1.f - D / Reach, 1.5f) * Exposure;
				FVector Away = T.Crown - P; Away.Z = 0.f;
				Away = Away.IsNearlyZero() ? FMath::VRand().GetSafeNormal2D() : Away.GetSafeNormal();
				T.TiltV += FVector2D(Away.X, Away.Y) * K * 0.25f / T.Mass;
				int32 Torn = 0;
				const int32 MaxTorn = FMath::Clamp(int32(K * 1.2f - 0.5f), 0, 4);
				for (int32 Ci = 0; Ci < T.Clusters.Num(); ++Ci)
				{
					FCluster& C = T.Clusters[Ci];
					if (C.bGone) continue;
					const float Dc = FVector::Dist(C.Rest, P);
					const FVector Ac = (C.Rest - P).GetSafeNormal();
					C.Vel += (Ac + FMath::VRand() * 0.3f) * K * 260.f * FMath::Max(0.f, 1.f - Dc / (Reach + T.CrownR));
					// a burst inside the crown tears clusters off (not the spruce: it only loses needles)
					if (T.Look != 3 && Torn < MaxTorn && Dc < RadiusM * 160.f + C.Radius && FMath::FRand() < 0.7f) { Strip(T, Ci, Ac); ++Torn; }
				}
				if (D < Reach * 0.5f) Shed(T.Crown, T.CrownR * 0.8f, FMath::Clamp(int32(K * 10.f), 2, 40), Away * K * 2.f + FVector(0, 0, 1.f), T.Look);
				// the shock throws the snow off (a big blast close by clears it all)
				ShakeSnow(Ti, FMath::Clamp(K * 0.45f, 0.f, 1.f), Away * (1.5f + K) + FVector(0, 0, 0.5f));
				// the fireball sets it alight: close and strong at once, or heat building up over a few blasts;
				// snow on the boughs and a wet trunk hold it off
				if (!T.bBurnt && T.Burn < 0.f)
				{
					const float Near = FMath::Clamp(1.f - D / (RadiusM * 180.f + T.CrownR), 0.f, 1.f);
					T.Heat += Near * Exposure * (0.35f + FMath::Sqrt(FMath::Max(Damage, 1.f)) * 0.07f) * (1.f - 0.55f * (bWinter ? T.Snow : 0.f));
					if (T.Heat >= 1.f) Ignite(Ti);
				}
				Wake(Ti);
			}
		}
}

void ARobotVillageScenery::Strip(FTree& T, int32 Ci, const FVector& Away)
{
	FCluster& C = T.Clusters[Ci];
	if (T.bLeafy)
	{
		// Alesino's trees: the burst strips a share of the leaves; the limbs and twigs stay
		Shed(C.Rest, C.Radius, 30, Away * 4.f + FVector(0, 0, 2.f), T.Look);
		SetBare(T, T.Bare + 0.22f);
		return;
	}
	C.bGone = true;
	Shed(C.Rest, C.Radius, 26, Away * 4.f + FVector(0, 0, 2.f), T.Look);
}

void ARobotVillageScenery::SetBare(FTree& T, float Bare)
{
	T.Bare = FMath::Clamp(Bare, 0.f, 1.f);
	if (!T.Parts.IsValidIndex(T.LeafPart)) return;
	if (UInstancedStaticMeshComponent* C = T.Parts[T.LeafPart].Ism.Get()) C->SetCustomDataValue(T.Parts[T.LeafPart].Index, 0, T.Bare, true);
}

void ARobotVillageScenery::ResetTrees()
{
	for (FTree& T : Trees)
	{
		T.Tilt = T.TiltV = FVector2D::ZeroVector;
		for (FCluster& C : T.Clusters) { C.bGone = false; C.Off = C.Vel = FVector::ZeroVector; }
		T.Snow = 1.f; T.Heat = 0.f; T.Burn = -1.f; T.Char = 0.f; T.Smoulder = 0.f; T.bBurnt = false;
		T.FireSeed = 0.f; T.SiteIn = 0.f; T.Litter = 0;
		if (T.bLeafy && T.Bare != T.Bare0) SetBare(T, T.Bare0);
		for (const FPart& Pt : T.Parts)
			if (UInstancedStaticMeshComponent* C = Pt.Ism.Get())
			{
				FTransform X = Pt.Rest;
				if (Pt.Kind == 3) X.SetScale3D(FVector(0.001f));
				C->UpdateInstanceTransform(Pt.Index, X, true, false, true);
			}
		T.bActive = false;
	}
	ActiveTrees.Reset();
	for (const TPair<FName, TObjectPtr<UInstancedStaticMeshComponent>>& It : Isms) if (It.Value && It.Key.ToString().StartsWith(TEXT("t"))) It.Value->MarkRenderStateDirty();
	if (LeafIsm) { LeafIsm->ClearInstances(); }
	LeafBits.Reset();
	if (SnowIsm) SnowIsm->ClearInstances();
	SnowBits.Reset();
	Burning.Reset();
	for (FFireLight& F : FireLights) if (UPointLightComponent* L = F.L.Get()) L->DestroyComponent();
	FireLights.Reset();
}

void ARobotVillageScenery::StepTrees(float Dt)
{
	if (!ActiveTrees.Num()) return;
	Dt = FMath::Min(Dt, 0.05f);
	TSet<UInstancedStaticMeshComponent*> Touched;
	for (int32 a = ActiveTrees.Num() - 1; a >= 0; --a)
	{
		FTree& T = Trees[ActiveTrees[a]];
		// the crown: a damped spring about the pivot (semi-implicit Euler, stable at these rates)
		const float W = 2.f * PI * T.Freq, Zeta = 0.11f;
		T.TiltV += (-W * W * T.Tilt - 2.f * Zeta * W * T.TiltV) * Dt;
		T.Tilt += T.TiltV * Dt;
		if (T.Tilt.Size() > 0.2f) { T.Tilt = T.Tilt.GetSafeNormal() * 0.2f; T.TiltV *= 0.5f; }
		// the leaf clusters shiver on their own, quicker and lighter
		bool bQuiet = T.Tilt.Size() < 6e-4f && T.TiltV.Size() < 2e-3f;
		const float Wc = 2.f * PI * T.Freq * 3.4f, Zc = 0.16f;
		for (FCluster& C : T.Clusters)
		{
			C.Vel += (-Wc * Wc * C.Off - 2.f * Zc * Wc * C.Vel) * Dt;
			C.Off += C.Vel * Dt;
			if (C.Off.Size() > C.Radius * 0.45f) { C.Off = C.Off.GetSafeNormal() * C.Radius * 0.45f; C.Vel *= 0.5f; }
			if (C.Off.Size() > 0.4f || C.Vel.Size() > 2.f) bQuiet = false;
		}
		if (T.Burn >= 0.f) bQuiet = false; // a burning tree changes every frame
		// Alesino's trees burn bare: the leaves go, the limbs stay and blacken
		if (T.bLeafy && T.Burn >= 0.f && T.Bare < 1.f) SetBare(T, FMath::Max(T.Bare, FMath::Clamp(T.Char * 1.5f, 0.f, 1.f)));
		if (bQuiet) { T.Tilt = T.TiltV = FVector2D::ZeroVector; for (FCluster& C : T.Clusters) C.Off = C.Vel = FVector::ZeroVector; }
		const FQuat Q = TiltQuat(T.Tilt);
		for (const FPart& Pt : T.Parts)
		{
			UInstancedStaticMeshComponent* C = Pt.Ism.Get();
			if (!C) continue;
			// how much of this part shows: snow by the load left on the tree, needles burn away, charred wood appears
			float Show = 1.f;
			if (Pt.Kind == 2) Show = T.Snow > 0.03f ? FMath::Lerp(0.35f, 1.f, T.Snow) : 0.f;
			else if (Pt.Kind == 1) Show = T.bLeafy ? 1.f : T.bBurnt ? 0.f : 1.f - 0.8f * FMath::Clamp(T.Char * 1.3f - 0.15f, 0.f, 1.f);
			else if (Pt.Kind == 3) Show = FMath::Clamp(T.Char * 1.6f - 0.1f, 0.f, 1.f);
			if (Pt.Cluster == -2)
			{
				// the lower trunk stands still
				FTransform Xs = Pt.Rest;
				Xs.SetScale3D(Show > 0.01f ? Pt.Rest.GetScale3D() * FMath::Lerp(0.9f, 1.f, Show) : FVector(0.001f));
				C->UpdateInstanceTransform(Pt.Index, Xs, true, false, true);
				Touched.Add(C);
				continue;
			}
			FQuat Rq = Q;
			FVector Off = FVector::ZeroVector;
			bool bGone = Show < 0.01f;
			if (Pt.Cluster >= 0)
			{
				const FCluster& Cl = T.Clusters[Pt.Cluster];
				Off = Cl.Off; bGone = bGone || (Cl.bGone && Pt.Kind != 3);
				const float Ang = Off.Size() / FMath::Max(Cl.Radius, 30.f) * 0.6f;
				if (Ang > 1e-4f) Rq = FQuat(FVector(Off.Y, -Off.X, 0.f).GetSafeNormal(), Ang) * Q;
			}
			const FVector L = Pt.Rest.GetLocation();
			// snow and charred wood scale toward their own middle; burning needles shrink toward the trunk
			const FVector Sc3 = bGone ? FVector(0.001f) : Pt.Rest.GetScale3D() * (Pt.Kind == 3 ? FMath::Lerp(0.6f, 1.f, Show) : Show);
			FVector Lw = L;
			if (Pt.Kind == 1 && Show < 1.f) { const FVector Ax(T.Base.X, T.Base.Y, L.Z); Lw = FMath::Lerp(Ax, L, FMath::Lerp(0.55f, 1.f, Show)); }
			const FTransform X(Rq * Pt.Rest.GetRotation(), T.Pivot + Q.RotateVector(Lw - T.Pivot) + Off, Sc3);
			C->UpdateInstanceTransform(Pt.Index, X, true, false, true);
			Touched.Add(C);
		}
		if (bQuiet) { T.bActive = false; ActiveTrees.RemoveAtSwap(a); }
	}
	for (UInstancedStaticMeshComponent* C : Touched) C->MarkRenderStateDirty();
}

// ------------------------------------------------------------------ snow off the boughs, fire

void ARobotVillageScenery::ShakeSnow(int32 Ti, float Amount, const FVector& Push)
{
	FTree& T = Trees[Ti];
	if (!bWinter || T.bFar || T.Snow <= 0.f || Amount <= 0.f) return;
	const float Lost = FMath::Min(T.Snow, Amount);
	T.Snow -= Lost;
	if (T.Snow < 0.03f) T.Snow = 0.f;
	// clumps tumble off the tiers, a cloud of powder hangs in the air under the crown
	const int32 N = FMath::Clamp(FMath::RoundToInt(Lost * 34.f * T.Mass), 2, 26);
	for (int32 i = 0; i < N; ++i)
	{
		const float H = FMath::FRandRange(0.15f, 0.9f);
		const float Rr = T.CrownR * (1.f - H) * FMath::FRandRange(0.4f, 1.f);
		const float A = FMath::FRandRange(0.f, 2.f * PI);
		FSnowBit B;
		B.P = T.Base + FVector(FMath::Cos(A) * Rr, FMath::Sin(A) * Rr, T.Height * H);
		B.V = Push * FMath::FRandRange(0.3f, 0.9f) + FVector(FMath::FRandRange(-0.6f, 0.6f), FMath::FRandRange(-0.6f, 0.6f), FMath::FRandRange(-0.5f, 0.8f));
		B.Size = FMath::FRandRange(0.12f, 0.34f) * FMath::Sqrt(T.Mass);
		B.Life = FMath::FRandRange(3.f, 5.f);
		SnowBits.Add(B);
	}
	const int32 Puffs = FMath::Clamp(FMath::RoundToInt(Lost * 6.f), 1, 4);
	for (int32 i = 0; i < Puffs; ++i)
	{
		const FVector At = T.Base + FVector(FMath::FRandRange(-1.f, 1.f) * T.CrownR * 0.5f, FMath::FRandRange(-1.f, 1.f) * T.CrownR * 0.5f, T.Height * FMath::FRandRange(0.25f, 0.75f));
		FRobotFx::Smoke(this, At, FMath::Clamp(T.CrownR / 100.f * 1.4f, 1.5f, 4.5f), FMath::FRandRange(1.6f, 2.6f), 0.9f, FVector(Push.X * 0.3f, Push.Y * 0.3f, -0.5f));
	}
	Wake(Ti);
}

void ARobotVillageScenery::StepSnowBits(float Dt)
{
	if (!SnowBits.Num()) return;
	if (!SnowIsm)
	{
		SnowIsm = Ism(TEXT("snowbits"), FRobotShapes::Sphere(), SnowMat(), false, false, 0.f, false);
		if (!SnowIsm) { SnowBits.Reset(); return; }
	}
	Dt = FMath::Min(Dt, 0.05f);
	// the instances are rebuilt each frame (a few hundred at most)
	if (SnowBits.Num() > 400) SnowBits.RemoveAt(0, SnowBits.Num() - 400);
	TArray<FTransform> X;
	X.Reserve(SnowBits.Num());
	for (int32 i = SnowBits.Num() - 1; i >= 0; --i)
	{
		FSnowBit& B = SnowBits[i];
		B.Age += Dt;
		if (B.Age > B.Life) { SnowBits.RemoveAtSwap(i); continue; }
		if (!B.bLanded)
		{
			// a clump falls fast, breaking up a little as it goes
			B.V *= FMath::Exp(-0.8f * Dt);
			B.V.Z -= 9.f * Dt;
			B.P += B.V * Dt * 100.f;
			const float G = FRobotGround::Z(B.P.X, B.P.Y) + 3.f;
			if (B.P.Z < G) { B.P.Z = G; B.bLanded = true; B.Life = B.Age + FMath::FRandRange(2.f, 3.5f); }
		}
	}
	for (const FSnowBit& B : SnowBits)
	{
		const float Fade = FMath::Clamp((B.Life - B.Age) / 1.5f, 0.f, 1.f);
		// landed clumps lie flat and sink into the snow
		const FVector S3 = B.bLanded ? FVector(B.Size * 1.5f, B.Size * 1.5f, B.Size * 0.35f) * Fade : FVector(B.Size, B.Size, B.Size * 0.8f);
		X.Add(FTransform(FRotator::ZeroRotator, B.P, S3.ComponentMax(FVector(0.001f))));
	}
	SnowIsm->ClearInstances();
	if (X.Num()) SnowIsm->AddInstances(X, false, true);
}

void ARobotVillageScenery::Heat(const FVector& P, float RadiusM, float Amount)
{
	// the server decides what catches fire; its clients are told (ERobotNetEv::TreeFire)
	if (!Trees.Num() || Amount <= 0.f || P.ContainsNaN() || FRobotNet::IsClient(this)) return;
	const float Reach = FMath::Max(RadiusM, 0.5f) * 100.f;
	const int32 X0 = FMath::FloorToInt((P.X - Reach - 600.f) / 2000.f), X1 = FMath::FloorToInt((P.X + Reach + 600.f) / 2000.f);
	const int32 Y0 = FMath::FloorToInt((P.Y - Reach - 600.f) / 2000.f), Y1 = FMath::FloorToInt((P.Y + Reach + 600.f) / 2000.f);
	if ((X1 - X0 + 1) * (Y1 - Y0 + 1) > 64) return;
	for (int32 Cx = X0; Cx <= X1; ++Cx)
		for (int32 Cy = Y0; Cy <= Y1; ++Cy)
		{
			const TArray<int32>* Cell = TreeCells.Find(FIntPoint(Cx, Cy));
			if (!Cell) continue;
			for (int32 Ti : *Cell)
			{
				FTree& T = Trees[Ti];
				if (T.bFar || T.bBurnt || T.Burn >= 0.f) continue;
				// the flame has to lick the boughs, or the trunk under them
				const float ToCrown = FMath::Max(0.f, FVector::Dist(T.Crown, P) - T.CrownR * 0.75f);
				const float ToTrunk = FMath::Max(0.f, FMath::PointDistToSegment(P, T.Base, T.Base + FVector(0.f, 0.f, T.Height * 0.6f)) - 40.f) * 1.5f;
				const float D = FMath::Min(ToCrown, ToTrunk);
				if (D >= Reach) continue;
				const float Wet = bWinter ? T.Snow : 0.f;
				T.Heat += Amount * (1.f - D / Reach) * (1.f - 0.7f * Wet);
				if (Wet > 0.03f)
				{
					// before the boughs can burn the flame has to melt the snow off them
					T.Snow = FMath::Max(0.f, T.Snow - Amount * 0.3f);
					Wake(Ti);
				}
				if (T.Heat >= 1.f) Ignite(Ti);
			}
		}
}

void ARobotVillageScenery::NetIgnite(int32 Index, float BurnLen)
{
	if (Trees.IsValidIndex(Index)) Ignite(Index, FMath::Max(BurnLen, 1.f));
}

void ARobotVillageScenery::Ignite(int32 Ti, float NetBurnLen)
{
	FTree& T = Trees[Ti];
	if (T.bFar || T.bBurnt || T.Burn >= 0.f) return;
	const bool bFromServer = NetBurnLen > 0.f;
	if (!bFromServer && FRobotNet::IsClient(this)) return; // a client's own blasts and flames only draw: the server lights the tree
	T.Burn = 0.f;
	// resinous needles go up fast; a leafy crown takes its time
	T.BurnLen = bFromServer ? NetBurnLen : FMath::FRandRange(18.f, 28.f) * FMath::Sqrt(FMath::Max(T.Mass, 0.4f)) * (T.Look == 3 ? 0.8f : 1.f);
	T.FireSeed = FMath::FRand(); T.SiteIn = 0.f; T.Litter = 0;
	Burning.Add(Ti);
	if (!bFromServer && FRobotNet::HasRemotes(this))
		FRobotNet::Record(this, MoveTemp(FRobotNetEvent(ERobotNetEv::TreeFire).SetU(uint16(Ti)).SetF(0, T.BurnLen)), true);
	// the burning trees nearest the fighting get a flickering light (a handful at a time)
	if (FireLights.Num() < 6)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(this);
		L->SetMobility(EComponentMobility::Movable);
		L->SetupAttachment(RootComponent);
		L->SetWorldLocation(T.Base + FVector(0.f, 0.f, T.Height * 0.4f));
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(0.f);
		L->SetLightColor(FLinearColor(1.f, 0.55f, 0.2f));
		L->SetAttenuationRadius(2600.f);
		L->SetSourceRadius(150.f);
		L->SetCastShadows(false);
		L->SetVolumetricScatteringIntensity(4.f);
		L->RegisterComponent();
		FFireLight F; F.Tree = Ti; F.L = L; F.Phase = FMath::FRandRange(0.f, 10.f);
		FireLights.Add(F);
	}
	Wake(Ti);
}

void ARobotVillageScenery::StepFire(float Dt)
{
	if (!Burning.Num()) return;
	Dt = FMath::Min(Dt, 0.05f);
	FireFxT += Dt;
	const bool bFx = FireFxT >= 0.05f; // flames and smoke at 20 Hz
	const float FxDt = FireFxT;
	if (bFx) FireFxT = 0.f;
	// One reliable event lights the tree on every machine; each then draws its own flames, smoke and embers,
	// so nothing below goes over the network. Only the server lets the fire jump to other trees.
	FRobotNetMute Local;
	const bool bDecides = !FRobotNet::IsClient(this);
	FVector Eye = FVector::ZeroVector; bool bEye = false;
	if (bFx)
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController()) { FRotator View; PC->GetPlayerViewPoint(Eye, View); bEye = true; }
	ARobotFxHost* Host = bFx ? ARobotFxHost::Get(this) : nullptr;
	const float Fine = Host ? Host->FineDetail() : 1.f;
	for (int32 b = Burning.Num() - 1; b >= 0; --b)
	{
		const int32 Ti = Burning[b];
		FTree& T = Trees[Ti];
		if (T.Burn < 0.f) { Burning.RemoveAtSwap(b); continue; }
		T.Burn += Dt;
		const float P = T.Burn / T.BurnLen;
		// the fire catches in the lower boughs, roars up through the crown, then dies to embers
		const float Flame = P < 1.f ? FMath::Clamp(P * 4.f, 0.f, 1.f) * FMath::Clamp((1.f - P) * 3.f, 0.f, 1.f) : 0.f;
		T.Char = FMath::Clamp(P * 1.15f, 0.f, 1.f);
		T.Snow = FMath::Max(0.f, T.Snow - Dt * 0.35f); // the heat melts what snow is left
		// the wind at the crown: it leans the flames, carries the smoke and sparks, and drives the fire downwind
		const FVector Air = RobotFireAir::WindAt(this, T.Crown);
		const float Blow = Air.Size2D();
		const FVector Lee = Blow > 0.2f ? FVector(Air.X, Air.Y, 0.f) / Blow : FVector::ZeroVector;
		const bool bResin = T.Look == 3;
		const float Big = FMath::Sqrt(FMath::Max(T.Mass, 0.2f));
		// trees far from the camera burn with fewer seats, less smoke and no sparks
		const float FarCm = bEye ? FVector::Dist(Eye, T.Crown) : 0.f;
		const float Near = (FarCm > 11000.f ? 0.45f : FarCm > 6000.f ? 0.7f : 1.f) * Fine;
		if (bFx && Flame > 0.f)
		{
			// Seats of fire: fixed places in the crown that keep burning (one emitter each, fed before its
			// flame can gap) and climb with the fire, low boughs first, the whole crown at its height.
			T.SiteIn -= FxDt;
			if (T.SiteIn <= 0.f)
			{
				T.SiteIn = 0.15f;
				const int32 Seats = FMath::Clamp(FMath::RoundToInt((2.f + 3.f * Flame) * Big * Near), 2, 6);
				const float Top = FMath::Clamp(0.25f + P * 2.2f, 0.f, 0.95f);
				const FQuat Sway = TiltQuat(T.Tilt);
				for (int32 s = 0; s < Seats; ++s)
				{
					const float Jit = FMath::Frac(T.FireSeed * 7.31f + s * 0.618f);
					const float H = FMath::Lerp(0.07f, Top, (s + 0.35f + 0.3f * Jit) / Seats);
					const float A = (T.FireSeed + s * 0.382f) * 2.f * PI;
					const float Rr = T.CrownR * (1.f - H * 0.8f) * (0.25f + 0.5f * Jit);
					// the lee side burns hardest: the wind lays the flames into it
					FVector At = T.Base + FVector(FMath::Cos(A) * Rr, FMath::Sin(A) * Rr, T.Height * H) + Lee * (T.CrownR * 0.2f * FMath::Min(Blow * 0.25f, 1.f));
					At = T.Pivot + Sway.RotateVector(At - T.Pivot); // the seat rides the swaying crown
					const float Scale = FMath::Lerp(1.6f, 3.4f, Flame) * Big * (0.8f + 0.4f * Jit) * (bResin ? 1.2f : 1.f);
					if (!RobotNiagaraFire::Ground(this, At, Scale)) FRobotFx::Fire(this, At, Scale);
				}
			}
			// the smoke column: thick and dark over a roaring crown, bent over by the wind as it climbs
			if (FMath::FRand() < FxDt * (1.2f + 1.8f * Flame) * Near)
			{
				const FVector From = T.Base + FVector(FMath::FRandRange(-0.3f, 0.3f) * T.CrownR, FMath::FRandRange(-0.3f, 0.3f) * T.CrownR, T.Height * FMath::FRandRange(0.7f, 1.05f)) + Lee * T.CrownR * 0.25f;
				FRobotFx::FireSmoke(this, From, FMath::Lerp(3.f, 6.f, Flame) * FMath::Sqrt(Big), FMath::FRandRange(5.f, 8.f), (bResin ? 0.75f : 0.55f) * (0.6f + 0.4f * Flame),
					Air * 0.5f + FVector(FMath::FRandRange(-0.3f, 0.3f), FMath::FRandRange(-0.3f, 0.3f), 2.6f + 1.4f * Flame), 0.75f * Flame);
			}
			// sparks and firebrands lofted on the fire's own draught, then carried off downwind
			if (Near >= 0.7f && FMath::FRand() < FxDt * (3.f + 6.f * Flame) * (bResin ? 1.6f : 1.f) * Near)
			{
				const float A = FMath::FRandRange(0.f, 2.f * PI), Rr = T.CrownR * FMath::FRandRange(0.f, 0.6f);
				FRobotFx::Ember(this, T.Base + FVector(FMath::Cos(A) * Rr, FMath::Sin(A) * Rr, T.Height * FMath::FRandRange(0.35f, 0.95f)),
					Air * 0.6f + FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(2.5f, 6.f)), FMath::FRandRange(0.016f, 0.03f), FMath::FRandRange(1.2f, 2.6f), 0.9f);
			}
			// burning leaves and twigs come down
			if (Near >= 1.f && Flame > 0.3f && (!T.bLeafy || T.Bare < 0.95f) && FMath::FRand() < FxDt * 0.8f)
				Shed(T.Crown, T.CrownR * 0.6f, 2, Air * 0.3f + FVector(0.f, 0.f, 1.2f), T.Look);
			// ... and set the litter under the tree alight: a patch of fire on the ground, a burn where it was
			const int32 Due = P > 0.62f ? 2 : P > 0.28f ? 1 : 0;
			if (T.Litter < Due)
			{
				++T.Litter;
				if (ARobotScars* Sc = FarCm < 14000.f ? ARobotScars::Get(this) : nullptr)
				{
					const float A = FMath::FRandRange(0.f, 2.f * PI), Rr = T.CrownR * FMath::FRandRange(0.15f, 0.6f);
					FVector Spot = T.Base + FVector(FMath::Cos(A) * Rr, FMath::Sin(A) * Rr, 0.f) + Lee * T.CrownR * 0.3f;
					Spot.Z = HeightCm(Spot.X, Spot.Y);
					Sc->AddFire(Spot, Normal(Spot.X, Spot.Y), FMath::FRandRange(0.45f, 0.8f) * Big, FMath::FRandRange(5.f, 9.f), FMath::FRandRange(14.f, 20.f));
				}
			}
		}
		// The fire jumps to neighbours whose boughs are dry (snowy ones hold out longer). Wind lays the flames
		// over and throws sparks ahead, so it runs downwind much faster than it creeps back against the wind.
		if (bDecides && Flame > 0.45f)
		{
			const FIntPoint Cc(FMath::FloorToInt(T.Base.X / 2000.f), FMath::FloorToInt(T.Base.Y / 2000.f));
			const float Gale = FMath::Min(Blow, 9.f);
			for (int32 dx = -1; dx <= 1; ++dx)
				for (int32 dy = -1; dy <= 1; ++dy)
					if (const TArray<int32>* Cell = TreeCells.Find(Cc + FIntPoint(dx, dy)))
						for (int32 Oi : *Cell)
						{
							if (Oi == Ti) continue;
							FTree& O = Trees[Oi];
							if (O.bBurnt || O.Burn >= 0.f) continue;
							const float Dd = FVector::Dist2D(O.Base, T.Base);
							const FVector To = FVector(O.Base.X - T.Base.X, O.Base.Y - T.Base.Y, 0.f).GetSafeNormal();
							const float Down = FVector::DotProduct(To, Lee); // 1 = straight downwind
							const float Reach = (T.CrownR + O.CrownR) * 0.9f + 150.f + FMath::Max(0.f, Down) * Gale * 110.f;
							if (Dd > Reach) continue;
							const float Fan = FMath::Clamp(1.f + Down * Gale * 0.14f, 0.35f, 2.4f);
							O.Heat += Dt * Flame * 0.09f * Fan * (1.f - Dd / Reach) * (1.f - 0.85f * (bWinter ? O.Snow : 0.f));
							if (O.Heat >= 1.f) Ignite(Oi);
						}
		}
		if (P >= 1.f && !T.bBurnt)
		{
			T.bBurnt = true;
			T.Char = 1.f;
			T.Smoulder = 25.f;
		}
		if (T.bBurnt)
		{
			// pale smoke curls off the black trunk and trails away on the wind for a while, then it is cold
			T.Smoulder -= Dt;
			if (bFx && FMath::FRand() < FxDt * 1.2f * Near)
				FRobotFx::FireSmoke(this, T.Base + FVector(0.f, 0.f, T.Height * FMath::FRandRange(0.2f, 0.6f)), 1.4f, 4.f, 0.2f, Air * 0.3f + FVector(0.f, 0.f, 1.2f), 0.f);
			// the last embers in the charred wood
			if (bFx && Near >= 1.f && T.Smoulder > 12.f && FMath::FRand() < FxDt * 0.7f)
				FRobotFx::Ember(this, T.Base + FVector(0.f, 0.f, T.Height * FMath::FRandRange(0.15f, 0.5f)), Air * 0.4f + FVector(FMath::FRandRange(-0.5f, 0.5f), FMath::FRandRange(-0.5f, 0.5f), FMath::FRandRange(0.8f, 2.f)), 0.014f, FMath::FRandRange(0.8f, 1.6f), 0.9f);
			if (T.Smoulder <= 0.f) { T.Burn = -1.f; Burning.RemoveAtSwap(b); }
		}
		Wake(Ti);
	}
	// fire light: flickers with the flames, then goes out
	for (int32 i = FireLights.Num() - 1; i >= 0; --i)
	{
		FFireLight& F = FireLights[i];
		UPointLightComponent* L = F.L.Get();
		const FTree* T = Trees.IsValidIndex(F.Tree) ? &Trees[F.Tree] : nullptr;
		const float P = T && T->BurnLen > 0.f ? T->Burn / T->BurnLen : 2.f;
		const float Flame = T && T->Burn >= 0.f && P < 1.f ? FMath::Clamp(P * 4.f, 0.f, 1.f) * FMath::Clamp((1.f - P) * 3.f, 0.f, 1.f) : 0.f;
		if (!L || !T || T->bBurnt || T->Burn < 0.f)
		{
			if (L) L->DestroyComponent();
			FireLights.RemoveAtSwap(i);
			continue;
		}
		F.Phase += Dt;
		// an uneven flicker: slow breathing with quick, irregular flares on top
		const float Flick = 0.78f + 0.14f * FMath::PerlinNoise1D(F.Phase * 3.1f) + 0.12f * FMath::PerlinNoise1D(F.Phase * 9.7f + 5.f) + 0.05f * FMath::Sin(F.Phase * 29.f + 1.3f);
		L->SetIntensity(550.f * Flame * Flick * FMath::Sqrt(FMath::Max(.2f,T->Mass)));
		L->SetWorldLocation(T->Base + FVector(0.f, 0.f, T->Height * FMath::Clamp(0.2f + P, 0.2f, 0.7f)));
	}
}

bool ARobotVillageScenery::CoverAt(const FVector2D& P, float RadiusM) const
{
	const FVector W(P.Y * 100.f, P.X * 100.f, 0.f);
	const float R = RadiusM * 100.f;
	const FIntPoint Cc(FMath::FloorToInt(W.X / 2000.f), FMath::FloorToInt(W.Y / 2000.f));
	int32 Live = 0;
	for (int32 dx = -1; dx <= 1; ++dx)
		for (int32 dy = -1; dy <= 1; ++dy)
			if (const TArray<int32>* Cell = TreeCells.Find(Cc + FIntPoint(dx, dy)))
				for (int32 Ti : *Cell)
				{
					const FTree& T = Trees[Ti];
					if (T.bBurnt || T.Char > 0.6f) continue;
					if (FVector::Dist2D(T.Base, W) < R && ++Live >= 2) return true;
				}
	return false;
}

// ------------------------------------------------------------------ loose leaves

void ARobotVillageScenery::Shed(const FVector& At, float RadiusCm, int32 N, const FVector& Push, int32 Look)
{
	if (bAutumn)
	{
		// Alesino: real leaves, flown by the wind (ARobotAutumnWind); a leafy tree's Look carries its colour
		if (OnShed) OnShed(At, RadiusCm, N, Push, Look >= 100 ? (Look - 100) * 0.01f : 0.5f);
		return;
	}
	if (!LeafIsm)
	{
		const FLeafLook& L = GLooks[FMath::Clamp(Look, 0, 5)];
		// in the snow, shaken trees drop clumps of snow and needles instead of leaves
		LeafIsm = Ism(TEXT("leafbits"), FRobotShapes::Cube(), bWinter ? SnowMat() : FRobotArt::Surface(this, FRobotSurface(SHex(L.C2), 0.f, 0.8f)), false, false, 0.f, false);
	}
	if (!LeafIsm) return;
	for (int32 i = 0; i < N; ++i)
	{
		if (LeafBits.Num() >= 320)
		{
			// recycle the oldest
			int32 Old = 0;
			for (int32 k = 1; k < LeafBits.Num(); ++k) if (LeafBits[k].Age / LeafBits[k].Life > LeafBits[Old].Age / LeafBits[Old].Life) Old = k;
			LeafBits[Old].Age = LeafBits[Old].Life;
			continue;
		}
		FLeafBit B;
		B.P = At + FMath::VRand() * FMath::FRandRange(0.f, RadiusCm);
		B.V = Push * FMath::FRandRange(0.4f, 1.2f) + FMath::VRand() * 1.4f + FVector(0, 0, FMath::FRandRange(0.f, 1.2f));
		B.R = FRotator(FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f), FMath::FRandRange(0.f, 360.f));
		B.Spin = FMath::FRandRange(-260.f, 260.f);
		B.Life = FMath::FRandRange(6.f, 10.f);
		B.Phase = FMath::FRandRange(0.f, 6.28f);
		B.Index = LeafIsm->AddInstance(FTransform(B.R, B.P, FVector(0.07f, 0.045f, 0.004f)), true);
		LeafBits.Add(B);
	}
}

void ARobotVillageScenery::StepLeaves(float Dt)
{
	if (!LeafIsm || !LeafBits.Num()) return;
	Dt = FMath::Min(Dt, 0.05f);
	bool bAnyAlive = false;
	for (FLeafBit& B : LeafBits)
	{
		B.Age += Dt;
		if (!B.bLanded)
		{
			// paper-light: strong drag, slow fall, a flutter from side to side
			B.V *= FMath::Exp(-2.4f * Dt);
			B.V.Z -= 3.2f * Dt;
			const FVector Flutter(FMath::Sin(B.Age * 3.1f + B.Phase) * 0.7f, FMath::Cos(B.Age * 2.3f + B.Phase) * 0.7f, 0.f);
			B.P += (B.V + Flutter) * Dt * 100.f;
			B.R.Pitch += B.Spin * Dt; B.R.Roll += B.Spin * 0.7f * Dt;
			const float G = FRobotGround::Z(B.P.X, B.P.Y) + 1.5f;
			if (B.P.Z < G) { B.P.Z = G; B.bLanded = true; B.R.Pitch = FMath::FRandRange(-6.f, 6.f); B.R.Roll = FMath::FRandRange(-6.f, 6.f); }
		}
		const float Fade = FMath::Clamp((B.Life - B.Age) / 1.2f, 0.f, 1.f);
		if (Fade > 0.f) bAnyAlive = true;
		LeafIsm->UpdateInstanceTransform(B.Index, FTransform(B.R, B.P, FVector(0.07f, 0.045f, 0.004f) * FMath::Max(Fade, 0.001f)), true, false, true);
	}
	if (!bAnyAlive) { LeafIsm->ClearInstances(); LeafBits.Reset(); }
	LeafIsm->MarkRenderStateDirty();
}

// ------------------------------------------------------------------ grass, flowers, reeds, stones

void ARobotVillageScenery::Scatter(TFunctionRef<bool(const FVector2D&)> Keep)
{
	UMaterialInterface* Grass = LeafMat(6);
	UMaterialInterface* Reed = LeafMat(7);
	UStaticMesh* Card = FRobotShapes::Plane();
	UStaticMesh* Ball = FRobotShapes::Sphere();
	UMaterialInterface* Stone = FRobotArt::Surface(this, FRobotSurface(SHex(TEXT("#8d8a82")), 0.f, 0.85f).Base(TEXT("VDirt"), 1.f).Detail(TEXT("Grain"), 2.f, 0.6f));
	static const TCHAR* Petals[] = { TEXT("#f2f0e6"), TEXT("#f0c93a"), TEXT("#9b7ad0"), TEXT("#e2574a") };
	UMaterialInterface* Flower[4];
	for (int32 i = 0; i < 4; ++i) Flower[i] = FRobotArt::Surface(this, FRobotSurface(SHex(Petals[i]), 0.f, 0.6f));
	FRandomStream Rng(4242);
	const float Lim = 132.f, Sp = 1.7f;
	auto GrassCard = [&](FName Key, UMaterialInterface* M, const FVector& At, float Yaw, float W, float Ht, float Cull)
	{
		Add(Key, Card, M, FTransform(FRotator(0.f, Yaw, 90.f), At, FVector(W, Ht, 1.f)), false, false, Cull);
	};
	if (Grass)
	{
		// the HISM batches build their culling trees once, when the instances are in
		Ism(TEXT("g_grass"), Card, Grass, false, false, 55.f, true);
		Ism(TEXT("g_reed"), Card, Reed, false, false, 80.f, true);
	}
	for (float Z = -Lim; Z <= Lim; Z += Sp)
		for (float X = -Lim; X <= Lim; X += Sp)
		{
			const FVector2D P(X + Rng.FRandRange(-0.7f, 0.7f) * Sp, Z + Rng.FRandRange(-0.7f, 0.7f) * Sp);
			const float Rr = P.Size();
			if (Rr > Radius + 28.f || !Keep(P) || VillageInField(P.X, P.Y)) continue;
			const float Hg = H(P);
			const bool bNearPond = FVector2D::Distance(P, PondC) < 30.f;
			if (bNearPond && Hg < PondLevel + 0.05f) continue;
			const FVector At(P.Y * 100.f, P.X * 100.f, Hg * 100.f);
			const float Roll = Rng.FRand();
			if (Grass)
			{
				const float Yaw = Rng.FRandRange(0.f, 180.f), W = Rng.FRandRange(0.9f, 1.5f), Ht = Rng.FRandRange(0.6f, 1.15f) * (Rr > Radius ? 1.3f : 1.f);
				GrassCard(TEXT("g_grass"), Grass, At, Yaw, W, Ht, 55.f);
				GrassCard(TEXT("g_grass"), Grass, At, Yaw + 90.f + Rng.FRandRange(-20.f, 20.f), W * 0.9f, Ht * 0.9f, 55.f);
			}
			if (Roll < 0.035f)
			{
				// a few flower heads on the clump
				const int32 Fi = Rng.RandRange(0, 3);
				for (int32 k = 0; k < 4; ++k)
					Box(FName(*FString::Printf(TEXT("g_flower%d"), Fi)), Ball, Flower[Fi], At + FVector(Rng.FRandRange(-35.f, 35.f), Rng.FRandRange(-35.f, 35.f), Rng.FRandRange(22.f, 40.f)), FRotator::ZeroRotator, FVector(0.07f, 0.07f, 0.04f), false, false, 35.f);
			}
			else if (Roll < 0.055f)
			{
				const float S = Rng.FRandRange(0.25f, 0.8f);
				Box(TEXT("g_stone"), Ball, Stone, At + FVector(0, 0, -S * 15.f), FRotator(Rng.FRandRange(-15.f, 15.f), Rng.FRandRange(0.f, 360.f), 0.f), FVector(S * Rng.FRandRange(1.f, 1.6f), S, S * Rng.FRandRange(0.45f, 0.7f)), false, true, 120.f);
			}
		}
	// reeds round the pond's edge and down the brook
	if (Reed)
		for (float Z = PondC.Y - 32.f; Z <= PondC.Y + 32.f; Z += 0.9f)
			for (float X = PondC.X - 32.f; X <= PondC.X + 50.f; X += 0.9f)
			{
				const FVector2D P(X + Rng.FRandRange(-0.4f, 0.4f), Z + Rng.FRandRange(-0.4f, 0.4f));
				const float Hg = H(P);
				const bool bShore = FVector2D::Distance(P, PondC) < 30.f && Hg > PondLevel - 0.35f && Hg < PondLevel + 0.4f;
				const float Bz = 56.f + FMath::Clamp((P.X - 96.f) / 30.f, 0.f, 1.f) * 16.f;
				const bool bBrook = P.X > 95.f && FMath::Abs(P.Y - Bz) < 1.8f;
				if ((!bShore && !bBrook) || Rng.FRand() < 0.35f) continue;
				const FVector At(P.Y * 100.f, P.X * 100.f, Hg * 100.f);
				const float Yaw = Rng.FRandRange(0.f, 180.f);
				for (int32 k = 0; k < 3; ++k) GrassCard(TEXT("g_reed"), Reed, At, Yaw + k * 60.f, Rng.FRandRange(0.7f, 1.1f), Rng.FRandRange(2.f, 3.2f), 80.f);
			}
}

// ------------------------------------------------------------------ tick

void ARobotVillageScenery::Tick(float Dt)
{
	Super::Tick(Dt);
	StepFire(Dt);
	StepTrees(Dt);
	StepLeaves(Dt);
	StepSnowBits(Dt);
	// decorations follow the pieces they hang on (window trim on its wall panel, an aerial on its roof)
	FollowT -= Dt;
	if (FollowT <= 0.f && Follows.Num())
	{
		FollowT = 0.2f;
		TSet<UInstancedStaticMeshComponent*> Touched;
		for (FFollow& F : Follows)
		{
			const UStaticMeshComponent* O = F.Owner.Get();
			const bool bShow = O && O->IsVisible();
			if (bShow == !F.bHidden) continue;
			UInstancedStaticMeshComponent* C = F.Ism.Get();
			if (!C) continue;
			F.bHidden = !bShow;
			FTransform X = F.Rest;
			if (F.bHidden) X.SetScale3D(FVector(0.001f));
			C->UpdateInstanceTransform(F.Index, X, true, false, true);
			Touched.Add(C);
		}
		for (UInstancedStaticMeshComponent* C : Touched) C->MarkRenderStateDirty();
	}
}
