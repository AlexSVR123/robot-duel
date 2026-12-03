#include "RobotGait.h"

namespace
{
	FVector2D Turned(const FVector2D& V, float Yaw)
	{
		const float C = FMath::Cos(Yaw), S = FMath::Sin(Yaw);
		return FVector2D(V.X * C - V.Y * S, V.X * S + V.Y * C);
	}
	float Ease(float T) { T = FMath::Clamp(T, 0.f, 1.f); return T * T * (3.f - 2.f * T); }
	float Step01(float E0, float E1, float X) { return Ease((X - E0) / (E1 - E0)); }
	/** The share of a gap closed in Dt by something that closes it in about Sec. */
	float Blend(float Dt, float Sec) { return Dt > 0.f ? 1.f - FMath::Exp(-Dt / Sec) : 0.f; }
	float AngLerp(float A, float B, float T) { return A + FMath::UnwindRadians(B - A) * T; }

	/** Speeds (cm/s) at which a standing robot starts to step and a walking one stops. */
	constexpr float GoSpeed = 28.f, StopSpeed = 12.f;
	/** A planted foot begins to slip back this much of the cycle before it lifts. */
	constexpr float PushSpan = 0.14f;
}

const FRobotFootingDef& FRobotFootingDef::Of(ERobotFooting Footing)
{
	//                                  skid  push  twist  sec    print
	static const FRobotFootingDef Firm{ 0.f,  0.f,  0.f,   0.10f, false }; // asphalt, concrete, brick, rock, metal, wood: it holds
	static const FRobotFootingDef Turf{ 2.5f, 2.5f, 0.12f, 0.07f, true };  // grass and firm earth: the sod shears a little
	static const FRobotFootingDef Mud{  9.f,  8.f,  0.35f, 0.11f, true };  // wet earth: it smears both ways
	static const FRobotFootingDef Sand{ 4.f,  7.f,  0.30f, 0.08f, true };  // it stops a landing foot and gives way under a pushing one
	static const FRobotFootingDef Snow{ 8.f,  6.f,  0.30f, 0.10f, true };  // it packs as the foot slides on
	static const FRobotFootingDef Ice{  14.f, 9.f,  0.50f, 0.16f, false }; // nothing to bite into
	switch (Footing)
	{
	case ERobotFooting::Turf: return Turf;
	case ERobotFooting::Mud: return Mud;
	case ERobotFooting::Sand: return Sand;
	case ERobotFooting::Snow: return Snow;
	case ERobotFooting::Ice: return Ice;
	default: return Firm;
	}
}

const TCHAR* FRobotFootingDef::Name(ERobotFooting Footing)
{
	switch (Footing)
	{
	case ERobotFooting::Turf: return TEXT("turf");
	case ERobotFooting::Mud: return TEXT("mud");
	case ERobotFooting::Sand: return TEXT("sand");
	case ERobotFooting::Snow: return TEXT("snow");
	case ERobotFooting::Ice: return TEXT("ice");
	default: return TEXT("firm");
	}
}

float FRobotGait::HalfStride(float HipCm, float SpeedCmS) { return HipCm * 0.33f * FMath::Clamp(SpeedCmS / 700.f, 0.35f, 1.f); }

float FRobotGait::SwingMaxSec(float HipCm) { return 0.30f * FMath::Sqrt(FMath::Max(HipCm, 20.f) / 100.f); }

void FRobotGait::Setup(float InHipCm, float InToeCm, float InHeelCm, float InSlipK)
{
	NumFeet = 0;
	HipCm = FMath::Max(InHipCm, 10.f);
	ToeCm = FMath::Max(InToeCm, 1.f);
	HeelCm = FMath::Max(InHeelCm, 1.f);
	SlipK = InSlipK;
	BodyCm = HipCm;
	bInit = false;
}

void FRobotGait::AddFoot(const FVector2D& RestCm, int32 Group)
{
	if (NumFeet >= MaxFeet) return;
	FRobotGaitFoot& F = Feet[NumFeet++];
	F = FRobotGaitFoot();
	F.Rest = RestCm;
	F.Group = Group ? 1 : 0;
}

void FRobotGait::Stand(const FInput& In, const FRobotGaitGround& Ground)
{
	const FVector2D H2(In.Hull.X, In.Hull.Y);
	const FVector2D Fwd = Turned(FVector2D(1.f, 0.f), In.Yaw);
	for (int32 I = 0; I < NumFeet; ++I)
	{
		FRobotGaitFoot& F = Feet[I];
		const FVector2D Rest = F.Rest;
		const int32 Group = F.Group;
		F = FRobotGaitFoot();
		F.Rest = Rest; F.Group = Group;
		F.Hip = F.Pos = H2 + Turned(Rest, In.Yaw);
		F.Yaw = In.Yaw;
		F.Dir = Fwd;
		if (In.bHang) { F.bDown = false; F.bHang = true; F.Z = In.Hull.Z; }
		else { F.Z = Ground.Height(F.Pos); F.Footing = Ground.Footing(F.Pos); }
	}
	PrevHull = StepHull = In.Hull; PrevYaw = StepYaw = In.Yaw;
	Speed = Accel = Weight = StepsPerSec = 0.f;
	Duty = 1.f; Idle = 0.f; Settle = INDEX_NONE; bGo = false;
	BodyCm = HipCm;
}

void FRobotGait::LiftFoot(int32 I, bool bStride)
{
	FRobotGaitFoot& F = Feet[I];
	FRobotGaitEvent E;
	E.Kind = FRobotGaitEvent::Lift; E.Foot = I;
	E.Pos = F.Pos - F.Pushed; E.Z = F.Z; E.Yaw = F.Yaw; E.Footing = F.Footing;
	E.Skid = F.Skidded; E.Push = F.Pushed; E.Twist = F.Twisted; E.bStride = bStride;
	Emit(E);
	F.bDown = false;
	F.From = F.Pos; F.FromZ = F.Z; F.FromYaw = F.Yaw;
	F.Swing = 0.f;
	F.LiftCm = HipCm * 0.16f * FMath::Clamp(Speed / 400.f, 0.4f, 1.f);
	F.SkidLeft = FVector2D::ZeroVector;
}

void FRobotGait::LandFoot(int32 I, const FVector2D& At, float Yaw, const FRobotGaitGround& Ground, bool bStride)
{
	FRobotGaitFoot& F = Feet[I];
	F.bDown = true; F.bFree = false; F.bHang = false;
	F.Pos = At; F.Z = Ground.Height(At); F.Yaw = Yaw; F.Pitch = 0.f; F.Swing = 0.f;
	F.Footing = Ground.Footing(At);
	F.Skidded = F.Pushed = FVector2D::ZeroVector;
	F.PushPlan = F.PushDone = F.Twisted = 0.f;
	// it comes down still moving a little over ground that will not hold it at once: harder when the robot is braking
	const FRobotFootingDef& Def = FRobotFootingDef::Of(F.Footing);
	const float Skid = bStride ? Def.SkidCm * SlipK * FMath::Clamp(F.Speed / 500.f, 0.2f, 1.4f) * FMath::Clamp(F.Speed / 60.f, 0.f, 1.f) * (1.f + 0.7f * FMath::Clamp(-Accel / 900.f, 0.f, 1.f)) : 0.f;
	F.SkidLeft = F.Dir * Skid;
	FRobotGaitEvent E;
	E.Kind = FRobotGaitEvent::Land; E.Foot = I;
	E.Pos = At; E.Z = F.Z; E.Yaw = Yaw; E.Footing = F.Footing; E.Skid = F.SkidLeft; E.bStride = bStride;
	Emit(E);
}

void FRobotGait::Update(const FInput& In, const FRobotGaitGround& Ground)
{
	NumEvents = 0;
	if (NumFeet == 0) return;
	if (!bInit) { Stand(In, Ground); bInit = true; return; }
	const FVector Move = In.Hull - PrevHull;
	const float Turn = FMath::UnwindRadians(In.Yaw - PrevYaw);
	float Far = 0.f;
	for (int32 I = 0; I < NumFeet; ++I) Far = FMath::Max(Far, float(Feet[I].Rest.Size()));
	const float Travel = float(Move.Size2D()) + FMath::Abs(Turn) * Far;
	// set down somewhere else (a respawn, a refit, a correction across the map): it stands there, it did not walk there
	if (Travel > HipCm * 2.5f) { Stand(In, Ground); return; }
	if (In.Dt <= 0.f && Travel < 0.01f) return;
	// a long frame or a dash is walked in pieces, so that no part of a step is passed over
	const int32 N = FMath::Clamp(FMath::CeilToInt(Travel / (0.5f * HalfStride(HipCm, Speed))), 1, 8);
	for (int32 K = 1; K <= N; ++K)
	{
		const float T = float(K) / float(N);
		Advance(PrevHull + Move * T, PrevYaw + Turn * T, In.Dt / float(N), In, Ground, 0);
	}
	PrevHull = In.Hull; PrevYaw = In.Yaw;
}

void FRobotGait::Advance(const FVector& Hull, float Yaw, float Dt, const FInput& In, const FRobotGaitGround& Ground, int32 Depth)
{
	// A foot leaves the ground and meets it at a point of the cycle, not at the frame that happens to follow it:
	// a piece that runs past such a point is taken again in two, up to the point and on from it. Otherwise every
	// step would come out a little different with the frame rate, and the body would bob unevenly.
	const FRobotGait Before = *this;
	Step(Hull, Yaw, Dt, In, Ground);
	if (Cut <= 0.f || Depth >= 3) return;
	const float K = Cut;
	*this = Before;
	Step(StepHull + (Hull - StepHull) * K, StepYaw + FMath::UnwindRadians(Yaw - StepYaw) * K, Dt * K, In, Ground);
	Advance(Hull, Yaw, Dt * (1.f - K), In, Ground, Depth + 1);
}

void FRobotGait::Step(const FVector& Hull, float Yaw, float Dt, const FInput& In, const FRobotGaitGround& Ground)
{
	const FVector2D H2(Hull.X, Hull.Y);
	const float TurnNow = FMath::UnwindRadians(Yaw - StepYaw);
	StepYaw = Yaw; StepHull = Hull; Cut = 0.f;

	// ---- the hips: where each is now, which way it travels and how fast
	float Dmax = 0.f;
	for (int32 I = 0; I < NumFeet; ++I)
	{
		FRobotGaitFoot& F = Feet[I];
		const FVector2D Was = F.Hip;
		F.Hip = H2 + Turned(F.Rest, Yaw);
		const FVector2D D = F.Hip - Was;
		const float L = float(D.Size());
		Dmax = FMath::Max(Dmax, L);
		if (Dt > 0.f) F.Speed += (L / Dt - F.Speed) * Blend(Dt, 0.06f);
		if (L > 0.02f)
		{
			const FVector2D To = D / L;
			const FVector2D Mix = F.Dir + (To - F.Dir) * Blend(Dt > 0.f ? Dt : 0.016f, 0.04f);
			F.Dir = Mix.SizeSquared() > 1e-4f ? Mix.GetSafeNormal() : To;
		}
	}
	if (Dt > 0.f)
	{
		const float Was = Speed;
		Speed += (Dmax / Dt - Speed) * Blend(Dt, 0.06f);
		Accel += ((Speed - Was) / Dt - Accel) * Blend(Dt, 0.12f);
	}

	// ---- in the air, or a wreck: the legs hang under the hips and go where the hull goes
	if (In.bHang)
	{
		const float K = Blend(Dt, 0.07f);
		for (int32 I = 0; I < NumFeet; ++I)
		{
			FRobotGaitFoot& F = Feet[I];
			if (F.bDown) LiftFoot(I, false);
			F.bHang = true; F.bFree = false;
			F.Pos += (F.Hip - F.Pos) * K;
			F.Z += (Hull.Z - F.Z) * K;
			F.Yaw = AngLerp(F.Yaw, Yaw, K);
			F.Pitch *= 1.f - K;
		}
		bGo = false; Settle = INDEX_NONE; Idle = 0.f; StepsPerSec = 0.f;
		Weight += (0.f - Weight) * Blend(Dt, 0.2f);
		Body(Hull, Dt);
		return;
	}
	for (int32 I = 0; I < NumFeet; ++I) if (Feet[I].bHang) LandFoot(I, Feet[I].Pos, Yaw, Ground, false);

	// ---- walking or standing
	const float Aref = HalfStride(HipCm, Speed);
	const float SwingMax = SwingMaxSec(HipCm);
	const bool bWasGo = bGo;
	bGo = In.bWalk && Speed > (bGo ? StopSpeed : GoSpeed);
	Weight += ((bGo ? 1.f : 0.f) - Weight) * Blend(Dt, bGo ? 0.1f : 0.2f);
	bool bAnyUp = false;
	for (int32 I = 0; I < NumFeet; ++I) if (!Feet[I].bDown && !Feet[I].bFree) bAnyUp = true;
	// At a crawl a foot does not hang in the air for the whole of a slow half cycle: it steps in its own time at the
	// end of it, and both feet are down for the rest. (Held while a foot is up: its swing is measured against it.)
	if (!bAnyUp) Duty = bGo ? FMath::Clamp(SwingMax * Speed / (2.f * Aref), 0.55f, 1.f) : 1.f;
	StepsPerSec = bGo ? Speed / (2.f * Aref) : 0.f;
	SwingSec = bGo ? FMath::Min(2.f * Duty * Aref / FMath::Max(Speed, 1.f), SwingMax * 1.5f) : SwingMax * 0.8f;

	auto Behind = [this](int32 G)
	{
		float B = -1e9f;
		for (int32 I = 0; I < NumFeet; ++I) if (Feet[I].Group == G) B = FMath::Max(B, float(FVector2D::DotProduct(Feet[I].Hip - Feet[I].Pos, Feet[I].Dir)));
		return B;
	};
	if (bGo)
	{
		Idle = 0.f; Settle = INDEX_NONE;
		// setting off: the feet left furthest behind go first, and at once
		if (!bWasGo && !bAnyUp) Phase = LandPhase(Behind(1) > Behind(0) ? 1 : 0) - 0.5f * Duty;
	}
	else if (!bAnyUp)
	{
		// standing: after a moment, a foot left far from its hip (or pointing somewhere else) steps to stand square
		Idle += Dt;
		if (In.bWalk && Idle > 0.3f)
		{
			int32 Best = INDEX_NONE;
			float Need = 1.f;
			for (int32 I = 0; I < NumFeet; ++I)
			{
				const FRobotGaitFoot& F = Feet[I];
				if (!F.bDown) continue;
				const float Nd = FMath::Max(float((F.Pos - F.Hip).Size()) / (0.11f * HipCm), FMath::Abs(FMath::UnwindRadians(Yaw - F.Yaw)) / 0.35f);
				if (Nd > Need) { Need = Nd; Best = F.Group; }
			}
			if (Best != INDEX_NONE) { Settle = Best; Phase = LandPhase(Best) - 0.5f; }
		}
	}

	// ---- the cycle moves on with the ground covered; a foot that is up comes down in good time whatever the pace
	const float Win = 0.5f * Duty;
	float Dp = 0.f;
	if (bGo)
	{
		Dp = Dmax / (4.f * Aref);
		if (bAnyUp) Dp = FMath::Max(Dp, Dt * Win / (SwingMax * 1.5f));
	}
	else if (bAnyUp || Settle != INDEX_NONE) Dp = FMath::Max(Dmax / (4.f * Aref), Dt * Win / (SwingMax * 0.8f));
	if (bAnyUp)
		for (int32 I = 0; I < NumFeet; ++I)
			if (Feet[I].bDown && (Feet[I].Pos - Feet[I].Hip).SizeSquared() > FMath::Square(0.52f * HipCm)) Dp = FMath::Max(Dp, Dt * Win / 0.10f); // the standing leg is running out of reach: hurry
	Dp = FMath::Min(Dp, 0.24f);
	const float Old = Phase;
	float New = Old + Dp;
	for (int32 G = 0; G < 2; ++G)
		for (const float At : { LandPhase(G) - Win, LandPhase(G) })
			if (Old < At && New > At + 0.004f && (Cut <= 0.f || (At - Old) / Dp < Cut)) Cut = (At - Old) / Dp;
	bool bLanded = false;
	for (int32 G = 0; G < 2; ++G)
	{
		const float W = LandPhase(G);
		if (Old < W && New >= W) { bLanded = true; if (!bGo) New = W; } // not walking: the cycle rests where that step ended
	}
	for (int32 I = 0; I < NumFeet; ++I)
	{
		FRobotGaitFoot& F = Feet[I];
		if (F.bFree) continue;
		const float W = LandPhase(F.Group), Start = W - Win;
		const bool bCrossed = Old < W && New >= W;
		if (!F.bDown)
		{
			if (bCrossed) { F.Swing = 1.f; LandFoot(I, Aim(F, Aref, SwingMax, Win), Yaw, Ground, true); }
			else { F.Swing = FMath::Max(F.Swing, FMath::Clamp((New - Start) / Win, 0.f, 1.f)); Carry(F, Aref, SwingMax, Win, Yaw, Ground); }
		}
		else if (!bCrossed && Old < W && New >= Start && (bGo || Settle == F.Group))
		{
			const float S0 = FMath::Clamp((New - Start) / Win, 0.f, 1.f);
			if (S0 > 0.5f) continue; // too late in its turn for a whole step: it waits for the next
			LiftFoot(I, true);
			F.Swing = F.Swing0 = S0;
			Carry(F, Aref, SwingMax, Win, Yaw, Ground);
		}
	}
	Phase = New >= 1.f ? New - 1.f : New;
	if (bLanded && !bGo) { Settle = INDEX_NONE; Idle = 0.15f; }

	// ---- feet on the ground: held where they are, but for what the ground gives
	for (int32 I = 0; I < NumFeet; ++I)
	{
		FRobotGaitFoot& F = Feet[I];
		if (!F.bDown) continue;
		const FRobotFootingDef& Def = FRobotFootingDef::Of(F.Footing);
		bool bMoved = false;
		if (!F.SkidLeft.IsZero())
		{
			FVector2D S = F.SkidLeft * Blend(Dt, Def.SkidSec);
			if (F.SkidLeft.SizeSquared() < 0.01f) S = F.SkidLeft;
			F.Pos += S; F.Skidded += S; F.SkidLeft -= S; bMoved = true;
		}
		if (Def.PushCm > 0.f && bGo)
		{
			// the last part of its stance: the leg drives the robot on and the foot slips back, harder when speeding up
			const float Gap = FMath::Frac(LandPhase(F.Group) - Win - Phase + 2.f);
			const float Q = 1.f - FMath::Clamp(Gap / PushSpan, 0.f, 1.f);
			if (Q > 0.f)
			{
				F.PushPlan = FMath::Max(F.PushPlan, Def.PushCm * SlipK * FMath::Clamp(F.Speed / 400.f, 0.35f, 1.2f) * (1.f + 0.8f * FMath::Clamp(Accel / 900.f, 0.f, 1.f)));
				const float Want = F.PushPlan * Q * Q;
				if (Want > F.PushDone)
				{
					const FVector2D S = F.Dir * -(Want - F.PushDone);
					F.Pos += S; F.Pushed += S; F.PushDone = Want; bMoved = true;
				}
			}
		}
		if (Def.Twist > 0.f && TurnNow != 0.f)
		{
			// it follows the hull round less and less: the ground piles up against it
			const float T = TurnNow * Def.Twist * (1.f - FMath::Clamp(FMath::Abs(F.Twisted) / 0.5f, 0.f, 1.f));
			F.Yaw += T; F.Twisted += T;
		}
		if (bMoved) F.Z = Ground.Height(F.Pos);
	}

	// ---- a foot the hull has outrun is not dragged: it steps at once, out of turn
	const float FreeSec = SwingMax * 0.4f;
	for (int32 I = 0; I < NumFeet; ++I)
	{
		FRobotGaitFoot& F = Feet[I];
		if (F.bDown && (F.Pos - F.Hip).SizeSquared() > FMath::Square(ReachMaxCm()))
		{
			LiftFoot(I, true);
			F.bFree = true; F.Swing0 = 0.f;
			F.LiftCm = HipCm * 0.08f;
		}
		if (!F.bFree) continue;
		F.Swing = FMath::Min(1.f, F.Swing + Dt / FreeSec);
		const FVector2D Target = F.Hip + F.Dir * (F.Speed * (1.f - F.Swing) * FreeSec + 0.6f * HalfStride(HipCm, F.Speed) * FMath::Clamp(F.Speed / 30.f, 0.f, 1.f));
		if (F.Swing >= 1.f) LandFoot(I, Target, Yaw, Ground, true);
		else Pose(F, Target, Yaw, Ground);
	}

	Body(Hull, Dt);
}

FVector2D FRobotGait::Aim(const FRobotGaitFoot& F, float Aref, float SwingMax, float Win) const
{
	// where its hip will be when it lands, and from there half a stance ahead, so that the stance is centred under
	// the hip. A hip that covers less ground than the fastest (the inside of a turn) takes a shorter step.
	const float Share = FMath::Clamp(F.Speed / FMath::Max(Speed, 30.f), 0.f, 1.f);
	const float Coming = FMath::Min((1.f - F.Swing) * Win * 4.f * Aref * Share, F.Speed * SwingMax * 1.5f);
	return F.Hip + F.Dir * (Coming + (2.f - Duty) * Aref * Share);
}

void FRobotGait::Carry(FRobotGaitFoot& F, float Aref, float SwingMax, float Win, float Yaw, const FRobotGaitGround& Ground)
{
	F.LiftCm = FMath::Max(F.LiftCm, HipCm * 0.16f * FMath::Clamp(Speed / 400.f, 0.4f, 1.f));
	Pose(F, Aim(F, Aref, SwingMax, Win), Yaw, Ground);
}

void FRobotGait::Pose(FRobotGaitFoot& F, const FVector2D& Target, float Yaw, const FRobotGaitGround& Ground)
{
	const float U = F.Swing0 < 1.f ? FMath::Clamp((F.Swing - F.Swing0) / (1.f - F.Swing0), 0.f, 1.f) : 1.f;
	const float E = Ease(U);
	F.Pos = F.From + (Target - F.From) * E;
	const float Up = FMath::Sin(PI * FMath::Pow(U, 0.8f)) * F.LiftCm;
	F.Z = F.FromZ + (Ground.Height(Target) - F.FromZ) * E + Up;
	F.Yaw = AngLerp(F.FromYaw, Yaw, E);
	// the heel leaves first and the toes hang; before it lands the toes come up and the heel leads. Never more than
	// the height in hand allows: the sole does not dip under the ground.
	const float Down = FMath::Min(0.26f, 0.85f * FMath::Asin(FMath::Clamp(Up / ToeCm, 0.f, 0.9f))) * (1.f - Step01(0.15f, 0.6f, U));
	const float Rise = FMath::Min(0.14f, 0.85f * FMath::Asin(FMath::Clamp(Up / HeelCm, 0.f, 0.9f))) * Step01(0.55f, 0.85f, U);
	F.Pitch = Rise - Down;
}

void FRobotGait::Body(const FVector& Hull, float Dt)
{
	// Stiff legs: the hips can be no higher than any leg reaches up from its foot. (A leg that reaches higher than
	// the hips, a lifted one or a short-striding one, runs up into its socket.)
	float Low = 1e9f;
	for (int32 I = 0; I < NumFeet; ++I)
	{
		const FRobotGaitFoot& F = Feet[I];
		const float R = FMath::Min(float((F.Pos - F.Hip).Size()), 0.95f * HipCm);
		Low = FMath::Min(Low, F.Z - float(Hull.Z) + FMath::Sqrt(HipCm * HipCm - R * R));
	}
	Low = FMath::Clamp(Low, 0.55f * HipCm, 1.1f * HipCm);
	BodyCm += (Low - BodyCm) * Blend(Dt, 0.035f);
	BodyCm = FMath::Min(BodyCm, Low + 2.5f);
}
