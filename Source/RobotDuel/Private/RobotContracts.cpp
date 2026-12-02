#include "RobotContracts.h"
#include "RobotCombat.h"
#include "RobotCosmetics.h"
#include "RobotDuelData.h"
#include "RobotMenuSession.h"
#include "RobotProfile.h"
#include "RobotRewards.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

namespace
{
	const TCHAR* SkillIds[] = { TEXT("easy"), TEXT("normal"), TEXT("hard") };
	const TCHAR* MapLabels[] = { TEXT("Arena"), TEXT("Salvage Yard"), TEXT("Sunshine City"), TEXT("Village"), TEXT("Frostpeak Pass"), TEXT("Cinderwake"), TEXT("Coral Cove"), TEXT("MARS 2230") };
	const TCHAR* DoneKey = TEXT("weeklyDone");
	const int32 MaxCount = 1000000000;
	const int32 GearSteps = ARobotDuelGameMode::GearSteps;

	bool IsRule(const FString& Rule) { return Rule == TEXT("elimination") || Rule == TEXT("salvageWar") || Rule == TEXT("sectorControl"); }

	/** A cosmetic a contract may grant: a known item that is only ever granted. Never a paid item. */
	const FCosmeticItem* Grantable(const FRobotDuelData& Data, const FString& Id)
	{
		const FCosmeticItem* Item = FRobotCosmetics::Find(Data, Id);
		return Item && Item->Pack.IsEmpty() && Item->Unlock.Type == TEXT("grant") ? Item : nullptr;
	}

	/** Returns the item's name when the profile did not have it yet. */
	bool Grant(const FRobotDuelData& Data, FRobotProfile& Profile, const FString& Id, FString& OutName)
	{
		const FCosmeticItem* Item = Grantable(Data, Id);
		if (!Item || Profile.Unlocked.Contains(Id)) return false;
		Profile.Unlocked.Add(Id);
		OutName = Item->Name;
		return true;
	}

	int32 PositiveMod(int64 V, int32 N) { return N > 0 ? int32(((V % N) + N) % N) : 0; }

	/** "week:<week>:<id>" -> week. */
	bool ParseWeekKey(const FString& Key, int32& OutWeek)
	{
		FString Week, Id;
		if (!Key.StartsWith(TEXT("week:")) || !Key.RightChop(5).Split(TEXT(":"), &Week, &Id) || !Week.IsNumeric()) return false;
		OutWeek = FCString::Atoi(*Week);
		return true;
	}

#if !UE_BUILD_SHIPPING
	/** rd.ContractWeek <n>: look at the contracts page as if it were another week. Scripted runs never write a profile. */
	TAutoConsoleVariable<int32> ContractWeek(TEXT("rd.ContractWeek"), -1, TEXT("Contracts review: use this week number instead of the clock (-1 = the clock)."), ECVF_Default);
#endif
}

// ------------------------------------------------------------------ ladder

FString FRobotContracts::RungKey(const FContractRung& Rung) { return TEXT("rung:") + Rung.Id; }

bool FRobotContracts::Cleared(const FRobotProfile& Profile, const FContractRung& Rung)
{
	return Profile.Contracts.FindRef(RungKey(Rung)) > 0;
}

int32 FRobotContracts::ClearedCount(const FRobotDuelData& Data, const FRobotProfile& Profile)
{
	int32 N = 0;
	for (const FContractRung& R : Data.Contracts.Ladder) N += Cleared(Profile, R) ? 1 : 0;
	return N;
}

int32 FRobotContracts::NextRung(const FRobotDuelData& Data, const FRobotProfile& Profile)
{
	const TArray<FContractRung>& L = Data.Contracts.Ladder;
	for (int32 I = 0; I < L.Num(); ++I) if (!Cleared(Profile, L[I])) return I;
	return L.Num();
}

bool FRobotContracts::Unlocked(const FRobotDuelData& Data, const FRobotProfile& Profile, int32 Rung)
{
	return Data.Contracts.Ladder.IsValidIndex(Rung) && Rung <= NextRung(Data, Profile);
}

int32 FRobotContracts::SkillIndex(const FString& Skill)
{
	for (int32 I = 0; I < int32(UE_ARRAY_COUNT(SkillIds)); ++I) if (Skill == SkillIds[I]) return I;
	return INDEX_NONE;
}

FRobotContractSetup FRobotContracts::Setup(const FRobotDuelData& Data, const FContractRung& Rung)
{
	FRobotContractSetup S;
	const bool bArena = Rung.Map == 0;
	if (Rung.Map < 0 || Rung.Map >= ARobotDuelGameMode::MapChoices || SkillIndex(Rung.Skill) < 0 || !IsRule(Rung.Rule)) return S;
	if (bArena != (Rung.Rule == TEXT("elimination"))) return S; // the arena is elimination; a large map is a war
	if (Rung.TeamSize != 1 && Rung.TeamSize != 3 && Rung.TeamSize != 5) return S;
	S.Mode = Rung.TeamSize == 5 ? ERobotMatchMode::Team5v5 : Rung.TeamSize == 3 ? ERobotMatchMode::Team3v3 : ERobotMatchMode::VsAI;
	S.Map = Rung.Map;
	S.Rule = Rung.Rule == TEXT("sectorControl") ? ERobotBattleRule::SectorControl : ERobotBattleRule::Elimination;
	S.Rounds = bArena ? 0 : FMath::Max(0, Rung.Rounds);
	S.Skill = Rung.Skill;
	S.AllySkill = SkillIndex(Rung.AllySkill) >= 0 ? Rung.AllySkill : FString(TEXT("normal"));
	S.PlayerGear = 0;
	S.EnemyGear = bArena ? FMath::Clamp(Rung.EnemyGear, 0, GearSteps - 1) : 0; // a large map starts everyone on a bare frame
	S.EnemyPreset = Rung.Enemy.IsEmpty() ? INDEX_NONE : Data.Presets.IndexOfByPredicate([&](const FPresetDef& P) { return P.Name == Rung.Enemy; });
	S.bValid = true;
	return S;
}

FString FRobotContracts::GearName(const FRobotDuelData& Data, int32 Step)
{
	// the same steps as ARobotDuelGameMode::GearItem: two per grade, the second at the top level
	Step = FMath::Clamp(Step, 0, GearSteps - 1);
	const int32 Grade = FMath::Clamp(Step / 2, 0, FMath::Max(0, Data.Grades.Num() - 1));
	const FString Name = Data.Grades.IsValidIndex(Grade) ? Data.Grades[Grade].Name : FString(TEXT("Common"));
	return Step % 2 ? FString::Printf(TEXT("%s +%d"), *Name, Data.Upgrades.MaxLevel) : Name;
}

FString FRobotContracts::Describe(const FRobotDuelData& Data, const FContractRung& Rung)
{
	const FAIDef* Ai = Data.Ai.Find(Rung.Skill);
	const FString Skill = Ai && !Ai->Name.IsEmpty() ? Ai->Name : Rung.Skill;
	const TCHAR* Rule = Rung.Rule == TEXT("sectorControl") ? TEXT("Sector Control") : Rung.Rule == TEXT("salvageWar") ? TEXT("Salvage war") : Rung.TeamSize > 1 ? TEXT("Team elimination") : TEXT("Duel");
	FString Out = FString::Printf(TEXT("%s   |   %d vs %d %s   |   %s bots"), MapLabels[FMath::Clamp(Rung.Map, 0, int32(UE_ARRAY_COUNT(MapLabels)) - 1)], Rung.TeamSize, Rung.TeamSize, Rule, *Skill);
	if (Rung.Map == 0 && Rung.EnemyGear > 0) Out += TEXT("   |   enemy gear ") + GearName(Data, Rung.EnemyGear);
	return Out;
}

bool FRobotContracts::Validate(const FRobotDuelData& Data, FString* OutWhy)
{
	auto Fail = [OutWhy](const FString& Why) { if (OutWhy) *OutWhy = Why; return false; };
	const FContractsDef& C = Data.Contracts;
	TSet<FString> Ids;
	int32 Skill = 0, Gear = 0;
	for (const FContractRung& R : C.Ladder)
	{
		const FString Who = TEXT("rung '") + R.Id + TEXT("': ");
		if (R.Id.IsEmpty() || R.Id.Contains(TEXT(":")) || R.Id.Len() > 48 || Ids.Contains(R.Id)) return Fail(Who + TEXT("the id is empty, repeated, too long or has a colon"));
		Ids.Add(R.Id);
		if (R.Name.IsEmpty()) return Fail(Who + TEXT("no name"));
		if (!Setup(Data, R).bValid) return Fail(Who + TEXT("the map, rule, team size or skill is not one the game has"));
		if (!Data.Ai.Contains(R.Skill) || !Data.Ai.Contains(R.AllySkill)) return Fail(Who + TEXT("the skill is not in the ai table"));
		if (!R.Enemy.IsEmpty() && Setup(Data, R).EnemyPreset == INDEX_NONE) return Fail(Who + TEXT("the enemy preset does not exist"));
		if (R.EnemyGear < 0 || R.EnemyGear >= GearSteps) return Fail(Who + TEXT("the enemy gear step is out of range"));
		if (R.Map != 0 && R.EnemyGear != 0) return Fail(Who + TEXT("enemy gear only works on the arena map"));
		if (R.Experience <= 0) return Fail(Who + TEXT("pays no experience"));
		// difficulty: bot skill first, then enemy gear, and neither ever steps back down
		const int32 S = SkillIndex(R.Skill);
		if (S < Skill) return Fail(Who + TEXT("the bot skill drops"));
		Skill = S;
		if (R.EnemyGear > 0 && S != int32(UE_ARRAY_COUNT(SkillIds)) - 1) return Fail(Who + TEXT("enemy gear comes only after the top bot skill"));
		if (R.Map == 0)
		{
			if (R.EnemyGear < Gear) return Fail(Who + TEXT("the enemy gear drops"));
			Gear = R.EnemyGear;
		}
		for (const FString& Reward : R.Rewards)
			if (!Grantable(Data, Reward)) return Fail(Who + TEXT("the reward '") + Reward + TEXT("' is not a cosmetic with the unlock type grant"));
	}

	if (C.PerWeek < 1 || C.StackWeeks < 1) return Fail(TEXT("perWeek and stackWeeks must be at least 1"));
	if (C.Weekly.Num() < C.PerWeek) return Fail(TEXT("the weekly pool is smaller than perWeek"));
	static const TSet<FString> Metrics = { TEXT("wins"), TEXT("matches"), TEXT("damage"), TEXT("kills"), TEXT("parts"), TEXT("captures"), TEXT("contracts") };
	static const TSet<FString> Modes = { TEXT(""), TEXT("arena"), TEXT("war"), TEXT("salvage"), TEXT("sector") };
	Ids.Reset();
	for (const FWeeklyContractDef& W : C.Weekly)
	{
		const FString Who = TEXT("weekly '") + W.Id + TEXT("': ");
		if (W.Id.IsEmpty() || W.Id.Contains(TEXT(":")) || W.Id.Len() > 40 || Ids.Contains(W.Id)) return Fail(Who + TEXT("the id is empty, repeated, too long or has a colon"));
		Ids.Add(W.Id);
		if (W.Name.IsEmpty() || !Metrics.Contains(W.Metric) || !Modes.Contains(W.Mode)) return Fail(Who + TEXT("no name, or a metric or mode the game does not have"));
		if (W.Target <= 0 || W.Experience <= 0) return Fail(Who + TEXT("the target and the experience must be above 0"));
	}
	int32 Last = 0;
	for (const FContractMilestone& M : C.WeeklyMilestones)
	{
		if (M.Count <= Last) return Fail(TEXT("weekly milestones must rise"));
		Last = M.Count;
		if (!Grantable(Data, M.Reward)) return Fail(TEXT("the weekly milestone reward '") + M.Reward + TEXT("' is not a cosmetic with the unlock type grant"));
	}
	return true;
}

bool FRobotContracts::ClearRung(const FRobotDuelData& Data, FRobotProfile& Profile, int32 Rung, int32& OutExperience, TArray<FString>* OutLines)
{
	OutExperience = 0;
	const TArray<FContractRung>& L = Data.Contracts.Ladder;
	if (!Unlocked(Data, Profile, Rung) || Cleared(Profile, L[Rung])) return false; // locked, or already paid
	const FContractRung& R = L[Rung];
	Profile.Contracts.Add(RungKey(R), 1);
	OutExperience = FMath::Max(0, R.Experience);
	TArray<FString> Lines;
	Lines.Add(FString::Printf(TEXT("Contract %d cleared: %s"), Rung + 1, *R.Name));
	for (const FString& Reward : R.Rewards)
	{
		FString Name;
		if (Grant(Data, Profile, Reward, Name)) Lines.Add(TEXT("Unlocked: ") + Name);
	}
	const int32 Next = NextRung(Data, Profile);
	Lines.Add(L.IsValidIndex(Next) ? FString::Printf(TEXT("Next contract: %s"), *L[Next].Name) : FString(TEXT("The contract ladder is complete")));
	if (OutLines) OutLines->Append(Lines);
	return true;
}

// ------------------------------------------------------------------ weekly

int32 FRobotContracts::WeekIndex(const FDateTime& LocalNow)
{
	static const FDateTime Monday(1970, 1, 5);
	const int64 Days = FMath::FloorToInt64((LocalNow - Monday).GetTotalDays());
	return int32(FMath::Clamp<int64>(FMath::FloorToInt64(double(Days) / 7.), 0, 1000000));
}

int32 FRobotContracts::ThisWeek()
{
#if !UE_BUILD_SHIPPING
	if (const int32 Forced = ContractWeek.GetValueOnAnyThread(); Forced >= 0) return Forced;
#endif
	return WeekIndex(FDateTime::Now());
}

TArray<int32> FRobotContracts::Offered(const FRobotDuelData& Data, int32 Week)
{
	// Rotation, not chance: every contract of the pool comes round in turn, and the same week always offers the same ones.
	TArray<int32> Out;
	const int32 N = Data.Contracts.Weekly.Num(), K = FMath::Clamp(Data.Contracts.PerWeek, 0, N);
	for (int32 I = 0; I < K; ++I) Out.Add(PositiveMod(int64(Week) * K + I, N));
	return Out;
}

FString FRobotContracts::WeekKey(int32 Week, const FString& Id)
{
	return FString::Printf(TEXT("week:%d:%s"), Week, *Id);
}

TArray<FRobotWeeklyState> FRobotContracts::Active(const FRobotDuelData& Data, const FRobotProfile& Profile, int32 Week)
{
	TArray<FRobotWeeklyState> Out;
	const int32 Stack = FMath::Max(1, Data.Contracts.StackWeeks);
	for (int32 W = Week; W > Week - Stack && W >= 0; --W)
		for (const int32 Pool : Offered(Data, W))
		{
			const FWeeklyContractDef& Def = Data.Contracts.Weekly[Pool];
			FRobotWeeklyState S;
			S.Week = W; S.Pool = Pool;
			S.Target = FMath::Max(1, Def.Target);
			S.Have = FMath::Clamp(Profile.Contracts.FindRef(WeekKey(W, Def.Id)), 0, S.Target);
			S.bDone = S.Have >= S.Target;
			if (W == Week || !S.bDone) Out.Add(S); // an earlier week only shows what is still open
		}
	return Out;
}

int32 FRobotContracts::Gain(const FWeeklyContractDef& Def, const FRobotMatchResult& Result, bool bContractWin)
{
	const bool bArena = Result.Mode == ERobotRewardMode::Arena;
	if (Def.Mode == TEXT("arena") && !bArena) return 0;
	if (Def.Mode == TEXT("war") && bArena) return 0;
	if (Def.Mode == TEXT("salvage") && Result.Mode != ERobotRewardMode::SalvageWar) return 0;
	if (Def.Mode == TEXT("sector") && Result.Mode != ERobotRewardMode::SectorControl) return 0;
	auto Whole = [](float V) { return FMath::IsFinite(V) ? int32(FMath::Clamp(FMath::RoundToDouble(double(V)), 0., double(MaxCount))) : 0; };
	if (Def.Metric == TEXT("wins")) return Result.bWon ? 1 : 0;
	if (Def.Metric == TEXT("matches")) return 1;
	if (Def.Metric == TEXT("damage")) return Whole(Result.Damage);
	if (Def.Metric == TEXT("kills")) return FMath::Max(0, Result.Kills);
	if (Def.Metric == TEXT("parts")) return FMath::Max(0, Result.Parts);
	if (Def.Metric == TEXT("captures")) return FMath::Max(0, Result.Captures);
	if (Def.Metric == TEXT("contracts")) return bContractWin ? 1 : 0;
	return 0;
}

int32 FRobotContracts::WeeklyDone(const FRobotProfile& Profile) { return Profile.Contracts.FindRef(DoneKey); }

bool FRobotContracts::AddWeekly(const FRobotDuelData& Data, FRobotProfile& Profile, int32 Week, const FRobotMatchResult& Result, bool bContractWin, int32& OutExperience, TArray<FString>* OutLines, int32 MaxLines)
{
	OutExperience = 0;
	bool bChanged = false;
	const int32 Stack = FMath::Max(1, Data.Contracts.StackWeeks);

	// weeks that no longer stack leave the profile; a week ahead of the clock (the clock was set back) is kept
	for (auto It = Profile.Contracts.CreateIterator(); It; ++It)
	{
		int32 W = 0;
		if (ParseWeekKey(It.Key(), W) && W <= Week - Stack) { It.RemoveCurrent(); bChanged = true; }
	}

	TArray<FString> Done, Moved;
	for (const FRobotWeeklyState& S : Active(Data, Profile, Week))
	{
		if (S.bDone) continue;
		const FWeeklyContractDef& Def = Data.Contracts.Weekly[S.Pool];
		const int32 More = Gain(Def, Result, bContractWin);
		if (More <= 0) continue;
		const int32 Now = int32(FMath::Min<int64>(S.Target, int64(S.Have) + More));
		Profile.Contracts.Add(WeekKey(S.Week, Def.Id), Now);
		bChanged = true;
		if (Now < S.Target)
		{
			Moved.Add(FString::Printf(TEXT("Weekly: %s   %s / %s"), *Def.Name, *FText::AsNumber(Now).ToString(), *FText::AsNumber(S.Target).ToString()));
			continue;
		}
		OutExperience += FMath::Max(0, Def.Experience);
		Done.Add(TEXT("Weekly contract done: ") + Def.Name);
		const int32 Before = WeeklyDone(Profile), After = FMath::Min(MaxCount, Before + 1);
		Profile.Contracts.Add(DoneKey, After);
		for (const FContractMilestone& M : Data.Contracts.WeeklyMilestones)
		{
			FString Name;
			if (M.Count > Before && M.Count <= After && Grant(Data, Profile, M.Reward, Name)) Done.Add(FString::Printf(TEXT("Unlocked for %d weekly contracts: %s"), M.Count, *Name));
		}
	}
	if (OutLines)
	{
		// finished contracts and what they unlocked always show; progress fills what room is left
		const int32 Room = FMath::Max(0, MaxLines - Done.Num());
		OutLines->Append(Done);
		if (Moved.Num() <= Room) OutLines->Append(Moved);
		else if (Room > 0)
		{
			for (int32 I = 0; I < Room - 1; ++I) OutLines->Add(Moved[I]);
			OutLines->Add(FString::Printf(TEXT("and %d more weekly contracts moved on"), Moved.Num() - (Room - 1)));
		}
	}
	return bChanged;
}

// ------------------------------------------------------------------ the match

void FRobotContracts::Award(ARobotDuelGameMode* G, FRobotProfile& Profile, FRobotMatchSummary& Summary, const FRobotMatchResult& Result)
{
	// Contracts are fights against bots: an online match with people in it counts nothing here.
	if (!G || G->bClientPresentation || G->IsOnlineHost() || G->IsWatchMode()) return;
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(G);
	int32 Bonus = 0;
	bool bContractWin = false;
	if (D.Contracts.Ladder.IsValidIndex(G->ContractRung) && G->ContractIntact())
	{
		const FContractRung& R = D.Contracts.Ladder[G->ContractRung];
		if (Result.bWon)
		{
			bContractWin = true;
			int32 Got = 0;
			FRobotContracts::ClearRung(D, Profile, G->ContractRung, Got, &Summary.Contracts);
			Bonus += Got;
		}
		else Summary.Contracts.Add(FString::Printf(TEXT("Contract %d not cleared: %s. It stays open."), G->ContractRung + 1, *R.Name));
	}
	int32 Weekly = 0;
	AddWeekly(D, Profile, ThisWeek(), Result, bContractWin, Weekly, &Summary.Contracts);
	Bonus += Weekly;
	if (Bonus <= 0) return;

	// contract experience joins the match's own: rank is display only
	const FRewardRules& Rules = D.Rules.Rewards;
	Summary.Lines.Add({ TEXT("Contracts"), Bonus });
	Summary.Gained += Bonus;
	Summary.After += Bonus;
	Summary.RankAfter = FRobotRewards::Rank(Rules, Summary.After);
	Profile.Experience = Summary.After;
	Profile.Rank = Summary.RankAfter;
}

// ------------------------------------------------------------------ the game mode: setting a contract fight up

namespace
{
	/** The person's own match setup, kept while a contract borrows the menu's choices. */
	struct FContractSaved
	{
		TWeakObjectPtr<ARobotDuelGameMode> Owner;
		ERobotMatchMode Mode = ERobotMatchMode::VsAI;
		ERobotBattleRule Rule = ERobotBattleRule::SectorControl;
		int32 Map = 0, Rounds = 0, EnemyPreset = -1, ShownB = 0, BlueGear = 0, RedGear = 0, BlueFusion = 1, RedFusion = 1;
		FString Skill, AllySkill;
		bool bCustom = false;
	} Saved;

	void SetMapFlags(ARobotDuelGameMode* G, int32 Map)
	{
		// the flags only: StartMatch and EnterMenu build the arena for them
		G->bLargeMap = Map != 0; G->bCityMap = Map == 2; G->bVillageMap = Map == 3; G->bWinterMap = Map == 4;
		G->bDesertMap = Map == 5; G->bTropicalMap = Map == 6; G->bMarsMap = Map == 7;
	}
}

bool ARobotDuelGameMode::StartContract(int32 Rung, bool bIgnoreLock)
{
	if (bClientPresentation || IsOnlineHost() || State != ERobotMatchState::Menu || RobotMenuSession::Active(this)) return false;
	URobotDuelDataSubsystem* DataSystem = URobotDuelDataSubsystem::Get(this);
	if (!DataSystem || !DataSystem->IsLoaded()) return false;
	const FRobotDuelData& D = DataSystem->GetData();
	if (!D.Contracts.Ladder.IsValidIndex(Rung)) return false;
	const FRobotContractSetup S = FRobotContracts::Setup(D, D.Contracts.Ladder[Rung]);
	if (!S.bValid) return false;
	if (!bIgnoreLock)
	{
		// The profile is read to decide which rung the menu may open. Nothing of it reaches the fight.
		URobotProfileSubsystem* ProfileSystem = URobotProfileSubsystem::Get(this);
		if (!ProfileSystem || !FRobotContracts::Unlocked(D, ProfileSystem->Profile(), Rung)) return false;
	}

	Saved = FContractSaved();
	Saved.Owner = this;
	Saved.Mode = Mode; Saved.Rule = BattleRule; Saved.Map = MapChoice(); Saved.Rounds = WarRounds;
	Saved.EnemyPreset = EnemyPreset; Saved.ShownB = ShownB;
	Saved.BlueGear = BlueGear; Saved.RedGear = RedGear; Saved.BlueFusion = BlueFusion; Saved.RedFusion = RedFusion;
	Saved.Skill = Difficulty; Saved.AllySkill = BlueDifficulty; Saved.bCustom = bUseCustomLoadouts;

	Mode = S.Mode;
	SetMapFlags(this, S.Map);
	if (S.Map != 0) BattleRule = S.Rule;
	WarRounds = S.Rounds;
	Difficulty = S.Skill; BlueDifficulty = S.AllySkill;
	BlueGear = S.PlayerGear; RedGear = S.EnemyGear; // the person's robot is on basic gear; only the bots get more
	BlueFusion = RedFusion = 1;
	bUseCustomLoadouts = false;
	EnemyPreset = S.EnemyPreset;
	const int32 Presets = D.Presets.Num();
	if (Presets > 0) ShownB = D.Presets.IsValidIndex(S.EnemyPreset) ? S.EnemyPreset : FMath::RandRange(0, Presets - 1);
	ContractRung = Rung;
	StartMatch();
	if (State == ERobotMatchState::Menu || ContractRung != Rung) return false; // the match could not start; EnterMenu has put the setup back
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
		C->Log(FString::Printf(TEXT("Contract %d: %s. Your robot is on basic gear."), Rung + 1, *D.Contracts.Ladder[Rung].Name), FLinearColor(1.f, 0.88f, 0.54f));
	return true;
}

void ARobotDuelGameMode::EndContract()
{
	if (ContractRung != INDEX_NONE) bMenuOpenContracts = true;
	ContractRung = INDEX_NONE;
	if (Saved.Owner.Get() != this) return;
	Mode = Saved.Mode; BattleRule = Saved.Rule; WarRounds = Saved.Rounds;
	SetMapFlags(this, Saved.Map);
	EnemyPreset = Saved.EnemyPreset; ShownB = Saved.ShownB;
	BlueGear = Saved.BlueGear; RedGear = Saved.RedGear; BlueFusion = Saved.BlueFusion; RedFusion = Saved.RedFusion;
	Difficulty = Saved.Skill; BlueDifficulty = Saved.AllySkill; bUseCustomLoadouts = Saved.bCustom;
	Saved = FContractSaved();
}

bool ARobotDuelGameMode::ContractIntact() const
{
	const URobotDuelDataSubsystem* DataSystem = URobotDuelDataSubsystem::Get(this);
	if (!DataSystem || !DataSystem->IsLoaded() || !DataSystem->GetData().Contracts.Ladder.IsValidIndex(ContractRung)) return false;
	const FRobotContractSetup S = FRobotContracts::Setup(DataSystem->GetData(), DataSystem->GetData().Contracts.Ladder[ContractRung]);
	return S.bValid && Mode == S.Mode && MapChoice() == S.Map && (S.Map == 0 || BattleRule == S.Rule) && WarRounds == S.Rounds
		&& Difficulty == S.Skill && BlueGear == S.PlayerGear && RedGear == S.EnemyGear && !bUseCustomLoadouts
		&& (S.EnemyPreset == INDEX_NONE || ShownB == S.EnemyPreset);
}

#if !UE_BUILD_SHIPPING
namespace
{
	/** rd.Contract <rung 1..n>: start a contract fight from the menu whatever the profile says (reviews; pays nothing in a scripted run). */
	void ContractCmd(const TArray<FString>& Args, UWorld* W)
	{
		ARobotDuelGameMode* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
		if (!G || Args.Num() < 1) return;
		if (G->State != ERobotMatchState::Menu) G->EnterMenu();
		const bool bOk = G->StartContract(FCString::Atoi(*Args[0]) - 1, true);
		UE_LOG(LogTemp, Display, TEXT("CONTRACT start rung=%s ok=%d"), *Args[0], bOk ? 1 : 0);
	}
	FAutoConsoleCommandWithWorldAndArgs ContractCommand(TEXT("rd.Contract"), TEXT("Start contract ladder rung N (1 = the first) from the menu."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&ContractCmd));
}
#endif
