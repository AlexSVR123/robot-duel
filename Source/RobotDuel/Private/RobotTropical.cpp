// Coral Cove: a turquoise lagoon and a palm-lined beach, sand dunes with a fishing hamlet in the middle and a
// jungle hill with an old lookout to the west. Mirror symmetric across z = 0 (see RobotTropicalLayout.h).
// Cover: CC0 rocks and cliffs (Poly Haven), crates and barrels, a plank pier, two wrecked boats, destructible
// bamboo huts with thatch roofs (the village house machinery), and palms that sway, shed fronds and burn.
#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "RobotProjectile.h"
#include "RobotDuelData.h"
#include "RobotVillageScenery.h"
#include "RobotTropicalLayout.h"
#include "RobotTropicalArt.h"
#include "RobotTropicalWeather.h"
#include "ProceduralMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "RobotTropicalGeometry.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	using namespace RobotTropical;
	FVector Ground(float X, float Z, float Up = 0.f) { FVector P = At(X, Z, 0.f); P.Z = FRobotGround::Z(P) + Up * 100.f; return P; }
	/** world yaw (deg) of a direction given in map axes (dx across, dz along) */
	float MapYaw(float Dx, float Dz) { return FMath::RadiansToDegrees(FMath::Atan2(Dx, Dz)); }

	struct FHullMesh
	{
		TArray<FVector> V, N; TArray<int32> T; TArray<FVector2D> UV; TArray<FLinearColor> C; TArray<FProcMeshTangent> Tan;
		void Quad(const FVector& A, const FVector& B, const FVector& D, const FVector& E, const FVector& Out)
		{
			FVector Nm = FVector::CrossProduct(B - A, E - A).GetSafeNormal();
			if (FVector::DotProduct(Nm, Out) < 0.f) Nm = -Nm;
			const int32 K = V.Num();
			for (const FVector& P : { A, B, D, E }) { V.Add(P); N.Add(Nm); UV.Add({ P.X * .01f, P.Z * .01f + P.Y * .004f }); C.Add(FLinearColor::White); Tan.Add(FProcMeshTangent(FVector::CrossProduct(Nm, FVector::UpVector).GetSafeNormal(SMALL_NUMBER, FVector::ForwardVector), false)); }
			const bool bFlip = FVector::DotProduct(FVector::CrossProduct(B - A, D - A), Nm) > 0.f;
			if (bFlip) T.Append({ K, K + 2, K + 1, K, K + 3, K + 2 }); else T.Append({ K, K + 1, K + 2, K, K + 2, K + 3 });
		}
	};
}

FMapDef URobotDuelDataSubsystem::MakeTropicalMap(const FRobotDuelData& Data)
{
	using namespace RobotTropical;
	FMapDef M;
	M.Theme = TEXT("tropical"); M.Radius = Radius; M.SpawnDistance = Spawn; M.WallHeight = 8.f; M.Barrel = Data.WarMap.Barrel;
	M.Shops = { Shop(0), Shop(1) };
	const TCHAR* Names[] = { TEXT("Tidal battery"), TEXT("Relay market"), TEXT("Sun temple") };
	const float Xs[] = { 58.f, HutsX, LookoutX };
	for (int32 I = 0; I < 3; ++I)
	{
		FWarZone Z; Z.Name = Names[I]; Z.CX = Xs[I]; Z.CZ = 0.f; Z.R = I == 1 ? 14.f : 15.f; Z.Rate = I == 1 ? 12.f : 9.f;
		Z.Color = I == 0 ? TEXT("#5fe3e8") : I == 1 ? TEXT("#ffd36a") : TEXT("#8ef07a"); Z.bCapture = true;
		M.Zones.Add(Z);
	}
	for(float S:{-1.f,1.f})
	{
		FWarZone Z;Z.Name=S<0?TEXT("South sluice"):TEXT("North sluice");Z.CX=-29.f;Z.CZ=S*66.f;Z.R=9.f;Z.Rate=4.f;Z.Color=TEXT("#69c9a4");Z.bCapture=true;M.Zones.Add(Z);
	}
	for (float S : { -1.f, 1.f })
	{
		for (const FVector2D& P : { FVector2D(24, 40), FVector2D(52, 64), FVector2D(-30, 50), FVector2D(8, 90), FVector2D(-58, 84) }) { FMapCrate C; C.X = P.X; C.Z = P.Y * S; M.Crates.Add(C); }
		M.Barrels.Add({ 66.f, S * 26.f }); M.Barrels.Add({ -16.f, S * 72.f });
	}
	return M;
}

void ARobotArena::BuildTropical(const FMapDef& Map, bool bWar)
{
	using namespace RobotTropical;
	auto Color = [](const TCHAR* C) { return URobotDuelDataSubsystem::HexColor(C); };
	auto Art = [&](const TCHAR* Name, FName Key, const FRobotSurface& Fallback) { UMaterialInterface* M = FRobotTropicalArt::Material(Name); return M ? M : Mat(Key, Fallback); };
	UMaterialInterface* MRock = Art(TEXT("MI_TC_Rock"), TEXT("tcrock"), FRobotSurface(Color(TEXT("#7d7468")), 0.f, .9f).Detail(TEXT("Grain"), 6.f, .5f));
	UMaterialInterface* MThatch = Art(TEXT("MI_TC_Thatch"), TEXT("tcthatch"), FRobotSurface(Color(TEXT("#a98b55")), 0.f, .95f).Base(TEXT("Ribs"), 8.f));
	UMaterialInterface* MBamboo = Art(TEXT("MI_TC_Bamboo"), TEXT("tcbamboo"), FRobotSurface(Color(TEXT("#b59a62")), 0.f, .7f).Base(TEXT("Ribs"), 6.f));
	UMaterialInterface* MPlank = Art(TEXT("MI_TC_Planks"), TEXT("tcplank"), FRobotSurface(Color(TEXT("#7b6a55")), 0.f, .85f).Base(TEXT("Ribs"), 4.f));
	UMaterialInterface* MDeck = Art(TEXT("MI_TC_Deck"), TEXT("tcdeck"), FRobotSurface(Color(TEXT("#8a7358")), 0.f, .8f).Base(TEXT("Ribs"), 5.f));
	UMaterialInterface* MRope = Art(TEXT("MI_TC_Rope"), TEXT("tcrope"), FRobotSurface(Color(TEXT("#b9a27a")), 0.f, .9f));
	UMaterialInterface* MHull = Art(TEXT("MI_TC_Hull"), TEXT("tchull"), FRobotSurface(Color(TEXT("#4d6670")), 0.f, .8f).Base(TEXT("Ribs"), 3.f));
	UMaterialInterface* MDark = Mat(TEXT("tcdarkwood"), FRobotSurface(Color(TEXT("#2b2118")), 0.f, .9f).Detail(TEXT("Grain"), 5.f, .5f));
	UMaterialInterface* MPaint = Mat(TEXT("tcpaint"), FRobotSurface(Color(TEXT("#c9563c")), 0.f, .7f).Detail(TEXT("Grain"), 4.f, .5f));
	UMaterialInterface* MCyan = Mat(TEXT("tcbeacon"), FRobotSurface(Color(TEXT("#1c3b3c")), .2f, .4f).Glow(Color(TEXT("#5fe3e8")), 1.8f));
	UMaterialInterface* MAmber = Mat(TEXT("tclamp"), FRobotSurface(Color(TEXT("#b47c2c")), .2f, .4f).Glow(Color(TEXT("#ffbf63")), 2.2f));
	UStaticMesh* Cube = FRobotShapes::Cube();
	UStaticMesh* Cyl = FRobotShapes::Cylinder();
	ARobotVillageScenery* Sc = ARobotVillageScenery::Get();
	FRandomStream R(840112);
	int32 Placed = 0, Palms = 0, Huts = 0;

	// ---- a CC0 model placed on the ground: SizeM = its longest horizontal side; Sink = how much of it is buried
	auto Place = [&](UStaticMesh* Mesh, float X, float Z, float SizeM, float Yaw, float Sink, bool bCollide, bool bBlock, float Tilt = 0.f, float Lift = 0.f) -> UStaticMeshComponent*
	{
		if (!Mesh) return nullptr;
		const FBox B = Mesh->GetBoundingBox();
		const FVector E = B.GetExtent();
		// SizeM > 0: the longest horizontal side in metres; SizeM < 0: a scale factor on the model's real size
		const float S = SizeM < 0.f ? -SizeM : SizeM * 50.f / FMath::Max(1.f, FMath::Max(E.X, E.Y));
		const FRotator Rot(Tilt * R.FRandRange(-1.f, 1.f), Yaw, Tilt * R.FRandRange(-1.f, 1.f));
		const FVector Foot = Ground(X, Z, Lift);
		const FVector Off = Rot.RotateVector(FVector(B.GetCenter().X, B.GetCenter().Y, B.Min.Z) * S);
		UStaticMeshComponent* C = Piece(Mesh, nullptr, Foot - Off - FVector(0, 0, E.Z * 2.f * S * Sink), Rot, FVector(S), nullptr, bCollide);
		if (bBlock)
		{
			const float Hm = E.Z * 2.f * S * (1.f - Sink) / 100.f;
			if (Hm > .9f)
			{
				Blocker(Foot + FVector(0, 0, Hm * 40.f), FVector(E.X * 2.f * S * .72f / 100.f, E.Y * 2.f * S * .72f / 100.f, Hm * .8f), Yaw);
				Pillars.Add(FVector2D(Foot));
			}
		}
		if(Sc && Mesh->GetPathName().Contains(TEXT("island_tree")))
		{
			const auto Bounds=C->Bounds;const float H=Bounds.BoxExtent.Z*2;
			Sc->AddFoliageScreen(FVector(Bounds.Origin.X,Bounds.Origin.Y,Bounds.Origin.Z+H*.16f),FVector(Bounds.BoxExtent.X*.8f,Bounds.BoxExtent.Y*.8f,H*.32f),.6f);
		}
		++Placed;
		return C;
	};
	// gameplay pieces come in mirrored pairs (z and -z); the world yaw mirrors to 180 - yaw
	auto Pair = [&](TFunctionRef<void(float S, float YawSign)> Fn) { Fn(1.f, 1.f); Fn(-1.f, -1.f); };

	// ---- the sea and the lagoon
	if (Sc)
		if (UMaterialInstanceDynamic* Water = Sc->SeaSheet())
		{
			FActorSpawnParameters Params; Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			if (auto* Wx = GetWorld()->SpawnActor<ARobotTropicalWeather>(ARobotTropicalWeather::StaticClass(), FTransform::Identity, Params)) { Wx->Water = Water; Spawned.Add(Wx); }
		}
	if (!ARobotTropicalWeather::Find(this))
	{
		FActorSpawnParameters Params; Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (auto* Wx = GetWorld()->SpawnActor<ARobotTropicalWeather>(ARobotTropicalWeather::StaticClass(), FTransform::Identity, Params)) Spawned.Add(Wx);
	}

	// ---- rocks: beach boulders, lagoon stacks, dune stones, the jungle cliffs that close the west side
	// Size < 0 = scale on the scanned size (coast_rocks_05 ~4 m, coast_land_rocks_03 ~9 m, boulder_01 ~1.8 m, cliffs ~90 m long)
	struct FRockSpot { const TCHAR* Id; float X, Z, Size, Yaw, Sink; bool bBlock; };
	const FRockSpot Rocks[] = {
		{ TEXT("coast_rocks_05"), 84.f, 30.f, -1.8f, 20.f, .12f, true }, { TEXT("coast_rocks_05"), 70.f, 76.f, -2.f, 75.f, .12f, true },
		{ TEXT("boulder_01"), 46.f, 98.f, -3.f, 10.f, .1f, true }, { TEXT("coast_rocks_05"), 114.f, 44.f, -2.4f, 140.f, .25f, true },
		{ TEXT("coast_rocks_05"), 128.f, 92.f, -2.8f, 60.f, .25f, true }, { TEXT("coast_land_rocks_03"), 104.f, 128.f, -1.5f, 200.f, .2f, true },
		{ TEXT("boulder_01"), 24.f, 30.f, -2.6f, 70.f, .1f, true }, { TEXT("coast_land_rocks_03"), 30.f, 82.f, -1.1f, 35.f, .12f, true },
		{ TEXT("boulder_01"), -14.f, 58.f, -3.f, 150.f, .1f, true }, { TEXT("coast_rocks_05"), -58.f, 22.f, -1.6f, 240.f, .12f, true },
		{ TEXT("coast_rocks_05"), -86.f, 34.f, -1.8f, 300.f, .12f, true }, { TEXT("boulder_01"), -44.f, 104.f, -2.8f, 30.f, .1f, true },
		{ TEXT("boulder_01"), -20.f, 101.f, -3.2f, 110.f, .1f, true }, { TEXT("coast_land_rocks_03"), 20.f, 104.f, -1.f, 250.f, .12f, true },
		{ TEXT("coastal_cliff_01"), -124.f, 46.f, -1.f, 0.f, .15f, true }, { TEXT("coastal_cliff_04"), -120.f, 112.f, -1.f, 20.f, .15f, true },
		{ TEXT("coastal_cliff_01"), -78.f, 156.f, -1.1f, 80.f, .15f, false }, { TEXT("coastal_cliff_04"), -10.f, 172.f, -1.2f, 92.f, .15f, false },
		{ TEXT("coastal_cliff_01"), 50.f, 176.f, -1.f, 100.f, .2f, false }, { TEXT("coastal_cliff_04"), -158.f, 0.f, -1.3f, 0.f, .15f, false },
	};
	for (const FRockSpot& Rs : Rocks)
		Pair([&](float S, float Ys) { Place(FRobotTropicalArt::Mesh(Rs.Id), Rs.X, Rs.Z * S, Rs.Size, Ys > 0 ? Rs.Yaw : 180.f - Rs.Yaw, Rs.Sink, true, Rs.bBlock, 4.f); });
	// flat rock shelves at the waterline and in the lagoon (scanned ~50 m reef slabs): shots hit them, robots wade over
	Pair([&](float S, float Ys)
	{
		for (const FVector4f& Rf : { FVector4f(108.f, 14.f, 1.f, 30.f), FVector4f(122.f, 72.f, .9f, 110.f), FVector4f(100.f, 140.f, .8f, 200.f) })
			if (UStaticMeshComponent* C = Place(FRobotTropicalArt::Mesh(Rf.W > 100.f ? TEXT("coast_rocks_02") : TEXT("coast_rocks_01")), Rf.X, Rf.Y * S, -Rf.Z, Ys > 0 ? Rf.W : 180.f - Rf.W, .55f, false, false))
			{
				C->SetCollisionEnabled(ECollisionEnabled::QueryOnly); C->SetCollisionObjectType(ECC_WorldStatic);
				C->SetCollisionResponseToAllChannels(ECR_Ignore); C->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
			}
	});
	// small scattered stones and shells along the tide line (no gameplay)
	for (int32 I = 0; I < 70; ++I)
	{
		const float Z = R.FRandRange(-150.f, 150.f), X = ShoreX(Z) - R.FRandRange(-6.f, 14.f);
		if (X * X + Z * Z > 175.f * 175.f) continue;
		Place(FRobotTropicalArt::Mesh(I % 3 ? TEXT("sand_rocks_small_01") : TEXT("lambis_shell")), X, Z, I % 3 ? R.FRandRange(.8f, 2.4f) : R.FRandRange(.25f, .4f), R.FRandRange(0.f, 360.f), .2f, false, false, 10.f);
	}
	// driftwood logs washed up on the beach: low cover for legs
	Pair([&](float S, float Ys)
	{
		for (const FVector2D& P : { FVector2D(76.f, 50.f), FVector2D(62.f, 104.f), FVector2D(80.f, 12.f) })
			Place(FRobotTropicalArt::Mesh(TEXT("dead_tree_trunk_02")), P.X, P.Y * S, -1.6f, Ys * (30.f + P.X), .18f, true, true, 3.f);
	});

	// ---- palms: the beach line leans out over the sand toward the sea; groves round the huts; tall jungle palms
	if (Sc)
	{
		auto PalmAt = [&](float X, float Z, float Scale, float LeanToSeaDeg)
		{
			if (LaneDistance(X,Z)<5.f || FVector2D::Distance({X,Z},{LookoutX,0})<17.f || (FMath::Abs(Z)<24.f && FMath::Abs(X)<23.f)) return;
			Sc->Palm(FVector2D(X, Z), Scale, LeanToSeaDeg, false);
			++Palms;
		};
		for (float S : { -1.f, 1.f })
		{
			for (float Z = 6.f; Z < 165.f; Z += R.FRandRange(7.f, 12.f))
			{
				const float X = ShoreX(Z * S) - R.FRandRange(8.f, 20.f);
				// world +Y is map +x (the sea); jitter the lean so the line is not a fence
				PalmAt(X, Z * S, R.FRandRange(.85f, 1.2f), 90.f + R.FRandRange(-35.f, 35.f));
			}
			for (const FVector2D& P : { FVector2D(-20.f, 22.f), FVector2D(18.f, 18.f), FVector2D(-6.f, 30.f), FVector2D(28.f, 4.f), FVector2D(12.f, 46.f), FVector2D(-30.f, 6.f),
				FVector2D(32.f, 118.f), FVector2D(-34.f, 124.f), FVector2D(26.f, 136.f), FVector2D(-14.f, 140.f) })
				PalmAt(P.X + R.FRandRange(-2.f, 2.f), P.Y * S, R.FRandRange(.8f, 1.05f), R.FRandRange(0.f, 360.f));
			for (int32 I = 0; I < 26; ++I)
			{
				const float X = R.FRandRange(-125.f, -46.f), Z = R.FRandRange(2.f, 160.f) * S;
				if (FVector2D::Distance({ X, Z }, { LookoutX, 0.f }) < 17.f) continue;
				PalmAt(X, Z, R.FRandRange(1.05f, 1.4f), R.FRandRange(0.f, 360.f));
			}
		}
	}
	// broad-leaved coastal trees fill the jungle edge (static, they frame the hill and the cliffs)
	for (int32 I = 0; I < 30; ++I)
	{
		const float S = I % 2 ? 1.f : -1.f;
		float X = R.FRandRange(-150.f, -60.f), Z = R.FRandRange(10.f, 175.f) * S;
		if (I >= 18) { X = R.FRandRange(-120.f, 40.f); Z = (R.FRandRange(150.f, 200.f)) * S; }
		if (FVector2D::Distance({ X, Z }, { LookoutX, 0.f }) < 20.f) continue;
		Place(FRobotTropicalArt::Mesh(I % 3 ? TEXT("island_tree_01") : TEXT("island_tree_02")), X, Z, R.FRandRange(14.f, 22.f), R.FRandRange(0.f, 360.f), .02f, false, false);
	}
	// the forested hills round the cove (outside the play area, on land only): a canopy instead of bare slopes
	for (int32 I = 0; I < 110; ++I)
	{
		const float A = R.FRandRange(0.f, 2.f * PI), D = R.FRandRange(185.f, 420.f);
		const float X = FMath::Sin(A) * D, Z = FMath::Cos(A) * D;
		if (Inland(X, Z) < 12.f) continue;
		Place(FRobotTropicalArt::Mesh(I % 3 ? TEXT("island_tree_01") : TEXT("island_tree_02")), X, Z, R.FRandRange(18.f, 30.f), R.FRandRange(0.f, 360.f), .03f, false, false);
	}

	// ---- undergrowth: ferns, broad tropical leaves, flowering shrubs in the jungle; tufts of beach grass on the dunes
	struct FPlant { const TCHAR* Id; int32 N; float Min, Max; int32 Zone; };
	const FPlant Plants[] = {
		{ TEXT("fern_02"), 300, 1.2f, 2.4f, 0 }, { TEXT("calathea_orbifolia_01"), 120, .7f, 1.2f, 0 }, { TEXT("pachira_aquatica_01"), 70, 1.6f, 2.6f, 0 },
		{ TEXT("anthurium_botany_01"), 90, .8f, 1.3f, 0 }, { TEXT("fern_02"), 80, .9f, 1.6f, 1 }, { TEXT("anthurium_botany_01"), 40, .7f, 1.1f, 1 },
		{ TEXT("root_cluster_01"), 24, 3.f, 4.5f, 0 },
	};
	for (const FPlant& Pl : Plants)
	{
		// fern, calathea and anthurium ship several whole plants: use the bigger variants in turn
		const bool bVariants = FCString::Strstr(Pl.Id, TEXT("pachira")) == nullptr && FCString::Strstr(Pl.Id, TEXT("root")) == nullptr;
		const int32 NV = bVariants ? FMath::Clamp(FRobotTropicalArt::MeshCount(Pl.Id), 1, 3) : 1;
		for (int32 I = 0; I < Pl.N; ++I)
		{
			const int32 Vi = I % NV;
			UStaticMesh* Mesh = FRobotTropicalArt::Mesh(Pl.Id, Vi);
			if (!Mesh) break;
			const FBox B = Mesh->GetBoundingBox();
			const float Ext = FMath::Max(1.f, FMath::Max(B.GetExtent().X, B.GetExtent().Y));
			float X, Z;
			if (Pl.Zone == 0) { X = R.FRandRange(-150.f, -38.f); Z = R.FRandRange(-185.f, 185.f); }
			else { Z = R.FRandRange(-170.f, 170.f); X = ShoreX(Z) - R.FRandRange(14.f, 70.f); }
			if (X * X + Z * Z > 195.f * 195.f || LaneDistance(X,Z)<4.6f) continue;
			// keep the objectives, the spawn yards and the hut square readable
			if (FVector2D::Distance({ X, Z }, { LookoutX, 0.f }) < 13.f || FVector2D::Distance({ X, Z }, { 0.f, 0.f }) < 16.f || FMath::Abs(FMath::Abs(Z) - Spawn) < 14.f && FMath::Abs(X) < 22.f) continue;
			const float Size = R.FRandRange(Pl.Min, Pl.Max), S = Size * 50.f / Ext;
			FVector P = Ground(X, Z);
			P.Z -= B.Min.Z * S + 5.f;
			// individual Nanite components: the scanned plants' glTF material instances (Interchange's engine masters)
			// carry no instanced-mesh usage, so they cannot go into an ISM
			Piece(Mesh, nullptr, P, FRotator(R.FRandRange(-4.f, 4.f), R.FRandRange(0.f, 360.f), R.FRandRange(-4.f, 4.f)), FVector(S), nullptr, false, Size > 1.2f);
		}
	}

	// ---- bamboo huts: breakable wall panels, a door, a thatch roof that caves in (ARobotArena house rules)
	auto Hut = [&](float CX, float CZ, float A, float L, float W, float WallH, bool bStilts)
	{
		const FVector2D C(CX, CZ);
		const float Z0 = FRobotGround::Z(At(CX, CZ, 0)) * .01f + (bStilts ? 1.1f : .25f);
		auto Pt = [&](const FVector2D& P, float Hm) { return At(P.X, P.Y, Hm); };
		const FVector2D Ax(FMath::Sin(FMath::DegreesToRadians(A)), FMath::Cos(FMath::DegreesToRadians(A)));
		const FVector2D Ac(Ax.Y, -Ax.X);
		const float WY = MapYaw(Ax.X, Ax.Y);
		const int32 Hi = Houses.AddDefaulted();
		Houses[Hi].Center = Pt(C, Z0 + WallH * .5f);
		FArenaBlock Fp; Fp.C = FVector2D(CZ * RD_M, CX * RD_M); Fp.Half = FVector2D(L, W) * RD_M * .5f; Fp.Yaw = FMath::DegreesToRadians(WY); Footprints.Add(Fp);
		// floor deck and the posts it stands on
		Piece(Cube, nullptr, Pt(C, Z0 - .12f), FRotator(0, WY, 0), FVector(L + .6f, W + .6f, .2f), MDeck, true);
		for (float Sx : { -1.f, 1.f }) for (float Sy : { -1.f, 1.f })
		{
			const FVector2D P = C + Ax * (Sx * (L * .5f + .15f)) + Ac * (Sy * (W * .5f + .15f));
			const float Gz = FRobotGround::Z(At(P.X, P.Y, 0)) * .01f - .4f, Top = Z0 + WallH + .3f;
			Piece(Cyl, nullptr, Pt(P, (Gz + Top) * .5f), FRotator::ZeroRotator, FVector(.24f, .24f, Top - Gz), MBamboo, true);
		}
		const float T = .2f;
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const bool bLong = Side < 2;
			const float Len = bLong ? L : W - T * 2.f;
			const float Sg = (Side % 2 == 0) ? -1.f : 1.f;
			const FVector2D Mid = C + (bLong ? Ac * (Sg * (W * .5f - T * .5f)) : Ax * (Sg * (L * .5f - T * .5f)));
			const FVector2D Along = bLong ? Ax : Ac, Out = bLong ? Ac * Sg : Ax * Sg;
			// a Solid box's local Y (its length) points to yaw + 90
			const float Ang = bLong ? WY - 90.f : WY;
			const int32 N = FMath::Max(1, FMath::CeilToInt(Len / 2.6f));
			const float Pw = Len / N;
			for (int32 I = 0; I < N; ++I)
			{
				const FVector2D P = Mid + Along * (-Len * .5f + Pw * (I + .5f));
				const bool bDoor = Side == 1 && I == N / 2;
				const int32 Before = Blocks.Num();
				const float Hw = bDoor ? .7f : WallH;
				// stilt huts by the water are weathered planks; the village huts are woven bamboo
				UStaticMeshComponent* Wp = Solid(Pt(P, Z0 + Hw * .5f), FVector(T, Pw + .02f, Hw), Ang, bDoor || bStilts ? MPlank : MBamboo, true);
				Wp->ComponentTags.Add(TEXT("Soft"));
				TArray<UStaticMeshComponent*> Tops;
				const FVector2D Face = P + Out * (T * .5f + .03f);
				// a lashing band of rope and a window gap in some panels
				Tops.Add(Piece(Cube, nullptr, Pt(Face, Z0 + WallH * .72f), FRotator(0, Ang, 0), FVector(.04f, Pw, .08f), MRope, false, false));
				if (!bDoor && (I + Side) % 2 == 0 && Pw > 1.8f)
					Tops.Add(Piece(Cube, nullptr, Pt(Face + Out * .02f, Z0 + WallH * .55f), FRotator(0, Ang, 0), FVector(.03f, Pw * .45f, WallH * .28f), MDark, false, false));
				const int32 Bi = Breakable(Wp, 520.f, Tops);
				if (Bi != INDEX_NONE)
				{
					FArenaBreakable& B = Breakables[Bi];
					B.bFull = true; B.House = Hi;
					if (Blocks.Num() > Before) { B.BlockIdx = Blocks.Num() - 1; B.BlockC = Blocks.Last().C; }
					Houses[Hi].Walls.Add(Bi);
				}
			}
		}
		// the thatch: two steep sheets on a ridge pole, deep eaves for shade
		FArenaHouse& Ho = Houses[Hi];
		const float Pitch = 38.f, Over = .8f, Tn = FMath::Tan(FMath::DegreesToRadians(Pitch));
		const float Hf = W * .5f + Over, Rise = W * .5f * Tn, SlabW = Hf / FMath::Cos(FMath::DegreesToRadians(Pitch));
		for (float Sg : { -1.f, 1.f })
		{
			const FVector2D P = C + Ac * (Sg * Hf * .5f);
			const float Zc = Z0 + WallH + Rise - Hf * .5f * Tn + .15f;
			const FRotator Rr(0.f, WY, Sg * Pitch);
			UStaticMeshComponent* Sh = Piece(Cube, nullptr, Pt(P, Zc), Rr, FVector(L + Over * 2.f, SlabW, .32f), MThatch, true);
			Sh->ComponentTags.Add(TEXT("Roof")); Sh->ComponentTags.Add(TEXT("RoofSolid")); Sh->ComponentTags.Add(TEXT("Soft"));
			Ho.Roof.Add(Sh);
			// a ragged fringe hanging off the eave
			Ho.Roof.Add(Piece(Cube, nullptr, Pt(C + Ac * (Sg * (Hf - .1f)), Z0 + WallH + Rise - Hf * Tn), FRotator(0.f, WY, Sg * 70.f), FVector(L + Over * 2.f, .5f, .12f), MThatch, false));
		}
		Ho.Roof.Add(Piece(Cyl, nullptr, Pt(C, Z0 + WallH + Rise + .22f), FRotator(90.f, WY, 0.f), FVector(.22f, .22f, L + Over * 2.2f), MBamboo, false));
		Ho.RoofMax = Ho.RoofHp = 900.f;
		++Huts;
	};
	Hut(-14.f, 13.f, 20.f, 6.f, 4.6f, 2.7f, false);
	Hut(-14.f, -13.f, 160.f, 6.f, 4.6f, 2.7f, false);
	Hut(16.f, 0.f, 90.f, 5.2f, 4.2f, 2.6f, false);
	Pair([&](float S, float Ys)
	{
		Hut(66.f, 20.f * S, 90.f + Ys * 10.f, 5.f, 4.f, 2.5f, true); // beach bar by the pier
		Hut(34.f, 112.f * S, Ys > 0 ? 200.f : -20.f, 6.f, 4.4f, 2.7f, false);
		Hut(-38.f, 96.f * S, Ys > 0 ? 120.f : 60.f, 5.f, 4.f, 2.6f, false);
	});

	// ---- the old pier: plank deck on posts out across the lagoon; each deck span can be shot to pieces
	{
		const float X0 = ShoreX(0.f) - 10.f, X1 = 104.f, Wd = 3.6f, Deck = .9f;
		for (float X = X0; X < X1; X += 4.f)
		{
			const float Mid = X + 2.f;
			// world X is across the pier, world Y runs along it
			UStaticMeshComponent* D = Solid(At(Mid, 0.f, Deck), FVector(Wd, 4.05f, .22f), 0.f, MDeck, false);
			D->ComponentTags.Add(TEXT("Soft"));
			const int32 Bi = Breakable(D, 380.f);
			if (Bi != INDEX_NONE) Breakables[Bi].bFull = true;
			for (float Sz : { -1.f, 1.f })
			{
				const FVector Foot = At(Mid, Sz * (Wd * .5f - .15f), 0.f);
				const float Gz = FRobotGround::Z(Foot) * .01f - .5f;
				Piece(Cyl, nullptr, At(Mid, Sz * (Wd * .5f - .15f), (Gz + Deck + .9f) * .5f), FRotator::ZeroRotator, FVector(.28f, .28f, Deck + .9f - Gz), MDark, true);
				Piece(Cube, nullptr, At(Mid, Sz * (Wd * .5f - .1f), Deck + .75f), FRotator::ZeroRotator, FVector(.1f, 4.f, .1f), MPlank, false);
			}
		}
		// the AI walks round the pier, the deck stops shots fired low across the lagoon
		Blocker(At((X0 + X1) * .5f, 0.f, Deck), FVector(Wd, X1 - X0, 2.4f), 0.f);
		// the pier head: a wider platform with crates and a lamp post
		Solid(At(X1 + 2.f, 0.f, Deck), FVector(8.f, 5.f, .3f), 0.f, MDeck, true);
		for (float Sz : { -1.f, 1.f }) Place(FRobotTropicalArt::Mesh(TEXT("wooden_crate_01")), X1 + 1.f, Sz * 2.f, 1.4f, Sz * 15.f, 0.f, true, false, 0.f, Deck + .15f - FRobotGround::Z(At(X1 + 1.f, Sz * 2.f, 0)) * .01f);
		Piece(Cyl, nullptr, At(X1 + 4.f, 0.f, Deck + 2.f), FRotator::ZeroRotator, FVector(.14f, .14f, 4.f), MDark, false);
		Piece(FRobotShapes::Sphere(), nullptr, At(X1 + 4.f, 0.f, Deck + 4.1f), FRotator::ZeroRotator, FVector(.4f), MAmber, false, false);
	}

	// ---- wrecked fishing boats on the beach, rolled on their side: hulls of planks with ribs, the best cover there
	auto Boat = [&](float CX, float CZ, float A, float Roll, float L, float Beam)
	{
		FHullMesh M, Ribs;
		const FVector C = Ground(CX, CZ, .1f);
		const FQuat Q = FQuat(FRotator(0.f, A, Roll));
		auto HP = [&](float T, float U, float Off)
		{
			// T along the keel (-1..1), U round the hull (0 keel .. 1 gunwale), Off pushes the skin inward
			const float B = Beam * .5f * FMath::Pow(FMath::Max(0.f, 1.f - T * T), .45f) - Off;
			const float D = 1.6f * (1.f - .15f * T * T) - Off;
			const float Ang = U * PI * .5f;
			return C + Q.RotateVector(FVector(T * L * 50.f, FMath::Sin(Ang) * B * 100.f, (1.f - FMath::Cos(Ang)) * D * 100.f + .1f * T * T * 100.f));
		};
		for (float Side : { -1.f, 1.f })
			for (int32 I = 0; I < 24; ++I)
				for (int32 J = 0; J < 6; ++J)
				{
					const float T0 = -1.f + I / 12.f, T1 = -1.f + (I + 1) / 12.f, U0 = J / 6.f, U1 = (J + 1) / 6.f;
					// a hole stove in the upper side
					if (Side > 0 && J >= 3 && I >= 9 && I <= 13) continue;
					auto S = [&](float T, float U, float O) { FVector P = HP(T, U, O); FVector L2 = Q.UnrotateVector(P - C); L2.Y *= Side; return C + Q.RotateVector(L2); };
					const FVector Out = Q.RotateVector(FVector(0.f, Side, -.3f));
					M.Quad(S(T0, U0, 0), S(T1, U0, 0), S(T1, U1, 0), S(T0, U1, 0), Out);
					M.Quad(S(T0, U0, .08f), S(T1, U0, .08f), S(T1, U1, .08f), S(T0, U1, .08f), -Out);
				}
		if (auto* P = M.V.Num() ? NewObject<UProceduralMeshComponent>(this) : nullptr)
		{
			P->SetupAttachment(RootComponent); P->SetMobility(EComponentMobility::Static); P->bUseAsyncCooking = false;
			P->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName); P->SetCanEverAffectNavigation(false);
			P->CreateMeshSection_LinearColor(0, M.V, M.T, M.N, M.UV, M.C, M.Tan, true);
			P->SetMaterial(0, MHull); FRobotFx::TagSurface(P, TEXT("wood planks")); P->ComponentTags.Add(TEXT("Soft")); P->RegisterComponent();
		}
		// ribs, the keel and a broken mast lying beside it
		for (int32 I = -4; I <= 4; ++I)
			for (float Side : { -1.f, 1.f })
			{
				const FVector A0 = HP(I * .2f, 0.f, .1f), A1 = HP(I * .2f, 1.f, .1f);
				FVector L0 = Q.UnrotateVector(A0 - C), L1 = Q.UnrotateVector(A1 - C); L0.Y *= Side; L1.Y *= Side;
				const FVector W0 = C + Q.RotateVector(L0), W1 = C + Q.RotateVector(L1), D = W1 - W0;
				Inst(TEXT("tcribs"), Cube, MDark, (W0 + W1) * .5f, FRotationMatrix::MakeFromZ(D.GetSafeNormal()).Rotator(), FVector(.12f, .12f, D.Size() * .01f));
			}
		Inst(TEXT("tcribs"), Cube, MDark, HP(0.f, 0.f, .05f), FRotator(Q.Rotator().Pitch, A, Roll), FVector(L * .98f, .2f, .2f));
		Piece(Cyl, nullptr, C + Q.RotateVector(FVector(-L * 15.f, -Beam * 120.f, 25.f)), FRotator(0.f, A + 10.f, 88.f), FVector(.25f, .25f, L * .8f), MPlank, true);
		Piece(Cube, nullptr, HP(.6f, 1.f, .02f), FRotator(0.f, A, Roll), FVector(L * .3f, .1f, .35f), MPaint, false);
		Blocker(C + FVector(0, 0, 120.f), FVector(L * .9f, Beam * .8f, 2.4f), A);
		Pillars.Add(FVector2D(C));
	};
	Pair([&](float S, float Ys)
	{
		Boat(50.f, 34.f * S, Ys * 72.f, 28.f * Ys, 9.f, 3.2f);
		Boat(84.f, 96.f * S, Ys * 128.f, -22.f * Ys, 6.5f, 2.4f);
	});

	// ---- cover clusters: crate stacks and barrels by the huts, the bases and the beach
	Pair([&](float S, float Ys)
	{
		struct FStack { float X, Z, Yaw; int32 Kind; };
		const FStack Stacks[] = { { 4.f, 22.f, 15.f, 0 }, { 24.f, 52.f, 40.f, 1 }, { -32.f, 34.f, 70.f, 2 }, { 56.f, 58.f, 10.f, 0 }, { -6.f, 108.f, 30.f, 1 },
			{ 10.f, 118.f, 80.f, 2 }, { 58.f, 120.f, 20.f, 0 }, { -60.f, 60.f, 55.f, 1 }, { -76.f, 12.f, 5.f, 0 }, { 40.f, 8.f, 65.f, 2 } };
		for (const FStack& St : Stacks)
		{
			const float Y = Ys > 0 ? St.Yaw : 180.f - St.Yaw, Z = St.Z * S;
			if (St.Kind == 2) { Place(FRobotTropicalArt::Mesh(TEXT("wooden_barrels_01")), St.X, Z, 2.2f, Y, 0.f, true, true); continue; }
			const TCHAR* Id = St.Kind ? TEXT("wooden_crate_02") : TEXT("wooden_crate_01");
			Place(FRobotTropicalArt::Mesh(Id), St.X, Z, 1.5f, Y, 0.f, true, true);
			const FVector2D Off = FVector2D(FMath::Cos(FMath::DegreesToRadians(Y)), FMath::Sin(FMath::DegreesToRadians(Y))) * 1.6f;
			Place(FRobotTropicalArt::Mesh(Id), St.X + Off.Y, Z + Off.X, 1.4f, Y + 12.f, 0.f, true, false);
			Place(FRobotTropicalArt::Mesh(St.Kind ? TEXT("wooden_crate_01") : TEXT("wooden_crate_02")), St.X + Off.Y * .5f, Z + Off.X * .5f, 1.2f, Y + 40.f, 0.f, false, false, 0.f, 1.35f);
			Place(FRobotTropicalArt::Mesh(TEXT("wooden_bucket_01")), St.X - Off.Y * .9f, Z - Off.X * .9f, .5f, Y, 0.f, false, false);
		}
	});

	// Architecture, ground cover, practical night lighting and readable flank objectives.
#include "RobotTropicalLandmarks.inl"
	// ---- objective markers: rope rings on the sand, tiki posts with a lamp at the four quarters
	if (Sc)
		for (const FWarZone& Z : Map.Zones)
		{
			UMaterialInterface* Glow = Z.CX > 30.f ? MCyan : MAmber;
			for (int32 J = 0; J < 24; ++J)
			{
				TArray<FVector2D> P;
				for (int32 K = 0; K < 4; ++K) { const float A = (J + (K / 4.f) * .7f) * 2.f * PI / 24.f; P.Add(FVector2D(Z.CX + FMath::Cos(A) * Z.R, Z.CZ + FMath::Sin(A) * Z.R)); }
				Sc->Ribbon(P, .14f, .04f, Glow, 1.f);
			}
			for (int32 J = 0; J < 4; ++J)
			{
				const float A = J * PI * .5f + PI * .25f;
				const FVector P = Ground(Z.CX + FMath::Cos(A) * (Z.R + 1.f), Z.CZ + FMath::Sin(A) * (Z.R + 1.f), 1.9f);
				Inst(TEXT("tctikipost"), Cyl, MBamboo, P - FVector(0, 0, 95.f), FRotator::ZeroRotator, FVector(.16f, .16f, 1.9f));
				Inst(TEXT("tctikilamp"), FRobotShapes::Sphere(), Glow, P + FVector(0, 0, 10.f), FRotator::ZeroRotator, FVector(.3f));
			}
		}
	UE_LOG(LogTemp, Display, TEXT("CORAL_COVE_BUILT radius=%.0fm models=%d palms=%d huts=%d blocks=%d art=%d"), Map.Radius, Placed, Palms, Huts, Blocks.Num(), FRobotTropicalArt::HasArt() ? 1 : 0);
	(void)bWar;
}
