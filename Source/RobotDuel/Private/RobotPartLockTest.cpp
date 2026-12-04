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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotPartLockFlickTest, "RobotDuel.PartLock.FlickEscape",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotPartLockFlickTest::RunTest(const FString&)
{
	float Earliest = 1.f, Latest = 0.f;
	for (const int32 Hz : {30, 60, 144, 240})
	{
		const float Dt = 1.f / Hz;
		FRobotPartLockState Slow;
		FVector2D Direction;
		int32 Changes = 0;
		bool SlowBroke = false;
		for (int32 I = 0; I < Hz; ++I)
		{
			const FVector2D Motion(0., -300. * Dt);
			SlowBroke |= FRobotPartLock::ConsumeFlick(Slow, Motion, Dt);
			Changes += FRobotPartLock::ConsumeGesture(Slow, Motion, Dt, Direction) ? 1 : 0;
		}
		TestFalse(FString::Printf(TEXT("%d Hz: deliberate 300 counts/s travel preserves lock"), Hz), SlowBroke);
		TestTrue(FString::Printf(TEXT("%d Hz: that deliberate movement still produces part-selection gestures"), Hz), Changes > 0 && Direction.Y < -.99);

		FRobotPartLockState Jitter;
		bool JitterBroke = false;
		for (int32 I = 0; I < Hz; ++I)
			JitterBroke |= FRobotPartLock::ConsumeFlick(Jitter, FVector2D((I % 2) ? 8. : -8., (I % 2) ? -3. : 3.), Dt);
		TestFalse(FString::Printf(TEXT("%d Hz: small fast reversing jitter has no directional travel to escape"), Hz), JitterBroke);

		FRobotPartLockState Fast;
		Fast.Key = TEXT("armL"); Fast.bVisible = true; Fast.bWasHeld = true;
		// Identical physical trajectory at all frame rates: rest, then 2400 counts/s right.
		for (int32 I = 0; I < FMath::CeilToInt(.16f * Hz); ++I)
			FRobotPartLock::ConsumeFlick(Fast, FVector2D::ZeroVector, Dt);
		float EscapedAt = -1.f;
		for (int32 I = 0; I < FMath::CeilToInt(.12f * Hz); ++I)
			if (FRobotPartLock::ConsumeFlick(Fast, FVector2D(2400. * Dt, 0.), Dt)) { EscapedAt = (I + 1) * Dt; break; }
		TestTrue(FString::Printf(TEXT("%d Hz: the same intensive flick escapes promptly"), Hz), EscapedAt > 0.f && EscapedAt <= .08f);
		if (EscapedAt > 0.f) { Earliest = FMath::Min(Earliest, EscapedAt); Latest = FMath::Max(Latest, EscapedAt); }
		TestTrue(TEXT("escape clears selected identity and visible lead immediately"), Fast.Key.IsNone() && !Fast.bVisible && Fast.ObservedVelocity.IsZero());
		TestTrue(TEXT("the fresh-press barrier remains latched while the key is still held"), Fast.bNeedsRelease && Fast.bWasHeld);
		TestEqual(TEXT("the escape reason is explicit"), Fast.ReleaseReason, FName(TEXT("mouse_flick")));
		TestTrue(TEXT("a completed flick leaves no stale input-window motion"), Fast.FlickSamples.IsEmpty());
	}
	TestTrue(TEXT("detection of an identical trajectory differs by at most one 30 Hz input frame"), Latest - Earliest <= 1.f / 30.f + .005f);

	FRobotPartLockState Configured;
	TestFalse(TEXT("speed below a raised threshold preserves lock despite a large packet"),
		FRobotPartLock::ConsumeFlick(Configured, FVector2D(100., 0.), .05f, 3000.f, 48.f, .08f));
	TestTrue(TEXT("a subsequent intensive packet crosses the configurable speed and travel thresholds"),
		FRobotPartLock::ConsumeFlick(Configured, FVector2D(200., 0.), .02f, 3000.f, 48.f, .08f));
	return true;
}
#endif
