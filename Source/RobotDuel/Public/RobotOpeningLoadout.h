#pragma once

#include "RobotWar.h"

/** A match's original pilots and later paid recruits have separate funding rules. */
enum class ERobotWarEntry : uint8 { Original, Hired };

struct FRobotOpeningLoadout
{
	static float Credits(const FWarDef& Rules, ERobotWarEntry Entry);
	/** Shared by offline and online War starts; invalid data keeps a normal countdown. */
	static float PreparationSeconds(const FWarDef& Rules);
	/** Fresh match/recruit state only. Never called while refitting or respawning. */
	static FWarSide NewParticipant(const FRobotDuelData& Data, const FRobotLoadout& Frame,
		const FString& Skill, ERobotWarEntry Entry);
};
