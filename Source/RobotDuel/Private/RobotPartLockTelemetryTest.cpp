#include "RobotPartLockTelemetry.h"
#include "RobotNet.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Serialization/BitReader.h"
#include "Serialization/BitWriter.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotPartLockAccountingTest, "RobotDuel.PartLock.ShotAccounting", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotPartLockAccountingTest::RunTest(const FString&)
{
	FRobotPartLockShotSample Shot; Shot.ExpectedRounds = 4;
	Shot.Contact(0, false);
	Shot.Contact(1, true);
	Shot.Contact(1, true); // two armour faces or a ricochet are not two successful discharges
	TestTrue(TEXT("one selected primary pellet marks its one discharge successful"), Shot.bSelectedContact);
	TestFalse(TEXT("three unresolved pellets keep the discharge outside the accuracy denominator"), Shot.Finish(1));
	TestFalse(TEXT("duplicate EndPlay cannot complete a shot twice"), Shot.Finish(1));
	TestFalse(TEXT("invalid secondary round cannot settle its parent"), Shot.Finish(4));
	TestFalse(TEXT("out-of-order primary completion remains pending"), Shot.Finish(3));
	TestFalse(TEXT("another primary still outstanding"), Shot.Finish(0));
	TestTrue(TEXT("last primary completes exactly one accepted discharge"), Shot.Finish(2));
	TestFalse(TEXT("completed shot stays completed under another callback"), Shot.Finish(2));
	FRobotPartLockShotSample Miss;
	TestTrue(TEXT("a primary round ending without a contact settles a miss"), Miss.Finish(0));
	Miss.Contact(0, true);
	TestFalse(TEXT("late duplicate contact cannot turn a settled miss into a hit"), Miss.bSelectedContact);
	TestEqual(TEXT("weapon mesh on an arm is grouped with the selected major region"), FRobotPartLockTelemetry::MajorRegion(TEXT("w_armL")), FName(TEXT("armL")));
	TestEqual(TEXT("shoulder weapon belongs to the core region for contact diagnostics"), FRobotPartLockTelemetry::MajorRegion(TEXT("w_shoulderR")), FName(TEXT("torso")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotPartLockWireTest, "RobotDuel.PartLock.InputWire", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotPartLockWireTest::RunTest(const FString&)
{
	for (bool Assisted : { false, true })
	{
		FRobotNetInput Out;
		Out.Seq = 251; Out.Dt = .0167f; Out.Buttons = 1 | 32 | (Assisted ? 64 : 0);
		Out.Aim = FVector(12000, -4400, 655); Out.TargetId = 2; Out.TargetPart = 4;
		Out.PartLockVelocity = FVector(4.25, -2.5, .375); Out.ViewTime = 15.f;
		FBitWriter Writer(1024, true); bool Good = false;
		Out.NetSerialize(Writer, nullptr, Good);
		TestTrue(TEXT("pilot input serializes with optional assisted motion"), Good && !Writer.IsError());
		FBitReader Reader(Writer.GetData(), Writer.GetNumBits()); FRobotNetInput In;
		In.PartLockVelocity = FVector(90, 10, 1); // a prior assisted frame must not leak through an ordinary frame
		In.NetSerialize(Reader, nullptr, Good);
		TestTrue(TEXT("ordinary aim and target identity survive the round trip"), Good && !Reader.IsError() && In.Seq == Out.Seq && In.TargetPart == Out.TargetPart && In.Aim.Equals(Out.Aim, 1.));
		TestTrue(TEXT("visible observed motion survives; unlocked input explicitly clears it"), In.PartLockVelocity.Equals(Assisted ? Out.PartLockVelocity : FVector::ZeroVector, .02));
	}
	const FVector Clamped = FRobotNetInput::BoundedPartLockVelocity(FVector(1000, 1000, 1000));
	TestTrue(TEXT("incoming observed velocity is bounded in metres per second"), Clamped.Size() <= 100.001 && !Clamped.ContainsNaN());
	TestTrue(TEXT("nonfinite incoming velocity becomes zero"), FRobotNetInput::BoundedPartLockVelocity(FVector(std::numeric_limits<double>::quiet_NaN(), 0, 0)).IsZero());
	FRobotNetInput A, B; A.Buttons = B.Buttons = 1 | 32 | 64; A.TargetId = B.TargetId = 2;
	B.TargetPart = 3;
	TestFalse(TEXT("a part switch is not coalesced away when the world aim point is unchanged"), A.SameControls(B));
	B.TargetPart = A.TargetPart; B.PartLockVelocity = FVector(2, 0, 0);
	TestFalse(TEXT("a changed observed velocity is sent even at an unchanged aim point"), A.SameControls(B));
	return true;
}
#endif
