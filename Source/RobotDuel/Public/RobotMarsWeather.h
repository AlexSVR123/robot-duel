// MARS 2230 air and station life (RobotMarsWeather.cpp).
//   - light: a low warm sun with long shadows, a butterscotch dust sky (sky atmosphere tuned for a thin, dusty
//     atmosphere), cool technical lamps; one directional light, a real-time sky light, thin height fog.
//   - weather: calm periods and dust fronts on a deterministic match-time cycle (online copies agree). A front
//     thickens the haze and shortens sight (AI and HUD targeting use Sight()), but never below aiming range.
//   - dust: low streams sliding along the ground with the wind, gust grains round the camera, and rare dust
//     devils wandering the open ground. Thin air: the dust stays low and falls out fast, no billowing smoke.
//   - the abandoned station still works in places: the mass driver's coils charge in a sweep up the rail, the
//     breech capacitor glows with it, the radar turns, the pump jack nods, and the pump house vents.
// Console: rd.MarsDust calm | front (blend now), rd.MarsDust auto.
#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RobotMarsWeather.generated.h"

class UInstancedStaticMeshComponent;
class UPointLightComponent;
class UStaticMeshComponent;
class USceneComponent;

UCLASS()
class ROBOTDUEL_API ARobotMarsWeather : public AActor
{
	GENERATED_BODY()
public:
	ARobotMarsWeather();
	virtual void BeginPlay() override;
	virtual void Tick(float Dt) override;
	static ARobotMarsWeather* Find(const UObject* Context);
	FString Label() const;
	float TemperatureC() const { return FMath::Lerp(-38.f, -41.f, Density); }
	/** metres at which a robot can be picked out (AI and enemy HUD) */
	float Sight() const { return FMath::Lerp(460.f, 150.f, Density); }
	/** 0..1 now; a forced value holds until Auto() */
	void Force(float Value) { Forced = FMath::Clamp(Value, 0.f, 1.f); }
	void Auto() { Forced = -1.f; }
	/** the deterministic dust-front envelope at match time T (0 calm .. 1 front) */
	static float FrontAt(float T);
	float Density = 0.f;
	float Forced = -1.f;
	/** seconds since the last coil sweep began (the review uses it to show a charge) */
	float CoilPhase = 0.f;
private:
	void Apply();
	void FindStation();
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Streams;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Grains;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Devils;
	TArray<FTransform> StreamX, GrainX, DevilX;
	TWeakObjectPtr<UInstancedStaticMeshComponent> Coils;
	TArray<float> CoilX;
	TWeakObjectPtr<UPointLightComponent> BreechLight;
	TArray<TWeakObjectPtr<UStaticMeshComponent>> Radar, PumpBeam;
	TArray<FVector> Vents;
	bool bStationFound = false;
	float Clock = 0.f, ApplyIn = 0.f, ParticleIn = 0.f, VentIn = 3.f, BreechBase = 0.f;
};
