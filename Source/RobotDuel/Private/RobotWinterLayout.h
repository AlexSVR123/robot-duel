// Frostpeak Pass "Whiteout": the plan (map metres: x across, west negative; z toward the red base; Unreal X = z, Y = x).
// Shared by the terrain (RobotWinterGround.cpp), the layout (RobotWinter.cpp), the nav grid, the weather and the review.
//
//                         red base (0, +240)
//          NW wood    hill   avalanche valley   hill    NE wood
//                       \  spur 1 / spur 2 (chicane) /
//   west road ---- north cross valley (z ~ +92) ---- east road
//        |      [west massif]   ramp    [east massif]     |      gorge
//   A GLACIER  ==ice chimney==  B AVALANCHE  ==adit==  C OLD MINE  | ~~~ broken viaduct
//    WORKS       (slot canyon)    RELAY     (tunnel)   FUNICULAR   |
//   (-205, 0)                     (0, 0)                (205, 0)   x = 262
//        |      [west massif]   ramp    [east massif]     |
//   west road ---- south cross valley (z ~ -92) ---- east road
//                         blue base (0, -240)
//
// Everything a robot cannot cross is "rock": RockDepth() > 0 (metres inside the rock), or the gorge / the icefall
// (Blocked()). The ground rises into a cliff exactly there, the nav grid and the robot walls are cut from the same
// function, so what you see, what stops you and what the AI plans round are one shape. The gameplay shapes are mirror
// symmetric across z = 0 (both teams get the same distances and cover); the ice chimney, the adit, the noise, the
// buildings' dressing and everything outside the field are not.
#pragma once

#include "CoreMinimal.h"

namespace RobotWinter
{
	/** the ring the shared code knows (minimap scale, AI ring push, sector fallback); the real edge is the rock */
	constexpr float Radius = 340.f;
	constexpr float Spawn = 240.f;
	/** exactly three control points on this map, in every team size */
	constexpr int32 Points = 3;
	constexpr float BaseR = 27.f, BaseH = 2.f;
	/** the three places */
	constexpr float GlacierX = -205.f, GlacierR = 18.f, GlacierFloor = -4.f, GlacierIce = 30.f;
	constexpr float RelayR = 16.f, RelayH = 16.f;
	constexpr float MineX = 205.f, MineR = 17.f, MineH = 6.f;
	/** the massifs between the relay and the flanks */
	constexpr float MassifX = 104.f, MassifHalfX = 36.f, MassifHalfZ = 66.f;
	/** the edge of the gorge east of the mine, its floor */
	constexpr float GorgeX = 262.f, GorgeFloor = -120.f;
	/** the old constants other files still read (the frozen lake = the glacier basin) */
	constexpr float LakeX = GlacierX, LakeIce = GlacierIce, LakeLevel = GlacierFloor;
	constexpr float HideRange = 26.f;

	inline float Smooth(float A, float B, float X) { const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f); return T * T * (3.f - 2.f * T); }
	inline float SegDistM(const FVector2D& P, const FVector2D& A, const FVector2D& B)
	{
		const FVector2D D = B - A;
		const float T = FMath::Clamp(FVector2D::DotProduct(P - A, D) / FMath::Max(D.SizeSquared(), 1e-6), 0.f, 1.f);
		return FVector2D::Distance(P, A + D * T);
	}
	inline float PolyDist(const FVector2D& P, std::initializer_list<FVector2D> L)
	{
		float D = 1.e9f; const FVector2D* A = nullptr;
		for (const FVector2D& B : L) { if (A) D = FMath::Min(D, SegDistM(P, *A, B)); A = &B; }
		return D;
	}
	/** signed distance to a rounded box (negative inside) */
	inline float SdBox(const FVector2D& P, const FVector2D& C, const FVector2D& Half, float R)
	{
		const FVector2D Q((FMath::Abs(P.X - C.X) - (Half.X - R)), (FMath::Abs(P.Y - C.Y) - (Half.Y - R)));
		return FVector2D(FMath::Max(Q.X, 0.), FMath::Max(Q.Y, 0.)).Size() + FMath::Min(FMath::Max(Q.X, Q.Y), 0.) - R;
	}
	inline float LHash(int32 X, int32 Y, int32 Seed)
	{
		uint32 H = uint32(X) * 374761393u + uint32(Y) * 668265263u + uint32(Seed) * 1442695041u;
		H = (H ^ (H >> 13)) * 1274126177u; H = H ^ (H >> 16);
		return (H & 0xffffff) / float(0xffffff);
	}
	inline float LNoise(float X, float Y, int32 Seed)
	{
		const float X0 = FMath::FloorToFloat(X), Y0 = FMath::FloorToFloat(Y), Fx = X - X0, Fy = Y - Y0;
		const float Sx = Fx * Fx * (3.f - 2.f * Fx), Sy = Fy * Fy * (3.f - 2.f * Fy);
		const int32 I = int32(X0), J = int32(Y0);
		return FMath::Lerp(FMath::Lerp(LHash(I, J, Seed), LHash(I + 1, J, Seed), Sx), FMath::Lerp(LHash(I, J + 1, Seed), LHash(I + 1, J + 1, Seed), Sx), Sy);
	}
	/** about -1..1 */
	inline float LFbm(float X, float Y, int32 Oct, int32 Seed)
	{
		float Sum = 0.f, Amp = 0.5f, Norm = 0.f, F = 1.f;
		for (int32 o = 0; o < Oct; ++o) { Sum += (LNoise(X * F, Y * F, Seed + o * 31) - 0.5f) * Amp; Norm += Amp; Amp *= 0.5f; F *= 2.03f; }
		return Sum / Norm * 2.f;
	}

	// ---------------------------------------------------------------- the ways through the massifs
	/** the ice chimney: a slot canyon through the west massif, glacier basin to the relay (no straight line through it) */
	inline float ChimneyDist(const FVector2D& P) { return PolyDist(P, { { -152.f, 0.f }, { -128.f, 28.f }, { -98.f, -28.f }, { -74.f, 2.f }, { -58.f, 0.f } }); }
	/** the adit: the mine's roofed gallery through the east massif, mine yard to the relay */
	inline float AditDist(const FVector2D& P) { return PolyDist(P, { { 152.f, 0.f }, { 128.f, -28.f }, { 98.f, 28.f }, { 74.f, -2.f }, { 58.f, 0.f } }); }
	constexpr float ChimneyHalf = 7.5f, AditHalf = 7.5f;
	/** under the adit's rock roof (the weather: no snow, little wind in here) */
	inline bool InAdit(const FVector2D& P) { return P.X > 66.f && P.X < 146.f && AditDist(P) < AditHalf + 1.f; }

	// ---------------------------------------------------------------- rock
	inline const TArray<TArray<FVector2D>>& Tracks();
	/** the glacier's bed: distance (m) outside the trough it comes down through the west wall (< 0 = on the glacier) */
	inline float GlacierTrough(float X, float Z) { return SegDistM(FVector2D(X, Z), FVector2D(-250.f, 0.f), FVector2D(-600.f, 40.f)) - 62.f; }
	/** the outer wall: metres outside the cirque that rings the pass (> 0). The east side opens onto the gorge (its
	 *  far wall beyond it), the glacier's trough cuts the west side. */
	inline float OuterWall(float X, float Z)
	{
		float Out = SdBox(FVector2D(X, Z), FVector2D(40.f, 0.f), FVector2D(358.f, 272.f), 90.f) + 7.f * LFbm(X / 55.f, Z / 55.f, 2, 71);
		if (X < -200.f) Out = FMath::Min(Out, GlacierTrough(X, Z));
		return Out;
	}
	/** metres inside solid rock (> 0), or the distance to the nearest rock (< 0). Robots, shots and sight stop at 0. */
	inline float RockDepth(float X, float Z)
	{
		const float Az = FMath::Abs(Z), Ax = FMath::Abs(X);
		const FVector2D P(X, Z), Pm(X, Az), Pq(Ax, Az);
		// the two massifs, each cut through by its passage
		float M = -SdBox(Pq, FVector2D(MassifX, 0.f), FVector2D(MassifHalfX, MassifHalfZ), 26.f);
		M = FMath::Min(M, (X < 0.f ? ChimneyDist(P) - ChimneyHalf : AditDist(P) - AditHalf));
		float D = M;
		// the four hills between the outer roads and the avalanche valley
		D = FMath::Max(D, -SdBox(Pq, FVector2D(100.f, 160.f), FVector2D(50.f, 38.f), 24.f));
		// the chicane: two rock spurs across the valley between each base and the relay
		D = FMath::Max(D, 9.8f - SegDistM(Pm, FVector2D(-52.f, 188.f), FVector2D(8.f, 182.f)));
		D = FMath::Max(D, 9.8f - SegDistM(Pm, FVector2D(52.f, 142.f), FVector2D(-8.f, 136.f)));
		// the relay plateau's scarp either side of the main ramp (the side gullies stay open at |x| 44..60)
		D = FMath::Max(D, 5.f - SegDistM(Pq, FVector2D(21.f, 66.f), FVector2D(41.f, 66.f)));
		D = FMath::Max(D, 6.f - SegDistM(Pq, FVector2D(63.f, 70.f), FVector2D(70.f, 64.f)));
		// the glacier basin's moraine rim and the mine yard's spoil bank: partial walls toward the cross valleys
		D = FMath::Max(D, 8.f - SegDistM(Pq, FVector2D(192.f, 56.f), FVector2D(160.f, 50.f)));
		// rock fins that break the long views: every road outside the three places runs through an S-bend
		//   the cross valleys: one fin down from the hill, one up from the massif
		D = FMath::Max(D, 7.f - SegDistM(Pq, FVector2D(150.f, 122.f), FVector2D(150.f, 97.f)));
		D = FMath::Max(D, 7.f - SegDistM(Pq, FVector2D(76.f, 66.f), FVector2D(76.f, 87.f)));
		//   the outer roads: one out from the hill's corner, one in from the cirque wall, overlapping
		D = FMath::Max(D, 8.f - SegDistM(Pq, FVector2D(150.f, 118.f), FVector2D(222.f, 118.f)));
		D = FMath::Max(D, 8.f - SegDistM(Pq, FVector2D(330.f, 160.f), FVector2D(214.f, 160.f)));
		//   the roads out of the bases: one down from the cirque wall, one up from the hill
		D = FMath::Max(D, 8.f - SegDistM(Pq, FVector2D(62.f, 280.f), FVector2D(62.f, 240.f)));
		D = FMath::Max(D, 8.f - SegDistM(Pq, FVector2D(104.f, 196.f), FVector2D(104.f, 230.f)));
		// Protect the authored travel corridors from small terrain fins. The same cut
		// shapes visible terrain, collision and navigation, with room for the widest hull.
		// Main routes: 23 m; flanking gullies: 22 m. Keep the outer map boundary intact.
		if(D > -10.f && D < 12.f) {
		 const auto& Routes=Tracks();
		 for(int32 R=0;R<Routes.Num();++R) {
		  const float Half=R<10?11.5f:11.f;
		  for(int32 I=0;I+1<Routes[R].Num();++I) D=FMath::Min(D,SegDistM(P,Routes[R][I],Routes[R][I+1])-Half);
		 }
		}
		return FMath::Max(D, OuterWall(X, Z));
	}
	/** where the gorge's edge runs (x at z): wobbling a little so the rim is not a ruled line */
	inline float GorgeEdge(float Z) { return GorgeX + 5.f * FMath::Sin(Z / 37.f) + 3.f * FMath::Sin(Z / 13.f + 1.3f); }
	/** on the icefall above the glacier basin (ice, too broken to walk) */
	inline bool OnIcefall(float X, float Z) { return X < -246.f && GlacierTrough(X, Z) < 0.f; }
	/** on the glacier basin's flat ice */
	inline bool OnIce(float X, float Z) { return FVector2D::Distance(FVector2D(X, Z), FVector2D(GlacierX, 0.f)) < GlacierIce + 2.f; }
	/** Can a robot stand here? (rock, the gorge, the icefall) Pad = keep this far from the edge (m). */
	inline bool Blocked(float X, float Z, float Pad = 0.f)
	{
		if (RockDepth(X, Z) > -Pad) return true;
		if (X > GorgeEdge(Z) - 3.f - Pad) return true;
		if (X < -249.f + Pad && FMath::Abs(Z) < 70.f) return true;
		return false;
	}

	// ---------------------------------------------------------------- ground
	/** shops: one inside each base's rock shelter, on the team's right */
	inline FVector2D Shop(int32 I) { return I == 0 ? FVector2D(42.f, -236.f) : FVector2D(-42.f, 236.f); }
	/** the walkable ground before noise (m): base yards 2, valleys 4-6, the glacier basin -4, the relay 16, the mine 6 */
	inline float FloorH(float X, float Z)
	{
		const float Az = FMath::Abs(Z), Ax = FMath::Abs(X);
		float H = 4.f + 1.5f * Smooth(40.f, 110.f, Az) * Smooth(200.f, 120.f, Az);
		// the relay plateau: flat between the massifs, the main ramp down the middle (to |z| 112), short scarps beside
		// it, the side gullies at |x| 44..60 (to |z| 100); along x it runs down through the chimney and the adit
		const float RampEnd = FMath::Lerp(112.f, 78.f, Smooth(14.f, 24.f, Ax)) + 24.f * Smooth(40.f, 46.f, Ax) * Smooth(64.f, 58.f, Ax);
		const float Pl = (1.f - Smooth(60.f, RampEnd, Az)) * (1.f - Smooth(60.f, 150.f, Ax));
		H = FMath::Lerp(H, RelayH, Pl);
		// the glacier basin and the mine shelf
		const float Dg = FVector2D::Distance(FVector2D(X, Z), FVector2D(GlacierX, 0.f));
		H = FMath::Lerp(GlacierFloor, H, Smooth(GlacierIce + 4.f, 66.f, Dg));
		const float Dm = FVector2D::Distance(FVector2D(X, Z), FVector2D(MineX, 0.f));
		H = FMath::Lerp(MineH, H, Smooth(36.f, 68.f, Dm));
		// the mine's loading ramp up to the viaduct's abutment on the gorge's edge
		H = FMath::Lerp(H, MineH + 5.5f, Smooth(226.f, 247.f, X) * (1.f - Smooth(7.f, 12.f, FMath::Abs(Z - 4.f))));
		// base yards
		const float Db = FVector2D::Distance(FVector2D(X, Az), FVector2D(0.f, Spawn));
		H = FMath::Lerp(BaseH, H, Smooth(BaseR, BaseR + 18.f, Db));
		return H;
	}

	// ---------------------------------------------------------------- roads
	/** trodden tracks (map m polylines): the ways robots and the old miners took. First half: z >= 0; mirrored below. */
	inline const TArray<TArray<FVector2D>>& Tracks()
	{
		static TArray<TArray<FVector2D>> T;
		if (T.Num()) return T;
		const TArray<TArray<FVector2D>> Half = {
			// base through the chicane and up the main ramp to the relay
			{ { 0.f, 236.f }, { 10.f, 212.f }, { 34.f, 190.f }, { 30.f, 166.f }, { -30.f, 152.f }, { -34.f, 126.f }, { -8.f, 108.f }, { 0.f, 84.f }, { 0.f, 30.f }, { 0.f, 6.f } },
			// the west road to the glacier works: out of the base through the S-bend, round the hill, through the second
			{ { -8.f, 236.f }, { -40.f, 216.f }, { -82.f, 214.f }, { -86.f, 250.f }, { -130.f, 252.f }, { -182.f, 206.f }, { -192.f, 140.f }, { -240.f, 138.f }, { -238.f, 96.f }, { -220.f, 50.f }, { -208.f, 14.f } },
			// the east road to the mine
			{ { 8.f, 236.f }, { 40.f, 216.f }, { 82.f, 214.f }, { 86.f, 250.f }, { 130.f, 252.f }, { 182.f, 206.f }, { 192.f, 140.f }, { 240.f, 138.f }, { 238.f, 96.f }, { 216.f, 50.f }, { 206.f, 14.f } },
			// the cross valley, road to road past the foot of the ramp
			{ { -238.f, 96.f }, { -170.f, 80.f }, { -128.f, 78.f }, { -100.f, 106.f }, { -52.f, 102.f }, { -8.f, 108.f } },
			{ { 238.f, 96.f }, { 170.f, 80.f }, { 128.f, 78.f }, { 100.f, 106.f }, { 52.f, 102.f }, { 8.f, 108.f } },
			// the side gullies up to the relay
			{ { -52.f, 102.f }, { -52.f, 62.f }, { -44.f, 34.f }, { -38.f, 6.f }, { -14.f, 2.f } },
			{ { 52.f, 102.f }, { 52.f, 62.f }, { 40.f, 40.f }, { 14.f, 12.f } },
		};
		for (const TArray<FVector2D>& L : Half)
		{
			T.Add(L);
			TArray<FVector2D> M = L; for (FVector2D& P : M) P.Y = -P.Y;
			T.Add(M);
		}
		// the ice chimney and the adit
		T.Add({ { -190.f, 0.f }, { -152.f, 0.f }, { -128.f, 28.f }, { -98.f, -28.f }, { -74.f, 2.f }, { -58.f, 0.f }, { -16.f, 0.f } });
		T.Add({ { 190.f, 0.f }, { 152.f, 0.f }, { 128.f, -28.f }, { 98.f, 28.f }, { 74.f, -2.f }, { 58.f, 0.f }, { 16.f, 0.f } });
		return T;
	}
	inline float TrackDist(const FVector2D& P)
	{
		float Best = 1e9f;
		for (const TArray<FVector2D>& L : Tracks())
			for (int32 i = 0; i + 1 < L.Num(); ++i) Best = FMath::Min(Best, SegDistM(P, L[i], L[i + 1]));
		return Best;
	}

	// ---------------------------------------------------------------- woods
	/** conifer woods: centre (map m) and radius. Robots inside are hidden from anything farther than HideRange. */
	struct FWood { FVector2D C; float R; };
	inline const TArray<FWood>& Woods()
	{
		static const TArray<FWood> W = {
			// the corner woods beside the outer roads
			{ { -236.f, 196.f }, 34.f }, { { -236.f, -196.f }, 34.f }, { { 222.f, 204.f }, 30.f }, { { 222.f, -204.f }, 30.f },
			// groves in the cross valleys and by the bases
			{ { -150.f, 104.f }, 14.f }, { { -150.f, -104.f }, 14.f }, { { 132.f, 106.f }, 13.f }, { { 132.f, -106.f }, 13.f },
			{ { -134.f, 232.f }, 15.f }, { { 134.f, -232.f }, 15.f }, { { 134.f, 232.f }, 13.f }, { { -134.f, -232.f }, 13.f },
			// the stand on the mine's side of the avalanche valley, and the dwarf pines over the glacier works
			{ { 40.f, 116.f }, 10.f }, { { -40.f, -116.f }, 10.f }, { { -244.f, 62.f }, 12.f }, { { -244.f, -62.f }, 12.f },
		};
		return W;
	}
	inline bool InWood(const FVector2D& P, float Pad = 0.f)
	{
		for (const FWood& W : Woods()) if (FVector2D::Distance(P, W.C) < W.R + Pad) return true;
		return false;
	}

	// ---------------------------------------------------------------- shelter
	/** 0 = open to the sky and the wind, 1 = under a roof or deep in the lee of a big rock (the weather thins out, no
	 *  snow settles). The adit, the chimney's overhangs, the pump hall, the relay's lower floor and the mine sheds. */
	inline float Shelter(const FVector2D& P)
	{
		if (InAdit(P)) return 1.f;
		float S = 0.f;
		// the slot canyon: walls close overhead
		if (P.X < -66.f && P.X > -146.f) S = FMath::Max(S, 0.6f * (1.f - Smooth(ChimneyHalf - 2.f, ChimneyHalf + 2.f, ChimneyDist(P))));
		// the roofed halls (kept in step with RobotWinter.cpp)
		auto Hall = [&](float Cx, float Cz, float Hx, float Hz) { if (FMath::Abs(P.X - Cx) < Hx && FMath::Abs(P.Y - Cz) < Hz) S = 1.f; };
		Hall(-222.f, -22.f, 9.f, 6.5f);   // pump hall
		Hall(-22.f, 20.f, 10.f, 7.f);     // relay station, buried wing
		Hall(214.f, 26.f, 11.f, 7.f);     // funicular terminal
		Hall(186.f, -24.f, 8.f, 6.f);     // ore shed
		return S;
	}
}
