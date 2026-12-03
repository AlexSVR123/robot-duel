// The Village map's plan: Alesino, drawn from the user's reference picture and checked against OpenStreetMap.
// The tables themselves are generated (RobotVillageLayout.inl, by Tools/Alesino/layout.py, which also draws the
// overlay of this plan on the picture). Map metres: x along Ulitsa Tsentralnaya (north-west +, the junction with
// the west road; Ozyornaya is at -x), z across it (south-west +, the red base); true scale; the origin is the
// middle of the street between its two junctions. Angles: degrees from +x toward +z.
// Handedness: a map point (x, z) stands at Unreal (X = z, Y = x), and Unreal's ground turns clockwise from +X to
// +Y seen from above, so +x has to lie clockwise of +z on the real map: north-west. (With +x to the south-east,
// as the first Village map had it, the village is built as its own mirror image.)
// A piece whose own +X should point along map angle D gets Unreal yaw 90 - D; its +Y then points along D - 90.
#pragma once
#include "CoreMinimal.h"
#include "RobotVillageBattle.h"

namespace RobotAlesino
{
	/** Kind: 0 asphalt, 1 dirt lane, 2 concrete footpath, 3 gravel */
	struct FAlRoad { const TCHAR* Name; int32 Kind; float W; TArray<FVector2D> P; };
	/** Family: 0 agro-town cottage, 1 brick house, 2 old wooden house, 3 shed, 4 garage, 5 the big brick house.
	 *  Roof: colour 0 teal, 1 dark red, 2 brown, 3 dark brown, 4 blue-grey, 5 slate, 6 green, 7 orange, 8 white-grey, 9 dark grey.
	 *  Wall: 0 cream siding, 1 red brick, 2 yellow brick, 3 logs, 4 white plaster, 5 grey plaster, 6 steel sheet, 7 green boards, 8 blue boards.
	 *  bInside: within reach of the play area (built destructible); otherwise it is backdrop beyond the boundary. */
	struct FAlHouse { const TCHAR* Name; float X, Z, L, W, Deg, WallH; int32 Family, Roof, Wall; bool bInside; };
	struct FAlRect { float X, Z, L, W, Deg; int32 Kind; };
	/** Kind: 0 wooden pickets, 1 profiled steel sheet, 2 welded mesh, 3 pole fence */
	struct FAlFence { int32 Kind; TArray<FVector2D> P; };
	/** Species: 0 birch, 1 maple, 2 lime, 3 oak, 4 apple, 5 shrub, 6 spruce */
	struct FAlTree { float X, Z; int32 Species; float Scale; };
	/** Kind: 0 saloon, 1 hatchback, 2 van, 3 pickup */
	struct FAlCar { float X, Z, Deg; int32 Kind, Color; };
	struct FAlPoleLine { const TCHAR* Name; float Spacing; int32 Lamps; TArray<FVector2D> P; };

#include "RobotVillageLayout.inl"

	constexpr float Radius = 105.f, Spawn = 82.f;
	/** the level street between its two junctions, and how far the asphalt strip runs on past them */
	constexpr float StreetHalf = 90.9f, StreetW = 6.8f;

	inline FVector2D Dir(float Deg) { const float R = FMath::DegreesToRadians(Deg); return FVector2D(FMath::Cos(R), FMath::Sin(R)); }
	/** inside a rotated rectangle (centre, half length along Deg, half width), grown by Pad */
	inline bool InRect(const FVector2D& P, const FVector2D& C, float Deg, float HalfL, float HalfW, float Pad = 0.f)
	{
		const FVector2D A = Dir(Deg), D = P - C;
		return FMath::Abs(FVector2D::DotProduct(D, A)) < HalfL + Pad && FMath::Abs(D.X * -A.Y + D.Y * A.X) < HalfW + Pad;
	}
	inline float LineDist(const FVector2D& P, const TArray<FVector2D>& L)
	{
		float Best = 1e9f;
		for (int32 i = 0; i + 1 < L.Num(); ++i)
		{
			const FVector2D D = L[i + 1] - L[i];
			const float T = FMath::Clamp(FVector2D::DotProduct(P - L[i], D) / FMath::Max(D.SizeSquared(), 1e-6), 0.f, 1.f);
			Best = FMath::Min(Best, FVector2D::Distance(P, L[i] + D * T));
		}
		return Best;
	}
	inline float Hash01(const FVector2D& P, int32 Seed)
	{
		uint32 H = uint32(int32(P.X * 37.f)) * 374761393u + uint32(int32(P.Y * 53.f)) * 668265263u + uint32(Seed) * 1442695041u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return ((H ^ (H >> 16)) & 0xffffff) / float(0xffffff);
	}
	/** distance to the nearest road's edge (negative on a road); the street itself included. Kinds: bit mask, 0 = all */
	inline float RoadDist(const FVector2D& P, int32* OutKind = nullptr)
	{
		float D = FMath::Max(FMath::Abs(P.Y), FMath::Abs(P.X) - StreetHalf - 4.f) - StreetW * 0.5f;
		int32 Kind = 0;
		for (const FAlRoad& R : GAlRoads)
		{
			const float E = LineDist(P, R.P) - R.W * 0.5f;
			if (E < D) { D = E; Kind = R.Kind; }
		}
		const float Lp = FVector2D::Distance(P, FVector2D(GAlLoopX, GAlLoopZ));
		const float El = FMath::Max(Lp - GAlLoopR, GAlLoopIsland - Lp);
		if (El < D) { D = El; Kind = 0; }
		if (OutKind) *OutKind = Kind;
		return D;
	}
	/** inside a house, the church or a greenhouse, grown by Pad (the yard shed and the backdrop houses too) */
	inline bool InBuilding(const FVector2D& P, float Pad, float* OutHeight = nullptr)
	{
		for (const FAlHouse& H : GAlHouses)
			if (InRect(P, FVector2D(H.X, H.Z), H.Deg, H.L * 0.5f, H.W * 0.5f, Pad)) { if (OutHeight) *OutHeight = H.WallH + H.W * 0.3f; return true; }
		if (InRect(P, FVector2D(GAlChurchX, GAlChurchZ), GAlChurchDeg, 8.6f, 4.6f, Pad)) { if (OutHeight) *OutHeight = 9.f; return true; }
		for (const FAlRect& T : GAlTubes)
			if (InRect(P, FVector2D(T.X, T.Z), T.Deg, T.L * 0.5f, T.W * 0.5f, Pad)) { if (OutHeight) *OutHeight = T.W * 0.52f; return true; }
		return false;
	}
	/** the two bases' yards and the shop pads stay clear */
	inline bool Clear(const FVector2D& P, float RadM)
	{
		if (Battle::Enabled())
		{
			for (int32 Team = 0; Team < 2; ++Team)
				if (InRect(P, Battle::BaseCourt(Team), 0.f, Battle::BaseHalf().X, Battle::BaseHalf().Y, RadM)) return false;
			for (const Battle::FBeaconSpec& B : Battle::BeaconSpecs)
				if (FVector2D::Distance(P, B.C) < B.R + RadM + 1.f) return false;
			if (FVector2D::Distance(P, Battle::TowerCenter()) < Battle::TowerPadRadius + RadM) return false;
			for (const Battle::FCoverSpec& C : Battle::CoverSpecs)
				if (InRect(P, C.C, C.Deg, C.L * .5f, C.W * .5f, RadM + 1.f)) return false;
		}
		for (float Sg : { -1.f, 1.f })
			if (FMath::Abs(P.Y - Sg * (Spawn + 1.f)) < RadM + 9.f && FMath::Abs(P.X) < RadM + 25.f) return false;
		for (int32 i = 0; i < 2; ++i)
			if (FVector2D::Distance(P, FVector2D(GAlShopX[i], GAlShopZ[i])) < RadM + 8.5f) return false;
		return true;
	}

	// ---- the wind. It blows from the west-south-west all match, toward the east-north-east (azimuth 70): toward
	// -z with some -x in map metres. Gusts only change its strength.
	inline FVector2D WindDir() { return FVector2D(-0.5f, -0.866f); }
	/** the fire pond by the church (the dark shape in the picture, read as water): centre, half sizes, angle, depth (m) */
	inline FVector2D PondC() { return FVector2D(GAlPit.X - 0.8f, GAlPit.Z - 3.4f); }
	constexpr float PondHalfL = 8.2f, PondHalfW = 3.6f, PondDepth = 1.7f;
	inline float PondE(const FVector2D& P)
	{
		const FVector2D A = Dir(GAlPit.Deg), D = P - PondC();
		return FMath::Sqrt(FMath::Square(FVector2D::DotProduct(D, A) / PondHalfL) + FMath::Square((D.X * -A.Y + D.Y * A.X) / PondHalfW));
	}
	/** how sheltered a point is: 0 = in the open wind, 1 = close behind a wall. Houses, the church and the
	 *  greenhouses throw a lee six times their height long. */
	inline float Shelter(const FVector2D& P)
	{
		const FVector2D W = WindDir(), Wc(-W.Y, W.X);
		float S = 0.f;
		auto Lee = [&](const FVector2D& C, float Deg, float HalfL, float HalfW, float Hgt)
		{
			const FVector2D D = P - C;
			if (FMath::Abs(D.X) > 60.f || FMath::Abs(D.Y) > 60.f) return;
			const FVector2D A = Dir(Deg);
			const float Ca = FMath::Abs(FVector2D::DotProduct(A, W)), Cc = FMath::Abs(FVector2D::DotProduct(A, Wc));
			const float Ea = Ca * HalfL + Cc * HalfW, Ec = Cc * HalfL + Ca * HalfW;
			const float Behind = FVector2D::DotProduct(D, W) - Ea, Side = FMath::Abs(FVector2D::DotProduct(D, Wc));
			const float Reach = Hgt * 6.f;
			if (Behind < -Ea * 2.f || Behind > Reach || Side > Ec + 2.f) return;
			S = FMath::Max(S, (1.f - FMath::Max(Behind, 0.f) / Reach) * FMath::Clamp((Ec + 2.f - Side) * 0.5f, 0.f, 1.f));
		};
		for (const FAlHouse& H : GAlHouses) Lee(FVector2D(H.X, H.Z), H.Deg, H.L * 0.5f, H.W * 0.5f, H.WallH + H.W * 0.25f);
		Lee(FVector2D(GAlChurchX, GAlChurchZ), GAlChurchDeg, 8.6f, 4.6f, 9.f);
		for (const FAlRect& T : GAlTubes) Lee(FVector2D(T.X, T.Z), T.Deg, T.L * 0.5f, T.W * 0.5f, 2.9f);
		return S;
	}
	/** a species' crown radius (m) and how many leaves it has dropped by mid October (0..1) */
	inline float CrownR(int32 Species) { static const float R[] = { 2.8f, 4.3f, 3.6f, 6.f, 2.7f, 1.3f, 2.4f }; return R[FMath::Clamp(Species, 0, 6)]; }
	inline float LeafDrop(int32 Species) { static const float D[] = { 0.8f, 1.f, 0.9f, 0.45f, 0.5f, 0.25f, 0.f }; return D[FMath::Clamp(Species, 0, 6)]; }
}
