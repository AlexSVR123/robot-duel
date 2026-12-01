#include "RobotPawn.h"
#include "RobotNet.h"
#include "RobotArt.h"
#include "RobotCombat.h"
#include "RobotDuelGameMode.h"
#include "Components/BoxComponent.h"
#include "Components/DecalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/Material.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "TimerManager.h"

namespace
{
	constexpr int32 MaxMarks = 48;
	constexpr float Cm = 100.f;
	UMaterialInterface* ImpactMaterial()
	{
		return LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/RobotArt/Damage/M_RobotImpact.M_RobotImpact"));
	}
	void CopyMaterials(UStaticMeshComponent* To, UStaticMeshComponent* From)
	{
		for (int32 I = 0; I < From->GetNumMaterials(); ++I)
			if (UMaterialInterface* Material = From->GetMaterial(I))
			{
				auto* Mid = UMaterialInstanceDynamic::Create(Material->GetMaterial(), To);
				Mid->CopyMaterialUniformParameters(Material);
				Mid->SetScalarParameterValue(TEXT("Damage"), 0.65f);
				To->SetMaterial(I, Mid);
			}
	}
}

int32 ARobotPawn::DamageMarkCount() const
{
	int32 N = 0;
	for (const UDecalComponent* Mark : DamageMarks) if (IsValid(Mark) && Mark->GetOwner() == this) ++N;
	return N;
}

void ARobotPawn::RecordImpact(const FHitResult& Hit, const FVector& Direction, float Impulse, float Damage, float Penetration, bool bRicochet)
{
	FRobotNetFxScope NetRec(this, [&]{ FRobotNetEvent E(ERobotNetEv::RobotKick); E.SetSrc(FRobotNet::IdOf(this)).SetA(GetActorTransform().InverseTransformPosition(Hit.ImpactPoint)).SetN(Direction).SetF(0, Impulse).SetF(1, Damage).SetF(2, Penetration).SetFlag(FRobotNetEvent::FB1, bRicochet); return E; });
	const FHitZoneRef* Zone = ZoneOf(Hit.GetComponent());
	FRobotPart* P = Zone ? Parts.Find(Zone->Zone) : nullptr;
	if (!P) return;
	P->ImpactDir = Direction.GetSafeNormal();
	P->ImpactPoint = Hit.ImpactPoint;
	P->ImpactImpulse = FMath::Max(0.f, Impulse);
	P->ImpactTime = GetWorld()->GetTimeSeconds();
	if (Tiles.IsValidIndex(Zone->Tile) && Tiles[Zone->Tile].Mesh)
		Tiles[Zone->Tile].LastHitLocal = Tiles[Zone->Tile].Mesh->GetComponentTransform().InverseTransformPosition(Hit.ImpactPoint);
	if (P->Kind == ERobotPartKind::Weapon)
		P = Parts.Find(FName(*P->Slot));
	if (P && P->Kind == ERobotPartKind::Arm)
	{
		const FVector D = TorsoPivot->GetComponentQuat().UnrotateVector(Direction);
		const float Kick = FMath::Clamp(Impulse * 5.f + Damage * 0.3f, 2.f, 55.f);
		P->JointVelocity += FVector(D.Y * Kick, -D.X * Kick, D.Y * Kick * 0.6f);
	}
}

void ARobotPawn::AddImpactMark(const FHitResult& Hit, const FVector& Direction, float Damage, bool bPenetrated, bool bRicochet)
{
	FRobotNetFxScope NetRec(this, [&]{ FRobotNetEvent E(ERobotNetEv::RobotMark); E.SetSrc(FRobotNet::IdOf(this)).SetA(GetActorTransform().InverseTransformPosition(Hit.ImpactPoint)).SetN(Direction).SetF(0, Damage).SetFlag(FRobotNetEvent::FB1, bPenetrated).SetFlag(FRobotNetEvent::FB2, bRicochet); return E; });
	auto* Surface = Cast<UStaticMeshComponent>(Hit.GetComponent());
	if (!Surface || !Surface->IsVisible()) return;
	UMaterialInterface* Material = ImpactMaterial();
	if (!Material) return;
	const FVector Normal = Hit.ImpactNormal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	const FVector Incoming = Direction.GetSafeNormal(UE_SMALL_NUMBER, -Normal);
	FVector Tangent = FVector::VectorPlaneProject(Incoming, Normal).GetSafeNormal();
	if (Tangent.IsNearlyZero()) Tangent = FVector::CrossProduct(Normal, FMath::Abs(Normal.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
	const float Radius = FMath::Clamp(2.8f + FMath::Sqrt(FMath::Max(0.f, Damage)), 3.f, 13.f);
	// Project the incident footprint onto the receiving surface. The cap keeps
	// grazing impacts local; this is a visual wound, not a material perforation solver.
	const float Cos = FMath::Abs(FVector::DotProduct(Incoming, Normal));
	const float Aspect = FMath::Clamp(1.f / FMath::Max(.2f, Cos), 1.f, 3.5f);
	const float Skid = bRicochet ? 1.f : FMath::Clamp((1.f - Cos - .06f) / .65f, 0.f, 1.f) * (bPenetrated ? .72f : 1.f);
	const FVector Size(7.f, Radius * (bRicochet ? 2.2f : Aspect), Radius * (bRicochet ? .45f : 1.f));
	const FRotator Rotation = FRotationMatrix::MakeFromXY(-Normal, Tangent).Rotator();
	// The entry sits behind the decal centre; keep it at the true contact while
	// the channel and torn paint continue downstream in projected shot direction.
	const FVector Centre = Hit.ImpactPoint + Normal * .7f + Tangent * Size.Y * .42f * Skid;
	// Combat resolves the impact sound once, independently of cosmetic wound marks.
	DamageMarks.RemoveAll([](const TObjectPtr<UDecalComponent>& M) { return !IsValid(M) || M->GetOwner()->IsActorBeingDestroyed(); });
	// Sustained fire near the same point deepens one wound instead of stacking coplanar marks.
	for (int32 I = DamageMarks.Num() - 1; I >= 0; --I)
	{
		UDecalComponent* M = DamageMarks[I];
		auto* OldMid = Cast<UMaterialInstanceDynamic>(M->GetDecalMaterial());
		const float OldSkid = OldMid ? OldMid->K2_GetScalarParameterValue(TEXT("Skid")) : 0.f;
		const FVector Anchor = M->GetComponentLocation() - M->GetRightVector() * M->DecalSize.Y * .42f * OldSkid;
		if (M->GetAttachParent() == Surface && FVector::DistSquared(Anchor, Hit.ImpactPoint) < FMath::Square(3.f))
		{
			// A crossing scrape remains a second wound instead of rotating the old
			// groove. Aligned repeated hits can enlarge the same finite mark.
			const bool bOldLong = M->DecalSize.Y > M->DecalSize.Z * 1.1f;
			if (bOldLong && Size.Y > Size.Z * 1.1f && FVector::DotProduct(M->GetRightVector(), Tangent) < .92f) continue;
			if (Size.Y > M->DecalSize.Y || Size.Z > M->DecalSize.Z)
			{
				M->DecalSize = M->DecalSize.ComponentMax(Size);
				const float NewSkid=FMath::Max(OldSkid,Skid);
				M->SetWorldLocationAndRotation(Hit.ImpactPoint + Normal * .7f + Tangent * M->DecalSize.Y * .42f * NewSkid,Rotation);
				if(OldMid)OldMid->SetScalarParameterValue(TEXT("Skid"),NewSkid);
				M->MarkRenderStateDirty();
			}
			if (bPenetrated)
				if (auto* Mid = Cast<UMaterialInstanceDynamic>(M->GetDecalMaterial())) Mid->SetScalarParameterValue(TEXT("Pierced"), 1.f);
			return;
		}
	}
	if (DamageMarks.Num() >= MaxMarks)
	{
		if (IsValid(DamageMarks[0])) DamageMarks[0]->DestroyComponent();
		DamageMarks.RemoveAt(0);
	}
	auto* Mark = NewObject<UDecalComponent>(this);
	AddInstanceComponent(Mark);
	Mark->SetMobility(EComponentMobility::Movable);
	Mark->SetDecalMaterial(Material);
	Mark->DecalSize = Size;
	Mark->SetFadeScreenSize(0.001f);
	Mark->SortOrder = 10;
	Mark->RegisterComponent();
	Mark->SetWorldLocationAndRotation(Centre, Rotation);
	Mark->AttachToComponent(Surface, FAttachmentTransformRules::KeepWorldTransform);
	if (auto* Mid = Mark->CreateDynamicMaterialInstance())
	{
		Mid->SetScalarParameterValue(TEXT("Pierced"), bPenetrated && !bRicochet ? 1.f : 0.f);
		Mid->SetScalarParameterValue(TEXT("Skid"),Skid);
		const int32 Variant=DamageMarks.Num()%3;
		if(auto* Tex=LoadObject<UTexture2D>(nullptr,*FString::Printf(TEXT("/Game/RobotArt/Damage/T_RobotGouge%d.T_RobotGouge%d"),Variant,Variant)))Mid->SetTextureParameterValue(TEXT("GougeTexture"),Tex);
		if(auto* Tex=LoadObject<UTexture2D>(nullptr,*FString::Printf(TEXT("/Game/RobotArt/Damage/T_RobotGouge%dN.T_RobotGouge%dN"),Variant,Variant)))Mid->SetTextureParameterValue(TEXT("GougeNormal"),Tex);
	}
	DamageMarks.Add(Mark);
}

void ARobotPawn::UpdateDamageJoints(float Dt)
{
	// Substep the damped angular spring so the response remains stable at low frame rates.
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(Dt / 0.0083f));
	const float H = Dt / Steps;
	for (auto& Entry : Parts)
	{
		FRobotPart& P = Entry.Value;
		if (P.Kind != ERobotPartKind::Arm || P.bDetached) continue;
		const float Damage = 1.f - FMath::Clamp(P.Hp / P.MaxHp, 0.f, 1.f);
		const float Weak = FMath::Clamp((Damage - 0.35f) / 0.65f, 0.f, 1.f);
		const float Side = Entry.Key == TEXT("armL") ? -1.f : 1.f;
		const FVector Rest(Side * Weak * 9.f, -Weak * 22.f, 0.f);
		const float Stiffness = FMath::Lerp(150.f, 38.f, Weak);
		for (int32 I = 0; I < Steps; ++I)
		{
			P.JointVelocity += ((Rest - P.JointAngle) * Stiffness - P.JointVelocity * 13.f) * H;
			P.JointAngle += P.JointVelocity * H;
			P.JointAngle = P.JointAngle.ComponentMax(FVector(-35.f)).ComponentMin(FVector(35.f));
		}
	}
}

float ARobotPawn::ArmAimError(const FRobotWeapon& W) const
{
	const FRobotPart* P = Parts.Find(FName(*W.Fit.Slot));
	if (!P || P->Kind != ERobotPartKind::Arm) return 0.f;
	const float Damage = 1.f - FMath::Clamp(P->Hp / P->MaxHp, 0.f, 1.f);
	return FMath::Square(Damage) * 2.4f;
}

bool ARobotPawn::SpawnBrokenArm(FName Key, float Power)
{
	FRobotPart* Arm = Parts.Find(Key);
	if (!Arm || !Arm->Aim) return false;
	TArray<UStaticMeshComponent*> Sources;
	TArray<FRobotPart*> Group { Arm };
	if (FRobotPart* Gun = Parts.Find(FName(*(TEXT("w_") + Key.ToString())))) Group.Add(Gun);
	for (FRobotPart* P : Group)
		for (UStaticMeshComponent* M : P->Meshes) if (M && M->IsVisible()) Sources.AddUnique(M);
	for (const FArmorTile& Tile : Tiles) if (Tile.Zone == Key && Tile.bAlive && Tile.Mesh && Tile.Mesh->IsVisible()) Sources.AddUnique(Tile.Mesh);
	if (Sources.IsEmpty()) return false;
	FBox Bounds(ForceInit);
	for (UStaticMeshComponent* M : Sources) Bounds += M->Bounds.GetBox();
	FActorSpawnParameters Params;
	Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* Chunk = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), Bounds.GetCenter(), FRotator::ZeroRotator, Params);
	if (!Chunk) return false;
	Chunk->Tags.Add(TEXT("RobotDamageDebris"));
	Chunk->Tags.Add(TEXT("RobotBrokenArm"));
	auto* Rigid = NewObject<UBoxComponent>(Chunk);
	Chunk->SetRootComponent(Rigid);
	Rigid->SetMobility(EComponentMobility::Movable);
	Rigid->SetWorldLocation(Bounds.GetCenter());
	Rigid->SetBoxExtent(Bounds.GetExtent().ComponentMax(FVector(10.f)) * 0.85f);
	Rigid->SetCollisionProfileName(TEXT("PhysicsActor"));
	Rigid->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	Rigid->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	Rigid->SetHiddenInGame(true);
	Rigid->RegisterComponent();
	const float MassKg = FMath::Clamp(Stats.Mass * 1000.f * 0.085f, 120.f, 2200.f);
	Rigid->SetMassOverrideInKg(NAME_None, MassKg);
	Rigid->SetLinearDamping(0.15f); Rigid->SetAngularDamping(2.5f);
	Rigid->BodyInstance.bUseCCD = true;
	for (UStaticMeshComponent* Src : Sources)
	{
		auto* M = NewObject<UStaticMeshComponent>(Chunk);
		M->SetStaticMesh(Src->GetStaticMesh());
		CopyMaterials(M, Src);
		M->SetMobility(EComponentMobility::Movable);
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->RegisterComponent();
		M->SetWorldTransform(Src->GetComponentTransform());
		M->AttachToComponent(Rigid, FAttachmentTransformRules::KeepWorldTransform);
		TArray<USceneComponent*> Attached; Src->GetChildrenComponents(false, Attached);
		for (USceneComponent* C : Attached) if (auto* Decal = Cast<UDecalComponent>(C))
		{ Decal->Rename(nullptr, Chunk); Decal->AttachToComponent(M, FAttachmentTransformRules::KeepWorldTransform); }
		Src->SetVisibility(false); Src->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	Rigid->SetSimulatePhysics(true);
	Rigid->SetPhysicsLinearVelocity(Vel * Cm);
	auto* Joint = NewObject<UPhysicsConstraintComponent>(Chunk);
	Joint->RegisterComponent();
	Joint->SetWorldLocation(Arm->Aim->GetComponentLocation());
	Joint->SetLinearXLimit(LCM_Locked, 0.f); Joint->SetLinearYLimit(LCM_Locked, 0.f); Joint->SetLinearZLimit(LCM_Locked, 0.f);
	Joint->SetAngularSwing1Limit(ACM_Limited, 65.f); Joint->SetAngularSwing2Limit(ACM_Limited, 45.f); Joint->SetAngularTwistLimit(ACM_Limited, 25.f);
	Joint->SetDisableCollision(true);
	Joint->SetConstrainedComponents(Body, NAME_None, Rigid, NAME_None);
	const bool bRecent = GetWorld()->GetTimeSeconds() - Arm->ImpactTime < 0.3f;
	if (bRecent) Rigid->AddImpulseAtLocation(Arm->ImpactDir * FMath::Min(Arm->ImpactImpulse * 250.f, MassKg * 5.f) * Power * Cm, Arm->ImpactPoint);
	TWeakObjectPtr<UPhysicsConstraintComponent> WeakJoint(Joint);
	FTimerHandle ReleaseTimer;
	GetWorld()->GetTimerManager().SetTimer(ReleaseTimer, [WeakJoint]() { if (WeakJoint.IsValid()) { WeakJoint->BreakConstraint(); WeakJoint->DestroyComponent(); } }, 1.25f, false);
	Chunk->SetLifeSpan(18.f);
	for (FRobotPart* P : Group) { P->bDetached = true; P->bDestroyed = true; P->Hp = 0.f; }
	for (FArmorTile& Tile : Tiles) if (Tile.Zone == Key) Tile.bAlive = false;
	UE_LOG(LogTemp, Display, TEXT("RobotDamage: %s %s joint failed; constrained assembly %.1f kg, release in 1.25s"), *RobotName, *Key.ToString(), MassKg);
	return true;
}
