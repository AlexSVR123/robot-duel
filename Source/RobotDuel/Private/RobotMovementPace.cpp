#include "RobotMovementPace.h"
#include "RobotDuelTypes.h"
#include "RobotOnline.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ConfigCacheIni.h"

namespace
{
	TAutoConsoleVariable<float> MovementPercent(TEXT("rd.MovementPercent"), FRobotMovementPace::DefaultPercent,
		TEXT("Robot horizontal movement as a percent of original speed/acceleration (50..100, default 85). Host controls online pace. Weapons and time are unchanged."), ECVF_Default);
	const TCHAR* Section = TEXT("RobotDuel.Developer");
}

void FRobotMovementBaseline::Capture(const FRobotDuelData& Data)
{
	Legs.Reset();
	for (const auto& Pair : Data.Legs) Legs.Add(Pair.Key, FVector2D(Pair.Value.Speed, Pair.Value.Accel));
	if (const auto* Dash = Data.Supers.Find(TEXT("dash"))) DashSpeed = Dash->Speed;
	if (const auto* Pounce = Data.Supers.Find(TEXT("pounce"))) PounceRange = Pounce->Range;
}

void FRobotMovementBaseline::Apply(FRobotDuelData& Data, float Percent) const
{
	Data.MovementPacePercent = FRobotMovementPace::Sanitize(Percent);
	const float Factor = Data.MovementPacePercent / 100.f;
	for (auto& Pair : Data.Legs) if (const auto* Base = Legs.Find(Pair.Key))
	{
		Pair.Value.Speed = float(Base->X) * Factor;
		Pair.Value.Accel = float(Base->Y) * Factor;
	}
	if (auto* Dash = Data.Supers.Find(TEXT("dash"))) Dash->Speed = DashSpeed * Factor;
	if (auto* Pounce = Data.Supers.Find(TEXT("pounce"))) Pounce->Range = PounceRange * Factor;
}

float FRobotMovementPace::Sanitize(float Percent)
{
	return FMath::IsFinite(Percent) ? FMath::RoundToFloat(FMath::Clamp(Percent, MinPercent, MaxPercent)) : DefaultPercent;
}

float FRobotMovementPace::Resolve(bool bClient, float Preference, float HostPercent)
{
	return Sanitize(bClient ? HostPercent : Preference);
}

float FRobotMovementPace::PreferredPercent() { return Sanitize(MovementPercent.GetValueOnGameThread()); }
float FRobotMovementPace::ForWorld(const UWorld* World)
{
	const auto* GS = ARobotNetGameState::Get(World);
	return Resolve(World && World->GetNetMode() == NM_Client, PreferredPercent(), GS ? GS->MovementPacePercent : DefaultPercent);
}
bool FRobotMovementPace::CanEdit(const UWorld* World) { return !World || World->GetNetMode() != NM_Client; }
void FRobotMovementPace::SetPreferredPercent(float Percent)
{
	MovementPercent.AsVariable()->Set(Sanitize(Percent), ECVF_SetByConsole);
	Save();
}
void FRobotMovementPace::Load()
{
	static bool bLoaded = false;
	if (bLoaded || !GConfig || GGameUserSettingsIni.IsEmpty()) return;
	bLoaded = true;
	float Value;
	if (GConfig->GetFloat(Section, TEXT("MovementPercent"), Value, GGameUserSettingsIni))
		MovementPercent.AsVariable()->Set(Sanitize(Value), ECVF_SetByGameSetting);
}
void FRobotMovementPace::Save()
{
	if (!GConfig || GGameUserSettingsIni.IsEmpty()) return;
	const float Value = PreferredPercent();
	if (Value == DefaultPercent) GConfig->RemoveKey(Section, TEXT("MovementPercent"), GGameUserSettingsIni);
	else GConfig->SetFloat(Section, TEXT("MovementPercent"), Value, GGameUserSettingsIni);
	GConfig->Flush(false, GGameUserSettingsIni);
}
