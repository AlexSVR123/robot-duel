#include "RobotWeaponRange.h"
#include "RobotLocale.h"
#include "RobotMenuSession.h"
#include "RobotDuelHUD.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotModules.h"
#include "RobotFx.h"
#include "RobotArt.h"
#include "RobotScars.h"
#include "RobotAtmosphere.h"
#include "RobotDynamicArmor.h"
#include "RobotAIController.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/DecalComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "CanvasItem.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/Crc.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

namespace
{
	const float Angles[] = {0.f, 30.f, 60.f, 75.f};
	const FLinearColor Ink(.92f,.95f,.97f), MutedInk(.65f,.73f,.78f), Gold(1.f,.73f,.2f), Green(.38f,.88f,.59f);
	FActorSpawnParameters SpawnParams() { FActorSpawnParameters P; P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn; return P; }
	void HideModel(ARobotPawn* R)
	{
		if (auto* C=R->GetController()) { C->SetActorTickEnabled(false); C->UnPossess(); }
		TArray<UPrimitiveComponent*> Meshes; R->GetComponents(Meshes);
		for(auto* M:Meshes) { M->SetVisibility(false); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
		if(auto* M=URobotModuleComponent::Of(R))
		{
			M->SetComponentTickEnabled(false);
			for(ARobotDrone* D:M->Drones)if(IsValid(D))D->Destroy();
			M->Drones.Reset();
		}
		R->SuperId.Reset();
	}
	void FitMesh(UStaticMeshComponent* M, const FVector& At, const FQuat& Rot, const FVector& SizeCm)
	{
		if(!M || !M->GetStaticMesh()) return;
		const FBoxSphereBounds B=M->GetStaticMesh()->GetBounds();
		const FVector S=SizeCm / (B.BoxExtent*2.f).ComponentMax(FVector(.001f));
		M->SetWorldTransform(FTransform(Rot,At-Rot.RotateVector(B.Origin*S),S));
	}
	FString JoinIds(const TArray<FString>& Ids) { return FString::Join(Ids,TEXT("+")); }
}

void ARobotRangePlate::BuildPlate(const FVector& Centre, float Angle)
{
	FRobotLoadout L; L.Weapons.Add(TEXT("armL"),TEXT("mg"));
	InitRobot(1,L,FItemStateFn(),TEXT("Steel armour fixture")); HideModel(this);
	SetActorLocation(Centre); SetActorRotation(FRotator::ZeroRotator); TorsoPivot->SetWorldLocation(Centre);
	Weapons.Reset(); Tiles.Reset();
	for(auto& P:Parts) { P.Value.bDetached=P.Key!=TEXT("torso"); P.Value.Meshes.Reset(); }
	auto& Core=Torso(); Core.Hp=Core.MaxHp=2000.f; Core.Armor=12.f; Core.bDetached=false;
	const FQuat Q=FRotator(0.f,-90.f+Angle,0.f).Quaternion(); const FVector N=Q.GetForwardVector();
	Backer=AddBox(GetRootComponent(),FVector::ZeroVector,FVector(1.f),FLinearColor(.20f,.23f,.25f),TEXT("torso"));
	FitMesh(Backer,Centre-N*24.f,Q,FVector(16.f,280.f,240.f));
	Backer->ComponentTags.Add(TEXT("Metal")); Core.Aim=Backer;
	Plate=AddRobotMesh(TEXT("SM_BastionPlate"),GetRootComponent(),FVector::ZeroVector,FVector(1.f),FLinearColor(.42f,.45f,.47f),TEXT("torso"),0,FRotator::ZeroRotator,true);
	if(!Plate) Plate=AddShape(FRobotShapes::Cube(),GetRootComponent(),FVector::ZeroVector,FVector(1.f),FLinearColor(.42f,.45f,.47f),TEXT("torso"),0);
	FitMesh(Plate,Centre,Q,FVector(8.f,260.f,220.f)); Plate->ComponentTags.Add(TEXT("Metal"));
	FArmorTile T; T.Zone=TEXT("torso"); T.Mesh=Plate; T.Hp=T.MaxHp=200.f; T.Armor=20.f; T.Ric=.35f;
	T.Base=FLinearColor(.42f,.45f,.47f); T.RestTransform=Plate->GetRelativeTransform(); T.bHasRestTransform=true; T.bFront=true; Tiles.Add(T);
	PilotHp=PilotMax=10000.f; Stats.Mass=80.f; bSafe=false;
	// Only burn evolution runs: the bolted fixture does not walk away under blast momentum.
}
void ARobotRangePlate::Tick(float Dt) { TickBurns(Dt); Vel=FVector::ZeroVector; }

void ARobotRangeEmitter::BuildEmitter(const FVector& Origin, const FVector& Aim, const TArray<FString>& Ids)
{
	FRobotLoadout L; L.Reactor=TEXT("heavy"); L.Weapons.Add(TEXT("armL"),TEXT("mg")); L.Weapons.Add(TEXT("armR"),TEXT("laser")); L.Weapons.Add(TEXT("shoulderR"),TEXT("rockets"));
	InitRobot(0,L,FItemStateFn(),TEXT("Bench emitter")); HideModel(this); SetActorHiddenInGame(true);
	SetActorLocation(Origin); HullYaw=TorsoYaw=PI*.5f; AimYawErr=0.f;
	const auto Templates=Weapons; Weapons.Reset();
	for(int32 I=0;I<Ids.Num() && I<Templates.Num();++I)
	{
		FRobotWeapon W=Templates[I]; W.Fit.Id=Ids[I]; W.Fit.Def=URobotDuelDataSubsystem::D(this).Weapons.FindChecked(Ids[I]);
		W.Fit.Damage=W.Fit.Def.Damage; W.Fit.Pen=W.Fit.Def.Pen; W.Fit.Mult=1.f; W.Fit.Level=W.Fit.Grade=0;
		W.Cd=0.f; W.RecoveryLeft=W.LocalHeat=0.f; W.SalvoLeft=0; W.LastShot=-9.f; W.bThermalLocked=false;
		auto* Mount=NewObject<USceneComponent>(this); Mount->SetupAttachment(GetRootComponent()); Mount->RegisterComponent();
		auto* Muzzle=NewObject<USceneComponent>(this); Muzzle->SetupAttachment(Mount); Muzzle->RegisterComponent();
		Muzzle->SetWorldLocation(Origin+FVector((I-Ids.Num()*.5f+.5f)*12.f,0,0)); W.Muzzle=Muzzle;
		Weapons.Add(W);
	}
	Input.bHasAim=true; Input.Aim=Aim; bSafe=false;
}
void ARobotRangeEmitter::Tick(float Dt)
{
	Vel=FVector::ZeroVector;
	// The bench has no animated robot servos. Align its physical barrel too:
	// native Fire follows that barrel, not a separate invisible aim vector.
	for(const FRobotWeapon& W:Weapons)if(W.Muzzle)if(auto* Mount=W.Muzzle->GetAttachParent())
	{
		const FVector O=W.Muzzle->GetComponentLocation();
		FVector Aim=Input.Aim, Solved;float Flight=0.f;
		if(!(W.Fit.Def.Kind==TEXT("rocket") && W.Fit.Def.bGuided))
			if(ARobotAIController::SolveIntercept(O,Aim,FVector::ZeroVector,W.Fit.Def,0.f,Solved,Flight))Aim=Solved;
		Mount->SetWorldRotation((Aim-O).Rotation());
		W.Muzzle->SetWorldLocation(O); // retain the configured parallel/crossfire origin
	}
	UpdateWeapons(Dt); Vel=FVector::ZeroVector;
}

ARobotWeaponRange::ARobotWeaponRange()
{
	PrimaryActorTick.bCanEverTick=true; PrimaryActorTick.bTickEvenWhenPaused=true;
	RootComponent=CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}
ARobotWeaponRange* ARobotWeaponRange::Find(const UObject* W)
{
	if(!W || !W->GetWorld()) return nullptr;
	for(TActorIterator<ARobotWeaponRange> It(W->GetWorld());It;++It) if(!It->IsActorBeingDestroyed())return *It;
	return nullptr;
}
ARobotWeaponRange* ARobotWeaponRange::Open(UWorld* W,const TArray<FString>& Args)
{
	if(!W || W->GetNetMode()!=NM_Standalone) return nullptr;
	RobotCoreDemo::Close(W);
	if(auto* Old=Find(W)) Old->Destroy();
	auto* G=W->GetAuthGameMode<ARobotDuelGameMode>(); if(!G)return nullptr;
	RobotMenuSession::Begin(G);
	G->Mode=ERobotMatchMode::Watch; G->bLargeMap=false; G->EnterMenu(); G->State=ERobotMatchState::Fight; G->SetSimulationSpeed(1.f);
	for(ARobotPawn* R:G->Robots) if(R) {HideModel(R);R->bSafe=true;R->SetActorTickEnabled(false);R->SetActorHiddenInGame(true);R->SetActorLocation(FVector(0,12000,1000));}
	URobotCombatSubsystem::Get(W)->bFighting=true; G->SetWatchCam(ERobotWatchCam::Free);
	auto* Lab=W->SpawnActor<ARobotWeaponRange>(StaticClass(),FTransform::Identity,SpawnParams());
	URobotDuelDataSubsystem::D(W).Weapons.GetKeys(Lab->WeaponIds); Lab->WeaponIds.Sort();
	if(Args.Contains(TEXT("anglecheck")))Lab->WeaponIds={TEXT("autocannon"),TEXT("gauss"),TEXT("mg"),TEXT("plasmaL")};
	if(Args.Contains(TEXT("directioncheck")))Lab->WeaponIds={TEXT("autocannon"),TEXT("railgun")};
	Lab->Current.Weapon=FMath::Max(0,Lab->WeaponIds.IndexOfByKey(TEXT("plasmaL")));
	Lab->bDynamic=Args.Contains(TEXT("dynamic"));
	if(Lab->bDynamic){Lab->Current.Weapon=FMath::Max(0,Lab->WeaponIds.IndexOfByKey(TEXT("mg")));Lab->Current.Mode=0;}
	Lab->bCapture=Args.Contains(TEXT("capture")); Lab->bQuit=Args.Contains(TEXT("quit"));
	const FString Folder=Lab->bDynamic?TEXT("dynamic"):Args.Contains(TEXT("directioncheck"))?TEXT("direction-check"):Args.Contains(TEXT("anglecheck"))?TEXT("angle-check"):(!Lab->bCapture && !Lab->bQuit?TEXT("interactive"):TEXT("latest"));
	Lab->Directory=FPaths::ProjectSavedDir()/TEXT("WeaponRange")/Folder; IFileManager::Get().MakeDirectory(*Lab->Directory,true);
	Lab->BuildRoom();
	for(const FString& A:Args)
	{
		for(int32 I=0;I<Lab->WeaponIds.Num();++I)if(Lab->WeaponIds[I].Equals(A,ESearchCase::IgnoreCase))Lab->Current.Weapon=I;
		for(int32 I=0;I<4;++I)if(A==FString::FromInt(int32(Angles[I])))Lab->Current.Angle=I;
	}
	if(Args.Contains(TEXT("single")))Lab->Current.Mode=0;
	if(Args.Contains(TEXT("mixed")))Lab->Current.Mode=2;
	Lab->ResetPlate(); Lab->CameraView(Args.Contains(TEXT("detail"))?4:1);
	UE_LOG(LogTemp,Display,TEXT("WEAPON_RANGE opened: %d weapon definitions; real native firing, collision, armour, heat and FX; MK1 common, 8m, plate200/armour20/backer2000"),Lab->WeaponIds.Num());
	if(Args.Contains(TEXT("suite")) || Args.Contains(TEXT("all")) || Args.Contains(TEXT("anglecheck")) || Args.Contains(TEXT("directioncheck")))Lab->StartSuite();
	else if(Lab->bCapture || Lab->bQuit)Lab->Started=W->GetTimeSeconds()+.8f;
	RobotMenuSession::Arm(G);
	return Lab;
}
UStaticMeshComponent* ARobotWeaponRange::Box(const FVector& At,const FVector& Size,const FLinearColor& Color,float Metal)
{
	auto* A=GetWorld()->SpawnActor<AActor>(); Room.Add(A);
	auto* M=NewObject<UStaticMeshComponent>(A); A->SetRootComponent(M); A->AddInstanceComponent(M);
	M->SetStaticMesh(FRobotShapes::Cube()); M->SetMobility(EComponentMobility::Movable);
	M->SetMaterial(0,FRobotArt::Surface(A,FRobotSurface(Color,Metal,.65f)));
	M->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics); M->SetCollisionObjectType(ECC_WorldStatic); M->SetCollisionResponseToAllChannels(ECR_Block); M->ComponentTags.Add(TEXT("Metal"));
	M->RegisterComponent(); M->SetWorldLocation(At); M->SetWorldScale3D(Size); return M;
}
void ARobotWeaponRange::BuildRoom()
{
	Box(Centre+FVector(0,0,-275),FVector(30,28,.3f),FLinearColor(.12f,.14f,.16f));
	Box(Centre+FVector(0,700,90),FVector(22,.2f,9),FLinearColor(.12f,.14f,.16f));
	// A central turntable supports the same plate at every incidence angle.
	Box(Centre+FVector(0,0,-190),FVector(.30f,.30f,1.4f),FLinearColor(.12f,.14f,.15f),.75f);
	Box(Centre+FVector(0,0,-125),FVector(1.f,1.f,.10f),FLinearColor(.17f,.20f,.22f),.8f);
	Box(Centre+FVector(0,0,-252),FVector(1.3f,1.3f,.16f),FLinearColor(.14f,.16f,.18f),.8f);
	for(const FVector& P:{FVector(-450,-500,650),FVector(450,250,600)})
	{
		auto* A=GetWorld()->SpawnActor<AActor>();Room.Add(A);auto* L=NewObject<UPointLightComponent>(A);A->SetRootComponent(L);
		L->SetIntensityUnits(ELightUnits::Candelas);L->SetIntensity(2200.f);L->SetSourceRadius(100.f);L->SetAttenuationRadius(2600.f);L->SetCastShadows(false);L->RegisterComponent();L->SetWorldLocation(Centre+P);
	}
	Camera=GetWorld()->GetAuthGameMode<ARobotDuelGameMode>()->FreeInspectionCamera();
	if(Camera){Camera->GetCameraComponent()->SetFieldOfView(48.f);Camera->GetCameraComponent()->PostProcessSettings.bOverride_MotionBlurAmount=true;Camera->GetCameraComponent()->PostProcessSettings.MotionBlurAmount=0.f;}
}
TArray<FString> ARobotWeaponRange::SelectedIds()const
{
	if(Current.Mode!=2)return {WeaponIds[Current.Weapon]};
	if(Current.Combo==0)return {TEXT("mg"),TEXT("autocannon"),TEXT("railgun")};
	if(Current.Combo==1)return {TEXT("laser"),TEXT("plasmaL"),TEXT("cwLaser")};
	if(Current.Combo==3)return {TEXT("mg"),TEXT("railgun"),TEXT("plasmaH")};
	return {TEXT("autocannon"),TEXT("rockets"),TEXT("plasmaH")};
}
FString ARobotWeaponRange::CaseName()const
{
	return FString::Printf(TEXT("%s_a%02d_%s"),Current.Mode==2?*FString::Printf(TEXT("combo%d"),Current.Combo):*WeaponIds[Current.Weapon],int32(Angles[Current.Angle]),Current.Mode==0?TEXT("single"):Current.Mode==2?TEXT("mixed"):TEXT("burst"));
}
FString ARobotWeaponRange::Label()const
{
	if(Current.Mode==2)return Current.Combo==0?TEXT("Combined: kinetic"):Current.Combo==1?TEXT("Combined: thermal"):Current.Combo==3?TEXT("Crossfire: -45 / 0 / +45 deg"):TEXT("Combined: mixed impact");
	return URobotDuelDataSubsystem::D(this).Weapons.FindChecked(WeaponIds[Current.Weapon]).Name;
}
void ARobotWeaponRange::CleanFlight()
{
	for(TActorIterator<ARobotProjectile> It(GetWorld());It;++It)It->Destroy();
	TArray<AActor*> Debris;for(TActorIterator<AActor> It(GetWorld());It;++It)if(It->ActorHasTag(TEXT("RobotDamageDebris")))Debris.Add(*It);
	for(auto* A:Debris)A->Destroy();
	if(auto* F=ARobotFxHost::Get(this))F->Clear();
	if(auto* A=URobotAtmosphereSubsystem::Get(this))A->Clear();
	if(auto* S=ARobotScars::Find(this))S->Clear();
}
void ARobotWeaponRange::ResetPlate()
{
	CancelManualFire();
	CleanFlight();if(Target)Target->Destroy();if(Source)Source->Destroy();
	Target=GetWorld()->SpawnActor<ARobotRangePlate>(ARobotRangePlate::StaticClass(),FTransform::Identity,SpawnParams());Target->BuildPlate(Centre,Angles[Current.Angle]);
	if(bDynamic)
	{
		Target->Plate->SetVisibility(false);Target->Plate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Target->DynamicPlate=URobotDynamicArmor::Create(Target,Centre,FRotator(0.f,-90.f+Angles[Current.Angle],0.f).Quaternion());
	}
	Source=GetWorld()->SpawnActor<ARobotRangeEmitter>(ARobotRangeEmitter::StaticClass(),FTransform::Identity,SpawnParams());Source->BuildEmitter(ShotOrigin,Centre,SelectedIds());
	if(Current.Mode==2 && Current.Combo==3)
		for(int32 I=0;I<Source->Weapons.Num();++I)
		{
			const float A=FMath::DegreesToRadians(-45.f+45.f*I);
			Source->Weapons[I].Muzzle->SetWorldLocation(Centre+FVector(FMath::Sin(A),-FMath::Cos(A),0.f)*800.f);
		}
	Source->AimTarget.Robot=Target;Source->AimTarget.Key=TEXT("torso");
	bRunning=false;bFinished=false;Started=0.f;bImpactCaptured=false;FirstContact=-1.f;LastPlateDamage=LastBodyDamage=0.f;
	Status=bDynamic?TEXT("Dynamic solid: MG / autocannon / railgun / gauss. Repeated shots remove real metal."):TEXT("Clean steel fixture. Space fires; arrows select weapon / angle.");
}
void ARobotWeaponRange::ApplyCase(const FRobotRangeCase& Case){Current=Case;ResetPlate();}
void ARobotWeaponRange::CancelManualFire()
{
	bManualTrigger=bManualQueued=false;ManualFirstShotAt=-1.f;
	if(Source)Source->Input.bFireL=Source->Input.bFireR=Source->Input.bFireS=false;
}
FRobotDisplay ARobotWeaponRange::ManualFireStatus() const
{
	if(!Source)return FRobotDisplay(Status);
	float Cooldown=0.f;bool Hot=Source->bOverheated;
	for(const auto& W:Source->Weapons){Cooldown=FMath::Max(Cooldown,FMath::Max(W.Cd,W.RecoveryLeft));Hot|=W.bThermalLocked;}
	const auto* G=GetWorld()->GetAuthGameMode<ARobotDuelGameMode>();
	const float RealCooldown=Cooldown/FMath::Max(.1f,G?G->SimulationSpeed:1.f);
	// Each English sentence is its own literal, so the catalog has one entry per
	// variant and the queued tail is never glued onto a translated sentence.
	if(bManualTrigger && ManualFirstShotAt<0.f)
	{
		if(Hot)return FRobotDisplay(bManualQueued?TEXT("Shot queued | weapon cooling | next trigger queued"):TEXT("Shot queued | weapon cooling"));
		return bManualQueued?FRobotLocale::Format(TEXT("Shot queued | cooldown %.1f s at this speed | next trigger queued"),RealCooldown)
			:FRobotLocale::Format(TEXT("Shot queued | cooldown %.1f s at this speed"),RealCooldown);
	}
	if(bManualTrigger)return FRobotDisplay(bManualQueued?TEXT("Burst firing | next trigger queued"):TEXT("Burst firing"));
	if(Hot)return FRobotLocale::Format(TEXT("Cooling | %d rounds fired | Fire queues a shot"),Source->Tally.Shots);
	if(Cooldown>0.f)return FRobotLocale::Format(TEXT("Cooldown %.1f s at this speed | %d rounds fired | Fire queues a shot"),RealCooldown,Source->Tally.Shots);
	return FRobotLocale::Format(TEXT("Ready | %d rounds fired"),Source->Tally.Shots);
}
void ARobotWeaponRange::TickManualFire(float Now)
{
	if(!bManualTrigger || !Source)return;
	if(ManualFirstShotAt<0.f && Source->Tally.Shots>ManualStartShots)
	{
		ManualFirstShotAt=Now;
		UE_LOG(LogTemp,Display,TEXT("RANGE_MANUAL emitted shots=%d sim_time=%.4f"),Source->Tally.Shots,Now);
	}
	// Keep the trigger down until a real native shot is emitted. A short pulse
	// during reload used to expire without firing, especially in slow motion.
	if(ManualFirstShotAt>=0.f && (Current.Mode==0 || Now-ManualFirstShotAt>=FireDuration))
	{
		Source->Input.bFireL=Source->Input.bFireR=Source->Input.bFireS=false;bManualTrigger=false;
		if(bManualQueued){bManualQueued=false;Fire();}
	}
}
void ARobotWeaponRange::Fire()
{
	if(!Target || !Source)return;
	if(bDynamic)for(const FString& Id:SelectedIds())if(!URobotDynamicArmor::Supported(Id)){Status=TEXT("Dynamic prototype supports MG, autocannon, railgun and gauss. Select one of these.");return;}
	if(auto* G=GetWorld()->GetAuthGameMode<ARobotDuelGameMode>())if(G->IsSimulationPaused())G->ToggleSimulationPause();
	if(!bSuite && !bCapture && !bQuit)
	{
		if(bManualTrigger){bManualQueued=true;UE_LOG(LogTemp,Display,TEXT("RANGE_MANUAL next trigger queued"));return;}
		ManualStartShots=Source->Tally.Shots;ManualFirstShotAt=-1.f;bManualTrigger=true;
		FireDuration=Current.Mode==0?0.f:.65f;
		for(const auto& Id:SelectedIds())if(URobotDuelDataSubsystem::D(this).Weapons.FindChecked(Id).bHold && Current.Mode!=0)FireDuration=1.4f;
		Source->Input.bFireL=Source->Input.bFireR=Source->Input.bFireS=true;
		Status=TEXT("Manual firing");
		UE_LOG(LogTemp,Display,TEXT("RANGE_MANUAL accepted ids=%s shots_before=%d sim_time=%.4f"),*JoinIds(SelectedIds()),ManualStartShots,GetWorld()->GetTimeSeconds());
		return;
	}
	if(bRunning)return;
	FMath::RandInit(17171+FCrc::StrCrc32(*JoinIds(SelectedIds()))%100000);
	Started=GetWorld()->GetTimeSeconds();FirstContact=-1.f;bImpactCaptured=false;bRunning=true;bFinished=false;
	PlateBefore=Target->Tiles[0].Hp;BodyBefore=Target->Torso().Hp;Source->Tally=FRobotTally();Target->Tally.Rics=0;
	FireDuration=Current.Mode==0?.04f:.65f;
	for(const auto& Id:SelectedIds())if(URobotDuelDataSubsystem::D(this).Weapons.FindChecked(Id).bHold && Current.Mode!=0)FireDuration=1.4f;
	FinishAt=FireDuration+2.4f;AdvanceAt=-1.f;
	Source->Input.bFireL=Source->Input.bFireR=Source->Input.bFireS=true;
	Status=TEXT("Firing native weapon(s)...");
	UE_LOG(LogTemp,Display,TEXT("WEAPON_RANGE case=%s ids=%s nominal_angle=%.0f trigger=%.2fs"),*CaseName(),*JoinIds(SelectedIds()),Angles[Current.Angle],FireDuration);
}
void ARobotWeaponRange::StartSuite()
{
	CancelManualFire();
	Suite.Reset();Rows.Reset();Completed=MissingContact=0;
	for(int32 I=0;I<WeaponIds.Num();++I)if(!bDynamic || URobotDynamicArmor::Supported(WeaponIds[I]))for(int32 A=0;A<4;++A)Suite.Add({I,A,1,0});
	if(!Directory.EndsWith(TEXT("direction-check")))for(int32 I=0;I<(bDynamic?1:4);++I)for(int32 A=0;A<4;++A)Suite.Add({0,A,2,I});
	bSuite=true;SuiteIndex=0;
	GetWorld()->GetAuthGameMode<ARobotDuelGameMode>()->SetSimulationSpeed(1.f);
	ApplyCase(Suite[0]);Started=GetWorld()->GetTimeSeconds()+.8f;
}
void ARobotWeaponRange::Capture(const FString& Phase)
{
	if(!bCapture)return;
	FScreenshotRequest::RequestScreenshot(Directory/(CaseName()+TEXT("_")+Phase+TEXT(".png")),true,false);
}
void ARobotWeaponRange::SaveResults()
{
	const FString Header=TEXT("case,weapon_ids,mode,angle_deg,range_m,plate_before,plate_after,structure_damage,rounds_launched,hits,ricochets,impact_marks,burns,first_contact_s,contact,impact_image,after_image,mark_aspect,trigger_s\n");
	FFileHelper::SaveStringToFile(Header+FString::Join(Rows,TEXT("\n"))+TEXT("\n"),*(Directory/TEXT("results.csv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
}
void ARobotWeaponRange::FinishCase()
{
	LastPlateDamage=PlateBefore-Target->Tiles[0].Hp;LastBodyDamage=BodyBefore-Target->Torso().Hp;
	const bool Contact=FirstContact>=0.f; if(!Contact)++MissingContact;++Completed;
	float MaxAspect=1.f;TArray<UDecalComponent*> Marks;Target->GetComponents(Marks);
	for(const auto* M:Marks)if(M && M->IsVisible())MaxAspect=FMath::Max(MaxAspect,float(M->DecalSize.Y/FMath::Max(.01,M->DecalSize.Z)));
	Rows.Add(FString::Printf(TEXT("%s,%s,%s,%.0f,8,%.3f,%.3f,%.3f,%d,%d,%d,%d,%d,%.4f,%s,%s_Impact.png,%s_After.png,%.4f,%.3f"),*CaseName(),*JoinIds(SelectedIds()),Current.Mode==2?TEXT("mixed"):Current.Mode==0?TEXT("single"):TEXT("burst"),Angles[Current.Angle],PlateBefore,Target->Tiles[0].Hp,LastBodyDamage,Source->Tally.Shots,Source->Tally.Hits,Target->Tally.Rics,Target->DamageMarkCount(),Target->Burns.Num(),FirstContact,Contact?TEXT("yes"):TEXT("no"),*CaseName(),*CaseName(),MaxAspect,FireDuration));
	SaveResults();Capture(TEXT("After"));
	UE_LOG(LogTemp,Display,TEXT("WEAPON_RANGE_RESULT %s shots=%d hits=%d rics=%d plate_damage=%.2f structure_damage=%.2f marks=%d contact=%s"),*CaseName(),Source->Tally.Shots,Source->Tally.Hits,Target->Tally.Rics,LastPlateDamage,LastBodyDamage,Target->DamageMarkCount(),Contact?TEXT("yes"):TEXT("no"));
	// Status stays English source; Tr applies the catalog template when it is drawn.
	bRunning=false;Status=FRobotLocale::Source(TEXT("Recorded: plate -%.1f | structure -%.1f | %d rounds | mark aspect %.2fx"),LastPlateDamage,LastBodyDamage,Source->Tally.Shots,MaxAspect);
	AdvanceAt=GetWorld()->GetTimeSeconds()+.25f;
}
void ARobotWeaponRange::Tick(float Dt)
{
	if(GetWorld()->IsPaused() || !Target || !Source)return;
	const float Now=GetWorld()->GetTimeSeconds();
	TickManualFire(Now);
	// Give newly registered geometry/materials a rendered frame before starting the
	// timed trigger. Asset setup hitches must not shorten an automatic burst.
	if(!bRunning && !bFinished && Started>0.f && AdvanceAt<0.f)
	{
#if WITH_EDITOR
		if(GShaderCompilingManager && GShaderCompilingManager->IsCompiling())return;
#endif
		if(Now>=Started)Fire();
		return;
	}
	if(bRunning)
	{
		const float Age=Now-Started;
		if(Age>=FireDuration || (Current.Mode==0 && Source->Tally.Shots>0))Source->Input.bFireL=Source->Input.bFireR=Source->Input.bFireS=false;
		const bool Contact=Target->Torso().ImpactTime>=Started && (Source->Tally.Hits>0 || Target->Tally.Rics>0);
		if(Contact && FirstContact<0.f)FirstContact=Age;
		if(FirstContact>=0.f && !bImpactCaptured && Age>=FirstContact+.065f){Capture(TEXT("Impact"));bImpactCaptured=true;}
		if(Age>=FinishAt)FinishCase();
	}
	else if(AdvanceAt>=0.f && Now>=AdvanceAt)
	{
		AdvanceAt=-1.f;
		if(bSuite && ++SuiteIndex<Suite.Num()){ApplyCase(Suite[SuiteIndex]);Started=Now+.25f;}
		else
		{
			bSuite=false;bFinished=true;
			UE_LOG(LogTemp,Display,TEXT("WEAPON_RANGE_COMPLETE weapons=%d cases=%d missing_contact=%d csv=%s"),WeaponIds.Num(),Completed,MissingContact,*(Directory/TEXT("results.csv")));
			if(bQuit)FPlatformMisc::RequestExit(false);
		}
	}
}
void ARobotWeaponRange::CameraView(int32 Index)
{
	View=Index;bFreeCamera=Index==3;
	if(!Camera)return;
	if(Index==0){CameraYaw=-90.f;CameraPitch=8.f;CameraDistance=1050.f;}
	if(Index==1){CameraYaw=-64.f;CameraPitch=14.f;CameraDistance=1150.f;}
	if(Index==2){CameraYaw=-28.f;CameraPitch=9.f;CameraDistance=1050.f;}
	if(Index==4){CameraYaw=-64.f;CameraPitch=6.f;CameraDistance=500.f;}
	if(!bFreeCamera){const FVector D=FRotator(CameraPitch,CameraYaw,0).Vector();const FVector Eye=Centre+D*CameraDistance;Camera->SetActorLocationAndRotation(Eye,(Centre-Eye).Rotation());}
}
void ARobotWeaponRange::Action(const FString& Name,int32 Arg)
{
	auto* G=GetWorld()->GetAuthGameMode<ARobotDuelGameMode>();
	if(Name==TEXT("exit")){Destroy();G->EnterMenu();return;}
	if(Name==TEXT("pause")){G->ToggleSimulationPause();return;}
	if(Name==TEXT("speed")){G->SetSimulationSpeed(Arg==0?.1f:Arg==1?.25f:1.f);return;}
	if(Name==TEXT("camera")){CameraView(Arg);return;}
	if(Name==TEXT("dynamic")){bDynamic=!bDynamic;bSuite=bCapture=bQuit=false;AdvanceAt=-1.f;Current.Mode=0;Current.Weapon=FMath::Max(0,WeaponIds.IndexOfByKey(TEXT("mg")));ResetPlate();return;}
	if(Name==TEXT("fire"))
	{
		if(bSuite || bCapture || bQuit){bSuite=bCapture=bQuit=bRunning=false;Started=0.f;AdvanceAt=-1.f;CancelManualFire();}
		Fire();return;
	}
	if(Name==TEXT("suite")){bCapture=true;StartSuite();return;}
	if(Name==TEXT("robot"))
	{
		const FString Id=SelectedIds()[0];
		RobotCoreDemo::Open(GetWorld(),{Id});
		return;
	}
	if(Name==TEXT("weapon")){if(Current.Mode==2)Current.Combo=(Current.Combo+Arg+4)%4;else Current.Weapon=(Current.Weapon+Arg+WeaponIds.Num())%WeaponIds.Num();}
	if(Name==TEXT("angle"))Current.Angle=Arg;
	if(Name==TEXT("mode"))Current.Mode=Arg;
	bSuite=bCapture=bQuit=false;AdvanceAt=-1.f;CancelManualFire();
	if(bDynamic && Target && (Name==TEXT("weapon") || Name==TEXT("mode")))
	{
		// Sequential mixed-weapon inspection must keep the existing cavity and
		// resistance. Only Clean or changing the test angle fits a new plate.
		for(TActorIterator<ARobotProjectile> It(GetWorld());It;++It)It->Destroy();
		if(Source)Source->Destroy();Source=GetWorld()->SpawnActor<ARobotRangeEmitter>(ARobotRangeEmitter::StaticClass(),FTransform::Identity,SpawnParams());
		Source->BuildEmitter(ShotOrigin,Centre,SelectedIds());Source->AimTarget.Robot=Target;Source->AimTarget.Key=TEXT("torso");
		bRunning=false;bFinished=false;Started=0;FirstContact=-1;bImpactCaptured=false;
		Status=TEXT("Weapon changed; damaged solid retained. Space fires; R fits a clean plate.");return;
	}
	ResetPlate();
}
void ARobotWeaponRange::HandleInput(APlayerController* PC,float RealDt)
{
	if(PC->WasInputKeyJustPressed(EKeys::Tab)){Action(TEXT("exit"));return;}
	if(PC->WasInputKeyJustPressed(EKeys::P))Action(TEXT("pause"));
	if(PC->WasInputKeyJustPressed(EKeys::SpaceBar) || PC->WasInputKeyJustPressed(EKeys::Enter))Action(TEXT("fire"));
	if(PC->WasInputKeyJustPressed(EKeys::R))Action(TEXT("reset"));
	if(PC->WasInputKeyJustPressed(EKeys::Left))Action(TEXT("weapon"),-1);
	if(PC->WasInputKeyJustPressed(EKeys::Right))Action(TEXT("weapon"),1);
	if(PC->WasInputKeyJustPressed(EKeys::Up))Action(TEXT("angle"),(Current.Angle+1)%4);
	if(PC->WasInputKeyJustPressed(EKeys::Down))Action(TEXT("angle"),(Current.Angle+3)%4);
	if(PC->WasInputKeyJustPressed(EKeys::LeftMouseButton))
	{
		FVector2D Mouse;
		if(const auto* Hud=Cast<ARobotDuelHUD>(PC->GetHUD());Hud && Hud->CanvasMousePosition(Mouse))
			for(const auto& B:Buttons)if(B.Box.IsInside(Mouse)){const FString N=B.Action;const int32 A=B.Arg;Action(N,A);break;}
	}
	if(!Camera)return;
	float Mx=0,My=0;PC->GetInputMouseDelta(Mx,My);
	const bool ZoomIn=PC->WasInputKeyJustPressed(EKeys::MouseScrollUp),ZoomOut=PC->WasInputKeyJustPressed(EKeys::MouseScrollDown);
	if(!bFreeCamera && (ZoomIn || ZoomOut))
	{
		CameraDistance=FMath::Clamp(CameraDistance*(ZoomIn?.9f:1.1f),250.f,3000.f);
		const FVector Eye=Centre+FRotator(CameraPitch,CameraYaw,0).Vector()*CameraDistance;Camera->SetActorLocationAndRotation(Eye,(Centre-Eye).Rotation());
	}
	if(PC->IsInputKeyDown(EKeys::RightMouseButton))
	{
		if(bFreeCamera){auto R=Camera->GetActorRotation();R.Yaw+=Mx*.2f;R.Pitch=FMath::Clamp(R.Pitch+My*.2f,-85.f,85.f);Camera->SetActorRotation(R);}
		else {CameraYaw+=Mx*.2f;CameraPitch=FMath::Clamp(CameraPitch-My*.2f,-5.f,70.f);const FVector Eye=Centre+FRotator(CameraPitch,CameraYaw,0).Vector()*CameraDistance;Camera->SetActorLocationAndRotation(Eye,(Centre-Eye).Rotation());}
	}
	if(bFreeCamera)
	{
		FVector Move=Camera->GetActorForwardVector()*float(PC->IsInputKeyDown(EKeys::W)-PC->IsInputKeyDown(EKeys::S))+Camera->GetActorRightVector()*float(PC->IsInputKeyDown(EKeys::D)-PC->IsInputKeyDown(EKeys::A))+FVector::UpVector*float(PC->IsInputKeyDown(EKeys::E)-PC->IsInputKeyDown(EKeys::Q));
		Camera->AddActorWorldOffset(Move.GetClampedToMaxSize(1.f)*700.f*FMath::Min(RealDt,.1f));
	}
}
void ARobotWeaponRange::Draw(UCanvas* C,APlayerController* PC)
{
	if(!C || !PC)return;Buttons.Reset();const float S=FMath::Clamp(C->ClipX/1280.f,.7f,1.6f),W=C->ClipX;
	auto Rect=[&](float X,float Y,float A,float B,const FLinearColor& Col){FCanvasTileItem T(FVector2D(X,Y),FVector2D(A,B),Col);T.BlendMode=SE_BLEND_Translucent;C->DrawItem(T);};
	float FontW=0.f,FontH=0.f; C->StrLen(GEngine->GetMediumFont(),TEXT("Ag"),FontW,FontH);
	const float FontScale=20.f*S/FMath::Max(1.f,FontH);
	auto WidthOf=[&](const FString& Drawn,float Size)->float
	{
		float XL=0.f,YL=0.f;C->StrLen(GEngine->GetMediumFont(),Drawn,XL,YL);return XL*FontScale*Size;
	};
	// Short captions exist only for these lab buttons. The catalog values of
	// the same English words stay unchanged for every other screen.
	auto Shown=[&](const FString& V)->FString
	{
		if(FRobotLocale::IsRussian())
		{
			if(V==TEXT("Single"))return FRobotLocale::Tr(TEXT("Lab single"));
			if(V==TEXT("Combined"))return FRobotLocale::Tr(TEXT("Lab combined"));
			if(V==TEXT("Run all + save"))return FRobotLocale::Tr(TEXT("Lab run"));
			if(V==TEXT("Free look"))return FRobotLocale::Tr(TEXT("Lab free look"));
			if(V==TEXT("Oblique"))return FRobotLocale::Tr(TEXT("Lab oblique"));
			if(V==TEXT("Fire [Space]"))return FRobotLocale::Tr(TEXT("Lab fire"));
			if(V==TEXT("Next queued"))return FRobotLocale::Tr(TEXT("Lab next"));
			if(V==TEXT("Shot queued"))return FRobotLocale::Tr(TEXT("Lab shot"));
			if(V==TEXT("Burst firing"))return FRobotLocale::Tr(TEXT("Lab burst"));
			if(V==TEXT("Resume [P]"))return FRobotLocale::Tr(TEXT("Lab resume"));
		}
		return FRobotLocale::Tr(V);
	};
	// English source is translated here; text from FRobotLocale::Format is already display text.
	auto Text=[&](const FRobotDisplay& V,float X,float Y,const FLinearColor& Col,float Size=1.f,float MaxW=0.f)
	{
		const FString Drawn=FRobotLocale::Shown(V);
		float Use=Size;
		if(MaxW>0.f)
		{
			const float Tw=WidthOf(Drawn,Size);
			if(Tw>MaxW && Tw>1.f)Use=Size*MaxW/Tw;
		}
		FCanvasTextItem T(FVector2D(X,Y),FText::FromString(Drawn),GEngine->GetMediumFont(),Col);
		T.Scale=FVector2D(FontScale*Use);T.EnableShadow(FLinearColor::Black);C->DrawItem(T);
	};
	auto Button=[&](float X,float Y,float Width,const FString& V,const FString& N,int32 A=0,bool Selected=false,float Size=.84f)
	{
		Rect(X,Y,Width,30*S,Selected?FLinearColor(.38f,.28f,.08f,.98f):FLinearColor(.13f,.18f,.22f,.96f));
		const FString Drawn=Shown(V);
		const float Limit=FMath::Max(8.f,Width-8.f*S);
		const float Tw=WidthOf(Drawn,Size);
		const float Use=(Tw>Limit+.5f && Tw>1.f)?Size*Limit/Tw:Size;
		FCanvasTextItem T(FVector2D(X+7.f*S,Y+5.f*S),FText::FromString(Drawn),GEngine->GetMediumFont(),Selected?Gold:Ink);
		T.Scale=FVector2D(FontScale*Use);T.EnableShadow(FLinearColor::Black);C->DrawItem(T);
		Buttons.Add({FBox2D(FVector2D(X,Y),FVector2D(X+Width,Y+30*S)),N,A});
	};
	auto ChipSize=[&](const TCHAR* const* Labels,int32 N,float Width)->float
	{
		float Widest=0.f;
		for(int32 I=0;I<N;++I)Widest=FMath::Max(Widest,WidthOf(Shown(Labels[I]),.84f));
		const float Limit=FMath::Max(8.f,Width-8.f*S);
		return (Widest>Limit && Widest>1.f)?.84f*Limit/Widest:.84f;
	};
	const auto* G=GetWorld()->GetAuthGameMode<ARobotDuelGameMode>();
	Rect(12*S,12*S,W-24*S,100*S,FLinearColor(.025f,.04f,.052f,.96f));
	const TCHAR* Title=bDynamic?TEXT("DYNAMIC MESH / EXPERIMENT"):TEXT("METAL WEAPON LAB");
	const float TitleSize=bDynamic?.95f:1.1f;
	Text(Title,24*S,20*S,Gold,TitleSize);
	const float LabelX=FMath::Max(290.f*S,24.f*S+WidthOf(FRobotLocale::Tr(Title),TitleSize)+16.f*S);
	const float LineMax=FMath::Max(40.f*S,W-48.f*S);
	Text(FRobotLocale::Format(TEXT("%s  /  MK1 common"),*FRobotLocale::Tr(Label())),LabelX,20*S,Ink,1.05f,FMath::Max(40.f*S,W-24.f*S-LabelX));
	if(Target && Target->DynamicPlate)
	{
		const auto* D=Target->DynamicPlate.Get();
		Text(FRobotLocale::Format(TEXT("%.0f deg | path %.2f cm, armour %.1f | %d cuts, %d rejected | removed %.2f kg | backer %.0f HP | cut %.1f / collision %.1f ms"),Angles[Current.Angle],D->LastPathCm,D->LastArmor,D->Cuts,D->FailedCuts,D->RemovedKg,Target->Torso().Hp,D->LastBooleanMs,D->LastCollisionMs),24*S,52*S,Ink,.80f,LineMax);
	}
	else Text(FRobotLocale::Format(TEXT("%s %.0f deg   |   distance 8 m   |   plate armour 20, HP %.0f/200   |   backer HP %.0f/2000"),*FRobotLocale::Tr(Current.Mode==2 && Current.Combo==3?TEXT("Plate yaw / crossfire"):TEXT("Angle from normal")),Angles[Current.Angle],Target?Target->Tiles[0].Hp:0.f,Target?Target->Torso().Hp:0.f),24*S,52*S,Ink,.87f,LineMax);
	const bool Manual=!bSuite && !bCapture && !bQuit && (bManualTrigger || (Source && Source->Tally.Shots>0));
	// Speed or pause, the suite case and the status are translated one by one, then joined.
	const FString SpeedShown=G&&G->IsSimulationPaused()?FRobotLocale::Tr(TEXT("PAUSED")):FString::Printf(TEXT("%.2gx"),G?G->SimulationSpeed:1.f);
	const FString StatusShown=FRobotLocale::Shown(Manual?ManualFireStatus():FRobotDisplay(Status));
	Text(bSuite?FRobotLocale::Format(TEXT("%s   case %d / %d   |   %s"),*SpeedShown,SuiteIndex+1,Suite.Num(),*StatusShown)
		:FRobotLocale::Format(TEXT("%s   |   %s"),*SpeedShown,*StatusShown),24*S,80*S,MutedInk,.82f,LineMax);
	const float Y=C->ClipY-124*S;Rect(12*S,Y-10*S,W-24*S,116*S,FLinearColor(.025f,.04f,.052f,.96f));
	const TCHAR* Weapons[]={TEXT("< Weapon"),TEXT("Weapon >")};const float WeaponSize=ChipSize(Weapons,2,95.f*S);
	Button(24*S,Y,95*S,Weapons[0],TEXT("weapon"),-1,false,WeaponSize);Button(126*S,Y,95*S,Weapons[1],TEXT("weapon"),1,false,WeaponSize);
	float X=238*S;FString Deg[4];float DegW=0.f;
	for(int32 I=0;I<4;++I){Deg[I]=FString::Printf(TEXT("%.0f deg"),Angles[I]);DegW=FMath::Max(DegW,WidthOf(Shown(Deg[I]),.84f));}
	const float DegLimit=FMath::Max(8.f,50.f*S),DegSize=(DegW>DegLimit && DegW>1.f)?.84f*DegLimit/DegW:.84f;
	for(int32 I=0;I<4;++I){Button(X,Y,58*S,Deg[I],TEXT("angle"),I,Current.Angle==I,DegSize);X+=64*S;}
	const TCHAR* Modes[]={TEXT("Single"),TEXT("Burst"),TEXT("Combined")};const float ModeSize=ChipSize(Modes,3,90.f*S);
	for(int32 I=0;I<3;++I){Button(X,Y,90*S,Modes[I],TEXT("mode"),I,Current.Mode==I,ModeSize);X+=96*S;}
	Button(X+8*S,Y,130*S,TEXT("Run all + save"),TEXT("suite"));Button(W-112*S,Y,88*S,TEXT("Menu [Tab]"),TEXT("exit"));
#if !UE_BUILD_SHIPPING
	Button(X+146*S,Y,145*S,TEXT("Robot Core 50%"),TEXT("robot"));
#endif
	const TCHAR* Fires[]={TEXT("Fire [Space]"),TEXT("Next queued"),TEXT("Shot queued"),TEXT("Burst firing")};
	const FString FireLabel=bManualQueued?Fires[1]:bManualTrigger?(ManualFirstShotAt<0.f?Fires[2]:Fires[3]):Fires[0];
	const float FireSize=ChipSize(Fires,4,112.f*S);
	const TCHAR* Pauses[]={TEXT("Pause [P]"),TEXT("Resume [P]")};const float PauseSize=ChipSize(Pauses,2,105.f*S);
	const float B=Y+38*S;Button(24*S,B,112*S,FireLabel,TEXT("fire"),0,bManualTrigger,FireSize);Button(142*S,B,106*S,TEXT("Clean [R]"),TEXT("reset"));Button(254*S,B,105*S,G&&G->IsSimulationPaused()?Pauses[1]:Pauses[0],TEXT("pause"),0,false,PauseSize);
	const TCHAR* Speeds[]={TEXT("0.1x"),TEXT("0.25x"),TEXT("1x")};const float SpeedSize=ChipSize(Speeds,3,57.f*S);
	X=374*S;for(int32 I=0;I<3;++I){Button(X,B,57*S,Speeds[I],TEXT("speed"),I,G && FMath::IsNearlyEqual(G->SimulationSpeed,I==0?.1f:I==1?.25f:1.f),SpeedSize);X+=63*S;}
	const TCHAR* Views[]={TEXT("Front"),TEXT("Oblique"),TEXT("Side"),TEXT("Free look"),TEXT("Detail")};const float ViewSize=ChipSize(Views,5,75.f*S);
	for(int32 I=0;I<5;++I){Button(X+16*S,B,75*S,Views[I],TEXT("camera"),I,View==I,ViewSize);X+=81*S;}
	const TCHAR* Dyn[]={TEXT("Dynamic: ON"),TEXT("Dynamic: OFF")};const float DynSize=ChipSize(Dyn,2,140.f*S);
	Button(1002*S,B,140*S,bDynamic?Dyn[0]:Dyn[1],TEXT("dynamic"),0,bDynamic,DynSize);
	Text(TEXT("Arrows: weapon / angle   |   RMB: orbit / look   |   Wheel: zoom   |   Free: WASD + Q/E   |   Native damage, heat, ricochet and flight"),24*S,Y+78*S,MutedInk,.72f,LineMax);
}
void ARobotWeaponRange::EndPlay(const EEndPlayReason::Type Reason)
{
	if(Camera)Camera->GetCameraComponent()->PostProcessSettings.bOverride_MotionBlurAmount=false;
	if(Source)Source->Destroy();if(Target)Target->Destroy();for(AActor* A:Room)if(IsValid(A))A->Destroy();
	Super::EndPlay(Reason);
}
namespace
{
	void OpenRange(const TArray<FString>& Args,UWorld* W){ARobotWeaponRange::Open(W,Args);}
	FAutoConsoleCommandWithWorldAndArgs RangeCommand(TEXT("rd.WeaponRange"),TEXT("Interactive metal weapon bench. Optional weaponId angle single|mixed capture quit. 'suite capture quit' tests all weapons at 0/30/60/75 and four combinations, including crossfire."),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&OpenRange));
}
