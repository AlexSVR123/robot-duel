#include "RobotAimZoom.h"
#include "RobotVideoSettings.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

// Settings > Zoom levels: 1 keeps the held zoom, 2 or 3 make each press of the zoom key
// step 2.5x, 4x, 6x and then return to the normal lens. rd.ZoomReview drives the same
// rules through real key states and the camera.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotAimZoomLevelsTest, "RobotDuel.Zoom.Levels",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotAimZoomLevelsTest::RunTest(const FString&)
{
	const FRobotVideo Previous = FRobotVideo::Get();
	ON_SCOPE_EXIT { FRobotVideo::Get() = Previous; };

	TestEqual(TEXT("a fresh profile keeps the single held zoom"), FRobotVideo().ZoomLevels, 1);
	TestEqual(TEXT("at most three zoom levels"), FRobotVideo::MaxZoomLevels, 3);
	for (const int32 Valid : {1, 2, 3})
		TestEqual(FString::Printf(TEXT("a saved %d is kept"), Valid), FRobotVideo::SanitizeZoomLevels(Valid), Valid);
	for (const int32 Invalid : {0, -1, 4, 99, MIN_int32, MAX_int32})
		TestEqual(FString::Printf(TEXT("a saved %d falls back to the held zoom"), Invalid), FRobotVideo::SanitizeZoomLevels(Invalid), 1);
	FRobotVideo::Get().ZoomLevels = 3;
	TestEqual(TEXT("the zoom reads the saved setting"), FRobotAimZoom::LevelCount(), 3);
	FRobotVideo::Get().ZoomLevels = 7;
	TestEqual(TEXT("the zoom never trusts an out-of-range setting"), FRobotAimZoom::LevelCount(), 1);

	TestEqual(TEXT("1 level: a press never starts a step, the key is held instead"), FRobotAimZoom::NextCycleStep(0, 1), 0);
	TestEqual(TEXT("0 levels behaves as the held zoom"), FRobotAimZoom::NextCycleStep(0, 0), 0);
	for (int32 Count = 2; Count <= FRobotVideo::MaxZoomLevels; ++Count)
	{
		int32 Step = 0;
		for (int32 Press = 1; Press <= Count; ++Press)
		{
			Step = FRobotAimZoom::NextCycleStep(Step, Count);
			TestEqual(FString::Printf(TEXT("%d levels: press %d selects level %d"), Count, Press, Press), Step, Press);
		}
		TestEqual(FString::Printf(TEXT("%d levels: the press after the last level returns to normal"), Count),
			FRobotAimZoom::NextCycleStep(Step, Count), 0);
	}
	TestEqual(TEXT("a step beyond the levels returns to normal"), FRobotAimZoom::NextCycleStep(5, 3), 0);
	TestEqual(TEXT("a negative step returns to normal"), FRobotAimZoom::NextCycleStep(-1, 3), 0);
	TestEqual(TEXT("more than three levels cycle as three"), FRobotAimZoom::NextCycleStep(3, 7), 0);

	TestEqual(TEXT("the normal lens is 1x"), FRobotAimZoom::CycleMagnification(0), 1.f);
	TestEqual(TEXT("level 1 is the held zoom's default 2.5x"), FRobotAimZoom::CycleMagnification(1), 2.5f);
	TestEqual(TEXT("level 2 is 4x"), FRobotAimZoom::CycleMagnification(2), 4.f);
	TestEqual(TEXT("level 3 is the held zoom's maximum 6x"), FRobotAimZoom::CycleMagnification(3), 6.f);
	TestEqual(TEXT("a step beyond the levels stays at 6x"), FRobotAimZoom::CycleMagnification(9), 6.f);

	const int32 Row = int32(ERobotVideoRow::ZoomLevels);
	TestTrue(TEXT("Zoom levels is on the main settings page with the controls"),
		Row >= int32(ERobotVideoRow::UiSize) && Row < FRobotVideo::MainRowCount());
	TestEqual(TEXT("Zoom levels is not an auto aim page row"), FRobotVideo::AimRowOf(ERobotVideoRow::ZoomLevels), int32(INDEX_NONE));
	TestEqual(TEXT("the row is named"), FRobotVideo::RowName(ERobotVideoRow::ZoomLevels), FString(TEXT("Zoom levels")));
	TestFalse(TEXT("the row explains the levels"), FRobotVideo::RowHint(ERobotVideoRow::ZoomLevels).IsEmpty());
	const TCHAR* Values[] = {TEXT("1 (hold)"), TEXT("2 (2.5x, 4x)"), TEXT("3 (2.5x, 4x, 6x)")};
	for (int32 Count = 1; Count <= FRobotVideo::MaxZoomLevels; ++Count)
	{
		FRobotVideo::Get().ZoomLevels = Count;
		TestEqual(FString::Printf(TEXT("the row shows %d levels with their lenses"), Count),
			FRobotVideo::RowValue(ERobotVideoRow::ZoomLevels), FString(Values[Count - 1]));
	}
	return true;
}
#endif
