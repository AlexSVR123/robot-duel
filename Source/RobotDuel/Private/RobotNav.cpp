#include "RobotNav.h"
#include "RobotArena.h"
#include "RobotPawn.h"
#include "RobotVillageScenery.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "GameFramework/Controller.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "Algo/Reverse.h"

namespace
{
	struct FNavGrid
	{
		TWeakObjectPtr<UWorld> World;
		/** Unreal cm of cell (0, 0)'s corner, cell size in cm; I runs along Unreal X (map z), J along Unreal Y (map x) */
		FVector2D Origin = FVector2D::ZeroVector;
		float Cell = 300.f;
		int32 NI = 0, NJ = 0;
		/** 0 free, 1..4 beside a wall (dearer), 255 solid */
		TArray<uint8> Cost;
		// scratch for A*
		TArray<float> G; TArray<int32> From; TArray<uint32> Stamp; uint32 Run = 0;

		bool Valid(const UObject* W) const { return NI > 0 && W && World.IsValid() && W->GetWorld() == World.Get(); }
		bool In(int32 I, int32 J) const { return I >= 0 && J >= 0 && I < NI && J < NJ; }
		int32 Idx(int32 I, int32 J) const { return J * NI + I; }
		FIntPoint CellOf(const FVector2D& P) const { return FIntPoint(FMath::FloorToInt((P.X - Origin.X) / Cell), FMath::FloorToInt((P.Y - Origin.Y) / Cell)); }
		FVector2D Centre(int32 I, int32 J) const { return Origin + FVector2D((I + 0.5f) * Cell, (J + 0.5f) * Cell); }
		bool Solid(int32 I, int32 J) const { return !In(I, J) || Cost[Idx(I, J)] == 255; }
		bool SolidAt(const FVector2D& P) const { const FIntPoint C = CellOf(P); return Solid(C.X, C.Y); }
		bool Nearest(FIntPoint& C) const
		{
			if (!Solid(C.X, C.Y)) return true;
			for (int32 R = 1; R <= 10; ++R)
				for (int32 Dj = -R; Dj <= R; ++Dj)
					for (int32 Di = -R; Di <= R; ++Di)
						if ((FMath::Abs(Di) == R || FMath::Abs(Dj) == R) && !Solid(C.X + Di, C.Y + Dj)) { C += FIntPoint(Di, Dj); return true; }
			return false;
		}
		bool Line(const FVector2D& A, const FVector2D& B) const
		{
			const float L = FVector2D::Distance(A, B);
			const int32 N = FMath::Max(1, FMath::CeilToInt(L / (Cell * 0.4f)));
			for (int32 K = 0; K <= N; ++K) if (SolidAt(FMath::Lerp(A, B, float(K) / N))) return false;
			return true;
		}
		/** cells from start to goal (centres, Unreal cm); empty = no way */
		bool Find(const FVector2D& FromCm, const FVector2D& ToCm, TArray<FVector2D>& Out)
		{
			Out.Reset();
			FIntPoint S = CellOf(FromCm), E = CellOf(ToCm);
			if (!Nearest(S) || !Nearest(E)) return false;
			if (G.Num() != NI * NJ) { G.SetNumUninitialized(NI * NJ); From.SetNumUninitialized(NI * NJ); Stamp.SetNumZeroed(NI * NJ); }
			if (++Run == 0) { FMemory::Memzero(Stamp.GetData(), Stamp.Num() * sizeof(uint32)); Run = 1; }
			struct FOpen { float F; int32 C; bool operator<(const FOpen& O) const { return F < O.F; } };
			TArray<FOpen> Open;
			const int32 Si = Idx(S.X, S.Y), Ei = Idx(E.X, E.Y);
			auto Heur = [&](int32 I, int32 J) { const float Dx = FMath::Abs(I - E.X), Dy = FMath::Abs(J - E.Y); return (FMath::Max(Dx, Dy) + 0.4142f * FMath::Min(Dx, Dy)); };
			G[Si] = 0.f; From[Si] = -1; Stamp[Si] = Run;
			Open.HeapPush(FOpen{ Heur(S.X, S.Y), Si });
			static const int32 Di[8] = { 1, -1, 0, 0, 1, 1, -1, -1 }, Dj[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };
			bool bFound = false;
			int32 Guard = 0;
			while (Open.Num() && ++Guard < 200000)
			{
				FOpen Cur; Open.HeapPop(Cur, EAllowShrinking::No);
				if (Cur.C == Ei) { bFound = true; break; }
				const int32 Ci = Cur.C % NI, Cj = Cur.C / NI;
				if (Cur.F > G[Cur.C] + Heur(Ci, Cj) + 0.01f) continue; // stale
				for (int32 K = 0; K < 8; ++K)
				{
					const int32 Ni = Ci + Di[K], Nj = Cj + Dj[K];
					if (Solid(Ni, Nj)) continue;
					if (K >= 4 && (Solid(Ci + Di[K], Cj) || Solid(Ci, Cj + Dj[K]))) continue; // no corner cutting
					const int32 Nx = Idx(Ni, Nj);
					const float Step = (K >= 4 ? 1.4142f : 1.f) * (1.f + Cost[Nx] * 0.6f);
					const float Ng = G[Cur.C] + Step;
					if (Stamp[Nx] == Run && Ng >= G[Nx]) continue;
					Stamp[Nx] = Run; G[Nx] = Ng; From[Nx] = Cur.C;
					Open.HeapPush(FOpen{ Ng + Heur(Ni, Nj), Nx });
				}
			}
			if (!bFound) return false;
			for (int32 C = Ei; C >= 0; C = From[C]) Out.Add(Centre(C % NI, C / NI));
			Algo::Reverse(Out);
			if (Out.Num() && !SolidAt(ToCm)) Out.Last() = ToCm;
			return true;
		}
	};
	FNavGrid GNav;
	bool GRefinePending = false, GFromCollision = false;
	TWeakObjectPtr<const ARobotArena> GNavArena;

	// the map's solid pieces (buildings, rocks, barriers): every cell whose centre is within a robot's half width of one
	void RasterBlocks(const ARobotArena* Arena)
	{
		if (!Arena) return;
		for (const FArenaBlock& B : Arena->Blocks)
		{
			if (B.bRingWall || FMath::Max(B.Half.X, B.Half.Y) > 20000.f || B.C.SizeSquared() > 1.e12f) continue;
			const float Pad = 250.f, Rr = B.Half.Size() + Pad + GNav.Cell;
			const FIntPoint Lo = GNav.CellOf(B.C - FVector2D(Rr, Rr)), Hi = GNav.CellOf(B.C + FVector2D(Rr, Rr));
			const float Co = FMath::Cos(B.Yaw), Sn = FMath::Sin(B.Yaw);
			for (int32 J = FMath::Max(0, Lo.Y); J <= FMath::Min(GNav.NJ - 1, Hi.Y); ++J)
				for (int32 I = FMath::Max(0, Lo.X); I <= FMath::Min(GNav.NI - 1, Hi.X); ++I)
				{
					const FVector2D D = GNav.Centre(I, J) - B.C;
					const float Lx = D.X * Co + D.Y * Sn, Ly = -D.X * Sn + D.Y * Co;
					if (FMath::Abs(Lx) < B.Half.X + Pad && FMath::Abs(Ly) < B.Half.Y + Pad) GNav.Cost[GNav.Idx(I, J)] = 255;
				}
		}
	}

	// keep off the walls: cells next to a solid one cost more
	void MarkNear()
	{
		TArray<uint8> Near = GNav.Cost;
		for (int32 J = 0; J < GNav.NJ; ++J)
			for (int32 I = 0; I < GNav.NI; ++I)
			{
				if (GNav.Cost[GNav.Idx(I, J)] == 255) continue;
				int32 Best = 3;
				for (int32 Dj = -2; Dj <= 2 && Best > 1; ++Dj)
					for (int32 Di = -2; Di <= 2; ++Di)
						if (GNav.Solid(I + Di, J + Dj)) Best = FMath::Min(Best, FMath::Max(FMath::Abs(Di), FMath::Abs(Dj)));
				Near[GNav.Idx(I, J)] = Best == 1 ? 4 : Best == 2 ? 1 : 0;
			}
		GNav.Cost = MoveTemp(Near);
	}

	// See FRobotNav::RefineFromCollision. Runs once, at the first question asked of the grid.
	void EnsureRefined(const UObject* Asker)
	{
		if (!GRefinePending || !GNav.Valid(Asker)) return;
		GRefinePending = false;
		UWorld* W = GNav.World.Get();
		// What a robot's own body stops at: static things that block pawns. It walks through physics props and
		// other moving things, and it rides over the terrain by height (FRobotGround), so none of those count.
		FCollisionQueryParams Q(SCENE_QUERY_STAT(RobotNavRefine), false);
		FRobotGround::IgnoreTerrain(Q);
		FCollisionResponseParams Rp(ECR_Block);
		Rp.CollisionResponse.SetResponse(ECC_Pawn, ECR_Ignore);
		Rp.CollisionResponse.SetResponse(ECC_PhysicsBody, ECR_Ignore);
		Rp.CollisionResponse.SetResponse(ECC_WorldDynamic, ECR_Ignore);
		Rp.CollisionResponse.SetResponse(ECC_Vehicle, ECR_Ignore);
		// the cell and a little more, from knee height to head height above the ground there
		const FCollisionShape Box = FCollisionShape::MakeBox(FVector(GNav.Cell * 0.5f + 65.f, GNav.Cell * 0.5f + 65.f, 115.f));
		int32 Before = 0, Found = 0;
		for (int32 J = 0; J < GNav.NJ; ++J)
			for (int32 I = 0; I < GNav.NI; ++I)
			{
				uint8& C = GNav.Cost[GNav.Idx(I, J)];
				if (C == 255) { ++Before; continue; }
				const FVector2D P = GNav.Centre(I, J);
				if (W->OverlapBlockingTestByChannel(FVector(P.X, P.Y, FRobotGround::Z(P.X, P.Y) + 175.f), FQuat::Identity, ECC_Pawn, Box, Q, Rp)) { C = 255; ++Found; }
			}
		// Nothing found at all means the question could not be asked properly: fall back to the block list.
		if (Found == 0) RasterBlocks(GNavArena.Get());
		GFromCollision = Found > 0;
		MarkNear();
		UE_LOG(LogTemp, Display, TEXT("ROUTE_GRID cells=%dx%d cell_m=%.1f closed_by_bounds=%d closed_by_collision=%d%s"), GNav.NI, GNav.NJ, GNav.Cell / 100.f, Before, Found, Found ? TEXT("") : TEXT(" (none: used the block list)"));
	}

	struct FNavCache { double At = -1e9, ProgressAt = -1e9, DetourUntil = 0; FVector2D Goal = FVector2D::ZeroVector, ProgressPos = FVector2D::ZeroVector, Detour = FVector2D::ZeroVector; TArray<FVector2D> Path; int32 Next = 0; };
	TMap<TWeakObjectPtr<const UObject>, FNavCache> GCache;
}

void FRobotNav::Clear() { GNav = FNavGrid(); GCache.Reset(); GRefinePending = GFromCollision = false; GNavArena.Reset(); }
bool FRobotNav::FromCollision(const UObject* World) { EnsureRefined(World); return GFromCollision && GNav.Valid(World); }
void FRobotNav::RefineFromCollision() { GRefinePending = GNav.NI > 0; }
bool FRobotNav::Has(const UObject* World) { return GNav.Valid(World); }

void FRobotNav::Build(const ARobotArena* Arena, float MinX, float MaxX, float MinZ, float MaxZ, float CellM, TFunctionRef<bool(float, float, float)> Blocked, bool bRasterBlocks)
{
	Clear();
	if (!Arena) return;
	GNavArena = Arena;
	GNav.World = Arena->GetWorld();
	GNav.Cell = CellM * 100.f;
	GNav.Origin = FVector2D(MinZ * 100.f, MinX * 100.f);
	GNav.NI = FMath::CeilToInt((MaxZ - MinZ) / CellM);
	GNav.NJ = FMath::CeilToInt((MaxX - MinX) / CellM);
	GNav.Cost.SetNumZeroed(GNav.NI * GNav.NJ);
	for (int32 J = 0; J < GNav.NJ; ++J)
		for (int32 I = 0; I < GNav.NI; ++I)
		{
			const FVector2D C = GNav.Centre(I, J);
			if (Blocked(C.Y * 0.01f, C.X * 0.01f, 2.5f)) GNav.Cost[GNav.Idx(I, J)] = 255;
		}
	if (bRasterBlocks) RasterBlocks(Arena);
	// Instanced forest trunks are physical obstacles too. Arena block lists do not
	// contain scenery instances; omitting them makes a valid route run through a tree.
	if(auto* Sc=ARobotVillageScenery::Get())if(Sc->GetWorld()==Arena->GetWorld()){
	 TInlineComponentArray<UInstancedStaticMeshComponent*> Components;Sc->GetComponents(Components);int32 Count=0;
	 for(auto* C:Components)if(C && C->ComponentHasTag(TEXT("NavTreeTrunk")))for(int32 I=0;I<C->GetInstanceCount();++I){
	  FTransform X;if(!C->GetInstanceTransform(I,X,true))continue;const FVector2D P(X.GetLocation());const float Radius=250.f+80.f*X.GetScale3D().GetAbsMax();
	  const auto Lo=GNav.CellOf(P-FVector2D(Radius,Radius)),Hi=GNav.CellOf(P+FVector2D(Radius,Radius));
	  for(int32 J=FMath::Max(0,Lo.Y);J<=FMath::Min(GNav.NJ-1,Hi.Y);++J)for(int32 K=FMath::Max(0,Lo.X);K<=FMath::Min(GNav.NI-1,Hi.X);++K)if(FVector2D::DistSquared(P,GNav.Centre(K,J))<FMath::Square(Radius))GNav.Cost[GNav.Idx(K,J)]=255;
	  ++Count;
	 }
	 UE_LOG(LogTemp,Display,TEXT("FROST_NAV static_trunks=%d hull_clearance_m=2.5"),Count);
	}
	MarkNear();
}

bool FRobotNav::IsBlocked(const UObject* World, const FVector2D& Cm) { EnsureRefined(World); return GNav.Valid(World) && GNav.SolidAt(Cm); }
bool FRobotNav::Walkable(const UObject* World, const FVector2D& A, const FVector2D& B) { EnsureRefined(World); return !GNav.Valid(World) || GNav.Line(A, B); }

float FRobotNav::PathLength(const UObject* World, const FVector2D& FromCm, const FVector2D& ToCm, TArray<FVector2D>* OutPath)
{
	EnsureRefined(World);
	if (!GNav.Valid(World)) return -1.f;
	TArray<FVector2D> P;
	if (!GNav.Find(FromCm, ToCm, P) || P.Num() == 0) return -1.f;
	// pull the string tight before measuring, so the length is the walk and not the grid's staircase
	TArray<FVector2D> Q; Q.Add(FromCm);
	int32 I = 0;
	while (I < P.Num() - 1)
	{
		int32 Far = I + 1;
		for (int32 K = FMath::Min(P.Num() - 1, I + 60); K > I + 1; --K) if (GNav.Line(Q.Last(), P[K])) { Far = K; break; }
		Q.Add(P[Far]); I = Far;
	}
	if (P.Num() == 1) Q.Add(P[0]);
	float L = 0.f;
	for (int32 K = 0; K + 1 < Q.Num(); ++K) L += FVector2D::Distance(Q[K], Q[K + 1]);
	if (OutPath) *OutPath = Q;
	return L * 0.01f;
}

bool FRobotNav::Steer(const UObject* Asker, const FVector2D& FromCm, const FVector2D& ToCm, FVector2D& OutCm)
{
	EnsureRefined(Asker);
	if (!GNav.Valid(Asker)) return false;
	const double Now = Asker->GetWorld()->GetTimeSeconds();
	if (GCache.Num() > 64) for (auto It = GCache.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();
	FNavCache& C = GCache.FindOrAdd(Asker);
	// A route can be clear on the grid but blocked by another robot or a real hull corner.
	// Track actual displacement, not the intended waypoint; yield/reverse locally before replanning.
	if (FVector2D::DistSquared(FromCm,C.ProgressPos)>FMath::Square(220.f) || Now-C.ProgressAt>20. || FVector2D::DistSquared(C.Goal,ToCm)>FMath::Square(600.f)) {C.ProgressPos=FromCm;C.ProgressAt=Now;}
	if(Now<C.DetourUntil && FVector2D::DistSquared(FromCm,C.Detour)>FMath::Square(130.f)){OutCm=C.Detour;return true;}
	if(Now-C.ProgressAt>3.5 && FVector2D::DistSquared(FromCm,ToCm)>FMath::Square(500.f))
	{
	 auto* Controller=Cast<AController>(const_cast<UObject*>(Asker));auto* Pawn=Controller?Cast<ARobotPawn>(Controller->GetPawn()):nullptr;
	 if(Pawn){
	  const FVector Extent=Pawn->Body->GetScaledBoxExtent();const FVector Lift(0,0,FMath::Min(Extent.Z*.35f,60.f));
	  FCollisionQueryParams Q(SCENE_QUERY_STAT(FrostNavYield),false,Pawn);
	  FVector2D Forward=(ToCm-FromCm).GetSafeNormal();float Best=-1.e20f;FVector2D Selected=FromCm;
	  for(int32 I=0;I<12;++I){const float A=I*PI/6.f;const FVector2D Dir(Forward.X*FMath::Cos(A)-Forward.Y*FMath::Sin(A),Forward.X*FMath::Sin(A)+Forward.Y*FMath::Cos(A));const FVector2D Candidate=FromCm+Dir*460.f;if(GNav.SolidAt(Candidate))continue;
	   const FVector Start=Pawn->GetActorLocation()+Lift,End=Start+FVector(Candidate-FromCm,0.f);
	   if(Asker->GetWorld()->SweepTestByChannel(Start,End,Pawn->GetActorQuat(),ECC_Pawn,FCollisionShape::MakeBox(FVector(Extent.X*.95f,Extent.Y*.95f,FMath::Max(40.f,Extent.Z*.55f))),Q))continue;
	   const float Score=FVector2D::DotProduct(Dir,Forward)*300.f-GNav.Cost[GNav.Idx(GNav.CellOf(Candidate).X,GNav.CellOf(Candidate).Y)]*50.f;
	   if(Score>Best){Best=Score;Selected=Candidate;}
	  }
	  if(Selected!=FromCm){C.Detour=Selected;C.DetourUntil=Now+1.5;C.ProgressAt=Now;C.At=-1.e9;OutCm=Selected;return true;}
	 }
	 C.At=-1.e9;C.ProgressAt=Now; // failed local yield: request a fresh route, no teleport or phantom movement
	}
	if(FVector2D::DistSquared(FromCm,ToCm)<FMath::Square(1500.f) && GNav.Line(FromCm,ToCm)){OutCm=ToCm;return true;}

	const bool bStale = Now - C.At > 1.2 || FVector2D::DistSquared(C.Goal, ToCm) > FMath::Square(500.f) || C.Path.Num() == 0;
	if (bStale)
	{
		C.At = Now + FMath::FRandRange(0.f, 0.3f); // spread the pilots' searches over frames
		C.Goal = ToCm; C.Next = 0;
		if (!GNav.Find(FromCm, ToCm, C.Path)) { C.Path.Reset(); return false; }
	}
	// the farthest corner we can walk straight to (looking a little way ahead of where we were last time)
	int32 Best = FMath::Clamp(C.Next, 0, C.Path.Num() - 1);
	const int32 Hi = FMath::Min(C.Path.Num() - 1, Best + 45);
	for (int32 K = Hi; K > Best; --K) if (GNav.Line(FromCm, C.Path[K])) { Best = K; break; }
	C.Next = Best;
	OutCm = C.Path[Best];
	// standing on that corner already: take the next one
	if (FVector2D::DistSquared(FromCm, OutCm) < FMath::Square(200.f) && Best + 1 < C.Path.Num()) { OutCm = C.Path[Best + 1]; C.Next = Best + 1; }
	return true;
}
