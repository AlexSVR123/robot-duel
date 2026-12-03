// The village terrain: the height field, its mesh (chunks with collision), the ground colours, draped strips and
// patches (roads, ruts, beds, yards) and the pond. See RobotVillageScenery.h.
//
// Heights are worked out in map metres (x along the main road, z across it, south = +z) and stored on a grid in
// Unreal cm (X = z, Y = x). The grid is 1 m in the middle (the whole fenced village) and opens out geometrically
// toward the hills on the horizon. FRobotGround::Z reads the grid with the same triangle split as the mesh, so a
// robot's feet, a dropped crate and a shell's crater all agree with what is drawn.
#include "RobotVillageScenery.h"

#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "RobotVillageArt.h"
#include "RobotAutumnArt.h"
#include "RobotVillageLayout.h"
#include "RobotVillageBattle.h"
#include "RobotDuelData.h"
#include "ProceduralMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Math/RandomStream.h"
#include "Algo/BinarySearch.h"
#include "Async/ParallelFor.h"

namespace
{
	// ---- noise: a hashed value lattice, smooth-stepped (the prototype used to tune the shapes used the same) ----
	float GHash(int32 X, int32 Y, int32 Seed)
	{
		uint32 H = uint32(X) * 374761393u + uint32(Y) * 668265263u + uint32(Seed) * 1442695041u;
		H = (H ^ (H >> 13)) * 1274126177u;
		H = H ^ (H >> 16);
		return (H & 0xffffff) / float(0xffffff);
	}
	float GNoise(float X, float Y, int32 Seed)
	{
		const float X0 = FMath::FloorToFloat(X), Y0 = FMath::FloorToFloat(Y);
		const float Fx = X - X0, Fy = Y - Y0;
		const float Sx = Fx * Fx * (3.f - 2.f * Fx), Sy = Fy * Fy * (3.f - 2.f * Fy);
		const int32 I = int32(X0), J = int32(Y0);
		const float A = FMath::Lerp(GHash(I, J, Seed), GHash(I + 1, J, Seed), Sx);
		const float B = FMath::Lerp(GHash(I, J + 1, Seed), GHash(I + 1, J + 1, Seed), Sx);
		return FMath::Lerp(A, B, Sy);
	}
	/** about -1..1 */
	float GFbm(float X, float Y, int32 Octaves, int32 Seed)
	{
		float Sum = 0.f, Amp = 0.5f, Norm = 0.f, F = 1.f;
		for (int32 o = 0; o < Octaves; ++o) { Sum += (GNoise(X * F, Y * F, Seed + o * 31) - 0.5f) * Amp; Norm += Amp; Amp *= 0.5f; F *= 2.03f; }
		return Sum / Norm * 2.f;
	}
	float SStep(float E0, float E1, float X) { const float T = FMath::Clamp((X - E0) / (E1 - E0), 0.f, 1.f); return T * T * (3.f - 2.f * T); }
	float Gauss(float X, float Z, float Cx, float Cz, float S) { return FMath::Exp(-((X - Cx) * (X - Cx) + (Z - Cz) * (Z - Cz)) / (2.f * S * S)); }

	/** distance from P to segment AB, and the nearest point */
	float SegDist(const FVector2D& P, const FVector2D& A, const FVector2D& B, FVector2D& Q)
	{
		const FVector2D D = B - A;
		const float L2 = FMath::Max(D.SizeSquared(), 1e-6);
		const float T = FMath::Clamp(FVector2D::DotProduct(P - A, D) / L2, 0.f, 1.f);
		Q = A + D * T;
		return FVector2D::Distance(P, Q);
	}

	/** the land before anything is levelled (metres) */
	float GBase(float X, float Z, float R)
	{
		const float Rr = FMath::Sqrt(X * X + Z * Z);
		float H = 0.f;
		// the ground climbs gently to the north (the blue yard) and to the west
		H += 2.4f * SStep(4.f, 85.f, -Z) + 0.9f * SStep(20.f, -110.f, X);
		// a hill north-west of the cottages: high ground over the north yards
		H += 4.6f * Gauss(X, Z, -64.f, -70.f, 24.f);
		// a low rise under the old houses to the south-west
		H += 1.6f * Gauss(X, Z, -62.f, 66.f, 26.f);
		// the church knoll
		H += 1.2f * Gauss(X, Z, 57.7f, -12.6f, 15.f);
		// the hollow with the pond south-east of the road, and the brook running out of it east
		H -= 3.4f * Gauss(X, Z, 82.f, 50.f, 17.f);
		{
			const float T = FMath::Clamp((X - 96.f) / 30.f, 0.f, 1.f), Bz = 56.f + T * 16.f;
			H -= 1.5f * FMath::Exp(-FMath::Square(Z - Bz) / (2.f * 5.5f * 5.5f)) * SStep(94.f, 104.f, X);
		}
		// rolling ground
		H += 0.85f * GFbm(X / 46.f, Z / 46.f, 4, 7) + 0.16f * GFbm(X / 8.f, Z / 8.f, 2, 19);
		// beyond the boundary: hills
		const float O = SStep(R + 6.f, R + 90.f, Rr);
		H += O * (0.065f * FMath::Pow(FMath::Max(Rr - R - 6.f, 0.f), 1.18f)) + SStep(R + 20.f, R + 220.f, Rr) * (16.f * GFbm(X / 170.f, Z / 170.f, 4, 3) + 8.f);
		return H;
	}

	struct FGround
	{
		const FVillageGroundSpec& S;
		/** the land before anything is levelled; the main road is dead level within Flat0 m of its axis and the land is free again Flat1 m out */
		float (*Base)(float, float, float) = nullptr;
		float Flat0 = 5.5f, Flat1 = 22.f;
		float (*StreetHeight)(float) = nullptr;
		struct FPadT { FVillageGroundSpec::FPad P; float Target = 0.f; float Co = 1.f, Sn = 0.f; };
		TArray<FPadT> Pads;
		TArray<FVector> Discs; // x, z, radius; target in Targets
		TArray<float> DiscT;
		TArray<FBox2D> Boxes;

		explicit FGround(const FVillageGroundSpec& In, float (*InBase)(float, float, float) = &GBase, float InFlat0 = 5.5f, float InFlat1 = 22.f, float (*InStreetHeight)(float) = nullptr) : S(In), Base(InBase), Flat0(InFlat0), Flat1(InFlat1), StreetHeight(InStreetHeight)
		{
			for (const FVillageGroundSpec::FLine& L : S.Roads)
			{
				FBox2D B(ForceInit);
				for (const FVector2D& P : L.P) B += P;
				Boxes.Add(B.ExpandBy(L.W * 0.5f + 7.5f));
			}
			for (const FVillageGroundSpec::FPad& P : S.Pads)
			{
				FPadT T; T.P = P;
				const float A = FMath::DegreesToRadians(P.Deg);
				T.Co = FMath::Cos(A); T.Sn = FMath::Sin(A);
				// level it at the mean of its middle and corners, so the cut and the fill even out
				float Sum = Roads(P.C.X, P.C.Y);
				const float Hl = P.HalfL + 1.5f, Hw = P.HalfW + 1.5f;
				for (float I : { -1.f, 1.f })
					for (float J : { -1.f, 1.f })
						Sum += Roads(P.C.X + I * Hl * T.Co - J * Hw * T.Sn, P.C.Y + I * Hl * T.Sn + J * Hw * T.Co);
				T.Target = Sum / 5.f;
				Pads.Add(T);
			}
			for (const FVector& D : S.Discs) { Discs.Add(D); DiscT.Add(Roads(D.X, D.Y)); }
		}

		float MainFlat(float X, float Z, float H) const
		{
			FVector2D Q;
			const float D = SegDist(FVector2D(X, Z), FVector2D(S.MainX0, 0.f), FVector2D(FMath::Min(S.MainX1, S.Radius + 160.f), 0.f), Q);
			return FMath::Lerp(StreetHeight ? StreetHeight(Q.X) : 0.f, H, SStep(Flat0, Flat1, D));
		}
		/** base, the level main road, then every other road flat across and following the ground along.
		 *  DirtWear = on a dirt lane or a path; Rut = in a dirt lane's wheel track; Verge = beside asphalt or gravel */
		float Roads(float X, float Z, float* DirtWear = nullptr, float* Rut = nullptr, float* Verge = nullptr) const
		{
			float H = MainFlat(X, Z, Base(X, Z, S.Radius));
			const FVector2D P(X, Z);
			for (int32 r = 0; r < S.Roads.Num(); ++r)
			{
				if (!Boxes[r].IsInside(P)) continue;
				const FVillageGroundSpec::FLine& L = S.Roads[r];
				float Best = 1e9f; FVector2D Bq = P;
				for (int32 i = 0; i + 1 < L.P.Num(); ++i)
				{
					FVector2D Q;
					const float D = SegDist(P, L.P[i], L.P[i + 1], Q);
					if (D < Best) { Best = D; Bq = Q; }
				}
				const float Hw = L.W * 0.5f;
				if (Best > Hw + 7.f) continue;
				const float Hb = MainFlat(Bq.X, Bq.Y, Base(Bq.X, Bq.Y, S.Radius));
				const float M = 1.f - SStep(Hw + 0.8f, Hw + 7.f, Best);
				H += (Hb - H) * M;
				if (DirtWear && L.Kind != 0) *DirtWear = FMath::Max(*DirtWear, (1.f - SStep(Hw - 0.3f, Hw + (L.Kind == 1 ? 1.8f : 0.8f), Best)) * (L.Kind == 1 ? 1.f : 0.55f));
				if (Rut && L.Kind == 1) *Rut = FMath::Max(*Rut, FMath::Exp(-FMath::Square((Best - FMath::Min(0.85f, Hw * 0.42f)) / 0.3f)));
				if (Verge && (L.Kind == 0 || L.Kind == 3)) *Verge = FMath::Max(*Verge, 1.f - SStep(Hw - 0.5f, Hw + 2.2f, Best));
			}
			return H;
		}
		/** the finished ground: house pads and yards levelled. PadEdge: trodden earth round a house */
		float Full(float X, float Z, float* DirtWear = nullptr, float* PadEdge = nullptr, float* Yard = nullptr, float* Rut = nullptr, float* Verge = nullptr) const
		{
			float H = Roads(X, Z, DirtWear, Rut, Verge);
			for (const FPadT& T : Pads)
			{
				const float Dx = X - T.P.C.X, Dz = Z - T.P.C.Y;
				if (FMath::Abs(Dx) > T.P.HalfL + T.P.HalfW + 12.f || FMath::Abs(Dz) > T.P.HalfL + T.P.HalfW + 12.f) continue;
				const float Lx = Dx * T.Co + Dz * T.Sn, Lz = -Dx * T.Sn + Dz * T.Co;
				const float Ex = FMath::Max(FMath::Abs(Lx) - T.P.HalfL, 0.f), Ez = FMath::Max(FMath::Abs(Lz) - T.P.HalfW, 0.f);
				const float Er = FMath::Sqrt(Ex * Ex + Ez * Ez);
				const float E = FMath::Sqrt(FMath::Square(FMath::Max(FMath::Abs(Lx) - T.P.HalfL - 1.5f, 0.f)) + FMath::Square(FMath::Max(FMath::Abs(Lz) - T.P.HalfW - 1.5f, 0.f)));
				const float M = 1.f - SStep(0.f, 9.f, E);
				H += (T.Target - H) * M;
				if (PadEdge) *PadEdge = FMath::Max(*PadEdge, 1.f - SStep(0.2f, 2.6f, Er));
			}
			for (int32 i = 0; i < Discs.Num(); ++i)
			{
				const float E = FMath::Sqrt(FMath::Square(X - Discs[i].X) + FMath::Square(Z - Discs[i].Y));
				const float M = 1.f - SStep(Discs[i].Z, Discs[i].Z + 10.f, E);
				H += (DiscT[i] - H) * M;
				if (Yard) *Yard = FMath::Max(*Yard, 1.f - SStep(Discs[i].Z - 2.f, Discs[i].Z + 1.f, E));
			}
			return H;
		}
	};

	/** fields round the village beyond the boundary: rotated rectangles (map m) */
	struct FField { FVector2D C; float HalfL, HalfW, Co, Sn; };
	TArray<FField> MakeFields(float R, float MainX0)
	{
		TArray<FField> Out;
		FRandomStream Rng(77);
		for (int32 i = 0; i < 18; ++i)
		{
			const float A = (i + Rng.FRand() * 0.6f) / 18.f * 2.f * PI, D = R + 45.f + Rng.FRand() * 120.f;
			FField F;
			F.C = FVector2D(FMath::Cos(A) * D, FMath::Sin(A) * D);
			F.HalfL = Rng.FRandRange(30.f, 60.f); F.HalfW = Rng.FRandRange(18.f, 36.f);
			const float Y = A + FMath::DegreesToRadians(Rng.FRandRange(-30.f, 30.f));
			F.Co = FMath::Cos(Y); F.Sn = FMath::Sin(Y);
			if (FMath::Abs(F.C.Y) < F.HalfW + 16.f && F.C.X > MainX0) continue; // keep off the main road
			Out.Add(F);
		}
		return Out;
	}
	float FieldMask(const TArray<FField>& Fs, float X, float Z)
	{
		float M = 0.f;
		for (const FField& F : Fs)
		{
			const float Dx = X - F.C.X, Dz = Z - F.C.Y;
			const float Lx = Dx * F.Co + Dz * F.Sn, Lz = -Dx * F.Sn + Dz * F.Co;
			const float E = FMath::Max(FMath::Abs(Lx) - F.HalfL, FMath::Abs(Lz) - F.HalfW);
			M = FMath::Max(M, 1.f - SStep(-2.5f, 0.5f, E));
		}
		return M;
	}
	TArray<FField> GFields;
}

float ARobotVillageScenery::HeightCm(float UX, float UY) const
{
	if (NX < 2 || NY < 2) return 0.f;
	const float X = FMath::Clamp(UX, AX[0], AX[NX - 1]), Y = FMath::Clamp(UY, AY[0], AY[NY - 1]);
	const int32 I = FMath::Clamp(Algo::UpperBound(AX, X) - 1, 0, NX - 2);
	const int32 J = FMath::Clamp(Algo::UpperBound(AY, Y) - 1, 0, NY - 2);
	const float Fx = (X - AX[I]) / FMath::Max(AX[I + 1] - AX[I], 1.f), Fy = (Y - AY[J]) / FMath::Max(AY[J + 1] - AY[J], 1.f);
	const float H00 = Hat(I, J), H10 = Hat(I + 1, J), H01 = Hat(I, J + 1), H11 = Hat(I + 1, J + 1);
	// the same split as the mesh: the diagonal runs from (I, J) to (I + 1, J + 1)
	return Fx >= Fy ? H00 + Fx * (H10 - H00) + Fy * (H11 - H10) : H00 + Fy * (H01 - H00) + Fx * (H11 - H01);
}

FVector ARobotVillageScenery::Normal(float UX, float UY) const
{
	const float E = 60.f;
	const float Dx = HeightCm(UX + E, UY) - HeightCm(UX - E, UY), Dy = HeightCm(UX, UY + E) - HeightCm(UX, UY - E);
	return FVector(-Dx, -Dy, 2.f * E).GetSafeNormal();
}

void ARobotVillageScenery::BuildTerrain(const FVillageGroundSpec& Spec)
{
	const float R = Spec.Radius;
	FGround G(Spec);
	GFields = MakeFields(R, Spec.MainX0);

	// ---- axes: 1 m across the village, then opening out to the horizon (cm)
	TArray<float> Ax;
	const float Fine = 118.f;
	for (float V = -Fine; V <= Fine + 0.01f; V += 1.f) Ax.Add(V);
	{
		float S = 1.f, P = Fine;
		TArray<float> Out;
		while (P < 950.f) { S *= 1.12f; P += S; Out.Add(P); }
		for (float V : Out) { Ax.Add(V); Ax.Insert(-V, 0); }
	}
	AX.Reset(); AY.Reset();
	for (float V : Ax) { AX.Add(V * 100.f); AY.Add(V * 100.f); }
	NX = AX.Num(); NY = AY.Num();
	HGrid.SetNumZeroed(NX * NY);
	MudGrid.SetNumZeroed(NX * NY);
	TArray<FLinearColor> Col; Col.SetNumZeroed(NX * NY);
	TArray<float> Wear; Wear.SetNumZeroed(NX * NY);
	TArray<float> Edge; Edge.SetNumZeroed(NX * NY);
	TArray<float> Yard; Yard.SetNumZeroed(NX * NY);

	// ---- heights (Unreal X = map z, Y = map x)
	ParallelFor(NY, [&](int32 J)
	{
		for (int32 I = 0; I < NX; ++I)
		{
			const float Mx = AY[J] * 0.01f, Mz = AX[I] * 0.01f;
			float W = 0.f, Ed = 0.f, Yd = 0.f;
			const bool bNear = FMath::Abs(Mx) < 200.f && FMath::Abs(Mz) < 200.f;
			const float Hm = bNear ? G.Full(Mx, Mz, &W, &Ed, &Yd) : G.MainFlat(Mx, Mz, GBase(Mx, Mz, R));
			HGrid[J * NX + I] = Hm * 100.f;
			Wear[J * NX + I] = W; Edge[J * NX + I] = Ed; Yard[J * NX + I] = Yd;
		}
	});

	// ---- the pond: its water stands 0.9 m over the lowest point of the hollow
	{
		float Lo = 1e9f;
		for (float Dz = -10.f; Dz <= 10.f; Dz += 1.f)
			for (float Dx = -10.f; Dx <= 10.f; Dx += 1.f)
				if (Dx * Dx + Dz * Dz <= 100.f) Lo = FMath::Min(Lo, H(PondC.X + Dx, PondC.Y + Dz));
		PondLevel = Lo + 0.9f;
	}

	// ---- ground colours: R dry grass, G bare earth, B cavity shade, A ploughed field
	ParallelFor(NY, [&](int32 J)
	{
		for (int32 I = 0; I < NX; ++I)
		{
			const float Mx = AY[J] * 0.01f, Mz = AX[I] * 0.01f, Rr = FMath::Sqrt(Mx * Mx + Mz * Mz);
			const FVector N = Normal(AX[I], AY[J]);
			const float Slope = 1.f - N.Z;
			const float Hm = Hat(I, J) * 0.01f;
			const float PondD = FVector2D::Distance(FVector2D(Mx, Mz), PondC);
			float Dry = FMath::Clamp(0.32f + 0.55f * GFbm(Mx / 22.f, Mz / 22.f, 3, 41) + (Rr > R + 8.f ? 0.22f : 0.f) + Slope * 1.6f, 0.f, 1.f);
			float Dirt = Wear[J * NX + I] + Edge[J * NX + I] * 0.55f + Yard[J * NX + I] * 0.45f + FMath::Max(0.f, Slope - 0.12f) * 3.f
				+ 0.45f * SStep(0.5f, 0.78f, GFbm(Mx / 9.f, Mz / 9.f, 2, 53));
			if (PondD < 32.f)
			{
				Dry *= 0.25f; // lush round the water
				const float Shore = 1.f - SStep(0.15f, 0.55f, Hm - PondLevel);
				Dirt = FMath::Max(Dirt, Shore * 0.85f);
			}
			// the brook bed
			if (Mx > 92.f) { const float Bz = 56.f + FMath::Clamp((Mx - 96.f) / 30.f, 0.f, 1.f) * 16.f; Dirt = FMath::Max(Dirt, (1.f - SStep(0.8f, 2.4f, FMath::Abs(Mz - Bz))) * 0.7f); }
			// cavity: hollows a little darker, crests a little lighter
			float Cav = 1.f;
			if (FMath::Abs(Mx) < Fine - 5.f && FMath::Abs(Mz) < Fine - 5.f)
			{
				float Avg = 0.f;
				for (int32 k = 0; k < 4; ++k) { const float A = k * PI * 0.5f; Avg += HeightCm(AX[I] + FMath::Cos(A) * 450.f, AY[J] + FMath::Sin(A) * 450.f); }
				Avg *= 0.25f;
				Cav = FMath::Clamp(1.f + (Hat(I, J) - Avg) * 0.004f, 0.72f, 1.06f);
			}
			const float Field = Rr > R + 12.f ? FieldMask(GFields, Mx, Mz) * (1.f - Wear[J * NX + I]) : 0.f;
			MudGrid[J * NX + I] = FMath::Clamp(Dirt, 0.f, 1.f);
			Col[J * NX + I] = FLinearColor(Dry, FMath::Clamp(Dirt, 0.f, 1.f), FMath::Clamp(Cav, 0.f, 1.f), Field);
		}
	});

	// ---- the mesh, in chunks of 64 x 64 cells; collision on the chunks within 320 m
	UMaterialInterface* M = FRobotVillageArt::TerrainMaterial();
	if (!M) M = FRobotArt::Surface(this, FRobotSurface(URobotDuelDataSubsystem::HexColor(TEXT("#6a8f3c")), 0.f, 0.96f).Base(TEXT("Grain"), 1.f).Detail(TEXT("Grain"), 7.f, 0.75f));
	const int32 Step = 64;
	for (int32 J0 = 0; J0 < NY - 1; J0 += Step)
		for (int32 I0 = 0; I0 < NX - 1; I0 += Step)
		{
			const int32 I1 = FMath::Min(I0 + Step, NX - 1), J1 = FMath::Min(J0 + Step, NY - 1);
			const int32 W = I1 - I0 + 1;
			TArray<FVector> V; TArray<int32> T; TArray<FVector> Nm; TArray<FVector2D> Uv; TArray<FLinearColor> Vc; TArray<FProcMeshTangent> Tg;
			for (int32 J = J0; J <= J1; ++J)
				for (int32 I = I0; I <= I1; ++I)
				{
					V.Add(FVector(AX[I], AY[J], Hat(I, J)));
					Nm.Add(Normal(AX[I], AY[J]));
					Uv.Add(FVector2D(AY[J] * 0.01f, AX[I] * 0.01f));
					Vc.Add(Col[J * NX + I]);
					Tg.Add(FProcMeshTangent(FVector(0.f, 1.f, 0.f), false));
				}
			for (int32 J = 0; J < J1 - J0; ++J)
				for (int32 I = 0; I < I1 - I0; ++I)
				{
					const int32 A = J * W + I, B = A + 1, C = A + W, D = C + 1; // A (I, J), B (I + 1, J), C (I, J + 1), D (I + 1, J + 1)
					T.Append({ A, D, B, A, C, D }); // Unreal front faces use clockwise winding
				}
			const float Ex = FMath::Max(0.f, FMath::Max(AX[I0], -AX[I1])), Ey = FMath::Max(0.f, FMath::Max(AY[J0], -AY[J1]));
			const bool bCollide = FMath::Sqrt(Ex * Ex + Ey * Ey) < 32000.f;
			UProceduralMeshComponent* Pm = NewObject<UProceduralMeshComponent>(this);
			Pm->SetupAttachment(RootComponent);
			Pm->SetMobility(EComponentMobility::Static);
			Pm->bUseAsyncCooking = false; // props are dropped on it straight away
			Pm->SetCollisionProfileName(bCollide ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
			Pm->SetCanEverAffectNavigation(false);
			Pm->CreateMeshSection_LinearColor(0, V, T, Nm, Uv, Vc, Tg, bCollide);
			Pm->SetMaterial(0, M);
			Pm->SetCastShadow(true);
			Pm->ComponentTags.Add(TEXT("Ground"));
			FRobotFx::TagSurface(Pm,TEXT("soil terrain"));
			Pm->RegisterComponent();
			Chunks.Add(Pm);
		}
}

// ------------------------------------------------------------------ draped strips and patches

namespace
{
	void AddTri(TArray<int32>& T, const TArray<FVector>& V, int32 A, int32 B, int32 C)
	{
		// Match Unreal's grid mesh winding; authored shading normals still point up.
		if (FVector::CrossProduct(V[B] - V[A], V[C] - V[A]).Z > 0.f) Swap(B, C);
		T.Append({ A, B, C });
	}
}

void ARobotVillageScenery::Ribbon(const TArray<FVector2D>& Pts, float WidthM, float LiftM, UMaterialInterface* M, float Tile, float Crown, float Step)
{
	if (Pts.Num() < 2 || !M) return;
	// resample the line every Step metres (keeping the corners), with mitred directions
	TArray<FVector2D> P; TArray<float> Along;
	float Dist = 0.f;
	for (int32 i = 0; i + 1 < Pts.Num(); ++i)
	{
		const float L = FVector2D::Distance(Pts[i], Pts[i + 1]);
		const int32 N = FMath::Max(1, FMath::CeilToInt(L / Step));
		for (int32 k = 0; k < N; ++k) { P.Add(FMath::Lerp(Pts[i], Pts[i + 1], float(k) / N)); Along.Add(Dist + L * k / N); }
		Dist += L;
	}
	P.Add(Pts.Last()); Along.Add(Dist);
	const int32 NK = WidthM > 3.f ? 5 : 3;
	TArray<FVector> V; TArray<int32> T; TArray<FVector> Nm; TArray<FVector2D> Uv; TArray<FLinearColor> Vc; TArray<FProcMeshTangent> Tg;
	for (int32 s = 0; s < P.Num(); ++s)
	{
		const FVector2D D0 = (P[FMath::Min(s + 1, P.Num() - 1)] - P[FMath::Max(s - 1, 0)]).GetSafeNormal();
		const FVector2D Across(-D0.Y, D0.X);
		for (int32 k = 0; k < NK; ++k)
		{
			const float U = float(k) / (NK - 1) * 2.f - 1.f;
			const FVector2D Q = P[s] + Across * (U * WidthM * 0.5f);
			const float Z = H(Q) + LiftM + Crown * (1.f - U * U) - (FMath::Abs(U) > 0.99f ? 0.03f : 0.f);
			V.Add(FVector(Q.Y * 100.f, Q.X * 100.f, Z * 100.f));
			Nm.Add(Normal(Q.Y * 100.f, Q.X * 100.f));
			Uv.Add(FVector2D((U * 0.5f + 0.5f) * WidthM / Tile, Along[s] / Tile));
			Vc.Add(FLinearColor::White);
			Tg.Add(FProcMeshTangent(FVector(Across.Y, Across.X, 0.f), false));
		}
	}
	for (int32 s = 0; s + 1 < P.Num(); ++s)
		for (int32 k = 0; k + 1 < NK; ++k)
		{
			const int32 A = s * NK + k, B = A + 1, C = A + NK, D = C + 1;
			AddTri(T, V, A, B, D); AddTri(T, V, A, D, C);
		}
	UProceduralMeshComponent* Pm = NewObject<UProceduralMeshComponent>(this);
	Pm->SetupAttachment(RootComponent);
	Pm->SetMobility(EComponentMobility::Static);
	Pm->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Pm->SetCollisionObjectType(ECC_WorldStatic);
	Pm->SetCollisionResponseToAllChannels(ECR_Ignore);
	Pm->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
	Pm->SetCanEverAffectNavigation(false);
	Pm->CreateMeshSection_LinearColor(0, V, T, Nm, Uv, Vc, Tg, true);
	Pm->SetMaterial(0, M);
	FRobotFx::TagSurface(Pm,TEXT("village road"));
	Pm->SetCastShadow(false);
	Pm->RegisterComponent();
	Drapes.Add(Pm);
}

void ARobotVillageScenery::Patch(const FVector2D& C, float Deg, float L, float W, float LiftM, UMaterialInterface* M, float Tile, bool bRound)
{
	if (!M) return;
	const float A = FMath::DegreesToRadians(Deg), Co = FMath::Cos(A), Sn = FMath::Sin(A);
	const int32 NL = FMath::Clamp(FMath::CeilToInt(L / 1.2f), 2, 80) + 1, NW = FMath::Clamp(FMath::CeilToInt(W / 1.2f), 2, 80) + 1;
	TArray<FVector> V; TArray<int32> T; TArray<FVector> Nm; TArray<FVector2D> Uv; TArray<FLinearColor> Vc; TArray<FProcMeshTangent> Tg;
	for (int32 j = 0; j < NW; ++j)
		for (int32 i = 0; i < NL; ++i)
		{
			float U = float(i) / (NL - 1) * 2.f - 1.f, Vv = float(j) / (NW - 1) * 2.f - 1.f;
			if (bRound) { const float U2 = U * FMath::Sqrt(1.f - Vv * Vv * 0.5f), V2 = Vv * FMath::Sqrt(1.f - U * U * 0.5f); U = U2; Vv = V2; }
			const float Lx = U * L * 0.5f, Lz = Vv * W * 0.5f;
			const FVector2D Q(C.X + Lx * Co - Lz * Sn, C.Y + Lx * Sn + Lz * Co);
			const bool bRim = i == 0 || j == 0 || i == NL - 1 || j == NW - 1;
			V.Add(FVector(Q.Y * 100.f, Q.X * 100.f, (H(Q) + LiftM - (bRim ? 0.025f : 0.f)) * 100.f));
			Nm.Add(Normal(Q.Y * 100.f, Q.X * 100.f));
			Uv.Add(FVector2D((Lx + L * 0.5f) / Tile, (Lz + W * 0.5f) / Tile));
			Vc.Add(FLinearColor::White);
			Tg.Add(FProcMeshTangent(FVector(Sn, Co, 0.f), false));
		}
	for (int32 j = 0; j + 1 < NW; ++j)
		for (int32 i = 0; i + 1 < NL; ++i)
		{
			const int32 Aa = j * NL + i, B = Aa + 1, Cc = Aa + NL, D = Cc + 1;
			AddTri(T, V, Aa, B, D); AddTri(T, V, Aa, D, Cc);
		}
	UProceduralMeshComponent* Pm = NewObject<UProceduralMeshComponent>(this);
	Pm->SetupAttachment(RootComponent);
	Pm->SetMobility(EComponentMobility::Static);
	Pm->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Pm->SetCollisionObjectType(ECC_WorldStatic);
	Pm->SetCollisionResponseToAllChannels(ECR_Ignore);
	Pm->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
	Pm->SetCanEverAffectNavigation(false);
	Pm->CreateMeshSection_LinearColor(0, V, T, Nm, Uv, Vc, Tg, true);
	Pm->SetMaterial(0, M);
	FRobotFx::TagSurface(Pm,TEXT("village ground patch"));
	Pm->SetCastShadow(false);
	Pm->RegisterComponent();
	Drapes.Add(Pm);
}

void ARobotVillageScenery::Pond(UMaterialInterface* Water)
{
	if (!Water) return;
	// every 1 m cell of the hollow that dips under the water level; the edges are under the banks
	const float Rad = 30.f, Lv = PondLevel * 100.f;
	TArray<FVector> V; TArray<int32> T; TArray<FVector> Nm; TArray<FVector2D> Uv; TArray<FLinearColor> Vc; TArray<FProcMeshTangent> Tg;
	TMap<FIntPoint, int32> Idx;
	auto Vert = [&](int32 I, int32 J) -> int32
	{
		if (const int32* F = Idx.Find(FIntPoint(I, J))) return *F;
		const int32 N = V.Add(FVector(AX[I], AY[J], Lv));
		Nm.Add(FVector::UpVector); Uv.Add(FVector2D(AY[J] * 0.01f / 6.f, AX[I] * 0.01f / 6.f)); Vc.Add(FLinearColor::White); Tg.Add(FProcMeshTangent(FVector(0.f, 1.f, 0.f), false));
		Idx.Add(FIntPoint(I, J), N);
		return N;
	};
	for (int32 J = 0; J + 1 < NY; ++J)
		for (int32 I = 0; I + 1 < NX; ++I)
		{
			const float Mx = AY[J] * 0.01f, Mz = AX[I] * 0.01f;
			if (FVector2D::Distance(FVector2D(Mx, Mz), PondC) > Rad) continue;
			const float Lo = FMath::Min(FMath::Min(Hat(I, J), Hat(I + 1, J)), FMath::Min(Hat(I, J + 1), Hat(I + 1, J + 1)));
			if (Lo > Lv - 2.f) continue;
			const int32 A = Vert(I, J), B = Vert(I + 1, J), C = Vert(I, J + 1), D = Vert(I + 1, J + 1);
			T.Append({ A, D, B, A, C, D });
		}
	if (!T.Num()) return;
	UProceduralMeshComponent* Pm = NewObject<UProceduralMeshComponent>(this);
	Pm->SetupAttachment(RootComponent);
	Pm->SetMobility(EComponentMobility::Static);
	Pm->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Pm->CreateMeshSection_LinearColor(0, V, T, Nm, Uv, Vc, Tg, false);
	Pm->SetMaterial(0, Water);
	Pm->SetCastShadow(false);
	Pm->RegisterComponent();
	Drapes.Add(Pm);
}

bool VillageInField(float X, float Z) { return FieldMask(GFields, X, Z) > 0.4f; }

// ------------------------------------------------------------------ Alesino in October: the ground after rain

namespace
{
	/** Broad repaired road grades, not speed bumps. Maximum authored slope stays gentle.
	 *  Unlike the old dead-level strip, the street no longer forms one exact firing plane. */
	float VillageStreetGrade(float X)
	{
		return 1.15f * FMath::Exp(-FMath::Square((X + 27.f) / 23.f))
			+ 1.15f * FMath::Exp(-FMath::Square((X - 27.f) / 23.f)) - .28f;
	}
	/** Alesino lies on flat farmland: slow swells well under a metre and a slight fall toward the lake beyond
	 *  Ozyornaya. Only the church stands a little proud, on its mound by the street. */
	float GBaseAutumn(float X, float Z, float R)
	{
		const float Rr = FMath::Sqrt(X * X + Z * Z);
		float H = 0.6f * GFbm(X / 62.f, Z / 62.f, 3, 7) + 0.09f * GFbm(X / 9.f, Z / 9.f, 2, 19);
		H += 0.5f * FMath::Clamp(X / 130.f, -1.f, 1.f); // Ozyornaya and the lake are at -x
		H += 0.9f * Gauss(X, Z, RobotAlesino::GAlChurchX, RobotAlesino::GAlChurchZ - 1.5f, 10.f);
		if (RobotAlesino::Battle::Enabled())
		{
			// Old drainage banks and orchard rises. Paired profiles avoid giving one
			// spawn a free ridge; the building/service pads are still levelled afterward.
			H += VillageStreetGrade(X);
			H += 2.15f * (Gauss(X, Z, -38.f, -45.f, 16.f) + Gauss(X, Z, 38.f, 45.f, 16.f));
			H += 1.55f * (Gauss(X, Z, 55.f, -48.f, 15.f) + Gauss(X, Z, -55.f, 48.f, 15.f));
			H -= .35f * (Gauss(X, Z, -14.f, 39.f, 14.f) + Gauss(X, Z, 14.f, -39.f, 14.f));
		}
		// beyond the boundary the same farmland, rolling a little more toward the horizon
		H += SStep(R + 30.f, R + 420.f, Rr) * (3.2f * GFbm(X / 230.f, Z / 230.f, 3, 3) + 1.2f);
		return H;
	}
}

float ARobotVillageScenery::MudCm(float UX, float UY) const
{
	if (NX < 2 || NY < 2 || MudGrid.Num() != NX * NY) return 0.f;
	const float X = FMath::Clamp(UX, AX[0], AX[NX - 1]), Y = FMath::Clamp(UY, AY[0], AY[NY - 1]);
	const int32 I = FMath::Clamp(Algo::UpperBound(AX, X) - 1, 0, NX - 2), J = FMath::Clamp(Algo::UpperBound(AY, Y) - 1, 0, NY - 2);
	const float Fx = (X - AX[I]) / FMath::Max(AX[I + 1] - AX[I], 1.f), Fy = (Y - AY[J]) / FMath::Max(AY[J + 1] - AY[J], 1.f);
	return FMath::Lerp(FMath::Lerp(MudGrid[J * NX + I], MudGrid[J * NX + I + 1], Fx), FMath::Lerp(MudGrid[(J + 1) * NX + I], MudGrid[(J + 1) * NX + I + 1], Fx), Fy);
}

float ARobotVillageScenery::LeafFall(const FVector2D& P) const
{
	if (NX < 2 || NY < 2 || LeafGrid.Num() != NX * NY) return 0.f;
	const float X = FMath::Clamp(P.Y * 100.f, AX[0], AX[NX - 1]), Y = FMath::Clamp(P.X * 100.f, AY[0], AY[NY - 1]);
	const int32 I = FMath::Clamp(Algo::UpperBound(AX, X) - 1, 0, NX - 2), J = FMath::Clamp(Algo::UpperBound(AY, Y) - 1, 0, NY - 2);
	const float Fx = (X - AX[I]) / FMath::Max(AX[I + 1] - AX[I], 1.f), Fy = (Y - AY[J]) / FMath::Max(AY[J + 1] - AY[J], 1.f);
	return FMath::Lerp(FMath::Lerp(LeafGrid[J * NX + I], LeafGrid[J * NX + I + 1], Fx), FMath::Lerp(LeafGrid[(J + 1) * NX + I], LeafGrid[(J + 1) * NX + I + 1], Fx), Fy);
}

void ARobotVillageScenery::BuildAutumnTerrain(const FVillageGroundSpec& Spec)
{
	using namespace RobotAlesino;
	const float R = Spec.Radius;
	// the street is dead level only across its own width and verges: the yards beside it keep their gentle roll
	FGround G(Spec, &GBaseAutumn, 4.6f, 12.f, RobotAlesino::Battle::Enabled() ? &VillageStreetGrade : nullptr);
	GFields = MakeFields(R, 1.e9f);
	PondC = RobotAlesino::PondC();

	// ---- axes: 1 m across the village, then opening out to the horizon (cm)
	TArray<float> Ax;
	const float Fine = 126.f;
	for (float V = -Fine; V <= Fine + 0.01f; V += 1.f) Ax.Add(V);
	{
		float S = 1.f, P = Fine;
		TArray<float> Out;
		while (P < 950.f) { S *= 1.12f; P += S; Out.Add(P); }
		for (float V : Out) { Ax.Add(V); Ax.Insert(-V, 0); }
	}
	AX.Reset(); AY.Reset();
	for (float V : Ax) { AX.Add(V * 100.f); AY.Add(V * 100.f); }
	NX = AX.Num(); NY = AY.Num();
	HGrid.SetNumZeroed(NX * NY);
	LeafGrid.SetNumZeroed(NX * NY);
	MudGrid.SetNumZeroed(NX * NY);
	TArray<FLinearColor> Col; Col.SetNumZeroed(NX * NY);
	TArray<FVector2D> Uv1; Uv1.SetNumZeroed(NX * NY);
	TArray<float> Wear, Edge, Yard, Rut, Verge;
	for (TArray<float>* A : { &Wear, &Edge, &Yard, &Rut, &Verge }) A->SetNumZeroed(NX * NY);

	// ---- heights (Unreal X = map z, Y = map x)
	ParallelFor(NY, [&](int32 J)
	{
		for (int32 I = 0; I < NX; ++I)
		{
			const float Mx = AY[J] * 0.01f, Mz = AX[I] * 0.01f;
			const int32 K = J * NX + I;
			const bool bNear = FMath::Abs(Mx) < 210.f && FMath::Abs(Mz) < 210.f;
			float Hm = bNear ? G.Full(Mx, Mz, &Wear[K], &Edge[K], &Yard[K], &Rut[K], &Verge[K]) : G.MainFlat(Mx, Mz, GBaseAutumn(Mx, Mz, R));
			// the fire pond by the church: a steep-sided hollow that holds the rain
			if (bNear) Hm -= PondDepth * (1.f - SStep(0.3f, 1.05f, PondE(FVector2D(Mx, Mz))));
			HGrid[K] = Hm * 100.f;
		}
	});
	{
		float Lo = 1e9f;
		for (float Dz = -9.f; Dz <= 9.f; Dz += 1.f)
			for (float Dx = -9.f; Dx <= 9.f; Dx += 1.f)
				if (PondE(PondC + FVector2D(Dx, Dz)) < 1.f) Lo = FMath::Min(Lo, H(PondC.X + Dx, PondC.Y + Dz));
		PondLevel = Lo + 0.8f;
	}

	// ---- what lies on the ground. Vertex colour: R worn / dry grass, G bare wet earth, B cavity shade, A fallen leaves;
	// UV1: x = standing water (puddles gather where it is high), y = gravel. (M_AL_Terrain, Tools/Alesino/import_alesino.py)
	const FVector2D Wd = WindDir(), Wc(-Wd.Y, Wd.X);
	ParallelFor(NY, [&](int32 J)
	{
		for (int32 I = 0; I < NX; ++I)
		{
			const int32 K = J * NX + I;
			const float Mx = AY[J] * 0.01f, Mz = AX[I] * 0.01f, Rr = FMath::Sqrt(Mx * Mx + Mz * Mz);
			const FVector2D P(Mx, Mz);
			const FVector N = Normal(AX[I], AY[J]);
			const float Slope = 1.f - N.Z;
			const float Hm = Hat(I, J) * 0.01f;
			const bool bFine = FMath::Abs(Mx) < Fine - 3.f && FMath::Abs(Mz) < Fine - 3.f;
			float Dry = FMath::Clamp(0.3f + 0.5f * GFbm(Mx / 22.f, Mz / 22.f, 3, 41) + (Rr > R + 8.f ? 0.15f : 0.f) + Slope * 1.6f, 0.f, 1.f);
			float Mud = Wear[K] * 0.9f + Edge[K] * 0.5f + Yard[K] * 0.25f + Rut[K] * 0.3f + FMath::Max(0.f, Slope - 0.12f) * 3.f
				+ 0.3f * SStep(0.55f, 0.8f, GFbm(Mx / 9.f, Mz / 9.f, 2, 53));
			float Water = 0.4f + Rut[K] * 0.36f - Slope * 6.f, Gravel = Verge[K] * 0.9f + Yard[K] * 0.85f, Leaf = 0.f, Cav = 1.f;
			if (bFine)
			{
				// hollows: darker, wetter; crests a little lighter
				float Avg = 0.f, AvgNear = 0.f;
				for (int32 k = 0; k < 4; ++k) { const float A = k * PI * 0.5f; Avg += HeightCm(AX[I] + FMath::Cos(A) * 450.f, AY[J] + FMath::Sin(A) * 450.f); }
				for (int32 k = 0; k < 8; ++k) { const float A = k * PI * 0.25f + 0.3f; AvgNear += HeightCm(AX[I] + FMath::Cos(A) * 230.f, AY[J] + FMath::Sin(A) * 230.f); }
				Avg *= 0.25f; AvgNear *= 0.125f;
				Cav = FMath::Clamp(1.f + (Hat(I, J) - Avg) * 0.004f, 0.74f, 1.f);
				Water += FMath::Clamp((AvgNear - Hat(I, J)) * 0.07f, -0.3f, 0.5f);
				// the farm yard round the greenhouses and the dug beds: trodden wet earth
				for (const FAlRect& T : GAlTubes) if (InRect(P, FVector2D(T.X, T.Z), T.Deg, T.L * 0.5f, T.W * 0.5f, 5.f)) { Mud += 0.45f; Dry += 0.2f; break; }
				for (const FAlRect& B : GAlBeds) if (InRect(P, FVector2D(B.X, B.Z), B.Deg, B.L * 0.5f, B.W * 0.5f, 0.6f)) { Mud = 1.f; break; }
				// the pond's banks: churned mud down to the water
				const float Pe = PondE(P);
				if (Pe < 1.7f) { Mud = FMath::Max(Mud, 1.f - SStep(1.05f, 1.7f, Pe)); if (Hm < PondLevel + 0.12f) Water = 1.f; }
				// leaves: a tongue downwind of every crown, blown into the lee of houses and against fences
				float Fall = 0.f, Wide = 0.f;
				for (const FAlTree& T : GAlTrees)
				{
					const float Drop = LeafDrop(T.Species);
					if (Drop <= 0.f) continue;
					const float Rc = CrownR(T.Species) * T.Scale;
					const FVector2D D = P - (FVector2D(T.X, T.Z) + Wd * (Rc * 0.75f));
					if (FMath::Abs(D.X) > 42.f || FMath::Abs(D.Y) > 42.f) continue;
					const float Al = FVector2D::DotProduct(D, Wd), Ac = FVector2D::DotProduct(D, Wc);
					const float Sa = Rc * (Al > 0.f ? 2.4f : 1.15f), Sc = Rc * 1.25f;
					Fall += Drop * FMath::Exp(-(Al * Al / (Sa * Sa) + Ac * Ac / (Sc * Sc)) * 1.3f);
					Wide += Drop * FMath::Exp(-D.SizeSquared() / 392.f);
				}
				const float Amb = FMath::Clamp(Wide * 0.6f, 0.f, 1.f);
				Leaf = Fall * 0.75f + Shelter(P) * Amb * 0.6f + Amb * 0.06f;
				for (const FAlFence& F : GAlFences) { const float D = LineDist(P, F.P); if (D < 1.4f) Leaf += (1.f - D / 1.4f) * Amb * 0.7f; }
				Leaf *= (1.f - Wear[K] * 0.6f) * (1.f - Yard[K] * 0.8f);
			}
			else if (Rr > R + 12.f)
			{
				// the fields round the village: some ploughed for the winter, some left as stubble
				const float Field = FieldMask(GFields, Mx, Mz) * (1.f - Wear[K]);
				if (GNoise(Mx / 310.f, Mz / 310.f, 5) > 0.5f) Mud = FMath::Max(Mud, Field * 0.9f); else Dry = FMath::Max(Dry, Field);
			}
			LeafGrid[K] = FMath::Clamp(Leaf, 0.f, 1.f);
			MudGrid[K] = FMath::Clamp(Mud, 0.f, 1.f);
			Col[K] = FLinearColor(FMath::Clamp(Dry, 0.f, 1.f), FMath::Clamp(Mud, 0.f, 1.f), FMath::Clamp(Cav, 0.f, 1.f), LeafGrid[K]);
			Uv1[K] = FVector2D(FMath::Clamp(Water, 0.f, 1.f), FMath::Clamp(Gravel, 0.f, 1.f));
		}
	});

	// ---- the mesh, in chunks of 64 x 64 cells; collision on the chunks within 320 m
	UMaterialInterface* M = FRobotAutumnArt::Mat(TEXT("M_AL_Terrain"));
	if (!M) M = FRobotVillageArt::TerrainMaterial();
	const TArray<FVector2D> NoUv;
	const int32 Step = 64;
	for (int32 J0 = 0; J0 < NY - 1; J0 += Step)
		for (int32 I0 = 0; I0 < NX - 1; I0 += Step)
		{
			const int32 I1 = FMath::Min(I0 + Step, NX - 1), J1 = FMath::Min(J0 + Step, NY - 1);
			const int32 W = I1 - I0 + 1;
			TArray<FVector> V; TArray<int32> T; TArray<FVector> Nm; TArray<FVector2D> Uv, U1; TArray<FLinearColor> Vc; TArray<FProcMeshTangent> Tg;
			for (int32 J = J0; J <= J1; ++J)
				for (int32 I = I0; I <= I1; ++I)
				{
					V.Add(FVector(AX[I], AY[J], Hat(I, J)));
					Nm.Add(Normal(AX[I], AY[J]));
					Uv.Add(FVector2D(AY[J] * 0.01f, AX[I] * 0.01f));
					U1.Add(Uv1[J * NX + I]);
					Vc.Add(Col[J * NX + I]);
					Tg.Add(FProcMeshTangent(FVector(0.f, 1.f, 0.f), false));
				}
			for (int32 J = 0; J < J1 - J0; ++J)
				for (int32 I = 0; I < I1 - I0; ++I)
				{
					const int32 A = J * W + I, B = A + 1, C = A + W, D = C + 1;
					T.Append({ A, D, B, A, C, D });
				}
			const float Ex = FMath::Max(0.f, FMath::Max(AX[I0], -AX[I1])), Ey = FMath::Max(0.f, FMath::Max(AY[J0], -AY[J1]));
			const bool bCollide = FMath::Sqrt(Ex * Ex + Ey * Ey) < 32000.f;
			UProceduralMeshComponent* Pm = NewObject<UProceduralMeshComponent>(this);
			Pm->SetupAttachment(RootComponent);
			Pm->SetMobility(EComponentMobility::Static);
			Pm->bUseAsyncCooking = false; // props are dropped on it straight away
			Pm->SetCollisionProfileName(bCollide ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
			Pm->SetCanEverAffectNavigation(false);
			Pm->CreateMeshSection_LinearColor(0, V, T, Nm, Uv, U1, NoUv, NoUv, Vc, Tg, bCollide);
			Pm->SetMaterial(0, M);
			Pm->SetCastShadow(true);
			Pm->ComponentTags.Add(TEXT("Ground"));
			FRobotFx::TagSurface(Pm, TEXT("soil terrain"));
			Pm->RegisterComponent();
			Chunks.Add(Pm);
		}
}

// ------------------------------------------------------------------ Alesino's roads: draped strips with a ragged edge

void ARobotVillageScenery::Road(const TArray<FVector2D>& Pts, float WidthM, float LiftM, UMaterialInterface* M, float Crown, float EdgeM, float Dirt, float Ruts, float Step, bool bClosed)
{
	if (Pts.Num() < 2 || !M) return;
	TArray<FVector2D> P;
	for (int32 i = 0; i + 1 < Pts.Num(); ++i)
	{
		const float L = FVector2D::Distance(Pts[i], Pts[i + 1]);
		const int32 N = FMath::Max(1, FMath::CeilToInt(L / Step));
		for (int32 k = 0; k < N; ++k) P.Add(FMath::Lerp(Pts[i], Pts[i + 1], float(k) / N));
	}
	P.Add(Pts.Last());
	const int32 NP = P.Num();
	// across: the solid middle, then a band that breaks up toward a transparent edge
	const float Hw = WidthM * 0.5f, E = FMath::Clamp(EdgeM, 0.05f, Hw * 0.8f), In = (Hw - E) / Hw;
	TArray<float> Us = { -1.f, -(In + 1.f) * 0.5f, -In, -In * 0.5f, 0.f, In * 0.5f, In, (In + 1.f) * 0.5f, 1.f };
	const int32 NK = Us.Num();
	TArray<FVector> V; TArray<int32> T; TArray<FVector> Nm; TArray<FVector2D> Uv; TArray<FLinearColor> Vc; TArray<FProcMeshTangent> Tg;
	for (int32 s = 0; s < P.Num(); ++s)
	{
		// (a closed ring: the last point is the first again, and the direction carries on round)
		const FVector2D D0 = bClosed ? (P[s == NP - 1 ? 1 : s + 1] - P[s == 0 ? NP - 2 : s - 1]).GetSafeNormal() : (P[FMath::Min(s + 1, NP - 1)] - P[FMath::Max(s - 1, 0)]).GetSafeNormal();
		const FVector2D Across(-D0.Y, D0.X);
		// the strip's ends fade out too, so one road runs into another without a cut line
		const float EndFade = bClosed ? 1.f : FMath::Clamp(FMath::Min(float(s), float(NP - 1 - s)) * Step / FMath::Max(E, 0.5f), 0.f, 1.f);
		for (int32 k = 0; k < NK; ++k)
		{
			const float U = Us[k], Au = FMath::Abs(U);
			const FVector2D Q = P[s] + Across * (U * Hw);
			const float Rim = Au > In ? (Au - In) / FMath::Max(1.f - In, 1e-3f) : 0.f; // 0 on the solid part .. 1 at the edge
			const float Z = H(Q) + LiftM * (1.f - 0.6f * Rim) + Crown * (1.f - U * U);
			V.Add(FVector(Q.Y * 100.f, Q.X * 100.f, Z * 100.f));
			Nm.Add(Normal(Q.Y * 100.f, Q.X * 100.f));
			Uv.Add(FVector2D(Q.X, Q.Y));
			// water: along the edges of a crowned road and in a lane's wheel tracks
			const float Track = Ruts > 0.f ? FMath::Exp(-FMath::Square((Au * Hw - FMath::Min(0.85f, Hw * 0.42f)) / 0.32f)) * Ruts : 0.f;
			const float Wet = FMath::Clamp(0.3f + (Crown > 0.f ? 0.22f * Au * Au : 0.f) + Track * 0.45f, 0.f, 1.f);
			Vc.Add(FLinearColor(FMath::Clamp(Dirt * (0.15f + 0.85f * FMath::Max(Rim, Au * Au * 0.5f)), 0.f, 1.f), Wet, 0.f, FMath::Min(1.f - Rim, EndFade)));
			Tg.Add(FProcMeshTangent(FVector(Across.Y, Across.X, 0.f), false));
		}
	}
	for (int32 s = 0; s + 1 < P.Num(); ++s)
		for (int32 k = 0; k + 1 < NK; ++k)
		{
			const int32 A = s * NK + k, B = A + 1, C = A + NK, D = C + 1;
			AddTri(T, V, A, B, D); AddTri(T, V, A, D, C);
		}
	UProceduralMeshComponent* Pm = NewObject<UProceduralMeshComponent>(this);
	Pm->SetupAttachment(RootComponent);
	Pm->SetMobility(EComponentMobility::Static);
	Pm->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Pm->SetCollisionObjectType(ECC_WorldStatic);
	Pm->SetCollisionResponseToAllChannels(ECR_Ignore);
	Pm->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	Pm->SetCanEverAffectNavigation(false);
	Pm->CreateMeshSection_LinearColor(0, V, T, Nm, Uv, Vc, Tg, true);
	Pm->SetMaterial(0, M);
	FRobotFx::TagSurface(Pm, TEXT("village road"));
	Pm->SetCastShadow(false);
	Pm->RegisterComponent();
	Drapes.Add(Pm);
}

void ARobotVillageScenery::RoadPatch(const FVector2D& C, float Deg, float L, float W, float LiftM, UMaterialInterface* M, bool bRound, float EdgeM, float Dirt, float Water)
{
	if (!M) return;
	const float A = FMath::DegreesToRadians(Deg), Co = FMath::Cos(A), Sn = FMath::Sin(A);
	const int32 NL = FMath::Clamp(FMath::CeilToInt(L / 1.1f), 4, 90) + 1, NW = FMath::Clamp(FMath::CeilToInt(W / 1.1f), 4, 90) + 1;
	TArray<FVector> V; TArray<int32> T; TArray<FVector> Nm; TArray<FVector2D> Uv; TArray<FLinearColor> Vc; TArray<FProcMeshTangent> Tg;
	for (int32 j = 0; j < NW; ++j)
		for (int32 i = 0; i < NL; ++i)
		{
			float U = float(i) / (NL - 1) * 2.f - 1.f, Vv = float(j) / (NW - 1) * 2.f - 1.f;
			// how far in from the rim (m)
			float In;
			if (bRound)
			{
				const float U2 = U * FMath::Sqrt(1.f - Vv * Vv * 0.5f), V2 = Vv * FMath::Sqrt(1.f - U * U * 0.5f);
				U = U2; Vv = V2;
				In = (1.f - FMath::Sqrt(U * U + Vv * Vv)) * FMath::Min(L, W) * 0.5f;
			}
			else In = FMath::Min((1.f - FMath::Abs(U)) * L * 0.5f, (1.f - FMath::Abs(Vv)) * W * 0.5f);
			const float Rim = 1.f - FMath::Clamp(In / FMath::Max(EdgeM, 0.05f), 0.f, 1.f);
			const float Lx = U * L * 0.5f, Lz = Vv * W * 0.5f;
			const FVector2D Q(C.X + Lx * Co - Lz * Sn, C.Y + Lx * Sn + Lz * Co);
			V.Add(FVector(Q.Y * 100.f, Q.X * 100.f, (H(Q) + LiftM * (1.f - 0.6f * Rim)) * 100.f));
			Nm.Add(Normal(Q.Y * 100.f, Q.X * 100.f));
			Uv.Add(FVector2D(Q.X, Q.Y));
			Vc.Add(FLinearColor(FMath::Clamp(Dirt * (0.15f + 0.85f * Rim), 0.f, 1.f), Water, 0.f, 1.f - Rim));
			Tg.Add(FProcMeshTangent(FVector(Sn, Co, 0.f), false));
		}
	for (int32 j = 0; j + 1 < NW; ++j)
		for (int32 i = 0; i + 1 < NL; ++i)
		{
			const int32 Aa = j * NL + i, B = Aa + 1, Cc = Aa + NL, D = Cc + 1;
			AddTri(T, V, Aa, B, D); AddTri(T, V, Aa, D, Cc);
		}
	UProceduralMeshComponent* Pm = NewObject<UProceduralMeshComponent>(this);
	Pm->SetupAttachment(RootComponent);
	Pm->SetMobility(EComponentMobility::Static);
	Pm->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Pm->SetCollisionObjectType(ECC_WorldStatic);
	Pm->SetCollisionResponseToAllChannels(ECR_Ignore);
	Pm->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
	Pm->SetCanEverAffectNavigation(false);
	Pm->CreateMeshSection_LinearColor(0, V, T, Nm, Uv, Vc, Tg, true);
	Pm->SetMaterial(0, M);
	FRobotFx::TagSurface(Pm, TEXT("village ground patch"));
	Pm->SetCastShadow(false);
	Pm->RegisterComponent();
	Drapes.Add(Pm);
}
