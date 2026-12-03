// Native heat presentation fixture; numerical checks accompany rendered evidence.
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "RobotFx.h"
#include "RobotArt.h"
#include "RobotGunFeel.h"
#include "RobotWeaponHeatLook.h"
#include "RobotProjectile.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "Containers/Ticker.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

#if !UE_BUILD_SHIPPING
namespace
{
struct FWeaponHeatReview : TSharedFromThis<FWeaponHeatReview>
{
	TWeakObjectPtr<UWorld> World; TWeakObjectPtr<ACameraActor> Camera; TWeakObjectPtr<AActor> Board;
	TArray<TWeakObjectPtr<ARobotPawn>> Robots; FString Dir;
	int32 Phase = 0, Passed = 0, Failed = 0; float Age = 0.f;
	double Began = 0.; bool Capture = false, Quit = false, Checked = false, Finished = false;
	float PreviousHaze = 1.f; int32 PreviousGunFeel = 1;
	float Fraction() const { const float Values[] = {0.f, .4f, .75f, 1.f, 0.f}; return Values[FMath::Clamp(Phase, 0, 4)]; }
	void Check(bool Good, const FString& Label) { Good ? ++Passed : ++Failed; UE_LOG(LogTemp, Display, TEXT("WEAPON_HEAT_TEST %s: %s"), Good ? TEXT("PASS") : TEXT("FAIL"), *Label); }
	void SetHeat()
	{
		// The final cooling phase retains existing packets so their natural expiry
		// is tested, rather than hiding a lingering emitter behind a pool clear.
		if (Phase != 4) { ARobotFxHost::Get(World.Get())->Clear(); FRobotGunFeel::Clear(World.Get()); }
		for (const auto& Weak : Robots) if (auto* R = Weak.Get()) for (auto& G : R->Weapons) G.LocalHeat = G.ThermalProfile().Capacity * Fraction();
		Age = 0.f; Checked = false;
	}
	void Backdrop(const FVector& Centre)
	{
		auto* Actor = World->SpawnActor<AActor>(); Board = Actor;
		auto* Root = NewObject<USceneComponent>(Actor); Actor->SetRootComponent(Root); Root->RegisterComponent();
		auto* Dark = FRobotArt::Surface(Actor, FRobotSurface(FLinearColor(.06f, .07f, .08f), 0.f, .9f));
		auto* Light = FRobotArt::Surface(Actor, FRobotSurface(FLinearColor(.7f, .72f, .75f), 0.f, .9f));
		auto Box = [&](const FVector& At, const FVector& Size, UMaterialInterface* Material)
		{
			auto* M = NewObject<UStaticMeshComponent>(Actor); Actor->AddInstanceComponent(M); M->SetupAttachment(Root); M->SetStaticMesh(FRobotShapes::Cube());
			M->SetMaterial(0, Material); M->SetCollisionEnabled(ECollisionEnabled::NoCollision); M->RegisterComponent(); M->SetWorldLocation(At); M->SetWorldScale3D(Size);
		};
		Box(Centre, FVector(.04f, 11.f, 6.f), Dark);
		for (int32 I = -10; I <= 10; ++I) Box(Centre + FVector(3.f, I * 50.f, 0.f), FVector(.02f, .025f, 6.f), Light);
		for (int32 I = -6; I <= 6; ++I) Box(Centre + FVector(4.f, 0.f, I * 50.f), FVector(.02f, 11.f, .025f), Light);
	}
	void Inspect()
	{
		auto* Host = ARobotFxHost::Get(World.Get()); const auto& Particles = Host->ReviewParticles();
		int32 Counts[2] = {}; float Strongest[2] = {}; bool Packets = true, Matched = true;
		for (const auto& P : Particles) if (P.Look == ERobotFxLook::Haze)
		{
			int32 Which = 0; if (FVector::DistSquared(P.Pos, Robots[1]->Weapons[0].Muzzle->GetComponentLocation()) < FVector::DistSquared(P.Pos, Robots[0]->Weapons[0].Muzzle->GetComponentLocation())) Which = 1;
			const auto Expected = FRobotWeaponHeatLook::Sample(Robots[Which]->Weapons[0].Fit.Def, Fraction()); ++Counts[Which]; Strongest[Which] = FMath::Max(Strongest[Which], P.Alpha0);
			Packets &= P.Shape == ERobotFxShape::Sphere && P.Alpha0 <= .12f && P.Size0.X >= .3f && P.Life < .7f;
			Matched &= FMath::Abs(P.Alpha0 - Expected.Strength) < .001f && FMath::Abs(P.Life - Expected.Life) < .001f
				&& P.Size0.X >= Expected.SizeM * .449f && P.Size0.X <= Expected.SizeM * .551f;
		}
		for (int32 I = 0; I < 2; ++I)
		{
			const auto& G = Robots[I]->Weapons[0]; const auto E = FRobotWeaponHeatLook::Sample(G.Fit.Def, Fraction());
			Check(FMath::Abs(G.HeatFraction() - Fraction()) < .0001f, FString::Printf(TEXT("phase%d %s: actual local heat equals requested fraction"), Phase, *G.Fit.Id));
			FFileHelper::SaveStringToFile(FString::Printf(TEXT("%d\t%s\t%.4f\t%.4f\t%.5f\t%.5f\t%.5f\t%.5f\t%.5f\t%d\t%.5f\t%d\n"), Phase, *G.Fit.Id, Fraction(), G.HeatFraction(), E.SourceHeat, E.SizeM, E.Strength, E.Life, E.Glow, Counts[I], Strongest[I], Host->ParticleCount()), *(Dir / TEXT("samples.tsv")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
		}
		Check(Fraction() == 0.f ? Counts[0] == 0 && Counts[1] == 0 : Counts[0] > 0 && Counts[1] > 0 && Strongest[1] > Strongest[0], TEXT("actual host shows no cold haze and a stronger plasma plume at matched hot fractions"));
		Check(Packets && Matched && Host->ParticleCount() <= 64 && Host->ParticleCount() <= Host->MaxParticles, TEXT("actual haze packets match broad/soft family envelopes and remain bounded"));
		const TArray<FRobotParticle> Before = Particles; Host->Tick(0.f); const auto& Paused = Host->ReviewParticles(); bool Frozen = Before.Num() == Paused.Num();
		for (int32 I = 0; Frozen && I < Before.Num(); ++I) Frozen &= Before[I].Age == Paused[I].Age && Before[I].Pos.Equals(Paused[I].Pos, .0001);
		Check(Frozen, TEXT("zero-time host tick neither emits nor advances heat particles"));
	}
	bool Tick(float)
	{
		if (!World.IsValid()) return false;
		if (FPlatformTime::Seconds() - Began > 180.) { Check(false, TEXT("heat review timed out")); return Finish(); }
#if WITH_EDITOR
		if (GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0 && FPlatformTime::Seconds() - Began < 120.) return true;
#endif
		if (auto* PC = World->GetFirstPlayerController()) if (PC->PlayerCameraManager) PC->PlayerCameraManager->UpdateCamera(.001f);
		const float Dt = FMath::Clamp(World->GetDeltaSeconds(), .001f, .05f); ARobotFxHost::Get(World.Get())->Tick(Dt); Age += Dt;
		if (!Checked && Age >= .85f)
		{
			Inspect(); Checked = true;
			if (Capture) FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("%02d-MG-left-plasma-right-heat-%.2f.png"), Phase, Fraction()), false, false);
		}
		if (Age < 1.15f) return true;
		if (++Phase < 5) { SetHeat(); return true; }
		return Finish();
	}
	bool Finish()
	{
		if (!Finished)
		{
			Finished = true;
			for (auto& R : Robots) if (R.IsValid()) R->Destroy(); if (Board.IsValid()) Board->Destroy(); if (Camera.IsValid()) Camera->Destroy();
			if (World.IsValid()) { FRobotGunFeel::Clear(World.Get()); ARobotFxHost::Get(World.Get())->Clear(); ARobotFxHost::Get(World.Get())->SetActorTickEnabled(true); }
			if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("rd.Haze"))) V->Set(PreviousHaze, ECVF_SetByConsole);
			if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("rd.GunFeel"))) V->Set(PreviousGunFeel, ECVF_SetByConsole);
			UE_LOG(LogTemp, Display, TEXT("WEAPON_HEAT_REVIEW_COMPLETE passed=%d failed=%d dir=%s"), Passed, Failed, *Dir);
		}
		if (Quit) FPlatformMisc::RequestExit(false); return false;
	}
	void Start(UWorld* W, const TArray<FString>& Args)
	{
		World = W; Began = FPlatformTime::Seconds(); Capture = Args.Contains(TEXT("capture")); Quit = Args.Contains(TEXT("quit"));
		Dir = FPaths::ProjectSavedDir() / TEXT("WeaponHeatReview"); IFileManager::Get().MakeDirectory(*Dir, true);
		FFileHelper::SaveStringToFile(TEXT("phase\tgun\trequested_fraction\tactual_fraction\tsource_heat\texpected_size_m\texpected_strength\texpected_life\texpected_glow\thaze_count\tactual_max_strength\tfx_live\n"), *(Dir / TEXT("samples.tsv")));
		if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("rd.Haze"))) { PreviousHaze = V->GetFloat(); V->Set(1.f, ECVF_SetByConsole); }
		if (auto* V = IConsoleManager::Get().FindConsoleVariable(TEXT("rd.GunFeel"))) { PreviousGunFeel = V->GetInt(); V->Set(1, ECVF_SetByConsole); }
		auto* G = W->GetAuthGameMode<ARobotDuelGameMode>(); if (!G) { Check(false, TEXT("game mode required")); Finish(); return; }
		G->EnterMenu(); G->SetMapChoice(0); G->SetMode(ERobotMatchMode::Watch); G->StartMatch(); G->FinishPerks(); G->State = ERobotMatchState::Fight; G->SetActorTickEnabled(false);
		for (ARobotPawn* Old : G->Robots) if (Old) { Old->SetActorTickEnabled(false); Old->bSafe = true; Old->SetActorHiddenInGame(true); Old->Place(FVector2D(-20000.f, 20000.f), 0.f); if (auto* C = Old->GetController()) C->SetActorTickEnabled(false); if (auto* M = URobotModuleComponent::Of(Old)) { M->SetComponentTickEnabled(false); for (ARobotDrone* D : M->Drones) if (IsValid(D)) D->Destroy(); M->Drones.Reset(); } }
		URobotCombatSubsystem::Get(W)->bFighting = true;
		FActorSpawnParameters Spawn; Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		for (int32 I = 0; I < 2; ++I)
		{
			FRobotLoadout Lo; Lo.Weapons.Add(TEXT("armR"), I ? TEXT("plasmaL") : TEXT("mg")); auto* R = W->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(), FTransform::Identity, Spawn);
			if (!R) { Check(false, TEXT("heat fixture spawns")); Finish(); return; }
			R->InitRobot(0, Lo, FItemStateFn(), I ? TEXT("Heat plasma") : TEXT("Heat MG")); R->Place(FVector2D(0, I ? -300.f : 300.f), 0.f); R->SetActorTickEnabled(false); R->SuperId.Reset(); Robots.Add(R);
		}
		if (Robots[0]->Weapons.Num() != 1 || Robots[1]->Weapons.Num() != 1) { Check(false, TEXT("both heat fixtures have one gun")); Finish(); return; }
		const FVector Look = (Robots[0]->Weapons[0].Muzzle->GetComponentLocation() + Robots[1]->Weapons[0].Muzzle->GetComponentLocation()) * .5f - FVector(60, 0, 0);
		Backdrop(Look - FVector(350, 0, -80)); auto* Cam = W->SpawnActor<ACameraActor>(); Camera = Cam; const FVector Eye = Look + FVector(900, 0, 200);
		Cam->SetActorLocationAndRotation(Eye, (Look - Eye).Rotation()); Cam->GetCameraComponent()->SetFieldOfView(50.f);
		if (auto* PC = W->GetFirstPlayerController()) { PC->SetActorTickEnabled(false); PC->SetViewTarget(Cam); if (PC->GetHUD()) PC->GetHUD()->bShowHUD = false; }
		Check(FRobotArt::HazeMaterial() != nullptr, TEXT("real refraction material is available; visual review still required"));
		auto* Host = ARobotFxHost::Get(W); Host->SetActorTickEnabled(false); SetHeat();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self = AsShared()](float Dt) { return Self->Tick(Dt); }));
	}
};
void RunWeaponHeatReview(const TArray<FString>& Args, UWorld* W) { if (W) MakeShared<FWeaponHeatReview>()->Start(W, Args); }
FAutoConsoleCommandWithWorldAndArgs WeaponHeatReview(TEXT("rd.WeaponHeatReview"), TEXT("Actual MG/plasma matched heat, cold/cooling/pause/budget checks and grid-backed PNGs. [capture] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunWeaponHeatReview));
}
#endif
