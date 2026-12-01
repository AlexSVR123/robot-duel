// Controlled development scene for inspecting smoke silhouettes, motion and camera controls.
#include "RobotFx.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotDuelGameMode.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/Material.h"
#include "MaterialShared.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

#if WITH_EDITOR
namespace
{
	struct FSmokePreview : TSharedFromThis<FSmokePreview>
	{
		TWeakObjectPtr<UWorld> World;
		FTimerHandle Timer;
		float Elapsed = 0.f;
		bool bCapture = false, bQuit = false, bCaptured = false;
		void Tick()
		{
			UWorld* W = World.Get(); if (!W) return;
			auto* G = W->GetAuthGameMode<ARobotDuelGameMode>();
			if (!G || G->State != ERobotMatchState::Fight) { W->GetTimerManager().ClearTimer(Timer); return; }
			Elapsed += 0.16f;
			FRobotFx::Smoke(W, FVector(-250, -350, 260), 2.4f, 3.6f, 0.11f, FVector(0.16f, 0, 0.85f));
			FRobotFx::Smoke(W, FVector(250, -350, 160), 3.3f, 3.2f, 0.55f, FVector(0.1f, 0, 0.45f));
			FRobotFx::Aerosol(W, FVector(0, 100, 80), 2.f, 1.1f, 0.f, false);
			if (bCapture && !bCaptured && Elapsed >= 5.f)
			{
				bCaptured = true;
				FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/SmokePreview.png"), false, false);
				UE_LOG(LogTemp, Display, TEXT("SMOKE_PREVIEW captured dark smoke, grey smoke and ground dust"));
				TArray<UStaticMeshComponent*> Meshes; ARobotFxHost::Get(W)->GetComponents(Meshes);
				int32 Visible = 0;
				for (auto* Mesh : Meshes) if (Mesh->IsVisible() && Mesh->GetMaterial(0))
				{
					++Visible;
					if (Visible != 1) continue;
					const auto& Data = Mesh->GetCustomPrimitiveData().Data;
					auto* Material = Mesh->GetMaterial(0)->GetMaterial();
					UE_LOG(LogTemp, Display, TEXT("SMOKE_PREVIEW mesh=%s material=%s data=%d alpha=%.3f variant=%.0f size=%s pos=%s expressions=%d"), *Mesh->GetStaticMesh()->GetName(), *Material->GetName(), Data.Num(), Data.IsValidIndex(3) ? Data[3] : -1.f, Data.IsValidIndex(4) ? Data[4] : -1.f, *Mesh->GetComponentScale().ToString(), *Mesh->GetComponentLocation().ToString(), Material->GetExpressionCollection().Expressions.Num());
					if (auto* Resource = Material->GetMaterialResource(SP_PCD3D_SM5))
						for (const auto& Error : Resource->GetCompileErrors()) UE_LOG(LogTemp, Error, TEXT("SMOKE_PREVIEW shader: %s"), *Error);
				}
				UE_LOG(LogTemp, Display, TEXT("SMOKE_PREVIEW visible particles=%d"), Visible);
			}
			if (bQuit && Elapsed >= 6.5f) { W->GetTimerManager().ClearTimer(Timer); FPlatformMisc::RequestExit(false); }
		}
	};
	void RunSmokePreview(const TArray<FString>& Args, UWorld* W)
	{
		auto* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
		if (!G) return;
		G->bLargeMap = false; G->Mode = ERobotMatchMode::Watch; G->EnterMenu();
		G->State = ERobotMatchState::Fight;
		if (auto* Combat = URobotCombatSubsystem::Get(W)) Combat->bFighting = false;
		for (int32 I = 0; I < G->Robots.Num(); ++I)
			if (ARobotPawn* R = G->Robots[I]) { R->bSafe = true; R->SetActorLocation(FVector(I == 0 ? -400 : 400, 300, R->GetActorLocation().Z)); }
		G->SetWatchCam(ERobotWatchCam::Free);
		if (auto* Camera = G->FreeInspectionCamera())
		{
			const FVector Eye(0, -1550, 650), Target(0, 180, 240);
			Camera->SetActorLocationAndRotation(Eye, (Target - Eye).Rotation());
			Camera->GetCameraComponent()->SetFieldOfView(55.f);
		}
		auto Preview = MakeShared<FSmokePreview>(); Preview->World = W; Preview->bCapture = Args.Contains(TEXT("capture")); Preview->bQuit = Args.Contains(TEXT("quit"));
		W->GetTimerManager().SetTimer(Preview->Timer, [Preview]() { Preview->Tick(); }, 0.16f, true);
		UE_LOG(LogTemp, Display, TEXT("SMOKE_PREVIEW started; H folds controls, P pauses, 4 selects free camera"));
	}
	FAutoConsoleCommandWithWorldAndArgs SmokePreviewCommand(TEXT("rd.SmokePreview"), TEXT("Inspect dark/grey smoke and dust. Optional capture and quit."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunSmokePreview));
}
#endif
