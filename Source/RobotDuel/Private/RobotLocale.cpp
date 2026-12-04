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
	// "Blue AI 99" is ten characters; longer text is never a team tag.
	constexpr int32 TagMax = 12;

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
			TEXT("alive"), TEXT("kills"), TEXT("wave"), TEXT("damage"), TEXT("none"),
			// weather words: whole on the weather line, never inside a sentence
			TEXT("Clear"), TEXT("Night"), TEXT("Morning"), TEXT("Dusk"), TEXT("Sunset"), TEXT("Daylight")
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
			if (!Text.Mid(Pi).StartsWith(Lit, ESearchCase::CaseSensitive)) return false;
			return MatchTokens(Toks, Ti + 1, Text, Pi + Lit.Len(), Caps, Tries);
		}
		if (T.Text.EndsWith(TEXT("s")))
		{
			if (Ti + 1 == Toks.Num()) { Caps.Add(Text.Mid(Pi)); return true; }
			if (Toks[Ti + 1].bArg) return false;
			const FString Lit = Toks[Ti + 1].bSpec ? FString(TEXT("%")) : Toks[Ti + 1].Text;
			TArray<int32> Ats;
			// FString::Find clamps a start past the end back to the last
			// character, so a one-character separator that ends the text
			// would be found there again and again. Stop where the separator
			// can no longer fit.
			for (int32 From = Pi; From <= Text.Len() - Lit.Len(); )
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

	// Catalog entries without a format token, keyed without case. A plain
	// TMap<FString, ...> compares and hashes FString without case, which is
	// what this lookup wants. A key that meets another one here ("Damage",
	// "damage") is left out: the folded name would not say which one it is.
	TMap<FString, FString> GFolded;

	void PrepareFolded()
	{
		GFolded.Reset();
		TSet<FString> Twice;
		for (const TPair<FString, FString>& Pair : GTable)
		{
			if (Pair.Key.Contains(TEXT("%"))) continue;
			if (GFolded.Contains(Pair.Key)) Twice.Add(Pair.Key);
			else GFolded.Add(Pair.Key, Pair.Value);
		}
		for (const FString& Key : Twice) GFolded.Remove(Key);
	}

	void EnsureTemplates()
	{
		Load();
		if (bTemplates) return;
		bTemplates = true;
		PrepareTemplates();
		PrepareFolded();
	}

	// bNotNameLed leaves out the templates that begin with %s, which is where
	// a battle-log line carries its robot's name.
	// A %s in one of these sentences is a name of the game: a gun, a mount, a
	// reward, a reason. It is never a name a person typed. An exact catalog
	// entry is shown in Russian. Anything else, including a tier ("II") and a
	// reason the catalog does not hold whole, is copied.
	bool GearCapture(const FString& Key)
	{
		static const TCHAR* GearTemplates[] = {
			TEXT("%s + %s = %s (tier%s), %d dps in the right hand, one MK lower"),
			TEXT("%s   |   %.0f dps   |   %.0f m"),
			TEXT("Other hand kept: %s"),
			TEXT("Tier %s: %s"),
			TEXT("Fit in empty %s"),
			TEXT("Fits EMPTY %s"),
			TEXT("REPLACES %s"),
			TEXT("Assemble: %s (LMB)"),
			TEXT("Assemble: %s (RMB)"),
			TEXT("Replace %s: %s"),
			TEXT("New in the codex: %s (tier%s)"),
			TEXT("Reward: %s"),
			TEXT("Reward earned: %s"),
			TEXT("Trade-in: %s / -%d cr"),
			TEXT("Reuses: %s"),
			TEXT("Not yours yet: %s"),
			// contracts and mastery after a match (RobotContracts.cpp, RobotMastery.cpp): a contract, a weekly
			// contract, a gun, a frame, a mastery level or a cosmetic; the rung line names a map, a rule, a bot
			// skill and a gear grade
			TEXT("Contract %d cleared: %s"),
			TEXT("Contract %d not cleared: %s. It stays open."),
			TEXT("Contract %d: %s. Your robot is on basic gear."),
			TEXT("Next contract: %s"),
			TEXT("Weekly: %s   %s / %s"),
			TEXT("Weekly contract done: %s"),
			TEXT("Unlocked for %d weekly contracts: %s"),
			TEXT("Unlocked: %s"),
			TEXT("%s   |   %d vs %d %s   |   %s bots"),
			TEXT("%s   |   %d vs %d %s   |   %s bots   |   enemy gear %s"),
			TEXT("%s mastery %d: %s"),
			TEXT("%s mastery +%s   (level %d, %s / %s)"),
			TEXT("%s mastery +%s   (level %d, top)"),
			TEXT("Unlocked for %s: %s"),
			// weather on the winter and tropical maps (RobotWeather.cpp, RobotTropicalWeather.cpp)
			TEXT("%s  %.0f C  calm"),
			TEXT("%s  %.0f C  breeze"),
			TEXT("%s  %.0f C  gale"),
			TEXT("%s  %.0f C  calm  |  whiteout %d:%02d"),
			TEXT("%s  %.0f C  breeze  |  whiteout %d:%02d"),
			TEXT("%s  %.0f C  gale  |  whiteout %d:%02d"),
			TEXT("%s %02d:%02d / sea breeze"),
			TEXT("%s %02d:%02d / sea gusts"),
			TEXT("%s %02d:%02d / squall"),
			// a fusion picked for a side, an online match, a codex tier with its branch
			TEXT("Auto: %s"),
			TEXT("Online %s / %s: %d humans, %d AI"),
			TEXT("TIER%s   |   %s"),
			// enemy gear of a contract rung (RobotContractsHUD.cpp): a gear grade
			TEXT("%s (bots only)"),
			// bot campaign lines: the name of a fight or of a campaign (RobotCampaign.cpp)
			TEXT("Campaign fight %d of %d won: %s"),
			TEXT("Campaign fight %d of %d: %s"),
			TEXT("Campaign won: %s"),
			TEXT("Next fight: %s"),
			// battle log: a capture point (RobotWar.cpp) and a hired robot's call sign
			TEXT("Red captured %s"),
			TEXT("Blue captured %s"),
			TEXT("Red team lost %s"),
			TEXT("Blue team lost %s"),
			TEXT("You hired %s (%d credits)"),
			TEXT("Red side hired %s (%d credits)"),
			TEXT("Blue side hired %s (%d credits)"),
			// one item of a salvage line: "Machine gun salvage 2/3", "Machine gun (already MK6)"
			TEXT("%s salvage %d/%d"),
			TEXT("%s (already MK%d)"),
		};
		for (const TCHAR* Item : GearTemplates) if (Key.Equals(Item, ESearchCase::CaseSensitive)) return true;
		return false;
	}

	bool GearLower(const FString& Key)
	{
		// These sentences put a catalog name after a colon, so the name is not
		// declined. The dictionary form starts with a capital; after a colon it
		// is written lower-case. Numbers, tiers and typed names never reach here.
		static const TCHAR* Keys[] = {
			TEXT("Other hand kept: %s"),
			TEXT("Fit in empty %s"),
			TEXT("Fits EMPTY %s"),
			TEXT("REPLACES %s"),
			TEXT("Reward: %s"),
			TEXT("Reward earned: %s"),
			TEXT("Not yours yet: %s"),
		};
		for (const TCHAR* Item : Keys) if (Key.Equals(Item, ESearchCase::CaseSensitive)) return true;
		return false;
	}

	// Battle-log sentences that begin with a robot's name (RobotCombat.cpp,
	// RobotPerks.cpp, RobotPawn.cpp, RobotWar.cpp, RobotDuelGameMode.cpp).
	// Robots: bit i set means the i-th argument is a robot's name. TrLine has
	// already put a translated label or a typed name there, and Tr without the
	// names of the match must not look a typed name up, so it is copied.
	// Every other %s is a name of the game:
	//   Exact  - an exact catalog entry is shown in Russian;
	//   Folded - the code wrote the name in lower case ("machine gun"), so it is
	//            looked up without case, among entries that differ only by case
	//            from no other entry;
	//   List   - names joined with ", " ("Machine gun, Coolant pump MK2"); each
	//            one is translated on its own.
	enum class EGameArg : uint8 { Exact, Folded, List };

	struct FLogArgs
	{
		const TCHAR* Key;
		uint32 Robots;
		EGameArg Kind;
	};

	const FLogArgs LogTemplates[] = {
		{TEXT("%s took the perk: %s"), 0x1, EGameArg::Exact},
		{TEXT("%s took the perk: %s MK%d"), 0x1, EGameArg::Exact},
		{TEXT("%s: %s overheated, emitter shut down to cool"), 0x1, EGameArg::Exact},
		{TEXT("%s (%s) vs %s (%s)"), 0x5, EGameArg::Exact},
		{TEXT("%s: %s destroyed"), 0x1, EGameArg::Folded},
		{TEXT("%s: left arm destroyed, %s lost"), 0x1, EGameArg::Folded},
		{TEXT("%s: right arm destroyed, %s lost"), 0x1, EGameArg::Folded},
		{TEXT("%s bought %s"), 0x1, EGameArg::List},
	};

	const FLogArgs* LogArgsOf(const FString& Key)
	{
		for (const FLogArgs& Entry : LogTemplates)
			if (Key.Equals(Entry.Key, ESearchCase::CaseSensitive)) return &Entry;
		return nullptr;
	}

	FString LowerStart(const FString& Text)
	{
		if (Text.IsEmpty()) return Text;
		TCHAR C = Text[0];
		if (C >= TEXT('A') && C <= TEXT('Z')) C = static_cast<TCHAR>(C - TEXT('A') + TEXT('a'));
		else if (C >= 0x410 && C <= 0x42F) C = static_cast<TCHAR>(C + 0x20);
		else if (C == 0x401) C = 0x451;
		else return Text;
		FString Out;
		Out.AppendChar(C);
		Out += Text.Mid(1);
		return Out;
	}

	// Only a %s that is an exact catalog entry is a system name. A number, a
	// tier ("II"), a composed reason and a name a person typed are copied.
	// A list item is a name of the game too, so it goes through Tr.
	void LocalizeGear(const FString& Key, const TArray<FTok>& Src, TArray<FString>& Caps)
	{
		const FLogArgs* Entry = LogArgsOf(Key);
		if (!Entry && !GearCapture(Key)) return;
		const bool bLower = GearLower(Key);
		int32 i = 0;
		for (const FTok& T : Src)
		{
			if (!T.bArg) continue;
			const bool bRobot = Entry && i < 32 && (Entry->Robots & (1u << i)) != 0;
			if (Caps.IsValidIndex(i) && T.Text.EndsWith(TEXT("s")) && !bRobot)
			{
				if (Entry && Entry->Kind == EGameArg::List)
				{
					TArray<FString> Items;
					Caps[i].ParseIntoArray(Items, TEXT(", "), false);
					if (Items.Num() <= SplitCap)
					{
						FString Joined;
						for (int32 Item = 0; Item < Items.Num(); ++Item)
						{
							if (Item > 0) Joined += TEXT(", ");
							Joined += FRobotLocale::Tr(Items[Item]);
						}
						Caps[i] = Joined;
					}
				}
				else
				{
					const FString* Hit = GTable.Find(Caps[i]);
					if (!Hit && Entry && Entry->Kind == EGameArg::Folded) Hit = GFolded.Find(Caps[i]);
					if (Hit) Caps[i] = bLower ? LowerStart(*Hit) : *Hit;
				}
			}
			++i;
		}
	}

	// LeadMark: the line begins with a robot's name that TrLine replaced by
	// this one character. A template that begins with %s then has to capture
	// that character alone: "%s salvage %d/%d" is one item of a list and must
	// not take "<name>: Machine gun" as its first argument.
	bool ApplyTemplate(const FString& Source, FString& Out, bool bNotNameLed = false, TCHAR LeadMark = 0)
	{
		if (Source.Len() > SearchMax) return false;
		EnsureTemplates();
		for (const FPrepared& Item : GTemplates)
		{
			const bool bNameLed = Item.Src.Num() > 0 && Item.Src[0].bArg && Item.Src[0].Text.EndsWith(TEXT("s"));
			if (bNotNameLed && bNameLed) continue;
			if (Item.LiteralChars > Source.Len()) continue;
			if (!Item.Anchor.IsEmpty() && !Source.Contains(Item.Anchor, ESearchCase::CaseSensitive)) continue;
			TArray<FString> Caps;
			int32 Tries = 0;
			if (!MatchTokens(Item.Src, 0, Source, 0, Caps, Tries)) continue;
			if (LeadMark != 0 && bNameLed && !(Caps.Num() > 0 && Caps[0].Len() == 1 && Caps[0][0] == LeadMark)) continue;
			LocalizeGear(Item.Key, Item.Src, Caps);
			if (Fill(Item.Dst, Caps, Out)) return true;
		}
		return false;
	}

	void Remember(const FString& Key, const FString& Value)
	{
		if (!GCache.Contains(Key) && GCache.Num() >= CacheMax) GCache.Reset();
		GCache.Add(Key, Value);
	}

	// A name ends where no letter or digit follows. Every character above
	// ASCII counts as a letter, so "Иван" is not found inside "Иванов".
	bool NameChar(TCHAR C)
	{
		return WordChar(C) || C > 127;
	}

	struct FNameSpot
	{
		int32 At = 0;
		int32 Len = 0;
		FString Shown;
		// The name is one a person typed, not a label or a team tag of the game.
		bool bPerson = false;
	};

	// Sentences the game writes only about a person: no robot of the game
	// joins, leaves or is removed by the host. What stands before these words
	// is that person's name, even when it reads like one of the game's own
	// labels ("Red 2", "Blue AI 1", "You") or begins with one.
	const TCHAR* const PersonTails[] = {
		TEXT(" joined"),
		TEXT(" left: the AI takes their robot"),
		TEXT(" was removed by the host"),
	};

	bool EndsLikePersonSentence(const FString& S)
	{
		for (const TCHAR* Tail : PersonTails)
		{
			const int32 Len = FCString::Strlen(Tail);
			if (S.Len() > Len && FCString::Strcmp(*S + (S.Len() - Len), Tail) == 0) return true;
		}
		return false;
	}

	// The longest name that begins at From. A name a person typed wins over a
	// label of the same length and is shown as typed; a label is translated.
	bool NameAt(const FString& S, int32 From, const TArray<FString>& People, const TArray<FString>& Labels, FNameSpot& Spot)
	{
		Spot = FNameSpot();
		Spot.At = From;
		auto Fits = [&S, From](const FString& N)
		{
			const int32 End = From + N.Len();
			if (N.IsEmpty() || End > S.Len()) return false;
			if (FCString::Strncmp(*S + From, *N, N.Len()) != 0) return false;
			return End == S.Len() || !NameChar(S[End]) || !NameChar(N[N.Len() - 1]);
		};
		for (const FString& N : People)
			if (N.Len() > Spot.Len && Fits(N))
			{
				Spot.Len = N.Len();
				Spot.Shown = N;
				Spot.bPerson = true;
			}
		const FString* Label = nullptr;
		for (const FString& N : Labels)
			if (N.Len() > Spot.Len && Fits(N))
			{
				Spot.Len = N.Len();
				Label = &N;
			}
		if (Label)
		{
			Spot.Shown = FRobotLocale::Tr(*Label);
			Spot.bPerson = false;
		}
		// "Red 2" and "Blue AI 1" are the game's labels even when that robot
		// is no longer in the match.
		for (int32 End = FMath::Min(S.Len(), From + TagMax); End > From + Spot.Len; --End)
		{
			if (End < S.Len() && NameChar(S[End])) continue;
			FString Tag;
			if (!TeamTag(S.Mid(From, End - From), Tag)) continue;
			Spot.Len = End - From;
			Spot.Shown = Tag;
			Spot.bPerson = false;
			break;
		}
		return Spot.Len > 0;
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

FRobotDisplay FRobotLocale::Name(const FString& Label, bool bPerson)
{
	return FRobotDisplay::Ready(bPerson ? Label : Tr(Label));
}

bool FRobotLocale::LedByName(const FString& Source, const TArray<FString>& People, const TArray<FString>& Labels)
{
	FNameSpot Spot;
	return NameAt(Source, 0, People, Labels, Spot);
}

FString FRobotLocale::TrLine(const FString& Source, const TArray<FString>& People, const TArray<FString>& Labels)
{
	if (GLanguage != TEXT("ru") || Source.IsEmpty() || Source.Len() > SearchMax) return Tr(Source);
	Load();

	TArray<FNameSpot> Spots;
	FNameSpot Spot;
	if (NameAt(Source, 0, People, Labels, Spot)) Spots.Add(Spot);
	int32 From = Spots.Num() > 0 ? Spots[0].Len : 0;
	// "A (Bastion) vs B (Bastion)": the second name is followed by its chassis.
	const int32 Versus = Source.Find(TEXT(" vs "), ESearchCase::CaseSensitive, ESearchDir::FromStart, From);
	if (Versus != INDEX_NONE && NameAt(Source, Versus + 4, People, Labels, Spot))
	{
		const int32 End = Spot.At + Spot.Len;
		if (End == Source.Len() || (End + 1 < Source.Len() && Source[End] == ' ' && Source[End + 1] == '('))
		{
			Spots.Add(Spot);
			From = End;
		}
	}
	// "Killer > Victim": the second name runs to the end of the line.
	const int32 Arrow = Source.Find(TEXT(" > "), ESearchCase::CaseSensitive, ESearchDir::FromEnd);
	if (Arrow != INDEX_NONE && Arrow >= From && NameAt(Source, Arrow + 3, People, Labels, Spot) && Spot.At + Spot.Len == Source.Len())
		Spots.Add(Spot);
	if (Spots.Num() == 0) return Tr(Source);
	// "Red 2 joined": the person is not among the names of the match yet, or
	// not any more, and the line begins like a label of the game. The sentence
	// itself says the name is a person's, so the template copies it as typed.
	// A kill line whose victim is a person called "Bob joined" is not that.
	if (Spots[0].At == 0 && !Spots[0].bPerson && EndsLikePersonSentence(Source))
	{
		const FNameSpot& Last = Spots.Last();
		if (!(Last.At > 0 && Last.bPerson && Last.At + Last.Len == Source.Len())) return Tr(Source);
	}
	// The line is nothing but a name.
	if (Spots[0].Len == Source.Len()) return Spots[0].Shown;

	// The same line with the same names is drawn every frame.
	FString CacheKey = Source;
	for (const FNameSpot& S : Spots)
	{
		CacheKey.AppendChar(TCHAR(0x1F));
		CacheKey += FString::Printf(TEXT("%d:%d:"), S.At, S.Len);
		CacheKey += S.Shown;
	}
	if (const FString* Hit = GCache.Find(CacheKey)) return *Hit;

	// "Time up: 5 kills to 3" is a whole sentence of the game. It does not
	// start with a name even when somebody in the match is called "Time".
	FString Whole;
	if (GTable.Contains(Source) || ApplyTemplate(Source, Whole, true))
	{
		Whole = Tr(Source);
		Remember(CacheKey, Whole);
		return Whole;
	}

	// Each name is replaced by one private-use character the line does not
	// contain. Tr then sees a line without the name: a template copies the
	// character, a phrase search passes over it. Afterwards the name is put back.
	FString Masked;
	TArray<TCHAR> Marks;
	TCHAR Mark = TCHAR(0xE000);
	int32 Cursor = 0;
	for (const FNameSpot& S : Spots)
	{
		int32 Unused = 0;
		while (Mark < TCHAR(0xF8FF) && Source.FindChar(Mark, Unused)) ++Mark;
		if (Mark >= TCHAR(0xF8FF)) return Tr(Source);
		Masked += Source.Mid(Cursor, S.At - Cursor);
		Masked.AppendChar(Mark);
		Marks.Add(Mark);
		++Mark;
		Cursor = S.At + S.Len;
	}
	Masked += Source.Mid(Cursor);

	// "Red 2: Machine gun salvage 2/3, Autocannon salvage 1/3": after the
	// robot's name and a colon the game may join several things with ", ".
	// When no sentence of the catalog covers the whole line, each of them is
	// translated on its own.
	FString Translated;
	const FString ListHead = FString::Chr(Marks[0]) + TEXT(": ");
	FString Covered;
	if (GTable.Contains(Masked)) Translated = Tr(Masked);
	else if (Spots[0].At == 0 && ApplyTemplate(Masked, Covered, false, Marks[0])) Translated = Covered;
	else if (Spots[0].At == 0 && Masked.StartsWith(ListHead, ESearchCase::CaseSensitive))
	{
		TArray<FString> Items;
		Masked.Mid(ListHead.Len()).ParseIntoArray(Items, TEXT(", "), false);
		if (Items.Num() > SplitCap) Translated = Tr(Masked);
		else
		{
			Translated = ListHead;
			for (int32 Item = 0; Item < Items.Num(); ++Item)
			{
				if (Item > 0) Translated += TEXT(", ");
				Translated += Tr(Items[Item]);
			}
		}
	}
	else Translated = Tr(Masked);
	FString Out;
	int32 Restored = 0;
	for (const TCHAR C : Translated)
	{
		const int32 Index = Marks.IndexOfByKey(C);
		if (Index == INDEX_NONE)
		{
			Out.AppendChar(C);
			continue;
		}
		Out += Spots[Index].Shown;
		++Restored;
	}
	// A translation that dropped or repeated a name is not trusted.
	if (Restored != Spots.Num()) Out = Tr(Source);
	Remember(CacheKey, Out);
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
	// A gear sentence's %s is a name of the game: an exact catalog entry is
	// shown in Russian. A person's name is never passed to one of those sentences.
	TArray<FString> Caps = Pieces;
	LocalizeGear(Key, Src, Caps);
	if (!SameTokens(Src, Dst) || !Fill(Dst, Caps, Out)) return FRobotDisplay::Ready(English);
	return FRobotDisplay::Ready(Out);
}
