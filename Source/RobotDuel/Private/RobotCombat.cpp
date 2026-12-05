#include "RobotCombat.h"
#include "RobotSuperActors.h"
#include "RobotPerception.h"
#include "RobotLocale.h"
#include "RobotSound.h"
#include "RobotFx.h"
#include "RobotDynamicArmor.h"
#include "RobotCoreArmor.h"
#include "RobotAtmosphere.h"
#include "RobotHitFeedback.h"
#include "RobotHitCallouts.h"
#include "RobotMatchStats.h"
#include "RobotPartLockTelemetry.h"
#include "RobotCritZones.h"
#include "RobotLossCause.h"
#include "Misc/ScopeExit.h"
#include "RobotBlastModel.h"

#include "RobotPawn.h"
#include "RobotLossFeedback.h"
#include "RobotProjectile.h"
#include "RobotArena.h"
#include "RobotScars.h"
#include "RobotWeaponFx.h"
#include "RobotModules.h"
#include "RobotWar.h"
#include "RobotNet.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "CollisionQueryParams.h"
#include "Engine/OverlapResult.h"

namespace
{
	// A plate hit can recurse through raw armor damage, overflow and body damage.
	// Apply spawn resistance once to that target's damage transaction.
	thread_local const ARobotPawn* SpawnDefenseTarget=nullptr;
	// A weak distant fragment may chip armor, but cannot roll a full-strength
	// reactor/ammo critical (and recursively multiply a tiny outer-band hit).
	thread_local const ARobotPawn* NonCriticalSplashTarget=nullptr;
	struct FSpawnDefenseScope
	{
		const ARobotPawn* Previous;
		FSpawnDefenseScope(const ARobotPawn* Target,float& Damage):Previous(SpawnDefenseTarget)
		{
			if(Target && Target!=Previous)if(const auto* W=ARobotWar::Find(Target))Damage*=W->SpawnDamageTaken(Target);
			SpawnDefenseTarget=Target;
		}
		~FSpawnDefenseScope(){SpawnDefenseTarget=Previous;}
	};
	const FName NTorso(TEXT("torso"));
	const FName NCockpit(TEXT("cockpit"));
	const FLinearColor ColSpark(1.f, 0.83f, 0.54f);
	const FLinearColor ColFire(1.f, 0.6f, 0.23f);
	const FLinearColor ColGrey(0.81f, 0.84f, 0.86f);
	const FLinearColor ColWarn(0.95f, 0.76f, 0.19f);

	FString Fmt0(float V) { return FString::Printf(TEXT("%d"), FMath::RoundToInt(V)); }

	/** Zone mode (RobotCritZones.h): Src's direct hit on part Key of T met the weak zone Zone. It sets off that zone's
	 *  crit when the round reached the part, the part is below rules.critBelowCore now and T has not had it yet. */
	void ZoneCrit(URobotCombatSubsystem& C, ARobotPawn* T, ARobotPawn* Src, FName Key, ERobotCritZone Zone, bool bReached)
	{
		const FRobotPart* Part = T ? T->Part(Key) : nullptr;
		if (!Part || T->bDead) return;
		FRobotCritHit Hit;
		Hit.Zone = Zone;
		Hit.bReached = bReached;
		Hit.PartHp01 = Part->bDestroyed ? 0.f : FMath::Clamp(Part->Hp / FMath::Max(1.f, Part->MaxHp), 0.f, 1.f);
		if (const FCritDef* Def = FRobotCritZones::ZoneEffect(Hit, C.Data().Rules, T->Facts.CritIds()))
		{
			const FCritDef Effect = *Def;
			C.ApplyCrit(T, Src, Effect, FRobotCritZones::ZoneLabel(Zone));
		}
	}
	FActorSpawnParameters AlwaysSpawn()
	{
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		return P;
	}
}

URobotCombatSubsystem* URobotCombatSubsystem::Get(const UObject* WorldContext)
{
	UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	return W ? W->GetSubsystem<URobotCombatSubsystem>() : nullptr;
}

const FRobotDuelData& URobotCombatSubsystem::Data() const
{
	return URobotDuelDataSubsystem::D(this);
}

void URobotCombatSubsystem::Tick(float Dt)
{
	Time += Dt;
	// timers (copy out the due ones first: a timer may add more)
	if (Timers.Num())
	{
		TArray<TFunction<void()>> Due;
		for (int32 i = Timers.Num() - 1; i >= 0; --i)
		{
			if (Timers[i].T <= Time) { Due.Add(MoveTemp(Timers[i].Fn)); Timers.RemoveAtSwap(i); }
		}
		for (TFunction<void()>& Fn : Due) { if (Fn) Fn(); }
	}
	for (int32 i = LogLines.Num() - 1; i >= 0; --i)
	{
		LogLines[i].Age += Dt;
		if (LogLines[i].Age > 6.f) LogLines.RemoveAt(i);
	}
	for (int32 i = Floaters.Num() - 1; i >= 0; --i)
	{
		FRobotFloatingText& F = Floaters[i];
		F.Age += Dt;
		F.Pos.Z += 120.f * Dt;
		if (F.Age > 1.1f) Floaters.RemoveAtSwap(i);
	}
	FRobotHitCallouts::Tick(GetWorld());
	FRobotMatchStats::Tick(GetWorld(), Dt);
}

// ------------------------------------------------------------------ robots

void URobotCombatSubsystem::RegisterRobot(ARobotPawn* R) { Robots.AddUnique(R); }
void URobotCombatSubsystem::UnregisterRobot(ARobotPawn* R) { Robots.Remove(R); }

TArray<ARobotPawn*> URobotCombatSubsystem::AllRobots() const
{
	TArray<ARobotPawn*> Out;
	for (const TWeakObjectPtr<ARobotPawn>& W : Robots) { if (ARobotPawn* R = W.Get()) Out.Add(R); }
	return Out;
}

bool URobotCombatSubsystem::Friendly(const ARobotPawn* T, const ARobotPawn* Src)
{
	return Src && T && Src != T && Src->Team == T->Team;
}

void URobotCombatSubsystem::Later(float Sec, TFunction<void()> Fn)
{
	Timers.Add({ Time + Sec, MoveTemp(Fn) });
}

void URobotCombatSubsystem::Log(const FString& Text, const FLinearColor& Color, int32 Team, bool bTeamOnly)
{
	if (FRobotNet::HasRemotes(this) && !FRobotNet::bReplaying) FRobotNet::Record(this, MoveTemp(FRobotNetEvent(ERobotNetEv::Log).SetStr(Text).SetCol(Color).SetU(FMath::Clamp(Team+1,0,2)).SetU2(bTeamOnly?1:0)));
	FCombatLogLine L; L.Text = Text; L.Color = Color; L.Team=Team; L.bTeamOnly=bTeamOnly;
	LogLines.Add(L);
	// Keep enough history that hidden enemy purchases cannot evict allied combat events.
	while (LogLines.Num() > 18) LogLines.RemoveAt(0);
}

void URobotCombatSubsystem::Float(const FVector& Pos, const FString& Text, const FLinearColor& Color, float Size)
{
	if (bMuteFloat) return;
	if (FRobotNet::HasRemotes(this) && !FRobotNet::bReplaying && FRobotNet::Mute == 0)
		FRobotNet::Record(this, MoveTemp(FRobotNetEvent(ERobotNetEv::Float).SetA(Pos).SetStr(Text).SetCol(Color).SetF(0, Size)));
	if (Floaters.Num() > 80) Floaters.RemoveAt(0);
	FRobotFloatingText F; F.Pos = Pos; F.Text = Text; F.Color = Color; F.Size = Size;
	Floaters.Add(F);
}

// ------------------------------------------------------------------ effects

void URobotCombatSubsystem::FxSparks(const FVector& Pos, const FLinearColor& Color, float Scale)
{
	FRobotFx::Sparks(this, Pos, Color, Scale);
}

void URobotCombatSubsystem::FxBeam(const FVector& A, const FVector& B, const FLinearColor& Color, float WidthM, float Life)
{
	FRobotFx::Beam(this, A, B, Color, WidthM, Life);
}

void URobotCombatSubsystem::FxBlast(const FVector& Pos, float RadiusM, const FLinearColor& Color)
{
	FRobotFx::Blast(this, Pos, RadiusM, Color);
}

void URobotCombatSubsystem::FxFlash(const FVector& Pos, const FLinearColor& Color, float Intensity, float RadiusM)
{
	FRobotFx::Flash(this, Pos, Color, Intensity, RadiusM);
}

// ------------------------------------------------------------------ shots

bool URobotCombatSubsystem::FirstHit(const FVector& Origin, const FVector& Dir, float FarM, const AActor* Ignore, FHitResult& Out) const
{
	FCollisionQueryParams Q(SCENE_QUERY_STAT(RobotShot), true);
	if (Ignore)
	{
		Q.AddIgnoredActor(Ignore);
		// a robot's own drones never block its shots
		if (const URobotModuleComponent* MC = URobotModuleComponent::Of(Ignore))
			for (const ARobotDrone* D : MC->Drones) if (IsValid(D)) Q.AddIgnoredActor(D);
		if (const ARobotDrone* Dr = Cast<ARobotDrone>(Ignore))
			if (const URobotModuleComponent* MC = URobotModuleComponent::Of(Dr->Robot.Get()))
				for (const ARobotDrone* D : MC->Drones) if (IsValid(D)) Q.AddIgnoredActor(D);
	}
	// a side's own decoys never stop its shots or its looks
	const int32 ShooterTeam=ARobotBulwark::TeamOf(Ignore);
	ARobotDecoy::IgnoreFriendly(Q,ShooterTeam,GetWorld());
	// Render meshes may still be rebuilding. The live panel field supplies the
	// ballistic surface, including holes, instead of a stale physics triangle mesh.
	const float FarCm=FMath::Max(0.f,FarM*RD_M);
	bool bHit=GetWorld()->LineTraceSingleByChannel(Out,Origin,Origin+Dir*FarCm,ECC_Visibility,Q);
	float Nearest=bHit?FVector::Dist(Origin,Out.ImpactPoint):FarCm;
	for (const auto& W : URobotCoreArmor::ActivePanels())
	{
		URobotCoreArmor* Panel=W.Get();
		if (!Panel || !Panel->IsArmorActive() || Panel->GetWorld()!=GetWorld() || !Panel->GetOwner() || Panel->GetOwner()==Ignore || Panel->GetOwner()->IsActorBeingDestroyed()) continue;
		FHitResult Candidate;
		if (Panel->TraceRay(Origin,Dir,Nearest,Candidate))
		{
			const float Distance=FVector::Dist(Origin,Candidate.ImpactPoint);
			if (!bHit || Distance<Nearest) { Out=Candidate;Nearest=Distance;bHit=true; }
		}
	}
	// Bulwark walls stop the other side only, so they are traced here rather than in the physics scene
	FHitResult Wall;
	if (ARobotBulwark::Trace(GetWorld(),Origin,Dir,Nearest,ShooterTeam,Wall)) { Out=Wall;bHit=true; }
	return bHit;
}

ARobotProjectile* URobotCombatSubsystem::SpawnProjectile(ARobotPawn* Owner, const FRobotShot& Shot, const FVector& O, const FVector& Dir,
	ARobotPawn* HomingTarget, FName HomingKey, float TurnDeg, float ConeCos)
{
	if (FRobotNet::IsClient(this)) return nullptr; // online client: rounds come from the server
	ARobotProjectile* P = GetWorld()->SpawnActor<ARobotProjectile>(ARobotProjectile::StaticClass(), O, Dir.Rotation(), AlwaysSpawn());
	if (!P) { FRobotPartLockTelemetry::FinishedRound(Shot); return nullptr; }
	if (URobotModuleComponent* MC = URobotModuleComponent::Of(Owner)) MC->ShieldShotOut(O, Dir); // its own field opens to let it out
	P->Init(Owner, Shot, O, Dir);
	if (HomingTarget) P->SetHoming(HomingTarget, HomingKey, TurnDeg, ConeCos);
	if (FRobotNet::ForwardTime > 0.f)
	{
		// a friend fired this a little while ago (half their ping): fly it forward so it is where they expect
		const float Fwd = FRobotNet::ForwardTime;
		TGuardValue<float> NoNest(FRobotNet::ForwardTime, 0.f);
		for (float T = Fwd; T > 0.f && IsValid(P) && !P->IsActorBeingDestroyed(); T -= 1.f / 60.f)
			P->Tick(FMath::Min(T, 1.f / 60.f));
		if (!IsValid(P) || P->IsActorBeingDestroyed()) return nullptr;
	}
	P->NetAnnounce();
	return P;
}

#include "RobotBallistics.h"

void URobotCombatSubsystem::Hitscan(ARobotPawn* Owner, const FRobotShot& Shot, const FVector& O, const FVector& Dir)
{
	if (FRobotNet::IsClient(this)) return; // online client: the server decides
	ON_SCOPE_EXIT { FRobotPartLockTelemetry::FinishedRound(Shot); };
	const FRobotGunCredit Mastery(Owner, Shot); // what this shot does counts for the gun that fired it
	const FWeaponDef& D = Shot.Def;
	FHitResult Hit;
	const float Reach=FRobotBallistics::Unlimited(D)?FRobotBallistics::SceneReachM(this,O):D.Range;
	const bool bHit=FirstHit(O,Dir,Reach,Owner,Hit);
	const FVector End=bHit?FVector(Hit.ImpactPoint):O+Dir*Reach*RD_M;
	RobotPerception::NoteNearMiss(Owner, O, End); // a beam or a rail flash past a robot shows where it came from
	if (URobotModuleComponent* Own = URobotModuleComponent::Of(Owner)) Own->ShieldShotOut(O, Dir); // its own field opens to let it out
	// A shot the target's field soaks whole (no burn-through for its kind) is drawn to the field, with no impact on the
	// armour inside it: the field's own flash shows the hit. Damage still comes from the real hit below.
	FVector Shown = End; bool bShownHit = bHit;
	if (bHit)
		if (const ARobotPawn* T = Cast<ARobotPawn>(Hit.GetActor()))
			if (!T->bDead && !T->IsShopSafe() && !Friendly(T, Owner))
				if (const URobotModuleComponent* Field = URobotModuleComponent::Of(T))
				{
					const float* PassShare = Data().Rules.Shield.Pass.Find(D.Kind);
					float Tt = 0.f;
					if (Field->ShieldUp() && (!PassShare || *PassShare <= 0.f) && Field->ShieldSegment(O, End, Tt)) { Shown = O + (End - O) * Tt; bShownHit = false; }
				}
	if (D.Kind == TEXT("beam")) { LaserShot(Owner, Shot, O, Dir, Hit, bHit); FRobotWeaponFx::Hitscan(this, D, O, Shown, bShownHit, Hit); return; }
	if (FRobotWeaponFx::Hitscan(this, D, O, Shown, bShownHit, Hit)) {} // a tier II/III fusion gun draws its own shot
	else if (D.Kind == TEXT("rail"))
	{
		FxBeam(O, Shown, URobotDuelDataSubsystem::HexColor(D.Col, FLinearColor(0.62f, 0.89f, 1.f)), 0.16f * (D.bHeavy ? 1.5f : 1.f), 0.35f);
		FxBeam(O, Shown, FLinearColor::White, 0.05f, 0.2f);
	}
	else if (D.Kind == TEXT("arc"))
	{
		// jagged bolt: a few short straight segments with random kinks
		const int32 N=FMath::Clamp(FMath::RoundToInt(FVector::Dist(O,Shown)/(2.2f*RD_M)),3,96);
		FVector Prev = O;
		for (int32 i = 1; i <= N; ++i)
		{
			FVector P = FMath::Lerp(O, Shown, float(i) / N);
			if (i < N) P += FMath::VRand() * 40.f;
			FxBeam(Prev, P, URobotDuelDataSubsystem::HexColor(D.Col, FLinearColor(0.78f, 0.66f, 1.f)), D.BoltW > 0.f ? D.BoltW : 0.07f, 0.12f);
			Prev = P;
		}
	}
	else
	{
		FxBeam(O, Shown, URobotDuelDataSubsystem::HexColor(D.Col, FLinearColor(1.f, 0.35f, 0.29f)), D.BeamW > 0.f ? D.BeamW : 0.09f, 0.12f);
	}
	if (bHit)
	{
		FRobotShot Delivered=Shot;const float Distance=FVector::Dist(O,End)/RD_M;
		const float Efficiency=D.Kind==TEXT("rail")?FRobotBallistics::KineticEfficiency(D,Distance):FRobotBallistics::EnergyEfficiency(D,Distance);
		Delivered.Damage*=Efficiency;Delivered.Pen*=FMath::Sqrt(Efficiency);Delivered.Def.Burn.Dps*=Efficiency;Delivered.Def.Incend.Dps*=Efficiency;
		Impact(Owner,Delivered,Hit,Dir,Delivered.Damage,false);
		if (D.Kind == TEXT("arc"))
		{
			ArcChain(Owner,Delivered,Hit);
			TWeakObjectPtr<ARobotPawn> WO = Owner;
			for (int32 k = 1; k < FMath::Max(1, D.Chains); ++k)
			{
				const FRobotShot S = Delivered; const FHitResult H = Hit;
				Later(0.06f * k, [this, WO, S, H]() { ArcChain(WO.Get(), S, H); });
			}
		}
	}
}

void URobotCombatSubsystem::ArcChain(ARobotPawn* Owner, const FRobotShot& Shot, const FHitResult& Hit)
{
	if (FRobotNet::IsClient(this)) return; // online client: the server decides
	const FRobotGunCredit Mastery(Owner, Shot); // the later jumps of a chain arrive on a timer, outside Hitscan
	const FVector Pt = Hit.ImpactPoint;
	const float Dmg = Shot.Damage * Shot.Def.Chain;
	// the bolt jumps to a nearby enemy drone first
	if (URobotModulesSubsystem* MS = URobotModulesSubsystem::Get(this))
	{
		ARobotDrone* Best = nullptr; float Bd = 9.f * RD_M;
		for (ARobotDrone* Dr : MS->HostileDrones(Owner ? Owner->Team : -1))
		{
			if (Dr == Hit.GetActor()) continue;
			const float Dd = FVector::Dist(Dr->GetActorLocation(), Pt);
			if (Dd < Bd) { Bd = Dd; Best = Dr; }
		}
		if (Best) { FxBeam(Pt, Best->GetActorLocation(), FLinearColor(0.78f, 0.66f, 1.f), 0.045f, 0.12f); Best->Hurt(Dmg, Owner, TEXT("arc")); return; }
	}
	ARobotPawn* T = Cast<ARobotPawn>(Hit.GetActor());
	if (!T || T->bDead) return;
	const FHitZoneRef* Z = T->ZoneOf(Hit.GetComponent());
	FName Best = NAME_None; float Bd = 1e12f;
	for (const TPair<FName, FRobotPart>& P : T->Parts)
	{
		if ((Z && P.Key == Z->Zone) || !P.Value.IsAlive() || P.Value.bDestroyed) continue;
		const float Dd = FVector::DistSquared(T->PartPos(P.Key), Pt);
		if (Dd < Bd) { Bd = Dd; Best = P.Key; }
	}
	if (Best.IsNone()) return;
	const FVector Pp = T->PartPos(Best);
	FxBeam(Pt, Pp, FLinearColor(0.78f, 0.66f, 1.f), 0.045f, 0.12f);
	FArmorResult Ign;
	DamagePart(T, Best, Dmg, Shot.Pen, -1.f, Owner, &Pp, false, Ign);
}

FImpactResult URobotCombatSubsystem::Impact(ARobotPawn* Owner, const FRobotShot& Shot, const FHitResult& Hit, const FVector& Dir, float Dmg, bool bRocket, int32 Bounces)
{
	if (FRobotNet::IsClient(this)) return FImpactResult(); // online client: the server decides
	FImpactResult Out;
	Out.bHitSomething = true;
	const FWeaponDef& D = Shot.Def;
	const FRulesDef& R = Data().Rules;
	const FVector Pt = Hit.ImpactPoint;
	const float Pen = Shot.Pen;
	const bool bKinetic = !D.IsSplashy() && !D.bHold && D.Kind != TEXT("flame") && D.Kind != TEXT("beam") && D.Kind != TEXT("arc");
	if(auto* Solid=Cast<URobotDynamicArmor>(Hit.GetComponent()))
		return Solid->Impact(this,Owner,Shot,Hit,Dir,Dmg,Bounces);

	if (ARobotBulwark* Wall = Cast<ARobotBulwark>(Hit.GetActor()))
	{
		// the energy wall soaks the shot
		Wall->Absorb(Dmg, Pt, Owner);
		FRobotFx::Sparks(this, Pt, FLinearColor(0.56f, 0.91f, 1.f), 0.6f + FMath::Min(Dmg / 40.f, 1.2f), Hit.ImpactNormal);
		return Out;
	}
	if (ARobotDecoy* Dc = Cast<ARobotDecoy>(Hit.GetActor()))
	{
		// a hologram: it sparks and shows a number like the real robot would, then pops when it has had enough
		Dc->Hurt(Dmg, Pt);
		if (bKinetic) FRobotFx::ImpactDebris(this, Pt, Dir, Hit.ImpactNormal, Dmg, false, false, ERobotBlastSurface::Metal, D.Speed);
		else FRobotFx::Sparks(this, Pt, ColSpark, 0.6f, Hit.ImpactNormal);
		if (!D.IsSplashy() && D.Kind != TEXT("flame")) FRobotSound::Impact(this, ERobotSurface::Metal, Dmg, false, Pt);
		Float(Pt, Fmt0(Dmg), FLinearColor(0.66f, 0.83f, 1.f), Dmg > 40.f ? 1.3f : 1.f);
		return Out;
	}
	if (ARobotDrone* Dr = Cast<ARobotDrone>(Hit.GetActor()))
	{
		const ARobotPawn* DroneOwner = Dr->Robot.Get();
		if (DroneOwner && (DroneOwner->bDead || Friendly(DroneOwner, Owner))) return Out;
		if (DroneOwner != Owner) { const float Before=Dr->Hp;Dr->Hurt(Dmg,Owner,D.Kind);if(Owner)Owner->Tally.Hits++;if(DroneOwner)FRobotHitFeedback::Confirm(Owner,DroneOwner,Before-Dr->Hp); }
		if (!bKinetic) FRobotFx::Sparks(this, Pt, ColSpark, 0.5f, Hit.ImpactNormal);
		if (bKinetic) FRobotFx::ImpactDebris(this, Pt, Dir, Hit.ImpactNormal, Dmg, false, false, ERobotBlastSurface::Metal, D.Speed);
		if (!D.IsSplashy() && D.Kind != TEXT("flame")) FRobotSound::Impact(this, ERobotSurface::Metal, Dmg * 0.6f, false, Pt);
		return Out;
	}
	if (ARobotPawn* T = Cast<ARobotPawn>(Hit.GetActor()))
	{
		const FHitZoneRef* Z = T->ZoneOf(Hit.GetComponent());
		if (!Z) return Out;
		// energy shield: the field takes the hit first (travelling rounds were already stopped at the field)
		if (!Shot.bPastShield && !T->IsShopSafe() && !T->bDead && !Friendly(T, Owner))
			if (URobotModuleComponent* MC = URobotModuleComponent::Of(T))
				if (MC->ShieldUp())
				{
					const FVector2D Rr = MC->ShieldRadii();
					const FVector From = Pt - Dir * (FMath::Max(Rr.X, Rr.Y) * 2.5f);
					float Tt = 0.f;
					const FVector Sp = MC->ShieldSegment(From, Pt, Tt) ? From + (Pt - From) * Tt : Pt;
					const float Pass = MC->ShieldHit(Owner, D.Kind, Sp, Dmg);
					Out.bShield = true; Out.Pass = Pass;
					if (Pass <= 0.01f) return Out;
					Dmg = Pass; // what burns through goes on to the armour
				}
		const FName Key = Z->Zone;
		const FVector N = Hit.ImpactNormal;
		const bool bFlame = D.Kind == TEXT("flame");
		const float Cos = bFlame ? -1.f : FMath::Abs(FVector::DotProduct(N, Dir)); // flames wrap round: no angle, no ricochet
		const int32 Tile = (Z->Tile != INDEX_NONE && T->Tiles.IsValidIndex(Z->Tile) && T->Tiles[Z->Tile].bAlive) ? Z->Tile : INDEX_NONE;
		FRobotPart* Part = T->Part(Key);

		if (T->IsShopSafe() || T->bDead || Friendly(T, Owner)) return Out;
		FSpawnDefenseScope SpawnGuard(T,Dmg);if(Dmg<=0.f)return Out;
		FRobotPartLockTelemetry::Contact(Owner, Shot, T, Key);
		T->RecordImpact(Hit, Dir, D.Impulse, Dmg, Pen, false);
		// The first stage converts only front Core tiles hit by solid kinetic rounds.
		// Other weapon families keep their native damage response until calibrated.
		const bool bCoreKinetic=(D.Kind==TEXT("bullet") || D.Kind==TEXT("rail")) && !D.IsSplashy() && !D.bHold;
		URobotCoreArmor* CoreArmor=Tile!=INDEX_NONE && bCoreKinetic?T->EnsureCoreArmor(Tile):nullptr;
		float SurfaceArmor = Tile != INDEX_NONE ? T->Tiles[Tile].Armor : Part ? Part->Armor : 0.f;
		if (CoreArmor) SurfaceArmor*=CoreArmor->MaterialPath(Pt-Dir*.2f,Dir)/FMath::Max(.01f,CoreArmor->ThicknessCm)*FMath::Max(Cos,R.SlopeMinCos);
		const bool bPerforated = !bFlame && Pen > SurfaceArmor / FMath::Max(Cos >= 0.f ? Cos : 1.f, R.SlopeMinCos);
		Out.bPenetrated = bPerforated;

		// glancing hit: the round may skip off, leaving only a scrape
		if (Cos >= 0.f && D.Ric > 0.f && Bounces < R.Ricochet.MaxBounces && Part)
		{
			const float Surf = Tile != INDEX_NONE ? T->Tiles[Tile].Ric : Part->Ric;
			const float Arm = SurfaceArmor;
			const float Ch = URobotDuelDataSubsystem::RicochetChance(R, Surf, D.Ric, Cos, Pen, Arm);
			if (Ch > 0.f && FMath::FRand() < Ch)
			{
				const float Sc = Dmg * R.Ricochet.Scrape;
				if (CoreArmor) CoreArmor->ApplyKineticHit(Hit,Dir,Sc,Pen,true);
				if (Tile != INDEX_NONE) DamageTileRaw(T, Tile, URobotDuelDataSubsystem::ResolveArmor(R, Sc, Pen, Arm, -1.f).Dmg, Owner, 0.f, true);
				else if (Part->IsAlive()) ApplyPartDamage(T, Key, URobotDuelDataSubsystem::ResolveArmor(R, Sc, Pen, Arm, -1.f).Dmg, Owner);
				Float(Pt, TEXT("Ricochet"), ColGrey, 0.85f);
				T->AddImpactMark(Hit, Dir, Dmg, false, true);
				if (!bKinetic) FRobotFx::Sparks(this, Pt, ColSpark, 0.6f, FMath::GetReflectionVector(Dir, N));
				if (bKinetic) FRobotFx::ImpactDebris(this, Pt, Dir, N, Dmg, false, true, ERobotBlastSurface::Metal, D.Speed);
				FRobotSound::Impact(this, ERobotSurface::Metal, Dmg, true, Pt);
				T->Tally.Rics++;
				FRobotHitFeedback::Confirm(Owner,T,Sc);
				Out.bRic = true; Out.Normal = N;
				Out.bPenetrated = false;
				return Out;
			}
		}

		const bool bHeld = D.bHold; // a continuous beam leaves its own melt scar and effects (RobotLaser.cpp)
		if (!bFlame && !bHeld) T->AddImpactMark(Hit, Dir, Dmg, bPerforated, false);
		if (bKinetic) FRobotFx::ImpactDebris(this, Pt, Dir, N, Dmg, bPerforated, false, ERobotBlastSurface::Metal, D.Speed);
		FRobotWeaponFx::Impact(this, D, Hit, Dir, Dmg, true, bPerforated); // tier II/III guns: their own splash and wound
		if (!bFlame && !bHeld && !D.IsSplashy()) FRobotSound::Impact(this, ERobotSurface::Metal, Dmg * (bPerforated ? 1.3f : 1.f), false, Pt); // blasts make their own noise
		// zone crits: the weak zone is the one the round met, before this hit changes the robot (an arm it tears off
		// still carried its gun); fire wraps round and never picks a zone
		const ERobotCritZone CritZone = !bFlame && FRobotCritZones::Mode(this) == ERobotCritMode::Zone ? FRobotCritZones::ZoneOfPart(*T, Key, Dir) : ERobotCritZone::None;
		FArmorResult Res;
		const bool bOk = Tile != INDEX_NONE ? DamageTile(T, Tile, Dmg, Pen, Cos, Owner, &Pt, false, Res,CoreArmor?&Dir:nullptr) : DamagePart(T, Key, Dmg, Pen, Cos, Owner, &Pt, false, Res);
		if (bOk && Owner) Owner->Tally.Hits++;
		if(bOk)FRobotHitFeedback::Confirm(Owner,T,Dmg);
		if (bOk && CritZone != ERobotCritZone::None) ZoneCrit(*this, T, Owner, Key, CritZone, Tile == INDEX_NONE || bPerforated);
		if (D.Impulse > 0.f && T->Stats.Mass > 0.f) T->AddImpulseMs(Dir * (D.Impulse / T->Stats.Mass));

		// fire: flamethrowers always, fused fire guns by chance, incendiary rounds module by chance (rockets always)
		if (D.bHasBurn && bOk && !T->bDead) Ignite(T, Key, Tile, D.Burn.Dps, D.Burn.Time, Owner, true, Pt);
		if (D.bHasIncend && bOk && !T->bDead && FMath::FRand() < D.Incend.Chance) Ignite(T, Key, Tile, D.Incend.Dps, D.Incend.Time, Owner, true, Pt);
		const FFittedModule* Inc = (!Shot.bNoMods && Owner) ? Owner->Stats.Mod(TEXT("incendiary")) : nullptr;
		if (Inc && bOk && !T->bDead && (D.Kind == TEXT("bullet") || D.IsSplashy() || bFlame) && (bRocket || FMath::FRand() < Inc->S.Chance))
			Ignite(T, Key, Tile, Inc->S.Dps * (bRocket ? Inc->S.RocketMult : 1.f), Inc->S.Time * (bRocket ? 1.3f : 1.f), Owner, false, Pt);

		if (!bFlame)
		{
			if (!bHeld && !bKinetic) FRobotFx::Sparks(this, Pt, D.Kind == TEXT("beam") ? FLinearColor(1.f, 0.54f, 0.42f) : D.Kind == TEXT("arc") ? FLinearColor(0.78f, 0.66f, 1.f) : ColSpark, 0.6f + FMath::Min(Dmg / 40.f, 1.5f), N);
			// DamageTile already spends residual penetration on the underlying part.
			// Spall is visual feedback above, never a second random damage roll.
		}
		return Out;
	}

	if (ARobotBarrel* B = Cast<ARobotBarrel>(Hit.GetActor()))
	{
		B->Push(Dir, D.Impulse);
		B->TakeHit(Dmg, Owner);
		if (!bKinetic) FRobotFx::Sparks(this, Pt, ColSpark, 0.6f, Hit.ImpactNormal);
		if (bKinetic) FRobotFx::ImpactDebris(this, Pt, Dir, Hit.ImpactNormal, Dmg, false, false, ERobotBlastSurface::Metal, D.Speed);
		if (!D.IsSplashy() && D.Kind != TEXT("flame")) FRobotSound::Impact(this, ERobotSurface::Metal, Dmg + 10.f, false, Pt);
		return Out;
	}
	if (UPrimitiveComponent* C = Hit.GetComponent())
	{
		if (C->IsSimulatingPhysics())
		{
			const float Dv = FMath::Min(D.Impulse * 0.6f + 0.4f, 14.f) * 0.5f;
			C->AddImpulseAtLocation(Dir * Dv * RD_M * C->GetMass(), Pt);
		}
	}
	if (!D.bHold && !bKinetic) FRobotFx::Sparks(this, Pt, ColSpark, 0.5f, Hit.ImpactNormal);
	if (bKinetic)
	{
		FRobotFx::WorldImpact(this,Hit,Dir,Dmg,FRobotFx::SurfaceAt(Hit),D.Speed);
	}
	// a held beam slowly melts and cracks breakable blocks
	if (D.bHold)
		if (ARobotArena* Ar = Cast<ARobotArena>(Hit.GetActor())) Ar->HitStructure(Hit.GetComponent(), Dmg * 0.6f, Pt, Dir);
	// rounds chip concrete and walls (a chipped hollow, flying chips) and wear down breakable blocks
	if (!D.IsSplashy() && D.Kind != TEXT("flame") && D.Kind != TEXT("beam") && D.Kind != TEXT("arc"))
	{
		UPrimitiveComponent* HitC = Hit.GetComponent();
		if (ARobotArena* Ar = Cast<ARobotArena>(Hit.GetActor())) Ar->HitStructure(HitC, Dmg, Pt, Dir);
	}
	if (!bKinetic && !D.IsSplashy() && D.Kind != TEXT("flame") && !D.bHold)
		if (auto* Air = URobotAtmosphereSubsystem::Get(this))
			Air->AddCloud(ERobotAerosol::Dust, Pt + Hit.ImpactNormal * 20.f, 0.35f + FMath::Sqrt(FMath::Max(0.f, Dmg)) * 0.05f, 0.4f, 3.f);
	// level ground thuds like earth; walls, rocks and blocks crack like concrete
	if (!D.IsSplashy() && D.Kind != TEXT("flame") && !D.bHold)
	{
		const auto Surface=FRobotFx::SurfaceAt(Hit);
		FRobotSound::Impact(this,Surface==ERobotImpactSurface::Metal?ERobotSurface::Metal:Surface==ERobotImpactSurface::Soil || Surface==ERobotImpactSurface::Snow || Surface==ERobotImpactSurface::Wood?ERobotSurface::Dirt:ERobotSurface::Concrete,Dmg,false,Pt);
	}
	FRobotWeaponFx::Impact(this, D, Hit, Dir, Dmg, false, false); // tier II/III guns: gouges, burn figures, burning gel...
	return Out;
}

// ------------------------------------------------------------------ damage

bool URobotCombatSubsystem::DamageTile(ARobotPawn* T, int32 TileIdx, float Raw, float Pen, float Cos, ARobotPawn* Src, const FVector* Pt, bool bSplash, FArmorResult& Out,const FVector* ShotDirection)
{
	if (FRobotNet::IsClient(this)) return false; // online client: the server decides
	FSpawnDefenseScope SpawnGuard(T,Raw);if(Raw<=0.f)return false;
	if (!T || T->bDead || !T->Tiles.IsValidIndex(TileIdx) || !T->Tiles[TileIdx].bAlive || Friendly(T, Src)) return false;
	RobotPerception::NoteIncoming(T, Src); // the robot hit knows where it came from
	if (T->IsShopSafe()) { if (Pt && !bSplash && FMath::FRand() < 0.25f) Float(*Pt, TEXT("Shop shield"), FLinearColor(0.5f, 0.9f, 1.f), 0.8f); return false; }
	const FRobotDuelData& DD = Data();
	const FRulesDef& R = DD.Rules;
	if (T->FortT > 0.f) if (const FSuperDef* F = DD.Supers.Find(TEXT("fortress"))) Raw *= F->Taken;
	if (T->MarkT > 0.f) if (const FSuperDef* Sp = DD.Supers.Find(TEXT("spotter"))) Raw *= Sp->Mark;
	FArmorTile& Tl = T->Tiles[TileIdx];
	if (const FFittedModule* Era = T->Stats.Mod(TEXT("reactiveArmor")))
	{
		if (!Tl.bEra && Raw >= 18.f) // reactive tile: blows outward and breaks up the hit
		{
			Tl.bEra = true; Raw *= 1.f - Era->S.Cut; Pen *= 0.6f;
			const FVector P0 = Pt ? *Pt : Tl.Mesh->GetComponentLocation();
			FxBlast(P0, 0.6f, FLinearColor(1.f, 0.81f, 0.54f));
			if (!bSplash) Float(P0, TEXT("Reactive"), FLinearColor(1.f, 0.81f, 0.54f), 0.85f);
		}
	}
	const FName Zone = Tl.Zone;
	FRobotPart* Part = T->Part(Zone);
	float SurfaceArmor=Tl.Armor;
	if (ShotDirection && Pt && Tl.CoreArmor && Tl.CoreArmor->IsArmorActive())
	{
		const float Path=Tl.CoreArmor->MaterialPath(*Pt-*ShotDirection*.2f,*ShotDirection);
		// DamageTile applies slope below. Remove that factor here because the
		// measured ray path already includes angle and all surviving material.
		SurfaceArmor*=Path/FMath::Max(.01f,Tl.CoreArmor->ThicknessCm)*(Cos>=0.f?FMath::Max(Cos,R.SlopeMinCos):1.f);
		FHitResult Contact(T,Tl.CoreArmor.Get(),*Pt,-*ShotDirection);
		Contact.ImpactPoint=*Pt;
		Contact.ImpactNormal=Tl.CoreArmor->GetForwardVector();
		if (FVector::DotProduct(Contact.ImpactNormal,*ShotDirection)>0.f) Contact.ImpactNormal*=-1.f;
		Tl.CoreArmor->ApplyKineticHit(Contact,*ShotDirection,Raw,Pen,false);
	}
	const float A = Cos >= 0.f ? SurfaceArmor / FMath::Max(Cos, R.SlopeMinCos) : SurfaceArmor;
	if (!bSplash && Pen > A && Part && Part->IsAlive())
	{
		// the round out-pierces the plate: it punches a hole and goes on into the part with the pen it has left
		// the bypass is capped (rules.plateBypassMax) so even the hardest round leaves part of its damage in an intact plate;
		// the cap eases off as the plate is cut through, since a plate with no material left on the shot line holds nothing back
		const float Nominal = Cos >= 0.f ? Tl.Armor / FMath::Max(Cos, R.SlopeMinCos) : Tl.Armor;
		const float Intact = Nominal > 0.f ? FMath::Clamp(A / Nominal, 0.f, 1.f) : 0.f;
		const float Cap = FMath::Lerp(1.f, FMath::Clamp(R.PlateBypassMax, 0.f, 1.f), Intact);
		const float Pf = FMath::Min((Pen - A) / Pen, Cap), Keep = Raw * (1.f - Pf) * R.PlateSoak;
		float Dealt = DamageTileRaw(T, TileIdx, Keep, Src, 0.f, true);
		const FArmorResult R2 = URobotDuelDataSubsystem::ResolveArmor(R, Raw * Pf, Pen - A, Part->Armor, Cos);
		if (!T->bDead) Dealt += ApplyPartDamage(T, Zone, R2.Dmg, Src);
		if (Src && Src != T) Src->Tally.Dmg += Dealt;
		T->Facts.Taken += Dealt;
		CreditSupers(T, Src, Dealt, Zone);
		if (Pt) Float(*Pt, FString::Printf(TEXT("Pierced %s"), *Fmt0(Keep + R2.Dmg)), FLinearColor(1.f, 0.69f, 0.54f), Keep + R2.Dmg > 40.f ? 1.3f : 1.f);
		Out.Dmg = Keep + R2.Dmg;
		return true;
	}
	// stopped by the plate: the plate takes the hit, only a small shake reaches the part
	Out = URobotDuelDataSubsystem::ResolveArmor(R, Raw, Pen, SurfaceArmor, Cos);
	const float Dealt = DamageTileRaw(T, TileIdx, Out.Dmg, Src, Pen);
	if (Src && Src != T) Src->Tally.Dmg += Dealt;
	T->Facts.Taken += Dealt;
	CreditSupers(T, Src, Dealt, Zone);
	if (Pt && (!bSplash || Out.Dmg > 1.f)) Float(*Pt, Fmt0(Out.Dmg), FLinearColor(0.66f, 0.83f, 1.f), bSplash ? 0.8f : Out.Dmg > 40.f ? 1.3f : 1.f);
	return true;
}

void URobotCombatSubsystem::CreditSupers(ARobotPawn* T, ARobotPawn* Src, float Dealt, FName Zone)
{
	if (Dealt <= 0.f || !T) return;
	T->CreditSuperAction(Dealt, true);
	if (Src && Src != T && Src->Team != T->Team) Src->CreditSuperAction(Dealt, false);
	FRobotHitCallouts::ReportDealt(Src, T, Dealt, Zone); // the damage counter (RobotHitCallouts.h)
	FRobotMatchStats::NoteDamage(T, Src, Dealt); // assists and time in combat for the results table
}

float URobotCombatSubsystem::DamageTileRaw(ARobotPawn* T, int32 TileIdx, float Dmg, ARobotPawn* Src, float Pen, bool bNoBleed)
{
	if (FRobotNet::IsClient(this)) return 0.f; // online client: the server decides
	FSpawnDefenseScope SpawnGuard(T,Dmg);if(Dmg<=0.f)return 0.f;
	if (!T || !T->Tiles.IsValidIndex(TileIdx)) return 0.f;
	FArmorTile& Tl = T->Tiles[TileIdx];
	if (!Tl.bAlive || T->IsShopSafe() || Friendly(T, Src)) return 0.f;
	const FRulesDef& R = Data().Rules;
	const FName Zone = Tl.Zone;
	float Dealt = FMath::Min(Dmg, Tl.Hp);
	Tl.Hp -= Dmg;
	{
		const FRobotPart* Part = T->Part(Zone);
		if (Part && Part->IsAlive() && !bNoBleed) Dealt += ApplyPartDamage(T, Zone, Dmg * R.TileBleed, Src);
	}
	if (Tl.Hp <= 0.f)
	{
		const float Over = -Tl.Hp;
		Tl.Hp = 0.f;
		T->BreakTile(TileIdx);
		if (Src && Src != T) Src->Tally.Plates++;
		const FRobotPart* Part = T->Part(Zone);
		if (Over > 0.f && Part && Part->IsAlive() && !T->bDead)
			Dealt += ApplyPartDamage(T, Zone, URobotDuelDataSubsystem::ResolveArmor(R, Over * R.TileOverflow, Pen, Part->Armor, -1.f).Dmg, Src);
	}
	else T->SetTileStage(TileIdx);
	return Dealt;
}

bool URobotCombatSubsystem::DamagePart(ARobotPawn* T, FName Key, float Raw, float Pen, float Cos, ARobotPawn* Src, const FVector* Pt, bool bSplash, FArmorResult& Out)
{
	if (FRobotNet::IsClient(this)) return false; // online client: the server decides
	FSpawnDefenseScope SpawnGuard(T,Raw);if(Raw<=0.f)return false;
	if (!T || T->bDead || Friendly(T, Src)) return false;
	RobotPerception::NoteIncoming(T, Src);
	if (T->IsShopSafe()) { if (Pt && !bSplash && FMath::FRand() < 0.25f) Float(*Pt, TEXT("Shop shield"), FLinearColor(0.5f, 0.9f, 1.f), 0.8f); return false; }
	const FRobotPart* Part = T->Part(Key);
	if (!Part || (Part->bDestroyed && Part->Kind != ERobotPartKind::Cockpit && Part->Kind != ERobotPartKind::Torso)) return false;
	const FRobotDuelData& DD = Data();
	if (T->FortT > 0.f) if (const FSuperDef* F = DD.Supers.Find(TEXT("fortress"))) Raw *= F->Taken;
	if (T->MarkT > 0.f) if (const FSuperDef* Sp = DD.Supers.Find(TEXT("spotter"))) Raw *= Sp->Mark;
	Out = URobotDuelDataSubsystem::ResolveArmor(DD.Rules, Raw, Pen, Part->Armor, Cos);
	const float Dealt = ApplyPartDamage(T, Key, Out.Dmg, Src);
	if (Src && Src != T) Src->Tally.Dmg += Dealt;
	T->Facts.Taken += Dealt;
	CreditSupers(T, Src, Dealt, Key);
	if (Pt && (!bSplash || Out.Dmg > 1.f))
	{
		const bool bMine = Src && Src->IsPlayerControlled();
		const FLinearColor Col = T->IsPlayerControlled() ? FLinearColor(1.f, 0.48f, 0.4f) : bMine ? FLinearColor(1.f, 0.88f, 0.54f) : FLinearColor::White;
		Float(*Pt, Fmt0(Out.Dmg), Col, bSplash ? 0.8f : Out.Dmg > 40.f ? 1.3f : 1.f);
	}
	return true;
}

float URobotCombatSubsystem::ApplyPartDamage(ARobotPawn* T, FName Key, float Dmg, ARobotPawn* Src)
{
	if (FRobotNet::IsClient(this)) return 0.f; // online client: the server decides
	FSpawnDefenseScope SpawnGuard(T,Dmg);if(Dmg<=0.f)return 0.f;
	if (!T || T->IsShopSafe() || Friendly(T, Src)) return 0.f;
	FRobotPart* Part = T->Part(Key);
	if (!Part) return 0.f;
	const FRobotDuelData& DD = Data();
	const FPilotDef& P = DD.Pilot;
	const FRulesDef& R = DD.Rules;
	float Dealt = 0.f;
	if (Part->Kind == ERobotPartKind::Cockpit)
	{
		const bool bWasBroken = Part->bDestroyed;
		HurtPilot(T, Dmg * (bWasBroken ? P.ExposedBleed : P.CockpitBleed), Src);
		Part = T->Part(Key);
		if (!bWasBroken)
		{
			Part->Hp -= Dmg; Dealt = Dmg;
			if (Part->Hp <= 0.f)
			{
				Part->Hp = 0.f; Part->bDestroyed = true;
				FRobotPartLockTelemetry::PartDestroyed(T, Key, Src);
				T->OnCockpitBroken();
				if (T->Facts.CockpitBrokenAt < 0.f) T->Facts.CockpitBrokenAt = FRobotLossCause::Now(this);
				Log(FString::Printf(TEXT("%s: cockpit broken open, pilot exposed"), *T->RobotName), T->TeamColor);
				FxSparks(T->PartPos(Key), FLinearColor(0.75f, 0.94f, 1.f), 2.f);
				if (Src && Src != T) Src->Tally.Parts++;
				FRobotHitCallouts::ReportPart(Src, T, ERobotHitEvent::CockpitBreach);
			}
		}
		else Dealt = Dmg;
		T->TintPart(Key);
		return Dealt;
	}
	if (Part->Kind == ERobotPartKind::Torso)
	{
		Part->Hp -= Dmg; Dealt = Dmg;
		const float Hp = Part->Hp, Max = Part->MaxHp;
		if (const FRobotPart* Ck = T->Part(NCockpit)) { if (Ck->bDestroyed) HurtPilot(T, Dmg * P.ExposedTorsoBleed, Src); }
		if (!T->bDead && T != NonCriticalSplashTarget && FRobotCritZones::Mode(this) == ERobotCritMode::Random
			&& FRobotCritZones::RandomRoll(Hp, Max, R, [] { return FMath::FRand(); })) Crit(T, Src);
		T->TintPart(Key);
		Part = T->Part(Key);
		if (Part && Part->Hp <= 0.f) { Part->Hp = 0.f; DestroyRobot(T, Src); }
		return Dealt;
	}
	Part->Hp -= Dmg; Dealt = Dmg;
	if (Part->Hp <= 0.f)
	{
		const float Over = -Part->Hp;
		const ERobotPartKind Kind = Part->Kind;
		Part->Hp = 0.f;
		DestroyPart(T, Key, Src);
		if (Over > 0.f && Kind != ERobotPartKind::Weapon) Dealt += ApplyPartDamage(T, NTorso, Over * R.LimbOverflowToTorso, Src);
	}
	T->TintPart(Key);
	return Dealt;
}

void URobotCombatSubsystem::HurtPilot(ARobotPawn* T, float D, ARobotPawn* Src)
{
	if (FRobotNet::IsClient(this)) return; // online client: the server decides
	FSpawnDefenseScope SpawnGuard(T,D);if(D<=0.f)return;
	if (!T || T->IsOut() || T->IsShopSafe() || D <= 0.f || Friendly(T, Src)) return;
	T->PilotHp -= D;
	if (T->PilotHp <= 0.f)
	{
		T->PilotHp = 0.f;
		FRobotLossCause::NoteOut(*T, true);
		T->bKO = true;
		++T->Tally.Deaths;
		if(IsValid(Src) && Src!=T && Src->Team!=T->Team)++Src->Tally.Kills;
		FRobotMatchStats::NoteKill(Src, T);
		FRobotHitCallouts::ReportKill(Src, T);
		T->OnCockpitBroken();
		Log(FString::Printf(TEXT("%s: pilot knocked out"), *T->RobotName), T->TeamColor);
		TGuardValue<TWeakObjectPtr<ARobotPawn>> DefeatScope(DefeatSource,TWeakObjectPtr<ARobotPawn>(Src));
		OnRobotOut.Broadcast(T, TEXT("Pilot knocked out"));
	}
}

void URobotCombatSubsystem::Crit(ARobotPawn* T, ARobotPawn* Src)
{
	if (FRobotNet::IsClient(this)) return; // online client: the server decides
	const TArray<FCritDef>& Crits = Data().Rules.Crits;
	if (!Crits.Num()) return;
	const FCritDef C = Crits[FMath::RandRange(0, Crits.Num() - 1)];
	ApplyCrit(T, Src, C);
}

void URobotCombatSubsystem::ApplyCrit(ARobotPawn* T, ARobotPawn* Src, const FCritDef& C, const FString& Zone)
{
	if (FRobotNet::IsClient(this) || !T) return; // online client: the server decides
	FRobotCritTaken Taken;
	Taken.Id = C.Id; Taken.Name = C.Name; Taken.Zone = Zone; Taken.At = FRobotLossCause::Now(this);
	T->Facts.Crits.Add(Taken);
	if (Zone.IsEmpty()) Log(FRobotLocale::Source(TEXT("%s: %s"), *T->RobotName, *C.Name), ColWarn);
	else
	{
		// zone mode: the victim's log and the attacker's notice name the effect and the zone
		Log(FRobotLocale::Source(TEXT("%s: %s (%s hit)"), *T->RobotName, *C.Name, *Zone), ColWarn);
		FRobotLossFeedback::ReportCrit(Src, T, C.Name, Zone);
	}
	T->FxCooling *= C.Cooling;
	T->FxTurn *= C.Turn;
	if (C.PilotDamage > 0.f) HurtPilot(T, C.PilotDamage, Src);
	if (C.CoreDamage > 0.f) { FxBlast(T->TorsoPos(), 1.5f, FLinearColor(1.f, 0.55f, 0.2f)); ApplyPartDamage(T, NTorso, C.CoreDamage, Src); }
}

void URobotCombatSubsystem::DestroyPart(ARobotPawn* T, FName Key, ARobotPawn* Src)
{
	if (FRobotNet::IsClient(this)) return; // online client: the server decides
	FRobotPart* Part = T->Part(Key);
	if (!Part || Part->bDestroyed) return;
	Part->bDestroyed = true;
	FRobotPartLockTelemetry::PartDestroyed(T, Key, Src);
	if (Src && Src != T) Src->Tally.Parts++;
	const FVector Pos = T->PartPos(Key);
	FString Msg = FString::Printf(TEXT("%s: %s destroyed"), *T->RobotName, *Part->Label.ToLower());
	// What this cost the robot in guns, for the attacker's notice (RobotLossFeedback.h).
	FName LostGunKey; FString LostGun, LostArm;
	if (Part->Kind == ERobotPartKind::Arm)
	{
		const FName WKey(*(TEXT("w_") + Key.ToString()));
		if (FRobotPart* W = T->Part(WKey))
		{
			if (!W->bDestroyed)
			{
				W->bDestroyed = true; W->Hp = 0.f; Msg += FString::Printf(TEXT(", %s lost"), *W->Label.ToLower());
				LostGunKey = WKey; LostGun = W->Label; LostArm = Part->Label;
			}
			// The failed shoulder carries its weapon in one constrained assembly.

		}
	}
	else if (Part->Kind == ERobotPartKind::Leg)
	{
		Msg += TEXT(", immobilised");
		if (T->Facts.ImmobilisedAt < 0.f) T->Facts.ImmobilisedAt = FRobotLossCause::Now(this);
	}
	else if (Part->Kind == ERobotPartKind::Weapon) { LostGunKey = Key; LostGun = Part->Label; }
	Log(Msg, T->TeamColor);
	bool bLostMainGun = false;
	if (!LostGun.IsEmpty())
	{
		const int32 Main = T->MainGunIndex();
		const bool bMainGun = T->Weapons.IsValidIndex(Main) && T->Weapons[Main].PartKey == LostGunKey;
		bLostMainGun = bMainGun;
		if (bMainGun && T->Facts.MainGunLostAt < 0.f) T->Facts.MainGunLostAt = FRobotLossCause::Now(this);
		FRobotLossFeedback::Report(Src, T, LostGun, LostArm, bMainGun);
	}
	// the attacker's callout (RobotHitCallouts.h): losing the main gun outranks the limb it hung on
	if (Part->Kind == ERobotPartKind::Arm || Part->Kind == ERobotPartKind::Leg || Part->Kind == ERobotPartKind::Weapon)
		FRobotHitCallouts::ReportPart(Src, T, bLostMainGun ? ERobotHitEvent::Disarmed
			: Part->Kind == ERobotPartKind::Arm ? ERobotHitEvent::ArmOff
			: Part->Kind == ERobotPartKind::Leg ? ERobotHitEvent::LegOff : ERobotHitEvent::GunOff);
	FxBlast(Pos, 1.2f, FLinearColor(1.f, 0.6f, 0.25f));
	FRobotSound::PartDestroyed(this, Pos);
	T->DetachPart(Key);
}

void URobotCombatSubsystem::DestroyRobot(ARobotPawn* T, ARobotPawn* Src)
{
	if (FRobotNet::IsClient(this)) return; // online client: the server decides
	if (!T || T->bDead) return;
	// A wreck's core can break after the pilot was already knocked out.
	// That is still one elimination, one death and one credited killing blow.
	const bool bWasIn = !T->IsOut();
	if(bWasIn)
	{
		FRobotLossCause::NoteOut(*T, false); // before the arms come off below
		++T->Tally.Deaths;
		if(IsValid(Src) && Src!=T && Src->Team!=T->Team)++Src->Tally.Kills;
	}
	T->bDead = true;
	if (bWasIn) { FRobotMatchStats::NoteKill(Src, T); FRobotHitCallouts::ReportKill(Src, T); } // a pilot knocked out earlier was reported then
	FRobotPartLockTelemetry::PartDestroyed(T, NTorso, Src);
	Log(FString::Printf(TEXT("%s: core destroyed"), *T->RobotName), T->TeamColor);
	const FVector Tp = T->TorsoPos();
	FxBlast(Tp, 2.6f, FLinearColor(1.f, 0.55f, 0.2f));
	FRobotSound::RobotDestroyed(this, Tp);
	Shake = 1.f;
	for (const TCHAR* K : { TEXT("armL"), TEXT("armR"), TEXT("legL"), TEXT("legR"), TEXT("w_shoulderL"), TEXT("w_shoulderR") })
	{
		const FName Key(K);
		FRobotPart* P = T->Part(Key);
		if (P && !P->bDetached) { P->bDestroyed = true; T->DetachPart(Key, 2.2f); }
	}
	T->Burns.Reset();
	T->OnDestroyed();
	TGuardValue<TWeakObjectPtr<ARobotPawn>> DefeatScope(DefeatSource,TWeakObjectPtr<ARobotPawn>(Src));
	OnRobotOut.Broadcast(T, TEXT("Core destroyed"));
}

void URobotCombatSubsystem::Ignite(ARobotPawn* T, FName Key, int32 Tile, float Dps, float Dur, ARobotPawn* Src, bool bQuiet, const FVector& Pt)
{
	if (FRobotNet::IsClient(this)) return; // online client: the server decides
	const FRobotPart* Part = T ? T->Part(Key) : nullptr;
	if (!Part || !Part->IsAlive() || T->bDead) return;
	for (FRobotBurn& B : T->Burns)
	{
		if (B.Key == Key && B.Tile == Tile) { B.Dps = FMath::Max(B.Dps, Dps); B.T = FMath::Max(B.T, Dur); B.Src = Src; return; }
	}
	if (T->Burns.Num() >= Data().Rules.MaxBurns)
	{
		T->Burns.Sort([](const FRobotBurn& A, const FRobotBurn& B) { return A.T < B.T; });
		T->Burns.RemoveAt(0);
	}
	FRobotBurn B; B.Key = Key; B.Tile = Tile; B.Dps = Dps; B.T = Dur; B.Src = Src;
	T->Burns.Add(B);
	if (!bQuiet) Float(Pt, TEXT("On fire"), ColFire, 0.85f);
	T->TintPart(Key);
}

float URobotCombatSubsystem::BlastExposure(const FVector& Origin, const FVector& Point, const AActor* Target) const
{
	return FRobotBlastModel::Exposure(GetWorld(), Origin, Point, Target);
}

void URobotCombatSubsystem::Explode(const FVector& Pos, float RadiusM, float Dmg, float Pen, float Impulse, ARobotPawn* Src, const FString& Blast, const FRobotBlastHit* Hit, const FHitResult* Contact, const FString& Sound)
{
	if (FRobotNet::IsClient(this)) return; // online client: the server decides
	if (Pos.ContainsNaN() || !FMath::IsFinite(RadiusM) || !FMath::IsFinite(Dmg) || !FMath::IsFinite(Pen) || !FMath::IsFinite(Impulse)) return;
	RadiusM = FMath::Clamp(RadiusM, 0.f, 100.f); Dmg = FMath::Clamp(Dmg, 0.f, 5000.f);
	Pen = FMath::Clamp(Pen, 0.f, 5000.f); Impulse = FMath::Clamp(Impulse, 0.f, 1000.f);
	const FLinearColor Col = Blast == TEXT("plasma") ? FLinearColor(0.7f, 0.85f, 1.f) : Blast == TEXT("fire") ? FLinearColor(1.f, 0.42f, 0.1f) : FLinearColor(1.f, 0.62f, 0.25f);
	// incendiary blasts leave bigger, longer fires; plasma burns out fast
	const float BurnK = Blast == TEXT("fire") ? 2.2f : Blast == TEXT("plasma") ? 0.6f : Blast == TEXT("heavy") ? 1.4f : 1.f;
	FRobotFx::BlastAt(this, Pos, FMath::Max(0.5f, RadiusM), Col, Hit, BurnK);
	FRobotSound::Explosion(this, RadiusM, Blast, Pos, Sound);
	if (RadiusM <= 0.f) return;
	const FRulesDef& R = Data().Rules;
	const float RadCm = FRobotBlastModel::Reach(RadiusM) * RD_M;
	// drones caught in the blast
	if (URobotModulesSubsystem* MS = URobotModulesSubsystem::Get(this))
		for (ARobotDrone* Dr : MS->HostileDrones(Src ? Src->Team : -1))
		{
			const ARobotPawn* DroneOwner = Dr->Robot.Get();
			if (DroneOwner && (DroneOwner->bDead || Friendly(DroneOwner, Src))) continue;
			const float Dd = FVector::Dist(Dr->GetActorLocation(), Pos);
			if (Dd < RadCm)
			{
				const float Before=Dr->Hp;
				Dr->Hurt(Dmg * 0.6f * FRobotBlastModel::DamageScale(Dd / RD_M, RadiusM) * BlastExposure(Pos, Dr->GetActorLocation(), Dr), Src, TEXT("blast"));
				if(DroneOwner)FRobotHitFeedback::Confirm(Src,DroneOwner,Before-Dr->Hp);
			}
		}
	for (ARobotPawn* T : AllRobots())
	{
		if (T->bDead || T->IsShopSafe() || Friendly(T, Src)) continue;
		// Body bounds plus a generous weapon/arm allowance: far war-map robots need no traces.
		const float Reach = RadCm + (T->Body ? T->Body->Bounds.SphereRadius : 600.f) + 400.f;
		if (FVector::DistSquared(T->GetActorLocation(), Pos) > Reach * Reach) continue;
		const FHitZoneRef* ContactZone = Contact && Contact->GetActor() == T ? T->ZoneOf(Contact->GetComponent()) : nullptr;
		struct FSample { FName Key; int32 Tile; FVector Point; FHitResult Impact; float Distance, Exposure; };
		TArray<FSample> Samples;
		float BestExposure = 0.f;
		TArray<FName> Keys;
		T->Parts.GetKeys(Keys);
		Keys.Sort(FNameLexicalLess());
		// Snapshot exposure before any plates break, so map iteration order cannot expose rear parts.
		for (const FName& Key : Keys)
		{
			const FRobotPart* Part = T->Part(Key);
			if (!Part || !Part->IsAlive()) continue;
			const int32 Tl = T->NearestTile(Key, Pos, RadCm);
			UPrimitiveComponent* Surface = Tl != INDEX_NONE ? T->Tiles[Tl].Mesh.Get() : Cast<UPrimitiveComponent>(Part->Aim.Get());
			FVector Point = T->PartPos(Key), Closest;
			if (Surface && Surface->GetClosestPointOnCollision(Pos, Closest) > 0.f) Point = Closest;
			const float Distance = FVector::Dist(Point, Pos);
			if (Distance >= RadCm) continue;
			float Exposure = BlastExposure(Pos, Point, T);
			FHitResult SurfaceHit;
			FCollisionQueryParams Q(SCENE_QUERY_STAT(RobotBlastPart), true);
			const FVector To = (Point - Pos).GetSafeNormal();
			if (GetWorld()->LineTraceSingleByChannel(SurfaceHit, Pos, Point + To * 2.f, ECC_Visibility, Q) && SurfaceHit.GetActor() == T)
			{
				const FHitZoneRef* Zone = T->ZoneOf(SurfaceHit.GetComponent());
				// The first body section shields others. Some pressure diffracts around it;
				// high-penetration projectile damage is handled once by Impact, not by this radial path.
				if (Zone && Zone->Zone != Key) Exposure *= 0.18f;
			}
			// Momentum belongs to this sample's section, never to a different front section
			// that happened to occlude it. Keep the exact contact only for its own section.
			if (ContactZone && ContactZone->Zone == Key) SurfaceHit = *Contact;
			else SurfaceHit = FHitResult(T, Surface, Point, -To);
			BestExposure = FMath::Max(BestExposure, Exposure);
			Samples.Add({ Key, Tl, Point, SurfaceHit, Distance, Exposure });
		}
		const FVector C = T->TorsoPos();
		const float PressureExposure = FMath::Max(BlastExposure(Pos, C, T), BestExposure * 0.5f);
		if (PressureExposure < 0.01f && BestExposure < 0.01f) continue;
		// Cover is resolved before asking the shield to absorb energy, and before cover is broken below.
		URobotModuleComponent* MC = URobotModuleComponent::Of(T);
		const float Through = MC && MC->ShieldUp() ? MC->BlastThrough(Pos, RadiusM, Dmg * FMath::Max(PressureExposure, BestExposure), Src) : 1.f;
		if (Through < 0.01f) continue;
		for (const FSample& S : Samples)
		{
			if (S.Exposure <= 0.f) continue;
			const float Falloff = FRobotBlastModel::DamageScale(S.Distance / RD_M, RadiusM);
			const float Raw = Dmg * R.SplashShare * Falloff * Through * S.Exposure;
			// Casing fragments lose penetration as they spread; pressure still wraps surfaces.
			const float FragmentPen = Pen * .75f * FMath::Sqrt(Falloff) * S.Exposure;
			// Tiny distant chips must not apply the articulated gun's minimum
			// hard-hit kick or emit a full impact event for every body section.
			if (S.Impact.GetActor() == T && (S.Distance <= RadiusM * RD_M || Raw >= 1.f))
				T->RecordImpact(S.Impact, (S.Point - Pos).GetSafeNormal(), Impulse * Falloff * Through * S.Exposure, Raw, FragmentPen, false);
			FArmorResult Ign;
			TGuardValue<const ARobotPawn*> SmallFragments(NonCriticalSplashTarget, S.Distance > RadiusM * RD_M ? T : NonCriticalSplashTarget);
			if (S.Tile != INDEX_NONE && T->Tiles[S.Tile].bAlive) DamageTile(T, S.Tile, Raw, FragmentPen, -1.f, Src, &S.Point, true, Ign);
			else DamagePart(T, S.Key, Raw, FragmentPen, -1.f, Src, &S.Point, true, Ign);
			if(Ign.Dmg>0.f)FRobotHitFeedback::Confirm(Src,T,Ign.Dmg);
			if (T->bDead) break;
		}
		FVector Dir = (C - Pos) / RD_M;
		const float Dd = Dir.Size();
		if (Dd < FRobotBlastModel::Reach(RadiusM) && T->Stats.Mass > 0.f)
		{
			const float F = FRobotBlastModel::PressureScale(Dd, RadiusM) * Through * PressureExposure;
			Dir = Dir.GetSafeNormal();
			T->AddImpulseMs(Dir * FMath::Min(8.f, Impulse * F / FMath::Max(1.f, T->Stats.Mass)));
			HurtPilot(T, Impulse * F * R.ExplosionPilotJolt, Src);
			if (T->IsPlayerControlled()) Shake = FMath::Max(Shake, F * 0.8f);
		}
	}
	// loose props and debris get shoved, barrels in range take damage (and may chain)
	TArray<FOverlapResult> Hits;
	FCollisionObjectQueryParams Obj;
	Obj.AddObjectTypesToQuery(ECC_PhysicsBody);
	Obj.AddObjectTypesToQuery(ECC_WorldDynamic);
	GetWorld()->OverlapMultiByObjectType(Hits, Pos, FQuat::Identity, Obj, FCollisionShape::MakeSphere(RadCm));
	TSet<UPrimitiveComponent*> Seen;
	TSet<ARobotBarrel*> DamagedBarrels;
	for (const FOverlapResult& O : Hits)
	{
		UPrimitiveComponent* Comp = O.GetComponent();
		AActor* A = O.GetActor();
		if (!Comp || !A || Seen.Contains(Comp) || Cast<ARobotPawn>(A)) continue;
		Seen.Add(Comp);
		if (FVector::DistSquared(Comp->GetComponentLocation(), Pos) > FMath::Square(RadCm)) continue;
		const float Exposure = BlastExposure(Pos, Comp->GetComponentLocation(), A);
		if (Exposure <= 0.f) continue;
		if (ARobotBarrel* B = Cast<ARobotBarrel>(A))
		{
			const float Dd = FVector::Dist(B->GetActorLocation(), Pos);
			if (Dd < RadCm && !DamagedBarrels.Contains(B)) { DamagedBarrels.Add(B); const float D2 = Dmg * FRobotBlastModel::DamageScale(Dd / RD_M, RadiusM) * Exposure; TWeakObjectPtr<ARobotBarrel> WB = B; TWeakObjectPtr<ARobotPawn> WS = Src; Later(0.12f, [WB, WS, D2]() { if (ARobotBarrel* BB = WB.Get()) BB->TakeHit(D2, WS.Get()); }); }
		}
		if (Comp->IsSimulatingPhysics())
		{
			FVector D = Comp->GetComponentLocation() - Pos;
			const float Dd = D.Size();
			if (Dd < 1.f || Dd > RadCm) continue;
			const float F = FRobotBlastModel::PressureScale(Dd / RD_M, RadiusM, 1.8f) * Exposure;
			const float K = FMath::Min(18.f, Impulse * F * 0.25f / FMath::Max(0.3f, Comp->GetMass() / 1000.f));
			D /= Dd;
			Comp->AddImpulse(D * K * RD_M, NAME_None, true);
		}
	}
	ARobotBulwark::BlastAll(GetWorld(), Pos, RadiusM, Dmg, Src);
	// The existing structure solver may break cover; do that after this blast's exposure snapshot.
	if (ARobotArena* Ar = ARobotArena::Find(this)) Ar->BlastStructures(Pos, RadiusM, Dmg);
}
