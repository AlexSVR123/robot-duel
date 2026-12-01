// Coral Cove: map metres (x across, z between the bases; +x is the open sea). Gameplay geometry is mirror
// symmetric across z = 0, so both teams see the sea on the same side of their advance at the same distance.
// Three lanes: the beach (x ~ 70, pier point), the dunes and huts (x ~ 0, village point), the jungle hill (x ~ -72, lookout point).
#pragma once
#include "CoreMinimal.h"

namespace RobotTropical
{
	constexpr float Radius = 155.f, Spawn = 124.f, SeaLevel = 0.f;
	constexpr float PierX = 72.f, HutsX = 0.f, LookoutX = -72.f;
	inline float Smooth(float A, float B, float X) { const float T = FMath::Clamp((X - A) / (B - A), 0.f, 1.f); return T * T * (3.f - 2.f * T); }
	inline float Bell(float X, float W) { return FMath::Exp(-X * X / (W * W)); }
	/** the waterline (x, m) at z: a wide sandy cove bitten into the coast at the middle of the map */
	inline float ShoreX(float Z) { return 96.f - 24.f * Bell(Z, 34.f) + 3.5f * FMath::Cos(Z * 0.052f) - 6.f * Bell(FMath::Abs(Z) - 120.f, 22.f); }
	/** metres inland from the waterline (negative out at sea) */
	inline float Inland(float X, float Z) { return ShoreX(Z) - X; }
	inline float SegmentDistance(FVector2D P,FVector2D A,FVector2D B)
	{ const FVector2D D=B-A;return FVector2D::Distance(P,A+D*FMath::Clamp(float(FVector2D::DotProduct(P-A,D)/FMath::Max(0.001,D.SizeSquared())),0.f,1.f)); }
	/** Clear 10 m corridors: coastal flank, centre road, jungle flank and two cross-connections. */
	inline float LaneDistance(float X,float Z)
	{
		const FVector2D P(X,FMath::Abs(Z));float D=SegmentDistance(P,{0,124},{0,25});
		const FVector2D Routes[][2]={{FVector2D(0,118),FVector2D(56,80)},{FVector2D(56,80),FVector2D(58,0)},{FVector2D(0,118),FVector2D(-66,78)},{FVector2D(-66,78),FVector2D(-72,0)},{FVector2D(-72,50),FVector2D(60,50)}};
		for(const auto& Route:Routes)D=FMath::Min(D,SegmentDistance(P,Route[0],Route[1]));
		return D;
	}
	inline float Height(float X, float Z)
	{
		const float Az = FMath::Abs(Z), D = Inland(X, Z);
		float H;
		if (D < 0.f)
		{
			// the lagoon: shallow wading water over pale sand inside the reef, then the drop-off out to the deep sea
			H = FMath::Max(-1.35f, D * 0.055f) - 0.15f * FMath::Sin(X * 0.21f + Az * 0.13f) * Smooth(0.f, -12.f, D);
			H -= Smooth(-55.f, -120.f, D) * 14.f;
		}
		else
		{
			// the beach climbs gently, then dunes roll inland
			H = FMath::Min(D * 0.075f, 1.6f + D * 0.022f);
			H += 1.1f * Smooth(14.f, 30.f, D) * (0.5f + 0.5f * FMath::Sin(X * 0.11f + 1.3f) * FMath::Cos(Az * 0.083f));
			// the dune ridge between the beach and the huts, broken by three gaps
			H += 2.4f * Bell(X - 40.f, 8.f) * (1.f - 0.85f * Bell(Az - 58.f, 7.f) - 0.85f * Bell(Az, 9.f)) * Smooth(160.f, 120.f, Az);
			// the jungle shelf to the west and the lookout hill on it
			H += 3.6f * Smooth(-34.f, -58.f, X);
			H += 6.8f * Bell(X + 74.f, 20.f) * Bell(Z, 46.f);
			H += 0.9f * FMath::Sin(X * 0.17f) * FMath::Sin(Az * 0.13f + 0.6f) * Smooth(-30.f, -60.f, X);
			// ravines down from the jungle into the middle lane, either side of the hill
			H -= 2.2f * Bell(X + 42.f, 6.f) * Bell(Az - 64.f, 9.f);
			// Two shallow spring basins make the flanking sluices distinct terrain.
			const float Pool=Bell(X+40.f,9.f)*Bell(Az-66.f,10.f);
			H=FMath::Lerp(H,-.38f,FMath::Pow(Pool,.65f));
			// Low coastal berms break spawn-to-spawn shots; keep the seaward flank broad.
			H+=1.45f*Bell(X-75.f,10.f)*Bell(Az-55.f,19.f);
		}
		// level yards: the spawns, the hut square, the pier head and the lookout top (15 m blends, never a step)
		const float Lv = FMath::Max(0.f, H);
		for (float S : { -1.f, 1.f }) H = FMath::Lerp(1.6f, H, Smooth(16.f, 32.f, FVector2D::Distance({ X, Z }, { 0.f, S * Spawn })));
		H = FMath::Lerp(2.2f, H, Smooth(13.f, 26.f, FVector2D::Distance({ X, Z }, { HutsX, 0.f })));
		H = FMath::Lerp(FMath::Max(0.45f, FMath::Min(Lv, 0.8f)), H, Smooth(8.f, 18.f, FVector2D::Distance({ X, Z }, { 58.f, 0.f })));
		H = FMath::Lerp(9.2f, H, Smooth(9.f, 20.f, FVector2D::Distance({ X, Z }, { LookoutX, 0.f })));
		// outside the play area: jungle hills behind the bases and to the west; the sea keeps its depth
		const float R = FMath::Sqrt(X * X + Z * Z);
		const float Land = Smooth(-6.f, 10.f, D);
		H += Land * Smooth(150.f, 230.f, R) * (14.f + 9.f * FMath::Sin(X * 0.013f + 0.4f) * FMath::Cos(Z * 0.011f));
		H += Land * Smooth(260.f, 520.f, R) * (30.f + 20.f * FMath::Cos(X * 0.008f) * FMath::Sin(Z * 0.007f + 1.f)) * Smooth(40.f, -80.f, X);
		return H;
	}
	inline FVector2D Shop(int32 I) { return FVector2D(-26.f, I ? 104.f : -104.f); }
	inline FVector At(float X, float Z, float H) { return FVector(Z * 100.f, X * 100.f, H * 100.f); }
}
