// Bounded combat aerosols and normalized optical transport. Distances are metres internally.
#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "RobotAtmosphere.generated.h"

enum class ERobotAerosol : uint8 { Dust, Smoke };

struct FRobotAerosolCloud
{
	uint32 Id = 0;
	ERobotAerosol Kind = ERobotAerosol::Dust;
	FVector Position = FVector::ZeroVector, Velocity = FVector::ZeroVector;
	float RadiusM = 1.f, Density = 1.f, Absorption = 0.25f;
	/** Normalized thermal load, not degrees Celsius. */
	float Heat = 0.f, Remaining = 5.f, VisualTime = 0.f;
};

struct FRobotBeamSection
{
	FVector A, B;
	float PowerIn = 1.f, PowerOut = 1.f, SpotArea = 1.f;
};

struct FRobotBeamTransport
{
	float Transmission = 1.f, Absorbed = 0.f, Scattered = 0.f;
	float Irradiance = 1.f, SpotArea = 1.f, DustOpticalDepth = 0.f;
	TArray<FRobotBeamSection> Sections;
};

UCLASS()
class ROBOTDUEL_API URobotAtmosphereSubsystem : public UTickableWorldSubsystem
{
	GENERATED_BODY()
public:
	static URobotAtmosphereSubsystem* Get(const UObject* Context);
	virtual void Tick(float Dt) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(URobotAtmosphereSubsystem, STATGROUP_Tickables); }
	uint32 AddCloud(ERobotAerosol Kind, const FVector& Position, float RadiusM, float Density, float Life, const FVector& VelocityMs = FVector::ZeroVector, bool bMerge = true);
	/** Trace normalized optical power, deposit only absorbed energy, and return peak target irradiance. */
	FRobotBeamTransport Transport(const FVector& A, const FVector& B, float PulseEnergy, float FocusRangeM, bool bHeatClouds = true);
	const FRobotAerosolCloud* Cloud(uint32 Id) const;
	const TArray<FRobotAerosolCloud>& AllClouds() const { return Clouds; }
	void Clear() { Clouds.Reset(); }
	int32 MaxClouds = 64;
	float ClearAirExtinction = 0.0006f;
	float ThermalBloomStrength = 0.7f;
	bool bVisuals = true;
private:
	TArray<FRobotAerosolCloud> Clouds;
	uint32 NextId = 1;
};
