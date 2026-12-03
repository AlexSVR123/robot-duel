// The village map's living ground (RobotVillageScenery.cpp): the terrain, the trees that move, the grass, the water.
//
// Terrain: a height field in code (RobotVillageGround.cpp) laid over the satellite layout. The main road stays level
// at Z = 0 (the shops and the paying strip sit on it); the ground climbs to a hill north-west of the cottages,
// falls into a hollow with a pond south-east of the road, a brook runs out of it to the east, the land rolls
// gently everywhere else and rises into hills beyond the boundary fence. Roads are flat across and follow the
// ground along; every house, the church and the spawn yards stand on a levelled pad. The mesh is a procedural
// mesh in chunks with collision (shots, blasts, debris and traces hit it); robots do not collide with it, they
// follow FRobotGround::Z, so the AI's flat steering keeps working.
//
// Trees: trunk and branch pieces and leaf cards are instances, grouped by area. Every tree is a damped spring
// (the crown tilts about a pivot on the trunk) and every leaf cluster has its own lighter spring, so a shell
// flying past or a blast nearby makes the crown swing, settle, and the leaves shiver; strong blasts tear clusters
// off and send loose leaves fluttering down. The steady breeze is in the foliage material (world position offset).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RobotDuelTypes.h"
#include "RobotVillageScenery.generated.h"

class ARobotArena;
class UProceduralMeshComponent;
class UInstancedStaticMeshComponent;
class UHierarchicalInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;
class UPrimitiveComponent;
class UMaterialInstanceDynamic;
class UPointLightComponent;
struct FRobotSurface;

/** Ground height of the current map. The flat maps answer 0. */
struct ROBOTDUEL_API FRobotGround
{
	/** world cm under (X, Y) world cm */
	static float Z(float X, float Y);
	static float Z(const FVector& P) { return Z(P.X, P.Y); }
	static bool HasTerrain();
	/** 0 = turf (or no earth at all) .. 1 = churned mud under (X, Y) world cm: worn paths, verges, beds, ploughed fields. */
	static float Mud(float X, float Y);
	/** Robots slide over the terrain by height, not by collision: their sweeps must ignore it. */
	static void IgnoreTerrain(UPrimitiveComponent* Mover);
	/** The same for a scene query that stands in for a robot (the route grid). */
	static void IgnoreTerrain(struct FCollisionQueryParams& Query);
	/** A round flew from A to B this frame (Strength about 0.5 for small arms up to 4 for heavy shells). */
	static void AirPass(const FVector& A, const FVector& B, float Strength);
	/** A blast at P (radius m, damage): trees round it are thrown back, leaves torn off. */
	static void Blast(const FVector& P, float RadiusM, float Damage);
	/** Open flame at P (a flamethrower's stream, burning fuel on the ground, a robot on fire) warms the trees
	 *  within RadiusM by Amount; a tree catches at 1. The server decides: a client's call does nothing. */
	static void Heat(const FVector& P, float RadiusM, float Amount);
	/** New match: the trees get their leaves back. */
	static void Reset();
	/** Push strength of a weapon's round, for AirPass. */
	static float PassStrength(const FWeaponDef& D);
};

/** What the village layout tells the terrain (map metres: x along the main road, z across, south = +z). */
struct FVillageGroundSpec
{
	struct FLine { TArray<FVector2D> P; float W = 4.f; int32 Kind = 0; };
	struct FPad { FVector2D C = FVector2D::ZeroVector; float HalfL = 1.f, HalfW = 1.f, Deg = 0.f; };
	TArray<FLine> Roads;
	/** the level main road: from (MainX0, 0) east past the boundary (or only as far as MainX1) */
	float MainX0 = -40.f;
	float MainX1 = 1.e9f;
	TArray<FPad> Pads;
	/** levelled round yards: centre and radius (spawn yards) */
	TArray<FVector> Discs;
	float Radius = 105.f;
};
/** RobotVillage.cpp: the layout's roads, house pads and yards. */
FVillageGroundSpec VillageGroundSpec(const FMapDef& Map);

UCLASS()
class ROBOTDUEL_API ARobotVillageScenery : public AActor
{
	GENERATED_BODY()
public:
	ARobotVillageScenery();

	/** Builds the terrain for the village map (call before anything is placed on it). */
	static ARobotVillageScenery* Create(ARobotArena* Arena, const FMapDef& Map);
	static ARobotVillageScenery* Get();

	virtual void Tick(float Dt) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	// ---- ground (map metres in, metres out)
	float H(const FVector2D& P) const { return HeightCm(P.Y * 100.f, P.X * 100.f) * 0.01f; }
	float H(float X, float Z) const { return HeightCm(Z * 100.f, X * 100.f) * 0.01f; }
	/** world cm, exactly the mesh's triangles */
	float HeightCm(float UX, float UY) const;
	/** How bare and wet the earth of the two villages is under (UX, UY) world cm: 0 = turf .. 1 = churned mud. 0 on every other map. */
	float MudCm(float UX, float UY) const;
	/** unit normal, world space */
	FVector Normal(float UX, float UY) const;
	/** level of the pond's water (m) and its centre (map m) */
	float PondLevel = -2.f;
	FVector2D PondC = FVector2D(82.f, 50.f);

	// ---- draped meshes: lie on the ground, lifted by LiftM; UVs in metres / Tile
	/** a strip along a polyline (map m); Crown lifts the middle (asphalt) */
	void Ribbon(const TArray<FVector2D>& Pts, float WidthM, float LiftM, UMaterialInterface* M, float Tile, float Crown = 0.f, float Step = 1.5f);
	/** a rectangle (L along Deg, W across) or an ellipse inscribed in it */
	void Patch(const FVector2D& C, float Deg, float L, float W, float LiftM, UMaterialInterface* M, float Tile, bool bRound);

	// ---- instances (world cm transforms). Key names a shared mesh + material batch.
	int32 Add(FName Key, UStaticMesh* Mesh, UMaterialInterface* M, const FTransform& T, bool bCollide = false, bool bShadow = true, float CullM = 0.f);
	/** a box / cylinder / sphere sized in metres (pivot in the middle), at map point P lifted Z m above the ground there */
	int32 Box(FName Key, UStaticMesh* Mesh, UMaterialInterface* M, const FVector& WorldCm, const FRotator& Rot, const FVector& SizeM, bool bCollide = false, bool bShadow = true, float CullM = 0.f);
	/** Instance (Key, Index) disappears while Owner is hidden or gone (window trim follows its wall panel, and so on). */
	void Follow(UStaticMeshComponent* Owner, FName Key, int32 Index);
	/** the batch of a key (null until its first instance), to dress a mesh's other material slots */
	UInstancedStaticMeshComponent* Batch(FName Key) const { return Isms.FindRef(Key); }

	// ---- trees. Species: 0 broadleaf (lime / willow), 1 birch, 2 apple, 3 spruce, 4 poplar
	void Tree(const FVector2D& P, int32 Species, float Scale, bool bSolid, bool bFar = false);
	/** Frostpeak's conifers (RobotWinterTrees.cpp). Kind: 0..2 spruces (full, slim, old broken), 3 young spruce,
	 *  4 tall pine, 5 wind-flagged pine, 6 dead snag. bFar = a cheap lifeless spruce outside the field. */
	void Conifer(const FVector2D& P, int32 Kind, float Scale, float YawDeg, bool bSolid, bool bFar = false);
	static int32 ConiferKinds();
	/** grass, flowers, reeds and stones over the open ground; Keep(P) says where they may go (map m) */
	void Scatter(TFunctionRef<bool(const FVector2D&)> Keep);
	/** the pond: a water sheet over the hollow, reeds round it */
	void Pond(UMaterialInterface* Water);

	/** foliage looks (null when the generated art is missing: then the trees use leaf balls) */
	UMaterialInterface* LeafMat(int32 Look);
	/** a surface material, made once per key */
	UMaterialInterface* Surf(FName Key, const FRobotSurface& Look);

	void Push(const FVector& A, const FVector& B, float Strength);
	void Blast(const FVector& P, float RadiusM, float Damage);
	void Heat(const FVector& P, float RadiusM, float Amount);
	/** Online client: the server's tree Index has caught fire and will burn for BurnLen seconds. */
	void NetIgnite(int32 Index, float BurnLen);
	void ResetTrees();

	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> Chunks;
	/** the village's boundary radius (m) */
	float Radius = 105.f;

	// ---- the winter mountains (RobotWinterGround.cpp): the same machinery, a snowy height field and look
	bool bWinter = false;
	bool bDesert = false;
	// ---- Coral Cove (RobotTropicalGround.cpp): the beach height field, the sea, the palms
	bool bTropical = false;
	/** MARS 2230 (RobotMarsGround.cpp): the crater height field */
	bool bMars = false;
	/** Sunshine City: Afterlight (RobotCityGround.cpp): crowned streets, gutters, subsidence, the flooded courts.
	 *  The city also sets bAutumn: it uses the Alesino trees, ground cover and wind. */
	bool bCity = false;
	/** Leafy(): the shelter of a map point (null = the houses of Alesino) and the leaf material (null = M_AL_Foliage) */
	float (*ShelterFn)(const FVector2D&) = nullptr;
	UPROPERTY() TObjectPtr<UMaterialInterface> LeafyFoliage;
	/** a still water sheet over every 1 m cell within RadiusM of a map point that lies under LevelM */
	void WaterSheet(const FVector2D& C, float RadiusM, float LevelM, UMaterialInterface* Water);

	// ---- the village in autumn: Alesino (RobotAutumnScenery.cpp; the art is /Game/Alesino, see RobotAutumnArt.h)
	bool bAutumn = false;
	/** A generated deciduous tree. Kind: 0, 1 birch; 2, 3 maple; 4, 5 lime; 6 oak; 7, 8 apple; 9, 10 shrub.
	 *  Turn = how far its leaves have turned (0 green .. 0.5 gold .. 0.7 orange .. 1 brown), Bare = the share already
	 *  fallen; negative = by species and place. Its leaves and twigs move with the wind in the material (MPC_Autumn);
	 *  shells and blasts shake it, tear leaves off it and can set it alight like the other trees. */
	void Leafy(const FVector2D& P, int32 Kind, float Scale, float YawDeg, bool bSolid, bool bFar = false, float Turn = -1.f, float Bare = -1.f);
	static int32 LeafyKinds();
	/** A road, path or bed draped on the ground with a ragged edge (M_AL_Road: vertex alpha = how solid, R = verge dirt
	 *  creeping in, G = standing water). EdgeM = width of the broken edge; Ruts = wheel tracks that hold water. */
	void Road(const TArray<FVector2D>& Pts, float WidthM, float LiftM, UMaterialInterface* M, float Crown = 0.f, float EdgeM = 0.6f, float Dirt = 0.5f, float Ruts = 0.f, float Step = 1.5f, bool bClosed = false);
	void RoadPatch(const FVector2D& C, float Deg, float L, float W, float LiftM, UMaterialInterface* M, bool bRound, float EdgeM = 0.6f, float Dirt = 0.5f, float Water = 0.3f);
	/** Autumn ground cover: tufts of tired grass and single fallen leaves. Ground(P): 0 = nothing lies here (inside
	 *  a building, under a greenhouse), 1 = a road, path or yard (leaves only), 2 = open ground (grass and leaves). */
	void AutumnScatter(TFunctionRef<int32(const FVector2D&)> Ground);
	/** how thick the fallen leaves lie at a map point (0..1): under and downwind of the trees, in the lee of houses and fences */
	float LeafFall(const FVector2D& P) const;
	/** one leaf-litter card (a 1 m patch of distinct leaves) lying on the ground or a roof */
	void Litter(const FVector& WorldCm, const FVector& Normal, float SizeM, float YawDeg, float Turn, float Density);
	/** Loose leaves are the wind's business in autumn (ARobotAutumnWind flies them with Niagara): a tree that is
	 *  shaken or torn hands them over here instead of spawning the old leaf bits. */
	TFunction<void(const FVector& At, float RadiusCm, int32 N, const FVector& Push, float Turn)> OnShed;
	/** Crowns that still carry leaves near a point, for the wind's leaf fall. */
	struct FLeafSource { FVector Centre = FVector::ZeroVector; float Radius = 300.f, Leaves = 1.f, Turn = 0.5f, GroundZ = 0.f; int32 Shape = 0; };
	void LeafSources(const FVector& Near, float RangeCm, TArray<FLeafSource>& Out) const;
	/** a coconut palm at map point P (living tree: sways, loses fronds, burns); LeanYaw = world yaw the trunk leans to */
	void Palm(const FVector2D& P, float Scale, float LeanYaw, bool bSolid);
	/** the sea and lagoon sheet at sea level over the height field; returns its material (the weather drives the waves) */
	class UMaterialInstanceDynamic* SeaSheet();
	/** the frozen lake: centre (map m), radius of the ice (m), level of the ice (m) */
	FVector2D LakeC = FVector2D(-105.f, 0.f);
	float LakeR = 27.f, LakeLevel = -3.4f;
	/** 0 = old wind-blown snow, rocks bare; 1 = fresh snow over everything. The weather drives it (ARobotWeather). */
	void SetSnowCover(float Cover);
	float SnowCover = 0.f;
	/** the snow look shared by roofs, ledges and the caps on the spruces; the ground / rock look (vertex coloured) */
	UMaterialInterface* SnowMat();
	UMaterialInterface* GroundMat() const;
	/** a snow drift, cornice or ledge: a flattened ball of snow at a world point */
	void Drift(const FVector& WorldCm, const FVector& SizeM, float YawDeg);
	/** the lake's ice sheet and the frozen-in reeds round it */
	void IceSheet(UMaterialInterface* Ice);
	/** Live foliage to hide in: are there at least two trees round P (map m, within RadiusM) that have not burnt? */
	bool CoverAt(const FVector2D& P, float RadiusM) const;
	/** Optical cover only: leaves may hide a target without stopping a bullet. */
	float FoliageTransmission(const FVector& From,const FVector& To) const;
	void AddFoliageScreen(const FVector& Centre,const FVector& Radii,float Density=.6f);
#if !UE_BUILD_SHIPPING
	friend struct FRobotPerceptionReview;
#endif
	/** trees on fire right now (the HUD / tests can show it) */
	int32 BurningTrees() const { return Burning.Num(); }

private:
	/** the late-afternoon mood: sun, sky light, fog, grading, clouds (the arena spawned the actors) */
	void TuneLight();
	/** the winter mood: a low clear morning sun over the snow (the weather changes it from there) */
	void TuneWinterLight();
	/** Alesino: a low soft October sun after rain */
	void TuneAutumnLight();
	void BuildAutumnTerrain(const FVillageGroundSpec& Spec);
	/** fallen leaves on the ground grid (0..1 per vertex), kept for LeafFall() */
	TArray<float> LeafGrid;
	/** bare wet earth on the ground grid (0..1 per vertex: what the terrain material draws as mud), kept for MudCm() */
	TArray<float> MudGrid;
	void BuildWinterTerrain(const FMapDef& Map);
	void BuildDesertTerrain(const FMapDef& Map);
	void BuildTropicalTerrain(const FMapDef& Map);
	void BuildMarsTerrain(const FMapDef& Map);
	void BuildCityTerrain(const FMapDef& Map);
	/** Afterlight: cold overcast, a low warm sun down the boulevard */
	void TuneCityLight();
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> WGround;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> WNeedles;
	/** a second, darker needle tone so neighbouring spruces are not all one green */
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> WNeedles2;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> WSnow;
	UPROPERTY() TArray<TObjectPtr<AActor>> Extra;
	// height grid (tensor product, fine in the middle, coarse far out), world cm
	TArray<float> AX, AY, HGrid;
	int32 NX = 0, NY = 0;
	float Hat(int32 I, int32 J) const { return HGrid[J * NX + I]; }
	void BuildTerrain(const FVillageGroundSpec& Spec);

	TWeakObjectPtr<ARobotArena> Arena;
	UPROPERTY() TMap<FName, TObjectPtr<UInstancedStaticMeshComponent>> Isms;
	UPROPERTY() TArray<TObjectPtr<UProceduralMeshComponent>> Drapes;
	UPROPERTY() TArray<TObjectPtr<UMaterialInterface>> Looks;
	UPROPERTY() TMap<FName, TObjectPtr<UMaterialInterface>> Surfs;
	UInstancedStaticMeshComponent* Ism(FName Key, UStaticMesh* Mesh, UMaterialInterface* M, bool bCollide, bool bShadow, float CullM, bool bHier);

	struct FFollow { TWeakObjectPtr<UStaticMeshComponent> Owner; TWeakObjectPtr<UInstancedStaticMeshComponent> Ism; int32 Index = 0; FTransform Rest; bool bHidden = false; };
	TArray<FFollow> Follows;
	float FollowT = 0.f;

	// ---- moving trees
	struct FPart
	{
		TWeakObjectPtr<UInstancedStaticMeshComponent> Ism;
		int32 Index = 0;
		FTransform Rest;
		int32 Cluster = -1; // -1 = branch / trunk piece (moves with the crown only); -2 = stays put (the lower trunk)
		/** 0 wood, 1 foliage (burns away), 2 snow (shaken off, melts), 3 charred wood (shows as the tree burns) */
		uint8 Kind = 0;
	};
	struct FCluster { FVector Rest = FVector::ZeroVector; FVector Off = FVector::ZeroVector, Vel = FVector::ZeroVector; bool bGone = false; float Radius = 100.f; };
	struct FTree
	{
		FVector Base = FVector::ZeroVector, Pivot = FVector::ZeroVector, Crown = FVector::ZeroVector;
		float CrownR = 300.f, Height = 800.f, Freq = 0.7f, Mass = 1.f;
		FVector2D Tilt = FVector2D::ZeroVector, TiltV = FVector2D::ZeroVector;
		TArray<FPart> Parts;
		TArray<FCluster> Clusters;
		int32 Look = 0;
		bool bActive = false, bFar = false;
		/** snow lying on the boughs, 1 = full; every shake knocks some off */
		float Snow = 1.f;
		/** heat taken from blasts and burning neighbours; it catches fire at 1 */
		float Heat = 0.f;
		/** fire: Burn = seconds burning (< 0 = not on fire), Char = how far it has burnt (0..1) */
		float Burn = -1.f, BurnLen = 22.f, Char = 0.f, Smoulder = 0.f;
		bool bBurnt = false;
		/** the look of this tree's fire: where its seats of flame sit, when they are fed next, how much burning
		 *  litter it has dropped (each machine draws its own from the one ignition) */
		float FireSeed = 0.f, SiteIn = 0.f;
		uint8 Litter = 0;
		/** Alesino's trees: one crown mesh whose leaves thin out (Bare, per-instance data 0) instead of clusters
		 *  being torn off; Bare0 = how bare it stands at the start of a match, Turn = its autumn colour,
		 *  LeafPart = the crown in Parts */
		bool bLeafy = false;
		float Bare = 0.f, Bare0 = 0.f, Turn = 0.5f;
		int32 LeafPart = INDEX_NONE;
		/** which flying leaf its leaves are: 0 birch, 1 lime / apple / shrub, 2 maple, 3 oak */
		uint8 LeafShape = 0;
	};
	void SetBare(FTree& T, float Bare);
	TArray<FTree> Trees;
	struct FFoliageScreen { FVector Centre,Radii;float Density=.6f; };
	TArray<FFoliageScreen> FoliageScreens;
	/** tree indices by 20 m cell */
	TMap<FIntPoint, TArray<int32>> TreeCells;
	TArray<int32> ActiveTrees;
	void Wake(int32 Ti);
	void StepTrees(float Dt);
	void Strip(FTree& T, int32 Ci, const FVector& Away);
	/** knock Amount (0..1) of the tree's snow off: it drops in clumps and a powder puff */
	void ShakeSnow(int32 Ti, float Amount, const FVector& Push);
	/** NetBurnLen > 0: the server's burn time, replayed on a client. */
	void Ignite(int32 Ti, float NetBurnLen = 0.f);
	void StepFire(float Dt);
	TArray<int32> Burning;
	struct FFireLight { int32 Tree = INDEX_NONE; TWeakObjectPtr<UPointLightComponent> L; float Phase = 0.f; };
	TArray<FFireLight> FireLights;
	float FireFxT = 0.f;
	float LastCover = -1.f;
	/** falling clumps of snow off the boughs */
	struct FSnowBit { FVector P, V; float Size = 0.2f, Age = 0.f, Life = 4.f; bool bLanded = false; int32 Index = -1; };
	TArray<FSnowBit> SnowBits;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> SnowIsm;
	void StepSnowBits(float Dt);
	int32 TreeGroup(const FVector2D& P) const;

	// ---- loose leaves
	struct FLeafBit { FVector P, V; FRotator R; float Spin = 0.f, Age = 0.f, Life = 6.f, Phase = 0.f; bool bLanded = false; int32 Index = -1; };
	TArray<FLeafBit> LeafBits;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> LeafIsm;
	void Shed(const FVector& At, float RadiusCm, int32 N, const FVector& Push, int32 Look);
	void StepLeaves(float Dt);
};
