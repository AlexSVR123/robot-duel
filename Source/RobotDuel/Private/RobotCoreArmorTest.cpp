// Native Core-panel checks and a controlled, repeatable multi-robot firing workload.
// Performance uses actual wall intervals and engine thread timers; never fixed simulation Dt.
#include "RobotCoreArmor.h"
#include "RobotWeaponRange.h"
#include "RobotProjectile.h"
#include "RobotCombat.h"
#include "RobotDuelGameMode.h"
#include "RobotModules.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "RenderTimer.h"
#include "TimerManager.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	FActorSpawnParameters CoreSpawnParams(){FActorSpawnParameters P;P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;return P;}
	void QuietRobot(ARobotPawn* R,bool Hidden)
	{
		if(!R)return;
		if(auto* C=R->GetController()){C->SetActorTickEnabled(false);C->UnPossess();}
		R->SetActorTickEnabled(false);R->Stats.Modules.Reset();R->SuperId.Reset();R->Input=FRobotInput();
		if(auto* M=URobotModuleComponent::Of(R))
		{
			M->SetComponentTickEnabled(false);if(M->ShieldUp())M->CollapseShield();
			for(ARobotDrone* D:M->Drones)if(IsValid(D))D->Destroy();M->Drones.Reset();
		}
		if(Hidden){R->bSafe=true;R->SetActorHiddenInGame(true);R->SetActorEnableCollision(false);}
	}
	int32 FrontTile(ARobotPawn* R,int32 Offset=0)
	{
		TArray<int32> Front;
		for(int32 I=0;I<R->Tiles.Num();++I)if(R->Tiles[I].Zone==TEXT("torso") && R->Tiles[I].bFront && R->Tiles[I].bAlive && R->Tiles[I].Mesh)Front.Add(I);
		return Front.IsEmpty()?INDEX_NONE:Front[Offset%Front.Num()];
	}
	FVector TileCentre(ARobotPawn* R,int32 I){return R->Tiles[I].Mesh->Bounds.Origin;}
	FVector TileNormal(ARobotPawn* R,int32 I){return R->Tiles[I].Mesh->GetForwardVector().GetSafeNormal();}
	struct FCoreScene
	{
		TWeakObjectPtr<UWorld> World;
		TArray<TWeakObjectPtr<ARobotPawn>> Targets;
		TArray<TWeakObjectPtr<ARobotRangeEmitter>> Sources;
		TArray<TWeakObjectPtr<AActor>> Props;
		FString Directory;
		bool bQuit=false,bCapture=false;
		void StopFire(){for(auto S:Sources)if(S.IsValid())S->Input.bFireL=S->Input.bFireR=S->Input.bFireS=false;}
		void Cleanup(){StopFire();for(auto A:Targets)if(A.IsValid())A->Destroy();for(auto A:Sources)if(A.IsValid())A->Destroy();for(auto A:Props)if(A.IsValid())A->Destroy();Targets.Reset();Sources.Reset();Props.Reset();}
		void Capture(const FString& Name){if(bCapture)FScreenshotRequest::RequestScreenshot(Directory/(Name+TEXT(".png")),true,false);}
		void Finish()
		{
			StopFire();auto* W=World.Get();if(!W)return;
			FTimerHandle Tail;const bool Quit=bQuit;
			W->GetTimerManager().SetTimer(Tail,[W,Quit]{if(Quit)FPlatformMisc::RequestExit(false);else if(auto* G=W->GetAuthGameMode<ARobotDuelGameMode>())G->SetSimulationSpeed(0.f);},.5f,false);
		}
		bool Setup(UWorld* W,int32 Count,bool Dynamic)
		{
			World=W;auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();if(!G)return false;
			if(auto* Lab=ARobotWeaponRange::Find(W))Lab->Destroy();
			G->Mode=ERobotMatchMode::Watch;G->bLargeMap=false;G->EnterMenu();G->State=ERobotMatchState::Fight;G->SetSimulationSpeed(1.f);
			for(ARobotPawn* R:G->Robots)QuietRobot(R,true);
			if(auto* V=IConsoleManager::Get().FindConsoleVariable(TEXT("rd.CoreDynamicArmor")))V->Set(Dynamic?1:0,ECVF_SetByCode);else return false;
			URobotCombatSubsystem::Get(W)->bFighting=true;G->SetWatchCam(ERobotWatchCam::Free);
			for(int32 I=0;I<Count;++I)
			{
				auto* R=W->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(),FTransform::Identity,CoreSpawnParams());
				FRobotLoadout L;L.Chassis=TEXT("titan");L.Armor=TEXT("heavy");L.Reactor=TEXT("heavy");
				R->InitRobot(1,L,FItemStateFn(),FString::Printf(TEXT("Core target %d"),I+1));
				QuietRobot(R,false);R->Place(FVector2D(0,-18000.f+(I-(Count-1)*.5f)*900.f),0.f);R->bSafe=false;Targets.Add(R);
				const int32 Tile=FrontTile(R);if(Tile==INDEX_NONE)return false;
				const FVector At=TileCentre(R,Tile),Origin=At+TileNormal(R,Tile)*800.f;
				auto* S=W->SpawnActor<ARobotRangeEmitter>(ARobotRangeEmitter::StaticClass(),FTransform::Identity,CoreSpawnParams());
				S->BuildEmitter(Origin,At,{TEXT("mg")});S->AimTarget.Robot=R;S->AimTarget.Key=TEXT("torso");Sources.Add(S);
			}
			const FVector Centre(0,-18000,370);
			if(auto* Camera=G->FreeInspectionCamera())
			{
				// Keep all firing lanes inside the camera frustum at 4/8 targets.
				const FVector Eye=Centre+FVector(1400.f+Count*750.f,-350.f,450.f+Count*90.f);
				Camera->SetActorLocationAndRotation(Eye,(Centre-Eye).Rotation());Camera->GetCameraComponent()->SetFieldOfView(55.f);
			}
			auto* Floor=W->SpawnActor<AActor>();Props.Add(Floor);auto* M=NewObject<UStaticMeshComponent>(Floor);Floor->SetRootComponent(M);Floor->AddInstanceComponent(M);
			M->SetMobility(EComponentMobility::Movable);M->SetStaticMesh(FRobotShapes::Cube());M->SetWorldScale3D(FVector(40,Count*10+10,.2f));M->SetMaterial(0,FRobotArt::Surface(Floor,FRobotSurface(FLinearColor(.13f,.15f,.18f),.1f,.8f)));M->SetCollisionProfileName(TEXT("BlockAll"));M->RegisterComponent();M->SetWorldLocation(Centre-FVector(0,0,380));
			auto* Lamp=W->SpawnActor<AActor>();Props.Add(Lamp);auto* Light=NewObject<UPointLightComponent>(Lamp);Lamp->SetRootComponent(Light);
			Light->SetMobility(EComponentMobility::Movable);Light->SetIntensityUnits(ELightUnits::Candelas);Light->SetIntensity(3500.f);Light->SetAttenuationRadius(9000.f);Light->SetSourceRadius(200.f);Light->SetCastShadows(false);Light->RegisterComponent();Light->SetWorldLocation(Centre+FVector(900,-300,1500));
			IFileManager::Get().MakeDirectory(*Directory,true);FMath::RandInit(17171);return true;
		}
	};
	struct FCoreFunctional : FCoreScene
	{
		FTimerHandle Timer;int32 Phase=0,Passed=0,Failed=0,Tile=INDEX_NONE,Shots=0;
		float ReadyAt=0.f,Started=0.f,CoreBefore=0.f,IntactPath=0.f;FVector LocalAim=FVector::ZeroVector;
		ARobotPawn* R()const{return Targets.IsEmpty()?nullptr:Targets[0].Get();}
		URobotCoreArmor* Panel()const{return R() && R()->Tiles.IsValidIndex(Tile)?R()->Tiles[Tile].CoreArmor.Get():nullptr;}
		FVector Aim()const{return R()->Tiles[Tile].Mesh->GetComponentTransform().TransformPosition(LocalAim);}
		FVector Direction()const{return -TileNormal(R(),Tile);}
		FVector Origin()const{return Aim()-Direction()*800.f;}
		void Check(bool Good,const FString& Name){Good?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("CORE_ARMOR_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),*Name);}
		bool Trace(FHitResult& H)const{return URobotCombatSubsystem::Get(World.Get())->FirstHit(Origin(),Direction(),20.f,Sources[0].Get(),H);}
		void Shoot(const TCHAR* Id)
		{
			FRobotShot Shot;Shot.Def=URobotDuelDataSubsystem::D(World.Get()).Weapons.FindChecked(Id);Shot.Pen=Shot.Def.Pen;Shot.Damage=Shot.Def.Damage;Shot.bNoMods=true;
			auto* C=URobotCombatSubsystem::Get(World.Get());
			if(Shot.Def.Speed>0)C->SpawnProjectile(Sources[0].Get(),Shot,Origin(),Direction());else C->Hitscan(Sources[0].Get(),Shot,Origin(),Direction());
			++Shots;ReadyAt=World->GetTimeSeconds()+.12f;
		}
		bool SelectVisibleTile(int32 Skip=INDEX_NONE)
		{
			for(int32 I=0;I<R()->Tiles.Num();++I)
			{
				const auto& T=R()->Tiles[I];if(I==Skip || T.Zone!=TEXT("torso") || !T.bFront || !T.bAlive || !T.Mesh)continue;
				Tile=I;LocalAim=T.Mesh->GetComponentTransform().InverseTransformPosition(T.Mesh->Bounds.Origin);FHitResult H;
				if(Trace(H)){const auto* Z=R()->ZoneOf(H.GetComponent());if(H.GetActor()==R() && Z && Z->Tile==I)return true;}
			}
			return false;
		}
		void End()
		{
			if(auto* W=World.Get())W->GetTimerManager().ClearTimer(Timer);
			FFileHelper::SaveStringToFile(FString::Printf(TEXT("passed,failed,native_rounds\n%d,%d,%d\n"),Passed,Failed,Shots),*(Directory/TEXT("checks.csv")));
			UE_LOG(LogTemp,Display,TEXT("CORE_ARMOR_TEST_COMPLETE passed=%d failed=%d native_rounds=%d"),Passed,Failed,Shots);Finish();
		}
		void Step()
		{
			if(!World.IsValid() || !R() || !Sources[0].IsValid()){Check(false,TEXT("native actors survive"));End();return;}
			const float Now=World->GetTimeSeconds();if(Now<ReadyAt)return;
			if(Now-Started>40.f){Check(false,TEXT("functional run completes within 40 simulation seconds"));End();return;}
			FHitResult H;
			if(Phase==0)
			{
				const bool Visible=SelectVisibleTile();Check(Visible,TEXT("native world ray first hits a real front Core armor tile"));if(!Visible){End();return;}
				CoreBefore=R()->Torso().Hp;Capture(TEXT("01-intact"));Shoot(TEXT("mg"));Phase=1;return;
			}
			if(Phase==1)
			{
				auto* D=Panel();Check(D && D->Edits>0,TEXT("travelling stock MG round activates and modifies the struck Core panel"));if(!D){End();return;}
				IntactPath=D->ThicknessCm;const float Path=D->MaterialPath(Origin(),Direction());
				Check(Path>0.f && Path<IntactPath-.001f,TEXT("weak impact reduces local surviving metal without immediately opening a hole"));
				Check(Trace(H) && H.GetComponent()==D,TEXT("surviving metal still intercepts the next native ray"));Capture(TEXT("02-shallow-hit"));Phase=2;
			}
			if(Phase==2)
			{
				auto* D=Panel();
				if(D && Shots%16==0)
				{
					const auto& Core=R()->Torso();const FVector ActualDir=Core.ImpactDir.GetSafeNormal(),ActualOrigin=Core.ImpactPoint-ActualDir*1000.f;
					FHitResult ActualHit;const bool ActualContact=URobotCombatSubsystem::Get(World.Get())->FirstHit(ActualOrigin,ActualDir,20.f,Sources[0].Get(),ActualHit);
					UE_LOG(LogTemp,Display,TEXT("CORE_ARMOR_TEST_WEAK rounds=%d edits=%d ideal_path=%.5f actual_path=%.5f remaining=%.5f tile_hp=%.3f core_hp=%.3f actual_hit=%s local_contact=%s actual_dir=%s"),Shots,D->Edits,D->MaterialPath(Origin(),Direction()),D->MaterialPath(ActualOrigin,ActualDir),D->RemainingFraction(),R()->Tiles[Tile].Hp,Core.Hp,ActualContact?*GetNameSafe(ActualHit.GetComponent()):TEXT("none"),*D->GetComponentTransform().InverseTransformPosition(Core.ImpactPoint).ToString(),*ActualDir.ToString());
				}
				if(!D || !R()->Tiles[Tile].bAlive){Check(false,TEXT("repeated local weak impacts breach locally before the entire tile disappears"));Phase=4;}
				else if(D->MaterialPath(Origin(),Direction())<.02f)
				{
					Check(D->RemainingFraction()>.75f,TEXT("repeated native MG impacts open a local hole while most of the panel remains"));
					Check(Trace(H) && H.GetActor()==R() && H.GetComponent()!=D,TEXT("live native ray passes through the missing metal"));
					CoreBefore=R()->Torso().Hp;Shoot(TEXT("mg"));Phase=3;return;
				}
				else if(Shots>=160){Check(false,TEXT("repeated weak fire breaches within 160 stock rounds"));Phase=4;}
				else {Shoot(TEXT("mg"));return;}
			}
			if(Phase==3)
			{
				Check(R()->Torso().Hp<CoreBefore,TEXT("next native projectile damages the exposed Core through the hole"));
				auto* D=Panel();const FVector Adjacent=D->GetComponentTransform().TransformPosition(FVector(0,D->WidthCm*.32f,D->HeightCm*.30f));
				const FVector N=D->GetForwardVector();
				Check(FMath::IsNearlyEqual(D->MaterialPath(Adjacent+N*200.f,-N),D->ThicknessCm,.1f),TEXT("distant intact metal retains its original thickness"));Capture(TEXT("03-repeated-breach"));Phase=4;ReadyAt=Now+.1f;return;
			}
			if(Phase==4)
			{
				const int32 Previous=Tile;const bool Visible=SelectVisibleTile(Previous);Check(Visible,TEXT("another intact Core tile is available for the high-energy test"));if(!Visible){End();return;}
				CoreBefore=R()->Torso().Hp;Shoot(TEXT("gauss"));auto* D=Panel();
				Check(D && D->MaterialPath(Origin(),Direction())<.02f,TEXT("native gauss creates an authoritative hole synchronously"));
				Check(D && Trace(H) && H.GetActor()==R() && H.GetComponent()!=D,TEXT("same-frame native ray bypasses the hole before background mesh commit"));
				Check(R()->Torso().Hp<CoreBefore,TEXT("residual gauss penetration damages the real Core once"));
				if(!D){End();return;}
				R()->SetActorLocation(R()->GetActorLocation()+FVector(1200,500,0));R()->AddActorWorldRotation(FRotator(0,63,0));
				Check(D->MaterialPath(Origin(),Direction())<.02f && Trace(H) && H.GetComponent()!=D,TEXT("the live hole follows a translated and rotated robot while mesh work is pending"));
				const FVector N=D->GetForwardVector(),Q=D->GetComponentTransform().TransformPosition(FVector(0,D->WidthCm*.30f,D->HeightCm*.30f));
				Check(FMath::IsNearlyEqual(D->MaterialPath(Q,N),D->ThicknessCm*.5f,.15f),TEXT("a ray beginning inside intact armor counts only the remaining half thickness"));
				const FVector Diagonal=D->GetComponentTransform().TransformPosition(FVector(0,D->WidthCm*.25f,D->HeightCm*.25f));
				Check(FMath::IsNearlyEqual(D->MaterialPath(Diagonal+N*200.f,-N),D->ThicknessCm,.15f),TEXT("shared grid edges do not double-count material"));
				const FVector Grazing=(-N*.5f+D->GetRightVector()*.8660254f).GetSafeNormal();
				const float GrazingPath=D->MaterialPath(Q-Grazing*200.f,Grazing);
				Check(FMath::IsFinite(GrazingPath) && GrazingPath>=0.f && GrazingPath<=D->ThicknessCm*2.f+.3f,TEXT("grazing traversal across cells is finite and bounded by geometric thickness"));
				if(auto* G=World->GetAuthGameMode<ARobotDuelGameMode>())if(auto* Camera=G->FreeInspectionCamera())
				{
					const FVector Focus=D->GetComponentLocation(),Eye=Focus+N*650.f+D->GetRightVector()*180.f+FVector(0,0,100);
					Camera->SetActorLocationAndRotation(Eye,(Focus-Eye).Rotation());Camera->GetCameraComponent()->SetFieldOfView(45.f);
					for(auto A:Props)if(A.IsValid())if(auto* Light=A->FindComponentByClass<UPointLightComponent>())
					{
						Light->SetWorldLocation(Focus+N*500.f+FVector(0,0,500));Light->SetIntensity(6000.f);
					}
				}
				ReadyAt=Now+.5f;Phase=5;return;
			}
			if(Phase==5)
			{
				auto* D=Panel();if(D && (D->PendingJobs>0 || D->AppliedRevision!=D->Revision) && Now<ReadyAt+3.f)return;
				Check(D && D->Triangles>0 && D->PendingJobs==0 && D->AppliedRevision==D->Revision,TEXT("background mesh work settles to the latest authoritative revision"));
				bool Valid=false,Closed=false;if(D)D->ProcessMesh([&](const UE::Geometry::FDynamicMesh3& Mesh){Valid=Mesh.CheckValidity();Closed=Mesh.IsClosed();});
				Check(Valid && Closed,TEXT("resulting render mesh remains valid and closed after perforation"));Capture(TEXT("04-core-hole"));End();
			}
		}
	};
	struct FCoreBench : FCoreScene
	{
		FDelegateHandle TickHandle;int32 Count=1,Frames=0;float Seconds=10.f,Warmup=2.f;bool bDynamic=true,bStarted=false;
		double SetupWall=0,LastWall=0,MeasureWall=0;TArray<double> WallFrames,AppFrames,GameFrames,CriticalFrames,RenderFrames,BuildSamples,CommitSamples,CollisionSamples,ImpactSamples;
		TArray<FString> Rows;TMap<URobotCoreArmor*,int32> SeenRevision,SeenEdits;
		static double Pct(TArray<double> Values,double P){if(Values.IsEmpty())return 0;Values.Sort();return Values[FMath::Clamp(FMath::CeilToInt((Values.Num()-1)*P),0,Values.Num()-1)];}
		void End()
		{
			FWorldDelegates::OnWorldPostActorTick.Remove(TickHandle);StopFire();
			int32 Shots=0,Hits=0,Alive=0;for(auto S:Sources)if(S.IsValid()){Shots+=S->Tally.Shots;Hits+=S->Tally.Hits;}for(auto R:Targets)if(R.IsValid() && !R->IsOut())++Alive;
			const FString Header=TEXT("frame,wall_ms,app_delta_ms,world_delta_ms,game_thread_ms,game_critical_ms,render_thread_ms,panels,triangles,pending,edits,holes,native_shots,native_hits,last_build_max_ms,last_commit_max_ms,last_collision_max_ms,last_impact_max_ms\n");
			FFileHelper::SaveStringToFile(Header+FString::Join(Rows,TEXT("\n"))+TEXT("\n"),*(Directory/TEXT("frames.csv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			const FString Summary=FString::Printf(TEXT("dynamic,targets,duration_wall_s,frames,native_shots,native_hits,targets_alive,wall_p50_ms,wall_p95_ms,wall_p99_ms,wall_max_ms,game_p50_ms,game_p95_ms,game_p99_ms,game_max_ms,critical_p99_ms,render_p99_ms,app_delta_p99_ms,observed_builds,build_p95_ms,build_max_ms,commit_p95_ms,commit_max_ms,collision_max_ms,impact_max_ms\n%d,%d,%.3f,%d,%d,%d,%d,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%d,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f\n"),bDynamic,Count,FPlatformTime::Seconds()-MeasureWall,Frames,Shots,Hits,Alive,Pct(WallFrames,.5),Pct(WallFrames,.95),Pct(WallFrames,.99),Pct(WallFrames,1),Pct(GameFrames,.5),Pct(GameFrames,.95),Pct(GameFrames,.99),Pct(GameFrames,1),Pct(CriticalFrames,.99),Pct(RenderFrames,.99),Pct(AppFrames,.99),BuildSamples.Num(),Pct(BuildSamples,.95),Pct(BuildSamples,1),Pct(CommitSamples,.95),Pct(CommitSamples,1),Pct(CollisionSamples,1),Pct(ImpactSamples,1));
			FFileHelper::SaveStringToFile(Summary,*(Directory/TEXT("summary.csv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			UE_LOG(LogTemp,Display,TEXT("CORE_ARMOR_BENCH_COMPLETE dynamic=%d targets=%d frames=%d shots=%d hits=%d alive=%d wall_p50=%.3f wall_p95=%.3f wall_p99=%.3f wall_max=%.3f game_p99=%.3f build_max=%.3f commit_max=%.3f csv=%s"),bDynamic,Count,Frames,Shots,Hits,Alive,Pct(WallFrames,.5),Pct(WallFrames,.95),Pct(WallFrames,.99),Pct(WallFrames,1),Pct(GameFrames,.99),Pct(BuildSamples,1),Pct(CommitSamples,1),*(Directory/TEXT("summary.csv")));
			Capture(TEXT("finished"));Finish();
		}
		void Step(UWorld* W,float Dt)
		{
			if(W!=World.Get())return;const double Now=FPlatformTime::Seconds();
			if(!bStarted)
			{
				if(Now-SetupWall<Warmup)return;
				bStarted=true;MeasureWall=LastWall=Now;FMath::RandInit(17171);
				for(auto S:Sources)if(S.IsValid())S->Input.bFireL=true;
				UE_LOG(LogTemp,Display,TEXT("CORE_ARMOR_BENCH_START dynamic=%d targets=%d duration=%.1f warmup=%.1f actual_wall_clock=yes fixed_step=%d"),bDynamic,Count,Seconds,Warmup,FApp::UseFixedTimeStep());return;
			}
			const double Wall=(Now-LastWall)*1000.;LastWall=Now;
			if(Now-MeasureWall>=Seconds){End();return;}
			for(int32 I=0;I<Targets.Num();++I)if(Targets[I].IsValid() && Sources[I].IsValid())
			{
				auto* R=Targets[I].Get();const int32 Idx=FrontTile(R,FMath::FloorToInt((Now-MeasureWall)*2.5)+I*3);
				if(Idx!=INDEX_NONE){Sources[I]->Input.Aim=TileCentre(R,Idx);Sources[I]->AimTarget.Robot=R;Sources[I]->AimTarget.Key=TEXT("torso");}
			}
			int32 Panels=0,Tris=0,Pending=0,Edits=0,Holes=0,Shots=0,Hits=0;float BuildMax=0,CommitMax=0,CollisionMax=0,ImpactMax=0;
			for(auto R:Targets)if(R.IsValid())for(const auto& T:R->Tiles)if(auto* D=T.CoreArmor.Get())
			{
				++Panels;Tris+=D->Triangles;Pending+=D->PendingJobs;Edits+=D->Edits;Holes+=D->Holes;
				BuildMax=FMath::Max(BuildMax,D->LastBuildMs);CommitMax=FMath::Max(CommitMax,D->LastCommitMs);CollisionMax=FMath::Max(CollisionMax,D->LastCollisionMs);ImpactMax=FMath::Max(ImpactMax,D->LastImpactMs);
				if(D->AppliedRevision>SeenRevision.FindRef(D)){BuildSamples.Add(D->LastBuildMs);CommitSamples.Add(D->LastCommitMs);CollisionSamples.Add(D->LastCollisionMs);SeenRevision.Add(D,D->AppliedRevision);}
				if(D->Edits>SeenEdits.FindRef(D)){ImpactSamples.Add(D->LastImpactMs);SeenEdits.Add(D,D->Edits);}
			}
			for(auto S:Sources)if(S.IsValid()){Shots+=S->Tally.Shots;Hits+=S->Tally.Hits;}
			const double Game=FPlatformTime::ToMilliseconds(GGameThreadTime),Critical=FPlatformTime::ToMilliseconds(GGameThreadTimeCriticalPath),Render=FPlatformTime::ToMilliseconds(GRenderThreadTime),App=FApp::GetDeltaTime()*1000.;
			WallFrames.Add(Wall);AppFrames.Add(App);GameFrames.Add(Game);CriticalFrames.Add(Critical);RenderFrames.Add(Render);
			Rows.Add(FString::Printf(TEXT("%d,%.4f,%.4f,%.4f,%.4f,%.4f,%.4f,%d,%d,%d,%d,%d,%d,%d,%.4f,%.4f,%.4f,%.4f"),++Frames,Wall,App,Dt*1000.f,Game,Critical,Render,Panels,Tris,Pending,Edits,Holes,Shots,Hits,BuildMax,CommitMax,CollisionMax,ImpactMax));
		}
	};
	TSharedPtr<FCoreFunctional> Functional;
	TSharedPtr<FCoreBench> Bench;
	void CleanPrevious()
	{
		if(Functional.IsValid()){if(Functional->World.IsValid())Functional->World->GetTimerManager().ClearTimer(Functional->Timer);Functional->Cleanup();Functional.Reset();}
		if(Bench.IsValid()){FWorldDelegates::OnWorldPostActorTick.Remove(Bench->TickHandle);Bench->Cleanup();Bench.Reset();}
	}
	void RunCoreTest(const TArray<FString>& Args,UWorld* W)
	{
		if(!W)return;CleanPrevious();auto T=MakeShared<FCoreFunctional>();T->Directory=FPaths::ProjectSavedDir()/TEXT("CoreArmor/functional");T->bQuit=Args.Contains(TEXT("quit"));T->bCapture=Args.Contains(TEXT("capture"));
		if(!T->Setup(W,1,true)){UE_LOG(LogTemp,Error,TEXT("CORE_ARMOR_TEST setup failed"));if(T->bQuit)FPlatformMisc::RequestExit(false);return;}
		// The menu's two hidden showcase robots are not the native Titan test actor.
		// Keep their unrelated HUD panels out of these inspection captures only.
		if(T->bCapture && T->bQuit)if(auto* PC=W->GetFirstPlayerController())if(auto* HUD=PC->GetHUD())HUD->bShowHUD=false;
		T->Started=W->GetTimeSeconds();T->ReadyAt=T->Started+1.f;Functional=T;W->GetTimerManager().SetTimer(T->Timer,[T]{T->Step();},.025f,true);
	}
	void RunCoreBench(const TArray<FString>& Args,UWorld* W)
	{
		if(!W)return;CleanPrevious();auto T=MakeShared<FCoreBench>();T->bDynamic=!Args.Contains(TEXT("baseline"));T->bQuit=Args.Contains(TEXT("quit"));T->bCapture=Args.Contains(TEXT("capture"));
		int32 Numeric=0;for(const FString& A:Args)if(A.IsNumeric()){if(Numeric++==0)T->Count=FMath::Clamp(FCString::Atoi(*A),1,8);else T->Seconds=FMath::Clamp(FCString::Atof(*A),5.f,30.f);}
		T->Directory=FPaths::ProjectSavedDir()/FString::Printf(TEXT("CoreArmor/bench-%s-%d"),T->bDynamic?TEXT("dynamic"):TEXT("baseline"),T->Count);
		if(FApp::UseFixedTimeStep()){UE_LOG(LogTemp,Error,TEXT("CORE_ARMOR_BENCH refused: fixed timestep cannot measure normal-speed performance"));if(T->bQuit)FPlatformMisc::RequestExit(false);return;}
		if(!T->Setup(W,T->Count,T->bDynamic)){UE_LOG(LogTemp,Error,TEXT("CORE_ARMOR_BENCH setup failed"));if(T->bQuit)FPlatformMisc::RequestExit(false);return;}
		T->SetupWall=FPlatformTime::Seconds();Bench=T;
		T->TickHandle=FWorldDelegates::OnWorldPostActorTick.AddLambda([T](UWorld* World,ELevelTick,float Dt){T->Step(World,Dt);});
	}
	FAutoConsoleCommandWithWorldAndArgs CoreTestCommand(TEXT("rd.CoreArmorTest"),TEXT("Native kinetic damage against actual Core armor: local thinning, repeated fire, immediate hole bypass, transformed rays and mesh validity. [capture] [quit]."),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunCoreTest));
	FAutoConsoleCommandWithWorldAndArgs CoreBenchCommand(TEXT("rd.CoreArmorBench"),TEXT("Normal-speed native MG workload on 1..8 real robots. [count=1] [wallSeconds=10] [baseline] [capture] [quit]. Use r.VSync 0,t.MaxFPS 0; no fixed timestep."),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunCoreBench));
}
#endif
