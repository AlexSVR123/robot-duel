#include "RobotPrintArt.h"

namespace
{
	float PaSmooth(float E0, float E1, float X) { const float T = FMath::Clamp((X - E0) / (E1 - E0), 0.f, 1.f); return T * T * (3.f - 2.f * T); }
	/** Cheap repeatable grain, 0..1. */
	float PaGrain(int32 X, int32 Y, int32 Seed)
	{
		uint32 H = uint32(X) * 374761393u + uint32(Y) * 668265263u + uint32(Seed) * 1442695041u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return float((H ^ (H >> 16)) & 0xffffu) / 65535.f;
	}
	/** The same, smooth between whole numbers: lumps. */
	float PaLumps(float X, float Y, int32 Seed)
	{
		const int32 Ix = FMath::FloorToInt(X), Iy = FMath::FloorToInt(Y);
		const float Fx = PaSmooth(0.f, 1.f, X - float(Ix)), Fy = PaSmooth(0.f, 1.f, Y - float(Iy));
		const float A = PaGrain(Ix, Iy, Seed), B = PaGrain(Ix + 1, Iy, Seed), C = PaGrain(Ix, Iy + 1, Seed), D = PaGrain(Ix + 1, Iy + 1, Seed);
		return FMath::Lerp(FMath::Lerp(A, B, Fx), FMath::Lerp(C, D, Fx), Fy);
	}
	/** cm outside a box with rounded corners (below zero inside); centre C, half size B, corner radius R. */
	float PaBox(float X, float Y, float Cx, float Cy, float Bx, float By, float R)
	{
		const float Dx = FMath::Abs(X - Cx) - (Bx - R), Dy = FMath::Abs(Y - Cy) - (By - R);
		return FMath::Sqrt(FMath::Square(FMath::Max(Dx, 0.f)) + FMath::Square(FMath::Max(Dy, 0.f))) + FMath::Min(FMath::Max(Dx, Dy), 0.f) - R;
	}
	/** The same for an ellipse, near enough for a soft edge. */
	float PaOval(float X, float Y, float Cx, float Cy, float Rx, float Ry)
	{
		const float K = FMath::Sqrt(FMath::Square((X - Cx) / Rx) + FMath::Square((Y - Cy) / Ry));
		return (K - 1.f) * FMath::Min(Rx, Ry);
	}

	/**
	 * A plain print at (X, Y) cm from its centre (+X = toes). D = cm outside the pressed shape (below zero inside),
	 * Tread = 0..1 how far the pattern on the sole stands proud of the pressed floor there.
	 */
	void ShapeAt(int32 Kind, float X, float Y, float& D, float& Tread)
	{
		Tread = 0.f;
		if (Kind == RobotPrintArt::KindPad)
		{
			const float Pad = PaOval(X, Y, -8.25f, 0.f, 15.2f, 16.1f);
			float Toes = 1000.f;
			const float Tx[4] = { 13.2f, 19.8f, 19.8f, 13.2f }, Ty[4] = { -17.2f, -6.f, 6.f, 17.2f };
			for (int32 I = 0; I < 4; ++I) Toes = FMath::Min(Toes, PaOval(X, Y, Tx[I], Ty[I], 6.9f, 4.7f));
			D = FMath::Min(Pad, Toes);
			return;
		}
		// as the foot lands: the heel block, the sole that takes the weight, two toe plates
		const float Heel = PaBox(X, Y, -32.8f, 0.f, 11.4f, 24.5f, 4.f);
		const float Sole = PaBox(X, Y, 2.6f, 0.f, 18.7f, 27.3f, 4.f);
		const float Toes = FMath::Min(PaBox(X, Y, 36.4f, -14.35f, 8.84f, 12.6f, 3.f), PaBox(X, Y, 36.4f, 14.35f, 8.84f, 12.6f, 3.f));
		D = FMath::Min3(Heel, Sole, Toes);
		if (Sole < 0.f) Tread = 0.5f + 0.5f * FMath::Sin((X / 52.f + 0.31f) / 0.72f * 2.f * PI * 4.f); // four bars across the sole
		else if (Heel < 0.f) Tread = FMath::Abs(Y) < 2.8f ? 1.f : 0.f;                               // a rib down the heel
	}

	/** Where the foot stood at one moment of its stance, against where it stood last. */
	struct FPose
	{
		float Ox = 0.f, Oy = 0.f, C = 1.f, S = 0.f;
		/** how hard it pressed there (1 = its full weight) */
		float W = 1.f;
		/** 0 landing skid, 1 twisting, 2 at rest, 3 pushing off */
		int32 Stage = 2;
	};

	FVector2D Snap(const FVector2D& V, const float* Steps, int32 Num)
	{
		const float L = float(V.Size());
		if (L < 2.5f) return FVector2D::ZeroVector;
		float Best = Steps[0];
		for (int32 I = 1; I < Num; ++I) if (FMath::Abs(Steps[I] - L) < FMath::Abs(Best - L)) Best = Steps[I];
		const float A = float(FMath::RoundToInt(FMath::Atan2(float(V.Y), float(V.X)) / (PI * 0.25f))) * (PI * 0.25f);
		return FVector2D(FMath::Cos(A) * Best, FMath::Sin(A) * Best);
	}
}

void RobotPrintArt::Extent(int32 Kind, float& HalfAlongCm, float& HalfAcrossCm, float& AnkleCm)
{
	// the sole is 1.0 x 0.65 m and the pad 0.6 x 0.45 m, both set 15 cm ahead of the ankle (ARobotPawn::BuildModel)
	if (Kind == KindPad) { HalfAlongCm = 33.f; HalfAcrossCm = 26.f; }
	else { HalfAlongCm = 52.f; HalfAcrossCm = 35.f; }
	AnkleCm = 15.f;
}

RobotPrintArt::FSmear RobotPrintArt::Quantize(const FSmear& In, float& MarginCm)
{
	static const float SkidSteps[] = { 5.f, 10.f, 16.f, 24.f }, PushSteps[] = { 5.f, 10.f, 18.f };
	FSmear Q;
	Q.Skid = Snap(In.Skid, SkidSteps, 4);
	Q.Push = Snap(In.Push, PushSteps, 3);
	const float T = FMath::Abs(In.Twist);
	Q.Twist = T < 0.09f ? 0.f : (In.Twist < 0.f ? -1.f : 1.f) * (T < 0.28f ? 0.175f : 0.385f); // 0, 10 or 22 degrees
	// room for the trough behind, the heap ahead of a skid, and the corners a twisted foot swings out
	MarginCm = float(Q.Skid.Size()) + float(Q.Push.Size()) + (Q.Skid.IsZero() && Q.Push.IsZero() ? 0.f : 9.f) + 50.f * FMath::Abs(Q.Twist);
	return Q;
}

void RobotPrintArt::Paint(int32 Kind, const FSmear& Smear, float MarginCm, int32 Size, FPicture& Out)
{
	float HalfA, HalfB, Ankle;
	Extent(Kind, HalfA, HalfB, Ankle);
	Out.Size = Size;
	Out.HalfAlongCm = HalfA + MarginCm;
	Out.HalfAcrossCm = HalfB + MarginCm;
	Out.Height.SetNumZeroed(Size * Size);
	Out.Cover.SetNumZeroed(Size * Size);
	Out.Shade.SetNumZeroed(Size * Size);

	// ---- the stance, in the order it happened: down and skidding on, twisted, at rest, pushing off
	const float SkidL = float(Smear.Skid.Size()), PushL = float(Smear.Push.Size());
	const FVector2D SkidDir = SkidL > 0.f ? Smear.Skid / SkidL : FVector2D(1.f, 0.f), PushDir = PushL > 0.f ? Smear.Push / PushL : FVector2D(-1.f, 0.f);
	FPose Poses[40];
	int32 Num = 0;
	if (SkidL > 0.f)
	{
		const int32 N = FMath::Clamp(FMath::CeilToInt(SkidL / 3.f), 2, 10);
		for (int32 I = 0; I < N; ++I)
		{
			const float T = float(I) / float(N); // 0 = where it touched
			FPose& P = Poses[Num++];
			P.Ox = -float(Smear.Skid.X) * (1.f - T); P.Oy = -float(Smear.Skid.Y) * (1.f - T);
			P.C = FMath::Cos(-Smear.Twist); P.S = FMath::Sin(-Smear.Twist);
			P.W = FMath::Lerp(0.3f, 0.9f, T); // the weight comes on as it slides
			P.Stage = 0;
		}
	}
	if (Smear.Twist != 0.f)
	{
		const int32 N = FMath::Clamp(FMath::CeilToInt(FMath::Abs(Smear.Twist) / 0.05f), 2, 9);
		for (int32 I = 0; I < N; ++I)
		{
			const float A = -Smear.Twist * (1.f - float(I) / float(N));
			FPose& P = Poses[Num++];
			P.C = FMath::Cos(A); P.S = FMath::Sin(A); P.Stage = 1;
		}
	}
	const int32 Rest = Num;
	Poses[Num++] = FPose();
	if (PushL > 0.f)
	{
		const int32 N = FMath::Clamp(FMath::CeilToInt(PushL / 3.f), 2, 8);
		for (int32 I = 1; I <= N; ++I)
		{
			const float T = float(I) / float(N);
			FPose& P = Poses[Num++];
			P.Ox = float(Smear.Push.X) * T; P.Oy = float(Smear.Push.Y) * T;
			P.W = FMath::Lerp(0.85f, 0.4f, T); // and goes off again as the leg unloads
			P.Stage = 3;
		}
	}
	const int32 Last = Num - 1;
	auto At = [Kind, Ankle](const FPose& P, float X, float Y, float& D, float& Tread)
	{
		// into the frame of the foot as it stood then: it had turned about its ankle
		const float Rx = X - P.Ox + Ankle, Ry = Y - P.Oy;
		ShapeAt(Kind, Rx * P.C + Ry * P.S - Ankle, -Rx * P.S + Ry * P.C, D, Tread);
	};

	const float BermSkid = FMath::Clamp(SkidL / 12.f, 0.f, 1.2f), BermPush = FMath::Clamp(PushL / 10.f, 0.f, 1.2f);
	// cm of sliding each pose stands for (the rest pose: none)
	float Slide[40];
	for (int32 I = 0; I < Num; ++I) Slide[I] = Poses[I].Stage == 0 ? SkidL / float(FMath::Max(Rest, 1)) : Poses[I].Stage == 3 ? PushL / float(FMath::Max(Last - Rest, 1)) : Poses[I].Stage == 1 ? 3.f : 0.f;
	for (int32 y = 0; y < Size; ++y)
		for (int32 x = 0; x < Size; ++x)
		{
			const float U = (x + 0.5f) / Size * 2.f - 1.f, V = (y + 0.5f) / Size * 2.f - 1.f;
			const float X = U * Out.HalfAlongCm, Y = V * Out.HalfAcrossCm;
			float Press = 0.f, Near = 1000.f, NearW = 1.f, RestD = 1000.f, EndD = 1000.f, PrevD = 1000.f;
			float TreadSum = 0.f, TreadW = 0.f, Slid = 0.f;
			int32 Stage = -1;
			for (int32 I = 0; I < Num; ++I)
			{
				float D, T;
				At(Poses[I], X, Y, D, T);
				if (D < Near) { Near = D; NearW = Poses[I].W; }
				if (D < 0.f)
				{
					Press = FMath::Max(Press, Poses[I].W);
					// the pattern left is that of the foot at rest, rubbed along as far as the foot slid over it
					const float Wt = I == Rest ? 3.f : 1.f;
					TreadSum += Wt * T; TreadW += Wt;
					Slid += Slide[I];
					if (Poses[I].Stage != 2) Stage = Poses[I].Stage;
				}
				// between two moments the edge of the foot crossed this spot: it was pressed as hard as the foot bore
				// down just then (without this the trough would come out in terraces, one to a pose)
				if (I > 0 && (D < 0.f) != (PrevD < 0.f)) Press = FMath::Max(Press, FMath::Lerp(Poses[I - 1].W, Poses[I].W, PrevD / (PrevD - D)));
				PrevD = D;
				if (I == Rest) RestD = D;
				if (I == Last) EndD = D;
			}
			const float Grain = PaGrain(x, y, 17) - 0.5f;
			const float InAny = 1.f - PaSmooth(-2.f, 0.8f, Near); // 1 on the pressed floor, a short wall at its edge
			const float Deep = InAny * (Press > 0.f ? Press : NearW);
			// the floor: the tread where the foot stood still; where it slid, the tread rubbed out and streaks along the slide
			const float Rubbed = FMath::Clamp(Slid / 14.f, 0.f, 0.85f);
			float Streak = 0.f;
			if (Stage == 0 || Stage == 3)
			{
				const FVector2D& Dir = Stage == 0 ? SkidDir : PushDir;
				Streak = PaLumps((X * float(-Dir.Y) + Y * float(Dir.X)) / 2.2f, (X * float(Dir.X) + Y * float(Dir.Y)) / 18.f, 31);
			}
			else if (Stage == 1) Streak = PaLumps(FMath::Sqrt(FMath::Square(X + Ankle) + Y * Y) / 2.2f, FMath::Atan2(Y, X + Ankle) * 5.f, 31);
			const float Relief = 0.35f * (TreadW > 0.f ? TreadSum / TreadW : 0.f) * (1.f - 0.75f * Rubbed) + Rubbed * 0.16f * Streak;
			// ground squeezed out round the print; ground shoved ahead of a skid and kicked back by a push, in lumps
			const float Rim = FMath::Exp(-FMath::Square((Near - 2.f) / 2.4f)) * (1.f - InAny);
			float Heap = 0.f;
			if (BermSkid > 0.f && RestD > 0.f && RestD < 20.f)
			{
				float D2, T2;
				At(Poses[Rest], X - float(SkidDir.X) * 4.f, Y - float(SkidDir.Y) * 4.f, D2, T2);
				Heap += 0.6f * BermSkid * FMath::Exp(-FMath::Square((RestD - 4.5f) / 5.f)) * FMath::Clamp((RestD - D2) / 3.f, 0.f, 1.f);
			}
			if (BermPush > 0.f && EndD > 0.f && EndD < 22.f)
			{
				float D2, T2;
				At(Poses[Last], X - float(PushDir.X) * 4.f, Y - float(PushDir.Y) * 4.f, D2, T2);
				Heap += 0.5f * BermPush * FMath::Exp(-FMath::Square((EndD - 5.f) / 5.5f)) * FMath::Clamp((EndD - D2) / 3.f, 0.f, 1.f);
			}
			Heap *= (0.35f + 1.3f * PaLumps(X / 5.5f, Y / 5.5f, 11)) * (1.f - InAny);
			const int32 K = y * Size + x;
			Out.Height[K] = -Deep * (1.f - Relief) + 0.30f * Rim + Heap + 0.05f * Grain;
			// keep clear of the picture's edge
			const float Edge = (1.f - PaSmooth(0.90f, 1.f, FMath::Abs(U))) * (1.f - PaSmooth(0.90f, 1.f, FMath::Abs(V)));
			Out.Cover[K] = FMath::Clamp(FMath::Max3(InAny, 0.75f * (1.f - PaSmooth(0.f, 6.5f, Near)), FMath::Min(1.f, 1.8f * Heap)), 0.f, 1.f) * Edge;
			// packed ground is darker (less so where it was only brushed), the loose ground round it paler
			const float Packed = InAny * (0.5f + 0.5f * Deep);
			Out.Shade[K] = FMath::Clamp(FMath::Lerp(0.97f - 0.10f * FMath::Min(1.f, Heap * 1.5f), 0.68f + 0.34f * Relief, Packed) + 0.05f * Grain, 0.f, 1.f);
		}
}
