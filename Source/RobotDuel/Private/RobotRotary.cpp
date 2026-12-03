#include "RobotRotary.h"
#include "RobotWeaponArchitecture.h"

FRobotRotarySpec RobotRotary::Spec(const FWeaponDef& Def, const FString& Id)
{
	FRobotRotarySpec S;
	const auto Layout = RobotWeaponArchitecture::ForWeapon(TCHAR_TO_UTF8(*Def.Kind), TCHAR_TO_UTF8(*Id));
	S.Barrels = Layout.RotaryBarrels(); S.Clusters = FMath::Max(1, Layout.Clusters);
	if (!S.IsRotary()) return S;
	if (Id == TEXT("basicMg")) { S.SpinUpSeconds = 0.28f; S.CoastSeconds = 0.65f; }
	else if (Id == TEXT("hellfire") || Id == TEXT("shredder")) { S.SpinUpSeconds = 0.55f; S.CoastSeconds = 1.1f; }
	else if (Id == TEXT("reaper")) { S.SpinUpSeconds = 0.65f; S.CoastSeconds = 1.35f; }
	if (S.IsRotary()) S.FullSpeedDegrees = FMath::Max(0.f, Def.FireRate) * 360.f / S.Barrels;
	return S;
}

int32 RobotRotary::FiringBarrelIndex(float PhaseDegrees, int32 Count)
{
	if (Count <= 0 || !FMath::IsFinite(PhaseDegrees)) return INDEX_NONE;
	const float Angle = FRotator::ClampAxis(90.f - PhaseDegrees);
	return FMath::RoundToInt(Angle * Count / 360.f) % Count;
}

int32 RobotRotary::ShotBarrelIndex(const FRobotRotarySpec& Spec, float PhaseDegrees, uint32 ShotSequence)
{
	if (Spec.Barrels <= 0) return INDEX_NONE;
	const int32 Clusters = FMath::Max(1, Spec.Clusters);
	const int32 PerCluster = Spec.Barrels / Clusters;
	const int32 Bore = FiringBarrelIndex(PhaseDegrees, PerCluster);
	return Bore == INDEX_NONE ? INDEX_NONE : BarrelIndex(ShotSequence, Clusters) * PerCluster + Bore;
}

void FRobotRotaryState::Tick(float Dt, bool bWantsDrive, const FRobotRotarySpec& Spec)
{
	if (!Spec.IsRotary()) { Reset(); return; }
	// A paused simulation does not change speed, phase or trigger state. Integrating the
	// saturated linear ramp analytically keeps both inertia and angle independent of FPS.
	if (!FMath::IsFinite(Dt) || Dt <= 0.f) return;
	bDrive = bWantsDrive;
	const float Start = FMath::Clamp(Speed01, 0.f, 1.f);
	const float Target = bDrive ? 1.f : 0.f;
	const float Duration = FMath::Max(0.001f, bDrive ? Spec.SpinUpSeconds : Spec.CoastSeconds);
	const float RampTime = FMath::Min(Dt, FMath::Abs(Target - Start) * Duration);
	Speed01 = FMath::Clamp(Start + (bDrive ? 1.f : -1.f) * RampTime / Duration, 0.f, 1.f);
	const float Turns = (Start + Speed01) * 0.5f * RampTime + Speed01 * (Dt - RampTime);
	PhaseDegrees = FMath::Fmod(PhaseDegrees + Turns * Spec.FullSpeedDegrees, 360.f);
}
