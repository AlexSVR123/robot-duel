// Alesino in October: the village scenery's autumn side. The trees are the generated birches, maples, limes, oaks,
// apples and shrubs of /Game/Alesino (Tools/Alesino/make_trees.py): a still trunk that carries the collision and a
// crown mesh of limbs, twigs and leaf cards with three LODs. The crown's wind is in its material (M_AL_Foliage reads
// MPC_Autumn, which ARobotAutumnWind drives: one steady wind and its gusts for every tree, the grass and the flying
// leaves); here each tree gets its place in that wind (shelter), its autumn colour and how bare it already is as
// per-instance data, and joins the living trees of ARobotVillageScenery, so shells and blasts still shake it, strip
// leaves off it (the limbs stay) and can set it alight.
// Also here: the grass and the fallen leaves on the ground, and the low sun after rain.
#include "RobotVillageScenery.h"
#include "RobotAutumnArt.h"
#include "RobotVillageLayout.h"
#include "RobotArt.h"
#include "RobotDuelData.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/HierarchicalInstancedStaticMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Math/RandomStream.h"

namespace
{
	/** Tools/Alesino/make_trees.py writes these sizes to Saved/AlesinoGenerated/trees.json (m).
	 *  Clear = where the crown starts / height. Turn0..Turn1 = the species' colour in mid October on the leaf ramp
	 *  (0 green, 0.3 yellow-green, 0.5 gold, 0.7 orange, 0.88 red-brown, 1 brown); Spread = how mixed one crown is;
	 *  Bare0..Bare1 = the share of leaves already down. */
	struct FLeafyKind { const TCHAR* Name; int32 Species; float Height, CrownR, CrownZ, Clear, Freq; const TCHAR* Bark; const TCHAR* Twig; float Turn0, Turn1, Spread, Bare0, Bare1; };
	const FLeafyKind GLeafy[] = {
		{ TEXT("BirchA"), 0, 14.5f, 3.f, 10.3f, 0.32f, 0.8f, TEXT("MI_AL_BarkBirch"), TEXT("MI_AL_BarkBirchW"), 0.4f, 0.54f, 0.34f, 0.3f, 0.55f },
		{ TEXT("BirchB"), 0, 12.47f, 2.32f, 8.85f, 0.32f, 0.9f, TEXT("MI_AL_BarkBirch"), TEXT("MI_AL_BarkBirchW"), 0.38f, 0.52f, 0.34f, 0.3f, 0.6f },
		{ TEXT("MapleA"), 1, 11.5f, 4.7f, 7.7f, 0.24f, 0.6f, TEXT("MI_AL_BarkBrown"), TEXT("MI_AL_BarkBrownW"), 0.46f, 0.8f, 0.62f, 0.15f, 0.4f },
		{ TEXT("MapleB"), 1, 9.66f, 3.61f, 6.47f, 0.24f, 0.7f, TEXT("MI_AL_BarkBrown"), TEXT("MI_AL_BarkBrownW"), 0.44f, 0.78f, 0.62f, 0.15f, 0.45f },
		{ TEXT("LimeA"), 2, 13.f, 4.1f, 8.58f, 0.22f, 0.55f, TEXT("MI_AL_BarkBrown"), TEXT("MI_AL_BarkBrownW"), 0.26f, 0.46f, 0.4f, 0.3f, 0.55f },
		{ TEXT("LimeB"), 2, 10.4f, 2.88f, 6.86f, 0.22f, 0.65f, TEXT("MI_AL_BarkBrown"), TEXT("MI_AL_BarkBrownW"), 0.24f, 0.44f, 0.4f, 0.3f, 0.6f },
		{ TEXT("OakA"), 3, 13.5f, 6.1f, 8.78f, 0.2f, 0.45f, TEXT("MI_AL_BarkOak"), TEXT("MI_AL_BarkOakW"), 0.84f, 1.f, 0.3f, 0.04f, 0.2f },
		{ TEXT("AppleA"), 4, 4.7f, 2.8f, 3.15f, 0.24f, 1.1f, TEXT("MI_AL_BarkBrown"), TEXT("MI_AL_BarkBrownW"), 0.08f, 0.34f, 0.42f, 0.12f, 0.35f },
		{ TEXT("AppleB"), 4, 4.23f, 2.52f, 2.83f, 0.24f, 1.2f, TEXT("MI_AL_BarkBrown"), TEXT("MI_AL_BarkBrownW"), 0.08f, 0.34f, 0.42f, 0.12f, 0.4f },
		{ TEXT("BushA"), 5, 2.5f, 1.5f, 1.38f, 0.f, 1.6f, nullptr, TEXT("MI_AL_BarkBrownW"), 0.06f, 0.6f, 0.5f, 0.08f, 0.4f },
		{ TEXT("BushB"), 5, 2.f, 0.96f, 1.1f, 0.f, 1.8f, nullptr, TEXT("MI_AL_BarkBrownW"), 0.06f, 0.55f, 0.5f, 0.08f, 0.4f },
	};
	FLinearColor AHex(const TCHAR* H) { return URobotDuelDataSubsystem::HexColor(H); }
}

int32 ARobotVillageScenery::LeafyKinds() { return UE_ARRAY_COUNT(GLeafy); }

void ARobotVillageScenery::Leafy(const FVector2D& P, int32 Kind, float Sc, float YawDeg, bool bSolid, bool bFar, float Turn, float Bare)
{
	using A = FRobotAutumnArt;
	Kind = FMath::Clamp(Kind, 0, int32(UE_ARRAY_COUNT(GLeafy)) - 1);
	const FLeafyKind& K = GLeafy[Kind];
	UStaticMesh* Tm = K.Bark ? A::Mesh(*FString::Printf(TEXT("Tree_%s_trunk"), K.Name)) : nullptr;
	UStaticMesh* Cm = A::Mesh(*FString::Printf(TEXT("Tree_%s_crown"), K.Name));
	UMaterialInterface* Bark = K.Bark ? A::Mat(K.Bark) : nullptr;
	UMaterialInterface* Twig = A::Mat(K.Twig);
	UMaterialInterface* Leaves = LeafyFoliage ? LeafyFoliage.Get() : A::Mat(TEXT("M_AL_Foliage"));
	if (!Cm || !Leaves || !Twig)
	{
		// the art is not imported: the old trees stand in
		Tree(P, K.Species == 0 ? 1 : K.Species == 4 ? 2 : K.Species == 5 ? 5 : 0, Sc, bSolid, bFar);
		return;
	}
	FRandomStream Rng(int32(P.X * 131.f) ^ int32(P.Y * 977.f) ^ (Kind * 7919));
	// a wood is never one colour: the species sets the range, the place and the tree pick within it
	if (Turn < 0.f) Turn = FMath::Lerp(K.Turn0, K.Turn1, FMath::Clamp(Rng.FRand() * 0.7f + RobotAlesino::Hash01(P * 0.05f, 31) * 0.3f, 0.f, 1.f));
	const float Shelter = ShelterFn ? ShelterFn(P) : RobotAlesino::Shelter(P);
	// trees in the open wind have lost more than those behind a house
	if (Bare < 0.f) Bare = FMath::Clamp(FMath::Lerp(K.Bare0, K.Bare1, Rng.FRand()) + (0.3f - Shelter) * 0.2f, 0.f, 0.92f);
	const FVector Base(P.Y * 100.f, P.X * 100.f, H(P) * 100.f - 6.f);
	const FTransform X(FRotator(0.f, YawDeg, 0.f), Base, FVector(Sc));
	const int32 G = bFar ? 5000 + FMath::FloorToInt((P.X + 3000.f) / 160.f) + 60 * FMath::FloorToInt((P.Y + 3000.f) / 160.f) : TreeGroup(P);
	auto Key = [&](const TCHAR* Part) { return FName(*FString::Printf(TEXT("tL%d%s_%d"), Kind, Part, G)); };

	// ---- the trunk never moves (its instance is not a part), so it carries the collision
	if (Tm && Bark)
	{
		const FName Tk = Key(bSolid ? TEXT("tc") : TEXT("t"));
		const bool bNew = !Isms.Contains(Tk);
		Add(Tk, Tm, Bark, X, bSolid, true);
		if (bNew) if (UInstancedStaticMeshComponent* C = Isms.FindRef(Tk))
		{
			C->bUseGpuLodSelection = true;
			if (bSolid) C->ComponentTags.AddUnique(TEXT("NavTreeTrunk"));
			C->MarkRenderStateDirty();
		}
	}
	// ---- the crown: limbs and twigs (slot bark) and the leaf cards (slot leaves)
	const FName Ck = Key(TEXT("c"));
	const bool bNewCrown = !Isms.Contains(Ck);
	const int32 Ci = Add(Ck, Cm, Twig, X, false, true);
	UInstancedStaticMeshComponent* Crown = Isms.FindRef(Ck);
	if (Ci == INDEX_NONE || !Crown) return;
	if (bNewCrown)
	{
		A::Slot(Crown, TEXT("bark"), Twig);
		A::Slot(Crown, TEXT("leaves"), Leaves);
		Crown->SetNumCustomDataFloats(4);
		Crown->bUseGpuLodSelection = true; // each tree picks its own LOD, not the whole batch by its bounds
		Crown->SetAffectDistanceFieldLighting(false);
		Crown->SetWorldPositionOffsetDisableDistance(bFar ? 9000 : 15000);
		Crown->MarkRenderStateDirty();
	}
	// per-instance data (M_AL_Foliage): 0 leaves lost, 1 how far it has turned, 2 how mixed its leaves are, 3 shelter
	Crown->SetCustomDataValue(Ci, 0, Bare, false);
	Crown->SetCustomDataValue(Ci, 1, Turn, false);
	Crown->SetCustomDataValue(Ci, 2, K.Spread * Rng.FRandRange(0.8f, 1.2f), false);
	Crown->SetCustomDataValue(Ci, 3, Shelter, true);
	if (bFar) return; // trees beyond the field only stand there

	FTree T;
	T.Base = Base; T.bFar = false; T.bLeafy = true;
	T.Look = 100 + FMath::RoundToInt(Turn * 100.f); // Shed() reads the leaf colour back from it
	T.Height = K.Height * Sc * 100.f;
	T.Freq = K.Freq / FMath::Sqrt(Sc) * Rng.FRandRange(0.92f, 1.08f);
	T.Mass = Sc * K.Height / 11.f;
	T.Bare = T.Bare0 = Bare; T.Turn = Turn;
	T.LeafShape = K.Species == 0 ? 0 : K.Species == 1 ? 2 : K.Species == 3 ? 3 : 1;
	const float CrownBase = K.Clear * K.Height * Sc * 100.f, Half = (T.Height - CrownBase) * 0.5f;
	T.Pivot = Base + FVector(0.f, 0.f, FMath::Max(CrownBase * 0.7f, 30.f));
	T.Crown = Base + FVector(0.f, 0.f, CrownBase + Half);
	T.CrownR = K.CrownR * Sc * 100.f;
	// what hides a robot behind it: balls of leaves through the crown, not one solid ball (FoliageTransmission);
	// the first is the one the crown mesh hangs on
	const float Rc = T.CrownR * 0.46f;
	{ FCluster Cl; Cl.Rest = T.Crown; Cl.Radius = FMath::Max(Rc, T.CrownR * 0.5f); T.Clusters.Add(Cl); }
	for (int32 Level = -1; Level <= 1; ++Level)
	{
		const float Zc = Level * Half * 0.56f, Rr = T.CrownR * (Level == 0 ? 0.56f : 0.4f);
		const float A0 = Rng.FRandRange(0.f, 2.f * PI);
		for (int32 k = 0; k < 3; ++k)
		{
			const float An = A0 + k * 2.f * PI / 3.f;
			FCluster Cl;
			Cl.Rest = T.Crown + FVector(FMath::Cos(An) * Rr, FMath::Sin(An) * Rr, Zc);
			Cl.Radius = Rc * Rng.FRandRange(0.85f, 1.1f);
			T.Clusters.Add(Cl);
		}
	}
	{ FPart Pt; Pt.Ism = Crown; Pt.Index = Ci; Pt.Rest = X; Pt.Cluster = 0; Pt.Kind = 1; T.LeafPart = T.Parts.Add(Pt); }
	// the charred skin a fire leaves on the trunk (hidden until then)
	if (Tm) if (UMaterialInterface* Char = A::Mat(TEXT("MI_AL_Char")))
	{
		FTransform Xc = X; Xc.SetScale3D(FVector(Sc * 1.04f, Sc * 1.04f, Sc));
		FTransform Hidden = Xc; Hidden.SetScale3D(FVector(0.001f));
		const FName Hk = Key(TEXT("ch"));
		const int32 Hi = Add(Hk, Tm, Char, Hidden, false, true);
		if (UInstancedStaticMeshComponent* C = Isms.FindRef(Hk)) if (Hi != INDEX_NONE)
		{
			FPart Pt; Pt.Ism = C; Pt.Index = Hi; Pt.Rest = Xc; Pt.Cluster = -2; Pt.Kind = 3;
			T.Parts.Add(Pt);
		}
	}
	const int32 Ti = Trees.Add(MoveTemp(T));
	TreeCells.FindOrAdd(FIntPoint(FMath::FloorToInt(Base.X / 2000.f), FMath::FloorToInt(Base.Y / 2000.f))).Add(Ti);
}

void ARobotVillageScenery::LeafSources(const FVector& Near, float RangeCm, TArray<FLeafSource>& Out) const
{
	const int32 X0 = FMath::FloorToInt((Near.X - RangeCm) / 2000.f), X1 = FMath::FloorToInt((Near.X + RangeCm) / 2000.f);
	const int32 Y0 = FMath::FloorToInt((Near.Y - RangeCm) / 2000.f), Y1 = FMath::FloorToInt((Near.Y + RangeCm) / 2000.f);
	for (int32 Cx = X0; Cx <= X1; ++Cx)
		for (int32 Cy = Y0; Cy <= Y1; ++Cy)
			if (const TArray<int32>* Cell = TreeCells.Find(FIntPoint(Cx, Cy)))
				for (int32 Ti : *Cell)
				{
					const FTree& T = Trees[Ti];
					if (!T.bLeafy || T.bBurnt || T.Burn >= 0.f || T.Bare > 0.96f || FVector::DistSquared2D(T.Crown, Near) > RangeCm * RangeCm) continue;
					FLeafSource S; S.Centre = T.Crown; S.Radius = T.CrownR; S.Leaves = 1.f - T.Bare; S.Turn = T.Turn; S.GroundZ = T.Base.Z + 6.f; S.Shape = T.LeafShape;
					Out.Add(S);
				}
}

void ARobotVillageScenery::Litter(const FVector& WorldCm, const FVector& Normal, float SizeM, float YawDeg, float Turn, float Density)
{
	using A = FRobotAutumnArt;
	static const FName Key(TEXT("ag_litter"));
	UInstancedStaticMeshComponent* C = Isms.FindRef(Key);
	if (!C)
	{
		UStaticMesh* Card = A::Mesh(TEXT("LitterCard"));
		UMaterialInterface* M = A::Mat(TEXT("M_AL_Litter"));
		if (!Card || !M) return;
		C = Ism(Key, Card, M, false, false, 75.f, true);
		if (!C) return;
		C->SetNumCustomDataFloats(3);
	}
	const FQuat Q = FQuat::FindBetweenNormals(FVector::UpVector, Normal.GetSafeNormal(1e-4f, FVector::UpVector)) * FQuat(FVector::UpVector, FMath::DegreesToRadians(YawDeg));
	const int32 I = C->AddInstance(FTransform(Q, WorldCm + Normal * 2.5f, FVector(SizeM, SizeM, 1.f)), true);
	// per-instance data (M_AL_Litter): 0 the leaves' colour, 1 how mixed, 2 how many of the card's leaves show
	C->SetCustomDataValue(I, 0, Turn, false);
	C->SetCustomDataValue(I, 1, 0.55f, false);
	C->SetCustomDataValue(I, 2, FMath::Clamp(Density, 0.05f, 1.f), false);
}

void ARobotVillageScenery::AutumnScatter(TFunctionRef<int32(const FVector2D&)> Ground)
{
	using A = FRobotAutumnArt;
	UStaticMesh* Tuft = A::Mesh(TEXT("GrassTuft"));
	UMaterialInterface* Grass = A::Mat(TEXT("M_AL_Grass"));
	FRandomStream Rng(4242);
	if (Tuft && Grass) Ism(TEXT("ag_grass"), Tuft, Grass, false, false, 58.f, true);
	// dead reeds round the pond: the same tufts, tall and straw-coloured
	UMaterialInstanceDynamic* Reed = nullptr;
	if (Tuft && Grass)
	{
		Reed = UMaterialInstanceDynamic::Create(Grass, this);
		Reed->SetVectorParameterValue(TEXT("Green"), FLinearColor(0.2f, 0.19f, 0.07f));
		Reed->SetVectorParameterValue(TEXT("Straw"), FLinearColor(0.5f, 0.4f, 0.2f));
		Ism(TEXT("ag_reed"), Tuft, Reed, false, false, 80.f, true);
	}
	const float Lim = Radius + 26.f, Sp = 1.45f;
	const FVector2D Wd = RobotAlesino::WindDir();
	for (float Z = -Lim; Z <= Lim; Z += Sp)
		for (float X = -Lim; X <= Lim; X += Sp)
		{
			const FVector2D P(X + Rng.FRandRange(-0.7f, 0.7f) * Sp, Z + Rng.FRandRange(-0.7f, 0.7f) * Sp);
			const float Rr = P.Size();
			// (the random numbers are drawn whether or not the spot is used, so one change does not reshuffle the map)
			const float R1 = Rng.FRand(), R2 = Rng.FRand(), R3 = Rng.FRand(), R4 = Rng.FRand();
			if (Rr > Lim) continue;
			const float Hg = H(P);
			const float Pe = RobotAlesino::PondE(P);
			if (Pe < 1.6f && Hg < PondLevel + 0.04f) continue; // under water
			const FVector At(P.Y * 100.f, P.X * 100.f, Hg * 100.f);
			// 0 = nothing lies here (inside a building, under a greenhouse), 1 = a road, path or yard (leaves only), 2 = open ground
			const int32 Kind = Ground(P);
			if (Kind <= 0) continue;
			const bool bOpen = Kind >= 2;
			const float Lf = LeafFall(P);
			if (Tuft && Grass && bOpen)
			{
				if (Pe < 1.9f && Hg < PondLevel + 0.5f)
				{
					// the pond's edge: reeds
					if (R1 < 0.75f) Add(TEXT("ag_reed"), Tuft, Reed, FTransform(FRotator(0.f, R2 * 360.f, 0.f), At, FVector(0.5f + R3 * 0.4f, 0.5f + R3 * 0.4f, 2.6f + R4 * 1.6f)), false, false, 80.f);
				}
				else if (R1 > Lf * 0.55f)
				{
					// tired autumn grass, thinner under a carpet of leaves; left longer outside the mown yards
					const float S = (0.75f + R3 * 0.6f) * (Rr > Radius ? 1.25f : 1.f);
					Add(TEXT("ag_grass"), Tuft, Grass, FTransform(FRotator(0.f, R2 * 360.f, 0.f), At, FVector(S, S, S * (0.7f + R4 * 0.6f))), false, false, 58.f);
				}
			}
			// fallen leaves: single distinct leaves lying where the ground map says they gather (on the grass, the
			// paths and the road's edges alike), thick in the lee pockets, a thin scatter elsewhere
			if (Rr < Radius + 12.f && Lf > 0.05f && R4 < FMath::Min(1.f, Lf * 2.4f + 0.1f) * (bOpen ? 1.f : 0.55f))
			{
				const int32 N = Lf > 0.6f ? 2 : 1;
				for (int32 k = 0; k < N; ++k)
				{
					const FVector2D Q = P + FVector2D(Rng.FRandRange(-0.6f, 0.6f), Rng.FRandRange(-0.6f, 0.6f)) + Wd * (k * 0.5f);
					const FVector Aq(Q.Y * 100.f, Q.X * 100.f, H(Q) * 100.f);
					// older, wetter leaves lie darker; fresh ones are the colours of the trees above
					const float Tn = FMath::Clamp(0.42f + Rng.FRand() * 0.36f + (Lf > 0.5f ? 0.1f : 0.f) + (Rng.FRand() < 0.2f ? 0.25f : 0.f), 0.f, 1.f);
					Litter(Aq, Normal(Aq.X, Aq.Y), Rng.FRandRange(0.9f, 1.5f), Rng.FRandRange(0.f, 360.f), Tn, FMath::Clamp(Lf * 1.25f + 0.12f, 0.15f, 1.f));
				}
			}
		}
	if (UInstancedStaticMeshComponent* C = Isms.FindRef(TEXT("ag_litter"))) C->MarkRenderStateDirty();
}

void ARobotVillageScenery::TuneAutumnLight()
{
	// mid October, an afternoon after rain: a low soft sun from the south-west (the church's front and the street's
	// south side are lit, shadows run long to the north-east), a cool bright sky, thin haze, no heavy bloom
	UWorld* W = GetWorld();
	for (TActorIterator<ADirectionalLight> It(W); It; ++It)
	{
		It->SetActorRotation(FRotator(-21.f, 188.f, 0.f));
		if (UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
		{
			L->SetIntensity(8.2f);
			L->SetLightColor(AHex(TEXT("#ffe9cf")));
			L->SetLightSourceAngle(1.5f);
			L->SetVolumetricScatteringIntensity(0.6f);
			L->SetEnableLightShaftOcclusion(false);
			L->SetEnableLightShaftBloom(false);
			L->ContactShadowLength = 0.02f;
			L->MarkRenderStateDirty();
		}
	}
	for (TActorIterator<ASkyLight> It(W); It; ++It)
		if (USkyLightComponent* C = It->GetLightComponent())
		{
			C->bRealTimeCapture = true;
			C->SetIntensity(1.9f);
			C->SetLightColor(AHex(TEXT("#dbe5f0")));
			C->MarkRenderStateDirty();
			C->RecaptureSky();
		}
	for (TActorIterator<AExponentialHeightFog> It(W); It; ++It)
		if (UExponentialHeightFogComponent* F = It->GetComponent())
		{
			F->SetFogDensity(0.0055f);
			F->SetFogHeightFalloff(0.11f);
			F->SetStartDistance(3000.f);
			F->SetFogInscatteringColor(AHex(TEXT("#b9c5d2")));
			F->SetVolumetricFog(false);
		}
	for (TActorIterator<APostProcessVolume> It(W); It; ++It)
	{
		if (It->Tags.Contains(TEXT("RobotVideoSettings"))) continue;
		FPostProcessSettings& S = It->Settings;
		S.bOverride_VignetteIntensity = true; S.VignetteIntensity = 0.24f;
		S.bOverride_ColorSaturation = true; S.ColorSaturation = FVector4(1.f, 1.f, 1.f, 1.f);
		S.bOverride_ColorContrast = true; S.ColorContrast = FVector4(1.04f, 1.04f, 1.04f, 1.f);
		S.bOverride_ColorGain = true; S.ColorGain = FVector4(1.01f, 1.f, 0.99f, 1.f);
		S.bOverride_AmbientOcclusionIntensity = true; S.AmbientOcclusionIntensity = 0.8f;
		S.bOverride_AmbientOcclusionRadius = true; S.AmbientOcclusionRadius = 120.f;
		S.bOverride_BloomIntensity = true; S.BloomIntensity = 0.32f;
		// a low sun leaves most of the picture in open shade: lift the exposure so the shade reads as daylight
		S.bOverride_AutoExposureBias = true; S.AutoExposureBias = 0.55f;
		S.bOverride_LensFlareIntensity = true; S.LensFlareIntensity = 0.f;
		S.bOverride_SceneFringeIntensity = true; S.SceneFringeIntensity = 0.f;
		S.bOverride_FilmGrainIntensity = true; S.FilmGrainIntensity = 0.02f;
	}
	// broken cloud after the rain (the engine's simple cloud material)
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if (AActor* A = W->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, P))
	{
		UVolumetricCloudComponent* C = NewObject<UVolumetricCloudComponent>(A);
		A->SetRootComponent(C);
		C->SetLayerBottomAltitude(1.6f);
		C->SetLayerHeight(4.f);
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/EngineSky/VolumetricClouds/m_SimpleVolumetricCloud_Inst.m_SimpleVolumetricCloud_Inst")))
			C->SetMaterial(M);
		C->RegisterComponent();
		Extra.Add(A);
	}
}
