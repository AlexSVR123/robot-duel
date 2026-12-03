// The spectator's view on the minimap: where the four corners of the screen meet the ground, and the clipping that
// keeps the outline inside the minimap's square (RobotDuelHUD.cpp, ARobotDuelHUD::DrawMinimap).
#pragma once

#include "CoreMinimal.h"

namespace RobotMinimapView
{
	/** Ground points (world X, Y in cm) under the screen's corners, in the order top-left, top-right, bottom-right,
	 *  bottom-left. A corner ray that runs above the horizon, or meets the ground further than MaxDistCm away, is cut
	 *  off at MaxDistCm along its heading. FovDeg is the horizontal field of view; Aspect is width / height.
	 *  Returns how many corners actually met the ground. */
	inline int32 Footprint(const FVector& Eye, const FRotator& View, float FovDeg, float Aspect, float GroundZ, float MaxDistCm, FVector2D Out[4])
	{
		const double TanH = FMath::Tan(FMath::DegreesToRadians(double(FMath::Clamp(FovDeg, 5.f, 170.f)) * 0.5));
		const double TanV = TanH / double(FMath::Max(Aspect, 0.1f));
		static const FVector2D Corner[4] = { FVector2D(-1, 1), FVector2D(1, 1), FVector2D(1, -1), FVector2D(-1, -1) };
		const FQuat Q = View.Quaternion();
		const FVector2D Eye2(Eye.X, Eye.Y);
		const FVector Fwd = Q.GetForwardVector();
		FVector2D Heading0(Fwd.X, Fwd.Y);
		if (!Heading0.Normalize()) Heading0 = FVector2D(Q.GetUpVector().X, Q.GetUpVector().Y).GetSafeNormal();
		int32 Hits = 0;
		for (int32 I = 0; I < 4; ++I)
		{
			const FVector Dir = Q.RotateVector(FVector(1.f, Corner[I].X * TanH, Corner[I].Y * TanV)).GetSafeNormal();
			FVector2D Flat(Dir.X, Dir.Y);
			const double FlatLen = Flat.Size();
			if (Dir.Z < -1.e-4f && Eye.Z > GroundZ)
			{
				const double T = (double(GroundZ) - Eye.Z) / Dir.Z;
				if (T * FlatLen <= double(MaxDistCm)) { Out[I] = Eye2 + Flat * T; ++Hits; continue; }
			}
			Out[I] = Eye2 + (FlatLen > 1.e-4 ? Flat / FlatLen : Heading0) * double(MaxDistCm);
		}
		return Hits;
	}

	/** Liang-Barsky: cuts segment A-B to the box; false when nothing of it is inside. */
	inline bool ClipSegment(FVector2D& A, FVector2D& B, const FBox2D& Box)
	{
		const FVector2D D = B - A;
		double T0 = 0.0, T1 = 1.0;
		const double P[4] = { -D.X, D.X, -D.Y, D.Y };
		const double Qv[4] = { A.X - Box.Min.X, Box.Max.X - A.X, A.Y - Box.Min.Y, Box.Max.Y - A.Y };
		for (int32 I = 0; I < 4; ++I)
		{
			if (FMath::IsNearlyZero(P[I])) { if (Qv[I] < 0.0) return false; continue; }
			const double R = Qv[I] / P[I];
			if (P[I] < 0.0) { if (R > T1) return false; T0 = FMath::Max(T0, R); }
			else { if (R < T0) return false; T1 = FMath::Min(T1, R); }
		}
		const FVector2D A0 = A;
		A = A0 + D * T0; B = A0 + D * T1;
		return true;
	}

	/** Cuts segment A-B to the disc at C of radius R (the minimap's round map); false when it misses the disc. */
	inline bool ClipSegmentToDisc(FVector2D& A, FVector2D& B, const FVector2D& C, double R)
	{
		const FVector2D D = B - A, F = A - C;
		const double Qa = D.Dot(D), Qb = 2.0 * F.Dot(D), Qc = F.Dot(F) - R * R;
		if (Qa < 1.e-9) return Qc <= 0.0;
		const double Disc = Qb * Qb - 4.0 * Qa * Qc;
		if (Disc < 0.0) return false;
		const double Sq = FMath::Sqrt(Disc);
		const double T0 = FMath::Max(0.0, (-Qb - Sq) / (2.0 * Qa)), T1 = FMath::Min(1.0, (-Qb + Sq) / (2.0 * Qa));
		if (T0 >= T1) return false;
		const FVector2D A0 = A;
		A = A0 + D * T0; B = A0 + D * T1;
		return true;
	}

	/** Sutherland-Hodgman: the part of a convex polygon inside the box (for the translucent fill). */
	inline TArray<FVector2D> ClipPolygon(const TArray<FVector2D>& In, const FBox2D& Box)
	{
		TArray<FVector2D> Poly = In;
		for (int32 Edge = 0; Edge < 4 && Poly.Num(); ++Edge)
		{
			auto Inside = [&](const FVector2D& P)
			{
				return Edge == 0 ? P.X >= Box.Min.X : Edge == 1 ? P.X <= Box.Max.X : Edge == 2 ? P.Y >= Box.Min.Y : P.Y <= Box.Max.Y;
			};
			auto Cross = [&](const FVector2D& P, const FVector2D& Q)
			{
				const double Edgev = Edge == 0 ? Box.Min.X : Edge == 1 ? Box.Max.X : Edge == 2 ? Box.Min.Y : Box.Max.Y;
				const double Pa = Edge < 2 ? P.X : P.Y, Qa = Edge < 2 ? Q.X : Q.Y;
				const double T = FMath::IsNearlyEqual(Pa, Qa) ? 0.0 : (Edgev - Pa) / (Qa - Pa);
				return P + (Q - P) * T;
			};
			TArray<FVector2D> Out;
			for (int32 I = 0; I < Poly.Num(); ++I)
			{
				const FVector2D& Cur = Poly[I];
				const FVector2D& Prev = Poly[(I + Poly.Num() - 1) % Poly.Num()];
				const bool bCur = Inside(Cur), bPrev = Inside(Prev);
				if (bCur) { if (!bPrev) Out.Add(Cross(Prev, Cur)); Out.Add(Cur); }
				else if (bPrev) Out.Add(Cross(Prev, Cur));
			}
			Poly = MoveTemp(Out);
		}
		return Poly;
	}
}
