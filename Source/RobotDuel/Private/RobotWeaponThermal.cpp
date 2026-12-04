#include "RobotPawn.h"

FRobotThermalProfile FRobotWeapon::ThermalProfile() const
{
	const FWeaponDef& D = Fit.Def;
	const bool Energy = D.IsEnergy();
	const float LoadRate = FMath::Max(1.f, D.Heat * D.FireRate);
	FRobotThermalProfile P;
	P.Capacity = D.LocalHeatCapacity > 0.f ? D.LocalHeatCapacity : FMath::Max(Energy ? 24.f : 35.f, LoadRate * (Energy ? 2.5f : 6.f));
	P.Cooling = D.LocalCoolingRate > 0.f ? D.LocalCoolingRate : FMath::Max(Energy ? 2.f : 5.f, LoadRate * (Energy ? 0.28f : 0.65f));
	P.PulseHeat = FMath::Max(0.f, D.Heat) * FMath::Clamp(Fit.Mult, 0.7f, 2.f) / FMath::Max(1, D.Salvo);
	P.Capacity=FMath::Max(P.Capacity,P.PulseHeat); // every fitted gun can fire at least one cold pulse
	P.Recovery = D.ShotRecovery >= 0.f ? D.ShotRecovery : Energy ? FMath::Clamp(0.2f + D.Heat * 0.012f, 0.25f, 0.65f) : 0.02f;
	return P;
}

float FRobotWeapon::HeatFraction() const { return FMath::Clamp(LocalHeat / ThermalProfile().Capacity, 0.f, 1.f); }

bool FRobotWeapon::HasShotHeatRoom(float Tolerance) const
{
	const auto P=ThermalProfile();const float Tol=FMath::Max(0.f,Tolerance);
	return LocalHeat+P.PulseHeat<=P.Capacity+Tol && (!bHeatLatched || HeatResume<=0.f || LocalHeat<=LatchHeat()+Tol);
}

float FRobotWeapon::LatchHeat() const
{
	const auto P=ThermalProfile();
	return FMath::Clamp(FMath::Min(FMath::Max(0.f,HeatResume)*P.Capacity,P.Capacity-P.PulseHeat),0.f,P.Capacity);
}

bool FRobotWeapon::LatchBites() const
{
	const auto P=ThermalProfile();
	return HeatResume>0.f && LatchHeat()<P.Capacity-P.PulseHeat-KINDA_SMALL_NUMBER;
}

float FRobotWeapon::HeatWaitSeconds() const
{
	const auto P=ThermalProfile();
	const float Unlock=bHeatLatched && HeatResume>0.f?LatchHeat():P.Capacity-P.PulseHeat;
	return FMath::Max(0.f,LocalHeat-Unlock)/FMath::Max(.001f,P.Cooling);
}

void FRobotWeapon::CoolWeapon(float Dt, float CoolingScale)
{
	if (Dt <= 0.f) return;
	const FRobotThermalProfile P = ThermalProfile();
	RecoveryLeft = FMath::Max(0.f, RecoveryLeft - Dt);
	LocalHeat = FMath::Max(0.f, LocalHeat - P.Cooling * FMath::Max(0.f, CoolingScale) * Dt);
	if (bHeatLatched && (HeatResume <= 0.f || LocalHeat <= LatchHeat() + KINDA_SMALL_NUMBER)) bHeatLatched = false;
	bThermalLocked=!HasShotHeatRoom();
}

void FRobotWeapon::AddShotHeat()
{
	const FRobotThermalProfile P = ThermalProfile();
	LocalHeat = FMath::Min(P.Capacity, LocalHeat + P.PulseHeat);
	RecoveryLeft = FMath::Max(RecoveryLeft, P.Recovery);
	// The shot that leaves no room for another pulse overheats the gun: it stays locked until it has cooled to
	// HeatResume of its capacity (rules.overheatResume), so riding the limit costs a real pause.
	if (HeatResume > 0.f && LocalHeat + P.PulseHeat > P.Capacity + KINDA_SMALL_NUMBER) bHeatLatched = true;
	bThermalLocked=!HasShotHeatRoom();
}
