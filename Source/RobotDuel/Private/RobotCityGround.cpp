// Sunshine City: Afterlight - the ground and the light (ARobotVillageScenery's city side).
//
// The city was flat; this is what decades have done to it. The carriageway keeps its designed shape: a crown of
// 17 cm falling both ways to gutters along the kerbs, pavements that fall 1.2 % back toward the kerb, kerbs dropped
// at the crossings. On top of that: bowls where the made ground has settled (they hold water), humps where the
// street trees' roots have lifted the slabs, and the botanical court's car park gone down far enough to stand
// flooded. Robots follow FRobotGround::Z, which reads this same grid, so what is drawn is what they stand on.
// The grid has extra lines on the gutter, the kerb's foot and its top, so the kerb is a real step and the gutter a
// real channel. Vertex data for M_SC_Ground: colour R pavement, G overgrowth, B cavity shade, A court paving
// (the rest is asphalt); UV1 x = standing water, y = repairs and cracks.
#include "RobotVillageScenery.h"

#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "RobotCityArt.h"
#include "RobotCityLayout.h"
#include "RobotVillageArt.h"
#include "RobotDuelData.h"
#include "ProceduralMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Algo/BinarySearch.h"
#include "Async/ParallelFor.h"

namespace
{
	using namespace RobotCity;

	float CHash(int32 X, int32 Y, int32 Seed)
	{
		uint32 H = uint32(X) * 374761393u + uint32(Y) * 668265263u + uint32(Seed) * 1442695041u;
		H = (H ^ (H >> 13)) * 1274126177u;
		H = H ^ (H >> 16);
		return (H & 0xffffff) / float(0xffffff);
	}
	float CNoise(float X, float Y, int32 Seed)
	{
		const float X0 = FMath::FloorToFloat(X), Y0 = FMath::FloorToFloat(Y);
		const float Fx = X - X0, Fy = Y - Y0;
		const float Sx = Fx * Fx * (3.f - 2.f * Fx), Sy = Fy * Fy * (3.f - 2.f * Fy);
		const int32 I = int32(X0), J = int32(Y0);
		return FMath::Lerp(FMath::Lerp(CHash(I, J, Seed), CHash(I + 1, J, Seed), Sx), FMath::Lerp(CHash(I, J + 1, Seed), CHash(I + 1, J + 1, Seed), Sx), Sy);
	}
	/** about -1..1 */
	float CFbm(float X, float Y, int32 Oct, int32 Seed)
	{
		float Sum = 0.f, Amp = 0.5f, Norm = 0.f, F = 1.f;
		for (int32 o = 0; o < Oct; ++o) { Sum += (CNoise(X * F, Y * F, Seed + o * 31) - 0.5f) * Amp; Norm += Amp; Amp *= 0.5f; F *= 2.03f; }
		return Sum / Norm * 2.f;
	}
	float CStep(float E0, float E1, float X) { const float T = FMath::Clamp((X - E0) / (E1 - E0), 0.f, 1.f); return T * T * (3.f - 2.f * T); }
	float CGauss(float X, float Z, float Cx, float Cz, float Sx, float Sz) { return FMath::Exp(-(FMath::Square((X - Cx) / Sx) + FMath::Square((Z - Cz) / Sz)) * 0.5f); }
	/** 1 inside the rectangle, falling to 0 over Soft metres outside it */
	float CRect(float X, float Z, float Cx, float Cz, float Hx, float Hz, float Soft) { return 1.f - CStep(0.f, Soft, FMath::Max(FMath::Abs(X - Cx) - Hx, FMath::Abs(Z - Cz) - Hz)); }

	// settled ground on the carriageway and in the courts: x, z, radius x, radius z, depth (blue half and the road; mirrored)
	struct FBowl { float X, Z, Rx, Rz, D; };
	const FBowl GBowls[] = {
		{ -52.f, 3.6f, 5.f, 3.2f, 0.20f }, { 17.f, -4.4f, 4.f, 3.f, 0.16f }, { -84.f, -3.f, 4.5f, 3.5f, 0.15f }, { 40.f, 5.2f, 3.4f, 2.6f, 0.13f },
		{ 3.f, -72.f, 4.5f, 6.f, 0.16f }, { -60.f, -44.f, 5.f, 4.f, 0.14f }, { 42.f, -42.f, 6.f, 4.f, 0.12f },
	};

	struct FCityGround { float H = 0.f, Pave = 0.f, Plaza = 0.f, Green = 0.f, Water = 0.f, Repair = 0.f; };

	FCityGround CityGround(float X, float Z, float R, float Spawn)
	{
		FCityGround G;
		const float Az = FMath::Abs(Z), Rr = FMath::Sqrt(X * X + Z * Z);
		const float N1 = CFbm(X / 31.f, Z / 31.f, 3, 7), N2 = CFbm(X / 7.f, Z / 7.f, 2, 19), N3 = CNoise(X / 2.3f, Z / 2.3f, 53);
		// ---- the designed section
		const float GutterAt = RoadHalf - 0.25f;
		// kerbs drop at the crossings (both halves share the x of the other's mirror)
		float Drop = 0.f;
		for (float Cx : GCrossings) { Drop = FMath::Max(Drop, 1.f - CStep(2.2f, 4.2f, FMath::Abs(X - Cx))); Drop = FMath::Max(Drop, 1.f - CStep(2.2f, 4.2f, FMath::Abs(X + Cx))); }
		const float Kerb = FMath::Lerp(KerbH, 0.03f, Drop);
		float Road = 0.f; // 1 on asphalt
		if (Az <= RoadHalf)
		{
			const float T = FMath::Min(Az / GutterAt, 1.f);
			G.H = Crown * (1.f - T * T);
			Road = 1.f;
			G.Water = 0.2f + 0.5f * CStep(GutterAt - 1.6f, GutterAt, Az); // the gutters run wet
		}
		else if (Az <= RoadHalf + 0.12f) { G.H = Kerb * (Az - RoadHalf) / 0.12f; G.Pave = 1.f; }
		else if (Az <= WalkHalf) { G.H = Kerb + 0.012f * (Az - RoadHalf); G.Pave = 1.f; G.Water = 0.12f; }
		else
		{
			// the courts: a little higher than the pavement, rolling gently, open to whatever grows
			const float Out = CStep(WalkHalf, WalkHalf + 3.f, Az);
			G.H = Kerb + 0.066f + Out * (0.05f + 0.10f * N1 + 0.035f * N2);
			G.Green = 0.55f + 0.45f * Out;
			G.Pave = 1.f - Out;
			G.Water = 0.25f;
		}
		for (float Sg : { 1.f, -1.f })
		{
			// ---- the base road and its yard, the car park, the alleys: asphalt and slabs under the green
			const float BaseRoad = CRect(X, Z, 0.f, Sg * -(Spawn - 16.f), 8.f, 16.f, 1.2f) * (Az > WalkHalf ? 1.f : 0.f);
			const float Lot = CRect(X, Z, Sg * -1.f, Sg * -54.f, 20.f, 3.5f, 1.f);
			const float Yard = 1.f - CStep(11.f, 14.f, FMath::Sqrt(X * X + FMath::Square(Z + Sg * Spawn)));
			const float Plaza = CRect(X, Z, Sg * -2.f, Sg * -42.f, 8.f, 7.f, 0.8f);
			const float Court = CRect(X, Z, Sg * 40.f, Sg * -42.f, 8.f, 5.5f, 0.6f);
			float Alley = 0.f;
			Alley = FMath::Max(Alley, CRect(X, Z, Sg * -35.f, Sg * -22.f, 8.f, 10.f, 1.5f));
			Alley = FMath::Max(Alley, CRect(X, Z, Sg * 11.f, Sg * -22.f, 8.f, 10.f, 1.5f));
			const float Hard = FMath::Max(BaseRoad, Lot);
			if (Az > WalkHalf)
			{
				Road = FMath::Max(Road, Hard);
				G.Plaza = FMath::Max(G.Plaza, FMath::Max(FMath::Max(Plaza, Yard), Court));
				G.Pave = FMath::Max(G.Pave, Alley);
				const float Solid = FMath::Max(FMath::Max(Hard, Alley), FMath::Max(FMath::Max(Plaza, Yard), Court));
				G.Green = FMath::Min(G.Green, 1.f - Solid * (0.72f + 0.2f * N3));
				// hard ground lies level
				G.H = FMath::Lerp(G.H, Kerb + 0.12f, Solid * 0.8f);
			}
			// ---- settled bowls
			for (const FBowl& B : GBowls)
			{
				const float W = CGauss(X, Z, B.X * Sg, B.Z * Sg, B.Rx, B.Rz);
				if (W < 0.01f) continue;
				G.H -= B.D * W;
				G.Water += 0.75f * W;
				G.Repair = FMath::Max(G.Repair, CStep(0.15f, 0.6f, W) * (0.6f + 0.4f * N3));
			}
			// ---- the flooded court: the car park behind the fountain has gone down
			{
				const FVector2D F = FloodC() * Sg;
				const float W = CGauss(X, Z, F.X, F.Y, 10.5f, 5.2f);
				G.H -= 0.62f * W;
				G.Water += 0.5f * W;
			}
			// ---- roots under the pavement by the street trees
			if (Az > RoadHalf && Az < WalkHalf + 1.f)
				for (float Tx = -66.f; Tx <= 66.f; Tx += 12.f)
				{
					const float W = CGauss(X, Z, Sg * Tx, Sg * -11.9f, 1.5f, 1.3f);
					if (W > 0.02f) { G.H += (0.05f + 0.07f * Hash01(Tx, Sg, 5)) * W; G.Green = FMath::Max(G.Green, W * 0.8f); }
				}
		}
		if (G.H < FloodLevel + 0.03f) G.Water = 1.f;
		// weeds along the kerb line and in the cracks, moss where it is wet
		if (Road > 0.5f && Az <= RoadHalf) G.Green = FMath::Max(G.Green, CStep(GutterAt - 0.9f, GutterAt + 0.1f, Az) * (0.25f + 0.5f * CStep(0.5f, 0.8f, CNoise(X / 5.f, Z / 3.f, 71))));
		if (Az <= RoadHalf || Road > 0.5f) G.Repair = FMath::Max(G.Repair, CStep(0.62f, 0.78f, CNoise(X / 9.f, Z / 4.f, 91)) * 0.8f);
		if (Az > RoadHalf && Az <= WalkHalf) G.Green = FMath::Max(G.Green, CStep(0.6f, 0.85f, CNoise(X / 4.f, Z / 4.f, 37)) * 0.6f);
		// beyond the wall: the dead streets of the rest of the city, rising a little, mostly overgrown
		if (Rr > R + 1.f)
		{
			const float O = CStep(R + 1.f, R + 40.f, Rr);
			G.H += O * (0.5f + 1.6f * CFbm(X / 120.f, Z / 120.f, 3, 3));
			G.Green = FMath::Max(G.Green, O * (0.55f + 0.4f * N1));
			// the old streets still show through what has grown over them: broken asphalt between banks of green
			const float Street = (1.f - CStep(4.f, 7.5f, StreetDist(X, Z) + 2.f * N2)) * CStep(R + 6.f, R + 26.f, Rr);
			G.Green = FMath::Lerp(G.Green, 0.08f + 0.22f * N3, Street);
			G.Repair = FMath::Max(G.Repair, Street * (0.35f + 0.5f * N3));
			G.H -= Street * 0.25f;
		}
		G.Pave *= 1.f - FMath::Clamp(Road, 0.f, 1.f);
		G.Green = FMath::Clamp(G.Green, 0.f, 1.f);
		return G;
	}

	FLinearColor CHexL(const TCHAR* H) { return URobotDuelDataSubsystem::HexColor(H); }
}

void ARobotVillageScenery::BuildCityTerrain(const FMapDef& Map)
{
	const float R = Map.Radius, Spawn = Map.SpawnDistance;
	ShelterFn = &RobotCity::Shelter;
	LeafyFoliage = FRobotCityArt::Mat(TEXT("M_SC_Foliage"));

	// ---- axes (cm). Along the boulevard (Unreal Y) 1 m; across it (Unreal X = map z) 1 m with the kerb and gutter lines added
	TArray<float> Az, Ax;
	const float Fine = 118.f;
	for (float V = -Fine; V <= Fine + 0.01f; V += 1.f) { Ax.Add(V); Az.Add(V); }
	for (float Sg : { -1.f, 1.f })
		for (float E : { RoadHalf - 0.25f, RoadHalf, RoadHalf + 0.12f })
		{
			Az.RemoveAll([&](float V) { return FMath::Abs(V - Sg * E) < 0.2f; });
			Az.Add(Sg * E);
		}
	Az.Sort();
	{
		float S = 1.f, P = Fine;
		TArray<float> Out;
		while (P < 950.f) { S *= 1.14f; P += S; Out.Add(P); }
		for (float V : Out) { Ax.Add(V); Ax.Insert(-V, 0); Az.Add(V); Az.Insert(-V, 0); }
	}
	AX.Reset(); AY.Reset();
	for (float V : Az) AX.Add(V * 100.f);
	for (float V : Ax) AY.Add(V * 100.f);
	NX = AX.Num(); NY = AY.Num();
	HGrid.SetNumZeroed(NX * NY);
	LeafGrid.SetNumZeroed(NX * NY);
	TArray<FCityGround> Gd; Gd.SetNum(NX * NY);
	ParallelFor(NY, [&](int32 J)
	{
		for (int32 I = 0; I < NX; ++I)
		{
			const int32 K = J * NX + I;
			Gd[K] = CityGround(AY[J] * 0.01f, AX[I] * 0.01f, R, Spawn);
			HGrid[K] = Gd[K].H * 100.f;
		}
	});
	PondC = FloodC(); PondLevel = FloodLevel;

	// ---- what lies on it
	TArray<FLinearColor> Col; Col.SetNumZeroed(NX * NY);
	TArray<FVector2D> Uv1; Uv1.SetNumZeroed(NX * NY);
	const FVector2D Wd = WindDir();
	ParallelFor(NY, [&](int32 J)
	{
		for (int32 I = 0; I < NX; ++I)
		{
			const int32 K = J * NX + I;
			const FCityGround& G = Gd[K];
			const float Mx = AY[J] * 0.01f, Mz = AX[I] * 0.01f;
			float Cav = 1.f, Water = G.Water;
			if (FMath::Abs(Mx) < Fine - 4.f && FMath::Abs(Mz) < Fine - 4.f)
			{
				float Avg = 0.f;
				for (int32 k = 0; k < 8; ++k) { const float A = k * PI * 0.25f + 0.3f; Avg += HeightCm(AX[I] + FMath::Cos(A) * 230.f, AY[J] + FMath::Sin(A) * 230.f); }
				Avg *= 0.125f;
				Cav = FMath::Clamp(1.f + (Hat(I, J) - Avg) * 0.012f, 0.78f, 1.f);
				Water += FMath::Clamp((Avg - Hat(I, J)) * 0.09f, -0.25f, 0.45f);
				// damp and dark at the foot of the blocks; leaves gather in their lee
				const FVector2D P(Mx, Mz);
				if (RobotCity::InBuilding(P, 1.6f)) { Cav *= 0.86f; Water += 0.15f; }
				LeafGrid[K] = FMath::Clamp(G.Green * 0.35f + RobotCity::Shelter(P) * 0.5f * (0.4f + 0.6f * CNoise(Mx / 6.f, Mz / 6.f, 13)), 0.f, 1.f);
			}
			Col[K] = FLinearColor(FMath::Clamp(G.Pave, 0.f, 1.f), G.Green, Cav, FMath::Clamp(G.Plaza, 0.f, 1.f));
			Uv1[K] = FVector2D(FMath::Clamp(Water, 0.f, 1.f), FMath::Clamp(G.Repair, 0.f, 1.f));
		}
	});

	UMaterialInterface* M = FRobotCityArt::Mat(TEXT("M_SC_Ground"));
	if (!M) M = FRobotArt::Surface(this, FRobotSurface(CHexL(TEXT("#55585a")), 0.f, 0.9f).Base(TEXT("Grain"), 1.f));
	const TArray<FVector2D> NoUv;
	const int32 Step = 64;
	for (int32 J0 = 0; J0 < NY - 1; J0 += Step)
		for (int32 I0 = 0; I0 < NX - 1; I0 += Step)
		{
			const int32 I1 = FMath::Min(I0 + Step, NX - 1), J1 = FMath::Min(J0 + Step, NY - 1);
			const int32 W = I1 - I0 + 1;
			TArray<FVector> V; TArray<int32> T; TArray<FVector> Nm; TArray<FVector2D> Uv, U1; TArray<FLinearColor> Vc; TArray<FProcMeshTangent> Tg;
			for (int32 J = J0; J <= J1; ++J)
				for (int32 I = I0; I <= I1; ++I)
				{
					V.Add(FVector(AX[I], AY[J], Hat(I, J)));
					// (the kerb is a step: its faces must not be smoothed into the pavement, so the normal is taken close)
					const float E = 12.f;
					const float Dx = HeightCm(AX[I] + E, AY[J]) - HeightCm(AX[I] - E, AY[J]), Dy = HeightCm(AX[I], AY[J] + E) - HeightCm(AX[I], AY[J] - E);
					Nm.Add(FVector(-Dx * 0.35f, -Dy * 0.35f, 2.f * E).GetSafeNormal());
					Uv.Add(FVector2D(AY[J] * 0.01f, AX[I] * 0.01f));
					U1.Add(Uv1[J * NX + I]);
					Vc.Add(Col[J * NX + I]);
					Tg.Add(FProcMeshTangent(FVector(0.f, 1.f, 0.f), false));
				}
			for (int32 J = 0; J < J1 - J0; ++J)
				for (int32 I = 0; I < I1 - I0; ++I)
				{
					const int32 A = J * W + I, B = A + 1, C = A + W, D = C + 1;
					T.Append({ A, D, B, A, C, D });
				}
			const float Ex = FMath::Max(0.f, FMath::Max(AX[I0], -AX[I1])), Ey = FMath::Max(0.f, FMath::Max(AY[J0], -AY[J1]));
			const bool bCollide = FMath::Sqrt(Ex * Ex + Ey * Ey) < 32000.f;
			UProceduralMeshComponent* Pm = NewObject<UProceduralMeshComponent>(this);
			Pm->SetupAttachment(RootComponent);
			Pm->SetMobility(EComponentMobility::Static);
			Pm->bUseAsyncCooking = false;
			Pm->SetCollisionProfileName(bCollide ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
			Pm->SetCanEverAffectNavigation(false);
			Pm->CreateMeshSection_LinearColor(0, V, T, Nm, Uv, U1, NoUv, NoUv, Vc, Tg, bCollide);
			Pm->SetMaterial(0, M);
			Pm->SetCastShadow(true);
			Pm->ComponentTags.Add(TEXT("Ground"));
			FRobotFx::TagSurface(Pm, TEXT("asphalt concrete ground"));
			Pm->RegisterComponent();
			Chunks.Add(Pm);
		}
}

void ARobotVillageScenery::WaterSheet(const FVector2D& C, float RadiusM, float LevelM, UMaterialInterface* Water)
{
	if (!Water || NX < 2) return;
	const float Lv = LevelM * 100.f;
	TArray<FVector> V; TArray<int32> T; TArray<FVector> Nm; TArray<FVector2D> Uv; TArray<FLinearColor> Vc; TArray<FProcMeshTangent> Tg;
	TMap<FIntPoint, int32> Idx;
	auto Vert = [&](int32 I, int32 J) -> int32
	{
		if (const int32* F = Idx.Find(FIntPoint(I, J))) return *F;
		const int32 N = V.Add(FVector(AX[I], AY[J], Lv));
		Nm.Add(FVector::UpVector); Uv.Add(FVector2D(AY[J] * 0.01f / 6.f, AX[I] * 0.01f / 6.f)); Vc.Add(FLinearColor::White); Tg.Add(FProcMeshTangent(FVector(0.f, 1.f, 0.f), false));
		Idx.Add(FIntPoint(I, J), N);
		return N;
	};
	for (int32 J = 0; J + 1 < NY; ++J)
		for (int32 I = 0; I + 1 < NX; ++I)
		{
			if (FVector2D::Distance(FVector2D(AY[J] * 0.01f, AX[I] * 0.01f), C) > RadiusM) continue;
			const float Lo = FMath::Min(FMath::Min(Hat(I, J), Hat(I + 1, J)), FMath::Min(Hat(I, J + 1), Hat(I + 1, J + 1)));
			if (Lo > Lv - 0.5f) continue;
			const int32 A = Vert(I, J), B = Vert(I + 1, J), Cc = Vert(I, J + 1), D = Vert(I + 1, J + 1);
			T.Append({ A, D, B, A, Cc, D });
		}
	if (!T.Num()) return;
	UProceduralMeshComponent* Pm = NewObject<UProceduralMeshComponent>(this);
	Pm->SetupAttachment(RootComponent);
	Pm->SetMobility(EComponentMobility::Static);
	Pm->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Pm->CreateMeshSection_LinearColor(0, V, T, Nm, Uv, Vc, Tg, false);
	Pm->SetMaterial(0, Water);
	Pm->SetCastShadow(false);
	Pm->RegisterComponent();
	Drapes.Add(Pm);
}

void ARobotVillageScenery::TuneCityLight()
{
	// Afterlight: a heavy cold overcast, and under its south-western edge a low sun. It stands about thirty degrees
	// off the boulevard's line, so nobody fights looking into it: the blue side's fronts throw their shadow right
	// across the carriageway, the sun comes through between them (down the alleys, past the ends of the rows, under
	// the bridge) in long warm bars, and what stands above the shadow (the red side's fronts, the gates' arches, the
	// hanging car, the tower's open floors) is lit. The courts behind stay in cool shade. The exposure is lifted so
	// the shade reads as daylight and robots stay legible in it.
	UWorld* W = GetWorld();
	for (TActorIterator<ADirectionalLight> It(W); It; ++It)
	{
		It->SetActorRotation(FRotator(-16.f, 58.f, 0.f));
		if (UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
		{
			L->SetIntensity(5.2f);
			L->SetLightColor(CHexL(TEXT("#ffcc94")));
			L->SetLightSourceAngle(1.8f);
			L->SetVolumetricScatteringIntensity(0.8f);
			L->SetEnableLightShaftOcclusion(false);
			L->SetEnableLightShaftBloom(true);
			L->SetBloomScale(0.025f);
			L->SetBloomThreshold(6.f);
			L->ContactShadowLength = 0.02f;
			L->MarkRenderStateDirty();
		}
	}
	for (TActorIterator<ASkyLight> It(W); It; ++It)
		if (USkyLightComponent* C = It->GetLightComponent())
		{
			C->bRealTimeCapture = true;
			C->SetIntensity(4.6f);
			C->SetLightColor(CHexL(TEXT("#c6d3e2")));
			C->MarkRenderStateDirty();
			C->RecaptureSky();
		}
	for (TActorIterator<AExponentialHeightFog> It(W); It; ++It)
		if (UExponentialHeightFogComponent* F = It->GetComponent())
		{
			// modest atmospheric perspective: the near blocks stay crisp, the skyline steps back in three tones
			F->SetFogDensity(0.011f);
			F->SetFogHeightFalloff(0.045f);
			F->SetStartDistance(2200.f);
			F->SetFogMaxOpacity(0.86f);
			F->SetFogInscatteringColor(CHexL(TEXT("#9fb0c0")));
			F->SetDirectionalInscatteringColor(CHexL(TEXT("#b98a62")));
			F->SetDirectionalInscatteringExponent(18.f);
			F->SetDirectionalInscatteringStartDistance(4000.f);
			F->SetVolumetricFog(false);
		}
	for (TActorIterator<APostProcessVolume> It(W); It; ++It)
	{
		if (It->Tags.Contains(TEXT("RobotVideoSettings"))) continue;
		FPostProcessSettings& S = It->Settings;
		S.bOverride_VignetteIntensity = true; S.VignetteIntensity = 0.34f;
		S.bOverride_ColorSaturation = true; S.ColorSaturation = FVector4(0.9f, 0.9f, 0.9f, 1.f);
		S.bOverride_ColorContrast = true; S.ColorContrast = FVector4(1.02f, 1.02f, 1.02f, 1.f);
		S.bOverride_ColorGain = true; S.ColorGain = FVector4(0.98f, 1.f, 1.03f, 1.f);
		S.bOverride_ColorGammaShadows = true; S.ColorGammaShadows = FVector4(0.98f, 1.f, 1.04f, 1.f);
		S.bOverride_AmbientOcclusionIntensity = true; S.AmbientOcclusionIntensity = 0.85f;
		S.bOverride_AmbientOcclusionRadius = true; S.AmbientOcclusionRadius = 140.f;
		S.bOverride_BloomIntensity = true; S.BloomIntensity = 0.3f;
		S.bOverride_AutoExposureBias = true; S.AutoExposureBias = 1.1f;
		// the picture holds a bright sky, sunlit fronts and deep street shade at once: local exposure opens the shade
		// (where the fighting is) without burning the lit stone
		S.bOverride_LocalExposureShadowContrastScale = true; S.LocalExposureShadowContrastScale = 0.62f;
		S.bOverride_LocalExposureHighlightContrastScale = true; S.LocalExposureHighlightContrastScale = 0.8f;
		S.bOverride_LocalExposureDetailStrength = true; S.LocalExposureDetailStrength = 1.15f;
		S.bOverride_LensFlareIntensity = true; S.LensFlareIntensity = 0.f;
		S.bOverride_SceneFringeIntensity = true; S.SceneFringeIntensity = 0.f;
		S.bOverride_FilmGrainIntensity = true; S.FilmGrainIntensity = 0.035f;
	}
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AActor* A = W->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, P))
	{
		UVolumetricCloudComponent* C = NewObject<UVolumetricCloudComponent>(A);
		A->SetRootComponent(C);
		C->SetLayerBottomAltitude(1.1f);
		C->SetLayerHeight(3.2f);
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst")))
			C->SetMaterial(M);
		C->RegisterComponent();
		Extra.Add(A);
	}
}
