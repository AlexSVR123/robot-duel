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

	// Migrations[N] turns a version N file into version N + 1. They run in order on the parsed JSON, before any
	// field is read, so a step can rename or reshape fields freely.
	typedef void (*FMigration)(FJsonObject&);
	/** Development builds before the first release wrote the version 1 fields without a version number. */
	void FromUnversioned(FJsonObject&) {}
	const FMigration Migrations[] = { &FromUnversioned };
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
	O->SetArrayField(TEXT("frames"), IdValues(Frames));
	O->SetNumberField(TEXT("tokens"), FMath::Max(Tokens, 0));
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
	Out.Frames = TakeIds(*Root, TEXT("frames"));
	Out.Tokens = int32(TakeNumber(*Root, TEXT("tokens"), MaxCount));
	Out.Codex = TakeIds(*Root, TEXT("codex"));
	Out.GunMastery = TakeCounts(*Root, TEXT("gunMastery"));
	Out.FrameMastery = TakeCounts(*Root, TEXT("frameMastery"));
	Out.GunKills = TakeCounts(*Root, TEXT("gunKills"));
	Out.FrameKills = TakeCounts(*Root, TEXT("frameKills"));
	Out.Contracts = TakeCounts(*Root, TEXT("contracts"));
	Out.Unlocked = TakeIds(*Root, TEXT("unlocked"));
	// the campaign run is the campaign's own object: it checks every value when it reads it (FRobotCampaign::Run)
	const TSharedPtr<FJsonObject>* Run = nullptr;
	if (Root->TryGetObjectField(TEXT("campaignRun"), Run) && Run && Run->IsValid()) Out.CampaignRun = *Run;
	Root->RemoveField(TEXT("campaignRun"));
	Out.Campaigns = TakeCounts(*Root, TEXT("campaigns"));
	Out.Cosmetics = TakeNames(*Root, TEXT("cosmetics"));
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
