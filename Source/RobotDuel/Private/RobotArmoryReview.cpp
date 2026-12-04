#include "RobotDuelGameMode.h"
#include "RobotDuelHUD.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "RobotFusionAssembly.h"
#include "RobotHudInput.h"
#include "RobotWeaponReticles.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "Containers/Ticker.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
struct FArmoryReview
{
    TWeakObjectPtr<UWorld> World;int32 Phase=0,Passed=0,Failed=0,CapturedPhase=-1;double At=0;bool Capture=false,Quit=false;
    int32 Basic=INDEX_NONE,Top=INDEX_NONE;
    ARobotDuelGameMode* G()const{return World->GetAuthGameMode<ARobotDuelGameMode>();}
    ARobotWar* War()const{return G()->War;}
    ARobotPlayerController* PC()const{return Cast<ARobotPlayerController>(World->GetFirstPlayerController());}
    ARobotDuelHUD* H()const{return Cast<ARobotDuelHUD>(PC()->GetHUD());}
    void Check(bool Good,const TCHAR* Name){Good?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("ARMORY_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Name);}
    void Freeze()
    {
        G()->SetActorTickEnabled(false);War()->SetActorTickEnabled(false);
        for(ARobotPawn* R:G()->Robots)if(R){R->SetActorTickEnabled(false);R->Input=FRobotInput();if(auto* C=R->GetController())C->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R))M->SetComponentTickEnabled(false);}
    }
    void Shot(const TCHAR* Name){if(Capture)FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir()/TEXT("ArmoryReview")/(FString(Name)+TEXT(".png")),false,false);}
    void Thermal()
    {
        FRobotWeapon W;W.Fit.Def.Heat=20;W.Fit.Def.LocalHeatCapacity=100;W.Fit.Def.LocalCoolingRate=10;W.Fit.Def.ShotRecovery=0;W.Fit.Def.Salvo=1;W.Fit.Mult=1;
        W.LocalHeat=100;W.bThermalLocked=true;W.CoolWeapon(1.9f);
        Check(!W.HasShotHeatRoom() && W.bThermalLocked,TEXT("a pulse is blocked while it would exceed capacity"));
        W.CoolWeapon(.1f);Check(W.HasShotHeatRoom() && !W.bThermalLocked && W.HeatFraction()>.79f,TEXT("one pulse unlocks at 80% heat instead of waiting for 35%"));
        W.AddShotHeat();Check(W.bThermalLocked && FMath::IsNearlyEqual(W.LocalHeat,100),TEXT("the allowed warm pulse consumes its full budget and locks until another fits"));
        W.LocalHeat=90;Check(FMath::IsNearlyEqual(W.HeatWaitSeconds(),1),TEXT("thermal wait reports time for one pulse"));
        W.Fit.Def.LocalHeatCapacity=5;W.LocalHeat=0;Check(W.HasShotHeatRoom() && W.ThermalProfile().Capacity>=20,TEXT("an upgraded high-heat weapon can fire once from cold"));
        // The overheat latch (rules.overheatResume): the same gun with a resume share of 35%.
        FRobotWeapon Lw;Lw.Fit.Def.Heat=20;Lw.Fit.Def.LocalHeatCapacity=100;Lw.Fit.Def.LocalCoolingRate=10;Lw.Fit.Def.ShotRecovery=0;Lw.Fit.Def.Salvo=1;Lw.Fit.Mult=1;Lw.HeatResume=.35f;
        Lw.LocalHeat=60;Lw.AddShotHeat();Check(!Lw.bHeatLatched && Lw.HasShotHeatRoom(),TEXT("a shot that leaves room for the next pulse does not latch"));
        Lw.AddShotHeat();Check(Lw.bHeatLatched && Lw.bThermalLocked,TEXT("the shot that leaves no room for the next pulse latches the gun"));
        Lw.CoolWeapon(2.f);Check(!Lw.HasShotHeatRoom() && Lw.bThermalLocked && FMath::IsNearlyEqual(Lw.LocalHeat,80),TEXT("a latched gun stays locked after it has cooled by one pulse"));
        Check(FMath::IsNearlyEqual(Lw.HeatWaitSeconds(),4.5f,.001f),TEXT("thermal wait reports the time to the resume heat while latched"));
        Lw.CoolWeapon(4.5f+.001f);Check(Lw.HasShotHeatRoom() && !Lw.bThermalLocked && !Lw.bHeatLatched,TEXT("the latch releases at rules.overheatResume of capacity"));
        Lw.LocalHeat=0;Lw.Fit.Def.LocalHeatCapacity=25;Check(Lw.LatchBites()==false && FMath::IsNearlyEqual(Lw.LatchHeat(),5),TEXT("a gun that holds one pulse unlocks when its next shot fits, latch or not"));

        auto* R=War()->Commander(0);if(R->Weapons.IsEmpty()){Check(false,TEXT("fitted weapon available for integrated thermal test"));return;}
        auto& Gun=R->Weapons[0];Gun.Fit.Def.Heat=20;Gun.Fit.Def.LocalHeatCapacity=100;Gun.Fit.Def.LocalCoolingRate=10;Gun.Fit.Def.ShotRecovery=0;Gun.Fit.Def.Salvo=1;Gun.Fit.Mult=1;
        Gun.LocalHeat=100;Gun.bThermalLocked=true;Gun.Cd=Gun.RecoveryLeft=0;R->Stats.HeatCap=100;R->Stats.Cooling=0;R->Heat=0;R->bSafe=false;R->bOverheated=false;
        R->Input.bHasAim=true;R->Input.Aim=R->TorsoPos()+FVector(100000,0,1000);R->Input.bFireL=Gun.Group=='L';R->Input.bFireR=Gun.Group=='R';
        auto* C=URobotCombatSubsystem::Get(World.Get());C->bFighting=true;const int32 Before=R->Tally.Shots;
        R->Tick(1.9f);Check(R->Tally.Shots==Before,TEXT("held trigger does not fire without heat headroom"));
        R->Tick(.101f);Check(R->Tally.Shots>Before && Gun.LocalHeat>99,TEXT("actual weapon fires as soon as one warm shot fits"));
        Gun.Cd=Gun.RecoveryLeft=0;Gun.LocalHeat=0;Gun.CoolWeapon(.001f);R->Heat=85;R->bOverheated=true;const int32 CoreBefore=R->Tally.Shots;
        R->Tick(.001f);Check(R->Tally.Shots==CoreBefore,TEXT("core heat budget also prevents an overshooting pulse"));
        R->Heat=80;R->Tick(.001f);const float Resume=R->HeatResume;
        if(Resume>0.f)
        {
            Check(R->Tally.Shots==CoreBefore && R->bOverheated,TEXT("an overheated core stays latched while a pulse would already fit"));
            R->Heat=Resume*100.f;R->Tick(.001f);Check(R->Tally.Shots>CoreBefore && !R->bOverheated && FMath::IsNearlyEqual(R->Heat,Resume*100.f+20.f,.01f),TEXT("the core unlatches at rules.overheatResume and fires again"));
        }
        else Check(R->Tally.Shots>CoreBefore && FMath::IsNearlyEqual(R->Heat,100,.01f),TEXT("warm core allows exactly a fitting pulse despite the previous lock flag"));
        R->Input=FRobotInput();R->Heat=0;Gun.LocalHeat=85;Gun.Cd=100;Gun.RecoveryLeft=0;Gun.SalvoLeft=2;Gun.SalvoT=0;
        R->Tick(.01f);Check(Gun.SalvoLeft==2,TEXT("heat-limited burst pauses instead of discarding its remaining rounds"));
        R->Tick(.51f);Check(Gun.SalvoLeft==1,TEXT("paused burst resumes once one round fits"));
        Gun.SalvoLeft=0;Gun.Cd=Gun.RecoveryLeft=0;Gun.LocalHeat=90;Gun.bHeatLatched=false;R->Heat=0;
        Check(FMath::IsNearlyEqual(RobotWeaponReticles::Readiness(*R,&Gun).Fraction,.5f,.01f),TEXT("reticle shows half of the headroom needed for the next pulse"));
        if(Gun.HeatResume>0.f)
        {
            Gun.bHeatLatched=true;Gun.LocalHeat=100.f-(100.f-Gun.LatchHeat())*.5f;
            Check(FMath::IsNearlyEqual(RobotWeaponReticles::Readiness(*R,&Gun).Fraction,.5f,.01f),TEXT("a latched gun's reticle fills toward its resume heat"));
            Gun.bHeatLatched=false;Gun.LocalHeat=90;
        }
        C->bFighting=false;R->Input=FRobotInput();
    }
    void Transactions()
    {
        const auto& D=URobotDuelDataSubsystem::D(World.Get());auto& P=War()->Economy(0);P.Lo.Weapons.Reset();P.Credits=100000;P.Wl.Reset();P.Wl.Add(TEXT("mg"),2);
        Basic=D.Fusions.IndexOfByPredicate([](const FFusionRecipe& F){return F.Result==TEXT("stormMg");});Top=D.Fusions.IndexOfByPredicate([](const FFusionRecipe& F){return F.Result==TEXT("phoenix");});
        Check(Basic>=0 && Top>=0,TEXT("data exposes base and tier-III assembly recipes"));if(Basic<0 || Top<0)return;
        bool All=true;for(int32 I=0;I<D.Fusions.Num();++I){const auto N=RobotFusionAssembly::Plan(D,I,FString(),P.Wl);All&=N && N->Cost()>0 && N->Fees>0;}
        Check(All,TEXT("every recipe has a finite complete assembly bill"));
        const auto Fresh=RobotFusionAssembly::Plan(D,Basic,FString(),P.Wl),Reuse=RobotFusionAssembly::Plan(D,Basic,TEXT("mg"),P.Wl);
        Check(Fresh && Fresh->Parts==2*D.War.Prices.Weapons.FindRef(TEXT("mg")) && Fresh->Fees==URobotDuelDataSubsystem::FusionCost(D,D.Fusions[Basic]),TEXT("identical ingredients are charged twice plus exactly one recipe fee"));
        Check(Reuse && Reuse->Parts==D.War.Prices.Weapons.FindRef(TEXT("mg")) && Reuse->Reused,TEXT("one fitted gun satisfies only one copy of a duplicated ingredient"));
        const auto First=War()->Buy(0,FWarItem::Assemble(TEXT("armL"),Basic));Freeze();
        Check(First.bOk && P.Lo.Weapons.FindRef(TEXT("armL"))==TEXT("stormMg") && P.Lo.Weapons.FindRef(TEXT("armR")).IsEmpty(),TEXT("one-hand assembly creates a fusion without occupying the other hand"));
        const float Before=P.Credits;const auto Second=War()->Buy(0,FWarItem::Assemble(TEXT("armR"),Basic));Freeze();
        Check(Second.bOk && P.Lo.Weapons.FindRef(TEXT("armL"))==TEXT("stormMg") && P.Lo.Weapons.FindRef(TEXT("armR"))==TEXT("stormMg") && P.Credits==Before-Second.Cost,TEXT("second fusion is built atomically while the first hand remains fitted"));
        Check(Second.Level==URobotDuelDataSubsystem::FusedLevel(D,2,2),TEXT("assembly inherits MK under the existing fusion rules"));
        const auto Keep=P.Lo.Weapons;P.Lo.Weapons.Add(TEXT("armL"),TEXT("basicMg"));
        const auto Starter=War()->Quote(0,FWarItem::Assemble(TEXT("armL"),Basic));
        Check(Starter.bOk && Starter.Lo.Weapons.FindRef(TEXT("armR"))==TEXT("stormMg") && Starter.Cost<=Fresh->Cost(),TEXT("starter gun can be traded in for assembly while the other fusion stays protected"));P.Lo.Weapons=Keep;
        P.Lo.Weapons.Remove(TEXT("armR"));const auto BeforeWeapons=P.Lo.Weapons;const float Funds=P.Credits;P.Credits=0;
        const auto Denied=War()->Buy(0,FWarItem::Assemble(TEXT("armR"),Top));Check(!Denied.bOk && Denied.bShort && P.Credits==0 && P.Lo.Weapons.OrderIndependentCompareEqual(BeforeWeapons),TEXT("unaffordable assembly cannot debit credits or alter either hand"));P.Credits=Funds;
        Check(!War()->Quote(0,FWarItem::Assemble(TEXT("shoulderR"),Basic)).bOk && !War()->Quote(0,FWarItem::Assemble(TEXT("armL"),999999)).bOk,TEXT("invalid recipes and shoulder assembly are rejected"));
        P.Lo.Weapons.Remove(TEXT("armR"));const auto High=War()->Buy(0,FWarItem::Assemble(TEXT("armR"),Top));Freeze();
        Check(High.bOk && P.Lo.Weapons.FindRef(TEXT("armL"))==TEXT("stormMg") && P.Lo.Weapons.FindRef(TEXT("armR"))==TEXT("phoenix"),TEXT("tier-III nested assembly preserves the fusion in the other hand"));
        auto* Ally=G()->Robots[2].Get();Ally->RobotName=TEXT("Blue 2");Ally->NetSpawn.Pilot=TEXT("Orion teammate");
        Check(RobotHudInput::PlayerName(*Ally)==TEXT("Orion teammate"),TEXT("overhead label uses the replicated pilot name instead of an AI slot label"));
        Check(FString(RobotHudInput::Label('L'))==TEXT("LMB") && FString(RobotHudInput::Label('R'))==TEXT("RMB") && FString(RobotHudInput::Label('S'))==TEXT("SPACE"),TEXT("both arms and shoulder expose the correct fire binding"));
    }
    bool Tick()
    {
        if(!World.IsValid())return false;const double Now=FPlatformTime::Seconds();if(Now<At)return true;At=Now+.45;
        if(Capture && Phase>=1 && Phase<=4 && CapturedPhase!=Phase)
        {const TCHAR* Names[]={TEXT("01-fusion-tree"),TEXT("02-hand-target"),TEXT("03-names-and-bindings"),TEXT("04-buy-and-fuse")};Shot(Names[Phase-1]);CapturedPhase=Phase;At=Now+.25;return true;}
        if(Phase==0)
        {
            G()->EnterMenu();G()->SetMapChoice(1);G()->SetMode(ERobotMatchMode::Team3v3);FRobotLoadout Lo;Lo.Chassis=TEXT("aegis");G()->bUseCustomLoadouts=true;G()->PlayerLoadout=G()->EnemyLoadout=Lo;G()->StartMatch();G()->FinishPerks();G()->State=ERobotMatchState::Fight;G()->Countdown=0;Freeze();
            Thermal();Transactions();War()->Economy(0).Lo.Weapons.Remove(TEXT("armR"));War()->Buy(0,FWarItem::Gun(TEXT("shoulderR"),TEXT("rockets")));Freeze();War()->bShopOpen=true;War()->bHangar=false;War()->Commander(0)->bSafe=true;H()->ShopAction(TEXT("shop_tab"),4);H()->ShopAction(TEXT("shop_recipe_open"),Top);H()->ShopAction(TEXT("shop_slot"),1);Phase=1;At=Now+(Capture?4.:.5);return true;
        }
        if(Phase==1)
        {
            bool Bounds=true;int32 Nodes=0;int32 W=0,Hh=0;PC()->GetViewportSize(W,Hh);for(const auto& B:H()->ReviewButtons()){Nodes+=B.Action==TEXT("shop_select");Bounds&=B.Box.Min.X>=0 && B.Box.Min.Y>=0 && B.Box.Max.X<=W && B.Box.Max.Y<=Hh;}
            Check(Nodes>0 && Nodes<=15 && Bounds,TEXT("three-column fusion tree has bounded clickable nodes inside the viewport"));H()->ShopAction(TEXT("shop_slot"),0);Phase=2;return true;
        }
        if(Phase==2)
        {
            Check(!War()->ShopItems.IsEmpty() && War()->ShopItems.Last().Slot==TEXT("armL"),TEXT("choosing the other hand keeps Fusion open and retargets the assembly quote"));War()->bShopOpen=false;
            War()->Buy(0,FWarItem::Assemble(TEXT("armR"),Top));Freeze();auto* R=War()->Commander(0);R->Place(FVector2D(-1200,0),0);G()->Robots[2]->Place(FVector2D(1000,-600),PI);G()->Robots[4]->Place(FVector2D(1000,600),PI);G()->Robots[4]->NetSpawn.Pilot=TEXT("Lyra teammate");
            G()->SetWatchCam(ERobotWatchCam::Free);auto* Camera=G()->FreeInspectionCamera();const FVector Eye=R->TorsoPos()+FVector(-1500,-800,750),Aim=G()->Robots[2]->TorsoPos();Camera->SetActorLocationAndRotation(Eye,(Aim-Eye).Rotation());Camera->GetCameraComponent()->SetFieldOfView(65);PC()->SetViewTarget(Camera);
            Phase=3;At=Now+1.;return true;
        }
        if(Phase==3)
        {
            const auto& D=URobotDuelDataSubsystem::D(World.Get());
            const int32 Partner=D.Fusions.IndexOfByPredicate([](const FFusionRecipe& F){return F.A==TEXT("stormMg") && F.B==TEXT("minigun");});
            War()->bShopOpen=true;War()->Commander(0)->bSafe=true;H()->ShopAction(TEXT("shop_tab"),4);H()->ShopAction(TEXT("shop_recipe_open"),Partner);H()->ShopAction(TEXT("shop_slot"),0);H()->ShopAction(TEXT("shop_ingredient_open"),Partner*2+1);Phase=4;return true;
        }
        if(Phase==4)
        {
            const auto& Items=War()->ShopItems;const bool Offer=!Items.IsEmpty() && Items.Last().T==EWarItem::Fuse && Items.Last().Slot==TEXT("armL");
            Check(Offer,TEXT("ingredient link retains the selected hand and offers Buy + fuse in the catalogue"));
            if(Offer){const float Before=War()->Economy(0).Credits;const auto Q=War()->Buy(0,Items.Last());Check(Q.bOk && War()->Economy(0).Credits==Before-Q.Cost && War()->Economy(0).Lo.Weapons.FindRef(TEXT("armR"))==TEXT("phoenix"),TEXT("Buy + fuse charges partner plus recipe once and preserves the other fusion"));Freeze();}Phase=5;return true;
        }
        UE_LOG(LogTemp,Display,TEXT("ARMORY_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);if(Quit)FPlatformMisc::RequestExit(false);return false;
    }
};
void Run(const TArray<FString>& Args,UWorld* W)
{auto T=MakeShared<FArmoryReview>();T->World=W;T->Capture=Args.Contains(TEXT("capture"));T->Quit=Args.Contains(TEXT("quit"));T->At=FPlatformTime::Seconds()+.5;IFileManager::Get().MakeDirectory(*(FPaths::ProjectSavedDir()/TEXT("ArmoryReview")),true);FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float){return T->Tick();}));}
FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.ArmoryReview"),TEXT("Fusion assembly, heat budgets, teammate names and fire binding UI. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
