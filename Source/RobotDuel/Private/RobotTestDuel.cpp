// Test duels: a fixed robot from the core kit (DATA.kitPresets) on each side, on a named layout of the duel arena
// (DATA.arenaLayouts), with nothing that changes a robot between its spawn and the result: no perks, no fusion, every
// item on the basic grade. Nothing is paid and the profile is not written (FRobotRewards, FRobotCodex check bTestDuel).
// The test duel borrows the menu's match setup the way a contract does and EnterMenu gives it back; a rematch keeps it.
// Offline only: an online match always plays the classic arena. See docs/TACTICS.md.
#include "RobotDuelGameMode.h"
#include "RobotArenaLayout.h"
#include "RobotCombat.h"
#include "RobotDuelData.h"
#include "RobotMenuSession.h"
#include "RobotOnline.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

namespace RobotTestDuel
{
	/** The menu's own match setup, kept while a test duel borrows it. */
	struct FSaved
	{
		TWeakObjectPtr<ARobotDuelGameMode> Owner;
		ERobotMatchMode Mode = ERobotMatchMode::VsAI;
		int32 Map = 0, BlueGear = 0, RedGear = 0, BlueFusion = 1, RedFusion = 1;
		FString Layout, Skill;
		bool bCustom = false;
		FRobotLoadout Player, Enemy;
	};
	FSaved GSaved;

	void SetMapFlags(ARobotDuelGameMode* G, int32 Map)
	{
		// the flags only: StartMatch and EnterMenu build the arena for them (as RobotContracts.cpp does)
		G->bLargeMap = Map != 0; G->bCityMap = Map == 2; G->bVillageMap = Map == 3; G->bWinterMap = Map == 4;
		G->bDesertMap = Map == 5; G->bTropicalMap = Map == 6; G->bMarsMap = Map == 7;
	}

	void Refuse(ARobotDuelGameMode* G, const TCHAR* Why)
	{
		UE_LOG(LogTemp, Display, TEXT("TEST_DUEL refused: %s"), Why);
		if (URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(G)) if (G->IsOnlineHost()) On->Status = Why;
	}
}

const FMapDef& ARobotDuelGameMode::ArenaDef() const
{
	return FRobotArenaLayout::InPlay(URobotDuelDataSubsystem::D(this), ArenaLayout, bClientPresentation || IsOnlineHost());
}

FString ARobotDuelGameMode::KitName(int32 Index) const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	return D.KitPresets.IsValidIndex(Index) ? D.KitPresets[Index].Name : FString(TEXT("?"));
}

bool ARobotDuelGameMode::StartTestDuel(ERobotMatchMode InMode, const FString& Layout, int32 BlueKit, int32 RedKit, const FString& Skill)
{
	using namespace RobotTestDuel;
	if (bClientPresentation) return false;
	if (IsOnlineHost()) { Refuse(this, TEXT("Test duels are offline only: an online match always plays the classic arena.")); return false; }
	if (State != ERobotMatchState::Menu || ContractRung != INDEX_NONE || RobotMenuSession::Active(this)) { Refuse(this, TEXT("not in the menu")); return false; }
	const URobotDuelDataSubsystem* DataSystem = URobotDuelDataSubsystem::Get(this);
	if (!DataSystem || !DataSystem->IsLoaded()) { Refuse(this, TEXT("no data")); return false; }
	const FRobotDuelData& D = DataSystem->GetData();
	if (!FRobotArenaLayout::Has(D, Layout)) { Refuse(this, TEXT("unknown layout")); return false; }
	if (!D.KitPresets.IsValidIndex(BlueKit) || !D.KitPresets.IsValidIndex(RedKit)) { Refuse(this, TEXT("unknown kit robot")); return false; }
	if (!D.Ai.Contains(Skill)) { Refuse(this, TEXT("unknown bot level")); return false; }
	const bool bOneVsOne = InMode == ERobotMatchMode::VsAI || InMode == ERobotMatchMode::Watch;
	const bool bTeams = InMode == ERobotMatchMode::Team3v3 || InMode == ERobotMatchMode::Team3v3Watch || InMode == ERobotMatchMode::Team5v5 || InMode == ERobotMatchMode::Team5v5Watch;
	if (!bOneVsOne && !bTeams) { Refuse(this, TEXT("not a duel mode")); return false; }

	if (GSaved.Owner.Get() != this)
	{
		GSaved = FSaved();
		GSaved.Owner = this;
		GSaved.Mode = Mode; GSaved.Map = MapChoice(); GSaved.Layout = ArenaLayout; GSaved.Skill = Difficulty;
		GSaved.BlueGear = BlueGear; GSaved.RedGear = RedGear; GSaved.BlueFusion = BlueFusion; GSaved.RedFusion = RedFusion;
		GSaved.bCustom = bUseCustomLoadouts; GSaved.Player = PlayerLoadout; GSaved.Enemy = EnemyLoadout;
	}

	Mode = InMode;
	SetMapFlags(this, 0);
	ArenaLayout = FRobotArenaLayout::IsClassic(Layout) ? FString() : Layout;
	Difficulty = Skill;
	BlueGear = RedGear = 0; // every item on the basic grade, level 0, MK 1
	BlueFusion = RedFusion = 0; // and PickFusion gives no merged gun in a test duel either
	bUseCustomLoadouts = true;
	PlayerLoadout = D.KitPresets[BlueKit].Loadout;
	EnemyLoadout = D.KitPresets[RedKit].Loadout;
	TestKitInPlay[0] = BlueKit; TestKitInPlay[1] = RedKit;
	bTestDuel = true;
	StartMatch();
	if (State == ERobotMatchState::Menu || !bTestDuel)
	{
		// the match could not start: put the menu's setup back and rebuild the menu's arena
		// (StartMatch's own way out through EnterMenu has done both already)
		if (bTestDuel) EnterMenu();
		return false;
	}
	UE_LOG(LogTemp, Display, TEXT("TEST_DUEL start layout=%s blue_kit=%s red_kit=%s skill=%s"), *FRobotArenaLayout::Name(D, Layout), *D.KitPresets[BlueKit].Id, *D.KitPresets[RedKit].Id, *Skill);
	return true;
}

bool ARobotDuelGameMode::RestartTestDuel(int32 BlueKit, int32 RedKit, const FString& BlueSkill, const FString& RedSkill)
{
	if (bClientPresentation || IsOnlineHost() || !bTestDuel || State == ERobotMatchState::Menu) return false;
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	if (!D.KitPresets.IsValidIndex(BlueKit) || !D.KitPresets.IsValidIndex(RedKit) || !D.Ai.Contains(BlueSkill) || !D.Ai.Contains(RedSkill)) return false;
	PlayerLoadout = D.KitPresets[BlueKit].Loadout;
	EnemyLoadout = D.KitPresets[RedKit].Loadout;
	TestKitInPlay[0] = BlueKit; TestKitInPlay[1] = RedKit;
	BlueDifficulty = BlueSkill;
	Difficulty = RedSkill;
	StartMatch(); // same layout: EnsureArena only resets the props
	if (State == ERobotMatchState::Menu || !bTestDuel) return false;
	UE_LOG(LogTemp, Verbose, TEXT("TEST_DUEL restart blue_kit=%s red_kit=%s skill=%s/%s"), *D.KitPresets[BlueKit].Id, *D.KitPresets[RedKit].Id, *BlueSkill, *RedSkill);
	return true;
}

void ARobotDuelGameMode::EndTestDuel()
{
	using namespace RobotTestDuel;
	bTestDuel = false;
	TestKitInPlay[0] = TestKitInPlay[1] = INDEX_NONE;
	if (GSaved.Owner.Get() != this) return;
	Mode = GSaved.Mode;
	SetMapFlags(this, GSaved.Map);
	ArenaLayout = GSaved.Layout; Difficulty = GSaved.Skill;
	BlueGear = GSaved.BlueGear; RedGear = GSaved.RedGear; BlueFusion = GSaved.BlueFusion; RedFusion = GSaved.RedFusion;
	bUseCustomLoadouts = GSaved.bCustom; PlayerLoadout = GSaved.Player; EnemyLoadout = GSaved.Enemy;
	GSaved = FSaved();
}

#if !UE_BUILD_SHIPPING
namespace RobotTestDuel
{
	/** rd.TestDuel [layout=proving] [blue=<kit id or number>] [red=<kit id or number>] [skill=normal] [watch]:
	 *  start a test duel from the menu (reviews and playtests; the Workshop page starts the same thing). */
	void TestDuelCmd(const TArray<FString>& Args, UWorld* W)
	{
		ARobotDuelGameMode* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
		if (!G) return;
		const FRobotDuelData& D = URobotDuelDataSubsystem::D(G);
		FString Layout = G->TestLayout, Skill = G->TestSkill;
		int32 Blue = G->TestBlueKit, Red = G->TestRedKit;
		bool bWatch = false;
		for (const FString& A : Args)
		{
			FString Key, Value;
			if (!A.Split(TEXT("="), &Key, &Value)) { bWatch |= A == TEXT("watch"); continue; }
			if (Key == TEXT("layout")) Layout = Value;
			else if (Key == TEXT("skill")) Skill = Value;
			else if (Key == TEXT("blue")) Blue = FRobotArenaLayout::KitIndex(D, Value);
			else if (Key == TEXT("red")) Red = FRobotArenaLayout::KitIndex(D, Value);
		}
		if (G->State != ERobotMatchState::Menu) G->EnterMenu();
		const bool bOk = G->StartTestDuel(bWatch ? ERobotMatchMode::Watch : ERobotMatchMode::VsAI, Layout, Blue, Red, Skill);
		UE_LOG(LogTemp, Display, TEXT("TEST_DUEL command ok=%d"), bOk ? 1 : 0);
	}
	FAutoConsoleCommandWithWorldAndArgs TestDuelCommand(TEXT("rd.TestDuel"), TEXT("Start a test duel: [layout=proving] [blue=<kit id|N>] [red=<kit id|N>] [skill=easy|normal|hard] [watch]."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&TestDuelCmd));
}
#endif
