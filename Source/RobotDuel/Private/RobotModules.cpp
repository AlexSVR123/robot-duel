#include "RobotModules.h"
#include "RobotHitFeedback.h"
#include "RobotBlastModel.h"

#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "RobotDuelData.h"
#include "RobotFx.h"
#include "RobotMuzzleFlash.h"
#include "RobotArt.h"
#include "RobotSound.h"
#include "RobotLocale.h"
#include "RobotAtmosphere.h"
#include "RobotWar.h"
#include "RobotNet.h"
#include "Net/UnrealNetwork.h"
#include "Components/SphereComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "CollisionQueryParams.h"
#include "HAL/IConsoleManager.h"

namespace
{
	float Rn(float A, float B) { return FMath::FRandRange(A, B); }
	float Gauss() { const float U = FMath::Max(1e-6f, FMath::FRand()), V = FMath::FRand(); return FMath::Sqrt(-2.f * FMath::Loge(U)) * FMath::Cos(2.f * PI * V); }
	FString Fmt0(float V) { return FString::Printf(TEXT("%d"), FMath::RoundToInt(V)); }
	const FLinearColor ColShield(0.56f, 0.91f, 1.f);
	const FLinearColor ColHeal(0.49f, 1.f, 0.63f);
	const FLinearColor ColPd(1.f, 0.89f, 0.54f);

	/** Glow colour of a robot's field (the prototype used the palette's glow colour). */
	FLinearColor FieldColor(const ARobotPawn* R) { return R && R->Team != 0 ? FLinearColor(1.f, 0.82f, 0.48f) : FLinearColor(0.5f, 0.9f, 1.f); }

	/** Orbit radius round the enemy (m) for each armed drone. */
	float OrbitOf(ERobotDroneKind K) { return K == ERobotDroneKind::Laser ? 16.f : K == ERobotDroneKind::Rocket ? 19.f : 10.f; }

	UStaticMeshComponent* AddPiece(AActor* A, USceneComponent* Parent, UStaticMesh* Mesh, const FVector& LocCm, const FVector& ScaleM, const FLinearColor& Col, const FRotator& Rot = FRotator::ZeroRotator, bool bGlow = false)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(A);
		C->SetupAttachment(Parent);
		C->SetStaticMesh(Mesh);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetGenerateOverlapEvents(false);
		C->SetRelativeLocation(LocCm);
		C->SetRelativeRotation(Rot);
		C->SetRelativeScale3D(ScaleM);
		if (bGlow && FRobotArt::FxAddMaterial())
		{
			C->SetMaterial(0, FRobotArt::FxAdd(A));
			C->SetCustomPrimitiveDataVector4(0, FVector4(Col.R * 4.f, Col.G * 4.f, Col.B * 4.f, 1.f));
			C->SetCastShadow(false);
		}
		else C->SetMaterial(0, FRobotShapes::Tinted(A, Col));
		C->RegisterComponent();
		return C;
	}

	const FRulesDef& RulesOf(const UObject* W) { return URobotDuelDataSubsystem::D(W).Rules; }

	TAutoConsoleVariable<int32> CVarDroneArmor(TEXT("rd.DroneArmor"), 1,
		TEXT("Drone armour (rules.droneArmor): 1 on; 0 off, drones keep their authored hit points and ignore the robot's defensive modules (for A/B bot matches)."));

	TAutoConsoleVariable<int32> CVarShieldField(TEXT("rd.ShieldField"), 1,
		TEXT("Energy shield look: 1 the faint blue honeycomb that lights up where it is struck (needs the generated M_RD_ShieldFieldV1); 0 the old glowing ellipsoid, for before/after pictures."));

	int32 BestTierOf(const ARobotPawn* R)
	{
		int32 Best = 0;
		if (R) for (const FRobotWeapon& W : R->Weapons) Best = FMath::Max(Best, W.Fit.Def.FuseTier);
		return Best;
	}
}

// ================================================================== drone

ARobotDrone::ARobotDrone()
{
	PrimaryActorTick.bCanEverTick = true;
	Collision = CreateDefaultSubobject<USphereComponent>(TEXT("Collision"));
	Collision->InitSphereRadius(45.f);
	Collision->SetCollisionObjectType(ECC_WorldDynamic);
	Collision->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Collision->SetCollisionResponseToAllChannels(ECR_Ignore);
	Collision->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block); // shots (line traces) can hit it
	Collision->SetGenerateOverlapEvents(false);
	RootComponent = Collision;
	Look = CreateDefaultSubobject<USceneComponent>(TEXT("Look"));
	Look->SetupAttachment(Collision);
	// online: the server flies it; clients get its kind and owner once and a compact position 30 times a second
	bReplicates = true;
	SetReplicatingMovement(false);
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(30.f);
	SetMinNetUpdateFrequency(10.f);
}

void ARobotDrone::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(ARobotDrone, RepKind, COND_InitialOnly);
	DOREPLIFETIME(ARobotDrone, RepRobot);
	DOREPLIFETIME(ARobotDrone, RepLoc);
	DOREPLIFETIME(ARobotDrone, RepYaw);
	DOREPLIFETIME(ARobotDrone, RepHp);
}

void ARobotDrone::OnRep_DroneInfo()
{
	Kind = ERobotDroneKind(RepKind);
	if (!bNetLook)
	{
		bNetLook = true;
		if (Kind == ERobotDroneKind::Kamikaze) Collision->SetSphereRadius(35.f);
		Phase = Rn(0.f, 6.28f);
		BuildLook();
		if (!RepLoc.IsZero()) SetActorLocation(RepLoc);
		if (URobotModulesSubsystem* S = URobotModulesSubsystem::Get(this)) S->AddDrone(this);
	}
	if (RepRobot && !bNetJoined)
	{
		// the owner robot's client copy lists it (the HUD counts drones from there)
		bNetJoined = true;
		Robot = RepRobot;
		if (URobotModuleComponent* MC = URobotModuleComponent::Of(RepRobot)) MC->Drones.AddUnique(this);
	}
}

void ARobotDrone::NetClientTick(float Dt)
{
	if (!bNetLook) return;
	Dt = FMath::Min(Dt, 0.05f);
	const FVector Pos = GetActorLocation();
	// ease towards the last position the server sent (about one update behind, which hides the 30 Hz steps)
	const FVector To = FVector(RepLoc);
	const FVector Next = FVector::DistSquared(Pos, To) > FMath::Square(8.f * RD_M) ? To : FMath::VInterpTo(Pos, To, Dt, 14.f);
	Vel = Dt > 0.f ? (Next - Pos) / (Dt * RD_M) : FVector::ZeroVector;
	SetActorLocation(Next);
	Phase += Dt;
	const float Y = RepYaw / 256.f * 2.f * PI;
	Face = Next + FVector(FMath::Cos(Y), FMath::Sin(Y), 0.f) * 100.f;
	Sync(Dt);
	Face.Reset();
}

FString ARobotDrone::Label(ERobotDroneKind K)
{
	switch (K)
	{
	case ERobotDroneKind::Repair: return TEXT("Repair drone");
	case ERobotDroneKind::Patch: return TEXT("Patch drone");
	case ERobotDroneKind::Gun: return TEXT("Gun drone");
	case ERobotDroneKind::Laser: return TEXT("Laser drone");
	case ERobotDroneKind::Rocket: return TEXT("Rocket drone");
	default: return TEXT("Kamikaze drone");
	}
}

FLinearColor ARobotDrone::KindColor(ERobotDroneKind K)
{
	switch (K)
	{
	case ERobotDroneKind::Repair: return FLinearColor(0.42f, 1.f, 0.6f);
	case ERobotDroneKind::Patch: return FLinearColor(1.f, 0.88f, 0.54f);
	case ERobotDroneKind::Gun: return FLinearColor(1.f, 0.35f, 0.29f);
	case ERobotDroneKind::Laser: return FLinearColor(1.f, 0.29f, 0.69f);
	case ERobotDroneKind::Rocket: return FLinearColor(1.f, 0.7f, 0.35f);
	default: return FLinearColor(1.f, 0.6f, 0.23f);
	}
}

void ARobotDrone::Init(ARobotPawn* InRobot, ERobotDroneKind InKind, const FModuleMk& InM, int32 InIdx)
{
	Robot = InRobot;
	SetOwner(InRobot);
	Kind = InKind; M = InM; Idx = InIdx;
	RepKind = uint8(InKind); RepRobot = InRobot; RepLoc = GetActorLocation();
	// drone armour: as tough as its robot's best gun is strong (a tier III gun and MK levels make tougher drones)
	GearMult = GetWorld() && CVarDroneArmor.GetValueOnGameThread() != 0 ? GearScale(RulesOf(this).DroneArmor, InRobot) : 1.f;
	Hp = MaxHp = FMath::Max(1.f, M.Hp * GearMult);
	BornAt = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;
	RefreshGuard();
	Pool = M.Pool;
	Phase = Rn(0.f, 6.28f);
	Cd = Rn(0.6f, 1.4f);
	Yaw = InRobot ? InRobot->HullYaw : 0.f;
	Vel = FVector(Rn(-1.f, 1.f), Rn(-1.f, 1.f), 2.5f);
	if (Kind == ERobotDroneKind::Kamikaze) Collision->SetSphereRadius(35.f);
	BuildLook();
	if (URobotModulesSubsystem* S = URobotModulesSubsystem::Get(this)) S->AddDrone(this);
}

void ARobotDrone::BuildLook()
{
	const FLinearColor Body(0.16f, 0.18f, 0.2f), Metal(0.42f, 0.45f, 0.48f), Col = KindColor(Kind);
	if (Kind == ERobotDroneKind::Kamikaze)
	{
		// flying bomb: a stubby body along its flight path, warhead nose, tail fins and a burning motor
		AddPiece(this, Look, FRobotShapes::Cylinder(), FVector::ZeroVector, FVector(0.22f, 0.22f, 0.75f), Body, FRotator(90.f, 0.f, 0.f));
		AddPiece(this, Look, FRobotShapes::Sphere(), FVector(37.f, 0.f, 0.f), FVector(0.24f), Col);
		for (int32 k = 0; k < 4; ++k)
			AddPiece(this, Look, FRobotShapes::Cube(), FVector(-30.f, 0.f, 0.f), FVector(0.18f, 0.02f, 0.34f), Metal, FRotator(0.f, 0.f, 45.f + 90.f * k));
		AddPiece(this, Look, FRobotShapes::Sphere(), FVector(-42.f, 0.f, 0.f), FVector(0.16f), FLinearColor(1.f, 0.55f, 0.2f), FRotator::ZeroRotator, true);
	}
	else
	{
		// quadcopter: a flat hull, a band in the drone's colour, four arms with spinning blades
		AddPiece(this, Look, FRobotShapes::Sphere(), FVector::ZeroVector, FVector(0.5f, 0.5f, 0.2f), Body);
		AddPiece(this, Look, FRobotShapes::Cylinder(), FVector(0.f, 0.f, -2.f), FVector(0.44f, 0.44f, 0.05f), Col, FRotator::ZeroRotator, true);
		for (int32 k = 0; k < 4; ++k)
		{
			const float A = (45.f + 90.f * k) * PI / 180.f;
			const FVector Tip(FMath::Cos(A) * 32.f, FMath::Sin(A) * 32.f, 6.f);
			AddPiece(this, Look, FRobotShapes::Cube(), Tip * 0.5f, FVector(0.34f, 0.045f, 0.04f), Metal, FRotator(0.f, 45.f + 90.f * k, 0.f));
			AddPiece(this, Look, FRobotShapes::Cylinder(), Tip - FVector(0.f, 0.f, 3.f), FVector(0.06f, 0.06f, 0.06f), Body);
			USceneComponent* Hub = NewObject<USceneComponent>(this);
			Hub->SetupAttachment(Look);
			Hub->SetRelativeLocation(Tip + FVector(0.f, 0.f, 2.f));
			Hub->RegisterComponent();
			Rotors.Add(AddPiece(this, Hub, FRobotShapes::Cube(), FVector::ZeroVector, FVector(0.32f, 0.035f, 0.008f), FLinearColor(0.08f, 0.08f, 0.09f)));
			Rotors.Last()->SetRelativeRotation(FRotator(0.f, Rn(0.f, 180.f), 0.f));
		}
		if (IsArmed())
		{
			const bool bRocket = Kind == ERobotDroneKind::Rocket;
			AddPiece(this, Look, FRobotShapes::Cylinder(), FVector(20.f, 0.f, -12.f), bRocket ? FVector(0.14f, 0.14f, 0.3f) : FVector(0.05f, 0.05f, 0.36f), Metal, FRotator(90.f, 0.f, 0.f));
		}
		else
			AddPiece(this, Look, FRobotShapes::Sphere(), FVector(0.f, 0.f, -11.f), FVector(0.14f), Col, FRotator::ZeroRotator, true);
	}
	Light = NewObject<UPointLightComponent>(this);
	Light->SetupAttachment(Look);
	Light->SetIntensityUnits(ELightUnits::Unitless);
	Light->SetIntensity(Kind == ERobotDroneKind::Kamikaze ? 900.f : 450.f);
	Light->SetAttenuationRadius(260.f);
	Light->SetLightColor(Col);
	Light->SetCastShadows(false);
	Light->RegisterComponent();
}

FVector ARobotDrone::Home() const
{
	const ARobotPawn* O = Robot.Get();
	if (!O) return GetActorLocation();
	const float A = Phase * 0.7f + Idx * 2.1f + int32(Kind) * 1.3f;
	return O->TorsoPos() + FVector(FMath::Cos(A) * 2.8f, FMath::Sin(A) * 2.8f, 2.4f + FMath::Sin(Phase * 1.5f) * 0.25f) * RD_M;
}

void ARobotDrone::Steer(const FVector& Goal, float Speed, float Acc, float Dt)
{
	const FVector D = (Goal - GetActorLocation()) / RD_M;
	const float Dist = D.Size();
	const FVector Want = Dist > 1e-3f ? D * (FMath::Min(Speed, Dist * 2.5f) / Dist) : FVector::ZeroVector;
	FVector Dv = Want - Vel;
	const float L = Dv.Size(), Mx = Acc * Dt;
	if (L > Mx) Dv *= Mx / L;
	Vel += Dv;
}

void ARobotDrone::Tick(float Dt)
{
	Super::Tick(Dt);
	if (FRobotNet::IsClient(this)) { NetClientTick(Dt); return; }
	if (!bAlive) return;
	if (FRobotNet::IsOnline(this))
	{
		RepLoc = GetActorLocation();
		RepYaw = uint8(FMath::RoundToInt(FMath::Fmod(GetActorRotation().Yaw / 360.f + 2.f, 1.f) * 256.f) & 255);
		RepHp = uint8(FMath::Clamp(FMath::RoundToInt(Hp / FMath::Max(1.f, MaxHp) * 255.f), 0, 255));
	}
	ARobotPawn* O = Robot.Get();
	if (Kind != ERobotDroneKind::Kamikaze && (!O || O->bDead || O->IsOut())) { Kill(nullptr, true); return; } // falls with its robot
	if (!O) { Detonate(GetActorLocation()); return; }
	Dt = FMath::Min(Dt, 0.05f);
	// the drone's own field recharges after a quiet spell, like the robot's
	RefreshGuard();
	FieldIdle += Dt;
	if (FieldMax > 0.f && FieldIdle > FieldDelay) Guard.FieldHp = FMath::Min(FieldMax, Guard.FieldHp + FieldRegen * Dt);
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	URobotModuleComponent* MC = URobotModuleComponent::Of(O);
	ARobotPawn* En = O->Enemy.Get();
	const bool bFight = C && C->bFighting && !O->IsOut();
	Phase += Dt;
	Face.Reset();
	const FVector Pos = GetActorLocation();
	TOptional<FVector> Goal;
	float Speed = 9.f, Acc = 18.f;

	switch (Kind)
	{
	case ERobotDroneKind::Repair:
	case ERobotDroneKind::Patch:
	{
		const bool bPatch = Kind == ERobotDroneKind::Patch;
		if (bDocked)
		{
			USceneComponent* DC = DockComp.Get();
			if (!bFight || Pool <= 0.f || !MC || !MC->StillNeeds(TPart, TTile) || !DC || !DC->IsVisible())
			{
				bDocked = false; bHasTarget = false; Retarget = 0.f;
				Vel = FVector(Rn(-1.f, 1.f), Rn(-1.f, 1.f), 3.f);
			}
			else
			{
				SetActorLocation(DC->GetComponentTransform().TransformPosition(DockLocal));
				Vel = FVector::ZeroVector;
				Face = O->TorsoPos();
				Heal(GetActorLocation(), Dt, false);
				Sync(Dt);
				return;
			}
		}
		if (bFight && Pool > 0.f && MC)
		{
			Retarget -= Dt;
			if (Retarget <= 0.f || (bHasTarget && !MC->StillNeeds(TPart, TTile)))
			{
				bHasTarget = MC->RepairTarget(this, TPart, TTile);
				Retarget = 0.8f;
				bHasDock = false;
				if (bHasTarget && bPatch)
				{
					// where to land: a point on the part's outer face, kept in that mesh's space so it moves with it
					const FVector Tp = MC->TargetPos(TPart, TTile);
					FVector Out = Tp - O->TorsoPos(); Out.Z = 0.f;
					if (Out.SizeSquared() < 400.f) Out = FVector(FMath::Cos(O->TorsoYaw), FMath::Sin(O->TorsoYaw), 0.f);
					Out.Normalize();
					const FVector From = Tp + Out * 400.f + FVector(0.f, 0.f, 120.f);
					TArray<UPrimitiveComponent*> List;
					if (TTile != INDEX_NONE && O->Tiles.IsValidIndex(TTile) && O->Tiles[TTile].Mesh) List.Add(O->Tiles[TTile].Mesh);
					else if (const FRobotPart* P = O->Part(TPart)) for (UStaticMeshComponent* Mc : P->Meshes) if (Mc) List.Add(Mc);
					FHitResult Best; float Bd = 1e12f; UPrimitiveComponent* BestC = nullptr;
					for (UPrimitiveComponent* Pc : List)
					{
						FHitResult H;
						FCollisionQueryParams Q(SCENE_QUERY_STAT(RobotDock), true);
						if (Pc->LineTraceComponent(H, From, Tp + (Tp - From) * 0.2f, Q) && H.Distance < Bd) { Bd = H.Distance; Best = H; BestC = Pc; }
					}
					USceneComponent* DC = BestC ? BestC : MC->TargetComp(TPart, TTile);
					if (DC)
					{
						const FVector P = BestC ? FVector(Best.ImpactPoint) + Best.ImpactNormal * 22.f : Tp + Out * 60.f;
						DockComp = DC;
						DockLocal = DC->GetComponentTransform().InverseTransformPosition(P);
						bHasDock = true;
					}
				}
			}
		}
		else bHasTarget = false;
		if (bHasTarget && MC)
		{
			const FVector Tp = MC->TargetPos(TPart, TTile);
			if (bPatch && bHasDock && DockComp.IsValid())
			{
				const FVector G = DockComp->GetComponentTransform().TransformPosition(DockLocal);
				Goal = G;
				if (FVector::Dist(Pos, G) < 50.f) { bDocked = true; FRobotSound::Play(this, TEXT("weld"), Pos, 0.5f, 45.f); }
				Speed = 11.f; Acc = 28.f;
			}
			else
			{
				FVector Out = Tp - O->TorsoPos(); Out.Z = 0.f;
				if (Out.SizeSquared() < 400.f) Out = FVector(FMath::Cos(O->TorsoYaw + 1.2f), FMath::Sin(O->TorsoYaw + 1.2f), 0.f);
				Out.Normalize();
				Goal = Tp + Out * 200.f + FVector(FMath::Cos(Phase * 1.7f) * 40.f, FMath::Sin(Phase * 1.7f) * 40.f, 140.f + FMath::Sin(Phase * 2.1f) * 30.f);
				Face = Tp;
				if (!bPatch && FVector::Dist(Pos, Tp) < M.Range * RD_M) Heal(Tp, Dt, true);
				Speed = 10.f; Acc = 22.f;
			}
		}
		else Goal = Home();
		break;
	}
	case ERobotDroneKind::Gun:
	case ERobotDroneKind::Laser:
	case ERobotDroneKind::Rocket:
	{
		// engage when the enemy is within reach of the owner (longer reach for laser and rocket drones)
		const float Od = En ? FVector::Dist(O->GetActorLocation(), En->GetActorLocation()) / RD_M : 1e9f;
		if (En && !En->IsOut()) bEngaged = Od < M.Range * (bEngaged ? 1.05f : 0.8f);
		if (bFight && En && !En->IsOut() && bEngaged && !En->bSafe)
		{
			const FVector Cc = En->TorsoPos();
			const float A = Phase * 0.5f * (Idx % 2 ? 1.f : -1.f) + Idx * 2.1f, Rr = OrbitOf(Kind);
			Goal = Cc + FVector(FMath::Cos(A) * Rr, FMath::Sin(A) * Rr, 3.f + Rr * 0.15f + FMath::Sin(Phase * 1.3f) * 0.6f) * RD_M;
			Face = Cc;
			Cd -= Dt;
			if (Cd <= 0.f)
			{
				Cd = Rn(0.85f, 1.15f) / FMath::Max(0.05f, M.Rate);
				FVector Dir = Cc + FVector(Gauss() * 0.5f, Gauss() * 0.5f, Gauss() * 0.4f - 0.3f) * RD_M - Pos;
				const float Dist = Dir.Size() / RD_M;
				Dir.Normalize();
				// hold fire when a wall or pillar is in the way
				FHitResult H;
				const bool bBlocked = C->FirstHit(Pos, Dir, FMath::Max(0.f, Dist - 1.5f), O, H) && !Cast<ARobotPawn>(H.GetActor()) && !Cast<ARobotDrone>(H.GetActor());
				if (Dist < M.Range && !bBlocked) FireAt(Dir, 1.6f);
			}
			Speed = FMath::Max(4.f, M.Speed); Acc = 20.f;
		}
		else Goal = Home();
		break;
	}
	case ERobotDroneKind::Kamikaze:
	{
		Life -= Dt;
		if (!En || En->bDead || O->bDead || Life <= 0.f) { Detonate(Pos); return; }
		const FVector Cc = En->TorsoPos();
		const float Dist = FVector::Dist(Cc, Pos) / RD_M;
		if (Dist < 1.6f) { Detonate(Pos); return; }
		Goal = Dist > 9.f ? Cc + FVector(0.f, 0.f, FMath::Min(6.f, Dist * 0.3f) * RD_M) : Cc;
		Speed = FMath::Max(6.f, M.Speed); Acc = 30.f;
		break;
	}
	}

	if (Goal.IsSet()) Steer(Goal.GetValue(), Speed, Acc, Dt);
	FVector Next = Pos + Vel * Dt * RD_M;
	UWorld* W = GetWorld();
	// stay above the floor and out of walls and pillars (static scenery only)
	FCollisionObjectQueryParams Static(ECC_WorldStatic);
	FCollisionQueryParams Q(SCENE_QUERY_STAT(RobotDrone), false);
	Q.AddIgnoredActor(this);
	FHitResult G;
	if (W->LineTraceSingleByObjectType(G, Next + FVector(0.f, 0.f, 100.f), Next - FVector(0.f, 0.f, 3000.f), Static, Q) && Next.Z < G.ImpactPoint.Z + 60.f)
	{
		Next.Z = G.ImpactPoint.Z + 60.f;
		if (Vel.Z < 0.f) Vel.Z = 0.f;
	}
	const FVector Step = Next - Pos;
	if (Step.SizeSquared() > 1.f)
	{
		const FVector Sd = Step.GetSafeNormal();
		if (Kind == ERobotDroneKind::Kamikaze)
		{
			// a flying bomb goes off on whatever it touches
			FHitResult H;
			if (C && C->FirstHit(Pos, Sd, Step.Size() / RD_M + 0.3f, O, H) && H.GetActor() != this) { Detonate(FVector(H.ImpactPoint)); return; }
		}
		else if (W->LineTraceSingleByObjectType(G, Pos, Next + Sd * 40.f, Static, Q))
		{
			const FVector N = G.ImpactNormal;
			Vel -= N * FMath::Min(0.f, FVector::DotProduct(Vel, N)); // slide along it
			Next = Pos + Vel * Dt * RD_M + N * 5.f;
		}
	}
	SetActorLocation(Next);
	Sync(Dt);
}

void ARobotDrone::FireAt(const FVector& Dir, float SpreadDeg)
{
	ARobotPawn* O = Robot.Get();
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!O || !C) return;
	FRobotShot Shot;
	Shot.bNoMods = true;
	Shot.Damage = M.Damage*ARobotWar::SpawnWeaponMultiplier(O);
	Shot.Pen = M.Pen;
	const FVector Mz = GetActorLocation() + Dir * 45.f;
	const float Rad = FMath::DegreesToRadians(SpreadDeg);
	if (Kind == ERobotDroneKind::Laser)
	{
		Shot.Def.Name = TEXT("Drone laser"); Shot.Def.Kind = TEXT("beam"); Shot.Def.Damage = M.Damage; Shot.Def.Pellets = 1;
		Shot.Def.Range = M.Range; Shot.Def.Pen = M.Pen; Shot.Def.Col = TEXT("#ff4ab0"); Shot.Def.BeamW = 0.05f;
		C->Hitscan(O, Shot, Mz, FMath::VRandCone(Dir, Rad * 0.5f));
		FRobotFx::Muzzle(this, Mz, Dir, KindColor(Kind), 0.65f, true); // a few rays, not a glowing ball (RobotMuzzleFlash.h)
		FRobotSound::Fire(this, Shot.Def, 0, Mz, this);
	}
	else if (Kind == ERobotDroneKind::Rocket)
	{
		Shot.WeaponKey = TEXT("drone_rocket");
		Shot.Def.Name = TEXT("Drone rocket"); Shot.Def.Kind = TEXT("rocket"); Shot.Def.Ric = 0.35f; Shot.Def.Damage = M.Damage; Shot.Def.Pellets = 1;
		Shot.Def.Speed = 44.f; Shot.Def.Drop = 0.04f; Shot.Def.Range = M.Range; Shot.Def.Impulse = 20.f; Shot.Def.Pen = M.Pen; Shot.Def.Splash = M.Splash;
		TWeakObjectPtr<ARobotDrone> WMe = this;
		for (int32 i = 0; i < FMath::Max(1, M.Salvo); ++i)
			C->Later(i * 0.15f, [C, WMe, Shot, Dir, Rad]()
			{
				ARobotDrone* Me = WMe.Get();
				ARobotPawn* Own = Me ? Me->Robot.Get() : nullptr;
				if (!Me || !Me->bAlive || !Own) return;
				const FVector P = Me->GetActorLocation() + Dir * 50.f;
				C->SpawnProjectile(Own, Shot, P, FMath::VRandCone(Dir, Rad * 1.5f));
				FRobotFx::Smoke(Me, P, 0.3f, 0.6f, 0.5f, FVector(0.f, 0.f, 0.3f));
				FRobotSound::Fire(Me, Shot.Def, 0, P, Me);
			});
	}
	else
	{
		Shot.Def = URobotDuelDataSubsystem::D(this).DroneGun;
		Shot.Def.Range = M.Range;
		Shot.Def.Damage = M.Damage;
		Shot.Def.Pen = M.Pen;
		C->SpawnProjectile(O, Shot, Mz, FMath::VRandCone(Dir, Rad));
		FRobotFx::Muzzle(this, Mz, Dir, FLinearColor(1.f, 0.81f, 0.48f), 0.65f, false); // a small torn flame, not a glowing ball
		FRobotSound::Fire(this, Shot.Def, 0, Mz, this);
	}
	O->Tally.Shots++;
}

void ARobotDrone::Heal(const FVector& Tp, float Dt, bool bBeam)
{
	ARobotPawn* O = Robot.Get();
	URobotModuleComponent* MC = URobotModuleComponent::Of(O);
	if (!MC || !bHasTarget) return;
	const float H = MC->Repair(TPart, TTile, FMath::Min(M.Rate * Dt, Pool));
	Pool -= H; HealAcc += H; HealT -= Dt;
	if (H <= 0.f) { Retarget = 0.f; return; }
	const FLinearColor Col = KindColor(Kind);
	if (bBeam)
	{
		BeamT -= Dt;
		if (BeamT <= 0.f)
		{
			BeamT = 0.05f;
			FRobotFx::Beam(this, GetActorLocation(), Tp, Col * 2.f, 0.06f, 0.07f, 1.f, false);
			if (ARobotFxHost* Fx = ARobotFxHost::Get(this))
			{
				FRobotParticle P;
				P.Pos = Tp; P.Vel = FVector(Rn(-1.f, 1.f), Rn(-1.f, 1.f), Rn(0.5f, 2.f));
				P.Size0 = FVector(0.08f); P.Size1 = FVector(0.02f);
				P.Color0 = Col * 3.f; P.Color1 = Col; P.Life = 0.3f;
				Fx->Spawn(P);
			}
		}
	}
	else if (FMath::FRand() < Dt * 30.f) FRobotFx::Sparks(this, GetActorLocation(), FLinearColor(1.f, 0.95f, 0.69f), 0.3f);
	ZapT -= Dt;
	if (ZapT <= 0.f) { ZapT = 0.35f; FRobotSound::Play(this, bBeam ? TEXT("repair_zap") : TEXT("weld"), GetActorLocation(), 0.35f, 40.f); }
	if (HealT <= 0.f)
	{
		HealT = 0.9f;
		if (HealAcc >= 1.f) if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this)) C->Float(Tp, TEXT("+") + Fmt0(HealAcc), ColHeal, 0.9f);
		HealAcc = 0.f;
	}
}

void ARobotDrone::Sync(float Dt)
{
	if (Kind == ERobotDroneKind::Kamikaze)
	{
		if (Vel.SizeSquared() > 0.01f) SetActorRotation(Vel.Rotation());
		return;
	}
	const float Hs = Vel.Size2D();
	TOptional<float> Want;
	if (Face.IsSet()) { const FVector D = Face.GetValue() - GetActorLocation(); Want = FMath::Atan2(D.Y, D.X); }
	else if (Hs > 0.6f) Want = FMath::Atan2(Vel.Y, Vel.X);
	if (Want.IsSet()) Yaw += FMath::Clamp(FMath::FindDeltaAngleRadians(Yaw, Want.GetValue()), -Dt * 6.f, Dt * 6.f);
	// lean into the direction of travel
	const float Lean = FMath::RadiansToDegrees(FMath::Clamp(Hs * 0.035f, 0.f, 0.3f));
	const FVector Fwd(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f), Right(-Fwd.Y, Fwd.X, 0.f);
	const FVector V2(Vel.X, Vel.Y, 0.f);
	const float Kf = Hs > 0.01f ? FVector::DotProduct(V2, Fwd) / Hs : 0.f, Kr = Hs > 0.01f ? FVector::DotProduct(V2, Right) / Hs : 0.f;
	SetActorRotation(FRotator(-Lean * Kf, FMath::RadiansToDegrees(Yaw), Lean * Kr));
	for (UStaticMeshComponent* R : Rotors) if (R) R->AddLocalRotation(FRotator(0.f, Dt * 2300.f, 0.f));
}

float ARobotDrone::GearScale(const FDroneArmorRules& A, int32 FuseTier, float DamageMult)
{
	const float TierF = A.TierHp.Num() ? A.TierHp[FMath::Clamp(FuseTier, 0, A.TierHp.Num() - 1)] : 1.f;
	const float LevelF = 1.f + FMath::Max(0.f, DamageMult - 1.f) * A.LevelFollow;
	return FMath::Clamp(TierF * LevelF, 1.f, FMath::Max(1.f, A.MaxScale));
}

float ARobotDrone::GearScale(const FDroneArmorRules& A, const ARobotPawn* Owner)
{
	float Best = 1.f;
	if (Owner)
		for (const FRobotWeapon& W : Owner->Weapons)
			Best = FMath::Max(Best, GearScale(A, W.Fit.Def.FuseTier, W.Fit.Def.Damage > 0.f ? W.Fit.Damage / W.Fit.Def.Damage : 1.f));
	return Best;
}

ARobotDrone::FHitSplit ARobotDrone::Filter(const FRulesDef& R, FGuard& G, const FString& HitKind, float Dmg, float Roll)
{
	FHitSplit Out;
	if (Dmg <= 0.f) return Out;
	// deflector coating: a bullet or rail round may glance off and only scrape the drone, as it does off a plate
	if (G.Glance > 0.f && (HitKind == TEXT("bullet") || HitKind == TEXT("rail")) && Roll < G.Glance)
	{
		Out.bGlance = true;
		Dmg *= FMath::Clamp(R.Ricochet.Scrape, 0.f, 1.f);
	}
	// reactive armour: one charge, blown by the first heavy hit
	if (G.Cut > 0.f && !G.bReactiveSpent && Dmg >= R.DroneArmor.ReactiveMin)
	{
		G.bReactiveSpent = Out.bReactive = true;
		Dmg *= 1.f - FMath::Clamp(G.Cut, 0.f, 1.f);
	}
	// the drone's field takes the hit first, with the robot field's rules: lasers and rails partly burn through, flames pass
	if (G.FieldHp > 0.f)
	{
		const float* Ps = R.Shield.Pass.Find(HitKind);
		const float* Dr = R.Shield.Drain.Find(HitKind);
		const float PassShare = FMath::Clamp(Ps ? *Ps : 0.f, 0.f, 1.f), Drain = (Dr && *Dr > 0.f) ? *Dr : 1.f;
		float Take = Dmg * (1.f - PassShare) * Drain, Pass = Dmg * PassShare;
		if (Take > G.FieldHp) { Pass += (Take - G.FieldHp) / Drain; Take = G.FieldHp; }
		G.FieldHp -= Take;
		Out.Field = Take;
		Dmg = Pass;
	}
	Out.Hull = Dmg;
	return Out;
}

void ARobotDrone::RefreshGuard()
{
	const ARobotPawn* O = Robot.Get();
	const FDroneArmorRules& A = RulesOf(this).DroneArmor;
	const bool bModules = O && CVarDroneArmor.GetValueOnGameThread() != 0 && (Kind != ERobotDroneKind::Kamikaze || A.bKamikazeModules);
	const FFittedModule* Deflector = bModules ? O->Stats.Mod(TEXT("deflector")) : nullptr;
	const FFittedModule* Reactive = bModules ? O->Stats.Mod(TEXT("reactiveArmor")) : nullptr;
	const FFittedModule* Shield = bModules ? O->Stats.Mod(TEXT("shield")) : nullptr;
	Guard.Glance = Deflector ? FMath::Clamp(Deflector->S.Ric * A.DeflectChance, 0.f, 0.9f) : 0.f;
	Guard.Cut = Reactive ? Reactive->S.Cut : 0.f;
	FieldMax = Shield ? FMath::Max(0.f, Shield->S.Hp * A.FieldShare) : 0.f;
	FieldRegen = Shield ? Shield->S.Regen * A.FieldShare : 0.f;
	FieldDelay = Shield ? Shield->S.Delay : 0.f;
	if (FieldMax > 0.f && !bFieldSet) { bFieldSet = true; Guard.FieldHp = FieldMax; } // a new field starts full
	Guard.FieldHp = FMath::Min(Guard.FieldHp, FieldMax);
}

void ARobotDrone::Hurt(float Dmg, ARobotPawn* Src, const FString& HitKind)
{
	if (!bAlive || Dmg <= 0.f) return;
	const ARobotPawn* O = Robot.Get();
	if (O && Src && Src->Team == O->Team) return;
	// The dome protects the drone's actual position, not its remote owner's
	// position. Attack drones outside it remain shootable while the owner shops.
	if(const auto* War=ARobotWar::Find(this))for(const auto& Shop:War->Shops)
		if(FVector2D::Distance(FVector2D(GetActorLocation()),Shop)<URobotDuelDataSubsystem::D(this).War.ShopRadius*RD_M)return;
	RefreshGuard();
	const FHitSplit H = Filter(RulesOf(this), Guard, HitKind, Dmg, FMath::FRand());
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	const FVector P = GetActorLocation();
	if (GetWorld() && FirstHurtAt < 0.f) FirstHurtAt = GetWorld()->GetTimeSeconds();
	if (H.Field > 0.f)
	{
		FieldIdle = 0.f;
		if (ARobotFxHost* Fx = ARobotFxHost::Get(this))
		{
			// a small ripple of the robot's field colour round the drone
			const FLinearColor G = FieldColor(O);
			FRobotParticle Sp;
			Sp.Look = ERobotFxLook::Ring; Sp.Shape = ERobotFxShape::Plane;
			Sp.Pos = P; Sp.Rot = FRotationMatrix::MakeFromZ(FVector(Rn(-1.f, 1.f), Rn(-1.f, 1.f), 1.f).GetSafeNormal()).ToQuat();
			Sp.Size0 = FVector(0.4f, 0.4f, 1.f); Sp.Size1 = FVector(1.2f, 1.2f, 1.f);
			Sp.Color0 = G * 4.f; Sp.Color1 = G * 0.4f; Sp.Life = 0.25f;
			Fx->Spawn(Sp);
		}
		FRobotSound::Play(this, TEXT("shield_hit"), P, FMath::Clamp(0.2f + H.Field / 40.f, 0.2f, 0.7f), 70.f);
		if (C && H.Field > 0.5f) C->Float(P, Fmt0(H.Field), ColShield, 0.7f);
	}
	if (H.bReactive)
	{
		FRobotFx::BlastAt(this, P, 0.3f, FLinearColor(1.f, 0.81f, 0.54f), nullptr);
		if (C) C->Float(P, TEXT("Reactive"), FLinearColor(1.f, 0.81f, 0.54f), 0.7f);
	}
	if (H.bGlance) FRobotFx::Sparks(this, P, FLinearColor(1.f, 0.9f, 0.7f), 0.4f);
	if (H.Hull <= 0.f) return;
	Hp -= H.Hull;
	if (C) C->Float(P, Fmt0(H.Hull), FLinearColor(0.9f, 0.94f, 1.f), 0.8f);
	if (Hp <= 0.f) { Hp = 0.f; Kill(Src); }
}

void ARobotDrone::Kill(ARobotPawn* Src, bool bQuiet)
{
	if (!bAlive) return;
	ARobotPawn* O = Robot.Get();
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (Src && Src != O) Src->Tally.Drones++;
	if (Src && Src != O && O && Kind != ERobotDroneKind::Kamikaze && GetWorld())
		if (URobotModulesSubsystem* S = URobotModulesSubsystem::Get(this))
		{
			// for the bot match balance counters: how long drones last against the enemy's gear
			const float Now = GetWorld()->GetTimeSeconds();
			URobotModulesSubsystem::FDroneDown Down;
			Down.Team = O->Team; Down.OwnerTier = BestTierOf(O); Down.KillerTier = BestTierOf(Src);
			Down.Life = Now - BornAt; Down.Ttk = FirstHurtAt >= 0.f ? Now - FirstHurtAt : 0.f; Down.MaxHp = MaxHp;
			if (S->Downs.Num() < 4096) S->Downs.Add(Down);
		}
	if (Kind == ERobotDroneKind::Kamikaze)
	{
		if (!bQuiet && C && O) C->Log(FString::Printf(TEXT("%s: kamikaze drone shot down"), *O->RobotName), O->TeamColor);
		Detonate(GetActorLocation(), 0.4f);
		return;
	}
	bAlive = false;
	const FVector P = GetActorLocation();
	FRobotFx::BlastAt(this, P, 0.55f, FLinearColor(1.f, 0.62f, 0.25f), nullptr);
	FRobotFx::Sparks(this, P, FLinearColor(1.f, 0.83f, 0.54f), 1.2f);
	FRobotSound::Play(this, TEXT("drone_down"), P, 0.8f, 90.f);
	if (!bQuiet && C && O) C->Log(FString::Printf(TEXT("%s: %s shot down"), *O->RobotName, *Label(Kind).ToLower()), O->TeamColor);
	Destroy();
}

void ARobotDrone::Detonate(const FVector& P, float Power)
{
	if (!bAlive) return;
	bAlive = false;
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
		C->Explode(P, M.Splash * (Power < 1.f ? 0.7f : 1.f), M.Damage * Power, M.Pen, 30.f * Power, Robot.Get());
	Destroy();
}

// ================================================================== module component

URobotModuleComponent::URobotModuleComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
}

URobotModuleComponent* URobotModuleComponent::Of(const AActor* A)
{
	return A ? A->FindComponentByClass<URobotModuleComponent>() : nullptr;
}

void URobotModuleComponent::Setup(ARobotPawn* InRobot)
{
	for(ARobotDrone* D:Drones)if(IsValid(D)){D->bAlive=false;D->Destroy();}Drones.Reset();RestoreSlots.Reset();DroneBuildProgress=0.f;bRebuildingDrone=false;
	bKz=bPd=bSmk=bShield=false;
	Robot = InRobot;
	if (!InRobot) return;
	for (const FFittedModule& F : InRobot->Stats.Modules) AddModule(F);
}

ARobotDrone* URobotModuleComponent::SpawnDrone(ERobotDroneKind K, const FModuleMk& Mk, int32 I)
{
	ARobotPawn* R = Robot.Get();
	if (!R || !GetWorld() || FRobotNet::IsClient(this)) return nullptr; // online clients get the server's drones
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const FVector At = R->TorsoPos() + FVector(Rn(-30.f, 30.f), Rn(-30.f, 30.f), 170.f);
	ARobotDrone* D = GetWorld()->SpawnActor<ARobotDrone>(ARobotDrone::StaticClass(), At, FRotator(0.f, FMath::RadiansToDegrees(R->HullYaw), 0.f), P);
	if (!D) return nullptr;
	D->Init(R, K, Mk, I);
	Drones.Add(D);
	if(K!=ERobotDroneKind::Kamikaze && !bRebuildingDrone){FRestoreSlot Slot;Slot.Kind=K;Slot.Mk=Mk;Slot.Index=I;Slot.Drone=D;RestoreSlots.Add(MoveTemp(Slot));}
	return D;
}

void URobotModuleComponent::AddModule(const FFittedModule& F)
{
	ARobotPawn* R = Robot.Get();
	if (!R) return;
	const FModuleMk& Mk = F.S;
	const FString& Id = F.Id;
	if (Id == TEXT("repairDrone")) SpawnDrone(ERobotDroneKind::Repair, Mk, 0);
	else if (Id == TEXT("patchDrone")) SpawnDrone(ERobotDroneKind::Patch, Mk, 0);
	else if (Id == TEXT("attackDrone") || Id == TEXT("laserDrone") || Id == TEXT("rocketDrone"))
	{
		const ERobotDroneKind K = Id == TEXT("attackDrone") ? ERobotDroneKind::Gun : Id == TEXT("laserDrone") ? ERobotDroneKind::Laser : ERobotDroneKind::Rocket;
		for (int32 i = 0; i < FMath::Max(1, Mk.Count); ++i) SpawnDrone(K, Mk, i);
	}
	else if (Id == TEXT("kamikaze")) { bKz = true; KzM = Mk; KzLeft = Mk.Stock; KzT = Rn(4.f, 6.f); }
	else if (Id == TEXT("pointDefense")) { bPd = true; PdM = Mk; PdCd = 0.5f; }
	else if (Id == TEXT("smokeLauncher")) { bSmk = true; SmkM = Mk; SmkCd = 4.f; SmkCore = -1.f; SmkT = 0.f; }
	else if (Id == TEXT("shield"))
	{
		bShield = true; bShieldUp = true; bBroken = false;
		ShieldM = Mk; ShieldHp = ShieldMax = FMath::Max(1.f, Mk.Hp); ShieldIdle = 9.f; ShieldBoot = 0.f;
		for (RobotShieldField::FRipple& Rp : ShieldRipples) Rp = RobotShieldField::FRipple();
		ShieldExitDir = FVector3f::ZeroVector; ShieldExitAge = RobotShieldField::ExitLife;
		// the visible field: a honeycomb shell round the whole robot, or the old glowing bubble (ShieldLook picks which);
		// skipped without the generated effect materials
		if (!ShieldMesh && (FRobotArt::FxAddMaterial() || FRobotArt::ShieldFieldMaterial()) && R->GetRootComponent())
		{
			ShieldMesh = NewObject<UStaticMeshComponent>(R, TEXT("ShieldField"));
			ShieldMesh->ComponentTags.Add(TEXT("RobotFx"));
			ShieldMesh->SetupAttachment(R->GetRootComponent());
			ShieldMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			ShieldMesh->SetCastShadow(false);
			ShieldMesh->SetBoundsScale(1.15f); // a dent and its ring move the shell a few centimetres
			bLookSet = false;
			UseShieldLook(false);
			ShieldMesh->RegisterComponent();
			ShieldMesh->SetRelativeLocation(FVector::ZeroVector);
		}
	}
}

void URobotModuleComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	for (ARobotDrone* D : Drones) if (IsValid(D)) D->Destroy();
	Drones.Reset();
	Super::EndPlay(Reason);
}

int32 URobotModuleComponent::LiveDrones() const
{
	int32 N = 0;
	for (const ARobotDrone* D : Drones) if (IsValid(D) && D->bAlive && D->Kind != ERobotDroneKind::Kamikaze) ++N;
	return N;
}

bool URobotModuleComponent::HasFixer() const
{
	for (const ARobotDrone* D : Drones) if (IsValid(D) && D->bAlive && D->IsFixer() && D->Pool > 1.f) return true;
	return false;
}

void URobotModuleComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(Dt, TickType, ThisTickFunction);
	ARobotPawn* R = Robot.Get();
	if (!R || R->Parts.Num() == 0) return;
	Dt = FMath::Min(Dt, 0.05f);
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	const bool bClient = FRobotNet::IsClient(this); // online client: the server runs the modules
	if (!bClient && C && C->bFighting && !R->IsOut()) TickFight(Dt);
	if (!bClient && ShieldUp() && R->IsOut()) CollapseShield();
	ShieldLook(Dt);
	Drones.RemoveAll([](const TObjectPtr<ARobotDrone>& D) { return !IsValid(D) || !D->bAlive; });
}

void URobotModuleComponent::TickFight(float Dt)
{
	ARobotPawn* R = Robot.Get();
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!R || !C) return;
	TickShield(Dt);
	TickDroneRebuild(Dt);
	ARobotPawn* En = R->Enemy.Get();
	const float EnDist = En ? FVector::Dist(R->GetActorLocation(), En->GetActorLocation()) / RD_M : 1e9f;

	// smoke launcher: fires when the core drops fast, or when badly hurt with the enemy close
	if (bSmk)
	{
		SmkCd -= Dt; SmkT -= Dt;
		const FRobotPart& T = R->Torso();
		if (SmkT <= 0.f) { SmkT = 1.5f; SmkDrop = SmkCore < 0.f ? 0.f : (SmkCore - T.Hp) / FMath::Max(1.f, T.MaxHp); SmkCore = T.Hp; }
		const bool bClose = En && !En->IsOut() && EnDist < 50.f, bHurt = T.Hp / FMath::Max(1.f, T.MaxHp) < 0.5f;
		if (SmkCd <= 0.f && bClose && !R->bSafe && (SmkDrop > 0.1f || (bHurt && FMath::FRand() < Dt)))
		{
			SmkCd = FMath::Max(1.f, SmkM.Cooldown); SmkDrop = 0.f;
			if (URobotModulesSubsystem* S = URobotModulesSubsystem::Get(this)) S->DeploySmoke(R, SmkM);
		}
	}

	// kamikaze drones: one every reload seconds while the enemy is within range
	if (bKz && KzLeft > 0 && En && !En->IsOut() && !R->bSafe)
	{
		KzT -= Dt;
		if (KzT <= 0.f)
		{
			if (EnDist < RulesOf(this).DroneEngage.Kamikaze)
			{
				if (ARobotDrone* D = SpawnDrone(ERobotDroneKind::Kamikaze, KzM, KzLeft))
				{
					D->Life = 12.f;
					D->Vel = FVector(FMath::Cos(R->TorsoYaw) * 3.f, FMath::Sin(R->TorsoYaw) * 3.f, 7.f);
					FRobotSound::Play(this, TEXT("launch"), D->GetActorLocation(), 0.8f, 80.f);
					FRobotFx::Smoke(this, D->GetActorLocation(), 0.5f, 0.8f, 0.5f, FVector(0.f, 0.f, 0.5f));
				}
				--KzLeft;
				KzT = FMath::Max(1.f, KzM.Reload);
				C->Log(FString::Printf(TEXT("%s launched a kamikaze drone"), *R->RobotName), R->TeamColor);
			}
			else KzT = 0.5f;
		}
	}

	if (bPd && !R->bSafe) PointDefence(Dt);
}

void URobotModuleComponent::PointDefence(float Dt)
{
	ARobotPawn* R = Robot.Get();
	if (!R) return;
	PdCd -= Dt;
	if (PdCd > 0.f) return;
	const FVector Head = R->TorsoPos() + FVector(0.f, 0.f, 150.f);
	float Bd = PdM.Range * RD_M;
	ARobotProjectile* BestP = nullptr;
	ARobotDrone* BestD = nullptr;
	for (TActorIterator<ARobotProjectile> It(GetWorld()); It; ++It)
	{
		ARobotProjectile* P = *It;
		const ARobotPawn* PO = P->ShotOwner.Get();
		if (!IsValid(P) || P->bKilled || !P->Shot.Def.IsSplashy() || P->Shot.Def.Kind == TEXT("plasma") || (PO && PO->Team == R->Team)) continue;
		const float D = FVector::Dist(P->GetActorLocation(), Head);
		if (D < Bd) { Bd = D; BestP = P; BestD = nullptr; }
	}
	if (URobotModulesSubsystem* S = URobotModulesSubsystem::Get(this))
		for (ARobotDrone* Dr : S->HostileDrones(R->Team))
		{
			const float D = FVector::Dist(Dr->GetActorLocation(), Head) - (Dr->Kind == ERobotDroneKind::Kamikaze ? 400.f : 0.f);
			if (D < Bd) { Bd = D; BestD = Dr; BestP = nullptr; }
		}
	if (!BestP && !BestD) { PdCd = 0.1f; return; }
	PdCd = 1.f / FMath::Max(0.1f, PdM.Rate);
	const FVector Tp = BestP ? BestP->GetActorLocation() : BestD->GetActorLocation();
	const FVector Mz = Head + (Tp - Head).GetSafeNormal() * 50.f;
	FRobotFx::Beam(this, Mz, Tp, ColPd * 3.f, 0.035f, 0.06f, 1.f, false);
	FRobotFx::Flash(this, Mz, ColPd, 0.4f, 2.f, false); // light only, and a few rays instead of a glowing ball
	RobotMuzzleFlash::Corona(this, Mz, (Tp - Head).GetSafeNormal(), ColPd, 0.15f, 4, 0.04f, 6.f);
	FRobotSound::Play(this, TEXT("pd_shot"), Head, 0.6f, 70.f);
	if (BestP)
	{
		if (FMath::FRand() < PdM.RocketChance * (BestP->Shot.Def.bHunter ? 0.25f : 1.f)) BestP->bKilled = true;
		else FRobotFx::Sparks(this, Tp, ColPd, 0.3f);
	}
	else BestD->Hurt(PdM.Damage, R, TEXT("bullet"));
}

// ------------------------------------------------------------------ energy shield

FVector URobotModuleComponent::ShieldCentre() const
{
	const ARobotPawn* R = Robot.Get();
	return R ? R->GetActorLocation() : FVector::ZeroVector;
}

FVector2D URobotModuleComponent::ShieldRadii() const
{
	const ARobotPawn* R = Robot.Get();
	if (!R || !R->Body) return FVector2D(300.f, 300.f);
	const FVector E = R->Body->GetUnscaledBoxExtent();
	return FVector2D(FMath::Max(E.X, E.Y) * 1.05f + 35.f, E.Z * 1.04f + 30.f);
}

bool URobotModuleComponent::ShieldSegment(const FVector& A, const FVector& B, float& OutT) const
{
	if (!ShieldUp()) return false;
	const FVector C = ShieldCentre();
	const FVector2D Rr = ShieldRadii();
	const FVector Sc(1.f / Rr.X, 1.f / Rr.X, 1.f / Rr.Y);
	const FVector Pa = (A - C) * Sc, D = (B - A) * Sc;
	const float Aa = FVector::DotProduct(D, D);
	const float Bb = FVector::DotProduct(Pa, D);
	const float Cc = FVector::DotProduct(Pa, Pa) - 1.f;
	if (Cc <= 0.f || Aa < 1e-8f) return false; // starts inside: the round is already through
	const float Disc = Bb * Bb - Aa * Cc;
	if (Disc < 0.f) return false;
	const float T = (-Bb - FMath::Sqrt(Disc)) / Aa;
	if (T < 0.f || T > 1.f) return false;
	OutT = T;
	return true;
}

float URobotModuleComponent::ShieldHit(ARobotPawn* Src, const FString& Kind, const FVector& Pt, float Dmg)
{
	ARobotPawn* R = Robot.Get();
	if (!R || R->bSafe || URobotCombatSubsystem::Friendly(R, Src)) return 0.f;
	const auto* War=ARobotWar::Find(this);const float SpawnScale=War?War->SpawnDamageTaken(R):1.f;
	if(SpawnScale==0.f)return 0.f;
	if (!ShieldUp()) return Dmg;
	Dmg*=SpawnScale;
	const FShieldRules& SR = RulesOf(this).Shield;
	const float* Ps = SR.Pass.Find(Kind);
	const float* Dr = SR.Drain.Find(Kind);
	const float PassShare = Ps ? *Ps : 0.f, Drain = (Dr && *Dr > 0.f) ? *Dr : 1.f;
	float Take = Dmg * (1.f - PassShare) * Drain, Pass = Dmg * PassShare;
	if (Take > ShieldHp) { Pass += (Take - ShieldHp) / Drain; Take = ShieldHp; }
	ShieldHp -= Take;
	ShieldIdle = 0.f;
	if (!bHexLook) ShieldGlow = FMath::Min(0.8f, ShieldGlow + 0.08f + Take / ShieldMax * 0.7f); // the honeycomb's glow: ShieldFlash
	R->Heat += Take * ShieldM.Heat; // soaking hits loads the reactor
	if (Src && Src != R) Src->Tally.Dmg += Take;
	URobotCombatSubsystem::CreditSupers(R, Src, Take);
	if(Take>0.f)FRobotHitFeedback::Confirm(Src,R,Take,true);
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (C && Take > 0.5f) C->Float(Pt, Fmt0(Take), FLinearColor(0.56f, 0.91f, 1.f), 0.85f);
	if (Take > 0.f)
	{
		// the field lights up where it was struck, on this machine and on every client (no sparks: nothing metal was hit)
		const float K = RobotShieldField::HitStrength(Take);
		ShieldFlash(Pt, K);
		if (FRobotNet::HasRemotes(this) && !FRobotNet::bReplaying)
			FRobotNet::Record(this, MoveTemp(FRobotNetEvent(ERobotNetEv::ShieldHit).SetSrc(FRobotNet::IdOf(R)).SetA(Pt).SetF(0, K)));
	}
	FRobotSound::Play(this, TEXT("shield_hit"), Pt, FMath::Clamp(0.3f + Take / 40.f, 0.3f, 1.f), 90.f);
	if (ShieldHp <= 0.01f) CollapseShield();
	// Downstream armor/body entry points apply the same resistance once. Return
	// its pre-resistance equivalent so shield overflow is not reduced twice.
	return Pass/SpawnScale;
}

void URobotModuleComponent::CollapseShield()
{
	ARobotPawn* R = Robot.Get();
	if (!R || !bShield || !bShieldUp) return;
	bShieldUp = false;
	ShieldHp = 0.f;
	ShieldReboot = ShieldM.Reboot;
	ShieldCollapse = RobotShieldField::CollapseTime; // the honeycomb flares and swells as it gives out
	const FVector C0 = ShieldCentre();
	const FVector2D Rr = ShieldRadii();
	const FLinearColor G = bHexLook ? RobotShieldField::Color() : FieldColor(R);
	if (ARobotFxHost* Fx = ARobotFxHost::Get(this))
		for (int32 i = 0; i < 34; ++i)
		{
			const FVector V = FVector(Rn(-1.f, 1.f), Rn(-1.f, 1.f), Rn(-0.6f, 1.f)).GetSafeNormal();
			FRobotParticle P;
			P.Pos = C0 + V * FVector(Rr.X, Rr.X, Rr.Y);
			P.Vel = V * Rn(2.f, 5.f);
			P.Size0 = FVector(Rn(0.15f, 0.35f)); P.Size1 = P.Size0 * 0.3f;
			P.Color0 = (i % 3 ? G : FLinearColor::White) * 4.f; P.Color1 = G;
			P.Life = Rn(0.3f, 0.6f);
			Fx->Spawn(P);
		}
	FRobotFx::Flash(this, C0, G, 3.f, 10.f);
	FRobotSound::Play(this, TEXT("shield_down"), C0, 1.f, 120.f);
	if (!R->bDead)
		if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this)) C->Log(FString::Printf(TEXT("%s: shield down, rebooting"), *R->RobotName), R->TeamColor);
}

void URobotModuleComponent::NetShield(float Hp, bool bUp, bool bBrokenNow)
{
	if (!bShield) return;
	if (bUp && !bShieldUp) ShieldBoot = 0.f;
	if (!bUp && !bBrokenNow && bShieldUp) ShieldCollapse = RobotShieldField::CollapseTime;
	if (Hp < ShieldHp - 0.5f && bUp) ShieldGlow = FMath::Min(1.f, ShieldGlow + (bHexLook ? 0.25f : 0.6f)); // it took a hit (its flash comes as an event)
	bShieldUp = bUp || bBrokenNow;
	bBroken = bBrokenNow;
	ShieldHp = Hp;
}

void URobotModuleComponent::TickShield(float Dt)
{
	if (!bShield) return;
	if (bShieldUp)
	{
		ShieldIdle += Dt;
		if (ShieldIdle > ShieldM.Delay && ShieldHp < ShieldMax) ShieldHp = FMath::Min(ShieldMax, ShieldHp + ShieldM.Regen * Dt);
	}
	else
	{
		ShieldReboot -= Dt;
		if (ShieldReboot <= 0.f)
		{
			bShieldUp = true; ShieldHp = ShieldMax * 0.5f; ShieldBoot = 0.f; ShieldIdle = 0.f;
			FRobotSound::Play(this, TEXT("shield_up"), ShieldCentre(), 0.8f, 90.f);
		}
	}
}

void URobotModuleComponent::UseShieldLook(bool bHex)
{
	ARobotPawn* R = Robot.Get();
	if (!ShieldMesh || !R || (bLookSet && bHex == bHexLook)) return;
	bLookSet = true;
	bHexLook = bHex;
	if (bHex)
	{
		ShieldMesh->SetStaticMesh(RobotShieldField::Mesh());
		ShieldMesh->SetMaterial(0, FRobotArt::ShieldFieldMaterial());
	}
	else
	{
		ShieldMesh->SetStaticMesh(FRobotShapes::Sphere());
		ShieldMesh->SetMaterial(0, FRobotArt::FxAdd(R, NAME_None, false));
	}
}

void URobotModuleComponent::ShieldLook(float Dt)
{
	ARobotPawn* R = Robot.Get();
	if (!ShieldMesh || !R) return;
	const float LookDt = Dt * FMath::Max(0.f, ShieldLookRate);
	ShieldClock += LookDt;
	ShieldGlow = FMath::Max(0.f, ShieldGlow - LookDt * 2.5f);
	ShieldBoot = FMath::Min(1.f, ShieldBoot + LookDt * 1.4f);
	ShieldCollapse = FMath::Max(0.f, ShieldCollapse - LookDt);
	RobotShieldField::AgeRipples(MakeArrayView(ShieldRipples), LookDt);
	ShieldExitAge = FMath::Min(ShieldExitAge + LookDt, RobotShieldField::ExitLife);
	if (ShieldExitAge >= RobotShieldField::ExitLife) ShieldExitDir = FVector3f::ZeroVector;
	UseShieldLook(CVarShieldField.GetValueOnGameThread() != 0 && FRobotArt::ShieldFieldMaterial() && RobotShieldField::Mesh());
	const bool bUp = ShieldUp() && !R->bDead;
	const bool bVis = bUp || (bHexLook && ShieldCollapse > 0.f && !R->bDead);
	ShieldMesh->SetVisibility(bVis);
	if (!bVis) return;
	const float F = ShieldHp / FMath::Max(1.f, ShieldMax);
	const float Boot = 1.f - FMath::Square(1.f - ShieldBoot);
	const float Cloak = R->CloakT > 0.f ? 0.15f : 1.f;
	if (!bHexLook)
	{
		// the old look: one evenly glowing bubble, flickering when weak
		const float Flick = F < 0.3f ? (FMath::FRand() < 0.14f ? 0.08f : 0.7f + 0.3f * FMath::FRand()) : 0.93f + 0.07f * FMath::Sin(ShieldClock * 31.f);
		const float I = (0.03f + 0.045f * F + ShieldGlow * 0.45f) * Flick * Boot * Cloak;
		const FLinearColor G = FieldColor(R);
		ShieldMesh->SetCustomPrimitiveDataVector4(0, FVector4(G.R * I, G.G * I, G.B * I, 1.f));
		const FVector2D Rr = ShieldRadii() * FMath::Lerp(0.6f, 1.f, Boot);
		ShieldMesh->SetRelativeScale3D(FVector(Rr.X, Rr.X, Rr.Y) / 50.f); // the engine sphere is 100 cm across
		return;
	}
	// the honeycomb (RobotShieldField.h has the layout of the data): faint while idle, lit where it is struck
	float Alpha = Cloak * (0.96f + 0.04f * FMath::Sin(ShieldClock * 29.f));
	if (bUp && F < 0.3f && ShieldLookRate > 0.f) Alpha *= FMath::FRand() < 0.12f ? 0.35f : 0.75f + 0.25f * FMath::FRand(); // a weak field stutters
	float Pulse = FMath::Min(1.f, ShieldGlow);
	FVector2D Rr = ShieldRadii() * FMath::Lerp(0.92f, 1.f, Boot);
	if (!bUp)
	{
		// collapsing: every cell flares, the shell swells a little and is gone
		const float K = ShieldCollapse / RobotShieldField::CollapseTime;
		Alpha *= K; Pulse = 1.f; Rr *= 1.f + 0.08f * (1.f - K);
	}
	const FLinearColor Col = RobotShieldField::Color();
	ShieldMesh->SetCustomPrimitiveDataVector4(0, FVector4(Col.R, Col.G, Col.B, Alpha));
	ShieldMesh->SetCustomPrimitiveDataVector4(4, FVector4(bUp ? F : 0.f, ShieldClock, ShieldBoot, Pulse));
	for (int32 I = 0; I < RobotShieldField::MaxRipples; ++I)
	{
		const RobotShieldField::FRipple& Rp = ShieldRipples[I];
		const FVector3f D = Rp.IsLive() ? Rp.Dir * Rp.Strength : FVector3f::ZeroVector;
		ShieldMesh->SetCustomPrimitiveDataVector4(8 + 4 * I, FVector4(D.X, D.Y, D.Z, Rp.Age));
	}
	const FVector3f X = bUp ? ShieldExitDir : FVector3f::ZeroVector;
	ShieldMesh->SetCustomPrimitiveDataVector4(32, FVector4(X.X, X.Y, X.Z, ShieldExitAge));
	ShieldMesh->SetRelativeScale3D(FVector(Rr.X, Rr.X, Rr.Y) / RobotShieldField::MeshRadius);
}

void URobotModuleComponent::ShieldFlash(const FVector& WorldPt, float Strength)
{
	ARobotPawn* R = Robot.Get();
	if (!R || !bShield || Strength <= 0.f) return;
	if (ShieldMesh && bHexLook)
	{
		// into the shell's own space: the unit sphere the material works on
		const FVector Local = ShieldMesh->GetComponentTransform().InverseTransformPosition(WorldPt);
		RobotShieldField::AddRipple(MakeArrayView(ShieldRipples), FVector3f(Local.GetSafeNormal()), Strength);
		ShieldGlow = FMath::Min(1.f, ShieldGlow + 0.04f + 0.12f * Strength);
		return;
	}
	if (ARobotFxHost* Fx = ARobotFxHost::Get(this))
	{
		// the old look: a ripple on the field where it was struck, and a bright splash
		const FVector2D Rr = ShieldRadii();
		FVector N = WorldPt - ShieldCentre();
		N = FVector(N.X / (Rr.X * Rr.X), N.Y / (Rr.X * Rr.X), N.Z / (Rr.Y * Rr.Y)).GetSafeNormal();
		const FLinearColor G = FieldColor(R);
		const float K = FMath::Clamp(0.5f + (Strength - 0.35f) * 1.28f, 0.5f, 1.8f);
		FRobotParticle Ring;
		Ring.Look = ERobotFxLook::Ring; Ring.Shape = ERobotFxShape::Plane;
		Ring.Pos = WorldPt; Ring.Rot = FRotationMatrix::MakeFromZ(N).ToQuat();
		Ring.Size0 = FVector(0.3f * K, 0.3f * K, 1.f); Ring.Size1 = FVector(1.6f * K, 1.6f * K, 1.f);
		Ring.Color0 = G * 4.f; Ring.Color1 = G * 0.5f; Ring.Life = 0.35f;
		Fx->Spawn(Ring);
		FRobotParticle Sp;
		Sp.Pos = WorldPt; Sp.Size0 = FVector(0.5f + (Strength - 0.35f) * 0.64f); Sp.Size1 = Sp.Size0 * 1.4f;
		Sp.Color0 = FLinearColor(0.75f, 0.96f, 1.f) * 5.f; Sp.Color1 = G; Sp.Life = 0.18f;
		Fx->Spawn(Sp);
	}
}

bool URobotModuleComponent::ShieldExitPoint(const FVector& Muzzle, const FVector& Dir, FVector& Out) const
{
	if (!ShieldUp()) return false;
	const FVector C = ShieldCentre();
	const FVector2D Rr = ShieldRadii();
	const FVector Sc(1.f / Rr.X, 1.f / Rr.X, 1.f / Rr.Y);
	const FVector Pa = (Muzzle - C) * Sc, D = Dir.GetSafeNormal() * Sc;
	const float Aa = FVector::DotProduct(D, D);
	const float Bb = FVector::DotProduct(Pa, D);
	const float Cc = FVector::DotProduct(Pa, Pa) - 1.f;
	if (Cc >= 0.f || Aa < 1e-12f) return false; // the muzzle sticks out of the field: the round never crosses it
	const float T = (-Bb + FMath::Sqrt(Bb * Bb - Aa * Cc)) / Aa; // inside, so the far root is ahead and always real
	Out = Muzzle + Dir.GetSafeNormal() * T;
	return true;
}

void URobotModuleComponent::ShieldShotOut(const FVector& Muzzle, const FVector& Dir)
{
	ARobotPawn* R = Robot.Get();
	FVector Pt;
	if (!R || R->bDead || !ShieldExitPoint(Muzzle, Dir, Pt)) return;
	ShieldWindow(Pt);
	if (!FRobotNet::HasRemotes(this) || FRobotNet::bReplaying) return;
	// a burst keeps the window open: tell the clients at most every 60 ms (the window lives 130), or at once when the aim swings
	const UWorld* W = GetWorld();
	const double Now = W ? W->GetTimeSeconds() : 0.0;
	const FVector Dn = (Pt - ShieldCentre()).GetSafeNormal();
	if (Now - ShieldExitSentAt < 0.06 && FVector::DotProduct(Dn, ShieldExitSentDir) > 0.995f) return;
	ShieldExitSentAt = Now;
	ShieldExitSentDir = Dn;
	FRobotNet::Record(this, MoveTemp(FRobotNetEvent(ERobotNetEv::ShieldHit).SetSrc(FRobotNet::IdOf(R)).SetA(Pt).SetF(0, -1.f)));
}

void URobotModuleComponent::ShieldWindow(const FVector& WorldPt, float Age)
{
	if (!bShield || !ShieldMesh || !bHexLook) return; // the old ellipsoid shows nothing for it
	const FVector Local = ShieldMesh->GetComponentTransform().InverseTransformPosition(WorldPt);
	ShieldExitDir = RobotShieldField::CellCentre(FVector3f(Local.GetSafeNormal()));
	ShieldExitAge = FMath::Clamp(Age, 0.f, RobotShieldField::ExitLife);
}

float URobotModuleComponent::BlastThrough(const FVector& Pos, float RadiusM, float Dmg, ARobotPawn* Src)
{
	if (!ShieldUp() || RadiusM <= 0.f || Dmg <= 0.f) return 1.f;
	// a blast outside the field: the field takes it and only the overflow gets in
	const FVector C0 = ShieldCentre();
	const FVector2D Rr = ShieldRadii();
	const FVector L = Pos - C0;
	const FVector Ln(L.X / Rr.X, L.Y / Rr.X, L.Z / Rr.Y);
	const float Out = Ln.Size();
	const float GapM = (Out - 1.f) * Rr.X / RD_M;
	if (Out <= 0.92f || GapM >= FRobotBlastModel::Reach(RadiusM)) return 1.f;
	const float Need = Dmg * RulesOf(this).Shield.Splash * FRobotBlastModel::DamageScale(FMath::Max(0.f, GapM), RadiusM);
	if (Need <= 0.f) return 1.f;
	const FVector N = Ln.GetSafeNormal();
	const FVector Surf = C0 + FVector(N.X * Rr.X, N.Y * Rr.X, N.Z * Rr.Y);
	return ShieldHit(Src, TEXT("shell"), Surf, Need) / Need;
}

// ------------------------------------------------------------------ repairs

bool URobotModuleComponent::RepairTarget(const ARobotDrone* Self, FName& OutPart, int32& OutTile) const
{
	const ARobotPawn* R = Robot.Get();
	if (!R) return false;
	TSet<FName> TakenParts;
	TSet<int32> TakenTiles;
	for (const ARobotDrone* D : Drones)
		if (IsValid(D) && D != Self && D->bAlive && D->bHasTarget)
		{
			if (D->TTile != INDEX_NONE) TakenTiles.Add(D->TTile);
			else TakenParts.Add(D->TPart);
		}
	float Bs = 0.97f;
	bool bFound = false;
	for (const TPair<FName, FRobotPart>& KV : R->Parts)
	{
		const FRobotPart& P = KV.Value;
		if (!P.IsAlive() || P.bDestroyed || TakenParts.Contains(KV.Key) || P.Hp > P.MaxHp - 0.5f) continue;
		const float Sc = P.Hp / P.MaxHp - (P.Kind == ERobotPartKind::Torso || P.Kind == ERobotPartKind::Cockpit ? 0.12f : 0.f);
		if (Sc < Bs) { Bs = Sc; OutPart = KV.Key; OutTile = INDEX_NONE; bFound = true; }
	}
	for (int32 i = 0; i < R->Tiles.Num(); ++i)
	{
		const FArmorTile& T = R->Tiles[i];
		const FRobotPart* Zp = R->Part(T.Zone);
		if (!T.bAlive || TakenTiles.Contains(i) || T.Hp > T.MaxHp - 0.5f || !Zp || !Zp->IsAlive()) continue;
		const float Sc = T.Hp / T.MaxHp + 0.15f;
		if (Sc < Bs) { Bs = Sc; OutPart = T.Zone; OutTile = i; bFound = true; }
	}
	return bFound;
}

bool URobotModuleComponent::StillNeeds(FName Part, int32 Tile) const
{
	const ARobotPawn* R = Robot.Get();
	if (!R) return false;
	if (Tile != INDEX_NONE) return R->Tiles.IsValidIndex(Tile) && R->Tiles[Tile].bAlive && R->Tiles[Tile].Hp < R->Tiles[Tile].MaxHp - 0.5f;
	const FRobotPart* P = R->Part(Part);
	return P && P->IsAlive() && !P->bDestroyed && P->Hp < P->MaxHp - 0.5f;
}

FVector URobotModuleComponent::TargetPos(FName Part, int32 Tile) const
{
	const ARobotPawn* R = Robot.Get();
	if (!R) return FVector::ZeroVector;
	if (Tile != INDEX_NONE && R->Tiles.IsValidIndex(Tile) && R->Tiles[Tile].Mesh) return R->Tiles[Tile].Mesh->GetComponentLocation();
	return R->PartPos(Part);
}

USceneComponent* URobotModuleComponent::TargetComp(FName Part, int32 Tile) const
{
	const ARobotPawn* R = Robot.Get();
	if (!R) return nullptr;
	if (Tile != INDEX_NONE && R->Tiles.IsValidIndex(Tile)) return R->Tiles[Tile].Mesh;
	const FRobotPart* P = R->Part(Part);
	if (!P) return nullptr;
	if (P->Meshes.Num() && P->Meshes[0]) return P->Meshes[0];
	return P->Aim;
}

float URobotModuleComponent::Repair(FName Part, int32 Tile, float Amt)
{
	ARobotPawn* R = Robot.Get();
	if (!R || Amt <= 0.f) return 0.f;
	if (Tile != INDEX_NONE)
	{
		if (!R->Tiles.IsValidIndex(Tile) || !R->Tiles[Tile].bAlive) return 0.f;
		FArmorTile& T = R->Tiles[Tile];
		const float H = FMath::Clamp(FMath::Min(Amt, T.MaxHp - T.Hp), 0.f, Amt);
		T.Hp += H;
		R->SetTileStage(Tile);
		return H;
	}
	FRobotPart* P = R->Part(Part);
	if (!P) return 0.f;
	const float H = FMath::Clamp(FMath::Min(Amt, P->MaxHp - P->Hp), 0.f, Amt);
	P->Hp += H;
	R->TintPart(Part);
	return H;
}

FString URobotModuleComponent::StatusLine() const
{
	TArray<FString> Bits;
	TMap<ERobotDroneKind, int32> Count;
	for (const ARobotDrone* D : Drones) if (IsValid(D) && D->bAlive && D->Kind != ERobotDroneKind::Kamikaze) Count.FindOrAdd(D->Kind)++;
	for (const TPair<ERobotDroneKind, int32>& KV : Count)
	{
		FString L = ARobotDrone::Label(KV.Key);
		L.RemoveFromEnd(TEXT(" drone"));
		Bits.Add(FString::Printf(TEXT("%s x%d"), *L, KV.Value));
	}
	if (bKz) Bits.Add(FString::Printf(TEXT("Kamikaze %d"), KzLeft));
	if (bSmk) Bits.Add(SmkCd <= 0.f ? FString(TEXT("Smoke ready")) : FString::Printf(TEXT("Smoke %ds"), FMath::CeilToInt(SmkCd)));
	if (bPd) Bits.Add(TEXT("PD on"));
	if(MissingDrones()>0)Bits.Insert(FString::Printf(TEXT("Drone rebuild %.0f%% / %ds (%d queued)"),DroneBuildProgress*100.f,FMath::CeilToInt(DroneRebuildSeconds()),MissingDrones()),0);
	// Each piece is translated on its own: the joined line is no catalog entry, and "Smoke 4s" has a number inside.
	for (FString& Piece : Bits) Piece = FRobotLocale::Tr(Piece);
	return FString::Join(Bits, TEXT("   "));
}

// ================================================================== subsystem: drones and smoke screens

URobotModulesSubsystem* URobotModulesSubsystem::Get(const UObject* WorldContext)
{
	UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	return W ? W->GetSubsystem<URobotModulesSubsystem>() : nullptr;
}

TArray<ARobotDrone*> URobotModulesSubsystem::AllDrones() const
{
	TArray<ARobotDrone*> Out;
	for (const TWeakObjectPtr<ARobotDrone>& D : Drones) if (D.IsValid() && D->bAlive) Out.Add(D.Get());
	return Out;
}

TArray<ARobotDrone*> URobotModulesSubsystem::HostileDrones(int32 Team) const
{
	TArray<ARobotDrone*> Out;
	for (const TWeakObjectPtr<ARobotDrone>& D : Drones)
		if (D.IsValid() && D->bAlive && D->Robot.IsValid() && D->Robot->Team != Team) Out.Add(D.Get());
	return Out;
}

bool URobotModulesSubsystem::InSmoke(const FVector& P) const
{
	for (const FSmokeScreen& S : Smokes) if (FVector::Dist2D(P, S.Pos) < S.RadiusCm) return true;
	return false;
}

void URobotModulesSubsystem::DeploySmoke(ARobotPawn* R, const FModuleMk& Mk)
{
	if (!R) return;
	FSmokeScreen S;
	S.Pos = R->GetActorLocation() - FVector(0.f, 0.f, R->HalfHeightM * RD_M); // on the ground
	S.RadiusCm = FMath::Max(2.f, Mk.Radius) * RD_M;
	S.T = FMath::Max(1.f, Mk.Time);
	Smokes.Add(S);
	if (FRobotNet::HasRemotes(this))
		FRobotNet::Record(this, MoveTemp(FRobotNetEvent(ERobotNetEv::SmokeScreen).SetA(S.Pos).SetF(0, S.RadiusCm / RD_M).SetF(1, S.T).SetF(2, S.Delay)));
	// four grenades lobbed out round the robot, the cloud blooms half a second later
	if (ARobotFxHost* Fx = ARobotFxHost::Get(this))
		for (int32 i = 0; i < 4; ++i)
		{
			const float A = i / 4.f * 2.f * PI + Rn(-0.3f, 0.3f);
			FRobotParticle G;
			G.Look = ERobotFxLook::Metal; G.Shape = ERobotFxShape::Cylinder;
			G.Pos = R->TorsoPos() + FVector(0.f, 0.f, 100.f);
			G.Vel = FVector(FMath::Cos(A) * 7.f, FMath::Sin(A) * 7.f, 6.f);
			G.Gravity = 14.f; G.Size0 = G.Size1 = FVector(0.1f, 0.1f, 0.2f);
			G.Color0 = G.Color1 = FLinearColor(0.75f, 0.77f, 0.78f);
			G.Alpha0 = G.Alpha1 = 1.f; G.Life = 0.6f;
			Fx->Spawn(G);
		}
	// the screen also blocks lasers and dims the view through it
	if (URobotAtmosphereSubsystem* Air = URobotAtmosphereSubsystem::Get(this))
		Air->AddCloud(ERobotAerosol::Smoke, S.Pos + FVector(0.f, 0.f, 150.f), S.RadiusCm / RD_M, 0.45f, S.T, FVector::ZeroVector, false);
	FRobotSound::Play(this, TEXT("launch"), R->TorsoPos(), 0.9f, 90.f);
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this)) C->Log(FString::Printf(TEXT("%s pops smoke"), *R->RobotName), R->TeamColor);
}

void URobotModulesSubsystem::Tick(float Dt)
{
	Drones.RemoveAll([](const TWeakObjectPtr<ARobotDrone>& D) { return !D.IsValid() || !D->bAlive; });
	ARobotFxHost* Fx = Smokes.Num() ? ARobotFxHost::Get(this) : nullptr;
	auto Puff = [&](const FSmokeScreen& S, float K)
	{
		if (!Fx) return;
		const float A = FMath::FRand() * 2.f * PI, D = FMath::Sqrt(FMath::FRand()) * S.RadiusCm * 0.85f;
		FRobotParticle P;
		P.Look = ERobotFxLook::Smoke;
		P.Pos = S.Pos + FVector(FMath::Cos(A) * D, FMath::Sin(A) * D, Rn(30.f, 280.f));
		P.Vel = FVector(Rn(-0.3f, 0.3f), Rn(-0.3f, 0.3f), Rn(0.05f, 0.3f));
		P.Drag = 0.5f;
		const float Sz = Rn(1.4f, 2.4f);
		P.Life = Rn(2.5f, 4.f) * K;
		P.Size0 = FVector(Sz); P.Size1 = FVector(Sz * (1.f + 0.8f * P.Life * 0.5f));
		const float G = FMath::FRand() < 0.5f ? 0.72f : 0.6f;
		P.Color0 = P.Color1 = FLinearColor(G, G, G * 1.02f);
		P.Alpha0 = 0.5f; P.Alpha1 = 0.f; P.FadeIn = 0.15f; P.Hold = 0.5f;
		Fx->Spawn(P);
	};
	for (int32 i = Smokes.Num() - 1; i >= 0; --i)
	{
		FSmokeScreen& S = Smokes[i];
		S.T -= Dt;
		if (S.T <= 0.f) { Smokes.RemoveAt(i); continue; }
		const bool bWasWaiting = S.Delay > 0.f;
		S.Delay -= Dt;
		if (S.Delay > 0.f) continue;
		if (bWasWaiting) for (int32 n = 0; n < 26; ++n) Puff(S, 1.f);
		S.Fx -= Dt;
		if (S.Fx <= 0.f) { S.Fx = 0.18f; Puff(S, FMath::Min(1.f, S.T / 3.f)); }
	}
}
