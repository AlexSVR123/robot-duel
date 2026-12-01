// Frostpeak Pass's ground: the height field (valley floors, the relay plateau and its ramps, the glacier basin and
// the icefall above it, the massifs and spurs rising as cliffs exactly where RobotWinter::RockDepth says rock is, the
// gorge east of the mine, the far ranges and the named peaks), its snow / rock / ice / track colouring, the winter
// light and the snow-cover look. The machinery (grid, chunks, ground height for the robots, trees) is
// ARobotVillageScenery's; see RobotVillageGround.cpp and RobotWinterLayout.h.
#include "RobotVillageScenery.h"
#include "RobotWinterLayout.h"
#include "RobotWinterArt.h"

#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "RobotVillageArt.h"
#include "RobotDuelData.h"
#include "ProceduralMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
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
#include "Materials/MaterialInstanceDynamic.h"
#include "RobotProjectile.h" // FRobotShapes
#include "Async/ParallelFor.h"

using namespace RobotWinter;

namespace
{
	/** sharp-crested mountain noise, 0..1: ridges where the plain noise crosses its middle, each octave cut by the last */
	float WRidged(float X, float Y, int32 Octaves, int32 Seed)
	{
		float Sum = 0.f, Amp = 0.5f, Norm = 0.f, F = 1.f, Prev = 1.f;
		for (int32 o = 0; o < Octaves; ++o)
		{
			float N = 1.f - FMath::Abs(LNoise(X * F, Y * F, Seed + o * 17) * 2.f - 1.f);
			N = N * N * Prev;
			Prev = FMath::Clamp(N * 1.6f, 0.f, 1.f);
			Sum += N * Amp; Norm += Amp; Amp *= 0.5f; F *= 2.1f;
		}
		return Sum / Norm;
	}
	/** how far up the icefall a point is (0 at its foot by the basin), or < 0 off it */
	float IcefallT(float X, float Z)
	{
		if (X > -236.f) return -1.f;
		const float Tr = GlacierTrough(X, Z);
		if (Tr > 10.f) return -1.f;
		return (-236.f - X) * Smooth(10.f, -8.f, Tr);
	}
	/** levelled places: little relief on them */
	float Levelled(float X, float Z)
	{
		const float Az = FMath::Abs(Z);
		float L = 1.f - Smooth(BaseR + 4.f, BaseR + 20.f, FVector2D::Distance(FVector2D(X, Az), FVector2D(0.f, Spawn)));
		L = FMath::Max(L, (1.f - Smooth(52.f, 66.f, FMath::Abs(X))) * (1.f - Smooth(50.f, 62.f, Az)));
		L = FMath::Max(L, 1.f - Smooth(GlacierIce + 2.f, GlacierIce + 12.f, FVector2D::Distance(FVector2D(X, Z), FVector2D(GlacierX, 0.f))));
		L = FMath::Max(L, 1.f - Smooth(30.f, 44.f, FVector2D::Distance(FVector2D(X, Z), FVector2D(MineX, 0.f))));
		for (int32 i = 0; i < 2; ++i) L = FMath::Max(L, 1.f - Smooth(9.f, 18.f, FVector2D::Distance(FVector2D(X, Z), Shop(i))));
		return L;
	}

	struct FPeak { float X, Z, H, S; };
	/** the named peaks that frame the views, in several planes */
	const FPeak GPeaks[] = {
		{ -720.f, 70.f, 560.f, 300.f },   // Frostpeak itself, over the glacier
		{ -560.f, 520.f, 380.f, 230.f }, { -480.f, -560.f, 400.f, 250.f },
		{ 110.f, 780.f, 430.f, 260.f }, { -150.f, -820.f, 460.f, 280.f },
		{ 640.f, 470.f, 470.f, 250.f }, { 820.f, -90.f, 560.f, 300.f }, { 560.f, -600.f, 410.f, 240.f },
		{ -1300.f, -300.f, 760.f, 520.f }, { 1500.f, 500.f, 820.f, 560.f }, { 300.f, 1500.f, 700.f, 520.f }, { 200.f, -1600.f, 740.f, 540.f },
	};

	/** the land (metres) */
	float WHeight(float X, float Z)
	{
		const float D = RockDepth(X, Z), Out = OuterWall(X, Z);
		float H = FloorH(X, Z);
		// soft relief over the snowfields, wind-built drifts, tracks pressed in
		const float Rel = 1.f - 0.82f * Levelled(X, Z);
		H += Rel * (0.9f * LFbm(X / 31.f, Z / 31.f, 3, 11) + 0.22f * LFbm(X / 7.f, Z / 7.f, 2, 13));
		H += Rel * 0.35f * FMath::Sin((X * 0.38f - Z * 0.92f) / 5.5f + 3.f * LFbm(X / 40.f, Z / 40.f, 2, 37)) * Smooth(0.25f, 0.8f, LNoise(X / 55.f, Z / 55.f, 41));
		if (FMath::Abs(X) < 300.f && FMath::Abs(Z) < 290.f) H -= 0.12f * (1.f - Smooth(1.2f, 3.f, TrackDist(FVector2D(X, Z))));
		// the icefall: broken steps of ice climbing west out of the basin
		const float It = IcefallT(X, Z);
		if (It > 0.f)
		{
			const float Step = FMath::FloorToFloat(LNoise(X / 11.f, Z / 17.f, 91) * 4.f + It / 14.f) * 3.2f;
			const float Ice = GlacierFloor + 0.9f + It * 0.1f + Step + 1.6f * LFbm(X / 6.f, Z / 6.f, 2, 93) + 0.5f * It * Smooth(160.f, 420.f, It);
			H = FMath::Lerp(H, Ice, Smooth(0.f, 12.f, It));
		}
		// the gorge east of the mine: ledged walls down to a frozen stream, the far bank a little above ours
		const float Ge = X - GorgeEdge(Z);
		if (Ge > -3.f)
		{
			const float Wall = Smooth(-2.f, 22.f, Ge);
			const float Floor = GorgeFloor + 9.f * LFbm(X / 45.f, Z / 70.f, 3, 97) + 16.f * FMath::Abs(Ge - 70.f) / 70.f;
			const float Ledge = 0.05f * FMath::Sin(Wall * 20.f + LNoise(Z / 25.f, 0.f, 99) * 6.f) * Wall * (1.f - Wall) * 4.f;
			H = FMath::Lerp(H, Floor, FMath::Clamp(Wall + Ledge, 0.f, 1.f));
			H = FMath::Lerp(H, 14.f, Smooth(-46.f, -6.f, Out));
		}
		// rock: the cliff starts where robots stop
		if (D > -4.f)
		{
			// a sheer face some 17 m high where the rock begins, then broken ground climbing to summits that are
			// not all alike: ridged crests of different heights, shoulders, a saddle here and there
			const float Rise = Smooth(-3.f, 7.f, D);
			const float Dd = FMath::Min(FMath::Max(D, 0.f), 46.f);
			const float Top = 17.f + 0.55f * Dd + (0.35f + 0.65f * Smooth(4.f, 22.f, Dd)) * 34.f * WRidged(X / 58.f, Z / 58.f, 3, 43) * (0.6f + 0.8f * LNoise(X / 90.f, Z / 90.f, 45));
			float Up = Rise * Top;
			// strata: ledges every few metres up the faces
			Up += 1.5f * FMath::Sin(Up * 0.6f + LNoise(X / 40.f, Z / 40.f, 5) * 6.f) * Smooth(2.f, 9.f, Up);
			H += Up;
		}
		// the far ranges
		const float Far = Smooth(25.f, 480.f, Out);
		if (Far > 0.f)
		{
			H += Far * (230.f * WRidged(X / 340.f, Z / 340.f, 3, 47) + 30.f);
			for (const FPeak& Pk : GPeaks)
			{
				const float Dd = FVector2D::Distance(FVector2D(X, Z), FVector2D(Pk.X, Pk.Z));
				if (Dd < Pk.S) H += Far * Pk.H * FMath::Pow(1.f - Dd / Pk.S, 1.5f) * (0.75f + 0.5f * WRidged(X / 150.f, Z / 150.f, 2, 53));
			}
		}
		return H;
	}
}

// ------------------------------------------------------------------ terrain

void ARobotVillageScenery::BuildWinterTerrain(const FMapDef& Map)
{
	LakeC = FVector2D(GlacierX, 0.f); LakeR = GlacierIce; LakeLevel = GlacierFloor;
	Tracks(); // build the table before the worker threads read it

	// ---- axes (cm): 2 m across the playing field and the gorge, then opening out toward the peaks
	auto Axis = [](float Lo, float Hi, TArray<float>& Out)
	{
		const float Cell = 2.f;
		TArray<float> A;
		for (float V = Lo; V <= Hi + 0.01f; V += Cell) A.Add(V);
		float S = Cell, P = A.Last();
		while (P < 2900.f) { S *= 1.13f; P += S; A.Add(P); }
		S = Cell; P = A[0];
		while (P > -2900.f) { S *= 1.13f; P -= S; A.Insert(P, 0); }
		Out.Reset();
		for (float V : A) Out.Add(V * 100.f);
	};
	// odd metres: the map's axes of symmetry (x = 0, z = 0) are never a row of the grid or a seam between chunks,
	// so a shot fired exactly along them cannot slip between two meshes
	Axis(-301.f, 301.f, AX);   // Unreal X = map z
	Axis(-351.f, 431.f, AY);   // Unreal Y = map x
	NX = AX.Num(); NY = AY.Num();
	HGrid.SetNumZeroed(NX * NY);
	ParallelFor(NY, [&](int32 J)
	{
		for (int32 I = 0; I < NX; ++I) HGrid[J * NX + I] = WHeight(AY[J] * 0.01f, AX[I] * 0.01f) * 100.f;
	});

	// ---- colours: R wind-packed snow, G bare rock, B ice, A trodden track; UV1: x shelter, y lee drift
	const FVector2D Wind = FVector2D(0.92f, 0.38f).GetSafeNormal(); // map (x, z): down off the glacier
	TArray<FLinearColor> Col; Col.SetNumZeroed(NX * NY);
	TArray<FVector2D> Uv1; Uv1.SetNumZeroed(NX * NY);
	ParallelFor(NY, [&](int32 J)
	{
		for (int32 I = 0; I < NX; ++I)
		{
			const float Mx = AY[J] * 0.01f, Mz = AX[I] * 0.01f;
			const FVector2D P(Mx, Mz);
			const bool bField = FMath::Abs(Mx) < 440.f && FMath::Abs(Mz) < 310.f;
			const FVector N = Normal(AX[I], AY[J]);
			const float Slope = 1.f - N.Z, Hm = Hat(I, J) * 0.01f;
			const float D = bField ? RockDepth(Mx, Mz) : 50.f;
			// rock: steep ground and wind-scoured crests; the far faces by slope alone
			float Rock = Smooth(0.17f, 0.36f, Slope + 0.07f * LFbm(Mx / 6.f, Mz / 6.f, 2, 51));
			if (bField) Rock = FMath::Max(Rock, Smooth(0.5f, 5.f, D) * Smooth(0.07f, 0.22f, Slope) * 0.9f);
			else Rock = FMath::Max(Rock, Smooth(0.12f, 0.3f, Slope) * (0.6f + 0.4f * WRidged(Mx / 60.f, Mz / 60.f, 3, 55)));
			// the highest peaks hold their snow except on the steepest faces
			if (Hm > 260.f) Rock *= Smooth(0.2f, 0.4f, Slope);
			// ice: the basin, the icefall, blue patches down the chimney, the stream in the gorge
			float Ice = 0.f;
			if (bField)
			{
				Ice = 1.f - Smooth(GlacierIce - 1.5f, GlacierIce + 3.f, FVector2D::Distance(P, FVector2D(GlacierX, 0.f)));
				const float It = IcefallT(Mx, Mz);
				if (It > 0.f) Ice = FMath::Max(Ice, Smooth(0.f, 10.f, It) * (0.55f + 0.45f * LNoise(Mx / 8.f, Mz / 8.f, 61)));
				if (Mx < -62.f && Mx > -150.f) Ice = FMath::Max(Ice, 0.7f * (1.f - Smooth(2.f, ChimneyHalf, ChimneyDist(P))) * Smooth(0.35f, 0.6f, LNoise(Mx / 6.f, Mz / 6.f, 63)));
				if (Hm < GorgeFloor + 12.f) Ice = FMath::Max(Ice, Smooth(GorgeFloor + 9.f, GorgeFloor + 2.f, Hm));
				// the icefall is ice all through: its steps are blue walls, not rock
				if (It > 4.f) { Ice = FMath::Max(Ice, 0.85f); Rock *= 0.1f; }
			}
			// wind-packed crust: on the weather side and in long streaks down the wind
			const float Lee = FMath::Clamp((N.Y * Wind.X + N.X * Wind.Y) * 3.f, -1.f, 1.f);
			const float Along = Mx * Wind.X + Mz * Wind.Y, Across = -Mx * Wind.Y + Mz * Wind.X;
			const float Packed = FMath::Clamp(0.3f + 0.45f * LFbm(Along / 34.f, Across / 8.f, 3, 57) - Lee * 0.35f, 0.f, 1.f);
			// tracks, and the churned yards
			float Track = 0.f;
			if (bField && D < 0.f)
			{
				Track = (1.f - Smooth(1.4f, 3.6f, TrackDist(P))) * (0.7f + 0.3f * LNoise(Mx / 3.f, Mz / 3.f, 59));
				const float Yard = 1.f - Smooth(BaseR - 8.f, BaseR + 3.f, FVector2D::Distance(FVector2D(Mx, FMath::Abs(Mz)), FVector2D(0.f, Spawn)));
				Track = FMath::Max(Track, Yard * 0.55f);
				Track = FMath::Max(Track, 0.5f * (1.f - Smooth(20.f, 30.f, FVector2D::Distance(P, FVector2D(MineX, 0.f)))));
				Track = FMath::Max(Track, 0.4f * (1.f - Smooth(16.f, 24.f, P.Size())));
				if (InAdit(P)) Track = 1.f; // the gallery's floor is bare trodden grit
			}
			Col[J * NX + I] = FLinearColor(Packed, Rock, Ice, FMath::Clamp(Track * (1.f - Rock) * (1.f - Ice), 0.f, 1.f));
			// lee hollows gather the storm's snow: downwind faces and dips below their surroundings
			float Hollow = 0.f;
			if (bField)
			{
				float Avg = 0.f;
				for (int32 k = 0; k < 4; ++k) { const float A = k * PI * 0.5f; Avg += HeightCm(AX[I] + FMath::Cos(A) * 600.f, AY[J] + FMath::Sin(A) * 600.f); }
				Hollow = FMath::Clamp((Avg * 0.25f - Hat(I, J)) * 0.006f, 0.f, 1.f);
			}
			Uv1[J * NX + I] = FVector2D(bField ? Shelter(P) : 0.f, FMath::Clamp(FMath::Max(Lee, 0.f) * 0.8f + Hollow, 0.f, 1.f));
		}
	});

	// ---- the look
	UMaterialInterface* Base = FRobotWinterArt::Material(TEXT("M_FP_Terrain"));
	if (!Base) Base = FRobotVillageArt::WinterTerrainMaterial();
	if (Base) WGround = UMaterialInstanceDynamic::Create(Base, this);
	UMaterialInterface* M = WGround ? static_cast<UMaterialInterface*>(WGround) : FRobotArt::Surface(this, FRobotSurface(FLinearColor(0.85f, 0.88f, 0.93f), 0.f, 0.7f).Base(TEXT("Grain"), 1.f).Detail(TEXT("Grain"), 7.f, 0.4f));
	WNeedles = FRobotArt::Surface(this, FRobotSurface(URobotDuelDataSubsystem::HexColor(TEXT("#24382c")), 0.f, 0.88f).Base(TEXT("VNeedles"), 3.f).Detail(TEXT("Grain"), 6.f, 0.5f));
	WNeedles2 = FRobotArt::Surface(this, FRobotSurface(URobotDuelDataSubsystem::HexColor(TEXT("#1b2c24")), 0.f, 0.9f).Base(TEXT("VNeedles"), 2.6f).Detail(TEXT("Grain"), 5.f, 0.55f));
	SnowMat();

	// ---- the mesh, in chunks; collision where shots can reach
	const int32 Step = 64;
	for (int32 J0 = 0; J0 < NY - 1; J0 += Step)
		for (int32 I0 = 0; I0 < NX - 1; I0 += Step)
		{
			const int32 I1 = FMath::Min(I0 + Step, NX - 1), J1 = FMath::Min(J0 + Step, NY - 1);
			const int32 W = I1 - I0 + 1;
			TArray<FVector> V; TArray<int32> T; TArray<FVector> Nm; TArray<FVector2D> Uv, UvB; TArray<FLinearColor> Vc; TArray<FProcMeshTangent> Tg;
			for (int32 J = J0; J <= J1; ++J)
				for (int32 I = I0; I <= I1; ++I)
				{
					V.Add(FVector(AX[I], AY[J], Hat(I, J)));
					Nm.Add(Normal(AX[I], AY[J]));
					Uv.Add(FVector2D(AY[J] * 0.01f, AX[I] * 0.01f));
					UvB.Add(Uv1[J * NX + I]);
					Vc.Add(Col[J * NX + I]);
					Tg.Add(FProcMeshTangent(FVector(0.f, 1.f, 0.f), false));
				}
			for (int32 J = 0; J < J1 - J0; ++J)
				for (int32 I = 0; I < I1 - I0; ++I)
				{
					const int32 A = J * W + I, B = A + 1, C = A + W, D = C + 1;
					T.Append({ A, D, B, A, C, D });
				}
			// Unreal X = map z, Unreal Y = map x
			const bool bCollide = AX[I1] > -36000.f && AX[I0] < 36000.f && AY[J1] > -42000.f && AY[J0] < 52000.f;
			UProceduralMeshComponent* Pm = NewObject<UProceduralMeshComponent>(this);
			Pm->SetupAttachment(RootComponent);
			Pm->SetMobility(EComponentMobility::Static);
			Pm->bUseAsyncCooking = false;
			Pm->SetCollisionProfileName(bCollide ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
			// Robot locomotion follows the authoritative height sampler. A flat hull
			// box must not snag its leading lower edge on every uphill snow triangle.
			// Pawn-only FrostWall boxes still block cliffs; shots and debris hit this mesh.
			Pm->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore);
			Pm->SetCanEverAffectNavigation(false);
			Pm->CreateMeshSection_LinearColor(0, V, T, Nm, Uv, UvB, TArray<FVector2D>(), TArray<FVector2D>(), Vc, Tg, bCollide);
			Pm->SetMaterial(0, M);
			Pm->SetCastShadow(true);
			Pm->ComponentTags.Add(TEXT("Ground"));
			Pm->ComponentTags.Add(TEXT("FrostGround")); // FRobotFx::SurfaceAt asks the layout: snow, ice or rock
			Pm->RegisterComponent();
			Chunks.Add(Pm);
		}
	(void)Map;
}

UMaterialInterface* ARobotVillageScenery::GroundMat() const
{
	return WGround ? static_cast<UMaterialInterface*>(WGround) : nullptr;
}

UMaterialInterface* ARobotVillageScenery::SnowMat()
{
	if (!WSnow)
	{
		if (UMaterialInterface* M = FRobotWinterArt::Material(TEXT("MI_FP_Snow"))) WSnow = UMaterialInstanceDynamic::Create(M, this);
		else WSnow = FRobotArt::Surface(this, FRobotSurface(URobotDuelDataSubsystem::HexColor(TEXT("#eef3fb")), 0.f, 0.58f).Base(TEXT("Grain"), 1.5f).Detail(TEXT("Grain"), 6.f, 0.18f));
	}
	return WSnow;
}

void ARobotVillageScenery::SetSnowCover(float Cover)
{
	// the look of fresh snow is the materials' (MPC_Frost, driven by ARobotWeather); here: what the trees carry
	SnowCover = FMath::Clamp(Cover, 0.f, 1.f);
	const float C = SnowCover;
	if (WGround && !FRobotWinterArt::HasArt() && FRobotVillageArt::WinterTerrainMaterial()) WGround->SetScalarParameterValue(TEXT("SnowCover"), C);
	if (WNeedles) WNeedles->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(URobotDuelDataSubsystem::HexColor(TEXT("#24382c")), URobotDuelDataSubsystem::HexColor(TEXT("#7d918c")), C * 0.7f));
	if (WNeedles2) WNeedles2->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(URobotDuelDataSubsystem::HexColor(TEXT("#1b2c24")), URobotDuelDataSubsystem::HexColor(TEXT("#6c807b")), C * 0.7f));
	// fresh snow settles back on trees that were shaken bare (not on burnt ones)
	if (LastCover >= 0.f && C > LastCover + 0.02f)
	{
		const float Grow = (C - LastCover) * 1.5f;
		for (int32 i = 0; i < Trees.Num(); ++i)
		{
			FTree& T = Trees[i];
			if (T.bFar || T.Snow >= 1.f || T.bBurnt || T.Burn >= 0.f) continue;
			T.Snow = FMath::Min(1.f, T.Snow + Grow);
			Wake(i);
		}
		LastCover = C;
	}
	else if (LastCover < 0.f || C < LastCover) LastCover = C;
}

void ARobotVillageScenery::Drift(const FVector& WorldCm, const FVector& SizeM, float YawDeg)
{
	Box(TEXT("w_drift"), FRobotShapes::Sphere(), SnowMat(), WorldCm, FRotator(0.f, YawDeg, 0.f), SizeM, false, true, 260.f);
}

void ARobotVillageScenery::IceSheet(UMaterialInterface* Ice)
{
	// the basin's ice is part of the ground now (vertex colour B); nothing to lay over it
	(void)Ice;
}

// ------------------------------------------------------------------ light

void ARobotVillageScenery::TuneWinterLight()
{
	// a clear, cold afternoon high in the mountains: a low amber sun raking across the pass, deep blue shade, thin
	// haze in the valleys. ARobotWeather takes it from here and moves every value as the weather turns.
	UWorld* W = GetWorld();
	for (TActorIterator<ADirectionalLight> It(W); It; ++It)
	{
		It->SetActorRotation(FRotator(-27.f, 118.f, 0.f));
		if (UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
		{
			L->SetIntensity(11.f);
			L->SetLightColor(URobotDuelDataSubsystem::HexColor(TEXT("#ffe6c4")));
			L->SetLightSourceAngle(0.6f);
			L->SetVolumetricScatteringIntensity(2.f);
			L->SetEnableLightShaftOcclusion(true);
			L->SetEnableLightShaftBloom(true);
			L->SetBloomScale(0.08f);
			L->SetBloomThreshold(5.f);
			L->ContactShadowLength = 0.03f;
			// the pass is 700 m across: shadows have to reach the far cliffs
			L->DynamicShadowDistanceMovableLight = 60000.f;
			L->SetDynamicShadowCascades(4);
			L->CascadeDistributionExponent = 3.2f;
			L->MarkRenderStateDirty();
		}
	}
	for (TActorIterator<ASkyLight> It(W); It; ++It)
		if (USkyLightComponent* C = It->GetLightComponent())
		{
			C->bRealTimeCapture = true;
			C->SetIntensity(2.3f);
			C->SetLightColor(URobotDuelDataSubsystem::HexColor(TEXT("#cfe0fb")));
			C->MarkRenderStateDirty();
			C->RecaptureSky();
		}
	for (TActorIterator<AExponentialHeightFog> It(W); It; ++It)
		if (UExponentialHeightFogComponent* F = It->GetComponent())
		{
			F->SetFogDensity(0.0045f);
			F->SetFogHeightFalloff(0.06f);
			F->SetStartDistance(3000.f);
			F->SetFogInscatteringColor(URobotDuelDataSubsystem::HexColor(TEXT("#b4c9e8")));
			F->SetVolumetricFog(true);
			F->SetVolumetricFogScatteringDistribution(0.8f);
			F->SetVolumetricFogExtinctionScale(0.4f);
			F->SetVolumetricFogDistance(9000.f);
		}
	for (TActorIterator<APostProcessVolume> It(W); It; ++It)
	{
		if (It->Tags.Contains(TEXT("RobotVideoSettings"))) continue;
		FPostProcessSettings& S = It->Settings;
		// snow is bright: hold the exposure down a touch so it keeps its texture
		S.bOverride_AutoExposureBias = true; S.AutoExposureBias = -0.15f;
		S.bOverride_VignetteIntensity = true; S.VignetteIntensity = 0.28f;
		S.bOverride_ColorSaturation = true; S.ColorSaturation = FVector4(0.96f, 0.98f, 1.02f, 1.f);
		S.bOverride_ColorContrast = true; S.ColorContrast = FVector4(1.08f, 1.08f, 1.08f, 1.f);
		S.bOverride_ColorGain = true; S.ColorGain = FVector4(0.98f, 1.f, 1.04f, 1.f);
		// cold blue-grey shade against the warm sun
		S.bOverride_ColorGainShadows = true; S.ColorGainShadows = FVector4(0.93f, 0.98f, 1.1f, 1.f);
		S.bOverride_WhiteTemp = true; S.WhiteTemp = 6900.f;
		S.bOverride_AmbientOcclusionIntensity = true; S.AmbientOcclusionIntensity = 0.7f;
		S.bOverride_AmbientOcclusionRadius = true; S.AmbientOcclusionRadius = 150.f;
		S.bOverride_BloomIntensity = true; S.BloomIntensity = 0.55f;
		S.bOverride_LumenSceneLightingQuality = true; S.LumenSceneLightingQuality = 1.f;
		S.bOverride_LumenSceneDetail = true; S.LumenSceneDetail = 1.f;
		S.bOverride_LumenFinalGatherQuality = true; S.LumenFinalGatherQuality = 1.f;
		S.bOverride_LumenReflectionQuality = true; S.LumenReflectionQuality = 1.f;
		S.bOverride_FilmGrainIntensity = true; S.FilmGrainIntensity = 0.025f;
	}
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AActor* A = W->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, P))
	{
		UVolumetricCloudComponent* C = NewObject<UVolumetricCloudComponent>(A);
		A->SetRootComponent(C);
		C->SetLayerBottomAltitude(3.6f);
		C->SetLayerHeight(6.f);
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst")))
			C->SetMaterial(M);
		C->RegisterComponent();
		A->Tags.Add(TEXT("RobotClouds"));
		Extra.Add(A);
	}
	SetSnowCover(0.f);
}
