#include "RobotMenuPreview.h"
#include "RobotDuelGameMode.h"
#include "RobotDiagnostics.h"
#include "RobotPawn.h"
#include "RobotArena.h"
#include "RobotProjectile.h"
#include "RobotVillageScenery.h"
#include "RobotDuelHUD.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

namespace
{
struct FReview:TSharedFromThis<FReview>
{
    TWeakObjectPtr<UWorld> World;TWeakObjectPtr<AActor> Fixture;int32 Case=-1,Pass=0,Fail=0,Phase=0;double At=0;bool Capture=false,Quit=false;
    ARobotDuelGameMode* G()const{return World->GetAuthGameMode<ARobotDuelGameMode>();}
    void Check(bool Good,const FString& Text)
    {Good?++Pass:++Fail;UE_LOG(LogTemp,Display,TEXT("MENU_PREVIEW_TEST %s %s"),Good?TEXT("PASS"):TEXT("FAIL"),*Text);FRobotDiagnostics::Event(World.Get(),Good?TEXT("menu_preview_pass"):TEXT("menu_preview_fail"),Text);}
    void Prepare()
    {
        auto* Mode=G();const auto& D=URobotDuelDataSubsystem::D(World.Get());Mode->bMenuMapOverview=false;
        const int32 Map=FMath::Max(0,Case)/4,Variant=FMath::Max(0,Case)/2%2,Team=FMath::Max(0,Case)%2;
        const int32 Heavy=D.Presets.IndexOfByPredicate([](const FPresetDef& P){return P.Loadout.Chassis==TEXT("aegis");});
        Mode->PlayerPreset=Mode->ShownA=Variant && Heavy>=0?Heavy:0;Mode->EnemyPreset=Mode->ShownB=Variant?0:FMath::Max(0,Heavy);
        Mode->MenuShowTeam=Team;
        if(Case<0)
        {
            Mode->SetMapChoice(0);
            auto* A=World->SpawnActor<AActor>();Fixture=A;auto* M=NewObject<UStaticMeshComponent>(A);A->SetRootComponent(M);A->AddInstanceComponent(M);
            M->SetStaticMesh(FRobotShapes::Cube());M->SetCollisionProfileName(TEXT("BlockAll"));M->RegisterComponent();M->SetWorldLocation(FVector(0,-550,350));M->SetWorldScale3D(FVector(6,12,7));
        }
        else if(Map!=Mode->MapChoice())Mode->SetMapChoice(Map);
        Mode->SetMode(ERobotMatchMode::Team5v5Watch);Mode->Tick(.001f);
        if(auto* PC=World->GetFirstPlayerController())if(auto* H=Cast<ARobotDuelHUD>(PC->GetHUD())){H->MenuPage=0;H->MenuSeenEntries=Mode->MenuEntries;}
        At=FPlatformTime::Seconds()+1.5;Phase=1;
    }
    void Inspect()
    {
        auto* Mode=G();const auto& D=URobotDuelDataSubsystem::D(World.Get());const auto& Map=Mode->bLargeMap?Mode->WarMapDef():D.Arena;
        Check(Mode->Robots.Num()==2,FString::Printf(TEXT("case=%d map=%d two display robots"),Case,Mode->MapChoice()));
        const ARobotPawn* Shown=nullptr;
        for(const auto& P:Mode->Robots)if(auto* R=P.Get())
        {
            const ARobotPawn* Other=nullptr;for(const auto& O:Mode->Robots)if(O && O!=P){Other=O;break;}
            FString Why;const bool Good=RobotMenuPreview::Clear(R,Other,Map,&Why);Check(Good,FString::Printf(TEXT("case=%d team=%d supported clear footprint %s pos=%s bounds=%s"),Case,R->Team,*Why,*R->GetActorLocation().ToCompactString(),*R->GetComponentsBoundingBox(true).ToString()));
            if(Fixture.IsValid())Check(!RobotMenuPreview::Bounds(R).Intersect(Fixture->GetComponentsBoundingBox(true)),TEXT("forced crate covering old spawn does not intersect display robot"));
            if(R->Team==Mode->MenuShowTeam)Shown=R;
        }
        auto* PC=World->GetFirstPlayerController();Check(Shown && PC && RobotMenuPreview::CameraClear(Shown,PC->GetViewTarget()->GetActorLocation()),FString::Printf(TEXT("case=%d team=%d feet torso head and camera clear"),Case,Mode->MenuShowTeam));
        if(Capture && Case>=0 && Case/2%2==1)
        {
            const FString Dir=FPaths::ProjectSavedDir()/TEXT("MenuPreviewReview");IFileManager::Get().MakeDirectory(*Dir,true);
            FScreenshotRequest::RequestScreenshot(Dir/FString::Printf(TEXT("map-%d-team-%d.png"),Mode->MapChoice(),Mode->MenuShowTeam),false,false);
        }
        Phase=2;At=FPlatformTime::Seconds()+.4;
    }
    bool Step()
    {
        if(!World.IsValid())return false;if(FPlatformTime::Seconds()<At)return true;
        if(Phase==0)Prepare();else if(Phase==1)Inspect();else
        {
            if(Fixture.IsValid()){Fixture->Destroy();Fixture=nullptr;}
            if(++Case>=32)
            {
                FRobotDiagnostics::Event(World.Get(),TEXT("menu_preview_complete"),FString::Printf(TEXT("passed=%d failed=%d maps=8 cases=33"),Pass,Fail));
                UE_LOG(LogTemp,Display,TEXT("MENU_PREVIEW_TEST_COMPLETE passed=%d failed=%d"),Pass,Fail);if(Quit)FPlatformMisc::RequestExit(false);return false;
            }
            Phase=0;At=FPlatformTime::Seconds()+.1;
        }
        return true;
    }
    void Start(UWorld* W,bool Shots,bool Exit)
    {World=W;Capture=Shots;Quit=Exit;G()->EnterMenu();FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self=AsShared()](float){return Self->Step();}));}
};
void Run(const TArray<FString>& Args,UWorld* W){if(W)MakeShared<FReview>()->Start(W,Args.Contains(TEXT("capture")),Args.Contains(TEXT("quit")));}
FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.MenuPreviewReview"),TEXT("Check blocked preview spawns, slopes, both cameras and all eight maps. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
void RobotMenuPreviewPackageReview(UWorld* W)
{static TWeakObjectPtr<UWorld> Started;if(W && Started.Get()!=W){Started=W;MakeShared<FReview>()->Start(W,true,true);}}
