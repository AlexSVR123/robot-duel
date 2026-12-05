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

	/** The highest any corner of a box comes (cm), the box placed by Loc and Rot under a frame turned by Frame. */
	float FitTop(const FQuat& Frame, const FVector& LocCm, const FQuat& Rot, const FVector& SizeM)
	{
		const FVector Half = SizeM * 50.;
		float Top = -1.e9f;
		for (int32 C = 0; C < 8; ++C)
		{
			const FVector Corner((C & 1) ? Half.X : -Half.X, (C & 2) ? Half.Y : -Half.Y, (C & 4) ? Half.Z : -Half.Z);
			Top = FMath::Max(Top, float(Frame.RotateVector(LocCm + Rot.RotateVector(Corner)).Z));
		}
		return Top;
	}

	/** The lowest any corner of a box comes (cm), placed as FitTop places it. */
	float FitLow(const FQuat& Frame, const FVector& LocCm, const FQuat& Rot, const FVector& SizeM)
	{
		const FVector Half = SizeM * 50.;
		float Low = 1.e9f;
		for (int32 C = 0; C < 8; ++C)
		{
			const FVector Corner((C & 1) ? Half.X : -Half.X, (C & 2) ? Half.Y : -Half.Y, (C & 4) ? Half.Z : -Half.Z);
			Low = FMath::Min(Low, float(Frame.RotateVector(LocCm + Rot.RotateVector(Corner)).Z));
		}
		return Low;
	}
}

RobotLegFit::FKnee RobotLegFit::Knee(ELegs Legs, float HipM)
{
	FKnee K;
	// half way up the leg, where the leg meshes (and the HUD picture's joint) already overlap: walkers and striders
	// fold it forward like a person's knee, paws back like a cat's hock
	K.AtM = HipM * 0.5f;
	K.Way = Legs == ELegs::Paws ? -1.f : 1.f;
	return K;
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

void RobotLegFit::Bones(ELegs Legs, float HipM, TArray<FShell>& Out)
{
	const float H = HipM;
	auto Add = [&Out](const TCHAR* Name, const FVector& Loc, const FVector& Size, const FRotator& Rot, bool bThigh)
	{
		FShell Sh;
		Sh.Name = Name; Sh.LocM = Loc; Sh.SizeM = Size; Sh.Rot = Rot; Sh.bTile = false; Sh.bThigh = bThigh;
		Out.Add(Sh);
	};
	if (Legs == ELegs::Paws)
	{
		// a strut from the pad to the hip, cut in two at the hock
		const float K = Knee(Legs, H).AtM;
		Add(TEXT("lower leg"), FVector(0.f, 0.f, K * 0.5f), FVector(0.4f, 0.4f, K), FRotator::ZeroRotator, false);
		Add(TEXT("upper leg"), FVector(0.f, 0.f, (K + H) * 0.5f), FVector(0.4f, 0.4f, H - K), FRotator::ZeroRotator, true);
		return;
	}
	if (Legs != ELegs::Walker && Legs != ELegs::Strider) return;
	const bool bStrider = Legs == ELegs::Strider;
	Add(TEXT("thigh"), FVector(0.f, 0.f, H * 0.72f), FVector(0.6f, 0.55f, H * 0.56f), FRotator(bStrider ? 18.f : 0.f, 0.f, 0.f), true);
	Add(TEXT("shin"), FVector(bStrider ? -0.1f : 0.f, 0.f, H * 0.28f), FVector(0.5f, 0.48f, H * 0.56f), FRotator(bStrider ? -22.f : 0.f, 0.f, 0.f), false);
}

void RobotLegFit::Shells(ELegs Legs, bool bAegis, float HipM, float Side, TArray<FShell>& Out)
{
	const float H = HipM, S = Side < 0.f ? -1.f : 1.f;
	const FKnee K = Knee(Legs, H);
	auto Add = [&Out](const TCHAR* Name, const FVector& Loc, const FVector& Size, bool bTile, const FRotator& Rot, bool bThigh)
	{
		FShell Sh;
		Sh.Name = Name; Sh.LocM = Loc; Sh.SizeM = Size; Sh.bTile = bTile; Sh.Rot = Rot; Sh.bThigh = bThigh;
		Out.Add(Sh);
	};
	if (Legs == ELegs::Paws)
	{
		// on the upper leg, above the hock
		const float Lo = FMath::Max(H * 0.4f, K.AtM + K.GapM), Hi = H * 0.8f;
		Add(TEXT("paw front plate"), FVector(0.24f, 0.f, (Lo + Hi) * 0.5f), FVector(0.08f, 0.36f, Hi - Lo), true, FRotator::ZeroRotator, true);
		Add(TEXT("paw side plate"), FVector(0.f, S * 0.24f, (Lo + Hi) * 0.5f), FVector(0.34f, 0.08f, Hi - Lo), true, FRotator::ZeroRotator, true);
		return;
	}
	if (Legs != ELegs::Walker && Legs != ELegs::Strider) return;

	// above the knee, clear of it
	{
		const float Lo = FMath::Max(H * 0.525f, K.AtM + K.GapM), Hi = H * 0.875f;
		Add(TEXT("thigh front plate"), FVector(0.34f, 0.f, (Lo + Hi) * 0.5f), FVector(0.08f, 0.5f, Hi - Lo), true, FRotator::ZeroRotator, true);
		Add(TEXT("thigh side plate"), FVector(0.f, S * 0.365f, (Lo + Hi) * 0.5f), FVector(0.5f, 0.08f, Hi - Lo), true, FRotator::ZeroRotator, true);
	}
	// below the knee: nothing comes lower than the shin floor, however short the legs, nor up to the knee
	const float Floor = ShinFloorM, Ceil = K.AtM - K.GapM;
	if (Legs == ELegs::Walker)
	{
		const float Bottom = FMath::Max(H * 0.125f, Floor), Top = FMath::Min(FMath::Max(H * 0.475f, Bottom + 0.16f), Ceil);
		Add(TEXT("shin front plate"), FVector(0.3f, 0.f, (Top + Bottom) * 0.5f), FVector(0.08f, 0.45f, Top - Bottom), true, FRotator::ZeroRotator, false);
		Add(TEXT("shin side plate"), FVector(0.f, S * 0.27f, (Top + Bottom) * 0.5f), FVector(0.45f, 0.08f, Top - Bottom), true, FRotator::ZeroRotator, false);
		const float CalfLo = FMath::Max(H * 0.35f, Floor), CalfHi = Ceil;
		Add(TEXT("calf plate"), FVector(-0.34f, 0.f, (CalfLo + CalfHi) * 0.5f), FVector(0.08f, 0.5f, CalfHi - CalfLo), true, FRotator::ZeroRotator, false);
	}
	if (bAegis)
	{
		// the assault frame's knee guard, on the shin just under the knee, and the shin guard under it
		const float GuardHalf = 0.246f; // half the guard's height, tipped 12 degrees
		Add(TEXT("aegis knee guard"), FVector(0.17f, 0.f, Ceil - GuardHalf), FVector(0.48f, 0.62f, 0.40f), false, FRotator(-12.f, 0.f, 0.f), false);
		const float Bottom = FMath::Max(H * 0.08f, Floor), Top = FMath::Max(H * 0.32f, Bottom + 0.16f);
		Add(TEXT("aegis shin guard"), FVector(0.32f, 0.f, (Top + Bottom) * 0.5f), FVector(0.18f, 0.56f, Top - Bottom), false, FRotator::ZeroRotator, false);
	}
}

RobotLegFit::FPose RobotLegFit::Pose(const FVector& FootToHipCm, float HipCm, const FKnee& Knee, const FQuat& ParentRot, const FQuat& SoleWorld)
{
	FPose P;
	const float D = float(FootToHipCm.Size());
	const FVector U = D > 1.f ? FootToHipCm / D : FVector::UpVector;
	// the plane the knee folds in: the leg and the hull's forward
	FVector W = FVector::ForwardVector - U * U.X;
	if (W.SizeSquared() < 1.e-6) W = FVector::UpVector - U * U.Z;
	W = W.GetSafeNormal();
	// the straight leg: Z along the leg, X in that plane, so the knee's axis is the leg's own Y
	const FQuat Q1 = FQuat::FindBetweenNormals(FVector::UpVector, U);
	const FVector X1 = Q1.RotateVector(FVector::ForwardVector);
	const float Twist = FMath::Atan2(float(FVector::DotProduct(FVector::CrossProduct(X1, W), U)), float(FVector::DotProduct(X1, W)));
	const FQuat Straight = FQuat(U, Twist) * Q1;
	// thigh and shin: fold the knee until the top of the thigh is on the hip
	const float L2 = Knee.AtM * 100.f, L1 = HipCm - L2;
	float B = 0.f, G = 0.f;
	if (D < L1 + L2)
	{
		B = FMath::Acos(FMath::Clamp((L2 * L2 + D * D - L1 * L1) / (2.f * L2 * D), -1.f, 1.f));
		G = FMath::Acos(FMath::Clamp((L1 * L1 + D * D - L2 * L2) / (2.f * L1 * D), -1.f, 1.f));
	}
	P.Shin = Straight * FQuat(FVector(0., 1., 0.), Knee.Way * B);
	P.Thigh = FQuat(FVector(0., 1., 0.), -Knee.Way * (B + G));
	P.Sole = P.Shin.Inverse() * (ParentRot.Inverse() * SoleWorld);
	P.BendDeg = FMath::RadiansToDegrees(B + G);
	const FVector Top = P.Shin.RotateVector(FVector(0., 0., L2) + P.Thigh.RotateVector(FVector(0., 0., L1)));
	P.HipGapCm = float((Top - FootToHipCm).Size());
	return P;
}

RobotLegFit::FKneelPose RobotLegFit::Kneel(ELegs Legs, bool bAegis, float HipM)
{
	FKneelPose Best;
	if (Legs != ELegs::Walker) return Best;
	const FKnee K = Knee(Legs, HipM);
	const float HipCm = HipM * 100.f, L2 = K.AtM * 100.f, L1 = HipCm - L2;
	const FShell SoleBox = Sole(Legs);
	const float ToeCm = (SoleBox.LocM.X + SoleBox.SizeM.X * 0.5f) * 100.f;
	TArray<FShell> Parts;
	Bones(Legs, HipM, Parts);
	Shells(Legs, bAegis, HipM, 1.f, Parts);
	// the foot tilted further stands the ankle higher and lays the shin flatter; for each tilt, the lowest knee at which
	// the leg stays off the ground (the front of the shin, or a guard, is what touches first). The lowest of all wins,
	// the least tilt among equals.
	for (int32 Deg = 50; Deg <= 80; ++Deg)
	{
		const float Up = ToeCm * FMath::Sin(FMath::DegreesToRadians(float(Deg)));
		for (int32 KneeCm = 5; float(KneeCm) < Up + L2 - 5.f; ++KneeCm)
		{
			if (Best.bCan && float(KneeCm) >= Best.KneeCm) break;
			const float Dz = float(KneeCm) - Up;
			if (FMath::Abs(Dz) >= L2 - 1.f) continue;
			const float Back = FMath::Sqrt(L2 * L2 - Dz * Dz);
			// the thigh hangs straight down from the hip to the knee; the shin lies back from the knee to the ankle
			const FVector Ankle(-Back, 0.f, Up), Hip(0.f, 0.f, float(KneeCm) + L1);
			const FPose P = Pose(Hip - Ankle, HipCm, K, FQuat::Identity, FQuat(FRotator(-float(Deg), 0.f, 0.f)));
			float Low = 1.e9f;
			const TCHAR* Who = TEXT("");
			for (const FShell& Sh : Parts)
			{
				FVector Loc; FQuat Rot;
				Place(Sh, K, P, Loc, Rot);
				const float Z = Up + FitLow(P.Shin, Loc, Rot, Sh.SizeM);
				if (Z < Low) { Low = Z; Who = Sh.Name; }
			}
			if (Low < KneelFloorCm) continue;
			Best.bCan = true;
			Best.DropCm = HipCm - (float(KneeCm) + L1);
			Best.BackCm = Back;
			Best.AnkleUpCm = Up;
			Best.ToeDownDeg = float(Deg);
			Best.ToeCm = ToeCm;
			Best.KneeCm = float(KneeCm);
			Best.BendDeg = P.BendDeg;
			Best.LowCm = Low;
			Best.LowPart = Who;
			break;
		}
	}
	return Best;
}

RobotLegFit::FKneelStep RobotLegFit::KneelAt(const FKneelPose& Pose, float K)
{
	FKneelStep S;
	if (!Pose.bCan) return S;
	K = FMath::Clamp(K, 0.f, 1.f);
	S.DropCm = Pose.DropCm * K;
	S.BackCm = Pose.BackCm * K;
	S.ToeDownDeg = Pose.ToeDownDeg * K;
	// the ankle rises as the sole rolls about its toe: the toe stays on the ground (a lift went in under it before)
	S.AnkleUpCm = Pose.ToeCm * FMath::Sin(FMath::DegreesToRadians(S.ToeDownDeg)) + KneelLiftCm * 4.f * K * (1.f - K);
	return S;
}

void RobotLegFit::Place(const FShell& Sh, const FKnee& Knee, const FPose& P, FVector& LocCm, FQuat& Rot)
{
	if (!Sh.bThigh) { LocCm = Sh.LocM * 100.; Rot = FQuat(Sh.Rot); return; }
	const FVector KneeCm(0., 0., Knee.AtM * 100.);
	LocCm = KneeCm + P.Thigh.RotateVector(Sh.LocM * 100. - KneeCm);
	Rot = P.Thigh * FQuat(Sh.Rot);
}

float RobotLegFit::Gap(const FVector& LocA, const FQuat& RotA, const FVector& SizeA, const FVector& LocB, const FQuat& RotB, const FVector& SizeB)
{
	const FVector Ha = SizeA * 50., Hb = SizeB * 50.;
	const FVector A[3] = { RotA.RotateVector(FVector(1., 0., 0.)), RotA.RotateVector(FVector(0., 1., 0.)), RotA.RotateVector(FVector(0., 0., 1.)) };
	const FVector B[3] = { RotB.RotateVector(FVector(1., 0., 0.)), RotB.RotateVector(FVector(0., 1., 0.)), RotB.RotateVector(FVector(0., 0., 1.)) };
	const FVector D = LocB - LocA;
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

float RobotLegFit::Gap(const FShell& OnLeg, const FShell& SoleBox, const FQuat& SoleInLeg)
{
	return Gap(OnLeg.LocM * 100., FQuat(OnLeg.Rot), OnLeg.SizeM, SoleInLeg.RotateVector(SoleBox.LocM * 100.), SoleInLeg * FQuat(SoleBox.Rot), SoleBox.SizeM);
}

RobotLegFit::FFit RobotLegFit::Walk(const FBuild& Build, const TArray<FShell>* Only)
{
	FFit Fit;
	if (Build.Legs != ELegs::Walker && Build.Legs != ELegs::Strider && Build.Legs != ELegs::Paws) return Fit;
	const bool bPads = Build.Legs == ELegs::Paws;
	const FShell SoleBox = Sole(Build.Legs);
	const FKnee Kn = Knee(Build.Legs, Build.HipM);
	TArray<FShell> Legs[2];
	if (Only) Legs[0] = Legs[1] = *Only;
	else
	{
		Shells(Build.Legs, Build.bAegis, Build.HipM, -1.f, Legs[0]);
		Shells(Build.Legs, Build.bAegis, Build.HipM, 1.f, Legs[1]);
	}
	TArray<FShell> LegBones;
	Bones(Build.Legs, Build.HipM, LegBones);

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
	const float HipCm = Build.HipM * 100.f;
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
						// each leg posed as UpdateGait poses it: the shin on its foot, the thigh up to the hip, the sole flat on the ground
						const FQuat ParentRot(FVector::UpVector, Hull.Yaw);
						for (int32 I = 0; I < G.NumFeet; ++I)
						{
							const FRobotGaitFoot& F = G.Feet[I];
							const FVector Foot(F.Pos.X, F.Pos.Y, F.Z);
							const FVector Hip = In.Hull + ParentRot.RotateVector(FVector(Rest[I].X, Rest[I].Y, G.BodyCm));
							const FVector FootToHip = ParentRot.UnrotateVector(Hip - Foot);
							const FQuat SoleWorld = FQuat::FindBetweenNormals(FVector::UpVector, UpHere) * FQuat(FRotator(FMath::RadiansToDegrees(F.Pitch), FMath::RadiansToDegrees(F.Yaw), 0.f));
							FPose P;
							if (Build.bStiff)
							{
								// the old way: one rod from the foot towards the hip, as long as the hip is high
								P.Shin = FQuat::FindBetweenNormals(FVector::UpVector, FootToHip.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector));
								P.Sole = P.Shin.Inverse() * (ParentRot.Inverse() * SoleWorld);
								P.HipGapCm = FMath::Abs(HipCm - float(FootToHip.Size()));
							}
							else P = Pose(FootToHip, HipCm, Kn, ParentRot, SoleWorld);

							const FVector SoleUp = P.Sole.RotateVector(FVector::UpVector);
							Fit.LeanDeg = FMath::Max(Fit.LeanDeg, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(float(SoleUp.Z), -1.f, 1.f))));
							Fit.BendDeg = FMath::Max(Fit.BendDeg, P.BendDeg);
							const FVector ThighUp = P.Shin.RotateVector(P.Thigh.RotateVector(FVector::UpVector));
							Fit.ThighDeg = FMath::Max(Fit.ThighDeg, FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(float(ThighUp.Z), -1.f, 1.f))));
							// the top of the leg stays on its hip while the foot is within reach
							if (FootToHip.Size() <= HipCm) Fit.HipGapCm = FMath::Max(Fit.HipGapCm, P.HipGapCm);

							const FVector SoleLoc = P.Sole.RotateVector(SoleBox.LocM * 100.);
							const FQuat SoleRot = P.Sole * FQuat(SoleBox.Rot);
							const TArray<FShell>& Mine = Legs[Side[I]];
							for (int32 A = 0; A < Mine.Num(); ++A)
							{
								FVector La; FQuat Ra;
								Place(Mine[A], Kn, P, La, Ra);
								// clear of the foot
								const float Gp = Gap(La, Ra, Mine[A].SizeM, SoleLoc, SoleRot, SoleBox.SizeM);
								if (Gp < Fit.GapCm) { Fit.GapCm = Gp; Fit.Shell = Mine[A].Name; Fit.Move = M.Name; }
								// clear of the plates across the knee
								if (Mine[A].bThigh)
									for (int32 B = 0; B < Mine.Num(); ++B)
									{
										if (Mine[B].bThigh) continue;
										FVector Lb; FQuat Rb;
										Place(Mine[B], Kn, P, Lb, Rb);
										const float Kg = Gap(La, Ra, Mine[A].SizeM, Lb, Rb, Mine[B].SizeM);
										if (Kg < Fit.KneeGapCm) { Fit.KneeGapCm = Kg; Fit.KneeShells[0] = Mine[A].Name; Fit.KneeShells[1] = Mine[B].Name; Fit.KneeMove = M.Name; }
									}
								// and out of the hull: how high above the hip it comes
								const float Rise = FitTop(P.Shin, La, Ra, Mine[A].SizeM) - float(FootToHip.Z);
								if (Rise > Fit.HipRiseCm) { Fit.HipRiseCm = Rise; Fit.HipPart = Mine[A].Name; Fit.HipMove = M.Name; }
							}
							for (const FShell& Bn : LegBones)
							{
								FVector Lb; FQuat Rb;
								if (Build.bStiff) { Lb = Bn.LocM * 100.; Rb = FQuat(Bn.Rot); }
								else Place(Bn, Kn, P, Lb, Rb);
								const float Rise = FitTop(P.Shin, Lb, Rb, Bn.SizeM) - float(FootToHip.Z);
								if (Rise > Fit.HipRiseCm) { Fit.HipRiseCm = Rise; Fit.HipPart = Bn.Name; Fit.HipMove = M.Name; }
							}
						}
					}
				}
	return Fit;
}
