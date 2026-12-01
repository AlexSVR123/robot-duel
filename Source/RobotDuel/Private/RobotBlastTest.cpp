// Development integration checks use real shot traces, collision cover, modules and Chaos impulses.
#include "RobotCombat.h"
#include "RobotPawn.h"
#include "RobotProjectile.h"
#include "RobotModules.h"
#include "RobotDuelGameMode.h"
#include "RobotBlastModel.h"
#include "RobotArena.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "TimerManager.h"
#include <limits>

#if !UE_BUILD_SHIPPING
namespace
{
	struct FBlastIntegration : TSharedFromThis<FBlastIntegration>
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<ARobotPawn> Target, Source;
		TWeakObjectPtr<AActor> Cover, PropA, PropB;
		FTimerHandle Timer;
		int32 Passed = 0, Failed = 0, Phase = 0, Tile = INDEX_NONE;
		bool bQuit = false;
		float DelayedBefore = 0.f;
		void Check(bool Ok, const TCHAR* Name)
		{
			if (Ok) ++Passed; else ++Failed;
			UE_LOG(LogTemp, Display, TEXT("BLAST_TEST %s: %s"), Ok ? TEXT("PASS") : TEXT("FAIL"), Name);
		}
		float Health() const
		{
			float V = Target->PilotHp;
			for (const auto& P : Target->Parts) V += P.Value.Hp;
			for (const auto& T : Target->Tiles) V += T.Hp;
			return V;
		}
		void Reset()
		{
			for (auto& P : Target->Parts) { P.Value.Hp = P.Value.MaxHp = 1000.f; P.Value.Armor = 0.f; }
			for (auto& T : Target->Tiles) { T.Hp = T.MaxHp = 1000.f; T.Armor = 0.f; }
			Target->PilotHp = Target->PilotMax = 1000.f;
			Target->Vel = FVector::ZeroVector; Target->bSafe = false;
			Source->Team = 0; Target->Team = 1;
		}
		bool Contact(FHitResult& H) const
		{
			UStaticMeshComponent* M = Target->Tiles[Tile].Mesh;
			const FVector N = M->GetForwardVector(), P = M->GetComponentLocation();
			FCollisionQueryParams Q(SCENE_QUERY_STAT(BlastIntegrationContact), true);
			for (float Y : {0.f, -20.f, 20.f, -35.f, 35.f})
			for (float Z : {0.f, -20.f, 20.f, -35.f, 35.f})
			{
				const FVector Sample = P + M->GetRightVector() * Y + M->GetUpVector() * Z;
				if (M->LineTraceComponent(H, Sample + N * 300.f, Sample - N * 300.f, Q)) return true;
			}
			return false;
		}
		bool Fire(FRobotShot S)
		{
			FHitResult H;
			if (!Contact(H)) return false;
			S.bPastShield = true; S.Def.Ric = 0.f;
			auto* P = URobotCombatSubsystem::Get(Target.Get())->SpawnProjectile(Source.Get(), S, H.ImpactPoint + H.ImpactNormal * 30.f, -H.ImpactNormal);
			if (!P) return false;
			P->SetActorTickEnabled(false); P->Tick(0.025f);
			return P->IsActorBeingDestroyed();
		}
		AActor* MakeCover(const FVector& At)
		{
			AActor* A = World->SpawnActor<AActor>();
			auto* B = NewObject<UBoxComponent>(A);
			A->SetRootComponent(B); A->AddInstanceComponent(B);
			B->SetBoxExtent(FVector(25.f, 1200.f, 1800.f));
			B->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			B->SetCollisionObjectType(ECC_WorldStatic);
			B->SetCollisionResponseToAllChannels(ECR_Ignore);
			B->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
			B->RegisterComponent(); A->SetActorLocation(At);
			return A;
		}
		AActor* MakeProp(const FVector& At)
		{
			AActor* A = World->SpawnActor<AActor>();
			auto* M = NewObject<UStaticMeshComponent>(A);
			A->SetRootComponent(M); A->AddInstanceComponent(M);
			M->SetStaticMesh(FRobotShapes::Sphere()); M->SetWorldScale3D(FVector(0.5f));
			M->SetCollisionProfileName(TEXT("PhysicsActor")); M->RegisterComponent();
			A->SetActorLocation(At); M->SetEnableGravity(false); M->SetSimulatePhysics(true);
			return A;
		}
		void End()
		{
			World->GetTimerManager().ClearTimer(Timer);
			for (const auto& A : { Cover, PropA, PropB }) if (A.IsValid()) A->Destroy();
			UE_LOG(LogTemp, Display, TEXT("BLAST_TEST_COMPLETE passed=%d failed=%d"), Passed, Failed);
			if (bQuit) FPlatformMisc::RequestExit(false);
		}
		void Step()
		{
			if (!World.IsValid() || !Target.IsValid()) return;
			auto* C = URobotCombatSubsystem::Get(Target.Get());
			if (Phase == 0)
			{
				auto* A = Cast<UPrimitiveComponent>(PropA->GetRootComponent());
				auto* B = Cast<UPrimitiveComponent>(PropB->GetRootComponent());
				const FVector VA = A->GetPhysicsLinearVelocity(), VB = B->GetPhysicsLinearVelocity();
				Check(VA.Y > 1.f && VB.Y < -1.f, TEXT("opposite props receive opposite radial momentum"));
				Check(FMath::Abs(VA.Z) < 1.f && FMath::Abs(VB.Z) < 1.f, TEXT("same-height blast adds no invented upward prop velocity"));
				Check(!VA.ContainsNaN() && !VB.ContainsNaN() && VA.Size() <= 1810.f && VB.Size() <= 1810.f, TEXT("Chaos velocities remain finite and bounded"));
				Check(FMath::Abs(Health() - DelayedBefore) < 0.02f, TEXT("non-perforating Hunter cannot spawn an internal delayed charge"));
				Reset();
				FRobotShot S; S.Def = C->Data().Weapons.FindChecked(TEXT("rockets")); S.Def.bHunter = true;
				S.Damage = 30.f; S.Pen = 999.f; S.bNoMods = true;
				Check(Fire(S), TEXT("perforating Hunter reaches physical armor contact"));
				DelayedBefore = Health(); Phase = 1;
				return;
			}
			Check(Health() < DelayedBefore - 1.f, TEXT("perforating Hunter resolves exactly its intended delayed internal damage"));
			End();
		}
		void WideChecks(URobotCombatSubsystem* C)
		{
			const FWeaponDef& Tandem = C->Data().Weapons.FindChecked(TEXT("tandem"));
			const float Radius = Tandem.Splash;
			Check(FMath::IsNearlyEqual(FRobotBlastModel::Reach(Radius), 11.f), TEXT("Tandem light-splash reach is 11 m, five times its 2.2 m core"));
			Check(FRobotBlastModel::DamageScale(10.f, Radius) > 0.f && FRobotBlastModel::DamageScale(10.f, Radius) < .03f,
				TEXT("10 m Tandem exposure receives a small fraction, not full warhead damage"));
			Check(FRobotBlastModel::DamageScale(11.f, Radius) == 0.f && FRobotBlastModel::DamageScale(12.f, Radius) == 0.f,
				TEXT("outer damage reaches zero continuously with no minimum-damage plateau"));
			const float A = FRobotBlastModel::DamageScale(Radius, Radius), B = FRobotBlastModel::DamageScale(Radius * 3.f, Radius);
			Check(FMath::IsNearlyEqual(B, A * .5f, .00001f), TEXT("outer damage fades linearly from the core edge to five radii"));
			bool Smooth = true; float Previous = 1.f;
			for (int32 I = 0; I <= 1000; ++I)
			{
				const float Value = FRobotBlastModel::DamageScale(Radius * 5.f * I / 1000.f, Radius);
				Smooth &= FMath::IsFinite(Value) && Value >= 0.f && Value <= Previous + .00001f && Previous - Value < .02f;
				Previous = Value;
			}
			Check(Smooth, TEXT("blast envelope is finite, monotonic and continuous across the core and outer band"));
			Reset(); const FVector P = Target->TorsoPos(), Origin = P - FVector(1000.f, 0.f, 0.f);
			float Before = Health(); C->Explode(P - FVector(100.f, 0.f, 0.f), Radius, Tandem.Damage, Tandem.Pen, 0.f, Source.Get());
			const float Near = Before - Health();
			Reset(); Before = Health(); C->Explode(Origin, Radius, Tandem.Damage, Tandem.Pen, 0.f, Source.Get());
			const float Far = Before - Health();
			UE_LOG(LogTemp, Display, TEXT("SPLASH_MEASURE Tandem unarmored fixture: 1m=%.4f HP, 10m=%.4f HP"), Near, Far);
			Check(Far > .01f && Far < Near * .2f, TEXT("a real 10 m near-miss explosion chips robot HP while close impact remains much stronger"));
			Reset(); Before = Health(); C->Explode(P - FVector(1500.f, 0.f, 0.f), Radius, Tandem.Damage, Tandem.Pen, Tandem.Impulse, Source.Get());
			Check(FMath::Abs(Health() - Before) < .01f && Target->Vel.IsNearlyZero(), TEXT("robot beyond the outer radius receives no splash or artificial impulse"));

			AActor* Wall = MakeCover(P - FVector(500.f, 0.f, 0.f));
			Reset(); Before = Health(); C->Explode(Origin, Radius, Tandem.Damage, Tandem.Pen, Tandem.Impulse, Source.Get());
			Check(FMath::Abs(Health() - Before) < .01f && Target->Vel.IsNearlyZero(), TEXT("solid wall blocks the expanded 10 m damage, pilot jolt and momentum"));
			FModuleMk DroneModule; DroneModule.Hp = 100.f;
			auto* Drone = World->SpawnActor<ARobotDrone>();
			Drone->Init(Target.Get(), ERobotDroneKind::Gun, DroneModule, 0); Drone->SetActorTickEnabled(false);
			Drone->SetActorLocation(P + FVector(0.f, 300.f, 0.f));
			C->Explode(Origin, Radius, Tandem.Damage, Tandem.Pen, 0.f, Source.Get());
			Check(Drone->Hp == Drone->MaxHp, TEXT("the same wall blocks distant splash on a real hostile drone"));
			Wall->SetActorEnableCollision(false);
			C->Explode(Origin, Radius, Tandem.Damage, Tandem.Pen, 0.f, Source.Get());
			Check(Drone->Hp < Drone->MaxHp && Drone->bAlive, TEXT("uncovered drone receives small damage in the extended band"));
			Drone->Destroy();
			if (auto* MC = URobotModuleComponent::Of(Target.Get()))
			{
				FFittedModule Shield; Shield.Id = TEXT("shield"); Shield.S.Hp = 300.f; MC->AddModule(Shield);
				Reset(); Wall->SetActorEnableCollision(true); Before = Health(); const float ShieldBefore = MC->ShieldHp;
				C->Explode(Origin, Radius, Tandem.Damage, Tandem.Pen, Tandem.Impulse, Source.Get());
				Check(Health() == Before && MC->ShieldHp == ShieldBefore, TEXT("covered distant shield loses neither energy nor robot HP"));
				Wall->SetActorEnableCollision(false);
				C->Explode(Origin, Radius, Tandem.Damage, Tandem.Pen, Tandem.Impulse, Source.Get());
				Check(Health() == Before && MC->ShieldHp < ShieldBefore && MC->ShieldHp > ShieldBefore - 20.f,
					TEXT("exposed shield absorbs the weak extended splash rather than bypassing its old radius"));
				MC->CollapseShield();
			}
			Wall->Destroy();

			Reset();
			TArray<bool> Alive; for (auto& Plate : Target->Tiles) { Alive.Add(Plate.bAlive); Plate.bAlive = false; }
			Target->Torso().Hp = 200.f; Before = Health(); const int32 Logs = C->LogLines.Num();
			{
				FRulesDef& Rules = const_cast<FRulesDef&>(C->Data().Rules);
				TGuardValue<float> GuaranteedCrit(Rules.CritChance, 1.f);
				C->Explode(Origin, Radius, 1.f, Tandem.Pen, 0.f, Source.Get());
			}
			Check(Health() < Before && Before - Health() < 1.f && C->LogLines.Num() == Logs,
				TEXT("tiny outer fragments cannot trigger a full-strength critical chain, even at 100 percent crit chance"));
			for (int32 I = 0; I < Alive.Num(); ++I) Target->Tiles[I].bAlive = Alive[I];
			Reset();

			// Two destructible components share ONE arena actor: ignoring the
			// entire receiving actor used to make every other wall transparent.
			auto* Arena = World->SpawnActor<ARobotArena>(); Arena->SetActorTickEnabled(false);
			const FVector Probe(60000.f, 60000.f, 9000.f);
			auto Panel = [&](float X, float Hp)
			{
				auto* M = NewObject<UStaticMeshComponent>(Arena); Arena->AddInstanceComponent(M);
				M->SetupAttachment(Arena->GetRootComponent()); M->SetStaticMesh(FRobotShapes::Cube());
				M->SetCollisionProfileName(TEXT("BlockAll")); M->RegisterComponent();
				M->SetWorldScale3D(FVector(1.f, 20.f, 20.f)); M->SetWorldLocation(Probe + FVector(X, 0.f, 0.f));
				Arena->Breakable(M, Hp); return M;
			};
			auto* Front = Panel(400.f, 5.f); auto* Rear = Panel(800.f, 40.f);
			Check(FRobotBlastModel::Exposure(World.Get(), Probe, Rear->GetComponentLocation(), nullptr, Rear) == 0.f,
				TEXT("a receiving component does not ignore the other wall belonging to the same arena actor"));
			const FVector RearScale = Rear->GetComponentScale();
			Arena->BlastStructures(Probe, Radius, 10000.f);
			Check(Front->GetComponentScale().Z < 20.f && Rear->GetComponentScale().Equals(RearScale),
				TEXT("blast can destroy the front wall while the rear wall stays protected for that same event"));
			// Let the next probe represent the cleared breach, without loose
			// freshly spawned chunks temporarily filling it before Chaos ticks.
			for (TActorIterator<AActor> It(World.Get()); It; ++It)
				if (It->ActorHasTag(TEXT("RobotDebris")) && FVector::Dist(It->GetActorLocation(), Probe) < 5000.f) It->SetActorEnableCollision(false);
			Arena->BlastStructures(Probe, Radius, 10000.f);
			Check(Rear->GetComponentScale().Z < RearScale.Z, TEXT("a later explosion reaches the rear wall through the cleared physical breach"));
			Arena->Destroy();
		}
		void Start()
		{
			auto* C = URobotCombatSubsystem::Get(Target.Get());
			WideChecks(C);
			Reset();
			const FVector P = Target->TorsoPos(), O = P - FVector(700.f, 0.f, 0.f);
			Check(C->BlastExposure(O, P, Target.Get()) > 0.99f, TEXT("uncovered finite sample receives blast"));
			Cover = MakeCover((O + P) * 0.5f);
			Check(C->BlastExposure(O, P, Target.Get()) < 0.01f, TEXT("solid world cover blocks all sampled blast rays"));
			float Before = Health(); C->Explode(O, 12.f, 60.f, 20.f, 55.f, Source.Get());
			Check(FMath::Abs(Health() - Before) < 0.02f && Target->Vel.IsNearlyZero(), TEXT("solid cover blocks damage, pilot jolt and robot impulse"));
			Cover->SetActorEnableCollision(false);
			Before = Health(); C->Explode(O, 12.f, 60.f, 20.f, 55.f, Source.Get());
			Check(Health() < Before - 0.1f && Target->Vel.X > 0.f, TEXT("same blast damages and pushes the uncovered robot away"));
			Check(FMath::Abs(Target->Vel.Y) < 0.001f && Target->Vel.Z == 0.f && Target->Vel.Size() <= 8.01f, TEXT("robot pressure direction is radial, finite and bounded"));
			Reset(); Before = Health(); C->Explode(P - FVector(500.f, 0.f, 0.f), 15.f, 40.f, 10.f, 0.f, Source.Get()); const float Near = Before - Health();
			Reset(); Before = Health(); C->Explode(P - FVector(1000.f, 0.f, 0.f), 15.f, 40.f, 10.f, 0.f, Source.Get());
			Check(Near > Before - Health() && Before > Health(), TEXT("exposed damage decreases with stand-off distance"));
			Reset(); Before = Health();
			C->Explode(P, 0.f, 30.f, 10.f, 20.f, Source.Get());
			C->Explode(P, 5.f, std::numeric_limits<float>::quiet_NaN(), 10.f, 20.f, Source.Get());
			Check(Health() == Before && Target->Vel.IsNearlyZero(), TEXT("zero radius and nonfinite damage cannot corrupt simulation"));
			Check(C->BlastExposure(FVector(std::numeric_limits<float>::quiet_NaN(), 0.f, 0.f), P) == 0.f, TEXT("nonfinite blast query fails closed"));
			auto* MC = URobotModuleComponent::Of(Target.Get());
			if (MC)
			{
				FFittedModule Shield; Shield.Id = TEXT("shield"); Shield.S.Hp = 300.f; MC->AddModule(Shield);
				Target->bSafe = true; Before = Health(); const float ShieldBefore = MC->ShieldHp;
				C->Explode(O, 12.f, 80.f, 20.f, 55.f, Source.Get());
				Check(Health() == Before && MC->ShieldHp == ShieldBefore && Target->Vel.IsNearlyZero(), TEXT("safe robot loses no HP, shield energy or momentum"));
				Target->bSafe = false; Source->Team = Target->Team;
				C->Explode(O, 12.f, 80.f, 20.f, 55.f, Source.Get());
				Check(Health() == Before && MC->ShieldHp == ShieldBefore && Target->Vel.IsNearlyZero(), TEXT("teammate blast cannot drain shield or push robot"));
				Source->Team = 0; Cover->SetActorEnableCollision(true);
				C->Explode(O, 12.f, 80.f, 20.f, 55.f, Source.Get());
				Check(MC->ShieldHp == ShieldBefore, TEXT("shield behind opaque cover absorbs no imaginary energy"));
				Cover->SetActorEnableCollision(false);
				C->Explode(O, 12.f, 80.f, 20.f, 55.f, Source.Get());
				Check(MC->ShieldHp < ShieldBefore, TEXT("exposed shield absorbs the arriving hostile blast"));
				MC->CollapseShield();
			}
			else Check(false, TEXT("module component fixture exists"));
			Reset(); FHitResult H;
			if (!Contact(H)) { Check(false, TEXT("armor component collision fixture")); End(); return; }
			FRobotShot Rocket; Rocket.Def = C->Data().Weapons.FindChecked(TEXT("rockets")); Rocket.Damage = 30.f; Rocket.Pen = 12.f; Rocket.bNoMods = true;
			Before = Health(); Check(Fire(Rocket), TEXT("armed rocket detonates at contact instead of ricocheting")); const float Direct = Before - Health();
			Reset(); Before = Health(); C->Explode(H.ImpactPoint + H.ImpactNormal * 8.f, Rocket.Def.Splash, 30.f, 12.f, Rocket.Def.Impulse * 0.8f, Source.Get());
			Check(Direct > Before - Health() && Direct < 150.f, TEXT("contact contribution exceeds pure splash without a second full warhead hit"));
			Reset(); FRobotShot Cluster; Cluster.Def = C->Data().Weapons.FindChecked(TEXT("cluster")); Cluster.Damage = Cluster.Def.Damage; Cluster.Pen = Cluster.Def.Pen;
			Check(Fire(Cluster), TEXT("cluster parent physically detonates"));
			TArray<ARobotProjectile*> Children;
			bool ChildFlags = true;
			for (TActorIterator<ARobotProjectile> It(World.Get()); It; ++It) if (!It->IsActorBeingDestroyed() && It->Shot.WeaponKey == TEXT("cluster_bomblet"))
			{
				Children.Add(*It); It->SetActorTickEnabled(false);
				ChildFlags &= !It->Shot.Def.bHasCluster && !It->Shot.Def.bHunter && It->Shot.bNoMods && It->ShotOwner.Get() == Source.Get() && It->Shot.Damage == Cluster.Def.Cluster.Damage && It->Shot.Def.Drop == 1.f;
			}
			Check(Children.Num() == Cluster.Def.Cluster.N && ChildFlags, TEXT("cluster creates bounded ballistic children once, retaining source and suppressing duplicate modules"));
			bool Finished=true;for(auto* Child:Children){for(int32 I=0;I<1000 && !Child->IsActorBeingDestroyed();++I)Child->Tick(.02f);Finished&=Child->IsActorBeingDestroyed();}
			int32 Remaining = 0; for (TActorIterator<ARobotProjectile> It(World.Get()); It; ++It) if (!It->IsActorBeingDestroyed() && It->Shot.WeaponKey == TEXT("cluster_bomblet")) ++Remaining;
			Check(Finished && Remaining==0,TEXT("bomblets collide or leave the loaded scene without recursive splits"));
			Reset();
			const FVector PropOrigin = P + FVector(0.f, 5000.f, 0.f);
			PropA = MakeProp(PropOrigin + FVector(0.f, 400.f, 0.f)); PropB = MakeProp(PropOrigin - FVector(0.f, 400.f, 0.f));
			C->Explode(PropOrigin, 10.f, 0.f, 0.f, 55.f, Source.Get());
			for (auto& Part : Target->Parts) Part.Value.Armor = 10000.f;
			for (auto& Plate : Target->Tiles) Plate.Armor = 10000.f;
			FRobotShot Hunter = Rocket; Hunter.Def.bHunter = true; Hunter.Pen = 1.f;
			Check(Fire(Hunter), TEXT("non-perforating Hunter physically detonates outside armor"));
			DelayedBefore = Health();
			const auto Self = AsShared(); World->GetTimerManager().SetTimer(Timer, [Self]() { Self->Step(); }, 0.25f, true);
		}
	};
	void RunBlastTest(const TArray<FString>& Args, UWorld* World)
	{
		auto* G = World ? World->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
		if (!G) return;
		G->PlayerPreset = 1; G->EnemyPreset = 1; G->EnterMenu();
		if (G->Robots.Num() < 2) return;
		auto Test = MakeShared<FBlastIntegration>(); Test->World = World; Test->Target = G->Robots[1]; Test->Source = G->Robots[0]; Test->bQuit = Args.Contains(TEXT("quit"));
		for (auto* R : { Test->Target.Get(), Test->Source.Get() })
		{
			R->SetActorTickEnabled(false);
			if (auto* MC = URobotModuleComponent::Of(R)) { MC->SetComponentTickEnabled(false); if (MC->ShieldUp()) MC->CollapseShield(); }
		}
		Test->Target->SetActorLocation(FVector(30000.f, 30000.f, 6000.f)); Test->Source->SetActorLocation(FVector(35000.f, 30000.f, 6000.f));
		for (int32 I = 0; I < Test->Target->Tiles.Num(); ++I) if (Test->Target->Tiles[I].Zone == TEXT("armL")) { Test->Tile = I; break; }
		Test->Check(Test->Tile != INDEX_NONE, TEXT("isolated physical armor fixture initialized"));
		if (Test->Tile == INDEX_NONE) { Test->End(); return; }
		Test->Start();
	}
	FAutoConsoleCommandWithWorldAndArgs BlastTest(TEXT("rd.BlastTest"), TEXT("Physical contact, blast cover, shields, radial impulse, Hunter and cluster integration. Optional quit."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunBlastTest));
}
#endif
