// Player-facing language. English stays the source of truth in code and in
// Content/Data/RobotDuelData.json. This table only changes text that is about
// to be drawn. Ids, save data and anything compared in code stay English.
#pragma once

#include "CoreMinimal.h"

struct ROBOTDUEL_API FRobotLocale
{
	/** "ru" when the system language is Russian, otherwise "en". */
	static FString DefaultLanguage();
	/** Accepts "ru" or "en". Anything else is English. */
	static void SetLanguage(const FString& Code);
	static const FString& Language();
	static bool IsRussian();
	/** English source to the active language. Unknown text is returned unchanged. */
	static FString Tr(const FString& Source);
};
