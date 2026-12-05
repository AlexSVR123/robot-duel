// The robot: a modular mech built from a loadout. Port of the prototype's Robot class.
// Modular Bastion art retains separate meshes for every damageable part and armor tile.
// Engine primitives remain available as a fallback if an art asset is unavailable.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Pawn.h"
#include "RobotDuelTypes.h"
#include "RobotDuelData.h"
#include "RobotNet.h"
#include "RobotMastery.h"
#include "RobotRotary.h"
#include "RobotGait.h"
#include "RobotLegFit.h"
#include "RobotKneel.h"
#include "RobotHeatCue.h"
#include "RobotLossCause.h"
#include "RobotPawn.generated.h"

class UBoxComponent;
class USpringArmComponent;
class UCameraComponent;
class UStaticMeshComponent;
class UMaterialInstanceDynamic;
class UPrimitiveComponent;
class UStaticMesh;
class UDecalComponent;
class URobotCoreArmor;
class UAudioComponent;
class USpotLightComponent;
struct FRobotHullCooling;

UENUM(BlueprintType)
enum class ERobotPartKind : uint8 { Cockpit, Torso, Arm, Leg, Weapon };

USTRUCT(BlueprintType)
struct FRobotPart
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName Key;
	UPROPERTY(BlueprintReadOnly) ERobotPartKind Kind = ERobotPartKind::Torso;
	UPROPERTY(BlueprintReadOnly) FString Label;
	UPROPERTY(BlueprintReadOnly) float Hp = 0.f;
	UPROPERTY(BlueprintReadOnly) float MaxHp = 1.f;
	UPROPERTY(BlueprintReadOnly) float Armor = 0.f;
	UPROPERTY(BlueprintReadOnly) float Ric = 0.f;
	UPROPERTY(BlueprintReadOnly) bool bDestroyed = false;
	UPROPERTY(BlueprintReadOnly) bool bDetached = false;
	/** Weapon parts: the slot they sit in. */
	UPROPERTY(BlueprintReadOnly) FString Slot;
	/** Meshes that belong to this hit zone (for tinting and detaching). */
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Meshes;
	/** Component whose world position is "where the part is". */
	UPROPERTY() TObjectPtr<USceneComponent> Aim;

	/** Damped shoulder reaction in degrees. Damage affects the actual firing direction. */
	FVector JointAngle = FVector::ZeroVector, JointVelocity = FVector::ZeroVector;
	float ImpactImpulse = 0.f;
	FVector ImpactPoint = FVector::ZeroVector, ImpactDir = FVector::ForwardVector;
	float ImpactTime = -100.f;
	bool bShellOpen = false;

	/** Alive for damage purposes: cockpit and core keep taking hits after they break. */
	bool IsAlive() const { return !bDetached && (!bDestroyed || Kind == ERobotPartKind::Cockpit || Kind == ERobotPartKind::Torso); }
};

USTRUCT(BlueprintType)
struct FArmorTile
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FName Zone;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Mesh;
	/** Lazily allocated experimental Core panel. Its live material field is ballistic authority. */
	UPROPERTY() TObjectPtr<URobotCoreArmor> CoreArmor;
	UPROPERTY(BlueprintReadOnly) bool bFront = false;
	UPROPERTY(BlueprintReadOnly) float Hp = 0.f;
	UPROPERTY(BlueprintReadOnly) float MaxHp = 1.f;
	UPROPERTY(BlueprintReadOnly) float Armor = 0.f;
	UPROPERTY(BlueprintReadOnly) float Ric = 0.f;
	UPROPERTY(BlueprintReadOnly) int32 Stage = 0;
	UPROPERTY(BlueprintReadOnly) bool bAlive = true;
	/** Reactive armour already blown on this plate. */
	UPROPERTY(BlueprintReadOnly) bool bEra = false;
	UPROPERTY() FLinearColor Base = FLinearColor::Gray;
	FVector LastHitLocal = FVector::ZeroVector;
	FTransform RestTransform;
	bool bHasRestTransform = false;
	float CoreObservedHp = 0.f;
	/** 0..1: soot burnt onto the plate by a fire on it; it stays for the rest of the match */
	float Soot = 0.f;
};

struct FRobotThermalProfile
{
	float Capacity = 1.f, Cooling = 1.f, PulseHeat = 0.f, Recovery = 0.f;
};

USTRUCT(BlueprintType)
struct FRobotWeapon
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FFittedWeapon Fit;
	UPROPERTY(BlueprintReadOnly) FName PartKey;
	UPROPERTY(BlueprintReadOnly) float Cd = 0.3f;
	UPROPERTY(BlueprintReadOnly) int32 SalvoLeft = 0;
	UPROPERTY(BlueprintReadOnly) float SalvoT = 0.f;
	UPROPERTY(BlueprintReadOnly) float LastShot = -9.f;
	UPROPERTY(BlueprintReadOnly) float LocalHeat = 0.f;
	UPROPERTY(BlueprintReadOnly) float RecoveryLeft = 0.f;
	UPROPERTY(BlueprintReadOnly) bool bThermalLocked = false;
	/** Overheat latch (rules.overheatResume, copied here each tick as HeatResume): a shot that leaves no room for the
	 *  next pulse locks the gun until it has cooled to that share of its capacity, not just by one pulse. 0 = the
	 *  old throttle. A gun whose store holds little more than one pulse unlocks at the same heat either way. */
	UPROPERTY(BlueprintReadOnly) bool bHeatLatched = false;
	float HeatResume = 0.f;
	UPROPERTY(BlueprintReadOnly) float LastBeamEfficiency = 1.f;
	UPROPERTY(BlueprintReadOnly) float LastDustTransmission = 1.f;
	float HeatFxTime = 0.f;
	/** Continuous beam dwell: the spot it is held on (in the struck component's own space, so tracking a moving
	 *  robot still counts), how long it has stayed there, and the damage shown so far. */
	TWeakObjectPtr<UPrimitiveComponent> DwellComp;
	FVector DwellLocal = FVector::ZeroVector;
	float DwellT = 0.f, DwellLast = -9.f, DwellShown = 0.f, DwellShowT = 0.f, HoldFxT = 0.f;
	/** Self-heating feedback: the overheat warning was given / the gun was locked last frame / emitter glow timer. */
	bool bHeatWarned = false, bWasLocked = false;
	float GlowFxT = 0.f;
	/** What this gun's heat shows to anyone watching (RobotHeatCue.h), and the timer of its steady vent steam.
	 *  Each machine keeps its own copy from the heat it has (online: the replicated heat and lock). */
	FRobotHeatCue HeatCue;
	float SteamT = 0.f;
	/** 0..1: how hot the held spot is (HUD and effects). */
	float DwellHeat() const;
	FRobotThermalProfile ThermalProfile() const;
	float HeatFraction() const;
	bool HasShotHeatRoom(float Tolerance = KINDA_SMALL_NUMBER) const;
	/** The heat at which a latched gun unlocks: HeatResume of its capacity, but never above the one-pulse room. */
	float LatchHeat() const;
	/** The latch costs more than the throttle would: the gun waits below the one-pulse room. */
	bool LatchBites() const;
	float HeatWaitSeconds() const;
	void CoolWeapon(float Dt, float CoolingScale = 1.f);
	void AddShotHeat();
	UPROPERTY() TObjectPtr<USceneComponent> Muzzle;
	/** Physical bore tips; kept separate from the central aim/recoil reference above. */
	UPROPERTY() TArray<TObjectPtr<USceneComponent>> BarrelMuzzles;
	uint32 ShotSequence = 0;
	FRobotRotaryState Rotary;
	USceneComponent* ShotMuzzle() const;
	FVector ShotOrigin() const;
	FVector ShotDirection() const;
	/** 'L', 'R' or 'S' (shoulders): which trigger fires it. */
	TCHAR Group = 'L';
};

/** What the pilot (player or AI) asks the robot to do this frame. */
USTRUCT(BlueprintType)
struct FRobotInput
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadWrite) float Throttle = 0.f;
	UPROPERTY(BlueprintReadWrite) float Turn = 0.f;
	UPROPERTY(BlueprintReadWrite) float Strafe = 0.f;
	UPROPERTY(BlueprintReadWrite) bool bHasAim = false;
	/** World-space aim point (cm). */
	UPROPERTY(BlueprintReadWrite) FVector Aim = FVector::ZeroVector;
	/** Experimental assisted aim is currently visible. Velocity is observed target motion in m/s. */
	bool bPartLock = false;
	FVector PartLockVelocity = FVector::ZeroVector;
	UPROPERTY(BlueprintReadWrite) bool bFireL = false;
	UPROPERTY(BlueprintReadWrite) bool bFireR = false;
	UPROPERTY(BlueprintReadWrite) bool bFireS = false;
	UPROPERTY(BlueprintReadWrite) bool bSuper = false;
	/** The pilot wants to be down on both knees (RobotKneel.h). Offline only; not sent over the network. */
	bool bKneel = false;
};

/** Compact remote presentation: drive intent arrives before the first shot. */
USTRUCT()
struct FRobotNetRotor
{
	GENERATED_BODY()
	UPROPERTY() uint8 Speed = 0;
	UPROPERTY() uint16 Phase = 0;
	UPROPERTY() bool bDrive = false;
	UPROPERTY() uint32 ShotSequence = 0;
};

USTRUCT(BlueprintType)
struct FRobotTally
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) float Dmg = 0.f;
	/** Match totals, retained through war refits and respawns. */
	UPROPERTY(BlueprintReadOnly) int32 Kills = 0;
	UPROPERTY(BlueprintReadOnly) int32 Deaths = 0;
	UPROPERTY(BlueprintReadOnly) int32 Shots = 0;
	UPROPERTY(BlueprintReadOnly) int32 Hits = 0;
	UPROPERTY(BlueprintReadOnly) int32 Parts = 0;
	UPROPERTY(BlueprintReadOnly) int32 Plates = 0;
	UPROPERTY(BlueprintReadOnly) int32 Rics = 0;
	/** Enemy drones shot down. */
	UPROPERTY(BlueprintReadOnly) int32 Drones = 0;
	/** Control points this robot stood on when its team took them. */
	UPROPERTY(BlueprintReadOnly) int32 Captures = 0;
	// ---- the results table (RobotMatchStats.h, RobotMatchScore.h), decided on the host ----
	/** Enemies it hurt enough, shortly before someone else took them out (rules.matchScore.assistShare / assistWindow). */
	UPROPERTY(BlueprintReadOnly) int32 Assists = 0;
	/** Seconds on a control point during the fight, and the part of them with an enemy on the point too. */
	UPROPERTY(BlueprintReadOnly) float PointTime = 0.f;
	UPROPERTY(BlueprintReadOnly) float ContestTime = 0.f;
	/** Seconds up during the fight, and the part of them in combat: it dealt or took damage within rules.matchScore.combatWindow. */
	UPROPERTY(BlueprintReadOnly) float AliveTime = 0.f;
	UPROPERTY(BlueprintReadOnly) float CombatTime = 0.f;
	/** The longest kill streak without dying and the most kills in one run (RobotHitCallouts.h). */
	UPROPERTY(BlueprintReadOnly) int32 BestStreak = 0;
	UPROPERTY(BlueprintReadOnly) int32 BestChain = 0;
	/** The first kill of the match; times it was the last one standing; times it held off several attackers. */
	UPROPERTY(BlueprintReadOnly) bool bFirstKill = false;
	UPROPERTY(BlueprintReadOnly) int32 LastStanding = 0;
	UPROPERTY(BlueprintReadOnly) int32 HeldLine = 0;
	/** Activity: metres covered, seconds closing in on an enemy, seconds near a control point, seconds pressing a point
	 *  (firing on enemies on it, or fighting near one the team holds), salvage picked up. */
	UPROPERTY(BlueprintReadOnly) float Distance = 0.f;
	UPROPERTY(BlueprintReadOnly) float PursuitTime = 0.f;
	UPROPERTY(BlueprintReadOnly) float NearPointTime = 0.f;
	UPROPERTY(BlueprintReadOnly) float PressureTime = 0.f;
	UPROPERTY(BlueprintReadOnly) int32 Loot = 0;
};

struct FRobotBurn
{
	FName Key;
	int32 Tile = INDEX_NONE;
	float Dps = 0.f;
	float T = 0.f;
	TWeakObjectPtr<class ARobotPawn> Src;
	float Acc = 0.f;
	float Ft = 0.7f;
};

/** What the guidance computer / AI is pointing at. */
struct FRobotAimTarget
{
	TWeakObjectPtr<class ARobotPawn> Robot;
	FName Key;
	bool IsSet() const { return Robot.IsValid(); }
};

struct FRobotPalette
{
	FLinearColor Primary, Dark, Accent, Glow, Tile;
};

/** Which part / plate a mesh belongs to. */
/** A glowing part of a fusion gun (coil rings, heat bands, pilot lights): brightens with heat and as it fires. */
struct FRobotGunGlow
{
	TWeakObjectPtr<UStaticMeshComponent> Comp;
	FLinearColor Color = FLinearColor::White;
	float Bright = 1.f;
};

struct FHitZoneRef
{
	FName Zone;
	int32 Tile = INDEX_NONE;
};

class URobotModuleComponent;

UCLASS()
class ROBOTDUEL_API ARobotPawn : public APawn
{
	GENERATED_BODY()
public:
	ARobotPawn();

	/** Build the robot. Call right after spawning. GetState gives grade/level/MK per item (nullptr = all Common, MK1). */
	void InitRobot(int32 InTeam, const FRobotLoadout& InLoadout, const FItemStateFn& GetState, const FString& InName);
	/** Put the robot on the ground at (x, y) in cm, facing Yaw (radians, Unreal yaw). */
	void Place(const FVector2D& XY, float Yaw);
	/** Convert an eligible front Core panel when rd.CoreDynamicArmor is enabled. Force is for controlled tests. */
	URobotCoreArmor* EnsureCoreArmor(int32 TileIndex, bool bForce = false);

	virtual void Tick(float DeltaSeconds) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	// ---- identity ----
	UPROPERTY(BlueprintReadOnly, Category = "Robot") int32 Team = 0;
	UPROPERTY(BlueprintReadOnly, Category = "Robot") FString RobotName;
	UPROPERTY(BlueprintReadOnly, Category = "Robot") FRobotLoadout Loadout;
	UPROPERTY(BlueprintReadOnly, Category = "Robot") FRobotStats Stats;
	UPROPERTY(BlueprintReadOnly, Category = "Robot") FLinearColor TeamColor = FLinearColor::Blue;

	// ---- state ----
	UPROPERTY(BlueprintReadOnly, Category = "Robot") TMap<FName, FRobotPart> Parts;
	UPROPERTY(BlueprintReadOnly, Category = "Robot") TArray<FArmorTile> Tiles;
	UPROPERTY(BlueprintReadOnly, Category = "Robot") TArray<FRobotWeapon> Weapons;
	UPROPERTY(BlueprintReadOnly, Category = "Robot") float PilotHp = 100.f;
	UPROPERTY(BlueprintReadOnly, Category = "Robot") float PilotMax = 100.f;
	UPROPERTY(BlueprintReadOnly, Category = "Robot") float Heat = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Robot") bool bOverheated = false;
	/** rules.overheatResume, copied each tick. Above 0 an overheated core is a latch: every gun that costs core heat
	 *  stays locked until the core has cooled to this share of its cap (RobotWeaponHeatBudget::CoreRoom). */
	float HeatResume = 0.f;
	UPROPERTY(BlueprintReadOnly, Category = "Robot") bool bDead = false;
	/** Pilot knocked out. */
	UPROPERTY(BlueprintReadOnly, Category = "Robot") bool bKO = false;
	/** Inside a shop (salvage war): cannot be hurt and cannot shoot. */
	UPROPERTY(BlueprintReadOnly, Category = "Robot") bool bSafe = false;
	UPROPERTY(BlueprintReadOnly, Category = "Robot") FRobotTally Tally;
	UPROPERTY(BlueprintReadWrite, Category = "Robot") FRobotInput Input;

	/** Heat and weapon loss shown in the world, for every robot on every machine (RobotHeatCues.cpp): steam and a
	 *  hiss when a gun or the core locks, a chirp when a gun is ready again, sparks off a lost arm's mount.
	 *  Looks and sound only; called after the weapons update (server, offline) and from the client cosmetics. */
	void TickHeatCues(float Dt);
	FRobotHeatCue CoreHeatCue;
	float CoreSteamT = 0.f, StumpFxT = 0.f;

	/** Crit effects: multipliers on cooling and turning. */
	float FxCooling = 1.f, FxTurn = 1.f;
	/** What this match remembers about the robot for the results screen's loss-cause line, and the crits it has taken
	 *  (zone crits come once per effect). Server and offline only; a new robot starts with none (RobotLossCause.h). */
	FRobotMatchFacts Facts;
	/** Radians. Hull = legs heading, torso = upper body (twists toward the aim). */
	float HullYaw = 0.f, TorsoYaw = 0.f, Pitch = 0.f, PitchWant = 0.f, AimYawErr = 0.f;
	/** m/s, world space. */
	FVector Vel = FVector::ZeroVector;
	float RamCd = 0.f;
	TArray<FRobotBurn> Burns;
	/** 0..1 per part: soot left by fire (plates keep theirs in FArmorTile). Each machine blackens its own copy. */
	TMap<FName, float> Soot;
	/** A fire on this part or plate has burnt for Dt more seconds: it blackens. */
	void AddSoot(FName Key, int32 Tile, float Dt);
	TWeakObjectPtr<ARobotPawn> Enemy;
	FRobotAimTarget AimTarget;
	/** The last enemy whose round hit this robot or passed close by, where that enemy stood then, and when
	 *  (world seconds). Set by the server's combat code; AI pilots use it to look round (RobotVision.cpp). */
	TWeakObjectPtr<ARobotPawn> IncomingFrom;
	FVector IncomingOrigin = FVector::ZeroVector;
	double IncomingAt = -1.e9;
	/** The incoming round was a slow one seen in flight (rocket, shell, plasma bolt): its trail leads straight back. */
	bool bIncomingTraced = false;

	// ---- superpower ----
	UPROPERTY(BlueprintReadOnly, Category = "Robot|Super") FString SuperId;
	UPROPERTY(BlueprintReadOnly, Category = "Robot|Super") FSuperDef SuperDef;
	UPROPERTY(BlueprintReadOnly, Category = "Robot|Super") float SuperCd = 0.f;
	float SuperBusy = 0.f;
	float OdT = 0.f, DashT = 0.f, FortT = 0.f, CloakT = 0.f, JamT = 0.f, PounceT = 0.f, RepT = 0.f;
	/** Set on the robot a power hit: seen by the enemy team (Spotter), marked for extra damage (Spotter), slowed (Ground slam). */
	float SpotT = 0.f, MarkT = 0.f, SlowT = 0.f, SlowMult = 1.f;
	/** Stored uses of a power with several charges (SuperDef.Charges > 1); SuperCd then times the next one. */
	UPROPERTY(BlueprintReadOnly, Category = "Robot|Super") int32 SuperCharges = 0;
	/** Seconds off the cooldown earned by dealing and taking damage, spent by TickSuper (RobotSuperClock.h). */
	float SuperCredit = 0.f;
	int32 SuperMaxCharges() const { return FMath::Max(1, SuperDef.Charges); }
	/** Damage dealt (or taken, bTaken) banks recharge time (rules.superCharge). */
	void CreditSuperAction(float Amount, bool bTaken);
	/** Adaptive camo hides it, unless a Spotter has revealed it. */
	bool IsCamoHidden() const { return CloakT > 0.f && SpotT <= 0.f; }
	FVector DashDir = FVector::ForwardVector, PounceV = FVector::ZeroVector;
	/** AI hints for dash / pounce direction. */
	TOptional<FVector> DashWant;
	TOptional<TPair<FVector, float>> PounceWant;
	UFUNCTION(BlueprintPure, Category = "Robot|Super") bool SuperReady() const;

	// ---- active modules (drones, shield, smoke, point defence) and perks ----
	UPROPERTY(BlueprintReadOnly, Category = "Robot") TObjectPtr<URobotModuleComponent> ModuleComp;
	/** A perk: one more module at this MK, on top of the sockets (battle-start pick or a war perk round). */
	void AddPerk(const FString& Id, int32 Mk);
	/** Modules taken as perks, in order. */
	TArray<FString> PerkIds;

	// ---- queries ----
	UFUNCTION(BlueprintPure, Category = "Robot") bool IsOut() const { return bDead || bKO; }
	/** Fresh authoritative court membership, including the entry/exit frame; neutral maps use bSafe. */
	bool IsShopSafe() const;
	/** Centre of the upper body, world cm. */
	UFUNCTION(BlueprintPure, Category = "Robot") FVector TorsoPos() const;
	FVector PartPos(FName Key) const;
	FRobotPart* Part(FName Key) { return Parts.Find(Key); }
	const FRobotPart* Part(FName Key) const { return Parts.Find(Key); }
	FRobotPart& Torso() { return Parts.FindChecked(TEXT("torso")); }
	const FRobotPart& Torso() const { return Parts.FindChecked(TEXT("torso")); }
	/** Cosmetic cooling hardware diagnostics; no effect on gameplay heat or cooling. */
	float HullFanRpm() const;
	float HullAmbientC() const;
	int32 HullFanCount() const;
	const FHitZoneRef* ZoneOf(const UPrimitiveComponent* C) const { return HitZones.Find(C); }
	int32 NearestTile(FName Key, const FVector& Pos, float RadiusCm) const;
	/** Leg damage: speed and turn multipliers. */
	void Mobility(float& OutSpeed, float& OutTurn) const;
	/** A leg, track or lift pod is destroyed: the robot cannot move, only pivot slowly, twist and shoot. */
	UFUNCTION(BlueprintPure, Category = "Robot") bool IsImmobile() const;

	// ---- kneeling (RobotKneel.h; docs/ROBOT_ANIMATION.md, "Kneeling") ----
	/** The frame's timings (chassis kneel) and this robot's kneeling pose (RobotLegFit::Kneel), set by InitRobot. */
	FKneelDef KneelDef;
	RobotLegFit::FKneelPose KneelPose;
	/** The posture now, stepped by Tick from Input.bKneel. */
	FRobotKneel Kneel;
	/** It could go down now: a frame that kneels, on walker legs, both legs whole, on the ground, not dashing or
	 *  leaping, and offline. */
	bool CanKneel() const;
	/** How far (cm) kneeling draws the hull down now: its hit zones, guns and eyes come down with it. */
	float KneelDropCm() const;
	/** Weighted health 0..1 used by the AI (core, pilot, plates). */
	float Health01() const;
	/** Range (m) of the gun that does the most damage. */
	float Reach() const;
	/** The gun that does the most damage in the loadout, broken or not (the same measure as Reach), or INDEX_NONE. */
	int32 MainGunIndex() const;
	/** The gun and the arm or mount it sits on are both still there. */
	bool GunIntact(const FRobotWeapon& W) const;
	const FRulesDef& Rules() const;

	// ---- reactions (called by URobotCombatSubsystem) ----
	/** Called before armor resolution so lethal hits also provide momentum to debris. */
	void RecordImpact(const FHitResult& Hit, const FVector& Direction, float Impulse, float Damage, float Penetration, bool bRicochet);
	void AddImpactMark(const FHitResult& Hit, const FVector& Direction, float Damage, bool bPenetrated, bool bRicochet);
	void UpdateDamageJoints(float Dt);
	float ArmAimError(const FRobotWeapon& W) const;
	bool SpawnBrokenArm(FName Key, float Power);
	int32 DamageMarkCount() const;
	void TintPart(FName Key);
	void SetTileStage(int32 TileIdx);
	void BreakTile(int32 TileIdx);
	void DetachPart(FName Key, float Power = 1.f);
	void OnDestroyed();
	void OnCockpitBroken();
	void AddImpulseMs(const FVector& DeltaV) { Vel.X += DeltaV.X; Vel.Y += DeltaV.Y; }

	// ---- components ----
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<UBoxComponent> Body;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<USceneComponent> Visual;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<USceneComponent> TorsoPivot;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<USpringArmComponent> CameraArm;
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly) TObjectPtr<UCameraComponent> Camera;

	/** Half height of the collision box (m). */
	float HalfHeightM = 2.f;
	/** Hip height of the legs (m). */
	float HipM = 2.4f;

	// ---- online (RobotNetPawn.cpp; see RobotNet.h for the design) ----
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
	/** What the clients build the robot from (filled by InitRobot / AddPerk on the server). */
	UPROPERTY(ReplicatedUsing = OnRep_NetSpawn) FRobotNetSpawn NetSpawn;
	/** Where it is, server time and the last input of its pilot applied. */
	UPROPERTY(ReplicatedUsing = OnRep_NetMove) FRobotNetMove NetMove;
	/** Packed damage state. */
	UPROPERTY(ReplicatedUsing = OnRep_NetHealth) FRobotNetHealth NetHealth;
	UPROPERTY(ReplicatedUsing = OnRep_NetRotary) TArray<FRobotNetRotor> NetRotary;
	UFUNCTION() void OnRep_NetSpawn();
	UFUNCTION() void OnRep_NetMove();
	UFUNCTION() void OnRep_NetRotary();
	UFUNCTION() void OnRep_NetHealth(const FRobotNetHealth& Old);
	/** A friend's inputs (the last few repeat, so a lost packet costs nothing). */
	UFUNCTION(Server, Unreliable) void ServerMoves(const TArray<FRobotNetInput>& Moves);
	/** Server: piloted by a friend over the network (moves come from ServerMoves). */
	bool IsNetRemoteHuman() const;
	/** Client: built from the server's record. */
	bool bNetBuilt = false;
	/** Client: the server says a gun of this robot fired from At (world cm). A robot flown elsewhere has its guns run
	 *  by the host, so only the clock of the nearest gun is stamped (LastShot): a spectator's seat in its cabin feels
	 *  the recoil and sees the lamp blink, and a fused gun pulses. Cooldown, heat and the shot itself stay the host's. */
	void NetNoteShot(const FVector& At);
	/** Part keys in a fixed order shared by server and clients. */
	TArray<FName> NetPartKeys;
	/** Server: the server time the friend flying this robot was looking at (lag compensation). */
	float NetViewTime = 0.f;
	/** Server: the friend's name on the robot. */
	void SetNetPilot(const FString& PilotName) { NetSpawn.Pilot = PilotName; }
	void RefreshNetLoadout() { NetWriteSpawn(); ForceNetUpdate(); }
	/** Server: a new pilot (or none) takes this robot. A friend's game numbers its moves from 1 again, so the last
	 *  pilot's acknowledgement, held buttons and lock target must not carry over (PossessedBy / UnPossessed). */
	void NetResetPilot();
	/** Server: a friend whose moves stopped arriving (a frozen game, a dropped link) lets go of the controls until
	 *  they arrive again, instead of firing on until the connection times out. */
	void NetDropStaleInput();
	/** Server: seconds without moves from the friend flying this robot before its controls are let go. */
	static constexpr float NetStaleInputSeconds = 0.5f;

	// ---- mastery tallies (RobotMastery.h): this match's damage and kills per gun, and per frame flown ----
	/** "gun:<id>" for every gun, and "frame:<id>" for frames flown earlier in the match (a war refit). */
	TMap<FString, FRobotItemTally> ItemTally;
	/** Everything for the pilot's profile: ItemTally plus the frame it is now. On a client: what the server sent. */
	void MasteryTotals(TMap<FString, FRobotItemTally>& Out) const;
	/** A refit or respawn: take over the match totals of the robot this one replaces. */
	void InheritTallies(const ARobotPawn& Old);
	/** Server -> the pilot only. */
	UPROPERTY(Replicated) TArray<FRobotNetTally> NetMastery;

	// ---- cosmetics (RobotCosmetics.h, RobotLook.cpp): colours and surface values on the meshes it already has ----
	/** Server and offline: what this robot wears. Recolours it at once and tells the clients. */
	void SetLook(const FRobotNetLook& Look);
	const FRobotNetLook& Look() const { return NetSpawn.Look; }
	/** Server and offline: wear the cosmetics of the person flying it, or none when a bot does. */
	void RefreshPilotLook();
	virtual void PossessedBy(AController* NewController) override;
	virtual void UnPossessed() override;

protected:
	/** Motion already contains this percentage. A pace change rescales motion only, never rebuilds health or guns. */
	float AppliedMovementPacePercent = 85.f;
	void RefreshMovementPace();
#if !UE_BUILD_SHIPPING
	friend struct FRobotSectorReview;
	friend struct FRobotSuperCheck;
#endif
	friend class URobotCockpitComponent; // the cabin reads the walk cycle and the paint
	void BuildModel();
	void UpdateMovement(float Dt);
	void UpdateWeapons(float Dt);
	void TickSuper(float Dt);
	void TickBurns(float Dt);
	void TickPassiveModules(float Dt);
	void UseSuper();
	void PounceLand();
	void SlamLand();
	void RepairTick(float Dt);
	void Fire(FRobotWeapon& W);
	bool CanFire(const FRobotWeapon& W, bool bSalvo) const;
	FRobotAimTarget LockTarget() const;
	void SyncVisual(float Dt);
	void SetCloakLook(bool bOn);
	void HandleRam(class ARobotPawn* Other, float ImpactSpeedMs);

	UStaticMeshComponent* AddShape(UStaticMesh* Mesh, USceneComponent* Parent, const FVector& LocM, const FVector& SizeM,
		const FLinearColor& Color, FName Zone, int32 Tile = INDEX_NONE, const FRotator& Rot = FRotator::ZeroRotator, bool bTintArmor = true);
	UStaticMeshComponent* AddRobotMesh(const TCHAR* AssetName, USceneComponent* Parent, const FVector& LocM, const FVector& SizeM,
		const FLinearColor& Color, FName Zone, int32 Tile = INDEX_NONE, const FRotator& Rot = FRotator::ZeroRotator, bool bTintArmor = false);
	UStaticMeshComponent* AddBox(USceneComponent* Parent, const FVector& LocM, const FVector& SizeM, const FLinearColor& Color, FName Zone, int32 Tile = INDEX_NONE, const FRotator& Rot = FRotator::ZeroRotator);
	UStaticMeshComponent* AddCyl(USceneComponent* Parent, const FVector& LocM, float RadiusM, float LengthM, const FLinearColor& Color, FName Zone, bool bAlongX = true);
	USceneComponent* AddPivot(USceneComponent* Parent, const FVector& LocM, FName Name);
	void AddPlate(USceneComponent* Parent, FName Zone, const FVector& LocM, const FVector& SizeM, bool bFront);
	/**
	 * The bones, plates and guards of one stepping leg (RobotLegFit::Bones and Shells: proven clear of the foot, of
	 * each other across the knee and of the hull by RobotLegFitTest). Shin: the leg pivot at the ankle; Thigh: the
	 * pivot at the knee, under it.
	 */
	void AddLegParts(USceneComponent* Shin, USceneComponent* Thigh, FName Zone, RobotLegFit::ELegs Legs, bool bAegis, float LegHipM, float Side);
	void BuildWeapon(const FFittedWeapon& W, USceneComponent* Mount, FName Zone, float Scale);
	/** Tier II/III fusion guns (RobotWeaponLook.cpp): rotary barrel clusters, muzzle brakes, coil rings, tesla stacks,
	 *  fuel tanks, missile tubes... on top of the gun body, Front = the muzzle (m, before scale). */
	void BuildFusedLook(const FFittedWeapon& W, USceneComponent* Mount, FName Zone, float Sc, float Front);
	/** The gun as a sculpted model (RobotGunArt.cpp, shapes in RobotGunShapes.h): barrel, housing, pipes and mechanisms as
	 *  separate material layers, a turning cluster on rotary guns, light lines for fusion tiers II/III (so BuildFusedLook
	 *  is not used on it). False when rd.SculptedGuns is 0 or nothing was built. */
	bool BuildSculptedGun(const FFittedWeapon& W, USceneComponent* Mount, FName Zone, float Sc, float& OutFront);
	static bool SculptedGunsEnabled();
	/** Separate fixed receiver and rotating carrier, each barrel owns its real muzzle. */
	void BuildRotaryWeapon(const FFittedWeapon& W, USceneComponent* Mount, FName Zone, float Sc);
	void BuildTwinWeapon(const FFittedWeapon& W, USceneComponent* Mount, FName Zone, float Sc);
	void UpdateRotaryWeapon(FRobotWeapon& W, float Dt, bool bDrive, bool bOperational);
	void StopWeaponMotion();
	/** A glowing (additive, unlit) part that TickFusedLook drives. Shape 0 box, 1 cylinder along X, 2 sphere. */
	UStaticMeshComponent* AddGlowPart(USceneComponent* Parent, int32 Shape, const FVector& LocM, const FVector& SizeM, const FLinearColor& Color, FName Zone, float Bright);
	/** Pulses glowing parts with heat and each shot; rotary motion uses the physical drive state. */
	void TickFusedLook(const FRobotWeapon& W, float Dt);
	TMap<FName, TArray<FRobotGunGlow>> GunGlows;
	TMap<FName, TArray<TWeakObjectPtr<USceneComponent>>> GunSpinners;
	TMap<FName, TArray<TObjectPtr<USceneComponent>>> GunBarrelMuzzles;
	/** Sculpted frames (Corvid, Anvil, Heron; RobotCoreArt.cpp): builds torso, cockpit, arms, plates and gun mounts. False for other frames. */
	bool BuildSculptedCore();
	static bool IsSculptedCore(const FString& ChassisId);
	void BuildHullDetails();
	void TickHullDetails(float Dt);
	void ClearHullDetails();
	TSharedPtr<FRobotHullCooling> HullCooling;
	TArray<TWeakObjectPtr<UStaticMeshComponent>> HullFans;
	UPROPERTY() TObjectPtr<UAudioComponent> HullFanSound;
	UPROPERTY() TArray<TObjectPtr<USpotLightComponent>> HullHeadlights;
	void SetMeshColor(UStaticMeshComponent* M, const FLinearColor& C);

	TMap<const UPrimitiveComponent*, FHitZoneRef> HitZones;
	TMap<FName, TObjectPtr<USceneComponent>> Mounts;
	TMap<const UStaticMeshComponent*, FLinearColor> BaseColors;

	/** Attached marks are capped per robot and move with the struck mesh. */
	UPROPERTY() TArray<TObjectPtr<UDecalComponent>> DamageMarks;
	float TrailDustTime = 0.f;
	FRobotPalette Pal;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> CockpitGlass;
	bool bCloakLook = false;
	float TimeAlive = 0.f;
	/** The walk (RobotGait.h): where the cycle is (0..1) and how much it is walking (0..1), as the cabin reads them. */
	float GaitPhase = 0.f, GaitWeight = 0.f;
	bool bGaitInit = false;
	/** An actuator across a knee (the Aegis legs): a rod from a point on the thigh to one on the shin, and its sleeve. */
	struct FLegRod
	{
		TWeakObjectPtr<USceneComponent> Rod, Sleeve;
		/** its ends on the straight leg (cm, in the shin's frame): Top rides on the thigh */
		FVector Top = FVector::ZeroVector, Low = FVector::ZeroVector;
		/** the sleeve's centre, along the rod from Top (cm) */
		float SleeveAtCm = 0.f;
	};
	/**
	 * One leg as the walk poses it (RobotLegFit::Pose): the shin turns about the foot, the thigh about the knee, so
	 * that the top of the thigh stays on the hip; the sole stays flat on the ground.
	 */
	struct FLegRig
	{
		/** the shin (the leg's pivot, at the ankle), the thigh (at the knee) and the sole */
		TWeakObjectPtr<USceneComponent> Leg, Thigh, Sole;
		RobotLegFit::FKnee Knee;
		TArray<FLegRod> Rods;
		/** under its hip, in the model's frame (cm) */
		FVector Rest = FVector::ZeroVector;
		int32 Group = 0;
	};
	TArray<FLegRig> LegRigs;
	FRobotGait Gait;
	/** How far (world cm) the network's smoothing is about to draw the model from the body: the feet are put where they will be seen. */
	FVector GaitShift = FVector::ZeroVector;
	/** The frame the walk last advanced in: SyncVisual runs twice a frame, the stride must not. */
	uint64 GaitFrame = MAX_uint64;
	/** Walks the feet over the ground (each stays where it was put down while the hull moves on) and poses the legs. */
	void UpdateGait(float Dt);

	FItemStateFn StateFn;

	// ---- cosmetics internals ----
	/** Which palette colour a mesh was built with, so a paint can recolour it later. */
	enum class EPaintRole : uint8 { None, Primary, Dark, Accent, Plate, GunBody };
	struct FPaintSlot
	{
		EPaintRole Role = EPaintRole::None;
		/** Share of the palette colour in the mesh's colour (the Aegis hull is a darkened team colour). */
		float Weight = 1.f;
		/** The colour it was built with, on the team's plain palette. */
		FLinearColor Built = FLinearColor::Gray;
		bool bTintArmor = false;
		/** The materials' own metallic (X) and roughness (Y) per material slot, read the first time a finish changes
		    them (X < 0 = not read yet), and the detail layer of a sculpted surface. */
		TArray<FVector2D> Own;
		float DetailAmount = -1.f, DetailTiling = 3.f;
	};
	TMap<TWeakObjectPtr<UStaticMeshComponent>, FPaintSlot> PaintSlots;
	void NotePaint(UStaticMeshComponent* M, EPaintRole PaintRole, float Weight = 1.f);
	/** The team's plain palette; Pal is what the robot wears now. */
	FRobotPalette TeamPal;
	FRobotNetLook AppliedLook;
	void ApplyLook();
	/** Redraw every part and plate from its base colour, health, soot and state. */
	void RefreshTint();
	/** Tally at the moment this frame was taken, so a frame is only credited with its own share. */
	float FrameMarkDmg = 0.f;
	int32 FrameMarkKills = 0;
	float NetMasteryT = 0.f;

	// ---- online internals ----
	void NetWriteSpawn();
	void NetBuildFromSpawn();
	void NetServerTick(float Dt);
	void NetClientTick(float Dt);
	void NetApplyHealth(const FRobotNetHealth& Old);
	void NetApplyInput(const FRobotNetInput& In, bool bServer);
	FRobotNetInput NetMakeInput(float Dt);
	void NetPredict(float Dt);
	void NetReconcile();
	void NetInterpolate(float Dt);
	void NetFollowServer(float Dt);
	void NetCosmetics(float Dt);
	void NetPredictFire(float Dt);
	void NetFireLook(FRobotWeapon& W);
	void NetPredictHitscan(const FWeaponDef& D, const FVector& O, const FVector& Dir);
	/** Muzzle flash, fusion-gun muzzle and the fire sound of one shot (server Fire and the owner's prediction). */
	void PlayShotLook(const FRobotWeapon& W, const FVector& O, const FVector& Base);
	struct FNetSavedMove { FRobotNetInput In; double SentAt = 0.; FVector Loc = FVector::ZeroVector; float HullYaw = 0.f; };
	TArray<FNetSavedMove> NetSaved;
	int32 NetUnsent = 0;
	uint16 NetSeq = 0, NetLastAck = 0;
	float NetSendT = 0.f, NetBudget = 0.f, NetBudgetT = -1.f, NetMoveT = 0.f;
	/** Server: when this robot last ran a dash or pounce. Its pilot's game sends no moves during one (NetMove.bForced). */
	float NetForcedT = -1.f;
	TArray<FRobotNetMove> NetBuffer;
	TArray<FRobotNetGunPose> NetVisualGuns;
	FVector NetSmooth = FVector::ZeroVector, NetSmoothApplied = FVector::ZeroVector;
	TArray<float> NetGunCd, NetGunSalvoT;
	TArray<int32> NetGunSalvo;
	int32 NetPerksApplied = 0;
	float NetDustT = 0.f;
	float NetRotaryT = 0.f;
};
