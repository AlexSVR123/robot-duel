// AI pilot. Port of the prototype's AIController: picks a target zone, aims with error and lead,
// re-thinks its tactic twice a second (heal / kite / flank / rush / hold), keeps line of sight,
// steers round cover, gets unstuck, manages heat and uses its frame's superpower.
#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "RobotDuelTypes.h"
#include "RobotAIController.generated.h"

class ARobotPawn;
struct FRobotWeapon;

struct FRobotDetour
{
	FVector2D P = FVector2D::ZeroVector;
	float Until = 0.f;
};

/** Fighting tricks a pilot may or may not use, by its level (FAIDef has a chance for each; RobotAITactics.cpp). */
enum class ERobotTrick : uint8
{
	Cover,      // fighting several enemies: stand where only one of them has a line of fire
	Lanes,      // stay out of a teammate's line of fire, and step clear when a teammate blocks one's own
	Dodge,      // under fire: move across the line of fire and change direction
	FlameCare,  // stay out of an enemy flamethrower's reach unless one's own is stronger
	KeepRange,  // hold the distance at which one's guns do best against the enemy's
	Threat,     // weigh enemies by what their working guns can do; a disarmed robot comes last
	Disarm,     // shoot the enemy's most dangerous gun off
	Discipline, // no firing beyond a gun's range at a target the rounds will miss (rd.AI.LongShots)
	Count
};

UCLASS()
class ROBOTDUEL_API ARobotAIController : public AAIController
{
	GENERATED_BODY()
public:
	ARobotAIController();
	/** Level: easy, normal, hard, expert (keys into DATA.ai). */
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

	// ---- fighting tricks by level (RobotAITactics.cpp) ----
	/** The tricks are live: a match is being fought and rd.AI.Tricks covers this pilot's side. */
	bool TricksLive() const;
	/** Does this pilot use the trick now? Decided against its level's chance for a few seconds at a time: a rookie does
	 *  the clever thing now and then, the top level always. False whenever the tricks are not live. */
	bool Uses(ERobotTrick Trick) const;
	float TrickChance(ERobotTrick Trick) const;
	/** Damage per second of a robot's working guns, all firing (no range, no accuracy). 0: it is disarmed. */
	static float Firepower(const ARobotPawn* Robot);
	/** The share of Gun's rounds expected to hit Target from DistM, for a pilot with this aim error (m at 30 m) and lead. */
	static float ShotChance(const FRobotWeapon& Gun, const ARobotPawn* Shooter, const ARobotPawn* Target, float DistM, float AimError, float Lead);
	/** What From's working guns can be expected to do to At from DistM, damage per second, for a pilot with this aim. */
	static float Output(const ARobotPawn* From, const ARobotPawn* At, float DistM, float AimError, float Lead);
	/** The enemy's most dangerous working gun worth shooting off from here: its part, or the arm that carries it. None: aim as usual. */
	FName DisarmZone() const;
	/** Read by the bot-match tool: enemies with a line of fire on this pilot at its last look, and whether a teammate stood in its own. */
	int32 ShootersNow = 0;
	bool bLaneBlocked = false, bDodging = false;

protected:
	/** Twice a second: who can shoot at this robot, the best distance to fight from, a place in cover, a step out of a
	 *  teammate's line of fire. Tick only reads the results. */
	void ThinkTactics(const ARobotPawn* T, bool bVisible, bool bTravelling);
	/** Blended into the movement Tick has worked out. */
	void ApplyTactics(FVector2D& Mv, const FVector2D& To, bool bTravelling, bool bRouted, float Dt);
	mutable bool TrickOn[int32(ERobotTrick::Count)] = {};
	mutable double TrickUntil[int32(ERobotTrick::Count)] = {};
	float TacticsT = 0.f;
	/** KeepRange: the distance (m) at which this robot's guns do best against its target's; 0 = not worked out. */
	float BestRangeM = 0.f;
	/** FlameCare: stay at least this far (m) from the target; 0 = nothing to respect. */
	float FlameFloorM = 0.f;
	/** FlameCare: away from flamethrowers other than the target's. */
	FVector2D FlamePush = FVector2D::ZeroVector;
	/** Cover: a place nearby where only the target has a line of fire (or where this pilot's own line is clear). */
	TOptional<FVector2D> Post;
	bool bPostShuffle = false;
	/** Lanes: the way out of a teammate's line of fire, or the way that clears this pilot's own (0 = none); and holding
	 *  back behind a teammate in a passage too narrow to step aside in. */
	FVector2D LaneStep = FVector2D::ZeroVector;
	TWeakObjectPtr<const ARobotPawn> HoldBehind;
	float LaneBlockedT = 0.f;
	/** Dodge: when to change direction next, the side being taken, and the last warning acted on. */
	float JinkT = 0.f, JinkDir = 1.f;
	double JinkedAt = -1.e9;
	bool bJinkRoom[2] = { true, true };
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
