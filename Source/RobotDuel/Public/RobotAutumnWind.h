// The wind over Alesino (the Village map in autumn).
//
// One wind for everything that moves: a steady breeze of 2 to 4 m/s from the west-south-west and irregular gusts
// of 6 to 9 m/s that last 3 to 7 s and come 15 to 35 s apart. A gust is a front that crosses the map at 12 m/s, so
// the trees, the grass and the loose leaves at one place answer it together and a little later than those upwind.
//
//  - Materials: every tick the wind writes its direction, the steady strength, a running clock and the two gusts
//    that can be on the map at once into the parameter collection MPC_Autumn (FRobotAutumnArt::SetWind). The
//    foliage, grass, litter and puddle materials work the bending out per vertex from those numbers; each tree
//    adds its own shelter (per-instance data), so trees in the lee of a house move less.
//  - Leaves in the air: a small pool of Niagara components (NS_AL_Leaves, mesh particles: real leaf shapes that
//    tumble, glide and settle) is moved round the camera: to the nearest crowns that still carry leaves (a few
//    fall all the time, many in a gust), to the ground where leaves lie thick (a gust lifts them and runs them
//    along the ground), and to where a shell, a blast or a robot's feet throw them up. The budget is the pool:
//    rate x lifetime, a few hundred leaves at most; nothing is an actor or a physics body, nothing traces.
//    Leaves are not sent through walls: an emitter's leaves live only as long as their way downwind is clear.
//  - Sound: the wind in the open, the rush of a gust, leaves rustling in the nearest crowns, dry leaves running
//    over the ground, a branch creaking. All of it is placed in the world and fades behind houses.
//
// Time: the gusts are a pure function of the gust clock (ARobotAutumnWind::GustOf). While a match runs the gust
// clock is the match's own replicated time, so the server and every client, however late it joined, are in the
// same gust; nothing else is replicated. The material clock is the world's time: a pause stops the wind, slow
// motion slows it, with the leaves and the trees together. The wind never touches ballistics or movement.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RobotAutumnWind.generated.h"

class ARobotArena;
class UNiagaraComponent;
class UNiagaraSystem;
class UAudioComponent;

UCLASS()
class ROBOTDUEL_API ARobotAutumnWind : public AActor
{
	GENERATED_BODY()
public:
	ARobotAutumnWind();
	/** What a map tells the wind about itself (map metres): where it blows to, how sheltered a point is (0..1),
	 *  whether a point is inside a building (and how tall that is). Null = Alesino (RobotVillageLayout.h). */
	struct FLayout
	{
		FVector2D Dir = FVector2D(-0.5f, -0.866f);
		float (*Shelter)(const FVector2D&) = nullptr;
		bool (*InBuilding)(const FVector2D&, float, float*) = nullptr;
	};
	static ARobotAutumnWind* Create(ARobotArena* Arena, const FLayout* Layout = nullptr);
	static ARobotAutumnWind* Find(const UObject* WorldContext);
	virtual void Tick(float Dt) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	/** One gust: when its front crosses the middle of the map (s on the gust clock), how long it blows at one place, how much it adds (0..1). */
	struct FGust { float Start = -100.f, Len = 5.f, Amp = 0.f; };
	/** Gust number Index of a match: the same on every machine. */
	static FGust GustOf(int32 Index);
	/** Strength at a world point now: about 0.3 in the steady breeze, 0.6 to 1 as a gust passes; less in shelter. */
	float StrengthAt(const FVector& WorldCm) const;
	/** m/s for a strength */
	static float SpeedMs(float Strength) { return 1.2f + Strength * 8.f; }
	/** where it blows to (Unreal, unit, level) */
	FVector Direction() const { return WindDir; }
	/** 0 open ground .. 1 right behind a wall */
	float ShelterAt(const FVector& WorldCm) const;
	/** how far a leaf at Height (cm above the ground) can drift downwind from a point before it meets a building (cm, at most 6000) */
	float FreePath(const FVector& WorldCm, float HeightCm) const;

	/** s: the material clock (world time) and the gust clock (the match's time while a match runs) */
	float Clock = 0.f, GustClock = 0.f;
	/** review and tests: -1 the weather's own gusts, 0 hold it calm, 1 hold one long gust */
	int32 Forced = -1;
	/** leaves the pool is asked to keep in the air now (rate x lifetime) */
	float LeafBudgetNow() const { return LeafLoad; }
	/** live particles, counted */
	int32 LeavesAlive() const;
	/** s: how long the oldest running leaf emitter has simulated (it stands still in a pause, crawls in slow motion) */
	float LeafSimAge() const;
	/** the steady strength now and the gust on top of it at the map's middle */
	float BaseNow = 0.3f, GustNow = 0.f;

	/** leaves thrown up at a point (a tree shaken or torn by fire, a blast over fallen leaves, a robot's feet) */
	void Burst(const FVector& At, float RadiusCm, int32 N, const FVector& Push, float Turn);

	/** What the map swaps in later and nothing references until then (a crushed car, a wall's ragged stub, the whole
	 *  car a new match puts back): kept loaded for as long as the map stands, or the garbage collector takes it. */
	UPROPERTY() TArray<TObjectPtr<UObject>> Keep;

private:
	FVector WindDir = FVector(-0.866f, -0.5f, 0.f);
	FLayout Map;
	float Seconds = 0.f;
	/** shelter on a 2 m grid over the village (map metres -130..130) */
	TArray<float> Shelter;
	int32 GridN = 0;
	float GridMin = -130.f, GridStep = 2.f;

	// ---- leaves in the air
	UPROPERTY() TObjectPtr<UNiagaraSystem> LeafFx;
	UPROPERTY() TArray<TObjectPtr<UNiagaraComponent>> Pool;
	struct FSlot { float Rate = 0.f, Life = 4.f, Until = 0.f; int32 Shape = 0; bool bOn = false; };
	TArray<FSlot> Slots;
	float DirectT = 0.f, LeafLoad = 0.f;
	int32 NextBurst = 0, NextGround = 0;
	void Direct(const FVector& Cam);
	void Feed(int32 Slot, const FVector& At, float GroundZ, float Radius, float Rate, float Life, const FVector& Vel, const FVector& Accel, float Turb, float Turn, int32 Shape, float Scale);
	void Quiet(int32 Slot);
	float StepT = 0.f;

	// ---- sound
	TWeakObjectPtr<UAudioComponent> WindLoop[2];
	TWeakObjectPtr<UAudioComponent> RustleLoop[2];
	int32 LoopI = 0, RustleI = 0;
	float LoopT = 0.f, RustleT = 0.f, GustSoundT = 0.f, CreakT = 6.f, LitterT = 0.f;
	float PrevCamStrength = 0.3f;
	FVector RustleAt = FVector::ZeroVector;
	float RustleVol = 0.f;
	TArray<FVector> GroundSpots;
	void Sounds(float Dt, const FVector& Cam);
};
