// Isolated real transport check. Three fresh processes share -RDVillageCourtShared=<fresh directory>.
// rd.VillageCourtNetReview host|client|late quit, host -port=7817;
// clients optionally -RDVillageCourtAddress=127.0.0.1:7817. No ordinary match is modified unless invoked.
#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotOnline.h"
#include "RobotNet.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "RobotWar.h"
#include "RobotCombat.h"
#include "RobotArena.h"
#include "RobotVillageBattle.h"
#include "Components/PrimitiveComponent.h"
#include "Containers/Ticker.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#if !UE_BUILD_SHIPPING
namespace
{
namespace Court = RobotAlesino::Battle;
struct FVillageCourtNetReview : TSharedFromThis<FVillageCourtNetReview>
{
    TWeakObjectPtr<UGameInstance> GI;
    FString Role, Shared;
    double Began = 0., At = 0., SampleAt = 0., PresentationReadyAt = -1.;
    int32 Phase = 0, Passed = 0, Failed = 0, Index = INDEX_NONE, InitialShots = 0, LastShots = 0, InteriorShots = 0, LastUiGuard = INDEX_NONE;
    float ExpectedCredits = 0.f, OtherCredits[ARobotWar::MaxEconomies] = {};
    uint32 InitialSequence = 0, LastSequence = 0;
    bool Quit = false, Finished = false, Exited = false, Returned = false, OutsideFired = false;
    UWorld* W() const { return GI.IsValid() ? GI->GetWorld() : nullptr; }
    bool Host() const { return Role == TEXT("host"); }
    bool Late() const { return Role == TEXT("late"); }
    ARobotDuelGameMode* G() const { return ARobotDuelGameMode::View(W()); }
    ARobotWar* War() const { return G() ? G()->War.Get() : nullptr; }
    ARobotPlayerController* PC() const { return W() ? Cast<ARobotPlayerController>(W()->GetFirstPlayerController()) : nullptr; }
    ARobotPawn* Owner() const { auto* S = ARobotNetGameState::Get(W()); return S && S->Combatants.IsValidIndex(Index) ? S->Combatants[Index].Get() : nullptr; }
    FString File(const TCHAR* Name) const { return Shared / Name; }
    bool Has(const TCHAR* Name) const { return IFileManager::Get().FileExists(*File(Name)); }
    void Write(const TCHAR* Name, const FString& Value = TEXT("ready")) { FFileHelper::SaveStringToFile(Value, *File(Name)); }
    void Check(bool Good, const FString& Label) { Good ? ++Passed : ++Failed; UE_LOG(LogTemp, Display, TEXT("VILLAGE_COURT_NET %s %s: %s"), *Role, Good ? TEXT("PASS") : TEXT("FAIL"), *Label); }
    bool End() { Finished = true; Write(*(Role + TEXT("-done")), FString::Printf(TEXT("passed=%d failed=%d"), Passed, Failed)); UE_LOG(LogTemp, Display, TEXT("VILLAGE_COURT_NET_COMPLETE role=%s passed=%d failed=%d shared=%s"), *Role, Passed, Failed, *Shared); if (Quit) FPlatformMisc::RequestExit(false); return false; }
    FVector2D Map(const ARobotPawn* R) const { const FVector P = R->GetActorLocation(); return FVector2D(P.Y, P.X) * .01; }
    uint32 Sequence(const ARobotPawn* R) const { uint32 N = 0; for (const auto& Gun : R->Weapons) N += Gun.ShotSequence; return N; }
    void Control(ARobotPawn* R, float Throttle, bool Fire) { R->Input = FRobotInput(); R->Input.Throttle = Throttle; R->Input.bFireL = Fire; R->Input.bHasAim = true; R->Input.Aim = R->TorsoPos() + R->GetActorForwardVector() * 10000.f; }
    void Put(ARobotPawn* R, const FVector2D& MapPos, float Yaw = 0.f) { R->Input = FRobotInput(); R->Vel = FVector::ZeroVector; R->Place(ARobotArena::ToUE(MapPos.X, MapPos.Y), Yaw); R->ForceNetUpdate(); }
    void Sample(double Now)
    {
        if (Now < SampleAt || !Owner() || !War()) return; SampleAt = Now + .1;
        const auto* R = Owner(); const auto P = Map(R);
        const FString Line = FString::Printf(TEXT("%.3f\t%d\t%d\t%.3f\t%.3f\t%d\t%d\t%d\t%u\t%d\t%.3f\n"), Now - Began, Phase, R->Team, P.X, P.Y, R->IsLocallyControlled(), R->IsShopSafe(), R->bSafe, Sequence(R), R->Tally.Shots, War()->Economy(Index).Credits);
        FFileHelper::SaveStringToFile(Line, *(Shared / (Role + TEXT("-samples.tsv"))), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
    }
    bool Rejection() const
    {
        const auto* C = URobotCombatSubsystem::Get(W());
        return C && C->LogLines.ContainsByPredicate([](const FCombatLogLine& L) { return L.Text.Contains(TEXT("Purchase requires a living robot inside a shop dome.")); });
    }
    void DeniedRequest() { URobotCombatSubsystem::Get(W())->LogLines.Reset(); PC()->ServerShop(uint8(EWarItem::Weapon), TEXT("armR"), TEXT("mg")); }
    bool WalletsUnchanged() const
    {
        bool Good = FMath::IsNearlyEqual(War()->Economy(Index).Credits, ExpectedCredits, .01f) && War()->Economy(Index).Lo.Weapons.FindRef(TEXT("armR")).IsEmpty();
        for (int32 I = 0; I < G()->Robots.Num(); ++I) if (I != Index) Good &= FMath::IsNearlyEqual(War()->Economy(I).Credits, OtherCredits[I], .01f);
        return Good;
    }
    void DamageCheck(ARobotPawn* R, bool Protected)
    {
        auto* Source = G()->Robots[1 - R->Team].Get(); const float Before = R->Torso().Hp;
        R->bSafe = !Protected; // deliberately stale cache: the actual gameplay query must decide.
        URobotCombatSubsystem::Get(W())->ApplyPartDamage(R, TEXT("torso"), 5.f, Source);
        Check(Protected ? FMath::IsNearlyEqual(Before, R->Torso().Hp, .001f) : R->Torso().Hp < Before,
            Protected ? TEXT("authoritative damage honors the fresh own-court geometry despite stale false cache") : TEXT("enemy court grants no damage shield despite stale true cache"));
        R->Torso().Hp = Before;
    }
    void Setup()
    {
        auto* M = W()->GetAuthGameMode<ARobotDuelGameMode>(); auto* S = ARobotNetGameState::Get(W());
        if (!M || !S) return;
        M->BuildSlots(); M->bBalanceTeams = false; M->ShownA = M->ShownB = M->PlayerPreset = M->EnemyPreset = 1;
        for (auto& Slot : S->Slots) Slot.Preset = 1;
        M->StartMatch(); M->FinishPerks(); M->State = ERobotMatchState::Fight; M->Countdown = 0.f;
        if (!War() || M->Robots.Num() != 6) { Check(false, TEXT("the native online Village match created all six roster slots")); End(); return; }
        for (FConstPlayerControllerIterator It = W()->GetPlayerControllerIterator(); It; ++It) if (auto* P = Cast<ARobotPlayerController>(It->Get())) { P->NetPerk = FRobotPerkPick(); P->SetActorTickEnabled(false); if (!P->IsLocalController() && Index == INDEX_NONE) Index = War()->EconomyIndex(Cast<ARobotPawn>(P->GetPawn())); }
        Check(Index >= 0 && Index < ARobotWar::MaxEconomies && M->Robots.Num() == 6 && War()->UsesTeamCourtyards(), TEXT("real remote possession uses a six-slot Village court match"));
        if (!M->Robots.IsValidIndex(Index)) { End(); return; }
        War()->SetActorTickEnabled(false); War()->T = 10.f; URobotCombatSubsystem::Get(W())->bFighting = true;
        for (int32 I = 0; I < M->Robots.Num(); ++I) if (auto* R = M->Robots[I].Get())
        {
            R->Enemy.Reset(); R->SuperId.Reset(); R->Input = FRobotInput();
            if (auto* C = R->GetController(); C && !C->IsPlayerController()) C->SetActorTickEnabled(false);
            OtherCredits[I] = War()->Economy(I).Credits;
            if (I != Index) { Put(R, FVector2D(300.f + I * 10.f, 300.f)); R->SetActorTickEnabled(false); }
        }
        auto* R = M->Robots[Index].Get(); War()->Economy(Index).Credits = 10000.f; Put(R, Court::BaseCourt(R->Team)); DamageCheck(R, true);
        const auto Quote = War()->Quote(Index, FWarItem::Gun(TEXT("armL"), TEXT("mg"))); ExpectedCredits = 10000.f - Quote.Cost;
        Check(Quote.bOk && R->IsNetRemoteHuman(), TEXT("remote owner's real weapon quote and ServerShop path are available"));
        Write(TEXT("owner-index"), FString::FromInt(Index)); Write(TEXT("expected-credits"), FString::Printf(TEXT("%.6f"), ExpectedCredits)); Write(TEXT("inside-ready")); Phase = 2;
    }
    void HostStep(double Now)
    {
        if (Phase == 1) { if (W()->GetNetMode() == NM_ListenServer && W()->GetNumPlayerControllers() >= 2) Setup(); return; }
        auto* R = Owner(); if (!R || !War()) return;
        if (Phase == 2 && Has(TEXT("client-bought")))
        {
            Check(R->Tally.Shots == 0 && Sequence(R) == 0, TEXT("holding trigger in the protected court emitted no authoritative rounds, including the rebuilt pawn"));
            Check(WalletsUnchanged() && War()->Economy(Index).Lo.Weapons.FindRef(TEXT("armL")) == TEXT("mg"), TEXT("real accepted RPC fitted the weapon and debited only its own wallet exactly once"));
            Check(R->IsShopSafe(), TEXT("purchase rebuild remains protected immediately"));
            Put(R, Court::BaseCourt(1 - R->Team)); DamageCheck(R, false); Write(TEXT("enemy-ready")); Phase = 3;
        }
        else if (Phase == 3 && Has(TEXT("client-enemy-denied")))
        {
            Check(!R->IsShopSafe() && WalletsUnchanged(), TEXT("server rejected an otherwise affordable enemy-court purchase without fitting or debit"));
            Put(R, Court::BaseCourt(R->Team) + FVector2D(29.f, 0.f)); Write(TEXT("outside-ready")); Phase = 4;
        }
        else if (Phase == 4 && Has(TEXT("client-outside-denied")))
        {
            Check(!R->IsShopSafe() && WalletsUnchanged(), TEXT("server rejected an outside-court RPC without changing any wallet"));
            Put(R, Court::BaseCourt(R->Team) + FVector2D(22.f, 0.f), PI * .5f); LastShots = R->Tally.Shots; InteriorShots = 0; Write(TEXT("drive-ready")); Phase = 5;
        }
        else if (Phase == 5)
        {
            const bool Safe = R->IsShopSafe(); const float X = Map(R).X;
            if (!Safe) Exited = true; if (Exited && Safe && X < 24.f) Returned = true;
            if (Safe && X < 24.f && R->Tally.Shots > LastShots) InteriorShots += R->Tally.Shots - LastShots;
            OutsideFired |= !Safe && R->Tally.Shots > LastShots; LastShots = R->Tally.Shots;
            if (Has(TEXT("client-drive-done")))
            {
                Check(Exited && Returned && OutsideFired && InteriorShots == 0, FString::Printf(TEXT("real remote inputs crossed out/back: exited=%d returned=%d outside_fire=%d interior_rounds=%d"), Exited, Returned, OutsideFired, InteriorShots));
                Put(R, Court::BaseCourt(R->Team)); At = Now + 1.; Phase = 6;
            }
        }
        else if (Phase == 6 && Now > At) { Write(TEXT("allow-late")); Phase = 7; }
        else if (Phase == 7 && Has(TEXT("late-done")) && Has(TEXT("client-done"))) { Check(WalletsUnchanged(), TEXT("late joining and the full boundary run preserved the authoritative purchase and all wallets")); End(); }
    }
    void LateStep()
    {
        auto* R = Owner(); auto* S = ARobotNetGameState::Get(W()); if (!R || !R->bNetBuilt || !War() || !S || S->MapChoice != 3 || !Has(TEXT("allow-late"))) return;
        if (!FMath::IsNearlyEqual(War()->Economy(Index).Credits, ExpectedCredits, .01f) || !R->IsShopSafe() || !R->bSafe) return;
        Check(W()->GetAuthGameMode() == nullptr && !R->IsLocallyControlled(), TEXT("late process observes the already-owned remote pawn through transport"));
        Check(War()->UsesTeamCourtyards() && S->Control.Zones.Num() == 3, TEXT("late presentation has Village courts and the actual three tactical objectives"));
        Check(War()->Economy(Index).Lo.Weapons.FindRef(TEXT("armL")) == TEXT("mg") && R->Loadout.Weapons.FindRef(TEXT("armL")) == TEXT("mg"), TEXT("late join receives the purchased economy/loadout and exact wallet"));
        int32 Boundaries = 0; if (auto* A = ARobotArena::Find(W())) { TArray<UPrimitiveComponent*> Cs; A->GetComponents(Cs); for (const auto* C : Cs) if (C->ComponentHasTag(TEXT("VillageServiceBoundary"))) ++Boundaries; }
        Check(Boundaries >= 8 && R->IsShopSafe() && R->bSafe, TEXT("late built court boundary geometry agrees with replicated remote protection")); End();
    }
    void ClientStep(double Now)
    {
        auto* R = Owner(); auto* P = PC(); auto* S = ARobotNetGameState::Get(W());
        if (!R || !R->bNetBuilt || !P || !War() || !S || S->MatchState != ERobotMatchState::Fight || S->MapChoice != 3) return;
        if (Late()) { LateStep(); return; }
        if (P->GetPawn() != R || !R->IsLocallyControlled() || War()->LocalEconomyIndex() != Index) return;
        P->SetActorTickEnabled(false);
        if (Phase == 1 && Has(TEXT("inside-ready")) && R->IsShopSafe() && War()->Economy(Index).Credits > 9999.f)
        {
            // Actor/slot references can resolve after the GameState's last
            // presentation tick. Wait for that normal tick to consume the same
            // owned roster/state before asking the real UI to open its catalog.
            const int32 Guard = (G()->State == ERobotMatchState::Fight ? 1 : 0) | (G()->Mode == ERobotMatchMode::Team3v3 ? 2 : 0) |
                (!War()->bWatch ? 4 : 0) | (!War()->bOver ? 8 : 0) | (!R->IsOut() ? 16 : 0) | (War()->Commander(Index) == R ? 32 : 0);
            if (Guard != LastUiGuard)
            {
                UE_LOG(LogTemp, Display, TEXT("VILLAGE_COURT_UI_GUARDS guard=%d g_state=%d gs_state=%d g_mode=%d gs_team_mode=%d watch=%d over=%d out=%d local_index=%d fixture_index=%d commander_matches=%d roster=%d pc_tick=%d fresh_safe=%d cached_safe=%d"),
                    Guard, int32(G()->State), int32(S->MatchState), int32(G()->Mode), S->bTeamMode, War()->bWatch, War()->bOver, R->IsOut(), War()->LocalEconomyIndex(), Index,
                    War()->Commander(Index) == R, G()->Robots.Num(), P->IsActorTickEnabled(), R->IsShopSafe(), R->bSafe);
                LastUiGuard = Guard;
            }
            if (Guard != 63) { PresentationReadyAt = -1.; return; }
            if (PresentationReadyAt < 0.) PresentationReadyAt = Now;
            if (Now - PresentationReadyAt < .15) return;
            Check(W()->GetAuthGameMode() == nullptr && War()->UsesTeamCourtyards() && R->bSafe, TEXT("real owner client receives fresh protected Village state"));
            War()->bShopOpen = false; War()->bHangar = true; const FString Why = War()->ToggleShop();
            UE_LOG(LogTemp, Display, TEXT("VILLAGE_COURT_UI_RESULT open=%d hangar=%d why=%s"), War()->bShopOpen, War()->bHangar, *Why);
            Check(War()->bShopOpen && !War()->bHangar, TEXT("living own-court client opens the normal catalog")); War()->CloseShop();
            InitialSequence = Sequence(R); InitialShots = R->Tally.Shots; At = Now + 1.2; Phase = 2;
        }
        if (Phase == 2)
        {
            Control(R, 0.f, true); if (Now < At) return;
            Check(Sequence(R) == InitialSequence && R->Tally.Shots == InitialShots, TEXT("protected owner prediction emitted no logical rounds while trigger was held")); Control(R, 0.f, false);
            const auto Q = War()->Quote(Index, FWarItem::Gun(TEXT("armL"), TEXT("mg"))); Check(Q.bOk && FMath::IsNearlyEqual(War()->Economy(Index).Credits - Q.Cost, ExpectedCredits, .01f), TEXT("client quote agrees with server's exact pending debit"));
            War()->Buy(Index, FWarItem::Gun(TEXT("armL"), TEXT("mg"))); Phase = 3;
        }
        else if (Phase == 3 && R->Loadout.Weapons.FindRef(TEXT("armL")) == TEXT("mg") && FMath::IsNearlyEqual(War()->Economy(Index).Credits, ExpectedCredits, .01f))
        { Check(R->IsShopSafe() && R->bSafe, TEXT("accepted real RPC rebuilt the possessed pawn and preserved owner protection")); Write(TEXT("client-bought")); Phase = 4; }
        else if (Phase == 4 && Has(TEXT("enemy-ready")) && !R->IsShopSafe() && FVector2D::Distance(Map(R), Court::BaseCourt(1 - R->Team)) < 2.f)
        { War()->bShopOpen = false; War()->ToggleShop(); Check(!War()->bShopOpen, TEXT("enemy court grants neither owner protection nor catalog access")); DeniedRequest(); Phase = 5; }
        else if (Phase == 5 && Rejection()) { Check(true, TEXT("enemy-court request received an actual server denial response")); Write(TEXT("client-enemy-denied")); Phase = 6; }
        else if (Phase == 6 && Has(TEXT("outside-ready")) && !R->IsShopSafe() && Map(R).X > 27.f && FMath::Abs(Map(R).Y - Court::BaseCourt(R->Team).Y) < 2.f)
        { DeniedRequest(); Phase = 7; }
        else if (Phase == 7 && Rejection()) { Check(true, TEXT("outside request received an actual server denial response")); Write(TEXT("client-outside-denied")); Phase = 8; }
        else if (Phase == 8 && Has(TEXT("drive-ready")) && R->IsShopSafe() && Map(R).X < 23.f)
        { LastSequence = Sequence(R); InteriorShots = 0; At = Now; Phase = 9; }
        else if (Phase == 9 || Phase == 10)
        {
            const bool Safe = R->IsShopSafe(); const float X = Map(R).X; const uint32 Seq = Sequence(R);
            if (Safe && X < 24.f && Seq > LastSequence) InteriorShots += int32(Seq - LastSequence);
            OutsideFired |= !Safe && Seq > LastSequence; LastSequence = Seq;
            if (Phase == 9) { Control(R, 1.f, true); if (X > 29.f) { Exited = true; Phase = 10; } }
            else { Control(R, -1.f, X < 26.f); if (Safe && X < 22.f) { Returned = true; At = Now + 1.; Control(R, 0.f, true); Phase = 11; } }
        }
        else if (Phase == 11)
        {
            Control(R, 0.f, true); const uint32 Seq = Sequence(R); if (Seq > LastSequence) InteriorShots += int32(Seq - LastSequence); LastSequence = Seq;
            if (Now > At) { Check(Exited && Returned && OutsideFired && InteriorShots == 0 && R->bSafe, FString::Printf(TEXT("owner prediction crossed out/back using real input: exit=%d return=%d outside_fire=%d interior_rounds=%d"), Exited, Returned, OutsideFired, InteriorShots)); Control(R, 0.f, false); Write(TEXT("client-drive-done")); Phase = 12; }
        }
        else if (Phase == 12 && Has(TEXT("allow-late"))) { Control(R, 0.f, false); Phase = 13; }
        else if (Phase == 13 && Has(TEXT("late-done"))) End(); // keep original ownership connected until the late observer has checked it.
    }
    bool Tick(float)
    {
        if (Finished) return false;
        if (FPlatformTime::Seconds() - Began > 180.) { Check(false, TEXT("three-process court review completes within180 wall seconds")); return End(); }
        if (!W()) return true;
        const double Now = FPlatformTime::Seconds();
        if (Phase == 0)
        {
            if (Late() && !Has(TEXT("allow-late"))) return true;
            if (Host()) { auto* M = W()->GetAuthGameMode<ARobotDuelGameMode>(); if (!M) return true; IConsoleManager::Get().FindConsoleVariable(TEXT("rd.VillageTactics"))->Set(1, ECVF_SetByConsole); M->EnterMenu(); M->SetMapChoice(3); M->SetMode(ERobotMatchMode::Team3v3); M->BattleRule = ERobotBattleRule::SectorControl; URobotOnlineSubsystem::Get(W())->Host(M, false); }
            else { FString Address = TEXT("127.0.0.1:7817"); FParse::Value(FCommandLine::Get(), TEXT("RDVillageCourtAddress="), Address); URobotOnlineSubsystem::Get(W())->JoinIP(W()->GetFirstPlayerController(), Address); }
            Phase = 1; return true;
        }
        if (!Host() && Index == INDEX_NONE && Has(TEXT("inside-ready")))
        {
            FString OwnerValue, CreditsValue;
            if (FFileHelper::LoadFileToString(OwnerValue, *File(TEXT("owner-index"))) && OwnerValue.IsNumeric() &&
                FFileHelper::LoadFileToString(CreditsValue, *File(TEXT("expected-credits"))) && FCString::Atof(*CreditsValue) > 0.f)
            { ExpectedCredits = FCString::Atof(*CreditsValue); Index = FCString::Atoi(*OwnerValue); }
        }
        if (Host()) HostStep(Now); else ClientStep(Now); Sample(Now); return !Finished;
    }
    void Start(UWorld* World, const TArray<FString>& Args)
    {
        GI = World->GetGameInstance(); Role = Args.IsEmpty() ? TEXT("client") : Args[0]; Quit = Args.Contains(TEXT("quit")); Began = FPlatformTime::Seconds();
        Shared = FPaths::ProjectSavedDir() / TEXT("VillageCourtNetReview"); FParse::Value(FCommandLine::Get(), TEXT("RDVillageCourtShared="), Shared); IFileManager::Get().MakeDirectory(*Shared, true);
        if (Host() && Has(TEXT("host-started"))) { Check(false, TEXT("shared directory is fresh for this host")); End(); return; }
        if (Host()) Write(TEXT("host-started"));
        FFileHelper::SaveStringToFile(TEXT("wall_seconds\tphase\tteam\tmap_x\tmap_z\tmine\tfresh_safe\tcache_safe\tsequence\tshots\tcredits\n"), *(Shared / (Role + TEXT("-samples.tsv"))));
        FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self = AsShared()](float Dt) { return Self->Tick(Dt); }));
    }
};
void RunVillageCourtNet(const TArray<FString>& Args, UWorld* W) { if (W) MakeShared<FVillageCourtNetReview>()->Start(W, Args); }
FAutoConsoleCommandWithWorldAndArgs VillageCourtNet(TEXT("rd.VillageCourtNetReview"), TEXT("Real Village owner safety/catalog/accepted+denied shop RPCs, boundary prediction and late state. host|client|late [quit], fresh -RDVillageCourtShared, host -port7817."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunVillageCourtNet));
}
#endif
