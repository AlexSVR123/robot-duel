// Team brain: what the AI pilots of one side know and decide together. One per team, thought through twice a
// second by whichever pilot ticks first. It works the same in a duel, 3 vs 3, 5 vs 5 and the Salvage war, on any map:
//   - shared sightings: an enemy one pilot sees is known to the whole team (never a position nobody has seen)
//   - a focus-fire target, a team plan (advance, focus, pincer, hold the line, skirmish, regroup) that is
//     re-chosen when it is not working, and a role and an order for every pilot (line, flank, guard a hurt
//     ally, fall back behind the line, regroup, search)
// The pilots themselves (ARobotAIController) still do all moving, aiming and shooting; the brain only hands out
// a target to prefer and, when a pilot is not in a fight of its own, a point to walk to.
#pragma once

#include "CoreMinimal.h"

class ARobotPawn;
class UWorld;

enum class ERobotTeamPlan : uint8 { Advance, Focus, Pincer, HoldLine, Skirmish, Regroup, Count };
enum class ERobotTeamRole : uint8 { Line, Flank, Guard, Fallback, Regroup, Search };

struct FRobotTeamOrder
{
	TWeakObjectPtr<const ARobotPawn> Member;
	ERobotTeamRole Role = ERobotTeamRole::Line;
	/** The enemy the team shoots together (a guard: the enemy threatening its ward). */
	TWeakObjectPtr<ARobotPawn> Focus;
	/** Guard only: the hurt ally being covered. */
	TWeakObjectPtr<ARobotPawn> Ward;
	/** Unreal cm. Followed while the pilot has no enemy in sight; bHardMove: followed even with one in sight. */
	TOptional<FVector2D> Move;
	bool bHardMove = false;
	/** Multiplies the pilot's preferred fighting range. */
	float RangeScale = 1.f;
	/** Spread round the shared target, away from the nearest teammate on the circle, so it cannot show its thick front plates to everybody. */
	bool bSpread = false;
};

struct FRobotTeamSighting
{
	TWeakObjectPtr<ARobotPawn> Robot;
	FVector Point = FVector::ZeroVector;
	FVector Vel = FVector::ZeroVector;
	double At = -1.e9;
	/** How many team members see it right now, and which (bit = index into the brain's member list). */
	int32 SeenBy = 0;
	uint32 Mask = 0;
};

struct ROBOTDUEL_API FRobotTeamBrain
{
	/** The brain of this robot's team, thought through if it is due. Null outside teams 0 and 1. */
	static FRobotTeamBrain* For(const ARobotPawn* Member);
	/** The same brain without thinking (safe while an order pointer is held). */
	static FRobotTeamBrain* Peek(const UObject* WorldContext, int32 Team);
	static void Reset();
	static const TCHAR* PlanName(ERobotTeamPlan Plan);
	static const TCHAR* RoleName(ERobotTeamRole Role);

	const FRobotTeamOrder* Order(const ARobotPawn* Member) const;
	/** Where the team last saw this enemy, if that was at most MaxAge seconds ago. */
	bool Known(const ARobotPawn* Enemy, FVector& OutPoint, float MaxAge = 6.f) const;
	void Think(UWorld* World);

	int32 Team = 0;
	ERobotTeamPlan Plan = ERobotTeamPlan::Advance;
	TWeakObjectPtr<ARobotPawn> Focus;
	/** The next best target: a big side splits its fire between the two (at most three pilots on the first). */
	TWeakObjectPtr<ARobotPawn> Focus2;
	TArray<FRobotTeamSighting> Sightings;
	TArray<FRobotTeamOrder> Orders;
	FVector2D Centre = FVector2D::ZeroVector, FoeCentre = FVector2D::ZeroVector;
	bool bFoeKnown = false;
	float Ours = 0.f, Theirs = 0.f;
	/** World seconds: the first think of this match, the first enemy seen, the last think and when the plan began. */
	double MatchStart = -1., FirstContactAt = -1., LastThink = -1.e9, PlanSince = 0.;
	int32 PlanChanges = 0;

private:
	const FRobotTeamSighting* Find(const ARobotPawn* Enemy) const;
	FVector2D SearchPoint(UWorld* World, double Now);
	void SetPlan(ERobotTeamPlan NewPlan, double Now, float Ratio);

	TWeakObjectPtr<UWorld> World;
	float Penalty[int32(ERobotTeamPlan::Count)] = {};
	int32 Doctrine = 1, SearchIdx = 0, LastCount = 0;
	float PlanRatio = 1.f, DamageSeen = 0.f;
	double DamageAt = 0., LostAt = -1.e9, FreshAt = -1.e9;
	struct FFlanker { TWeakObjectPtr<const ARobotPawn> Robot; float Side = 1.f; double Since = 0.; };
	TArray<FFlanker> Flankers;
	TArray<TWeakObjectPtr<const ARobotPawn>> OnSecond;
};
