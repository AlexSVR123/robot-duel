#include "RobotPartOutline.h"

// Everything lives inside the namespace, so a short helper name here can never be confused
// with a type or function of the same name in an engine header.
namespace RobotPartOutline
{
namespace
{
	/** Positions closer than this are one point; also the bias that settles exactly shared edges. */
	const double Tiny = .001;
	/** Ends of neighbouring boundary pieces are computed separately and meet within this distance. */
	const double Join = .75;

	double Dot2(const FVector2D& A, const FVector2D& B) { return A.X * B.X + A.Y * B.Y; }
	double Len2(const FVector2D& A) { return FMath::Sqrt(A.X * A.X + A.Y * A.Y); }
	double DistSq2(const FVector2D& A, const FVector2D& B) { return (A.X - B.X) * (A.X - B.X) + (A.Y - B.Y) * (A.Y - B.Y); }
	double Cross2(const FVector2D& A, const FVector2D& B, const FVector2D& C)
	{
		return (B.X - A.X) * (C.Y - A.Y) - (B.Y - A.Y) * (C.X - A.X);
	}
	FVector2D Unit2(const FVector2D& A)
	{
		const double L = Len2(A);
		return L > 1e-12 ? FVector2D(A.X / L, A.Y / L) : FVector2D(0., 0.);
	}
	/** Outward side of an edge with direction D, for the winding Hull returns. */
	FVector2D Outward(const FVector2D& D) { return FVector2D(D.Y, -D.X); }
	FPoint Mix(const FPoint& A, const FPoint& B, double T)
	{
		FPoint Out;
		Out.Screen = A.Screen + (B.Screen - A.Screen) * T;
		Out.World = A.World + (B.World - A.World) * T;
		return Out;
	}

	struct FConvex
	{
		TArray<FVector2D> Corner, Normal;
		double MinX = 0., MinY = 0., MaxX = 0., MaxY = 0.;
	};

	struct FSpan
	{
		FPoint A, B;
		bool bUsed = false;
	};

	/** Drops repeated points and points that lie on the straight line between their neighbours. */
	void Tidy(FLoop& Loop)
	{
		TArray<FPoint>& P = Loop.Points;
		for (int32 I = P.Num() - 1; I > 0; --I)
			if (DistSq2(P[I].Screen, P[I - 1].Screen) < .04) P.RemoveAt(I);
		if (Loop.bClosed && P.Num() > 1 && DistSq2(P[0].Screen, P.Last().Screen) < .04) P.Pop();
		for (int32 I = P.Num() - 1; I >= 0 && P.Num() > 3; --I)
		{
			if (!Loop.bClosed && (I == 0 || I == P.Num() - 1)) continue;
			const FVector2D& A = P[(I + P.Num() - 1) % P.Num()].Screen;
			const FVector2D& B = P[(I + 1) % P.Num()].Screen;
			const double Base = Len2(B - A);
			// Distance from the chord, and still between its ends: a reversal is a real corner.
			if (Base > 1e-9 && FMath::Abs(Cross2(A, B, P[I].Screen)) / Base < .15 && Dot2(P[I].Screen - A, B - P[I].Screen) > 0.)
				P.RemoveAt(I);
		}
	}
}

double Area(const TArray<FPoint>& Polygon)
{
	double Sum = 0.;
	for (int32 I = 0; I < Polygon.Num(); ++I)
	{
		const FVector2D& A = Polygon[I].Screen;
		const FVector2D& B = Polygon[(I + 1) % Polygon.Num()].Screen;
		Sum += A.X * B.Y - B.X * A.Y;
	}
	return Sum * .5;
}

TArray<FPoint> Hull(TArray<FPoint> Points)
{
	Points.Sort([](const FPoint& A, const FPoint& B)
	{
		return A.Screen.X == B.Screen.X ? A.Screen.Y < B.Screen.Y : A.Screen.X < B.Screen.X;
	});
	TArray<FPoint> Out;
	for (const FPoint& P : Points)
	{
		while (Out.Num() > 1 && Cross2(Out[Out.Num() - 2].Screen, Out.Last().Screen, P.Screen) <= 1e-9) Out.Pop();
		Out.Add(P);
	}
	const int32 Lower = Out.Num();
	for (int32 I = Points.Num() - 2; I >= 0; --I)
	{
		while (Out.Num() > Lower && Cross2(Out[Out.Num() - 2].Screen, Out.Last().Screen, Points[I].Screen) <= 1e-9) Out.Pop();
		Out.Add(Points[I]);
	}
	if (Out.Num() > 1) Out.Pop();
	for (int32 I = Out.Num() - 1; I >= 0 && Out.Num() > 1; --I)
		if (DistSq2(Out[I].Screen, Out[(I + 1) % Out.Num()].Screen) < Tiny * Tiny) Out.RemoveAt(I);
	if (Out.Num() < 3 || Area(Out) <= 1e-6) Out.Reset();
	return Out;
}

TArray<FPoint> Grow(const TArray<FPoint>& Convex, double Pixels)
{
	const int32 N = Convex.Num();
	if (N < 3 || !(Pixels > 0.)) return Convex;
	TArray<FPoint> Out;
	Out.Reserve(N * 2);
	for (int32 I = 0; I < N; ++I)
	{
		const FPoint& P = Convex[I];
		const FVector2D In = Unit2(P.Screen - Convex[(I + N - 1) % N].Screen);
		const FVector2D Away = Unit2(Convex[(I + 1) % N].Screen - P.Screen);
		const FVector2D N0 = Outward(In), N1 = Outward(Away);
		// The true corner of the moved edges lies Pixels / cos(half turn) away. Past twice the
		// distance it is cut by a short third edge, which keeps the shape convex.
		const double Spread = 1. + Dot2(N0, N1);
		FPoint Moved = P;
		if (Spread > .5)
		{
			Moved.Screen = P.Screen + (N0 + N1) * (Pixels / Spread);
			Out.Add(Moved);
		}
		else
		{
			Moved.Screen = P.Screen + (N0 + In) * Pixels;
			Out.Add(Moved);
			Moved.Screen = P.Screen + (N1 - Away) * Pixels;
			Out.Add(Moved);
		}
	}
	return Out;
}

TArray<FLoop> Union(const TArray<TArray<FPoint>>& Convex, double MinArea)
{
	TArray<FConvex> Shapes;
	Shapes.Reserve(Convex.Num());
	for (const TArray<FPoint>& Source : Convex)
	{
		FConvex Shape;
		const int32 N = Source.Num();
		for (int32 I = 0; I < N; ++I)
		{
			const FVector2D& A = Source[I].Screen;
			Shape.Corner.Add(A);
			Shape.Normal.Add(Outward(Unit2(Source[(I + 1) % N].Screen - A)));
			if (I == 0) { Shape.MinX = Shape.MaxX = A.X; Shape.MinY = Shape.MaxY = A.Y; }
			Shape.MinX = FMath::Min(Shape.MinX, A.X); Shape.MaxX = FMath::Max(Shape.MaxX, A.X);
			Shape.MinY = FMath::Min(Shape.MinY, A.Y); Shape.MaxY = FMath::Max(Shape.MaxY, A.Y);
		}
		Shapes.Add(Shape);
	}

	// Every edge keeps only what lies outside all the other shapes. What remains is the boundary
	// of the union, still running in each shape's own direction.
	TArray<FSpan> Spans;
	TArray<FVector2D> Keep, Next;
	for (int32 I = 0; I < Convex.Num(); ++I)
	{
		const int32 N = Convex[I].Num();
		if (N < 3) continue;
		for (int32 E = 0; E < N; ++E)
		{
			const FPoint& A = Convex[I][E];
			const FPoint& B = Convex[I][(E + 1) % N];
			const FVector2D D = B.Screen - A.Screen;
			const double Len = Len2(D);
			if (Len < Tiny) continue;
			const double MinX = FMath::Min(A.Screen.X, B.Screen.X) - Tiny, MaxX = FMath::Max(A.Screen.X, B.Screen.X) + Tiny;
			const double MinY = FMath::Min(A.Screen.Y, B.Screen.Y) - Tiny, MaxY = FMath::Max(A.Screen.Y, B.Screen.Y) + Tiny;
			Keep.Reset();
			Keep.Add(FVector2D(0., 1.));
			for (int32 J = 0; J < Shapes.Num() && Keep.Num() > 0; ++J)
			{
				const FConvex& Other = Shapes[J];
				if (J == I || Other.Corner.Num() < 3 || MaxX < Other.MinX || MinX > Other.MaxX || MaxY < Other.MinY || MinY > Other.MaxY) continue;
				// Two shapes can share an edge exactly. The earlier shape owns it: its copy counts
				// as outside the later shape, the later shape's copy as inside the earlier one.
				const double Bias = J < I ? Tiny : -Tiny;
				double Enter = 0., Leave = 1.;
				bool bOutside = false;
				for (int32 K = 0; K < Other.Corner.Num() && !bOutside; ++K)
				{
					const double Rate = Dot2(Other.Normal[K], D);
					const bool bParallel = FMath::Abs(Rate) < 1e-12;
					// Back to back, the shared edge is inside the union and neither copy remains.
					const bool bFacing = bParallel && Dot2(Other.Normal[K], Outward(D)) < 0.;
					const double Side = Dot2(Other.Normal[K], A.Screen - Other.Corner[K]) - (bFacing ? Tiny : Bias);
					if (bParallel) bOutside = Side > 0.;
					else
					{
						if (Rate > 0.) Leave = FMath::Min(Leave, -Side / Rate);
						else Enter = FMath::Max(Enter, -Side / Rate);
						bOutside = Enter >= Leave;
					}
				}
				if (bOutside) continue;
				Next.Reset();
				for (const FVector2D& Range : Keep)
				{
					if (FMath::Min(Range.Y, Enter) > Range.X) Next.Add(FVector2D(Range.X, FMath::Min(Range.Y, Enter)));
					if (Range.Y > FMath::Max(Range.X, Leave)) Next.Add(FVector2D(FMath::Max(Range.X, Leave), Range.Y));
				}
				Keep = Next;
			}
			for (const FVector2D& Range : Keep)
				if ((Range.Y - Range.X) * Len >= .25)
				{
					FSpan Span;
					Span.A = Mix(A, B, Range.X);
					Span.B = Mix(A, B, Range.Y);
					Spans.Add(Span);
				}
		}
	}

	// Join the pieces end to start. All shapes wind the same way, so one piece leaves each joint.
	TArray<FLoop> Loops;
	for (int32 Start = 0; Start < Spans.Num(); ++Start)
	{
		if (Spans[Start].bUsed) continue;
		Spans[Start].bUsed = true;
		FLoop Loop;
		Loop.bClosed = false;
		Loop.Points.Add(Spans[Start].A);
		Loop.Points.Add(Spans[Start].B);
		for (int32 Guard = 0; Guard <= Spans.Num() && !Loop.bClosed; ++Guard)
		{
			const FVector2D End = Loop.Points.Last().Screen;
			int32 Best = INDEX_NONE;
			double BestDistance = Join * Join;
			for (int32 K = 0; K < Spans.Num(); ++K)
				if (!Spans[K].bUsed && DistSq2(Spans[K].A.Screen, End) <= BestDistance)
				{
					BestDistance = DistSq2(Spans[K].A.Screen, End);
					Best = K;
				}
			// Back at the start, unless a piece that begins even nearer continues the boundary:
			// a few very short pieces must not be mistaken for a finished loop.
			const double Home = Loop.Points.Num() > 2 ? DistSq2(End, Loop.Points[0].Screen) : Join * Join * 2.;
			if (Home <= Join * Join && (Best == INDEX_NONE || Home <= BestDistance))
			{
				Loop.Points.Pop();
				Loop.bClosed = true;
				break;
			}
			if (Best == INDEX_NONE) break;
			Spans[Best].bUsed = true;
			Loop.Points.Add(Spans[Best].B);
		}
		// A chain that did not close may have been entered in the middle: extend it backwards too.
		for (int32 Guard = 0; Guard <= Spans.Num() && !Loop.bClosed; ++Guard)
		{
			const FVector2D Begin = Loop.Points[0].Screen;
			int32 Best = INDEX_NONE;
			double BestDistance = Join * Join;
			for (int32 K = 0; K < Spans.Num(); ++K)
				if (!Spans[K].bUsed && DistSq2(Spans[K].B.Screen, Begin) <= BestDistance)
				{
					BestDistance = DistSq2(Spans[K].B.Screen, Begin);
					Best = K;
				}
			if (Best == INDEX_NONE) break;
			Spans[Best].bUsed = true;
			Loop.Points.Insert(Spans[Best].A, 0);
		}
		Tidy(Loop);
		if (Loop.bClosed)
		{
			// A hole winds the other way and has a negative area.
			if (Loop.Points.Num() < 3 || Area(Loop.Points) < FMath::Max(MinArea, 1e-6)) continue;
		}
		else
		{
			double Total = 0.;
			for (int32 I = 0; I + 1 < Loop.Points.Num(); ++I) Total += Len2(Loop.Points[I + 1].Screen - Loop.Points[I].Screen);
			if (Loop.Points.Num() < 2 || Total * Total < FMath::Max(MinArea, 1e-6) * 4.) continue;
		}
		Loops.Add(Loop);
	}
	return Loops;
}

FLoop Weld(const FLoop& Loop, double MinEdge)
{
	FLoop Out = Loop;
	TArray<FPoint>& P = Out.Points;
	while (P.Num() > 4)
	{
		int32 Short = INDEX_NONE;
		double Best = MinEdge * MinEdge;
		const int32 Edges = Out.bClosed ? P.Num() : P.Num() - 1;
		for (int32 I = 0; I < Edges; ++I)
		{
			// The two ends of an open chain stay where they are.
			if (!Out.bClosed && (I == 0 || I + 2 == P.Num())) continue;
			const double D = DistSq2(P[I].Screen, P[(I + 1) % P.Num()].Screen);
			if (D < Best) { Best = D; Short = I; }
		}
		if (Short == INDEX_NONE) break;
		const int32 Next = (Short + 1) % P.Num();
		P[Short] = Mix(P[Short], P[Next], .5);
		P.RemoveAt(Next);
	}
	Tidy(Out);
	return Out;
}

FLoop Round(const FLoop& Loop, double Radius)
{
	const int32 N = Loop.Points.Num();
	if (N < 3 || !(Radius > 0.)) return Loop;
	FLoop Out;
	Out.bClosed = Loop.bClosed;
	Out.Points.Reserve(N * 5);
	for (int32 I = 0; I < N; ++I)
	{
		const FPoint& P = Loop.Points[I];
		if (!Loop.bClosed && (I == 0 || I == N - 1)) { Out.Points.Add(P); continue; }
		const FPoint& A = Loop.Points[(I + N - 1) % N];
		const FPoint& B = Loop.Points[(I + 1) % N];
		const double Before = Len2(P.Screen - A.Screen), After = Len2(B.Screen - P.Screen);
		// Each corner may use a little less than half of an edge, so two neighbours never meet.
		const double Cut = FMath::Min(Radius, FMath::Min(Before, After) * .45);
		if (Cut < .75 || Dot2(Unit2(P.Screen - A.Screen), Unit2(B.Screen - P.Screen)) > .985) { Out.Points.Add(P); continue; }
		const FPoint From = Mix(P, A, Cut / Before), To = Mix(P, B, Cut / After);
		for (int32 K = 0; K <= 4; ++K)
		{
			const double T = K * .25;
			Out.Points.Add(Mix(Mix(From, P, T), Mix(P, To, T), T));
		}
	}
	return Out;
}

FLoop Resample(const FLoop& Loop, double Step)
{
	const int32 N = Loop.Points.Num();
	if (N < 2 || !(Step > 0.)) return Loop;
	FLoop Out;
	Out.bClosed = Loop.bClosed;
	const int32 Edges = Loop.bClosed ? N : N - 1;
	for (int32 I = 0; I < Edges; ++I)
	{
		const FPoint& A = Loop.Points[I];
		const FPoint& B = Loop.Points[(I + 1) % N];
		const double Pieces = FMath::Min(64., FMath::Max(1., Len2(B.Screen - A.Screen) / Step));
		const int32 Count = int32(Pieces) + (Pieces > double(int32(Pieces)) ? 1 : 0);
		for (int32 K = 0; K < Count; ++K) Out.Points.Add(Mix(A, B, double(K) / double(Count)));
	}
	if (!Loop.bClosed) Out.Points.Add(Loop.Points.Last());
	return Out;
}
}
