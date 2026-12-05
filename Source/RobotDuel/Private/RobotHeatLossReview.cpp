// rd.HeatLossReview: the rendered evidence for issue #80, heat and weapon loss you can read at fighting distance.
//   heat    an autocannon (left of the frame) and a pulse laser (right) on two Brawlers, seen from 20, 40 and 60 m with
//           the player's own 70 degree view: cold, hot (92%), locked (the vent) and ready again. The heat is held, not
//           fired, so each frame shows exactly that state; the steam, sound and glow are the game's own
//           (ARobotPawn::TickHeatCues, FRobotGunFeel).
//   loss    Skirmisher (Scout), Line holder (Brawler) and Siege tank (Juggernaut) from the front, the side of the right
//           arm and the rear, before and two seconds after the right arm is destroyed, and the attacker's notice on the
//           HUD; the notice and the sparking mount are checked as well as shown.
//   disarm  real AI pilots in the arena: one loses its main gun (the autocannon on its right arm) 4 s into a fight and
//           is followed for 10 s, first with rd.AI.DisarmPlan 1, then 0 (as before). The cases: a long gun left
//           (cover), a short gun left (close), an ally near (guard), nothing left (cover; before: rush). Every gun
//           does a tenth of its damage, so nobody is knocked out before the 10 s are up; moving and choosing are real.
//   perf    a 3v3 watch match for 60 s seen from one fixed camera over the whole arena, rd.HeatCues 1 and 0 in turn
//           every 6 s: frame, game, render and GPU ms, and
//           the CPU time spent in the cue code itself. Every part and pilot has fifty times its hit points, so all
//           six robots fight (and heat up and vent) for the whole minute.
// Writes Saved/HeatLossReview: checks.txt, heat.tsv, loss.tsv, disarm.tsv, perf.tsv, and with [capture] the PNGs.
// rd.HeatLossReview [heat] [loss] [disarm] [perf] [capture] [quit]   (no part named: all four)
#if !UE_BUILD_SHIPPING
#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotPawn.h"
#include "RobotAIController.h"
#include "RobotArena.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "RobotFx.h"
#include "RobotArt.h"
#include "RobotProjectile.h"
#include "RobotWar.h"
#include "RobotHeatCue.h"
#include "RobotDisarmPlan.h"
#include "RobotLossFeedback.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#include "RenderTimer.h"
#include "RHIStats.h"
#include "DynamicRHI.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

namespace
{
/** The open ground the heat and loss pictures are taken on: far outside the arena, on a slab of its own. */
const FVector StageO(50000.f, 50000.f, 0.f);
const FVector2D Stage2D(StageO.X, StageO.Y);
const TCHAR* const HeatStates[] = { TEXT("cold"), TEXT("hot"), TEXT("locked"), TEXT("ready") };
const TCHAR* const Views[] = { TEXT("front"), TEXT("side"), TEXT("rear") };

int32 SetInt(const TCHAR* Name, int32 V)
{
	IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Name);
	if (!C) return V;
	const int32 Was = C->GetInt();
	C->Set(V, ECVF_SetByConsole);
	return Was;
}

float Percentile(TArray<float> V, float Q)
{
	if (V.Num() == 0) return 0.f;
	V.Sort();
	return V[FMath::Clamp(FMath::RoundToInt(Q * float(V.Num() - 1)), 0, V.Num() - 1)];
}

struct FHeatLossReview : TSharedFromThis<FHeatLossReview>
{
	struct FStep
	{
		float Seconds = 0.f;
		TFunction<void()> Enter;
		TFunction<void(float)> Each;
		bool bWaitShaders = false;
	};
	struct FDisarmRun
	{
		FString Case;
		int32 Plan = 1, Samples = 0, AllyN = 0;
		TMap<FString, int32> Tactics;
		float LossDist = 0.f, MinEnemy = 1.e9f, AllySum = 0.f;
		bool bOut = false;
	};
	struct FPerf
	{
		TArray<float> Frame, Game, Render, Gpu, Cue;
		int32 PeakFx = 0, AliveSum = 0;
		uint32 Vents = 0;
	};

	TWeakObjectPtr<UWorld> World;
	TArray<FStep> Steps;
	int32 At = -1;
	float Age = 0.f;
	double Began = 0.;
	bool bCapture = false, bQuit = false, bFinished = false, bCaptured = false;
	int32 Passed = 0, Failed = 0, Shots = 0;
	int32 PrevHeatCues = 1, PrevDisarm = 1;
	FString Dir;
	TArray<FString> Lines;

	TWeakObjectPtr<ACameraActor> Camera;
	TArray<TWeakObjectPtr<AActor>> Props;
	TArray<TWeakObjectPtr<ARobotPawn>> Mine;
	TArray<TWeakObjectPtr<ARobotAIController>> Pilots;
	TWeakObjectPtr<ARobotPawn> Attacker;

	// heat
	TWeakObjectPtr<ARobotPawn> Ballistic, Energy;
	TWeakObjectPtr<AActor> Wall;
	float HeatFrac = 0.f, CaptureAt = 0.f;
	bool bHeatLocked = false;
	uint32 VentBase = 0, ReadyBase = 0;
	// loss
	TWeakObjectPtr<ARobotPawn> Shown;
	float SideSign = 1.f;
	int32 StumpMax = 0;
	bool bNoticeShot = false;
	// disarm
	TWeakObjectPtr<ARobotPawn> Subject, Foe, Ally;
	FDisarmRun Run;
	float SampleT = 0.f;
	// perf
	FPerf Perf[2];
	int32 PerfCues = 1;
	uint32 PerfVentBase = 0;
	bool bPerfOver = false, bPerfStarted = false;
	/** The 3v3's robots made to last (KeepPerfMatchGoing), and the cue clock at the last frame sampled. */
	TSet<TWeakObjectPtr<ARobotPawn>> PerfTough;
	double PerfCueBase = -1.;
	/** The stretch being measured (one 6 s switch), for perf_segments.tsv: how far stretches with the same setting
	 *  differ from each other, which is the noise any cues-on/off difference has to stand out from. */
	FPerf PerfSeg;
	int32 PerfSegIndex = 0;
	TArray<float> SegMedian[2];

	UWorld* W() const { return World.Get(); }
	ARobotDuelGameMode* G() const { return W() ? W()->GetAuthGameMode<ARobotDuelGameMode>() : nullptr; }
	APlayerController* PC() const { return W() ? W()->GetFirstPlayerController() : nullptr; }
	ARobotFxHost* Host() const { return ARobotFxHost::Get(W()); }
	URobotCombatSubsystem* Combat() const { return URobotCombatSubsystem::Get(W()); }

	void Say(const FString& Line) { Lines.Add(Line); UE_LOG(LogTemp, Display, TEXT("HEAT_LOSS_REVIEW %s"), *Line); }
	void Check(bool bGood, const FString& Label) { bGood ? ++Passed : ++Failed; Say(FString::Printf(TEXT("%s: %s"), bGood ? TEXT("PASS") : TEXT("FAIL"), *Label)); }
	void Row(const TCHAR* File, const FString& Line)
	{
		FFileHelper::SaveStringToFile(Line + TEXT("\n"), *(Dir / File), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
	}
	FString Shot(const FString& Name, bool bUi = false)
	{
		if (!bCapture) return TEXT("-");
		const FString File = Name + TEXT(".png");
		FScreenshotRequest::RequestScreenshot(Dir / File, bUi, false);
		++Shots;
		return File;
	}
	void Add(float Seconds, TFunction<void()> Enter, TFunction<void(float)> Each, bool bWaitShaders = false)
	{
		FStep S;
		S.Seconds = Seconds; S.Enter = MoveTemp(Enter); S.Each = MoveTemp(Each); S.bWaitShaders = bWaitShaders;
		Steps.Add(MoveTemp(S));
	}

	// ------------------------------------------------------------------ stage helpers

	void Look(const FVector& Eye, const FVector& Target, float Fov = 70.f)
	{
		if (!Camera.IsValid())
		{
			ACameraActor* C = W()->SpawnActor<ACameraActor>();
			if (!C) return;
			C->GetCameraComponent()->bConstrainAspectRatio = false;
			C->GetCameraComponent()->PostProcessSettings.bOverride_MotionBlurAmount = true;
			C->GetCameraComponent()->PostProcessSettings.MotionBlurAmount = 0.f;
			Camera = C;
		}
		Camera->SetActorLocationAndRotation(Eye, (Target - Eye).Rotation());
		Camera->GetCameraComponent()->SetFieldOfView(Fov);
		if (APlayerController* P = PC())
		{
			P->SetViewTarget(Camera.Get());
			if (P->PlayerCameraManager) P->PlayerCameraManager->UpdateCamera(0.001f);
		}
	}
	void Hud(bool bOn)
	{
		if (APlayerController* P = PC()) if (AHUD* H = P->GetHUD()) H->bShowHUD = bOn;
	}
	AActor* Box(const FVector& Pos, const FVector& SizeM, const FRotator& Rot, const FLinearColor& Color)
	{
		AActor* A = W()->SpawnActor<AActor>();
		if (!A) return nullptr;
		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(A);
		A->SetRootComponent(M);
		A->AddInstanceComponent(M);
		M->SetStaticMesh(FRobotShapes::Cube());
		M->SetMaterial(0, FRobotArt::Surface(A, FRobotSurface(Color, 0.f, .92f)));
		M->SetCollisionProfileName(TEXT("BlockAll"));
		M->RegisterComponent();
		M->SetWorldLocationAndRotation(Pos, Rot);
		M->SetWorldScale3D(SizeM);
		Props.Add(A);
		return A;
	}
	/** The game's own robots for this match: hidden, parked far away and still. */
	static void Park(ARobotPawn* R)
	{
		if (!R) return;
		R->SetActorTickEnabled(false);
		R->Input = FRobotInput();
		R->Vel = FVector::ZeroVector;
		R->bSafe = true;
		R->SetActorHiddenInGame(true);
		R->Place(FVector2D(-20000.f, 20000.f), 0.f);
		if (AController* C = R->GetController()) if (!C->IsA<APlayerController>()) C->SetActorTickEnabled(false);
		if (URobotModuleComponent* M = URobotModuleComponent::Of(R))
		{
			M->SetComponentTickEnabled(false);
			for (ARobotDrone* D : M->Drones) if (IsValid(D)) D->Destroy();
			M->Drones.Reset();
		}
	}
	/** A robot of this review's own. On the stage it stands still: its cues are ticked here, from the heat held. */
	ARobotPawn* Spawn(int32 Team, const FRobotLoadout& Lo, const FString& Name, const FVector2D& XY, float Yaw, bool bStage)
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ARobotPawn* R = W()->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(), FTransform::Identity, P);
		if (!R) return nullptr;
		R->InitRobot(Team, Lo, FItemStateFn(), Name);
		R->Place(XY, Yaw);
		R->SuperId.Reset();
		if (bStage) R->SetActorTickEnabled(false);
		Mine.Add(R);
		return R;
	}
	ARobotAIController* Fly(ARobotPawn* R, ARobotPawn* T)
	{
		if (!R || !T) return nullptr;
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ARobotAIController* AI = W()->SpawnActor<ARobotAIController>(ARobotAIController::StaticClass(), FTransform::Identity, P);
		if (!AI) return nullptr;
		AI->Possess(R);
		AI->Setup(T, TEXT("normal"));
		AI->SetControlRotation(FRotator(-12.f, FMath::RadiansToDegrees(R->TorsoYaw), 0.f));
		R->Enemy = T;
		Pilots.Add(AI);
		return AI;
	}
	void ClearDebris()
	{
		for (TActorIterator<AActor> It(W()); It; ++It) if (It->Tags.Contains(TEXT("RobotDamageDebris"))) It->Destroy();
	}
	void ClearFixtures()
	{
		for (const TWeakObjectPtr<ARobotAIController>& AI : Pilots) if (AI.IsValid()) { AI->UnPossess(); AI->Destroy(); }
		for (const TWeakObjectPtr<ARobotPawn>& R : Mine) if (R.IsValid()) R->Destroy();
		Pilots.Reset(); Mine.Reset();
		ClearDebris();
	}
	void ClearProps()
	{
		for (const TWeakObjectPtr<AActor>& A : Props) if (A.IsValid()) A->Destroy();
		Props.Reset();
	}
	/** Particles close to Pos (cm) spawned in the last Young seconds. */
	int32 Near(const FVector& Pos, float RadiusCm, float Young) const
	{
		int32 N = 0;
		for (const FRobotParticle& P : Host()->ReviewParticles()) N += P.Age < Young && FVector::DistSquared(P.Pos, Pos) < FMath::Square(RadiusCm);
		return N;
	}

	// ------------------------------------------------------------------ the match the stage needs

	void Begin()
	{
		ARobotDuelGameMode* M = G();
		if (!M) { Check(false, TEXT("game mode")); return; }
		// You against the AI: the first robot is the player's, so a part it destroys reaches its HUD as a notice
		M->EnterMenu(); M->SetMapChoice(0); M->SetMode(ERobotMatchMode::VsAI); M->StartMatch(); M->FinishPerks();
		M->State = ERobotMatchState::Fight; M->Countdown = 0.f;
		M->SetActorTickEnabled(false);
		if (M->War) M->War->SetActorTickEnabled(false);
		for (ARobotPawn* R : M->Robots) Park(R);
		Attacker = M->Robots.Num() ? M->Robots[0].Get() : nullptr;
		if (APlayerController* P = PC()) P->SetActorTickEnabled(false); // nobody at the keys
		Hud(false);
		if (URobotCombatSubsystem* C = Combat()) C->bFighting = true;
		Check(Attacker.IsValid() && Attacker->IsPlayerControlled(), TEXT("the player's own robot is there to destroy parts with"));
		// the stage: a slab of earth, its top a centimetre over the map's own ground
		Box(StageO + FVector(0.f, 0.f, -49.f), FVector(240.f, 160.f, 1.f), FRotator::ZeroRotator, FLinearColor(.25f, .18f, .105f));
		Look(StageO + FVector(-2000.f, 0.f, 500.f), StageO + FVector(0.f, 0.f, 200.f));
	}

	// ------------------------------------------------------------------ heat at 20, 40 and 60 m

	FVector HeatMid() const
	{
		const ARobotPawn* A = Ballistic.Get(); const ARobotPawn* B = Energy.Get();
		return A && B && A->Weapons.Num() && B->Weapons.Num() ? (A->Weapons[0].ShotOrigin() + B->Weapons[0].ShotOrigin()) * .5f : StageO + FVector(0.f, 0.f, 250.f);
	}
	static FVector HeatView() { return FVector(FMath::Cos(FMath::DegreesToRadians(35.f)), FMath::Sin(FMath::DegreesToRadians(35.f)), 0.f); }
	void HoldHeat(float Dt)
	{
		for (ARobotPawn* R : { Ballistic.Get(), Energy.Get() })
		{
			if (!R) continue;
			for (FRobotWeapon& Gun : R->Weapons)
			{
				Gun.LocalHeat = Gun.ThermalProfile().Capacity * HeatFrac;
				Gun.bThermalLocked = bHeatLocked;
				Gun.RecoveryLeft = 0.f;
			}
			R->Heat = 0.f; R->bOverheated = false;
			R->TickHeatCues(Dt);
		}
	}
	void SetupHeat()
	{
		FRobotLoadout A; A.Chassis = TEXT("brawler"); A.Weapons.Add(TEXT("armR"), TEXT("autocannon"));
		FRobotLoadout B; B.Chassis = TEXT("brawler"); B.Weapons.Add(TEXT("armR"), TEXT("laser"));
		// seen from +X+Y, +Y is the left of the frame
		Ballistic = Spawn(1, A, TEXT("Autocannon"), Stage2D + FVector2D(0.f, 450.f), 0.f, true);
		Energy = Spawn(1, B, TEXT("Pulse laser"), Stage2D + FVector2D(0.f, -450.f), 0.f, true);
		bool bGood = Ballistic.IsValid() && Energy.IsValid() && Ballistic->Weapons.Num() == 1 && Energy->Weapons.Num() == 1;
		for (ARobotPawn* R : { Ballistic.Get(), Energy.Get() })
			if (bGood) { const FRobotThermalProfile T = R->Weapons[0].ThermalProfile(); bGood &= FRobotHeatCue::ShowsLock(T.Capacity, T.PulseHeat); }
		Check(bGood && !Ballistic->Weapons[0].Fit.Def.IsEnergy() && Energy->Weapons[0].Fit.Def.IsEnergy(), TEXT("heat fixtures: one ballistic and one energy gun, both with a lock to show"));
		// a concrete wall 18 m behind them, so the steam is seen against a wall below and the sky above
		const FVector V = HeatView(), Mid = HeatMid();
		Wall = Box(FVector(Mid.X, Mid.Y, StageO.Z) - V * 1800.f + FVector(0.f, 0.f, 450.f), FVector(.4f, 50.f, 9.f), V.Rotation(), FLinearColor(.48f, .47f, .43f));
		Row(TEXT("heat.tsv"), TEXT("distance_m\tstate\tgun\theat\tlocked\tventing\tsteam_puffs\tready_flash\tglow\tfx_live\tpicture"));
	}
	void EnterHeat(float D, int32 S)
	{
		const float Fracs[] = { 0.f, .92f, 1.f, .7f };
		HeatFrac = Fracs[S]; bHeatLocked = S == 2;
		VentBase = FRobotHeatCue::VentEvents; ReadyBase = FRobotHeatCue::ReadyEvents;
		if (S == 0)
		{
			Host()->Clear();
			const FVector Mid = HeatMid();
			Look(FVector(Mid.X, Mid.Y, StageO.Z + 550.f) + HeatView() * (D * RD_M), Mid);
		}
		float Ready = 0.f;
		for (ARobotPawn* R : { Ballistic.Get(), Energy.Get() })
			if (R && R->Weapons.Num()) Ready = FMath::Max(Ready, FRobotHeatCue::ReadyDelay(1.f / FMath::Max(.01f, R->Weapons[0].Fit.Def.FireRate)));
		// cold and hot once they have settled; the vent while its jets are out; ready while its flash is up
		CaptureAt = S == 0 ? 1.55f : S == 1 ? .95f : S == 2 ? .35f : Ready + .08f;
	}
	void InspectHeat(float D, int32 S)
	{
		const FString File = Shot(FString::Printf(TEXT("heat-%02dm-%d-%s"), FMath::RoundToInt(D), S, HeatStates[S]));
		const uint32 Vents = FRobotHeatCue::VentEvents - VentBase, Readies = FRobotHeatCue::ReadyEvents - ReadyBase;
		for (ARobotPawn* R : { Ballistic.Get(), Energy.Get() })
		{
			if (!R || R->Weapons.Num() != 1) continue;
			const FRobotWeapon& Gun = R->Weapons[0];
			int32 Steam = 0, Flash = 0;
			for (const FRobotParticle& P : Host()->ReviewParticles())
			{
				const float Dm = FVector::Dist(P.Pos, Gun.ShotOrigin()) / RD_M;
				Steam += P.Look == ERobotFxLook::Smoke && P.Color0.R > .92f && P.Color0.B > .95f && Dm < 5.f;
				Flash += P.Look == ERobotFxLook::Glow && P.Color0.G > 5.f && P.Color0.G > P.Color0.R && Dm < 1.5f;
			}
			const float Glow = FRobotHeatCue::ReadGlow(Gun.HeatFraction(), Gun.bThermalLocked);
			Row(TEXT("heat.tsv"), FString::Printf(TEXT("%.0f\t%s\t%s\t%.3f\t%d\t%d\t%d\t%d\t%.3f\t%d\t%s"), D, HeatStates[S], *Gun.Fit.Id, Gun.HeatFraction(),
				Gun.bThermalLocked ? 1 : 0, Gun.HeatCue.bVenting ? 1 : 0, Steam, Flash, Glow, Host()->ParticleCount(), *File));
			const FString L = FString::Printf(TEXT("%.0f m, %s, %s"), D, HeatStates[S], *Gun.Fit.Id);
			if (S == 0) Check(Steam == 0 && Flash == 0 && Glow == 0.f && !Gun.HeatCue.bVenting, L + TEXT(": no steam, no glow"));
			if (S == 1) Check(Gun.HeatCue.bWarned && !Gun.HeatCue.bVenting && Glow > .5f, FString::Printf(TEXT("%s: glows (%.2f), warned, not venting"), *L, Glow));
			if (S == 2) Check(Steam >= 4 && Gun.HeatCue.bVenting && Glow >= .75f, FString::Printf(TEXT("%s: venting, %d steam puffs"), *L, Steam));
			if (S == 3) Check(Flash >= 1 && !Gun.HeatCue.bVenting, L + TEXT(": ready flash at the muzzle"));
		}
		if (S == 2) Check(Vents == 2, FString::Printf(TEXT("%.0f m, locked: one vent for each gun (%u)"), D, Vents));
		else if (S == 3) Check(Readies == 2 && Vents == 0, FString::Printf(TEXT("%.0f m, ready: one ready cue for each gun (%u)"), D, Readies));
		else Check(Vents == 0 && Readies == 0, FString::Printf(TEXT("%.0f m, %s: no vent, no ready cue"), D, HeatStates[S]));
		Check(Host()->ParticleCount() <= Host()->MaxParticles, TEXT("effects stay within the particle budget"));
	}
	void AddHeat()
	{
		Add(.5f, [this] { SetupHeat(); }, nullptr);
		for (const float D : { 20.f, 40.f, 60.f })
			for (int32 S = 0; S < 4; ++S)
			{
				const float Hold[] = { 1.6f, 1.f, 1.2f, 1.f };
				Add(Hold[S], [this, D, S] { EnterHeat(D, S); }, [this, D, S](float Dt)
				{
					HoldHeat(Dt);
					if (!bCaptured && Age >= CaptureAt) { bCaptured = true; InspectHeat(D, S); }
				});
			}
		Add(0.f, [this]
		{
			if (Ballistic.IsValid()) Ballistic->Destroy();
			if (Energy.IsValid()) Energy->Destroy();
			if (Wall.IsValid()) Wall->Destroy();
			Host()->Clear();
		}, nullptr);
	}

	// ------------------------------------------------------------------ an arm lost, from three sides

	int32 StumpFx() const
	{
		const ARobotPawn* R = Shown.Get();
		return R ? Near(R->PartPos(TEXT("armR")), 250.f, .4f) : 0;
	}
	void ViewShown(int32 V)
	{
		const ARobotPawn* R = Shown.Get();
		if (!R) return;
		const FVector T = R->TorsoPos();
		const FVector Way = V == 0 ? FVector::ForwardVector : V == 2 ? -FVector::ForwardVector : FVector::RightVector * SideSign;
		Look(FVector(T.X, T.Y, StageO.Z + 350.f) + Way * 2000.f, T);
	}
	void SetupLoss(const FString& Preset, const FString& Chassis)
	{
		if (Shown.IsValid()) Shown->Destroy();
		ClearDebris();
		Host()->Clear();
		const FPresetDef* Def = URobotDuelDataSubsystem::D(W()).Presets.FindByPredicate([&](const FPresetDef& P) { return P.Name == Preset; });
		Check(Def && Def->Loadout.Chassis == Chassis, FString::Printf(TEXT("preset %s is a %s"), *Preset, *Chassis));
		FRobotLoadout Lo;
		if (Def) Lo = Def->Loadout;
		else { Lo.Chassis = Chassis; Lo.Weapons.Add(TEXT("armR"), TEXT("autocannon")); Lo.Weapons.Add(TEXT("armL"), TEXT("laser")); }
		ARobotPawn* R = Spawn(1, Lo, Preset, Stage2D, 0.f, true);
		Shown = R;
		// the side picture is taken from the side the right arm is on
		SideSign = R && FVector::DotProduct(R->PartPos(TEXT("armR")) - R->TorsoPos(), FVector::RightVector) < 0.f ? -1.f : 1.f;
		StumpMax = 0; bNoticeShot = false;
	}
	void Lose(const FString& Chassis)
	{
		ARobotPawn* R = Shown.Get(); ARobotPawn* A = Attacker.Get();
		URobotCombatSubsystem* C = Combat();
		if (!R || !C) { Check(false, Chassis + TEXT(": robot to destroy an arm of")); return; }
		const FRobotWeapon* ArmGun = R->Weapons.FindByPredicate([](const FRobotWeapon& Gun) { return Gun.Fit.Slot == TEXT("armR"); });
		const FRobotPart* GunPart = ArmGun ? R->Part(ArmGun->PartKey) : nullptr;
		const FString GunLabel = GunPart ? GunPart->Label : FString();
		const int32 Main = R->MainGunIndex();
		const bool bMain = ArmGun && R->Weapons.IsValidIndex(Main) && &R->Weapons[Main] == ArmGun;
		const uint64 Before = A ? FRobotLossFeedback::Latest(A).Serial : 0;
		C->DestroyPart(R, TEXT("armR"), A);
		const FRobotPart* Arm = R->Part(TEXT("armR"));
		Check(Arm && Arm->bDestroyed && (!ArmGun || !R->GunIntact(*ArmGun)), Chassis + TEXT(": the right arm and its gun are out"));
		const FRobotLossNotice N = A ? FRobotLossFeedback::Latest(A) : FRobotLossNotice();
		Check(A && N.Serial != Before && N.Victim == R->RobotName && N.Gun == GunLabel && !N.Arm.IsEmpty() && N.bMainGun == bMain,
			FString::Printf(TEXT("%s: the attacker is told: %s: %s, %s with its %s (main gun: %s)"), *Chassis, N.bMainGun ? TEXT("main gun destroyed") : TEXT("arm and gun destroyed"),
				*N.Victim, *N.Arm.ToLower(), *N.Gun, bMain ? TEXT("yes") : TEXT("no")));
		Row(TEXT("loss.tsv"), FString::Printf(TEXT("%s\t%s\tlost\t%s\t%d\t%s"), *Chassis, *R->RobotName, *GunLabel, bMain ? 1 : 0, N.bMainGun ? TEXT("MAIN GUN DESTROYED") : TEXT("ARM AND GUN DESTROYED")));
	}
	void AddLossView(const FString& Chassis, int32 V, bool bAfter)
	{
		Add(.6f, [this, V] { ViewShown(V); }, [this, Chassis, V, bAfter](float Dt)
		{
			ARobotPawn* R = Shown.Get();
			if (!R) return;
			R->TickHeatCues(Dt);
			if (bAfter) StumpMax = FMath::Max(StumpMax, StumpFx());
			if (!bCaptured && Age >= .55f)
			{
				bCaptured = true;
				const FString File = Shot(FString::Printf(TEXT("loss-%s-%s-%s"), *Chassis, bAfter ? TEXT("after") : TEXT("before"), Views[V]));
				Row(TEXT("loss.tsv"), FString::Printf(TEXT("%s\t%s\t%s\t%s\t\t\t%s"), *Chassis, *R->RobotName, bAfter ? TEXT("after") : TEXT("before"), Views[V], *File));
			}
		});
	}
	void AddLoss()
	{
		Add(0.f, [this] { Row(TEXT("loss.tsv"), TEXT("chassis\trobot\tstate\tview_or_gun\tmain_gun\tnotice\tpicture")); }, nullptr);
		const TCHAR* const Cases[][2] = { { TEXT("Skirmisher"), TEXT("scout") }, { TEXT("Line holder"), TEXT("brawler") }, { TEXT("Siege tank"), TEXT("juggernaut") } };
		for (const auto& Case : Cases)
		{
			const FString Preset = Case[0], Chassis = Case[1];
			Add(.8f, [this, Preset, Chassis] { SetupLoss(Preset, Chassis); }, [this](float Dt) { if (ARobotPawn* R = Shown.Get()) R->TickHeatCues(Dt); });
			for (int32 V = 0; V < 3; ++V) AddLossView(Chassis, V, false);
			// the loss itself: the attacker's notice on the HUD, then two seconds for the arm to fall
			Add(2.f, [this, Chassis] { ViewShown(0); Lose(Chassis); }, [this, Chassis](float Dt)
			{
				if (ARobotPawn* R = Shown.Get()) R->TickHeatCues(Dt);
				if (!bNoticeShot && Age >= .6f) { bNoticeShot = true; Hud(true); }
				else if (bNoticeShot && !bCaptured && Age >= .7f) { bCaptured = true; Shot(FString::Printf(TEXT("loss-%s-notice"), *Chassis), true); }
				else if (bCaptured && Age >= 1.1f) Hud(false);
			});
			for (int32 V = 0; V < 3; ++V) AddLossView(Chassis, V, true);
			Add(0.f, [this, Chassis] { Hud(false); Check(StumpMax > 0, FString::Printf(TEXT("%s: the empty mount keeps sparking or smoking (%d fresh particles at most)"), *Chassis, StumpMax)); }, nullptr);
		}
		Add(0.f, [this] { if (Shown.IsValid()) Shown->Destroy(); ClearDebris(); Host()->Clear(); }, nullptr);
	}

	// ------------------------------------------------------------------ an AI pilot that lost its main gun

	static FRobotLoadout Kit(const TCHAR* Chassis, const TCHAR* Right, const TCHAR* Left)
	{
		FRobotLoadout Lo;
		Lo.Chassis = Chassis;
		Lo.Weapons.Add(TEXT("armR"), Right);
		if (Left) Lo.Weapons.Add(TEXT("armL"), Left);
		return Lo;
	}
	static const TCHAR* Expected(const FString& Case) { return Case == TEXT("close") ? TEXT("close") : Case == TEXT("guard") ? TEXT("guard") : TEXT("cover"); }
	void SetupDisarm(const FString& Case, int32 Plan)
	{
		ClearFixtures();
		SetInt(TEXT("rd.AI.DisarmPlan"), Plan);
		Run = FDisarmRun(); Run.Case = Case; Run.Plan = Plan; SampleT = 0.f;
		// in the arena, on its centre line, 28 m apart with the low walls between them; the ally in the next lane back
		const FVector2D A = ARobotArena::ToUE(0.f, -14.f), B = ARobotArena::ToUE(0.f, 14.f), Side = ARobotArena::ToUE(-10.f, -25.f);
		const float Yaw = FMath::Atan2(B.Y - A.Y, B.X - A.X);
		ARobotPawn* S = Spawn(0, Kit(Case == TEXT("unarmed") ? TEXT("scout") : TEXT("brawler"), TEXT("autocannon"), Case == TEXT("close") ? TEXT("arc") : TEXT("laser")),
			FString::Printf(TEXT("Disarmed %s"), *Case), A, Yaw, false);
		ARobotPawn* E = Spawn(1, Kit(TEXT("brawler"), TEXT("autocannon"), TEXT("mg")), TEXT("Enemy"), B, Yaw + PI, false);
		ARobotPawn* F = Case == TEXT("guard") ? Spawn(0, Kit(TEXT("brawler"), TEXT("autocannon"), TEXT("laser")), TEXT("Ally"), Side, Yaw, false) : nullptr;
		for (ARobotPawn* R : { S, E, F }) if (R) { R->bSafe = false; for (FRobotWeapon& Gun : R->Weapons) Gun.Fit.Damage *= .1f; }
		Fly(S, E); Fly(E, S); Fly(F, E);
		// The ally holds its ground, inside 5 m of where it starts, so the guard check measures the guard and not how far
		// a free ally wanders: in the run at d89735f it was 35 m off at the loss and walking away at some 4 m/s, and a
		// guard at full speed gained only the difference.
		if (F) if (ARobotAIController* FA = Cast<ARobotAIController>(F->GetController())) { FA->Leash = Side; FA->LeashR = 500.f; }
		Subject = S; Foe = E; Ally = F;
		Check(S && E && (Case != TEXT("guard") || F) && Cast<ARobotAIController>(S->GetController()), FString::Printf(TEXT("disarm %s, plan %d: pilots in the arena"), *Case, Plan));
		Look(FVector(0.f, -3200.f, 3600.f), FVector(0.f, 0.f, 0.f));
	}
	void LoseMain()
	{
		ARobotPawn* S = Subject.Get(); ARobotPawn* E = Foe.Get();
		URobotCombatSubsystem* C = Combat();
		if (!S || !E || !C) return;
		const ARobotAIController* AI = Cast<ARobotAIController>(S->GetController());
		Run.LossDist = float(FVector::Dist2D(S->GetActorLocation(), E->GetActorLocation()) / RD_M);
		const int32 Main = S->MainGunIndex();
		Check(S->Weapons.IsValidIndex(Main) && S->Weapons[Main].Fit.Slot == TEXT("armR"), Run.Case + TEXT(": the autocannon on the right arm is the main gun"));
		const ARobotPawn* F = Ally.Get();
		Say(FString::Printf(TEXT("disarm %s, plan %d: main gun lost %.0f m from the enemy%s, tactic was %s"), *Run.Case, Run.Plan, Run.LossDist,
			F ? *FString::Printf(TEXT(" and %.0f m from the ally"), FVector::Dist2D(S->GetActorLocation(), F->GetActorLocation()) / RD_M) : TEXT(""), AI ? *AI->Tactic : TEXT("?")));
		C->DestroyPart(S, TEXT("armR"), E);
		if (Run.Case == TEXT("unarmed")) C->DestroyPart(S, TEXT("armL"), E);
	}
	void SampleDisarm(float Dt)
	{
		ARobotPawn* S = Subject.Get(); const ARobotPawn* E = Foe.Get(); const ARobotPawn* F = Ally.Get();
		const ARobotAIController* AI = S ? Cast<ARobotAIController>(S->GetController()) : nullptr;
		if (!S || !E || !AI) return;
		if (!bCaptured && Age >= 6.f) { bCaptured = true; Shot(FString::Printf(TEXT("disarm-%s-plan%d"), *Run.Case, Run.Plan)); }
		SampleT += Dt;
		if (SampleT < .5f) return;
		SampleT -= .5f;
		if (S->IsOut()) { Run.bOut = true; return; }
		const float De = float(FVector::Dist2D(S->GetActorLocation(), E->GetActorLocation()) / RD_M);
		const float Da = F ? float(FVector::Dist2D(S->GetActorLocation(), F->GetActorLocation()) / RD_M) : -1.f;
		// where everyone is (arena metres), what the enemy is doing and whether the pilot sees it: enough to tell a pilot
		// that does not move from one whose enemy backs away as fast as it comes
		const ARobotAIController* EAI = Cast<ARobotAIController>(E->GetController());
		const FVector Sp = S->GetActorLocation() / RD_M, Ep = E->GetActorLocation() / RD_M, Ap = F ? F->GetActorLocation() / RD_M : FVector::ZeroVector;
		Row(TEXT("disarm.tsv"), FString::Printf(TEXT("%d\t%s\t%.1f\t%s\t%s\t%.1f\t%.1f\t%.2f\t%d\t%.1f\t%s\t%.1f\t%.1f\t%.1f\t%.1f\t%.1f\t%.1f"), Run.Plan, *Run.Case, Age, *AI->Tactic,
			FRobotDisarmRules::Tactic(AI->DisarmPlan), De, Da, S->Health01(), AI->HasCurrentVisual() ? 1 : 0, S->Vel.Size2D(), EAI ? *EAI->Tactic : TEXT("-"),
			Sp.X, Sp.Y, Ep.X, Ep.Y, Ap.X, Ap.Y));
		if (Age < 1.f) return; // the pilot re-thinks twice a second
		++Run.Samples;
		Run.Tactics.FindOrAdd(AI->Tactic)++;
		Run.MinEnemy = FMath::Min(Run.MinEnemy, De);
		if (F && Age >= 5.f) { Run.AllySum += Da; ++Run.AllyN; }
	}
	void JudgeDisarm()
	{
		FString Seen;
		for (const TPair<FString, int32>& T : Run.Tactics) Seen += FString::Printf(TEXT(" %s %d,"), *T.Key, T.Value);
		const float AllyMean = Run.AllyN ? Run.AllySum / Run.AllyN : -1.f;
		Say(FString::Printf(TEXT("disarm %s with rd.AI.DisarmPlan %d%s: tactics after the loss:%s enemy %.0f m at the loss, %.0f m at the closest%s"),
			*Run.Case, Run.Plan, Run.Plan ? TEXT("") : TEXT(" (as before)"), *Seen, Run.LossDist, Run.MinEnemy < 1e8f ? Run.MinEnemy : -1.f,
			AllyMean >= 0.f ? *FString::Printf(TEXT(", ally %.1f m on average over the last 5 s"), AllyMean) : TEXT("")));
		if (Run.bOut) Say(FString::Printf(TEXT("disarm %s, plan %d: the pilot was knocked out during the run"), *Run.Case, Run.Plan));
		if (Run.Plan == 0) return; // before: recorded, not judged
		const int32 Want = Run.Tactics.FindRef(Expected(Run.Case));
		Check(Run.Samples >= 10 && Want >= Run.Samples * 3 / 4, FString::Printf(TEXT("disarm %s: the pilot keeps to %s (%d of %d samples)"), *Run.Case, Expected(Run.Case), Want, Run.Samples));
		if (Run.Case == TEXT("close")) Check(Run.MinEnemy <= FMath::Max(12.f, Run.LossDist - 8.f), FString::Printf(TEXT("disarm close: it closes in (%.0f m to %.0f m)"), Run.LossDist, Run.MinEnemy));
		if (Run.Case == TEXT("guard")) Check(Run.AllyN > 0 && AllyMean <= 16.f, FString::Printf(TEXT("disarm guard: it stays by its ally (%.1f m)"), AllyMean));
	}
	void AddDisarm()
	{
		Add(0.f, [this] { Row(TEXT("disarm.tsv"), TEXT("plan_cvar\tcase\tt_after_loss_s\ttactic\tplan\tenemy_m\tally_m\thealth\tsees_enemy\tspeed_mps\tenemy_tactic\tx_m\ty_m\tenemy_x_m\tenemy_y_m\tally_x_m\tally_y_m")); }, nullptr);
		for (const int32 Plan : { 1, 0 })
			for (const TCHAR* Name : { TEXT("cover"), TEXT("close"), TEXT("guard"), TEXT("unarmed") })
			{
				const FString Case = Name;
				Add(4.f, [this, Case, Plan] { SetupDisarm(Case, Plan); }, nullptr);
				Add(10.f, [this] { LoseMain(); }, [this](float Dt) { SampleDisarm(Dt); });
				Add(0.f, [this] { JudgeDisarm(); }, nullptr);
			}
		Add(0.f, [this] { ClearFixtures(); SetInt(TEXT("rd.AI.DisarmPlan"), PrevDisarm); }, nullptr);
	}

	// ------------------------------------------------------------------ 3v3 frame time with and without the cues

	void SetupPerf()
	{
		ClearFixtures(); ClearProps();
		ARobotDuelGameMode* M = G();
		if (!M) { Check(false, TEXT("game mode for the 3v3 match")); return; }
		M->SetActorTickEnabled(true);
		if (APlayerController* P = PC()) P->SetActorTickEnabled(true);
		Hud(true);
		M->EnterMenu(); M->SetMapChoice(0); M->SetMode(ERobotMatchMode::Team3v3Watch); M->StartMatch(); M->FinishPerks(); M->Countdown = 0.f;
		// One fixed camera over the whole arena: the watch camera frames the robots, closer or further as they bunch or
		// spread, and at 2085635 two of the six cues-off stretches ran at 42 ms against 150 to 180 ms for the rest.
		Look(FVector(0.f, -4600.f, 3400.f), FVector(0.f, 0.f, 200.f));
		PerfTough.Reset(); PerfCueBase = -1.;
		KeepPerfMatchGoing();
		Row(TEXT("perf.tsv"), TEXT("heat_cues\tframes\tframe_median_ms\tframe_p95_ms\tframe_p99_ms\tgame_median_ms\trender_median_ms\tgpu_median_ms\tpeak_particles\tvents\trobots_fighting_mean\tcue_code_median_ms\tcue_code_p95_ms"));
	}
	/** The first run's match was over in about 20 s, and the cues-on and cues-off stretches then compared six robots with
	 *  three. Turning the guns down was not enough (blast jolts and rams hurt pilots too, and the second run still
	 *  ended early): every part and pilot has fifty times its hit points instead, so all six keep fighting, firing and
	 *  venting for the minute, with every hit, spark and part loss as heavy as in a real match. */
	void KeepPerfMatchGoing()
	{
		if (const URobotCombatSubsystem* C = Combat())
			for (ARobotPawn* R : C->AllRobots())
				if (R && !PerfTough.Contains(TWeakObjectPtr<ARobotPawn>(R)))
				{
					PerfTough.Add(TWeakObjectPtr<ARobotPawn>(R));
					for (TPair<FName, FRobotPart>& Part : R->Parts) { Part.Value.Hp *= 50.f; Part.Value.MaxHp *= 50.f; }
					R->PilotHp *= 50.f; R->PilotMax *= 50.f;
				}
	}
	void SamplePerf()
	{
		if (const ARobotDuelGameMode* M = G()) if (M->State == ERobotMatchState::Over) bPerfOver = true;
		KeepPerfMatchGoing();
		// the cue code's CPU time in the frame just finished
		const double CueNow = FRobotHeatCue::CueSeconds, CueMs = PerfCueBase >= 0. ? (CueNow - PerfCueBase) * 1000. : -1.;
		PerfCueBase = CueNow;
		if (Age < 1.f || bPerfOver) return; // the first moment after a switch is left out
		FPerf& P = Perf[PerfCues ? 1 : 0];
		if (CueMs >= 0.) { P.Cue.Add(float(CueMs)); PerfSeg.Cue.Add(float(CueMs)); }
		if (const URobotCombatSubsystem* C = Combat())
			for (ARobotPawn* R : C->AllRobots()) if (R && !R->IsOut() && PerfTough.Contains(TWeakObjectPtr<ARobotPawn>(R))) ++P.AliveSum;
		P.Frame.Add(float(FApp::GetDeltaTime() * 1000.));
		P.Game.Add(float(FPlatformTime::ToMilliseconds(GGameThreadTime)));
		PerfSeg.Frame.Add(P.Frame.Last()); PerfSeg.Game.Add(P.Game.Last());
		PerfSeg.Gpu.Add(float(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0))));
		P.Render.Add(float(FPlatformTime::ToMilliseconds(GRenderThreadTime)));
		P.Gpu.Add(float(FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0))));
		P.PeakFx = FMath::Max(P.PeakFx, Host()->ParticleCount());
	}
	void JudgePerf()
	{
		for (int32 Cues = 1; Cues >= 0; --Cues)
		{
			const FPerf& P = Perf[Cues];
			Row(TEXT("perf.tsv"), FString::Printf(TEXT("%d\t%d\t%.2f\t%.2f\t%.2f\t%.2f\t%.2f\t%.2f\t%d\t%u\t%.2f\t%.3f\t%.3f"), Cues, P.Frame.Num(), Percentile(P.Frame, .5f), Percentile(P.Frame, .95f), Percentile(P.Frame, .99f),
				Percentile(P.Game, .5f), Percentile(P.Render, .5f), Percentile(P.Gpu, .5f), P.PeakFx, P.Vents, P.Frame.Num() ? float(P.AliveSum) / P.Frame.Num() : 0.f,
				Percentile(P.Cue, .5f), Percentile(P.Cue, .95f)));
			Say(FString::Printf(TEXT("3v3 rd.HeatCues %d: %d frames, frame %.2f ms median, %.2f p95, %.2f p99; game %.2f, render %.2f, GPU %.2f ms median; %d particles at most; %u vents"),
				Cues, P.Frame.Num(), Percentile(P.Frame, .5f), Percentile(P.Frame, .95f), Percentile(P.Frame, .99f), Percentile(P.Game, .5f), Percentile(P.Render, .5f), Percentile(P.Gpu, .5f), P.PeakFx, P.Vents));
		}
		if (bPerfOver) Say(TEXT("3v3: the match ended before the minute was up; the numbers cover the part that was played"));
		if (Perf[0].Frame.Num() && Perf[1].Frame.Num())
			Say(FString::Printf(TEXT("3v3: frame, game thread and GPU medians with the cues on minus off: %.2f, %.2f and %.2f ms (one odd stretch can swing these)"),
				Percentile(Perf[1].Frame, .5f) - Percentile(Perf[0].Frame, .5f), Percentile(Perf[1].Game, .5f) - Percentile(Perf[0].Game, .5f), Percentile(Perf[1].Gpu, .5f) - Percentile(Perf[0].Gpu, .5f)));
		for (int32 Cues = 1; Cues >= 0; --Cues)
			if (SegMedian[Cues].Num())
			{
				TArray<float> M = SegMedian[Cues]; M.Sort();
				Say(FString::Printf(TEXT("3v3 rd.HeatCues %d: the %d stretches' median frames run from %.2f to %.2f ms, %.2f ms in the middle"), Cues, M.Num(), M[0], M.Last(), Percentile(M, .5f)));
			}
		// the comparison that one odd stretch cannot swing: the middle stretch of each setting
		if (SegMedian[0].Num() && SegMedian[1].Num())
		{
			const float Diff = Percentile(SegMedian[1], .5f) - Percentile(SegMedian[0], .5f);
			Say(FString::Printf(TEXT("3v3: the middle stretch with the cues on is %.2f ms %s than with them off"), FMath::Abs(Diff), Diff >= 0.f ? TEXT("slower") : TEXT("faster")));
		}
		if (Perf[0].Cue.Num() && Perf[1].Cue.Num())
			Say(FString::Printf(TEXT("3v3: the cue code takes %.3f ms a frame with the cues on (p95 %.3f) and %.3f ms with them off, for six robots"),
				Percentile(Perf[1].Cue, .5f), Percentile(Perf[1].Cue, .95f), Percentile(Perf[0].Cue, .5f)));
		Check(!bPerfOver, TEXT("3v3: the match lasts the whole minute"));
		Check(Perf[0].Frame.Num() >= 100 && Perf[1].Frame.Num() >= 100, TEXT("3v3 frame time measured with the cues on and off"));
		Check(Perf[1].PeakFx <= Host()->MaxParticles, TEXT("3v3 with the cues stays within the particle budget"));
	}
	void EndPerfSegment()
	{
		if (!bPerfStarted) return;
		const FPerf& S = PerfSeg;
		if (S.Frame.Num()) SegMedian[PerfCues ? 1 : 0].Add(Percentile(S.Frame, .5f));
		Row(TEXT("perf_segments.tsv"), FString::Printf(TEXT("%d\t%d\t%d\t%.2f\t%.2f\t%.2f\t%.3f"), PerfSegIndex, PerfCues, S.Frame.Num(),
			Percentile(S.Frame, .5f), Percentile(S.Game, .5f), Percentile(S.Gpu, .5f), Percentile(S.Cue, .5f)));
		PerfSeg = FPerf();
		++PerfSegIndex;
	}
	void AddPerf()
	{
		Add(3.f, [this] { SetupPerf(); Row(TEXT("perf_segments.tsv"), TEXT("segment\theat_cues\tframes\tframe_median_ms\tgame_median_ms\tgpu_median_ms\tcue_code_median_ms")); }, nullptr);
		for (int32 I = 0; I < 10; ++I)
		{
			const int32 Cues = I % 2 == 0 ? 1 : 0;
			Add(6.f, [this, Cues]
			{
				// the vents of the stretch before are counted when the next one starts
				if (bPerfStarted) Perf[PerfCues ? 1 : 0].Vents += FRobotHeatCue::VentEvents - PerfVentBase;
				EndPerfSegment();
				bPerfStarted = true;
				PerfCues = Cues; SetInt(TEXT("rd.HeatCues"), Cues); PerfVentBase = FRobotHeatCue::VentEvents;
			}, [this](float) { SamplePerf(); });
		}
		Add(0.f, [this]
		{
			if (bPerfStarted) Perf[PerfCues ? 1 : 0].Vents += FRobotHeatCue::VentEvents - PerfVentBase;
			EndPerfSegment();
			SetInt(TEXT("rd.HeatCues"), PrevHeatCues);
			JudgePerf();
		}, nullptr);
	}

	// ------------------------------------------------------------------ running it

	bool Waiting() const
	{
#if WITH_EDITOR
		if (Steps[At].bWaitShaders && GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0 && FPlatformTime::Seconds() - Began < 240.) return true;
#endif
		return false;
	}
	bool Tick(float)
	{
		if (!W()) return false;
		if (FPlatformTime::Seconds() - Began > 900.) { Check(false, TEXT("the review finishes within 15 minutes")); return Finish(); }
		const float Dt = FMath::Clamp(W()->GetDeltaSeconds(), 0.f, .1f);
		if (APlayerController* P = PC()) if (P->PlayerCameraManager && Camera.IsValid() && P->GetViewTarget() == Camera.Get()) P->PlayerCameraManager->UpdateCamera(Dt);
		if (At < 0 || (Age >= Steps[At].Seconds && !Waiting()))
		{
			if (++At >= Steps.Num()) return Finish();
			Age = 0.f; bCaptured = false;
			if (Steps[At].Enter) Steps[At].Enter();
			return true;
		}
		if (Steps[At].Each) Steps[At].Each(Dt);
		Age += Dt;
		return true;
	}
	bool Finish()
	{
		if (!bFinished)
		{
			bFinished = true;
			if (W())
			{
				ClearFixtures(); ClearProps();
				if (Camera.IsValid()) Camera->Destroy();
				if (APlayerController* P = PC()) P->SetActorTickEnabled(true);
				Hud(true);
				if (ARobotDuelGameMode* M = G()) { M->SetActorTickEnabled(true); M->EnterMenu(); } // back to the menu, the review's robots gone
			}
			SetInt(TEXT("rd.HeatCues"), PrevHeatCues);
			SetInt(TEXT("rd.AI.DisarmPlan"), PrevDisarm);
			Lines.Add(FString::Printf(TEXT("passed=%d failed=%d pictures=%d"), Passed, Failed, Shots));
			FFileHelper::SaveStringToFile(FString::Join(Lines, TEXT("\n")) + TEXT("\n"), *(Dir / TEXT("checks.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			UE_LOG(LogTemp, Display, TEXT("HEAT_LOSS_REVIEW_COMPLETE passed=%d failed=%d pictures=%d dir=%s"), Passed, Failed, Shots, *Dir);
		}
		if (bQuit) FPlatformMisc::RequestExit(false);
		return false;
	}
	void Start(UWorld* InWorld, const TArray<FString>& Args)
	{
		World = InWorld; Began = FPlatformTime::Seconds();
		bCapture = Args.Contains(TEXT("capture")); bQuit = Args.Contains(TEXT("quit"));
		const bool bAll = !Args.Contains(TEXT("heat")) && !Args.Contains(TEXT("loss")) && !Args.Contains(TEXT("disarm")) && !Args.Contains(TEXT("perf"));
		const bool bHeat = bAll || Args.Contains(TEXT("heat")), bLoss = bAll || Args.Contains(TEXT("loss"));
		const bool bDisarm = bAll || Args.Contains(TEXT("disarm")), bPerf = bAll || Args.Contains(TEXT("perf"));
		Dir = FPaths::ProjectSavedDir() / TEXT("HeatLossReview");
		IFileManager::Get().MakeDirectory(*Dir, true);
		for (const TCHAR* F : { TEXT("heat.tsv"), TEXT("loss.tsv"), TEXT("disarm.tsv"), TEXT("perf.tsv"), TEXT("perf_segments.tsv") }) IFileManager::Get().Delete(*(Dir / F), false, true, true);
		PrevHeatCues = SetInt(TEXT("rd.HeatCues"), 1);
		PrevDisarm = SetInt(TEXT("rd.AI.DisarmPlan"), 1);
		if (bHeat || bLoss || bDisarm)
		{
			Add(1.f, [this] { Begin(); }, nullptr);
			Add(.5f, nullptr, nullptr, true); // the editor compiles the new shaders first
			if (bHeat) AddHeat();
			if (bLoss) AddLoss();
			if (bDisarm) AddDisarm();
		}
		if (bPerf) AddPerf();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self = AsShared()](float Dt) { return Self->Tick(Dt); }));
	}
};

void RunHeatLossReview(const TArray<FString>& Args, UWorld* World)
{
	if (World) MakeShared<FHeatLossReview>()->Start(World, Args);
}
FAutoConsoleCommandWithWorldAndArgs HeatLossReviewCommand(TEXT("rd.HeatLossReview"),
	TEXT("Issue #80 evidence: guns cold, hot, locked and ready from 20, 40 and 60 m; three frames before and after an arm is lost, and the attacker's notice; AI pilots after losing their main gun with rd.AI.DisarmPlan 1 and 0; 3v3 frame time with rd.HeatCues 1 and 0. Writes Saved/HeatLossReview. [heat] [loss] [disarm] [perf] [capture] [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunHeatLossReview));
}
#endif
