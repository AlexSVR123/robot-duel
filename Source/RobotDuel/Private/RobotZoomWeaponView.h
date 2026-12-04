// Owner-only optical reference. The simulated guns and their muzzles never move.
#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RobotZoomWeaponView.generated.h"

class ARobotPawn;
class UCameraComponent;
class UPrimitiveComponent;
class USceneComponent;
class UStaticMeshComponent;

USTRUCT()
struct FRobotZoomMuzzleReference
{
 GENERATED_BODY()
 FName Part;
 TWeakObjectPtr<USceneComponent> Tip;
 float SeenShot=-10.f,Until=-10.f;
 UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Pieces;
};

UCLASS(Transient)
class URobotZoomWeaponView : public UActorComponent
{
 GENERATED_BODY()
public:
 URobotZoomWeaponView();
 void UpdateView(ARobotPawn* Pawn, UCameraComponent* Camera, float ReferenceFov);
 void Restore();
 virtual void TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* Fn) override;
 virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
 void SyncMeshes();
 void SyncMuzzles();
 UPROPERTY() TObjectPtr<ARobotPawn> Robot;
 UPROPERTY() TObjectPtr<UCameraComponent> Lens;
 UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Copies;
 UPROPERTY() TArray<FRobotZoomMuzzleReference> Muzzles;
 TArray<TWeakObjectPtr<UStaticMeshComponent>> Sources;
 TMap<TWeakObjectPtr<UPrimitiveComponent>, uint8> Hidden;
 float OldFov = 90.f;
 bool OldEnableFov = false;
};
