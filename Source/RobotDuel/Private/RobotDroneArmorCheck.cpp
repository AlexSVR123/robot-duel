// rd.DroneArmorCheck: drone armour on real actors (docs/BALANCE.md). A drone of a robot with a tier III gun gets the tier
// factor, rd.DroneArmor 0 gives the authored hit points back, the robot's shield, reactive armour and deflector perks reach
// a drone built before they were taken, a real laser hitscan reaches the hull, kamikaze drones get no modules, and a
// shot-down drone is counted for the bot match line.
#include "RobotModules.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotDuelData.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING
namespace
{
	void Run(const TArray<FString>& Args, UWorld* W)
	{
		if (!W) return;
		int32 Passed = 0, Failed = 0;
		auto Check = [&](bool Ok, const FString& Name) { Ok ? ++Passed : ++Failed; UE_LOG(LogTemp, Display, TEXT("DRONE_ARMOR_CHECK %s: %s"), Ok ? TEXT("PASS") : TEXT("FAIL"), *Name); };
		auto* G = W->GetAuthGameMode<ARobotDuelGameMode>();
		if (!G) return;
		G->EnterMenu(); G->SetMapChoice(0); G->SetMode(ERobotMatchMode::Watch); G->bUseCustomLoadouts = true;
		FRobotLoadout Lo; Lo.Chassis = TEXT("brawler"); Lo.Legs = TEXT("walker"); Lo.Reactor = TEXT("standard"); Lo.Armor = TEXT("light"); Lo.Weapons.Add(TEXT("armL"), TEXT("mg"));
		G->PlayerLoadout = G->EnemyLoadout = Lo; G->StartMatch(); G->FinishPerks(); G->Countdown = 0; G->Tick(.016f); G->SetActorTickEnabled(false);
		for (ARobotPawn* P : G->Robots) { P->SetActorTickEnabled(false); P->bSafe = false; if (auto* C = P->GetController()) C->SetActorTickEnabled(false); if (auto* M = URobotModuleComponent::Of(P)) M->SetComponentTickEnabled(false); }
		for (TActorIterator<ARobotDrone> It(W); It; ++It) It->Destroy();
		// watch mode may hand out a preset robot and random perks: make both robots plain tier 0 MG robots without modules
		const FRobotDuelData& Dd = URobotDuelDataSubsystem::D(W);
		for (ARobotPawn* P : G->Robots) if (P)
		{
			P->Stats.Modules.Reset();
			for (FRobotWeapon& Wp : P->Weapons) { Wp.Fit.Def = Dd.Weapons.FindChecked(TEXT("mg")); Wp.Fit.Damage = Wp.Fit.Def.Damage; }
		}
		ARobotPawn* Shooter = G->Robots[0].Get();
		ARobotPawn* Owner = G->Robots[1].Get();
		Shooter->Place(FVector2D(50000, 50000), 0); Owner->Place(FVector2D(54000, 50000), PI);
		const FRobotDuelData& D = URobotDuelDataSubsystem::D(W);
		const FDroneArmorRules& A = D.Rules.DroneArmor;
		const FVector Spot(52000, 50000, 1500), Origin(50000, 50000, 1500);
		FModuleMk Mk; Mk.Hp = 40.f;
		auto Spawn = [&](ERobotDroneKind K) { auto* Dr = W->SpawnActor<ARobotDrone>(); Dr->Init(Owner, K, Mk, 0); Dr->SetActorTickEnabled(false); Dr->SetActorLocation(Spot); return Dr; };
		FRobotWeapon& Gun = Owner->Weapons[0];

		// gear factor
		ARobotDrone* Base = Spawn(ERobotDroneKind::Gun);
		Check(FMath::IsNearlyEqual(Base->MaxHp, 40.f, .01f) && Base->Hp == Base->MaxHp, TEXT("a tier 0 gun at MK0 keeps the authored hit points"));
		Base->Destroy();
		FString Top;
		for (const TPair<FString, FWeaponDef>& Wp : D.Weapons) if (Wp.Value.FuseTier == 3) { Top = Wp.Key; break; }
		Check(!Top.IsEmpty(), TEXT("the data has a tier III gun"));
		if (!Top.IsEmpty()) { Gun.Fit.Def = D.Weapons.FindChecked(Top); Gun.Fit.Damage = Gun.Fit.Def.Damage * 1.2f; }
		ARobotDrone* Tough = Spawn(ERobotDroneKind::Gun);
		const float Want = 40.f * ARobotDrone::GearScale(A, 3, 1.2f);
		Check(FMath::IsNearlyEqual(Tough->MaxHp, Want, .05f) && Tough->MaxHp > 40.f, FString::Printf(TEXT("a tier III gun at +20%% makes a %.0f hit point drone (%.0f expected)"), Tough->MaxHp, Want));
		Tough->Destroy();
		IConsoleVariable* Switch = IConsoleManager::Get().FindConsoleVariable(TEXT("rd.DroneArmor"));
		Check(Switch != nullptr, TEXT("rd.DroneArmor exists"));
		if (Switch)
		{
			Switch->Set(0, ECVF_SetByCode);
			ARobotDrone* Off = Spawn(ERobotDroneKind::Gun);
			Check(FMath::IsNearlyEqual(Off->MaxHp, 40.f, .01f), TEXT("rd.DroneArmor 0 gives the authored hit points back"));
			Off->Destroy();
			Switch->Set(1, ECVF_SetByCode);
		}

		// defensive perks taken after the drone was built
		ARobotDrone* Dr = Spawn(ERobotDroneKind::Gun);
		Check(Dr->Guard.FieldHp == 0.f && Dr->Guard.Cut == 0.f && Dr->Guard.Glance == 0.f, TEXT("a robot without defensive modules gives its drone none"));
		Owner->AddPerk(TEXT("shield"), 3); Owner->AddPerk(TEXT("reactiveArmor"), 3); Owner->AddPerk(TEXT("deflector"), 3);
		const FFittedModule* Sh = Owner->Stats.Mod(TEXT("shield"));
		const FFittedModule* Era = Owner->Stats.Mod(TEXT("reactiveArmor"));
		const FFittedModule* Def = Owner->Stats.Mod(TEXT("deflector"));
		Dr->RefreshGuard();
		Check(Sh && FMath::IsNearlyEqual(Dr->Guard.FieldHp, Sh->S.Hp * A.FieldShare, .01f), TEXT("the drone takes up a share of the robot's new field, full"));
		Check(Era && FMath::IsNearlyEqual(Dr->Guard.Cut, Era->S.Cut, .001f) && !Dr->Guard.bReactiveSpent, TEXT("the drone carries a reactive charge"));
		Check(Def && FMath::IsNearlyEqual(Dr->Guard.Glance, FMath::Min(.9f, Def->S.Ric * A.DeflectChance), .001f), TEXT("the drone gets the deflector's glance chance"));
		const float Field = Dr->Guard.FieldHp, Full = Dr->Hp;
		Dr->Hurt(FMath::Min(Field * .5f, A.ReactiveMin - 1.f), Shooter, TEXT("shell"));
		Check(Era && Dr->Hp == Full && Dr->Guard.FieldHp < Field && !Dr->Guard.bReactiveSpent, TEXT("a light blast is soaked by the drone's field"));
		const float Left = Dr->Guard.FieldHp;
		Dr->Hurt(200.f, Shooter, TEXT("shell")); // shells never glance
		const float Expect = FMath::Max(0.f, 200.f * (1.f - (Era ? Era->S.Cut : 0.f)) - Left);
		Check(Dr->Guard.bReactiveSpent && Dr->Guard.FieldHp <= .01f && FMath::IsNearlyEqual(Full - Dr->Hp, Expect, .05f), FString::Printf(TEXT("a heavy hit sets the charge off, breaks the field and does %.1f to the hull (%.1f expected)"), Full - Dr->Hp, Expect));
		const float BeforeLaser = Dr->Hp;
		auto* Combat = URobotCombatSubsystem::Get(W);
		FRobotShot Shot; Shot.Def = D.Weapons.FindChecked(TEXT("laser")); Shot.Damage = 5.f; Shot.Pen = 20.f; Shot.bNoMods = true;
		Combat->Hitscan(Shooter, Shot, Origin, FVector::ForwardVector);
		Check(Dr->bAlive && Dr->Hp < BeforeLaser, TEXT("a real laser hitscan reaches the hull once the field is down"));

		// kamikaze drones: the hit point factor, no modules
		ARobotDrone* Kz = Spawn(ERobotDroneKind::Kamikaze);
		Check(Kz->MaxHp > 40.f && (A.bKamikazeModules || (Kz->Guard.FieldHp == 0.f && Kz->Guard.Cut == 0.f)), TEXT("a kamikaze drone gets the gear factor but not the modules"));
		Kz->bAlive = false; Kz->Destroy();

		// the bot match counter
		URobotModulesSubsystem* MS = URobotModulesSubsystem::Get(W);
		MS->Downs.Reset();
		Dr->Guard.FieldHp = 0.f;
		Dr->Hurt(100000.f, Shooter, TEXT("bullet"));
		Check(!Dr->bAlive && MS->Downs.Num() == 1 && MS->Downs[0].OwnerTier == 3 && MS->Downs[0].KillerTier == 0 && MS->Downs[0].Team == Owner->Team && MS->Downs[0].Ttk >= 0.f, TEXT("a shot-down drone is counted with its owner's and killer's tiers"));

		UE_LOG(LogTemp, Display, TEXT("DRONE_ARMOR_CHECK_COMPLETE passed=%d failed=%d"), Passed, Failed);
		if (Args.Contains(TEXT("quit"))) FPlatformMisc::RequestExit(false);
	}
	FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.DroneArmorCheck"), TEXT("Drone armour on real actors: gear factor, rd.DroneArmor switch, shield / reactive / deflector perks, a real laser hit, kamikaze drones, the bot match counter. [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
