// RobotDuel.Fx.MuzzleFlash: the shape of a shot's flash (RobotMuzzleFlash.h) varies, stays short and has no round part.
// rd.MuzzleReview [capture] [quit]: fires every gun in the game data once in front of the camera and checks what its
// muzzle draws (no glowing ball or fat box, torn flame cards or thin rays, short lives, a new shape each shot, smoke
// from powder guns); with "capture" it also seats the player's robot with each of fourteen sets of guns and photographs
// every gun at the moment it fires, from the side, plus a chase view of the right arm, and the Typhoon HMG several
// times and from the front. Pictures go to Saved/MuzzleReview; the log ends with MUZZLE_REVIEW_COMPLETE.
#include "RobotMuzzleFlash.h"
#include "RobotFx.h"
#include "RobotWeaponFx.h"
#include "RobotNiagaraFire.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "RobotPlayerController.h"
#include "RobotProjectile.h" // FRobotShapes
#include "RobotVideoSettings.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "DynamicRHI.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotMuzzleFlashPlanTest, "RobotDuel.Fx.MuzzleFlash", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotMuzzleFlashPlanTest::RunTest(const FString&)
{
	using namespace RobotMuzzleFlash;
	const FVector Dir = FVector(1.f, 0.3f, -0.1f).GetSafeNormal();
	const FVector Rt = FVector::CrossProduct(FVector::UpVector, Dir).GetSafeNormal();
	FRandomStream Rng(5531);
	TArray<FCard> Cards;
	for (const float Kick : { 0.05f, 0.4f, 1.f })
	{
		const FRobotMuzzleFlash F = ForKick(Kick);
		TSet<int32> PetalCounts;
		float MinTongue = BIG_NUMBER, MaxTongue = 0.f, MaxLife = 0.f;
		bool Forward = true, Finite = true, Uneven = false, HasCore = true;
		TArray<FVector> FirstPetals;
		bool NewPattern = false;
		for (int32 Shot = 0; Shot < 200; ++Shot)
		{
			Plan(F, Dir, Rng, Cards);
			int32 Petals = 0; bool Core = false;
			TArray<float> Rolls;
			for (const FCard& C : Cards)
			{
				Finite &= !C.Axis.ContainsNaN() && FMath::IsNearlyEqual(C.Axis.Size(), 1.f, 1e-3f) && C.Length > 0.f && C.Width > 0.f && C.Life > 0.f;
				Forward &= FVector::DotProduct(C.Axis, Dir) > 0.05f;
				MaxLife = FMath::Max(MaxLife, C.Life);
				if (C.Part == 0) { MinTongue = FMath::Min(MinTongue, C.Length); MaxTongue = FMath::Max(MaxTongue, C.Length); }
				Core |= C.Part == 1;
				if (C.Part == 2)
				{
					++Petals;
					const FVector Across = (C.Axis - Dir * FVector::DotProduct(C.Axis, Dir)).GetSafeNormal();
					const FVector Up = FVector::CrossProduct(Dir, Rt);
					Rolls.Add(FMath::Atan2(float(FVector::DotProduct(Across, Up)), float(FVector::DotProduct(Across, Rt))));
					if (Shot == 0) FirstPetals.Add(C.Axis);
					else if (Shot == 1 && FirstPetals.IsValidIndex(Petals - 1)) NewPattern |= !FirstPetals[Petals - 1].Equals(C.Axis, 0.01f);
				}
			}
			HasCore &= Core;
			PetalCounts.Add(Petals);
			if (Rolls.Num() >= 3)
			{
				Rolls.Sort();
				TArray<float> Gaps;
				for (int32 I = 0; I < Rolls.Num(); ++I) Gaps.Add(I + 1 < Rolls.Num() ? Rolls[I + 1] - Rolls[I] : Rolls[0] + 2.f * PI - Rolls[I]);
				float Lo = BIG_NUMBER, Hi = 0.f; for (const float G : Gaps) { Lo = FMath::Min(Lo, G); Hi = FMath::Max(Hi, G); }
				Uneven |= Hi - Lo > 0.05f;
			}
		}
		const FString K = FString::Printf(TEXT("kick %.2f: "), Kick);
		TestTrue(K + TEXT("every card is finite, has a size and a life"), Finite);
		TestTrue(K + TEXT("every tongue and petal leaves forward of the muzzle"), Forward);
		TestTrue(K + TEXT("the flash lasts a frame or a few, never more than 0.15 s"), MaxLife <= 0.15f && MaxLife > 0.f);
		TestTrue(K + TEXT("each shot has a white-hot inner core inside its tongue"), HasCore);
		TestTrue(K + TEXT("the number of petals changes from shot to shot"), PetalCounts.Num() >= 2);
		TestTrue(K + TEXT("some shots flash much weaker than others"), MaxTongue > MinTongue * 1.8f);
		TestTrue(K + TEXT("the petals are never evenly spaced, so the star is never perfect"), Uneven);
		TestTrue(K + TEXT("a second shot throws its petals in new directions"), NewPattern);
	}
	// a muzzle brake throws its jets out to the sides
	FRobotMuzzleFlash Brake = ForKick(0.4f);
	Brake.Ports = { FVector(0.25f, -1.f, 0.f), FVector(0.25f, 1.f, 0.f) }; Brake.PortLength = 0.6f;
	bool Sideways = true; int32 Ports = 0;
	for (int32 Shot = 0; Shot < 50; ++Shot)
	{
		Plan(Brake, Dir, Rng, Cards);
		for (const FCard& C : Cards) if (C.Part == 3) { ++Ports; Sideways &= FMath::Abs(FVector::DotProduct(C.Axis, Rt)) > 0.8f; }
	}
	TestTrue(TEXT("a brake's two ports each throw a jet out to the side every shot"), Ports == 100 && Sideways);
	FRobotMuzzleFlash None; None.Petals = 0;
	Plan(None, Dir, Rng, Cards);
	TestTrue(TEXT("a gun with no petals draws only its tongue and core"), Cards.Num() == 2);
	return true;
}
#endif

#if !UE_BUILD_SHIPPING
namespace
{
	struct FMuzzleSet { const TCHAR* ArmL; const TCHAR* ArmR; const TCHAR* Shoulder; };
	// the guns of the gun review (RobotGunReview.cpp): every family, the tier II/III signature guns among them
	const FMuzzleSet Sets[] = {
		{ TEXT("autocannon"), TEXT("mg"), TEXT("rockets") },
		{ TEXT("scatter"), TEXT("minigun"), TEXT("atgm") },
		{ TEXT("needler"), TEXT("autocannon"), TEXT("mortar") },
		{ TEXT("gauss"), TEXT("railgun"), TEXT("grenade") },
		{ TEXT("plasmaH"), TEXT("laser"), TEXT("rocketStorm") },
		{ TEXT("flamer"), TEXT("arc"), TEXT("swarm") },
		{ TEXT("twinCutter"), TEXT("twinHmg"), TEXT("heavyMortar") },
		{ TEXT("mortar"), TEXT("plasmaL"), TEXT("grenade") },
		{ TEXT("starfall"), TEXT("reaper"), TEXT("doomsday") },
		{ TEXT("sunLance"), TEXT("warhammer"), TEXT("earthshaker") },
		{ TEXT("phoenix"), TEXT("tempest"), TEXT("hydra") },
		{ TEXT("massDriver"), TEXT("typhoon"), TEXT("plasmaRep") },
		{ TEXT("railgun"), TEXT("hmg"), TEXT("rockets") },
		{ TEXT("scatter"), TEXT("gauss"), TEXT("atgm") },
	};
	const TCHAR* const Slots[] = { TEXT("armL"), TEXT("armR"), TEXT("shoulderR") };

	/** One picture: a gun of the set (slot), a view (0 side, 1 chase, 2 front) and a name. */
	struct FShotPlan { int32 Slot, View; FString Name; };

	struct FMuzzleReview
	{
		TWeakObjectPtr<UWorld> W; TWeakObjectPtr<ARobotPawn> Robot; TWeakObjectPtr<ACameraActor> Cam; FTimerHandle Timer;
		bool Capture = false, Quit = false, bWasCockpit = false, bWasCustom = false; int32 WasBlue = 1, WasRed = 1;
		int32 Pass = 0, Fail = 0, Set = -1, Step = 0, Pictures = 0; double Ready = 0., ShaderDeadline = -1.; FString Dir;
		TArray<FShotPlan> Plan;

		ARobotDuelGameMode* G() const { return W->GetAuthGameMode<ARobotDuelGameMode>(); }
		APlayerController* PC() const { return W->GetFirstPlayerController(); }
		void Check(bool Good, const FString& Text) { Good ? ++Pass : ++Fail; UE_LOG(LogTemp, Display, TEXT("MUZZLE_REVIEW %s: %s"), Good ? TEXT("PASS") : TEXT("FAIL"), *Text); }

		// ---- the audit: every gun, fired in the air in front of the camera

		void Audit()
		{
			ARobotFxHost* H = ARobotFxHost::Get(W.Get());
			if (!H || !PC()) { Check(false, TEXT("the review has an effects host and a camera")); return; }
			FVector Eye; FRotator View; PC()->GetPlayerViewPoint(Eye, View);
			const FVector O = Eye + View.Vector() * 1500.f, Along = View.RotateVector(FVector::RightVector);
			const bool bTicked = H->IsActorTickEnabled();
			H->SetActorTickEnabled(false);
			Check(FRobotArt::FlameMaterial() != nullptr, TEXT("the turbulent flame material the flashes are drawn with is there"));
			const FRobotDuelData& D = URobotDuelDataSubsystem::D(W.Get());
			int32 Guns = 0;
			for (const TPair<FString, FWeaponDef>& It : D.Weapons)
			{
				const FWeaponDef& Def = It.Value;
				static const TSet<FString> Kinds = { TEXT("bullet"), TEXT("shell"), TEXT("rail"), TEXT("plasma"), TEXT("beam"), TEXT("rocket"), TEXT("arc") };
				if (!Kinds.Contains(Def.Kind) || Def.bHold) continue; // a flame thrower's jet and a held beam are not flashes
				++Guns;
				const bool bPowder = Def.Kind == TEXT("bullet") || Def.Kind == TEXT("shell") || Def.Kind == TEXT("rocket");
				int32 Balls = 0, Boxes = 0, Cards = 0, Rays = 0, Smoke = 0; float Life = 0.f;
				TArray<uint32> Shapes;
				for (int32 Shot = 0; Shot < 6; ++Shot)
				{
					H->Clear();
					FRobotWeaponFx::ShotLook(W.Get(), Def, O, Along);
					uint32 Hash = 0;
					for (const FRobotParticle& P : H->ReviewParticles())
					{
						const float Big = float(P.Size0.GetMax()), Thin = float(P.Size0.GetMin());
						if (P.Look == ERobotFxLook::Glow && P.Shape == ERobotFxShape::Sphere && Big >= 0.03f) ++Balls; // powder grains are under 2 cm
						if (P.Look == ERobotFxLook::Glow && P.Shape == ERobotFxShape::Cube && Thin > 0.05f) ++Boxes;
						if (P.Look == ERobotFxLook::Flame) { ++Cards; Life = FMath::Max(Life, P.Life); Hash = HashCombine(Hash, GetTypeHash(P.FlameAxis.ToCompactString())); }
						if (P.Look == ERobotFxLook::Glow && P.Shape == ERobotFxShape::Cube && Thin <= 0.05f && P.Gravity == 0.f) { ++Rays; Life = FMath::Max(Life, P.Life); Hash = HashCombine(Hash, GetTypeHash(P.Rot.ToString())); }
						Smoke += P.Look == ERobotFxLook::Smoke;
					}
					Shapes.AddUnique(Hash);
				}
				const FString Tag = FString::Printf(TEXT("%s (%s%s%s)"), *It.Key, *Def.Kind, Def.Fx.IsEmpty() ? TEXT("") : TEXT(", "), *Def.Fx);
				Check(Balls == 0 && Boxes == 0, Tag + FString::Printf(TEXT(": no glowing ball or fat box at the muzzle (%d balls, %d boxes in 6 shots)"), Balls, Boxes));
				if (Def.Fx == TEXT("dragon") && RobotNiagaraFire::Ready()) continue; // its burning tongues are Niagara bursts, not cards this audit can see
				Check(bPowder ? Cards >= 6 * 3 : Cards + Rays >= 6 * 3, Tag + FString::Printf(TEXT(": the flash is torn flame or thin rays (%d flame cards, %d rays in 6 shots)"), Cards, Rays));
				Check(Life > 0.f && Life <= 0.16f, Tag + FString::Printf(TEXT(": the flash is gone within %.3f s"), Life));
				Check(Shapes.Num() >= 5, Tag + FString::Printf(TEXT(": a new shape every shot (%d different in 6)"), Shapes.Num()));
				if (Def.Kind == TEXT("bullet") || Def.Kind == TEXT("shell")) Check(Smoke > 0, Tag + FString::Printf(TEXT(": the powder leaves smoke (%d puffs in 6 shots)"), Smoke));
			}
			H->Clear();
			H->SetActorTickEnabled(bTicked);
			UE_LOG(LogTemp, Display, TEXT("MUZZLE_REVIEW audit: %d guns, passed=%d failed=%d"), Guns, Pass, Fail);
		}

		// ---- the pictures

		void Seat(int32 Index)
		{
			const FMuzzleSet& S = Sets[Index];
			ARobotDuelGameMode* Game = G();
			const FRobotDuelData& D = URobotDuelDataSubsystem::D(W.Get());
			FRobotLoadout Lo;
			if (const FPresetDef* Preset = D.Presets.FindByPredicate([](const FPresetDef& P) { return P.Loadout.Chassis == TEXT("brawler"); })) Lo = Preset->Loadout;
			Lo.Chassis = TEXT("brawler"); Lo.Modules.Reset(); Lo.Weapons.Reset();
			Lo.Weapons.Add(TEXT("armL"), S.ArmL); Lo.Weapons.Add(TEXT("armR"), S.ArmR); Lo.Weapons.Add(TEXT("shoulderR"), S.Shoulder);
			PC()->SetActorTickEnabled(true);
			Game->EnterMenu(); Game->SetMode(ERobotMatchMode::VsAI); Game->SetMapChoice(0);
			Game->bUseCustomLoadouts = true; Game->PlayerLoadout = Lo; Game->EnemyLoadout = Lo;
			Game->BlueFusion = 0; Game->RedFusion = 0; // fusion would trade the right hand gun for a merged one
			Game->StartMatch();
			Game->Perk.bOpen = false;
			if (ARobotPlayerController* RPC = Cast<ARobotPlayerController>(PC())) RPC->NetPerk.bOpen = false;
			Game->State = ERobotMatchState::Fight; Game->MatchTime = 10.f;
			if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(W.Get())) C->bFighting = false;
			Robot = Game->Robots.Num() >= 2 ? Game->Robots[0] : nullptr;
			if (!Robot.IsValid() || !Game->Robots[1]) { Check(false, FString::Printf(TEXT("set %d: the match has two robots"), Index + 1)); Robot = nullptr; return; }
			Robot->Place(FVector2D(-2000.f, 0.f), 0.f);
			Game->Robots[1]->Place(FVector2D(2500.f, 700.f), PI);
			Game->Robots[1]->SetActorHiddenInGame(true);
			for (ARobotPawn* R : Game->Robots)
			{
				R->Input = FRobotInput();
				if (R != Robot.Get()) if (AController* C = R->GetController()) C->SetActorTickEnabled(false);
				if (URobotModuleComponent* M = URobotModuleComponent::Of(R)) { M->SetComponentTickEnabled(false); for (ARobotDrone* Drone : M->Drones) if (IsValid(Drone)) Drone->Destroy(); }
			}
			PC()->SetControlRotation(FRotator(-5.f, 0.f, 0.f));
			// the arena's cover must not stand between the camera and the gun: a dark display floor instead
			for (TActorIterator<ARobotArena> It(W.Get()); It; ++It)
			{
				TArray<UStaticMeshComponent*> Meshes; It->GetComponents(Meshes);
				for (UStaticMeshComponent* Mesh : Meshes) { Mesh->SetVisibility(false); Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
			}
			static TWeakObjectPtr<AActor> Stage;
			if (!Stage.IsValid() || Stage->GetWorld() != W.Get())
			{
				Stage = W->SpawnActor<AActor>(); UStaticMeshComponent* Floor = NewObject<UStaticMeshComponent>(Stage.Get());
				Stage->SetRootComponent(Floor); Stage->AddInstanceComponent(Floor); Floor->SetStaticMesh(FRobotShapes::Plane());
				Floor->SetMaterial(0, FRobotArt::Surface(Stage.Get(), FRobotSurface(FLinearColor(.07f, .085f, .105f), .18f, .62f).Detail(TEXT("Grain"), 5.f, .2f)));
				Floor->RegisterComponent(); Floor->SetWorldLocation(FVector(0, 0, -2)); Floor->SetWorldScale3D(FVector(80, 80, 1));
				for (const TCHAR* Name : { TEXT("r.MotionBlurQuality"), TEXT("r.DepthOfFieldQuality") })
					if (IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Name)) C->Set(0, ECVF_SetByConsole);
			}
			PC()->SetViewTarget(Robot.Get());
			Plan.Reset();
			for (int32 Slot = 0; Slot < 3; ++Slot) Plan.Add({ Slot, 0, FString::Printf(TEXT("%s-side"), Slots[Slot]) });
			Plan.Add({ 1, 1, TEXT("armR-chase") });
			if (FCString::Strcmp(S.ArmR, TEXT("typhoon")) == 0) // the gun the owner saw: more shots of it, and from the front
			{
				for (int32 I = 2; I <= 4; ++I) Plan.Add({ 1, 0, FString::Printf(TEXT("armR-side-%d"), I) });
				Plan.Add({ 1, 2, TEXT("armR-front") });
				Plan.Add({ 1, 2, TEXT("armR-front-2") });
				Plan.Add({ 1, 1, TEXT("armR-chase-2") });
			}
		}

		const FRobotWeapon* Gun(int32 Slot) const
		{
			if (!Robot.IsValid()) return nullptr;
			for (const FRobotWeapon& Wp : Robot->Weapons) if (Wp.Fit.Slot == Slots[Slot] && Wp.Muzzle && Wp.Muzzle->GetAttachParent()) return &Wp;
			return nullptr;
		}

		void View(const FVector& Eye, const FVector& Target, float Fov)
		{
			if (!Cam.IsValid()) Cam = W->SpawnActor<ACameraActor>();
			if (!Cam.IsValid()) return;
			Cam->SetActorLocationAndRotation(Eye, (Target - Eye).Rotation());
			Cam->GetCameraComponent()->SetFieldOfView(Fov);
			Cam->GetCameraComponent()->bConstrainAspectRatio = false;
			PC()->SetActorTickEnabled(false);
			PC()->SetViewTarget(Cam.Get());
			if (PC()->GetHUD()) PC()->GetHUD()->bShowHUD = false;
		}

		bool Frame(const FShotPlan& S)
		{
			const FRobotWeapon* Wp = Gun(S.Slot);
			if (!Wp) return false;
			const FVector O = Wp->ShotOrigin(), Fw = Wp->ShotDirection();
			FVector Rt = FVector::CrossProduct(FVector::UpVector, Fw).GetSafeNormal();
			if (Rt.IsNearlyZero()) Rt = FVector::RightVector;
			const float Out = Wp->Fit.Slot.EndsWith(TEXT("L")) ? -1.f : 1.f; // look from the outside of the robot
			if (S.View == 0) View(O + (Fw * 0.2f + Rt * Out + FVector::UpVector * 0.3f).GetSafeNormal() * 380.f, O + Fw * 55.f, 40.f);
			else if (S.View == 2) View(O + (Fw + Rt * Out * 0.45f + FVector::UpVector * 0.25f).GetSafeNormal() * 420.f, O + Fw * 30.f, 40.f);
			else View(Robot->TorsoPos() - Robot->GetActorForwardVector() * 850.f + Robot->GetActorRightVector() * 260.f + FVector(0, 0, 230.f), O + Fw * 300.f, 55.f);
			return true;
		}

		bool WaitForShaders()
		{
#if WITH_EDITOR
			const double Now = W->GetRealTimeSeconds();
			if (GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0)
			{
				if (ShaderDeadline < 0.) ShaderDeadline = Now + 90.;
				if (Now < ShaderDeadline) { Ready = Now + .25; return true; }
			}
			if (ShaderDeadline >= 0.) { ShaderDeadline = -1.; Ready = Now + 1.; return true; }
#endif
			return false;
		}

		/** Per picture: 0 frame the gun and let the camera settle; 1 freeze the effects, fire, photograph; 2 let them run again. */
		void Tick()
		{
			if (!W.IsValid() || !G() || !PC() || W->GetRealTimeSeconds() < Ready) return;
			const double Now = W->GetRealTimeSeconds();
			ARobotFxHost* H = ARobotFxHost::Get(W.Get());
			const int32 Index = Step / 3, Part = Step % 3;
			if (Set < 0 || Index >= Plan.Num())
			{
				if (++Set >= int32(UE_ARRAY_COUNT(Sets))) { Finish(); return; }
				Seat(Set); Step = 0;
				Ready = Now + (Robot.IsValid() ? 2.5 : .2);
				if (!Robot.IsValid()) Plan.Reset();
				return;
			}
			const FShotPlan& S = Plan[Index];
			const FRobotWeapon* Wp = Gun(S.Slot);
			if (!Wp || !H) { Check(false, FString::Printf(TEXT("set %d: %s has a gun with a muzzle"), Set + 1, Slots[S.Slot])); Step = (Index + 1) * 3; return; }
			if (Part == 0)
			{
				H->SetActorTickEnabled(true); Frame(S);
				// a warm-up shot: the flame and ray materials compile their shaders for this view before the picture waits on them
				FRobotWeaponFx::ShotLook(Robot.Get(), Wp->Fit.Def, Wp->ShotOrigin(), Wp->ShotDirection());
				++Step; Ready = Now + 1.2; return;
			}
			if (Part == 1)
			{
				if (WaitForShaders()) return;
				H->Clear();
				H->SetActorTickEnabled(false); // the flash stays as it was drawn for the picture
				FRobotWeaponFx::ShotLook(Robot.Get(), Wp->Fit.Def, Wp->ShotOrigin(), Wp->ShotDirection());
				FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("%02d-%s-%s.png"), Set + 1, *Wp->Fit.Id, *S.Name), false, false);
				++Pictures; ++Step; Ready = Now + .4;
				return;
			}
			H->SetActorTickEnabled(true); ++Step; Ready = Now + .3;
		}

		void Finish()
		{
			W->GetTimerManager().ClearTimer(Timer);
			if (ARobotFxHost* H = ARobotFxHost::Get(W.Get())) H->SetActorTickEnabled(true);
			FRobotVideo::Get().bCockpitView = bWasCockpit;
			if (Cam.IsValid()) Cam->Destroy();
			if (PC()) { PC()->SetActorTickEnabled(true); if (PC()->GetHUD()) PC()->GetHUD()->bShowHUD = true; }
			if (G() && Capture) { G()->bUseCustomLoadouts = bWasCustom; G()->BlueFusion = WasBlue; G()->RedFusion = WasRed; G()->EnterMenu(); }
			UE_LOG(LogTemp, Display, TEXT("MUZZLE_REVIEW_COMPLETE passed=%d failed=%d pictures=%d dir=%s"), Pass, Fail, Pictures, Capture ? *Dir : TEXT("none"));
			if (Quit) FPlatformMisc::RequestExit(false);
		}
	};
	TSharedPtr<FMuzzleReview> ActiveMuzzleReview;

	void RunMuzzleReview(const TArray<FString>& Args, UWorld* W)
	{
		if (!W || !W->GetAuthGameMode<ARobotDuelGameMode>() || !W->GetFirstPlayerController()) { UE_LOG(LogTemp, Warning, TEXT("rd.MuzzleReview needs the game running as the host.")); return; }
		TSharedPtr<FMuzzleReview> T = MakeShared<FMuzzleReview>();
		T->W = W; T->Capture = Args.Contains(TEXT("capture")); T->Quit = Args.Contains(TEXT("quit"));
		ARobotDuelGameMode* Game = W->GetAuthGameMode<ARobotDuelGameMode>();
		T->bWasCockpit = FRobotVideo::Get().bCockpitView; T->bWasCustom = Game->bUseCustomLoadouts; T->WasBlue = Game->BlueFusion; T->WasRed = Game->RedFusion;
		FIntPoint Res(0, 0);
		if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport) Res = GEngine->GameViewport->Viewport->GetSizeXY();
		UE_LOG(LogTemp, Display, TEXT("MUZZLE_REVIEW render: %s, %dx%d"), GDynamicRHI ? GDynamicRHI->GetName() : TEXT("?"), Res.X, Res.Y);
		T->Audit();
		if (!T->Capture) { T->Finish(); return; }
		FRobotVideo::Get().bCockpitView = false; // the pictures are taken from outside the robot
		T->Dir = FPaths::ProjectSavedDir() / TEXT("MuzzleReview");
		IFileManager::Get().MakeDirectory(*T->Dir, true);
		ActiveMuzzleReview = T;
		W->GetTimerManager().SetTimer(T->Timer, [T] { T->Tick(); }, .055f, true);
	}
	FAutoConsoleCommandWithWorldAndArgs MuzzleReviewCommand(TEXT("rd.MuzzleReview"), TEXT("Check every gun's muzzle flash (no glowing balls, short, new each shot) and optionally photograph them firing. [capture] [quit]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunMuzzleReview));
}
#endif
