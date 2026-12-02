// Opt-in end-to-end movement regression, including the Shipping executable.
// Two separate processes use -RDNetSyncReview [-RDPackHost | -RDPackAddress=...].
#include "RobotDiagnostics.h"
#include "RobotDuelGameMode.h"
#include "RobotOnline.h"
#include "RobotNet.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "RobotCombat.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"

namespace
{
void Note(UWorld* W, const TCHAR* Kind, const FString& Text)
{
    FRobotDiagnostics::Event(W, Kind, Text);
}
int32 ReflectionFailures()
{
    const FRobotNetMove A;
    int32 Failed=0;
    auto Different=[&](const FRobotNetMove& B){Failed+=FRobotNetMove::StaticStruct()->CompareScriptStruct(&A,&B,0)?1:0;};
    FRobotNetMove B=A;B.Loc.X=100;Different(B);
    B=A;B.Vel.Y=2;Different(B);
    B=A;B.HullYaw=1;Different(B);
    B=A;B.TorsoYaw=-1;Different(B);
    B=A;B.Pitch=.3f;Different(B);
    B=A;B.Time=1;Different(B);
    B=A;B.Ack=1;Different(B);
    B=A;B.bForced=true;Different(B);
    FRobotNetMove Copy;FRobotNetMove::StaticStruct()->CopyScriptStruct(&Copy,&B);
    Failed+=!Copy.bForced;
    Failed+=!FRobotNetMove::StaticStruct()->CompareScriptStruct(&A,&A,0);
    B=A;B.Guns.Add(FRobotNetGunPose());Different(B);
    FRobotNetMove C=B;C.Guns[0].Pitch=1234;Failed+=FRobotNetMove::StaticStruct()->CompareScriptStruct(&B,&C,0)?1:0;
    C=B;C.Guns[0].Yaw=-321;Failed+=FRobotNetMove::StaticStruct()->CompareScriptStruct(&B,&C,0)?1:0;
    FRobotNetMove::StaticStruct()->CopyScriptStruct(&Copy,&C);Failed+=Copy.Guns!=C.Guns;
    TArray<uint8> Bytes;FMemoryWriter Writer(Bytes);bool Saved=false;C.NetSerialize(Writer,nullptr,Saved);
    FMemoryReader Reader(Bytes);FRobotNetMove RoundTrip;bool Loaded=false;RoundTrip.NetSerialize(Reader,nullptr,Loaded);
    Failed+=!Saved || !Loaded || RoundTrip.Guns!=C.Guns;
    return Failed;
}
void Controls(ARobotPawn* R,float T)
{
    R->Input=FRobotInput();
    if(T<3)return;
    const float Yaw=T<12?2.7f:-3.05f;
    R->Input.bHasAim=true;
    R->Input.Aim=R->TorsoPos()+FVector(FMath::Cos(Yaw)*12000,FMath::Sin(Yaw)*12000,T<12?1700.f:-1900.f);
    if(T<5 || (T>=15 && T<17))R->Input.Throttle=.65f;
    if(T>=5 && T<7)R->Input.Turn=.6f;
    if(T>=15 && T<17)R->Input.Turn=-.4f;
    if((T>=9 && T<10)||(T>=19 && T<20))R->Input.bFireL=R->Input.bFireR=true;
}
}

void RobotNetSyncReview(UWorld* W)
{
    static double Started=FPlatformTime::Seconds(),NextSample=0;
    static int32 Phase=0;
    static bool Teleported=false;
    const bool Host=FParse::Param(FCommandLine::Get(),TEXT("RDPackHost"));
    const double Now=FPlatformTime::Seconds();
    if(Now-Started>90){Note(W,TEXT("net_sync_timeout"),TEXT("fixture did not finish"));FPlatformMisc::RequestExit(false);return;}
    if(Phase==0 && Now-Started>.5)
    {
        Note(W,TEXT("net_sync_reflection"),FString::Printf(TEXT("failed=%d checks=15"),ReflectionFailures()));
        Phase=1;
        if(auto* O=URobotOnlineSubsystem::Get(W))
        {
            if(Host){auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();G->SetMapChoice(0);G->SetMode(ERobotMatchMode::VsAI);O->Host(G,false);}
            else{FString Address=TEXT("127.0.0.1:7799");FParse::Value(FCommandLine::Get(),TEXT("RDPackAddress="),Address);O->JoinIP(W->GetFirstPlayerController(),Address);}
        }
        return;
    }
    auto* GS=ARobotNetGameState::Get(W);
    auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();
    if(Host && Phase==1 && W->GetNumPlayerControllers()>=2 && GS && G && W->GetNetMode()==NM_ListenServer)
    {
        G->BuildSlots();
        for(auto& S:GS->Slots)S.Preset=0;
        G->PlayerPreset=0;G->StartMatch();G->FinishPerks();G->State=ERobotMatchState::Fight;
        // Fixture epoch: the combat HUD's MatchTime is a replicated display
        // value and may pause between updates. Never use it to hold fire.
        G->Countdown=-W->GetTimeSeconds();
        if(auto* C=URobotCombatSubsystem::Get(W))C->bFighting=true;
        for(FConstPlayerControllerIterator It=W->GetPlayerControllerIterator();It;++It)
            if(auto* PC=Cast<ARobotPlayerController>(It->Get())){PC->NetPerk=FRobotPerkPick();PC->SetActorTickEnabled(false);}
        for(auto* R:GS->Robots())if(R){R->Place(FVector2D(25000,20000+R->Team*3000),0);R->bSafe=false;R->ForceNetUpdate();}
        Phase=2;Note(W,TEXT("net_sync_started"),TEXT("real human possession; move, yaw, pitch, fire, server teleport, repeat"));
    }
    if(!GS || GS->MatchState!=ERobotMatchState::Fight)return;
    const auto* Net=URobotNetSubsystem::Get(W);
    if(!Host && (GS->Countdown>=0 || !Net))return;
    const float T=Host?G->MatchTime:FMath::Max(0.f,Net->ServerNow()+GS->Countdown);
    if(Host && T>=12 && !Teleported)
    {
        Teleported=true;
        for(auto* R:GS->Robots())if(R){R->Place(FVector2D(28000,20000+R->Team*3000),2.8f);R->Input=FRobotInput();R->ForceNetUpdate();}
        Note(W,TEXT("net_sync_teleport"),TEXT("authority relocated both pilots by >10m"));
    }
    auto* LocalPC=W->GetFirstPlayerController();
    if(LocalPC)
    {
        LocalPC->SetActorTickEnabled(false);
        if(auto* R=Cast<ARobotPawn>(LocalPC->GetPawn());R && (!W->IsNetMode(NM_Client)||R->bNetBuilt))Controls(R,T);
    }
    if(Now>=NextSample)
    {
        NextSample=Now+.1;
        for(auto* R:GS->Robots())if(R)
        {
            const FVector L=R->GetActorLocation();
            const float VisualYaw=R->TorsoPivot?R->TorsoPivot->GetComponentRotation().Yaw:0;
            float GunPitch=0;if(R->Weapons.Num() && R->Weapons[0].Muzzle)GunPitch=R->Weapons[0].Muzzle->GetComponentRotation().Pitch;
            Note(W,TEXT("net_sync_pose"),FString::Printf(TEXT("t=%.3f team=%d mine=%d x=%.3f y=%.3f z=%.3f hull=%.6f torso=%.6f pitch=%.6f visual_yaw=%.4f gun_pitch=%.4f ack=%u state_time=%.3f shots=%d"),T,R->Team,R->IsLocallyControlled(),L.X,L.Y,L.Z,R->HullYaw,R->TorsoYaw,R->Pitch,VisualYaw,GunPitch,R->NetMove.Ack,R->NetMove.Time,R->Tally.Shots));
        }
    }
    if(T>(Host?26:24))
    {
        Note(W,TEXT("net_sync_complete"),Host?TEXT("host"):TEXT("client"));FPlatformMisc::RequestExit(false);
    }
}
