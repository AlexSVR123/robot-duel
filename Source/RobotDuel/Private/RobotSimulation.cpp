#include "RobotDuelGameMode.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "RobotNet.h"

TConstArrayView<float> ARobotDuelGameMode::SimulationSpeeds()
{
	static constexpr float Speeds[] = { 0.1f, 0.25f, 0.5f, 1.f, 2.f };
	return MakeArrayView(Speeds);
}

bool ARobotDuelGameMode::IsSimulationPaused() const
{
	return GetWorld() && GetWorld()->IsPaused();
}

void ARobotDuelGameMode::SetSimulationSpeed(float Multiplier)
{
	if (!FMath::IsFinite(Multiplier)) return;
	if (FRobotNet::IsOnline(this)) return; // online matches always run at normal speed, unpaused
	if (Multiplier <= 0.f)
	{
		if (State != ERobotMatchState::Menu) UGameplayStatics::SetGamePaused(this, true);
		return;
	}
	SimulationSpeed = FMath::Clamp(Multiplier, 0.1f, 2.f);
	UGameplayStatics::SetGamePaused(this, false);
	UGameplayStatics::SetGlobalTimeDilation(this, State == ERobotMatchState::Menu ? 1.f : SimulationSpeed);
}

void ARobotDuelGameMode::ToggleSimulationPause()
{
	SetSimulationSpeed(IsSimulationPaused() ? SimulationSpeed : 0.f);
}

void ARobotDuelGameMode::StepSimulationSpeed(int32 Direction)
{
	const auto Speeds = SimulationSpeeds();
	int32 Closest = 0;
	for (int32 I = 1; I < Speeds.Num(); ++I)
		if (FMath::Abs(Speeds[I] - SimulationSpeed) < FMath::Abs(Speeds[Closest] - SimulationSpeed)) Closest = I;
	SetSimulationSpeed(Speeds[FMath::Clamp(Closest + Direction, 0, Speeds.Num() - 1)]);
}

void ARobotDuelGameMode::ResetSimulationClock(bool bUseSelectedSpeed)
{
	UGameplayStatics::SetGamePaused(this, false);
	UGameplayStatics::SetGlobalTimeDilation(this, bUseSelectedSpeed && !FRobotNet::IsOnline(this) ? SimulationSpeed : 1.f);
}
