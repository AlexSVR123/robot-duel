// Cockpit view and gun feel, checked without a picture: the numbers a screenshot would show.
#include "RobotCockpit.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotCockpitShapes.h"
#include "RobotCockpitSound.h"
#include "RobotGunFeel.h"
#include "RobotDuelData.h"
#include "RobotDuelTypes.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	bool ReadGame(FRobotDuelData& D)
	{
		FString Json;
		return FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0);
	}

	/** A frame as the cockpit sees it, with one of four pairs of arm guns: where BuildWeapon puts the muzzle of a
	 *  rocket pod, a cannon and a rail gun (m ahead of the mount, before scale), and one short gun beside a long one. */
	RDCab::Frame FrameWithGuns(const FString& Key, const FChassisDef& Ch, int32 Pair)
	{
		static const double Fronts[4][2] = { { 1.03, 1.03 }, { 1.8, 1.8 }, { 2.05, 2.05 }, { 1.03, 2.05 } };
		const double As = Ch.ArmScale, Sc = FMath::Max(0.75, As);
		RDCab::Frame F;
		F.Chassis = TCHAR_TO_UTF8(*Key);
		F.Style = TCHAR_TO_UTF8(*Ch.CockpitStyle);
		F.W = Ch.Size.W; F.H = Ch.Size.H; F.D = Ch.Size.D;
		// arms and gun mounts as ARobotPawn::BuildModel places them
		for (int32 Side = 0; Side < 2; ++Side)
			F.ArmMuzzles.push_back(RDCab::V3(0.45 * As + Fronts[Pair][Side] * Sc, (Side ? 1.0 : -1.0) * (F.W * 0.5 + 0.4 * As), 0.6 * F.H - 0.1 * As));
		return F;
	}
}

// Every frame, with long guns, short guns and one of each: both muzzles end inside the windscreen with nothing of the
// cabin in front of them, the middle of the view is clear, and nothing of the cabin comes close to the pilot's eye.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotCockpitFitTest, "RobotDuel.Cockpit.Fit", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotCockpitFitTest::RunTest(const FString&)
{
	using namespace RDCab;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), ReadGame(D))) return false;
	TestTrue(TEXT("the game has frames to sit in"), D.Chassis.Num() >= 13);
	TSet<FString> Styles;
	for (const TPair<FString, FChassisDef>& Entry : D.Chassis)
	{
		const FChassisDef& Ch = Entry.Value;
		for (int32 Pair = 0; Pair < 4; ++Pair)
		{
			const Frame F = FrameWithGuns(Entry.Key, Ch, Pair);
			const Fit Ft = MakeFit(F);
			const std::vector<Piece> Cabin = MakeCabin(Ft);
			const FString Who = FString::Printf(TEXT("%s, guns %d"), *Entry.Key, Pair);
			Styles.Add(UTF8_TO_TCHAR(StyleName(Ft.Style)));

			TestTrue(Who + TEXT(": the eye stays inside the hull"), Ft.Eye.X >= -0.5 * F.D && Ft.Eye.X <= 0.5 * F.D + 0.31 && Ft.Eye.Z >= 0.39 * F.H && Ft.Eye.Z <= F.H + 0.61);
			for (const V3& M : F.ArmMuzzles)
			{
				double U = 0, V = 0;
				const bool bAhead = Screen(Ft.Eye, M, U, V);
				TestTrue(Who + FString::Printf(TEXT(": muzzle in the picture (%.2f, %.2f)"), U, V), bAhead && FMath::Abs(U) <= 0.95 && V >= -0.95 && V <= 0.3);
				TestFalse(Who + FString::Printf(TEXT(": muzzle hidden by the cabin (%.2f, %.2f)"), U, V), Blocked(Cabin, V3(), M - Ft.Eye));
			}
			bool bClear = true;
			for (int32 I = -3; I <= 3; ++I)
				for (int32 J = -2; J <= 3; ++J)
					bClear &= !Blocked(Cabin, V3(), Builder::At(I * 0.1, J * 0.1 + 0.05, 30.0));
			TestTrue(Who + TEXT(": nothing of the cabin over the middle of the view"), bClear);
			const double Cover = Covered(Cabin);
			TestTrue(Who + FString::Printf(TEXT(": the cabin frames the view without filling it (%.0f%%)"), Cover * 100.0), Cover >= 0.15 && Cover <= 0.65);
			bool bNear = false;
			for (int32 I = 0; I < 40 && !bNear; ++I)
				for (int32 J = 0; J < 20 && !bNear; ++J)
				{
					const double Yaw = I / 40.0 * 2.0 * Pi, Pitch = (J / 19.0 - 0.5) * Pi;
					bNear = Blocked(Cabin, V3(), V3(std::cos(Pitch) * std::cos(Yaw), std::cos(Pitch) * std::sin(Yaw), std::sin(Pitch)) * 0.30);
				}
			TestFalse(Who + TEXT(": a cabin piece within 30 cm of the eye"), bNear);
			int32 Lamps = 0;
			for (const Piece& P : Cabin) Lamps += P.Lamp != LampNone ? 1 : 0;
			TestEqual(Who + TEXT(": four gun lamps, the caution lamp, the heat bar and the threat ring"), Lamps, 5 + int32(HeatSegments) + int32(HitSegments));
		}
	}
	TestTrue(TEXT("light, medium and heavy frames get different cabins"), Styles.Num() >= 5);

	// a frame that has lost both arm guns still gets a cabin
	Frame Bare;
	Bare.Chassis = "scout"; Bare.Style = "nose"; Bare.W = 1.8; Bare.H = 1.6; Bare.D = 1.5;
	TestTrue(TEXT("no arm guns: still a cabin"), MakeCabin(MakeFit(Bare)).size() > 20);
	return true;
}

// Damage shown in the cabin, as shapes: every direction lights the lamp on its own side of the threat ring, and a star
// of cracks lies in the pane, in the plane of the glass, and is the same star every time it is made.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotCockpitDamageTest, "RobotDuel.Cockpit.Damage", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotCockpitDamageTest::RunTest(const FString&)
{
	using namespace RDCab;
	for (int32 I = 0; I < int32(HitSegments); ++I)
	{
		const double A = I * 2.0 * Pi / double(HitSegments);
		TestEqual(FString::Printf(TEXT("fire from %d eighths of a turn to the right lights its own lamp"), I), int32(HitSegment(std::cos(A), std::sin(A))), I);
	}
	TestEqual(TEXT("from ahead: the far lamp"), int32(HitSegment(1, 0)), 0);
	TestEqual(TEXT("from the right"), int32(HitSegment(0, 1)), 2);
	TestEqual(TEXT("from behind, a hair to the right"), int32(HitSegment(-1, 0.01)), 4);
	TestEqual(TEXT("from behind, a hair to the left"), int32(HitSegment(-1, -0.01)), 4);
	TestEqual(TEXT("from the left"), int32(HitSegment(0, -1)), 6);
	TestEqual(TEXT("a little left of ahead is still ahead"), int32(HitSegment(1, -0.3)), 0);
	TestEqual(TEXT("ahead and to the left"), int32(HitSegment(1, -0.5)), 7);
	TestEqual(TEXT("no direction at all is not a crash"), int32(HitSegment(0, 0)), 0);

	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), ReadGame(D))) return false;
	for (const TPair<FString, FChassisDef>& Entry : D.Chassis)
		for (int32 Pair = 0; Pair < 4; ++Pair)
		{
			const Fit Ft = MakeFit(FrameWithGuns(Entry.Key, Entry.Value, Pair));
			const std::vector<Piece> Cabin = MakeCabin(Ft);
			const FString Who = FString::Printf(TEXT("%s, guns %d"), *Entry.Key, Pair);
			int32 Ring = 0;
			bool bApart = true;
			for (size_t I = 0; I < Cabin.size(); ++I)
			{
				const Piece& A = Cabin[I];
				if (A.Lamp == LampNone) continue;
				Ring += A.Lamp >= LampHit0 && A.Lamp < LampHit0 + HitSegments ? 1 : 0;
				for (size_t J = I + 1; J < Cabin.size(); ++J)
				{
					const Piece& B = Cabin[J];
					if (B.Lamp == LampNone) continue;
					bApart &= !(std::fabs(A.Loc.X - B.Loc.X) < (A.Size.X + B.Size.X) * 0.5 && std::fabs(A.Loc.Y - B.Loc.Y) < (A.Size.Y + B.Size.Y) * 0.5
						&& std::fabs(A.Loc.Z - B.Loc.Z) < (A.Size.Z + B.Size.Z) * 0.5);
				}
			}
			TestEqual(Who + TEXT(": eight lamps in the threat ring"), Ring, int32(HitSegments));
			TestTrue(Who + TEXT(": no console lamp sits on another"), bApart);

			const Glass G = GlassOf(Ft);
			TestTrue(Who + FString::Printf(TEXT(": a pane to crack (%.2f wide, %.2f to %.2f)"), G.U1, G.V0, G.V1), G.U1 > 0.5 && G.V1 - G.V0 > 0.8 && G.Depth > 0.5);
			int32 BadCount = 0, BadRepeat = 0, BadPane = 0;
			for (uint32 Seed = 1; Seed <= 20; ++Seed)
			{
				// hits all over the view, many of them outside the pane: the star is moved onto the glass
				const double U = ((Seed * 37) % 200) / 100.0 - 1.0, V = ((Seed * 53) % 200) / 100.0 - 1.0, Reach = 0.08 + (Seed % 7) * 0.05;
				const std::vector<Piece> Star = MakeCrack(Ft, U, V, Reach, Seed + uint32(Pair) * 100u);
				const std::vector<Piece> Again = MakeCrack(Ft, U, V, Reach, Seed + uint32(Pair) * 100u);
				if (Star.size() < 7 || Star.size() > 24) ++BadCount;
				bool bSame = Star.size() == Again.size(), bInPane = true;
				for (size_t I = 0; I < Star.size(); ++I)
				{
					const Piece& P = Star[I];
					bSame = bSame && Len(P.Loc - Again[I].Loc) < 1e-9 && P.Pitch == Again[I].Pitch && P.Yaw == Again[I].Yaw;
					bInPane &= P.Mat == EMat::Crack && P.Lamp == LampNone && Len(P.Loc) > 0.4; // glass, and not in the pilot's face
					if (P.Size.X <= 0.004) continue; // the chip in the middle
					const double Cp = std::cos(P.Pitch * Pi / 180.0), Sp = std::sin(P.Pitch * Pi / 180.0);
					const V3 Along(Cp * std::cos(P.Yaw * Pi / 180.0), Cp * std::sin(P.Yaw * Pi / 180.0), Sp);
					bInPane &= std::fabs(Along.X) < 0.01;
					for (double End : { -0.5, 0.5 })
					{
						const V3 E = P.Loc + Along * (P.Size.X * End);
						const double Eu = E.Y / (G.Depth * TanH), Ev = E.Z / (G.Depth * TanV);
						bInPane &= std::fabs(E.X - G.Depth) < 0.004 && Eu > G.U0 - 0.02 && Eu < G.U1 + 0.02 && Ev > G.V0 - 0.03 && Ev < G.V1 + 0.03;
					}
				}
				if (!bSame) ++BadRepeat;
				if (!bInPane) ++BadPane;
			}
			TestEqual(Who + TEXT(": stars that are not a chip with rays and rungs"), BadCount, 0);
			TestEqual(Who + TEXT(": stars that come out differently the second time"), BadRepeat, 0);
			TestEqual(Who + TEXT(": stars with a crack outside the pane or off the glass"), BadPane, 0);

			// a harder hit cracks further
			auto Spread = [&Ft](double Reach)
			{
				double Most = 0;
				const std::vector<Piece> Star = MakeCrack(Ft, 0.0, 0.1, Reach, 7u);
				for (const Piece& P : Star) Most = std::max(Most, Len(P.Loc - Star[0].Loc));
				return Most;
			};
			TestTrue(Who + FString::Printf(TEXT(": a heavy hit cracks further than a light one (%.2f against %.2f m)"), Spread(0.30), Spread(0.07)), Spread(0.30) > Spread(0.07) * 2.0);
		}
	return true;
}

// The pilot's head: a kick dies away, lands in the same place at any frame rate, and never runs off.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotCockpitMotionTest, "RobotDuel.Cockpit.Motion", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotCockpitMotionTest::RunTest(const FString&)
{
	using namespace RDCab;
	double Peaks[4] = { 0, 0, 0, 0 };
	const double Rates[4] = { 20.0, 30.0, 60.0, 240.0 };
	for (int32 R = 0; R < 4; ++R)
	{
		double X = 0, V = 2.0;
		for (double T = 0; T < 1.5; T += 1.0 / Rates[R]) { Spring(X, V, 0, 0, 18, 0.6, 1.0 / Rates[R]); Peaks[R] = FMath::Max(Peaks[R], FMath::Abs(X)); }
		TestTrue(FString::Printf(TEXT("at %.0f frames a second the head is back at rest"), Rates[R]), FMath::Abs(X) < 0.001 && FMath::Abs(V) < 0.01);
		TestTrue(FString::Printf(TEXT("at %.0f frames a second the kick is the designed size"), Rates[R]), Peaks[R] > 0.03 && Peaks[R] < 0.07);
	}
	TestTrue(TEXT("the kick is the same size at 20 and at 240 frames a second"), FMath::Abs(Peaks[0] - Peaks[3]) < 0.006);
	double X = 0, V = 0;
	Spring(X, V, 0, 1000.0, 18, 0.6, 5.0); // a hitch of five seconds with something pushing hard
	TestTrue(FString::Printf(TEXT("a long hitch does not throw the head away (%.2f)"), X), FMath::IsFinite(X) && FMath::IsFinite(V) && FMath::Abs(X) < 10.0);

	TestTrue(TEXT("a siege shell kicks harder than a machine gun round"), Recoil("shell", 160, 1, 90) > Recoil("bullet", 6, 1, 0.6) * 5.0);
	TestTrue(TEXT("a beam does not kick"), Recoil("beam", 50, 1, 0) < 0.05);
	TestTrue(TEXT("a rocket leaves most of its push behind"), Recoil("rocket", 30, 1, 55) < Recoil("shell", 30, 1, 55) * 0.5);
	TestTrue(TEXT("kicks and jolts stay in range"), Recoil("shell", 1e6, 12, 1e6) <= 1.0 && Jolt(1e6) <= 1.3 && Jolt(0) > 0.0);
	return true;
}

// What the pilot hears is made in code: it has to be there, stay in range and react to what the robot does.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotCockpitSoundTest, "RobotDuel.Cockpit.Sound", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotCockpitSoundTest::RunTest(const FString&)
{
	auto Level = [](const TArray<int16>& Pcm, int32 From)
	{
		double Sum = 0.0;
		for (int32 I = From; I < Pcm.Num(); ++I) Sum += double(Pcm[I]) * double(Pcm[I]);
		return Pcm.Num() > From ? FMath::Sqrt(Sum / double(Pcm.Num() - From)) / 32768.0 : 0.0;
	};
	auto Peak = [](const TArray<int16>& Pcm)
	{
		int32 P = 0;
		for (const int16 S : Pcm) P = FMath::Max(P, FMath::Abs(int32(S)));
		return P;
	};
	const int32 Second = FRobotCabinSound::Rate;

	FRobotCabinMix Idle, Turning = Idle, Running = Idle;
	Turning.TorsoRate = 1.f;
	Running.Power = 1.f; Running.Speed = 1.f; Running.HullRate = 0.6f;
	TArray<int16> A, B, C;
	FRobotCabinLoop().Render(Idle, Second, A);
	FRobotCabinLoop().Render(Turning, Second, B);
	FRobotCabinLoop().Render(Running, Second, C);
	TestEqual(TEXT("a second of the loop is a second long"), A.Num(), Second);
	const double Quiet = Level(A, Second / 4), Twist = Level(B, Second / 4), Run = Level(C, Second / 4);
	TestTrue(FString::Printf(TEXT("the reactor hums at rest (%.3f)"), Quiet), Quiet > 0.004 && Quiet < 0.2);
	TestTrue(FString::Printf(TEXT("turning the torso is heard over the hum (%.3f against %.3f)"), Twist, Quiet), Twist > Quiet * 1.15);
	TestTrue(FString::Printf(TEXT("running is louder than standing (%.3f against %.3f)"), Run, Quiet), Run > Quiet * 1.15);
	TestTrue(TEXT("the loop leaves headroom"), Peak(A) < 30000 && Peak(B) < 30000 && Peak(C) < 30000);

	// topped up in small pieces, as the game does it, the loop has no steps where the pieces join
	FRobotCabinLoop Pieces;
	TArray<int16> Joined;
	for (int32 I = 0; I < 100; ++I) Pieces.Render(Running, 441, Joined);
	int32 Jump = 0;
	for (int32 I = 1; I < Joined.Num(); ++I) Jump = FMath::Max(Jump, FMath::Abs(int32(Joined[I]) - int32(Joined[I - 1])));
	TestTrue(FString::Printf(TEXT("no clicks between pieces (largest step %d)"), Jump), Jump < 3000);

	for (int32 K = 0; K < int32(ERobotCabinShot::Count); ++K)
	{
		const TArray<int16>& Shot = FRobotCabinSound::Shot(ERobotCabinShot(K));
		TestTrue(FString::Printf(TEXT("one-shot %d is a short sound"), K), Shot.Num() > Second / 50 && Shot.Num() < Second * 2);
		TestTrue(FString::Printf(TEXT("one-shot %d can be heard and does not clip"), K), Peak(Shot) > 3000 && Peak(Shot) < 32700);
		TestTrue(FString::Printf(TEXT("one-shot %d ends quietly"), K), Shot.Num() > 0 && FMath::Abs(int32(Shot.Last())) < 1500);
	}
	TestTrue(TEXT("a heavy gun thumps longer than a light one"),
		FRobotCabinSound::Shot(ERobotCabinShot::ThumpLarge).Num() > FRobotCabinSound::Shot(ERobotCabinShot::ThumpSmall).Num());
	return true;
}

// The gun slides back in its cradle when it fires: far enough to see, never further than planned, back in battery
// before the next aimed shot, and the same at any frame rate.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotGunFeelTest, "RobotDuel.Weapons.GunFeel", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotGunFeelTest::RunTest(const FString&)
{
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), ReadGame(D))) return false;
	int32 Sliding = 0, Actions = 0, Brass = 0;
	for (const TPair<FString, FWeaponDef>& Entry : D.Weapons)
	{
		const FWeaponDef& W = Entry.Value;
		const float K = FRobotGunFeel::Kick(W), Travel = FRobotGunFeel::TravelCm(K, W.Kind == TEXT("rocket"));
		const bool bAction = FRobotGunFeel::HasAction(W.Kind, K);
		if (bAction) ++Actions;
		if (W.Kind != TEXT("bullet") && W.Kind != TEXT("shell") && W.Kind != TEXT("rail")) TestFalse(Entry.Key + TEXT(": no breech to hear"), bAction);
		const FVector2D Case = FRobotGunFeel::CaseSize(W); // length and diameter of the spent case (m)
		if (W.Kind == TEXT("bullet") || W.Kind == TEXT("shell"))
		{
			++Brass;
			TestTrue(Entry.Key + FString::Printf(TEXT(": a case big enough to see and small enough to be one (%.0f x %.0f mm)"), Case.X * 1000.0, Case.Y * 1000.0),
				Case.Y >= 0.0299 && Case.Y <= 0.2001 && Case.X >= Case.Y * 2.0 && Case.X <= Case.Y * 3.5);
		}
		else TestTrue(Entry.Key + TEXT(": nothing to throw out"), Case.IsZero());
		TestTrue(Entry.Key + TEXT(": kick in range"), K >= 0.03f && K <= 1.f);
		TestTrue(Entry.Key + FString::Printf(TEXT(": slide between nothing and a hand's breadth (%.1f cm)"), Travel), Travel >= 0.f && Travel <= 26.f);
		if (W.Kind == TEXT("beam") || W.Kind == TEXT("arc") || W.Kind == TEXT("flame")) TestEqual(Entry.Key + TEXT(": nothing to throw back"), Travel, 0.f);
		else { TestTrue(Entry.Key + FString::Printf(TEXT(": the slide can be seen (%.1f cm)"), Travel), Travel >= 1.f); ++Sliding; }
		if (Travel <= 0.f) continue;
		const float Return = FRobotGunFeel::ReturnRate(K);
		for (const float Fps : { 30.f, 60.f, 144.f })
		{
			float X = 0.f, Push = 1.f, Most = 0.f, Early = 0.f, Home = -1.f;
			for (float T = 0.f; T < 1.2f; T += 1.f / Fps)
			{
				FRobotGunFeel::Slide(X, Push, Travel, Return, 1.f / Fps);
				Most = FMath::Max(Most, X);
				if (T < 0.07f) Early = FMath::Max(Early, X);
				if (Home < 0.f && Push <= 0.f && X < Travel * 0.2f) Home = T + 1.f / Fps; // where the game sounds the clack
			}
			// the barrel is heard to come home as a second beat after the shot, and before the gun fires again
			if (bAction)
				TestTrue(Entry.Key + FString::Printf(TEXT(": the barrel clacks home %.2f s after the shot at %.0f fps"), Home, Fps),
					Home > 0.05f && Home < 0.45f && Home < 1.f / FMath::Max(0.1f, W.FireRate));
			TestTrue(Entry.Key + FString::Printf(TEXT(": thrown back at once at %.0f fps (%.1f of %.1f cm)"), Fps, Early, Travel), Early >= Travel * 0.85f);
			TestTrue(Entry.Key + FString::Printf(TEXT(": never past its stop at %.0f fps"), Fps), Most <= Travel + 0.001f);
			TestTrue(Entry.Key + FString::Printf(TEXT(": back in battery at %.0f fps (%.2f cm left)"), Fps, X), X < Travel * 0.05f);
		}
	}
	TestTrue(TEXT("most guns have a slide"), Sliding > D.Weapons.Num() / 2);
	TestTrue(FString::Printf(TEXT("the heavy guns have an action to hear (%d of %d)"), Actions, D.Weapons.Num()), Actions >= 8 && Actions < Sliding);
	TestTrue(TEXT("a machine gun has none, a siege gun has"), !FRobotGunFeel::HasAction(TEXT("bullet"), 0.08f) && FRobotGunFeel::HasAction(TEXT("shell"), 0.9f));
	TestTrue(TEXT("a heavier gun clacks lower"), FRobotGunFeel::ActionPitch(0.9f) < FRobotGunFeel::ActionPitch(0.2f) && FRobotGunFeel::ActionPitch(1.f) >= 0.5f);
	// spent cases: the powder guns throw them, bigger for a bigger round
	TestTrue(FString::Printf(TEXT("the powder guns throw brass (%d of %d)"), Brass, D.Weapons.Num()), Brass >= 10 && Brass < D.Weapons.Num());
	FWeaponDef Light, Heavy, Slug;
	Light.Kind = Heavy.Kind = TEXT("bullet"); Slug.Kind = TEXT("rail");
	Light.Damage = 6.f; Heavy.Damage = 65.f; Slug.Damage = 65.f;
	TestTrue(TEXT("a siege round leaves a bigger case than a machine gun round"), FRobotGunFeel::CaseSize(Heavy).Y > FRobotGunFeel::CaseSize(Light).Y * 1.5);
	TestTrue(TEXT("a rail slug leaves none"), FRobotGunFeel::CaseSize(Slug).IsZero());
	// hot barrels: nothing while the gun is cool, then dull red, orange, and bright yellow at the limit
	TestTrue(TEXT("a cool barrel does not glow"), FRobotGunFeel::HeatGlow(0.f) <= 0.f && FRobotGunFeel::HeatGlow(0.3f) <= 0.f && FRobotGunFeel::HotColor(0.f).R <= 0.f);
	TestTrue(TEXT("a gun at its limit glows fully"), FRobotGunFeel::HeatGlow(0.95f) >= 1.f && FRobotGunFeel::HeatGlow(1.5f) >= 1.f);
	float Dimmer = 0.f;
	bool bBrighter = true, bWarm = true;
	for (int32 Step = 7; Step <= 19; ++Step) // from just warm to the limit
	{
		const FLinearColor Shade = FRobotGunFeel::HotColor(FRobotGunFeel::HeatGlow(Step * 0.05f));
		bBrighter &= Shade.R > Dimmer;
		bWarm &= Shade.R >= Shade.G && Shade.G >= Shade.B;
		Dimmer = Shade.R;
	}
	TestTrue(TEXT("the hotter the barrel the brighter it glows"), bBrighter);
	TestTrue(TEXT("the glow runs from red through orange to yellow, never blue"), bWarm);
	TestTrue(TEXT("a barrel about to lock out is bright enough to bloom"), FRobotGunFeel::HotColor(1.f).R > 3.f && FRobotGunFeel::HotColor(0.15f).R < 0.4f);
	// a paused game moves nothing
	float X = 3.f, Push = 1.f;
	FRobotGunFeel::Slide(X, Push, 10.f, 12.f, 0.f);
	TestTrue(TEXT("no time, no movement"), X == 3.f && Push == 1.f);
	TestTrue(TEXT("a heavier gun comes back further and settles more slowly"),
		FRobotGunFeel::TravelCm(0.9f, false) > FRobotGunFeel::TravelCm(0.1f, false) * 3.f && FRobotGunFeel::ReturnRate(0.9f) < FRobotGunFeel::ReturnRate(0.1f));
	return true;
}
#endif
