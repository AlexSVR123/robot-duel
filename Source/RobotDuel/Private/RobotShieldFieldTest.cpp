// RobotDuel.Fx.ShieldField: the energy shield's honeycomb (RobotShieldField.h): 1002 cells of near one size, 12 of them
// pentagons, corners in order round each centre; the hit bookkeeping (a burst adds up, a new hit takes the slot with the
// least left, hits die out); the mesh builds.
// rd.ShieldReview [capture] [quit]: seats the player's robot with a shield and an enemy with a machine gun 15 m in front of
// it and checks what real machine gun rounds do to the field (the field soaks them and lights up, no sparks, no metal
// chips, the armour inside untouched) and that the robot's own round opens the window where it goes out. With "capture"
// it photographs the old glowing ellipsoid (rd.ShieldField 0) and the honeycomb (1) idle at 8, 20 and 45 m, from the
// player's chase camera and the cockpit, struck (one round, a heavy shell, a burst, a real machine gun burst), weak, and
// the window for its own rounds. Pictures go to Saved/ShieldReview; the log ends with SHIELD_REVIEW_COMPLETE.
#include "RobotShieldField.h"
#include "RobotFx.h"
#include "RobotWeaponFx.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotArt.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "RobotPlayerController.h"
#include "RobotProjectile.h"
#include "RobotVideoSettings.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "DynamicRHI.h"
#include "RHI.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotShieldFieldTest, "RobotDuel.Fx.ShieldField", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotShieldFieldTest::RunTest(const FString&)
{
	using namespace RobotShieldField;
	TArray<FCell> Cells;
	BuildCells(Frequency, Cells);
	TestEqual(TEXT("10 cuts along each edge give 10 n^2 + 2 = 1002 cells"), Cells.Num(), 10 * Frequency * Frequency + 2);
	int32 Pentagons = 0, Hexagons = 0, OwnCell = 0, Probes = 0;
	bool Unit = true, InOrder = true;
	float HexMin = BIG_NUMBER, HexMax = 0.f, PentMin = BIG_NUMBER, PentMax = 0.f;
	for (const FCell& C : Cells)
	{
		const int32 N = C.Corners.Num();
		Pentagons += N == 5; Hexagons += N == 6;
		Unit &= FMath::IsNearlyEqual(C.Centre.Size(), 1.f, 1e-4f);
		float R = 0.f;
		for (int32 I = 0; I < N; ++I)
		{
			const FVector3f& K = C.Corners[I];
			const FVector3f& Next = C.Corners[(I + 1) % N];
			Unit &= FMath::IsNearlyEqual(K.Size(), 1.f, 1e-4f);
			R += FVector3f::Dist(K, C.Centre);
			InOrder &= FVector3f::DotProduct(FVector3f::CrossProduct(K - C.Centre, Next - C.Centre), C.Centre) > 0.f;
			// a point halfway to a corner is in this cell: the window for the robot's own round opens this one
			++Probes;
			OwnCell += CellCentre((C.Centre + (K - C.Centre) * 0.5f).GetSafeNormal()).Equals(C.Centre, 1e-5f);
		}
		R /= FMath::Max(1, N);
		if (N == 6) { HexMin = FMath::Min(HexMin, R); HexMax = FMath::Max(HexMax, R); }
		else { PentMin = FMath::Min(PentMin, R); PentMax = FMath::Max(PentMax, R); }
	}
	TestEqual(TEXT("12 of the cells are pentagons"), Pentagons, 12);
	TestEqual(TEXT("all the rest are hexagons"), Hexagons, Cells.Num() - 12);
	TestTrue(TEXT("centres and corners lie on the unit sphere"), Unit);
	TestTrue(TEXT("each cell's corners go round its centre in order (no torn or folded cell)"), InOrder);
	TestTrue(FString::Printf(TEXT("the hexagons are within 15 %% of one size (%.4f..%.4f)"), HexMin, HexMax), HexMax < HexMin * 1.15f);
	TestTrue(FString::Printf(TEXT("the pentagons are a little smaller, not pinched (%.4f..%.4f)"), PentMin, PentMax), PentMax < HexMin && PentMin > HexMin * 0.7f);
	TestEqual(TEXT("a point inside a cell finds that cell's centre"), OwnCell, Probes);

	FRipple R[MaxRipples];
	const TArrayView<FRipple> View(R, MaxRipples);
	TestEqual(TEXT("the first hit takes the first slot"), AddRipple(View, FVector3f(1.f, 0.f, 0.f), 0.5f), 0);
	TestTrue(TEXT("it is live"), R[0].IsLive());
	TestEqual(TEXT("a pellet next to it in the same instant adds to it"), AddRipple(View, FVector3f(1.f, 0.02f, 0.f), 0.5f), 0);
	TestTrue(TEXT("and makes it stronger"), R[0].Strength > 0.6f && R[0].Strength <= MaxStrength);
	AgeRipples(View, 0.1f);
	TestTrue(TEXT("hits age"), FMath::IsNearlyEqual(R[0].Age, 0.1f));
	TestEqual(TEXT("a later round on the same spot is a hit of its own"), AddRipple(View, FVector3f(1.f, 0.02f, 0.f), 0.5f), 1);
	for (int32 I = 2; I < MaxRipples; ++I) AddRipple(View, FVector3f(0.f, I % 2 ? 1.f : -1.f, I * 0.3f), 0.5f);
	TestEqual(TEXT("with every slot taken, a new hit replaces the one with the least left"), AddRipple(View, FVector3f(0.f, 0.f, -1.f), 0.5f), 0);
	TestTrue(TEXT("a hit is never stronger than the strongest"), R[AddRipple(View, FVector3f(-1.f, 0.f, 0.f), 9.f)].Strength <= MaxStrength);
	AgeRipples(View, RippleLife);
	bool AnyLive = false;
	for (const FRipple& Rp : R) AnyLive |= Rp.IsLive();
	TestFalse(TEXT("every hit is gone after its life"), AnyLive);
	TestTrue(TEXT("a weak hit still shows"), HitStrength(0.f) > 0.2f);
	TestTrue(TEXT("a harder hit shows stronger"), HitStrength(20.f) > HitStrength(8.f));
	TestTrue(TEXT("the strongest hit has a cap"), FMath::IsNearlyEqual(HitStrength(1e6f), MaxStrength));

	UStaticMesh* Shell = Mesh();
	TestNotNull(TEXT("the honeycomb shell builds"), Shell);
	if (Shell) TestTrue(TEXT("it is a sphere of the stated radius"), FMath::IsNearlyEqual(float(Shell->GetBounds().BoxExtent.GetMax()), MeshRadius, 2.f));
	return true;
}
#endif

#if !UE_BUILD_SHIPPING
namespace
{
	/** One picture: the look (0 the old ellipsoid, 1 the honeycomb), a name, how it is set up and what happens at the shutter. */
	struct FShieldShot
	{
		int32 Look = 1;
		FString Name;
		TFunction<void()> Setup;
		TFunction<void()> Moment;
		double Settle = 1.;
	};

	struct FShieldReview
	{
		TWeakObjectPtr<UWorld> W; TWeakObjectPtr<ARobotPawn> Player, Enemy; TWeakObjectPtr<ACameraActor> Cam; FTimerHandle Timer;
		bool Capture = false, Quit = false, bAudited = false, bWasCockpit = false, bWasCustom = false; int32 WasBlue = 1, WasRed = 1, WasLook = 1;
		int32 Pass = 0, Fail = 0, Step = 0, Pictures = 0, BurstLeft = 0, LastLook = -1; double Ready = 0., ShaderDeadline = -1., NextRound = 0.;
		FString Dir;
		TArray<FShieldShot> Shots;
		TArray<TWeakObjectPtr<UPrimitiveComponent>> Hidden;

		ARobotDuelGameMode* G() const { return W->GetAuthGameMode<ARobotDuelGameMode>(); }
		APlayerController* PC() const { return W->GetFirstPlayerController(); }
		URobotModuleComponent* Field() const { return Player.IsValid() ? URobotModuleComponent::Of(Player.Get()) : nullptr; }
		void Check(bool Good, const FString& Text) { Good ? ++Pass : ++Fail; UE_LOG(LogTemp, Display, TEXT("SHIELD_REVIEW %s: %s"), Good ? TEXT("PASS") : TEXT("FAIL"), *Text); }

		static void SetLook(int32 Look)
		{
			if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("rd.ShieldField"))) V->Set(Look, ECVF_SetByConsole);
		}

		const FRobotWeapon* Gun(const ARobotPawn* R, const TCHAR* Slot) const
		{
			if (!R) return nullptr;
			for (const FRobotWeapon& Wp : R->Weapons) if (Wp.Fit.Slot == Slot && Wp.Muzzle) return &Wp;
			return nullptr;
		}

		/** One real round from Shooter's right arm gun towards At (a little spread), with its muzzle flash. */
		void Fire(ARobotPawn* Shooter, const FVector& At, float Spread)
		{
			URobotCombatSubsystem* C = URobotCombatSubsystem::Get(W.Get());
			const FRobotWeapon* Wp = Gun(Shooter, TEXT("armR"));
			if (!C || !Wp) return;
			const FVector O = Wp->ShotOrigin();
			const FVector D = ((At - O).GetSafeNormal() + FMath::VRand() * Spread).GetSafeNormal();
			FRobotShot Shot; Shot.Def = Wp->Fit.Def; Shot.Damage = Wp->Fit.Damage > 0.f ? Wp->Fit.Damage : Wp->Fit.Def.Damage; Shot.Pen = Wp->Fit.Pen; Shot.bNoMods = true;
			FRobotWeaponFx::ShotLook(Shooter, Shot.Def, O, D);
			C->SpawnProjectile(Shooter, Shot, O, D);
		}

		float ArmourHp() const
		{
			float Sum = 0.f;
			if (Player.IsValid()) for (const TPair<FName, FRobotPart>& P : Player->Parts) Sum += P.Value.Hp;
			return Sum;
		}

		FVector Centre() const { const URobotModuleComponent* F = Field(); return F ? F->ShieldCentre() : FVector::ZeroVector; }
		FVector Fw() const { return Player.IsValid() ? Player->GetActorForwardVector() : FVector::ForwardVector; }
		FVector Rt() const { return Player.IsValid() ? Player->GetActorRightVector() : FVector::RightVector; }
		/** The side of the field facing the side camera, a little above the middle: where the pictures' hits land. */
		FVector HitPoint(float Turn = 0.f) const
		{
			const FVector D = (Fw() * 0.8f + Rt() * (0.45f + Turn) + FVector::UpVector * 0.25f).GetSafeNormal();
			return Centre() + D * 100.f;
		}

		// ---- seating

		bool Seat()
		{
			ARobotDuelGameMode* Game = G();
			const FRobotDuelData& D = URobotDuelDataSubsystem::D(W.Get());
			FRobotLoadout Lo;
			if (const FPresetDef* Preset = D.Presets.FindByPredicate([](const FPresetDef& P) { return P.Loadout.Chassis == TEXT("brawler"); })) Lo = Preset->Loadout;
			Lo.Chassis = TEXT("brawler"); Lo.Modules.Reset(); Lo.Weapons.Reset();
			Lo.Weapons.Add(TEXT("armL"), TEXT("mg")); Lo.Weapons.Add(TEXT("armR"), TEXT("mg"));
			FRobotLoadout Shielded = Lo; Shielded.Modules.Add(TEXT("shield"));
			PC()->SetActorTickEnabled(true);
			Game->EnterMenu(); Game->SetMode(ERobotMatchMode::VsAI); Game->SetMapChoice(0);
			Game->bUseCustomLoadouts = true; Game->PlayerLoadout = Shielded; Game->EnemyLoadout = Lo;
			Game->BlueFusion = 0; Game->RedFusion = 0;
			Game->StartMatch();
			Game->Perk.bOpen = false;
			if (ARobotPlayerController* RPC = Cast<ARobotPlayerController>(PC())) RPC->NetPerk.bOpen = false;
			Game->State = ERobotMatchState::Fight; Game->MatchTime = 10.f;
			if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(W.Get())) C->bFighting = false; // no AI, no regeneration
			if (Game->Robots.Num() < 2 || !Game->Robots[0] || !Game->Robots[1]) { Check(false, TEXT("the match has two robots")); return false; }
			Player = Game->Robots[0]; Enemy = Game->Robots[1];
			Player->Place(FVector2D(-2000.f, 0.f), 0.f);
			Enemy->Place(FVector2D(-500.f, 250.f), PI);
			for (ARobotPawn* R : Game->Robots)
			{
				R->Input = FRobotInput(); R->bSafe = false;
				if (R != Player.Get()) if (AController* C = R->GetController()) C->SetActorTickEnabled(false);
				if (URobotModuleComponent* M = URobotModuleComponent::Of(R)) for (ARobotDrone* Drone : M->Drones) if (IsValid(Drone)) Drone->Destroy();
			}
			URobotModuleComponent* F = Field();
			if (F && !F->HasShield())
			{
				// the chassis had no room for it: fit one the way the other tests do
				FFittedModule Mod; Mod.Id = TEXT("shield"); Mod.S.Hp = 300.f; F->AddModule(Mod);
			}
			PC()->SetControlRotation(FRotator(-8.f, 0.f, 0.f));
			PC()->SetViewTarget(Player.Get());
			return F && F->HasShield();
		}

		// ---- the audit

		void Audit()
		{
			URobotModuleComponent* F = Field();
			ARobotFxHost* H = ARobotFxHost::Get(W.Get());
			URobotCombatSubsystem* C = URobotCombatSubsystem::Get(W.Get());
			Check(FRobotArt::ShieldFieldMaterial() != nullptr, TEXT("the generated honeycomb material M_RD_ShieldFieldV2 is there"));
			Check(RobotShieldField::Mesh() != nullptr, TEXT("the honeycomb shell mesh builds"));
			if (!F || !H || !C || !Enemy.IsValid()) { Check(false, TEXT("the review has a shielded robot, an enemy and an effects host")); return; }
			Check(F->ShieldUp() && F->IsHoneycombShield() && F->ShieldComponent() && F->ShieldComponent()->IsVisible(), TEXT("the shield is up and drawn as the honeycomb"));

			// six machine gun rounds at the field, flown by hand so nothing else moves meanwhile
			const bool bFxTicked = H->IsActorTickEnabled();
			H->SetActorTickEnabled(false);
			H->Clear();
			for (RobotShieldField::FRipple& Rp : F->ShieldRipples) Rp = RobotShieldField::FRipple();
			const float Hp0 = F->ShieldHp, Armour0 = ArmourHp();
			for (int32 I = 0; I < 6; ++I)
			{
				const FRobotWeapon* Wp = Gun(Enemy.Get(), TEXT("armR"));
				if (!Wp) break;
				const FVector O = Wp->ShotOrigin(), D = (Player->TorsoPos() + FVector(0.f, 0.f, 30.f * (I - 3)) - O).GetSafeNormal();
				FRobotShot Shot; Shot.Def = Wp->Fit.Def; Shot.Damage = 12.f; Shot.Pen = 20.f; Shot.bNoMods = true;
				ARobotProjectile* P = C->SpawnProjectile(Enemy.Get(), Shot, O, D);
				for (int32 T = 0; P && T < 2000 && !P->IsActorBeingDestroyed(); ++T) P->Tick(0.001f);
			}
			int32 Live = 0;
			for (const RobotShieldField::FRipple& Rp : F->ShieldRipples) Live += Rp.IsLive();
			const FVector Ctr = Centre();
			const float Reach = F->ShieldRadii().GetMax() + 150.f;
			int32 Sparks = 0, Metal = 0, Rings = 0;
			for (const FRobotParticle& P : H->ReviewParticles())
			{
				if (FVector::Dist(P.Pos, Ctr) > Reach) continue;
				Metal += P.Look == ERobotFxLook::Metal;
				Rings += P.Look == ERobotFxLook::Ring;
				Sparks += P.Look == ERobotFxLook::Glow && P.Gravity != 0.f; // sparks fall; tracers do not
			}
			Check(F->ShieldHp < Hp0 - 1.f, FString::Printf(TEXT("the field soaks the rounds (%.0f -> %.0f)"), Hp0, F->ShieldHp));
			Check(FMath::IsNearlyEqual(ArmourHp(), Armour0, 0.01f), TEXT("the armour inside the field is untouched"));
			Check(Live > 0, FString::Printf(TEXT("the struck cells light up (%d hits showing)"), Live));
			Check(Sparks == 0 && Metal == 0 && Rings == 0, FString::Printf(TEXT("no sparks, metal chips or flat rings at the field (%d sparks, %d chips, %d rings)"), Sparks, Metal, Rings));

			// its own round: the window opens where the round goes out
			if (const FRobotWeapon* OwnGun = Gun(Player.Get(), TEXT("armR")))
			{
				// a muzzle can stick out of the field (the barrel pokes through it): its rounds never cross the field.
				// The window is then checked from a gun inside it, at the chest.
				FVector Out, O = OwnGun->ShotOrigin();
				const FVector D = OwnGun->ShotDirection();
				if (F->ShieldExitPoint(O, D, Out)) { UE_LOG(LogTemp, Display, TEXT("SHIELD_REVIEW note: the right arm muzzle is inside the field")); }
				else { UE_LOG(LogTemp, Display, TEXT("SHIELD_REVIEW note: the right arm muzzle sticks out of the field, so its rounds never cross it; the window is checked from the chest")); O = Player->TorsoPos() + Fw() * 40.f; }
				FRobotShot Shot; Shot.Def = OwnGun->Fit.Def; Shot.Damage = 1.f; Shot.bNoMods = true;
				const float Hp1 = F->ShieldHp;
				if (ARobotProjectile* P = C->SpawnProjectile(Player.Get(), Shot, O, D)) P->Destroy();
				Check(F->IsShieldWindowOpen(), TEXT("its own round from inside the field opens the window where it goes out"));
				Check(F->ShieldHp == Hp1, TEXT("its own round costs the field nothing"));
			}
			F->ShieldHp = F->ShieldMax;
			for (RobotShieldField::FRipple& Rp : F->ShieldRipples) Rp = RobotShieldField::FRipple();
			H->Clear();
			H->SetActorTickEnabled(bFxTicked);
			UE_LOG(LogTemp, Display, TEXT("SHIELD_REVIEW audit: passed=%d failed=%d"), Pass, Fail);
		}

		// ---- the pictures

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
			// scenery between the camera and the robot is hidden for the review (never the ground)
			FCollisionQueryParams Q(TEXT("ShieldReviewView"), false);
			for (ARobotPawn* R : G()->Robots) if (R) Q.AddIgnoredActor(R);
			for (int32 I = 0; I < 12; ++I)
			{
				FHitResult Blocker;
				if (!W->LineTraceSingleByChannel(Blocker, Eye, Target, ECC_Visibility, Q)) break;
				UPrimitiveComponent* Comp = Blocker.GetComponent();
				if (!Comp) break;
				Q.AddIgnoredComponent(Comp);
				if (Comp->Bounds.SphereRadius > 4000.f) continue;
				Comp->SetVisibility(false);
				Hidden.Add(Comp);
			}
		}
		/** The side camera: Dist cm from the field's centre, ahead and to the right of the robot, a little above it. */
		void Side(float Dist, float Fov = 50.f)
		{
			const FVector C = Centre();
			View(C + (Fw() * 0.55f + Rt() * 0.83f).GetSafeNormal() * Dist + FVector(0.f, 0.f, 90.f + Dist * 0.05f), C, Fov);
		}
		/** The player's own camera on its robot: the chase view, or the cockpit. */
		void Own(bool bCockpit)
		{
			FRobotVideo::Get().bCockpitView = bCockpit;
			PC()->SetActorTickEnabled(true);
			PC()->SetControlRotation(FRotator(-8.f, 0.f, 0.f));
			PC()->SetViewTarget(Player.Get());
			if (PC()->GetHUD()) PC()->GetHUD()->bShowHUD = false;
		}
		void Freeze(bool bFrozen)
		{
			if (URobotModuleComponent* F = Field()) F->ShieldLookRate = bFrozen ? 0.f : 1.f;
			if (ARobotFxHost* H = ARobotFxHost::Get(W.Get())) H->SetActorTickEnabled(!bFrozen);
		}
		/** A hit shown on the field as it looks Age seconds after it landed (Strength from RobotShieldField::HitStrength). */
		void Hit(const FVector& Pt, float Strength, float Age)
		{
			URobotModuleComponent* F = Field();
			if (!F) return;
			Freeze(true);
			F->ShieldFlash(Pt, Strength);
			for (RobotShieldField::FRipple& Rp : F->ShieldRipples) if (Rp.IsLive() && Rp.Age < 0.001f) Rp.Age = Age;
		}
		/** Its own round going out of the right arm gun: the window and the muzzle flash, held Age seconds after the round. */
		void OwnRound(float Age)
		{
			URobotModuleComponent* F = Field();
			const FRobotWeapon* Wp = Gun(Player.Get(), TEXT("armR"));
			if (!F || !Wp) return;
			Freeze(true);
			const FVector O = Wp->ShotOrigin(), D = Wp->ShotDirection();
			FRobotWeaponFx::ShotLook(Player.Get(), Wp->Fit.Def, O, D);
			// a muzzle that sticks out of the field: the window shows where the barrel's line crosses the field
			FVector Out;
			for (int32 Back = 0; Back <= 40; ++Back)
				if (F->ShieldExitPoint(O - D * (10.f * Back), D, Out)) { F->ShieldWindow(Out, Age); break; }
		}

		void Plan()
		{
			for (int32 Look = 0; Look <= 1; ++Look)
			{
				const bool bHex = Look == 1;
				auto Add = [this, Look](const FString& Name, TFunction<void()> Setup, TFunction<void()> Moment = nullptr, double Settle = 1.)
				{
					FShieldShot S; S.Look = Look; S.Name = Name; S.Setup = MoveTemp(Setup); S.Moment = MoveTemp(Moment); S.Settle = Settle;
					Shots.Add(MoveTemp(S));
				};
				Add(TEXT("idle-08m"), [this] { Side(800.f); });
				Add(TEXT("idle-20m"), [this] { Side(2000.f); });
				Add(TEXT("idle-45m"), [this] { Side(4500.f); });
				Add(TEXT("chase"), [this] { Own(false); }, nullptr, 1.5);
				Add(TEXT("cockpit"), [this] { Own(true); }, nullptr, 1.5);
				Add(TEXT("hit-round"), [this] { Side(800.f); }, [this] { Hit(HitPoint(), RobotShieldField::HitStrength(12.f), 0.05f); });
				if (bHex) Add(TEXT("hit-ring"), [this] { Side(800.f); }, [this] { Hit(HitPoint(), RobotShieldField::HitStrength(12.f), 0.32f); });
				Add(TEXT("hit-heavy"), [this] { Side(800.f); }, [this] { Hit(HitPoint(), RobotShieldField::MaxStrength, 0.07f); });
				if (bHex)
					Add(TEXT("hit-burst"), [this] { Side(800.f); }, [this]
					{
						// five rounds of a burst landing close together, the oldest 0.4 s ago (added oldest first, so the
						// newest does not merge into one that is still fresh)
						for (int32 I = 4; I >= 0; --I) Hit(HitPoint(0.06f * (I - 2)) + FVector(0.f, 0.f, 12.f * ((I * 7) % 5 - 2)), RobotShieldField::HitStrength(12.f), 0.02f + 0.095f * I);
					});
				Add(TEXT("mg-burst"), [this] { Side(900.f, 55.f); BurstLeft = 12; NextRound = 0.; }, nullptr, 0.45);
				Add(TEXT("weak"), [this] { if (URobotModuleComponent* F = Field()) F->ShieldHp = F->ShieldMax * 0.2f; Side(800.f); });
				if (bHex)
				{
					Add(TEXT("window-chase"), [this] { Own(false); }, [this] { OwnRound(0.03f); }, 1.5);
					Add(TEXT("window-side"), [this] { Side(600.f, 45.f); }, [this] { OwnRound(0.03f); });
				}
			}
		}

		bool WaitForShaders()
		{
#if WITH_EDITOR
			const double Now = W->GetRealTimeSeconds();
			if (GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0)
			{
				if (ShaderDeadline < 0.) ShaderDeadline = Now + 120.;
				if (Now < ShaderDeadline) { Ready = Now + .25; return true; }
			}
			if (ShaderDeadline >= 0.) { ShaderDeadline = -1.; Ready = Now + 1.; return true; }
#endif
			return false;
		}

		/** Per picture: 0 set the look and the view and let it settle; 1 the moment; 2 the picture; 3 back to normal. */
		void Tick()
		{
			if (!W.IsValid() || !G() || !PC() || !Player.IsValid()) { Finish(); return; }
			const double Now = W->GetRealTimeSeconds();
			if (BurstLeft > 0 && Now >= NextRound && Enemy.IsValid())
			{
				// a real machine gun burst from the enemy, about 14 rounds a second
				Fire(Enemy.Get(), Player->TorsoPos(), 0.012f);
				--BurstLeft; NextRound = Now + 0.07;
			}
			if (Now < Ready) return;
			if (!bAudited)
			{
				// after the match has settled and the field has booted (its look is picked as it ticks)
				bAudited = true;
				Audit();
				if (!Capture) { Finish(); return; }
				Plan();
				Ready = Now + .5;
				return;
			}
			const int32 Index = Step / 4, Part = Step % 4;
			if (Index >= Shots.Num()) { if (BurstLeft <= 0) Finish(); return; }
			const FShieldShot& S = Shots[Index];
			URobotModuleComponent* F = Field();
			if (Part == 0)
			{
				if (BurstLeft > 0) return; // the last burst is still flying
				SetLook(S.Look);
				Freeze(false);
				FRobotVideo::Get().bCockpitView = false;
				if (F) { F->ShieldHp = F->ShieldMax; for (RobotShieldField::FRipple& Rp : F->ShieldRipples) Rp = RobotShieldField::FRipple(); }
				if (ARobotFxHost* H = ARobotFxHost::Get(W.Get())) H->Clear();
				S.Setup();
				++Step; Ready = Now + S.Settle + (S.Look != LastLook ? 1.5 : 0.); LastLook = S.Look;
				return;
			}
			if (Part == 1)
			{
				if (WaitForShaders()) return;
				// the moment is set up now, but the field writes it to its material in its own tick, after this one:
				// the picture waits a few frames (the look is frozen meanwhile)
				if (S.Moment) S.Moment();
				++Step; Ready = Now + .2;
				return;
			}
			if (Part == 2)
			{
				FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("%02d-%s-%s.png"), Index + 1, S.Look ? TEXT("new") : TEXT("old"), *S.Name), false, false);
				++Pictures; ++Step; Ready = Now + .5;
				return;
			}
			Freeze(false);
			++Step; Ready = Now + .3;
		}

		void Finish()
		{
			if (W.IsValid()) W->GetTimerManager().ClearTimer(Timer);
			if (W.IsValid()) Freeze(false);
			SetLook(WasLook);
			FRobotVideo::Get().bCockpitView = bWasCockpit;
			for (const TWeakObjectPtr<UPrimitiveComponent>& C : Hidden) if (C.IsValid()) C->SetVisibility(true);
			Hidden.Reset();
			if (Cam.IsValid()) Cam->Destroy();
			if (W.IsValid() && PC()) { PC()->SetActorTickEnabled(true); if (PC()->GetHUD()) PC()->GetHUD()->bShowHUD = true; }
			if (W.IsValid() && G()) { G()->bUseCustomLoadouts = bWasCustom; G()->BlueFusion = WasBlue; G()->RedFusion = WasRed; G()->EnterMenu(); }
			UE_LOG(LogTemp, Display, TEXT("SHIELD_REVIEW_COMPLETE passed=%d failed=%d pictures=%d dir=%s"), Pass, Fail, Pictures, Capture ? *Dir : TEXT("none"));
			if (Quit) FPlatformMisc::RequestExit(false);
		}
	};
	TSharedPtr<FShieldReview> ActiveShieldReview;

	void RunShieldReview(const TArray<FString>& Args, UWorld* W)
	{
		if (!W || !W->GetAuthGameMode<ARobotDuelGameMode>() || !W->GetFirstPlayerController()) { UE_LOG(LogTemp, Warning, TEXT("rd.ShieldReview needs the game running as the host.")); return; }
		TSharedPtr<FShieldReview> T = MakeShared<FShieldReview>();
		T->W = W; T->Capture = Args.Contains(TEXT("capture")); T->Quit = Args.Contains(TEXT("quit"));
		ARobotDuelGameMode* Game = W->GetAuthGameMode<ARobotDuelGameMode>();
		T->bWasCockpit = FRobotVideo::Get().bCockpitView; T->bWasCustom = Game->bUseCustomLoadouts; T->WasBlue = Game->BlueFusion; T->WasRed = Game->RedFusion;
		if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(TEXT("rd.ShieldField"))) T->WasLook = V->GetInt();
		FIntPoint Res(0, 0);
		if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport) Res = GEngine->GameViewport->Viewport->GetSizeXY();
		UE_LOG(LogTemp, Display, TEXT("SHIELD_REVIEW render: %s on %s, %dx%d"), GDynamicRHI ? GDynamicRHI->GetName() : TEXT("?"), *GRHIAdapterName, Res.X, Res.Y);
		FRobotVideo::Get().bCockpitView = false;
		FShieldReview::SetLook(1);
		if (!T->Seat()) { T->Finish(); return; }
		if (T->Capture)
		{
			T->Dir = FPaths::ProjectSavedDir() / TEXT("ShieldReview");
			IFileManager::Get().MakeDirectory(*T->Dir, true);
		}
		T->Ready = W->GetRealTimeSeconds() + 2.5; // the match settles, the field boots, then the audit
		ActiveShieldReview = T;
		W->GetTimerManager().SetTimer(T->Timer, [T] { T->Tick(); }, .05f, true);
	}
	FAutoConsoleCommandWithWorldAndArgs ShieldReviewCommand(TEXT("rd.ShieldReview"), TEXT("Check the energy shield's honeycomb against real rounds (no sparks, it lights up, the window for its own rounds) and optionally photograph the old and new look. [capture] [quit]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunShieldReview));
}
#endif
