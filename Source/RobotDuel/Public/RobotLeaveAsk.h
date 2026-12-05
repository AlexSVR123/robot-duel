// Issue #168: a match in progress is never left without a confirmation. Esc opens the settings, whose Leave match
// button asks "Leave the match?"; M asks the same from the fight. The rule, apart from the world, so tests hold it.
#pragma once

#include "CoreMinimal.h"

enum class ERobotMatchState : uint8;

struct ROBOTDUEL_API FRobotLeaveAsk
{
	/** The question is up. */
	bool bOpen = false;
	/** M opened it from the fight, with the settings closed: Stay goes back to the fight, not to the settings. */
	bool bFromFight = false;

	/** The countdown and the fight ask; the menu and a finished match are left at once. */
	static bool Asks(ERobotMatchState State);
	/** What leaving costs, as English source: a campaign run first, then an online client, the online host, offline. */
	static const TCHAR* Cost(bool bCampaign, bool bOnlineClient, bool bOnlineHost);

	/** Puts the question up. True when the settings were closed and must open under it. */
	bool Open(bool bSettingsOpen, bool bFromFightKey);
	/** Stay: takes the question down. True when the settings close as well, back to the fight. */
	bool Stay();
	void Reset() { bOpen = bFromFight = false; }
};
