// Footsteps, leg servos, reactor hum and track noise: the mix has to follow the robot's weight and build, and every
// clip the game can ask for has to be in the bank, short, unclipped and (for the loops) seamless.
#include "RobotTread.h"
#include "RobotFx.h"
#include "RobotDuelData.h"
#include "RobotDuelTypes.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	bool ReadTreadGame(FRobotDuelData& D)
	{
		FString Json;
		return FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0);
	}

	/** A clip as Tools/make_step_sounds.py writes it: 44-byte header, mono, 16 bit. */
	bool ReadClip(const FString& Name, TArray<int16>& Pcm, int32& Rate)
	{
		TArray<uint8> B;
		if (!FFileHelper::LoadFileToArray(B, *(FPaths::ProjectContentDir() / TEXT("Audio") / (Name + TEXT(".wav"))), FILEREAD_Silent)) return false;
		if (B.Num() < 46 || FMemory::Memcmp(B.GetData(), "RIFF", 4) != 0 || FMemory::Memcmp(B.GetData() + 8, "WAVEfmt ", 8) != 0 || FMemory::Memcmp(B.GetData() + 36, "data", 4) != 0) return false;
		auto U16 = [&B](int32 I) { return int32(B[I]) | (int32(B[I + 1]) << 8); };
		if (U16(20) != 1 || U16(22) != 1 || U16(34) != 16) return false; // PCM, mono, 16 bit
		Rate = U16(24) | (U16(26) << 16);
		const int32 N = (B.Num() - 44) / 2;
		Pcm.SetNumUninitialized(N);
		FMemory::Memcpy(Pcm.GetData(), B.GetData() + 44, SIZE_T(N) * 2);
		return N > 0;
	}

	int32 ClipPeak(const TArray<int16>& Pcm)
	{
		int32 P = 0;
		for (const int16 S : Pcm) P = FMath::Max(P, FMath::Abs(int32(S)));
		return P;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotTreadMixTest, "RobotDuel.Tread.Mix", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotTreadMixTest::RunTest(const FString&)
{
	using M = FRobotTreadMix;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), ReadTreadGame(D))) return false;

	// every frame has a voice of its own, inside a narrow band
	TSet<int32> Voices;
	for (const TPair<FString, FChassisDef>& Entry : D.Chassis)
	{
		const float V = M::Voice(Entry.Key);
		TestTrue(FString::Printf(TEXT("%s is tuned within six percent (%.3f)"), *Entry.Key, V), V >= 0.94f && V <= 1.06f);
		TestTrue(FString::Printf(TEXT("%s always has the same voice"), *Entry.Key), M::Voice(Entry.Key) == V);
		Voices.Add(FMath::RoundToInt(V * 500.f));
	}
	TestTrue(FString::Printf(TEXT("the %d frames do not all sound alike (%d voices)"), D.Chassis.Num(), Voices.Num()), Voices.Num() >= D.Chassis.Num() * 2 / 3);

	// weight: a heavy machine lands louder, lower and is heard further; the bank follows the tonnage
	TestTrue(TEXT("26 t walks on the light bank"), FString(M::Weight(26.f)) == TEXT("l"));
	TestTrue(TEXT("50 t walks on the middle bank"), FString(M::Weight(50.f)) == TEXT("m"));
	TestTrue(TEXT("85 t walks on the heavy bank"), FString(M::Weight(85.f)) == TEXT("h"));
	const FString Frame = TEXT("brawler");
	const M::FLayer GL = M::GroundLayer(26.f, Frame, 4.f), GH = M::GroundLayer(85.f, Frame, 4.f);
	const M::FLayer ML = M::MechLayer(26.f, Frame, 4.f), MH = M::MechLayer(85.f, Frame, 4.f);
	const M::FLayer HL = M::HumLayer(26.f, Frame, 0.5f), HH = M::HumLayer(85.f, Frame, 0.5f);
	TestTrue(TEXT("a heavy footfall is louder"), GH.Vol > GL.Vol * 1.4f && MH.Vol > ML.Vol * 1.2f);
	TestTrue(TEXT("a heavy footfall carries further"), GH.RangeM > GL.RangeM + 15.f);
	TestTrue(TEXT("a heavy foot's mechanism rings lower"), MH.Pitch < ML.Pitch * 0.9f);
	TestTrue(TEXT("a heavy reactor hums lower and stronger"), HH.Pitch < HL.Pitch * 0.92f && HH.Vol > HL.Vol);
	TestTrue(TEXT("inside a weight class the heavier machine is tuned lower"), M::GroundLayer(58.f, Frame, 4.f).Pitch < M::GroundLayer(40.f, Frame, 4.f).Pitch);

	// loudness: the old single clank played at full volume for anything over 45 t
	const M::FLayer GMax = M::GroundLayer(200.f, Frame, 1.f), MMax = M::MechLayer(200.f, Frame, 1.f);
	TestTrue(FString::Printf(TEXT("the loudest footfall leaves headroom (%.2f + %.2f)"), GMax.Vol, MMax.Vol), GMax.Vol <= 0.7f && GMax.Vol + MMax.Vol <= 1.05f);
	TestTrue(TEXT("a quick patter is quieter per step than a slow tread"), M::CadenceGain(8.f) < M::CadenceGain(3.f) && M::CadenceGain(100.f) >= 0.7f && M::CadenceGain(0.f) <= 1.f);
	TestTrue(TEXT("the hum stays under the footsteps"), M::HumLayer(55.f, Frame, 1.f).Vol < M::GroundLayer(55.f, Frame, 5.f).Vol);
	TestTrue(TEXT("the hum rises with the load"), M::HumLayer(55.f, Frame, 1.f).Vol > M::HumLayer(55.f, Frame, 0.f).Vol && M::HumLayer(55.f, Frame, 1.f).Pitch > M::HumLayer(55.f, Frame, 0.f).Pitch);

	// the swing: a quick leg whines higher than a slow one, within what a clip can be stretched
	const M::FLayer Quick = M::ServoLayer(26.f, Frame, TEXT("strider"), 0.15f), Slow = M::ServoLayer(26.f, Frame, TEXT("strider"), 0.30f);
	TestTrue(TEXT("a quick swing is pitched above a slow one"), Quick.Pitch > Slow.Pitch * 1.2f);
	for (const float Swing : { 0.001f, 0.1f, 0.3f, 5.f })
	{
		const float P = M::ServoLayer(90.f, TEXT("titan"), TEXT("walker"), Swing).Pitch;
		TestTrue(FString::Printf(TEXT("a swing of %.3f s keeps the servo in range (%.2f)"), Swing, P), P > 0.5f && P < 2.f);
	}

	// ground and prints
	TestTrue(TEXT("asphalt is hard"), M::Ground(ERobotImpactSurface::Asphalt) == ERobotGround::Hard);
	TestTrue(TEXT("concrete is hard"), M::Ground(ERobotImpactSurface::Concrete) == ERobotGround::Hard);
	TestTrue(TEXT("ice is hard"), M::Ground(ERobotImpactSurface::Ice) == ERobotGround::Hard);
	TestTrue(TEXT("earth is soil"), M::Ground(ERobotImpactSurface::Soil) == ERobotGround::Soil);
	TestTrue(TEXT("snow is snow"), M::Ground(ERobotImpactSurface::Snow) == ERobotGround::Snow);
	TestTrue(TEXT("a steel deck is metal"), M::Ground(ERobotImpactSurface::Metal) == ERobotGround::Metal);
	TestTrue(TEXT("earth and snow take a print"), M::TakesPrint(ERobotImpactSurface::Soil) && M::TakesPrint(ERobotImpactSurface::Snow));
	TestTrue(TEXT("asphalt, concrete, metal and ice do not"), !M::TakesPrint(ERobotImpactSurface::Asphalt) && !M::TakesPrint(ERobotImpactSurface::Concrete) && !M::TakesPrint(ERobotImpactSurface::Metal) && !M::TakesPrint(ERobotImpactSurface::Ice));

	// how the ground holds a foot (RobotGait.h): hard ground holds it fast, whatever else is said about it
	for (const ERobotImpactSurface Hard : { ERobotImpactSurface::Asphalt, ERobotImpactSurface::Concrete, ERobotImpactSurface::Brick, ERobotImpactSurface::Metal, ERobotImpactSurface::Wood, ERobotImpactSurface::Glass })
		TestTrue(FString::Printf(TEXT("hard surface %d holds a foot fast"), int32(Hard)), M::Footing(Hard, false, 0.f) == ERobotFooting::Firm && M::Footing(Hard, true, 1.f) == ERobotFooting::Firm);
	TestTrue(TEXT("grown-over earth is turf"), M::Footing(ERobotImpactSurface::Soil, false, 0.2f) == ERobotFooting::Turf);
	TestTrue(TEXT("bare wet earth is mud"), M::Footing(ERobotImpactSurface::Soil, false, 0.8f) == ERobotFooting::Mud);
	TestTrue(TEXT("loose sand is sand"), M::Footing(ERobotImpactSurface::Soil, true, 0.f) == ERobotFooting::Sand);
	TestTrue(TEXT("snow is snow and ice is ice"), M::Footing(ERobotImpactSurface::Snow, false, 0.f) == ERobotFooting::Snow && M::Footing(ERobotImpactSurface::Ice, false, 0.f) == ERobotFooting::Ice);

	// running gear without feet
	TestTrue(TEXT("standing tracks are silent, rolling ones are not"), M::GearLayer(60.f, Frame, TEXT("tracks"), 0.f).Vol < 0.001f && M::GearLayer(60.f, Frame, TEXT("tracks"), 1.f).Vol > 0.2f);
	TestTrue(TEXT("hover pods are heard even at rest"), M::GearLayer(30.f, Frame, TEXT("hover"), 0.f).Vol > 0.05f);
	for (const TPair<FString, FLegsDef>& Entry : D.Legs)
	{
		const bool bSteps = Entry.Key != TEXT("tracks") && Entry.Key != TEXT("hover");
		TestTrue(FString::Printf(TEXT("%s: feet step, running gear runs"), *Entry.Key), (M::GearLayer(50.f, Frame, Entry.Key, 1.f).Vol <= 0.f) == bSteps);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotTreadBankTest, "RobotDuel.Tread.Bank", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotTreadBankTest::RunTest(const FString&)
{
	using M = FRobotTreadMix;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), ReadTreadGame(D))) return false;

	auto OneShot = [this](const FString& Name, float MinSec, float MaxSec)
	{
		for (int32 Take = 1; Take <= 2; ++Take)
		{
			TArray<int16> Pcm; int32 Rate = 0;
			const FString File = FString::Printf(TEXT("%s_v%d"), *Name, Take);
			if (!TestTrue(FString::Printf(TEXT("%s is in the bank"), *File), ReadClip(File, Pcm, Rate))) continue;
			const float Sec = float(Pcm.Num()) / float(FMath::Max(1, Rate));
			TestTrue(FString::Printf(TEXT("%s is 44.1 kHz"), *File), Rate == 44100);
			TestTrue(FString::Printf(TEXT("%s is a short sound (%.2f s)"), *File, Sec), Sec >= MinSec && Sec <= MaxSec);
			TestTrue(FString::Printf(TEXT("%s can be heard and does not clip (%d)"), *File, ClipPeak(Pcm)), ClipPeak(Pcm) > 6000 && ClipPeak(Pcm) < 30000);
			TestTrue(FString::Printf(TEXT("%s ends quietly"), *File), FMath::Abs(int32(Pcm.Last())) < 1500);
		}
	};
	auto Loop = [this](const FString& Name)
	{
		TArray<int16> Pcm; int32 Rate = 0;
		if (!TestTrue(FString::Printf(TEXT("%s is in the bank"), *Name), ReadClip(Name, Pcm, Rate))) return;
		const float Sec = float(Pcm.Num()) / float(FMath::Max(1, Rate));
		TestTrue(FString::Printf(TEXT("%s is long enough not to sound like a loop (%.1f s)"), *Name, Sec), Rate == 44100 && Sec >= 1.5f && Sec <= 6.f);
		TestTrue(FString::Printf(TEXT("%s leaves headroom (%d)"), *Name, ClipPeak(Pcm)), ClipPeak(Pcm) > 6000 && ClipPeak(Pcm) < 30000);
		int32 Step = 0;
		for (int32 I = 1; I < Pcm.Num(); ++I) Step = FMath::Max(Step, FMath::Abs(int32(Pcm[I]) - int32(Pcm[I - 1])));
		const int32 Seam = FMath::Abs(int32(Pcm[0]) - int32(Pcm.Last()));
		TestTrue(FString::Printf(TEXT("%s joins its own start without a click (seam %d, largest step inside %d)"), *Name, Seam, Step), Seam <= Step + 64);
	};

	// every clip the game can ask for: each ground under each weight, each kind of leg, each reactor
	for (const ERobotGround G : { ERobotGround::Hard, ERobotGround::Soil, ERobotGround::Snow, ERobotGround::Metal })
		for (const float MassT : { 26.f, 50.f, 85.f })
			OneShot(FString::Printf(TEXT("step_%s_%s"), M::GroundName(G), M::Weight(MassT)), 0.15f, 1.f);
	TSet<FString> LegKinds;
	for (const TPair<FString, FLegsDef>& Entry : D.Legs)
		if (Entry.Key != TEXT("tracks") && Entry.Key != TEXT("hover")) LegKinds.Add(M::LegsName(Entry.Key));
	TestTrue(TEXT("walker, strider and feline legs each have their own sound"), LegKinds.Num() >= 3);
	for (const FString& Legs : LegKinds)
	{
		OneShot(FString::Printf(TEXT("step_mech_%s"), *Legs), 0.15f, 0.7f);
		OneShot(FString::Printf(TEXT("leg_servo_%s"), *Legs), 0.10f, 0.4f);
	}
	for (const TPair<FString, FReactorDef>& Entry : D.Reactors) Loop(FString::Printf(TEXT("hum_%s"), *Entry.Key));
	Loop(TEXT("tracks_loop"));
	Loop(TEXT("hover_loop"));
	return true;
}

#endif
