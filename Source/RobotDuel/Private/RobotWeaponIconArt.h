// Weapon icons painted in code: one picture for every gun in RobotDuelData.json (16 shop guns, 47 fused guns).
//
// Each icon is a short list of shapes (boxes, capsules, circles, rings, polygons) in a 64 x 64 design grid, drawn
// side-on with the muzzle to the right. The painter evaluates the shapes as distance fields, so the same list gives a
// crisp picture at any pixel size: the HUD asks for 32 px tiles, the codex for 256 px ones. Nothing here is an
// imported asset, so the repository needs no binary art for them.
//
// This file and its .cpp use no engine headers on purpose: Tools/Icons/preview.cpp compiles them alone and writes a
// contact sheet, which is how the pictures are reviewed. The game side (atlas textures, drawing) is RobotWeaponIcons.h.
#pragma once

namespace RobotIconArt
{
	enum class EStyle
	{
		/** full colour: steel body, the gun's own accent colour, glow */
		Color,
		/** white and greys only, for tinting (MK colours, disabled states) */
		Mono,
		/** outline only: a gun the player has not built yet */
		Line
	};

	/** Number of icons, and their weapon ids in atlas order. */
	int Count();
	const char* Id(int Index);
	/** -1 when the id has no icon. */
	int Find(const char* WeaponId);
	/** Paint one icon into Size x Size pixels of straight-alpha sRGB RGBA8; Stride is bytes per row of Dest. */
	void Paint(int Index, EStyle Style, unsigned char* Dest, int Size, int Stride);
}
