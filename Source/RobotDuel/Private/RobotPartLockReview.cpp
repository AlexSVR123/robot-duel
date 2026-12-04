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
			EKeys::T, bDown ? IE_Pressed : IE_Released, FPlatformTime::Cycles64()));
		PC()->PlayerInput->ProcessInputStack(TArray<UInputComponent*>(), 1.f / 60.f, W()->IsPaused());
	}
	/** The real pilot path: ordinary camera ray, runtime lock update, runtime aim override, actual pawn pose. */
	bool Step(bool bHeld, FVector2D Gesture = FVector2D::ZeroVector, float Dt = 1.f / 60.f, float RealInputDt = -1.f)
	{
		Key(bHeld);
		Camera->SetActorRotation(PC()->GetControlRotation()); Manager()->UpdateCamera(Dt);
		PC()->CrosshairRobot.Reset(); PC()->AimLabel.Reset(); PC()->bAimOnEnemy = false;
		Pilot->AimTarget = FRobotAimTarget(); Pilot->Input = FRobotInput();
		const bool bConsumed = FRobotPartLock::Update(*PC(), Dt, Gesture, PC()->IsPilotKeyDown(EKeys::T), RealInputDt);
		if (!bConsumed && !Gesture.IsNearlyZero())
		{
			// The same ordinary look branch used by PlayerTick: Update returning false
			// leaves the complete original delta available on this very frame.
			FRotator Rotation = PC()->GetControlRotation();
			const float LookScale = PC()->MouseSensitivity * 10.f * FRobotAimZoom::MouseScale(*PC());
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
			Variable(TEXT("rd.PartLock.AcquireRadius"), TEXT("0.22"));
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
			Check(PC()->IsPilotKeyDown(EKeys::T), TEXT("default T binding reads a scripted press through the actual engine key state"));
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
			Acquire(TEXT("armL")); Check(Locked(TEXT("armL")), TEXT("release and a fresh press can acquire again"));
		});
		Add(TEXT("14-runtime-shot-attribution"), [this] { TelemetryShots(); });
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
			Check(!bConsumed && !PC()->PartLock.Target.IsValid() && PC()->PartLock.bNeedsRelease &&
				PC()->PartLock.ReleaseReason == TEXT("mouse_flick"),
				TEXT("fast intense mouse flick releases the lock and yields the complete delta on that frame"));
			Check(FMath::Abs(FMath::FindDeltaAngleDegrees(Before.Yaw, PC()->GetControlRotation().Yaw)) > 20.f,
				TEXT("the ordinary free-look branch turns the camera immediately on the flick frame"));
			Frames(15);
			Check(!PC()->PartLock.Target.IsValid(), TEXT("continuing to hold T after a flick cannot acquire another enemy"));
		});
		Add(TEXT("19-flick-fresh-press"), [this]
		{
			Look(Point(TEXT("torso"))); Frames(15);
			Check(!PC()->PartLock.Target.IsValid(), TEXT("looking back at an enemy still requires a fresh lock press after a flick"));
			Acquire(TEXT("torso"));
			Check(Locked(TEXT("torso")), TEXT("release and a fresh T press acquires the desired enemy after free look"));
			Line(TEXT("FLICK_FIXTURE slow_gesture_counts_per_s=300 fast_packet_counts=180 fast_packet_real_s=0.016667 same_frame_free_look=1"));
		});
		Add(TEXT("20-off-again"), [this]
		{
			Variable(TEXT("rd.PartLock"), TEXT("0"));
			Check(!Step(true) && !PC()->PartLock.Target.IsValid(), TEXT("switching the prototype off restores the baseline after a full sequence"));
		});
	}
	void Restore()
	{
		for (const auto& S : Variables)
			if (auto* V = IConsoleManager::Get().FindConsoleVariable(*S.Name)) V->Set(*S.Value, ECVF_SetByConsole);
		Variables.Reset();
		if (!bHaveScene) return;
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
