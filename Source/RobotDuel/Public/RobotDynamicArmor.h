// Opt-in weapon-lab prototype. Removed volume, render mesh and ballistic
// collision come from the same boolean; ordinary robot armour is unaffected.
#pragma once
#include "CoreMinimal.h"
#include "Components/DynamicMeshComponent.h"
#include "RobotDynamicArmor.generated.h"

class ARobotPawn;
class URobotCombatSubsystem;
struct FRobotShot;
struct FImpactResult;
namespace UE::Geometry { class FDynamicMesh3; }

UCLASS()
class ROBOTDUEL_API URobotDynamicArmor : public UDynamicMeshComponent
{
	GENERATED_BODY()
public:
	static URobotDynamicArmor* Create(ARobotPawn* Robot,const FVector& Centre,const FQuat& Rotation);
	void ResetSolid();
	FImpactResult Impact(URobotCombatSubsystem* Combat,ARobotPawn* Shooter,const FRobotShot& Shot,const FHitResult& Hit,const FVector& Direction,float Damage,int32 Bounces);
	/** Sum of solid material along a world ray, in cm. A hole returns zero. */
	float MaterialPath(const FVector& Start,const FVector& Direction)const;
	virtual void EndPlay(const EEndPlayReason::Type Reason)override;
	static bool Supported(const FString& WeaponId);

	float ThicknessCm=8.f,BaseArmor=20.f;
	float LastPathCm=8.f,LastArmor=20.f,RemovedKg=0.f,LastBooleanMs=0.f,LastCollisionMs=0.f;
	float LastRemovedCm3=0.f,LastConservationError=0.f;
	int32 Cuts=0,ThroughCuts=0,FailedCuts=0;
	bool bLastThrough=false;
	FVector LastEntry=FVector::ZeroVector;
	UPROPERTY() TArray<TObjectPtr<AActor>> Fragments;
private:
	bool Excise(const FHitResult& Hit,const FVector& Direction,float DepthCm,float RadiusCm,bool bThrough);
	void SpawnFragment(UE::Geometry::FDynamicMesh3&& Mesh,const FVector& Direction,const FVector& Normal,bool bThrough);
};
