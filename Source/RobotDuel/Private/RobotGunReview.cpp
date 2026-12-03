// rd.GunReview [capture] [quit]: puts the player's robot in a real match carrying each of fourteen sets of sculpted
// guns (RobotGunArt.cpp), checks what the game needs of them (the gun under review on every mount, shared meshes, hit
// boxes, the model ending at the muzzle) and, with "capture", photographs each set in the engine: the pilot's view
// from the cockpit, the right arm's gun from about 1.5 m, the view along it over the arm, and the whole robot.
// Pictures go to Saved/GunReview; the log ends with GUN_REVIEW_COMPLETE.
#include "RobotGunShapes.h"
#include "RobotDuelGameMode.h"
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
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "PhysicsEngine/BodySetup.h"
#include "TimerManager.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FGunSet { const TCHAR* Chassis; const TCHAR* ArmL; const TCHAR* ArmR; const TCHAR* Shoulder; };
	// left arm, right arm (the one photographed close up), right shoulder
	const FGunSet GunSets[] = {
		{ TEXT("brawler"), TEXT("autocannon"), TEXT("mg"), TEXT("rockets") },
		{ TEXT("brawler"), TEXT("scatter"), TEXT("minigun"), TEXT("atgm") },
		{ TEXT("brawler"), TEXT("needler"), TEXT("autocannon"), TEXT("mortar") },
		{ TEXT("brawler"), TEXT("gauss"), TEXT("railgun"), TEXT("grenade") },
		{ TEXT("brawler"), TEXT("plasmaH"), TEXT("laser"), TEXT("rocketStorm") },
		{ TEXT("brawler"), TEXT("flamer"), TEXT("arc"), TEXT("swarm") },
		{ TEXT("brawler"), TEXT("twinCutter"), TEXT("twinHmg"), TEXT("heavyMortar") },
		{ TEXT("brawler"), TEXT("mortar"), TEXT("plasmaL"), TEXT("grenade") },
		{ TEXT("brawler"), TEXT("starfall"), TEXT("reaper"), TEXT("doomsday") },
		{ TEXT("brawler"), TEXT("sunLance"), TEXT("warhammer"), TEXT("earthshaker") },
		{ TEXT("brawler"), TEXT("phoenix"), TEXT("tempest"), TEXT("hydra") },
		{ TEXT("brawler"), TEXT("massDriver"), TEXT("typhoon"), TEXT("plasmaRep") },
		{ TEXT("corvid"), TEXT("railgun"), TEXT("hmg"), TEXT("rockets") },
		{ TEXT("anvil"), TEXT("scatter"), TEXT("gauss"), TEXT("atgm") },
	};

	struct FGunReview
	{
		TWeakObjectPtr<UWorld> W; TWeakObjectPtr<ARobotPawn> Robot; TWeakObjectPtr<ACameraActor> Cam; FTimerHandle Timer;
		int32 Set = -1, Shot = 0, Pass = 0, Fail = 0; bool Capture = false, Quit = false, bWasCockpit = false, bWasCustom = false; double Ready = 0.; FString Dir;

		ARobotDuelGameMode* G() const { return W->GetAuthGameMode<ARobotDuelGameMode>(); }
		APlayerController* PC() const { return W->GetFirstPlayerController(); }
		void Check(bool Good, const FString& Text) { Good ? ++Pass : ++Fail; UE_LOG(LogTemp, Display, TEXT("GUN_REVIEW %s: %s"), Good ? TEXT("PASS") : TEXT("FAIL"), *Text); }

		/** A free camera of the review's own; the player controller stops ticking so nothing takes the view back. */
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
			if (G()->Robots.Num() > 1 && G()->Robots[1]) G()->Robots[1]->SetActorHiddenInGame(true);
		}

		const FRobotWeapon* Gun(const TCHAR* Slot) const
		{
			if (!Robot.IsValid()) return nullptr;
			for (const FRobotWeapon& Wp : Robot->Weapons) if (Wp.Fit.Slot == Slot && Wp.Muzzle && Wp.Muzzle->GetAttachParent()) return &Wp;
			return nullptr;
		}

		/** A player-against-AI match with set Index (the player's robot is never upgraded by the AI's fusion perks), the
		 *  pilot in the cockpit, the other robot standing 45 m ahead; then the checks on the guns. */
		void Seat(int32 Index)
		{
			const FGunSet& S = GunSets[Index];
			ARobotDuelGameMode* Game = G();
			const FRobotDuelData& D = URobotDuelDataSubsystem::D(W.Get());
			FRobotLoadout Lo;
			if (const FPresetDef* Preset = D.Presets.FindByPredicate([&S](const FPresetDef& P) { return P.Loadout.Chassis == S.Chassis; })) Lo = Preset->Loadout;
			Lo.Chassis = S.Chassis;
			Lo.Modules.Reset();
			Lo.Weapons.Reset();
			Lo.Weapons.Add(TEXT("armL"), S.ArmL); Lo.Weapons.Add(TEXT("armR"), S.ArmR); Lo.Weapons.Add(TEXT("shoulderR"), S.Shoulder);
			PC()->SetActorTickEnabled(true);
			if (PC()->GetHUD()) PC()->GetHUD()->bShowHUD = true;
			Game->EnterMenu(); Game->SetMode(ERobotMatchMode::VsAI); Game->SetMapChoice(0);
			Game->bUseCustomLoadouts = true; Game->PlayerLoadout = Lo; Game->EnemyLoadout = Lo;
			Game->StartMatch();
			Game->Perk.bOpen = false;
			if (ARobotPlayerController* RPC = Cast<ARobotPlayerController>(PC())) RPC->NetPerk.bOpen = false;
			Game->State = ERobotMatchState::Fight; Game->MatchTime = 10.f;
			if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(W.Get())) C->bFighting = false;
			if (Game->Robots.Num() < 2 || !Game->Robots[0] || !Game->Robots[1]) { Check(false, FString::Printf(TEXT("set %d: the match has two robots"), Index)); Robot = nullptr; return; }
			Robot = Game->Robots[0];
			Robot->Place(FVector2D(-2000.f, 0.f), 0.f);
			Game->Robots[1]->Place(FVector2D(2500.f, 700.f), PI);
			Game->Robots[1]->SetActorHiddenInGame(false);
			for (ARobotPawn* R : Game->Robots)
			{
				R->Input = FRobotInput();
				if (R != Robot.Get()) if (AController* C = R->GetController()) C->SetActorTickEnabled(false);
				if (URobotModuleComponent* M = URobotModuleComponent::Of(R)) { M->SetComponentTickEnabled(false); for (ARobotDrone* Drone : M->Drones) if (IsValid(Drone)) Drone->Destroy(); }
			}
			PC()->SetControlRotation(FRotator(-5.f, 0.f, 0.f));
			// a neutral display floor: arena cover must not stand between the camera and the gun
			for (TActorIterator<ARobotArena> It(W.Get()); It; ++It)
			{
				TArray<UStaticMeshComponent*> ArenaMeshes; It->GetComponents(ArenaMeshes);
				for (UStaticMeshComponent* Mesh : ArenaMeshes) { Mesh->SetVisibility(false); Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
			}
			static TWeakObjectPtr<AActor> Stage;
			if (!Stage.IsValid() || Stage->GetWorld() != W.Get())
			{
				Stage = W->SpawnActor<AActor>(); UStaticMeshComponent* Floor = NewObject<UStaticMeshComponent>(Stage.Get());
				Stage->SetRootComponent(Floor); Stage->AddInstanceComponent(Floor); Floor->SetStaticMesh(FRobotShapes::Plane());
				Floor->SetMaterial(0, FRobotArt::Surface(Stage.Get(), FRobotSurface(FLinearColor(.07f, .085f, .105f), .18f, .62f).Detail(TEXT("Grain"), 5.f, .2f)));
				Floor->RegisterComponent(); Floor->SetWorldLocation(FVector(0, 0, -2)); Floor->SetWorldScale3D(FVector(80, 80, 1));
				for (const TCHAR* Name : { TEXT("r.ScreenPercentage"), TEXT("r.MotionBlurQuality"), TEXT("r.DepthOfFieldQuality") })
					if (IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Name)) C->Set(FString(Name) == TEXT("r.ScreenPercentage") ? 100.f : 0.f, ECVF_SetByConsole);
			}
			PC()->SetViewTarget(Robot.Get());

			// ---- what the game needs of the guns
			const FString Tag = FString::Printf(TEXT("set %d (%s: %s, %s, %s)"), Index + 1, S.Chassis, S.ArmL, S.ArmR, S.Shoulder);
			Check(Robot->Weapons.Num() == 3, Tag + FString::Printf(TEXT(": all three mounts carry a weapon (%d)"), Robot->Weapons.Num()));
			for (const FRobotWeapon& Wp : Robot->Weapons)
			{
				const TCHAR* Want = Wp.Fit.Slot == TEXT("armL") ? S.ArmL : Wp.Fit.Slot == TEXT("armR") ? S.ArmR : S.Shoulder;
				Check(Wp.Fit.Id == Want, Tag + FString::Printf(TEXT(": the %s carries the gun under review (%s)"), *Wp.Fit.Slot, *Wp.Fit.Id));
			}
			TArray<UStaticMeshComponent*> Meshes; Robot->GetComponents(Meshes);
			int32 Art = 0, Barrels = 0, Solid = 0, Old = 0; TSet<UStaticMesh*> Mine;
			for (UStaticMeshComponent* M : Meshes)
			{
				if (M->GetStaticMesh() && M->GetStaticMesh()->GetName().StartsWith(TEXT("SM_BastionGun"))) ++Old;
				if (!M->ComponentHasTag(TEXT("RDGunArt"))) continue;
				++Art; Mine.Add(M->GetStaticMesh());
				Barrels += M->ComponentHasTag(TEXT("RDGunBarrel"));
				Solid += M->GetCollisionEnabled() != ECollisionEnabled::NoCollision && M->GetStaticMesh()->GetBodySetup() && M->GetStaticMesh()->GetBodySetup()->AggGeom.BoxElems.Num() > 0;
			}
			Check(Art >= 15 && Old == 0, Tag + FString::Printf(TEXT(": every gun is a sculpted model in material layers (%d layer meshes, %d imported gun meshes)"), Art, Old));
			Check(Barrels >= 3 && Solid >= 3, Tag + FString::Printf(TEXT(": each gun has a barrel that can heat and boxes that can be hit (%d barrels, %d solid layers)"), Barrels, Solid));
			bool bSameGuns = Game->Robots[1]->Weapons.Num() == Robot->Weapons.Num();
			for (int32 I = 0; bSameGuns && I < Robot->Weapons.Num(); ++I) bSameGuns &= Game->Robots[1]->Weapons[I].Fit.Id == Robot->Weapons[I].Fit.Id;
			if (bSameGuns)
			{
				TArray<UStaticMeshComponent*> Other; Game->Robots[1]->GetComponents(Other);
				bool bShared = true; for (UStaticMeshComponent* M : Other) if (M->ComponentHasTag(TEXT("RDGunArt"))) bShared &= Mine.Contains(M->GetStaticMesh());
				Check(bShared, Tag + TEXT(": the second robot reuses the same gun meshes"));
			}
			for (const FRobotWeapon& Wp : Robot->Weapons)
			{
				if (!Wp.Muzzle || !Wp.Muzzle->GetAttachParent()) { Check(false, Tag + TEXT(": a weapon has no muzzle")); continue; }
				// the muzzle pivot sits 5 cm past the family's Front, times the mount's scale; the sculpted model ends at Front
				const USceneComponent* Mount = Wp.Muzzle->GetAttachParent();
				const double Front = RDGun::Front(TCHAR_TO_UTF8(*Wp.Fit.Def.Kind));
				const double MuzzleX = Wp.Muzzle->GetRelativeLocation().X;
				double End = 0.; bool bAny = false;
				for (UStaticMeshComponent* M : Meshes)
				{
					if (!M->ComponentHasTag(TEXT("RDGunArt")) || !M->IsAttachedTo(Mount) || !M->GetStaticMesh()) continue;
					const FBox B = M->GetStaticMesh()->GetBoundingBox();
					const FTransform ToMount = M->GetComponentTransform().GetRelativeTransform(Mount->GetComponentTransform());
					End = FMath::Max(End, double(B.TransformBy(ToMount).Max.X));
					bAny = true;
				}
				Check(bAny && MuzzleX > 0. && FMath::Abs(End / MuzzleX - Front / (Front + 0.05)) < 0.02,
					Tag + FString::Printf(TEXT(": %s ends at its muzzle (model %.1f cm, muzzle pivot %.1f cm)"), *Wp.Fit.Id, End, MuzzleX));
			}
		}

		/** 1 the right arm's gun from about 1.5 m, 2 along it from over the arm, 3 the whole robot. */
		void Frame(int32 Which)
		{
			const FRobotWeapon* Wp = Gun(TEXT("armR"));
			if (!Wp || !Robot.IsValid()) return;
			const USceneComponent* Mount = Wp->Muzzle->GetAttachParent();
			const FVector M = Mount->GetComponentLocation(), Fw = Mount->GetForwardVector(), Rt = Mount->GetRightVector(), Up = Mount->GetUpVector();
			const float Len = float(FVector::Dist(Wp->Muzzle->GetComponentLocation(), M));
			if (Which == 1) View(M + Fw * (Len * 0.5f + 105.f) + Rt * 150.f + Up * 60.f, M + Fw * Len * 0.47f - Up * 4.f, 42.f);
			else if (Which == 2) View(M - Fw * 70.f + Rt * 95.f + Up * 55.f, M + Fw * Len * 0.75f, 55.f);
			else View(Robot->TorsoPos() - FVector(0, 0, 85) + Robot->GetActorForwardVector() * 950.f + Robot->GetActorRightVector() * 700.f + FVector(0, 0, 260), Robot->TorsoPos() - FVector(0, 0, 85), 43.f);
		}

		void Picture(const TCHAR* Name)
		{
			const FGunSet& S = GunSets[Set];
			FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("%02d-%s-%s-%s.png"), Set + 1, S.Chassis, S.ArmR, Name), false, false);
		}

		void Step()
		{
			if (!W.IsValid() || !G() || !PC() || W->GetRealTimeSeconds() < Ready) return;
			static const TCHAR* Names[] = { TEXT("cockpit"), TEXT("close"), TEXT("over-arm"), TEXT("robot") };
			if (Shot == 0)
			{
				if (++Set >= int32(UE_ARRAY_COUNT(GunSets))) { Finish(); return; }
				Seat(Set);
				if (!Capture || !Robot.IsValid()) { Ready = W->GetRealTimeSeconds() + .3; return; }
				Shot = 1; Ready = W->GetRealTimeSeconds() + (Set == 0 ? 8. : 2.5); // the cockpit takes the view once the camera has settled on the robot
				return;
			}
			// odd: take the picture; even: move to the next view
			const int32 Which = (Shot - 1) / 2;
			if (Shot % 2 == 1)
			{
				if (Which == 0)
				{
					const URobotCockpitComponent* C = Robot.IsValid() ? Robot->FindComponentByClass<URobotCockpitComponent>() : nullptr;
					Check(C && C->IsEngaged(), FString::Printf(TEXT("set %d: the first picture is taken from the cockpit"), Set + 1));
				}
				Picture(Names[Which]);
				++Shot; Ready = W->GetRealTimeSeconds() + .5;
				return;
			}
			if (Which + 1 >= int32(UE_ARRAY_COUNT(Names))) { Shot = 0; Ready = W->GetRealTimeSeconds() + .1; return; }
			Frame(Which + 1); ++Shot; Ready = W->GetRealTimeSeconds() + 1.2;
		}

		void Finish()
		{
			W->GetTimerManager().ClearTimer(Timer);
			FRobotVideo::Get().bCockpitView = bWasCockpit; // a review does not change the player's saved choice
			if (Cam.IsValid()) Cam->Destroy();
			if (PC()) { PC()->SetActorTickEnabled(true); if (PC()->GetHUD()) PC()->GetHUD()->bShowHUD = true; }
			if (G()) { G()->bUseCustomLoadouts = bWasCustom; G()->EnterMenu(); }
			UE_LOG(LogTemp, Display, TEXT("GUN_REVIEW_COMPLETE passed=%d failed=%d pictures=%s"), Pass, Fail, Capture ? *Dir : TEXT("none"));
			if (Quit) FPlatformMisc::RequestExit(false);
		}
	};
	TSharedPtr<FGunReview> ActiveGunReview;

	void RunGunReview(const TArray<FString>& Args, UWorld* W)
	{
		if (!W || !W->GetAuthGameMode<ARobotDuelGameMode>() || !W->GetFirstPlayerController()) { UE_LOG(LogTemp, Warning, TEXT("rd.GunReview needs the game running as the host.")); return; }
		TSharedPtr<FGunReview> T = MakeShared<FGunReview>();
		T->W = W; T->Capture = Args.Contains(TEXT("capture")); T->Quit = Args.Contains(TEXT("quit"));
		T->bWasCockpit = FRobotVideo::Get().bCockpitView; T->bWasCustom = W->GetAuthGameMode<ARobotDuelGameMode>()->bUseCustomLoadouts;
		FRobotVideo::Get().bCockpitView = true;
		T->Dir = FPaths::ProjectSavedDir() / TEXT("GunReview");
		IFileManager::Get().MakeDirectory(*T->Dir, true);
		ActiveGunReview = T;
		W->GetTimerManager().SetTimer(T->Timer, [T] { T->Step(); }, .055f, true);
	}
	FAutoConsoleCommandWithWorldAndArgs GunReviewCommand(TEXT("rd.GunReview"), TEXT("Build robots with every family of sculpted gun, check them and photograph them in the engine. [capture] [quit]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunGunReview));
}
#endif
