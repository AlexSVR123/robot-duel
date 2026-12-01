// Generated art for the village and winter maps (RobotVillageArt.cpp), built in the editor on first run next to the other
// generated art (FRobotArt::Folder()):
//
//   M_RD_VTerrain  lit opaque ground. Vertex colour picks the layer: R = dry grass, G = bare earth, B = cavity
//                  shade (1 = open, lower = hollows), A = ploughed field. Params: GrassColor, DryColor, DirtColor,
//                  FieldColor, GrassTex, DirtTex, FieldTex, NormalTex, tilings. UV0 is in metres.
//   M_RD_VFoliage  two-sided foliage, masked (leaf clusters and grass cards). Params: LeafTex (alpha = coverage),
//                  Color / Color2 (mixed per instance), Translucency, Sway (cm), SwaySpeed. The wind sway is
//                  a world position offset; the physical push from shells and blasts is done on the CPU
//                  (ARobotVillageScenery) by moving the instances.
//   T_VLeaves, T_VBlades, T_VGround, T_VDirt, T_VRows, T_VGroundN, T_VBark, T_VBirch, T_VLogs, T_VBrick, T_VSiding,
//   T_VSlate, T_VPlaster, T_VAsphalt, T_VBoards, T_VNeedles  textures (the house and road ones are used through the ordinary
//                  surface material: FRobotSurface().Base(TEXT("VLogs")) and so on).
#pragma once

#include "CoreMinimal.h"

class UMaterialInterface;

struct FRobotVillageArt
{
	/** null until generated (then the village falls back to the plain surface material and leaf balls) */
	static UMaterialInterface* TerrainMaterial();
	static UMaterialInterface* FoliageMaterial();
	/** Editor only: builds the textures and materials if missing (does nothing in a packaged game). */
	static void EnsureGenerated();

	/** M_RD_WTerrain: the winter ground and rocks. Vertex colour: R = wind-packed (blue) snow, G = bare rock, B = cavity
	 *  shade, A = trodden track. Params: SnowColor, ShadeColor, RockColor, TrackColor, SnowCover (0..1: fresh snow
	 *  covers rock and tracks), SnowTex, RockTex, TrackTex, SnowNormal, RockNormal, tilings. Null until generated. */
	static UMaterialInterface* WinterTerrainMaterial();
	/** Editor only: builds T_WSnow, T_WSnowN, T_WRock, T_WRockN and M_RD_WTerrain if missing. */
	static void EnsureWinterGenerated();
};
