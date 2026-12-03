#include "RobotMetalSparks.h"
#if !UE_BUILD_SHIPPING
#include "RobotArt.h"
#include "RobotCombat.h"
#include "RobotFx.h"
#include "RobotProjectile.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

namespace
{
	struct FMetalScene;
	TSharedPtr<FMetalScene> ActiveMetalScene;
	struct FMetalScene
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<APlayerController> PC;
		TWeakObjectPtr<AActor> PreviousView;
		TWeakObjectPtr<AGameModeBase> Mode;
		TArray<TWeakObjectPtr<AActor>> Actors;
		TWeakObjectPtr<UTextRenderComponent> LeftLabel, RightLabel;
		FTimerHandle Timer;
		bool Capture = false, Video = false, Quit = false, PcTick = true, ModeTick = true, Fighting = false, Hud = true;
		double Start = 0., CaptureAt = 0., VideoAt = 0.;
		uint64 LastFrame = MAX_uint64;
		int32 Emission = 0, VideoFrame = 0;
		FString Dir, PendingCapture, FrameTimes = TEXT("frame,seconds\n");
		const FVector Origin = FVector(0, 0, 25000);
		UTextRenderComponent* Label(const FString& Text, const FVector& Pos)
		{
			AActor* Actor = World->SpawnActor<AActor>(); Actors.Add(Actor);
			auto* TextComp = NewObject<UTextRenderComponent>(Actor); Actor->SetRootComponent(TextComp); Actor->AddInstanceComponent(TextComp);
			TextComp->SetText(FText::FromString(Text)); TextComp->SetWorldSize(31.f); TextComp->SetHorizontalAlignment(EHTA_Center); TextComp->SetTextRenderColor(FColor::White);
			TextComp->RegisterComponent(); TextComp->SetWorldLocationAndRotation(Pos, FRotator(0, 180, 0)); return TextComp;
		}
		void Setup()
		{
			UWorld* W = World.Get(); APlayerController* Player = W ? W->GetFirstPlayerController() : nullptr;
			if (!Player || !Player->IsLocalController()) return;
			PC = Player; PreviousView = Player->GetViewTarget(); PcTick = Player->IsActorTickEnabled(); Player->SetActorTickEnabled(false);
			if (AHUD* H = Player->GetHUD()) { Hud = H->bShowHUD; H->bShowHUD = false; }
			Mode = W->GetAuthGameMode(); if (Mode.IsValid()) { ModeTick = Mode->IsActorTickEnabled(); Mode->SetActorTickEnabled(false); }
			if (auto* C = URobotCombatSubsystem::Get(W)) { Fighting = C->bFighting; C->bFighting = false; }
			auto* Camera = W->SpawnActor<ACameraActor>(); Actors.Add(Camera);
			const FVector Eye = Origin + FVector(-1600, -950, 1150), Target = Origin + FVector(0, 0, 650);
			Camera->SetActorLocationAndRotation(Eye, (Target - Eye).Rotation()); Camera->GetCameraComponent()->SetFieldOfView(58.f); Player->SetViewTarget(Camera);
			AActor* Plate = W->SpawnActor<AActor>(); Actors.Add(Plate);
			auto* Steel = NewObject<UStaticMeshComponent>(Plate); Plate->SetRootComponent(Steel); Plate->AddInstanceComponent(Steel); Steel->SetStaticMesh(FRobotShapes::Cube());
			Steel->SetMaterial(0, FRobotArt::Surface(Plate, FRobotSurface(FLinearColor(.16f, .18f, .2f), .75f, .4f).Detail(TEXT("Grain"), 3.f, .25f)));
			Steel->ComponentTags.Add(TEXT("Metal")); Steel->SetCollisionEnabled(ECollisionEnabled::NoCollision); Steel->RegisterComponent(); Steel->SetWorldLocation(Origin + FVector(0, 0, 650)); Steel->SetWorldScale3D(FVector(.08f, 12.f, 9.f));
			Label(TEXT("STEEL CONTACT / SPEED AND ANGLE"), Origin + FVector(-12, 0, 1190));
			LeftLabel = Label(TEXT("80 m/s / NORMAL"), Origin + FVector(-12, -300, 1000));
			RightLabel = Label(TEXT("600 m/s / NORMAL"), Origin + FVector(-12, 300, 1000));
			ARobotFxHost::Get(W)->Clear(); RobotMetalSparks::ResetReviewBudget(W);
			Dir = FPaths::ProjectSavedDir() / TEXT("MetalSparkReview"); IFileManager::Get().MakeDirectory(*Dir, true);
			Start = W->GetRealTimeSeconds(); VideoAt = .4;
		}
		void Finish(bool AllowQuit = true)
		{
			UWorld* W = World.Get(); if (W) { W->GetTimerManager().ClearTimer(Timer); ARobotFxHost::Get(W)->Clear(); RobotMetalSparks::ResetReviewBudget(W); if (auto* C = URobotCombatSubsystem::Get(W)) C->bFighting = Fighting; }
			if (PC.IsValid()) { if (PreviousView.IsValid()) PC->SetViewTarget(PreviousView.Get()); PC->SetActorTickEnabled(PcTick); if (AHUD* H = PC->GetHUD()) H->bShowHUD = Hud; }
			if (Mode.IsValid()) Mode->SetActorTickEnabled(ModeTick);
			for (const auto& Actor : Actors) if (Actor.IsValid()) Actor->Destroy();
			if (Video) FFileHelper::SaveStringToFile(FrameTimes, *(Dir / TEXT("frame-times.csv")));
			UE_LOG(LogTemp, Display, TEXT("METAL_SPARK_SCENE_COMPLETE frames=%d dir=%s"), VideoFrame, *Dir);
			if (Quit && AllowQuit) FPlatformMisc::RequestExit(false);
		}
		void Step()
		{
			if (!World.IsValid() || !PC.IsValid() || LastFrame == GFrameCounter) return; LastFrame = GFrameCounter;
			const double T = World->GetRealTimeSeconds() - Start;
			if (T >= 7.5) { Finish(); return; }
			static const double When[] = {.8, 1.9, 3.0, 4.1, 5.2, 6.3};
			if (Emission < UE_ARRAY_COUNT(When) && T >= When[Emission])
			{
				const bool Normal = Emission < 2, Ric = Emission >= 2 && Emission < 4;
				if (LeftLabel.IsValid()) LeftLabel->SetText(FText::FromString(Normal ? TEXT("80 m/s / NORMAL") : Ric ? TEXT("300 m/s / GRAZING") : TEXT("SAME HIT / FRESH PATTERN")));
				if (RightLabel.IsValid()) RightLabel->SetText(FText::FromString(Normal ? TEXT("600 m/s / NORMAL") : Ric ? TEXT("300 m/s / RICOCHET") : TEXT("SAME HIT / FRESH PATTERN")));
				ARobotFxHost::Get(World.Get())->Clear(); RobotMetalSparks::ResetReviewBudget(World.Get());
				const FVector Incoming = Normal ? FVector::ForwardVector : FVector(.258819f, .965926f, 0);
				RobotMetalSparks::Spawn(World.Get(), Origin + FVector(-6, -300, 650), Incoming, FVector(-1, 0, 0), 24.f, false, Normal ? 80.f : 300.f);
				RobotMetalSparks::Spawn(World.Get(), Origin + FVector(-6, 300, 650), Incoming, FVector(-1, 0, 0), 24.f, Ric, Normal ? 600.f : 300.f);
				++Emission; PendingCapture = FString::Printf(TEXT("hit-%02d.png"), Emission); CaptureAt = T + .04;
			}
			bool Requested = false;
			if (Capture && !PendingCapture.IsEmpty() && T >= CaptureAt) { FScreenshotRequest::RequestScreenshot(Dir / PendingCapture, false, false); PendingCapture.Reset(); Requested = true; }
			if (Video && !Requested && T >= VideoAt) { FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("frame-%05d.png"), VideoFrame), false, false); FrameTimes += FString::Printf(TEXT("%d,%.4f\n"), VideoFrame++, T); VideoAt += 1. / 30.; }
		}
	};
	void RunScene(const TArray<FString>& Args, UWorld* World) { RobotMetalSparks::Preview(World, Args.Contains(TEXT("capture")), Args.Contains(TEXT("video")), Args.Contains(TEXT("quit"))); }
	FAutoConsoleCommandWithWorldAndArgs MetalSceneCommand(TEXT("rd.MetalSparkPreview"), TEXT("A 7.5-second steel contact comparison using the real particle recipe. [capture] [video] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunScene));
}

void RobotMetalSparks::Preview(UWorld* World, bool bCapture, bool bVideo, bool bQuit)
{
	if (!World || !World->GetFirstPlayerController() || !World->GetFirstPlayerController()->IsLocalController()) return;
	if (ActiveMetalScene.IsValid()) ActiveMetalScene->Finish(false);
	auto Scene = MakeShared<FMetalScene>(); Scene->World = World; Scene->Capture = bCapture; Scene->Video = bVideo; Scene->Quit = bQuit; Scene->Setup(); ActiveMetalScene = Scene;
	World->GetTimerManager().SetTimer(Scene->Timer, [Scene] { Scene->Step(); }, .01f, true);
}
#endif
