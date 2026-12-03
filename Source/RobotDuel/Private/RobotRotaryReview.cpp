// Opt-in rendered acceptance scene. Run on ASUS: rd.RotaryReview capture [video] [quit].
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "RobotModules.h"
#include "RobotFx.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "Containers/Ticker.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

#if !UE_BUILD_SHIPPING
namespace
{
struct FRotaryReview : TSharedFromThis<FRotaryReview>
{
	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<ARobotPawn> Robot;
	TWeakObjectPtr<ACameraActor> Camera;
	FString Dir;
	int32 Gun = 0, Frame = 0, Marker = 0, Passed = 0, Failed = 0;
	float Time = 0.f, SampleAt = 0.f, FrameAt = 0.f;
	double Began = 0.;
	bool Capture = false, Video = false, Quit = false, bSpawned = false, bFinished = false;
	const TCHAR* Id() const { static const TCHAR* Ids[] = {TEXT("basicMg"), TEXT("minigun"), TEXT("vulcan"), TEXT("hellfire"), TEXT("shredder"), TEXT("reaper")}; return Ids[FMath::Clamp(Gun, 0, 5)]; }
	void Check(bool Good, const FString& Label) { Good ? ++Passed : ++Failed; UE_LOG(LogTemp, Display, TEXT("ROTARY_REVIEW %s: %s"), Good ? TEXT("PASS") : TEXT("FAIL"), *Label); }
	void Note(const FString& Line) { FFileHelper::SaveStringToFile(Line + TEXT("\n"), *(Dir / TEXT("samples.tsv")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append); }
	void ClearRobot()
	{
		if (auto* R = Robot.Get()) { for (TActorIterator<ARobotProjectile> It(World.Get()); It; ++It) if (It->ShotOwner.Get() == R) It->Destroy(); R->Destroy(); }
		Robot.Reset();
	}
	void SpawnGun()
	{
		ClearRobot();
		FRobotLoadout Lo; Lo.Chassis = Gun % 2 ? TEXT("anvil") : TEXT("brawler"); Lo.Weapons.Add(Gun % 2 ? TEXT("armR") : TEXT("armL"), Id());
		FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		auto* R = World->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(), FTransform::Identity, P); Robot = R;
		if (!R) return;
		R->InitRobot(0, Lo, FItemStateFn(), TEXT("Rotary inspection")); R->Place(FVector2D(0.f, 0.f), 0.f); R->SetActorTickEnabled(false); R->SuperId.Reset(); R->bSafe = false;
		// The scene demonstrates several seconds of continuous fire before the separate thermal gate segment.
		R->Stats.HeatCap = 100000.f; R->Stats.Cooling = 10000.f;
		if (!R->Weapons.IsEmpty()) { auto& W = R->Weapons[0]; W.Fit.Def.LocalHeatCapacity = 10000.f; W.Fit.Def.LocalCoolingRate = 10.f; W.Fit.Def.Impulse = 0.f; W.Cd = 0.f; }
		Time = SampleAt = FrameAt = 0.f; Marker = 0; bSpawned = true;
		Check(R->Weapons.Num() == 1 && R->Weapons[0].BarrelMuzzles.Num() == RobotRotary::Spec(R->Weapons[0].Fit).Barrels, FString(Id()) + TEXT(": physical barrel fixture built"));
	}
	void View(const FRobotWeapon& W)
	{
		if (!Camera.IsValid() || !W.Muzzle) return;
		const FVector Forward = W.Muzzle->GetForwardVector(), Right = W.Muzzle->GetRightVector(), Up = W.Muzzle->GetUpVector();
		const FVector Look = W.Muzzle->GetComponentLocation() - Forward * 65.f;
		const FVector Eye = Look + Forward * 275.f + Right * (Gun % 2 ? 350.f : -350.f) + Up * 130.f;
		Camera->SetActorLocationAndRotation(Eye, (Look - Eye).Rotation());
	}
	const TCHAR* Stage() const
	{
		return Time < .5f ? TEXT("idle") : Time < 1.2f ? TEXT("spin-up") : Time < 3.2f ? TEXT("sustained-fire")
			: Time < 4.8f ? TEXT("release-coast-smoke") : Time < 5.5f ? TEXT("retrigger") : Time < 6.3f ? TEXT("local-overheat")
			: Time < 7.1f ? TEXT("cooling-restart") : TEXT("destroyed-gun");
	}
	bool Tick(float)
	{
		if (!World.IsValid()) return false;
		if (FPlatformTime::Seconds() - Began > 240.) { Check(false, TEXT("review timed out")); return Finish(); }
		if (!bSpawned) SpawnGun();
		auto* R = Robot.Get(); if (!R || R->Weapons.IsEmpty()) { Check(false, TEXT("fixture missing")); return Finish(); }
		auto& W = R->Weapons[0]; View(W);
#if WITH_EDITOR
		if (GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0 && FPlatformTime::Seconds() - Began < 180.) return true;
#endif
		const float Dt = FMath::Clamp(World->GetDeltaSeconds(), .001f, .05f);
		R->Input = FRobotInput(); const bool Drive = (Time >= .5f && Time < 3.2f) || (Time >= 4.8f && Time < 7.1f);
		R->Input.bFireL = Drive && W.Group == 'L'; R->Input.bFireR = Drive && W.Group == 'R';
		if (Time >= 5.5f && Time < 6.3f) W.LocalHeat = W.ThermalProfile().Capacity;
		else if (Time >= 6.3f && Time < 7.1f) W.LocalHeat = 0.f;
		if (Time >= 7.1f) if (auto* Part = R->Parts.Find(W.PartKey)) Part->bDestroyed = true;
		R->Tick(Dt); View(W);
		if (Time >= SampleAt)
		{
			SampleAt = Time + .05f;
			const FVector Origin = W.ShotOrigin(); const auto* Tip = W.ShotMuzzle(); const FVector Axis = W.Muzzle->GetForwardVector();
			Note(FString::Printf(TEXT("%s\t%.4f\t%s\t%d\t%.5f\t%.3f\t%u\t%d\t%.3f\t%.3f\t%.3f\t%.6f\t%d"),
				Id(), Time, Stage(), Drive, W.Rotary.Speed01, W.Rotary.PhaseDegrees, W.ShotSequence, R->Tally.Shots,
				Origin.X, Origin.Y, Origin.Z, Tip ? FVector::DotProduct(Axis, Tip->GetForwardVector()) : 0., ARobotFxHost::Get(World.Get())->ParticleCount()));
		}
		const float Marks[] = {.3f, .6f, .8f, 1.5f, 3.f, 3.35f, 3.8f, 4.7f, 4.95f, 5.7f, 6.7f, 7.4f};
		if (Capture && Marker < UE_ARRAY_COUNT(Marks) && Time >= Marks[Marker])
		{
			FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("%s-%02d-%s.png"), Id(), Marker, Stage()), false, false); ++Marker;
		}
		else if (Video && Time >= FrameAt)
		{
			FrameAt = Time + .1f; FScreenshotRequest::RequestScreenshot(Dir / TEXT("frames") / FString::Printf(TEXT("f%05d.png"), Frame++), false, false);
		}
		Time += Dt;
		if (Time < 8.f) return true;
		Check(R->Tally.Shots > 8 && W.Rotary.Speed01 == 0.f && !W.Rotary.bDrive, FString(Id()) + TEXT(": fired, coasted, resumed and stopped after destruction"));
		Check(ARobotFxHost::Get(World.Get())->ParticleCount() <= ARobotFxHost::Get(World.Get())->MaxParticles, FString(Id()) + TEXT(": muzzle effects remain within the global particle budget"));
		ClearRobot(); bSpawned = false; if (++Gun < 6) return true; return Finish();
	}
	bool Finish()
	{
		if (!bFinished) { bFinished = true; ClearRobot(); UE_LOG(LogTemp, Display, TEXT("ROTARY_REVIEW_COMPLETE passed=%d failed=%d frames=%d dir=%s"), Passed, Failed, Frame, *Dir); }
		if (Quit) FPlatformMisc::RequestExit(false); return false;
	}
	void Start(UWorld* W, const TArray<FString>& Args)
	{
		World = W; Began = FPlatformTime::Seconds(); Capture = Args.Contains(TEXT("capture")); Video = Args.Contains(TEXT("video")); Quit = Args.Contains(TEXT("quit"));
		Dir = FPaths::ProjectSavedDir() / TEXT("RotaryReview"); IFileManager::Get().MakeDirectory(*(Dir / TEXT("frames")), true);
		FFileHelper::SaveStringToFile(TEXT("gun\ttime\tstage\ttrigger\tspeed01\tphase_deg\tshot_sequence\tshots\tnext_tip_x\tnext_tip_y\tnext_tip_z\taxis_dot\tfx_live\n"), *(Dir / TEXT("samples.tsv")));
		auto* G = W->GetAuthGameMode<ARobotDuelGameMode>(); if (!G) { Check(false, TEXT("game mode required")); Finish(); return; }
		G->EnterMenu(); G->SetMode(ERobotMatchMode::Watch); G->SetMapChoice(0); G->StartMatch(); G->FinishPerks(); G->State = ERobotMatchState::Fight; G->Countdown = 0.f; G->SetActorTickEnabled(false);
		for (ARobotPawn* Other : G->Robots) if (Other) { Other->SetActorTickEnabled(false); Other->SetActorHiddenInGame(true); Other->Place(FVector2D(-20000.f, 20000.f), 0.f); if (auto* C = Other->GetController()) C->SetActorTickEnabled(false); if (auto* M = URobotModuleComponent::Of(Other)) M->SetComponentTickEnabled(false); }
		URobotCombatSubsystem::Get(W)->bFighting = true; ARobotFxHost::Get(W)->Clear();
		auto* Cam = W->SpawnActor<ACameraActor>(); Camera = Cam; Cam->GetCameraComponent()->SetFieldOfView(47.f);
		if (auto* PC = W->GetFirstPlayerController()) { PC->SetActorTickEnabled(false); PC->SetViewTarget(Cam); if (PC->GetHUD()) PC->GetHUD()->bShowHUD = false; }
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateSP(AsShared(), &FRotaryReview::Tick));
	}
};
TSharedPtr<FRotaryReview> ActiveRotaryReview;
void RunRotaryReview(const TArray<FString>& Args, UWorld* W) { if (W) { ActiveRotaryReview = MakeShared<FRotaryReview>(); ActiveRotaryReview->Start(W, Args); } }
FAutoConsoleCommandWithWorldAndArgs RotaryReview(TEXT("rd.RotaryReview"), TEXT("Six actual rotary guns: idle, spin-up, sustained fire, coast/smoke, retrigger, thermal gating and destruction. Writes Saved/RotaryReview samples.tsv and optional screenshots/video frames. [capture] [video] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunRotaryReview));
}
#endif
