// Damage model, shots and explosions. Port of the prototype's impact / damage / damageTile / applyPartDamage /
// explode / hitscan / arcChain functions, plus the combat log and floating numbers the HUD draws.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "RobotDuelTypes.h"
#include "RobotDuelData.h"
#include "RobotCombat.generated.h"

class ARobotPawn;

/** One shot's numbers: its gun definition plus graded damage and pen. */
USTRUCT(BlueprintType)
struct FRobotShot
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FWeaponDef Def;
	UPROPERTY(BlueprintReadOnly) float Damage = 0.f;
	UPROPERTY(BlueprintReadOnly) float Pen = 0.f;
	/** Ignore the owner's modules (incendiary, guidance): supers and barrels. */
	UPROPERTY(BlueprintReadOnly) bool bNoMods = false;
	UPROPERTY(BlueprintReadOnly) int32 Grade = 0;
	UPROPERTY(BlueprintReadOnly) FName WeaponKey;
	/** The gun's MK (upgrade level + 1, MK1..MK6); rockets are painted by it. */
	UPROPERTY(BlueprintReadOnly) int32 Mk = 1;
	/** A travelling round already went through (or was let through by) an energy shield. */
	bool bPastShield = false;
	/** A loose lump thrown off a plasma bolt that only clipped its target: no sheath, short reach, never splits again. */
	bool bSpray = false;
	/** Diagnostic-only launch identity. Copied through primary rounds, never sent to clients or used for damage. */
	uint64 PartLockSample = 0;
	int32 PartLockRound = 0;
};

struct FImpactResult
{
	bool bHitSomething = false;
	bool bRic = false;
	FVector Normal = FVector::UpVector;
	bool bShield = false;
	/** The contacted armour was perforated; used by the explicit delayed-penetrator warhead. */
	bool bPenetrated = false;
	float Pass = 0.f;
};

USTRUCT(BlueprintType)
struct FCombatLogLine
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FString Text;
	UPROPERTY(BlueprintReadOnly) FLinearColor Color = FLinearColor::White;
	UPROPERTY(BlueprintReadOnly) float Age = 0.f;
	/** Team-specific economy notifications are filtered by each local viewer. */
	int32 Team = INDEX_NONE;
	bool bTeamOnly = false;
};

USTRUCT(BlueprintType)
struct FRobotFloatingText
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) FVector Pos = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly) FString Text;
	UPROPERTY(BlueprintReadOnly) FLinearColor Color = FLinearColor::White;
	UPROPERTY(BlueprintReadOnly) float Size = 1.f;
	UPROPERTY(BlueprintReadOnly) float Age = 0.f;
};

DECLARE_MULTICAST_DELEGATE_TwoParams(FOnRobotOut, ARobotPawn* /*Robot*/, const FString& /*Reason*/);

UCLASS()
class ROBOTDUEL_API URobotCombatSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	static URobotCombatSubsystem* Get(const UObject* WorldContext);

	virtual void Tick(float DeltaTime) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(URobotCombatSubsystem, STATGROUP_Tickables); }

	// ---- robots ----
	void RegisterRobot(ARobotPawn* R);
	void UnregisterRobot(ARobotPawn* R);
	TArray<ARobotPawn*> AllRobots() const;
	/** Same team and not the shooter itself: no damage. */
	static bool Friendly(const ARobotPawn* T, const ARobotPawn* Src);
	/** Combat is live (countdown over, match not finished). Set by the game mode. */
	bool bFighting = false;
	float Time = 0.f;
	FOnRobotOut OnRobotOut;
	/** Valid while OnRobotOut broadcasts; scoped so chained explosions retain the correct killer. */
	TWeakObjectPtr<ARobotPawn> DefeatSource;

	// ---- shots ----
	/** Trace along Dir for FarM metres, ignoring Ignore. */
	bool FirstHit(const FVector& Origin, const FVector& Dir, float FarM, const AActor* Ignore, FHitResult& Out) const;
	void Hitscan(ARobotPawn* Owner, const FRobotShot& Shot, const FVector& O, const FVector& Dir);
	/** Spawns a travelling round. HomingTarget/HomingKey/TurnDeg/ConeCos set it steering. */
	class ARobotProjectile* SpawnProjectile(ARobotPawn* Owner, const FRobotShot& Shot, const FVector& O, const FVector& Dir,
		ARobotPawn* HomingTarget = nullptr, FName HomingKey = NAME_None, float TurnDeg = 0.f, float ConeCos = -2.f);
	FImpactResult Impact(ARobotPawn* Owner, const FRobotShot& Shot, const FHitResult& Hit, const FVector& Dir, float Dmg, bool bRocket, int32 Bounces = 0);
	void ArcChain(ARobotPawn* Owner, const FRobotShot& Shot, const FHitResult& Hit);
	/** Hit (optional): the surface the round struck, so the blast takes its shape from it. */
	/** Sound: the gun family that delivered the blast (FRobotSound::GunFamily), so a rocket, a grenade and a plasma
	 *  bolt each sound like themselves; empty for blasts no gun made. */
	void Explode(const FVector& Pos, float RadiusM, float Dmg, float Pen, float Impulse, ARobotPawn* Src, const FString& Blast = FString(), const struct FRobotBlastHit* Hit = nullptr, const FHitResult* Contact = nullptr, const FString& Sound = FString());
	/** Fraction of five finite rays reaching the sample through cover, 0..1. Target geometry is sampled separately. */
	float BlastExposure(const FVector& Origin, const FVector& Point, const AActor* Target = nullptr) const;

	// ---- damage ----
	bool DamageTile(ARobotPawn* T, int32 TileIdx, float Raw, float Pen, float Cos, ARobotPawn* Src, const FVector* Pt, bool bSplash, FArmorResult& Out, const FVector* ShotDirection = nullptr);
	float DamageTileRaw(ARobotPawn* T, int32 TileIdx, float Dmg, ARobotPawn* Src, float Pen = 0.f, bool bNoBleed = false);
	bool DamagePart(ARobotPawn* T, FName Key, float Raw, float Pen, float Cos, ARobotPawn* Src, const FVector* Pt, bool bSplash, FArmorResult& Out);
	float ApplyPartDamage(ARobotPawn* T, FName Key, float Dmg, ARobotPawn* Src);
	/** Dealt damage landed on T from Src, on T's part Zone (none: its shield): both bank superpower recharge time
	 *  (rules.superCharge), and Src's damage count hears of it. */
	static void CreditSupers(ARobotPawn* T, ARobotPawn* Src, float Dealt, FName Zone = NAME_None);
	void HurtPilot(ARobotPawn* T, float D, ARobotPawn* Src);
	/** Random mode (rules.critMode, RobotCritZones.h): one of rules.crits at random. */
	void Crit(ARobotPawn* T, ARobotPawn* Src);
	/** Apply crit C to T: its effects, the log line and the robot's facts. Zone: the weak zone's label in zone mode,
	 *  which also tells the attacker (empty in random mode, which logs as before). */
	void ApplyCrit(ARobotPawn* T, ARobotPawn* Src, const FCritDef& C, const FString& Zone = FString());
	void DestroyPart(ARobotPawn* T, FName Key, ARobotPawn* Src);
	void DestroyRobot(ARobotPawn* T, ARobotPawn* Src);
	void Ignite(ARobotPawn* T, FName Key, int32 Tile, float Dps, float Dur, ARobotPawn* Src, bool bQuiet, const FVector& Pt);

	// ---- timers ----
	void Later(float Sec, TFunction<void()> Fn);

	// ---- feedback for the HUD ----
	void Log(const FString& Text, const FLinearColor& Color = FLinearColor::White, int32 Team = INDEX_NONE, bool bTeamOnly = false);
	void Float(const FVector& Pos, const FString& Text, const FLinearColor& Color, float Size = 1.f);
	/** Set while a continuous beam's tick is resolved: it shows its own running total instead. */
	bool bMuteFloat = false;
	UPROPERTY(BlueprintReadOnly) TArray<FCombatLogLine> LogLines;
	UPROPERTY(BlueprintReadOnly) TArray<FRobotFloatingText> Floaters;
	/** Camera shake request 0..1, read and decayed by the player controller. */
	float Shake = 0.f;

	// ---- placeholder effects (swap for Niagara systems) ----
	void FxSparks(const FVector& Pos, const FLinearColor& Color, float Scale = 1.f);
	void FxBeam(const FVector& A, const FVector& B, const FLinearColor& Color, float WidthM, float Life);
	void FxBlast(const FVector& Pos, float RadiusM, const FLinearColor& Color);
	void FxFlash(const FVector& Pos, const FLinearColor& Color, float Intensity, float RadiusM);

	const FRobotDuelData& Data() const;

private:
	void LaserShot(ARobotPawn* Owner, const FRobotShot& Shot, const FVector& Origin, const FVector& Direction, const FHitResult& Hit, bool bHit);
	struct FTimer { float T; TFunction<void()> Fn; };
	TArray<FTimer> Timers;
	TArray<TWeakObjectPtr<ARobotPawn>> Robots;
};
