#include "RobotCampaign.h"
#include "RobotCombat.h"
#include "RobotCosmetics.h"
#include "RobotDuelData.h"
#include "RobotMenuSession.h"
#include "RobotPawn.h"
#include "RobotProfile.h"
#include "RobotRewards.h"
#include "RobotWar.h"
#include "Components/StaticMeshComponent.h"
#include "Dom/JsonObject.h"
#include "Dom/JsonValue.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

namespace
{
	const TCHAR* MapLabels[] = { TEXT("Arena"), TEXT("Salvage Yard"), TEXT("Sunshine City"), TEXT("Village"), TEXT("Frostpeak Pass"), TEXT("Cinderwake"), TEXT("Coral Cove"), TEXT("MARS 2230") };
	const int32 GearSteps = ARobotDuelGameMode::GearSteps;
	const int32 MinFights = 5, MaxFights = 7;
	const int32 MaxId = 64, MaxEntries = 256, MaxCredits = 1000000, MaxCount = 1000000000;
	/** A destroyed part comes back at this share, as it does when a war refit keeps the damage (ARobotWar::SwapRobot). */
	const float WreckShare = 0.1f;

	const FCosmeticItem* Grantable(const FRobotDuelData& Data, const FString& Id)
	{
		const FCosmeticItem* Item = FRobotCosmetics::Find(Data, Id);
		return Item && Item->Pack.IsEmpty() && Item->Unlock.Type == TEXT("grant") ? Item : nullptr;
	}

	FString MapLabel(int32 Map) { return MapLabels[FMath::Clamp(Map, 0, int32(UE_ARRAY_COUNT(MapLabels)) - 1)]; }

	// ---- JSON, every value bounded on the way in
	bool IsKey(const FString& S) { return !S.IsEmpty() && S.Len() <= MaxId; }

	int32 Whole(double V, int32 Lo, int32 Hi) { return FMath::IsFinite(V) ? int32(FMath::Clamp(FMath::FloorToDouble(V), double(Lo), double(Hi))) : Lo; }
	float Share(double V) { return FMath::IsFinite(V) ? float(FMath::Clamp(V, 0., 1.)) : 1.f; }

	double Number(const FJsonObject& O, const TCHAR* Key, double Default = 0.)
	{
		double V = Default;
		const TSharedPtr<FJsonValue> F = O.TryGetField(Key);
		if (F.IsValid() && F->Type == EJson::Number) F->TryGetNumber(V);
		return FMath::IsFinite(V) ? V : Default;
	}

	FString Text(const FJsonObject& O, const TCHAR* Key)
	{
		FString S;
		const TSharedPtr<FJsonValue> F = O.TryGetField(Key);
		if (F.IsValid() && F->Type == EJson::String) F->TryGetString(S);
		return S.Left(MaxId);
	}

	bool Flag(const FJsonObject& O, const TCHAR* Key)
	{
		bool B = false;
		const TSharedPtr<FJsonValue> F = O.TryGetField(Key);
		if (F.IsValid() && F->Type == EJson::Boolean) F->TryGetBool(B);
		return B;
	}

	TSharedRef<FJsonObject> CountObject(const TMap<FString, int32>& Counts)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		for (const TPair<FString, int32>& P : Counts) O->SetNumberField(P.Key, P.Value);
		return O;
	}

	TMap<FString, int32> Counts(const FJsonObject& O, const TCHAR* Key, int32 Lo, int32 Hi)
	{
		TMap<FString, int32> Out;
		const TSharedPtr<FJsonObject>* M = nullptr;
		if (O.TryGetObjectField(Key, M) && M && M->IsValid())
			for (const auto& Pair : (*M)->Values)
			{
				double D = 0.;
				const FString Id(*Pair.Key);
				if (IsKey(Id) && Out.Num() < MaxEntries && Pair.Value.IsValid() && Pair.Value->Type == EJson::Number && Pair.Value->TryGetNumber(D))
					Out.Add(Id, Whole(D, Lo, Hi));
			}
		return Out;
	}

	TSharedRef<FJsonObject> RobotJson(const FRobotRunRobot& R)
	{
		TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
		O->SetStringField(TEXT("chassis"), R.Lo.Chassis);
		O->SetStringField(TEXT("legs"), R.Lo.Legs);
		O->SetStringField(TEXT("reactor"), R.Lo.Reactor);
		O->SetStringField(TEXT("armor"), R.Lo.Armor);
		TSharedRef<FJsonObject> Guns = MakeShared<FJsonObject>();
		for (const TPair<FString, FString>& G : R.Lo.Weapons) Guns->SetStringField(G.Key, G.Value);
		O->SetObjectField(TEXT("weapons"), Guns);
		TArray<TSharedPtr<FJsonValue>> Mods;
		for (const FString& M : R.Lo.Modules) Mods.Add(MakeShared<FJsonValueString>(M));
		O->SetArrayField(TEXT("modules"), Mods);
		O->SetObjectField(TEXT("mk"), CountObject(R.Mk));
		O->SetObjectField(TEXT("wl"), CountObject(R.Wl));
		O->SetObjectField(TEXT("pmk"), CountObject(R.Pmk));
		O->SetObjectField(TEXT("salv"), CountObject(R.Salv));
		TArray<TSharedPtr<FJsonValue>> Perks;
		for (const TPair<FString, int32>& P : R.Perks)
		{
			TSharedRef<FJsonObject> E = MakeShared<FJsonObject>();
			E->SetStringField(TEXT("id"), P.Key);
			E->SetNumberField(TEXT("mk"), P.Value);
			Perks.Add(MakeShared<FJsonValueObject>(E));
		}
		O->SetArrayField(TEXT("perks"), Perks);
		O->SetNumberField(TEXT("credits"), R.Credits);
		TSharedRef<FJsonObject> Parts = MakeShared<FJsonObject>();
		for (const TPair<FString, float>& P : R.Parts) Parts->SetNumberField(P.Key, P.Value);
		O->SetObjectField(TEXT("parts"), Parts);
		TArray<TSharedPtr<FJsonValue>> Plates;
		for (const float P : R.Plates) Plates.Add(MakeShared<FJsonValueNumber>(P));
		O->SetArrayField(TEXT("plates"), Plates);
		O->SetNumberField(TEXT("pilot"), R.Pilot);
		O->SetNumberField(TEXT("repair"), R.Repair);
		return O;
	}

	FRobotRunRobot RobotFromJson(const FJsonObject& O)
	{
		FRobotRunRobot R;
		R.Lo.Chassis = Text(O, TEXT("chassis"));
		R.Lo.Legs = Text(O, TEXT("legs"));
		R.Lo.Reactor = Text(O, TEXT("reactor"));
		R.Lo.Armor = Text(O, TEXT("armor"));
		const TSharedPtr<FJsonObject>* Guns = nullptr;
		if (O.TryGetObjectField(TEXT("weapons"), Guns) && Guns && Guns->IsValid())
			for (const auto& Pair : (*Guns)->Values)
			{
				FString Gun;
				const FString Slot(*Pair.Key);
				if (IsKey(Slot) && R.Lo.Weapons.Num() < 16 && Pair.Value.IsValid() && Pair.Value->Type == EJson::String && Pair.Value->TryGetString(Gun) && IsKey(Gun)) R.Lo.Weapons.Add(Slot, Gun);
			}
		const TArray<TSharedPtr<FJsonValue>>* Mods = nullptr;
		if (O.TryGetArrayField(TEXT("modules"), Mods) && Mods)
			for (const TSharedPtr<FJsonValue>& V : *Mods)
			{
				FString M;
				if (R.Lo.Modules.Num() < 16 && V.IsValid() && V->Type == EJson::String && V->TryGetString(M) && M.Len() <= MaxId) R.Lo.Modules.Add(M); // an empty entry is a free socket
			}
		R.Mk = Counts(O, TEXT("mk"), 1, 99);
		R.Wl = Counts(O, TEXT("wl"), 0, 99);
		R.Pmk = Counts(O, TEXT("pmk"), 0, 99);
		R.Salv = Counts(O, TEXT("salv"), 0, 999);
		const TArray<TSharedPtr<FJsonValue>>* Perks = nullptr;
		if (O.TryGetArrayField(TEXT("perks"), Perks) && Perks)
			for (const TSharedPtr<FJsonValue>& V : *Perks)
			{
				const TSharedPtr<FJsonObject>* E = nullptr;
				if (R.Perks.Num() >= 16 || !V.IsValid() || !V->TryGetObject(E) || !E || !E->IsValid()) continue;
				const FString Id = Text(**E, TEXT("id"));
				if (IsKey(Id)) R.Perks.Add(TPair<FString, int32>(Id, Whole(Number(**E, TEXT("mk"), 1.), 1, 99)));
			}
		R.Credits = Whole(Number(O, TEXT("credits")), 0, MaxCredits);
		const TSharedPtr<FJsonObject>* Parts = nullptr;
		if (O.TryGetObjectField(TEXT("parts"), Parts) && Parts && Parts->IsValid())
			for (const auto& Pair : (*Parts)->Values)
			{
				double D = 1.;
				const FString Key(*Pair.Key);
				if (IsKey(Key) && R.Parts.Num() < MaxEntries && Pair.Value.IsValid() && Pair.Value->Type == EJson::Number && Pair.Value->TryGetNumber(D)) R.Parts.Add(Key, Share(D));
			}
		const TArray<TSharedPtr<FJsonValue>>* Plates = nullptr;
		if (O.TryGetArrayField(TEXT("plates"), Plates) && Plates)
			for (const TSharedPtr<FJsonValue>& V : *Plates)
			{
				double D = 1.;
				if (R.Plates.Num() < MaxEntries && V.IsValid() && V->Type == EJson::Number && V->TryGetNumber(D)) R.Plates.Add(Share(D));
			}
		R.Pilot = Share(Number(O, TEXT("pilot"), 1.));
		R.Repair = Whole(Number(O, TEXT("repair")), 0, MaxCredits);
		return R;
	}

	/** True when the profile did not have the item yet. */
	bool Grant(const FRobotDuelData& Data, FRobotProfile& Profile, const FString& Id, FString& OutName)
	{
		const FCosmeticItem* Item = Grantable(Data, Id);
		if (!Item || Profile.Unlocked.Contains(Id)) return false;
		Profile.Unlocked.Add(Id);
		OutName = Item->Name;
		return true;
	}

	/** The run is over: records, then (once, when it may) its rewards, then nothing of it is left in the profile. */
	FRobotCampaignEnd EndRun(const FRobotDuelData& Data, FRobotProfile& Profile, const FRobotCampaignRun& Run, bool bPay)
	{
		FRobotCampaignEnd End;
		End.bEnded = true;
		Profile.CampaignRun.Reset();
		const int32 C = FRobotCampaign::Find(Data, Run.Campaign);
		if (C == INDEX_NONE) return End;
		const FCampaignDef& Def = Data.Campaigns[C];
		End.Fights = Def.Fights.Num();
		End.Won = FMath::Clamp(Run.Won, 0, End.Fights);
		End.bComplete = End.Won >= End.Fights;
		End.Lines.Add(End.bComplete ? FString::Printf(TEXT("Campaign won: %s"), *Def.Name) : FString::Printf(TEXT("Campaign over: %d of %d fights won"), End.Won, End.Fights));
		if (!bPay)
		{
			End.Lines.Add(TEXT("The run ended without rewards"));
			return End;
		}
		End.bPaid = true;
		int32& Best = Profile.Campaigns.FindOrAdd(FRobotCampaign::BestKey(Def.Id));
		Best = FMath::Max(Best, End.Won);
		if (End.bComplete) { int32& Done = Profile.Campaigns.FindOrAdd(FRobotCampaign::DoneKey(Def.Id)); Done = FMath::Min(MaxCount, Done + 1); }
		TArray<FString> Rewards;
		for (int32 I = 0; I < End.Won; ++I)
		{
			End.Experience += FMath::Max(0, Def.Fights[I].Experience);
			Rewards.Append(Def.Fights[I].Rewards);
		}
		if (End.bComplete) { End.Experience += FMath::Max(0, Def.Experience); Rewards.Append(Def.Rewards); }
		for (const FString& Id : Rewards)
		{
			FString Name;
			if (Grant(Data, Profile, Id, Name)) { End.Unlocked.Add(Name); End.Lines.Add(TEXT("Unlocked: ") + Name); }
		}
		// experience and looks only; rank is display
		Profile.Experience = FMath::Max<int64>(0, Profile.Experience) + End.Experience;
		Profile.Rank = FRobotRewards::Rank(Data.Rules.Rewards, Profile.Experience);
		return End;
	}

	/** The person's own match setup, kept while a campaign fight borrows the menu's choices, and the run it started from. */
	struct FCampaignSaved
	{
		TWeakObjectPtr<ARobotDuelGameMode> Owner;
		ERobotMatchMode Mode = ERobotMatchMode::VsAI;
		ERobotBattleRule Rule = ERobotBattleRule::SectorControl;
		int32 Map = 0, Rounds = 0, EnemyPreset = -1, ShownA = 0, ShownB = 0, BlueGear = 0, RedGear = 0, BlueFusion = 1, RedFusion = 1;
		FString Skill, AllySkill;
		bool bCustom = false;
		/** The run as the fight started from it: the war is set up from this copy, not from the profile. */
		FRobotCampaignRun Run;
		FRobotContractSetup Setup;
	} Saved;

	void SetMapFlags(ARobotDuelGameMode* G, int32 Map)
	{
		G->bLargeMap = Map != 0; G->bCityMap = Map == 2; G->bVillageMap = Map == 3; G->bWinterMap = Map == 4;
		G->bDesertMap = Map == 5; G->bTropicalMap = Map == 6; G->bMarsMap = Map == 7;
	}

	void CampaignLog(const UObject* Ctx, const FString& Line, const FLinearColor& Col = FLinearColor(1.f, 0.88f, 0.54f))
	{
		if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(Ctx)) C->Log(Line, Col);
	}
}

// ------------------------------------------------------------------ data

int32 FRobotCampaign::Find(const FRobotDuelData& Data, const FString& Id)
{
	return Id.IsEmpty() ? INDEX_NONE : Data.Campaigns.IndexOfByPredicate([&](const FCampaignDef& C) { return C.Id == Id; });
}

FRobotContractSetup FRobotCampaign::Setup(const FRobotDuelData& Data, const FCampaignFight& Fight)
{
	FRobotContractSetup S = FRobotContracts::Setup(Data, Fight);
	if (Fight.Map == 0) S.bValid = false; // a run carries a war's economy: large maps only
	S.EnemyGear = FMath::Clamp(Fight.EnemyGear, 0, GearSteps - 1); // here a floor under the bots' items, not a fixed loadout
	return S;
}

FRobotDisplay FRobotCampaign::Describe(const FRobotDuelData& Data, const FCampaignFight& Fight)
{
	const FAIDef* Ai = Data.Ai.Find(Fight.Skill);
	const FString Skill = FRobotLocale::Tr(Ai && !Ai->Name.IsEmpty() ? Ai->Name : Fight.Skill);
	const FString Map = FRobotLocale::Tr(MapLabel(Fight.Map));
	const FString Rule = FRobotLocale::Tr(Fight.Rule == TEXT("sectorControl") ? TEXT("Sector Control") : TEXT("Salvage war"));
	if (Fight.EnemyGear > 0)
		return FRobotLocale::Format(TEXT("%s, %d vs %d %s. Bots: %s, gear %s"), *Map, Fight.TeamSize, Fight.TeamSize, *Rule, *Skill, *FRobotLocale::Tr(FRobotContracts::GearName(Data, Fight.EnemyGear)));
	return FRobotLocale::Format(TEXT("%s, %d vs %d %s. Bots: %s"), *Map, Fight.TeamSize, Fight.TeamSize, *Rule, *Skill);
}

bool FRobotCampaign::Validate(const FRobotDuelData& Data, FString* OutWhy)
{
	auto Fail = [OutWhy](const FString& Why) { if (OutWhy) *OutWhy = Why; return false; };
	TSet<FString> Ids;
	for (const FCampaignDef& C : Data.Campaigns)
	{
		const FString Who = TEXT("campaign '") + C.Id + TEXT("': ");
		if (C.Id.IsEmpty() || C.Id.Contains(TEXT(":")) || C.Id.Len() > 40 || Ids.Contains(C.Id)) return Fail(Who + TEXT("the id is empty, repeated, too long or has a colon"));
		Ids.Add(C.Id);
		if (C.Name.IsEmpty()) return Fail(Who + TEXT("no name"));
		if (C.Fights.Num() < MinFights || C.Fights.Num() > MaxFights) return Fail(Who + FString::Printf(TEXT("a run has %d to %d fights"), MinFights, MaxFights));
		if (!(C.RepairPrice > 0.f && C.RepairPrice <= 10.f)) return Fail(Who + TEXT("repairPrice must be above 0 and at most 10"));
		if (C.Experience < 0) return Fail(Who + TEXT("negative experience"));
		for (const FString& Reward : C.Rewards)
			if (!Grantable(Data, Reward)) return Fail(Who + TEXT("the reward '") + Reward + TEXT("' is not a cosmetic with the unlock type grant"));
		TSet<FString> FightIds;
		int32 Skill = 0, Gear = 0, Pays = C.Rewards.Num();
		for (const FCampaignFight& F : C.Fights)
		{
			const FString At = Who + TEXT("fight '") + F.Id + TEXT("': ");
			if (F.Id.IsEmpty() || F.Id.Contains(TEXT(":")) || F.Id.Len() > 40 || FightIds.Contains(F.Id)) return Fail(At + TEXT("the id is empty, repeated, too long or has a colon"));
			FightIds.Add(F.Id);
			if (F.Name.IsEmpty()) return Fail(At + TEXT("no name"));
			const FRobotContractSetup S = Setup(Data, F);
			if (!S.bValid) return Fail(At + TEXT("a campaign fight is a war on a large map, with a team size and a skill the game has"));
			if (!Data.Ai.Contains(F.Skill) || !Data.Ai.Contains(F.AllySkill)) return Fail(At + TEXT("the skill is not in the ai table"));
			if (!F.Enemy.IsEmpty() && S.EnemyPreset == INDEX_NONE) return Fail(At + TEXT("the enemy preset does not exist"));
			if (F.EnemyGear < 0 || F.EnemyGear >= GearSteps) return Fail(At + TEXT("the enemy gear step is out of range"));
			if (F.Experience < 0 || F.Credits < 0 || F.Credits > MaxCredits) return Fail(At + TEXT("negative experience, or run credits out of range"));
			// the enemies grow: neither the bot skill nor the gear step ever steps back down
			const int32 Sk = FRobotContracts::SkillIndex(F.Skill);
			if (Sk < Skill) return Fail(At + TEXT("the bot skill drops"));
			if (F.EnemyGear < Gear) return Fail(At + TEXT("the enemy gear drops"));
			Skill = Sk; Gear = F.EnemyGear;
			for (const FString& Reward : F.Rewards)
				if (!Grantable(Data, Reward)) return Fail(At + TEXT("the reward '") + Reward + TEXT("' is not a cosmetic with the unlock type grant"));
			Pays += F.Rewards.Num();
		}
		const FCampaignFight& First = C.Fights[0];
		const FCampaignFight& Last = C.Fights.Last();
		// a run opens against the lowest bot level (Rookie) and climbs from there (issue #145)
		if (FRobotContracts::SkillIndex(First.Skill) != 0) return Fail(Who + TEXT("the first fight is not at the lowest bot level (easy, Rookie)"));
		if (FRobotContracts::SkillIndex(Last.Skill) == FRobotContracts::SkillIndex(First.Skill) && Last.EnemyGear == First.EnemyGear) return Fail(Who + TEXT("the last fight is no harder than the first"));
		if (Pays == 0) return Fail(Who + TEXT("grants no cosmetics: the rewards should grow with the run"));
	}
	return true;
}

// ------------------------------------------------------------------ the run in the profile

TSharedPtr<FJsonObject> FRobotCampaign::ToJson(const FRobotCampaignRun& Run)
{
	TSharedRef<FJsonObject> O = MakeShared<FJsonObject>();
	O->SetStringField(TEXT("campaign"), Run.Campaign);
	O->SetNumberField(TEXT("won"), Run.Won);
	O->SetStringField(TEXT("preset"), Run.Preset);
	O->SetBoolField(TEXT("inFight"), Run.bInFight);
	O->SetBoolField(TEXT("carry"), Run.bCarry);
	O->SetObjectField(TEXT("robot"), RobotJson(Run.Robot));
	O->SetStringField(TEXT("started"), Run.Started);
	O->SetNumberField(TEXT("seconds"), Run.Seconds);
	O->SetNumberField(TEXT("repaired"), Run.Repaired);
	return O;
}

bool FRobotCampaign::FromJson(const FJsonObject& O, FRobotCampaignRun& Out)
{
	Out = FRobotCampaignRun();
	Out.Campaign = Text(O, TEXT("campaign"));
	if (Out.Campaign.IsEmpty()) return false;
	Out.Won = Whole(Number(O, TEXT("won")), 0, MaxFights);
	Out.Preset = Text(O, TEXT("preset"));
	Out.bInFight = Flag(O, TEXT("inFight"));
	Out.bCarry = Flag(O, TEXT("carry"));
	const TSharedPtr<FJsonObject>* Robot = nullptr;
	if (O.TryGetObjectField(TEXT("robot"), Robot) && Robot && Robot->IsValid()) Out.Robot = RobotFromJson(**Robot);
	else Out.bCarry = false;
	Out.Started = Text(O, TEXT("started"));
	Out.Seconds = float(FMath::Clamp(Number(O, TEXT("seconds")), 0., 1.0e7));
	Out.Repaired = Whole(Number(O, TEXT("repaired")), 0, MaxCount);
	return true;
}

bool FRobotCampaign::Read(const FRobotDuelData& Data, const FRobotProfile& Profile, FRobotCampaignRun& Out)
{
	Out = FRobotCampaignRun();
	if (!Profile.CampaignRun.IsValid() || !FromJson(*Profile.CampaignRun, Out)) { Out = FRobotCampaignRun(); return false; }
	const int32 C = Find(Data, Out.Campaign);
	if (C == INDEX_NONE || !Data.Campaigns[C].Fights.IsValidIndex(Out.Won)) { Out = FRobotCampaignRun(); return false; }
	return true;
}

void FRobotCampaign::Write(FRobotProfile& Profile, const FRobotCampaignRun& Run)
{
	// always a new object: a copy of the profile made earlier keeps the run it had
	Profile.CampaignRun = Run.IsOpen() ? ToJson(Run) : nullptr;
}

// ------------------------------------------------------------------ the steps of a run

bool FRobotCampaign::StartRun(const FRobotDuelData& Data, FRobotProfile& Profile, int32 Campaign, const FString& Preset, const FString& NowIso)
{
	FRobotCampaignRun Open;
	if (Read(Data, Profile, Open) || !Data.Campaigns.IsValidIndex(Campaign) || Data.Campaigns[Campaign].Fights.IsEmpty()) return false;
	FRobotCampaignRun Run;
	Run.Campaign = Data.Campaigns[Campaign].Id;
	Run.Preset = Preset.Left(MaxId);
	Run.Started = NowIso.Left(MaxId);
	Write(Profile, Run);
	int32& Runs = Profile.Campaigns.FindOrAdd(RunsKey(Run.Campaign));
	Runs = FMath::Min(MaxCount, Runs + 1);
	return true;
}

bool FRobotCampaign::BeginFight(const FRobotDuelData& Data, FRobotProfile& Profile)
{
	FRobotCampaignRun Run;
	if (!Read(Data, Profile, Run) || Run.bInFight) return false;
	Run.bInFight = true;
	Write(Profile, Run);
	return true;
}

bool FRobotCampaign::CancelFight(const FRobotDuelData& Data, FRobotProfile& Profile)
{
	FRobotCampaignRun Run;
	if (!Read(Data, Profile, Run) || !Run.bInFight) return false;
	Run.bInFight = false;
	Write(Profile, Run);
	return true;
}

bool FRobotCampaign::AfterFight(const FRobotDuelData& Data, FRobotProfile& Profile, bool bWon, const FRobotRunRobot& Robot, float Seconds, bool bPay, FRobotCampaignEnd* OutEnd)
{
	FRobotCampaignRun Run;
	if (!Read(Data, Profile, Run) || !Run.bInFight) return false;
	const FCampaignDef& Def = Data.Campaigns[Find(Data, Run.Campaign)];
	const FCampaignFight& Fight = Def.Fights[Run.Won];
	Run.bInFight = false;
	Run.Seconds += FMath::IsFinite(Seconds) ? FMath::Clamp(Seconds, 0.f, 86400.f) : 0.f;
	FRobotCampaignEnd End;
	if (bWon)
	{
		++Run.Won;
		Run.bCarry = true;
		Run.Robot = Robot;
		Run.Robot.Credits = FMath::Clamp(Robot.Credits + FMath::Max(0, Fight.Credits), 0, MaxCredits);
		End.Lines.Add(FString::Printf(TEXT("Campaign fight %d of %d won: %s"), Run.Won, Def.Fights.Num(), *Fight.Name));
	}
	if (!bWon || Run.Won >= Def.Fights.Num())
	{
		const TArray<FString> Before = End.Lines;
		End = EndRun(Data, Profile, Run, bPay);
		End.Lines.Insert(Before, 0);
	}
	else
	{
		End.Won = Run.Won; End.Fights = Def.Fights.Num();
		End.Lines.Add(TEXT("Next fight: ") + Def.Fights[Run.Won].Name);
		Write(Profile, Run);
	}
	if (OutEnd) *OutEnd = End;
	return true;
}

bool FRobotCampaign::Settle(const FRobotDuelData& Data, FRobotProfile& Profile, bool bPay, FRobotCampaignEnd* OutEnd)
{
	FRobotCampaignRun Run;
	if (!Read(Data, Profile, Run) || !Run.bInFight) return false;
	FRobotCampaignEnd End;
	AfterFight(Data, Profile, false, FRobotRunRobot(), 0.f, bPay, &End);
	End.Lines.Insert(FString(TEXT("The last campaign fight was left before its end and counts as lost")), 0);
	if (OutEnd) *OutEnd = End;
	return true;
}

bool FRobotCampaign::Abandon(const FRobotDuelData& Data, FRobotProfile& Profile, bool bPay, FRobotCampaignEnd* OutEnd)
{
	FRobotCampaignRun Run;
	if (!Read(Data, Profile, Run) || Run.bInFight) return false;
	const FRobotCampaignEnd End = EndRun(Data, Profile, Run, bPay);
	if (OutEnd) *OutEnd = End;
	return true;
}

void FRobotCampaign::Mend(FRobotRunRobot& R, float Amount)
{
	const float F = FMath::Clamp(FMath::IsFinite(Amount) ? Amount : 0.f, 0.f, 1.f);
	if (F >= 1.f) { R.Parts.Reset(); R.Plates.Reset(); R.Pilot = 1.f; R.Repair = 0; return; }
	for (TPair<FString, float>& P : R.Parts) P.Value += (1.f - P.Value) * F;
	for (float& P : R.Plates) P += (1.f - P) * F;
	R.Pilot += (1.f - R.Pilot) * F;
	R.Repair = FMath::Max(0, FMath::RoundToInt(R.Repair * (1.f - F)));
}

int32 FRobotCampaign::Repair(const FRobotDuelData& Data, FRobotProfile& Profile)
{
	FRobotCampaignRun Run;
	if (!Read(Data, Profile, Run) || Run.bInFight || !Run.bCarry || Run.Robot.Repair <= 0 || Run.Robot.Credits <= 0) return 0;
	FRobotRunRobot& R = Run.Robot;
	const int32 Price = R.Repair;
	const int32 Paid = FMath::Min(Price, R.Credits);
	Mend(R, float(Paid) / float(Price));
	R.Credits -= Paid;
	Run.Repaired = FMath::Min(MaxCount, Run.Repaired + Paid);
	Write(Profile, Run);
	return Paid;
}

// ------------------------------------------------------------------ hand-off with the war

FRobotRunRobot FRobotCampaign::FromWarSide(const FWarSide& Side)
{
	FRobotRunRobot R;
	R.Lo = Side.Lo;
	R.Mk = Side.Mk; R.Wl = Side.Wl; R.Pmk = Side.Pmk; R.Salv = Side.Salv;
	R.Perks = Side.Perks;
	R.Credits = FMath::IsFinite(Side.Credits) ? int32(FMath::Clamp(FMath::FloorToDouble(double(Side.Credits)), 0., double(MaxCredits))) : 0;
	return R;
}

bool FRobotCampaign::Fits(const FRobotDuelData& Data, const FRobotLoadout& Lo)
{
	const FChassisDef* Ch = Data.Chassis.Find(Lo.Chassis);
	if (!Ch || !Data.Legs.Contains(Lo.Legs) || !Data.Reactors.Contains(Lo.Reactor) || !Data.Armor.Contains(Lo.Armor)) return false;
	for (const TPair<FString, FString>& G : Lo.Weapons) if (!G.Value.IsEmpty() && (!Ch->Slots.Contains(G.Key) || !Data.Weapons.Contains(G.Value))) return false;
	int32 Used = 0;
	for (const FString& M : Lo.Modules)
	{
		if (M.IsEmpty()) continue; // a free socket
		if (!Data.Modules.Contains(M)) return false;
		++Used;
	}
	return Used <= FMath::Max(0, Ch->Sockets);
}

FWarSide FRobotCampaign::ToWarSide(const FRobotDuelData& Data, const FRobotRunRobot& R, const FString& Skill)
{
	FWarSide S;
	S.Skill = Skill;
	S.Lo = R.Lo;
	S.Credits = float(FMath::Clamp(R.Credits, 0, MaxCredits));
	const int32 MaxMk = FMath::Max(1, Data.Upgrades.MaxMk), MaxLevel = FMath::Max(0, Data.Upgrades.MaxLevel);
	const FSalvageRules& Salvage = Data.War.Salvage;
	for (const TPair<FString, int32>& P : R.Mk) if (Data.Modules.Contains(P.Key)) S.Mk.Add(P.Key, FMath::Clamp(P.Value, 1, MaxMk));
	for (const TPair<FString, int32>& P : R.Wl) if (Data.Weapons.Contains(P.Key)) S.Wl.Add(P.Key, FMath::Clamp(P.Value, 0, MaxLevel));
	for (const TPair<FString, int32>& P : R.Pmk) S.Pmk.Add(P.Key, FMath::Clamp(P.Value, 0, FMath::Max(0, Salvage.MaxMk)));
	for (const TPair<FString, int32>& P : R.Salv) S.Salv.Add(P.Key, FMath::Clamp(P.Value, 0, FMath::Max(0, Salvage.Need)));
	for (const TPair<FString, int32>& P : R.Perks)
		if (const FModuleDef* M = Data.Modules.Find(P.Key); M && M->Mk.Num() > 0 && !S.Perks.ContainsByPredicate([&](const TPair<FString, int32>& Q) { return Q.Key == P.Key; }))
			S.Perks.Add(TPair<FString, int32>(P.Key, FMath::Clamp(P.Value, 1, M->Mk.Num())));
	return S;
}

void FRobotCampaign::TakeDamage(const ARobotPawn& Pawn, FRobotRunRobot& Out)
{
	Out.Parts.Reset(); Out.Plates.Reset();
	for (const TPair<FName, FRobotPart>& KV : Pawn.Parts)
	{
		const FRobotPart& Pt = KV.Value;
		const float S = Pt.bDestroyed ? WreckShare : FMath::Clamp(Pt.Hp / FMath::Max(1.f, Pt.MaxHp), 0.f, 1.f);
		if (S < 0.999f) Out.Parts.Add(KV.Key.ToString(), S);
	}
	bool bDented = false;
	for (const FArmorTile& T : Pawn.Tiles)
	{
		const float S = T.bAlive ? FMath::Clamp(T.Hp / FMath::Max(1.f, T.MaxHp), 0.f, 1.f) : 0.f;
		Out.Plates.Add(S);
		bDented |= S < 0.999f;
	}
	if (!bDented) Out.Plates.Reset();
	Out.Pilot = FMath::Clamp(Pawn.PilotHp / FMath::Max(1.f, Pawn.PilotMax), 0.f, 1.f);
}

void FRobotCampaign::ApplyDamage(const FRobotRunRobot& R, ARobotPawn& Pawn)
{
	for (const TPair<FString, float>& P : R.Parts)
	{
		const FName Key(*P.Key);
		FRobotPart* Pt = Pawn.Parts.Find(Key);
		if (!Pt || Pt->bDestroyed) continue;
		Pt->Hp = Pt->MaxHp * FMath::Clamp(P.Value, 0.01f, 1.f);
		Pawn.TintPart(Key);
	}
	if (R.Plates.Num() == Pawn.Tiles.Num())
		for (int32 J = 0; J < Pawn.Tiles.Num(); ++J)
		{
			FArmorTile& T = Pawn.Tiles[J];
			if (R.Plates[J] <= 0.f)
			{
				// a lost plate stays lost until it is repaired, as through a refit in the war
				T.bAlive = false; T.Hp = 0.f;
				if (T.Mesh) { T.Mesh->SetVisibility(false); T.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
				continue;
			}
			T.Hp = T.MaxHp * FMath::Clamp(R.Plates[J], 0.f, 1.f);
			Pawn.SetTileStage(J);
		}
	Pawn.PilotHp = FMath::Max(1.f, Pawn.PilotMax * FMath::Clamp(R.Pilot, 0.f, 1.f));
}

// ------------------------------------------------------------------ records

FString FRobotCampaign::RunsKey(const FString& Id) { return TEXT("runs:") + Id; }
FString FRobotCampaign::BestKey(const FString& Id) { return TEXT("best:") + Id; }
FString FRobotCampaign::DoneKey(const FString& Id) { return TEXT("done:") + Id; }

// ------------------------------------------------------------------ the game

bool FRobotCampaign::MayPay() { return !FRobotRewards::Blocked(); }

FRobotProfile& FRobotCampaign::Store(const UObject* WorldContext, bool* bOutScratch)
{
	// scripted reviews and tests play a run on this one; it is never written to disk
	static FRobotProfile Scratch;
	URobotProfileSubsystem* System = MayPay() && WorldContext ? URobotProfileSubsystem::Get(WorldContext) : nullptr;
	if (bOutScratch) *bOutScratch = !System;
	return System ? System->Profile() : Scratch;
}

void FRobotCampaign::Save(const UObject* WorldContext)
{
	bool bScratch = true;
	Store(WorldContext, &bScratch);
	if (!bScratch)
		if (URobotProfileSubsystem* System = URobotProfileSubsystem::Get(WorldContext)) System->Save();
}

bool FRobotCampaign::MenuStart(ARobotDuelGameMode* G, int32 Campaign)
{
	if (!G || G->bClientPresentation || G->IsOnlineHost() || G->State != ERobotMatchState::Menu) return false;
	URobotDuelDataSubsystem* DataSystem = URobotDuelDataSubsystem::Get(G);
	if (!DataSystem || !DataSystem->IsLoaded()) return false;
	const FRobotDuelData& D = DataSystem->GetData();
	if (D.Presets.IsEmpty()) return false;
	const FString Preset = D.Presets[D.Presets.IsValidIndex(G->ShownA) ? G->ShownA : 0].Name;
	FRobotProfile& P = Store(G);
	if (!StartRun(D, P, Campaign, Preset, FDateTime::UtcNow().ToIso8601())) return false;
	G->CampaignNotice.Reset();
	Save(G);
	G->StartCampaignFight();
	return true;
}

int32 FRobotCampaign::MenuRepair(ARobotDuelGameMode* G)
{
	if (!G || G->State != ERobotMatchState::Menu || G->IsOnlineHost()) return 0;
	const URobotDuelDataSubsystem* DataSystem = URobotDuelDataSubsystem::Get(G);
	if (!DataSystem || !DataSystem->IsLoaded()) return 0;
	const int32 Paid = Repair(DataSystem->GetData(), Store(G));
	if (Paid > 0) Save(G);
	return Paid;
}

bool FRobotCampaign::MenuAbandon(ARobotDuelGameMode* G)
{
	if (!G || G->State != ERobotMatchState::Menu || G->IsOnlineHost()) return false;
	const URobotDuelDataSubsystem* DataSystem = URobotDuelDataSubsystem::Get(G);
	if (!DataSystem || !DataSystem->IsLoaded()) return false;
	FRobotCampaignEnd End;
	if (!Abandon(DataSystem->GetData(), Store(G), MayPay(), &End)) return false;
	G->CampaignNotice = End.Lines;
	if (End.Experience > 0) G->CampaignNotice.Add(FString::Printf(TEXT("+%d XP"), End.Experience));
	Save(G);
	return true;
}

// ------------------------------------------------------------------ the game mode: a campaign fight

bool ARobotDuelGameMode::StartCampaignFight()
{
	if (bClientPresentation || IsOnlineHost() || State != ERobotMatchState::Menu || RobotMenuSession::Active(this) || CampaignFight != INDEX_NONE || ContractRung != INDEX_NONE) return false;
	URobotDuelDataSubsystem* DataSystem = URobotDuelDataSubsystem::Get(this);
	if (!DataSystem || !DataSystem->IsLoaded()) return false;
	const FRobotDuelData& D = DataSystem->GetData();
	// The profile is read here, in the menu, for the person's own run against bots. The war gets a copy of it.
	FRobotProfile& P = FRobotCampaign::Store(this);
	FRobotCampaignRun Run;
	if (!FRobotCampaign::Read(D, P, Run) || Run.bInFight) return false;
	const FCampaignDef& Def = D.Campaigns[FRobotCampaign::Find(D, Run.Campaign)];
	const FCampaignFight& Fight = Def.Fights[Run.Won];
	const FRobotContractSetup S = FRobotCampaign::Setup(D, Fight);
	if (!S.bValid) return false;

	Saved = FCampaignSaved();
	Saved.Owner = this;
	Saved.Mode = Mode; Saved.Rule = BattleRule; Saved.Map = MapChoice(); Saved.Rounds = WarRounds;
	Saved.EnemyPreset = EnemyPreset; Saved.ShownA = ShownA; Saved.ShownB = ShownB;
	Saved.BlueGear = BlueGear; Saved.RedGear = RedGear; Saved.BlueFusion = BlueFusion; Saved.RedFusion = RedFusion;
	Saved.Skill = Difficulty; Saved.AllySkill = BlueDifficulty; Saved.bCustom = bUseCustomLoadouts;
	Saved.Run = Run; Saved.Setup = S;

	Mode = S.Mode;
	SetMapFlags(this, S.Map);
	BattleRule = S.Rule;
	WarRounds = S.Rounds;
	Difficulty = S.Skill; BlueDifficulty = S.AllySkill;
	BlueGear = RedGear = 0; // the war ignores the arena's gear steps; the bots' step goes to the war itself
	BlueFusion = RedFusion = 1;
	bUseCustomLoadouts = false;
	EnemyPreset = S.EnemyPreset;
	const int32 Presets = D.Presets.Num();
	if (Presets > 0) ShownB = D.Presets.IsValidIndex(S.EnemyPreset) ? S.EnemyPreset : FMath::RandRange(0, Presets - 1);
	const int32 Mine = D.Presets.IndexOfByPredicate([&](const FPresetDef& Pr) { return Pr.Name == Run.Preset; });
	if (Mine != INDEX_NONE) ShownA = Mine;

	// from here the fight is under way: leaving it, quitting the game or a crash loses it
	FRobotCampaign::BeginFight(D, P);
	FRobotCampaign::Save(this);
	CampaignFight = Run.Won;
	bCampaignBoarding = true;
	StartMatch();
	bCampaignBoarding = false;
	const bool bStarted = State != ERobotMatchState::Menu && CampaignFight == Run.Won;
	if (!bStarted)
	{
		if (CampaignFight != INDEX_NONE) { bCampaignBoarding = true; EnterMenu(); bCampaignBoarding = false; } // the match gave up: menu back, nothing lost
		return false;
	}
	CampaignLog(this, FString::Printf(TEXT("Campaign fight %d of %d: %s"), Run.Won + 1, Def.Fights.Num(), *Fight.Name));
	if (Run.bCarry) CampaignLog(this, FString::Printf(TEXT("Your robot comes as the last fight left it, with %d credits"), Run.Robot.Credits));
	return true;
}

void ARobotDuelGameMode::EndCampaign()
{
	if (bClientPresentation) return;
	const bool bFight = CampaignFight != INDEX_NONE;
	const bool bIntact = bFight && CampaignIntact(); // read before the menu's setup comes back
	if (bFight) bMenuOpenCampaign = true;
	CampaignFight = INDEX_NONE;
	CampaignLeaveAsk = -100.;
	if (Saved.Owner.Get() == this)
	{
		Mode = Saved.Mode; BattleRule = Saved.Rule; WarRounds = Saved.Rounds;
		SetMapFlags(this, Saved.Map);
		EnemyPreset = Saved.EnemyPreset; ShownA = Saved.ShownA; ShownB = Saved.ShownB;
		BlueGear = Saved.BlueGear; RedGear = Saved.RedGear; BlueFusion = Saved.BlueFusion; RedFusion = Saved.RedFusion;
		Difficulty = Saved.Skill; BlueDifficulty = Saved.AllySkill; bUseCustomLoadouts = Saved.bCustom;
		Saved = FCampaignSaved();
	}
	if (IsOnlineHost()) return;
	URobotDuelDataSubsystem* DataSystem = URobotDuelDataSubsystem::Get(this);
	if (!DataSystem || !DataSystem->IsLoaded()) return;
	const FRobotDuelData& D = DataSystem->GetData();
	FRobotProfile& P = FRobotCampaign::Store(this);
	FRobotCampaignRun Run;
	if (!FRobotCampaign::Read(D, P, Run) || !Run.bInFight) return;
	if (bCampaignBoarding) { FRobotCampaign::CancelFight(D, P); FRobotCampaign::Save(this); return; } // it never started
	// left for the menu before its end, or found under way after a quit or a crash: the fight is lost and the run ends
	FRobotCampaignEnd End;
	FRobotCampaign::Settle(D, P, FRobotCampaign::MayPay() && (!bFight || bIntact), &End);
	CampaignNotice = End.Lines;
	if (End.Experience > 0) CampaignNotice.Add(FString::Printf(TEXT("+%d XP"), End.Experience));
	FRobotCampaign::Save(this);
}

bool ARobotDuelGameMode::CampaignIntact() const
{
	if (CampaignFight == INDEX_NONE || Saved.Owner.Get() != this || CampaignFight != Saved.Run.Won) return false;
	const FRobotContractSetup& S = Saved.Setup;
	return S.bValid && Mode == S.Mode && MapChoice() == S.Map && BattleRule == S.Rule && WarRounds == S.Rounds
		&& Difficulty == S.Skill && !bUseCustomLoadouts && !IsWatchMode() && !bTestDuel
		&& (S.EnemyPreset == INDEX_NONE || ShownB == S.EnemyPreset);
}

bool ARobotDuelGameMode::AskLeaveCampaign()
{
	if (CampaignFight == INDEX_NONE || (State != ERobotMatchState::Countdown && State != ERobotMatchState::Fight)) return true;
	const double Now = GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.;
	if (Now - CampaignLeaveAsk < 4.) { CampaignLeaveAsk = -100.; return true; }
	CampaignLeaveAsk = Now;
	CampaignLog(this, TEXT("Leaving now loses this fight and ends the campaign run. Press again to leave."), FLinearColor(1.f, 0.45f, 0.3f));
	return false;
}

void ARobotDuelGameMode::CampaignBeforeWar()
{
	if (CampaignFight == INDEX_NONE || !War || Saved.Owner.Get() != this) return;
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	War->StartGear[1] = GearItem(Saved.Setup.EnemyGear); // the bots' side; the person's side carries what it earned
	const FRobotCampaignRun& Run = Saved.Run;
	if (!Run.bCarry) return; // the first fight starts on a bare frame and the opening credits, as every war does
	if (!FRobotCampaign::Fits(D, Run.Robot.Lo))
	{
		UE_LOG(LogTemp, Warning, TEXT("CAMPAIGN the carried robot does not fit the data (%s): it starts on a bare frame"), *Run.Robot.Lo.Chassis);
		return;
	}
	War->CarriedStart = FRobotCampaign::ToWarSide(D, Run.Robot, BlueDifficulty);
}

void ARobotDuelGameMode::CampaignAfterWar()
{
	if (CampaignFight == INDEX_NONE || !War || !War->CarriedStart.IsSet() || Saved.Owner.Get() != this || !Robots.IsValidIndex(0) || !Robots[0]) return;
	FRobotCampaign::ApplyDamage(Saved.Run.Robot, *Robots[0]);
}

void ARobotDuelGameMode::FinishCampaignFight()
{
	if (CampaignFight == INDEX_NONE || bClientPresentation || State != ERobotMatchState::Over || Saved.Owner.Get() != this) return;
	URobotDuelDataSubsystem* DataSystem = URobotDuelDataSubsystem::Get(this);
	if (!DataSystem || !DataSystem->IsLoaded()) return;
	const FRobotDuelData& D = DataSystem->GetData();
	FRobotProfile& P = FRobotCampaign::Store(this);
	FRobotCampaignRun Run;
	if (!FRobotCampaign::Read(D, P, Run) || !Run.bInFight || Run.Won != CampaignFight) return;
	const FCampaignDef& Def = D.Campaigns[FRobotCampaign::Find(D, Run.Campaign)];
	const bool bIntact = CampaignIntact();
	const ARobotPawn* Me = LocalRobot();
	const bool bWon = bIntact && War && Me && WinningTeam == Me->Team;
	FRobotRunRobot Robot;
	if (bWon)
	{
		const int32 Economy = War->EconomyIndex(Me);
		if (Economy != INDEX_NONE) Robot = FRobotCampaign::FromWarSide(War->Economy(Economy));
		if (!Me->IsOut())
		{
			// the robot still standing keeps its damage; one that was down respawns whole, as in any war
			FRobotCampaign::TakeDamage(*Me, Robot);
			Robot.Repair = FMath::Clamp(FMath::RoundToInt(War->RepairCost(Me) * Def.RepairPrice), 0, 1000000);
		}
	}
	FRobotCampaignEnd End;
	FRobotCampaign::AfterFight(D, P, bWon, Robot, MatchTime, FRobotCampaign::MayPay() && bIntact, &End);
	if (Summary.bValid)
	{
		Summary.Contracts.Append(End.Lines);
		if (End.Experience > 0)
		{
			// the run's experience joins the match's own on the results screen
			Summary.Lines.Add({ TEXT("Campaign"), End.Experience });
			Summary.Gained += End.Experience;
			Reward = Summary.Gained;
			Summary.After = P.Experience;
			Summary.RankAfter = P.Rank;
		}
	}
	if (End.bEnded) { CampaignNotice = End.Lines; if (End.Experience > 0) CampaignNotice.Add(FString::Printf(TEXT("+%d XP"), End.Experience)); }
	FRobotCampaign::Save(this);
}

#if !UE_BUILD_SHIPPING
namespace
{
	/** rd.Campaign [campaign 1..n]: start a run of the campaign (or the open run's next fight) from the menu. Scripted
	 *  runs play it on a scratch profile and pay nothing. */
	void CampaignCmd(const TArray<FString>& Args, UWorld* W)
	{
		ARobotDuelGameMode* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
		if (!G) return;
		if (G->State != ERobotMatchState::Menu) G->EnterMenu();
		FRobotCampaignRun Run;
		const FRobotDuelData& D = URobotDuelDataSubsystem::D(G);
		const bool bOpen = FRobotCampaign::Read(D, FRobotCampaign::Store(G), Run);
		const bool bOk = bOpen ? G->StartCampaignFight() : FRobotCampaign::MenuStart(G, Args.Num() > 0 ? FCString::Atoi(*Args[0]) - 1 : 0);
		UE_LOG(LogTemp, Display, TEXT("CAMPAIGN start open=%d fight=%d ok=%d"), bOpen ? 1 : 0, G->CampaignFight, bOk ? 1 : 0);
	}
	FAutoConsoleCommandWithWorldAndArgs CampaignCommand(TEXT("rd.Campaign"), TEXT("Start bot campaign N (1 = the first), or the open run's next fight, from the menu."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CampaignCmd));

	/** rd.CampaignWin: win the campaign fight under way at once (reviews of the between-fights page). */
	void CampaignWinCmd(const TArray<FString>& Args, UWorld* W)
	{
		ARobotDuelGameMode* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
		ARobotPawn* Me = G ? G->LocalRobot() : nullptr;
		if (!Me || G->CampaignFight == INDEX_NONE) return;
		const bool bLose = Args.Contains(TEXT("lose"));
		// EndMatch takes the loser; the robot slots also hold allies, so pick the enemy by team
		ARobotPawn* Loser = Me;
		if (!bLose)
		{
			Loser = nullptr;
			for (ARobotPawn* R : G->Robots) if (R && R->Team != Me->Team) { Loser = R; break; }
			if (!Loser) return;
		}
		G->EndMatch(Loser, bLose ? TEXT("Campaign review: lost") : TEXT("Campaign review: won"));
		UE_LOG(LogTemp, Display, TEXT("CAMPAIGN review result=%s"), bLose ? TEXT("lose") : TEXT("win"));
	}
	FAutoConsoleCommandWithWorldAndArgs CampaignWinCommand(TEXT("rd.CampaignWin"), TEXT("End the campaign fight under way as won (or 'lose')."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CampaignWinCmd));
}
#endif
