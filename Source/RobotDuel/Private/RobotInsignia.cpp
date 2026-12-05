#include "RobotInsignia.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"

namespace
{
	/** Display colour from an sRGB hex, as the HUD's own colours are written (not converted to linear). */
	FLinearColor Hex(uint32 Rgb, float Alpha = 1.f)
	{
		return FLinearColor(((Rgb >> 16) & 255) / 255.f, ((Rgb >> 8) & 255) / 255.f, (Rgb & 255) / 255.f, Alpha);
	}

	const FLinearColor Steel = Hex(0x9fb0bf), Bronze = Hex(0xcd8a52), Silver = Hex(0xc9d3dc), Gold = Hex(0xf2c14e);
	const FLinearColor RoseGold = Hex(0xe3c27a), Iron = Hex(0xaab4be), Ember = Hex(0xe0563c), Scope = Hex(0xe06a4f);
	const FLinearColor RingFill = Hex(0x12181e), GoldFill = Hex(0x1b1608), Green = Hex(0x4cbf73);

	double Cross(const FVector2D& A, const FVector2D& B, const FVector2D& C)
	{
		return (B.X - A.X) * (C.Y - A.Y) - (B.Y - A.Y) * (C.X - A.X);
	}

	void Cubic(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FVector2D& D, TArray<FVector2D>& Out)
	{
		const int32 N = 12;
		for (int32 I = 1; I <= N; ++I)
		{
			const double T = double(I) / N, U = 1. - T;
			Out.Add(A * (U * U * U) + B * (3. * U * U * T) + C * (3. * U * T * T) + D * (T * T * T));
		}
	}

	void Quadratic(const FVector2D& A, const FVector2D& B, const FVector2D& C, TArray<FVector2D>& Out)
	{
		const int32 N = 10;
		for (int32 I = 1; I <= N; ++I)
		{
			const double T = double(I) / N, U = 1. - T;
			Out.Add(A * (U * U) + B * (2. * U * T) + C * (T * T));
		}
	}

	/** SVG's elliptical arc from its end points (SVG 1.1, appendix F.6.5). */
	void Arc(const FVector2D& P0, double Rx, double Ry, double PhiDeg, bool bLarge, bool bSweep, const FVector2D& P1, TArray<FVector2D>& Out)
	{
		if (P0.Equals(P1, 1e-6)) return;
		Rx = FMath::Abs(Rx); Ry = FMath::Abs(Ry);
		if (Rx < 1e-6 || Ry < 1e-6) { Out.Add(P1); return; }
		const double Phi = FMath::DegreesToRadians(PhiDeg), Cp = FMath::Cos(Phi), Sp = FMath::Sin(Phi);
		const double Dx = (P0.X - P1.X) * 0.5, Dy = (P0.Y - P1.Y) * 0.5;
		const double X1 = Cp * Dx + Sp * Dy, Y1 = -Sp * Dx + Cp * Dy;
		const double Lambda = X1 * X1 / (Rx * Rx) + Y1 * Y1 / (Ry * Ry);
		if (Lambda > 1.) { Rx *= FMath::Sqrt(Lambda); Ry *= FMath::Sqrt(Lambda); }
		const double Num = Rx * Rx * Ry * Ry - Rx * Rx * Y1 * Y1 - Ry * Ry * X1 * X1, Den = Rx * Rx * Y1 * Y1 + Ry * Ry * X1 * X1;
		double Co = Den > 0. ? FMath::Sqrt(FMath::Max(0., Num / Den)) : 0.;
		if (bLarge == bSweep) Co = -Co;
		const double Cx1 = Co * Rx * Y1 / Ry, Cy1 = -Co * Ry * X1 / Rx;
		const double Cx = Cp * Cx1 - Sp * Cy1 + (P0.X + P1.X) * 0.5, Cy = Sp * Cx1 + Cp * Cy1 + (P0.Y + P1.Y) * 0.5;
		auto Angle = [](double Ux, double Uy, double Vx, double Vy) { return FMath::Atan2(Ux * Vy - Uy * Vx, Ux * Vx + Uy * Vy); };
		const double Ux = (X1 - Cx1) / Rx, Uy = (Y1 - Cy1) / Ry, Vx = (-X1 - Cx1) / Rx, Vy = (-Y1 - Cy1) / Ry;
		const double T1 = Angle(1., 0., Ux, Uy);
		double Dt = Angle(Ux, Uy, Vx, Vy);
		if (!bSweep && Dt > 0.) Dt -= 2. * UE_DOUBLE_PI;
		else if (bSweep && Dt < 0.) Dt += 2. * UE_DOUBLE_PI;
		const int32 N = FMath::Clamp(int32(FMath::Abs(Dt) / (UE_DOUBLE_PI / 12.)) + 1, 2, 48);
		for (int32 I = 1; I <= N; ++I)
		{
			const double T = T1 + Dt * I / N, Ex = Rx * FMath::Cos(T), Ey = Ry * FMath::Sin(T);
			Out.Add(FVector2D(Cp * Ex - Sp * Ey + Cx, Sp * Ex + Cp * Ey + Cy));
		}
	}

	/** Collects triangles in screen pixels for one design and hands them to the canvas in one draw. */
	struct FPen
	{
		FVector2D Origin;
		double K = 1.;
		float Alpha = 1.f;
		TArray<FCanvasUVTri> Tris;

		FVector2D At(const FVector2D& V) const { return Origin + V * K; }

		void Tri(const FVector2D& A, const FVector2D& B, const FVector2D& C, const FLinearColor& Col)
		{
			FCanvasUVTri& T = Tris.AddDefaulted_GetRef();
			FLinearColor Shown = Col; Shown.A *= Alpha;
			T.V0_Pos = A; T.V1_Pos = B; T.V2_Pos = C;
			T.V0_UV = T.V1_UV = T.V2_UV = FVector2D(0.5, 0.5);
			T.V0_Color = T.V1_Color = T.V2_Color = Shown;
		}

		void Fill(const TArray<FVector2D>& Poly, const FLinearColor& Col)
		{
			const TArray<int32> Index = FRobotInsignia::Triangulate(Poly);
			for (int32 I = 0; I + 2 < Index.Num(); I += 3) Tri(At(Poly[Index[I]]), At(Poly[Index[I + 1]]), At(Poly[Index[I + 2]]), Col);
		}

		void Dot(const FVector2D& C, double R, const FLinearColor& Col, int32 Segs = 10)
		{
			const FVector2D Mid = At(C);
			for (int32 I = 0; I < Segs; ++I)
			{
				const double A0 = 2. * UE_DOUBLE_PI * I / Segs, A1 = 2. * UE_DOUBLE_PI * (I + 1) / Segs;
				Tri(Mid, Mid + FVector2D(FMath::Cos(A0), FMath::Sin(A0)) * R * K, Mid + FVector2D(FMath::Cos(A1), FMath::Sin(A1)) * R * K, Col);
			}
		}

		void Segment(const FVector2D& A, const FVector2D& B, double Width, const FLinearColor& Col)
		{
			const FVector2D D = B - A;
			const double Len = D.Size();
			if (Len < 1e-6) return;
			const FVector2D N = FVector2D(-D.Y, D.X) / Len * (Width * 0.5);
			const FVector2D A0 = At(A + N), A1 = At(A - N), B0 = At(B + N), B1 = At(B - N);
			Tri(A0, B0, B1, Col);
			Tri(A0, B1, A1, Col);
		}

		/** A line of Width units through Points; round joins where it turns, dashes when Dash > 0. */
		void Stroke(const TArray<FVector2D>& Points, double Width, const FLinearColor& Col, bool bClosed, double Dash = 0., double Gap = 0.)
		{
			const int32 N = Points.Num();
			if (N < 2) return;
			const int32 Edges = bClosed ? N : N - 1;
			if (Dash > 0.)
			{
				double Phase = 0.; bool bOn = true;
				for (int32 I = 0; I < Edges; ++I)
				{
					const FVector2D A = Points[I], B = Points[(I + 1) % N];
					const double Len = (B - A).Size();
					double Done = 0.;
					while (Done < Len - 1e-6)
					{
						const double Left = (bOn ? Dash : Gap) - Phase, Step = FMath::Min(Left, Len - Done);
						if (bOn) Segment(A + (B - A) * (Done / Len), A + (B - A) * ((Done + Step) / Len), Width, Col);
						Done += Step; Phase += Step;
						if (Phase >= (bOn ? Dash : Gap) - 1e-6) { Phase = 0.; bOn = !bOn; }
					}
				}
				return;
			}
			for (int32 I = 0; I < Edges; ++I) Segment(Points[I], Points[(I + 1) % N], Width, Col);
			for (int32 I = bClosed ? 0 : 1; I < (bClosed ? N : N - 1); ++I)
			{
				const FVector2D In = (Points[I] - Points[(I + N - 1) % N]).GetSafeNormal(), Out = (Points[(I + 1) % N] - Points[I]).GetSafeNormal();
				if (FVector2D::DotProduct(In, Out) < 0.94) Dot(Points[I], Width * 0.5, Col, 8); // only a real corner needs filling
			}
		}

		void Path(const TCHAR* Data, const FLinearColor& Col, double Width = 0.)
		{
			TArray<TArray<FVector2D>> Lines; TArray<bool> Closed;
			if (!FRobotInsignia::ParsePath(Data, Lines, Closed)) return;
			for (int32 I = 0; I < Lines.Num(); ++I)
			{
				if (Width > 0.) Stroke(Lines[I], Width, Col, Closed[I]);
				else Fill(Lines[I], Col);
			}
		}

		void Path(const FString& Data, const FLinearColor& Col, double Width = 0.) { Path(*Data, Col, Width); }

		void Circle(const FVector2D& C, double R, const FLinearColor& FillCol, const FLinearColor& Edge, double Width, int32 Segs = 40)
		{
			TArray<FVector2D> Ring;
			for (int32 I = 0; I < Segs; ++I) Ring.Add(C + FVector2D(FMath::Cos(2. * UE_DOUBLE_PI * I / Segs), FMath::Sin(2. * UE_DOUBLE_PI * I / Segs)) * R);
			if (FillCol.A > 0.f) Fill(Ring, FillCol);
			if (Width > 0. && Edge.A > 0.f) Stroke(Ring, Width, Edge, true);
		}

		void Star(const FVector2D& C, double R, const FLinearColor& Col)
		{
			TArray<FVector2D> Points;
			for (int32 I = 0; I < 10; ++I)
			{
				const double A = -UE_DOUBLE_PI / 2. + I * UE_DOUBLE_PI / 5., Rr = I % 2 == 0 ? R : R * 0.45;
				Points.Add(C + FVector2D(FMath::Cos(A), FMath::Sin(A)) * Rr);
			}
			Fill(Points, Col);
		}

		void Box(double X, double Y, double W, double H, const FLinearColor& Col)
		{
			Fill({ FVector2D(X, Y), FVector2D(X + W, Y), FVector2D(X + W, Y + H), FVector2D(X, Y + H) }, Col);
		}

		void Submit(UCanvas& Canvas)
		{
			const FTexture* White = Canvas.DefaultTexture ? Canvas.DefaultTexture->GetResource() : nullptr;
			if (Tris.IsEmpty() || !White) return;
			FCanvasTriangleItem Item(FVector2D::ZeroVector, FVector2D::ZeroVector, FVector2D::ZeroVector, White);
			Item.TriangleList = Tris;
			Item.BlendMode = SE_BLEND_Translucent;
			Canvas.DrawItem(Item);
		}
	};

	FPen PenAt(float X, float Y, float Size, float Alpha)
	{
		FPen P;
		P.Origin = FVector2D(X, Y);
		P.K = Size / 30.;
		P.Alpha = FMath::Clamp(Alpha, 0.f, 1.f);
		return P;
	}

	void Chevrons(FPen& P, std::initializer_list<double> Ys, const FLinearColor& Col, bool bDashed = false)
	{
		for (const double Y : Ys) P.Stroke({ FVector2D(6., Y + 5.), FVector2D(15., Y), FVector2D(24., Y + 5.) }, 2.4, Col, false, bDashed ? 2.5 : 0., 2.);
	}

	void Rockers(FPen& P, std::initializer_list<double> Ys, const FLinearColor& Col)
	{
		for (const double Y : Ys) P.Path(FString::Printf(TEXT("M6 %g Q15 %g 24 %g"), Y, Y + 5., Y), Col, 2.4);
	}

	void Rhombi(FPen& P, std::initializer_list<double> Xs, double W)
	{
		for (const double X : Xs) P.Fill({ FVector2D(X, 15. - W * 1.4), FVector2D(X + W, 15.), FVector2D(X, 15. + W * 1.4), FVector2D(X - W, 15.) }, RoseGold);
	}

	void Wings(FPen& P, const FLinearColor& Col, double Y)
	{
		P.Path(FString::Printf(TEXT("M14 %g C10 %g 6 %g 2 %g C4 %g 8 %g 14 %g Z"), 17. + Y, 12. + Y, 12. + Y, 10. + Y, 15. + Y, 19. + Y, 20. + Y), Col);
		P.Path(FString::Printf(TEXT("M16 %g C20 %g 24 %g 28 %g C26 %g 22 %g 16 %g Z"), 17. + Y, 12. + Y, 12. + Y, 10. + Y, 15. + Y, 19. + Y, 20. + Y), Col);
	}
}

bool FRobotInsignia::ParsePath(const TCHAR* Path, TArray<TArray<FVector2D>>& OutLines, TArray<bool>& OutClosed)
{
	OutLines.Reset(); OutClosed.Reset();
	if (!Path) return false;
	const TCHAR* P = Path;
	auto Skip = [&P]() { while (*P == TEXT(' ') || *P == TEXT(',') || *P == TEXT('\t') || *P == TEXT('\n') || *P == TEXT('\r')) ++P; };
	auto Number = [&P, &Skip](double& Out)
	{
		Skip();
		const TCHAR* Begin = P;
		double Sign = 1.;
		if (*P == TEXT('-') || *P == TEXT('+')) { if (*P == TEXT('-')) Sign = -1.; ++P; }
		double Value = 0.;
		bool bDigits = false;
		while (*P >= TEXT('0') && *P <= TEXT('9')) { Value = Value * 10. + (*P - TEXT('0')); ++P; bDigits = true; }
		if (*P == TEXT('.'))
		{
			++P;
			for (double F = 0.1; *P >= TEXT('0') && *P <= TEXT('9'); F *= 0.1) { Value += (*P - TEXT('0')) * F; ++P; bDigits = true; }
		}
		if (!bDigits) { P = Begin; return false; }
		Out = Sign * Value;
		return true;
	};
	TCHAR Cmd = 0;
	FVector2D Cur(0., 0.), Start(0., 0.);
	auto Begin = [&](const FVector2D& At) { OutLines.AddDefaulted_GetRef().Add(At); OutClosed.Add(false); Start = Cur = At; };
	auto To = [&](const FVector2D& At) { if (OutLines.IsEmpty()) Begin(Cur); OutLines.Last().Add(At); Cur = At; };
	for (;;)
	{
		Skip();
		if (!*P) break;
		if (FChar::IsAlpha(*P))
		{
			Cmd = *P++;
			if (Cmd == TEXT('Z'))
			{
				if (OutLines.IsEmpty()) return false;
				OutClosed.Last() = true;
				Cur = Start;
				Cmd = 0;
				continue;
			}
		}
		else if (!Cmd) return false;
		double A[7];
		switch (Cmd)
		{
		case TEXT('M'):
			if (!Number(A[0]) || !Number(A[1])) return false;
			Begin(FVector2D(A[0], A[1]));
			Cmd = TEXT('L'); // more pairs after a move are lines
			break;
		case TEXT('L'):
			if (!Number(A[0]) || !Number(A[1])) return false;
			To(FVector2D(A[0], A[1]));
			break;
		case TEXT('H'):
			if (!Number(A[0])) return false;
			To(FVector2D(A[0], Cur.Y));
			break;
		case TEXT('V'):
			if (!Number(A[0])) return false;
			To(FVector2D(Cur.X, A[0]));
			break;
		case TEXT('C'):
		{
			for (int32 I = 0; I < 6; ++I) if (!Number(A[I])) return false;
			if (OutLines.IsEmpty()) Begin(Cur);
			TArray<FVector2D> Pts;
			Cubic(Cur, FVector2D(A[0], A[1]), FVector2D(A[2], A[3]), FVector2D(A[4], A[5]), Pts);
			OutLines.Last().Append(Pts);
			Cur = FVector2D(A[4], A[5]);
			break;
		}
		case TEXT('Q'):
		{
			for (int32 I = 0; I < 4; ++I) if (!Number(A[I])) return false;
			if (OutLines.IsEmpty()) Begin(Cur);
			TArray<FVector2D> Pts;
			Quadratic(Cur, FVector2D(A[0], A[1]), FVector2D(A[2], A[3]), Pts);
			OutLines.Last().Append(Pts);
			Cur = FVector2D(A[2], A[3]);
			break;
		}
		case TEXT('A'):
		{
			for (int32 I = 0; I < 7; ++I) if (!Number(A[I])) return false;
			if (OutLines.IsEmpty()) Begin(Cur);
			TArray<FVector2D> Pts;
			const FVector2D End(A[5], A[6]);
			Arc(Cur, A[0], A[1], A[2], A[3] != 0., A[4] != 0., End, Pts);
			OutLines.Last().Append(Pts);
			Cur = End;
			break;
		}
		default:
			return false; // relative commands and the rest are not used by these designs
		}
	}
	return OutLines.Num() > 0;
}

TArray<int32> FRobotInsignia::Triangulate(const TArray<FVector2D>& In)
{
	TArray<int32> Out;
	TArray<int32> V;
	for (int32 I = 0; I < In.Num(); ++I) if (V.IsEmpty() || !In[I].Equals(In[V.Last()], 1e-6)) V.Add(I);
	while (V.Num() > 1 && In[V[0]].Equals(In[V.Last()], 1e-6)) V.Pop();
	if (V.Num() < 3) return Out;
	double Area = 0.;
	for (int32 I = 0; I < V.Num(); ++I)
	{
		const FVector2D& A = In[V[I]];
		const FVector2D& B = In[V[(I + 1) % V.Num()]];
		Area += A.X * B.Y - B.X * A.Y;
	}
	if (FMath::Abs(Area) < 1e-9) return Out;
	const double Sign = Area > 0. ? 1. : -1.;
	auto Inside = [Sign](const FVector2D& P, const FVector2D& A, const FVector2D& B, const FVector2D& C)
	{
		return Sign * Cross(A, B, P) >= -1e-9 && Sign * Cross(B, C, P) >= -1e-9 && Sign * Cross(C, A, P) >= -1e-9;
	};
	for (int32 Guard = 0; V.Num() > 3 && Guard < 4096; ++Guard)
	{
		bool bCut = false;
		for (int32 I = 0; I < V.Num() && !bCut; ++I)
		{
			const int32 Ia = V[(I + V.Num() - 1) % V.Num()], Ib = V[I], Ic = V[(I + 1) % V.Num()];
			if (Sign * Cross(In[Ia], In[Ib], In[Ic]) <= 1e-9) continue; // a reflex or flat corner is no ear
			bool bEmpty = true;
			for (const int32 J : V)
				if (J != Ia && J != Ib && J != Ic && Inside(In[J], In[Ia], In[Ib], In[Ic])) { bEmpty = false; break; }
			if (!bEmpty) continue;
			Out.Append({ Ia, Ib, Ic });
			V.RemoveAt(I);
			bCut = true;
		}
		if (bCut) continue;
		// no ear: drop a flat corner if there is one, otherwise the outline crosses itself and the rest stays empty
		bool bDropped = false;
		for (int32 I = 0; I < V.Num() && !bDropped; ++I)
			if (FMath::Abs(Cross(In[V[(I + V.Num() - 1) % V.Num()]], In[V[I]], In[V[(I + 1) % V.Num()]])) <= 1e-9) { V.RemoveAt(I); bDropped = true; }
		if (!bDropped) break;
	}
	if (V.Num() == 3 && Sign * Cross(In[V[0]], In[V[1]], In[V[2]]) > 1e-9) Out.Append({ V[0], V[1], V[2] });
	return Out;
}

void FRobotInsignia::Rank(UCanvas& Canvas, int32 Rank, float X, float Y, float Size, float Alpha)
{
	if (Rank < 0) return;
	FPen P = PenAt(X, Y, Size, Alpha);
	switch (FMath::Min(Rank, 20))
	{
	case 0: P.Alpha *= 0.7f; Chevrons(P, { 12. }, Steel, true); break; // Recruit: a dashed chevron
	case 1: Chevrons(P, { 12. }, Steel); break;
	case 2: Chevrons(P, { 9., 14. }, Steel); break;
	case 3: Chevrons(P, { 7., 12., 17. }, Steel); break;
	case 4: Chevrons(P, { 6., 11. }, Bronze); Rockers(P, { 20. }, Bronze); break;
	case 5: Chevrons(P, { 4., 9., 14. }, Bronze); Rockers(P, { 22. }, Bronze); break;
	case 6: Chevrons(P, { 4., 8., 12. }, Bronze); Rockers(P, { 21., 25. }, Bronze); break;
	case 7: P.Box(13., 5., 4., 8., Silver); P.Box(13., 17., 4., 8., Silver); break; // Warrant officer: a split bar
	case 8: P.Box(13., 5., 4., 20., Silver); break;
	case 9: P.Box(9., 5., 4., 20., Silver); P.Box(17., 5., 4., 20., Silver); break;
	case 10: P.Box(6., 5., 4., 20., Silver); P.Box(13., 5., 4., 20., Silver); P.Box(20., 5., 4., 20., Silver); break;
	case 11: Rhombi(P, { 15. }, 6.); break;
	case 12: Rhombi(P, { 9.5, 20.5 }, 4.5); break;
	case 13: Rhombi(P, { 6., 15., 24. }, 3.4); break;
	case 14: P.Star(FVector2D(15., 15.), 10., Gold); break;
	case 15: P.Star(FVector2D(8.5, 15.), 6.5, Gold); P.Star(FVector2D(21.5, 15.), 6.5, Gold); break;
	case 16: // Marshal: a star in a wreath
		P.Star(FVector2D(15., 14.), 8., Gold);
		P.Path(TEXT("M6 24 Q2 15 7 6"), Gold, 2.);
		P.Path(TEXT("M24 24 Q28 15 23 6"), Gold, 2.);
		break;
	case 17: Wings(P, Gold, -1.); break;
	case 18: Wings(P, Gold, 3.); P.Star(FVector2D(15., 9.), 5., Gold); break;
	case 19: Wings(P, Gold, 4.); P.Circle(FVector2D(15., 10.), 6.5, FLinearColor::Transparent, Gold, 1.6); P.Star(FVector2D(15., 10.), 4.5, Gold); break;
	default: Wings(P, Iron, 4.); P.Path(TEXT("M9 14 V7 L12 10 L15 5 L18 10 L21 7 V14 Z"), Ember); break; // Iron Legend: an ember crown
	}
	P.Submit(Canvas);
}

FLinearColor FRobotInsignia::AwardColor(ERobotMatchAward Kind, int32 Tier)
{
	if (Tier >= 3) return Gold;
	if (Tier == 2) return Silver;
	if (Tier == 1) return Bronze;
	return Kind == ERobotMatchAward::MVP || Kind == ERobotMatchAward::Immortal ? Gold : Silver;
}

void FRobotInsignia::Award(UCanvas& Canvas, ERobotMatchAward Kind, int32 Tier, float X, float Y, float Size, float Alpha)
{
	FPen P = PenAt(X, Y, Size, Alpha);
	const FLinearColor C = AwardColor(Kind, Tier);
	const bool bGoldMedal = Tier <= 0 && C.Equals(Gold);
	P.Circle(FVector2D(15., 15.), 13.5, bGoldMedal ? GoldFill : RingFill, C, 2.);
	switch (Kind)
	{
	case ERobotMatchAward::MVP: P.Path(TEXT("M8 20 V11 L12 15 L15 8.5 L18 15 L22 11 V20 Z"), C); break;
	case ERobotMatchAward::Immortal:
		P.Path(TEXT("M15 6.5 L22 9 V14.5 C22 19 19 22 15 23.5 C11 22 8 19 8 14.5 V9 Z"), C, 2.);
		P.Path(TEXT("M11.5 15 L14 17.5 L18.5 12.5"), C, 2.);
		break;
	case ERobotMatchAward::Assassin:
		P.Circle(FVector2D(15., 15.), 6., FLinearColor::Transparent, C, 2., 28);
		P.Path(TEXT("M15 5 V10 M15 20 V25 M5 15 H10 M20 15 H25"), C, 2.);
		break;
	case ERobotMatchAward::Wrecker: P.Path(TEXT("M15 6 L17 12 L23 10 L19 15 L24 19 L17.5 18.5 L16 24 L13 18.5 L7 20 L11 15 L6.5 10.5 L13 12 Z"), C); break;
	case ERobotMatchAward::Surgeon:
		P.Path(TEXT("M9 21 L17 13"), C, 2.2);
		P.Path(TEXT("M17 13 A4 4 0 1 1 21 9 L19 11"), C, 2.2);
		break;
	case ERobotMatchAward::Guardian:
		P.Path(TEXT("M11 23 V7"), C, 2.2);
		P.Path(TEXT("M11 8 H21 L18 11.5 L21 15 H11 Z"), C);
		break;
	case ERobotMatchAward::Conqueror:
		P.Path(TEXT("M9 23 V7"), C, 2.2);
		P.Path(TEXT("M9 8 H19 L16 11.5 L19 15 H9 Z"), C);
		P.Path(TEXT("M21 23 V17 M18.5 19.5 L21 17 L23.5 19.5"), C, 2.);
		break;
	case ERobotMatchAward::Wingman:
		P.Circle(FVector2D(12., 15.), 5., FLinearColor::Transparent, C, 2., 24);
		P.Circle(FVector2D(18., 15.), 5., FLinearColor::Transparent, C, 2., 24);
		break;
	case ERobotMatchAward::Marksman:
		P.Circle(FVector2D(15., 15.), 7.5, FLinearColor::Transparent, C, 1.8, 32);
		P.Path(TEXT("M15 6 V11 M15 19 V24 M6 15 H11 M19 15 H24"), C, 1.8);
		P.Circle(FVector2D(15., 15.), 1.8, Scope, FLinearColor::Transparent, 0., 12);
		break;
	case ERobotMatchAward::FirstStrike: P.Path(TEXT("M17 6 L10 16.5 H15 L13 24 L20.5 13 H15.5 Z"), C); break;
	case ERobotMatchAward::Streak: P.Path(TEXT("M15 6 C19 10.5 21 13.5 21 17.5 A6 6 0 0 1 9 17.5 C9 14.5 11 12.5 12.5 10.5 C13 13 14 14 15 14.5 C15.5 11.5 15.5 9 15 6 Z"), C); break;
	case ERobotMatchAward::MultiKill:
		P.Path(TEXT("M8 10 L14 20 M14 10 L8 20"), C, 2.);
		P.Path(TEXT("M17 11 C17 8.5 22 8.5 22 11 C22 13.5 17 16 17 20 H22.5"), C, 2.);
		break;
	case ERobotMatchAward::LastStanding: P.Path(TEXT("M15 7 V23 M11 11 L15 7 L19 11 M8 23 H22"), C, 2.); break;
	case ERobotMatchAward::HeldLine:
		P.Path(TEXT("M7 9 H23 V21 H7 Z"), C, 1.8);
		P.Path(TEXT("M7 13 H23 M7 17 H23 M12 9 V13 M18 9 V13 M15 13 V17 M10 17 V21 M20 17 V21"), C, 1.8);
		break;
	default: break;
	}
	P.Submit(Canvas);
}

void FRobotInsignia::Bot(UCanvas& Canvas, float X, float Y, float Size, const FLinearColor& Color)
{
	FPen P = PenAt(X, Y, Size, 1.f);
	P.Path(TEXT("M8 8 H22 V22 H8 Z"), Color, 1.8);
	P.Path(TEXT("M11 5 V8 M15 5 V8 M19 5 V8 M11 22 V25 M15 22 V25 M19 22 V25 M5 11 H8 M5 15 H8 M5 19 H8 M22 11 H25 M22 15 H25 M22 19 H25"), Color, 1.8);
	P.Submit(Canvas);
}

FLinearColor FRobotInsignia::PromotedColor() { return Green; }

void FRobotInsignia::Disc(UCanvas& Canvas, float Cx, float Cy, float R, const FLinearColor& Color)
{
	FPen P;
	P.Origin = FVector2D(Cx, Cy);
	P.Circle(FVector2D::ZeroVector, R, Color, FLinearColor::Transparent, 0., 32);
	P.Submit(Canvas);
}

void FRobotInsignia::Promoted(UCanvas& Canvas, float X, float Y, float Size)
{
	FPen P;
	P.Origin = FVector2D(X, Y);
	P.K = Size / 16.;
	P.Path(TEXT("M8 2 L14 11 H10 V15 H6 V11 H2 Z"), Green);
	P.Submit(Canvas);
}
