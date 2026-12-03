// Fighting tricks of an AI pilot, by level (ERobotTrick; the chances are in DATA.ai, FAIDef).
//   Cover      - fighting several enemies: stand where only one of them has a line of fire, the rest behind something solid
//   Lanes      - stay out of a teammate's line of fire; when a teammate stands in one's own, step to the clear side
//                (in a passage too narrow for that: hold back instead of pushing into its back)
//   Dodge      - under fire or aimed at: move across the line of fire and change direction at uneven moments,
//                at once when a rocket or a shell is seen coming
//   FlameCare  - keep out of an enemy flamethrower's reach, unless one's own is the stronger
//   KeepRange  - fight from the distance at which one's guns do best against the enemy's, and no closer
//   Threat     - weigh enemies by what their working guns can do; a disarmed robot is finished last
//   Disarm     - shoot the enemy's most dangerous gun off
//   Discipline - no firing beyond a gun's range at a target the rounds will miss (rd.AI.LongShots)
// Every level has every trick. A pilot decides for a few seconds at a time whether it uses one, against its level's
// chance: a rookie does the clever thing now and then, the top level always does. The tricks are live only in a match
// that is being fought, so tests and reviews that drive a pilot by hand see its plain behaviour.
// ThinkTactics works the situation out twice a second; ApplyTactics blends the result into the movement Tick made.
#include "RobotAIController.h"
#include "RobotArena.h"
#include "RobotBallistics.h"
#include "RobotCombat.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotNav.h"
#include "RobotPawn.h"
#include "RobotPerception.h"
#include "RobotTeamBrain.h"
#include "Components/BoxComponent.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"

namespace
{
	constexpr float DEG = PI / 180.f;
	TAutoConsoleVariable<int32> CVarTricks(TEXT("rd.AI.Tricks"), 1, TEXT("AI fighting tricks by level (cover from all but one enemy, fire lanes, dodging, flamethrower care, best range, threat, disarming). 0 = off (old), 1 = both sides, 2 = blue only, 3 = red only."));
	TAutoConsoleVariable<int32> CVarTrickMask(TEXT("rd.AI.TrickMask"), 255, TEXT("One bit per AI trick: 1 cover, 2 lanes, 4 dodge, 8 flame care, 16 keep range, 32 threat, 64 disarm, 128 fire discipline."));
	/** Half the width (cm) a line of fire needs to pass a robot. */
	constexpr float LaneHalf = 300.f;
	FVector2D V2(const FVector& V) { return FVector2D(V.X, V.Y); }
	float Cross(const FVector2D& A, const FVector2D& B) { return float(A.X * B.Y - A.Y * B.X); }
	FVector2D Capped(const FVector2D& V, float Max) { const double Len = V.Size(); return Len > Max ? V * (Max / Len) : V; }
	/** Abramowitz and Stegun 7.1.26, good to 1e-7. */
	float Erf(float X)
	{
		const float S = X < 0.f ? -1.f : 1.f; X = FMath::Abs(X);
		const float T = 1.f / (1.f + 0.3275911f * X);
		return S * (1.f - (((((1.061405429f * T - 1.453152027f) * T) + 1.421413741f) * T - 0.284496736f) * T + 0.254829592f) * T * FMath::Exp(-X * X));
	}
	float GunDps(const FRobotWeapon& W) { return W.Fit.Damage * W.Fit.Def.Pellets * W.Fit.Def.Salvo * W.Fit.Def.FireRate; }
	bool GunAlive(const ARobotPawn* R, const FRobotWeapon& W) { const FRobotPart* P = R->Part(W.PartKey); return P && P->IsAlive(); }
	/** A robot can stand at Q and walk there in a straight line (no route grid: unknown, so no). */
	bool Room(const UObject* World, const FVector2D& From, const FVector2D& Q)
	{
		return FRobotNav::Has(World) && !FRobotNav::IsBlocked(World, Q) && FRobotNav::Walkable(World, From, Q);
	}
}

float ARobotAIController::Firepower(const ARobotPawn* Robot)
{
	float Sum = 0.f;
	if (Robot) for (const FRobotWeapon& W : Robot->Weapons) if (GunAlive(Robot, W)) Sum += GunDps(W);
	return Sum;
}

float ARobotAIController::ShotChance(const FRobotWeapon& W, const ARobotPawn* R, const ARobotPawn* T, float DistM, float AimError, float Lead)
{
	if (!R || !T || !T->Body) return 0.f;
	const FWeaponDef& D = W.Fit.Def;
	if (D.Kind == TEXT("flame")) return DistM <= D.Range ? 1.f : 0.f;
	// what can be hit: the robot's box, and for a blast also the ground round it
	const FVector Ext = T->Body->GetScaledBoxExtent() / RD_M;
	float HalfW = FMath::Max(0.5f, float(Ext.X + Ext.Y) * 0.5f), HalfH = FMath::Max(0.5f, float(Ext.Z));
	if (D.IsSplashy() && D.Splash > 0.f) { HalfW += D.Splash * 0.5f; HalfH += D.Splash * 0.5f; }
	// The gun's scatter as ARobotPawn::Fire draws it (a half-normal angle of 0.6 times the graded cone):
	// about 0.42 of the cone per axis.
	const float Cone = D.Spread * FMath::Max(0.7f, 1.45f - 0.15f * W.Fit.Grade - 0.06f * W.Fit.Level) * DEG;
	const float Scatter = 0.42f * Cone * DistM;
	// The pilot's own aim error, as it is drawn in Tick (the vertical part a quarter of it).
	const float Skill = AimError * FMath::Max(0.5f, DistM / 30.f) * (T->IsCamoHidden() ? 3.f : 1.f);
	// The part of the target's movement the pilot does not lead.
	const float Miss = !D.IsHitscan() && D.Speed > 0.f ? (1.f - FMath::Clamp(Lead, 0.f, 1.f)) * float(T->Vel.Size2D()) * DistM / D.Speed : 0.f;
	float Sx = FMath::Sqrt(Skill * Skill + Scatter * Scatter + Miss * Miss), Sz = FMath::Sqrt(FMath::Square(Skill * 0.25f) + Scatter * Scatter);
	if (D.bGuided || R->Stats.Mod(TEXT("guidance"))) { Sx *= 0.5f; Sz *= 0.5f; } // the seeker takes up much of the error
	return FMath::Clamp(Erf(HalfW / (Sx * UE_SQRT_2 + 1.e-3f)) * Erf(HalfH / (Sz * UE_SQRT_2 + 1.e-3f)), 0.f, 1.f);
}

float ARobotAIController::Output(const ARobotPawn* From, const ARobotPawn* At, float DistM, float AimError, float Lead)
{
	if (!From || !At) return 0.f;
	float Sum = 0.f;
	for (const FRobotWeapon& W : From->Weapons)
	{
		if (!GunAlive(From, W)) continue;
		const FWeaponDef& D = W.Fit.Def;
		if (!FRobotBallistics::Unlimited(D) && DistM > D.Range) continue; // a flame ends at its range
		if (D.IsSplashy() && D.Splash > 0.f && DistM < D.Splash * 1.15f + 1.5f) continue; // too close for its own blast
		Sum += GunDps(W) * ShotChance(W, From, At, DistM, AimError, Lead);
	}
	return Sum;
}

bool ARobotAIController::TricksLive() const
{
	const ARobotPawn* R = Robot();
	const int32 V = CVarTricks.GetValueOnGameThread();
	if (!R || !(V == 1 || (V == 2 && R->Team == 0) || (V == 3 && R->Team == 1))) return false;
	const UWorld* W = GetWorld();
	const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	const ARobotDuelGameMode* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
	return C && C->bFighting && G && G->State == ERobotMatchState::Fight;
}

float ARobotAIController::TrickChance(ERobotTrick Trick) const
{
	switch (Trick)
	{
	case ERobotTrick::Cover: return L.Cover;
	case ERobotTrick::Lanes: return L.Lanes;
	case ERobotTrick::Dodge: return L.Dodge;
	case ERobotTrick::FlameCare: return L.FlameCare;
	case ERobotTrick::KeepRange: return L.KeepRange;
	case ERobotTrick::Threat: return L.Threat;
	case ERobotTrick::Disarm: return L.Disarm;
	case ERobotTrick::Discipline: return L.Discipline;
	default: return 0.f;
	}
}

bool ARobotAIController::Uses(ERobotTrick Trick) const
{
	const int32 I = int32(Trick);
	if (I < 0 || I >= int32(ERobotTrick::Count) || !(CVarTrickMask.GetValueOnGameThread() & (1 << I)) || !TricksLive()) return false;
	const float P = TrickChance(Trick);
	if (P >= 1.f) return true;
	if (P <= 0.f) return false;
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now >= TrickUntil[I]) { TrickOn[I] = FMath::FRand() < P; TrickUntil[I] = Now + FMath::FRandRange(4.f, 8.f); }
	return TrickOn[I];
}

FName ARobotAIController::DisarmZone() const
{
	const ARobotPawn* R = Robot(); const ARobotPawn* T = Target.Get();
	if (!R || !T) return NAME_None;
	const float Dist = float(FVector::Dist(R->GetActorLocation(), T->GetActorLocation())) / RD_M;
	// a gun is about a metre across: only when this pilot's aim is that fine from here
	if (L.AimError * FMath::Max(0.5f, Dist / 30.f) > 1.1f) return NAME_None;
	const float Total = Firepower(T);
	const FRobotWeapon* Top = nullptr; float TopDps = 0.f;
	for (const FRobotWeapon& W : T->Weapons)
	{
		if (!GunAlive(T, W)) continue;
		// a gun that cannot reach this robot from there is less of a worry than one that can
		const float Dps = GunDps(W) * (!FRobotBallistics::Unlimited(W.Fit.Def) && Dist > W.Fit.Def.Range * 1.5f ? 0.4f : 1.f);
		if (Dps > TopDps) { TopDps = Dps; Top = &W; }
	}
	if (!Top || Total <= 0.f || TopDps < Total * 0.4f) return NAME_None; // no gun stands out
	// the gun itself or the arm that carries it, whichever breaks sooner
	auto Tough = [](const FRobotPart* P) { return P->Hp * (1.f + P->Armor / 100.f); };
	const FRobotPart* Gun = T->Part(Top->PartKey);
	const FName ArmKey(*Top->Fit.Slot); const FRobotPart* Arm = T->Part(ArmKey);
	FName Key = Top->PartKey; float Cost = Tough(Gun);
	if (Arm && Arm->Kind == ERobotPartKind::Arm && Arm->IsAlive() && Tough(Arm) < Cost) { Key = ArmKey; Cost = Tough(Arm); }
	// a robot that is nearly finished: its core is the quicker way to silence every gun it has
	if (Cost > Tough(&T->Torso()) * 0.6f) return NAME_None;
	return RobotPerception::VisiblePoint(R, T, R->TorsoPos(), TargetPoint(Key)) ? Key : NAME_None;
}

void ARobotAIController::ThinkTactics(const ARobotPawn* T, bool bVisible, bool bTravelling)
{
	ARobotPawn* R = Robot();
	const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	const TOptional<FVector2D> PrevPost = Post;
	BestRangeM = FlameFloorM = 0.f; FlamePush = LaneStep = FVector2D::ZeroVector;
	Post.Reset(); bPostShuffle = false; HoldBehind.Reset();
	ShootersNow = 0; bDodging = false;
	const bool bWasBlocked = bLaneBlocked; bLaneBlocked = false;
	if (!R || !C || !T || R->IsOut() || !TricksLive()) { LaneBlockedT = 0.f; return; }
	const double Now = GetWorld()->GetTimeSeconds();
	const FVector P = R->GetActorLocation(), Eye = R->TorsoPos();
	const FVector2D P2 = V2(P), Tp = V2(T->GetActorLocation());
	const float DistNow = float(FVector2D::Distance(P2, Tp)) / RD_M;
	const FRobotTeamBrain* Brain = FRobotTeamBrain::Peek(this, R->Team);
	const float MyPower = Firepower(R);

	// Who is out there: the enemies this pilot knows of, and what each can do to this robot from where it stands.
	struct FFoe { const ARobotPawn* X = nullptr; FVector2D Pos = FVector2D::ZeroVector; float Dist = 0.f, FlameRange = 0.f, FlameDps = 0.f; bool bSees = false, bBites = false; };
	TArray<FFoe, TInlineAllocator<8>> Foes;
	for (const ARobotPawn* X : C->AllRobots())
	{
		if (!IsValid(X) || X->Team == R->Team || X->IsOut() || X->bSafe) continue;
		FVector Reported;
		const bool bSeen = X == T ? bVisible : RobotPerception::Noticed(R, X);
		if (!bSeen && !RobotPerception::UnderFireFrom(R, X) && !(Brain && Brain->Known(X, Reported, 2.f)) && !RobotPerception::OnRadar(R, X)) continue;
		FFoe F; F.X = X; F.Pos = V2(X->GetActorLocation()); F.Dist = float(FVector2D::Distance(P2, F.Pos)) / RD_M;
		F.bSees = bSeen || RobotPerception::VisibleTarget(R, X); // a line of sight is a line of fire, both ways
		const float Power = Firepower(X);
		F.bBites = Power > 0.f && Output(X, R, F.Dist, 1.f, 0.6f) > 0.1f * Power;
		for (const FRobotWeapon& W : X->Weapons)
			if (GunAlive(X, W) && W.Fit.Def.Kind == TEXT("flame")) { F.FlameRange = FMath::Max(F.FlameRange, W.Fit.Def.Range); F.FlameDps += GunDps(W); }
		if (F.bSees && F.bBites) ++ShootersNow;
		Foes.Add(F);
	}

	// KeepRange. The best this robot can do at any distance, then, among the distances from which it still does
	// most of that, the one with the best exchange. Never a stand-off from which it cannot hurt the enemy; and with
	// nothing to choose between two distances, the one it is at: no walking closer without a reason.
	if (MyPower > 0.f && Uses(ERobotTrick::KeepRange))
	{
		float Far = 0.f;
		for (const FRobotWeapon& W : R->Weapons) if (GunAlive(R, W)) Far = FMath::Max(Far, W.Fit.Def.Range);
		const float Step = FMath::Max(2.f, Far / 20.f);
		TArray<float, TInlineAllocator<32>> At, Mine, Theirs; float Top = 0.f;
		for (float D = 6.f; D <= Far * 1.1f + 0.1f && At.Num() < 30; D += Step)
		{
			At.Add(D); Mine.Add(Output(R, T, D, L.AimError, L.Lead)); Theirs.Add(Output(T, R, D, 1.f, 0.6f));
			Top = FMath::Max(Top, Mine.Last());
		}
		const float Care = 1.f + 0.8f * (1.f - R->Health01()); // a damaged robot minds being hit more
		float Best = -1.e9f;
		for (int32 I = 0; I < At.Num() && Top > 0.f; ++I)
		{
			if (Mine[I] < Top * 0.85f) continue;
			const float Score = Mine[I] - Theirs[I] * Care - Top * 0.004f * FMath::Abs(At[I] - DistNow);
			if (Score > Best) { Best = Score; BestRangeM = At[I]; }
		}
	}

	// FlameCare. A flamethrower decides a close fight: stay out of its reach, unless this robot's own is the stronger,
	// or unless nothing it carries works from out there (then keeping away would only be giving up).
	if (Uses(ERobotTrick::FlameCare))
	{
		float MyFlame = 0.f;
		for (const FRobotWeapon& W : R->Weapons) if (GunAlive(R, W) && W.Fit.Def.Kind == TEXT("flame")) MyFlame += GunDps(W);
		for (const FFoe& F : Foes)
		{
			if (F.FlameDps <= 0.f || MyFlame > F.FlameDps) continue;
			const float Keep = F.FlameRange + 5.f;
			if (Output(R, F.X, Keep, L.AimError, L.Lead) < 0.25f * MyPower) continue;
			if (F.X == T) FlameFloorM = Keep;
			else if (F.Dist < Keep) FlamePush += (P2 - F.Pos).GetSafeNormal() * (0.4f + 2.f * (Keep - F.Dist) / Keep);
		}
		FlamePush = Capped(FlamePush, 2.f);
	}

	// Dodge. Hit or narrowly missed in the last two seconds, or an enemy in sight has its guns on this robot.
	if (!R->IsImmobile() && Uses(ERobotTrick::Dodge))
	{
		bDodging = R->IncomingFrom.IsValid() && Now - R->IncomingAt < 2.;
		for (const FFoe& F : Foes)
		{
			if (bDodging) break;
			if (!F.bSees || !F.bBites || F.X->Enemy.Get() != R) continue;
			const FVector2D D = P2 - F.Pos;
			bDodging = FMath::Abs(FMath::UnwindRadians(float(FMath::Atan2(D.Y, D.X)) - F.X->TorsoYaw)) < 15.f * DEG;
		}
		if (bDodging)
		{
			// room either side of the way it is going, for the weave while it walks somewhere
			FVector2D Fwd = V2(R->Vel).GetSafeNormal();
			if (Fwd.IsNearlyZero()) Fwd = FVector2D(FMath::Cos(R->HullYaw), FMath::Sin(R->HullYaw));
			const FVector2D Left(-Fwd.Y, Fwd.X);
			bJinkRoom[0] = Room(this, P2, P2 + Left * 400.f); bJinkRoom[1] = Room(this, P2, P2 - Left * 400.f);
		}
	}

	// Lanes. (a) Standing in a teammate's line of fire: out of it, to the nearer side. (b) A teammate standing in this
	// pilot's own: step to the side away from it, which opens the line soonest.
	const ARobotPawn* Blocker = nullptr;
	if (Uses(ERobotTrick::Lanes))
	{
		FVector2D Step = FVector2D::ZeroVector;
		for (const ARobotPawn* A : C->AllRobots())
		{
			if (!IsValid(A) || A == R || A->Team != R->Team || A->IsOut()) continue;
			const FVector2D Ap = V2(A->GetActorLocation());
			if (const ARobotPawn* E = A->Enemy.Get(); E && !E->IsOut() && E->Team != R->Team)
			{
				const FVector2D Line = V2(E->GetActorLocation()) - Ap; const float Len = float(Line.Size());
				if (Len > 300.f && Len < FMath::Max(A->Reach() * 1.3f, 40.f) * RD_M)
				{
					const FVector2D Dir = Line / Len, Off = P2 - Ap;
					const float Along = float(Off | Dir), Side = Cross(Dir, Off);
					if (Along > 150.f && Along < Len - 150.f && FMath::Abs(Side) < LaneHalf)
					{
						const bool bFiring = A->Input.bFireL || A->Input.bFireR || A->Input.bFireS;
						Step += FVector2D(-Dir.Y, Dir.X) * ((Side >= 0.f ? 1.f : -1.f) * (1.f - FMath::Abs(Side) / LaneHalf) * (bFiring ? 1.6f : 1.f));
					}
				}
			}
			if (bVisible)
			{
				const FVector2D Line = Tp - P2; const float Len = float(Line.Size());
				if (Len > 300.f)
				{
					const FVector2D Dir = Line / Len, Off = Ap - P2;
					const float Along = float(Off | Dir), Side = Cross(Dir, Off);
					if (Along > 150.f && Along < Len - 150.f && FMath::Abs(Side) < LaneHalf)
					{
						bLaneBlocked = true; Blocker = A;
						Step += FVector2D(-Dir.Y, Dir.X) * ((Side >= 0.f ? -1.f : 1.f) * (0.4f + 1.f - FMath::Abs(Side) / LaneHalf));
					}
				}
			}
		}
		if (!Step.IsNearlyZero())
		{
			// room to step that way, else the other way round the teammate; in a passage with neither, hold back
			const FVector2D Dir = Step.GetSafeNormal();
			if (Room(this, P2, P2 + Dir * 350.f)) LaneStep = Capped(Step, 1.6f);
			else if (Room(this, P2, P2 - Dir * 350.f)) LaneStep = -Dir * 1.2f;
			else if (Blocker) HoldBehind = Blocker;
		}
	}
	LaneBlockedT = bLaneBlocked ? LaneBlockedT + (bWasBlocked ? 0.5f : 0.f) : 0.f;

	// Cover. With more than one enemy holding a line of fire on this robot, a place nearby where only the target does.
	// The same search finds a clear line of fire for a pilot stuck behind a teammate in a narrow place.
	const bool bCover = ShootersNow >= 2 && Uses(ERobotTrick::Cover);
	const bool bUnblock = HoldBehind.IsValid() && LaneBlockedT >= 1.f;
	if ((bCover || bUnblock) && !bTravelling && !bFlee && Tactic != TEXT("heal") && !R->IsImmobile() && FRobotNav::Has(this))
	{
		const ARobotArena* Arena = ARobotArena::Find(this);
		const float WantM = FMath::Max(BestRangeM > 0.f ? BestRangeM : RangeM, FlameFloorM);
		struct FSpot { float Others = 0.f; bool bTarget = false, bLane = true; };
		auto Look = [&](const FVector2D& Q)
		{
			FSpot S;
			const FVector From(Q.X, Q.Y, Eye.Z); // over these few metres the ground is taken as level
			for (const FFoe& F : Foes)
			{
				if (F.X != T && !F.bBites) continue;
				const FVector Ray = F.X->TorsoPos() - From; const float Len = float(Ray.Size());
				FHitResult Hit;
				// something solid in the way hides the place; another robot does not, it will have moved on
				const bool bOpen = Len < 200.f || !C->FirstHit(From, Ray / Len, Len / RD_M - 1.f, R, Hit) || Cast<ARobotPawn>(Hit.GetActor()) != nullptr;
				if (F.X == T) S.bTarget = bOpen; else if (bOpen) S.Others += 1.f;
			}
			const FVector2D Line = Tp - Q; const float Len = float(Line.Size());
			if (Len > 300.f)
				for (const ARobotPawn* A : C->AllRobots())
				{
					if (!IsValid(A) || A == R || A->Team != R->Team || A->IsOut()) continue;
					const FVector2D Dir = Line / Len, Off = V2(A->GetActorLocation()) - Q;
					const float Along = float(Off | Dir);
					if (Along > 150.f && Along < Len - 150.f && FMath::Abs(Cross(Dir, Off)) < LaneHalf) { S.bLane = false; break; }
				}
			return S;
		};
		auto Value = [&](const FSpot& S, const FVector2D& Q, float WalkCm)
		{
			float V = (S.bTarget ? 2.5f : 0.f) - 2.2f * S.Others - (S.bLane ? 0.f : 1.5f) - WalkCm / RD_M / 10.f
				- 0.03f * FMath::Abs(float(FVector2D::Distance(Q, Tp)) / RD_M - WantM);
			if (S.bTarget && S.Others <= 0.f && S.bLane) V += 1.f; // one enemy, a clear shot at it
			if (PrevPost.IsSet() && FVector2D::Distance(Q, PrevPost.GetValue()) < 250.f) V += 0.5f; // do not hop between two places
			return V;
		};
		const FSpot Here = Look(P2);
		FVector2D BestQ = P2; float Best = Value(Here, P2, 0.f) + 0.3f; bool bBestGood = Here.bTarget && Here.Others <= 0.f && Here.bLane;
		if (!bBestGood)
			for (const float Ring : { 400.f, 800.f, 1300.f })
				for (int32 K = 0; K < 12; ++K)
				{
					const float A = (K + (Ring > 500.f && Ring < 1000.f ? 0.5f : 0.f)) * (2.f * PI / 12.f);
					const FVector2D Q = P2 + FVector2D(FMath::Cos(A), FMath::Sin(A)) * Ring;
					if (!Room(this, P2, Q)) continue;
					if (Arena && Q.Size() > Arena->RadiusCm - 400.f) continue;
					if (Leash.IsSet() && FVector2D::Distance(Q, Leash.GetValue()) > LeashR * 0.9f) continue;
					if (FlameFloorM > 0.f && FVector2D::Distance(Q, Tp) < FlameFloorM * RD_M) continue;
					bool bCrowded = false;
					for (const ARobotPawn* X : C->AllRobots())
						if (IsValid(X) && X != R && X->Team == R->Team && !X->IsOut() && FVector2D::Distance(V2(X->GetActorLocation()), Q) < 450.f) { bCrowded = true; break; }
					if (bCrowded) continue;
					const FSpot S = Look(Q);
					const float V = Value(S, Q, Ring);
					if (V > Best) { Best = V; BestQ = Q; bBestGood = S.bTarget && S.Others <= 0.f && S.bLane; }
				}
		// Go there when it is better than here; stay put when here is already the place. With nothing better about,
		// the pilot fights on as it would have.
		const bool bMoved = FVector2D::Distance(BestQ, P2) > 100.f;
		if (bMoved || bBestGood)
		{
			Post = BestQ;
			if (bMoved) HoldBehind.Reset();
			if (!bMoved && bBestGood && bCover)
			{
				// room to shuffle across the enemy's line of fire without stepping back into the others'
				const FVector2D Side = FVector2D(-(Tp - P2).Y, (Tp - P2).X).GetSafeNormal() * 250.f;
				bPostShuffle = true;
				for (const FVector2D& Q : { P2 + Side, P2 - Side })
				{
					const FSpot S = Room(this, P2, Q) ? Look(Q) : FSpot();
					bPostShuffle &= S.bTarget && S.Others <= 0.f;
				}
			}
		}
	}
}

void ARobotAIController::ApplyTactics(FVector2D& Mv, const FVector2D& To, bool bTravelling, bool bRouted, float Dt)
{
	ARobotPawn* R = Robot();
	if (!R || R->IsImmobile() || bFlee || Tactic == TEXT("heal") || !TricksLive()) return;
	const FVector2D P2 = V2(R->GetActorLocation());
	const double Now = GetWorld()->GetTimeSeconds();
	if (bDodging)
	{
		// Change sides at uneven moments. A rocket or a shell seen coming was led for the way this robot was going:
		// turn the other way at once, and keep to it long enough for the round to pass.
		JinkT -= Dt;
		const bool bWarned = R->bIncomingTraced && R->IncomingAt > JinkedAt && Now - R->IncomingAt < 1.;
		if (bWarned || JinkT <= 0.f)
		{
			JinkDir = -JinkDir; JinkedAt = Now;
			JinkT = bWarned ? FMath::FRandRange(1.2f, 1.9f) : FMath::FRandRange(0.7f, 1.7f);
		}
	}
	if (bTravelling)
	{
		// Walking somewhere: out of a teammate's fire on the way, and a weave when shot at, where there is room for it.
		// On a checked route the weave is narrower: the route runs close to walls.
		Mv += LaneStep * 0.8f;
		if (bDodging && !Mv.IsNearlyZero() && bJinkRoom[JinkDir > 0.f ? 0 : 1])
			Mv += FVector2D(-Mv.Y, Mv.X).GetSafeNormal() * (JinkDir * (bRouted ? 0.4f : 0.6f) * float(Mv.Size()));
		return;
	}
	const FVector2D Side(-To.Y, To.X);
	if (Post.IsSet())
	{
		const FVector2D G = Post.GetValue() - P2;
		if (G.Size() > 150.f) Mv = G.GetSafeNormal() * 1.2f;
		else Mv = bDodging && bPostShuffle ? Side * (JinkDir * 0.8f) : FVector2D::ZeroVector;
	}
	else if (const ARobotPawn* Front = HoldBehind.Get(); Front && LaneBlockedT < 4.f)
	{
		// behind a teammate in a narrow place: keep a gap instead of pushing into its back
		const FVector2D Off = P2 - V2(Front->GetActorLocation());
		Mv = Off.Size() < 900.f ? Off.GetSafeNormal() * 0.8f : FVector2D::ZeroVector;
	}
	else if (bDodging && Tactic != TEXT("flank"))
	{
		// across the line of fire, at least as much sideways as towards or away
		Mv = To * FMath::Clamp(float(Mv | To), -0.9f, 0.9f) + Side * (JinkDir * FMath::Max(0.9f, FMath::Abs(float(Mv | Side))));
	}
	Mv += LaneStep + FlamePush * (Leash.IsSet() ? 0.5f : 1.f);
	if (Leash.IsSet())
	{
		// holding a place (a beacon): none of the above takes the robot out of its circle
		const FVector2D Off = P2 - Leash.GetValue();
		const float Od = float(Off.Size()), Soft = LeashR * 0.7f;
		if (Od > Soft) Mv -= Off.GetSafeNormal() * (FMath::Clamp((Od - Soft) / FMath::Max(100.f, LeashR - Soft), 0.f, 2.f) * 1.6f);
	}
}
