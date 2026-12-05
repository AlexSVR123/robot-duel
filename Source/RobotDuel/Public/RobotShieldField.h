// The energy shield's look (issue #165): a faint blue honeycomb shell that is hard to make out from a distance until it is
// struck, and the hits that light it.
//
// The shell is a Goldberg sphere, the dual of an icosahedron cut Frequency times along each edge and relaxed so the cells
// come out nearly the same size: 12 pentagons, the rest hexagons, no seams and no pinched poles. It is built once per
// process as a runtime static mesh (RobotShieldField.cpp). Each cell is a fan of triangles whose UVs carry what the
// material needs, so the material reads no texture:
//   UV0 = (edge, seed)       edge: 1 at the cell's centre, 0 on its border, so the cell's outline is where edge < width;
//                            seed: a random number per cell.
//   UV1 = (centre.x, centre.y), UV2 = (centre.z, dir.x), UV3 = (dir.y, dir.z)
//                            centre: the cell's centre and dir: this point, both on the unit sphere in the shell's own space.
//
// The generated material M_RD_ShieldFieldV2 (built by the editor like the other generated art) draws it unlit and
// alpha-composite: thin cell edges, a fresnel rim, the middle of the field almost clear. A cell edge thinner than a pixel and
// a half fades out, and the whole field dims past 15 m, so from afar there is barely a rim. Custom Primitive Data:
//   0..3   rgb: the field's colour, a: its strength (cloak, a weak field's flicker, the collapse)
//   4..7   x: charge 0..1 (cells drop out under 30 %), y: a clock (s), z: the boot sweep 0..1, w: a pulse after a hit 0..1
//   8..31  six hits: xyz = direction on the unit sphere times strength (0 = none), w = age (s)
//   32..35 the window for the robot's own rounds: xyz = its direction on the unit sphere (0 = shut), w = age (s)
// A hit lights its cell and the neighbours brighter and bluer, flashes their edges, sends a ring of lit edges out across
// the field and dents the shell a few centimetres (World Position Offset). No refraction: screen-space refraction made
// the whole bubble a glass ball holding a shrunken copy of the scene.
// Where the robot's own round goes out, the cell goes dark for a moment inside a bright frame (a synchroniser opening the
// field for the round); a burst holds it open.
#pragma once

#include "CoreMinimal.h"

class UStaticMesh;

namespace RobotShieldField
{
	/** Cuts along each edge of the icosahedron: 10 gives 1002 cells, about 35 cm across on a medium robot. */
	constexpr int32 Frequency = 10;
	/** Hits the material shows at once. */
	constexpr int32 MaxRipples = 6;
	/** A hit's light, ring and dent are gone after this many seconds. */
	constexpr float RippleLife = 1.1f;
	/** Strongest hit (a cannon shell, a rocket's blast, a burst stacked into one spot). */
	constexpr float MaxStrength = 1.6f;
	/** Radius of the built shell (cm); like the engine sphere (100 cm across), the component scales it to the field. */
	constexpr float MeshRadius = 50.f;
	/** Seconds the shell stays lit after the field collapses. */
	constexpr float CollapseTime = 0.3f;
	/** Seconds the window for the robot's own round stays open after the round (the material shuts it over the last 0.06). */
	constexpr float ExitLife = 0.13f;

	/** The field's colour (light blue, the same for both teams) and the strength the material scales it by. */
	FLinearColor Color();

	struct FCell
	{
		FVector3f Centre = FVector3f::ZeroVector;
		/** In order round the centre; 5 for the twelve pentagons, otherwise 6. */
		TArray<FVector3f, TInlineAllocator<6>> Corners;
		float Seed = 0.f;
	};
	/** The cells of a unit Goldberg sphere cut InFrequency times along each icosahedron edge: 10 n^2 + 2 cells. */
	void BuildCells(int32 InFrequency, TArray<FCell>& Out);

	struct FRipple
	{
		/** On the unit sphere, in the shell's own space. */
		FVector3f Dir = FVector3f::ZeroVector;
		float Strength = 0.f;
		float Age = RippleLife;
		bool IsLive() const { return Strength > 0.f && Age < RippleLife; }
		/** What is left of it, for picking which one a new hit replaces. */
		float Energy() const { return IsLive() ? Strength * FMath::Exp(-Age / 0.3f) : 0.f; }
	};
	/** How strongly a hit the field soaked lights it: a machine-gun round about 0.5, a cannon shell or a blast up to 1.6. */
	float HitStrength(float Soaked);
	/** A new hit. One that lands next to a hit of the last 60 ms adds to it (pellets, a burst); otherwise it takes a free
	 *  slot or the one with the least left. Returns the slot used. */
	int32 AddRipple(TArrayView<FRipple> Ripples, const FVector3f& Dir, float Strength);
	void AgeRipples(TArrayView<FRipple> Ripples, float Dt);
	/** The centre of the cell that Dir (in the shell's own space) falls in: the window for the robot's own round opens
	 *  exactly that one cell. */
	FVector3f CellCentre(const FVector3f& Dir);

	/** The honeycomb shell (null if it could not be built). Built once and kept. */
	UStaticMesh* Mesh();
}
