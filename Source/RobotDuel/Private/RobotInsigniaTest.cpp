#include "RobotInsignia.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Algo/Reverse.h"
#include "Misc/AutomationTest.h"

namespace
{
	double Shoelace(const TArray<FVector2D>& P)
	{
		double A = 0.;
		for (int32 I = 0; I < P.Num(); ++I) A += P[I].X * P[(I + 1) % P.Num()].Y - P[(I + 1) % P.Num()].X * P[I].Y;
		return FMath::Abs(A) * 0.5;
	}

	double Covered(const TArray<FVector2D>& P, const TArray<int32>& Tris)
	{
		double A = 0.;
		for (int32 I = 0; I + 2 < Tris.Num(); I += 3) A += Shoelace({ P[Tris[I]], P[Tris[I + 1]], P[Tris[I + 2]] });
		return A;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotInsigniaPathTest, "RobotDuel.Insignia.Paths", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotInsigniaPathTest::RunTest(const FString&)
{
	TArray<TArray<FVector2D>> Lines;
	TArray<bool> Closed;
	TestTrue(TEXT("a chevron is one open line of three points"), FRobotInsignia::ParsePath(TEXT("M6 17 L15 12 L24 17"), Lines, Closed) && Lines.Num() == 1 && Lines[0].Num() == 3 && !Closed[0]);
	TestTrue(TEXT("V, L and Z make a closed outline"), FRobotInsignia::ParsePath(TEXT("M8 20 V11 L12 15 Z"), Lines, Closed) && Closed[0] && Lines[0].Num() == 3 && Lines[0][1].Equals(FVector2D(8., 11.)));
	TestTrue(TEXT("each M starts a line of its own"), FRobotInsignia::ParsePath(TEXT("M15 5 V10 M15 20 V25 M5 15 H10"), Lines, Closed) && Lines.Num() == 3 && Lines[2][1].Equals(FVector2D(10., 15.)));
	TestTrue(TEXT("decimals and commas"), FRobotInsignia::ParsePath(TEXT("M17.5,18.5 L-1.5 .5"), Lines, Closed) && Lines[0][1].Equals(FVector2D(-1.5, 0.5)));

	// the flame's bottom: half a circle of radius 6 under the chord from (21, 17.5) to (9, 17.5)
	TestTrue(TEXT("an arc parses"), FRobotInsignia::ParsePath(TEXT("M21 17.5 A6 6 0 0 1 9 17.5"), Lines, Closed));
	double Low = -1e9;
	for (const FVector2D& P : Lines[0]) Low = FMath::Max(Low, P.Y);
	TestTrue(TEXT("the arc ends on its end point"), Lines[0].Last().Equals(FVector2D(9., 17.5), 1e-6));
	TestTrue(TEXT("with the sweep flag set it bows down to the circle's bottom"), FMath::IsNearlyEqual(Low, 23.5, 0.05));
	TestTrue(TEXT("a curve ends on its end point"), FRobotInsignia::ParsePath(TEXT("M14 17 C10 12 6 12 2 10"), Lines, Closed) && Lines[0].Last().Equals(FVector2D(2., 10.), 1e-6) && Lines[0].Num() > 4);

	TestFalse(TEXT("an empty path"), FRobotInsignia::ParsePath(TEXT(""), Lines, Closed));
	TestFalse(TEXT("relative commands are not part of the designs"), FRobotInsignia::ParsePath(TEXT("M1 1 l 2 2"), Lines, Closed));
	TestFalse(TEXT("a number without a command"), FRobotInsignia::ParsePath(TEXT("1 2"), Lines, Closed));
	TestFalse(TEXT("a command short of numbers"), FRobotInsignia::ParsePath(TEXT("M1 1 L2"), Lines, Closed));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotInsigniaFillTest, "RobotDuel.Insignia.Fill", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotInsigniaFillTest::RunTest(const FString&)
{
	const TArray<FVector2D> Square = { FVector2D(0., 0.), FVector2D(4., 0.), FVector2D(4., 4.), FVector2D(0., 4.) };
	const TArray<int32> Two = FRobotInsignia::Triangulate(Square);
	TestTrue(TEXT("a square is two triangles that cover it"), Two.Num() == 6 && FMath::IsNearlyEqual(Covered(Square, Two), 16., 1e-6));

	// the wrecker's burst: twelve corners, half of them pointing in
	TArray<TArray<FVector2D>> Lines;
	TArray<bool> Closed;
	FRobotInsignia::ParsePath(TEXT("M15 6 L17 12 L23 10 L19 15 L24 19 L17.5 18.5 L16 24 L13 18.5 L7 20 L11 15 L6.5 10.5 L13 12 Z"), Lines, Closed);
	const TArray<int32> Burst = FRobotInsignia::Triangulate(Lines[0]);
	TestEqual(TEXT("n corners, n - 2 triangles"), Burst.Num(), 3 * (Lines[0].Num() - 2));
	TestTrue(TEXT("the triangles cover the burst exactly"), FMath::IsNearlyEqual(Covered(Lines[0], Burst), Shoelace(Lines[0]), 1e-6));

	// the same outline the other way round, and with a repeated corner
	TArray<FVector2D> Back = Lines[0];
	Algo::Reverse(Back);
	const FVector2D Twice = Back[3];
	Back.Insert(Twice, 3);
	TestTrue(TEXT("winding and a doubled corner make no difference"), FMath::IsNearlyEqual(Covered(Back, FRobotInsignia::Triangulate(Back)), Shoelace(Lines[0]), 1e-6));

	FRobotInsignia::ParsePath(TEXT("M14 21 C10 16 6 16 2 14 C4 19 8 23 14 24 Z"), Lines, Closed);
	TestTrue(TEXT("a curved wing fills"), FMath::IsNearlyEqual(Covered(Lines[0], FRobotInsignia::Triangulate(Lines[0])), Shoelace(Lines[0]), 1e-4));

	TestEqual(TEXT("a line has no area"), FRobotInsignia::Triangulate({ FVector2D(0., 0.), FVector2D(1., 1.), FVector2D(2., 2.) }).Num(), 0);
	TestEqual(TEXT("two points are nothing"), FRobotInsignia::Triangulate({ FVector2D(0., 0.), FVector2D(1., 1.) }).Num(), 0);
	return true;
}
#endif
