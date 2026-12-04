// Cockpit view and gun feel, checked without a picture: the numbers a screenshot would show.
#include "RobotCockpit.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotCockpitShapes.h"
#include "RobotGlassShapes.h"
#include "RobotCabinShell.h"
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
			for (const Piece& P : Cabin) Lamps += P.Lamp >= 0 && P.Lamp < LampGuide ? 1 : 0;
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

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotCockpitLightingTest, "RobotDuel.Cockpit.Lighting", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotCockpitLightingTest::RunTest(const FString&)
{
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), ReadGame(D))) return false;
	for (const TPair<FString, FChassisDef>& Entry : D.Chassis)
	{
		const RDCab::Fit Fit = RDCab::MakeFit(FrameWithGuns(Entry.Key, Entry.Value, 0));
		std::vector<RDCab::Piece> Diffusers;
		std::vector<RDCab::Piece> Structure;
		for (const RDCab::Piece& P : RDCab::MakeCabin(Fit)) if (P.Mat != RDCab::EMat::Lamp) Structure.push_back(P);
		int32 Circuits[3] = { 0, 0, 0 };
		for (const RDCab::Piece& P : RDCab::MakeCabin(Fit))
		{
			if (P.Lamp < RDCab::LampGuide) continue;
			TestTrue(Entry.Key + TEXT(": service diffuser belongs to one of the three bounded circuits"), P.Lamp <= RDCab::LampService);
			if (P.Lamp > RDCab::LampService) continue;
			++Circuits[P.Lamp - RDCab::LampGuide];
			TestTrue(Entry.Key + TEXT(": diffuser geometry is finite, narrow and in front of the pilot"),
				std::isfinite(P.Loc.X) && std::isfinite(P.Loc.Y) && std::isfinite(P.Loc.Z)
				&& std::isfinite(P.Pitch) && std::isfinite(P.Yaw) && P.Loc.X > 0.3
				&& P.Size.X > 0 && P.Size.Y > 0 && P.Size.Z > 0 && std::min(P.Size.Y, P.Size.Z) <= 0.012);
			Diffusers.push_back(P);
			TestTrue(Entry.Key + TEXT(": the recessed diffuser has a physical supporting channel immediately behind it"),
				RDCab::Blocked(Structure, RDCab::V3(), P.Loc * (1.0 + 0.04 / std::max(0.01, RDCab::Len(P.Loc)))));
		}
		for (int32 I = 0; I < 3; ++I)
		{
			TestTrue(Entry.Key + FString::Printf(TEXT(": circuit %d has a bounded set of authored diffuser segments"), I), Circuits[I] >= 1 && Circuits[I] <= 16);
			TestTrue(Entry.Key + FString::Printf(TEXT(": circuit %d bakes into one material mesh"), I), RDCab::MakeLightingShell(Fit, RDCab::LampGuide + I).T.size() > 0);
		}
		bool Clear = true;
		for (int32 X = -3; X <= 3; ++X)
			for (int32 Y = -2; Y <= 3; ++Y)
				Clear &= !RDCab::Blocked(Diffusers, RDCab::V3(), RDCab::Builder::At(X * 0.1, Y * 0.1 + 0.05, 30.0));
		TestTrue(Entry.Key + TEXT(": no diffuser crosses the central target aperture"), Clear);
	}
	return true;
}

// Compare the actual projected structure, not style names or paint. The old shared family layouts made the
// Scout/Raider, cupola frames and heavy collar frames indistinguishable from the seat. Every current hull now
// needs a visibly different outline while retaining the target/gun clearance checked above.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotCockpitIdentityTest, "RobotDuel.Cockpit.Identity", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotCockpitIdentityTest::RunTest(const FString&)
{
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), ReadGame(D))) return false;
	TArray<FString> Names;
	TArray<TArray<uint8>> Masks;
	constexpr int32 Width = 80, Height = 45;
	for (const TPair<FString, FChassisDef>& Entry : D.Chassis)
	{
		const RDCab::Fit Fit = RDCab::MakeFit(FrameWithGuns(Entry.Key, Entry.Value, 0));
		TestEqual(Entry.Key + TEXT(": the fitted room retains its hull identity"), FString(UTF8_TO_TCHAR(Fit.Chassis.c_str())), Entry.Key);
		const std::vector<RDCab::Piece> Cabin = RDCab::MakeCabin(Fit);
		TArray<uint8> Mask;
		Mask.Reserve(Width * Height);
		for (int32 Y = 0; Y < Height; ++Y)
			for (int32 X = 0; X < Width; ++X)
				Mask.Add(RDCab::Blocked(Cabin, RDCab::V3(), RDCab::Builder::At((X + 0.5) / Width * 2.0 - 1.0, (Y + 0.5) / Height * 2.0 - 1.0, 30.0)) ? 1 : 0);
		Names.Add(Entry.Key);
		Masks.Add(MoveTemp(Mask));
	}
	for (int32 A = 0; A < Names.Num(); ++A)
		for (int32 B = A + 1; B < Names.Num(); ++B)
		{
			int32 Different = 0;
			for (int32 I = 0; I < Width * Height; ++I) Different += Masks[A][I] != Masks[B][I] ? 1 : 0;
			TestTrue(FString::Printf(TEXT("%s vs %s: different cabin structure across at least 1.5%% of the view (%d / %d cells)"),
				*Names[A], *Names[B], Different, Width * Height), Different >= Width * Height * 15 / 1000);
		}
	if (const FChassisDef* Titan = D.Chassis.Find(TEXT("titan")))
	{
		const RDCab::Fit Fit = RDCab::MakeFit(FrameWithGuns(TEXT("titan"), *Titan, 0));
		const std::vector<RDCab::Piece> Cabin = RDCab::MakeCabin(Fit);
		TestTrue(TEXT("Titan: a physical vertical separator between the two windscreen panes"),
			RDCab::Blocked(Cabin, RDCab::V3(), RDCab::Builder::At(Fit.DividerU, 0.0, 30.0)));
		TestFalse(TEXT("Titan: the sightline in the pilot's main pane stays clear"),
			RDCab::Blocked(Cabin, RDCab::V3(), RDCab::Builder::At(0.0, 0.0, 30.0)));
		TestFalse(TEXT("Titan: the observation pane beside the separator remains transparent"),
			RDCab::Blocked(Cabin, RDCab::V3(), RDCab::Builder::At(Fit.DividerU + 0.15, 0.0, 30.0)));
		const RDGlass::Pane Pane = RDGlass::PaneOf(Fit);
		double Low = 0;
		TestTrue(TEXT("Titan: the glass mask excludes the metal separator"), RDGlass::Inside(Fit, Pane.DividerY, 0.0, Low) < 0.0);
		TestTrue(TEXT("Titan: both sides of the separator are glass"), RDGlass::Inside(Fit, Pane.DividerY - 0.10, 0.0, Low) > 0.0
			&& RDGlass::Inside(Fit, Pane.DividerY + 0.10, 0.0, Low) > 0.0);
		RDGlass::Canvas Glints[RDGlass::GlintClasses], Grime, Dust;
		for (RDGlass::Canvas& C : Glints) C.Init(384, 192);
		Grime.Init(384, 192); Dust.Init(384, 192);
		RDGlass::Star Star;
		Star.U = Pane.U(Pane.DividerY - 0.08); Star.V = Pane.V(0.0); Star.Reach = 0.6; Star.Seed = 431;
		RDGlass::PaintStar(Glints, Grime, Dust, Pane, Star);
		int32 OppositePanePixels = 0;
		for (const RDGlass::Canvas& C : Glints)
			for (int32 Y = 0; Y < C.H; ++Y)
				for (int32 X = 0; X < C.W; ++X)
					if (Pane.Y((X + 0.5) / C.W) > Pane.DividerY + Pane.DividerWidth * 0.5 + 0.015 && C.Byte(X, Y) != 0) ++OppositePanePixels;
		TestEqual(TEXT("Titan: a crack in the pilot pane does not jump into the observation pane"), OppositePanePixels, 0);
	}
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
				if (A.Lamp == LampNone || A.Lamp >= LampGuide) continue;
				Ring += A.Lamp >= LampHit0 && A.Lamp < LampHit0 + HitSegments ? 1 : 0;
				for (size_t J = I + 1; J < Cabin.size(); ++J)
				{
					const Piece& B = Cabin[J];
					if (B.Lamp == LampNone || B.Lamp >= LampGuide) continue;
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
				// Seven rays can each have three segments, plus seven rungs and the central chip.
				// The narrower Heron pane exposes a valid 25-piece star that the old limit rejected.
				if (Star.size() < 7 || Star.size() > 29) ++BadCount;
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

// The windscreen: dust that lies along the frame and not in the middle, cracks that sort by the way they run and
// light by the angle of the sun, mud that lands and thins out, and a glass that gets dustier only when driven.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotCockpitGlassTest, "RobotDuel.Cockpit.Glass", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotCockpitGlassTest::RunTest(const FString&)
{
	using namespace RDGlass;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), ReadGame(D))) return false;
	for (const TPair<FString, FChassisDef>& Entry : D.Chassis)
	{
		const RDCab::Fit Ft = RDCab::MakeFit(FrameWithGuns(Entry.Key, Entry.Value, 0));
		const Pane P = PaneOf(Ft);
		const FString Who = Entry.Key;
		TestTrue(Who + FString::Printf(TEXT(": a sheet behind the frame (%.2f by %.2f m, %.2f m from the eye)"), P.Width(), P.Height(), P.Depth),
			P.Width() > 1.0 && P.Height() > 0.45 && P.Depth > Ft.Depth && P.Depth < Ft.Depth + 0.035);
		// the opening lies inside the sheet: its corners have pane coordinates between 0 and 1
		const double TopZ = Ft.BrowV * Ft.Depth * TanV, LowZ = Ft.RailV * Ft.Depth * TanV, SideY = (Ft.PillarU + Ft.PillarLean) * Ft.Depth * TanH;
		TestTrue(Who + TEXT(": the sheet reaches under the frame all round"), P.V(TopZ) > 0.0 && P.V(LowZ) < 1.0 && P.U(-SideY) > 0.0 && P.U(SideY) < 1.0);

		Canvas Dust;
		Dust.Init(DustW, DustH);
		PaintDust(Dust, Ft, 5u, 0, Dust.H);
		const double MidZ = (Ft.BrowV + Ft.SillV) * 0.5 * P.Depth * TanV;
		double Mid = 0, Sill = 0, BrowLo = 1, BrowHi = 0;
		int32 N = 0;
		for (double Y = -0.15; Y <= 0.15; Y += 0.01)
			for (double Z = MidZ - 0.08; Z <= MidZ + 0.08; Z += 0.01) { Mid += Dust.Sample(P.U(Y), P.V(Z)); ++N; }
		Mid /= N; N = 0;
		for (double Y = -Ft.ConsoleU * P.Depth * 0.8; Y <= Ft.ConsoleU * P.Depth * 0.8; Y += 0.01) { Sill += Dust.Sample(P.U(Y), P.V(Ft.SillV * P.Depth * TanV + 0.015)); ++N; }
		Sill /= N;
		for (double Y = -Ft.PillarU * Ft.Depth * 0.8; Y <= Ft.PillarU * Ft.Depth * 0.8; Y += 0.01)
		{
			const double V = Dust.Sample(P.U(Y), P.V(TopZ - 0.02));
			BrowLo = FMath::Min(BrowLo, V); BrowHi = FMath::Max(BrowHi, V);
		}
		TestTrue(Who + FString::Printf(TEXT(": the middle of the glass is nearly clean (%.3f)"), Mid), Mid > 0.005 && Mid < 0.12);
		TestTrue(Who + FString::Printf(TEXT(": dust lies thick along the console (%.2f against %.3f in the middle)"), Sill, Mid), Sill > 0.4 && Sill > 4.0 * Mid);
		TestTrue(Who + FString::Printf(TEXT(": the dust under the brow is uneven (%.2f to %.2f)"), BrowLo, BrowHi), BrowHi - BrowLo > 0.08 && BrowLo > Mid);
		// the same seed paints the same glass, another seed another
		Canvas Again, Other;
		Again.Init(DustW, DustH); Other.Init(DustW, DustH);
		PaintDust(Again, Ft, 5u, 200, 210); PaintDust(Other, Ft, 6u, 200, 210);
		int32 Same = 0, Differ = 0;
		for (int32 X = 0; X < DustW; ++X) { Same += Again.Byte(X, 205) == Dust.Byte(X, 205) ? 1 : 0; Differ += Other.Byte(X, 205) != Dust.Byte(X, 205) ? 1 : 0; }
		TestTrue(Who + TEXT(": a robot's glass is dusty the same way every time, and not as another's"), Same == DustW && Differ > DustW / 4);

		// the cabin as solids: something of every material, bevels that stay inside their boxes, fittings out of the view
		for (int32 Pair = 0; Pair < 4; ++Pair)
		{
			const RDCab::Fit Fp = RDCab::MakeFit(FrameWithGuns(Entry.Key, Entry.Value, Pair));
			const std::vector<RDCab::Piece> Cabin = RDCab::MakeCabin(Fp);
			const Pane Pp = PaneOf(Fp);
			int32 Seen = 0, Outside = 0;
			for (RDCab::EMat Mat : { RDCab::EMat::Frame, RDCab::EMat::Panel, RDCab::EMat::Paint })
			{
				TestTrue(Who + FString::Printf(TEXT(", guns %d: a solid of material %d"), Pair, int32(Mat)), RDCab::MakeShell(Fp, Mat).T.size() > 100);
				RDCore::Kit Fittings;
				Fittings.bCollide = false;
				RDCab::AddFittings(Fittings, Fp, Mat);
				for (const RDCore::Tri& Tr : Fittings.T)
					for (const RDCore::V3& V : Tr.P)
					{
						double Low = 0;
						const RDCab::V3 At(V.X, V.Y, V.Z);
						// A visible panel screw is legitimate when its supporting instrument housing is within
						// 2 cm behind it. Any fitting floating over the otherwise clear pane is a regression.
						const RDCab::V3 Behind = At * (1.0 + 0.02 / std::max(0.01, RDCab::Len(At)));
						if (V.X > 0.05 && Inside(Fp, V.Y / V.X * Pp.Depth, V.Z / V.X * Pp.Depth, Low) > 0 && !RDCab::Blocked(Cabin, RDCab::V3(), Behind)) ++Seen;
					}
			}
			for (const RDCab::Piece& Pc : RDCab::MakeCabin(Fp))
			{
				if (Pc.Mat == RDCab::EMat::Lamp) continue;
				RDCore::Kit Box;
				Box.bCollide = false;
				RDCab::AddBevelled(Box, Pc);
				const double Rad = Pi / 180.0, Cp = std::cos(Pc.Pitch * Rad), Sp = std::sin(Pc.Pitch * Rad), Cy = std::cos(Pc.Yaw * Rad), Sy = std::sin(Pc.Yaw * Rad);
				const RDCab::V3 Ax[3] = { RDCab::V3(Cp * Cy, Cp * Sy, Sp), RDCab::V3(-Sy, Cy, 0), RDCab::V3(-Sp * Cy, -Sp * Sy, Cp) };
				const double Half[3] = { Pc.Size.X * 0.5, Pc.Size.Y * 0.5, Pc.Size.Z * 0.5 };
				Outside += Box.T.empty() ? 1 : 0;
				for (const RDCore::Tri& Tr : Box.T)
					for (const RDCore::V3& V : Tr.P)
						for (int32 I = 0; I < 3; ++I)
							Outside += std::fabs(RDCab::Dot(RDCab::V3(V.X - Pc.Loc.X, V.Y - Pc.Loc.Y, V.Z - Pc.Loc.Z), Ax[I])) > Half[I] + 1e-6 ? 1 : 0;
			}
			TestEqual(Who + FString::Printf(TEXT(", guns %d: no fitting floats across an uncovered part of the windscreen"), Pair), Seen, 0);
			TestEqual(Who + FString::Printf(TEXT(", guns %d: every bevelled piece keeps inside the box it was"), Pair), Outside, 0);
		}
	}

	// cracks: a star has rays in every class, grows with the blow, covers little of the glass and repeats
	RDCab::Frame Plain;
	Plain.W = 2.6; Plain.H = 2.4; Plain.D = 2.6;
	const RDCab::Fit Ft = RDCab::MakeFit(Plain);
	const Pane P = PaneOf(Ft);
	double Short = 0, Long = 0;
	for (uint32 Seed = 1; Seed <= 6; ++Seed)
		for (int32 Big = 0; Big < 2; ++Big)
		{
			Canvas Glint[GlintClasses], Grime, Dust, Glint2[GlintClasses], Grime2, Dust2;
			for (Canvas& C : Glint) C.Init(CrackW, CrackH);
			for (Canvas& C : Glint2) C.Init(CrackW, CrackH);
			Grime.Init(DustW, DustH); Dust.Init(DustW, DustH); Grime2.Init(DustW, DustH); Dust2.Init(DustW, DustH);
			Star S;
			S.Reach = Big ? 0.44 : 0.10; S.Seed = Seed; S.U = 0.4; S.V = 0.45;
			const StarStats St = PaintStar(Glint, Grime, Dust, P, S), St2 = PaintStar(Glint2, Grime2, Dust2, P, S);
			(Big ? Long : Short) += St.Length;
			int32 Lit = 0, Differ = 0;
			bool bEvery = true;
			for (int32 K = 0; K < GlintClasses; ++K)
			{
				int32 Mine = 0;
				for (size_t I = 0; I < Glint[K].Px.size(); I += 4) { Mine += Glint[K].Px[I] > 40 ? 1 : 0; Differ += Glint[K].Px[I] != Glint2[K].Px[I] ? 1 : 0; }
				bEvery &= St.PerClass[K] > 0 && Mine > 30;
				Lit += Mine;
			}
			const FString Who = FString::Printf(TEXT("star %u, reach %.2f"), Seed, S.Reach);
			TestTrue(Who + FString::Printf(TEXT(": rays, forks and rungs (%d, %d, %d; %.2f m of crack)"), St.Rays, St.Forks, St.Rungs, St.Length), St.Rays >= 7 && St.Rays <= 12 && St.Length > 0.4 && St.Chips >= 26);
			TestTrue(Who + TEXT(": cracks of every class"), bEvery);
			TestTrue(Who + FString::Printf(TEXT(": cracks are hairlines, not a sheet of white (%d pixels lit)"), Lit), Lit > 300 && Lit < CrackW * CrackH / 50);
			TestTrue(Who + TEXT(": the same blow cracks the same way"), Differ == 0 && St2.Rays == St.Rays);
			TestTrue(Who + TEXT(": a trace in the grime and a frosted spot in the dust"), Grime.Mean() > 0.00005 && Grime.Mean() < 0.01 && Dust.Mean() > 0.0);
		}
	TestTrue(FString::Printf(TEXT("a hard blow cracks further than a light one (%.1f m against %.1f m over six stars)"), Long, Short), Long > 2.0 * Short);
	TestTrue(TEXT("cracks sort into three classes by the way they run, and a crack is the same class from either end"),
		ClassOf(1, 0) != ClassOf(std::cos(Pi / 3), std::sin(Pi / 3)) && ClassOf(1, 0) != ClassOf(std::cos(2 * Pi / 3), std::sin(2 * Pi / 3))
		&& ClassOf(std::cos(Pi / 3), std::sin(Pi / 3)) != ClassOf(std::cos(2 * Pi / 3), std::sin(2 * Pi / 3)) && ClassOf(1, 0) == ClassOf(-1, 0) && ClassOf(0.3, 0.8) == ClassOf(-0.3, -0.8));

	// light: which cracks show depends on where the sun stands; behind the robot or behind a wall none do
	auto SunAt = [](double YawDeg, double UpDeg)
	{
		Light L;
		const double Ry = YawDeg * Pi / 180.0, Ru = UpDeg * Pi / 180.0;
		L.Sun = V3(std::cos(Ru) * std::cos(Ry), std::cos(Ru) * std::sin(Ry), std::sin(Ru));
		return L;
	};
	const V3 Eye(0, 0, 0);
	const Look Right = Shade(P, SunAt(40, 24), Eye, 0.6, 0.3), Left = Shade(P, SunAt(-40, 24), Eye, 0.6, 0.3), High = Shade(P, SunAt(0, 52), Eye, 0.6, 0.3);
	const Look Behind = Shade(P, SunAt(170, 24), Eye, 0.6, 0.3), Off = Shade(P, SunAt(85, 52), Eye, 0.6, 0.3);
	TestTrue(FString::Printf(TEXT("sun up on the right lights the first class of crack (%.2f %.2f %.2f)"), Right.Glint[0].X, Right.Glint[1].X, Right.Glint[2].X),
		Right.Glint[0].X > 1.0 && Right.Glint[0].X > 8.0 * Right.Glint[1].X && Right.Glint[0].X > 8.0 * Right.Glint[2].X);
	TestTrue(FString::Printf(TEXT("sun up on the left lights the third (%.2f %.2f %.2f)"), Left.Glint[0].X, Left.Glint[1].X, Left.Glint[2].X),
		Left.Glint[2].X > 1.0 && Left.Glint[2].X > 8.0 * Left.Glint[1].X && Left.Glint[2].X > 8.0 * Left.Glint[0].X);
	TestTrue(FString::Printf(TEXT("sun high ahead lights the second (%.2f %.2f %.2f)"), High.Glint[0].X, High.Glint[1].X, High.Glint[2].X),
		High.Glint[1].X > 1.0 && High.Glint[1].X > 8.0 * High.Glint[0].X && High.Glint[1].X > 8.0 * High.Glint[2].X);
	for (int32 K = 0; K < GlintClasses; ++K)
	{
		TestTrue(FString::Printf(TEXT("class %d: with the sun behind the robot a crack is all but clear (%.3f)"), K, Behind.Glint[K].X), Behind.Glint[K].X < 0.08);
		TestTrue(FString::Printf(TEXT("class %d: with the sun far off to one side too (%.3f)"), K, Off.Glint[K].X), Off.Glint[K].X < 0.3);
	}
	TestTrue(FString::Printf(TEXT("dust glows with the sun ahead and hardly at all with it behind (%.2f against %.2f)"), High.Dust.X, Behind.Dust.X),
		Shade(P, SunAt(0, 24), Eye, 0.6, 0.3).Dust.X > 4.0 * Behind.Dust.X && Behind.Dust.X > 0.0);
	TestTrue(TEXT("more dust glows more and hides more"), Shade(P, SunAt(0, 24), Eye, 1.0, 0.3).Dust.X > 1.5 * Shade(P, SunAt(0, 24), Eye, 0.6, 0.3).Dust.X
		&& Shade(P, SunAt(0, 24), Eye, 1.0, 0.3).DustCover > Right.DustCover && Shade(P, SunAt(0, 24), Eye, 1.0, 0.3).DustCover < 0.7);
	Light Hidden = SunAt(40, 24);
	Hidden.SunSeen = 0;
	const Look Shadow = Shade(P, Hidden, Eye, 0.6, 0.3);
	TestTrue(TEXT("behind a building there is no glint and no glare"), Shadow.Glint[0].X < 0.08 && Shadow.GlareSize == 0.0 && Shadow.Dust.X < 0.5 * Right.Dust.X);
	Light Fire = SunAt(170, 24);
	Fire.Flash = V3(2.4, 1.7, 1.0);
	const Look Flashed = Shade(P, Fire, Eye, 0.6, 0.3);
	TestTrue(TEXT("a muzzle flash lights the dust and every crack for a moment"),
		Flashed.Dust.X > 3.0 * Behind.Dust.X && Flashed.Glint[0].X > 1.0 && Flashed.Glint[1].X > 1.0 && Flashed.Glint[2].X > 1.0);
	const Look Sunward = Shade(P, SunAt(20, 15), Eye, 0.8, 0.7), Cleaner = Shade(P, SunAt(20, 15), Eye, 0.8, 0.05);
	TestTrue(FString::Printf(TEXT("the sun glares through dirty glass, wider and brighter the dirtier (%.2f m against %.2f m)"), Sunward.GlareSize, Cleaner.GlareSize),
		Sunward.GlareSize > Cleaner.GlareSize && Cleaner.GlareSize > 0.3 && Sunward.Glare.X > 2.0 * Cleaner.Glare.X
		&& Sunward.GlareU > 0.5 && Sunward.GlareU < 1.0 && Sunward.GlareV > 0.0 && Sunward.GlareV < 0.6);

	// dirt: the glass gets dusty by being driven; the ground throws a speck every seventy metres or so; mud thins out
	Soil Driven, Parked;
	int32 Specks = 0, Idle = 0;
	for (int32 I = 0; I < 6000; ++I) { Specks += Driven.Drive(10.0, 0.01, 1.0) ? 1 : 0; Idle += Parked.Drive(0.0, 0.01, 1.0) ? 1 : 0; }
	TestTrue(FString::Printf(TEXT("600 m of driving: dust %.2f, %d specks; a minute parked: dust %.3f"), Driven.Dust, Specks, Parked.Dust),
		Driven.Dust > 0.40 && Driven.Dust < 0.6 && Specks >= 7 && Specks <= 9 && Idle == 0 && Parked.Dust < 0.36);
	for (int32 I = 0; I < 200000; ++I) Driven.Drive(12.0, 0.02, 1.6);
	TestTrue(TEXT("dust stops at full"), Driven.Dust <= 1.0 && Driven.Dust > 0.99);
	Canvas Mud;
	Mud.Init(DustW, DustH);
	PaintSplat(Mud, P, 0.5, 0.5, 0.05, 1.0, 3u);
	const double Wet = Mud.Mean();
	Mud.Fade(0.7);
	TestTrue(FString::Printf(TEXT("a splat covers a little of the glass (%.4f) and thins out when shaken off (%.4f)"), Wet, Mud.Mean()), Wet > 0.0005 && Wet < 0.01 && Mud.Mean() < 0.8 * Wet && Mud.Mean() > 0.5 * Wet);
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
