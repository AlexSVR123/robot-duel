// AI pilot. Port of the prototype's AIController: picks a target zone, aims with error and lead,
// re-thinks its tactic twice a second (heal / kite / flank / rush / hold), keeps line of sight,
// steers round cover, gets unstuck, manages heat and uses its frame's superpower.
#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "RobotDuelTypes.h"
#include "RobotDisarmPlan.h"
#include "RobotAIController.generated.h"

class ARobotPawn;
struct FRobotWeapon;

struct FRobotDetour
{
	FVector2D P = FVector2D::ZeroVector;
	float Until = 0.f;
};

/** What a script wants of its pilot this frame (the tactical stand, RobotTacticalLab.cpp). Unset fields leave the
 *  pilot's own choice; the pilot's level (aim error, reaction, what it notices) still flies the robot. */
struct FRobotPilotOrder
{
	/** Walk here (Unreal cm) and stop within Arrive cm, instead of holding a range round the target. The pilot still
	 *  faces and fights a target in sight. */
	TOptional<FVector2D> MoveTo;
	float Arrive = 120.f;
	/** Where to look (Unreal cm) while the target has never been seen; afterwards the pilot's own memory decides. */
	TOptional<FVector2D> LookAt;
	/** The target's part to aim at (torso, armL, w_shoulderR ...); None: the pilot's own pick. */
	FName Zone = NAME_None;
	bool bHoldFire = false;
	/** Fire past this level's heat limit (ai.*.heatLimit). The guns' own heat and the core still stop a shot. */
	bool bIgnoreHeatLimit = false;
};

/** Steers one pilot. Without a script a pilot behaves exactly as it always has. */
class IRobotPilotScript
{
public:
	virtual ~IRobotPilotScript() = default;
	/** Every frame, after the pilot has looked for its target. bSeesTarget: it has the target in sight now. */
	virtual void Order(const class ARobotAIController& Pilot, bool bSeesTarget, float Dt, FRobotPilotOrder& Out) = 0;
};

UCLASS()
class ROBOTDUEL_API ARobotAIController : public AAIController
{
	GENERATED_BODY()
public:
	ARobotAIController();
	/** Level: easy, normal, hard (keys into DATA.ai). */
	void Setup(ARobotPawn* InTarget, const FString& Level);
	virtual void Tick(float DeltaSeconds) override;
	/** Team combat: choose a living enemy, retaining useful targets to avoid thrashing. */
	void RefreshTeamTarget();

	ARobotPawn* Robot() const;
	/** A current, weapon-specific aim point including interception and drop. CheckFire also checks the
	 *  gun's servo alignment, its actual muzzle path, range and explosive clearance. */
	bool GetWeaponAim(const FRobotWeapon& Weapon, FVector& OutAim, FName& OutZone, bool bCheckFire = true) const;
	/** Constant-speed low-arc intercept. Positions are cm, target velocity m/s; hitscan has no lead. */
	static bool SolveIntercept(const FVector& Origin, const FVector& TargetPoint, const FVector& TargetVelocity,
		const FWeaponDef& Weapon, float Lead, FVector& OutAim, float& OutTime);
	TWeakObjectPtr<ARobotPawn> Target;
	/** Tactical firing target; the robot target remains the movement/squad objective. */
	TWeakObjectPtr<class ARobotDrone> DroneTarget;
	FAIDef L;
	void ObserveTarget();
	bool HasCurrentVisual() const;
	bool CanSuppressTarget() const;
	FVector RememberedAim() const;
#if !UE_BUILD_SHIPPING
	friend struct FRobotPerceptionReview;
#endif

	/** Set by the tactical stand for one episode; null otherwise. */
	TSharedPtr<IRobotPilotScript> Script;

	// Salvage war hooks (set by the war mode): travel to a point instead of fighting, run when fleeing, stay in a group attack.
	TOptional<FVector2D> Goal;
	bool bFlee = false;
	float InWave = 0.f;
	FString Tactic = TEXT("hold");
	/** Hold ground: fight inside this circle (centre and radius in Unreal cm) instead of following the enemy out of it.
	 *  The war AI sets it while it contests a beacon. */
	TOptional<FVector2D> Leash;
	float LeashR = 0.f;
	/** Where this pilot believes its target is: seen now, its own memory, or a teammate's report (RobotTeamBrain.h).
	 *  bKnown is false when nobody on the team has seen it lately; the point is then only a heading. */
	FVector KnownTargetPoint(bool& bKnown) const;
	/** The share of this gun's rounds expected to hit Target at DistM metres: its spread, this pilot's aim error,
	 *  the lead it misses on a moving target and the target's size. 0..1, an estimate for deciding, not a roll. */
	float HitChance(const FRobotWeapon& Weapon, const ARobotPawn* Target, float DistM) const;
	/** Long shots (rd.AI.LongShots) apply to this pilot's side. */
	bool LongShots() const;
	/** What this pilot does since it lost its main gun (RobotDisarmPlan.h); None while the main gun works or with
	 *  rd.AI.DisarmPlan 0. Chosen with the tactic, twice a second; the tactic is then "cover", "guard" or "close". */
	ERobotDisarmPlan DisarmPlan = ERobotDisarmPlan::None;
	/** The facts the plan is chosen from. EnemyDistM: to the enemy as this pilot knows it. */
	FRobotDisarmFacts DisarmFacts(float EnemyDistM) const;

protected:
	FName PickZone() const;
	FString Decide();
	TOptional<FVector2D> CoverFrom(const FVector2D& Tp) const;
	void MakeDetour(const FVector2D& P);
	FVector TargetPoint(FName Key) const;
	bool ClearShot(const FRobotWeapon& Weapon, const FVector& Aim, float FlightTime, const AActor* Expected=nullptr) const;
	bool WeaponReady(const FRobotWeapon& Weapon,const FVector& Aim,float FlightTime,const AActor* Expected) const;
	bool DroneAim(const FRobotWeapon& Weapon,const class ARobotDrone* Drone,FVector& Aim,float& FlightTime) const;
	void RefreshDroneTarget();
	float DroneRetargetT=0.f,DroneSeen=0.f;

	FVector AimPt = FVector::ZeroVector;
	FVector Err = FVector::ZeroVector, ErrWant = FVector::ZeroVector; // m
	float ErrT = 0.f;
	float OrbitDir = 1.f, OrbitT = 3.f;
	FName Zone = TEXT("torso");
	float ZoneT = 0.f, Seen = 0.f, Stuck = 0.f, Unstick = 0.f, Hid = 0.f;
	float RangeM = 25.f;
	float TacT = 0.f, HealCd = 0.f, HealT = 0.f;
	float RetargetT = 0.f;
	/** World seconds when the target last changed: a pilot under a team brain stays on a target it can see for a few seconds. */
	double TargetSince = -1.e9;
	bool bMemoryFire=false;
	TWeakObjectPtr<ARobotPawn> MemoryTarget;
	/** rd.AI.Vision: the target this pilot noticed and is tracking, and when it last had it in sight. */
	TWeakObjectPtr<const ARobotPawn> TrackedTarget;
	double TrackedAt = -1.e9;
	/** rd.AI.Vision: an enemy heard but not seen (steps, motor, gunfire). Only a rough place to look at for a moment:
	 *  never a target, never fired at, not passed to the team. */
	TWeakObjectPtr<const ARobotPawn> HeardWho;
	FVector HeardPoint = FVector::ZeroVector;
	double HeardUntil = -1.e9;
	float HearT = 0.f;
	FVector LastSeenPoint=FVector::ZeroVector,LastSeenVelocity=FVector::ZeroVector;
	double LastSeenAt=-1.e9;
	float SlideSide = 0.f, SlideT = -9.f, ProgT = 0.f, ProgD = -1.f, LastThr = 1.f;
	TOptional<FRobotDetour> Detour;
};
