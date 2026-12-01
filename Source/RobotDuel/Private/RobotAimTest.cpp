// Development integration checks for the actual pilot, gun servos, firing path and travelling rounds.
#include "RobotAIController.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING
namespace
{
	void RunAimTest(const TArray<FString>& Args, UWorld* World)
	{
		if (!World) return;
		auto* C = URobotCombatSubsystem::Get(World);
		if (!C) return;
		const FRobotDuelData& Data = URobotDuelDataSubsystem::D(World);
		int32 Passed = 0, Failed = 0;
		auto Check = [&](bool Ok, const FString& Label)
		{
			if (Ok) ++Passed; else ++Failed;
			UE_LOG(LogTemp, Display, TEXT("AIM_TEST %s: %s"), Ok ? TEXT("PASS") : TEXT("FAIL"), *Label);
		};
		TArray<AActor*> Fixtures;
		FActorSpawnParameters Spawn; Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		auto Box = [&](const FVector& Position, const FVector& Extent, ECollisionChannel Type)
		{
			auto* Actor = World->SpawnActor<AActor>(AActor::StaticClass(), FTransform::Identity, Spawn); Fixtures.Add(Actor);
			auto* Body = NewObject<UBoxComponent>(Actor); Actor->SetRootComponent(Body);
			Body->SetBoxExtent(Extent); Body->SetWorldLocation(Position);
			Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly); Body->SetCollisionObjectType(Type);
			Body->SetCollisionResponseToAllChannels(ECR_Ignore); Body->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
			Body->RegisterComponent(); return Body;
		};
		FRobotLoadout Loadout;
		Loadout.Weapons.Add(TEXT("armL"), TEXT("mg")); Loadout.Weapons.Add(TEXT("armR"), TEXT("mortar"));
		auto Robot = [&](int32 Team, const FVector2D& Position)
		{
			auto* R = World->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(), FTransform::Identity, Spawn); Fixtures.Add(R);
			R->InitRobot(Team, Loadout, FItemStateFn(), TEXT("Aim test")); R->Place(Position, 0.f);
			R->SetActorTickEnabled(false); R->SuperId.Reset();
			for (FRobotWeapon& W : R->Weapons) W.Cd = 100000.f;
			return R;
		};
		// Isolate fixtures from map buildings, random battle perks, shields, guidance and other robots.
		Box(FVector(22000.f, 0.f, -20.f), FVector(7000.f, 7000.f, 20.f), ECC_WorldStatic);
		ARobotPawn* R = Robot(0, FVector2D(20000.f, 0.f));
		ARobotPawn* T = Robot(1, FVector2D(24000.f, 0.f));
		auto* Ai = World->SpawnActor<ARobotAIController>(ARobotAIController::StaticClass(), FTransform::Identity, Spawn); Fixtures.Add(Ai);
		Ai->Possess(R); Ai->SetActorTickEnabled(false); Ai->Setup(T, TEXT("hard")); Ai->L.AimError = 0.f; Ai->L.Reaction = 0.f;
		const bool WasFighting = C->bFighting; C->bFighting = true;
		FRobotWeapon* Mg = nullptr; FRobotWeapon* Mortar = nullptr;
		for (FRobotWeapon& W : R->Weapons) { if (W.Fit.Slot == TEXT("armL")) Mg = &W; if (W.Fit.Slot == TEXT("armR")) Mortar = &W; }
		Check(Mg && Mortar, TEXT("mixed MG / mortar fixture has both physical gun mounts"));
		if (Mg && Mortar)
		{
			auto Settle = [&]()
			{
				R->Input = FRobotInput(); R->Input.bHasAim = true;
				for (int32 I = 0; I < 80; ++I)
				{
					FName Zone; Ai->GetWeaponAim(*Mg, R->Input.Aim, Zone, false); R->Tick(1.f / 120.f);
				}
			};
			FVector MgAim = FVector::ZeroVector, MortarAim = FVector::ZeroVector; FName MgZone, MortarZone;
			T->Vel = FVector(0.f, 5.f, 0.f); Settle();
			Check(Ai->GetWeaponAim(*Mg, MgAim, MgZone) && Ai->GetWeaponAim(*Mortar, MortarAim, MortarZone), TEXT("moving target can be engaged by both guns after independent servo settling"));
			Check(MgZone == TEXT("torso") && MortarZone.IsNone(), TEXT("direct fire selects centre mass; unguided mortar deliberately selects ground splash"));
			Check(MortarAim.Y > MgAim.Y + 300.f, TEXT("mortar leads substantially farther than MG in the same loadout"));
			auto LaunchPitch = [](const FRobotWeapon& W, const FVector& Aim)
			{
				const FVector Ray = Aim - W.Muzzle->GetComponentLocation();
				return FMath::RadiansToDegrees(FMath::Atan2(Ray.Z, Ray.Size2D()));
			};
			const double MgPitch = Mg->Muzzle->GetAttachParent()->GetRelativeRotation().Pitch;
			const double MortarPitch = Mortar->Muzzle->GetAttachParent()->GetRelativeRotation().Pitch;
			const double ExpectedMgPitch = LaunchPitch(*Mg, MgAim), ExpectedMortarPitch = LaunchPitch(*Mortar, MortarAim);
			// The mortar targets the ground while MG targets the core, from muzzles ahead of the pawn.
			// Their correct angle difference depends on those heights; a fixed >4-degree gap is invalid.
			Check(FMath::Abs(MgPitch - ExpectedMgPitch) < 0.2 && FMath::Abs(MortarPitch - ExpectedMortarPitch) < 0.2
				&& FMath::Abs(ExpectedMortarPitch - ExpectedMgPitch) > 0.5
				&& FMath::Abs((MortarPitch - MgPitch) - (ExpectedMortarPitch - ExpectedMgPitch)) < 0.2,
				FString::Printf(TEXT("physical guns match distinct solved elevations (MG %.3f/%.3f, mortar %.3f/%.3f degrees actual/required)"),
					MgPitch, ExpectedMgPitch, MortarPitch, ExpectedMortarPitch));
			T->Part(TEXT("legL"))->Hp *= 0.8f; Ai->Setup(T, TEXT("hard")); Ai->L.AimError = 0.f; Ai->Tick(0.f);
			Ai->GetWeaponAim(*Mg, MgAim, MgZone, false);
			Check(MgZone == TEXT("torso"), TEXT("a scratched leg does not displace the central direct-fire target"));
			T->Part(TEXT("legL"))->Hp = T->Part(TEXT("legL"))->MaxHp * 0.1f;
			T->Place(FVector2D(21200.f, 0.f), 0.f); Ai->Setup(T, TEXT("hard")); Ai->L.AimError = 0.f; Ai->Tick(0.f);
			Ai->GetWeaponAim(*Mg, MgAim, MgZone, false);
			Check(MgZone == TEXT("legL") && MgAim.Z > T->PartPos(TEXT("legL")).Z + 50.f,
				TEXT("close-range mobility finish targets actual leg armour above the foot pivot"));
			T->Part(TEXT("legL"))->Hp = T->Part(TEXT("legL"))->MaxHp;
			T->Place(FVector2D(24000.f, 0.f), 0.f); Ai->Setup(T, TEXT("hard")); Ai->L.AimError = 0.f; Settle();

			// Real projectile Tick, at three frame rates, must reach the moving target intercept.
			for (const TCHAR* Id : { TEXT("mg"), TEXT("mortar") })
			for (int32 Hz : {30, 60, 120})
			{
				FRobotShot Shot; Shot.Def = Data.Weapons.FindChecked(Id); Shot.bNoMods = true;
				Shot.Def.Splash = 0.f; Shot.Def.bHasCluster = false; Shot.Def.bHasBurn = Shot.Def.bHasIncend = false;
				const FVector O(30000.f, 20000.f, 20000.f), Point = O + FVector(4000.f, 0.f, -300.f), Velocity(0.f, 6.f, 0.f);
				FVector Aim; float Time = 0.f;
				const bool Solved = ARobotAIController::SolveIntercept(O, Point, Velocity, Shot.Def, 1.f, Aim, Time);
				ARobotProjectile* P = Solved ? C->SpawnProjectile(R, Shot, O, (Aim - O).GetSafeNormal()) : nullptr;
				if (P)
				{
					P->SetActorTickEnabled(false);
					for (float Elapsed = 0.f; Elapsed < Time && !P->IsActorBeingDestroyed();)
					{
						const float Step = FMath::Min(1.f / Hz, Time - Elapsed); P->Tick(Step); Elapsed += Step;
					}
				}
				Check(P && !P->IsActorBeingDestroyed() && FVector::Dist(P->GetActorLocation(), Point + Velocity * Time * RD_M) < 2.f,
					FString::Printf(TEXT("actual %s projectile reaches moving intercept at %d Hz"), Id, Hz));
				if (P) P->Destroy();
			}
			FWeaponDef Hitscan = Data.Weapons.FindChecked(TEXT("laser")); float HitscanTime = -1.f; FVector HitscanAim;
			const FVector Point = T->PartPos(TEXT("torso"));
			Check(ARobotAIController::SolveIntercept(R->TorsoPos(), Point, T->Vel, Hitscan, 1.f, HitscanAim, HitscanTime)
				&& HitscanTime == 0.f && HitscanAim.Equals(Point), TEXT("hitscan never receives projectile lead or gravity compensation"));
			FWeaponDef Impossible = Data.Weapons.FindChecked(TEXT("mortar")); Impossible.Speed = 2.f;
			float ImpossibleTime; FVector ImpossibleAim;
			Check(!ARobotAIController::SolveIntercept(R->TorsoPos(), Point, FVector(10.f, 0.f, 0.f), Impossible, 1.f, ImpossibleAim, ImpossibleTime),
				TEXT("unreachable ballistic interception is rejected"));

			// WorldDynamic cover used to be absent from the torso-only LOS query.
			UBoxComponent* Block = Box(FVector(22000.f, 0.f, 1000.f), FVector(40.f, 4000.f, 1500.f), ECC_WorldDynamic);
			Check(!Ai->GetWeaponAim(*Mg, MgAim, MgZone) && !Ai->GetWeaponAim(*Mortar, MortarAim, MortarZone), TEXT("each muzzle refuses a trajectory obstructed by dynamic cover"));
			const int32 BeforeBlocked = R->Tally.Shots; Mg->Cd = Mortar->Cd = 0.f;
			R->Input.bFireL = R->Input.bFireR = true; R->Tick(0.f);
			Check(R->Tally.Shots == BeforeBlocked && Mg->Cd <= 0.f && Mortar->Cd <= 0.f, TEXT("obstructed triggers do not fire or consume weapon cooldown"));
			Block->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			Mg->Cd = Mortar->Cd = 100000.f; R->Input.bFireL = R->Input.bFireR = false;
			ARobotPawn* Ally = Robot(0, FVector2D(21000.f, 0.f));
			Ai->GetWeaponAim(*Mg, MgAim, MgZone, false);
			const FVector Crossing = FMath::Lerp(Mg->Muzzle->GetComponentLocation(), MgAim, 0.25f);
			Ally->SetActorLocation(Ally->GetActorLocation() + Crossing - Ally->PartPos(TEXT("torso")));
			Check(!Ai->GetWeaponAim(*Mg, MgAim, MgZone), TEXT("a teammate crossing the physical line of fire blocks direct fire"));
			Ally->Destroy();

			// The previous 7-degree trigger / 4-degree launch fallback produced visible sideways misses.
			T->Vel = FVector::ZeroVector; Settle();
			Mg->Fit.Def.Spread = 0.f; R->TorsoYaw = -5.f * PI / 180.f;
			R->Tick(0.f); // synchronize the displaced torso without moving any gun servo
			for (int32 I = 0; I < 4; ++I)
			{
				Ai->GetWeaponAim(*Mg, MgAim, MgZone, false);
				const FVector Dir = (MgAim - Mg->Muzzle->GetComponentLocation()).GetSafeNormal();
				Mg->Muzzle->GetAttachParent()->SetRelativeRotation(FRotator(FMath::RadiansToDegrees(FMath::Atan2(Dir.Z, Dir.Size2D())),
					FMath::RadiansToDegrees(FMath::UnwindRadians(FMath::Atan2(Dir.Y, Dir.X) - R->TorsoYaw)), 0.f));
			}
			Ai->GetWeaponAim(*Mg, MgAim, MgZone, false);
			const FVector Expected = (MgAim - Mg->Muzzle->GetComponentLocation()).GetSafeNormal();
			Mg->Cd = 0.f; R->Input.bFireL = true; R->Tick(0.f);
			ARobotProjectile* Fired = nullptr;
			for (TActorIterator<ARobotProjectile> It(World); It; ++It)
				if (!It->IsActorBeingDestroyed() && It->ShotOwner.Get() == R && It->Shot.WeaponKey == Mg->PartKey) Fired = *It;
			Check(Fired && FVector::DotProduct(Fired->Vel.GetSafeNormal(), Expected) > 0.999999f && FMath::Abs(R->AimYawErr) > 4.f * PI / 180.f,
				TEXT("actual fired round uses the checked solution even when torso yaw exceeds the old 4-degree fallback"));
			if (Fired) Fired->Destroy();
			Mg->Fit.Def = Hitscan; Mg->Cd = 100000.f; R->Input.bFireL = false; Settle();
			const int32 BeforeHit = R->Tally.Hits; Mg->Cd = Mg->RecoveryLeft = 0.f; R->Input.bFireL = true; R->Tick(0.f);
			Check(R->Tally.Hits > BeforeHit, TEXT("actual hitscan firing reaches centre mass through the same gun solution"));
			Mg->Cd = 0.f; Mg->Muzzle->GetAttachParent()->AddRelativeRotation(FRotator(0.f, 10.f, 0.f));
			const int32 BeforeUnaligned = R->Tally.Shots; R->Tick(0.f);
			Check(R->Tally.Shots == BeforeUnaligned, TEXT("misaligned physical gun waits for its servo before firing"));
		}
		C->bFighting = WasFighting;
		for (AActor* Fixture : Fixtures) if (IsValid(Fixture)) Fixture->Destroy();
		UE_LOG(LogTemp, Display, TEXT("AIM_TEST_COMPLETE passed=%d failed=%d"), Passed, Failed);
		if (Args.Contains(TEXT("quit"))) FPlatformMisc::RequestExit(false);
	}
	FAutoConsoleCommandWithWorldAndArgs AimTest(TEXT("rd.AimTest"), TEXT("Development integration test: per-gun AI targeting, actual projectile flight, mixed-loadout servos and firing/cover. Optional 'quit'."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunAimTest));
}
#endif
