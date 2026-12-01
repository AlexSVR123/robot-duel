// Opt-in Shipping regression: real shop RPC, per-player funds and remote pilot names.
#include "RobotDiagnostics.h"
#include "RobotOnline.h"
#include "RobotNet.h"
#include "RobotDuelGameMode.h"
#include "RobotWar.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "RobotHudInput.h"
#include "RobotCombat.h"
#include "GameFramework/PlayerState.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

namespace
{
void ArmoryNetTick(UWorld* W)
{
    static const bool Enabled=FParse::Param(FCommandLine::Get(),TEXT("RDArmoryNetReview"));
    if(!Enabled || !W || !W->IsGameWorld() || !W->HasBegunPlay())return;
    static double Started=FPlatformTime::Seconds(),Done=0;
    static int32 Phase=0,Index=INDEX_NONE,Top=INDEX_NONE,ExpectedLevel=0;
    static float ExpectedCredits=0;
    const double Now=FPlatformTime::Seconds();const bool Host=FParse::Param(FCommandLine::Get(),TEXT("RDPackHost"));
    auto Note=[&](const TCHAR* Event,const FString& Text){FRobotDiagnostics::Event(W,Event,Text);};
    if(Now-Started>100){Note(TEXT("armory_net_fail"),TEXT("timeout"));FPlatformMisc::RequestExit(false);return;}
    if(Phase==0 && Now-Started>.5)
    {
        Phase=1;auto* O=URobotOnlineSubsystem::Get(W);if(!O)return;
        if(Host){auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();G->SetMapChoice(1);G->SetMode(ERobotMatchMode::Team3v3);O->Host(G,false);}
        else{FString Address=TEXT("127.0.0.1:7802");FParse::Value(FCommandLine::Get(),TEXT("RDPackAddress="),Address);O->JoinIP(W->GetFirstPlayerController(),Address);}
        return;
    }
    auto* GS=ARobotNetGameState::Get(W);auto* PC=Cast<ARobotPlayerController>(W->GetFirstPlayerController());if(!GS || !PC)return;
    const auto& D=URobotDuelDataSubsystem::D(W);
    const int32 Basic=D.Fusions.IndexOfByPredicate([](const FFusionRecipe& F){return F.Result==TEXT("stormMg");});
    Top=D.Fusions.IndexOfByPredicate([](const FFusionRecipe& F){return F.Result==TEXT("phoenix");});
    if(Basic<0 || Top<0)return;
    if(Host)
    {
        auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();if(!G)return;
        if(Phase==1 && W->GetNumPlayerControllers()>=2)
        {
            G->BuildSlots();const int32 Preset=D.Presets.IndexOfByPredicate([](const FPresetDef& P){return P.Loadout.Chassis==TEXT("aegis");});
            if(Preset>=0){G->PlayerPreset=Preset;for(auto& Slot:GS->Slots)Slot.Preset=Preset;}
            G->StartMatch();G->FinishPerks();G->State=ERobotMatchState::Fight;G->Countdown=0;
            if(auto* C=URobotCombatSubsystem::Get(W))C->bFighting=true;
            for(FConstPlayerControllerIterator It=W->GetPlayerControllerIterator();It;++It)if(auto* Player=Cast<ARobotPlayerController>(It->Get())){Player->NetPerk=FRobotPerkPick();Player->SetActorTickEnabled(false);if(!Player->IsLocalController())Index=G->War->EconomyIndex(Cast<ARobotPawn>(Player->GetPawn()));}
            if(Index<0)return;
            G->War->SetActorTickEnabled(false);for(ARobotPawn* R:G->Robots)if(R){R->Input=FRobotInput();if(auto* C=R->GetController();C && !C->IsPlayerController())C->SetActorTickEnabled(false);}
            auto& P=G->War->Economy(Index);P.Lo.Weapons.Reset();P.Credits=50000;P.Wl.Add(TEXT("mg"),2);
            const auto Initial=G->War->Buy(Index,FWarItem::Assemble(TEXT("armR"),Basic));
            auto* R=G->War->Commander(Index);R->Place(G->War->Shops[0],0);R->bSafe=true;
            const auto Q=G->War->Quote(Index,FWarItem::Assemble(TEXT("armL"),Top));ExpectedCredits=P.Credits-Q.Cost;ExpectedLevel=Q.Level;
            if(!Initial.bOk || !Q.bOk){Note(TEXT("armory_net_fail"),TEXT("host fixture recipe unavailable"));FPlatformMisc::RequestExit(false);return;}
            Note(TEXT("armory_net_ready"),FString::Printf(TEXT("player_slot=%d initial_right=stormMg target_left=phoenix"),Index));Phase=2;
        }
        if(Phase==2 && G->War)
        {
            const auto& P=G->War->Economy(Index);if(P.Lo.Weapons.FindRef(TEXT("armL"))!=TEXT("phoenix"))return;
            const bool Good=P.Lo.Weapons.FindRef(TEXT("armR"))==TEXT("stormMg") && FMath::IsNearlyEqual(P.Credits,ExpectedCredits,.01f) && P.Wl.FindRef(TEXT("phoenix"))==ExpectedLevel;
            Note(Good?TEXT("armory_net_server_pass"):TEXT("armory_net_fail"),TEXT("server shop RPC: other fusion retained, exact debit once, inherited MK"));Phase=3;Done=Now+3;
        }
    }
    else
    {
        if(GS->MatchState!=ERobotMatchState::Fight || !GS->Presentation() || !GS->Presentation()->War)return;
        auto* War=GS->Presentation()->War.Get();auto* R=Cast<ARobotPawn>(PC->GetPawn());if(!R || !R->bNetBuilt || !R->bSafe)return;
        PC->SetActorTickEnabled(false);Index=War->LocalEconomyIndex();if(Index<0)return;const auto& P=War->Economy(Index);
        if(Phase==1 && P.Lo.Weapons.FindRef(TEXT("armR"))==TEXT("stormMg") && P.Credits>10000)
        {
            const auto Q=War->Quote(Index,FWarItem::Assemble(TEXT("armL"),Top));if(!Q.bOk)return;
            ExpectedCredits=P.Credits-Q.Cost;ExpectedLevel=Q.Level;War->Buy(Index,FWarItem::Assemble(TEXT("armL"),Top));Phase=2;
        }
        if(Phase==2 && P.Lo.Weapons.FindRef(TEXT("armL"))==TEXT("phoenix") && R->Loadout.Weapons.FindRef(TEXT("armL"))==TEXT("phoenix"))
        {
            bool NameOk=false;for(auto* Ally:GS->Robots())if(Ally!=R && Ally->Team==R->Team && !Ally->NetSpawn.Pilot.IsEmpty())NameOk|=RobotHudInput::PlayerName(*Ally)==Ally->NetSpawn.Pilot;
            const bool Good=P.Lo.Weapons.FindRef(TEXT("armR"))==TEXT("stormMg") && FMath::IsNearlyEqual(P.Credits,ExpectedCredits,.01f) && P.Wl.FindRef(TEXT("phoenix"))==ExpectedLevel && NameOk;
            Note(Good?TEXT("armory_net_client_pass"):TEXT("armory_net_fail"),TEXT("client receives both fusion guns, correct wallet/MK and teammate pilot name"));Phase=3;Done=Now+1;
        }
    }
    if(Phase==3 && Now>Done)FPlatformMisc::RequestExit(false);
}
}
void RobotArmoryNetReview(UWorld* World){ArmoryNetTick(World);}
