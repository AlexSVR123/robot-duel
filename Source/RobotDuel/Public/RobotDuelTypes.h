// Robot Duel: game data types.
// Every struct here mirrors one block of DATA in the browser prototype (robot-duel/index.html).
// The data itself lives in Content/Data/RobotDuelData.json and is loaded by URobotDuelDataSubsystem.
// Units in the data: metres, seconds, tonnes, degrees. Gameplay code converts metres to Unreal centimetres (x100).
#pragma once

#include "CoreMinimal.h"
#include "RobotDuelTypes.generated.h"

/** Metres to Unreal units. */
static constexpr float RD_M = 100.f;

// ---------------------------------------------------------------- grades & upgrades

USTRUCT(BlueprintType)
struct FGradeDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Color;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float StatMult = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float WeightMult = 1.f;
};

USTRUCT(BlueprintType)
struct FUpgradeRules
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MaxLevel = 5;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float StatPerLevel = 0.04f;
	/** Low-damage guns (authored DPS at or under LowDps, before the fusion compression) gain LowDpsPerLevel damage per MK
	 *  level instead of StatPerLevel. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float LowDps = 45.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float LowDpsPerLevel = 0.10f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float LevelCost = 120.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float LevelCostGrowth = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PromoteCost = 700.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float GradeCostGrowth = 1.9f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MaxMk = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<int32> ModuleMkCost;
};

/** Grade / upgrade level / MK of one owned item. */
USTRUCT(BlueprintType)
struct FItemState
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Grade = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Level = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Mk = 1;
};

// ---------------------------------------------------------------- frame parts

USTRUCT(BlueprintType)
struct FPartValues
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Cockpit = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Torso = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Arm = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Leg = 0.f;
};

USTRUCT(BlueprintType)
struct FChassisSize
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float W = 2.f; // width (Unreal Y)
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float H = 2.f; // height (Unreal Z)
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float D = 2.f; // depth (Unreal X)
};

/** Going down on both knees (ARobotPawn, "Kneeling"; docs/ROBOT_ANIMATION.md, "Kneeling"): seconds to go down and to
 *  get up. Down 0 (the default): the frame cannot kneel. Only on walker legs, and only offline for now. */
USTRUCT(BlueprintType)
struct FKneelDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Down = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Up = 0.f;
};

USTRUCT(BlueprintType)
struct FChassisDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Desc;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Weight = 10.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Payload = 20.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float SpeedMult = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Maneuver = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float TwistRate = 160.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float TwistLimit = 130.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FPartValues Hp;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FPartValues Armor;
	/** Weapon slots: armL, armR, shoulderL, shoulderR. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> Slots;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Sockets = 2;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 PlateCols = 2;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 PlateRows = 2;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FChassisSize Size;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Hip = 2.4f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ArmScale = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString CockpitStyle;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Ricochet = 0.3f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Cham = 0.1f;
	/** Superpower id (key into Supers). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString SuperId;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FKneelDef Kneel;
};

USTRUCT(BlueprintType)
struct FLegsDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Desc;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Weight = 5.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Speed = 9.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Accel = 14.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Turn = 105.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Strafe = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Grip = 7.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PayloadBonus = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HpMult = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ArmorBonus = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HipMult = 1.f;
};

USTRUCT(BlueprintType)
struct FReactorDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Desc;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Weight = 4.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Power = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HeatCap = 140.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Cooling = 28.f;
};

USTRUCT(BlueprintType)
struct FTileDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Hp = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Armor = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Ricochet = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Slope = 0.f;
};

USTRUCT(BlueprintType)
struct FArmorKitDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Desc;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Weight = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Armor = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bHasTile = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FTileDef Tile;
};

// ---------------------------------------------------------------- weapons

USTRUCT(BlueprintType)
struct FDotDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Chance = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Dps = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Time = 0.f;
};

USTRUCT(BlueprintType)
struct FClusterDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 N = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Damage = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Splash = 0.f;
};

/** One gun. Kind: bullet, rocket, shell, rail, beam, flame, arc, plasma. Fused guns carry FuseBase/FuseLook. */
USTRUCT(BlueprintType)
struct FWeaponDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString ShortName;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Kind;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Desc;
	/** How readily this round glances off (0 = never). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Ric = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Weight = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Damage = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Pellets = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Salvo = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float SalvoGap = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float FireRate = 1.f;
	/** m/s. 0 = hitscan. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Speed = 0.f;
	/** degrees */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Spread = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Pen = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Heat = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Range = 40.f;
	/** Zero uses the weapon-kind thermal defaults. Heat values are game load units. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float LocalHeatCapacity = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float LocalCoolingRate = 0.f;
	/** Negative uses the kind's pulse recovery time; independent of normal fire rate. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ShotRecovery = -1.f;
	/** Optical focus length in metres; zero uses the gun's nominal range. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float BeamFocusRangeM = 0.f;
	/** Continuous beam (kind beam): the trigger holds it on instead of firing pulses. Keeping it on one spot heats
	 *  that spot, ramping damage up to HoldMax times (and armour penetration with it) over HoldTime seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bHold = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HoldMax = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HoldTime = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Impulse = 0.f;
	/** Share of gravity applied to the shot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Drop = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Hp = 40.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Splash = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Chain = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Chains = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bGuided = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bWarOnly = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bHeavy = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bHasBurn = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FDotDef Burn;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bHasIncend = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FDotDef Incend;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bHasCluster = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FClusterDef Cluster;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Size = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float BeamW = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float BoltW = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Col;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Tracer;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Blast;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Sfx;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bFused = false;
	/** Fusion tier: 0 = shop gun, 1 = two shop guns merged, 2 = a tier 1 gun merged with a shop gun, 3 = the top of its line. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 FuseTier = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString FuseBase;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString FuseLook;
	/** Signature effects of a tier II/III fusion gun (RobotWeaponFx.h): thermite, precision, rotary, dragon, inferno,
	 *  phoenix, he, rail, plasma, fusion, storm, missile, artillery. Empty = the generic effects of its kind. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Fx;

	/** Set at runtime for the hunter missile super. */
	UPROPERTY() bool bHunter = false;
	/** Set when the data loads with the fusion compression on (URobotDuelDataSubsystem::CompressFusionGains): 1 when the gun is
	 *  low-DPS by its authored damage, so the compression does not move it into the low-DPS MK rate. -1: decide by its DPS. */
	UPROPERTY() int32 AuthoredLowDps = -1;

	bool IsSplashy() const { return Kind == TEXT("rocket") || Kind == TEXT("shell") || Kind == TEXT("plasma"); }
	bool IsHitscan() const { return Kind == TEXT("rail") || Kind == TEXT("beam") || Kind == TEXT("arc"); }
	bool IsEnergy() const { return Kind == TEXT("beam") || Kind == TEXT("plasma") || Kind == TEXT("arc"); }
};

USTRUCT(BlueprintType)
struct FFusionRecipe
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString A;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString B;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Result;
};

// ---------------------------------------------------------------- superpowers & modules

/** One superpower. Not every field is used by every super (see the prototype's DATA.supers comments). */
USTRUCT(BlueprintType)
struct FSuperDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Desc;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Cooldown = 30.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Deploy = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Damage = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Inner = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Pen = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Speed0 = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Speed1 = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Turn = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Splash = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Time = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Fire = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Speed = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Delay = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Shells = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Gap = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Spread = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Taken = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Cooling = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Vy = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Range = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Shove = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Radius = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Seen = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Jam = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Part = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Tile = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Pilot = 0.f;
	/** Uses stored at once (Afterburner dash: 2). Each one recharges in Cooldown seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Charges = 1;
	/** Spotter: damage multiplier on the marked enemy. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Mark = 1.f;
	/** Ground slam: speed multiplier on the robots it hits, for SlowTime seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Slow = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float SlowTime = 0.f;
	/** Ground slam: seconds from the button to the stamp. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Windup = 0.f;
	/** Ground slam: share of its full health each plate facing the stamp loses. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Crack = 0.f;
	/** Bulwark: wall size (m) and how far ahead of the robot it stands (m). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Width = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Height = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Ahead = 0.f;
	/** Bulwark: damage the wall soaks before it falls. Decoy: damage the copy takes before it pops. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Soak = 0.f;
	/** Decoy: chance (0..1) that each enemy bot pilot takes the copy for the real robot. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Fool = 0.f;
};

/** Superpowers recharge faster for robots that fight: damage dealt and taken banks seconds off the cooldown. */
USTRUCT(BlueprintType)
struct FSuperChargeRules
{
	GENERATED_BODY()
	/** Damage dealt for one second off the cooldown (0 = off). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerDealt = 40.f;
	/** Damage taken for one second off the cooldown (0 = off). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerTaken = 60.f;
	/** Banked seconds are spent at most this fast on top of real time (1 = the recharge runs at most twice as fast). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Boost = 1.f;
	/** Most seconds that can wait in the bank. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Bank = 10.f;
};

/** Stats of one module at one MK level (union of every module's fields). */
USTRUCT(BlueprintType)
struct FModuleMk
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Chance = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Dps = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Time = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float RocketMult = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Turn = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float RocketTurn = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Cone = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Pen = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Cooling = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Hp = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Rate = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Pool = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Range = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Count = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Damage = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Speed = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Splash = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Salvo = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Stock = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Reload = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Radius = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Cooldown = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Cut = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Regen = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Delay = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Reboot = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Heat = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Ric = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float RocketChance = 0.f;
};

USTRUCT(BlueprintType)
struct FModuleDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	/** passive, drone or active */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Type;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Weight = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Desc;
	/** MK1, MK2, MK3 */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FModuleMk> Mk;
};

// ---------------------------------------------------------------- rules

USTRUCT(BlueprintType)
struct FPilotDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Hp = 100.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CockpitBleed = 0.12f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ExposedBleed = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ExposedTorsoBleed = 0.1f;
};

USTRUCT(BlueprintType)
struct FRicochetRules
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float MinAngle = 15.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Curve = 1.3f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float MaxChance = 0.92f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Scrape = 0.12f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Speed = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float DmgLeft = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MaxBounces = 2;
};

USTRUCT(BlueprintType)
struct FShieldRules
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FString, float> Pass;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FString, float> Drain;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Splash = 0.8f;
};

USTRUCT(BlueprintType)
struct FFrontPlateRules
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Hp = 2.2f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Armor = 1.25f;
};

USTRUCT(BlueprintType)
struct FLoadPenalty
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Speed = 0.35f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Accel = 0.4f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Turn = 0.3f;
};

/** How every robot's legs answer the throttle, whoever drives it (ARobotPawn::UpdateMovement). The defaults are the
 *  values the code had before they were data; the walk-fitting models in RobotLegFit.cpp and RobotGaitTest.cpp move
 *  a hull with these defaults. */
USTRUCT(BlueprintType)
struct FMovementRules
{
	GENERATED_BODY()
	/** Top speed walking backwards, as a share of forward speed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Reverse = 0.55f;
	/** Acceleration multiplier while slowing down or reversing the walk. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Brake = 1.6f;
	/** Damaged legs cut acceleration with top speed, but never below this share. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AccelFloor = 0.35f;
};

USTRUCT(BlueprintType)
struct FDroneEngage
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Gun = 20.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float GunLeave = 27.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Kamikaze = 24.f;
};

/** Drone armour (docs/BALANCE.md): drones get tougher as their robot's guns grow, and the robot's defensive modules cover
 *  its drones too. */
USTRUCT(BlueprintType)
struct FDroneArmorRules
{
	GENERATED_BODY()
	/** Hit point factor by the fusion tier (0, I, II, III) of the owner's best gun: the growth of the median gun DPS per tier.
	 *  Tiers past the end use the last entry; empty = 1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<float> TierHp;
	/** Share of that gun's MK and grade damage bonus the drones get as hit points too (1 = all of it). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float LevelFollow = 1.f;
	/** The gear factor never goes above this. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float MaxScale = 2.5f;
	/** Energy shield: each drone gets its own field with this share of the robot's field hit points and recharge. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float FieldShare = 0.2f;
	/** Deflector coating: a bullet or rail round glances off a drone with this times the coating's ricochet bonus. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float DeflectChance = 1.5f;
	/** Reactive armour: each drone carries one reactive charge, set off by the first hit of at least this much damage. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ReactiveMin = 18.f;
	/** Kamikaze drones (flying bombs) get the gear factor but not the robot's defensive modules. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bKamikazeModules = false;
};

USTRUCT(BlueprintType)
struct FRamRules
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float MinSpeed = 6.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float DamagePerMs = 7.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PilotPerMs = 0.9f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Cooldown = 0.6f;
};

USTRUCT(BlueprintType)
struct FCritDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Text;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Cooling = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Turn = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CoreDamage = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PilotDamage = 0.f;
};

/** Pilot experience for a large-map match (RobotRewards.h). The result bonus is paid by the minute up to MaxMinutes. */
USTRUCT(BlueprintType)
struct FWarRewardRules
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float WinPerMinute = 100.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float LossPerMinute = 35.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float MaxMinutes = 20.f;
	/** Experience per point of the pilot's match score on the results table (RobotMatchScore.h). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerScore = 3.f;
};

/** The results table's recognition as experience: a share of the match-score experience for the first three places and
 *  for each award (RobotMatchScore.h), only in matches of at least MinPilots pilots. */
USTRUCT(BlueprintType)
struct FRewardRecognition
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MinPilots = 4;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float First = 0.15f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Second = 0.10f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Third = 0.05f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerAward = 0.03f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MaxAwards = 4;
};

/** Pilot experience per match and the rank ladder. Display only: nothing here reaches combat. A match pays its result,
 *  the pilot's match score from the results table times PerScore, and the recognition (docs/EXPERIENCE.md). */
USTRUCT(BlueprintType)
struct FRewardRules
{
	GENERATED_BODY()
	// arena duel and arena team elimination
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Win = 350.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Loss = 120.f;
	/** Experience per point of the pilot's match score on the results table (RobotMatchScore.h). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerScore = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FRewardRecognition Recognition;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FWarRewardRules SalvageWar;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FWarRewardRules SectorControl;
	/** Total experience at which each rank after the first begins; must rise. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<int32> RankThresholds;
	/** One name per rank: RankThresholds.Num() + 1 entries. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> RankNames;
};

/** Activity on the results table: each part is measured against the best pilot of the match (the best is 100%), and the
 *  activity is the weighted average of the parts that apply to the mode. A weight of 0 leaves a part out. */
USTRUCT(BlueprintType)
struct FMatchActivityWeights
{
	GENERATED_BODY()
	/** (kills + assists) / the team's kills */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float KillParticipation = 3.f;
	/** share of the team's damage: a sniper who rarely finishes a robot still counts */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float DamageShare = 2.f;
	/** metres covered while up */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Distance = 1.f;
	/** seconds closing in on an enemy within pursuitRange */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Pursuit = 1.f;
	/** seconds up: staying alive */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Survival = 2.f;
	/** share of the time up spent dealing or taking damage */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Combat = 1.f;
	/** Sector control: seconds near a control point (nearPointScale times its radius) */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float NearPoints = 1.5f;
	/** Sector control: seconds firing on enemies on a point, or fighting near a point the team holds */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PointPressure = 1.5f;
	/** Salvage war: salvage picked up */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Loot = 1.f;
};

/** The results table's match score (RobotMatchScore.h, issue #161). Display only: it ranks the pilots of a finished match
 *  and changes no stats or prices. */
USTRUCT(BlueprintType)
struct FMatchScoreRules
{
	GENERATED_BODY()
	/** Points per unit of damage dealt (after armour, the "Damage dealt" figure). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerDamage = 0.1f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerKill = 50.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerAssist = 20.f;
	/** Per arm, leg, gun or cockpit destroyed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerPart = 10.f;
	/** Beacons win sector control, so a capture is worth about a kill and a second on a point about a second of fighting
	 *  (issue #172, docs/EXPERIENCE.md). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerCapture = 100.f;
	/** Per second on a control point with no enemy on it, and per second on a contested one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerPointSecond = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerContestSecond = 3.f;
	/** Per salvage picked up, in salvage war. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerLoot = 10.f;
	/** Per death, only where robots come back (salvage war, sector control); usually negative. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerDeath = -15.f;
	/** An assist: damage of at least this share of the victim's durability, inside AssistWindow seconds before someone
	 *  else took it out. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AssistShare = 0.1f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AssistWindow = 15.f;
	/** Activity: a robot is in combat while it dealt or took damage within this many seconds. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CombatWindow = 5.f;
	/** Points for an activity of 100% (the score adds this times the activity). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerActivity = 100.f;
	/** Activity: "near a point" reaches this many times the point's radius; pursuit looks for enemies this close (m). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float NearPointScale = 2.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PursuitRange = 80.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FMatchActivityWeights Activity;
};

/** Match achievements on the results table (RobotMatchScore.h). Display only. */
USTRUCT(BlueprintType)
struct FMatchAwardRules
{
	GENERATED_BODY()
	/** MVP, Immortal and the "most of the match" awards need at least this many pilots. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MinPilots = 4;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MaxShown = 4;
	/** Immortal: no death and a score of at least this share of the match's average. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ImmortalShare = 0.5f;
	/** Assassin and Wrecker tiers I-III: the match's most kills / damage, this many times the average. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<float> TierRatios;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 AssassinMinKills = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 SurgeonMinParts = 5;
	/** Guardian tiers I-III: seconds on control points (the most of the match). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<float> GuardianSeconds;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 ConquerorMinCaptures = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 WingmanMinAssists = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MarksmanMinShots = 40;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float MarksmanMinAccuracy = 0.5f;
	/** Kill streak (without dying) and kills-in-a-row tiers I-III. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<int32> Streaks;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<int32> Chains;
};

USTRUCT(BlueprintType)
struct FPerkRules
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Choices = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Time = 5.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Mk = 2;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float SkipPilotBonus = 0.3f;
};

USTRUCT(BlueprintType)
struct FRulesDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ArmorK = 100.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float SlopeMinCos = 0.4f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FRicochetRules Ricochet;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PlateSoak = 0.8f;
	/** Most of a round's damage that may go past an intact plate it pierces; the rest lands on the plate (1 = by penetration
	 *  alone). The cap eases off as the plate is cut through. Clamped to 0..1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PlateBypassMax = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FShieldRules Shield;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float WeaponArmorShare = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float LimbOverflowToTorso = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FFrontPlateRules FrontPlate;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float TileBleed = 0.08f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float TileOverflow = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<float> TileCrack;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float BurnArmorFactor = 0.25f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MaxBurns = 6;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float LegDamagedMin = 0.7f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float LegDestroyed = 0.55f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float LegsBothDestroyed = 0.22f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FLoadPenalty LoadPenalty;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FMovementRules Movement;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float SplashShare = 0.35f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ExplosionPilotJolt = 0.06f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FDroneEngage DroneEngage;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FDroneArmorRules DroneArmor;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FRamRules Ram;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CritChance = 0.08f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CritBelowCore = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FCritDef> Crits;
	/** What sets off a crit (issue #82): "random" (default, as before: a hit on the core below critBelowCore rolls
	 *  critChance) or "zone" (the same effects, every time, from a hit that reaches a named weak zone below
	 *  critBelowCore, once per effect and robot). rd.CritMode overrides it; see RobotCritZones.h. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString CritMode = TEXT("random");
	/** Rematch with a build change (issue #82): the results screen of an offline duel against the AI offers another
	 *  robot for the rematch and names the main cause of a loss in one line. Off (default) = the results screen as
	 *  before. rd.RematchBuild overrides it; see RobotLossCause.h. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bRematchBuild = false;
	/** Overheat latch: a gun whose shot leaves no room for its next pulse, or a core that no gun fits any more, stays
	 *  locked until it has cooled to this share of its capacity. 0 = locked only until the next shot fits. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float OverheatResume = 0.35f;
	/** What the target panel shows about an enemy: "full" (exact heat and part numbers) or "cues" (only what can be
	 *  seen on the robot). rd.TargetPanel overrides it; see RobotTargetPanel.h. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString TargetPanel = TEXT("full");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FRewardRules Rewards;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FMatchScoreRules MatchScore;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FMatchAwardRules MatchAwards;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FPerkRules Perk;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FSuperChargeRules SuperCharge;
};

USTRUCT(BlueprintType)
struct FAIDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float AimError = 1.3f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Lead = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Reaction = 0.35f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HeatLimit = 0.85f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ZoneSmart = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Orbit = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ShootDrones = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Tactics = 0.75f;
	/** A prepared shot: this pilot stepped into the line to a target that is where it remembered it (it moved, the
	 *  target did not). Its reaction is multiplied by this; the pilot who only sees the other appear reacts in full. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PeekReaction = 1.f;
	/** Aim settling: right after a sighting the aim error is up to 1+settleAmp times larger, by how far the aim had to
	 *  jump to the target (none within 1 m, all from 4 m), and it settles back with time constant settleTime (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float SettleAmp = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float SettleTime = 0.7f;
	/** Moving at full speed makes the aim error 1+moveBloom times larger (in proportion to speed). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float MoveBloom = 0.f;
	/** Seconds between a war pilot's decisions about the map (ARobotWarAI::Think): which beacon, salvage, supply drop,
	 *  shop trip, repair or retreat. A slower pilot notices a lost beacon or a new crate later. 0.5 s to 4 s. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float GoalThink = 0.5f;
	/** The throttle while walking to a map goal (a war goal or the team's order) with no enemy in sight: 1 = full speed,
	 *  down to 0.6. Fighting, fleeing and a stand script's own moves are never slowed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float GoalPace = 1.f;
};

/** What every AI pilot weighs the same way whatever its level (RobotAIController.cpp, docs/AI.md): when it rushes, kites
 *  or flanks, when it backs off to heal, the range it holds in each tactic, and the rhythm of fighting from cover. Skill
 *  is per level in DATA.ai. The defaults are the values the code had before they were data, so that the tactical stand
 *  can turn each of them (aiRules.<name>) without a new build. */
USTRUCT(BlueprintType)
struct FAIRulesDef
{
	GENERATED_BODY()
	// choosing a tactic (ARobotAIController::Decide, every 0.5 s)
	/** Hurt: its core below this share of its hit points, or its health below hurtHealth. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HurtCore = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HurtHealth = 0.55f;
	/** Hurt, with a repair super or drone, and its health below the enemy's plus this: it backs off to heal. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HealMargin = 0.15f;
	/** Never backs off to heal with the enemy closer than this (m); with its shield down, closer than shieldHealDist. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HealMinDist = 9.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ShieldHealDist = 12.f;
	/** Healing, it stays back until its core and health are above these shares ... */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HealStayCore = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HealStayHealth = 0.75f;
	/** ... for at most this long (s), and then fights for at least healCooldown (s) before it backs off again. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HealMaxTime = 14.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HealCooldown = 10.f;
	/** Rush: its longest gun reaches no further than this (m). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float RushReach = 24.f;
	/** Faster: its top speed is above the enemy's times this. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float FasterRatio = 1.12f;
	/** Kite: faster, and its guns reach this much further than the enemy's (m). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float KiteReachMargin = 6.f;
	/** Flank: faster, and its legs turn quicker than the enemy's times this. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float FlankTurnRatio = 1.25f;

	// the range held in each tactic (ARobotAIController::Tick)
	/** Kiting: stays at this share of its own reach, or this far (m) beyond the enemy's reach if that is nearer. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float KiteReachShare = 0.9f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float KiteStandOff = 5.f;
	/** Rushing: closes to this range (m), weaving across the line by rushWeave on the way in. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float RushRange = 7.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float RushWeave = 0.7f;
	/** Flanking: holds this share of its preferred range. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float FlankRangeShare = 0.8f;
	/** The enemy hidden this long (s): it goes round the cover after it, to chaseRange (m). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ChaseAfter = 2.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ChaseRange = 7.f;
	/** How hard it circles the enemy (times DATA.ai orbit): kiting, rushing, flanking, chasing, ... */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float KiteOrbit = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float RushOrbit = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float FlankOrbit = 1.8f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ChaseOrbit = 1.6f;
	/** ... and with the enemy in sight or not. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float OrbitSeen = 0.8f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float OrbitUnseen = 1.4f;
	/** How hard it walks in or out to its range. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float RadialGain = 1.2f;
	/** It turns the way it circles after a random time between these (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float OrbitSwapMin = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float OrbitSwapMax = 6.f;

	// fighting from cover (RobotCoverPlan.h, rd.AI.Cover)
	/** Only a pilot whose DATA.ai tactics is at least this fights from cover, and only within coverReachShare of its reach. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CoverMinTactics = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CoverReachShare = 1.5f;
	/** Seconds in sight on one peek: coverExposure, plus coverExposureCare times (1 - DATA.ai tactics). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CoverExposure = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CoverExposureCare = 2.f;
	/** Seconds behind the block between peeks: coverRest, plus coverRestCare times (1 - tactics), plus its reaction. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CoverRest = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CoverRestCare = 0.8f;
	/** The share of its health lost on one peek that sends it back at once. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CoverWound = 0.08f;
	/** The longest peek (s), in sight or not. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CoverOutTimeout = 5.f;
	/** Seconds in which neither robot hurts the other before it leaves the cover, and how long (s) it then pushes. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CoverQuiet = 15.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CoverPush = 8.f;
	/** It picks another spot when the enemy has moved this far (m), or when it is seen where it hides for coverSeenRepick (s). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CoverRepick = 6.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CoverSeenRepick = 0.8f;
};

// ---------------------------------------------------------------- loadouts

/** A robot build: frame, legs, reactor, armour kit, guns per slot, modules per socket. */
USTRUCT(BlueprintType)
struct FRobotLoadout
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Chassis = TEXT("brawler");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Legs = TEXT("walker");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Reactor = TEXT("standard");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Armor = TEXT("composite");
	/** slot -> weapon id */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FString, FString> Weapons;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> Modules;
};

USTRUCT(BlueprintType)
struct FPresetDef
{
	GENERATED_BODY()
	/** Optional stable id ("kit_scout_close"): the core kit's robots are picked by it (RobotArenaLayout.h). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FRobotLoadout Loadout;
};

// ---------------------------------------------------------------- maps

USTRUCT(BlueprintType)
struct FMapWall
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float X = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Z = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Length = 6.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Rot = 0.f;
};

USTRUCT(BlueprintType)
struct FMapCrate
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float X = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Z = 0.f;
	/** 1 = stacked on top of another crate */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Stack = 0;
};

USTRUCT(BlueprintType)
struct FMapContainer
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float X = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Z = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Rot = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Height = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 ColorIdx = 0;
	/** Degrees each level above the first is turned (a loose stack); 0 = a straight stack that mirrors exactly. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Twist = 9.f;
};

USTRUCT(BlueprintType)
struct FBarrelDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Hp = 25.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Radius = 5.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Damage = 45.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Impulse = 70.f;
};

USTRUCT(BlueprintType)
struct FWarZone
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float R = 16.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Rate = 16.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Color;
	/** Rectangle zone instead of a ring when HalfX > 0: |x| < HalfX and |z| < HalfZ (prototype metres, centred on the map). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HalfX = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HalfZ = 0.f;
	/** Centre of the zone (prototype metres, x / z); 0, 0 = the map centre. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CX = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float CZ = 0.f;
	/** A control point: a team takes it by standing in it alone; while held, every robot of that team earns ARobotWar::PointBonus. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) bool bCapture = false;
};

/** A circular arena. Points are (x, z) in the prototype = (Y, X) in Unreal. See ARobotArena. */
USTRUCT(BlueprintType)
struct FMapDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Radius = 34.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float WallHeight = 3.4f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float SpawnDistance = 24.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FVector2D> Pillars;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FMapWall> LowWalls;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FMapCrate> Crates;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FVector2D> Barrels;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FMapContainer> Containers;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FVector2D> Shops;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FBarrelDef Barrel;
	/** "" = the floodlit arena look; "city" = the sunny city park (built by ARobotArena::BuildCity). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Theme;
	/** Earning zones of this map; empty = the war's rings (FWarDef::Zones). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FWarZone> Zones;
	/** Sector Control beacons on this map; 0 = the default (3, or 5 for 5v5). See ARobotDuelGameMode::SectorPointCount. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 SectorPoints = 0;
	/** Beacons that exist in Sector Control only (taken before the bCapture zones). A map whose other war modes have
	 *  no control points lists its beacons here instead of in Zones. See ARobotWar::BuildSectorZones. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FWarZone> SectorBeacons;
	/** Display name of an arena layout (DATA.arenaLayouts); empty on the other maps. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	/** Named places of an arena layout (Name, CX, CZ, R): the lane, the flank, the choke, the covers. Only tests,
	 *  the tactical stand and the docs read them; nothing in a match does. See docs/TACTICS.md. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FWarZone> Marks;
};

// ---------------------------------------------------------------- salvage war

USTRUCT(BlueprintType)
struct FWarDrop
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float First = 30.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Every = 40.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Credits = 300.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Radius = 26.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Pickup = 4.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Fall = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Max = 2;
};

USTRUCT(BlueprintType)
struct FWarBaseRepair
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Part = 0.05f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Tile = 0.04f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Pilot = 4.f;
};

USTRUCT(BlueprintType)
struct FSalvageField
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Count = 10;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float RMin = 38.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float RMax = 58.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Every = 20.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Match = 0.6f;
};

USTRUCT(BlueprintType)
struct FSalvageRules
{
	GENERATED_BODY()
	/** Matching parts needed for one MK step (the "1/3" progress). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Need = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MaxMk = 6;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Life = 60.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Pickup = 3.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PartHp = 0.15f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PartArmor = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FSalvageField Field;
};

USTRUCT(BlueprintType)
struct FWarHangar
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float OpensAt = 150.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MaxAlive = 2;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Offers = 10;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Radius = 10.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PriceGrowth = 0.3f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Bounty = 150.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float GearShare = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FString, int32> Frame;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FString, int32> Armor;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> Names;
};

USTRUCT(BlueprintType)
struct FWarPrices
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FString, int32> Weapons;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FString, int32> Modules;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<int32> Mk;
};

USTRUCT(BlueprintType)
struct FWarDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 KillTarget = 8;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float TimeLimit = 900.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Respawn = 6.f;
	/** One-time budget for the pilots present at the beginning of a War match. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float OpeningCredits = 1000.f;
	/** Preparation time before the first fight; no income, capture or combat advances. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float OpeningSeconds = 20.f;
	/** Independent wallet of a later paid recruit; never a respawn grant. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float StartCredits = 150.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FWarZone> Zones;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float BaseRate = 2.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerDamage = 0.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerDrone = 40.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float KillBonus = 300.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float BountyShare = 0.25f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float KillSteal = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float SellBack = 0.35f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerkEvery = 120.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerkTime = 10.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PerkSkipCredits = 150.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FWarDrop Drop;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FWarBaseRepair BaseRepair;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FSalvageRules Salvage;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float ShopRadius = 8.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float RepairPerHp = 0.35f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float RepairMin = 40.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PilotRepair = 1.5f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FWarHangar Hangar;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FWarPrices Prices;
};

// ---------------------------------------------------------------- root

/** Everything in Content/Data/RobotDuelData.json. */
/** How merging two hand guns is priced and how much MK it costs. */
USTRUCT(BlueprintType)
struct FFusionRules
{
	GENERATED_BODY()
	/** Fusion price as a share of the two inputs' worth, by the result's tier (I, II, III). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<float> CostRate; // data: [0.5, 0.3, 0.25]; empty = 0.4
	/** MK levels lost: the result is the inputs' average MK (rounded down) minus this, never below MK1. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MkDrop = 1;
	/** Design floor for Tools/fusion_tree.py (not used at runtime): the authored merged gun keeps at least this share of the
	 *  pair's raw DPS. The game then shrinks the gain when it loads the data (GainKeep). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float DpsShare = 0.82f;
	/** Balance (docs/BALANCE.md), applied once when the data loads: each fused gun keeps this share of the direct damage gain
	 *  the fusion tree gives it over its stronger input, so a fusion is a step up rather than a doubling. 1 = as authored.
	 *  Fire, bomblet and chain damage scale with the direct damage. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float GainKeep = 1.f;
	/** The same for the kinds in HeavyKinds (single big hits: rail, shell), which lose more if compressed like the rest. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float GainKeepHeavy = 1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> HeavyKinds;
	/** A fusion always does at least this much more direct damage than its stronger input, and it is kept at or above its
	 *  inputs at every MK level, although a fused gun starts one MK lower (FusedLevel). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float MinGain = 1.05f;
	/** Heat per shot follows the damage scale to this power (below 1: higher tiers sustain a little worse). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float HeatFollow = 0.8f;
};

/** One line of the fusion tree in the codex (RobotCodex.h): the fused guns that lead to one tier III gun. */
USTRUCT(BlueprintType)
struct FCodexBranch
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	/** Fused gun ids. Every fused gun belongs to exactly one branch. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> Guns;
	/** Cosmetic reward id for building every gun of the branch. Display only: it never changes a robot's numbers. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Reward;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString RewardName;
};

USTRUCT(BlueprintType)
struct FCodexDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FCodexBranch> Branches;
};

/** Career mastery of one gun or one frame (RobotMastery.h). A long-term goal and nothing else: it never changes a robot's numbers. */
USTRUCT(BlueprintType)
struct FMasteryRules
{
	GENERATED_BODY()
	/** One point of damage dealt is one mastery point; a kill adds this many. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float KillPoints = 500.f;
	/** Points where levels 1, 2, 3... start. The number of entries is the top level. They must rise. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<int32> Gun;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<int32> Frame;
	/** Display names of levels 1, 2, 3... */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> LevelNames;
};

/** The garage (RobotGarage.h): robots of the player's own with a name, a look, a record and a saved build. Display and
 *  convenience only: a garage robot fights with its preset's numbers, like anyone who picks that preset. */
USTRUCT(BlueprintType)
struct FGarageRules
{
	GENERATED_BODY()
	/** Robots a profile can keep. A first guess, to be tuned on a playtest. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Slots = 6;
	/** Longest robot name, in characters. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 NameLength = 20;
	/** A mark on the robot's name plate for every this many kills it made... */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 KillsPerMark = 5;
	/** ...up to this many. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 MaxMarks = 10;
	/** Longest saved build, in shop steps. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 BuildSteps = 24;
};

/** How a cosmetic item is obtained. */
USTRUCT(BlueprintType)
struct FCosmeticUnlock
{
	GENERATED_BODY()
	/** free    everyone has it
	 *  mastery Key "frame" / "gun": mastery Level with the frame or gun it is worn on;
	 *          Key "anyFrame" / "anyGun": that Level with any one frame or gun (banners and titles)
	 *  codex   Key is a codex branch id: every gun of the branch built
	 *  rank    pilot rank Level (0 = the first rank)
	 *  grant   only when the profile lists the item (contracts and events)
	 *  pack    Key is a pack id: Steam must report the pack's add-on as owned. Set by the game for every item of a pack. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Type = TEXT("free");
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Key;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Level = 0;
};

/** One cosmetic item (RobotCosmetics.h). Looks only: colours and surface finish on the existing meshes, a banner
 *  and a title. An item can never change a silhouette, a hit zone, a stat or an effect. */
USTRUCT(BlueprintType)
struct FCosmeticItem
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Desc;
	/** paint (frame colours), finish (frame surface), gunSkin, banner or title */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Kind;
	/** Frame ids (paint, finish) or gun ids (gunSkin) it fits. Empty = all of them. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> For;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FCosmeticUnlock Unlock;
	/** The pack the item came from (set when a pack file is loaded). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Pack;

	// ---- paint: hex colours; an empty one keeps the team's own. The team colour stays the main colour of the
	//      robot: Primary only tints it, by at most cosmetics.rules.maxPrimaryMix.
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Primary;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float PrimaryMix = 0.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Dark;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Accent;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Tile;

	// ---- finish and gunSkin: surface values, below 0 = keep the material's own
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Metallic = -1.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float Roughness = -1.f;
	/** Generated texture name (FRobotArt::Tex: Grain, Panels, Ribs) laid over the painted surfaces of the sculpted frames. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Detail;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float DetailTiling = 3.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float DetailAmount = 0.f;

	// ---- gunSkin: Color of the gun body. banner: Color and Color2, Pattern (solid, split, stripe, chevron, bars)
	//      and Emblem (a gun id: its icon is the emblem).
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Color;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Color2;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Pattern;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Emblem;
	/** title: the words shown under the pilot's name */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Text;
};

/** A set of cosmetics sold as one Steam add-on. One JSON file per pack in Content/Data/Cosmetics; no code is needed for a new one. */
USTRUCT(BlueprintType)
struct FCosmeticPack
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Desc;
	/** The add-on's Steam App ID. 0 = not on sale yet: nobody owns the pack. The price lives on Steam, never here. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 SteamAppId = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FCosmeticItem> Items;
};

/** Readability limits every cosmetic must keep (checked by the RobotDuel.Profile.Cosmetics test for all data). */
USTRUCT(BlueprintType)
struct FCosmeticRules
{
	GENERATED_BODY()
	/** The most a paint may tint the team colour (0..1). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float MaxPrimaryMix = 0.25f;
	/** A colour more saturated than GuardSaturation must stay at least this many degrees of hue away from both team colours. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float TeamHueGuard = 25.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float GuardSaturation = 0.35f;
};

USTRUCT(BlueprintType)
struct FCosmeticsDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FCosmeticRules Rules;
	/** Earned and free items from RobotDuelData.json, then every pack's items. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FCosmeticItem> Items;
	/** Filled from Content/Data/Cosmetics/*.json when the data loads. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FCosmeticPack> Packs;
};

/** One set fight against bots on the contract ladder (RobotContracts.h). The person's own robot always starts on
 *  basic gear; only the enemy side can be given a higher gear step, and only on the arena map (a large map has its
 *  own in-match economy and ignores gear). */
USTRUCT(BlueprintType)
struct FContractRung
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Desc;
	/** Map card: 0 arena, 1 salvage yard, 2 city, 3 village, 4 Frostpeak, 5 Cinderwake, 6 Coral Cove, 7 MARS 2230. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Map = 0;
	/** elimination (the arena), salvageWar or sectorControl (large maps). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Rule = TEXT("elimination");
	/** Robots per side: 1, 3 or 5. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 TeamSize = 1;
	/** Enemy bot skill, a key of "ai": easy, normal or hard. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Skill = TEXT("easy");
	/** Skill of the person's AI wingmen in a team fight. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString AllySkill = TEXT("normal");
	/** Enemy gear step, 0 = Common +0 ... 9 = Legendary +5 (ARobotDuelGameMode::GearItem). Arena only. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 EnemyGear = 0;
	/** Name of the preset the enemy flies; empty = a random one. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Enemy;
	/** Salvage war: kills to win (0 = the data file's kill target). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Rounds = 0;
	/** Pilot experience for the first clear. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Experience = 0;
	/** Cosmetic ids granted by the first clear (items whose unlock type is "grant"). Looks only. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> Rewards;
};

/** One weekly contract of the pool. Progress is counted in matches against bots only. */
USTRUCT(BlueprintType)
struct FWeeklyContractDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	/** wins, matches, damage, kills, parts, captures, or contracts (contract ladder fights won). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Metric = TEXT("wins");
	/** Which matches count: empty = all, arena, war (any large map), salvage or sector. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Mode;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Target = 1;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Experience = 0;
};

/** A cosmetic granted when this many weekly contracts have been finished over the whole career. */
USTRUCT(BlueprintType)
struct FContractMilestone
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Count = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Reward;
};

/** Contracts against bots (RobotContracts.h): the ladder and the weekly pool. Rewards are experience and looks only. */
USTRUCT(BlueprintType)
struct FContractsDef
{
	GENERATED_BODY()
	/** Rungs in the order they are cleared. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FContractRung> Ladder;
	/** The weekly pool; PerWeek of them are offered each week, in rotation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FWeeklyContractDef> Weekly;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 PerWeek = 3;
	/** How many weeks an unfinished weekly contract stays open, the week it was offered included. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 StackWeeks = 3;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FContractMilestone> WeeklyMilestones;
};

/** One fight of a bot campaign (RobotCampaign.h), in the contract rung's format. Campaign fights are wars on the
 *  large maps, so EnemyGear here is a floor under every item the bots' side buys during the fight. Experience and
 *  Rewards are paid when the run ends, for each fight the run won. */
USTRUCT(BlueprintType)
struct FCampaignFight : public FContractRung
{
	GENERATED_BODY()
	/** Run credits paid for winning this fight, on top of what the robot still holds. They live only in the run. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Credits = 0;
};

/** A bot campaign: a run of fights in which the robot keeps what it earned. Rewards are experience and looks only. */
USTRUCT(BlueprintType)
struct FCampaignDef
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Id;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Name;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FString Desc;
	/** In order; a run plays them one after another and ends at the first loss. 5 to 7 of them. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FCampaignFight> Fights;
	/** Repair between fights costs the war's own repair price times this. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) float RepairPrice = 1.f;
	/** Pilot experience and cosmetic ids (unlock type "grant") for a run that wins every fight. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Experience = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FString> Rewards;
};

USTRUCT(BlueprintType)
struct FRobotDuelData
{
	GENERATED_BODY()
	/** Runtime metadata: leg/super motion below already includes this percent; JSON remains unscaled. */
	UPROPERTY(Transient) float MovementPacePercent = 100.f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) int32 Version = 0;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FGradeDef> Grades;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FUpgradeRules Upgrades;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FString, FChassisDef> Chassis;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FString, FLegsDef> Legs;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FString, FReactorDef> Reactors;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FString, FArmorKitDef> Armor;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FString, FWeaponDef> Weapons;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FString, FSuperDef> Supers;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FWeaponDef DroneGun;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FString, FModuleDef> Modules;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FPilotDef Pilot;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FRulesDef Rules;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FString, FAIDef> Ai;
	/** What every AI pilot weighs the same way whatever its level ("aiRules"). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FAIRulesDef AiRules;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FPresetDef> Presets;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FMapDef Arena;
	/** Other layouts of the duel arena (map 0) by id, from "arenaLayouts". "classic" is always Arena itself.
	 *  Used by test duels and bot runs (RobotArenaLayout.h, docs/TACTICS.md); online always plays the classic arena. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TMap<FString, FMapDef> ArenaLayouts;
	/** The core kit: fixed robots built only from the narrow set of frames and guns, for test duels and the
	 *  tactical stand. Kept apart from Presets so the menu's preset numbers stay as they are. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FPresetDef> KitPresets;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FMapDef WarMap;
	/** The sunny city park war map: generated in code after the data loads (URobotDuelDataSubsystem::MakeCityMap), not read from the JSON. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FMapDef CityMap;
	/** The village war map, laid out from a satellite picture: generated in code (URobotDuelDataSubsystem::MakeVillageMap). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FMapDef VillageMap;
	/** The winter mountain map for big team fights (RobotWinter.cpp): generated in code (URobotDuelDataSubsystem::MakeWinterMap). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FMapDef WinterMap;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FMapDef DesertMap;
	/** Coral Cove, the tropical beach map (RobotTropical.cpp): generated in code (URobotDuelDataSubsystem::MakeTropicalMap). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FMapDef TropicalMap;
	/** MARS 2230, the crater mining station (RobotMars.cpp): generated in code (URobotDuelDataSubsystem::MakeMarsMap). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FMapDef MarsMap;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FWarDef War;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FFusionRecipe> Fusions;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FFusionRules FusionRules;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FCodexDef Codex;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FMasteryRules Mastery;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FGarageRules Garage;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FCosmeticsDef Cosmetics;
	UPROPERTY(EditAnywhere, BlueprintReadWrite) FContractsDef Contracts;
	/** Bot campaigns (RobotCampaign.h, docs/CAMPAIGN.md). */
	UPROPERTY(EditAnywhere, BlueprintReadWrite) TArray<FCampaignDef> Campaigns;
};

// ---------------------------------------------------------------- computed stats

/** One module fitted to a robot, at its MK level. */
USTRUCT(BlueprintType)
struct FFittedModule
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FString Id;
	UPROPERTY(BlueprintReadOnly) int32 Mk = 1;
	UPROPERTY(BlueprintReadOnly) float Weight = 0.f;
	UPROPERTY(BlueprintReadOnly) FModuleMk S;
};

/** One gun fitted to a slot, with its grade multipliers applied. */
USTRUCT(BlueprintType)
struct FFittedWeapon
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FString Slot;
	UPROPERTY(BlueprintReadOnly) FString Id;
	UPROPERTY(BlueprintReadOnly) FWeaponDef Def;
	UPROPERTY(BlueprintReadOnly) float Mult = 1.f;
	UPROPERTY(BlueprintReadOnly) float Weight = 0.f;
	UPROPERTY(BlueprintReadOnly) float Damage = 0.f;
	UPROPERTY(BlueprintReadOnly) float Hp = 0.f;
	UPROPERTY(BlueprintReadOnly) float Pen = 0.f;
	UPROPERTY(BlueprintReadOnly) int32 Grade = 0;
	UPROPERTY(BlueprintReadOnly) int32 Level = 0;
};

/** Port of computeStats(): loadout + item grades -> final numbers. */
USTRUCT(BlueprintType)
struct FRobotStats
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) float Mass = 0.f;
	UPROPERTY(BlueprintReadOnly) float PayloadUsed = 0.f;
	UPROPERTY(BlueprintReadOnly) float Capacity = 0.f;
	UPROPERTY(BlueprintReadOnly) float Load = 0.f;
	UPROPERTY(BlueprintReadOnly) bool bOverloaded = false;
	/** m/s */
	UPROPERTY(BlueprintReadOnly) float Speed = 0.f;
	UPROPERTY(BlueprintReadOnly) float Accel = 0.f;
	/** deg/s */
	UPROPERTY(BlueprintReadOnly) float Turn = 0.f;
	UPROPERTY(BlueprintReadOnly) float TwistRate = 0.f;
	UPROPERTY(BlueprintReadOnly) float TwistLimit = 0.f;
	UPROPERTY(BlueprintReadOnly) FPartValues Hp;
	UPROPERTY(BlueprintReadOnly) FPartValues Armor;
	UPROPERTY(BlueprintReadOnly) float WeaponArmor = 0.f;
	UPROPERTY(BlueprintReadOnly) float HeatCap = 0.f;
	UPROPERTY(BlueprintReadOnly) float Cooling = 0.f;
	UPROPERTY(BlueprintReadOnly) TArray<FFittedWeapon> Weapons;
	UPROPERTY(BlueprintReadOnly) TArray<FFittedModule> Modules;
	UPROPERTY(BlueprintReadOnly) float PilotHp = 100.f;
	UPROPERTY(BlueprintReadOnly) bool bHasTile = false;
	UPROPERTY(BlueprintReadOnly) float TileHp = 0.f;
	UPROPERTY(BlueprintReadOnly) float TileArmor = 0.f;
	UPROPERTY(BlueprintReadOnly) float TileRic = 0.f;
	UPROPERTY(BlueprintReadOnly) int32 Tiles = 0;
	UPROPERTY(BlueprintReadOnly) float TileHpTotal = 0.f;
	UPROPERTY(BlueprintReadOnly) float RicPart = 0.f;
	UPROPERTY(BlueprintReadOnly) float Dps = 0.f;
	UPROPERTY(BlueprintReadOnly) float HeatRate = 0.f;
	UPROPERTY(BlueprintReadOnly) float Range = 30.f;

	const FFittedModule* Mod(const TCHAR* Id) const
	{
		for (const FFittedModule& M : Modules) { if (M.Id == Id) return &M; }
		return nullptr;
	}
};
