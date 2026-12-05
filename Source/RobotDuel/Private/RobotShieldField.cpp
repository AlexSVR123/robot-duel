// The energy shield's honeycomb shell, its hit bookkeeping and its generated material (see RobotShieldField.h).
//
// Like the other generated art the material is built by the editor the first time it is missing (at editor start, and at
// match start in an editor -game run such as the release pipeline's smoke test, which is how it reaches the cooked game).
// Until it exists ShieldFieldMaterial() is null and the robot keeps the old glowing ellipsoid.
#include "RobotShieldField.h"
#include "RobotArt.h"
#include "RobotProjectile.h" // FRobotShapes

#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "Misc/PackageName.h"
#include "HAL/PlatformTime.h"
#include "UObject/Package.h"
#include "UObject/UObjectGlobals.h"

// ------------------------------------------------------------------ cells

namespace
{
	float CellSeed(int32 Index)
	{
		uint32 H = uint32(Index) * 2654435761u + 0x9e3779b9u;
		H ^= H >> 16; H *= 0x7feb352du; H ^= H >> 15; H *= 0x846ca68bu; H ^= H >> 16;
		return float(H & 0xffffff) / float(0x1000000);
	}
}

FLinearColor RobotShieldField::Color()
{
	return FLinearColor(0.25f, 0.62f, 1.f);
}

void RobotShieldField::BuildCells(int32 InFrequency, TArray<FCell>& Out)
{
	Out.Reset();
	const int32 N = FMath::Clamp(InFrequency, 1, 48);
	const double T = (1.0 + FMath::Sqrt(5.0)) * 0.5;
	const FVector3d Ico[12] = {
		FVector3d(-1, T, 0), FVector3d(1, T, 0), FVector3d(-1, -T, 0), FVector3d(1, -T, 0),
		FVector3d(0, -1, T), FVector3d(0, 1, T), FVector3d(0, -1, -T), FVector3d(0, 1, -T),
		FVector3d(T, 0, -1), FVector3d(T, 0, 1), FVector3d(-T, 0, -1), FVector3d(-T, 0, 1) };
	const int32 Faces[20][3] = {
		{ 0, 11, 5 }, { 0, 5, 1 }, { 0, 1, 7 }, { 0, 7, 10 }, { 0, 10, 11 }, { 1, 5, 9 }, { 5, 11, 4 }, { 11, 10, 2 }, { 10, 7, 6 }, { 7, 1, 8 },
		{ 3, 9, 4 }, { 3, 4, 2 }, { 3, 2, 6 }, { 3, 6, 8 }, { 3, 8, 9 }, { 4, 9, 5 }, { 2, 4, 11 }, { 6, 2, 10 }, { 8, 6, 7 }, { 9, 8, 1 } };

	// the cell centres: every face cut into N^2 triangles, the points pushed out onto the sphere and shared along the edges
	TArray<FVector3d> P;
	TArray<FIntVector> Tris;
	P.Reserve(10 * N * N + 2);
	Tris.Reserve(20 * N * N);
	auto Find = [&P](const FVector3d& V)
	{
		for (int32 I = 0; I < P.Num(); ++I) if (FVector3d::DistSquared(P[I], V) < 1e-12) return I;
		return P.Add(V);
	};
	auto At = [N](int32 I, int32 J) { return I * (N + 1) - I * (I - 1) / 2 + J; }; // row I holds N + 1 - I points
	TArray<int32> Idx;
	for (const auto& F : Faces)
	{
		const FVector3d A = Ico[F[0]].GetSafeNormal(), B = Ico[F[1]].GetSafeNormal(), C = Ico[F[2]].GetSafeNormal();
		Idx.SetNum((N + 1) * (N + 2) / 2);
		for (int32 I = 0; I <= N; ++I)
			for (int32 J = 0; J <= N - I; ++J)
				Idx[At(I, J)] = Find((A + (B - A) * (double(I) / N) + (C - A) * (double(J) / N)).GetSafeNormal());
		for (int32 I = 0; I < N; ++I)
			for (int32 J = 0; J < N - I; ++J)
			{
				Tris.Add(FIntVector(Idx[At(I, J)], Idx[At(I + 1, J)], Idx[At(I, J + 1)]));
				if (J < N - I - 1) Tris.Add(FIntVector(Idx[At(I + 1, J)], Idx[At(I + 1, J + 1)], Idx[At(I, J + 1)]));
			}
	}

	// relax: every pair of neighbouring centres is pulled or pushed towards the average spacing, like springs, so the
	// hexagons come out within about 8 % of one size (the 12 pentagons stay a little smaller, as they must). Projecting the
	// cut faces straight onto the sphere alone leaves the cells near the face centres about 26 % wider than the rest.
	TArray<TArray<int32, TInlineAllocator<6>>> Around;
	TArray<FIntPoint> Springs;
	Around.SetNum(P.Num());
	for (int32 Ti = 0; Ti < Tris.Num(); ++Ti)
		for (int32 K = 0; K < 3; ++K)
		{
			const int32 V = Tris[Ti][K], Next = Tris[Ti][(K + 1) % 3];
			Around[V].Add(Ti);
			Springs.AddUnique(FIntPoint(FMath::Min(V, Next), FMath::Max(V, Next)));
		}
	TArray<FVector3d> Push;
	for (int32 It = 0; It < 50; ++It)
	{
		double Rest = 0.0;
		for (const FIntPoint& S : Springs) Rest += FVector3d::Dist(P[S.X], P[S.Y]);
		Rest /= FMath::Max(1, Springs.Num());
		Push.Init(FVector3d::ZeroVector, P.Num());
		for (const FIntPoint& S : Springs)
		{
			const FVector3d D = P[S.Y] - P[S.X];
			const double L = FMath::Max(D.Size(), 1e-9);
			const FVector3d F = D * ((L - Rest) / L * 0.25);
			Push[S.X] += F;
			Push[S.Y] -= F;
		}
		for (int32 I = 0; I < P.Num(); ++I) P[I] = (P[I] + Push[I]).GetSafeNormal();
	}

	// the cells: a corner in the middle of every triangle round a centre, in order round it
	TArray<FVector3d> Mid;
	Mid.SetNum(Tris.Num());
	for (int32 Ti = 0; Ti < Tris.Num(); ++Ti) Mid[Ti] = (P[Tris[Ti].X] + P[Tris[Ti].Y] + P[Tris[Ti].Z]).GetSafeNormal();
	Out.SetNum(P.Num());
	for (int32 I = 0; I < P.Num(); ++I)
	{
		const FVector3d Up = P[I];
		const FVector3d Ref = FMath::Abs(Up.Z) < 0.9 ? FVector3d(0, 0, 1) : FVector3d(1, 0, 0);
		const FVector3d U = FVector3d::CrossProduct(Ref, Up).GetSafeNormal(), W = FVector3d::CrossProduct(Up, U);
		TArray<TPair<double, int32>, TInlineAllocator<6>> Order;
		for (const int32 Ti : Around[I])
		{
			const FVector3d D = Mid[Ti] - Up;
			Order.Add(TPair<double, int32>(FMath::Atan2(FVector3d::DotProduct(D, W), FVector3d::DotProduct(D, U)), Ti));
		}
		Order.Sort([](const TPair<double, int32>& A, const TPair<double, int32>& B) { return A.Key < B.Key; });
		FCell& Cell = Out[I];
		Cell.Centre = FVector3f(Up);
		Cell.Seed = CellSeed(I);
		for (const TPair<double, int32>& O : Order) Cell.Corners.Add(FVector3f(Mid[O.Value]));
	}
}

// ------------------------------------------------------------------ hits

float RobotShieldField::HitStrength(float Soaked)
{
	return FMath::Clamp(0.35f + FMath::Max(0.f, Soaked) / 32.f, 0.35f, MaxStrength);
}

int32 RobotShieldField::AddRipple(TArrayView<FRipple> Ripples, const FVector3f& Dir, float Strength)
{
	const FVector3f D = Dir.GetSafeNormal();
	if (Ripples.Num() == 0 || D.IsNearlyZero() || Strength <= 0.f) return INDEX_NONE;
	Strength = FMath::Min(Strength, MaxStrength);
	for (int32 I = 0; I < Ripples.Num(); ++I)
	{
		FRipple& R = Ripples[I];
		if (R.IsLive() && R.Age < 0.06f && FVector3f::DistSquared(R.Dir, D) < 0.01f)
		{
			R.Strength = FMath::Min(MaxStrength, FMath::Max(R.Strength, Strength) + 0.25f * FMath::Min(R.Strength, Strength));
			return I;
		}
	}
	int32 Best = 0;
	float Least = TNumericLimits<float>::Max();
	for (int32 I = 0; I < Ripples.Num(); ++I)
	{
		const float E = Ripples[I].Energy();
		if (E < Least) { Least = E; Best = I; }
	}
	FRipple& R = Ripples[Best];
	R.Dir = D; R.Strength = Strength; R.Age = 0.f;
	return Best;
}

void RobotShieldField::AgeRipples(TArrayView<FRipple> Ripples, float Dt)
{
	for (FRipple& R : Ripples)
	{
		if (R.Strength <= 0.f) continue;
		R.Age += FMath::Max(0.f, Dt);
		if (R.Age >= RippleLife) { R.Strength = 0.f; R.Age = RippleLife; }
	}
}

FVector3f RobotShieldField::CellCentre(const FVector3f& Dir)
{
	static TArray<FVector3f> Centres;
	if (Centres.Num() == 0)
	{
		TArray<FCell> Cells;
		BuildCells(Frequency, Cells);
		for (const FCell& Cell : Cells) Centres.Add(Cell.Centre);
	}
	const FVector3f D = Dir.GetSafeNormal();
	if (D.IsNearlyZero() || Centres.Num() == 0) return D;
	// on the sphere the nearest centre is the cell's own (the cells are the centres' Voronoi regions, near enough)
	int32 Best = 0;
	float Most = -2.f;
	for (int32 I = 0; I < Centres.Num(); ++I)
	{
		const float Dot = FVector3f::DotProduct(Centres[I], D);
		if (Dot > Most) { Most = Dot; Best = I; }
	}
	return Centres[Best];
}

// ------------------------------------------------------------------ the shell

UStaticMesh* RobotShieldField::Mesh()
{
	static UStaticMesh* Built = nullptr;
	static bool bTried = false;
	if (Built || bTried) return Built;
	bTried = true;

	TArray<FCell> Cells;
	BuildCells(Frequency, Cells);
	FMeshDescription MD;
	FStaticMeshAttributes Attr(MD);
	Attr.Register();
	TVertexAttributesRef<FVector3f> Pos = Attr.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Nrm = Attr.GetVertexInstanceNormals();
	TVertexInstanceAttributesRef<FVector3f> Tan = Attr.GetVertexInstanceTangents();
	TVertexInstanceAttributesRef<float> Sgn = Attr.GetVertexInstanceBinormalSigns();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
	UVs.SetNumChannels(4);
	const FPolygonGroupID Group = MD.CreatePolygonGroup();
	Attr.GetPolygonGroupMaterialSlotNames()[Group] = FName(TEXT("Field"));
	MD.ReserveNewVertices(Cells.Num() * 19);
	MD.ReserveNewVertexInstances(Cells.Num() * 19);
	MD.ReserveNewTriangles(Cells.Num() * 24);

	for (const FCell& Cell : Cells)
	{
		auto Vert = [&](const FVector3f& Toward, float Edge)
		{
			const FVector3f D = Toward.GetSafeNormal();
			const FVertexID V = MD.CreateVertex();
			Pos[V] = D * MeshRadius;
			const FVertexInstanceID I = MD.CreateVertexInstance(V);
			Nrm[I] = D;
			const FVector3f Ref = FMath::Abs(D.Z) < 0.95f ? FVector3f(0.f, 0.f, 1.f) : FVector3f(1.f, 0.f, 0.f);
			Tan[I] = FVector3f::CrossProduct(Ref, D).GetSafeNormal();
			Sgn[I] = 1.f;
			UVs.Set(I, 0, FVector2f(Edge, Cell.Seed));
			UVs.Set(I, 1, FVector2f(Cell.Centre.X, Cell.Centre.Y));
			UVs.Set(I, 2, FVector2f(Cell.Centre.Z, D.X));
			UVs.Set(I, 3, FVector2f(D.Y, D.Z));
			return I;
		};
		auto Tri = [&](FVertexInstanceID A, FVertexInstanceID B, FVertexInstanceID C)
		{
			const FVertexInstanceID Ids[3] = { A, B, C };
			MD.CreateTriangle(Group, MakeArrayView(Ids, 3));
		};
		// a fan round the centre, each blade cut in four so a dent has vertices to bend; the material is two-sided
		const int32 M = Cell.Corners.Num();
		const FVertexInstanceID C = Vert(Cell.Centre, 1.f);
		TArray<FVertexInstanceID, TInlineAllocator<6>> K, Spoke, Rim;
		for (int32 I = 0; I < M; ++I) K.Add(Vert(Cell.Corners[I], 0.f));
		for (int32 I = 0; I < M; ++I) Spoke.Add(Vert(Cell.Centre + Cell.Corners[I], 0.5f));
		for (int32 I = 0; I < M; ++I) Rim.Add(Vert(Cell.Corners[I] + Cell.Corners[(I + 1) % M], 0.f));
		for (int32 I = 0; I < M; ++I)
		{
			const int32 J = (I + 1) % M;
			Tri(C, Spoke[I], Spoke[J]);
			Tri(Spoke[I], K[I], Rim[I]);
			Tri(Spoke[J], Rim[I], K[J]);
			Tri(Spoke[I], Rim[I], Spoke[J]);
		}
	}

	UPackage* Pkg = GetTransientPackage();
	UStaticMesh* SM = NewObject<UStaticMesh>(Pkg, MakeUniqueObjectName(Pkg, UStaticMesh::StaticClass(), FName(TEXT("SM_RDShieldField"))), RF_Transient);
	SM->GetStaticMaterials().Add(FStaticMaterial(FRobotShapes::Material(), FName(TEXT("Field"))));
	UStaticMesh::FBuildMeshDescriptionsParams Params;
	Params.bMarkPackageDirty = false;
	Params.bUseHashAsGuid = true;
	Params.bBuildSimpleCollision = false;
	Params.bCommitMeshDescription = false;
	Params.bFastBuild = true;
	TArray<const FMeshDescription*> List;
	List.Add(&MD);
	if (!SM->BuildFromMeshDescriptions(List, Params))
	{
		UE_LOG(LogTemp, Warning, TEXT("Robot Duel: could not build the energy shield's honeycomb mesh"));
		return nullptr;
	}
	SM->AddToRoot(); // shared by every shield for the rest of the session
	Built = SM;
	return Built;
}

// ------------------------------------------------------------------ the material

namespace
{
	const TCHAR* ShieldName = TEXT("M_RD_ShieldFieldV1");
	FString ShieldPath() { return FRobotArt::Folder() / ShieldName; }
}

UMaterialInterface* FRobotArt::ShieldFieldMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> Cached;
	static double NextTry = 0.0;
	if (Cached.IsValid()) return Cached.Get();
	// a packaged game made before the asset existed has none: ask the disk now and then, not every frame
	const double Now = FPlatformTime::Seconds();
	if (Now < NextTry) return nullptr;
	NextTry = Now + 5.0;
	Cached = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, *(ShieldPath() + TEXT(".") + ShieldName), nullptr, LOAD_NoWarn | LOAD_Quiet));
	return Cached.Get();
}

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCameraVectorWS.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionPixelDepth.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTransform.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "UObject/SavePackage.h"

namespace
{
	using FShieldInputs = TArray<TPair<FName, UMaterialExpression*>>;

	template<class T> T* ShieldNode(UMaterial* M)
	{
		auto* N = NewObject<T>(M, NAME_None, RF_Transactional); N->Material = M;
		N->UpdateMaterialExpressionGuid(true, false); N->UpdateParameterGuid(true, false); M->GetExpressionCollection().AddExpression(N); return N;
	}
	UMaterialExpressionScalarParameter* ShieldScalar(UMaterial* M, const FString& Name, float Default, int32 DataIndex = -1)
	{
		auto* N = ShieldNode<UMaterialExpressionScalarParameter>(M); N->ParameterName = *Name; N->DefaultValue = Default;
		if (DataIndex >= 0) { N->bUseCustomPrimitiveData = true; N->PrimitiveDataIndex = uint8(DataIndex); }
		return N;
	}
	/** rgb of a Custom Primitive Data block (its fourth float is a scalar parameter of its own) */
	UMaterialExpressionVectorParameter* ShieldVector(UMaterial* M, const FString& Name, const FLinearColor& Default, int32 DataIndex)
	{
		auto* N = ShieldNode<UMaterialExpressionVectorParameter>(M); N->ParameterName = *Name; N->DefaultValue = Default;
		N->bUseCustomPrimitiveData = true; N->PrimitiveDataIndex = uint8(DataIndex);
		return N;
	}
	UMaterialExpression* ShieldUV(UMaterial* M, int32 Index)
	{
		auto* N = ShieldNode<UMaterialExpressionTextureCoordinate>(M); N->CoordinateIndex = Index; return N;
	}
	UMaterialExpression* ShieldTransform(UMaterial* M, UMaterialExpression* In, EMaterialVectorCoordTransformSource From, EMaterialVectorCoordTransform To)
	{
		auto* N = ShieldNode<UMaterialExpressionTransform>(M); N->Input.Connect(0, In); N->TransformSourceType = From; N->TransformType = To; return N;
	}
	UMaterialExpression* ShieldMask(UMaterial* M, UMaterialExpression* In, bool bRgb)
	{
		auto* N = ShieldNode<UMaterialExpressionComponentMask>(M); N->R = N->G = N->B = bRgb; N->A = !bRgb; N->Input.Connect(0, In); return N;
	}
	UMaterialExpression* ShieldCode(UMaterial* M, ECustomMaterialOutputType Out, const TCHAR* Code, const FShieldInputs& In)
	{
		auto* N = ShieldNode<UMaterialExpressionCustom>(M); N->OutputType = Out; N->Inputs.Reset();
		for (const auto& Pair : In) { FCustomInput I; I.InputName = Pair.Key; I.Input.Connect(0, Pair.Value); N->Inputs.Add(I); }
		N->Code = Code;
		return N;
	}

	// The six hits as arrays (Hit: direction x strength, Age: seconds). Shared by the three pieces of code below.
	#define RD_SHIELD_HITS \
		TEXT("float3 hs[6] = { Hit0.xyz, Hit1.xyz, Hit2.xyz, Hit3.xyz, Hit4.xyz, Hit5.xyz };\n") \
		TEXT("float ages[6] = { Age0, Age1, Age2, Age3, Age4, Age5 };\n")

	// The light: idle cells and rim, the boot sweep, the hits. Returns emissive (rgb) and how much of the scene behind it hides (a).
	const TCHAR* FieldCode =
		TEXT("float e = UV0.x;\n")
		TEXT("float rnd = UV0.y;\n")
		TEXT("float3 c = normalize(float3(UV1.x, UV1.y, UV2.x));\n")
		TEXT("float3 p = normalize(float3(UV2.y, UV3.x, UV3.y));\n")
		TEXT("float3 v = normalize(CamV);\n")
		// fresnel: the light gathers at the silhouette; the far side and the inside of the bubble are dimmer
		TEXT("float rim = pow(saturate(1.0 - abs(dot(normalize(Nrm), v))), 3.0);\n")
		TEXT("float side = lerp(0.35, 1.0, saturate(dot(normalize(Radial), v) * 4.0 + 0.5));\n")
		// the cell outlines, anti-aliased; they fade once they are thinner than a pixel and a half, so they show only up close
		TEXT("float fw = max(fwidth(e), 0.0002);\n")
		TEXT("float edge = 1.0 - smoothstep(LineW - fw, LineW + fw, e);\n")
		TEXT("float sharp = saturate(LineW / (1.2 * fw));\n")
		TEXT("float distK = saturate(1.0 - (PixDepth - FarA) / max(FarB - FarA, 1.0));\n")
		TEXT("distK = distK * distK;\n")
		TEXT("float charge = saturate(FieldS.x);\n")
		TEXT("float clock = FieldS.y;\n")
		TEXT("float boot = saturate(FieldS.z);\n")
		TEXT("float pulse = saturate(FieldP);\n")
		// switching on: the cells build from the ground up behind a bright front
		TEXT("float lvl = p.z * 0.5 + 0.5;\n")
		TEXT("float front = boot * 1.3 - 0.15 + 0.1 * rnd;\n")
		TEXT("float built = saturate((front - lvl) * 25.0);\n")
		TEXT("float bootX = (front - lvl) / 0.06;\n")
		TEXT("float sweep = exp(-bootX * bootX) * (1.0 - boot);\n")
		// a weak field loses cells
		TEXT("float broken = charge < 0.3 ? step(charge / 0.3, rnd * 0.9 + 0.05) : 0.0;\n")
		TEXT("float cells = sharp * sharp * lerp(0.12, 1.0, distK) * (1.0 - 0.75 * broken);\n")
		// faint life: a slow band climbs the bubble and a few cells breathe
		TEXT("float band = pow(saturate(1.0 - abs(frac(lvl - clock * 0.09) - 0.5) * 7.0), 2.0);\n")
		TEXT("float breathe = pow(saturate(sin(clock * (0.5 + 1.2 * rnd) + rnd * 37.0) * 0.5 + 0.5), 10.0);\n")
		TEXT("float outline = edge * cells * (0.03 + 0.12 * rim + 0.05 * band + 0.12 * pulse);\n")
		TEXT("float body = 0.003 + 0.05 * rim * lerp(0.35, 1.0, distK) + (0.015 * breathe + 0.008 * band) * cells + 0.025 * pulse;\n")
		// hits: the struck cell and its neighbours fill with light, their edges flash, a ring of lit edges runs out
		TEXT("float fill = 0.0;\n")
		TEXT("float flash = 0.0;\n")
		TEXT("float core = 0.0;\n")
		RD_SHIELD_HITS
		TEXT("[unroll] for (int i = 0; i < 6; i++)\n")
		TEXT("{\n")
		TEXT("	float s = length(hs[i]);\n")
		TEXT("	if (s > 0.001)\n")
		TEXT("	{\n")
		TEXT("		float a = max(ages[i], 0.0);\n")
		TEXT("		float3 h = hs[i] / s;\n")
		TEXT("		float dc = length(c - h);\n")
		TEXT("		float dp = length(p - h);\n")
		TEXT("		float k = s * saturate(a / 0.03 + 0.15);\n")
		TEXT("		fill += k * exp(-a / 0.17) * exp(-dc * dc / 0.024) * (0.7 + 0.6 * rnd);\n")
		TEXT("		float rx = (dp - (0.06 + 0.85 * a)) / 0.045;\n")
		TEXT("		float ring = exp(-rx * rx) * exp(-a / 0.3) * saturate(1.0 - a / 0.9);\n")
		TEXT("		flash += k * (exp(-a / 0.3) * exp(-dp * dp / 0.08) + 0.9 * ring);\n")
		TEXT("		core += k * exp(-dp * dp / 0.0025) * exp(-a / 0.07);\n")
		TEXT("	}\n")
		TEXT("}\n")
		TEXT("float lit = edge * lerp(0.45, 1.0, sharp);\n")
		// the robot's own round going out: the cell in front of the muzzle (ExitV is that cell's centre, so exactly one
		// cell) opens dark inside a bright frame, the cells round it glow a little; every round kicks the frame brighter, so a burst flickers. Seen from behind the robot the
		// window is on the far side of the bubble, so it is dimmed less than the rest of that side.
		TEXT("float xs = length(ExitV.xyz);\n")
		TEXT("float xa = max(ExitAge, 0.0);\n")
		TEXT("float win = xs > 0.001 ? saturate(1.0 - (xa - 0.07) / 0.06) : 0.0;\n")
		TEXT("float xc = length(c - ExitV.xyz / max(xs, 0.001));\n")
		TEXT("float opened = win * (1.0 - smoothstep(0.02, 0.04, xc));\n")
		TEXT("float ring2 = win * exp(-xc * xc / 0.02) * (1.0 - opened);\n")
		TEXT("float kick = 0.7 + 0.8 * exp(-xa / 0.025);\n")
		TEXT("float3 winCol = float3(0.55, 0.88, 1.0) * HitK * kick * (opened * (1.6 * lit + 0.35 * (1.0 - smoothstep(0.0, 0.3, e))) + 0.35 * ring2 * lit);\n")
		TEXT("float3 col = Tint.rgb * ((outline + body) * built * IdleK + sweep * (0.6 * edge + 0.15));\n")
		TEXT("col += float3(0.42, 0.8, 1.0) * HitK * (fill * (0.25 + 1.2 * lit) * 1.6 + flash * lit * 2.2);\n")
		TEXT("col += float3(0.85, 0.95, 1.0) * HitK * core * 3.0;\n")
		TEXT("col *= 1.0 - 0.92 * opened;\n")
		TEXT("col = (col * side + winCol * (0.6 + 0.4 * side)) * FieldA;\n")
		TEXT("float veil = saturate(((0.004 + 0.035 * rim) * built * IdleK + 0.04 * fill) * side * FieldA) * (1.0 - opened);\n")
		TEXT("return float4(col, veil);\n");

	// The slope of the dents and rings on the unit sphere (the shell's own space); it bends the picture behind the field.
	const TCHAR* SlopeCode =
		TEXT("float3 p = normalize(float3(UV2.y, UV3.x, UV3.y));\n")
		TEXT("float3 g = float3(0.0, 0.0, 0.0);\n")
		RD_SHIELD_HITS
		TEXT("[unroll] for (int i = 0; i < 6; i++)\n")
		TEXT("{\n")
		TEXT("	float s = length(hs[i]);\n")
		TEXT("	if (s > 0.001)\n")
		TEXT("	{\n")
		TEXT("		float a = max(ages[i], 0.0);\n")
		TEXT("		float3 d = p - hs[i] / s;\n")
		TEXT("		float dp = max(length(d), 0.0001);\n")
		TEXT("		float spring = saturate(a / 0.02) * exp(-a * 5.5) * cos(a * 22.0);\n")
		TEXT("		float rx = (dp - (0.06 + 0.85 * a)) / 0.05;\n")
		TEXT("		float ring = 0.35 * exp(-rx * rx) * exp(-a / 0.25);\n")
		TEXT("		g += s * (spring * exp(-dp * dp / 0.02) * (-100.0) * d + ring * (2.0 * rx / 0.05) * d / dp);\n")
		TEXT("	}\n")
		TEXT("}\n")
		TEXT("return g - p * dot(g, p);\n");

	// That slope, turned into tangent space by the graph, tilts the pixel normal (its length is kept from the shell's space).
	const TCHAR* BentCode =
		TEXT("float m = length(Gl);\n")
		TEXT("float3 t = G * (m / max(length(G), 0.00001));\n")
		TEXT("return normalize(float3(t.x * Tilt, t.y * Tilt, 1.0));\n");

	// The dent: pushed in where it was struck, springing back, with a low ring running out (World Position Offset, cm).
	const TCHAR* DentCode =
		TEXT("float3 p = normalize(float3(UV2.y, UV3.x, UV3.y));\n")
		TEXT("float h = 0.0;\n")
		RD_SHIELD_HITS
		TEXT("[unroll] for (int i = 0; i < 6; i++)\n")
		TEXT("{\n")
		TEXT("	float s = length(hs[i]);\n")
		TEXT("	if (s > 0.001)\n")
		TEXT("	{\n")
		TEXT("		float a = max(ages[i], 0.0);\n")
		TEXT("		float3 d = p - hs[i] / s;\n")
		TEXT("		float dd = dot(d, d);\n")
		TEXT("		float spring = saturate(a / 0.02) * exp(-a * 5.5) * cos(a * 22.0);\n")
		TEXT("		float rx = (sqrt(dd) - (0.06 + 0.85 * a)) / 0.05;\n")
		TEXT("		h += s * (spring * exp(-dd / 0.02) - 0.35 * exp(-rx * rx) * exp(-a / 0.25));\n")
		TEXT("	}\n")
		TEXT("}\n")
		TEXT("return -normalize(Nrm) * (h * DentCm);\n");
	#undef RD_SHIELD_HITS
}

void FRobotArt::EnsureShieldGenerated()
{
	if (FPackageName::DoesPackageExist(ShieldPath())) return;
	UE_LOG(LogTemp, Display, TEXT("Robot Duel: generating the energy shield material"));
	auto* M = NewObject<UMaterial>(CreatePackage(*ShieldPath()), ShieldName, RF_Public | RF_Standalone);
	// premultiplied: the glow adds to the scene, the opacity only hides a trace of it, so the middle of the field stays clear
	M->BlendMode = BLEND_AlphaComposite; M->SetShadingModel(MSM_Unlit); M->TwoSided = true;
	M->bEnableResponsiveAA = true; // thin lit edges on a moving robot would smear otherwise
	M->RefractionMethod = RM_PixelNormalOffset; // only a dent or a ring bends the picture; the idle field bends nothing

	UMaterialExpression* UV[4];
	for (int32 I = 0; I < 4; ++I) UV[I] = ShieldUV(M, I);
	auto* Tint = ShieldVector(M, TEXT("FieldColor"), RobotShieldField::Color(), 0);
	auto* Alpha = ShieldScalar(M, TEXT("FieldAlpha"), 1.f, 3);
	auto* State = ShieldVector(M, TEXT("FieldState"), FLinearColor(1.f, 0.f, 1.f), 4);
	auto* Pulse = ShieldScalar(M, TEXT("FieldPulse"), 0.f, 7);
	FShieldInputs Hits;
	for (int32 I = 0; I < RobotShieldField::MaxRipples; ++I)
	{
		Hits.Add({ FName(*FString::Printf(TEXT("Hit%d"), I)), ShieldVector(M, FString::Printf(TEXT("FieldHit%d"), I), FLinearColor::Black, 8 + 4 * I) });
		Hits.Add({ FName(*FString::Printf(TEXT("Age%d"), I)), ShieldScalar(M, FString::Printf(TEXT("FieldHitAge%d"), I), RobotShieldField::RippleLife, 11 + 4 * I) });
	}
	auto WithHits = [&Hits](FShieldInputs In) { In.Append(Hits); return In; };
	auto* ExitV = ShieldVector(M, TEXT("FieldExit"), FLinearColor::Black, 32);
	auto* ExitAge = ShieldScalar(M, TEXT("FieldExitAge"), RobotShieldField::ExitLife, 35);
	auto* View = ShieldNode<UMaterialExpressionCameraVectorWS>(M);
	auto* Normal = ShieldNode<UMaterialExpressionVertexNormalWS>(M);
	auto* Depth = ShieldNode<UMaterialExpressionPixelDepth>(M);
	auto* LineW = ShieldScalar(M, TEXT("LineWidth"), 0.09f);
	auto* FarA = ShieldScalar(M, TEXT("FadeStartCm"), 1500.f);
	auto* FarB = ShieldScalar(M, TEXT("FadeEndCm"), 6000.f);
	auto* Idle = ShieldScalar(M, TEXT("IdleGlow"), 1.f);
	auto* HitGlow = ShieldScalar(M, TEXT("HitGlow"), 1.f);
	auto* Tilt = ShieldScalar(M, TEXT("BendTilt"), 0.025f);
	auto* Ior = ShieldScalar(M, TEXT("BendStrength"), 1.3f);
	auto* DentCm = ShieldScalar(M, TEXT("DentCm"), 7.f);

	// the point's direction from the centre of the field, in world space: tells the near side from the far one
	auto* Dir = ShieldCode(M, CMOT_Float3, TEXT("return float3(UV2.y, UV3.x, UV3.y);"), { { TEXT("UV2"), UV[2] }, { TEXT("UV3"), UV[3] } });
	auto* Radial = ShieldTransform(M, Dir, TRANSFORMSOURCE_Local, TRANSFORM_World);

	auto* Field = ShieldCode(M, CMOT_Float4, FieldCode, WithHits({
		{ TEXT("UV0"), UV[0] }, { TEXT("UV1"), UV[1] }, { TEXT("UV2"), UV[2] }, { TEXT("UV3"), UV[3] },
		{ TEXT("CamV"), View }, { TEXT("Nrm"), Normal }, { TEXT("Radial"), Radial }, { TEXT("PixDepth"), Depth },
		{ TEXT("Tint"), Tint }, { TEXT("FieldA"), Alpha }, { TEXT("FieldS"), State }, { TEXT("FieldP"), Pulse },
		{ TEXT("LineW"), LineW }, { TEXT("FarA"), FarA }, { TEXT("FarB"), FarB }, { TEXT("IdleK"), Idle }, { TEXT("HitK"), HitGlow },
		{ TEXT("ExitV"), ExitV }, { TEXT("ExitAge"), ExitAge } }));
	M->GetExpressionInputForProperty(MP_EmissiveColor)->Connect(0, ShieldMask(M, Field, true));
	M->GetExpressionInputForProperty(MP_Opacity)->Connect(0, ShieldMask(M, Field, false));

	auto* Slope = ShieldCode(M, CMOT_Float3, SlopeCode, WithHits({ { TEXT("UV2"), UV[2] }, { TEXT("UV3"), UV[3] } }));
	auto* SlopeWorld = ShieldTransform(M, Slope, TRANSFORMSOURCE_Local, TRANSFORM_World);
	auto* SlopeTangent = ShieldTransform(M, SlopeWorld, TRANSFORMSOURCE_World, TRANSFORM_Tangent);
	auto* Bent = ShieldCode(M, CMOT_Float3, BentCode, { { TEXT("G"), SlopeTangent }, { TEXT("Gl"), Slope }, { TEXT("Tilt"), Tilt } });
	M->GetExpressionInputForProperty(MP_Normal)->Connect(0, Bent);
	M->GetExpressionInputForProperty(MP_Refraction)->Connect(0, Ior);

	auto* Dent = ShieldCode(M, CMOT_Float3, DentCode, WithHits({ { TEXT("UV2"), UV[2] }, { TEXT("UV3"), UV[3] }, { TEXT("Nrm"), Normal }, { TEXT("DentCm"), DentCm } }));
	M->GetExpressionInputForProperty(MP_WorldPositionOffset)->Connect(0, Dent);

	M->PreEditChange(nullptr); M->PostEditChange();
	auto* Package = M->GetPackage(); Package->MarkPackageDirty(); FAssetRegistryModule::AssetCreated(M);
	FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone;
	UPackage::SavePackage(Package, M, *FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), Args);
}
#else
void FRobotArt::EnsureShieldGenerated() {}
#endif
