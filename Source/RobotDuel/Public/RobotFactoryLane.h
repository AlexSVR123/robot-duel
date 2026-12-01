#pragma once
#include "CoreMinimal.h"
#include "RobotPawn.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "RobotFactoryLane.generated.h"

class ARobotMule;
class ACameraActor;

/** A stationary combat objective. Uses actual projectiles and HP; never enters the pilot/shop economy. */
UCLASS()
class ROBOTDUEL_API ARobotFactoryHQ : public ARobotPawn
{
	GENERATED_BODY()
public:
	ARobotFactoryHQ();
	void BuildHQ(int32 InTeam);
	virtual void Tick(float Dt)override;
};

UCLASS()
class ROBOTDUEL_API ARobotFactoryLaneMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	ARobotFactoryLaneMode();
	virtual void BeginPlay()override;
	virtual void EndPlay(const EEndPlayReason::Type Reason)override;
	virtual void Tick(float Dt)override;
	void ResetMatch();
	void CameraPreset(int32 N);
	void Pan(float X,float Y,float Dt);
	void Orbit(float X,float Y);
	void Zoom(float Step);
	void SetSpeed(float Speed);
	void Button(int32 N);
	TArray<ARobotMule*> Living(int32 Team=INDEX_NONE)const;
	UPROPERTY() TArray<TObjectPtr<ARobotFactoryHQ>> Headquarters;
	UPROPERTY() TObjectPtr<ACameraActor> View;
	TArray<FVector> Route;
	TArray<TWeakObjectPtr<ARobotMule>> Infantry;
	float MatchTime=0.f,NextWave[2]={10,10},WavePeriod=25.f;
	int32 Waves[2]={0,0},Spawned[2]={0,0},Kills[2]={0,0},Skipped[2]={0,0},MaxAlive[2]={0,0};
	int32 Winner=INDEX_NONE,MatchSerial=0;
	FString Status=TEXT("First wave in 10 seconds. Escort route / destroy the enemy HQ.");
	float SpeedSetting=1.f;
private:
	void BuildMap();
	void SpawnWave(int32 Team);
	void OnOut(ARobotPawn* Victim,const FString& Reason);
	void UpdateCamera();
	void VerifyTick();
	void BenchmarkTick();
	void ReviewTick();
	void SaveVerification(bool bTimeout=false);
	FVector SpawnPoint(int32 Team,int32 File)const;
	UPROPERTY() TObjectPtr<AActor> TestBlocker;
	FVector Focus=FVector(0,-500,0);
	float Yaw=-90.f,Pitch=48.f,Distance=21000.f;
	int32 CameraMode=0;
	bool bSpawns[2]={true,true},bCeasefire=false,bResetting=false;
	bool bVerify=false,bBenchmark=false,bNormalCombat=false,bSpawnGuard=false,bCapOK=false,bHQVictory=false;
	bool bReview=false;
	int32 ReviewPhase=0,ReviewFrame=0;
	double CaptureAt=0.;
	int32 VerifyPhase=0,NormalKills=0,NormalWaves=0;
	float MinSpawnSpacing=MAX_flt,ThinkTime=0.f;
	double LastWall=0.;
	TArray<double> EmptyFrames,LoadedFrames,CombatFrames;
	double CombatAliveSum=0.;
};

UCLASS()
class ROBOTDUEL_API ARobotFactoryLaneController : public APlayerController
{
	GENERATED_BODY()
public:
	virtual void BeginPlay()override;
	virtual void SetupInputComponent()override;
	virtual void PlayerTick(float Dt)override;
private:
	bool bOrbit=false;
	void Click();void OrbitOn(){bOrbit=true;}void OrbitOff(){bOrbit=false;}
	void MouseX(float X);void MouseY(float Y);void ZoomIn();void ZoomOut();
	void Overview();void Battle();void Blue();void Red();void Reset();void Pause();
};

UCLASS()
class ROBOTDUEL_API ARobotFactoryLaneHUD : public AHUD
{
	GENERATED_BODY()
public:
	virtual void DrawHUD()override;
	int32 ButtonAt(float X,float Y)const;
private:
	TArray<FBox2D> Buttons;
};
