// Rotary acceptance checks: time invariance, real mounted geometry and the native firing path.
#include "RobotRotary.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "RobotGunFeel.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshResources.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotRotaryDynamicsTest, "RobotDuel.Weapons.Rotary", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotRotaryDynamicsTest::RunTest(const FString&)
{
	FRobotDuelData Data; FString Json;
	if (!TestTrue(TEXT("weapon data reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json")))
		&& FJsonObjectConverter::JsonObjectStringToUStruct(Json, &Data, 0, 0))) return false;
	const TMap<FString, int32> Rotary = {{TEXT("basicMg"), 3}, {TEXT("minigun"), 6}, {TEXT("vulcan"), 6}, {TEXT("hellfire"), 6}, {TEXT("shredder"), 9}, {TEXT("reaper"), 4}};
	for (const auto& Entry : Data.Weapons)
	{
		const auto Spec = RobotRotary::Spec(Entry.Value, Entry.Key);
		TestEqual(Entry.Key + TEXT(": architecture is explicit, independent of fire rate"), Spec.Barrels, Rotary.FindRef(Entry.Key));
		if (!Spec.IsRotary()) continue;
		TestTrue(Entry.Key + TEXT(": physical speed and startup are bounded"), Spec.FullSpeedDegrees > 0.f && Spec.FullSpeedDegrees < 10000.f
			&& Spec.SpinUpSeconds >= .1f && Spec.SpinUpSeconds < 2.f && Spec.CoastSeconds > .2f && Spec.CoastSeconds < 3.f && Spec.ReadyFraction > .1f && Spec.ReadyFraction < .95f);
		TArray<FRobotRotaryState> Endpoints;
		for (int32 Fps : {30, 60, 120, 144})
		{
			FRobotRotaryState State; float ReadyAt = -1.f, LastSpeed = 0.f; bool Monotonic = true;
			for (int32 I = 0; I < Fps; ++I)
			{
				State.Tick(1.f / Fps, true, Spec); Monotonic &= State.Speed01 >= LastSpeed && State.Speed01 <= 1.f; LastSpeed = State.Speed01;
				if (ReadyAt < 0.f && State.IsReady(Spec)) ReadyAt = float(I + 1) / Fps;
			}
			TestTrue(Entry.Key + FString::Printf(TEXT(": startup visibly precedes readiness at %d Hz"), Fps), Monotonic && ReadyAt > .05f && ReadyAt <= Spec.SpinUpSeconds + 1.f / Fps);
			const FRobotRotaryState Running = State;
			State.Tick(0.f, false, Spec); State.Tick(-1.f, false, Spec);
			TestTrue(TEXT("pause/invalid backwards time preserves phase, speed and drive"), State.Speed01 == Running.Speed01 && State.PhaseDegrees == Running.PhaseDegrees && State.bDrive == Running.bDrive);
			State.Tick(.1f, false, Spec);
			TestTrue(TEXT("release coasts while its tip continues moving"), State.Speed01 > 0.f && State.Speed01 < Running.Speed01 && State.PhaseDegrees != Running.PhaseDegrees);
			const float BeforeRestart = State.Speed01; State.Tick(.01f, true, Spec);
			TestTrue(TEXT("retrigger keeps momentum"), State.Speed01 >= BeforeRestart && State.Speed01 > .01f);
			// Equal total drive/coast durations with different frame partitions must have equal physical endpoints.
			State = Running;
			for (int32 I = 0; I < Fps * 2; ++I) State.Tick(1.f / Fps, false, Spec);
			TestTrue(TEXT("coast reaches a stationary bounded phase"), State.Speed01 < .0001f && State.PhaseDegrees >= 0.f && State.PhaseDegrees < 360.f);
			Endpoints.Add(State);
			const float StoppedPhase = State.PhaseDegrees; State.Tick(10.f, false, Spec);
			TestTrue(TEXT("an idle rotor does not creep"), FMath::Abs(FMath::FindDeltaAngleDegrees(State.PhaseDegrees, StoppedPhase)) < .001f);
			State.Reset(); TestTrue(TEXT("new loadout/death reset clears motion and trigger"), State.Speed01 == 0.f && State.PhaseDegrees == 0.f && !State.bDrive && !State.IsReady(Spec));
		}
		for (const auto& End : Endpoints) TestTrue(Entry.Key + TEXT(": spin phase is frame-rate independent"), FMath::Abs(FMath::FindDeltaAngleDegrees(End.PhaseDegrees, Endpoints[0].PhaseDegrees)) < .03f);
		TSet<int32> Used;
		for (int32 I = 0; I < Spec.Barrels * 3; ++I) Used.Add(RobotRotary::BarrelIndex(uint32(I), Spec.Barrels));
		TestEqual(TEXT("a shot sequence visits every real barrel"), Used.Num(), Spec.Barrels);
		TestTrue(TEXT("sequence wrap selects a valid barrel"), RobotRotary::BarrelIndex(MAX_uint32, Spec.Barrels) >= 0 && RobotRotary::BarrelIndex(MAX_uint32, Spec.Barrels) < Spec.Barrels);
		const int32 PerCluster = Spec.Barrels / Spec.Clusters; bool AtStation = true, Alternates = true;
		for (float Phase = 0.f; Phase < 720.f; Phase += 7.3f)
		{
			const int32 Index = RobotRotary::FiringBarrelIndex(Phase, PerCluster);
			AtStation &= Index >= 0 && Index < PerCluster && FMath::Abs(FMath::FindDeltaAngleDegrees(Phase + Index * 360.f / PerCluster, 90.f)) <= 180.f / PerCluster + .01f;
			TSet<int32> Clusters;
			for (int32 I = 0; I < Spec.Clusters; ++I)
			{
				const int32 Tip = RobotRotary::ShotBarrelIndex(Spec, Phase, uint32(I));
				Alternates &= Tip >= 0 && Tip < Spec.Barrels && Tip % PerCluster == Index; Clusters.Add(Tip / PerCluster);
			}
			Alternates &= Clusters.Num() == Spec.Clusters;
		}
		TestTrue(Entry.Key + TEXT(": inverse phase selects the bore nearest the fixed firing station"), AtStation);
		TestTrue(Entry.Key + TEXT(": a multi-gun assembly alternates clusters without multiplying a logical shot"), Alternates);
	}
	FWeaponDef FastFixed = Data.Weapons.FindChecked(TEXT("mg")); FastFixed.FireRate = 80.f;
	TestFalse(TEXT("a fast fixed MG does not become rotary"), RobotRotary::Spec(FastFixed, TEXT("mg")).IsRotary());
	TestEqual(TEXT("an absent barrel list has no index"), RobotRotary::BarrelIndex(5, 0), INDEX_NONE);
	// Reflection must carry motion before a first shot and retain the selected tube after a late join.
	FRobotNetRotor A, B; A.Speed = 123; A.Phase = 54321; A.bDrive = true; A.ShotSequence = 247;
	FRobotNetRotor::StaticStruct()->CopyScriptStruct(&B, &A);
	TestTrue(TEXT("remote rotor state retains drive, speed, phase and sequence"), B.Speed == A.Speed && B.Phase == A.Phase && B.bDrive && B.ShotSequence == A.ShotSequence);
	B.bDrive = false; TestFalse(TEXT("a trigger release is a replicated change"), FRobotNetRotor::StaticStruct()->CompareScriptStruct(&A, &B, 0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotPowderResidueTest, "RobotDuel.Weapons.PowderResidue", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotPowderResidueTest::RunTest(const FString&)
{
	const float Light = FRobotGunFeel::PowderDose(0.f, .04f, 0.f);
	const float Heavy = FRobotGunFeel::PowderDose(0.f, .9f, 0.f);
	const float Hot = FRobotGunFeel::PowderDose(0.f, .04f, 1.f);
	TestTrue(TEXT("one cold light round leaves a small residue, a heavy round leaves more"), Light > 0.f && Light < .3f && Heavy > Light && Heavy < .5f);
	TestTrue(TEXT("hot metal sustains more residue than a cold single shot"), Hot > Light * 2.f && Hot <= 1.f);
	float Burst = 0.f;
	for (int32 I = 0; I < 1000; ++I) Burst = FRobotGunFeel::PowderDose(Burst, .4f, .6f);
	TestTrue(TEXT("sustained fire increases residue but cannot grow without bound"), Burst > Heavy && Burst <= 1.f);
	TestEqual(TEXT("paused smoke dose does not disperse"), FRobotGunFeel::CoolPowder(Burst, 0.f), Burst);
	TestEqual(TEXT("backwards time cannot manufacture smoke"), FRobotGunFeel::CoolPowder(Burst, -1.f), Burst);
	for (int32 Fps : {30, 60, 120, 144})
	{
		float Dose = Burst, Last = Dose; bool Monotonic = true;
		for (int32 I = 0; I < Fps * 3; ++I) { Dose = FRobotGunFeel::CoolPowder(Dose, 1.f / Fps); Monotonic &= Dose >= 0.f && Dose <= Last; Last = Dose; }
		TestTrue(FString::Printf(TEXT("a long burst fully clears within three seconds at %d Hz"), Fps), Monotonic && Dose == 0.f);
		float OneSecond = Burst;
		for (int32 I = 0; I < Fps; ++I) OneSecond = FRobotGunFeel::CoolPowder(OneSecond, 1.f / Fps);
		TestTrue(TEXT("smoke cooling is independent of frame partition"), FMath::Abs(OneSecond - FRobotGunFeel::CoolPowder(Burst, 1.f)) < .0001f);
	}
	TestEqual(TEXT("a long inactive interval leaves no residue"), FRobotGunFeel::CoolPowder(Burst, 100.f), 0.f);
	TestTrue(TEXT("outside dose/kick/heat inputs stay bounded"), FRobotGunFeel::PowderDose(-5.f, -3.f, -2.f) >= 0.f && FRobotGunFeel::PowderDose(8.f, 3.f, 9.f) <= 1.f);
	return true;
}
#endif

#if !UE_BUILD_SHIPPING
namespace
{
void RunRotaryTest(const TArray<FString>& Args, UWorld* World)
{
	if (!World) return;
	auto* Combat = URobotCombatSubsystem::Get(World); if (!Combat || !URobotDuelDataSubsystem::Get(World)) return;
	int32 Passed = 0, Failed = 0;
	auto Check = [&](bool Good, const FString& Label) { Good ? ++Passed : ++Failed; UE_LOG(LogTemp, Display, TEXT("ROTARY_TEST %s: %s"), Good ? TEXT("PASS") : TEXT("FAIL"), *Label); };
	const bool WasFighting = Combat->bFighting; Combat->bFighting = true;
	FActorSpawnParameters Spawn; Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	const TCHAR* Slots[] = {TEXT("armL"), TEXT("armR"), TEXT("shoulderL"), TEXT("shoulderR")};
	const TCHAR* Frames[] = {TEXT("panther"), TEXT("anvil"), TEXT("titan"), TEXT("brawler")};
	for (const TCHAR* Id : {TEXT("basicMg"), TEXT("minigun"), TEXT("vulcan"), TEXT("hellfire"), TEXT("shredder"), TEXT("reaper")})
	for (int32 Mount = 0; Mount < 4; ++Mount)
	{
		FRobotLoadout Loadout; Loadout.Chassis = Frames[Mount]; Loadout.Weapons.Add(Slots[Mount], Id);
		auto* R = World->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(), FTransform::Identity, Spawn);
		if (!R) { Check(false, TEXT("fixture spawns")); continue; }
		R->InitRobot(0, Loadout, FItemStateFn(), TEXT("Rotary native acceptance")); R->Place(FVector2D(45000.f, 35000.f), .3f); R->SetActorTickEnabled(false); R->SuperId.Reset();
		const FString Label = FString::Printf(TEXT("%s %s/%s"), Id, Frames[Mount], Slots[Mount]);
		if (R->Weapons.Num() != 1) { Check(false, Label + TEXT(": fitted gun exists")); R->Destroy(); continue; }
		auto& W = R->Weapons[0]; const auto Spec = RobotRotary::Spec(W.Fit);
		// Remove heat/recoil only in origin/rate probes; dedicated thermal gates below use nonzero authored cost.
		const FWeaponDef Authored = W.Fit.Def; W.Fit.Def.Heat = W.Fit.Def.Impulse = W.Fit.Def.Spread = 0.f; W.Fit.Def.ShotRecovery = 0.f;
		R->Stats.HeatCap = 100000.f; R->Heat = 0.f; W.Cd = 0.f;
		Check(W.Muzzle && W.BarrelMuzzles.Num() == Spec.Barrels, Label + TEXT(": every visible tube has an independent muzzle"));
		if (!W.Muzzle || W.BarrelMuzzles.Num() != Spec.Barrels) { R->Destroy(); continue; }
		bool Geometry = true, BoreFaces = true; const FVector Axis = W.Muzzle->GetForwardVector();
		for (int32 I = 0; I < W.BarrelMuzzles.Num(); ++I)
		{
			const auto* Tip = W.BarrelMuzzles[I].Get(); Geometry &= IsValid(Tip) && Tip->GetAttachParent() != W.Muzzle->GetAttachParent();
			if (!IsValid(Tip) || !Tip->GetAttachParent()) { BoreFaces = false; continue; }
			Geometry &= FVector::DotProduct(Tip->GetForwardVector(), Axis) > .9999;
			for (int32 J = 0; J < I; ++J) Geometry &= FVector::Dist(Tip->GetComponentLocation(), W.BarrelMuzzles[J]->GetComponentLocation()) > 1.f;
			// Inspect rendered crown geometry rather than recomputing the muzzle formula.
			bool AtFace = false;
			for (const USceneComponent* Child : Tip->GetAttachParent()->GetAttachChildren()) if (const auto* Mesh = Cast<UStaticMeshComponent>(Child)) if (Mesh->GetStaticMesh())
			{
				const auto Bounds = Mesh->GetStaticMesh()->GetBounds();
				if (Mesh->ComponentHasTag(TEXT("RDGunArt")))
				{
					// A baked cluster has real hollow bores, so there is no vertex at
					// the hole's centre. Its front rim must surround this local tip.
					const FVector LocalTip = Mesh->GetComponentTransform().InverseTransformPosition(Tip->GetComponentLocation());
					const auto* Data = Mesh->GetStaticMesh()->GetRenderData();
					uint8 Quadrants = 0;
					if (Data && Data->LODResources.Num() && FMath::Abs(LocalTip.X - Bounds.Origin.X - Bounds.BoxExtent.X) < .4f)
					{
						const auto& Positions = Data->LODResources[0].VertexBuffers.PositionVertexBuffer;
						if (Positions.GetVertexData()) for (uint32 Vertex = 0; Vertex < Positions.GetNumVertices(); ++Vertex)
						{
							const FVector V(Positions.VertexPosition(Vertex));
							const FVector Offset = V - LocalTip;
							const double RadiusSq = Offset.Y * Offset.Y + Offset.Z * Offset.Z;
							if (FMath::Abs(Offset.X) < .25f && RadiusSq > .0025 && RadiusSq < 9.)
								Quadrants |= uint8(1u << ((Offset.Y >= 0. ? 1 : 0) | (Offset.Z >= 0. ? 2 : 0)));
						}
					}
					AtFace |= Quadrants == 15;
				}
				else for (float Sign : {-1.f, 1.f})
				{
					const FVector Face = Mesh->GetComponentTransform().TransformPosition(Bounds.Origin + FVector(0, 0, Sign * Bounds.BoxExtent.Z));
					AtFace |= FVector::Dist(Face, Tip->GetComponentLocation()) < .2f;
				}
			}
			BoreFaces &= AtFace;
		}
		Check(Geometry, Label + TEXT(": distinct tips attach to rotor and share its X firing axis"));
		Check(BoreFaces, Label + TEXT(": muzzle pivots coincide with visible barrel-end faces"));
		auto Trigger = [&](bool On) { R->Input.bFireL = On && W.Group == 'L'; R->Input.bFireR = On && W.Group == 'R'; R->Input.bFireS = On && W.Group == 'S'; };
		auto Rounds = [&]() { TArray<ARobotProjectile*> Out; for (TActorIterator<ARobotProjectile> It(World); It; ++It) if (!It->IsActorBeingDestroyed() && It->ShotOwner.Get() == R) Out.Add(*It); return Out; };
		auto ClearRounds = [&]() { for (auto* Round : Rounds()) Round->Destroy(); };
		Trigger(true); R->Tick(0.f);
		Check(R->Tally.Shots == 0 && W.ShotSequence == 0, Label + TEXT(": cold trigger cannot shoot before spin-up"));
		float FirstShot = -1.f;
		for (int32 I = 0; I < 240 && R->Tally.Shots == 0; ++I) { R->Tick(1.f / 120.f); if (R->Tally.Shots) FirstShot = float(I + 1) / 120.f; }
		Check(FirstShot > .05f && FirstShot < 1.5f, Label + TEXT(": native first shot waits for visible acceleration")); ClearRounds();
		// Hold at full speed, then explicitly ready one pulse at a time to visit every physical tube.
		for (int32 I = 0; I < 120; ++I) { W.Cd = 1000.f; R->Tick(1.f / 120.f); } ClearRounds();
		bool Origins = true, Directions = true, Accounting = true;
		for (int32 I = 0; I < Spec.Barrels * 2; ++I)
		{
			const uint32 Sequence = W.ShotSequence; const int32 BeforeShots = R->Tally.Shots; W.Cd = W.RecoveryLeft = 0.f; R->Tick(.001f);
			const auto Spawned = Rounds(); const int32 Tube = RobotRotary::ShotBarrelIndex(Spec, W.Rotary.PhaseDegrees, Sequence);
			Accounting &= Spawned.Num() == 1 && R->Tally.Shots == BeforeShots + 1 && W.ShotSequence == Sequence + 1;
			if (Spawned.Num() == 1)
			{
				Origins &= FVector::Dist(Spawned[0]->GetActorLocation(), W.BarrelMuzzles[Tube]->GetComponentLocation()) < .2f;
				Directions &= FVector::DotProduct(Spawned[0]->Vel.GetSafeNormal(), W.BarrelMuzzles[Tube]->GetForwardVector()) > .99999
					&& FVector::DotProduct(W.Muzzle->GetForwardVector(), W.BarrelMuzzles[Tube]->GetForwardVector()) > .99999;
				const int32 PerCluster = Spec.Barrels / Spec.Clusters, Cluster = Tube / PerCluster;
				const auto* Carrier = W.BarrelMuzzles[Tube]->GetAttachParent();
				const FVector Up = Carrier->GetAttachParent()->GetUpVector();
				const double SelectedHeight = FVector::DotProduct(W.BarrelMuzzles[Tube]->GetComponentLocation() - Carrier->GetComponentLocation(), Up);
				for (int32 J = Cluster * PerCluster; J < (Cluster + 1) * PerCluster; ++J)
					Origins &= SelectedHeight + .02 >= FVector::DotProduct(W.BarrelMuzzles[J]->GetComponentLocation() - Carrier->GetComponentLocation(), Up);
			}
			ClearRounds();
		}
		Check(Origins && Directions, Label + TEXT(": native rounds leave the selected physical tip along its barrel"));
		Check(Accounting, Label + TEXT(": one trigger pulse produces one round/tally/sequence step"));
		const int32 StartShots = R->Tally.Shots; W.Cd = 0.f;
		for (int32 I = 0; I < 120; ++I) { R->Tick(1.f / 120.f); ClearRounds(); }
		const int32 Fired = R->Tally.Shots - StartShots;
		const int32 Minimum = FMath::FloorToInt(1.f / (FMath::CeilToFloat(120.f / Authored.FireRate) / 120.f)) - 1;
		Check(Fired >= Minimum && Fired <= FMath::CeilToInt(Authored.FireRate) + 1, Label + FString::Printf(TEXT(": authored rate remains bounded (%d shots in 1 s)"), Fired));
		Trigger(false); const int32 ReleasedShots = R->Tally.Shots; const float RunningSpeed = W.Rotary.Speed01; R->Tick(.08f);
		Check(R->Tally.Shots == ReleasedShots && W.Rotary.Speed01 > 0.f && W.Rotary.Speed01 < RunningSpeed, Label + TEXT(": release coasts without damage/projectile emission"));
		const auto Paused = W.Rotary; R->Tick(0.f);
		Check(W.Rotary.Speed01 == Paused.Speed01 && W.Rotary.PhaseDegrees == Paused.PhaseDegrees, Label + TEXT(": paused native tick preserves momentum"));
		Trigger(true); W.Fit.Def.Heat = FMath::Max(1.f, Authored.Heat);
		auto Blocked = [&](const TFunction<void(bool)>& Set)
		{
			// Each gate gets an otherwise fully ready gun; a previous stop cannot mask a missing gate.
			W.Rotary.Speed01 = 1.f; W.Cd = W.RecoveryLeft = 0.f; Set(true); const int32 Before = R->Tally.Shots;
			R->Tick(0.f); const bool Good = R->Tally.Shots == Before && Rounds().IsEmpty(); Set(false); return Good;
		};
		bool Gates = Blocked([&](bool B) { R->bSafe = B; });
		Gates &= Blocked([&](bool B) { R->JamT = B ? 1.f : 0.f; });
		Gates &= Blocked([&](bool B) { Combat->bFighting = !B; });
		Gates &= Blocked([&](bool B) { R->bKO = B; });
		Gates &= Blocked([&](bool B) { R->bDead = B; });
		Gates &= Blocked([&](bool B) { R->Heat = B ? R->Stats.HeatCap : 0.f; });
		Gates &= Blocked([&](bool B) { W.LocalHeat = B ? W.ThermalProfile().Capacity : 0.f; });
		Gates &= Blocked([&](bool B) { R->Parts.FindChecked(W.PartKey).bDetached = B; });
		if (auto* MountPart = R->Parts.Find(FName(*W.Fit.Slot))) Gates &= Blocked([&](bool B) { MountPart->bDestroyed = B; });
		Check(Gates, Label + TEXT(": independently ready safety/jam/match/KO/death/core/local-heat/detached/mount gates all block fire"));
		// A late remote snapshot must pose a cold observer before any muzzle event/LastShot exists.
		Trigger(false); W.LastShot = -9.f; R->bNetBuilt = true; R->NetRotary.SetNum(1);
		const uint32 ExistingSequence = W.ShotSequence;
		R->NetRotary[0].Speed = 91; R->NetRotary[0].Phase = 49151; R->NetRotary[0].bDrive = true; R->NetRotary[0].ShotSequence = ExistingSequence;
		R->OnRep_NetRotary();
		const auto* RemoteTip = W.ShotMuzzle();
		Check(FMath::IsNearlyEqual(W.Rotary.Speed01, 91.f / 255.f, .0001f) && W.Rotary.bDrive && W.ShotSequence == ExistingSequence
			&& RemoteTip && RemoteTip->GetAttachParent()->GetRelativeTransform().GetRotation().RotateVector(FVector::RightVector).Equals(
				FQuat(FVector::ForwardVector, FMath::DegreesToRadians(270.f)).RotateVector(FVector::RightVector), .0002)
			&& W.LastShot == -9.f && R->Tally.Shots == ReleasedShots, Label + TEXT(": remote snapshot spins/poses the selected tube without a local shot or duplicate damage"));
		R->NetRotary[0].ShotSequence = ExistingSequence + 1; R->OnRep_NetRotary();
		Check(W.ShotSequence == ExistingSequence + 1 && W.ShotMuzzle() == W.BarrelMuzzles[RobotRotary::ShotBarrelIndex(Spec, W.Rotary.PhaseDegrees, ExistingSequence + 1)].Get()
			&& R->Tally.Shots == ReleasedShots && Rounds().IsEmpty(), Label + TEXT(": remote shot sequence advances tube selection without replaying gameplay"));
		if (auto* Part = R->Parts.Find(W.PartKey)) Part->bDestroyed = true;
		R->Tick(.05f);
		Check(R->Tally.Shots == ReleasedShots && W.Rotary.Speed01 == 0.f && !W.Rotary.bDrive, Label + TEXT(": destroyed gun stops its drive and cannot fire"));
		ClearRounds();
		TWeakObjectPtr<USceneComponent> OldTip(W.BarrelMuzzles[0].Get());
		FRobotLoadout FixedLoadout = Loadout; FixedLoadout.Weapons[Slots[Mount]] = TEXT("mg");
		R->InitRobot(0, FixedLoadout, FItemStateFn(), TEXT("Rotary replaced with fixed MG"));
		Check(R->Weapons.Num() == 1 && R->Weapons[0].Fit.Id == TEXT("mg") && R->Weapons[0].BarrelMuzzles.IsEmpty()
			&& R->Weapons[0].Rotary.Speed01 == 0.f && R->Weapons[0].ShotSequence == 0 && (!OldTip.IsValid() || !OldTip->IsRegistered()), Label + TEXT(": rebuild removes old tubes, drive and shot sequence"));
		R->Destroy();
	}
	// Two fixed tubes alternate real origins without acquiring a rotary startup penalty.
	{
		FRobotLoadout Lo; Lo.Weapons.Add(TEXT("armL"), TEXT("twinHmg"));
		auto* R = World->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(), FTransform::Identity, Spawn);
		if (R)
		{
			R->InitRobot(0, Lo, FItemStateFn(), TEXT("Fixed twin control")); R->Place(FVector2D(45000.f, 35000.f), 0.f); R->SetActorTickEnabled(false); R->SuperId.Reset();
			bool Twin = R->Weapons.Num() == 1;
			if (Twin)
			{
				auto& W = R->Weapons[0]; Twin &= W.BarrelMuzzles.Num() == 2 && !RobotRotary::Spec(W.Fit).IsRotary();
				W.Fit.Def.Heat = W.Fit.Def.Impulse = W.Fit.Def.Spread = 0.f; W.Fit.Def.ShotRecovery = 0.f; R->Input.bFireL = true;
				for (int32 I = 0; I < 4 && Twin; ++I)
				{
					W.Cd = 0.f; R->Tick(.001f); int32 Rounds = 0;
					for (TActorIterator<ARobotProjectile> It(World); It; ++It) if (!It->IsActorBeingDestroyed() && It->ShotOwner.Get() == R)
					{ ++Rounds; Twin &= FVector::Dist(It->GetActorLocation(), W.BarrelMuzzles[I % 2]->GetComponentLocation()) < .2f; It->Destroy(); }
					Twin &= Rounds == 1 && W.ShotSequence == uint32(I + 1) && W.Rotary.Speed01 == 0.f;
				}
			}
			Check(Twin, TEXT("fixed Twin HMG alternates its two visible tips immediately, with one round per shot and no spin-up")); R->Destroy();
		}
		else Check(false, TEXT("fixed Twin HMG fixture spawns"));
	}
	Combat->bFighting = WasFighting;
	UE_LOG(LogTemp, Display, TEXT("ROTARY_TEST_COMPLETE passed=%d failed=%d"), Passed, Failed);
	if (Args.Contains(TEXT("quit"))) FPlatformMisc::RequestExit(false);
}
FAutoConsoleCommandWithWorldAndArgs RotaryTest(TEXT("rd.RotaryTest"), TEXT("Native rotary tips, inertia, cooldown/heat gates and projectile accounting on all six guns, left/right arms, shoulders and scaled/sculpted frames. [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunRotaryTest));
}
#endif
