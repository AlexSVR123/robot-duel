// The robot picture of the HUD damage panel, painted in code from the robot's own geometry.
//
// The picture is a small render of the frame as it is built in the game: the four sculpted frames come straight from
// RobotCoreShapes.h, the box frames, every leg type and the guns are rebuilt here with the sizes RobotPawn.cpp uses.
// The robot is seen from the front and a little above, mirrored so its left side is on the left of the picture, the
// way the pilot thinks about it.
//
// Every damageable part is painted into its own tile, in greys, so the HUD can tint each part by its health. A second
// tile per part holds the part's inner rim (armour plates, fire) and one last tile holds the ink lines drawn on top.
//
// This file and its .cpp use no engine headers on purpose: Tools/Icons/body_preview.cpp compiles them alone and writes
// a contact sheet, which is how the pictures are reviewed. The game side (textures, drawing) is RobotBodyDoll.cpp.
#pragma once

namespace RobotBodyIcon
{
	enum EPart { Cockpit, Torso, ArmL, ArmR, LegL, LegR, GunArmL, GunArmR, GunShoulderL, GunShoulderR, PartCount };
	enum class EGun : unsigned char { None, Bullet, Rocket, Shell, Rail, Flame, Energy };

	/** What the robot is built from: the chassis numbers of RobotDuelData.json, the leg type and the gun in each slot. */
	struct FSpec
	{
		const char* Chassis = "";
		const char* Legs = "";
		const char* CockpitStyle = "";
		float W = 2.f, H = 2.f, D = 2.f;
		/** Hip height in metres, the leg type's multiplier included. */
		float Hip = 2.5f;
		float ArmScale = 1.f;
		int PlateCols = 2, PlateRows = 2;
		/** armL, armR, shoulderL, shoulderR */
		EGun Guns[4] = { EGun::None, EGun::None, EGun::None, EGun::None };
	};

	/** Where a part ended up, in 0..1 of the tile. Label is the largest clear box inside the part, for a number. */
	struct FPartInfo
	{
		bool bVisible = false;
		float X0 = 0.f, Y0 = 0.f, X1 = 0.f, Y1 = 0.f;
		float LabelX = 0.f, LabelY = 0.f, LabelW = 0.f, LabelH = 0.f;
	};
	struct FIcon { FPartInfo Parts[PartCount]; };

	/** The atlas is Grid x Grid tiles: part p is tile p, its rim is tile PartCount + p, the ink is tile InkTile. */
	constexpr int Grid = 5;
	constexpr int InkTile = PartCount * 2;

	/** Paints the atlas, (Grid * Size) squared pixels of straight-alpha RGBA8; Stride is bytes per row of Dest. */
	FIcon Paint(const FSpec& Spec, int Size, unsigned char* Dest, int Stride);
}
