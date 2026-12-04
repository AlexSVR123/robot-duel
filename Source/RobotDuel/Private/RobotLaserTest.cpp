#include "RobotAtmosphere.h"
#include "RobotCombat.h"
#include "RobotPawn.h"
#include "RobotModules.h"
#include "RobotDuelGameMode.h"
#include "RobotPlayerController.h"
#include "Camera/CameraActor.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Controller.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FLaserCheck : TSharedFromThis<FLaserCheck>
	{
		TWeakObjectPtr<ARobotDuelGameMode> Game;
		int32 Passed = 0, Failed = 0, Phase = 0, PreviousShots = 0, GunShots = 0;
		float LastShotTime = -100.f, MinimumGap = 100.f, FrozenHeat = 0.f, FrozenRecovery = 0.f, FrozenCloudHeat = 0.f, FrozenCloudLife = 0.f;
		uint32 PauseCloud = 0;
		bool SawLock = false, bQuit = false, bCapture = false, CapturedPulse = false;
		double Start = 0.f;
		void Check(bool Ok, const TCHAR* What)
		{
			if (Ok) ++Passed; else ++Failed;
			UE_LOG(LogTemp, Display, TEXT("LASER_TEST %s: %s"), Ok ? TEXT("PASS") : TEXT("FAIL"), What);
		}
		void StaticChecks()
		{
			auto* Air = URobotAtmosphereSubsystem::Get(Game.Get()); Air->bVisuals = false; Air->Clear();
			const FVector A(0, 0, 500), B(6000, 0, 500);
			const auto Near = Air->Transport(A, A + FVector(1000, 0, 0), 13.f, 60.f, false);
			const auto Far = Air->Transport(A, B, 13.f, 60.f, false);
			Check(Near.Irradiance > Far.Irradiance && Far.Irradiance > 0.f, TEXT("finite beam spreading reduces distant target irradiance"));
			Check(FMath::IsNearlyEqual(Far.Transmission, FMath::Exp(-Air->ClearAirExtinction * 60.f), 0.00001f), TEXT("clear-air transmission follows exponential optical depth"));
			Air->AddCloud(ERobotAerosol::Dust, FVector(3000, 2000, 500), 2.f, 1.f, 8.f);
			const auto Miss = Air->Transport(A, B, 13.f, 60.f, false);
			Check(FMath::IsNearlyEqual(Miss.Transmission, Far.Transmission), TEXT("off-axis dust does not attenuate the beam"));
			Air->Clear();
			const uint32 Id = Air->AddCloud(ERobotAerosol::Dust, FVector(3000, 0, 500), 2.f, 1.f, 8.f);
			const auto Dust = Air->Transport(A, B, 13.f, 60.f, false);
			Check(Dust.Transmission < Far.Transmission, TEXT("dust on the path reduces delivered beam power"));
			Air->Transport(A, B, 20.f, 60.f);
			Check(Air->Cloud(Id) && Air->Cloud(Id)->Heat > 0.f, TEXT("absorbed beam energy heats the intersected dust"));
			const auto Heated = Air->Transport(A, B, 13.f, 60.f, false);
			Check(Heated.Irradiance < Dust.Irradiance && FMath::IsNearlyEqual(Heated.Transmission, Dust.Transmission), TEXT("heated-cloud blooming spreads the beam without inventing additional absorption"));
			const float Hot = Air->Cloud(Id)->Heat, Dense = Air->Cloud(Id)->Density;
			Air->Tick(1.f);
			Check(Air->Cloud(Id)->Heat < Hot && Air->Cloud(Id)->Density < Dense, TEXT("heated aerosols cool and dilute over simulation time"));
			Air->Clear(); Air->AddCloud(ERobotAerosol::Dust, FVector(3000, 0, 500), 2.f, 2.f, 8.f);
			Check(Air->Transport(A, B, 13.f, 60.f, false).Transmission < Dust.Transmission, TEXT("denser dust produces stronger attenuation"));
			Air->Clear(); Air->AddCloud(ERobotAerosol::Dust, FVector(3000, 0, 500), 4.f, 1.f, 8.f);
			Check(Air->Transport(A, B, 13.f, 60.f, false).Transmission < Dust.Transmission, TEXT("a longer path through dust produces stronger attenuation"));
			Air->AddCloud(ERobotAerosol::Smoke, FVector(3200, 0, 500), 3.f, 1.f, 8.f, FVector::ZeroVector, false);
			const auto Overlap = Air->Transport(A, B, 20.f, 60.f);
			Check(FMath::IsNearlyEqual(Overlap.Transmission + Overlap.Absorbed + Overlap.Scattered, 1.f, 0.00001f), TEXT("overlapping dust and smoke conserve transmitted, absorbed and scattered energy"));
			for (int32 I = 0; I < 100; ++I) Air->AddCloud(ERobotAerosol::Dust, FVector(I * 1000.f, 5000, 0), 1.f, 1.f, 3.f, FVector::ZeroVector, false);
			Check(Air->AllClouds().Num() <= Air->MaxClouds, TEXT("aerosols respect the world cloud budget"));
			Air->Clear();
			FRobotWeapon Energy; Energy.Fit.Def = URobotDuelDataSubsystem::D(Game.Get()).Weapons.FindChecked(TEXT("laser"));
			FRobotWeapon Kinetic = Energy; Kinetic.Fit.Def.Kind = TEXT("bullet");
			Check(Kinetic.ThermalProfile().Cooling > Energy.ThermalProfile().Cooling && Kinetic.ThermalProfile().Recovery < Energy.ThermalProfile().Recovery, TEXT("kinetic barrels cool faster and recover sooner than energy optics at equal heat input"));
			Energy.AddShotHeat();
			Check(Energy.LocalHeat > 0.f && Energy.RecoveryLeft > 0.f && Kinetic.LocalHeat == 0.f, TEXT("each gun records its own pulse heat and recovery"));
			for (int32 I = 0; I < 100; ++I) Energy.AddShotHeat();
			Check(Energy.bThermalLocked && Energy.HeatFraction() == 1.f, TEXT("sustained pulse heat locks an overheated gun"));
			Energy.CoolWeapon(0.1f);
			Check(Energy.bThermalLocked, TEXT("cooling still blocks a pulse that would exceed the heat budget"));
			Energy.CoolWeapon(Energy.HeatWaitSeconds()+.001f);
			Check(!Energy.bThermalLocked && Energy.HasShotHeatRoom() && Energy.LocalHeat>0.f, TEXT("a warm energy gun unlocks as soon as the next pulse fits"));
			Energy.CoolWeapon(100.f);
			Check(!Energy.bThermalLocked && Energy.LocalHeat == 0.f && Energy.RecoveryLeft == 0.f, TEXT("a cooled gun becomes ready again"));
		}
		float DamageAt(ARobotPawn* Target, ARobotPawn* Shooter, const FRobotShot& Shot, bool Dust)
		{
			auto* Air = URobotAtmosphereSubsystem::Get(Target); Air->Clear();
			for (auto& P : Target->Parts) P.Value.Hp = P.Value.MaxHp = 10000.f;
			for (auto& T : Target->Tiles) T.Hp = T.MaxHp = 10000.f;
			Target->PilotHp = Target->PilotMax = 10000.f;
			const FVector End = Target->TorsoPos(), Origin = End - FVector(2000, 0, 0);
			if (Dust) Air->AddCloud(ERobotAerosol::Dust, (Origin + End) * 0.5f, 3.f, 2.f, 8.f);
			auto Total = [Target]() { float H = Target->PilotHp; for (const auto& P : Target->Parts) H += P.Value.Hp; for (const auto& T : Target->Tiles) H += T.Hp; return H; };
			const float Before = Total();
			URobotCombatSubsystem::Get(Target)->Hitscan(Shooter, Shot, Origin, FVector::ForwardVector);
			return Before - Total();
		}
		bool Tick()
		{
			if (!Game.IsValid()) return false;
			auto* G = Game.Get(); auto* R = G->Robots[0].Get();
			auto* Air = URobotAtmosphereSubsystem::Get(G);
			FRobotWeapon& Gun = R->Weapons[0];
			const double Now = FPlatformTime::Seconds();
			if (Phase == 0)
			{
				SawLock |= Gun.bThermalLocked;
				// Owner tallies now also include armed drones. Measure this particular gun.
				if (Gun.LastShot >= 0.f && Gun.LastShot != LastShotTime)
				{
					if (LastShotTime > -1.f) MinimumGap = FMath::Min(MinimumGap, Gun.LastShot - LastShotTime);
					++GunShots; LastShotTime = Gun.LastShot;
					if (bCapture && !CapturedPulse && GunShots > 1)
					{ CapturedPulse = true; FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/LaserDust.png"), false, false); }
				}
				if (Now - Start < 2.2) return true;
				UE_LOG(LogTemp, Display, TEXT("LASER_TEST cadence shots=%d minimum_gap=%.4f"), GunShots, MinimumGap);
				Check(GunShots >= 2 && MinimumGap >= 0.27f, TEXT("actual firing obeys per-pulse recovery even when a faster fire rate is requested"));
				Check(SawLock && !R->bOverheated, TEXT("actual sustained fire reaches its individual heat budget without overheating the core"));
				R->Input.bFireL = false;
				PauseCloud = Air->AddCloud(ERobotAerosol::Dust, FVector(0, 0, 450), 2.f, 1.f, 10.f, FVector::ZeroVector, false);
				Air->Transport(FVector(-400, 0, 450), FVector(400, 0, 450), 20.f, 60.f);
				FrozenCloudHeat = Air->Cloud(PauseCloud)->Heat; FrozenCloudLife = Air->Cloud(PauseCloud)->Remaining;
				FrozenHeat = Gun.LocalHeat; FrozenRecovery = Gun.RecoveryLeft;
				G->SetSimulationSpeed(0.f); Start = Now; Phase = 1; return true;
			}
			if (Phase == 1)
			{
				if (Now - Start < 1.2) return true;
				Check(Gun.LocalHeat == FrozenHeat && Gun.RecoveryLeft == FrozenRecovery && Air->Cloud(PauseCloud) && Air->Cloud(PauseCloud)->Heat == FrozenCloudHeat && Air->Cloud(PauseCloud)->Remaining == FrozenCloudLife, TEXT("pause freezes gun cooling and heated-aerosol lifetime and temperature"));
				if (bCapture) FScreenshotRequest::RequestScreenshot(FPaths::ProjectSavedDir() / TEXT("Screenshots/LaserHeatPaused.png"), false, false);
				Start = Now; Phase = 4; return true;
			}
			if (Phase == 4)
			{
				if (Now - Start < 0.4) return true;
				G->SetSimulationSpeed(1.f); Start = Now; Phase = 2; return true;
			}
			if (Phase == 2)
			{
				// With the overheat latch (rules.overheatResume) a gun locked at its limit cools to the resume heat first.
				if (Now - Start < 5.f || ((Gun.bThermalLocked || !Gun.HasShotHeatRoom()) && Now - Start < 12.f)) return true;
				Check(!Gun.bThermalLocked && Gun.HasShotHeatRoom(), TEXT("the live gun cools enough for its next pulse"));
				LastShotTime = Gun.LastShot; R->Input.bFireL = true; Start = Now; Phase = 3; return true;
			}
			if (Now - Start < 0.4) return true;
			Check(Gun.LastShot > LastShotTime, TEXT("the cooled live gun can fire again"));
			UE_LOG(LogTemp, Display, TEXT("LASER_TEST_COMPLETE passed=%d failed=%d"), Passed, Failed);
			if (bQuit) FPlatformMisc::RequestExit(false);
			return false;
		}
	};
	void RunLaserTest(const TArray<FString>& Args, UWorld* W)
	{
		auto* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
		if (!G) return;
		auto Test = MakeShared<FLaserCheck>(); Test->Game = G; Test->bQuit = Args.Contains(TEXT("quit")); Test->bCapture = Args.Contains(TEXT("capture"));
		G->bLargeMap = false; G->Mode = ERobotMatchMode::Watch; G->bUseCustomLoadouts = true;
		G->PlayerLoadout = URobotDuelDataSubsystem::D(G).Presets[1].Loadout;
		G->PlayerLoadout.Weapons.Add(TEXT("armL"), TEXT("laser")); G->PlayerLoadout.Weapons.Add(TEXT("armR"), TEXT("autocannon"));
		G->EnemyLoadout = G->PlayerLoadout; G->StartMatch(); G->State = ERobotMatchState::Fight;
		URobotCombatSubsystem::Get(G)->bFighting = true;
		for (TActorIterator<AActor> It(W); It; ++It) if (!Cast<ARobotPawn>(*It)) It->SetActorEnableCollision(false);
		// This fixture injects pilot input and deliberately makes its damage target safe.
		// Disabling AI ticks alone leaves per-shot AI targeting policy attached to the pawn.
		for (ARobotPawn* Robot : G->Robots)
		{
			if (AController* Pilot = Robot->GetController()) { Pilot->SetActorTickEnabled(false); Pilot->UnPossess(); }
			Robot->Input = FRobotInput();
		}
		// This benchmark isolates armor/optics and the barrel. Random battle-start perks
		// must not let a repair/attack drone or an energy shield change its measurements.
		for (ARobotPawn* Robot : G->Robots)
			if (auto* Modules = URobotModuleComponent::Of(Robot))
			{
				Modules->SetComponentTickEnabled(false);
				if (Modules->ShieldUp()) Modules->CollapseShield();
				for (ARobotDrone* Drone : Modules->Drones) if (IsValid(Drone)) Drone->SetActorTickEnabled(false);
			}
		auto* Shooter = G->Robots[0].Get(); auto* Target = G->Robots[1].Get();
		Shooter->Place(FVector2D(-1000, 0), 0.f); Target->Place(FVector2D(1000, 0), PI);
		Test->StaticChecks();
		FRobotShot Laser; Laser.Def = URobotDuelDataSubsystem::D(G).Weapons.FindChecked(TEXT("laser")); Laser.Damage = Laser.Def.Damage; Laser.Pen = Laser.Def.Pen;
		const float ClearDamage = Test->DamageAt(Target, Shooter, Laser, false), ObscuredDamage = Test->DamageAt(Target, Shooter, Laser, true);
		Test->Check(ClearDamage > 0.f && ObscuredDamage < ClearDamage, TEXT("the real hitscan damage path delivers less damage through dust"));
		FRobotShot Rail; Rail.Def = Laser.Def; Rail.Def.Kind = TEXT("rail"); Rail.Def.Ric = 0.f; Rail.Damage = 8.f; Rail.Pen = 0.f;
		const float ClearKinetic = Test->DamageAt(Target, Shooter, Rail, false), DustyKinetic = Test->DamageAt(Target, Shooter, Rail, true);
		Test->Check(ClearKinetic > 0.f && FMath::IsNearlyEqual(ClearKinetic, DustyKinetic, 0.03f), TEXT("kinetic hitscan damage is unaffected by optical obscuration"));
		auto* Air = URobotAtmosphereSubsystem::Get(G); Air->Clear(); Air->bVisuals = true;
		Air->AddCloud(ERobotAerosol::Dust, (Shooter->TorsoPos() + Target->TorsoPos()) * 0.5f, 3.f, 1.f, 20.f);
		Target->bSafe = true;
		FRobotWeapon& Gun = Shooter->Weapons[0]; Gun.Fit.Def.LocalHeatCapacity = 20.f; Gun.Fit.Def.LocalCoolingRate = 3.f; Gun.Fit.Def.ShotRecovery = 0.3f; Gun.Fit.Def.FireRate = 50.f;
		Shooter->Input.bHasAim = true; Shooter->Input.Aim = Target->TorsoPos(); Shooter->Input.bFireL = true;
		G->SetWatchCam(ERobotWatchCam::Free);
		const FVector View(0, -2400, 1100), Center(0, 0, 380);
		G->FreeInspectionCamera()->SetActorLocationAndRotation(View, (Center - View).Rotation());
		Test->Start = FPlatformTime::Seconds();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float) { return Test->Tick(); }));
	}
	FAutoConsoleCommandWithWorldAndArgs TestCmd(TEXT("rd.LaserTest"), TEXT("Optical transport and per-weapon heat integration checks; optional capture and quit."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunLaserTest));
}
#endif
