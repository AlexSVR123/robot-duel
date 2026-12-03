#include "RobotVillageBattle.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

namespace
{
namespace Battle = RobotAlesino::Battle;
FVector2D Direction(float Degrees)
{
    const float A = FMath::DegreesToRadians(Degrees);
    return FVector2D(FMath::Cos(A), FMath::Sin(A));
}
// An independent swept disc against the authored oriented wall rectangle. This
// checks that gameplay data leaves more than one usable approach before physics
// assembly; the native review separately checks the actual bodies and meshes.
bool Meets(const FVector2D& Start, const FVector2D& End, const Battle::FCoverSpec& C, float Radius)
{
    const auto Along = Direction(C.Deg), Across = Direction(C.Deg + 90.f);
    const FVector2D A(FVector2D::DotProduct(Start - C.C, Along), FVector2D::DotProduct(Start - C.C, Across));
    const FVector2D D(FVector2D::DotProduct(End - Start, Along), FVector2D::DotProduct(End - Start, Across));
    const FVector2D Half(C.L * .5f + Radius, C.W * .5f + Radius);
    double Lo = 0., Hi = 1.;
    for (int32 Axis = 0; Axis < 2; ++Axis)
    {
        const double P = Axis ? A.Y : A.X, V = Axis ? D.Y : D.X, H = Axis ? Half.Y : Half.X;
        if (FMath::Abs(V) < 1.e-8) { if (FMath::Abs(P) <= H) continue; return false; }
        double Enter = (-H - P) / V, Leave = (H - P) / V;
        if (Enter > Leave) Swap(Enter, Leave);
        Lo = FMath::Max(Lo, Enter); Hi = FMath::Min(Hi, Leave);
        if (Lo > Hi) return false;
    }
    return true;
}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotVillageBattleTopology, "RobotDuel.Village.TacticalTopology", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotVillageBattleTopology::RunTest(const FString&)
{
    constexpr float HullRadius = 2.5f;
    const auto Half = Battle::BaseHalf();
    TestTrue(TEXT("shop courts are finite, large enough for five lanes and mutually separate"),
        !Half.ContainsNaN() && Half.X >= 24.f && Half.Y >= 6.f && FVector2D::Distance(Battle::BaseCourt(0), Battle::BaseCourt(1)) > Half.Y * 2.f);
    for (const auto& C : Battle::CoverSpecs)
    {
        TestTrue(FString::Printf(TEXT("%s has finite physical dimensions"), C.Name), !C.C.ContainsNaN() && FMath::IsFinite(C.Deg) && C.L > 0.f && C.W > 0.f && FMath::IsFinite(C.L) && FMath::IsFinite(C.W));
        TestTrue(FString::Printf(TEXT("%s covers high robot muzzle lines"), C.Name), FMath::IsFinite(C.H) && C.H > 4.5f);
    }
    for (int32 I = 0; I < UE_ARRAY_COUNT(Battle::BeaconSpecs); ++I)
    {
        const auto& B = Battle::BeaconSpecs[I];
        TestTrue(FString::Printf(TEXT("%s fits a robot and stays within the battle boundary"), B.Name),
            !B.C.ContainsNaN() && FMath::IsFinite(B.R) && B.R >= HullRadius * 2.f && B.C.Size() + B.R < 100.f);
        for (int32 J = 0; J < I; ++J) TestTrue(TEXT("capture circles are distinct tactical pockets"),
            FVector2D::Distance(B.C, Battle::BeaconSpecs[J].C) > B.R + Battle::BeaconSpecs[J].R + HullRadius * 2.f);
        for (int32 Team = 0; Team < 2; ++Team)
        {
            const auto D = B.C - Battle::BaseCourt(Team);
            TestTrue(TEXT("capturing a beacon cannot borrow a protected shop"), FMath::Abs(D.X) > Half.X + B.R || FMath::Abs(D.Y) > Half.Y + B.R);
        }
        bool CentreFree = FVector2D::Distance(B.C, Battle::TowerCenter()) > Battle::TowerRadius + HullRadius;
        for (const auto& C : Battle::CoverSpecs) CentreFree &= !Meets(B.C, B.C, C, HullRadius);
        TestTrue(FString::Printf(TEXT("%s centre admits a full robot body"), B.Name), CentreFree);
        TArray<int32> Open;
        for (int32 A = 0; A < 16; ++A)
        {
            const auto End = B.C + Direction(A * 22.5f) * (B.R + 10.f);
            bool Free = true; for (const auto& C : Battle::CoverSpecs) Free &= !Meets(B.C, End, C, HullRadius);
            // Only the shaft is an obstacle at body height; the overhanging tank is not a footprint.
            const auto Delta = End - B.C;
            const double T = FMath::Clamp(FVector2D::DotProduct(Battle::TowerCenter() - B.C, Delta) / FMath::Max(1., Delta.SizeSquared()), 0., 1.);
            Free &= FVector2D::Distance(B.C + Delta * T, Battle::TowerCenter()) > Battle::TowerRadius + HullRadius;
            if (Free) Open.Add(A);
        }
        bool TwoSides = false;
        for (int32 A : Open) for (int32 BAngle : Open) { const int32 D = FMath::Abs(A - BAngle); TwoSides |= FMath::Min(D, 16 - D) >= 4; }
        TestTrue(FString::Printf(TEXT("%s has at least two body-width approaches from different sides"), B.Name), TwoSides);
    }
    return true;
}
#endif
