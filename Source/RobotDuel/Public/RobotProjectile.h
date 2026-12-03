// A travelling round: bullets, rockets, shells, plasma bolts, flame puffs, the hunter missile.
// Moves itself and line-traces each frame (like the prototype) so fast rounds never tunnel.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RobotCombat.h"
#include "RobotProjectile.generated.h"

class ARobotPawn;
class UStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;

UCLASS()
class ROBOTDUEL_API ARobotProjectile : public AActor
{
	GENERATED_BODY()
public:
	ARobotProjectile();
	void Init(ARobotPawn* InOwner, const FRobotShot& InShot, const FVector& Origin, const FVector& Dir);
	void SetHoming(ARobotPawn* Target, FName Key, float TurnDeg, float ConeCos);
	void ClearHoming() { bHoming = false; }
	/** The robot it is steering for, or null. */
	ARobotPawn* HomingOn() const { return bHoming ? HomingTarget.Get() : nullptr; }
	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** Shot down by point defence. */
	bool bKilled = false;
	/** Online client: a round drawn from a server event. It flies and looks the same but never deals damage. */
	bool bCosmetic = false;
	/** Online: the id the clients know this round by (0 = not announced). */
	uint16 NetId = 0;
	/** Server: tell the clients about this round (its current position and velocity). */
	void NetAnnounce();
	/** Online client: the round was already this many seconds into its flight when the server announced it. */
	void NetSetAge(float Age) { FlightAge = FMath::Max(0.f, Age); }
	TWeakObjectPtr<ARobotPawn> ShotOwner;
	FRobotShot Shot;
	/** m/s */
	FVector Vel = FVector::ZeroVector;
	/** Robots this round has already warned (RobotPerception::NoteIncomingRound). */
	TArray<TWeakObjectPtr<class ARobotPawn>> Warned;
	float Life = 1.f, MaxLife = 1.f, DmgMult = 1.f, Spin = 0.f;
	float FlightAge=0.f,PathDistanceM=0.f;
	int32 Bounces = 0;

	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Mesh;
	/** Exhaust flame / plasma halo. */
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Glow;
	UPROPERTY(VisibleAnywhere) TObjectPtr<class UPointLightComponent> Light;
	/** Rocket flight noise; it lives outside the actor so it can fade out after the hit. */
	UPROPERTY() TObjectPtr<class UAudioComponent> FlightSound;

private:
	void SetupLook();
	void TickLook(float Dt);
	float TrailT = 0.f, TrailEvery = 0.f, TrailSize = 0.f, TrailLife = 1.f, TrailDark = 0.3f, GlowBase = 0.f, LightBase = 0.f;
	FLinearColor GlowCol = FLinearColor::White;
	/** Bullets: tracer streak length / thickness (m), metres flown, and whether this round is a bright tracer. */
	float StreakLen = 0.f, StreakTh = 0.f, Travel = 0.f;
	bool bTracer = false;
	/** Bullets: no two rounds look alike. Length, width and brightness of this one, and how unevenly it burns. */
	float TraceLen = 1.f, TraceWide = 1.f, TraceBright = 1.f, TraceFlicker = 0.f, TracePhase = 0.f;
	/** Bullets: where it left the barrel, and whether it still has to throw its muzzle grains (decided once). */
	FVector MuzzlePos = FVector::ZeroVector;
	bool bGrainsDue = false;
	/** Plasma: the bolt's body and the tail it is pinched off with (RobotPlasma.h); the Glow is its halo. */
	UPROPERTY() TObjectPtr<UStaticMeshComponent> PlasmaHead;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> PlasmaTail;
	FLinearColor PlasmaCol = FLinearColor::White;
	float PlasmaSize = 0.f, PlasmaPhase = 0.f;
	void TickPlasmaLook(float Dt);
	/** Plasma (server): the bolt has a width. True when only part of it meets a robot; then Hit is where that part
	 *  lands, Stuck its share, and the rest leaves from SprayFrom along SprayDir carrying Carried. */
	bool Graze(class URobotCombatSubsystem* C, const FVector& Prev, const FVector& Seg, float LenCm, bool& bHit, FHitResult& Hit,
		float& Stuck, float& Carried, FVector& SprayFrom, FVector& SprayDir) const;
	/** Countdown for the tier II/III guns' own flight effects (RobotWeaponFx). */
	float FxT = 0.f;
	/** flame packets: time to the next warming of the trees it passes (server) */
	float HeatIn = 0.f;
	FLinearColor TracerCol = FLinearColor::White;
	/** Rockets: a slim airframe (body, nose, band, nozzle, fins) built from basic shapes. It rolls slowly in flight. */
	void BuildRocket(const FLinearColor& BodyCol, float S, bool bGuided, bool bHunter);
	UPROPERTY() TObjectPtr<class USceneComponent> Airframe;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> RocketParts;
	/** Rockets: the soft outer exhaust plume (the Glow is its white-hot core). */
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Plume;
	FLinearColor PlumeCol = FLinearColor::White;
	FVector PlumeSize = FVector::ZeroVector, CoreSize = FVector::ZeroVector;
	float RollDeg = 0.f, RollRate = 0.f, NozzleBackCm = 0.f, TrailSpacingM = 1.f, TrailFrom = 0.f, CloudT = 0.f;
	FVector LastNozzle = FVector::ZeroVector;
	bool bHasLastNozzle = false;
	void Steer(float Dt);
	void Bounce(const FHitResult& Hit, const FVector& Dir, const FVector& N);
	void Finish();
	TWeakObjectPtr<ARobotPawn> HomingTarget;
	FName HomingKey;
	float HomingTurn = 0.f; // rad/s
	float HomingCone = -2.f;
	bool bHoming = false;
};

/** Engine basic shapes used for the robots, props and effects. Loaded once; the game mode keeps hard references so they cook. */
struct ROBOTDUEL_API FRobotShapes
{
	static UStaticMesh* Cube();
	static UStaticMesh* Cylinder();
	static UStaticMesh* Sphere();
	static UStaticMesh* Plane();
	/** Engine cone (apex at +Z); rocket noses and nozzles. */
	static UStaticMesh* Cone();
	/** Shared, faceted fragment mesh; built once, eight triangles, no collision body. */
	static UStaticMesh* Shard();
	static UMaterialInterface* Material();
	/** Dynamic material on the basic-shape material with its "Color" parameter set. */
	static class UMaterialInstanceDynamic* Tinted(UObject* Outer, const FLinearColor& Color);
};
