// Loads RobotDuelData.json once per game instance and holds the pure rule functions
// (stats, armour, ricochet, fusion recipes, prices) ported from the prototype.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "RobotDuelTypes.h"
#include "RobotMovementPace.h"
#include "RobotDuelData.generated.h"

/** Returns the grade/level/MK state of an item: (category, id) -> state. Category: chassis, legs, reactors, armor, weapons, modules. */
using FItemStateFn = TFunction<FItemState(const FString& /*Category*/, const FString& /*Id*/)>;

USTRUCT(BlueprintType)
struct FArmorResult
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly) float Dmg = 0.f;
	UPROPERTY(BlueprintReadOnly) bool bRic = false;
};

UCLASS()
class ROBOTDUEL_API URobotDuelDataSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	/** Re-reads Content/Data/RobotDuelData.json (handy while balancing). */
	UFUNCTION(BlueprintCallable, Category = "Robot Duel") bool ReloadData();

	const FRobotDuelData& GetData() const { return Data; }
	/** The tactical stand only (RobotTacticalLab.cpp): its sweeps and overrides change a loaded value for one run and
	 *  put it back when the run ends. Nothing is written to disk. */
	FRobotDuelData& StandData() { return Data; }
	UFUNCTION(BlueprintPure, Category = "Robot Duel") bool IsLoaded() const { return bLoaded; }

	static URobotDuelDataSubsystem* Get(const UObject* WorldContext);
	/** Shortcut: the loaded data from any world object. Asserts if the subsystem is missing. */
	static const FRobotDuelData& D(const UObject* WorldContext);

	// ---- pure rules (static so they can be used anywhere) ----

	/** Port of computeStats(). */
	static FRobotStats ComputeStats(const FRobotDuelData& Data, const FRobotLoadout& Lo, const FItemStateFn& GetState);
	/** Stats with every item at Common, level 0, MK 1. */
	UFUNCTION(BlueprintCallable, Category = "Robot Duel") FRobotStats ComputeBaseStats(const FRobotLoadout& Lo) const;

	/** Number of armour plates a build carries (must match ARobotPawn::BuildModel). */
	static int32 TileCount(const FRobotDuelData& Data, const FRobotLoadout& Lo);
	/** damage taken = raw * K / (K + max(0, armour / max(cos, slopeMinCos) - pen)). Cos < 0 means "no angle" (splash, fire). */
	static FArmorResult ResolveArmor(const FRulesDef& R, float Raw, float Pen, float Armor, float Cos);
	/** Chance that a round glances off. */
	static float RicochetChance(const FRulesDef& R, float Surf, float Round, float Cos, float Pen, float Armor);

	static float ItemMult(const FRobotDuelData& Data, const FItemState& S);
	/** Damage multiplier of a gun: like ItemMult, but low-DPS guns (Upgrades.LowDps) gain more per MK level. */
	static float WeaponDamageMult(const FRobotDuelData& Data, const FWeaponDef& Def, const FItemState& S);
	static bool IsLowDps(const FRobotDuelData& Data, const FWeaponDef& Def);
	/** Direct damage per second: damage x pellets x salvo x fire rate (no fire, bomblets or chain jumps). */
	static float WeaponDps(const FWeaponDef& Def);
	/** Balance (docs/BALANCE.md): shrinks each fusion's damage gain to FusionRules.GainKeep, keeping every fusion at or above its inputs.
	 *  ReloadData runs it once; code that reads the JSON itself (tests, tools) runs it too to see the game's numbers. */
	static void CompressFusionGains(FRobotDuelData& Data);
	static float ItemWeightMult(const FRobotDuelData& Data, const FItemState& S);

	/** Fusion recipe for two hand guns (order does not matter), or nullptr. */
	static const FFusionRecipe* RecipeFor(const FRobotDuelData& Data, const FString& A, const FString& B);
	static int32 FusionCost(const FRobotDuelData& Data, const FFusionRecipe& F);
	/** Weapon level (MK - 1) of a merged gun: the inputs' average MK rounded down, minus FusionRules.MkDrop, never below MK1. Two MK2 guns give an MK1 gun. */
	static int32 FusedLevel(const FRobotDuelData& Data, int32 LevelA, int32 LevelB);
	/** " I", " II" or " III" for a fused gun's tier, empty for a shop gun. */
	static FString TierLabel(int32 Tier);
	/** The city park war map layout: shops, earning zones (the main road pays the most), crates and barrels. The buildings, cars and trees are built by ARobotArena::BuildCity. See RobotCity.cpp. */
	static FMapDef MakeCityMap(const FRobotDuelData& Data);
	/** The village war map (RobotVillage.cpp): the main road pays most, roadside and yards less. Art: ARobotArena::BuildVillage. */
	static FMapDef MakeVillageMap(const FRobotDuelData& Data);
	/** Frostpeak Pass (RobotWinter.cpp): a large snowy mountain map with three control points. Art: ARobotArena::BuildWinter. */
	static FMapDef MakeWinterMap(const FRobotDuelData& Data);
	static FMapDef MakeDesertMap(const FRobotDuelData& Data);
	/** Coral Cove (RobotTropical.cpp): a tropical lagoon, beach, dunes and jungle hill with three control points. */
	static FMapDef MakeTropicalMap(const FRobotDuelData& Data);
	/** MARS 2230 (RobotMars.cpp): a crater mining station under a mass driver, three lanes, three/five control points. */
	static FMapDef MakeMarsMap(const FRobotDuelData& Data);
	/** Shop price of a gun; a fused gun is worth both of its inputs plus the fusion cost (recursively for tiers II and III). */
	static int32 WeaponPrice(const FRobotDuelData& Data, const FString& Id);

	static FLinearColor HexColor(const FString& Hex, const FLinearColor& Fallback = FLinearColor::White);
	/** Adds every cosmetic pack file (*.json) in Folder to Data.Cosmetics. Returns how many packs were read. */
	static int32 LoadCosmeticPacks(FRobotDuelData& Data, const FString& Folder);

private:
	UPROPERTY() FRobotDuelData Data;
	FRobotMovementBaseline MovementBaseline;
	void RefreshMovementPace(const UWorld* World);
	bool bLoaded = false;
};
