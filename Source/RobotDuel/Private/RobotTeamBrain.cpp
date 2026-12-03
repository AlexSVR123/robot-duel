#include "RobotTeamBrain.h"

#include "RobotAIController.h"
#include "RobotArena.h"
#include "RobotCombat.h"
#include "RobotNav.h"
#include "RobotPawn.h"
#include "RobotPerception.h"
#include "RobotWar.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

namespace
{
	// 0 switches the team brain off: every pilot is on its own again, as before. 2 and 3 give it to one side only,
	// which is how its worth is measured (rd.BotMatch).
	TAutoConsoleVariable<int32> CVarTeamBrain(TEXT("rd.AI.TeamBrain"), 1, TEXT("Team brain for AI pilots: shared sightings, focus fire, plans and roles. 0 = off, 1 = both sides, 2 = blue only, 3 = red only."));
	TAutoConsoleVariable<int32> CVarPlanBlue(TEXT("rd.AI.TeamPlan.Blue"), -1, TEXT("Make the blue side keep one plan while it has contact: 1 focus, 2 pincer, 3 hold, 4 skirmish. -1 = it chooses."));
	TAutoConsoleVariable<int32> CVarPlanRed(TEXT("rd.AI.TeamPlan.Red"), -1, TEXT("Make the red side keep one plan while it has contact: 1 focus, 2 pincer, 3 hold, 4 skirmish. -1 = it chooses."));
	// Which parts of the brain are in use (for finding out what each is worth): 1 focus target, 2 fall back when hurt,
	// 4 guard a hurt ally, 8 range by plan, 16 pincer, 32 hold the line, 64 skirmish, 128 regroup, 256 spread round the target.
	TAutoConsoleVariable<int32> CVarParts(TEXT("rd.AI.TeamParts"), 511, TEXT("Bit mask of team-brain parts in use: 1 focus, 2 fallback, 4 guard, 8 range, 16 pincer, 32 hold, 64 skirmish, 128 regroup, 256 spread."));
	enum { PartFocus = 1, PartFallback = 2, PartGuard = 4, PartRange = 8, PartPincer = 16, PartHold = 32, PartSkirmish = 64, PartRegroup = 128, PartSpread = 256 };
	bool BrainOn(int32 Team) { const int32 V = CVarTeamBrain.GetValueOnGameThread(); return V == 1 || (V == 2 && Team == 0) || (V == 3 && Team == 1); }
	FRobotTeamBrain GBrains[2];
	TWeakObjectPtr<UWorld> GBrainWorld;

	FVector2D V2(const FVector& V) { return FVector2D(V.X, V.Y); }
	float DistM(const FVector2D& A, const FVector2D& B) { return FVector2D::Distance(A, B) / RD_M; }
	float Core01(const ARobotPawn* X) { return X->Torso().Hp / FMath::Max(1.f, X->Torso().MaxHp); }
	float Power(const ARobotPawn* X) { return (20.f + X->Stats.Dps) * FMath::Sqrt(FMath::Max(1.f, X->Torso().MaxHp)) / 10.f * X->Health01(); }
	int32 PlanIdx(ERobotTeamPlan P) { return int32(P); }
}

const TCHAR* FRobotTeamBrain::PlanName(ERobotTeamPlan P)
{
	switch (P)
	{
	case ERobotTeamPlan::Advance: return TEXT("advance");
	case ERobotTeamPlan::Focus: return TEXT("focus");
	case ERobotTeamPlan::Pincer: return TEXT("pincer");
	case ERobotTeamPlan::HoldLine: return TEXT("hold");
	case ERobotTeamPlan::Skirmish: return TEXT("skirmish");
	case ERobotTeamPlan::Regroup: return TEXT("regroup");
	default: return TEXT("none");
	}
}

const TCHAR* FRobotTeamBrain::RoleName(ERobotTeamRole R)
{
	switch (R)
	{
	case ERobotTeamRole::Line: return TEXT("line");
	case ERobotTeamRole::Flank: return TEXT("flank");
	case ERobotTeamRole::Guard: return TEXT("guard");
	case ERobotTeamRole::Fallback: return TEXT("fallback");
	case ERobotTeamRole::Regroup: return TEXT("regroup");
	default: return TEXT("search");
	}
}

void FRobotTeamBrain::Reset()
{
	GBrains[0] = FRobotTeamBrain();
	GBrains[1] = FRobotTeamBrain();
	GBrains[1].Team = 1;
}

FRobotTeamBrain* FRobotTeamBrain::Peek(const UObject* WorldContext, int32 InTeam)
{
	if (InTeam < 0 || InTeam > 1 || !WorldContext || !BrainOn(InTeam)) return nullptr;
	UWorld* W = WorldContext->GetWorld();
	if (!W || GBrainWorld.Get() != W) return nullptr;
	return &GBrains[InTeam];
}

FRobotTeamBrain* FRobotTeamBrain::For(const ARobotPawn* M)
{
	if (!M || M->Team < 0 || M->Team > 1 || !BrainOn(M->Team)) return nullptr;
	UWorld* W = M->GetWorld();
	if (!W) return nullptr;
	if (GBrainWorld.Get() != W) { Reset(); GBrainWorld = W; }
	FRobotTeamBrain& B = GBrains[M->Team];
	const double Now = W->GetTimeSeconds();
	// Nobody thought for a long while (or the clock went back): this is another match.
	if (B.MatchStart >= 0. && (Now < B.LastThink || Now - B.LastThink > 20.)) B = FRobotTeamBrain();
	B.Team = M->Team;
	B.World = W;
	if (Now - B.LastThink >= 0.45) B.Think(W);
	return &B;
}

const FRobotTeamSighting* FRobotTeamBrain::Find(const ARobotPawn* Enemy) const
{
	for (const FRobotTeamSighting& S : Sightings) if (S.Robot.Get() == Enemy) return &S;
	return nullptr;
}

const FRobotTeamOrder* FRobotTeamBrain::Order(const ARobotPawn* Member) const
{
	for (const FRobotTeamOrder& O : Orders) if (O.Member.Get() == Member) return &O;
	return nullptr;
}

bool FRobotTeamBrain::Known(const ARobotPawn* Enemy, FVector& OutPoint, float MaxAge) const
{
	const FRobotTeamSighting* S = Find(Enemy);
	const UWorld* W = World.Get();
	if (!S || !W || W->GetTimeSeconds() - S->At > MaxAge) return false;
	OutPoint = S->Point;
	return true;
}

void FRobotTeamBrain::SetPlan(ERobotTeamPlan NewPlan, double Now, float Ratio)
{
	if (NewPlan == Plan) return;
	// A regroup is a pause, not a way to fight: do not fall straight back into one.
	if (Plan == ERobotTeamPlan::Regroup) Penalty[PlanIdx(ERobotTeamPlan::Regroup)] += 0.8f;
	Plan = NewPlan;
	PlanSince = Now;
	PlanRatio = Ratio;
	DamageAt = Now;
	++PlanChanges;
}

FVector2D FRobotTeamBrain::SearchPoint(UWorld* W, double Now)
{
	// Nothing seen for a while: sweep the places the enemy can be. Everybody knows where the other side
	// started; nobody is told where it is now.
	const ARobotArena* A = ARobotArena::Find(W);
	const float R = A ? A->RadiusCm : 3400.f;
	const float Sd = A ? A->MapDef.SpawnDistance * RD_M : R * 0.7f;
	const float Sign = Team == 0 ? 1.f : -1.f; // the enemy base lies along Unreal X
	const FVector2D Pts[] = { FVector2D(0.f, 0.f), FVector2D(Sign * Sd * 0.8f, 0.f), FVector2D(Sign * Sd * 0.3f, R * 0.5f), FVector2D(Sign * Sd * 0.3f, -R * 0.5f), FVector2D(-Sign * Sd * 0.4f, 0.f) };
	const int32 Num = UE_ARRAY_COUNT(Pts);
	return Pts[((SearchIdx % Num) + Num) % Num];
}

void FRobotTeamBrain::Think(UWorld* W)
{
	const double Now = W->GetTimeSeconds();
	LastThink = Now;
	Orders.Reset();
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(W);
	if (!C) return;
	if (MatchStart < 0.)
	{
		MatchStart = Now; PlanSince = Now; DamageAt = Now;
		Doctrine = FMath::RandRange(PlanIdx(ERobotTeamPlan::Focus), PlanIdx(ERobotTeamPlan::Skirmish)); // each match a side leans to one way of fighting
	}

	TArray<ARobotPawn*> Mine, Foes;
	for (ARobotPawn* X : C->AllRobots())
	{
		if (!IsValid(X) || X->IsActorBeingDestroyed() || X->Parts.Num() == 0 || X->IsOut() || X->Team < 0 || X->Team > 1) continue;
		if (X->Team == Team) { if (Mine.Num() < 32) Mine.Add(X); }
		else Foes.Add(X);
	}
	if (Mine.Num() < LastCount) LostAt = Now;
	LastCount = Mine.Num();
	const int32 N = Mine.Num();
	if (N == 0) return;

	// ---- what the team sees ----
	Sightings.RemoveAll([&](const FRobotTeamSighting& S) { const ARobotPawn* X = S.Robot.Get(); return !X || X->IsOut() || Now - S.At > 30.; });
	for (FRobotTeamSighting& S : Sightings) { S.SeenBy = 0; S.Mask = 0; }
	uint32 AnyMask = 0;
	for (ARobotPawn* Foe : Foes)
	{
		int32 SeenBy = 0; uint32 Mask = 0;
		for (int32 I = 0; I < N; ++I)
		{
			// a pilot tracking this enemy counts while it has it in sight; anyone else only if it notices it now
			const ARobotAIController* AI = Cast<ARobotAIController>(Mine[I]->GetController());
			const bool bSees = AI && AI->Target.Get() == Foe ? AI->HasCurrentVisual() : RobotPerception::Noticed(Mine[I], Foe);
			if (bSees) { ++SeenBy; Mask |= 1u << I; }
		}
		if (!SeenBy && Foe->SpotT > 0.f) SeenBy = 1; // a Spotter shows where it is to the whole team (no one has a line of sight)
		if (!SeenBy) continue;
		AnyMask |= Mask;
		FRobotTeamSighting* S = Sightings.FindByPredicate([Foe](const FRobotTeamSighting& Q) { return Q.Robot.Get() == Foe; });
		if (!S) { S = &Sightings.AddDefaulted_GetRef(); S->Robot = Foe; }
		S->Point = Foe->GetActorLocation(); S->Vel = Foe->Vel; S->At = Now; S->SeenBy = SeenBy; S->Mask = Mask;
		FreshAt = Now;
	}
	if (FirstContactAt < 0. && AnyMask)
	{
		FirstContactAt = Now;
		UE_LOG(LogTemp, Display, TEXT("AI_TEAM team=%d first_sight_s=%.1f"), Team, float(Now - MatchStart));
	}

	// ---- the two sides ----
	Centre = FVector2D::ZeroVector; Ours = 0.f; Theirs = 0.f;
	float OurReach = 0.f, OurSpeed = 0.f, Spread = 0.f, Damage = 0.f;
	for (ARobotPawn* M : Mine) { Centre += V2(M->GetActorLocation()); Ours += Power(M); OurReach += M->Reach(); OurSpeed += M->Stats.Speed; Damage += M->Tally.Dmg; }
	Centre /= N; OurReach /= N; OurSpeed /= N;
	for (ARobotPawn* M : Mine) Spread = FMath::Max(Spread, DistM(V2(M->GetActorLocation()), Centre));
	if (FMath::Abs(Damage - DamageSeen) > 1.f) { DamageSeen = Damage; DamageAt = Now; }
	for (ARobotPawn* X : Foes) Theirs += Power(X); // how many are left and how battered they look is on the scoreboard
	float TheirReach = 0.f, TheirSpeed = 0.f; int32 Looked = 0, Fresh = 0;
	FoeCentre = FVector2D::ZeroVector;
	for (const FRobotTeamSighting& S : Sightings)
	{
		const ARobotPawn* X = S.Robot.Get();
		if (!X) continue;
		TheirReach += X->Reach(); TheirSpeed += X->Stats.Speed; ++Looked;
		if (Now - S.At < 8.) { FoeCentre += V2(S.Point); ++Fresh; }
	}
	if (Looked) { TheirReach /= Looked; TheirSpeed /= Looked; } else { TheirReach = OurReach; TheirSpeed = OurSpeed; }
	bFoeKnown = Fresh > 0;
	if (bFoeKnown) FoeCentre /= Fresh;
	// The plan outlives a short loss of sight (15 s); the orders below fall back to searching sooner (8 s).
	bool bContact = false;
	for (const FRobotTeamSighting& S : Sightings) bContact |= S.Robot.IsValid() && Now - S.At < 15.;
	// The Salvage war spreads its pilots over beacons, shops and bases on purpose and brings them back by respawn:
	// pulling them together is the war AI's business (squads), not this one's.
	const bool bWarRules = ARobotWar::Find(W) != nullptr;
	const float Ratio = Ours / FMath::Max(1.f, Theirs);

	// ---- the pilots that take orders ----
	TArray<ARobotAIController*> Pilots; Pilots.SetNumZeroed(N);
	int32 NAI = 0; float Smart = 0.f;
	for (int32 I = 0; I < N; ++I)
		if (ARobotAIController* P = Cast<ARobotAIController>(Mine[I]->GetController())) { Pilots[I] = P; ++NAI; Smart += P->L.Tactics; }
	if (NAI == 0) return;
	Smart /= NAI;
	// How far this side weighs threats (ERobotTrick::Threat, by the pilots' level): a robot that has lost its guns
	// is left for last by the team as well.
	float ThreatSense = 0.f;
	for (const ARobotAIController* P : Pilots) if (P && P->TricksLive()) ThreatSense += P->TrickChance(ERobotTrick::Threat);
	ThreatSense /= NAI;
	const int32 Parts = CVarParts.GetValueOnGameThread();

	// ---- the plan ----
	for (float& P : Penalty) P = FMath::Max(0.f, P - 0.02f);
	const ERobotTeamPlan Before = Plan;
	if (!bContact) SetPlan(ERobotTeamPlan::Advance, Now, Ratio);
	else
	{
		// It is not working: we are losing the exchange, or nobody has hurt anybody for a while.
		if (Now - PlanSince > 12. && Ratio < PlanRatio * 0.82f) { Penalty[PlanIdx(Plan)] += 0.6f; PlanSince = Now - 9.; PlanRatio = Ratio; }
		if (Now - PlanSince > 10. && Now - DamageAt > 10.) { Penalty[PlanIdx(Plan)] += 0.5f; DamageAt = Now; }
		float Score[int32(ERobotTeamPlan::Count)];
		const bool bFancy = Smart >= 0.5f; // rookies only walk up and shoot together
		const bool bSeenNow = Now - FreshAt < 5.;
		Score[PlanIdx(ERobotTeamPlan::Advance)] = -10.f;
		Score[PlanIdx(ERobotTeamPlan::Focus)] = 1.f + 0.3f * FMath::Clamp(Ratio - 1.f, -1.f, 1.f);
		Score[PlanIdx(ERobotTeamPlan::Pincer)] = bFancy && (Parts & PartPincer) && NAI >= 3 ? 0.75f + (Ratio >= 0.9f ? 0.25f : 0.f) + (OurSpeed > TheirSpeed * 1.05f ? 0.2f : 0.f) : -10.f;
		// Standing off only pays for a side that out-ranges the other (and is not simply winning: then it should
		// finish the job), hit and run only for one that is faster.
		// Being the weaker side is no reason for either: measured, a side that went passive when behind lost more.
		Score[PlanIdx(ERobotTeamPlan::HoldLine)] = bFancy && (Parts & PartHold) && N >= 2 && bSeenNow && OurReach > TheirReach + 8.f && Ratio < 1.3f ? 0.7f + 0.5f * FMath::Clamp((OurReach - TheirReach) / 20.f, 0.f, 1.f) : -10.f;
		Score[PlanIdx(ERobotTeamPlan::Skirmish)] = bFancy && (Parts & PartSkirmish) && N >= 2 && OurSpeed > TheirSpeed * 1.1f ? 0.7f + (Ratio < 0.8f ? 0.3f : 0.f) + (OurReach > TheirReach + 6.f ? 0.2f : 0.f) : -10.f;
		const bool bScattered = Spread > (Plan == ERobotTeamPlan::Regroup ? 22.f : 40.f);
		Score[PlanIdx(ERobotTeamPlan::Regroup)] = N >= 2 && (Parts & PartRegroup) && !bWarRules && Now - PlanSince < (Plan == ERobotTeamPlan::Regroup ? 14. : 1.e9)
			&& ((bScattered && Ratio < 1.4f) || (Now - LostAt < 4. && Ratio < 0.75f && Spread > 22.f)) ? 1.6f : -10.f;
		if (bFancy) Score[Doctrine] += 0.3f;
		for (int32 P = 0; P < int32(ERobotTeamPlan::Count); ++P) Score[P] -= Penalty[P];
		Score[PlanIdx(Plan)] += 0.15f;
		int32 Best = PlanIdx(ERobotTeamPlan::Focus);
		for (int32 P = 0; P < int32(ERobotTeamPlan::Count); ++P) if (Score[P] > Score[Best]) Best = P;
		const int32 Forced = (Team == 0 ? CVarPlanBlue : CVarPlanRed).GetValueOnGameThread();
		if (Forced >= PlanIdx(ERobotTeamPlan::Focus) && Forced <= PlanIdx(ERobotTeamPlan::Skirmish) && (Forced != PlanIdx(ERobotTeamPlan::Pincer) || NAI >= 3)) SetPlan(ERobotTeamPlan(Forced), Now, Ratio);
		else if (Best != PlanIdx(Plan) && (Now - PlanSince > 8. || Score[PlanIdx(Plan)] < 0.f)) SetPlan(ERobotTeamPlan(Best), Now, Ratio);
	}

	// ---- who to shoot together ----
	{
		ARobotPawn* Prev = Focus.Get();
		ARobotPawn* Pick = nullptr; ARobotPawn* Pick2 = nullptr; float Bs = -1.e9f, Bs2 = -1.e9f;
		for (const FRobotTeamSighting& S : Sightings)
		{
			ARobotPawn* X = S.Robot.Get();
			if (!X || X->bSafe || Now - S.At > 4.) continue;
			float Alone = 60.f;
			for (const FRobotTeamSighting& Q : Sightings) if (&Q != &S && Q.Robot.IsValid() && Now - Q.At < 8.) Alone = FMath::Min(Alone, DistM(V2(Q.Point), V2(S.Point)));
			float V = (1.2f - X->Health01()) + 0.25f * S.SeenBy + FMath::Clamp(Alone / 40.f, 0.f, 1.f) * (Plan == ERobotTeamPlan::Skirmish ? 0.9f : 0.4f)
				- DistM(V2(S.Point), Centre) / 60.f + (X == Prev ? 0.8f : 0.f) + (X->IsImmobile() ? 0.3f : 0.f) - (X->IsCamoHidden() ? 0.5f : 0.f)
				- (ARobotAIController::Firepower(X) <= 0.f ? 1.6f * ThreatSense : 0.f);
			if (V > Bs) { Bs2 = Bs; Pick2 = Pick; Bs = V; Pick = X; }
			else if (V > Bs2) { Bs2 = V; Pick2 = X; }
		}
		// keep the old one while it is merely out of sight for a moment
		if (!Pick && Prev && !Prev->IsOut() && !Prev->bSafe) { FVector Pt; if (Known(Prev, Pt, 8.f)) Pick = Prev; }
		Focus = Pick;
		Focus2 = Pick2 != Pick ? Pick2 : nullptr;
	}
	const FRobotTeamSighting* FocusSight = Focus.IsValid() ? Find(Focus.Get()) : nullptr;
	const FRobotTeamSighting* SecondSight = Focus2.IsValid() ? Find(Focus2.Get()) : nullptr;

	// ---- geometry for the orders ----
	const ARobotArena* Arena = ARobotArena::Find(W);
	const float ArenaR = Arena ? Arena->RadiusCm : 0.f;
	auto Inside = [ArenaR](FVector2D P) { if (ArenaR > 1200.f && P.Size() > ArenaR - 600.f) P = P.GetSafeNormal() * (ArenaR - 600.f); return P; };
	FVector2D Search = FVector2D::ZeroVector;
	if (!bFoeKnown)
	{
		// the freshest place an enemy was seen, then the map
		const FRobotTeamSighting* Last = nullptr;
		for (const FRobotTeamSighting& S : Sightings) if (!Last || S.At > Last->At) Last = &S;
		auto Reached = [&](const FVector2D& Pt) { for (ARobotPawn* M : Mine) if (DistM(V2(M->GetActorLocation()), Pt) < 12.f) return true; return false; };
		if (Last && Reached(V2(Last->Point))) { const TWeakObjectPtr<ARobotPawn> Gone = Last->Robot; Sightings.RemoveAll([&](const FRobotTeamSighting& S) { return S.Robot == Gone; }); Last = nullptr; }
		if (Last) Search = V2(Last->Point);
		else
		{
			Search = Inside(SearchPoint(W, Now));
			if (Reached(Search)) { ++SearchIdx; Search = Inside(SearchPoint(W, Now)); }
		}
	}
	const FVector2D Ahead = bFoeKnown ? FoeCentre : Search;
	FVector2D Axis = (Ahead - Centre).GetSafeNormal();
	if (Axis.IsNearlyZero()) Axis = FVector2D(Team == 0 ? 1.f : -1.f, 0.f);
	const FVector2D Perp(-Axis.Y, Axis.X);
	FVector2D HealthyCentre = FVector2D::ZeroVector; int32 HealthyN = 0;
	for (ARobotPawn* M : Mine) if (M->Health01() > 0.5f) { HealthyCentre += V2(M->GetActorLocation()); ++HealthyN; }
	if (HealthyN) HealthyCentre /= HealthyN;
	TArray<float> NearFoe; NearFoe.Init(1.e9f, N);
	for (int32 I = 0; I < N; ++I)
		for (const FRobotTeamSighting& S : Sightings) if (S.Robot.IsValid() && Now - S.At < 4.) NearFoe[I] = FMath::Min(NearFoe[I], DistM(V2(Mine[I]->GetActorLocation()), V2(S.Point)));

	// ---- flankers of a pincer ----
	if (Plan == ERobotTeamPlan::Pincer && bFoeKnown)
	{
		Flankers.RemoveAll([&](const FFlanker& F) { const ARobotPawn* X = F.Robot.Get(); return !X || X->IsOut() || X->IsImmobile() || X->Health01() < 0.35f || !Mine.Contains(const_cast<ARobotPawn*>(X)); });
		const int32 Want = FMath::Min(NAI >= 4 ? 2 : 1, NAI - 1);
		while (Flankers.Num() < Want)
		{
			ARobotPawn* Best = nullptr;
			for (int32 I = 0; I < N; ++I)
			{
				ARobotPawn* M = Mine[I];
				if (!Pilots[I] || M->IsImmobile() || M->Health01() < 0.5f || Flankers.ContainsByPredicate([M](const FFlanker& F) { return F.Robot.Get() == M; })) continue;
				if (!Best || M->Stats.Speed > Best->Stats.Speed) Best = M;
			}
			if (!Best) break;
			FFlanker F; F.Robot = Best; F.Since = Now;
			const float Cross = FVector2D::CrossProduct(Axis, V2(Best->GetActorLocation()) - Centre);
			F.Side = Flankers.Num() ? -Flankers[0].Side : FMath::Abs(Cross) > 100.f ? FMath::Sign(Cross) : (FMath::RandBool() ? 1.f : -1.f);
			Flankers.Add(F);
		}
	}
	else Flankers.Reset();

	// ---- who is on which target ----
	// A whole big side on one enemy stands in its own line of fire. Measured with the brain on one side only:
	// 3 vs 3 won 22 of 37 decided matches, 5 vs 5 only 7 of 28. So at most three pilots take the focus target,
	// the ones nearest to it, and the rest take the next best one. A pilot stays in its group unless clearly nearer.
	TArray<bool> bSecond; bSecond.Init(false, N);
	if (FocusSight && SecondSight && NAI > 3)
	{
		const FVector2D Fp = V2(FocusSight->Point);
		TArray<int32> Order;
		TArray<float> Key; Key.Init(0.f, N);
		for (int32 I = 0; I < N; ++I)
			if (Pilots[I]) { Order.Add(I); Key[I] = float(FVector2D::Distance(V2(Mine[I]->GetActorLocation()), Fp)) + (OnSecond.Contains(Mine[I]) ? 600.f : 0.f); }
		Order.Sort([&Key](int32 A, int32 B) { return Key[A] < Key[B]; });
		for (int32 K = 3; K < Order.Num(); ++K) bSecond[Order[K]] = true;
	}
	OnSecond.Reset();
	for (int32 I = 0; I < N; ++I) if (bSecond[I]) OnSecond.Add(Mine[I]);

	// ---- one order per pilot ----
	int32 Slot = 0;
	for (int32 I = 0; I < N; ++I)
	{
		if (!Pilots[I]) continue;
		ARobotPawn* M = Mine[I];
		const FVector2D P = V2(M->GetActorLocation());
		const FRobotTeamSighting* MySight = bSecond[I] ? SecondSight : FocusSight;
		FRobotTeamOrder O; O.Member = M; O.Focus = bSecond[I] ? Focus2 : Focus;
		const float Lat = (Slot - (NAI - 1) * 0.5f) * 900.f; ++Slot;
		const bool bSeesFocus = MySight && (MySight->Mask & (1u << I));
		const bool bSeesAny = (AnyMask & (1u << I)) != 0;
		const float NearD = NearFoe[I];
		const FFlanker* Fl = Flankers.FindByPredicate([M](const FFlanker& F) { return F.Robot.Get() == M; });

		// Badly hurt with healthier friends about: get behind them and keep shooting from there.
		if ((Parts & PartFallback) && N >= 2 && bFoeKnown && HealthyN > 0 && !M->IsImmobile() && NearD < 70.f && (M->Health01() < 0.35f || Core01(M) < 0.4f))
		{
			O.Role = ERobotTeamRole::Fallback; O.RangeScale = 1.3f;
			const FVector2D Spot = Inside(HealthyCentre - Axis * 1600.f + Perp * Lat * 0.5f);
			const float Depth = FVector2D::DotProduct(P - HealthyCentre, Axis);
			if (Depth > -900.f && DistM(P, Spot) > 6.f) { O.Move = Spot; O.bHardMove = true; }
		}
		else if (Fl)
		{
			O.Role = ERobotTeamRole::Flank;
			FVector2D Way = FoeCentre;
			for (float Out : { 2600.f, 2000.f, 1400.f })
			{
				Way = Inside(FoeCentre + Perp * Fl->Side * Out + Axis * 600.f);
				if (!FRobotNav::IsBlocked(W, Way)) break;
			}
			const bool bBeside = FVector2D::DotProduct((P - FoeCentre).GetSafeNormal(), -Axis) < 0.35f; // no longer in front of them
			if (Now - Fl->Since < 22. && NearD > 14.f && DistM(P, Way) > 12.f && !(bSeesAny && bBeside)) { O.Move = Way; O.bHardMove = true; }
			else if (!bSeesFocus && MySight) O.Move = V2(MySight->Point);
		}
		else if (Plan == ERobotTeamPlan::Advance || !bFoeKnown)
		{
			O.Role = ERobotTeamRole::Search;
			O.Move = Inside(Search + Perp * Lat);
		}
		else if (Plan == ERobotTeamPlan::Regroup)
		{
			const FVector2D Rally = Inside(Centre - Axis * 800.f + Perp * Lat * 0.7f);
			if (NearD > 14.f && DistM(P, Rally) > 10.f) { O.Role = ERobotTeamRole::Regroup; O.Move = Rally; O.bHardMove = true; }
		}
		else if (Plan == ERobotTeamPlan::HoldLine)
		{
			O.RangeScale = 1.2f;
			const FVector2D Spot = Inside(Centre + Perp * Lat);
			if (!bSeesAny && DistM(P, Spot) > 10.f) O.Move = Spot;
		}
		else
		{
			if (Plan == ERobotTeamPlan::Skirmish) O.RangeScale = 1.3f;
			if (!bSeesFocus) O.Move = Inside((MySight ? V2(MySight->Point) : FoeCentre) + Perp * Lat * 0.6f);
		}
		O.bSpread = (Parts & PartSpread) && N >= 2 && O.Role == ERobotTeamRole::Line;
		if (!(Parts & PartRange)) O.RangeScale = 1.f;
		if (!(Parts & PartFocus)) O.Focus = nullptr;
		Orders.Add(O);
	}

	// ---- cover a hurt ally: the nearest healthy pilot takes on whoever threatens it ----
	{
		int32 Guards = 0;
		const int32 MaxGuards = (Parts & PartGuard) ? NAI / 2 : 0;
		for (int32 I = 0; I < N && Guards < MaxGuards; ++I)
		{
			ARobotPawn* Ward = Mine[I];
			const FRobotTeamOrder* Wo = Order(Ward);
			// a pilot that fell back, any badly hurt pilot, a badly hurt person on the team
			const bool bNeeds = (Wo && Wo->Role == ERobotTeamRole::Fallback) || (Ward->Health01() < 0.4f && (Wo || !Pilots[I]));
			if (!bNeeds) continue;
			const FVector2D Wp = V2(Ward->GetActorLocation());
			const FRobotTeamSighting* Threat = nullptr; float Td = 60.f;
			for (const FRobotTeamSighting& S : Sightings)
				if (S.Robot.IsValid() && !S.Robot->bSafe && Now - S.At < 4.) { const float D = DistM(V2(S.Point), Wp); if (D < Td) { Td = D; Threat = &S; } }
			if (!Threat) continue;
			FRobotTeamOrder* Best = nullptr; float Bd = 80.f;
			for (FRobotTeamOrder& O : Orders)
			{
				const ARobotPawn* G = O.Member.Get();
				if (!G || G == Ward || O.Role == ERobotTeamRole::Fallback || O.Role == ERobotTeamRole::Guard || O.Role == ERobotTeamRole::Flank || G->Health01() < 0.5f) continue;
				const float D = DistM(V2(G->GetActorLocation()), Wp);
				if (D < Bd) { Bd = D; Best = &O; }
			}
			if (!Best) continue;
			Best->Role = ERobotTeamRole::Guard; Best->Ward = Ward; Best->Focus = Threat->Robot; Best->RangeScale = 1.f;
			const FVector2D Post = Inside(Wp + (V2(Threat->Point) - Wp).GetSafeNormal() * 900.f);
			const float Gd = DistM(V2(Best->Member->GetActorLocation()), Post);
			Best->Move.Reset(); Best->bHardMove = false;
			if (Gd > 20.f) { Best->Move = Post; Best->bHardMove = true; }
			else if (Gd > 8.f) Best->Move = Post;
			++Guards;
		}
	}

	if (Plan != Before)
	{
		UE_LOG(LogTemp, Display, TEXT("AI_TEAM team=%d t=%.1f plan=%s was=%s ours=%.0f theirs=%.0f alive=%d/%d spread_m=%.0f"),
			Team, float(Now - MatchStart), PlanName(Plan), PlanName(Before), Ours, Theirs, N, Foes.Num(), Spread);
		if (NAI >= 2 && Plan != ERobotTeamPlan::Advance)
		{
			static const TCHAR* Say[] = { TEXT("moves up"), TEXT("concentrates its fire"), TEXT("splits up to flank"), TEXT("holds the line at range"), TEXT("skirmishes: hit and fall back"), TEXT("regroups") };
			C->Log(FString::Printf(TEXT("%s team %s"), Team ? TEXT("Red") : TEXT("Blue"), Say[PlanIdx(Plan)]), Mine[0]->TeamColor, Team, true);
		}
	}
}
