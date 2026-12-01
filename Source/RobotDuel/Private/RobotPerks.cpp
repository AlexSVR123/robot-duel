// Perks, ported from the prototype's perkOffer / beginPerks / pickPerk / finishPerks and the war's perk rounds:
//   - duel start: each robot is offered 1 of 3 random modules it does not have, at DATA.rules.perk.mk, for this
//     battle only. AI pilots pick at random. The player picks with a click or 1 / 2 / 3 within the time limit;
//     no pick = the pilot starts with +30% health. The countdown waits for the pick.
//   - salvage war: every DATA.war.perkEvery seconds a perk round (MK1, then MK2, then MK3), kept for the rest of
//     the war and through respawns. The fight goes on while you choose; skipping pays DATA.war.perkSkipCredits.
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotDuelData.h"
#include "RobotSound.h"
#include "RobotWar.h"
#include "RobotPlayerController.h"
#include "RobotNet.h"

namespace
{
	const FLinearColor PerkGold(1.f, 0.88f, 0.54f);
}

TArray<FString> ARobotDuelGameMode::PerkOffer(const ARobotPawn* R) const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	TArray<FString> Ids;
	if (!R) return Ids;
	for (const TPair<FString, FModuleDef>& M : D.Modules) if (M.Value.Mk.Num() && !R->Stats.Mod(*M.Key)) Ids.Add(M.Key);
	for (int32 i = Ids.Num() - 1; i > 0; --i) Ids.Swap(i, FMath::RandRange(0, i));
	Ids.SetNum(FMath::Min(Ids.Num(), FMath::Max(1, D.Rules.Perk.Choices)));
	return Ids;
}

void ARobotDuelGameMode::BeginDuelPerks()
{
	if(IsOnlineHost()){BeginOnlinePerks(false,URobotDuelDataSubsystem::D(this).Rules.Perk.Mk);return;}
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FPerkRules& R = D.Rules.Perk;
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	const bool bHuman = !IsWatchMode();
	for (int32 i = 0; i < Robots.Num(); ++i)
	{
		ARobotPawn* Rb = Robots[i];
		if (!Rb || (bHuman && i == 0)) continue;
		const TArray<FString> Offer = PerkOffer(Rb);
		if (!Offer.Num()) continue;
		const FString Id = Offer[FMath::RandRange(0, Offer.Num() - 1)]; // AI pilots pick at random
		Rb->AddPerk(Id, R.Mk);
		if (C) C->Log(FString::Printf(TEXT("%s took the perk: %s"), *Rb->RobotName, *D.Modules.FindRef(Id).Name), Rb->TeamColor);
	}
	if (bHuman) BeginPerkOffer(false, R.Mk);
}

void ARobotDuelGameMode::BeginPerkOffer(bool bWarRound, int32 Mk)
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	ARobotPawn* R = Robots.Num() ? Robots[0].Get() : nullptr;
	Perk = FRobotPerkPick();
	Perk.Ids = PerkOffer(R);
	if (!R || !Perk.Ids.Num()) return;
	Perk.bOpen = true;
	Perk.bWar = bWarRound;
	Perk.Mk = Mk;
	Perk.Time = Perk.T = bWarRound ? D.War.PerkTime : D.Rules.Perk.Time;
	FRobotSound::Play(this, TEXT("ui_beep"), R->TorsoPos(), 0.6f, 400.f);
}

void ARobotDuelGameMode::PickPerk(int32 Choice)
{
	if(IsOnlineHost() || bClientPresentation){if(auto* PC=Cast<ARobotPlayerController>(GetWorld()->GetFirstPlayerController()))PC->ServerPickPerk(Choice);return;}
	if (!Perk.bOpen || Perk.Picked >= 0 || !Perk.Ids.IsValidIndex(Choice)) return;
	ARobotPawn* R = Robots.Num() ? Robots[0].Get() : nullptr;
	if (!R) return;
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	Perk.Picked = Choice;
	const FString Id = Perk.Ids[Choice];
	R->AddPerk(Id, Perk.Mk);
	if (War) War->OnPerkPicked(0, Id, Perk.Mk);
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
		C->Log(FString::Printf(TEXT("%s took the perk: %s MK%d"), *R->RobotName, *D.Modules.FindRef(Id).Name, Perk.Mk), R->TeamColor);
	FRobotSound::Play(this, TEXT("ui_beep"), R->TorsoPos(), 0.6f, 400.f);
	Perk.T = FMath::Min(Perk.T, 0.45f); // the chosen card stays lit for a moment
}

void ARobotDuelGameMode::FinishPerks()
{
	if (!Perk.bOpen) return;
	Perk.bOpen = false;
	if (Perk.Picked >= 0) return;
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (Perk.bWar)
	{
		if (War) War->OnPerkSkipped(0);
		return;
	}
	if (ARobotPawn* R = Robots.Num() ? Robots[0].Get() : nullptr)
	{
		R->PilotMax *= 1.f + D.Rules.Perk.SkipPilotBonus;
		R->PilotHp = R->PilotMax;
		if (C) C->Log(FString::Printf(TEXT("%s: no perk taken, pilot health +%d%%"), *R->RobotName, FMath::RoundToInt(D.Rules.Perk.SkipPilotBonus * 100.f)), R->TeamColor);
	}
}

void ARobotDuelGameMode::TickPerks(float Dt)
{
	if(IsOnlineHost()){for(FConstPlayerControllerIterator It=GetWorld()->GetPlayerControllerIterator();It;++It)if(auto* PC=Cast<ARobotPlayerController>(It->Get()))PC->TickNetPerk(Dt);if(auto* PC=Cast<ARobotPlayerController>(GetWorld()->GetFirstPlayerController()))Perk=PC->NetPerk;return;}
	if (!Perk.bOpen) return;
	if (State != ERobotMatchState::Countdown && State != ERobotMatchState::Fight) { Perk.bOpen = false; return; }
	Perk.T -= Dt;
	if (Perk.T <= 0.f) FinishPerks();
}
