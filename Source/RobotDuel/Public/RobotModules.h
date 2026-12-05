// Active modules, ported from the prototype:
//   - drones: repair (heals with a beam from a pool), patch (lands on the part and welds it), gun, laser and
//     rocket drones (orbit the enemy and shoot when it is in reach) and kamikaze drones (flying bombs launched
//     every few seconds). Drones can be shot down; blasts and arc bolts hurt them too.
//   - energy shield: a force field round the robot that soaks hits before the armour, recharges after a delay,
//     collapses when drained and reboots at half strength. Lasers and railguns partly burn through, flames
//     pass, soaking heats the reactor (DATA.rules.shield). It is drawn as a faint blue honeycomb that lights up where it
//     is struck (RobotShieldField.h); the robot's own rounds go out through a window that opens for them.
//   - smoke launcher: pops a smoke screen when the core is dropping fast or the robot is badly hurt with the
//     enemy close. Shots fired into or out of a screen scatter 3.5x wider and the AI aims worse at a robot in it.
//   - point defence: a small turret that shoots at incoming rockets / shells and enemy drones.
// URobotModuleComponent sits on every robot and runs its modules; ARobotDrone is one drone;
// URobotModulesSubsystem keeps the world's drones and smoke screens.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "Components/ActorComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "RobotDuelTypes.h"
#include "RobotShieldField.h"
#include "RobotModules.generated.h"

class ARobotPawn;
class USphereComponent;
class UStaticMeshComponent;
class UPointLightComponent;

UENUM()
enum class ERobotDroneKind : uint8 { Repair, Patch, Gun, Laser, Rocket, Kamikaze };

UCLASS()
class ROBOTDUEL_API ARobotDrone : public AActor
{
	GENERATED_BODY()
public:
	ARobotDrone();
	void Init(ARobotPawn* InRobot, ERobotDroneKind InKind, const FModuleMk& InM, int32 InIdx);
	virtual void Tick(float Dt) override;

	/** Kind: the weapon kind that hit it ("bullet", "beam", "rail", ...), "blast" for a blast, empty when unknown. */
	void Hurt(float Dmg, ARobotPawn* Src, const FString& HitKind = FString());
	/** Shot down (a kamikaze drone still goes off, weaker). */
	void Kill(ARobotPawn* Src, bool bQuiet = false);
	void Detonate(const FVector& P, float Power = 1.f);

	static FString Label(ERobotDroneKind K);
	static FLinearColor KindColor(ERobotDroneKind K);
	bool IsArmed() const { return Kind == ERobotDroneKind::Gun || Kind == ERobotDroneKind::Laser || Kind == ERobotDroneKind::Rocket; }
	bool IsFixer() const { return Kind == ERobotDroneKind::Repair || Kind == ERobotDroneKind::Patch; }

	// ---- drone armour (docs/BALANCE.md, rules.droneArmor) ----
	/** What the robot's defensive modules give one drone. */
	struct FGuard
	{
		/** chance a bullet or rail round glances off (deflector coating) */
		float Glance = 0.f;
		/** share the reactive charge takes off a heavy hit, and whether it has gone off */
		float Cut = 0.f;
		bool bReactiveSpent = false;
		/** the drone's own field (energy shield) */
		float FieldHp = 0.f;
	};
	struct FHitSplit { float Hull = 0.f, Field = 0.f; bool bGlance = false, bReactive = false; };
	/** Hit point factor from the owner's guns: the best of tier factor x (1 + MK/grade bonus x LevelFollow), 1..MaxScale. */
	static float GearScale(const FDroneArmorRules& A, int32 FuseTier, float DamageMult);
	static float GearScale(const FDroneArmorRules& A, const ARobotPawn* Owner);
	/** Where a hit's damage goes. Roll: 0..1, decides a glance. Spends the reactive charge and the field. */
	static FHitSplit Filter(const FRulesDef& R, FGuard& G, const FString& HitKind, float Dmg, float Roll);
	/** Takes up the owner's defensive modules (perks may come after the drone was built). */
	void RefreshGuard();
	FGuard Guard;
	float GearMult = 1.f, FieldMax = 0.f, FieldRegen = 0.f, FieldDelay = 0.f, FieldIdle = 99.f;
	bool bFieldSet = false;
	/** world seconds: built, first hurt (-1: never) */
	float BornAt = 0.f, FirstHurtAt = -1.f;

	bool bAlive = true;
	TWeakObjectPtr<ARobotPawn> Robot;
	ERobotDroneKind Kind = ERobotDroneKind::Repair;
	FModuleMk M;
	int32 Idx = 0;
	float Hp = 1.f, MaxHp = 1.f, Pool = 0.f, Life = 1e9f;
	/** m/s */
	FVector Vel = FVector::ZeroVector;
	/** What a repair / patch drone is working on. */
	bool bHasTarget = false;
	FName TPart;
	int32 TTile = INDEX_NONE;

	UPROPERTY(VisibleAnywhere) TObjectPtr<USphereComponent> Collision;

	// ---- online: the server flies the drone, clients draw it from these ----
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	UPROPERTY(ReplicatedUsing = OnRep_DroneInfo) uint8 RepKind = 0;
	UPROPERTY(ReplicatedUsing = OnRep_DroneInfo) TObjectPtr<ARobotPawn> RepRobot;
	UPROPERTY(Replicated) FVector_NetQuantize RepLoc;
	/** yaw in 1/256 turns, health 0..255 */
	UPROPERTY(Replicated) uint8 RepYaw = 0;
	UPROPERTY(Replicated) uint8 RepHp = 255;
	UFUNCTION() void OnRep_DroneInfo();

private:
	void NetClientTick(float Dt);
	bool bNetLook = false, bNetJoined = false;
	void BuildLook();
	void FireAt(const FVector& Dir, float SpreadDeg);
	void Heal(const FVector& TargetPos, float Dt, bool bBeam);
	FVector Home() const;
	void Steer(const FVector& Goal, float Speed, float Acc, float Dt);
	void Sync(float Dt);
	float Phase = 0.f, Cd = 1.f, Yaw = 0.f, Retarget = 0.f, BeamT = 0.f, HealAcc = 0.f, HealT = 0.9f, ZapT = 0.f;
	bool bEngaged = false;
	bool bDocked = false, bHasDock = false;
	TWeakObjectPtr<USceneComponent> DockComp;
	FVector DockLocal = FVector::ZeroVector;
	TOptional<FVector> Face;
	UPROPERTY() TObjectPtr<USceneComponent> Look;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Rotors;
	UPROPERTY() TObjectPtr<UPointLightComponent> Light;
};

UCLASS()
class ROBOTDUEL_API URobotModuleComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	URobotModuleComponent();
	static URobotModuleComponent* Of(const AActor* A);
	/** Spawn the robot's active modules from its stats. */
	void Setup(ARobotPawn* InRobot);
	/** One more module (a perk). */
	void AddModule(const FFittedModule& Mod);
	virtual void TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	// ---- energy shield ----
	bool HasShield() const { return bShield; }
	bool ShieldUp() const { return bShield && bShieldUp && !bBroken; }
	float ShieldHp = 0.f, ShieldMax = 0.f, ShieldReboot = 0.f;
	FModuleMk ShieldM;
	/** Centre (cm) and radii (cm: horizontal, vertical) of the field. */
	FVector ShieldCentre() const;
	FVector2D ShieldRadii() const;
	/** Where the segment A..B first enters the field from outside (0..1 along it). */
	bool ShieldSegment(const FVector& A, const FVector& B, float& OutT) const;
	/** A hit on the field at Pt. Returns the damage that gets through (the kind's pass share plus overflow). */
	float ShieldHit(ARobotPawn* Src, const FString& Kind, const FVector& Pt, float Dmg);
	void CollapseShield();
	/** Online client: the field state from the server. */
	void NetShield(float Hp, bool bUp, bool bBrokenNow);
	bool IsShieldBroken() const { return bBroken; }
	/** A blast at Pos: share of its damage that reaches the robot (1 = no field in the way). */
	float BlastThrough(const FVector& Pos, float RadiusM, float Dmg, ARobotPawn* Src);
	/** Show a hit on the field at WorldPt (visual only): the struck cells light up and a ring runs out. ShieldHit calls it;
	 *  online clients get it as an event. Strength from RobotShieldField::HitStrength. */
	void ShieldFlash(const FVector& WorldPt, float Strength);
	/** Where a round fired from Muzzle along Dir leaves the field (false: no field up, or the muzzle is already outside it). */
	bool ShieldExitPoint(const FVector& Muzzle, const FVector& Dir, FVector& Out) const;
	/** The robot fires from inside its own field. Like a synchroniser timing a gun through a propeller, the field opens a
	 *  window of about one cell where the round goes out, for a moment; a burst holds it open. Nothing gets in through it:
	 *  the field still stops every enemy round. Server and offline; clients get it as a ShieldHit event with F0 = -1. */
	void ShieldShotOut(const FVector& Muzzle, const FVector& Dir);
	/** Show the window at WorldPt (visual only); Age > 0 shows it that many seconds after the round (the shield review). */
	void ShieldWindow(const FVector& WorldPt, float Age = 0.f);
	/** The window is open (a round of its own went out in the last ExitLife seconds). */
	bool IsShieldWindowOpen() const { return !ShieldExitDir.IsZero() && ShieldExitAge < RobotShieldField::ExitLife; }
	/** The hits the field is showing (direction in the shell's own space, strength, age). */
	RobotShieldField::FRipple ShieldRipples[RobotShieldField::MaxRipples];
	/** How fast the field's look runs (1). The shield review sets 0 to hold one moment of a hit for a picture. */
	float ShieldLookRate = 1.f;
	/** The field's mesh (null without a shield or without the generated effect materials). */
	UStaticMeshComponent* ShieldComponent() const { return ShieldMesh; }
	/** It is drawn as the honeycomb field (false: the old glowing ellipsoid, rd.ShieldField 0 or no generated material). */
	bool IsHoneycombShield() const { return bHexLook; }

	// ---- drones ----
	UPROPERTY() TArray<TObjectPtr<ARobotDrone>> Drones;
	int32 LiveDrones() const;
	/** Sequential drone servicing. Progress is simulation time, retained through refits. */
	int32 MissingDrones()const;
	float DroneRebuildFraction()const{return DroneBuildProgress;}
	float DroneRebuildSeconds()const;
	bool AtDroneServiceBase()const;
	void CopyDroneStateFrom(URobotModuleComponent* Previous);
	/** A repair or patch drone with repair left: the AI backs off to get patched up. */
	bool HasFixer() const;
	bool bKz = false;
	int32 KzLeft = 0;
	float KzT = 0.f;
	FModuleMk KzM;
	bool bPd = false;
	float PdCd = 0.5f;
	FModuleMk PdM;
	bool bSmk = false;
	float SmkCd = 4.f, SmkT = 0.f, SmkCore = -1.f, SmkDrop = 0.f;
	FModuleMk SmkM;

	// ---- repairs for repair and patch drones ----
	bool RepairTarget(const ARobotDrone* Self, FName& OutPart, int32& OutTile) const;
	bool StillNeeds(FName Part, int32 Tile) const;
	FVector TargetPos(FName Part, int32 Tile) const;
	USceneComponent* TargetComp(FName Part, int32 Tile) const;
	float Repair(FName Part, int32 Tile, float Amt);

	/** One-line module status for the HUD (empty when the robot has no active modules). */
	FString StatusLine() const;

private:
	struct FRestoreSlot{ERobotDroneKind Kind;FModuleMk Mk;int32 Index=0;TWeakObjectPtr<ARobotDrone> Drone;};
	TArray<FRestoreSlot> RestoreSlots;
	float DroneBuildProgress=0.f;
	bool bRebuildingDrone=false;
	void TickDroneRebuild(float Dt);
	void TickFight(float Dt);
	void TickShield(float Dt);
	void ShieldLook(float Dt);
	void PointDefence(float Dt);
	ARobotDrone* SpawnDrone(ERobotDroneKind K, const FModuleMk& Mk, int32 I);
	TWeakObjectPtr<ARobotPawn> Robot;
	bool bShield = false, bShieldUp = true, bBroken = false;
	float ShieldIdle = 9.f, ShieldGlow = 0.f, ShieldClock = 0.f, ShieldBoot = 1.f, ShieldCollapse = 0.f;
	bool bHexLook = false, bLookSet = false;
	/** The window for the robot's own rounds: its direction in the shell's own space (zero: shut) and its age. */
	FVector3f ShieldExitDir = FVector3f::ZeroVector;
	float ShieldExitAge = RobotShieldField::ExitLife;
	/** When and where the server last told the clients about the window (a burst would send it on every round). */
	double ShieldExitSentAt = -1.0;
	FVector ShieldExitSentDir = FVector::ZeroVector;
	/** Put the honeycomb or the old ellipsoid on the field's mesh. */
	void UseShieldLook(bool bHex);
	UPROPERTY() TObjectPtr<UStaticMeshComponent> ShieldMesh;
};

UCLASS()
class ROBOTDUEL_API URobotModulesSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	static URobotModulesSubsystem* Get(const UObject* WorldContext);
	virtual void Tick(float Dt) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(URobotModulesSubsystem, STATGROUP_Tickables); }

	void AddDrone(ARobotDrone* D) { Drones.AddUnique(D); }
	TArray<ARobotDrone*> AllDrones() const;
	/** Live drones that do not belong to Team. */
	TArray<ARobotDrone*> HostileDrones(int32 Team) const;

	/** One drone shot down by an enemy, for the bot match balance counters (kamikaze drones are left out). */
	struct FDroneDown { int32 Team = 0, OwnerTier = 0, KillerTier = 0; float Life = 0.f, Ttk = 0.f, MaxHp = 0.f; };
	TArray<FDroneDown> Downs;

	struct FSmokeScreen { FVector Pos = FVector::ZeroVector; float RadiusCm = 600.f; float T = 6.f; float Fx = 0.f; float Delay = 0.5f; };
	TArray<FSmokeScreen> Smokes;
	/** Inside a smoke screen (2D, like the prototype). */
	bool InSmoke(const FVector& P) const;
	void DeploySmoke(ARobotPawn* R, const FModuleMk& Mk);
	void Clear() { Smokes.Reset(); }

private:
	TArray<TWeakObjectPtr<ARobotDrone>> Drones;
};
