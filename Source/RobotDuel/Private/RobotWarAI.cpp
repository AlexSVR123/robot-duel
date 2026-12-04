#include "RobotWarAI.h"

#include "RobotWar.h"
#include "RobotTeamBrain.h"
#include "RobotArena.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotDuelData.h"
#include "Engine/World.h"

namespace
{
	FVector2D V2(const FVector& V) { return FVector2D(V.X, V.Y); }
	float DistM(const ARobotPawn* A, const ARobotPawn* B) { return FVector::Dist(A->GetActorLocation(), B->GetActorLocation()) / RD_M; }
	float DistM(const ARobotPawn* A, const FVector2D& B) { return FVector2D::Distance(V2(A->GetActorLocation()), B) / RD_M; }
}

void ARobotWarAI::Aim(ARobotPawn* NewTarget)
{
	Target = NewTarget;
	if (ARobotPawn* R = Robot()) R->Enemy = NewTarget;
}

void ARobotWarAI::Tick(float Dt)
{
	ARobotWar* W = ARobotWar::Find(this);
	ARobotPawn* R = Robot();
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	const bool bFight = C && C->bFighting && W && !W->bOver;
	if (W && R)
	{
		ThinkT -= Dt;
		if (ThinkT <= 0.f)
		{
			// how often this level decides about the map (FAIDef goalThink): 0.5 s, a Rookie less often
			ThinkT = ThinkDt = GoalThinkOf(L);
			if (!R->IsOut() && bFight) { if (bMerc) ThinkMerc(W); else Think(W); }
		}
		if (!bMerc)
		{
			if (Mode == EWarAIMode::Fight || R->IsOut()) Goal.Reset(); else Goal = Dest;
			bFlee = Mode == EWarAIMode::Retreat;
		}
	}
	Super::Tick(Dt);
	// the robot's own follow camera turns with its torso (seen when watching AI vs AI)
	if (R && bDriveCamera && !R->IsOut())
		SetControlRotation(FMath::RInterpTo(GetControlRotation(), FRotator(-12.f, FMath::RadiansToDegrees(R->TorsoYaw), 0.f), Dt, 3.f));
	// arrived inside a shop dome: buy what the plan says
	if (W && R && !bMerc && bFight && Mode == EWarAIMode::Shop && R->bSafe && W->EconomyIndex(R) != INDEX_NONE)
	{
		Mode = EWarAIMode::Farm;
		Dest.Reset();
		W->AiShop(W->EconomyIndex(R));
	}
}

void ARobotWarAI::Think(ARobotWar* W)
{
	ARobotPawn* R = Robot();
	if (!R) return;
	ARobotPawn* Boss = W->Commander(1 - Team);
	ARobotPawn* Near = W->NearestHostile(R, 60.f);
	ARobotPawn* Tg = Near && (!Boss || Boss->IsOut() || DistM(Near, R) + 12.f < DistM(Boss, R)) ? Near : Boss;
	const FSquadOrder Sq = W->SquadOrder(R);
	bool bInSquad = Sq.Goal.IsSet() || Sq.T.IsValid();
	if (Sq.T.IsValid()) Tg = Sq.T.Get(); // in a squad: shoot what the group shoots
	else if (const FRobotTeamBrain* Brain = FRobotTeamBrain::Peek(this, Team))
	{
		// otherwise the enemy the whole side is shooting, when the team has it in sight and it is within reach;
		// something on top of this robot still comes first
		const FRobotTeamOrder* Ord = Brain->Order(R);
		ARobotPawn* Focus = Ord ? Ord->Focus.Get() : nullptr;
		FVector Seen3;
		if (Focus && !Focus->IsOut() && !Focus->bSafe && Brain->Known(Focus, Seen3, 4.f) && DistM(R, V2(Seen3)) < 70.f
			&& !(Near && Near != Focus && DistM(Near, R) < 16.f)) Tg = Focus;
	}
	const bool bWasHolding = bHolding;
	bHolding = false; Leash.Reset();
	Aim(Tg);
	InWave = bInSquad ? Sq.Wave : 0.f;

	const int32 Buyer = W->EconomyIndex(R);
	if (Buyer == INDEX_NONE) return;
	FWarSide& P = W->Economy(Buyer);
	const float D = Tg ? DistM(R, Tg) : 1e9f;
	const float Hp = R->Health01();
	int32 NxCost = 0;
	const FWarItem* Nx = W->NextBuy(Buyer, &NxCost);
	const int32 Fix = W->RepairCost(R);
	float Sd = 0.f;
	const FVector2D Shop = W->NearestShop(R, Sd);
	const EWarAIMode Prev = Mode;
	const bool bTgUp = Tg && !Tg->IsOut();
	// A starter with only its salvage gun should fund its first real loadout,
	// rather than chase a distant opponent out into low-income terrain.
	const bool bNeedIncome = Nx && P.Credits < NxCost && R->Weapons.Num() < 2 && W->RateOf(R) < 5.f && D > 24.f;
	if(bNeedIncome){bInSquad=false;InWave=0.f;}

	// spending: losing saves up for a hired robot, ahead buys a partner when one beats our own robot.
	// Never hoard: a goal more than ~25 s of income away is dropped for upgrades now.
	const bool bLosing = W->Behind(Team);
	const bool bLate = bLosing && (W->Sides[1 - Team].Kills >= W->KillTarget() - 2 || W->TimeLimit() - W->T < 120.f);
	const bool bFusionGoal = P.Plan.ContainsByPredicate([](const FWarItem& It) { return It.T == EWarItem::Fuse; });
	const bool bRich = !Nx || P.Credits > 2500.f + (bFusionGoal ? NxCost : 0);
	TOptional<int32> Save;
	if (Buyer < 2 && !W->HasFixedTeams() && (!bFusionGoal || bLate || bRich)) Save = bLosing ? W->MercGoal(Team) : W->PartnerGoal(Team, bRich);
	if (Save.IsSet() && P.Credits < Save.GetValue() && (bLate || (Save.GetValue() - P.Credits) / FMath::Max(1.f, P.Rate) > 25.f)) Save.Reset();
	if (Buyer < 2 && !W->HasFixedTeams() && !Save.IsSet() && (bLate || bRich || (!bFusionGoal && bLosing && P.Credits >= 900.f))) Save = W->HireNowCost(Team);
	if (Save.IsSet() && P.Credits >= Save.GetValue() && W->HangarOpen() && !(bTgUp && D < 25.f)) { Mode = EWarAIMode::Base; Dest = W->Bases[Team]; return; }

	// badly hurt and losing the fight: go home and repair for free rather than give the enemy a kill
	{
		const float Bd = DistM(R, W->Bases[Team]);
		const bool bHot = bTgUp && D < 60.f && W->RobotPower(Tg) > W->RobotPower(R) * 0.8f;
		const float Core = R->Torso().Hp / R->Torso().MaxHp, Low = FMath::Min(Hp, Core + 0.1f);
		if (Mode == EWarAIMode::Retreat && (Hp < 0.85f || Core < 0.85f)) { Dest = W->Bases[Team]; return; }
		if (Low < 0.4f && (bHot || Low < 0.25f) && (Bd < Sd || !Fix || P.Credits < Fix)) { Mode = EWarAIMode::Retreat; Dest = W->Bases[Team]; return; }
	}
	const bool bWave = InWave > 0.f && bTgUp && D < 60.f; // in a group attack with the enemy close: stay with the group
	const bool bWantShop = W->T > P.ShopCd && ((!Save.IsSet() && (!bWave || Sd < 30.f || W->T > P.ShopCd + 20.f) && Nx && P.Credits >= NxCost)
		|| (Hp < (bWave ? 0.3f : Save.IsSet() ? 0.35f : 0.55f) && Fix && P.Credits >= Fix));
	const bool bThreat = bTgUp && !Tg->bSafe && !bNeedIncome && (D < 34.f || (Seen > 0.3f && D < 60.f)) && !(Sq.Goal.IsSet() && D > 26.f);
	// Do not bank affordable upgrades forever merely because a distant enemy is visible.
	// Once a shop trip starts, finish it unless the fight becomes immediate.
	const bool bInvestNow = bWantShop && (Hp < 0.45f || Sd < 25.f
		|| (Prev == EWarAIMode::Shop && D > 14.f) || (W->T > P.ShopCd + 20.f && D > 18.f));
	if (bThreat && !bInvestNow && !W->IsSectorControl()) { Mode = EWarAIMode::Fight; return; }
	if (bWantShop) { Mode = EWarAIMode::Shop; Dest = Shop; return; }

	if(W->IsSectorControl())
	{
		Mode=EWarAIMode::Farm;DestT-=ThinkDt;
		if((Prev!=EWarAIMode::Farm && !bWasHolding) || !Dest.IsSet() || DestT<=0.f)
		{
			// On the way to a beacon: keep going to it. Choosing afresh every few seconds sent pilots back and
			// forth between two beacons without reaching either.
			const FVector2D Pick=W->ControlGoal(R);
			const FWarZone* Old=Dest.IsSet()?W->ZoneAt(FVector(Dest.GetValue(),0.f)):nullptr;
			const FWarZone* New=W->ZoneAt(FVector(Pick,0.f));
			const bool bEnRoute=Old && Old!=New && W->ZoneAt(R->GetActorLocation())!=Old && W->T-ZoneSince<25.f;
			if(!bEnRoute){if(Old!=New)ZoneSince=W->T;Dest=Pick;}
			DestT=FMath::FRandRange(5.f,8.f);
		}
		// On its beacon with an enemy close and in sight: fight for the ring, moving and using cover inside it,
		// instead of standing on one spot. Leaving the ring would give the beacon away.
		if(const FWarZone* Z=W->ZoneAt(FVector(Dest.GetValue(),0.f));Z && Z->HalfX<=0.f && W->ZoneAt(R->GetActorLocation())==Z
			&& bTgUp && !Tg->bSafe && D<45.f && Seen>.2f && !R->bSafe)
		{
			bHolding=true;Mode=EWarAIMode::Fight;
			Leash=ARobotArena::ToUE(Z->CX,Z->CZ);LeashR=FMath::Max(4.f,Z->R*.85f)*RD_M;
		}
		return;
	}
	// salvage that fits our robot
	{
		const float Reach = bInSquad ? (Sq.Goal.IsSet() ? 25.f : 12.f) : 60.f;
		const FWarLoot* Best = nullptr; float Bd = Reach;
		for (const FWarLoot& Q : W->Loot)
		{
			if (!Q.bAlive || !W->LootFits(R, Q)) continue;
			const float Dl = DistM(R, V2(Q.Pos));
			if (Dl < Bd) { Bd = Dl; Best = &Q; }
		}
		if (Best) { Mode = EWarAIMode::Loot; Dest = V2(Best->Pos); return; }
	}
	// supply drops: worth a trip from anywhere, unless the other side is much closer to it
	if (!(bInSquad && !Sq.Goal.IsSet()))
	{
		URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
		const FWarDropCrate* Best = nullptr; float Bd = 1e9f;
		for (const FWarDropCrate& Q : W->Drops)
		{
			const float Dd = DistM(R, Q.P);
			float Od = 1e9f;
			if (C) for (ARobotPawn* X : C->AllRobots()) if (X->Team != Team && !X->IsOut()) Od = FMath::Min(Od, DistM(X, Q.P));
			if ((Dd < 30.f || Dd < Od + 25.f) && Dd < Bd) { Bd = Dd; Best = &Q; }
		}
		if (Best) { Mode = EWarAIMode::Drop; Dest = Best->P; return; }
	}
	if (bInSquad)
	{
		if (!Sq.Goal.IsSet()) { Mode = EWarAIMode::Fight; return; }
		Mode = EWarAIMode::Squad; Dest = Sq.Goal; return;
	}
	// farm the centre
	Mode = EWarAIMode::Farm;
	DestT -= ThinkDt;
	if (W->PointZones.Num())
	{
		// control points are far apart: pick one and stay on it a while, moving about inside it once there
		if (Prev != EWarAIMode::Farm || !Dest.IsSet() || DestT <= 0.f) { Dest = W->FarmPoint(4.f, 13.f, Team); DestT = FMath::FRandRange(30.f, 55.f); }
		else if (DistM(R, Dest.GetValue()) < 3.f)
			if (const FWarZone* Z = W->ZoneAt(FVector(Dest.GetValue(), 0.f)))
			{
				const float A = FMath::FRand() * 2.f * PI, Rr = FMath::Sqrt(FMath::FRand()) * Z->R * 0.7f;
				Dest = ARobotArena::ToUE(Z->CX + FMath::Cos(A) * Rr, Z->CZ + FMath::Sin(A) * Rr);
			}
	}
	else if (Prev != EWarAIMode::Farm || !Dest.IsSet() || DestT <= 0.f || DistM(R, Dest.GetValue()) < 3.f)
	{
		Dest = W->FarmPoint(4.f, 13.f, Team);
		DestT = FMath::FRandRange(6.f, 12.f);
	}
}

void ARobotWarAI::ThinkMerc(ARobotWar* W)
{
	ARobotPawn* R = Robot();
	if (!R) return;
	const float Hp = R->Health01();
	const float Core = R->Torso().Hp / R->Torso().MaxHp;
	// badly hurt: go home and get repaired, then rejoin
	if (bRetreat ? (Hp < 0.85f || Core < 0.85f) : FMath::Min(Hp, Core + 0.1f) < 0.35f)
	{
		bRetreat = true; bFlee = true; InWave = 0.f;
		Goal = W->Bases[Team];
		if (ARobotPawn* Tg = W->NearestHostile(R, 40.f)) Aim(Tg);
		return;
	}
	bRetreat = false; bFlee = false;
	if(W->IsSectorControl()){Aim(W->NearestHostile(R,100.f));HoldT-=ThinkDt;if(!Hold.IsSet()||HoldT<=0){Hold=W->ControlGoal(R);HoldT=6.f;}Goal=Hold;InWave=0;return;}
	const FSquadOrder O = W->SquadOrder(R);
	if (O.Goal.IsSet() || O.T.IsValid())
	{
		ARobotPawn* Tg = O.T.Get();
		if (!Tg) Tg = W->NearestHostile(R, 200.f);
		if (!Tg) Tg = W->Commander(1 - Team);
		Aim(Tg);
		Goal = O.Goal;
		InWave = O.Wave;
	}
	else if (ARobotPawn* Tg = W->NearestHostile(R, 70.f)) { Aim(Tg); Goal.Reset(); InWave = 0.f; }
	else
	{
		// nobody near: go and hold the centre
		Aim(W->Commander(1 - Team));
		InWave = 0.f;
		HoldT -= ThinkDt;
		if (!Hold.IsSet() || HoldT <= 0.f) { Hold = W->FarmPoint(3.f, 14.f, Team); HoldT = W->PointZones.Num() ? FMath::FRandRange(30.f, 55.f) : FMath::FRandRange(6.f, 12.f); }
		Goal = Hold;
	}
}
