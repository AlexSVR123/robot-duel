// A separate live 5v5 departure check. No instant rotations or hand-steered
// waypoints: all ten real WarAI shop, turn and drive their real pawn bodies.
#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotWar.h"
#include "RobotWarAI.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotVillageBattle.h"
#include "Components/BoxComponent.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if !UE_BUILD_SHIPPING
namespace
{
struct FVillageDepartureReview : TSharedFromThis<FVillageDepartureReview>
{
    struct FSlot
    {
        FVector2D Initial = FVector2D::ZeroVector, Previous = FVector2D::ZeroVector;
        float LastCredits = 0.f, MaxDisplacement = 0.f, Walked = 0.f, StillSeconds = 0.f;
        float FirstPurchase = -1.f, FirstExit = -1.f;
        bool Purchased = false, EverLeft = false;
        TWeakObjectPtr<ARobotPawn> LastPawn;
        int32 Rebuilds = 0;
    };
    TWeakObjectPtr<UWorld> World;
    FSlot Slots[10];
    FString Dir, Samples, PresetName;
    double Began = 0.; float LastSample = -1.f, StartedWarTime = 0.f;
    int32 Phase = 0, Passed = 0, Failed = 0, PreviousTactics = 1, Preset = INDEX_NONE;
    bool Quit = false, Finished = false;
    ARobotDuelGameMode* G() const { return World->GetAuthGameMode<ARobotDuelGameMode>(); }
    ARobotWar* War() const { return G() ? G()->War.Get() : nullptr; }
    void Check(bool Good, const FString& Text)
    {
        Good ? ++Passed : ++Failed;
        UE_LOG(LogTemp, Display, TEXT("VILLAGE_DEPARTURE_REVIEW %s: %s"), Good ? TEXT("PASS") : TEXT("FAIL"), *Text);
    }
    void Start()
    {
        auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("rd.VillageTactics"));
        Check(V && G(), TEXT("candidate Village and native game mode are available"));
        if (!V || !G()) { Finish(); return; }
        PreviousTactics = V->GetInt(); V->Set(1, ECVF_SetByConsole);
        const auto& Data = URobotDuelDataSubsystem::D(World.Get()); double Largest = -1.;
        for (int32 I = 0; I < Data.Presets.Num(); ++I)
        {
            const auto& Lo = Data.Presets[I].Loadout; const auto* Ch = Data.Chassis.Find(Lo.Chassis);
            if (!Ch || !Data.Legs.Contains(Lo.Legs)) continue;
            const double X = FMath::Max(Ch->Size.D * .5f + .35f, Lo.Legs == TEXT("tracks") ? 1.5f : 1.f), Y = Ch->Size.W * .5f + .55f;
            const double TurnRadiusSq = X * X + Y * Y;
            if (TurnRadiusSq > Largest) { Largest = TurnRadiusSq; Preset = I; }
        }
        Check(Data.Presets.IsValidIndex(Preset), TEXT("largest-footprint selectable preset is chosen from the actual native data"));
        if (!Data.Presets.IsValidIndex(Preset)) { Finish(); return; }
        PresetName = Data.Presets[Preset].Name;
        FMath::RandInit(5869); FMath::SRandInit(5869);
        G()->EnterMenu(); G()->SetMapChoice(3); G()->SetMode(ERobotMatchMode::Team5v5Watch);
        G()->BattleRule = ERobotBattleRule::SectorControl; G()->bUseCustomLoadouts = false;
        G()->PlayerPreset = G()->EnemyPreset = G()->ShownA = G()->ShownB = Preset; G()->BlueDifficulty = G()->Difficulty = TEXT("normal");
        G()->StartMatch(); G()->FinishPerks(); // retain the normal countdown/War/AI/pawn tick paths.
        Check(War() && G()->Robots.Num() == 10, TEXT("a live candidate 5v5 match created all ten native starting slots"));
        if (!War() || G()->Robots.Num() != 10) { Finish(); return; }
        bool LargestBodies = true, RealPilots = true, Protected = true;
        for (int32 I = 0; I < 10; ++I)
        {
            auto* R = G()->Robots[I].Get(); if (!R || !R->Body) { LargestBodies = RealPilots = Protected = false; continue; }
            auto& S = Slots[I]; S.Initial = S.Previous = FVector2D(R->GetActorLocation()); S.LastPawn = R;
            // Equal explicit test funds guarantee the real shopping/rebuild path
            // is exercised before departure. No shop call or purchase is faked.
            War()->Economy(I).Credits = 5000.f; S.LastCredits = 5000.f;
            const FVector Half = R->Body->GetScaledBoxExtent();
            LargestBodies &= FMath::Abs((Half.X * Half.X + Half.Y * Half.Y) * .0001 - Largest) < .02;
            RealPilots &= Cast<ARobotWarAI>(R->GetController()) != nullptr;
            Protected &= R->IsShopSafe();
            UE_LOG(LogTemp, Display, TEXT("VILLAGE_DEPARTURE_INPUT slot=%d team=%d preset=%d name=%s chassis=%s legs=%s half_x_m=%.3f half_y_m=%.3f half_z_m=%.3f map_x=%.3f map_z=%.3f test_credits=5000"),
                I, R->Team, Preset, *PresetName, *R->Loadout.Chassis, *R->Loadout.Legs, Half.X * .01f, Half.Y * .01f, Half.Z * .01f, S.Initial.Y * .01f, S.Initial.X * .01f);
        }
        Check(LargestBodies, TEXT("all ten live pawn bodies match the largest selected footprint"));
        Check(RealPilots && Protected, TEXT("all ten begin protected with their actual WarAI controllers"));
        Samples = TEXT("war_seconds\tslot\tteam\tmap_x\tmap_z\tdisplacement_m\twalked_m\tspeed_mps\tprotected\tpurchased\tever_left\tout\tstopped_seconds\trebuilds\n");
        Phase = 1;
    }
    void Observe()
    {
        if (!War() || G()->Robots.Num() != 10) { Check(false, TEXT("the ten stable economy slots remain available")); Finish(); return; }
        const float T = War()->T;
        const bool Sample = T >= LastSample + .25f; if (Sample) LastSample = T;
        int32 Left = 0, Bought = 0;
        for (int32 I = 0; I < 10; ++I)
        {
            auto* R = G()->Robots[I].Get(); if (!R) continue;
            auto& S = Slots[I]; const FVector2D Here(R->GetActorLocation());
            if (R != S.LastPawn.Get()) { ++S.Rebuilds; S.LastPawn = R; } // purchases/respawns replace the actor, not its roster slot.
            const float D = FVector2D::Distance(Here, S.Initial) * .01f;
            S.Walked += FVector2D::Distance(Here, S.Previous) * .01f; S.Previous = Here; S.MaxDisplacement = FMath::Max(S.MaxDisplacement, D);
            const auto& Economy = War()->Economy(I); const float Credits = Economy.Credits;
            const bool ShopNotice = Economy.Purchases.ContainsByPredicate([](const FWarPurchaseNotice& N) { return N.Text.StartsWith(TEXT("Bought: ")) || N.Text.StartsWith(TEXT("Upgrade: ")); });
            if (!R->IsOut() && R->IsShopSafe() && ShopNotice && Credits < S.LastCredits - .5f) { S.Purchased = true; if (S.FirstPurchase < 0.f) S.FirstPurchase = T; }
            S.LastCredits = Credits;
            if (S.Purchased && !R->IsOut() && !War()->ShopContains(Here, R->Team) && D >= 8.f && !S.EverLeft) { S.EverLeft = true; S.FirstExit = T; }
            // A later KO, repair visit or pawn swap cannot erase an observed exit.
            Left += S.EverLeft; Bought += S.Purchased;
            if (G()->State == ERobotMatchState::Fight && !R->IsOut() && R->Vel.Size2D() < .25f) S.StillSeconds += FMath::Max(0.f, World->GetDeltaSeconds());
            if (Sample) Samples += FString::Printf(TEXT("%.3f\t%d\t%d\t%.3f\t%.3f\t%.3f\t%.3f\t%.3f\t%d\t%d\t%d\t%d\t%.3f\t%d\n"),
                T, I, R->Team, Here.Y * .01f, Here.X * .01f, D, S.Walked, R->Vel.Size2D(), R->IsShopSafe(), S.Purchased, S.EverLeft, R->IsOut(), S.StillSeconds, S.Rebuilds);
        }
        if (Phase == 1 && G()->State == ERobotMatchState::Fight) { StartedWarTime = T; Phase = 2; }
        if (Phase == 2 && (T - StartedWarTime >= 60.f || (Left == 10 && Bought == 10))) Finish();
    }
    void Finish()
    {
        if (Finished) return; Finished = true; int32 Left = 0, Bought = 0;
        for (int32 I = 0; I < 10; ++I)
        {
            const auto& S = Slots[I]; Left += S.EverLeft; Bought += S.Purchased;
            Check(S.Purchased && S.EverLeft, FString::Printf(TEXT("slot%d completed real shopping and physically left its service court by at least 8m displacement"), I));
            UE_LOG(LogTemp, Display, TEXT("VILLAGE_DEPARTURE_SLOT slot=%d purchased=%d ever_left=%d purchase_seconds=%.3f exit_seconds=%.3f max_displacement_m=%.3f walked_m=%.3f stopped_seconds=%.3f rebuilds=%d"),
                I, S.Purchased, S.EverLeft, S.FirstPurchase, S.FirstExit, S.MaxDisplacement, S.Walked, S.StillSeconds, S.Rebuilds);
        }
        FFileHelper::SaveStringToFile(Samples, *(Dir / TEXT("slots.tsv")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("rd.VillageTactics"))) V->Set(PreviousTactics, ECVF_SetByConsole);
        UE_LOG(LogTemp, Display, TEXT("VILLAGE_DEPARTURE_REVIEW_COMPLETE passed=%d failed=%d bought=%d exited=%d preset=%d dir=%s"), Passed, Failed, Bought, Left, Preset, *Dir);
        if (Quit) FPlatformMisc::RequestExit(false);
    }
    bool Tick(float)
    {
        if (Finished) return false;
        if (!World.IsValid()) { Check(false, TEXT("departure world ended early")); Finish(); return false; }
        if (FPlatformTime::Seconds() - Began > 180.) { Check(false, TEXT("live departure check exceeded its bounded 180-second wall deadline")); Finish(); return false; }
        if (Phase == 0) Start(); else Observe();
        return !Finished;
    }
};
TSharedPtr<FVillageDepartureReview> ActiveVillageDepartureReview;
void RunVillageDepartureReview(const TArray<FString>& Args, UWorld* World)
{
    if (!World || (ActiveVillageDepartureReview.IsValid() && !ActiveVillageDepartureReview->Finished)) return;
    auto T = MakeShared<FVillageDepartureReview>(); T->World = World; T->Quit = Args.Contains(TEXT("quit")); T->Began = FPlatformTime::Seconds();
    T->Dir = FPaths::ProjectSavedDir() / TEXT("VillageDepartureReview"); IFileManager::Get().MakeDirectory(*T->Dir, true);
    ActiveVillageDepartureReview = T; FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(T, &FVillageDepartureReview::Tick));
}
FAutoConsoleCommandWithWorldAndArgs VillageDepartureReview(TEXT("rd.VillageDepartureReview"), TEXT("Live largest-footprint native-data preset, real shopping and all ten WarAI departures within 60 match seconds. [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunVillageDepartureReview));
}
#endif
