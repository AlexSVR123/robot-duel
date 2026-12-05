// The tactical stand's policies (RobotTacticalPolicy.h, docs/TACTICS.md). Each one reads only the view it is given.
// Keep this file to CoreMinimal.h and RobotTacticalPolicy.h: Tools/check_repository.py refuses anything else here.
#include "RobotTacticalPolicy.h"

namespace
{
	float Param(const TMap<FString, float>& Params, const TCHAR* Name, float Default)
	{
		const float* Value = Params.Find(Name);
		return Value ? *Value : Default;
	}

	FVector2D Point(const TMap<FString, float>& Params, const TCHAR* X, const TCHAR* Z)
	{
		return FVector2D(Param(Params, X, 0.f), Param(Params, Z, 0.f));
	}

	bool Within(const FVector2D& A, const FVector2D& B, float Metres) { return FVector2D::Distance(A, B) <= Metres; }

	/** The own gun a peek is timed for: the biggest single pull (bySingleRound false), or the biggest single round,
	 *  the one that lands in the moment the peek is out (a railgun rather than a rocket pod's four rockets). */
	const FRobotTacticalOwnGun* MainOwnGun(const FRobotTacticalSelf& Self, bool bBySingleRound = false)
	{
		const FRobotTacticalOwnGun* Best = nullptr;
		auto Weight = [bBySingleRound](const FRobotTacticalOwnGun& Gun) { return bBySingleRound ? Gun.Shot : Gun.Alpha; };
		for (const FRobotTacticalOwnGun& Gun : Self.Guns)
			if (Gun.bAlive && (!Best || Weight(Gun) > Weight(*Best))) Best = &Gun;
		return Best;
	}

	/** Where to go to fight the enemy in the open: at it, stopping Range metres short. Its place while it is in sight,
	 *  else where it was last seen, else Fallback (where it started). */
	struct FAdvance
	{
		FVector2D Last = FVector2D::ZeroVector;
		bool bSeen = false;
		void Order(const FRobotTacticalView& View, const FVector2D& Fallback, float Range, FRobotTacticalOrder& Out)
		{
			if (View.Enemy.bVisible) { Last = View.Enemy.Pos; bSeen = true; }
			Out.MoveTo = bSeen ? Last : Fallback;
			Out.Arrive = FMath::Max(1.f, Range);
		}
	};

	/** ai: no orders at all. The plain AI of its level flies it, exactly as in a test duel. */
	struct FPlainPolicy : public IRobotTacticalPolicy
	{
		virtual void Think(const FRobotTacticalView&, FRobotTacticalOrder&) override {}
	};

	/** push: walks straight at the enemy and fights it in the open from Range metres; it does not stop in cover. Until
	 *  it has seen the enemy it heads for (x, z), where the enemy starts. */
	struct FPushPolicy : public IRobotTacticalPolicy
	{
		FVector2D At;
		float Range = 15.f, Reached = -1.f;
		FAdvance Advance;
		explicit FPushPolicy(const TMap<FString, float>& P) : At(Point(P, TEXT("x"), TEXT("z"))), Range(FMath::Max(1.f, Param(P, TEXT("range"), 15.f))) {}
		virtual void Think(const FRobotTacticalView& View, FRobotTacticalOrder& Out) override
		{
			Advance.Order(View, At, Range, Out);
			if (Reached < 0.f && View.Enemy.bVisible && View.Enemy.Dist >= 0.f && View.Enemy.Dist <= Range + 1.f) Reached = View.Time;
		}
		virtual FString Notes() const override { return FString::Printf(TEXT("in_range_s=%.1f"), Reached); }
	};

	/** anchor: stays within Leash metres of (x, z) and fights from there; it never goes round a wall after its enemy.
	 *  wasteful = 1: it also fires past its level's heat limit, in long bursts until the guns lock. */
	struct FAnchorPolicy : public IRobotTacticalPolicy
	{
		FVector2D At;
		float Leash = 1.5f;
		bool bWasteful = false;
		explicit FAnchorPolicy(const TMap<FString, float>& P)
			: At(Point(P, TEXT("x"), TEXT("z"))), Leash(FMath::Max(0.5f, Param(P, TEXT("leash"), 1.5f))), bWasteful(Param(P, TEXT("wasteful"), 0.f) > 0.5f) {}
		virtual void Think(const FRobotTacticalView&, FRobotTacticalOrder& Out) override
		{
			Out.MoveTo = At;
			Out.Arrive = Leash;
			Out.bIgnoreHeatLimit = bWasteful;
		}
	};

	/** assault (an assault's attackers, docs/TACTICS.md "Assault"): goes for the objective, the circle of r metres round
	 *  (x, z). With an enemy in sight outside the objective it fights where it is, as the plain AI does (it holds its
	 *  range, the team picks the target); with nobody in sight it walks on to the objective, and once inside it holds it
	 *  and fights from there. rush = 1: it keeps walking in whatever it sees and fights on the way. The stand hands every
	 *  attacker the same objective as x, z and r. */
	struct FAssaultPolicy : public IRobotTacticalPolicy
	{
		FVector2D At;
		float R = 4.f;
		bool bRush = false;
		float FirstSight = -1.f, Reached = -1.f, InZone = 0.f;
		explicit FAssaultPolicy(const TMap<FString, float>& P)
			: At(Point(P, TEXT("x"), TEXT("z"))), R(FMath::Max(1.f, Param(P, TEXT("r"), 4.f))), bRush(Param(P, TEXT("rush"), 0.f) > 0.5f) {}
		virtual void Think(const FRobotTacticalView& View, FRobotTacticalOrder& Out) override
		{
			const bool bIn = Within(View.Self.Pos, At, R);
			if (bIn) { InZone += View.Dt; if (Reached < 0.f) Reached = View.Time; }
			if (View.Enemy.bVisible && FirstSight < 0.f) FirstSight = View.Time;
			if (bRush || bIn || !View.Enemy.bVisible)
			{
				Out.MoveTo = At;
				Out.Arrive = FMath::Max(1.f, R * 0.5f);
			}
		}
		virtual FString Notes() const override { return FString::Printf(TEXT("first_sight_s=%.1f reached_s=%.1f in_zone_s=%.1f"), FirstSight, Reached, InZone); }
	};

	/** stand (TC01 B): stands at (x, z) in the open and trades fire from there. */
	struct FStandPolicy : public IRobotTacticalPolicy
	{
		FVector2D At;
		float Arrive = 1.f;
		float Exposed = 0.f;
		explicit FStandPolicy(const TMap<FString, float>& P) : At(Point(P, TEXT("x"), TEXT("z"))), Arrive(FMath::Max(0.3f, Param(P, TEXT("arrive"), 1.f))) {}
		virtual void Think(const FRobotTacticalView& View, FRobotTacticalOrder& Out) override
		{
			if (View.Enemy.bVisible) Exposed += View.Dt;
			Out.MoveTo = At;
			Out.Arrive = Arrive;
		}
		virtual FString Notes() const override { return FString::Printf(TEXT("exposed_s=%.1f"), Exposed); }
	};

	/** kneel (TC05 A): walks to (x, z) as stand does and goes down on both knees there, to fight from behind the cover at
	 *  its waist. It gets up when the enemy is seen closer than Rise metres (0: never) and goes down again once it is seen
	 *  further than Rise + 3 m. It fires whenever the enemy is in sight and it is not on its way down or up. */
	struct FKneelPolicy : public IRobotTacticalPolicy
	{
		FVector2D At;
		float Arrive = 1.f, Rise = 0.f;
		bool bUp = false, bWasDown = false;
		float DownFor = 0.f, FirstDown = -1.f;
		int32 Downs = 0, Rises = 0;
		explicit FKneelPolicy(const TMap<FString, float>& P)
			: At(Point(P, TEXT("x"), TEXT("z"))), Arrive(FMath::Max(0.3f, Param(P, TEXT("arrive"), 1.f))), Rise(FMath::Max(0.f, Param(P, TEXT("rise"), 0.f))) {}
		virtual void Think(const FRobotTacticalView& View, FRobotTacticalOrder& Out) override
		{
			Out.MoveTo = At;
			Out.Arrive = Arrive;
			if (Rise > 0.f && View.Enemy.bVisible && View.Enemy.Dist >= 0.f)
			{
				if (!bUp && View.Enemy.Dist < Rise) { bUp = true; ++Rises; }
				else if (bUp && View.Enemy.Dist > Rise + 3.f) bUp = false;
			}
			Out.Kneel = !bUp && Within(View.Self.Pos, At, Arrive + 0.3f);
			const bool bDown = View.Self.Kneel >= 1.f;
			if (bDown)
			{
				DownFor += View.Dt;
				if (FirstDown < 0.f) FirstDown = View.Time;
				if (!bWasDown) ++Downs;
			}
			bWasDown = bDown;
		}
		virtual FString Notes() const override { return FString::Printf(TEXT("down_s=%.1f first_down_s=%.1f downs=%d rises=%d"), DownFor, FirstDown, Downs, Rises); }
	};

	/** peek (TC01 A): waits behind the wall at (coverX, coverZ) until its main gun is ready, steps out to (peekX, peekZ)
	 *  past the wall's end, fires and steps back before the reply: Linger seconds after the main gun has fired, or once
	 *  it has been in the enemy's sight for Exposure seconds, or after Timeout seconds out. Then it rests in cover for
	 *  at least Rest seconds. It fires whenever the enemy is in sight, as the plain AI does. The main gun: the biggest
	 *  pull (timeTo = 0) or the biggest single round (timeTo = 1). */
	struct FPeekPolicy : public IRobotTacticalPolicy
	{
		enum class EPhase : uint8 { Hide, Out, Back };
		FVector2D Cover, Out;
		float Exposure = 1.5f, Rest = 0.4f, Arrive = 1.f, Linger = 0.25f, Timeout = 5.f;
		bool bSingleRound = false;
		EPhase Phase = EPhase::Hide;
		float PhaseAt = 0.f, Exposed = 0.f, FiredAt = -1.f;
		int32 Peeks = 0, Fired = 0;
		float FirstPeek = -1.f, ExposedTotal = 0.f;
		explicit FPeekPolicy(const TMap<FString, float>& P)
			: Cover(Point(P, TEXT("coverX"), TEXT("coverZ"))), Out(Point(P, TEXT("peekX"), TEXT("peekZ"))),
			  Exposure(FMath::Max(0.1f, Param(P, TEXT("exposure"), 1.5f))), Rest(FMath::Max(0.f, Param(P, TEXT("rest"), 0.4f))),
			  Arrive(FMath::Max(0.3f, Param(P, TEXT("arrive"), 1.f))), Linger(FMath::Max(0.f, Param(P, TEXT("linger"), 0.25f))),
			  Timeout(FMath::Max(1.f, Param(P, TEXT("timeout"), 5.f))), bSingleRound(Param(P, TEXT("timeTo"), 0.f) > 0.5f) {}
		virtual void Think(const FRobotTacticalView& View, FRobotTacticalOrder& Order) override
		{
			const FRobotTacticalOwnGun* Main = MainOwnGun(View.Self, bSingleRound);
			// line of sight runs both ways: while it sees the enemy, the enemy can see it
			const bool bSeen = View.Enemy.bVisible;
			if (bSeen) ExposedTotal += View.Dt;
			switch (Phase)
			{
			case EPhase::Hide:
				if (Within(View.Self.Pos, Cover, Arrive + 0.3f) && View.Time - PhaseAt >= Rest && (!Main || Main->bReady))
				{
					Phase = EPhase::Out; PhaseAt = View.Time; Exposed = 0.f; FiredAt = -1.f; ++Peeks;
					if (FirstPeek < 0.f) FirstPeek = View.Time;
				}
				break;
			case EPhase::Out:
				if (bSeen) Exposed += View.Dt;
				if (FiredAt < 0.f && Main && Main->LastShot >= PhaseAt) { FiredAt = View.Time; ++Fired; }
				if ((FiredAt >= 0.f && View.Time - FiredAt >= Linger) || Exposed >= Exposure || View.Time - PhaseAt >= Timeout)
				{
					Phase = EPhase::Back; PhaseAt = View.Time;
				}
				break;
			case EPhase::Back:
				if (Within(View.Self.Pos, Cover, Arrive + 0.3f)) { Phase = EPhase::Hide; PhaseAt = View.Time; }
				break;
			}
			// where the phase it is in now wants it
			Order.MoveTo = Phase == EPhase::Out ? Out : Cover;
			Order.Arrive = Arrive;
		}
		virtual FString Notes() const override
		{
			return FString::Printf(TEXT("peeks=%d peek_shots=%d first_peek_s=%.1f exposed_s=%.1f"), Peeks, Fired, FirstPeek, ExposedTotal);
		}
	};

	/** core (TC03 B): every gun at the enemy's core (torso), nothing else. */
	struct FCorePolicy : public IRobotTacticalPolicy
	{
		virtual void Think(const FRobotTacticalView&, FRobotTacticalOrder& Out) override { Out.Zone = FName(TEXT("torso")); }
	};

	/** disarm (TC03 A): takes away the enemy's main gun, then goes for the core. The main gun is picked when the enemy
	 *  is first in sight: the most damage per second (codex numbers) among its guns that are still there and reach
	 *  this far, else among all its guns. aimAt = 0 shoots the arm that carries it (a gun on a shoulder: the gun),
	 *  1 the gun itself. guns = how many guns to take before the core. */
	struct FDisarmPolicy : public IRobotTacticalPolicy
	{
		bool bGunItself = false;
		int32 Want = 1;
		int32 Target = INDEX_NONE, Taken = 0;
		TSet<FName> Gone;
		float ChosenAt = -1.f, TakenAt = -1.f, Share = 0.f;
		FString Chosen;
		explicit FDisarmPolicy(const TMap<FString, float>& P)
			: bGunItself(Param(P, TEXT("aimAt"), 0.f) > 0.5f), Want(FMath::Max(1, FMath::RoundToInt(Param(P, TEXT("guns"), 1.f)))) {}
		virtual void Think(const FRobotTacticalView& View, FRobotTacticalOrder& Out) override
		{
			const FRobotTacticalEnemy& E = View.Enemy;
			for (const FRobotTacticalGun& Gun : E.Guns) if (Gun.bLost) Gone.Add(Gun.Slot);
			if (E.Guns.IsValidIndex(Target) && Gone.Contains(E.Guns[Target].Slot))
			{
				++Taken; TakenAt = View.Time; Target = INDEX_NONE;
			}
			if (Target == INDEX_NONE && Taken < Want && E.bVisible)
			{
				float Total = 0.f, Best = -1.f, BestInReach = -1.f;
				int32 Any = INDEX_NONE, InReach = INDEX_NONE;
				for (int32 I = 0; I < E.Guns.Num(); ++I)
				{
					const FRobotTacticalGun& Gun = E.Guns[I];
					Total += Gun.Dps;
					if (Gone.Contains(Gun.Slot)) continue;
					if (Gun.Dps > Best) { Best = Gun.Dps; Any = I; }
					if (Gun.Range >= E.Dist && Gun.Dps > BestInReach) { BestInReach = Gun.Dps; InReach = I; }
				}
				Target = InReach != INDEX_NONE ? InReach : Any;
				if (E.Guns.IsValidIndex(Target))
				{
					const FRobotTacticalGun& Gun = E.Guns[Target];
					if (ChosenAt < 0.f) { ChosenAt = View.Time; Share = Total > 0.f ? Gun.Dps / Total : 0.f; }
					Chosen += FString::Printf(TEXT("%s%s:%s"), Chosen.IsEmpty() ? TEXT("") : TEXT(","), *Gun.Slot.ToString(), *Gun.Id);
				}
			}
			if (E.Guns.IsValidIndex(Target)) Out.Zone = bGunItself ? E.Guns[Target].Part : E.Guns[Target].Mount;
			else Out.Zone = FName(TEXT("torso"));
		}
		virtual FString Notes() const override
		{
			return FString::Printf(TEXT("target=%s target_share=%.2f chosen_s=%.1f taken=%d taken_s=%.1f"), Chosen.IsEmpty() ? TEXT("none") : *Chosen, Share, ChosenAt, Taken, TakenAt);
		}
	};

	/** bait (TC04 A): shows itself past the wall's end to draw fire and goes back behind it (as peek, but out until it
	 *  is shot at or has been in sight Exposure seconds; flinch = 0: out the whole Exposure, shot at or not), until it
	 *  sees the enemy run hot; then it pushes: no more orders, the plain AI fights from there. Hot, by what this
	 *  observation shows:
	 *   - the target panel: OVERHEAT or core heat at 90%, or guns with hotShare of its damage per second at 90% heat
	 *     or locked;
	 *   - world cues only: guns with hotShare of its damage per second smoking, glowing white or venting, or a pause in
	 *     its fire: it fired in the last two seconds, it can see this robot, and it has not fired for Pause seconds.
	 *  After Limit seconds it pushes anyway. holdFire = 1: no shots of its own before the push. The push: range = 0
	 *  gives no more orders (the plain AI, which may fight from cover); range > 0 walks at the enemy as push does and
	 *  fights it in the open from that many metres. Its notes tell how close the enemy came to running hot: the hottest
	 *  gun and core the panel showed before the push (-1: no panel) and how many showings fire cut short. */
	struct FBaitPolicy : public IRobotTacticalPolicy
	{
		enum class EPhase : uint8 { Hide, Out, Back, Push };
		FVector2D Cover, Out;
		float Exposure = 1.2f, Rest = 1.f, Arrive = 1.f, HotShare = 0.5f, Limit = 15.f, Pause = 1.f, Timeout = 5.f, Range = 0.f;
		bool bHoldFire = false, bFlinch = true;
		FAdvance Advance;
		EPhase Phase = EPhase::Hide;
		float PhaseAt = 0.f, Shown = 0.f, LastFire = -1.e6f, PushAt = -1.f, GunHeatMax = -1.f, CoreHeatMax = -1.f;
		int32 Shows = 0, Flinches = 0;
		FString Cue = TEXT("none");
		explicit FBaitPolicy(const TMap<FString, float>& P)
			: Cover(Point(P, TEXT("coverX"), TEXT("coverZ"))), Out(Point(P, TEXT("peekX"), TEXT("peekZ"))),
			  Exposure(FMath::Max(0.1f, Param(P, TEXT("exposure"), 1.2f))), Rest(FMath::Max(0.f, Param(P, TEXT("rest"), 1.f))),
			  Arrive(FMath::Max(0.3f, Param(P, TEXT("arrive"), 1.f))), HotShare(FMath::Clamp(Param(P, TEXT("hotShare"), 0.5f), 0.05f, 1.f)),
			  Limit(FMath::Max(0.f, Param(P, TEXT("limit"), 15.f))), Pause(FMath::Max(0.f, Param(P, TEXT("pause"), 1.f))),
			  Timeout(FMath::Max(1.f, Param(P, TEXT("timeout"), 5.f))), Range(FMath::Max(0.f, Param(P, TEXT("range"), 0.f))),
			  bHoldFire(Param(P, TEXT("holdFire"), 0.f) > 0.5f), bFlinch(Param(P, TEXT("flinch"), 1.f) > 0.5f) {}

		/** The hottest the panel has shown the enemy's live guns and core so far. */
		void NoteHeat(const FRobotTacticalEnemy& E)
		{
			if (!E.bVisible || !E.bPanel) return;
			CoreHeatMax = FMath::Max(CoreHeatMax, E.bOverheated ? 1.f : E.CoreHeat);
			for (const FRobotTacticalGun& Gun : E.Guns)
				if (!Gun.bLost) GunHeatMax = FMath::Max(GunHeatMax, Gun.bLocked ? 1.f : Gun.Heat);
		}

		bool Hot(const FRobotTacticalView& View, const TCHAR*& Why) const
		{
			const FRobotTacticalEnemy& E = View.Enemy;
			if (!E.bVisible) return false;
			if (E.bPanel && (E.bOverheated || E.CoreHeat >= 0.9f)) { Why = TEXT("panel_core"); return true; }
			float Live = 0.f, HotDps = 0.f;
			for (const FRobotTacticalGun& Gun : E.Guns)
			{
				if (Gun.bLost) continue;
				Live += Gun.Dps;
				const bool bHotGun = E.bPanel ? (Gun.bLocked || Gun.Heat >= 0.9f) : (Gun.bSmoke || Gun.Glow >= 3 || Gun.bVent);
				if (bHotGun) HotDps += Gun.Dps;
			}
			if (Live > 0.f && HotDps / Live >= HotShare) { Why = E.bPanel ? TEXT("panel_guns") : TEXT("cue_guns"); return true; }
			if (!E.bPanel && Pause > 0.f && Phase == EPhase::Out && Shown >= Pause && View.Time - LastFire >= Pause && View.Time - LastFire <= Pause + 2.f)
			{
				Why = TEXT("cue_pause");
				return true;
			}
			return false;
		}

		virtual void Think(const FRobotTacticalView& View, FRobotTacticalOrder& Order) override
		{
			if (Phase == EPhase::Push)
			{
				if (Range > 0.f) Advance.Order(View, Out, Range, Order);
				return;
			}
			if (View.Enemy.bVisible) { Advance.Last = View.Enemy.Pos; Advance.bSeen = true; }
			if (View.Enemy.bFiringSeen || View.Enemy.bFiringHeard) LastFire = View.Time;
			NoteHeat(View.Enemy);
			const TCHAR* Why = nullptr;
			const bool bHot = Hot(View, Why);
			if (bHot || View.Time >= Limit)
			{
				Phase = EPhase::Push; PushAt = View.Time;
				Cue = bHot ? FString(Why) : FString(TEXT("limit"));
				if (Range > 0.f) Advance.Order(View, Out, Range, Order);
				return;
			}
			switch (Phase)
			{
			case EPhase::Hide:
				if (Within(View.Self.Pos, Cover, Arrive + 0.3f) && View.Time - PhaseAt >= Rest) { Phase = EPhase::Out; PhaseAt = View.Time; Shown = 0.f; ++Shows; }
				break;
			case EPhase::Out:
			{
				if (View.Enemy.bVisible) Shown += View.Dt;
				const bool bShotAt = bFlinch && Shown > 0.f && Shown < Exposure && View.Self.UnderFireAge < 0.25f;
				if (Shown >= Exposure || bShotAt || View.Time - PhaseAt >= Timeout) { Phase = EPhase::Back; PhaseAt = View.Time; Flinches += bShotAt ? 1 : 0; }
				break;
			}
			case EPhase::Back:
				if (Within(View.Self.Pos, Cover, Arrive + 0.3f)) { Phase = EPhase::Hide; PhaseAt = View.Time; }
				break;
			case EPhase::Push:
				break;
			}
			Order.MoveTo = Phase == EPhase::Out ? Out : Cover;
			Order.Arrive = Arrive;
			Order.bHoldFire = bHoldFire;
		}
		virtual FString Notes() const override
		{
			return FString::Printf(TEXT("shows=%d push_s=%.1f cue=%s flinched=%d gun_heat_max=%.2f core_heat_max=%.2f"), Shows, PushAt, *Cue, Flinches, GunHeatMax, CoreHeatMax);
		}
	};
}

TArray<FString> RobotTacticalPolicies::Ids()
{
	return { TEXT("ai"), TEXT("push"), TEXT("anchor"), TEXT("stand"), TEXT("peek"), TEXT("core"), TEXT("disarm"), TEXT("bait"), TEXT("kneel"), TEXT("assault") };
}

bool RobotTacticalPolicies::Exists(const FString& Id)
{
	return Ids().Contains(Id);
}

TArray<FString> RobotTacticalPolicies::ParamNames(const FString& Id)
{
	if (Id == TEXT("anchor")) return { TEXT("x"), TEXT("z"), TEXT("leash"), TEXT("wasteful") };
	if (Id == TEXT("stand")) return { TEXT("x"), TEXT("z"), TEXT("arrive") };
	if (Id == TEXT("kneel")) return { TEXT("x"), TEXT("z"), TEXT("arrive"), TEXT("rise") };
	if (Id == TEXT("push")) return { TEXT("x"), TEXT("z"), TEXT("range") };
	if (Id == TEXT("peek")) return { TEXT("coverX"), TEXT("coverZ"), TEXT("peekX"), TEXT("peekZ"), TEXT("exposure"), TEXT("rest"), TEXT("arrive"), TEXT("linger"), TEXT("timeout"), TEXT("timeTo") };
	if (Id == TEXT("disarm")) return { TEXT("aimAt"), TEXT("guns") };
	if (Id == TEXT("assault")) return { TEXT("x"), TEXT("z"), TEXT("r"), TEXT("rush") };
	if (Id == TEXT("bait")) return { TEXT("coverX"), TEXT("coverZ"), TEXT("peekX"), TEXT("peekZ"), TEXT("exposure"), TEXT("rest"), TEXT("arrive"), TEXT("hotShare"), TEXT("limit"), TEXT("pause"), TEXT("timeout"), TEXT("holdFire"), TEXT("range"), TEXT("flinch") };
	return {};
}

TArray<FString> RobotTacticalPolicies::RequiredParams(const FString& Id)
{
	if (Id == TEXT("anchor") || Id == TEXT("stand") || Id == TEXT("kneel")) return { TEXT("x"), TEXT("z") };
	if (Id == TEXT("assault")) return { TEXT("x"), TEXT("z"), TEXT("r") };
	if (Id == TEXT("peek") || Id == TEXT("bait")) return { TEXT("coverX"), TEXT("coverZ"), TEXT("peekX"), TEXT("peekZ") };
	return {};
}

TSharedPtr<IRobotTacticalPolicy> RobotTacticalPolicies::Make(const FString& Id, const TMap<FString, float>& Params)
{
	if (Id == TEXT("ai")) return MakeShared<FPlainPolicy>();
	if (Id == TEXT("push")) return MakeShared<FPushPolicy>(Params);
	if (Id == TEXT("anchor")) return MakeShared<FAnchorPolicy>(Params);
	if (Id == TEXT("stand")) return MakeShared<FStandPolicy>(Params);
	if (Id == TEXT("kneel")) return MakeShared<FKneelPolicy>(Params);
	if (Id == TEXT("peek")) return MakeShared<FPeekPolicy>(Params);
	if (Id == TEXT("core")) return MakeShared<FCorePolicy>();
	if (Id == TEXT("disarm")) return MakeShared<FDisarmPolicy>(Params);
	if (Id == TEXT("bait")) return MakeShared<FBaitPolicy>(Params);
	if (Id == TEXT("assault")) return MakeShared<FAssaultPolicy>(Params);
	return nullptr;
}
