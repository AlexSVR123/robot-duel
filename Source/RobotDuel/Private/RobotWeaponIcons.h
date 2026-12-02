// Weapon icons in the game: the pictures painted by RobotWeaponIconArt.cpp, kept in atlas textures and drawn on a Canvas.
//
// One call draws any gun anywhere (HUD, shop, codex, results): FRobotWeaponIcons::Draw. Atlases are painted the first
// time a size and style is needed (32, 64 and 128 px cells), and one large picture is kept for the codex detail panel,
// so small tiles are sharp rather than scaled down and nothing is loaded from disk.
#pragma once

#include "CoreMinimal.h"

class UCanvas;

enum class ERobotIconStyle : uint8
{
	/** full colour */
	Color,
	/** white and greys, multiplied by the tint */
	Mono,
	/** outline only: not built yet */
	Line
};

struct FRobotWeaponIcons
{
	static bool Has(const FString& WeaponId);
	/** Draws the gun's icon in a Size x Size square. False when the id has no icon (nothing is drawn). */
	static bool Draw(UCanvas* Canvas, const FString& WeaponId, float X, float Y, float Size, const FLinearColor& Tint = FLinearColor::White, ERobotIconStyle Style = ERobotIconStyle::Color);
	static int32 Count();
	static FString Id(int32 Index);
};
