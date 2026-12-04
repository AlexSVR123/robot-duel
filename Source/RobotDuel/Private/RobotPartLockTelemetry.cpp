#include "RobotPartLockTelemetry.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "RobotCombat.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace
{
	struct FSelectedPart
	{
		TWeakObjectPtr<ARobotPawn> Target;
		FName Key;
		double FirstSelectedAt = 0.;
		bool bDestroyed = false;
	};
	struct FSession
	{
		FRobotPartLockCounts Counts;
		TWeakObjectPtr<ARobotPawn> Current;
		FName CurrentKey;
		TArray<FSelectedPart> Selected;
		uint64 Epoch = 0;
		bool bReportQueued = false;
		bool bReported = false;
	};
	struct FTrackedShot
	{
		TWeakObjectPtr<ARobotPlayerController> Pilot;
		TWeakObjectPtr<ARobotPawn> Target;
		FName Key;
		FRobotPartLockShotSample Sample;
		bool bHeld = false;
	};
	TMap<TWeakObjectPtr<ARobotPlayerController>, FSession> Sessions;
	TMap<uint64, FTrackedShot> Shots;
	uint64 NextShot = 0;
	uint64 NextEpoch = 0;

	FSession& SessionFor(ARobotPlayerController& PC)
	{
		FSession& S = Sessions.FindOrAdd(&PC);
		if (!S.Epoch) { if (++NextEpoch == 0) ++NextEpoch; S.Epoch = NextEpoch; }
		return S;
	}

	void Prune()
	{
		for (auto It = Sessions.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();
		for (auto It = Shots.CreateIterator(); It; ++It) if (!It.Value().Pilot.IsValid()) It.RemoveCurrent();
	}
	bool MajorPart(FName Key)
	{
		return Key == TEXT("torso") || Key == TEXT("cockpit") || Key == TEXT("armL") || Key == TEXT("armR") || Key == TEXT("legL") || Key == TEXT("legR");
	}
	void Select(FSession& Session, ARobotPawn* Target, FName Key, double Now)
	{
		if (Session.Current.Get() == Target && Session.CurrentKey == Key) return;
		if (Target)
		{
			if (Session.Current.Get() == Target) ++Session.Counts.Switches;
			else ++Session.Counts.Acquisitions;
			if (!Session.Selected.ContainsByPredicate([&](const FSelectedPart& S) { return S.Target.Get() == Target && S.Key == Key; }))
			{
				FSelectedPart S; S.Target = Target; S.Key = Key; S.FirstSelectedAt = Now;
				Session.Selected.Add(S);
			}
		}
		Session.Current = Target;
		Session.CurrentKey = Target ? Key : NAME_None;
	}
}

void FRobotPartLockShotSample::Contact(int32 Round, bool bSelected)
{
	if (Round >= 0 && Round < ExpectedRounds && !FinishedRounds.Contains(Round)) bSelectedContact |= bSelected;
}

bool FRobotPartLockShotSample::Finish(int32 Round)
{
	if (Round < 0 || Round >= ExpectedRounds || FinishedRounds.Contains(Round)) return false;
	FinishedRounds.Add(Round);
	return FinishedRounds.Num() == ExpectedRounds;
}

FName FRobotPartLockTelemetry::MajorRegion(FName Zone)
{
	if (Zone == TEXT("w_armL")) return TEXT("armL");
	if (Zone == TEXT("w_armR")) return TEXT("armR");
	if (Zone == TEXT("w_shoulderL") || Zone == TEXT("w_shoulderR")) return TEXT("torso");
	return Zone;
}

void FRobotPartLockTelemetry::Observe(ARobotPlayerController& PC, float Dt, ARobotPawn* Target, FName Key, bool bVisible)
{
	if (!PC.GetWorld()) return;
	if (!IsValid(Target) || !MajorPart(Key)) { Target = nullptr; Key = NAME_None; }
	if (!Target && !Sessions.Contains(&PC)) return;
	Prune();
	FSession& S = SessionFor(PC);
	Select(S, Target, Key, PC.GetWorld()->GetTimeSeconds());
	if (Target && FMath::IsFinite(Dt) && Dt > 0.f)
	{
		S.Counts.LockSeconds += Dt;
		if (bVisible) S.Counts.VisibleSeconds += Dt;
	}
}

void FRobotPartLockTelemetry::AcceptedShot(ARobotPawn& Source, FRobotShot& Shot)
{
	if (Source.GetNetMode() == NM_Client || !Source.Input.bPartLock) return;
	auto* PC = Cast<ARobotPlayerController>(Source.GetController());
	auto* Target = Source.AimTarget.Robot.Get();
	const FName Key = Source.AimTarget.Key;
	if (!PC || !IsValid(Target) || Target->Team == Source.Team || !MajorPart(Key)) return;
	Prune();
	FSession& S = SessionFor(*PC);
	Select(S, Target, Key, Source.GetWorld()->GetTimeSeconds());
	if (++NextShot == 0) ++NextShot;
	Shot.PartLockSample = NextShot;
	Shot.PartLockRound = 0;
	FTrackedShot Record; Record.Pilot = PC; Record.Target = Target; Record.Key = Key;
	Record.bHeld = Shot.Def.bHold; Record.Sample.ExpectedRounds = FMath::Max(1, Shot.Def.Pellets);
	Shots.Add(Shot.PartLockSample, MoveTemp(Record));
	if (Shot.Def.bHold) ++S.Counts.AcceptedHeldUpdates;
	else ++S.Counts.AcceptedDiscreteShots;
}

void FRobotPartLockTelemetry::Contact(ARobotPawn* Source, const FRobotShot& Shot, ARobotPawn* Target, FName ActualZone)
{
	// The launcher's actor may already have been replaced by a respawn. The diagnostic token
	// still names its original pilot and selection; never attribute a late round to the new aim.
	if ((Source && Source->GetNetMode() == NM_Client) || !Shot.PartLockSample || Shot.bSpray) return;
	if (FTrackedShot* R = Shots.Find(Shot.PartLockSample))
		R->Sample.Contact(Shot.PartLockRound, R->Target.Get() == Target && R->Key == MajorRegion(ActualZone));
}

void FRobotPartLockTelemetry::FinishedRound(const FRobotShot& Shot)
{
	if (!Shot.PartLockSample || Shot.bSpray) return;
	FTrackedShot* R = Shots.Find(Shot.PartLockSample);
	if (!R || !R->Sample.Finish(Shot.PartLockRound)) return;
	if (FSession* S = Sessions.Find(R->Pilot))
	{
		if (R->bHeld)
		{
			++S->Counts.SettledHeldUpdates;
			if (R->Sample.bSelectedContact) ++S->Counts.SelectedHeldHits;
		}
		else
		{
			++S->Counts.SettledDiscreteShots;
			if (R->Sample.bSelectedContact) ++S->Counts.SelectedDiscreteHits;
		}
	}
	Shots.Remove(Shot.PartLockSample);
}

void FRobotPartLockTelemetry::PartDestroyed(ARobotPawn* Target, FName Key, ARobotPawn* Source)
{
	if (!Target || Target->GetNetMode() == NM_Client || !MajorPart(Key)) return;
	for (auto& Pair : Sessions)
	{
		auto* PC = Pair.Key.Get();
		if (!PC || PC->GetWorld() != Target->GetWorld()) continue;
		for (FSelectedPart& S : Pair.Value.Selected)
		{
			if (S.bDestroyed || S.Target.Get() != Target || S.Key != Key) continue;
			S.bDestroyed = true; ++Pair.Value.Counts.PartDestructions;
			UE_LOG(LogTemp, Display, TEXT("PART_LOCK_PART_DESTROYED pilot=%s target=%s part=%s acquisition_to_destroy_game_s=%.3f destroyed_by=%s attribution=observation_not_causal"),
				*PC->GetName(), *Target->RobotName, *Key.ToString(), Target->GetWorld()->GetTimeSeconds() - S.FirstSelectedAt,
				Source ? *Source->RobotName : TEXT("none"));
		}
	}
}

FRobotPartLockCounts FRobotPartLockTelemetry::Snapshot(const ARobotPlayerController& PC)
{
	const FSession* S = Sessions.Find(const_cast<ARobotPlayerController*>(&PC));
	FRobotPartLockCounts Out = S ? S->Counts : FRobotPartLockCounts();
	for (const auto& Pair : Shots) if (Pair.Value.Pilot.Get() == &PC)
	{
		if (Pair.Value.bHeld) ++Out.PendingHeldUpdates;
		else ++Out.PendingDiscreteShots;
	}
	return Out;
}

void FRobotPartLockTelemetry::ReportMatchEnd(ARobotPlayerController& PC)
{
	FSession* S = Sessions.Find(&PC);
	UWorld* World = PC.GetWorld();
	if (!World || !S || S->bReported || S->bReportQueued) return;
	S->bReportQueued = true;
	const uint64 Epoch = S->Epoch;
	const TWeakObjectPtr<ARobotPlayerController> Pilot(&PC);
	const TWeakObjectPtr<UWorld> WeakWorld(World);
	World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateLambda([Pilot, WeakWorld, Epoch]()
	{
		auto* PC = Pilot.Get();
		if (!PC || !WeakWorld.IsValid() || PC->GetWorld() != WeakWorld.Get()) return;
		const FSession* Current = Sessions.Find(Pilot);
		if (!Current || Current->Epoch != Epoch || !Current->bReportQueued) return;
		FRobotPartLockTelemetry::Report(*PC, TEXT("match_end"));
	}));
}

void FRobotPartLockTelemetry::Report(ARobotPlayerController& PC, const TCHAR* Reason)
{
	FSession* Session = Sessions.Find(&PC);
	if (!Session || Session->bReported) return;
	Session->bReported = true;
	const FRobotPartLockCounts S = Snapshot(PC);
	const bool Authority = PC.GetNetMode() != NM_Client;
	const double Fraction = Authority && S.SettledDiscreteShots ? double(S.SelectedDiscreteHits) / S.SettledDiscreteShots : -1.;
	const double HeldFraction = Authority && S.SettledHeldUpdates ? double(S.SelectedHeldHits) / S.SettledHeldUpdates : -1.;
	UE_LOG(LogTemp, Display, TEXT("PART_LOCK_SUMMARY pilot=%s reason=%s authority=%d lock_game_s=%.3f visible_game_s=%.3f acquisitions=%d switches=%d accepted_discrete_shots=%d settled_discrete_shots=%d selected_region_hit_shots=%d selected_region_hit_fraction=%.4f pending_discrete_shots=%d accepted_held_updates=%d settled_held_updates=%d selected_region_hit_held_updates=%d selected_region_hit_held_fraction=%.4f pending_held_updates=%d selected_part_destructions=%d accuracy_basis=primary_direct_contacts_per_settled_discharge splash_burn_chains_excluded=1 client_authority_metrics_available=%d lock_time_basis=%s"),
		*PC.GetName(), Reason, Authority ? 1 : 0, S.LockSeconds, S.VisibleSeconds, S.Acquisitions, S.Switches,
		S.AcceptedDiscreteShots, S.SettledDiscreteShots, S.SelectedDiscreteHits, Fraction, S.PendingDiscreteShots,
		S.AcceptedHeldUpdates, S.SettledHeldUpdates, S.SelectedHeldHits, HeldFraction, S.PendingHeldUpdates,
		S.PartDestructions, Authority ? 1 : 0, PC.IsLocalController() ? TEXT("local_selection") : TEXT("received_visible_lock_input"));
}

void FRobotPartLockTelemetry::Clear(ARobotPlayerController& PC)
{
	Sessions.Remove(&PC);
	for (auto It = Shots.CreateIterator(); It; ++It) if (It.Value().Pilot.Get() == &PC) It.RemoveCurrent();
}
