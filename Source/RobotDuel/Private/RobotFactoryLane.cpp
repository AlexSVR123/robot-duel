#include "RobotFactoryLane.h"
#include "RobotLocale.h"
#include "RobotMule.h"
#include "RobotMuleArt.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "RobotArt.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/TextureCube.h"
#include "Engine/ExponentialHeightFog.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/Material.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/App.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "HAL/FileManager.h"
#include "Kismet/GameplayStatics.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

namespace FactoryLane
{
	FLinearColor Team(int32 T){return T?FLinearColor(.92f,.22f,.12f):FLinearColor(.14f,.52f,.95f);}
	UStaticMeshComponent* Slab(UWorld* W,FVector At,FVector Size,FLinearColor Color,bool Solid=true,float Yaw=0.f)
	{
		auto* A=W->SpawnActor<AActor>();auto* M=NewObject<UStaticMeshComponent>(A);A->SetRootComponent(M);M->SetMobility(EComponentMobility::Movable);M->SetStaticMesh(FRobotShapes::Cube());
		M->SetMaterial(0,FRobotArt::Surface(A,FRobotSurface(Color,.15f,.8f).Base(TEXT("Grain"),4)));M->SetWorldLocation(At);M->SetWorldRotation(FRotator(0,Yaw,0));M->SetWorldScale3D(Size/100.f);
		M->SetCollisionEnabled(Solid?ECollisionEnabled::QueryAndPhysics:ECollisionEnabled::NoCollision);M->SetCollisionObjectType(ECC_WorldStatic);M->SetCollisionResponseToAllChannels(ECR_Block);M->RegisterComponent();return M;
	}
	void Label(UWorld* W,FVector At,FRotator Rot,const FString& Text,float Size,FColor Color)
	{
		auto* A=W->SpawnActor<AActor>();auto* C=NewObject<UTextRenderComponent>(A);A->SetRootComponent(C);C->SetText(FText::FromString(FRobotLocale::Tr(Text)));C->SetWorldSize(Size);C->SetTextRenderColor(Color);C->SetHorizontalAlignment(EHTA_Center);C->SetWorldLocation(At);C->SetWorldRotation(Rot);C->RegisterComponent();
	}
	UStaticMeshComponent* Structure(UWorld* W,const FString& Kind,int32 T,FVector At,float Yaw)
	{
		auto* A=W->SpawnActor<AActor>();auto* M=NewObject<UStaticMeshComponent>(A);A->SetRootComponent(M);M->SetStaticMesh(RobotMuleArt::Mesh(Kind,T));M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		auto* Parent=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/FactoryAssault/Art/M_MuleSurface.M_MuleSurface"));M->SetMaterial(0,Parent?Parent:UMaterial::GetDefaultMaterial(MD_Surface));M->SetWorldLocation(At);M->SetWorldRotation(FRotator(0,Yaw,0));M->RegisterComponent();return M;
	}
}

ARobotFactoryHQ::ARobotFactoryHQ()
{
	bReplicates=false;bAlwaysRelevant=false;HalfHeightM=0;HipM=.8f;Body->SetBoxExtent(FVector(550,450,220));Body->SetCollisionEnabled(ECollisionEnabled::NoCollision);
}
void ARobotFactoryHQ::BuildHQ(int32 InTeam)
{
	Team=InTeam;TeamColor=FactoryLane::Team(Team);RobotName=Team?TEXT("RED HEADQUARTERS"):TEXT("BLUE HEADQUARTERS");Loadout.Chassis=TEXT("factoryHQ");Stats.Hp.Torso=3000;Stats.PilotHp=100;
	// A building has structural HP only. Keep the inherited pilot-defeat path inert without changing shared combat during the map work.
	PilotHp=PilotMax=1.e9f;
	FRobotPart P;P.Key=TEXT("torso");P.Kind=ERobotPartKind::Torso;P.Hp=P.MaxHp=3000;P.Armor=0;P.Label=TEXT("Headquarters structure");
	auto* Aim=NewObject<USceneComponent>(this);Aim->SetupAttachment(Visual);Aim->SetRelativeLocation(FVector(0,0,240));Aim->RegisterComponent();P.Aim=Aim;Parts.Add(P.Key,P);
	auto* M=NewObject<UStaticMeshComponent>(this);M->SetupAttachment(Visual);M->SetStaticMesh(RobotMuleArt::Mesh(TEXT("hq"),Team));M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	auto* Parent=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/FactoryAssault/Art/M_MuleSurface.M_MuleSurface"));auto* Skin=UMaterialInstanceDynamic::Create(Parent?Parent:UMaterial::GetDefaultMaterial(MD_Surface),this);Skin->SetVectorParameterValue(TEXT("Color"),FLinearColor::White);M->SetMaterial(0,Skin);M->RegisterComponent();Parts.FindChecked(P.Key).Meshes.Add(M);BaseColors.Add(M,FLinearColor::White);
	// The antenna's airspace is not a giant hit box. Two finite structural volumes receive bullets.
	for(int32 I=0;I<2;++I){auto* B=NewObject<UBoxComponent>(this);B->SetupAttachment(Visual);B->SetRelativeLocation(I?FVector(-100,0,430):FVector(0,0,205));B->SetBoxExtent(I?FVector(280,320,70):FVector(560,460,185));B->SetCollisionEnabled(ECollisionEnabled::QueryOnly);B->SetCollisionObjectType(ECC_WorldStatic);B->SetCollisionResponseToAllChannels(ECR_Block);B->SetHiddenInGame(true);B->RegisterComponent();HitZones.Add(B,FHitZoneRef{TEXT("torso"),INDEX_NONE});}
	if(auto* C=URobotCombatSubsystem::Get(this))C->RegisterRobot(this);
}
void ARobotFactoryHQ::Tick(float Dt){APawn::Tick(Dt);if(!IsOut())TickBurns(Dt);}

ARobotFactoryLaneMode::ARobotFactoryLaneMode()
{
	PrimaryActorTick.bCanEverTick=true;DefaultPawnClass=nullptr;PlayerControllerClass=ARobotFactoryLaneController::StaticClass();HUDClass=ARobotFactoryLaneHUD::StaticClass();
}
void ARobotFactoryLaneMode::BuildMap()
{
	using namespace FactoryLane;
	Slab(GetWorld(),FVector(0,0,-60),FVector(33000,14500,120),FLinearColor(.20f,.23f,.21f));
	Route={FVector(-10000,0,110),FVector(-6000,0,110),FVector(-2500,-1200,110),FVector(2500,-1200,110),FVector(6000,0,110),FVector(10000,0,110),FVector(11000,0,110)};
	TArray<FVector> Road=Route;Road.Insert(FVector(-14000,0,110),0);Road.Add(FVector(14000,0,110));
	for(int32 I=1;I<Road.Num();++I)
	{
		FVector V=Road[I]-Road[I-1];const float L=V.Size2D(),A=V.Rotation().Yaw;FVector Mid=(Road[I]+Road[I-1])*.5f;Mid.Z=.5f;
		Slab(GetWorld(),Mid,FVector(L+160,1800,1),FLinearColor(.31f,.32f,.31f),false,A);
		for(int32 J=0;J<int(L/600);++J){FVector P=FMath::Lerp(Road[I-1],Road[I],(J+.5f)/FMath::Max(1,int(L/600)));P.Z=2;Slab(GetWorld(),P,FVector(200,12,2),FLinearColor(.72f,.60f,.23f),false,A);}
		FVector Side(-V.Y/L,V.X/L,0);for(float S:{-1.f,1.f}){FVector P=Mid+Side*900*S;P.Z=1;Slab(GetWorld(),P,FVector(L+60,8,2),FLinearColor(.58f,.59f,.54f),false,A);}
	}
	// Central machine hall is cover. The shared route goes around its south face with a wide clear corridor.
	Slab(GetWorld(),FVector(0,650,260),FVector(2100,1600,520),FLinearColor(.26f,.29f,.30f));
	Slab(GetWorld(),FVector(0,650,550),FVector(2200,1740,65),FLinearColor(.17f,.20f,.22f));
	for(int32 I=-4;I<=4;++I){Slab(GetWorld(),FVector(I*225,1460,300),FVector(28,35,460),FLinearColor(.44f,.47f,.48f));Slab(GetWorld(),FVector(I*225,-170,330),FVector(140,14,100),FLinearColor(.13f,.19f,.22f));}
	Label(GetWorld(),FVector(0,-186,460),FRotator(0,-90,0),TEXT("FOUNDRY  /  01"),90,FColor(205,215,208));
	for(int32 T=0;T<2;++T)
	{
		const float S=T?-1.f:1.f;const float X=-12300*S,Y=-2200;const float A=T?180.f:0.f;
		Structure(GetWorld(),TEXT("factory"),T,FVector(X,Y,0),A);
		// Only real walls collide. The 7.5 m production doorway stays open.
		Slab(GetWorld(),FVector(X-590*S,Y,260),FVector(130,1320,520),FLinearColor(.35f,.36f,.32f));
		for(float Side:{-1.f,1.f})Slab(GetWorld(),FVector(X,Y+Side*610,250),FVector(1280,130,500),FLinearColor(.35f,.36f,.32f));
		Slab(GetWorld(),FVector(X+S*1000,Y,.5),FVector(1100,1300,1),Team(T)*.45f,false);
		Label(GetWorld(),FVector(X+S*660,Y,490),FRotator(0,A,0),T?TEXT("RED / ASSEMBLY"):TEXT("BLUE / ASSEMBLY"),70,FColor::White);
		// Courtyard does not funnel infantry through the headquarters or the pilot spawn location.
		Slab(GetWorld(),FVector(-12500*S,0,.2),FVector(4300,7100,1),FLinearColor(.27f,.29f,.28f),false);
		for(int32 I=0;I<6;++I){float Px=(-8200+I*1050)*S;float Py=2600+(I%2)*500;Slab(GetWorld(),FVector(Px,Py,90),FVector(550,170,180),FLinearColor(.35f,.36f,.34f));}
		for(int32 I=0;I<5;++I){float Px=(-6800+I*1150)*S;Slab(GetWorld(),FVector(Px,-3900,80),FVector(460,270,160),FLinearColor(.25f,.28f,.27f));}
		Slab(GetWorld(),FVector(-14500*S,0,400),FVector(120,13200,800),FLinearColor(.23f,.26f,.28f));
	}
	// Nonblocking service lines and barriers at the perimeter; the lane remains the only through route.
	for(float S:{-1.f,1.f})for(int I=-12;I<=12;++I){Slab(GetWorld(),FVector(I*1100,S*5800,110),FVector(950,90,220),FLinearColor(.30f,.32f,.31f));Slab(GetWorld(),FVector(I*1100,S*5800,230),FVector(950,95,20),FLinearColor(.65f,.52f,.20f));}
	auto* Sun=GetWorld()->SpawnActor<ADirectionalLight>();Sun->GetLightComponent()->SetMobility(EComponentMobility::Movable);Sun->SetActorRotation(FRotator(-48,-35,0));Sun->GetLightComponent()->SetIntensity(3.5f);Sun->GetLightComponent()->SetLightColor(FLinearColor(1,.90f,.77f));
	auto* Sky=GetWorld()->SpawnActor<ASkyLight>();auto* L=Sky->GetLightComponent();L->SetMobility(EComponentMobility::Movable);L->SourceType=SLS_SpecifiedCubemap;L->Cubemap=LoadObject<UTextureCube>(nullptr,TEXT("/Engine/MapTemplates/Sky/SunsetAmbientCubemap.SunsetAmbientCubemap"));L->SetIntensity(1.3f);
	auto* Dome=GetWorld()->SpawnActor<AActor>();auto* DM=NewObject<UStaticMeshComponent>(Dome);Dome->SetRootComponent(DM);DM->SetStaticMesh(FRobotShapes::Sphere());DM->SetWorldScale3D(FVector(2000));DM->SetCollisionEnabled(ECollisionEnabled::NoCollision);DM->SetCastShadow(false);auto* SkyMat=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/FactoryAssault/Art/M_FactorySky.M_FactorySky"));if(SkyMat)DM->SetMaterial(0,SkyMat);DM->RegisterComponent();
	auto* PP=GetWorld()->SpawnActor<APostProcessVolume>();PP->bUnbound=true;auto& P=PP->Settings;P.bOverride_AutoExposureMethod=true;P.AutoExposureMethod=AEM_Manual;P.bOverride_AutoExposureApplyPhysicalCameraExposure=true;P.AutoExposureApplyPhysicalCameraExposure=false;P.bOverride_BloomIntensity=true;P.BloomIntensity=.12f;P.bOverride_MotionBlurAmount=true;P.MotionBlurAmount=0;
}

void ARobotFactoryLaneMode::BeginPlay()
{
	Super::BeginPlay();BuildMap();if(auto* C=URobotCombatSubsystem::Get(this))C->OnRobotOut.AddUObject(this,&ARobotFactoryLaneMode::OnOut);
	View=GetWorld()->SpawnActor<ACameraActor>();View->GetCameraComponent()->SetFieldOfView(55);View->GetCameraComponent()->bConstrainAspectRatio=false;ResetMatch();CameraPreset(0);
	bVerify=FParse::Param(FCommandLine::Get(),TEXT("RDFactoryVerify"));bBenchmark=FParse::Param(FCommandLine::Get(),TEXT("RDFactoryBenchmark"));bReview=FParse::Param(FCommandLine::Get(),TEXT("RDFactoryReview"));LastWall=FPlatformTime::Seconds();
	if(bReview){FMath::RandInit(7183);FApp::SetUseFixedTimeStep(true);FApp::SetFixedDeltaTime(1./30.);}
	if(bVerify)
	{
		FMath::RandInit(41237);FApp::SetUseFixedTimeStep(true);FApp::SetFixedDeltaTime(1./30.);
		auto* B=FactoryLane::Slab(GetWorld(),SpawnPoint(0,1)+FVector(0,0,90),FVector(1200,1400,400),FLinearColor(.6f,.3f,.1f));TestBlocker=B->GetOwner();
	}
	if(bBenchmark){NextWave[0]=NextWave[1]=40;WavePeriod=1;bCeasefire=true;}
	UE_LOG(LogTemp,Display,TEXT("FACTORY_LANE_READY map=FoundryLane first_wave=10 period=25 per_wave=3 cap_per_team=12 hq_hp=3000 offline_stage=2"));
}
void ARobotFactoryLaneMode::EndPlay(const EEndPlayReason::Type Reason){if(auto* C=URobotCombatSubsystem::Get(this))C->OnRobotOut.RemoveAll(this);if(bVerify || bReview)FApp::SetUseFixedTimeStep(false);Super::EndPlay(Reason);}
TArray<ARobotMule*> ARobotFactoryLaneMode::Living(int32 T)const{TArray<ARobotMule*> Out;for(auto W:Infantry)if(auto* M=W.Get();M && !M->IsOut() && (T<0 || M->Team==T))Out.Add(M);return Out;}
FVector ARobotFactoryLaneMode::SpawnPoint(int32 T,int32 File)const{return FVector(T?11350:-11350,-2200+(File-1)*240,110);}
void ARobotFactoryLaneMode::ResetMatch()
{
	bResetting=true;if(auto* C=URobotCombatSubsystem::Get(this)){C->bFighting=false;C->LogLines.Reset();C->Floaters.Reset();}
	for(TActorIterator<ARobotProjectile> I(GetWorld());I;++I)I->Destroy();for(auto W:Infantry)if(W.IsValid())W->Destroy();Infantry.Reset();
	for(auto H:Headquarters)if(H)H->Destroy();Headquarters.Reset();if(TestBlocker){TestBlocker->Destroy();TestBlocker=nullptr;}
	++MatchSerial;MatchTime=0;Winner=INDEX_NONE;WavePeriod=25;bCeasefire=false;MinSpawnSpacing=MAX_flt;
	for(int32 T=0;T<2;++T){NextWave[T]=10;Waves[T]=Spawned[T]=Kills[T]=Skipped[T]=MaxAlive[T]=0;bSpawns[T]=true;auto* H=GetWorld()->SpawnActor<ARobotFactoryHQ>(FVector(T?13000:-13000,0,0),FRotator(0,T?180:0,0));H->BuildHQ(T);Headquarters.Add(H);}
	Status=TEXT("New match / first wave in 10 seconds");bResetting=false;if(auto* C=URobotCombatSubsystem::Get(this))C->bFighting=true;
}
void ARobotFactoryLaneMode::SpawnWave(int32 T)
{
	if(!bSpawns[T] || Winner>=0)return;++Waves[T];int32 Alive=Living(T).Num();
	for(int32 I=0;I<3;++I)
	{
		if(Alive>=12){++Skipped[T];continue;}
		const FVector At=SpawnPoint(T,I);bool Free=true;FCollisionQueryParams Q;
		if(GetWorld()->OverlapBlockingTestByChannel(At,FQuat::Identity,ECC_Pawn,FCollisionShape::MakeBox(FVector(65,70,100)),Q))Free=false;
		for(auto* M:Living())if(FVector::Dist2D(At,M->GetActorLocation())<180.f)Free=false;
		if(!Free){++Skipped[T];UE_LOG(LogTemp,Display,TEXT("FACTORY_SPAWN_SKIPPED team=%d wave=%d file=%d reason=occupied_exit"),T,Waves[T],I);continue;}
		for(auto* M:Living())MinSpawnSpacing=FMath::Min(MinSpawnSpacing,float(FVector::Dist2D(At,M->GetActorLocation())));
		FActorSpawnParameters P;P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;auto* M=GetWorld()->SpawnActor<ARobotMule>(At,FRotator(0,T?180:0,0),P);M->BuildMule(T);M->RobotName=FString::Printf(TEXT("%s M-%02d"),T?TEXT("Red"):TEXT("Blue"),Spawned[T]+1);
		TArray<FVector> Path;Path.Add(FVector(T?10300:-10300,-2200,110));
		if(T){for(int32 J=Route.Num()-2;J>=0;--J)Path.Add(Route[J]);Path.Add(FVector(-11000,0,110));}else Path.Append(Route);
		M->ConfigureLane(Path,Headquarters[1-T],(I-1)*220);M->SetLaneCeasefire(bCeasefire);Infantry.Add(M);++Spawned[T];++Alive;MaxAlive[T]=FMath::Max(MaxAlive[T],Alive);
	}
	UE_LOG(LogTemp,Display,TEXT("FACTORY_WAVE match=%d team=%d wave=%d alive=%d spawned_total=%d skipped=%d"),MatchSerial,T,Waves[T],Alive,Spawned[T],Skipped[T]);
}
void ARobotFactoryLaneMode::OnOut(ARobotPawn* Victim,const FString& Reason)
{
	if(bResetting || !Victim || Winner>=0)return;
	if(Cast<ARobotMule>(Victim)){++Kills[1-Victim->Team];return;}
	if(Cast<ARobotFactoryHQ>(Victim))
	{
		Winner=1-Victim->Team;Status=Winner?TEXT("RED WINS / Blue headquarters destroyed"):TEXT("BLUE WINS / Red headquarters destroyed");if(auto* C=URobotCombatSubsystem::Get(this))C->bFighting=false;
		for(auto* M:Living())M->StopLane();for(TActorIterator<ARobotProjectile> I(GetWorld());I;++I)I->Destroy();
		UE_LOG(LogTemp,Display,TEXT("FACTORY_MATCH_END match=%d winner=%d time=%.2f reason=%s"),MatchSerial,Winner,MatchTime,*Reason);
	}
}
void ARobotFactoryLaneMode::Tick(float Dt)
{
	Super::Tick(Dt);MatchTime+=Dt;
	if(Winner<0)for(int32 T=0;T<2;++T)if(MatchTime>=NextWave[T]){NextWave[T]=MatchTime+WavePeriod;SpawnWave(T);} // no catch-up backlog after a hitch
	Infantry.RemoveAll([](const TWeakObjectPtr<ARobotMule>& M){return !M.IsValid();});UpdateCamera();
	if(bVerify)VerifyTick();if(bBenchmark)BenchmarkTick();if(bReview)ReviewTick();
}
void ARobotFactoryLaneMode::VerifyTick()
{
	if(VerifyPhase==0)
	{
		if(MatchTime>12 && TestBlocker){bSpawnGuard=Skipped[0]>=3 && Spawned[0]==0;TestBlocker->Destroy();TestBlocker=nullptr;}
		if(MatchTime>170){NormalKills=Kills[0]+Kills[1];NormalWaves=Waves[0]+Waves[1];bNormalCombat=NormalKills>0 && Spawned[0]>0 && Spawned[1]>0;ResetMatch();VerifyPhase=1;WavePeriod=1;NextWave[0]=NextWave[1]=1;bCeasefire=true;}
	}
	else if(VerifyPhase==1 && MatchTime>15)
	{
		bCapOK=Living(0).Num()==12 && Living(1).Num()==12 && MaxAlive[0]==12 && MaxAlive[1]==12 && Skipped[0]>0 && Skipped[1]>0 && MinSpawnSpacing>=180.f;
		ResetMatch();VerifyPhase=2;bSpawns[1]=false;
	}
	else if(VerifyPhase==2)
	{
		if(Winner==0){bHQVictory=Headquarters[1]->Torso().Hp==0 && Headquarters[0]->Torso().Hp==3000;ResetMatch();VerifyPhase=3;}
		else if(MatchTime>300){SaveVerification(true);bVerify=false;FPlatformMisc::RequestExit(false);}
	}
	else if(VerifyPhase==3){SaveVerification();bVerify=false;FPlatformMisc::RequestExit(false);}
}
void ARobotFactoryLaneMode::SaveVerification(bool Timeout)
{
	const bool ResetOK=Winner==INDEX_NONE && Living().IsEmpty() && Spawned[0]==0 && Spawned[1]==0 && Headquarters[0]->Torso().Hp==3000 && Headquarters[1]->Torso().Hp==3000 && NextWave[0]==10 && NextWave[1]==10;
	const bool OK=bNormalCombat && bSpawnGuard && bCapOK && bHQVictory && ResetOK && !Timeout;
	const FString J=FString::Printf(TEXT("{\"passed\":%s,\"normal_combat\":%s,\"normal_infantry_deaths\":%d,\"normal_waves\":%d,\"blocked_exit_guard\":%s,\"cap_12_per_team\":%s,\"hq_destroyed_by_projectiles\":%s,\"match_reset\":%s,\"timeout\":%s,\"scope\":\"offline stage 2; no pilot economy or replication\"}"),OK?TEXT("true"):TEXT("false"),bNormalCombat?TEXT("true"):TEXT("false"),NormalKills,NormalWaves,bSpawnGuard?TEXT("true"):TEXT("false"),bCapOK?TEXT("true"):TEXT("false"),bHQVictory?TEXT("true"):TEXT("false"),ResetOK?TEXT("true"):TEXT("false"),Timeout?TEXT("true"):TEXT("false"));
	const FString Dir=FPaths::ProjectSavedDir()/TEXT("FactoryLaneReview");IFileManager::Get().MakeDirectory(*Dir,true);FFileHelper::SaveStringToFile(J,*(Dir/TEXT("verification.json")));UE_LOG(LogTemp,Display,TEXT("FACTORY_VERIFY %s"),*J);
}
void ARobotFactoryLaneMode::BenchmarkTick()
{
#if WITH_EDITOR
	if(GShaderCompilingManager && GShaderCompilingManager->IsCompiling()){LastWall=FPlatformTime::Seconds();return;}
#endif
	const double Now=FPlatformTime::Seconds(),Ms=(Now-LastWall)*1000.;LastWall=Now;
	// Exclude startup/streaming and the first mesh/material allocation from all three samples.
	if(MatchTime>20 && MatchTime<35)EmptyFrames.Add(Ms);
	if(MatchTime>55 && MatchTime<70 && Living().Num()==24)LoadedFrames.Add(Ms);
	if(MatchTime>72 && bCeasefire){bCeasefire=false;for(auto* M:Living())M->SetLaneCeasefire(false);}
	if(MatchTime>85 && MatchTime<100){CombatFrames.Add(Ms);CombatAliveSum+=Living().Num();}
	if(MatchTime>102)
	{
		auto Mean=[](const TArray<double>& A){double S=0;for(double V:A)S+=V;return A.Num()?S/A.Num():0.;};
		auto P95=[](TArray<double> A){A.Sort();return A.Num()?A[FMath::Clamp(FMath::FloorToInt(A.Num()*.95),0,A.Num()-1)]:0.;};
		FString J=FString::Printf(TEXT("{\"empty_frame_mean_ms\":%.3f,\"empty_frame_p95_ms\":%.3f,\"moving_24_frame_mean_ms\":%.3f,\"moving_24_frame_p95_ms\":%.3f,\"combat_frame_mean_ms\":%.3f,\"combat_frame_p95_ms\":%.3f,\"combat_mean_alive\":%.2f,\"combat_infantry_deaths\":%d,\"empty_samples\":%d,\"loaded_samples\":%d,\"combat_samples\":%d,\"scope\":\"1440x900 offscreen editor game, 60 FPS cap; empty, 24 moving infantry, then live ballistic combat with 12/team cap\"}"),Mean(EmptyFrames),P95(EmptyFrames),Mean(LoadedFrames),P95(LoadedFrames),Mean(CombatFrames),P95(CombatFrames),CombatFrames.Num()?CombatAliveSum/CombatFrames.Num():0.,Kills[0]+Kills[1],EmptyFrames.Num(),LoadedFrames.Num(),CombatFrames.Num());
		FString Dir=FPaths::ProjectSavedDir()/TEXT("FactoryLaneReview");IFileManager::Get().MakeDirectory(*Dir,true);FFileHelper::SaveStringToFile(J,*(Dir/TEXT("benchmark.json")));UE_LOG(LogTemp,Display,TEXT("FACTORY_BENCHMARK %s"),*J);bBenchmark=false;FPlatformMisc::RequestExit(false);
	}
}

void ARobotFactoryLaneMode::ReviewTick()
{
#if WITH_EDITOR
	if(GShaderCompilingManager && GShaderCompilingManager->IsCompiling())return;
#endif
	const FString Dir=FPaths::ProjectSavedDir()/TEXT("FactoryLaneReview");IFileManager::Get().MakeDirectory(*Dir,true);
	auto Shot=[&](const TCHAR* N){FScreenshotRequest::RequestScreenshot(Dir/FString(N),false,false);};
	switch(ReviewPhase)
	{
		case 0:if(MatchTime>2){CameraPreset(0);++ReviewPhase;}break;
		case 1:if(MatchTime>4){Shot(TEXT("00-overview.png"));++ReviewPhase;}break;
		case 2:if(MatchTime>8){CameraPreset(2);++ReviewPhase;}break;
		case 3:if(MatchTime>13){Shot(TEXT("01-factory-wave.png"));++ReviewPhase;}break;
		case 4:if(MatchTime>24){CameraMode=4;Distance=1000;Pitch=18;Yaw=-48;++ReviewPhase;}break;
		case 5:if(MatchTime>27){Shot(TEXT("02-marching-infantry.png"));++ReviewPhase;}break;
		case 6:if(MatchTime>34){CameraPreset(1);++ReviewPhase;}break;
		case 7:if(MatchTime>44){Shot(TEXT("03-lane-combat.png"));++ReviewPhase;}break;
		case 8:
			if(MatchTime>45 && MatchTime<50 && FPlatformTime::Seconds()-CaptureAt>.15 && ReviewFrame<50)
			{CaptureAt=FPlatformTime::Seconds();FString Motion=Dir/TEXT("CombatMotion");IFileManager::Get().MakeDirectory(*Motion,true);FScreenshotRequest::RequestScreenshot(Motion/FString::Printf(TEXT("%04d.png"),ReviewFrame++),false,false);}
			if(MatchTime>51){CameraPreset(0);++ReviewPhase;}break;
		case 9:if(MatchTime>54){Shot(TEXT("04-waves-overview.png"));++ReviewPhase;}break;
		case 10:if(MatchTime>56){UE_LOG(LogTemp,Display,TEXT("FACTORY_REVIEW_DONE blue_alive=%d red_alive=%d deaths=%d"),Living(0).Num(),Living(1).Num(),Kills[0]+Kills[1]);bReview=false;FApp::SetUseFixedTimeStep(false);FPlatformMisc::RequestExit(false);}break;
	}
}

void ARobotFactoryLaneMode::CameraPreset(int32 N)
{
	CameraMode=N;Yaw=-90;Pitch=52;Distance=29500;Focus=FVector(0,-500,0);
	if(N==1){Distance=4700;Pitch=36;Focus=FVector(0,-1200,130);}
	if(N==2 || N==3){Distance=3900;Pitch=24;Focus=FVector(N==2?-11400:11400,-2200,240);Yaw=N==2?-40:-140;}
	UpdateCamera();
}
void ARobotFactoryLaneMode::UpdateCamera()
{
	if(!View)return;FVector F=Focus;
	if(CameraMode==4)if(auto A=Living();A.Num())F=A[0]->GetActorLocation()+FVector(0,0,70);
	View->SetActorLocation(F+FRotator(Pitch,Yaw,0).Vector()*Distance);View->SetActorRotation((F-View->GetActorLocation()).Rotation());
	if(auto* P=GetWorld()->GetFirstPlayerController())if(P->GetViewTarget()!=View)P->SetViewTarget(View);
}
void ARobotFactoryLaneMode::Pan(float X,float Y,float Dt){CameraMode=1;Focus+=FVector(Y,X,0)*FMath::Max(800.f,Distance*.7f)*Dt;Focus.X=FMath::Clamp(Focus.X,-14000.f,14000.f);Focus.Y=FMath::Clamp(Focus.Y,-5000.f,5000.f);UpdateCamera();}
void ARobotFactoryLaneMode::Orbit(float X,float Y){Yaw+=X*.25f;Pitch=FMath::Clamp(Pitch+Y*.25f,8.f,80.f);UpdateCamera();}
void ARobotFactoryLaneMode::Zoom(float S){Distance=FMath::Clamp(Distance-S*FMath::Max(180.f,Distance*.12f),650.f,36000.f);UpdateCamera();}
void ARobotFactoryLaneMode::SetSpeed(float S){SpeedSetting=S;UGameplayStatics::SetGlobalTimeDilation(this,S);}
void ARobotFactoryLaneMode::Button(int32 N)
{
	if(N>=1 && N<=4)CameraPreset(N-1);if(N==5)ResetMatch();if(N==6){if(auto* P=GetWorld()->GetFirstPlayerController())P->SetPause(!P->IsPaused());}if(N==7)SetSpeed(SpeedSetting<.9f?1.f:.25f);
}

void ARobotFactoryLaneController::BeginPlay(){Super::BeginPlay();bAutoManageActiveCameraTarget=false;bShouldPerformFullTickWhenPaused=true;bShowMouseCursor=true;FInputModeGameAndUI M;M.SetHideCursorDuringCapture(false);M.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);SetInputMode(M);}
void ARobotFactoryLaneController::SetupInputComponent()
{
	Super::SetupInputComponent();InputComponent->BindKey(EKeys::LeftMouseButton,IE_Pressed,this,&ARobotFactoryLaneController::Click).bExecuteWhenPaused=true;
	InputComponent->BindKey(EKeys::RightMouseButton,IE_Pressed,this,&ARobotFactoryLaneController::OrbitOn).bExecuteWhenPaused=true;InputComponent->BindKey(EKeys::RightMouseButton,IE_Released,this,&ARobotFactoryLaneController::OrbitOff).bExecuteWhenPaused=true;InputComponent->BindAxisKey(EKeys::MouseX,this,&ARobotFactoryLaneController::MouseX).bExecuteWhenPaused=true;InputComponent->BindAxisKey(EKeys::MouseY,this,&ARobotFactoryLaneController::MouseY).bExecuteWhenPaused=true;
	InputComponent->BindKey(EKeys::MouseScrollUp,IE_Pressed,this,&ARobotFactoryLaneController::ZoomIn).bExecuteWhenPaused=true;InputComponent->BindKey(EKeys::MouseScrollDown,IE_Pressed,this,&ARobotFactoryLaneController::ZoomOut).bExecuteWhenPaused=true;
	InputComponent->BindKey(EKeys::One,IE_Pressed,this,&ARobotFactoryLaneController::Overview);InputComponent->BindKey(EKeys::Two,IE_Pressed,this,&ARobotFactoryLaneController::Battle);InputComponent->BindKey(EKeys::Three,IE_Pressed,this,&ARobotFactoryLaneController::Blue);InputComponent->BindKey(EKeys::Four,IE_Pressed,this,&ARobotFactoryLaneController::Red);InputComponent->BindKey(EKeys::R,IE_Pressed,this,&ARobotFactoryLaneController::Reset);InputComponent->BindKey(EKeys::SpaceBar,IE_Pressed,this,&ARobotFactoryLaneController::Pause).bExecuteWhenPaused=true;
}
void ARobotFactoryLaneController::PlayerTick(float Dt)
{
	Super::PlayerTick(Dt);if(auto* G=GetWorld()->GetAuthGameMode<ARobotFactoryLaneMode>()){const float X=float(IsInputKeyDown(EKeys::D))-float(IsInputKeyDown(EKeys::A)),Y=float(IsInputKeyDown(EKeys::W))-float(IsInputKeyDown(EKeys::S));if(X || Y)G->Pan(X,Y,Dt);}
}
void ARobotFactoryLaneController::Click(){float X,Y;if(GetMousePosition(X,Y))if(auto* H=Cast<ARobotFactoryLaneHUD>(GetHUD()))if(auto* G=GetWorld()->GetAuthGameMode<ARobotFactoryLaneMode>())G->Button(H->ButtonAt(X,Y));}
void ARobotFactoryLaneController::MouseX(float X){if(bOrbit)if(auto* G=GetWorld()->GetAuthGameMode<ARobotFactoryLaneMode>())G->Orbit(X,0);}void ARobotFactoryLaneController::MouseY(float Y){if(bOrbit)if(auto* G=GetWorld()->GetAuthGameMode<ARobotFactoryLaneMode>())G->Orbit(0,Y);}
void ARobotFactoryLaneController::ZoomIn(){if(auto* G=GetWorld()->GetAuthGameMode<ARobotFactoryLaneMode>())G->Zoom(1);}void ARobotFactoryLaneController::ZoomOut(){if(auto* G=GetWorld()->GetAuthGameMode<ARobotFactoryLaneMode>())G->Zoom(-1);}
void ARobotFactoryLaneController::Overview(){if(auto* G=GetWorld()->GetAuthGameMode<ARobotFactoryLaneMode>())G->CameraPreset(0);}void ARobotFactoryLaneController::Battle(){if(auto* G=GetWorld()->GetAuthGameMode<ARobotFactoryLaneMode>())G->CameraPreset(1);}void ARobotFactoryLaneController::Blue(){if(auto* G=GetWorld()->GetAuthGameMode<ARobotFactoryLaneMode>())G->CameraPreset(2);}void ARobotFactoryLaneController::Red(){if(auto* G=GetWorld()->GetAuthGameMode<ARobotFactoryLaneMode>())G->CameraPreset(3);}void ARobotFactoryLaneController::Reset(){if(auto* G=GetWorld()->GetAuthGameMode<ARobotFactoryLaneMode>())G->ResetMatch();}void ARobotFactoryLaneController::Pause(){SetPause(!IsPaused());}

int32 ARobotFactoryLaneHUD::ButtonAt(float X,float Y)const{const FVector2D P(X-(Canvas?Canvas->OrgX:0),Y-(Canvas?Canvas->OrgY:0));for(int32 I=0;I<Buttons.Num();++I)if(Buttons[I].IsInside(P))return I+1;return INDEX_NONE;}
void ARobotFactoryLaneHUD::DrawHUD()
{
	Super::DrawHUD();auto* G=GetWorld()->GetAuthGameMode<ARobotFactoryLaneMode>();if(!G || !Canvas || FParse::Param(FCommandLine::Get(),TEXT("RDFactoryClean")))return;
	const float W=Canvas->SizeX,H=Canvas->SizeY;
	DrawRect(FLinearColor(.015f,.025f,.03f,.9f),16,16,W-32,102);DrawText(FRobotLocale::Tr(TEXT("FOUNDRY LANE / FACTORY ASSAULT TEST")),FLinearColor(.85f,.9f,.91f),30,24,GEngine->GetMediumFont(),1.f);
	DrawText(FRobotLocale::Tr(FString::Printf(TEXT("%02d:%02d   |   3 infantry / wave   |   every 25 s   |   12 per team   |   %.2gx"),int(G->MatchTime)/60,int(G->MatchTime)%60,G->SpeedSetting)),FLinearColor(.68f,.75f,.76f),30,52,GEngine->GetMediumFont(),0.72f);
	for(int T=0;T<2;++T)
	{
		float X=30+T*(W*.5f-25);const float Bw=W*.5f-75;const float HP=G->Headquarters.IsValidIndex(T)?G->Headquarters[T]->Torso().Hp:0;const auto C=FactoryLane::Team(T);
		DrawRect(FLinearColor(.08f,.10f,.11f,1),X,82,Bw,18);DrawRect(C*.6f,X,82,Bw*FMath::Clamp(HP/3000.f,0.f,1.f),18);
		DrawText(FString::Printf(TEXT("%s %.0f / 3000   |   %d %s   |   %s %d   |   %s %d %s %.0fs"),*FRobotLocale::Tr(T?TEXT("RED HQ"):TEXT("BLUE HQ")),HP,G->Living(T).Num(),*FRobotLocale::Tr(TEXT("alive")),*FRobotLocale::Tr(TEXT("kills")),G->Kills[T],*FRobotLocale::Tr(TEXT("wave")),G->Waves[T]+1,*FRobotLocale::Tr(TEXT("in")),FMath::Max(0.f,G->NextWave[T]-G->MatchTime)),FLinearColor::White,X+6,82,GEngine->GetMediumFont(),.68f);
	}
	// Team pins and a single clear HP bar; no labels competing with the battle at overview distance.
	for(auto* M:G->Living())
	{
		FVector2D P;auto* PC=GetOwningPlayerController();if(!PC->ProjectWorldLocationToScreen(M->GetActorLocation()+FVector(0,0,130),P))continue;P-=FVector2D(Canvas->OrgX,Canvas->OrgY);if(P.X<0 || P.X>W || P.Y<125 || P.Y>H-100)continue;
		const auto C=FactoryLane::Team(M->Team);DrawLine(P.X,P.Y,P.X-5,P.Y-8,C,2);DrawLine(P.X,P.Y,P.X+5,P.Y-8,C,2);DrawLine(P.X-5,P.Y-8,P.X+5,P.Y-8,C,2);DrawRect(FLinearColor(.02f,.025f,.03f,.8f),P.X-19,P.Y-19,38,4);DrawRect(FLinearColor(.30f,.85f,.43f),P.X-18,P.Y-18,36*FMath::Clamp(M->Torso().Hp/160.f,0.f,1.f),2);
	}
	Buttons.Reset();const TCHAR* Labels[]={TEXT("1 OVERVIEW"),TEXT("2 BATTLE"),TEXT("3 BLUE BAY"),TEXT("4 RED BAY"),TEXT("R RESTART"),TEXT("PAUSE"),TEXT(".25x / 1x")};float Bw=FMath::Min(150.f,(W-44)/7),X0=(W-(Bw+4)*7)*.5f;
	for(int I=0;I<7;++I){float X=X0+I*(Bw+4),Y=H-77;Buttons.Add(FBox2D(FVector2D(X,Y),FVector2D(X+Bw,Y+32)));DrawRect(FLinearColor(.035f,.065f,.08f,.95f),X,Y,Bw,32);DrawText(FRobotLocale::Tr(Labels[I]),FLinearColor(.85f,.90f,.92f),X+7,Y+7,GEngine->GetMediumFont(),.68f);}
	DrawRect(FLinearColor(.015f,.025f,.03f,.86f),16,H-41,W-32,28);DrawText(FRobotLocale::Tr(TEXT("WASD pan   |   RMB orbit   |   Wheel zoom   |   Space pause   |   Stage 2: offline waves, no pilot economy")),FLinearColor(.75f,.8f,.81f),FMath::Max(16.f,W*.5f-430),H-32,GEngine->GetMediumFont(),.68f);
	if(G->Winner>=0){DrawRect(FLinearColor(.015f,.025f,.03f,.92f),W*.5f-290,H*.45f,580,72);DrawText(FRobotLocale::Tr(G->Status),FactoryLane::Team(G->Winner),W*.5f-272,H*.45f+18,GEngine->GetMediumFont(),1.1f);}
	if(GetOwningPlayerController()->IsPaused())DrawText(FRobotLocale::Tr(TEXT("PAUSED")),FLinearColor(1,.85f,.3f),W*.5f-40,130,GEngine->GetMediumFont(),1.f);
}
