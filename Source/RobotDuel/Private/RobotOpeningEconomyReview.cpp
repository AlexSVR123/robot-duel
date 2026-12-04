#include "RobotOpeningLoadout.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotModules.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

#if !UE_BUILD_SHIPPING
namespace
{
void Freeze(ARobotDuelGameMode& Game)
{
	Game.SetActorTickEnabled(false);
	if (Game.War) Game.War->SetActorTickEnabled(false);
	for (ARobotPawn* Robot : Game.Robots) if (Robot)
	{
		Robot->SetActorTickEnabled(false);
		if (auto* Controller = Robot->GetController()) Controller->SetActorTickEnabled(false);
		if (auto* Modules = URobotModuleComponent::Of(Robot)) Modules->SetComponentTickEnabled(false);
	}
}

void Run(const TArray<FString>& Args, UWorld* World)
{
	FString Profile;
	if (!World || World->GetNetMode() != NM_Standalone
		|| !FParse::Value(FCommandLine::Get(), TEXT("RDProfileDir="), Profile) || Profile.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("OPENING_ECONOMY_REJECTED: use an offline disposable process with -RDProfileDir=<scratch>"));
		return;
	}
	auto* Game = World->GetAuthGameMode<ARobotDuelGameMode>();
	if (!Game) return;
	int32 Passed = 0, Failed = 0;
	auto Check = [&](bool Ok, const TCHAR* Label)
	{
		Ok ? ++Passed : ++Failed;
		UE_LOG(LogTemp, Display, TEXT("OPENING_ECONOMY_TEST %s: %s"), Ok ? TEXT("PASS") : TEXT("FAIL"), Label);
	};
	const auto& Data = URobotDuelDataSubsystem::D(World);
	const bool WasTest = Game->bTestDuel, WasTicking = Game->IsActorTickEnabled();
	auto* Player = World->GetFirstPlayerController();
	const bool WasPlayerTicking = Player && Player->IsActorTickEnabled();
	Game->EnterMenu(); Game->bTestDuel = true;
	Game->SetMode(ERobotMatchMode::Team3v3); Game->SetMapChoice(1);
	Game->bUseCustomLoadouts = true;
	FRobotLoadout Frame; Frame.Chassis = TEXT("brawler"); Frame.Legs = TEXT("walker");
	Frame.Reactor = TEXT("standard"); Frame.Armor = TEXT("light");
	Game->PlayerLoadout = Game->EnemyLoadout = Frame;
	Game->StartMatch(); Freeze(*Game);
	auto* War = Game->War.Get();
	Check(War && Game->Robots.Num() == 6 && War->OpeningPurchasePhase(), TEXT("real 3v3 begins in opening preparation"));
	if (War && Game->Robots.Num() == 6)
	{
		bool Funding = true, Pads = true;
		for (int32 I = 0; I < 6; ++I)
		{
			const auto& Side = War->Economy(I);
			Funding &= Side.Credits == Data.War.OpeningCredits && Side.Earned == 0.f
				&& Side.Lo.Weapons.Num() == 1 && Side.Lo.Weapons.FindRef(TEXT("armL")) == TEXT("basicMg");
			Pads &= War->CanUseArmory(Game->Robots[I]);
		}
		Check(Funding, TEXT("human and five AI start with equal independent grants and one free MG"));
		Check(Pads, TEXT("all original deployment pads, including wings outside the repair circle, allow preparation purchases"));
		const auto Points = War->PointProg;
		War->Tick(.5f); Freeze(*Game);
		bool AiBought = true, Frozen = War->T == 0.f && War->Loot.IsEmpty() && War->Drops.IsEmpty() && War->PointProg == Points;
		TArray<float> Balances;
		for (int32 I = 0; I < 6; ++I)
		{
			const auto& Side = War->Economy(I); Balances.Add(Side.Credits);
			Frozen &= Side.Earned == 0.f && Side.Rate == 0.f;
			if (I > 0) AiBought &= Side.bOpeningBought && Side.Credits >= 0.f && Side.Credits <= Data.War.OpeningCredits;
		}
		Check(Frozen, TEXT("preparation advances no battle time, income, capture, field loot or supply drops"));
		Check(AiBought && War->Economy(0).Credits == Data.War.OpeningCredits,
			TEXT("AI receives one legal preparation shop visit while a human can save the entire grant"));
		War->Tick(.5f); Freeze(*Game);
		bool Once = true;
		for (int32 I = 0; I < 6; ++I) Once &= War->Economy(I).Credits == Balances[I];
		Check(Once, TEXT("repeated preparation ticks neither regrant credits nor repeat AI spending"));
		War->ToggleShop();
		Check(War->bShopOpen && !War->bHangar, TEXT("B at the opening base opens weapons rather than the hire hangar"));
		const auto Buy = War->Buy(0, FWarItem::Gun(TEXT("armR"), TEXT("mg"))); Freeze(*Game);
		Check(Buy.bOk && Buy.Cost == Data.War.Prices.Weapons.FindRef(TEXT("mg"))
			&& War->Economy(0).Credits == Data.War.OpeningCredits - Buy.Cost
			&& Game->Robots[0]->Loadout.Weapons.FindRef(TEXT("armL")) == TEXT("basicMg")
			&& Game->Robots[0]->Loadout.Weapons.FindRef(TEXT("armR")) == TEXT("mg"),
			TEXT("an actual purchase fills the free hand, spends one wallet and retains the starter"));
		const auto Replace = War->Buy(0, FWarItem::Gun(TEXT("armL"), TEXT("flamer"))); Freeze(*Game);
		Check(Replace.bOk && Replace.Cost == Data.War.Prices.Weapons.FindRef(TEXT("flamer")),
			TEXT("replacing the free starter grants no manufactured trade-in credits"));
		const float Retained = War->Economy(0).Credits;
		const auto Repeat = War->Buy(0, FWarItem::Gun(TEXT("armL"), TEXT("flamer")));
		Check(!Repeat.bOk && War->Economy(0).Credits == Retained, TEXT("repeated fitted-item requests cannot spend or refund twice"));
		War->SwapRobot(0, false); Freeze(*Game);
		Check(War->Economy(0).Credits == Retained && Game->Robots[0]->Loadout.Weapons.FindRef(TEXT("armR")) == TEXT("mg"),
			TEXT("actual refit preserves spent money and purchased equipment"));
		War->SwapRobot(0, true); Freeze(*Game);
		Check(War->Economy(0).Credits == Retained && Game->Robots[0]->Loadout.Weapons.FindRef(TEXT("armL")) == TEXT("flamer"),
			TEXT("actual respawn preserves the remaining wallet and does not repeat the grant"));
		Game->Countdown = 0.f; Game->Tick(.016f);
		Check(Game->State == ERobotMatchState::Fight && !War->OpeningPurchasePhase(), TEXT("the preparation ends at the normal fight transition"));
		Game->StartMatch(); Freeze(*Game); War = Game->War.Get();
		Check(War && War->Economy(0).Credits == Data.War.OpeningCredits
			&& War->Economy(0).Lo.Weapons.Num() == 1 && War->Economy(0).Earned == 0.f,
			TEXT("a new match resets purchases and grants exactly one fresh budget"));
	}
	Game->EnterMenu(); Game->SetMode(ERobotMatchMode::VsAI); Game->StartMatch(); Freeze(*Game);
	War = Game->War.Get();
	if (War)
	{
		Game->Countdown = 0.f; Game->Tick(.016f); War->T = 1.f;
		War->Sides[0].Kills = 1; War->Sides[0].Credits = 100000.f;
		const auto Hire = War->Hire(0, 0); Freeze(*Game);
		Check(Hire.bOk && Game->Robots.IsValidIndex(2) && Game->Robots[2]
			&& War->Economy(2).Credits == FRobotOpeningLoadout::Credits(Data.War, ERobotWarEntry::Hired)
			&& War->Economy(2).Credits < Data.War.OpeningCredits && War->Economy(2).bOpeningBought,
			TEXT("a later paid recruit keeps the separate 150-credit wallet without a new opening grant"));
	}
	else Check(false, TEXT("original War mode exists for the recruit check"));
	Game->EnterMenu(); Game->bTestDuel = WasTest; Game->SetActorTickEnabled(WasTicking);
	if (Player) Player->SetActorTickEnabled(WasPlayerTicking);
	UE_LOG(LogTemp, Display, TEXT("OPENING_ECONOMY_COMPLETE passed=%d failed=%d physical_input=0 online=0"), Passed, Failed);
	if (Args.Contains(TEXT("quit"))) FPlatformMisc::RequestExit(false);
}
FAutoConsoleCommandWithWorldAndArgs Command(TEXT("rd.OpeningEconomyReview"),
	TEXT("Disposable offline runtime: original funding, prep AI/freeze, actual purchases/refits/respawns/restart and later recruits. [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
