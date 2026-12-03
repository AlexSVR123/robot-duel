#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RobotDesertWeather.generated.h"
class UInstancedStaticMeshComponent;

UCLASS()
class ROBOTDUEL_API ARobotDesertWeather:public AActor
{
	GENERATED_BODY()
public:
	ARobotDesertWeather();
	virtual void BeginPlay()override;
	virtual void Tick(float Dt)override;
	static ARobotDesertWeather* Find(const UObject* Context);
	FString Label()const;
	/** Ambient reference used by cosmetic cooling hardware, matching the clear-weather HUD. */
	float TemperatureC()const{return 38.f;}
	void SetStorm(float Value){Target=FMath::Clamp(Value,0.f,1.f);NextIn=160.f;}
	float Sight()const{return FMath::Lerp(320.f,65.f,Density);}
	float Density=.12f,Target=.12f,NextIn=150.f;
private:
	void Apply();
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Dust;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Motes;
	TArray<FTransform> Clouds,Grains;
	float Clock=0.f,ApplyIn=0.f;
};
