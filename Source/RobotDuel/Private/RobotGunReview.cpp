// rd.GunReview [capture] [quit]: builds real robots carrying every family of sculpted gun (RobotGunArt.cpp), checks
// what the game needs of them (a gun on every mount, shared meshes, hit boxes, the muzzle where it always was) and,
// with "capture", photographs each set in the engine: the right arm's gun from a metre and a half, the view along
// it from beside the cockpit, and the whole robot. Pictures and the log line GUN_REVIEW_COMPLETE go to Saved/GunReview.
#include "RobotGunShapes.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "RobotModules.h"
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
		TWeakObjectPtr<UWorld> W; TWeakObjectPtr<ARobotPawn> Robot; FTimerHandle Timer;
		int32 Set = -1, Shot = 0, Pass = 0, Fail = 0; bool Capture = false, Quit = false, bStaged = false; double Ready = 0.; FString Dir;

		void Check(bool Good, const FString& Text) { Good ? ++Pass : ++Fail; UE_LOG(LogTemp, Display, TEXT("GUN_REVIEW %s: %s"), Good ? TEXT("PASS") : TEXT("FAIL"), *Text); }

		void View(const FVector& Eye, const FVector& Target, float Fov)
		{
			ARobotDuelGameMode* G = W->GetAuthGameMode<ARobotDuelGameMode>();
			G->SetWatchCam(ERobotWatchCam::Free);
			ACameraActor* Cam = G->FreeInspectionCamera();
			if (!Cam) return;
			Cam->SetActorLocationAndRotation(Eye, (Target - Eye).Rotation());
			Cam->GetCameraComponent()->SetFieldOfView(Fov);
			W->GetFirstPlayerController()->SetViewTarget(Cam);
		}

		const FRobotWeapon* Gun(const TCHAR* Slot) const
		{
			if (!Robot.IsValid()) return nullptr;
			for (const FRobotWeapon& Wp : Robot->Weapons) if (Wp.Fit.Slot == Slot && Wp.Muzzle && Wp.Muzzle->GetAttachParent()) return &Wp;
			return nullptr;
		}

		/** Starts a fresh match with both robots carrying set Index, freezes it and checks the guns. */
		void Build(int32 Index)
		{
			const FGunSet& S = GunSets[Index];
			ARobotDuelGameMode* G = W->GetAuthGameMode<ARobotDuelGameMode>();
			const FRobotDuelData& D = URobotDuelDataSubsystem::D(W.Get());
			FRobotLoadout Lo;
			if (const FPresetDef* Preset = D.Presets.FindByPredicate([&S](const FPresetDef& P) { return P.Loadout.Chassis == S.Chassis; })) Lo = Preset->Loadout;
			Lo.Chassis = S.Chassis;
			Lo.Modules.Reset();
			Lo.Weapons.Reset();
			Lo.Weapons.Add(TEXT("armL"), S.ArmL); Lo.Weapons.Add(TEXT("armR"), S.ArmR); Lo.Weapons.Add(TEXT("shoulderR"), S.Shoulder);
			G->SetActorTickEnabled(true);
			G->EnterMenu(); G->SetMode(ERobotMatchMode::Watch); G->SetMapChoice(0); G->bUseCustomLoadouts = true; G->PlayerLoadout = Lo; G->EnemyLoadout = Lo;
			G->StartMatch(); G->FinishPerks(); G->Countdown = 0.f; G->Tick(.016f); G->SetActorTickEnabled(false);
			if (G->Robots.Num() < 2 || !G->Robots[0] || !G->Robots[1]) { Check(false, FString::Printf(TEXT("set %d: the match has two robots"), Index)); Robot = nullptr; return; }
			Robot = G->Robots[0];
			Robot->Place(FVector2D::ZeroVector, 0.f);
			for (ARobotPawn* R : G->Robots)
			{
				R->SetActorTickEnabled(false); R->Input = FRobotInput();
				if (AController* C = R->GetController()) C->SetActorTickEnabled(false);
				if (URobotModuleComponent* M = URobotModuleComponent::Of(R)) { M->SetComponentTickEnabled(false); for (ARobotDrone* Drone : M->Drones) if (IsValid(Drone)) Drone->Destroy(); }
			}
			G->Robots[1]->SetActorHiddenInGame(true); G->Robots[1]->Place(FVector2D(-5000, 5000), 0.f);
			URobotCombatSubsystem::Get(W.Get())->bFighting = false;
			APlayerController* PC = W->GetFirstPlayerController(); PC->SetActorTickEnabled(false); if (PC->GetHUD()) PC->GetHUD()->bShowHUD = false;
			// a neutral display floor: arena cover must not stand between the camera and the gun
			for (TActorIterator<ARobotArena> It(W.Get()); It; ++It)
			{
				TArray<UStaticMeshComponent*> ArenaMeshes; It->GetComponents(ArenaMeshes);
				for (UStaticMeshComponent* Mesh : ArenaMeshes) { Mesh->SetVisibility(false); Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
			}
			if (!bStaged)
			{
				bStaged = true;
				AActor* Stage = W->SpawnActor<AActor>(); UStaticMeshComponent* Floor = NewObject<UStaticMeshComponent>(Stage);
				Stage->SetRootComponent(Floor); Stage->AddInstanceComponent(Floor); Floor->SetStaticMesh(FRobotShapes::Plane());
				Floor->SetMaterial(0, FRobotArt::Surface(Stage, FRobotSurface(FLinearColor(.07f, .085f, .105f), .18f, .62f).Detail(TEXT("Grain"), 5.f, .2f)));
				Floor->RegisterComponent(); Floor->SetWorldLocation(FVector(0, 0, -2)); Floor->SetWorldScale3D(FVector(40, 40, 1));
				for (const TCHAR* Name : { TEXT("r.ScreenPercentage"), TEXT("r.MotionBlurQuality"), TEXT("r.DepthOfFieldQuality") })
					if (IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Name)) C->Set(FString(Name) == TEXT("r.ScreenPercentage") ? 100.f : 0.f, ECVF_SetByConsole);
			}

			// ---- what the game needs of the guns
			const FString Tag = FString::Printf(TEXT("set %d (%s: %s, %s, %s)"), Index, S.Chassis, S.ArmL, S.ArmR, S.Shoulder);
			Check(Robot->Weapons.Num() == 3, Tag + FString::Printf(TEXT(": all three mounts carry a weapon (%d)"), Robot->Weapons.Num()));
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
			TArray<UStaticMeshComponent*> Other; G->Robots[1]->GetComponents(Other);
			bool bShared = true; for (UStaticMeshComponent* M : Other) if (M->ComponentHasTag(TEXT("RDGunArt"))) bShared &= Mine.Contains(M->GetStaticMesh());
			Check(bShared, Tag + TEXT(": the second robot reuses the same gun meshes"));
			for (const FRobotWeapon& Wp : Robot->Weapons)
			{
				if (!Wp.Muzzle || !Wp.Muzzle->GetAttachParent()) { Check(false, Tag + TEXT(": a weapon has no muzzle")); continue; }
				// the muzzle pivot sits 5 cm past the family's Front, times the mount's scale; the sculpted barrel ends at Front
				const double Front = RDGun::Front(TCHAR_TO_UTF8(*Wp.Fit.Def.Kind));
				const double MuzzleX = Wp.Muzzle->GetRelativeLocation().X;
				double BarrelEnd = 0.; bool bHit = false;
				for (UStaticMeshComponent* M : Meshes)
				{
					if (!M->ComponentHasTag(TEXT("RDGunArt")) || !M->IsAttachedTo(Wp.Muzzle->GetAttachParent())) continue;
					const FBoxSphereBounds B = M->CalcBounds(M->GetComponentTransform());
					BarrelEnd = FMath::Max(BarrelEnd, FVector::DotProduct(B.Origin - Wp.Muzzle->GetAttachParent()->GetComponentLocation(), Wp.Muzzle->GetAttachParent()->GetForwardVector()) + B.BoxExtent.X);
					bHit = true;
				}
				Check(bHit && MuzzleX > 0. && FMath::Abs(BarrelEnd / MuzzleX - Front / (Front + 0.05)) < 0.03,
					Tag + FString::Printf(TEXT(": %s ends at its muzzle (model %.1f cm, muzzle pivot %.1f cm)"), *Wp.Fit.Id, BarrelEnd, MuzzleX));
			}
		}

		void Frame(int32 Which)
		{
			const FRobotWeapon* Wp = Gun(TEXT("armR"));
			if (!Wp) return;
			const USceneComponent* Mount = Wp->Muzzle->GetAttachParent();
			const FVector M = Mount->GetComponentLocation(), Fw = Mount->GetForwardVector(), Rt = Mount->GetRightVector(), Up = Mount->GetUpVector();
			const float Len = float(FVector::Dist(Wp->Muzzle->GetComponentLocation(), M));
			if (Which == 0) View(M + Fw * (Len * 0.5f + 105.f) + Rt * 150.f + Up * 60.f, M + Fw * Len * 0.47f - Up * 4.f, 42.f);          // the gun, front three-quarter, about 1.5 m
			else if (Which == 1) View(M - Fw * 75.f - Rt * 55.f + Up * 50.f, M + Fw * Len * 0.8f, 62.f);                                   // along the barrel from beside the cockpit, about 1 m
			else View(Robot->TorsoPos() - FVector(0, 0, 85) + Robot->GetActorForwardVector() * 950.f + Robot->GetActorRightVector() * 700.f + FVector(0, 0, 260), Robot->TorsoPos() - FVector(0, 0, 85), 43.f); // whole robot
		}

		void Step()
		{
			if (!W.IsValid() || W->GetRealTimeSeconds() < Ready) return;
			const int32 Sets = UE_ARRAY_COUNT(GunSets);
			if (Shot == 0)
			{
				// next set
				if (++Set >= Sets) { Finish(); return; }
				Build(Set);
				if (!Capture || !Robot.IsValid()) { Shot = 0; Ready = W->GetRealTimeSeconds() + .1; return; }
				Frame(0); Shot = 1; Ready = W->GetRealTimeSeconds() + (Set == 0 ? 8. : 2.5);
				return;
			}
			// odd: take the picture of the current frame; even: move to the next frame
			const int32 Which = (Shot - 1) / 2;
			if (Shot % 2 == 1)
			{
				static const TCHAR* Names[] = { TEXT("close"), TEXT("along-barrel"), TEXT("robot") };
				const FGunSet& S = GunSets[Set];
				FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("%02d-%s-%s-%s.png"), Set + 1, S.Chassis, S.ArmR, Names[Which]), false, false);
				++Shot; Ready = W->GetRealTimeSeconds() + .5;
				return;
			}
			if (Which + 1 >= 3) { Shot = 0; Ready = W->GetRealTimeSeconds() + .1; return; }
			Frame(Which + 1); ++Shot; Ready = W->GetRealTimeSeconds() + 1.2;
		}

		void Finish()
		{
			W->GetTimerManager().ClearTimer(Timer);
			UE_LOG(LogTemp, Display, TEXT("GUN_REVIEW_COMPLETE passed=%d failed=%d"), Pass, Fail);
			if (Quit) FPlatformMisc::RequestExit(false);
		}
	};
	TSharedPtr<FGunReview> ActiveGunReview;

	void RunGunReview(const TArray<FString>& Args, UWorld* W)
	{
		if (!W || !W->GetAuthGameMode<ARobotDuelGameMode>() || !W->GetFirstPlayerController()) { UE_LOG(LogTemp, Warning, TEXT("rd.GunReview needs the game running as the host.")); return; }
		TSharedPtr<FGunReview> T = MakeShared<FGunReview>();
		T->W = W; T->Capture = Args.Contains(TEXT("capture")); T->Quit = Args.Contains(TEXT("quit"));
		T->Dir = FPaths::ProjectSavedDir() / TEXT("GunReview");
		IFileManager::Get().MakeDirectory(*T->Dir, true);
		ActiveGunReview = T;
		W->GetTimerManager().SetTimer(T->Timer, [T] { T->Step(); }, .055f, true);
	}
	FAutoConsoleCommandWithWorldAndArgs GunReviewCommand(TEXT("rd.GunReview"), TEXT("Build robots with every family of sculpted gun, check them and photograph them in the engine. [capture] [quit]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunGunReview));
}
#endif
