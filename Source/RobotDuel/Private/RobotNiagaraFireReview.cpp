#include "RobotNiagaraFire.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "RobotDiagnostics.h"
#include "RobotFx.h"
#include "RobotArt.h"
#include "RobotWeaponFx.h"
#include "RobotModules.h"
#include "NiagaraSystem.h"
#include "NiagaraComponent.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraSystemInstance.h"
#if WITH_EDITOR
#include "NiagaraSimCache.h"
#include "UObject/StrongObjectPtr.h"
#endif
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
struct FFireReview:TSharedFromThis<FFireReview>
{
    TWeakObjectPtr<UWorld> World;TWeakObjectPtr<ACameraActor> Camera;TWeakObjectPtr<ARobotPawn> Moving;
    TArray<TWeakObjectPtr<ARobotPawn>> Robots;TArray<double> Baseline,Loaded;TArray<TPair<TWeakObjectPtr<UNiagaraComponent>,double>> Frozen;
    double At=0,Started=0,Last=0;int32 Phase=0,Pass=0,Fail=0;bool Capture=false,Quit=false;
    ARobotDuelGameMode* G()const{return World->GetAuthGameMode<ARobotDuelGameMode>();}
    void Check(bool Good,const TCHAR* Label){Good?++Pass:++Fail;UE_LOG(LogTemp,Display,TEXT("NIAGARA_FIRE_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Label);FRobotDiagnostics::Event(World.Get(),Good?TEXT("niagara_check_pass"):TEXT("niagara_check_fail"),Label);}
    static double Age(UNiagaraComponent* C)
    {if(C && C->GetSystemInstanceController())if(auto* I=C->GetSystemInstanceController()->GetSystemInstance_Unsafe())return I->GetAge();return -1;}
    void Dump(const TCHAR* Label)
    {
        TSet<UNiagaraSystem*> Seen;for(auto* C:RobotNiagaraFire::Components(World.Get()))if(!Seen.Contains(C->GetAsset()))
        {
            Seen.Add(C->GetAsset());bool Valid=false;const auto Size=C->GetVariableVec2(TEXT("User.SpriteSize"),Valid);const auto Rate=C->GetVariableFloat(TEXT("User.SpawnRate"),Valid);const auto Life=C->GetVariableFloat(TEXT("User.Lifetime"),Valid);
            UE_LOG(LogTemp,Display,TEXT("NIAGARA_FIRE_DEBUG %s %s active=%d tick=%d age=%.3f scale=%.3f worlddt=%.5f root=%s size=%s rate=%.2f life=%.3f bounds=%s"),Label,*C->GetAsset()->GetName(),C->IsActive(),C->PrimaryComponentTick.IsTickFunctionEnabled(),Age(C),C->GetCustomTimeDilation(),World->GetDeltaSeconds(),*C->GetComponentLocation().ToString(),*Size.ToString(),Rate,Life,*C->Bounds.ToString());
            if(C->GetSystemInstanceController())if(auto* I=C->GetSystemInstanceController()->GetSystemInstance_Unsafe())for(const auto& E:I->GetEmitters())UE_LOG(LogTemp,Display,TEXT("NIAGARA_FIRE_DEBUG_EMITTER particles=%d state=%d"),E->GetNumParticles(),int32(E->GetExecutionState()));
#if WITH_EDITOR
            TStrongObjectPtr<UNiagaraSimCache> Cache(NewObject<UNiagaraSimCache>());FNiagaraSimCacheCreateParameters Params;Params.bAllowDataInterfaceCaching=false;
            if(Cache->BeginWrite(Params,C) && Cache->WriteFrame(C) && Cache->EndWrite())
            {
                TArray<FVector> Positions,Velocities;TArray<FVector2D> Sizes;TArray<FLinearColor> Colors;TArray<float> Ages;
                const FName Emitter=C->GetAsset()->GetEmitterHandles()[0].GetName();Cache->ReadPositionAttribute(Positions,TEXT("Position"),Emitter);Cache->ReadVectorAttribute(Velocities,TEXT("Velocity"),Emitter);Cache->ReadVector2Attribute(Sizes,TEXT("SpriteSize"),Emitter);Cache->ReadColorAttribute(Colors,TEXT("Color"),Emitter);Cache->ReadFloatAttribute(Ages,TEXT("NormalizedAge"),Emitter);
                UE_LOG(LogTemp,Display,TEXT("NIAGARA_FIRE_GPU_SAMPLES count=%d position=%s velocity=%s size=%s color=%s age=%.4f"),Positions.Num(),Positions.Num()?*Positions[0].ToString():TEXT("none"),Velocities.Num()?*Velocities[0].ToString():TEXT("none"),Sizes.Num()?*Sizes[0].ToString():TEXT("none"),Colors.Num()?*Colors[0].ToString():TEXT("none"),Ages.Num()?Ages[0]:-1.f);
            }
#endif
        }
    }
    void Shot(const TCHAR* Name)
    {if(Capture){const FString Dir=FPaths::ProjectSavedDir()/TEXT("NiagaraFireReview");IFileManager::Get().MakeDirectory(*Dir,true);FScreenshotRequest::RequestScreenshot(Dir/(FString(Name)+TEXT(".png")),false,false);}}
    void Start(UWorld* W,const TArray<FString>& Args)
    {
        World=W;Capture=Args.Contains(TEXT("capture"));Quit=Args.Contains(TEXT("quit"));Started=Last=FPlatformTime::Seconds();
        IConsoleManager::Get().FindConsoleVariable(TEXT("rd.NiagaraFire"))->Set(1,ECVF_SetByConsole);
        if(auto* C=IConsoleManager::Get().FindConsoleVariable(TEXT("r.VSync")))C->Set(0,ECVF_SetByConsole);
        if(auto* C=IConsoleManager::Get().FindConsoleVariable(TEXT("t.MaxFPS")))C->Set(0,ECVF_SetByConsole);
        G()->EnterMenu();G()->SetMapChoice(0);G()->SetMode(ERobotMatchMode::Team3v3);G()->bUseCustomLoadouts=true;
        FRobotLoadout Lo=URobotDuelDataSubsystem::D(W).Presets[0].Loadout;Lo.Weapons.Reset();Lo.Weapons.Add(TEXT("armL"),TEXT("flamer"));Lo.Weapons.Add(TEXT("armR"),TEXT("flamer"));
        G()->PlayerLoadout=G()->EnemyLoadout=Lo;G()->StartMatch();G()->FinishPerks();G()->State=ERobotMatchState::Fight;G()->Countdown=0;G()->SetActorTickEnabled(false);
        if(G()->War)G()->War->SetActorTickEnabled(false);
        int32 Index=0;for(ARobotPawn* R:G()->Robots)
        {
            R->SetActorTickEnabled(false);if(auto* C=R->GetController())C->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R))M->SetComponentTickEnabled(false);R->Input=FRobotInput();R->Place(FVector2D(-550,(Index-2.5f)*210.f),0);
            R->SetActorLocation(FVector(-550,(Index-2.5f)*300.f,8200));Robots.Add(R);++Index;
        }
        Moving=Robots.IsEmpty()?nullptr:Robots[0].Get();URobotCombatSubsystem::Get(W)->bFighting=false;
        auto* Host=ARobotFxHost::Get(W);Host->Clear();
        auto* Floor=W->SpawnActor<AActor>();auto* Mesh=NewObject<UStaticMeshComponent>(Floor);Floor->SetRootComponent(Mesh);Floor->AddInstanceComponent(Mesh);Mesh->SetStaticMesh(FRobotShapes::Cube());Mesh->SetMaterial(0,FRobotArt::Surface(Floor,FRobotSurface(FLinearColor(.13,.14,.15),.2,.7)));Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);Mesh->RegisterComponent();Mesh->SetWorldLocation(FVector(100,0,7980));Mesh->SetWorldScale3D(FVector(25,24,.2));
        auto* Cam=W->SpawnActor<ACameraActor>();Camera=Cam;const FVector Eye(1800,-1700,9500),Target(100,0,8320);Cam->SetActorLocationAndRotation(Eye,(Target-Eye).Rotation());Cam->GetCameraComponent()->SetFieldOfView(58);
        auto* PC=W->GetFirstPlayerController();PC->SetActorTickEnabled(false);PC->GetHUD()->bShowHUD=false;PC->SetViewTarget(Cam);if(PC->PlayerCameraManager)PC->PlayerCameraManager->UpdateCamera(.001);
        At=Started+8;FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self=AsShared()](float){return Self->Step();}));
    }
    void Feed(bool Surfaces)
    {
        for(const auto& Weak:Robots)if(auto* R=Weak.Get())
        {
            for(const auto& Gun:R->Weapons)if(Gun.Muzzle)FRobotWeaponFx::Muzzle(R,Gun.Fit.Def,Gun.Muzzle->GetComponentLocation(),FVector::ForwardVector);
            if(Surfaces)for(const TCHAR* Part:{TEXT("torso"),TEXT("armL"),TEXT("armR"),TEXT("legL")})FRobotFx::BurningPart(R,FName(Part),INDEX_NONE,.65f);
        }
    }
    bool Step()
    {
        if(!World.IsValid())return false;const double Now=FPlatformTime::Seconds(),Dt=Now-Last;Last=Now;
        if(Phase>=2 && Phase<=6)Feed(Phase>=3);
        if(Phase==4 && Moving.IsValid())Moving->AddActorWorldOffset(FVector(150.f*Dt,0,0),false);
        if(Now<At){if(Phase==1)Baseline.Add(Dt*1000);if(Phase==3)Loaded.Add(Dt*1000);return true;}
        if(Phase==0)
        {
            if(!RobotNiagaraFire::Ready() && Now-Started<60){At=Now+.5;return true;}
            Check(RobotNiagaraFire::Ready(),TEXT("all three cooked-ready Niagara systems and their physical fire atlases load"));
            if(!RobotNiagaraFire::Ready())return Finish();Check(Robots.Num()==6,TEXT("performance scene contains six actual robot models"));Phase=1;At=Now+3;return true;
        }
        if(Phase==1){Phase=2;At=Now+2;return true;}
        if(Phase==2)
        {
            const auto S=RobotNiagaraFire::Stats(World.Get());Check(S.Jets>=6 && S.Jets<=12,TEXT("actual fitted flamethrowers share bounded persistent Niagara streams"));Shot(TEXT("01-fuel-jets"));Phase=3;At=Now+4;return true;
        }
        if(Phase==3)
        {
            Dump(TEXT("loaded"));
            bool JetAlive=false,SurfaceAlive=false;
            for(auto* C:RobotNiagaraFire::Components(World.Get()))if(C->IsActive() && C->GetSystemInstanceController())if(auto* I=C->GetSystemInstanceController()->GetSystemInstance_Unsafe())
                for(const auto& E:I->GetEmitters())if(E->GetNumParticles()>0){JetAlive|=C->GetAsset()->GetName().Contains(TEXT("Jet"));SurfaceAlive|=C->GetAsset()->GetName().Contains(TEXT("Surface"));}
            Check(JetAlive && SurfaceAlive,TEXT("both jets and burning armour contain live simulated particles"));
            const auto S=RobotNiagaraFire::Stats(World.Get());Check(S.Surfaces>0 && S.Components<=48,TEXT("burning robot surfaces use Niagara within the global component budget"));
#if !UE_BUILD_SHIPPING
            bool NoRibbons=true;for(const auto& P:ARobotFxHost::Get(World.Get())->ReviewParticles())NoRibbons&=P.Look!=ERobotFxLook::Flame;
            Check(NoRibbons,TEXT("active fire no longer spawns the old candle ribbon particles"));
#endif
            Shot(TEXT("02-jets-and-burning-armour"));Phase=4;At=Now+1.2;return true;
        }
        if(Phase==4)
        {
            if(Moving.IsValid() && Camera.IsValid())
            {
                const FVector Root=Moving->GetActorLocation(),Eye=Root+FVector(-450,-650,450),Target=Root+FVector(100,0,100);
                Camera->SetActorLocationAndRotation(Eye,(Target-Eye).Rotation());Camera->GetCameraComponent()->SetFieldOfView(55);
                if(auto* PC=World->GetFirstPlayerController())if(PC->PlayerCameraManager)PC->PlayerCameraManager->UpdateCamera(.001f);
            }
            Shot(TEXT("03-moving-burning-robot"));G()->SetSimulationSpeed(.25f);Frozen.Reset();for(auto* C:RobotNiagaraFire::Components(World.Get()))if(Age(C)>=0)Frozen.Add({C,Age(C)});Phase=5;At=Now+.8;return true;
        }
        if(Phase==5)
        {
            Dump(TEXT("quarter"));bool Slow=false;for(const auto& Pair:Frozen)if(Pair.Key.IsValid()){const double Delta=Age(Pair.Key.Get())-Pair.Value;UE_LOG(LogTemp,Display,TEXT("NIAGARA_FIRE_CLOCK delta=%.5f asset=%s"),Delta,*Pair.Key->GetAsset()->GetName());Slow|=Delta>.05 && Delta<.38;}
            Check(Slow,TEXT("Niagara simulation age follows quarter-speed gameplay"));G()->SetSimulationSpeed(0);ARobotFxHost::Get(World.Get())->Tick(0);Frozen.Reset();for(auto* C:RobotNiagaraFire::Components(World.Get()))if(Age(C)>=0)Frozen.Add({C,Age(C)});Phase=6;At=Now+.7;return true;
        }
        if(Phase==6)
        {
            bool Paused=!Frozen.IsEmpty();for(const auto& Pair:Frozen)if(Pair.Key.IsValid())Paused&=FMath::IsNearlyEqual(Age(Pair.Key.Get()),Pair.Value,.0001);
            Check(Paused,TEXT("pause freezes the actual Niagara system ages"));Shot(TEXT("04-paused"));G()->SetSimulationSpeed(1);Phase=7;At=Now+.4;return true;
        }
        if(Phase==7)
        {
            auto* Host=ARobotFxHost::Get(World.Get());Host->Clear();Check(RobotNiagaraFire::Stats(World.Get()).Active==0,TEXT("clearing a match releases all active fire systems"));
            for(int32 Round=0;Round<3;++Round){for(int32 I=0;I<100;++I)RobotNiagaraFire::Ground(World.Get(),FVector(I*80,5000,800),.6);Host->Clear();}
            const auto S=RobotNiagaraFire::Stats(World.Get());Check(S.Components<=48 && S.Dropped>0,TEXT("repeated fire storms reuse the pool and enforce the effect cap"));return Finish();
        }
        return true;
    }
    bool Finish()
    {
        auto Summary=[](TArray<double> Values){if(Values.IsEmpty())return FString(TEXT("none"));Values.Sort();return FString::Printf(TEXT("median_ms=%.3f p95_ms=%.3f samples=%d"),Values[Values.Num()/2],Values[FMath::Min(Values.Num()-1,int32(Values.Num()*.95))],Values.Num());};
        const FString Report=TEXT("baseline ")+Summary(Baseline)+TEXT("\nloaded ")+Summary(Loaded)+TEXT("\n");FFileHelper::SaveStringToFile(Report,*(FPaths::ProjectSavedDir()/TEXT("NiagaraFireReview-performance.txt")));
        UE_LOG(LogTemp,Display,TEXT("NIAGARA_FIRE_PERFORMANCE %s"),*Report.Replace(TEXT("\n"),TEXT(" | ")));
        FRobotDiagnostics::Event(World.Get(),TEXT("niagara_fire_complete"),FString::Printf(TEXT("passed=%d failed=%d %s"),Pass,Fail,*Report.Replace(TEXT("\n"),TEXT(" | "))));
        UE_LOG(LogTemp,Display,TEXT("NIAGARA_FIRE_TEST_COMPLETE passed=%d failed=%d"),Pass,Fail);if(Quit)FPlatformMisc::RequestExit(false);return false;
    }
};
void Run(const TArray<FString>& Args,UWorld* W){if(W)MakeShared<FFireReview>()->Start(W,Args);}
FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.NiagaraFireReview"),TEXT("Rendered Niagara jets, moving armour burns, actual pause/slow motion and six-robot load. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
void RobotNiagaraFirePackageReview(UWorld* W)
{
    static TWeakObjectPtr<UWorld> Started;
    if(W && Started.Get()!=W){Started=W;MakeShared<FFireReview>()->Start(W,{TEXT("capture"),TEXT("quit")});}
}
