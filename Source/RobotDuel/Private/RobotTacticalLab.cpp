// The tactical stand's runner (RobotTacticalLab.h, docs/TACTICS.md "The tactical stand").
//   Editor / development builds, console:
//     rd.TacticalLab [scenario=TC01+TC03|all] [suite=smoke|decide] [level=rookie|veteran|ace|all] [sweep=<name>|all]
//                    [observe=panel|cues] [blocks=N] [seed=N] [control] [out=<dir>] [commit=<sha>] [speed=4] [quit]
//                    [set=<knob>:<value>+...] [vary=<knob>:<v1>/<v2>/<lo>..<hi>@<n>+...] [pace=50..100] [stand=<file>] [tag=<name>]
//     rd.TacticalLab knobs     writes every knob (data, console variables, the stand's policy parameters) to knobs-<time>.csv.
//     rd.TacticalLab stop      ends a run early; what has been measured is still written.
//   Any build, including the packaged Shipping game (the game quits when the run is done; -RDProfileDir= is required):
//     -RDTacticalLab=scenario=all,suite=smoke,level=veteran -RDProfileDir=<dir>
// Launch values (docs/TACTICS.md, "Launch values") change any knob for one run without a new build: set= for the whole
// run, vary= for a grid of runs (every combination of the values given), pace= for the movement pace. A knob is a data
// path (reactors.standard.cooling, aiRules.rushReach, rules.movement.reverse), a console variable (cvar.rd.AI.Cover) or a
// policy parameter (a.exposure, b.x, enemy.leash); a value is a number or a factor on the loaded value (x1.2).
// Every episode is a test duel on the proving ground (RobotTestDuel.cpp) between two core kit robots flown by AI pilots
// of the chosen level. The subject's pilot follows policy A or B (RobotTacticalPolicy.h), the enemy's its situation's
// policy; each policy sees only what RobotTacticalSight.h lets through. One seed gives one block: A and B, each with the
// subject on blue and on red (everything mirrored). A level ladder (kind "ladder", e.g. TL01) instead flies the subject at
// its own level against a higher one in each of its duels, plays A throughout, and asks how often the lower level wins.
// An assault (kind "assault", e.g. TA01) is a test duel or team battle (1, 3 or 5 a side) on its own layout: the subject
// team holds posts round an objective with policy A, the enemy team, with the same robots and the same level, plays its
// situation's policy and tries to take the objective; one seed is the defence on blue and on red, and the question is how
// often the defence wins, judged per team size against a floor and a ceiling.
// Results go to <out>/<run id>/: manifest.json, episodes.csv, summary.csv and report.md. The default <out> is
// D:/Builds/RobotDuel/Tactics on Windows, Saved/Tactics elsewhere.
//
// The stand measures the game, it never changes it: a sweep, an override or a launch value changes a loaded value of the
// data (or a console variable) for the run and puts it back, nothing is written to disk but the results, and test duels
// pay nothing.
#include "RobotTacticalLab.h"
#include "RobotAIController.h"
#include "RobotArena.h"
#include "RobotArenaLayout.h"
#include "RobotDiagnostics.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotTacticalPolicy.h"
#include "RobotTacticalSight.h"
#include "RobotWeaponHeatBudget.h"
#include "Dom/JsonObject.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMisc.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/DateTime.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "TimerManager.h"

namespace
{
	/** The situation's frame (prototype metres, the subject as if on blue) and the world (Unreal cm). */
	struct FStandFrame
	{
		bool bMirror = false;
		FVector2D ToWorld(const FVector2D& P) const { return ARobotArena::ToUE(float(P.X), float(bMirror ? -P.Y : P.Y)); }
		FVector2D FromWorld(const FVector& W) const
		{
			const float X = float(W.Y) / RD_M, Z = float(W.X) / RD_M;
			return FVector2D(X, bMirror ? -Z : Z);
		}
		/** Degrees from facing +z toward +x -> Unreal yaw in radians. */
		float Yaw(float Deg) const
		{
			const float R = FMath::DegreesToRadians(Deg);
			return bMirror ? PI - R : R;
		}
	};

	/** When the fight of the episode began (world seconds), shared by the runner and both pilots. */
	struct FStandClock { double T0 = -1.; };

	bool GunGone(const ARobotPawn& R, const FRobotWeapon& W)
	{
		const FRobotPart* Gun = R.Part(W.PartKey);
		const FRobotPart* Mount = R.Part(FName(*W.Fit.Slot));
		return !Gun || !Gun->IsAlive() || (Mount && !Mount->IsAlive());
	}

	/** The core: the torso and the plates on it. */
	float CoreNow(const ARobotPawn& R)
	{
		const FRobotPart* T = R.Part(TEXT("torso"));
		float Sum = T ? FMath::Max(0.f, T->Hp) : 0.f;
		for (const FArmorTile& Tile : R.Tiles) if (Tile.Zone == TEXT("torso") && Tile.bAlive) Sum += FMath::Max(0.f, Tile.Hp);
		return Sum;
	}
	float CoreFull(const ARobotPawn& R)
	{
		const FRobotPart* T = R.Part(TEXT("torso"));
		float Sum = T ? T->MaxHp : 0.f;
		for (const FArmorTile& Tile : R.Tiles) if (Tile.Zone == TEXT("torso")) Sum += Tile.MaxHp;
		return FMath::Max(1.f, Sum);
	}
	/** "The enemy's core is already low": the torso and its plates at this share of their hit points. */
	void WeakenCore(ARobotPawn& R, float Share)
	{
		if (FRobotPart* T = R.Part(TEXT("torso"))) T->Hp = T->MaxHp * Share;
		for (FArmorTile& Tile : R.Tiles) if (Tile.Zone == TEXT("torso") && Tile.bAlive) Tile.Hp = FMath::Min(Tile.Hp, Tile.MaxHp * Share);
	}

	/** Steers one AI pilot by a policy for one episode. It is the only code that reads the robots for a policy, and it
	 *  hands the policy the robot's own state (its own HUD) and the enemy through RobotTacticalSight::Gate only. */
	class FTacticalPilot : public IRobotPilotScript
	{
	public:
		TSharedPtr<IRobotTacticalPolicy> Policy;
		TWeakObjectPtr<ARobotPawn> Foe;
		TWeakObjectPtr<ARobotDuelGameMode> Game;
		ERobotObserve Observe = ERobotObserve::Panel;
		FStandFrame Frame;
		/** Where the enemy stood when the episode began (Unreal cm): both robots are on show before a test duel. In an
		 *  assault: where this side looks before its first sighting (the defence toward the attackers' starts, the attack
		 *  toward the objective). */
		FVector2D FoeStart = FVector2D::ZeroVector;
		TSharedPtr<FStandClock> Clock;
		/** An assault: the enemy is whichever one the pilot's own team targeting has picked now (Pilot.Target), not a fixed
		 *  robot. The policy still sees it only through RobotTacticalSight::Gate. */
		bool bFollowTarget = false;

		virtual void Order(const ARobotAIController& Pilot, bool bSees, float Dt, FRobotPilotOrder& Out) override
		{
			const ARobotPawn* Me = Pilot.Robot();
			const ARobotPawn* Enemy = bFollowTarget ? Pilot.Target.Get() : Foe.Get();
			const ARobotDuelGameMode* G = Game.Get();
			if (!Me || !Enemy || !G || !Policy.IsValid() || !Clock.IsValid()) return;
			Out.LookAt = FoeStart;
			if (G->State != ERobotMatchState::Fight) return;
			const double Now = Me->GetWorld()->GetTimeSeconds();
			if (Clock->T0 < 0.) Clock->T0 = Now;
			FRobotTacticalView View;
			View.Time = float(Now - Clock->T0);
			View.Dt = Dt;
			View.Self = SelfView(*Me, Enemy, Now);
			View.Enemy = RobotTacticalSight::Gate(Truth(*Me, *Enemy, bSees, Now), Observe);
			FRobotTacticalOrder Wanted;
			Policy->Think(View, Wanted);
			if (Wanted.MoveTo.IsSet()) Out.MoveTo = Frame.ToWorld(Wanted.MoveTo.GetValue());
			Out.Arrive = Wanted.Arrive * RD_M;
			Out.Zone = Wanted.Zone;
			Out.bHoldFire = Wanted.bHoldFire;
			Out.bIgnoreHeatLimit = Wanted.bIgnoreHeatLimit;
			Out.Kneel = Wanted.Kneel.Get(false); // a scripted pilot never kneels on its own
		}

	private:
		FRobotTacticalSelf SelfView(const ARobotPawn& Me, const ARobotPawn* Enemy, double Now) const
		{
			FRobotTacticalSelf S;
			S.Pos = Frame.FromWorld(Me.GetActorLocation());
			S.bAlive = !Me.IsOut();
			S.Health = Me.Health01();
			if (const FRobotPart* T = Me.Part(TEXT("torso"))) S.Core = FMath::Clamp(T->Hp / FMath::Max(1.f, T->MaxHp), 0.f, 1.f);
			if (Me.IncomingFrom.Get() == Enemy && Me.IncomingAt > -1.e8) S.UnderFireAge = float(Now - Me.IncomingAt);
			S.bCanKneel = Me.CanKneel();
			S.Kneel = Me.Kneel.T;
			const double T0 = Clock.IsValid() ? Clock->T0 : -1.;
			for (const FRobotWeapon& W : Me.Weapons)
			{
				FRobotTacticalOwnGun& G = S.Guns.AddDefaulted_GetRef();
				const FWeaponDef& D = W.Fit.Def;
				G.Id = W.Fit.Id;
				G.Slot = FName(*W.Fit.Slot);
				G.bAlive = !GunGone(Me, W);
				G.bReady = G.bAlive && W.Cd <= 0.f && W.RecoveryLeft <= 0.f && !W.bThermalLocked && W.HasShotHeatRoom() && RobotWeaponHeatBudget::CoreRoom(Me, W);
				G.LastShot = T0 >= 0. && W.LastShot >= T0 ? float(W.LastShot - T0) : -1.f;
				G.Heat = W.HeatFraction();
				G.Alpha = D.Damage * FMath::Max(1, D.Pellets) * FMath::Max(1, D.Salvo);
				G.Shot = D.Damage * FMath::Max(1, D.Pellets);
				G.Dps = URobotDuelDataSubsystem::WeaponDps(D);
			}
			return S;
		}

		FRobotTacticalTruth Truth(const ARobotPawn& Me, const ARobotPawn& Enemy, bool bSees, double Now) const
		{
			FRobotTacticalTruth T;
			T.bSees = bSees;
			const FVector At = Enemy.GetActorLocation();
			T.Distance = float(FVector::Dist2D(Me.GetActorLocation(), At)) / RD_M;
			T.Pos = Frame.FromWorld(At);
			float Last = -1.e9f;
			for (const FRobotWeapon& W : Enemy.Weapons) Last = FMath::Max(Last, W.LastShot);
			T.LastShotAge = FMath::Max(0.f, float(Now) - Last);
			T.CoreHeat = Enemy.Heat / FMath::Max(1.f, Enemy.Stats.HeatCap);
			T.bOverheated = Enemy.bOverheated;
			for (const TPair<FName, FRobotPart>& P : Enemy.Parts)
			{
				T.Parts.Add(P.Key, FMath::Clamp(P.Value.Hp / FMath::Max(1.f, P.Value.MaxHp), 0.f, 1.f));
				if (!P.Value.IsAlive()) T.Lost.Add(P.Key);
			}
			for (const FRobotWeapon& W : Enemy.Weapons)
			{
				FRobotTacticalTruthGun& G = T.Guns.AddDefaulted_GetRef();
				const FWeaponDef& D = W.Fit.Def;
				const FName Slot(*W.Fit.Slot);
				G.Id = W.Fit.Id;
				G.Slot = Slot;
				G.Part = W.PartKey;
				G.Mount = Enemy.Part(Slot) ? Slot : W.PartKey; // a gun on an arm goes with the arm
				G.Dps = URobotDuelDataSubsystem::WeaponDps(D);
				G.Range = D.Range;
				G.bEnergy = D.IsEnergy();
				G.Heat = W.HeatFraction();
				G.bLocked = W.bThermalLocked;
				G.bLost = GunGone(Enemy, W);
			}
			return T;
		}
	};

	FString Csv(const FString& S)
	{
		if (!S.Contains(TEXT(",")) && !S.Contains(TEXT("\"")) && !S.Contains(TEXT("\n"))) return S;
		return TEXT("\"") + S.Replace(TEXT("\""), TEXT("\"\"")) + TEXT("\"");
	}

	FString Hms(double Seconds)
	{
		const int32 S = FMath::Max(0, FMath::RoundToInt(Seconds));
		return FString::Printf(TEXT("%d:%02d:%02d"), S / 3600, (S / 60) % 60, S % 60);
	}

	/** The commit the game was built from: commit= on the command, else the checkout's .git (absent in a package). */
	FString GitCommit()
	{
		FString Git = FPaths::ProjectDir() / TEXT(".git"), Head;
		if (FPaths::FileExists(Git) && FFileHelper::LoadFileToString(Head, *Git) && Head.StartsWith(TEXT("gitdir:")))
		{
			Git = Head.Mid(7).TrimStartAndEnd(); // a worktree
			if (FPaths::IsRelative(Git)) Git = FPaths::ProjectDir() / Git;
		}
		if (!FFileHelper::LoadFileToString(Head, *(Git / TEXT("HEAD")))) return TEXT("unknown");
		Head.TrimStartAndEndInline();
		if (!Head.StartsWith(TEXT("ref: "))) return Head;
		const FString Ref = Head.Mid(5);
		FString Sha;
		if (FFileHelper::LoadFileToString(Sha, *(Git / Ref))) return Sha.TrimStartAndEnd();
		TArray<FString> Packed;
		if (FFileHelper::LoadFileToStringArray(Packed, *(Git / TEXT("packed-refs"))))
			for (const FString& Line : Packed)
				if (Line.EndsWith(TEXT(" ") + Ref)) return Line.Left(Line.Find(TEXT(" ")));
		return TEXT("unknown");
	}

	/** One setting of a scenario's knobs that the run plays: a value of one of its sweeps, or a point of the vary= grid. */
	struct FStandVariant
	{
		int32 Scenario = 0;
		/** The scenario's sweep it comes from (index into its Sweeps), or INDEX_NONE for a point of the vary= grid. */
		int32 Sweep = INDEX_NONE;
		/** Its place among the sweep's values or the grid's points. */
		int32 Point = 0;
		TArray<FRobotTacticalSet> Sets;
		/** What each of Sets gave its knob once it was set (a factor worked out); empty before. */
		TArray<double> Resolved;
	};

	/** A knob set for the run and what it held before: a data value, or a console variable's text. */
	struct FKnobSaved
	{
		FString Knob;
		double Value = 0.;
		FString Text;
	};

	struct FStandEpisode
	{
		int32 Scenario = 0, Situation = 0, Variant = INDEX_NONE, Block = 0, Seed = 0;
		FString Level;
		ERobotObserve Observe = ERobotObserve::Panel;
		bool bA = true, bSubjectRed = false;
	};

	/** One cell of the results: a scenario, variant, level and observation, in one situation. */
	struct FStandGroup
	{
		int32 Scenario = 0, Variant = INDEX_NONE, Situation = 0;
		FString Level;
		ERobotObserve Observe = ERobotObserve::Panel;
		TMap<int32, FRobotTacticalBlock> Blocks;
		int32 NoStart = 0;
		/** Counted episodes by how they ended for the subject: it succeeded, it was put out, or neither. */
		int32 Won = 0, Lost = 0, Neither = 0;
		float CoreLost[2] = { 0.f, 0.f }, Duration[2] = { 0.f, 0.f }, Alive[2] = { 0.f, 0.f };
		/** An assault: counted episodes by how they ended, and when each one the attack won ended (seconds), to read
		 *  what a shorter window would have given. CoreLost then holds the share of attackers [0] and of defenders [1]
		 *  put out, Won the defence's wins and Lost the attack's. */
		TMap<FString, int32> Ends;
		TArray<float> AttackWinAt;
	};

	struct FTacticalRun : public TSharedFromThis<FTacticalRun>
	{
		TWeakObjectPtr<UWorld> World;
		FTimerHandle Timer;
		FTacticalStandDef Def;
		FString DataText;
		TArray<int32> Scenarios;
		TArray<FString> Levels;
		TArray<FStandVariant> Variants;
		TArray<FStandEpisode> Plan;
		TMap<int32, FString> NotImplemented;
		int32 Index = -1;
		FString RunId, Dir, Commit, Args, Suite = TEXT("smoke"), SweepArg, ObserveArg, StandPath, Tag;
		bool bQuit = false, bControl = false, bStop = false, bDone = false;
		int32 BlocksArg = 0, SeedArg = 0;
		/** Launch values: set= (and pace=) for the whole run, vary= axes and every point of their grid. */
		TArray<FRobotTacticalSet> Sets;
		TArray<TArray<FRobotTacticalSet>> Axes;
		TArray<TArray<FRobotTacticalSet>> Grid;
		/** The data knobs and console variables set for the whole run (overrides, then set=), with the value each got. */
		TArray<TPair<FString, double>> LaunchApplied;
		/** The movement pace the run plays at (DATA after rd.MovementPercent, FRobotMovementBaseline). */
		float RunPace = 0.f;
		float Speed = 4.f;
		/** Ticks per game second with a fixed step (FTacticalStandDef::TickRate); 0: real time times Speed. */
		int32 TickRate = 0;
		bool bFixedStepSet = false, bSavedFixedStep = false;
		double SavedFixedDt = 0.;

		// the episode in flight
		enum class EPhase : uint8 { Next, Starting, Fighting };
		EPhase Phase = EPhase::Next;
		TSharedPtr<FStandClock> Clock;
		int32 Waited = 0;
		double EpisodeWall = 0.;
		TWeakObjectPtr<ARobotPawn> Subject, Enemy;
		TSharedPtr<IRobotTacticalPolicy> SubjectPolicy, EnemyPolicy;
		float FoeCoreFull = 1.f, FoeCoreStart = 0.f, SubCoreFull = 1.f, SubCoreStart = 0.f;
		// an assault in flight: both teams, each robot's policy, the objective (Unreal cm), how long the attack has held it
		// uncontested (HoldT, back to 0 when no attacker is in it) and has been in it at all (InZoneT, attacker-seconds)
		TArray<TWeakObjectPtr<ARobotPawn>> Defenders, Attackers;
		TArray<TSharedPtr<IRobotTacticalPolicy>> DefencePolicies, AttackPolicies;
		FVector2D ZoneAt = FVector2D::ZeroVector;
		float ZoneR = 0.f, HoldT = 0.f, InZoneT = 0.f;
		double LastStep = -1.;

		// values of the data and console variables changed for the run and for the variant in play, with what they were
		TArray<FKnobSaved> Overridden;
		int32 ActiveVariant = INDEX_NONE;
		TArray<FKnobSaved> VariantSaved;
		FString SavedBlueSkill;

		TMap<FString, FStandGroup> Groups;
		TArray<FString> GroupOrder;
		TMap<int32, double> ScenarioWall;
		int32 LastScenario = INDEX_NONE;
		double Wall0 = 0., ScenarioStart = 0.;
		FDateTime StartedUtc;
		int32 Episodes = 0, NoStarts = 0;

		ARobotDuelGameMode* G() const { return World.IsValid() ? World->GetAuthGameMode<ARobotDuelGameMode>() : nullptr; }
		FRobotDuelData* Data() const
		{
			URobotDuelDataSubsystem* S = World.IsValid() ? URobotDuelDataSubsystem::Get(World.Get()) : nullptr;
			return S ? &S->StandData() : nullptr;
		}
		const FTacticalStandScenario& Scn(int32 I) const { return Def.Scenarios[I]; }
		FString AiOf(const FString& Level) const { const FString* Ai = Def.Levels.Find(Level); return Ai ? *Ai : Level; }
		/** The level the enemy flies at: a ladder's own enemyLevel, an assault's subject level (both teams the same), else
		 *  the stand's, else the subject's. */
		FString EnemyLevel(const FTacticalStandScenario& Sc, const FString& Level) const
		{
			if (FRobotTacticalLab::IsLadder(Sc)) return Sc.EnemyLevel;
			if (FRobotTacticalLab::IsAssault(Sc)) return Level;
			return Def.EnemyLevel.IsEmpty() ? Level : Def.EnemyLevel;
		}

		static FString GroupKey(int32 Scenario, int32 Variant, const FString& Level, ERobotObserve Observe, int32 Situation)
		{
			return FString::Printf(TEXT("%d|%d|%s|%d|%d"), Scenario, Variant, *Level, int32(Observe), Situation);
		}

		/** The scenario sweep a variant comes from; null for the base run and for a point of the vary= grid. */
		const FTacticalStandSweep* SweepOf(int32 Variant) const
		{
			if (!Variants.IsValidIndex(Variant) || Variants[Variant].Sweep == INDEX_NONE) return nullptr;
			const FStandVariant& V = Variants[Variant];
			return &Scn(V.Scenario).Sweeps[V.Sweep];
		}
		/** The sweep's name, "grid" for vary=, "-" for the base run. */
		FString FamilyName(int32 Variant) const
		{
			if (!Variants.IsValidIndex(Variant)) return TEXT("-");
			const FTacticalStandSweep* Sw = SweepOf(Variant);
			return Sw ? Sw->Name : FString(TEXT("grid"));
		}
		/** The variant's knobs and values, ";" between several: "-" for the base run. */
		FString KnobsOf(int32 Variant) const
		{
			if (!Variants.IsValidIndex(Variant)) return TEXT("-");
			return FString::JoinBy(Variants[Variant].Sets, TEXT(";"), [](const FRobotTacticalSet& S) { return S.Knob; });
		}
		FString ValuesOf(int32 Variant) const
		{
			if (!Variants.IsValidIndex(Variant)) return TEXT("-");
			return FString::JoinBy(Variants[Variant].Sets, TEXT(";"), [](const FRobotTacticalSet& S) { return S.ValueText(); });
		}
		/** "base", or "knob=value knob=value" for the log. */
		FString LabelOf(int32 Variant) const
		{
			if (!Variants.IsValidIndex(Variant)) return TEXT("base");
			return FString::JoinBy(Variants[Variant].Sets, TEXT(" "), [](const FRobotTacticalSet& S) { return S.Label(); });
		}
		/** Report order: a one-knob variant by its value, a grid point by its place in the grid. */
		bool PointLess(int32 A, int32 B) const
		{
			const FStandVariant& X = Variants[A];
			const FStandVariant& Y = Variants[B];
			if (X.Sets.Num() == 1 && Y.Sets.Num() == 1 && X.Sets[0].Value != Y.Sets[0].Value) return X.Sets[0].Value < Y.Sets[0].Value;
			return X.Point < Y.Point;
		}

		/** A policy's parameters for this episode, with the launch's and the variant's policy knobs applied. */
		TMap<FString, float> ParamsFor(const FTacticalStandPolicy& P, const TCHAR* Who, int32 Variant) const
		{
			TMap<FString, float> Out = P.Params;
			auto Put = [&Out, Who](const TArray<FRobotTacticalSet>& From)
			{
				FString W, Param;
				for (const FRobotTacticalSet& S : From)
					if (FRobotTacticalLab::SplitPolicyKnob(S.Knob, W, Param) && W == Who) Out.Add(Param, float(S.Value));
			};
			Put(Sets);
			if (Variants.IsValidIndex(Variant)) Put(Variants[Variant].Sets);
			return Out;
		}

		/** Sets one data knob or console variable; Old is what it held, New what it holds now (a factor worked out). */
		bool SetOne(const FRobotTacticalSet& S, FKnobSaved& Old, double& New)
		{
			Old.Knob = S.Knob;
			FString Name, Error;
			if (FRobotTacticalLab::SplitCVarKnob(S.Knob, Name))
			{
				IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(*Name);
				if (!V) { UE_LOG(LogTemp, Error, TEXT("TACTICAL_LAB knob %s: no console variable %s"), *S.Knob, *Name); return false; }
				Old.Text = V->GetString();
				Old.Value = V->GetFloat();
				New = FRobotTacticalLab::Resolve(S, Old.Value);
				V->Set(*FString::SanitizeFloat(New), ECVF_SetByConsole);
				return true;
			}
			FRobotDuelData* D = Data();
			if (!D || !FRobotTacticalLab::GetKnob(*D, S.Knob, Old.Value, Error))
			{
				UE_LOG(LogTemp, Error, TEXT("TACTICAL_LAB knob %s: %s"), *S.Knob, *Error);
				return false;
			}
			New = FRobotTacticalLab::Resolve(S, Old.Value);
			if (!FRobotTacticalLab::SetKnob(*D, S.Knob, New, Error))
			{
				UE_LOG(LogTemp, Error, TEXT("TACTICAL_LAB knob %s: %s"), *S.Knob, *Error);
				return false;
			}
			return true;
		}

		/** Sets values for the run or a variant: console variables first, since rd.MovementPercent rebuilds the legs from
		 *  the data's baseline and a leg knob must land after it, then the data. Policy knobs are left to ParamsFor. What
		 *  each knob held goes on Saved in the order set; Applied, if given, gets each knob and its new value. */
		bool ApplySets(const TArray<FRobotTacticalSet>& In, TArray<FKnobSaved>& Saved, TArray<TPair<FString, double>>* Applied)
		{
			for (const bool bCVars : { true, false })
			{
				for (const FRobotTacticalSet& S : In)
				{
					FString Who, Param, Name;
					if (FRobotTacticalLab::SplitPolicyKnob(S.Knob, Who, Param) || FRobotTacticalLab::SplitCVarKnob(S.Knob, Name) != bCVars) continue;
					FKnobSaved Old;
					double New = 0.;
					if (!SetOne(S, Old, New)) return false;
					Saved.Add(Old);
					if (Applied) Applied->Emplace(S.Knob, New);
				}
				if (bCVars) Data(); // a new movement pace reaches the data here (URobotDuelDataSubsystem::Get), before any leg knob
			}
			return true;
		}

		/** Puts back what Saved holds, last set first, and lets the data take up a console variable put back. */
		void RestoreSaved(TArray<FKnobSaved>& Saved)
		{
			bool bCVar = false;
			for (int32 I = Saved.Num() - 1; I >= 0; --I)
			{
				const FKnobSaved& K = Saved[I];
				FString Name, Error;
				if (FRobotTacticalLab::SplitCVarKnob(K.Knob, Name))
				{
					if (IConsoleVariable* V = IConsoleManager::Get().FindConsoleVariable(*Name)) V->Set(*K.Text, ECVF_SetByConsole);
					bCVar = true;
				}
				else if (FRobotDuelData* D = Data()) FRobotTacticalLab::SetKnob(*D, K.Knob, K.Value, Error);
			}
			Saved.Reset();
			if (bCVar) Data();
		}

		void RestoreVariant()
		{
			RestoreSaved(VariantSaved);
			ActiveVariant = INDEX_NONE;
		}

		bool ApplyVariant(int32 Variant)
		{
			if (Variant == ActiveVariant) return true;
			RestoreVariant();
			if (!Variants.IsValidIndex(Variant)) { ActiveVariant = Variant; return true; }
			FStandVariant& X = Variants[Variant];
			TArray<TPair<FString, double>> Applied;
			if (!ApplySets(X.Sets, VariantSaved, &Applied)) { RestoreVariant(); return false; } // every episode of it then fails to start
			ActiveVariant = Variant;
			X.Resolved.Reset();
			for (const FRobotTacticalSet& S : X.Sets)
			{
				const TPair<FString, double>* A = Applied.FindByPredicate([&](const TPair<FString, double>& P) { return P.Key == S.Knob; });
				X.Resolved.Add(A ? A->Value : S.Value); // a policy knob is its value
			}
			return true;
		}

		/** With a fixed step every tick advances exactly 1/TickRate s of game time and the engine does not wait for the
		 *  wall clock, so the machine's load no longer changes the tick. It does not make a run repeatable: results
		 *  from other threads (the core armor's mesh rebuild) still land on whichever frame they are ready. */
		void FixStep()
		{
			if (TickRate <= 0 || bFixedStepSet) return;
			bSavedFixedStep = FApp::UseFixedTimeStep();
			SavedFixedDt = FApp::GetFixedDeltaTime();
			FApp::SetUseFixedTimeStep(true);
			FApp::SetFixedDeltaTime(1. / double(TickRate));
			bFixedStepSet = true;
		}
		void RestoreStep()
		{
			if (!bFixedStepSet) return;
			FApp::SetUseFixedTimeStep(bSavedFixedStep);
			FApp::SetFixedDeltaTime(SavedFixedDt);
			bFixedStepSet = false;
		}

		void RestoreAll()
		{
			RestoreVariant();
			RestoreSaved(Overridden);
		}

		void BuildPlan()
		{
			for (const int32 S : Scenarios)
			{
				const FTacticalStandScenario& Sc = Scn(S);
				FString Missing;
				if (!FRobotTacticalLab::Implemented(Sc, Missing)) { NotImplemented.Add(S, Missing); continue; }
				TArray<int32> Vs;
				if (!Grid.IsEmpty())
				{
					// vary=: every point of the grid, each played like a sweep value
					for (int32 K = 0; K < Grid.Num(); ++K)
					{
						Vs.Add(Variants.Num());
						FStandVariant& Point = Variants.AddDefaulted_GetRef();
						Point.Scenario = S; Point.Point = K; Point.Sets = Grid[K];
					}
				}
				else if (SweepArg.IsEmpty()) Vs.Add(INDEX_NONE);
				else
				{
					for (int32 K = 0; K < Sc.Sweeps.Num(); ++K)
						if (SweepArg == TEXT("all") || Sc.Sweeps[K].Name.Equals(SweepArg, ESearchCase::IgnoreCase))
							for (int32 J = 0; J < Sc.Sweeps[K].Values.Num(); ++J)
							{
								Vs.Add(Variants.Num());
								FStandVariant& Value = Variants.AddDefaulted_GetRef();
								Value.Scenario = S; Value.Sweep = K; Value.Point = J;
								FRobotTacticalSet& One = Value.Sets.AddDefaulted_GetRef();
								One.Knob = Sc.Sweeps[K].Knob;
								One.Value = Sc.Sweeps[K].Values[J];
							}
				}
				if (Vs.IsEmpty()) UE_LOG(LogTemp, Warning, TEXT("TACTICAL_LAB %s has no sweep %s"), *Sc.Id, *SweepArg);
				for (const int32 V : Vs)
				{
					const FTacticalStandSweep* Sw = SweepOf(V);
					const FTacticalStandSuite* Su = Def.Suites.Find(Suite);
					const int32 Blocks = BlocksArg > 0 ? BlocksArg : Sw ? Sw->Blocks : Su ? Su->Blocks : 16;
					const int32 First = SeedArg > 0 ? SeedArg : Sw ? Sw->FirstSeed : Su ? Su->FirstSeed : 1;
					// a sweep runs at its own level unless level= was given
					// a ladder always runs at its own level, against its own enemy level
					const TArray<FString> Ls = FRobotTacticalLab::IsLadder(Sc) ? TArray<FString>{ Sc.Level }
						: Sw && Levels.Num() == 1 && Levels[0] == Def.DecideLevel && !Args.Contains(TEXT("level=")) ? TArray<FString>{ Sw->Level } : Levels;
					for (const FString& L : Ls)
						for (const FString& O : Sc.Observe)
						{
							ERobotObserve Mode;
							if (!RobotTacticalSight::ParseObserve(O, Mode) || (!ObserveArg.IsEmpty() && !O.Equals(ObserveArg, ESearchCase::IgnoreCase))) continue;
							for (int32 X = 0; X < Sc.Situations.Num(); ++X)
							{
								const FString Key = GroupKey(S, V, L, Mode, X);
								FStandGroup& Gr = Groups.FindOrAdd(Key);
								Gr.Scenario = S; Gr.Variant = V; Gr.Situation = X; Gr.Level = L; Gr.Observe = Mode;
								GroupOrder.AddUnique(Key);
								for (int32 B = 0; B < Blocks; ++B)
									for (const bool bRed : { false, true })
										for (const bool bA : { true, false })
										{
											if (!bA && FRobotTacticalLab::IsAssault(Sc)) continue; // one arm: the defence on blue, then on red
											FStandEpisode E;
											E.Scenario = S; E.Situation = X; E.Variant = V; E.Block = B; E.Seed = First + B;
											E.Level = L; E.Observe = Mode; E.bA = bA; E.bSubjectRed = bRed;
											Plan.Add(E);
										}
							}
						}
				}
			}
		}

		// ---------------------------------------------------------------- episodes

		void Step()
		{
			ARobotDuelGameMode* M = G();
			if (!M || bDone) return;
			if (bStop) { if (Phase != EPhase::Next) EndEpisode(TEXT("stopped")); Complete(true); return; }
			UWorld* W = World.Get();
			const double Now = W->GetTimeSeconds();
			switch (Phase)
			{
			case EPhase::Next:
				StartNext();
				return;
			case EPhase::Starting:
				if (M->State == ERobotMatchState::Countdown) M->Countdown = 0.f;
				if (M->State == ERobotMatchState::Fight)
				{
					if (Clock->T0 < 0.) Clock->T0 = Now;
					UGameplayStatics::SetGlobalTimeDilation(W, TickRate > 0 ? 1.f : Speed);
					Phase = EPhase::Fighting;
				}
				else if (M->State == ERobotMatchState::Menu || ++Waited > 100) EndEpisode(TEXT("no_start"));
				return;
			case EPhase::Fighting:
			{
				const FTacticalStandScenario& Sc = Scn(Plan[Index].Scenario);
				const float T = float(Now - Clock->T0);
				if (FRobotTacticalLab::IsAssault(Sc)) { StepAssault(Sc, T, Now); return; }
				const ARobotPawn* Sub = Subject.Get();
				const ARobotPawn* Foe = Enemy.Get();
				if (M->State == ERobotMatchState::Menu) EndEpisode(TEXT("aborted"));
				else if (!Sub || Sub->IsOut()) EndEpisode(TEXT("subject_out"));
				else if (!Foe || Foe->IsOut()) EndEpisode(TEXT("enemy_out"));
				else if (M->State == ERobotMatchState::Over) EndEpisode(TEXT("over"));
				else if (T >= Sc.Window) EndEpisode(TEXT("window"));
				return;
			}
			}
		}

		void StartNext()
		{
			ARobotDuelGameMode* M = G();
			const FRobotDuelData* D = Data();
			if (++Index >= Plan.Num()) { Complete(false); return; }
			const FStandEpisode& E = Plan[Index];
			const double WallNow = FPlatformTime::Seconds();
			if (E.Scenario != LastScenario)
			{
				if (LastScenario != INDEX_NONE) ScenarioWall.FindOrAdd(LastScenario) += WallNow - ScenarioStart;
				LastScenario = E.Scenario; ScenarioStart = WallNow;
				UE_LOG(LogTemp, Display, TEXT("TACTICAL_LAB scenario %s"), *Scn(E.Scenario).Id);
			}
			EpisodeWall = WallNow;
			Subject.Reset(); Enemy.Reset(); SubjectPolicy.Reset(); EnemyPolicy.Reset();
			Clock = MakeShared<FStandClock>();
			Waited = 0;
			Phase = EPhase::Starting;
			if (!M || !D || !ApplyVariant(E.Variant)) { EndEpisode(TEXT("no_start")); return; }

			const FTacticalStandScenario& Sc = Scn(E.Scenario);
			const FTacticalStandSituation& X = Sc.Situations[E.Situation];
			if (FRobotTacticalLab::IsAssault(Sc)) { StartAssault(E, Sc, X); return; }
			const int32 SubjectKit = FRobotArenaLayout::KitIndex(*D, X.SubjectKit), EnemyKit = FRobotArenaLayout::KitIndex(*D, X.EnemyKit);
			const FString SubjectAi = AiOf(E.Level), EnemyAi = AiOf(EnemyLevel(Sc, E.Level));
			const int32 BlueKit = E.bSubjectRed ? EnemyKit : SubjectKit, RedKit = E.bSubjectRed ? SubjectKit : EnemyKit;
			const FString BlueAi = E.bSubjectRed ? EnemyAi : SubjectAi, RedAi = E.bSubjectRed ? SubjectAi : EnemyAi;

			FMath::RandInit(E.Seed); FMath::SRandInit(E.Seed);
			const bool bOk = StartDuel(ERobotMatchMode::Watch, FRobotTacticalLab::LayoutOf(Def, Sc), BlueKit, RedKit, BlueAi, RedAi);
			if (!bOk || !M->bTestDuel || M->Robots.Num() < 2 || !M->Robots[0] || !M->Robots[1]) { EndEpisode(TEXT("no_start")); return; }
			M->FinishPerks();
			M->Countdown = 0.f;

			ARobotPawn* Blue = M->Robots[0];
			ARobotPawn* Red = M->Robots[1];
			ARobotPawn* Sub = E.bSubjectRed ? Red : Blue;
			ARobotPawn* Foe = E.bSubjectRed ? Blue : Red;
			const FStandFrame Frame{ E.bSubjectRed };
			const FVector2D SubAt = Frame.ToWorld(FVector2D(X.Subject.X, X.Subject.Z)), FoeAt = Frame.ToWorld(FVector2D(X.Enemy.X, X.Enemy.Z));
			Sub->Place(SubAt, Frame.Yaw(X.Subject.Yaw));
			Foe->Place(FoeAt, Frame.Yaw(X.Enemy.Yaw));
			if (X.EnemyCore < 1.f) WeakenCore(*Foe, FMath::Clamp(X.EnemyCore, 0.01f, 1.f));
			if (X.SubjectCore < 1.f) WeakenCore(*Sub, FMath::Clamp(X.SubjectCore, 0.01f, 1.f));
			FoeCoreFull = CoreFull(*Foe);
			FoeCoreStart = CoreNow(*Foe);
			SubCoreFull = CoreFull(*Sub);
			SubCoreStart = CoreNow(*Sub);
			Subject = Sub; Enemy = Foe;

			// control: A against A, to see how far apart two runs of the same play land; a ladder plays A throughout
			const bool bPlayA = E.bA || bControl || FRobotTacticalLab::IsLadder(Sc);
			const FTacticalStandPolicy& Mine = bPlayA ? Sc.A : Sc.B;
			SubjectPolicy = RobotTacticalPolicies::Make(Mine.Policy, ParamsFor(Mine, bPlayA ? TEXT("a") : TEXT("b"), E.Variant));
			EnemyPolicy = RobotTacticalPolicies::Make(X.EnemyPolicy.Policy, ParamsFor(X.EnemyPolicy, TEXT("enemy"), E.Variant));
			const bool bSub = Attach(Sub, Foe, FoeAt, SubjectPolicy, E.Observe, Frame);
			const bool bFoe = Attach(Foe, Sub, SubAt, EnemyPolicy, ERobotObserve::Panel, Frame);
			if (!bSub || !bFoe || !SubjectPolicy.IsValid() || !EnemyPolicy.IsValid()) EndEpisode(TEXT("no_start"));
		}

		/** Starts the episode's test duel or team battle: a restart keeps the arena when the mode and the layout are the
		 *  same as the last episode's, otherwise the stand goes through the menu and builds the layout again. */
		bool StartDuel(ERobotMatchMode Want, const FString& Layout, int32 BlueKit, int32 RedKit, const FString& BlueAi, const FString& RedAi)
		{
			ARobotDuelGameMode* M = G();
			if (!M) return false;
			const bool bSameLayout = FRobotArenaLayout::IsClassic(M->ArenaLayout) ? FRobotArenaLayout::IsClassic(Layout) : M->ArenaLayout.Equals(Layout, ESearchCase::IgnoreCase);
			bool bOk = false;
			if (M->bTestDuel && M->State != ERobotMatchState::Menu && M->Mode == Want && bSameLayout) bOk = M->RestartTestDuel(BlueKit, RedKit, BlueAi, RedAi);
			if (!bOk)
			{
				if (M->State != ERobotMatchState::Menu) M->EnterMenu();
				M->BlueDifficulty = BlueAi;
				bOk = M->StartTestDuel(Want, Layout, BlueKit, RedKit, RedAi);
			}
			return bOk;
		}

		// ---------------------------------------------------------------- assaults

		/** An assault episode: the defence holds its posts round the objective, the attack starts at its starts. Both teams
		 *  fly the episode's level with their kit robots; the defence is the subject (blue, or red with everything
		 *  mirrored). */
		void StartAssault(const FStandEpisode& E, const FTacticalStandScenario& Sc, const FTacticalStandSituation& X)
		{
			ARobotDuelGameMode* M = G();
			const FRobotDuelData* D = Data();
			const int32 DefKit = FRobotArenaLayout::KitIndex(*D, X.SubjectKit), AttKit = FRobotArenaLayout::KitIndex(*D, X.EnemyKit);
			const FString Ai = AiOf(E.Level);
			const ERobotMatchMode Want = X.Size >= 5 ? ERobotMatchMode::Team5v5Watch : X.Size >= 3 ? ERobotMatchMode::Team3v3Watch : ERobotMatchMode::Watch;
			FMath::RandInit(E.Seed); FMath::SRandInit(E.Seed);
			const bool bOk = StartDuel(Want, FRobotTacticalLab::LayoutOf(Def, Sc), E.bSubjectRed ? AttKit : DefKit, E.bSubjectRed ? DefKit : AttKit, Ai, Ai);
			if (!bOk || !M->bTestDuel || M->Robots.Num() != 2 * X.Size) { EndEpisode(TEXT("no_start")); return; }
			M->FinishPerks();
			M->Countdown = 0.f;
			// both teams in spawn order (the leader first), so that post and start N always go to the same slot
			const int32 DefTeam = E.bSubjectRed ? 1 : 0;
			for (ARobotPawn* R : M->Robots) if (R && (R->Team == 0 || R->Team == 1)) (R->Team == DefTeam ? Defenders : Attackers).Add(R);
			if (Defenders.Num() != X.Size || Attackers.Num() != X.Size) { EndEpisode(TEXT("no_start")); return; }

			const FStandFrame Frame{ E.bSubjectRed };
			FVector2D StartsMid = FVector2D::ZeroVector;
			for (const FTacticalStandPoint& P : X.Starts) StartsMid += FVector2D(P.X, P.Z) / float(X.Starts.Num());
			ZoneAt = Frame.ToWorld(FVector2D(X.Zone.X, X.Zone.Z));
			ZoneR = X.Zone.R * RD_M;
			HoldT = InZoneT = 0.f;
			LastStep = -1.;
			const FVector2D DefenceLooks = Frame.ToWorld(StartsMid);
			for (int32 I = 0; I < X.Size; ++I)
			{
				ARobotPawn* Guard = Defenders[I].Get(); // not "Def": that is the stand's data
				ARobotPawn* Raider = Attackers[I].Get();
				const FTacticalStandPoint& Post = X.Posts[I];
				const FTacticalStandPoint& Start = X.Starts[I];
				Guard->Place(Frame.ToWorld(FVector2D(Post.X, Post.Z)), Frame.Yaw(Post.Yaw));
				Raider->Place(Frame.ToWorld(FVector2D(Start.X, Start.Z)), Frame.Yaw(Start.Yaw));
				if (X.SubjectCore < 1.f) WeakenCore(*Guard, FMath::Clamp(X.SubjectCore, 0.01f, 1.f));
				if (X.EnemyCore < 1.f) WeakenCore(*Raider, FMath::Clamp(X.EnemyCore, 0.01f, 1.f));
				// each defender holds its own post, every attacker goes for the same objective
				TMap<FString, float> Hold = ParamsFor(Sc.A, TEXT("a"), E.Variant);
				Hold.Add(TEXT("x"), Post.X); Hold.Add(TEXT("z"), Post.Z);
				TMap<FString, float> Go = ParamsFor(X.EnemyPolicy, TEXT("enemy"), E.Variant);
				Go.Add(TEXT("x"), X.Zone.X); Go.Add(TEXT("z"), X.Zone.Z); Go.Add(TEXT("r"), X.Zone.R);
				const TSharedPtr<IRobotTacticalPolicy> DefPolicy = RobotTacticalPolicies::Make(Sc.A.Policy, Hold);
				const TSharedPtr<IRobotTacticalPolicy> AttPolicy = RobotTacticalPolicies::Make(X.EnemyPolicy.Policy, Go);
				DefencePolicies.Add(DefPolicy);
				AttackPolicies.Add(AttPolicy);
				if (!Attach(Guard, nullptr, DefenceLooks, DefPolicy, E.Observe, Frame, true) || !Attach(Raider, nullptr, ZoneAt, AttPolicy, ERobotObserve::Panel, Frame, true))
				{
					EndEpisode(TEXT("no_start"));
					return;
				}
			}
			// the rest of the stand reads one robot a side in places: the leaders stand in for their teams there
			Subject = Defenders[0]; Enemy = Attackers[0];
			SubjectPolicy = DefencePolicies[0]; EnemyPolicy = AttackPolicies[0];
		}

		/** An assault's end: every defender out or the objective taken (the attack wins); every attacker out or the
		 *  window run out (the defence wins). The objective is taken once at least one attacker has stood in it, with no
		 *  living defender in it, for Capture seconds; a defender in it pauses that, and it starts again from 0 when no
		 *  attacker is left in it. */
		void StepAssault(const FTacticalStandScenario& Sc, float T, double Now)
		{
			ARobotDuelGameMode* M = G();
			const float Dt = LastStep >= 0. ? float(Now - LastStep) : 0.f;
			LastStep = Now;
			int32 DefAlive = 0, AttAlive = 0, DefIn = 0, AttIn = 0;
			auto Count = [&](const TArray<TWeakObjectPtr<ARobotPawn>>& Team, int32& Alive, int32& In)
			{
				for (const TWeakObjectPtr<ARobotPawn>& W : Team)
					if (const ARobotPawn* R = W.Get(); R && !R->IsOut())
					{
						++Alive;
						const FVector At = R->GetActorLocation();
						if (FVector2D::Distance(FVector2D(At.X, At.Y), ZoneAt) <= ZoneR) ++In;
					}
			};
			Count(Defenders, DefAlive, DefIn);
			Count(Attackers, AttAlive, AttIn);
			if (AttIn > 0)
			{
				InZoneT += Dt * AttIn;
				if (DefIn == 0) HoldT += Dt;
			}
			else HoldT = 0.f;
			if (!M || M->State == ERobotMatchState::Menu) EndEpisode(TEXT("aborted"));
			else if (DefAlive == 0) EndEpisode(TEXT("defenders_out"));
			else if (AttAlive == 0) EndEpisode(TEXT("attackers_out"));
			else if (HoldT >= Sc.Capture) EndEpisode(TEXT("captured"));
			else if (M->State == ERobotMatchState::Over) EndEpisode(TEXT("over"));
			else if (T >= Sc.Window) EndEpisode(TEXT("window"));
		}

		/** Writes an assault episode down: its row (the subject is the defence: see docs/TACTICS.md "Assault" for what
		 *  the columns hold) and its block. */
		void EndAssault(const TCHAR* End)
		{
			const FStandEpisode& E = Plan[Index];
			const FTacticalStandScenario& Sc = Scn(E.Scenario);
			const FTacticalStandSituation& X = Sc.Situations[E.Situation];
			UWorld* W = World.Get();
			const double Now = W ? W->GetTimeSeconds() : 0.;
			const bool bStarted = FCString::Strcmp(End, TEXT("no_start")) != 0;
			const float T = Clock.IsValid() && Clock->T0 >= 0. ? float(Now - Clock->T0) : 0.f;
			struct FSide { int32 Alive = 0, Shots = 0, Hits = 0; float Dealt = 0.f; };
			auto Sum = [](const TArray<TWeakObjectPtr<ARobotPawn>>& Team)
			{
				FSide S;
				for (const TWeakObjectPtr<ARobotPawn>& Wk : Team)
					if (const ARobotPawn* R = Wk.Get())
					{
						S.Alive += R->IsOut() ? 0 : 1;
						S.Shots += R->Tally.Shots; S.Hits += R->Tally.Hits; S.Dealt += R->Tally.Dmg;
					}
				return S;
			};
			const FSide Dfs = Sum(Defenders), Att = Sum(Attackers);
			const bool bOver = FCString::Strcmp(End, TEXT("over")) == 0;
			const bool bAttackWon = bStarted && (FCString::Strcmp(End, TEXT("defenders_out")) == 0 || FCString::Strcmp(End, TEXT("captured")) == 0 || (bOver && Dfs.Alive == 0));
			const bool bDefenceWon = bStarted && !bAttackWon && (FCString::Strcmp(End, TEXT("attackers_out")) == 0 || FCString::Strcmp(End, TEXT("window")) == 0 || bOver);
			const bool bCounts = bStarted && FCString::Strcmp(End, TEXT("stopped")) != 0 && FCString::Strcmp(End, TEXT("aborted")) != 0;
			const int32 N = FMath::Max(1, X.Size);
			const float AttOut = bStarted ? float(N - Att.Alive) / N : 0.f, DefOut = bStarted ? float(N - Dfs.Alive) / N : 0.f;

			FStandGroup& Gr = Groups.FindChecked(GroupKey(E.Scenario, E.Variant, E.Level, E.Observe, E.Situation));
			if (bCounts)
			{
				FRobotTacticalBlock& B = Gr.Blocks.FindOrAdd(E.Block);
				B.Seed = E.Seed;
				++B.RunsA; B.WinsA += bDefenceWon ? 1 : 0;
				Gr.CoreLost[0] += AttOut; Gr.CoreLost[1] += DefOut; Gr.Duration[0] += T; Gr.Alive[0] += Dfs.Alive > 0 ? 1.f : 0.f;
				if (bDefenceWon) ++Gr.Won; else if (bAttackWon) { ++Gr.Lost; Gr.AttackWinAt.Add(T); } else ++Gr.Neither;
				++Gr.Ends.FindOrAdd(End);
				++Episodes;
			}
			else { ++Gr.NoStart; if (!bStarted) ++NoStarts; }

			auto Joined = [](const TArray<TSharedPtr<IRobotTacticalPolicy>>& Ps)
			{
				TArray<FString> Out;
				for (const TSharedPtr<IRobotTacticalPolicy>& P : Ps) if (P.IsValid() && !P->Notes().IsEmpty()) Out.Add(P->Notes());
				return FString::Join(Out, TEXT(" | "));
			};
			const FString DefNotes = FString::Printf(TEXT("size=%d def_alive=%d att_alive=%d hold_s=%.1f att_in_zone_s=%.1f"), X.Size, Dfs.Alive, Att.Alive, HoldT, InZoneT);
			const FString AttNotes = FString::Printf(TEXT("att_shots=%d att_hits=%d %s"), Att.Shots, Att.Hits, *Joined(AttackPolicies));
			const FString Def0 = Joined(DefencePolicies);
			const FString Row = FString::Join(TArray<FString>{
				RunId, Sc.Id, FString::FromInt(Sc.Version), Csv(FamilyName(E.Variant)), Csv(KnobsOf(E.Variant)),
				Csv(ValuesOf(E.Variant)), E.Level, AiOf(E.Level), AiOf(E.Level),
				RobotTacticalSight::ObserveName(E.Observe), Csv(X.Name), FString::FromInt(E.Block), FString::FromInt(E.Seed),
				TEXT("A"), Sc.A.Policy, E.bSubjectRed ? TEXT("red") : TEXT("blue"), X.SubjectKit, X.EnemyKit,
				FString::FromInt(bCounts ? 1 : 0), FString::FromInt(bDefenceWon ? 1 : 0), FString::FromInt(Dfs.Alive > 0 ? 1 : 0), FString::FromInt(bStarted && Att.Alive == 0 ? 1 : 0),
				FString::Printf(TEXT("%.3f"), AttOut), FString::Printf(TEXT("%.2f"), T), End,
				FString::Printf(TEXT("%.0f"), Dfs.Dealt), FString::Printf(TEXT("%.0f"), Att.Dealt), FString::FromInt(Dfs.Shots), FString::FromInt(Dfs.Hits),
				Csv(Def0.IsEmpty() ? DefNotes : DefNotes + TEXT(" ") + Def0), Csv(AttNotes),
				FString::Printf(TEXT("%.2f"), FPlatformTime::Seconds() - EpisodeWall), FString::Printf(TEXT("%.3f"), DefOut) }, TEXT(","));
			FFileHelper::SaveStringToFile(Row + LINE_TERMINATOR, *(Dir / TEXT("episodes.csv")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
			UE_LOG(LogTemp, Display, TEXT("TACTICAL_LAB_EPISODE %d/%d %s %s %s %s %s block=%d seed=%d defence=%s defence_won=%d end=%s t=%.1f defenders=%d/%d attackers=%d/%d"),
				Index + 1, Plan.Num(), *Sc.Id, *LabelOf(E.Variant), *X.Name, *E.Level,
				RobotTacticalSight::ObserveName(E.Observe), E.Block, E.Seed, E.bSubjectRed ? TEXT("red") : TEXT("blue"), bDefenceWon ? 1 : 0, End, T, Dfs.Alive, N, Att.Alive, N);

			if (W) UGameplayStatics::SetGlobalTimeDilation(W, 1.f);
			Detach();
			Phase = EPhase::Next;
		}

		bool Attach(ARobotPawn* R, ARobotPawn* Other, const FVector2D& OtherAt, const TSharedPtr<IRobotTacticalPolicy>& Policy, ERobotObserve Observe, const FStandFrame& Frame, bool bFollowTarget = false)
		{
			ARobotAIController* AI = R ? Cast<ARobotAIController>(R->GetController()) : nullptr;
			if (!AI || !Policy.IsValid()) return false;
			TSharedRef<FTacticalPilot> Pilot = MakeShared<FTacticalPilot>();
			Pilot->Policy = Policy;
			Pilot->bFollowTarget = bFollowTarget;
			Pilot->Foe = Other;
			Pilot->Game = G();
			Pilot->Observe = Observe;
			Pilot->Frame = Frame;
			Pilot->FoeStart = OtherAt;
			Pilot->Clock = Clock;
			AI->Script = Pilot;
			return true;
		}

		void Detach()
		{
			TArray<TWeakObjectPtr<ARobotPawn>> All = { Subject, Enemy };
			All.Append(Defenders);
			All.Append(Attackers);
			for (const TWeakObjectPtr<ARobotPawn>& R : All)
				if (R.IsValid())
					if (ARobotAIController* AI = Cast<ARobotAIController>(R->GetController())) AI->Script.Reset();
			Defenders.Reset(); Attackers.Reset(); DefencePolicies.Reset(); AttackPolicies.Reset();
		}

		void EndEpisode(const TCHAR* End)
		{
			const FStandEpisode& E = Plan[Index];
			const FTacticalStandScenario& Sc = Scn(E.Scenario);
			if (FRobotTacticalLab::IsAssault(Sc)) { EndAssault(End); return; }
			const FTacticalStandSituation& X = Sc.Situations[E.Situation];
			UWorld* W = World.Get();
			const double Now = W ? W->GetTimeSeconds() : 0.;
			const ARobotPawn* Sub = Subject.Get();
			const ARobotPawn* Foe = Enemy.Get();
			const bool bStarted = FCString::Strcmp(End, TEXT("no_start")) != 0;
			const float T = Clock.IsValid() && Clock->T0 >= 0. ? float(Now - Clock->T0) : 0.f;
			const bool bAlive = bStarted && Sub && !Sub->IsOut();
			const bool bFoeOut = bStarted && (!Foe || Foe->IsOut());
			const float CoreLost = bStarted && Foe ? FMath::Max(0.f, FoeCoreStart - CoreNow(*Foe)) / FoeCoreFull : 0.f;
			// the subject's own core: what it gave for it (a dead subject has lost it all)
			const float OwnLost = !bStarted ? 0.f : !Sub ? 1.f : Sub->IsOut() ? 1.f : FMath::Max(0.f, SubCoreStart - CoreNow(*Sub)) / SubCoreFull;
			bool bSuccess = false;
			if (Sc.Metric == TEXT("alive_core")) bSuccess = bAlive && (bFoeOut || (T >= Sc.Window - 0.05f && CoreLost >= Sc.CoreShare));
			else if (Sc.Metric == TEXT("trade")) bSuccess = bAlive && (bFoeOut || (T >= Sc.Window - 0.05f && CoreLost >= Sc.CoreShare && CoreLost > OwnLost));
			else bSuccess = bAlive && bFoeOut && T <= Sc.Window + 0.05f;
			// stopping a run cuts the episode short: it is written down but does not count
			const bool bCounts = bStarted && FCString::Strcmp(End, TEXT("stopped")) != 0 && FCString::Strcmp(End, TEXT("aborted")) != 0;

			FStandGroup& Gr = Groups.FindChecked(GroupKey(E.Scenario, E.Variant, E.Level, E.Observe, E.Situation));
			if (bCounts)
			{
				FRobotTacticalBlock& B = Gr.Blocks.FindOrAdd(E.Block);
				B.Seed = E.Seed;
				if (E.bA) { ++B.RunsA; B.WinsA += bSuccess ? 1 : 0; }
				else { ++B.RunsB; B.WinsB += bSuccess ? 1 : 0; }
				const int32 K = E.bA ? 0 : 1;
				Gr.CoreLost[K] += CoreLost; Gr.Duration[K] += T; Gr.Alive[K] += bAlive ? 1.f : 0.f;
				if (bSuccess) ++Gr.Won; else if (!bAlive) ++Gr.Lost; else ++Gr.Neither;
				++Episodes;
			}
			else { ++Gr.NoStart; if (!bStarted) ++NoStarts; }

			const bool bPlayA = E.bA || bControl || FRobotTacticalLab::IsLadder(Sc);
			const FString Row = FString::Join(TArray<FString>{
				RunId, Sc.Id, FString::FromInt(Sc.Version), Csv(FamilyName(E.Variant)), Csv(KnobsOf(E.Variant)),
				Csv(ValuesOf(E.Variant)), E.Level, AiOf(E.Level), AiOf(EnemyLevel(Sc, E.Level)),
				RobotTacticalSight::ObserveName(E.Observe), X.Role, FString::FromInt(E.Block), FString::FromInt(E.Seed),
				E.bA ? TEXT("A") : TEXT("B"), bPlayA ? Sc.A.Policy : Sc.B.Policy, E.bSubjectRed ? TEXT("red") : TEXT("blue"), X.SubjectKit, X.EnemyKit,
				FString::FromInt(bCounts ? 1 : 0), FString::FromInt(bSuccess ? 1 : 0), FString::FromInt(bAlive ? 1 : 0), FString::FromInt(bFoeOut ? 1 : 0),
				FString::Printf(TEXT("%.3f"), CoreLost), FString::Printf(TEXT("%.2f"), T), End,
				FString::Printf(TEXT("%.0f"), Sub ? Sub->Tally.Dmg : 0.f), FString::Printf(TEXT("%.0f"), Foe ? Foe->Tally.Dmg : 0.f),
				FString::FromInt(Sub ? Sub->Tally.Shots : 0), FString::FromInt(Sub ? Sub->Tally.Hits : 0),
				Csv(SubjectPolicy.IsValid() ? SubjectPolicy->Notes() : FString()), Csv(EnemyPolicy.IsValid() ? EnemyPolicy->Notes() : FString()),
				FString::Printf(TEXT("%.2f"), FPlatformTime::Seconds() - EpisodeWall), FString::Printf(TEXT("%.3f"), OwnLost) }, TEXT(","));
			FFileHelper::SaveStringToFile(Row + LINE_TERMINATOR, *(Dir / TEXT("episodes.csv")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
			UE_LOG(LogTemp, Display, TEXT("TACTICAL_LAB_EPISODE %d/%d %s %s %s %s block=%d seed=%d %s subject=%s success=%d end=%s t=%.1f core_lost=%.2f"),
				Index + 1, Plan.Num(), *Sc.Id, *LabelOf(E.Variant), *E.Level,
				RobotTacticalSight::ObserveName(E.Observe), E.Block, E.Seed, E.bA ? TEXT("A") : TEXT("B"), E.bSubjectRed ? TEXT("red") : TEXT("blue"),
				bSuccess ? 1 : 0, End, T, CoreLost);

			if (W) UGameplayStatics::SetGlobalTimeDilation(W, 1.f);
			Detach();
			Phase = EPhase::Next;
		}

		// ---------------------------------------------------------------- results

		/** Own against opposing for one scenario, variant, level and observation. */
		struct FCell
		{
			int32 Scenario = 0, Variant = INDEX_NONE;
			FString Level;
			ERobotObserve Observe = ERobotObserve::Panel;
			FRobotTacticalCompare Own, Opp;
			FRobotTacticalJudgement J;
			const FStandGroup* OwnG = nullptr;
			const FStandGroup* OppG = nullptr;
			/** A ladder: Own is the lower level's success rate over all its duels (FRobotTacticalLab::Rate), and each duel
			 *  situation has its own rate here, by its index in the scenario. */
			bool bLadder = false;
			TArray<TPair<int32, FRobotTacticalCompare>> Duels;
			int32 Won = 0, Lost = 0, Neither = 0, NoStart = 0;
			float CoreTaken = 0.f, Duration = 0.f;
			/** An assault: one cell per team size (Situation), Own the defence's win rate, OwnG its episodes. */
			bool bAssault = false;
			int32 Situation = INDEX_NONE;
		};

		TArray<FCell> Cells() const
		{
			TArray<FCell> Out;
			TSet<FString> Seen;
			for (const FString& Key : GroupOrder)
			{
				const FStandGroup& Gr = Groups.FindChecked(Key);
				const FTacticalStandScenario& Sc = Scn(Gr.Scenario);
				FCell C;
				C.Scenario = Gr.Scenario; C.Variant = Gr.Variant; C.Level = Gr.Level; C.Observe = Gr.Observe;
				if (FRobotTacticalLab::IsAssault(Sc))
				{
					// every team size is a question of its own: the defence's win rate over its blocks
					TArray<FRobotTacticalBlock> Blocks;
					Gr.Blocks.GenerateValueArray(Blocks);
					C.bAssault = true;
					C.Situation = Gr.Situation;
					C.OwnG = &Gr;
					C.Own = FRobotTacticalLab::Rate(Blocks, Def.Verdict, uint32(Def.Verdict.BootstrapSeed));
					C.J = FRobotTacticalLab::JudgeBand(C.Own, Sc.Floor, Sc.Ceiling, Def.Verdict);
					if (bControl) C.J.Cause = TEXT("control run: an assault plays its one arm in every episode anyway; no verdict");
					C.Won = Gr.Won; C.Lost = Gr.Lost; C.Neither = Gr.Neither; C.NoStart = Gr.NoStart;
					C.CoreTaken = Gr.CoreLost[0]; C.Duration = Gr.Duration[0];
					Out.Add(C);
					continue;
				}
				const FString CellKey = FString::Printf(TEXT("%d|%d|%s|%d"), Gr.Scenario, Gr.Variant, *Gr.Level, int32(Gr.Observe));
				if (Seen.Contains(CellKey)) continue;
				Seen.Add(CellKey);
				if (FRobotTacticalLab::IsLadder(Sc))
				{
					// every duel of a block counts together: the block is one seed, each situation from both sides
					C.bLadder = true;
					TMap<int32, FRobotTacticalBlock> Pool;
					for (int32 X = 0; X < Sc.Situations.Num(); ++X)
					{
						const FStandGroup* S = Groups.Find(GroupKey(Gr.Scenario, Gr.Variant, Gr.Level, Gr.Observe, X));
						if (!S) continue;
						TArray<FRobotTacticalBlock> Blocks;
						S->Blocks.GenerateValueArray(Blocks);
						C.Duels.Emplace(X, FRobotTacticalLab::Rate(Blocks, Def.Verdict, uint32(Def.Verdict.BootstrapSeed)));
						for (const FRobotTacticalBlock& B : Blocks)
						{
							FRobotTacticalBlock& P = Pool.FindOrAdd(B.Seed);
							P.Seed = B.Seed; P.WinsA += B.WinsA; P.RunsA += B.RunsA; P.WinsB += B.WinsB; P.RunsB += B.RunsB;
						}
						C.Won += S->Won; C.Lost += S->Lost; C.Neither += S->Neither; C.NoStart += S->NoStart;
						C.CoreTaken += S->CoreLost[0] + S->CoreLost[1]; C.Duration += S->Duration[0] + S->Duration[1];
					}
					TArray<FRobotTacticalBlock> All;
					Pool.GenerateValueArray(All);
					C.Own = FRobotTacticalLab::Rate(All, Def.Verdict, uint32(Def.Verdict.BootstrapSeed));
					C.J = FRobotTacticalLab::JudgeCeiling(C.Own, Sc.Ceiling, Def.Verdict);
					if (bControl) C.J.Cause = TEXT("control run: a ladder plays A in every episode anyway; no verdict");
					Out.Add(C);
					continue;
				}
				for (int32 X = 0; X < Sc.Situations.Num(); ++X)
				{
					const FStandGroup* S = Groups.Find(GroupKey(Gr.Scenario, Gr.Variant, Gr.Level, Gr.Observe, X));
					if (!S) continue;
					TArray<FRobotTacticalBlock> Blocks;
					S->Blocks.GenerateValueArray(Blocks);
					// the same bootstrap seed for every cell: a cell's interval does not depend on what else ran
					const FRobotTacticalCompare Cmp = FRobotTacticalLab::Compare(Blocks, Def.Verdict, uint32(Def.Verdict.BootstrapSeed));
					if (Sc.Situations[X].Role.Equals(TEXT("own"), ESearchCase::IgnoreCase)) { C.Own = Cmp; C.OwnG = S; }
					else { C.Opp = Cmp; C.OppG = S; }
				}
				C.J = FRobotTacticalLab::Judge(C.Own, C.Opp, Def.Verdict);
				if (bControl) C.J.Cause = TEXT("control run (A against A): no verdict; the difference should be near zero");
				Out.Add(C);
			}
			return Out;
		}

		/** The subject levels the plan flies, in plan order (a ladder brings its own). */
		TArray<FString> PlannedLevels() const
		{
			TArray<FString> Out;
			for (const FStandEpisode& E : Plan) Out.AddUnique(E.Level);
			return Out.IsEmpty() ? Levels : Out;
		}

		FString VerdictText(const FCell& C) const { return bControl ? FString(TEXT("CONTROL")) : FString(FRobotTacticalLab::VerdictName(C.J.Verdict)); }

		void WriteSummary(const TArray<FCell>& All) const
		{
			FString Out = TEXT("run_id,scenario,scenario_version,sweep,knob,value,level,ai_level,observe,situation,blocks,runs_a,rate_a,runs_b,rate_b,diff,lo,hi,mean_core_lost_a,mean_core_lost_b,mean_duration_a,mean_duration_b,not_counted,verdict,cause") LINE_TERMINATOR;
			for (const FCell& C : All)
			{
				const FTacticalStandScenario& Sc = Scn(C.Scenario);
				const FString Family = Csv(FamilyName(C.Variant)), Knobs = Csv(KnobsOf(C.Variant)), Values = Csv(ValuesOf(C.Variant));
				if (C.bAssault && C.OwnG)
				{
					// an assault: one row per team size. runs_a and rate_a are its episodes and the defence's win rate; diff,
					// lo and hi the mean block rate and its interval; mean_core_lost_a and _b the share of attackers and of
					// defenders put out; mean_duration_a the mean length of a fight.
					const FStandGroup& Gr = *C.OwnG;
					const int32 Runs = FMath::Max(1, C.Own.RunsA);
					Out += FString::Join(TArray<FString>{
						RunId, Sc.Id, FString::FromInt(Sc.Version), Family, Knobs,
						Values, C.Level, AiOf(C.Level), RobotTacticalSight::ObserveName(C.Observe),
						Csv(Sc.Situations[C.Situation].Name), FString::FromInt(C.Own.Blocks), FString::FromInt(C.Own.RunsA), FString::Printf(TEXT("%.3f"), C.Own.RateA), TEXT("0"), TEXT("0.000"),
						FString::Printf(TEXT("%.3f"), C.Own.Diff), FString::Printf(TEXT("%.3f"), C.Own.Lo), FString::Printf(TEXT("%.3f"), C.Own.Hi),
						FString::Printf(TEXT("%.3f"), Gr.CoreLost[0] / Runs), FString::Printf(TEXT("%.3f"), Gr.CoreLost[1] / Runs), FString::Printf(TEXT("%.2f"), Gr.Duration[0] / Runs), TEXT("0.00"),
						FString::FromInt(Gr.NoStart), VerdictText(C), Csv(C.J.Cause) }, TEXT(",")) + LINE_TERMINATOR;
					continue;
				}
				if (C.bLadder)
				{
					// a ladder: one row per duel and one for all of them, which carries the verdict. runs_a and rate_a are
					// every episode and the lower level's success rate; diff, lo and hi the mean block rate and its interval.
					auto Row = [&](const FString& Situation, const FRobotTacticalCompare& Cmp, const FStandGroup* Gr, bool bVerdict)
					{
						const int32 Runs = FMath::Max(1, Cmp.RunsA);
						const float Core = Gr ? Gr->CoreLost[0] + Gr->CoreLost[1] : C.CoreTaken, Time = Gr ? Gr->Duration[0] + Gr->Duration[1] : C.Duration;
						Out += FString::Join(TArray<FString>{
							RunId, Sc.Id, FString::FromInt(Sc.Version), Family, Knobs, Values, C.Level, AiOf(C.Level), RobotTacticalSight::ObserveName(C.Observe),
							Csv(Situation), FString::FromInt(Cmp.Blocks), FString::FromInt(Cmp.RunsA), FString::Printf(TEXT("%.3f"), Cmp.RateA), TEXT("0"), TEXT("0.000"),
							FString::Printf(TEXT("%.3f"), Cmp.Diff), FString::Printf(TEXT("%.3f"), Cmp.Lo), FString::Printf(TEXT("%.3f"), Cmp.Hi),
							FString::Printf(TEXT("%.3f"), Core / Runs), TEXT("0.000"), FString::Printf(TEXT("%.2f"), Time / Runs), TEXT("0.00"),
							FString::FromInt(Gr ? Gr->NoStart : C.NoStart), bVerdict ? VerdictText(C) : FString(TEXT("-")), bVerdict ? Csv(C.J.Cause) : FString() }, TEXT(",")) + LINE_TERMINATOR;
					};
					for (const TPair<int32, FRobotTacticalCompare>& Duel : C.Duels)
						Row(DuelName(Sc.Situations[Duel.Key]), Duel.Value, Groups.Find(GroupKey(C.Scenario, C.Variant, C.Level, C.Observe, Duel.Key)), false);
					Row(TEXT("all"), C.Own, nullptr, true);
					continue;
				}
				for (int32 K = 0; K < 2; ++K)
				{
					const FRobotTacticalCompare& Cmp = K == 0 ? C.Own : C.Opp;
					const FStandGroup* Gr = K == 0 ? C.OwnG : C.OppG;
					if (!Gr) continue;
					Out += FString::Join(TArray<FString>{
						RunId, Sc.Id, FString::FromInt(Sc.Version), Family, Knobs, Values, C.Level, AiOf(C.Level), RobotTacticalSight::ObserveName(C.Observe),
						K == 0 ? TEXT("own") : TEXT("opposing"), FString::FromInt(Cmp.Blocks), FString::FromInt(Cmp.RunsA), FString::Printf(TEXT("%.3f"), Cmp.RateA),
						FString::FromInt(Cmp.RunsB), FString::Printf(TEXT("%.3f"), Cmp.RateB), FString::Printf(TEXT("%.3f"), Cmp.Diff), FString::Printf(TEXT("%.3f"), Cmp.Lo),
						FString::Printf(TEXT("%.3f"), Cmp.Hi),
						FString::Printf(TEXT("%.3f"), Gr->CoreLost[0] / FMath::Max(1, Cmp.RunsA)), FString::Printf(TEXT("%.3f"), Gr->CoreLost[1] / FMath::Max(1, Cmp.RunsB)),
						FString::Printf(TEXT("%.2f"), Gr->Duration[0] / FMath::Max(1, Cmp.RunsA)), FString::Printf(TEXT("%.2f"), Gr->Duration[1] / FMath::Max(1, Cmp.RunsB)),
						FString::FromInt(Gr->NoStart), VerdictText(C), Csv(C.J.Cause) }, TEXT(",")) + LINE_TERMINATOR;
				}
			}
			for (const TPair<int32, FString>& N : NotImplemented)
				Out += FString::Printf(TEXT("%s,%s,%d,-,-,-,-,-,-,-,0,0,0,0,0,0,0,0,0,0,0,0,0,NOT_IMPLEMENTED,%s") LINE_TERMINATOR, *RunId, *Scn(N.Key).Id, Scn(N.Key).Version, *Csv(FString::Printf(TEXT("policy %s is not in the code"), *N.Value)));
			FFileHelper::SaveStringToFile(Out, *(Dir / TEXT("summary.csv")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}

		static FString Pct(float V) { return FString::Printf(TEXT("%.0f%%"), V * 100.f); }
		/** A ladder duel by its kit robots: "duel kit_brawler_gun" for a mirror match, else both. */
		static FString DuelName(const FTacticalStandSituation& X)
		{
			return X.SubjectKit == X.EnemyKit ? TEXT("duel ") + X.SubjectKit : FString::Printf(TEXT("duel %s vs %s"), *X.SubjectKit, *X.EnemyKit);
		}
		static FString Pts(float V) { return FString::Printf(TEXT("%+.0f"), V * 100.f); }
		static FString Range(const FRobotTacticalCompare& C) { return FString::Printf(TEXT("[%+.0f, %+.0f]"), C.Lo * 100.f, C.Hi * 100.f); }

		void WriteReport(const TArray<FCell>& All, bool bAborted, double WallTotal) const
		{
			const FRobotDuelData* D = Data();
			FString R = FString::Printf(TEXT("# Tactical stand run %s\n\n"), *RunId);
			if (bAborted) R += TEXT("**The run was stopped before the end. Only what was measured is below.**\n\n");
			R += FString::Printf(TEXT("- Commit: `%s`; build: %s; engine %s\n"), *Commit,
#if UE_BUILD_SHIPPING
				TEXT("Shipping"),
#else
				TEXT("Development / Editor"),
#endif
				*FEngineVersion::Current().ToString());
			R += FString::Printf(TEXT("- Data: RobotDuelData.json version %d; %s version %d (crc %08x)%s\n"), D ? D->Version : 0, *FPaths::GetCleanFilename(StandPath), Def.Version, FCrc::StrCrc32(*DataText),
				StandPath == FRobotTacticalLab::DataPath() ? TEXT("") : *FString::Printf(TEXT(", read from `%s` (stand=)"), *StandPath));
			const FString Pace = TickRate > 0 ? FString::Printf(TEXT("fixed step of 1/%d s, as fast as the machine allows"), TickRate) : FString::Printf(TEXT("speed %.0fx of real frame time"), Speed);
			const FString What = !Grid.IsEmpty() ? FString::Printf(TEXT("Grid of %d points (vary=)"), Grid.Num()) : SweepArg.IsEmpty() ? FString::Printf(TEXT("Suite %s"), *Suite) : FString::Printf(TEXT("Sweep %s"), *SweepArg);
			R += FString::Printf(TEXT("- %s; levels: %s; the enemy flies at %s (a ladder at its own); %s\n"), *What,
				*FString::JoinBy(PlannedLevels(), TEXT(", "), [&](const FString& L) { return FString::Printf(TEXT("%s (ai %s)"), *L, *AiOf(L)); }),
				Def.EnemyLevel.IsEmpty() ? TEXT("the subject's level") : *FString::Printf(TEXT("%s (ai %s)"), *Def.EnemyLevel, *AiOf(Def.EnemyLevel)), *Pace);
			FString Ov;
			for (const TPair<FString, float>& O : Def.Overrides) Ov += FString::Printf(TEXT("%s`%s` = %g"), Ov.IsEmpty() ? TEXT("") : TEXT(", "), *O.Key, O.Value);
			R += FString::Printf(TEXT("- Overrides for the run (put back at the end, never saved): %s\n"), Ov.IsEmpty() ? TEXT("none") : *Ov);
			if (!Sets.IsEmpty())
				R += FString::Printf(TEXT("- Launch values (set=, pace=; put back at the end): %s\n"), *FString::JoinBy(Sets, TEXT(", "), [&](const FRobotTacticalSet& S)
				{
					const TPair<FString, double>* A = LaunchApplied.FindByPredicate([&](const TPair<FString, double>& P) { return P.Key == S.Knob; });
					return FString::Printf(TEXT("`%s`%s"), *S.Label(), A && S.bScale ? *FString::Printf(TEXT(" (%s)"), *FString::SanitizeFloat(A->Value)) : TEXT(""));
				}));
			if (!Axes.IsEmpty())
				R += FString::Printf(TEXT("- Grid (vary=): %s\n"), *FString::JoinBy(Axes, TEXT("; "), [](const TArray<FRobotTacticalSet>& Axis)
				{
					return FString::Printf(TEXT("`%s` %s"), *Axis[0].Knob, *FString::JoinBy(Axis, TEXT("/"), [](const FRobotTacticalSet& S) { return S.ValueText(); }));
				}));
			R += FString::Printf(TEXT("- Movement pace %.0f%% (rd.MovementPercent; the legs' speed and acceleration, dash and pounce scaled from the data)\n"), RunPace);
			R += FString::Printf(TEXT("- Episodes: %d counted, %d could not start; wall time %s\n"), Episodes, NoStarts, *Hms(WallTotal));
			for (const TPair<int32, double>& Wt : ScenarioWall) R += FString::Printf(TEXT("  - %s: %s\n"), *Scn(Wt.Key).Id, *Hms(Wt.Value));
			R += FString::Printf(TEXT("- Arguments: `%s`\n"), *Args);
			R += FString::Printf(TEXT("- An A/B scenario's verdict is taken at %s: PASS needs A at least %.0f points ahead of B in its own situation with the lower end of the %.0f%% bootstrap interval over blocks above zero, and B as good as A (A at most %.0f points ahead) in the opposing situation. See docs/TACTICS.md.\n\n"),
				*Def.DecideLevel, Def.Verdict.Margin * 100.f, Def.Verdict.Interval * 100.f, Def.Verdict.EqualTolerance * 100.f);
			if (bControl) R += TEXT("**Control run: the subject plays A in both arms of every block. The differences below are the stand's own noise and should sit near zero.**\n\n");

			TArray<int32> Done;
			for (const FCell& C : All) Done.AddUnique(C.Scenario);
			for (const TPair<int32, FString>& N : NotImplemented) Done.AddUnique(N.Key);
			for (const int32 S : Done)
			{
				const FTacticalStandScenario& Sc = Scn(S);
				const FString* Missing = NotImplemented.Find(S);
				if (FRobotTacticalLab::IsLadder(Sc) && !Missing) { R += LadderSection(S, All); continue; }
				if (FRobotTacticalLab::IsAssault(Sc) && !Missing) { R += AssaultSection(S, All); continue; }
				FString Headline = Missing ? FString(TEXT("NOT_IMPLEMENTED")) : FString(TEXT("not run at the deciding level"));
				for (const FCell& C : All)
					if (C.Scenario == S && C.Variant == INDEX_NONE && C.Level == Def.DecideLevel)
						Headline = Headline.StartsWith(TEXT("not run")) ? VerdictText(C) : Headline + TEXT(" / ") + VerdictText(C);
				R += FString::Printf(TEXT("## %s %s (v%d): %s\n\n%s\n\n"), *Sc.Id, *Sc.Name, Sc.Version, *Headline, *Sc.Question);
				if (Missing) { R += FString::Printf(TEXT("Policy `%s` is not in the code, so nothing was run.\n\n"), **Missing); continue; }
				R += FString::Printf(TEXT("A: `%s`, B: `%s`. Success: %s. Window %.0f s.\n\n"), *Sc.A.Policy, bControl ? *Sc.A.Policy : *Sc.B.Policy,
					Sc.Metric == TEXT("alive_core") ? *FString::Printf(TEXT("alive at the end with at least %.0f%% of the enemy core (torso and its plates) taken, or the enemy out"), Sc.CoreShare * 100.f)
					: Sc.Metric == TEXT("trade") ? *FString::Printf(TEXT("alive at the end having taken at least %.0f%% of the enemy core (torso and its plates) and more of it than of its own, or the enemy out"), Sc.CoreShare * 100.f)
					: TEXT("the enemy is out and the subject is not"),
					Sc.Window);
				for (const FTacticalStandSituation& X : Sc.Situations)
					R += FString::Printf(TEXT("- %s: %s (subject %s, enemy %s, enemy plays `%s`%s%s)\n"), *X.Role, *X.Name, *X.SubjectKit, *X.EnemyKit, *X.EnemyPolicy.Policy,
						X.EnemyCore < 1.f ? *FString::Printf(TEXT(", enemy core at %.0f%%"), X.EnemyCore * 100.f) : TEXT(""),
						X.SubjectCore < 1.f ? *FString::Printf(TEXT(", subject core at %.0f%%"), X.SubjectCore * 100.f) : TEXT(""));
				R += TEXT("\n| Level | Observe | Situation | Blocks | A | B | A - B (points) | 95% interval | Verdict |\n|---|---|---|---|---|---|---|---|---|\n");
				for (const FCell& C : All)
				{
					if (C.Scenario != S || C.Variant != INDEX_NONE) continue;
					for (int32 K = 0; K < 2; ++K)
					{
						const FRobotTacticalCompare& Cmp = K == 0 ? C.Own : C.Opp;
						R += FString::Printf(TEXT("| %s | %s | %s | %d | %s | %s | %s | %s | %s |\n"), *C.Level, RobotTacticalSight::ObserveName(C.Observe), K == 0 ? TEXT("own") : TEXT("opposing"),
							Cmp.Blocks, *Pct(Cmp.RateA), *Pct(Cmp.RateB), *Pts(Cmp.Diff), *Range(Cmp), K == 0 ? *VerdictText(C) : TEXT(""));
					}
				}
				R += TEXT("\n");
				for (const FCell& C : All)
					if (C.Scenario == S && C.Variant == INDEX_NONE)
						R += FString::Printf(TEXT("- %s, %s: %s. %s\n"), *C.Level, RobotTacticalSight::ObserveName(C.Observe), *VerdictText(C), *C.J.Cause);
				R += TEXT("\n");

				// sweeps and the vary= grid: where the answer flips, and the best values
				TArray<int32> Families; // a scenario sweep by its index; INDEX_NONE is the grid
				for (const FCell& C : All) if (C.Scenario == S && C.Variant != INDEX_NONE) Families.AddUnique(Variants[C.Variant].Sweep);
				for (const int32 K : Families)
				{
					TArray<FString> Keys;
					for (const FCell& C : All) if (C.Scenario == S && C.Variant != INDEX_NONE && Variants[C.Variant].Sweep == K) Keys.AddUnique(FString::Printf(TEXT("%s|%d"), *C.Level, int32(C.Observe)));
					for (const FString& LK : Keys)
					{
						TArray<const FCell*> Row;
						for (const FCell& C : All) if (C.Scenario == S && C.Variant != INDEX_NONE && Variants[C.Variant].Sweep == K && FString::Printf(TEXT("%s|%d"), *C.Level, int32(C.Observe)) == LK) Row.Add(&C);
						Row.Sort([&](const FCell& A, const FCell& B) { return PointLess(A.Variant, B.Variant); });
						if (Row.IsEmpty()) continue;
						R += FString::Printf(TEXT("### %s %s: `%s` (%s, %s)\n\n| Value | Own A - B | Own interval | Opposing A - B | Opposing interval | Verdict |\n|---|---|---|---|---|---|\n"),
							K == INDEX_NONE ? TEXT("Grid") : TEXT("Sweep"), *FamilyName(Row[0]->Variant), *KnobsOf(Row[0]->Variant), *Row[0]->Level, RobotTacticalSight::ObserveName(Row[0]->Observe));
						for (const FCell* C : Row)
							R += FString::Printf(TEXT("| %s | %s | %s | %s | %s | %s |\n"), *ValuesOf(C->Variant), *Pts(C->Own.Diff), *Range(C->Own), *Pts(C->Opp.Diff), *Range(C->Opp), *VerdictText(*C));
						R += TEXT("\n") + SweepReading(Row) + TEXT("\n\n");
					}
				}
				if (!Sc.Notes.IsEmpty()) R += FString::Printf(TEXT("Notes: %s\n\n"), *Sc.Notes);
			}
			R += TEXT("## How to read this\n\nEach block is one seed: A and B, each with the subject on blue and on red. The rates are the share of episodes that met the scenario's success condition; A - B is the mean over blocks of A's rate less B's, and the interval is a percentile bootstrap over blocks. A scenario that does not pass is a result, reported with its cause; the stand never tunes the game until it passes. Per-episode rows are in episodes.csv, the numbers above in summary.csv, and the run's inputs in manifest.json.\n");
			FFileHelper::SaveStringToFile(R, *(Dir / TEXT("report.md")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}

		/** An assault's part of the report: each team size with the defence's win rate, how the fights ended and the
		 *  verdict; what a shorter window would have given; and its sweeps. */
		FString AssaultSection(int32 S, const TArray<FCell>& All) const
		{
			const FTacticalStandScenario& Sc = Scn(S);
			TArray<const FCell*> Base;
			for (const FCell& C : All) if (C.Scenario == S && C.Variant == INDEX_NONE) Base.Add(&C);
			FString Headline;
			for (const FCell* C : Base)
				if (C->Level == Def.DecideLevel)
					Headline += FString::Printf(TEXT("%s%s %s"), Headline.IsEmpty() ? TEXT("") : TEXT(" / "), *Sc.Situations[C->Situation].Name, *VerdictText(*C));
			if (Headline.IsEmpty()) Headline = Base.IsEmpty() ? TEXT("only sweeps were run") : TEXT("not run at the deciding level");
			FString R = FString::Printf(TEXT("## %s %s (v%d, assault, layout %s): %s\n\n%s\n\n"), *Sc.Id, *Sc.Name, Sc.Version, *FRobotTacticalLab::LayoutOf(Def, Sc), *Headline, *Sc.Question);
			const FString Attack = Sc.Situations.Num() ? Sc.Situations[0].EnemyPolicy.Policy : FString(TEXT("?"));
			R += FString::Printf(TEXT("The defence holds its posts with `%s`; the attack plays `%s` toward the objective. Both teams fly the same level with the same robots, and each seed is played with the defence on blue and on red. The attack wins by putting every defender out, or by holding the objective with no living defender in it for %.0f s; the defence wins by putting every attacker out, or when the window of %.0f s runs out. PASS needs the whole %.0f%% interval of the defence's win rate above %.0f%% (an edge) and under %.0f%% (not too strong).\n\n"),
				*Sc.A.Policy, *Attack, Sc.Capture, Sc.Window, Def.Verdict.Interval * 100.f, Sc.Floor * 100.f, Sc.Ceiling * 100.f);
			for (const FTacticalStandSituation& X : Sc.Situations)
				R += FString::Printf(TEXT("- %s: %d a side, defence %s, attack %s, objective r = %.0f m\n"), *X.Name, X.Size, *X.SubjectKit, *X.EnemyKit, X.Zone.R);
			auto Ends = [](const FStandGroup* Gr, const TCHAR* Key) { const int32* N = Gr ? Gr->Ends.Find(Key) : nullptr; return N ? *N : 0; };
			if (!Base.IsEmpty())
			{
				R += FString::Printf(TEXT("\n| Level | Observe | Size | Episodes | Defence won: attackers out / window | Attack won: defenders out / taken | Defence win rate | %.0f%% interval | Mean fight | Verdict |\n|---|---|---|---|---|---|---|---|---|---|\n"), Def.Verdict.Interval * 100.f);
				for (const FCell* C : Base)
				{
					const int32 Runs = FMath::Max(1, C->Own.RunsA);
					R += FString::Printf(TEXT("| %s | %s | %s | %d | %d / %d | %d / %d | %s | [%s, %s] | %.0f s | %s |\n"), *C->Level, RobotTacticalSight::ObserveName(C->Observe), *Sc.Situations[C->Situation].Name, C->Own.RunsA,
						Ends(C->OwnG, TEXT("attackers_out")), Ends(C->OwnG, TEXT("window")), Ends(C->OwnG, TEXT("defenders_out")), Ends(C->OwnG, TEXT("captured")),
						*Pct(C->Own.RateA), *Pct(C->Own.Lo), *Pct(C->Own.Hi), C->Duration / Runs, *VerdictText(*C));
				}
				R += TEXT("\n");
				for (const FCell* C : Base)
				{
					const int32 Runs = FMath::Max(1, C->Own.RunsA);
					R += FString::Printf(TEXT("- %s, %s: %s. %s. On average %.0f%% of the attackers and %.0f%% of the defenders were put out.\n"), *C->Level, *Sc.Situations[C->Situation].Name, *VerdictText(*C), *C->J.Cause,
						C->OwnG ? C->OwnG->CoreLost[0] / Runs * 100.f : 0.f, C->OwnG ? C->OwnG->CoreLost[1] / Runs * 100.f : 0.f);
				}
				// the attack does not know the clock, so a fight cut at an earlier second is the same fight up to there: an attack
				// win after that second would have been the defence's (the window), every other result stays as it is
				TArray<float> Cuts;
				for (float Cut = 60.f; Cut < Sc.Window - 0.5f; Cut += 30.f) Cuts.Add(Cut);
				Cuts.Add(Sc.Window);
				R += TEXT("\n### How the window decides\n\nThe defence's win rate had the window been shorter: the same fights cut at that second (the attack does not know the clock, so an attack win after the cut would have been a defence win, and nothing else changes).\n\n| Level | Size |");
				for (const float Cut : Cuts) R += FString::Printf(TEXT(" %.0f s |"), Cut);
				R += TEXT("\n|---|---|");
				for (int32 K = 0; K < Cuts.Num(); ++K) R += TEXT("---|");
				R += TEXT("\n");
				for (const FCell* C : Base)
				{
					R += FString::Printf(TEXT("| %s | %s |"), *C->Level, *Sc.Situations[C->Situation].Name);
					for (const float Cut : Cuts)
					{
						int32 Before = 0;
						if (C->OwnG) for (const float At : C->OwnG->AttackWinAt) Before += At <= Cut + 0.05f ? 1 : 0;
						R += FString::Printf(TEXT(" %s |"), *Pct(C->Own.RunsA ? 1.f - float(Before) / C->Own.RunsA : 0.f));
					}
					R += TEXT("\n");
				}
				R += TEXT("\n");
			}
			// Sweeps and launch grids: each point keeps all knob values and every team size's result.
			TArray<int32> Families;
			for (const FCell& C : All) if (C.Scenario == S && C.Variant != INDEX_NONE) Families.AddUnique(Variants[C.Variant].Sweep);
			for (const int32 K : Families)
			{
				TArray<int32> Points, Sizes;
				for (const FCell& C : All)
					if (C.Scenario == S && C.Variant != INDEX_NONE && Variants[C.Variant].Sweep == K) { Points.AddUnique(C.Variant); Sizes.AddUnique(C.Situation); }
				Points.Sort([&](int32 A, int32 B) { return PointLess(A, B); });
				Sizes.Sort();
				if (Points.IsEmpty()) continue;
				R += FString::Printf(TEXT("### %s %s: `%s`\n\nThe defence's win rate, its interval and the verdict for each team size.\n\n| Values |"),
					K == INDEX_NONE ? TEXT("Grid") : TEXT("Sweep"), *FamilyName(Points[0]), *KnobsOf(Points[0]));
				for (const int32 X : Sizes) R += FString::Printf(TEXT(" %s |"), *Sc.Situations[X].Name);
				R += TEXT("\n|---|");
				for (int32 I = 0; I < Sizes.Num(); ++I) R += TEXT("---|");
				R += TEXT("\n");
				TMap<int32, TArray<FString>> Passing;
				for (const int32 V : Points)
				{
					R += FString::Printf(TEXT("| %s |"), *ValuesOf(V));
					for (const int32 X : Sizes)
					{
						const FCell* C = All.FindByPredicate([&](const FCell& Y) { return Y.Scenario == S && Y.Variant == V && Y.Situation == X; });
						if (!C) { R += TEXT(" - |"); continue; }
						R += FString::Printf(TEXT(" %s [%s, %s] %s |"), *Pct(C->Own.RateA), *Pct(C->Own.Lo), *Pct(C->Own.Hi), *VerdictText(*C));
						if (C->J.Verdict == ERobotTacticalVerdict::Pass) Passing.FindOrAdd(X).Add(ValuesOf(V));
					}
					R += TEXT("\n");
				}
				R += TEXT("\n");
				for (const int32 X : Sizes)
				{
					const TArray<FString>* P = Passing.Find(X);
					R += P ? FString::Printf(TEXT("- %s: values that pass (text only, nothing was changed): %s.\n"), *Sc.Situations[X].Name, *FString::Join(*P, TEXT(", ")))
						: FString::Printf(TEXT("- %s: no point passes.\n"), *Sc.Situations[X].Name);
				}
				R += TEXT("\n");
			}
			if (!Sc.Notes.IsEmpty()) R += FString::Printf(TEXT("Notes: %s\n\n"), *Sc.Notes);
			return R;
		}

		/** A ladder scenario's part of the report: each duel, all of them together with the verdict, and its sweeps. */
		FString LadderSection(int32 S, const TArray<FCell>& All) const
		{
			const FTacticalStandScenario& Sc = Scn(S);
			const FString Low = FString::Printf(TEXT("%s (ai %s)"), *Sc.Level, *AiOf(Sc.Level)), High = FString::Printf(TEXT("%s (ai %s)"), *Sc.EnemyLevel, *AiOf(Sc.EnemyLevel));
			const FCell* Base = All.FindByPredicate([&](const FCell& C) { return C.Scenario == S && C.Variant == INDEX_NONE; });
			FString R = FString::Printf(TEXT("## %s %s (v%d, level ladder): %s\n\n%s\n\n"), *Sc.Id, *Sc.Name, Sc.Version, Base ? *VerdictText(*Base) : TEXT("only sweeps were run"), *Sc.Question);
			R += FString::Printf(TEXT("The subject flies %s and plays `%s`; its enemy flies %s. Success for the subject, the lower level: %s, within %.0f s. PASS needs the top of the %.0f%% bootstrap interval of that rate over blocks at or under %.0f%%; FAIL when even its bottom is above it.\n\n"),
				*Low, *Sc.A.Policy, *High,
				Sc.Metric == TEXT("alive_core") ? *FString::Printf(TEXT("alive at the end with at least %.0f%% of the enemy core taken, or the enemy out"), Sc.CoreShare * 100.f)
				: Sc.Metric == TEXT("trade") ? *FString::Printf(TEXT("alive at the end having taken at least %.0f%% of the enemy core and more of it than of its own, or the enemy out"), Sc.CoreShare * 100.f)
				: TEXT("the enemy is out and the subject is not"),
				Sc.Window, Def.Verdict.Interval * 100.f, Sc.Ceiling * 100.f);
			if (Base)
			{
				R += FString::Printf(TEXT("| Duel | Episodes | %s won | %s won | Neither by the window | Win rate of %s | %.0f%% interval |\n|---|---|---|---|---|---|---|\n"), *Sc.Level, *Sc.EnemyLevel, *Sc.Level, Def.Verdict.Interval * 100.f);
				auto Line = [&](const FString& Name, const FRobotTacticalCompare& Cmp, int32 Won, int32 Lost, int32 Neither)
				{
					R += FString::Printf(TEXT("| %s | %d | %d | %d | %d | %s | [%s, %s] |\n"), *Name, Cmp.RunsA, Won, Lost, Neither, *Pct(Cmp.RateA), *Pct(Cmp.Lo), *Pct(Cmp.Hi));
				};
				for (const TPair<int32, FRobotTacticalCompare>& Duel : Base->Duels)
				{
					const FStandGroup* Gr = Groups.Find(GroupKey(Base->Scenario, Base->Variant, Base->Level, Base->Observe, Duel.Key));
					Line(DuelName(Sc.Situations[Duel.Key]), Duel.Value, Gr ? Gr->Won : 0, Gr ? Gr->Lost : 0, Gr ? Gr->Neither : 0);
				}
				Line(TEXT("**all**"), Base->Own, Base->Won, Base->Lost, Base->Neither);
				R += FString::Printf(TEXT("\n- %s against %s: %s. %s\n\n"), *Sc.Level, *Sc.EnemyLevel, *VerdictText(*Base), *Base->J.Cause);
			}
			TArray<int32> Families; // a scenario sweep by its index; INDEX_NONE is the vary= grid
			for (const FCell& C : All) if (C.Scenario == S && C.Variant != INDEX_NONE) Families.AddUnique(Variants[C.Variant].Sweep);
			for (const int32 K : Families)
			{
				TArray<const FCell*> Row;
				for (const FCell& C : All) if (C.Scenario == S && C.Variant != INDEX_NONE && Variants[C.Variant].Sweep == K) Row.Add(&C);
				Row.Sort([&](const FCell& A, const FCell& B) { return PointLess(A.Variant, B.Variant); });
				if (Row.IsEmpty()) continue;
				R += FString::Printf(TEXT("### %s %s: `%s`\n\n| Value | Episodes | Win rate of %s | Interval | Verdict |\n|---|---|---|---|---|\n"),
					K == INDEX_NONE ? TEXT("Grid") : TEXT("Sweep"), *FamilyName(Row[0]->Variant), *KnobsOf(Row[0]->Variant), *Sc.Level);
				TArray<FString> Passing;
				for (const FCell* C : Row)
				{
					R += FString::Printf(TEXT("| %s | %d | %s | [%s, %s] | %s |\n"), *ValuesOf(C->Variant), C->Own.RunsA, *Pct(C->Own.RateA), *Pct(C->Own.Lo), *Pct(C->Own.Hi), *VerdictText(*C));
					if (C->J.Verdict == ERobotTacticalVerdict::Pass) Passing.Add(ValuesOf(C->Variant));
				}
				R += Passing.IsEmpty() ? FString(TEXT("\nNo swept value passes.\n\n"))
					: FString::Printf(TEXT("\nValues that pass (text only, nothing was changed): %s.\n\n"), *FString::Join(Passing, TEXT(", ")));
			}
			if (!Sc.Notes.IsEmpty()) R += FString::Printf(TEXT("Notes: %s\n\n"), *Sc.Notes);
			return R;
		}

		/** Where along a sweep the answer changes, and the values where A passes: a proposal in words only. A grid of several
		 *  knobs has no line to flip along: it lists its best points instead. */
		FString SweepReading(const TArray<const FCell*>& Row) const
		{
			const bool bGrid = Variants[Row[0]->Variant].Sets.Num() > 1;
			TArray<FString> Flips;
			for (int32 I = 1; I < Row.Num() && !bGrid; ++I)
			{
				const FCell& A = *Row[I - 1];
				const FCell& B = *Row[I];
				const FString Va = ValuesOf(A.Variant), Vb = ValuesOf(B.Variant);
				if ((A.Own.Diff > 0.f) != (B.Own.Diff > 0.f)) Flips.Add(FString::Printf(TEXT("A's lead changes sign between %s and %s"), *Va, *Vb));
				if ((A.J.Verdict == ERobotTacticalVerdict::Pass) != (B.J.Verdict == ERobotTacticalVerdict::Pass))
					Flips.Add(FString::Printf(TEXT("the verdict goes from %s to %s between %s and %s"), *VerdictText(A), *VerdictText(B), *Va, *Vb));
			}
			TArray<FString> Passing;
			const FCell* Best = Row[0];
			for (const FCell* C : Row)
			{
				if (C->J.Verdict == ERobotTacticalVerdict::Pass) Passing.Add(ValuesOf(C->Variant));
				if (C->Own.Diff > Best->Own.Diff) Best = C;
			}
			FString Text;
			if (bGrid)
			{
				TArray<const FCell*> Top = Row;
				Top.Sort([](const FCell& A, const FCell& B) { return A.Own.Diff > B.Own.Diff; });
				Top.SetNum(FMath::Min(5, Top.Num()));
				Text = FString::Printf(TEXT("Largest leads of A in its own situation: %s."), *FString::JoinBy(Top, TEXT("; "), [&](const FCell* C)
				{
					return FString::Printf(TEXT("%s: %s %s, opposing %s"), *ValuesOf(C->Variant), *Pts(C->Own.Diff), *Range(C->Own), *Pts(C->Opp.Diff));
				}));
			}
			else Text = Flips.IsEmpty() ? FString(TEXT("No flip inside the swept values.")) : FString::Printf(TEXT("Flip: %s."), *FString::Join(Flips, TEXT("; ")));
			if (bControl) return Text;
			if (Passing.IsEmpty()) Text += FString::Printf(TEXT(" No value passes; A's lead is largest at %s (%s points)."), *ValuesOf(Best->Variant), *Pts(Best->Own.Diff));
			else if (bGrid) Text += FString::Printf(TEXT(" Points where A is the better play (text only, nothing was changed): %s."), *FString::Join(Passing, TEXT(", ")));
			else Text += FString::Printf(TEXT(" Proposed range where A is the better play (text only, nothing was changed): %s to %s."), *Passing[0], *Passing.Last());
			return Text;
		}

		void WriteManifest(const FString& Status, double WallTotal) const
		{
			const FRobotDuelData* D = Data();
			TSharedRef<FJsonObject> J = MakeShared<FJsonObject>();
			J->SetStringField(TEXT("runId"), RunId);
			J->SetStringField(TEXT("status"), Status);
			J->SetStringField(TEXT("startedUtc"), StartedUtc.ToIso8601());
			J->SetStringField(TEXT("writtenUtc"), FDateTime::UtcNow().ToIso8601());
			J->SetStringField(TEXT("commit"), Commit);
			J->SetStringField(TEXT("engine"), FEngineVersion::Current().ToString());
#if UE_BUILD_SHIPPING
			J->SetStringField(TEXT("build"), TEXT("Shipping"));
#else
			J->SetStringField(TEXT("build"), TEXT("Development"));
#endif
			J->SetStringField(TEXT("arguments"), Args);
			J->SetNumberField(TEXT("dataVersion"), D ? D->Version : 0);
			J->SetNumberField(TEXT("standVersion"), Def.Version);
			J->SetStringField(TEXT("standFile"), StandPath);
			J->SetStringField(TEXT("standCrc32"), FString::Printf(TEXT("%08x"), FCrc::StrCrc32(*DataText)));
			J->SetStringField(TEXT("suite"), Suite);
			J->SetStringField(TEXT("sweep"), SweepArg);
			J->SetBoolField(TEXT("control"), bControl);
			J->SetStringField(TEXT("layout"), Def.Layout);
			J->SetNumberField(TEXT("speed"), TickRate > 0 ? 1.f : Speed);
			J->SetNumberField(TEXT("tickRate"), TickRate);
			J->SetStringField(TEXT("decideLevel"), Def.DecideLevel);
			J->SetStringField(TEXT("enemyLevel"), Def.EnemyLevel);
			TSharedRef<FJsonObject> Lv = MakeShared<FJsonObject>();
			for (const FString& L : PlannedLevels()) Lv->SetStringField(L, AiOf(L));
			J->SetObjectField(TEXT("levels"), Lv);
			TSharedRef<FJsonObject> Ov = MakeShared<FJsonObject>();
			for (const TPair<FString, float>& O : Def.Overrides) Ov->SetNumberField(O.Key, O.Value);
			J->SetObjectField(TEXT("overrides"), Ov);
			// the launch values: set= and pace= as given and the value each knob got, the vary= axes, the movement pace
			TArray<TSharedPtr<FJsonValue>> Given;
			for (const FRobotTacticalSet& S : Sets)
			{
				TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
				O->SetStringField(TEXT("knob"), S.Knob);
				O->SetStringField(TEXT("value"), S.ValueText());
				if (const TPair<FString, double>* A = LaunchApplied.FindByPredicate([&](const TPair<FString, double>& P) { return P.Key == S.Knob; })) O->SetNumberField(TEXT("set"), A->Value);
				Given.Add(MakeShared<FJsonValueObject>(O));
			}
			J->SetArrayField(TEXT("set"), Given);
			TArray<TSharedPtr<FJsonValue>> Vary;
			for (const TArray<FRobotTacticalSet>& Axis : Axes)
			{
				TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
				O->SetStringField(TEXT("knob"), Axis[0].Knob);
				TArray<TSharedPtr<FJsonValue>> Values;
				for (const FRobotTacticalSet& S : Axis) Values.Add(MakeShared<FJsonValueString>(S.ValueText()));
				O->SetArrayField(TEXT("values"), Values);
				Vary.Add(MakeShared<FJsonValueObject>(O));
			}
			J->SetArrayField(TEXT("vary"), Vary);
			J->SetNumberField(TEXT("gridPoints"), Grid.Num());
			J->SetNumberField(TEXT("movementPace"), RunPace);
			J->SetNumberField(TEXT("firstSeed"), SeedArg);
			J->SetStringField(TEXT("tag"), Tag);
			TArray<TSharedPtr<FJsonValue>> Scs;
			for (const int32 S : Scenarios)
			{
				const FTacticalStandScenario& Sc = Scn(S);
				TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
				O->SetStringField(TEXT("id"), Sc.Id);
				O->SetNumberField(TEXT("version"), Sc.Version);
				O->SetStringField(TEXT("layout"), FRobotTacticalLab::LayoutOf(Def, Sc));
				O->SetStringField(TEXT("a"), Sc.A.Policy);
				if (FRobotTacticalLab::IsAssault(Sc))
				{
					O->SetStringField(TEXT("kind"), TEXT("assault"));
					O->SetNumberField(TEXT("floor"), Sc.Floor);
					O->SetNumberField(TEXT("ceiling"), Sc.Ceiling);
					O->SetNumberField(TEXT("capture"), Sc.Capture);
					O->SetNumberField(TEXT("window"), Sc.Window);
				}
				else if (FRobotTacticalLab::IsLadder(Sc))
				{
					O->SetStringField(TEXT("kind"), TEXT("ladder"));
					O->SetStringField(TEXT("level"), Sc.Level);
					O->SetStringField(TEXT("enemyLevel"), Sc.EnemyLevel);
					O->SetNumberField(TEXT("ceiling"), Sc.Ceiling);
				}
				else O->SetStringField(TEXT("b"), bControl ? Sc.A.Policy : Sc.B.Policy);
				if (const FString* Missing = NotImplemented.Find(S)) O->SetStringField(TEXT("notImplemented"), *Missing);
				if (const double* Wt = ScenarioWall.Find(S)) O->SetNumberField(TEXT("wallSeconds"), *Wt);
				TArray<TSharedPtr<FJsonValue>> Runs;
				TSet<int32> Vs;
				for (const FStandEpisode& E : Plan) if (E.Scenario == S) Vs.Add(E.Variant);
				for (const int32 V : Vs)
				{
					TSharedRef<FJsonObject> Rn = MakeShared<FJsonObject>();
					int32 First = MAX_int32, Last = MIN_int32;
					for (const FStandEpisode& E : Plan) if (E.Scenario == S && E.Variant == V) { First = FMath::Min(First, E.Seed); Last = FMath::Max(Last, E.Seed); }
					if (Variants.IsValidIndex(V))
					{
						const FStandVariant& X = Variants[V];
						Rn->SetStringField(TEXT("sweep"), FamilyName(V));
						Rn->SetNumberField(TEXT("point"), X.Point);
						if (X.Sets.Num() == 1 && !X.Sets[0].bScale) { Rn->SetStringField(TEXT("knob"), X.Sets[0].Knob); Rn->SetNumberField(TEXT("value"), X.Sets[0].Value); }
						TArray<TSharedPtr<FJsonValue>> Assigned;
						for (int32 K = 0; K < X.Sets.Num(); ++K)
						{
							TSharedRef<FJsonObject> One = MakeShared<FJsonObject>();
							One->SetStringField(TEXT("knob"), X.Sets[K].Knob);
							One->SetStringField(TEXT("value"), X.Sets[K].ValueText());
							if (X.Resolved.IsValidIndex(K)) One->SetNumberField(TEXT("set"), X.Resolved[K]);
							Assigned.Add(MakeShared<FJsonValueObject>(One));
						}
						Rn->SetArrayField(TEXT("set"), Assigned);
					}
					Rn->SetNumberField(TEXT("firstSeed"), First);
					Rn->SetNumberField(TEXT("lastSeed"), Last);
					Runs.Add(MakeShared<FJsonValueObject>(Rn));
				}
				O->SetArrayField(TEXT("runs"), Runs);
				Scs.Add(MakeShared<FJsonValueObject>(O));
			}
			J->SetArrayField(TEXT("scenarios"), Scs);
			J->SetNumberField(TEXT("episodesPlanned"), Plan.Num());
			J->SetNumberField(TEXT("episodesCounted"), Episodes);
			J->SetNumberField(TEXT("episodesNotStarted"), NoStarts);
			J->SetNumberField(TEXT("wallSeconds"), WallTotal);
			FString Text;
			const TSharedRef<TJsonWriter<>> W = TJsonWriterFactory<>::Create(&Text);
			FJsonSerializer::Serialize(J, W);
			FFileHelper::SaveStringToFile(Text, *(Dir / TEXT("manifest.json")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		}

		void Complete(bool bAborted)
		{
			if (bDone) return;
			bDone = true;
			UWorld* W = World.Get();
			if (W) W->GetTimerManager().ClearTimer(Timer);
			const double WallNow = FPlatformTime::Seconds();
			if (LastScenario != INDEX_NONE) ScenarioWall.FindOrAdd(LastScenario) += WallNow - ScenarioStart;
			// the game's own data first, then the menu: its preview robots are built from the real numbers again
			RestoreAll();
			if (W) UGameplayStatics::SetGlobalTimeDilation(W, 1.f);
			RestoreStep();
			if (ARobotDuelGameMode* M = G())
			{
				M->EnterMenu();
				M->BlueDifficulty = SavedBlueSkill;
			}
			const double WallTotal = WallNow - Wall0;
			const TArray<FCell> All = Cells();
			WriteSummary(All);
			WriteReport(All, bAborted, WallTotal);
			WriteManifest(bAborted ? TEXT("stopped") : TEXT("complete"), WallTotal);
			FString Line = FString::Printf(TEXT("run=%s dir=%s episodes=%d not_started=%d wall_s=%.0f"), *RunId, *Dir, Episodes, NoStarts, WallTotal);
			for (const FCell& C : All)
				if (C.Variant == INDEX_NONE)
				{
					// an assault is judged per team size: TA01/5v5/veteran/panel=PASS
					const int32 Size = C.bAssault ? Scn(C.Scenario).Situations[C.Situation].Size : 0;
					const FString Teams = C.bAssault ? FString::Printf(TEXT("/%dv%d"), Size, Size) : FString(); // not "Tag": that is the run's tag=
					Line += FString::Printf(TEXT(" %s%s/%s/%s=%s"), *Scn(C.Scenario).Id, *Teams, *C.Level, RobotTacticalSight::ObserveName(C.Observe), *VerdictText(C));
				}
			for (const TPair<int32, FString>& N : NotImplemented) Line += FString::Printf(TEXT(" %s=NOT_IMPLEMENTED"), *Scn(N.Key).Id);
			UE_LOG(LogTemp, Display, TEXT("TACTICAL_LAB_COMPLETE %s"), *Line);
			FRobotDiagnostics::Event(W, TEXT("tactical_lab_complete"), Line);
			if (bQuit && W) { FTimerHandle Exit; W->GetTimerManager().SetTimer(Exit, [] { FPlatformMisc::RequestExit(false); }, .35f, false); }
		}
	};

	TSharedPtr<FTacticalRun> LabRun;

	TArray<FString> ListArg(const FString& Line, const TCHAR* Name)
	{
		FString Value;
		TArray<FString> Out;
		if (FParse::Value(*Line, Name, Value, false)) Value.ParseIntoArray(Out, TEXT("+"), true);
		return Out;
	}

	void Fail(UWorld* W, bool bQuit, const FString& Why)
	{
		UE_LOG(LogTemp, Error, TEXT("TACTICAL_LAB_FAILED %s"), *Why);
		FRobotDiagnostics::Event(W, TEXT("tactical_lab_failed"), Why);
		if (bQuit && W) { FTimerHandle Exit; W->GetTimerManager().SetTimer(Exit, [] { FPlatformMisc::RequestExit(false); }, .35f, false); }
	}

	/** Where results go: out=, else D:/Builds/RobotDuel/Tactics on Windows, Saved/Tactics elsewhere. */
	FString ResultsRoot(const FString& Line)
	{
		FString Root;
		if (FParse::Value(*Line, TEXT("out="), Root, false)) return Root;
#if PLATFORM_WINDOWS
		return TEXT("D:/Builds/RobotDuel/Tactics");
#else
		return FPaths::ProjectSavedDir() / TEXT("Tactics");
#endif
	}

	/** The stand file of a run: stand=<file> (absolute, or under the project folder), else TacticalStand.json. */
	FString StandFileOf(const FString& Line)
	{
		FString Path;
		if (!FParse::Value(*Line, TEXT("stand="), Path, false) || Path.IsEmpty()) return FRobotTacticalLab::DataPath();
		return FPaths::IsRelative(Path) ? FPaths::ConvertRelativePathToFull(FPaths::ProjectDir() / Path) : Path;
	}

	/** rd.TacticalLab knobs: every knob a launch value can turn, with what it holds now, to knobs-<time>.csv in the results
	 *  folder: the game data by JSON path, the game's console variables (cvar.rd.*), and the policy parameters of the
	 *  stand's scenarios (a., b., enemy.; empty value: the policy's own default). */
	void WriteKnobs(UWorld* W, const FString& Line, bool bQuit)
	{
		URobotDuelDataSubsystem* S = URobotDuelDataSubsystem::Get(W);
		if (!S || !S->IsLoaded()) { Fail(W, bQuit, TEXT("the game data is not loaded")); return; }
		FString Out = TEXT("knob,value,kind,where") LINE_TERMINATOR;
		TArray<TPair<FString, double>> Knobs;
		FRobotTacticalLab::ListKnobs(S->GetData(), Knobs);
		for (const TPair<FString, double>& K : Knobs) Out += FString::Printf(TEXT("%s,%s,data,") LINE_TERMINATOR, *Csv(K.Key), *FString::SanitizeFloat(K.Value));
		int32 CVars = 0;
		IConsoleManager::Get().ForEachConsoleObjectThatStartsWith(FConsoleObjectVisitor::CreateLambda([&Out, &CVars](const TCHAR* Name, IConsoleObject* Obj)
		{
			if (IConsoleVariable* V = Obj ? Obj->AsVariable() : nullptr)
			{
				Out += FString::Printf(TEXT("cvar.%s,%s,cvar,") LINE_TERMINATOR, *Csv(Name), *Csv(V->GetString()));
				++CVars;
			}
		}), TEXT("rd."));
		int32 Params = 0;
		FTacticalStandDef Def;
		FString Error;
		const FString StandPath = StandFileOf(Line);
		if (FRobotTacticalLab::Load(StandPath, Def, Error))
		{
			for (const FTacticalStandScenario& Sc : Def.Scenarios)
			{
				auto Policy = [&](const FTacticalStandPolicy& P, const TCHAR* Who, const FString& Where)
				{
					for (const FString& Param : RobotTacticalPolicies::ParamNames(P.Policy))
					{
						const float* Given = P.Params.Find(Param);
						Out += FString::Printf(TEXT("%s.%s,%s,policy,%s") LINE_TERMINATOR, Who, *Param, Given ? *FString::SanitizeFloat(*Given) : TEXT(""), *Csv(FString::Printf(TEXT("%s %s (%s)"), *Sc.Id, *Where, *P.Policy)));
						++Params;
					}
				};
				Policy(Sc.A, TEXT("a"), TEXT("a"));
				if (!FRobotTacticalLab::IsLadder(Sc)) Policy(Sc.B, TEXT("b"), TEXT("b"));
				for (const FTacticalStandSituation& X : Sc.Situations) Policy(X.EnemyPolicy, TEXT("enemy"), X.Role + TEXT(" enemy"));
			}
		}
		else UE_LOG(LogTemp, Warning, TEXT("TACTICAL_LAB knobs: %s, so no policy parameters are listed"), *Error);
		const FString Root = ResultsRoot(Line);
		IFileManager::Get().MakeDirectory(*Root, true);
		const FString File = FPaths::ConvertRelativePathToFull(Root / (TEXT("knobs-") + FDateTime::UtcNow().ToString(TEXT("%Y%m%d-%H%M%S")) + TEXT(".csv")));
		if (!FFileHelper::SaveStringToFile(Out, *File, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM)) { Fail(W, bQuit, FString::Printf(TEXT("cannot write %s"), *File)); return; }
		const FString Done = FString::Printf(TEXT("file=%s data=%d cvars=%d policy=%d"), *File, Knobs.Num(), CVars, Params);
		UE_LOG(LogTemp, Display, TEXT("TACTICAL_LAB_KNOBS %s"), *Done);
		FRobotDiagnostics::Event(W, TEXT("tactical_lab_knobs"), Done);
		if (bQuit && W) { FTimerHandle Exit; W->GetTimerManager().SetTimer(Exit, [] { FPlatformMisc::RequestExit(false); }, .35f, false); }
	}

	void StartTacticalLab(UWorld* W, const FString& Line, bool bQuit)
	{
		ARobotDuelGameMode* M = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
		if (!M) return;
		TArray<FString> Tokens;
		Line.ParseIntoArrayWS(Tokens);
		if (Tokens.Contains(TEXT("stop")))
		{
			if (LabRun.IsValid() && !LabRun->bDone) LabRun->bStop = true;
			else UE_LOG(LogTemp, Display, TEXT("TACTICAL_LAB nothing is running"));
			return;
		}
		if (Tokens.Contains(TEXT("knobs"))) { WriteKnobs(W, Line, bQuit); return; }
		if (LabRun.IsValid() && !LabRun->bDone && LabRun->World.IsValid()) { UE_LOG(LogTemp, Warning, TEXT("TACTICAL_LAB a run is in progress (rd.TacticalLab stop ends it)")); return; }
		if (M->IsOnlineHost() || M->bClientPresentation) { Fail(W, bQuit, TEXT("offline only")); return; }

		TSharedRef<FTacticalRun> Run = MakeShared<FTacticalRun>();
		Run->World = W;
		Run->Args = Line;
		Run->bQuit = bQuit;
		Run->bControl = Tokens.Contains(TEXT("control"));
		FString Error;
		Run->StandPath = StandFileOf(Line);
		if (!FFileHelper::LoadFileToString(Run->DataText, *Run->StandPath) || !FRobotTacticalLab::Parse(Run->DataText, Run->Def, Error))
		{
			Fail(W, bQuit, FString::Printf(TEXT("%s: %s"), *Run->StandPath, Error.IsEmpty() ? TEXT("cannot read") : *Error));
			return;
		}
		const FTacticalStandDef& Def = Run->Def;
		const FRobotDuelData& D = URobotDuelDataSubsystem::D(W);
		const TArray<FString> Problems = FRobotTacticalLab::Validate(Def, D);
		if (!Problems.IsEmpty()) { Fail(W, bQuit, TEXT("the stand's data does not check: ") + FString::Join(Problems, TEXT("; "))); return; }

		FParse::Value(*Line, TEXT("suite="), Run->Suite);
		if (!Def.Suites.Contains(Run->Suite)) { Fail(W, bQuit, FString::Printf(TEXT("no suite %s"), *Run->Suite)); return; }
		FParse::Value(*Line, TEXT("sweep="), Run->SweepArg);
		FParse::Value(*Line, TEXT("observe="), Run->ObserveArg);
		FParse::Value(*Line, TEXT("blocks="), Run->BlocksArg);
		FParse::Value(*Line, TEXT("seed="), Run->SeedArg);
		if (FParse::Value(*Line, TEXT("tag="), Run->Tag, false))
			for (int32 I = 0; I < Run->Tag.Len(); ++I) // a folder name
				if (!FChar::IsAlnum(Run->Tag[I]) && Run->Tag[I] != TEXT('-') && Run->Tag[I] != TEXT('_')) Run->Tag[I] = TEXT('_');
		Run->Speed = Def.Speed;
		FParse::Value(*Line, TEXT("speed="), Run->Speed);
		Run->Speed = FMath::Clamp(Run->Speed, 1.f, 16.f);
		Run->TickRate = Def.TickRate;
		FParse::Value(*Line, TEXT("tick="), Run->TickRate);
		if (Run->TickRate != 0) Run->TickRate = FMath::Clamp(Run->TickRate, 20, 240);

		TArray<FString> Ids = ListArg(Line, TEXT("scenario="));
		if (Ids.IsEmpty() || Ids.Contains(TEXT("all"))) { Ids.Reset(); for (const FTacticalStandScenario& S : Def.Scenarios) Ids.Add(S.Id); }
		for (const FString& Id : Ids)
		{
			const FTacticalStandScenario* S = FRobotTacticalLab::FindScenario(Def, Id);
			if (!S) { Fail(W, bQuit, FString::Printf(TEXT("no scenario %s"), *Id)); return; }
			Run->Scenarios.AddUnique(int32(S - Def.Scenarios.GetData()));
		}
		Run->Levels = ListArg(Line, TEXT("level="));
		if (Run->Levels.IsEmpty()) Run->Levels.Add(Def.DecideLevel);
		if (Run->Levels.Contains(TEXT("all"))) { Run->Levels = { TEXT("rookie"), TEXT("veteran"), TEXT("ace") }; }
		for (const FString& L : Run->Levels) if (!Def.Levels.Contains(L)) { Fail(W, bQuit, FString::Printf(TEXT("no level %s (rookie, veteran, ace)"), *L)); return; }

		// launch values (docs/TACTICS.md, "Launch values"): pace=, set= and vary= turn any knob for this run only
		FString Spec;
		if (FParse::Value(*Line, TEXT("pace="), Spec, false))
		{
			FRobotTacticalSet Pace;
			Pace.Knob = TEXT("cvar.rd.MovementPercent");
			if (!Spec.IsNumeric() || FCString::Atod(*Spec) < FRobotMovementPace::MinPercent || FCString::Atod(*Spec) > FRobotMovementPace::MaxPercent)
			{
				Fail(W, bQuit, FString::Printf(TEXT("pace=%s: give the movement pace in percent, %.0f to %.0f"), *Spec, FRobotMovementPace::MinPercent, FRobotMovementPace::MaxPercent));
				return;
			}
			Pace.Value = FCString::Atod(*Spec);
			Run->Sets.Add(Pace);
		}
		if (FParse::Value(*Line, TEXT("set="), Spec, false))
		{
			TArray<FRobotTacticalSet> Given;
			if (!FRobotTacticalLab::ParseSets(Spec, Given, Error)) { Fail(W, bQuit, TEXT("set=: ") + Error); return; }
			for (const FRobotTacticalSet& S : Given)
				if (Run->Sets.ContainsByPredicate([&](const FRobotTacticalSet& O) { return O.Knob.Equals(S.Knob, ESearchCase::IgnoreCase); })) { Fail(W, bQuit, FString::Printf(TEXT("%s is given by pace= and set=; give it once"), *S.Knob)); return; }
			Run->Sets.Append(Given);
		}
		if (FParse::Value(*Line, TEXT("vary="), Spec, false))
		{
			if (!Run->SweepArg.IsEmpty()) { Fail(W, bQuit, TEXT("vary= and sweep= cannot be combined: vary= is a sweep given at launch")); return; }
			if (!FRobotTacticalLab::ParseGrid(Spec, Run->Axes, Error)) { Fail(W, bQuit, TEXT("vary=: ") + Error); return; }
			for (const TArray<FRobotTacticalSet>& Axis : Run->Axes)
				if (Run->Sets.ContainsByPredicate([&](const FRobotTacticalSet& O) { return O.Knob.Equals(Axis[0].Knob, ESearchCase::IgnoreCase); })) { Fail(W, bQuit, FString::Printf(TEXT("%s is both set and varied"), *Axis[0].Knob)); return; }
			Run->Grid = FRobotTacticalLab::GridPoints(Run->Axes);
		}
		{
			TArray<FRobotTacticalSet> All = Run->Sets;
			for (const TArray<FRobotTacticalSet>& Axis : Run->Axes) All.Append(Axis);
			const TArray<FString> Bad = FRobotTacticalLab::CheckSets(Def, Run->Scenarios, All, D);
			if (!Bad.IsEmpty()) { Fail(W, bQuit, TEXT("launch values do not check: ") + FString::Join(Bad, TEXT("; "))); return; }
		}

		// where the results go
		const FString Root = ResultsRoot(Line);
		FString Label = Run->bControl ? FString(TEXT("control")) : !Run->Grid.IsEmpty() ? FString(TEXT("grid")) : !Run->SweepArg.IsEmpty() ? TEXT("sweep-") + Run->SweepArg : Run->Suite;
		if (!Run->Tag.IsEmpty()) Label += TEXT("-") + Run->Tag;
		Run->RunId = FDateTime::UtcNow().ToString(TEXT("%Y%m%d-%H%M%S")) + TEXT("-") + Label;
		Run->Dir = FPaths::ConvertRelativePathToFull(Root / Run->RunId);
		if (!IFileManager::Get().MakeDirectory(*Run->Dir, true))
		{
			const FString Fallback = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Tactics") / Run->RunId);
			UE_LOG(LogTemp, Warning, TEXT("TACTICAL_LAB cannot write %s; using %s"), *Run->Dir, *Fallback);
			Run->Dir = Fallback;
			if (!IFileManager::Get().MakeDirectory(*Run->Dir, true)) { Fail(W, bQuit, TEXT("cannot make a results folder")); return; }
		}
		if (!FParse::Value(*Line, TEXT("commit="), Run->Commit)) Run->Commit = GitCommit();

		Run->BuildPlan();
		if (Run->Plan.IsEmpty() && Run->NotImplemented.IsEmpty()) { Fail(W, bQuit, TEXT("nothing to run")); return; }

		// the run's values, put back by Complete: the stand file's overrides, then the launch's own (pace=, set=); policy
		// knobs go into the policies' parameters instead (ParamsFor)
		TArray<FRobotTacticalSet> ForRun;
		for (const TPair<FString, float>& O : Def.Overrides)
		{
			FRobotTacticalSet S;
			S.Knob = O.Key;
			S.Value = O.Value;
			ForRun.Add(S);
		}
		ForRun.Append(Run->Sets);
		if (!Run->ApplySets(ForRun, Run->Overridden, &Run->LaunchApplied)) { Run->RestoreAll(); Fail(W, bQuit, TEXT("a run value could not be set (see the log)")); return; }
		if (const FRobotDuelData* Now = Run->Data()) Run->RunPace = Now->MovementPacePercent;
		Run->SavedBlueSkill = M->BlueDifficulty;
		Run->FixStep();
		Run->StartedUtc = FDateTime::UtcNow();
		Run->Wall0 = FPlatformTime::Seconds();
		FFileHelper::SaveStringToFile(TEXT("run_id,scenario,scenario_version,sweep,knob,value,level,ai_level,enemy_ai_level,observe,situation,block,seed,arm,policy,subject_side,subject_kit,enemy_kit,counted,success,subject_alive,enemy_out,core_lost,duration_s,end,dealt,taken,shots,hits,subject_notes,enemy_notes,wall_s,own_core_lost") LINE_TERMINATOR,
			*(Run->Dir / TEXT("episodes.csv")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
		Run->WriteManifest(TEXT("running"), 0.);
		UE_LOG(LogTemp, Display, TEXT("TACTICAL_LAB start run=%s episodes=%d scenarios=%d levels=%s points=%d pace=%.0f dir=%s commit=%s"), *Run->RunId, Run->Plan.Num(), Run->Scenarios.Num(), *FString::Join(Run->PlannedLevels(), TEXT("+")), Run->Grid.Num(), Run->RunPace, *Run->Dir, *Run->Commit);
		FRobotDiagnostics::Event(W, TEXT("tactical_lab_start"), FString::Printf(TEXT("run=%s episodes=%d dir=%s"), *Run->RunId, Run->Plan.Num(), *Run->Dir));
		LabRun = Run;
		W->GetTimerManager().SetTimer(Run->Timer, [Run] { Run->Step(); }, .1f, true);
	}
}

// Called every frame by the packaged-build checks (RobotDiagnostics.cpp). True: -RDTacticalLab= was given, and this run belongs to it.
bool RobotTacticalLabPackageRun(UWorld* World)
{
	static int32 Asked = -1; static FString Spec; static bool bStarted = false; static double At = 0.;
	if (Asked < 0) Asked = FParse::Value(FCommandLine::Get(), TEXT("RDTacticalLab="), Spec, false) ? 1 : 0;
	if (Asked != 1) return false;
	if (!bStarted && World)
	{
		const double Now = FPlatformTime::Seconds();
		if (At == 0.) At = Now;
		if (Now - At > 1. && World->GetAuthGameMode<ARobotDuelGameMode>())
		{
			bStarted = true;
			FString Profile;
			// a stand run must never touch the player's own profile, whatever the build
			if (!FParse::Value(FCommandLine::Get(), TEXT("RDProfileDir="), Profile) || Profile.IsEmpty()) Fail(World, true, TEXT("-RDTacticalLab= needs -RDProfileDir=<dir> so that no player profile is touched"));
			else
			{
				Spec.ReplaceInline(TEXT(","), TEXT(" "));
				StartTacticalLab(World, Spec, true);
			}
		}
	}
	return true;
}

#if !UE_BUILD_SHIPPING
namespace
{
	FAutoConsoleCommandWithWorldAndArgs TacticalLabCommand(TEXT("rd.TacticalLab"),
		TEXT("The tactical stand (docs/TACTICS.md): [scenario=TC01+TC03|all] [suite=smoke|decide] [level=rookie|veteran|ace|all] [sweep=<name>|all] [observe=panel|cues] [blocks=N] [seed=N] [control] [out=<dir>] [commit=<sha>] [speed=4] [quit] [set=knob:value+...] [vary=knob:v1/v2/lo..hi@n+...] [pace=50..100] [stand=<file>] [tag=<name>]; knobs lists every knob; stop ends a run."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W) { StartTacticalLab(W, FString::Join(Args, TEXT(" ")), Args.Contains(TEXT("quit"))); }));
}
#endif
