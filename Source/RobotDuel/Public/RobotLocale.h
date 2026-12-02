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

	/**
	 * Translate Pattern, then splice in the arguments already rendered by the
	 * English pattern. A translation whose format tokens differ is ignored and
	 * the English sentence is kept. The result is marked so a later Tr does not
	 * rewrite names that were substituted into it.
	 */
	template<typename... Types>
	static FString Format(const TCHAR* Pattern, Types... Args)
	{
		return FormatRendered(Pattern, FString::Printf(Pattern, Args...));
	}

	/**
	 * The English sentence, for text that is stored, compared or replicated.
	 * Tr applies the same catalog template when the line is drawn.
	 */
	template<typename... Types>
	static FString Source(const TCHAR* Pattern, Types... Args)
	{
		return FString::Printf(Pattern, Args...);
	}

	static FString FormatRendered(const TCHAR* Pattern, const FString& Rendered);
	static bool IsLiteral(const FString& Text);
	static FString StripLiteral(const FString& Text);
	static FString StampLiteral(const FString& Text);
};
