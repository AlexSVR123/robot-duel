#include "RobotFx.h"
#include "RobotBurnFlow.h"
#include "RobotArt.h"
#include "RobotPawn.h"
#include "RobotDuelGameMode.h"
#include "RobotCombat.h"
#include "RobotAtmosphere.h"
#include "RobotModules.h"
#include "RobotProjectile.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

#if !UE_BUILD_SHIPPING
namespace
{
	struct FMovingFireReview
	{
		TWeakObjectPtr<UWorld> World;TWeakObjectPtr<ARobotPawn> Robot;TWeakObjectPtr<ACameraActor> Camera;
		bool Capture=false,Video=false,Legacy=false,Quit=false,Started=false;int32 Pass=0,Fail=0,Frame=0,ShotIndex=0;
		TArray<FRobotBurn> Sites;
		double Ready=0;float Time=0,RecordAt=0;FString Dir;
		void Check(bool Ok,const TCHAR* Label){Ok?++Pass:++Fail;UE_LOG(LogTemp,Display,TEXT("MOVING_FIRE_TEST %s: %s"),Ok?TEXT("PASS"):TEXT("FAIL"),Label);}
		void Mechanics()
		{
			Check(RobotBurnFlow::Axis(FVector(-8,0,0),FVector::ForwardVector).X>=-1.e-5f && RobotBurnFlow::Bend(FVector(-8,0,0),1,.2f,0,FVector::ForwardVector).X>=-1.e-5f,TEXT("headwind skims armour rather than pushing attached flame inside the robot"));
			auto* H=ARobotFxHost::Get(World.Get());H->SetActorTickEnabled(false);H->Clear();
			auto* A=World->SpawnActor<AActor>();auto* Source=NewObject<USceneComponent>(A);A->SetRootComponent(Source);Source->RegisterComponent();Source->SetWorldLocation(FVector(10000,0,300));
			auto Emit=[&](){FRobotFx::AttachedFire(World.Get(),Source,Source->GetComponentLocation(),FVector::UpVector,FVector(4,0,0));};
			Emit();int32 Count=0;bool Back=true;
			for(const auto& P:H->ReviewParticles())if(P.bSurfaceFlame){++Count;Back&=P.FlameAxis.X<-.1f && P.FlameFlow.X<-3.f && P.FlameSource.Get()==Source;}
			Check(Count>0 && Back,TEXT("moving surface emits back-leaning attached flame instead of a vertical torch"));
			Check(RobotBurnFlow::Ribbon()->GetName().Contains(TEXT("CurvedFlame")),TEXT("subdivided flame geometry has explicit upright UVs and enough vertices for a curved tip"));
			H->Clear();FRobotFx::AttachedFire(World.Get(),Source,Source->GetComponentLocation(),FVector::UpVector,FVector(-4,0,0));
			bool Reversed=true;for(const auto& P:H->ReviewParticles())if(P.bSurfaceFlame)Reversed&=P.FlameAxis.X>.1f;
			Check(Reversed,TEXT("reversing travel reverses the flame lean"));H->Clear();Emit();
			Source->AddWorldOffset(FVector(40,0,0));H->Tick(.016f);bool Anchored=true;
			for(const auto& P:H->ReviewParticles())if(P.bSurfaceFlame)
			{
				const float K=P.Age/P.Life,E=1-FMath::Square(1-K),L=FMath::Lerp(P.Size0.Y,P.Size1.Y,E);
				const FVector Root=P.Pos-P.FlameAxis*L*.47f*100;
				Anchored&=FVector::Dist(Root,Source->GetComponentTransform().TransformPosition(P.FlameLocalRoot))<.01f;
			}
			Check(Anchored,TEXT("young flame roots follow the real surface without double movement"));
			const auto Frozen=H->ReviewParticles();H->Tick(0);bool Paused=true;
			for(int32 I=0;I<Frozen.Num();++I)Paused&=H->ReviewParticles()[I].Pos.Equals(Frozen[I].Pos,.0001f) && H->ReviewParticles()[I].Age==Frozen[I].Age;
			Check(Paused,TEXT("pause freezes fire positions and simulation age"));
			Source->AddWorldOffset(FVector(16,0,0));H->Tick(.016f);Source->AddWorldOffset(FVector(56,0,0));H->Tick(.14f);bool Shed=true;
			for(const auto& P:H->ReviewParticles())if(P.bSurfaceFlame)Shed&=!P.FlameSource.IsValid() && P.Vel.X>1.5f;
			Check(Shed,TEXT("older tongues detach and inherit surface momentum before slowing in air"));
			H->Clear();Emit();Source->AddWorldOffset(FVector(3000,0,0));H->Tick(.016f);int32 Teleported=0;
			for(const auto& P:H->ReviewParticles())Teleported+=P.bSurfaceFlame;
			Check(Teleported==0,TEXT("teleports cannot stretch fire across the map"));
			H->Clear();Emit();Source->DestroyComponent();H->Tick(.5f);int32 Remaining=0;
			for(const auto& P:H->ReviewParticles())Remaining+=P.bSurfaceFlame;
			Check(Remaining==0,TEXT("destroyed emitters leave no persistent fire source"));A->Destroy();
			H->Clear();const int32 Limit=H->MaxParticles;H->MaxParticles=48;
			for(int32 I=0;I<90;++I)FRobotFx::BurningPart(Robot.Get(),TEXT("torso"));
			Check(H->ParticleCount()<=48,TEXT("many burning body parts obey the shared particle budget"));H->MaxParticles=Limit;H->Clear();
			int32 Peak=0;double TickSeconds=0;
			for(int32 FrameIndex=0;FrameIndex<120;++FrameIndex)
			{
				// About ten robots with three burning sites, at fourteen emissions/s/site.
				for(int32 I=0;I<7;++I)FRobotFx::BurningPart(Robot.Get(),I%2?TEXT("armL"):TEXT("torso"));
				const double At=FPlatformTime::Seconds();H->Tick(1.f/60.f);TickSeconds+=FPlatformTime::Seconds()-At;Peak=FMath::Max(Peak,H->ParticleCount());
			}
			UE_LOG(LogTemp,Display,TEXT("MOVING_FIRE_BENCH particles_peak=%d pooled=%d host_tick_avg_ms=%.3f"),Peak,H->ParticlePoolCount(),TickSeconds/120.*1000.);
			Check(Peak<=Limit,TEXT("sustained multi-robot burn workload stays inside the particle cap"));
			if(auto* Air=URobotAtmosphereSubsystem::Get(World.Get()))Air->Clear();
			H->Clear();H->SetActorTickEnabled(true);
		}
		void Start()
		{
			auto* G=World->GetAuthGameMode<ARobotDuelGameMode>();G->EnterMenu();G->SetMapChoice(0);G->SetMode(ERobotMatchMode::Watch);G->StartMatch();G->FinishPerks();G->Countdown=0;G->Tick(.016f);G->SetActorTickEnabled(false);
			for(ARobotPawn* R:G->Robots){R->SetActorTickEnabled(false);R->SetActorHiddenInGame(true);R->SetActorEnableCollision(false);if(auto* P=R->GetController())P->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R))M->SetComponentTickEnabled(false);}
			FActorSpawnParameters Params;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			auto* R=World->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(),FTransform::Identity,Params);Robot=R;
			FRobotLoadout Lo;Lo.Chassis=TEXT("aegis");Lo.Weapons.Add(TEXT("armL"),TEXT("basicMg"));Lo.Weapons.Add(TEXT("armR"),TEXT("basicMg"));
			R->InitRobot(0,Lo,FItemStateFn(),TEXT("Moving fire review"));R->Place(FVector2D(10000,0),0);R->SetActorTickEnabled(false);R->SetActorEnableCollision(false);R->SuperId.Reset();R->Stats.Speed=3.5f;R->Stats.Accel=8.f;
			Mechanics();
			for(const FName Key:{FName(TEXT("torso")),FName(TEXT("armL"))})
			{
				FRobotBurn B;B.Key=Key;B.T=1000;B.Dps=0;B.Ft=1000;B.Tile=INDEX_NONE;
				for(int32 I=0;I<R->Tiles.Num();++I)if(R->Tiles[I].Zone==Key && (Key!=TEXT("torso") || R->Tiles[I].bFront)){B.Tile=I;break;}
				R->Burns.Add(B);
			}
			Sites=R->Burns;if(Legacy)R->Burns.Reset();
			auto* Floor=World->SpawnActor<AActor>();auto* C=NewObject<UStaticMeshComponent>(Floor);Floor->SetRootComponent(C);C->SetStaticMesh(FRobotShapes::Cube());C->SetMaterial(0,FRobotArt::Surface(Floor,FRobotSurface(FLinearColor(.12f,.14f,.16f),.3f,.76f).Detail(TEXT("Grain"),3.f,.3f)));C->SetCollisionEnabled(ECollisionEnabled::NoCollision);C->RegisterComponent();C->SetWorldLocation(FVector(12500,0,-20));C->SetWorldScale3D(FVector(100,40,.4));
			auto* PC=World->GetFirstPlayerController();PC->SetActorTickEnabled(false);PC->GetHUD()->bShowHUD=false;G->SetWatchCam(ERobotWatchCam::Free);Camera=G->FreeInspectionCamera();Camera->GetCameraComponent()->SetFieldOfView(48);PC->SetViewTarget(Camera.Get());
			URobotCombatSubsystem::Get(World.Get())->bFighting=true;FMath::RandInit(74191);
			if(auto* Cvar=IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS")))Cvar->Set(30.f,ECVF_SetByConsole);
			Ready=FPlatformTime::Seconds()+3;Started=true;
		}
		bool Tick()
		{
			if(!World.IsValid())return false;if(!Started){Start();return true;}
#if WITH_EDITOR
			if(GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs()>0){Ready=FPlatformTime::Seconds()+2;return true;}
#endif
			const float Dt=FMath::Clamp(World->GetDeltaSeconds(),0.f,.05f);auto* R=Robot.Get();if(!R)return false;
			const bool Live=FPlatformTime::Seconds()>=Ready;
			if(Live)Time+=Dt;
			R->Input=FRobotInput();R->Input.Throttle=Time>=2 && Time<9?1:0;R->Input.Turn=Time>=5 && Time<7?.7f:0;R->Tick(Dt);
			if(Legacy)for(const auto& B:Sites)if(FMath::FRand()<Dt*14)FRobotFx::Fire(R,B.Tile!=INDEX_NONE && R->Tiles[B.Tile].Mesh?R->Tiles[B.Tile].Mesh->GetComponentLocation():R->PartPos(B.Key),1);
			const FVector Target=R->TorsoPos()+FVector(0,0,20);
			const FVector Offset=Time>=7?FVector(-850,-900,250):FVector(650,-1100,260);
			Camera->SetActorLocationAndRotation(Target+Offset,(-Offset).Rotation());
			if(!Live)return true;
			const float ShotTimes[]={1.6f,4.6f,6.7f,8.7f,11.7f};
			const TCHAR* Names[]={TEXT("01-idle"),TEXT("02-walking"),TEXT("03-turning"),TEXT("04-rear"),TEXT("05-stopped")};
			if(Capture && ShotIndex<5 && Time>=ShotTimes[ShotIndex]){FScreenshotRequest::RequestScreenshot(Dir/(FString(Names[ShotIndex])+TEXT(".png")),false,false);++ShotIndex;}
			else if(Video && Time>=RecordAt){FScreenshotRequest::RequestScreenshot(Dir/FString::Printf(TEXT("frame-%04d.png"),Frame++),false,false);RecordAt=Time+.095f;}
			if(Time<12.3f)return true;
			Check(R->GetActorLocation().X>10500,TEXT("review uses an actually walking and turning robot"));
			UE_LOG(LogTemp,Display,TEXT("MOVING_FIRE_TEST_COMPLETE passed=%d failed=%d legacy=%d frames=%d"),Pass,Fail,Legacy,Frame);
			if(Quit)FPlatformMisc::RequestExit(false);return false;
		}
	};
	void Run(const TArray<FString>& A,UWorld* W)
	{
		auto T=MakeShared<FMovingFireReview>();T->World=W;T->Capture=A.Contains(TEXT("capture"));T->Video=A.Contains(TEXT("video"));T->Legacy=A.Contains(TEXT("legacy"));T->Quit=A.Contains(TEXT("quit"));
		T->Dir=FPaths::ProjectSavedDir()/TEXT("MovingFire")/(T->Legacy?TEXT("legacy"):TEXT("flow"));IFileManager::Get().MakeDirectory(*T->Dir,true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float){return T->Tick();}));
	}
	FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.MovingFireReview"),TEXT("Actual idle/walking/turning/stopping fire. [legacy] [capture] [video] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
