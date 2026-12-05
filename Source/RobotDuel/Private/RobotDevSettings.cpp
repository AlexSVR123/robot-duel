#include "RobotDevSettings.h"
#include "RobotMovementPace.h"
#include "RobotDuelData.h"
#include "Engine/World.h"

namespace { bool HitRow(int32 Row) { return Row >= 0 && Row < int32(ERobotHitTune::Count); } }
FString FRobotDevSettings::Label(int32 Row)
{
	return Row == MovementRow() ? TEXT("Robot movement speed") : HitRow(Row) ? FRobotHitTuning::Label(ERobotHitTune(Row)) : FString();
}
FString FRobotDevSettings::Value(const UWorld* World, int32 Row)
{
	return Row == MovementRow() ? FString::Printf(TEXT("%.0f%%"), FRobotMovementPace::ForWorld(World))
		: HitRow(Row) ? FRobotHitTuning::Value(ERobotHitTune(Row)) : FString();
}
FString FRobotDevSettings::Hint(const UWorld* World, int32 Row)
{
	if (Row == MovementRow()) return FRobotMovementPace::CanEdit(World)
		? TEXT("Percent of original robot movement. 85% is 15% slower; 100% restores original pace. Includes acceleration, dash, pounce and infantry. Weapons and time stay unchanged. The host controls online pace.")
		: TEXT("Movement speed is controlled by the host. Your local developer preference cannot change this online match.");
	return HitRow(Row) ? FRobotHitTuning::Hint(ERobotHitTune(Row)) : FString();
}
FString FRobotDevSettings::ConsoleName(int32 Row)
{
	return Row == MovementRow() ? TEXT("rd.MovementPercent") : HitRow(Row) ? FRobotHitTuning::ConsoleName(ERobotHitTune(Row)) : FString();
}
bool FRobotDevSettings::Changed(const UWorld* World, int32 Row)
{
	return Row == MovementRow() ? FRobotMovementPace::ForWorld(World) != FRobotMovementPace::DefaultPercent
		: HitRow(Row) && !FMath::IsNearlyEqual(FRobotHitTuning::Get(ERobotHitTune(Row)), FRobotHitTuning::Default(ERobotHitTune(Row)), .001f);
}
bool FRobotDevSettings::CanEdit(const UWorld* World, int32 Row)
{
	return HitRow(Row) || (Row == MovementRow() && FRobotMovementPace::CanEdit(World));
}
void FRobotDevSettings::Step(UWorld* World, int32 Row, int32 Dir)
{
	if (!Dir || !CanEdit(World, Row)) return;
	if (HitRow(Row)) FRobotHitTuning::Step(ERobotHitTune(Row), Dir);
	else
	{
		FRobotMovementPace::SetPreferredPercent(FRobotMovementPace::PreferredPercent() + (Dir < 0 ? -1.f : 1.f) * FRobotMovementPace::StepPercent);
		// Refresh catalog/UI now. Pawns rescale only their motion state at their next simulation step.
		URobotDuelDataSubsystem::Get(World);
	}
}
void FRobotDevSettings::ResetAll(UWorld* World)
{
	FRobotHitTuning::ResetAll();
	if (FRobotMovementPace::CanEdit(World)) { FRobotMovementPace::SetPreferredPercent(FRobotMovementPace::DefaultPercent); URobotDuelDataSubsystem::Get(World); }
}
