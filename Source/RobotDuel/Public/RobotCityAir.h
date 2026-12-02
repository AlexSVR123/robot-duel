// Sunshine City: Afterlight - the small things in the air (RobotCityAir.cpp).
//
// A handful of Niagara components (NS_SC_Air, authored by rd.CityFx) that the actor keeps near the camera:
//   - water dripping from where the map says water collects and falls: the bridge's broken edge, the guideway's
//     drains, the galleries, the fallen track at the east gate;
//   - dust sifting from the broken edges of the wounded blocks, a little all the time, a shower when a gust of the
//     map's wind (ARobotAutumnWind) goes over;
//   - a thin drift of motes round the camera, carried by the same wind.
// Nothing here is gameplay and nothing is replicated: every machine draws its own. The budget is the pool (rate x
// lifetime, some hundreds of sprites at most); spots farther than 90 m from the camera are not fed, and
// sg.EffectsQuality scales the rates (0 = drips and dust only where close, no motes).
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RobotCityAir.generated.h"

class ARobotArena;
class UNiagaraComponent;
class UNiagaraSystem;

UCLASS()
class ROBOTDUEL_API ARobotCityAir : public AActor
{
	GENERATED_BODY()
public:
	ARobotCityAir();
	static ARobotCityAir* Create(ARobotArena* Arena);
	virtual void Tick(float Dt) override;

	/** a place water drips from (world cm; it falls to the ground below) */
	void AddDrip(const FVector& At, float SpreadCm = 60.f);
	/** a broken edge dust comes off (world cm) */
	void AddDust(const FVector& At, float SpreadCm = 250.f);
	/** live particles, counted, and how many pool components are running (the review's check that the air is there) */
	int32 Alive(int32* OutActive = nullptr) const;

private:
	struct FSpot { FVector At = FVector::ZeroVector; float Spread = 60.f; };
	TArray<FSpot> Drips, Dusts;
	UPROPERTY() TObjectPtr<UNiagaraSystem> Fx;
	UPROPERTY() TArray<TObjectPtr<UNiagaraComponent>> Pool;
	float DirectT = 0.f;
	void Feed(int32 Slot, const FVector& At, float Radius, float Rate, float Life, const FVector& Vel, const FVector& Accel, float Turb, const FLinearColor& Col, const FVector2D& Size);
};
