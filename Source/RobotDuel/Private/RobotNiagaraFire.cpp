#include "RobotNiagaraFire.h"
#include "RobotFx.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotFireAir.h"
#include "RobotScars.h"
#include "RobotNet.h"
#include "RobotVillageScenery.h"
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
TAutoConsoleVariable<int32> FuelDebug(TEXT("rd.FuelDebug"),0,TEXT("Log simulated fuel droplet contacts and persistent ground fires."),ECVF_Default);
TAutoConsoleVariable<float> CrestScale(TEXT("rd.FlameCrestScale"),2.7f,TEXT("Size of the burning crests in flight along a fuel stream."),ECVF_Default);
TAutoConsoleVariable<float> CrestWidth(TEXT("rd.FlameCrestWidth"),1.f,TEXT("Independent crest width: leave visible valleys between the flame lobes."),ECVF_Default);
enum class EFire:uint8 { Jet,Surface,Burst };
// Separate bounded liquid simulation: sparks bounce, but fuel must deposit only at a real contact.
struct FFuelDrop
{
    FVector Pos,TraceFrom,Velocity;TWeakObjectPtr<AActor> Owner;
    float Age=0,TraceAge=0,VisualIn=0;
};
struct FFire
{
    TWeakObjectPtr<UNiagaraComponent> Component;TWeakObjectPtr<USceneComponent> Source;
    FVector LocalRoot=FVector::ZeroVector,LocalDirection=FVector::UpVector,Root=FVector::ZeroVector,Direction=FVector::UpVector;
    FVector Velocity=FVector::ZeroVector,PreviousRoot=FVector::ZeroVector;
    FTransform PreviousSourceTransform=FTransform::Identity;
    EFire Type=EFire::Burst;float Hold=0,Tail=0,Scale=1,Speed=0,Range=0,Life=.65f,Bright=1.f;bool Active=false,HadRoot=false,HadSource=false;
    // Surface fire: the burning point's own acceleration (m/s^2, smoothed), so a rocking body leaves its flame behind.
    FVector Accel=FVector::ZeroVector;
    // Fuel jet: what the stream runs into, and the timers of what it sheds on the way (light, soot, billows, drips).
    FVector HitPoint=FVector::ZeroVector,HitNormal=FVector::UpVector;bool Blocked=false;
    float Clock=0,Phase=0,LightIn=0,SmokeIn=0,BillowIn=0,SplashIn=0,ScarIn=0,TongueIn=0,SparkIn=0;
    // seconds the stream has played on about the same spot: the fire where it lands grows the longer it is fed
    float Soak=0;FVector SoakAt=FVector(0,0,-1.e7);
    // the last place this stream left burning fuel and soot on the map; a robot's hull takes neither
    FVector ScarAt=FVector(0,0,-1.e7);bool OnRobot=false;
};
struct FFireWorld
{
    TWeakObjectPtr<ARobotFxHost> Host;TArray<FFire> Items;TArray<FFuelDrop> Drops;
    int32 Dropped=0,Emitted=0,Landed=0,Deposits=0,TraceCursor=0;float DebugIn=0;
};
TMap<TWeakObjectPtr<UWorld>,FFireWorld> Worlds;
TWeakObjectPtr<UNiagaraSystem> JetAsset,SurfaceAsset,BurstAsset;
// cm/s at a fire: the shared wind with its gusts (RobotFireAir), so every flame on the map leans the same way
FVector Wind(const UObject* W,const FVector& At){return RobotFireAir::WindAt(W,At)*100.f;}
float Random(float A,float B){return FMath::FRandRange(A,B);}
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
    // Surface fires now also carry the fixed seats of burning trees, so they get the larger share
    // of the same 48-component budget.
    const int32 Limit=Type==EFire::Jet?12:Type==EFire::Surface?30:16;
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
    const auto Kept=Pick->Component;*Pick=FFire();Pick->Component=Kept;Pick->Type=Type;Pick->Active=true;Pick->Phase=Random(0.f,30.f);return Pick;
}
void Bind(FFire& F,USceneComponent* Source,const FVector& Root,const FVector& Direction)
{
    F.Root=Root;F.Direction=Direction.GetSafeNormal();F.Source=Source;F.HadSource=Source!=nullptr;
    if(Source){const auto& Transform=Source->GetComponentTransform();F.LocalRoot=Transform.InverseTransformPosition(Root);F.LocalDirection=Transform.InverseTransformVectorNoScale(F.Direction);}
}
void Parameters(FFire& F,const FVector& Air)
{
    auto* N=F.Component.Get();if(!N)return;N->SetWorldLocation(F.Root);N->SetWorldRotation(FRotator::ZeroRotator);
    // A fire never burns evenly: each new sheet of flame is a little brighter or duller than the last.
    const float Flicker=1.f+.1f*FMath::Sin(F.Clock*17.f+F.Phase)+.06f*FMath::Sin(F.Clock*31.f+F.Phase*2.3f);
    N->SetVariableFloat(TEXT("User.Lifetime"),F.Life);
    N->SetVariableLinearColor(TEXT("User.Color"),FLinearColor(F.Bright*Flicker,F.Bright*Flicker,F.Bright*Flicker,F.Type==EFire::Jet?.85f:.75f));
    if(F.Type==EFire::Jet)
    {
        // A real flamethrower throws a tight rod of burning liquid: a few centimetres thick at the nozzle,
        // white-hot along its whole length, straight, and only slowly widening. These sprites are that
        // core: thin, long and heavily overlapped. The widening, ragged flame around it is drawn by
        // JetExtras, whose cards can grow with distance.
        const float Width=65.f*F.Scale;
        N->SetVariableVec2(TEXT("User.SpriteSize"),FVector2D(Width,Width*2.8f));
        N->SetVariableFloat(TEXT("User.SpawnRate"),F.Hold>0?190.f*F.Scale:0.f);
        // The wind cannot slow the stream, but what blows across it carries the burning fuel sideways,
        // more and more toward the far end, and tears the flame apart.
        const FVector Cross=(Air-F.Direction*FVector::DotProduct(Air,F.Direction)).GetClampedToMaxSize(900.f);
        N->SetVariableVec3(TEXT("User.Velocity"),F.Direction*F.Speed*100.f+Cross*.12f);
        // liquid fuel is heavy: the rod sags a little on its way instead of floating up like a gas flame
        N->SetVariableVec3(TEXT("User.Acceleration"),Cross*.85f+Air*.1f+FVector(0,0,-120));
        N->SetVariableVec3(TEXT("User.Alignment"),F.Direction);
        // ... and it holds together: little turbulence in still air, more when the wind tears at it
        N->SetVariableFloat(TEXT("User.Turbulence"),FMath::Min(320.f*(1.f+float(Cross.Size())*.004f),1600.f));
    }
    else if(F.Type==EFire::Surface)
    {
        // Air past the burning surface: the wind, less the surface's own motion (cm/s). Hot gas weighs
        // almost nothing, so it gives up most of the robot's speed at once and streams back along the flow;
        // it cannot blow into the plate it burns on.
        const FVector Body=F.Velocity*100.f;
        FVector Flow=(Air-Body).GetClampedToMaxSize(900.f);Flow-=F.Direction*FMath::Min(0.,FVector::DotProduct(Flow,F.Direction));
        // A body that rocks on its legs, stops or turns leaves the flame behind: lean against the acceleration too.
        FVector Lag=-F.Accel*11.f;Lag-=F.Direction*FMath::Min(0.,FVector::DotProduct(Lag,F.Direction));
        const float Draught=FMath::Min(float(Flow.Size())*.01f,9.f); // m/s
        // Fanned flame: longer and thinner, more of it, more torn. In still air it stands and breathes slowly.
        const float Width=55.f*F.Scale/(1.f+Draught*.03f);
        N->SetVariableVec2(TEXT("User.SpriteSize"),FVector2D(Width,Width*1.5f*(1.f+Draught*.06f)));
        N->SetVariableFloat(TEXT("User.SpawnRate"),F.Hold>0?18.f*FMath::Sqrt(F.Scale)*(1.f+Draught*.1f):0.f);
        N->SetVariableFloat(TEXT("User.Turbulence"),FMath::Min(240.f*(1.f+Draught*.3f),900.f));
        const float Small=FMath::Clamp(F.Scale,.18f,1.f);
        const FVector Start=Body*.4f+Flow*.3f+F.Direction*(22.f*FMath::Sqrt(Small))+FVector(0,0,75.f*FMath::Sqrt(Small));
        N->SetVariableVec3(TEXT("User.Velocity"),Start);
        // the gas keeps being dragged toward the speed of the air while it rises
        const FVector Drag=(FVector(Air.X,Air.Y,0)-FVector(Start.X,Start.Y,0)).GetClampedToMaxSize(700.f)*1.5f;
        N->SetVariableVec3(TEXT("User.Acceleration"),FVector(0,0,180.f*Small)+Drag);
        N->SetVariableVec3(TEXT("User.Alignment"),(Flow*.45f+Lag+F.Direction*25.f+FVector(0,0,150)).GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector));
    }
    else
    {
        const float Width=65.f*F.Scale;
        N->SetVariableVec2(TEXT("User.SpriteSize"),FVector2D(Width,Width));
        N->SetVariableFloat(TEXT("User.SpawnRate"),0.f);
        N->SetVariableVec3(TEXT("User.Velocity"),F.Velocity*100.f);
    }
}
// What a running fuel stream is made of besides its core (matched to footage of a real liquid-fuel
// flamethrower): a sheath of flame that starts as thin as the rod and widens steadily with distance, small
// tongues curling up and back off its upper edge, a strong steady light along it, burning droplets
// raining from its underside, and a fire that keeps growing where the fuel lands.
void JetExtras(ARobotFxHost* Host,FFireWorld& State,FFire& F,const FVector& Air,float Dt)
{
    // the same drag the stream's sprites feel (0.4 per second) and the same sag give where the fuel is at an age
    const FVector Cross=(Air-F.Direction*FVector::DotProduct(Air,F.Direction)).GetClampedToMaxSize(900.f);
    const FVector Pull=Cross*.85f+FVector(0,0,-120);
    auto At=[&](float Age){return F.Root+F.Direction*(F.Speed*100.f*(1.f-FMath::Exp(-.4f*Age))/.4f)+Pull*(.5f*Age*Age);};
    const float Reach=F.Speed*100.f*(1.f-FMath::Exp(-.4f*F.Life))/.4f;
    const FVector Tip=F.Blocked?F.HitPoint:At(F.Life);
    const FVector Along=F.Direction*F.Speed;
    const float Detail=FMath::Max(.5f,Host->FineDetail());
    F.LightIn-=Dt;F.SmokeIn-=Dt;F.BillowIn-=Dt;F.SplashIn-=Dt;F.ScarIn-=Dt;F.TongueIn-=Dt;F.SparkIn-=Dt;
    // how long the fuel has been pouring onto one place
    if(F.Blocked && FVector::DistSquared(F.HitPoint,F.SoakAt)<FMath::Square(180.f))F.Soak=FMath::Min(4.f,F.Soak+Dt);
    else {F.Soak=FMath::Max(0.f,F.Soak-Dt*3.f);F.SoakAt=F.HitPoint;}
    if(!F.Blocked)F.SoakAt=FVector(0,0,-1.e7);
    if(F.LightIn<=0)
    {
        // The stream lights everything round it almost steadily: long overlapping pulses, three along its length.
        F.LightIn=.1f;
        const float Glare=Random(.6f,.85f)*F.Scale;
        Host->Flash(At(F.Life*.12f)+FVector(0,0,40),FLinearColor(1.f,.56f,.2f),Glare,4.f,.18f);
        Host->Flash(At(F.Life*.5f)+FVector(0,0,60),FLinearColor(1.f,.52f,.17f),Glare,5.f+Reach*.001f,.18f);
        if(Reach>700.f)Host->Flash(FMath::Lerp(F.Root,Tip,.92f)+FVector(0,0,80),FLinearColor(1.f,.47f,.13f),Glare*(1.f+.15f*F.Soak),5.f,.18f);
    }
    while(F.TongueIn<=0)
    {
        F.TongueIn+=.09f/Detail;
        // Stratified emission guarantees visible crests IN FLIGHT, not a random cluster at the impact.
        // The hot core passes through their bases. The ribbon mesh is centre-pivoted, so lift its
            // centre above the stream, overlapping the lower 12% into the fuel core so its
            // feathered white-hot base emerges from the core instead of sitting on an edge.
        const int32 CrestCount=FMath::Clamp(FMath::RoundToInt(Reach/250.f),1,8);
        const float SpacingM=Reach/(100.f*CrestCount);
        for(int32 Seat=0;Seat<CrestCount;++Seat)
        {
            const float T=FMath::Clamp((Seat+.5f)/CrestCount+.018f*FMath::Sin(F.Clock*6.f+Seat*2.1f+F.Phase),.08f,.9f);
            const float Age=T*F.Life;if(F.Clock<Age)continue; // fuel has not reached this seat yet
            const FVector Here=At(Age);
            if(F.Blocked && FVector::DistSquared(F.Root,Here)>=FVector::DistSquared(F.Root,F.HitPoint)*.94f)continue;
            const float Gain=FMath::Clamp(CrestScale.GetValueOnGameThread(),.25f,6.f)*Random(.8f,1.25f)*F.Scale;
            const float Height=(.2f+.5f*T)*Gain;
            const float Width=FMath::Min((.6f+T)*Gain*FMath::Clamp(CrestWidth.GetValueOnGameThread(),.2f,2.f),SpacingM*1.3f);
            FRobotParticle P;P.Look=ERobotFxLook::Flame;P.Shape=ERobotFxShape::Plane;
            P.FlameAxis=(FVector::UpVector-F.Direction*.22f+Cross*.00015f).GetSafeNormal();
            P.Size0=FVector(Width,Height,1);P.Size1=FVector(Width*.8f,Height,1);
            P.Pos=Here+P.FlameAxis*(Height*38.f);
            P.Vel=Along*(FMath::Exp(-.4f*Age)*.12f)+Air*.0015f;
            P.Drag=.3f;P.Gravity=-.3f;P.Life=Random(.2f,.3f);P.Alpha0=.92f;P.FadeIn=.07f;P.Hold=.3f;
            const float Heat=Random(9.f,13.f);
            // The atlas already contains orange edges. A cooler tint compensates only its
            // hot yellow base, bringing that base to the same white heat as the liquid core.
            P.Color0=FLinearColor(1,1.25f,2.3f)*Heat;P.Color1=FLinearColor(1,.5f,.3f)*(Heat*.6f);
            Host->Spawn(P);
            if(FuelDebug.GetValueOnGameThread() && F.Clock<.35f)
                UE_LOG(LogTemp,Display,TEXT("FLAME_CREST flight_fraction=%.3f height_m=%.2f root=%s impact=%s"),T,Height,*Here.ToString(),*F.HitPoint.ToString());
        }
    }
    if(F.SparkIn<=0)
    {
        // burning droplets leave the underside of the far half and fall, still alight
        F.SparkIn=Random(.075f,.12f)/Detail;
        const float Age=Random(.45f,.95f)*F.Life;
        if(State.Drops.Num()<96)
        {
            FFuelDrop D;D.Pos=At(Age)-FVector(0,0,10);D.TraceFrom=D.Pos;
            D.Velocity=Along*(FMath::Exp(-.4f*Age)*Random(.12f,.3f))+FVector(Random(-.4f,.4f),Random(-.4f,.4f),Random(-1.8f,-.4f));
            if(auto* Source=F.Source.Get())D.Owner=Source->GetOwner();
            State.Drops.Add(D);++State.Emitted;
        }
    }
    // The free stream frays into the existing sheath and falling fuel, without a detached spherical fireball.
    if(F.SmokeIn<=0)
    {
        // Along the stream the fuel burns clean and bright; the black smoke comes off the fire at its far end.
        F.SmokeIn=Random(.28f,.42f)/Detail;
        const FVector From=F.Blocked?F.HitPoint+F.HitNormal*60.f:FMath::Lerp(F.Root,Tip,Random(.9f,1.05f));
        FRobotFx::FireSmoke(Host,From+FVector(0,0,Random(60.f,150.f)*(1.f+.4f*F.Soak)),Random(1.3f,2.1f)*F.Scale*(1.f+.2f*F.Soak),Random(2.4f,3.4f),.92f,Along*(F.Blocked?.02f:.06f)+FVector(0,0,Random(1.4f,2.2f)),.85f);
    }
    if(F.Blocked && F.SplashIn<=0)
    {
        // Where the fuel lands it splashes on along the surface and burns there: small at first, a rolling
        // fireball taller than the stream is thick once it has been fed for a second or two.
        F.SplashIn=Random(.09f,.14f);
        const float Fed=1.f+.3f*F.Soak;
        FVector Slide=FVector::VectorPlaneProject(F.Direction+FMath::VRand()*.7f,F.HitNormal).GetSafeNormal();
        const FVector Out=Slide*Random(2.f,5.f)+F.HitNormal*Random(.5f,1.2f)+FVector(0,0,Random(1.2f,2.4f)*Fed);
        RobotNiagaraFire::Burst(Host,F.HitPoint+F.HitNormal*25.f+Slide*Random(10.f,60.f*Fed),Out,Random(.8f,1.2f)*F.Scale*Fed,Random(.9f,1.4f)*F.Scale*Fed,Random(.35f,.5f),1.7f);
        if(FMath::FRand()<.5f)FRobotFx::Ember(Host,F.HitPoint+F.HitNormal*10.f,Out*1.5f+FMath::VRand()*1.5f,.016f,Random(.5f,1.f),3.f);
    }
    // Fuel that lands on the map sticks, chars the surface and burns on for a few seconds: a new patch
    // wherever the stream has moved on, or the old one fed again if it stays.
    if(F.Blocked && !F.OnRobot && F.ScarIn<=0 && (F.ScarIn<-3.f || FVector::DistSquared(F.HitPoint,F.ScarAt)>FMath::Square(120.f)))
    {
        F.ScarIn=.5f;F.ScarAt=F.HitPoint;
        if(auto* Scars=ARobotScars::Get(Host))Scars->AddFire(F.HitPoint,F.HitNormal,Random(.35f,.55f)*F.Scale,Random(2.5f,4.5f),Random(7.f,11.f));
    }
}
void TickFuel(ARobotFxHost* Host,FFireWorld& State,float Dt)
{
    if(Dt<=0 || Host->GetWorld()->IsPaused())return;
    auto* Combat=Host->GetWorld()->GetSubsystem<URobotCombatSubsystem>();
    int32 Budget=24;
    // Rotate the trace priority so sustained fire cannot starve the older droplets.
    const int32 Count=State.Drops.Num(),Start=Count?State.TraceCursor%Count:0;
    for(int32 K=0;K<Count;++K)
    {
        FFuelDrop& D=State.Drops[(Start+K)%Count];D.Age+=Dt;D.TraceAge+=Dt;D.VisualIn-=Dt;
        if(D.Age>3.f)continue;
        const FVector Before=D.Velocity;
        const FVector Air=Wind(Host,D.Pos)*.0015f;
        D.Velocity=(D.Velocity+FVector(0,0,-9.81f)*Dt-Air)*(FMath::Exp(-.55f*Dt))+Air;
        D.Pos+=(Before+D.Velocity)*(.5f*Dt*100.f);
        if(Budget>0 && D.TraceAge>=.04f)
        {
            --Budget;D.TraceAge=0;
            FHitResult Hit;const FVector Segment=D.Pos-D.TraceFrom;const float Length=Segment.Size();
            bool Contact=Length>.01f && Combat && Combat->FirstHit(D.TraceFrom,Segment/Length,Length*.01f,D.Owner.Get(),Hit);
            // Procedural ground can use height queries instead of cooked collision. Bisect its first crossing.
            if(!Contact && D.TraceFrom.Z>=FRobotGround::Z(D.TraceFrom) && D.Pos.Z<=FRobotGround::Z(D.Pos))
            {
                float A=0,B=1;for(int I=0;I<8;++I){const float M=(A+B)*.5f;const FVector Q=FMath::Lerp(D.TraceFrom,D.Pos,M);if(Q.Z>FRobotGround::Z(Q))A=M;else B=M;}
                Hit.ImpactPoint=FMath::Lerp(D.TraceFrom,D.Pos,B);Hit.ImpactPoint.Z=FRobotGround::Z(Hit.ImpactPoint);
                const FVector Q=Hit.ImpactPoint;Hit.ImpactNormal=FVector(FRobotGround::Z(Q-FVector(10,0,0))-FRobotGround::Z(Q+FVector(10,0,0)),FRobotGround::Z(Q-FVector(0,10,0))-FRobotGround::Z(Q+FVector(0,10,0)),20).GetSafeNormal();Contact=true;
            }
            if(Contact)
            {
                const FVector N=FVector(Hit.ImpactNormal).GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector);
                if(Cast<ARobotPawn>(Hit.GetActor())){D.Age=4.f;continue;}
                if(N.Z>.55f)
                {
                    ++State.Landed;D.Age=4.f;
                    if(!FRobotNet::IsClient(Host))
                    {
                        const float Size=Random(.23f,.36f),Life=Random(3.5f,5.f),Smoke=Life+3.f;
                        if(auto* Scars=ARobotScars::Get(Host)){Scars->AddFire(Hit.ImpactPoint,N,Size,Life,Smoke);++State.Deposits;}
                        if(FRobotNet::HasRemotes(Host))FRobotNet::Record(Host,MoveTemp(FRobotNetEvent(ERobotNetEv::Fire).SetA(Hit.ImpactPoint).SetN(N).SetF(0,Size).SetF(1,Life).SetF(2,Smoke)),true);
                        if(FuelDebug.GetValueOnGameThread() && State.Deposits<=5)UE_LOG(LogTemp,Display,TEXT("LIQUID_FUEL_CONTACT pos=%s normal=%s life=%.2f"),*Hit.ImpactPoint.ToString(),*N.ToString(),Life);
                    }
                    continue;
                }
                // Fuel that strikes a wall sticks and runs down it; it cannot ignite the floor behind cover.
                D.Pos=Hit.ImpactPoint+N*3.f;D.Velocity=FVector::VectorPlaneProject(D.Velocity,N)*.35f+FVector(0,0,-.6f);
            }
            D.TraceFrom=D.Pos;
        }
        if(D.VisualIn<=0)
        {
            D.VisualIn=.065f;
            FRobotParticle P;P.Look=ERobotFxLook::Glow;P.Shape=ERobotFxShape::Shard;P.Pos=D.Pos;P.Vel=D.Velocity;
            P.Gravity=9.81f;P.Size0=FVector(.035f,.035f,.065f);P.Size1=P.Size0*.45f;P.Stretch=.015f;
            P.Color0=FLinearColor(9.f,3.8f,.6f);P.Color1=FLinearColor(2.f,.28f,.015f);P.Life=.08f;Host->Spawn(P);
            P.Look=ERobotFxLook::Flame;P.Shape=ERobotFxShape::Plane;P.Size0=FVector(.09f,.19f,1);P.Size1=FVector(.045f,.24f,1);
            P.FlameAxis=(-D.Velocity*.1f+FVector(0,0,1)).GetSafeNormal();P.Life=.13f;P.Color0=FLinearColor(3.f,1.2f,.12f);Host->Spawn(P);
        }
    }
    State.TraceCursor=Start+24;State.Drops.RemoveAllSwap([](const FFuelDrop& D){return D.Age>3.f;},EAllowShrinking::No);
    if(FuelDebug.GetValueOnGameThread())
    {
        State.DebugIn-=Dt;if(State.DebugIn<=0){State.DebugIn=1;UE_LOG(LogTemp,Display,TEXT("LIQUID_FUEL emitted=%d live=%d landed=%d deposits=%d"),State.Emitted,State.Drops.Num(),State.Landed,State.Deposits);}
    }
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
    F->Bright=.45f; // Keep a hot fuel core, but let the large flame crests define the silhouette.
    // Match the damage ray's first blocking surface; the visual jet cannot continue through a wall.
    FHitResult Hit;FCollisionQueryParams Query(SCENE_QUERY_STAT(NiagaraFuelJet),true);if(const auto* Actor=Cast<AActor>(W))Query.AddIgnoredActor(Actor);
    F->Blocked=false;
    if(W->GetWorld()->LineTraceSingleByChannel(Hit,Root,Root+F->Direction*Weapon.Range*100.f,ECC_Visibility,Query))
    {
        F->Life=FMath::Clamp(FVector::Dist(Root,Hit.ImpactPoint)/(F->Speed*100.f),.025f,F->Life);
        F->Blocked=true;F->OnRobot=Cast<ARobotPawn>(Hit.GetActor())!=nullptr;F->HitPoint=Hit.ImpactPoint;F->HitNormal=FVector(Hit.ImpactNormal).GetSafeNormal(UE_SMALL_NUMBER,-F->Direction);
    }
    Parameters(*F,Wind(W,Root));if(New)F->Component->Activate(true);return true;
}
bool RobotNiagaraFire::Surface(const UObject* W,USceneComponent* Source,const FVector& Root,const FVector& Normal,const FVector& Velocity,float Scale)
{
    auto* State=WorldFor(W);if(!State)return false;FFire* F=nullptr;
    for(auto& I:State->Items)if(I.Active && I.Type==EFire::Surface && ((Source && I.Source.Get()==Source) || (!Source && !I.HadSource && FVector::DistSquared(I.Root,Root)<2500))){F=&I;break;}
    if(!F && !Source)
    {
        // Fires on the ground and in the trees may not use up the pool: a burning robot must always find an emitter.
        int32 Loose=0;for(const auto& I:State->Items)Loose+=I.Active && I.Type==EFire::Surface && !I.HadSource;
        if(Loose>=18){++State->Dropped;return true;}
    }
    bool New=!F;if(!F)F=Take(*State,EFire::Surface);if(!F)return true;
    // A fire that is already burning keeps the velocity measured at its own surface point (Tick): the
    // robot's overall speed knows nothing of the sway of the arm or plate the flame sits on.
    Bind(*F,Source,Root,Normal);if(New || !Source)F->Velocity=Velocity.GetClampedToMaxSize(35);F->Scale=FMath::Clamp(Scale,.15f,3.f);
    // Little pools have short, closely overlapping flames, rather than detached bright wisps drifting metres away.
    const bool LittlePool=!Source && Scale<=.55f;F->Life=LittlePool?.4f:.68f;F->Bright=.55f;F->Hold=.28f;F->Tail=1.2f;
    Parameters(*F,Wind(W,Root));if(New)F->Component->Activate(true);return true;
}
bool RobotNiagaraFire::Ground(const UObject* W,const FVector& Root,float Scale){return Surface(W,nullptr,Root,FVector::UpVector,FVector::ZeroVector,Scale);}
bool RobotNiagaraFire::Burst(const UObject* W,const FVector& Root,const FVector& Velocity,float Width,float Length,float Life,float Intensity)
{
    auto* State=WorldFor(W);if(!State)return false;auto* F=Take(*State,EFire::Burst);if(!F)return true;
    F->Root=Root;F->Velocity=Velocity;F->Scale=FMath::Clamp(FMath::Max(Width,Length)*1.2f,.1f,3.f);F->Life=FMath::Clamp(Life,.08f,1.2f);F->Tail=F->Life+.15f;F->Bright=FMath::Clamp(Intensity*.6f,.35f,1.35f);
    Parameters(*F,Wind(W,Root));F->Component->Activate(true);return true;
}
void RobotNiagaraFire::Tick(ARobotFxHost* Host,float Dt)
{
    auto* State=Worlds.Find(Host->GetWorld());if(!State)return;
    if(!Enabled.GetValueOnGameThread()){Clear(Host->GetWorld());return;}
    const bool Paused=Dt<=0 || Host->GetWorld()->IsPaused();
    const float ComponentDt=Host->GetWorld()->GetDeltaSeconds()*Host->CustomTimeDilation;
    const float TimeScale=ComponentDt>SMALL_NUMBER?FMath::Clamp(Dt/ComponentDt,.001f,20.f):1.f;
    // By index: a running jet starts fireballs of its own below, and those may grow the array.
    for(int32 Index=0;Index<State->Items.Num();++Index)
    {
        FFire& F=State->Items[Index];if(!F.Active)continue;
        auto* N=F.Component.Get();if(!N){F.Active=false;continue;}
        N->SetPaused(Paused);N->SetCustomTimeDilation(TimeScale);if(Paused)continue;
        F.Hold=FMath::Max(0.f,F.Hold-Dt);F.Tail-=Dt;F.Clock+=Dt;
        if(auto* Source=F.Source.Get())
        {
            const auto& Transform=Source->GetComponentTransform();const FVector Root=Transform.TransformPosition(F.LocalRoot);
            // Compare the same local surface point across transforms. Randomising a
            // burn's emission point must not masquerade as sudden robot movement.
            const FVector Motion=F.HadRoot?Root-F.PreviousSourceTransform.TransformPosition(F.LocalRoot):FVector::ZeroVector;
            if(F.HadRoot && Motion.SizeSquared()>FMath::Square(300.f))N->ReinitializeSystem();
            else if(F.HadRoot && F.Type==EFire::Surface)
            {
                // The raw frame-to-frame speed of the point is noisy; a short filter keeps the real sway of a
                // walking robot (about one to two steps a second) and gives a usable acceleration.
                const FVector Raw=(Motion/(100.f*FMath::Max(.001f,Dt))).GetClampedToMaxSize(35),Before=F.Velocity;
                F.Velocity=FMath::Lerp(Before,Raw,1.f-FMath::Exp(-Dt/.07f));
                const FVector Push=((F.Velocity-Before)/FMath::Max(.001f,Dt)).GetClampedToMaxSize(60);
                F.Accel=FMath::Lerp(F.Accel,Push,1.f-FMath::Exp(-Dt/.12f));
            }
            F.Root=Root;F.Direction=Transform.TransformVectorNoScale(F.LocalDirection).GetSafeNormal();F.PreviousRoot=Root;F.PreviousSourceTransform=Transform;F.HadRoot=true;
        }
        else if(F.HadSource)F.Hold=0;
        if(F.Tail<=0){N->DeactivateImmediate();N->SetVisibility(false);F.Active=false;continue;}
        const FVector Air=Wind(Host,F.Root);
        N->SetVisibility(true);Parameters(F,Air);
        if(F.Type==EFire::Jet && F.Hold>0)
        {
            // on a copy: the array may move while the jet sheds its fireballs
            FFire Stream=F;JetExtras(Host,*State,Stream,Air,Dt);
            FFire& Kept=State->Items[Index];Kept.LightIn=Stream.LightIn;Kept.SmokeIn=Stream.SmokeIn;Kept.BillowIn=Stream.BillowIn;Kept.SplashIn=Stream.SplashIn;Kept.ScarIn=Stream.ScarIn;Kept.ScarAt=Stream.ScarAt;
            Kept.TongueIn=Stream.TongueIn;Kept.SparkIn=Stream.SparkIn;Kept.Soak=Stream.Soak;Kept.SoakAt=Stream.SoakAt;
        }
    }
    TickFuel(Host,*State,Dt);
    for(auto It=Worlds.CreateIterator();It;++It)if(!It.Key().IsValid())It.RemoveCurrent();
}
void RobotNiagaraFire::Clear(UWorld* W)
{
    if(auto* State=Worlds.Find(W))
    {
        State->Drops.Reset();State->Emitted=State->Landed=State->Deposits=State->TraceCursor=0;
        for(auto& F:State->Items)if(auto* N=F.Component.Get()){N->DeactivateImmediate();N->SetVisibility(false);F.Active=false;}
    }
}
RobotNiagaraFire::FStats RobotNiagaraFire::Stats(const UObject* W)
{
    FStats Result;if(!W)return Result;if(const auto* State=Worlds.Find(W->GetWorld()))
    {Result.Components=State->Items.Num();Result.Dropped=State->Dropped;for(const auto& F:State->Items)if(F.Active){++Result.Active;F.Type==EFire::Jet?++Result.Jets:F.Type==EFire::Surface?++Result.Surfaces:++Result.Bursts;}}return Result;
}
TArray<UNiagaraComponent*> RobotNiagaraFire::Components(const UObject* W)
{TArray<UNiagaraComponent*> Result;if(W)if(const auto* State=Worlds.Find(W->GetWorld()))for(const auto& F:State->Items)if(F.Active && F.Component.IsValid())Result.Add(F.Component.Get());return Result;}
