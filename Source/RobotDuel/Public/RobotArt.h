// Materials and textures for the arena, effects and UI.
//
// The project ships no .uasset files, so the editor builds them the first time it opens the project
// (see FRobotArt::EnsureGenerated): a few procedural textures and four master materials, saved to
// /Game/RobotDuel/Generated/V<ArtVersion>/. They are normal assets after that: open them, tweak them,
// or swap in hand-made ones with the same parameter names.
//
//   M_RD_Surface  lit opaque. Params: Color, Metallic, Roughness, Emissive, EmissiveStrength,
//                 BaseTex + Tiling, DetailTex + DetailTiling + DetailAmount.
//   M_RD_Decal    lit masked (floor markings). Params: Color, Roughness, BaseTex (alpha = coverage).
//   M_RD_FxAdd    unlit additive glow (tracers, beams, fire, flashes). Colour comes from Custom Primitive
//                 Data 0..3 (rgb = colour x intensity, a = fade) so every particle shares one material.
//                 Params: MaskTex (red channel), SoftEdge (fresnel fade on round shapes).
//   M_RD_FxSmoke  lit translucent (smoke, scorch marks). Same Custom Primitive Data layout, a = opacity.
//
// If the generated assets are missing (for example a packaged build that skipped them) everything falls back
// to the engine's BasicShapeMaterial, so the game still runs, just plainer.
#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;
class UMaterialInstanceDynamic;
class UTexture;
class UStaticMesh;

/** Look of a lit arena surface. */
struct ROBOTDUEL_API FRobotSurface
{
	FLinearColor Color = FLinearColor(0.5f, 0.5f, 0.5f);
	float Metallic = 0.1f;
	float Roughness = 0.75f;
	FLinearColor Emissive = FLinearColor::Black;
	float EmissiveStrength = 0.f;
	/** Generated texture name (see FRobotArt::Tex), stretched Tiling times over the mesh's 0..1 UVs. */
	FName BaseTex;
	float Tiling = 1.f;
	FName DetailTex;
	float DetailTiling = 4.f;
	float DetailAmount = 0.f;

	FRobotSurface() = default;
	FRobotSurface(const FLinearColor& C, float M, float R) : Color(C), Metallic(M), Roughness(R) {}
	FRobotSurface& Base(FName T, float Tile = 1.f) { BaseTex = T; Tiling = Tile; return *this; }
	FRobotSurface& Detail(FName T, float Tile, float Amount) { DetailTex = T; DetailTiling = Tile; DetailAmount = Amount; return *this; }
	FRobotSurface& Glow(const FLinearColor& C, float Strength) { Emissive = C; EmissiveStrength = Strength; return *this; }
};

struct ROBOTDUEL_API FRobotArt
{
	/** Bump to rebuild every generated asset into a fresh folder. */
	static constexpr int32 ArtVersion = 1;
	static FString Folder();

	/** True when the generated materials could be loaded. */
	static bool HasArt();

	static UMaterialInterface* SurfaceMaterial();
	static UMaterialInterface* DecalMaterial();
	static UMaterialInterface* FxAddMaterial();
	static UMaterialInterface* FxSmokeMaterial();
	/** Soft, animated density clouds, separate from the flat scorch-mark material. */
	static UMaterialInterface* SmokeCloudMaterial();
	static void EnsureSmokeGenerated();
	/** Animated, alpha-cut turbulent flames; uses particle age rather than wall-clock time. */
	static UMaterialInterface* FlameMaterial();
	static void EnsureFlameGenerated();
	/** Hot air that only bends the picture behind it (RobotHazeArt.cpp); null until the editor has generated it. */
	static UMaterialInterface* HazeMaterial();
	static void EnsureHazeGenerated();
	/** Glowing hot metal laid over a gun's own model, strongest at the muzzle (RobotHotMetalArt.cpp); null until generated. */
	static UMaterialInterface* HotMetalMaterial();
	static void EnsureHotMetalGenerated();
	/** M_RD_ShieldFieldV2: the energy shield's honeycomb field (RobotShieldField.cpp); null until the editor has generated it. */
	static UMaterialInterface* ShieldFieldMaterial();
	static void EnsureShieldGenerated();
	/** Deferred decal for blast craters, soot and chipped concrete (RobotScarArt.cpp); null until generated. */
	static UMaterialInterface* ScarMaterial();
	/** M_RD_Melt: deferred decal for laser melt scars (bare metal, raised rim, heat tint, emissive Glow). */
	static UMaterialInterface* MeltMaterial();
	static void EnsureScarsGenerated();
	/** Generated texture by short name: Grain, Panels, Markings, Stripe, Ribs, Crate, Ring, Scorch, White. */
	static UTexture* Tex(FName Name);

	/** A lit surface material instance (falls back to a tinted basic-shape material). */
	static UMaterialInstanceDynamic* Surface(UObject* Outer, const FRobotSurface& S);
	/** Floor markings / painted decals (masked by the texture's alpha). */
	static UMaterialInstanceDynamic* Decal(UObject* Outer, FName Texture, const FLinearColor& Tint, float Roughness = 0.8f);
	/** Effect material with a mask texture (null mask = the plain shared material, no instance needed). */
	static UMaterialInterface* FxAdd(UObject* Outer, FName Mask = NAME_None, bool bSoftEdge = true);
	static UMaterialInterface* FxSmoke(UObject* Outer, FName Mask = NAME_None, bool bSoftEdge = true);

	/** Builds and saves the generated assets if they are missing. Editor only; does nothing in a packaged game. */
	static void EnsureGenerated();
};
