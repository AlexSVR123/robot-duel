// Native possessed-pawn regression: rotary barrels use the AI's real articulated servo.
#include "RobotAIController.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING
namespace
{
void RunRotaryAITest(const TArray<FString>& Args, UWorld* World)
{
	if (!World) return;
	auto* Combat = URobotCombatSubsystem::Get(World);
	if (!Combat || !URobotDuelDataSubsystem::Get(World)) return;
	const bool WasFighting = Combat->bFighting; Combat->bFighting = true;
	int32 Passed = 0, Failed = 0;
	auto Check = [&](bool Good, const FString& Label)
	{
		Good ? ++Passed : ++Failed;
		UE_LOG(LogTemp, Display, TEXT("ROTARY_AI_TEST %s: %s"), Good ? TEXT("PASS") : TEXT("FAIL"), *Label);
	};
	FActorSpawnParameters Spawn; Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	for (const TCHAR* Id : {TEXT("minigun"), TEXT("reaper")})
	{
		TArray<AActor*> Fixtures;
		FRobotLoadout Lo; Lo.Weapons.Add(TEXT("armL"), Id);
		auto MakeRobot = [&](int32 Team, const FVector2D& Position)
		{
			auto* Robot = World->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(), FTransform::Identity, Spawn);
			if (Robot)
			{
				Fixtures.Add(Robot); Robot->InitRobot(Team, Lo, FItemStateFn(), TEXT("Rotary AI acceptance"));
				Robot->Place(Position, 0.f); Robot->SetActorTickEnabled(false); Robot->SuperId.Reset();
			}
			return Robot;
		};
		auto* Robot = MakeRobot(0, FVector2D(45000.f, 35000.f));
		auto* Target = MakeRobot(1, FVector2D(48000.f, 35250.f));
		auto* AI = World->SpawnActor<ARobotAIController>(ARobotAIController::StaticClass(), FTransform::Identity, Spawn);
		if (AI) Fixtures.Add(AI);
		const FString Label(Id);
		if (!Robot || !Target || !AI || Robot->Weapons.Num() != 1)
		{
			Check(false, Label + TEXT(": possessed fixture spawns"));
			for (AActor* Fixture : Fixtures) if (IsValid(Fixture)) Fixture->Destroy();
			continue;
		}
		AI->Possess(Robot); AI->SetActorTickEnabled(false); AI->Setup(Target, TEXT("hard"));
		AI->L.AimError = AI->L.Reaction = 0.f; AI->L.Lead = 1.f;
		Target->Vel = FVector(0.f, 5.f, 0.f);
		auto& W = Robot->Weapons[0];
		// Isolate direction/interception from random spread, heat and chassis kick.
		W.Fit.Def.Spread = W.Fit.Def.Heat = W.Fit.Def.Impulse = 0.f; W.Fit.Def.ShotRecovery = 0.f;
		W.Cd = 10000.f; Robot->Stats.HeatCap = 100000.f;
		for (int32 I = 0; I < 160; ++I)
		{
			FName Zone; Robot->Input.bHasAim = AI->GetWeaponAim(W, Robot->Input.Aim, Zone, false);
			Robot->Tick(1.f / 120.f);
		}
		FVector Aim; FName Zone;
		const bool Ready = AI->GetWeaponAim(W, Aim, Zone);
		Check(Ready && Aim.Y > Target->PartPos(TEXT("torso")).Y + 25.f,
			Label + TEXT(": possessed physical servo retains moving-target lead and readiness"));
		Check(Ready && FVector::DotProduct(W.ShotDirection(), (Aim - W.ShotOrigin()).GetSafeNormal()) > .9998,
			Label + TEXT(": settled bore follows the per-weapon ballistic interception solution"));
		auto Rounds = [&]()
		{
			TArray<ARobotProjectile*> Found;
			for (TActorIterator<ARobotProjectile> It(World); It; ++It)
				if (!It->IsActorBeingDestroyed() && It->ShotOwner.Get() == Robot) Found.Add(*It);
			return Found;
		};
		auto ProbeShot = [&](const FString& Name)
		{
			const uint32 Sequence = W.ShotSequence;
			const int32 Before = Robot->Tally.Shots;
			W.Rotary.Speed01 = 1.f; W.Rotary.PhaseDegrees = 137.f;
			W.Cd = W.RecoveryLeft = 0.f; Robot->Input.bFireL = true;
			Robot->Tick(0.f);
			const auto Spawned = Rounds();
			const int32 Bore = RobotRotary::ShotBarrelIndex(RobotRotary::Spec(W.Fit), W.Rotary.PhaseDegrees, Sequence);
			const USceneComponent* Tip = W.BarrelMuzzles.IsValidIndex(Bore) ? W.BarrelMuzzles[Bore].Get() : nullptr;
			const bool Good = Spawned.Num() == 1 && Tip && W.ShotSequence == Sequence + 1 && Robot->Tally.Shots == Before + 1
				&& FVector::Dist(Spawned[0]->GetActorLocation(), Tip->GetComponentLocation()) < .2f
				&& FVector::DotProduct(Spawned[0]->Vel.GetSafeNormal(), Tip->GetForwardVector()) > .999999;
			Check(Good, Label + TEXT(": ") + Name);
			for (auto* Round : Spawned) Round->Destroy();
		};
		ProbeShot(TEXT("native possessed shot leaves the selected real bore along its axis"));
		// Keep the arm healthy so random damage spread cannot hide a doubled joint
		// transform; the explicit angular displacement still exercises its real parent.
		if (auto* Arm = Robot->Parts.Find(TEXT("armL"))) { Arm->JointAngle = FVector(3.f, 5.f, -4.f); Arm->JointVelocity = FVector::ZeroVector; }
		ProbeShot(TEXT("damaged-joint rotary shot follows its inherited bore without a second shoulder rotation"));
		if (USceneComponent* Mount = W.Muzzle ? W.Muzzle->GetAttachParent() : nullptr)
		{
			Mount->AddLocalRotation(FRotator(0.f, 8.f, 0.f));
			W.Rotary.Speed01 = 1.f; W.Cd = W.RecoveryLeft = 0.f;
			const int32 Before = Robot->Tally.Shots; const uint32 Sequence = W.ShotSequence;
			Robot->Tick(0.f);
			const auto Spawned = Rounds();
			Check(Robot->Tally.Shots == Before && W.ShotSequence == Sequence && W.Cd <= 0.f && Spawned.IsEmpty(),
				Label + TEXT(": physical-axis firing retains the AI servo readiness gate"));
			for (auto* Round : Spawned) Round->Destroy();
		}
		for (AActor* Fixture : Fixtures) if (IsValid(Fixture)) Fixture->Destroy();
	}
	Combat->bFighting = WasFighting;
	UE_LOG(LogTemp, Display, TEXT("ROTARY_AI_TEST_COMPLETE passed=%d failed=%d"), Passed, Failed);
	if (Args.Contains(TEXT("quit"))) FPlatformMisc::RequestExit(false);
}
FAutoConsoleCommandWithWorldAndArgs RotaryAITest(TEXT("rd.RotaryAITest"),
	TEXT("Possessed rotary moving-target interception, physical muzzle direction, damaged-joint transform and servo readiness. [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunRotaryAITest));
}
#endif
