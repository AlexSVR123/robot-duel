// rd.GunReview [capture] [quit]: puts the player's robot in a real match carrying each of fourteen sets of sculpted
// guns (RobotGunArt.cpp), checks what the game needs of them (the gun under review on every mount, shared meshes, hit
// boxes, the model ending at the muzzle, the worn-metal material on every layer) and, with "capture", photographs each
// set in the engine: the pilot's view from the cockpit, the right arm's whole gun from the side and its front half from
// about 1.1 m as bought (side-new, close-new), the side again part way through its life (side-used) and after a long
// career and a dusty match (side-worn, close-worn; RobotGunWear.cpp), the view along it over the arm, and the whole
// robot. Duel fusion is off for the review (it would swap the right hand gun for a merged one). On sets 8 and 9 a shadow probe
// photographs the close view and the whole robot under several shadow and light settings (probe-*), logging each with
// how much light the sun and each floodlight put on the gun, and puts everything back.
// Pictures go to Saved/GunReview; the log names the render settings and ends with GUN_REVIEW_COMPLETE.
#include "RobotGunShapes.h"
#include "RobotGunWear.h"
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
#include "Components/DirectionalLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Paths.h"
#include "PhysicsEngine/BodySetup.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "DynamicRHI.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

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

	/** How used the guns look: one just bought; part way through its life, mid-match; after a long career, a dusty
	 *  match and a lot of firing. */
	struct FGunLook { const TCHAR* Name; float Wear, Dust, Soot; };
	const FGunLook Looks[] = { { TEXT("as bought"), 0.05f, 0.01f, 0.f }, { TEXT("used"), 0.3f, 0.25f, 0.3f }, { TEXT("worn"), 0.6f, 0.55f, 0.6f } };
	// the pictures of each set, the view each one uses (Frame) and how used the guns look in it
	const TCHAR* const ShotNames[] = { TEXT("cockpit"), TEXT("side-new"), TEXT("close-new"), TEXT("side-used"), TEXT("side-worn"), TEXT("close-worn"), TEXT("over-arm"), TEXT("robot") };
	const int32 ShotFrames[] = { 0, 1, 2, 1, 1, 2, 3, 4 };
	const int32 ShotLooks[] = { 0, 0, 0, 1, 2, 2, 2, 2 };
	static_assert(UE_ARRAY_COUNT(ShotNames) == UE_ARRAY_COUNT(ShotFrames) && UE_ARRAY_COUNT(ShotNames) == UE_ARRAY_COUNT(ShotLooks), "one view and one look a picture");

	/** The shadow probe (sets 8 and 9, the plasma gun's rings and the rotary cannon's barrels): where the stepped shadow
	 *  edges on round parts come from, photographed on the close view and on the whole robot (where a softer or dithered
	 *  shadow would show as light leaking where parts touch). Runs 4 to 7 changed only the sun's shadow settings, and
	 *  nothing but cascaded shadow maps or no dynamic shadows at all moved the steps: not the sun's shadow resolution
	 *  (LOD bias down to -4), rays, dither, size, screen ray, a normal bias from 0.5 to 32, Lumen, distance-field or contact
	 *  shadows. The arena's four floodlights are spot lights about 50 m away that cast shadows too, and at dusk they give
	 *  more light than the sun; a local light's virtual shadow map is at most 16k across, which is several millimetres a
	 *  texel at that range. So this probe takes each light's shadows away in turn and tries the local-light settings.
	 *  Each variant starts from the settings the review found. Lights: 1 the sun casts no shadow, 2 the floodlights cast
	 *  none; FloodRadius above 0 sets the floodlights' source radius (cm). */
	struct FShadowVariant { const TCHAR* Name; int32 Lights; float FloodRadius; const TCHAR* Cvars; };
	const int32 ProbeSets[] = { 7, 8 };
	const FShadowVariant ShadowVariants[] = {
		{ TEXT("base"), 0, 0.f, TEXT("") },
		{ TEXT("flood-no-shadow"), 2, 0.f, TEXT("") },
		{ TEXT("sun-no-shadow"), 1, 0.f, TEXT("") },
		{ TEXT("dither-local-4"), 0, 0.f, TEXT("r.Shadow.Virtual.SMRT.TexelDitherScaleLocal=4") },
		{ TEXT("dither-local-8"), 0, 0.f, TEXT("r.Shadow.Virtual.SMRT.TexelDitherScaleLocal=8") },
		{ TEXT("lodbias-local-2"), 0, 0.f, TEXT("r.Shadow.Virtual.ResolutionLodBiasLocal=-2") },
		{ TEXT("flood-soft-400"), 0, 400.f, TEXT("r.Shadow.Virtual.SMRT.MaxRayAngleFromLight=0.1") },
		{ TEXT("csm"), 0, 0.f, TEXT("r.Shadow.Virtual.Enable=0") },
	};
	// every console variable a variant touches, so each variant starts clean and the probe can put them all back
	const TCHAR* const ShadowCvars[] = { TEXT("r.Shadow.Virtual.Enable"), TEXT("r.Shadow.Virtual.NormalBias"), TEXT("r.Shadow.Virtual.SMRT.TexelDitherScaleLocal"),
		TEXT("r.Shadow.Virtual.ResolutionLodBiasLocal"), TEXT("r.Shadow.Virtual.SMRT.MaxRayAngleFromLight"), TEXT("r.Shadow.Virtual.SMRT.RayCountLocal") };
	FString CvarText(const TCHAR* Name) { const IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Name); return C ? C->GetString() : FString(TEXT("?")); }

	struct FGunReview
	{
		TWeakObjectPtr<UWorld> W; TWeakObjectPtr<ARobotPawn> Robot; TWeakObjectPtr<ACameraActor> Cam; FTimerHandle Timer;
		int32 Set = -1, Shot = 0, Pass = 0, Fail = 0, WasBlueFusion = 1, WasRedFusion = 1; bool Capture = false, Quit = false, bWasCockpit = false, bWasCustom = false; double Ready = 0.; FString Dir;
		/** The shadow probe: -1 not running, then four steps a variant (see ProbeStep). */
		int32 Probe = -1, ProbedSet = -1; TMap<FString, FString> ShadowWas;
		/** When a picture waiting on shader compilation is taken anyway. */
		double ShaderDeadline = -1.;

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
			Game->BlueFusion = 0; Game->RedFusion = 0; // fusion would trade the right hand gun for a merged one
			FRobotGunWear::Force(Looks[0].Wear, Looks[0].Dust, Looks[0].Soot); // the guns are built as bought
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
				// the sculpted model ends at the family's Front, where the muzzle pivot sits (times the mount's scale)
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
				Check(bAny && MuzzleX > 0. && Front > 0. && FMath::Abs(End / MuzzleX - 1.) < 0.01,
					Tag + FString::Printf(TEXT(": %s ends at its muzzle (model %.1f cm, muzzle pivot %.1f cm)"), *Wp.Fit.Id, End, MuzzleX));
			}
			// every layer but the lights wears its history (RobotGunWear.cpp)
			int32 Worn = 0, Plain = 0;
			for (UStaticMeshComponent* M : Meshes)
				if (M->ComponentHasTag(TEXT("RDGunArt")) && !M->ComponentHasTag(TEXT("RDGlow")))
					FRobotGunWear::IsWorn(Cast<UMaterialInstanceDynamic>(M->GetMaterial(0))) ? ++Worn : ++Plain;
			Check(FRobotGunWear::Material() != nullptr && Worn >= 12 && Plain == 0,
				Tag + FString::Printf(TEXT(": every gun layer but the lights has the worn-metal material (%d worn, %d plain)"), Worn, Plain));
			CheckWear(Tag, Looks[0]);
		}

		/** The right arm's gun shows the review's values, and so do its materials. */
		void CheckWear(const FString& Tag, const FGunLook& Look)
		{
			const float Wear = Look.Wear, Dust = Look.Dust, Soot = Look.Soot;
			const FRobotWeapon* Wp = Gun(TEXT("armR"));
			float Wr = -1.f, Ds = -1.f, St = -1.f;
			const bool bTracked = Wp && FRobotGunWear::Current(Robot.Get(), Wp->PartKey, Wr, Ds, St);
			float MatWear = -1.f; int32 Layers = 0;
			if (Wp)
			{
				TArray<UStaticMeshComponent*> Meshes; Robot->GetComponents(Meshes);
				for (UStaticMeshComponent* M : Meshes)
				{
					if (!M->ComponentHasTag(TEXT("RDGunArt")) || M->ComponentHasTag(TEXT("RDGlow")) || !M->IsAttachedTo(Wp->Muzzle->GetAttachParent())) continue;
					if (UMaterialInstanceDynamic* Mid = Cast<UMaterialInstanceDynamic>(M->GetMaterial(0))) { MatWear = Mid->K2_GetScalarParameterValue(TEXT("Wear")); ++Layers; break; }
				}
			}
			Check(bTracked && FMath::IsNearlyEqual(Wr, Wear, 0.01f) && FMath::IsNearlyEqual(Ds, Dust, 0.01f) && FMath::IsNearlyEqual(St, Soot, 0.01f) && Layers > 0 && FMath::IsNearlyEqual(MatWear, Wear, 0.01f),
				Tag + FString::Printf(TEXT(": the right arm's gun looks %s (wear %.2f, dust %.2f, soot %.2f; material wear %.2f)"), Look.Name, Wr, Ds, St, MatWear));
		}

		/** Where the right arm's gun is, in the mount's axes: the extent of its art meshes along, across and up. */
		struct FGunBox { FVector Mount, Fw, Rt, Up, Lo, Hi; FVector Centre() const { const FVector C = (Lo + Hi) * 0.5f; return Mount + Fw * C.X + Rt * C.Y + Up * C.Z; } FVector Size() const { return Hi - Lo; } };
		bool GunBox(FGunBox& Out) const
		{
			const FRobotWeapon* Wp = Gun(TEXT("armR"));
			if (!Wp || !Robot.IsValid()) return false;
			const USceneComponent* Mount = Wp->Muzzle->GetAttachParent();
			Out.Mount = Mount->GetComponentLocation(); Out.Fw = Mount->GetForwardVector(); Out.Rt = Mount->GetRightVector(); Out.Up = Mount->GetUpVector();
			Out.Lo = FVector(BIG_NUMBER); Out.Hi = FVector(-BIG_NUMBER);
			TArray<UStaticMeshComponent*> Meshes; Robot->GetComponents(Meshes);
			bool bAny = false;
			for (const UStaticMeshComponent* M : Meshes)
			{
				if (!M->ComponentHasTag(TEXT("RDGunArt")) || !M->IsAttachedTo(Mount) || !M->GetStaticMesh()) continue;
				const FBox B = M->GetStaticMesh()->GetBoundingBox();
				for (int32 I = 0; I < 8; ++I)
				{
					const FVector Local((I & 1) ? B.Max.X : B.Min.X, (I & 2) ? B.Max.Y : B.Min.Y, (I & 4) ? B.Max.Z : B.Min.Z);
					const FVector D = M->GetComponentTransform().TransformPosition(Local) - Out.Mount;
					const FVector A(FVector::DotProduct(D, Out.Fw), FVector::DotProduct(D, Out.Rt), FVector::DotProduct(D, Out.Up));
					Out.Lo = Out.Lo.ComponentMin(A); Out.Hi = Out.Hi.ComponentMax(A); bAny = true;
				}
			}
			return bAny;
		}

		/** 1 the right arm's whole gun from the side, 2 its front half from about 1.1 m, 3 along it from over the arm,
		 *  4 the whole robot. */
		void Frame(int32 Which)
		{
			FGunBox B;
			if (!Robot.IsValid() || !GunBox(B)) return;
			const float Sx = float(B.Size().X), Sy = float(B.Size().Y), Sz = float(B.Size().Z);
			if (Which == 1)
			{
				// far enough back, on a long lens, that the whole gun fits the frame with a margin
				const FVector Look = (B.Fw * 0.22f + B.Rt * 0.92f + B.Up * 0.32f).GetSafeNormal(); // from the gun to the eye
				const float Along = FMath::Abs(float(FVector::DotProduct(Look, B.Fw)));
				const float Across = Sx * FMath::Sqrt(1.f - Along * Along) + Sy * Along;
				const float HalfFov = FMath::DegreesToRadians(15.f), Tall = Sz + Sx * 0.32f;
				const float Dist = FMath::Max(Across * 0.5f * 1.2f / FMath::Tan(HalfFov), Tall * 0.5f * 1.25f / (FMath::Tan(HalfFov) * 9.f / 16.f)) + Sy * 0.5f;
				View(B.Centre() + Look * Dist, B.Centre(), 30.f);
			}
			else if (Which == 2)
			{
				const FVector Target = B.Centre() + B.Fw * (Sx * 0.2f);
				View(Target + (B.Fw * 0.42f + B.Rt * 0.8f + B.Up * 0.42f).GetSafeNormal() * 110.f, Target, 50.f);
			}
			else if (Which == 3) View(B.Mount - B.Fw * 70.f + B.Rt * 95.f + B.Up * 55.f, B.Mount + B.Fw * B.Hi.X * 0.75f, 55.f);
			else View(Robot->TorsoPos() - FVector(0, 0, 85) + Robot->GetActorForwardVector() * 950.f + Robot->GetActorRightVector() * 700.f + FVector(0, 0, 260), Robot->TorsoPos() - FVector(0, 0, 85), 43.f);
		}

		void Picture(const FString& Name)
		{
			const FGunSet& S = GunSets[Set];
			FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("%02d-%s-%s-%s.png"), Set + 1, S.Chassis, S.ArmR, *Name), false, false);
		}

		/** A picture waits (up to a minute and a half) for the shaders it needs, such as a material generated this run. */
		bool WaitForShaders()
		{
#if WITH_EDITOR
			const double Now = W->GetRealTimeSeconds();
			if (GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0)
			{
				if (ShaderDeadline < 0.) { ShaderDeadline = Now + 90.; UE_LOG(LogTemp, Display, TEXT("GUN_REVIEW waiting for %d shader jobs"), GShaderCompilingManager->GetNumRemainingJobs()); }
				if (Now < ShaderDeadline) { Ready = Now + .25; return true; }
				UE_LOG(LogTemp, Warning, TEXT("GUN_REVIEW shaders still compiling (%d jobs): taking the picture anyway"), GShaderCompilingManager->GetNumRemainingJobs());
			}
			if (ShaderDeadline >= 0.) { ShaderDeadline = -1.; Ready = Now + 1.; return true; } // the new shaders need a frame or two on screen
#endif
			return false;
		}

		// ---- the shadow probe

		ADirectionalLight* Sun() const { TActorIterator<ADirectionalLight> It(W.Get()); return It ? *It : nullptr; }

		/** The arena's floodlights (spot lights on the towers) as the probe found them, to put back. */
		struct FFlood { TWeakObjectPtr<USpotLightComponent> L; bool bShadow; float Radius; };
		TArray<FFlood> Floods; int32 SunShadowWas = -1;

		void ApplyShadows(int32 Variant)
		{
			if (ShadowWas.Num() == 0)
				for (const TCHAR* Name : ShadowCvars) ShadowWas.Add(Name, CvarText(Name));
			UDirectionalLightComponent* L = Sun() ? Cast<UDirectionalLightComponent>(Sun()->GetLightComponent()) : nullptr;
			if (L && SunShadowWas < 0) SunShadowWas = L->CastShadows ? 1 : 0;
			if (Floods.Num() == 0)
				for (TActorIterator<ARobotArena> It(W.Get()); It; ++It)
				{
					TArray<USpotLightComponent*> Spots; It->GetComponents(Spots);
					for (USpotLightComponent* S : Spots) Floods.Add({ S, S->CastShadows != 0, S->SourceRadius });
				}
			for (const TPair<FString, FString>& Was : ShadowWas)
				if (IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(*Was.Key)) C->Set(*Was.Value, ECVF_SetByConsole);
			if (L && SunShadowWas >= 0) L->SetCastShadows(SunShadowWas != 0);
			for (const FFlood& F : Floods) if (F.L.IsValid()) { F.L->SetCastShadows(F.bShadow); F.L->SetSourceRadius(F.Radius); }
			if (Variant < 0) return; // everything is back
			const FShadowVariant& V = ShadowVariants[Variant];
			TArray<FString> Pairs; FString(V.Cvars).ParseIntoArrayWS(Pairs);
			for (const FString& Pair : Pairs)
			{
				FString Name, Value;
				if (!Pair.Split(TEXT("="), &Name, &Value)) continue;
				if (IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(*Name)) C->Set(*Value, ECVF_SetByConsole);
				else UE_LOG(LogTemp, Warning, TEXT("GUN_REVIEW probe: no console variable %s"), *Name);
			}
			if (L && (V.Lights & 1)) L->SetCastShadows(false);
			for (const FFlood& F : Floods)
				if (F.L.IsValid())
				{
					if (V.Lights & 2) F.L->SetCastShadows(false);
					if (V.FloodRadius > 0.f) F.L->SetSourceRadius(V.FloodRadius);
				}
			FString Now;
			for (const TCHAR* Name : ShadowCvars) Now += FString::Printf(TEXT(" %s=%s"), Name, *CvarText(Name));
			// how much light each source puts on the gun: the sun in lux, each floodlight's candelas over distance squared
			FString Lights = L ? FString::Printf(TEXT(" sun %.1f lux, shadow %d;"), L->Intensity, L->CastShadows ? 1 : 0) : FString(TEXT(" no sun;"));
			FGunBox B;
			const FVector At = GunBox(B) ? B.Centre() : FVector::ZeroVector;
			for (const FFlood& F : Floods)
				if (F.L.IsValid())
				{
					const FVector D = At - F.L->GetComponentLocation();
					const float M = float(D.Size()) / RD_M, Off = FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(float(FVector::DotProduct(D.GetSafeNormal(), F.L->GetForwardVector())), -1.f, 1.f)));
					Lights += FString::Printf(TEXT(" flood %.0f m, %.1f lux, %.0f deg off axis (cone %.0f/%.0f), radius %.0f cm, shadow %d;"), M,
						F.L->Intensity / FMath::Max(1.f, M * M), Off, F.L->InnerConeAngle, F.L->OuterConeAngle, F.L->SourceRadius, F.L->CastShadows ? 1 : 0);
				}
			UE_LOG(LogTemp, Display, TEXT("GUN_REVIEW probe %s:%s%s"), V.Name, *Now, *Lights);
		}

		/** Four steps a variant: set it up on the close view and let the shadows settle, photograph it, move to the
		 *  whole robot, photograph that. */
		void ProbeStep()
		{
			const double Now = W->GetRealTimeSeconds();
			const int32 Variant = Probe / 4, Part = Probe % 4;
			if (Variant >= int32(UE_ARRAY_COUNT(ShadowVariants)))
			{
				ApplyShadows(-1);
				Floods.Reset(); SunShadowWas = -1; // the next set's match may bring its own lights
				UE_LOG(LogTemp, Display, TEXT("GUN_REVIEW probe done: settings and lights restored"));
				Probe = -1; ProbedSet = Set; Shot = 0; Ready = Now + 1.;
				return;
			}
			if (Part == 0)
			{
				Frame(2);
				ApplyShadows(Variant);
				++Probe; Ready = Now + 2.5; // virtual shadow pages and the temporal filter need a moment
				return;
			}
			if (Part == 2) { Frame(4); ++Probe; Ready = Now + 2.; return; }
			if (WaitForShaders()) return;
			Picture(FString::Printf(TEXT("probe-%c-%s-%s"), TCHAR('a' + Variant), ShadowVariants[Variant].Name, Part == 1 ? TEXT("close") : TEXT("robot")));
			++Probe; Ready = Now + .5;
		}

		void Step()
		{
			if (!W.IsValid() || !G() || !PC() || W->GetRealTimeSeconds() < Ready) return;
			if (Probe >= 0) { ProbeStep(); return; }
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
				if (WaitForShaders()) return;
				if (Which == 0)
				{
					const URobotCockpitComponent* C = Robot.IsValid() ? Robot->FindComponentByClass<URobotCockpitComponent>() : nullptr;
					Check(C && C->IsEngaged(), FString::Printf(TEXT("set %d: the first picture is taken from the cockpit"), Set + 1));
				}
				Picture(ShotNames[Which]);
				++Shot; Ready = W->GetRealTimeSeconds() + .5;
				return;
			}
			if (Which + 1 >= int32(UE_ARRAY_COUNT(ShotNames)))
			{
				bool bProbeSet = false;
				for (const int32 P : ProbeSets) bProbeSet |= P == Set;
				if (bProbeSet && ProbedSet != Set) { Probe = 0; return; }
				Shot = 0; Ready = W->GetRealTimeSeconds() + .1; return;
			}
			if (ShotLooks[Which + 1] != ShotLooks[Which])
			{
				// the same guns further on in their life
				const FGunLook& Look = Looks[ShotLooks[Which + 1]];
				FRobotGunWear::Force(Look.Wear, Look.Dust, Look.Soot);
				CheckWear(FString::Printf(TEXT("set %d"), Set + 1), Look);
			}
			Frame(ShotFrames[Which + 1]); ++Shot; Ready = W->GetRealTimeSeconds() + 1.2;
		}

		void Finish()
		{
			W->GetTimerManager().ClearTimer(Timer);
			FRobotGunWear::Force(-1.f, 0.f, 0.f); // guns wear their own history again
			if (ShadowWas.Num() > 0) ApplyShadows(-1);
			FRobotVideo::Get().bCockpitView = bWasCockpit; // a review does not change the player's saved choice
			if (Cam.IsValid()) Cam->Destroy();
			if (PC()) { PC()->SetActorTickEnabled(true); if (PC()->GetHUD()) PC()->GetHUD()->bShowHUD = true; }
			if (G()) { G()->bUseCustomLoadouts = bWasCustom; G()->BlueFusion = WasBlueFusion; G()->RedFusion = WasRedFusion; G()->EnterMenu(); }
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
		ARobotDuelGameMode* Game = W->GetAuthGameMode<ARobotDuelGameMode>();
		T->bWasCockpit = FRobotVideo::Get().bCockpitView; T->bWasCustom = Game->bUseCustomLoadouts;
		T->WasBlueFusion = Game->BlueFusion; T->WasRedFusion = Game->RedFusion;
		// the pictures are only as good as the renderer: say what it was set to
		auto Cv = [](const TCHAR* Name) { const IConsoleVariable* C = IConsoleManager::Get().FindConsoleVariable(Name); return C ? C->GetString() : FString(TEXT("?")); };
		FIntPoint Res(0, 0);
		if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport) Res = GEngine->GameViewport->Viewport->GetSizeXY();
		UE_LOG(LogTemp, Display, TEXT("GUN_REVIEW render: %s, %dx%d, sg.ShadowQuality=%s, sg.AntiAliasingQuality=%s, r.Shadow.Virtual.Enable=%s, r.AntiAliasingMethod=%s, r.ScreenPercentage=%s"),
			GDynamicRHI ? GDynamicRHI->GetName() : TEXT("?"), Res.X, Res.Y, *Cv(TEXT("sg.ShadowQuality")), *Cv(TEXT("sg.AntiAliasingQuality")), *Cv(TEXT("r.Shadow.Virtual.Enable")), *Cv(TEXT("r.AntiAliasingMethod")), *Cv(TEXT("r.ScreenPercentage")));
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
