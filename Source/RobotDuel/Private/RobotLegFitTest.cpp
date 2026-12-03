// Armour on a stepping leg never cuts into its own foot (RobotLegFit.h).
//
// Every frame in the data file is walked on every set of stepping legs (biped walker, reverse-knee strider, feline
// paws) through everything the game does to a leg: running, braking, turning on the spot and at speed, strafing,
// reversing, crawling, stop-and-go, a dash, a shove from a hit, mud and ice (the foot twisted round under the hull),
// and slopes up, down and across. Each frame each leg is posed as ARobotPawn::UpdateGait poses it, and every plate and
// guard on it must stay RobotLegFit::ClearCm clear of the sole. The old layout, whose lower shin plates passed through
// the foot at every step, must be caught.
#include "CoreMinimal.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotLegFit.h"
#include "RobotDuelTypes.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	bool LegFitLegs(const FString& Id, RobotLegFit::ELegs& Out)
	{
		if (Id == TEXT("walker")) { Out = RobotLegFit::ELegs::Walker; return true; }
		if (Id == TEXT("strider")) { Out = RobotLegFit::ELegs::Strider; return true; }
		if (Id == TEXT("paws")) { Out = RobotLegFit::ELegs::Paws; return true; }
		return false; // tracks and hover pods do not step
	}

	RobotLegFit::FBuild LegFitBuild(const FString& Frame, const FChassisDef& Ch, const FLegsDef& Lg, RobotLegFit::ELegs Legs)
	{
		RobotLegFit::FBuild B;
		B.Legs = Legs;
		B.bAegis = Frame == TEXT("aegis");
		B.HipM = Ch.Hip * Lg.HipMult;
		B.WidthM = Ch.Size.W; B.DepthM = Ch.Size.D;
		B.TopMs = Lg.Speed * Ch.SpeedMult; B.AccMs2 = Lg.Accel; B.TurnDegS = Lg.Turn; B.Strafe = Lg.Strafe; B.Grip = Lg.Grip;
		return B;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotLegFitBoxTest, "RobotDuel.Legs.BoxGap", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotLegFitBoxTest::RunTest(const FString&)
{
	// the measure itself: a plate 10 cm over the sole is 10 cm clear; pushed 5 cm into it, 5 cm in; tipped, it gets closer
	RobotLegFit::FShell Sole;
	Sole.LocM = FVector(0., 0., 0.1); Sole.SizeM = FVector(1., 0.6, 0.2);
	RobotLegFit::FShell Plate;
	Plate.LocM = FVector(0.3, 0., 0.4); Plate.SizeM = FVector(0.08, 0.4, 0.2);
	TestTrue(TEXT("a plate 10 cm over the sole is 10 cm clear"), FMath::IsNearlyEqual(RobotLegFit::Gap(Plate, Sole, FQuat::Identity), 10.f, 0.01f));
	Plate.LocM.Z = 0.25;
	TestTrue(TEXT("a plate 5 cm into the sole is 5 cm in"), FMath::IsNearlyEqual(RobotLegFit::Gap(Plate, Sole, FQuat::Identity), -5.f, 0.01f));
	Plate.LocM.Z = 0.4;
	const FQuat ToesUp(FRotator(20.f, 0.f, 0.f));
	TestTrue(TEXT("tipping the toes up brings the sole closer to a plate over them"), RobotLegFit::Gap(Plate, Sole, ToesUp) < 10.f);
	// a leg straight over a flat sole poses as it was built
	FQuat Lean, SoleInLeg;
	RobotLegFit::Pose(FVector::UpVector, FQuat::Identity, FQuat::Identity, Lean, SoleInLeg);
	TestTrue(TEXT("a straight leg over a flat sole: nothing turns"), Lean.Equals(FQuat::Identity, 1.e-5f) && SoleInLeg.Equals(FQuat::Identity, 1.e-5f));
	// tracks and hover pods carry no stepping-leg shells
	TArray<RobotLegFit::FShell> None;
	RobotLegFit::Shells(RobotLegFit::ELegs::Tracks, false, 2.5f, 1.f, None);
	RobotLegFit::Shells(RobotLegFit::ELegs::Hover, true, 2.5f, 1.f, None);
	TestEqual(TEXT("tracks and hover pods do not step"), None.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotLegFitTest, "RobotDuel.Legs.ArmourClearsTheFoot", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotLegFitTest::RunTest(const FString&)
{
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	TestTrue(TEXT("there are frames"), D.Chassis.Num() > 0);

	int32 Checked = 0;
	for (const auto& Legs : D.Legs)
	{
		RobotLegFit::ELegs Kind = RobotLegFit::ELegs::Walker;
		if (!LegFitLegs(Legs.Key, Kind)) continue;
		for (const auto& Frame : D.Chassis)
		{
			const RobotLegFit::FBuild B = LegFitBuild(Frame.Key, Frame.Value, Legs.Value, Kind);
			const FString Robot = Frame.Key + TEXT(" on ") + Legs.Key;

			// the tiles a leg carries are the ones the stats count (URobotDuelDataSubsystem::TileCount)
			TArray<RobotLegFit::FShell> Shells;
			RobotLegFit::Shells(Kind, B.bAegis, B.HipM, 1.f, Shells);
			int32 Tiles = 0;
			for (const RobotLegFit::FShell& Sh : Shells)
			{
				if (Sh.bTile) ++Tiles;
				TestTrue(Robot + TEXT(": ") + Sh.Name + TEXT(" lies square on the leg (a tile is not turned)"), !Sh.bTile || Sh.Rot.IsNearlyZero());
				TestTrue(Robot + TEXT(": ") + Sh.Name + TEXT(" has a size"), Sh.SizeM.X > 0. && Sh.SizeM.Y > 0. && Sh.SizeM.Z > 0.);
			}
			const int32 PerRobot = Tiles * (Kind == RobotLegFit::ELegs::Paws ? 4 : 2);
			TestEqual(Robot + TEXT(": leg tiles match the stats"), PerRobot, Kind == RobotLegFit::ELegs::Strider ? 4 : Kind == RobotLegFit::ELegs::Paws ? 8 : 10);

			const RobotLegFit::FFit Fit = RobotLegFit::Walk(B);
			TestTrue(Robot + TEXT(": the walk was walked"), Fit.Frames > 1000);
			TestTrue(Robot + FString::Printf(TEXT(": no plate or guard cuts into the foot (closest: %s, %.1f cm, in \"%s\"; the leg leaned up to %.0f deg)"),
				Fit.Shell, Fit.GapCm, Fit.Move, Fit.LeanDeg), Fit.GapCm >= RobotLegFit::ClearCm);
			++Checked;
		}
	}
	TestTrue(TEXT("every frame was walked on every set of stepping legs"), Checked == D.Chassis.Num() * 3);

	// the check would have caught the old layout: lower shin plates hung at a share of the leg's length, 30 cm up on a
	// 2.5 m leg, passed through the toes at every stride
	{
		const FChassisDef* Ch = D.Chassis.Find(TEXT("brawler"));
		const FLegsDef* Lg = D.Legs.Find(TEXT("walker"));
		if (TestTrue(TEXT("the brawler and walker legs are in the data"), Ch && Lg))
		{
			const RobotLegFit::FBuild B = LegFitBuild(TEXT("brawler"), *Ch, *Lg, RobotLegFit::ELegs::Walker);
			TArray<RobotLegFit::FShell> Old;
			RobotLegFit::FShell Front;
			Front.Name = TEXT("old shin front plate");
			Front.LocM = FVector(0.3f, 0.f, B.HipM * 0.3f); Front.SizeM = FVector(0.08f, 0.45f, B.HipM * 0.35f);
			Old.Add(Front);
			const RobotLegFit::FFit Fit = RobotLegFit::Walk(B, &Old);
			TestTrue(FString::Printf(TEXT("the old lower shin plate is caught cutting into the foot (%.1f cm)"), Fit.GapCm), Fit.GapCm < 0.f);
		}
	}
	return true;
}

#endif
