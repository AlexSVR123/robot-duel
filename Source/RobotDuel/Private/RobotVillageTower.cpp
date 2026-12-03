// A permanent village waterworks landmark. The ground-level masonry is real cover;
// the tank, service platform and ladder give it a readable silhouette from each route.
#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotAutumnArt.h"
#include "RobotVillageBattle.h"
#include "RobotVillageScenery.h"
#include "RobotFx.h"
#include "RobotProjectile.h"
#include "ProceduralMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/CollisionProfile.h"

namespace
{
struct FTowerMesh
{
	TArray<FVector> V, N;
	TArray<int32> T;
	TArray<FVector2D> UV;
	TArray<FLinearColor> Color;
	TArray<FProcMeshTangent> Tangent;
	void Lathe(const TArray<FVector2D>& Profile, int32 Sides = 64, int32 GapSides = 0)
	{
		for (int32 P = 0; P + 1 < Profile.Num(); ++P)
		{
			const float Dr = Profile[P + 1].X - Profile[P].X, Dz = Profile[P + 1].Y - Profile[P].Y;
			for (int32 I = 0; I < Sides; ++I)
			{
				if (I < GapSides || I >= Sides - GapSides) continue;
				const int32 First = V.Num();
				const bool Horizontal = FMath::Abs(Dz) < UE_SMALL_NUMBER;
				for (int32 K = 0; K < 4; ++K)
				{
					const bool High = K >= 2, Next = K == 1 || K == 2;
					const auto& Q = Profile[P + (High ? 1 : 0)];
					const float A = 2.f * PI * (I + (Next ? 1 : 0)) / Sides;
					const float C = FMath::Cos(A), S = FMath::Sin(A);
					V.Add(FVector(Q.X * C, Q.X * S, Q.Y) * RD_M);
					N.Add(FVector(Dz * C, Dz * S, -Dr).GetSafeNormal());
					UV.Add(Horizontal ? FVector2D(Q.X * C, Q.X * S) : FVector2D(A * FMath::Max(Q.X, .1f), Q.Y));
					Color.Add(FLinearColor::White); Tangent.Add(Horizontal ? FProcMeshTangent(1.f, 0.f, 0.f) : FProcMeshTangent(-S, C, 0.f));
				}
				// Unreal fronts are clockwise: outward shading normals oppose the geometric cross product.
				if (Profile[P].X > UE_SMALL_NUMBER) T.Append({First, First + 2, First + 1});
				if (Profile[P + 1].X > UE_SMALL_NUMBER) T.Append({First, First + 3, First + 2});
			}
		}
	}
	/** The two exposed cut edges of the service deck's ladder hatch. Coordinates and UVs are metres. */
	void DeckEdge(float Angle, float Inner, float Outer, float Bottom, float Top, const FVector& Normal)
	{
		const FVector Radial(FMath::Cos(Angle), FMath::Sin(Angle), 0.f);
		const int32 First = V.Num();
		for (const FVector2D& Q : { FVector2D(Inner, Bottom), FVector2D(Outer, Bottom), FVector2D(Outer, Top), FVector2D(Inner, Top) })
		{
			V.Add((Radial * Q.X + FVector::UpVector * Q.Y) * RD_M); N.Add(Normal); UV.Add(Q);
			Color.Add(FLinearColor::White); Tangent.Add(FProcMeshTangent(Radial, false));
		}
		if (FVector::DotProduct(FVector::CrossProduct(V[First + 1] - V[First], V[First + 2] - V[First]), Normal) > 0.f)
			T.Append({ First, First + 2, First + 1, First, First + 3, First + 2 });
		else T.Append({ First, First + 1, First + 2, First, First + 2, First + 3 });
	}
};
}

void ARobotArena::BuildVillageTower()
{
	using namespace RobotAlesino::Battle;
	if (!Enabled()) return;
	const FVector2D P = ToUE(TowerCenter().X, TowerCenter().Y);
	const float Ground = FRobotGround::Z(P.X, P.Y);
	const FVector Origin(P.X, P.Y, Ground);
	auto Material = [&](const TCHAR* Name, const FLinearColor& Fallback, float Metal)
	{
		if (auto* M = FRobotAutumnArt::Mat(Name)) return M;
		return Mat(FName(Name), FRobotSurface(Fallback, Metal, .85f).Detail(TEXT("Grain"), 3.f, .4f));
	};
	auto* Brick = Material(TEXT("MI_AL_TowerBrick"), FLinearColor(.33f, .22f, .16f), 0.f);
	auto* Plaster = Material(TEXT("MI_AL_TowerPlaster"), FLinearColor(.45f, .43f, .36f), 0.f);
	auto* Tank = Material(TEXT("MI_AL_TowerTank"), FLinearColor(.16f, .29f, .28f), .45f);
	auto* Iron = Material(TEXT("MI_AL_TowerIron"), FLinearColor(.16f, .15f, .13f), .6f);
	auto Add = [&](const TCHAR* Name, const FTowerMesh& Mesh, UMaterialInterface* M, const TCHAR* Surface, bool Collision)
	{
		auto* C = NewObject<UProceduralMeshComponent>(this, FName(Name)); AddInstanceComponent(C); C->SetupAttachment(RootComponent);
		C->SetMobility(EComponentMobility::Movable); C->bUseComplexAsSimpleCollision = true; C->bUseAsyncCooking = false;
		C->CreateMeshSection_LinearColor(0, Mesh.V, Mesh.T, Mesh.N, Mesh.UV, Mesh.Color, Mesh.Tangent, Collision);
		C->SetMaterial(0, M); C->SetCollisionProfileName(Collision ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
		C->SetCollisionObjectType(ECC_WorldStatic); C->ComponentTags.Add(TEXT("VillageWaterTower"));
		if (Collision) C->ComponentTags.Add(TEXT("VillageWaterTowerStructure"));
		FRobotFx::TagSurface(C, Surface); C->RegisterComponent(); C->SetWorldLocation(Origin);
		FRobotAutumnArt::Weathering(C, Ground, Ground + 1250.f, .41f);
		return C;
	};
	FTowerMesh Foundation;
	Foundation.Lathe({{0.f, -.3f}, {TowerRadius, -.3f}, {TowerRadius, .36f}, {3.58f, .55f}, {0.f, .55f}});
	Add(TEXT("VillageTowerFoot"), Foundation, Plaster, TEXT("concrete foundation"), true);
	FTowerMesh Shaft;
	Shaft.Lathe({{0.f, .45f}, {3.56f, .45f}, {3.56f, 1.2f}, {3.4f, 1.38f}, {3.4f, 10.9f}, {3.62f, 11.1f}, {3.62f, 11.45f}, {3.4f, 11.62f}, {3.4f, 12.6f}, {0.f, 12.6f}});
	Add(TEXT("VillageTowerMasonry"), Shaft, Brick, TEXT("brick masonry"), true);
	FTowerMesh Vessel;
	Vessel.Lathe({{0.f, 12.45f}, {3.35f, 12.45f}, {4.55f, 13.7f}, {4.65f, 14.2f}, {4.65f, 18.85f}, {4.5f, 19.12f}, {.12f, 21.25f}, {0.f, 21.25f}});
	Add(TEXT("VillageTowerWaterTank"), Vessel, Tank, TEXT("painted steel tank"), true);
	FTowerMesh Bands;
	for (const float H : {14.18f, 16.5f, 18.82f}) Bands.Lathe({{4.64f, H - .045f}, {4.71f, H - .045f}, {4.71f, H + .045f}, {4.64f, H + .045f}});
	// A full-height human guard stays below the tank cone. A narrow open sector admits the shaft-side ladder.
	constexpr float DeckBottom = 10.95f, DeckTop = 11.07f, GuardLow = 11.6f, GuardTop = 12.15f, LadderTop = 12.1f;
	Bands.Lathe({{3.36f, DeckBottom}, {4.25f, DeckBottom}, {4.25f, DeckTop}, {3.36f, DeckTop}, {3.36f, DeckBottom}}, 64, 1);
	for (float Sign : {-1.f, 1.f})
	{
		const float Angle = Sign * 2.f * PI / 64.f;
		Bands.DeckEdge(Angle, 3.36f, 4.25f, DeckBottom, DeckTop, FVector(FMath::Sin(Angle), -FMath::Cos(Angle), 0.f) * Sign);
	}
	Add(TEXT("VillageTowerBandsAndPlatform"), Bands, Iron, TEXT("iron"), false);
	// A conservative ground footprint feeds the existing navigation/mini-map. Its
	// visible curved surface supplies the shot and body collision, with no invisible box.
	FArenaBlock Foot; Foot.C = P; Foot.Half = FVector2D(TowerRadius, TowerRadius) * RD_M;
	Blocks.Add(Foot); Footprints.Add(Foot); Pillars.Add(P);

	auto Tube = [&](const FVector& A, const FVector& B, float Diameter, FName Batch)
	{
		const FVector D = B - A;
		Inst(Batch, FRobotShapes::Cylinder(), Iron, Origin + (A + B) * (RD_M * .5f), FRotationMatrix::MakeFromZ(D).Rotator(), FVector(Diameter, Diameter, D.Size()), false, true);
	};
	auto Ring = [&](float Radius, float Height)
	{
		for (int32 I = 0; I < 48; ++I)
		{
			if (I == 0 || I == 47) continue; // open handrail above the ladder hatch
			const float A = 2.f * PI * I / 48, B = 2.f * PI * (I + 1) / 48;
			Tube(FVector(Radius * FMath::Cos(A), Radius * FMath::Sin(A), Height), FVector(Radius * FMath::Cos(B), Radius * FMath::Sin(B), Height), .045f, TEXT("VillageTowerRails"));
		}
	};
	Ring(4.1f, GuardLow); Ring(4.1f, GuardTop);
	for (int32 I = 0; I < 16; ++I)
	{
		if (I == 0) continue;
		const float A = 2.f * PI * I / 16;
		Tube(FVector(4.1f * FMath::Cos(A), 4.1f * FMath::Sin(A), DeckTop), FVector(4.1f * FMath::Cos(A), 4.1f * FMath::Sin(A), GuardTop), .055f, TEXT("VillageTowerRails"));
	}
	for (float Sign : {-1.f, 1.f})
	{
		const float A = Sign * 2.f * PI / 48.f;
		Tube(FVector(4.1f * FMath::Cos(A), 4.1f * FMath::Sin(A), DeckTop), FVector(4.1f * FMath::Cos(A), 4.1f * FMath::Sin(A), GuardTop), .055f, TEXT("VillageTowerRails"));
	}
	// Maintenance access is detailed but not a climbable sniper route.
	for (float Side : {-1.f, 1.f}) Tube(FVector(3.75f, Side * .27f, .55f), FVector(3.75f, Side * .27f, LadderTop), .055f, TEXT("VillageTowerLadder"));
	for (float H = .7f; H < DeckTop - .04f; H += .32f) Tube(FVector(3.75f, -.31f, H), FVector(3.75f, .31f, H), .035f, TEXT("VillageTowerLadder"));
	for (float H = 3.2f; H < DeckTop - .4f; H += 1.6f)
		for (int32 I = 0; I < 12; ++I)
		{
			const float A = -PI * .5f + PI * I / 12, B = -PI * .5f + PI * (I + 1) / 12;
			Tube(FVector(3.75f + .48f * FMath::Cos(A), .48f * FMath::Sin(A), H), FVector(3.75f + .48f * FMath::Cos(B), .48f * FMath::Sin(B), H), .03f, TEXT("VillageTowerLadder"));
		}
	Tube(FVector(-3.65f, 0.f, .2f), FVector(-3.65f, 0.f, 13.3f), .18f, TEXT("VillageTowerPipe"));
	Tube(FVector(-3.65f, 0.f, 13.3f), FVector(-4.5f, 0.f, 14.f), .18f, TEXT("VillageTowerPipe"));
	Tube(FVector(0.f, 0.f, 21.2f), FVector(0.f, 0.f, 22.05f), .12f, TEXT("VillageTowerPipe"));
	for (float H : {1.1f, 4.6f, 8.1f, 11.6f})
		Piece(FRobotShapes::Cube(), nullptr, Origin + FVector(-3.55f, 0.f, H) * RD_M, FRotator::ZeroRotator, FVector(.12f, .48f, .07f), Iron, false);
	// A closed utility door and a restrained service number, rather than a blank cylinder.
	const FVector Door = Origin + FVector(0.f, -3.43f, 1.5f) * RD_M;
	auto* DoorMesh = Piece(FRobotShapes::Cube(), nullptr, Door, FRotator::ZeroRotator, FVector(1.1f, .08f, 2.3f), Iron, false);
	FRobotAutumnArt::Weathering(DoorMesh, Ground, Ground + 1250.f, .41f);
	auto* Number = NewObject<UTextRenderComponent>(this); AddInstanceComponent(Number); Number->SetupAttachment(RootComponent);
	Number->SetText(FText::FromString(TEXT("12"))); Number->SetWorldSize(105.f); Number->SetHorizontalAlignment(EHTA_Center);
	Number->SetTextRenderColor(FColor(197, 188, 153)); Number->RegisterComponent();
	Number->SetWorldLocationAndRotation(Origin + FVector(0.f, -3.45f, 5.3f) * RD_M, FRotator(0.f, -90.f, 0.f));
}
