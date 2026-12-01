// MARS 2230: an abandoned rare-metal mining station inside a shallow crater. Map metres: x across, z between the
// bases (blue at z = -Spawn, red at +Spawn). Gameplay geometry is mirror symmetric across z = 0, so both teams
// meet the same terrain, cover and travel times; decoration may differ between the halves.
// The play area (radius 310 m) is twice Coral Cove's radius: control points stand 160-170 m apart.
//
// Three lanes with cross links:
//   centre   x ~ 0     base -> container screens -> the loading pad under the mass driver (main point)
//   east     x ~ 140   the industrial yard: containers, driver pylons, the ore terrace, the research module (point)
//   west     x ~ -150  a winding rock pass: canyon walls, rock shelves, the pump station basin (point)
//   cross links at |z| ~ 90 and |z| ~ 190, plus the drill-rig knolls (5v5 points) between centre and west.
#pragma once
#include "CoreMinimal.h"

namespace RobotMars
{
	constexpr float Radius = 310.f, Spawn = 252.f;
	constexpr float PadR = 17.f, PumpX = -162.f, ModuleX = 162.f, DrillX = -78.f, DrillZ = 136.f;
	/** the mass driver: rail axis along +x at z = 0, breech above the pad, climbing over the east crater rim */
	constexpr float RailX0 = -30.f, RailH0 = 11.f, RailDeg = 13.f, RailEnd = 720.f;
	inline float RailH(float X) { return RailH0 + (X - RailX0) * FMath::Tan(FMath::DegreesToRadians(RailDeg)); }

	inline float Smooth(float A, float B, float X) { const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f); return T * T * (3.f - 2.f * T); }
	inline float Bell(float X, float W) { return FMath::Exp(-X * X / (W * W)); }
	inline float SegDist(FVector2D P, FVector2D A, FVector2D B)
	{ const FVector2D D = B - A; return FVector2D::Distance(P, A + D * FMath::Clamp(float(FVector2D::DotProduct(P - A, D) / FMath::Max(0.001, D.SizeSquared())), 0.f, 1.f)); }
	inline float PolyDist(FVector2D P, std::initializer_list<FVector2D> L)
	{ float D = 1.e9f; const FVector2D* A = nullptr; for (const FVector2D& B : L) { if (A) D = FMath::Min(D, SegDist(P, *A, B)); A = &B; } return D; }

	// lane polylines for the z >= 0 half (mirror for the other)
	inline float CentreLane(FVector2D P) { return FMath::Min(PolyDist(P, { {0, 252}, {0, 64} }), FMath::Min(PolyDist(P, { {0, 68}, {-20, 46}, {-15, 16} }), PolyDist(P, { {0, 68}, {20, 46}, {15, 16} }))); }
	inline float EastLane(FVector2D P) { return PolyDist(P, { {23, 235}, {103, 201}, {139, 142}, {126, 80}, {150, 34}, {162, 0} }); }
	inline float WestLane(FVector2D P) { return PolyDist(P, { {-23, 235}, {-108, 206}, {-160, 155}, {-126, 101}, {-178, 52}, {-162, 0} }); }
	inline float CrossLanes(FVector2D P)
	{
		float D = PolyDist(P, { {-134, 98}, {-52, 88}, {0, 90}, {65, 90}, {132, 85} });
		D = FMath::Min(D, PolyDist(P, { {-116, 196}, {0, 183}, {116, 196} }));
		D = FMath::Min(D, PolyDist(P, { {-132, 101}, {DrillX, DrillZ}, {-26, 194} }));
		D = FMath::Min(D, PolyDist(P, { {-18, 23}, {-80, 26}, {-134, 21}, {-162, 0} }));
		D = FMath::Min(D, PolyDist(P, { {18, 1}, {162, 1} }));
		return D;
	}
	/** distance (m) to the nearest travel corridor; corridors are kept 14 m clear of cover */
	inline float LaneDistance(float X, float Z)
	{
		const FVector2D P(X, FMath::Abs(Z));
		return FMath::Min(FMath::Min(CentreLane(P), EastLane(P)), FMath::Min(WestLane(P), CrossLanes(P)));
	}

	inline float Height(float X, float Z)
	{
		const float Az = FMath::Abs(Z), R = FMath::Sqrt(X * X + Z * Z);
		// crater floor: gentle swells, nothing a robot notices as a step
		float H = 0.6f * FMath::Sin(X * 0.034f + 0.7f) * FMath::Cos(Az * 0.029f) + 0.35f * FMath::Sin(X * 0.085f - Az * 0.055f) * FMath::Sin(Az * 0.07f + 1.1f);
		// the west is a raised, broken rock shelf; the canyon floor stays lower than its knolls
		H += 2.4f * Smooth(-75.f, -124.f, X);
		H += 1.1f * Smooth(-90.f, -142.f, X) * FMath::Sin(X * 0.16f + 1.3f) * FMath::Sin(Az * 0.13f);
		// high ground: rock shelves above the pump approach and the overlook behind the pump (several ramps each)
		H += 4.4f * Bell(FVector2D::Distance({ X, Az }, { -119.f, 59.f }), 18.f);
		H += 6.0f * Bell(FVector2D::Distance({ X, Az }, { -217.f, 39.f }), 19.f);
		// the east yard: compacted, almost level; the ore terrace stands 5 m high with broad ramps on every side
		H = FMath::Lerp(H, 0.45f + 0.15f * FMath::Sin(Az * 0.04f), Smooth(85.f, 108.f, X) * (1.f - Smooth(265.f, 290.f, R)));
		H += 5.2f * Smooth(30.f, 15.f, FVector2D::Distance({ X, Az }, { 201.f, 90.f }));
		// spoil heaps from the old open pit: low hills that break the long views across the open floor
		for (const FVector2D& C : { FVector2D(60.f, 40.f), FVector2D(110.f, 112.f), FVector2D(46.f, 138.f), FVector2D(-42.f, 46.f), FVector2D(214.f, 24.f), FVector2D(-20.f, 112.f) })
			H += 4.2f * Bell(FVector2D::Distance({ X, Az }, C), 11.f);
		// level yards with 14-18 m blends (never a hard step)
		for (float S : { -1.f, 1.f }) H = FMath::Lerp(1.5f, H, Smooth(20.f, 38.f, FVector2D::Distance({ X, Z }, { 0.f, S * Spawn })));
		H = FMath::Lerp(-1.1f, H, Smooth(PadR + 5.f, PadR + 26.f, FVector2D::Distance({ X, Z }, { 0.f, 0.f })));
		H = FMath::Lerp(3.0f, H, Smooth(16.f, 34.f, FVector2D::Distance({ X, Z }, { ModuleX, 0.f })));
		H = FMath::Lerp(1.2f, H, Smooth(16.f, 32.f, FVector2D::Distance({ X, Z }, { PumpX, 0.f })));
		H = FMath::Lerp(3.6f, H, Smooth(12.f, 28.f, FVector2D::Distance({ X, Az }, { DrillX, DrillZ })));
		// the crater wall: terraced slopes outside the boundary, then the far rim and the plains beyond
		const float Terr = 4.f * FMath::Floor((R - 306.f) / 10.f + 0.5f * FMath::Sin(X * 0.016f + Az * 0.011f));
		H += Smooth(300.f, 420.f, R) * (40.f + 14.f * FMath::Sin(X * 0.009f + 0.4f) * FMath::Cos(Z * 0.007f)) + Smooth(310.f, 410.f, R) * FMath::Clamp(Terr, 0.f, 36.f) * 0.35f;
		H -= Smooth(460.f, 660.f, R) * 20.f;
		H += Smooth(900.f, 1900.f, R) * (45.f + 25.f * FMath::Sin(X * 0.003f) * FMath::Cos(Az * 0.004f + 1.f));
		return H;
	}
	inline FVector2D Shop(int32 I) { return FVector2D(40.f, I ? 262.f : -262.f); }
	inline FVector At(float X, float Z, float H) { return FVector(Z * 100.f, X * 100.f, H * 100.f); }
}
