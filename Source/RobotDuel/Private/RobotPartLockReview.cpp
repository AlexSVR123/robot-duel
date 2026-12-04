// Scripted, rendered runtime checks. This is not a physical mouse-feel or network playtest.
#if !UE_BUILD_SHIPPING
#include "RobotPartLock.h"
#include "RobotPartLockTelemetry.h"
#include "RobotWeaponAim.h"
#include "RobotAimZoom.h"
#include "RobotPlayerController.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "RobotProjectile.h"
#include "RobotArt.h"
#include "RobotVideoSettings.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerInput.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "InputKeyEventArgs.h"
#include "InputCoreTypes.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

namespace
{
const FVector2D Stage(50000.f, 50000.f);

struct FPartLockReview : TSharedFromThis<FPartLockReview>
{
	struct FStep { FString Name; TFunction<void()> Run; bool bPicture = true; };
	struct FVariable { FString Name, Value; };
	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<ARobotPlayerController> Controller;
	TWeakObjectPtr<ARobotPawn> Pilot, Enemy;
	TWeakObjectPtr<ACameraActor> Camera;
	TArray<TWeakObjectPtr<AActor>> Props;
	TWeakObjectPtr<AActor> Wall;
	TArray<FVariable> Variables;
	TArray<FStep> Steps;
	TArray<FString> Images;
	FString Dir;
	int32 Index = -1, Passed = 0, Failed = 0;
	double Began = 0., Ready = 0.;
	bool bCapture = false, bQuit = false, bShotQueued = false, bFinished = false;
	bool bNativeHeld = false;
	bool bWasFighting = false, bWasTest = false, bWasGameTick = true, bWasControllerTick = true;
	bool bWasHud = true, bWasInspectionControls = true, bHaveScene = false;
	bool bHaveAimSettings = false, bWasPartLock = false, bWasAlways = false;
	float WasPartSensitivity = 1.f, WasReleaseSensitivity = 1.f, WasLockRadius = 1.f;
	FName WasActivationKey;
	FName ChosenArm;

	~FPartLockReview() { Restore(); }
	UWorld* W() const { return World.Get(); }
	ARobotDuelGameMode* G() const { return W() ? W()->GetAuthGameMode<ARobotDuelGameMode>() : nullptr; }
	ARobotPlayerController* PC() const { return Controller.Get(); }
	APlayerCameraManager* Manager() const { return PC() ? PC()->PlayerCameraManager.Get() : nullptr; }

	void Line(const FString& Text)
	{
		UE_LOG(LogTemp, Display, TEXT("PART_LOCK_REVIEW %s"), *Text);
		FFileHelper::SaveStringToFile(Text + TEXT("\n"), *(Dir / TEXT("checks.txt")),
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
	}
	void Check(bool bGood, const FString& Name)
	{
		bGood ? ++Passed : ++Failed;
		Line(FString::Printf(TEXT("%s: %s"), bGood ? TEXT("PASS") : TEXT("FAIL"), *Name));
	}
	bool Variable(const TCHAR* Name, const TCHAR* Value)
	{
		auto* V = IConsoleManager::Get().FindConsoleVariable(Name);
		if (!V) { Check(false, FString::Printf(TEXT("CVar %s exists"), Name)); return false; }
		if (!Variables.ContainsByPredicate([&](const FVariable& S) { return S.Name == Name; }))
			Variables.Add({Name, V->GetString()});
		V->Set(Value, ECVF_SetByConsole);
		return true;
	}
	AActor* Box(const FVector& Position, const FVector& SizeM, const FLinearColor& Color)
	{
		auto* A = W()->SpawnActor<AActor>();
		if (!A) return nullptr;
		auto* Mesh = NewObject<UStaticMeshComponent>(A);
		A->SetRootComponent(Mesh); A->AddInstanceComponent(Mesh);
		Mesh->SetStaticMesh(FRobotShapes::Cube());
		Mesh->SetMaterial(0, FRobotArt::Surface(A, FRobotSurface(Color, 0.f, .9f)));
		Mesh->SetCollisionProfileName(TEXT("BlockAll")); Mesh->RegisterComponent();
		Mesh->SetWorldLocation(Position); Mesh->SetWorldScale3D(SizeM);
		Props.Add(A); return A;
	}
	FVector Point(FName Key) const
	{
		const FRobotPart* P = Enemy.IsValid() ? Enemy->Part(Key) : nullptr;
		FBox Bounds(ForceInit);
		if (P) for (const auto& Mesh : P->Meshes)
			if (IsValid(Mesh) && Mesh->IsVisible() && Mesh->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
				Bounds += Mesh->Bounds.GetBox();
		return Bounds.IsValid ? Bounds.GetCenter() : Enemy->PartPos(Key);
	}
	void Look(const FVector& Point)
	{
		const FRotator R = (Point - Camera->GetActorLocation()).Rotation();
		PC()->SetControlRotation(R); Camera->SetActorRotation(R); Manager()->UpdateCamera(.001f);
	}
	void Key(bool bDown)
	{
		if (bNativeHeld == bDown || !PC() || !PC()->PlayerInput || !W()->GetGameViewport()) return;
		bNativeHeld = bDown;
		PC()->InputKey(FInputKeyEventArgs(W()->GetGameViewport()->Viewport, FInputDeviceId::CreateFromInternalId(0),
			FRobotVideo::PartLockKey(), bDown ? IE_Pressed : IE_Released, FPlatformTime::Cycles64()));
		PC()->PlayerInput->ProcessInputStack(TArray<UInputComponent*>(), 1.f / 60.f, W()->IsPaused());
	}
	/** The real pilot path: ordinary camera ray, runtime lock update, runtime aim override, actual pawn pose. */
	bool Step(bool bHeld, FVector2D Gesture = FVector2D::ZeroVector, float Dt = 1.f / 60.f, float RealInputDt = -1.f)
	{
		Key(bHeld);
		Camera->SetActorRotation(PC()->GetControlRotation()); Manager()->UpdateCamera(Dt);
		PC()->CrosshairRobot.Reset(); PC()->AimLabel.Reset(); PC()->bAimOnEnemy = false;
		Pilot->AimTarget = FRobotAimTarget(); Pilot->Input = FRobotInput();
		const bool bConsumed = FRobotPartLock::Update(*PC(), Dt, Gesture, PC()->IsPilotKeyDown(FRobotVideo::PartLockKey()), RealInputDt);
		if (!bConsumed && !Gesture.IsNearlyZero())
		{
			// The same ordinary look branch used by PlayerTick: Update returning false
			// leaves the complete original delta available on this very frame.
			FRotator Rotation = PC()->GetControlRotation();
			const float LookScale = PC()->MouseSensitivity * FRobotVideo::Get().MouseSens * 10.f * FRobotAimZoom::MouseScale(*PC());
			Rotation.Yaw += float(Gesture.X) * LookScale;
			Rotation.Pitch = FMath::Clamp(FRotator::NormalizeAxis(Rotation.Pitch - float(Gesture.Y) * LookScale), -55.f, 30.f);
			PC()->SetControlRotation(Rotation);
		}
		Camera->SetActorRotation(PC()->GetControlRotation()); Manager()->UpdateCamera(Dt);
		const FVector From = Manager()->GetCameraLocation(), Direction = Manager()->GetCameraRotation().Vector();
		FHitResult Hit;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(PartLockReviewRay), false, Pilot.Get());
		const FVector Far = From + Direction * 1000000.f;
		PC()->AimPoint = W()->LineTraceSingleByChannel(Hit, From + Direction * 300.f, Far, ECC_Visibility, Query) ? Hit.ImpactPoint : Far;
		FRobotPartLock::ApplyAim(*PC(), *Pilot.Get());
		const auto& Lock = PC()->PartLock;
		FRobotPartLockTelemetry::Observe(*PC(), Dt, Lock.Target.Get(), Lock.Key, Lock.bVisible);
		Pilot->Input.bHasAim = true; Pilot->Input.Aim = PC()->AimPoint;
		Pilot->Tick(Dt);
		return bConsumed;
	}
	void Frames(int32 Count, bool bHeld = true)
	{
		for (int32 I = 0; I < Count; ++I) Step(bHeld);
	}
	void SlowGesture(const FVector2D& Direction)
	{
		// Eight moderate input packets are a deliberate part-selection gesture,
		// rather than the rapid head-turn that releases the new lock.
		Frames(12);
		for (int32 I = 0; I < 8; ++I) Step(true, Direction.GetSafeNormal() * 5.f, 1.f / 60.f, 1.f / 60.f);
	}
	void Acquire(FName Key)
	{
		Step(false); Look(Point(Key)); Step(true);
	}
	bool Locked(FName Key) const
	{
		return PC()->PartLock.Target.Get() == Enemy.Get() && PC()->PartLock.Key == Key && PC()->PartLock.bVisible;
	}
	bool FireOne(TCHAR Group)
	{
		FRobotWeapon* Gun = Pilot->Weapons.FindByPredicate([Group](const FRobotWeapon& W) { return W.Group == Group; });
		if (!Gun) return false;
		Gun->Cd = Gun->RecoveryLeft = Gun->LocalHeat = 0.f; Gun->bThermalLocked = false;
		Pilot->bOverheated = false; Pilot->JamT = 0.f;
		const uint32 Before = Gun->ShotSequence;
		Pilot->Input.bFireL = Group == 'L'; Pilot->Input.bFireR = Group == 'R';
		Pilot->Tick(.001f); Pilot->Input.bFireL = Pilot->Input.bFireR = false;
		return Gun->ShotSequence == Before + 1;
	}
	void TelemetryShots()
	{
		Enemy->Place(Stage, PI); Acquire(TEXT("armL")); Frames(150);
		FRobotPartLockTelemetry::Clear(*PC());
		FRobotPartLockTelemetry::Observe(*PC(), 1.f / 60.f, Enemy.Get(), TEXT("armL"), true);
		const auto Before = FRobotPartLockTelemetry::Snapshot(*PC());
		Check(Locked(TEXT("armL")) && Pilot->Input.bPartLock, TEXT("telemetry fixture uses the ordinary assisted input and selected arm"));
		Check(FireOne('R'), TEXT("real right pulse laser accepts exactly one discharge"));
		const auto Laser = FRobotPartLockTelemetry::Snapshot(*PC());
		Check(Laser.AcceptedDiscreteShots == Before.AcceptedDiscreteShots + 1 &&
			Laser.SettledDiscreteShots == Before.SettledDiscreteShots + 1 && Laser.PendingDiscreteShots == 0,
			TEXT("accepted hitscan hook and completion hook settle one discrete discharge"));
		Check(Laser.SelectedDiscreteHits == Before.SelectedDiscreteHits + 1,
			TEXT("real pulse-laser primary contact is attributed to the selected major region"));
		FRobotWeapon* Gun = Pilot->Weapons.FindByPredicate([](const FRobotWeapon& W) { return W.Group == 'L'; });
		if (!Gun) { Check(false, TEXT("travelling MG fixture exists")); return; }
		// Deterministic collision fixture only: preserve the authored gun, damage, speed,
		// heat and physics, suppressing random spread for this one attribution check.
		const float Spread = Gun->Fit.Def.Spread; Gun->Fit.Def.Spread = 0.f;
		Check(FireOne('L'), TEXT("real left machine gun accepts exactly one travelling discharge"));
		Gun->Fit.Def.Spread = Spread;
		TArray<TWeakObjectPtr<ARobotProjectile>> Rounds;
		for (TActorIterator<ARobotProjectile> It(W()); It; ++It)
			if (!It->IsActorBeingDestroyed() && It->ShotOwner.Get() == Pilot.Get() && It->Shot.PartLockSample)
			{
				It->SetActorTickEnabled(false); Rounds.Add(*It);
			}
		const auto Flying = FRobotPartLockTelemetry::Snapshot(*PC());
		Check(Rounds.Num() == 1 && Flying.AcceptedDiscreteShots == Before.AcceptedDiscreteShots + 2 &&
			Flying.PendingDiscreteShots == 1 && Flying.SettledDiscreteShots == Laser.SettledDiscreteShots,
			TEXT("travelling primary round remains pending rather than being reported as an immediate miss"));
		FVector2D ArmScreen, CoreScreen;
		const bool bProjected = PC()->ProjectWorldLocationToScreen(Point(TEXT("armL")), ArmScreen) &&
			PC()->ProjectWorldLocationToScreen(Point(TEXT("torso")), CoreScreen);
		SlowGesture(CoreScreen - ArmScreen);
		Check(bProjected && Locked(TEXT("torso")), TEXT("player switches from arm to core before the MG round is allowed to impact"));
		for (const auto& Weak : Rounds) if (auto* Round = Weak.Get())
		{
			for (int32 I = 0; I < 2000 && !Round->IsActorBeingDestroyed(); ++I) Round->Tick(.001f);
			if (!Round->IsActorBeingDestroyed()) Round->Destroy();
		}
		const auto Finished = FRobotPartLockTelemetry::Snapshot(*PC());
		Check(Finished.SettledDiscreteShots == Before.SettledDiscreteShots + 2 && Finished.PendingDiscreteShots == 0,
			TEXT("actual travelling-round completion settles the discharge exactly once"));
		Check(Finished.SelectedDiscreteHits == Laser.SelectedDiscreteHits + 1,
			TEXT("delayed arm contact retains its launch selection after the player selects core"));
		Line(FString::Printf(TEXT("TELEMETRY_FIXTURE accepted=%d settled=%d pending=%d selected_region_hits=%d fixture_mg_random_spread=0 authoring_balance_unchanged=1"),
			Finished.AcceptedDiscreteShots, Finished.SettledDiscreteShots, Finished.PendingDiscreteShots, Finished.SelectedDiscreteHits));
	}
	void Add(const TCHAR* Name, TFunction<void()> Action, bool bPicture = true)
	{
		FStep S; S.Name = Name; S.Run = MoveTemp(Action); S.bPicture = bPicture; Steps.Add(MoveTemp(S));
	}
	bool SetUp()
	{
		if (!Controller.IsValid()) Controller = Cast<ARobotPlayerController>(W()->GetFirstPlayerController());
		if (!G() || !PC() || !Manager()) return false;
		if (FRobotNet::IsOnline(W())) { Check(false, TEXT("review requires an isolated offline process")); return false; }
		auto& Video = FRobotVideo::Get();
		bWasPartLock = Video.bPartLock; bWasAlways = Video.bPartLockAlways;
		WasPartSensitivity = Video.PartLockSensitivity; WasActivationKey = Video.PartLockKeyName;
		WasReleaseSensitivity = Video.PartLockReleaseSensitivity; WasLockRadius = Video.PartLockRadius;
		bHaveAimSettings = true;
		Video.bPartLock = true; Video.bPartLockAlways = false;
		Video.PartLockSensitivity = 1.f; Video.PartLockKeyName = TEXT("Y");
		Video.PartLockReleaseSensitivity = Video.PartLockRadius = 1.f;
		bWasGameTick = G()->IsActorTickEnabled(); bWasControllerTick = PC()->IsActorTickEnabled();
		bWasTest = G()->bTestDuel; bWasFighting = URobotCombatSubsystem::Get(W())->bFighting;
		bWasInspectionControls = PC()->bInspectionControlsVisible;
		if (PC()->GetHUD()) bWasHud = PC()->GetHUD()->bShowHUD;
		bHaveScene = true; // also restore if a later fixture fails part-way through setup
		G()->EnterMenu(); G()->SetMapChoice(0); G()->SetMode(ERobotMatchMode::VsAI);
		G()->BlueFusion = G()->RedFusion = 0; G()->BlueGear = G()->RedGear = 0;
		FRobotLoadout Loadout;
		Loadout.Chassis = TEXT("brawler"); Loadout.Legs = TEXT("walker"); Loadout.Armor = TEXT("light");
		Loadout.Reactor = TEXT("standard"); Loadout.Weapons.Add(TEXT("armL"), TEXT("mg")); Loadout.Weapons.Add(TEXT("armR"), TEXT("laser"));
		G()->bUseCustomLoadouts = true; G()->PlayerLoadout = G()->EnemyLoadout = Loadout;
		G()->bTestDuel = true; G()->StartMatch(); G()->FinishPerks(); G()->Perk.bOpen = false;
		G()->State = ERobotMatchState::Fight; G()->MatchTime = 10.f; G()->SetActorTickEnabled(false);
		if (G()->Robots.Num() < 2) return false;
		Pilot = G()->Robots[0]; Enemy = G()->Robots[1];
		if (!Pilot.IsValid() || !Enemy.IsValid() || PC()->GetPawn() != Pilot.Get()) return false;
		for (ARobotPawn* R : G()->Robots)
		{
			R->SetActorTickEnabled(false); R->Input = FRobotInput(); R->Vel = FVector::ZeroVector;
			R->SuperId.Reset(); R->bSafe = false;
			if (auto* C = R->GetController(); C && C != PC()) C->SetActorTickEnabled(false);
			if (auto* M = URobotModuleComponent::Of(R))
			{
				M->SetComponentTickEnabled(false);
				for (ARobotDrone* D : M->Drones) if (IsValid(D)) D->Destroy();
				M->Drones.Reset();
			}
		}
		PC()->SetActorTickEnabled(false); PC()->bInspectionControlsVisible = false;
		if (PC()->GetHUD()) PC()->GetHUD()->bShowHUD = true;
		URobotCombatSubsystem::Get(W())->bFighting = true;
		Box(FVector(Stage.X, Stage.Y, -30.f), FVector(160.f, 80.f, .5f), FLinearColor(.24f, .27f, .29f));
		Pilot->Place(Stage + FVector2D(-2300.f, 0.f), 0.f); Enemy->Place(Stage, PI);
		Camera = W()->SpawnActor<ACameraActor>();
		if (!Camera.IsValid()) return false;
		Camera->GetCameraComponent()->SetConstraintAspectRatio(false);
		Camera->GetCameraComponent()->SetFieldOfView(70.f);
		Camera->GetCameraComponent()->PostProcessSettings.bOverride_MotionBlurAmount = true;
		Camera->GetCameraComponent()->PostProcessSettings.MotionBlurAmount = 0.f;
		Camera->SetActorLocation(Pilot->TorsoPos() + FVector(-1050.f, 0.f, 380.f));
		PC()->SetViewTarget(Camera.Get()); Look(Point(TEXT("torso")));
		Wall = Box(FVector(Stage.X - 1200.f, Stage.Y, 500.f), FVector(.6f, 25.f, 12.f), FLinearColor(.25f, .31f, .35f));
		if (!Wall.IsValid()) return false;
		Wall->SetActorEnableCollision(false); Wall->SetActorHiddenInGame(true);
		int32 X = 0, Y = 0; PC()->GetViewportSize(X, Y);
		Line(FString::Printf(TEXT("SETUP map=%s viewport=%dx%d FOV=70 quality=%d actual_robots=2 offline=1 scripted_input=1"), *W()->GetMapName(), X, Y, FRobotVideo::Get().Quality));
		Check(X > 0 && Y > 0, TEXT("rendered viewport is available"));
		return Variable(TEXT("rd.PartLock.GesturePixels"), TEXT("28")) &&
			Variable(TEXT("rd.PartLock.FlickSpeed"), TEXT("1200")) &&
			Variable(TEXT("rd.PartLock.FlickTravel"), TEXT("48")) &&
			Variable(TEXT("rd.PartLock.FlickWindow"), TEXT("0.08")) &&
			Variable(TEXT("rd.PartLock.FollowSpeed"), TEXT("90")) &&
			Variable(TEXT("rd.PartLock.Grace"), TEXT("0.25")) &&
			Variable(TEXT("rd.PartLock.AcquireRadius"), TEXT("0.22")) &&
			Variable(TEXT("rd.PartLock.AutoAcquireRadius"), TEXT("0.08")) &&
			Variable(TEXT("rd.PartLock.AutoAcquireHz"), TEXT("10")) &&
			Variable(TEXT("rd.PartLock.AutoRearmDelay"), TEXT("0.35")) &&
			Variable(TEXT("rd.PartLock.AutoQuietTime"), TEXT("0.12")) &&
			Variable(TEXT("rd.PartLock.AutoQuietSpeed"), TEXT("80")) &&
			// The steps written before the sweep, the part fallback and the push past the edge
			// existed keep checking the release rules they describe. Steps 24c to 24e switch the
			// newer rules on.
			Variable(TEXT("rd.PartLock.Settle"), TEXT("0.2")) &&
			Variable(TEXT("rd.PartLock.SweepSteps"), TEXT("0")) &&
			Variable(TEXT("rd.PartLock.SweepWindow"), TEXT("0.35")) &&
			Variable(TEXT("rd.PartLock.EdgeSteps"), TEXT("0")) &&
			Variable(TEXT("rd.PartLock.EdgeWindow"), TEXT("1")) &&
			Variable(TEXT("rd.PartLock.Fallback"), TEXT("0"));
	}
	void Plan()
	{
		Add(TEXT("01-disabled-baseline"), [this]
		{
			Variable(TEXT("rd.PartLock"), TEXT("0")); Look(Point(TEXT("legL")));
			const FRotator Before = PC()->GetControlRotation();
			Check(!Step(true) && !PC()->PartLock.Target.IsValid(), TEXT("disabled prototype does not acquire or consume mouse"));
			Check(Before.Equals(PC()->GetControlRotation(), .001f), TEXT("disabled prototype preserves camera direction"));
		});
		Add(TEXT("02-acquire-leg"), [this]
		{
			Variable(TEXT("rd.PartLock"), TEXT("1")); Acquire(TEXT("legL"));
			Check(PC()->IsPilotKeyDown(FRobotVideo::PartLockKey()), TEXT("configured activation binding reads a scripted press through the actual engine key state"));
			Check(Locked(TEXT("legL")), TEXT("initial camera aim from below acquires the visible leg"));
			Check(RobotWeaponAim::PartPoint(*Enemy.Get(), TEXT("legL")).Z > Enemy->PartPos(TEXT("legL")).Z + 10.f,
				TEXT("guided leg aim uses the physical assembly more than ten centimetres above its foot pivot"));
			Check(Pilot->AimTarget.Robot.Get() == Enemy.Get() && Pilot->AimTarget.Key == TEXT("legL"), TEXT("visible selection enters the ordinary pawn aim target"));
		});
		Add(TEXT("03-jitter-retains-leg"), [this]
		{
			const int32 Before = PC()->PartLock.Switches;
			for (int32 I = 0; I < 60; ++I) Step(true, FVector2D(I % 2 ? 2.f : -2.f, I % 2 ? -2.f : 2.f));
			Check(Locked(TEXT("legL")) && PC()->PartLock.Switches == Before, TEXT("small alternating mouse jitter cannot switch parts"));
		});
		Add(TEXT("04-up-to-core"), [this]
		{
			SlowGesture(FVector2D(0.f, -1.f));
			Check(Locked(TEXT("torso")), TEXT("one deliberate upward gesture goes from leg to core"));
			Frames(30); Check(Locked(TEXT("torso")), TEXT("a completed gesture does not repeat without new movement"));
		});
		Add(TEXT("05-up-to-cabin"), [this]
		{
			SlowGesture(FVector2D(0.f, -1.f));
			Check(Locked(TEXT("cockpit")), TEXT("next upward gesture selects the cabin"));
		});
		Add(TEXT("06-diagonal-to-arm"), [this]
		{
			Acquire(TEXT("torso"));
			FVector2D CoreScreen, ArmScreen;
			const bool bProjected = PC()->ProjectWorldLocationToScreen(Point(TEXT("torso")), CoreScreen) && PC()->ProjectWorldLocationToScreen(Point(TEXT("armL")), ArmScreen);
			SlowGesture(ArmScreen - CoreScreen);
			ChosenArm = TEXT("armL");
			Check(bProjected && Locked(ChosenArm), TEXT("diagonal gesture selects the arm in that screen direction, not a gun or plate"));
		});
		Add(TEXT("07-motion-retains-identity"), [this]
		{
			bool bRetained = true;
			for (int32 I = 1; I <= 60; ++I)
			{
				Enemy->Place(Stage + FVector2D(0.f, 200.f * FMath::Sin(I * .025f)), PI + .08f * FMath::Sin(I * .025f));
				Step(true); bRetained &= PC()->PartLock.Target.Get() == Enemy.Get() && PC()->PartLock.Key == ChosenArm;
			}
			Check(bRetained, TEXT("translation and body rotation cannot change the selected enemy or arm identity"));
		});
		Add(TEXT("08-close-approach"), [this]
		{
			bool bRetained = true;
			for (int32 I = 1; I <= 60; ++I)
			{
				Enemy->Place(Stage + FVector2D(-1700.f * I / 60.f, 0.f), PI);
				Step(true); bRetained &= PC()->PartLock.Key == ChosenArm && PC()->PartLock.Target.Get() == Enemy.Get();
			}
			Check(bRetained, TEXT("closing to six metres retains the chosen arm without forced part switching"));
		});
		Add(TEXT("09-follow-rate"), [this]
		{
			Enemy->Place(Stage, PI); Acquire(TEXT("torso")); Frames(30);
			Enemy->Place(Stage + FVector2D(0.f, 900.f), PI);
			const FRotator Before = PC()->GetControlRotation(); const float BodyBefore = Pilot->TorsoYaw;
			Step(true);
			const float CameraDelta = FMath::Abs(FMath::FindDeltaAngleDegrees(Before.Yaw, PC()->GetControlRotation().Yaw));
			Check(CameraDelta <= FMath::Min(90.f, Pilot->Stats.TwistRate) / 60.f + .02f, TEXT("camera follow respects configured and existing torso traverse ceilings"));
			Check(FMath::Abs(FMath::FindDeltaAngleRadians(BodyBefore, Pilot->TorsoYaw)) <= Pilot->Stats.TwistRate * PI / 180.f / 60.f + .001f, TEXT("actual pawn torso is not rotated faster than the ordinary movement limit"));
		});
		Add(TEXT("10-occluded-grace"), [this]
		{
			Enemy->Place(Stage, PI); Acquire(TEXT("torso")); Frames(15);
			const FVector Last = PC()->PartLock.LastVisiblePoint; const FRotator View = PC()->GetControlRotation();
			Wall->SetActorHiddenInGame(false); Wall->SetActorEnableCollision(true);
			Step(true); Enemy->Place(Stage + FVector2D(0.f, 450.f), PI); Frames(5);
			Check(PC()->PartLock.Target.Get() == Enemy.Get() && !PC()->PartLock.bVisible, TEXT("real wall immediately stops visible tracking while grace retains selection"));
			Check(PC()->PartLock.LastVisiblePoint.Equals(Last, .01f) && PC()->GetControlRotation().Equals(View, .01f), TEXT("hidden target movement does not update remembered position or camera follow"));
			Check(!Pilot->AimTarget.IsSet(), TEXT("an occluded selection is not passed to weapon guidance"));
		});
		Add(TEXT("11-grace-recovery"), [this]
		{
			Wall->SetActorEnableCollision(false); Wall->SetActorHiddenInGame(true); Step(true);
			Check(Locked(TEXT("torso")), TEXT("same part resumes when visibility returns before grace expiry"));
		});
		Add(TEXT("12-expiry-no-held-reacquire"), [this]
		{
			Wall->SetActorEnableCollision(true); Wall->SetActorHiddenInGame(false); Frames(30);
			Check(!PC()->PartLock.Target.IsValid(), TEXT("continued obstruction releases the lock after grace"));
			Wall->SetActorEnableCollision(false); Wall->SetActorHiddenInGame(true); Look(Point(TEXT("torso"))); Frames(15);
			Check(!PC()->PartLock.Target.IsValid(), TEXT("removing the wall cannot reacquire on the same held press"));
		});
		Add(TEXT("13-fresh-press"), [this]
		{
			// The wall fixture moved the robot sideways. Restore the frontal angle
			// where the requested arm is visible instead of asking to see through core.
			Enemy->Place(Stage, PI);
			Acquire(TEXT("armL")); Check(Locked(TEXT("armL")), TEXT("release and a fresh press can acquire again"));
		});
		Add(TEXT("14-runtime-shot-attribution"), [this] { TelemetryShots(); });
		Add(TEXT("14a-direct-part-selection"), [this]
		{
			Enemy->Place(Stage, PI); Acquire(TEXT("torso"));
			for (const FName Key : {FName(TEXT("cockpit")), FName(TEXT("torso")), FName(TEXT("armL")),
				FName(TEXT("armR")), FName(TEXT("legL")), FName(TEXT("legR"))})
			{
				Look(Point(Key)); Step(true);
				PC()->PartLock.Gesture = FVector2D(9., 2.); PC()->PartLock.ObservedVelocity = FVector(5., 2., 0.);
				PC()->PartLock.FlickSamples.Add({FVector2D(4., 0.), 1.f / 60.f});
				const bool Selected = FRobotPartLock::SelectPart(*PC(), Key);
				FRobotPartLock::ApplyAim(*PC(), *Pilot.Get());
				Check(Selected && Locked(Key), FString::Printf(TEXT("direct part action selects the actual visible %s assembly"), *Key.ToString()));
				Check(PC()->PartLock.ObservedVelocity.Equals(FVector(5., 2., 0.)) && PC()->PartLock.Gesture.IsNearlyZero()
					&& PC()->PartLock.FlickSamples.IsEmpty() && PC()->PartLock.SettleSeconds > 0.f,
					TEXT("direct selection keeps the robot's observed lead, clears pending mouse gestures and starts the settle pause"));
			}
			const FName Before = PC()->PartLock.Key;
			Check(!FRobotPartLock::SelectPart(*PC(), TEXT("w_armL")) && PC()->PartLock.Key == Before,
				TEXT("an individual weapon is not a seventh direct-selection target"));
			Step(false);
			Check(!FRobotPartLock::SelectPart(*PC(), TEXT("torso")) && !PC()->PartLock.Active(),
				TEXT("a direct part key cannot acquire a new enemy while inactive"));
		});
		Add(TEXT("14b-direct-selection-obstruction"), [this]
		{
			Acquire(TEXT("torso")); Wall->SetActorEnableCollision(true); Wall->SetActorHiddenInGame(false); Step(true);
			Check(!FRobotPartLock::SelectPart(*PC(), TEXT("armR")) && PC()->PartLock.Key == TEXT("torso"),
				TEXT("direct part selection cannot look through a real wall during grace"));
			Wall->SetActorEnableCollision(false); Wall->SetActorHiddenInGame(true); Step(true);
		});
		Add(TEXT("14c-real-time-gesture-in-slow-motion"), [this]
		{
			Variable(TEXT("rd.PartLock.GesturePixels"), TEXT("-1"));
			// This fixture times gestures from the acquisition itself, so the pause after a
			// selection is taken out of it. Its own timing is covered by the native tests.
			Variable(TEXT("rd.PartLock.Settle"), TEXT("0"));
			for (const int32 Hz : {30, 60, 144})
			{
				Acquire(TEXT("legL"));
				for (int32 I = 0; I < FMath::CeilToInt(.45f * Hz); ++I)
					Step(true, FVector2D(0., -300. / Hz), .1f / Hz, 1.f / Hz);
				Check(Locked(TEXT("cockpit")), FString::Printf(TEXT("%d Hz: 0.1x simulation still accepts leg/core/cabin gestures within 0.45 real seconds"), Hz));
			}
			Variable(TEXT("rd.PartLock.GesturePixels"), TEXT("28"));
			Variable(TEXT("rd.PartLock.Settle"), TEXT("0.2"));
		}, false);
		Add(TEXT("15-destroyed-part"), [this]
		{
			Acquire(TEXT("armL"));
			const auto Before = FRobotPartLockTelemetry::Snapshot(*PC());
			const FRobotPart* P = Enemy->Part(TEXT("armL"));
			if (P) URobotCombatSubsystem::Get(W())->ApplyPartDamage(Enemy.Get(), TEXT("armL"), P->MaxHp * 3.f, Pilot.Get());
			Step(true);
			Check(Enemy->Part(TEXT("armL")) && Enemy->Part(TEXT("armL"))->bDestroyed, TEXT("actual damage destroys the selected arm"));
			Check(!PC()->PartLock.Target.IsValid() && !Pilot->AimTarget.IsSet(), TEXT("destroyed selected part releases tracking and guidance without jumping elsewhere"));
			Check(FRobotPartLockTelemetry::Snapshot(*PC()).PartDestructions == Before.PartDestructions + 1,
				TEXT("real part destruction hook records a selected-part destruction and acquisition-to-destruction timing"));
			Acquire(TEXT("torso"));
			Check(!FRobotPartLock::SelectPart(*PC(), TEXT("armL")) && Locked(TEXT("torso")),
				TEXT("a direct part action cannot select a destroyed arm on an otherwise live enemy"));
		});
		Add(TEXT("16-release-free-aim"), [this]
		{
			Acquire(TEXT("torso")); Check(Locked(TEXT("torso")), TEXT("remaining major part can be acquired after arm loss"));
			const bool bConsumed = Step(false);
			Check(!bConsumed && !PC()->PartLock.Target.IsValid() && !Pilot->AimTarget.IsSet(), TEXT("button release immediately returns free aim and clears guidance"));
		});
		Add(TEXT("17-focus-flush"), [this]
		{
			Acquire(TEXT("torso")); PC()->FlushPressedKeys(); Step(true);
			Check(!PC()->PartLock.Target.IsValid(), TEXT("actual focus-loss key flush cancels lock without accepting a stale held key"));
			Acquire(TEXT("torso")); Check(Locked(TEXT("torso")), TEXT("fresh engine key press recovers after focus-loss flush"));
			Step(false);
		});
		Add(TEXT("18-fast-flick-release"), [this]
		{
			Acquire(TEXT("torso")); Frames(30);
			const FRotator Before = PC()->GetControlRotation();
			const bool bConsumed = Step(true, FVector2D(180.f, 0.f), 1.f / 60.f, 1.f / 60.f);
			Check(!bConsumed && !PC()->PartLock.Target.IsValid() && PC()->PartLock.bNeedsRelease && PC()->PartLock.bFlickReleasedThisUpdate &&
				PC()->PartLock.ReleaseReason == TEXT("mouse_flick"),
				TEXT("fast intense mouse flick releases the lock and yields the complete delta on that frame"));
			Check(FMath::Abs(FMath::FindDeltaAngleDegrees(Before.Yaw, PC()->GetControlRotation().Yaw)) > 20.f,
				TEXT("the ordinary free-look branch turns the camera immediately on the flick frame"));
			Frames(15);
			Check(!PC()->PartLock.Target.IsValid(), TEXT("continuing to hold the activation key after a flick cannot acquire another enemy"));
		});
		Add(TEXT("19-flick-fresh-press"), [this]
		{
			Look(Point(TEXT("torso"))); Frames(15);
			Check(!PC()->PartLock.Target.IsValid(), TEXT("looking back at an enemy still requires a fresh lock press after a flick"));
			Acquire(TEXT("torso"));
			Check(Locked(TEXT("torso")), TEXT("release and a fresh activation press acquires the desired enemy after free look"));
			Line(TEXT("FLICK_FIXTURE slow_gesture_counts_per_s=300 fast_packet_counts=180 fast_packet_real_s=0.016667 same_frame_free_look=1"));
		});
		Add(TEXT("20-always-visible-acquire"), [this]
		{
			FRobotVideo::Get().bPartLockAlways = true;
			Step(false); Look(Point(TEXT("torso"))); Frames(30, false);
			Check(Locked(TEXT("torso")) && !PC()->PartLock.bWasHeld,
				TEXT("Always mode acquires a visible near-crosshair enemy without holding any activation key"));
			Frames(15, false);
			Check(Locked(TEXT("torso")), TEXT("Always mode keeps the selected robot and part stable"));
		});
		Add(TEXT("21-always-flick-quiet-rearm"), [this]
		{
			const bool Consumed = Step(false, FVector2D(180.f, 0.f), 1.f / 60.f, 1.f / 60.f);
			Check(!Consumed && !PC()->PartLock.Active() && PC()->PartLock.bFlickReleasedThisUpdate,
				TEXT("an Always-mode flick immediately releases and explicitly preserves free camera input for the controller"));
			Check(PC()->PartLock.Dismissed.Get() == Enemy.Get(), TEXT("the flick remembers the robot the player let go of"));
			Look(Point(TEXT("torso"))); Step(false);
			Check(!PC()->PartLock.Active(), TEXT("Always mode cannot regrab on the frame after a flick"));
			bool RegrabbedWhileTurning = false;
			for (int32 I = 0; I < 30; ++I)
			{
				Look(Point(TEXT("torso"))); Step(false, FVector2D(5., 0.), 1.f / 60.f, 1.f / 60.f);
				RegrabbedWhileTurning |= PC()->PartLock.Active();
			}
			Check(!RegrabbedWhileTurning, TEXT("an enemy under the crosshair cannot rearm Always while mouse turning continues"));
			Look(Point(TEXT("torso"))); Frames(15, false);
			Check(!PC()->PartLock.Active() && PC()->PartLock.Dismissed.Get() == Enemy.Get(),
				TEXT("a crosshair that stays on the robot it was flicked off does not take it back, even with quiet hands"));
			Look(Point(TEXT("torso")) + FVector(0.f, 3000.f, 0.f)); Step(false);
			Check(!PC()->PartLock.Dismissed.IsValid() && !PC()->PartLock.Active(),
				TEXT("turning the crosshair off the robot ends that, without locking anything"));
			Look(Point(TEXT("torso"))); Frames(15, false);
			Check(Locked(TEXT("torso")), TEXT("the visible enemy is acquired again once the crosshair comes back and the camera settles"));
		});
		Add(TEXT("22-always-wall-loss"), [this]
		{
			Wall->SetActorEnableCollision(true); Wall->SetActorHiddenInGame(false); Frames(30, false);
			Check(!PC()->PartLock.Active() && !Pilot->AimTarget.IsSet(), TEXT("Always mode releases a real occluded enemy without retaining weapon guidance"));
			Wall->SetActorEnableCollision(false); Wall->SetActorHiddenInGame(true); Look(Point(TEXT("torso")));
			Frames(30, false);
			Check(Locked(TEXT("torso")), TEXT("Always mode can acquire the visible enemy again after loss and a quiet rearm"));
		});
		Add(TEXT("23-always-destroyed-part"), [this]
		{
			Look(Point(TEXT("armR")));
			Check(FRobotPartLock::SelectPart(*PC(), TEXT("armR")), TEXT("Always fixture selects its remaining live arm"));
			const FRobotPart* P = Enemy->Part(TEXT("armR"));
			if (P) URobotCombatSubsystem::Get(W())->ApplyPartDamage(Enemy.Get(), TEXT("armR"), P->Hp + .01f, Pilot.Get());
			Step(false);
			Check(!PC()->PartLock.Active() && PC()->PartLock.ReleaseReason == TEXT("part_destroyed"),
				TEXT("destroying the selected part releases Always instead of silently selecting another part"));
			Look(Point(TEXT("torso"))); Frames(30, false);
			Check(Locked(TEXT("torso")) && !FRobotPartLock::SelectPart(*PC(), TEXT("armR")),
				TEXT("automatic rearm can select the surviving core but not its destroyed arm"));
		});
		Add(TEXT("24-directional-target-cycles"), [this]
		{
			auto Spawn = [this](int32 Team, float Y, const TCHAR* Name) -> ARobotPawn*
			{
				FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				auto* Robot = W()->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(), FVector(Stage.X, Stage.Y + Y, 400.f), FRotator::ZeroRotator, P);
				if (!Robot) return nullptr;
				Robot->InitRobot(Team, Enemy->Loadout, FItemStateFn(), Name);
				Robot->Place(Stage + FVector2D(0.f, Y), PI); Robot->SetActorTickEnabled(false);
				Robot->SuperId.Reset(); Robot->bSafe = false;
				if (auto* M = URobotModuleComponent::Of(Robot)) M->SetComponentTickEnabled(false);
				Props.Add(Robot); return Robot;
			};
			ARobotPawn* LeftNear = Spawn(1, -650.f, TEXT("Cycle left near"));
			ARobotPawn* LeftFar = Spawn(1, -1300.f, TEXT("Cycle left far"));
			ARobotPawn* Right = Spawn(1, 1000.f, TEXT("Cycle right"));
			ARobotPawn* Friend = Spawn(0, 450.f, TEXT("Cycle friendly"));
			if (!LeftNear || !LeftFar || !Right || !Friend) { Check(false, TEXT("directional cycle fixtures spawn")); return; }
			Look(Point(TEXT("torso"))); Step(false);
			const int32 Before = PC()->PartLock.TargetSwitches;
			Check(FRobotPartLock::CycleTarget(*PC(), -1) && PC()->PartLock.Target.Get() == LeftNear,
				TEXT("left target chooses the nearest visible enemy on that screen side"));
			Check(FRobotPartLock::CycleTarget(*PC(), -1) && PC()->PartLock.Target.Get() == LeftFar,
				TEXT("a repeated left action progresses farther left"));
			Check(!FRobotPartLock::CycleTarget(*PC(), -1) && PC()->PartLock.Target.Get() == LeftFar,
				TEXT("left at the viewport edge retains the current robot without wrapping"));
			Check(FRobotPartLock::CycleTarget(*PC(), 1) && PC()->PartLock.Target.Get() == LeftNear
				&& FRobotPartLock::CycleTarget(*PC(), 1) && PC()->PartLock.Target.Get() == Enemy.Get(),
				TEXT("right actions retrace the horizontal neighbours in order"));
			Check(FRobotPartLock::CycleTarget(*PC(), 1) && PC()->PartLock.Target.Get() == Right,
				TEXT("a friendly robot between enemies is skipped by target cycling"));
			Check(!FRobotPartLock::CycleTarget(*PC(), 1) && PC()->PartLock.Target.Get() == Right,
				TEXT("right at the viewport edge also has no wrap"));
			Check(PC()->PartLock.Key == TEXT("torso") && PC()->PartLock.TargetSwitches == Before + 5,
				TEXT("robot cycles preserve a visible selected core and count independently from part gestures"));
			FRobotPartLock::ApplyAim(*PC(), *Pilot.Get());
		});
		Add(TEXT("24b-controller-key-routing"), [this]
		{
			TGuardValue<bool> ReviewInput(PC()->bPartLockReviewInput, true);
			int32 RoutingFrame = 0;
			auto RawKey = [this](const FKey& Key, EInputEvent Event)
			{
				Line(FString::Printf(TEXT("ROUTING_KEY key=%s event=%d raw_before=%d pilot_before=%d"),
					*Key.GetFName().ToString(), int32(Event), PC()->IsInputKeyDown(Key), PC()->IsPilotKeyDown(Key)));
				PC()->InputKey(FInputKeyEventArgs(W()->GetGameViewport()->Viewport,
					FInputDeviceId::CreateFromInternalId(0), Key, Event, FPlatformTime::Cycles64()));
			};
			auto LogRouting = [this, &RoutingFrame](const TCHAR* Phase)
			{
				const auto& S = PC()->PartLock;
				Line(FString::Printf(TEXT("ROUTING_FRAME frame=%d phase=%s target=%s part=%s visible=%d held=%d needs_release=%d reason=%s settings=%d paused=%d"),
					RoutingFrame, Phase, S.Target.IsValid() ? *S.Target->RobotName : TEXT("none"), *S.Key.ToString(),
					S.bVisible, S.bWasHeld, S.bNeedsRelease, *S.ReleaseReason.ToString(), PC()->bSettingsOpen, W()->IsPaused()));
				for (int32 I = 0; I < FRobotVideo::BindingCount(); ++I)
				{
					const auto Action = ERobotAimBinding(I); const FKey Key = FRobotVideo::BindingKey(Action);
					if (PC()->IsInputKeyDown(Key) || PC()->WasInputKeyJustPressed(Key))
						Line(FString::Printf(TEXT("ROUTING_INPUT phase=%s action=%s key=%s raw=%d pilot=%d pressed=%d"),
							Phase, *FRobotVideo::BindingName(Action), *Key.GetFName().ToString(), PC()->IsInputKeyDown(Key),
							PC()->IsPilotKeyDown(Key), PC()->WasInputKeyJustPressed(Key)));
				}
			};
			auto Frame = [this, &RoutingFrame, &LogRouting]
			{
				++RoutingFrame; LogRouting(TEXT("before_tick"));
				Camera->SetActorRotation(PC()->GetControlRotation()); Manager()->UpdateCamera(1.f / 60.f);
				// Super::PlayerTick performs TickPlayerInput/ProcessInputStack exactly once.
				// Processing it here too would erase fresh-press edges before our route reads them.
				PC()->PlayerTick(1.f / 60.f);
				Camera->SetActorRotation(PC()->GetControlRotation()); Manager()->UpdateCamera(1.f / 60.f);
				LogRouting(TEXT("after_tick"));
			};
			auto Press = [&RawKey, &Frame](ERobotAimBinding Binding)
			{
				const FKey Key = FRobotVideo::BindingKey(Binding);
				RawKey(Key, IE_Pressed); Frame(); RawKey(Key, IE_Released); Frame();
			};
			// Warm the real controller context before establishing the selection. Its
			// legitimate menu-to-pilot handover resets an old scripted lock once.
			Frame(); FRobotPartLock::Reset(*PC(), TEXT("review-routing"));
			Look(Point(TEXT("torso"))); Frames(30, false);
			Check(Locked(TEXT("torso")), TEXT("controller routing fixture starts from a visible central enemy"));
			Press(ERobotAimBinding::RightTarget);
			ARobotPawn* Right = PC()->PartLock.Target.Get();
			Check(Right && Right != Enemy.Get() && Right->RobotName == TEXT("Cycle right"),
				TEXT("configured next-target InputKey reaches real PlayerTick and selects the right-side enemy"));
			if (Right && Right != Enemy.Get())
			{
				// Arm and leg keys follow the screen. This enemy faces the pilot, so its own right
				// arm and leg are on the left of the screen and answer the left-hand keys.
				const FName Keys[] = {TEXT("cockpit"), TEXT("torso"), TEXT("armR"), TEXT("armL"), TEXT("legR"), TEXT("legL")};
				for (int32 I = 0; I < UE_ARRAY_COUNT(Keys); ++I)
				{
					Press(ERobotAimBinding(int32(ERobotAimBinding::Cockpit) + I));
					Check(PC()->PartLock.Target.Get() == Right && PC()->PartLock.Key == Keys[I] && PC()->PartLock.bVisible,
						FString::Printf(TEXT("configured %s InputKey selects %s on a facing enemy through the real direct-part route"),
							*FRobotVideo::BindingName(ERobotAimBinding(int32(ERobotAimBinding::Cockpit) + I)), *Keys[I].ToString()));
				}
				const FKey Left = FRobotVideo::BindingKey(ERobotAimBinding::LeftTarget);
				RawKey(Left, IE_Pressed); Frame();
				Check(PC()->PartLock.Target.Get() == Enemy.Get(), TEXT("configured previous-target InputKey returns to the central enemy"));
				Frame(); Frame(); Frame();
				Check(PC()->PartLock.Target.Get() == Enemy.Get(), TEXT("a held target key does not cycle repeatedly without another press"));
				RawKey(Left, IE_Released); Frame();
			}
			{
				TGuardValue<bool> HoldMode(FRobotVideo::Get().bPartLockAlways, false);
				Frame(); Look(Point(TEXT("legL")));
				const FKey Activate = FRobotVideo::PartLockKey();
				RawKey(Activate, IE_Pressed); Frame();
				Check(Locked(TEXT("legL")), TEXT("configured activation InputKey acquires through the real Hold-mode controller path"));
				Press(ERobotAimBinding::Cockpit);
				Check(Locked(TEXT("cockpit")), TEXT("a configured direct key also works while the Hold activation key stays down"));
				RawKey(Activate, IE_Released); Frame();
				Check(!PC()->PartLock.Active(), TEXT("releasing the configured activation key clears the real Hold-mode selection"));
			}
			Pilot->Input = FRobotInput();
		}, false);
		Add(TEXT("24c-long-movement-release"), [this]
		{
			TGuardValue<bool> HoldMode(FRobotVideo::Get().bPartLockAlways, false);
			Variable(TEXT("rd.PartLock.SweepSteps"), TEXT("5"));
			Enemy->Place(Stage, PI); Acquire(TEXT("torso")); Frames(30);
			Check(Locked(TEXT("torso")), TEXT("long-movement fixture starts from a settled core lock"));
			const FRotator Before = PC()->GetControlRotation();
			// 480 counts/s is far below the 1200 counts/s flick. Only its length can leave:
			// five 28-count gestures of travel, which the eighteenth packet completes.
			int32 Packets = 0;
			bool bConsumed = true;
			while (Packets < 30 && PC()->PartLock.Active())
			{
				bConsumed = Step(true, FVector2D(8.f, 0.f), 1.f / 60.f, 1.f / 60.f); ++Packets;
			}
			Check(!PC()->PartLock.Active() && PC()->PartLock.ReleaseReason == TEXT("mouse_sweep") && Packets >= 17 && Packets <= 19,
				FString::Printf(TEXT("a long unhurried movement in one direction releases the lock after five gestures of travel (packet %d)"), Packets));
			Check(!bConsumed && PC()->PartLock.bNeedsRelease && PC()->PartLock.bFlickReleasedThisUpdate
				&& FMath::Abs(FMath::FindDeltaAngleDegrees(Before.Yaw, PC()->GetControlRotation().Yaw)) > 2.f,
				TEXT("the releasing movement turns the free camera on that same frame"));
			Look(Point(TEXT("torso"))); Frames(15);
			Check(!PC()->PartLock.Target.IsValid(), TEXT("a held key cannot grab the view back after a long movement"));
			Acquire(TEXT("torso"));
			Check(Locked(TEXT("torso")), TEXT("a fresh press acquires again after a long movement"));
			bool bKept = true;
			for (int32 Gesture = 0; Gesture < 3; ++Gesture)
			{
				Frames(12);
				for (int32 I = 0; I < 5; ++I) { Step(true, FVector2D(0.f, -8.f), 1.f / 60.f, 1.f / 60.f); bKept &= PC()->PartLock.Active(); }
			}
			Check(bKept, TEXT("separate part-switch gestures never add up to a release"));
			Step(false);
			Variable(TEXT("rd.PartLock.SweepSteps"), TEXT("0"));
		}, false);
		Add(TEXT("24d-fallback-keeps-robot"), [this]
		{
			TGuardValue<bool> HoldMode(FRobotVideo::Get().bPartLockAlways, false);
			Variable(TEXT("rd.PartLock.Fallback"), TEXT("1"));
			Enemy->Place(Stage, PI); Acquire(TEXT("legR")); Frames(20);
			Check(Locked(TEXT("legR")), TEXT("fallback fixture starts on a visible leg"));
			// Take the leg out of every visibility trace without destroying it. To the lock it is
			// hidden, as behind low cover, while the rest of the robot stays in view.
			TArray<UStaticMeshComponent*> Hidden;
			if (const FRobotPart* Leg = Enemy->Part(TEXT("legR")))
				for (const auto& Mesh : Leg->Meshes)
					if (IsValid(Mesh) && Mesh->GetCollisionEnabled() != ECollisionEnabled::NoCollision) Hidden.Add(Mesh);
			for (const FArmorTile& Tile : Enemy->Tiles)
				if (Tile.Zone == TEXT("legR") && IsValid(Tile.Mesh) && Tile.Mesh->GetCollisionEnabled() != ECollisionEnabled::NoCollision)
					Hidden.Add(Tile.Mesh);
			for (UStaticMeshComponent* Mesh : Hidden) Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			const int32 Before = PC()->PartLock.Fallbacks;
			Frames(5);
			Check(PC()->PartLock.Target.Get() == Enemy.Get() && PC()->PartLock.Key == TEXT("legR") && !PC()->PartLock.bVisible,
				TEXT("a hidden selected part first waits out the usual grace"));
			Frames(20);
			Check(Locked(TEXT("torso")) && PC()->PartLock.Wanted == TEXT("legR") && PC()->PartLock.Fallbacks == Before + 1,
				TEXT("with the rest of the robot in view the lock moves to the core and remembers the wanted leg"));
			Check(Pilot->AimTarget.Robot.Get() == Enemy.Get() && Pilot->AimTarget.Key == TEXT("torso"),
				TEXT("weapon guidance continues on the fallback part"));
			for (UStaticMeshComponent* Mesh : Hidden) Mesh->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			Frames(6);
			Check(Locked(TEXT("torso")), TEXT("the wanted part must stay in view for a moment before selection returns"));
			Frames(12);
			Check(Locked(TEXT("legR")) && PC()->PartLock.Fallbacks == Before + 1,
				TEXT("selection returns to the wanted part once it is visible again"));
			const FRobotPart* P = Enemy->Part(TEXT("legR"));
			if (P) URobotCombatSubsystem::Get(W())->ApplyPartDamage(Enemy.Get(), TEXT("legR"), P->Hp + .01f, Pilot.Get());
			Step(true);
			Check(P && P->bDestroyed, TEXT("actual damage destroys the selected leg"));
			Check(Locked(TEXT("torso")) && PC()->PartLock.Wanted == TEXT("torso") && Pilot->AimTarget.Key == TEXT("torso"),
				TEXT("a destroyed selected part hands the lock to the core of the same robot at once"));
			// The key stays down so that this step's picture shows the contour on the fallback part.
			Variable(TEXT("rd.PartLock.Fallback"), TEXT("0"));
		});
		Add(TEXT("24e-push-past-edge-release"), [this]
		{
			TGuardValue<bool> HoldMode(FRobotVideo::Get().bPartLockAlways, false);
			// The target-cycle fixtures would sit inside the hold radius once the enemy is let go of.
			for (TActorIterator<ARobotPawn> It(W()); It; ++It)
				if (*It != Pilot.Get() && *It != Enemy.Get()) It->Place(Stage + FVector2D(0.f, 40000.f), PI);
			Variable(TEXT("rd.PartLock.EdgeSteps"), TEXT("2"));
			Enemy->Place(Stage, PI); Acquire(TEXT("torso")); Frames(30);
			Check(Locked(TEXT("torso")), TEXT("edge fixture starts from a settled core lock"));
			// 300 counts/s, a quarter of the flick speed, with the long-movement release off: before
			// the edge rule this slow movement stopped on the cabin for as long as the hand kept going.
			SlowGesture(FVector2D(0.f, -1.f));
			Check(Locked(TEXT("cockpit")), TEXT("a slow upward gesture still steps from core to cabin"));
			SlowGesture(FVector2D(0.f, -1.f));
			Check(Locked(TEXT("cockpit")) && PC()->PartLock.EdgePushes == 1,
				TEXT("one push above the cabin, where there is no part, keeps the lock"));
			const FRotator Before = PC()->GetControlRotation();
			SlowGesture(FVector2D(0.f, -1.f));
			Check(!PC()->PartLock.Active() && PC()->PartLock.ReleaseReason == TEXT("mouse_edge") && PC()->PartLock.bNeedsRelease
				&& PC()->PartLock.Dismissed.Get() == Enemy.Get() && !Pilot->AimTarget.IsSet(),
				TEXT("a second slow push past the edge lets go of the robot"));
			Check(FMath::Abs(FMath::FindDeltaAngleDegrees(Before.Pitch, PC()->GetControlRotation().Pitch)) > 1.f,
				TEXT("the hand movement after letting go turns the free camera"));
			Look(Point(TEXT("torso"))); Frames(15);
			Check(!PC()->PartLock.Active(), TEXT("a held key cannot grab the view back after a push past the edge"));
			Acquire(TEXT("torso"));
			Check(Locked(TEXT("torso")) && !PC()->PartLock.Dismissed.IsValid(),
				TEXT("a fresh press is an explicit request and takes the robot that was let go of"));
			FRobotVideo::Get().PartLockReleaseSensitivity = 2.f;
			Frames(30); SlowGesture(FVector2D(0.f, -1.f));
			Check(Locked(TEXT("cockpit")), TEXT("the highest release sensitivity keeps part switching"));
			SlowGesture(FVector2D(0.f, -1.f));
			Check(!PC()->PartLock.Active() && PC()->PartLock.ReleaseReason == TEXT("mouse_edge"),
				TEXT("at the highest release sensitivity one push past the edge lets go"));
			FRobotVideo::Get().PartLockReleaseSensitivity = 1.f;
			Step(false);
			Variable(TEXT("rd.PartLock.EdgeSteps"), TEXT("0"));
		}, false);
		Add(TEXT("24f-drop-target-exit-and-entry"), [this]
		{
			TGuardValue<bool> AutoMode(FRobotVideo::Get().bPartLockAlways, true);
			Enemy->Place(Stage, PI);
			const FVector Aside = Point(TEXT("torso")) + FVector(0.f, 3000.f, 0.f);
			// The previous step let go of this robot; looking away first ends that.
			Look(Aside); Step(false); Look(Point(TEXT("torso"))); Frames(30, false);
			Check(Locked(TEXT("torso")), TEXT("drop target fixture starts from an automatic core lock"));
			Check(FRobotPartLock::Dismount(*PC()) && !PC()->PartLock.Active() && PC()->PartLock.ReleaseReason == TEXT("dismount")
				&& PC()->PartLock.Dismissed.Get() == Enemy.Get() && !Pilot->AimTarget.IsSet() && !Pilot->Input.bPartLock,
				TEXT("the drop target action lets go of the robot and of weapon guidance"));
			Check(!FRobotPartLock::Dismount(*PC()), TEXT("with nothing locked the drop target action does nothing"));
			Look(Point(TEXT("cockpit"))); Frames(30, false);
			Check(!PC()->PartLock.Active() && PC()->PartLock.Dismissed.Get() == Enemy.Get(),
				TEXT("aiming by hand at another part of the dropped robot does not lock it again"));
			Look(Aside); Step(false);
			Check(!PC()->PartLock.Dismissed.IsValid() && !PC()->PartLock.Active(), TEXT("moving the crosshair off the robot ends the drop"));
			Look(Point(TEXT("torso"))); Frames(15, false);
			Check(Locked(TEXT("torso")), TEXT("bringing the crosshair back onto the robot locks it again"));
			{
				TGuardValue<bool> HoldMode(FRobotVideo::Get().bPartLockAlways, false);
				Acquire(TEXT("torso")); Frames(20);
				Check(Locked(TEXT("torso")), TEXT("held drop fixture starts from a Hold-mode core lock"));
				Check(FRobotPartLock::Dismount(*PC()) && !PC()->PartLock.Active(),
					TEXT("the drop target action also lets go while the hold key stays down"));
				Look(Point(TEXT("torso"))); Frames(30);
				Check(!PC()->PartLock.Active(), TEXT("the held key does not take the dropped robot back while the crosshair stays on it"));
				Look(Aside); Step(true);
				Check(!PC()->PartLock.Dismissed.IsValid(), TEXT("leaving the robot with the key held ends the drop"));
				Look(Point(TEXT("torso"))); Frames(15);
				Check(Locked(TEXT("torso")), TEXT("with the key still held, coming back onto the robot locks it again"));
				Step(false);
			}
		});
		Add(TEXT("25-off-again"), [this]
		{
			Variable(TEXT("rd.PartLock"), TEXT("0"));
			Check(!Step(true) && !PC()->PartLock.Target.IsValid(), TEXT("switching the prototype off restores the baseline after a full sequence"));
		});
	}
	void RestoreAimSettings()
	{
		if (!bHaveAimSettings) return;
		bHaveAimSettings = false;
		auto& Video = FRobotVideo::Get();
		Video.bPartLock = bWasPartLock; Video.bPartLockAlways = bWasAlways;
		Video.PartLockSensitivity = WasPartSensitivity; Video.PartLockKeyName = WasActivationKey;
		Video.PartLockReleaseSensitivity = WasReleaseSensitivity; Video.PartLockRadius = WasLockRadius;
	}
	void Restore()
	{
		for (const auto& S : Variables)
			if (auto* V = IConsoleManager::Get().FindConsoleVariable(*S.Name)) V->Set(*S.Value, ECVF_SetByConsole);
		Variables.Reset();
		if (!bHaveScene) { RestoreAimSettings(); return; }
		bHaveScene = false;
		if (W() && !W()->bIsTearingDown)
		{
			if (PC())
			{
				Key(false);
				FRobotPartLock::Reset(*PC(), TEXT("review-finished"));
				PC()->bInspectionControlsVisible = bWasInspectionControls;
				if (PC()->GetHUD()) PC()->GetHUD()->bShowHUD = bWasHud;
				PC()->SetActorTickEnabled(bWasControllerTick);
			}
			if (G()) { G()->bTestDuel = bWasTest; G()->SetActorTickEnabled(bWasGameTick); G()->EnterMenu(); }
			if (auto* C = URobotCombatSubsystem::Get(W())) C->bFighting = bWasFighting;
			for (const auto& P : Props) if (P.IsValid()) P->Destroy();
			if (Camera.IsValid()) Camera->Destroy();
		}
		RestoreAimSettings();
	}
	bool End()
	{
		if (bFinished) return false;
		bFinished = true;
		if (bCapture) for (const FString& File : Images)
			Check(IFileManager::Get().FileExists(*(Dir / File)), FString::Printf(TEXT("requested image exists: %s"), *File));
		Line(TEXT("UNVERIFIED physical_mouse_feel=1 gamepad_feel=1 FOV_matrix=1 separate_host_client=1"));
		Line(FString::Printf(TEXT("PART_LOCK_REVIEW_COMPLETE passed=%d failed=%d images=%d"), Passed, Failed, Images.Num()));
		Restore();
		if (bQuit) FPlatformMisc::RequestExit(false);
		return false;
	}
	bool Tick()
	{
		if (!W() || W()->bIsTearingDown) { Restore(); return false; }
		const double Now = FPlatformTime::Seconds();
		if (Now - Began > 180.) { Check(false, TEXT("review completes within 180 seconds")); return End(); }
		if (Now < Ready) return true;
#if WITH_EDITOR
		if (GShaderCompilingManager && GShaderCompilingManager->IsCompiling()) return true;
#endif
		if (Index < 0)
		{
			// ExecCmds can be delivered before StartPlay has created the pilot.
			if (!G() || !W()->GetFirstPlayerController()) { Ready = Now + .1; return true; }
			if (!SetUp()) { Check(false, TEXT("review scene and runtime interfaces initialise")); return End(); }
			Plan(); Index = 0; Steps[Index].Run(); Ready = Now + .5; return true;
		}
		if (Index >= Steps.Num()) return End();
		if (!bShotQueued)
		{
			if (bCapture && Steps[Index].bPicture)
			{
				const FString File = Steps[Index].Name + TEXT(".png"); Images.Add(File);
				FScreenshotRequest::RequestScreenshot(Dir / File, false, false);
			}
			bShotQueued = true; Ready = Now + .3; return true;
		}
		++Index; bShotQueued = false;
		if (Index >= Steps.Num()) return End();
		Steps[Index].Run(); Ready = Now + .4; return true;
	}
};

TWeakPtr<FPartLockReview> Active;
void Run(const TArray<FString>& Args, UWorld* World)
{
	if (!World || Active.IsValid()) return;
	FString Profile;
	if (!FParse::Value(FCommandLine::Get(), TEXT("RDProfileDir="), Profile) || Profile.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("PART_LOCK_REVIEW_REJECTED: launch a disposable offline process with -RDProfileDir=<scratch directory>; ordinary player profile is not used"));
		return;
	}
	auto Review = MakeShared<FPartLockReview>(); Active = Review; Review->World = World;
	Review->Controller = Cast<ARobotPlayerController>(World->GetFirstPlayerController());
	Review->bCapture = Args.Contains(TEXT("capture")); Review->bQuit = Args.Contains(TEXT("quit"));
	Review->Began = FPlatformTime::Seconds(); Review->Ready = Review->Began + .5;
	const FString Root = FPaths::ProjectSavedDir() / TEXT("PartLockReview");
	Review->Dir = Root / (FDateTime::UtcNow().ToString(TEXT("%Y%m%d-%H%M%S")) + TEXT("-") + FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8));
	IFileManager::Get().MakeDirectory(*Review->Dir, true);
	FFileHelper::SaveStringToFile(Review->Dir, *(Root / TEXT("latest.txt")));
	Review->Line(TEXT("START actual_runtime=1 actual_collision=1 physical_input=0 online=0 explicit_profile_dir=1"));
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Review](float) { return Review->Tick(); }));
}
FAutoConsoleCommandWithWorldAndArgs Command(TEXT("rd.PartLockReview"),
	TEXT("Scripted real part targeting and rendered evidence; requires disposable -RDProfileDir=. [capture] [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
