#include "RobotMatchStats.h"
#include "RobotCombat.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotArena.h"
#include "RobotNet.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"

namespace
{
	struct FPilotStats
	{
		/** Recent hits on this pilot, oldest first. */
		TArray<FRobotAssistHit> Hits;
		/** Last time it dealt or took damage, and last time it hit an enemy standing on a control point (game seconds). */
		double Active = -1.e9, PointFire = -1.e9;
		/** Where it stood last frame (cm), for distance and pursuit; unset while it is out. */
		FVector2D Last = FVector2D::ZeroVector;
		bool bHasLast = false;
	};

	/** The sector control war of this match, or null. */
	const ARobotWar* Sector(const UWorld* World)
	{
		const ARobotDuelGameMode* G = ARobotDuelGameMode::View(World);
		const ARobotWar* War = G ? G->War.Get() : nullptr;
		return War && War->IsSectorControl() && War->PointZones.Num() ? War : nullptr;
	}

	struct FWorldStats
	{
		TMap<FString, FPilotStats> Pilots;
	};

	TMap<TWeakObjectPtr<UWorld>, FWorldStats>& AllStats()
	{
		static TMap<TWeakObjectPtr<UWorld>, FWorldStats> Stats;
		return Stats;
	}

	FWorldStats& Stats(UWorld* World)
	{
		auto& All = AllStats();
		if (All.Num() > 4) for (auto It = All.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();
		return All.FindOrAdd(World);
	}

	const FMatchScoreRules& Rules(const UObject* Context)
	{
		return URobotDuelDataSubsystem::D(Context).Rules.MatchScore;
	}

	bool Authority(const UWorld* World)
	{
		return World && !FRobotNet::IsClient(World);
	}
}

FString FRobotMatchStats::Identity(const ARobotPawn& R)
{
	const AController* C = R.GetController();
	if (C && C->IsPlayerController()) return C->GetPathName();
	return FString::Printf(TEXT("robot:%d:%s"), R.Team, *R.RobotName);
}

float FRobotMatchStats::Durability(const ARobotPawn& R)
{
	float Sum = R.PilotMax;
	for (const auto& Part : R.Parts) Sum += Part.Value.MaxHp;
	for (const auto& Tile : R.Tiles) Sum += Tile.MaxHp;
	return FMath::Max(1.f, Sum);
}

TArray<FString> FRobotMatchStats::Assisters(const TArray<FRobotAssistHit>& Hits, const FString& Killer, float Durability, double Now, float Share, float Window)
{
	TMap<FString, float> Dealt;
	for (const FRobotAssistHit& H : Hits)
		if (H.At >= Now - Window && H.At <= Now + 0.001 && H.Attacker != Killer && !H.Attacker.IsEmpty() && H.Damage > 0.f) Dealt.FindOrAdd(H.Attacker) += H.Damage;
	TArray<FString> Out;
	const float Need = FMath::Max(0.f, Share) * FMath::Max(1.f, Durability);
	for (const TPair<FString, float>& D : Dealt) if (D.Value >= Need) Out.Add(D.Key);
	Out.Sort();
	return Out;
}

void FRobotMatchStats::NoteDamage(ARobotPawn* Victim, ARobotPawn* Src, float Dealt)
{
	if (!IsValid(Victim) || !(Dealt > 0.f) || !FMath::IsFinite(Dealt)) return;
	UWorld* World = Victim->GetWorld();
	if (!Authority(World)) return;
	FWorldStats& W = Stats(World);
	const double Now = World->GetTimeSeconds();
	FPilotStats& V = W.Pilots.FindOrAdd(Identity(*Victim));
	V.Active = Now;
	if (!IsValid(Src) || Src == Victim || Src->Team == Victim->Team) return;
	// the hit list keeps one assist window; a long fight on one robot stays a short list
	const float Window = FMath::Max(1.f, Rules(World).AssistWindow);
	int32 Old = 0;
	while (Old < V.Hits.Num() && V.Hits[Old].At < Now - Window) ++Old;
	if (Old) V.Hits.RemoveAt(0, Old, EAllowShrinking::No);
	const FString Id = Identity(*Src);
	if (V.Hits.Num() && V.Hits.Last().Attacker == Id && Now - V.Hits.Last().At < 0.5) { V.Hits.Last().Damage += Dealt; V.Hits.Last().At = Now; }
	else if (V.Hits.Num() < 512) V.Hits.Add({ Id, Dealt, Now });
	const ARobotWar* War = Sector(World);
	const bool bOnPoint = War && War->PointAt(Victim) != INDEX_NONE;
	FPilotStats& S = W.Pilots.FindOrAdd(Id); // after the victim's entry is done with: adding may move the map's storage
	S.Active = Now;
	if (bOnPoint) S.PointFire = Now;
}

void FRobotMatchStats::NoteKill(ARobotPawn* Killer, ARobotPawn* Victim)
{
	if (!IsValid(Victim)) return;
	UWorld* World = Victim->GetWorld();
	if (!Authority(World)) return;
	FWorldStats& W = Stats(World);
	FPilotStats* V = W.Pilots.Find(Identity(*Victim));
	if (!V) return;
	const FMatchScoreRules& R = Rules(World);
	const FString KillerId = IsValid(Killer) && Killer != Victim && Killer->Team != Victim->Team ? Identity(*Killer) : FString();
	const TArray<FString> Ids = Assisters(V->Hits, KillerId, Durability(*Victim), World->GetTimeSeconds(), R.AssistShare, R.AssistWindow);
	V->Hits.Reset();
	if (Ids.IsEmpty()) return;
	// credit the robot each pilot flies now (a refit or respawn keeps the pilot, not the pawn)
	if (const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(World))
		for (ARobotPawn* A : C->AllRobots())
			if (IsValid(A) && !A->IsActorBeingDestroyed() && A->Team != Victim->Team && Ids.Contains(Identity(*A))) ++A->Tally.Assists;
}

void FRobotMatchStats::NotePoint(ARobotPawn& Robot, float Dt, bool bContested)
{
	if (!(Dt > 0.f) || !Authority(Robot.GetWorld())) return;
	Robot.Tally.PointTime += Dt;
	if (bContested) Robot.Tally.ContestTime += Dt;
}

void FRobotMatchStats::Tick(UWorld* World, float Dt)
{
	if (!Authority(World) || !(Dt > 0.f)) return;
	const ARobotDuelGameMode* G = ARobotDuelGameMode::View(World);
	if (!G || G->State != ERobotMatchState::Fight) return;
	const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(World);
	if (!C) return;
	FWorldStats& W = Stats(World);
	const double Now = World->GetTimeSeconds();
	const FMatchScoreRules& Rule = Rules(World);
	const float Window = FMath::Max(0.5f, Rule.CombatWindow);
	const float Chase = FMath::Max(1.f, Rule.PursuitRange) * RD_M;
	const ARobotWar* War = Sector(World);
	const TArray<ARobotPawn*> All = C->AllRobots();
	for (ARobotPawn* R : All)
	{
		if (!IsValid(R) || R->Team < 0) continue;
		FPilotStats& P = W.Pilots.FindOrAdd(Identity(*R));
		if (R->IsOut()) { P.bHasLast = false; continue; } // a respawn somewhere else is not a walk
		const FVector2D Here(R->GetActorLocation());
		const FVector2D Move = P.bHasLast ? Here - P.Last : FVector2D::ZeroVector;
		P.Last = Here; P.bHasLast = true;
		R->Tally.AliveTime += Dt;
		const bool bCombat = Now - P.Active <= Window;
		if (bCombat) R->Tally.CombatTime += Dt;
		const float Step = Move.Size() / RD_M;
		if (Step > 25.f) continue; // a teleport or a refit, not a walk
		R->Tally.Distance += Step;
		// pursuit: moving at a walk or faster toward the nearest enemy within range
		if (Step / Dt > 1.5f)
		{
			const ARobotPawn* Near = nullptr;
			float Best = Chase;
			for (const ARobotPawn* E : All)
				if (IsValid(E) && E->Team >= 0 && E->Team != R->Team && !E->IsOut())
					if (const float D = FVector2D::Distance(Here, FVector2D(E->GetActorLocation())); D < Best) { Best = D; Near = E; }
			if (Near && FVector2D::DotProduct(Move.GetSafeNormal(), (FVector2D(Near->GetActorLocation()) - Here).GetSafeNormal()) > 0.6f) R->Tally.PursuitTime += Dt;
		}
		if (!War) continue;
		// sector control: near a point, and pressing one (firing on enemies on a point, or fighting near one the team holds)
		bool bNear = false, bGuard = false;
		const TArray<FWarZone>& Zones = War->ZoneList();
		for (int32 I = 0; I < War->PointZones.Num(); ++I)
		{
			if (!Zones.IsValidIndex(War->PointZones[I])) continue;
			const FWarZone& Z = Zones[War->PointZones[I]];
			if (FVector2D::Distance(Here, ARobotArena::ToUE(Z.CX, Z.CZ)) > Z.R * FMath::Max(1.f, Rule.NearPointScale) * RD_M) continue;
			bNear = true;
			bGuard |= War->PointOwner.IsValidIndex(I) && War->PointOwner[I] == R->Team;
		}
		if (bNear) R->Tally.NearPointTime += Dt;
		if (Now - P.PointFire <= 2. || (bGuard && bCombat)) R->Tally.PressureTime += Dt;
	}
}

void FRobotMatchStats::Reset(UWorld* World)
{
	if (World) AllStats().Remove(World);
}

bool FRobotMatchStats::Counted(const ARobotPawn* Robot)
{
	return IsValid(Robot) && !Robot->IsActorBeingDestroyed();
}

FRobotScoreLine FRobotMatchStats::LineOf(const ARobotPawn& R)
{
	const FRobotTally& T = R.Tally;
	FRobotScoreLine L;
	L.Team = R.Team; L.Damage = T.Dmg; L.Kills = T.Kills; L.Assists = T.Assists; L.Deaths = T.Deaths; L.Parts = T.Parts;
	L.Captures = T.Captures; L.Shots = T.Shots; L.Hits = T.Hits;
	L.PointTime = T.PointTime; L.ContestTime = T.ContestTime; L.AliveTime = T.AliveTime; L.CombatTime = T.CombatTime;
	L.BestStreak = T.BestStreak; L.BestChain = T.BestChain; L.LastStanding = T.LastStanding; L.HeldLine = T.HeldLine; L.bFirstKill = T.bFirstKill;
	L.Distance = T.Distance; L.PursuitTime = T.PursuitTime; L.NearPointTime = T.NearPointTime; L.PressureTime = T.PressureTime; L.Loot = T.Loot;
	return L;
}

FRobotScoreMode FRobotMatchStats::ModeOf(const ARobotDuelGameMode& G)
{
	FRobotScoreMode Mode;
	Mode.bRespawns = G.War != nullptr;
	Mode.bPoints = G.War && G.War->IsSectorControl();
	Mode.bLoot = G.War && !G.War->IsSectorControl();
	return Mode;
}

TArray<FRobotScoreLine> FRobotMatchStats::Lines(const ARobotDuelGameMode& G, TArray<const ARobotPawn*>* OutRobots)
{
	TArray<FRobotScoreLine> Out;
	if (OutRobots) OutRobots->Reset();
	for (const TObjectPtr<ARobotPawn>& R : G.Robots)
	{
		if (!Counted(R.Get())) continue;
		Out.Add(LineOf(*R));
		if (OutRobots) OutRobots->Add(R.Get());
	}
	return Out;
}
