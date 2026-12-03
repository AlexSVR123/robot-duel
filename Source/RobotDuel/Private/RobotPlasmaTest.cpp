// Plasma bolt rules that need no world: the drop settling into a ball, the split of a bolt that only clips its
// target, and the landing event's trip to the clients.
#include "RobotPlasma.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotNet.h"
#include "Misc/AutomationTest.h"
#include "Serialization/BitReader.h"
#include "Serialization/BitWriter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotPlasmaTest, "RobotDuel.Combat.Plasma", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotPlasmaTest::RunTest(const FString&)
{
	// ---- shape: a drop with a tail at the muzzle, a ball soon after, the same volume all the way
	const RobotPlasma::FShape Start = RobotPlasma::ShapeAt(0.f), Late = RobotPlasma::ShapeAt(2.f);
	TestTrue(TEXT("it leaves the muzzle long, thin and with its full tail"), Start.Length > 1.5f && Start.Width < 0.85f && Start.Tail > 0.99f);
	TestTrue(TEXT("it ends as a ball with no tail"), FMath::IsNearlyEqual(Late.Length, 1.f, 0.01f) && FMath::IsNearlyEqual(Late.Width, 1.f, 0.01f) && Late.Tail < 0.001f);
	TestTrue(TEXT("a negative age is the muzzle"), FMath::IsNearlyEqual(RobotPlasma::ShapeAt(-1.f).Length, Start.Length));
	bool bVolume = true, bTailShrinks = true;
	float LastTail = 2.f;
	for (float T = 0.f; T < 1.5f; T += 0.01f)
	{
		const RobotPlasma::FShape S = RobotPlasma::ShapeAt(T);
		bVolume &= FMath::IsNearlyEqual(S.Length * S.Width * S.Width, 1.f, 0.001f) && S.Length > 0.79f && S.Length < 2.f;
		bTailShrinks &= S.Tail < LastTail;
		LastTail = S.Tail;
	}
	TestTrue(TEXT("the volume never changes"), bVolume);
	TestTrue(TEXT("the tail only shrinks"), bTailShrinks);
	TestTrue(TEXT("most of the tail is gone in a third of a second"), RobotPlasma::ShapeAt(0.33f).Tail < 0.15f);
	const RobotPlasma::FShape Loose = RobotPlasma::SprayShapeAt(0.2f, 1.f);
	TestTrue(TEXT("a loose lump keeps its volume too"), FMath::IsNearlyEqual(Loose.Length * Loose.Width * Loose.Width, 1.f, 0.001f) && Loose.Tail == 0.f);

	// ---- a bolt that only clips its target divides, and never gains energy by it
	const RobotPlasma::FSplit Full = RobotPlasma::Split(RobotPlasma::Samples), Miss = RobotPlasma::Split(0);
	TestTrue(TEXT("a full hit lands whole"), !Full.bGraze && Full.Stuck == 1.f && Full.Carried == 0.f);
	TestTrue(TEXT("a miss leaves nothing"), !Miss.bGraze && Miss.Stuck == 0.f && Miss.Carried == 0.f);
	TestTrue(TEXT("counts outside the samples are a full hit or a miss"), !RobotPlasma::Split(99).bGraze && !RobotPlasma::Split(-3).bGraze);
	float LastStuck = 0.f, LastCarried = 1.f;
	for (int32 H = 1; H < RobotPlasma::Samples; ++H)
	{
		const RobotPlasma::FSplit S = RobotPlasma::Split(H);
		TestTrue(FString::Printf(TEXT("%d of %d samples is a graze"), H, RobotPlasma::Samples), S.bGraze);
		TestTrue(TEXT("both parts carry something"), S.Stuck > 0.f && S.Carried > 0.f);
		TestTrue(TEXT("the parts never add up to more than the bolt"), S.Stuck + S.Carried < 1.f);
		TestTrue(TEXT("the spray carries less than what missed"), S.Carried < 1.f - S.Stuck);
		TestTrue(TEXT("more of the bolt on the robot: more stays, less flies on"), S.Stuck > LastStuck && S.Carried < LastCarried);
		LastStuck = S.Stuck; LastCarried = S.Carried;
	}
	TestTrue(TEXT("the bolt's radius is half its size, within sane bounds"), FMath::IsNearlyEqual(RobotPlasma::RadiusM(0.3f), 0.15f) && RobotPlasma::RadiusM(0.f) > 0.f && RobotPlasma::RadiusM(50.f) < 1.f);

	// ---- the landing event reaches a client as it was sent
	FRobotNetEvent Out(ERobotNetEv::PlasmaSplat);
	Out.SetA(FVector(1200., -340., 85.)).SetN(FVector(0., -1., 0.)).SetB(FVector(0., 1000., 0.)).SetCol(FLinearColor(0.5f, 0.75f, 1.f)).SetF(0, 0.6f).SetF(1, 0.3f).SetFlag(FRobotNetEvent::FB1, true);
	TestEqual(TEXT("it is sent with the shots and hits, not dropped first"), Out.Priority(), 1);
	TestTrue(TEXT("far-away landings are not sent"), Out.CullCm() > 0.f);
	FBitWriter Writer(1024, true);
	bool bOk = false;
	Out.NetSerialize(Writer, nullptr, bOk);
	TestTrue(TEXT("it writes"), bOk && !Writer.IsError());
	FBitReader Reader(Writer.GetData(), Writer.GetNumBits());
	FRobotNetEvent In;
	bOk = false;
	In.NetSerialize(Reader, nullptr, bOk);
	TestTrue(TEXT("it reads"), bOk && !Reader.IsError());
	TestTrue(TEXT("the kind and the robot flag survive"), In.Type == ERobotNetEv::PlasmaSplat && In.Flag(FRobotNetEvent::FB1));
	TestTrue(TEXT("the place and the face survive"), In.A.Equals(Out.A, 1.) && In.N.Equals(Out.N, 0.01) && In.B.Equals(Out.B, 1.));
	TestTrue(TEXT("the share, the size and the colour survive"), FMath::IsNearlyEqual(In.F[0], 0.6f, 0.01f) && FMath::IsNearlyEqual(In.F[1], 0.3f, 0.01f) && In.Col.Equals(Out.Col, 0.01f));
	return true;
}
#endif
