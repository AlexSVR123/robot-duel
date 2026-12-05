#include "RobotDuelGameMode.h"
#include "RobotTeamBrain.h"
#include "RobotHitCallouts.h"
#include "RobotMatchStats.h"
#include "RobotMenuSession.h"
#include "RobotCodex.h"
#include "RobotCosmetics.h"
#include "RobotDiagnostics.h"
#include "RobotAimZoom.h"
#include "RobotPartLockTelemetry.h"
#include "RobotOpeningLoadout.h"

#include "RobotPawn.h"
#include "Components/BoxComponent.h"
#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotCombat.h"
#include "RobotScars.h"
#include "RobotFx.h"
#include "RobotProjectile.h"
#include "RobotAIController.h"
#include "RobotPlayerController.h"
#include "RobotDuelHUD.h"
#include "RobotDuelData.h"
#include "RobotWar.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Misc/App.h"
#include "RobotAtmosphere.h"
#include "RobotModules.h"
#include "Camera/PlayerCameraManager.h"
#include "UObject/ConstructorHelpers.h"
#include "RobotNet.h"
#include "RobotOnline.h"
#include "RobotVillageScenery.h"
#include "RobotVillageBattle.h"
#include "RobotMenuPreview.h"
#include "RobotArenaLayout.h"

namespace
{
	const TCHAR* Skills[] = { TEXT("easy"), TEXT("normal"), TEXT("hard") };
	int32 Wrap(int32 V, int32 N) { return N > 0 ? ((V % N) + N) % N : 0; }
}

ARobotDuelGameMode::ARobotDuelGameMode()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	DefaultPawnClass = nullptr; // robots are spawned by the menu / StartMatch
	PlayerControllerClass = ARobotPlayerController::StaticClass();
	HUDClass = ARobotDuelHUD::StaticClass();
	GameStateClass = ARobotNetGameState::StaticClass(); // the match as online clients see it

	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Cyl(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Sph(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Pln(TEXT("/Engine/BasicShapes/Plane.Plane"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> Con(TEXT("/Engine/BasicShapes/Cone.Cone"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> Mat(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	CubeRef = Cube.Object; CylinderRef = Cyl.Object; SphereRef = Sph.Object; PlaneRef = Pln.Object; ConeRef = Con.Object; MaterialRef = Mat.Object;
}

FString ARobotDuelGameMode::PresetName(int32 Index) const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	return D.Presets.IsValidIndex(Index) ? D.Presets[Index].Name : TEXT("?");
}

FString ARobotDuelGameMode::PresetLabel(int32 Index) const
{
	return Index < 0 ? FString(TEXT("Random")) : PresetName(Index);
}

FString ARobotDuelGameMode::ModeName(ERobotMatchMode M) const
{
	switch (M)
	{
	case ERobotMatchMode::Team3v3: return TEXT("3 vs 3");
	case ERobotMatchMode::Team3v3Watch: return TEXT("3 vs 3 AI vs AI");
	case ERobotMatchMode::Team5v5: return TEXT("5 vs 5");
	case ERobotMatchMode::Team5v5Watch: return TEXT("5 vs 5 AI vs AI");
	case ERobotMatchMode::Watch: return TEXT("Watch AI vs AI");
	default: return TEXT("Fight the AI");
	}
}

FString ARobotDuelGameMode::MapName(int32 Choice) const
{
	if (Choice == 7) return TEXT("MARS 2230");
	if (Choice == 6) return TEXT("Coral Cove");
	if (Choice == 5) return TEXT("Cinderwake");
	if (Choice == 4) return TEXT("Frostpeak Pass");
	if(IsTeamBattle())return Choice==3?TEXT("Village"):Choice==2?TEXT("Sunshine City"):Choice==1?TEXT("Salvage yard"):TEXT("Arena");
	return Choice == 3 ? TEXT("Village war") : Choice == 2 ? TEXT("City park war") : Choice == 1 ? TEXT("Salvage war") : TEXT("Arena duel");
}

FString ARobotDuelGameMode::MapInfo(int32 Choice) const
{
	if (Choice == 7) return TEXT("Crater mine / dust fronts");
	if (Choice == 6) return TEXT("Tropical lagoon / squalls");
	if (Choice == 5) return TEXT("Alien wreck / sandstorms");
	const int32 Ts = TeamSize();
	if (Choice == 4) return IsTeamBattle() ? FString::Printf(TEXT("%d vs %d: mountain pass, three points, whiteouts"), Ts, Ts) : FString(TEXT("Mountain pass: three points, whiteouts"));
	if(IsTeamBattle())return Choice == 0 ? FString::Printf(TEXT("%d vs %d elimination"), Ts, Ts) : FString::Printf(TEXT("%d vs %d: credits, shops, respawns"), Ts, Ts);
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	if (Choice == 3) return TEXT("Real village: houses fall down");
	if (Choice == 2) return TEXT("Sunny streets: the road pays most");
	const FMapDef& M = Choice == 1 ? D.WarMap : D.Arena;
	return Choice == 1 ? (BattleRule==ERobotBattleRule::SectorControl?TEXT("Capture relays, shops, respawns"):FString::Printf(TEXT("%.0f m yard, shops, first to %d"),M.Radius*2.f,WarKillTarget())) : FString::Printf(TEXT("Small ring, %.0f m"), M.Radius * 2.f);
}

const FMapDef& ARobotDuelGameMode::WarMapDef() const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	// Dev comparison can switch the battle layer after the data subsystem loaded.
	// Keep an owned map value; never mutate the shared catalogue or its live references.
#if !UE_BUILD_SHIPPING
	if (bVillageMap)
	{
		const bool Active = RobotAlesino::Battle::Enabled();
		if (!bVillageReviewMapReady || bVillageReviewTactics != Active)
		{
			VillageReviewMap = URobotDuelDataSubsystem::MakeVillageMap(D);
			bVillageReviewMapReady = true; bVillageReviewTactics = Active;
		}
		return VillageReviewMap;
	}
#endif
	return bMarsMap ? D.MarsMap : bTropicalMap ? D.TropicalMap : bDesertMap ? D.DesertMap : bWinterMap ? D.WinterMap : bVillageMap ? D.VillageMap : bCityMap ? D.CityMap : D.WarMap;
}

int32 ARobotDuelGameMode::SectorPointCount() const
{
	const int32 Own = bLargeMap ? WarMapDef().SectorPoints : 0;
	return Own > 0 ? Own : IsBigTeams() ? 5 : 3;
}

void ARobotDuelGameMode::SetMapChoice(int32 Choice)
{
	if (bClientPresentation) return;
	FRobotDiagnostics::Event(this,TEXT("map_change_begin"),FString::Printf(TEXT("from=%d to=%d"),MapChoice(),Choice));
	Choice = FMath::Clamp(Choice, 0, MapChoices - 1);
	// Every map is available to the authoritative online host.
	bCityMap = Choice == 2;
	bVillageMap = Choice == 3;
	bWinterMap = Choice == 4;
	bDesertMap = Choice == 5;
	bTropicalMap = Choice == 6;
	bMarsMap = Choice == 7;
	SetLargeMap(Choice != 0);
	FRobotDiagnostics::Event(this,TEXT("map_change_end"),MapName(MapChoice()));
}

FString ARobotDuelGameMode::SkillName(const FString& Level) const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FAIDef* A = D.Ai.Find(Level);
	return A && !A->Name.IsEmpty() ? A->Name : Level;
}

void ARobotDuelGameMode::StartPlay()
{
	Super::StartPlay();
	FRobotDiagnostics::Start(GetWorld());
	URobotDuelDataSubsystem* DS = URobotDuelDataSubsystem::Get(this);
	if (!DS || !DS->IsLoaded())
	{
		UE_LOG(LogTemp, Error, TEXT("Robot Duel: game data missing. Is Content/Data/RobotDuelData.json in the project?"));
		return;
	}
#if WITH_EDITOR
	FRobotDiagnostics::Event(this,TEXT("art_generation_begin"),TEXT("checking generated assets"));
	FRobotArt::EnsureGenerated(); // normally already done when the editor started
	FRobotDiagnostics::Event(this,TEXT("art_generation_end"),TEXT("generated assets ready"));
#endif
	if (UMaterialInterface* M = FRobotArt::SurfaceMaterial()) ArtRefs.Add(M);
	if (UMaterialInterface* M = FRobotArt::DecalMaterial()) ArtRefs.Add(M);
	if (UMaterialInterface* M = FRobotArt::FxAddMaterial()) ArtRefs.Add(M);
	if (UMaterialInterface* M = FRobotArt::FxSmokeMaterial()) ArtRefs.Add(M);
	if (!FRobotArt::HasArt())
		UE_LOG(LogTemp, Warning, TEXT("Robot Duel: generated art not found in %s, using plain materials. In the editor run the console command rd.GenerateArt."), *FRobotArt::Folder());

	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
		OutHandle = C->OnRobotOut.AddUObject(this, &ARobotDuelGameMode::OnRobotOut);

	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	SpecCam = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FVector(-2000.f, 0.f, 800.f), FRotator(-15.f, 0.f, 0.f), P);
	FreeCam = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FVector(-2000.f, 0.f, 800.f), FRotator(-15.f, 0.f, 0.f), P);
	if (FreeCam)
	{
		FreeCam->GetCameraComponent()->SetFieldOfView(62.f);
		FreeCam->GetCameraComponent()->SetConstraintAspectRatio(false);
	}
	if (SpecCam && SpecCam->GetCameraComponent())
	{
		SpecCam->GetCameraComponent()->SetFieldOfView(62.f);
		SpecCam->GetCameraComponent()->SetConstraintAspectRatio(false);
	}

	if (IsOnlineHost())
	{
		// hosting: take over the menu choices made before the listen server loaded, then open the lobby
		if (URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(this))
			if (On->Setup.bSet)
			{
				const FRobotHostSetup& U = On->Setup;
				Mode = U.Mode; PlayerPreset = U.PlayerPreset; PlayerGarage = U.PlayerGarage; EnemyPreset = U.EnemyPreset;
				BlueGear = U.BlueGear; RedGear = U.RedGear; BlueFusion = U.BlueFusion; RedFusion = U.RedFusion;
				Difficulty = U.Difficulty; BlueDifficulty = U.BlueDifficulty; bLargeMap=U.Map!=0; bCityMap=U.Map==2; bVillageMap=U.Map==3; bWinterMap=U.Map==4; bDesertMap=U.Map==5; bTropicalMap=U.Map==6; bMarsMap=U.Map==7; WarRounds=U.Rounds; BattleRule=U.BattleRule;
				// online lobbies seat six: 5 vs 5 is single player only
				if (Mode == ERobotMatchMode::Team5v5) Mode = ERobotMatchMode::Team3v3;
				else if (Mode == ERobotMatchMode::Team5v5Watch) Mode = ERobotMatchMode::Team3v3Watch;
			}
		// a public lobby starts with the game dealing the seats by rank; the host can switch that off in the lobby
		if (const URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(this)) bBalanceTeams = On->bPublicLobby && On->bSteamTransport;

		BuildSlots();
		EnterMenu();
		return;
	}
	if (bStartInMenu) EnterMenu();
	else { ResolvePresets(); StartMatch(); }
}

void ARobotDuelGameMode::ClearBattle()
{
	// Include remote human controllers: their authority counters are collected
	// from received input, not from a local player's camera tick.
	for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
		if(auto* PC=Cast<ARobotPlayerController>(It->Get()))
		{
			FRobotPartLockTelemetry::Report(*PC,TEXT("battle_cleared"));
			FRobotPartLockTelemetry::Clear(*PC);
			FRobotPartLock::Reset(*PC,TEXT("battle_cleared"));
		}
	FRobotTeamBrain::Reset(); // both sides start the next match with no sightings and no plan
	FRobotHitCallouts::Reset(GetWorld()); // kill chains, streaks, counts and banners start again
	FRobotMatchStats::Reset(GetWorld()); // assist hit lists and combat timers of the results table
	RobotCoreDemo::Close(GetWorld());
	if (War) { War->Destroy(); War = nullptr; } // takes its hired robots and AI pilots with it
	for (ARobotAIController* A : AIs) if (A) { A->UnPossess(); A->Destroy(); }
	AIs.Reset();
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It) // online: every person's robot
		if (APlayerController* PC = It->Get()) if (PC->GetPawn()) PC->UnPossess();
	if (URobotNetSubsystem* Net = URobotNetSubsystem::Get(this)) Net->ResetMatch();
	for (ARobotPawn* R : Robots) if (R) R->Destroy();
	Robots.Reset();
	UWorld* W = GetWorld();
	for (TActorIterator<ARobotProjectile> It(W); It; ++It) It->Destroy();
	if (auto* Air = URobotAtmosphereSubsystem::Get(this)) Air->Clear();
	for (TActorIterator<AActor> It(W); It; ++It) if (It->ActorHasTag(TEXT("RobotDamageDebris"))) It->Destroy();
	if (ARobotFxHost* H = ARobotFxHost::Get(this)) H->Clear();
	if (ARobotScars* Sc = ARobotScars::Find(this)) Sc->Clear(); // craters, soot, rubble, fires
	Winner = nullptr;
	WinningTeam = INDEX_NONE;
	EndReason.Reset();
	Reward = 0;
	Summary = FRobotMatchSummary();
	Perk = FRobotPerkPick();
	for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)if(auto* PC=Cast<ARobotPlayerController>(It->Get()))PC->NetPerk=FRobotPerkPick();
	if (auto* MS = URobotModulesSubsystem::Get(this)) MS->Clear();
}

void ARobotDuelGameMode::EnsureArena()
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const bool bWar = bLargeMap;
	// the arena layout counts only on map 0: the war maps ignore it
	const FString Layout = bLargeMap || FRobotArenaLayout::IsClassic(ArenaLayout) || &ArenaDef() == &D.Arena ? FString() : ArenaLayout;
	const int32 VillageLayer = bVillageMap && RobotAlesino::Battle::Enabled() ? 1 : 0;
	if (!Arena || ArenaBuiltFor != MapChoice() || Arena->bWarMap != bWar || ArenaBuiltLayout != Layout || (bVillageMap && ArenaVillageLayer != VillageLayer))
	{
		if (Arena) Arena->Destroy();
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		Arena = GetWorld()->SpawnActor<ARobotArena>(ARobotArena::StaticClass(), FTransform::Identity, P);
		Arena->Build(MapDefInPlay(), bWar);
		ArenaBuiltFor = MapChoice();
		ArenaBuiltLayout = Layout;
		ArenaVillageLayer = VillageLayer;
	}
	else Arena->ResetProps();
}

void ARobotDuelGameMode::ResolvePresets()
{
	const int32 N = URobotDuelDataSubsystem::D(this).Presets.Num();
	if (N == 0) { ShownA = ShownB = 0; return; }
	ShownA = PlayerPreset >= 0 && PlayerPreset < N ? PlayerPreset : FMath::RandRange(0, N - 1);
	ShownB = EnemyPreset >= 0 && EnemyPreset < N ? EnemyPreset : FMath::RandRange(0, N - 1);
}

ARobotPawn* ARobotDuelGameMode::SpawnRobot(int32 Team, const FRobotLoadout& Lo, const FString& Name, const FVector2D& XY, float Yaw)
{
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ARobotPawn* R = GetWorld()->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(), FVector(XY.X, XY.Y, 400.f), FRotator::ZeroRotator, P);
	if (!R) return nullptr;
	// duel gear: every item at the side's grade and level, modules at its MK
	const FItemState Gear = GearItem(Team == 0 ? BlueGear : RedGear);
	// duel fusion: the right hand gun becomes the merged gun when the side's setting picks a recipe.
	// A merged gun is one MK below the side's gear (fusion costs an MK level).
	const FRobotDuelData* Dp = &URobotDuelDataSubsystem::D(this);
	R->InitRobot(Team, Fused(Lo, Team), [Gear, Dp](const FString& Cat, const FString& Id)
	{
		FItemState S = Gear;
		const FWeaponDef* W = Cat == TEXT("weapons") ? Dp->Weapons.Find(Id) : nullptr;
		if (W && W->bFused) S.Level = FMath::Max(0, S.Level - Dp->FusionRules.MkDrop);
		return S;
	}, Name);
	R->Place(XY, Yaw);
	Robots.Add(R);
	return R;
}

FItemState ARobotDuelGameMode::GearItem(int32 Step) const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	Step = FMath::Clamp(Step, 0, GearSteps - 1);
	FItemState S;
	S.Grade = FMath::Clamp(Step / 2, 0, FMath::Max(0, D.Grades.Num() - 1));
	S.Level = Step % 2 ? D.Upgrades.MaxLevel : 0;
	S.Mk = FMath::Clamp(1 + Step / 3, 1, D.Upgrades.MaxMk);
	return S;
}

FString ARobotDuelGameMode::GearName(int32 Step) const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FItemState S = GearItem(Step);
	const FString G = D.Grades.IsValidIndex(S.Grade) ? D.Grades[S.Grade].Name : FString(TEXT("Common"));
	return S.Level > 0 ? FString::Printf(TEXT("%s +%d"), *G, S.Level) : G;
}

FString ARobotDuelGameMode::GearInfo(int32 Step) const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FItemState S = GearItem(Step);
	const float M = URobotDuelDataSubsystem::ItemMult(D, S), Wm = URobotDuelDataSubsystem::ItemWeightMult(D, S);
	return FString::Printf(TEXT("Damage and HP +%d%%, %d%% lighter, guns MK%d, modules MK%d"), FMath::RoundToInt((M - 1.f) * 100.f), FMath::RoundToInt((1.f - Wm) * 100.f), S.Level + 1, S.Mk);
}

FLinearColor ARobotDuelGameMode::GearColor(int32 Step) const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FItemState S = GearItem(Step);
	return D.Grades.IsValidIndex(S.Grade) ? URobotDuelDataSubsystem::HexColor(D.Grades[S.Grade].Color, FLinearColor::White) : FLinearColor::White;
}

int32 ARobotDuelGameMode::FusionSteps() const
{
	return 2 + URobotDuelDataSubsystem::D(this).Fusions.Num();
}

namespace
{
	/** A duel stands in for the shop: the merged gun goes in the right hand and the left hand is refilled with its own gun. */
	FRobotLoadout WithFusion(const FRobotLoadout& Lo, const FFusionRecipe& F)
	{
		FRobotLoadout T = Lo;
		T.Weapons.Add(TEXT("armR"), F.Result);
		return T;
	}
}

const FFusionRecipe* ARobotDuelGameMode::PickFusion(const FRobotLoadout& Lo, int32 Team) const
{
	if (bLargeMap || bTestDuel) return nullptr; // a test duel flies the kit robots as they are
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const int32 Set = Team == 0 ? BlueFusion : RedFusion;
	const FChassisDef* Ch = D.Chassis.Find(Lo.Chassis);
	if (Set <= 0 || !Ch || !Ch->Slots.Contains(TEXT("armL")) || !Ch->Slots.Contains(TEXT("armR"))) return nullptr;
	if (Set >= 2) return D.Fusions.IsValidIndex(Set - 2) ? &D.Fusions[Set - 2] : nullptr;
	const FItemState Gear = GearItem(Team == 0 ? BlueGear : RedGear);
	auto Fits = [&](const FRobotLoadout& T) { return !URobotDuelDataSubsystem::ComputeStats(D, T, [Gear](const FString&, const FString&) { return Gear; }).bOverloaded; };
	// auto: the hand guns' own recipe, else one that keeps the right (then left) hand gun and swaps its partner
	const FString* L = Lo.Weapons.Find(TEXT("armL"));
	const FString* R = Lo.Weapons.Find(TEXT("armR"));
	TArray<const FFusionRecipe*> Picks;
	if (const FFusionRecipe* F = L && R ? URobotDuelDataSubsystem::RecipeFor(D, *L, *R) : nullptr) Picks.Add(F);
	for (const FString* Keep : { R, L })
		if (Keep) for (const FFusionRecipe& F : D.Fusions) if (F.A == *Keep || F.B == *Keep) Picks.AddUnique(&F);
	for (const FFusionRecipe* F : Picks)
	{
		if (!Fits(WithFusion(Lo, *F))) continue;
		// then climb: while the merged gun and the left hand gun make a higher tier recipe, take it
		const FFusionRecipe* Top = F;
		for (int32 n = 0; n < 2 && L; ++n)
		{
			const FFusionRecipe* Up = URobotDuelDataSubsystem::RecipeFor(D, Top->Result, *L);
			if (!Up || !Fits(WithFusion(Lo, *Up))) break;
			Top = Up;
		}
		return Top;
	}
	return nullptr;
}

FRobotLoadout ARobotDuelGameMode::Fused(const FRobotLoadout& Lo, int32 Team) const
{
	const FFusionRecipe* F = PickFusion(Lo, Team);
	return F ? WithFusion(Lo, *F) : Lo;
}

namespace
{
	FString FusionWeaponName(const FRobotDuelData& D, const FString& Id)
	{
		const FWeaponDef* W = D.Weapons.Find(Id);
		return W ? W->Name : Id;
	}
}

FString ARobotDuelGameMode::FusionName(int32 Team) const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const int32 Set = Team == 0 ? BlueFusion : RedFusion;
	if (Set <= 0) return TEXT("Off");
	const int32 Shown = Team == 0 ? ShownA : ShownB;
	const FFusionRecipe* F = D.Presets.IsValidIndex(Shown) ? PickFusion(D.Presets[Shown].Loadout, Team) : nullptr;
	const FString Out = F ? FusionWeaponName(D, F->Result) : FString(TEXT("none fits"));
	return Set == 1 ? FString::Printf(TEXT("Auto: %s"), *Out) : FString::Printf(TEXT("%d/%d: %s"), Set - 1, D.Fusions.Num(), *Out);
}

FString ARobotDuelGameMode::FusionInfo(int32 Team) const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const int32 Set = Team == 0 ? BlueFusion : RedFusion;
	if (Set <= 0) return TEXT("Hand guns as the robot comes");
	const int32 Shown = Team == 0 ? ShownA : ShownB;
	const FFusionRecipe* F = D.Presets.IsValidIndex(Shown) ? PickFusion(D.Presets[Shown].Loadout, Team) : nullptr;
	if (!F) return TEXT("No recipe fits this robot's hands (too heavy or no hand guns)");
	const FWeaponDef* W = D.Weapons.Find(F->Result);
	const float Dps = W ? W->Damage * W->Pellets * W->Salvo * W->FireRate : 0.f;
	return FString::Printf(TEXT("%s + %s = %s (tier%s), %d dps in the right hand, one MK lower"), *FusionWeaponName(D, F->A), *FusionWeaponName(D, F->B), *FusionWeaponName(D, F->Result),
		*URobotDuelDataSubsystem::TierLabel(W ? W->FuseTier : 1), FMath::RoundToInt(Dps));
}

FLinearColor ARobotDuelGameMode::FusionColor(int32 Team) const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const int32 Shown = Team == 0 ? ShownA : ShownB;
	const FFusionRecipe* F = D.Presets.IsValidIndex(Shown) ? PickFusion(D.Presets[Shown].Loadout, Team) : nullptr;
	const FWeaponDef* W = F ? D.Weapons.Find(F->Result) : nullptr;
	return W ? URobotDuelDataSubsystem::HexColor(W->Col, FLinearColor(1.f, 0.7f, 0.35f)) : FLinearColor(0.5f, 0.55f, 0.6f);
}

void ARobotDuelGameMode::SpawnPreview()
{
	for (ARobotPawn* R : Robots) if (R) R->Destroy();
	Robots.Reset();
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	if (!D.Presets.IsValidIndex(ShownA) || !D.Presets.IsValidIndex(ShownB)) return;
	// Initial layout; each map then chooses supported, obstacle-free display sites.
	ARobotPawn* A = SpawnRobot(0, D.Presets[ShownA].Loadout, D.Presets[ShownA].Name, ARobotArena::ToUE(-5.5f, 0.f), 0.35f);
	ARobotPawn* B = SpawnRobot(1, D.Presets[ShownB].Loadout, D.Presets[ShownB].Name, ARobotArena::ToUE(5.5f, 0.f), -0.35f);
	if (A && B)
	{
		RobotMenuPreview::Place(A,B,MapDefInPlay());
		A->Enemy = B; B->Enemy = A;
	}
	RefreshPreviewLook();
}

void ARobotDuelGameMode::EnterMenu()
{
	FRobotDiagnostics::Event(this,TEXT("menu_begin"),TEXT("retiring match actors"));
	if (bClientPresentation) return;
	EndContract(); // a contract fight borrowed the match setup: put the person's own choices back
	EndCampaign(); // so did a campaign fight; one left before its end is lost
	EndTestDuel(); // so did a test duel
	const bool bReturnFromTraining=RobotMenuSession::Restore(this);
	ResetSimulationClock(false);
	ClearBattle();
	State = ERobotMatchState::Menu;
	if(!bReturnFromTraining)MenuFocus = ERobotMenuRow::Start;
	++MenuEntries;
	if(!bReturnFromTraining)MenuShowTeam = 0;
	EnsureArena();
	if(!bReturnFromTraining)ResolvePresets();
	SpawnPreview();
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
	{
		C->bFighting = false;
		C->LogLines.Reset();
		C->Floaters.Reset();
	}
	UpdateSpectator(0.f, true);
	ApplyViewTarget();
}

void ARobotDuelGameMode::SetMode(ERobotMatchMode NewMode)
{
	if (bClientPresentation) return;
	if (IsOnlineHost())
	{
		// The host can spectate a match containing remote humans and AI.
		if (State != ERobotMatchState::Menu && State != ERobotMatchState::Over) return;
		// online lobbies seat six: 5 vs 5 is single player only
		if (NewMode == ERobotMatchMode::Team5v5 || NewMode == ERobotMatchMode::Team5v5Watch)
		{
			if(auto* On=URobotOnlineSubsystem::Get(this))On->Status=TEXT("Online supports 1 vs 1 and 3 vs 3. 5 vs 5 is available offline.");
			return;
		}
		Mode = NewMode;
		BuildSlots();
		if (State != ERobotMatchState::Menu) return;
		EnsureArena();
		SpawnPreview();
		UpdateSpectator(0.f, true);
		return;
	}
	Mode = NewMode;
	if (State != ERobotMatchState::Menu) return;
	EnsureArena();
	SpawnPreview();
	UpdateSpectator(0.f, true);
}

static const int32 GWarRoundSteps[] = { 3, 5, 8, 10, 15, 20, 30, 50, 75, 100, 150, 200, 300, 500, 750, 1000 };

int32 ARobotDuelGameMode::WarKillTarget() const
{
	return WarRounds > 0 ? WarRounds : FMath::Max(1, URobotDuelDataSubsystem::D(this).War.KillTarget);
}

float ARobotDuelGameMode::WarTimeLimit() const
{
	if(IsSectorControl())return 720.f;
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const float Base = FMath::Max(1, D.War.KillTarget);
	return FMath::Max(300.f, D.War.TimeLimit * float(WarKillTarget()) / Base); // more rounds, more time
}

void ARobotDuelGameMode::SetLargeMap(bool bLarge)
{
	bLargeMap = bLarge;
	if (State != ERobotMatchState::Menu) return;
	EnsureArena();
	SpawnPreview();
	UpdateSpectator(0.f, true);
}

void ARobotDuelGameMode::MenuStep(ERobotMenuRow Row, int32 Dir)
{
	if (bClientPresentation) return;
	const int32 N = URobotDuelDataSubsystem::D(this).Presets.Num();
	auto StepSkill = [&](FString& L)
	{
		int32 I = 1;
		for (int32 k = 0; k < 3; ++k) if (L == Skills[k]) I = k;
		L = Skills[Wrap(I + Dir, 3)];
	};
	// the menu camera turns to the robot whose row is being changed
	if (Row == ERobotMenuRow::BlueRobot || Row == ERobotMenuRow::BlueGear || Row == ERobotMenuRow::BlueFusion) MenuShowTeam = 0;
	else if (Row == ERobotMenuRow::RedRobot || Row == ERobotMenuRow::RedGear || Row == ERobotMenuRow::RedFusion) MenuShowTeam = 1;
	switch (Row)
	{
	case ERobotMenuRow::Mode: SetMode(ERobotMatchMode(Wrap(int32(Mode) + Dir, 6))); break;
	case ERobotMenuRow::Map: SetMapChoice(Wrap(MapChoice() + Dir, MapChoices)); break;
	case ERobotMenuRow::Objective: BattleRule = BattleRule==ERobotBattleRule::SectorControl?ERobotBattleRule::Elimination:ERobotBattleRule::SectorControl; break;
	case ERobotMenuRow::Rounds:
	{
		const int32 RoundCount = UE_ARRAY_COUNT(GWarRoundSteps), Cur = WarKillTarget();
		int32 I = 0;
		for (int32 k = 0; k < RoundCount; ++k) if (GWarRoundSteps[k] <= Cur) I = k;
		WarRounds = GWarRoundSteps[FMath::Clamp(I + Dir, 0, RoundCount - 1)];
		break;
	}
	case ERobotMenuRow::BlueRobot: StepPlayerRobot(Dir); break; // the garage robots, Random, then the presets
	case ERobotMenuRow::RedRobot:
	{
		EnemyPreset = Wrap(EnemyPreset + 1 + Dir, N + 1) - 1;
		const int32 KeepA = ShownA;
		ResolvePresets();
		ShownA = KeepA;
		if (State == ERobotMatchState::Menu) SpawnPreview();
		break;
	}
	case ERobotMenuRow::BlueGear: BlueGear = FMath::Clamp(BlueGear + Dir, 0, GearSteps - 1); if (State == ERobotMatchState::Menu) SpawnPreview(); break;
	case ERobotMenuRow::RedGear: RedGear = FMath::Clamp(RedGear + Dir, 0, GearSteps - 1); if (State == ERobotMatchState::Menu) SpawnPreview(); break;
	case ERobotMenuRow::BlueFusion: BlueFusion = Wrap(BlueFusion + Dir, FusionSteps()); if (State == ERobotMatchState::Menu) SpawnPreview(); break;
	case ERobotMenuRow::RedFusion: RedFusion = Wrap(RedFusion + Dir, FusionSteps()); if (State == ERobotMatchState::Menu) SpawnPreview(); break;
	case ERobotMenuRow::BlueSkill: StepSkill(BlueDifficulty); break;
	case ERobotMenuRow::RedSkill: StepSkill(Difficulty); break;
	default: break;
	}
}

const FRobotGaragePick* ARobotDuelGameMode::PlayerGaragePick() const
{
	if (PlayerGarage.IsEmpty() || bTestDuel || bUseCustomLoadouts) return nullptr;
	const FRobotGaragePick* Pick = GaragePicks.FindByPredicate([this](const FRobotGaragePick& P) { return P.Id == PlayerGarage; });
	if (!Pick || Pick->Preset != PlayerPreset) return nullptr;
	// in a match the robot flown is ShownA: another robot picked for a rematch on the results screen (RobotRematch.cpp)
	// is a preset, and the garage robot sits that match out
	return State == ERobotMatchState::Menu || ShownA == Pick->Preset ? Pick : nullptr;
}

void ARobotDuelGameMode::PickPlayerRobot(int32 Preset, const FString& Garage)
{
	if (bClientPresentation) return;
	const int32 N = URobotDuelDataSubsystem::D(this).Presets.Num();
	Preset = FMath::Clamp(Preset, -1, N - 1);
	const FString NewGarage = Preset >= 0 ? Garage : FString();
	if (Preset == PlayerPreset && NewGarage == PlayerGarage) return;
	const bool bSamePreset = Preset == PlayerPreset;
	PlayerPreset = Preset;
	PlayerGarage = NewGarage;
	++FRobotCosmetics::Revision; // another robot, another look: the preview and an online session follow
	const int32 KeepB = ShownB;
	ResolvePresets();
	ShownB = KeepB;
	if (State != ERobotMatchState::Menu) return;
	if (bSamePreset) RefreshPreviewLook(); // the same robot, dressed as the other one
	else SpawnPreview();
}

void ARobotDuelGameMode::StepPlayerRobot(int32 Dir)
{
	const int32 N = URobotDuelDataSubsystem::D(this).Presets.Num();
	const FRobotGaragePick* Now = PlayerGaragePick();
	int32 Preset = PlayerPreset;
	FString Garage;
	FRobotGarage::ChoiceAt(GaragePicks, N, FRobotGarage::ChoiceIndex(GaragePicks, N, Now ? Now->Id : FString(), PlayerPreset) + Dir, Preset, Garage);
	PickPlayerRobot(Preset, Garage);
}

void ARobotDuelGameMode::StartMatch()
{
	FRobotDiagnostics::Event(this,TEXT("match_begin"),MapName(MapChoice())+TEXT(" / ")+ModeName(Mode));
	if (bClientPresentation) return;
	if (IsOnlineHost()) { StartOnlineMatch(); return; }
	if (CampaignFight != INDEX_NONE && !bCampaignBoarding) { EnterMenu(); return; } // a campaign fight is fought once: the run goes on from its page
	ResetSimulationClock(true);
	ClearBattle();
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	EnsureArena();
	if (!D.Presets.IsValidIndex(ShownA) || !D.Presets.IsValidIndex(ShownB)) ResolvePresets();

	auto Pick = [&](int32 Idx) -> FRobotLoadout
	{
		if (!D.Presets.Num()) return FRobotLoadout();
		if (!D.Presets.IsValidIndex(Idx)) Idx = FMath::RandRange(0, D.Presets.Num() - 1);
		return D.Presets[Idx].Loadout;
	};
	const bool bWar = bLargeMap;
	const FRobotLoadout LoA = bUseCustomLoadouts ? PlayerLoadout : Pick(ShownA);
	const FRobotLoadout LoB = bUseCustomLoadouts ? EnemyLoadout : Pick(ShownB);
	const FMapDef& M = MapDefInPlay();
    const float TeamYaw=0.f;
    auto TeamPosition=[&](int32 Team,int32 Slot)
    {
        const float Sign=Team==0?-1.f:1.f;
        // wings alternate left / right of the leader in lanes 10 m apart (5 vs 5: +-10 m, then +-20 m)
        const float Lane=Slot?float((Slot+1)/2)*10.f*((Slot%2)?-1.f:1.f):0.f;
        return ARobotArena::ToUE(Lane*(Team==0?1.f:-1.f),Sign*(M.SpawnDistance+(Slot?1.f+float((Slot-1)/2)*0.6f:0.f)));
    };
	const bool bWatch = IsWatchMode();
	const FString AIName = SkillName(Difficulty) + TEXT(" AI");

	const FString NameA = bWatch ? (IsTeamBattle()?FString(TEXT("Blue 1")):FString::Printf(TEXT("Blue %s"), *SkillName(BlueDifficulty))) : FString(TEXT("You"));
	const FString NameB = IsTeamBattle()?TEXT("Red 1"):bWatch ? FString::Printf(TEXT("Red %s"), *SkillName(Difficulty)) : AIName;
	if (bWar)
	{
		// Salvage war: the war actor spawns both robots on their bare frames and pilots the AI sides
		FActorSpawnParameters WP;
		WP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		War = GetWorld()->SpawnActor<ARobotWar>(ARobotWar::StaticClass(), FTransform::Identity, WP);
		CampaignBeforeWar(); // a bot campaign fight: the robot the run carries, and the bots' gear step
		if (War) War->Begin(this, bWatch, LoA, LoB, BlueDifficulty, Difficulty, NameA, NameB);
	}
	ARobotPawn* A = bWar ? (Robots.Num() > 0 ? Robots[0].Get() : nullptr) : SpawnRobot(0, LoA, NameA, TeamPosition(0,0), TeamYaw);
	ARobotPawn* B = bWar ? (Robots.Num() > 1 ? Robots[1].Get() : nullptr) : SpawnRobot(1, LoB, NameB, TeamPosition(1,0), TeamYaw+PI);
	if (!A || !B) return;
	A->Enemy = B; B->Enemy = A;

	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (auto* Player = Cast<ARobotPlayerController>(PC)) Player->bInspectResults = false;
	auto MakeAI = [&](ARobotPawn* R, ARobotPawn* T, const FString& Level)
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ARobotAIController* AI = GetWorld()->SpawnActor<ARobotAIController>(ARobotAIController::StaticClass(), FTransform::Identity, P);
		AI->Possess(R);
		AI->Setup(T, Level);
		AI->SetControlRotation(FRotator(-12.f, FMath::RadiansToDegrees(R->TorsoYaw), 0.f));
		AIs.Add(AI);
	};
	if (!bWar)
	{
		if (bWatch) MakeAI(A, B, BlueDifficulty);
		else if (PC)
		{
			PC->Possess(A);
			PC->SetControlRotation(FRotator(-12.f, FMath::RadiansToDegrees(TeamYaw), 0.f));
		}
		MakeAI(B, A, Difficulty);
		if (IsTeamBattle())
		{
			// Keep leaders at indices 0/1 for existing inspection and HUD consumers.
			// The wings start in separate lanes, behind their leader and clear of cover.
			for (int32 Slot=1;Slot<TeamSize();++Slot)
			{
				auto* Ally=SpawnRobot(0,LoA,bWatch?FString::Printf(TEXT("Blue %d"),Slot+1):FString::Printf(TEXT("Blue wing %d"),Slot),TeamPosition(0,Slot),TeamYaw);
				auto* Enemy=SpawnRobot(1,LoB,FString::Printf(TEXT("Red %d"),Slot+1),TeamPosition(1,Slot),TeamYaw+PI);
				if(Ally && Enemy){Ally->Enemy=Enemy;Enemy->Enemy=Ally;MakeAI(Ally,Enemy,BlueDifficulty);MakeAI(Enemy,Ally,Difficulty);}
			}
		}
	}

	if(IsTeamBattle() && Robots.Num()!=TeamSize()*2){UE_LOG(LogTemp,Error,TEXT("TEAM_BATTLE could not spawn all %d robots"),TeamSize()*2);EnterMenu();return;}
	CampaignAfterWar(); // the carried robot's damage
	State = ERobotMatchState::Countdown;
	// The existing countdown keeps movement and firing inactive while everyone
	// spends the same opening budget. Ordinary fixed-loadout duels still use 3s.
	Countdown = War ? FRobotOpeningLoadout::PreparationSeconds(D.War) : 3.f;
	MatchTime = 0.f;
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
	{
		C->bFighting = false;
		C->LogLines.Reset();
		C->Floaters.Reset();
		C->Log(FString::Printf(TEXT("%s (%s) vs %s (%s)"), *A->RobotName, *D.Chassis.FindRef(LoA.Chassis).Name, *B->RobotName, *D.Chassis.FindRef(LoB.Chassis).Name));
		const int32 Ts=TeamSize();
		if(IsTeamBattle() && !bWar) C->Log(bWatch?FString::Printf(TEXT("%d vs %d AI vs AI: %d AI pilots. Team elimination; no respawns."),Ts,Ts,Ts*2):FString::Printf(TEXT("%d vs %d: you + %d allied AI. Eliminate the enemy team; no respawns."),Ts,Ts,Ts-1),FLinearColor(.55f,.8f,1.f));
		if (bWar && IsTeamBattle()) C->Log(bWatch?FString::Printf(TEXT("%d vs %d AI vs AI: %d AI pilots earn credits, shop and respawn independently."),Ts,Ts,Ts*2):FString::Printf(TEXT("%d vs %d: you + %d allied AI. Each robot earns credits and shops independently; all %d respawn."),Ts,Ts,Ts-1,Ts*2),FLinearColor(.55f,.8f,1.f));
		if (bWar && bWinterMap) C->Log(TEXT("Frostpeak Pass: three points behind the rock: the Avalanche Relay on the saddle, the Glacier Works, the Old Mine. The ice chimney and the adit cut through the massifs. A whiteout comes off the glacier every few minutes: use it to change flank."),FLinearColor(.75f,.9f,1.f));
		if (bWar && bDesertMap) C->Log(TEXT("Cinderwake: salvage the core breach, drive well and rig. Wind-blown dust reduces visibility."),FLinearColor(1.f,.8f,.5f));
		if (bWar && bTropicalMap) C->Log(TEXT("Coral Cove: battery, relay, temple. Flank through the sluices."),FLinearColor(.55f,.95f,.9f));
		if (IsSectorControl()) C->Log(TEXT("SECTOR CONTROL: hold a majority to drain enemy reserves. Stand inside a beacon to capture; enemies contest it. Kills still earn credits."), FLinearColor(1.f,.88f,.54f));
		if (bWar && bMarsMap) C->Log(TEXT("MARS 2230: hold the loading pad, the pump station and the research module. Dust fronts cut sight."),FLinearColor(1.f,.68f,.42f));
		if (bWar && !IsSectorControl() && !bWinterMap && !bDesertMap && !bTropicalMap && !bMarsMap) C->Log(FString::Printf(TEXT("Salvage war: earn credits near the centre, shop under the blue domes (B). First to %d kills wins."), WarKillTarget()), FLinearColor(1.f, 0.88f, 0.54f));
	}
	bWatchCockpit = false; // a new match starts outside, whatever camera the last one ended on
	if (bWatch) { WatchCam = ERobotWatchCam::Overview; UpdateSpectator(0.f, true); }
	ApplyViewTarget();
	if (bTestDuel)
	{
		if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
			C->Log(FString::Printf(TEXT("Test duel on %s. Blue: %s. Red: %s. No perks, fusion or rewards."), *FRobotArenaLayout::Name(D, ArenaLayout), *KitName(TestKitInPlay[0]), *KitName(TestKitInPlay[1])), FLinearColor(1.f, 0.88f, 0.54f));
	}
	else if (!bWar) BeginDuelPerks(); // the war has its own perk rounds every couple of minutes
}

int32 ARobotDuelGameMode::AliveOnTeam(int32 Team)const
{
	int32 Count=0;for(const ARobotPawn* R:Robots)if(IsValid(R) && R->Team==Team && !R->IsOut())++Count;return Count;
}
ARobotPawn* ARobotDuelGameMode::TeamRobot(int32 Team)const
{
	for(ARobotPawn* R:Robots)if(IsValid(R) && R->Team==Team && !R->IsOut())return R;
	for(ARobotPawn* R:Robots)if(IsValid(R) && R->Team==Team)return R;
	return nullptr;
}
bool ARobotDuelGameMode::IsPlayerSpectating()const
{
	return !IsWatchMode() && State!=ERobotMatchState::Menu && ((IsOnlineHost() || bClientPresentation) ? (!LocalRobot() || LocalRobot()->IsOut()) : (IsTeamBattle() && Robots.IsValidIndex(0) && Robots[0] && Robots[0]->IsOut()));
}

void ARobotDuelGameMode::SetWatchCam(ERobotWatchCam Cam)
{
	if (Cam == ERobotWatchCam::Free && WatchCam != Cam && FreeCam)
		if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
			if (PC->PlayerCameraManager) FreeCam->SetActorLocationAndRotation(PC->PlayerCameraManager->GetCameraLocation(), PC->PlayerCameraManager->GetCameraRotation());
	if (Cam == ERobotWatchCam::Overview || Cam == ERobotWatchCam::Free) bWatchCockpit = false; // the outside cameras leave the cabin
	WatchCam = Cam;
	ApplyViewTarget();
}

void ARobotDuelGameMode::ToggleWatchCockpit()
{
	if (bWatchCockpit) { bWatchCockpit = false; ApplyViewTarget(); return; }
	if (State != ERobotMatchState::Countdown && State != ERobotMatchState::Fight) return;
	if (!ViewedRobot())
	{
		// from the overview or the free camera: sit in a robot of your own side, the one the camera follows first
		const ARobotPawn* Mine = LocalRobot();
		ARobotPawn* Seat = TeamRobot(Mine ? Mine->Team : 0);
		if (!Seat) return;
		InspectionRobot = Seat;
		WatchCam = ERobotWatchCam::FollowRobot;
	}
	bWatchCockpit = true;
	ApplyViewTarget();
}

ARobotPawn* ARobotDuelGameMode::WatchedCabin() const
{
	if (!bWatchCockpit || (State != ERobotMatchState::Countdown && State != ERobotMatchState::Fight)) return nullptr;
	if (!IsWatchMode() && !IsPlayerSpectating()) return nullptr; // a pilot in the fight sees from their own robot
	if (WatchCam == ERobotWatchCam::Overview || WatchCam == ERobotWatchCam::Free) return nullptr;
	ARobotPawn* R = ViewedRobot();
	return IsValid(R) && !R->IsActorBeingDestroyed() && R->Parts.Num() > 0 && R->TorsoPivot ? R : nullptr;
}

ARobotPawn* ARobotDuelGameMode::ViewedRobot() const
{
	if (WatchCam == ERobotWatchCam::FollowBlue) return TeamRobot(0);
	if (WatchCam == ERobotWatchCam::FollowRed) return TeamRobot(1);
	return WatchCam == ERobotWatchCam::FollowRobot ? InspectionRobot.Get() : nullptr;
}

void ARobotDuelGameMode::CycleInspectionRobot(int32 Direction)
{
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!C) return;
	TArray<ARobotPawn*> Available = C->AllRobots();
	Available.RemoveAll([](ARobotPawn* R) { return !IsValid(R) || R->IsActorBeingDestroyed(); });
	Available.Sort([](const ARobotPawn& A, const ARobotPawn& B) { return A.GetUniqueID() < B.GetUniqueID(); });
	if (Available.IsEmpty()) return;
	int32 Index = Available.IndexOfByKey(ViewedRobot());
	Index = Index == INDEX_NONE ? (Direction < 0 ? Available.Num() - 1 : 0) : (Index + Direction + Available.Num()) % Available.Num();
	InspectionRobot = Available[Index];
	SetWatchCam(ERobotWatchCam::FollowRobot);
}

FString ARobotDuelGameMode::InspectionCameraLabel() const
{
	if (WatchCam == ERobotWatchCam::Free) return TEXT("Free camera");
	if (const ARobotPawn* R = ViewedRobot()) return R->RobotName;
	return TEXT("Overview");
}

void ARobotDuelGameMode::ApplyViewTarget()
{
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (!PC) return;
	AActor* Target = nullptr;
	ARobotPawn* Cabin = State == ERobotMatchState::Menu ? nullptr : WatchedCabin();
	if (State == ERobotMatchState::Menu) Target = SpecCam;
	else if (Cabin) Target = Cabin; // its cabin draws the picture from the pilot's seat (URobotCockpitComponent)
	else if (IsWatchMode() || IsPlayerSpectating() || IsSimulationPaused() || State == ERobotMatchState::Over) Target = WatchCam == ERobotWatchCam::Free ? FreeCam : SpecCam;
	else Target = PC->GetPawn();
	// the cabin is cut to at once, so it can be asked for again whenever something else took the view
	if (Target && (LastView != Target || PC->GetViewTarget() == PC || (Cabin && PC->GetViewTarget() != Cabin)))
	{
		// A world-time camera blend cannot advance while the simulation is paused.
		// Robot orbiting already interpolates in real time; the free camera starts at the current pose.
		const bool bInspectionView = State == ERobotMatchState::Menu || State == ERobotMatchState::Over || IsWatchMode() || IsPlayerSpectating() || IsSimulationPaused();
		PC->SetViewTargetWithBlend(Target, bInspectionView ? 0.f : 0.5f, VTBlend_Cubic);
		LastView = Target;
	}
}

void ARobotDuelGameMode::UpdateSpectator(float Dt, bool bSnap)
{
	if (!SpecCam) return;
	FVector Mid(0.f, 0.f, 250.f);
	float Dist = 1900.f, Pitch = -11.f, Yaw = MenuOrbit + 200.f;
	if (State != ERobotMatchState::Menu)
	{
		// frame both robots; once one is down, close in on the other
		TArray<const ARobotPawn*> Up;
		for (const ARobotPawn* R : Robots) if (R && !R->IsOut()) Up.Add(R);
		if (Up.Num() == 0) for (const ARobotPawn* R : Robots) if (R) Up.Add(R);
		if (Up.Num() >= 2)
		{
			FBox Bounds(ForceInit);for(const ARobotPawn* R:Up)Bounds+=R->GetActorLocation();
			Mid = Bounds.GetCenter() + FVector(0, 0, 200.f);
			Dist = FMath::Clamp(float((Bounds.Max-Bounds.Min).Size2D()) * 0.8f + 1500.f, 1800.f, bLargeMap ? 16000.f : 7000.f);
		}
		else if (Up.Num() == 1) { Mid = Up[0]->GetActorLocation() + FVector(0, 0, 200.f); Dist = 1600.f; }
		Dist *= WatchZoom;
		Pitch = -22.f;
		Yaw = WatchYaw;
		if (ARobotPawn* Focus = ViewedRobot()) { Mid = Focus->TorsoPos(); Dist = 850.f * WatchZoom; Pitch = -12.f; }
	}
	if (State == ERobotMatchState::Menu)
	{
		// The menu frames one preview robot from the front: the side whose row was changed last (MenuShowTeam).
		// An orbit round the arena centre showed whichever robot happened to face the camera.
		ARobotPawn* Show = nullptr;
		for (ARobotPawn* R : Robots) if (R && R->Team == MenuShowTeam) { Show = R; break; }
		if (!Show) for (ARobotPawn* R : Robots) if (R) { Show = R; break; }
		float ShiftDeg = 0.f;
		if (bMenuMapOverview || !Show)
		{
			const float RadiusCm = MapDefInPlay().Radius * 100.f;
			Mid = FVector(0.f, 0.f, FRobotGround::Z(0.f, 0.f) + 200.f);
			Dist = FMath::Clamp(RadiusCm * 1.35f, 3000.f, 26000.f);
			Pitch = -24.f;
			Yaw = bMenuMapOverview ? 215.f : MenuOrbit + 200.f;
		}
		else
		{
			Mid = Show->TorsoPos();
			Dist = 1500.f;
			Pitch = -5.f;
			// stand in front of the robot, a little to its outer side, and sway slowly
			Yaw = FMath::RadiansToDegrees(Show->TorsoYaw) + 180.f + (Show->Team == 0 ? 16.f : -16.f) + FMath::Sin(MenuOrbit * 0.1f) * 10.f;
			const float HalfFov = FMath::DegreesToRadians(SpecCam->GetCameraComponent()->FieldOfView * 0.5f);
			ShiftDeg = FMath::RadiansToDegrees(FMath::Atan(MenuCamShift * 2.f * FMath::Tan(HalfFov)));
		}
		FVector Want = Mid - FRotator(Pitch, Yaw, 0.f).Vector() * Dist;
		Want.Z = FMath::Max(Want.Z, FRobotGround::Z(Want.X, Want.Y) + 160.f);
		if (!bMenuMapOverview && Show)
		{
			// Hills and scenery between the camera and the robot: look from higher up until the line is clear
			// (the terrain is checked by height, the robots slide over it without collision), then from closer.
			static const float Pitches[] = { -5.f, -14.f, -24.f, -36.f, -50.f };
			static const float Dists[] = { 1500.f, 1150.f, 900.f };
			bool bFound = false;
			for (float Turn : {0.f,-25.f,25.f,-50.f,50.f,180.f})
			{
				if (bFound) break;
				for (int32 d = 0; d < 3 && !bFound; ++d)
					for (int32 p = 0; p < 5 && !bFound; ++p)
					{
							FVector Try = Mid - FRotator(Pitches[p], Yaw+Turn, 0.f).Vector() * Dists[d];
						Try.Z = FMath::Max(Try.Z, FRobotGround::Z(Try.X, Try.Y) + 160.f);
							if (RobotMenuPreview::CameraClear(Show,Try)) { Want = Try; bFound = true; }
					}
			}
			if (!bFound) Want = Mid - FRotator(-50.f, Yaw, 0.f).Vector() * 900.f;
			UE_LOG(LogTemp, Verbose, TEXT("MENU_CAM robot=%s cam=%s found=%d ground=%.0f"), *Mid.ToCompactString(), *Want.ToCompactString(), bFound ? 1 : 0, FRobotGround::Z(Mid.X, Mid.Y));
		}
		FVector Loc = bSnap ? Want : FMath::VInterpTo(SpecCam->GetActorLocation(), Want, Dt, 3.f);
		// A blend between two clear views can still pass through a crate or wall.
		if (!bMenuMapOverview && Show && !RobotMenuPreview::CameraClear(Show,Loc)) Loc=Want;
		FRotator Look = (Mid - Loc).Rotation();
		Look.Yaw -= ShiftDeg; // look left of the robot so it stands right of centre, clear of the menu column
		SpecCam->SetActorLocationAndRotation(Loc, bSnap ? Look : FMath::RInterpTo(SpecCam->GetActorRotation(), Look, Dt, 5.f));
		return;
	}
	FVector Want = Mid - FRotator(Pitch, Yaw, 0.f).Vector() * Dist;
	Want.Z = FMath::Max(Want.Z, 300.f);
	const FVector Loc = bSnap ? Want : FMath::VInterpTo(SpecCam->GetActorLocation(), Want, Dt, 2.5f);
	const FVector LookAt = Mid;
	const FRotator Look = (LookAt - Loc).Rotation();
	SpecCam->SetActorLocationAndRotation(Loc, bSnap ? Look : FMath::RInterpTo(SpecCam->GetActorRotation(), Look, Dt, 5.f));
}

void ARobotDuelGameMode::Tick(float Dt)
{
	Super::Tick(Dt);
	FRobotCodex::Observe(this); // the local player's own fused guns, for their own profile
	FRobotGarage::Observe(this); // the garage robot in play: its record and the shop steps taken, for the same profile
	if (IsOnlineHost()) SyncNetState();
	const float CameraDt = FMath::Clamp(float(FApp::GetDeltaTime()), 0.f, 0.1f);
	const bool bPaused = IsSimulationPaused();
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!C) return;
	if (State == ERobotMatchState::Menu)
	{
		MenuOrbit += Dt * 5.f;
		UpdateSpectator(Dt);
		ApplyViewTarget(); // a robot destroyed in the frame it was possessed leaves the view on the controller
		return;
	}
	if (!bPaused) TickPerks(State == ERobotMatchState::Fight ? Dt : CameraDt);
	if (!bPaused && State == ERobotMatchState::Countdown && !(IsOnlineHost() ? OnlinePerksPending() : (Perk.bOpen && !Perk.bWar))) // the countdown waits for the battle-start pick
	{
		Countdown -= CameraDt;
		if (Countdown <= 0.f) { State = ERobotMatchState::Fight; C->bFighting = true; C->Log(TEXT("Fight!"), FLinearColor(1.f, 0.88f, 0.54f)); NetSeatWaitingGuests(); } // a guest who joined during the countdown flies from the first second
	}
	else if (!bPaused && State == ERobotMatchState::Fight)
	{
		MatchTime += Dt;
	}
	if (IsWatchMode() || IsPlayerSpectating() || bPaused || State == ERobotMatchState::Over)
	{
		if (!bPaused && WatchCam == ERobotWatchCam::Overview) {auto* PC=Cast<ARobotPlayerController>(GetWorld()->GetFirstPlayerController());if(!PC || !FRobotAimZoom::Active(*PC))WatchYaw += CameraDt * 3.f;}
		UpdateSpectator(CameraDt);
		// the robots' own follow cameras turn with their torsos
		for (ARobotAIController* AI : AIs)
			if (AI && AI->GetPawn())
				if (const ARobotPawn* R = Cast<ARobotPawn>(AI->GetPawn()))
					AI->SetControlRotation(FMath::RInterpTo(AI->GetControlRotation(), FRotator(-12.f, FMath::RadiansToDegrees(R->TorsoYaw), 0.f), CameraDt, 3.f));
		ApplyViewTarget();
	}
	else ApplyViewTarget();
}

void ARobotDuelGameMode::OnRobotOut(ARobotPawn* Robot, const FString& Reason)
{
	if(RobotMenuSession::Active(this))return; // isolated training, no match result or rewards
	if (War) { if (State != ERobotMatchState::Menu) War->OnRobotOut(Robot, Reason); return; } // a kill scores, the loser respawns
	if(IsTeamBattle() && State!=ERobotMatchState::Menu && State!=ERobotMatchState::Over && Robots.Contains(Robot))
	{
		if(AliveOnTeam(Robot->Team)==0){EndMatch(Robot,Robot->Team==0?TEXT("Blue team wiped out"):TEXT("Red team wiped out"));return;} // both teams read it (issue #172)
		for(ARobotPawn* R:Robots)if(R && !R->IsOut() && (!R->Enemy.IsValid() || R->Enemy->IsOut()))
		{
			ARobotPawn* Closest=nullptr;double Best=TNumericLimits<double>::Max();
			for(ARobotPawn* Candidate:Robots)if(Candidate && Candidate->Team!=R->Team && !Candidate->IsOut())
			{
				const double Distance=FVector::DistSquared2D(R->GetActorLocation(),Candidate->GetActorLocation());
				if(Distance<Best){Best=Distance;Closest=Candidate;}
			}
			R->Enemy=Closest;
		}
		if(IsPlayerSpectating() && (Robot==Robots[0] || ViewedRobot()==Robot))
		{
			if(auto* PC=GetWorld()->GetFirstPlayerController())PC->UnPossess();
			InspectionRobot=TeamRobot(0);SetWatchCam(ERobotWatchCam::FollowRobot);UpdateSpectator(0.f,true);ApplyViewTarget();
		}
		return;
	}
	if (State != ERobotMatchState::Menu && Robots.Contains(Robot)) EndMatch(Robot, Reason);
}

void ARobotDuelGameMode::EndMatch(ARobotPawn* Loser, const FString& Reason)
{
	if (bClientPresentation) return;
	if (State == ERobotMatchState::Over || State == ERobotMatchState::Menu) return;
	if(IsTeamBattle() && !War && Loser && AliveOnTeam(Loser->Team)>0)return;
	State = ERobotMatchState::Over;
	RematchPlayed = RematchPick(); // the results screen marks a different robot picked for the rematch
	for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)
		if(auto* PC=Cast<ARobotPlayerController>(It->Get()))FRobotPartLockTelemetry::ReportMatchEnd(*PC);
	EndReason = Reason;
	Winner = Robots.Num() == 2 ? (Robots[0] == Loser ? Robots[1] : Robots[0]) : nullptr;
	if(War) { WinningTeam=Loser?1-Loser->Team:WinningTeam;Winner=TeamRobot(WinningTeam); }
	else if(IsTeamBattle())
	{
		WinningTeam=Loser?1-Loser->Team:INDEX_NONE;Winner=TeamRobot(WinningTeam);
		EndReason=WinningTeam==0?TEXT("Blue team eliminated all three enemies"):TEXT("Red team eliminated your team");
	}
	else WinningTeam=Winner?Winner->Team:INDEX_NONE;
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
	{
		C->bFighting = false;
		if (Winner) C->Log(FString::Printf(TEXT("%s wins: %s"), *Winner->RobotName, *Reason), FLinearColor(1.f, 0.88f, 0.54f));
	}
	// pilot experience for the person at this PC (offline or host); online clients award themselves from the replicated result
	AwardLocalPlayer();
	FinishCampaignFight(); // after the match's own reward: the run takes the robot on, or ends and pays
}
