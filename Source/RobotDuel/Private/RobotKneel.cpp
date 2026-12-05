#include "RobotKneel.h"

void FRobotKneel::Step(float Dt, bool bWant, bool bCan, float SpeedMs, float DownS, float UpS)
{
	// once on the way down the legs hold the hull, so it is not moving; from standing it must have stopped first
	bGoingDown = bWant && bCan && (T > 0.f || SpeedMs <= StopMs);
	if (bGoingDown) T = DownS > 0.f ? FMath::Min(1.f, T + FMath::Max(0.f, Dt) / DownS) : 1.f;
	else T = UpS > 0.f ? FMath::Max(0.f, T - FMath::Max(0.f, Dt) / UpS) : 0.f;
}

bool FRobotKneelRule::Want(const FRobotKneelFacts& F) const
{
	if (!F.bCan || !F.bHold || F.DistM < 0.f) return false;
	if (!F.bDown) return F.bSees && F.bHullDown && F.DistM >= MinM && F.DistM <= F.ReachM;
	if (F.DistM < RiseM || F.UnseenS > LostS || F.DistM > F.ReachM * BeyondReach) return false;
	return F.bHullDown || F.DownS < SettleS;
}
