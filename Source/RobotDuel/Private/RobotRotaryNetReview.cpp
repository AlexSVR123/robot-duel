// Real transport/prediction probe. All processes use the same fresh -RDRotaryShared directory.
// Host: rd.RotaryNetReview host quit    Client: rd.RotaryNetReview client quit
// Optional third process: rd.RotaryNetReview late quit (waits for the mid-burst join marker).
#include "RobotDuelGameMode.h"
#include "RobotOnline.h"
#include "RobotNet.h"
#include "RobotPawn.h"
#include "RobotProjectile.h"
#include "RobotPlayerController.h"
#include "RobotCombat.h"
#include "Components/SceneComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerState.h"
#include "Containers/Ticker.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"

#if !UE_BUILD_SHIPPING
namespace
{
struct FRotaryNetReview : TSharedFromThis<FRotaryNetReview>
{
	TWeakObjectPtr<UGameInstance> GI;
	TWeakObjectPtr<ARobotPawn> Owner, Donor;
	TSet<TWeakObjectPtr<ARobotProjectile>> Seen;
	FString Role, Shared;
	double Began = 0.; float Epoch = -1.f, NextSample = 0.f;
	int32 Phase = 0, Passed = 0, Failed = 0, OwnerRounds = 0, DonorRounds = 0, OwnerReplayed = 0, NonCosmetic = 0, BadOrigin = 0, CheckedOrigin = 0;
	int32 ReleaseOwner = -1, ReleaseDonor = -1;
	bool Quit = false, PreShotRemote = false, PreShotOwner = false, CoastRemote = false, LatePhase = false, WroteFinal = false;
	UWorld* W() const { return GI.IsValid() ? GI->GetWorld() : nullptr; }
	bool Host() const { return Role == TEXT("host"); }
	bool Late() const { return Role == TEXT("late"); }
	FString File(const TCHAR* Name) const { return Shared / Name; }
	void Write(const TCHAR* Name, const FString& Value) { FFileHelper::SaveStringToFile(Value, *File(Name)); }
	bool Exists(const TCHAR* Name) const { return IFileManager::Get().FileExists(*File(Name)); }
	void Check(bool Good, const FString& Label) { Good ? ++Passed : ++Failed; UE_LOG(LogTemp, Display, TEXT("ROTARY_NET %s %s: %s"), *Role, Good ? TEXT("PASS") : TEXT("FAIL"), *Label); }
	void Sample(float T)
	{
		if (T < NextSample) return; NextSample = T + .05f;
		for (ARobotPawn* R : {Owner.Get(), Donor.Get()}) if (R && R->Weapons.Num())
		{
			const auto& G = R->Weapons[0]; const FVector O = G.ShotOrigin();
			const FString Line = FString::Printf(TEXT("%.4f\t%s\t%d\t%d\t%.5f\t%.3f\t%u\t%d\t%.3f\t%.3f\t%.3f\n"), T, *R->RobotName, R->IsLocallyControlled(), G.Rotary.bDrive, G.Rotary.Speed01, G.Rotary.PhaseDegrees, G.ShotSequence, R->Tally.Shots, O.X, O.Y, O.Z);
			FFileHelper::SaveStringToFile(Line, *(Shared / (Role + TEXT("-samples.tsv"))), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
		}
	}
	bool Drive(float T) const { return (T >= 1.f && T < 2.7f) || (T >= 4.f && T < 5.2f) || (T >= 6.8f && T < 10.f) || (T >= 12.f && T < 13.f); }
	void Controls(ARobotPawn* R, float T) { if (R) { R->Input = FRobotInput(); R->Input.bFireL = Drive(T); } }
	void FindRobots()
	{
		for (TActorIterator<ARobotPawn> It(W()); It; ++It)
		{
			if (It->RobotName == TEXT("RotaryNetOwner")) Owner = *It;
			if (It->RobotName == TEXT("RotaryNetServer")) Donor = *It;
		}
	}
	void TrackRounds()
	{
		for (TActorIterator<ARobotProjectile> It(W()); It; ++It)
		{
			ARobotProjectile* P = *It; ARobotPawn* R = P->ShotOwner.Get();
			const TWeakObjectPtr<ARobotProjectile> Key(P);
			if ((R != Owner.Get() && R != Donor.Get()) || P->IsActorBeingDestroyed() || Seen.Contains(Key)) continue;
			Seen.Add(Key); (R == Owner.Get() ? OwnerRounds : DonorRounds)++;
			if (!Host()) { if (!P->bCosmetic) ++NonCosmetic; if (!Late() && R == Owner.Get() && P->NetId != 0) ++OwnerReplayed; }
			// Invert the actual constant-drag bullet flight to inspect its launch plane/ring after one rendered frame.
			// This avoids requiring a screenshot at the exact spawn instant, and catches a center/receiver origin.
			if (Host() || (!Late() && R == Owner.Get()))
			{
				const auto& G = R->Weapons[0]; const auto Spec = RobotRotary::Spec(G.Fit); const int32 PerCluster = Spec.Barrels / FMath::Max(1, Spec.Clusters);
				const double Age = P->FlightAge, Drag = P->Shot.Def.Speed * .045 / FMath::Max(5.f, P->Shot.Def.Range), Fade = FMath::Exp(-Drag * Age), Travel = (1. - Fade) / Drag;
				const FVector A(0, 0, -9.8 * P->Shot.Def.Drop), Initial = (P->Vel - A * Travel) / Fade;
				const FVector Born = P->GetActorLocation() - (Initial * Travel + A * ((Age - Travel) / Drag)) * RD_M;
				bool OnBoreRing = false;
				for (int32 Cluster = 0; Cluster < Spec.Clusters && PerCluster > 1; ++Cluster)
				{
					FVector Centre = FVector::ZeroVector; for (int32 I = 0; I < PerCluster; ++I) Centre += G.BarrelMuzzles[Cluster * PerCluster + I]->GetComponentLocation(); Centre /= PerCluster;
					const FVector Axis = G.Muzzle->GetForwardVector(), Offset = Born - Centre;
					const double Along = FVector::DotProduct(Offset, Axis), Radius = FVector::Dist(Centre, G.BarrelMuzzles[Cluster * PerCluster]->GetComponentLocation());
					OnBoreRing |= FMath::Abs(Along) < 15.f && FMath::Abs((Offset - Axis * Along).Size() - Radius) < 4.f;
				}
				++CheckedOrigin; if (!OnBoreRing) ++BadOrigin;
			}
		}
	}
	void PublishState(const ARobotDuelGameMode* Game)
	{
		// This isolated fixture disables the match actor's normal Tick. Publish only
		// its public presentation fields, without invoking gameplay or private sync.
		if (auto* State = ARobotNetGameState::Get(W()))
		{
			State->MatchState = Game->State; State->Countdown = Game->Countdown; State->MatchTime = Game->MatchTime;
			State->Combatants = Game->Robots; State->bTeamMode = Game->IsTeamBattle(); State->MapChoice = Game->MapChoice();
			State->bSceneReady = true; State->bWaitingForPerk = false; State->ForceNetUpdate();
		}
	}
	void BuildFixture()
	{
		auto* G = W()->GetAuthGameMode<ARobotDuelGameMode>(); G->BuildSlots(); G->bBalanceTeams = false; G->StartMatch(); G->FinishPerks();
		APlayerController* Pilot = nullptr;
		for (FConstPlayerControllerIterator I = W()->GetPlayerControllerIterator(); I; ++I) if (auto* PC = Cast<APlayerController>(I->Get())) { PC->SetActorTickEnabled(false); if (!PC->IsLocalController() && !Pilot) Pilot = PC; }
		for (ARobotPawn* Old : G->Robots) if (Old) { if (auto* C = Old->GetController(); C && !C->IsPlayerController()) C->Destroy(); Old->Destroy(); }
		G->Robots.Reset();
		FActorSpawnParameters P; P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		for (int32 I = 0; I < 2; ++I)
		{
			FRobotLoadout Lo; Lo.Chassis = TEXT("anvil"); Lo.Reactor = TEXT("heavy"); Lo.Weapons.Add(TEXT("armL"), I ? TEXT("shredder") : TEXT("reaper"));
			auto* R = W()->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(), FTransform::Identity, P); if (!R) continue;
			R->InitRobot(I, Lo, FItemStateFn(), I ? TEXT("RotaryNetServer") : TEXT("RotaryNetOwner")); R->Place(FVector2D(30000.f, I * 2500.f), 0.f); R->SuperId.Reset(); R->Enemy.Reset(); R->bSafe = false;
			G->Robots.Add(R); if (I) Donor = R; else { Owner = R; if (Pilot) Pilot->Possess(R); }
			R->RefreshNetLoadout(); R->ForceNetUpdate();
		}
		// Keep the real pilot in slot zero. A late observer receives the next empty
		// slot (index two in the interleaved robot list), which has no fixture pawn.
		if (auto* GS = ARobotNetGameState::Get(W()))
		{
			for (auto& Slot : GS->Slots) Slot.Player = nullptr;
			if (Pilot && GS->Slots.Num()) { GS->Slots[0].Player = Pilot->PlayerState; GS->Slots[0].Name = TEXT("Rotary network pilot"); }
		}
		G->State = ERobotMatchState::Fight; G->Countdown = 0.f; G->SetActorTickEnabled(false); PublishState(G); URobotCombatSubsystem::Get(W())->bFighting = true;
		Check(Owner.IsValid() && Donor.IsValid() && Owner->IsNetRemoteHuman(), TEXT("host fixture has a real remote human and a server-driven donor"));
		Write(TEXT("host-ready"), TEXT("ready")); Phase = 2;
	}
	void FinalChecks()
	{
		if (Host())
		{
			Check(Owner->Tally.Shots == int32(Owner->Weapons[0].ShotSequence) && Donor->Tally.Shots == int32(Donor->Weapons[0].ShotSequence), TEXT("each authoritative logical shot increments exactly one tally and sequence"));
			Check(OwnerRounds > 10 && OwnerRounds <= Owner->Tally.Shots && DonorRounds > 10 && DonorRounds <= Donor->Tally.Shots, TEXT("native authoritative rounds are present without duplicated projectile creation"));
			Check(Owner->Tally.Shots <= 250 && Donor->Tally.Shots <= 236, TEXT("both guns stay within authored rate x held-trigger duration"));
			Write(TEXT("server-final"), FString::Printf(TEXT("%u %u"), Owner->Weapons[0].ShotSequence, Donor->Weapons[0].ShotSequence));
		}
		else
		{
			Check(PreShotRemote || Late(), TEXT("observer receives real pre-first-shot spin through transport"));
			Check(CoastRemote, TEXT("observer sees trigger release and decaying inertia through NetCosmetics"));
			Check(NonCosmetic == 0 && OwnerReplayed == 0, TEXT("client projectiles are cosmetic and owner does not replay authoritative copies"));
			if (Late()) Check(LatePhase, TEXT("late join receives nonzero in-progress phase/speed/sequence"));
			else
			{
				Check(PreShotOwner && OwnerRounds > 10, TEXT("the owning client predicts startup before its first physical muzzle shot"));
				FString Final; TArray<FString> V; FFileHelper::LoadFileToString(Final, *File(TEXT("server-final"))); Final.ParseIntoArrayWS(V);
				Check(V.Num() >= 2 && FMath::Abs(int32(Owner->Weapons[0].ShotSequence) - FCString::Atoi(*V[0])) <= 4, TEXT("predicted and authoritative total shots agree within four boundary frames"));
			}
		}
		if (Host() || !Late()) Check(CheckedOrigin > 10 && BadOrigin == 0, FString::Printf(TEXT("actual bullet births use physical bore rings (%d inspected, %d invalid)"), CheckedOrigin, BadOrigin));
		Check(Owner->Weapons[0].Rotary.Speed01 < .01f && Donor->Weapons[0].Rotary.Speed01 < .01f, TEXT("all motors finish stationary after the final release"));
	}
	bool Tick(float)
	{
		if (FPlatformTime::Seconds() - Began > 150.) { Check(false, TEXT("network fixture timed out")); return Finish(); }
		if (!W()) return true;
		if (Phase == 0)
		{
			if (Late() && !Exists(TEXT("allow-late"))) return true;
			Phase = 1;
			if (Host()) { auto* G = W()->GetAuthGameMode<ARobotDuelGameMode>(); if (!G) return true; G->EnterMenu(); G->SetMapChoice(0); G->SetMode(ERobotMatchMode::Team3v3Watch); URobotOnlineSubsystem::Get(W())->Host(G, false); }
			else { FString Address = TEXT("127.0.0.1:7813"); FParse::Value(FCommandLine::Get(), TEXT("RDRotaryAddress="), Address); URobotOnlineSubsystem::Get(W())->JoinIP(W()->GetFirstPlayerController(), Address); }
			return true;
		}
		if (Host() && Phase == 1) { if (W()->GetNetMode() == NM_ListenServer && W()->GetNumPlayerControllers() >= 2) BuildFixture(); return true; }
		FindRobots(); if (!Owner.IsValid() || !Donor.IsValid() || Owner->Weapons.IsEmpty() || Donor->Weapons.IsEmpty()) return true;
		if (!Host())
		{
			if (!Owner->bNetBuilt || !Donor->bNetBuilt || (!Late() && !Owner->IsLocallyControlled())) return true;
			if (auto* PC = W()->GetFirstPlayerController()) PC->SetActorTickEnabled(false);
			if (Phase == 1) { Write(Late() ? TEXT("late-ready") : TEXT("client-ready"), TEXT("ready")); Phase = 2; }
		}
		if (Epoch < 0.f)
		{
			if (Host() && Exists(TEXT("client-ready"))) { Epoch = W()->GetTimeSeconds() + .5f; Write(TEXT("epoch"), FString::Printf(TEXT("%.6f"), Epoch)); }
			else { FString Value; if (FFileHelper::LoadFileToString(Value, *File(TEXT("epoch")))) Epoch = FCString::Atof(*Value); }
			if (Epoch < 0.f) return true;
		}
		const auto* Net = URobotNetSubsystem::Get(W()); const float T = (Host() ? W()->GetTimeSeconds() : Net ? Net->ServerNow() : W()->GetTimeSeconds()) - Epoch;
		if (Host()) { Controls(Donor.Get(), T); auto* G = W()->GetAuthGameMode<ARobotDuelGameMode>(); G->MatchTime = FMath::Max(0.f, T); G->Countdown = -Epoch; PublishState(G); if (T > 6.9f) Write(TEXT("allow-late"), TEXT("join")); }
		else if (!Late()) Controls(Owner.Get(), T);
		const auto& Remote = Donor->Weapons[0]; const auto& Mine = Owner->Weapons[0];
		if (!Host()) { PreShotRemote |= Remote.Rotary.bDrive && Remote.Rotary.Speed01 > .01f && Remote.ShotSequence == 0; PreShotOwner |= Mine.Rotary.Speed01 > .01f && Mine.ShotSequence == 0; CoastRemote |= !Remote.Rotary.bDrive && Remote.Rotary.Speed01 > .05f && Remote.Rotary.Speed01 < .99f && T > 2.7f; if (Late()) LatePhase |= Remote.Rotary.Speed01 > .2f && Remote.Rotary.PhaseDegrees > 1.f && Remote.ShotSequence > 0; }
		TrackRounds(); Sample(T);
		if (T > 14.f && ReleaseOwner < 0) { ReleaseOwner = Mine.ShotSequence; ReleaseDonor = Remote.ShotSequence; }
		if (T < 16.f) return true;
		if (!Host() && !Exists(TEXT("server-final"))) return true;
		if (!WroteFinal) { WroteFinal = true; Check(ReleaseOwner == int32(Mine.ShotSequence) && ReleaseDonor == int32(Remote.ShotSequence), TEXT("coasting after release produces no extra logical shots")); FinalChecks(); if (!Host()) Write(Late() ? TEXT("late-done") : TEXT("client-done"), FString::Printf(TEXT("failed=%d"), Failed)); }
		if (Host() && (!Exists(TEXT("client-done")) || (Exists(TEXT("late-waiting")) && !Exists(TEXT("late-done"))))) return true;
		return Finish();
	}
	bool Finish() { UE_LOG(LogTemp, Display, TEXT("ROTARY_NET_COMPLETE role=%s passed=%d failed=%d owner_rounds=%d donor_rounds=%d shared=%s"), *Role, Passed, Failed, OwnerRounds, DonorRounds, *Shared); if (Quit) FPlatformMisc::RequestExit(false); return false; }
	void Start(UWorld* World, const TArray<FString>& Args)
	{
		GI = World->GetGameInstance(); Role = Args.IsEmpty() ? TEXT("client") : Args[0]; Quit = Args.Contains(TEXT("quit")); Began = FPlatformTime::Seconds();
		Shared = FPaths::ProjectSavedDir() / TEXT("RotaryNetReview"); FParse::Value(FCommandLine::Get(), TEXT("RDRotaryShared="), Shared); IFileManager::Get().MakeDirectory(*Shared, true);
		if (Late()) Write(TEXT("late-waiting"), TEXT("waiting"));
		FFileHelper::SaveStringToFile(TEXT("time\trobot\tlocally_controlled\tdrive\tspeed\tphase\tsequence\tshots\ttip_x\ttip_y\ttip_z\n"), *(Shared / (Role + TEXT("-samples.tsv"))));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Self = AsShared()](float Dt) { return Self->Tick(Dt); }));
	}
};
void RunRotaryNet(const TArray<FString>& Args, UWorld* W) { if (W) MakeShared<FRotaryNetReview>()->Start(W, Args); }
FAutoConsoleCommandWithWorldAndArgs RotaryNetReview(TEXT("rd.RotaryNetReview"), TEXT("Real host/client/optional late process rotary transport, predicted physical origins, pre-shot spin and coast. [host|client|late] [quit]. Shared fresh -RDRotaryShared path, host -port=7813."), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunRotaryNet));
}
#endif
