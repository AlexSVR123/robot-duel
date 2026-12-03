// rd.ShellReview [capture] [quit]: checks and photographs two things in the engine.
//  1. The spectator's view on the minimap: a six-AI team match watched from the overview, from a followed robot
//     and from the free camera (pictures with the HUD), then a player match, where the outline must not show.
//  2. The sculpted grenades and mortar bombs (RobotShellShapes.h): rounds fired from a real robot seen from its
//     cockpit, then every model held still in the air: a line-up and each one close up, from the side and behind.
// Pictures go to Saved/ShellReview; the log ends with SHELL_REVIEW_COMPLETE.
#include "RobotShellArt.h"
#include "RobotShellShapes.h"
#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotDuelHUD.h"
#include "RobotPawn.h"
#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "RobotModules.h"
#include "RobotCockpit.h"
#include "RobotPlayerController.h"
#include "RobotVideoSettings.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FShellReview
	{
		TWeakObjectPtr<UWorld> W; TWeakObjectPtr<ACameraActor> Cam; TWeakObjectPtr<ARobotPawn> Robot;
		TArray<TWeakObjectPtr<ARobotProjectile>> Rounds;
		TArray<TFunction<double()>> Steps; int32 Next = 0; double Ready = 0.;
		int32 Pass = 0, Fail = 0, Pictures = 0; bool Capture = false, Quit = false, bWasCockpit = false, bWasCustom = false; FString Dir;

		ARobotDuelGameMode* G() const { return W->GetAuthGameMode<ARobotDuelGameMode>(); }
		APlayerController* PC() const { return W->GetFirstPlayerController(); }
		ARobotDuelHUD* H() const { return PC() ? Cast<ARobotDuelHUD>(PC()->GetHUD()) : nullptr; }
		void Check(bool Good, const FString& Text) { Good ? ++Pass : ++Fail; UE_LOG(LogTemp, Display, TEXT("SHELL_REVIEW %s: %s"), Good ? TEXT("PASS") : TEXT("FAIL"), *Text); }
		void Picture(const FString& Name)
		{
			if (!Capture) return;
			FScreenshotRequest::RequestScreenshot(Dir / (Name + TEXT(".png")), false, false);
			++Pictures;
		}
		void Step(double Delay, TFunction<void()> Do) { Steps.Add([Delay, Do]() { Do(); return Delay; }); }

		/** A camera of the review's own; the player controller stops ticking so nothing takes the view back. */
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

		void Freeze()
		{
			for (ARobotPawn* R : G()->Robots)
			{
				if (!R) continue;
				R->Input = FRobotInput();
				if (R != Robot.Get()) if (AController* C = R->GetController()) C->SetActorTickEnabled(false);
				if (URobotModuleComponent* M = URobotModuleComponent::Of(R)) { M->SetComponentTickEnabled(false); for (ARobotDrone* Drone : M->Drones) if (IsValid(Drone)) Drone->Destroy(); }
			}
		}

		// ---------------------------------------------------------------- 1. minimap

		void MinimapSteps()
		{
			Step(6., [this]
			{
				ARobotDuelGameMode* Game = G();
				Game->EnterMenu(); Game->SetMode(ERobotMatchMode::Team3v3Watch); Game->SetMapChoice(3);
				Game->StartMatch(); Game->Countdown = 0.f; Game->Tick(.016f);
				Check(Game->IsWatchMode() && Game->War != nullptr, TEXT("a six-AI team match is running on a map with a minimap"));
			});
			auto Outline = [this](const TCHAR* What)
			{
				const ARobotDuelHUD* Hud = H();
				const bool bShown = Hud && Hud->ReviewMinimapView.Num() == 4;
				FString Pts;
				if (bShown) for (const FVector2D& P : Hud->ReviewMinimapView) Pts += FString::Printf(TEXT(" (%.0f, %.0f)"), P.X, P.Y);
				Check(bShown, FString::Printf(TEXT("%s: the minimap shows the outline of the view%s"), What, *Pts));
				return bShown ? Hud->ReviewMinimapView : TArray<FVector2D>();
			};
			Step(.6, [this, Outline]
			{
				Outline(TEXT("overview camera"));
				Picture(TEXT("01-minimap-overview"));
			});
			Step(2.5, [this] { G()->SetWatchCam(ERobotWatchCam::FollowBlue); });
			Step(.6, [this, Outline]
			{
				Outline(TEXT("following a robot"));
				Picture(TEXT("02-minimap-follow"));
			});
			TSharedRef<TArray<FVector2D>> Before = MakeShared<TArray<FVector2D>>();
			Step(1.5, [this]
			{
				G()->SetWatchCam(ERobotWatchCam::Free);
				if (ACameraActor* Free = G()->FreeInspectionCamera())
					Free->SetActorLocationAndRotation(FVector(-6000.f, -6000.f, 4500.f), FRotator(-38.f, 45.f, 0.f));
			});
			Step(.6, [this, Outline, Before]
			{
				*Before = Outline(TEXT("free camera, looking north-east from the south-west"));
				Picture(TEXT("03-minimap-free"));
			});
			// the screenshot is taken at the end of the frame: move the camera only on a later step
			Step(.6, [this]
			{
				if (ACameraActor* Free = G()->FreeInspectionCamera())
					Free->SetActorLocationAndRotation(FVector(6000.f, 6000.f, 4500.f), FRotator(-38.f, -135.f, 0.f));
			});
			Step(1.2, [this, Outline, Before]
			{
				const TArray<FVector2D> After = Outline(TEXT("free camera, turned round to the opposite corner"));
				auto Mid = [](const TArray<FVector2D>& A) { FVector2D M(0, 0); for (const FVector2D& P : A) M += P; return A.Num() ? M / A.Num() : M; };
				// map +X is up the minimap and map +Y to the right: the view moved from the low-X, low-Y side of the
				// map to the high side, so on the minimap it moved right and up
				const FVector2D D = Mid(After) - Mid(*Before);
				Check(Before->Num() == 4 && After.Num() == 4 && D.X > 0.f && D.Y < 0.f,
					FString::Printf(TEXT("the outline follows the camera across the map (moved %.0f, %.0f px)"), D.X, D.Y));
				Picture(TEXT("04-minimap-free-turned"));
			});
			Step(5., [this]
			{
				ARobotDuelGameMode* Game = G();
				Game->EnterMenu(); Game->SetMode(ERobotMatchMode::Team3v3); Game->SetMapChoice(3);
				Game->StartMatch(); Game->Countdown = 0.f; Game->Tick(.016f);
			});
			Step(.5, [this]
			{
				const ARobotDuelHUD* Hud = H();
				Check(Hud && G()->War && !G()->IsPlayerSpectating() && Hud->ReviewMinimapView.Num() == 0, TEXT("a player in the fight sees no view outline on the minimap"));
				Picture(TEXT("05-minimap-player"));
			});
		}

		// ---------------------------------------------------------------- 2. rounds from the cockpit

		FRobotShot ShotOf(const FRobotWeapon& Wp) const
		{
			FRobotShot S;
			S.Def = Wp.Fit.Def; S.Damage = Wp.Fit.Damage; S.Pen = Wp.Fit.Pen; S.Grade = Wp.Fit.Grade; S.WeaponKey = Wp.PartKey; S.Mk = Wp.Fit.Level + 1;
			return S;
		}

		/** Fires the weapon in Slot from its muzzle along the pilot's view (a little raised), flies the round for Fly
		 *  seconds and holds it there. */
		ARobotProjectile* Fire(const TCHAR* Slot, float Fly, float Raise)
		{
			if (!Robot.IsValid()) return nullptr;
			const FRobotWeapon* Wp = nullptr;
			for (const FRobotWeapon& X : Robot->Weapons) if (X.Fit.Slot == Slot && X.Muzzle) Wp = &X;
			URobotCombatSubsystem* C = URobotCombatSubsystem::Get(W.Get());
			if (!Wp || !C) { Check(false, FString::Printf(TEXT("the %s weapon is fitted"), Slot)); return nullptr; }
			FRotator Aim = PC()->PlayerCameraManager ? PC()->PlayerCameraManager->GetCameraRotation() : Robot->GetActorRotation();
			Aim.Pitch += Raise;
			ARobotProjectile* P = C->SpawnProjectile(Robot.Get(), ShotOf(*Wp), Wp->Muzzle->GetComponentLocation(), Aim.Vector());
			if (!P) { Check(false, FString::Printf(TEXT("the %s weapon fires a round"), Slot)); return nullptr; }
			UE_LOG(LogTemp, Display, TEXT("SHELL_REVIEW fired %s from %s"), *Wp->Fit.Id, Slot);
			for (float T = 0.f; T < Fly && IsValid(P) && !P->IsActorBeingDestroyed(); T += 1.f / 60.f) P->Tick(1.f / 60.f);
			if (!IsValid(P) || P->IsActorBeingDestroyed()) { Check(false, FString::Printf(TEXT("the %s round is still in flight"), Slot)); return nullptr; }
			P->SetActorTickEnabled(false);
			Rounds.Add(P);
			return P;
		}

		void CheckRound(const ARobotProjectile* P, int32 Want, const FString& What)
		{
			if (!P) return;
			int32 Layers = 0; bool bOldBlock = false;
			TArray<UStaticMeshComponent*> Meshes; P->GetComponents(Meshes);
			for (const UStaticMeshComponent* M : Meshes)
			{
				Layers += M->ComponentHasTag(TEXT("RDShellArt")) && M->GetStaticMesh();
				bOldBlock |= M->GetStaticMesh() == FRobotShapes::Cube() && M->IsVisible();
			}
			Check(RobotShellArt::ModelFor(P->Shot.Def, P->Shot.WeaponKey) == Want && Layers >= 4 && !bOldBlock,
				FString::Printf(TEXT("%s wears the sculpted %s (%d layers, old block %s)"), *What, UTF8_TO_TCHAR(RDShell::Name(RDShell::EModel(Want))), Layers, bOldBlock ? TEXT("shown") : TEXT("gone")));
		}

		void CockpitSteps()
		{
			Step(8., [this]
			{
				ARobotDuelGameMode* Game = G();
				const FRobotDuelData& D = URobotDuelDataSubsystem::D(W.Get());
				FRobotLoadout Lo;
				if (const FPresetDef* Preset = D.Presets.FindByPredicate([](const FPresetDef& P) { return P.Loadout.Chassis == TEXT("brawler"); })) Lo = Preset->Loadout;
				Lo.Chassis = TEXT("brawler"); Lo.Modules.Reset(); Lo.Weapons.Reset();
				Lo.Weapons.Add(TEXT("armL"), TEXT("grenade")); Lo.Weapons.Add(TEXT("armR"), TEXT("firebomb")); Lo.Weapons.Add(TEXT("shoulderR"), TEXT("mortar"));
				PC()->SetActorTickEnabled(true);
				if (PC()->GetHUD()) PC()->GetHUD()->bShowHUD = true;
				FRobotVideo::Get().bCockpitView = true;
				Game->EnterMenu(); Game->SetMode(ERobotMatchMode::VsAI); Game->SetMapChoice(0);
				Game->bUseCustomLoadouts = true; Game->PlayerLoadout = Lo; Game->EnemyLoadout = Lo;
				Game->StartMatch();
				Game->Perk.bOpen = false;
				if (ARobotPlayerController* RPC = Cast<ARobotPlayerController>(PC())) RPC->NetPerk.bOpen = false;
				Game->State = ERobotMatchState::Fight; Game->MatchTime = 10.f;
				if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(W.Get())) C->bFighting = false;
				if (Game->Robots.Num() < 2 || !Game->Robots[0] || !Game->Robots[1]) { Check(false, TEXT("the cockpit match has two robots")); return; }
				Robot = Game->Robots[0];
				Robot->Place(FVector2D(-2000.f, 0.f), 0.f);
				Game->Robots[1]->Place(FVector2D(3500.f, 900.f), PI);
				Freeze();
				PC()->SetControlRotation(FRotator(-2.f, 0.f, 0.f));
				PC()->SetViewTarget(Robot.Get());
			});
			Step(.8, [this]
			{
				const URobotCockpitComponent* C = Robot.IsValid() ? Robot->FindComponentByClass<URobotCockpitComponent>() : nullptr;
				Check(C && C->IsEngaged(), TEXT("the pilot is in the cockpit"));
				// the model the fitted launcher's round should wear (the match may refit a slot with a related launcher)
				auto Fired = [this](const TCHAR* Slot, float Fly, float Raise)
				{
					ARobotProjectile* P = Fire(Slot, Fly, Raise);
					if (P) CheckRound(P, RobotShellArt::ModelFor(P->Shot.Def, NAME_None), FString::Printf(TEXT("the round fired from the %s"), Slot));
					return P;
				};
				Fired(TEXT("armL"), 0.07f, 5.f);
				Fired(TEXT("armR"), 0.10f, 3.f);
			});
			Step(.6, [this] { Picture(TEXT("10-cockpit-grenades")); });
			Step(.5, [this]
			{
				for (TWeakObjectPtr<ARobotProjectile>& R : Rounds) if (R.IsValid()) R->Destroy();
				Rounds.Reset();
				if (ARobotProjectile* P = Fire(TEXT("shoulderR"), 0.12f, 3.f)) CheckRound(P, RobotShellArt::ModelFor(P->Shot.Def, NAME_None), TEXT("the bomb fired from the shoulder"));
			});
			Step(.6, [this] { Picture(TEXT("11-cockpit-mortar")); });
			Step(.5, [this]
			{
				// the same rounds seen from beside the robot
				if (!Robot.IsValid()) return;
				const FVector T = Robot->TorsoPos();
				View(T + Robot->GetActorRightVector() * 650.f + Robot->GetActorForwardVector() * 450.f + FVector(0, 0, 120), T + Robot->GetActorForwardVector() * 700.f, 50.f);
			});
			Step(.6, [this] { Picture(TEXT("12-mortar-leaving")); });
		}

		// ---------------------------------------------------------------- 3. every model, held still

		void LineupSteps()
		{
			Step(.5, [this]
			{
				for (TWeakObjectPtr<ARobotProjectile>& R : Rounds) if (R.IsValid()) R->Destroy();
				Rounds.Reset();
				// a neutral display floor: arena cover must not stand between the camera and the rounds
				for (TActorIterator<ARobotArena> It(W.Get()); It; ++It)
				{
					TArray<UStaticMeshComponent*> ArenaMeshes; It->GetComponents(ArenaMeshes);
					for (UStaticMeshComponent* Mesh : ArenaMeshes) { Mesh->SetVisibility(false); Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
				}
				for (ARobotPawn* R : G()->Robots) if (R) R->SetActorHiddenInGame(true);
				AActor* Stage = W->SpawnActor<AActor>();
				UStaticMeshComponent* Floor = NewObject<UStaticMeshComponent>(Stage);
				Stage->SetRootComponent(Floor); Stage->AddInstanceComponent(Floor); Floor->SetStaticMesh(FRobotShapes::Plane());
				Floor->SetMaterial(0, FRobotArt::Surface(Stage, FRobotSurface(FLinearColor(.07f, .085f, .105f), .18f, .62f).Detail(TEXT("Grain"), 5.f, .2f)));
				Floor->RegisterComponent(); Floor->SetWorldLocation(FVector(0, 0, -2)); Floor->SetWorldScale3D(FVector(80, 80, 1));
				for (const TCHAR* Name : { TEXT("r.MotionBlurQuality"), TEXT("r.DepthOfFieldQuality") })
					if (IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Name)) C->Set(0.f, ECVF_SetByConsole);

				// one round of each model in a row along Y, noses toward +X, held where they are
				const FRobotDuelData& D = URobotDuelDataSubsystem::D(W.Get());
				URobotCombatSubsystem* C = URobotCombatSubsystem::Get(W.Get());
				static const TCHAR* Ids[] = { TEXT("grenade"), TEXT("cluster"), TEXT("firebomb"), TEXT("carpet"), TEXT("mortar"), TEXT("heavyMortar"), TEXT("thunder"), TEXT("earthshaker") };
				for (int32 M = 0; M < int32(RDShell::EModel::Count); ++M)
				{
					FRobotShot S;
					if (M < int32(UE_ARRAY_COUNT(Ids))) S.Def = D.Weapons.FindChecked(Ids[M]);
					else if (RDShell::EModel(M) == RDShell::EModel::Barrage) { S.Def.Kind = TEXT("shell"); S.Def.Speed = 48.f; S.Def.Range = 400.f; S.Def.Splash = 6.f; S.Def.Name = TEXT("Barrage"); }
					else { S.Def = D.Weapons.FindChecked(TEXT("cluster")); S.Def.bHasCluster = false; S.Def.Speed = 9.f; S.Def.Range = 18.f; S.WeaponKey = TEXT("cluster_bomblet"); }
					S.Damage = S.Def.Damage; S.bNoMods = true;
					// launcher rounds and the bomblet in one group, the bombs in another 40 m away
					const bool bBomb = M >= int32(RDShell::EModel::Mortar) && M <= int32(RDShell::EModel::Barrage);
					const int32 Slot = bBomb ? M - int32(RDShell::EModel::Mortar) : (RDShell::EModel(M) == RDShell::EModel::Bomblet ? 4 : M);
					const FVector At(0.f, bBomb ? 4000.f - 160.f + Slot * 80.f : -120.f + Slot * 60.f, 160.f);
					ARobotProjectile* P = C ? C->SpawnProjectile(nullptr, S, At, FVector(1.f, 0.f, 0.08f).GetSafeNormal()) : nullptr;
					if (!P) { Check(false, FString::Printf(TEXT("a %s round spawns"), UTF8_TO_TCHAR(RDShell::Name(RDShell::EModel(M))))); Rounds.Add(nullptr); continue; }
					P->SetActorTickEnabled(false);
					P->SetActorLocation(At);
					Rounds.Add(P);
					CheckRound(P, M, FString::Printf(TEXT("the %s round"), UTF8_TO_TCHAR(RDShell::Name(RDShell::EModel(M)))));
				}
				View(FVector(240.f, -260.f, 260.f), FVector(0.f, 0.f, 160.f), 50.f);
			});
			Step(.8, [this] { Picture(TEXT("19-lineup-grenades")); });
			Step(.5, [this] { View(FVector(520.f, 4000.f - 420.f, 380.f), FVector(-20.f, 4000.f, 160.f), 50.f); });
			Step(.8, [this] { Picture(TEXT("20-lineup-bombs")); });
			for (int32 M = 0; M < int32(RDShell::EModel::Count); ++M)
			{
				const FString Name = UTF8_TO_TCHAR(RDShell::Name(RDShell::EModel(M)));
				Step(.7, [this, M]
				{
					const ARobotProjectile* P = Rounds.IsValidIndex(M) ? Rounds[M].Get() : nullptr;
					if (!P) return;
					const RDShell::Shell S = RDShell::Build(RDShell::EModel(M));
					const float L = float(S.Front - S.Back) * 100.f, Mid = float(S.Front + S.Back) * 50.f;
					const FVector C = P->GetActorTransform().TransformPosition(FVector(Mid, 0.f, 0.f));
					View(C + FVector(L * 0.4f, -L * 1.9f, L * 0.55f), C, 40.f);
				});
				Step(.5, [this, M, Name] { Picture(FString::Printf(TEXT("%02d-%s-side"), 21 + M * 2, *Name)); });
				Step(.7, [this, M]
				{
					const ARobotProjectile* P = Rounds.IsValidIndex(M) ? Rounds[M].Get() : nullptr;
					if (!P) return;
					const RDShell::Shell S = RDShell::Build(RDShell::EModel(M));
					const float L = float(S.Front - S.Back) * 100.f, Mid = float(S.Front + S.Back) * 50.f;
					const FVector C = P->GetActorTransform().TransformPosition(FVector(Mid, 0.f, 0.f));
					// from behind and a little above, as the pilot sees a round leaving
					View(C + FVector(-L * 1.9f, L * 0.75f, L * 0.7f), C + FVector(L * 0.05f, 0.f, 0.f), 40.f);
				});
				Step(.5, [this, M, Name] { Picture(FString::Printf(TEXT("%02d-%s-rear"), 22 + M * 2, *Name)); });
			}
		}

		bool Tick()
		{
			if (!W.IsValid() || !G() || !PC()) return false;
			if (FPlatformTime::Seconds() < Ready) return true;
			if (Next >= Steps.Num()) { Finish(); return false; }
			const double Delay = Steps[Next++]();
			Ready = FPlatformTime::Seconds() + Delay;
			return true;
		}

		void Finish()
		{
			for (TWeakObjectPtr<ARobotProjectile>& R : Rounds) if (R.IsValid()) R->Destroy();
			FRobotVideo::Get().bCockpitView = bWasCockpit; // a review does not change the player's saved choice
			if (Cam.IsValid()) Cam->Destroy();
			if (PC()) { PC()->SetActorTickEnabled(true); if (PC()->GetHUD()) PC()->GetHUD()->bShowHUD = true; }
			if (G()) { G()->bUseCustomLoadouts = bWasCustom; G()->EnterMenu(); }
			UE_LOG(LogTemp, Display, TEXT("SHELL_REVIEW_COMPLETE passed=%d failed=%d pictures=%d dir=%s"), Pass, Fail, Pictures, Capture ? *Dir : TEXT("none"));
			if (Quit) FPlatformMisc::RequestExit(false);
		}
	};

	void RunShellReview(const TArray<FString>& Args, UWorld* W)
	{
		if (!W || !W->GetAuthGameMode<ARobotDuelGameMode>() || !W->GetFirstPlayerController()) { UE_LOG(LogTemp, Warning, TEXT("rd.ShellReview needs the game running as the host.")); return; }
		TSharedPtr<FShellReview> T = MakeShared<FShellReview>();
		T->W = W; T->Capture = Args.Contains(TEXT("capture")); T->Quit = Args.Contains(TEXT("quit"));
		T->bWasCockpit = FRobotVideo::Get().bCockpitView; T->bWasCustom = W->GetAuthGameMode<ARobotDuelGameMode>()->bUseCustomLoadouts;
		T->Dir = FPaths::ProjectSavedDir() / TEXT("ShellReview");
		IFileManager::Get().MakeDirectory(*T->Dir, true);
		if (!Args.Contains(TEXT("shells"))) T->MinimapSteps();
		if (!Args.Contains(TEXT("minimap"))) { T->CockpitSteps(); T->LineupSteps(); }
		T->Ready = FPlatformTime::Seconds() + .2;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float) { return T->Tick(); }));
	}
	FAutoConsoleCommandWithWorldAndArgs ShellReviewCommand(TEXT("rd.ShellReview"),
		TEXT("Spectator view outline on the minimap and the sculpted grenades / mortar bombs, checked and photographed in the engine. [capture] [quit] [minimap|shells]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunShellReview));
}
#endif
