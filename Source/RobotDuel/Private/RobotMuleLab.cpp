#include "RobotMuleLab.h"
#include "RobotLocale.h"
#include "RobotMule.h"
#include "RobotCombat.h"
#include "RobotArt.h"
#include "RobotProjectile.h"
#include "RobotInfantryRewards.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/BoxComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/RectLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/RectLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/TextureCube.h"
#include "GameFramework/InputSettings.h"
#include "Kismet/GameplayStatics.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "Misc/CommandLine.h"
#include "UnrealClient.h"
#include "JsonObjectConverter.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

ARobotMuleLabMode::ARobotMuleLabMode(){PrimaryActorTick.bCanEverTick=true;DefaultPawnClass=nullptr;PlayerControllerClass=ARobotMuleLabController::StaticClass();HUDClass=ARobotMuleLabHUD::StaticClass();}

void ARobotMuleLabMode::BuildStage()
{
	auto Slab=[&](FVector At,FVector Size,FLinearColor Col,float Metal=.1f,float Rough=.65f,bool bSolid=true)
	{
		auto* A=GetWorld()->SpawnActor<AActor>();auto* M=NewObject<UStaticMeshComponent>(A);A->SetRootComponent(M);M->SetStaticMesh(FRobotShapes::Cube());M->SetMaterial(0,FRobotArt::Surface(this,FRobotSurface(Col,Metal,Rough)));M->SetWorldLocation(At);M->SetWorldScale3D(Size/100);M->SetCollisionEnabled(bSolid?ECollisionEnabled::QueryAndPhysics:ECollisionEnabled::NoCollision);M->SetCollisionResponseToAllChannels(ECR_Block);M->RegisterComponent();return M;
	};
	Slab(FVector(500,0,-35),FVector(4000,3000,70),FLinearColor(.13,.15,.16),.2,.75);
	for(int I=-10;I<=15;++I)Slab(FVector(I*100,0,.5),FVector(1,2000,1),FLinearColor(.20,.23,.24),.1,.65,false);
	for(int I=-10;I<=10;++I)Slab(FVector(250,I*100,.6),FVector(3000,1,1),FLinearColor(.20,.23,.24),.1,.65,false);
	for(int S:{-1,1})Slab(FVector(0,S*500,2),FVector(1600,5,2),FLinearColor(.7,.45,.08),.1,.65,false);
	Slab(FVector(1600,0,140),FVector(30,900,280),FLinearColor(.22,.25,.27),.15,.8);
	Slab(FVector(-550,430,4),FVector(600,600,8),FLinearColor(.18,.2,.22),.5,.4);
	auto* Sun=GetWorld()->SpawnActor<ADirectionalLight>();Sun->GetLightComponent()->SetMobility(EComponentMobility::Movable);Sun->SetActorRotation(FRotator(-40,-32,0));Sun->GetLightComponent()->SetIntensity(4.f);Sun->GetLightComponent()->SetLightColor(FLinearColor(1,.88,.72));
	auto* Sky=GetWorld()->SpawnActor<ASkyLight>();Sky->GetLightComponent()->SetMobility(EComponentMobility::Movable);Sky->GetLightComponent()->SourceType=SLS_SpecifiedCubemap;Sky->GetLightComponent()->Cubemap=LoadObject<UTextureCube>(nullptr,TEXT("/Engine/MapTemplates/Sky/SunsetAmbientCubemap.SunsetAmbientCubemap"));Sky->GetLightComponent()->SetIntensity(1.1f);Sky->GetLightComponent()->SetLightColor(FLinearColor(.65,.78,1));
	for(int S:{-1,1}){auto* Light=GetWorld()->SpawnActor<ARectLight>(FVector(150,S*550,380),FRotator(-30,S>0?-90:90,0));auto* L=Cast<URectLightComponent>(Light->GetLightComponent());L->SetIntensity(15000);L->SetAttenuationRadius(1800);L->SetSourceWidth(350);L->SetSourceHeight(250);L->SetLightColor(S>0?FLinearColor(.5,.7,1):FLinearColor(1,.8,.6));}
	auto* PP=GetWorld()->SpawnActor<APostProcessVolume>();PP->bUnbound=true;PP->Settings.bOverride_AutoExposureMethod=true;PP->Settings.AutoExposureMethod=EAutoExposureMethod::AEM_Manual;PP->Settings.bOverride_AutoExposureApplyPhysicalCameraExposure=true;PP->Settings.AutoExposureApplyPhysicalCameraExposure=false;PP->Settings.bOverride_AutoExposureBias=true;PP->Settings.AutoExposureBias=0;PP->Settings.bOverride_BloomIntensity=true;PP->Settings.BloomIntensity=.12f;PP->Settings.bOverride_MotionBlurAmount=true;PP->Settings.MotionBlurAmount=0;
}

void ARobotMuleLabMode::ResetUnits()
{
	if(Mule)Mule->Destroy();if(Dummy)Dummy->Destroy();
	Mule=GetWorld()->SpawnActor<ARobotMule>(FVector(0,0,110),FRotator::ZeroRotator);Mule->BuildMule(0);
	Dummy=GetWorld()->SpawnActor<ARobotMule>(FVector(1200,0,110),FRotator(0,180,0));Dummy->BuildMule(1,true);Mule->SetTarget(Dummy);Dummy->SetTarget(Mule);
}

void ARobotMuleLabMode::BeginPlay()
{
	Super::BeginPlay();BuildStage();ResetUnits();
	if(auto* Combat=URobotCombatSubsystem::Get(this))Combat->bFighting=true;
	const auto& D=URobotDuelDataSubsystem::D(this);
	if(D.Presets.Num()){ScaleRobot=GetWorld()->SpawnActor<ARobotPawn>();ScaleRobot->InitRobot(0,D.Presets[0].Loadout,{},TEXT("Full-size frame / scale reference"));ScaleRobot->Place(FVector2D(-550,430),0);ScaleRobot->SetActorTickEnabled(false);ScaleRobot->Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);}
	View=GetWorld()->SpawnActor<ACameraActor>();View->GetCameraComponent()->SetFieldOfView(46);View->GetCameraComponent()->bConstrainAspectRatio=false;if(auto* PC=GetWorld()->GetFirstPlayerController())PC->SetViewTarget(View);CameraPreset(0);
	bAutoReview=FParse::Param(FCommandLine::Get(),TEXT("RDMuleReview"));ReviewAt=FPlatformTime::Seconds();
	UE_LOG(LogTemp,Display,TEXT("MULE_LAB_READY model=MULE-01 height=2.2m hp=160 actual_projectiles=1"));
}

void ARobotMuleLabMode::Action(int32 N)
{
	if(N==5){ResetUnits();Status=TEXT("New test article / HP and hit marks reset");return;}
	if(!Mule)return;
	if(N==1){Mule->SetMarch(false);Mule->SetFiring(false);Status=TEXT("Idle / inspect geometry, materials and scale");}
	if(N==2){Mule->SetMarch(!Mule->IsMarching());Status=TEXT("Walk / world-planted feet with two-bone leg IK");}
	if(N==3){Mule->SetFiring(!Mule->WantsFire());Status=TEXT("Fire / real ballistic rounds, burst cadence, heat and muzzle alignment");}
	if(N==4 && Dummy){Dummy->ProbeShot(Mule,35);Status=TEXT("Incoming ballistic hit / 35 damage before armour resolution");}
	if(N==6 && Dummy){Dummy->ProbeShot(Mule,240);Status=TEXT("Destruction test / no further shots after core failure");}
}

void ARobotMuleLabMode::UpdateCamera()
{
	if(!View)return;
	const FVector F=Focus+(bCameraFollows && Mule?FVector(Mule->GetActorLocation().X,0,0):FVector::ZeroVector);
	const FVector Dir=FRotator(OrbitPitch,OrbitYaw,0).Vector();View->SetActorLocation(F+Dir*Distance);View->SetActorRotation((F-View->GetActorLocation()).Rotation());
	// Player startup can select the controller after GameMode BeginPlay. Keep this lab's inspection camera active.
	if(auto* PC=GetWorld()->GetFirstPlayerController())if(PC->GetViewTarget()!=View)PC->SetViewTarget(View);
}
void ARobotMuleLabMode::CameraPreset(int32 N)
{
	bCameraFollows=N!=3;Focus=FVector(0,0,130);Distance=740;OrbitPitch=15;
	if(N==0)OrbitYaw=-48;if(N==1)OrbitYaw=145;if(N==2){OrbitYaw=-90;Distance=700;OrbitPitch=10;}
	if(ScaleRobot)ScaleRobot->SetActorHiddenInGame(N!=3);
	if(N==3){Focus=FVector(-275,210,220);Distance=1350;OrbitYaw=-90;OrbitPitch=13;}
	if(N==4){bCameraFollows=false;Focus=FVector(560,0,130);Distance=1550;OrbitYaw=-90;OrbitPitch=16;}
	UpdateCamera();
}
void ARobotMuleLabMode::Orbit(float X,float Y){OrbitYaw+=X*.3f;OrbitPitch=FMath::Clamp(OrbitPitch+Y*.25f,-5.f,65.f);UpdateCamera();}
void ARobotMuleLabMode::Zoom(float A){Distance=FMath::Clamp(Distance-A*70,260.f,2200.f);UpdateCamera();}

void ARobotMuleLabMode::Tick(float Dt)
{
	Super::Tick(Dt);Time+=Dt;UpdateCamera();if(!bAutoReview)return;
	const double Now=FPlatformTime::Seconds();
#if WITH_EDITOR
	if(GShaderCompilingManager && GShaderCompilingManager->IsCompiling())return;
#endif
	// A bounded native frame sequence documents the actual gait and recoil, not a model-viewer approximation.
	if((ReviewPhase==7 || ReviewPhase==9) && Now-MotionAt>.15 && !FScreenshotRequest::IsScreenshotRequested() && !FParse::Param(FCommandLine::Get(),TEXT("nullrhi")))
	{
		MotionAt=Now;const FString Kind=ReviewPhase==7?TEXT("walk"):TEXT("fire");
		const FString MotionDir=FPaths::ProjectSavedDir()/TEXT("MuleReview/Motion")/Kind;IFileManager::Get().MakeDirectory(*MotionDir,true);
		FScreenshotRequest::RequestScreenshot(MotionDir/FString::Printf(TEXT("%04d.png"),MotionFrame++),false,false);
	}
	if(Now-ReviewAt<3.)return;ReviewAt=Now;
	const FString Dir=FPaths::ProjectSavedDir()/TEXT("MuleReview");IFileManager::Get().MakeDirectory(*Dir,true);
	auto Shot=[&](const TCHAR* Name){if(!FParse::Param(FCommandLine::Get(),TEXT("nullrhi")))FScreenshotRequest::RequestScreenshot(Dir/FString(Name),false,false);};
	switch(ReviewPhase++)
	{
		case 0:CameraPreset(0);break;case 1:Shot(TEXT("00-mule-front.png"));break;
		case 2:CameraPreset(1);break;case 3:Shot(TEXT("01-mule-rear.png"));break;
		case 4:CameraPreset(3);break;case 5:Shot(TEXT("02-mule-scale.png"));break;
		case 6:CameraPreset(2);Action(2);break;case 7:Shot(TEXT("03-mule-walking.png"));break;
		case 8:Action(1);CameraPreset(0);Action(3);break;case 9:Shot(TEXT("04-mule-firing.png"));break;
		case 10:Action(1);Action(4);break;case 11:Shot(TEXT("05-mule-hit.png"));break;
		case 12:Action(3);Action(6);break;case 13:Shot(TEXT("06-mule-destroyed.png"));break;
		case 14:
		{
			FInfantryRewardLedger L;L.VictimTeam=1;L.Record(0,0,160,40);L.Record(1,0,40,-50);auto P=L.Settle(30,1);
			const bool Reward=P.Num()==2 && P[0].Credits==18 && P[1].Credits==12 && L.Settle(30,1).IsEmpty();
			const bool Good=Mule && Dummy && Mule->IsOut() && Dummy->Torso().Hp<Dummy->Torso().MaxHp && Mule->Tally.Shots>0 && Mule->DeathTransitions==1 && Mule->ShotsAfterDeath==0 && Mule->MaxAimErrorDeg<1.5f && Mule->MaxFootSlideCm<.5f && Mule->WalkDistanceM>2.f && Reward;
			const FString Report=FString::Printf(TEXT("{\"passed\":%s,\"actual_ballistic_damage\":%s,\"shots_after_death\":%d,\"death_transitions\":%d,\"max_firing_alignment_deg\":%.3f,\"max_foot_slide_cm\":%.3f,\"reward_80_20\":%s,\"scope\":\"stage-one offline laboratory\"}"),Good?TEXT("true"):TEXT("false"),Mule && Mule->IsOut()?TEXT("true"):TEXT("false"),Mule?Mule->ShotsAfterDeath:-1,Mule?Mule->DeathTransitions:-1,Mule?Mule->MaxAimErrorDeg:999,Mule?Mule->MaxFootSlideCm:999,Reward?TEXT("true"):TEXT("false"));
			FFileHelper::SaveStringToFile(Report,*(Dir/TEXT("results.json")));UE_LOG(LogTemp,Display,TEXT("MULE_REVIEW %s"),*Report);bTested=true;if(!FParse::Param(FCommandLine::Get(),TEXT("RDMuleKeepOpen")))FPlatformMisc::RequestExit(false);else{bAutoReview=false;ResetUnits();CameraPreset(0);}break;
		}
	}
}

void ARobotMuleLabController::BeginPlay(){Super::BeginPlay();bAutoManageActiveCameraTarget=false;bShowMouseCursor=true;FInputModeGameAndUI Mode;Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);Mode.SetHideCursorDuringCapture(false);SetInputMode(Mode);}
void ARobotMuleLabController::SetupInputComponent()
{
	Super::SetupInputComponent();InputComponent->BindKey(EKeys::LeftMouseButton,IE_Pressed,this,&ARobotMuleLabController::Click);InputComponent->BindKey(EKeys::RightMouseButton,IE_Pressed,this,&ARobotMuleLabController::OrbitOn);InputComponent->BindKey(EKeys::RightMouseButton,IE_Released,this,&ARobotMuleLabController::OrbitOff);
	InputComponent->BindAxisKey(EKeys::MouseX,this,&ARobotMuleLabController::MouseX);InputComponent->BindAxisKey(EKeys::MouseY,this,&ARobotMuleLabController::MouseY);
	InputComponent->BindKey(EKeys::MouseScrollUp,IE_Pressed,this,&ARobotMuleLabController::ZoomIn);InputComponent->BindKey(EKeys::MouseScrollDown,IE_Pressed,this,&ARobotMuleLabController::ZoomOut);
	InputComponent->BindKey(EKeys::One,IE_Pressed,this,&ARobotMuleLabController::A1);InputComponent->BindKey(EKeys::Two,IE_Pressed,this,&ARobotMuleLabController::A2);InputComponent->BindKey(EKeys::Three,IE_Pressed,this,&ARobotMuleLabController::A3);InputComponent->BindKey(EKeys::Four,IE_Pressed,this,&ARobotMuleLabController::A4);InputComponent->BindKey(EKeys::Five,IE_Pressed,this,&ARobotMuleLabController::A5);InputComponent->BindKey(EKeys::Six,IE_Pressed,this,&ARobotMuleLabController::A6);InputComponent->BindKey(EKeys::C,IE_Pressed,this,&ARobotMuleLabController::Cam);InputComponent->BindKey(EKeys::SpaceBar,IE_Pressed,this,&ARobotMuleLabController::PauseLab).bExecuteWhenPaused=true;
}
void ARobotMuleLabController::A1(){if(auto* G=GetWorld()->GetAuthGameMode<ARobotMuleLabMode>())G->Action(1);}void ARobotMuleLabController::A2(){if(auto* G=GetWorld()->GetAuthGameMode<ARobotMuleLabMode>())G->Action(2);}void ARobotMuleLabController::A3(){if(auto* G=GetWorld()->GetAuthGameMode<ARobotMuleLabMode>())G->Action(3);}void ARobotMuleLabController::A4(){if(auto* G=GetWorld()->GetAuthGameMode<ARobotMuleLabMode>())G->Action(4);}void ARobotMuleLabController::A5(){if(auto* G=GetWorld()->GetAuthGameMode<ARobotMuleLabMode>())G->Action(5);}void ARobotMuleLabController::A6(){if(auto* G=GetWorld()->GetAuthGameMode<ARobotMuleLabMode>())G->Action(6);}
void ARobotMuleLabController::Click(){float X,Y;if(GetMousePosition(X,Y))if(auto* H=Cast<ARobotMuleLabHUD>(GetHUD()))if(auto* G=GetWorld()->GetAuthGameMode<ARobotMuleLabMode>()){const int32 N=H->ButtonAt(X,Y);if(N>0)G->Action(N);}}
void ARobotMuleLabController::MouseX(float V){if(bOrbit)if(auto* G=GetWorld()->GetAuthGameMode<ARobotMuleLabMode>())G->Orbit(V,0);}void ARobotMuleLabController::MouseY(float V){if(bOrbit)if(auto* G=GetWorld()->GetAuthGameMode<ARobotMuleLabMode>())G->Orbit(0,V);}
void ARobotMuleLabController::ZoomIn(){if(auto* G=GetWorld()->GetAuthGameMode<ARobotMuleLabMode>())G->Zoom(1);}void ARobotMuleLabController::ZoomOut(){if(auto* G=GetWorld()->GetAuthGameMode<ARobotMuleLabMode>())G->Zoom(-1);}
void ARobotMuleLabController::Cam(){static int32 N=0;if(auto* G=GetWorld()->GetAuthGameMode<ARobotMuleLabMode>())G->CameraPreset((++N)%5);}void ARobotMuleLabController::PauseLab(){SetPause(!IsPaused());}

int32 ARobotMuleLabHUD::ButtonAt(float X,float Y)const{const FVector2D P(X-(Canvas?Canvas->OrgX:0),Y-(Canvas?Canvas->OrgY:0));for(int32 I=0;I<Buttons.Num();++I)if(Buttons[I].IsInside(P))return I+1;return INDEX_NONE;}
void ARobotMuleLabHUD::DrawHUD()
{
	Super::DrawHUD();auto* G=GetWorld()->GetAuthGameMode<ARobotMuleLabMode>();if(!G || !Canvas || FParse::Param(FCommandLine::Get(),TEXT("RDMuleClean")))return;
	const float W=Canvas->SizeX,H=Canvas->SizeY;DrawRect(FLinearColor(.012,.022,.03,.9),20,20,FMath::Min(740.f,W-40),110);
	DrawText(FRobotLocale::Tr(TEXT("MULE-01 / INFANTRY DEVELOPMENT LAB")),FLinearColor(.8,.88,.94),36,30,GEngine->GetMediumFont(),1.05f);
	const FString State=G->Mule?FString::Printf(TEXT("Core %.0f / %.0f   |   Shots %d   |   Hits %d   |   Target %.0f HP"),G->Mule->Torso().Hp,G->Mule->Torso().MaxHp,G->Mule->Tally.Shots,G->Mule->Tally.Hits,G->Dummy?G->Dummy->Torso().Hp:0):FString();
	DrawText(FRobotLocale::Tr(State),FLinearColor(.65,.85,.73),36,62,GEngine->GetMediumFont(),.72f);DrawText(FRobotLocale::Tr(G->Status),FLinearColor(.8,.8,.75),36,89,GEngine->GetMediumFont(),.68f);
	Buttons.Reset();const float Bw=FMath::Min(175.f,(W-60)/6),X0=(W-Bw*6-25)*.5f,Y=H-91;
	const TCHAR* Labels[]={TEXT("1  IDLE"),TEXT("2  WALK"),TEXT("3  FIRE"),TEXT("4  HIT"),TEXT("5  RESET"),TEXT("6  DESTROY")};
	for(int I=0;I<6;++I){const float X=X0+I*(Bw+5);Buttons.Add(FBox2D(FVector2D(X,Y),FVector2D(X+Bw,Y+39)));DrawRect(FLinearColor(.035,.07,.09,.95),X,Y,Bw,39);DrawText(FRobotLocale::Tr(Labels[I]),FLinearColor(.85,.9,.93),X+12,Y+10,GEngine->GetMediumFont(),.7f);}
	DrawText(FRobotLocale::Tr(TEXT("RMB drag: orbit   |   Wheel: distance   |   C: camera   |   Space: pause")),FLinearColor(.75,.8,.84),FMath::Max(20.f,W*.5f-330),H-34,GEngine->GetMediumFont(),.68f);
}
