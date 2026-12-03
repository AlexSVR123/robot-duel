#include "RobotFx.h"
#include "RobotBurnFlow.h"
#include "RobotNet.h"
#include "RobotVillageScenery.h"
#include "RobotScars.h"
#include "RobotNiagaraFire.h"
#include "RobotFireAir.h"
#include "RobotGunFeel.h"

#include "RobotArt.h"
#include "RobotAtmosphere.h"
#include "RobotProjectile.h" // FRobotShapes
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<float> CVarHaze(TEXT("rd.Haze"), 1.f, TEXT("Robot Duel: strength of the heat shimmer over hot barrels and fresh muzzle gas. 0 = off."), ECVF_Default);
	constexpr float CM = 100.f;
	float R(float A, float B) { return FMath::FRandRange(A, B); }
	FQuat FlameFacing(const FVector& Axis, const FVector& ToEye, const FRotator& View)
	{
		const FVector Normal=ToEye.GetSafeNormal(UE_SMALL_NUMBER,-View.Vector());
		FVector Right=FVector::CrossProduct(Axis,Normal).GetSafeNormal();
		if(Right.IsNearlyZero())Right=View.RotateVector(FVector::RightVector);
		return FRotationMatrix::MakeFromZX(Normal,Right).ToQuat();
	}
	FLinearColor Hot(const FLinearColor& C, float WhiteMix, float Bright)
	{
		FLinearColor O = FMath::Lerp(C, FLinearColor::White, WhiteMix) * Bright;
		O.A = 1.f;
		return O;
	}
	FVector RandDir(const FVector& Bias, float Spread)
	{
		FVector D = FMath::VRand();
		if (!Bias.IsNearlyZero()) D = (Bias.GetSafeNormal() + D * Spread).GetSafeNormal();
		return D;
	}
	float ContactGlintSize(const UObject* W,const FVector& At,float PhysicalSize)
	{
		auto* World=W?W->GetWorld():nullptr;auto* PC=World?World->GetFirstPlayerController():nullptr;
		if(!PC)return PhysicalSize;
		int32 Width=0,Height=0;PC->GetViewportSize(Width,Height);if(Width<=0)return PhysicalSize;
		FVector Eye;FRotator View;PC->GetPlayerViewPoint(Eye,View);
		const float Fov=PC->PlayerCameraManager?PC->PlayerCameraManager->GetFOVAngle():90.f;
		const float PixelM=FVector::Dist(Eye,At)/CM*2.f*FMath::Tan(FMath::DegreesToRadians(Fov*.5f))/Width;
		return FMath::Max(PhysicalSize,FMath::Min(.35f,PixelM*3.5f));
	}
	// Contact frame shared by ballistic chips and blast ejecta. This only shapes
	// visible material thrown off a surface; HE overpressure is handled by combat.
	struct FImpactFrame
	{
		FVector N, Dir, Forward, Side, Reflected, Out;
		float Graze = 0.f;
		bool bAir = false;
		FImpactFrame(const FVector& Incoming, const FVector& Normal, bool bInAir)
		{
			bAir = bInAir;
			N = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
			Dir = Incoming.GetSafeNormal(UE_SMALL_NUMBER, -N);
			const float Incidence = FMath::Clamp(-FVector::DotProduct(Dir, N), 0.f, 1.f);
			Graze = bAir ? 0.f : 1.f - Incidence;
			Forward = FVector::VectorPlaneProject(Dir, N).GetSafeNormal();
			if (Forward.IsNearlyZero())
				Forward = FVector::CrossProduct(N, FMath::Abs(N.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
			Side = FVector::CrossProduct(N, Forward).GetSafeNormal();
			Reflected = Dir - 2.f * FVector::DotProduct(Dir, N) * N;
			Out = (N * (1.f - 0.5f * Graze) + Reflected * (0.2f + 0.8f * Graze)).GetSafeNormal();
		}
		FVector Outside(FVector V) const
		{
			if (bAir) return V.GetSafeNormal();
			const float D = FVector::DotProduct(V, N);
			if (D < 0.f) V -= 2.f * D * N;
			return (V + N * 0.04f).GetSafeNormal();
		}
		FVector Fan(float Spread = 0.85f) const { return bAir ? FMath::VRand() : Outside(RandDir(Out, Spread)); }
		FVector SurfaceFan() const
		{
			const float A = R(-PI, PI);
			return (Forward * FMath::Cos(A) + Side * FMath::Sin(A) + Forward * Graze * 1.25f).GetSafeNormal();
		}
	};
}

// ------------------------------------------------------------------ host

ARobotFxHost::ARobotFxHost()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostPhysics; // sample this frame's animated and physics-driven burn surfaces
	PrimaryActorTick.bTickEvenWhenPaused = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	for (int32 i = 0; i < 12; ++i)
	{
		FRobotFlashLight L;
		L.Light = CreateDefaultSubobject<UPointLightComponent>(*FString::Printf(TEXT("Flash%d"), i));
		L.Light->SetupAttachment(RootComponent);
		L.Light->SetUsingAbsoluteLocation(true);
		L.Light->SetCastShadows(false);
		L.Light->SetIntensityUnits(ELightUnits::Candelas);
		L.Light->SetIntensity(0.f);
		L.Light->SetVisibility(false);
		L.Light->SetSourceRadius(30.f);
		Lights.Add(L);
	}
}

ARobotFxHost* ARobotFxHost::Get(const UObject* WorldContext)
{
	UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!W) return nullptr;
	static TWeakObjectPtr<ARobotFxHost> Cached;
	if (Cached.IsValid() && Cached->GetWorld() == W) return Cached.Get();
	for (TActorIterator<ARobotFxHost> It(W); It; ++It) { Cached = *It; return *It; }
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ARobotFxHost* H = W->SpawnActor<ARobotFxHost>(ARobotFxHost::StaticClass(), FTransform::Identity, P);
	Cached = H;
	return H;
}

UStaticMesh* ARobotFxHost::MeshFor(ERobotFxShape S) const
{
	switch (S)
	{
	case ERobotFxShape::Cube: return FRobotShapes::Cube();
	case ERobotFxShape::Cylinder: return FRobotShapes::Cylinder();
	case ERobotFxShape::Plane: return FRobotShapes::Plane();
	case ERobotFxShape::Shard: return FRobotShapes::Shard();
	default: return FRobotShapes::Sphere();
	}
}

UMaterialInterface* ARobotFxHost::MaterialFor(ERobotFxLook L)
{
	if(L==ERobotFxLook::Soil || L==ERobotFxLook::Brick || L==ERobotFxLook::Wood || L==ERobotFxLook::Glass || L==ERobotFxLook::Asphalt || L==ERobotFxLook::Snow || L==ERobotFxLook::Ice)
	{
		auto& M=FragmentMats.FindOrAdd(L);if(!M)
		{
			const FLinearColor Color=L==ERobotFxLook::Snow?FLinearColor(.86f,.9f,.96f):L==ERobotFxLook::Ice?FLinearColor(.42f,.72f,.8f):L==ERobotFxLook::Soil?FLinearColor(.19f,.12f,.065f):L==ERobotFxLook::Brick?FLinearColor(.42f,.16f,.085f):L==ERobotFxLook::Wood?FLinearColor(.39f,.25f,.12f):L==ERobotFxLook::Glass?FLinearColor(.28f,.39f,.4f):FLinearColor(.075f,.072f,.065f);
			M=FRobotArt::Surface(this,FRobotSurface(Color,L==ERobotFxLook::Glass?.15f:0.f,L==ERobotFxLook::Glass || L==ERobotFxLook::Ice?.1f:L==ERobotFxLook::Snow?.7f:.96f).Detail(TEXT("Grain"),2.f,.35f));
		}
		return M;
	}
	if (L == ERobotFxLook::Brass)
	{
		auto& M = FragmentMats.FindOrAdd(L);
		if (!M) M = FRobotArt::Surface(this, FRobotSurface(FLinearColor(0.80f, 0.56f, 0.20f), 0.9f, 0.34f));
		return M;
	}
	switch (L)
	{
	case ERobotFxLook::Metal:
		if (!MetalMat) MetalMat = FRobotArt::Surface(this, FRobotSurface(FLinearColor(0.38f, 0.4f, 0.43f), 0.8f, 0.42f));
		return MetalMat;
	case ERobotFxLook::Rubble:
		if (!RubbleMat) RubbleMat = FRobotArt::Surface(this, FRobotSurface(FLinearColor(0.3f, 0.285f, 0.26f), 0.f, 0.94f));
		return RubbleMat;
	case ERobotFxLook::Smoke:
		if (UMaterialInterface* Cloud = FRobotArt::SmokeCloudMaterial()) return Cloud;
		return FRobotArt::FxSmoke(this);
	case ERobotFxLook::Flame:
		if (UMaterialInterface* Flame = FRobotArt::FlameMaterial()) return Flame;
		return FRobotArt::FxAdd(this);
	case ERobotFxLook::Ring:
		if (!RingMat) RingMat = FRobotArt::FxAdd(this, TEXT("Ring"), false);
		return RingMat;
	case ERobotFxLook::Haze:
		if (UMaterialInterface* Haze = FRobotArt::HazeMaterial()) return Haze;
		return FRobotArt::FxSmoke(this);
	case ERobotFxLook::Scorch:
		if (!ScorchMat) ScorchMat = FRobotArt::FxSmoke(this, TEXT("Scorch"), false);
		return ScorchMat;
	default: return FRobotArt::FxAdd(this);
	}
}

UStaticMeshComponent* ARobotFxHost::TakeComp(ERobotFxLook Look, ERobotFxShape Shape)
{
	UStaticMeshComponent* C = nullptr;
	while (FreeComps.Num() && !C) C = FreeComps.Pop();
	if (!C)
	{
		C = NewObject<UStaticMeshComponent>(this);
		C->SetMobility(EComponentMobility::Movable);
		C->SetupAttachment(RootComponent);
		C->SetUsingAbsoluteLocation(true);
		C->SetUsingAbsoluteRotation(true);
		C->SetUsingAbsoluteScale(true);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->bReceivesDecals = false;
		C->SetCanEverAffectNavigation(false);
		C->RegisterComponent();
	}
	C->SetStaticMesh(Look==ERobotFxLook::Flame?RobotBurnFlow::Ribbon():MeshFor(Shape));
	C->SetMaterial(0, MaterialFor(Look));
	C->SetVisibility(true);
	return C;
}

void ARobotFxHost::Release(FRobotParticle& P)
{
	if (P.Comp)
	{
		P.Comp->SetVisibility(false);
		FreeComps.Add(P.Comp);
		P.Comp = nullptr;
	}
}

void ARobotFxHost::Spawn(const FRobotParticle& In)
{
	if (Live.Num() >= MaxParticles)
	{
		Release(Live[0]);
		Live.RemoveAt(0);
	}
	if (In.Look == ERobotFxLook::Scorch)
	{
		int32 N = 0, Oldest = INDEX_NONE;
		for (int32 i = 0; i < Live.Num(); ++i)
			if (Live[i].Look == ERobotFxLook::Scorch) { if (Oldest == INDEX_NONE) Oldest = i; ++N; }
		if (N >= MaxScorch && Oldest != INDEX_NONE) Live[Oldest].Age = FMath::Max(Live[Oldest].Age, Live[Oldest].Life * 0.93f);
	}
	FRobotParticle P = In;
	P.CollisionFrom=P.Pos;
	P.Age = 0.f;
	P.Life = FMath::Max(0.02f, P.Life);
	if(P.Look==ERobotFxLook::Flame)
	{
		P.Shape=ERobotFxShape::Plane;P.SmokePhase=R(0.f,31.f);P.Size0.Z=P.Size1.Z=1.f;
		P.FlameAxis=P.FlameAxis.GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector);
		if(auto* PC=GetWorld()->GetFirstPlayerController()){FVector Eye;FRotator View;PC->GetPlayerViewPoint(Eye,View);P.Rot=FlameFacing(P.FlameAxis,Eye-P.Pos,View);}
	}
	if (P.Look == ERobotFxLook::Smoke)
	{
		// Density sprites replace smooth translucent sphere shells. Depth fading and
		// overlapping, differently shaped lobes hide both the card and its bounds.
		P.Shape = ERobotFxShape::Plane;
		P.SmokePhase = R(0.f, 100.f);
		const bool bFlat = P.Size0.Z < FMath::Max(P.Size0.X, P.Size0.Y) * 0.65f;
		P.SmokeRoll = bFlat ? R(-0.25f, 0.25f) : R(-PI, PI);
		P.Spin = R(-0.10f, 0.10f);
		const float Aspect = R(0.85f, 1.2f);
		P.Size0 = FVector(FMath::Sqrt(P.Size0.X * P.Size0.Y) * Aspect, P.Size0.Z / Aspect, 1.f) * FVector(1.6f, 1.6f, 1.f);
		P.Size1 = FVector(FMath::Sqrt(P.Size1.X * P.Size1.Y) * Aspect, P.Size1.Z / Aspect, 1.f) * FVector(1.6f, 1.6f, 1.f);
		if (auto* PC = GetWorld()->GetFirstPlayerController())
		{
			FVector Eye; FRotator View; PC->GetPlayerViewPoint(Eye, View);
			P.Rot = FRotationMatrix::MakeFromZX(Eye - P.Pos, View.RotateVector(FVector::RightVector)).ToQuat() * FQuat(FVector::UpVector, P.SmokeRoll);
		}
	}
	P.Comp = TakeComp(P.Look, P.Shape);
	if(P.Look==ERobotFxLook::Smoke && P.Gravity>=.3f)
	{
		auto& Dust=FragmentMats.FindOrAdd(ERobotFxLook::Smoke);if(!Dust){auto* M=UMaterialInstanceDynamic::Create(FRobotArt::SmokeCloudMaterial(),this);M->SetScalarParameterValue(TEXT("DepthFadeCm"),8.f);Dust=M;}P.Comp->SetMaterial(0,Dust);
	}
	P.Comp->SetBoundsScale(P.Look==ERobotFxLook::Flame?2.f:1.f);
	P.Comp->SetWorldLocationAndRotation(P.Pos, P.Rot);
	P.Comp->SetWorldScale3D(P.Size0);
	P.Comp->SetCustomPrimitiveDataVector4(0, FVector4(P.Color0.R, P.Color0.G, P.Color0.B, P.FadeIn > 0.f ? 0.f : P.Alpha0));
	if (P.Look == ERobotFxLook::Smoke) P.Comp->SetCustomPrimitiveDataVector4(4, FVector4(FMath::FloorToInt(P.SmokePhase) % 4, 0.f, P.SmokePhase, 0.f));
	if (P.Look == ERobotFxLook::Flame)
	{
		P.Comp->SetCustomPrimitiveDataVector4(4,FVector4(P.SmokePhase,0.f,0.f,0.f));
		P.Comp->SetCustomPrimitiveDataVector4(8,FVector4(P.bSurfaceFlame?RobotBurnFlow::Bend(P.FlameFlow,P.Size0.Y,0.f,P.SmokePhase,P.FlameNormal):FVector::ZeroVector,0));
	}
	Live.Add(P);
}

void ARobotFxHost::Flash(const FVector& Pos, const FLinearColor& Color, float Intensity, float RadiusM, float Life)
{
	if (!Lights.Num()) return;
	FRobotFlashLight& L = Lights[NextLight];
	NextLight = (NextLight + 1) % Lights.Num();
	L.Age = 0.f;
	L.Life = FMath::Max(0.03f, Life);
	L.Peak = Intensity * 260.f; // candela: a muzzle flash lights the robot and floor around it
	L.Light->SetWorldLocation(Pos);
	L.Light->SetLightColor(Color);
	L.Light->SetAttenuationRadius(FMath::Max(2.f, RadiusM) * CM);
	L.Light->SetIntensity(L.Peak);
	L.Light->SetVisibility(true);
}

void ARobotFxHost::Clear()
{
	RobotNiagaraFire::Clear(GetWorld());
	FRobotGunFeel::Clear(GetWorld());
	for (FRobotParticle& P : Live) Release(P);
	Live.Reset();
	for (FRobotFlashLight& L : Lights) { L.Life = 0.f; L.Light->SetIntensity(0.f); L.Light->SetVisibility(false); }
}

void ARobotFxHost::Tick(float Dt)
{
	Super::Tick(Dt);
	if (GetWorld()->IsPaused()) Dt = 0.f; // freeze the simulation while cards still face an inspection camera
	RobotNiagaraFire::Tick(this,Dt);
	FRobotGunFeel::Tick(GetWorld(), Dt); // guns sliding back into battery, smoking muzzles, shimmer over hot barrels
	FVector Eye = FVector::ZeroVector; FRotator View = FRotator::ZeroRotator;
	float MetresPerPixelAtOneMetre = 0.f;
	if (auto* PC = GetWorld()->GetFirstPlayerController())
	{
		PC->GetPlayerViewPoint(Eye, View);
		int32 Width = 0, Height = 0; PC->GetViewportSize(Width, Height);
		const float Fov = PC->PlayerCameraManager ? PC->PlayerCameraManager->GetFOVAngle() : 90.f;
		if (Width > 0) MetresPerPixelAtOneMetre = 2.f * FMath::Tan(FMath::DegreesToRadians(Fov * .5f)) / Width;
	}
	// Round-robin a fixed budget of solid-fragment sweeps. Skipped particles keep
	// their last checked point, so their next sweep covers the travelled segment.
	TArray<int32,TInlineAllocator<128>> Candidates;for(int32 I=0;I<Live.Num();++I)if(Live[I].bWorldCollision)Candidates.Add(I);
	TBitArray<> TraceThisFrame(false,Live.Num());
	if(!Candidates.IsEmpty() && Dt>0.f){const int32 Count=FMath::Min(64,Candidates.Num());for(int32 I=0;I<Count;++I)TraceThisFrame[Candidates[(CollisionCursor+I)%Candidates.Num()]]=true;CollisionCursor=(CollisionCursor+Count)%Candidates.Num();}
	FCollisionObjectQueryParams SolidObjects;SolidObjects.AddObjectTypesToQuery(ECC_WorldStatic);SolidObjects.AddObjectTypesToQuery(ECC_WorldDynamic);SolidObjects.AddObjectTypesToQuery(ECC_PhysicsBody);
	FCollisionQueryParams FragmentQuery(SCENE_QUERY_STAT(ImpactFragments),false,this);
	const bool bTerrain = FRobotGround::HasTerrain(); // the village: chips and sparks bounce on the terrain
	const FVector AirNow = RobotFireAir::Wind(this); // m/s: what fire smoke and embers ride on
	for (int32 i = Live.Num() - 1; i >= 0; --i)
	{
		FRobotParticle& P = Live[i];
		P.Age += Dt;
		if (P.Age >= P.Life || !P.Comp) { Release(P); Live.RemoveAt(i); continue; }
		bool RootBound=false;
		if(P.bSurfaceFlame && Dt>0.f)
		{
			if(P.FlameSource.IsValid())
			{
				const FVector Root=P.FlameSource->GetComponentTransform().TransformPosition(P.FlameLocalRoot);
				const FVector Delta=Root-P.FlamePreviousRoot;
				// Respawn/teleport must never draw a burning bridge across the map.
				if(Delta.SizeSquared()>FMath::Square(500.f)){Release(P);Live.RemoveAt(i);continue;}
				if(!P.bFlameFirstTick)P.FlameSourceVelocity=(Delta/(Dt*CM)).GetClampedToMaxSize(35.f);
				P.bFlameFirstTick=false;P.FlamePreviousRoot=Root;
				P.FlameNormal=P.FlameSource->GetComponentTransform().TransformVectorNoScale(P.FlameLocalNormal).GetSafeNormal();
				P.FlameFlow=P.FlameWind-P.FlameSourceVelocity;
				P.FlameAxis=RobotBurnFlow::Axis(P.FlameFlow,P.FlameNormal);
				if(P.Age<=P.FlameBindTime)
				{
					const float K=P.Age/P.Life,Ease=1.f-FMath::Square(1.f-K);
					const float Length=FMath::Lerp(P.Size0.Y,P.Size1.Y,Ease);
					P.Pos=Root+P.FlameAxis*Length*.47f*CM;RootBound=true;
				}
				else
				{
					P.Vel=P.FlameSourceVelocity*.72f+P.FlameWind*.3f+FVector(0,0,1.15f);
					P.FlameSource.Reset();
				}
			}
			else
			{
				P.FlameNormal*=FMath::Exp(-4.f*Dt);
				P.FlameFlow=FMath::Lerp(P.FlameFlow,P.FlameWind,1.f-FMath::Exp(-3.f*Dt));
				P.FlameAxis=RobotBurnFlow::Axis(P.FlameFlow,P.FlameNormal);
			}
		}
		if (!RootBound && P.Drag > 0.f)
		{
			if (P.WindBorne > 0.f)
			{
				// Drag against the moving air: the puff ends up travelling with the wind, each one in its own small gust.
				const float Puff = P.WindBorne * (1.f + .22f * FMath::Sin(P.SmokePhase + P.Age * .7f));
				const FVector Carried(AirNow.X * Puff, AirNow.Y * Puff, 0.f);
				P.Vel = Carried + (P.Vel - Carried) * FMath::Exp(-P.Drag * Dt);
			}
			else P.Vel *= FMath::Exp(-P.Drag * Dt);
		}
		const float LiftRamp = P.Gravity < 0.f && P.BuoyancyDelay > 0.f
			? FMath::SmoothStep(0.f, 0.4f, P.Age - P.BuoyancyDelay) : 1.f;
		if(!RootBound){P.Vel.Z -= P.Gravity * LiftRamp * Dt;P.Pos += P.Vel * Dt * CM;}
		if(P.bWorldCollision && TraceThisFrame[i])
		{
			FHitResult Contact;
			if(GetWorld()->LineTraceSingleByObjectType(Contact,P.CollisionFrom,P.Pos,SolidObjects,FragmentQuery))
			{
				const FVector N=Contact.ImpactNormal.GetSafeNormal();P.Pos=Contact.ImpactPoint+N*FMath::Clamp(P.Size0.GetMin()*50.f,.6f,2.f);
				const float Vn=FVector::DotProduct(P.Vel,N);if(Vn<0.f)P.Vel=(P.Vel-N*Vn)*P.SurfaceFriction-N*Vn*P.Restitution;
				++P.Bounces;P.Spin*=.45f;
				if(N.Z>.55f && (P.Vel.Size()<.8f || P.Bounces>=3)){P.Vel=FVector::ZeroVector;P.Gravity=0.f;P.Spin=0.f;P.bWorldCollision=false;}
			}
			P.CollisionFrom=P.Pos;
		}
		if (P.Look == ERobotFxLook::Smoke)
		{
			const float T = P.Age * 0.75f + P.SmokePhase;
			const FVector Flow(0.12f + 0.18f * FMath::Sin(T + P.Pos.Y * 0.002f), 0.04f + 0.16f * FMath::Cos(T * 0.8f + P.Pos.X * 0.002f), 0.07f * FMath::Sin(T * 1.2f));
			P.Pos += Flow * Dt * CM;
			P.Comp->SetCustomPrimitiveDataFloat(5, P.Age);
		}
		if(P.Look==ERobotFxLook::Flame)
		{
			// Lifted curls bend sideways; age drives both the flow and the flipbook,
			// so slow motion and pause never leave a wall-clock flame animating.
			const float Phase=P.SmokePhase+P.Age*9.f;
			if(!RootBound)P.Pos+=FVector(FMath::Sin(Phase)*.11f,FMath::Cos(Phase*.79f)*.09f,0.f)*Dt*CM;
			P.Comp->SetCustomPrimitiveDataFloat(5,P.Age);
		}
		const float FloorZ = P.bFloor && bTerrain ? FRobotGround::Z(P.Pos.X, P.Pos.Y) + 2.f : 2.f;
		if (P.bFloor && P.Pos.Z < FloorZ && P.Vel.Z < 0.f)
		{
			P.Pos.Z = FloorZ;
			P.Vel.Z = -P.Vel.Z * 0.35f;
			P.Vel.X *= 0.6f; P.Vel.Y *= 0.6f;
		}
		const float K = P.Age / P.Life;
		const float Ease = 1.f - (1.f - K) * (1.f - K);
		FVector Size = FMath::Lerp(P.Size0, P.Size1, Ease);
		if (P.Spin != 0.f) P.Rot = P.Rot * FQuat(FVector::UpVector, P.Spin * Dt);
		if (P.Look == ERobotFxLook::Smoke)
		{
			P.Rot = FRotationMatrix::MakeFromZX(Eye - P.Pos, View.RotateVector(FVector::RightVector)).ToQuat() * FQuat(FVector::UpVector, P.SmokeRoll + P.Spin * P.Age);
			Size.X *= 1.f + 0.05f * FMath::Sin(P.Age * 0.8f + P.SmokePhase);
			Size.Y *= 1.f + 0.06f * FMath::Sin(P.Age * 0.65f + P.SmokePhase + 2.f);
		}
		if(P.Look==ERobotFxLook::Flame)
		{
			P.Rot=FlameFacing(P.FlameAxis+FVector(.1f*FMath::Sin(P.Age*7.f+P.SmokePhase),.06f,0.f),Eye-P.Pos,View);
			Size.X*=1.f+.12f*FMath::Sin(P.Age*11.f+P.SmokePhase);
			P.Comp->SetCustomPrimitiveDataVector4(8,FVector4(P.bSurfaceFlame?RobotBurnFlow::Bend(P.FlameFlow,Size.Y,P.Age,P.SmokePhase,P.FlameNormal):FVector::ZeroVector,0));
		}
		if (P.Stretch > 0.f)
		{
			const float Sp = P.Vel.Size();
			if (Sp > 0.1f) { P.Rot = P.Vel.ToOrientationQuat(); Size.X += Sp * P.Stretch; }
			// Hot fragments otherwise become subpixel while tracers remain visible.
			// Only their rendered cross-section/short streak changes: trajectories,
			// gravity, cooling, counts and occlusion keep the original simulation.
			if (P.Look == ERobotFxLook::Glow && MetresPerPixelAtOneMetre > 0.f)
			{
				const float PixelM = FVector::Dist(Eye, P.Pos) / CM * MetresPerPixelAtOneMetre;
				const float Cooling = FMath::Lerp(1.f, .7f, Ease);
				const float WidthM = FMath::Min(.2f, PixelM * 2.2f) * Cooling;
				Size.Y = FMath::Max(Size.Y, WidthM); Size.Z = FMath::Max(Size.Z, WidthM);
				Size.X = FMath::Max(Size.X, FMath::Min(.8f, PixelM * 4.f) * Cooling);
			}
		}
		float A = K <= P.Hold ? P.Alpha0 : FMath::Lerp(P.Alpha0, P.Alpha1, (K - P.Hold) / FMath::Max(1e-3f, 1.f - P.Hold));
		if (P.FadeIn > 0.f && K < P.FadeIn) A *= K / P.FadeIn;
		const FLinearColor C = FMath::Lerp(P.Color0, P.Color1, K);
		P.Comp->SetWorldLocationAndRotation(P.Pos, P.Rot);
		P.Comp->SetWorldScale3D(Size.ComponentMax(FVector(0.001f)));
		P.Comp->SetCustomPrimitiveDataVector4(0, FVector4(C.R, C.G, C.B, A));
	}
	for (FRobotFlashLight& L : Lights)
	{
		if (L.Life <= 0.f) continue;
		L.Age += Dt;
		const float K = FMath::Clamp(L.Age / L.Life, 0.f, 1.f);
		L.Light->SetIntensity(L.Peak * (1.f - K) * (1.f - K));
		if (K >= 1.f) { L.Life = 0.f; L.Light->SetVisibility(false); }
	}
}

// ------------------------------------------------------------------ recipes

bool FRobotFx::GroundUnder(const UObject* W, const FVector& Pos, float MaxDownCm, FVector& Out)
{
	UWorld* World = W ? W->GetWorld() : nullptr;
	if (!World) return false;
	FHitResult Hit;
	FCollisionObjectQueryParams Obj(ECC_WorldStatic);
	if (!World->LineTraceSingleByObjectType(Hit, Pos + FVector(0, 0, 20.f), Pos - FVector(0, 0, MaxDownCm), Obj)) return false;
	if (Hit.ImpactNormal.Z < 0.7f) return false;
	Out = Hit.ImpactPoint;
	return true;
}

void FRobotFx::Muzzle(const UObject* W, const FVector& Pos, const FVector& Direction, const FLinearColor& Color, float Scale, bool bEnergy)
{
	FRobotNetFxScope NetRec(W, [&]{ FRobotNetEvent E(ERobotNetEv::Muzzle); E.SetA(Pos).SetN(Direction).SetCol(Color).SetF(0, Scale).SetFlag(FRobotNetEvent::FB1, bEnergy); return E; });
	FRobotGunFeel::Shot(W, Pos, Direction, nullptr, Scale, bEnergy); // the gun slides back; blast, smoke and shimmer sized to its round
	ARobotFxHost* H = ARobotFxHost::Get(W); if (!H) return;
	const float S = FMath::Clamp(Scale, .65f, 1.5f);
	const FVector Axis = Direction.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	// The muzzle is a tiny, short gas/lens pulse. Impact sparks belong at the hit,
	// never a long-lived radial shower around the shooter's own armour.
	for (int32 I = 0; I < (bEnergy ? 1 : 3); ++I)
	{
		const FVector D = I == 0 ? Axis : RandDir(Axis, .18f);
		FRobotParticle P; P.Shape = ERobotFxShape::Sphere;
		P.Pos = Pos + D * (I == 0 ? 9.f : 15.f) * S;
		P.Rot = D.ToOrientationQuat(); P.Vel = D * 2.f;
		P.Size0 = FVector(I == 0 ? .24f : .14f, .055f, .055f) * S;
		P.Size1 = P.Size0 * .3f;
		P.Color0 = Hot(Color, .15f, bEnergy ? 2.5f : 3.5f);
		P.Color1 = Color * .5f; P.Alpha0 = .75f;
		P.Life = bEnergy ? .035f : R(.022f, .035f);
		H->Spawn(P);
	}
	H->Flash(Pos + Axis * 12.f, Color, .3f * S, 2.5f, .035f);
}

void FRobotFx::Sparks(const UObject* W, const FVector& Pos, const FLinearColor& Color, float Scale, const FVector& Normal)
{
	FRobotNetFxScope NetRec(W, [&]{ FRobotNetEvent E(ERobotNetEv::Sparks); E.SetA(Pos).SetCol(Color).SetF(0, Scale); if (!Normal.IsNearlyZero()) E.SetN(Normal); return E; });
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H) return;
	const float S = FMath::Max(0.2f, Scale), Sq = FMath::Sqrt(S);
	FRobotParticle Core;
	Core.Pos = Pos;
	Core.Size0 = FVector((Normal.IsNearlyZero() ? 0.24f : 0.09f) * S);
	if(!Normal.IsNearlyZero())Core.Size0=FVector(ContactGlintSize(W,Pos,Core.Size0.X));
	Core.Size1 = FVector(0.06f * S);
	Core.Color0 = Hot(Color, 0.6f, 10.f);
	Core.Color1 = Hot(Color, 0.f, 4.f);
	Core.Life = Normal.IsNearlyZero() ? 0.09f : 0.045f;
	H->Spawn(Core);
	const int32 N = FMath::Clamp(FMath::RoundToInt(4.f + 5.f * S), 4, 18);
	const FVector Bias = Normal.IsNearlyZero() ? FVector(0, 0, 0.5f) : Normal;
	for (int32 i = 0; i < N; ++i)
	{
		FRobotParticle P;
		P.Shape = ERobotFxShape::Cube;
		P.Pos = Pos;
		P.Vel = RandDir(Bias, 1.1f) * R(5.f, 14.f) * Sq;
		P.Gravity = 9.8f;
		P.Drag = 1.2f;
		P.Size0 = FVector(0.06f, 0.022f, 0.022f) * Sq;
		P.Size1 = FVector(0.02f, 0.012f, 0.012f) * Sq;
		P.Stretch = 0.016f;
		P.Color0 = Hot(Color, 0.4f, 9.f);
		P.Color1 = Hot(Color, 0.f, 3.f);
		P.Life = R(0.18f, 0.45f);
		P.bFloor = true;
		H->Spawn(P);
	}
	if (S > 1.1f) Smoke(W, Pos, 0.45f * S, 0.9f, 0.2f, FVector(0, 0, 1.f) + Bias.GetSafeNormal() * 0.5f);
	if (!Normal.IsNearlyZero())
		for (int32 I = 0; I < FMath::Clamp(int32(S * 3), 2, 7); ++I)
		{
			FRobotParticle Chip;
			Chip.Look = ERobotFxLook::Metal; Chip.Shape = ERobotFxShape::Cube;
			Chip.Pos = Pos + Bias * 2.f;
			Chip.Vel = RandDir(Bias, 0.8f) * R(2.f, 7.f) * Sq;
			Chip.Gravity = 9.8f; Chip.Drag = 0.1f; Chip.bFloor = true;
			Chip.Size0 = FVector(R(0.025f, 0.07f), R(0.02f, 0.06f), 0.012f) * Sq;
			Chip.Size1 = Chip.Size0 * 0.15f;
			Chip.Rot = FRotator(R(0, 360), R(0, 360), R(0, 360)).Quaternion();
			Chip.Spin = R(-15.f, 15.f); Chip.Life = R(0.65f, 1.1f);
			H->Spawn(Chip);
		}
}

void FRobotFx::ImpactDebris(const UObject* W, const FVector& Pos, const FVector& Direction, const FVector& Normal, float Damage, bool bPenetrated, bool bRicochet, ERobotBlastSurface Surface)
{
	FRobotNetFxScope NetRec(W, [&]{ FRobotNetEvent E(ERobotNetEv::ImpactDebris); E.SetA(Pos).SetB(Direction * 1000.f).SetN(Normal).SetF(0, Damage).SetU2(uint8(Surface)).SetFlag(FRobotNetEvent::FB1, bPenetrated).SetFlag(FRobotNetEvent::FB2, bRicochet); return E; });
	if (Surface == ERobotBlastSurface::Air || Damage <= 0.f) return;
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H) return;
	const FImpactFrame F(Direction, Normal, false);
	const bool bMetal = Surface == ERobotBlastSurface::Metal;
	// Damage is a game energy proxy, not a claim about joules or calibre. Even an
	// armour-piercing hit remains a small spray, distinct from an HE detonation.
	const float E = FMath::Sqrt(FMath::Clamp(Damage / 30.f, 0.12f, 3.f));
	const FVector Origin = Pos + F.N * 1.5f;
	if(bMetal)
	{
		// Normal incidence throws hot surface fragments back out. A glancing hit
		// preserves tangential momentum; a confirmed ricochet follows reflection.
		const FVector Axis=bRicochet?F.Reflected.GetSafeNormal():(F.Forward*(F.Graze*1.5f)+F.N*(1.f-.92f*F.Graze)).GetSafeNormal();
		const float Cone=bRicochet?.17f:FMath::Lerp(.85f,.18f,F.Graze);
		FRobotParticle Flash;Flash.Pos=Origin;Flash.Size0=FVector(ContactGlintSize(W,Origin,.055f*E));Flash.Size1=Flash.Size0*.25f;Flash.Color0=Hot(FLinearColor(1.f,.4f,.04f),.04f,5.f);Flash.Color1=FLinearColor(.8f,.12f,.01f);Flash.Life=.065f;H->Spawn(Flash);
		for(int32 I=0;I<FMath::Clamp(FMath::RoundToInt(5.f+7.f*E),6,17);++I)
		{
			FRobotParticle Spark;Spark.Shape=ERobotFxShape::Cube;Spark.Pos=Origin;
			const FVector Spray=F.Outside(FMath::VRandCone(Axis,Cone));
			Spark.Vel=Spray*R(10.f,32.f)*E;Spark.Gravity=9.8f;Spark.Drag=R(1.4f,2.5f);Spark.bFloor=true;
			Spark.Size0=FVector(.025f,.006f,.006f);Spark.Size1=FVector(.008f,.002f,.002f);Spark.Stretch=.012f;
			Spark.Color0=Hot(FLinearColor(1.f,.32f,.04f),.04f,5.f);Spark.Color1=FLinearColor(.8f,.12f,.01f);Spark.Hold=.18f;Spark.Life=R(.22f,.5f);
			H->Spawn(Spark);
		}
	}
	const int32 NC = FMath::Clamp(FMath::RoundToInt(4.f + 4.f * E + (bPenetrated ? 2.f : 0.f)), 5, 13);
	for (int32 I = 0; I < NC; ++I)
	{
		FRobotParticle P;
		P.Look = bMetal ? ERobotFxLook::Metal : ERobotFxLook::Rubble;
		P.Shape = ERobotFxShape::Shard;
		P.Pos = Origin + (F.Forward * R(-1.5f, 1.5f) + F.Side * R(-1.5f, 1.5f)) * E;
		const FVector Bias = bRicochet ? F.Reflected : (bPenetrated && (I % 3) == 0 ? F.N : F.Out);
		const FVector D = F.Outside(RandDir(Bias, bRicochet ? 0.28f : 0.95f));
		P.Vel = D * R(3.f, bRicochet ? 18.f : 12.f) * E;
		P.Gravity = 9.8f;
		P.Drag = R(0.8f, 2.f); // fines lose speed much faster than a whole detached part
		P.bWorldCollision=I<3;P.bFloor=!P.bWorldCollision;
		P.Rot = FQuat(FMath::VRand(), R(-PI, PI));
		P.Spin = R(-28.f, 28.f);
		const float Sz = R(0.008f, bMetal ? 0.029f : 0.04f) * FMath::Clamp(E, 0.7f, 1.5f);
		P.Size0 = FVector(Sz * R(0.8f, 1.8f), Sz * R(0.4f, 1.f), Sz * (bMetal ? R(0.08f, 0.25f) : R(0.3f, 0.7f)));
		P.Size1 = P.Size0 * 0.45f;
		P.Life = R(0.4f, 0.85f);
		H->Spawn(P);
	}
	const int32 ND = bMetal ? (Damage > 45.f ? 3 : 2) : FMath::Clamp(FMath::RoundToInt(2.f + E * 1.5f), 3, 5);
	for (int32 I = 0; I < ND; ++I)
	{
		FRobotParticle D;
		D.Look = ERobotFxLook::Smoke;
		const FVector Spray = F.Outside(RandDir(bRicochet ? F.Reflected : F.Out, 0.85f));
		D.Pos = Origin + Spray * R(1.f, 7.f) * E + F.N * (bMetal ? R(5.f, 10.f) : 0.f);
		D.Vel = Spray * R(1.4f, 4.2f) * E + F.N * 0.25f;
		D.Drag = R(3.f, 5.5f);
		D.Gravity = bMetal ? 0.12f : 0.4f; // cold paint/oxide/concrete dust settles; it is not a flame puff
		const float Sc = E * R(0.8f, 1.2f) * (bMetal ? 0.9f : 1.f);
		D.Size0 = FVector(0.11f, 0.09f, 0.09f) * Sc;
		D.Size1 = FVector(R(0.38f, 0.62f), R(0.3f, 0.5f), R(0.28f, 0.48f)) * Sc;
		const float Grey = bMetal ? R(0.48f, 0.65f) : R(0.25f, 0.38f);
		D.Color0 = D.Color1 = bMetal ? FLinearColor(Grey * 0.92f, Grey * 0.96f, Grey) : FLinearColor(Grey, Grey * 0.96f, Grey * 0.87f);
		D.Alpha0 = bMetal ? R(0.36f, 0.5f) : R(0.38f, 0.55f);
		D.FadeIn = 0.025f;
		D.Hold = 0.14f;
		D.Life = bMetal ? R(0.6f, 0.9f) : R(0.35f, 1.05f);
		H->Spawn(D);
	}
	// This is visual particulate only. Combat seeds its bounded optical aerosol
	// field separately, so a cosmetic chip burst cannot multiply laser absorption.
}

void FRobotFx::Beam(const UObject* W, const FVector& A, const FVector& B, const FLinearColor& Color, float WidthM, float Life, float Intensity, bool bEndpointLight)
{
	FRobotNetFxScope NetRec(W, [&]{ FRobotNetEvent E(ERobotNetEv::Beam); E.SetA(A).SetB(B).SetCol(Color).SetF(0, WidthM).SetF(1, Life).SetF(2, Intensity).SetFlag(FRobotNetEvent::FB1, bEndpointLight); return E; });
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H) return;
	const FVector D = B - A;
	const float Len = D.Size();
	if (Len < 1.f) return;
	const FQuat Rot = FRotationMatrix::MakeFromZ(D / Len).ToQuat();
	const float L = Len / CM;
	FRobotParticle Core;
	Core.Shape = ERobotFxShape::Cylinder;
	Core.Pos = (A + B) * 0.5f;
	Core.Rot = Rot;
	Core.Size0 = FVector(WidthM * 0.4f, WidthM * 0.4f, L);
	Core.Size1 = FVector(WidthM * 0.05f, WidthM * 0.05f, L);
	Core.Color0 = Hot(Color, 0.4f, 6.f) * Intensity;
	Core.Color1 = Hot(Color, 0.1f, 2.f) * Intensity;
	Core.Life = Life * 0.8f;
	H->Spawn(Core);
	FRobotParticle Halo = Core;
	Halo.Size0 = FVector(WidthM * 1.6f, WidthM * 1.6f, L);
	Halo.Size1 = FVector(WidthM * 0.6f, WidthM * 0.6f, L);
	Halo.Color0 = Hot(Color, 0.05f, 1.2f) * Intensity;
	Halo.Color1 = Hot(Color, 0.f, .4f) * Intensity;
	Halo.Alpha0 = 0.55f;
	Halo.Life = Life;
	H->Spawn(Halo);
	if (bEndpointLight) H->Flash(B, Color, (1.2f + WidthM * 6.f) * Intensity, 6.f, Life * 0.8f);
}

void FRobotFx::Blast(const UObject* W, const FVector& Pos, float RadiusM, const FLinearColor& Color)
{
	FRobotNetFxScope NetRec(W, [&]{ FRobotNetEvent E(ERobotNetEv::Blast); E.SetA(Pos).SetF(0, RadiusM).SetCol(Color); return E; });
	BlastAt(W, Pos, RadiusM, Color, nullptr);
}

void FRobotFx::BlastAt(const UObject* W, const FVector& Pos, float RadiusM, const FLinearColor& Color, const FRobotBlastHit* InHit, float BurnK)
{
	FRobotNetFxScope NetRec(W, [&]{
		FRobotNetEvent E(ERobotNetEv::BlastAt); E.SetA(Pos).SetF(0, RadiusM).SetCol(Color).SetF(1, BurnK);
		if (InHit) { E.SetFlag(FRobotNetEvent::FB1, true).SetN(InHit->Normal).SetB(InHit->Dir * 1000.f).SetU2(uint8(InHit->Surface)).SetFlag(FRobotNetEvent::FB2, InHit->bHasPoint); }
		return E; });
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H) return;
	const float Rr = FMath::Clamp(RadiusM, 0.4f, 8.f); // cosmetic budget/extent; combat retains its full damage radius
	const float CloudRadius = FMath::Max(0.4f, RadiusM); // preserve the existing optical transport footprint
	const float RootR = FMath::Sqrt(Rr);
	const bool bIncendiary = BurnK > 1.7f;

	// ---- impact frame ----
	FRobotBlastHit Hit;
	FVector NearbyGround;
	const bool bGroundNearby = (!InHit || InHit->Surface == ERobotBlastSurface::Air)
		&& GroundUnder(W, Pos, 40.f + Rr * CM, NearbyGround);
	if (InHit) Hit = *InHit;
	else if (bGroundNearby && FVector::Dist(Pos, NearbyGround) < 35.f)
	{
		Hit.Surface = ERobotBlastSurface::Ground; Hit.Normal = FVector::UpVector; Hit.Dir = FVector(0, 0, -1.f);
		Hit.Point = NearbyGround; Hit.bHasPoint = true;
	}
	const bool bAir = Hit.Surface == ERobotBlastSurface::Air;
	const FImpactFrame Frame(Hit.Dir, Hit.Normal, bAir);
	const FVector N = Frame.N, Dir = Frame.Dir, Tf = Frame.Forward, T2 = Frame.Side, Refl = Frame.Reflected, Out = Frame.Out;
	const float Graze = Frame.Graze;
	const FVector Face = Hit.bHasPoint ? Hit.Point : Pos - N * 8.f;
	auto Hemi = [&](const FVector& V) { return Frame.Outside(V); };
	auto Along = [](const FVector& X, const FVector& Up) { return FRotationMatrix::MakeFromXZ(X, FMath::Abs(FVector::DotProduct(X, Up)) > 0.98f ? FVector::RightVector : Up).ToQuat(); };
	const FQuat SurfaceRot = FRotationMatrix::MakeFromZX(N, Tf).ToQuat(); // flat planes lying on the hit surface
	const FVector Pos0 = bAir ? Pos : Face + N * 8.f;
	// An airborne blast remains at its actual centre. A nearby floor can throw a
	// secondary dust skirt without teleporting the entire explosion to the floor.
	const bool bFloorDust = bAir && bGroundNearby && FVector::Dist(Pos, NearbyGround) < Rr * CM;

	if (auto* Air = URobotAtmosphereSubsystem::Get(W)) Air->AddCloud(ERobotAerosol::Dust, bAir ? Pos0 : Pos0 + Out * CloudRadius * 30.f, CloudRadius * 1.2f, 0.8f, 5.f, (bAir ? FVector::ZeroVector : Out * 0.2f) + FVector(0.1f, 0.f, 0.15f));

	// HE pressure/flash expands radially. Surface material, not all blast energy,
	// follows the incoming round's reflection. Only the obstructed side is clipped.
	{
		FRobotParticle Core;
		Core.Pos = Pos0;
		Core.Rot = SurfaceRot * FQuat(FVector::UpVector, R(-PI, PI));
		Core.Size0 = FVector(0.18f, 0.16f, 0.14f) * Rr;
		Core.Size1 = FVector(0.45f, 0.42f, bAir ? 0.4f : 0.3f) * Rr;
		Core.Color0 = Hot(FLinearColor(1.f, 0.85f, 0.55f), 0.6f, 16.f);
		Core.Color1 = Hot(Color, 0.f, 6.f);
		Core.Life = R(0.025f, 0.045f);
		H->Spawn(Core);
	}

	// Brief irregular detonation gas. Most lobes occupy the free hemisphere; a
	// minority lean down the reflected flight path. Incendiaries retain longer fire.
	const int32 NL = FMath::Clamp(FMath::RoundToInt(5.f + 2.f * Rr), 5, 12);
	for (int32 i = 0; i < NL; ++i)
	{
		const FVector D = bAir ? FMath::VRand() : ((i % 3) == 0 ? Frame.Fan(1.f) : Hemi(FMath::VRand()));
		const float Sc = R(0.45f, 1.15f);
		FRobotParticle F;
		F.Look = ERobotFxLook::Smoke; // density-textured hot gas, never a solid glowing sphere silhouette
		F.Pos = Pos0 + D * Rr * R(0.06f, 0.35f) * CM;
		F.Vel = D * RootR * R(3.f, 7.f);
		F.Drag = R(3.f, 5.f);
		F.Gravity = -R(0.4f, 1.f);
		F.BuoyancyDelay = 0.18f;
		F.Rot = Along(D, N) * FQuat(FVector::ForwardVector, R(0.f, 2.f * PI));
		F.Size0 = FVector(0.25f, 0.2f, 0.17f) * Rr * Sc;
		F.Size1 = FVector(R(0.8f, 1.4f), R(0.55f, 1.f), R(0.4f, 0.85f)) * Rr * Sc;
		const float Heat = R(0.f, 1.f);
		F.Color0 = FMath::Lerp(Color, FLinearColor(1.f, 0.75f, 0.36f), Heat * 0.5f) * R(2.2f, 4.f);
		F.Color1 = bIncendiary ? FLinearColor(0.5f, 0.16f, 0.05f) : FLinearColor(0.24f, 0.21f, 0.18f);
		F.Alpha0 = R(0.55f, 0.78f);
		F.FadeIn = R(0.01f, 0.12f); // irregular hot density curls cool into the surrounding dust
		F.Hold = 0.08f;
		F.Life = bIncendiary ? R(0.35f, 0.65f) : R(0.2f, 0.38f);
		H->Spawn(F);
	}
	// on a surface the blast also spreads along it: a flat burning skirt, wider ahead of a shallow hit
	if (!bAir && bIncendiary)
	{
		const int32 NK = FMath::Clamp(FMath::RoundToInt(3.f + 1.5f * Rr), 3, 8);
		for (int32 i = 0; i < NK; ++i)
		{
			const float A = R(0.f, 2.f * PI);
			FVector D = Tf * FMath::Cos(A) + T2 * FMath::Sin(A);
			D = (D + Tf * Graze * 1.4f).GetSafeNormal(); // shallow hits throw the skirt forward
			FRobotParticle F;
			F.Look = ERobotFxLook::Smoke;
			F.Pos = Pos0 + D * Rr * 20.f;
			F.Vel = (D + N * 0.15f) * Rr * R(2.f, 4.5f);
			F.Drag = 3.f;
			F.Rot = FRotationMatrix::MakeFromXZ(D, N).ToQuat();
			F.Size0 = FVector(0.5f, 0.4f, 0.2f) * Rr;
			F.Size1 = FVector(R(1.6f, 2.4f), R(0.8f, 1.3f), R(0.35f, 0.6f)) * Rr;
			F.Color0 = FMath::Lerp(Color, FLinearColor(1.f, 0.7f, 0.3f), 0.4f) * 3.f;
			F.Color1 = FLinearColor(0.35f, 0.14f, 0.06f);
			F.Alpha0 = R(0.5f, 0.7f);
			F.FadeIn = R(0.f, 0.15f);
			F.Life = R(0.22f, 0.4f);
			H->Spawn(F);
		}
	}

	// Smoke inherits the expansion first. Buoyancy starts only once that impulse
	// has decayed: wall hits initially expand away from the wall, not straight up.
	const bool bMetal = Hit.Surface == ERobotBlastSurface::Metal;
	const int32 NS = FMath::Clamp(FMath::RoundToInt(4.f + 2.2f * Rr), 4, 12);
	for (int32 i = 0; i < NS; ++i)
	{
		FRobotParticle S;
		S.Look = ERobotFxLook::Smoke;
		const FVector D = bAir ? FMath::VRand() : ((i % 2) == 0 ? Frame.Fan(1.2f) : Hemi(FMath::VRand()));
		S.Pos = Pos0 + D * Rr * R(0.1f, 0.55f) * CM;
		S.Vel = D * R(1.8f, 4.5f) * RootR;
		S.Drag = R(1.8f, 3.2f);
		S.Gravity = -R(0.45f, 0.9f);
		S.BuoyancyDelay = R(0.22f, 0.42f);
		S.Rot = FQuat(FMath::VRand(), R(0.f, 2.f * PI));
		const float Sc = R(0.6f, 1.3f);
		S.Size0 = FVector(R(0.25f, 0.5f), R(0.25f, 0.5f), R(0.2f, 0.45f)) * Rr * Sc;
		S.Size1 = FVector(R(1.3f, 2.3f), R(1.15f, 2.f), R(1.f, 1.8f)) * Rr * Sc;
		const float G = bMetal && bIncendiary ? R(0.035f, 0.08f) : R(0.12f, 0.24f);
		S.Color0 = FLinearColor(G * 1.4f, G * 1.1f, G * 0.9f);
		S.Color1 = FLinearColor(G, G, G * 1.05f);
		S.Alpha0 = R(0.38f, 0.62f);
		S.FadeIn = R(0.06f, 0.14f);
		S.Hold = R(0.12f, 0.25f);
		S.Life = bIncendiary ? R(2.f, 3.4f) : R(1.4f, 2.5f);
		H->Spawn(S);
	}
	if (Hit.Surface == ERobotBlastSurface::Ground || Hit.Surface == ERobotBlastSurface::Wall || bFloorDust)
	{
		const bool bGround = Hit.Surface == ERobotBlastSurface::Ground || bFloorDust;
		const FImpactFrame DustFrame(Dir, bFloorDust ? FVector::UpVector : N, false);
		const FVector DustBase = bFloorDust ? NearbyGround + FVector(0, 0, 8.f) : Pos0;
		const float DustEnergy = bFloorDust ? FMath::Clamp(1.f - FVector::Dist(Pos, NearbyGround) / (Rr * CM), 0.15f, 0.8f) : 1.f;
		const int32 ND = FMath::Clamp(FMath::RoundToInt(5.f + 2.5f * Rr), 5, 14);
		for (int32 i = 0; i < ND; ++i)
		{
			const FVector D = DustFrame.SurfaceFan();
			FRobotParticle S;
			S.Look = ERobotFxLook::Smoke;
			S.Pos = DustBase + D * Rr * R(4.f, 24.f) + DustFrame.N * R(3.f, 14.f);
			S.Vel = (D * R(3.f, 8.f) + DustFrame.N * R(0.3f, 1.5f)) * RootR * DustEnergy;
			S.Drag = R(1.6f, 2.4f);
			S.Gravity = bGround ? 0.1f : 0.65f; // cold mineral dust settles instead of rising as fire
			S.Rot = FRotationMatrix::MakeFromXZ(D, DustFrame.N).ToQuat();
			const float Sc = R(0.6f, 1.15f) * Rr;
			S.Size0 = FVector(0.2f, 0.18f, 0.12f) * Sc;
			S.Size1 = FVector(R(1.2f, 2.2f), R(0.8f, 1.7f), R(0.45f, 0.9f)) * Sc;
			const float G = R(0.16f, 0.26f);
			S.Color0 = bGround ? FLinearColor(G * 1.15f, G * 1.f, G * 0.8f) : FLinearColor(G, G, G * 0.98f); // brown earth / grey concrete
			S.Color1 = S.Color0 * 0.9f;
			S.Alpha0 = R(0.35f, 0.6f) * FMath::Sqrt(DustEnergy);
			S.FadeIn = R(0.02f, 0.08f);
			S.Hold = 0.18f;
			S.Life = R(1.8f, 3.2f);
			H->Spawn(S);
		}
	}

	// Ejecta is directional even though HE pressure is radial. Coarse fragments
	// tumble ballistically; most armour fragments remain cold, opaque steel.
	const int32 NE = FMath::Clamp(FMath::RoundToInt(8.f + 4.f * Rr), 8, 24);
	for (int32 i = 0; i < NE; ++i)
	{
		FRobotParticle P;
		P.Shape = ERobotFxShape::Cube;
		P.Pos = Pos0;
		P.Gravity = 9.8f;
		P.bFloor = true;
		P.Rot = FQuat(FMath::VRand(), R(0.f, 2.f * PI));
		P.Spin = R(-12.f, 12.f);
		if (Hit.Surface == ERobotBlastSurface::Ground || Hit.Surface == ERobotBlastSurface::Wall)
		{
			const bool bGround = Hit.Surface == ERobotBlastSurface::Ground;
			P.Look = ERobotFxLook::Rubble;
			const FVector D = (i % 3) == 0 ? Frame.Fan(0.6f) : Hemi(Frame.SurfaceFan() + N * R(0.2f, 0.85f));
			P.Vel = D * R(5.f, 18.f) * RootR;
			P.Drag = R(0.3f, 0.7f);
			const float Sz = R(0.025f, 0.1f) * RootR;
			P.Size0 = P.Size1 = FVector(Sz, Sz * R(0.5f, 1.f), Sz * R(0.4f, 0.9f));
			const float G = R(0.08f, 0.2f);
			P.Color0 = P.Color1 = bGround ? FLinearColor(G * 1.2f, G * 0.95f, G * 0.7f) : FLinearColor(G * 1.6f, G * 1.6f, G * 1.55f);
			P.Alpha0 = P.Alpha1 = 1.f;
			P.Life = R(0.9f, 1.8f);
		}
		else if (bMetal)
		{
			const bool bDrop = (i % (bIncendiary ? 3 : 7)) == 0;
			P.Vel = Frame.Fan(0.9f) * R(7.f, 22.f) * RootR;
			P.Drag = R(0.4f, 1.f);
			if (bDrop) // a few short hot fragments, not a shower of equally bright molten balls
			{
				P.Size0 = FVector(0.025f, 0.012f, 0.012f); P.Size1 = FVector(0.012f, 0.005f, 0.005f);
				P.Stretch = 0.006f;
				P.Color0 = Hot(FLinearColor(1.f, 0.7f, 0.3f), 0.4f, 9.f);
				P.Color1 = FLinearColor(1.f, 0.25f, 0.05f) * 2.f;
				P.Life = R(0.18f, 0.45f);
			}
			else // torn armour shards
			{
				P.Look = ERobotFxLook::Metal;
				const float Sz = R(0.025f, 0.12f) * FMath::Clamp(RootR, 0.8f, 1.8f);
				P.Size0 = P.Size1 = FVector(Sz, Sz * R(0.3f, 0.8f), R(0.004f, 0.012f));
				const float G = R(0.18f, 0.32f);
				P.Color0 = P.Color1 = FLinearColor(G, G * 1.02f, G * 1.05f);
				P.Alpha0 = P.Alpha1 = 1.f;
				P.Life = R(1.f, 2.f);
			}
		}
		else // air burst: casing fragments radiate in all directions
		{
			P.Look = ERobotFxLook::Metal;
			P.Vel = FMath::VRand() * R(10.f, 25.f) * RootR;
			P.Drag = R(0.4f, 0.9f);
			const float Sz = R(0.025f, 0.075f) * RootR;
			P.Size0 = P.Size1 = FVector(Sz, Sz * R(0.3f, 0.9f), Sz * R(0.1f, 0.4f));
			P.Life = R(0.6f, 1.4f);
		}
		H->Spawn(P);
	}
	// a few hot sparks always, reflected off the surface
	for (int32 i = 0; i < FMath::Clamp(4 + int32(Rr * 1.5f), 4, 14); ++i)
	{
		FRobotParticle P;
		P.Shape = ERobotFxShape::Cube;
		P.Pos = Pos0;
		P.Vel = (bAir ? FMath::VRand() : Hemi(RandDir(Refl * 0.4f + Out, 0.9f))) * R(10.f, 26.f);
		P.Gravity = 9.8f;
		P.Drag = 0.9f;
		P.Size0 = FVector(0.04f, 0.014f, 0.014f);
		P.Size1 = FVector(0.012f, 0.006f, 0.006f);
		P.Stretch = 0.007f;
		P.Color0 = Hot(FLinearColor(1.f, 0.65f, 0.25f), 0.35f, 8.f);
		P.Color1 = FLinearColor(1.f, 0.25f, 0.05f) * 2.f;
		P.Life = R(0.15f, 0.42f);
		P.bFloor = true;
		H->Spawn(P);
	}
	for (int32 i = 0; i < (bIncendiary ? 6 : 2); ++i) // persistent embers belong mainly to incendiaries
	{
		FRobotParticle E;
		E.Pos = Pos0 + Hemi(FMath::VRand()) * Rr * 0.5f * CM;
		E.Vel = Frame.Fan(1.3f) * R(1.f, 3.f);
		E.Gravity = 1.5f;
		E.Drag = 0.6f;
		E.Size0 = FVector(0.035f);
		E.Size1 = FVector(0.012f);
		E.Color0 = FLinearColor(1.f, 0.55f, 0.15f) * 6.f;
		E.Color1 = FLinearColor(1.f, 0.2f, 0.03f) * 2.f;
		E.Life = bIncendiary ? R(0.8f, 1.5f) : R(0.25f, 0.5f);
		H->Spawn(E);
	}
	if (!bAir) ImpactDebris(W, Face, Dir, N, FMath::Clamp(Rr * 15.f, 8.f, 60.f), false, false, Hit.Surface);
	H->Flash(Pos0, FMath::Lerp(Color, FLinearColor(1.f, 0.7f, 0.4f), 0.5f), 6.f + 2.5f * Rr, 5.f * Rr + 8.f, bIncendiary ? 0.28f : 0.13f);

	// HE has no luminous planar pressure ring. The broken dust skirt above makes
	// the expanding ground front visible. Persistent marks retain the scar system.
	if (Hit.Surface == ERobotBlastSurface::Ground || Hit.Surface == ERobotBlastSurface::Wall || bFloorDust)
	{
		const FVector OnFace = bFloorDust ? NearbyGround : Face;
		const FVector MarkN = bFloorDust ? FVector::UpVector : N;
		const FQuat MarkRot = bFloorDust ? FRotationMatrix::MakeFromZX(MarkN, Tf).ToQuat() : SurfaceRot;
		// lasting marks: a crater, soot shaped by the flight and impact angle, rubble and fires (ARobotScars);
		// the flat burn particles below are only the fallback when the decal art is missing
		FVector Surf = OnFace, SurfN = MarkN;
		if (UWorld* World = W ? W->GetWorld() : nullptr)
		{
			FHitResult SH;
			const FVector A = OnFace + MarkN * 60.f, B = OnFace - MarkN * 80.f;
			if (World->LineTraceSingleByObjectType(SH, A, B, FCollisionObjectQueryParams(ECC_WorldStatic))) { Surf = SH.ImpactPoint; SurfN = SH.ImpactNormal; }
		}
		if (ARobotScars* Sc = ARobotScars::Get(W))
			if (Sc->AddBlast(Surf, SurfN, Dir, Rr, Hit.Surface == ERobotBlastSurface::Ground || bFloorDust, BurnK)) return;
		const int32 NB = 2 + FMath::RandRange(0, 2);
		for (int32 i = 0; i < NB; ++i)
		{
			FRobotParticle B;
			B.Look = ERobotFxLook::Scorch;
			B.Shape = ERobotFxShape::Plane;
			const float Ang = R(-0.5f, 0.5f);
			B.Rot = MarkRot * FQuat(FVector::UpVector, Ang);
			B.Pos = OnFace + MarkN * R(1.2f, 2.4f) + (Tf * R(-0.2f, 0.6f + Graze) + T2 * R(-0.35f, 0.35f)) * Rr * 50.f;
			const float L = Rr * R(1.6f, 2.6f) * (1.f + 0.7f * Graze), Wd = Rr * R(1.1f, 1.8f);
			B.Size0 = B.Size1 = FVector(L, Wd, 1.f);
			B.Color0 = B.Color1 = FLinearColor(0.02f, 0.018f, 0.016f);
			B.Alpha0 = i == 0 ? 0.85f : R(0.4f, 0.7f);
			B.Alpha1 = 0.f;
			B.Hold = 0.85f;
			B.Life = 30.f;
			H->Spawn(B);
		}
	}
}

void FRobotFx::Flash(const UObject* W, const FVector& Pos, const FLinearColor& Color, float Intensity, float RadiusM)
{
	FRobotNetFxScope NetRec(W, [&]{ FRobotNetEvent E(ERobotNetEv::Flash); E.SetA(Pos).SetCol(Color).SetF(0, Intensity).SetF(1, RadiusM); return E; });
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H) return;
	H->Flash(Pos, Color, Intensity, RadiusM, 0.1f);
	FRobotParticle F;
	F.Pos = Pos;
	F.Size0 = FVector(0.25f + 0.05f * Intensity);
	F.Size1 = FVector(0.5f + 0.08f * Intensity);
	F.Color0 = Hot(Color, 0.5f, 12.f);
	F.Color1 = Hot(Color, 0.f, 4.f);
	F.Life = 0.06f;
	H->Spawn(F);
}

void FRobotFx::Fire(const UObject* W, const FVector& Pos, float Scale)
{
	FRobotNetFxScope NetRec(W, [&]{ FRobotNetEvent E(ERobotNetEv::Fire); E.SetA(Pos).SetF(0, Scale); return E; });
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H) return;
	Scale=FMath::Clamp(Scale,.08f,8.f);
	const int32 Count=H->FineDetail()>.65f?2:1;
	const bool Niagara=RobotNiagaraFire::Ground(W,Pos,Scale);
	for(int32 I=0;!Niagara && I<Count;++I)
	{
		const float Height=R(.65f,1.1f)*Scale;
		const FVector At=Pos+FVector(R(-.13f,.13f)*Scale,R(-.13f,.13f)*Scale,Height*.35f)*CM;
		Flame(W,At,FVector(R(-.2f,.28f),R(-.18f,.18f),R(.45f,.9f)),FVector(R(-.15f,.2f),.04f,1.f),R(.78f,1.1f)*Scale,Height,R(.35f,.62f),R(2.f,2.8f));
	}
	// what rises off it leans with the wind at this spot and is then carried away by it
	const FVector Air = RobotFireAir::WindAt(W, Pos);
	if (FMath::FRand() < .28f) FireSmoke(W, Pos + FVector(0, 0, 95.f * Scale) + Air * (12.f * Scale), 1.f * Scale, R(1.7f, 2.4f), .55f, Air * .5f + FVector(0.f, 0.f, 1.6f), .6f);
	if (FMath::FRand() < .22f)
		Ember(W, Pos + FVector(0, 0, 35.f * Scale), Air * .4f + FVector(R(-.8f,.9f), R(-.7f,.7f), R(1.5f,3.f)), .017f * FMath::Sqrt(Scale), R(.6f,1.2f), 1.8f);
}

void FRobotFx::Flame(const UObject* W,const FVector& Pos,const FVector& Velocity,const FVector& Axis,float WidthM,float LengthM,float Life,float Intensity)
{
	if(RobotNiagaraFire::Burst(W,Pos,Velocity,WidthM,LengthM,Life,Intensity))return;
	if(auto* H=ARobotFxHost::Get(W))
	{
		FRobotParticle P;P.Look=ERobotFxLook::Flame;P.Shape=ERobotFxShape::Plane;P.Pos=Pos;P.Vel=Velocity;P.FlameAxis=Axis;
		P.Size0=FVector(WidthM,LengthM,1.f);P.Size1=FVector(WidthM*.58f,LengthM*1.45f,1.f);
		P.Color0=FLinearColor::White*Intensity;P.Color1=FLinearColor(.58f,.4f,.25f)*Intensity;P.Alpha0=.88f;
		P.Drag=1.2f;P.Gravity=-.45f;P.FadeIn=.035f;P.Hold=.2f;P.Life=Life;H->Spawn(P);
	}
}

void FRobotFx::Smoke(const UObject* W, const FVector& Pos, float SizeM, float Life, float Darkness, const FVector& Vel)
{
	FRobotNetFxScope NetRec(W, [&]{ FRobotNetEvent E(ERobotNetEv::Smoke); E.SetA(Pos).SetF(0, SizeM).SetF(1, Life).SetF(2, Darkness).SetB(Vel * 100.f); return E; });
	if (auto* Air = URobotAtmosphereSubsystem::Get(W)) Air->AddCloud(ERobotAerosol::Smoke, Pos, SizeM * 0.5f, 0.12f, Life, Vel);
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H) return;
	FRobotParticle S;
	S.Look = ERobotFxLook::Smoke;
	S.Pos = Pos;
	S.Vel = Vel + FMath::VRand() * 0.3f;
	S.Drag = 0.6f;
	S.Gravity = -0.4f;
	S.Size0 = FVector(SizeM * 0.4f);
	S.Size1 = FVector(SizeM);
	S.Color0 = FLinearColor(Darkness, Darkness, Darkness * 1.05f);
	S.Color1 = S.Color0;
	S.Alpha0 = 0.55f;
	S.FadeIn = 0.1f;
	S.Life = Life;
	H->Spawn(S);
}

bool FRobotFx::Haze(const UObject* W, const FVector& Pos, float SizeM, float Life, float Strength, const FVector& Vel)
{
	Strength *= CVarHaze.GetValueOnGameThread();
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H || Strength <= 0.01f || !FRobotArt::HazeMaterial()) return false;
	FRobotParticle P;
	P.Look = ERobotFxLook::Haze;
	P.Shape = ERobotFxShape::Sphere;
	P.Pos = Pos;
	P.Vel = Vel;
	P.Drag = 1.2f;
	P.Gravity = -0.6f; // hot air rises
	P.Size0 = FVector(SizeM * 0.5f);
	P.Size1 = FVector(SizeM * 1.3f);
	P.Alpha0 = FMath::Clamp(Strength, 0.f, 1.f);
	P.FadeIn = 0.15f;
	P.Hold = 0.3f;
	P.Life = Life;
	H->Spawn(P);
	return true;
}

void FRobotFx::Aerosol(const UObject* W, const FVector& Pos, float RadiusM, float Density, float Heat, bool bSmoke)
{
	FRobotNetFxScope NetRec(W, [&]{ FRobotNetEvent E(ERobotNetEv::Aerosol); E.SetA(Pos).SetF(0, RadiusM).SetF(1, Density).SetF(2, Heat).SetFlag(FRobotNetEvent::FB1, bSmoke); return E; });
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H) return;
	const FLinearColor Cold = bSmoke ? FLinearColor(0.1f, 0.11f, 0.12f) : FLinearColor(0.3f, 0.24f, 0.16f);
	for (int32 I = 0; I < 2; ++I)
	{
		FRobotParticle P;
		P.Look = ERobotFxLook::Smoke;
		P.Pos = Pos + FMath::VRand() * RadiusM * R(12.f, 48.f);
		const float Extent = RadiusM * R(0.85f, 1.25f);
		P.Size0 = FVector(Extent, Extent * R(0.8f, 1.2f), Extent * (bSmoke ? R(0.8f, 1.2f) : R(0.5f, 0.8f)));
		P.Size1 = P.Size0 * 1.35f;
		P.Vel = FVector(0.06f, 0.02f, bSmoke ? 0.18f : -0.03f);
		P.Color0 = FMath::Lerp(Cold, FLinearColor(0.75f, 0.24f, 0.06f), FMath::Clamp(Heat * 0.4f, 0.f, 0.8f));
		P.Color1 = Cold; P.Alpha0 = FMath::Clamp(Density * 0.22f, 0.f, 0.4f);
		P.FadeIn = 0.2f; P.Life = R(0.9f, 1.2f);
		H->Spawn(P);
	}
	if (Heat > 0.8f)
	{
		FRobotParticle Glow;
		Glow.Look=ERobotFxLook::Smoke; // heated particulate has an irregular density edge, never a glowing globe
		Glow.Pos = Pos; Glow.Size0 = FVector(RadiusM * 0.4f); Glow.Size1 = FVector(RadiusM * 0.7f);
		Glow.Color0 = FLinearColor(1.f, 0.17f, 0.025f) * FMath::Min(Heat - 0.8f, 2.f) * 0.6f;
		Glow.Color1 = FLinearColor::Black;Glow.Alpha0=.25f; Glow.Life = 0.25f;
		H->Spawn(Glow);
	}
}

void FRobotFx::Scorch(const UObject* W, const FVector& G, float RadiusM)
{
	FRobotNetFxScope NetRec(W, [&]{ FRobotNetEvent E(ERobotNetEv::Scorch); E.SetA(G).SetF(0, RadiusM); return E; });
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H) return;
	FRobotParticle S;
	S.Look = ERobotFxLook::Scorch;
	S.Shape = ERobotFxShape::Plane;
	S.Pos = G + FVector(0, 0, R(1.2f, 2.2f));
	S.Rot = FQuat(FVector::UpVector, R(0.f, 2.f * PI));
	S.Size0 = S.Size1 = FVector(RadiusM * 2.f, RadiusM * 2.f, 1.f);
	S.Color0 = S.Color1 = FLinearColor(0.02f, 0.018f, 0.016f);
	S.Alpha0 = 0.85f;
	S.Alpha1 = 0.f;
	S.Hold = 0.85f;
	S.Life = 30.f;
	H->Spawn(S);
}

void FRobotFx::ShockRing(const UObject* W, const FVector& G, float RadiusM, const FLinearColor& Color)
{
	FRobotNetFxScope NetRec(W, [&]{ FRobotNetEvent E(ERobotNetEv::ShockRing); E.SetA(G).SetF(0, RadiusM).SetCol(Color); return E; });
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H) return;
	FRobotParticle S;
	S.Look = ERobotFxLook::Ring;
	S.Shape = ERobotFxShape::Plane;
	S.Pos = G + FVector(0, 0, 4.f);
	S.Size0 = FVector(RadiusM * 0.4f, RadiusM * 0.4f, 1.f);
	S.Size1 = FVector(RadiusM * 2.f, RadiusM * 2.f, 1.f);
	S.Color0 = Hot(Color, 0.4f, 4.f);
	S.Color1 = Hot(Color, 0.f, 1.5f);
	S.Life = 0.42f;
	H->Spawn(S);
}
