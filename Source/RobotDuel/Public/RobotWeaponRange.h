// A repeatable inspection bench using the real pawn weapon and armour paths.
#pragma once
#include "CoreMinimal.h"
#include "RobotPawn.h"
#include "RobotLocale.h"
#include "RobotWeaponRange.generated.h"

class UCanvas;
class APlayerController;
class ACameraActor;
class URobotDynamicArmor;

UCLASS()
class ROBOTDUEL_API ARobotRangePlate : public ARobotPawn
{
	GENERATED_BODY()
public:
	void BuildPlate(const FVector& Centre, float Angle);
	virtual void Tick(float Dt) override;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Plate;
	UPROPERTY() TObjectPtr<UStaticMeshComponent> Backer;
	UPROPERTY() TObjectPtr<URobotDynamicArmor> DynamicPlate;
};

UCLASS()
class ROBOTDUEL_API ARobotRangeEmitter : public ARobotPawn
{
	GENERATED_BODY()
public:
	void BuildEmitter(const FVector& Origin, const FVector& Aim, const TArray<FString>& Ids);
	virtual void Tick(float Dt) override;
};

struct FRobotRangeCase
{
	int32 Weapon = 0, Angle = 0, Mode = 1, Combo = 0;
};

struct FRobotRangeButton
{
	FBox2D Box;
	FString Action;
	int32 Arg = 0;
};

UCLASS()
class ROBOTDUEL_API ARobotWeaponRange : public AActor
{
	GENERATED_BODY()
public:
	ARobotWeaponRange();
	static ARobotWeaponRange* Find(const UObject* W);
	static ARobotWeaponRange* Open(UWorld* W, const TArray<FString>& Args = {});
	virtual void Tick(float Dt) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;
	void HandleInput(APlayerController* PC, float RealDt);
	void Draw(UCanvas* Canvas, APlayerController* PC);
	void StartSuite();
	void ApplyCase(const FRobotRangeCase& Case);
	void Fire();

private:
	void BuildRoom();
	void ResetPlate();
	void CameraView(int32 Index);
	void Action(const FString& Name, int32 Arg = 0);
	void FinishCase();
	void Capture(const FString& Phase);
	void SaveResults();
	void CleanFlight();
	void CancelManualFire();
	void TickManualFire(float Now);
	FRobotDisplay ManualFireStatus() const;
	FString CaseName() const;
	FString Label() const;
	TArray<FString> SelectedIds() const;
	UStaticMeshComponent* Box(const FVector& At, const FVector& Size, const FLinearColor& Color, float Metal = 0.f);

	UPROPERTY() TObjectPtr<ARobotRangePlate> Target;
	UPROPERTY() TObjectPtr<ARobotRangeEmitter> Source;
	UPROPERTY() TArray<TObjectPtr<AActor>> Room;
	UPROPERTY() TObjectPtr<ACameraActor> Camera;
	TArray<FString> WeaponIds, Rows;
	TArray<FRobotRangeCase> Suite;
	TArray<FRobotRangeButton> Buttons;
	FRobotRangeCase Current;
	FVector Centre = FVector(0.f, -18000.f, 260.f);
	FVector ShotOrigin = FVector(0.f, -18800.f, 260.f);
	float Started = 0.f, FirstContact = -1.f, FireDuration = 0.65f, FinishAt = 3.1f, AdvanceAt = -1.f;
	float PlateBefore = 0.f, BodyBefore = 0.f, LastPlateDamage = 0.f, LastBodyDamage = 0.f;
	float CameraYaw = -90.f, CameraPitch = 12.f, CameraDistance = 1100.f;
	float ManualFirstShotAt = -1.f;
	int32 ManualStartShots = 0;
	bool bManualTrigger = false, bManualQueued = false;
	int32 SuiteIndex = 0, Completed = 0, MissingContact = 0, View = 1;
	bool bRunning = false, bSuite = false, bCapture = false, bQuit = false, bImpactCaptured = false, bFinished = false, bFreeCamera = false, bDynamic = false;
	FString Status = TEXT("Ready. Space fires; R fits a clean plate."), Directory;
};
