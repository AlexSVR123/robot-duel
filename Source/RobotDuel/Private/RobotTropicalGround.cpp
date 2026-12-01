// Coral Cove ground: the beach / dune / jungle height field (one grid for collision, robot heights and the AI),
// painted with the layered beach material by vertex colour; the sea sheet over it; and the palms, which join
// the village's living trees (shots and blasts make them sway, fronds tear off, fire spreads and burns them).
#include "RobotVillageScenery.h"
#include "RobotTropicalLayout.h"
#include "RobotTropicalArt.h"
#include "RobotTropicalWeather.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "RobotProjectile.h"
#include "ProceduralMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Async/ParallelFor.h"

namespace
{
	/** vertex colour: R wet sand, G grass, B rock, A jungle floor (M_TC_Terrain) */
	FLinearColor Paint(float X, float Z, float H, float Slope)
	{
		using namespace RobotTropical;
		const float D = Inland(X, Z);
		const float N = .5f + .5f * FMath::Sin(X * .23f + FMath::Sin(Z * .17f) * 2.f) * FMath::Cos(Z * .19f - X * .07f);
		const float Wet = FMath::Max(1.f - Smooth(1.5f, 7.f + 2.f * N, D),1.f-Smooth(.05f,1.f,H));
		// beach grass only in patches on the back dunes; the hut square and the beach stay sand
		const float Patch = Smooth(.5f, .72f, N) * Smooth(28.f, 50.f, D);
		const float Path=1.f-Smooth(3.8f,7.5f,LaneDistance(X,Z));
		const float Grass = FMath::Max(Patch*.8f,Smooth(-26.f,-66.f,X)*.9f)*Smooth(.6f,.3f,Slope)*(1.f-Path*.92f);
		// the jungle shelf, and the forested hills all round outside the play area
		const float R = FMath::Sqrt(X * X + Z * Z);
		const float Jungle = FMath::Max(Smooth(-36.f, -52.f, X - N * 8.f), Smooth(158.f, 185.f, R + N * 12.f)) * Smooth(-2.f, 8.f, D)*(1.f-Path*.92f)*.65f;
		const float Rock = Smooth(.32f, .55f, Slope) * Smooth(0.f, 3.f, D);
		const float S = FMath::Max(1.f, Wet + Grass + Jungle + Rock);
		return FLinearColor(Wet / S, Grass / S, Rock / S, Jungle / S);
	}
}

void ARobotVillageScenery::BuildTropicalTerrain(const FMapDef& Map)
{
	// 2 m grid over the play area, coarser out to the horizon (the sea and the far jungle hills)
	TArray<float> Axis;
	for (float P = -184.f; P <= 184.f; P += 2.f) Axis.Add(P);
	float P = 184.f, Step = 2.f;
	while (P < 1400.f) { Step *= 1.13f; P += Step; Axis.Add(P); Axis.Insert(-P, 0); }
	AX.Reset(); AY.Reset();
	for (float V : Axis) { AX.Add(V * 100.f); AY.Add(V * 100.f); }
	NX = AX.Num(); NY = AY.Num();
	HGrid.SetNum(NX * NY);
	// AX runs along world X (map z), AY along world Y (map x)
	ParallelFor(NY, [&](int32 J) { for (int32 I = 0; I < NX; ++I) HGrid[J * NX + I] = 100.f * RobotTropical::Height(AY[J] * .01f, AX[I] * .01f); });
	UMaterialInterface* M = FRobotTropicalArt::Material(TEXT("M_TC_Terrain"));
	if (!M) M = FRobotArt::Surface(this, FRobotSurface(FLinearColor(.78f, .68f, .5f), 0.f, .85f));
	for (int32 J0 = 0; J0 < NY - 1; J0 += 48)
		for (int32 I0 = 0; I0 < NX - 1; I0 += 48)
		{
			const int32 J1 = FMath::Min(J0 + 48, NY - 1), I1 = FMath::Min(I0 + 48, NX - 1), W = I1 - I0 + 1;
			TArray<FVector> V, N; TArray<int32> T; TArray<FVector2D> UV; TArray<FLinearColor> C; TArray<FProcMeshTangent> Tan;
			for (int32 J = J0; J <= J1; ++J)
				for (int32 I = I0; I <= I1; ++I)
				{
					const FVector Nm = Normal(AX[I], AY[J]);
					V.Add({ AX[I], AY[J], Hat(I, J) }); N.Add(Nm); UV.Add({ AX[I] * .01f, AY[J] * .01f });
					C.Add(Paint(AY[J] * .01f, AX[I] * .01f, Hat(I, J) * .01f, 1.f - Nm.Z));
					Tan.Add(FProcMeshTangent(1, 0, 0));
				}
			for (int32 J = 0; J < J1 - J0; ++J) for (int32 I = 0; I < I1 - I0; ++I) { const int32 A = J * W + I; T.Append({ A, A + W + 1, A + 1, A, A + W, A + W + 1 }); }
			const float Ex = FMath::Max(0.f, FMath::Max(AX[I0], -AX[I1])), Ey = FMath::Max(0.f, FMath::Max(AY[J0], -AY[J1]));
			const bool Collide = Ex * Ex + Ey * Ey < FMath::Square((Map.Radius + 40.f) * 100.f);
			auto* Mesh = NewObject<UProceduralMeshComponent>(this);
			Mesh->SetupAttachment(RootComponent); Mesh->SetMobility(EComponentMobility::Static); Mesh->bUseAsyncCooking = false;
			Mesh->SetCollisionProfileName(Collide ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
			Mesh->SetCanEverAffectNavigation(false);
			Mesh->CreateMeshSection_LinearColor(0, V, T, N, UV, C, Tan, Collide);
			Mesh->SetMaterial(0, M);
			Mesh->ComponentTags.Add(TEXT("Ground"));
			FRobotFx::TagSurface(Mesh, TEXT("sand dirt terrain"));
			Mesh->RegisterComponent();
			Chunks.Add(Mesh);
		}
}

UMaterialInstanceDynamic* ARobotVillageScenery::SeaSheet()
{
	using namespace RobotTropical;
	UMaterialInterface* Base = FRobotTropicalArt::Material(TEXT("M_TC_Sea"));
	UMaterialInstanceDynamic* MID = Base ? UMaterialInstanceDynamic::Create(Base, this) : nullptr;
	UMaterialInterface* M = MID ? static_cast<UMaterialInterface*>(MID) : FRobotArt::Surface(this, FRobotSurface(FLinearColor(.05f, .35f, .42f), 0.f, .05f));
	// fine near the shore and in the lagoon (the waves are vertex offsets), coarse out to the horizon
	TArray<float> Ax;
	for (float Q = -200.f; Q <= 200.f; Q += 2.5f) Ax.Add(Q);
	float Q = 200.f, St = 2.5f;
	while (Q < 3000.f) { St *= 1.12f; Q += St; Ax.Add(Q); Ax.Insert(-Q, 0); }
	const int32 N = Ax.Num();
	for (int32 J0 = 0; J0 < N - 1; J0 += 64)
		for (int32 I0 = 0; I0 < N - 1; I0 += 64)
		{
			const int32 J1 = FMath::Min(J0 + 64, N - 1), I1 = FMath::Min(I0 + 64, N - 1), W = I1 - I0 + 1;
			TArray<FVector> V, Nm; TArray<int32> T; TArray<FVector2D> UV; TArray<FLinearColor> C; TArray<FProcMeshTangent> Tan; TArray<uint8> Dry;
			for (int32 J = J0; J <= J1; ++J)
				for (int32 I = I0; I <= I1; ++I)
				{
					// map x along world Y (J), map z along world X (I)
					const float X = Ax[J], Z = Ax[I];
					const float G = Height(X, Z), Depth = SeaLevel - G;
					V.Add(At(X, Z, SeaLevel)); Nm.Add(FVector::UpVector); UV.Add({ Z * .1f, X * .1f });
					C.Add(FLinearColor(FMath::Clamp(Depth / 8.f, 0.f, 1.f), 1.f - FMath::Clamp(Depth / .6f, 0.f, 1.f), 0.f, 1.f));
					Tan.Add(FProcMeshTangent(1, 0, 0));
					Dry.Add(Depth < -.8f ? 1 : 0);
				}
			for (int32 J = 0; J < J1 - J0; ++J)
				for (int32 I = 0; I < I1 - I0; ++I)
				{
					const int32 A = J * W + I;
					// skip quads lying wholly under dry land
					if (Dry[A] && Dry[A + 1] && Dry[A + W] && Dry[A + W + 1]) continue;
					// same winding as the terrain chunks: front faces up
				T.Append({ A, A + W + 1, A + 1, A, A + W, A + W + 1 });
				}
			if (!T.Num()) continue;
			// two unused vertices give the flat sheet's bounds some height (the waves rise and fall ~0.6 m)
			// TArray::Add cannot take a reference into the same array: growth can invalidate it.
			const FVector BoundsOrigin=V[0]; const FVector2D BoundsUV=UV[0];
			const FLinearColor BoundsColor=C[0]; const FProcMeshTangent BoundsTangent=Tan[0];
			for (float Dz : { -150.f, 150.f }) { V.Add(BoundsOrigin + FVector(0, 0, Dz)); Nm.Add(FVector::UpVector); UV.Add(BoundsUV); C.Add(BoundsColor); Tan.Add(BoundsTangent); }
			auto* Mesh = NewObject<UProceduralMeshComponent>(this);
			Mesh->SetupAttachment(RootComponent); Mesh->SetMobility(EComponentMobility::Static); Mesh->bUseAsyncCooking = false;
			Mesh->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
			Mesh->SetCanEverAffectNavigation(false);
			Mesh->CreateMeshSection_LinearColor(0, V, T, Nm, UV, C, Tan, false);
			Mesh->SetMaterial(0, M);
			Mesh->SetCastShadow(false);
			// the waves move the surface up to ~0.6 m: keep the bounds generous so nothing is culled early
			Mesh->SetBoundsScale(1.2f);
			FRobotFx::TagSurface(Mesh, TEXT("water"));
			Mesh->ComponentTags.Add(TEXT("Water"));
			Mesh->RegisterComponent();
			Drapes.Add(Mesh);
		}
	return MID;
}

void ARobotVillageScenery::Palm(const FVector2D& P, float Sc, float LeanYaw, bool bSolid)
{
	UStaticMesh* TrunkMesh = FRobotTropicalArt::PalmTrunk();
	UStaticMesh* FrondMesh = FRobotTropicalArt::PalmFrond();
	if (!TrunkMesh || !FrondMesh) { Tree(P, 0, Sc, bSolid); return; }
	UMaterialInterface* Bark = FRobotTropicalArt::Material(TEXT("MI_TC_PalmBark"));
	UMaterialInterface* CharM = FRobotTropicalArt::Material(TEXT("MI_TC_PalmChar"));
	UMaterialInterface* Leaf = FRobotTropicalArt::Material(TEXT("M_TC_Frond"));
	if (!Bark) Bark = Surf(TEXT("palmbark"), FRobotSurface(FLinearColor(.42f, .36f, .3f), 0.f, .9f));
	if (!CharM) CharM = Surf(TEXT("char"), FRobotSurface(FLinearColor(.02f, .018f, .015f), 0.f, .97f));
	if (!Leaf) Leaf = Surf(TEXT("palmleaf"), FRobotSurface(FLinearColor(.16f, .34f, .08f), 0.f, .6f));
	FRandomStream Rng(int32(P.X * 197.f) ^ int32(P.Y * 733.f) ^ 0x5a17);
	const FVector Base(P.Y * 100.f, P.X * 100.f, H(P) * 100.f - 15.f);
	const int32 G = TreeGroup(P);
	auto K = [&](const TCHAR* Part) { return FName(*FString::Printf(TEXT("tpalm%s_%d"), Part, G)); };

	// the trunk mesh: 900 cm tall, leaning 120 cm toward its local +X (see Tools/Tropical/make_palm.py)
	const FBox B = TrunkMesh->GetBoundingBox();
	const float MeshH = FMath::Max(100.f, B.Max.Z - B.Min.Z);
	const float Height = 900.f * Sc;
	const float S = Height / MeshH;
	const FRotator Yaw(0.f, LeanYaw, 0.f);
	const FVector Top = Base + Yaw.RotateVector(FVector(120.f * S, 0.f, MeshH * S));

	FTree T;
	T.Base = Base; T.Look = 5;
	T.Height = Height;
	T.Freq = .45f / FMath::Sqrt(Sc) * Rng.FRandRange(.9f, 1.1f);
	T.Mass = Sc;
	T.Pivot = Base + FVector(0, 0, 20.f);
	T.Crown = Top;
	T.CrownR = 420.f * Sc;
	auto Part = [&](FName Key, UStaticMesh* Mesh, UMaterialInterface* Mt, const FTransform& X, int32 Cluster, bool bShadow, bool bCollide, uint8 Kind)
	{
		FTransform Shown = X;
		if (Kind == 3) Shown.SetScale3D(FVector(.001f));
		const int32 I = Add(Key, Mesh, Mt, Shown, bCollide, bShadow);
		if (I == INDEX_NONE) return;
		if (TObjectPtr<UInstancedStaticMeshComponent>* C = Isms.Find(Key))
		{
			FPart Pt; Pt.Ism = C->Get(); Pt.Index = I; Pt.Rest = X; Pt.Cluster = Cluster; Pt.Kind = Kind;
			T.Parts.Add(Pt);
		}
	};
	const FTransform TrunkX(Yaw, Base, FVector(S));
	Part(K(bSolid ? TEXT("trunkC") : TEXT("trunk")), TrunkMesh, Bark, TrunkX, -1, true, bSolid, 0);
	Part(K(TEXT("char")), TrunkMesh, CharM, FTransform(Yaw, Base, FVector(S * 1.03f, S * 1.03f, S)), -1, true, false, 3);

	// the crown: 11-15 fronds in two whorls, the old lower ones hang, the young upper ones reach up
	const int32 NF = Rng.RandRange(11, 15);
	const FBox FB = FrondMesh->GetBoundingBox();
	const float FrondL = FMath::Max(100.f, FB.Max.X - FB.Min.X);
	for (int32 F = 0; F < NF; ++F)
	{
		const bool bUpper = F >= NF * 0.55f;
		const float Ay = F * 137.5f + Rng.FRandRange(-12.f, 12.f);
		const float Pitch = bUpper ? Rng.FRandRange(18.f, 42.f) : Rng.FRandRange(-22.f, 8.f);
		const float Len = Sc * Rng.FRandRange(.82f, 1.08f) * (bUpper ? .85f : 1.f) * 460.f / FrondL;
		const FRotator R(Pitch, Ay, Rng.FRandRange(-14.f, 14.f));
		const FVector Root = Top + FVector(0, 0, bUpper ? 25.f * Sc : -10.f * Sc);
		FCluster Cl; Cl.Rest = Root + R.RotateVector(FVector(230.f * Sc, 0, 0)); Cl.Radius = 230.f * Sc;
		const int32 Ci = T.Clusters.Add(Cl);
		Part(K(TEXT("frond")), FrondMesh, Leaf, FTransform(R, Root, FVector(Len, Len * Rng.FRandRange(.9f, 1.1f), Len)), Ci, true, false, 1);
	}
	// coconuts tucked under the crown (they burn with the fronds)
	UMaterialInterface* Nut = Surf(TEXT("coconut"), FRobotSurface(FLinearColor(.24f, .17f, .07f), 0.f, .7f).Detail(TEXT("Grain"), 6.f, .4f));
	const int32 Nuts = Rng.RandRange(0, 5);
	for (int32 I = 0; I < Nuts && T.Clusters.Num(); ++I)
	{
		const float A = Rng.FRandRange(0.f, 2.f * PI);
		Part(K(TEXT("nut")), FRobotShapes::Sphere(), Nut, FTransform(FRotator::ZeroRotator, Top + FVector(FMath::Cos(A) * 28.f, FMath::Sin(A) * 28.f, -40.f) * Sc, FVector(.26f * Sc)), 0, true, false, 1);
	}
	const int32 Ti = Trees.Add(MoveTemp(T));
	TreeCells.FindOrAdd(FIntPoint(FMath::FloorToInt(Base.X / 2000.f), FMath::FloorToInt(Base.Y / 2000.f))).Add(Ti);
}
