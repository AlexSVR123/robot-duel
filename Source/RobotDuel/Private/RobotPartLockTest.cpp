#include "RobotPartLock.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotPartLockSelectionTest, "RobotDuel.PartLock.Selection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotPartLockSelectionTest::RunTest(const FString&)
{
	// A projection, deliberately with an arm directly above a leg. Screen directions
	// and the major-part neighbourhood must still make the upward route leg/core/cabin.
	TArray<FRobotPartLockCandidate> Parts = {
		{TEXT("torso"), FVector2D(500, 400), FVector::ZeroVector},
		{TEXT("cockpit"), FVector2D(500, 320), FVector::ZeroVector},
		{TEXT("armL"), FVector2D(390, 380), FVector::ZeroVector},
		{TEXT("armR"), FVector2D(610, 380), FVector::ZeroVector},
		{TEXT("legL"), FVector2D(400, 540), FVector::ZeroVector},
		{TEXT("legR"), FVector2D(600, 540), FVector::ZeroVector},
		{TEXT("w_armL"), FVector2D(400, 539), FVector::ZeroVector}
	};
	TestEqual(TEXT("initial aim from below selects the nearby leg, not an individual gun"),
		FRobotPartLock::Nearest(Parts, FVector2D(400, 550), 80.f), FName(TEXT("legL")));
	TestTrue(TEXT("empty space outside the acquisition radius stays free"),
		FRobotPartLock::Nearest(Parts, FVector2D(50, 50), 80.f).IsNone());
	TestEqual(TEXT("up from a leg goes to core even with an arm above it"),
		FRobotPartLock::Neighbour(Parts, TEXT("legL"), FVector2D(0, -1)), FName(TEXT("torso")));
	TestEqual(TEXT("up again goes to the cabin"),
		FRobotPartLock::Neighbour(Parts, TEXT("torso"), FVector2D(0, -1)), FName(TEXT("cockpit")));
	TestEqual(TEXT("ten o'clock from the core chooses the projected left shoulder"),
		FRobotPartLock::Neighbour(Parts, TEXT("torso"), FVector2D(-.866, -.5)), FName(TEXT("armL")));
	TestEqual(TEXT("two o'clock chooses the projected right shoulder"),
		FRobotPartLock::Neighbour(Parts, TEXT("torso"), FVector2D(.866, -.5)), FName(TEXT("armR")));
	for (auto& Part : Parts) Part.Screen.X = 1000. - Part.Screen.X;
	TestEqual(TEXT("after the robot turns, directions follow the screen, not anatomical labels"),
		FRobotPartLock::Neighbour(Parts, TEXT("torso"), FVector2D(-.866, -.5)), FName(TEXT("armR")));
	Parts.RemoveAll([](const auto& P) { return P.Key == TEXT("cockpit"); });
	TestTrue(TEXT("a hidden or missing cabin cannot be selected upward"),
		FRobotPartLock::Neighbour(Parts, TEXT("torso"), FVector2D(0, -1)).IsNone());
	TestEqual(TEXT("arm weapons belong to the hand assembly"), FRobotPartLock::MajorPart(TEXT("w_armL")), FName(TEXT("armL")));
	TestEqual(TEXT("shoulder weapons belong to the core assembly"), FRobotPartLock::MajorPart(TEXT("w_shoulderR")), FName(TEXT("torso")));
	TestTrue(TEXT("an arbitrary plate is not an additional choice"), FRobotPartLock::MajorPart(TEXT("plate_17")).IsNone());
	const TArray<FRobotPartLockCandidate> ViewParts = {
		{TEXT("torso"), FVector2D(960, 540), FVector::ZeroVector},
		{TEXT("legL"), FVector2D(600, 480), FVector::ZeroVector},
		{TEXT("cockpit"), FVector2D(960, 50), FVector::ZeroVector}
	};
	TestEqual(TEXT("letterboxed acquisition uses full-viewport optical centre, not a view-relative candidate"),
		FRobotPartLock::NearestInView(ViewParts, FIntRect(0, 140, 1920, 940), .22f), FName(TEXT("torso")));
	const TArray<FRobotPartLockCandidate> SplitParts = {
		{TEXT("torso"), FVector2D(1440, 540), FVector::ZeroVector},
		{TEXT("legL"), FVector2D(960, 540), FVector::ZeroVector}
	};
	TestEqual(TEXT("a nonzero view origin keeps the correct optical centre"),
		FRobotPartLock::NearestInView(SplitParts, FIntRect(960, 0, 1920, 1080), .22f), FName(TEXT("torso")));
	TestTrue(TEXT("a candidate in the camera bar cannot become a target"),
		FRobotPartLock::NearestInView({{TEXT("cockpit"), FVector2D(960, 50), FVector::ZeroVector}}, FIntRect(0, 140, 1920, 940), 1.f).IsNone());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotPartLockGestureTest, "RobotDuel.PartLock.GestureAndVisibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotPartLockGestureTest::RunTest(const FString&)
{
	FRobotPartLockState State;
	FVector2D Direction;
	for (int32 I = 0; I < 120; ++I)
		TestFalse(TEXT("ordinary alternating mouse jitter never changes parts"), FRobotPartLock::ConsumeGesture(
			State, FVector2D((I % 2) ? 1. : -1., (I % 2) ? -.5 : .5), 1.f / 60.f, Direction));
	TestTrue(TEXT("a deliberate upward gesture triggers once"),
		FRobotPartLock::ConsumeGesture(State, FVector2D(0, -40), 1.f / 60.f, Direction));
	TestTrue(TEXT("gesture retains screen direction"), Direction.Y < -.99 && FMath::Abs(Direction.X) < .01);
	TestTrue(TEXT("threshold discards excess travel rather than cascading across parts"), State.Gesture.IsNearlyZero());
	TestFalse(TEXT("a second packet in the same gesture cannot immediately jump again"),
		FRobotPartLock::ConsumeGesture(State, FVector2D(0, -400), 1.f / 60.f, Direction));
	for (int32 I = 0; I < 20; ++I) FRobotPartLock::ConsumeGesture(State, FVector2D::ZeroVector, 1.f / 60.f, Direction);
	TestTrue(TEXT("a later deliberate gesture is accepted"),
		FRobotPartLock::ConsumeGesture(State, FVector2D(40, 0), 1.f / 60.f, Direction));
	TestFalse(TEXT("visible observation does not expire"), FRobotPartLock::AdvanceVisibility(State, true, .1f, .25f));
	State.LastVisiblePoint = FVector(10, 20, 30); State.LastVisibleTorso = FVector(11, 22, 33);
	State.ObservedVelocity = FVector(3, 4, 5); State.LastObservedAt = 8.;
	TestFalse(TEXT("short occlusion retains the selected identity during grace"), FRobotPartLock::AdvanceVisibility(State, false, .1f, .25f));
	TestFalse(TEXT("no visible flag remains during grace"), State.bVisible);
	TestTrue(TEXT("velocity is cleared instead of extrapolating a hidden target"), State.ObservedVelocity.IsNearlyZero() && State.LastObservedAt < 0.);
	TestEqual(TEXT("hidden observation never overwrites the last seen point"), State.LastVisiblePoint, FVector(10, 20, 30));
	TestEqual(TEXT("hidden observation never overwrites the last seen camera anchor"), State.LastVisibleTorso, FVector(11, 22, 33));
	TestTrue(TEXT("occlusion beyond grace expires"), FRobotPartLock::AdvanceVisibility(State, false, .16f, .25f));
	TestFalse(TEXT("visible again resets the hidden age"), FRobotPartLock::AdvanceVisibility(State, true, .02f, .25f));
	TestEqual(TEXT("visibility age resets"), State.HiddenSeconds, 0.f);
	return true;
}
#endif
