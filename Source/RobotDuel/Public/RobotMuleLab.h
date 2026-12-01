#pragma once
#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "RobotMuleLab.generated.h"
class ARobotMule;
class ARobotPawn;
class ACameraActor;

UCLASS()
class ROBOTDUEL_API ARobotMuleLabMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	ARobotMuleLabMode();
	virtual void BeginPlay() override;
	virtual void Tick(float Dt) override;
	void Action(int32 Number);
	void CameraPreset(int32 Number);
	void Orbit(float X,float Y);
	void Zoom(float Amount);
	UPROPERTY() TObjectPtr<ARobotMule> Mule;
	UPROPERTY() TObjectPtr<ARobotMule> Dummy;
	UPROPERTY() TObjectPtr<ARobotPawn> ScaleRobot;
	UPROPERTY() TObjectPtr<ACameraActor> View;
	FString Status=TEXT("Stage 1 / model and weapons laboratory");
	float OrbitYaw=-48.f,OrbitPitch=16.f,Distance=620.f;
private:
	void ResetUnits();
	void UpdateCamera();
	void BuildStage();
	FVector Focus=FVector(0,0,130);
	bool bAutoReview=false,bTested=false,bCameraFollows=true;
	int32 ReviewPhase=0;
	double ReviewAt=0.;
	double MotionAt=0.;
	int32 MotionFrame=0;
	float Time=0.f;
};

UCLASS()
class ROBOTDUEL_API ARobotMuleLabController : public APlayerController
{
	GENERATED_BODY()
public:
	virtual void BeginPlay() override;
	virtual void SetupInputComponent() override;
private:
	bool bOrbit=false;
	void Click();void OrbitOn(){bOrbit=true;}void OrbitOff(){bOrbit=false;}
	void MouseX(float V);void MouseY(float V);void ZoomIn();void ZoomOut();
	void A1();void A2();void A3();void A4();void A5();void A6();void Cam();
	void PauseLab();
};

UCLASS()
class ROBOTDUEL_API ARobotMuleLabHUD : public AHUD
{
	GENERATED_BODY()
public:
	virtual void DrawHUD() override;
	int32 ButtonAt(float X,float Y) const;
private:
	TArray<FBox2D> Buttons;
};
