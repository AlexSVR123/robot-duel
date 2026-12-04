// Mountain weather for Frostpeak Pass (RobotWeather.cpp): a clear or overcast day, cut every few minutes by a short
// whiteout that comes down off the glacier.
//
//   warning (12 s)   cloud drops and darkens, spindrift tears off the crests, a low wind rises, the HUD counts down
//   front (7 s)      a wall of blown snow crosses the pass west to east; behind it the storm is at full strength
//   peak (25 s)      whiteout: a robot is lost at about 20 m (people through the fog, the AI and the HUD markers
//                    through Hides() with the same number); layered wind-driven snow, veils, ground drift
//   clearing (20 s)  the air opens up again; spindrift still streams off the edges for a while
//   after            fresh snow stays: powder on rock, roofs and boughs, tracks half filled, drifts in the lee of
//                    cover (MPC_Frost "Fresh" + grown drift meshes). The sun takes it back only slowly.
//
// The server owns the schedule and the snow cover (FRobotWeatherNet, replicated in ARobotNetGameState); clients only
// follow it, so everyone, the AI included, is in the same storm, and a late joiner lands in the right phase with the
// right cover. The clock runs on fight time: pause and slow motion hold it in single player.
//
// Console (server / single player):
//   rd.Storm warn | front | peak | clear | calm | auto | in <seconds> [hold]     jump to a phase (hold = stay in it)
//   rd.SnowCover <0..1>                                                          set the fresh snow
//   rd.Weather clear | overcast                                                  the weather between storms
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "RobotWeather.generated.h"

class UInstancedStaticMeshComponent;
class UNiagaraComponent;
class UAudioComponent;

UENUM()
enum class ERobotWeather : uint8 { Clear, Overcast, Snowfall, Blizzard, Fog };

UENUM()
enum class ERobotStormPhase : uint8 { Calm, Warning, Front, Peak, Clearing };

/** What the server decides and every client follows. */
USTRUCT()
struct ROBOTDUEL_API FRobotWeatherNet
{
	GENERATED_BODY()
	/** seconds of fight time */
	UPROPERTY() float Clock = 0.f;
	/** the clock at which the next (or the running) storm's warning begins */
	UPROPERTY() float StormStart = 120.f;
	UPROPERTY() float Warn = 12.f;
	UPROPERTY() float Front = 7.f;
	UPROPERTY() float Peak = 25.f;
	UPROPERTY() float Clear = 20.f;
	/** fresh snow lying, 0..1 */
	UPROPERTY() float Fresh = 0.f;
	/** map angle the wind blows toward (deg, from +x toward +z) */
	UPROPERTY() float WindDeg = 22.f;
	/** ERobotWeather between storms */
	UPROPERTY() uint8 Base = 0;
	/** storms begun so far this match */
	UPROPERTY() uint8 Count = 0;
};

/** Everything one kind of weather sets; the actor blends between two of these. */
struct FRobotWeatherLook
{
	float Sun = 11.f, SunPitch = -27.f;
	FLinearColor SunColor = FLinearColor(1.f, 0.9f, 0.76f);
	float Sky = 2.3f;
	FLinearColor SkyColor = FLinearColor(0.8f, 0.87f, 0.98f);
	float Fog = 0.0045f, FogFalloff = 0.06f, FogStart = 3000.f;
	FLinearColor FogColor = FLinearColor(0.7f, 0.79f, 0.92f);
	float VolFog = 0.4f;
	/** 0..1 of the flakes falling, their fall speed (m/s) and the wind (m/s, blowing along WindDir) */
	float Snow = 0.f, Fall = 1.1f, Wind = 1.f;
	/** metres the AI can pick a robot out at (0 = no limit) */
	float Sight = 0.f;
	float Exposure = -0.15f, Saturation = 0.97f;
	FLinearColor Gain = FLinearColor(0.98f, 1.f, 1.04f);
	static FRobotWeatherLook Of(ERobotWeather W);
	static FRobotWeatherLook Lerp(const FRobotWeatherLook& A, const FRobotWeatherLook& B, float T);
};

UCLASS()
class ROBOTDUEL_API ARobotWeather : public AActor
{
	GENERATED_BODY()
public:
	ARobotWeather();
	virtual void Tick(float Dt) override;
	virtual void BeginPlay() override;

	static ARobotWeather* Find(const UObject* Context);
	/** The winter map: is a robot at Target lost to a watcher DistM metres away (in the woods, or in the storm)? */
	static bool Hides(const UObject* Context, const FVector& Target, float DistM);

	/** New match: a clean pass, the first storm 90-150 s into the fight. */
	void Restart();
	/** "Clear  -14 C  breeze  |  whiteout in 0:42" for the HUD's weather line. */
	FString Label() const;
	float TemperatureC() const { return Temp; }
	/** The compact warning over the battle while a storm is coming or on. False = nothing to show. */
	bool Banner(FString& Out, FLinearColor& Color) const;
	static FString Name(ERobotWeather W);

	// ---- the storm
	ERobotStormPhase Phase() const;
	/** seconds left in the running phase (to the warning while calm) */
	float PhaseLeft() const;
	/** storm strength 0..1 at a map point (the front crosses west to east) */
	float StormAt(const FVector2D& MapP) const;
	/** metres a robot can be made out at in a storm of strength K (0 = no limit) */
	static float SightFor(float K);
	/** Server / single player: jump so that Phase begins now. */
	void Jump(ERobotStormPhase To, bool bHold);
	void StormIn(float Seconds);

	/** the authoritative state (server) or the copy being followed (client) */
	FRobotWeatherNet St;
	/** stay in the current phase (review shots, benchmarks) */
	bool bHold = false;
	/** fresh snow, 0..1 (= St.Fresh; kept for the code that read the old weather) */
	float Cover = 0.f;
	/** the look at the camera */
	FRobotWeatherLook Now;
	/** map (x, z), unit */
	FVector2D WindDir = FVector2D(0.92f, 0.38f);
	/** storm strength at the camera, and how sheltered the camera is */
	float CamK = 0.f, CamShelter = 0.f;

private:
	void ServerStep(float Dt);
	void Follow(float Dt);
	void Apply();
	void StepFlakes(float Dt, const FVector& Cam, const FRotator& CamRot);
	void StepVeils(float Dt, const FVector& Cam, const FRotator& CamRot);
	void StepNiagara(const FVector& Cam);
	void StepDrifts();
	void StepSound(float Dt, const FVector& Cam);
	float FrontX() const;
	UInstancedStaticMeshComponent* MakeIsm(class UStaticMesh* Mesh, class UMaterialInterface* M, int32 N, TArray<FTransform>& X, bool bCustom);

	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Flakes;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Veils;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Ground;
	UPROPERTY() TObjectPtr<UInstancedStaticMeshComponent> Drifts;
	UPROPERTY() TObjectPtr<UNiagaraComponent> SnowFx;
	UPROPERTY() TObjectPtr<UNiagaraComponent> VeilFx;
	struct FFlake { FVector P; float Speed, Phase, Size; uint8 Layer; };
	TArray<FFlake> Flake;
	TArray<FTransform> FlakeX, VeilX, GroundX, DriftX;
	struct FDriftSpot { FVector At; FVector Size; float Yaw; };
	TArray<FDriftSpot> DriftSpots;
	bool bDriftsBuilt = false;
	float DriftShown = -1.f;
	FVector LastCam = FVector::ZeroVector;
	float GustT = 0.f, GustK = 0.f, Gust = 0.f, ApplyT = 0.f, Vis = 0.f, TreeT = 0.f;
	/** how much spindrift still streams after a storm (decays over a minute) */
	float Tail = 0.f;
	int32 LastState = -1;
	uint8 SaidCount = 255, SaidPhase = 0;
	float Temp = -14.f;
	TWeakObjectPtr<UAudioComponent> WindLoop[2];
	float LoopT = 0.f, GustSoundT = 4.f;
	int32 LoopI = 0;
};
