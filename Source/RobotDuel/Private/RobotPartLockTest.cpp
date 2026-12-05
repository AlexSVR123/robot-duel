#include "RobotPartLock.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include <limits>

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
	const TArray<FVector2D> Targets = {{100, 300}, {400, 400}, {700, 200}, {900, 400}, {400, 450}};
	TestEqual(TEXT("left chooses the closest horizontal neighbour, even when it is not closest to the crosshair"),
		FRobotPartLock::DirectionalTarget(Targets, FVector2D(750, 400), -1), 2);
	TestEqual(TEXT("a repeated left cycle advances farther from the newly selected robot"),
		FRobotPartLock::DirectionalTarget(Targets, Targets[2], -1), 1);
	TestEqual(TEXT("a further left cycle continues toward the viewport edge"),
		FRobotPartLock::DirectionalTarget(Targets, Targets[1], -1), 0);
	TestEqual(TEXT("left at the edge does not wrap to the right"),
		FRobotPartLock::DirectionalTarget(Targets, Targets[0], -1), INDEX_NONE);
	TestEqual(TEXT("right at the edge does not wrap to the left"),
		FRobotPartLock::DirectionalTarget(Targets, Targets[3], 1), INDEX_NONE);
	TestEqual(TEXT("targets on the same horizontal coordinate are not a side neighbour"),
		FRobotPartLock::DirectionalTarget({{400, 700}}, FVector2D(400, 400), 1), INDEX_NONE);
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotPartLockActivationTest, "RobotDuel.PartLock.Activation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotPartLockActivationTest::RunTest(const FString&)
{
	for (const int32 Hz : {30, 60, 144, 240})
	{
		const float Dt = 1.f / Hz;
		FRobotPartLockState Idle;
		int32 Attempts = 0;
		for (int32 I = 0; I < Hz; ++I)
		{
			const bool Due = FRobotPartLock::AdvanceAutomatic(Idle, FVector2D::ZeroVector, Dt, false);
			if (I == 0) TestTrue(TEXT("initial eligible automatic frame can acquire immediately"), Due);
			Attempts += Due ? 1 : 0;
		}
		TestTrue(FString::Printf(TEXT("%d Hz: empty-space searches stay around 10 Hz, not render-frame rate"), Hz), Attempts >= 9 && Attempts <= 11);
		for (int32 I = 0; I < Hz; ++I)
			TestFalse(TEXT("a tracked robot is retained instead of scanning for a nearer enemy"),
				FRobotPartLock::AdvanceAutomatic(Idle, FVector2D::ZeroVector, Dt, true));

		FRobotPartLockState Escape;
		Escape.Key = TEXT("torso"); Escape.bVisible = true;
		TestTrue(TEXT("the actual flick path inhibits automatic reacquisition"),
			FRobotPartLock::ConsumeFlick(Escape, FVector2D(180, 0), 1.f / 60.f));
		TestTrue(TEXT("automatic escape has a quiet-input requirement"), Escape.bAutoNeedsQuiet);
		FRobotPartLock::InhibitAutomatic(Escape); // deterministic default delay, independent of a user's console override
		for (int32 I = 0; I < FMath::CeilToInt(.5f * Hz); ++I)
			TestFalse(TEXT("turning cannot instantly regrab, even after the delay expires"),
				FRobotPartLock::AdvanceAutomatic(Escape, FVector2D(300. * Dt, 0), Dt, false));
		bool Rearmed = false;
		float QuietAt = 0.f;
		for (int32 I = 0; I < FMath::CeilToInt(.2f * Hz); ++I)
			if (FRobotPartLock::AdvanceAutomatic(Escape, FVector2D::ZeroVector, Dt, false))
			{
				Rearmed = true; QuietAt = (I + 1) * Dt; break;
			}
		TestTrue(FString::Printf(TEXT("%d Hz: quiet input rearms after the configured real-time interval"), Hz),
			Rearmed && QuietAt >= .119f && QuietAt <= .12f + Dt + .001f);
		for (int32 I = 0; I < FMath::CeilToInt(.3f * Hz); ++I)
			TestFalse(TEXT("a failed search still requires quiet if the player starts turning again"),
				FRobotPartLock::AdvanceAutomatic(Escape, FVector2D(300. * Dt, 0), Dt, false));

		FRobotPartLockState Delay;
		FRobotPartLock::InhibitAutomatic(Delay);
		bool TooEarly = false, AfterDelay = false;
		for (int32 I = 0; I < FMath::CeilToInt(.45f * Hz); ++I)
		{
			const bool Due = FRobotPartLock::AdvanceAutomatic(Delay, FVector2D::ZeroVector, Dt, false);
			if ((I + 1) * Dt < .349f) TooEarly |= Due;
			else AfterDelay |= Due;
		}
		TestFalse(TEXT("quiet alone cannot bypass the minimum post-reset delay"), TooEarly);
		TestTrue(TEXT("a settled camera can acquire again after handover"), AfterDelay);
	}
	FRobotPartLockState Hold;
	TestTrue(TEXT("hold mode allows the first physical press"), FRobotPartLock::HoldAcquisitionAllowed(Hold, true, false));
	TestFalse(TEXT("hold mode does not scan repeatedly while the key remains down"), FRobotPartLock::HoldAcquisitionAllowed(Hold, true, true));
	Hold.bNeedsRelease = true;
	TestFalse(TEXT("a lost or flicked held lock keeps its fresh-press barrier"), FRobotPartLock::HoldAcquisitionAllowed(Hold, true, false));
	Hold.bNeedsRelease = false;
	TestFalse(TEXT("hold mode never acquires without its activation key"), FRobotPartLock::HoldAcquisitionAllowed(Hold, false, false));
	TestTrue(TEXT("a release followed by a fresh press restores hold acquisition"), FRobotPartLock::HoldAcquisitionAllowed(Hold, true, false));
	FRobotPartLock::InhibitAutomatic(Hold);
	TestFalse(TEXT("a window-resume hitch does not count as observed quiet input"),
		FRobotPartLock::AdvanceAutomatic(Hold, FVector2D::ZeroVector, 2.f, false));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotPartLockGestureTimingTest, "RobotDuel.PartLock.GestureTiming",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotPartLockGestureTimingTest::RunTest(const FString&)
{
	TestEqual(TEXT("default part-switch sensitivity needs 16 raw counts"), FRobotPartLock::GestureThreshold(1.f), 16.f);
	TestEqual(TEXT("twice the sensitivity halves deliberate travel"), FRobotPartLock::GestureThreshold(2.f), 8.f);
	TestEqual(TEXT("minimum sensitivity is clamped"), FRobotPartLock::GestureThreshold(-1.f), 32.f);
	TestEqual(TEXT("an explicit console threshold overrides the saved sensitivity"), FRobotPartLock::GestureThreshold(2.f, 28.f), 28.f);
	TestEqual(TEXT("an invalid sensitivity safely falls back to default"),
		FRobotPartLock::GestureThreshold(std::numeric_limits<float>::quiet_NaN()), 16.f);
	for (const int32 Hz : {30, 60, 144})
	{
		const float RealDt = 1.f / Hz;
		FRobotPartLockState State;
		FVector2D Direction;
		float First = -1.f, Last = -1.f;
		int32 Switches = 0;
		for (int32 I = 0; I < Hz; ++I)
			if (FRobotPartLock::ConsumeGesture(State, FVector2D(0, -300. * RealDt), RealDt, Direction))
			{
				const float Now = (I + 1) * RealDt;
				if (First < 0.f) First = Now;
				if (Last >= 0.f) TestTrue(TEXT("one deliberate gesture cannot cascade inside the real-time repeat delay"), Now - Last >= .099f);
				Last = Now; ++Switches;
			}
		TestTrue(FString::Printf(TEXT("%d Hz: moderate input switches promptly without a large physical drag"), Hz),
			First >= 16.f / 300.f - .001f && First <= 16.f / 300.f + RealDt + .001f && Switches >= 5);
	}
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotPartLockZoomAndSidesTest, "RobotDuel.PartLock.ZoomAndSides",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotPartLockZoomAndSidesTest::RunTest(const FString&)
{
	// The engine reports mouse counts multiplied by the camera field of view. The scale
	// undoes that, so one hand movement is the same gesture at every zoom level.
	TestEqual(TEXT("the unzoomed chase camera is the reference"), FRobotPartLock::GestureInputScale(true, 70.f), 1.f);
	for (const float Fov : {100.f, 70.f, 46.f, 31.3f, 13.3f})
		TestTrue(FString::Printf(TEXT("%.1f degrees: reported travel times the scale equals unzoomed travel"), Fov),
			FMath::IsNearlyEqual(Fov * FRobotPartLock::GestureInputScale(true, Fov), 70.f, .001f));
	TestEqual(TEXT("with the engine's field-of-view scaling off there is nothing to undo"), FRobotPartLock::GestureInputScale(false, 20.f), 1.f);
	TestEqual(TEXT("an unusable field of view leaves the input alone"), FRobotPartLock::GestureInputScale(true, 0.f), 1.f);
	TestEqual(TEXT("an invalid field of view leaves the input alone"),
		FRobotPartLock::GestureInputScale(true, std::numeric_limits<float>::quiet_NaN()), 1.f);
	TestEqual(TEXT("an extreme zoom is bounded"), FRobotPartLock::GestureInputScale(true, 1.f), 40.f);

	// A robot facing the player has its own left arm on the right of the screen.
	TArray<FRobotPartLockCandidate> Facing = {
		{TEXT("torso"), FVector2D(500, 400), FVector::ZeroVector},
		{TEXT("armL"), FVector2D(610, 380), FVector::ZeroVector},
		{TEXT("armR"), FVector2D(390, 380), FVector::ZeroVector},
		{TEXT("legL"), FVector2D(600, 540), FVector::ZeroVector},
		{TEXT("legR"), FVector2D(400, 540), FVector::ZeroVector}
	};
	TestEqual(TEXT("facing: the left key takes the arm on the left of the screen"),
		FRobotPartLock::SidePart(Facing, false, -1), FName(TEXT("armR")));
	TestEqual(TEXT("facing: the right key takes the arm on the right of the screen"),
		FRobotPartLock::SidePart(Facing, false, 1), FName(TEXT("armL")));
	TestEqual(TEXT("facing: the left key takes the leg on the left of the screen"),
		FRobotPartLock::SidePart(Facing, true, -1), FName(TEXT("legR")));
	TestEqual(TEXT("facing: the right key takes the leg on the right of the screen"),
		FRobotPartLock::SidePart(Facing, true, 1), FName(TEXT("legL")));
	for (auto& Part : Facing) Part.Screen.X = 1000. - Part.Screen.X;
	TestEqual(TEXT("from behind: the left key takes the robot's own left arm"),
		FRobotPartLock::SidePart(Facing, false, -1), FName(TEXT("armL")));
	TestEqual(TEXT("from behind: the right key takes the robot's own right leg"),
		FRobotPartLock::SidePart(Facing, true, 1), FName(TEXT("legR")));
	TestTrue(TEXT("no side asked for selects nothing"), FRobotPartLock::SidePart(Facing, false, 0).IsNone());
	Facing.RemoveAll([](const auto& P) { return P.Key == TEXT("armL"); });
	TestEqual(TEXT("the only visible arm answers the left key"), FRobotPartLock::SidePart(Facing, false, -1), FName(TEXT("armR")));
	TestEqual(TEXT("the only visible arm answers the right key"), FRobotPartLock::SidePart(Facing, false, 1), FName(TEXT("armR")));
	Facing.RemoveAll([](const auto& P) { return P.Key == TEXT("armR"); });
	TestTrue(TEXT("with no arm in view an arm key selects nothing"), FRobotPartLock::SidePart(Facing, false, 1).IsNone());
	TestEqual(TEXT("the legs are still selectable"), FRobotPartLock::SidePart(Facing, true, -1), FName(TEXT("legL")));
	const TArray<FRobotPartLockCandidate> EdgeOn = {
		{TEXT("armL"), FVector2D(500.2, 380), FVector::ZeroVector},
		{TEXT("armR"), FVector2D(500.6, 380), FVector::ZeroVector}
	};
	TestEqual(TEXT("edge-on, the robot's own sides decide"), FRobotPartLock::SidePart(EdgeOn, false, -1), FName(TEXT("armL")));
	TestEqual(TEXT("edge-on, the right key takes the robot's own right arm"), FRobotPartLock::SidePart(EdgeOn, false, 1), FName(TEXT("armR")));

	// When the selected part is hidden or destroyed the lock stays on the robot.
	TArray<FRobotPartLockCandidate> Visible = {
		{TEXT("cockpit"), FVector2D(500, 320), FVector::ZeroVector},
		{TEXT("armL"), FVector2D(610, 380), FVector::ZeroVector},
		{TEXT("legR"), FVector2D(400, 540), FVector::ZeroVector},
		{TEXT("w_armL"), FVector2D(600, 400), FVector::ZeroVector}
	};
	TestEqual(TEXT("without the core in view the nearest visible part takes over, never a gun"),
		FRobotPartLock::FallbackPart(Visible, FVector2D(600, 400)), FName(TEXT("armL")));
	TestEqual(TEXT("nearest is measured from where the lost part was last seen"),
		FRobotPartLock::FallbackPart(Visible, FVector2D(420, 520)), FName(TEXT("legR")));
	Visible.Add({TEXT("torso"), FVector2D(500, 400), FVector::ZeroVector});
	TestEqual(TEXT("a visible core is the neutral place to wait"),
		FRobotPartLock::FallbackPart(Visible, FVector2D(600, 400)), FName(TEXT("torso")));
	TestTrue(TEXT("nothing in view means no fallback, so the lock is released"),
		FRobotPartLock::FallbackPart({}, FVector2D(600, 400)).IsNone());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotPartLockSweepTest, "RobotDuel.PartLock.SweepEscape",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotPartLockSweepTest::RunTest(const FString&)
{
	float Earliest = 1.f, Latest = 0.f;
	for (const int32 Hz : {30, 60, 144, 240})
	{
		const float Dt = 1.f / Hz;
		// 300 counts/s is a quarter of the flick speed, so only its length can hand the view back:
		// five default gestures, 80 counts, after about 0.27 s.
		FRobotPartLockState Long;
		Long.Key = TEXT("torso"); Long.bVisible = true; Long.bWasHeld = true;
		bool Flicked = false;
		float LeftAt = -1.f;
		for (int32 I = 0; I < Hz && LeftAt < 0.f; ++I)
		{
			const FVector2D Motion(300. * Dt, 0.);
			Flicked |= FRobotPartLock::ConsumeFlick(Long, Motion, Dt);
			if (!Flicked && FRobotPartLock::ConsumeSweep(Long, Motion, Dt)) LeftAt = (I + 1) * Dt;
		}
		TestFalse(FString::Printf(TEXT("%d Hz: an unhurried movement is not a flick"), Hz), Flicked);
		TestTrue(FString::Printf(TEXT("%d Hz: a long unhurried movement hands the view back after five gestures of travel"), Hz),
			LeftAt >= 80.f / 300.f - .002f && LeftAt <= 80.f / 300.f + Dt + .002f);
		if (LeftAt > 0.f) { Earliest = FMath::Min(Earliest, LeftAt); Latest = FMath::Max(Latest, LeftAt); }
		TestTrue(TEXT("a sweep clears the selection and its input window"), Long.Key.IsNone() && !Long.bVisible && Long.SweepSamples.IsEmpty());
		TestTrue(TEXT("a sweep keeps the fresh-press barrier, like a flick"), Long.bNeedsRelease && Long.bWasHeld && Long.bAutoNeedsQuiet);
		TestEqual(TEXT("the sweep reason is explicit"), Long.ReleaseReason, FName(TEXT("mouse_sweep")));

		// Three separate gestures, each well past the 16-count threshold, with a pause between.
		FRobotPartLockState Steps;
		bool StepsLeft = false;
		for (int32 Gesture = 0; Gesture < 3; ++Gesture)
		{
			for (int32 I = 0; I < FMath::CeilToInt(.1f * Hz); ++I) StepsLeft |= FRobotPartLock::ConsumeSweep(Steps, FVector2D(0., -240. * Dt), Dt);
			for (int32 I = 0; I < FMath::CeilToInt(.3f * Hz); ++I) StepsLeft |= FRobotPartLock::ConsumeSweep(Steps, FVector2D::ZeroVector, Dt);
		}
		TestFalse(FString::Printf(TEXT("%d Hz: separate part-switch gestures keep the lock"), Hz), StepsLeft);

		FRobotPartLockState Drift;
		bool DriftLeft = false;
		for (int32 I = 0; I < 2 * Hz; ++I) DriftLeft |= FRobotPartLock::ConsumeSweep(Drift, FVector2D(100. * Dt, 0.), Dt);
		TestFalse(FString::Printf(TEXT("%d Hz: a slow drift never adds up inside the window"), Hz), DriftLeft);

		FRobotPartLockState Jitter;
		bool JitterLeft = false;
		for (int32 I = 0; I < Hz; ++I)
			JitterLeft |= FRobotPartLock::ConsumeSweep(Jitter, FVector2D((I % 2) ? 8. : -8., (I % 2) ? -3. : 3.), Dt);
		TestFalse(FString::Printf(TEXT("%d Hz: reversing jitter has no travel"), Hz), JitterLeft);

		// Out and straight back: 60 counts each way inside the window. Net travel never reaches 80.
		FRobotPartLockState Reverse;
		bool ReverseLeft = false;
		for (int32 I = 0; I < FMath::CeilToInt(.15f * Hz); ++I) ReverseLeft |= FRobotPartLock::ConsumeSweep(Reverse, FVector2D(400. * Dt, 0.), Dt);
		for (int32 I = 0; I < FMath::CeilToInt(.15f * Hz); ++I) ReverseLeft |= FRobotPartLock::ConsumeSweep(Reverse, FVector2D(-400. * Dt, 0.), Dt);
		TestFalse(FString::Printf(TEXT("%d Hz: a reversed gesture cancels itself"), Hz), ReverseLeft);

		// A key that found no enemy keeps looking while it is held, about ten times a second.
		FRobotPartLockState Empty;
		Empty.bWasHeld = true; Empty.bNeedsRelease = true; Empty.ReleaseReason = TEXT("no_visible_target");
		Empty.AutoRetrySeconds = .1f;
		int32 Attempts = 0;
		for (int32 I = 0; I < Hz; ++I) Attempts += FRobotPartLock::HoldRetryDue(Empty, true, true, Dt) ? 1 : 0;
		TestTrue(FString::Printf(TEXT("%d Hz: a held key that found nothing retries about ten times a second"), Hz), Attempts >= 8 && Attempts <= 11);
	}
	TestTrue(TEXT("an identical sweep is detected within one 30 Hz input frame at every frame rate"), Latest - Earliest <= 1.f / 30.f + .005f);

	FRobotPartLockState Wide;
	bool WideLeft = false;
	for (int32 I = 0; I < 60; ++I) WideLeft |= FRobotPartLock::ConsumeSweep(Wide, FVector2D(5., 0.), 1.f / 60.f, 140.f, .35f);
	TestFalse(TEXT("a longer configured travel is not reached by the same movement"), WideLeft);
	FRobotPartLockState Off;
	TestFalse(TEXT("zero travel disables the sweep"), FRobotPartLock::ConsumeSweep(Off, FVector2D(500., 0.), 1.f / 60.f, 0.f, .35f));
	TestTrue(TEXT("a disabled sweep keeps no input"), Off.SweepSamples.IsEmpty());
	FRobotPartLockState Bad;
	FRobotPartLock::ConsumeSweep(Bad, FVector2D(30., 0.), 1.f / 60.f);
	TestFalse(TEXT("an invalid time step is ignored"),
		FRobotPartLock::ConsumeSweep(Bad, FVector2D(500., 0.), std::numeric_limits<float>::quiet_NaN()));
	TestTrue(TEXT("an invalid time step clears the window"), Bad.SweepSamples.IsEmpty());

	FRobotPartLockState Held;
	Held.bWasHeld = true; Held.bNeedsRelease = true;
	for (const TCHAR* Reason : {TEXT("mouse_flick"), TEXT("mouse_sweep"), TEXT("visibility_lost"), TEXT("part_destroyed"), TEXT("free_look")})
	{
		Held.ReleaseReason = FName(Reason); Held.AutoRetrySeconds = 0.f;
		TestFalse(FString::Printf(TEXT("%s keeps its fresh-press barrier while the key stays down"), Reason),
			FRobotPartLock::HoldRetryDue(Held, true, true, 1.f / 60.f));
	}
	Held.ReleaseReason = TEXT("no_visible_target");
	TestFalse(TEXT("a released key never retries"), FRobotPartLock::HoldRetryDue(Held, false, true, 1.f / 60.f));
	TestFalse(TEXT("the press frame itself belongs to the first search"), FRobotPartLock::HoldRetryDue(Held, true, false, 1.f / 60.f));
	TestFalse(TEXT("an invalid time step never retries"),
		FRobotPartLock::HoldRetryDue(Held, true, true, std::numeric_limits<float>::quiet_NaN()));
	TestTrue(TEXT("an empty first search retries while the key stays down"), FRobotPartLock::HoldRetryDue(Held, true, true, 1.f / 60.f));
	TestFalse(TEXT("retries are spaced out in real time"), FRobotPartLock::HoldRetryDue(Held, true, true, 1.f / 60.f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotPartLockEdgeReleaseTest, "RobotDuel.PartLock.EdgeAndRelease",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotPartLockEdgeReleaseTest::RunTest(const FString&)
{
	const float NaN = std::numeric_limits<float>::quiet_NaN();
	TestEqual(TEXT("default release sensitivity keeps the tuned thresholds"), FRobotPartLock::ReleaseScale(1.f), 1.f);
	TestEqual(TEXT("the highest release sensitivity halves every threshold for leaving"), FRobotPartLock::ReleaseScale(2.f), 2.f);
	TestEqual(TEXT("release sensitivity is clamped above"), FRobotPartLock::ReleaseScale(5.f), 2.f);
	TestEqual(TEXT("release sensitivity is clamped below"), FRobotPartLock::ReleaseScale(.1f), .5f);
	TestEqual(TEXT("an invalid release sensitivity means the default"), FRobotPartLock::ReleaseScale(NaN), 1.f);
	TestEqual(TEXT("default lock-on radius keeps the tuned radii"), FRobotPartLock::RadiusScale(1.f), 1.f);
	TestEqual(TEXT("the widest lock-on radius triples them"), FRobotPartLock::RadiusScale(3.f), 3.f);
	TestEqual(TEXT("lock-on radius is clamped above"), FRobotPartLock::RadiusScale(10.f), 3.f);
	TestEqual(TEXT("lock-on radius is clamped below"), FRobotPartLock::RadiusScale(0.f), .5f);
	TestEqual(TEXT("an invalid lock-on radius means the default"), FRobotPartLock::RadiusScale(NaN), 1.f);
	TestEqual(TEXT("two pushes past the edge leave by default"), FRobotPartLock::EdgeSteps(2, 1.f), 2);
	TestEqual(TEXT("the highest release sensitivity leaves on the first push"), FRobotPartLock::EdgeSteps(2, 2.f), 1);
	TestEqual(TEXT("the lowest release sensitivity needs twice the pushes"), FRobotPartLock::EdgeSteps(2, .5f), 4);
	TestEqual(TEXT("an invalid release sensitivity keeps the console count"), FRobotPartLock::EdgeSteps(2, NaN), 2);
	TestEqual(TEXT("zero turns edge release off at every sensitivity"), FRobotPartLock::EdgeSteps(0, 2.f), 0);
	TestEqual(TEXT("a negative count turns edge release off"), FRobotPartLock::EdgeSteps(-3, 1.f), 0);
	TestEqual(TEXT("a single push never rounds down to off"), FRobotPartLock::EdgeSteps(1, 2.f), 1);
	TestEqual(TEXT("a huge console count is bounded"), FRobotPartLock::EdgeSteps(1000, .5f), 40);

	{
		FRobotPartLockState S;
		S.Key = TEXT("armR"); S.bVisible = true; S.bWasHeld = true;
		TestFalse(TEXT("one push past the edge keeps the lock"), FRobotPartLock::ConsumeEdge(S, FVector2D(1, 0), 10.));
		TestEqual(TEXT("the push is counted"), S.EdgePushes, 1);
		TestTrue(TEXT("a second push the same way leaves"), FRobotPartLock::ConsumeEdge(S, FVector2D(1, .2), 10.4));
		TestTrue(TEXT("leaving clears the selection"), S.Key.IsNone() && !S.bVisible);
		TestEqual(TEXT("the edge reason is explicit"), S.ReleaseReason, FName(TEXT("mouse_edge")));
		TestTrue(TEXT("leaving keeps the fresh-press barrier and asks Always mode for quiet hands"), S.bNeedsRelease && S.bWasHeld && S.bAutoNeedsQuiet);
		TestEqual(TEXT("the count starts over after leaving"), S.EdgePushes, 0);
	}
	{
		FRobotPartLockState S;
		S.Key = TEXT("armR");
		TestFalse(TEXT("right"), FRobotPartLock::ConsumeEdge(S, FVector2D(1, 0), 1.));
		TestFalse(TEXT("then left is a new count, not a second push"), FRobotPartLock::ConsumeEdge(S, FVector2D(-1, 0), 1.2));
		TestFalse(TEXT("then down is a new count again"), FRobotPartLock::ConsumeEdge(S, FVector2D(0, 1), 1.4));
		TestEqual(TEXT("nudges on different sides never add up"), S.EdgePushes, 1);
		TestTrue(TEXT("down again within the window leaves"), FRobotPartLock::ConsumeEdge(S, FVector2D(.6, .8), 1.6));
	}
	{
		FRobotPartLockState S;
		S.Key = TEXT("cockpit");
		TestFalse(TEXT("up"), FRobotPartLock::ConsumeEdge(S, FVector2D(0, -1), 5.));
		TestFalse(TEXT("a push more than a second later starts over"), FRobotPartLock::ConsumeEdge(S, FVector2D(0, -1), 6.5));
		TestFalse(TEXT("a clock that went back starts over"), FRobotPartLock::ConsumeEdge(S, FVector2D(0, -1), 6.));
		TestTrue(TEXT("a wider console window joins pushes farther apart"), FRobotPartLock::ConsumeEdge(S, FVector2D(0, -1), 7.5, 2, 2.f));
	}
	{
		FRobotPartLockState S;
		S.Key = TEXT("legL");
		TestTrue(TEXT("one step leaves on the first push"), FRobotPartLock::ConsumeEdge(S, FVector2D(-1, 0), 1., 1));
		S.Key = TEXT("legL");
		TestFalse(TEXT("zero steps never leaves"), FRobotPartLock::ConsumeEdge(S, FVector2D(-1, 0), 2., 0));
		TestFalse(TEXT("zero steps keeps no count"), FRobotPartLock::ConsumeEdge(S, FVector2D(-1, 0), 2.1, 0) || S.EdgePushes != 0);
		FRobotPartLock::ConsumeEdge(S, FVector2D(-1, 0), 3.);
		TestFalse(TEXT("an invalid direction is ignored"), FRobotPartLock::ConsumeEdge(S, FVector2D(NaN, 0), 3.1));
		TestEqual(TEXT("an invalid direction clears the count"), S.EdgePushes, 0);
		FRobotPartLock::ConsumeEdge(S, FVector2D(-1, 0), 4.);
		TestFalse(TEXT("an invalid time is ignored"), FRobotPartLock::ConsumeEdge(S, FVector2D(-1, 0), double(NaN)));
		TestFalse(TEXT("a zero direction is ignored"), FRobotPartLock::ConsumeEdge(S, FVector2D::ZeroVector, 4.1));
		TestEqual(TEXT("the selection survived every ignored push"), S.Key, FName(TEXT("legL")));
	}

	// The reported problem: a slow, steady turn while locked. It is far below flick and sweep speed,
	// so before the edge rule it switched to the outer part and then stayed there for as long as the
	// hand kept moving. Same physical movement at every frame rate, in gesture units per second.
	const TArray<FRobotPartLockCandidate> Parts = {
		{TEXT("torso"), FVector2D(500, 400), FVector::ZeroVector},
		{TEXT("cockpit"), FVector2D(500, 320), FVector::ZeroVector},
		{TEXT("armL"), FVector2D(390, 380), FVector::ZeroVector},
		{TEXT("armR"), FVector2D(610, 380), FVector::ZeroVector},
		{TEXT("legL"), FVector2D(400, 540), FVector::ZeroVector},
		{TEXT("legR"), FVector2D(600, 540), FVector::ZeroVector}
	};
	struct FEdgeTurnCase { FVector2D Velocity; FName Start; int32 Switches; float Sensitivity; };
	const FEdgeTurnCase Turns[] = {
		{FVector2D(60, 0), TEXT("torso"), 1, 1.f},   // core, right arm, then past it
		{FVector2D(0, -60), TEXT("legL"), 2, 1.f},   // leg, core, cabin, then above it
		{FVector2D(60, 0), TEXT("torso"), 1, .5f},   // the firmest setting needs four pushes
		{FVector2D(60, 0), TEXT("torso"), 1, 2.f}    // the lightest leaves on the first
	};
	for (const FEdgeTurnCase& Turn : Turns)
		for (const int32 Hz : {30, 60, 144, 240})
		{
			const float Dt = 1.f / Hz;
			const int32 Pushes = FRobotPartLock::EdgeSteps(2, Turn.Sensitivity);
			FRobotPartLockState S;
			S.Key = Turn.Start; S.bVisible = true; S.bWasHeld = true;
			FVector2D Direction;
			int32 Switches = 0;
			bool Fast = false;
			float LeftAt = -1.f;
			for (int32 I = 0; I < 4 * Hz && LeftAt < 0.f; ++I)
			{
				const double Now = (I + 1) * double(Dt);
				const FVector2D Motion = Turn.Velocity * Dt;
				const float Leave = FRobotPartLock::ReleaseScale(Turn.Sensitivity);
				Fast |= FRobotPartLock::ConsumeFlick(S, Motion, Dt, 1200.f / Leave, 48.f / Leave)
					|| FRobotPartLock::ConsumeSweep(S, Motion, Dt, 80.f / Leave);
				if (Fast) break;
				if (!FRobotPartLock::ConsumeGesture(S, Motion, Dt, Direction)) continue;
				const FName Next = FRobotPartLock::Neighbour(Parts, S.Key, Direction);
				if (!Next.IsNone()) { S.Key = Next; S.EdgePushes = 0; S.LastEdgeAt = -1.; ++Switches; }
				else if (FRobotPartLock::ConsumeEdge(S, Direction, Now, Pushes)) LeftAt = float(Now);
			}
			const FString Case = FString::Printf(TEXT("%d Hz, %s at %.0f, sensitivity %.1f"), Hz, *Turn.Start.ToString(),
				Turn.Velocity.Size(), Turn.Sensitivity);
			TestFalse(Case + TEXT(": a slow turn is neither a flick nor a sweep"), Fast);
			TestEqual(*(Case + TEXT(": it still steps across the robot first")), Switches, Turn.Switches);
			// Each gesture is 16 units of travel. The 0.1 s repeat delay after a gesture drops the movement
			// of whole input frames, so up to one frame less of it at a low frame rate.
			const int32 Gestures = Turn.Switches + Pushes;
			const float Travel = Gestures * 16.f / 60.f;
			const float Soonest = Travel + (Gestures - 1) * (.1f - Dt) - .005f;
			const float Latest = Travel + (Gestures - 1) * .1f + Gestures * Dt + .005f;
			TestTrue(Case + FString::Printf(TEXT(": then leaves past the edge (%.3f s, expected %.3f to %.3f s)"), LeftAt, Soonest, Latest),
				LeftAt >= Soonest && LeftAt <= Latest);
			TestEqual(*(Case + TEXT(": the edge reason is explicit")), S.ReleaseReason, FName(TEXT("mouse_edge")));
		}
	return true;
}
#endif
