// The windscreen in the game. See RobotGlassShapes.h for what the layers are and how they are drawn.
//
// Nothing here needs a material of its own: the glowing layers use the shared additive effect material and the
// darkening ones the shared smoke material, each with a picture made at run time as its mask and its colour set
// through custom primitive data. So the glass is there in any build that has the generated effect materials.
#include "RobotCabinGlass.h"
#include "RobotCoreShapes.h"
#include "RobotPawn.h"
#include "RobotArt.h"
#include "RobotProjectile.h" // FRobotShapes
#include "RobotDuelTypes.h"

#include "Async/Async.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SceneComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "TextureResource.h"
#include "UObject/Package.h"

#include <utility>

namespace
{
	TAutoConsoleVariable<int32> CVarGlass(TEXT("rd.Cockpit.Glass"), 1,
		TEXT("1: the cockpit has a windscreen with dust, mud and cracks. 0: no pane, cracks are drawn as plain bars. Read when a cockpit is built."), ECVF_Default);
	TAutoConsoleVariable<float> CVarGlassGlow(TEXT("rd.Cockpit.GlassGlow"), 1.f,
		TEXT("Brightness of everything on the windscreen that glows (dust in the sun, lit cracks, glare). 1 is as designed."), ECVF_Default);
	TAutoConsoleVariable<float> CVarGlassDust(TEXT("rd.Cockpit.GlassDust"), -1.f,
		TEXT("How dusty the windscreen is, 0..1. Below 0 (the default) it gathers dust as the robot is driven."), ECVF_Default);

	/** One square metre in the YZ plane facing the pilot, mapped left to right and top to bottom. */
	UStaticMesh* GlassQuad()
	{
		static TWeakObjectPtr<UStaticMesh> Cached;
		if (Cached.IsValid()) return Cached.Get();

		FMeshDescription MD;
		FStaticMeshAttributes Attr(MD);
		Attr.Register();
		TVertexAttributesRef<FVector3f> Pos = Attr.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Nrm = Attr.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tan = Attr.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> Sgn = Attr.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
		UVs.SetNumChannels(1);
		const FPolygonGroupID Group = MD.CreatePolygonGroup();
		Attr.GetPolygonGroupMaterialSlotNames()[Group] = FName(TEXT("Glass"));
		const float Corner[4][2] = { { -50.f, 50.f }, { 50.f, 50.f }, { 50.f, -50.f }, { -50.f, -50.f } }; // Y, Z
		FVertexInstanceID Ids[4];
		for (int32 I = 0; I < 4; ++I)
		{
			const FVertexID V = MD.CreateVertex();
			Pos[V] = FVector3f(0.f, Corner[I][0], Corner[I][1]);
			Ids[I] = MD.CreateVertexInstance(V);
			Nrm[Ids[I]] = FVector3f(-1.f, 0.f, 0.f);
			Tan[Ids[I]] = FVector3f(0.f, 1.f, 0.f);
			Sgn[Ids[I]] = 1.f;
			UVs.Set(Ids[I], 0, FVector2f(Corner[I][0] / 100.f + 0.5f, 0.5f - Corner[I][1] / 100.f));
		}
		const FVertexInstanceID A[3] = { Ids[0], Ids[1], Ids[2] };
		const FVertexInstanceID B[3] = { Ids[0], Ids[2], Ids[3] };
		MD.CreateTriangle(Group, MakeArrayView(A, 3));
		MD.CreateTriangle(Group, MakeArrayView(B, 3));

		UPackage* Pkg = GetTransientPackage();
		UStaticMesh* SM = NewObject<UStaticMesh>(Pkg, MakeUniqueObjectName(Pkg, UStaticMesh::StaticClass(), FName(TEXT("SM_RDCabinGlass"))), RF_Transient);
		SM->GetStaticMaterials().Add(FStaticMaterial(FRobotShapes::Material(), FName(TEXT("Glass"))));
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
			UE_LOG(LogTemp, Warning, TEXT("Robot Duel: could not build the windscreen mesh"));
			return nullptr;
		}
		SM->AddToRoot(); // shared by every cabin for the rest of the session
		Cached = SM;
		return SM;
	}

	UTexture2D* MakeTexture(int32 W, int32 H)
	{
		UTexture2D* T = UTexture2D::CreateTransient(W, H, PF_B8G8R8A8);
		if (!T || !T->GetPlatformData() || T->GetPlatformData()->Mips.IsEmpty()) return nullptr;
		T->SRGB = true;
		T->Filter = TF_Bilinear;
		T->AddressX = TA_Clamp;
		T->AddressY = TA_Clamp;
		T->NeverStream = true;
		return T;
	}

	/** Sends a picture to the graphics card if it was drawn on. */
	void Upload(RDGlass::Canvas& C, UTexture2D* T)
	{
		if (!T || !C.Dirty()) return;
		C.Clean();
		if (!T->GetPlatformData() || T->GetPlatformData()->Mips.IsEmpty()) return;
		FTexture2DMipMap& Mip = T->GetPlatformData()->Mips[0];
		const int64 Bytes = int64(C.W) * int64(C.H) * 4;
		if (int64(Mip.SizeX) * int64(Mip.SizeY) * 4 != Bytes || int64(C.Px.size()) != Bytes) return;
		Mip.BulkData.Lock(LOCK_READ_WRITE);
		if (void* Data = Mip.BulkData.Realloc(Bytes)) FMemory::Memcpy(Data, C.Px.data(), SIZE_T(Bytes));
		Mip.BulkData.Unlock();
		T->UpdateResource();
	}

	/** Where a direction from the eye meets the sheet, in pane coordinates. False when it does not point at it. */
	bool OnPane(const RDGlass::Pane& Pane, const FVector& Toward, double& U, double& V)
	{
		const double Reach = Toward.Size();
		if (Reach < 1e-6 || Toward.X < 0.15 * Reach) return false;
		U = Pane.U(Toward.Y / Toward.X * Pane.Depth);
		V = Pane.V(Toward.Z / Toward.X * Pane.Depth);
		return U > 0.02 && U < 0.98 && V > 0.02 && V < 0.98;
	}
}

UStaticMesh* RobotCabinBakeKit(const RDCore::Kit& K)
{
	if (K.T.empty()) return nullptr;
	FMeshDescription MD;
	FStaticMeshAttributes Attr(MD);
	Attr.Register();
	TVertexAttributesRef<FVector3f> Pos = Attr.GetVertexPositions();
	TVertexInstanceAttributesRef<FVector3f> Nrm = Attr.GetVertexInstanceNormals();
	TVertexInstanceAttributesRef<FVector3f> Tan = Attr.GetVertexInstanceTangents();
	TVertexInstanceAttributesRef<float> Sgn = Attr.GetVertexInstanceBinormalSigns();
	TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
	UVs.SetNumChannels(1);
	const FPolygonGroupID Group = MD.CreatePolygonGroup();
	Attr.GetPolygonGroupMaterialSlotNames()[Group] = FName(TEXT("Body"));
	MD.ReserveNewVertices(int32(K.T.size()) * 3);
	MD.ReserveNewVertexInstances(int32(K.T.size()) * 3);
	for (const RDCore::Tri& Tr : K.T)
	{
		FVertexInstanceID Ids[3];
		for (int32 I = 0; I < 3; ++I)
		{
			const RDCore::V3& W = Tr.P[I];
			const FVector3f N = FVector3f(float(Tr.N[I].X), float(Tr.N[I].Y), float(Tr.N[I].Z)).GetSafeNormal();
			const FVertexID V = MD.CreateVertex();
			Pos[V] = FVector3f(float(W.X), float(W.Y), float(W.Z)) * RD_M;
			const FVertexInstanceID VI = MD.CreateVertexInstance(V);
			Nrm[VI] = N;
			const FVector3f Ref = FMath::Abs(N.Z) < 0.9f ? FVector3f(0.f, 0.f, 1.f) : FVector3f(1.f, 0.f, 0.f);
			Tan[VI] = FVector3f::CrossProduct(Ref, N).GetSafeNormal();
			Sgn[VI] = 1.f;
			// the grain of the surface runs at one size over every face: laid on in metres from the side the face looks
			const FVector3f An(FMath::Abs(N.X), FMath::Abs(N.Y), FMath::Abs(N.Z));
			const FVector2f UV = An.X >= An.Y && An.X >= An.Z ? FVector2f(float(W.Y), float(-W.Z))
				: An.Y >= An.Z ? FVector2f(float(W.X), float(-W.Z)) : FVector2f(float(W.X), float(W.Y));
			UVs.Set(VI, 0, UV * 0.5f);
			Ids[I] = VI;
		}
		// both windings, each with the outward normal, as the sculpted hulls are written: faces show whichever the renderer expects
		const FVertexInstanceID Front[3] = { Ids[0], Ids[1], Ids[2] };
		const FVertexInstanceID Rear[3] = { Ids[0], Ids[2], Ids[1] };
		MD.CreateTriangle(Group, MakeArrayView(Front, 3));
		MD.CreateTriangle(Group, MakeArrayView(Rear, 3));
	}
	UPackage* Pkg = GetTransientPackage();
	UStaticMesh* SM = NewObject<UStaticMesh>(Pkg, MakeUniqueObjectName(Pkg, UStaticMesh::StaticClass(), FName(TEXT("SM_RDCabin"))), RF_Transient);
	SM->GetStaticMaterials().Add(FStaticMaterial(FRobotShapes::Material(), FName(TEXT("Body"))));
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
		UE_LOG(LogTemp, Warning, TEXT("Robot Duel: could not build a cabin mesh"));
		return nullptr;
	}
	return SM;
}

TSharedPtr<FRobotCabinGlass> FRobotCabinGlass::Make(ARobotPawn* P, USceneComponent* InCabin, const RDCab::Fit& InFit, uint32 InSeed)
{
	if (!P || !InCabin || CVarGlass.GetValueOnGameThread() == 0) return nullptr;
	UMaterialInterface* Add = FRobotArt::FxAddMaterial();
	UMaterialInterface* Smoke = FRobotArt::FxSmokeMaterial();
	UStaticMesh* Quad = GlassQuad();
	if (!Add || !Smoke || !Quad) return nullptr;

	TSharedPtr<FRobotCabinGlass> G = MakeShared<FRobotCabinGlass>();
	G->Fit = InFit;
	G->Pane = RDGlass::PaneOf(InFit);
	G->Seed = InSeed;
	G->Cabin = InCabin;

	// pictures: dust, grime, one for each class of crack, the glare
	const int32 NumPictures = 3 + RDGlass::GlintClasses;
	for (int32 I = 0; I < NumPictures; ++I)
	{
		TSharedPtr<RDGlass::Canvas> C = MakeShared<RDGlass::Canvas>();
		if (I < 2) C->Init(RDGlass::DustW, RDGlass::DustH);
		else if (I < 2 + RDGlass::GlintClasses) C->Init(RDGlass::CrackW, RDGlass::CrackH);
		else { C->Init(128, 128); RDGlass::PaintGlare(*C); }
		UTexture2D* T = MakeTexture(C->W, C->H);
		if (!T) return nullptr;
		Upload(*C, T); // a new texture holds whatever was in memory until it is given a picture
		G->Pictures.Add(C);
		G->Textures.Add(T);
	}
	// the dust takes a fifth of a second to paint: off the game thread, and shown when it is done
	G->DustWork = MakeShared<RDGlass::Canvas, ESPMode::ThreadSafe>();
	G->DustWork->Init(RDGlass::DustW, RDGlass::DustH);
	{
		TSharedPtr<RDGlass::Canvas, ESPMode::ThreadSafe> Work = G->DustWork;
		const RDCab::Fit JobFit = InFit;
		const unsigned JobSeed = InSeed;
		G->DustJob = Async(EAsyncExecution::ThreadPool, [Work, JobFit, JobSeed]() { RDGlass::PaintDust(*Work, JobFit, JobSeed, 0, Work->H); });
	}

	// layers, nearest the eye last: each a hair in front of the one before and drawn after it
	const int32 PictureOf[NumLayers] = { 0, 1, 0, 2, 3, 4, 5 };
	static_assert(RDGlass::GlintClasses == 3, "one layer and one picture for each class of crack");
	for (int32 L = 0; L < NumLayers; ++L)
	{
		const bool bGlows = L >= DustGlow;
		UMaterialInstanceDynamic* Mat = UMaterialInstanceDynamic::Create(bGlows ? Add : Smoke, P);
		if (!Mat) return nullptr;
		Mat->SetTextureParameterValue(TEXT("MaskTex"), G->Textures[PictureOf[L]].Get());
		Mat->SetScalarParameterValue(TEXT("SoftEdge"), 0.f);

		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(P);
		M->SetStaticMesh(Quad);
		M->SetupAttachment(InCabin);
		M->SetRelativeLocation(FVector(G->Pane.Depth - 0.001 * L, (G->Pane.Y0 + G->Pane.Y1) * 0.5, (G->Pane.Z0 + G->Pane.Z1) * 0.5) * RD_M);
		M->SetRelativeScale3D(FVector(1., G->Pane.Width(), G->Pane.Height()));
		M->SetMaterial(0, Mat);
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetGenerateOverlapEvents(false);
		M->SetCanEverAffectNavigation(false);
		M->SetCastShadow(false);
		M->bReceivesDecals = false;
		M->bAffectDynamicIndirectLighting = false;
		M->bAffectDistanceFieldLighting = false;
		M->ComponentTags.Add(FName(TEXT("RobotFx"))); // the cloak leaves these alone
		M->SetOnlyOwnerSee(true);
		M->SetTranslucentSortPriority(20 + L);
		M->SetCustomPrimitiveDataVector4(0, FVector4(0., 0., 0., 0.));
		M->SetVisibility(false);
		M->RegisterComponent();
		G->Panes.Add(M);
	}
	const RDCab::V3 Body = RDGlass::DustBody(), Mud = RDGlass::MudBody();
	G->Tint(DustBody, Body, 0.0);
	G->Tint(Grime, Mud, RDGlass::MudCover);
	return G;
}

void FRobotCabinGlass::Tint(int32 Layer, const RDCab::V3& Color, double Alpha)
{
	if (!Panes.IsValidIndex(Layer)) return;
	if (UStaticMeshComponent* M = Panes[Layer].Get()) M->SetCustomPrimitiveDataVector4(0, FVector4(Color.X, Color.Y, Color.Z, Alpha));
}

void FRobotCabinGlass::Show(bool bShow)
{
	for (const TWeakObjectPtr<UStaticMeshComponent>& W : Panes)
		if (UStaticMeshComponent* M = W.Get()) M->SetVisibility(bShow);
}

void FRobotCabinGlass::Crack(const FVector& Toward, float Strength)
{
	if (Pictures.Num() < 3 + RDGlass::GlintClasses) return;
	RDGlass::Star S;
	S.Seed = Seed + uint32(NumStars) * 7919u;
	RDGlass::Rng R(S.Seed + 5u);
	S.U = R.Range(0.2, 0.8); S.V = R.Range(0.2, 0.7);
	double U = 0., V = 0.;
	if (OnPane(Pane, Toward, U, V)) { S.U = U; S.V = V; }
	S.Reach = 0.10 + 0.34 * FMath::Clamp(Strength, 0.f, 1.f);
	RDGlass::Canvas Glints[RDGlass::GlintClasses];
	// the star is drawn into the pictures themselves: lend them to the painter and take them back
	for (int32 K = 0; K < RDGlass::GlintClasses; ++K) std::swap(Glints[K], *Pictures[2 + K]);
	RDGlass::PaintStar(Glints, *Pictures[1], *Pictures[0], Pane, S);
	for (int32 K = 0; K < RDGlass::GlintClasses; ++K) std::swap(Glints[K], *Pictures[2 + K]);
	++NumStars;
}

void FRobotCabinGlass::Splat(const FVector& Toward, float Size)
{
	if (Pictures.Num() < 2) return;
	RDGlass::Rng R(Seed * 31u + uint32(NumSplats) * 104729u + 7u);
	double U = R.Range(0.08, 0.92), V = R.Range(0.45, 0.92); // what the ground throws up lands low
	double Dir = R.Range(0.9, 2.2); // and flies upwards
	double Tu = 0., Tv = 0.;
	if (OnPane(Pane, Toward, Tu, Tv))
	{
		// near where the blow landed, thrown outwards from it
		U = RDGlass::Clamp01(Tu + R.Range(-0.08, 0.08)); V = RDGlass::Clamp01(Tv + R.Range(-0.08, 0.08));
		Dir = R.Range(0.0, 2.0 * RDGlass::Pi);
	}
	// never right where the pilot aims: the wiper keeps the line of sight clear
	if (FMath::Abs(U - 0.5) < 0.07) U += U < 0.5 ? -0.07 : 0.07;
	// the glass never silts up: when there is a lot on it the oldest thins out, as if shaken and blown off
	if (NumSplats > 0 && NumSplats % 12 == 0) Pictures[1]->Fade(0.7);
	RDGlass::PaintSplat(*Pictures[1], Pane, U, V, FMath::Clamp(Size, 0.006f, 0.09f), Dir, Seed + uint32(NumSplats) * 131u);
	++NumSplats;
}

void FRobotCabinGlass::Flash(float Strength, const FLinearColor& Color)
{
	const float K = FMath::Clamp(Strength, 0.f, 1.5f);
	FlashNow.R = FMath::Max(FlashNow.R, Color.R * K);
	FlashNow.G = FMath::Max(FlashNow.G, Color.G * K);
	FlashNow.B = FMath::Max(FlashNow.B, Color.B * K);
}

void FRobotCabinGlass::FindLights(UWorld* W)
{
	Sun.Reset(); Sky.Reset();
	for (TActorIterator<ADirectionalLight> It(W); It; ++It)
		if (ULightComponent* L = It->GetLightComponent()) { Sun = L; break; }
	for (TActorIterator<ASkyLight> It(W); It; ++It)
		if (USkyLightComponent* L = It->GetLightComponent()) { Sky = L; break; }
}

void FRobotCabinGlass::Tick(ARobotPawn& P, float Dt, const FVector& Eye)
{
	UWorld* W = P.GetWorld();
	USceneComponent* Root = Cabin.Get();
	if (!W || !Root || Pictures.Num() < 3 + RDGlass::GlintClasses) return;
	const float Now = W->GetTimeSeconds();
	const FTransform Xf = Root->GetComponentTransform();

	// ---- the dust picture, when its painter has finished: blows struck meanwhile have frosted the blank one
	if (!bDustReady && DustWork.IsValid() && DustJob.IsValid() && DustJob.IsReady())
	{
		RDGlass::Canvas& Dust = *Pictures[0];
		if (DustWork->Px.size() == Dust.Px.size())
		{
			for (size_t I = 0; I < Dust.Px.size(); ++I) Dust.Px[I] = FMath::Max(Dust.Px[I], DustWork->Px[I]);
			Dust.DirtyY0 = 0; Dust.DirtyY1 = Dust.H - 1;
		}
		DustWork.Reset();
		bDustReady = true;
	}

	// ---- dirt: dust settles with every metre driven, and now and then the ground throws a speck
	const float Speed = float(P.GetVelocity().Size2D()) / RD_M;
	const double Kick = P.Loadout.Legs == TEXT("tracks") ? 1.6 : P.Loadout.Legs == TEXT("hover") ? 1.3 : 1.0;
	if (Soil.Drive(Speed, Dt, Kick)) Splat(FVector::ZeroVector, FMath::FRandRange(0.008f, 0.022f));
	const float FixedDust = CVarGlassDust.GetValueOnGameThread();
	const double Dusty = FixedDust >= 0.f ? double(FMath::Min(FixedDust, 1.f)) : Soil.Dust;

	// ---- light: the sun, unless something stands in front of it, and the sky
	if (Now >= NextLights || (!Sun.IsValid() && !Sky.IsValid())) { NextLights = Now + 3.f; FindLights(W); }
	RDGlass::Light Light;
	Light.SunLum = RDCab::V3(0, 0, 0); Light.SkyLum = RDCab::V3(0.2, 0.22, 0.25);
	FVector ToSun(0., 0., 1.);
	if (const ULightComponent* L = Sun.Get())
	{
		ToSun = -L->GetComponentTransform().GetUnitAxis(EAxis::X);
		const FLinearColor C = L->GetLightColor() * (L->IsVisible() ? L->Intensity / PI : 0.f);
		Light.SunLum = RDCab::V3(C.R, C.G, C.B);
	}
	if (const USkyLightComponent* L = Sky.Get())
	{
		const FLinearColor C = L->GetLightColor() * (L->Intensity * 0.3f);
		Light.SkyLum = RDCab::V3(C.R, C.G, C.B);
	}
	if (Now >= NextLook)
	{
		NextLook = Now + 0.2f;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(RobotCabinGlassSun), false, &P);
		SunSeenWant = W->LineTraceTestByChannel(Eye + ToSun * 150., Eye + ToSun * 80000., ECC_Visibility, Q) ? 0.f : 1.f;
	}
	SunSeen += (SunSeenWant - SunSeen) * (1.f - FMath::Exp(-Dt * 7.f));
	const FVector SunCabin = Xf.InverseTransformVectorNoScale(ToSun);
	Light.Sun = RDCab::V3(SunCabin.X, SunCabin.Y, SunCabin.Z);
	Light.SunSeen = SunSeen;
	Light.Flash = RDCab::V3(FlashNow.R, FlashNow.G, FlashNow.B);
	FlashNow *= FMath::Exp(-Dt * 16.f);
	const FVector EyeCabin = Xf.InverseTransformPosition(Eye) / RD_M;
	const RDCab::V3 EyeM(EyeCabin.X, EyeCabin.Y, EyeCabin.Z);

	RDGlass::Look Look = RDGlass::Shade(Pane, Light, EyeM, Dusty, 0.0);
	if (Look.GlareSize > 0.) Look = RDGlass::Shade(Pane, Light, EyeM, Dusty, Pictures[0]->Sample(RDGlass::Clamp01(Look.GlareU), RDGlass::Clamp01(Look.GlareV)));

	// ---- hand each layer its colour
	const double Glow = FMath::Clamp(CVarGlassGlow.GetValueOnGameThread(), 0.f, 8.f);
	Tint(DustBody, RDGlass::DustBody(), Look.DustCover);
	Tint(DustGlow, Look.Dust * Glow, 1.0);
	for (int32 K = 0; K < RDGlass::GlintClasses; ++K) Tint(Glint0 + K, Look.Glint[K] * Glow, 1.0);
	Tint(Glare, Look.Glare * Glow, Look.GlareSize > 0. ? 1.0 : 0.0);
	if (UStaticMeshComponent* M = Panes.IsValidIndex(Glare) ? Panes[Glare].Get() : nullptr)
	{
		if (Look.GlareSize > 0.)
		{
			M->SetRelativeLocation(FVector(Pane.Depth - 0.001 * Glare, Pane.Y(Look.GlareU), Pane.Z(Look.GlareV)) * RD_M);
			M->SetRelativeScale3D(FVector(1., Look.GlareSize, Look.GlareSize));
		}
	}

	// ---- pictures that were drawn on go to the graphics card, one a frame so a blow costs no more than it must
	for (int32 I = 0; I < Pictures.Num() && I < Textures.Num(); ++I)
		if (Pictures[I]->Dirty() && (I > 0 || bDustReady)) { Upload(*Pictures[I], Textures[I].Get()); break; }
}
