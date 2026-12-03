// What a robot pilot notices, as a person at the controls would (rd.AI.Vision):
//  - its own eyes: a clear line of sight (RobotPerception::VisibleTarget) inside a cone round where its torso points;
//  - things nobody misses: an enemy within a few metres, or one firing close by with a clear line;
//  - the minimap a person has on the war maps: enemies within 75 m, on a beacon, or at a shop (RobotDuelHUD.cpp).
// A pilot that has noticed its target keeps tracking it while the line of sight holds (ARobotAIController), and the
// team shares what its members notice (RobotTeamBrain.h). Line of sight alone, all round, is what pilots used before.
#include "RobotPerception.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotWeather.h"
#include "RobotDuelGameMode.h"
#include "RobotCombat.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"

namespace
{
	TAutoConsoleVariable<int32> CVarVision(TEXT("rd.AI.Vision"), 1, TEXT("AI pilots notice enemies by a view cone, short range, gunfire and the minimap instead of line of sight all round. 0 = off (old), 1 = both sides, 2 = blue only, 3 = red only."));
	TAutoConsoleVariable<float> CVarCone(TEXT("rd.AI.ViewCone"), 60.f, TEXT("Half angle of an AI pilot's view cone round its torso, degrees."));
	constexpr float NearM = 8.f, LoudM = 50.f, RadarM = 75.f, GunfireM = 100.f;
	/** Under fire: the shooter is noticed inside this wider cone for this long, and a round this close is a near miss. */
	constexpr float AlertHalfDeg = 100.f, NearMissM = 5.f;
	/** A slow round is noticed in flight this far away when it will pass this close. */
	constexpr float RoundSeenM = 150.f, RoundPassM = 15.f;
	constexpr double AlertS = 3.0;
}

namespace RobotPerception
{
	bool UsesCone(const ARobotPawn* Observer)
	{
		if (!Observer) return false;
		const int32 V = CVarVision.GetValueOnGameThread();
		return V == 1 || (V == 2 && Observer->Team == 0) || (V == 3 && Observer->Team == 1);
	}

	bool InView(const ARobotPawn* Observer, const FVector& Point)
	{
		if (!Observer) return false;
		const FVector D = Point - Observer->GetActorLocation();
		if (D.SizeSquared2D() < 1.f) return true;
		const float Off = FMath::UnwindRadians(float(FMath::Atan2(D.Y, D.X)) - Observer->TorsoYaw);
		return FMath::Abs(Off) <= FMath::Clamp(CVarCone.GetValueOnGameThread(), 5.f, 180.f) * PI / 180.f;
	}

	bool NoticeRule(const ARobotPawn* Observer, const ARobotPawn* Target, const FVector& SeenPoint)
	{
		if (!UsesCone(Observer)) return true;
		if (!Observer || !Target) return false;
		const float Dist = float(FVector::Dist2D(Observer->GetActorLocation(), Target->GetActorLocation())) / RD_M;
		if (Dist < NearM || InView(Observer, SeenPoint)) return true;
		if (Target->SpotT > 0.f) return true; // a teammate's Spotter has it marked on everyone's screen
		// under fire from it: tracers and hits give the direction, so look wider that way
		if (UnderFireFrom(Observer, Target))
		{
			const FVector D = SeenPoint - Observer->GetActorLocation();
			// a traced trail (rocket, shell) leads straight to the shooter from any side
			if (Observer->bIncomingTraced) return true;
			if (FMath::Abs(FMath::UnwindRadians(float(FMath::Atan2(D.Y, D.X)) - Observer->TorsoYaw)) <= AlertHalfDeg * PI / 180.f) return true;
		}
		const bool bLoud = Target->Input.bFireL || Target->Input.bFireR || Target->Input.bFireS;
		return bLoud && Dist < LoudM;
	}

	bool Noticed(const ARobotPawn* Observer, const ARobotPawn* Target, FVector* SeenPoint)
	{
		FVector Point;
		if (!VisibleTarget(Observer, Target, &Point)) return false;
		if (SeenPoint) *SeenPoint = Point;
		return NoticeRule(Observer, Target, Point);
	}

	bool OnRadar(const ARobotPawn* Observer, const ARobotPawn* Target)
	{
		if (!Observer || !Target || Target->IsOut()) return false;
		if (Target->SpotT > 0.f && Target->Team != Observer->Team) return true; // revealed by a Spotter: on the team's radar on any map
		const ARobotWar* War = ARobotWar::Find(Observer);
		if (!War) return false; // the minimap is drawn on the war maps only
		const float Dist = float(FVector::Dist(Observer->GetActorLocation(), Target->GetActorLocation())) / RD_M;
		if (ARobotWeather::Hides(Observer, Target->GetActorLocation(), Dist)) return false; // in the woods, lost in the snow
		return Dist < RadarM || War->ZoneAt(Target->GetActorLocation()) || Target->bSafe;
	}

	float Heard(const ARobotPawn* Observer, const ARobotPawn* Target)
	{
		if (!Observer || !Target || Target->IsOut()) return 0.f;
		const float Dist = float(FVector::Dist(Observer->GetActorLocation(), Target->GetActorLocation())) / RD_M;
		float Range = 0.f;
		if (Target->Input.bFireL || Target->Input.bFireR || Target->Input.bFireS) Range = GunfireM;
		else if (Target->Vel.Size2D() > 1.5f)
		{
			// the step sound plays at mass / 45 t of full volume (FRobotSound::Step); a hover pod is quieter
			const float Volume = FMath::Clamp(Target->Stats.Mass / 45.f, 0.3f, 1.f);
			Range = (15.f + 25.f * Volume) * (Target->Loadout.Legs == TEXT("hover") ? 0.6f : 1.f);
		}
		return Range > 0.f && Dist < Range ? 1.f - Dist / Range : 0.f;
	}

	void NoteIncoming(ARobotPawn* Victim, ARobotPawn* Shooter, bool bTraced)
	{
		if (!Victim || !Shooter || Victim == Shooter || Victim->Team == Shooter->Team || !Victim->GetWorld()) return;
		const double Now = Victim->GetWorld()->GetTimeSeconds();
		// a traced trail is not forgotten because a bullet from the same shooter follows it
		Victim->bIncomingTraced = bTraced || (Victim->IncomingFrom.Get() == Shooter && Now - Victim->IncomingAt < AlertS && Victim->bIncomingTraced);
		Victim->IncomingFrom = Shooter;
		// A hit or a tracer gives the direction; how far away the shooter is only roughly. A trail seen in flight leads to it.
		const FVector Me = Victim->GetActorLocation(), Off = Shooter->GetActorLocation() - Me;
		Victim->IncomingOrigin = Me + Off * (bTraced ? 1.f : FMath::FRandRange(0.75f, 1.25f));
		Victim->IncomingAt = Now;
	}

	void NoteIncomingRound(ARobotPawn* Shooter, const FVector& Pos, const FVector& Vel, TArray<TWeakObjectPtr<ARobotPawn>>& Warned)
	{
		const URobotCombatSubsystem* C = Shooter ? URobotCombatSubsystem::Get(Shooter) : nullptr;
		if (!C || Vel.IsNearlyZero()) return;
		const FVector Dir = Vel.GetSafeNormal();
		for (ARobotPawn* X : C->AllRobots())
		{
			if (!X || X == Shooter || X->Team == Shooter->Team || X->IsOut() || Warned.Contains(X)) continue;
			const FVector Eye = X->TorsoPos(), To = Eye - Pos;
			const float Dist = float(To.Size()) / RD_M;
			if (Dist > RoundSeenM) continue;
			const float Ahead = float(FVector::DotProduct(To, Dir));
			if (Ahead <= 0.f) continue; // flying away
			if (float((To - Dir * Ahead).Size()) / RD_M > RoundPassM) continue; // not coming this way
			// the trail must be in sight: nothing solid between the robot and the round
			FHitResult Hit;
			if (C->FirstHit(Eye, (Pos - Eye).GetSafeNormal(), FMath::Max(0.f, Dist - 1.f), X, Hit)) continue;
			Warned.Add(X);
			NoteIncoming(X, Shooter, true);
		}
	}

	void NoteNearMiss(ARobotPawn* Shooter, const FVector& A, const FVector& B)
	{
		const URobotCombatSubsystem* C = Shooter ? URobotCombatSubsystem::Get(Shooter) : nullptr;
		if (!C) return;
		for (ARobotPawn* X : C->AllRobots())
			if (X && X != Shooter && X->Team != Shooter->Team && !X->IsOut()
				&& FMath::PointDistToSegment(X->TorsoPos(), A, B) < NearMissM * RD_M) NoteIncoming(X, Shooter);
	}

	bool UnderFireFrom(const ARobotPawn* Victim, const ARobotPawn* Shooter)
	{
		return Victim && Shooter && Victim->IncomingFrom.Get() == Shooter && Victim->GetWorld()
			&& Victim->GetWorld()->GetTimeSeconds() - Victim->IncomingAt < AlertS;
	}
}
