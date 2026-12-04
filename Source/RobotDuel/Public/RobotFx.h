// Effects: one pooled host actor per world that runs simple mesh particles (glowing sparks and streaks,
// fireballs, beams, smoke puffs, shock rings, scorch marks) and a small pool of flash lights.
// Particles share the generated M_RD_FxAdd / M_RD_FxSmoke materials and get their colour through Custom
// Primitive Data, so hundreds of them cost very little. Swap any recipe for a Niagara system later: the
// combat code only calls URobotCombatSubsystem::Fx* and these helpers.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RobotFx.generated.h"

class UStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;
class UPointLightComponent;
class UPrimitiveComponent;
class USceneComponent;
class ARobotPawn;

/** Material actually struck by an ordinary projectile, independent of face orientation. */
enum class ERobotImpactSurface : uint8 { Soil, Concrete, Brick, Wood, Metal, Glass, Asphalt, Snow, Ice };

UENUM()
enum class ERobotFxLook : uint8
{
	/** additive glow (fire, sparks, tracers, beams) */
	Glow,
	/** Non-emissive steel chips lit by the arena. */
	Metal,
	/** lit translucent smoke */
	Smoke,
	/** additive ring on a flat plane (shock waves, markers) */
	Ring,
	/** dark burn mark on a flat plane */
	Scorch,
	/** Rough, non-metallic concrete/soil fragments. */
	Rubble,
	Soil, Brick, Wood, Glass, Asphalt,
	/** Age-animated, irregular flame tongues on oriented soft cards. */
	Flame,
	/** Frostpeak: clods of snow, chips of blue ice. */
	Snow, Ice,
	/** Hot air: draws nothing itself and bends the picture behind it (RobotHazeArt.cpp). Alpha is the strength. */
	Haze,
	/** Spent cartridge cases: polished brass lit by the arena (RobotGunFeel.cpp). */
	Brass
};

UENUM()
enum class ERobotFxShape : uint8 { Sphere, Cube, Cylinder, Plane, Shard };

/** One particle. Sizes in metres, positions in cm, velocity in m/s. */
USTRUCT()
struct FRobotParticle
{
	GENERATED_BODY()

	ERobotFxLook Look = ERobotFxLook::Glow;
	ERobotFxShape Shape = ERobotFxShape::Sphere;
	FVector Pos = FVector::ZeroVector;
	FVector Vel = FVector::ZeroVector;
	/** m/s^2 pulling down (negative floats up) */
	float Gravity = 0.f;
	/** 0 = still air. Above 0 the drag works against the moving air (RobotFireAir), so fire smoke, soot and
	 *  embers are carried off downwind instead of hanging where they were made. */
	float WindBorne = 0.f;
	/** Hot gas first expands along the impact, then begins to rise (seconds). */
	float BuoyancyDelay = 0.f;
	/** velocity damping per second */
	float Drag = 0.f;
	FQuat Rot = FQuat::Identity;
	/** spin around the particle's own up axis, rad/s */
	float Spin = 0.f;
	FVector Size0 = FVector(0.2f);
	FVector Size1 = FVector(0.2f);
	/** stretch a glow along its velocity (sparks); length in metres per m/s */
	float Stretch = 0.f;
	/** colour already multiplied by brightness for glows */
	FLinearColor Color0 = FLinearColor::White;
	FLinearColor Color1 = FLinearColor::White;
	float Alpha0 = 1.f;
	float Alpha1 = 0.f;
	/** fraction of the life spent fading in */
	float FadeIn = 0.f;
	/** alpha holds Alpha0 until this fraction of the life, then fades to Alpha1 */
	float Hold = 0.f;
	float Life = 0.3f;
	float Age = 0.f;
	/** Stable per-puff variation; age follows simulation time, including pause/slow motion. */
	float SmokePhase = 0.f, SmokeRoll = 0.f;
	/** World-space longitudinal axis of a flame; the card turns around it toward the camera. */
	FVector FlameAxis = FVector::UpVector;
	/** Short-lived body fire binds its root to the actual plate/joint, then sheds into world space. */
	TWeakObjectPtr<USceneComponent> FlameSource;
	FVector FlameLocalRoot=FVector::ZeroVector,FlamePreviousRoot=FVector::ZeroVector;
	FVector FlameSourceVelocity=FVector::ZeroVector,FlameWind=FVector::ZeroVector,FlameFlow=FVector::ZeroVector;
	FVector FlameNormal=FVector::ZeroVector,FlameLocalNormal=FVector::ZeroVector;
	float FlameBindTime=0.f;
	bool bSurfaceFlame=false,bFlameFirstTick=true;
	/** bounce off the floor (Z = 0) */
	bool bFloor = false;
	/** Bounded world traces for the larger solid impact fragments. */
	bool bWorldCollision = false;
	FVector CollisionFrom = FVector::ZeroVector;
	float Restitution = .25f, SurfaceFriction = .65f;
	uint8 Bounces = 0;

	UPROPERTY() TObjectPtr<UStaticMeshComponent> Comp;
};

USTRUCT()
struct FRobotFlashLight
{
	GENERATED_BODY()
	UPROPERTY() TObjectPtr<UPointLightComponent> Light;
	float Age = 0.f, Life = 0.f, Peak = 0.f;
};

UCLASS()
class ROBOTDUEL_API ARobotFxHost : public AActor
{
	GENERATED_BODY()
public:
	ARobotFxHost();
	virtual void Tick(float DeltaSeconds) override;

	/** The world's host (spawned on first use). */
	static ARobotFxHost* Get(const UObject* WorldContext);

	void Spawn(const FRobotParticle& P);
	int32 ParticleCount() const { return Live.Num(); }
	int32 ParticlePoolCount() const { return Live.Num()+FreeComps.Num(); }
	/** Reduce fine-particle counts near the pool limit, preserving the main impact plume. */
	float FineDetail() const { return FMath::Lerp(1.f, .5f, FMath::SmoothStep(.6f, 1.f, float(Live.Num()) / FMath::Max(1, MaxParticles))); }
#if !UE_BUILD_SHIPPING
	const TArray<FRobotParticle>& ReviewParticles() const { return Live; }
#endif
	/** Short light pulse. Intensity is roughly the old prototype scale (1 = muzzle flash). */
	void Flash(const FVector& Pos, const FLinearColor& Color, float Intensity, float RadiusM, float Life = 0.12f);
	/** Remove every particle (new match). */
	void Clear();

	/** Max live particles; the oldest are recycled past this. */
	int32 MaxParticles = 1100; // the tier II/III guns' effects (RobotWeaponFx.cpp) need headroom
	/** Max scorch marks left on the floor. */
	int32 MaxScorch = 40;

private:
	UStaticMeshComponent* TakeComp(ERobotFxLook Look, ERobotFxShape Shape);
	void Release(FRobotParticle& P);
	UStaticMesh* MeshFor(ERobotFxShape S) const;
	UMaterialInterface* MaterialFor(ERobotFxLook L);

	UPROPERTY() TArray<FRobotParticle> Live;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> FreeComps;
	UPROPERTY() TArray<FRobotFlashLight> Lights;
	UPROPERTY() TObjectPtr<UMaterialInterface> RingMat;
	UPROPERTY() TObjectPtr<UMaterialInterface> ScorchMat;
	UPROPERTY() TObjectPtr<UMaterialInterface> MetalMat;
	UPROPERTY() TObjectPtr<UMaterialInterface> RubbleMat;
	UPROPERTY() TMap<ERobotFxLook,TObjectPtr<UMaterialInterface>> FragmentMats;
	int32 NextLight = 0;
	int32 CollisionCursor = 0;
};

/** What a blast went off against: it shapes the fireball, the ejecta and the marks. */
enum class ERobotBlastSurface : uint8 { Air, Ground, Wall, Metal };

/** Where and how a round struck before it exploded. */
struct FRobotBlastHit
{
	/** Surface normal at the hit (points out of the surface). */
	FVector Normal = FVector::UpVector;
	/** Flight direction of the round into the surface (unit). */
	FVector Dir = FVector::ZeroVector;
	ERobotBlastSurface Surface = ERobotBlastSurface::Air;
	/** Exact contact point, when the explosion centre has been offset out of a surface. */
	FVector Point = FVector::ZeroVector;
	bool bHasPoint = false;
};

/** Ready-made effect recipes used by the combat code. All positions in cm, sizes in metres. */
struct ROBOTDUEL_API FRobotFx
{
	/** Annotate authored map pieces once, using their material and optional map key. */
	static void TagSurface(UPrimitiveComponent* Component,const FString& Hint=FString());
	static ERobotImpactSurface SurfaceAt(const FHitResult& Hit);
	/** Dust, clods, splinters or hard chips from an actual environment contact. */
	static void WorldImpact(const UObject* W,const FHitResult& Hit,const FVector& Direction,float Damage,ERobotImpactSurface Surface,float IncomingSpeedMs=0.f);
	/** A brief forward muzzle flame, separate from the impact/ejecta recipes. */
	static void Muzzle(const UObject* W, const FVector& Pos, const FVector& Direction, const FLinearColor& Color, float Scale, bool bEnergy = false);
	static void Sparks(const UObject* W, const FVector& Pos, const FLinearColor& Color, float Scale, const FVector& Normal = FVector::ZeroVector);
	/** Fine kinetic chips, paint/concrete dust and penetration spall. Adds no flash or audio.
	 * Direction is the incoming projectile direction; Normal points out of the struck surface. */
	static void ImpactDebris(const UObject* W, const FVector& Pos, const FVector& Direction, const FVector& Normal, float Damage, bool bPenetrated, bool bRicochet, ERobotBlastSurface Surface, float IncomingSpeedMs = 0.f);
	static void Beam(const UObject* W, const FVector& A, const FVector& B, const FLinearColor& Color, float WidthM, float Life, float Intensity = 1.f, bool bEndpointLight = true);
	/** An aerosol visual only; it does not seed another optical cloud. */
	static void Aerosol(const UObject* W, const FVector& Pos, float RadiusM, float Density, float Heat, bool bSmoke);
	static void Blast(const UObject* W, const FVector& Pos, float RadiusM, const FLinearColor& Color);
	/** Radial HE flash with surface-reflected gas and directional ejecta. Air bursts stay radial;
	 *  ground/wall hits lift dust and rubble, metal hits tear non-emissive armour fragments.
	 *  Smoke rises after the initial expansion. Hit = null probes nearby ground for secondary dust. */
	static void BlastAt(const UObject* W, const FVector& Pos, float RadiusM, const FLinearColor& Color, const FRobotBlastHit* Hit, float BurnK = 1.f);
	/** A pulse of light. bGlowBall false gives the light alone: a muzzle draws its own flash (RobotMuzzleFlash.h), and
	 *  the old glowing ball read there as a perfect white sphere. */
	static void Flash(const UObject* W, const FVector& Pos, const FLinearColor& Color, float Intensity, float RadiusM, bool bGlowBall = true);
	/** Flame and smoke licking off a burning part. */
	static void Fire(const UObject* W, const FVector& Pos, float Scale);
	/** Rendered locally on both authority and clients using their current articulated surface pose. */
	static void BurningPart(ARobotPawn* Robot,FName Key,int32 Tile=INDEX_NONE,float Scale=1.f);
	static void AttachedFire(const UObject* W,USceneComponent* Source,const FVector& SurfacePos,const FVector& Normal,const FVector& SourceVelocity,float Scale=1.f);
	/** Local visual packet shared by burning parts and travelling fuel jets. No damage or network event. */
	static void Flame(const UObject* W, const FVector& Pos, const FVector& Velocity, const FVector& Axis, float WidthM, float LengthM, float Life, float Intensity = 1.5f);
	/** Smoke off an open fire: carried by the wind, lit from below while it is young, black for burning fuel
	 *  (Soot 1) and grey for wood or a dying fire (Soot 0). Each machine makes its own: no network event. */
	static void FireSmoke(const UObject* W, const FVector& Pos, float SizeM, float Life, float Soot, const FVector& Vel, float Glow = 0.f);
	/** A glowing fleck lofted off a fire and carried by the wind; Fall > 0 for a burning drip that drops. No network event. */
	static void Ember(const UObject* W, const FVector& Pos, const FVector& Vel, float SizeM, float Life, float Fall = 1.4f);
	/** A puff of hot air that shimmers and rises (a muzzle that has just fired, a hot barrel). Strength 0..1.
	 *  Each machine makes its own: no network event. False when the shimmer material has not been generated. */
	static bool Haze(const UObject* W, const FVector& Pos, float SizeM, float Life, float Strength, const FVector& Vel = FVector(0, 0, 0.8f));
	/** A single smoke puff (trails, damaged parts). */
	static void Smoke(const UObject* W, const FVector& Pos, float SizeM, float Life, float Darkness = 0.15f, const FVector& Vel = FVector(0, 0, 1.2f));
	/** Burn mark on the floor under Pos. */
	static void Scorch(const UObject* W, const FVector& Pos, float RadiusM);
	/** Expanding ring on the floor. */
	static void ShockRing(const UObject* W, const FVector& Pos, float RadiusM, const FLinearColor& Color);
	/** Ground height under a point (cm), or false if there is no floor within MaxDownCm. */
	static bool GroundUnder(const UObject* W, const FVector& Pos, float MaxDownCm, FVector& OutGround);
};
