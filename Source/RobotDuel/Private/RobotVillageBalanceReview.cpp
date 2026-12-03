// Opt-in, same-build baseline/candidate Village measurements. No balance claim is
// inferred from mirrored coordinates: routes, body sweeps, bullets and AI arrivals
// use the live world. Run baseline before candidate, in separate fresh processes.
#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotArena.h"
#include "RobotWar.h"
#include "RobotAIController.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "RobotProjectile.h"
#include "RobotNav.h"
#include "RobotVillageScenery.h"
#include "RobotVillageBattle.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/BoxComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "ProceduralMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

#if !UE_BUILD_SHIPPING
namespace
{
namespace Battle = RobotAlesino::Battle;
FVector2D UE(const FVector2D& M) { return ARobotArena::ToUE(M.X, M.Y); }
FVector2D Map(const FVector2D& Cm) { return FVector2D(Cm.Y, Cm.X) / RD_M; }
FVector Ground(const FVector2D& Cm, float UpM) { return FVector(Cm.X, Cm.Y, FRobotGround::Z(Cm.X, Cm.Y) + UpM * RD_M); }
FVector At(const FVector2D& M, float UpM) { return Ground(UE(M), UpM); }
FVector2D XY(const FVector& P) { return FVector2D(P.X, P.Y); }
FString HitName(const UPrimitiveComponent* C)
{
    if (!C) return TEXT("none");
    const auto* S = Cast<UStaticMeshComponent>(C);
    return S && S->GetStaticMesh() ? S->GetStaticMesh()->GetName() : C->GetName();
}
float Health(const ARobotPawn* R)
{
    float Sum = R->PilotHp;
    for (const auto& P : R->Parts) Sum += P.Value.Hp;
    for (const auto& T : R->Tiles) Sum += T.Hp;
    return Sum;
}

struct FVillageBalanceReview : TSharedFromThis<FVillageBalanceReview>
{
    TWeakObjectPtr<UWorld> World;
    TWeakObjectPtr<ACameraActor> Camera;
    TWeakObjectPtr<ARobotAIController> Pilot;
    TWeakObjectPtr<ARobotPawn> Mover;
    TWeakObjectPtr<UStaticMeshComponent> WearWall;
    int32 WearBreakIndex = INDEX_NONE;
    TArray<FVector2D> Spawns, Goals;
    TArray<int32> SpawnTeams;
    TArray<FString> GoalNames;
    TMap<FString, double> Metrics;
    FString Variant, Dir, Details;
    bool Candidate = false, Capture = false, Quit = false, Finished = false;
    int32 PreviousTactics = 1, Phase = 0, Passed = 0, Failed = 0, Trial = 0, Photo = 0;
    double Began = 0., Ready = 0.;
    float TravelTime = 0.f, TravelDistance = 0.f, SampleAt = 0.f;
    FVector2D TravelLast = FVector2D::ZeroVector;
    float Arrival[2][3] = {};
    int32 CompletedTravels = 0;

    ARobotDuelGameMode* G() const { return World->GetAuthGameMode<ARobotDuelGameMode>(); }
    ARobotWar* War() const { return G() ? G()->War.Get() : nullptr; }
    ARobotArena* Arena() const { return ARobotArena::Find(World.Get()); }
    void Check(bool Good, const FString& Text)
    {
        Good ? ++Passed : ++Failed;
        UE_LOG(LogTemp, Display, TEXT("VILLAGE_BALANCE_REVIEW %s variant=%s: %s"), Good ? TEXT("PASS") : TEXT("FAIL"), *Variant, *Text);
    }
    void Metric(const FString& Key, double Value)
    {
        Metrics.Add(Key, Value);
        UE_LOG(LogTemp, Display, TEXT("VILLAGE_BALANCE_METRIC variant=%s %s=%.6f"), *Variant, *Key, Value);
    }
    void Detail(const FString& Text) { Details += Text + TEXT("\n"); }
    FCollisionQueryParams Query(bool Complex = false) const
    {
        FCollisionQueryParams Q(SCENE_QUERY_STAT(VillageBalanceReview), Complex);
        for (ARobotPawn* R : G()->Robots) if (R) Q.AddIgnoredActor(R);
        return Q;
    }
    bool Ray(const FVector& A, const FVector& B, FHitResult* Out = nullptr, bool Complex = true) const
    {
        FHitResult Hit;
        const bool Blocked = World->LineTraceSingleByChannel(Hit, A, B, ECC_Visibility, Query(Complex));
        if (Out) *Out = Hit;
        return Blocked;
    }
    bool BodyClear(const FVector2D& Cm, const FVector& Half, float Yaw, float Extra = 0.f) const
    {
        auto Q = Query(); FRobotGround::IgnoreTerrain(Q);
        FCollisionResponseParams Response;
        Response.CollisionResponse.SetResponse(ECC_PhysicsBody, ECR_Ignore);
        Response.CollisionResponse.SetResponse(ECC_WorldDynamic, ECR_Ignore);
        return !World->OverlapBlockingTestByChannel(Ground(Cm, (Half.Z + 2.f) / RD_M), FQuat(FRotator(0.f, Yaw, 0.f)), ECC_Pawn,
            FCollisionShape::MakeBox(Half + FVector(Extra, Extra, 0.f)), Q, Response);
    }
    bool NativeGround(const FVector2D& Cm, float& OutZ) const
    {
        const auto* S = ARobotVillageScenery::Get();
        if (!S || S->GetWorld() != World.Get()) return false;
        const FVector Top(Cm.X, Cm.Y, FRobotGround::Z(Cm.X, Cm.Y) + 2000.f), Bottom = Top - FVector(0, 0, 4000.f);
        for (UProceduralMeshComponent* C : S->Chunks)
        {
            FHitResult Hit;
            if (C && C->LineTraceComponent(Hit, Top, Bottom, Query(true))) { OutZ = Hit.ImpactPoint.Z; return true; }
        }
        return false;
    }
    void Start()
    {
        const auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("rd.VillageTactics"));
        Check(V != nullptr, TEXT("the same-build legacy/candidate switch exists"));
        if (!V || !G()) { Finish(); return; }
        PreviousTactics = V->GetInt();
        IConsoleManager::Get().FindConsoleVariable(TEXT("rd.VillageTactics"))->Set(Candidate ? 1 : 0, ECVF_SetByConsole);
        FMath::RandInit(4807); FMath::SRandInit(4807);
        G()->EnterMenu(); G()->SetMapChoice(3); G()->SetMode(ERobotMatchMode::Team5v5Watch); G()->BattleRule = ERobotBattleRule::SectorControl;
        G()->ShownA = G()->ShownB = G()->PlayerPreset = G()->EnemyPreset = 1; G()->bUseCustomLoadouts = false;
        G()->StartMatch(); G()->FinishPerks(); G()->Countdown = 0.f; G()->State = ERobotMatchState::Fight; G()->SetActorTickEnabled(false);
        Check(War() && Arena() && G()->Robots.Num() == 10, TEXT("native Village 5v5 creates all ten actual spawn slots"));
        if (!War() || !Arena() || G()->Robots.Num() != 10) { Finish(); return; }
        War()->SetActorTickEnabled(false); War()->T = 10.f;
        URobotCombatSubsystem::Get(World.Get())->bFighting = true;
        for (ARobotPawn* R : G()->Robots)
        {
            if (!R || !R->Body) continue;
            Spawns.Add(XY(R->GetActorLocation())); SpawnTeams.Add(R->Team);
            R->SetActorTickEnabled(false); R->SetActorHiddenInGame(true); R->SuperId.Reset();
            if (auto* C = R->GetController()) C->SetActorTickEnabled(false);
            if (auto* M = URobotModuleComponent::Of(R)) M->SetComponentTickEnabled(false);
        }
        for (int32 I : War()->PointZones)
        {
            const auto& Z = War()->ZoneList()[I]; Goals.Add(ARobotArena::ToUE(Z.CX, Z.CZ)); GoalNames.Add(Z.Name);
        }
        Check(Spawns.Num() == 10 && Goals.Num() >= 3, TEXT("all team lanes and actual objective centres were recorded"));
        if (Spawns.Num() != 10 || Goals.Num() < 3) { Finish(); return; }
        Check(Battle::Enabled() == Candidate && Goals.Num() == (Candidate ? 3 : 5), TEXT("the live match uses the selected candidate or original 5v5 objective layout"));
        Metric(TEXT("review_schema"), 1);
        Metric(TEXT("tactics_enabled"), Battle::Enabled() ? 1 : 0);
        Metric(TEXT("objective_count"), Goals.Num());
        for (int32 P = 0; P < Goals.Num(); ++P)
        {
            const auto M = Map(Goals[P]);
            Metric(FString::Printf(TEXT("point%d.map_x"), P), M.X); Metric(FString::Printf(TEXT("point%d.map_z"), P), M.Y);
        }
        for (int32 I = 0; I < War()->Shops.Num(); ++I)
        {
            const auto M = Map(War()->Shops[I]);
            Metric(FString::Printf(TEXT("shop%d.map_x"), I), M.X); Metric(FString::Printf(TEXT("shop%d.map_z"), I), M.Y);
        }
        Camera = World->SpawnActor<ACameraActor>();
        Check(Camera.IsValid(), TEXT("fixed review camera exists"));
        if (!Camera.IsValid()) { Finish(); return; }
        if (auto* PC = World->GetFirstPlayerController()) { PC->SetActorTickEnabled(false); PC->SetViewTarget(Camera.Get()); if (PC->GetHUD()) PC->GetHUD()->bShowHUD = false; }
        Ready = FPlatformTime::Seconds() + 2.; Phase = 1;
    }
    void GroundAndSpawns()
    {
        auto* S = ARobotVillageScenery::Get();
        Check(S && S->bAutumn && FRobotGround::HasTerrain(), TEXT("active autumn terrain, not the legacy summer height formula, is under test"));
        Metric(TEXT("autumn_terrain"), S && S->bAutumn ? 1 : 0);
        bool Feet = true, Empty = true, Terrain = true;
        float MaxError = 0.f;
        for (int32 I = 0; I < Spawns.Num(); ++I)
        {
            auto* R = G()->Robots[I].Get(); if (!R || !R->Body) { Feet = Empty = false; continue; }
            const float Z = FRobotGround::Z(R->GetActorLocation()); float NativeZ = 0.f;
            Feet &= FMath::Abs(R->GetActorLocation().Z - Z - R->HalfHeightM * RD_M - 2.f) < 3.f;
            Empty &= BodyClear(Spawns[I], R->Body->GetScaledBoxExtent(), R->GetActorRotation().Yaw);
            const bool Hit = NativeGround(Spawns[I], NativeZ); Terrain &= Hit;
            if (Hit) MaxError = FMath::Max(MaxError, FMath::Abs(Z - NativeZ));
            const FVector2D M = Map(Spawns[I]);
            Detail(FString::Printf(TEXT("spawn\t%d\t%d\t%.3f\t%.3f\t%.3f\t%.3f"), R->Team, I, M.X, M.Y, Z / RD_M, Hit ? NativeZ / RD_M : -999.f));
        }
        Check(Feet, TEXT("all ten live spawn heights follow terrain"));
        Check(Empty, TEXT("all five lanes on both teams admit their real standing body"));
        Check(Terrain && MaxError < 10.f, TEXT("physics terrain triangles and foot height agree at all ten spawns within 10cm"));
        Metric(TEXT("spawn_ground_max_error_cm"), MaxError);
    }
    void SightMatrices()
    {
        const float Heights[] = {.8f, 2.2f, 4.5f};
        const FVector Hull = G()->Robots[0]->Body->GetScaledBoxExtent();
        TArray<FVector2D> Field;
        for (float X = -90.f; X <= 90.f; X += 3.f) if (BodyClear(UE(FVector2D(X, 0)), Hull, 0.f)) Field.Add(FVector2D(X, 0));
        for (float X : {-64.f, -32.f, 0.f, 32.f, 64.f}) for (float Z : {-32.f, 32.f}) if (BodyClear(UE(FVector2D(X, Z)), Hull, 0.f)) Field.Add(FVector2D(X, Z));
        Metric(TEXT("usable_combat_field_vantages"), Field.Num());
        TArray<TArray<FVector2D>> Pocket;
        for (int32 P = 0; P < 3; ++P)
        {
            auto& Samples = Pocket.AddDefaulted_GetRef();
            for (int32 I = 0; I < 9; ++I)
            {
                const auto Q = I == 0 ? Goals[P] : Goals[P] + FVector2D(FMath::Cos(I * PI / 4), FMath::Sin(I * PI / 4)) * 500.f;
                if (BodyClear(Q, Hull, 0.f)) Samples.Add(Q);
            }
        }
        for (float H : Heights)
        {
            for (int32 Team = 0; Team < 2; ++Team)
            {
                int32 Clear = 0, Rays = 0;
                for (int32 I = 0; I < Spawns.Num(); ++I) if (SpawnTeams[I] == Team)
                {
                    auto Probe = [&](float X, float Z)
                    {
                        FHitResult Hit; const bool Blocked = Ray(At(FVector2D(X, Z), H), Ground(Spawns[I], H), &Hit);
                        ++Rays; Clear += !Blocked;
                        Detail(FString::Printf(TEXT("spawn_ray\t%d\t%d\t%.1f\t%.1f\t%.1f\t%d\t%s"), Team, I, X, Z, H, Blocked, *HitName(Hit.GetComponent())));
                    };
                    for (const auto& From : Field) Probe(From.X, From.Y);
                }
                Metric(FString::Printf(TEXT("spawn_visible.team%d.h%.1f"), Team, H), Rays ? double(Clear) / Rays : 1.);
                if (Candidate) Check(Rays > 0 && Clear == 0, FString::Printf(TEXT("team%d all five courtyard lanes block usable combat-field rays at %.1fm above actual ground"), Team, H));
            }
            for (int32 A = 0; A < FMath::Min(3, Goals.Num()); ++A) for (int32 B = A + 1; B < FMath::Min(3, Goals.Num()); ++B)
            {
                int32 Clear = 0, Rays = 0;
                for (const auto& U : Pocket[A]) for (const auto& V : Pocket[B])
                {
                    Clear += !Ray(Ground(U, H), Ground(V, H)); ++Rays;
                }
                Metric(FString::Printf(TEXT("crossfire.%d-%d.h%.1f"), A, B, H), Rays ? double(Clear) / Rays : 1.);
            }
            double Sum = 0.;
            for (int32 A = 0; A < 3; ++A) for (int32 B = A + 1; B < 3; ++B) Sum += Metrics.FindRef(FString::Printf(TEXT("crossfire.%d-%d.h%.1f"), A, B, H));
            Metric(FString::Printf(TEXT("crossfire_mean.h%.1f"), H), Sum / 3.);
            if (Candidate && FMath::IsNearlyEqual(H, 2.2f)) Check(Sum / 3. < .65, TEXT("objective pockets interrupt most native body-height crossfire rays"));
        }
    }
    void ObjectiveGround()
    {
        bool Valid = true; float WorstSlope = 0.f;
        for (int32 P = 0; P < FMath::Min(3, Goals.Num()); ++P)
        {
            float Z = 0.f; const bool GroundHit = NativeGround(Goals[P], Z);
            Valid &= GroundHit && FMath::Abs(Z - FRobotGround::Z(Goals[P].X, Goals[P].Y)) < 10.f && !FRobotNav::IsBlocked(World.Get(), Goals[P]);
            int32 Open = 0;
            for (int32 I = 0; I < 9; ++I)
            {
                const FVector2D Q = I ? Goals[P] + FVector2D(FMath::Cos(I * PI / 4), FMath::Sin(I * PI / 4)) * 400.f : Goals[P];
                Open += BodyClear(Q, G()->Robots[0]->Body->GetScaledBoxExtent(), 0.f);
                const float H = FRobotGround::Z(Q.X, Q.Y);
                for (const FVector2D D : {FVector2D(100, 0), FVector2D(-100, 0), FVector2D(0, 100), FVector2D(0, -100)})
                    WorstSlope = FMath::Max(WorstSlope, FMath::Abs(FRobotGround::Z(Q.X + D.X, Q.Y + D.Y) - H) / 100.f);
            }
            Metric(FString::Printf(TEXT("pocket%d.inner_standing_samples"), P), Open);
            if (Candidate) Check(Open >= 5, FString::Printf(TEXT("pocket%d has usable standing room around its real capture centre"), P));
        }
        Metric(TEXT("pocket_max_one_metre_grade"), WorstSlope);
        Check(Valid, TEXT("all three objective centres are physically grounded and genuinely navigable"));
        if (Candidate) Check(WorstSlope < .55f, TEXT("capture pockets have no abrupt robot-sized terrain steps"));
    }
    void Routes()
    {
        Check(FRobotNav::Has(World.Get()) && FRobotNav::FromCollision(World.Get()), TEXT("route grid was refined against the actual physical map"));
        int32 Reached = 0, Physical = 0, Total = 0; double Sum[2] = {}, Count[2] = {};
        for (int32 I = 0; I < Spawns.Num(); ++I) for (int32 P = 0; P < FMath::Min(3, Goals.Num()); ++P)
        {
            ++Total; TArray<FVector2D> Path; const float Length = FRobotNav::PathLength(World.Get(), Spawns[I], Goals[P], &Path);
            const bool Reach = Length > 0.f && Path.Num() > 1 && FVector2D::Distance(Path.Last(), Goals[P]) < 600.f;
            Reached += Reach; bool Free = Reach; float MinExtra = 500.f, Climb = 0.f;
            auto* R = G()->Robots[I].Get(); const FVector Half = R && R->Body ? R->Body->GetScaledBoxExtent() : FVector(200, 200, 160);
            for (int32 K = 1; K < Path.Num(); ++K)
            {
                const FVector2D D = Path[K] - Path[K - 1]; const float L = D.Size();
                const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X));
                const int32 Steps = FMath::Max(1, FMath::CeilToInt(L / 200.f));
                for (int32 N = 0; N <= Steps; ++N)
                {
                    const FVector2D Pos = FMath::Lerp(Path[K - 1], Path[K], float(N) / Steps);
                    Free &= BodyClear(Pos, Half, Yaw);
                    float Extra = 0.f; while (Extra < 500.f && BodyClear(Pos, Half, Yaw, Extra + 50.f)) Extra += 50.f;
                    MinExtra = FMath::Min(MinExtra, Extra);
                }
                Climb += FMath::Max(0.f, (FRobotGround::Z(Path[K].X, Path[K].Y) - FRobotGround::Z(Path[K - 1].X, Path[K - 1].Y)) / RD_M);
            }
            Physical += Free;
            const int32 Team = SpawnTeams[I]; if (Reach) { Sum[Team] += Length; ++Count[Team]; }
            Metric(FString::Printf(TEXT("route.slot%d.point%d.m"), I, P), Length);
            Detail(FString::Printf(TEXT("route\t%d\t%d\t%d\t%.3f\t%d\t%.2f\t%.3f"), Team, I, P, Length, Free, MinExtra * .01f, Climb));
        }
        Metric(TEXT("routes_reachable"), Reached); Metric(TEXT("routes_body_clear"), Physical); Metric(TEXT("routes_total"), Total);
        for (int32 Team = 0; Team < 2; ++Team) Metric(FString::Printf(TEXT("route_mean.team%d.m"), Team), Count[Team] ? Sum[Team] / Count[Team] : -1.);
        Check(Reached == Total, TEXT("all ten real starting lanes have routes to all three objective pockets"));
        if (Candidate) Check(Physical == Total, TEXT("all thirty candidate routes admit the actual robot bodies, not only grid cells"));
    }
    void ShopAccess()
    {
        for (int32 Team = 0; Team < 2; ++Team)
        {
            auto* R = G()->Robots[Team].Get(); float Direct = 0.f;
            const FVector2D Shop = War()->NearestShop(R, Direct);
            const float Walk = FRobotNav::PathLength(World.Get(), Spawns[Team], Shop);
            Metric(FString::Printf(TEXT("shop_access.team%d.direct_m"), Team), Direct);
            Metric(FString::Printf(TEXT("shop_access.team%d.route_m"), Team), Walk);
            Check(Walk >= 0.f && BodyClear(Shop, R->Body->GetScaledBoxExtent(), 0.f), FString::Printf(TEXT("team%d can physically reach and stand on its actual shop pad"), Team));
            if (Candidate)
            {
                Check(War()->ShopContains(Shop, Team) && !War()->ShopContains(Shop, 1 - Team), FString::Printf(TEXT("team%d nearest-shop query selects only its own courtyard"), Team));
                const auto C = Battle::BaseCourt(Team), H = Battle::BaseHalf(); bool Edges = true;
                for (const FVector2D D : {FVector2D(H.X - .05f, 0), FVector2D(-H.X + .05f, 0), FVector2D(0, H.Y - .05f), FVector2D(0, -H.Y + .05f)}) Edges &= War()->ShopContains(UE(C + D), Team);
                for (const FVector2D D : {FVector2D(H.X + .05f, 0), FVector2D(-H.X - .05f, 0), FVector2D(0, H.Y + .05f), FVector2D(0, -H.Y - .05f)}) Edges &= !War()->ShopContains(UE(C + D), Team);
                Check(Edges, FString::Printf(TEXT("team%d actual shop query agrees at all four inside and outside rectangular edges"), Team));
            }
        }
    }
    void StructureContacts()
    {
        int32 Cover = 0, Tower = 0, Matched = 0, Stops = 0, Samples = 0;
        TArray<UPrimitiveComponent*> Components; Arena()->GetComponents(Components);
        for (TActorIterator<AActor> It(World.Get()); It; ++It) if (*It != Arena())
        {
            TArray<UPrimitiveComponent*> More; It->GetComponents(More);
            for (auto* C : More) if (C && C->ComponentHasTag(TEXT("VillageWaterTower"))) Components.Add(C);
        }
        for (auto* C : Components)
        {
            if (!C || (!C->ComponentHasTag(TEXT("VillagePermanentCover")) && !C->ComponentHasTag(TEXT("VillageWaterTower")))) continue;
            if (C->ComponentHasTag(TEXT("VillageWaterTower"))) ++Tower; else ++Cover;
            if (!C->IsVisible() || C->GetCollisionEnabled() == ECollisionEnabled::NoCollision) continue;
            const FVector Centre = C->Bounds.Origin;
            for (const FVector& Axis : {FVector::ForwardVector, FVector::RightVector})
            {
                const FVector Start = Centre - Axis * (C->Bounds.BoxExtent.Size() + 500.f), End = Centre + Axis * (C->Bounds.BoxExtent.Size() + 500.f);
                FHitResult Simple, Complex;
                const bool S = Ray(Start, End, &Simple, false), V = Ray(Start, End, &Complex, true);
                if (!S || Simple.GetComponent() != C) continue; // another real wall can hide a surface; it is not a valid isolated sample.
                ++Samples;
                Matched += V && Complex.GetComponent() == C && FVector::Distance(Simple.ImpactPoint, Complex.ImpactPoint) < 50.f;
                auto Shot = FRobotShot(); Shot.Def = URobotDuelDataSubsystem::D(World.Get()).Weapons.FindChecked(TEXT("mg"));
                Shot.Def.Speed = 300.f; Shot.Def.Drop = 0.f; Shot.Def.Ric = 0.f; Shot.Damage = .01f; Shot.Pen = 0.f; Shot.bNoMods = true;
                const FVector Origin = Simple.ImpactPoint - Axis * 200.f;
                auto* Bullet = URobotCombatSubsystem::Get(World.Get())->SpawnProjectile(G()->Robots[0], Shot, Origin, Axis);
                if (Bullet) { Bullet->SetActorTickEnabled(false); for (int32 K = 0; K < 12 && !Bullet->IsActorBeingDestroyed(); ++K) Bullet->Tick(.001f); Stops += Bullet->IsActorBeingDestroyed(); Bullet->Destroy(); }
            }
        }
        Metric(TEXT("tactical_cover_components"), Cover); Metric(TEXT("tower_components"), Tower); Metric(TEXT("native_structure_samples"), Samples);
        if (Candidate)
        {
            Check(Cover > 0 && Tower > 0 && Samples >= 4, TEXT("visible tactical cover and the water tower supply real collision samples"));
            Check(Samples > 0 && Matched == Samples, TEXT("simple bullet colliders agree with rendered complex surfaces within 50cm"));
            Check(Samples > 0 && Stops == Samples, TEXT("actual travelling bullets stop on the authored cover and tower surfaces"));
            Check(!BodyClear(UE(Battle::TowerCenter()), FVector(100, 100, 160), 0.f), TEXT("the visible tower shaft blocks a native robot-sized body"));
        }
    }
    void Safety()
    {
        if (!Candidate) return;
        bool Protected = true, Damage = true, Fire = true;
        auto* Combat = URobotCombatSubsystem::Get(World.Get());
        for (ARobotPawn* R : G()->Robots)
        {
            if (!R) { Protected = false; continue; }
            Protected &= R->bSafe && War()->IsShopProtected(R);
            const float Before = Health(R);
            const bool Cached = R->bSafe; R->bSafe = false; // deliberately stale legacy cache: geometry must still protect this fresh position.
            Combat->ApplyPartDamage(R, TEXT("torso"), 5.f, G()->Robots[1 - R->Team]);
            Damage &= FMath::IsNearlyEqual(Health(R), Before, .001f);
            R->bSafe = Cached;
        }
        const ERobotMatchMode SavedMode = G()->Mode;
        const bool SavedWatch = War()->bWatch, SavedOpen = War()->bShopOpen, SavedHangar = War()->bHangar;
        G()->Mode = ERobotMatchMode::Team5v5; War()->bWatch = false; War()->bShopOpen = false; War()->bHangar = true;
        War()->ToggleShop();
        Check(War()->bShopOpen && !War()->bHangar, TEXT("a living pilot in its own courtyard opens the normal armory catalog rather than the base hangar"));
        G()->Mode = SavedMode; War()->bWatch = SavedWatch; War()->bShopOpen = SavedOpen; War()->bHangar = SavedHangar;
        for (int32 Team = 0; Team < 2; ++Team)
        {
            auto* R = G()->Robots[Team].Get(); const int32 Before = R->Tally.Shots;
            FRobotShot Shot; Shot.Def = URobotDuelDataSubsystem::D(World.Get()).Weapons.FindChecked(TEXT("mg"));
            Shot.Def.Speed = 300.f; Shot.Def.Ric = 0.f; Shot.Def.Drop = 0.f; Shot.Damage = 20.f; Shot.Pen = 1000.f; Shot.bNoMods = true;
            // Start inside the primary yard wall: this diagnoses the receiver's
            // protection, independently of the already-measured masonry shield.
            const FVector Target = R->TorsoPos(), Direction = -R->GetActorForwardVector(); const FVector Origin = Target - Direction * 300.f;
            FHitResult Hit; const bool NativeHit = Combat->FirstHit(Origin, Direction, 4.f, G()->Robots[1 - Team], Hit) && Hit.GetActor() == R;
            const float BeforeBullet = Health(R); auto* Bullet = Combat->SpawnProjectile(G()->Robots[1 - Team], Shot, Origin, Direction);
            if (Bullet) { Bullet->SetActorTickEnabled(false); for (int32 K = 0; K < 36 && !Bullet->IsActorBeingDestroyed(); ++K) Bullet->Tick(.001f); }
            Check(NativeHit && Bullet && Bullet->IsActorBeingDestroyed() && FMath::IsNearlyEqual(BeforeBullet, Health(R), .001f),
                FString::Printf(TEXT("team%d actual incoming bullet reaches the protected robot and deals no damage"), Team));
            if (Bullet) Bullet->Destroy();
            R->Input = FRobotInput(); R->Input.bFireL = R->Input.bFireR = R->Input.bFireS = true;
            for (int32 K = 0; K < 84; ++K) R->Tick(1.f / 120.f);
            Fire &= R->Tally.Shots == Before; R->Input = FRobotInput();
            R->Place(UE(Battle::BaseCourt(1 - Team)), War()->BaseYaw[Team]);
            Check(!R->IsShopSafe() && !War()->IsShopProtected(R), FString::Printf(TEXT("team%d cannot borrow the enemy shop shield"), Team));
            const FVector2D Outside = Battle::BaseCourt(Team) + FVector2D(0.f, Team ? -8.3f : 8.3f);
            R->Place(UE(Outside), War()->BaseYaw[Team]);
            Check(!R->IsShopSafe() && !War()->IsShopProtected(R), FString::Printf(TEXT("team%d protection ends immediately beyond its real courtyard boundary"), Team));
            R->Place(Spawns[Team], War()->BaseYaw[Team]);
        }
        Check(Protected, TEXT("all ten new spawns immediately belong to their own protected shop"));
        Check(Damage, TEXT("fresh geometry protects all ten spawn slots from hostile damage even with a stale legacy safe flag"));
        Check(Fire, TEXT("both teams' real trigger/rotor/fire path emits no rounds inside the protected shop"));
    }
    void BeginTravel()
    {
        const int32 Team = Trial / 3, P = Trial % 3;
        FMath::RandInit(7300 + P); FMath::SRandInit(7300 + P); // same pilot random input for both teams' trial of this pocket.
        for (ARobotPawn* R : G()->Robots) if (R) { R->Place(FVector2D(50000.f + R->Team * 5000.f, 50000.f), 0.f); R->bSafe = true; }
        auto* R = G()->Robots[Team].Get(); Mover = R; R->Place(Spawns[Team], War()->BaseYaw[Team]); R->Vel = FVector::ZeroVector; R->Input = FRobotInput();
        auto* AI = World->SpawnActor<ARobotAIController>(); Pilot = AI;
        if (AI) { AI->Possess(R); AI->Setup(G()->Robots[1 - Team], TEXT("normal")); AI->Goal = Goals[P]; AI->bFlee = true; AI->SetActorTickEnabled(false); }
        TravelTime = TravelDistance = SampleAt = 0.f; TravelLast = XY(R->GetActorLocation()); Phase = 3;
    }
    void StepTravel(float Dt)
    {
        auto* R = Mover.Get(); auto* AI = Pilot.Get(); const int32 Team = Trial / 3, P = Trial % 3;
        if (!R || !AI) { Check(false, TEXT("native travel pawn/pilot exists")); Finish(); return; }
        AI->Tick(Dt); R->Input.bFireL = R->Input.bFireR = R->Input.bFireS = false; R->Tick(Dt);
        const FVector2D Here = XY(R->GetActorLocation()); TravelDistance += FVector2D::Distance(Here, TravelLast) * .01f; TravelLast = Here; TravelTime += Dt;
        const float Remaining = FVector2D::Distance(Here, Goals[P]) * .01f;
        if (TravelTime >= SampleAt) { SampleAt += .25f; const auto M = Map(Here); Detail(FString::Printf(TEXT("travel\t%d\t%d\t%.3f\t%.3f\t%.3f\t%.3f\t%.3f"), Team, P, TravelTime, M.X, M.Y, Remaining, R->Vel.Size2D())); }
        if (Remaining > 6.f && TravelTime < 35.f && !R->IsOut()) return;
        const bool Arrived = Remaining <= 6.f;
        Check(Arrived, FString::Printf(TEXT("team%d AI physically reaches pocket%d through its native route"), Team, P));
        Arrival[Team][P] = Arrived ? TravelTime : 35.f;
        Metric(FString::Printf(TEXT("arrival.team%d.point%d.seconds"), Team, P), Arrival[Team][P]);
        Metric(FString::Printf(TEXT("arrival.team%d.point%d.walked_m"), Team, P), TravelDistance);
        CompletedTravels += Arrived;
        AI->UnPossess(); AI->Destroy(); Pilot.Reset(); R->Input = FRobotInput();
        if (++Trial < 6) Phase = 2;
        else
        {
            for (int32 T = 0; T < 2; ++T) Metric(FString::Printf(TEXT("arrival_mean.team%d.seconds"), T), (Arrival[T][0] + Arrival[T][1] + Arrival[T][2]) / 3.);
            const double Blue = Metrics.FindRef(TEXT("arrival_mean.team0.seconds")), Red = Metrics.FindRef(TEXT("arrival_mean.team1.seconds"));
            const double Ratio = FMath::Max(Blue, Red) / FMath::Max(.01, FMath::Min(Blue, Red));
            Metric(TEXT("arrival_mean_team_ratio"), Ratio);
            if (Candidate) Check(CompletedTravels == 6 && Ratio <= 1.30, TEXT("actual aggregate first-arrival time differs by at most 30 percent across the three asymmetric pockets"));
            for (int32 I = 0; I < Spawns.Num(); ++I) G()->Robots[I]->Place(Spawns[I], War()->BaseYaw[SpawnTeams[I]]);
            if (Capture) BeginWearPhotos(); else Finish();
        }
    }
    void BeginWearPhotos()
    {
        // This destructive art check runs after every route, collision and
        // arrival measurement, so it cannot change the balance comparison.
        const FVector Target = At(FVector2D(9.f, 12.4f), 1.9f);
        double Nearest = UE_MAX_FLT;
        for (int32 I = 0; I < Arena()->NumBreakables(); ++I)
        {
            auto* C = Arena()->BreakPiece(I);
            if (!C || !C->GetStaticMesh() || Arena()->BreakStage(I) != 0 ||
                !C->GetStaticMesh()->GetName().StartsWith(TEXT("SM_AL_U_Wall"))) continue;
            const double Distance = FVector::DistSquared2D(C->Bounds.Origin, Target);
            if (Distance < Nearest) { Nearest = Distance; WearWall = C; WearBreakIndex = I; }
        }
        Check(WearWall.IsValid(), TEXT("an intact native kit house wall is available for the wear/destruction photos"));
        if (!WearWall.IsValid()) { Finish(); return; }
        const FVector Look = WearWall->Bounds.Origin + FVector(0, 0, 70.f);
        const FVector Eye = Look + (At(FVector2D(13.f, 7.2f), 1.8f) - Target).GetSafeNormal2D() * 1050.f + FVector(0, 0, 80.f);
        Camera->SetActorLocationAndRotation(Eye, (Look - Eye).Rotation());
        Camera->GetCameraComponent()->SetFieldOfView(58.f);
        Phase = 5; Ready = FPlatformTime::Seconds() + 2.;
    }
    void DamageWearWall()
    {
        auto* C = WearWall.Get();
        if (!C) { Check(false, TEXT("wear photo wall remains alive")); Finish(); return; }
        TSet<AActor*> ExistingDebris;
        for (TActorIterator<AActor> It(World.Get()); It; ++It) if (It->ActorHasTag(TEXT("RobotDebris"))) ExistingDebris.Add(*It);
        const TArray<float> Context = C->GetCustomPrimitiveData().Data;
        for (int32 I = 0; I < 20 && Arena()->BreakStage(WearBreakIndex) == 0; ++I)
            Arena()->HitStructure(C, 100.f, C->Bounds.Origin, Camera->GetActorForwardVector());
        int32 DebrisCount = 0; bool Preserved = Context.Num() >= 4 && Context[3] == 1.f && C->GetCustomPrimitiveData().Data == Context;
        for (TActorIterator<AActor> It(World.Get()); It; ++It)
            if (It->ActorHasTag(TEXT("RobotDebris")) && !ExistingDebris.Contains(*It))
            {
                TArray<UStaticMeshComponent*> Pieces; It->GetComponents<UStaticMeshComponent>(Pieces);
                for (auto* Piece : Pieces) { ++DebrisCount; Preserved &= Piece->GetCustomPrimitiveData().Data == Context; }
            }
        Check(Arena()->BreakStage(WearBreakIndex) > 0 && DebrisCount > 0 && Preserved,
            TEXT("real house damage preserves the whole-building wear context on its stump and every new debris piece"));
        Metric(TEXT("weathering.native_debris_count"), DebrisCount);
        Phase = 7; Ready = FPlatformTime::Seconds() + 2.;
    }
    void Photos()
    {
        if (!Capture || Photo >= 9) { Phase = 2; return; }
        FVector Eye, Look; FString Name;
        if (Photo < 2) { const float S = Photo ? 1.f : -1.f; Eye = At(FVector2D(0, S * 87.f), 3.2f); Look = At(FVector2D(0, S * 60.f), 2.7f); Name = Photo ? TEXT("01-red-spawn") : TEXT("00-blue-spawn"); }
        else if (Photo < 5) { const int32 P = Photo - 2; const auto M = Map(Goals[P]); Eye = At(M + FVector2D(-16, 14), 5.f); Look = At(M, 1.5f); Name = FString::Printf(TEXT("%02d-pocket-%c"), Photo, 'A' + P); }
        else if (Photo == 5) { Eye = At(FVector2D(0, .1f), 240.f); Look = At(FVector2D(0, 0), 0.f); Name = TEXT("05-overhead"); }
        else if (Photo == 6) { Eye = At(FVector2D(-28, 2.3f), 1.2f); Look = At(FVector2D(-8, 0), .1f); Name = TEXT("06-road-surface"); }
        else if (Photo == 7) { Eye = At(FVector2D(36, 34), 8.f); Look = At(FVector2D(42, 50), 5.f); Name = TEXT("07-aged-roof"); }
        else { Eye = At(Battle::TowerCenter() + FVector2D(-20, 10), 9.f); Look = At(Battle::TowerCenter(), 11.f); Name = TEXT("08-water-tower"); }
        Camera->SetActorLocationAndRotation(Eye, (Look - Eye).Rotation());
        Camera->GetCameraComponent()->SetFieldOfView(Photo == 5 ? 50.f : Photo < 2 ? 82.f : 66.f);
        Camera->GetCameraComponent()->PostProcessSettings.bOverride_MotionBlurAmount = true;
        Camera->GetCameraComponent()->PostProcessSettings.MotionBlurAmount = 0.f;
        FScreenshotRequest::RequestScreenshot(Dir / (Name + TEXT(".png")), false, false);
        ++Photo; Ready = FPlatformTime::Seconds() + .7; // allow the last request to reach disk before quitting.
    }
    void Save()
    {
        FString Text = TEXT("key\tvalue\n"); TArray<FString> Keys; Metrics.GetKeys(Keys); Keys.Sort();
        for (const auto& K : Keys) Text += FString::Printf(TEXT("%s\t%.6f\n"), *K, Metrics[K]);
        FFileHelper::SaveStringToFile(Text, *(Dir / TEXT("metrics.tsv")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        FFileHelper::SaveStringToFile(Details, *(Dir / TEXT("details.tsv")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
        if (Candidate)
        {
            FString Old; const bool Has = FFileHelper::LoadFileToString(Old, *(FPaths::ProjectSavedDir() / TEXT("VillageBalanceReview/baseline/metrics.tsv")));
            Check(Has, TEXT("native baseline metrics exist before any balance comparison is claimed"));
            if (Has)
            {
                TMap<FString, double> Before; TArray<FString> Lines; Old.ParseIntoArrayLines(Lines);
                for (int32 I = 1; I < Lines.Num(); ++I) { FString K, V; if (Lines[I].Split(TEXT("\t"), &K, &V)) Before.Add(K, FCString::Atod(*V)); }
                Check(Before.FindRef(TEXT("review_schema")) == 1. && Before.FindRef(TEXT("tactics_enabled")) == 0. && Before.FindRef(TEXT("objective_count")) == 5.,
                    TEXT("comparison input is a measured legacy run of the same review schema"));
                FString Comparison = TEXT("key\tbaseline\tcandidate\tdelta\tratio\n");
                for (const auto& K : Keys) if (const double* B = Before.Find(K)) Comparison += FString::Printf(TEXT("%s\t%.6f\t%.6f\t%.6f\t%.6f\n"), *K, *B, Metrics[K], Metrics[K] - *B, FMath::Abs(*B) > 1.e-6 ? Metrics[K] / *B : 0.);
                FFileHelper::SaveStringToFile(Comparison, *(Dir / TEXT("comparison.tsv")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
                const double* OldCrossfire = Before.Find(TEXT("crossfire_mean.h2.2"));
                Check(OldCrossfire && Metrics.FindRef(TEXT("crossfire_mean.h2.2")) < *OldCrossfire,
                    TEXT("body-height objective crossfire is reduced against the measured legacy layout"));
            }
        }
    }
    void Finish()
    {
        if (Finished) return; Finished = true;
        if (Pilot.IsValid()) { Pilot->UnPossess(); Pilot->Destroy(); }
        Save();
        if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("rd.VillageTactics"))) V->Set(PreviousTactics, ECVF_SetByConsole);
        UE_LOG(LogTemp, Display, TEXT("VILLAGE_BALANCE_REVIEW_COMPLETE variant=%s passed=%d failed=%d travels=%d photos=%d dir=%s"), *Variant, Passed, Failed, CompletedTravels, Photo, *Dir);
        if (Quit) FPlatformMisc::RequestExit(false);
    }
    bool Tick(float)
    {
        if (Finished) return false;
        if (!World.IsValid()) { Check(false, TEXT("review world ended before completion")); Finish(); return false; }
        const double Now = FPlatformTime::Seconds();
        if (Now - Began > 300.) { Check(false, TEXT("review reached its bounded 300-second deadline")); Finish(); return false; }
        if (Now < Ready) return true;
        if (Phase == 0) { Start(); return !Finished; }
        if (Phase == 1)
        {
#if WITH_EDITOR
            if (GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0 && Now - Began < 60.) return true;
#endif
            GroundAndSpawns(); SightMatrices(); ObjectiveGround(); Routes(); ShopAccess(); StructureContacts(); Safety(); Phase = 4; Ready = Now + .5;
        }
        else if (Phase == 2) BeginTravel();
        else if (Phase == 3) StepTravel(FMath::Clamp(World->GetDeltaSeconds(), .001f, .05f));
        else if (Phase == 5) { FScreenshotRequest::RequestScreenshot(Dir / TEXT("09-house-before-damage.png"), false, false); ++Photo; Phase = 6; Ready = Now + 1.; }
        else if (Phase == 6) DamageWearWall();
        else if (Phase == 7) { FScreenshotRequest::RequestScreenshot(Dir / TEXT("10-house-after-damage.png"), false, false); ++Photo; Phase = 8; Ready = Now + 1.; }
        else if (Phase == 8) Finish();
        else Photos();
        return !Finished;
    }
};
TSharedPtr<FVillageBalanceReview> ActiveVillageBalanceReview;
void RunVillageBalanceReview(const TArray<FString>& Args, UWorld* World)
{
    if (!World) return;
    if (ActiveVillageBalanceReview.IsValid() && !ActiveVillageBalanceReview->Finished) { UE_LOG(LogTemp, Warning, TEXT("VILLAGE_BALANCE_REVIEW already running")); return; }
    auto T = MakeShared<FVillageBalanceReview>(); T->World = World; T->Candidate = !Args.Contains(TEXT("baseline"));
    T->Variant = T->Candidate ? TEXT("candidate") : TEXT("baseline"); T->Capture = Args.Contains(TEXT("capture")); T->Quit = Args.Contains(TEXT("quit")); T->Began = FPlatformTime::Seconds();
    T->Dir = FPaths::ProjectSavedDir() / TEXT("VillageBalanceReview") / T->Variant; IFileManager::Get().MakeDirectory(*T->Dir, true);
    T->Details = TEXT("row\tteam_or_source\tslot_or_point\tmeasurements_in_map_metres_unless_marked\n");
    ActiveVillageBalanceReview = T; FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(T, &FVillageBalanceReview::Tick));
}
FAutoConsoleCommandWithWorldAndArgs VillageBalanceReview(TEXT("rd.VillageBalanceReview"), TEXT("Native Village baseline/candidate collision, all ten spawns, thirty routes, six timed AI walks and fixed photos. Run baseline first. [baseline|candidate] [capture] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunVillageBalanceReview));
}
#endif
