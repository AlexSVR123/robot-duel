// Player-facing language. English stays the source of truth in code and in
// Content/Data/RobotDuelData.json. This table only changes text that is about
// to be drawn. Ids, save data, network payloads and anything compared in code
// stay English.
#pragma once

#include "CoreMinimal.h"

/**
 * A string on its way to the screen.
 * bReady means the text is already what the player should read, so drawing it
 * must not translate it again. Format sets this after names and numbers are
 * in place. A plain FString or a TEXT() literal is still English source.
 * There is no invisible marker: a player name may contain any character,
 * including U+2060, and that character is data, not a flag.
 */
struct FRobotDisplay
{
	FString Text;
	bool bReady = false;

	FRobotDisplay() = default;
	FRobotDisplay(const FString& InText, bool bInReady) : Text(InText), bReady(bInReady) {}
	FRobotDisplay(const FString& InText) : Text(InText), bReady(false) {}
	FRobotDisplay(const TCHAR* InText) : Text(InText ? InText : TEXT("")), bReady(false) {}

	static FRobotDisplay Ready(const FString& InText) { return FRobotDisplay(InText, true); }

	void Reset() { Text.Reset(); bReady = false; }
	bool IsEmpty() const { return Text.IsEmpty(); }

	FRobotDisplay& operator+=(const FString& Extra) { Text += Extra; bReady = false; return *this; }
	FRobotDisplay& operator+=(const TCHAR* Extra) { Text += Extra ? Extra : TEXT(""); bReady = false; return *this; }
};

inline FRobotDisplay operator+(const FRobotDisplay& A, const FRobotDisplay& B)
{
	return FRobotDisplay(A.Text + B.Text, A.bReady && B.bReady);
}

/** The right-hand piece is already display text (a translated reward, for example). */
inline FRobotDisplay operator+(const FRobotDisplay& A, const FString& B)
{
	return FRobotDisplay(A.Text + B, A.bReady);
}

inline FRobotDisplay operator+(const FRobotDisplay& A, const TCHAR* B)
{
	return FRobotDisplay(A.Text + (B ? B : TEXT("")), A.bReady);
}

struct ROBOTDUEL_API FRobotLocale
{
	/** "ru" when the system language is Russian, otherwise "en". */
	static FString DefaultLanguage();
	/** Accepts "ru" or "en". Anything else is English. Does not write settings. */
	static void SetLanguage(const FString& Code);
	static const FString& Language();
	static bool IsRussian();

	/** English source to the active language. Unknown text is returned unchanged. */
	static FString Tr(const FString& Source);

	/**
	 * Translate a string literal, then splice the arguments.
	 * The pattern stays an array reference so a runtime const TCHAR* is not
	 * accepted: each alternative has to be its own literal call. UE 5.8 checks
	 * FString::Printf in a consteval constructor, and a pattern that arrives as
	 * a function parameter is not a constant expression, so the English sentence
	 * is built with Snprintf. Each argument is still rendered with a literal
	 * specifier, never by parsing the finished English sentence, so two %s in
	 * a row and a name that contains a separator stay intact.
	 * A translation whose tokens differ falls back to the English sentence.
	 * The result is display text (bReady) and is not passed through Tr again.
	 */
	template<int32 N, typename... Types>
	static FRobotDisplay Format(const TCHAR (&Pattern)[N], Types... Args)
	{
		const FString English = RenderEnglish(Pattern, Args...);
		if (!IsRussian()) return FRobotDisplay::Ready(English);
		TArray<FString> Specs;
		TArray<FString> Pieces;
		if (!ArgSpecs(Pattern, Specs) || !AppendArgs(Specs, 0, Pieces, Args...))
			return FRobotDisplay::Ready(English);
		return Compose(Pattern, English, Pieces);
	}

	/**
	 * The English sentence, for text that is stored, compared or replicated.
	 * Drawing it later goes through Tr, which applies the catalog template.
	 */
	template<int32 N, typename... Types>
	static FString Source(const TCHAR (&Pattern)[N], Types... Args)
	{
		return RenderEnglish(Pattern, Args...);
	}

	/**
	 * A robot's name on its own line or in its own cell.
	 * A name a person typed is shown exactly as typed, even when the word is
	 * also in the catalog ("Major", "Core", "Recruit"). A label the game gave
	 * to one of its robots ("Red 2", "Blue Veteran", "You") is translated.
	 */
	static FRobotDisplay Name(const FString& Label, bool bPerson);

	/**
	 * Tr for a battle-log line. Such a line starts with a robot's name and may
	 * name a second robot after " > " or " vs ".
	 * People: names typed by the people in the match. They are kept as typed.
	 * Labels: names the game gave to its own robots. They are translated on
	 * their own, apart from the rest of the line.
	 * A line that does not start with any of these names goes through Tr.
	 * "%s joined", "%s left: ..." and "%s was removed by the host" are only
	 * ever written about a person: what stands before those words is kept as
	 * typed even when it is not among People and reads like a label.
	 */
	static FString TrLine(const FString& Source, const TArray<FString>& People, const TArray<FString>& Labels);

	/** True when Source begins with one of these names or with a team tag of the game ("Red 2"). */
	static bool LedByName(const FString& Source, const TArray<FString>& People, const TArray<FString>& Labels);

	/** Display text if it is already ready, otherwise Tr. */
	static FString Shown(const FRobotDisplay& Line)
	{
		return Line.bReady ? Line.Text : Tr(Line.Text);
	}

private:
	// FString::Printf cannot take Pattern: UE 5.8 rejects a format forwarded
	// through a function parameter. Snprintf accepts that array reference.
	template<int32 N, typename... Types>
	static FString RenderEnglish(const TCHAR (&Pattern)[N], Types... Args)
	{
		TCHAR Stack[512];
		auto Fits = [](int32 Written, int32 Capacity) { return Written >= 0 && Written < Capacity - 1; };
		const int32 StackCapacity = static_cast<int32>(UE_ARRAY_COUNT(Stack));
		const int32 StackWritten = FCString::Snprintf(Stack, StackCapacity, Pattern, Args...);
		if (Fits(StackWritten, StackCapacity)) return FString(Stack);
		TArray<TCHAR> Heap;
		int32 Capacity = 1024;
		for (int32 Attempt = 0; Attempt < 6; ++Attempt)
		{
			Heap.SetNumUninitialized(Capacity);
			const int32 Written = FCString::Snprintf(Heap.GetData(), Capacity, Pattern, Args...);
			if (Fits(Written, Capacity)) return FString(Heap.GetData());
			Capacity *= 2;
		}
		return FString(Pattern);
	}

	static bool ArgSpecs(const TCHAR* Pattern, TArray<FString>& Specs);
	static FRobotDisplay Compose(const TCHAR* Pattern, const FString& English, const TArray<FString>& Pieces);

	static bool RenderOne(const FString& Spec, const TCHAR* Arg, FString& Out)
	{
		if (!Spec.EndsWith(TEXT("s"))) return false;
		Out = Arg ? FString(Arg) : FString();
		return true;
	}

	static bool RenderOne(const FString& Spec, const FString& Arg, FString& Out)
	{
		if (!Spec.EndsWith(TEXT("s"))) return false;
		Out = Arg;
		return true;
	}

	template<typename T>
	static typename TEnableIf<TIsIntegral<T>::Value, bool>::Type RenderOne(const FString& Spec, T Arg, FString& Out)
	{
		const int32 Value = static_cast<int32>(Arg);
		if (Spec == TEXT("%d") || Spec == TEXT("%i")) { Out = FString::Printf(TEXT("%d"), Value); return true; }
		if (Spec == TEXT("%02d")) { Out = FString::Printf(TEXT("%02d"), Value); return true; }
		if (Spec == TEXT("%u")) { Out = FString::Printf(TEXT("%u"), static_cast<uint32>(Value)); return true; }
		return false;
	}

	template<typename T>
	static typename TEnableIf<TIsFloatingPoint<T>::Value, bool>::Type RenderOne(const FString& Spec, T Arg, FString& Out)
	{
		const double Value = static_cast<double>(Arg);
		if (Spec == TEXT("%.0f")) { Out = FString::Printf(TEXT("%.0f"), Value); return true; }
		if (Spec == TEXT("%.1f")) { Out = FString::Printf(TEXT("%.1f"), Value); return true; }
		if (Spec == TEXT("%.2f")) { Out = FString::Printf(TEXT("%.2f"), Value); return true; }
		if (Spec == TEXT("%.2g")) { Out = FString::Printf(TEXT("%.2g"), Value); return true; }
		if (Spec == TEXT("%g")) { Out = FString::Printf(TEXT("%g"), Value); return true; }
		if (Spec == TEXT("%f")) { Out = FString::Printf(TEXT("%f"), Value); return true; }
		return false;
	}

	static bool AppendArgs(const TArray<FString>& Specs, int32 Index, TArray<FString>& Out)
	{
		return Index == Specs.Num();
	}

	template<typename T, typename... Rest>
	static bool AppendArgs(const TArray<FString>& Specs, int32 Index, TArray<FString>& Out, T&& Arg, Rest&&... More)
	{
		if (!Specs.IsValidIndex(Index)) return false;
		FString Piece;
		if (!RenderOne(Specs[Index], Forward<T>(Arg), Piece)) return false;
		Out.Add(MoveTemp(Piece));
		return AppendArgs(Specs, Index + 1, Out, Forward<Rest>(More)...);
	}
};
