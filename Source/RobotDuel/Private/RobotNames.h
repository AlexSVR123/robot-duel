// How a robot's name reaches the screen. A person's name is shown exactly as
// typed. A label the game gave to one of its own robots is translated.
#pragma once

#include "CoreMinimal.h"

class ARobotPawn;
class UWorld;

namespace RobotNames
{
	/**
	 * True when a person in this match typed Name: the pilot of a robot or, in
	 * an online match, anyone connected, with a seat or watching. A player who
	 * left is still remembered.
	 */
	bool IsPerson(UWorld* World, const FString& Name);

	/** A name read from a robot or from the match, ready to draw. */
	FString Shown(UWorld* World, const FString& Name);

	/** The robot's own name, ready to draw. */
	FString Shown(const ARobotPawn& Robot);

	/** The pilot's name over a robot, ready to draw: the player's name when a person flies it. */
	FString Pilot(const ARobotPawn& Robot);

	/** A battle-log line or a match result, which starts with a robot's name. Ready to draw. */
	FString Line(UWorld* World, const FString& Source);

	/**
	 * A tooltip kept as English source. A robot's name may start it, or start
	 * its second line under the name of a weapon. Ready to draw.
	 */
	FString Tooltip(UWorld* World, const FString& Source);
}
