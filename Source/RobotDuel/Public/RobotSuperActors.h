// Things a superpower leaves in the world: Aegis's Bulwark (an energy wall) and Corvid's Decoy (a moving copy).
// Both are flown by the server and replicated as plain actors; clients only draw them.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RobotPawn.h"
#include "RobotSuperActors.generated.h"

class UBoxComponent;
class UStaticMeshComponent;
struct FSuperDef;

/** An energy wall raised in front of an Aegis. It stops the enemy's shots (and their sight) until it has soaked its health;
 *  its own side shoots and looks straight through. It is not in the physics scene: URobotCombatSubsystem::FirstHit traces it by hand. */
UCLASS()
class ROBOTDUEL_API ARobotBulwark : public AActor
{
	GENERATED_BODY()
public:
	ARobotBulwark();
	/** Server: stand the wall Ahead m in front of Caster, facing where it faces. */
	void Init(ARobotPawn* Caster, const FSuperDef& D);
	virtual void Tick(float Dt) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** Nearest live wall in World that a ray from ShooterTeam meets within MaxCm (team -1 = no side: every wall blocks). */
	static bool Trace(const UWorld* World, const FVector& Origin, const FVector& Dir, float MaxCm, int32 ShooterTeam, FHitResult& Out);
	/** The side a shot or a look belongs to: a robot's, a drone's robot's, else -1. */
	static int32 TeamOf(const AActor* Actor);
	/** A shot or a blast struck it. Server only. */
	void Absorb(float Dmg, const FVector& Pt, ARobotPawn* Src);
	/** A blast of RadiusM went off at Pos: enemy walls in reach soak their share. Server only. */
	static void BlastAll(const UWorld* World, const FVector& Pos, float RadiusM, float Dmg, const ARobotPawn* Src);

	UPROPERTY(Replicated) int32 Team = -1;
	UPROPERTY(Replicated) float Hp = 1.f;
	UPROPERTY(Replicated) float MaxHp = 1.f;
	/** Half thickness (along its facing), half width and half height (cm). */
	UPROPERTY(Replicated) FVector HalfSize = FVector(15.f, 450.f, 250.f);
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> Box;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Field;
	TWeakObjectPtr<ARobotPawn> Caster;
	float Life = 0.f, HitGlow = 0.f, Age = 0.f;

private:
	static TArray<TWeakObjectPtr<ARobotBulwark>> Live;
	void Collapse();
};

/** A hologram of a Corvid that runs on along its heading. Enemy pilots it fools take it for the real robot. */
UCLASS()
class ROBOTDUEL_API ARobotDecoy : public AActor
{
	GENERATED_BODY()
public:
	ARobotDecoy();
	/** Server: copy Source and send the copy running along Dir (unit, flat) at SpeedMs. */
	void Init(ARobotPawn* Source, const FSuperDef& D, const FVector& Dir, float SpeedMs);
	virtual void Tick(float Dt) override;
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** The live decoy of Target that has fooled Observer, if any (server). */
	static ARobotDecoy* Fooling(const ARobotPawn* Observer, const ARobotPawn* Target);
	/** Observer has a line of sight to the copy. */
	bool SeenBy(const ARobotPawn* Observer) const;
	/** A shot struck it. Server only. */
	void Hurt(float Dmg, const FVector& Pt);
	FVector Centre() const;
	FVector Velocity() const { return Dir * Speed; }

	UPROPERTY(ReplicatedUsing = OnRep_Source) TObjectPtr<ARobotPawn> Source;
	UFUNCTION() void OnRep_Source();
	UPROPERTY(VisibleAnywhere) TObjectPtr<UBoxComponent> Box;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Copies;
	/** Enemy pilots that take it for the real robot. */
	TArray<TWeakObjectPtr<ARobotPawn>> Fooled;
	UPROPERTY(Replicated) FVector Dir = FVector::ForwardVector;
	/** m/s; 0 once something stopped it */
	UPROPERTY(Replicated) float Speed = 0.f;
	/** Height of its centre over the ground (cm). */
	UPROPERTY(Replicated) float Lift = 0.f;
	float Life = 0.f, Hp = 1.f;
	/** Shots from ShooterTeam pass through that side's own decoys. */
	static void IgnoreFriendly(struct FCollisionQueryParams& Query, int32 ShooterTeam, const UWorld* World);

private:
	static TArray<TWeakObjectPtr<ARobotDecoy>> Live;
	bool bBuilt = false;
	void BuildCopies();
	void Pop();
};
