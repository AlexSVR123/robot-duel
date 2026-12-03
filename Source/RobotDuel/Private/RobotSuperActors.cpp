#include "RobotSuperActors.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "RobotProjectile.h"
#include "RobotArt.h"
#include "RobotSound.h"
#include "RobotNet.h"
#include "RobotVillageScenery.h"
#include "RobotAIController.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Net/UnrealNetwork.h"
#include "Engine/World.h"

TArray<TWeakObjectPtr<ARobotBulwark>> ARobotBulwark::Live;
TArray<TWeakObjectPtr<ARobotDecoy>> ARobotDecoy::Live;

namespace
{
	FLinearColor WallColor(int32 Side) { return Side != 0 ? FLinearColor(1.f, 0.82f, 0.48f) : FLinearColor(0.5f, 0.9f, 1.f); }
}

// ================================================================== Bulwark

ARobotBulwark::ARobotBulwark()
{
	PrimaryActorTick.bCanEverTick = true;
	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
	// not in the physics scene: FirstHit traces it by hand, so each side gets its own rule (blocked or see-through)
	Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Box->SetGenerateOverlapEvents(false);
	RootComponent = Box;
	bReplicates = true;
	SetReplicatingMovement(true);
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(10.f);
}

void ARobotBulwark::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ARobotBulwark, Team);
	DOREPLIFETIME(ARobotBulwark, Hp);
	DOREPLIFETIME(ARobotBulwark, MaxHp);
	DOREPLIFETIME(ARobotBulwark, HalfSize);
}

void ARobotBulwark::Init(ARobotPawn* InCaster, const FSuperDef& D)
{
	Caster = InCaster;
	Team = InCaster ? InCaster->Team : -1;
	MaxHp = Hp = FMath::Max(1.f, D.Soak);
	Life = FMath::Max(0.5f, D.Time);
	HalfSize = FVector(15.f, FMath::Max(1.f, D.Width) * 50.f, FMath::Max(1.f, D.Height) * 50.f);
	if (!InCaster) return;
	const float Yaw = InCaster->TorsoYaw;
	const FVector Fwd(FMath::Cos(Yaw), FMath::Sin(Yaw), 0.f);
	const FVector From = InCaster->GetActorLocation();
	FVector At = From + Fwd * D.Ahead * RD_M;
	// stands on the ground in front, wherever that is higher or lower than the robot's feet
	const float Feet = From.Z - InCaster->HalfHeightM * RD_M;
	At.Z = Feet + (FRobotGround::Z(At) - FRobotGround::Z(From)) + HalfSize.Z;
	SetActorLocationAndRotation(At, FRotator(0.f, FMath::RadiansToDegrees(Yaw), 0.f));
}

void ARobotBulwark::BeginPlay()
{
	Super::BeginPlay();
	Live.Add(this);
	Field = NewObject<UStaticMeshComponent>(this, TEXT("Field"));
	Field->ComponentTags.Add(TEXT("RobotFx"));
	Field->SetupAttachment(Box);
	Field->SetStaticMesh(FRobotShapes::Cube());
	Field->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Field->SetCastShadow(false);
	if (FRobotArt::FxAddMaterial()) Field->SetMaterial(0, FRobotArt::FxAdd(this, NAME_None, false));
	else Field->SetMaterial(0, FRobotShapes::Tinted(this, WallColor(Team)));
	Field->RegisterComponent();
	if (!FRobotNet::IsClient(this)) FRobotSound::Play(this, TEXT("shield_up"), GetActorLocation(), 0.9f, 110.f);
}

void ARobotBulwark::EndPlay(const EEndPlayReason::Type Reason)
{
	Live.RemoveAll([this](const TWeakObjectPtr<ARobotBulwark>& W) { return !W.IsValid() || W.Get() == this; });
	Super::EndPlay(Reason);
}

void ARobotBulwark::Tick(float Dt)
{
	Super::Tick(Dt);
	Age += Dt;
	HitGlow = FMath::Max(0.f, HitGlow - Dt * 3.f);
	if (Field)
	{
		// it rises out of the ground in a quarter of a second and dims as it soaks damage
		const float Rise = FMath::Clamp(Age / 0.25f, 0.05f, 1.f);
		Field->SetRelativeScale3D(FVector(HalfSize.X, HalfSize.Y, HalfSize.Z * Rise) / 50.f);
		Field->SetRelativeLocation(FVector(0.f, 0.f, -HalfSize.Z * (1.f - Rise)));
		const float Left = FMath::Clamp(Hp / FMath::Max(1.f, MaxHp), 0.f, 1.f);
		const float K = (0.9f + 0.7f * Left + 2.5f * HitGlow) * (1.f + 0.08f * FMath::Sin(Age * 9.f));
		const FLinearColor Col = WallColor(Team);
		Field->SetCustomPrimitiveDataVector4(0, FVector4(Col.R * K, Col.G * K, Col.B * K, 1.f));
	}
	if (FRobotNet::IsClient(this)) return;
	Life -= Dt;
	const ARobotPawn* Raiser = Caster.Get();
	if (Life <= 0.f || Hp <= 0.f || !Raiser || Raiser->bDead) Collapse();
}

void ARobotBulwark::Absorb(float Dmg, const FVector& Pt, ARobotPawn* Src)
{
	if (FRobotNet::IsClient(this) || Dmg <= 0.f || Hp <= 0.f) return;
	if (Src && Src->Team == Team) return;
	const float Take = FMath::Min(Dmg, Hp);
	Hp -= Take;
	HitGlow = FMath::Min(1.f, HitGlow + 0.15f + Take / FMath::Max(1.f, MaxHp) * 2.f);
	FRobotSound::Play(this, TEXT("shield_hit"), Pt, FMath::Clamp(0.3f + Take / 40.f, 0.3f, 1.f), 90.f);
	if (Hp <= 0.f) Collapse();
}

void ARobotBulwark::Collapse()
{
	if (IsActorBeingDestroyed()) return;
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
	{
		C->FxFlash(GetActorLocation(), WallColor(Team), 3.f, 8.f);
		C->FxSparks(GetActorLocation(), WallColor(Team), 2.f);
	}
	FRobotSound::Play(this, TEXT("shield_down"), GetActorLocation(), 1.f, 120.f);
	UE_LOG(LogTemp, Display, TEXT("SUPER_WALL team=%d soaked=%.0f life_left=%.1f"), Team, MaxHp - FMath::Max(0.f, Hp), FMath::Max(0.f, Life));
	Destroy();
}

int32 ARobotBulwark::TeamOf(const AActor* Actor)
{
	if (const ARobotPawn* R = Cast<ARobotPawn>(Actor)) return R->Team;
	if (const ARobotDrone* Dr = Cast<ARobotDrone>(Actor)) if (const ARobotPawn* R = Dr->Robot.Get()) return R->Team;
	return -1;
}

bool ARobotBulwark::Trace(const UWorld* World, const FVector& Origin, const FVector& Dir, float MaxCm, int32 ShooterTeam, FHitResult& Out)
{
	if (!World || Live.Num() == 0) return false;
	ARobotBulwark* Best = nullptr;
	float BestT = MaxCm;
	FVector BestN = FVector::ZeroVector;
	for (const TWeakObjectPtr<ARobotBulwark>& W : Live)
	{
		ARobotBulwark* B = W.Get();
		if (!B || B->GetWorld() != World || B->Hp <= 0.f || B->IsActorBeingDestroyed() || (ShooterTeam >= 0 && B->Team == ShooterTeam)) continue;
		// slab test in the wall's own frame
		const FTransform T = B->GetActorTransform();
		const FVector O = T.InverseTransformPositionNoScale(Origin), D = T.InverseTransformVectorNoScale(Dir);
		float T0 = 0.f, T1 = BestT;
		int32 Axis = -1; float Sign = 0.f;
		bool bMiss = false;
		for (int32 A = 0; A < 3 && !bMiss; ++A)
		{
			const float H = B->HalfSize[A];
			if (FMath::Abs(D[A]) < 1.e-6f) { if (O[A] < -H || O[A] > H) bMiss = true; continue; }
			float Near = (-H - O[A]) / D[A], Far = (H - O[A]) / D[A];
			float S = -1.f;
			if (Near > Far) { Swap(Near, Far); S = 1.f; }
			if (Near > T0) { T0 = Near; Axis = A; Sign = S; }
			T1 = FMath::Min(T1, Far);
			if (T0 > T1) bMiss = true;
		}
		// a ray that starts inside the wall (a robot standing in it) is not stopped
		if (bMiss || Axis < 0 || T0 >= BestT) continue;
		FVector N = FVector::ZeroVector; N[Axis] = Sign;
		Best = B; BestT = T0; BestN = T.TransformVectorNoScale(N);
	}
	if (!Best) return false;
	const FVector P = Origin + Dir * BestT;
	Out = FHitResult(Best, Best->Box.Get(), P, BestN);
	Out.bBlockingHit = true;
	Out.Location = Out.ImpactPoint = P;
	Out.Normal = Out.ImpactNormal = BestN;
	Out.Distance = BestT;
	Out.Time = MaxCm > 0.f ? BestT / MaxCm : 0.f;
	Out.TraceStart = Origin;
	Out.TraceEnd = Origin + Dir * MaxCm;
	return true;
}

void ARobotBulwark::BlastAll(const UWorld* World, const FVector& Pos, float RadiusM, float Dmg, const ARobotPawn* Src)
{
	if (!World || Live.Num() == 0 || Dmg <= 0.f) return;
	const float RadCm = RadiusM * RD_M;
	TArray<ARobotBulwark*> Hit;
	for (const TWeakObjectPtr<ARobotBulwark>& W : Live)
	{
		ARobotBulwark* B = W.Get();
		if (!B || B->GetWorld() != World || B->Hp <= 0.f || (Src && B->Team == Src->Team)) continue;
		const FVector L = B->GetActorTransform().InverseTransformPositionNoScale(Pos);
		const FVector Near(FMath::Clamp(L.X, -B->HalfSize.X, B->HalfSize.X), FMath::Clamp(L.Y, -B->HalfSize.Y, B->HalfSize.Y), FMath::Clamp(L.Z, -B->HalfSize.Z, B->HalfSize.Z));
		const float Dist = FVector::Dist(L, Near);
		if (Dist < RadCm) Hit.Add(B);
	}
	for (ARobotBulwark* B : Hit)
	{
		const float Dist = FVector::Dist(B->GetActorLocation(), Pos);
		B->Absorb(Dmg * FMath::Clamp(1.f - Dist / FMath::Max(1.f, RadCm + B->HalfSize.Y), 0.3f, 1.f), Pos, const_cast<ARobotPawn*>(Src));
	}
}

// ================================================================== Decoy

ARobotDecoy::ARobotDecoy()
{
	PrimaryActorTick.bCanEverTick = true;
	Box = CreateDefaultSubobject<UBoxComponent>(TEXT("Box"));
	Box->InitBoxExtent(FVector(150.f, 120.f, 200.f));
	Box->SetCollisionObjectType(ECC_WorldDynamic);
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Box->SetCollisionResponseToAllChannels(ECR_Ignore);
	Box->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block); // shots and looks stop on it; robots walk through
	Box->SetGenerateOverlapEvents(false);
	RootComponent = Box;
	bReplicates = true;
	SetReplicatingMovement(true);
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(20.f);
}

void ARobotDecoy::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ARobotDecoy, Source);
	DOREPLIFETIME(ARobotDecoy, Dir);
	DOREPLIFETIME(ARobotDecoy, Speed);
	DOREPLIFETIME(ARobotDecoy, Lift);
}

void ARobotDecoy::Init(ARobotPawn* InSource, const FSuperDef& D, const FVector& InDir, float SpeedMs)
{
	Source = InSource;
	Dir = InDir.GetSafeNormal2D();
	if (Dir.IsNearlyZero()) Dir = FVector::ForwardVector;
	Speed = FMath::Max(0.f, SpeedMs);
	Life = FMath::Max(0.5f, D.Time);
	Hp = FMath::Max(1.f, D.Soak);
	if (!InSource) return;
	const FVector From = InSource->GetActorLocation();
	SetActorLocationAndRotation(From, InSource->GetActorRotation());
	Lift = From.Z - FRobotGround::Z(From);
	BuildCopies();
	// bot pilots that take it for the real robot (people judge with their own eyes)
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
		for (ARobotPawn* O : C->AllRobots())
			if (O && O->Team != InSource->Team && !O->IsOut() && Cast<ARobotAIController>(O->GetController()) && FMath::FRand() < D.Fool)
				Fooled.Add(O);
}

void ARobotDecoy::OnRep_Source() { BuildCopies(); }

void ARobotDecoy::BeginPlay()
{
	Super::BeginPlay();
	Live.Add(this);
	BuildCopies();
}

void ARobotDecoy::EndPlay(const EEndPlayReason::Type Reason)
{
	Live.RemoveAll([this](const TWeakObjectPtr<ARobotDecoy>& W) { return !W.IsValid() || W.Get() == this; });
	Super::EndPlay(Reason);
}

void ARobotDecoy::BuildCopies()
{
	ARobotPawn* From = Source.Get();
	if (bBuilt || !From || From->Parts.Num() == 0) return;
	bBuilt = true;
	if (From->Body) Box->SetBoxExtent(From->Body->GetUnscaledBoxExtent());
	const FTransform Base = From->GetActorTransform();
	TInlineComponentArray<UStaticMeshComponent*> Meshes(From);
	for (UStaticMeshComponent* M : Meshes)
	{
		if (!M || !M->GetStaticMesh() || !M->IsVisible() || M->ComponentHasTag(TEXT("RobotFx"))) continue;
		UStaticMeshComponent* Copy = NewObject<UStaticMeshComponent>(this);
		Copy->SetupAttachment(Box);
		Copy->SetStaticMesh(M->GetStaticMesh());
		Copy->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Copy->SetGenerateOverlapEvents(false);
		Copy->SetCastShadow(M->CastShadow);
		Copy->SetRelativeTransform(M->GetComponentTransform().GetRelativeTransform(Base));
		for (int32 i = 0; i < M->GetNumMaterials(); ++i)
		{
			UMaterialInterface* Mat = M->GetMaterial(i);
			// its own copy of each tinted material, so what happens to the real robot later does not show on the copy
			if (UMaterialInstanceDynamic* Mid = Cast<UMaterialInstanceDynamic>(Mat))
			{
				UMaterialInstanceDynamic* Own = UMaterialInstanceDynamic::Create(Mid->Parent, Copy);
				Own->CopyParameterOverrides(Mid);
				Mat = Own;
			}
			Copy->SetMaterial(i, Mat);
		}
		const TArray<float>& Cpd = M->GetCustomPrimitiveData().Data;
		for (int32 i = 0; i < Cpd.Num(); ++i) Copy->SetCustomPrimitiveDataFloat(i, Cpd[i]);
		Copy->RegisterComponent();
		Copies.Add(Copy);
	}
}

void ARobotDecoy::Tick(float Dt)
{
	Super::Tick(Dt);
	if (!bBuilt) BuildCopies();
	Dt = FMath::Min(Dt, 0.05f);
	if (Speed > 0.f)
	{
		// it runs on until a wall or a rock stops it, as a robot would
		FVector P = GetActorLocation();
		const FVector Step = Dir * Speed * Dt * RD_M;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(RobotDecoy), false, this);
		if (Source) Q.AddIgnoredActor(Source.Get());
		FRobotGround::IgnoreTerrain(Q);
		FHitResult H;
		const float Reach = Box->GetUnscaledBoxExtent().X + Step.Size();
		if (GetWorld()->LineTraceSingleByObjectType(H, P, P + Dir * Reach, FCollisionObjectQueryParams(ECC_WorldStatic), Q))
		{
			if (!FRobotNet::IsClient(this)) Speed = 0.f;
		}
		else
		{
			P += Step;
			P.Z = FRobotGround::Z(P) + Lift;
			SetActorLocation(P);
		}
	}
	if (FRobotNet::IsClient(this)) return;
	Life -= Dt;
	const ARobotPawn* From = Source.Get();
	if (Life <= 0.f || !From || From->IsOut()) Pop();
}

FVector ARobotDecoy::Centre() const
{
	const ARobotPawn* From = Source.Get();
	return GetActorLocation() + FVector(0.f, 0.f, From ? From->TorsoPos().Z - From->GetActorLocation().Z : 0.f);
}

bool ARobotDecoy::SeenBy(const ARobotPawn* Observer) const
{
	const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!Observer || !C) return false;
	const FVector O = Observer->TorsoPos(), Ray = Centre() - O;
	FHitResult H;
	return !C->FirstHit(O, Ray.GetSafeNormal(), Ray.Size() / RD_M, Observer, H) || H.GetActor() == this;
}

void ARobotDecoy::IgnoreFriendly(FCollisionQueryParams& Query, int32 ShooterTeam, const UWorld* World)
{
	if (ShooterTeam < 0 || Live.Num() == 0) return;
	for (const TWeakObjectPtr<ARobotDecoy>& W : Live)
	{
		const ARobotDecoy* Dc = W.Get();
		const ARobotPawn* From = Dc ? Dc->Source.Get() : nullptr;
		if (From && Dc->GetWorld() == World && From->Team == ShooterTeam) Query.AddIgnoredActor(Dc);
	}
}

ARobotDecoy* ARobotDecoy::Fooling(const ARobotPawn* Observer, const ARobotPawn* Target)
{
	if (!Observer || !Target || Live.Num() == 0) return nullptr;
	for (const TWeakObjectPtr<ARobotDecoy>& W : Live)
	{
		ARobotDecoy* Dc = W.Get();
		if (!Dc || Dc->IsActorBeingDestroyed() || Dc->Hp <= 0.f || Dc->Source.Get() != Target) continue;
		for (const TWeakObjectPtr<ARobotPawn>& F : Dc->Fooled) if (F.Get() == Observer) return Dc;
	}
	return nullptr;
}

void ARobotDecoy::Hurt(float Dmg, const FVector& Pt)
{
	if (FRobotNet::IsClient(this) || Dmg <= 0.f || Hp <= 0.f) return;
	Hp -= Dmg;
	if (Hp <= 0.f) Pop();
}

void ARobotDecoy::Pop()
{
	if (IsActorBeingDestroyed()) return;
	UE_LOG(LogTemp, Display, TEXT("SUPER_DECOY shot=%s life_left=%.1f fooled=%d"), Hp <= 0.f ? TEXT("yes") : TEXT("no"), FMath::Max(0.f, Life), Fooled.Num());
	Hp = 0.f;
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
	{
		C->FxFlash(Centre(), FLinearColor(0.56f, 0.83f, 1.f), 3.f, 6.f);
		C->FxSparks(Centre(), FLinearColor(0.56f, 0.83f, 1.f), 1.6f);
	}
	Destroy();
}
