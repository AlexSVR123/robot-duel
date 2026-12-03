#include "RobotMetalSparks.h"
#include "RobotFx.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

namespace
{
	struct FLocalBudget
	{
		uint64 Frame = MAX_uint64;
		int32 Used = 0;
		float LastTime = 0.f;
		TArray<float> Ends;
	};
	TMap<TWeakObjectPtr<UWorld>, FLocalBudget> Budgets;
	uint32 BurstSequence = 0;
}

#if !UE_BUILD_SHIPPING
void RobotMetalSparks::ResetReviewBudget(UWorld* World) { Budgets.Remove(World); }
#endif

void RobotMetalSparks::Spawn(const UObject* WorldContext, const FVector& Pos, const FVector& Direction, const FVector& Normal,
	float DamageProxy, bool bRicochet, float IncomingSpeedMs)
{
	UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!World || World->GetNetMode() == NM_DedicatedServer || DamageProxy <= 0.f || !FMath::IsFinite(DamageProxy)) return;
	float DistanceSq = TNumericLimits<float>::Max();
	for (auto It = World->GetPlayerControllerIterator(); It; ++It)
		if (const APlayerController* PC = It->Get(); PC && PC->IsLocalController())
		{
			FVector Eye; FRotator View; PC->GetPlayerViewPoint(Eye, View);
			DistanceSq = FMath::Min(DistanceSq, float(FVector::DistSquared(Eye, Pos)));
		}
	// No distant spray meshes; other impact marks and the surface debris still run.
	if (DistanceSq > FMath::Square(11000.f)) return;
	const float Lod = DistanceSq < FMath::Square(2500.f) ? 1.f : DistanceSq < FMath::Square(6000.f) ? .55f : .22f;
	for (auto It = Budgets.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();
	FLocalBudget& Budget = Budgets.FindOrAdd(World);
	const float Now = World->GetTimeSeconds();
	if (Now < Budget.LastTime) Budget.Ends.Reset();
	Budget.LastTime = Now;
	Budget.Ends.RemoveAll([Now](float End) { return End <= Now; });
	if (Budget.Frame != GFrameCounter) { Budget.Frame = GFrameCounter; Budget.Used = 0; }
	const int32 Available = FMath::Min(64 - Budget.Used, 256 - Budget.Ends.Num());
	if (Available <= 0) return;
	ARobotFxHost* Host = ARobotFxHost::Get(WorldContext);
	if (!Host) return;
	const FProfile Profile = Build(Direction, Normal, IncomingSpeedMs, DamageProxy, bRicochet);
	// Independent visual RNG avoids consuming the gameplay random stream before
	// the projectile's confirmed Bounce chooses its actual outgoing path.
	FRandomStream Random(int32(HashCombineFast(GetTypeHash(Pos), ++BurstSequence * 0x9e3779b9u)));
	const int32 Count = FMath::Min(Available, FMath::Clamp(FMath::RoundToInt(Profile.Count * Lod * Host->FineDetail() * Random.FRandRange(.75f, 1.2f)), 1, 22));
	Budget.Used += Count;
	for (int32 I = 0; I < Count; ++I)
	{
		FRobotParticle Spark;
		Spark.Shape = ERobotFxShape::Cube;
		Spark.Pos = Pos + Profile.Normal * Random.FRandRange(1.f, 2.f);
		Spark.Vel = SampleDirection(Profile, Random) * Profile.MeanSpeed * Random.FRandRange(.48f, 1.45f);
		Spark.Gravity = 9.8f; Spark.Drag = Random.FRandRange(2.6f, 6.f); Spark.bFloor = true;
		const float Width = Profile.Thickness * Random.FRandRange(.65f, 1.25f);
		Spark.Size0 = FVector(Width * Random.FRandRange(2.f, 4.f), Width, Width);
		Spark.Size1 = FVector(Width * .6f, Width * .2f, Width * .2f);
		Spark.Stretch = Random.FRandRange(.003f, .008f);
		Spark.Color0 = FLinearColor(1.f, Random.FRandRange(.3f, .58f), Random.FRandRange(.04f, .14f)) * Random.FRandRange(4.f, 7.f);
		Spark.Color1 = FLinearColor(.5f, .025f, .002f);
		Spark.Hold = Random.FRandRange(.04f, .18f);
		Spark.Life = Profile.Life * Random.FRandRange(.6f, 1.15f);
		Host->Spawn(Spark);
		Budget.Ends.Add(Now + Spark.Life);
	}
}
