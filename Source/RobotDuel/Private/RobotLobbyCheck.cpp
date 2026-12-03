// Two real processes: rd.LobbyCheck server|client kick|leave. The host tools a public lobby needs, over a real
// connection (by IP, so it runs without Steam): seats dealt by rank, removing a player and keeping them out,
// and what a guest is told when the host leaves. Steam itself is not exercised here.
//   host    UnrealEditor-Cmd RobotDuel.uproject /Game/Maps/Arena?listen -game -nullrhi -nosteam -unattended -ExecCmds="rd.LobbyCheck server kick"
//   guest   UnrealEditor-Cmd RobotDuel.uproject 127.0.0.1 -game -nullrhi -nosteam -unattended -ExecCmds="rd.LobbyCheck client kick"
#include "RobotOnline.h"
#include "RobotDuelGameMode.h"
#include "RobotPlayerController.h"
#include "GameFramework/PlayerState.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "Containers/Ticker.h"

#if !UE_BUILD_SHIPPING
namespace
{
struct FLobbyCheck : TSharedFromThis<FLobbyCheck>
{
	bool bServer = false, bKick = false, bFinished = false;
	int32 Phase = 0, Passed = 0, Failed = 0, GuestId = INDEX_NONE;
	double Started = 0., At = 0.;

	void Check(bool bGood, const TCHAR* Text)
	{
		bGood ? ++Passed : ++Failed;
		UE_LOG(LogTemp, Display, TEXT("LOBBY_TEST %s %s: %s"), bServer ? TEXT("SERVER") : TEXT("CLIENT"), bGood ? TEXT("PASS") : TEXT("FAIL"), Text);
	}
	void End()
	{
		bFinished = true;
		UE_LOG(LogTemp, Display, TEXT("LOBBY_TEST_COMPLETE role=%s case=%s passed=%d failed=%d"), bServer ? TEXT("server") : TEXT("client"), bKick ? TEXT("kick") : TEXT("leave"), Passed, Failed);
		FPlatformMisc::RequestExit(false);
	}
	/** The game world of this process right now (it changes when a match is joined or left). */
	static UWorld* GameWorld()
	{
		if (GEngine) for (const FWorldContext& Context : GEngine->GetWorldContexts()) if (UWorld* W = Context.World(); W && W->IsGameWorld()) return W;
		return nullptr;
	}
	static ARobotPlayerController* Guest(UWorld* W)
	{
		for (FConstPlayerControllerIterator It = W->GetPlayerControllerIterator(); It; ++It)
			if (auto* P = Cast<ARobotPlayerController>(It->Get()); P && !P->IsLocalController() && P->PlayerState) return P;
		return nullptr;
	}

	void StepServer(UWorld* W, double Now)
	{
		auto* G = W->GetAuthGameMode<ARobotDuelGameMode>();
		auto* GS = ARobotNetGameState::Get(W);
		auto* On = URobotOnlineSubsystem::Get(W);
		APlayerController* Host = W->GetFirstPlayerController();
		if (!G || !On || !Host) return;
		ARobotPlayerController* PC = W->GetNetMode() == NM_ListenServer ? Guest(W) : nullptr;
		if (Phase == 0)
		{
			// a guest has joined the duel lobby and sits opposite the host
			if (!GS || !PC || GS->SlotOf(PC->PlayerState) == INDEX_NONE || G->State != ERobotMatchState::Menu) return;
			GuestId = PC->PlayerState->GetPlayerId();
			Check(GS->Slots.Num() == 2 && GS->SlotOf(Host->PlayerState) == 0 && GS->SlotOf(PC->PlayerState) == 1, TEXT("the guest takes the open seat of the duel lobby"));
			if (!bKick) { Phase = 20; At = Now + 1.5; return; }
			G->SetMode(ERobotMatchMode::Team3v3);
			Phase = 1; At = Now + 1.; return;
		}
		if (Phase == 1 && Now >= At)
		{
			if (!GS || !PC || GS->Slots.Num() != 6) return;
			// free seats: the guest moves beside the host; then the game deals by rank and puts them on opposite sides
			G->NetTakeSlot(PC->PlayerState, 1);
			Check(GS->SlotOf(PC->PlayerState) == 1 && GS->Slots[1].Team == 0, TEXT("with free seats a guest can sit on the host's side"));
			G->SetBalanceTeams(true);
			const int32 Mine = GS->SlotOf(Host->PlayerState), Theirs = GS->SlotOf(PC->PlayerState);
			Check(GS->Slots.IsValidIndex(Mine) && GS->Slots.IsValidIndex(Theirs) && GS->Slots[Mine].Team == 0 && GS->Slots[Theirs].Team == 1, TEXT("seats by rank: two people are dealt onto opposite sides, the host on blue"));
			int32 Humans = 0;
			for (const FRobotNetSlot& S : GS->Slots) Humans += S.IsHuman() ? 1 : 0;
			Check(Humans == 2 && GS->Slots.Num() == 6, TEXT("the AI keeps the other four seats"));
			G->NetTakeSlot(PC->PlayerState, 1);
			Check(GS->SlotOf(PC->PlayerState) == Theirs, TEXT("while seats are dealt by rank nobody picks a side"));
			Phase = 2; At = Now + 1.5; return;
		}
		if (Phase == 2 && Now >= At)
		{
			if (!GS || !PC) return;
			const int32 Theirs = GS->SlotOf(PC->PlayerState);
			Check(GS->bBalanced && GS->Slots.IsValidIndex(Theirs) && GS->Slots[Theirs].Rank >= 0, TEXT("the lobby knows the guest's rank and says the seats are dealt"));
			G->NetRemovePlayer(GuestId);
			Phase = 3; At = Now + 4.; return;
		}
		if (Phase == 3 && (!PC || Now >= At))
		{
			Check(!PC, TEXT("a removed player is disconnected within four seconds"));
			int32 Humans = 0;
			if (GS) for (const FRobotNetSlot& S : GS->Slots) Humans += S.IsHuman() ? 1 : 0;
			Check(Humans == 1, TEXT("the removed player's seat goes back to the AI"));
			Phase = 4; At = Now + 14.; return; // the guest tries to come back during this wait
		}
		if (Phase == 4 && Now >= At)
		{
			Check(!PC && W->GetNumPlayerControllers() == 1, TEXT("the removed player does not get back in"));
			End();
		}
		if (Phase == 20 && Now >= At)
		{
			// the host stops hosting with a guest in the lobby
			On->Leave(Host);
			Phase = 21; At = Now + 20.; return;
		}
		if (Phase == 21)
		{
			if (W->GetNetMode() == NM_Standalone && G->State == ERobotMatchState::Menu && !G->IsOnlineHost())
			{
				Check(true, TEXT("the host is back in its own menu after leaving"));
				Phase = 22; At = Now + 6.; return; // give the guest time to report
			}
			if (Now >= At) { Check(false, TEXT("the host is back in its own menu after leaving")); End(); }
		}
		if (Phase == 22 && Now >= At) End();
	}

	void StepClient(UWorld* W, double Now)
	{
		auto* On = URobotOnlineSubsystem::Get(W);
		auto* PC = Cast<ARobotPlayerController>(W->GetFirstPlayerController());
		if (!On || !PC) return;
		const bool bInMatch = W->GetNetMode() == NM_Client;
		const bool bInMenu = W->GetNetMode() == NM_Standalone && W->GetAuthGameMode<ARobotDuelGameMode>() != nullptr;
		if (Phase == 0)
		{
			auto* GS = ARobotNetGameState::Get(W);
			if (!bInMatch || !GS || !GS->bSceneReady || !PC->PlayerState || GS->SlotOf(PC->PlayerState) == INDEX_NONE) return;
			Check(On->Notice.IsEmpty(), TEXT("joining a lobby shows no notice"));
			Phase = 1; return;
		}
		if (Phase == 1)
		{
			if (!bInMenu || On->Notice.IsEmpty()) return;
			const ERobotSessionEnd Want = bKick ? ERobotSessionEnd::Removed : ERobotSessionEnd::HostLeft;
			UE_LOG(LogTemp, Display, TEXT("LOBBY_TEST CLIENT notice: %s"), *On->Notice);
			Check(On->Notice == URobotOnlineSubsystem::EndText(Want), bKick ? TEXT("the removed guest is back in its menu and told the host removed it") : TEXT("the guest is back in its menu and told the host left"));
			if (!bKick) { End(); return; }
			Phase = 2; At = Now + 2.; return;
		}
		if (Phase == 2 && Now >= At && bInMenu)
		{
			On->Notice.Reset();
			On->JoinIP(PC, TEXT("127.0.0.1"));
			Phase = 3; At = Now + 12.; return;
		}
		if (Phase == 3)
		{
			if (bInMatch && ARobotNetGameState::Get(W) && ARobotNetGameState::Get(W)->bSceneReady) { Check(false, TEXT("a removed guest is refused when it comes back")); End(); return; }
			if (!On->Notice.IsEmpty())
			{
				UE_LOG(LogTemp, Display, TEXT("LOBBY_TEST CLIENT refusal: %s"), *On->Notice);
				Check(On->Notice.Contains(URobotOnlineSubsystem::EndText(ERobotSessionEnd::Removed)), TEXT("a removed guest is refused when it comes back, with the reason"));
				End(); return;
			}
			if (Now >= At) { Check(false, TEXT("a removed guest is refused when it comes back, with the reason")); End(); }
		}
	}

	void Step()
	{
		UWorld* W = GameWorld();
		if (!W) return;
		const double Now = FPlatformTime::Seconds();
		if (Now - Started > 150.) { Check(false, TEXT("the lobby checks finish within 150 seconds")); End(); return; }
		if (bServer) StepServer(W, Now); else StepClient(W, Now);
	}
};
TSharedPtr<FLobbyCheck> RunningLobbyCheck;
FAutoConsoleCommandWithWorldAndArgs LobbyCheckCommand(TEXT("rd.LobbyCheck"), TEXT("Development-only two-process checks of the host's lobby tools: server|client kick|leave."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* W)
	{
		if (!W || Args.Num() < 2) return;
		RunningLobbyCheck = MakeShared<FLobbyCheck>();
		auto Test = RunningLobbyCheck;
		Test->bServer = Args[0] == TEXT("server");
		Test->bKick = Args[1] == TEXT("kick");
		Test->Started = FPlatformTime::Seconds();
		UE_LOG(LogTemp, Display, TEXT("LOBBY_TEST_STARTED role=%s case=%s"), *Args[0], *Args[1]);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Test](float) { Test->Step(); return !Test->bFinished; }), 0.1f);
	}));
}
#endif
