// Recording the facts behind the results screen's loss-cause line (RobotLossCause.h).
#include "RobotLossCause.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotWeaponHeatBudget.h"

float FRobotLossCause::Now(const UObject* WorldContext)
{
	const ARobotDuelGameMode* G = ARobotDuelGameMode::View(WorldContext);
	return G ? G->MatchTime : 0.f;
}

void FRobotLossCause::NoteOut(ARobotPawn& Robot, bool bPilot)
{
	FRobotMatchFacts& F = Robot.Facts;
	if (F.OutAt >= 0.f) return; // a wreck whose pilot was already out: the first way out is the one that counts
	F.OutAt = Now(&Robot);
	F.bPilotOut = bPilot;
	// A gun is locked by heat when it may not fire for heat alone: its own heat leaves no room for the next shot, it
	// is latched, or the core it draws on is full or latched. The same gate the trigger goes through (UpdateWeapons).
	int32 Guns = 0, Locked = 0;
	for (const FRobotWeapon& W : Robot.Weapons)
	{
		if (!Robot.GunIntact(W)) continue;
		++Guns;
		if (W.bThermalLocked || W.bHeatLatched || !W.HasShotHeatRoom() || !RobotWeaponHeatBudget::CoreRoom(Robot, W)) ++Locked;
	}
	F.GunsAtEnd = Guns;
	F.bGunsLockedAtEnd = Guns > 0 && Locked == Guns;
}
