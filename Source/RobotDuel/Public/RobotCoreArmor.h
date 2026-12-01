// Bounded deformable Core plating. The live thickness field is authoritative for
// ballistic queries; asynchronously generated DynamicMesh is its visual surface.
#pragma once
#include "CoreMinimal.h"
#include "Components/DynamicMeshComponent.h"
#include "RobotCoreArmor.generated.h"

class ARobotPawn;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
struct FRobotCoreArmorBuild;
namespace UE::Geometry { class FDynamicMesh3; }

UCLASS()
class ROBOTDUEL_API URobotCoreArmor : public UDynamicMeshComponent
{
	GENERATED_BODY()
public:
	static URobotCoreArmor* Create(ARobotPawn* Robot,int32 TileIndex,UStaticMeshComponent* Original);
	static const TArray<TWeakObjectPtr<URobotCoreArmor>>& ActivePanels();
	float MaterialPath(const FVector& Origin,const FVector& Direction) const;
	bool TraceRay(const FVector& Origin,const FVector& Direction,float MaxDistanceCm,FHitResult& Hit) const;
	bool ApplyKineticHit(const FHitResult& Hit,const FVector& Direction,float Damage,float Pen,bool bRicochet);
	float RemainingFraction() const;
	void ResetArmor();
	void DeactivateArmor();
	void SetArmorTint(const FLinearColor& Color);
	bool IsArmorActive() const { return bActive; }
	virtual void TickComponent(float Dt,ELevelTick TickType,FActorComponentTickFunction* TickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	float ThicknessCm=10.f,BaseArmor=20.f,WidthCm=50.f,HeightCm=50.f;
	float LastBuildMs=0.f,LastCommitMs=0.f,LastCollisionMs=0.f,LastImpactMs=0.f;
	int32 Edits=0,Holes=0,Triangles=0,Revision=0,AppliedRevision=0,PendingJobs=0;
	int32 GridY=24,GridZ=24;
	UPROPERTY() TArray<TObjectPtr<AActor>> Fragments;
private:
	struct FInterval { double Enter=0,Exit=0; FVector Normal=FVector::ForwardVector; };
	void Intervals(const FVector& Origin,const FVector& Direction,float MaxDistanceCm,TArray<FInterval>& Result) const;
	void QueueBuild();
	void SpawnFragment(UE::Geometry::FDynamicMesh3&& Mesh,double VolumeCm3);
	TArray<float> Front,Back,AppliedFront,AppliedBack;
	TSharedPtr<FRobotCoreArmorBuild,ESPMode::ThreadSafe> ReadyMesh;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> ArmorMaterial;
	FVector LastDirection=FVector::ForwardVector;
	int32 Generation=0;
	bool bActive=true;
};
