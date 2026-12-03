#include "RobotAIController.h"
#include "RobotPerception.h"
#include "RobotPawn.h"
#include "RobotSuperActors.h"
#include "Engine/World.h"

namespace
{
	/** A noticed target stays tracked through a gap in the line of sight this short (a post, a passing robot). */
	constexpr double TrackGap = 0.6;
}

bool ARobotAIController::HasCurrentVisual() const
{
	const ARobotPawn* R = Robot(); const ARobotPawn* T = Target.Get();
	FVector Point;
	if (!RobotPerception::VisibleTarget(R, T, &Point)) return false;
	if (!RobotPerception::UsesCone(R)) return true;
	// Seen, and either already being tracked or noticed now (in the view cone, close, or firing nearby).
	// An enemy behind the pilot that nobody pointed out does not count, whatever the line of sight.
	return (TrackedTarget.Get() == T && GetWorld()->GetTimeSeconds() - TrackedAt < TrackGap) || RobotPerception::NoticeRule(R, T, Point);
}

void ARobotAIController::ObserveTarget()
{
	FVector Point; const auto* R = Robot(); auto* T = Target.Get();
	if (MemoryTarget.IsValid() && MemoryTarget.Get() != T) { MemoryTarget.Reset(); LastSeenAt = -1.e9; }
	if (R && T && RobotPerception::VisibleTarget(R, T, &Point))
	{
		const double Now = GetWorld()->GetTimeSeconds();
		const bool bTracked = !RobotPerception::UsesCone(R) || (TrackedTarget.Get() == T && Now - TrackedAt < TrackGap) || RobotPerception::NoticeRule(R, T, Point);
		if (bTracked)
		{
			TrackedTarget = T; TrackedAt = Now;
			MemoryTarget = T; LastSeenPoint = Point; LastSeenVelocity = T->Vel; LastSeenAt = Now;
			return;
		}
	}
	if(R && T && T->SpotT>0.f && !T->IsOut())
	{
		// a teammate's Spotter shows where it is, through cover, while the reveal lasts
		MemoryTarget=T;LastSeenPoint=T->TorsoPos();LastSeenVelocity=T->Vel;LastSeenAt=GetWorld()->GetTimeSeconds();
	}
	else if(const ARobotDecoy* Decoy=R && T?ARobotDecoy::Fooling(R,T):nullptr;Decoy && Decoy->SeenBy(R))
	{
		// fooled: what it "sees" is the copy, and that is where it remembers the robot
		MemoryTarget=T;LastSeenPoint=Decoy->Centre();LastSeenVelocity=Decoy->Velocity();LastSeenAt=GetWorld()->GetTimeSeconds();
	}
}

bool ARobotAIController::CanSuppressTarget() const
{
	const auto* R=Robot();const auto* T=Target.Get();
	if(!bMemoryFire || !R || !T || T->IsOut() || MemoryTarget.Get()!=T || HasCurrentVisual())return false;
	const double Age=GetWorld()->GetTimeSeconds()-LastSeenAt;
	return Age>=0 && Age<2.5;
}

FVector ARobotAIController::RememberedAim() const
{
	if(MemoryTarget.Get()!=Target.Get())return Robot()?Robot()->TorsoPos():FVector::ZeroVector;
	const float Age=FMath::Max(0.f,float(GetWorld()->GetTimeSeconds()-LastSeenAt));
	const float Radius=(.75f+Age*.8f)*100.f;
	const float Seed=Robot()?float(Robot()->GetUniqueID()%31):0;
	// The last observed velocity predicts at most 0.35 s. Hidden changes in the
	// opponent's position, movement, aim and part health never update this point.
	return LastSeenPoint+LastSeenVelocity*FMath::Min(.35f,Age)*100.f
		+FVector(FMath::Sin(Age*1.7f+Seed),FMath::Cos(Age*1.3f+Seed),FMath::Sin(Age*.8f+Seed)*.12f)*Radius;
}
