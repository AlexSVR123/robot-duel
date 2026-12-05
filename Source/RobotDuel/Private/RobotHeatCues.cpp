// Heat and weapon loss you can read at fighting distance (issue #80). See RobotHeatCue.h for the heat events,
// RobotTargetPanel.h for the target panel setting and RobotLossFeedback.h for the attacker's notice.
//
// In the world, on every robot within 150 m of the camera:
//   warn   a thin wisp of steam off the barrel as a gun passes 85% of its heat;
//   vent   when a gun locks from heat: white steam jets out of both sides of the barrel and up, with a hiss
//          (ERobotCabinShot::Vent). While it stays at its limit (locked, or re-locking after every shot) it keeps
//          trailing steam. This is white and fast, unlike the slow grey smoke a hot gun gives off above 75%.
//          A core that overheats (all guns locked) vents the same way from the back of the torso, louder and lower;
//   ready  once a gun has stayed out of lock for a moment: a green flash at the muzzle and a two-note chirp;
//   stump  a destroyed gun, or the arm that carried it, keeps throwing sparks and a little smoke off its mount for
//          the rest of the fight, so the empty side reads from any angle.
// The barrel glow (RobotGunFeel.cpp) also takes FRobotHeatCue::ReadGlow, so a hot gun reads before it vents.
//
// Looks and sound only, made on each machine from the heat it already has (online: FRobotNetHealth carries each
// gun's heat and lock and the core's heat and overheat), so nothing new is sent. rd.HeatCues 0 = as before.
#include "RobotPawn.h"
#include "RobotHeatCue.h"
#include "RobotTargetPanel.h"
#include "RobotLossFeedback.h"
#include "RobotPlayerController.h"
#include "RobotDuelHUD.h"
#include "RobotDuelData.h"
#include "RobotFx.h"
#include "RobotNet.h"
#include "RobotLocale.h"
#include "RobotNames.h"
#include "RobotCockpitSound.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

namespace
{
	TAutoConsoleVariable<int32> CVarHeatCues(TEXT("rd.HeatCues"), 1,
		TEXT("Robot Duel: 1 = guns and cores that lock from heat vent steam with a hiss, guns chirp when ready again, lost guns spark off their mounts, the barrel glow follows heat from half heat up. 0 = as before."), ECVF_Default);
	TAutoConsoleVariable<int32> CVarTargetPanel(TEXT("rd.TargetPanel"), -1,
		TEXT("Robot Duel: what the target panel shows about an enemy. -1 = rules.targetPanel from the data (default \"full\"), 0 = world cues only (no exact heat or part numbers), 1 = full."), ECVF_Default);

	/** Cues are drawn for robots this close to the camera (cm); further off they would be a few pixels. */
	constexpr float CueRangeCm = 15000.f;

	bool ViewerNear(const UWorld* World, const FVector& Pos)
	{
		const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (!PC) return false;
		FVector Eye; FRotator Rot;
		PC->GetPlayerViewPoint(Eye, Rot);
		return FVector::DistSquared(Eye, Pos) < FMath::Square(CueRangeCm);
	}
	float Rand(float A, float B) { return FMath::FRandRange(A, B); }
	void Basis(const FVector& Dir, FVector& Right, FVector& Up)
	{
		Right = FVector::CrossProduct(FVector::UpVector, Dir);
		if (Right.SizeSquared() < 1e-4f) Right = FVector::RightVector;
		Right.Normalize();
		Up = FVector::CrossProduct(Dir, Right).GetSafeNormal();
		if (Up.Z < 0.f) Up = -Up;
	}
	/** One puff of vented steam: white, quick, spreading as it slows. Pos in cm, Vel in m/s, sizes in m. */
	void Steam(ARobotFxHost* H, const FVector& Pos, const FVector& Vel, float Size0, float Size1, float Life, float Alpha)
	{
		FRobotParticle P;
		P.Look = ERobotFxLook::Smoke;
		P.Pos = Pos;
		P.Vel = Vel;
		P.Drag = 2.4f;
		P.Gravity = -1.1f;
		P.Size0 = FVector(Size0);
		P.Size1 = FVector(Size1);
		P.Color0 = FLinearColor(0.93f, 0.94f, 0.96f);
		P.Color1 = FLinearColor(0.82f, 0.84f, 0.87f);
		P.Alpha0 = Alpha;
		P.FadeIn = 0.04f;
		P.Life = Life;
		H->Spawn(P);
	}

	struct FNoticeStore
	{
		TMap<TWeakObjectPtr<const ARobotPawn>, FRobotLossNotice> By;
		/** Zone crit notices, kept apart so a crit does not hide the gun it may have cost the same moment. */
		TMap<TWeakObjectPtr<const ARobotPawn>, FRobotLossNotice> Crits;
		uint64 Serial = 0;
	};
	FNoticeStore& Notices() { static FNoticeStore S; return S; }
}

bool FRobotHeatCue::Enabled() { return CVarHeatCues.GetValueOnGameThread() > 0; }
uint32 FRobotHeatCue::VentEvents = 0;
uint32 FRobotHeatCue::ReadyEvents = 0;
double FRobotHeatCue::CueSeconds = 0.;

ERobotTargetPanel FRobotTargetPanel::Mode(const UObject* WorldContext)
{
	return Resolve(CVarTargetPanel.GetValueOnGameThread(), URobotDuelDataSubsystem::D(WorldContext).Rules.TargetPanel);
}

int32 ARobotPawn::MainGunIndex() const
{
	int32 Best = INDEX_NONE; float Bd = -1.f;
	for (int32 I = 0; I < Weapons.Num(); ++I)
	{
		const FRobotWeapon& W = Weapons[I];
		const float D = W.Fit.Damage * W.Fit.Def.Pellets * W.Fit.Def.Salvo * W.Fit.Def.FireRate;
		if (D > Bd) { Bd = D; Best = I; }
	}
	return Best;
}

bool ARobotPawn::GunIntact(const FRobotWeapon& W) const
{
	const FRobotPart* Gun = Parts.Find(W.PartKey);
	if (!Gun || Gun->bDestroyed || Gun->bDetached) return false;
	const FRobotPart* Mount = W.Fit.Slot.IsEmpty() ? nullptr : Parts.Find(FName(*W.Fit.Slot));
	return !Mount || (!Mount->bDestroyed && !Mount->bDetached);
}

void ARobotPawn::TickHeatCues(float Dt)
{
	// what the cues cost, for rd.HeatLossReview's 3v3 (a frame-time difference alone drowns in a busy match's noise)
	struct FCueClock
	{
		uint64 Start = FPlatformTime::Cycles64();
		~FCueClock() { FRobotHeatCue::CueSeconds += FPlatformTime::ToSeconds64(FPlatformTime::Cycles64() - Start); }
	} Clock;
	if (Parts.Num() == 0) return;
	FRobotNetMute EachMachineDrawsItsOwn;
	UWorld* World = GetWorld();
	ARobotFxHost* Host = FRobotHeatCue::Enabled() && World && World->IsGameWorld() ? ARobotFxHost::Get(this) : nullptr;
	const bool bDraw = Host && Dt > 0.f && !IsOut() && !IsCamoHidden() && !IsHidden() && ViewerNear(World, TorsoPos());

	for (FRobotWeapon& W : Weapons)
	{
		if (IsOut() || !W.Muzzle || !GunIntact(W)) { W.HeatCue = FRobotHeatCue(); W.SteamT = 0.f; continue; }
		const FRobotThermalProfile Thermal = W.ThermalProfile();
		const bool bShows = FRobotHeatCue::ShowsLock(Thermal.Capacity, Thermal.PulseHeat);
		const float Interval = 1.f / FMath::Max(0.01f, W.Fit.Def.FireRate);
		const uint8 Ev = bShows ? W.HeatCue.Step(W.HeatFraction(), W.bThermalLocked, Dt, Interval) : W.HeatCue.Step(0.f, false, Dt, Interval);
		if (Ev & FRobotHeatCue::Vent) ++FRobotHeatCue::VentEvents;
		if (Ev & FRobotHeatCue::Ready) ++FRobotHeatCue::ReadyEvents;
		if (!bDraw) continue;
		const FVector O = W.ShotOrigin(), Dir = W.ShotDirection();
		FVector Right, Up; Basis(Dir, Right, Up);
		const bool bEnergy = W.Fit.Def.IsEnergy();
		if (Ev & FRobotHeatCue::Vent)
		{
			// the gun has hit its limit: steam out of both sides of the barrel and straight up
			const FVector Base = O - Dir * 45.f;
			for (int32 Side = -1; Side <= 1; Side += 2)
				for (int32 K = 0; K < 2; ++K)
					Steam(Host, Base - Dir * (K * 28.f), Right * (Side * Rand(4.f, 6.5f)) + Up * Rand(1.f, 2.f) - Dir * Rand(0.5f, 1.5f),
						0.3f, bEnergy ? 1.9f : 1.6f, Rand(1.f, 1.3f), 0.8f);
			Steam(Host, Base, Up * Rand(3.f, 4.5f), 0.35f, 1.8f, 1.3f, 0.75f);
			FRobotCabinSound::PlayAt(World, ERobotCabinShot::Vent, O, bEnergy ? 1.f : 0.9f, (bEnergy ? 1.12f : 0.95f) + Rand(-0.04f, 0.04f));
			W.SteamT = 0.15f;
		}
		if (W.HeatCue.bVenting)
		{
			// at its limit: it keeps trailing steam as long as it stays there
			W.SteamT -= Dt;
			if (W.SteamT <= 0.f)
			{
				W.SteamT = 0.14f;
				Steam(Host, O - Dir * Rand(20.f, 70.f) + Right * Rand(-12.f, 12.f), Up * Rand(1.3f, 2.2f) + Right * Rand(-0.4f, 0.4f), 0.22f, 1.f, Rand(0.8f, 1.f), 0.5f);
			}
		}
		if (Ev & FRobotHeatCue::Warn) Steam(Host, O - Dir * 30.f, Up * 1.6f + Right * Rand(-0.5f, 0.5f), 0.15f, 0.6f, 0.6f, 0.45f);
		if (Ev & FRobotHeatCue::Ready)
		{
			FRobotParticle P;
			P.Pos = O;
			P.Size0 = FVector(0.55f); P.Size1 = FVector(0.12f);
			P.Color0 = FLinearColor(0.45f, 1.f, 0.65f) * 7.f; P.Color1 = FLinearColor(0.3f, 1.f, 0.5f) * 2.f;
			P.Life = 0.3f;
			Host->Spawn(P);
			FRobotCabinSound::PlayAt(World, ERobotCabinShot::Ready, O, 0.55f, 1.f + Rand(-0.03f, 0.03f));
		}
	}

	// the core: every gun locked at once
	if (IsOut()) { CoreHeatCue = FRobotHeatCue(); CoreSteamT = 0.f; }
	else
	{
		const uint8 Ev = CoreHeatCue.Step(Heat / FMath::Max(1.f, Stats.HeatCap), bOverheated, Dt);
		if (Ev & FRobotHeatCue::Vent) ++FRobotHeatCue::VentEvents;
		if (bDraw)
		{
			const FVector T = TorsoPos();
			const FVector Fwd(FMath::Cos(TorsoYaw), FMath::Sin(TorsoYaw), 0.f), Side(-Fwd.Y, Fwd.X, 0.f);
			const FVector Ext = Body ? Body->GetScaledBoxExtent() : FVector(100.f);
			const float Back = FMath::Clamp(FMath::Max(Ext.X, Ext.Y) * 0.6f, 60.f, 220.f), Wide = Back * 0.6f;
			if (Ev & FRobotHeatCue::Vent)
			{
				for (int32 S = -1; S <= 1; S += 2)
					for (int32 K = 0; K < 2; ++K)
						Steam(Host, T - Fwd * Back + Side * (S * Wide) + FVector(0.f, 0.f, 30.f + K * 25.f),
							-Fwd * Rand(2.f, 3.5f) + Side * (S * Rand(1.5f, 3.f)) + FVector(0.f, 0.f, Rand(3.f, 5.f)), 0.5f, 2.6f, Rand(1.3f, 1.6f), 0.85f);
				FRobotCabinSound::PlayAt(World, ERobotCabinShot::Vent, T, 1.2f, 0.78f + Rand(-0.03f, 0.03f));
				CoreSteamT = 0.2f;
			}
			if (CoreHeatCue.bVenting)
			{
				CoreSteamT -= Dt;
				if (CoreSteamT <= 0.f)
				{
					CoreSteamT = 0.2f;
					Steam(Host, T - Fwd * Back + Side * Rand(-Wide, Wide) + FVector(0.f, 0.f, Rand(20.f, 60.f)), FVector(0.f, 0.f, Rand(1.8f, 2.6f)) - Fwd * Rand(0.3f, 0.8f), 0.35f, 1.6f, 1.1f, 0.55f);
				}
			}
		}
	}

	// a lost gun: its mount keeps sparking
	if (bDraw)
	{
		StumpFxT -= Dt;
		if (StumpFxT <= 0.f)
		{
			StumpFxT = 0.35f;
			for (const FRobotWeapon& W : Weapons)
			{
				if (GunIntact(W)) continue;
				const FName MountKey = W.Fit.Slot.IsEmpty() ? W.PartKey : FName(*W.Fit.Slot);
				const FVector At = PartPos(Parts.Contains(MountKey) ? MountKey : W.PartKey);
				if (FMath::FRand() < 0.75f) FRobotFx::Sparks(this, At + FMath::VRand() * 15.f, FLinearColor(1.f, 0.62f, 0.25f), 0.45f);
				if (FMath::FRand() < 0.45f) FRobotFx::Smoke(this, At, 0.55f, 1.5f, 0.12f, FVector(0.f, 0.f, 1.4f));
			}
		}
	}
}

// ------------------------------------------------------------------ the attacker's notice

void FRobotLossFeedback::Report(ARobotPawn* Source, const ARobotPawn* Victim, const FString& Gun, const FString& Arm, bool bMainGun)
{
	if (!IsValid(Source) || !IsValid(Victim) || Source == Victim || Source->Team == Victim->Team || !Source->IsPlayerControlled()) return;
	if (Source->GetNetMode() != NM_Client)
		if (auto* PC = Cast<ARobotPlayerController>(Source->GetController()); PC && !PC->IsLocalController())
		{
			PC->ClientPartLost(Victim->RobotName, Gun, Arm, bMainGun);
			return;
		}
	Show(Source, Victim->RobotName, Gun, Arm, bMainGun);
}

void FRobotLossFeedback::Show(const ARobotPawn* Source, const FString& Victim, const FString& Gun, const FString& Arm, bool bMainGun)
{
	if (!IsValid(Source) || !Source->GetWorld()) return;
	FNoticeStore& S = Notices();
	if (S.By.Num() > 16) for (auto It = S.By.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();
	FRobotLossNotice& N = S.By.FindOrAdd(Source);
	N.Victim = Victim; N.Gun = Gun; N.Arm = Arm; N.bMainGun = bMainGun;
	N.AtReal = Source->GetWorld()->GetRealTimeSeconds();
	N.Serial = ++S.Serial;
}

FRobotLossNotice FRobotLossFeedback::Latest(const ARobotPawn* Source)
{
	const FRobotLossNotice* N = Notices().By.Find(Source);
	return N ? *N : FRobotLossNotice();
}

void ARobotPlayerController::ClientPartLost_Implementation(const FString& Victim, const FString& Gun, const FString& Arm, bool bMainGun)
{
	FRobotLossFeedback::Show(Cast<ARobotPawn>(GetPawn()), Victim, Gun, Arm, bMainGun);
}

void FRobotLossFeedback::ReportCrit(ARobotPawn* Source, const ARobotPawn* Victim, const FString& Crit, const FString& Zone)
{
	if (!IsValid(Source) || !IsValid(Victim) || Source == Victim || Source->Team == Victim->Team || !Source->IsPlayerControlled()) return;
	if (Source->GetNetMode() != NM_Client)
		if (auto* PC = Cast<ARobotPlayerController>(Source->GetController()); PC && !PC->IsLocalController())
		{
			PC->ClientCritDealt(Victim->RobotName, Crit, Zone);
			return;
		}
	ShowCrit(Source, Victim->RobotName, Crit, Zone);
}

void FRobotLossFeedback::ShowCrit(const ARobotPawn* Source, const FString& Victim, const FString& Crit, const FString& Zone)
{
	if (!IsValid(Source) || !Source->GetWorld()) return;
	FNoticeStore& S = Notices();
	if (S.Crits.Num() > 16) for (auto It = S.Crits.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();
	FRobotLossNotice& N = S.Crits.FindOrAdd(Source);
	N = FRobotLossNotice();
	N.Victim = Victim; N.Crit = Crit; N.Zone = Zone;
	N.AtReal = Source->GetWorld()->GetRealTimeSeconds();
	N.Serial = ++S.Serial;
}

FRobotLossNotice FRobotLossFeedback::LatestCrit(const ARobotPawn* Source)
{
	const FRobotLossNotice* N = Notices().Crits.Find(Source);
	return N ? *N : FRobotLossNotice();
}

void ARobotPlayerController::ClientCritDealt_Implementation(const FString& Victim, const FString& Crit, const FString& Zone)
{
	FRobotLossFeedback::ShowCrit(Cast<ARobotPawn>(GetPawn()), Victim, Crit, Zone);
}

void ARobotDuelHUD::DrawLossNotice(const ARobotPawn* Pilot, float W, float H)
{
	if (!Pilot || !GetWorld()) return;
	const double Now = GetWorld()->GetRealTimeSeconds();
	float Y = H * 0.5f + 46.f * S;
	const float Width = FMath::Min(420.f * S, W * 0.6f);
	const FRobotLossNotice N = FRobotLossFeedback::Latest(Pilot);
	const float A = FRobotLossFeedback::Opacity(N, Now);
	if (A > 0.01f)
	{
		const FString Victim = RobotNames::Shown(GetWorld(), N.Victim);
		const FString Gun = FRobotLocale::Tr(N.Gun);
		const FRobotDisplay Head = N.bMainGun ? FRobotDisplay(TEXT("MAIN GUN DESTROYED")) : !N.Arm.IsEmpty() ? FRobotDisplay(TEXT("ARM AND GUN DESTROYED")) : FRobotDisplay(TEXT("GUN DESTROYED"));
		const FRobotDisplay Line = N.Arm.IsEmpty() ? FRobotLocale::Format(TEXT("%s: %s"), *Victim, *Gun)
			: FRobotLocale::Format(TEXT("%s: %s with its %s"), *Victim, *FRobotLocale::Tr(N.Arm).ToLower(), *Gun);
		DrawRect(FLinearColor(0.02f, 0.025f, 0.03f, 0.55f * A), W * 0.5f - Width * 0.5f, Y - 4.f * S, Width, 52.f * S);
		Text(Head, W * 0.5f, Y, FLinearColor(1.f, 0.62f, 0.22f, A), 1.f, 1, false, Width - 12.f * S);
		Text(Line, W * 0.5f, Y + 24.f * S, FLinearColor(0.95f, 0.95f, 0.92f, A), 0.85f, 1, false, Width - 12.f * S);
		Y += 58.f * S;
	}
	// a zone crit your hit set off: which one, and the weak zone it came from
	const FRobotLossNotice Cn = FRobotLossFeedback::LatestCrit(Pilot);
	const float Ca = FRobotLossFeedback::Opacity(Cn, Now);
	if (Ca <= 0.01f) return;
	const FString CritVictim = RobotNames::Shown(GetWorld(), Cn.Victim);
	const FString What = FRobotLocale::Tr(FString::Printf(TEXT("%s (%s hit)"), *Cn.Crit, *Cn.Zone));
	DrawRect(FLinearColor(0.02f, 0.025f, 0.03f, 0.55f * Ca), W * 0.5f - Width * 0.5f, Y - 4.f * S, Width, 52.f * S);
	Text(FRobotDisplay(TEXT("CRITICAL HIT")), W * 0.5f, Y, FLinearColor(1.f, 0.84f, 0.3f, Ca), 1.f, 1, false, Width - 12.f * S);
	Text(FRobotLocale::Format(TEXT("%s: %s"), *CritVictim, *What), W * 0.5f, Y + 24.f * S, FLinearColor(0.95f, 0.95f, 0.92f, Ca), 0.85f, 1, false, Width - 12.f * S);
}
