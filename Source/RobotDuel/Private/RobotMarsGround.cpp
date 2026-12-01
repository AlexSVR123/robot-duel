// MARS 2230 ground: one height grid for collision, robot heights and the AI (RobotMarsLayout.h), painted with
// the layered regolith material by vertex colour: compacted ground on the travel corridors, loose dust drifts
// in the lee of cover, stony gravel on the west shelf, bare banded rock on slopes and the crater wall, and
// worked concrete pads at the loading pad, the bases, the module plateau and the ore terrace.
#include "RobotVillageScenery.h"
#include "RobotMarsLayout.h"
#include "RobotMarsArt.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "ProceduralMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Async/ParallelFor.h"

namespace
{
	FLinearColor MarsPaint(float X, float Z, float Slope)
	{
		using namespace RobotMars;
		const float Az = FMath::Abs(Z), R = FMath::Sqrt(X * X + Z * Z);
		const float N = .5f + .5f * FMath::Sin(X * .19f + FMath::Sin(Az * .13f) * 2.f) * FMath::Cos(Az * .16f - X * .06f);
		const float N2 = .5f + .5f * FMath::Sin(X * .051f + 1.7f) * FMath::Sin(Az * .043f + .4f);
		const float Lane = LaneDistance(X, Z);
		const float Worn = 1.f - Smooth(4.f, 11.f, Lane);
		// worked pads (concrete)
		float Pad = 1.f - Smooth(PadR + 3.f, PadR + 7.f, FVector2D::Distance({ X, Z }, { 0.f, 0.f }));
		Pad = FMath::Max(Pad, 1.f - Smooth(16.f, 21.f, FVector2D::Distance({ X, Az }, { 0.f, Spawn })));
		Pad = FMath::Max(Pad, (1.f - Smooth(12.f, 16.f, FVector2D::Distance({ X, Z }, { ModuleX, 0.f }))) * .85f);
		Pad = FMath::Max(Pad, (1.f - Smooth(11.f, 15.f, FVector2D::Distance({ X, Az }, { 201.f, 90.f }))) * .8f);
		Pad = FMath::Max(Pad, (1.f - Smooth(9.f, 13.f, FVector2D::Distance({ X, Z }, { PumpX - 22.f, 0.f }))) * .9f);
		Pad *= .75f + .25f * N;
		// loose dust: drifts away from the corridors, thicker in the yard corners and the crater foot
		const float Loose = Smooth(.45f, .8f, N * .6f + N2 * .6f) * Smooth(5.f, 16.f, Lane) * .85f + Smooth(270.f, 300.f, R) * .4f;
		// stony gravel on the west shelf and round the knolls
		const float Grav = FMath::Max(Smooth(-70.f, -120.f, X) * (.45f + .4f * N), Smooth(.18f, .32f, Slope) * .6f) * (1.f - Worn * .5f);
		const float Rock = Smooth(.3f, .52f, Slope) + Smooth(318.f, 360.f, R) * .7f;
		const float Sum = FMath::Max(1.f, Loose + Grav + Rock + Pad);
		return FLinearColor(Loose * (1.f - Pad) / Sum, Grav * (1.f - Pad) / Sum, FMath::Min(1.f, Rock) / Sum, Pad / Sum);
	}
}

void ARobotVillageScenery::BuildMarsTerrain(const FMapDef& Map)
{
	// 2 m grid over the play area, coarser out across the crater wall to the far plains
	TArray<float> Axis;
	const float Fine = Map.Radius + 26.f;
	for (float P = -Fine; P <= Fine; P += 2.f) Axis.Add(P);
	float P = Fine, Step = 2.f;
	while (P < 2400.f) { Step *= 1.12f; P += Step; Axis.Add(P); Axis.Insert(-P, 0); }
	AX.Reset(); AY.Reset();
	for (float V : Axis) { AX.Add(V * 100.f); AY.Add(V * 100.f); }
	NX = AX.Num(); NY = AY.Num();
	HGrid.SetNum(NX * NY);
	// AX runs along world X (map z), AY along world Y (map x)
	ParallelFor(NY, [&](int32 J) { for (int32 I = 0; I < NX; ++I) HGrid[J * NX + I] = 100.f * RobotMars::Height(AY[J] * .01f, AX[I] * .01f); });
	UMaterialInterface* M = FRobotMarsArt::Material(TEXT("M_MR_Terrain"));
	if (!M) M = FRobotArt::Surface(this, FRobotSurface(FLinearColor(.5f, .26f, .14f), 0.f, .9f));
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
					C.Add(MarsPaint(AY[J] * .01f, AX[I] * .01f, 1.f - Nm.Z));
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
