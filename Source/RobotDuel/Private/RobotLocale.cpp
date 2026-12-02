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
			TEXT("alive"), TEXT("kills"), TEXT("wave"), TEXT("damage")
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
	if (const FString* Hit = GCache.Find(Source)) return *Hit;
	Load();
	FString Out;
	if (const FString* Exact = GTable.Find(Source)) Out = *Exact;
	else if (!TeamTag(Source, Out)) Out = ApplyPhrases(Source);
	GCache.Add(Source, Out);
	return Out;
}
