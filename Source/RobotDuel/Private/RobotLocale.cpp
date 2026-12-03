#include "RobotLocale.h"
#include "Internationalization/Culture.h"
#include "Internationalization/Internationalization.h"
#include "Misc/Crc.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"

namespace
{
	FString GLanguage = TEXT("en");
	bool bLoaded = false;
	bool bWarned = false;
	bool bTemplates = false;

	// FString compares and hashes without case, so a plain TMap<FString, ...>
	// holds "Damage" and "damage" as one key and keeps the value read last.
	// The catalog has both: "Damage" is a label, "damage" follows a number.
	// The table and the cache therefore compare their keys exactly.
	struct FExactKeyFuncs : BaseKeyFuncs<TPair<FString, FString>, FString, false>
	{
		static const FString& GetSetKey(const TPair<FString, FString>& Element) { return Element.Key; }
		static bool Matches(const FString& A, const FString& B) { return A.Equals(B, ESearchCase::CaseSensitive); }
		static uint32 GetKeyHash(const FString& Key) { return FCrc::MemCrc32(*Key, static_cast<int32>(Key.Len() * sizeof(TCHAR))); }
	};
	typedef TMap<FString, FString, FDefaultSetAllocator, FExactKeyFuncs> FExactMap;

	FExactMap GTable;
	TArray<FString> GPhrases;
	FExactMap GCache;

	constexpr int32 CacheMax = 256;
	constexpr int32 SearchMax = 800;
	constexpr int32 MatchTries = 64;
	constexpr int32 SplitCap = 32;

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
		// The pairs are read one by one. A JSON object built in memory keys its
		// fields by FString, and two keys that differ only by case could meet there.
		const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Json);
		TArray<TPair<FString, FString>> Pairs;
		EJsonNotation Notation = EJsonNotation::Null;
		int32 Depth = 0;
		bool bObject = false;
		while (Reader->ReadNext(Notation))
		{
			if (Notation == EJsonNotation::ObjectStart)
			{
				if (Depth == 0) bObject = true;
				++Depth;
			}
			else if (Notation == EJsonNotation::ArrayStart) ++Depth;
			else if (Notation == EJsonNotation::ObjectEnd || Notation == EJsonNotation::ArrayEnd) --Depth;
			else if (Notation == EJsonNotation::String && bObject && Depth == 1)
				Pairs.Add(TPair<FString, FString>(Reader->GetIdentifier(), Reader->GetValueAsString()));
		}
		// A file that is cut short or malformed leaves an error message in the reader.
		if (!bObject || !Reader->GetErrorMessage().IsEmpty())
		{
			UE_LOG(LogTemp, Warning, TEXT("Robot Duel: Russian catalog is not a JSON object (%s)"), *Path);
			return;
		}
		for (const TPair<FString, FString>& Pair : Pairs)
		{
			if (Pair.Key.IsEmpty() || Pair.Value.IsEmpty()) continue;
			if (Pair.Value.Equals(Pair.Key, ESearchCase::CaseSensitive)) continue;
			GTable.Add(Pair.Key, Pair.Value);
			if (CanEmbed(Pair.Key)) GPhrases.Add(Pair.Key);
		}
		GPhrases.Sort([](const FString& A, const FString& B)
		{
			return A.Len() > B.Len() || (A.Len() == B.Len() && A < B);
		});
	}

	struct FTok
	{
		bool bSpec = false;
		bool bArg = false;
		FString Text;
	};

	// Space is prose, not a printf flag. "60% faster" keeps a literal percent.
	// %% is an escaped percent. A % that is not a specifier is also literal,
	// so one bad percent does not reject the whole sentence.
	void Tokenize(const FString& S, TArray<FTok>& Out)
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
			const int32 Start = i;
			int32 j = i + 1;
			auto Flag = [](TCHAR C) { return C == '-' || C == '+' || C == '#' || C == '0'; };
			auto Digit = [](TCHAR C) { return C >= '0' && C <= '9'; };
			auto Length = [](TCHAR C) { return C == 'h' || C == 'l' || C == 'j' || C == 'z' || C == 't' || C == 'L'; };
			auto Conv = [](TCHAR C)
			{
				return C == 'a' || C == 'c' || (C >= 'd' && C <= 'g') || C == 'i' || C == 'n' || C == 'o' || C == 'p' || C == 's' || C == 'u' || C == 'x'
					|| C == 'A' || (C >= 'E' && C <= 'G') || C == 'X';
			};
			while (j < S.Len() && Flag(S[j])) ++j;
			// A runtime width is not a specifier we will render. Keep the percent literal.
			if (j < S.Len() && S[j] == '*')
			{
				FTok Lit; Lit.Text = TEXT("%"); Out.Add(Lit);
				i = Start + 1;
				continue;
			}
			while (j < S.Len() && Digit(S[j])) ++j;
			if (j < S.Len() && S[j] == '.')
			{
				const int32 Dot = j++;
				if (j < S.Len() && S[j] == '*')
				{
					FTok Lit; Lit.Text = TEXT("%"); Out.Add(Lit);
					i = Start + 1;
					continue;
				}
				while (j < S.Len() && Digit(S[j])) ++j;
				if (j == Dot + 1)
				{
					FTok Lit; Lit.Text = TEXT("%"); Out.Add(Lit);
					i = Start + 1;
					continue;
				}
			}
			if (j + 1 < S.Len() && (S[j] == 'h' || S[j] == 'l') && S[j + 1] == S[j]) j += 2;
			else if (j < S.Len() && Length(S[j])) ++j;
			if (j >= S.Len() || !Conv(S[j]))
			{
				FTok Lit; Lit.Text = TEXT("%"); Out.Add(Lit);
				i = Start + 1;
				continue;
			}
			FTok Spec; Spec.bSpec = true; Spec.bArg = true; Spec.Text = S.Mid(Start, j - Start + 1); Out.Add(Spec);
			i = j + 1;
		}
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

	// %s copies its capture and does not translate it. Two %s with nothing
	// between them are ambiguous, so the search fails instead of trying every
	// split. A %s before a literal tries the rightmost separator first, so a
	// leading name that itself contains the separator is kept whole.
	bool MatchTokens(const TArray<FTok>& Toks, int32 Ti, const FString& Text, int32 Pi, TArray<FString>& Caps, int32& Tries)
	{
		if (++Tries > MatchTries) return false;
		if (Ti == Toks.Num()) return Pi == Text.Len();
		const FTok& T = Toks[Ti];
		if (!T.bArg)
		{
			const FString Lit = T.bSpec ? FString(TEXT("%")) : T.Text;
			if (!Text.Mid(Pi).StartsWith(Lit)) return false;
			return MatchTokens(Toks, Ti + 1, Text, Pi + Lit.Len(), Caps, Tries);
		}
		if (T.Text.EndsWith(TEXT("s")))
		{
			if (Ti + 1 == Toks.Num()) { Caps.Add(Text.Mid(Pi)); return true; }
			if (Toks[Ti + 1].bArg) return false;
			const FString Lit = Toks[Ti + 1].bSpec ? FString(TEXT("%")) : Toks[Ti + 1].Text;
			TArray<int32> Ats;
			for (int32 From = Pi; Ats.Num() < 256; )
			{
				const int32 At = Text.Find(Lit, ESearchCase::CaseSensitive, ESearchDir::FromStart, From);
				if (At == INDEX_NONE) break;
				Ats.Add(At);
				if (Ats.Num() > SplitCap) Ats.RemoveAt(0);
				From = At + 1;
			}
			for (int32 i = Ats.Num() - 1; i >= 0; --i)
			{
				const int32 Saved = Caps.Num();
				Caps.Add(Text.Mid(Pi, Ats[i] - Pi));
				if (MatchTokens(Toks, Ti + 2, Text, Ats[i] + Lit.Len(), Caps, Tries)) return true;
				Caps.SetNum(Saved);
			}
			return false;
		}
		int32 End = Pi;
		if (!NumberAt(Text, Pi, T.Text[T.Text.Len() - 1], End)) return false;
		Caps.Add(Text.Mid(Pi, End - Pi));
		return MatchTokens(Toks, Ti + 1, Text, End, Caps, Tries);
	}

	bool Fill(const TArray<FTok>& Dst, const TArray<FString>& Caps, FString& Out)
	{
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

	struct FPrepared
	{
		FString Key;
		FString Value;
		TArray<FTok> Src;
		TArray<FTok> Dst;
		int32 LiteralChars = 0;
		FString Anchor;
	};

	TArray<FPrepared> GTemplates;

	void PrepareTemplates()
	{
		GTemplates.Reset();
		for (const TPair<FString, FString>& Pair : GTable)
		{
			if (!Pair.Key.Contains(TEXT("%"))) continue;
			FPrepared Item;
			Tokenize(Pair.Key, Item.Src);
			Tokenize(Pair.Value, Item.Dst);
			if (!SameTokens(Item.Src, Item.Dst)) continue;
			bool bArg = false;
			for (const FTok& T : Item.Src)
			{
				if (T.bArg) { bArg = true; continue; }
				const FString Lit = T.bSpec ? FString(TEXT("%")) : T.Text;
				Item.LiteralChars += Lit.Len();
				if (Item.Anchor.IsEmpty() && !T.bSpec && Lit.Len() >= 4) Item.Anchor = Lit;
			}
			if (!bArg) continue;
			Item.Key = Pair.Key;
			Item.Value = Pair.Value;
			GTemplates.Add(MoveTemp(Item));
		}
		GTemplates.Sort([](const FPrepared& A, const FPrepared& B)
		{
			if (A.Key.Len() != B.Key.Len()) return A.Key.Len() > B.Key.Len();
			return A.Key < B.Key;
		});
	}

	void EnsureTemplates()
	{
		Load();
		if (bTemplates) return;
		bTemplates = true;
		PrepareTemplates();
	}

	bool ApplyTemplate(const FString& Source, FString& Out)
	{
		if (Source.Len() > SearchMax) return false;
		EnsureTemplates();
		for (const FPrepared& Item : GTemplates)
		{
			if (Item.LiteralChars > Source.Len()) continue;
			if (!Item.Anchor.IsEmpty() && !Source.Contains(Item.Anchor)) continue;
			TArray<FString> Caps;
			int32 Tries = 0;
			if (!MatchTokens(Item.Src, 0, Source, 0, Caps, Tries)) continue;
			if (Fill(Item.Dst, Caps, Out)) return true;
		}
		return false;
	}

	void Remember(const FString& Key, const FString& Value)
	{
		if (!GCache.Contains(Key) && GCache.Num() >= CacheMax) GCache.Reset();
		GCache.Add(Key, Value);
	}
}

FString FRobotLocale::DefaultLanguage()
{
	const FString Iso = FInternationalization::Get().GetCurrentCulture()->GetTwoLetterISOLanguageName();
	if (Iso.Equals(TEXT("ru"), ESearchCase::IgnoreCase)) return TEXT("ru");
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
	if (const FString* Hit = GCache.Find(Source)) return *Hit;
	Load();
	FString Out;
	if (const FString* Found = GTable.Find(Source)) Out = *Found;
	else if (!TeamTag(Source, Out) && !ApplyTemplate(Source, Out))
	{
		// "Killer > Victim" is two names. Leave it untouched so a name that is
		// also a catalog key is not replaced.
		TArray<FTok> Kill;
		Tokenize(TEXT("%s > %s"), Kill);
		TArray<FString> Caps;
		int32 Tries = 0;
		Out = MatchTokens(Kill, 0, Source, 0, Caps, Tries) ? Source : ApplyPhrases(Source);
	}
	Remember(Source, Out);
	return Out;
}

bool FRobotLocale::ArgSpecs(const TCHAR* Pattern, TArray<FString>& Specs)
{
	Specs.Reset();
	if (!Pattern) return false;
	TArray<FTok> Toks;
	Tokenize(Pattern, Toks);
	for (const FTok& T : Toks) if (T.bArg) Specs.Add(T.Text);
	return true;
}

FRobotDisplay FRobotLocale::Compose(const TCHAR* Pattern, const FString& English, const TArray<FString>& Pieces)
{
	EnsureTemplates();
	const FString Key = Pattern ? FString(Pattern) : FString();
	const FString* Hit = GTable.Find(Key);
	const FString& Translated = Hit ? *Hit : Key;
	TArray<FTok> Src, Dst;
	Tokenize(Key, Src);
	Tokenize(Translated, Dst);
	FString Out;
	// The translated sentence is never passed to Printf. Pieces were rendered
	// from the literal specifiers, so names are copied and not parsed again.
	if (!SameTokens(Src, Dst) || !Fill(Dst, Pieces, Out)) return FRobotDisplay::Ready(English);
	return FRobotDisplay::Ready(Out);
}
