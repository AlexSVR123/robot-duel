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
	 * The pattern is a real array so FString::Printf keeps Unreal's compile-time
	 * format check. A runtime const TCHAR* is not accepted: each alternative
	 * has to be its own literal call. Arguments are rendered with literal
	 * specifiers, never by parsing the finished English sentence, so two %s
	 * in a row and a name that contains a separator stay intact.
	 * A translation whose tokens differ falls back to the English sentence.
	 * The result is display text (bReady) and is not passed through Tr again.
	 */
	template<int32 N, typename... Types>
	static FRobotDisplay Format(const TCHAR (&Pattern)[N], Types... Args)
	{
		const FString English = FString::Printf(Pattern, Args...);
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
	 * The pattern is a string literal so Printf's compile-time check stays on.
	 */
	template<int32 N, typename... Types>
	static FString Source(const TCHAR (&Pattern)[N], Types... Args)
	{
		return FString::Printf(Pattern, Args...);
	}

	/** Display text if it is already ready, otherwise Tr. */
	static FString Shown(const FRobotDisplay& Line)
	{
		return Line.bReady ? Line.Text : Tr(Line.Text);
	}

private:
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
