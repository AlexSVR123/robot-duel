#pragma once

#include "CoreMinimal.h"
#include "RobotPawn.h"
#include "RobotMule.generated.h"

/** Stage-one infantry test article. Reuses the real projectile/damage system; no player economy or shopping. */
UCLASS()
class ROBOTDUEL_API ARobotMule : public ARobotPawn
{
	GENERATED_BODY()
public:
	ARobotMule();
	void BuildMule(int32 InTeam, bool bTrainingTarget = false);
	virtual void Tick(float Dt) override;
	void SetMarch(bool bOn);
	void SetFiring(bool bOn) { bWantsFire=bOn; }
	void SetTarget(ARobotPawn* Target) { FireTarget=Target; }
	void ConfigureLane(const TArray<FVector>& Route, ARobotPawn* EnemyHeadquarters, float LateralCm);
	void StopLane();
	void SetLaneCeasefire(bool bOn) { bLaneCeasefire=bOn; }
	bool InLaneMode() const { return bLaneMode; }
	FString LaneState() const;
	int32 LaneWaypoint() const { return RouteIndex; }
	float BlockedSeconds=0.f;
	int32 BlockedRecoveries=0;
	void ProbeShot(ARobotMule* Victim, float Damage);
	float MaxFootSlideCm=0.f, MaxAimErrorDeg=0.f;
	int32 ShotsAfterDeath=0, DeathTransitions=0;
	float Age=0.f;
	float WalkDistanceM=0.f;
	bool IsMarching() const { return bMarch; }
	bool WantsFire() const { return bWantsFire; }
	FVector MuzzlePoint() const;
private:
	void Simulate(float Dt,bool bApplyPose);
	void ThinkLane();
	FVector LaneSteering(float Dt);
	UStaticMeshComponent* PartMesh(const FString& Name,USceneComponent* Parent);
	void Animate(float Dt,bool bApplyPose=true);
	void Segment(UStaticMeshComponent* C,const FVector& A,const FVector& B,float AuthoredLengthCm);
	void TwoBone(const FVector& Root,const FVector& Tip,float Upper,float Lower,const FVector& Hint,FVector& Knee) const;
	UPROPERTY() TObjectPtr<USceneComponent> GunPivot;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Thighs;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Shins;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Feet;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> UpperArms;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Forearms;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Hands;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> PelvisMesh;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> ChestMesh;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> HeadMesh;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> GunMesh;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Skin;
	TWeakObjectPtr<ARobotPawn> FireTarget;
	TWeakObjectPtr<ARobotPawn> EnemyHQ;
	TArray<FVector> LaneRoute;
	int32 RouteIndex=0;
	float LaneOffset=0.f,ThinkAt=0.f,ReactionUntil=0.f,StuckAt=0.f;
	FVector MoveDirection=FVector::ForwardVector;
	bool bLaneMode=false,bLaneStopped=false,bLaneCeasefire=false;
	FVector Origin=FVector::ZeroVector,LastActor=FVector::ZeroVector;
	FVector Planted[2],SwingStart[2],SwingEnd[2];
	FVector LastRenderedFoot[2];
	bool bLastStance[2]={false,false};
	float WalkDirection=1.f;
	float PreviousPhase[2]={0.f,0.5f},Gait=0.f,WalkSpeed=0.f,WeaponClock=0.f,ShotCd=0.f,Recoil=0.f,DeathAge=0.f;
	int32 DeadShotCount=0;
	bool bMarch=false,bWantsFire=false,bWasDead=false,bFeetReady=false,bDummy=false;
};
