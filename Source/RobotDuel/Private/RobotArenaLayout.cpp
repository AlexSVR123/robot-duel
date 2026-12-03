#include "RobotArenaLayout.h"

const TCHAR* FRobotArenaLayout::Classic = TEXT("classic");

const FMapDef& FRobotArenaLayout::Find(const FRobotDuelData& D, const FString& Id)
{
	if (IsClassic(Id)) return D.Arena;
	const FMapDef* M = D.ArenaLayouts.Find(Id);
	return M ? *M : D.Arena;
}

bool FRobotArenaLayout::Has(const FRobotDuelData& D, const FString& Id)
{
	return IsClassic(Id) || D.ArenaLayouts.Contains(Id);
}

TArray<FString> FRobotArenaLayout::Ids(const FRobotDuelData& D)
{
	TArray<FString> Out;
	for (const TPair<FString, FMapDef>& P : D.ArenaLayouts) if (!IsClassic(P.Key)) Out.Add(P.Key);
	Out.Sort();
	Out.Insert(Classic, 0);
	return Out;
}

FString FRobotArenaLayout::Name(const FRobotDuelData& D, const FString& Id)
{
	if (IsClassic(Id)) return TEXT("Classic arena");
	const FMapDef* M = D.ArenaLayouts.Find(Id);
	return M && !M->Name.IsEmpty() ? M->Name : Id;
}

int32 FRobotArenaLayout::KitIndex(const FRobotDuelData& D, const FString& IdOrIndex)
{
	if (IdOrIndex.IsEmpty()) return INDEX_NONE;
	if (IdOrIndex.IsNumeric())
	{
		const int32 I = FCString::Atoi(*IdOrIndex);
		return D.KitPresets.IsValidIndex(I) ? I : INDEX_NONE;
	}
	for (int32 I = 0; I < D.KitPresets.Num(); ++I) if (D.KitPresets[I].Id == IdOrIndex) return I;
	return INDEX_NONE;
}

const FWarZone* FRobotArenaLayout::Mark(const FMapDef& M, const FString& MarkName)
{
	for (const FWarZone& Z : M.Marks) if (Z.Name == MarkName) return &Z;
	return nullptr;
}

namespace
{
	/** The block's own axes in (x, z): X = (sin yaw, cos yaw), Y = (cos yaw, -sin yaw). */
	void Axes(const FRobotArenaLayout::FBlock& B, FVector2D& U, FVector2D& V)
	{
		const float Y = FMath::DegreesToRadians(B.YawDeg);
		U = FVector2D(FMath::Sin(Y), FMath::Cos(Y));
		V = FVector2D(FMath::Cos(Y), -FMath::Sin(Y));
	}

	FVector2D Local(const FRobotArenaLayout::FBlock& B, const FVector2D& P)
	{
		FVector2D U, V;
		Axes(B, U, V);
		const FVector2D D = P - B.C;
		return FVector2D(FVector2D::DotProduct(D, U), FVector2D::DotProduct(D, V));
	}

	/** Separating axes: does the block overlap the square of half size H round (x, z), sides along x and z? */
	bool OverlapsSquare(const FRobotArenaLayout::FBlock& B, const FVector2D& P, float H)
	{
		FVector2D U, V;
		Axes(B, U, V);
		const FVector2D Corners[4] = { B.C + U * B.Half.X + V * B.Half.Y, B.C + U * B.Half.X - V * B.Half.Y, B.C - U * B.Half.X - V * B.Half.Y, B.C - U * B.Half.X + V * B.Half.Y };
		const FVector2D Square[4] = { P + FVector2D(-H, -H), P + FVector2D(H, -H), P + FVector2D(H, H), P + FVector2D(-H, H) };
		const FVector2D Tests[4] = { FVector2D(1.f, 0.f), FVector2D(0.f, 1.f), U, V };
		for (const FVector2D& Ax : Tests)
		{
			float A0 = TNumericLimits<float>::Max(), A1 = -TNumericLimits<float>::Max(), B0 = A0, B1 = A1;
			for (const FVector2D& C : Corners) { const float T = FVector2D::DotProduct(C, Ax); A0 = FMath::Min(A0, T); A1 = FMath::Max(A1, T); }
			for (const FVector2D& C : Square) { const float T = FVector2D::DotProduct(C, Ax); B0 = FMath::Min(B0, T); B1 = FMath::Max(B1, T); }
			if (A1 < B0 || B1 < A0) return false;
		}
		return true;
	}
}

TArray<FRobotArenaLayout::FBlock> FRobotArenaLayout::Blocks(const FMapDef& M)
{
	TArray<FBlock> Out;
	// ARobotArena::Build: pillars Solid(3 x 3 x PH, yaw 45) with PH = 7 m in the arena
	for (const FVector2D& P : M.Pillars)
	{
		FBlock B; B.C = P; B.Half = FVector2D(1.5f, 1.5f); B.YawDeg = 45.f; B.Lo = 0.f; B.Hi = 7.f;
		Out.Add(B);
	}
	// low walls: Solid(1 x Length x 1.6, yaw Rot)
	for (const FMapWall& W : M.LowWalls)
	{
		FBlock B; B.C = FVector2D(W.X, W.Z); B.Half = FVector2D(0.5f, W.Length * 0.5f); B.YawDeg = W.Rot; B.Lo = 0.f; B.Hi = 1.6f;
		Out.Add(B);
	}
	// containers: one Solid(2.5 x 6.1 x 2.6) per level, each level Twist degrees further round
	for (const FMapContainer& C : M.Containers)
		for (int32 K = 0; K < FMath::Max(1, C.Height); ++K)
		{
			FBlock B; B.C = FVector2D(C.X, C.Z); B.Half = FVector2D(1.25f, 3.05f); B.YawDeg = C.Rot + K * C.Twist; B.Lo = 2.6f * K; B.Hi = 2.6f * (K + 1);
			Out.Add(B);
		}
	return Out;
}

bool FRobotArenaLayout::SightBlocked(const TArray<FBlock>& Solids, const FVector& A, const FVector& B)
{
	for (const FBlock& K : Solids)
	{
		// slab test in the block's own frame: two ground axes and the height
		const FVector2D La = Local(K, FVector2D(A.X, A.Y)), Lb = Local(K, FVector2D(B.X, B.Y));
		const float From[3] = { float(La.X), float(La.Y), float(A.Z) }, To[3] = { float(Lb.X), float(Lb.Y), float(B.Z) };
		const float Lo[3] = { float(-K.Half.X), float(-K.Half.Y), K.Lo }, Hi[3] = { float(K.Half.X), float(K.Half.Y), K.Hi };
		float T0 = 0.f, T1 = 1.f;
		bool bMiss = false;
		for (int32 I = 0; I < 3 && !bMiss; ++I)
		{
			const float D = To[I] - From[I];
			if (FMath::Abs(D) < 1.e-6f) { bMiss = From[I] < Lo[I] || From[I] > Hi[I]; continue; }
			float Ta = (Lo[I] - From[I]) / D, Tb = (Hi[I] - From[I]) / D;
			if (Ta > Tb) Swap(Ta, Tb);
			T0 = FMath::Max(T0, Ta); T1 = FMath::Min(T1, Tb);
			bMiss = T0 > T1;
		}
		if (!bMiss) return true;
	}
	return false;
}

bool FRobotArenaLayout::NearBlock(const TArray<FBlock>& Solids, const FVector2D& P, float Pad, float MinHeight)
{
	for (const FBlock& K : Solids)
	{
		if (K.Hi <= MinHeight) continue;
		const FVector2D L = Local(K, P);
		const float Ex = FMath::Max(0.f, float(FMath::Abs(L.X) - K.Half.X)), Ey = FMath::Max(0.f, float(FMath::Abs(L.Y) - K.Half.Y));
		if (FMath::Sqrt(Ex * Ex + Ey * Ey) <= Pad) return true;
	}
	return false;
}

float FRobotArenaLayout::RouteLength(const FMapDef& M, const TArray<FBlock>& Solids, const FVector2D& A, const FVector2D& B)
{
	// as ARobotArena::Build asks FRobotNav for it: Edge = radius + 2.5 m, 2.5 m cells, closed outside radius - 2.5 m,
	// then RefineFromCollision closes a cell when a box of cell / 2 + 0.65 m to each side, 0.6 - 2.9 m above the floor, meets a solid
	const float Cell = 2.5f, Edge = M.Radius + 2.5f, Box = Cell * 0.5f + 0.65f, Ring = FMath::Max(1.f, M.Radius - 2.5f);
	const int32 N = FMath::CeilToInt(2.f * Edge / Cell);
	auto Centre = [&](int32 I, int32 J) { return FVector2D(-Edge + (J + 0.5f) * Cell, -Edge + (I + 0.5f) * Cell); }; // I along z, J along x
	TArray<uint8> Solid;
	Solid.SetNumZeroed(N * N);
	for (int32 J = 0; J < N; ++J)
		for (int32 I = 0; I < N; ++I)
		{
			const FVector2D P = Centre(I, J);
			bool bSolid = P.SizeSquared() > Ring * Ring;
			for (int32 K = 0; K < Solids.Num() && !bSolid; ++K)
				bSolid = Solids[K].Hi > 0.6f && Solids[K].Lo < 2.9f && OverlapsSquare(Solids[K], P, Box);
			Solid[J * N + I] = bSolid ? 1 : 0;
		}
	auto CellOf = [&](const FVector2D& P) { return FIntPoint(FMath::FloorToInt((P.Y + Edge) / Cell), FMath::FloorToInt((P.X + Edge) / Cell)); };
	auto IsSolid = [&](int32 I, int32 J) { return I < 0 || J < 0 || I >= N || J >= N || Solid[J * N + I] != 0; };
	const FIntPoint S = CellOf(A), E = CellOf(B);
	if (IsSolid(S.X, S.Y) || IsSolid(E.X, E.Y)) return -1.f;
	// Dijkstra in eight directions, no corner cutting (FNavGrid::Find)
	TArray<float> Dist;
	Dist.Init(TNumericLimits<float>::Max(), N * N);
	struct FOpen { float D; int32 C; bool operator<(const FOpen& O) const { return D < O.D; } };
	TArray<FOpen> Open;
	Dist[S.Y * N + S.X] = 0.f;
	Open.HeapPush(FOpen{ 0.f, S.Y * N + S.X });
	static const int32 Di[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, Dj[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
	while (Open.Num())
	{
		FOpen Cur;
		Open.HeapPop(Cur, EAllowShrinking::No);
		if (Cur.D > Dist[Cur.C]) continue;
		const int32 Ci = Cur.C % N, Cj = Cur.C / N;
		if (Ci == E.X && Cj == E.Y) return Cur.D;
		for (int32 K = 0; K < 8; ++K)
		{
			const int32 Ni = Ci + Di[K], Nj = Cj + Dj[K];
			if (IsSolid(Ni, Nj)) continue;
			if (K >= 4 && (IsSolid(Ci + Di[K], Cj) || IsSolid(Ci, Cj + Dj[K]))) continue;
			const float Nd = Cur.D + (K >= 4 ? 1.4142f : 1.f) * Cell;
			if (Nd >= Dist[Nj * N + Ni]) continue;
			Dist[Nj * N + Ni] = Nd;
			Open.HeapPush(FOpen{ Nd, Nj * N + Ni });
		}
	}
	return -1.f;
}
