// Coral Cove: match-synchronised morning -> daylight -> sunset -> moonlit night,
// sea squalls, practical lighting and bounded ambient particles.
#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RobotTropicalWeather.generated.h"
class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;
class UPointLightComponent;
class ADirectionalLight;

UCLASS()
class ROBOTDUEL_API ARobotTropicalWeather : public AActor
{
	GENERATED_BODY()
public:
	ARobotTropicalWeather();
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	virtual void Tick(float Dt) override;
	static ARobotTropicalWeather* Find(const UObject* Context);
	FString Label() const;
	/** Cosmetic ambient reference: a warm day cooling toward night, lower in a squall. */
	float TemperatureC() const { return FMath::Lerp(30.f, 24.f, CycleProgress) - Rain * 3.f; }
	void SetSquall(float Value) { Target = FMath::Clamp(Value, 0.f, 1.f); NextIn = 150.f; }
	/** Negative restores the live match clock; 0 is morning, 1 is night. */
	void SetDayPreview(float Value);
	float DayProgress() const { return CycleProgress; }
	float Hour() const { return 6.5f+14.5f*CycleProgress; }
	static float ProgressFor(float Seconds,float Limit,int32 Kills,int32 Goal);
	/** sight distance (m): the AI and the enemy markers use it like the other maps' weather */
	float Sight() const { return FMath::Lerp(360.f, 110.f, Rain); }
	float Rain = 0.f, Target = 0.f, NextIn = 0.f;
	/** the sea's material (waves grow in a squall) */
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Water;
private:
	void Apply();
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Drops;
	UPROPERTY() TArray<TObjectPtr<AActor>> Extra;
	UPROPERTY() TObjectPtr<ADirectionalLight> Moon;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> StarDome;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> Stars;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Mist;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> MistMaterial;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Fireflies;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> FireflyMaterial;
	TMap<TWeakObjectPtr<UPointLightComponent>,float> NightLights;
	TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> NightLenses;
	TArray<FTransform> Streaks;
	float Clock = 0.f, ApplyIn = 0.f, ParticleIn=0.f, CycleProgress=0.f, Preview=-1.f;
	int32 LastRainCount=0;
	bool bClockReady=false;
};
