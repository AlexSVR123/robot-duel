// The walk (RobotGait.h) and the prints it leaves (RobotPrintArt.h), walked without a world: a robot is driven the way
// the game drives one (speeding up, braking, turning on the spot, strafing, shoved by a hit) at several frame rates,
// and every planted foot is watched from frame to frame.
//   - on firm ground (asphalt, concrete, brick, metal, wood) a planted foot must not move or turn at all;
//   - on soft or slick ground it may slide, a little, by an amount that fits the ground;
//   - what a foot reports when it leaves the ground is exactly what it slid through (the print is drawn from that);
//   - a print smeared by a slide is longer than a plain one, in the direction of the slide.
#include "RobotGait.h"
#include "RobotPrintArt.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	struct FGaitTestGround : FRobotGaitGround
	{
		ERobotFooting Kind = ERobotFooting::Firm;
		virtual float Height(const FVector2D&) const override { return 0.f; }
		virtual ERobotFooting Footing(const FVector2D&) const override { return Kind; }
	};

	/** A hull moved as ARobotPawn moves one on flat ground: top speed m/s, acceleration m/s2, turn rate deg/s. */
	struct FGaitTestHull
	{
		float Top = 9.f, Acc = 14.f, TurnDeg = 105.f, Strafe = 0.45f, Grip = 7.f;
		FVector2D P = FVector2D::ZeroVector, V = FVector2D::ZeroVector;
		float Yaw = 0.f;
		void Move(float Thr, float Trn, float Str, float Dt)
		{
			Yaw = FMath::UnwindRadians(Yaw + Trn * TurnDeg * PI / 180.f * Dt);
			const FVector2D Fw(FMath::Cos(Yaw), FMath::Sin(Yaw)), Rt(-FMath::Sin(Yaw), FMath::Cos(Yaw));
			float Vf = float(FVector2D::DotProduct(V, Fw)), Vr = float(FVector2D::DotProduct(V, Rt));
			const float Tf = Thr * Top * (Thr < 0.f ? 0.55f : 1.f);
			const bool bBrake = FMath::Abs(Vf) > 0.5f && ((Tf - Vf) > 0.f) != (Vf > 0.f);
			const float A = Acc * (bBrake ? 1.6f : 1.f);
			Vf += FMath::Clamp(Tf - Vf, -A * Dt, A * Dt);
			if (Str != 0.f) Vr += FMath::Clamp(Str * Top * Strafe - Vr, -A * Dt, A * Dt); else Vr *= FMath::Exp(-Grip * Dt);
			V = Fw * Vf + Rt * Vr;
			P += V * (Dt * 100.f);
		}
	};

	/** What the hull is told at time T (throttle, turn, strafe: -1 .. 1); it may also knock the hull about. */
	typedef void (*FGaitTestScript)(float T, float& Thr, float& Trn, float& Str, FGaitTestHull& Hull);

	struct FGaitTestLog
	{
		/** the most a planted foot moved (cm) or turned (rad) between two frames in which it did not step */
		double Slide = 0., Turn = 0.;
		/** furthest a planted foot was from its hip (cm) */
		double Reach = 0.;
		/** the longest landing skid, push-off slip (cm) and twist (rad) a foot reported as it left the ground */
		double Skid = 0., Push = 0., Twist = 0.;
		/** worst mismatch (cm, rad) between what a foot reported and where it actually was */
		double Ledger = 0., TwistLedger = 0.;
		double BodyMin = 1.e9, BodyMax = 0.;
		int32 Lands = 0, Lifts = 0, LateEvents = 0, FeetUpAtEnd = 0;
		bool bFinite = true;
	};

	FGaitTestLog GaitWalk(FRobotGait& G, FGaitTestHull Hull, ERobotFooting Footing, float Secs, float Dt, FGaitTestScript Script, bool bJitter = false)
	{
		FGaitTestGround Ground;
		Ground.Kind = Footing;
		FGaitTestLog L;
		FRobotGaitFoot Prev[FRobotGait::MaxFeet];
		FVector2D LandPos[FRobotGait::MaxFeet];
		float LandYaw[FRobotGait::MaxFeet] = { 0.f, 0.f, 0.f, 0.f };
		bool bLanded[FRobotGait::MaxFeet] = { false, false, false, false };
		bool bHave = false;
		uint32 Seed = 7u;
		// after the script the hull is left alone for three seconds: time to stop, to stand square, and then to be still
		for (float T = 0.f; T < Secs + 3.f;)
		{
			float D = Dt;
			if (bJitter) { Seed = Seed * 1664525u + 1013904223u; D = Dt * (0.4f + 1.6f * float((Seed >> 8) & 0xffffu) / 65535.f); }
			float Thr = 0.f, Trn = 0.f, Str = 0.f;
			if (T < Secs) Script(T, Thr, Trn, Str, Hull);
			Hull.Move(Thr, Trn, Str, D);
			FRobotGait::FInput In;
			In.Hull = FVector(Hull.P.X, Hull.P.Y, 0.);
			In.Yaw = Hull.Yaw;
			In.Dt = D;
			G.Update(In, Ground);

			int32 Events[FRobotGait::MaxFeet] = { 0, 0, 0, 0 };
			for (int32 E = 0; E < G.NumEvents; ++E) ++Events[G.Events[E].Foot];
			for (int32 E = 0; E < G.NumEvents; ++E)
			{
				const FRobotGaitEvent& Ev = G.Events[E];
				const FRobotGaitFoot& F = G.Feet[Ev.Foot];
				if (T > Secs + 2.f) ++L.LateEvents;
				if (Ev.Kind == FRobotGaitEvent::Land)
				{
					++L.Lands;
					LandPos[Ev.Foot] = Ev.Pos; LandYaw[Ev.Foot] = Ev.Yaw; bLanded[Ev.Foot] = Events[Ev.Foot] == 1;
					continue;
				}
				++L.Lifts;
				L.Skid = FMath::Max(L.Skid, Ev.Skid.Size());
				L.Push = FMath::Max(L.Push, Ev.Push.Size());
				L.Twist = FMath::Max(L.Twist, double(FMath::Abs(Ev.Twist)));
				// the only thing this foot did this frame was to leave the ground: it is still where it left from
				if (bLanded[Ev.Foot] && Events[Ev.Foot] == 1 && !F.bDown)
				{
					L.Ledger = FMath::Max3(L.Ledger, (Ev.Pos - (LandPos[Ev.Foot] + Ev.Skid)).Size(), (F.From - (Ev.Pos + Ev.Push)).Size());
					L.TwistLedger = FMath::Max(L.TwistLedger, double(FMath::Abs(FMath::UnwindRadians(F.FromYaw - LandYaw[Ev.Foot]) - Ev.Twist)));
				}
				bLanded[Ev.Foot] = false;
			}
			for (int32 I = 0; I < G.NumFeet; ++I)
			{
				const FRobotGaitFoot& F = G.Feet[I];
				L.bFinite &= FMath::IsFinite(float(F.Pos.X)) && FMath::IsFinite(float(F.Pos.Y)) && FMath::IsFinite(F.Z) && FMath::IsFinite(F.Yaw) && FMath::IsFinite(F.Pitch);
				if (bHave && F.bDown && Prev[I].bDown && Events[I] == 0)
				{
					L.Slide = FMath::Max(L.Slide, (F.Pos - Prev[I].Pos).Size());
					L.Turn = FMath::Max(L.Turn, double(FMath::Abs(FMath::UnwindRadians(F.Yaw - Prev[I].Yaw))));
				}
				if (F.bDown) L.Reach = FMath::Max(L.Reach, (F.Pos - F.Hip).Size());
				Prev[I] = F;
			}
			L.bFinite &= FMath::IsFinite(G.BodyCm) && FMath::IsFinite(G.Phase);
			L.BodyMin = FMath::Min(L.BodyMin, double(G.BodyCm));
			L.BodyMax = FMath::Max(L.BodyMax, double(G.BodyCm));
			bHave = true;
			T += D;
		}
		for (int32 I = 0; I < G.NumFeet; ++I) if (!G.Feet[I].bDown) ++L.FeetUpAtEnd;
		return L;
	}

	/** A walker or strider: two legs under hips 2.3 m up. */
	FRobotGait GaitTestBiped(float SlipK = 1.f)
	{
		FRobotGait G;
		G.Setup(230.f, 65.f, 35.f, SlipK);
		G.AddFoot(FVector2D(0., -58.), 0);
		G.AddFoot(FVector2D(0., 58.), 1);
		return G;
	}

	/** A feline: four short legs, trotting on its diagonals (ARobotPawn::BuildModel). */
	FRobotGait GaitTestCat(float SlipK = 0.6f)
	{
		FRobotGait G;
		G.Setup(170.f, 45.f, 15.f, SlipK);
		for (int32 Side = 0; Side < 2; ++Side)
			for (int32 K = 0; K < 2; ++K) G.AddFoot(FVector2D(K == 0 ? 95. : -95., Side == 0 ? -48. : 48.), (Side + K) % 2);
		return G;
	}

	FGaitTestHull GaitTestCatHull()
	{
		FGaitTestHull H;
		H.Top = 11.8f; H.Acc = 17.f; H.TurnDeg = 135.f; H.Strafe = 0.6f; H.Grip = 6.f;
		return H;
	}

	struct FGaitTestCase { const TCHAR* Name; float Secs; FGaitTestScript Script; };

	const FGaitTestCase* GaitTestCases(int32& Num)
	{
		static const FGaitTestCase Cases[] = {
			{ TEXT("run, brake, stand"), 8.f, [](float T, float& Thr, float&, float&, FGaitTestHull&) { Thr = T > 0.5f && T < 4.5f ? 1.f : 0.f; } },
			{ TEXT("turn on the spot"), 6.f, [](float T, float&, float& Trn, float&, FGaitTestHull&) { Trn = T > 0.5f && T < 3.5f ? 1.f : T > 4.f && T < 5.f ? -0.3f : 0.f; } },
			{ TEXT("run and turn"), 8.f, [](float T, float& Thr, float& Trn, float&, FGaitTestHull&) { Thr = T > 0.3f && T < 6.5f ? 1.f : 0.f; Trn = T > 2.f && T < 5.f ? 1.f : T > 5.5f && T < 6.5f ? -1.f : 0.f; } },
			{ TEXT("strafe and reverse"), 8.f, [](float T, float& Thr, float&, float& Str, FGaitTestHull&) { Thr = T < 2.f ? 1.f : T < 4.f ? -1.f : T < 6.f ? 1.f : 0.f; Str = T > 1.f && T < 3.f ? 1.f : T > 3.f && T < 5.f ? -1.f : 0.f; } },
			{ TEXT("crawl"), 8.f, [](float T, float& Thr, float&, float&, FGaitTestHull& H) { H.Top = 0.5f; Thr = T > 0.5f && T < 6.f ? 1.f : 0.f; } },
			{ TEXT("stop and go"), 8.f, [](float T, float& Thr, float&, float&, FGaitTestHull&) { Thr = T < 6.f && FMath::Fmod(T, 0.6f) < 0.3f ? 1.f : 0.f; } },
			{ TEXT("dash"), 6.f, [](float T, float& Thr, float&, float&, FGaitTestHull& H) { Thr = T < 4.f ? 1.f : 0.f; if (T > 2.f && T < 2.5f) H.V = FVector2D(FMath::Cos(H.Yaw), FMath::Sin(H.Yaw)) * 24.; } },
			{ TEXT("shoved by a hit"), 6.f, [](float T, float& Thr, float&, float&, FGaitTestHull& H) { Thr = T > 0.5f && T < 4.f ? 1.f : 0.f; if (T > 2.f && T < 2.02f) H.V += FVector2D(0., 8.); if (T > 3.f && T < 3.02f) H.V += FVector2D(-12., -6.); } },
			{ TEXT("slow turn standing"), 8.f, [](float T, float&, float& Trn, float&, FGaitTestHull&) { Trn = T < 6.f ? 0.12f : 0.f; } },
		};
		Num = int32(sizeof(Cases) / sizeof(Cases[0]));
		return Cases;
	}

	/** cm2 of a picture pressed deeper than a third of the full depth, and the middle of that area along the print (cm from the picture's centre, toes +). */
	void PrintPressed(const RobotPrintArt::FPicture& P, float& AreaCm2, float& MidAlongCm, float& TopHeight)
	{
		const float Tx = 2.f * P.HalfAlongCm / float(P.Size), Ty = 2.f * P.HalfAcrossCm / float(P.Size);
		double Sum = 0., Along = 0.;
		TopHeight = 0.f;
		for (int32 Y = 0; Y < P.Size; ++Y)
			for (int32 X = 0; X < P.Size; ++X)
			{
				const float H = P.Height[Y * P.Size + X];
				TopHeight = FMath::Max(TopHeight, H);
				if (H < -0.33f) { Sum += 1.; Along += double((float(X) + 0.5f) * Tx - P.HalfAlongCm); }
			}
		AreaCm2 = float(Sum) * Tx * Ty;
		MidAlongCm = Sum > 0. ? float(Along / Sum) : 0.f;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotGaitFirmTest, "RobotDuel.Gait.FirmGroundHoldsTheFoot", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotGaitFirmTest::RunTest(const FString&)
{
	int32 NumCases = 0;
	const FGaitTestCase* Cases = GaitTestCases(NumCases);
	const float Dts[] = { 1.f / 60.f, 1.f / 30.f, 1.f / 144.f, 0.05f };
	for (int32 Legs = 0; Legs < 2; ++Legs)
		for (int32 C = 0; C < NumCases; ++C)
			for (int32 R = 0; R < 5; ++R)
			{
				FRobotGait G = Legs ? GaitTestCat() : GaitTestBiped();
				const FGaitTestLog L = GaitWalk(G, Legs ? GaitTestCatHull() : FGaitTestHull(), ERobotFooting::Firm, Cases[C].Secs, Dts[FMath::Min(R, 3)], Cases[C].Script, R == 4);
				const FString What = FString::Printf(TEXT("%s, %s, %s"), Legs ? TEXT("four legs") : TEXT("two legs"), Cases[C].Name, R == 4 ? TEXT("uneven frames") : R == 0 ? TEXT("60 fps") : R == 1 ? TEXT("30 fps") : R == 2 ? TEXT("144 fps") : TEXT("20 fps"));
				TestTrue(What + TEXT(": every number stays finite"), L.bFinite);
				TestTrue(What + TEXT(": the robot does step"), L.Lands >= 2 && L.Lifts >= 2);
				TestTrue(What + FString::Printf(TEXT(": a planted foot does not move (%.4f cm)"), L.Slide), L.Slide < 0.001);
				TestTrue(What + FString::Printf(TEXT(": a planted foot does not turn (%.5f rad)"), L.Turn), L.Turn < 0.00001);
				TestTrue(What + TEXT(": firm ground reports no slide for the print"), L.Skid == 0. && L.Push == 0. && L.Twist == 0.);
				TestTrue(What + FString::Printf(TEXT(": no leg is stretched past its reach (%.0f of %.0f cm)"), L.Reach, G.ReachMaxCm()), L.Reach <= G.ReachMaxCm() * 1.02);
				TestTrue(What + FString::Printf(TEXT(": the body rides at a sane height (%.0f .. %.0f of %.0f cm)"), L.BodyMin, L.BodyMax, G.HipCm), L.BodyMin > G.HipCm * 0.66 && L.BodyMax <= G.HipCm + 0.5);
				TestTrue(What + TEXT(": it ends standing on all its feet, at rest"), L.FeetUpAtEnd == 0 && L.LateEvents == 0);
			}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotGaitSoftTest, "RobotDuel.Gait.SoftGroundGivesALittle", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotGaitSoftTest::RunTest(const FString&)
{
	int32 NumCases = 0;
	const FGaitTestCase* Cases = GaitTestCases(NumCases);
	// the table itself: hard ground holds, soft ground keeps a print, ice is slick and keeps none
	TestTrue(TEXT("firm ground lets a foot do nothing"), FRobotFootingDef::Of(ERobotFooting::Firm).SkidCm == 0.f && FRobotFootingDef::Of(ERobotFooting::Firm).PushCm == 0.f && FRobotFootingDef::Of(ERobotFooting::Firm).Twist == 0.f && !FRobotFootingDef::Of(ERobotFooting::Firm).bPrint);
	TestTrue(TEXT("turf, mud, sand and snow keep a print"), FRobotFootingDef::Of(ERobotFooting::Turf).bPrint && FRobotFootingDef::Of(ERobotFooting::Mud).bPrint && FRobotFootingDef::Of(ERobotFooting::Sand).bPrint && FRobotFootingDef::Of(ERobotFooting::Snow).bPrint);
	TestTrue(TEXT("ice keeps none"), !FRobotFootingDef::Of(ERobotFooting::Ice).bPrint);
	TestTrue(TEXT("mud is slicker than turf, ice slicker than mud"), FRobotFootingDef::Of(ERobotFooting::Mud).SkidCm > FRobotFootingDef::Of(ERobotFooting::Turf).SkidCm && FRobotFootingDef::Of(ERobotFooting::Ice).SkidCm > FRobotFootingDef::Of(ERobotFooting::Mud).SkidCm);

	const ERobotFooting Soft[] = { ERobotFooting::Turf, ERobotFooting::Mud, ERobotFooting::Sand, ERobotFooting::Snow, ERobotFooting::Ice };
	double RunSkid[5] = { 0., 0., 0., 0., 0. };
	for (int32 S = 0; S < 5; ++S)
	{
		const FRobotFootingDef& Def = FRobotFootingDef::Of(Soft[S]);
		for (int32 Legs = 0; Legs < 2; ++Legs)
			for (int32 C = 0; C < NumCases; ++C)
			{
				FRobotGait G = Legs ? GaitTestCat() : GaitTestBiped(1.25f); // the heaviest biped slides the most
				const FGaitTestLog L = GaitWalk(G, Legs ? GaitTestCatHull() : FGaitTestHull(), Soft[S], Cases[C].Secs, 1.f / 60.f, Cases[C].Script);
				const FString What = FString::Printf(TEXT("%s, %s, %s"), FRobotFootingDef::Name(Soft[S]), Legs ? TEXT("four legs") : TEXT("two legs"), Cases[C].Name);
				if (C == 0 && Legs == 0) RunSkid[S] = L.Skid;
				TestTrue(What + TEXT(": every number stays finite"), L.bFinite);
				// a slide is a small thing: never more than about a third of the sole, and never a jump
				TestTrue(What + FString::Printf(TEXT(": the landing skid fits the ground (%.1f cm)"), L.Skid), L.Skid <= Def.SkidCm * G.SlipK * 2.4 + 0.01);
				TestTrue(What + FString::Printf(TEXT(": the push-off slip fits the ground (%.1f cm)"), L.Push), L.Push <= Def.PushCm * G.SlipK * 2.2 + 0.01);
				TestTrue(What + FString::Printf(TEXT(": the twist is bounded (%.2f rad)"), L.Twist), L.Twist <= 0.501);
				TestTrue(What + FString::Printf(TEXT(": a foot slides, it does not jump (%.2f cm in a frame)"), L.Slide), L.Slide <= (Def.SkidCm * 0.5 + Def.PushCm) * G.SlipK * 2.2 + 0.01);
				TestTrue(What + FString::Printf(TEXT(": what a foot reports is what it slid (%.3f cm, %.4f rad)"), L.Ledger, L.TwistLedger), L.Ledger < 0.02 && L.TwistLedger < 0.0005);
				TestTrue(What + FString::Printf(TEXT(": no leg is stretched past its reach (%.0f of %.0f cm)"), L.Reach, G.ReachMaxCm()), L.Reach <= G.ReachMaxCm() * 1.02);
				TestTrue(What + TEXT(": it ends standing on all its feet, at rest"), L.FeetUpAtEnd == 0 && L.LateEvents == 0);
			}
	}
	TestTrue(TEXT("a running robot does skid on turf"), RunSkid[0] > 1.);
	TestTrue(TEXT("it skids further in mud than on turf"), RunSkid[1] > RunSkid[0] * 1.5);
	TestTrue(TEXT("and furthest on ice"), RunSkid[4] > RunSkid[1]);
	{
		// turning on the spot twists the feet round in mud, and not at all on concrete
		FRobotGait Mud = GaitTestBiped(), Firm = GaitTestBiped();
		const FGaitTestLog A = GaitWalk(Mud, FGaitTestHull(), ERobotFooting::Mud, Cases[1].Secs, 1.f / 60.f, Cases[1].Script);
		const FGaitTestLog B = GaitWalk(Firm, FGaitTestHull(), ERobotFooting::Firm, Cases[1].Secs, 1.f / 60.f, Cases[1].Script);
		TestTrue(TEXT("a foot the hull turns over is twisted in mud"), A.Twist > 0.05);
		TestTrue(TEXT("and stays as it was put down on concrete"), B.Twist == 0.);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotGaitPrintTest, "RobotDuel.Gait.PrintShowsTheSlide", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotGaitPrintTest::RunTest(const FString&)
{
	using namespace RobotPrintArt;
	const int32 Size = 128;
	for (int32 Kind = 0; Kind < 2; ++Kind)
	{
		const FString Who = Kind == KindPad ? TEXT("pad") : TEXT("sole");
		float HalfA = 0.f, HalfB = 0.f, Ankle = 0.f;
		Extent(Kind, HalfA, HalfB, Ankle);

		// a slide too small to see leaves the plain print, with no margin round it
		FSmear Tiny;
		Tiny.Skid = FVector2D(1.5, 0.5); Tiny.Push = FVector2D(-2., 0.); Tiny.Twist = 0.04f;
		float Margin = -1.f;
		const FSmear None = Quantize(Tiny, Margin);
		TestTrue(Who + TEXT(": a slide too small to see leaves the plain print"), None.IsNone() && Margin == 0.f);
		FPicture Plain;
		Paint(Kind, None, Margin, Size, Plain);
		TestTrue(Who + TEXT(": the plain picture is the size of the foot"), Plain.Size == Size && FMath::Abs(Plain.HalfAlongCm - HalfA) < 0.01f && FMath::Abs(Plain.HalfAcrossCm - HalfB) < 0.01f && Plain.Height.Num() == Size * Size && Plain.Cover.Num() == Size * Size && Plain.Shade.Num() == Size * Size);
		float PlainArea = 0.f, PlainMid = 0.f, PlainTop = 0.f;
		PrintPressed(Plain, PlainArea, PlainMid, PlainTop);
		TestTrue(Who + FString::Printf(TEXT(": a foot presses a good part of its own outline (%.0f cm2)"), PlainArea), PlainArea > HalfA * HalfB * 4.f * 0.3f && PlainArea < HalfA * HalfB * 4.f);
		bool bInRange = true, bEdgeClear = true;
		for (int32 I = 0; I < Size * Size; ++I) bInRange &= Plain.Height[I] >= -1.05f && Plain.Height[I] <= 1.f && Plain.Cover[I] >= 0.f && Plain.Cover[I] <= 1.f && Plain.Shade[I] >= 0.f && Plain.Shade[I] <= 1.f;
		for (int32 I = 0; I < Size; ++I) bEdgeClear &= Plain.Height[I] > -0.2f && Plain.Height[(Size - 1) * Size + I] > -0.2f && Plain.Height[I * Size] > -0.2f && Plain.Height[I * Size + Size - 1] > -0.2f;
		TestTrue(Who + TEXT(": heights, coverage and shade are in range"), bInRange);
		TestTrue(Who + TEXT(": the print does not run off its picture"), bEdgeClear);

		// a foot that skidded on forward: the trough reaches back to where it touched, the ground is heaped ahead of it
		FSmear Skid;
		Skid.Skid = FVector2D(17., 0.);
		const FSmear SkidQ = Quantize(Skid, Margin);
		TestTrue(Who + TEXT(": a skid is rounded to a step, straight on"), FMath::Abs(float(SkidQ.Skid.X) - 16.f) < 0.01f && FMath::Abs(float(SkidQ.Skid.Y)) < 0.01f && SkidQ.Push.IsZero() && SkidQ.Twist == 0.f);
		TestTrue(Who + TEXT(": the picture is given room for the slide"), Margin >= 16.f);
		FPicture Skidded;
		Paint(Kind, SkidQ, Margin, Size, Skidded);
		float Area = 0.f, Mid = 0.f, Top = 0.f;
		PrintPressed(Skidded, Area, Mid, Top);
		TestTrue(Who + FString::Printf(TEXT(": a skid sweeps more ground than the foot covers (%.0f against %.0f cm2)"), Area, PlainArea), Area > PlainArea * 1.08f);
		TestTrue(Who + FString::Printf(TEXT(": the trough lies behind the print, where the foot came from (%.1f against %.1f cm)"), Mid, PlainMid), Mid < PlainMid - 1.5f);
		TestTrue(Who + FString::Printf(TEXT(": the ground it pushed is heaped up (%.2f against %.2f)"), Top, PlainTop), Top > PlainTop + 0.05f);
		bEdgeClear = true;
		for (int32 I = 0; I < Size; ++I) bEdgeClear &= Skidded.Height[I] > -0.2f && Skidded.Height[(Size - 1) * Size + I] > -0.2f && Skidded.Height[I * Size] > -0.2f && Skidded.Height[I * Size + Size - 1] > -0.2f;
		TestTrue(Who + TEXT(": the swept print does not run off its picture"), bEdgeClear);

		// a foot that slipped back pushing off: the scrape lies behind the print
		FSmear Push;
		Push.Push = FVector2D(-10., 0.);
		const FSmear PushQ = Quantize(Push, Margin);
		FPicture Pushed;
		Paint(Kind, PushQ, Margin, Size, Pushed);
		PrintPressed(Pushed, Area, Mid, Top);
		TestTrue(Who + FString::Printf(TEXT(": a push-off scrapes the ground behind the print (%.1f against %.1f cm)"), Mid, PlainMid), Mid < PlainMid - 1.f);

		// a foot twisted on the spot sweeps a fan: wider than the foot
		FSmear Twist;
		Twist.Twist = 0.4f;
		const FSmear TwistQ = Quantize(Twist, Margin);
		FPicture Twisted;
		Paint(Kind, TwistQ, Margin, Size, Twisted);
		PrintPressed(Twisted, Area, Mid, Top);
		TestTrue(Who + FString::Printf(TEXT(": a twisted foot sweeps a fan (%.0f against %.0f cm2)"), Area, PlainArea), TwistQ.Twist > 0.3f && Area > PlainArea * 1.05f);
	}
	// slides are rounded so that prints share pictures: a walk does not paint a new one for every step
	float M1 = 0.f, M2 = 0.f;
	RobotPrintArt::FSmear A, B;
	A.Skid = FVector2D(9., 1.); A.Push = FVector2D(-6., 0.5);
	B.Skid = FVector2D(11., -1.5); B.Push = FVector2D(-4.5, -0.5);
	const RobotPrintArt::FSmear Qa = RobotPrintArt::Quantize(A, M1), Qb = RobotPrintArt::Quantize(B, M2);
	TestTrue(TEXT("two slides much alike share one picture"), (Qa.Skid - Qb.Skid).Size() < 0.01 && (Qa.Push - Qb.Push).Size() < 0.01 && Qa.Twist == Qb.Twist && M1 == M2);
	return true;
}

#endif
