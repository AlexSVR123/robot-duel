// The Cutter's continuous sound and the per-weapon blast hits: every clip Tools/make_beam_sounds.py writes has to be
// in the bank, unclipped and (for the loops) seamless, and a rocket, a grenade and a plasma bolt must no longer land
// on the same explosion.
#include "RobotSound.h"
#include "RobotDuelData.h"
#include "RobotDuelTypes.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

#if WITH_DEV_AUTOMATION_TESTS

namespace
{
	bool ReadBeamGame(FRobotDuelData& D)
	{
		FString Json;
		return FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0);
	}

	/** A clip as the generators write it: 44-byte header, mono, 16 bit. */
	bool ReadBeamClip(const FString& Name, TArray<int16>& Pcm, int32& Rate)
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

	int32 BeamClipPeak(const TArray<int16>& Pcm)
	{
		int32 P = 0;
		for (const int16 S : Pcm) P = FMath::Max(P, FMath::Abs(int32(S)));
		return P;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotBlastSoundTest, "RobotDuel.Sound.WeaponBlasts", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotBlastSoundTest::RunTest(const FString&)
{
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), ReadBeamGame(D))) return false;
	auto Sound = [&D](const TCHAR* Id)
	{
		const FWeaponDef* W = D.Weapons.Find(Id);
		return W ? FRobotSound::BlastSound(FMath::Max(W->Splash, 1.5f), W->Blast, FRobotSound::GunFamily(*W)) : FString();
	};
	// the complaint: these three used to share one "medium explosion"
	const FString Rocket = Sound(TEXT("rockets")), Grenade = Sound(TEXT("grenade")), Plasma = Sound(TEXT("plasmaL"));
	TestEqual(TEXT("a rocket pod round lands as a rocket"), Rocket, FString(TEXT("expl_rocket")));
	TestEqual(TEXT("a launcher grenade lands as a grenade"), Grenade, FString(TEXT("expl_grenade")));
	TestEqual(TEXT("a light plasma bolt lands as plasma"), Plasma, FString(TEXT("expl_plasma")));
	TestEqual(TEXT("the heavy plasma cannon has its own, heavier bubble"), Sound(TEXT("plasmaH")), FString(TEXT("expl_plasmaheavy")));
	TestTrue(TEXT("rocket, grenade and plasma hits are three different sounds"), Rocket != Grenade && Grenade != Plasma && Rocket != Plasma);
	TestEqual(TEXT("a mortar keeps its large blast"), Sound(TEXT("mortar")), FString(TEXT("expl_large")));
	TestEqual(TEXT("a firebomb keeps its incendiary blast"), Sound(TEXT("firebomb")), FString(TEXT("expl_fire")));
	TestEqual(TEXT("a barrel or drone blast (no gun) still sizes by radius"), FRobotSound::BlastSound(3.f, FString(), FString()), FString(TEXT("expl_medium")));

	// every splash weapon in the game reaches a blast that is in the bank
	for (const TPair<FString, FWeaponDef>& Entry : D.Weapons)
	{
		const FWeaponDef& W = Entry.Value;
		if (W.Splash <= 0.f || (W.Kind != TEXT("rocket") && W.Kind != TEXT("shell") && W.Kind != TEXT("plasma"))) continue;
		const FString Name = Sound(*Entry.Key);
		TArray<int16> Pcm; int32 Rate = 0;
		TestTrue(FString::Printf(TEXT("%s lands with %s, which is in the bank"), *Entry.Key, *Name), ReadBeamClip(Name + TEXT("_v1"), Pcm, Rate));
		if (W.Kind == TEXT("rocket") && W.Blast != TEXT("heavy")) TestEqual(FString::Printf(TEXT("%s is a rocket"), *Entry.Key), Name, FString(TEXT("expl_rocket")));
		if (W.Kind == TEXT("plasma")) TestTrue(FString::Printf(TEXT("%s is plasma"), *Entry.Key), Name.StartsWith(TEXT("expl_plasma")));
	}

	for (const TCHAR* Name : { TEXT("expl_grenade"), TEXT("expl_rocket"), TEXT("expl_plasma"), TEXT("expl_plasmaheavy") })
		for (int32 Take = 1; Take <= 3; ++Take)
		{
			TArray<int16> Pcm; int32 Rate = 0;
			const FString File = FString::Printf(TEXT("%s_v%d"), Name, Take);
			if (!TestTrue(FString::Printf(TEXT("%s is in the bank"), *File), ReadBeamClip(File, Pcm, Rate))) continue;
			const float Sec = float(Pcm.Num()) / float(FMath::Max(1, Rate));
			TestTrue(FString::Printf(TEXT("%s is a 44.1 kHz blast under 1.7 s (%.2f s)"), *File, Sec), Rate == 44100 && Sec >= 0.5f && Sec <= 1.7f);
			TestTrue(FString::Printf(TEXT("%s leaves headroom (%d)"), *File, BeamClipPeak(Pcm)), BeamClipPeak(Pcm) > 20000 && BeamClipPeak(Pcm) <= 30000);
			TestTrue(FString::Printf(TEXT("%s ends quietly"), *File), FMath::Abs(int32(Pcm.Last())) < 1500);
		}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotCutterSoundTest, "RobotDuel.Sound.Cutter", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotCutterSoundTest::RunTest(const FString&)
{
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), ReadBeamGame(D))) return false;
	int32 Held = 0;
	for (const TPair<FString, FWeaponDef>& Entry : D.Weapons)
		if (Entry.Value.bHold)
		{
			++Held;
			TestTrue(FString::Printf(TEXT("%s is a beam: its sound comes from where the beam lands"), *Entry.Key), Entry.Value.Kind == TEXT("beam") && Entry.Value.HoldTime > 0.f);
		}
	TestTrue(TEXT("the Cutter and the Twin cutter are held beams"), Held >= 2 && D.Weapons.Contains(TEXT("cwLaser")) && D.Weapons[TEXT("cwLaser")].bHold);

	for (const TCHAR* Name : { TEXT("cutter_hum"), TEXT("cutter_burn") })
	{
		TArray<int16> Pcm; int32 Rate = 0;
		if (!TestTrue(FString::Printf(TEXT("%s is in the bank"), Name), ReadBeamClip(Name, Pcm, Rate))) continue;
		const float Sec = float(Pcm.Num()) / float(FMath::Max(1, Rate));
		TestTrue(FString::Printf(TEXT("%s is a 2 s 44.1 kHz loop (%.2f s)"), Name, Sec), Rate == 44100 && FMath::IsNearlyEqual(Sec, 2.f, 0.01f));
		TestTrue(FString::Printf(TEXT("%s leaves headroom (%d)"), Name, BeamClipPeak(Pcm)), BeamClipPeak(Pcm) > 6000 && BeamClipPeak(Pcm) < 30000);
		int32 Step = 0;
		for (int32 I = 1; I < Pcm.Num(); ++I) Step = FMath::Max(Step, FMath::Abs(int32(Pcm[I]) - int32(Pcm[I - 1])));
		const int32 Seam = FMath::Abs(int32(Pcm[0]) - int32(Pcm.Last()));
		TestTrue(FString::Printf(TEXT("%s joins its own start without a click (seam %d, largest step inside %d)"), Name, Seam, Step), Seam <= Step + 64);
	}
	for (const TCHAR* Name : { TEXT("cutter_start"), TEXT("cutter_stop") })
		for (int32 Take = 1; Take <= 2; ++Take)
		{
			TArray<int16> Pcm; int32 Rate = 0;
			const FString File = FString::Printf(TEXT("%s_v%d"), Name, Take);
			if (!TestTrue(FString::Printf(TEXT("%s is in the bank"), *File), ReadBeamClip(File, Pcm, Rate))) continue;
			const float Sec = float(Pcm.Num()) / float(FMath::Max(1, Rate));
			TestTrue(FString::Printf(TEXT("%s is a short sound (%.2f s)"), *File, Sec), Rate == 44100 && Sec >= 0.2f && Sec <= 1.f);
			TestTrue(FString::Printf(TEXT("%s can be heard and does not clip (%d)"), *File, BeamClipPeak(Pcm)), BeamClipPeak(Pcm) > 6000 && BeamClipPeak(Pcm) < 30000);
		}
	return true;
}

#endif
