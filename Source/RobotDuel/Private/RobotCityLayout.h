// Sunshine City: Afterlight - the plan the ground, the buildings, the wind and the later gameplay code share.
//
// Map metres as everywhere in the map data: x along the boulevard (west -, east +), z across it (the blue base is
// at -z, the red base at +z); Unreal X = z, Unreal Y = x. The two halves are point-mirrored through the centre:
// what is listed here is the blue half (z < 0), the red half is the same turned 180 degrees.
// A piece whose own +X should look along the map direction (dx, dz) gets Unreal yaw atan2(dx, dz): +z is yaw 0,
// +x is yaw 90, -z is yaw 180, -x is yaw -90. Its +Y then points 90 degrees clockwise of its +X on a plan drawn
// with +z up and +x to the right (for yaw 0 that is +x). A piece that has to be the mirror image of its mesh (the
// lift shafts) takes a Y scale of -1.
//
// Footprints are the old city park's (the alleys and the courtyards have not moved, but see the Sector Control
// notes below: the west wing is 6 m shorter than it was); what stands on them is new: the storey heights, what
// each building is and how it has fared.
#pragma once
#include "CoreMinimal.h"

namespace RobotCity
{
	constexpr float GroundH = 4.8f, FloorH = 3.6f, Bay = 4.f;
	/** the carriageway's half width (the kerb line), the pavement's outer edge, the paying strip's half length */
	constexpr float RoadHalf = 8.5f, WalkHalf = 14.f, RoadLen = 70.f;
	/** the crown: the carriageway's middle stands this much over its gutters; the kerb's upstand */
	constexpr float Crown = 0.17f, KerbH = 0.15f;
	/** the one raised level: the terraces of the two halls, the bridge between them, the station decks */
	constexpr float TerraceH = GroundH + 2.f * FloorH; // 12 m

	/** Kind: 0 a boulevard block (shops under an atrium front), 1 a residential block, 2 a low wing, 3 the hall
	 *  (its north strip is the terrace, its south strip rises two more floors). Fate: 0 sheltered and whole,
	 *  1 weathered, 2 partly failed, 3 a corner brought down. Tone: which of the three panel tones. */
	struct FBlock { float X, Z, Sx, Sz; int32 Floors, Kind, Fate, Tone; };
	inline const FBlock GBlocks[] = {
		{ -58.f, -20.f, 28.f, 12.f, 3, 0, 1, 0 },
		{ -12.f, -20.f, 28.f, 12.f, 2, 3, 2, 1 },   // the hall: terrace at 12 m
		{  33.f, -20.f, 26.f, 12.f, 3, 0, 2, 2 },
		{ -47.f, -64.f, 34.f, 12.f, 5, 1, 3, 1 },
		{  41.f, -64.f, 30.f, 12.f, 4, 1, 0, 0 },
		{ -81.f, -44.f, 10.f, 16.f, 2, 2, 1, 2 },   // (its north end stood at z = -30 and shut the court off from the road's west end)
		{  69.f, -39.f, 10.f, 18.f, 2, 2, 3, 0 },
	};
	constexpr int32 NumBlocks = UE_ARRAY_COUNT(GBlocks);
	constexpr int32 HallIndex = 1;
	/** the hall's south strip (the part that rises over the terrace) is this deep; it stands from the west end to HallBlockEndX */
	constexpr float HallStrip = 5.4f, HallBlockEndX = -14.f, HallRampTopX = -10.f;
	inline float Height(const FBlock& B) { return GroundH + B.Floors * FloorH + (B.Kind == 3 ? 2.f * FloorH : 0.f); }

	/** alley mouths between the boulevard blocks (crossings), the old advertising columns (now transit pylons) */
	inline const float GCrossings[] = { -35.f, 11.f };
	inline const FVector2D GColumns[] = { { -46.f, -11.f }, { 22.f, -11.2f }, { -38.f, -42.f }, { 12.f, -38.f }, { 24.f, -36.f } };
	/** (the wreck at -44 stood in the lane that now leads round the fall across the street from it) */
	inline const float GParked[] = { -64.f, -58.5f, -24.f, -18.5f, 1.f, 18.f, 28.f, 33.5f, 52.f };

	// ---- Sector Control on this map (three beacons in every team size). The three old beacons stood in a row on the
	// boulevard's centre line, in full view of each other: whoever held the road held all three. Now:
	//   - the crossing under the garden bridge stays a beacon: open, long views both ways along the road;
	//   - the other two stand in the service yards off the road's two ends, behind the corner of a boulevard block:
	//     the east yard in the blue half, the west yard (its mirror) in the red half. Each is nearer one base than
	//     the other, neither can be seen from the crossing or from the other yard;
	//   - two falls of masonry on each side of the crossing reach from a facade to past the middle of the road, one
	//     from each side of the street, staggered: nobody sees or shoots the length of the boulevard any more, and
	//     walking it means going round both;
	//   - the west wing has lost its north end, so the west court opens on the road's west end (and by the mirror
	//     the red half's east court on the east end): a way round to the far yard that does not use the crossing.
	/** the east yard's beacon (blue half; the west yard's is the mirror), its ring; the crossing's ring */
	constexpr float YardX = 56.f, YardZ = -27.f, YardR = 10.f, CrossingR = 12.f;
	/** A fall: the wall's middle line (x), how far it reaches from the facade (z = -14) across the road, which block it came off. */
	struct FFall { float X, Reach; int32 Block; };
	/** blue half as listed (the red half's are the mirror). Half the fall's width. */
	inline const FFall GFalls[] = { { 43.f, 16.f, 2 }, { -62.f, 17.f, 0 } };
	constexpr float FallHalf = 3.4f, FallFacadeZ = -14.f;
	/** inside a fall's footprint (either half), grown by Pad */
	inline bool InFall(const FVector2D& P, float Pad = 0.f)
	{
		for (float Sg : { 1.f, -1.f })
			for (const FFall& F : GFalls)
				if (FMath::Abs(P.X - F.X * Sg) < FallHalf + Pad && (P.Y * Sg - FallFacadeZ) > -Pad && (P.Y * Sg - FallFacadeZ) < F.Reach + Pad) return true;
		return false;
	}

	// ---- the Sun Line. It crosses the boulevard at both ends of the map (x = +-GateX), running along z.
	constexpr float GateX = 99.f, PierZ = 14.6f;

	// ---- the lifts and what they serve (blue half; the red half is the mirror)
	/** the shaft's middle; its ground gate looks to -z (the courtyard side of the alley), its terrace door to +x */
	constexpr float LiftX = -30.7f, LiftZ = -17.6f;
	/** the bridge's ends on the two terraces' road edges */
	constexpr float BridgeX = -2.f, BridgeZ = -14.f;
	/** the escape ramp inside the hall's fallen east end: its top edge, the strip's middle line, where its foot comes to ground */
	constexpr float RampTopX = HallRampTopX, RampZ = -23.3f, RampFootX = RampTopX + 17.14f;

	/** the flooded botanical court (blue half): the bowl's middle and the water's level */
	inline FVector2D FloodC() { return FVector2D(-1.f, -52.f); }
	constexpr float FloodLevel = -0.10f;

	/** beyond the wall the dead city keeps its plan: streets every StreetGrid metres both ways (the ground marks them,
	 *  the skyline's blocks stand in the cells between them) */
	constexpr float StreetGrid = 72.f;
	inline float StreetDist(float X, float Z)
	{
		const float Gx = FMath::Abs(FMath::Fmod(FMath::Abs(X), StreetGrid)), Gz = FMath::Abs(FMath::Fmod(FMath::Abs(Z), StreetGrid));
		return FMath::Min(FMath::Min(Gx, StreetGrid - Gx), FMath::Min(Gz, StreetGrid - Gz));
	}

	inline FVector2D WindDir() { return FVector2D(0.92f, 0.39f); } // down the boulevard from the west, a little toward the red side

	inline bool InRect(const FVector2D& P, float Cx, float Cz, float Hx, float Hz, float Pad = 0.f) { return FMath::Abs(P.X - Cx) < Hx + Pad && FMath::Abs(P.Y - Cz) < Hz + Pad; }
	/** inside a block (either half), grown by Pad */
	inline bool InBuilding(const FVector2D& P, float Pad, float* OutHeight = nullptr)
	{
		for (float Sg : { 1.f, -1.f })
			for (const FBlock& B : GBlocks)
				if (InRect(P, B.X * Sg, B.Z * Sg, B.Sx * 0.5f, B.Sz * 0.5f, Pad)) { if (OutHeight) *OutHeight = Height(B); return true; }
		return false;
	}
	/** 0 in the open wind .. 1 close behind a block: a lee five times the block's height long */
	inline float Shelter(const FVector2D& P)
	{
		const FVector2D W = WindDir(), Wc(-W.Y, W.X);
		float S = 0.f;
		for (float Sg : { 1.f, -1.f })
			for (const FBlock& B : GBlocks)
			{
				const FVector2D D = P - FVector2D(B.X * Sg, B.Z * Sg);
				if (FMath::Abs(D.X) > 90.f || FMath::Abs(D.Y) > 90.f) continue;
				const float Ea = FMath::Abs(W.X) * B.Sx * 0.5f + FMath::Abs(W.Y) * B.Sz * 0.5f, Ec = FMath::Abs(Wc.X) * B.Sx * 0.5f + FMath::Abs(Wc.Y) * B.Sz * 0.5f;
				const float Behind = FVector2D::DotProduct(D, W) - Ea, Side = FMath::Abs(FVector2D::DotProduct(D, Wc)), Reach = Height(B) * 5.f;
				if (Behind < -Ea * 2.f || Behind > Reach || Side > Ec + 2.f) continue;
				S = FMath::Max(S, (1.f - FMath::Max(Behind, 0.f) / Reach) * FMath::Clamp((Ec + 2.f - Side) * 0.5f, 0.f, 1.f));
			}
		return S;
	}
	inline float Hash01(float X, float Z, int32 Seed)
	{
		uint32 H = uint32(int32(X * 37.f)) * 374761393u + uint32(int32(Z * 53.f)) * 668265263u + uint32(Seed) * 1442695041u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return ((H ^ (H >> 16)) & 0xffffff) / float(0xffffff);
	}
	/** the Sun Line's route (map x, z), from the far south-west, through the west gate, round the north of the
	 *  district outside the wall, through the east gate and away south-east to the Helios tower */
	inline TArray<FVector2D> RailRoute()
	{
		TArray<FVector2D> P;
		P.Add(FVector2D(-235.f, -520.f)); P.Add(FVector2D(-150.f, -300.f)); P.Add(FVector2D(-112.f, -170.f)); P.Add(FVector2D(-GateX, -86.f));
		P.Add(FVector2D(-GateX, 86.f));
		// the north arc, 128 m out
		for (int32 k = 1; k < 12; ++k)
		{
			const float A = FMath::DegreesToRadians(180.f - 40.f - k * (100.f / 12.f));
			P.Add(FVector2D(FMath::Cos(A) * 132.f, FMath::Sin(A) * 132.f + 2.f));
		}
		P.Add(FVector2D(GateX, 86.f)); P.Add(FVector2D(GateX, -86.f));
		P.Add(FVector2D(104.f, -128.f)); P.Add(FVector2D(118.f, -160.f));
		return P;
	}
	/** the Helios tower's middle and the yaw that turns its wounded corner to the map */
	inline FVector2D TowerC() { return FVector2D(128.f, -196.f); }
}

/** Named places of the raised level, for the gameplay code that will move the lift cars and send robots up
 *  (ARobotArena::BuildCity adds one scene component per entry, named as listed, and tags it "CityAnchor").
 *  Every name exists twice: with the suffix _Blue (the blue half, as listed) and _Red (mirrored). */
namespace RobotCityAnchors
{
	inline const TCHAR* Names[] = {
		TEXT("Lift_Platform_Bottom"),   // the car's standing surface at the ground landing; its +X looks out of the ground gate
		TEXT("Lift_Platform_Top"),      // the same surface at the terrace landing (12 m)
		TEXT("Lift_Landing_Ground"),    // where a robot waits in front of the ground gate, facing it
		TEXT("Lift_Landing_Terrace"),   // on the terrace in front of the upper door, facing it
		TEXT("Lift_Gate_Ground"),       // the gates' thresholds
		TEXT("Lift_Gate_Terrace"),
		TEXT("Bridge_End"),             // the bridge's end on this half's terrace, +X along the bridge toward the other half
		TEXT("Bridge_Mid"),             // the narrow place at mid span (on the blue anchor only the position differs by half)
		TEXT("Ramp_Top"),               // the escape ramp: top edge (+X = downhill) and foot
		TEXT("Ramp_Foot"),
		TEXT("Terrace_Centre"),         // the middle of the terrace's floor
	};
}
