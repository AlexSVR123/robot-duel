// Frostpeak Pass "Whiteout": a high industrial pass cut off by avalanches (see RobotWinterLayout.h for the plan).
//
// Three control points, each its own battlefield behind real rock:
//   A  Glacier Works     a basin cut into the glacier: cracked turquoise ice, the pump hall, an intake derrick, a
//                        steel pier, pressure ridges of blue ice. Open, long lines inside the basin only.
//   B  Avalanche Relay   the relay station on the saddle between the two massifs: the mast, the dish, a half-buried
//                        vehicle bay, blast walls and yards. High ground; the massifs and the chicane hide the rest.
//   C  Old Mine          the funicular's lower terminal, the headframe, the crusher, ore carts, the loading ramp to
//                        the broken viaduct over the gorge, and the adit: a roofed gallery through the east massif
//                        with an exit at each end, lit by amber emergency lamps.
// Robots are kept out of the rock by walls cut from RobotWinter::Blocked (pawn-only boxes: shots fly on and strike
// the visible cliff), the AI routes round it on FRobotNav's grid.
//
// Rocks are faceted procedural crags (random half-space cuts, strata ledges, flat shading) under the world-aligned
// winter materials (snow settles on their upper faces as the weather's fresh snow builds).
//
// Coordinates: map metres (x across, z toward the red base): Unreal X = z, Y = x (ARobotArena::ToUE).

#include "RobotArena.h"
#include "RobotLocale.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "RobotNav.h"
#include "RobotProjectile.h" // FRobotShapes
#include "RobotDuelData.h"
#include "RobotVillageScenery.h"
#include "RobotWeather.h"
#include "RobotWinterArt.h"
#include "RobotWinterLayout.h"
#include "ProceduralMeshComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Math/RandomStream.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

using namespace RobotWinter;

namespace
{
	FLinearColor WHex(const TCHAR* H) { return URobotDuelDataSubsystem::HexColor(H); }
	/** map metres (x, z) and height -> Unreal cm */
	FVector WAt(float X, float Z, float H) { return FVector(Z * RD_M, X * RD_M, H * RD_M); }
	FVector WAt(const FVector2D& P, float H) { return WAt(P.X, P.Y, H); }
	/** a box laid along map angle A (deg, from +x toward +z): Unreal rotation */
	FRotator WYaw(float A, float Pitch = 0.f) { return FRotator(Pitch, -A, 0.f); }
	FVector2D WDir(float A) { const float R = FMath::DegreesToRadians(A); return FVector2D(FMath::Cos(R), FMath::Sin(R)); }
	float WHash01(const FVector2D& P, int32 Seed) { return LHash(int32(P.X * 37.f), int32(P.Y * 53.f), Seed); }

	/** A faceted crag in a unit box (-1..1, flat-shaded triangle soup): a random convex cut, strata ledges, grit. */
	void CragGeometry(int32 Seed, float Jag, TArray<FVector>& V, TArray<FVector>& N)
	{
		FRandomStream Rng(Seed * 7919 + 13);
		struct FCut { FVector Nm; double D; };
		TArray<FCut> Cuts;
		// a tilted top, a floor, and fracture planes round the sides
		Cuts.Add({ FVector(Rng.FRandRange(-0.4f, 0.4f), Rng.FRandRange(-0.4f, 0.4f), 1.f).GetSafeNormal(), Rng.FRandRange(0.6f, 0.9f) });
		Cuts.Add({ FVector(0.f, 0.f, -1.f), 0.6f });
		const int32 Sides = Rng.RandRange(6, 9);
		const float A0 = Rng.FRandRange(0.f, 2.f * PI);
		for (int32 k = 0; k < Sides; ++k)
		{
			const float A = A0 + (k + Rng.FRandRange(-0.3f, 0.3f)) * 2.f * PI / Sides;
			Cuts.Add({ FVector(FMath::Cos(A), FMath::Sin(A), Rng.FRandRange(-0.25f, 0.55f)).GetSafeNormal(), Rng.FRandRange(0.62f, 1.f) });
		}
		for (int32 k = 0; k < 3; ++k) Cuts.Add({ Rng.GetUnitVector(), Rng.FRandRange(0.75f, 1.05f) });
		const float StrataK = Rng.FRandRange(2.5f, 5.f), StrataTilt = Rng.FRandRange(-0.4f, 0.4f), StrataDir = Rng.FRandRange(0.f, 2.f * PI);
		const FVector Np(Seed * 0.731f, Seed * 0.377f, Seed * 0.913f);
		auto Shape = [&](const FVector& Dn)
		{
			double R = 1.7;
			for (const FCut& C : Cuts) { const double Dt = FVector::DotProduct(Dn, C.Nm); if (Dt > 0.05) R = FMath::Min(R, C.D / Dt); }
			FVector P = Dn * R;
			// ledges along the beds: each bed steps in or out a little
			const float Bed = (P.Z + (P.X * FMath::Cos(StrataDir) + P.Y * FMath::Sin(StrataDir)) * StrataTilt) * StrataK;
			const float Step = (LHash(FMath::FloorToInt(Bed), Seed, 3) - 0.5f) * 0.14f * Jag;
			P.X *= 1.f + Step; P.Y *= 1.f + Step;
			// grit
			P *= 1.f + 0.05f * Jag * (LNoise(Dn.X * 4.f + Np.X, Dn.Y * 4.f + Dn.Z * 3.f + Np.Y, Seed) - 0.5f);
			return P;
		};
		constexpr int32 Rings = 12, Segs = 20;
		TArray<FVector> G; G.SetNum((Rings + 1) * (Segs + 1));
		for (int32 r = 0; r <= Rings; ++r)
			for (int32 s = 0; s <= Segs; ++s)
			{
				const float Phi = -PI * 0.5f + PI * r / Rings, Th = 2.f * PI * (s % Segs) / Segs;
				G[r * (Segs + 1) + s] = Shape(FVector(FMath::Cos(Phi) * FMath::Cos(Th), FMath::Cos(Phi) * FMath::Sin(Th), FMath::Sin(Phi)));
			}
		auto Tri = [&](const FVector& A, const FVector& B, const FVector& C)
		{
			FVector Nm = FVector::CrossProduct(B - A, C - A);
			if (Nm.SizeSquared() < 1e-10) return;
			Nm.Normalize();
			const bool bOut = FVector::DotProduct(Nm, A + B + C) > 0.f;
			// Unreal's front face is clockwise: the normal out, the winding reversed against the cross product
			if (bOut) { V.Add(A); V.Add(C); V.Add(B); N.Add(Nm); N.Add(Nm); N.Add(Nm); }
			else { V.Add(A); V.Add(B); V.Add(C); N.Add(-Nm); N.Add(-Nm); N.Add(-Nm); }
		};
		for (int32 r = 0; r < Rings; ++r)
			for (int32 s = 0; s < Segs; ++s)
			{
				const FVector& A = G[r * (Segs + 1) + s]; const FVector& B = G[r * (Segs + 1) + s + 1];
				const FVector& C = G[(r + 1) * (Segs + 1) + s]; const FVector& D = G[(r + 1) * (Segs + 1) + s + 1];
				Tri(A, B, D); Tri(A, D, C);
			}
	}

	/** One of eight crag meshes (unit box, 1 m half size) for instanced dressing: the cliffs' buttresses and scree. */
	UStaticMesh* CragMesh(int32 Variant)
	{
		static TWeakObjectPtr<UStaticMesh> Cached[8];
		Variant = FMath::Abs(Variant) % 8;
		if (Cached[Variant].IsValid()) return Cached[Variant].Get();
		TArray<FVector> V, Nm;
		CragGeometry(1000 + Variant * 37, 1.f + 0.15f * (Variant % 3), V, Nm);
		FMeshDescription D; FStaticMeshAttributes A(D); A.Register(); A.GetVertexInstanceUVs().SetNumChannels(1);
		const FPolygonGroupID Group = D.CreatePolygonGroup(); A.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Rock");
		for (int32 k = 0; k + 2 < V.Num(); k += 3)
		{
			TArray<FVertexInstanceID> VI;
			for (int32 j = 0; j < 3; ++j)
			{
				const FVertexID Id = D.CreateVertex();
				A.GetVertexPositions()[Id] = FVector3f(V[k + j] * 100.f);
				const FVertexInstanceID X = D.CreateVertexInstance(Id);
				const FVector3f N3(Nm[k + j]);
				A.GetVertexInstanceNormals()[X] = N3;
				A.GetVertexInstanceTangents()[X] = FVector3f::CrossProduct(N3, FMath::Abs(N3.Z) < 0.9f ? FVector3f(0, 0, 1) : FVector3f(0, 1, 0)).GetSafeNormal();
				A.GetVertexInstanceBinormalSigns()[X] = 1.f;
				A.GetVertexInstanceColors()[X] = FVector4f(1, 1, 1, 1);
				A.GetVertexInstanceUVs().Set(X, 0, FVector2f(V[k + j].X, V[k + j].Y));
				VI.Add(X);
			}
			D.CreatePolygon(Group, VI);
		}
		UStaticMesh* Mesh = NewObject<UStaticMesh>(GetTransientPackage());
		Mesh->GetStaticMaterials().Add(FStaticMaterial(FRobotShapes::Material(), TEXT("Rock")));
		UStaticMesh::FBuildMeshDescriptionsParams Params; Params.bFastBuild = true; Params.bBuildSimpleCollision = false; Params.bCommitMeshDescription = false; Params.bMarkPackageDirty = false;
		TArray<const FMeshDescription*> Descriptions{ &D };
		Mesh->BuildFromMeshDescriptions(Descriptions, Params);
		Mesh->AddToRoot(); // shared by every match in this run
		Cached[Variant] = Mesh;
		return Mesh;
	}
}

// ------------------------------------------------------------------ map data

FMapDef URobotDuelDataSubsystem::MakeWinterMap(const FRobotDuelData& Data)
{
	FMapDef M;
	M.Theme = TEXT("winter");
	M.Radius = Radius;
	M.WallHeight = 6.f;
	M.SpawnDistance = Spawn;
	M.Barrel = Data.WarMap.Barrel;
	M.Shops = { Shop(0), Shop(1) };
	// exactly three points on this map whatever the team size (ARobotWar::BuildSectorZones)
	M.SectorPoints = Points;
	auto Zone = [&](const TCHAR* Name, float Cx, float Cz, float R, float Rate, const TCHAR* Col)
	{
		FWarZone Z; Z.Name = Name; Z.CX = Cx; Z.CZ = Cz; Z.R = R; Z.Rate = Rate; Z.Color = Col; Z.bCapture = true;
		M.Zones.Add(Z);
	};
	Zone(TEXT("Avalanche Relay"), 0.f, 0.f, RelayR, 12.f, TEXT("#ffc53d"));
	Zone(TEXT("Glacier Works"), GlacierX, 0.f, GlacierR, 9.f, TEXT("#7fd3ff"));
	Zone(TEXT("Old Mine"), MineX, 0.f, MineR, 9.f, TEXT("#ff9a4a"));
	// supply crates: the mine yard, the relay's yards, the pier
	const FVector3f Crates[] = {
		{ 194.f, -12.f, 0 }, { 195.4f, -12.6f, 0 }, { 194.7f, -12.3f, 1 }, { 222.f, 12.f, 0 }, { 223.3f, 11.2f, 0 }, { 200.f, 20.f, 0 },
		{ -12.f, 14.f, 0 }, { 12.f, -14.f, 0 }, { -13.2f, 13.4f, 0 }, { 34.f, 6.f, 0 }, { -184.f, -16.f, 0 }, { -185.3f, -15.2f, 0 }, { -216.f, 16.f, 0 } };
	for (const FVector3f& C : Crates)
	{
		FMapCrate Cr; Cr.X = C.X; Cr.Z = C.Y; Cr.Stack = int32(C.Z); M.Crates.Add(Cr);
	}
	// fuel drums: the mine's compressor, the relay's generator, the pump hall
	for (const FVector2D& B : { FVector2D(190.f, 14.f), FVector2D(191.2f, 15.f), FVector2D(226.f, -14.f), FVector2D(-34.f, -17.f), FVector2D(-35.f, -15.8f), FVector2D(-212.f, -14.f), FVector2D(-181.f, 13.f) })
		M.Barrels.Add(B);
	return M;
}

// ------------------------------------------------------------------ rocks

UProceduralMeshComponent* ARobotArena::Rock(const FVector& FootCm, const FVector& SizeM, float YawDeg, int32 Seed, bool bSolid, float Jag)
{
	const FVector Half = SizeM * 50.f;
	// the crag's middle sits above the ground by less than its half height: its foot is buried
	const FVector Center = FootCm + FVector(0.f, 0.f, Half.Z * 0.5f);
	const FRotator Yaw(0.f, YawDeg, 0.f);
	TArray<FVector> Unit, UnitN;
	CragGeometry(Seed, Jag, Unit, UnitN);
	TArray<FVector> V, Nm; TArray<int32> T; TArray<FVector2D> Uv; TArray<FLinearColor> Vc; TArray<FProcMeshTangent> Tg;
	V.Reserve(Unit.Num()); Nm.Reserve(Unit.Num());
	const FVector InvHalf(1.f / FMath::Max(Half.X, 1.f), 1.f / FMath::Max(Half.Y, 1.f), 1.f / FMath::Max(Half.Z, 1.f));
	for (int32 i = 0; i < Unit.Num(); ++i)
	{
		V.Add(Center + Yaw.RotateVector(Unit[i] * Half));
		// normals under a non-uniform scale: by the inverse scale
		const FVector N = Yaw.RotateVector((UnitN[i] * InvHalf).GetSafeNormal());
		Nm.Add(N);
		Uv.Add(FVector2D(V.Last().Y, V.Last().X) * 0.01f);
		Vc.Add(FLinearColor(0.35f, 1.f, 1.f, 0.f));
		Tg.Add(FProcMeshTangent(FVector::CrossProduct(N, FVector::UpVector).GetSafeNormal(UE_SMALL_NUMBER, FVector(0.f, 1.f, 0.f)), false));
		T.Add(i);
	}
	UMaterialInterface* M = nullptr;
	if (TObjectPtr<UMaterialInterface>* F = Mats.Find(TEXT("fp_rock"))) M = *F;
	if (!M)
	{
		M = FRobotWinterArt::Material(TEXT("MI_FP_Rock"));
		if (!M) M = FRobotArt::Surface(this, FRobotSurface(WHex(TEXT("#6d727a")), 0.f, 0.85f).Base(TEXT("Grain"), 1.f).Detail(TEXT("Grain"), 5.f, 0.5f));
		Mats.Add(TEXT("fp_rock"), M);
	}
	UProceduralMeshComponent* Pm = NewObject<UProceduralMeshComponent>(this);
	Pm->SetupAttachment(RootComponent);
	Pm->SetMobility(EComponentMobility::Movable);
	Pm->bUseAsyncCooking = false;
	if (bSolid) Pm->SetCollisionProfileName(UCollisionProfile::BlockAll_ProfileName);
	else
	{
		// decorative: shots and traces stop on it, robots and debris pass (it is outside the field or knee high)
		Pm->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Pm->SetCollisionObjectType(ECC_WorldStatic);
		Pm->SetCollisionResponseToAllChannels(ECR_Ignore);
		Pm->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	}
	Pm->SetCanEverAffectNavigation(false);
	Pm->CreateMeshSection_LinearColor(0, V, T, Nm, Uv, Vc, Tg, true);
	Pm->SetMaterial(0, M);
	Pm->SetCastShadow(true);
	Pm->ComponentTags.Add(TEXT("Rock"));
	FRobotFx::TagSurface(Pm, TEXT("fp_rock stone"));
	Pm->RegisterComponent();
	if (bSolid)
	{
		FArenaBlock B;
		B.C = FVector2D(FootCm.X, FootCm.Y);
		B.Half = FVector2D(Half.X, Half.Y) * 0.8f;
		B.Yaw = FMath::DegreesToRadians(YawDeg);
		Blocks.Add(B);
	}
	return Pm;
}

// ------------------------------------------------------------------ the layout

void ARobotArena::BuildWinter(const FMapDef& Map, bool bWar)
{
	FRandomStream Rng(4807);
	UStaticMesh* Cube = FRobotShapes::Cube();
	UStaticMesh* Cyl = FRobotShapes::Cylinder();
	UStaticMesh* Ball = FRobotShapes::Sphere();
	UStaticMesh* Cone = FRobotShapes::Cone();
	ARobotVillageScenery* S = ARobotVillageScenery::Get();
	auto Gnd = [S](const FVector2D& P) { return S ? S->H(P) : 0.f; };

	// ---- materials: the imported winter set (snow builds on them with the weather), a generated look when it is missing.
	// The keys name the surface for the impact effects (FRobotFx::TagSurface): fp_metal, fp_concrete, fp_timber, fp_ice...
	auto Art = [&](const TCHAR* Key, const TCHAR* Asset, const TCHAR* Col, float Met, float Rough) -> UMaterialInterface*
	{
		const FName K(Key);
		if (TObjectPtr<UMaterialInterface>* F = Mats.Find(K)) return *F;
		UMaterialInterface* M = FRobotWinterArt::Material(Asset);
		if (!M) M = FRobotArt::Surface(this, FRobotSurface(WHex(Col), Met, Rough).Detail(TEXT("Grain"), 4.f, 0.45f));
		Mats.Add(K, M);
		return M;
	};
	auto Glow = [&](const TCHAR* Key, const TCHAR* Col, float Strength, float Blink = 0.f) -> UMaterialInterface*
	{
		const FName K(Key);
		if (TObjectPtr<UMaterialInterface>* F = Mats.Find(K)) return *F;
		UMaterialInterface* M = nullptr;
		if (UMaterialInterface* Base = FRobotWinterArt::Material(TEXT("M_FP_Lamp")))
		{
			UMaterialInstanceDynamic* D = UMaterialInstanceDynamic::Create(Base, this);
			D->SetVectorParameterValue(TEXT("Color"), WHex(Col)); D->SetScalarParameterValue(TEXT("Strength"), Strength); D->SetScalarParameterValue(TEXT("BlinkRate"), Blink);
			M = D;
		}
		else M = FRobotArt::Surface(this, FRobotSurface(WHex(Col) * 0.2f, 0.f, 0.3f).Glow(WHex(Col), Strength));
		Mats.Add(K, M);
		return M;
	};
	UMaterialInterface* MRock = Art(TEXT("fp_rock"), TEXT("MI_FP_Rock"), TEXT("#6d727a"), 0.f, 0.85f);
	UMaterialInterface* MRock2 = Art(TEXT("fp_rock2"), TEXT("MI_FP_Rock2"), TEXT("#5d626a"), 0.f, 0.85f);
	UMaterialInterface* MRockDark = Art(TEXT("fp_rockdark"), TEXT("MI_FP_RockDark"), TEXT("#44484f"), 0.f, 0.9f);
	UMaterialInterface* MRockDry = Art(TEXT("fp_rockdry"), TEXT("MI_FP_RockDry"), TEXT("#5a5a5c"), 0.f, 0.9f);
	UMaterialInterface* MOre = Art(TEXT("fp_rockore"), TEXT("MI_FP_Ore"), TEXT("#2e2a2a"), 0.2f, 0.8f);
	UMaterialInterface* MSnow = S ? S->SnowMat() : Art(TEXT("fp_snow"), TEXT("MI_FP_Snow"), TEXT("#eef3fb"), 0.f, 0.6f);
	Mats.Add(TEXT("fp_snow"), MSnow);
	UMaterialInterface* MIce = Art(TEXT("fp_ice"), TEXT("M_FP_Ice"), TEXT("#7fc4d8"), 0.f, 0.1f);
	UMaterialInterface* MConc = Art(TEXT("fp_concrete"), TEXT("MI_FP_Concrete"), TEXT("#9a9c9a"), 0.f, 0.85f);
	UMaterialInterface* MConcIn = Art(TEXT("fp_concrete_in"), TEXT("MI_FP_ConcreteIn"), TEXT("#8a8a86"), 0.f, 0.85f);
	UMaterialInterface* MClad = Art(TEXT("fp_metal_clad"), TEXT("MI_FP_Cladding"), TEXT("#70808a"), 0.5f, 0.5f);
	UMaterialInterface* MCladRust = Art(TEXT("fp_metal_cladrust"), TEXT("MI_FP_CladRust"), TEXT("#8a5a40"), 0.4f, 0.6f);
	UMaterialInterface* MCladRed = Art(TEXT("fp_metal_cladred"), TEXT("MI_FP_CladRed"), TEXT("#7a2a20"), 0.4f, 0.6f);
	UMaterialInterface* MRust = Art(TEXT("fp_metal_rust"), TEXT("MI_FP_RustSheet"), TEXT("#7a4a32"), 0.5f, 0.6f);
	UMaterialInterface* MSteel = Art(TEXT("fp_metal_steel"), TEXT("MI_FP_Steel"), TEXT("#5c6368"), 0.8f, 0.4f);
	UMaterialInterface* MSteelIn = Art(TEXT("fp_metal_steel_in"), TEXT("MI_FP_SteelIn"), TEXT("#5c6368"), 0.8f, 0.4f);
	UMaterialInterface* MBlue = Art(TEXT("fp_metal_blue"), TEXT("MI_FP_SteelBlue"), TEXT("#4a6a86"), 0.6f, 0.45f);
	UMaterialInterface* MGreen = Art(TEXT("fp_metal_green"), TEXT("MI_FP_SteelGreen"), TEXT("#5a7460"), 0.5f, 0.5f);
	UMaterialInterface* MYellow = Art(TEXT("fp_metal_yellow"), TEXT("MI_FP_SteelYellow"), TEXT("#c08a18"), 0.3f, 0.5f);
	UMaterialInterface* MGrate = Art(TEXT("fp_metal_grate"), TEXT("MI_FP_Grate"), TEXT("#5a524a"), 0.6f, 0.6f);
	UMaterialInterface* MBrick = Art(TEXT("fp_brick"), TEXT("MI_FP_Brick"), TEXT("#7c6a60"), 0.f, 0.9f);
	UMaterialInterface* MTimber = Art(TEXT("fp_timber"), TEXT("MI_FP_Timber"), TEXT("#5e4a3a"), 0.f, 0.9f);
	UMaterialInterface* MTimberIn = Art(TEXT("fp_timber_in"), TEXT("MI_FP_TimberIn"), TEXT("#5e4a3a"), 0.f, 0.9f);
	UMaterialInterface* MDark = Mat(TEXT("w_dark"), FRobotSurface(WHex(TEXT("#07080a")), 0.f, 1.f));
	UMaterialInterface* MWinLit = Glow(TEXT("fp_glass_winlit"), TEXT("#ffbf73"), 2.2f);
	UMaterialInterface* MAmber = Glow(TEXT("fp_lamp_amber"), TEXT("#ff9a3a"), 9.f);
	UMaterialInterface* MAmberBlink = Glow(TEXT("fp_lamp_amberblink"), TEXT("#ff8a20"), 14.f, 0.7f);
	UMaterialInterface* MRedLamp = Glow(TEXT("fp_lamp_red"), TEXT("#ff2a1a"), 12.f, 0.5f);
	UMaterialInterface* MWhiteLamp = Glow(TEXT("fp_lamp_white"), TEXT("#eef4ff"), 7.f);
	const FLinearColor TeamCol[2] = { WHex(TEXT("#4b93d8")), WHex(TEXT("#d65a40")) };
	const FLinearColor Warm = WHex(TEXT("#ffb264"));

	// ---- helpers
	/** a box: Size = (across, along A, height), standing on Base (absolute height, m) */
	auto Box = [&](const FVector2D& C, float Base, const FVector& Size, float A, UMaterialInterface* M, bool bSolid, bool bShadow = true) -> UStaticMeshComponent*
	{
		if (bSolid) return Solid(WAt(C, Base + Size.Z * 0.5f), Size, -A, M, true);
		return Piece(Cube, nullptr, WAt(C, Base + Size.Z * 0.5f), WYaw(A), Size, M, false, bShadow);
	};
	/** a box shots stop on but robots and the AI do not know (roofs, lintels, things overhead) */
	auto Over = [&](const FVector2D& C, float Base, const FVector& Size, float A, UMaterialInterface* M, float Pitch = 0.f) -> UStaticMeshComponent*
	{
		return Piece(Cube, nullptr, WAt(C, Base + Size.Z * 0.5f), WYaw(A, Pitch), Size, M, true, true);
	};
	auto Rod = [&](const TCHAR* Key, UMaterialInterface* M, const FVector& A, const FVector& B, float D, bool bShadow = true)
	{
		const FVector Dv = B - A;
		const float Len = Dv.Size();
		if (Len < 1.f) return;
		Inst(FName(Key), Cyl, M, (A + B) * 0.5f, FRotationMatrix::MakeFromZ(Dv / Len).Rotator(), FVector(D, D, Len / 100.f), false, bShadow);
	};
	auto Beam = [&](const TCHAR* Key, UMaterialInterface* M, const FVector& A, const FVector& B, float W, float Hh, bool bShadow = true)
	{
		const FVector Dv = B - A;
		const float Len = Dv.Size();
		if (Len < 1.f) return;
		Inst(FName(Key), Cube, M, (A + B) * 0.5f, FRotationMatrix::MakeFromXZ(Dv / Len, FVector::UpVector).Rotator(), FVector(Len / 100.f, W, Hh), false, bShadow);
	};
	int32 LampBudget = 22;
	auto Lamp = [&](const FVector& At, const FLinearColor& Col, float Candela, float RadiusM, bool bShadows = false)
	{
		if (LampBudget-- <= 0) return;
		UPointLightComponent* L = NewObject<UPointLightComponent>(this);
		L->SetMobility(EComponentMobility::Movable);
		L->SetupAttachment(RootComponent);
		L->SetWorldLocation(At);
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(Candela);
		L->SetLightColor(Col);
		L->SetAttenuationRadius(RadiusM * RD_M);
		L->SetSourceRadius(20.f);
		L->SetCastShadows(bShadows);
		L->SetVolumetricScatteringIntensity(2.f);
		L->RegisterComponent();
	};
	/** a caged work lamp: the glowing lens, and a light if the budget allows */
	auto WorkLamp = [&](const FVector2D& P, float H, UMaterialInterface* Lens, const FLinearColor& Col, float Candela = 120.f, float RadiusM = 18.f)
	{
		Piece(Ball, nullptr, WAt(P, H), FRotator::ZeroRotator, FVector(0.4f, 0.4f, 0.3f), Lens, false, false);
		Lamp(WAt(P, H - 0.3f), Col, Candela, RadiusM);
	};
	auto RockAt = [&](const FVector2D& P, const FVector& SizeM, float Yaw, bool bSolid, float Jag = 1.f, float Sink = 0.f, UMaterialInterface* M = nullptr) -> UProceduralMeshComponent*
	{
		UProceduralMeshComponent* R = Rock(WAt(P, Gnd(P) - Sink), SizeM, Yaw, int32(WHash01(P, 5) * 100000.f) + 17, bSolid, Jag);
		if (R && M) R->SetMaterial(0, M);
		return R;
	};
	/** an ice block (serac, pressure ridge): a crag in blue ice */
	auto IceAt = [&](const FVector2D& P, const FVector& SizeM, float Yaw, bool bSolid, float Sink = 0.3f)
	{
		if (UProceduralMeshComponent* R = Rock(WAt(P, Gnd(P) - Sink), SizeM, Yaw, int32(WHash01(P, 9) * 100000.f) + 31, bSolid, 1.35f))
		{
			R->SetMaterial(0, MIce);
			R->ComponentTags.Remove(TEXT("ImpactConcrete"));
			FRobotFx::TagSurface(R, TEXT("fp_ice"));
		}
	};
	/** instanced crag dressing (no collision): SizeM = full size */
	auto Crag = [&](const FVector& At, const FVector& SizeM, const FRotator& Rot, int32 Variant, UMaterialInterface* M, const TCHAR* Key = TEXT("fp_rock_crag"))
	{
		Inst(FName(*FString::Printf(TEXT("%s%d"), Key, FMath::Abs(Variant) % 8)), CragMesh(Variant), M, At, Rot, SizeM * 0.5f, false, true);
	};
	auto DriftAt = [&](const FVector2D& P, float L, float W, float Hh, float A)
	{
		if (S) S->Drift(WAt(P, Gnd(P) - Hh * 0.3f), FVector(W, L, Hh), -A);
	};
	/** a scanned prop standing on the ground at P (real-world scale times Scale) */
	auto Prop = [&](const TCHAR* Id, int32 Index, const FVector2D& P, float A, float Scale, bool bSolid, float Lift = 0.f) -> UStaticMeshComponent*
	{
		UStaticMesh* Mesh = FRobotWinterArt::Mesh(Id, Index);
		if (!Mesh) return nullptr;
		const FBoxSphereBounds B = Mesh->GetBounds();
		const FRotator Rot = WYaw(A);
		const FVector Foot = B.Origin - FVector(0.f, 0.f, B.BoxExtent.Z);
		UStaticMeshComponent* C = Piece(Mesh, nullptr, WAt(P, Gnd(P) + Lift) - Rot.RotateVector(Foot * Scale), Rot, FVector(Scale), Mesh->GetMaterial(0), bSolid, true);
		if (C && bSolid)
		{
			FArenaBlock Bk; Bk.C = FVector2D(P.Y * RD_M, P.X * RD_M); Bk.Half = FVector2D(B.BoxExtent.X, B.BoxExtent.Y) * Scale; Bk.Yaw = FMath::DegreesToRadians(-A);
			Blocks.Add(Bk);
		}
		return C;
	};
	auto Footprint = [&](const FVector2D& C, float A, float L, float W)
	{
		FArenaBlock Fp; Fp.C = FVector2D(C.Y * RD_M, C.X * RD_M); Fp.Half = FVector2D(W, L) * RD_M * 0.5f; Fp.Yaw = FMath::DegreesToRadians(-A);
		Footprints.Add(Fp);
	};
	/** low concrete blast wall with a snow cap: breakable cover */
	auto BlastWall = [&](const FVector2D& P, float A, float Len, float Hh, float Hp = 650.f)
	{
		const float G = Gnd(P);
		UStaticMeshComponent* W = Solid(WAt(P, G + Hh * 0.5f - 0.2f), FVector(0.9f, Len, Hh), -A, MConc, true);
		Breakable(W, Hp, {});
		Pillars.Add(FVector2D(P.Y * RD_M, P.X * RD_M));
	};
	/** A robot bay: a roof on steel columns (robots stand under it), walls on the sides named in Walls
	 *  (bit 0 = -across, 1 = +across, 2 = -along, 3 = +along). C centre, A = the long axis. Returns the floor height. */
	auto Bay = [&](const FVector2D& C, float A, float L, float W, float Hh, UMaterialInterface* Wall, UMaterialInterface* Roof, int32 Walls, float Pitch = 7.f) -> float
	{
		const float G = Gnd(C);
		const FVector2D Ax = WDir(A), Ac = WDir(A + 90.f);
		Footprint(C, A, L, W);
		// columns: I-sections at the corners and every ~7 m along
		const int32 N = FMath::Max(1, FMath::RoundToInt(L / 7.f));
		for (int32 i = 0; i <= N; ++i)
			for (float Sd : { -1.f, 1.f })
			{
				const FVector2D P = C + Ax * (L * (float(i) / N - 0.5f)) + Ac * (Sd * (W * 0.5f - 0.3f));
				Solid(WAt(P, Gnd(P) + Hh * 0.5f), FVector(0.5f, 0.5f, Hh + 0.6f), -A, MSteel, true);
				Inst(TEXT("fp_metal_colfoot"), Cube, MConc, WAt(P, Gnd(P) + 0.25f), WYaw(A), FVector(1.1f, 1.1f, 0.5f));
				// knee braces up to the roof beam
				Beam(TEXT("fp_metal_brace"), MSteel, WAt(P, G + Hh - 1.6f), WAt(P - Ac * (Sd * 1.6f), G + Hh - 0.1f), 0.16f, 0.16f, false);
			}
		// roof beams across, purlins along, the sheet over them (shots stop on it), snow lying on the sheet
		for (int32 i = 0; i <= N; ++i)
		{
			const FVector2D P = C + Ax * (L * (float(i) / N - 0.5f));
			Beam(TEXT("fp_metal_roofbeam"), MSteel, WAt(P - Ac * (W * 0.5f), G + Hh), WAt(P + Ac * (W * 0.5f), G + Hh + W * FMath::Tan(FMath::DegreesToRadians(Pitch))), 0.3f, 0.45f, false);
		}
		const float Rise = W * FMath::Tan(FMath::DegreesToRadians(Pitch));
		UStaticMeshComponent* Sheet = Piece(Cube, nullptr, WAt(C, G + Hh + Rise * 0.5f + 0.45f), FRotator(0.f, -A, -Pitch), FVector(W / FMath::Cos(FMath::DegreesToRadians(Pitch)) + 1.4f, L + 1.6f, 0.18f), Roof, true, true);
		if (Sheet) { Sheet->ComponentTags.Add(TEXT("Roof")); Sheet->ComponentTags.Add(TEXT("Metal")); }
		// walls: cladding on a concrete footing, with a lit strip window
		for (int32 b = 0; b < 4; ++b)
		{
			if (!(Walls & (1 << b))) continue;
			const bool bLong = b < 2;
			const float Sd = (b % 2) ? 1.f : -1.f;
			const FVector2D Mid = C + (bLong ? Ac * (Sd * (W * 0.5f - 0.2f)) : Ax * (Sd * (L * 0.5f - 0.2f)));
			const float Len = bLong ? L : W, Ang = bLong ? A : A + 90.f;
			const float Gm = Gnd(Mid);
			Box(Mid, Gm - 0.5f, FVector(0.7f, Len, 1.7f), Ang, MConc, true);
			Box(Mid, Gm + 1.2f, FVector(0.35f, Len, Hh - 1.2f), Ang, Wall, true);
			const FVector2D Out = bLong ? Ac * Sd : Ax * Sd;
			Piece(Cube, nullptr, WAt(Mid + Out * 0.2f, Gm + Hh - 1.6f), WYaw(Ang), FVector(0.06f, Len * 0.6f, 0.7f), MWinLit, false, false);
			DriftAt(Mid + Out * 1.4f, Len * 0.8f, 2.4f, 1.3f, Ang);
		}
		return G;
	};
	/** a solid building: plinth, clad walls, a pitched roof with snow, doors and lit windows on its faces */
	auto Building = [&](const FVector2D& C, float A, float L, float W, float Hh, UMaterialInterface* Wall, UMaterialInterface* Roof, float Pitch = 22.f, int32 Seed = 1)
	{
		const float G = Gnd(C);
		const FVector2D Ax = WDir(A), Ac = WDir(A + 90.f);
		Footprint(C, A, L, W);
		Box(C, G - 1.5f, FVector(W + 0.5f, L + 0.5f, 2.f), A, MConc, false);
		UStaticMeshComponent* Body = Box(C, G + 0.4f, FVector(W, L, Hh - 0.4f), A, Wall, true);
		(void)Body;
		// the gable roof: two sheets, snow lies on them (the material), gable ends filled
		const float Half = W * 0.5f + 0.5f, Rise = W * 0.5f * FMath::Tan(FMath::DegreesToRadians(Pitch));
		const float SlabW = Half / FMath::Cos(FMath::DegreesToRadians(Pitch));
		for (float Sd : { -1.f, 1.f })
		{
			const FVector2D P = C + Ac * (Sd * Half * 0.5f);
			UStaticMeshComponent* Sh = Piece(Cube, nullptr, WAt(P, G + Hh + Rise * 0.5f + 0.05f), FRotator(0.f, -A, Sd * Pitch), FVector(SlabW, L + 1.f, 0.16f), Roof, true, true);
			if (Sh) Sh->ComponentTags.Add(TEXT("Metal"));
			// icicles under the eaves
			for (float Al = -L * 0.5f; Al < L * 0.5f; Al += 0.45f)
			{
				const FVector2D Ip = C + Ac * (Sd * (Half - 0.03f)) + Ax * Al;
				const float Len = 0.15f + FMath::Square(WHash01(Ip, 7 + Seed)) * 0.9f;
				Inst(TEXT("fp_ice_icicle"), Cone, MIce, WAt(Ip, G + Hh - 0.08f - Len * 0.5f), FRotator(180.f, 0.f, 0.f), FVector(0.07f, 0.07f, Len), false, false);
			}
		}
		for (float Sd : { -1.f, 1.f })
			Piece(Cube, nullptr, WAt(C + Ax * (Sd * (L * 0.5f - 0.1f)), G + Hh + Rise * 0.3f), WYaw(A), FVector(W * 0.72f, 0.18f, Rise * 0.6f), Wall, false, true);
		// windows along both long faces, a door on one end: human sized, so the robots read as giants
		for (float Sd : { -1.f, 1.f })
			for (float Al = -L * 0.5f + 1.6f; Al < L * 0.5f - 1.f; Al += 2.6f)
			{
				const FVector2D P = C + Ax * Al + Ac * (Sd * (W * 0.5f + 0.02f));
				const bool bLit = WHash01(P, Seed) < 0.55f;
				Inst(bLit ? TEXT("fp_glass_win_lit") : TEXT("fp_glass_win_dark"), Cube, bLit ? MWinLit : MDark, WAt(P, G + 2.f), WYaw(A), FVector(0.05f, 1.2f, 0.9f), false, false);
				Inst(TEXT("fp_snow_sill"), Cube, MSnow, WAt(P + Ac * (Sd * 0.1f), G + 1.5f), WYaw(A), FVector(0.22f, 1.4f, 0.09f), false, false);
				// Recessed frames and mullions give the glass depth at a robot's eye level.
				for(float Edge:{-1.f,1.f}){
				 Inst(TEXT("fp_metal_windowframe"),Cube,MSteel,WAt(P+Ax*(Edge*.64f)+Ac*(Sd*.035f),G+2.f),WYaw(A),FVector(.10f,.065f,1.02f),false,false);
				 Inst(TEXT("fp_metal_windowframe"),Cube,MSteel,WAt(P+Ac*(Sd*.035f),G+2.f+Edge*.49f),WYaw(A),FVector(.10f,1.34f,.065f),false,false);
				}
				Inst(TEXT("fp_metal_windowframe"),Cube,MSteel,WAt(P+Ac*(Sd*.035f),G+2.f),WYaw(A),FVector(.10f,.045f,.95f),false,false);

			}
		const FVector2D Door = C + Ax * (L * 0.5f + 0.03f) + Ac * (W * 0.18f);
		Inst(TEXT("fp_metal_door"), Cube, MGreen, WAt(Door, G + 1.45f), WYaw(A), FVector(1.1f, 0.06f, 2.1f), false, false);
		WorkLamp(Door + Ax * 0.4f, G + 2.9f, MAmber, Warm, 70.f, 12.f);
		// Practical roof edges, drainage and a human-scale workshop entrance.
		Rod(TEXT("fp_metal_ridge"),MSteel,WAt(C-Ax*(L*.5f+.55f),G+Hh+Rise+.13f),WAt(C+Ax*(L*.5f+.55f),G+Hh+Rise+.13f),.13f,false);
		for(float Sd:{-1.f,1.f}){
		 const FVector2D Eave=C+Ac*(Sd*(Half+.04f));
		 Rod(TEXT("fp_metal_gutter"),MSteel,WAt(Eave-Ax*(L*.5f+.45f),G+Hh-.08f),WAt(Eave+Ax*(L*.5f+.45f),G+Hh-.08f),.15f,false);
		 const FVector2D Down=Eave-Ax*(L*.5f-.35f);Rod(TEXT("fp_metal_downpipe"),MSteel,WAt(Down,G+.25f),WAt(Down,G+Hh-.10f),.11f,false);
		}
		const FVector2D SignAt=C+Ax*(L*.5f+.09f);
		Inst(TEXT("fp_metal_nameplate"),Cube,MDark,WAt(SignAt,G+Hh-.75f),WYaw(A),FVector(FMath::Min(W-.6f,4.2f),.065f,.86f),false,false);
		auto* Label=NewObject<UTextRenderComponent>(this);Label->SetupAttachment(RootComponent);Label->SetMobility(EComponentMobility::Movable);Label->SetHorizontalAlignment(EHTA_Center);Label->SetVerticalAlignment(EVRTA_TextCenter);Label->SetWorldSize(30.f);Label->SetTextRenderColor(FColor(220,229,220));Label->SetCastShadow(false);Label->RegisterComponent();Label->SetWorldLocationAndRotation(WAt(SignAt+Ax*.045f,G+Hh-.75f),FRotationMatrix::MakeFromX(FVector(Ax.Y,Ax.X,0.f)).Rotator());Label->SetText(FText::FromString(FRobotLocale::Tr(C.X<-100.f?TEXT("GLACIER WORKS / 04"):C.X>100.f?TEXT("OLD MINE / 07"):TEXT("AVALANCHE RELAY / 02"))));

		DriftAt(C - Ac * (W * 0.5f + 1.2f), L * 0.9f, 2.6f, 1.4f, A);
	};
	/** a lattice tower: four legs tapering to the top, ring and diagonal bracing */
	auto Lattice = [&](const FVector2D& C, float Hh, float W0, float W1, float Leg, float Panel, UMaterialInterface* M, const TCHAR* Key)
	{
		const float G = Gnd(C);
		auto Lp = [&](int32 i, float H) { const float Wd = FMath::Lerp(W0, W1, H / Hh) * 0.5f; return WAt(C + FVector2D((i & 1) ? Wd : -Wd, (i & 2) ? Wd : -Wd), G + H); };
		for (int32 i = 0; i < 4; ++i) Rod(Key, M, Lp(i, -0.5f), Lp(i, Hh), Leg);
		const int32 Ring[5] = { 0, 1, 3, 2, 0 };
		for (float H = 0.f; H < Hh - 0.5f; H += Panel)
			for (int32 e = 0; e < 4; ++e)
			{
				const float H1 = FMath::Min(H + Panel, Hh);
				Rod(Key, M, Lp(Ring[e], H1), Lp(Ring[e + 1], H1), Leg * 0.45f, false);
				Rod(Key, M, Lp(Ring[e], H), Lp(Ring[e + 1], H1), Leg * 0.35f, false);
			}
		return G;
	};
	/** a pipeline on trestles from A to B (heights above the ground at each end) */
	auto Pipeline = [&](const FVector2D& A, const FVector2D& B, float H, float Dia, UMaterialInterface* M)
	{
		const float L = FVector2D::Distance(A, B);
		const int32 N = FMath::Max(1, FMath::RoundToInt(L / 6.f));
		FVector Prev = WAt(A, Gnd(A) + H);
		for (int32 i = 1; i <= N; ++i)
		{
			const FVector2D P = FMath::Lerp(A, B, float(i) / N);
			const FVector Cur = WAt(P, Gnd(P) + H);
			Rod(TEXT("fp_metal_pipe"), M, Prev, Cur, Dia);
			Rod(TEXT("fp_metal_flange"), MSteel, Cur - (Cur - Prev).GetSafeNormal() * 12.f, Cur + (Cur - Prev).GetSafeNormal() * 12.f, Dia * 1.25f, false);
			Inst(TEXT("fp_metal_trestle"), Cube, MSteel, WAt(P, Gnd(P) + H * 0.5f - Dia * 0.25f), FRotator::ZeroRotator, FVector(0.2f, 0.2f, H - Dia * 0.5f + 0.4f));
			Prev = Cur;
		}
	};

	// =================================================================== A  GLACIER WORKS
	{
		const FVector2D A0(GlacierX, 0.f);
		const float IceZ = GlacierFloor;
		// the pump hall on the south-west shore: a robot bay with two pump sets and the manifold inside
		{
			const FVector2D C(-222.f, -22.f);
			const float G = Bay(C, 0.f, 18.f, 13.f, 8.2f, MClad, MCladRust, 1 | 4);
			for (float Dx : { -4.5f, 3.5f })
			{
				const FVector2D P = C + FVector2D(Dx, -2.5f);
				UStaticMeshComponent* Pump = Box(P, G, FVector(2.4f, 3.6f, 2.6f), 0.f, MGreen, true);
				if (Pump) Pump->ComponentTags.Add(TEXT("Metal"));
				Piece(Cyl, nullptr, WAt(P + FVector2D(0.f, 2.f), G + 1.5f), FRotator(90.f, 0.f, 0.f), FVector(1.6f, 1.6f, 1.2f), MSteelIn, false);
				Inst(TEXT("fp_metal_pumpbase"), Cube, MConcIn, WAt(P, G + 0.2f), FRotator::ZeroRotator, FVector(3.f, 4.2f, 0.4f));
			}
			WorkLamp(C + FVector2D(0.f, 1.f), G + 7.4f, MAmber, Warm, 160.f, 20.f);
			// the discharge main out across the ice to the derrick, the suction lines up to the icefall
			Pipeline(C + FVector2D(4.f, 5.f), A0 + FVector2D(-4.f, 5.f), 1.6f, 1.1f, MBlue);
			Pipeline(C + FVector2D(-8.f, 2.f), FVector2D(-247.f, -8.f), 1.3f, 0.8f, MRust);
			Prop(TEXT("utility_box_02"), 0, C + FVector2D(8.2f, -5.f), 90.f, 2.2f, false);
		}
		// the intake derrick in the ice: a steel frame over the bore, a solid machinery deck at its foot
		{
			const FVector2D C = A0 + FVector2D(5.f, 6.f);
			const float G = Lattice(C, 19.f, 5.4f, 1.6f, 0.22f, 3.2f, MYellow, TEXT("fp_metal_derrick"));
			UStaticMeshComponent* Deck = Box(C, G - 0.4f, FVector(5.6f, 5.6f, 2.f), 0.f, MSteel, true);
			if (Deck) Deck->ComponentTags.Add(TEXT("Metal"));
			Box(C, G + 1.6f, FVector(3.f, 3.f, 2.4f), 0.f, MGreen, false);
			Piece(Cyl, nullptr, WAt(C, G + 19.6f), FRotator(0.f, 0.f, 90.f), FVector(2.2f, 2.2f, 0.25f), MSteel, false);
			Piece(Ball, nullptr, WAt(C, G + 20.6f), FRotator::ZeroRotator, FVector(0.5f), MRedLamp, false, false);
			Pillars.Add(FVector2D(C.Y * RD_M, C.X * RD_M));
			// the hole it keeps open: black water, a ring of rime
			if (S) S->Patch(C + FVector2D(5.5f, 0.f), 0.f, 3.4f, 3.4f, 0.06f, MDark, 1.f, true);
		}
		// the pier: a steel jetty from the east shore out onto the ice, a deck too low to pass under, a crane at its end
		{
			const FVector2D P0(-174.f, -11.f), P1(-197.f, -8.f);
			const FVector2D Mid = (P0 + P1) * 0.5f, Dv = (P1 - P0).GetSafeNormal();
			const float Ang = FMath::RadiansToDegrees(FMath::Atan2(Dv.Y, Dv.X)), Len = FVector2D::Distance(P0, P1);
			const float Top = IceZ + 2.6f;
			UStaticMeshComponent* Dk = Solid(WAt(Mid, Top - 0.35f), FVector(5.4f, Len, 0.7f), -Ang, MGrate, true);
			if (Dk) Dk->ComponentTags.Add(TEXT("Metal"));
			// the solid part robots meet: the piles and bracing under the deck
			Solid(WAt(Mid, IceZ + 1.f), FVector(4.6f, Len - 1.f, 2.4f), -Ang, MDark, true)->SetVisibility(false);
			for (float T = 0.f; T <= 1.001f; T += 0.2f)
				for (float Sd : { -1.f, 1.f })
				{
					const FVector2D P = FMath::Lerp(P0, P1, T) + FVector2D(-Dv.Y, Dv.X) * (Sd * 2.3f);
					Rod(TEXT("fp_metal_pile"), MRust, WAt(P, IceZ - 1.f), WAt(P, Top + 1.1f), 0.5f);
					if (T < 0.99f) Rod(TEXT("fp_metal_rail"), MYellow, WAt(P, Top + 1.f), WAt(P + Dv * (Len * 0.2f), Top + 1.f), 0.09f, false);
				}
			// the crane: a slewing jib on a pedestal at the pier head
			const FVector2D Cp = P1 + Dv * -2.5f;
			Piece(Cyl, nullptr, WAt(Cp, Top + 1.6f), FRotator::ZeroRotator, FVector(1.5f, 1.5f, 3.2f), MYellow, true);
			Box(Cp, Top + 3.2f, FVector(2.2f, 3.2f, 2.f), Ang + 30.f, MYellow, false);
			Beam(TEXT("fp_metal_jib"), MYellow, WAt(Cp, Top + 5.f), WAt(Cp + WDir(Ang + 30.f) * 11.f, Top + 9.5f), 0.5f, 0.6f);
			Rod(TEXT("fp_metal_cable"), MSteel, WAt(Cp + WDir(Ang + 30.f) * 11.f, Top + 9.4f), WAt(Cp + WDir(Ang + 30.f) * 11.f, IceZ + 1.2f), 0.05f, false);
			Box(Cp + WDir(Ang + 30.f) * 11.f, IceZ, FVector(1.6f, 1.6f, 1.3f), 20.f, MRust, true);
			WorkLamp(Cp + FVector2D(0.f, 1.2f), Top + 5.6f, MAmber, Warm, 110.f, 18.f);
			Pillars.Add(FVector2D(Mid.Y * RD_M, Mid.X * RD_M));
		}
		// two storage tanks on the north-east shore, ladders and a ring walkway
		for (int32 k = 0; k < 2; ++k)
		{
			const FVector2D P(-176.f - k * 9.5f, 24.f + k * 3.f);
			const float G = Gnd(P);
			UStaticMeshComponent* Tk = Piece(Cyl, nullptr, WAt(P, G + 4.f), FRotator::ZeroRotator, FVector(7.f, 7.f, 8.6f), k ? MRust : MBlue, true);
			if (Tk) Tk->ComponentTags.Add(TEXT("Metal"));
			{ FArenaBlock Bk; Bk.C = FVector2D(P.Y * RD_M, P.X * RD_M); Bk.Half = FVector2D(3.3f, 3.3f) * RD_M; Blocks.Add(Bk); }
			Piece(Cyl, nullptr, WAt(P, G + 8.4f), FRotator::ZeroRotator, FVector(7.3f, 7.3f, 0.2f), MSteel, false);
			Piece(Cyl, nullptr, WAt(P, G + 0.15f), FRotator::ZeroRotator, FVector(8.2f, 8.2f, 0.5f), MConc, false);
			Pillars.Add(FVector2D(P.Y * RD_M, P.X * RD_M));
		}
		Pipeline(FVector2D(-181.f, 21.f), A0 + FVector2D(8.f, 9.f), 1.2f, 0.7f, MRust);
		// an old ice barge frozen in at the north shore, bow up
		{
			const FVector2D Bp = A0 + FVector2D(-10.f, 24.f);
			UStaticMeshComponent* Hull = Solid(WAt(Bp, IceZ + 1.1f), FVector(4.4f, 12.f, 2.6f), -20.f, MRust, true);
			if (Hull) Hull->ComponentTags.Add(TEXT("Metal"));
			Piece(Cube, nullptr, WAt(Bp + WDir(20.f) * 6.6f, IceZ + 2.f), FRotator(16.f, -20.f, 0.f), FVector(3.6f, 3.4f, 2.2f), MRust, false);
			Box(Bp - WDir(20.f) * 3.f, IceZ + 2.4f, FVector(3.2f, 3.4f, 2.4f), 20.f, MCladRed, false);
			Pillars.Add(FVector2D(Bp.Y * RD_M, Bp.X * RD_M));
		}
		// pressure ridges: jagged blue ice shoved up across the basin in three broken lines (hard cover inside the ring)
		struct FRidge { FVector2D A, B; int32 N; };
		for (const FRidge& R : { FRidge{ A0 + FVector2D(-16.f, 2.f), A0 + FVector2D(-8.f, 15.f), 4 }, FRidge{ A0 + FVector2D(2.f, -17.f), A0 + FVector2D(15.f, -9.f), 4 },
			FRidge{ A0 + FVector2D(-12.f, -12.f), A0 + FVector2D(-22.f, -3.f), 3 }, FRidge{ A0 + FVector2D(14.f, 14.f), A0 + FVector2D(22.f, 4.f), 3 } })
			for (int32 k = 0; k < R.N; ++k)
			{
				const FVector2D P = FMath::Lerp(R.A, R.B, (k + 0.5f) / R.N) + FVector2D(Rng.FRandRange(-0.8f, 0.8f), Rng.FRandRange(-0.8f, 0.8f));
				IceAt(P, FVector(Rng.FRandRange(2.6f, 4.2f), Rng.FRandRange(2.2f, 3.4f), Rng.FRandRange(3.f, 5.6f)), Rng.FRandRange(0.f, 180.f), true);
				if (k == 1) Pillars.Add(FVector2D(P.Y * RD_M, P.X * RD_M));
			}
		// the icefall above the basin: seracs standing out of the broken glacier (beyond the wall: scenery)
		for (int32 k = 0; k < 26; ++k)
		{
			const FVector2D P(-254.f - Rng.FRandRange(0.f, 120.f), Rng.FRandRange(-52.f, 56.f));
			if (!OnIcefall(P.X, P.Y)) continue;
			const float Sz = Rng.FRandRange(4.f, 11.f);
			Crag(WAt(P, Gnd(P) + Sz * 0.3f), FVector(Sz, Sz * Rng.FRandRange(0.6f, 1.f), Sz * Rng.FRandRange(1.f, 1.9f)), FRotator(Rng.FRandRange(-8.f, 8.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-8.f, 8.f)), k, MIce, TEXT("fp_ice_serac"));
		}
		// the moraine: boulders dumped along the basin's rim
		for (int32 k = 0; k < 14; ++k)
		{
			const float An = k * 25.7f + Rng.FRandRange(-8.f, 8.f);
			const FVector2D P = A0 + WDir(An) * Rng.FRandRange(GlacierIce + 6.f, GlacierIce + 20.f);
			if (Blocked(P.X, P.Y, 5.f) || TrackDist(P) < 7.f) continue;
			RockAt(P, FVector(Rng.FRandRange(2.4f, 4.6f), Rng.FRandRange(2.f, 3.8f), Rng.FRandRange(2.2f, 4.f)), Rng.FRandRange(0.f, 180.f), true, 1.1f, 0.4f, k % 3 ? MRock : MRockDark);
			Pillars.Add(FVector2D(P.Y * RD_M, P.X * RD_M));
		}
		// marker poles with lamps along the shore road
		for (const FVector2D& P : { FVector2D(-214.f, 36.f), FVector2D(-214.f, -38.f), FVector2D(-186.f, 0.f) })
		{
			const float G = Gnd(P);
			Rod(TEXT("fp_metal_pole"), MSteel, WAt(P, G - 0.4f), WAt(P, G + 6.f), 0.2f);
			WorkLamp(P, G + 6.1f, MAmberBlink, Warm, 60.f, 14.f);
		}
	}

	// =================================================================== B  AVALANCHE RELAY
	{
		const FVector2D C(0.f, 0.f);
		const float Z0 = Gnd(C);
		// the station's vehicle bay, half buried by the slide off the west massif: open to the south
		{
			const FVector2D Bc(-22.f, 20.f);
			const float G = Bay(Bc, 0.f, 20.f, 14.f, 8.4f, MClad, MCladRust, 2 | 4 | 8);
			// a snow cat and stores inside
			UStaticMeshComponent* Cat = Box(Bc + FVector2D(-4.f, 2.f), G, FVector(2.6f, 4.6f, 2.5f), 8.f, MCladRed, true);
			if (Cat) Cat->ComponentTags.Add(TEXT("Metal"));
			Box(Bc + FVector2D(-4.f, 0.9f), G + 2.5f, FVector(2.2f, 2.f, 1.1f), 8.f, MDark, false);
			WorkLamp(Bc + FVector2D(2.f, 1.f), G + 7.6f, MAmber, Warm, 170.f, 20.f);
			// the avalanche: a fan of snow over the bay's west end and roof, splintered trunks and blocks in it
			for (int32 k = 0; k < 9; ++k)
			{
				const FVector2D P = Bc + FVector2D(-12.f - k * 2.6f + Rng.FRandRange(-1.f, 1.f), 6.f + Rng.FRandRange(-9.f, 9.f) + k * 0.8f);
				if (S) S->Drift(WAt(P, Gnd(P) + 0.6f + k * 0.5f), FVector(Rng.FRandRange(7.f, 11.f), Rng.FRandRange(8.f, 13.f), Rng.FRandRange(3.2f, 5.f) + k * 0.5f), Rng.FRandRange(0.f, 180.f));
			}
			if (S) S->Drift(WAt(Bc + FVector2D(-7.f, 3.f), G + 9.f), FVector(11.f, 13.f, 2.6f), 20.f);
			for (int32 k = 0; k < 5; ++k)
			{
				const FVector2D P = Bc + FVector2D(-14.f + Rng.FRandRange(-5.f, 3.f), Rng.FRandRange(-10.f, 6.f));
				Prop(TEXT("dead_tree_trunk"), 0, P, Rng.FRandRange(0.f, 180.f), Rng.FRandRange(2.2f, 3.2f), false, 1.2f);
			}
		}
		// the relay mast: a 40 m lattice tower with drum antennas and red aviation lights, the pass's landmark
		{
			const FVector2D Mc(15.f, -19.f);
			const float G = Lattice(Mc, 40.f, 5.f, 1.1f, 0.24f, 3.4f, MSteel, TEXT("fp_metal_mast"));
			Solid(WAt(Mc, G + 0.5f), FVector(6.f, 6.f, 1.6f), 0.f, MConc, true);
			Solid(WAt(Mc, G + 3.f), FVector(3.6f, 3.6f, 4.f), 0.f, nullptr, true)->SetVisibility(false);
			for (float H : { 20.f, 40.4f })
			{
				Piece(Ball, nullptr, WAt(Mc, G + H), FRotator::ZeroRotator, FVector(0.5f), MRedLamp, false, false);
				Lamp(WAt(Mc, G + H), WHex(TEXT("#ff3020")), 70.f, 20.f);
			}
			for (int32 k = 0; k < 4; ++k)
				Piece(Cyl, nullptr, WAt(Mc + WDir(k * 90.f + 30.f) * 1.5f, G + 30.f + (k % 2) * 4.f), FRotator(90.f, -(k * 90.f + 30.f), 0.f), FVector(2.f, 2.f, 0.5f), MConc, false);
			// guy wires to three anchors
			for (int32 k = 0; k < 3; ++k)
			{
				const FVector2D An = Mc + WDir(k * 120.f + 75.f) * 17.f;
				Rod(TEXT("fp_metal_guy"), MSteel, WAt(An, Gnd(An) + 0.3f), WAt(Mc, G + 27.f), 0.04f, false);
				Box(An, Gnd(An) - 0.3f, FVector(1.3f, 1.3f, 1.f), 0.f, MConc, false);
			}
			Pillars.Add(FVector2D(Mc.Y * RD_M, Mc.X * RD_M));
		}
		// the tracking dish on its drum, tipped over toward the valley
		{
			const FVector2D Dc(27.f, 19.f);
			const float G = Gnd(Dc);
			UStaticMeshComponent* Drum = Piece(Cyl, nullptr, WAt(Dc, G + 2.6f), FRotator::ZeroRotator, FVector(7.f, 7.f, 5.6f), MConc, true);
			(void)Drum;
			{ FArenaBlock Bk; Bk.C = FVector2D(Dc.Y * RD_M, Dc.X * RD_M); Bk.Half = FVector2D(3.4f, 3.4f) * RD_M; Blocks.Add(Bk); }
			Piece(Cyl, nullptr, WAt(Dc, G + 6.6f), FRotator::ZeroRotator, FVector(1.4f, 1.4f, 2.4f), MSteel, false);
			Piece(Ball, nullptr, WAt(Dc + FVector2D(0.8f, 0.6f), G + 9.6f), FRotator(38.f, 215.f, 0.f), FVector(9.5f, 9.5f, 2.2f), MConc, false);
			Rod(TEXT("fp_metal_feed"), MSteel, WAt(Dc + FVector2D(0.8f, 0.6f), G + 9.6f), WAt(Dc + FVector2D(2.6f, 2.6f), G + 12.6f), 0.12f, false);
			Pillars.Add(FVector2D(Dc.Y * RD_M, Dc.X * RD_M));
		}
		// the generator house and its fuel tanks in the south-west yard
		{
			const FVector2D Gc(-31.f, -24.f);
			Building(Gc, 0.f, 9.f, 6.5f, 4.6f, MBrick, MCladRust, 20.f, 3);
			for (float Dz : { -1.8f, 1.8f })
			{
				const FVector2D P = Gc + FVector2D(8.5f, Dz);
				UStaticMeshComponent* Tk = Piece(Cyl, nullptr, WAt(P, Gnd(P) + 1.5f), FRotator(90.f, 90.f, 0.f), FVector(2.2f, 2.2f, 5.f), MRust, true);
				if (Tk) Tk->ComponentTags.Add(TEXT("Metal"));
			}
			{ FArenaBlock Bk; Bk.C = FVector2D(Gc.Y * RD_M, (Gc.X + 8.5f) * RD_M); Bk.Half = FVector2D(2.8f, 2.6f) * RD_M; Blocks.Add(Bk); }
			Pillars.Add(FVector2D(Gc.Y * RD_M, Gc.X * RD_M));
		}
		// blast walls: a broken ring inside the point, open toward the four ways in
		for (int32 k = 0; k < 8; ++k)
		{
			if (k == 0 || k == 4) continue; // the ramps' line
			const float A = k * 45.f + 22.f;
			BlastWall(C + WDir(A) * 10.5f, A + 90.f, 4.6f, (k % 2) ? 2.f : 2.7f, 620.f);
		}
		// yard walls: an L toward the north-east, a baffle before the adit's mouth, another before the chimney's
		BlastWall(FVector2D(34.f, -32.f), 0.f, 9.f, 3.2f, 900.f);
		BlastWall(FVector2D(38.2f, -27.8f), 90.f, 8.f, 3.2f, 900.f);
		BlastWall(FVector2D(44.f, 3.f), 78.f, 10.f, 3.4f, 900.f);
		BlastWall(FVector2D(-45.f, -4.f), 100.f, 10.f, 3.4f, 900.f);
		// cable trays and junction boxes between the buildings
		Pipeline(FVector2D(-12.f, 16.f), FVector2D(12.f, -16.f), 3.4f, 0.3f, MSteel);
		Prop(TEXT("utility_box_02"), 0, FVector2D(8.f, -12.f), 30.f, 2.2f, false);
		Prop(TEXT("concrete_road_barrier_02"), 0, FVector2D(-6.f, -40.f), 0.f, 2.4f, true);
		Prop(TEXT("concrete_road_barrier_02"), 0, FVector2D(6.f, 40.f), 0.f, 2.4f, true);
		// floodlight on the bay's corner, sweeping the point
		WorkLamp(FVector2D(-11.f, 13.f), Z0 + 8.6f, MWhiteLamp, WHex(TEXT("#eef4ff")), 220.f, 30.f);
		// rocks left on the plateau by old slides
		for (int32 k = 0; k < 9; ++k)
		{
			const FVector2D P(Rng.FRandRange(-54.f, 54.f), Rng.FRandRange(-50.f, 50.f));
			if (P.Size() < 20.f || Blocked(P.X, P.Y, 5.f) || TrackDist(P) < 6.f || FMath::Abs(P.X + 22.f) < 14.f && FMath::Abs(P.Y - 20.f) < 12.f) continue;
			RockAt(P, FVector(Rng.FRandRange(2.4f, 4.4f), Rng.FRandRange(2.2f, 3.8f), Rng.FRandRange(2.4f, 4.2f)), Rng.FRandRange(0.f, 180.f), true, 1.1f, 0.4f);
			Pillars.Add(FVector2D(P.Y * RD_M, P.X * RD_M));
		}
	}

	// =================================================================== C  OLD MINE
	{
		const FVector2D C(MineX, 0.f);
		// the funicular's lower terminal: a robot bay over the track's foot, the winch house on its north side
		{
			const FVector2D Tc(214.f, 26.f);
			const float G = Bay(Tc, 0.f, 22.f, 14.f, 8.6f, MCladRust, MCladRust, 2 | 8);
			Building(Tc + FVector2D(2.f, 12.f), 0.f, 12.f, 6.f, 5.f, MBrick, MCladRust, 24.f, 5);
			// the winding drum, the car it hauled
			Piece(Cyl, nullptr, WAt(Tc + FVector2D(7.f, 3.f), G + 2.2f), FRotator(90.f, 0.f, 0.f), FVector(3.6f, 3.6f, 2.2f), MSteelIn, true);
			{ FArenaBlock Bk; Bk.C = FVector2D(Tc.Y + 3.f, Tc.X + 7.f) * RD_M; Bk.Half = FVector2D(1.3f, 2.f) * RD_M; Blocks.Add(Bk); }
			UStaticMeshComponent* Car = Solid(WAt(Tc + FVector2D(-5.f, -1.f), G + 1.9f), FVector(3.2f, 7.4f, 3.2f), -12.f, MCladRed, true);
			if (Car) { Car->ComponentTags.Add(TEXT("Metal")); Breakable(Car, 1200.f, {}); }
			Piece(Cube, nullptr, WAt(Tc + FVector2D(-5.f, -1.f), G + 2.5f), WYaw(12.f), FVector(3.25f, 5.f, 0.9f), MDark, false);
			WorkLamp(Tc + FVector2D(0.f, -2.f), G + 7.8f, MAmber, Warm, 170.f, 22.f);
			// the incline: rails on trestles from the terminal up the east massif's face, a car derailed half way
			const FVector P0 = WAt(Tc + FVector2D(-10.f, 0.f), G + 1.f), P1 = WAt(150.f, 30.f, Gnd(FVector2D(150.f, 30.f)) + 2.f);
			for (float Sd : { -0.9f, 0.9f })
				Beam(TEXT("fp_metal_incline"), MRust, P0 + FVector(Sd * 100.f, 0.f, 0.f), P1 + FVector(Sd * 100.f, 0.f, 0.f), 0.16f, 0.2f);
			for (float T = 0.f; T <= 1.f; T += 0.045f)
			{
				const FVector P = FMath::Lerp(P0, P1, T);
				Inst(TEXT("fp_timber_tie"), Cube, MTimber, P - FVector(0, 0, 14.f), FRotator::ZeroRotator, FVector(2.6f, 0.26f, 0.2f), false, false);
				const float Gz = FRobotGround::Z(P.X, P.Y);
				if (P.Z - Gz > 180.f && FMath::Fmod(T, 0.09f) < 0.045f)
					for (float Sd : { -1.f, 1.f }) Rod(TEXT("fp_timber_trestle"), MTimber, FVector(P.X + Sd * 100.f, P.Y, Gz - 50.f), FVector(P.X + Sd * 70.f, P.Y, P.Z - 20.f), 0.32f);
			}
			const FVector Pc = FMath::Lerp(P0, P1, 0.55f);
			Piece(Cube, nullptr, Pc + FVector(120.f, 0.f, 150.f), FRotator(-40.f, 90.f, 24.f), FVector(3.f, 6.4f, 3.f), MCladRed, true);
		}
		// the headframe over the shaft: a steel tower with the winding wheels, a back stay, the collar house
		{
			const FVector2D Hf(214.f, -9.f);
			const float G = Lattice(Hf, 23.f, 6.f, 2.6f, 0.3f, 3.8f, MRust, TEXT("fp_metal_headframe"));
			UStaticMeshComponent* Collar = Solid(WAt(Hf, G + 1.6f), FVector(6.4f, 6.4f, 3.6f), 0.f, MConc, true);
			(void)Collar;
			for (float Sd : { -0.9f, 0.9f })
				Piece(Cyl, nullptr, WAt(Hf + FVector2D(0.f, Sd), G + 24.f), FRotator(0.f, 90.f, 90.f), FVector(4.2f, 4.2f, 0.3f), MSteel, false);
			Beam(TEXT("fp_metal_stay"), MRust, WAt(Hf + FVector2D(-13.f, 0.f), Gnd(Hf + FVector2D(-13.f, 0.f))), WAt(Hf, G + 22.f), 0.4f, 0.5f);
			Rod(TEXT("fp_metal_cable"), MSteel, WAt(Hf + FVector2D(-13.f, 0.f), Gnd(Hf + FVector2D(-13.f, 0.f)) + 1.f), WAt(Hf, G + 24.5f), 0.05f, false);
			Piece(Ball, nullptr, WAt(Hf, G + 26.4f), FRotator::ZeroRotator, FVector(0.5f), MRedLamp, false, false);
			Lamp(WAt(Hf, G + 12.f), Warm, 150.f, 26.f);
			Pillars.Add(FVector2D(Hf.Y * RD_M, Hf.X * RD_M));
		}
		// the crusher: a rusted box on legs with a feed hopper, a conveyor up to it from the ore shed
		{
			const FVector2D Cr(195.f, 11.f);
			const float G = Gnd(Cr);
			UStaticMeshComponent* Bx = Solid(WAt(Cr, G + 3.f), FVector(5.f, 6.f, 6.f), 0.f, MRust, true);
			if (Bx) Bx->ComponentTags.Add(TEXT("Metal"));
			// the feed hopper: a wider steel box over the jaws, a grizzly of bars across its mouth
			Box(Cr, G + 6.f, FVector(6.4f, 7.4f, 2.2f), 0.f, MRust, false);
			Box(Cr, G + 8.2f, FVector(7.f, 8.f, 0.3f), 0.f, MGrate, false);
			// its frame: columns at the corners, girts round it, an inspection walkway with a rail and a ladder
			for (float Sx : { -1.f, 1.f }) for (float Sz : { -1.f, 1.f })
				Inst(TEXT("fp_metal_crcol"), Cube, MSteel, WAt(Cr + FVector2D(Sx * 2.6f, Sz * 3.1f), G + 4.2f), FRotator::ZeroRotator, FVector(0.4f, 0.4f, 8.4f));
			for (float Hh : { 2.f, 4.f, 6.f })
				for (float Sz : { -1.f, 1.f })
				{
					Inst(TEXT("fp_metal_crgirt"), Cube, MSteel, WAt(Cr + FVector2D(0.f, Sz * 3.12f), G + Hh), FRotator::ZeroRotator, FVector(0.2f, 5.4f, 0.22f), false, false);
					Inst(TEXT("fp_metal_crgirt"), Cube, MSteel, WAt(Cr + FVector2D(Sz * 2.62f, 0.f), G + Hh), FRotator::ZeroRotator, FVector(6.4f, 0.2f, 0.22f), false, false);
				}
			Box(Cr + FVector2D(0.f, -3.9f), G + 5.9f, FVector(6.2f, 1.4f, 0.14f), 90.f, MGrate, false);
			Rod(TEXT("fp_metal_rail"), MYellow, WAt(Cr + FVector2D(-3.f, -4.5f), G + 7.f), WAt(Cr + FVector2D(3.f, -4.5f), G + 7.f), 0.08f, false);
			for (float Lx : { -0.3f, 0.3f }) Rod(TEXT("fp_metal_rail"), MYellow, WAt(Cr + FVector2D(2.6f + Lx, -4.4f), G), WAt(Cr + FVector2D(2.6f + Lx, -4.4f), G + 6.f), 0.07f, false);
			// the discharge chute down to the cart road
			Piece(Cube, nullptr, WAt(Cr + FVector2D(0.f, -4.6f), G + 1.6f), FRotator(0.f, 0.f, 32.f), FVector(4.f, 1.6f, 0.2f), MSteel, false);
			Beam(TEXT("fp_metal_conveyor"), MGreen, WAt(FVector2D(188.f, -18.f), Gnd(FVector2D(188.f, -18.f)) + 2.f), WAt(Cr, G + 8.4f), 1.6f, 0.5f);
			for (float T : { 0.3f, 0.65f })
			{
				const FVector2D P = FMath::Lerp(FVector2D(188.f, -18.f), Cr, T);
				Rod(TEXT("fp_metal_convleg"), MSteel, WAt(P, Gnd(P) - 0.3f), WAt(P, Gnd(P) + 2.f + 6.4f * T), 0.24f);
			}
			Pillars.Add(FVector2D(Cr.Y * RD_M, Cr.X * RD_M));
		}
		// the ore shed: an open bay with bins
		{
			const FVector2D Sc(186.f, -24.f);
			const float G = Bay(Sc, 0.f, 16.f, 12.f, 7.6f, MCladRust, MCladRust, 1 | 4);
			for (float Dx : { -4.f, 3.f })
				if (UProceduralMeshComponent* Ore = RockAt(Sc + FVector2D(Dx, -2.f), FVector(4.2f, 3.4f, 2.4f), Dx * 20.f, true, 0.7f, 0.3f, MOre)) (void)Ore;
			WorkLamp(Sc + FVector2D(0.f, 2.f), G + 6.9f, MAmber, Warm, 140.f, 18.f);
		}
		// the mine office by the south road
		Building(FVector2D(230.f, -28.f), 90.f, 11.f, 7.f, 5.f, MBrick, MClad, 22.f, 7);
		// rails from the adit across the yard and up the loading ramp to the viaduct, sleepers, ore carts
		{
			const TArray<FVector2D> Line = { FVector2D(150.f, 0.f), FVector2D(176.f, 1.f), FVector2D(206.f, 3.f), FVector2D(232.f, 4.f), FVector2D(256.f, 4.f) };
			for (int32 i = 0; i + 1 < Line.Num(); ++i)
			{
				const FVector2D A = Line[i], B = Line[i + 1], Dv = (B - A).GetSafeNormal(), Sd(-Dv.Y, Dv.X);
				const float Len = FVector2D::Distance(A, B);
				for (float T = 0.f; T < Len; T += 0.9f)
				{
					const FVector2D P = A + Dv * T;
					Inst(TEXT("fp_timber_sleeper"), Cube, MTimber, WAt(P, Gnd(P) + 0.06f), WYaw(FMath::RadiansToDegrees(FMath::Atan2(Dv.Y, Dv.X)) + 90.f), FVector(0.24f, 2.f, 0.14f), false, false);
				}
				for (float Off : { -0.75f, 0.75f })
					for (float T = 0.f; T < Len; T += 4.f)
					{
						const FVector2D P = A + Dv * T + Sd * Off, Q = A + Dv * FMath::Min(T + 4.f, Len) + Sd * Off;
						Rod(TEXT("fp_metal_rail"), MSteel, WAt(P, Gnd(P) + 0.18f), WAt(Q, Gnd(Q) + 0.18f), 0.09f, false);
					}
			}
			for (const FVector2D& P : { FVector2D(184.f, 1.4f), FVector2D(199.f, 2.5f), FVector2D(222.f, 3.8f) })
			{
				const float Z = Gnd(P);
				if (UStaticMeshComponent* Cart = Solid(WAt(P, Z + 0.95f), FVector(1.7f, 2.6f, 1.3f), 0.f, MRust, true))
				{
					Cart->ComponentTags.Add(TEXT("Metal"));
					UProceduralMeshComponent* Load = Rock(WAt(P, Z + 0.9f), FVector(2.2f, 1.4f, 1.3f), 0.f, int32(P.X), false, 0.6f);
					if (Load) Load->SetMaterial(0, MOre);
					Breakable(Cart, 600.f, {});
				}
				for (float Sx : { -0.85f, 0.85f }) for (float Sz : { -0.75f, 0.75f })
					Inst(TEXT("fp_metal_wheel"), Cyl, MSteel, WAt(P + FVector2D(Sx, Sz), Z + 0.3f), FRotator(90.f, 0.f, 0.f), FVector(0.5f, 0.5f, 0.12f));
			}
		}
		// the loading ramp's retaining walls and the buffer stop at its head
		for (float Sd : { -1.f, 1.f })
			for (float X = 232.f; X < 254.f; X += 6.f)
			{
				const FVector2D P(X + 3.f, 4.f + Sd * 9.5f);
				Box(P, Gnd(P) - 2.f, FVector(1.f, 6.2f, 3.2f), 0.f, MConc, false);
			}
		BlastWall(FVector2D(246.f, 11.5f), 0.f, 7.f, 2.2f, 700.f);
		BlastWall(FVector2D(240.f, -3.6f), 0.f, 6.f, 2.2f, 700.f);
		// the compressor and its receivers by the crusher, drums, a storage cart
		{
			const FVector2D P(186.f, 20.f);
			UStaticMeshComponent* Cm = Solid(WAt(P, Gnd(P) + 1.3f), FVector(2.6f, 4.4f, 2.6f), 30.f, MBlue, true);
			if (Cm) Cm->ComponentTags.Add(TEXT("Metal"));
			for (float D : { 3.4f, 5.2f })
				Piece(Cyl, nullptr, WAt(P + WDir(-60.f) * D, Gnd(P) + 2.f), FRotator::ZeroRotator, FVector(1.4f, 1.4f, 4.f), MRust, true);
			Prop(TEXT("industrial_storage_cart"), 0, FVector2D(202.f, -14.f), 40.f, 2.f, true);
			Prop(TEXT("propane_tank"), 0, FVector2D(224.f, 16.f), 0.f, 2.f, false);
		}
		// ore heaps and timber stacks round the yard
		for (int32 k = 0; k < 5; ++k)
		{
			const FVector2D P = C + WDir(k * 72.f + 30.f) * Rng.FRandRange(21.f, 30.f);
			if (Blocked(P.X, P.Y, 4.f) || TrackDist(P) < 6.f || Shelter(P) > 0.5f) continue;
			RockAt(P, FVector(4.4f, 3.6f, 2.4f), k * 47.f, true, 0.7f, 0.3f, MOre);
			Pillars.Add(FVector2D(P.Y * RD_M, P.X * RD_M));
		}
		for (int32 Row = 0; Row < 3; ++Row)
			for (int32 k = 0; k < 4 - Row; ++k)
			{
				const FVector2D Lp = C + FVector2D(-22.f, 18.f + (k - (3 - Row) * 0.5f) * 0.5f);
				Inst(TEXT("fp_timber_log"), Cyl, MTimber, WAt(Lp, Gnd(Lp) + 0.25f + Row * 0.42f), FRotator(0.f, 0.f, 90.f), FVector(0.48f, 0.48f, 4.2f), true);
			}
		// power poles along the south road with sagging lines
		{
			FVector Prev = FVector::ZeroVector;
			for (int32 k = 0; k < 5; ++k)
			{
				const FVector2D P(238.f - k * 3.f, -44.f - k * 22.f);
				if (Blocked(P.X, P.Y, 2.f)) continue;
				const float G = Gnd(P);
				Rod(TEXT("fp_timber_pole"), MTimber, WAt(P, G - 0.5f), WAt(P, G + 9.f), 0.3f);
				Beam(TEXT("fp_timber_arm"), MTimber, WAt(P + FVector2D(-1.2f, 0.f), G + 8.4f), WAt(P + FVector2D(1.2f, 0.f), G + 8.4f), 0.14f, 0.14f, false);
				const FVector Top = WAt(P, G + 8.5f);
				if (!Prev.IsZero())
				{
					const FVector Mid = (Prev + Top) * 0.5f - FVector(0, 0, 110.f);
					Rod(TEXT("fp_metal_wire"), MDark, Prev, Mid, 0.03f, false); Rod(TEXT("fp_metal_wire"), MDark, Mid, Top, 0.03f, false);
				}
				Prev = Top;
			}
		}
	}

	// =================================================================== the adit: a roofed gallery through the east massif
	{
		const TArray<FVector2D> Line = { FVector2D(152.f, 0.f), FVector2D(128.f, -28.f), FVector2D(98.f, 28.f), FVector2D(74.f, -2.f), FVector2D(58.f, 0.f) };
		const float Clear = 10.f, PortalHalf = 11.f;
		for (int32 i = 0; i + 1 < Line.Num(); ++i)
		{
			const FVector2D A = Line[i], B = Line[i + 1], Dv = (B - A).GetSafeNormal(), Sd(-Dv.Y, Dv.X);
			const float Len = FVector2D::Distance(A, B), Ang = FMath::RadiansToDegrees(FMath::Atan2(Dv.Y, Dv.X));
			// the rock roof: thick slabs of dry rock over the gallery, overlapping at the bends, rough above
			const FVector2D Mid = (A + B) * 0.5f;
			float Gm = FMath::Max(Gnd(A), Gnd(B));
			for(int32 K=1;K<16;++K)Gm=FMath::Max(Gm,Gnd(FMath::Lerp(A,B,K/16.f)));
			Piece(Cube, nullptr, WAt(Mid, Gm + Clear + 3.f), WYaw(Ang, 0.f) + FRotator(0.f, 0.f, 0.f), FVector(PortalHalf * 2.f + 9.f, Len + 14.f, 6.f), MRockDry, true, true);
			for (int32 k = 0; k < 5; ++k)
			{
				const FVector2D P = A + Dv * (Len * (k + 0.5f) / 5.f) + Sd * Rng.FRandRange(-3.f, 3.f);
				Crag(WAt(P, Gm + Clear + 8.f), FVector(Rng.FRandRange(14.f, 20.f), Rng.FRandRange(12.f, 18.f), Rng.FRandRange(8.f, 13.f)), FRotator(0.f, Rng.FRandRange(0.f, 360.f), 0.f), k + i * 3, MRock);
			}
			// timber sets every 5 m: posts, a cap, lagging boards over it; amber emergency lamps on every third
			int32 SetN = 0;
			for (float T = 2.f; T < Len - 1.f; T += 5.f, ++SetN)
			{
				const FVector2D P = A + Dv * T;
				const float G = Gnd(P);
				for (float Sx : { -1.f, 1.f })
					Inst(TEXT("fp_timber_post"), Cube, MTimberIn, WAt(P + Sd * (Sx * (PortalHalf - 0.5f)), G + Clear * 0.5f - 0.3f), WYaw(Ang), FVector(0.5f, 0.5f, Clear), false, false);
				Inst(TEXT("fp_timber_cap"), Cube, MTimberIn, WAt(P, G + Clear - 0.2f), WYaw(Ang), FVector(PortalHalf * 2.f + 0.4f, 0.55f, 0.55f), false, false);
				if (SetN % 3 == 1)
				{
					Inst(TEXT("fp_lamp_adit"), Ball, MAmber, WAt(P + Sd * (PortalHalf - 1.1f), G + Clear - 1.f), FRotator::ZeroRotator, FVector(0.35f, 0.35f, 0.3f), false, false);
					Lamp(WAt(P + Sd * (PortalHalf - 1.6f), G + Clear - 1.4f), WHex(TEXT("#ff8a2a")), 150.f, 17.f);
				}
			}
			// the old air main along one wall
			Rod(TEXT("fp_metal_airmain"), MRust, WAt(A + Sd * (PortalHalf - 0.9f), Gnd(A) + 5.6f), WAt(B + Sd * (PortalHalf - 0.9f), Gnd(B) + 5.6f), 0.5f, false);
		}
		// the portals: a concrete frame with a timber lintel at each end, a blinking amber beacon over it
		for (const FVector2D& P : { FVector2D(153.5f, 0.f), FVector2D(57.f, 0.f) })
		{
			const float G = Gnd(P);
			for (float Sz : { -1.f, 1.f })
				Box(P + FVector2D(0.f, Sz * (PortalHalf + 0.6f)), G - 0.5f, FVector(2.4f, 2.f, Clear + 1.4f), 90.f, MConc, true);
			Over(P, G + Clear + 0.2f, FVector(2.6f, PortalHalf * 2.f + 3.6f, 1.8f), 90.f, MConc);
			Piece(Ball, nullptr, WAt(P + FVector2D(P.X > 100.f ? 1.4f : -1.4f, 0.f), G + Clear + 2.4f), FRotator::ZeroRotator, FVector(0.6f), MAmberBlink, false, false);
			Lamp(WAt(P + FVector2D(P.X > 100.f ? 3.f : -3.f, 0.f), G + Clear), Warm, 130.f, 18.f);
		}
	}

	// =================================================================== the ice chimney: blue walls, icicles, a frozen fall
	for (int32 k = 0; k < 16; ++k)
	{
		const FVector2D P(-150.f + k * 5.8f + Rng.FRandRange(-1.f, 1.f), 0.f);
		// find the corridor's wall beside this station and hang ice on it
		for (float Sd : { -1.f, 1.f })
		{
			FVector2D Q = P;
			float Best = 1e9f;
			for (float Z = -30.f; Z <= 30.f; Z += 1.f)
			{
				const float D = FMath::Abs(ChimneyDist(FVector2D(P.X, Z)) - (ChimneyHalf + 1.5f));
				if (D < Best && (Sd > 0.f ? Z > 0.f || ChimneyDist(FVector2D(P.X, Z - 3.f)) < ChimneyDist(FVector2D(P.X, Z)) : true)) { Best = D; Q = FVector2D(P.X, Z); }
			}
			if (Best > 1.5f || RockDepth(Q.X, Q.Y) < 0.5f) continue;
			const float Sz = Rng.FRandRange(4.f, 7.f);
			Crag(WAt(Q, Gnd(Q) + Rng.FRandRange(-1.f, 3.f)), FVector(Sz * 0.8f, Sz * 0.7f, Sz * Rng.FRandRange(1.6f, 2.6f)), FRotator(0.f, Rng.FRandRange(0.f, 360.f), 0.f), k * 2 + (Sd > 0.f), MIce, TEXT("fp_ice_wall"));
		}
	}

	// =================================================================== the broken viaduct over the gorge
	{
		const FVector2D V0(254.f, 4.f), V1(436.f, 26.f);
		const FVector2D Dv = (V1 - V0).GetSafeNormal(), Sd(-Dv.Y, Dv.X);
		const float Ang = FMath::RadiansToDegrees(FMath::Atan2(Dv.Y, Dv.X)), Total = FVector2D::Distance(V0, V1);
		const float Deck = MineH + 5.5f + 0.4f;
		const int32 Spans = 6;
		const float SpanL = Total / Spans;
		// piers: tapered concrete from the gorge's floor to the deck; the fourth is broken off half way up
		for (int32 i = 0; i <= Spans; ++i)
		{
			const FVector2D P = V0 + Dv * (SpanL * i);
			const float G = Gnd(P);
			const bool bBroken = i == 4;
			const float Top = bBroken ? FMath::Lerp(G, Deck, 0.45f) : Deck - 3.6f;
			if (Top - G < 3.f) { Box(P, G - 2.f, FVector(8.f, 5.f, FMath::Max(2.f, Deck - 3.6f - G + 2.f)), Ang, MConc, false); continue; }
			const int32 Lifts = FMath::Max(1, FMath::CeilToInt((Top - G) / 14.f));
			for (int32 l = 0; l < Lifts; ++l)
			{
				const float H0 = G - 2.f + (Top - G + 2.f) * l / Lifts, H1 = G - 2.f + (Top - G + 2.f) * (l + 1) / Lifts;
				const float W = FMath::Lerp(9.f, 5.4f, float(l) / Lifts);
				Piece(Cube, nullptr, WAt(P, (H0 + H1) * 0.5f), WYaw(Ang), FVector(W, W * 0.55f, H1 - H0 + 0.3f), MConc, true, true);
				Inst(TEXT("fp_concrete_band"), Cube, MConc, WAt(P, H1), WYaw(Ang), FVector(W + 0.5f, W * 0.55f + 0.5f, 0.5f));
			}
			if (bBroken)
			{
				// the snapped shaft: rebar, a block hanging
				Crag(WAt(P, Top + 1.f), FVector(6.f, 4.f, 4.f), FRotator(12.f, Ang, 8.f), 3, MConc, TEXT("fp_concrete_break"));
				for (int32 k = 0; k < 6; ++k) Rod(TEXT("fp_metal_rebar"), MRust, WAt(P + Sd * (k - 2.5f) * 0.7f, Top), WAt(P + Sd * (k - 2.5f) * 0.7f + Dv * Rng.FRandRange(-1.f, 1.f), Top + Rng.FRandRange(2.f, 4.f)), 0.06f, false);
			}
			else
				Piece(Cube, nullptr, WAt(P, Deck - 2.8f), WYaw(Ang), FVector(9.4f, 4.f, 1.6f), MConc, true, true);
		}
		// spans: a steel deck truss; the two over the broken pier are down, one still hanging from its bearing
		auto Span = [&](const FVector& A, const FVector& B, bool bRails)
		{
			const FVector Along = (B - A).GetSafeNormal(), Side = FVector::CrossProduct(FVector::UpVector, Along).GetSafeNormal(), Up = FVector::CrossProduct(Along, Side);
			const float L = FVector::Dist(A, B);
			const int32 Panels = 6;
			for (float Sx : { -1.f, 1.f })
			{
				const FVector O = Side * (Sx * 330.f);
				Beam(TEXT("fp_metal_chord"), MRust, A + O, B + O, 0.5f, 0.6f);
				Beam(TEXT("fp_metal_chord"), MRust, A + O - Up * 330.f, B + O - Up * 330.f, 0.5f, 0.6f);
				for (int32 p = 0; p < Panels; ++p)
				{
					const FVector P0 = A + Along * (L * p / Panels) + O, P1 = A + Along * (L * (p + 1) / Panels) + O;
					Beam(TEXT("fp_metal_web"), MRust, (p % 2 ? P0 : P0 - Up * 330.f), (p % 2 ? P1 - Up * 330.f : P1), 0.3f, 0.3f, false);
					Beam(TEXT("fp_metal_web"), MRust, P0, P0 - Up * 330.f, 0.26f, 0.26f, false);
				}
			}
			// the deck plate (shots and sight stop on it), cross girders, rails
			Piece(Cube, nullptr, (A + B) * 0.5f + Up * 20.f, FRotationMatrix::MakeFromXZ(Along, Up).Rotator(), FVector(L / 100.f, 7.4f, 0.4f), MGrate, true, true);
			for (int32 p = 0; p <= Panels; ++p)
				Beam(TEXT("fp_metal_cross"), MRust, A + Along * (L * p / Panels) - Side * 330.f - Up * 330.f, A + Along * (L * p / Panels) + Side * 330.f - Up * 330.f, 0.3f, 0.3f, false);
			if (bRails) for (float Sx : { -75.f, 75.f }) Beam(TEXT("fp_metal_vrail"), MSteel, A + Side * Sx + Up * 50.f, B + Side * Sx + Up * 50.f, 0.1f, 0.14f, false);
		};
		for (int32 i = 0; i < Spans; ++i)
		{
			const FVector A = WAt(V0 + Dv * (SpanL * i), Deck), B = WAt(V0 + Dv * (SpanL * (i + 1)), Deck);
			if (i == 3)
			{
				// hanging from the third pier, its far end down in the gorge
				Span(A, A + (B - A).GetSafeNormal2D() * (SpanL * 100.f * 0.62f) - FVector(0, 0, SpanL * 100.f * 0.78f), true);
				continue;
			}
			if (i == 4)
			{
				// lying on the gorge's floor
				const FVector2D P = V0 + Dv * (SpanL * 4.4f) + Sd * 9.f;
				const float G = Gnd(P);
				Span(WAt(P - Dv * (SpanL * 0.5f), G + 5.f), WAt(P + Dv * (SpanL * 0.45f) + Sd * 6.f, Gnd(P + Dv * (SpanL * 0.45f) + Sd * 6.f) + 3.f), false);
				continue;
			}
			Span(A, B, true);
		}
		// the ore train that stopped short of the break: a diesel and two wagons, the third over the edge
		{
			const FVector2D Lp = V0 + Dv * (SpanL * 1.5f);
			Piece(Cube, nullptr, WAt(Lp, Deck + 2.3f), WYaw(Ang), FVector(3.f, 9.f, 3.2f), MYellow, true);
			Piece(Cube, nullptr, WAt(Lp - Dv * 2.6f, Deck + 4.3f), WYaw(Ang), FVector(2.8f, 3.2f, 1.4f), MYellow, false);
			Piece(Cube, nullptr, WAt(Lp - Dv * 2.6f, Deck + 4.4f), WYaw(Ang), FVector(2.85f, 2.4f, 0.8f), MDark, false);
			for (int32 k = 1; k <= 2; ++k)
			{
				const FVector2D Wp = Lp + Dv * (k * 8.4f + 1.f);
				Piece(Cube, nullptr, WAt(Wp, Deck + 1.9f), WYaw(Ang), FVector(2.8f, 7.f, 2.2f), MRust, true);
				Crag(WAt(Wp, Deck + 3.2f), FVector(2.4f, 6.f, 1.4f), WYaw(Ang), k, MOre, TEXT("fp_rockore_load"));
			}
			const FVector2D Fp = V0 + Dv * (SpanL * 3.3f) - Sd * 7.f;
			Piece(Cube, nullptr, WAt(Fp, Gnd(Fp) + 2.f), FRotator(34.f, -Ang + 25.f, 58.f), FVector(2.8f, 7.f, 2.2f), MRust, true);
			// a headlamp still burning on the locomotive
			Piece(Ball, nullptr, WAt(Lp + Dv * 4.6f, Deck + 3.f), FRotator::ZeroRotator, FVector(0.5f), MAmber, false, false);
			Lamp(WAt(Lp + Dv * 6.f, Deck + 3.f), Warm, 200.f, 30.f);
		}
		// the far portal: a tunnel mouth in the far wall where the line went on
		{
			const FVector2D P = V1 + Dv * 4.f;
			const float G = Gnd(P);
			Piece(Cube, nullptr, WAt(P, FMath::Max(G, Deck) + 4.f), WYaw(Ang), FVector(13.f, 6.f, 13.f), MConc, true);
			Piece(Cube, nullptr, WAt(P - Dv * 2.9f, Deck + 3.4f), WYaw(Ang), FVector(7.f, 0.6f, 6.6f), MDark, false, false);
		}
		// the abutment on our side: wing walls either side of the track at the gorge's lip
		for (float Sx : { -1.f, 1.f })
			Box(V0 + Sd * (Sx * 5.6f) - Dv * 1.f, Deck - 7.f, FVector(1.4f, 9.f, 8.2f), Ang, MConc, false);
	}

	// =================================================================== the bases
	for (int32 b = 0; b < 2; ++b)
	{
		const float Sg = b ? 1.f : -1.f;
		const FVector2D C(0.f, Sg * Spawn);
		const float Z0 = Gnd(C);
		// the hangar: an arched shed against the cirque wall behind the yard, its door toward the field
		const FVector2D Hp(0.f, Sg * (Spawn + 19.f));
		const float Hz = Gnd(C);
		UStaticMeshComponent* Arch = Piece(Cyl, nullptr, WAt(Hp, Hz), FRotator(90.f, 0.f, 0.f), FVector(15.f, 18.f, 13.f), MClad, true);
		if (Arch) Arch->ComponentTags.Add(TEXT("Metal"));
		{ FArenaBlock Bk; Bk.C = FVector2D(Hp.Y * RD_M, Hp.X * RD_M); Bk.Half = FVector2D(6.5f, 9.f) * RD_M; Blocks.Add(Bk); }
		Footprint(Hp, 0.f, 18.f, 13.f);
		const FVector2D Door = Hp - FVector2D(0.f, Sg * 6.55f);
		Piece(Cube, nullptr, WAt(Door, Hz + 2.9f), FRotator::ZeroRotator, FVector(0.25f, 11.f, 5.8f), MSteel, false);
		for (float X = -4.5f; X <= 4.6f; X += 1.5f)
			Inst(TEXT("fp_metal_doorrib"), Cube, MSteel, WAt(Door - FVector2D(-X, Sg * 0.16f), Hz + 2.9f), FRotator::ZeroRotator, FVector(0.08f, 0.12f, 5.6f), false, false);
		GlowShape(Cube, WAt(Door - FVector2D(0.f, Sg * 0.2f), Hz + 6.1f), FVector(0.06f, 9.f, 0.18f), TeamCol[b], 3.f);
		// blast walls across the front of the yard with gaps for the three ways out, the shop's own screen
		for (float X : { -24.f, 24.f })
			BlastWall(FVector2D(X, Sg * (Spawn - 23.f)), 0.f, 9.f, 2.6f, 800.f);
		const FVector2D Sh = Shop(b);
		BlastWall(Sh + FVector2D(b==0?14.f:-14.f, -Sg*13.f), 0.f, 10.f, 3.4f, 1200.f);
		// (the rock fin beside the shop screens its outer side)
		// two floodlight masts aimed into the yard
		for (float Sx : { -1.f, 1.f })
		{
			const FVector2D Mp(Sx * 24.f, Sg * (Spawn + 8.f));
			const float Mz = Gnd(Mp);
			Rod(TEXT("fp_metal_flood"), MSteel, WAt(Mp, Mz - 0.4f), WAt(Mp, Mz + 12.f), 0.36f);
			Solid(WAt(Mp, Mz + 1.f), FVector(0.8f, 0.8f, 2.f), 0.f, nullptr, true)->SetVisibility(false);
			const FVector Head = WAt(Mp, Mz + 12.2f);
			const FVector Aim = WAt(C, Z0) - Head;
			const FRotator Rot = Aim.Rotation();
			Piece(Cube, nullptr, Head, Rot, FVector(0.4f, 2.2f, 1.f), MSteel, false);
			Piece(Cube, nullptr, Head + Rot.Vector() * 22.f, Rot, FVector(0.05f, 2.f, 0.85f), MWhiteLamp, false, false);
			if (Sx > 0.f)
			{
				USpotLightComponent* L = NewObject<USpotLightComponent>(this);
				L->SetMobility(EComponentMobility::Movable);
				L->SetupAttachment(RootComponent);
				L->SetWorldLocationAndRotation(Head + Rot.Vector() * 40.f, Rot);
				L->SetIntensityUnits(ELightUnits::Candelas);
				L->SetIntensity(5.f * FMath::Square(Aim.Size() / RD_M));
				L->SetLightColor(WHex(TEXT("#eef4ff")));
				L->SetAttenuationRadius(Aim.Size() * 2.2f);
				L->SetOuterConeAngle(44.f);
				L->SetInnerConeAngle(24.f);
				L->SetSourceRadius(80.f);
				L->SetCastShadows(false);
				L->SetVolumetricScatteringIntensity(2.f);
				L->RegisterComponent();
			}
		}
		// fuel bowser and stores beside the hangar
		Prop(TEXT("concrete_road_barrier_02"), 0, C + FVector2D(-14.f, Sg * 16.f), 90.f, 2.4f, true);
		Prop(TEXT("Barrel_01"), 0, C + FVector2D(16.f, Sg * 14.f), 0.f, 2.f, false);
		Prop(TEXT("Barrel_01"), 0, C + FVector2D(17.6f, Sg * 14.6f), 40.f, 2.f, false);
	}

	// =================================================================== the control points: glowing stakes ringing each one
	for (const FWarZone& Z : Map.Zones)
	{
		if (!Z.bCapture) continue;
		const FLinearColor Col = WHex(*Z.Color);
		const int32 N = FMath::Max(10, FMath::RoundToInt(2.f * PI * Z.R / 4.5f));
		for (int32 k = 0; k < N; ++k)
		{
			const FVector2D P = FVector2D(Z.CX, Z.CZ) + WDir(k * 360.f / N) * Z.R;
			if (Blocked(P.X, P.Y, 0.5f)) continue;
			const float G = Gnd(P);
			Rod(TEXT("fp_metal_stake"), MSteel, WAt(P, G - 0.3f), WAt(P, G + 1.5f), 0.1f);
			GlowShape(Cube, WAt(P, G + 1.62f), FVector(0.14f, 0.14f, 0.26f), Col, 2.4f);
		}
	}

	// =================================================================== the cliffs: buttresses, pinnacles and scree along every rock wall
	{
		int32 Placed = 0;
		for (float Z = -288.f; Z <= 288.f; Z += 6.f)
			for (float X = -336.f; X <= 300.f; X += 6.f)
			{
				const float D = RockDepth(X, Z);
				if (D < 1.f || D > 9.f) continue;
				const float Hsh = LHash(int32(X), int32(Z), 77);
				if (Hsh > 0.2f) continue;
				if (InAdit(FVector2D(X, Z)) || (X < -60.f && X > -150.f && ChimneyDist(FVector2D(X, Z)) < ChimneyHalf + 6.f)) continue;
				const FVector2D P(X + (LHash(int32(X), int32(Z), 78) - 0.5f) * 5.f, Z + (LHash(int32(X), int32(Z), 79) - 0.5f) * 5.f);
				const float G = Gnd(P);
				const bool bPin = Hsh < 0.05f;
				const float W = bPin ? 5.f + Hsh * 80.f : 8.f + Hsh * 50.f;
				const FVector Size(W, W * (0.6f + 0.5f * LHash(int32(X), int32(Z), 80)), bPin ? W * (2.2f + 8.f * Hsh) : W * (0.9f + 0.8f * LHash(int32(X), int32(Z), 81)));
				const int32 Vi = int32(Hsh * 1000.f);
				Crag(WAt(P, G + Size.Z * 0.05f), Size, FRotator((LHash(int32(X), int32(Z), 82) - 0.5f) * 14.f, Hsh * 2000.f, (LHash(int32(X), int32(Z), 83) - 0.5f) * 14.f), Vi, (Vi % 5 == 0) ? MRockDark : (Vi % 3 == 0) ? MRock2 : MRock);
				++Placed;
			}
		// scree: small blocks at the cliffs' feet (shots stop on the terrain behind them)
		for (int32 i = 0; i < 2600 && Placed < 1500; ++i)
		{
			const FVector2D P(Rng.FRandRange(-330.f, 258.f), Rng.FRandRange(-280.f, 280.f));
			const float D = RockDepth(P.X, P.Y);
			if (D > -0.5f || D < -7.f || TrackDist(P) < 4.5f || Shelter(P) > 0.f || OnIce(P.X, P.Y)) continue;
			const float Sz = Rng.FRandRange(0.8f, 2.6f) * (1.f + 0.5f * (D + 7.f) / 7.f);
			Crag(WAt(P, Gnd(P) + Sz * 0.12f), FVector(Sz, Sz * Rng.FRandRange(0.6f, 1.f), Sz * Rng.FRandRange(0.5f, 0.9f)), FRotator(Rng.FRandRange(-12.f, 12.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-12.f, 12.f)), i, i % 4 ? MRock : MRockDark, TEXT("fp_rock_scree"));
			++Placed;
		}
		// the gorge's walls and the far bank
		for (int32 i = 0; i < 0; ++i)
		{
			const FVector2D P(Rng.FRandRange(GorgeX + 6.f, 420.f), Rng.FRandRange(-260.f, 260.f));
			const float G = Gnd(P);
			const float Sz = Rng.FRandRange(8.f, 22.f);
			Crag(WAt(P, G + Sz * 0.1f), FVector(Sz, Sz * Rng.FRandRange(0.6f, 1.f), Sz * Rng.FRandRange(0.7f, 1.6f)), FRotator(Rng.FRandRange(-10.f, 10.f), Rng.FRandRange(0.f, 360.f), Rng.FRandRange(-10.f, 10.f)), i, i % 3 ? MRock2 : MRockDark, TEXT("fp_rock_gorge"));
		}
		// hero scans where the camera comes close: scanned cliff faces by the three points and the bases
		const FVector3f Hero[] = { { -150.f, 34.f, 4.2f }, { -150.f, -36.f, 4.6f }, { -62.f, 30.f, 3.6f }, { 62.f, -30.f, 3.8f }, { 60.f, 34.f, 3.4f }, { -60.f, -34.f, 3.6f },
			{ 150.f, 34.f, 4.4f }, { 150.f, -34.f, 4.2f }, { -56.f, 186.f, 3.4f }, { 56.f, -186.f, 3.4f }, { 58.f, 140.f, 3.2f }, { -58.f, -140.f, 3.2f } };
		int32 Hi = 0;
		for (const FVector3f& Hr : Hero)
		{
			const FVector2D P(Hr.X, Hr.Y);
			if (UStaticMesh* Mesh = FRobotWinterArt::Mesh(Hi % 2 ? TEXT("rock_face_02") : TEXT("rock_face_01")))
			{
				const FBoxSphereBounds B = Mesh->GetBounds();
				const FRotator Rot(0.f, Hi * 67.f, 0.f);
				Piece(Mesh, nullptr, WAt(P, Gnd(P) + 1.f) - Rot.RotateVector((B.Origin - FVector(0, 0, B.BoxExtent.Z * 0.7f)) * Hr.Z), Rot, FVector(Hr.Z), Mesh->GetMaterial(0), false, true);
			}
			++Hi;
		}
	}

	// =================================================================== cover along the routes: crags a dash off the tracks
	{
		int32 Cover = 0;
		for (int32 i = 0; i < 900 && Cover < 64; ++i)
		{
			const FVector2D P(Rng.FRandRange(-300.f, 250.f), Rng.FRandRange(-262.f, 262.f));
			const float Td = TrackDist(P);
			if (Td < 12.5f || Td > 25.f || Blocked(P.X, P.Y, 7.f) || OnIce(P.X, P.Y) || InWood(P, -3.f) || Shelter(P) > 0.f) continue;
			if (P.Size() < 60.f || FVector2D::Distance(P, FVector2D(MineX, 0.f)) < 38.f || FVector2D::Distance(P, FVector2D(GlacierX, 0.f)) < 52.f) continue;
			if (FVector2D::Distance(FVector2D(P.X, FMath::Abs(P.Y)), FVector2D(0.f, Spawn)) < BaseR + 14.f || FVector2D::Distance(P, Shop(0)) < 16.f || FVector2D::Distance(P, Shop(1)) < 16.f) continue;
			bool bNear = false;
			for (const FVector2D& Q : Pillars) if (FVector2D::DistSquared(Q, FVector2D(P.Y * RD_M, P.X * RD_M)) < FMath::Square(1400.f)) { bNear = true; break; }
			if (bNear) continue;
			// mirrored across z = 0 so both teams get the same cover
			for (float Sg : { -1.f, 1.f })
			{
				const FVector2D Pm(P.X, P.Y * Sg);
				RockAt(Pm, FVector(Rng.FRandRange(3.f, 5.4f), Rng.FRandRange(2.6f, 4.4f), Rng.FRandRange(3.f, 5.f)), Rng.FRandRange(0.f, 180.f), true, 1.1f, 0.5f, Cover % 3 ? MRock : MRock2);
				Pillars.Add(FVector2D(Pm.Y * RD_M, Pm.X * RD_M));
				DriftAt(Pm + FVector2D(2.6f, 1.2f), 4.5f, 2.4f, 1.f, 22.f);
			}
			Cover += 2;
		}
	}

	// =================================================================== the woods
	if (S)
	{
		TArray<FVector2D> Placed;
		auto Free = [&](const FVector2D& P, float Gap)
		{
			for (const FVector2D& Q : Placed) if (FVector2D::DistSquared(P, Q) < Gap * Gap) return false;
			return true;
		};
		auto Kind = [&](bool bExposed)
		{
			const float R = Rng.FRand();
			if (bExposed) return R < 0.5f ? 5 : R < 0.7f ? 6 : R < 0.85f ? 3 : 2;
			return R < 0.3f ? 0 : R < 0.52f ? 1 : R < 0.66f ? 2 : R < 0.8f ? 3 : R < 0.93f ? 4 : 6;
		};
		for (const FWood& W : Woods())
		{
			const bool bExposed = W.C.X < -230.f && FMath::Abs(W.C.Y) < 100.f;
			const int32 Want = FMath::RoundToInt(PI * W.R * W.R / 52.f);
			int32 Got = 0;
			// trees stand in clumps round a few seeds, leaving glades between
			TArray<FVector2D> Seeds;
			for (int32 k = 0; k < FMath::Max(2, Want / 6); ++k) Seeds.Add(W.C + WDir(Rng.FRandRange(0.f, 360.f)) * (FMath::Sqrt(Rng.FRand()) * W.R * 0.85f));
			for (int32 i = 0; i < Want * 8 && Got < Want; ++i)
			{
				const FVector2D P = Seeds[Rng.RandRange(0, Seeds.Num() - 1)] + WDir(Rng.FRandRange(0.f, 360.f)) * (FMath::Square(Rng.FRand()) * 11.f + 1.f);
				if (FVector2D::Distance(P, W.C) > W.R || TrackDist(P) < 5.f || Blocked(P.X, P.Y, 3.f) || !Free(P, 3.2f)) continue;
				if (FVector2D::Distance(FVector2D(P.X, FMath::Abs(P.Y)), FVector2D(0.f, Spawn)) < BaseR + 8.f || FVector2D::Distance(P, Shop(0)) < 13.f || FVector2D::Distance(P, Shop(1)) < 13.f) continue;
				Placed.Add(P);
				++Got;
				const int32 K = Kind(bExposed);
				if(TrackDist(P)<12.5f)continue;
				S->Conifer(P, K, Rng.FRandRange(0.8f, 1.25f), Rng.FRandRange(0.f, 360.f), K != 3);
				if (Rng.FRand() < 0.25f) DriftAt(P + WDir(Rng.FRandRange(0.f, 360.f)) * 2.f, 3.f, 1.8f, 0.7f, Rng.FRandRange(0.f, 180.f));
			}
			// stumps, a fallen trunk and a boulder in each wood
			for (int32 k = 0; k < 3; ++k)
			{
				const FVector2D P = W.C + WDir(Rng.FRandRange(0.f, 360.f)) * (Rng.FRand() * W.R * 0.8f);
				if (TrackDist(P) < 4.f || Blocked(P.X, P.Y, 3.f) || !Free(P, 2.5f)) continue;
				if (k == 0) Prop(TEXT("dead_tree_trunk"), 0, P, Rng.FRandRange(0.f, 180.f), Rng.FRandRange(2.4f, 3.4f), false, -0.2f);
				else Prop(k == 1 ? TEXT("tree_stump_01") : TEXT("tree_stump_02"), 0, P, Rng.FRandRange(0.f, 180.f), Rng.FRandRange(1.6f, 2.4f), false, -0.15f);
			}
		}
		// lone trees and snags along the valley sides
		for (int32 i = 0; i < 700 && Placed.Num() < 420; ++i)
		{
			const FVector2D P(Rng.FRandRange(-310.f, 250.f), Rng.FRandRange(-268.f, 268.f));
			const float D = RockDepth(P.X, P.Y);
			if (D > -4.f || D < -18.f) continue; // they keep to the foot of the rock
			if (TrackDist(P) < 7.f || OnIce(P.X, P.Y) || Shelter(P) > 0.f || !Free(P, 7.f) || P.Size() < 64.f) continue;
			if (FVector2D::Distance(P, FVector2D(MineX, 0.f)) < 40.f || FVector2D::Distance(P, FVector2D(GlacierX, 0.f)) < 46.f) continue;
			if (FVector2D::Distance(FVector2D(P.X, FMath::Abs(P.Y)), FVector2D(0.f, Spawn)) < BaseR + 10.f) continue;
			Placed.Add(P);
			const int32 K = Kind(Rng.FRand() < 0.35f);
			if(TrackDist(P)<12.5f)continue;
			S->Conifer(P, K, Rng.FRandRange(0.75f, 1.15f), Rng.FRandRange(0.f, 360.f), K != 3);
		}
		// forest down the far valleys, below the tree line
		int32 FarN = 0;
		for (int32 i = 0; i < 6000 && FarN < 620; ++i)
		{
			const float A = Rng.FRand() * 2.f * PI, Rr = 300.f + FMath::Sqrt(Rng.FRand()) * 620.f;
			const FVector2D P(40.f + FMath::Cos(A) * Rr, FMath::Sin(A) * Rr * 0.85f);
			const float Out = OuterWall(P.X, P.Y);
			if (Out < 26.f || OnIcefall(P.X, P.Y)) continue;
			const float Hm = Gnd(P);
			if (Hm > 150.f + 40.f * WHash01(P, 4)) continue; // the tree line
			if (S->Normal(P.Y * RD_M, P.X * RD_M).Z < 0.78f) continue; // too steep
			if (FMath::Sin(P.X * 0.017f) * FMath::Cos(P.Y * 0.021f) + WHash01(P, 2) * 0.8f < 0.1f) continue; // clumps
			S->Conifer(P, 0, Rng.FRandRange(1.f, 1.6f), Rng.FRandRange(0.f, 360.f), false, true);
			++FarN;
		}
		// wind-drifted snow over the open ground: long low dunes across the wind
		for (int32 i = 0; i < 160; ++i)
		{
			const FVector2D P(Rng.FRandRange(-300.f, 250.f), Rng.FRandRange(-262.f, 262.f));
			if (TrackDist(P) < 4.f || Blocked(P.X, P.Y, 4.f) || OnIce(P.X, P.Y) || Shelter(P) > 0.f) continue;
			DriftAt(P, Rng.FRandRange(5.f, 12.f), Rng.FRandRange(2.4f, 4.6f), Rng.FRandRange(0.5f, 1.2f), 112.f + Rng.FRandRange(-18.f, 18.f));
		}
	}

	// =================================================================== the walls robots meet, and the AI's route grid
	{
		// 4 m cells: every rock cell that touches open ground becomes part of a wall; runs are merged along x, then
		// stacked along z. Pawn-only: shots and sight pass and strike the cliff itself.
		constexpr float Cell = 4.f, X0 = -344.f, Z0 = -296.f;
		constexpr int32 Nx = 164, Nz = 148;
		TArray<uint8> Solid8; Solid8.SetNumZeroed(Nx * Nz);
		auto At = [&](int32 I, int32 J) -> uint8 { return I < 0 || J < 0 || I >= Nx || J >= Nz ? 1 : Solid8[J * Nx + I]; };
		for (int32 J = 0; J < Nz; ++J)
			for (int32 I = 0; I < Nx; ++I)
				Solid8[J * Nx + I] = Blocked(X0 + (I + 0.5f) * Cell, Z0 + (J + 0.5f) * Cell) ? 1 : 0;
		TArray<uint8> Band; Band.SetNumZeroed(Nx * Nz);
		for (int32 J = 0; J < Nz; ++J)
			for (int32 I = 0; I < Nx; ++I)
			{
				if (!Solid8[J * Nx + I]) continue;
				bool bEdge = false;
				for (int32 Dj = -2; Dj <= 2 && !bEdge; ++Dj) for (int32 Di = -2; Di <= 2; ++Di) if (!At(I + Di, J + Dj)) { bEdge = true; break; }
				Band[J * Nx + I] = bEdge ? 1 : 0;
			}
		struct FRun { int32 I0, I1, J0, J1; };
		TArray<FRun> Open, Done;
		for (int32 J = 0; J < Nz; ++J)
		{
			TArray<FRun> Row;
			for (int32 I = 0; I < Nx; )
			{
				if (!Band[J * Nx + I]) { ++I; continue; }
				int32 E = I;
				while (E + 1 < Nx && Band[J * Nx + E + 1]) ++E;
				Row.Add({ I, E, J, J });
				I = E + 1;
			}
			TArray<FRun> Next;
			for (const FRun& R : Row)
			{
				bool bGrew = false;
				for (int32 k = 0; k < Open.Num(); ++k)
					if (Open[k].I0 == R.I0 && Open[k].I1 == R.I1 && Open[k].J1 == J - 1) { FRun G = Open[k]; G.J1 = J; Next.Add(G); Open.RemoveAtSwap(k); bGrew = true; break; }
				if (!bGrew) Next.Add(R);
			}
			Done.Append(Open);
			Open = MoveTemp(Next);
		}
		Done.Append(Open);
		for (const FRun& R : Done)
		{
			const float Cx = X0 + (R.I0 + R.I1 + 1) * 0.5f * Cell, Cz = Z0 + (R.J0 + R.J1 + 1) * 0.5f * Cell;
			const float Hx = (R.I1 - R.I0 + 1) * 0.5f * Cell, Hz = (R.J1 - R.J0 + 1) * 0.5f * Cell;
			UBoxComponent* Bx = NewObject<UBoxComponent>(this);
			Bx->SetupAttachment(RootComponent);
			Bx->SetMobility(EComponentMobility::Static);
			Bx->SetWorldLocation(WAt(Cx, Cz, 0.f));
			Bx->SetBoxExtent(FVector(Hz * RD_M, Hx * RD_M, 40000.f)); // Unreal X = map z
			Bx->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
			Bx->SetCollisionObjectType(ECC_WorldStatic);
			Bx->SetCollisionResponseToAllChannels(ECR_Ignore);
			Bx->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
			Bx->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Block);
			Bx->SetCanEverAffectNavigation(false);
			Bx->SetHiddenInGame(true);
			Bx->ComponentTags.Add(TEXT("FrostWall"));
			Bx->RegisterComponent();
			FArenaBlock B;
			B.C = FVector2D(Cz * RD_M, Cx * RD_M);
			B.Half = FVector2D(Hz * RD_M, Hx * RD_M);
			Blocks.Add(B);
		}
		UE_LOG(LogTemp, Display, TEXT("Frostpeak: %d rock walls, %d blocks, %d cover points"), Done.Num(), Blocks.Num(), Pillars.Num());
		FRobotNav::Build(this, -344.f, 300.f, -296.f, 296.f, 3.f, [](float X, float Z, float Pad) { return Blocked(X, Z, Pad); });
	}

	// =================================================================== the weather
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (ARobotWeather* Wx = GetWorld()->SpawnActor<ARobotWeather>(ARobotWeather::StaticClass(), FTransform::Identity, P))
		Spawned.Add(Wx);
	(void)bWar; (void)MSteelIn; (void)MConcIn;
}
