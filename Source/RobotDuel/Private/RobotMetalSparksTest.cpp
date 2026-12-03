#include "RobotMetalSparks.h"
#include "RobotFx.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "RobotNet.h"
#include "Serialization/BitReader.h"
#include "Serialization/BitWriter.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotMetalSparkMathTest, "RobotDuel.Impacts.MetalSparkMotion", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotMetalSparkMathTest::RunTest(const FString&)
{
	using namespace RobotMetalSparks;
	const FVector N(-1, 0, 0), Straight(1, 0, 0), Grazing(.258819f, .965926f, 0);
	const FProfile Head = Build(Straight, N, 220.f, 24.f, false);
	const FProfile Graze = Build(Grazing, N, 220.f, 24.f, false);
	const FProfile Ric = Build(Grazing, N, 220.f, 24.f, true);
	TestTrue(TEXT("normal incidence ejects material out of the struck face"), FVector::DotProduct(Head.Axis, N) > .99f);
	TestTrue(TEXT("a 75-degree impact carries sparks along the surface rather than its normal"), Graze.Axis.Y > .98f && FVector::DotProduct(Graze.Axis, N) < .12f);
	TestTrue(TEXT("a confirmed ricochet follows the reflected incoming motion"), FVector::DotProduct(Ric.Axis, FMath::GetReflectionVector(Grazing.GetSafeNormal(), N)) > .999f);
	FRandomStream A(84132), B(22419);
	bool Outside = true, Finite = true, Varied = false;
	FVector Mean = FVector::ZeroVector;
	for (int32 I = 0; I < 512; ++I)
	{
		const FVector D = SampleDirection(Graze, A), Other = SampleDirection(Graze, B);
		Outside &= FVector::DotProduct(D, N) >= -1.e-6f;
		Finite &= !D.ContainsNaN() && FMath::IsNearlyEqual(D.Size(), 1., .0001);
		Varied |= !D.Equals(Other, .001f);
		Mean += D;
	}
	TestTrue(TEXT("all sampled fragments stay finite, unit length and outside the plate"), Outside && Finite);
	TestTrue(TEXT("stochastic directions retain tangential momentum"), Mean.Y / 512.f > .95f);
	TestTrue(TEXT("different bursts do not repeat the same spark pattern"), Varied);
	const auto Slow = Build(Grazing, N, 50.f, 24.f, false), Fast = Build(Grazing, N, 500.f, 24.f, false);
	TestTrue(TEXT("actual projectile speed changes ejection velocity at equal damage"), Fast.MeanSpeed > Slow.MeanSpeed * 1.8f);
	TestTrue(TEXT("actual projectile speed changes visible travel extent"), Fast.MeanSpeed * Fast.Life > Slow.MeanSpeed * Slow.Life * 2.f);
	const auto Light = Build(Grazing, N, 220.f, 3.f, false), Heavy = Build(Grazing, N, 220.f, 70.f, false);
	TestTrue(TEXT("delivered kinetic proxy changes fragment count and thickness"), Heavy.Count > Light.Count && Heavy.Thickness > Light.Thickness);
	const auto Bounded = Build(Grazing, N, 1.e8f, 1.e8f, true), Legacy = Build(Grazing, N, 0.f, 24.f, true);
	TestTrue(TEXT("extreme input remains bounded and legacy events retain a valid fallback"), Bounded.MeanSpeed <= 42.f && Bounded.Life <= .29f && Bounded.Count <= 20 && Bounded.Thickness <= .0045f && Legacy.MeanSpeed > 0.f && !Legacy.Axis.ContainsNaN());
	for (bool WithSpeed : {false, true})
	{
		FRobotNetEvent Out(ERobotNetEv::ImpactDebris);
		Out.SetA(FVector(100, 200, 300)).SetN(N).SetB(Grazing * 1000.f).SetF(0, 24.f).SetFlag(FRobotNetEvent::FB2, true);
		if (WithSpeed) Out.SetF(1, 623.f);
		FBitWriter Writer(1024, true); bool Ok = false; Out.NetSerialize(Writer, nullptr, Ok);
		TestTrue(TEXT("impact metadata writes through the existing packed event"), Ok && !Writer.IsError());
		FBitReader Reader(Writer.GetData(), Writer.GetNumBits()); FRobotNetEvent In; In.NetSerialize(Reader, nullptr, Ok);
		TestTrue(TEXT("measured speed and confirmed ricochet reach clients; older events default to zero speed"),
			Ok && !Reader.IsError() && In.Flag(FRobotNetEvent::FB2) && FMath::IsNearlyEqual(In.F[1], WithSpeed ? 623.f : 0.f, .5f));
	}
	return true;
}
#endif

#if !UE_BUILD_SHIPPING
namespace
{
	void MetalSparkReview(const TArray<FString>& Args, UWorld* World)
	{
		if (!World) return;
		APlayerController* PC = World->GetFirstPlayerController();
		if (!PC || !PC->IsLocalController()) { UE_LOG(LogTemp, Warning, TEXT("METAL_SPARK_TEST requires a local game camera")); return; }
		ARobotFxHost* Host = ARobotFxHost::Get(World);
		if (!Host) return;
		int32 Passed = 0, Failed = 0;
		auto Check = [&](bool Good, const TCHAR* Label) { Good ? ++Passed : ++Failed; UE_LOG(LogTemp, Display, TEXT("METAL_SPARK_TEST %s: %s"), Good ? TEXT("PASS") : TEXT("FAIL"), Label); };
		FVector Eye; FRotator View; PC->GetPlayerViewPoint(Eye, View);
		const FVector N = -View.Vector(), Side = View.RotateVector(FVector::RightVector), Pos = Eye + View.Vector() * 1500.f;
		const FVector Graze = -N * .258819f + Side * .965926f;
		auto Reset = [&] { Host->Clear(); RobotMetalSparks::ResetReviewBudget(World); };
		auto Emit = [&](float Speed, const FVector& Incoming, bool Ric) { RobotMetalSparks::Spawn(World, Pos, Incoming, N, 24.f, Ric, Speed); };
		Reset(); Emit(60.f, Graze, false);
		TArray<FVector> Previous;
		float Slow = 0.f;
		for (const auto& P : Host->ReviewParticles()) { Previous.Add(P.Vel); Slow += P.Vel.Size(); }
		Slow /= FMath::Max(1, Previous.Num());
		Reset(); Emit(600.f, Graze, false);
		TArray<FVector> FastDirections;
		float Fast = 0.f, Tangent = 0.f; int32 Count = 0; bool Outside = true, Different = false;
		for (const auto& P : Host->ReviewParticles())
		{
			Fast += P.Vel.Size(); Tangent += FVector::DotProduct(P.Vel.GetSafeNormal(), Side);
			FastDirections.Add(P.Vel.GetSafeNormal());
			Outside &= FVector::DotProduct(P.Vel, N) >= -.0001f;
			if (Previous.IsValidIndex(Count)) Different |= !Previous[Count].Equals(P.Vel, .001f);
			++Count;
		}
		Check(Previous.Num() > 0 && Count > 0 && Fast / Count > Slow * 1.5f, TEXT("actual spawned spark velocity grows with measured impact speed"));
		Check(Outside && Tangent / FMath::Max(1, Count) > .9f, TEXT("grazing contact emits outside the plate and along incoming tangent"));
		Reset(); Emit(600.f, Graze, false);
		bool NewPattern = false; Count = 0;
		for (const auto& P : Host->ReviewParticles()) { if (FastDirections.IsValidIndex(Count)) NewPattern |= !FastDirections[Count].Equals(P.Vel.GetSafeNormal(), .001f); ++Count; }
		Check(NewPattern && Different, TEXT("repeated hits receive a fresh stochastic particle pattern"));
		Reset(); Emit(300.f, Graze, true);
		const FVector Reflection = FMath::GetReflectionVector(Graze.GetSafeNormal(), N);
		bool FollowsBounce = Host->ParticleCount() > 0;
		for (const auto& P : Host->ReviewParticles()) FollowsBounce &= FVector::DotProduct(P.Vel.GetSafeNormal(), Reflection) > .97f;
		Check(FollowsBounce, TEXT("confirmed ricochet sparks track the reflected contact motion"));
		Reset(); RobotMetalSparks::Spawn(World, Eye + View.Vector() * 12000.f, Graze, N, 24.f, false, 300.f);
		Check(Host->ParticleCount() == 0, TEXT("distant sparks are culled before allocating pooled meshes"));
		Reset(); for (int32 I = 0; I < 100; ++I) Emit(600.f, Graze, false);
		Check(Host->ParticleCount() >= 50 && Host->ParticleCount() <= 64, TEXT("a same-frame impact storm respects the 64-spark world budget"));
		Reset(); Emit(300.f, Graze, true);
		UE_LOG(LogTemp, Display, TEXT("METAL_SPARK_TEST_COMPLETE passed=%d failed=%d"), Passed, Failed);
		if (Args.Contains(TEXT("capture")) || Args.Contains(TEXT("video")))
		{
			RobotMetalSparks::Preview(World, Args.Contains(TEXT("capture")), Args.Contains(TEXT("video")), Args.Contains(TEXT("quit")));
			return;
		}
		if (Args.Contains(TEXT("quit"))) { FTimerHandle T; World->GetTimerManager().SetTimer(T, [] { FPlatformMisc::RequestExit(false); }, .5f, false); }
	}
	FAutoConsoleCommandWithWorldAndArgs MetalSparkReviewCommand(TEXT("rd.MetalSparkReview"), TEXT("Check metal motion and budgets; optionally show a 7.5s steel-panel comparison. [capture] [video] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&MetalSparkReview));
}
#endif
