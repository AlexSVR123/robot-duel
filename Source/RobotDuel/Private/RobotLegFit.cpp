#include "RobotLegFit.h"
#include "RobotGait.h"

namespace
{
	/** A hull moved as ARobotPawn moves one: the same model RobotGaitTest.cpp drives the walk with. */
	struct FFitHull
	{
		float Top = 9.f, Acc = 14.f, TurnDeg = 105.f, Strafe = 0.45f, Grip = 7.f;
		FVector2D P = FVector2D::ZeroVector, V = FVector2D::ZeroVector;
		float Yaw = 0.f;
		void Move(float Thr, float Trn, float Str, float Dt)
		{
			Yaw = FMath::UnwindRadians(Yaw + Trn * TurnDeg * PI / 180.f * Dt);
			const FVector2D Fw(FMath::Cos(Yaw), FMath::Sin(Yaw)), Rt(-FMath::Sin(Yaw), FMath::Cos(Yaw));
			float Vf = float(FVector2D::DotProduct(V, Fw)), Vr = float(FVector2D::DotProduct(V, Rt));
			const float Tf = Thr * Top * (Thr < 0.f ? 0.55f : 1.f);
			const bool bBrake = FMath::Abs(Vf) > 0.5f && ((Tf - Vf) > 0.f) != (Vf > 0.f);
			const float A = Acc * (bBrake ? 1.6f : 1.f);
			Vf += FMath::Clamp(Tf - Vf, -A * Dt, A * Dt);
			if (Str != 0.f) Vr += FMath::Clamp(Str * Top * Strafe - Vr, -A * Dt, A * Dt); else Vr *= FMath::Exp(-Grip * Dt);
			V = Fw * Vf + Rt * Vr;
			P += V * (Dt * 100.f);
		}
	};

	typedef void (*FFitScript)(float T, float& Thr, float& Trn, float& Str, FFitHull& Hull);
	struct FFitMove { const TCHAR* Name; float Secs; FFitScript Script; };

	const FFitMove FitMoves[] = {
		{ TEXT("run, brake, stand"), 7.f, [](float T, float& Thr, float&, float&, FFitHull&) { Thr = T > 0.5f && T < 4.5f ? 1.f : 0.f; } },
		{ TEXT("turn on the spot"), 6.f, [](float T, float&, float& Trn, float&, FFitHull&) { Trn = T > 0.5f && T < 3.5f ? 1.f : T > 4.f && T < 5.f ? -0.3f : 0.f; } },
		{ TEXT("run and turn"), 7.f, [](float T, float& Thr, float& Trn, float&, FFitHull&) { Thr = T > 0.3f && T < 6.5f ? 1.f : 0.f; Trn = T > 2.f && T < 5.f ? 1.f : T > 5.5f && T < 6.5f ? -1.f : 0.f; } },
		{ TEXT("strafe and reverse"), 7.f, [](float T, float& Thr, float&, float& Str, FFitHull&) { Thr = T < 2.f ? 1.f : T < 4.f ? -1.f : T < 6.f ? 1.f : 0.f; Str = T > 1.f && T < 3.f ? 1.f : T > 3.f && T < 5.f ? -1.f : 0.f; } },
		{ TEXT("sidestep standing"), 5.f, [](float T, float&, float&, float& Str, FFitHull&) { Str = T < 2.f ? 1.f : T < 4.f ? -1.f : 0.f; } },
		{ TEXT("crawl"), 6.f, [](float T, float& Thr, float&, float&, FFitHull& H) { H.Top = 0.5f; Thr = T > 0.5f && T < 5.f ? 1.f : 0.f; } },
		{ TEXT("stop and go"), 6.f, [](float T, float& Thr, float&, float&, FFitHull&) { Thr = T < 5.f && FMath::Fmod(T, 0.6f) < 0.3f ? 1.f : 0.f; } },
		{ TEXT("dash"), 5.f, [](float T, float& Thr, float&, float&, FFitHull& H) { Thr = T < 4.f ? 1.f : 0.f; if (T > 2.f && T < 2.5f) H.V = FVector2D(FMath::Cos(H.Yaw), FMath::Sin(H.Yaw)) * 24.; } },
		{ TEXT("shoved by a hit"), 5.f, [](float T, float& Thr, float&, float&, FFitHull& H) { Thr = T > 0.5f && T < 4.f ? 1.f : 0.f; if (T > 2.f && T < 2.02f) H.V += FVector2D(0., 8.); if (T > 3.f && T < 3.02f) H.V += FVector2D(-12., -6.); } },
	};

	/** Flat or sloping ground (Slope: rise over run along Dir), firm or soft. */
	struct FFitGround : FRobotGaitGround
	{
		ERobotFooting Kind = ERobotFooting::Firm;
		FVector2D Dir = FVector2D(1., 0.);
		float Slope = 0.f;
		virtual float Height(const FVector2D& At) const override { return Slope * float(FVector2D::DotProduct(At, Dir)); }
		virtual ERobotFooting Footing(const FVector2D&) const override { return Kind; }
		FVector Up() const { return FVector(-Slope * Dir.X, -Slope * Dir.Y, 1.).GetSafeNormal(); }
	};

	/** The box's corners' reach along an axis: its half size projected on it. */
	float FitReach(const FVector Axes[3], const FVector& Half, const FVector& L)
	{
		return float(Half.X * FMath::Abs(FVector::DotProduct(Axes[0], L)) + Half.Y * FMath::Abs(FVector::DotProduct(Axes[1], L)) + Half.Z * FMath::Abs(FVector::DotProduct(Axes[2], L)));
	}
}

RobotLegFit::FShell RobotLegFit::Sole(ELegs Legs)
{
	FShell S;
	S.bTile = false;
	S.Name = TEXT("sole");
	if (Legs == ELegs::Paws) { S.LocM = FVector(0.15f, 0.f, 0.1f); S.SizeM = FVector(0.6f, 0.45f, 0.2f); }
	else { S.LocM = FVector(0.15f, 0.f, 0.11f); S.SizeM = FVector(1.0f, 0.65f, 0.22f); }
	return S;
}

void RobotLegFit::Shells(ELegs Legs, bool bAegis, float HipM, float Side, TArray<FShell>& Out)
{
	const float H = HipM, S = Side < 0.f ? -1.f : 1.f;
	auto Add = [&Out](const TCHAR* Name, const FVector& Loc, const FVector& Size, bool bTile, const FRotator& Rot)
	{
		FShell Sh;
		Sh.Name = Name; Sh.LocM = Loc; Sh.SizeM = Size; Sh.bTile = bTile; Sh.Rot = Rot;
		Out.Add(Sh);
	};
	if (Legs == ELegs::Paws)
	{
		Add(TEXT("paw front plate"), FVector(0.24f, 0.f, H * 0.6f), FVector(0.08f, 0.36f, H * 0.4f), true, FRotator::ZeroRotator);
		Add(TEXT("paw side plate"), FVector(0.f, S * 0.24f, H * 0.6f), FVector(0.34f, 0.08f, H * 0.4f), true, FRotator::ZeroRotator);
		return;
	}
	if (Legs != ELegs::Walker && Legs != ELegs::Strider) return;

	Add(TEXT("thigh front plate"), FVector(0.34f, 0.f, H * 0.7f), FVector(0.08f, 0.5f, H * 0.35f), true, FRotator::ZeroRotator);
	Add(TEXT("thigh side plate"), FVector(0.f, S * 0.31f, H * 0.7f), FVector(0.5f, 0.08f, H * 0.35f), true, FRotator::ZeroRotator);
	// below the knee: nothing comes lower than the shin floor, however short the legs
	const float Floor = ShinFloorM;
	if (Legs == ELegs::Walker)
	{
		const float Bottom = FMath::Max(H * 0.125f, Floor), Top = FMath::Max(H * 0.475f, Bottom + 0.16f);
		Add(TEXT("shin front plate"), FVector(0.3f, 0.f, (Top + Bottom) * 0.5f), FVector(0.08f, 0.45f, Top - Bottom), true, FRotator::ZeroRotator);
		Add(TEXT("shin side plate"), FVector(0.f, S * 0.27f, (Top + Bottom) * 0.5f), FVector(0.45f, 0.08f, Top - Bottom), true, FRotator::ZeroRotator);
		Add(TEXT("calf plate"), FVector(-0.34f, 0.f, H * 0.55f), FVector(0.08f, 0.5f, H * 0.4f), true, FRotator::ZeroRotator);
	}
	if (bAegis)
	{
		// the assault frame's knee guard and the shin guard under it
		Add(TEXT("aegis knee guard"), FVector(0.17f, 0.f, H * 0.48f), FVector(0.48f, 0.75f, 0.40f), false, FRotator(-12.f, 0.f, 0.f));
		const float Bottom = FMath::Max(H * 0.08f, Floor), Top = FMath::Max(H * 0.32f, Bottom + 0.16f);
		Add(TEXT("aegis shin guard"), FVector(0.32f, 0.f, (Top + Bottom) * 0.5f), FVector(0.18f, 0.56f, Top - Bottom), false, FRotator::ZeroRotator);
	}
}

void RobotLegFit::Pose(const FVector& UpInParent, const FQuat& ParentRot, const FQuat& SoleWorld, FQuat& Lean, FQuat& SoleInLeg)
{
	Lean = FQuat::FindBetweenNormals(FVector::UpVector, UpInParent);
	SoleInLeg = Lean.Inverse() * (ParentRot.Inverse() * SoleWorld);
}

float RobotLegFit::Gap(const FShell& OnLeg, const FShell& SoleBox, const FQuat& SoleInLeg)
{
	// both boxes in the leg's frame, in cm
	const FQuat Qa(OnLeg.Rot), Qb = SoleInLeg * FQuat(SoleBox.Rot);
	const FVector Ca = OnLeg.LocM * 100., Cb = SoleInLeg.RotateVector(SoleBox.LocM * 100.);
	const FVector Ha = OnLeg.SizeM * 50., Hb = SoleBox.SizeM * 50.;
	const FVector A[3] = { Qa.RotateVector(FVector(1., 0., 0.)), Qa.RotateVector(FVector(0., 1., 0.)), Qa.RotateVector(FVector(0., 0., 1.)) };
	const FVector B[3] = { Qb.RotateVector(FVector(1., 0., 0.)), Qb.RotateVector(FVector(0., 1., 0.)), Qb.RotateVector(FVector(0., 0., 1.)) };
	const FVector D = Cb - Ca;
	float Best = -1.e9f;
	auto Try = [&](const FVector& Axis)
	{
		const double Len = Axis.Size();
		if (Len < 1.e-4) return; // two edges in line: their cross gives no axis
		const FVector L = Axis / Len;
		const float Sep = float(FMath::Abs(FVector::DotProduct(D, L))) - FitReach(A, Ha, L) - FitReach(B, Hb, L);
		Best = FMath::Max(Best, Sep);
	};
	for (int32 I = 0; I < 3; ++I) { Try(A[I]); Try(B[I]); }
	for (int32 I = 0; I < 3; ++I)
		for (int32 J = 0; J < 3; ++J) Try(FVector::CrossProduct(A[I], B[J]));
	return Best;
}

RobotLegFit::FFit RobotLegFit::Walk(const FBuild& Build, const TArray<FShell>* Only)
{
	FFit Fit;
	if (Build.Legs != ELegs::Walker && Build.Legs != ELegs::Strider && Build.Legs != ELegs::Paws) return Fit;
	const bool bPads = Build.Legs == ELegs::Paws;
	const FShell SoleBox = Sole(Build.Legs);
	TArray<FShell> Legs[2];
	if (Only) Legs[0] = Legs[1] = *Only;
	else
	{
		Shells(Build.Legs, Build.bAegis, Build.HipM, -1.f, Legs[0]);
		Shells(Build.Legs, Build.bAegis, Build.HipM, 1.f, Legs[1]);
	}

	// the feet as ARobotPawn::BuildModel lays them out, the walk as ARobotPawn::UpdateGait sets it up
	FVector2D Rest[FRobotGait::MaxFeet];
	int32 Side[FRobotGait::MaxFeet];
	FRobotGait Proto;
	Proto.Setup(Build.HipM * 100.f, bPads ? 45.f : 65.f, bPads ? 15.f : 35.f, bPads ? 0.75f : 1.25f);
	for (int32 S = 0; S < 2; ++S)
	{
		const float Y = (S == 0 ? -1.f : 1.f) * Build.WidthM * 0.32f * 100.f;
		if (bPads)
			for (int32 K = 0; K < 2; ++K)
			{
				Rest[Proto.NumFeet] = FVector2D((K == 0 ? 1.f : -1.f) * Build.DepthM * 0.35f * 100.f, Y); Side[Proto.NumFeet] = S;
				Proto.AddFoot(Rest[Proto.NumFeet], (S + K) % 2);
			}
		else { Rest[Proto.NumFeet] = FVector2D(0., Y); Side[Proto.NumFeet] = S; Proto.AddFoot(Rest[Proto.NumFeet], S); }
	}

	struct FGroundCase { ERobotFooting Kind; float Slope; FVector2D Dir; };
	const FGroundCase Grounds[] = {
		{ ERobotFooting::Firm, 0.f, FVector2D(1., 0.) },
		{ ERobotFooting::Mud, 0.f, FVector2D(1., 0.) },     // feet twisted round under a turning hull
		{ ERobotFooting::Ice, 0.f, FVector2D(1., 0.) },
		{ ERobotFooting::Firm, 0.25f, FVector2D(1., 0.) },  // 14 degrees, up the slope and down it
		{ ERobotFooting::Firm, 0.25f, FVector2D(0., 1.) },  // and across it
	};
	const float Paces[] = { 0.7f, 1.f, 1.35f };
	const float Dts[] = { 1.f / 60.f, 1.f / 30.f, 0.05f };
	for (const FGroundCase& Gc : Grounds)
		for (const FFitMove& M : FitMoves)
			for (const float Pace : Paces)
				for (const float Dt : Dts)
				{
					if (Gc.Kind != ERobotFooting::Firm && Dt != Dts[0]) continue;
					FFitGround Ground;
					Ground.Kind = Gc.Kind; Ground.Slope = Gc.Slope; Ground.Dir = Gc.Dir;
					FFitHull Hull;
					Hull.Top = Build.TopMs * Pace; Hull.Acc = Build.AccMs2 * Pace; Hull.TurnDeg = Build.TurnDegS; Hull.Strafe = Build.Strafe; Hull.Grip = Build.Grip;
					FRobotGait G = Proto;
					G.Reset();
					const FVector UpHere = Ground.Up();
					for (float T = 0.f; T < M.Secs + 1.5f; T += Dt)
					{
						float Thr = 0.f, Trn = 0.f, Str = 0.f;
						if (T < M.Secs) M.Script(T, Thr, Trn, Str, Hull);
						Hull.Move(Thr, Trn, Str, Dt);
						FRobotGait::FInput In;
						In.Hull = FVector(Hull.P.X, Hull.P.Y, Ground.Height(Hull.P));
						In.Yaw = Hull.Yaw;
						In.Dt = Dt;
						G.Update(In, Ground);
						++Fit.Frames;
						// each leg posed as UpdateGait poses it: stiff from its foot up to its hip, the sole flat on the ground
						const FQuat ParentRot(FVector::UpVector, Hull.Yaw);
						for (int32 I = 0; I < G.NumFeet; ++I)
						{
							const FRobotGaitFoot& F = G.Feet[I];
							const FVector Foot(F.Pos.X, F.Pos.Y, F.Z);
							const FVector Hip = In.Hull + ParentRot.RotateVector(FVector(Rest[I].X, Rest[I].Y, G.BodyCm));
							const FVector Up = ParentRot.UnrotateVector((Hip - Foot).GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector));
							const FQuat SoleWorld = FQuat::FindBetweenNormals(FVector::UpVector, UpHere) * FQuat(FRotator(FMath::RadiansToDegrees(F.Pitch), FMath::RadiansToDegrees(F.Yaw), 0.f));
							FQuat Lean, SoleInLeg;
							Pose(Up, ParentRot, SoleWorld, Lean, SoleInLeg);
							const FVector SoleUp = SoleInLeg.RotateVector(FVector::UpVector);
							Fit.LeanDeg = FMath::Max(Fit.LeanDeg, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(float(SoleUp.Z), -1.f, 1.f))));
							for (const FShell& Sh : Legs[Side[I]])
							{
								const float Gp = Gap(Sh, SoleBox, SoleInLeg);
								if (Gp < Fit.GapCm) { Fit.GapCm = Gp; Fit.Shell = Sh.Name; Fit.Move = M.Name; }
							}
						}
					}
				}
	return Fit;
}
