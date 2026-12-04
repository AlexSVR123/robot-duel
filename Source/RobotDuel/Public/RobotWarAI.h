// AI pilot for the Salvage war (port of the prototype's WarAI and MercAI). Re-thinks twice a second:
//   commander: farm the centre, fight when an enemy is close, shop when it can afford the next item on its plan,
//              go home to repair when losing a fight, grab supply drops and fitting salvage, go to base to hire.
//   hired robot (bMerc): follow the squad orders, go home to repair when badly hurt, otherwise hold the centre.
// The moving, aiming and shooting is the normal ARobotAIController; this only sets its Goal / target / flee.
#pragma once

#include "CoreMinimal.h"
#include "RobotAIController.h"
#include "RobotWarAI.generated.h"

class ARobotWar;

UENUM()
enum class EWarAIMode : uint8 { Farm, Fight, Shop, Base, Retreat, Loot, Drop, Squad };

UCLASS()
class ROBOTDUEL_API ARobotWarAI : public ARobotAIController
{
	GENERATED_BODY()
public:
	virtual void Tick(float DeltaSeconds) override;

	int32 Team = 0;
	bool bMerc = false;
	FString Level = TEXT("normal");
	EWarAIMode Mode = EWarAIMode::Farm;
	bool bRetreat = false;
	/** True when the camera of this robot is not driven by a player (turn the follow camera with the torso). */
	bool bDriveCamera = true;

	/** Point the AI at a (new) robot to fight. */
	void Aim(ARobotPawn* T);
	const TOptional<FVector2D>& ObjectiveDestination() const { return Dest; }

private:
	void Think(ARobotWar* W);
	void ThinkMerc(ARobotWar* W);
	float ThinkT = 0.f, DestT = 0.f, HoldT = 0.f;
	/** Seconds between two decisions: GoalThinkOf(L), so the countdowns below run in game time at every level. */
	float ThinkDt = 0.5f;
	/** Sector Control: standing on its beacon and fighting for it inside the ring. */
	bool bHolding = false;
	/** Sector Control: war time when this pilot last chose a different beacon. It keeps to one while on the way there. */
	float ZoneSince = -1.e9f;
	TOptional<FVector2D> Dest, Hold;
};
