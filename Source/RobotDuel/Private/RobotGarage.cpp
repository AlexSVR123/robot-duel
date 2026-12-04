// The garage (RobotGarage.h): the person's own robots, read and written only on their own PC.
#include "RobotGarage.h"

#include "RobotCosmetics.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotLocale.h"
#include "RobotMenuSession.h"
#include "RobotOnline.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "RobotProfile.h"
#include "RobotRewards.h"
#include "RobotWar.h"
#include "Engine/World.h"
#include "Misc/DateTime.h"

int32 FRobotGarage::Revision = 0;

namespace
{
	const int32 MaxGarage = 64;     // RobotProfile.cpp keeps no more than this many robots
	const int32 MaxCount = 1000000000;

	int32 WrapIndex(int32 V, int32 N) { return N > 0 ? ((V % N) + N) % N : 0; }

	FRobotGarageRobot* RobotOf(FRobotProfile& Profile, const FString& Id)
	{
		const int32 I = FRobotGarage::Find(Profile, Id);
		return I == INDEX_NONE ? nullptr : &Profile.Garage[I];
	}

	void Changed(bool bLook)
	{
		++FRobotGarage::Revision;
		if (bLook) ++FRobotCosmetics::Revision; // the menu preview and an online session follow the look
	}

	bool Hidden(TCHAR C)
	{
		// control characters, and the invisible ones that would let one name pass for another
		return C < 32 || (C >= 0x7f && C < 0xa0) || (C >= 0x200b && C <= 0x200f) || (C >= 0x2028 && C <= 0x202e)
			|| (C >= 0x2060 && C <= 0x206f) || C == 0xfeff || (C >= 0xd800 && C <= 0xdfff) || (C >= 0xfff0);
	}

	FString MountName(const FString& Slot)
	{
		return Slot == TEXT("armL") ? TEXT("Left arm") : Slot == TEXT("armR") ? TEXT("Right arm") : Slot == TEXT("shoulderL") ? TEXT("L shoulder") : Slot == TEXT("shoulderR") ? TEXT("R shoulder") : Slot;
	}

	FRobotBuildStep MakeStep(FRobotBuildStep::EKind Kind, const FString& Slot, const FString& Id)
	{
		FRobotBuildStep S;
		S.Kind = Kind; S.Slot = Slot; S.Id = Id;
		return S;
	}

	bool ValidId(const FString& S)
	{
		if (S.IsEmpty() || S.Len() > 64) return false;
		for (const TCHAR C : S) if (C == TEXT(':') || C == TEXT('+') || C == TEXT('=') || FChar::IsWhitespace(C) || Hidden(C)) return false;
		return true;
	}

	// ---- what this PC remembers between frames: one person plays here, so one copy is enough
	struct FSession
	{
		TWeakObjectPtr<ARobotDuelGameMode> Mode;
		ERobotMatchState State = ERobotMatchState::Menu;
		/** the garage robot in play this match, its name and its saved build, taken when the countdown begins */
		FString Robot, Name;
		TArray<FString> Build;
		/** the local side's shop loadout as last seen, and the steps bought since the match began */
		bool bSide = false;
		int32 Economy = INDEX_NONE;
		FWarSide Seen;
		TArray<FString> Bought, LastBought;
		FString LastRobot;
		/** online client: the robot picked in the host's lobby, and the preset it was sent with */
		FString ClientChoice;
		int32 ClientPreset = INDEX_NONE;
		TWeakObjectPtr<ARobotDuelGameMode> Offered;
		int32 OfferedRevision = -1;
		bool bHooked = false;
	};
	FSession& Session() { static FSession S; return S; }

	const FRobotDuelData* LoadedData(const UObject* Context)
	{
		const URobotDuelDataSubsystem* DataSystem = URobotDuelDataSubsystem::Get(Context);
		return DataSystem && DataSystem->IsLoaded() ? &DataSystem->GetData() : nullptr;
	}

	void OnReward(ARobotDuelGameMode* G, FRobotProfile& Profile, FRobotMatchSummary&)
	{
		// AwardLocalPlayer has already passed over watch mode, training, test duels and scripted runs; the garage
		// asks again, so a later change there cannot start counting them by accident.
		FSession& S = Session();
		const ARobotPawn* Me = G ? G->LocalRobot() : nullptr;
		if (S.Mode.Get() != G || S.Robot.IsEmpty() || !Me) return;
		FRobotGarageMatch M;
		M.Robot = S.Robot;
		M.bWon = G->WinningTeam == Me->Team;
		M.Kills = Me->Tally.Kills;
		M.Parts = Me->Tally.Parts;
		M.Damage = Me->Tally.Dmg;
		M.bWatch = G->IsWatchMode();
		M.bTraining = RobotMenuSession::Active(G);
		M.bTestDuel = G->bTestDuel;
		M.bScripted = FRobotRewards::Blocked();
		FRobotGarage::Record(Profile, M);
	}

	void BeginMatch(ARobotDuelGameMode* G, FSession& S)
	{
		S.Robot = G->IsWatchMode() || G->bTestDuel || RobotMenuSession::Active(G) ? FString() : FRobotGarage::LocalRobot(G);
		S.Name.Reset();
		S.Build.Reset();
		S.bSide = false;
		S.Bought.Reset();
		if (S.Robot.IsEmpty()) return;
		if (URobotProfileSubsystem* ProfileSystem = URobotProfileSubsystem::Get(G))
		{
			FRobotProfile& Profile = ProfileSystem->Profile();
			const int32 I = FRobotGarage::Find(Profile, S.Robot);
			if (I != INDEX_NONE) { S.Name = Profile.Garage[I].Name; S.Build = Profile.Garage[I].Build; }
		}
	}

	void WatchShop(ARobotDuelGameMode* G, FSession& S)
	{
		ARobotWar* War = G->War;
		const int32 Idx = G->LocalRobotIndex();
		const ARobotPawn* Me = G->LocalRobot();
		const FRobotDuelData* D = LoadedData(G);
		if (!War || !Me || !D || Idx < 0 || Idx >= ARobotWar::MaxEconomies) return;
		const FWarSide& Side = War->Economy(Idx);
		// a client's copy of its side arrives after its robot: wait until the side carries the robot's own frame
		if (Side.Lo.Weapons.IsEmpty() || Side.Lo.Chassis != Me->Loadout.Chassis) return;
		if (!S.bSide || S.Economy != Idx) { S.bSide = true; S.Economy = Idx; S.Seen.Lo = Side.Lo; S.Seen.Mk = Side.Mk; return; }
		if (Side.Lo.Weapons.OrderIndependentCompareEqual(S.Seen.Lo.Weapons) && Side.Lo.Modules == S.Seen.Lo.Modules && Side.Mk.OrderIndependentCompareEqual(S.Seen.Mk)) return;
		const int32 Cap = FRobotGarage::BuildSteps(*D);
		for (const FString& Step : FRobotGarage::Purchases(*D, S.Seen, Side)) if (S.Bought.Num() < Cap) S.Bought.Add(Step);
		S.Seen.Lo = Side.Lo;
		S.Seen.Mk = Side.Mk;
	}
}

// ------------------------------------------------------------------ robots

int32 FRobotGarage::Slots(const FRobotDuelData& Data) { return FMath::Clamp(Data.Garage.Slots, 1, MaxGarage); }
int32 FRobotGarage::NameLength(const FRobotDuelData& Data) { return FMath::Clamp(Data.Garage.NameLength, 4, 64); }
int32 FRobotGarage::BuildSteps(const FRobotDuelData& Data) { return FMath::Clamp(Data.Garage.BuildSteps, 1, 64); }

int32 FRobotGarage::Find(const FRobotProfile& Profile, const FString& Id)
{
	if (Id.IsEmpty()) return INDEX_NONE;
	for (int32 I = 0; I < Profile.Garage.Num(); ++I) if (Profile.Garage[I].Id == Id) return I;
	return INDEX_NONE;
}

int32 FRobotGarage::PresetIndex(const FRobotDuelData& Data, const FString& Key, const FString& Frame, const FString& Legs)
{
	if (!Key.IsEmpty())
	{
		for (int32 I = 0; I < Data.Presets.Num(); ++I) if (!Data.Presets[I].Id.IsEmpty() && Data.Presets[I].Id == Key) return I;
		for (int32 I = 0; I < Data.Presets.Num(); ++I) if (Data.Presets[I].Name == Key) return I;
	}
	// the data renamed its preset: the first one with the same frame and legs
	if (!Frame.IsEmpty())
		for (int32 I = 0; I < Data.Presets.Num(); ++I)
			if (Data.Presets[I].Loadout.Chassis == Frame && (Legs.IsEmpty() || Data.Presets[I].Loadout.Legs == Legs)) return I;
	return INDEX_NONE;
}

FString FRobotGarage::PresetKey(const FRobotDuelData& Data, int32 Index)
{
	if (!Data.Presets.IsValidIndex(Index)) return FString();
	const FPresetDef& P = Data.Presets[Index];
	return P.Id.IsEmpty() ? P.Name : P.Id;
}

FString FRobotGarage::CleanName(const FString& Typed, int32 MaxLength)
{
	FString Out;
	bool bSpace = false;
	for (const TCHAR C : Typed)
	{
		if (FChar::IsWhitespace(C)) { bSpace = !Out.IsEmpty(); continue; }
		if (Hidden(C)) continue;
		if (bSpace) { Out.AppendChar(TEXT(' ')); bSpace = false; }
		Out.AppendChar(C);
	}
	return Out.Left(FMath::Max(1, MaxLength)).TrimEnd();
}

FString FRobotGarage::Create(const FRobotDuelData& Data, FRobotProfile& Profile, int32 Preset, const FString& Name, FString* OutWhy)
{
	auto Refuse = [OutWhy](const TCHAR* Why) { if (OutWhy) *OutWhy = Why; return FString(); };
	if (!Data.Presets.IsValidIndex(Preset)) return Refuse(TEXT("Unknown robot"));
	if (Profile.Garage.Num() >= Slots(Data)) return Refuse(TEXT("The garage is full"));
	const FPresetDef& P = Data.Presets[Preset];
	FRobotGarageRobot R;
	int32 Number = FMath::Max(1, Profile.GarageNext);
	while (Find(Profile, TEXT("r") + FString::FromInt(Number)) != INDEX_NONE) ++Number;
	R.Id = TEXT("r") + FString::FromInt(Number);
	Profile.GarageNext = Number + 1;
	R.Name = CleanName(Name, NameLength(Data));
	if (R.Name.IsEmpty()) R.Name = CleanName(FString::Printf(TEXT("%s %d"), *FRobotLocale::Tr(P.Name), Profile.Garage.Num() + 1), NameLength(Data));
	R.Preset = PresetKey(Data, Preset);
	R.Frame = P.Loadout.Chassis;
	R.Legs = P.Loadout.Legs;
	// it starts in what the pilot wears on its frame and its guns today
	for (const TPair<FString, FString>& Slot : Profile.Cosmetics)
	{
		FString Kind, Target;
		if (!IsOwnSlot(Slot.Key) || !FRobotCosmetics::SplitSlot(Slot.Key, Kind, Target)) continue;
		bool bMine = Kind != TEXT("gunSkin") ? Target == R.Frame : false;
		for (const TPair<FString, FString>& Gun : P.Loadout.Weapons) bMine |= Kind == TEXT("gunSkin") && Gun.Value == Target;
		if (bMine) R.Look.Add(Slot.Key, Slot.Value);
	}
	R.Created = FDateTime::UtcNow().ToIso8601();
	Profile.Garage.Add(MoveTemp(R));
	Changed(false);
	return Profile.Garage.Last().Id;
}

bool FRobotGarage::Rename(const FRobotDuelData& Data, FRobotProfile& Profile, const FString& Id, const FString& Name, FString* OutWhy)
{
	FRobotGarageRobot* R = RobotOf(Profile, Id);
	const FString Clean = CleanName(Name, NameLength(Data));
	if (!R || Clean.IsEmpty()) { if (OutWhy) *OutWhy = R ? TEXT("Type a name first") : TEXT("Unknown robot"); return false; }
	if (R->Name != Clean) { R->Name = Clean; Changed(false); }
	return true;
}

bool FRobotGarage::Rebase(const FRobotDuelData& Data, FRobotProfile& Profile, const FString& Id, int32 Preset)
{
	FRobotGarageRobot* R = RobotOf(Profile, Id);
	if (!R || !Data.Presets.IsValidIndex(Preset)) return false;
	const FRobotLoadout& Lo = Data.Presets[Preset].Loadout;
	const FString Key = PresetKey(Data, Preset);
	if (R->Preset == Key && R->Frame == Lo.Chassis && R->Legs == Lo.Legs) return true;
	R->Preset = Key;
	R->Frame = Lo.Chassis;
	R->Legs = Lo.Legs;
	Changed(true);
	return true;
}

bool FRobotGarage::Remove(FRobotProfile& Profile, const FString& Id)
{
	const int32 I = Find(Profile, Id);
	if (I == INDEX_NONE) return false;
	Profile.Garage.RemoveAt(I); // its id is never given out again: GarageNext only grows
	Changed(true);
	return true;
}

TArray<FRobotGaragePick> FRobotGarage::Picks(const FRobotDuelData& Data, const FRobotProfile& Profile)
{
	TArray<FRobotGaragePick> Out;
	for (const FRobotGarageRobot& R : Profile.Garage)
	{
		const int32 Preset = PresetIndex(Data, R.Preset, R.Frame, R.Legs);
		if (Preset == INDEX_NONE) continue; // kept in the profile until a build has its preset again
		FRobotGaragePick& P = Out.AddDefaulted_GetRef();
		P.Id = R.Id;
		P.Name = R.Name;
		P.Preset = Preset;
		P.Marks = Marks(Data.Garage, R.Record);
	}
	return Out;
}

// ------------------------------------------------------------------ choosing a robot

int32 FRobotGarage::ChoiceCount(const TArray<FRobotGaragePick>& Picks, int32 Presets)
{
	return Picks.Num() + 1 + FMath::Max(0, Presets);
}

int32 FRobotGarage::ChoiceIndex(const TArray<FRobotGaragePick>& Picks, int32 Presets, const FString& Garage, int32 Preset)
{
	if (!Garage.IsEmpty())
		for (int32 I = 0; I < Picks.Num(); ++I) if (Picks[I].Id == Garage && Picks[I].Preset == Preset) return I;
	return Picks.Num() + 1 + FMath::Clamp(Preset, -1, FMath::Max(0, Presets) - 1);
}

void FRobotGarage::ChoiceAt(const TArray<FRobotGaragePick>& Picks, int32 Presets, int32 Index, int32& OutPreset, FString& OutGarage)
{
	const int32 At = WrapIndex(Index, ChoiceCount(Picks, Presets));
	OutGarage.Reset();
	if (At < Picks.Num()) { OutPreset = Picks[At].Preset; OutGarage = Picks[At].Id; return; }
	OutPreset = At - Picks.Num() - 1; // -1 = random
}

// ------------------------------------------------------------------ look

bool FRobotGarage::IsOwnSlot(const FString& Slot)
{
	return Slot.StartsWith(TEXT("paint:")) || Slot.StartsWith(TEXT("finish:")) || Slot.StartsWith(TEXT("gun:"));
}

TMap<FString, FString> FRobotGarage::Worn(const FRobotDuelData& Data, const FRobotProfile& Profile, const FString& Id, const IRobotEntitlements& Store)
{
	TMap<FString, FString> Out = FRobotCosmetics::Worn(Data, Profile, Store);
	const int32 I = Find(Profile, Id);
	if (I == INDEX_NONE) return Out; // a preset robot wears the pilot's own looks, as before the garage
	// the pilot's banner and title stay; paint, finish and gun skins are the robot's own
	for (auto It = Out.CreateIterator(); It; ++It) if (IsOwnSlot(It.Key())) It.RemoveCurrent();
	for (const TPair<FString, FString>& Slot : Profile.Garage[I].Look)
	{
		FString Kind, Target;
		const FCosmeticItem* Item = IsOwnSlot(Slot.Key) && FRobotCosmetics::SplitSlot(Slot.Key, Kind, Target) ? FRobotCosmetics::Find(Data, Slot.Value) : nullptr;
		if (Item && FRobotCosmetics::Fits(Data, *Item, Kind, Target) && FRobotCosmetics::Owned(Data, Profile, *Item, Target, Store)) Out.Add(Slot.Key, Slot.Value);
	}
	return Out;
}

bool FRobotGarage::Equip(const FRobotDuelData& Data, FRobotProfile& Profile, const FString& Id, const FString& Slot, const FString& ItemId, const IRobotEntitlements& Store, FString* OutWhy)
{
	auto Refuse = [OutWhy](const FString& Why) { if (OutWhy) *OutWhy = Why; return false; };
	FRobotGarageRobot* R = RobotOf(Profile, Id);
	if (!R) return Refuse(TEXT("Unknown robot"));
	FString Kind, Target;
	if (!IsOwnSlot(Slot) || !FRobotCosmetics::SplitSlot(Slot, Kind, Target)) return Refuse(TEXT("Unknown slot"));
	if (ItemId.IsEmpty())
	{
		if (R->Look.Remove(Slot) > 0) Changed(true);
		return true;
	}
	const FCosmeticItem* Item = FRobotCosmetics::Find(Data, ItemId);
	if (!Item) return Refuse(TEXT("Unknown item"));
	if (!FRobotCosmetics::Fits(Data, *Item, Kind, Target)) return Refuse(TEXT("Does not fit here"));
	if (!FRobotCosmetics::Owned(Data, Profile, *Item, Target, Store)) return Refuse(FRobotCosmetics::UnlockText(Data, *Item));
	if (R->Look.FindRef(Slot) != ItemId) { R->Look.Add(Slot, ItemId); Changed(true); }
	return true;
}

// ------------------------------------------------------------------ record

bool FRobotGarage::Counts(const FRobotGarageMatch& Match)
{
	return !Match.Robot.IsEmpty() && !Match.bWatch && !Match.bTraining && !Match.bTestDuel && !Match.bScripted;
}

bool FRobotGarage::Record(FRobotProfile& Profile, const FRobotGarageMatch& Match)
{
	if (!Counts(Match)) return false;
	FRobotGarageRobot* R = RobotOf(Profile, Match.Robot);
	if (!R) return false;
	FRobotGarageRecord& Rec = R->Record;
	Rec.Matches = FMath::Min(Rec.Matches + 1, MaxCount);
	Rec.Wins = FMath::Min(Rec.Wins + (Match.bWon ? 1 : 0), Rec.Matches);
	Rec.Kills = FMath::Min(Rec.Kills + FMath::Clamp(Match.Kills, 0, 1000), MaxCount);
	Rec.Parts = FMath::Min(Rec.Parts + FMath::Clamp(Match.Parts, 0, 10000), MaxCount);
	Rec.Damage = FMath::Min<int64>(Rec.Damage + FMath::Clamp<int64>(FMath::RoundToInt64(Match.Damage), 0, 100000000), int64(MaxCount) * 1000);
	Changed(false);
	return true;
}

int32 FRobotGarage::Marks(const FGarageRules& Rules, const FRobotGarageRecord& Record)
{
	return Rules.KillsPerMark > 0 ? FMath::Clamp(Record.Kills / Rules.KillsPerMark, 0, FMath::Max(0, Rules.MaxMarks)) : 0;
}

// ------------------------------------------------------------------ saved build

FString FRobotGarage::StepToken(const FRobotBuildStep& Step)
{
	switch (Step.Kind)
	{
	case FRobotBuildStep::EKind::Gun: return TEXT("gun:") + Step.Slot + TEXT(":") + Step.Id;
	case FRobotBuildStep::EKind::Module: return TEXT("mod:") + Step.Id;
	case FRobotBuildStep::EKind::Mk: return TEXT("mk:") + Step.Id;
	case FRobotBuildStep::EKind::Fuse: return TEXT("fuse:") + Step.Slot + TEXT(":") + Step.A + TEXT("+") + Step.B + TEXT("=") + Step.Id;
	}
	return FString();
}

bool FRobotGarage::ParseStep(const FString& Token, FRobotBuildStep& Out)
{
	Out = FRobotBuildStep();
	FString Kind, Rest;
	if (Token.Len() > 220 || !Token.Split(TEXT(":"), &Kind, &Rest)) return false;
	if (Kind == TEXT("mod") || Kind == TEXT("mk"))
	{
		Out.Kind = Kind == TEXT("mod") ? FRobotBuildStep::EKind::Module : FRobotBuildStep::EKind::Mk;
		Out.Id = Rest;
		return ValidId(Out.Id);
	}
	if (Kind == TEXT("gun"))
	{
		Out.Kind = FRobotBuildStep::EKind::Gun;
		return Rest.Split(TEXT(":"), &Out.Slot, &Out.Id) && ValidId(Out.Slot) && ValidId(Out.Id);
	}
	if (Kind == TEXT("fuse"))
	{
		Out.Kind = FRobotBuildStep::EKind::Fuse;
		FString Recipe, Pair;
		return Rest.Split(TEXT(":"), &Out.Slot, &Recipe) && Recipe.Split(TEXT("="), &Pair, &Out.Id) && Pair.Split(TEXT("+"), &Out.A, &Out.B)
			&& ValidId(Out.Slot) && ValidId(Out.Id) && ValidId(Out.A) && ValidId(Out.B);
	}
	return false;
}

TArray<FString> FRobotGarage::Purchases(const FRobotDuelData& Data, const FWarSide& Before, const FWarSide& After)
{
	TArray<FString> Out;
	// a gun that appeared on a mount: bought, or fused there
	TArray<FString> Mounts;
	After.Lo.Weapons.GetKeys(Mounts);
	Mounts.Sort();
	for (const FString& Mount : Mounts)
	{
		const FString Now = After.Lo.Weapons.FindRef(Mount), Was = Before.Lo.Weapons.FindRef(Mount);
		if (Now.IsEmpty() || Now == Was || !ValidId(Mount) || !ValidId(Now)) continue;
		const FWeaponDef* Def = Data.Weapons.Find(Now);
		if (!Def || !Def->bFused) { Out.Add(StepToken(MakeStep(FRobotBuildStep::EKind::Gun, Mount, Now))); continue; }
		// the recipe: the one that used the gun this mount had, else the first that makes the gun
		const FFusionRecipe* Recipe = nullptr;
		for (const FFusionRecipe& F : Data.Fusions)
		{
			if (F.Result != Now) continue;
			if (!Recipe) Recipe = &F;
			if (!Was.IsEmpty() && (F.A == Was || F.B == Was)) { Recipe = &F; break; }
		}
		if (!Recipe) continue;
		FRobotBuildStep Step = MakeStep(FRobotBuildStep::EKind::Fuse, Mount, Now);
		Step.A = Recipe->A;
		Step.B = Recipe->B;
		Out.Add(StepToken(Step));
	}
	// a module fitted
	for (const FString& Module : After.Lo.Modules)
		if (ValidId(Module) && !Before.Lo.Modules.Contains(Module)) Out.Add(StepToken(MakeStep(FRobotBuildStep::EKind::Module, FString(), Module)));
	// MK levels bought (a module starts at MK1)
	TArray<FString> Modules;
	After.Mk.GetKeys(Modules);
	Modules.Sort();
	for (const FString& Module : Modules)
	{
		if (!ValidId(Module) || !After.Lo.Modules.Contains(Module)) continue;
		const int32 From = Before.Lo.Modules.Contains(Module) ? FMath::Max(1, Before.Mk.FindRef(Module)) : 1;
		const int32 To = FMath::Min(FMath::Max(1, After.Mk.FindRef(Module)), From + 8);
		for (int32 Level = From; Level < To; ++Level) Out.Add(StepToken(MakeStep(FRobotBuildStep::EKind::Mk, FString(), Module)));
	}
	return Out;
}

bool FRobotGarage::SaveBuild(const FRobotDuelData& Data, FRobotProfile& Profile, const FString& Id, const TArray<FString>& Steps)
{
	FRobotGarageRobot* R = RobotOf(Profile, Id);
	if (!R) return false;
	TArray<FString> Clean;
	for (const FString& Token : Steps)
	{
		FRobotBuildStep Step;
		if (Clean.Num() < BuildSteps(Data) && ParseStep(Token, Step)) Clean.Add(StepToken(Step));
	}
	if (Clean != R->Build) { R->Build = MoveTemp(Clean); Changed(false); }
	return true;
}

bool FRobotGarage::Done(const FRobotBuildStep& Step, const FWarSide& Side, int32 MkTarget)
{
	switch (Step.Kind)
	{
	case FRobotBuildStep::EKind::Gun:
	case FRobotBuildStep::EKind::Fuse: return Side.Lo.Weapons.FindRef(Step.Slot) == Step.Id;
	case FRobotBuildStep::EKind::Module: return Side.Lo.Modules.Contains(Step.Id);
	case FRobotBuildStep::EKind::Mk: return Side.Lo.Modules.Contains(Step.Id) && FMath::Max(1, Side.Mk.FindRef(Step.Id)) >= MkTarget;
	}
	return false;
}

bool FRobotGarage::ItemFor(const FRobotDuelData& Data, const FRobotBuildStep& Step, const FWarSide& Side, FWarItem& Out)
{
	switch (Step.Kind)
	{
	case FRobotBuildStep::EKind::Gun: Out = FWarItem::Gun(Step.Slot, Step.Id); return true;
	case FRobotBuildStep::EKind::Module: Out = FWarItem::Mod(Step.Id); return true;
	case FRobotBuildStep::EKind::Mk: Out = FWarItem::MkUp(Step.Id); return true;
	case FRobotBuildStep::EKind::Fuse:
	{
		int32 Recipe = INDEX_NONE;
		for (int32 I = 0; I < Data.Fusions.Num(); ++I)
		{
			const FFusionRecipe& F = Data.Fusions[I];
			if (F.Result != Step.Id) continue;
			if (Recipe == INDEX_NONE) Recipe = I;
			if (F.A == Step.A && F.B == Step.B) { Recipe = I; break; }
		}
		if (Recipe == INDEX_NONE) return false;
		Out = FWarItem::Assemble(Step.Slot, Recipe);
		return true;
	}
	}
	return false;
}

int32 FRobotGarage::NextStep(const FRobotDuelData& Data, const TArray<FString>& Build, const FWarSide& Side, TFunctionRef<FWarQuote(const FWarItem&)> Quote, FWarItem* OutItem, FWarQuote* OutQuote)
{
	TMap<FString, int32> MkSteps; // MK steps seen so far per module: the n-th leads to MK n+1
	for (int32 I = 0; I < Build.Num(); ++I)
	{
		FRobotBuildStep Step;
		if (!ParseStep(Build[I], Step)) continue;
		const int32 MkTarget = Step.Kind == FRobotBuildStep::EKind::Mk ? 1 + ++MkSteps.FindOrAdd(Step.Id) : 0;
		if (Done(Step, Side, MkTarget)) continue;
		FWarItem Item;
		if (!ItemFor(Data, Step, Side, Item)) continue;
		const FWarQuote Q = Quote(Item);
		if (!Q.bOk && !Q.bShort) continue; // the shop does not sell it to this robot now (no such mount, MK at its top...)
		if (OutItem) *OutItem = Item;
		if (OutQuote) *OutQuote = Q;
		return I;
	}
	return INDEX_NONE;
}

FString FRobotGarage::Describe(const FRobotDuelData& Data, const FRobotBuildStep& Step)
{
	auto Gun = [&Data](const FString& Id) { const FWeaponDef* W = Data.Weapons.Find(Id); return FRobotLocale::Tr(W ? W->Name : Id); };
	auto Module = [&Data](const FString& Id) { const FModuleDef* M = Data.Modules.Find(Id); return FRobotLocale::Tr(M ? M->Name : Id); };
	switch (Step.Kind)
	{
	case FRobotBuildStep::EKind::Gun: return FRobotLocale::Format(TEXT("%s: %s"), *FRobotLocale::Tr(MountName(Step.Slot)), *Gun(Step.Id)).Text;
	case FRobotBuildStep::EKind::Module: return FRobotLocale::Format(TEXT("Module: %s"), *Module(Step.Id)).Text;
	case FRobotBuildStep::EKind::Mk: return FRobotLocale::Format(TEXT("%s: next MK"), *Module(Step.Id)).Text;
	case FRobotBuildStep::EKind::Fuse: return FRobotLocale::Format(TEXT("Fuse %s (%s)"), *Gun(Step.Id), *FRobotLocale::Tr(MountName(Step.Slot))).Text;
	}
	return FString();
}

// ------------------------------------------------------------------ the person at this PC

TArray<FRobotGaragePick> FRobotGarage::LocalPicks(const UObject* Context)
{
	const FRobotDuelData* D = LoadedData(Context);
	URobotProfileSubsystem* ProfileSystem = URobotProfileSubsystem::Get(Context);
	if (FRobotRewards::Blocked() || !D || !ProfileSystem) return TArray<FRobotGaragePick>(); // scripted runs keep their pictures the same
	return Picks(*D, ProfileSystem->Profile());
}

void FRobotGarage::Offer(ARobotDuelGameMode* G)
{
	if (!G || G->bClientPresentation) return;
	FSession& S = Session();
	if (S.Offered.Get() == G && S.OfferedRevision == Revision) return;
	if (!LoadedData(G) && !FRobotRewards::Blocked()) return; // try again once the data is in
	S.Offered = G;
	S.OfferedRevision = Revision;
	TArray<FRobotGaragePick> Picks = LocalPicks(G);
	if (Picks != G->GaragePicks) G->GaragePicks = MoveTemp(Picks);
	if (!G->PlayerGarage.IsEmpty() && !G->GaragePicks.ContainsByPredicate([G](const FRobotGaragePick& P) { return P.Id == G->PlayerGarage; }))
		G->PlayerGarage.Reset(); // deleted: the preset it was built on stays chosen
}

FString FRobotGarage::LocalRobot(const UObject* Context)
{
	const UWorld* World = Context ? Context->GetWorld() : nullptr;
	URobotProfileSubsystem* ProfileSystem = URobotProfileSubsystem::Get(Context);
	if (!World || !ProfileSystem || FRobotRewards::Blocked()) return FString();
	FString Id;
	if (World->GetNetMode() == NM_Client)
	{
		// a client: the robot it picked in the host's lobby, while its seat still has that robot's preset
		const FSession& S = Session();
		const ARobotNetGameState* GS = ARobotNetGameState::Get(Context);
		const APlayerController* PC = World->GetFirstPlayerController();
		const int32 Mine = GS && PC ? GS->SlotOf(PC->PlayerState) : INDEX_NONE;
		if (S.ClientChoice.IsEmpty() || !GS || !GS->Slots.IsValidIndex(Mine) || GS->Slots[Mine].Preset != S.ClientPreset) return FString();
		Id = S.ClientChoice;
	}
	else
	{
		const ARobotDuelGameMode* G = ARobotDuelGameMode::View(Context);
		const FRobotGaragePick* Pick = G && !G->bTestDuel && !G->IsWatchMode() ? G->PlayerGaragePick() : nullptr;
		if (!Pick) return FString();
		Id = Pick->Id;
	}
	return Find(ProfileSystem->Profile(), Id) != INDEX_NONE ? Id : FString();
}

bool FRobotGarage::LocalPlate(const UObject* Context, FString& OutName, int32& OutMarks)
{
	OutName.Reset();
	OutMarks = 0;
	const FString Id = LocalRobot(Context);
	const FRobotDuelData* D = LoadedData(Context);
	URobotProfileSubsystem* ProfileSystem = URobotProfileSubsystem::Get(Context);
	if (Id.IsEmpty() || !D || !ProfileSystem) return false;
	const FRobotProfile& Profile = ProfileSystem->Profile();
	const int32 I = Find(Profile, Id);
	if (I == INDEX_NONE) return false;
	OutName = Profile.Garage[I].Name;
	OutMarks = Marks(D->Garage, Profile.Garage[I].Record);
	return !OutName.IsEmpty();
}

void FRobotGarage::Observe(ARobotDuelGameMode* G)
{
	if (!G || FRobotRewards::Blocked()) return;
	FSession& S = Session();
	if (!S.bHooked) { S.bHooked = true; ARobotDuelGameMode::OnLocalReward.AddStatic(&OnReward); }
	Offer(G);
	if (S.Mode.Get() != G)
	{
		S.Mode = G;
		S.State = ERobotMatchState::Menu;
		S.Robot.Reset(); S.Name.Reset(); S.Build.Reset(); S.Bought.Reset();
		S.bSide = false;
	}
	const ERobotMatchState Was = S.State;
	S.State = G->State;
	if (G->State == ERobotMatchState::Menu)
	{
		if (Was != ERobotMatchState::Menu) { S.Robot.Reset(); S.Name.Reset(); S.Build.Reset(); }
		S.bSide = false;
		return;
	}
	if (G->State == ERobotMatchState::Countdown && Was != ERobotMatchState::Countdown) BeginMatch(G, S); // a new match, a rematch too
	if (G->State == ERobotMatchState::Over)
	{
		if (Was != ERobotMatchState::Over && G->War && S.Bought.Num()) { S.LastBought = S.Bought; S.LastRobot = S.Robot; }
		return;
	}
	WatchShop(G, S);
}

const TArray<FString>& FRobotGarage::BuildInPlay() { return Session().Build; }
FString FRobotGarage::NameInPlay() { return Session().Name; }
const TArray<FString>& FRobotGarage::LastPurchases() { return Session().LastBought; }
FString FRobotGarage::LastPurchasesRobot() { return Session().LastRobot; }

void FRobotGarage::StepClient(ARobotPlayerController* PC, int32 Dir)
{
	const ARobotNetGameState* GS = PC ? ARobotNetGameState::Get(PC) : nullptr;
	const int32 Mine = GS ? GS->SlotOf(PC->PlayerState) : INDEX_NONE;
	if (!Dir || !GS || !GS->Slots.IsValidIndex(Mine)) return;
	FSession& S = Session();
	const TArray<FRobotGaragePick> Picks = LocalPicks(PC);
	const int32 Presets = URobotDuelDataSubsystem::D(PC).Presets.Num();
	const int32 Preset = GS->Slots[Mine].Preset;
	const int32 At = ChoiceIndex(Picks, Presets, S.ClientPreset == Preset ? S.ClientChoice : FString(), Preset);
	int32 NewPreset = -1;
	FString Garage;
	ChoiceAt(Picks, Presets, At + Dir, NewPreset, Garage);
	const FRobotGaragePick* Pick = Picks.FindByPredicate([&Garage](const FRobotGaragePick& P) { return P.Id == Garage; });
	S.ClientChoice = Pick ? Pick->Id : FString();
	S.ClientPreset = NewPreset;
	// the host is told what to show: the preset, the name and the marks. It keeps nothing of the garage itself.
	PC->ServerPickRobot(NewPreset, Pick ? Pick->Name : FString(), uint8(Pick ? FMath::Clamp(Pick->Marks, 0, 255) : 0));
	++FRobotCosmetics::Revision; // the look follows the robot
}
