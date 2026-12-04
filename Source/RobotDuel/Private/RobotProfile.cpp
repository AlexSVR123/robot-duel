#include "RobotProfile.h"
#include "RobotDiagnostics.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "Serialization/JsonWriter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformProcess.h"
#include "HAL/IConsoleManager.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "OnlineSubsystem.h"
#include "Interfaces/OnlineIdentityInterface.h"

namespace
{
	const TCHAR* MainName = TEXT("profile.json");
	const TCHAR* BackupName = TEXT("profile.bak.json");
	const TCHAR* TempName = TEXT("profile.json.tmp");
	const TCHAR* CorruptName = TEXT("profile.corrupt.json");
	const TCHAR* LocalKey = TEXT("local");

	// limits that keep a hand-edited file from producing absurd values or a huge load
	const double MaxCount = 1.0e9;
	const double MaxExperience = 9.0e15; // whole numbers stay exact in JSON below 2^53
	const int32 MaxEntries = 4096;
	const int32 MaxIdLength = 64;
	const int64 MaxFileBytes = 8 * 1024 * 1024;
	/** Garage robots read from a file; the data's garage.slots is the limit for building new ones. */
	const int32 MaxGarage = 64;
	/** A typed name keeps at most this many characters in the file; the data's garage.nameLength limits typing. */
	const int32 MaxNameLength = 64;
	/** Saved build steps per robot, and the length of one (FRobotGarage::ParseStep reads them). */
	const int32 MaxBuild = 256, MaxStepLength = 220;

	// Migrations[N] turns a version N file into version N + 1. They run in order on the parsed JSON, before any
	// field is read, so a step can rename or reshape fields freely.
	typedef void (*FMigration)(FJsonObject&);
	/** Development builds before the first release wrote the version 1 fields without a version number. */
	void FromUnversioned(FJsonObject&) {}
	/** Version 2 brought the garage. Nothing in a version 1 file is reshaped: "cosmetics" keeps every slot the pilot
	    wore, which is now the pilot's own look and the look of preset robots, and a new garage robot starts from it
	    (FRobotGarage::Create). The step is here so the file says which meaning its "cosmetics" has. */
	void FromVersion1(FJsonObject&) {}
	const FMigration Migrations[] = { &FromUnversioned, &FromVersion1 };
	static_assert(UE_ARRAY_COUNT(Migrations) == FRobotProfile::CurrentVersion, "one migration step per past profile version");

	bool IsId(const FString& S) { return !S.IsEmpty() && S.Len() <= MaxIdLength; }

	double TakeNumber(FJsonObject& O, const TCHAR* Key, double Max)
	{
		double D = 0.;
		const TSharedPtr<FJsonValue> V = O.TryGetField(Key);
		const bool bOk = V.IsValid() && V->Type == EJson::Number && V->TryGetNumber(D) && FMath::IsFinite(D);
		O.RemoveField(Key);
		return bOk ? FMath::Clamp(FMath::FloorToDouble(D), 0., Max) : 0.;
	}

	FString TakeString(FJsonObject& O, const TCHAR* Key)
	{
		FString S;
		const TSharedPtr<FJsonValue> V = O.TryGetField(Key);
		if (V.IsValid() && V->Type == EJson::String) V->TryGetString(S);
		O.RemoveField(Key);
		return S.Left(MaxIdLength);
	}

	TArray<FString> TakeIds(FJsonObject& O, const TCHAR* Key)
	{
		TArray<FString> Out;
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (O.TryGetArrayField(Key, A) && A)
			for (const TSharedPtr<FJsonValue>& V : *A)
			{
				FString S;
				if (V.IsValid() && V->Type == EJson::String && V->TryGetString(S) && IsId(S) && Out.Num() < MaxEntries) Out.AddUnique(S);
			}
		O.RemoveField(Key);
		return Out;
	}

	TMap<FString, int32> TakeCounts(FJsonObject& O, const TCHAR* Key)
	{
		TMap<FString, int32> Out;
		const TSharedPtr<FJsonObject>* M = nullptr;
		if (O.TryGetObjectField(Key, M) && M && M->IsValid())
			for (const auto& Pair : (*M)->Values)
			{
				double D = 0.;
				const FString Id(*Pair.Key);
				if (Pair.Value.IsValid() && Pair.Value->Type == EJson::Number && Pair.Value->TryGetNumber(D) && FMath::IsFinite(D) && IsId(Id) && Out.Num() < MaxEntries)
					Out.Add(Id, int32(FMath::Clamp(FMath::FloorToDouble(D), 0., MaxCount)));
			}
		O.RemoveField(Key);
		return Out;
	}

	TMap<FString, FString> TakeNames(FJsonObject& O, const TCHAR* Key)
	{
		TMap<FString, FString> Out;
		const TSharedPtr<FJsonObject>* M = nullptr;
		if (O.TryGetObjectField(Key, M) && M && M->IsValid())
			for (const auto& Pair : (*M)->Values)
			{
				FString S;
				const FString Id(*Pair.Key);
				if (Pair.Value.IsValid() && Pair.Value->Type == EJson::String && Pair.Value->TryGetString(S) && IsId(S) && IsId(Id) && Out.Num() < MaxEntries) Out.Add(Id, S);
			}
		O.RemoveField(Key);
		return Out;
	}

	/** A name a person typed: printable characters only, trimmed, and not longer than the file allows. */
	FString CleanTyped(const FString& In)
	{
		FString Out;
		for (const TCHAR C : In) if (C >= 32 && C != 127 && !(C >= 0x80 && C < 0xA0)) Out.AppendChar(C);
		return Out.TrimStartAndEnd().Left(MaxNameLength);
	}

	/** The garage: an array of robot objects. A robot without an id or a preset is dropped; everything else is
	    repaired, and the fields of a robot this build does not know are kept for writing back. */
	TArray<FRobotGarageRobot> TakeGarage(FJsonObject& O, const TCHAR* Key)
	{
		TArray<FRobotGarageRobot> Out;
		const TArray<TSharedPtr<FJsonValue>>* A = nullptr;
		if (O.TryGetArrayField(Key, A) && A)
			for (const TSharedPtr<FJsonValue>& V : *A)
			{
				const TSharedPtr<FJsonObject>* Entry = nullptr;
				if (!V.IsValid() || !V->TryGetObject(Entry) || !Entry || !Entry->IsValid() || Out.Num() >= MaxGarage) continue;
				// work on a copy, so that the fields taken out below leave only the unknown ones
				const TSharedRef<FJsonObject> R = MakeShared<FJsonObject>();
				R->Values = (*Entry)->Values;
				FRobotGarageRobot Robot;
				Robot.Id = TakeString(*R, TEXT("id"));
				FString Typed;
				if (const TSharedPtr<FJsonValue> N = R->TryGetField(TEXT("name")); N.IsValid() && N->Type == EJson::String) N->TryGetString(Typed);
				R->RemoveField(TEXT("name"));
				Robot.Name = CleanTyped(Typed);
				Robot.Preset = TakeString(*R, TEXT("preset"));
				Robot.Frame = TakeString(*R, TEXT("frame"));
				Robot.Legs = TakeString(*R, TEXT("legs"));
				Robot.Look = TakeNames(*R, TEXT("look"));
				const TSharedPtr<FJsonObject>* Rec = nullptr;
				if (R->TryGetObjectField(TEXT("record"), Rec) && Rec && Rec->IsValid())
				{
					FJsonObject& C = **Rec;
					Robot.Record.Matches = int32(TakeNumber(C, TEXT("matches"), MaxCount));
					Robot.Record.Wins = int32(TakeNumber(C, TEXT("wins"), MaxCount));
					Robot.Record.Kills = int32(TakeNumber(C, TEXT("kills"), MaxCount));
					Robot.Record.Parts = int32(TakeNumber(C, TEXT("parts"), MaxCount));
					Robot.Record.Damage = int64(TakeNumber(C, TEXT("damage"), MaxExperience));
					Robot.Record.Wins = FMath::Min(Robot.Record.Wins, Robot.Record.Matches);
				}
				R->RemoveField(TEXT("record"));
				const TArray<TSharedPtr<FJsonValue>>* Steps = nullptr;
				if (R->TryGetArrayField(TEXT("build"), Steps) && Steps)
					for (const TSharedPtr<FJsonValue>& Step : *Steps)
					{
						FString S;
						// a step names a mount and up to three guns ("fuse:armL:a+b=c"), so it may be longer than an id
						if (Step.IsValid() && Step->Type == EJson::String && Step->TryGetString(S) && !S.IsEmpty() && S.Len() <= MaxStepLength && Robot.Build.Num() < MaxBuild) Robot.Build.Add(S);
					}
				R->RemoveField(TEXT("build"));
				Robot.Created = TakeString(*R, TEXT("created"));
				if (Robot.Name.IsEmpty()) Robot.Name = Robot.Id;
				if (!IsId(Robot.Id) || !IsId(Robot.Preset) || Out.ContainsByPredicate([&](const FRobotGarageRobot& Seen) { return Seen.Id == Robot.Id; })) continue;
				if (R->Values.Num() > 0) Robot.Unknown = R;
				Out.Add(MoveTemp(Robot));
			}
		O.RemoveField(Key);
		return Out;
	}

	TArray<TSharedPtr<FJsonValue>> IdValues(const TArray<FString>& Ids)
	{
		TArray<TSharedPtr<FJsonValue>> Out;
		for (const FString& S : Ids) Out.Add(MakeShared<FJsonValueString>(S));
		return Out;
	}

	TSharedRef<FJsonObject> CountObject(const TMap<FString, int32>& Counts)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		for (const TPair<FString, int32>& P : Counts) O->SetNumberField(P.Key, P.Value);
		return O;
	}

	TSharedRef<FJsonObject> GarageObject(const FRobotGarageRobot& Robot)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("id"), Robot.Id);
		O->SetStringField(TEXT("name"), Robot.Name);
		O->SetStringField(TEXT("preset"), Robot.Preset);
		O->SetStringField(TEXT("frame"), Robot.Frame);
		O->SetStringField(TEXT("legs"), Robot.Legs);
		TSharedRef<FJsonObject> Look = MakeShared<FJsonObject>();
		for (const TPair<FString, FString>& P : Robot.Look) Look->SetStringField(P.Key, P.Value);
		O->SetObjectField(TEXT("look"), Look);
		TSharedRef<FJsonObject> Rec = MakeShared<FJsonObject>();
		Rec->SetNumberField(TEXT("matches"), FMath::Max(Robot.Record.Matches, 0));
		Rec->SetNumberField(TEXT("wins"), FMath::Max(Robot.Record.Wins, 0));
		Rec->SetNumberField(TEXT("kills"), FMath::Max(Robot.Record.Kills, 0));
		Rec->SetNumberField(TEXT("parts"), FMath::Max(Robot.Record.Parts, 0));
		Rec->SetNumberField(TEXT("damage"), double(FMath::Max<int64>(Robot.Record.Damage, 0)));
		O->SetObjectField(TEXT("record"), Rec);
		O->SetArrayField(TEXT("build"), IdValues(Robot.Build));
		O->SetStringField(TEXT("created"), Robot.Created);
		if (Robot.Unknown.IsValid())
			for (const auto& Pair : Robot.Unknown->Values)
				if (!O->HasField(*Pair.Key)) O->SetField(FStringView(*Pair.Key), Pair.Value);
		return O;
	}

	bool ReadProfile(const FString& Path, FRobotProfile& Out, bool& bMigrated)
	{
		IFileManager& FM = IFileManager::Get();
		FString Text;
		return FM.FileExists(*Path) && FM.FileSize(*Path) <= MaxFileBytes && FFileHelper::LoadFileToString(Text, *Path) && FRobotProfile::FromJson(Text, Out, &bMigrated);
	}

	FString NowIso() { return FDateTime::UtcNow().ToIso8601(); }
}

FString FRobotProfile::ToJson() const
{
	TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
	O->SetNumberField(TEXT("version"), FMath::Max(Version, CurrentVersion));
	O->SetNumberField(TEXT("experience"), double(FMath::Max<int64>(Experience, 0)));
	O->SetNumberField(TEXT("rank"), FMath::Max(Rank, 0));
	O->SetArrayField(TEXT("codex"), IdValues(Codex));
	O->SetObjectField(TEXT("gunMastery"), CountObject(GunMastery));
	O->SetObjectField(TEXT("frameMastery"), CountObject(FrameMastery));
	O->SetObjectField(TEXT("gunKills"), CountObject(GunKills));
	O->SetObjectField(TEXT("frameKills"), CountObject(FrameKills));
	O->SetObjectField(TEXT("contracts"), CountObject(Contracts));
	O->SetArrayField(TEXT("unlocked"), IdValues(Unlocked));
	if (CampaignRun.IsValid()) O->SetObjectField(TEXT("campaignRun"), CampaignRun);
	O->SetObjectField(TEXT("campaigns"), CountObject(Campaigns));
	TSharedRef<FJsonObject> Worn = MakeShared<FJsonObject>();
	for (const TPair<FString, FString>& P : Cosmetics) Worn->SetStringField(P.Key, P.Value);
	O->SetObjectField(TEXT("cosmetics"), Worn);
	TArray<TSharedPtr<FJsonValue>> Robots;
	for (const FRobotGarageRobot& Robot : Garage) Robots.Add(MakeShared<FJsonValueObject>(GarageObject(Robot)));
	O->SetArrayField(TEXT("garage"), Robots);
	O->SetNumberField(TEXT("garageNext"), FMath::Max(GarageNext, 1));
	O->SetStringField(TEXT("created"), Created);
	O->SetStringField(TEXT("saved"), Saved);
	if (Unknown.IsValid())
		for (const auto& Pair : Unknown->Values)
			if (!O->HasField(*Pair.Key)) O->SetField(FStringView(*Pair.Key), Pair.Value);
	FString Text;
	const TSharedRef<TJsonWriter<>> Writer = TJsonWriterFactory<>::Create(&Text);
	FJsonSerializer::Serialize(O, Writer);
	return Text;
}

bool FRobotProfile::FromJson(const FString& Text, FRobotProfile& Out, bool* bOutMigrated)
{
	if (bOutMigrated) *bOutMigrated = false;
	TSharedPtr<FJsonObject> Root;
	const TSharedRef<TJsonReader<>> Reader = TJsonReaderFactory<>::Create(Text);
	if (!FJsonSerializer::Deserialize(Reader, Root) || !Root.IsValid()) return false;

	const int32 FileVersion = int32(TakeNumber(*Root, TEXT("version"), 1.0e6));
	for (int32 V = FileVersion; V < CurrentVersion; ++V) Migrations[V](*Root);
	if (bOutMigrated) *bOutMigrated = FileVersion < CurrentVersion;

	Out = FRobotProfile();
	// a file from a newer build keeps its version: this build only adds to it and writes the rest back untouched
	Out.Version = FMath::Max(FileVersion, CurrentVersion);
	Out.Experience = int64(TakeNumber(*Root, TEXT("experience"), MaxExperience));
	Out.Rank = int32(TakeNumber(*Root, TEXT("rank"), MaxCount));
	Out.Codex = TakeIds(*Root, TEXT("codex"));
	Out.GunMastery = TakeCounts(*Root, TEXT("gunMastery"));
	Out.FrameMastery = TakeCounts(*Root, TEXT("frameMastery"));
	Out.GunKills = TakeCounts(*Root, TEXT("gunKills"));
	Out.FrameKills = TakeCounts(*Root, TEXT("frameKills"));
	Out.Contracts = TakeCounts(*Root, TEXT("contracts"));
	Out.Unlocked = TakeIds(*Root, TEXT("unlocked"));
	// the campaign run is the campaign's own object: it checks every value when it reads it (FRobotCampaign::Read)
	const TSharedPtr<FJsonObject>* Run = nullptr;
	if (Root->TryGetObjectField(TEXT("campaignRun"), Run) && Run && Run->IsValid()) Out.CampaignRun = *Run;
	Root->RemoveField(TEXT("campaignRun"));
	Out.Campaigns = TakeCounts(*Root, TEXT("campaigns"));
	Out.Cosmetics = TakeNames(*Root, TEXT("cosmetics"));
	Out.Garage = TakeGarage(*Root, TEXT("garage"));
	Out.GarageNext = FMath::Max(1, int32(TakeNumber(*Root, TEXT("garageNext"), MaxCount)));
	// a hand-edited file may have lost the counter: an id in use is never handed out again
	for (const FRobotGarageRobot& Robot : Out.Garage)
		if (Robot.Id.Len() >= 2 && Robot.Id.Len() <= 9 && Robot.Id[0] == TEXT('r') && Robot.Id.Mid(1).IsNumeric())
			Out.GarageNext = FMath::Max(Out.GarageNext, FCString::Atoi(*Robot.Id.Mid(1)) + 1);
	Out.Created = TakeString(*Root, TEXT("created"));
	Out.Saved = TakeString(*Root, TEXT("saved"));
	if (Root->Values.Num() > 0) Out.Unknown = Root;
	return true;
}

ERobotProfileLoad FRobotProfileStore::Load(const FString& Dir, FRobotProfile& Out)
{
	IFileManager& FM = IFileManager::Get();
	const FString Main = Dir / MainName, Backup = Dir / BackupName;
	const bool bHadMain = FM.FileExists(*Main);
	bool bMigrated = false;
	if (ReadProfile(Main, Out, bMigrated)) return bMigrated ? ERobotProfileLoad::Migrated : ERobotProfileLoad::Loaded;
	if (bHadMain) FM.Copy(*(Dir / CorruptName), *Main, true); // kept for support; the next save replaces profile.json
	if (ReadProfile(Backup, Out, bMigrated)) return ERobotProfileLoad::FromBackup;
	Out = FRobotProfile();
	Out.Created = NowIso();
	return bHadMain || FM.FileExists(*Backup) ? ERobotProfileLoad::Reset : ERobotProfileLoad::Fresh;
}

bool FRobotProfileStore::Save(const FString& Dir, FRobotProfile& Profile)
{
	IFileManager& FM = IFileManager::Get();
	if (!FM.MakeDirectory(*Dir, true)) return false;
	const FString Main = Dir / MainName, Backup = Dir / BackupName, Temp = Dir / TempName;
	Profile.Saved = NowIso();
	if (Profile.Created.IsEmpty()) Profile.Created = Profile.Saved;
	const FString Text = Profile.ToJson();
	FString Written;
	if (!FFileHelper::SaveStringToFile(Text, *Temp, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM) || !FFileHelper::LoadFileToString(Written, *Temp) || Written != Text)
	{
		FM.Delete(*Temp, false, true, true);
		return false;
	}
	// Only a file that still reads correctly may become the backup, so a damaged profile.json never replaces a
	// good backup. If the game dies between the two moves, the next load finds the backup.
	FRobotProfile Previous;
	bool bMigrated = false;
	if (ReadProfile(Main, Previous, bMigrated)) FM.Move(*Backup, *Main, true, true);
	return FM.Move(*Main, *Temp, true, true);
}

bool FRobotProfileStore::HasFiles(const FString& Dir)
{
	IFileManager& FM = IFileManager::Get();
	return FM.FileExists(*(Dir / MainName)) || FM.FileExists(*(Dir / BackupName));
}

const TCHAR* FRobotProfileStore::Describe(ERobotProfileLoad Result)
{
	switch (Result)
	{
	case ERobotProfileLoad::Loaded: return TEXT("loaded");
	case ERobotProfileLoad::Migrated: return TEXT("migrated from an older version");
	case ERobotProfileLoad::FromBackup: return TEXT("restored from backup");
	case ERobotProfileLoad::Reset: return TEXT("damaged, started a new profile");
	default: return TEXT("new profile");
	}
}

FString FRobotProfileStore::Root()
{
	FString Custom;
	if (FParse::Value(FCommandLine::Get(), TEXT("RDProfileDir="), Custom) && !Custom.IsEmpty()) return FPaths::ConvertRelativePathToFull(Custom);
	if (FParse::Value(FCommandLine::Get(), TEXT("UserDir="), Custom) && !Custom.IsEmpty()) return FPaths::ConvertRelativePathToFull(Custom) / TEXT("Profiles");
	return FPaths::Combine(FPlatformProcess::UserSettingsDir(), TEXT("RobotDuel"), TEXT("Profiles"));
}

FString FRobotProfileStore::AccountKey()
{
	// Only Steam gives a stable account id; the null subsystem's id is tied to the machine, not a person.
	IOnlineSubsystem* OSS = IOnlineSubsystem::Get();
	if (!OSS || OSS->GetSubsystemName() != FName(TEXT("STEAM"))) return LocalKey;
	const IOnlineIdentityPtr Identity = OSS->GetIdentityInterface();
	if (!Identity.IsValid() || Identity->GetLoginStatus(0) != ELoginStatus::LoggedIn) return LocalKey;
	const FUniqueNetIdPtr Id = Identity->GetUniquePlayerId(0);
	const FString Key = Id.IsValid() ? Id->ToString() : FString();
	if (Key.IsEmpty() || Key.Len() > 20) return LocalKey;
	for (const TCHAR C : Key) if (!FChar::IsDigit(C)) return LocalKey;
	return Key;
}

void URobotProfileSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	EnsureLoaded();
}

URobotProfileSubsystem* URobotProfileSubsystem::Get(const UObject* W)
{
	const UWorld* World = W ? W->GetWorld() : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<URobotProfileSubsystem>() : nullptr;
}

// See the BOUNDARY note in RobotProfile.h: this is the only place the profile enters the game, it is the local
// person's own file, and nothing that decides a combat result may read what is loaded here.
void URobotProfileSubsystem::EnsureLoaded()
{
	if (bLoaded) return;
	bLoaded = true;
	const FString Root = FRobotProfileStore::Root(), Key = FRobotProfileStore::AccountKey();
	Dir = Root / Key;
	// First Steam sign-in on a PC that was played offline: start from the offline progress (it is copied, not moved).
	const FString Local = Root / LocalKey;
	const bool bAdopt = Key != LocalKey && !FRobotProfileStore::HasFiles(Dir) && FRobotProfileStore::HasFiles(Local);
	Result = FRobotProfileStore::Load(bAdopt ? Local : Dir, Data);
	if (bAdopt || Result == ERobotProfileLoad::Migrated || Result == ERobotProfileLoad::FromBackup || Result == ERobotProfileLoad::Reset) Save();
	const FString Line = FString::Printf(TEXT("%s%s; version %d, experience %lld; %s"), FRobotProfileStore::Describe(Result), bAdopt ? TEXT(" (taken over from the offline profile)") : TEXT(""), Data.Version, Data.Experience, *Dir);
	UE_LOG(LogTemp, Display, TEXT("RD_PROFILE %s"), *Line);
	FRobotDiagnostics::Event(this, TEXT("profile"), Line);
}

bool URobotProfileSubsystem::Save()
{
	EnsureLoaded();
	const bool bOk = FRobotProfileStore::Save(Dir, Data);
	if (!bOk) UE_LOG(LogTemp, Warning, TEXT("RD_PROFILE could not write %s; progress stays in memory for this session"), *Dir);
	return bOk;
}

namespace
{
	void ProfileCmd(const TArray<FString>& Args, UWorld* World)
	{
		URobotProfileSubsystem* S = URobotProfileSubsystem::Get(World);
		if (!S) return;
#if !UE_BUILD_SHIPPING
		if (Args.Num() >= 2 && Args[0] == TEXT("xp"))
		{
			S->Profile().Experience = FMath::Max<int64>(0, S->Profile().Experience + FCString::Atoi64(*Args[1]));
			S->Save();
		}
#endif
		const FRobotProfile& P = S->Profile();
		UE_LOG(LogTemp, Display, TEXT("RD_PROFILE %s; version %d, experience %lld, rank %d, saved %s; %s"), FRobotProfileStore::Describe(S->LoadResult()), P.Version, P.Experience, P.Rank, *P.Saved, *S->Directory());
	}
	FAutoConsoleCommandWithWorldAndArgs ProfileCommand(TEXT("rd.Profile"), TEXT("Print the saved pilot profile and its folder. Development builds: [xp N] adds experience and saves."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ProfileCmd));
}
