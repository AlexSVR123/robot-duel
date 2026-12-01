// Controlled visual regression scene. It uses the real pooled recipes/materials,
// not combat damage, so captures can separate contact direction from AI motion.
#include "RobotFx.h"
#include "RobotArt.h"
#include "RobotAtmosphere.h"
#include "RobotScars.h"
#include "RobotPawn.h"
#include "RobotProjectile.h"
#include "RobotCombat.h"
#include "RobotDuelGameMode.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

#if WITH_EDITOR
namespace
{
	struct FImpactPreview : TSharedFromThis<FImpactPreview>
	{
		TWeakObjectPtr<UWorld> World;
		FTimerHandle Timer;
		TArray<FString> Cases;
		TArray<TWeakObjectPtr<AActor>> Actors;
		TWeakObjectPtr<UStaticMeshComponent> Panel;
		FVector Origin = FVector(0, -7500, 0);
		int32 CaseIndex = -1, CaptureIndex = 0;
		float StageStart = 0.f, EmittedAt = 0.f;
		bool bCapture = false, bQuit = false, bEmitted = false;

		UStaticMeshComponent* Box(const FVector& Pos, const FVector& SizeM, const FRobotSurface& Surface)
		{
			UWorld* W = World.Get(); if (!W) return nullptr;
			AActor* A = W->SpawnActor<AActor>(); if (!A) return nullptr;
			Actors.Add(A);
			auto* C = NewObject<UStaticMeshComponent>(A);
			A->SetRootComponent(C);
			C->SetMobility(EComponentMobility::Movable);
			C->SetStaticMesh(FRobotShapes::Cube());
			C->SetMaterial(0, FRobotArt::Surface(A, Surface));
			C->SetCollisionObjectType(ECC_WorldStatic);
			C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			C->SetCollisionResponseToAllChannels(ECR_Block);
			C->SetCanEverAffectNavigation(false);
			C->RegisterComponent();
			C->SetWorldLocation(Origin + Pos);
			C->SetWorldScale3D(SizeM);
			return C;
		}
		void Light(const FVector& Pos, float Intensity, const FLinearColor& Color)
		{
			UWorld* W = World.Get(); if (!W) return;
			AActor* A = W->SpawnActor<AActor>(); if (!A) return;
			Actors.Add(A);
			auto* C = NewObject<UPointLightComponent>(A);
			A->SetRootComponent(C);
			C->SetMobility(EComponentMobility::Movable);
			C->SetIntensityUnits(ELightUnits::Candelas);
			C->SetIntensity(Intensity);
			C->SetLightColor(Color);
			C->SetAttenuationRadius(3000.f);
			C->SetSourceRadius(120.f);
			C->SetCastShadows(false);
			C->RegisterComponent();
			C->SetWorldLocation(Origin + Pos);
		}
		void SetUp()
		{
			Box(FVector(0, 100, -15), FVector(30, 26, 0.3f), FRobotSurface(FLinearColor(0.2f, 0.21f, 0.22f), 0.f, 0.85f));
			Panel = Box(FVector(0, 215, 300), FVector(10, 0.3f, 6), FRobotSurface(FLinearColor(0.34f, 0.36f, 0.38f), 0.05f, 0.8f));
			Light(FVector(-350, -650, 900), 1600.f, FLinearColor(1.f, 0.93f, 0.85f));
			Light(FVector(500, 450, 650), 950.f, FLinearColor(0.75f, 0.85f, 1.f));
			if (auto* G = World->GetAuthGameMode<ARobotDuelGameMode>())
				if (auto* Camera = G->FreeInspectionCamera())
				{
					const FVector Eye = Origin + FVector(900, -1500, 750), Target = Origin + FVector(0, 140, 230);
					Camera->SetActorLocationAndRotation(Eye, (Target - Eye).Rotation());
					Camera->GetCameraComponent()->SetFieldOfView(48.f);
				}
			NextCase();
		}
		void NextCase()
		{
			UWorld* W = World.Get(); if (!W) return;
			if (++CaseIndex >= Cases.Num())
			{
				W->GetTimerManager().ClearTimer(Timer);
				UE_LOG(LogTemp, Display, TEXT("IMPACT_PREVIEW complete: %d fixed-seed scenarios; particle cap remains 700"), Cases.Num());
				if (bQuit) FPlatformMisc::RequestExit(false);
				return;
			}
			ARobotFxHost::Get(W)->Clear();
			if (auto* Air = URobotAtmosphereSubsystem::Get(W)) Air->Clear();
			if (auto* Scars = ARobotScars::Find(W)) Scars->Clear();
			const bool bPanel = Cases[CaseIndex] == TEXT("wall") || Cases[CaseIndex] == TEXT("metal") || Cases[CaseIndex] == TEXT("kinetic");
			if (Panel.IsValid())
			{
				Panel->SetVisibility(bPanel);
				Panel->SetCollisionEnabled(bPanel ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
				const bool bMetal = Cases[CaseIndex] != TEXT("wall");
				Panel->SetMaterial(0, FRobotArt::Surface(Panel.Get(), FRobotSurface(bMetal ? FLinearColor(0.14f, 0.18f, 0.2f) : FLinearColor(0.34f, 0.36f, 0.38f), bMetal ? 0.8f : 0.f, bMetal ? 0.35f : 0.9f)));
			}
			StageStart = W->GetTimeSeconds(); bEmitted = false; CaptureIndex = 0;
			UE_LOG(LogTemp, Display, TEXT("IMPACT_PREVIEW case=%s"), *Cases[CaseIndex]);
		}
		void Emit()
		{
			UWorld* W = World.Get(); if (!W) return;
			const FString& Name = Cases[CaseIndex];
			const int32 Seed = 27183 + (Name == TEXT("ground") ? 0 : Name == TEXT("wall") ? 1 : Name == TEXT("metal") ? 2 : Name == TEXT("air") ? 3 : 4);
			FMath::RandInit(Seed); FMath::SRandInit(Seed);
			FRobotBlastHit Hit;
			Hit.bHasPoint = true;
			Hit.Point = Origin + FVector(0, 200, 265);
			Hit.Normal = FVector(0, -1, 0);
			Hit.Dir = FVector(0.68f, 1.f, -0.08f).GetSafeNormal();
			Hit.Surface = ERobotBlastSurface::Wall;
			if (Name == TEXT("kinetic"))
			{
				// Same normal and incoming velocity, but an ordinary light round and a
				// heavy penetrating round. Neither should produce a fireball or oil smoke.
				const FVector LightPos = Hit.Point + FVector(-180, 0, 0), HeavyPos = Hit.Point + FVector(180, 0, 0);
				FRobotFx::Sparks(W, LightPos, FLinearColor(1.f, 0.65f, 0.25f), 0.35f, Hit.Normal);
				FRobotFx::ImpactDebris(W, LightPos, Hit.Dir, Hit.Normal, 9.f, false, true, ERobotBlastSurface::Metal);
				FRobotFx::Sparks(W, HeavyPos, FLinearColor(1.f, 0.65f, 0.25f), 0.7f, Hit.Normal);
				FRobotFx::ImpactDebris(W, HeavyPos, Hit.Dir, Hit.Normal, 70.f, true, false, ERobotBlastSurface::Metal);
			}
			else
			{
				float Radius = 1.5f;
				if (Name == TEXT("ground"))
				{
					Hit.Surface = ERobotBlastSurface::Ground; Hit.Normal = FVector::UpVector;
					Hit.Point = Origin + FVector(0, 100, 0); Hit.Dir = FVector(0.8f, 0.35f, -0.65f).GetSafeNormal();
				}
				else if (Name == TEXT("metal")) { Hit.Surface = ERobotBlastSurface::Metal; Radius = 1.25f; }
				else if (Name == TEXT("air")) { Hit.Surface = ERobotBlastSurface::Air; Hit.bHasPoint = false; Hit.Point = Origin + FVector(0, 100, 420); }
				const FVector Centre = Hit.Point + (Hit.Surface == ERobotBlastSurface::Air ? FVector::ZeroVector : Hit.Normal * 8.f);
				FRobotFx::BlastAt(W, Centre, Radius, FLinearColor(1.f, 0.62f, 0.25f), &Hit);
			}
			bEmitted = true; EmittedAt = W->GetTimeSeconds();
		}
		void Tick()
		{
			UWorld* W = World.Get(); if (!W || !Cases.IsValidIndex(CaseIndex)) return;
			if (!bEmitted) { if (W->GetTimeSeconds() - StageStart >= 0.6f) Emit(); return; }
			const float Age = W->GetTimeSeconds() - EmittedAt;
			static constexpr float CaptureAt[] = { 0.085f, 0.36f, 1.25f };
			static const TCHAR* Phase[] = { TEXT("Early"), TEXT("Debris"), TEXT("Smoke") };
			if (bCapture && CaptureIndex < 3 && Age >= CaptureAt[CaptureIndex])
			{
				const FString File = FString::Printf(TEXT("Screenshots/ImpactPreview_%s_%s.png"), *Cases[CaseIndex], Phase[CaptureIndex]);
				FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / File, false, false);
				TArray<UStaticMeshComponent*> Meshes; ARobotFxHost::Get(W)->GetComponents(Meshes);
				int32 Visible = 0; for (auto* C : Meshes) if (C->IsVisible()) ++Visible;
				UE_LOG(LogTemp, Display, TEXT("IMPACT_PREVIEW capture=%s age=%.3f visible_particles=%d optical_clouds=%d"), *File, Age, Visible, URobotAtmosphereSubsystem::Get(W)->AllClouds().Num());
				++CaptureIndex;
			}
			if (Age >= 2.6f) NextCase();
		}
	};
	TSharedPtr<FImpactPreview> ActiveImpactPreview;
	void RunImpactPreview(const TArray<FString>& Args, UWorld* W)
	{
		auto* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
		if (!G) return;
		if (ActiveImpactPreview.IsValid())
		{
			if (UWorld* Old = ActiveImpactPreview->World.Get()) Old->GetTimerManager().ClearTimer(ActiveImpactPreview->Timer);
			for (const auto& A : ActiveImpactPreview->Actors) if (A.IsValid()) A->Destroy();
		}
		G->bLargeMap = false; G->Mode = ERobotMatchMode::Watch; G->EnterMenu(); G->State = ERobotMatchState::Fight;
		G->SetSimulationSpeed(1.f);
		if (auto* Combat = URobotCombatSubsystem::Get(W)) Combat->bFighting = false;
		for (ARobotPawn* R : G->Robots) if (R) { R->bSafe = true; R->SetActorLocation(FVector(0, 5000, R->GetActorLocation().Z)); }
		G->SetWatchCam(ERobotWatchCam::Free);
		auto Preview = MakeShared<FImpactPreview>(); Preview->World = W; Preview->bCapture = Args.Contains(TEXT("capture")); Preview->bQuit = Args.Contains(TEXT("quit"));
		const TArray<FString> Known = { TEXT("ground"), TEXT("wall"), TEXT("metal"), TEXT("air"), TEXT("kinetic") };
		for (const FString& Name : Known) if (Args.Contains(Name)) Preview->Cases.Add(Name);
		if (Preview->Cases.IsEmpty() || Args.Contains(TEXT("all"))) Preview->Cases = Known;
		ActiveImpactPreview = Preview;
		Preview->SetUp();
		W->GetTimerManager().SetTimer(Preview->Timer, [Preview]() { Preview->Tick(); }, 0.02f, true);
		UE_LOG(LogTemp, Display, TEXT("IMPACT_PREVIEW started: ground, wall, metal, air, kinetic. H folds controls; P pauses; 4 selects free camera."));
	}
	FAutoConsoleCommandWithWorldAndArgs ImpactPreviewCommand(TEXT("rd.ImpactPreview"), TEXT("Fixed-seed directional impacts. [ground|wall|metal|air|kinetic|all] [capture] [quit]."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunImpactPreview));
}
#endif
