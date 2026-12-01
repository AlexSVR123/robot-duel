#include "RobotAtmosphere.h"
#include "RobotFx.h"
#include "Engine/World.h"

URobotAtmosphereSubsystem* URobotAtmosphereSubsystem::Get(const UObject* Context)
{
	UWorld* W = Context ? Context->GetWorld() : nullptr;
	return W ? W->GetSubsystem<URobotAtmosphereSubsystem>() : nullptr;
}

const FRobotAerosolCloud* URobotAtmosphereSubsystem::Cloud(uint32 Id) const
{
	return Clouds.FindByPredicate([Id](const FRobotAerosolCloud& C) { return C.Id == Id; });
}

uint32 URobotAtmosphereSubsystem::AddCloud(ERobotAerosol Kind, const FVector& Position, float RadiusM, float Density, float Life, const FVector& VelocityMs, bool bMerge)
{
	if (Position.ContainsNaN() || VelocityMs.ContainsNaN() || !FMath::IsFinite(RadiusM) || !FMath::IsFinite(Density) || !FMath::IsFinite(Life) || Density <= 0.f || Life <= 0.f) return 0;
	RadiusM = FMath::Clamp(RadiusM, 0.15f, 20.f); Density = FMath::Clamp(Density, 0.f, 3.f);
	if (bMerge)
		for (FRobotAerosolCloud& C : Clouds)
			if (C.Kind == Kind && FVector::DistSquared(C.Position, Position) < FMath::Square(FMath::Min(C.RadiusM, RadiusM) * 60.f))
			{
				const float OldMass = C.Density * FMath::Pow(C.RadiusM, 3.f), AddedMass = Density * FMath::Pow(RadiusM, 3.f);
				const float Total = FMath::Max(0.001f, OldMass + AddedMass);
				C.Position = (C.Position * OldMass + Position * AddedMass) / Total;
				C.Velocity = (C.Velocity * OldMass + VelocityMs * AddedMass) / Total;
				C.Heat *= OldMass / Total;
				C.RadiusM = FMath::Max(C.RadiusM, RadiusM);
				C.Density = FMath::Min(3.f, Total / FMath::Pow(C.RadiusM, 3.f));
				C.Remaining = FMath::Max(C.Remaining, FMath::Min(Life, 30.f));
				return C.Id;
			}
	if (Clouds.Num() >= FMath::Max(1, MaxClouds)) Clouds.RemoveAt(0);
	FRobotAerosolCloud C;
	C.Id = NextId++; C.Kind = Kind; C.Position = Position; C.RadiusM = RadiusM; C.Density = Density;
	C.Absorption = Kind == ERobotAerosol::Smoke ? 0.65f : 0.25f;
	C.Remaining = FMath::Min(Life, 30.f); C.Velocity = VelocityMs;
	Clouds.Add(C);
	return C.Id;
}

void URobotAtmosphereSubsystem::Tick(float Dt)
{
	for (int32 I = Clouds.Num() - 1; I >= 0; --I)
	{
		FRobotAerosolCloud& C = Clouds[I];
		C.Remaining -= Dt;
		if (C.Remaining <= 0.f || C.Density < 0.005f) { Clouds.RemoveAt(I); continue; }
		const float PreviousRadius = C.RadiusM;
		C.RadiusM += (0.08f + C.Heat * 0.08f) * Dt;
		// Expansion dilutes the same suspended mass; settling removes particles gradually.
		C.Density *= FMath::Pow(PreviousRadius / C.RadiusM, 3.f) * FMath::Exp(-0.22f * Dt);
		C.Position += (C.Velocity + FVector(0.12f, 0.04f, 0.08f + C.Heat * 0.28f)) * Dt * 100.f;
		C.Heat *= FMath::Exp(-0.65f * Dt);
		C.VisualTime -= Dt;
		if (bVisuals && C.VisualTime <= 0.f)
		{
			C.VisualTime = 0.3f;
			FRobotFx::Aerosol(this, C.Position, C.RadiusM, C.Density, C.Heat, C.Kind == ERobotAerosol::Smoke);
		}
	}
}

FRobotBeamTransport URobotAtmosphereSubsystem::Transport(const FVector& A, const FVector& B, float PulseEnergy, float FocusRangeM, bool bHeatClouds)
{
	FRobotBeamTransport Out;
	if (A.ContainsNaN() || B.ContainsNaN()) return Out;
	const float Length = FVector::Distance(A, B) / 100.f;
	if (Length < 0.001f) return Out;
	const FVector Direction = (B - A).GetSafeNormal();
	struct FCrossing { int32 Cloud; float Entry, Exit; };
	TArray<FCrossing> Crossings;
	TArray<float> Stops { 0.f, Length };
	for (int32 I = 1; I < 8; ++I) Stops.Add(Length * I / 8.f);
	for (int32 I = 0; I < Clouds.Num(); ++I)
	{
		const FVector ToCenter = (Clouds[I].Position - A) / 100.f;
		const float Along = FVector::DotProduct(ToCenter, Direction);
		const float Perpendicular2 = FMath::Max(0.f, float(ToCenter.SizeSquared()) - Along * Along);
		const float R2 = FMath::Square(Clouds[I].RadiusM);
		if (Perpendicular2 >= R2) continue;
		const float HalfChord = FMath::Sqrt(R2 - Perpendicular2);
		const float Entry = FMath::Max(0.f, Along - HalfChord), Exit = FMath::Min(Length, Along + HalfChord);
		if (Exit - Entry < 0.001f) continue;
		Crossings.Add({ I, Entry, Exit }); Stops.Add(Entry); Stops.Add(Exit);
	}
	// Splitting at cloud boundaries preserves order and handles overlapping clouds without double-removing energy.
	Stops.Sort();
	float Power = 1.f, Bloom = 0.f;
	const float Focus = FMath::Max(1.f, FocusRangeM);
	for (int32 I = 1; I < Stops.Num(); ++I)
	{
		const float Start = Stops[I - 1], End = Stops[I], Distance = End - Start, Mid = (Start + End) * 0.5f;
		if (Distance < 0.001f) continue;
		float Extinction = FMath::Max(0.f, ClearAirExtinction);
		for (const FCrossing& X : Crossings)
			if (Mid > X.Entry && Mid < X.Exit) Extinction += Clouds[X.Cloud].Density * (Clouds[X.Cloud].Kind == ERobotAerosol::Smoke ? 0.24f : 0.14f);
		const float PreviousPower = Power;
		Power *= FMath::Exp(-Extinction * Distance);
		const float Removed = PreviousPower - Power;
		float Absorbed = Extinction > 0.f ? Removed * FMath::Max(0.f, ClearAirExtinction) * 0.1f / Extinction : 0.f;
		for (const FCrossing& X : Crossings)
		{
			if (Mid <= X.Entry || Mid >= X.Exit) continue;
			FRobotAerosolCloud& C = Clouds[X.Cloud];
			const float Coefficient = C.Density * (C.Kind == ERobotAerosol::Smoke ? 0.24f : 0.14f);
			const float DepositedFraction = Extinction > 0.f ? Removed * Coefficient * C.Absorption / Extinction : 0.f;
			const float BeforeHeat = C.Heat;
			if (bHeatClouds)
			{
				const float HeatCapacity = FMath::Max(2.f, C.Density * FMath::Pow(C.RadiusM, 3.f) * 0.12f);
				C.Heat = FMath::Min(3.f, C.Heat + FMath::Max(0.f, PulseEnergy) * DepositedFraction / HeatCapacity);
				if (bVisuals && PulseEnergy * DepositedFraction > 0.08f)
					FRobotFx::Aerosol(this, C.Position, C.RadiusM, C.Density, C.Heat, C.Kind == ERobotAerosol::Smoke);
			}
			Absorbed += DepositedFraction;
			Bloom += (BeforeHeat + C.Heat) * 0.5f * Coefficient * C.Absorption * Distance;
			Out.DustOpticalDepth += Coefficient * Distance;
		}
		Out.Absorbed += Absorbed;
		Out.Scattered += FMath::Max(0.f, Removed - Absorbed);
		const float Area = 1.f + FMath::Square(End / Focus) + FMath::Max(0.f, ThermalBloomStrength) * Bloom;
		Out.Sections.Add({ A + Direction * Start * 100.f, A + Direction * End * 100.f, PreviousPower, Power, Area });
	}
	Out.Transmission = Power;
	Out.SpotArea = 1.f + FMath::Square(Length / Focus) + FMath::Max(0.f, ThermalBloomStrength) * Bloom;
	Out.Irradiance = FMath::Clamp(Power / Out.SpotArea, 0.f, 1.f);
	return Out;
}
