// Development-only integration check: actual collision traces, combat rules, assets and Chaos ticks.
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotDuelGameMode.h"
#include "Components/DecalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/BoxComponent.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/PhysicsConstraintComponent.h"
#include "TimerManager.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FDamageIntegration : TSharedFromThis<FDamageIntegration>
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<ARobotPawn> Target, Shooter;
		TWeakObjectPtr<AActor> ArmChunk;
		FRobotShot Shot;
		FTimerHandle Timer;
		int32 Phase = 0, Ticks = 0, Tile = INDEX_NONE, Passed = 0, Failed = 0;
		bool Bent = false, Torn = false, bQuit = false, bCapture = false;
		float FailTime = 0.f;
		void Check(bool bOk, const TCHAR* Name)
		{
			if (bOk) ++Passed; else ++Failed;
			UE_LOG(LogTemp, Display, TEXT("DAMAGE_TEST %s: %s"), bOk ? TEXT("PASS") : TEXT("FAIL"), Name);
		}
		bool Trace(UStaticMeshComponent* Mesh, FHitResult& Hit)
		{
			if (!Mesh) return false;
			const FVector N = Mesh->GetForwardVector();
			FCollisionQueryParams Q(SCENE_QUERY_STAT(DamageIntegration), true);
			for (float Y : {0.f, -20.f, 20.f, -35.f, 35.f})
			for (float Z : {0.f, -20.f, 20.f, -35.f, 35.f})
			{
				// Continue shooting the surviving material around a real puncture.
				FVector Center = Mesh->GetComponentTransform().TransformPosition(FVector(0.f, Y, Z));
				if (Mesh->LineTraceComponent(Hit, Center + N * 250.f, Center - N * 250.f, Q)) return true;
			}
			return false;
		}
		void End()
		{
			World->GetTimerManager().ClearTimer(Timer);
			UE_LOG(LogTemp, Display, TEXT("DAMAGE_TEST_COMPLETE passed=%d failed=%d"), Passed, Failed);
			if (bQuit) FPlatformMisc::RequestExit(false);
		}
		void Step()
		{
			if (!World.IsValid() || !Target.IsValid()) return;
			ARobotPawn* R = Target.Get();
			auto* C = URobotCombatSubsystem::Get(R);
			FRobotPart* Arm = R->Part(TEXT("armL"));
			if (!Arm || ++Ticks > 100) { Check(false, TEXT("test completed within timeout")); End(); return; }
			if (Phase == 5) { End(); return; }
			if (Phase == 0)
			{
				if (!R->Tiles[Tile].bAlive)
				{
					Check(Bent && Torn, TEXT("plate progressed through bent and torn mesh stages"));
					Check(!R->Tiles[Tile].Mesh->IsVisible() && R->Tiles[Tile].Mesh->GetCollisionEnabled() == ECollisionEnabled::NoCollision, TEXT("broken plate removed from rendering and shot collision"));
					bool Moving = false, CarriesMark = false;
					for (TActorIterator<AActor> It(World.Get()); It; ++It) if (It->ActorHasTag(TEXT("RobotDamageDebris")))
					{
						if (auto* P = Cast<UPrimitiveComponent>(It->GetRootComponent())) Moving |= P->IsSimulatingPhysics() && P->GetMass() >= 3.f && !P->GetPhysicsLinearVelocity().IsNearlyZero();
						TArray<UDecalComponent*> Marks; It->GetComponents(Marks); CarriesMark |= Marks.Num() > 0;
					}
					Check(Moving && CarriesMark, TEXT("plate debris simulates mass and momentum and retains its attached impact mark"));
					Phase = 1;
					Arm->MaxHp = Arm->Hp = 160.f;
					return;
				}
				FHitResult Hit;
				if (!Trace(R->Tiles[Tile].Mesh, Hit)) { Check(false, TEXT("trace struck armor geometry")); End(); return; }
				if (Ticks == 1)
				{
					const float Before = R->Tiles[Tile].Hp;
					const int32 OriginalTeam = Shooter->Team;
					Shooter->Team = R->Team;
					C->Impact(Shooter.Get(), Shot, Hit, -Hit.ImpactNormal, Shot.Damage, false);
					Check(R->Tiles[Tile].Hp == Before && R->DamageMarkCount() == 0, TEXT("friendly hits cause neither damage nor persistent wounds"));
					Shooter->Team = OriginalTeam;
					C->Impact(R, Shot, Hit, -Hit.ImpactNormal, Shot.Damage, false);
					Check(R->Tiles[Tile].Hp < Before, TEXT("self damage resolves through normal combat path"));
				}
				else C->Impact(Shooter.Get(), Shot, Hit, -Hit.ImpactNormal, Shot.Damage, false);
				Bent |= R->Tiles[Tile].Stage == 1; Torn |= R->Tiles[Tile].Stage == 2;
				if (bCapture && R->Tiles[Tile].Stage == 2 && R->Tiles[Tile].bAlive)
					FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/DamageArmor.png"), false, false);
				// Isolate armor progression from internal bleed for this fixture only.
				Arm->Hp = Arm->MaxHp;
				return;
			}
			if (Phase == 1)
			{
				if (Arm->Hp / Arm->MaxHp < 0.4f)
				{
					Check(Arm->bShellOpen, TEXT("damaged arm exposes modeled actuators and hydraulic frame"));
					Check(Arm->JointAngle.Size() > 1.f, TEXT("damaged shoulder sags and reacts before failure"));
					if (!R->Weapons.IsEmpty())
					{
						bool Unstable = false;
						for (const auto& W : R->Weapons) if (W.Fit.Slot == TEXT("armL")) Unstable |= R->ArmAimError(W) > 0.3f;
						Check(Unstable, TEXT("shoulder damage changes weapon accuracy"));
					}
					if (bCapture) FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/DamageArm.png"), false, false);
					Phase = 2; return;
				}
				FHitResult Hit;
				if (!Trace(Arm->Meshes[0], Hit)) { Check(false, TEXT("trace struck arm geometry")); End(); return; }
				C->Impact(Shooter.Get(), Shot, Hit, -Hit.ImpactNormal, Shot.Damage, false);
				return;
			}
			if (Phase == 2)
			{
				FHitResult Hit;
				if (!Trace(Arm->Meshes[0], Hit)) { Check(false, TEXT("trace struck exposed arm geometry")); End(); return; }
				for (int32 I = 0; I < 70; ++I)
				{
					Hit.ImpactPoint += FVector(0.f, 4.f, 1.f);
					R->AddImpactMark(Hit, -Hit.ImpactNormal, 24.f, true, false);
				}
				Check(R->DamageMarkCount() <= 48 && R->DamageMarkCount() > 0, TEXT("sustained fire respects the 48-mark budget"));
				R->RecordImpact(Hit, -Hit.ImpactNormal, Shot.Def.Impulse, 200.f, Shot.Pen, false);
				C->ApplyPartDamage(R, TEXT("armL"), 200.f, Shooter.Get());
				Check(Arm->bDestroyed && Arm->bDetached, TEXT("lethal arm damage disables the logical arm"));
				const FRobotPart* Gun = R->Part(TEXT("w_armL"));
				Check(!Gun || (Gun->bDetached && Gun->bDestroyed), TEXT("failed arm carries and disables its mounted weapon"));
				for (TActorIterator<AActor> It(World.Get()); It; ++It) if (It->ActorHasTag(TEXT("RobotBrokenArm"))) ArmChunk = *It;
				Check(ArmChunk.IsValid(), TEXT("arm and weapon spawned as one rigid assembly"));
				FailTime = World->GetTimeSeconds(); Phase = 3; return;
			}
			if (Phase == 3)
			{
				TArray<UPhysicsConstraintComponent*> Joints;
				if (ArmChunk.IsValid()) ArmChunk->GetComponents(Joints);
				Check(Joints.Num() == 1 && !Joints[0]->IsBroken(), TEXT("failed arm hangs from a live Chaos constraint"));
				Phase = 4; return;
			}
			if (World->GetTimeSeconds() - FailTime < 1.7f) return;
			TArray<UPhysicsConstraintComponent*> Joints;
			if (ArmChunk.IsValid()) ArmChunk->GetComponents(Joints);
			Check(ArmChunk.IsValid() && Joints.Num() == 0, TEXT("joint tears loose after its hanging phase"));
			if (ArmChunk.IsValid())
			{
				auto* P = Cast<UPrimitiveComponent>(ArmChunk->GetRootComponent());
				Check(P && P->IsSimulatingPhysics() && P->GetMass() >= 120.f, TEXT("released arm retains a plausible rigid-body mass"));
			}
			if (bCapture) { FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/DamageReleased.png"), false, false); Phase = 5; return; }
			End();
		}
	};
	void RunDamageTest(const TArray<FString>& Args, UWorld* World)
	{
		auto* G = World ? World->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
		if (!G) return;
		G->PlayerPreset = 1; G->EnemyPreset = 1; G->EnterMenu();
		if (G->Robots.Num() < 2) return;
		auto Test = MakeShared<FDamageIntegration>(); Test->World = World;
		Test->Target = G->Robots[1]; Test->Shooter = G->Robots[0]; Test->bQuit = Args.Contains(TEXT("quit"));
		Test->bCapture = Args.Contains(TEXT("capture"));
		if (Test->bCapture)
		{
			ARobotPawn* R = Test->Target.Get();
			const FVector Center = R->PartPos(TEXT("armL"));
			const FVector Position = Center + R->TorsoPivot->GetForwardVector() * 550.f - R->TorsoPivot->GetRightVector() * 650.f + FVector(0.f, 0.f, 140.f);
			auto* Camera = World->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), Position, (Center - Position).Rotation());
			Camera->GetCameraComponent()->SetFieldOfView(45.f);
			if (auto* PC = World->GetFirstPlayerController()) { PC->SetViewTarget(Camera); if (PC->GetHUD()) PC->GetHUD()->bShowHUD = false; }
		}
		Test->Shot.Def = URobotDuelDataSubsystem::D(G).Weapons.FindChecked(TEXT("autocannon"));
		Test->Shot.Def.Ric = 0.f; Test->Shot.bNoMods = true;
		Test->Shot.Damage = Test->Shot.Def.Damage; Test->Shot.Pen = Test->Shot.Def.Pen;
		for (int32 I = 0; I < Test->Target->Tiles.Num(); ++I) if (Test->Target->Tiles[I].Zone == TEXT("armL")) { Test->Tile = I; break; }
		Test->Check(Test->Tile != INDEX_NONE && LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/RobotArt/Damage/M_RobotImpact.M_RobotImpact")), TEXT("test fixture and persistent impact material loaded"));
		if (Test->Tile == INDEX_NONE) { Test->End(); return; }
		// A thicker plate fixture lets both deformation thresholds be observed using stock autocannon rounds.
		Test->Target->Tiles[Test->Tile].Hp = Test->Target->Tiles[Test->Tile].MaxHp = 100.f;
		World->GetTimerManager().SetTimer(Test->Timer, [Test]() { Test->Step(); }, 0.4f, true);
	}
	FAutoConsoleCommandWithWorldAndArgs DamageTest(TEXT("rd.DamageTest"), TEXT("Development integration test for localized armor and shoulder failure. Optional 'quit' exits the standalone process."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunDamageTest));
}
#endif
