#include "RobotPartOutline.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

namespace
{
	using RobotPartOutline::FPoint;
	using RobotPartOutline::FLoop;

	/** A rectangle given as a loose cloud, the way projected box corners arrive: unordered, with a point inside. */
	TArray<FPoint> MakeRectangleHull(double X0, double Y0, double X1, double Y1)
	{
		TArray<FPoint> Cloud;
		for (const FVector2D& Corner : {FVector2D((X0 + X1) * .5, (Y0 + Y1) * .5), FVector2D(X1, Y1), FVector2D(X0, Y0), FVector2D(X0, Y1), FVector2D(X1, Y0)})
		{
			FPoint Point;
			Point.Screen = Corner;
			Point.World = FVector(Corner.X, Corner.Y, 0.);
			Cloud.Add(Point);
		}
		return RobotPartOutline::Hull(MoveTemp(Cloud));
	}

	bool Near(double A, double B, double Tolerance = 1e-6) { return FMath::Abs(A - B) <= Tolerance; }

	double LongestSpan(const FLoop& Loop)
	{
		double Longest = 0.;
		for (int32 I = 0; I < Loop.Points.Num(); ++I)
			Longest = FMath::Max(Longest, FVector2D::Distance(Loop.Points[I].Screen, Loop.Points[(I + 1) % Loop.Points.Num()].Screen));
		return Longest;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotPartOutlineTest, "RobotDuel.PartLock.Outline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotPartOutlineTest::RunTest(const FString&)
{
	using RobotPartOutline::FPoint;
	using RobotPartOutline::FLoop;
	const TArray<FPoint> Square = MakeRectangleHull(0., 0., 10., 10.);
	TestEqual(TEXT("a point inside the cloud is not a corner of the silhouette"), Square.Num(), 4);
	TestTrue(TEXT("a silhouette has a positive area whatever order its points arrived in"), Near(RobotPartOutline::Area(Square), 100.));
	TArray<FPoint> Line;
	for (int32 I = 0; I < 4; ++I) { FPoint Point; Point.Screen = FVector2D(I * 5., I * 5.); Line.Add(Point); }
	TestEqual(TEXT("points on one line enclose nothing"), RobotPartOutline::Hull(Line).Num(), 0);

	const TArray<FPoint> Grown = RobotPartOutline::Grow(Square, 2.);
	TestTrue(TEXT("growing moves every edge outwards by the margin"), Grown.Num() == 4 && Near(RobotPartOutline::Area(Grown), 196.));
	TArray<FPoint> Needle;
	for (const FVector2D& Corner : {FVector2D(0., 0.), FVector2D(100., 0.), FVector2D(0., 6.)}) { FPoint Point; Point.Screen = Corner; Needle.Add(Point); }
	const TArray<FPoint> GrownNeedle = RobotPartOutline::Grow(RobotPartOutline::Hull(Needle), 3.);
	double Reach = 0.;
	for (const FPoint& Point : GrownNeedle) Reach = FMath::Max(Reach, Point.Screen.X);
	TestTrue(TEXT("a sharp corner is cut instead of growing a spike"), GrownNeedle.Num() > 3 && Reach < 107.);

	// Two overlapping boxes: one outline around both, with the two inner corners where they meet.
	TArray<FLoop> Loops = RobotPartOutline::Union({MakeRectangleHull(0., 0., 10., 10.), MakeRectangleHull(5., 5., 15., 15.)}, 1.);
	TestEqual(TEXT("overlapping pieces share one contour"), Loops.Num(), 1);
	if (Loops.Num() == 1)
	{
		TestTrue(TEXT("the shared contour is closed"), Loops[0].bClosed);
		TestEqual(TEXT("the contour follows both pieces: eight corners, not the four of one box around them"), Loops[0].Points.Num(), 8);
		TestTrue(TEXT("its area is the area the pieces cover"), Near(RobotPartOutline::Area(Loops[0].Points), 175.));
		TestTrue(TEXT("contour points carry a world position for the occlusion test"),
			Near(Loops[0].Points[0].World.X, Loops[0].Points[0].Screen.X) && Near(Loops[0].Points[0].World.Y, Loops[0].Points[0].Screen.Y));
	}
	Loops = RobotPartOutline::Union({MakeRectangleHull(0., 0., 10., 10.), MakeRectangleHull(20., 0., 30., 10.)}, 1.);
	TestEqual(TEXT("pieces apart keep separate contours"), Loops.Num(), 2);
	Loops = RobotPartOutline::Union({MakeRectangleHull(0., 0., 10., 10.), MakeRectangleHull(2., 2., 5., 5.)}, 1.);
	TestTrue(TEXT("a piece inside another adds nothing"), Loops.Num() == 1 && Loops[0].Points.Num() == 4);
	Loops = RobotPartOutline::Union({MakeRectangleHull(0., 0., 10., 10.), MakeRectangleHull(0., 0., 10., 10.), MakeRectangleHull(0., 0., 10., 10.)}, 1.);
	TestTrue(TEXT("identical pieces give one contour, neither doubled nor lost"),
		Loops.Num() == 1 && Loops[0].bClosed && Near(RobotPartOutline::Area(Loops[0].Points), 100.));
	Loops = RobotPartOutline::Union({MakeRectangleHull(0., 0., 10., 10.), MakeRectangleHull(0., 8., 10., 20.)}, 1.);
	TestTrue(TEXT("flush pieces merge along their shared edges"),
		Loops.Num() == 1 && Loops[0].bClosed && Loops[0].Points.Num() == 4 && Near(RobotPartOutline::Area(Loops[0].Points), 200.));
	Loops = RobotPartOutline::Union({MakeRectangleHull(0., 0., 10., 10.), MakeRectangleHull(10., 0., 20., 10.)}, 1.);
	TestTrue(TEXT("pieces that only touch leave no line between them"),
		Loops.Num() == 1 && Loops[0].bClosed && Loops[0].Points.Num() == 4 && Near(RobotPartOutline::Area(Loops[0].Points), 200.));
	Loops = RobotPartOutline::Union({MakeRectangleHull(0., 0., 30., 10.), MakeRectangleHull(0., 20., 30., 30.), MakeRectangleHull(0., 0., 10., 30.), MakeRectangleHull(20., 0., 30., 30.)}, 1.);
	TestTrue(TEXT("a gap enclosed by pieces is not outlined"),
		Loops.Num() == 1 && Loops[0].bClosed && Near(RobotPartOutline::Area(Loops[0].Points), 900.));
	Loops = RobotPartOutline::Union({MakeRectangleHull(0., 0., 40., 40.), MakeRectangleHull(100., 100., 102., 102.)}, 16.);
	TestEqual(TEXT("a speck smaller than the minimum area is dropped"), Loops.Num(), 1);

	FLoop Stepped;
	for (const FVector2D& Corner : {FVector2D(0., 0.), FVector2D(100., 0.), FVector2D(100., 40.), FVector2D(102., 40.), FVector2D(102., 80.), FVector2D(0., 80.)})
	{
		FPoint Point;
		Point.Screen = Corner;
		Stepped.Points.Add(Point);
	}
	const FLoop Welded = RobotPartOutline::Weld(Stepped, 3.);
	TestTrue(TEXT("a two pixel step is noise and disappears"),
		Welded.Points.Num() == 4 && FMath::Abs(RobotPartOutline::Area(Welded.Points) - RobotPartOutline::Area(Stepped.Points)) < 100.);
	FLoop Box;
	Box.Points = MakeRectangleHull(0., 0., 100., 60.);
	TestEqual(TEXT("real corners are left alone"), RobotPartOutline::Weld(Box, 3.).Points.Num(), 4);

	const FLoop Rounded = RobotPartOutline::Round(Box, 6.);
	TestEqual(TEXT("each corner becomes a short curve"), Rounded.Points.Num(), 20);
	TestTrue(TEXT("rounding only trims the corners"),
		RobotPartOutline::Area(Rounded.Points) < 6000. && RobotPartOutline::Area(Rounded.Points) > 6000. - 4. * 36.);
	const FLoop Fine = RobotPartOutline::Resample(Rounded, 10.);
	TestTrue(TEXT("no span is longer than the step"), LongestSpan(Fine) <= 10.0001);
	TestTrue(TEXT("resampling does not move the contour"), Near(RobotPartOutline::Area(Fine.Points), RobotPartOutline::Area(Rounded.Points)));
	FLoop Open;
	Open.bClosed = false;
	for (const FVector2D& Corner : {FVector2D(0., 0.), FVector2D(30., 0.), FVector2D(30., 30.)}) { FPoint Point; Point.Screen = Corner; Open.Points.Add(Point); }
	const FLoop OpenFine = RobotPartOutline::Resample(Open, 10.);
	TestTrue(TEXT("an open chain keeps both of its ends"),
		OpenFine.Points.Num() == 7 && Near(OpenFine.Points[0].Screen.X, 0.) && Near(OpenFine.Points.Last().Screen.Y, 30.));
	return true;
}
#endif
