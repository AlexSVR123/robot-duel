#include "RobotCoverPlan.h"

namespace
{
	/** A block's own axes in (x, z): X along (sin yaw, cos yaw), Y across it (RobotArenaLayout.h). */
	FVector2D CoverAxisX(float YawDeg)
	{
		const float Y = FMath::DegreesToRadians(YawDeg);
		return FVector2D(FMath::Sin(Y), FMath::Cos(Y));
	}
	FVector2D CoverAxisY(float YawDeg)
	{
		const float Y = FMath::DegreesToRadians(YawDeg);
		return FVector2D(FMath::Cos(Y), -FMath::Sin(Y));
	}
	/** Half the block's extent along the unit direction Dir. */
	float CoverExtent(const FRobotArenaLayout::FBlock& Block, const FVector2D& Dir)
	{
		return float(FMath::Abs(FVector2D::DotProduct(Dir, CoverAxisX(Block.YawDeg))) * Block.Half.X
			+ FMath::Abs(FVector2D::DotProduct(Dir, CoverAxisY(Block.YawDeg))) * Block.Half.Y);
	}
}

bool FRobotCoverRhythm::Update(const FInput& In, const FRules& Rules)
{
	QuietT = In.bHurt ? 0.f : QuietT + In.Dt;
	if (PushLeft > 0.f)
	{
		PushLeft = FMath::Max(0.f, PushLeft - In.Dt);
		Drop();
		return false;
	}
	if (QuietT >= Rules.Quiet)
	{
		// nobody has hurt anybody for a long time: go after the enemy for a while
		QuietT = 0.f;
		PushLeft = Rules.Push;
		Drop();
		return false;
	}
	if (Step == ERobotCoverStep::Off)
	{
		Step = ERobotCoverStep::Hide;
		StepT = 0.f;
	}
	StepT += In.Dt;
	InCover += In.Dt;
	if (Step == ERobotCoverStep::Hide)
	{
		if (In.bAtHide) AtHide += In.Dt;
		if (!In.bAtHide) StepT = 0.f; // the rest counts from arriving behind the block
		else if (StepT >= Rules.Rest && In.bReady && !In.bHot)
		{
			Step = ERobotCoverStep::Out;
			StepT = 0.f;
			Exposed = 0.f;
			HealthAtOut = In.Health;
			++Peeks;
		}
	}
	else
	{
		if (In.bSeen) Exposed += In.Dt;
		if (Exposed >= Rules.Exposure || HealthAtOut - In.Health >= Rules.Wound || In.bHot || StepT >= Rules.OutTimeout)
		{
			Step = ERobotCoverStep::Hide;
			StepT = 0.f;
		}
	}
	return true;
}

bool FRobotCoverPlan::Hidden(const TArray<FRobotArenaLayout::FBlock>& Solids, const FVector2D& Spot, const FRobotCoverBody& Body, const FVector2D& Enemy, float EnemyEye)
{
	const FVector2D Dir = (Spot - Enemy).GetSafeNormal();
	const FVector2D Across(-Dir.Y, Dir.X);
	const FVector From(Enemy.X, Enemy.Y, EnemyEye);
	const float T = Body.Top, W = Body.HalfW;
	// (sideways offset, height): the middle from knee to top, both sides from half height to top
	const FVector2D Points[] = {
		FVector2D(0.f, 1.f), FVector2D(0.f, .5f * T), FVector2D(0.f, .75f * T), FVector2D(0.f, T),
		FVector2D(-W, .5f * T), FVector2D(-W, .75f * T), FVector2D(-W, T),
		FVector2D(W, .5f * T), FVector2D(W, .75f * T), FVector2D(W, T) };
	for (const FVector2D& Pt : Points)
	{
		const FVector2D At = Spot + Across * Pt.X;
		if (!FRobotArenaLayout::SightBlocked(Solids, From, FVector(At.X, At.Y, Pt.Y))) return false;
	}
	return true;
}

bool FRobotCoverPlan::WalkClear(const TArray<FRobotArenaLayout::FBlock>& Solids, const FVector2D& From, const FVector2D& To, float Pad)
{
	const float Length = float(FVector2D::Distance(From, To));
	const int32 Steps = FMath::Max(1, FMath::CeilToInt(Length / 0.5f));
	for (int32 K = 0; K <= Steps; ++K)
		if (FRobotArenaLayout::NearBlock(Solids, FMath::Lerp(From, To, float(K) / float(Steps)), Pad)) return false;
	return true;
}

bool FRobotCoverPlan::Sees(const TArray<FRobotArenaLayout::FBlock>& Solids, const FVector2D& From, float EyeH, const FVector2D& To, float AtH)
{
	return !FRobotArenaLayout::SightBlocked(Solids, FVector(From.X, From.Y, EyeH), FVector(To.X, To.Y, AtH));
}

TOptional<FRobotCoverSpot> FRobotCoverPlan::Pick(const TArray<FRobotArenaLayout::FBlock>& Solids, const FRobotCoverAsk& Ask, const FVector2D& Me, const FRobotCoverBody& Body, const FVector2D& Enemy, const FRobotCoverBody& EnemyBody)
{
	TOptional<FRobotCoverSpot> Best;
	TArray<FVector2D> Tried; // the levels of a container stack share one centre
	const float Inside = Ask.Radius - Edge;
	auto IsClear = [&Solids, Inside](const FVector2D& P) { return P.Size() <= Inside && !FRobotArenaLayout::NearBlock(Solids, P, Clear); };
	for (const FRobotArenaLayout::FBlock& Block : Solids)
	{
		if (Block.Hi < 2.f) continue; // a low wall hides no robot
		if (Tried.ContainsByPredicate([&Block](const FVector2D& C) { return FVector2D::DistSquared(C, Block.C) < 0.01; })) continue;
		Tried.Add(Block.C);
		const FVector2D Away = (Block.C - Enemy).GetSafeNormal();
		if (Away.IsNearlyZero()) continue;
		const FVector2D Across(-Away.Y, Away.X);
		const float Deep = CoverExtent(Block, Away), Wide = CoverExtent(Block, Across);
		for (const float Back : { Clear + 0.3f, Clear + 1.8f })
			for (const float Lat : { -0.5f, 0.f, 0.5f })
			{
				const FVector2D Hide = Block.C + Away * (Deep + Back) + Across * (Lat * Wide);
				const float Walk = float(FVector2D::Distance(Hide, Me));
				const float Range = float(FVector2D::Distance(Hide, Enemy));
				if (Walk > Ask.Search || Range < Ask.MinRange || Range > Ask.MaxRange || !IsClear(Hide)) continue;
				if (!Hidden(Solids, Hide, Body, Enemy, EnemyBody.Eye)) continue;
				// the peek: the shortest step across the line to the enemy that brings its torso into sight
				const FVector2D Line = (Enemy - Hide).GetSafeNormal();
				const FVector2D Sideways(-Line.Y, Line.X);
				TOptional<FVector2D> Out;
				float Took = 0.f;
				for (float Stride = 2.f; Stride <= 7.f && !Out.IsSet(); Stride += 1.f)
					for (const float Sign : { 1.f, -1.f })
					{
						const FVector2D P = Hide + Sideways * (Stride * Sign);
						if (!IsClear(P) || FRobotArenaLayout::SightBlocked(Solids, FVector(Hide.X, Hide.Y, 1.f), FVector(P.X, P.Y, 1.f))) continue;
						if (Sees(Solids, P, Body.Eye, Enemy, EnemyBody.Eye)) { Out = P; Took = Stride; break; }
					}
				if (!Out.IsSet()) continue;
				const float Score = Walk + 0.5f * FMath::Abs(Range - Ask.WantRange) + 1.5f * Took;
				if (!Best.IsSet() || Score < Best->Score)
				{
					FRobotCoverSpot Spot;
					Spot.Hide = Hide;
					Spot.Peek = Out.GetValue();
					Spot.Score = Score;
					Best = Spot;
				}
			}
	}
	return Best;
}
