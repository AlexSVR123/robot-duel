// A stepping leg keeps out of its own foot and out of the hull (RobotLegFit.h).
//
// Every frame in the data file is walked on every set of stepping legs (biped walker, reverse-knee strider, feline
// paws) through everything the game does to a leg: running, braking, turning on the spot and at speed, strafing,
// reversing, crawling, stop-and-go, a dash, a shove from a hit, mud and ice (the foot twisted round under the hull),
// and slopes up, down and across. Each frame each leg is posed as ARobotPawn::UpdateGait poses it, a shin on the foot
// and a thigh folded at the knee up to the hip, and:
// - every plate and guard on it stays RobotLegFit::ClearCm clear of the sole (ArmourClearsTheFoot), and of the plates
//   across the knee;
// - the top of the leg stays on its hip, and nothing on the leg rises above the hip further than the hull leaves room
//   for, RobotLegFit::HipRoomM (HipStaysOutOfTheHull).
// The old shin plates, which passed through the foot at every step, and the old stiff leg, which ran up into the hull
// by up to a metre and a half, must both be caught.
// Kneel: every frame on walker legs goes down on both knees (RobotLegFit::Kneel) and the same checks hold at every
// step of the way down, with nothing on the leg in the ground and the toe on it.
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
	const float HipCm = 250.f;
	RobotLegFit::FKnee Knee;
	Knee.AtM = 1.25f;
	const RobotLegFit::FPose Straight = RobotLegFit::Pose(FVector(0., 0., HipCm), HipCm, Knee, FQuat::Identity, FQuat::Identity);
	TestTrue(TEXT("a straight leg over a flat sole: nothing turns"), Straight.Shin.Equals(FQuat::Identity, 1.e-5f) && Straight.Thigh.Equals(FQuat::Identity, 1.e-5f)
		&& Straight.Sole.Equals(FQuat::Identity, 1.e-5f) && Straight.BendDeg < 0.01f && Straight.HipGapCm < 0.01f);
	// the body rides 60 cm lower over a foot ahead of the hip: the knee folds, forward of the leg, and the top of the
	// thigh stays on the hip; a hock folds the other way
	const FVector Low(-40., 0., HipCm - 60.);
	const RobotLegFit::FPose Bent = RobotLegFit::Pose(Low, HipCm, Knee, FQuat::Identity, FQuat::Identity);
	const FVector KneeAt = Bent.Shin.RotateVector(FVector(0., 0., Knee.AtM * 100.));
	const FVector TopAt = Bent.Shin.RotateVector(FVector(0., 0., Knee.AtM * 100.) + Bent.Thigh.RotateVector(FVector(0., 0., HipCm - Knee.AtM * 100.)));
	TestTrue(FString::Printf(TEXT("a foot closer than the leg is long: the knee folds (%.0f deg) and the top of the thigh is on the hip (%.2f cm off)"), Bent.BendDeg, Bent.HipGapCm),
		Bent.BendDeg > 20.f && Bent.HipGapCm < RobotLegFit::HipHoldCm && FVector::Dist(TopAt, Low) < RobotLegFit::HipHoldCm);
	TestTrue(TEXT("a knee folds forward of the line from the foot to the hip"), KneeAt.X > Low.X * Knee.AtM * 100. / Low.Size() + 5.);
	RobotLegFit::FKnee Hock = Knee;
	Hock.Way = -1.f;
	const RobotLegFit::FPose Cat = RobotLegFit::Pose(Low, HipCm, Hock, FQuat::Identity, FQuat::Identity);
	TestTrue(TEXT("a hock folds behind it"), Cat.Shin.RotateVector(FVector(0., 0., Knee.AtM * 100.)).X < Low.X * Knee.AtM * 100. / Low.Size() - 5. && Cat.HipGapCm < RobotLegFit::HipHoldCm);
	// a foot out of reach: the leg goes straight at the hip and falls short of it
	const RobotLegFit::FPose Far = RobotLegFit::Pose(FVector(0., 0., HipCm + 30.), HipCm, Knee, FQuat::Identity, FQuat::Identity);
	TestTrue(TEXT("a foot out of reach: the leg is straight, 30 cm short"), Far.BendDeg < 0.01f && FMath::IsNearlyEqual(Far.HipGapCm, 30.f, 0.1f));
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
			TestTrue(Robot + FString::Printf(TEXT(": no plate or guard cuts into the foot (closest: %s, %.1f cm, in \"%s\"; the shin leaned up to %.0f deg)"),
				Fit.Shell, Fit.GapCm, Fit.Move, Fit.LeanDeg), Fit.GapCm >= RobotLegFit::ClearCm);
			TestTrue(Robot + FString::Printf(TEXT(": the plates above the knee keep off the ones below it (closest: %s and %s, %.1f cm, in \"%s\"; the knee folded up to %.0f deg)"),
				Fit.KneeShells[0], Fit.KneeShells[1], Fit.KneeGapCm, Fit.KneeMove, Fit.BendDeg), Fit.KneeGapCm >= RobotLegFit::ClearCm);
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotLegHipTest, "RobotDuel.Legs.HipStaysOutOfTheHull", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotLegHipTest::RunTest(const FString&)
{
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	TestTrue(TEXT("there are frames"), D.Chassis.Num() > 0);

	const float RoomCm = RobotLegFit::HipRoomM * 100.f;
	int32 Checked = 0;
	for (const auto& Legs : D.Legs)
	{
		RobotLegFit::ELegs Kind = RobotLegFit::ELegs::Walker;
		if (!LegFitLegs(Legs.Key, Kind)) continue;
		for (const auto& Frame : D.Chassis)
		{
			const RobotLegFit::FBuild B = LegFitBuild(Frame.Key, Frame.Value, Legs.Value, Kind);
			const FString Robot = Frame.Key + TEXT(" on ") + Legs.Key;
			const RobotLegFit::FFit Fit = RobotLegFit::Walk(B);
			TestTrue(Robot + TEXT(": the walk was walked"), Fit.Frames > 1000);
			TestTrue(Robot + FString::Printf(TEXT(": the top of the leg stays on its hip (%.2f cm off at most)"), Fit.HipGapCm), Fit.HipGapCm <= RobotLegFit::HipHoldCm);
			TestTrue(Robot + FString::Printf(TEXT(": nothing on the leg rises into the hull past the room left for it (%s, %.1f cm over the hip in \"%s\", room %.0f cm; the thigh turned up to %.0f deg)"),
				Fit.HipPart, Fit.HipRiseCm, Fit.HipMove, RoomCm, Fit.ThighDeg), Fit.HipRiseCm <= RoomCm);
			++Checked;
		}
	}
	TestTrue(TEXT("every frame was walked on every set of stepping legs"), Checked == D.Chassis.Num() * 3);

	// the check would have caught the old stiff leg: posed as one rod from the foot towards the hip, it was pushed up
	// into the hull by however much closer the foot came than the leg is long
	{
		const FChassisDef* Ch = D.Chassis.Find(TEXT("brawler"));
		const FLegsDef* Lg = D.Legs.Find(TEXT("walker"));
		if (TestTrue(TEXT("the brawler and walker legs are in the data"), Ch && Lg))
		{
			RobotLegFit::FBuild B = LegFitBuild(TEXT("brawler"), *Ch, *Lg, RobotLegFit::ELegs::Walker);
			B.bStiff = true;
			const RobotLegFit::FFit Fit = RobotLegFit::Walk(B);
			TestTrue(FString::Printf(TEXT("the old stiff leg is caught leaving its hip (%.0f cm) and rising into the hull (%.0f cm)"), Fit.HipGapCm, Fit.HipRiseCm),
				Fit.HipGapCm > 50.f && Fit.HipRiseCm > RoomCm + 30.f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotLegKneelTest, "RobotDuel.Legs.Kneel", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotLegKneelTest::RunTest(const FString&)
{
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	const FLegsDef* Walker = D.Legs.Find(TEXT("walker"));
	if (!TestNotNull(TEXT("walker legs are in the data"), Walker)) return false;

	// only a walker's straight bones fold this way
	TestFalse(TEXT("a strider does not kneel"), RobotLegFit::Kneel(RobotLegFit::ELegs::Strider, false, 2.5f).bCan);
	TestFalse(TEXT("paws do not kneel"), RobotLegFit::Kneel(RobotLegFit::ELegs::Paws, false, 2.5f).bCan);

	const RobotLegFit::ELegs Kind = RobotLegFit::ELegs::Walker;
	const RobotLegFit::FShell SoleBox = RobotLegFit::Sole(Kind);
	const float RoomCm = RobotLegFit::HipRoomM * 100.f;
	int32 Kneelers = 0;
	for (const auto& Frame : D.Chassis)
	{
		const FChassisDef& Ch = Frame.Value;
		const FString Robot = Frame.Key + TEXT(" on walker");
		const bool bAegis = Frame.Key == TEXT("aegis");
		const float HipM = Ch.Hip * Walker->HipMult, HipCm = HipM * 100.f;
		if (Ch.Kneel.Down > 0.f)
		{
			++Kneelers;
			TestTrue(Robot + TEXT(": a frame that kneels takes time to get up as well"), Ch.Kneel.Up > 0.f);
		}
		const RobotLegFit::FKneelPose K = RobotLegFit::Kneel(Kind, bAegis, HipM);
		if (!TestTrue(Robot + TEXT(": finds a kneeling pose"), K.bCan)) continue;
		TestTrue(Robot + FString::Printf(TEXT(": kneeling brings the hips down by about a third of the leg (%.0f of %.0f cm)"), K.DropCm, HipCm), K.DropCm >= HipCm * 0.3f && K.DropCm <= HipCm * 0.45f);
		TestTrue(Robot + FString::Printf(TEXT(": the knee rests just off the ground (%s %.1f cm over it, the knee's axis %.0f cm)"), K.LowPart, K.LowCm, K.KneeCm),
			K.LowCm >= RobotLegFit::KneelFloorCm && K.LowCm <= RobotLegFit::KneelFloorCm + 1.f && K.KneeCm <= 50.f);
		TestTrue(Robot + FString::Printf(TEXT(": the knee folds no further than a walker's knee can (%.0f deg)"), K.BendDeg), K.BendDeg > 80.f && K.BendDeg <= 115.f);
		TestTrue(Robot + FString::Printf(TEXT(": the foot stands on its toe, heel up (%.0f deg)"), K.ToeDownDeg), K.ToeDownDeg >= 50.f && K.ToeDownDeg <= 80.f);

		// every step of the way down, posed as ARobotPawn::UpdateGait poses it: the foot back and up from under the hip,
		// the hip down, the sole rolled onto its toe
		for (const float Side : { -1.f, 1.f })
		{
			TArray<RobotLegFit::FShell> Shells, Bones;
			RobotLegFit::Shells(Kind, bAegis, HipM, Side, Shells);
			RobotLegFit::Bones(Kind, HipM, Bones);
			const RobotLegFit::FKnee Knee = RobotLegFit::Knee(Kind, HipM);
			float Low = 1.e9f, SoleGap = 1.e9f, KneeGap = 1.e9f, HipGap = 0.f, Rise = -1.e9f, ToeLo = 1.e9f, ToeHi = -1.e9f, FullLow = 1.e9f;
			for (int32 Step = 0; Step <= 50; ++Step)
			{
				const RobotLegFit::FKneelStep S = RobotLegFit::KneelAt(K, Step / 50.f);
				const FVector Ankle(-S.BackCm, 0.f, S.AnkleUpCm), Hip(0.f, 0.f, HipCm - S.DropCm);
				const RobotLegFit::FPose P = RobotLegFit::Pose(Hip - Ankle, HipCm, Knee, FQuat::Identity, FQuat(FRotator(-S.ToeDownDeg, 0.f, 0.f)));
				HipGap = FMath::Max(HipGap, P.HipGapCm);
				// the highest and lowest corner of a box over the ground, placed in the shin's frame
				auto Reach = [&](const FVector& Loc, const FQuat& Rot, const FVector& SizeM, float& Lo, float& Hi)
				{
					const FVector Half = SizeM * 50.;
					for (int32 C = 0; C < 8; ++C)
					{
						const FVector Corner((C & 1) ? Half.X : -Half.X, (C & 2) ? Half.Y : -Half.Y, (C & 4) ? Half.Z : -Half.Z);
						const float Z = float(Ankle.Z + P.Shin.RotateVector(Loc + Rot.RotateVector(Corner)).Z);
						Lo = FMath::Min(Lo, Z); Hi = FMath::Max(Hi, Z);
					}
				};
				const bool bDown = Step == 50;
				float Top = -1.e9f, StepLow = 1.e9f;
				for (const RobotLegFit::FShell& Sh : Shells)
				{
					FVector Loc; FQuat Rot;
					RobotLegFit::Place(Sh, Knee, P, Loc, Rot);
					Reach(Loc, Rot, Sh.SizeM, StepLow, Top);
					SoleGap = FMath::Min(SoleGap, RobotLegFit::Gap(Loc, Rot, Sh.SizeM, P.Sole.RotateVector(SoleBox.LocM * 100.), P.Sole, SoleBox.SizeM));
					if (!Sh.bThigh) continue;
					for (const RobotLegFit::FShell& Below : Shells)
					{
						if (Below.bThigh) continue;
						FVector Lb; FQuat Rb;
						RobotLegFit::Place(Below, Knee, P, Lb, Rb);
						KneeGap = FMath::Min(KneeGap, RobotLegFit::Gap(Loc, Rot, Sh.SizeM, Lb, Rb, Below.SizeM));
					}
				}
				Low = FMath::Min(Low, StepLow);
				// the bones meet the foot at the ankle on the way down, as they do in the walk: only the kneeling pose is
				// held to the floor with them
				float BoneLow = 1.e9f;
				for (const RobotLegFit::FShell& Bn : Bones)
				{
					FVector Loc; FQuat Rot;
					RobotLegFit::Place(Bn, Knee, P, Loc, Rot);
					Reach(Loc, Rot, Bn.SizeM, BoneLow, Top);
				}
				if (bDown) FullLow = FMath::Min(StepLow, BoneLow);
				Rise = FMath::Max(Rise, Top - float(Hip.Z));
				float SoleLo = 1.e9f, SoleHi = -1.e9f;
				Reach(P.Sole.RotateVector(SoleBox.LocM * 100.), P.Sole, SoleBox.SizeM, SoleLo, SoleHi);
				ToeLo = FMath::Min(ToeLo, SoleLo); ToeHi = FMath::Max(ToeHi, SoleLo);
			}
			const FString Leg = Robot + (Side < 0.f ? TEXT(", left leg") : TEXT(", right leg"));
			TestTrue(Leg + FString::Printf(TEXT(": on the way down no plate or guard goes into the ground (lowest %.1f cm)"), Low), Low >= RobotLegFit::KneelFloorCm - 0.05f);
			TestTrue(Leg + FString::Printf(TEXT(": down on its knees no bone, plate or guard is in the ground (lowest %.1f cm)"), FullLow), FullLow >= RobotLegFit::KneelFloorCm - 0.05f);
			TestTrue(Leg + FString::Printf(TEXT(": the toe stays on the ground, lifted at most a step (%.1f to %.1f cm)"), ToeLo, ToeHi), ToeLo >= -0.5f && ToeHi <= RobotLegFit::KneelLiftCm + 0.5f);
			TestTrue(Leg + FString::Printf(TEXT(": no plate or guard cuts into the foot (closest %.1f cm)"), SoleGap), SoleGap >= RobotLegFit::ClearCm);
			TestTrue(Leg + FString::Printf(TEXT(": the plates above the knee keep off the ones below it (closest %.1f cm)"), KneeGap), KneeGap >= RobotLegFit::ClearCm);
			TestTrue(Leg + FString::Printf(TEXT(": the top of the leg stays on its hip (%.2f cm off at most)"), HipGap), HipGap <= RobotLegFit::HipHoldCm);
			TestTrue(Leg + FString::Printf(TEXT(": nothing on the leg rises into the hull past the room left for it (%.1f cm over the hip, room %.0f cm)"), Rise, RoomCm), Rise <= RoomCm);
		}
	}
	TestTrue(TEXT("at least one frame kneels (chassis.*.kneel.down)"), Kneelers > 0);
	return true;
}

#endif
