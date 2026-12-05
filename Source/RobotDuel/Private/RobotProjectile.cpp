#include "RobotProjectile.h"
#include "RobotPartLockTelemetry.h"
#include "RobotWeaponAim.h"
#include "RobotPerception.h"
#include "RobotVillageScenery.h"
#include "RobotSound.h"
#include "Components/AudioComponent.h"

#include "RobotPawn.h"
#include "RobotModules.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "RobotWeaponFx.h"
#include "RobotArena.h" // ARobotBarrel
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"
#include "HAL/IConsoleManager.h"
#include "RobotNet.h"
#include "RobotAtmosphere.h"
#include "RobotTracerVisual.h"
#include "RobotTracerArt.h"
#include "RobotNiagaraFire.h"
#include "RobotPlasma.h"
#include "RobotPlasmaFx.h"
#include "RobotShellArt.h"
#include "RobotShellShapes.h"
#include "Components/SceneComponent.h"
#include "Components/BoxComponent.h"

// ------------------------------------------------------------------ shapes

UStaticMesh* FRobotShapes::Cube()
{
	static TWeakObjectPtr<UStaticMesh> M;
	if (!M.IsValid()) M = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	return M.Get();
}
UStaticMesh* FRobotShapes::Cylinder()
{
	static TWeakObjectPtr<UStaticMesh> M;
	if (!M.IsValid()) M = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	return M.Get();
}
UStaticMesh* FRobotShapes::Sphere()
{
	static TWeakObjectPtr<UStaticMesh> M;
	if (!M.IsValid()) M = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	return M.Get();
}
UStaticMesh* FRobotShapes::Plane()
{
	static TWeakObjectPtr<UStaticMesh> M;
	if (!M.IsValid()) M = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Plane.Plane"));
	return M.Get();
}
UStaticMesh* FRobotShapes::Cone()
{
	static TWeakObjectPtr<UStaticMesh> M;
	if (!M.IsValid()) M = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cone.Cone"));
	return M.Get();
}
UMaterialInterface* FRobotShapes::Material()
{
	static TWeakObjectPtr<UMaterialInterface> M;
	if (!M.IsValid()) M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	return M.Get();
}
UMaterialInstanceDynamic* FRobotShapes::Tinted(UObject* Outer, const FLinearColor& Color)
{
	UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Material(), Outer);
	if (MID) MID->SetVectorParameterValue(TEXT("Color"), Color);
	return MID;
}

// ------------------------------------------------------------------ projectile

ARobotProjectile::ARobotProjectile()
{
	PrimaryActorTick.bCanEverTick = true;
	Mesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Mesh"));
	Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Mesh->SetCastShadow(false);
	RootComponent = Mesh;
	Glow = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Glow"));
	Glow->SetupAttachment(Mesh);
	Glow->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Glow->SetCastShadow(false);
	Glow->SetUsingAbsoluteScale(true);
	Glow->SetVisibility(false);
	Light = CreateDefaultSubobject<UPointLightComponent>(TEXT("Light"));
	Light->SetupAttachment(Mesh);
	Light->SetUsingAbsoluteScale(true);
	Light->SetCastShadows(false);
	Light->SetIntensityUnits(ELightUnits::Candelas);
	Light->SetIntensity(0.f);
	Light->SetVisibility(false);
}

namespace
{
	TAutoConsoleVariable<float> BulletTraceVisibility(TEXT("rd.BulletTraceVisibility"),.85f,TEXT("Bullet tracer contrast, 0..1; zoom also raises readability. Default 0.85."),ECVF_Default);

    RobotTracerVisual::FStreak CameraTrace(const ARobotProjectile* Round,const FVector& Tip,const FVector& Velocity,float PhysicalWidth,float Travel)
    {
        FVector Eye=Tip-Velocity.GetSafeNormal()*1000.f,Up=FVector::UpVector;float Fov=70.f;int32 Width=1280,Height=720;
        float Strength=BulletTraceVisibility.GetValueOnGameThread();
        if(auto* PC=Round->GetWorld()->GetFirstPlayerController())
        {
            FRotator View;PC->GetPlayerViewPoint(Eye,View);Up=View.RotateVector(FVector::UpVector);PC->GetViewportSize(Width,Height);
            Fov=PC->PlayerCameraManager?PC->PlayerCameraManager->GetFOVAngle():70.f;
            if(Round->ShotOwner.IsValid() && PC->GetPawn()!=Round->ShotOwner.Get())Strength*=.72f;
        }
        if(const auto* Resolution=IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage"));Resolution && Resolution->GetFloat()>0)
            Width=FMath::RoundToInt(Width*FMath::Clamp(Resolution->GetFloat()*.01f,.25f,1.f));
        return RobotTracerVisual::Sample(Tip,Velocity,Eye,Up,Fov,Width,PhysicalWidth,Travel,Velocity.Size(),Strength);
    }
    void ContactTrace(const ARobotProjectile* Round,const FVector& From,const FVector& To,float PhysicalWidth,const FLinearColor& Tint)
    {
        if(Round->Shot.Def.Kind!=TEXT("bullet") || BulletTraceVisibility.GetValueOnGameThread()<=0.f)return;
        const FVector Segment=To-From;const float Length=Segment.Size()*.01f;if(Length<.03f)return;
        const auto Trace=CameraTrace(Round,To,Segment.GetSafeNormal()*Round->Vel.Size(),PhysicalWidth,Length);
        if(Trace.Opacity<=.001f)return;
        if(auto* H=ARobotFxHost::Get(Round))
        {
            // A fast round can hit and be destroyed entirely between presented frames. Retain
            // only its final, physically travelled exposure segment for at least one frame.
            FRobotParticle P;P.Look=ERobotFxLook::Glow;P.Shape=ERobotFxShape::Plane;P.Pos=Trace.Centre;
            P.Rot=FRotationMatrix::MakeFromXY(Trace.Along,Trace.Across).ToQuat();P.Size0=FVector(Trace.Length,Trace.Width,1);
            P.Size1=P.Size0*FVector(1,.7f,1);P.Color0=Tint*5.f;P.Color1=Tint;P.Alpha0=Trace.Opacity*.7f;
            P.Life=FMath::Max(.065f,Round->GetWorld()->GetDeltaSeconds()*1.3f);P.Hold=.1f;H->Spawn(P);
        }
    }
	/** Glowing additive look through Custom Primitive Data (or a plain tint if the generated art is missing). */
	void SetGlowLook(UStaticMeshComponent* C, UObject* Outer, const FLinearColor& Col, float Bright, float Alpha = 1.f)
	{
		if (FRobotArt::HasArt())
		{
			C->SetMaterial(0, FRobotArt::FxAdd(Outer));
			C->SetCustomPrimitiveDataVector4(0, FVector4(Col.R * Bright, Col.G * Bright, Col.B * Bright, Alpha));
		}
		else C->SetMaterial(0, FRobotShapes::Tinted(Outer, Col));
	}
	void SetGlowValue(UStaticMeshComponent* C, const FLinearColor& Col, float Bright, float Alpha)
	{
		C->SetCustomPrimitiveDataVector4(0, FVector4(Col.R * Bright, Col.G * Bright, Col.B * Bright, Alpha));
	}
	/** Rocket paint by the gun's MK: plain gunmetal grey at MK1, warming through rust to deep red at MK6. */
	FLinearColor RocketPaint(int32 Mk, bool bHunter)
	{
		if (bHunter) return FLinearColor(0.78f, 0.8f, 0.82f); // the hunter super's own missile: off-white
		static const FLinearColor Stops[6] = {
			FLinearColor(0.34f, 0.35f, 0.37f), FLinearColor(0.45f, 0.43f, 0.42f), FLinearColor(0.52f, 0.36f, 0.30f),
			FLinearColor(0.56f, 0.24f, 0.17f), FLinearColor(0.55f, 0.11f, 0.07f), FLinearColor(0.50f, 0.025f, 0.02f) };
		return Stops[FMath::Clamp(Mk, 1, 6) - 1];
	}
}

#include "RobotBallistics.h"

void ARobotProjectile::Init(ARobotPawn* InOwner, const FRobotShot& InShot, const FVector& Origin, const FVector& Dir)
{
	ShotOwner = InOwner;
	Shot = InShot;
	const FWeaponDef& D = Shot.Def;
	Vel = Dir * D.Speed;
	Life=MaxLife=FRobotBallistics::Unlimited(D)?TNumericLimits<float>::Max():D.Range/FMath::Max(1.f,D.Speed);
	FlightAge=PathDistanceM=0.f;
	SetActorLocation(Origin);

	SetupLook();
	if (!Vel.IsNearlyZero()) SetActorRotation(Vel.Rotation());
	if (D.Kind == TEXT("rocket")) FlightSound = FRobotSound::RocketLoop(this, Origin);
}

void ARobotProjectile::NetAnnounce()
{
	if (bCosmetic || !FRobotNet::HasRemotes(this) || FRobotNet::bReplaying) return;
	URobotNetSubsystem* Net = URobotNetSubsystem::Get(this);
	if (!Net) return;
	if (!NetId) NetId = Net->NextProjId();
	FRobotNetEvent E(ERobotNetEv::Proj);
	E.SetSrc(FRobotNet::IdOf(ShotOwner.Get()), bHoming ? FRobotNet::IdOf(HomingTarget.Get()) : 0);
	E.SetU(NetId).SetA(GetActorLocation()).SetB(Vel * 100.f);
	if (bHoming) E.SetF(0, FMath::RadiansToDegrees(HomingTurn)).SetF(1, HomingCone);
	if (FlightAge > 0.f) E.SetF(2, FlightAge);
	E.SetFlag(FRobotNetEvent::FB1, Shot.WeaponKey == TEXT("drone_rocket"));
	E.SetFlag(FRobotNetEvent::FB2, Shot.bSpray);
	if (Shot.Def.Kind == TEXT("rocket")) E.SetU2(uint8(FMath::Clamp(Shot.Mk, 1, 255))); // the clients paint it the same
	FRobotNet::PackWeapon(this, Shot.Def, E);
	// recorded directly (not through an effect scope): a round is announced even from inside a muted update
	FRobotNet::Record(this, MoveTemp(E));
}

void ARobotProjectile::EndPlay(const EEndPlayReason::Type Reason)
{
	if (!bCosmetic) FRobotPartLockTelemetry::FinishedRound(Shot);
	// the clients' copy of this round stops where the server's did
	if (NetId && !bCosmetic && Reason == EEndPlayReason::Destroyed && FRobotNet::HasRemotes(this))
		FRobotNet::Record(this, MoveTemp(FRobotNetEvent(ERobotNetEv::ProjEnd).SetU(NetId)));
	if (FlightSound) { FlightSound->FadeOut(0.12f, 0.f); FlightSound = nullptr; }
	Super::EndPlay(Reason);
}

void ARobotProjectile::SetupLook()
{
	const FWeaponDef& D = Shot.Def;
	const FString& K = D.Kind;
	const FLinearColor Tracer = URobotDuelDataSubsystem::HexColor(D.Tracer.IsEmpty() ? FString(TEXT("#ffd27a")) : D.Tracer);
	StreakLen = 0.f; bTracer = false;
	auto ShowGlow = [this](UStaticMesh* Shape, const FVector& RelCm, const FVector& SizeM, const FLinearColor& Col, float Bright, float Alpha)
	{
		Glow->SetStaticMesh(Shape);
		Glow->SetRelativeLocation(RelCm);
		Glow->SetWorldScale3D(SizeM);
		SetGlowLook(Glow, this, Col, Bright, Alpha);
		Glow->SetVisibility(true);
		GlowCol = Col; GlowBase = Bright;
	};
	auto ShowLight = [this](const FLinearColor& Col, float Candela, float RadiusM)
	{
		Light->SetLightColor(Col);
		Light->SetAttenuationRadius(RadiusM * RD_M);
		Light->SetIntensity(Candela);
		Light->SetVisibility(true);
		LightBase = Candela;
	};

	if (K == TEXT("plasma"))
	{
		const FLinearColor Col = URobotDuelDataSubsystem::HexColor(D.Col, FLinearColor(0.5f, 0.9f, 1.f));
		// The bolt is pinched off at the muzzle as a drop with a tail and draws itself into a ball within a
		// fraction of a second (RobotPlasma.h). The root carries no shape: the body and tail hang off it.
		PlasmaCol = Col;
		PlasmaSize = FMath::Max(0.05f, D.Size);
		PlasmaPhase = FMath::FRandRange(0.f, 2.f * PI);
		Mesh->SetStaticMesh(nullptr);
		Mesh->SetWorldScale3D(FVector(1.f));
		auto Body = [this](UStaticMesh* Shape) -> UStaticMeshComponent*
		{
			if (!Shape) return nullptr;
			UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
			C->SetupAttachment(Mesh);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCastShadow(false);
			C->SetStaticMesh(Shape);
			C->RegisterComponent();
			return C;
		};
		PlasmaHead = Body(FRobotShapes::Sphere());
		if (PlasmaHead) SetGlowLook(PlasmaHead, this, FMath::Lerp(Col, FLinearColor::White, 0.2f), 4.f);
		// a loose lump thrown off a grazing bolt has no sheath to shape it: no tail, a dimmer light
		PlasmaTail = Shot.bSpray ? nullptr : Body(FRobotShapes::Cone());
		if (PlasmaTail)
		{
			PlasmaTail->SetRelativeRotation(FRotator(90.f, 0.f, 0.f)); // the cone's point trails behind
			SetGlowLook(PlasmaTail, this, FMath::Lerp(Col, FLinearColor::White, 0.1f), 2.6f, 0.8f);
		}
		ShowGlow(FRobotShapes::Sphere(), FVector::ZeroVector, FVector(PlasmaSize * 2.f), Col, 1.f, 0.45f);
		ShowLight(Col, Shot.bSpray ? 45.f : 120.f, Shot.bSpray ? 2.5f : 4.f);
		TickPlasmaLook(0.f);
	}
	else if (K == TEXT("rocket"))
	{
		// a slim, finned rocket: a white-hot core and a softer orange flame out of the nozzle, then a thin smoke
		// trail that widens and drifts as it hangs in the air
		const bool bDroneRocket = Shot.WeaponKey == TEXT("drone_rocket");
		const float S = bDroneRocket ? .45f : D.bHunter ? 1.4f : 1.f;
		BuildRocket(RocketPaint(Shot.Mk, D.bHunter), S, D.bGuided || D.bHunter, D.bHunter);
		const FLinearColor Flame = D.bHunter ? FLinearColor(0.55f, 0.8f, 1.f) : FLinearColor(1.f, 0.55f, 0.2f);
		const FLinearColor Core = D.bHunter ? FLinearColor(0.85f, 0.95f, 1.f) : FLinearColor(1.f, 0.88f, 0.62f);
		CoreSize = FVector(0.3f, 0.055f, 0.055f) * S;
		ShowGlow(FRobotShapes::Sphere(), FVector(-(NozzleBackCm + CoreSize.X * 42.f), 0.f, 0.f), CoreSize, Core, bDroneRocket ? 3.f : 6.f, 1.f);
		PlumeSize = FVector(0.8f, 0.12f, 0.12f) * S;
		PlumeCol = Flame;
		Plume = NewObject<UStaticMeshComponent>(this);
		Plume->SetupAttachment(Mesh);
		Plume->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Plume->SetCastShadow(false);
		Plume->SetUsingAbsoluteScale(true);
		Plume->SetStaticMesh(FRobotShapes::Sphere());
		Plume->RegisterComponent();
		Plume->SetRelativeLocation(FVector(-(NozzleBackCm + PlumeSize.X * 42.f), 0.f, 0.f));
		Plume->SetWorldScale3D(PlumeSize);
		SetGlowLook(Plume, this, Flame, 2.2f, .4f);
		Light->SetRelativeLocation(FVector(-(NozzleBackCm + 30.f * S), 0.f, 0.f));
		ShowLight(Flame, bDroneRocket ? 25.f : 90.f * S, bDroneRocket ? 1.6f : 4.f);
		TrailEvery = 0.f; // rockets lay their trail by distance flown (TickLook)
		TrailSpacingM = bDroneRocket ? .45f : .8f * S;
		TrailSize = bDroneRocket ? .35f : .95f * S;
		TrailLife = bDroneRocket ? .8f : 1.8f;
		TrailDark = .62f;
	}
	else if (K == TEXT("shell"))
	{
		const int32 Model = RobotShellArt::ModelFor(D, Shot.WeaponKey);
		const bool bBomblet = Model == int32(RDShell::EModel::Bomblet);
		RobotShellArt::FBuilt Built;
		bool bSculpted = false;
		if (RobotShellArt::Enabled() && Model >= 0)
		{
			// a sculpted grenade, mortar bomb or bomblet (RobotShellShapes.h); the root carries no shape, the layers
			// hang off a frame that rolls in flight: grenades spin from the rifling, fin-stabilised bombs barely roll
			Mesh->SetStaticMesh(nullptr);
			Mesh->SetWorldScale3D(FVector(1.f));
			Airframe = NewObject<USceneComponent>(this);
			Airframe->SetupAttachment(Mesh);
			Airframe->RegisterComponent();
			bSculpted = RobotShellArt::Build(this, Airframe, Model, RocketParts, Built);
			if (bSculpted)
			{
				RollRate = Built.SpinDeg * (bBomblet ? (FMath::RandBool() ? 1.f : -1.f) : 1.f) * FMath::FRandRange(0.85f, 1.15f);
				RollDeg = FMath::FRandRange(0.f, 360.f);
				Airframe->SetRelativeRotation(FRotator(0.f, 0.f, RollDeg));
				NozzleBackCm = -Built.BackCm;
				// the base tracer of a grenade: a small hot glow in the primer recess, not a bar behind the round
				if (Built.bTracer) ShowGlow(FRobotShapes::Sphere(), FVector(Built.BackCm - 1.f, 0.f, 0.f), FVector(0.075f), Tracer, 2.4f, .8f);
			}
			else
			{
				Airframe->DestroyComponent();
				Airframe = nullptr;
			}
		}
		if (!bSculpted)
		{
			Mesh->SetStaticMesh(FRobotShapes::Cube());
			Mesh->SetWorldScale3D(bBomblet ? FVector(0.14f, 0.07f, 0.07f) : FVector(0.45f, 0.22f, 0.22f));
			Mesh->SetMaterial(0, FRobotArt::Surface(this, FRobotSurface(FLinearColor(0.3f, 0.29f, 0.26f), 0.7f, 0.4f)));
			ShowGlow(FRobotShapes::Cube(), FVector(-30.f, 0.f, 0.f), FVector(0.4f, 0.035f, 0.035f), Tracer, 2.f, .65f);
			if (bBomblet) Glow->SetVisibility(false);
		}
		TrailEvery = bBomblet ? 0.08f : 0.05f; TrailSize = bBomblet ? 0.14f : 0.45f; TrailLife = bBomblet ? 0.45f : 0.8f; TrailDark = 0.5f;
		if (bSculpted && Built.bTracer) TrailSize = 0.32f; // a launcher grenade's thin smoke, not a mortar's plume
	}
	else if (K == TEXT("flame"))
	{
		// Collision remains the travelling fuel packet; its visible gas is torn,
		// age-animated flame rather than an expanding solid sphere.
		Mesh->SetStaticMesh(nullptr);
        if(RobotNiagaraFire::Ready())
        {
            // Direct lab shots and a client's projectile event can arrive without
            // a muzzle event. Refresh the same pooled stream from the packet too.
            RobotNiagaraFire::Jet(ShotOwner.IsValid()?static_cast<const UObject*>(ShotOwner.Get()):GetWorld(),D,GetActorLocation(),Vel.GetSafeNormal());
        }
        else FRobotFx::Flame(this,GetActorLocation(),Vel*.4f,Vel.GetSafeNormal(),.36f,.8f,.18f,1.8f);
	}
	else // a subdued travelling trace on every bullet; no bright halo or point light
	{
		bTracer = true;
		TracerCol = Tracer;
		// the eye smears a fast round into a line: its length follows the speed
		StreakLen = FMath::Clamp(D.Speed * .012f, .8f, 3.f);
		StreakTh = FMath::Clamp(.009f + D.Damage / 3000.f, .009f, .03f);
		Travel = 0.f;
		Mesh->SetStaticMesh(nullptr); // the actor's physical flight point stays at the actual bullet tip
		Glow->SetStaticMesh(FRobotShapes::Plane());Glow->SetVisibility(true);
		Glow->SetMaterial(0,RobotTracerArt::Material()?RobotTracerArt::Material():FRobotArt::FxAdd(this,NAME_None,false));
		Glow->SetCastShadow(false);Glow->SetReceivesDecals(false);
		// No two rounds leave the barrel alike: the charge, the tracer mix and how evenly it burns all vary a
		// little. About one in three burns clean and bright; the rest are duller. Flight and damage are untouched.
		TraceLen = FMath::FRandRange(0.78f, 1.22f);
		TraceWide = FMath::FRandRange(1.f, 1.25f); // never thinner than the readable minimum
		TraceBright = FMath::FRand() < 0.3f ? FMath::FRandRange(1.f, 1.18f) : FMath::FRandRange(0.68f, 0.95f);
		TraceFlicker = FMath::FRandRange(0.04f, 0.2f);
		TracePhase = FMath::FRandRange(0.f, 2.f * PI);
		TracerCol = FLinearColor(Tracer.R, Tracer.G * FMath::FRandRange(0.9f, 1.06f), Tracer.B * FMath::FRandRange(0.75f, 1.2f), Tracer.A);
		// now and then a few grains of unburnt powder leave with the round (a bigger charge a little more often;
		// a shotgun's pellets share one charge)
		MuzzlePos = GetActorLocation();
		bGrainsDue = FMath::FRand() < (0.1f + FMath::Clamp(D.Damage / 250.f, 0.f, 0.1f)) / float(FMath::Max(1, D.Pellets));
	}
}

void ARobotProjectile::TickPlasmaLook(float Dt)
{
	if (!PlasmaHead) return;
	const RobotPlasma::FShape S = Shot.bSpray ? RobotPlasma::SprayShapeAt(FlightAge, PlasmaPhase) : RobotPlasma::ShapeAt(FlightAge);
	const float Sz = PlasmaSize;
	PlasmaHead->SetRelativeScale3D(FVector(S.Length, S.Width, S.Width) * Sz);
	Glow->SetWorldScale3D(FVector(S.Length, S.Width, S.Width) * (Sz * 2.f));
	// the tail: a cone from inside the body's back half, shrinking into it as the drop rounds off
	const float TailM = Sz * 1.7f * S.Tail;
	if (PlasmaTail)
	{
		const bool bShow = S.Tail > 0.05f;
		PlasmaTail->SetVisibility(bShow);
		if (bShow)
		{
			const float BackCm = S.Length * Sz * 50.f * 0.5f;
			PlasmaTail->SetRelativeLocation(FVector(-(BackCm + TailM * 50.f), 0.f, 0.f));
			PlasmaTail->SetRelativeScale3D(FVector(S.Width * Sz * 0.86f, S.Width * Sz * 0.86f, TailM));
		}
	}
	if (FRobotArt::HasArt())
		SetGlowValue(PlasmaHead, FMath::Lerp(PlasmaCol, FLinearColor::White, 0.2f), 4.f * (1.f + 0.1f * FMath::Sin(FlightAge * 47.f + PlasmaPhase)), 1.f); // the sheath shimmers
	if (Dt <= 0.f) return;
	// droplets: a few break off the tail as it is drawn in; a loose lump sheds them all the way
	TrailT -= Dt;
	if (TrailT <= 0.f && (Shot.bSpray || S.Tail > 0.25f))
	{
		TrailT = Shot.bSpray ? 0.035f : 0.03f;
		FRobotPlasmaFx::Shed(this, PlasmaCol, GetActorLocation() - Vel.GetSafeNormal() * (S.Length * Sz * 50.f + TailM * 100.f), Vel, Sz);
	}
}

void ARobotProjectile::TickLook(float Dt)
{
	FRobotNetMute Local; // trails are drawn by each client's own copy of the round
	const FWeaponDef& D = Shot.Def;
	if(D.Kind==TEXT("flame") && RobotNiagaraFire::Ready())return; // the weapon's shared GPU stream owns the fuel visuals
	if(!D.Fx.IsEmpty() && (D.Kind!=TEXT("rocket") || FRobotBallistics::Powered(D,FlightAge)))FRobotWeaponFx::Trail(this,D,GetActorLocation(),Vel,Dt,FxT);
	if (StreakLen > 0.f)
	{
		// A camera-facing, finite exposure streak, with contrast against daylight/snow
		// and a minimum pixel footprint. Collision, gravity, aim and speed stay unchanged.
		const float Sp = Vel.Size();
		Travel += Sp * Dt;
		auto Trace=CameraTrace(this,GetActorLocation(),Vel,StreakTh,Travel);
		// this round's own look: the streak keeps its tip on the bullet and varies behind it
		const FVector Tip = GetActorLocation();
		Trace.Centre = Tip + (Trace.Centre - Tip) * TraceLen;
		Trace.Length *= TraceLen;
		Trace.Width *= TraceWide;
		const float Burn = 1.f + TraceFlicker * FMath::Sin(Travel * 2.3f + TracePhase);
		Glow->SetWorldLocationAndRotation(Trace.Centre,FRotationMatrix::MakeFromXY(Trace.Along,Trace.Across).ToQuat());
		Glow->SetWorldScale3D(FVector(Trace.Length,Trace.Width,1.f));
		SetGlowValue(Glow,TracerCol,1.f,FMath::Clamp(Trace.Opacity*TraceBright*Burn,0.f,1.f));
		if (bGrainsDue)
		{
			// only a round seen leaving the barrel throws them (not one a client first hears of in mid-flight)
			bGrainsDue = false;
			if (FlightAge <= Dt + 0.03f) FRobotPlasmaFx::MuzzleGrains(this, MuzzlePos, Vel, Sp, D.Damage);
		}
		return;
	}
	if (D.Kind == TEXT("flame"))
	{
		const float Age = 1.f - Life / FMath::Max(MaxLife, 0.01f);
		TrailT-=Dt;
		if(Dt>0.f && TrailT<=0.f)
		{
			TrailT=.045f;const float Width=.35f+Age*.8f;
			FRobotFx::Flame(this,GetActorLocation(),Vel*.35f+FVector(0,0,.5f),Vel.GetSafeNormal()+FVector(0,0,Age*.6f),Width,Width*1.8f,.17f+Age*.12f,1.7f-Age*.8f);
		}
		return;
	}
	if (D.Kind == TEXT("plasma")) { TickPlasmaLook(Dt); return; }
	const bool Motor=D.Kind!=TEXT("rocket") || FRobotBallistics::Powered(D,FlightAge);
	if(D.Kind==TEXT("rocket") && !Motor){Glow->SetVisibility(false);if(Plume)Plume->SetVisibility(false);Light->SetVisibility(false);if(FlightSound){FlightSound->FadeOut(.2f,0.f);FlightSound=nullptr;}}
	if ((D.Kind == TEXT("rocket") || D.Kind == TEXT("shell")) && Airframe && RollRate != 0.f)
	{
		RollDeg = FMath::Fmod(RollDeg + RollRate * Dt, 360.f);
		Airframe->SetRelativeRotation(FRotator(0.f, 0.f, RollDeg));
	}
	if (Motor && GlowBase > 0.f && D.Kind == TEXT("rocket") && FRobotArt::HasArt())
	{
		SetGlowValue(Glow, GlowCol, GlowBase * FMath::FRandRange(0.75f, 1.2f), 1.f); // flicker
		if (Plume)
		{
			// the outer flame breathes: its length and width jitter every frame
			const float L = FMath::FRandRange(0.8f, 1.15f), W = FMath::FRandRange(0.9f, 1.1f);
			Plume->SetWorldScale3D(FVector(PlumeSize.X * L, PlumeSize.Y * W, PlumeSize.Z * W));
			Plume->SetRelativeLocation(FVector(-(NozzleBackCm + PlumeSize.X * L * 42.f), 0.f, 0.f));
			SetGlowValue(Plume, PlumeCol, 2.2f * FMath::FRandRange(0.8f, 1.2f), .4f);
		}
	}
	if (Motor && LightBase > 0.f && D.Kind == TEXT("rocket")) Light->SetIntensity(LightBase * FMath::FRandRange(0.8f, 1.15f));
	if (Motor && D.Kind == TEXT("rocket") && TrailSize > 0.f)
	{
		// puffs laid evenly along the path (not per frame), so the trail is one unbroken line at any speed;
		// each starts small at the nozzle and swells and drifts as it ages
		const FVector Nozzle = GetActorLocation() - GetActorForwardVector() * (NozzleBackCm + 15.f);
		if (!bHasLastNozzle) { LastNozzle = Nozzle; bHasLastNozzle = true; TrailFrom = 0.f; }
		const FVector Seg = Nozzle - LastNozzle;
		const float SegM = Seg.Size() / RD_M;
		const FVector Back = -Vel.GetSafeNormal();
		if (ARobotFxHost* H = SegM > 0.f ? ARobotFxHost::Get(this) : nullptr)
		{
			int32 Budget = 8;
			float At = TrailFrom;
			for (; At <= SegM && Budget > 0; At += TrailSpacingM, --Budget)
			{
				FRobotParticle P;
				P.Look = ERobotFxLook::Smoke;
				P.Pos = LastNozzle + Seg * (At / SegM);
				P.Vel = Back * 1.2f + FMath::VRand() * 0.25f;
				P.Drag = 0.9f;
				P.Gravity = -0.12f;
				P.Size0 = FVector(TrailSize * 0.2f);
				P.Size1 = FVector(TrailSize);
				const float G = TrailDark * FMath::FRandRange(0.92f, 1.06f);
				P.Color0 = P.Color1 = FLinearColor(G, G, G * 1.03f);
				P.Alpha0 = 0.5f;
				P.FadeIn = 0.04f;
				P.Life = TrailLife * FMath::FRandRange(0.85f, 1.15f);
				H->Spawn(P);
			}
			TrailFrom = FMath::Max(0.f, At - SegM);
		}
		LastNozzle = Nozzle;
		// the smoke still thickens the air (it dims beams and screens robots) like the old trail did
		CloudT -= Dt;
		if (CloudT <= 0.f)
		{
			CloudT = .1f;
			if (URobotAtmosphereSubsystem* Air = URobotAtmosphereSubsystem::Get(this))
				Air->AddCloud(ERobotAerosol::Smoke, Nozzle, TrailSize * 0.5f, 0.25f, TrailLife, Back * 0.5f);
		}
	}
	if (Motor && TrailEvery > 0.f)
	{
		TrailT -= Dt;
		if (TrailT <= 0.f)
		{
			TrailT = TrailEvery;
			// a sculpted shell trails its smoke a little behind its own base, so the round itself stays in view
			const float Offset = Shot.WeaponKey == TEXT("drone_rocket") ? 14.f : (D.Kind == TEXT("shell") && NozzleBackCm > 0.f) ? NozzleBackCm + 30.f : 50.f;
			const FVector Back = GetActorLocation() - GetActorForwardVector() * Offset;
			FRobotFx::Smoke(this, Back, TrailSize, TrailLife, TrailDark, FVector(0, 0, 0.4f));
		}
	}
}

void ARobotProjectile::BuildRocket(const FLinearColor& BodyCol, float S, bool bGuided, bool bHunter)
{
	// the root carries no shape of its own; the parts hang off a frame that rolls in flight
	Mesh->SetStaticMesh(nullptr);
	Mesh->SetWorldScale3D(FVector(1.f));
	Airframe = NewObject<USceneComponent>(this);
	Airframe->SetupAttachment(Mesh);
	Airframe->RegisterComponent();
	UMaterialInterface* Paint = FRobotArt::Surface(this, FRobotSurface(BodyCol, 0.35f, 0.42f));
	UMaterialInterface* FinPaint = FRobotArt::Surface(this, FRobotSurface(BodyCol * 0.6f, 0.45f, 0.4f));
	UMaterialInterface* Dark = FRobotArt::Surface(this, FRobotSurface(FLinearColor(0.05f, 0.05f, 0.055f), 0.8f, 0.35f));
	UMaterialInterface* Band = FRobotArt::Surface(this, FRobotSurface(bHunter ? FLinearColor(0.1f, 0.35f, 0.65f) : FLinearColor(0.8f, 0.6f, 0.1f), 0.2f, 0.5f));
	auto Part = [this, S](UStaticMesh* Shape, const FVector& PosCm, const FVector& SizeM, const FRotator& Rot, UMaterialInterface* Mat)
	{
		if (!Shape) return;
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
		C->SetupAttachment(Airframe);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetStaticMesh(Shape);
		C->SetRelativeLocationAndRotation(PosCm * S, Rot);
		C->SetRelativeScale3D(SizeM * S);
		C->SetMaterial(0, Mat);
		C->RegisterComponent();
		RocketParts.Add(C);
	};
	// sizes in metres at S = 1: a 12 cm tube about 1.2 m long, nose forward (+X)
	const FRotator Fwd(-90.f, 0.f, 0.f); // the basic shapes' +Z turned to face the flight
	const float Dia = 0.12f, R = Dia * 0.5f;
	Part(FRobotShapes::Cylinder(), FVector(-5.f, 0.f, 0.f), FVector(Dia, Dia, 0.8f), Fwd, Paint); // body, -45..35 cm
	if (UStaticMesh* ConeMesh = FRobotShapes::Cone())
		Part(ConeMesh, FVector(49.f, 0.f, 0.f), FVector(Dia, Dia, 0.28f), Fwd, Paint); // pointed nose, 35..63 cm
	else
		Part(FRobotShapes::Sphere(), FVector(35.f, 0.f, 0.f), FVector(0.56f, Dia, Dia), FRotator::ZeroRotator, Paint);
	if (bGuided) Part(FRobotShapes::Sphere(), FVector(61.f, 0.f, 0.f), FVector(0.045f, 0.035f, 0.035f), FRotator::ZeroRotator, Dark); // seeker window
	Part(FRobotShapes::Cylinder(), FVector(27.f, 0.f, 0.f), FVector(Dia * 1.04f, Dia * 1.04f, 0.035f), Fwd, Band); // warhead band
	Part(FRobotShapes::Cylinder(), FVector(-43.f, 0.f, 0.f), FVector(Dia * 1.03f, Dia * 1.03f, 0.03f), Fwd, Dark); // motor joint ring
	if (UStaticMesh* ConeMesh = FRobotShapes::Cone())
		Part(ConeMesh, FVector(-50.f, 0.f, 0.f), FVector(0.095f, 0.095f, 0.1f), Fwd, Dark); // nozzle bell flaring out to the back
	else
		Part(FRobotShapes::Cylinder(), FVector(-50.f, 0.f, 0.f), FVector(0.08f, 0.08f, 0.1f), Fwd, Dark);
	// four thin tail fins in an X, and on guided missiles four small steering canards in a +
	for (int32 i = 0; i < 4; ++i)
	{
		const FRotator Roll(0.f, 0.f, 45.f + 90.f * i);
		const FVector Out = Roll.RotateVector(FVector(0.f, 1.f, 0.f));
		Part(FRobotShapes::Cube(), FVector(-37.f, 0.f, 0.f) + Out * (R + 0.04f) * 100.f, FVector(0.17f, 0.08f, 0.007f), Roll, FinPaint);
		if (bGuided)
		{
			const FRotator CRoll(0.f, 0.f, 90.f * i);
			const FVector COut = CRoll.RotateVector(FVector(0.f, 1.f, 0.f));
			Part(FRobotShapes::Cube(), FVector(18.f, 0.f, 0.f) + COut * (R + 0.02f) * 100.f, FVector(0.07f, 0.04f, 0.006f), CRoll, FinPaint);
		}
	}
	NozzleBackCm = 55.f * S;
	// unguided rockets spin for stability; guided ones barely roll
	RollRate = bGuided ? 40.f : FMath::FRandRange(220.f, 320.f) * (FMath::RandBool() ? 1.f : -1.f);
	RollDeg = FMath::FRandRange(0.f, 90.f);
	Airframe->SetRelativeRotation(FRotator(0.f, 0.f, RollDeg));
}

void ARobotProjectile::SetHoming(ARobotPawn* Target, FName Key, float TurnDeg, float ConeCos)
{
	if (!Target) return;
	HomingTarget = Target; HomingKey = Key; HomingTurn = FMath::DegreesToRadians(TurnDeg); HomingCone = ConeCos; bHoming = true;
}

void ARobotProjectile::Steer(float Dt)
{
	ARobotPawn* T = HomingTarget.Get();
	if (!T || T->bDead || T->IsCamoHidden()) { bHoming = false; return; }
	const FRobotPart* P = T->Part(HomingKey);
	const FVector Tp = (P && !P->bDetached) ? RobotWeaponAim::PartPoint(*T,HomingKey) : T->TorsoPos();
	const FVector To = (Tp - GetActorLocation()).GetSafeNormal();
	const float Sp = Vel.Size();
	const FVector Hc = Vel / FMath::Max(Sp, 0.001f);
	const float C = FMath::Clamp(FVector::DotProduct(Hc, To), -1.f, 1.f);
	if (C < HomingCone) return;
	const float Ang = FMath::Acos(C);
	if (Ang < 1e-4f) return;
	const float Step = FMath::Min(Ang, HomingTurn * Dt);
	const FVector Axis = FVector::CrossProduct(Hc, To).GetSafeNormal();
	Vel = Hc.RotateAngleAxisRad(Step, Axis) * Sp;
}

void ARobotProjectile::Bounce(const FHitResult& Hit, const FVector& Dir, const FVector& N)
{
	const FRicochetRules& R = URobotDuelDataSubsystem::D(this).Rules.Ricochet;
	FVector Rf = Dir - 2.f * FVector::DotProduct(Dir, N) * N;
	Rf += FVector(FMath::FRandRange(-0.15f, 0.15f), FMath::FRandRange(-0.15f, 0.15f), FMath::FRandRange(-0.05f, 0.2f));
	Rf.Normalize();
	Vel = Rf * Vel.Size() * R.Speed;
	SetActorLocation(Hit.ImpactPoint + Rf * 8.f);
	DmgMult *= R.DmgLeft;
	++Bounces;
	bHoming = false;
	if(!FRobotBallistics::Unlimited(Shot.Def))Life=FMath::Min(Life,.7f);
	if (NetId) NetAnnounce(); // the clients' copy takes the new path
}

bool ARobotProjectile::Graze(URobotCombatSubsystem* C, const FVector& Prev, const FVector& Seg, float LenCm, bool& bHit, FHitResult& Hit,
	float& Stuck, float& Carried, FVector& SprayFrom, FVector& SprayDir) const
{
	Stuck = 1.f; Carried = 0.f;
	const ARobotPawn* Mine = ShotOwner.Get();
	auto Hostile = [Mine](const ARobotPawn* T) { return T && T != Mine && !T->bDead && !T->IsShopSafe() && !URobotCombatSubsystem::Friendly(T, Mine); };
	ARobotPawn* Target = bHit ? Cast<ARobotPawn>(Hit.GetActor()) : nullptr;
	// the centre struck the ground, a wall or a prop: the whole bolt lands there
	if (bHit && !Hostile(Target)) return false;
	const float ReachCm = bHit ? float(FVector::Dist(Prev, Hit.ImpactPoint)) : LenCm;
	const float RimCm = RobotPlasma::RadiusM(Shot.Def.Size) * RobotPlasma::RimFraction * RD_M;
	if (!Target)
	{
		// the centre is flying free: only look closer when a hostile robot is beside this stretch of the flight
		bool bNear = false;
		const FVector End = Prev + Seg * ReachCm;
		for (const ARobotPawn* T : C->AllRobots())
		{
			if (!Hostile(T)) continue;
			const float Reach = (T->Body ? float(T->Body->Bounds.SphereRadius) : 600.f) + 400.f + RimCm;
			if (FMath::PointDistToSegmentSquared(T->GetActorLocation(), Prev, End) < double(Reach) * Reach) { bNear = true; break; }
		}
		if (!bNear) return false;
	}
	// four points on the bolt's rim, flown along the same step
	FVector Rt = FVector::CrossProduct(FVector::UpVector, Seg);
	if (Rt.SizeSquared() < 1e-4) Rt = FVector::RightVector;
	Rt.Normalize();
	const FVector Up = FVector::CrossProduct(Seg, Rt).GetSafeNormal();
	const FVector Offs[4] = { Rt * RimCm, Rt * -RimCm, Up * RimCm, Up * -RimCm };
	// A rim point may land a little deeper than the centre and still be the same hit (a sloped plate).
	const float DepthCm = Target ? FMath::Max(50.f, RimCm * 4.f) : 0.f;
	FHitResult RimHit[4];
	ARobotPawn* RimRobot[4] = { nullptr, nullptr, nullptr, nullptr };
	int32 Nearest = INDEX_NONE;
	float NearestCm = TNumericLimits<float>::Max();
	for (int32 I = 0; I < 4; ++I)
	{
		if (!C->FirstHit(Prev + Offs[I], Seg, (ReachCm + DepthCm) / RD_M + 0.05f, Mine, RimHit[I])) continue;
		ARobotPawn* R = Cast<ARobotPawn>(RimHit[I].GetActor());
		if (!Hostile(R)) continue;
		RimRobot[I] = R;
		const float Cm = float(FVector::Dist(Prev + Offs[I], RimHit[I].ImpactPoint));
		if (Cm < NearestCm) { NearestCm = Cm; Nearest = I; }
	}
	if (!Target)
	{
		if (Nearest == INDEX_NONE) return false; // a clean miss
		Target = RimRobot[Nearest];
	}
	int32 Hits = bHit ? 1 : 0;
	FVector Missed = FVector::ZeroVector;
	for (int32 I = 0; I < 4; ++I)
	{
		if (RimRobot[I] == Target) ++Hits;
		else Missed += Offs[I];
	}
	const RobotPlasma::FSplit Parts = RobotPlasma::Split(Hits);
	if (!Parts.bGraze) return false;
	if (!bHit) { Hit = RimHit[Nearest]; bHit = true; } // the part that touched lands where the rim met the robot
	// the rest leaves on the side that found nothing, turned a little away from the robot
	FVector Away = Missed.GetSafeNormal();
	if (Away.IsNearlyZero()) Away = FVector::VectorPlaneProject(FVector(Hit.ImpactNormal), Seg).GetSafeNormal();
	if (Away.IsNearlyZero()) Away = Up;
	const FVector OnLine = Prev + Seg * FMath::Max(0., FVector::DotProduct(FVector(Hit.ImpactPoint) - Prev, Seg) - 5.);
	SprayFrom = OnLine + Away * RimCm;
	SprayDir = (Seg + Away * 0.16f + FMath::VRand() * 0.04f).GetSafeNormal();
	Stuck = Parts.Stuck; Carried = Parts.Carried;
	return true;
}

void ARobotProjectile::Finish()
{
	FRobotNetMute Local;
	if (Shot.Def.Kind == TEXT("flame"))
	{
		// where the burning fuel ends up it sets light to trees (the server decides; clients are told)
		if (!bCosmetic) FRobotGround::Heat(GetActorLocation(), 2.5f, 0.03f * (1.f + 0.25f * Shot.Def.FuseTier));
		if (FMath::FRand() < 0.35f) FRobotFx::FireSmoke(this, GetActorLocation(), 1.6f, 1.6f, 0.9f, FVector(0, 0, 1.5f), 0.6f);
	}
	Destroy();
}

void ARobotProjectile::Tick(float Dt)
{
	Super::Tick(Dt);
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!C) { Destroy(); return; }
	const FRobotGunCredit Mastery(ShotOwner.Get(), Shot); // what this round does counts for the gun that fired it
	const FWeaponDef& D = Shot.Def;
	if(!FRobotBallistics::Unlimited(D))Life-=Dt;
	if (FlightSound) FlightSound->SetWorldLocation(GetActorLocation());
	if (bKilled) { C->FxBlast(GetActorLocation(), 0.6f, FLinearColor(1.f, 0.7f, 0.3f)); Finish(); return; }

	const FVector Prev = GetActorLocation();
	if (bHoming) Steer(Dt);
	if (bCosmetic)
	{
		// an online client's copy: the same flight, no damage. It stops at the first thing in its way;
		// the server's impact effects arrive as events.
		if (D.bHunter && FRobotBallistics::Powered(D, FlightAge)) Vel = Vel.GetSafeNormal() * FMath::Min(78.f, Vel.Size() + 70.f * Dt);
		FVector ToM = Prev / RD_M; FRobotBallistics::Advance(D, FlightAge, Dt, ToM, Vel); FlightAge += Dt;
		const FVector To = ToM * RD_M;
		FVector S = To - Prev;
		const float L = S.Size();
		S /= FMath::Max(L, 0.001f);
		FHitResult H;
		bool Contact=!To.ContainsNaN() && Life>0.f && !FRobotBallistics::OutsideScene(this,To,Vel,bHoming) && C->FirstHit(Prev,S,L/RD_M+.05f,ShotOwner.Get(),H);
		// An enemy field soaks a round whose kind does not burn through (a flame does): the copy stops on the field, as the
		// server's round does, instead of flying on to the armour inside it. The field's flash comes as an event.
		const float* FieldPass = URobotDuelDataSubsystem::D(this).Rules.Shield.Pass.Find(D.Kind);
		if (!Shot.bPastShield && !To.ContainsNaN() && (!FieldPass || *FieldPass <= 0.f || D.IsSplashy() || D.bHunter))
		{
			const FVector End = Contact ? FVector(H.ImpactPoint) : To;
			float Best = 2.f;
			for (ARobotPawn* T : C->AllRobots())
			{
				if (!T || T->bDead || T == ShotOwner.Get() || URobotCombatSubsystem::Friendly(T, ShotOwner.Get())) continue;
				const URobotModuleComponent* MC = URobotModuleComponent::Of(T);
				float Tt = 0.f;
				if (MC && MC->ShieldUp() && MC->ShieldSegment(Prev, End, Tt) && Tt < Best) Best = Tt;
			}
			if (Best <= 1.f) { H.ImpactPoint = Prev + (End - Prev) * Best; Contact = true; }
		}
		if(Contact)ContactTrace(this,Prev,H.ImpactPoint,StreakTh,TracerCol);
		if (To.ContainsNaN() || Life <= 0.f || FRobotBallistics::OutsideScene(this, To, Vel, bHoming) || Contact)
		{
			if (D.Kind == TEXT("flame") && FMath::FRand() < 0.35f) FRobotFx::FireSmoke(this, GetActorLocation(), 1.6f, 1.6f, 0.9f, FVector(0, 0, 1.5f), 0.6f);
			Destroy();
			return;
		}
		SetActorLocation(To);
		if (!Vel.IsNearlyZero()) SetActorRotation(Vel.Rotation());
		TickLook(Dt);
		return;
	}
	if (D.bHunter && FRobotBallistics::Powered(D,FlightAge))
	{
		const FSuperDef* H = URobotDuelDataSubsystem::D(this).Supers.Find(TEXT("hunter"));
		const float Top = H ? H->Speed1 : 78.f;
		const float Sp = FMath::Min(Top, Vel.Size() + 70.f * Dt);
		Vel = Vel.GetSafeNormal() * Sp;
	}
	FVector NextM=Prev/RD_M;FRobotBallistics::Advance(D,FlightAge,Dt,NextM,Vel);FlightAge+=Dt;
	const FVector Next=NextM*RD_M;
	if(Next.ContainsNaN() || FRobotBallistics::OutsideScene(this,Next,Vel,bHoming)){Finish();return;}
	FVector Seg = Next - Prev;
	const float Len = Seg.Size();
	Seg /= FMath::Max(Len, 0.001f);

	FHitResult Hit;
	bool bHit = C->FirstHit(Prev, Seg, Len / RD_M + 0.05f, ShotOwner.Get(), Hit);
	PathDistanceM+=FVector::Dist(Prev,bHit?FVector(Hit.ImpactPoint):Next)/RD_M;
	RobotPerception::NoteNearMiss(ShotOwner.Get(), Prev, bHit ? FVector(Hit.ImpactPoint) : Next); // a tracer past a robot shows where it came from
	if (!bHit && (D.Kind == TEXT("rocket") || D.Kind == TEXT("shell") || D.Kind == TEXT("plasma")))
		RobotPerception::NoteIncomingRound(ShotOwner.Get(), Next, Vel, Warned); // a rocket or a shell seen coming leads back to its launcher
	const float VelocityRatio=FMath::Clamp(float(Vel.Size())/FMath::Max(1.f,D.Speed),0.f,1.5f);
	const float MotionEnergy=VelocityRatio*VelocityRatio;
	const float ThermalEnergy=D.Kind==TEXT("plasma")?FRobotBallistics::EnergyEfficiency(D,PathDistanceM):1.f;
	const float DirectEfficiency=D.Kind==TEXT("bullet") || D.Kind==TEXT("shell") || D.Kind==TEXT("rocket")?MotionEnergy:ThermalEnergy;
	FRobotShot Delivered=Shot;Delivered.Pen*=D.Kind==TEXT("plasma")?FMath::Sqrt(ThermalEnergy):VelocityRatio;
	if(D.Kind==TEXT("plasma")){Delivered.Def.Burn.Dps*=ThermalEnergy;Delivered.Def.Incend.Dps*=ThermalEnergy;}
	Delivered.Def.Speed=Vel.Size();

	// energy shields: the round meets the field before it reaches the armour
	if (!Shot.bPastShield)
	{
		const FVector End = bHit ? FVector(Hit.ImpactPoint) : Next;
		URobotModuleComponent* Field = nullptr;
		float Best = 2.f;
		for (ARobotPawn* T : C->AllRobots())
		{
			if (T->bDead || URobotCombatSubsystem::Friendly(T, ShotOwner.Get()) || T == ShotOwner.Get()) continue;
			URobotModuleComponent* MC = URobotModuleComponent::Of(T);
			float Tt = 0.f;
			if (MC && MC->ShieldUp() && MC->ShieldSegment(Prev, End, Tt) && Tt < Best) { Best = Tt; Field = MC; }
		}
		if (Field)
		{
			ARobotPawn* FiringRobot = ShotOwner.Get();
			const FVector Sp = Prev + (End - Prev) * Best;
			const float Dmg=Shot.Damage*DmgMult*(D.IsSplashy()?ThermalEnergy:DirectEfficiency);
			if (D.IsSplashy() || D.bHunter)
			{
				// it goes off on the field: the blast is soaked from outside
				FRobotBlastHit BH;
				BH.Normal = (Sp - Field->ShieldCentre()).GetSafeNormal();
				BH.Dir = Seg;
				BH.Surface = ERobotBlastSurface::Air;
				BH.Point = Sp; BH.bHasPoint = true;
				C->Explode(Sp + BH.Normal * 8.f, FMath::Max(D.Splash, 1.5f), Dmg, Shot.Pen, D.Impulse, FiringRobot, D.Blast, &BH, nullptr, FRobotSound::GunFamily(D));
				Finish();
				return;
			}
			ContactTrace(this,Prev,Sp,StreakTh,TracerCol);
			const float Pass = Field->ShieldHit(FiringRobot, D.Kind, Sp, Dmg);
			if (Pass > 0.5f)
			{
				// flames pass, and an overflow keeps going through a field that just gave out
				DmgMult *= Pass / FMath::Max(Dmg, 0.01f);
				Shot.bPastShield = true;
				SetActorLocation(Sp + Seg * 5.f);
				TickLook(Dt);
				return;
			}
			Finish();
			return;
		}
	}
	// A plasma bolt has a width. One that only clips a robot leaves that share of itself on it; the rest is
	// thrown on as a loose spray, a real round of its own (so the server alone decides what it then hits).
	float Stuck = 1.f, Carried = 0.f;
	FVector SprayFrom = FVector::ZeroVector, SprayDir = Seg;
	const bool bGraze = D.Kind == TEXT("plasma") && !Shot.bSpray && Graze(C, Prev, Seg, Len, bHit, Hit, Stuck, Carried, SprayFrom, SprayDir);
	if (bHit || Life <= 0.f)
	{
		if(bHit)ContactTrace(this,Prev,Hit.ImpactPoint,StreakTh,TracerCol);
		ARobotPawn* FiringRobot = ShotOwner.Get();
		const float Dmg=Shot.Damage*DmgMult*ThermalEnergy*Stuck;
		const float DirectDmg=Shot.Damage*DmgMult*DirectEfficiency*Stuck;
		const float SplashM=D.Splash*FMath::Sqrt(Stuck);
		if (bHit)
		{
			ARobotPawn* HitRobot = Cast<ARobotPawn>(Hit.GetActor());
			if (D.bHunter && HitRobot)
			{
				// hunter missile: punches in, then a delayed blast inside the part it hit
				const FSuperDef* H = URobotDuelDataSubsystem::D(this).Supers.Find(TEXT("hunter"));
				const FImpactResult Penetrator = C->Impact(FiringRobot, Delivered, Hit, Seg, DirectDmg, true, 9);
				if (!Penetrator.bPenetrated)
				{
					FRobotBlastHit BH; BH.Normal = Hit.ImpactNormal; BH.Dir = Seg; BH.Surface = ERobotBlastSurface::Metal;
					BH.Point = Hit.ImpactPoint; BH.bHasPoint = true;
					C->Explode(Hit.ImpactPoint + Hit.ImpactNormal * 8.f, FMath::Max(D.Splash, 1.5f), Dmg * 0.6f, Shot.Pen, D.Impulse, FiringRobot, D.Blast, &BH, &Hit, FRobotSound::GunFamily(D));
					Finish(); return;
				}
				C->FxFlash(Hit.ImpactPoint, FLinearColor(0.8f, 0.94f, 1.f), 9.f, 16.f);
				C->Shake = FMath::Max(C->Shake, 0.6f);
				const FHitZoneRef* Z = HitRobot->ZoneOf(Hit.GetComponent());
				const FName Key = Z ? Z->Zone : FName(TEXT("torso"));
				const float Inner = (H ? H->Inner : 70.f)*Dmg/FMath::Max(1.f,D.Damage);
				TWeakObjectPtr<ARobotPawn> WT = HitRobot, WO = FiringRobot;
				C->Later(0.14f, [C, WT, WO, Key, Inner]()
				{
					ARobotPawn* T = WT.Get();
					const FRobotPart* P = T ? T->Part(Key) : nullptr;
					if (!T || T->bDead || !P || P->bDetached) return;
					const FVector Pp = T->PartPos(Key);
					C->FxBlast(Pp, 0.9f, FLinearColor(1.f, 0.6f, 0.2f));
					FArmorResult Ign;
					C->DamagePart(T, Key, Inner, 999.f, -1.f, WO.Get(), &Pp, false, Ign);
				});
				Finish();
				return;
			}
			FImpactResult Res;
			if (HitRobot && !D.IsSplashy()) Res = C->Impact(FiringRobot, Delivered, Hit, Seg, DirectDmg, false, Bounces);
			if (Res.bRic) { Bounce(Hit, Seg, Res.Normal); return; }
			if (D.IsSplashy())
			{
				// HE contact fuze: the casing/contact contribution is a small fraction,
				// followed by one radial pressure/fragment event. These are bounded gameplay
				// fractions, not a claim that the warhead is a shaped charge or an SI solver.
				FRobotShot ContactShot = Delivered;
				ContactShot.Def.Ric = 0.f; // an armed contact fuze detonates instead of bouncing intact
				ContactShot.Def.Impulse *= 0.2f * Stuck;
				ContactShot.Pen *= 0.65f;
				C->Impact(FiringRobot, ContactShot, Hit, Seg, DirectDmg * 0.25f, true, Bounces);
				const FVector Bp = Hit.ImpactPoint + Hit.ImpactNormal.GetSafeNormal() * 8.f;
				FRobotBlastHit BH; // the blast takes its shape from what the round struck
				BH.Normal = Hit.ImpactNormal;
				BH.Dir = Seg.GetSafeNormal();
				BH.Point = Hit.ImpactPoint; BH.bHasPoint = true;
				const bool bMetal = HitRobot || Cast<ARobotBarrel>(Hit.GetActor()) || (Hit.GetComponent() && Hit.GetComponent()->ComponentHasTag(TEXT("Metal")));
				BH.Surface = bMetal ? ERobotBlastSurface::Metal : Hit.ImpactNormal.Z > 0.7f ? ERobotBlastSurface::Ground : ERobotBlastSurface::Wall;
				C->Explode(Bp, SplashM, Dmg, Shot.Pen, D.Impulse * 0.8f * Stuck, FiringRobot, D.Blast, &BH, &Hit, FRobotSound::GunFamily(D));
				FRobotWeaponFx::Blast(this, D, Bp, SplashM, BH.Normal, BH.Surface == ERobotBlastSurface::Ground);
				if (D.Kind == TEXT("plasma"))
				{
					// it lands as a hot, thick mass: a splash, a few heavy drops, a print that cools from orange to red
					FRobotPlasmaFx::Splat(this, URobotDuelDataSubsystem::HexColor(D.Col, FLinearColor(0.5f, 0.9f, 1.f)), FMath::Max(0.05f, D.Size), Hit, Seg, Stuck, HitRobot != nullptr);
					if (bGraze && Carried > 0.f)
					{
						// The part that missed. Its sheath is broken, so it is slower, cools within a few metres
						// and bites less deep, but it still burns whatever stands behind, or marks the wall there.
						FRobotShot Spray = Shot;
						Spray.bSpray = true; Spray.bNoMods = true; Spray.bPastShield = false;
						Spray.Damage = Spray.Def.Damage = Shot.Damage * DmgMult * ThermalEnergy * Carried;
						Spray.Pen *= 0.5f;
						Spray.Def.Size = FMath::Max(0.08f, D.Size * FMath::Pow(Carried, 1.f / 3.f));
						Spray.Def.Splash = D.Splash * FMath::Sqrt(Carried);
						Spray.Def.Impulse *= Carried;
						Spray.Def.Incend.Chance *= Carried;
						Spray.Def.bGuided = false;
						Spray.Def.Speed = FMath::Max(8.f, float(Vel.Size()) * 0.6f);
						Spray.Def.Range = FMath::Clamp(D.Range * 0.2f, 6.f, 14.f);
						if (ARobotProjectile* Loose = C->SpawnProjectile(FiringRobot, Spray, SprayFrom, SprayDir))
							Loose->Life = Loose->MaxLife = 2.f * Spray.Def.Range / Spray.Def.Speed; // then it has cooled to nothing
					}
				}
				if (D.bHasCluster)
				{
					// Bomblets are actual finite-speed ballistic bodies. Their own traces
					// decide which surface and normal they strike, including walls and cover.
					for (int32 i = 0; i < FMath::Clamp(D.Cluster.N, 0, 12); ++i)
					{
						FRobotShot Bomblet = Shot;
						Bomblet.PartLockSample = 0; // secondary fragments are not primary aiming samples
						Bomblet.WeaponKey = TEXT("cluster_bomblet"); Bomblet.bNoMods = true; Bomblet.bPastShield = false;
						Bomblet.Damage = Bomblet.Def.Damage = D.Cluster.Damage; Bomblet.Pen *= 0.5f;
						Bomblet.Def.Kind = TEXT("shell"); Bomblet.Def.Splash = D.Cluster.Splash;
						Bomblet.Def.bHasCluster = false; Bomblet.Def.bHunter = false; Bomblet.Def.bGuided = false;
						Bomblet.Def.bHasBurn = false; Bomblet.Def.bHasIncend = false;
						Bomblet.Def.Ric = 0.f; Bomblet.Def.Impulse = 10.f; Bomblet.Def.Drop = 1.f;
						Bomblet.Def.Speed = FMath::FRandRange(7.f, 11.f); Bomblet.Def.Range = 18.f;
						const FVector Scatter = (BH.Normal + FMath::VRandCone(BH.Normal, FMath::DegreesToRadians(75.f)) * 1.5f + Seg * 0.15f).GetSafeNormal();
						C->SpawnProjectile(FiringRobot, Bomblet, Bp + BH.Normal * 12.f, Scatter);
					}
				}
			}
			else if (!HitRobot)
			{
				C->Impact(FiringRobot, Delivered, Hit, Seg, DirectDmg, false, Bounces);
			}
			// high-explosive bullets (Siege, Warhammer): the shell's filler bursts on the face after the hit
			if (!D.IsSplashy() && D.Splash > 0.f && D.Kind == TEXT("bullet"))
			{
				FRobotBlastHit BH;
				BH.Normal = Hit.ImpactNormal;
				BH.Dir = Seg.GetSafeNormal();
				BH.Surface = HitRobot || Cast<ARobotBarrel>(Hit.GetActor()) ? ERobotBlastSurface::Metal : Hit.ImpactNormal.Z > 0.7f ? ERobotBlastSurface::Ground : ERobotBlastSurface::Wall;
				const FVector Bp = Hit.ImpactPoint - Seg * 15.f;
				C->Explode(Bp, D.Splash, Dmg * 0.35f, Shot.Pen * 0.5f, D.Impulse * 0.5f, FiringRobot, TEXT("heavy"), &BH);
				FRobotWeaponFx::Blast(this, D, Bp, D.Splash, BH.Normal, BH.Surface == ERobotBlastSurface::Ground);
			}
		}
		else if (D.IsSplashy() && !Shot.bSpray) // a loose spray just cools and goes out
		{
			C->Explode(GetActorLocation(), D.Splash * 0.7f, Dmg * 0.5f, Shot.Pen, D.Impulse * 0.5f, FiringRobot, D.Blast, nullptr, nullptr, FRobotSound::GunFamily(D));
		}
		Finish();
		return;
	}
	// the village's trees feel the round go by
	if (FRobotGround::HasTerrain())
	{
		FRobotGround::AirPass(Prev, Next, FRobotGround::PassStrength(D));
		// a stream of fire through the boughs warms them on the way
		if (D.Kind == TEXT("flame") && (HeatIn -= Dt) <= 0.f) { HeatIn = 0.1f; FRobotGround::Heat(Next, 1.8f, 0.012f); }
	}
	SetActorLocation(Next);
	if (!Vel.IsNearlyZero()) SetActorRotation(Vel.Rotation());
	TickLook(Dt);
}
