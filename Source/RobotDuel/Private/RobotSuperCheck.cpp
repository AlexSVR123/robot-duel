// rd.SuperCheck: every new superpower fired in a live duel scene, with its effect checked.
// Run headless: UnrealEditor-Cmd <uproject> /Game/Maps/Arena -game -nullrhi -unattended -nosound -ExecCmds="rd.SuperCheck quit"
#include "RobotPawn.h"
#include "RobotSuperActors.h"
#include "RobotSuperClock.h"
#include "RobotCombat.h"
#include "RobotDuelGameMode.h"
#include "RobotAIController.h"
#include "RobotModules.h"
#include "RobotPerception.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING
struct FRobotSuperCheck
{
	static void Run(const TArray<FString>& Args, UWorld* W)
	{
		if (!W) return;
		int32 Passed = 0, Failed = 0;
		auto Check = [&](bool bOk, const FString& Name) { bOk ? ++Passed : ++Failed; UE_LOG(LogTemp, Display, TEXT("SUPER_CHECK %s: %s"), bOk ? TEXT("PASS") : TEXT("FAIL"), *Name); };
		ARobotDuelGameMode* G = W->GetAuthGameMode<ARobotDuelGameMode>();
		if (!G) { UE_LOG(LogTemp, Error, TEXT("SUPER_CHECK no game mode")); return; }
		G->EnterMenu(); G->SetMapChoice(0); G->SetMode(ERobotMatchMode::Watch); G->bUseCustomLoadouts = true;
		FRobotLoadout Lo; Lo.Chassis = TEXT("brawler"); Lo.Legs = TEXT("walker"); Lo.Reactor = TEXT("standard"); Lo.Armor = TEXT("light"); Lo.Weapons.Add(TEXT("armL"), TEXT("mg"));
		G->PlayerLoadout = G->EnemyLoadout = Lo; G->StartMatch(); G->Countdown = 0; G->Tick(.016f); G->SetActorTickEnabled(false);
		URobotCombatSubsystem* C = URobotCombatSubsystem::Get(W);
		if (!C || G->Robots.Num() < 2) { UE_LOG(LogTemp, Error, TEXT("SUPER_CHECK no duel")); return; }
		ARobotPawn* R = G->Robots[0].Get();
		ARobotPawn* T = G->Robots[1].Get();
		for (ARobotPawn* P : G->Robots)
		{
			P->SetActorTickEnabled(false); P->bSafe = false;
			if (AController* Ctl = P->GetController()) Ctl->SetActorTickEnabled(false);
			if (URobotModuleComponent* M = URobotModuleComponent::Of(P)) M->SetComponentTickEnabled(false);
			P->Stats.Speed = P->Stats.Accel = 0.f;
		}
		for (TActorIterator<ARobotDrone> It(W); It; ++It) It->Destroy();
		const FRobotDuelData& D = URobotDuelDataSubsystem::D(W);
		auto Arm = [&](ARobotPawn* P, const TCHAR* Id)
		{
			P->SuperId = Id; P->SuperDef = D.Supers.FindChecked(Id); P->SuperCd = 0.f; P->SuperBusy = 0.f;
			P->SuperCharges = P->SuperMaxCharges(); P->SuperCredit = 0.f; P->Input = FRobotInput();
		};
		auto Fire = [&](ARobotPawn* P) { P->Enemy = P == R ? T : R; P->UseSuper(); };
		auto Stand = [&](float GapM)
		{
			R->Place(FVector2D(50000.f, 50000.f), 0.f); T->Place(FVector2D(50000.f + GapM * RD_M, 50000.f), PI);
			for (ARobotPawn* P : { R, T }) { P->Vel = FVector::ZeroVector; P->SpotT = P->MarkT = P->SlowT = P->CloakT = 0.f; P->SlowMult = 1.f; P->AimTarget = FRobotAimTarget(); }
		};
		auto TorsoHit = [&](ARobotPawn* Victim, ARobotPawn* Shooter, float Raw)
		{
			FRobotPart& Torso = Victim->Torso();
			const float Before = Torso.Hp;
			FArmorResult Out;
			C->DamagePart(Victim, TEXT("torso"), Raw, 0.f, -1.f, Shooter, nullptr, false, Out);
			const float Took = Before - Victim->Torso().Hp;
			Victim->Torso().Hp = Before;
			return Took;
		};
		FRobotShot Mg;
		Mg.Def = D.Weapons.FindChecked(TEXT("mg")); Mg.Def.Spread = 0.f; Mg.Damage = 30.f; Mg.Pen = Mg.Def.Pen; Mg.bNoMods = true;

		// ---- Spotter
		Stand(60.f); Arm(R, TEXT("spotter")); Fire(R);
		Check(T->SpotT > 0.f, TEXT("spotter reveals an enemy 60 m away"));
		Check(T->MarkT > 0.f, TEXT("spotter marks the enemy it fights"));
		T->CloakT = 3.f;
		Check(!T->IsCamoHidden(), TEXT("camo does not hide a spotted robot"));
		T->CloakT = 0.f;
		const float Marked = TorsoHit(T, R, 40.f);
		T->MarkT = 0.f;
		const float Plain = TorsoHit(T, R, 40.f);
		Check(Plain > 0.f && FMath::IsNearlyEqual(Marked / Plain, D.Supers.FindChecked(TEXT("spotter")).Mark, 0.03f), FString::Printf(TEXT("a marked robot takes x%.2f damage"), Plain > 0.f ? Marked / Plain : 0.f));
		Stand(150.f); Arm(R, TEXT("spotter")); Fire(R);
		Check(T->SpotT <= 0.f, TEXT("spotter does not reach 150 m"));

		// ---- charge from action
		Stand(30.f); Arm(R, TEXT("spotter")); R->SuperCd = 20.f; T->SuperCd = 20.f; T->SuperCharges = 0; T->SuperCredit = 0.f;
		TorsoHit(T, R, 120.f);
		Check(R->SuperCredit > 0.5f, FString::Printf(TEXT("dealing damage banks recharge time (%.2f s)"), R->SuperCredit));
		Check(T->SuperCredit > 0.2f, FString::Printf(TEXT("taking damage banks recharge time (%.2f s)"), T->SuperCredit));
		const float Banked = R->SuperCredit;
		R->TickSuper(1.f);
		Check(FMath::IsNearlyEqual(R->SuperCd, 20.f - 1.f - FMath::Min(Banked, 1.f), 0.05f), FString::Printf(TEXT("banked time runs the clock at most twice as fast (%.2f s left)"), R->SuperCd));

		// ---- Afterburner dash: two charges
		Stand(30.f); Arm(R, TEXT("dash"));
		Check(R->SuperCharges == 2 && R->SuperReady(), TEXT("dash holds two charges"));
		Fire(R); R->SuperBusy = 0.f; R->DashT = 0.f;
		Check(R->SuperCharges == 1 && R->SuperReady(), TEXT("one dash leaves one charge ready"));
		Fire(R); R->SuperBusy = 0.f; R->DashT = 0.f;
		Check(R->SuperCharges == 0 && !R->SuperReady(), TEXT("two dashes chained empty it"));
		for (int32 i = 0; i < 130; ++i) R->TickSuper(0.1f);
		Check(R->SuperCharges >= 1, TEXT("a charge comes back in 12 s"));

		// ---- Ground slam
		Stand(6.f); Arm(R, TEXT("slam"));
		const float LegsBefore = T->Part(TEXT("legL"))->Hp + T->Part(TEXT("legR"))->Hp;
		float PlatesBefore = 0.f; for (const FArmorTile& Tl : T->Tiles) PlatesBefore += Tl.bAlive ? Tl.Hp : 0.f;
		Fire(R);
		Check(R->SuperBusy > 0.f, TEXT("slam winds up"));
		R->SlamLand();
		Check(T->Part(TEXT("legL"))->Hp + T->Part(TEXT("legR"))->Hp < LegsBefore, TEXT("slam hurts the legs"));
		float PlatesAfter = 0.f; for (const FArmorTile& Tl : T->Tiles) PlatesAfter += Tl.bAlive ? Tl.Hp : 0.f;
		Check(PlatesAfter < PlatesBefore, TEXT("slam cracks the plates facing it"));
		Check(T->SlowT > 0.f && T->SlowMult < 1.f, TEXT("slam slows the robot"));
		Check(T->Vel.X > 0.5f, FString::Printf(TEXT("slam throws the robot back (%.1f m/s)"), T->Vel.X));
		Stand(15.f); Arm(R, TEXT("slam")); R->SlamLand();
		Check(T->SlowT <= 0.f, TEXT("slam does not reach 15 m"));

		// ---- Bulwark
		Stand(30.f); Arm(R, TEXT("bulwark")); Fire(R);
		ARobotBulwark* Wall = nullptr;
		for (TActorIterator<ARobotBulwark> It(W); It; ++It) Wall = *It;
		Check(Wall && Wall->Team == R->Team, TEXT("bulwark raises a wall for its own side"));
		if (Wall)
		{
			const FVector Across = (R->TorsoPos() - T->TorsoPos()).GetSafeNormal();
			FHitResult H;
			Check(C->FirstHit(T->TorsoPos(), Across, 40.f, T, H) && H.GetActor() == Wall, TEXT("the wall stops the enemy's line"));
			Check(!(C->FirstHit(R->TorsoPos(), -Across, 40.f, R, H) && H.GetActor() == Wall), TEXT("its own side shoots through the wall"));
			const float TorsoBefore = R->Torso().Hp;
			for (int32 i = 0; i < 3; ++i) C->Hitscan(T, Mg, T->TorsoPos() + Across * 200.f, Across);
			Check(Wall->Hp < Wall->MaxHp && FMath::IsNearlyEqual(R->Torso().Hp, TorsoBefore), FString::Printf(TEXT("enemy rounds are soaked by the wall (%.0f of %.0f left)"), Wall->Hp, Wall->MaxHp));
			Wall->Destroy();
		}

		// ---- Decoy
		Stand(40.f); Arm(R, TEXT("decoy")); R->Vel = FVector(0.f, 6.f, 0.f); Fire(R);
		ARobotDecoy* Copy = nullptr;
		for (TActorIterator<ARobotDecoy> It(W); It; ++It) Copy = *It;
		Check(Copy && Copy->Source.Get() == R, TEXT("decoy throws a copy of the robot"));
		if (Copy)
		{
			Check(Copy->Copies.Num() >= 10, FString::Printf(TEXT("the copy is built from the robot's meshes (%d)"), Copy->Copies.Num()));
			Check(Copy->Dir.Y > 0.9f, TEXT("the copy runs the way the robot was going"));
			Copy->Fooled.AddUnique(T);
			Copy->SetActorLocation(R->GetActorLocation() + FVector(0.f, 15.f * RD_M, 0.f));
			Check(ARobotDecoy::Fooling(T, R) == Copy && !RobotPerception::VisibleTarget(T, R), TEXT("a fooled pilot loses the real robot"));
			Check(Copy->SeenBy(T), TEXT("and watches the copy"));
			const float TorsoBefore = R->Torso().Hp;
			TWeakObjectPtr<ARobotDecoy> Weak = Copy;
			for (int32 i = 0; i < 4 && Weak.IsValid() && !Weak->IsActorBeingDestroyed(); ++i)
			{
				const FVector Aim = (Weak->Centre() - T->TorsoPos()).GetSafeNormal();
				C->Hitscan(T, Mg, T->TorsoPos() + Aim * 200.f, Aim);
			}
			Check(!Weak.IsValid() || Weak->IsActorBeingDestroyed(), TEXT("the copy pops when shot"));
			Check(FMath::IsNearlyEqual(R->Torso().Hp, TorsoBefore), TEXT("shots on the copy do not hurt the real robot"));
		}

		// ---- the bot pilot's side: given the moment, does a bot ask for each power?
		if (ARobotAIController* Ai = Cast<ARobotAIController>(R->GetController()))
		{
			struct FCase { const TCHAR* Id; float Gap; };
			const FCase Cases[] = { { TEXT("spotter"), 30.f }, { TEXT("slam"), 7.f }, { TEXT("bulwark"), 30.f }, { TEXT("decoy"), 30.f } };
			for (const FCase& K : Cases)
			{
				for (TActorIterator<ARobotBulwark> It(W); It; ++It) It->Destroy();
				Stand(K.Gap); Arm(R, K.Id);
				Ai->Setup(T, TEXT("normal"));
				int32 Asked = -1;
				for (int32 i = 0; i < 200 && Asked < 0; ++i) { R->Input.bSuper = false; Ai->Tick(0.05f); if (R->Input.bSuper) Asked = i; }
				bool bKnown = false;
				const FVector Known = Ai->KnownTargetPoint(bKnown);
				Check(Asked >= 0, FString::Printf(TEXT("a bot asks for %s at %.0f m (tick %d; ready=%d visual=%d known=%d dist=%.1f reach=%.1f tactic=%s)"),
					K.Id, K.Gap, Asked, R->SuperReady() ? 1 : 0, Ai->HasCurrentVisual() ? 1 : 0, bKnown ? 1 : 0, FVector::Dist(R->GetActorLocation(), Known) / RD_M, R->Reach(), *Ai->Tactic));
				R->Input = FRobotInput();
			}
		}

		UE_LOG(LogTemp, Display, TEXT("SUPER_CHECK_COMPLETE passed=%d failed=%d"), Passed, Failed);
		if (Args.Contains(TEXT("quit"))) FPlatformMisc::RequestExit(false);
	}
};

namespace
{
	FAutoConsoleCommandWithWorldAndArgs SuperCheckCmd(TEXT("rd.SuperCheck"), TEXT("Fire Spotter, Ground slam, the two-charge dash, Bulwark and Decoy in a duel scene and check what each does. [quit]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FRobotSuperCheck::Run));
}
#endif
