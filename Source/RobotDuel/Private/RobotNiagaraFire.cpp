#include "RobotNiagaraFire.h"
#include "RobotFx.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotWeather.h"
#include "RobotDesertWeather.h"
#include "RobotTropicalWeather.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
TAutoConsoleVariable<int32> Enabled(TEXT("rd.NiagaraFire"),1,TEXT("Authored Niagara fire, 0 selects the previous renderer for comparisons."),ECVF_Default);
enum class EFire:uint8 { Jet,Surface,Burst };
struct FFire
{
    TWeakObjectPtr<UNiagaraComponent> Component;TWeakObjectPtr<USceneComponent> Source;
    FVector LocalRoot=FVector::ZeroVector,LocalDirection=FVector::UpVector,Root=FVector::ZeroVector,Direction=FVector::UpVector;
    FVector Velocity=FVector::ZeroVector,PreviousRoot=FVector::ZeroVector;
    FTransform PreviousSourceTransform=FTransform::Identity;
    EFire Type=EFire::Burst;float Hold=0,Tail=0,Scale=1,Speed=0,Range=0,Life=.65f,Bright=1.f;bool Active=false,HadRoot=false,HadSource=false;
};
struct FFireWorld { TWeakObjectPtr<ARobotFxHost> Host;TArray<FFire> Items;int32 Dropped=0; };
TMap<TWeakObjectPtr<UWorld>,FFireWorld> Worlds;
TWeakObjectPtr<UNiagaraSystem> JetAsset,SurfaceAsset,BurstAsset;
FVector Wind(const UObject* W)
{
    if(const auto* Snow=ARobotWeather::Find(W))return FVector(Snow->WindDir,0)*Snow->Now.Wind*100.f;
    if(const auto* Sand=ARobotDesertWeather::Find(W))return FVector(.85,.33,0)*(1.f+Sand->Density*3.f)*100.f;
    if(const auto* Sea=ARobotTropicalWeather::Find(W))return FVector(.6,-1.4,0)*(1.f+Sea->Rain)*100.f;
    return FVector(12,4,0);
}
UNiagaraSystem* Asset(EFire Type){return Type==EFire::Jet?JetAsset.Get():Type==EFire::Surface?SurfaceAsset.Get():BurstAsset.Get();}
FFireWorld* WorldFor(const UObject* W)
{
    if(!W || !W->GetWorld() || !W->GetWorld()->IsGameWorld() || !RobotNiagaraFire::Ready())return nullptr;
    auto* Host=ARobotFxHost::Get(W);if(!Host || Host->GetWorld()->GetNetMode()==NM_DedicatedServer)return nullptr;
    auto& State=Worlds.FindOrAdd(W->GetWorld());State.Host=Host;return &State;
}
FFire* Take(FFireWorld& State,EFire Type)
{
    int32 Active=0;for(const auto& I:State.Items)Active+=I.Active && I.Type==Type;
    const int32 Limit=Type==EFire::Jet?12:Type==EFire::Surface?24:16;
    if(Active>=Limit){++State.Dropped;return nullptr;}
    FFire* Pick=nullptr;for(auto& I:State.Items)if(!I.Active && I.Component.IsValid() && I.Type==Type){Pick=&I;break;}
    if(!Pick)for(auto& I:State.Items)if(!I.Active && I.Component.IsValid()){Pick=&I;break;}
    if(!Pick)
    {
        if(State.Items.Num()>=48){++State.Dropped;return nullptr;}
        Pick=&State.Items.AddDefaulted_GetRef();auto* N=NewObject<UNiagaraComponent>(State.Host.Get());State.Host->AddInstanceComponent(N);
        N->SetAutoActivate(false);N->SetAutoDestroy(false);N->SetForceSolo(true);N->SetCanEverAffectNavigation(false);N->SetCollisionEnabled(ECollisionEnabled::NoCollision);N->RegisterComponent();Pick->Component=N;
    }
    auto* N=Pick->Component.Get();N->DeactivateImmediate();N->SetAsset(Asset(Type));N->SetPaused(false);
    const auto Kept=Pick->Component;*Pick=FFire();Pick->Component=Kept;Pick->Type=Type;Pick->Active=true;return Pick;
}
void Bind(FFire& F,USceneComponent* Source,const FVector& Root,const FVector& Direction)
{
    F.Root=Root;F.Direction=Direction.GetSafeNormal();F.Source=Source;F.HadSource=Source!=nullptr;
    if(Source){const auto& Transform=Source->GetComponentTransform();F.LocalRoot=Transform.InverseTransformPosition(Root);F.LocalDirection=Transform.InverseTransformVectorNoScale(F.Direction);}
}
void Parameters(FFire& F,const FVector& Air)
{
    auto* N=F.Component.Get();if(!N)return;N->SetWorldLocation(F.Root);N->SetWorldRotation(FRotator::ZeroRotator);
    const float Width=F.Type==EFire::Jet?55.f*F.Scale:65.f*F.Scale;
    // Overlap advected flame sheets along the flow: separated bright dots read
    // as projectiles rather than a continuous burning fuel stream.
    N->SetVariableVec2(TEXT("User.SpriteSize"),FVector2D(Width,Width*(F.Type==EFire::Jet?3.4f:F.Type==EFire::Surface?1.35f:1.f)));N->SetVariableFloat(TEXT("User.Lifetime"),F.Life);
    N->SetVariableLinearColor(TEXT("User.Color"),FLinearColor(F.Bright,F.Bright,F.Bright,F.Type==EFire::Jet?.85f:.75f));
    N->SetVariableFloat(TEXT("User.SpawnRate"),F.Hold>0?(F.Type==EFire::Jet?180.f*F.Scale:24.f*FMath::Sqrt(F.Scale)):0.f);
    if(F.Type==EFire::Jet)
    {
        N->SetVariableVec3(TEXT("User.Velocity"),F.Direction*F.Speed*100.f);
        N->SetVariableVec3(TEXT("User.Acceleration"),Air*.3f+FVector(0,0,150));
        N->SetVariableVec3(TEXT("User.Alignment"),F.Direction);
    }
    else if(F.Type==EFire::Surface)
    {
        FVector Flow=Air-F.Velocity*100.f;Flow-=F.Direction*FMath::Min(0.,FVector::DotProduct(Flow,F.Direction));
        N->SetVariableVec3(TEXT("User.Velocity"),F.Velocity*65.f+Flow*.18f+F.Direction*22.f+FVector(0,0,75));
        N->SetVariableVec3(TEXT("User.Acceleration"),FVector(0,0,180)+Air*.2f);
        N->SetVariableVec3(TEXT("User.Alignment"),(Flow*.45f+F.Direction*25.f+FVector(0,0,150)).GetSafeNormal());
    }
    else N->SetVariableVec3(TEXT("User.Velocity"),F.Velocity*100.f);
}
}

bool RobotNiagaraFire::Ready()
{
    if(!Enabled.GetValueOnGameThread())return false;
    static double Retry=0;if((!JetAsset.IsValid() || !SurfaceAsset.IsValid() || !BurstAsset.IsValid()) && FPlatformTime::Seconds()>Retry)
    {
        Retry=FPlatformTime::Seconds()+5.;const uint32 Flags=LOAD_NoWarn|LOAD_Quiet;
        if(!JetAsset.IsValid())JetAsset=LoadObject<UNiagaraSystem>(nullptr,TEXT("/Game/RobotDuel/NiagaraFire/NS_RD_FuelJetV1.NS_RD_FuelJetV1"),nullptr,Flags);
        if(!SurfaceAsset.IsValid())SurfaceAsset=LoadObject<UNiagaraSystem>(nullptr,TEXT("/Game/RobotDuel/NiagaraFire/NS_RD_SurfaceFireV1.NS_RD_SurfaceFireV1"),nullptr,Flags);
        if(!BurstAsset.IsValid())BurstAsset=LoadObject<UNiagaraSystem>(nullptr,TEXT("/Game/RobotDuel/NiagaraFire/NS_RD_FireBurstV1.NS_RD_FireBurstV1"),nullptr,Flags);
#if WITH_EDITOR
        // A game world has no asset-editor view model to request/poll compilation.
        // Do this before waiting for readiness, otherwise the first component can
        // never be created to drive Niagara's deferred activation path.
        for(auto* S:{JetAsset.Get(),SurfaceAsset.Get(),BurstAsset.Get()})if(S){S->RequestCompile(false);UE_LOG(LogTemp,Display,TEXT("NIAGARA_FIRE_LOAD %s ready=%d pending=%d"),*S->GetName(),S->IsReadyToRun(),S->HasOutstandingCompilationRequests());}
#endif
    }
#if WITH_EDITOR
    for(auto* S:{JetAsset.Get(),SurfaceAsset.Get(),BurstAsset.Get()})if(S)S->PollForCompilationComplete();
#endif
    return JetAsset.IsValid() && SurfaceAsset.IsValid() && BurstAsset.IsValid() && JetAsset->IsReadyToRun() && SurfaceAsset->IsReadyToRun() && BurstAsset->IsReadyToRun();
}
bool RobotNiagaraFire::Jet(const UObject* W,const FWeaponDef& Weapon,const FVector& Root,const FVector& Direction)
{
    auto* State=WorldFor(W);if(!State)return false;
    USceneComponent* Source=nullptr;if(const auto* Robot=Cast<ARobotPawn>(W))
    {
        float Closest=BIG_NUMBER;for(const auto& Gun:Robot->Weapons)if(Gun.Muzzle && Gun.Fit.Def.Name==Weapon.Name)
        {const float Distance=FVector::DistSquared(Gun.Muzzle->GetComponentLocation(),Root);if(Distance<Closest){Closest=Distance;Source=Gun.Muzzle;}}
    }
    if(!Source)if(const auto* Actor=Cast<AActor>(W))Source=Actor->GetRootComponent();
    FFire* F=nullptr;for(auto& I:State->Items)if(I.Active && I.Type==EFire::Jet && ((Source && I.Source.Get()==Source) || (!Source && !I.HadSource && FVector::DistSquared(I.Root,Root)<1600))){F=&I;break;}
    bool New=F==nullptr;if(!F)F=Take(*State,EFire::Jet);if(!F)return true;
    Bind(*F,Source,Root,Direction);F->Scale=1.f+FMath::Max(0,Weapon.FuseTier-1)*.16f;F->Speed=FMath::Max(1.f,Weapon.Speed);F->Range=Weapon.Range;
    F->Hold=FMath::Clamp(1.25f/FMath::Max(1.f,Weapon.FireRate),.1f,.28f);F->Life=FMath::Clamp(Weapon.Range/F->Speed,.12f,1.25f);F->Tail=F->Life+F->Hold+.2f;
    // Match the damage ray's first blocking surface; the visual jet cannot continue through a wall.
    FHitResult Hit;FCollisionQueryParams Query(SCENE_QUERY_STAT(NiagaraFuelJet),true);if(const auto* Actor=Cast<AActor>(W))Query.AddIgnoredActor(Actor);
    if(W->GetWorld()->LineTraceSingleByChannel(Hit,Root,Root+F->Direction*Weapon.Range*100.f,ECC_Visibility,Query))F->Life=FMath::Clamp(FVector::Dist(Root,Hit.ImpactPoint)/(F->Speed*100.f),.025f,F->Life);
    Parameters(*F,Wind(W));if(New)F->Component->Activate(true);return true;
}
bool RobotNiagaraFire::Surface(const UObject* W,USceneComponent* Source,const FVector& Root,const FVector& Normal,const FVector& Velocity,float Scale)
{
    auto* State=WorldFor(W);if(!State)return false;FFire* F=nullptr;
    for(auto& I:State->Items)if(I.Active && I.Type==EFire::Surface && ((Source && I.Source.Get()==Source) || (!Source && !I.HadSource && FVector::DistSquared(I.Root,Root)<2500))){F=&I;break;}
    bool New=!F;if(!F)F=Take(*State,EFire::Surface);if(!F)return true;
    Bind(*F,Source,Root,Normal);F->Velocity=Velocity.GetClampedToMaxSize(35);F->Scale=FMath::Clamp(Scale,.15f,3.f);F->Life=.68f;F->Hold=.28f;F->Tail=1.2f;
    Parameters(*F,Wind(W));if(New)F->Component->Activate(true);return true;
}
bool RobotNiagaraFire::Ground(const UObject* W,const FVector& Root,float Scale){return Surface(W,nullptr,Root,FVector::UpVector,FVector::ZeroVector,Scale);}
bool RobotNiagaraFire::Burst(const UObject* W,const FVector& Root,const FVector& Velocity,float Width,float Length,float Life,float Intensity)
{
    auto* State=WorldFor(W);if(!State)return false;auto* F=Take(*State,EFire::Burst);if(!F)return true;
    F->Root=Root;F->Velocity=Velocity;F->Scale=FMath::Clamp(FMath::Max(Width,Length)*1.2f,.1f,3.f);F->Life=FMath::Clamp(Life,.08f,1.2f);F->Tail=F->Life+.15f;F->Bright=FMath::Clamp(Intensity*.6f,.35f,1.35f);
    Parameters(*F,Wind(W));F->Component->Activate(true);return true;
}
void RobotNiagaraFire::Tick(ARobotFxHost* Host,float Dt)
{
    auto* State=Worlds.Find(Host->GetWorld());if(!State)return;
    if(!Enabled.GetValueOnGameThread()){Clear(Host->GetWorld());return;}
    const bool Paused=Dt<=0 || Host->GetWorld()->IsPaused();const FVector Air=Wind(Host);
    const float ComponentDt=Host->GetWorld()->GetDeltaSeconds()*Host->CustomTimeDilation;
    const float TimeScale=ComponentDt>SMALL_NUMBER?FMath::Clamp(Dt/ComponentDt,.001f,20.f):1.f;
    for(auto& F:State->Items)if(F.Active)
    {
        auto* N=F.Component.Get();if(!N){F.Active=false;continue;}
        N->SetPaused(Paused);N->SetCustomTimeDilation(TimeScale);if(Paused)continue;
        F.Hold=FMath::Max(0.f,F.Hold-Dt);F.Tail-=Dt;
        if(auto* Source=F.Source.Get())
        {
            const auto& Transform=Source->GetComponentTransform();const FVector Root=Transform.TransformPosition(F.LocalRoot);
            // Compare the same local surface point across transforms. Randomising a
            // burn's emission point must not masquerade as sudden robot movement.
            const FVector Motion=F.HadRoot?Root-F.PreviousSourceTransform.TransformPosition(F.LocalRoot):FVector::ZeroVector;
            if(F.HadRoot && Motion.SizeSquared()>FMath::Square(300.f))N->ReinitializeSystem();
            else if(F.HadRoot && F.Type==EFire::Surface)F.Velocity=(Motion/(100.f*FMath::Max(.001f,Dt))).GetClampedToMaxSize(35);
            F.Root=Root;F.Direction=Transform.TransformVectorNoScale(F.LocalDirection).GetSafeNormal();F.PreviousRoot=Root;F.PreviousSourceTransform=Transform;F.HadRoot=true;
        }
        else if(F.HadSource)F.Hold=0;
        if(F.Tail<=0){N->DeactivateImmediate();N->SetVisibility(false);F.Active=false;continue;}
        N->SetVisibility(true);Parameters(F,Air);
    }
    for(auto It=Worlds.CreateIterator();It;++It)if(!It.Key().IsValid())It.RemoveCurrent();
}
void RobotNiagaraFire::Clear(UWorld* W)
{if(auto* State=Worlds.Find(W))for(auto& F:State->Items)if(auto* N=F.Component.Get()){N->DeactivateImmediate();N->SetVisibility(false);F.Active=false;}}
RobotNiagaraFire::FStats RobotNiagaraFire::Stats(const UObject* W)
{
    FStats Result;if(!W)return Result;if(const auto* State=Worlds.Find(W->GetWorld()))
    {Result.Components=State->Items.Num();Result.Dropped=State->Dropped;for(const auto& F:State->Items)if(F.Active){++Result.Active;F.Type==EFire::Jet?++Result.Jets:F.Type==EFire::Surface?++Result.Surfaces:++Result.Bursts;}}return Result;
}
TArray<UNiagaraComponent*> RobotNiagaraFire::Components(const UObject* W)
{TArray<UNiagaraComponent*> Result;if(W)if(const auto* State=Worlds.Find(W->GetWorld()))for(const auto& F:State->Items)if(F.Active && F.Component.IsValid())Result.Add(F.Component.Get());return Result;}
