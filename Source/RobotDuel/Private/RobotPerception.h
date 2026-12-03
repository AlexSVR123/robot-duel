#pragma once
#include "CoreMinimal.h"
class ARobotPawn;
namespace RobotPerception
{
	bool VisiblePoint(const ARobotPawn* Observer,const ARobotPawn* Target,const FVector& Origin,const FVector& Point);
	bool VisibleTarget(const ARobotPawn* Observer,const ARobotPawn* Target,FVector* SeenPoint=nullptr);
	// What a pilot notices (RobotVision.cpp, rd.AI.Vision). Line of sight is still what decides whether a shot can be made.
	/** The view cone and the other notice rules apply to this observer's side. */
	bool UsesCone(const ARobotPawn* Observer);
	/** Point lies inside the observer's view cone round its torso. */
	bool InView(const ARobotPawn* Observer,const FVector& Point);
	/** Given a clear line of sight to SeenPoint: is the target in the view cone, very close, or firing nearby. */
	bool NoticeRule(const ARobotPawn* Observer,const ARobotPawn* Target,const FVector& SeenPoint);
	/** Line of sight and NoticeRule together. */
	bool Noticed(const ARobotPawn* Observer,const ARobotPawn* Target,FVector* SeenPoint=nullptr);
	/** The target shows on the minimap a person has (war maps only): within 75 m, on a beacon or at a shop. */
	bool OnRadar(const ARobotPawn* Observer,const ARobotPawn* Target);
	/** How loud the target is where the observer stands, through walls: 0 not heard .. 1 close. Footsteps and motors
	 *  carry 22 to 40 m by the robot's mass (as the step sound does), gunfire about 100 m. */
	float Heard(const ARobotPawn* Observer,const ARobotPawn* Target);
	/** A round from Shooter hit Victim or passed close by: Victim now knows where it came from. */
	void NoteIncoming(ARobotPawn* Victim,ARobotPawn* Shooter,bool bTraced=false);
	/** A slow round (rocket, shell, plasma bolt) at Pos (cm), flying at Vel (m/s): every enemy robot of Shooter that it
	 *  is heading for and that can see it gets the shooter's position, traced back along the trail. Once per robot. */
	void NoteIncomingRound(ARobotPawn* Shooter,const FVector& Pos,const FVector& Vel,TArray<TWeakObjectPtr<ARobotPawn>>& Warned);
	/** Every enemy robot (of Shooter) within a few metres of the segment A-B: a round passed close by it. */
	void NoteNearMiss(ARobotPawn* Shooter,const FVector& A,const FVector& B);
	/** Victim was hit or nearly hit by Shooter in the last few seconds. */
	bool UnderFireFrom(const ARobotPawn* Victim,const ARobotPawn* Shooter);
}
