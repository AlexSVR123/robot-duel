// The crit mode switch and the weak zone of a hit part (RobotCritZones.h).
#include "RobotCritZones.h"
#include "RobotDuelData.h"
#include "RobotPawn.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<int32> CVarCritMode(TEXT("rd.CritMode"), -1,
		TEXT("Robot Duel: what sets off a crit. -1 = rules.critMode from the data (default \"random\"), 0 = random (a hit on the core below critBelowCore rolls critChance), 1 = zone (a hit that reaches a named weak zone below critBelowCore, every time, once per effect and robot). Online the host's setting decides."), ECVF_Default);
}

ERobotCritMode FRobotCritZones::Mode(const UObject* WorldContext)
{
	return Resolve(CVarCritMode.GetValueOnGameThread(), URobotDuelDataSubsystem::D(WorldContext).Rules.CritMode);
}

ERobotCritZone FRobotCritZones::ZoneOfPart(const ARobotPawn& Target, FName Key, const FVector& ShotDir)
{
	const FRobotPart* Part = Target.Part(Key);
	if (!Part) return ERobotCritZone::None;
	switch (Part->Kind)
	{
	case ERobotPartKind::Torso: return IsBehind(ShotDir, Target.TorsoYaw) ? ERobotCritZone::RearHull : ERobotCritZone::None;
	case ERobotPartKind::Leg: return ERobotCritZone::Leg;
	case ERobotPartKind::Cockpit: return ERobotCritZone::Cockpit;
	case ERobotPartKind::Weapon:
		for (const FRobotWeapon& W : Target.Weapons)
			if (W.PartKey == Key) return W.Fit.Def.IsEnergy() ? ERobotCritZone::None : ERobotCritZone::Ammo;
		return ERobotCritZone::None;
	case ERobotPartKind::Arm:
	{
		// the arm carries the feed of the gun on it, while that gun is still there
		const FString Slot = Key.ToString();
		for (const FRobotWeapon& W : Target.Weapons)
		{
			if (W.Fit.Slot != Slot || W.Fit.Def.IsEnergy()) continue;
			const FRobotPart* Gun = Target.Part(W.PartKey);
			if (Gun && !Gun->bDestroyed && !Gun->bDetached) return ERobotCritZone::Ammo;
		}
		return ERobotCritZone::None;
	}
	default: return ERobotCritZone::None;
	}
}
