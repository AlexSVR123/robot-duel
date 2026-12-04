#include "RobotCodex.h"

#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotMenuSession.h"
#include "RobotPawn.h"
#include "RobotProfile.h"
#include "RobotRewards.h"
#include "Engine/World.h"

FString FRobotCodex::RecipeKey(const FFusionRecipe& Recipe)
{
	return Recipe.A + TEXT("+") + Recipe.B + TEXT("=") + Recipe.Result;
}

bool FRobotCodex::HasGun(const FRobotProfile& Profile, const FString& Gun)
{
	const FString Tail = TEXT("=") + Gun;
	for (const FString& Entry : Profile.Codex) if (Entry == Gun || Entry.EndsWith(Tail, ESearchCase::CaseSensitive)) return true;
	return false;
}

bool FRobotCodex::HasRecipe(const FRobotProfile& Profile, const FFusionRecipe& Recipe)
{
	return Profile.Codex.Contains(RecipeKey(Recipe));
}

int32 FRobotCodex::GunCount(const FRobotDuelData& Data)
{
	int32 N = 0;
	for (const TPair<FString, FWeaponDef>& W : Data.Weapons) N += W.Value.bFused ? 1 : 0;
	return N;
}

int32 FRobotCodex::GunsBuilt(const FRobotDuelData& Data, const FRobotProfile& Profile)
{
	int32 N = 0;
	for (const TPair<FString, FWeaponDef>& W : Data.Weapons) N += W.Value.bFused && HasGun(Profile, W.Key) ? 1 : 0;
	return N;
}

int32 FRobotCodex::RecipesBuilt(const FRobotDuelData& Data, const FRobotProfile& Profile)
{
	int32 N = 0;
	for (const FFusionRecipe& F : Data.Fusions) N += HasRecipe(Profile, F) ? 1 : 0;
	return N;
}

const FCodexBranch* FRobotCodex::BranchOf(const FRobotDuelData& Data, const FString& Gun)
{
	for (const FCodexBranch& B : Data.Codex.Branches) if (B.Guns.Contains(Gun)) return &B;
	return nullptr;
}

int32 FRobotCodex::BranchBuilt(const FRobotProfile& Profile, const FCodexBranch& Branch)
{
	int32 N = 0;
	for (const FString& Gun : Branch.Guns) N += HasGun(Profile, Gun) ? 1 : 0;
	return N;
}

bool FRobotCodex::Record(const FRobotDuelData& Data, FRobotProfile& Profile, const FString& Gun, int32 Recipe, TArray<FString>* OutNew)
{
	const FWeaponDef* Def = Data.Weapons.Find(Gun);
	if (!Def || !Def->bFused) return false;
	const bool bHadGun = HasGun(Profile, Gun);
	bool bChanged = false;
	if (Data.Fusions.IsValidIndex(Recipe) && Data.Fusions[Recipe].Result == Gun)
	{
		const FString Key = RecipeKey(Data.Fusions[Recipe]);
		if (!Profile.Codex.Contains(Key))
		{
			Profile.Codex.Remove(Gun); // the recipe entry says the same and more
			Profile.Codex.Add(Key);
			bChanged = true;
		}
	}
	else if (!bHadGun) { Profile.Codex.Add(Gun); bChanged = true; }
	if (!bHadGun && OutNew)
	{
		OutNew->AddUnique(Gun);
		if (const FCodexBranch* Branch = BranchOf(Data, Gun))
			if (BranchBuilt(Profile, *Branch) == Branch->Guns.Num()) OutNew->AddUnique(TEXT("branch:") + Branch->Id);
	}
	return bChanged;
}

FString FRobotCodex::Describe(const FRobotDuelData& Data, const FString& Entry, FString& OutGun)
{
	OutGun.Reset();
	if (Entry.StartsWith(TEXT("branch:")))
	{
		const FString Id = Entry.Mid(7);
		for (const FCodexBranch& B : Data.Codex.Branches)
			if (B.Id == Id)
			{
				if (B.Guns.Num()) OutGun = B.Guns.Last();
				return FString::Printf(TEXT("%s complete%s"), *B.Name, B.RewardName.IsEmpty() ? TEXT("") : *(TEXT(": ") + B.RewardName));
			}
		return FString();
	}
	const FWeaponDef* Def = Data.Weapons.Find(Entry);
	if (!Def) return FString();
	OutGun = Entry;
	return FString::Printf(TEXT("New in the codex: %s (tier%s)"), *Def->Name, *URobotDuelDataSubsystem::TierLabel(Def->FuseTier));
}

// ------------------------------------------------------------------ recording on the player's own PC

namespace
{
	/** What Observe remembers between frames. One person plays on one PC, so one copy is enough. */
	struct FWatch
	{
		TWeakObjectPtr<ARobotDuelGameMode> Mode;
		TWeakObjectPtr<const ARobotPawn> Robot;
		ERobotMatchState State = ERobotMatchState::Menu;
		/** slot -> gun id, as last seen on the player's robot */
		TMap<FString, FString> Guns;
		/** guns already handled this session, so the profile is searched once per gun */
		TSet<FString> Seen;
		/** new entries of the match in progress, for its results screen */
		TArray<FString> New;
		int32 Request = INDEX_NONE;
		double RequestAt = -100.;
		bool bHooked = false;
	};
	FWatch& Watch() { static FWatch W; return W; }

	void OnReward(ARobotDuelGameMode* G, FRobotProfile&, FRobotMatchSummary& Summary)
	{
		FWatch& W = Watch();
		if (W.Mode.Get() == G) Summary.NewCodex = W.New;
		W.New.Reset();
	}

	int32 RecipeBehind(const ARobotDuelGameMode* G, const FRobotDuelData& D, const FWatch& W, const ARobotPawn& Me, const FString& Gun, double Now)
	{
		auto Is = [&](int32 I) { return D.Fusions.IsValidIndex(I) && D.Fusions[I].Result == Gun; };
		// 1. the fusion the player just asked the shop for
		if (Now - W.RequestAt < 20. && Is(W.Request)) return W.Request;
		// 2. the two hand guns the robot carried before
		const FString* L = W.Guns.Find(TEXT("armL"));
		const FString* R = W.Guns.Find(TEXT("armR"));
		if (L && R)
			for (int32 I = 0; I < D.Fusions.Num(); ++I)
				if (Is(I) && ((D.Fusions[I].A == *L && D.Fusions[I].B == *R) || (D.Fusions[I].A == *R && D.Fusions[I].B == *L))) return I;
		// 3. a duel: the recipe chosen in the match setup
		if (!G->War)
		{
			const int32 Set = Me.Team == 0 ? G->BlueFusion : G->RedFusion;
			if (Set >= 2 && Is(Set - 2)) return Set - 2;
			const int32 Shown = Me.Team == 0 ? G->ShownA : G->ShownB;
			if (D.Presets.IsValidIndex(Shown))
				if (const FFusionRecipe* F = G->PickFusion(D.Presets[Shown].Loadout, Me.Team))
					if (F->Result == Gun) return int32(F - D.Fusions.GetData());
		}
		// 4. the gun has only one recipe
		int32 Only = INDEX_NONE, Count = 0;
		for (int32 I = 0; I < D.Fusions.Num(); ++I) if (Is(I)) { Only = I; ++Count; }
		return Count == 1 ? Only : INDEX_NONE;
	}
}

void FRobotCodex::NoteRequest(const UObject* Context, int32 Recipe)
{
	const UWorld* World = Context ? Context->GetWorld() : nullptr;
	if (!World) return;
	Watch().Request = Recipe;
	Watch().RequestAt = World->GetRealTimeSeconds();
}

void FRobotCodex::Observe(ARobotDuelGameMode* G)
{
	if (!G || FRobotRewards::Blocked()) return;
	FWatch& W = Watch();
	if (!W.bHooked) { W.bHooked = true; ARobotDuelGameMode::OnLocalReward.AddStatic(&OnReward); }
	if (W.Mode.Get() != G) { W.Mode = G; W.Robot = nullptr; W.Guns.Reset(); W.New.Reset(); W.State = ERobotMatchState::Menu; }
	const ERobotMatchState Was = W.State;
	W.State = G->State;
	if (G->State == ERobotMatchState::Menu) { W.Robot = nullptr; W.Guns.Reset(); return; }
	if (G->State == ERobotMatchState::Countdown && Was != ERobotMatchState::Countdown) { W.New.Reset(); W.Guns.Reset(); W.Robot = nullptr; } // a new match
	if (G->State == ERobotMatchState::Over || G->IsWatchMode() || G->IsPlayerSpectating() || RobotMenuSession::Active(G) || G->bTestDuel) return;
	const ARobotPawn* Me = G->LocalRobot();
	URobotDuelDataSubsystem* DataSystem = URobotDuelDataSubsystem::Get(G);
	URobotProfileSubsystem* ProfileSystem = URobotProfileSubsystem::Get(G);
	if (!Me || !DataSystem || !DataSystem->IsLoaded() || !ProfileSystem) return;
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(G);

	TMap<FString, FString> Now;
	for (const FRobotWeapon& Gun : Me->Weapons) if (!Gun.Fit.Id.IsEmpty()) Now.Add(Gun.Fit.Slot, Gun.Fit.Id);
	if (Now.IsEmpty()) return; // a client's robot before its loadout arrives
	bool bSame = W.Robot.Get() == Me && Now.Num() == W.Guns.Num();
	if (bSame) for (const TPair<FString, FString>& Pair : Now) if (W.Guns.FindRef(Pair.Key) != Pair.Value) { bSame = false; break; }
	if (bSame) return;

	const double Time = G->GetWorld()->GetRealTimeSeconds();
	bool bChanged = false;
	for (const TPair<FString, FString>& Pair : Now)
	{
		const FWeaponDef* Def = D.Weapons.Find(Pair.Value);
		if (!Def || !Def->bFused || W.Guns.FindRef(Pair.Key) == Pair.Value) continue;
		const int32 Recipe = RecipeBehind(G, D, W, *Me, Pair.Value, Time);
		const FString Key = Pair.Value + TEXT("#") + FString::FromInt(Recipe);
		if (W.Seen.Contains(Key)) continue;
		W.Seen.Add(Key);
		bChanged |= Record(D, ProfileSystem->Profile(), Pair.Value, Recipe, &W.New);
	}
	W.Robot = Me;
	W.Guns = MoveTemp(Now);
	if (bChanged) ProfileSystem->Save();
}
