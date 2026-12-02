#include "RobotLocale.h"
#include "Dom/JsonObject.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"

namespace
{
	FString GLanguage = TEXT("en");
	bool bLoaded = false;
	bool bWarned = false;
	TMap<FString, FString> GTable;
	TArray<FString> GPhrases;
	TMap<FString, FString> GCache;

	// Whole-string translations still apply to these. They are not substituted
	// inside a longer sentence, where "On" would damage "On the large maps...".
	bool IsBlocked(const FString& Key)
	{
		static const TCHAR* Block[] = {
			TEXT("On"), TEXT("Off"), TEXT("Red"), TEXT("Blue"), TEXT("Free"), TEXT("High"), TEXT("Low"),
			TEXT("All"), TEXT("You"), TEXT("The"), TEXT("And"), TEXT("Map"), TEXT("Gun"), TEXT("Guns"),
			TEXT("Heat"), TEXT("Take"), TEXT("Done"), TEXT("Open"), TEXT("Next"), TEXT("Back"), TEXT("Fire"),
			TEXT("Buy"), TEXT("Fit"), TEXT("Type"), TEXT("None"), TEXT("Ace"), TEXT("Mode"), TEXT("Shop"),
			TEXT("Team"), TEXT("Your"), TEXT("Hand"), TEXT("Side"), TEXT("Left"), TEXT("Menu"), TEXT("Quit"),
			TEXT("Stay"), TEXT("Host"), TEXT("Aim"), TEXT("Move"), TEXT("Zoom"), TEXT("Both"), TEXT("Empty"),
			TEXT("Ready"), TEXT("Close"), TEXT("Watch"), TEXT("Start"), TEXT("Match"), TEXT("Frame"),
			TEXT("Legs"), TEXT("Super"), TEXT("Pilot"), TEXT("Drone"), TEXT("Mouse"), TEXT("Space"),
			TEXT("Shift"), TEXT("Fight"), TEXT("Steam"), TEXT("Join"), TEXT("Leave"), TEXT("Rare"),
			TEXT("alive"), TEXT("kills"), TEXT("wave"), TEXT("damage"), TEXT("none")
		};
		for (const TCHAR* Word : Block) if (Key == Word) return true;
		return false;
	}

	bool CanEmbed(const FString& Key)
	{
		return Key.Len() >= 4 && !IsBlocked(Key);
	}

	bool WordChar(TCHAR C)
	{
		return (C >= '0' && C <= '9') || (C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z');
	}

	bool Boundary(const FString& S, int32 A, int32 B)
	{
		if (A > 0 && WordChar(S[A - 1])) return false;
		if (B < S.Len() && WordChar(S[B])) return false;
		return true;
	}

	bool AllDigits(const FString& S, int32 From)
	{
		if (From >= S.Len()) return false;
		for (int32 i = From; i < S.Len(); ++i)
			if (S[i] < '0' || S[i] > '9') return false;
		return true;
	}

	// "Red 2", "Blue AI 1", "Red M-01" are built in code and never sit in the table whole.
	bool TeamTag(const FString& S, FString& Out)
	{
		const TCHAR* Colors[][2] = {{TEXT("Red"), TEXT("Красный")}, {TEXT("Blue"), TEXT("Синий")}};
		for (const TCHAR* const* Color : Colors)
		{
			const FString Name(Color[0]);
			if (!S.StartsWith(Name)) continue;
			const FString Rest = S.Mid(Name.Len());
			if (Rest.StartsWith(TEXT(" AI ")) && AllDigits(Rest, 4))
			{
				Out = FString(Color[1]) + TEXT(" ИИ ") + Rest.Mid(4);
				return true;
			}
			if (Rest.StartsWith(TEXT(" M-")) && AllDigits(Rest, 3))
			{
				Out = FString(Color[1]) + Rest;
				return true;
			}
			if (Rest.Len() >= 2 && Rest[0] == ' ' && AllDigits(Rest, 1))
			{
				Out = FString(Color[1]) + Rest;
				return true;
			}
		}
		return false;
	}

	struct FSpan
	{
		int32 A = 0;
		int32 B = 0;
		FString Rep;
	};

	bool Overlaps(const TArray<FSpan>& Hits, int32 A, int32 B)
	{
		for (const FSpan& H : Hits)
			if (!(B <= H.A || A >= H.B)) return true;
		return false;
	}

	FString ApplyPhrases(const FString& Source)
	{
		TArray<FSpan> Hits;
		for (const FString& Key : GPhrases)
		{
			int32 From = 0;
			while (From < Source.Len())
			{
				const int32 At = Source.Find(Key, ESearchCase::CaseSensitive, ESearchDir::FromStart, From);
				if (At == INDEX_NONE) break;
				const int32 End = At + Key.Len();
				if (Boundary(Source, At, End) && !Overlaps(Hits, At, End))
				{
					FSpan Span;
					Span.A = At;
					Span.B = End;
					Span.Rep = GTable.FindChecked(Key);
					Hits.Add(Span);
				}
				From = At + 1;
			}
		}
		if (Hits.Num() == 0) return Source;
		Hits.Sort([](const FSpan& A, const FSpan& B) { return A.A < B.A; });
		FString Out;
		int32 Cursor = 0;
		for (const FSpan& H : Hits)
		{
			if (H.A < Cursor) continue;
			Out += Source.Mid(Cursor, H.A - Cursor);
			Out += H.Rep;
			Cursor = H.B;
		}
		Out += Source.Mid(Cursor);
		return Out;
	}

	void Load()
	{
		if (bLoaded) return;
		bLoaded = true;
		const FString Path = FPaths::ProjectContentDir() / TEXT("Data/Localization/ru.json");
		FString Json;
		if (!FFileHelper::LoadFileToString(Json, *Path))
		{
			if (!bWarned)
			{
				bWarned = true;
				UE_LOG(LogTemp, Warning, TEXT("Robot Duel: Russian catalog missing at %s"), *Path);
			}
			return;
		}
		TSharedPtr<FJsonObject> Root;
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid())
		{
			UE_LOG(LogTemp, Warning, TEXT("Robot Duel: Russian catalog is not a JSON object (%s)"), *Path);
			return;
		}
		for (const TPair<FString, TSharedPtr<FJsonValue>>& Pair : Root->Values)
		{
			FString Value;
			if (Pair.Key.IsEmpty() || !Pair.Value.IsValid() || !Pair.Value->TryGetString(Value) || Value.IsEmpty())
				continue;
			if (Value == Pair.Key) continue;
			GTable.Add(Pair.Key, Value);
			if (CanEmbed(Pair.Key)) GPhrases.Add(Pair.Key);
		}
		GPhrases.Sort([](const FString& A, const FString& B)
		{
			return A.Len() > B.Len() || (A.Len() == B.Len() && A < B);
		});
	}

	const TCHAR* Mark() { return TEXT("\u2060"); }

	struct FTok
	{
		bool bSpec = false;
		bool bArg = false;
		FString Text;
	};

	// % tokens, in order. An invalid % makes the whole string unsafe.
	bool Tokenize(const FString& S, TArray<FTok>& Out)
	{
		Out.Reset();
		for (int32 i = 0; i < S.Len();)
		{
			if (S[i] != '%')
			{
				const int32 Start = i;
				while (i < S.Len() && S[i] != '%') ++i;
				FTok Lit; Lit.Text = S.Mid(Start, i - Start); Out.Add(Lit);
				continue;
			}
			if (i + 1 < S.Len() && S[i + 1] == '%')
			{
				FTok Esc; Esc.bSpec = true; Esc.Text = TEXT("%%"); Out.Add(Esc);
				i += 2;
				continue;
			}
			const int32 Start = i++;
			auto Flag = [](TCHAR C) { return C == '-' || C == '+' || C == ' ' || C == '#' || C == '0'; };
			auto Digit = [](TCHAR C) { return C >= '0' && C <= '9'; };
			auto Length = [](TCHAR C) { return C == 'h' || C == 'l' || C == 'j' || C == 'z' || C == 't' || C == 'L'; };
			auto Conv = [](TCHAR C)
			{
				return C == 'a' || C == 'c' || (C >= 'd' && C <= 'g') || C == 'i' || C == 'n' || C == 'o' || C == 'p' || C == 's' || C == 'u' || C == 'x'
					|| C == 'A' || (C >= 'E' && C <= 'G') || C == 'X';
			};
			while (i < S.Len() && Flag(S[i])) ++i;
			if (i < S.Len() && S[i] == '*') ++i;
			else while (i < S.Len() && Digit(S[i])) ++i;
			if (i < S.Len() && S[i] == '.')
			{
				++i;
				if (i < S.Len() && S[i] == '*') ++i;
				else while (i < S.Len() && Digit(S[i])) ++i;
			}
			if (i + 1 < S.Len() && (S[i] == 'h' || S[i] == 'l') && S[i + 1] == S[i]) i += 2;
			else if (i < S.Len() && Length(S[i])) ++i;
			if (i >= S.Len() || !Conv(S[i])) return false;
			FTok Spec; Spec.bSpec = true; Spec.bArg = true; Spec.Text = S.Mid(Start, i - Start + 1); Out.Add(Spec);
			++i;
		}
		return true;
	}

	bool SameTokens(const TArray<FTok>& A, const TArray<FTok>& B)
	{
		TArray<FString> As, Bs;
		for (const FTok& T : A) if (T.bSpec) As.Add(T.Text);
		for (const FTok& T : B) if (T.bSpec) Bs.Add(T.Text);
		return As == Bs;
	}

	bool NumberAt(const FString& Text, int32 At, TCHAR Conv, int32& End)
	{
		End = At;
		if (End < Text.Len() && (Text[End] == '+' || Text[End] == '-')) ++End;
		const bool bFloat = Conv == 'f' || Conv == 'F' || Conv == 'e' || Conv == 'E' || Conv == 'g' || Conv == 'G' || Conv == 'a' || Conv == 'A';
		bool bDigit = false, bDot = false;
		while (End < Text.Len())
		{
			const TCHAR C = Text[End];
			if (C >= '0' && C <= '9') { bDigit = true; ++End; continue; }
			if (bFloat && C == '.' && !bDot) { bDot = true; ++End; continue; }
			break;
		}
		if (bFloat && End < Text.Len() && (Text[End] == 'e' || Text[End] == 'E'))
		{
			int32 E = End + 1;
			if (E < Text.Len() && (Text[E] == '+' || Text[E] == '-')) ++E;
			const int32 Dig = E;
			while (E < Text.Len() && Text[E] >= '0' && Text[E] <= '9') ++E;
			if (E > Dig) End = E;
		}
		return bDigit;
	}

	bool MatchTokens(const TArray<FTok>& Toks, int32 Ti, const FString& Text, int32 Pi, TArray<FString>& Caps)
	{
		if (Ti == Toks.Num()) return Pi == Text.Len();
		const FTok& T = Toks[Ti];
		if (!T.bArg)
		{
			const FString Lit = T.bSpec ? FString(TEXT("%")) : T.Text;
			if (!Text.Mid(Pi).StartsWith(Lit)) return false;
			return MatchTokens(Toks, Ti + 1, Text, Pi + Lit.Len(), Caps);
		}
		if (T.Text.EndsWith(TEXT("s")))
		{
			if (Ti + 1 == Toks.Num()) { Caps.Add(Text.Mid(Pi)); return true; }
			if (!Toks[Ti + 1].bArg)
			{
				const FString Lit = Toks[Ti + 1].bSpec ? FString(TEXT("%")) : Toks[Ti + 1].Text;
				for (int32 From = Pi; ; )
				{
					const int32 At = Text.Find(Lit, ESearchCase::CaseSensitive, ESearchDir::FromStart, From);
					if (At == INDEX_NONE) return false;
					const int32 Saved = Caps.Num();
					Caps.Add(Text.Mid(Pi, At - Pi));
					if (MatchTokens(Toks, Ti + 2, Text, At + Lit.Len(), Caps)) return true;
					Caps.SetNum(Saved);
					From = At + 1;
				}
			}
			for (int32 End = Pi; End <= Text.Len(); ++End)
			{
				const int32 Saved = Caps.Num();
				Caps.Add(Text.Mid(Pi, End - Pi));
				if (MatchTokens(Toks, Ti + 1, Text, End, Caps)) return true;
				Caps.SetNum(Saved);
			}
			return false;
		}
		int32 End = Pi;
		if (!NumberAt(Text, Pi, T.Text[T.Text.Len() - 1], End)) return false;
		Caps.Add(Text.Mid(Pi, End - Pi));
		return MatchTokens(Toks, Ti + 1, Text, End, Caps);
	}

	FString Exact(const FString& Source)
	{
		if (GLanguage != TEXT("ru") || Source.IsEmpty()) return Source;
		Load();
		if (const FString* Hit = GTable.Find(Source)) return *Hit;
		return Source;
	}

	bool Splice(const FString& Pattern, const FString& Rendered, const FString& Translated, FString& Out)
	{
		TArray<FTok> Src, Dst;
		if (!Tokenize(Pattern, Src) || !Tokenize(Translated, Dst) || !SameTokens(Src, Dst)) return false;
		TArray<FString> Caps;
		if (!MatchTokens(Src, 0, Rendered, 0, Caps)) return false;
		Out.Reset();
		int32 Arg = 0;
		for (const FTok& T : Dst)
		{
			if (!T.bArg) Out += T.bSpec ? FString(TEXT("%")) : T.Text;
			else
			{
				if (!Caps.IsValidIndex(Arg)) return false;
				Out += Caps[Arg++];
			}
		}
		return Arg == Caps.Num();
	}

	bool ApplyTemplate(const FString& Source, FString& Out)
	{
		if (Source.Len() > 800) return false;
		Load();
		FString Best;
		for (const TPair<FString, FString>& Pair : GTable)
		{
			if (!Pair.Key.Contains(TEXT("%"))) continue;
			if (!Best.IsEmpty() && (Pair.Key.Len() < Best.Len() || (Pair.Key.Len() == Best.Len() && Pair.Key >= Best))) continue;
			FString Trial;
			if (Splice(Pair.Key, Source, Pair.Value, Trial)) Best = Pair.Key;
		}
		if (Best.IsEmpty()) return false;
		return Splice(Best, Source, GTable.FindChecked(Best), Out);
	}
}

FString FRobotLocale::DefaultLanguage()
{
	if (FInternationalization::Get().GetCurrentCulture().IsValid())
	{
		const FString Iso = FInternationalization::Get().GetCurrentCulture()->GetTwoLetterISOLanguageName();
		if (Iso.Equals(TEXT("ru"), ESearchCase::IgnoreCase)) return TEXT("ru");
	}
	return TEXT("en");
}

void FRobotLocale::SetLanguage(const FString& Code)
{
	const FString Next = Code.Equals(TEXT("ru"), ESearchCase::IgnoreCase) ? TEXT("ru") : TEXT("en");
	if (Next == GLanguage && (Next == TEXT("en") || bLoaded)) return;
	GLanguage = Next;
	GCache.Reset();
	if (Next == TEXT("ru")) Load();
}

const FString& FRobotLocale::Language()
{
	return GLanguage;
}

bool FRobotLocale::IsRussian()
{
	return GLanguage == TEXT("ru");
}

FString FRobotLocale::Tr(const FString& Source)
{
	if (GLanguage != TEXT("ru") || Source.IsEmpty()) return Source;
	if (Source.Contains(Mark())) return Source;
	if (const FString* Hit = GCache.Find(Source)) return *Hit;
	Load();
	FString Out;
	if (const FString* Found = GTable.Find(Source)) Out = *Found;
	else if (!TeamTag(Source, Out) && !ApplyTemplate(Source, Out))
	{
		// "Killer > Victim" is two names. Leave it untouched so a name that is
		// also a catalog key is not replaced.
		FString Same;
		Out = (Splice(TEXT("%s > %s"), Source, TEXT("%s > %s"), Same)) ? Source : ApplyPhrases(Source);
	}
	GCache.Add(Source, Out);
	return Out;
}

FString FRobotLocale::FormatRendered(const TCHAR* Pattern, const FString& Rendered)
{
	if (GLanguage != TEXT("ru") || !Pattern) return Rendered;
	const FString Source(Pattern);
	FString Out;
	// Exact catalog text only. Phrase substitution must not rewrite a template
	// before its numbers and names are put in. A mismatched translation falls
	// back to the English sentence; the translated text is never passed to Printf.
	if (!Splice(Source, Rendered, Exact(Source), Out)) Out = Rendered;
	return FString(Mark()) + Out;
}

bool FRobotLocale::IsLiteral(const FString& Text)
{
	return Text.Contains(Mark());
}

FString FRobotLocale::StripLiteral(const FString& Text)
{
	return Text.Replace(Mark(), TEXT(""));
}

FString FRobotLocale::StampLiteral(const FString& Text)
{
	return IsLiteral(Text) ? Text : FString(Mark()) + Text;
}
