// Builds the duel arena or the Salvage war map from data at runtime (floor, ring wall, pillars, low walls,
// containers, loose crates, explosive barrels, shop pads, earning rings, team bases, lights).
// Art: engine cubes / cylinders / planes dressed with the generated materials and textures (RobotArt.h):
// painted floor plates with arena markings, hazard-striped ring wall with a light strip, tiered stands,
// four floodlight towers with volumetric spot lights, concrete pillars and barriers, ribbed containers,
// crates and barrels. It also sets up the sky, fog and a post-process volume (bloom, vignette, grading)
// unless the level already has its own. Replace with a hand-made level when real art exists:
// keep the cover where the data says so the AI's cover / obstacle logic still matches.
//
// Coordinates: the prototype's ground point (x, z) is Unreal (X = z, Y = x), metres x 100.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RobotDuelTypes.h"
#include "RobotArena.generated.h"

class ARobotPawn;
class UStaticMeshComponent;
class UInstancedStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;
struct FRobotSurface;

/** A solid block the AI steers round (centre and half size in cm, yaw in radians). */
struct FArenaBlock
{
	FVector2D C = FVector2D::ZeroVector;
	FVector2D Half = FVector2D::ZeroVector;
	float Yaw = 0.f;
	bool bRingWall = false;
};

/** Concrete that chips and breaks: every hit takes HP, and each quarter lost knocks the top off (it drops lower
 *  and the broken piece tumbles away as physics rubble) until only a stump is left. Restored each match. */
struct FArenaBreakable
{
	TWeakObjectPtr<UStaticMeshComponent> C;
	/** pieces sitting on top (caps, lamps, a coping strip): they fall with the first break */
	TArray<TWeakObjectPtr<UStaticMeshComponent>> Tops;
	FVector BaseLoc = FVector::ZeroVector;
	FVector BaseScale = FVector::OneVector;
	float Hp = 1.f, MaxHp = 1.f;
	int32 Stage = 0;
	/** Village pieces: bFull = knocked down completely at the last stage (wall panels, fences, greenhouses);
	 *  bTrample = robots walk through it and flatten it; House = the house it holds up (INDEX_NONE = none). */
	bool bFull = false;
	bool bTrample = false;
	int32 House = INDEX_NONE;
	/** its entry in Blocks (moved out of the way once it is gone), and where that entry was */
	int32 BlockIdx = INDEX_NONE;
	FVector2D BlockC = FVector2D::ZeroVector;
	/** Alesino kit pieces (unit meshes sized like the engine cube): Broken = the ragged stub a panel is swapped for
	 *  at its first break, Whole = what it was (put back each match), Chunk = the mesh its rubble uses (null = its
	 *  own mesh), ChunkScale shapes that rubble (thin sheets off a greenhouse). */
	TWeakObjectPtr<UStaticMesh> Broken, Whole, Chunk;
	FVector ChunkScale = FVector::OneVector;
	/** 0 = concrete, wall, fence; 1 = a parked car (crumples, never stops a robot); 2 = a line pole (falls over).
	 *  Cars and poles are not in Blocks or Footprints and ignore pawns and the camera: only shots meet them. */
	uint8 Kind = 0;
	FQuat BaseRot = FQuat::Identity;
	/** what a robot must step on to flatten it: half size in the piece's own space, cm (zero = the unit cube) */
	FVector2D TrampleHalf = FVector2D::ZeroVector;
	/** poles: the entry in ARobotArena::Poles */
	int32 Aux = INDEX_NONE;
};

/** A line pole: the wire spans that hang on it. */
struct FArenaPole
{
	int32 Breakable = INDEX_NONE;
	TArray<int32> Spans;
};

/** Three wires between two neighbouring poles, each a run of thin cylinder instances. They sag between standing
 *  poles; when a pole falls its spans go slack and drop to the ground. */
struct FArenaSpan
{
	int32 PoleA = INDEX_NONE, PoleB = INDEX_NONE;
	/** first instance in the wire batch; 3 wires x Segs pieces */
	int32 First = 0, Segs = 8;
	/** the wires' length standing (cm) */
	float Length = 3000.f;
	bool bSlack = false;
};

/** A car crumpling or a pole falling: a short move from one pose to another. */
struct FArenaReact
{
	int32 Breakable = INDEX_NONE;
	float T = 0.f, Len = 1.f;
	FQuat FromRot = FQuat::Identity, ToRot = FQuat::Identity;
	FVector FromLoc = FVector::ZeroVector, ToLoc = FVector::ZeroVector, FromScale = FVector::OneVector, ToScale = FVector::OneVector;
};

/** A destructible village house: wall panels (breakables) and a roof that caves in when the roof is shot through
 *  or enough of the walls are gone. */
struct FArenaHouse
{
	TArray<int32> Walls;
	TArray<TWeakObjectPtr<UStaticMeshComponent>> Roof;
	FVector Center = FVector::ZeroVector;
	float RoofHp = 1.f, RoofMax = 1.f;
	bool bDown = false;
};

UCLASS()
class ROBOTDUEL_API ARobotArena : public AActor
{
	GENERATED_BODY()
public:
	ARobotArena();

	/** Build a map. bWar adds shops, earning rings and team bases. */
	void Build(const FMapDef& Map, bool bWar);
	/** Put the loose crates and explosive barrels back (new match). */
	void ResetProps();
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** Prototype (x, z) metres -> Unreal (X, Y) cm. */
	static FVector2D ToUE(float X, float Z) { return FVector2D(Z * RD_M, X * RD_M); }

	static ARobotArena* Find(const UObject* WorldContext);

	FMapDef MapDef;
	bool bWarMap = false;
	/** cm */
	float RadiusCm = 3400.f;
	TArray<FArenaBlock> Blocks;
	/** Pillar centres (cm): the AI hides behind these. */
	TArray<FVector2D> Pillars;
	/** Shop centres (cm). */
	TArray<FVector2D> Shops;
	/** House outlines for the minimap (centre, half size, yaw), drawn while the house stands. */
	TArray<FArenaBlock> Footprints;

	/** A round struck one of the arena's pieces: breakable concrete loses HP and may break. */
	void HitStructure(UPrimitiveComponent* C, float Damage, const FVector& Pt, const FVector& Dir);
	/** A blast: breakable concrete in the radius takes splash damage. */
	void BlastStructures(const FVector& Pos, float RadiusM, float Damage);
	/** Mark a box or cylinder (pivot in the middle, size = scale in m) as breakable concrete. Returns its index. */
	int32 Breakable(UStaticMeshComponent* C, float MaxHp, TArray<UStaticMeshComponent*> Tops = {});
	/** Robots flatten fences and greenhouses they walk into (village map). */
	virtual void Tick(float DeltaSeconds) override;

	// ---- online ----
	/** The crates and barrels, in the same order on the server and every client. */
	const TArray<TObjectPtr<AActor>>& NetProps() const { return Props; }
	/** Online client: the server broke piece Idx down to Stage / a house fell in. */
	void NetBreak(int32 Idx, int32 Stage, const FVector& Pt, const FVector& Dir);
	void NetCollapse(int32 H, const FVector& Dir);

	// ---- the map's breakable pieces, for the HUD's debug views and the review commands (read only)
	int32 NumBreakables() const { return Breakables.Num(); }
	int32 BreakStage(int32 I) const { return Breakables.IsValidIndex(I) ? Breakables[I].Stage : 0; }
	int32 BreakKind(int32 I) const { return Breakables.IsValidIndex(I) ? Breakables[I].Kind : 0; }
	FVector BreakLoc(int32 I) const { return Breakables.IsValidIndex(I) ? Breakables[I].BaseLoc : FVector::ZeroVector; }
	UStaticMeshComponent* BreakPiece(int32 I) const { return Breakables.IsValidIndex(I) ? Breakables[I].C.Get() : nullptr; }
	int32 NumHouses() const { return Houses.Num(); }
	bool HouseDown(int32 H) const { return Houses.IsValidIndex(H) && Houses[H].bDown; }

private:
	friend class ARobotDuelGameMode;
	friend class ARobotNetGameState;
	/** Cached material for a look, by name. */
	UMaterialInterface* Mat(FName Key, const FRobotSurface& Look);
	/** Any mesh piece. Parent null = world placement, otherwise relative to Parent. */
	UStaticMeshComponent* Piece(UStaticMesh* Mesh, USceneComponent* Parent, const FVector& LocCm, const FRotator& Rot, const FVector& SizeM, UMaterialInterface* M, bool bCollide, bool bShadow = true);
	/** A box the robots collide with and the AI knows about (when bBlock). */
	UStaticMeshComponent* Solid(const FVector& LocCm, const FVector& SizeM, float YawDeg, UMaterialInterface* M, bool bBlock = true, bool bRingWall = false);
	/** Glowing ring painted on the floor (additive). */
	UStaticMeshComponent* GlowRing(const FVector2D& XY, float RadiusM, float ZCm, const FLinearColor& Color, float Brightness);
	/** Soft additive glow shape (domes, light columns, beacons): Shape is a basic shape, sizes in m. */
	UStaticMeshComponent* GlowShape(UStaticMesh* Shape, const FVector& LocCm, const FVector& SizeM, const FLinearColor& Color, float Brightness);
	/** Sky, sun, fog and grading. bSunny = the city park's clear midday instead of the floodlit dusk. */
	void SpawnLights(bool bSunny = false);
	/** The sunny city park (RobotCity.cpp): road, pavements, buildings, courtyards, parked cars, trees, street furniture. */
	void BuildCity(const FMapDef& Map, bool bWar);
	/** The village from the satellite picture (RobotVillage.cpp): real roads, yards, fences, houses, church, greenhouses. */
	void BuildVillage(const FMapDef& Map, bool bWar);
	void BuildVillageTower();
	void BuildVillageCourtyardShops(const FMapDef& Map);
	/** Frostpeak Pass (RobotWinter.cpp): snowy mountains, the relay summit, the frozen lake, the old mine, pine woods, rock walls. */
	void BuildWinter(const FMapDef& Map, bool bWar);
	void BuildDesert(const FMapDef& Map, bool bWar);
	/** Coral Cove (RobotTropical.cpp): lagoon, palm beach, pier, wrecks, bamboo huts, jungle lookout. */
	void BuildTropical(const FMapDef& Map, bool bWar);
	/** MARS 2230 (RobotMars.cpp): mass driver, loading pad, industrial yard, research module, rock pass, pump station. */
	void BuildMars(const FMapDef& Map, bool bWar);
	/** A unique rock formation (RobotWinter.cpp): a noise-displaced procedural mesh with collision, snow on its upper faces. */
	class UProceduralMeshComponent* Rock(const FVector& FootCm, const FVector& SizeM, float YawDeg, int32 Seed, bool bSolid, float Jag = 1.f);
	/** A house falls in: the roof drops as rubble, the walls left standing are shaken loose. */
	void CollapseHouse(int32 H, const FVector& Dir);
	/** after a wall panel broke: cave the roof in once enough of the walls are gone */
	void CheckHouse(int32 H, const FVector& Pt, const FVector& Dir);
	void SpawnChunk(UStaticMeshComponent* From, const FVector& Pos, const FVector& SizeM, const FVector& Push);
	TArray<FArenaHouse> Houses;
	TArray<int32> Trample;
	float TrampleT = 0.f;
	/** One instance of a shared mesh + material (many windows, wheels, leaves... in one draw). Collision optional. */
	void Inst(FName Key, UStaticMesh* Mesh, UMaterialInterface* M, const FVector& LocCm, const FRotator& Rot, const FVector& SizeM, bool bCollide = false, bool bShadow = true);
	/** Invisible box the robots, shots and AI treat as solid (cut big buildings into AI-sized blocks). */
	void Blocker(const FVector& LocCm, const FVector& SizeM, float YawDeg = 0.f);
	void BuildDressing(const FMapDef& Map, bool bWar);
	void SpawnProps();
	void BreakTo(FArenaBreakable& B, int32 Stage, const FVector& Pt, const FVector& Dir);
	void RestoreBreakables();
	TArray<FArenaBreakable> Breakables;
	// ---- parked cars and line poles (RobotArenaProps.cpp): they never block a robot, the camera or the AI
	/** A car (a real-size mesh with its wheels on the ground at LocCm). Crushed = what it is swapped for when flattened. */
	int32 AddCar(UStaticMesh* Mesh, UStaticMesh* Crushed, const FVector& LocCm, const FRotator& Rot, UMaterialInterface* Paint);
	/** A line pole (a real-size mesh, its foot at LocCm). Returns its entry in Poles. */
	int32 AddPole(UStaticMesh* Mesh, const FVector& LocCm, const FRotator& Rot);
	/** Three sagging wires between two poles. */
	void AddSpan(int32 PoleA, int32 PoleB);
	/** the car or pole B takes its hit: returns the stage it is really in afterwards */
	void ReactProp(FArenaBreakable& B, int32 Stage, const FVector& Pt, const FVector& Dir);
	void StepReacts(float Dt);
	void PoseSpan(int32 Si);
	void RestoreProps();
	/** where wire W (0..2) hangs on a pole now, world cm */
	FVector WireEnd(int32 Pole, int32 W) const;
	TArray<FArenaPole> Poles;
	TArray<FArenaSpan> WireSpans;
	TArray<FArenaReact> Reacts;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> WireIsm;
	UPROPERTY() TArray<TObjectPtr<AActor>> Debris;
	UPROPERTY() TArray<TObjectPtr<AActor>> Props;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Pieces;
	UPROPERTY() TMap<FName, TObjectPtr<UMaterialInterface>> Mats;
	UPROPERTY() TMap<FName, TObjectPtr<UInstancedStaticMeshComponent>> Isms;
	UPROPERTY() TArray<TObjectPtr<AActor>> Spawned;
};

/** Explosive barrel: soaks shots, then blows up and can chain into its neighbours. */
UCLASS()
class ROBOTDUEL_API ARobotBarrel : public AActor
{
	GENERATED_BODY()
public:
	ARobotBarrel();
	void Init(const FBarrelDef& Def);
	void TakeHit(float Dmg, ARobotPawn* Src);
	void Push(const FVector& Dir, float Impulse);

	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Mesh;
	FBarrelDef Def;
	float Hp = 25.f;
	bool bExploding = false;
};
