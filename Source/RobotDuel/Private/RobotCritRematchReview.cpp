// Issue #82 evidence in a real duel world (docs/DEVELOPMENT_NOTES.md, "Zone crits and the rematch with a build change"):
//
//   rd.CritRematchReview [capture] [quit]
//
// Zone crits through real URobotCombatSubsystem::Impact hits on a real robot's parts and plates (rd.CritMode 1), and
// random mode as before (rd.CritMode 0); then, with rd.RematchBuild 1, four lost duels that end on a different main
// cause each (main gun lost, immobilised, a zone crit, out-damaged), a robot change on the results screen and the
// rematch it starts: clean HP, heat, crits, match facts, reward and input, the same opponent, level and arena. With
// [capture] it saves the results screen of each loss to Saved/CritRematchReview. checks.txt lists every check.
//
// Run it from the command line (-ExecCmds="rd.CritRematchReview capture quit"): a scripted run never pays experience
// into a profile (FRobotRewards::Blocked), and the review refuses to start otherwise.
#include "RobotArena.h"
#include "RobotCombat.h"
#include "RobotCritZones.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotLossCause.h"
#include "RobotLossFeedback.h"
#include "RobotModules.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "RobotRewards.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	bool SameLoadout(const FRobotLoadout& A, const FRobotLoadout& B)
	{
		return A.Chassis == B.Chassis && A.Legs == B.Legs && A.Reactor == B.Reactor && A.Armor == B.Armor
			&& A.Weapons.OrderIndependentCompareEqual(B.Weapons) && A.Modules == B.Modules;
	}

	struct FCritRematchReview : TSharedFromThis<FCritRematchReview>
	{
		struct FStep { float Seconds = 0.f; TFunction<void()> Enter; FString Picture; };

		TWeakObjectPtr<UWorld> World;
		TArray<FStep> Steps;
		int32 At = -1;
		float Age = 0.f;
		double Began = 0.;
		bool bCapture = false, bQuit = false, bFinished = false, bShot = false, bCustomBefore = false;
		int32 Passed = 0, Failed = 0, Shots = 0;
		int32 PrevCritMode = -1, PrevRematch = -1, PrevMap = 0;
		ERobotMatchMode PrevMode = ERobotMatchMode::VsAI;
		int32 BluePreset = INDEX_NONE, RedPreset = INDEX_NONE;
		FString Dir;
		TArray<FString> Lines;
		// what the first duel was played with, to compare the rematch against
		FString RedName, RedLevel;
		TWeakObjectPtr<ARobotArena> ArenaBefore;
		TWeakObjectPtr<ARobotPawn> BlueBefore;

		UWorld* W() const { return World.Get(); }
		ARobotDuelGameMode* G() const { return W() ? W()->GetAuthGameMode<ARobotDuelGameMode>() : nullptr; }
		ARobotPlayerController* PC() const { return W() ? Cast<ARobotPlayerController>(W()->GetFirstPlayerController()) : nullptr; }
		URobotCombatSubsystem* C() const { return URobotCombatSubsystem::Get(W()); }
		const FRobotDuelData& D() const { return URobotDuelDataSubsystem::D(W()); }
		ARobotPawn* Blue() const { ARobotDuelGameMode* M = G(); return M && M->Robots.Num() > 0 ? M->Robots[0].Get() : nullptr; }
		ARobotPawn* Red() const { ARobotDuelGameMode* M = G(); return M && M->Robots.Num() > 1 ? M->Robots[1].Get() : nullptr; }

		void Say(const FString& Line) { Lines.Add(Line); UE_LOG(LogTemp, Display, TEXT("CRIT_REMATCH_REVIEW %s"), *Line); }
		void Check(bool bGood, const FString& Label) { bGood ? ++Passed : ++Failed; Say(FString::Printf(TEXT("%s: %s"), bGood ? TEXT("PASS") : TEXT("FAIL"), *Label)); }
		void Skip(const FString& Label) { Say(FString::Printf(TEXT("SKIP: %s"), *Label)); }

		static int32 GetInt(const TCHAR* Name) { IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name); return V ? V->GetInt() : 0; }
		static void SetInt(const TCHAR* Name, int32 Value) { if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(Name)) V->Set(Value, ECVF_SetByConsole); }
		void Add(float Seconds, TFunction<void()> Enter, const FString& Picture = FString())
		{
			FStep S; S.Seconds = Seconds; S.Enter = MoveTemp(Enter); S.Picture = Picture;
			Steps.Add(MoveTemp(S));
		}

		// ------------------------------------------------------------------ fixture

		/** Nothing moves or shoots on its own: the review drives every hit. */
		void Quiet()
		{
			ARobotDuelGameMode* M = G();
			if (!M) return;
			M->SetActorTickEnabled(false);
			for (ARobotPawn* R : M->Robots) if (R)
			{
				R->SetActorTickEnabled(false); R->bSafe = false;
				if (AController* Ctl = R->GetController(); Ctl && Ctl != PC()) Ctl->SetActorTickEnabled(false);
				if (URobotModuleComponent* Mods = URobotModuleComponent::Of(R)) Mods->SetComponentTickEnabled(false);
			}
		}
		/** Start (or rematch) the duel and skip the countdown. */
		bool Duel()
		{
			ARobotDuelGameMode* M = G();
			if (!M) return false;
			M->StartMatch(); M->FinishPerks();
			M->Countdown = 0.f; M->Tick(.016f);
			Quiet();
			return M->State == ERobotMatchState::Fight && Blue() && Red() && M->LocalRobot() == Blue();
		}
		/** The first presets with what the checks need: red carries a gun that fires rounds on an arm and an energy gun;
		 *  blue is another robot with two guns or more. */
		void PickPresets()
		{
			const FRobotDuelData& Data = D();
			for (int32 I = 0; I < Data.Presets.Num() && RedPreset == INDEX_NONE; ++I)
			{
				bool bArmRounds = false, bEnergy = false;
				for (const TPair<FString, FString>& Gun : Data.Presets[I].Loadout.Weapons)
					if (const FWeaponDef* Def = Data.Weapons.Find(Gun.Value))
					{
						bEnergy |= Def->IsEnergy();
						bArmRounds |= !Def->IsEnergy() && Gun.Key.StartsWith(TEXT("arm"));
					}
				if (bArmRounds && bEnergy) RedPreset = I;
			}
			for (int32 I = 0; I < Data.Presets.Num() && BluePreset == INDEX_NONE; ++I)
				if (I != RedPreset && Data.Presets[I].Loadout.Weapons.Num() >= 2) BluePreset = I;
		}

		// ------------------------------------------------------------------ hits

		UPrimitiveComponent* PartMesh(ARobotPawn* R, FName Key) const
		{
			const FRobotPart* P = R ? R->Part(Key) : nullptr;
			if (!P) return nullptr;
			for (const TObjectPtr<UStaticMeshComponent>& M : P->Meshes)
				if (const FHitZoneRef* Z = M ? R->ZoneOf(M.Get()) : nullptr)
					if (Z->Zone == Key && Z->Tile == INDEX_NONE) return M.Get();
			return nullptr;
		}
		int32 RearTorsoTile(ARobotPawn* R) const
		{
			for (int32 I = 0; I < R->Tiles.Num(); ++I)
			{
				const FArmorTile& T = R->Tiles[I];
				if (T.Zone == FName(TEXT("torso")) && !T.bFront && T.bAlive && T.Mesh && R->ZoneOf(T.Mesh.Get())) return I;
			}
			return INDEX_NONE;
		}
		FName FindPart(ARobotPawn* R, ERobotPartKind Kind) const
		{
			for (const TPair<FName, FRobotPart>& P : R->Parts) if (P.Value.Kind == Kind && !P.Value.bDestroyed && PartMesh(R, P.Key)) return P.Key;
			return NAME_None;
		}
		/** A real direct hit through URobotCombatSubsystem::Impact: a round that never glances, burns or splashes. */
		void Shoot(ARobotPawn* From, ARobotPawn* To, UPrimitiveComponent* Comp, const FVector& Travel, float Dmg, float Pen)
		{
			if (!Comp || !To) return;
			const FVector TravelDir = Travel.GetSafeNormal();
			FRobotShot Shot;
			Shot.Def.Name = TEXT("Review round"); Shot.Def.Kind = TEXT("bullet");
			Shot.Def.Ric = 0.f; Shot.Def.Impulse = 0.f; Shot.Def.bHasBurn = false; Shot.Def.bHasIncend = false;
			Shot.Damage = Dmg; Shot.Pen = Pen; Shot.bNoMods = true; Shot.bPastShield = true;
			const FVector Pt = Comp->Bounds.Origin;
			FHitResult Hit(To, Comp, Pt, -TravelDir);
			Hit.ImpactPoint = Pt; Hit.ImpactNormal = -TravelDir; Hit.bBlockingHit = true;
			C()->Impact(From, Shot, Hit, TravelDir, Dmg, false);
		}
		FVector Forward(const ARobotPawn* R) const { return FVector(FMath::Cos(R->TorsoYaw), FMath::Sin(R->TorsoYaw), 0.f); }
		void SetHp(ARobotPawn* R, FName Key, float Share) { if (FRobotPart* P = R->Part(Key)) P->Hp = P->MaxHp * Share; }
		bool Logged(const FString& Text) const
		{
			const TArray<FCombatLogLine>& Log = C()->LogLines;
			for (int32 I = Log.Num() - 1; I >= FMath::Max(0, Log.Num() - 4); --I) if (Log[I].Text.Contains(Text)) return true;
			return false;
		}
		/** The newest log line that starts with Prefix, empty when there is none. */
		FString LastLine(const FString& Prefix) const
		{
			const TArray<FCombatLogLine>& Log = C()->LogLines;
			for (int32 I = Log.Num() - 1; I >= 0; --I) if (Log[I].Text.StartsWith(Prefix)) return Log[I].Text;
			return FString();
		}
		int32 Count(const ARobotPawn* R, const TCHAR* Id) const
		{
			int32 N = 0;
			for (const FRobotCritTaken& T : R->Facts.Crits) N += T.Id == Id ? 1 : 0;
			return N;
		}
		/** One zone crit, checked end to end: the effect, once, its zone in the victim's log and the attacker's notice. */
		void ExpectZoneCrit(ARobotPawn* A, ARobotPawn* B, const TCHAR* Id, ERobotCritZone Zone, TFunction<void()> Hit, const FString& What)
		{
			const FCritDef* Def = FRobotCritZones::Find(D().Rules, Id);
			if (!Def) { Check(false, FString::Printf(TEXT("rules.crits has %s"), Id)); return; }
			const uint64 Serial = FRobotLossFeedback::LatestCrit(A).Serial;
			const float Cooling = B->FxCooling, Turn = B->FxTurn;
			Hit();
			const FRobotLossNotice Notice = FRobotLossFeedback::LatestCrit(A);
			const FString Label = FRobotCritZones::ZoneLabel(Zone);
			Check(Count(B, Id) == 1 && B->Facts.Crits.Last().Zone == Label,
				FString::Printf(TEXT("zone: %s sets off %s, zone \"%s\""), *What, *Def->Name, *Label));
			Check(FMath::IsNearlyEqual(B->FxCooling, Cooling * Def->Cooling) && FMath::IsNearlyEqual(B->FxTurn, Turn * Def->Turn),
				FString::Printf(TEXT("zone: %s keeps its numbers (cooling x%.2f, turning x%.2f)"), *Def->Name, Def->Cooling, Def->Turn));
			Check(Logged(FString::Printf(TEXT("%s: %s (%s hit)"), *B->RobotName, *Def->Name, *Label)),
				FString::Printf(TEXT("zone: the victim's log names %s and the %s"), *Def->Name, *Label));
			Check(Notice.Serial > Serial && Notice.Crit == Def->Name && Notice.Zone == Label,
				FString::Printf(TEXT("zone: the attacker's notice names %s and the %s"), *Def->Name, *Label));
			Hit();
			Check(Count(B, Id) == 1, FString::Printf(TEXT("zone: a second such hit does not set off %s again"), *Def->Name));
		}
		void ExpectNoCrit(ARobotPawn* B, TFunction<void()> Hit, const FString& What)
		{
			const int32 Before = B->Facts.Crits.Num();
			Hit();
			Check(B->Facts.Crits.Num() == Before, What);
		}

		// ------------------------------------------------------------------ steps

		void Begin()
		{
			ARobotDuelGameMode* M = G();
			Check(M && PC() && C() && D().Rules.Crits.Num() > 0, TEXT("the game mode, the player and the game data are there"));
			if (!M || !PC() || !C()) return;
			const FRulesDef& R = D().Rules;
			Check(FRobotCritZones::FromData(R.CritMode) == ERobotCritMode::Random && !R.bRematchBuild,
				TEXT("data: crits stay random and the rematch build change stays off by default"));
			PrevCritMode = GetInt(TEXT("rd.CritMode")); PrevRematch = GetInt(TEXT("rd.RematchBuild"));
			bCustomBefore = M->bUseCustomLoadouts; PrevMode = M->Mode; PrevMap = M->MapChoice();
			SetInt(TEXT("rd.RematchBuild"), 1);
			SetInt(TEXT("rd.CritMode"), 1);
			M->EnterMenu(); M->SetMode(ERobotMatchMode::VsAI); M->SetMapChoice(0); M->bUseCustomLoadouts = false;
			PickPresets();
			Check(RedPreset != INDEX_NONE && BluePreset != INDEX_NONE, TEXT("the data has the fixture robots (an arm gun that fires rounds and an energy gun on red)"));
			if (RedPreset == INDEX_NONE || BluePreset == INDEX_NONE) return;
			M->ShownA = BluePreset; M->ShownB = RedPreset;
			Check(Duel(), FString::Printf(TEXT("duel: %s against %s on the arena"), *M->PresetName(BluePreset), *M->PresetName(RedPreset)));
		}

		void ZoneCrits()
		{
			ARobotPawn* A = Blue(); ARobotPawn* B = Red();
			if (!A || !B) { Check(false, TEXT("zone: the duel is running")); return; }
			SetInt(TEXT("rd.CritMode"), 1);
			Check(FRobotCritZones::Mode(W()) == ERobotCritMode::Zone, TEXT("zone: rd.CritMode 1 puts zone mode in force"));
			const FName Torso(TEXT("torso")), Cockpit(TEXT("cockpit"));
			const FVector Back = Forward(B); // a round travelling the way the torso faces hits it from behind

			// the core from the front is no weak zone, even below the line; and nothing else rolls in zone mode
			SetHp(B, Torso, 0.5f);
			if (UPrimitiveComponent* Front = PartMesh(B, Torso))
				ExpectNoCrit(B, [&] { Shoot(A, B, Front, -Back, 1.f, 9999.f); }, TEXT("zone: a direct hit on the core from the front sets off nothing"));
			else Skip(TEXT("zone: the core has no bare mesh to hit from the front"));
			ExpectNoCrit(B, [&] { for (int32 I = 0; I < 60; ++I) { SetHp(B, Torso, 0.5f); C()->ApplyPartDamage(B, Torso, 1.f, A); } },
				TEXT("zone: 60 hits on the core below the line that are no direct hit (splash, fire) set off nothing"));

			// rear hull: a plate that stops the round keeps the reactor safe, one that is pierced does not
			const int32 Tile = RearTorsoTile(B);
			if (Tile != INDEX_NONE)
			{
				UPrimitiveComponent* Plate = B->Tiles[Tile].Mesh.Get();
				SetHp(B, Torso, 0.5f);
				ExpectNoCrit(B, [&] { Shoot(A, B, Plate, Back, 1.f, 0.f); }, TEXT("zone: a round a rear plate stops does not reach the reactor"));
				ExpectZoneCrit(A, B, TEXT("reactor"), ERobotCritZone::RearHull, [&] { SetHp(B, Torso, 0.5f); if (B->Tiles[Tile].bAlive) Shoot(A, B, Plate, Back, 2.f, 9999.f); else Shoot(A, B, PartMesh(B, Torso), Back, 2.f, 9999.f); },
					TEXT("a round that pierces a rear plate below the line"));
			}
			else if (UPrimitiveComponent* Hull = PartMesh(B, Torso))
			{
				Skip(TEXT("zone: no live rear plate on the core: the plate case is left out"));
				ExpectZoneCrit(A, B, TEXT("reactor"), ERobotCritZone::RearHull, [&] { SetHp(B, Torso, 0.5f); Shoot(A, B, Hull, Back, 2.f, 9999.f); }, TEXT("a direct hit on the core from behind below the line"));
			}
			else Check(false, TEXT("zone: the core can be hit from behind"));
			SetHp(B, Torso, 1.f);

			// leg: above the line nothing, below it the gyro, once
			const FName Leg = FindPart(B, ERobotPartKind::Leg);
			if (Leg != NAME_None)
			{
				UPrimitiveComponent* LegMesh = PartMesh(B, Leg);
				SetHp(B, Leg, 1.f);
				ExpectNoCrit(B, [&] { Shoot(A, B, LegMesh, -Back, 1.f, 9999.f); }, TEXT("zone: a leg hit above the line sets off nothing"));
				ExpectZoneCrit(A, B, TEXT("gyro"), ERobotCritZone::Leg, [&] { SetHp(B, Leg, 0.5f); Shoot(A, B, LegMesh, -Back, 1.f, 9999.f); }, TEXT("a leg hit below the line"));
				SetHp(B, Leg, 1.f);
			}
			else Check(false, TEXT("zone: red has a leg to hit"));

			// ammo feed: the energy gun is no feed; the arm that carries a gun firing rounds is
			const FRobotWeapon* Rounds = nullptr; const FRobotWeapon* Energy = nullptr;
			for (const FRobotWeapon& Gun : B->Weapons)
			{
				if (!Gun.Fit.Def.IsEnergy() && Gun.Fit.Slot.StartsWith(TEXT("arm")) && !Rounds) Rounds = &Gun;
				if (Gun.Fit.Def.IsEnergy() && !Energy) Energy = &Gun;
			}
			if (Rounds && Energy)
			{
				const FName RoundsKey = Rounds->PartKey, EnergyKey = Energy->PartKey, ArmKey(*Rounds->Fit.Slot), EnergyArm(*Energy->Fit.Slot);
				Check(FRobotCritZones::ZoneOfPart(*B, RoundsKey, Back) == ERobotCritZone::Ammo && FRobotCritZones::ZoneOfPart(*B, ArmKey, Back) == ERobotCritZone::Ammo,
					FString::Printf(TEXT("zone: the %s and the arm that carries it are the ammo feed"), *Rounds->Fit.Def.Name));
				Check(FRobotCritZones::ZoneOfPart(*B, EnergyKey, Back) == ERobotCritZone::None,
					FString::Printf(TEXT("zone: the %s (an energy gun) is no ammo feed"), *Energy->Fit.Def.Name));
				if (UPrimitiveComponent* EnergyMesh = PartMesh(B, EnergyKey))
					ExpectNoCrit(B, [&] { SetHp(B, EnergyKey, 0.5f); Shoot(A, B, EnergyMesh, -Back, 1.f, 9999.f); }, TEXT("zone: a hit on an energy gun below the line sets off nothing"));
				if (EnergyArm.ToString().StartsWith(TEXT("arm")) && PartMesh(B, EnergyArm))
					ExpectNoCrit(B, [&] { SetHp(B, EnergyArm, 0.5f); Shoot(A, B, PartMesh(B, EnergyArm), -Back, 1.f, 9999.f); }, TEXT("zone: a hit on the arm of an energy gun sets off nothing"));
				if (UPrimitiveComponent* ArmMesh = PartMesh(B, ArmKey))
					ExpectZoneCrit(A, B, TEXT("ammo"), ERobotCritZone::Ammo, [&] { SetHp(B, Torso, 1.f); SetHp(B, ArmKey, 0.5f); Shoot(A, B, ArmMesh, -Back, 1.f, 9999.f); },
						FString::Printf(TEXT("a hit on the arm carrying the %s below the line"), *Rounds->Fit.Def.Name));
				else Check(false, TEXT("zone: the arm with the gun can be hit"));
			}
			else Check(false, TEXT("zone: red carries an arm gun that fires rounds and an energy gun"));
			SetHp(B, Torso, 1.f);

			// cockpit
			if (UPrimitiveComponent* Cab = PartMesh(B, Cockpit))
				ExpectZoneCrit(A, B, TEXT("jolt"), ERobotCritZone::Cockpit, [&] { SetHp(B, Cockpit, 0.5f); B->PilotHp = B->PilotMax; Shoot(A, B, Cab, -Back, 1.f, 9999.f); }, TEXT("a cockpit hit below the line"));
			else Check(false, TEXT("zone: the cockpit can be hit"));
			B->PilotHp = B->PilotMax;
			SetHp(B, Torso, 1.f);
			Check(!B->IsOut(), TEXT("zone: red is still fighting after the zone checks"));
		}

		void RandomCrits()
		{
			ARobotPawn* A = Blue(); ARobotPawn* B = Red();
			if (!A || !B) { Check(false, TEXT("random: the duel is running")); return; }
			SetInt(TEXT("rd.CritMode"), 0);
			Check(FRobotCritZones::Mode(W()) == ERobotCritMode::Random, TEXT("random: rd.CritMode 0 puts random mode in force"));
			const FName Torso(TEXT("torso"));
			const FName Leg = FindPart(B, ERobotPartKind::Leg);
			if (Leg != NAME_None)
				ExpectNoCrit(B, [&] { for (int32 I = 0; I < 30; ++I) { SetHp(B, Leg, 0.5f); Shoot(A, B, PartMesh(B, Leg), Forward(B), 1.f, 9999.f); } SetHp(B, Leg, 1.f); },
					TEXT("random: 30 leg hits below the line set off nothing (only the core rolls)"));
			// the core below the line: the roll comes up about one hit in 1 / critChance
			const int32 Before = B->Facts.Crits.Num();
			const uint64 Serial = FRobotLossFeedback::LatestCrit(A).Serial;
			int32 Hits = 0;
			for (; Hits < 400 && B->Facts.Crits.Num() == Before; ++Hits)
			{
				SetHp(B, Torso, 0.5f); B->PilotHp = B->PilotMax;
				C()->ApplyPartDamage(B, Torso, 1.f, A);
			}
			SetHp(B, Torso, 1.f); B->PilotHp = B->PilotMax;
			Check(B->Facts.Crits.Num() > Before, FString::Printf(TEXT("random: the core below the line crits by chance (after %d hits, critChance %.2f)"), Hits, D().Rules.CritChance));
			if (B->Facts.Crits.Num() > Before)
			{
				const FRobotCritTaken& Taken = B->Facts.Crits[Before];
				const FString Expected = FString::Printf(TEXT("%s: %s"), *B->RobotName, *Taken.Name);
				Check(Taken.Zone.IsEmpty() && LastLine(Expected) == Expected,
					FString::Printf(TEXT("random: the log line is as before (\"%s: %s\", no zone)"), *B->RobotName, *Taken.Name));
				Check(FRobotLossFeedback::LatestCrit(A).Serial == Serial, TEXT("random: no crit notice for the attacker, as before"));
			}
			SetInt(TEXT("rd.CritMode"), 1);
		}

		/** Blue goes out with Cause set up by Setup; the results screen should name it. */
		void Lose(const FString& Expected, bool bPrefix, TFunction<void(ARobotPawn*, ARobotPawn*)> Setup, const FString& What)
		{
			ARobotDuelGameMode* M = G(); ARobotPawn* A = Blue(); ARobotPawn* B = Red();
			if (!M || !A || !B || M->State != ERobotMatchState::Fight) { Check(false, FString::Printf(TEXT("%s: the duel is running"), *What)); return; }
			Setup(A, B);
			if (!A->IsOut()) { M->MatchTime = FMath::Max(M->MatchTime, 70.f); C()->DestroyRobot(A, B); }
			const FString Line = M->LossCauseLine();
			Check(M->State == ERobotMatchState::Over && M->Winner == B, FString::Printf(TEXT("%s: the duel is lost"), *What));
			Check(bPrefix ? Line.StartsWith(Expected) : Line == Expected, FString::Printf(TEXT("%s: the results screen says \"%s\""), *What, *Line));
		}

		void Lost1MainGun()
		{
			Lose(TEXT("Main gun lost at 0:42"), false, [this](ARobotPawn* A, ARobotPawn* B)
			{
				ARobotDuelGameMode* M = G();
				const int32 Main = A->MainGunIndex();
				if (!A->Weapons.IsValidIndex(Main)) return;
				const FName Key = A->Weapons[Main].PartKey;
				M->MatchTime = 42.f;
				if (const FRobotPart* Gun = A->Part(Key)) C()->ApplyPartDamage(A, Key, Gun->Hp + 1.f, B);
				Check(FMath::IsNearlyEqual(A->Facts.MainGunLostAt, 42.f), TEXT("facts: losing the main gun is noted with the match time"));
			}, TEXT("cause: main gun"));
			ARobotDuelGameMode* M = G();
			if (!M) return;
			Check(M->CanChangeRematchRobot() && !M->RematchRobotChanged(), TEXT("results: an offline duel against the AI offers another robot for the rematch"));
			SetInt(TEXT("rd.RematchBuild"), 0);
			Check(M->LossCauseLine().IsEmpty() && !M->CanChangeRematchRobot(), TEXT("results: rd.RematchBuild 0 shows the results screen as before"));
			SetInt(TEXT("rd.RematchBuild"), 1);
		}

		void PickAnotherRobot()
		{
			ARobotDuelGameMode* M = G(); ARobotPawn* A = Blue(); ARobotPawn* B = Red();
			if (!M || !A || !B) { Check(false, TEXT("rematch: the results are up")); return; }
			RedName = B->RobotName; RedLevel = M->Difficulty; BlueBefore = A;
			for (TActorIterator<ARobotArena> It(W()); It; ++It) { ArenaBefore = *It; break; }
			// what the old robot carried into the end of the match, to see the rematch start without it
			A->Heat = 80.f; A->Input.Throttle = 1.f; A->Input.bFireL = A->Input.bFireR = true;
			for (FRobotWeapon& Gun : A->Weapons) { Gun.LocalHeat = 50.f; Gun.bThermalLocked = true; }
			const FString Was = M->RematchRobotName();
			Check(M->StepRematchRobot(1), TEXT("rematch: Right picks the next robot"));
			Check(M->RematchRobotChanged() && M->RematchRobotName() != Was && M->ShownA != BluePreset && M->ShownB == RedPreset,
				FString::Printf(TEXT("rematch: %s instead of %s, the opponent's pick unchanged"), *M->RematchRobotName(), *Was));
		}

		void Rematch()
		{
			ARobotDuelGameMode* M = G();
			if (!M) return;
			const int32 Picked = M->ShownA;
			Check(Duel(), TEXT("rematch: Enter starts the rematch"));
			ARobotPawn* A = Blue(); ARobotPawn* B = Red();
			if (!A || !B) return;
			const FRobotDuelData& Data = D();
			ARobotArena* Arena = nullptr;
			for (TActorIterator<ARobotArena> It(W()); It; ++It) { Arena = *It; break; }
			Check(Data.Presets.IsValidIndex(Picked) && SameLoadout(A->Loadout, Data.Presets[Picked].Loadout) && A != BlueBefore.Get(),
				FString::Printf(TEXT("rematch: the player drives the robot picked (%s), built anew"), *M->PresetName(Picked)));
			Check(Data.Presets.IsValidIndex(RedPreset) && SameLoadout(B->Loadout, Data.Presets[RedPreset].Loadout) && B->RobotName == RedName && M->Difficulty == RedLevel,
				TEXT("rematch: the same opponent at the same level"));
			Check(Arena && Arena == ArenaBefore.Get() && M->MapChoice() == 0, TEXT("rematch: the same map and arena layout"));
			bool bWhole = FMath::IsNearlyEqual(A->PilotHp, A->PilotMax);
			for (const TPair<FName, FRobotPart>& P : A->Parts) bWhole &= !P.Value.bDestroyed && FMath::IsNearlyEqual(P.Value.Hp, P.Value.MaxHp);
			for (const FArmorTile& T : A->Tiles) bWhole &= T.bAlive && FMath::IsNearlyEqual(T.Hp, T.MaxHp);
			Check(bWhole, TEXT("rematch: full HP on every part and plate, pilot unhurt"));
			bool bCold = FMath::IsNearlyZero(A->Heat);
			for (const FRobotWeapon& Gun : A->Weapons) bCold &= FMath::IsNearlyZero(Gun.LocalHeat) && !Gun.bThermalLocked && !Gun.bHeatLatched;
			Check(bCold, TEXT("rematch: core and guns cold, nothing locked"));
			Check(A->Facts.Crits.Num() == 0 && A->Facts.OutAt < 0.f && A->Facts.MainGunLostAt < 0.f && FMath::IsNearlyZero(A->Facts.Taken) && A->FxCooling == 1.f && A->FxTurn == 1.f,
				TEXT("rematch: no crits or match facts carried over"));
			Check(M->Reward == 0 && !M->Summary.bValid && !M->War, TEXT("rematch: reward and credits start at zero"));
			const FRobotInput& In = A->Input;
			Check(FMath::IsNearlyZero(In.Throttle) && FMath::IsNearlyZero(In.Turn) && FMath::IsNearlyZero(In.Strafe) && !In.bFireL && !In.bFireR && !In.bFireS && !In.bSuper && PC() && !PC()->bInspectResults,
				TEXT("rematch: the pilot's input starts neutral"));
		}

		void Lost2Immobilised()
		{
			Lose(TEXT("Immobilised at 0:31"), false, [this](ARobotPawn* A, ARobotPawn* B)
			{
				const FName Leg = FindPart(A, ERobotPartKind::Leg);
				if (Leg == NAME_None) { Check(false, TEXT("facts: the robot has a leg to lose")); return; }
				G()->MatchTime = 31.f;
				if (const FRobotPart* P = A->Part(Leg)) C()->ApplyPartDamage(A, Leg, P->Hp + .5f, B);
				Check(FMath::IsNearlyEqual(A->Facts.ImmobilisedAt, 31.f), TEXT("facts: losing a leg is noted with the match time"));
			}, TEXT("cause: immobilised"));
		}

		void Lost3Crit()
		{
			Lose(TEXT("Gyro damaged at 0:51 (leg hit)"), false, [this](ARobotPawn* A, ARobotPawn* B)
			{
				SetInt(TEXT("rd.CritMode"), 1);
				const FName Leg = FindPart(A, ERobotPartKind::Leg);
				if (Leg == NAME_None) return;
				G()->MatchTime = 51.f;
				SetHp(A, Leg, 0.5f);
				Shoot(B, A, PartMesh(A, Leg), Forward(A), 1.f, 9999.f);
				Check(A->Facts.HasCrit(TEXT("gyro")), TEXT("facts: the zone crit the player took is noted"));
			}, TEXT("cause: zone crit"));
		}

		void Lost4Outdamaged()
		{
			Lose(TEXT("Out-damaged: dealt "), true, [this](ARobotPawn* A, ARobotPawn* B)
			{
				SetInt(TEXT("rd.CritMode"), 1); // no crit by chance on the core
				FArmorResult Res;
				const FName Torso(TEXT("torso"));
				C()->DamagePart(B, Torso, 60.f, 9999.f, 1.f, A, nullptr, false, Res);
				const float Dealt = A->Tally.Dmg;
				C()->DamagePart(A, Torso, 120.f, 9999.f, 1.f, B, nullptr, false, Res);
				Check(Dealt > 0.f && FMath::IsNearlyEqual(A->Facts.Taken, B->Tally.Dmg, 0.5f), FString::Printf(TEXT("facts: damage taken is counted (dealt %.0f, took %.0f)"), Dealt, A->Facts.Taken));
			}, TEXT("cause: damage race"));
		}

		void Won()
		{
			ARobotDuelGameMode* M = G(); ARobotPawn* A = Blue(); ARobotPawn* B = Red();
			if (!M || !A || !B) return;
			C()->DestroyRobot(B, A);
			Check(M->State == ERobotMatchState::Over && M->Winner == A && M->LossCauseLine().IsEmpty(), TEXT("results: a won duel names no cause"));
		}

		// ------------------------------------------------------------------ running it

		void Capture(const FString& Name)
		{
			if (!bCapture || Name.IsEmpty()) return;
			FScreenshotRequest::RequestScreenshot(Dir / (Name + TEXT(".png")), true, false);
			++Shots;
			Say(FString::Printf(TEXT("picture: %s.png"), *Name));
		}
		bool Tick(float)
		{
			if (!W()) return false;
			if (FPlatformTime::Seconds() - Began > 300.) { Check(false, TEXT("the review finishes within 5 minutes")); return Finish(); }
			const float Dt = FMath::Clamp(W()->GetDeltaSeconds(), 0.f, .1f);
			if (At < 0 || Age >= Steps[At].Seconds)
			{
				if (++At >= Steps.Num()) return Finish();
				Age = 0.f; bShot = false;
				if (Steps[At].Enter) Steps[At].Enter();
				return true;
			}
			if (!bShot && Age >= Steps[At].Seconds * .5f) { bShot = true; Capture(Steps[At].Picture); }
			Age += Dt;
			return true;
		}
		bool Finish()
		{
			if (!bFinished)
			{
				bFinished = true;
				SetInt(TEXT("rd.CritMode"), PrevCritMode);
				SetInt(TEXT("rd.RematchBuild"), PrevRematch);
				if (ARobotDuelGameMode* M = G())
				{
					// back to the menu as it was: the review's robots gone, the player's mode, map and loadout choice kept
					M->SetActorTickEnabled(true); M->EnterMenu();
					M->SetMode(PrevMode); M->SetMapChoice(PrevMap); M->bUseCustomLoadouts = bCustomBefore;
				}
				Lines.Add(FString::Printf(TEXT("passed=%d failed=%d pictures=%d"), Passed, Failed, Shots));
				FFileHelper::SaveStringToFile(FString::Join(Lines, TEXT("\n")) + TEXT("\n"), *(Dir / TEXT("checks.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
				UE_LOG(LogTemp, Display, TEXT("CRIT_REMATCH_REVIEW_COMPLETE passed=%d failed=%d pictures=%d dir=%s"), Passed, Failed, Shots, *Dir);
			}
			if (bQuit) FPlatformMisc::RequestExit(false);
			return false;
		}
		void Start(UWorld* InWorld, const TArray<FString>& Args)
		{
			World = InWorld; Began = FPlatformTime::Seconds();
			bCapture = Args.Contains(TEXT("capture")); bQuit = Args.Contains(TEXT("quit"));
			Dir = FPaths::ProjectSavedDir() / TEXT("CritRematchReview");
			IFileManager::Get().MakeDirectory(*Dir, true);
			Add(1.5f, [this] { Begin(); });                                  // and the first frames (shaders) before any picture
			Add(.2f, [this] { ZoneCrits(); RandomCrits(); });
			Add(1.2f, [this] { Lost1MainGun(); }, TEXT("loss-main-gun"));
			Add(1.2f, [this] { PickAnotherRobot(); }, TEXT("rematch-robot-picked"));
			Add(.2f, [this] { Rematch(); });
			Add(1.2f, [this] { Lost2Immobilised(); }, TEXT("loss-immobilised"));
			Add(.2f, [this] { Check(Duel(), TEXT("rematch: the same robot again")); });
			Add(1.2f, [this] { Lost3Crit(); }, TEXT("loss-zone-crit"));
			Add(.2f, [this] { Check(Duel(), TEXT("rematch: and again")); });
			Add(1.2f, [this] { Lost4Outdamaged(); }, TEXT("loss-out-damaged"));
			Add(.2f, [this] { Check(Duel(), TEXT("rematch: one more")); });
			Add(.2f, [this] { Won(); });
			FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self = AsShared()](float Dt) { return Self->Tick(Dt); }));
		}
	};

	void RunCritRematchReview(const TArray<FString>& Args, UWorld* World)
	{
		if (!World) return;
		if (!FRobotRewards::Blocked())
		{
			UE_LOG(LogTemp, Warning, TEXT("CRIT_REMATCH_REVIEW refused: run it from the command line (-ExecCmds=\"rd.CritRematchReview capture quit\") so the duels it plays pay nothing into a profile"));
			return;
		}
		MakeShared<FCritRematchReview>()->Start(World, Args);
	}
	FAutoConsoleCommandWithWorldAndArgs CritRematchReviewCommand(TEXT("rd.CritRematchReview"),
		TEXT("Issue #82 evidence: zone crits through real hits (rd.CritMode 1) and random crits as before (0); four lost duels with a different main cause each, a robot change on the results screen and a clean rematch against the same opponent (rd.RematchBuild 1). [capture] saves the results screens to Saved/CritRematchReview. [quit]"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunCritRematchReview));
}
#endif
