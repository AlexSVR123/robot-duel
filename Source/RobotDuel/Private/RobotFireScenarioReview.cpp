// Opt-in rendered fire acceptance scenes. Does not change normal matches.
#if !UE_BUILD_SHIPPING
#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "RobotModules.h"
#include "RobotVillageScenery.h"
#include "RobotAutumnWind.h"
#include "RobotFireAir.h"
#include "RobotNiagaraFire.h"
#include "RobotFx.h"
#include "RobotScars.h"
#include "RobotArt.h"
#include "RobotNet.h"
#include "RobotOnline.h"
#include "RobotPlayerController.h"
#include "RobotWar.h"
#include "NiagaraComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "Containers/Ticker.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

namespace
{
struct FFireScenario : TSharedFromThis<FFireScenario>
{
    TWeakObjectPtr<UGameInstance> GI;
    TWeakObjectPtr<ARobotPawn> Hero;
    TWeakObjectPtr<ACameraActor> Cam;
    TWeakObjectPtr<UStaticMeshComponent> Wall;
    FString Mode,Dir,Shared;
    FVector Origin=FVector::ZeroVector,Target=FVector::ZeroVector,Initial=FVector::ZeroVector;
    FVector Forward=FVector::RightVector,Left=FVector::ForwardVector;
    float Time=0,SampleAt=0,FirstShot=-1,Ignition=-1,Duration=18,NetEpoch=-1;
    int32 Phase=0,Warm=0,Frame=0,Pass=0,Fail=0,PeakBurning=0,LastShots=0;
    bool Video=false,Quit=false,Network=false,Host=false,Late=false,Seeded=false,NotedLate=false,Short=false,GroundReview=false;
    double Began=0;
    UWorld* W()const{return GI.IsValid()?GI->GetWorld():nullptr;}
    ARobotDuelGameMode* G()const{return W()?W()->GetAuthGameMode<ARobotDuelGameMode>():nullptr;}
    void Line(const FString& S)
    {
        UE_LOG(LogTemp,Display,TEXT("FIRE_SCENARIO %s %s"),*Mode,*S);
        FFileHelper::SaveStringToFile(S+TEXT("\n"),*(Dir/TEXT("events.txt")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,&IFileManager::Get(),FILEWRITE_Append);
    }
    void Check(bool Good,const TCHAR* S){Good?++Pass:++Fail;Line(FString(Good?TEXT("PASS "):TEXT("FAIL "))+S);}
    void View(const FVector& Eye,const FVector& Look,float Fov=54.f)
    {
        if(auto* V=W()->GetGameViewport())if(V->Viewport && V->Viewport->GetSizeXY()!=FIntPoint(1280,720))V->Viewport->ResizeFrame(1280,720,EWindowMode::Windowed);
        if(!Cam.IsValid())Cam=W()->SpawnActor<ACameraActor>();
        Cam->SetActorLocationAndRotation(Eye,(Look-Eye).Rotation());
        auto* C=Cam->GetCameraComponent();C->SetFieldOfView(Fov);C->bConstrainAspectRatio=false;
        C->PostProcessSettings.bOverride_MotionBlurAmount=true;C->PostProcessSettings.MotionBlurAmount=0;
        if(auto* PC=W()->GetFirstPlayerController())
        {PC->SetActorTickEnabled(false);if(PC->GetHUD())PC->GetHUD()->bShowHUD=false;PC->SetViewTarget(Cam.Get());if(PC->PlayerCameraManager)PC->PlayerCameraManager->UpdateCamera(.001f);}
    }
    void QuietRobots()
    {
        TArray<ARobotPawn*> All;
        for(TActorIterator<ARobotPawn> It(W());It;++It)All.Add(*It);
        for(auto* R:All)if(IsValid(R) && R!=Hero.Get())
        {
            R->SetActorTickEnabled(false);R->SetActorHiddenInGame(true);R->Input=FRobotInput();
            if(auto* C=R->GetController())C->SetActorTickEnabled(false);
            if(auto* M=URobotModuleComponent::Of(R)){M->SetComponentTickEnabled(false);for(ARobotDrone* D:M->Drones)if(IsValid(D))D->Destroy();M->Drones.Reset();}
        }
    }
    void PlanTrees()
    {
        auto* S=ARobotVillageScenery::Get();TArray<ARobotVillageScenery::FLeafSource> Sources;
        S->LeafSources(FVector::ZeroVector,8500,Sources);
        float Best=-1;
        for(const auto& A:Sources)
        {
            if(A.Radius<180 || A.Leaves<.35f)continue;
            const FVector Aim(A.Centre.X,A.Centre.Y,A.GroundZ+190.f);
            FVector Stand=FVector::ZeroVector;bool Free=false;
            for(int32 Angle=0;Angle<8 && !Free;++Angle)
            {
                Stand=Aim+FVector(FMath::Sin(Angle*PI*.25f),-FMath::Cos(Angle*PI*.25f),0)*650.f;Stand.Z=FRobotGround::Z(Stand);
                if(W()->OverlapBlockingTestByChannel(Stand+FVector(0,0,310),FQuat::Identity,ECC_Visibility,FCollisionShape::MakeBox(FVector(110,110,280))))continue;
                FHitResult Hit;
                if(W()->LineTraceSingleByChannel(Hit,Stand+FVector(0,0,330),Aim,ECC_Visibility) && FVector::Dist(Hit.ImpactPoint,Aim)>220.f)continue;
                Free=true;
            }
            if(!Free)continue;
            int32 Close=0;for(const auto& B:Sources)if(&A!=&B && FVector::Dist2D(A.Centre,B.Centre)<(A.Radius+B.Radius)*.8f+120.f)++Close;
            const float Score=Close*3.f+A.Radius*.001f-FVector(A.Centre.X,A.Centre.Y,0).Size()*.00008f;
            if(Score>Best){Best=Score;Target=Aim;Origin=Stand;}
        }
        if(Best<0)Target=FVector(0,0,200);
        Line(FString::Printf(TEXT("tree_plan sources=%d target=%s score=%.2f"),Sources.Num(),*Target.ToString(),Best));
    }
    void PlanOpenPatch()
    {
        float Best=-1.e9f;
        for(int32 X=-6000;X<=6000;X+=1200)for(int32 Y=-6000;Y<=6000;Y+=1200)
        {
            FVector At(X,Y,0);At.Z=FRobotGround::Z(At);
            if(W()->OverlapBlockingTestByChannel(At+FVector(0,0,360),FQuat::Identity,ECC_Visibility,FCollisionShape::MakeBox(FVector(180,180,330))))continue;
            for(int32 Heading=0;Heading<4;++Heading)
            {
                const FVector F=FRotator(0,Heading*90.f,0).Vector(),L=FVector::CrossProduct(F,FVector::UpVector);
                const FVector Eye=At+L*1050-F*650+FVector(0,0,500),Look=At+F*450+FVector(0,0,230);
                if(W()->OverlapBlockingTestByChannel(Eye,FQuat::Identity,ECC_Visibility,FCollisionShape::MakeSphere(80)))continue;
                FHitResult H;
                if(W()->LineTraceSingleByChannel(H,Eye,At+FVector(0,0,300),ECC_Visibility) || W()->LineTraceSingleByChannel(H,Eye,Look+F*600,ECC_Visibility))continue;
                if(W()->LineTraceSingleByChannel(H,At+FVector(0,0,330),At+F*3500+FVector(0,0,330),ECC_Visibility))continue;
                bool Clear=true;
                for(int32 Step=1;Step<=12 && Clear;++Step)
                {
                    FVector Floor=At+F*(Step*120.f);Floor.Z=FRobotGround::Z(Floor);
                    Clear=!W()->OverlapBlockingTestByChannel(Floor+FVector(0,0,120),FQuat::Identity,ECC_Visibility,FCollisionShape::MakeBox(FVector(150,150,95)));
                }
                if(!Clear)continue;
                const float Score=-FVector2D(At).Size()*.001f;
                if(Score>Best){Best=Score;Origin=At;Forward=F;Left=L;Target=At+F*850+FVector(0,0,230);}
            }
        }
        Check(Best>-1.e8f,TEXT("camera and firing corridor have unobstructed geometry"));
        Line(FString::Printf(TEXT("open_patch origin=%s forward=%s"),*Origin.ToString(),*Forward.ToString()));
    }
    void StartOffline()
    {
        G()->EnterMenu();G()->SetMapChoice(3);G()->SetMode(ERobotMatchMode::Watch);G()->StartMatch();G()->FinishPerks();
        G()->State=ERobotMatchState::Fight;G()->Countdown=0;G()->SetActorTickEnabled(false);
        if(G()->War)G()->War->SetActorTickEnabled(false);
        QuietRobots();URobotCombatSubsystem::Get(W())->bFighting=true;
        auto* S=ARobotVillageScenery::Get();if(S)S->ResetTrees();
        if(Mode==TEXT("trees")){PlanTrees();Duration=Short?17:38;}
        else{PlanOpenPatch();Duration=Mode==TEXT("robot")?17:Short?11:18;}
        FActorSpawnParameters P;P.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        Hero=W()->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(),FTransform::Identity,P);
        FRobotLoadout Lo=URobotDuelDataSubsystem::D(W()).Presets[0].Loadout;Lo.Chassis=TEXT("aegis");Lo.Weapons.Reset();Lo.Weapons.Add(TEXT("armL"),TEXT("flamer"));
        Hero->InitRobot(0,Lo,FItemStateFn(),TEXT("Fire acceptance scene"));Hero->Place(FVector2D(Origin),(Target-Origin).Rotation().Yaw*PI/180.f);Hero->SetActorTickEnabled(false);Hero->SuperId.Reset();
        if(auto* C=Hero->GetController())C->UnPossess();
        if(auto* M=URobotModuleComponent::Of(Hero.Get())){M->SetComponentTickEnabled(false);for(ARobotDrone* D:M->Drones)if(IsValid(D))D->Destroy();M->Drones.Reset();}
        Initial=Hero->GetActorLocation();
        if(Mode==TEXT("robot"))
        {
            Hero->Stats.Speed=3.5f;
        }
        if(Mode==TEXT("jet"))
        {
            auto* A=W()->SpawnActor<AActor>();auto* M=NewObject<UStaticMeshComponent>(A);A->SetRootComponent(M);A->AddInstanceComponent(M);
            M->SetStaticMesh(FRobotShapes::Cube());M->SetMaterial(0,FRobotArt::Surface(A,FRobotSurface(FLinearColor(.28,.3,.32),.3,.65)));
            M->SetCollisionProfileName(TEXT("BlockAll"));M->RegisterComponent();M->SetWorldLocation(Target);M->SetWorldRotation(FRotator(0,Forward.Rotation().Yaw-90.f,0));M->SetWorldScale3D(FVector(7,.3,4.6));Wall=M;
            M->SetVisibility(false);M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        }
        if(auto* Wind=ARobotAutumnWind::Find(W()))Wind->Forced=0;
        Hero->Input.bHasAim=true;Hero->Input.Aim=Target;
        View(Origin+FVector(1100,-850,600),Origin+FVector(0,400,200));
        Phase=1;
    }
    void Capture(const FString& Caption,float T)
    {
        if(!Video || (Short && Mode==TEXT("trees") && T<9.f))return;
        const FString Frames=Dir/TEXT("frames");IFileManager::Get().MakeDirectory(*Frames,true);
        FScreenshotRequest::RequestScreenshot(Frames/FString::Printf(TEXT("f%05d.png"),Frame),false,false);
        const FString Meta=FString::Printf(TEXT("%d\t%.6f\t%s\n"),Frame,T,*Caption);
        FFileHelper::SaveStringToFile(Meta,*(Dir/TEXT("frames.tsv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,&IFileManager::Get(),FILEWRITE_Append);
        ++Frame;
    }
    bool Offline(float Dt)
    {
        if(Phase==0){StartOffline();return true;}
        if(Phase==1)
        {
            Hero->Input=FRobotInput();Hero->Input.bHasAim=true;Hero->Input.Aim=Target;Hero->Tick(Dt);
            ++Warm;
#if WITH_EDITOR
            if(GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs()>0 && FPlatformTime::Seconds()-Began<420){Warm=0;return true;}
#endif
            if(Warm<72 || !RobotNiagaraFire::Ready())return true;
            Check(RobotNiagaraFire::Ready(),TEXT("all authored Niagara fire assets run"));
            if(Mode==TEXT("robot"))for(const FName Key:{FName(TEXT("torso")),FName(TEXT("armL"))})
            {FRobotBurn B;B.Key=Key;B.T=1000;B.Dps=0;B.Ft=1000;B.Tile=INDEX_NONE;Hero->Burns.Add(B);}
            Phase=2;return true;
        }
        auto* R=Hero.Get();if(!R)return Finish();
        R->Input=FRobotInput();R->Input.bHasAim=true;R->Input.Aim=Target;
        FString Caption;
        if(Mode==TEXT("robot"))
        {
            R->Input.Throttle=Time>=2 && Time<10?1:0;R->Input.Turn=Time>=6 && Time<8?.7f:0;
            if(auto* Wind=ARobotAutumnWind::Find(W()))Wind->Forced=Time>=11?1:0;
            R->Tick(Dt);
            const FVector Look=R->TorsoPos()+FVector(0,0,35),Offset=Time<8?FVector(-720,950,300):FVector(850,-750,320);
            View(Look+Offset,Look,49);
            Caption=Time<2?TEXT("Burning robot | idle"):Time<6?TEXT("Burning robot | walking"):Time<8?TEXT("Burning robot | turning"):Time<11?TEXT("Burning robot | braking / stopping"):TEXT("Burning robot | strong wind and soot");
        }
        else if(Mode==TEXT("jet"))
        {
            const float HitAt=Short?4.f:5.f,StopAt=Short?7.f:12.f;
            const bool Hit=Time>=HitAt;
            Wall->SetVisibility(Hit);Wall->SetCollisionEnabled(Hit?ECollisionEnabled::QueryAndPhysics:ECollisionEnabled::NoCollision);
            R->Input.bFireL=Time<StopAt && FMath::Fmod(Time,3.f)<1.9f;R->Tick(Dt);
            if(auto* Wind=ARobotAutumnWind::Find(W()))Wind->Forced=Time>=3?1:0;
            if(Short && Time>=7.5f)
            {
                const float Blend=FMath::SmoothStep(0.f,1.f,FMath::Clamp((Time-7.5f)/.8f,0.f,1.f));
                View(FMath::Lerp(Origin+Left*1050-Forward*650+FVector(0,0,500),Origin+Left*500+Forward*200+FVector(0,0,230),Blend),FMath::Lerp(Origin+Forward*450+FVector(0,0,230),Origin+Forward*650+FVector(0,0,45),Blend),52);
            }
            else View(Origin+Left*1050-Forward*650+FVector(0,0,500),Origin+Forward*450+FVector(0,0,230),52);
            Caption=Time<HitAt?TEXT("Flamethrower | open stream and crosswind"):Time<StopAt?TEXT("Flamethrower | wall impact and spreading fuel"):TEXT("Flamethrower | residual fire, smoke and char");
        }
        else
        {
            R->Input.bFireL=Time<7 && Ignition<0;R->Tick(Dt);
            if(auto* Wind=ARobotAutumnWind::Find(W()))Wind->Forced=Time>=8?1:0;
            const int32 Burning=ARobotVillageScenery::Get()->BurningTrees();PeakBurning=FMath::Max(PeakBurning,Burning);
            if(FirstShot<0 && R->Tally.Shots>0)FirstShot=Time;
            if(Burning>0 && Ignition<0){Ignition=Time;Line(FString::Printf(TEXT("ignition elapsed=%.3f after_first_shot=%.3f shots=%d"),Time,Time-FMath::Max(0.f,FirstShot),R->Tally.Shots));}
            if(Time>=9 && Burning==0 && !Seeded){Seeded=true;Check(false,TEXT("actual flamethrower ignites foliage during the seven-second firing test"));ARobotVillageScenery::Get()->Heat(Target,3.f,1.5f);Line(TEXT("visual fallback: explicitly seeded heat after failed weapon ignition test"));}
            const FVector Look=Target+FVector(0,0,300);
            View(Target+FVector(1600,-1700,850),Look,58);
            Caption=Seeded?TEXT("Trees | seeded visual inspection (weapon ignition failed)"):Ignition<0?TEXT("Trees | actual flamethrower ignition timing"):TEXT("Trees | fire spread, wind, falling embers and char");
            if(Short && Time>=14.5f)
            {
                FVector Foot=R->GetActorLocation();Foot.Z=FRobotGround::Z(Foot);
                FVector Eye=Foot+FVector(1100,0,430);FCollisionQueryParams Q;Q.AddIgnoredActor(R);
                for(int32 Side=0;Side<8;++Side)
                {
                    const float A=FMath::DegreesToRadians(Side*45.f);
                    const FVector Candidate=Foot+(R->GetActorRightVector()*FMath::Cos(A)+R->GetActorForwardVector()*FMath::Sin(A))*1100.f+FVector(0,0,430);FHitResult H;
                    if(!W()->LineTraceSingleByChannel(H,Candidate,Foot+FVector(0,0,100),ECC_Visibility,Q)){Eye=Candidate;break;}
                }
                View(Eye,Foot+FVector(0,0,100),50);
                FVector Spot=Foot+(Eye-Foot).GetSafeNormal2D()*180.f;Spot.Z=FRobotGround::Z(Spot);
                if(!GroundReview){GroundReview=true;if(auto* Sc=ARobotScars::Get(W()))Sc->AddFire(Spot,FVector::UpVector,.8f,5.f,8.f);}
                if(FMath::Fmod(Time,.4f)<Dt)RobotNiagaraFire::Burst(W(),Spot+FVector(0,0,35),RobotFireAir::WindAt(W(),Spot)*.2f+FVector(0,0,.8f),.7f,1.f,.45f,1.1f);
                Caption=TEXT("Ground fire | beneath robot");
            }
        }
        if(Time>=SampleAt)
        {
            SampleAt=Time+1.f;const auto Stats=RobotNiagaraFire::Stats(W());const FVector Wind=RobotFireAir::WindAt(W(),R->TorsoPos());
            Line(FString::Printf(TEXT("sample t=%.2f shots=%d trees=%d jets=%d surface=%d burst=%d pool=%d dropped=%d particles=%d soot=%.3f wind=%s"),Time,R->Tally.Shots,ARobotVillageScenery::Get()->BurningTrees(),Stats.Jets,Stats.Surfaces,Stats.Bursts,Stats.Components,Stats.Dropped,ARobotFxHost::Get(W())->ParticleCount(),R->Soot.FindRef(TEXT("torso")),*Wind.ToString()));
        }
        Capture(Caption,Time);Time+=Dt;
        if(Time<Duration)return true;
        if(Mode==TEXT("robot")){Check(FVector::Dist2D(Initial,R->GetActorLocation())>600,TEXT("robot actually walked and turned"));Check(R->Soot.FindRef(TEXT("torso"))>.8f,TEXT("persistent soot accumulates during burning"));}
        if(Mode==TEXT("trees")){Check(Ignition>=0 && !Seeded,TEXT("actual weapon ignited a tree without seeded heat"));if(!Short)Check(PeakBurning>=2,TEXT("fire reached at least one neighbouring tree"));}
        Check(RobotNiagaraFire::Stats(W()).Components<=48,TEXT("Niagara component pool stays bounded"));
        return Finish();
    }
    bool Net(float Dt)
    {
        if(Phase==0)
        {
            if(Late && !IFileManager::Get().FileExists(*(Shared/TEXT("allow-late"))))return true;
            Phase=1;
            if(Host){G()->EnterMenu();G()->SetMapChoice(3);G()->SetMode(ERobotMatchMode::Team3v3Watch);URobotOnlineSubsystem::Get(W())->Host(G(),false);}
            else URobotOnlineSubsystem::Get(W())->JoinIP(W()->GetFirstPlayerController(),TEXT("127.0.0.1:7803"));
            return true;
        }
        auto* GS=ARobotNetGameState::Get(W());auto* S=ARobotVillageScenery::Get();
        if(!GS || !S || S->GetWorld()!=W() || !S->bAutumn)return true;
        if(Host && Phase==1 && W()->GetNetMode()==NM_ListenServer && W()->GetNumPlayerControllers()>=2)
        {
            G()->BuildSlots();G()->StartMatch();G()->FinishPerks();G()->State=ERobotMatchState::Fight;G()->Countdown=-W()->GetTimeSeconds();
            PlanTrees();FFileHelper::SaveStringToFile(FString::Printf(TEXT("%.4f %.4f %.4f"),Target.X,Target.Y,Target.Z),*(Shared/TEXT("target.txt")));
            Phase=2;Time=0;Line(TEXT("host_fixture_started"));return true;
        }
        if(GS->MatchState!=ERobotMatchState::Fight)return true;
        if(!Host && Phase==1)
        {
            FString P;if(!FFileHelper::LoadFileToString(P,*(Shared/TEXT("target.txt"))))return true;
            TArray<FString> V;P.ParseIntoArrayWS(V);if(V.Num()<3)return true;
            Target=FVector(FCString::Atof(*V[0]),FCString::Atof(*V[1]),FCString::Atof(*V[2]));Phase=2;
            Line(FString::Printf(TEXT("joined existing_burning=%d"),S->BurningTrees()));
            FFileHelper::SaveStringToFile(TEXT("ready"),*(Shared/(Late?TEXT("late-ready"):TEXT("client-ready"))));
        }
        QuietRobots();
        if(Host)
        {
            for(FConstPlayerControllerIterator I=W()->GetPlayerControllerIterator();I;++I)if(auto* PC=Cast<ARobotPlayerController>(I->Get())){PC->NetPerk=FRobotPerkPick();PC->SetActorTickEnabled(false);}
            Time=G()->MatchTime;
            if(!Seeded && IFileManager::Get().FileExists(*(Shared/TEXT("client-ready"))) && Time>1)
            {Seeded=true;NetEpoch=Time;S->Heat(Target,3,1.5f);FFileHelper::SaveStringToFile(FString::SanitizeFloat(NetEpoch),*(Shared/TEXT("record-epoch.txt")));Line(TEXT("authoritative ignition sent"));}
            if(NetEpoch>=0 && Time>NetEpoch+7)FFileHelper::SaveStringToFile(TEXT("join"),*(Shared/TEXT("allow-late")));
            if(NetEpoch>=0 && Time>NetEpoch+35 && IFileManager::Get().FileExists(*(Shared/TEXT("late-ready"))))return Finish();
            if(Time>180)return Finish();
        }
        else
        {
            auto* Net=URobotNetSubsystem::Get(W());Time=Net?FMath::Max(0.f,Net->ServerNow()+GS->Countdown):Time+Dt;
            View(Target+FVector(1600,-1700,850),Target+FVector(0,0,300),58);
            if(NetEpoch<0){FString Epoch;if(FFileHelper::LoadFileToString(Epoch,*(Shared/TEXT("record-epoch.txt"))))NetEpoch=FCString::Atof(*Epoch);}
            if(!Late && NetEpoch>=0 && Time>=NetEpoch+.5f && Time<=NetEpoch+22)Capture(TEXT("Network client | authoritative tree fire"),Time-NetEpoch);
            if(Late && !NotedLate){NotedLate=true;Line(FString::Printf(TEXT("late_snapshot t=%.2f trees=%d"),Time,S->BurningTrees()));}
            if(NetEpoch>=0 && Time>NetEpoch+(Late?27:25))return Finish();
        }
        PeakBurning=FMath::Max(PeakBurning,S->BurningTrees());
        if(Time>=SampleAt){SampleAt=Time+.5f;Line(FString::Printf(TEXT("net_sample t=%.3f trees=%d role=%s"),Time,S->BurningTrees(),*Mode));}
        return true;
    }
    bool Finish()
    {
        Line(FString::Printf(TEXT("COMPLETE passed=%d failed=%d frames=%d peak_burning=%d"),Pass,Fail,Frame,PeakBurning));
        if(Quit)FPlatformMisc::RequestExit(false);return false;
    }
    bool Tick()
    {
        if(!W())return FPlatformTime::Seconds()-Began<600;
        if(FPlatformTime::Seconds()-Began>1200){Check(false,TEXT("scenario timed out"));return Finish();}
        const float Dt=FMath::Clamp(W()->GetDeltaSeconds(),.001f,.1f);
        return Network?Net(Dt):Offline(Dt);
    }
    void Start(UWorld* World,const TArray<FString>& Args)
    {
        GI=World->GetGameInstance();Mode=Args.Num()?Args[0]:TEXT("jet");Video=Args.Contains(TEXT("video"));Quit=Args.Contains(TEXT("quit"));Short=Args.Contains(TEXT("short"));Network=Mode.StartsWith(TEXT("net-"));Host=Mode==TEXT("net-host");Late=Mode==TEXT("net-late");Began=FPlatformTime::Seconds();
        Dir=FPaths::ProjectSavedDir()/TEXT("FireScenarios")/Mode;IFileManager::Get().MakeDirectory(*Dir,true);
        Shared=FPaths::ProjectDir()/TEXT("Saved/FireNetworkCheck");FParse::Value(FCommandLine::Get(),TEXT("RDFireShared="),Shared);IFileManager::Get().MakeDirectory(*Shared,true);
        Line(TEXT("BEGIN"));
        if(auto* C=IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS")))C->Set(Network?20.f:0.f,ECVF_SetByConsole);
        if(auto* C=IConsoleManager::Get().FindConsoleVariable(TEXT("r.ScreenPercentage")))C->Set(100.f,ECVF_SetByConsole);
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self=AsShared()](float){return Self->Tick();}));
    }
};
void RunFireScenarios(const TArray<FString>& Args,UWorld* W){if(W)MakeShared<FFireScenario>()->Start(W,Args);}
FAutoConsoleCommandWithWorldAndArgs FireScenarioCommand(TEXT("rd.FireScenario"),TEXT("Opt-in native fire acceptance scenes: jet|robot|trees|net-host|net-client|net-late [video] [quit]."),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunFireScenarios));
}
#endif
