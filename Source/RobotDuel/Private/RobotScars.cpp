#include "RobotScars.h"

#include "RobotArt.h"
#include "RobotFx.h"
#include "RobotFireAir.h"
#include "RobotVillageScenery.h"
#include "RobotProjectile.h" // FRobotShapes
#include "Components/DecalComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"
#include "EngineUtils.h"

namespace
{
	float Rnd(float A, float B) { return FMath::FRandRange(A, B); }
	/** A unit vector along the surface: the flight direction laid flat on it (or any, for a head-on hit). */
	FVector AlongSurface(const FVector& Dir, const FVector& N)
	{
		FVector T = FVector::VectorPlaneProject(Dir, N);
		if (T.SizeSquared() < 1e-4f) T = FVector::CrossProduct(N, FMath::Abs(N.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector);
		return T.GetSafeNormal();
	}
}

ARobotScars::ARobotScars()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

ARobotScars* ARobotScars::Find(const UObject* W)
{
	UWorld* World = W ? W->GetWorld() : nullptr;
	if (!World) return nullptr;
	for (TActorIterator<ARobotScars> It(World); It; ++It) return *It;
	return nullptr;
}

ARobotScars* ARobotScars::Get(const UObject* W)
{
	if (ARobotScars* S = Find(W)) return S;
	UWorld* World = W ? W->GetWorld() : nullptr;
	if (!World) return nullptr;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<ARobotScars>(ARobotScars::StaticClass(), FTransform::Identity, P);
}

UMaterialInstanceDynamic* ARobotScars::Mat(FName Key, FName Tex, FName Normal, const FLinearColor& Color, float Opacity, float Roughness)
{
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = Mats.Find(Key)) return *Found;
	UMaterialInterface* Base = FRobotArt::ScarMaterial();
	UTexture* T = FRobotArt::Tex(Tex);
	if (!Base || !T) return nullptr;
	UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, this);
	M->SetTextureParameterValue(TEXT("BaseTex"), T);
	if (UTexture* N = FRobotArt::Tex(Normal)) M->SetTextureParameterValue(TEXT("NormalTex"), N);
	M->SetVectorParameterValue(TEXT("Color"), Color);
	M->SetScalarParameterValue(TEXT("Opacity"), Opacity);
	M->SetScalarParameterValue(TEXT("Roughness"), Roughness);
	Mats.Add(Key, M);
	return M;
}

UDecalComponent* ARobotScars::Mark(UMaterialInstanceDynamic* M, const FVector& Pos, const FVector& Normal, const FVector& Along, float HalfAlongCm, float HalfAcrossCm, float DepthCm, float Roll, int32 Sort, float HoldSec, float FadeSec)
{
	if (!M) return nullptr;
	Decals.RemoveAll([](const TObjectPtr<UDecalComponent>& D) { return !IsValid(D); });
	while (Decals.Num() >= MaxDecals) { if (IsValid(Decals[0])) Decals[0]->DestroyComponent(); Decals.RemoveAt(0); }
	const FVector N = Normal.GetSafeNormal();
	const FVector Side = FVector::CrossProduct(N, Along).GetSafeNormal();
	const FVector T = Along * FMath::Cos(Roll) + Side * FMath::Sin(Roll);
	UDecalComponent* D = NewObject<UDecalComponent>(this);
	D->SetupAttachment(RootComponent);
	D->SetUsingAbsoluteLocation(true);
	D->SetUsingAbsoluteRotation(true);
	D->SetUsingAbsoluteScale(true);
	D->SetDecalMaterial(M);
	// Unreal decal UVs are local Z,Y (DeferredDecal.usf), so texture U / the
	// long scar axis must use local Z. X projects into the struck surface.
	D->DecalSize = FVector(DepthCm, HalfAcrossCm, HalfAlongCm);
	D->SortOrder = Sort;
	D->SetFadeScreenSize(0.002f);
	D->RegisterComponent();
	D->SetWorldLocationAndRotation(Pos, FRotationMatrix::MakeFromXZ(-N, T).Rotator());
	D->SetFadeOut(HoldSec, FadeSec, false);
	Decals.Add(D);
	return D;
}

void ARobotScars::Lump(int32 Kind, const FVector& Pos, const FVector& SizeM)
{
	TObjectPtr<UInstancedStaticMeshComponent>& C = Kind == 0 ? RubbleEarth : RubbleConcrete;
	if (!C)
	{
		C = NewObject<UInstancedStaticMeshComponent>(this);
		C->SetStaticMesh(FRobotShapes::Cube());
		const FRobotSurface Look = Kind == 0
			? FRobotSurface(FLinearColor(0.16f, 0.12f, 0.08f), 0.f, 0.95f).Base(TEXT("Grain"), 1.f).Detail(TEXT("Grain"), 3.f, 0.6f)
			: FRobotSurface(FLinearColor(0.46f, 0.46f, 0.44f), 0.f, 0.9f).Base(TEXT("Grain"), 1.f).Detail(TEXT("Grain"), 3.f, 0.6f);
		C->SetMaterial(0, FRobotArt::Surface(this, Look));
		C->SetMobility(EComponentMobility::Movable);
		C->SetupAttachment(RootComponent);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(true);
		C->SetCanEverAffectNavigation(false);
		C->RegisterComponent();
	}
	const FTransform Tr(FRotator(Rnd(-35.f, 35.f), Rnd(0.f, 360.f), Rnd(-35.f, 35.f)), Pos, SizeM);
	int32& Next = NextRubble[Kind];
	if (C->GetInstanceCount() < MaxRubble / 2) C->AddInstance(Tr, true);
	else { C->UpdateInstanceTransform(Next, Tr, true, true, true); Next = (Next + 1) % (MaxRubble / 2); } // reuse the oldest
}

bool ARobotScars::AddBlast(const FVector& Pos, const FVector& Normal, const FVector& Dir, float RadiusM, bool bGround, float BurnK)
{
	const float Rr = FMath::Max(0.4f, RadiusM);
	const FVector N = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	FVector D = Dir.GetSafeNormal();
	if (D.IsNearlyZero()) D = -N;
	const float Cos = FMath::Clamp(-FVector::DotProduct(D, N), 0.f, 1.f);
	const float Graze = 1.f - Cos; // 0 straight down onto the surface, 1 skimming it
	const FVector Tf = AlongSurface(D, N), T2 = FVector::CrossProduct(N, Tf).GetSafeNormal();
	const bool bFire = BurnK > 1.5f;
	const int32 Shape=Graze<.18f?0:Graze<.60f?1:2,Variant=FMath::RandRange(0,3);
	const float ShapeOblique=Shape==0?0.f:Shape==1?.45f:.85f;
	const FName CraterTex(*FString::Printf(TEXT("ScarBlast_%d_%d"),Shape,Variant));
	const FName CraterNormal(*FString::Printf(TEXT("ScarBlast_%d_%dN"),Shape,Variant));
	const FName CraterKey(*FString::Printf(TEXT("blast_%s_%d_%d"),bGround?TEXT("earth"):TEXT("concrete"),Shape,Variant));

	UMaterialInstanceDynamic* MCrater = bGround
		? Mat(CraterKey, CraterTex, CraterNormal, FLinearColor(.82f,.72f,.6f)*(1.f+.05f*Variant), 1.f, .98f)
		: Mat(CraterKey, CraterTex, CraterNormal, FLinearColor(1.05f,1.05f,1.03f)*(1.f+.04f*Variant), 1.f, .94f);
	UMaterialInstanceDynamic* MBurn = Mat(TEXT("burn"), TEXT("ScarBurn"), TEXT("ScarFlatN"), FLinearColor::White, 0.92f, 1.f);
	UMaterialInstanceDynamic* MStreak = Mat(TEXT("streak"), TEXT("ScarStreak"), TEXT("ScarFlatN"), FLinearColor::White, 0.85f, 1.f);
	if (!MCrater || !MBurn) return false;

	// head-on: everything round and spun at random; shallow: stretched along the flight, held to its line
	const float Spin = Shape==0 ? Rnd(-PI, PI) : Rnd(-0.12f, 0.12f);
	const float Depth = (bGround ? 50.f : 40.f) + Rr * 10.f;
	// soot: round for a straight hit, a long tongue thrown ahead for a shallow one (bigger for incendiaries)
	{
		const float Big = bFire ? 1.3f : 1.f;
		const float Lg = Rr * 1.15f * Big * (1.f + 0.9f * Graze) * 100.f, Wd = Rr * 1.05f * Big * (1.f - 0.2f * Graze) * 100.f;
		Mark(MBurn, Pos + Tf * Graze * Rr * 55.f + N * 2.f, N, Tf, Lg * Rnd(0.9f, 1.1f), Wd * Rnd(0.9f, 1.1f), Depth, Spin, 1, 110.f, 40.f);
	}
	// a skimming round smears soot and grit along its path past the blast
	if (Graze > 0.35f && MStreak)
	{
		const float Half = Rr * (0.8f + 1.6f * Graze) * 100.f;
		Mark(MStreak, Pos + Tf * Half * 0.7f + N * 2.f, N, Tf, Half, Rr * Rnd(0.25f, 0.4f) * 100.f, Depth, Rnd(-0.06f, 0.06f), 2, 110.f, 40.f);
	}
	// Anchor the compact, deep entry at the actual contact. The baked scoop and
	// broken ejecta lip extend downstream; scale and seed vary slightly per impact.
	const float Rc = FMath::Clamp(Rr * (bGround ? 0.45f : 0.35f), 0.25f, bGround ? 3.5f : 2.f);
	const float HalfAlong=Rc*(1.f+.35f*Graze)*Rnd(.92f,1.08f)*100.f,HalfAcross=Rc*Rnd(.9f,1.08f)*100.f;
	Mark(MCrater, Pos+Tf*(.22f*ShapeOblique*HalfAlong)+N*2.f, N,Tf,HalfAlong,HalfAcross,Depth,Spin,3,150.f,40.f);

	// rubble: lumps round the lip, thrown further ahead of a shallow hit; from a wall it falls to its foot
	const int32 NL = FMath::Clamp(FMath::RoundToInt(6.f + 5.f * Rr), 6, 22);
	FVector Foot = Pos;
	const bool bHasFoot = bGround || FRobotFx::GroundUnder(this, Pos + N * 80.f, 2000.f, Foot);
	if (bHasFoot)
		for (int32 i = 0; i < NL; ++i)
		{
			const float A = Rnd(0.f, 2.f * PI);
			const float S = Rnd(0.05f, 0.2f) * FMath::Sqrt(Rr);
			FVector P;
			if (bGround)
			{
				const FVector Dd = Tf * FMath::Cos(A) + T2 * FMath::Sin(A);
				const float Rd = Rc * Rnd(0.75f, 1.6f) + FMath::Max(0.f, FMath::Cos(A)) * Graze * Rc * 1.5f;
				P = Pos + Dd * Rd * 100.f + N * S * 30.f;
			}
			else
			{
				const FVector Out = FVector(N.X, N.Y, 0.f).GetSafeNormal();
				const FVector Side = FVector::CrossProduct(FVector::UpVector, Out);
				P = Foot + Out * Rnd(0.3f, 2.2f) * 100.f + Side * Rnd(-1.4f, 1.4f) * 100.f + FVector(0, 0, S * 30.f);
			}
			Lump(bGround ? 0 : 1, P, FVector(S, S * Rnd(0.6f, 1.f), S * Rnd(0.4f, 0.8f)));
		}

	// Sustained flames need deposited fuel. Ordinary HE leaves dust and soot,
	// rather than randomly setting bare concrete or a metal wall on fire.
	const int32 NF = bFire ? (bGround ? 3 : 1) : 0;
	for (int32 i = 0; i < NF; ++i)
	{
		while (Fires.Num() >= MaxFires) Fires.RemoveAt(0);
		FScarFire F;
		const float A = Rnd(0.f, 2.f * PI), Rd = Rnd(0.f, 0.7f) * Rr;
		F.Pos = Pos + N * 15.f + (bGround ? (Tf * (FMath::Cos(A) * Rd + Graze * Rr * 0.5f) + T2 * FMath::Sin(A) * Rd) * 100.f : FVector::ZeroVector);
		F.Normal = N;
		F.Scale = (0.45f + 0.22f * Rr) * (bFire ? 1.3f : 1.f) * (bGround ? 1.f : 0.7f);
		F.FlameLife = (4.f + 2.5f * Rr) * BurnK * Rnd(0.75f, 1.25f) * (bGround ? 1.f : 0.6f);
		F.SmokeLife = F.FlameLife + 6.f + 4.f * Rr;
		F.FlameT = Rnd(0.f, 0.1f);
		Fires.Add(F);
	}
	return true;
}

void ARobotScars::AddSurfaceChip(UPrimitiveComponent* Surface,const FVector& Pos,const FVector& Normal,const FVector& Dir,float Damage,ERobotImpactSurface Material)
{
	const FVector N=Normal.GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector),D=Dir.GetSafeNormal();const FVector Tf=AlongSurface(D,N);
	const float Graze=1.f-FMath::Clamp(-FVector::DotProduct(D,N),0.f,1.f);const int32 Shape=Graze<.18f?0:Graze<.6f?1:2,Variant=FMath::RandRange(0,3);
	const bool Metal=Material==ERobotImpactSurface::Metal,Wood=Material==ERobotImpactSurface::Wood;
	const FLinearColor Color=Material==ERobotImpactSurface::Soil?FLinearColor(.75f,.57f,.35f):Material==ERobotImpactSurface::Brick?FLinearColor(1.4f,.6f,.35f):Wood?FLinearColor(.8f,.52f,.27f):Metal?FLinearColor(.6f,.65f,.7f):FLinearColor(1.5f,1.48f,1.4f);
	const FName Key(*FString::Printf(TEXT("bullet_%d_%d_%d"),int32(Material),Shape,Variant));
	auto* M=Mat(Key,FName(*FString::Printf(TEXT("ScarBlast_%d_%d"),Shape,Variant)),FName(*FString::Printf(TEXT("ScarBlast_%d_%dN"),Shape,Variant)),Color,.9f,Metal?.6f:.96f);
	const float Radius=FMath::Clamp(2.f+FMath::Sqrt(FMath::Max(0.f,Damage))*1.4f,3.f,18.f)*(Metal?.5f:1.f);
	const float HalfAlong=Radius*(1.f+.7f*Graze)*(Wood?1.35f:1.f)*Rnd(.9f,1.1f),HalfAcross=Radius*Rnd(.85f,1.08f);
	const float Shift=.22f*(Shape==0?0.f:Shape==1?.45f:.85f)*HalfAlong;
	auto* MarkC=Mark(M,Pos+Tf*Shift+N*.8f,N,Tf,HalfAlong,HalfAcross,12.f,Shape==0?Rnd(-PI,PI):Rnd(-.12f,.12f),5,90.f,30.f);
	if(MarkC && Surface && Surface->IsSimulatingPhysics())
	{
		const FTransform Transform=MarkC->GetComponentTransform();MarkC->AttachToComponent(Surface,FAttachmentTransformRules::KeepWorldTransform);MarkC->SetAbsolute(false,false,true);MarkC->SetWorldTransform(Transform);
	}
}

void ARobotScars::AddChip(const FVector& Pos, const FVector& Normal, const FVector& Dir, float Damage)
{
	const FVector N = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	const FVector D = Dir.GetSafeNormal();
	const float Graze = 1.f - FMath::Clamp(-FVector::DotProduct(D, N), 0.f, 1.f);
	const FVector Tf = AlongSurface(D, N);
	// a chipped hollow, longer when the round came in at a slant
	const float Rc = FMath::Clamp(0.06f + FMath::Sqrt(FMath::Max(0.f, Damage)) * 0.03f, 0.07f, 0.45f);
	if (UMaterialInstanceDynamic* M = Mat(TEXT("crater_concrete"), TEXT("ScarCrater"), TEXT("ScarCraterN"), FLinearColor(1.15f, 1.15f, 1.12f), 1.f, 0.9f))
		Mark(M, Pos + N * 1.f, N, Tf, Rc * (1.f + 0.8f * Graze) * 100.f, Rc * 100.f, 18.f, Graze < 0.3f ? Rnd(-PI, PI) : Rnd(-0.2f, 0.2f), 4, 90.f, 30.f);
	// chips knocked off, lit grey, bouncing on the floor
	if (ARobotFxHost* H = ARobotFxHost::Get(this))
	{
		const FVector Refl = D - 2.f * FVector::DotProduct(D, N) * N;
		const int32 NC = FMath::Clamp(2 + FMath::RoundToInt(FMath::Sqrt(FMath::Max(0.f, Damage)) * 0.5f), 2, 9);
		for (int32 i = 0; i < NC; ++i)
		{
			FRobotParticle P;
			P.Look = ERobotFxLook::Rubble;
			P.Shape = ERobotFxShape::Shard;
			P.Pos = Pos + N * 4.f;
			FVector V = (N * 0.8f + Refl * 0.4f + FMath::VRand() * 0.6f).GetSafeNormal();
			if (FVector::DotProduct(V, N) < 0.f) V -= 2.f * FVector::DotProduct(V, N) * N;
			P.Vel = V * Rnd(2.5f, 7.f);
			P.Gravity = 9.8f;
			P.Drag = 0.3f;
			P.bWorldCollision = i<3;P.bFloor=!P.bWorldCollision;
			P.Rot = FQuat(FMath::VRand(), Rnd(0.f, 2.f * PI));
			P.Spin = Rnd(-14.f, 14.f);
			const float S = Rnd(0.025f, 0.07f) * (0.7f + Rc * 2.f);
			P.Size0 = P.Size1 = FVector(S, S * Rnd(0.5f, 1.f), S * Rnd(0.4f, 0.9f));
			const float G = Rnd(0.34f, 0.5f);
			P.Color0 = P.Color1 = FLinearColor(G, G, G * 0.97f);
			P.Alpha0 = P.Alpha1 = 1.f;
			P.Life = Rnd(1.2f, 2.4f);
			H->Spawn(P);
		}
	}
	// heavy rounds leave a lump of concrete at the foot of the wall
	if (FMath::FRand() < FMath::Clamp(Damage / 60.f, 0.05f, 0.8f))
	{
		FVector Foot;
		if (FRobotFx::GroundUnder(this, Pos + N * 60.f, 2000.f, Foot))
		{
			const FVector Out = FVector(N.X, N.Y, 0.f).GetSafeNormal();
			const float S = Rnd(0.06f, 0.14f) * (0.8f + Rc * 2.f);
			Lump(1, Foot + Out * Rnd(0.2f, 1.2f) * 100.f + FVector(Rnd(-60.f, 60.f), Rnd(-60.f, 60.f), S * 30.f), FVector(S, S * Rnd(0.6f, 1.f), S * Rnd(0.4f, 0.8f)));
		}
	}
}

void ARobotScars::AddFire(const FVector& Pos, const FVector& Normal, float Scale, float FlameLife, float SmokeLife)
{
	const FVector N=Normal.GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector);
	// Nearby drops refuel one little patch; they must not consume the entire fire/decal pool.
	if(Scale<=.55f)for(auto& Existing:Fires)
		if(Existing.Scale<=.6f && FVector::DistSquared(Existing.Pos,Pos)<FMath::Square(65.f) && FVector::DotProduct(Existing.Normal,N)>.9f)
		{
			Existing.FlameLife=FMath::Max(Existing.FlameLife-Existing.Age,FlameLife);
			Existing.SmokeLife=FMath::Max(Existing.SmokeLife-Existing.Age,SmokeLife);
			Existing.Age=0;Existing.Scale=FMath::Min(.55f,FMath::Max(Existing.Scale,Scale)+.012f);return;
		}
	while (Fires.Num() >= MaxFires) Fires.RemoveAt(0);
	FScarFire F;
	F.Normal = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	F.Pos = Pos + F.Normal * FMath::Clamp(Scale*12.f,2.f,12.f);
	F.Scale = FMath::Max(0.15f, Scale);
	F.FlameLife = FMath::Max(0.5f, FlameLife);
	F.SmokeLife = FMath::Max(F.FlameLife + 1.f, SmokeLife);
	F.FlameT = Rnd(0.f, 0.1f);
	Fires.Add(F);
	// the gel chars what it burns on
	if (UMaterialInstanceDynamic* MBurn = Mat(TEXT("burn"), TEXT("ScarBurn"), TEXT("ScarFlatN"), FLinearColor::White, 0.92f, 1.f))
		Mark(MBurn, Pos + F.Normal * 2.f, F.Normal, AlongSurface(FMath::VRand(), F.Normal), Scale * Rnd(55.f, 75.f), Scale * Rnd(45.f, 65.f), 30.f, Rnd(-PI, PI), 1, 90.f, 30.f);
}

void ARobotScars::AddGouge(const FVector& Pos, const FVector& Normal, const FVector& Dir, float LengthM, float WidthM)
{
	const FVector N = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	const FVector Tf = AlongSurface(Dir, N), T2 = FVector::CrossProduct(N, Tf).GetSafeNormal();
	const float L = FMath::Max(0.5f, LengthM) * 100.f, Wd = FMath::Max(0.1f, WidthM) * 100.f;
	UMaterialInstanceDynamic* MCrater = Mat(TEXT("crater_earth"), TEXT("ScarCrater"), TEXT("ScarCraterN"), FLinearColor(0.9f, 0.78f, 0.64f), 1.f, 0.95f);
	UMaterialInstanceDynamic* MStreak = Mat(TEXT("streak"), TEXT("ScarStreak"), TEXT("ScarFlatN"), FLinearColor::White, 0.85f, 1.f);
	UMaterialInstanceDynamic* MBurn = Mat(TEXT("burn"), TEXT("ScarBurn"), TEXT("ScarFlatN"), FLinearColor::White, 0.92f, 1.f);
	// the furrow: a string of stretched pits that narrows and shallows as the slug skips out of the ground
	const int32 Steps = FMath::Clamp(FMath::RoundToInt(L / (Wd * 1.6f)), 2, 9);
	for (int32 i = 0; i < Steps; ++i)
	{
		const float T = (i + 0.5f) / Steps;
		const float Half = L / Steps * 0.75f;
		const float Across = Wd * FMath::Lerp(1.f, 0.45f, T) * Rnd(0.85f, 1.1f);
		Mark(MCrater, Pos + Tf * T * L + T2 * Rnd(-0.08f, 0.08f) * Wd + N * 2.f, N, Tf, Half, Across, 40.f, Rnd(-0.05f, 0.05f), 3, 150.f, 40.f);
	}
	// soot and grit smeared along it, and a scorched start where the slug's heat hit
	if (MStreak) Mark(MStreak, Pos + Tf * L * 0.55f + N * 2.f, N, Tf, L * 0.65f, Wd * 1.4f, 40.f, Rnd(-0.03f, 0.03f), 2, 120.f, 40.f);
	if (MBurn) Mark(MBurn, Pos + N * 2.f, N, Tf, Wd * 1.5f, Wd * 1.2f, 40.f, Rnd(-PI, PI), 1, 120.f, 40.f);
	// earth thrown up to both sides of the furrow
	for (int32 i = 0; i < FMath::Clamp(FMath::RoundToInt(L / 30.f), 4, 18); ++i)
	{
		const float T = Rnd(0.f, 1.f), Side = FMath::FRand() < 0.5f ? -1.f : 1.f;
		const float S = Rnd(0.05f, 0.16f) * FMath::Sqrt(WidthM * 3.f);
		Lump(0, Pos + Tf * T * L + T2 * Side * Wd * Rnd(0.7f, 1.6f) + N * S * 30.f, FVector(S * Rnd(1.f, 1.8f), S, S * Rnd(0.4f, 0.7f)));
	}
}

void ARobotScars::AddLichtenberg(const FVector& Pos, const FVector& Normal, const FVector& Dir, float RadiusM)
{
	const FVector N = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	UMaterialInstanceDynamic* M = Mat(TEXT("lichtenberg"), TEXT("ScarLichtenberg"), TEXT("ScarFlatN"), FLinearColor::White, 0.95f, 0.85f);
	if (!M) M = Mat(TEXT("burn"), TEXT("ScarBurn"), TEXT("ScarFlatN"), FLinearColor::White, 0.92f, 1.f); // art not generated yet: plain soot
	const float Rc = FMath::Max(0.3f, RadiusM) * 100.f;
	Mark(M, Pos + N * 2.f, N, AlongSurface(Dir, N), Rc * Rnd(0.9f, 1.15f), Rc * Rnd(0.9f, 1.15f), 30.f, Rnd(-PI, PI), 2, 120.f, 40.f);
}

void ARobotScars::Clear()
{
	for (UDecalComponent* D : Decals) if (IsValid(D)) D->DestroyComponent();
	Decals.Reset();
	for (UDecalComponent* D : Prints) if (IsValid(D)) D->DestroyComponent();
	Prints.Reset();
	if (RubbleEarth) RubbleEarth->ClearInstances();
	if (RubbleConcrete) RubbleConcrete->ClearInstances();
	NextRubble[0] = NextRubble[1] = 0;
	Fires.Reset();
	for (FScarMelt& M : Melts) if (UDecalComponent* D = M.Decal.Get()) D->DestroyComponent();
	Melts.Reset();
}

void ARobotScars::AddMelt(UPrimitiveComponent* Surface, const FVector& Pos, const FVector& Normal, const FVector& Dir, float K, float Dt, bool bMetal)
{
	if (!Surface || Dt <= 0.f) return;
	UMaterialInterface* Base = FRobotArt::MeltMaterial();
	if (!Base) return;
	const FVector N = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	const FVector D = Dir.GetSafeNormal();
	const float Cos = FMath::Clamp(-FVector::DotProduct(D, N), 0.25f, 1.f);
	const float MaxR = bMetal ? 9.f : 13.f;
	// the scar already under the beam, if any: it widens and heats up again
	for (int32 I = Melts.Num() - 1; I >= 0; --I)
	{
		FScarMelt& M = Melts[I];
		UDecalComponent* Dc = M.Decal.Get();
		if (!Dc || M.Surface.Get() != Surface) continue;
		const FVector C = Surface->GetComponentTransform().TransformPosition(M.Local);
		if (FVector::Dist(C, Pos) > M.Radius * M.Stretch * 0.8f + 2.f) continue;
		M.Heat = FMath::Min(1.f, M.Heat + Dt * (1.2f + 2.5f * K));
		M.Radius = FMath::Min(MaxR, M.Radius + Dt * (1.5f + 5.f * K));
		Dc->DecalSize = FVector(6.f, M.Radius * M.Stretch, M.Radius);
		Dc->MarkRenderStateDirty();
		return;
	}
	// a new scar
	Melts.RemoveAll([](const FScarMelt& M) { return !M.Decal.IsValid(); });
	if (Melts.Num() >= MaxMelts) Melts.RemoveAt(0); // stays on the surface, cooled; just no longer tracked
	AActor* Host = Surface->GetOwner();
	const bool bRide = Surface->Mobility == EComponentMobility::Movable && Host;
	UObject* Outer = bRide ? static_cast<UObject*>(Host) : static_cast<UObject*>(this);
	UDecalComponent* Dc = NewObject<UDecalComponent>(Outer);
	if (bRide) Host->AddInstanceComponent(Dc);
	else { Dc->SetupAttachment(RootComponent); Dc->SetUsingAbsoluteLocation(true); Dc->SetUsingAbsoluteRotation(true); Dc->SetUsingAbsoluteScale(true); }
	Dc->SetMobility(EComponentMobility::Movable);
	UMaterialInstanceDynamic* Mid = UMaterialInstanceDynamic::Create(Base, Dc);
	if (bMetal)
	{
		Mid->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.f, 1.f, 1.f));
		Mid->SetScalarParameterValue(TEXT("Metallic"), 1.f);
		Mid->SetScalarParameterValue(TEXT("Roughness"), 0.32f);
	}
	else
	{
		// fused concrete: a dark, glassy skin
		Mid->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.3f, 0.27f, 0.24f));
		Mid->SetScalarParameterValue(TEXT("Metallic"), 0.f);
		Mid->SetScalarParameterValue(TEXT("Roughness"), 0.18f);
	}
	Mid->SetScalarParameterValue(TEXT("Glow"), 0.f);
	Dc->SetDecalMaterial(Mid);
	FScarMelt M;
	M.Radius = 2.5f;
	// a slanted beam lays an oval spot on the surface, long along the beam's line
	M.Stretch = FMath::Clamp(1.f / FMath::Sqrt(Cos), 1.f, 1.9f);
	M.Heat = 0.6f;
	M.bMetal = bMetal;
	Dc->DecalSize = FVector(6.f, M.Radius * M.Stretch, M.Radius);
	Dc->SortOrder = 12;
	Dc->SetFadeScreenSize(0.001f);
	Dc->RegisterComponent();
	Dc->SetWorldLocationAndRotation(Pos + N * 0.5f, FRotationMatrix::MakeFromXY(-N, AlongSurface(D, N)).Rotator());
	if (bRide) Dc->AttachToComponent(Surface, FAttachmentTransformRules::KeepWorldTransform);
	else Dc->SetFadeOut(150.f, 30.f, false);
	M.Decal = Dc; M.Mid = Mid; M.Surface = Surface;
	M.Local = Surface->GetComponentTransform().InverseTransformPosition(Pos);
	Melts.Add(M);
	// on concrete the heat also soots and scorches round it, longer along the beam's line and creeping up a wall
	if (!bMetal && FMath::FRand() < 0.5f)
		if (UMaterialInstanceDynamic* Soot = Mat(TEXT("LaserSoot"), TEXT("T_ScarBurn"), TEXT("T_ScarFlatN"), FLinearColor(0.5f, 0.45f, 0.4f), 0.55f, 0.95f))
		{
			const FVector Up = FVector::VectorPlaneProject(FVector::UpVector, N).GetSafeNormal();
			const FVector At = Pos + (Up.IsNearlyZero() ? FVector::ZeroVector : Up * 6.f);
			Mark(Soot, At, N, AlongSurface(D, N), 14.f * M.Stretch, 12.f, 10.f, 0.f, 3, 120.f, 30.f);
		}
}

void ARobotScars::TickMelts(float Dt)
{
	for (int32 I = Melts.Num() - 1; I >= 0; --I)
	{
		FScarMelt& M = Melts[I];
		UMaterialInstanceDynamic* Mid = M.Mid.Get();
		if (!M.Decal.IsValid() || !Mid) { Melts.RemoveAt(I); continue; }
		if (M.Heat <= 0.f) continue;
		// cools from white-orange through dull red to nothing in a few seconds
		M.Heat = FMath::Max(0.f, M.Heat - Dt * 0.3f);
		Mid->SetScalarParameterValue(TEXT("Glow"), FMath::Square(M.Heat) * (M.bMetal ? 40.f : 25.f));
	}
}

void ARobotScars::Tick(float Dt)
{
	Super::Tick(Dt);
	if (Dt > 0.f && Melts.Num()) TickMelts(Dt);
	if (Dt <= 0.f || !Fires.Num()) return;
	ARobotFxHost* H = ARobotFxHost::Get(this);
	for (int32 i = Fires.Num() - 1; i >= 0; --i)
	{
		FScarFire& F = Fires[i];
		F.Age += Dt;
		if (F.Age >= F.SmokeLife) { Fires.RemoveAt(i); continue; }
		if (F.Age < F.FlameLife)
		{
			// open flame, dying down: smaller and less often as it burns out
			const float S = FMath::Pow(1.f - F.Age / F.FlameLife, 0.7f);
			F.FlameT -= Dt;
			while (F.FlameT <= 0.f)
			{
				const FVector J(Rnd(-1.f, 1.f), Rnd(-1.f, 1.f), 0.f);
				FRobotFx::Fire(this, F.Pos + FVector::VectorPlaneProject(J, F.Normal) * F.Scale * 60.f, F.Scale * (0.35f + 0.75f * S));
				F.FlameT += 0.06f / (0.25f + S);
			}
			F.LightT -= Dt;
			if (H && S > 0.3f && F.LightT <= 0.f)
			{
				H->Flash(F.Pos + F.Normal * 60.f, FLinearColor(1.f, 0.55f, 0.2f), (F.Scale<=.55f?.35f*F.Scale*F.Scale:1.2f*F.Scale)*S, F.Scale<=.55f?2.f:3.f+3.f*F.Scale, 0.3f);
				F.LightT = Rnd(0.18f, 0.3f);
				// fuel burning under a tree warms its boughs (the server decides whether it catches)
				FRobotGround::Heat(F.Pos, 1.5f + F.Scale, 0.02f * S);
			}
		}
		else
		{
			// smouldering: a thinning column of grey smoke, and embers glowing in the ashes at first
			const float K = 1.f - (F.Age - F.FlameLife) / FMath::Max(0.1f, F.SmokeLife - F.FlameLife);
			F.SmokeT -= Dt;
			if (F.SmokeT <= 0.f)
			{
				// the smoke of a dying fire pales from sooty to grey and trails off on the wind
				FRobotFx::FireSmoke(this, F.Pos + F.Normal * Rnd(30.f, 90.f), (0.9f + 0.8f * F.Scale) * (0.5f + 0.5f * K), 3.5f, 0.25f + 0.45f * K,
					RobotFireAir::WindAt(this, F.Pos) * 0.3f + FVector(Rnd(-0.2f, 0.3f), Rnd(-0.2f, 0.2f), 0.8f + 0.9f * K), 0.3f * K);
				F.SmokeT = 0.3f / (0.3f + K);
			}
			F.EmberT -= Dt;
			if (H && K > 0.55f && F.EmberT <= 0.f)
			{
				FRobotParticle E;
				E.Pos = F.Pos + FVector(Rnd(-50.f, 50.f), Rnd(-50.f, 50.f), 0.f) * F.Scale;
				E.Size0 = FVector(0.1f * F.Scale);
				E.Size1 = FVector(0.04f * F.Scale);
				E.Color0 = FLinearColor(1.f, 0.35f, 0.06f) * 3.f * K;
				E.Color1 = FLinearColor(0.6f, 0.08f, 0.01f);
				E.FadeIn = 0.3f;
				E.Life = Rnd(0.6f, 1.2f);
				H->Spawn(E);
				F.EmberT = Rnd(0.1f, 0.25f);
			}
		}
	}
}
