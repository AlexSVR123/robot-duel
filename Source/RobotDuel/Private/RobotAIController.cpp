#include "RobotAIController.h"
#include "RobotNav.h"
#include "RobotPerception.h"
#include "RobotTeamBrain.h"
#include "RobotVillageScenery.h"
#include "RobotWeather.h"

#include "RobotPawn.h"
#include "RobotArena.h"
#include "RobotCombat.h"
#include "RobotDuelData.h"
#include "RobotModules.h"
#include "RobotDuelGameMode.h"
#include "RobotWar.h"
#include "RobotWeaponHeatBudget.h"
#include "RobotCritZones.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "HAL/IConsoleManager.h"
#include "Engine/World.h"

namespace
{
	constexpr float DEG = PI / 180.f;
	float WrapAng(float A) { return FMath::UnwindRadians(A); }
	float Gauss()
	{
		float U = 0.f, V = 0.f;
		while (U <= 0.f) U = FMath::FRand();
		while (V <= 0.f) V = FMath::FRand();
		return FMath::Sqrt(-2.f * FMath::Loge(U)) * FMath::Cos(2.f * PI * V);
	}
	FVector2D V2(const FVector& V) { return FVector2D(V.X, V.Y); }
	/** Unreal cm (X, Y) to the arena data's prototype metres (x, z), and back (RobotArenaLayout.h). */
	FVector2D CoverMetres(const FVector2D& Cm) { return FVector2D(Cm.Y, Cm.X) / RD_M; }
	FVector2D CoverCm(const FVector2D& Metres) { return FVector2D(Metres.Y, Metres.X) * RD_M; }
	// Kneeling behind low cover (RobotKneel.h, docs/AI.md). 0 = the old behaviour: no pilot kneels unless a script orders it.
	TAutoConsoleVariable<int32> CVarKneel(TEXT("rd.AI.Kneel"), 0, TEXT("Veteran and Ace pilots on a frame that kneels go down on both knees behind cover that hides part of the hull, while a gun still shoots over it (RobotKneel.h). Offline only. 0 = off (the default until the bot matches show it works, docs/AI.md), 1 = both sides, 2 = blue only, 3 = red only."));
	// Fighting from cover in arena duels (RobotCoverPlan.h, docs/AI.md). 0 = the old behaviour: only a pilot backing off
	// to heal looks for a pillar, and two pilots in contact stand and trade.
	TAutoConsoleVariable<int32> CVarCover(TEXT("rd.AI.Cover"), 0, TEXT("Veteran and Ace pilots in an arena duel fight from behind blocks and step out to shoot. 0 = off (the default until the bot duels show it works, docs/AI.md), 1 = both sides, 2 = blue only, 3 = red only."));
	// A gun's authored range is where it is meant to be used, not where its rounds stop. Beyond it a pilot fires
	// when enough of them can still hit, and turns to fight while walking somewhere when one of its guns can.
	// 0 = the old behaviour: fire at any distance once lined up, face the enemy while walking only inside 40 m.
	TAutoConsoleVariable<int32> CVarLongShots(TEXT("rd.AI.LongShots"), 1, TEXT("AI fire and facing by hit chance. 0 = off (old), 1 = both sides, 2 = blue only, 3 = red only."));
	TAutoConsoleVariable<float> CVarMinHit(TEXT("rd.AI.MinHitChance"), 0.2f, TEXT("Beyond a gun's authored range an AI pilot fires it only when at least this share of its rounds is expected to hit."));
	TAutoConsoleVariable<int32> CVarDisarmPlan(TEXT("rd.AI.DisarmPlan"), 1, TEXT("An AI pilot that lost its main gun backs off to cover, stays by an ally, or closes in with a short-range gun it still has (RobotDisarmPlan.h). 0 = as before: it only notices through its reach, so with nothing left it rushes."));
	/** Abramowitz and Stegun 7.1.26, good to 1e-7. */
	float Erf(float X)
	{
		const float S = X < 0.f ? -1.f : 1.f; X = FMath::Abs(X);
		const float T = 1.f / (1.f + 0.3275911f * X);
		return S * (1.f - (((((1.061405429f * T - 1.453152027f) * T) + 1.421413741f) * T - 0.284496736f) * T + 0.254829592f) * T * FMath::Exp(-X * X));
	}
	bool VisiblePoint(const ARobotPawn* R,const ARobotPawn* T,const FVector& O,const FVector& P)
	{return RobotPerception::VisiblePoint(R,T,O,P);}
	/** DATA.aiRules: what every pilot weighs the same way whatever its level (the code's old constants while no data is loaded). */
	const FAIRulesDef& AiRulesOf(const UObject* Context)
	{
		static const FAIRulesDef Defaults;
		const URobotDuelDataSubsystem* S = URobotDuelDataSubsystem::Get(Context);
		return S && S->IsLoaded() ? S->GetData().AiRules : Defaults;
	}

}

ARobotAIController::ARobotAIController()
{
	PrimaryActorTick.bCanEverTick = true;
	bAttachToPawn = true;
}

ARobotPawn* ARobotAIController::Robot() const { return Cast<ARobotPawn>(GetPawn()); }

void ARobotAIController::Setup(ARobotPawn* InTarget, const FString& Level)
{
	Target = InTarget;
	bMemoryFire=Level.Equals(TEXT("hard"),ESearchCase::IgnoreCase) || Level.StartsWith(TEXT("ace"),ESearchCase::IgnoreCase);MemoryTarget.Reset();LastSeenAt=-1.e9;
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	if (const FAIDef* A = D.Ai.Find(Level)) L = *A;
	else if (const FAIDef* N = D.Ai.Find(TEXT("normal"))) L = *N;
	bMemoryFire|=L.Name.Contains(TEXT("Ace"),ESearchCase::IgnoreCase);
	OrbitDir = FMath::RandBool() ? 1.f : -1.f;
	OrbitT = FMath::FRandRange(2.f, 5.f);
	ARobotPawn* R = Robot();
	if (!R) return;
	R->Enemy = InTarget;
	float MinRange = 1e9f;
	for (const FRobotWeapon& W : R->Weapons)
	{
		MinRange = FMath::Min(MinRange, W.Fit.Def.Range);
	}
	RangeM = R->Weapons.Num() ? MinRange * 0.4f + R->Stats.Range * 0.35f : 25.f;
	Zone = TEXT("torso"); ZoneT = Seen = ErrT = 0.f;
	DisarmPlan = ERobotDisarmPlan::None;
	DroneTarget.Reset();DroneRetargetT=DroneSeen=0.f;
	Err = ErrWant = FVector::ZeroVector;
	Cover.Reset(); CoverSpot.Reset(); CoverPickT = CoverExposed = 0.f; CoverDealt = R->Tally.Dmg; CoverHealth = R->Health01();
}

FVector ARobotAIController::TargetPoint(FName Key) const
{
	ARobotPawn* T = Target.Get();
	if (!T) return FVector::ZeroVector;
	const FRobotPart* P = T->Part(Key);
	if (!P || !P->IsAlive()) return T->PartPos(TEXT("torso"));
	if (P->Kind != ERobotPartKind::Leg) return T->PartPos(Key);
	// A leg's Aim component is its gait pivot at the foot, not an armour target.
	FBox Bounds(ForceInit);
	for (const UStaticMeshComponent* M : P->Meshes)
		if (M && M->IsVisible() && M->GetCollisionEnabled() != ECollisionEnabled::NoCollision) Bounds += M->Bounds.GetBox();
	return Bounds.IsValid ? Bounds.GetCenter() : T->PartPos(TEXT("torso"));
}

FName ARobotAIController::PickZone() const
{
	ARobotPawn* R = Robot();
	ARobotPawn* T = Target.Get();
	if (!R || !T || FMath::FRand() > L.ZoneSmart) return TEXT("torso");
	const float D = FVector::Dist(R->GetActorLocation(), T->GetActorLocation()) / RD_M;
	// zone crits (RobotCritZones.h): a weak zone that a hit would set off now is worth aiming for. Random mode as before.
	const bool bZoneCrits = FRobotCritZones::Mode(R) == ERobotCritMode::Zone;
	const FRulesDef& Rules = URobotDuelDataSubsystem::D(this).Rules;
	const TArray<FString> CritsTaken = bZoneCrits ? T->Facts.CritIds() : TArray<FString>();
	const FVector Line = T->TorsoPos() - R->TorsoPos();
	FName Best = TEXT("torso"); float Bs = -1.f;
	for (const TPair<FName, FRobotPart>& P : T->Parts)
	{
		const FRobotPart& Pt = P.Value;
		if (!Pt.IsAlive() || Pt.Kind == ERobotPartKind::Weapon) continue;
		const float HpFrac = FMath::Clamp(Pt.Hp / FMath::Max(1.f, Pt.MaxHp), 0.f, 1.f);
		float S = 0.f;
		if (Pt.Kind == ERobotPartKind::Torso) S = 1.4f + 0.6f * (1.f - HpFrac);
		else if (Pt.Kind == ERobotPartKind::Cockpit) S = Pt.bDestroyed ? 2.1f : (D < 20.f ? 1.05f : 0.65f);
		else if (Pt.Kind == ERobotPartKind::Arm)
		{
			// Disarm a badly damaged, still armed shoulder only at a useful precision range.
			bool bArmed = false;
			for (const FRobotWeapon& W : T->Weapons)
				if (W.Fit.Slot == P.Key.ToString()) { const FRobotPart* Gun = T->Part(W.PartKey); bArmed |= Gun && Gun->IsAlive(); }
			if (bArmed && HpFrac < 0.45f && D < 24.f) S = 1.25f + (1.f - HpFrac) * 0.75f;
		}
		else if (Pt.Kind == ERobotPartKind::Leg && HpFrac < 0.25f && D < 18.f && T->Vel.Size2D() > 3.f)
			S = 1.6f + (1.f - HpFrac) * 0.4f; // finish a joint to stop a fast opponent, not merely because it has a scratch
		if (bZoneCrits)
		{
			// the ammo feed costs the core 35 and may take the gun; a gyro hit slows its turning; the reactor is reached
			// from behind only, where the core is the aim anyway; a jolt is small
			const ERobotCritZone Weak = FRobotCritZones::ZoneOfPart(*T, P.Key, Line);
			if (FRobotCritZones::Ripe(Weak, HpFrac, Rules, CritsTaken))
				S = Weak == ERobotCritZone::Ammo ? FMath::Max(S, 1.9f) : Weak == ERobotCritZone::Leg ? FMath::Max(S, 1.5f)
					: Weak == ERobotCritZone::RearHull ? S + 0.6f : FMath::Max(S, 1.2f);
		}
		if (S <= 0.f || !VisiblePoint(R, T, R->TorsoPos(), TargetPoint(P.Key))) continue;
		if (S > Bs) { Bs = S; Best = P.Key; }
	}
	return Best;
}

#include "RobotBallistics.h"

bool ARobotAIController::SolveIntercept(const FVector& Origin, const FVector& Point, const FVector& Velocity,
	const FWeaponDef& W, float Lead, FVector& OutAim, float& OutTime)
{
	OutAim = Point; OutTime = 0.f;
	if (W.IsHitscan() || W.Speed <= 0.f) return true;
	const FVector R = (Point - Origin) / RD_M;
	const FVector V = Velocity * FMath::Clamp(Lead, 0.f, 1.f);
	// Find the first feasible crossing: the low trajectory. Unreachable targets must not waste salvos.
	const float MaxT=W.Kind==TEXT("flame")?W.Range/W.Speed:FMath::Max(2.f,4.f*float(R.Size())/FMath::Max(1.f,W.Speed)+2.f+2.f*FMath::Sqrt(float(R.Size())/FMath::Max(1.f,9.8f*W.Drop)));
	auto Error=[&](float T){float S=0,Drop=0;FRobotBallistics::Trajectory(W,T,S,Drop);return (R+V*T+FVector(0,0,Drop)).SizeSquared()-S*S;};
	float Lo = 0.f, Hi = 0.f;
	for (int32 I = 1; I <= 96; ++I)
	{
		Hi = MaxT * I / 96.f;
		if (Error(Hi) <= 0.f) break;
		Lo = Hi;
	}
	if (Hi <= Lo || Error(Hi) > 0.f) return false;
	for (int32 I = 0; I < 24; ++I) { const float Mid = (Lo + Hi) * 0.5f; if (Error(Mid) > 0.f) Lo = Mid; else Hi = Mid; }
	OutTime = (Lo + Hi) * 0.5f;
	float Travel=0,Drop=0;FRobotBallistics::Trajectory(W,OutTime,Travel,Drop);
	OutAim=Point+(V*OutTime+FVector(0,0,Drop))*RD_M;
	return !OutAim.ContainsNaN();
}

bool ARobotAIController::ClearShot(const FRobotWeapon& W, const FVector& Aim, float FlightTime,const AActor* Expected) const
{
	ARobotPawn* R = Robot();const AActor* T=Expected?Expected:Target.Get();
	const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!R || !T || !C || !W.Muzzle) return false;
	const FWeaponDef& D = W.Fit.Def;
	const FVector O = W.Muzzle->GetComponentLocation();
	FVector Dir = (Aim - O).GetSafeNormal();
	if (const FRobotPart* Arm = R->Part(FName(*W.Fit.Slot)))
		if (Arm->Kind == ERobotPartKind::Arm) Dir = FRotator(Arm->JointAngle.Y, Arm->JointAngle.Z, 0.f).RotateVector(Dir).GetSafeNormal();
	const int32 Segments = D.IsHitscan() ? 1 : FMath::Clamp(FMath::CeilToInt(FlightTime / 0.07f), 1, 64);
	FVector Prev = O;
	for (int32 I = 1; I <= Segments; ++I)
	{
		const float Time = FlightTime * I / Segments;
		float Distance=0,Drop=0;FRobotBallistics::Trajectory(D,Time,Distance,Drop);
		const FVector Next=D.IsHitscan()?Aim:O+Dir*Distance*RD_M-FVector(0,0,Drop*RD_M);
		const FVector Ray = Next - Prev;
		FHitResult H;
		if (C->FirstHit(Prev, Ray.GetSafeNormal(), Ray.Size() / RD_M, R, H))
		{
			if (H.GetActor() == T) return true;
			// A shell deliberately striking ground beside the target is valid. A wall along the way is not.
			const FVector Impact=O+Dir*Distance*RD_M-FVector(0,0,Drop*RD_M);
			return Cast<ARobotPawn>(T) && D.IsSplashy() && D.Splash >= 2.f && H.ImpactNormal.Z > 0.65f
				&& FVector::Dist2D(H.ImpactPoint, Impact) < D.Splash * RD_M * 0.25f && I == Segments;
		}
		Prev = Next;
	}
	return true;
}

bool ARobotAIController::GetWeaponAim(const FRobotWeapon& W, FVector& OutAim, FName& OutZone, bool bCheckFire) const
{
	ARobotPawn* R = Robot(); ARobotPawn* T = Target.Get();
	if (!R || !W.Muzzle) return false;
	if(const auto* Drone=DroneTarget.Get())
	{
		float Time=0.f;OutZone=NAME_None; // Fire clears robot-only homing for this direct anti-drone trajectory.
		if(!DroneAim(W,Drone,OutAim,Time))return false;
		return !bCheckFire || (!R->bSafe && WeaponReady(W,OutAim,Time,Drone));
	}
	if(!T || T->IsOut())return false;
	if(!HasCurrentVisual())
	{
		if(!CanSuppressTarget())return false;
		OutZone=NAME_None;float Flight=0;
		if(!SolveIntercept(W.Muzzle->GetComponentLocation(),RememberedAim(),FVector::ZeroVector,W.Fit.Def,0,OutAim,Flight))return false;
		return !bCheckFire || WeaponReady(W,OutAim,Flight,T);
	}
	const FWeaponDef& D = W.Fit.Def;
	const FVector O = W.Muzzle->GetComponentLocation();
	OutZone = Zone;
	const FRobotPart* P = T->Part(OutZone);
	if (!P || !P->IsAlive()) OutZone = TEXT("torso");
	// Guided rounds track real part centres; never give their homing computer a foot pivot.
	if (P && P->Kind == ERobotPartKind::Leg && (D.bGuided || R->Stats.Mod(TEXT("guidance")))) OutZone = TEXT("torso");
	FVector Point = TargetPoint(OutZone);
	bool PointVisible=VisiblePoint(R,T,O,Point);
	if (!PointVisible)
		for (FName Alternative : {FName(TEXT("torso")), FName(TEXT("cockpit")), FName(TEXT("armL")), FName(TEXT("armR"))})
		{
			const FRobotPart* A = T->Part(Alternative);
			if (A && A->IsAlive() && VisiblePoint(R, T, O, TargetPoint(Alternative))) { OutZone = Alternative; Point = TargetPoint(Alternative); PointVisible=true; break; }
		}
	if(!PointVisible)return false;
	const float Range = FVector::Dist(O, Point) / RD_M;
	const bool bGroundSplash = (D.Kind == TEXT("shell") || (D.Kind == TEXT("rocket") && T->Vel.Size2D() > 2.f))
		&& D.Splash >= 3.f && !D.bGuided && !R->Stats.Mod(TEXT("guidance"))
		&& Range > D.Splash * 1.6f + 3.f && FMath::Abs(T->Vel.Z) < 0.5f;
	if (bGroundSplash)
	{
		Point = T->GetActorLocation() - FVector(0.f, 0.f, T->HalfHeightM * RD_M - 6.f);
		FHitResult Ground;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(RobotSplashGround), false, T);
		if (!GetWorld()->LineTraceSingleByObjectType(Ground, Point + FVector(0.f, 0.f, 80.f), Point - FVector(0.f, 0.f, 600.f),
			FCollisionObjectQueryParams(ECC_WorldStatic), Q) || Ground.ImpactNormal.Z < 0.6f) return false;
		Point.Z = Ground.ImpactPoint.Z + 3.f;
		OutZone = NAME_None;
	}
	Point += Err * RD_M;
	if (bGroundSplash) Point.Z -= Err.Z * RD_M; // lateral error cannot move the ground vertically
	float Time = 0.f;
	if (!SolveIntercept(O, Point, T->Vel, D, L.Lead, OutAim, Time)) return false;
	if (!bCheckFire) return true;
	if ((!FRobotBallistics::Unlimited(D) && Range>D.Range) || T->bSafe)return false;
	return WeaponReady(W,OutAim,Time,T);
}

bool ARobotAIController::WeaponReady(const FRobotWeapon& W,const FVector& OutAim,float Time,const AActor* Expected) const
{
	const auto* R=Robot();if(!R || !W.Muzzle)return false;const auto& D=W.Fit.Def;const FVector O=W.Muzzle->GetComponentLocation();
	const FVector Dir = (OutAim - O).GetSafeNormal();
	const float Yaw = WrapAng(FMath::Atan2(Dir.Y, Dir.X) - R->TorsoYaw);
	const float Pitch = FMath::Atan2(Dir.Z, Dir.Size2D());
	const USceneComponent* Mount = W.Muzzle->GetAttachParent();
	if (!Mount || FMath::Abs(Yaw) > 15.f * DEG || Pitch < -0.6f || Pitch > 0.5f) return false;
	const FRotator Pose = Mount->GetRelativeRotation();
	// Compare the same solved direction that Fire uses with the articulated gun, before shoulder damage.
	if (FMath::Abs(WrapAng(Yaw - Pose.Yaw * DEG)) > 1.5f * DEG || FMath::Abs(Pitch - Pose.Pitch * DEG) > 2.f * DEG) return false;
	if (D.IsSplashy() && D.Splash > 0.f)
	{
		float Travel=0,Drop=0;FRobotBallistics::Trajectory(D,Time,Travel,Drop);
		const FVector Impact=OutAim-FVector(0,0,Drop*RD_M);
		if (FVector::Dist2D(R->GetActorLocation(), Impact) < (D.Splash * 1.15f + 1.5f) * RD_M) return false;
	}
	return ClearShot(W,OutAim,Time,Expected);
}

bool ARobotAIController::DroneAim(const FRobotWeapon& W,const ARobotDrone* Drone,FVector& Aim,float& Time) const
{
	const auto* R=Robot();const auto* DroneOwner=IsValid(Drone)?Drone->Robot.Get():nullptr;
	if(!R || !W.Muzzle || !DroneOwner || DroneOwner->Team==R->Team || DroneOwner->IsOut() || !Drone->bAlive || Drone->IsActorBeingDestroyed())return false;
	if(const auto* War=ARobotWar::Find(this))for(const auto& Shop:War->Shops)
		if(FVector2D::Distance(FVector2D(Drone->GetActorLocation()),Shop)<URobotDuelDataSubsystem::D(this).War.ShopRadius*RD_M)return false;
	const FVector O=W.Muzzle->GetComponentLocation(),Point=Drone->GetActorLocation()+Err*(.25f*RD_M);
	if(const auto* Sc=ARobotVillageScenery::Get();Sc && Sc->GetWorld()==GetWorld() && Sc->FoliageTransmission(O,Point)<.25f)return false;
	if(!FRobotBallistics::Unlimited(W.Fit.Def) && FVector::Dist(O,Point)>W.Fit.Def.Range*RD_M)return false;
	if(!SolveIntercept(O,Point,Drone->Vel,W.Fit.Def,L.Lead,Aim,Time))return false;
	const FVector Dir=(Aim-O).GetSafeNormal();const float Pitch=FMath::Atan2(Dir.Z,Dir.Size2D());
	return Pitch>=-.6f && Pitch<=.5f;
}

void ARobotAIController::RefreshDroneTarget()
{
	const auto* R=Robot();auto* C=URobotCombatSubsystem::Get(this);const auto* Drones=URobotModulesSubsystem::Get(this);
	const auto Previous=DroneTarget;DroneTarget.Reset();if(!R || !C || !Drones)return;
	const auto* T=Target.Get();const auto* Cloak=URobotDuelDataSubsystem::D(this).Supers.Find(TEXT("cloak"));
	const bool Hidden=T && T->IsCamoHidden() && FVector::Dist2D(R->GetActorLocation(),T->GetActorLocation())>(Cloak?Cloak->Seen:22.f)*RD_M;
	if(T && !T->IsOut() && !T->bSafe && !Hidden && HasCurrentVisual())
		for(const auto& Gun:R->Weapons)
		{
			const auto* Part=R->Part(Gun.PartKey);FVector Aim;FName Key;
			if(Part && Part->IsAlive() && GetWeaponAim(Gun,Aim,Key,false))
			{
				float Time=0.f;FVector Solved;
				if(SolveIntercept(Gun.Muzzle->GetComponentLocation(),TargetPoint(Key),T->Vel,Gun.Fit.Def,L.Lead,Solved,Time) && ClearShot(Gun,Aim,Time,T)){DroneSeen=0.f;return;}
			}
		}
	struct FCandidate{ARobotDrone* Drone;float Value;};TArray<FCandidate> Candidates;
	for(auto* Drone:Drones->HostileDrones(R->Team))
	{
		const FVector Ray=Drone->GetActorLocation()-R->TorsoPos();FHitResult Hit;
		if(C->FirstHit(R->TorsoPos(),Ray.GetSafeNormal(),Ray.Size()/RD_M+.1f,R,Hit) && Hit.GetActor()!=Drone)continue;
		const float Threat=Drone->Kind==ERobotDroneKind::Kamikaze?2.5f:Drone->IsArmed()?1.3f:1.f;
		const float Distance=Ray.Size()/RD_M;
		Candidates.Add({Drone,Threat*(Previous.Get()==Drone?1.25f:1.f)/(Distance+8.f)});
	}
	Candidates.Sort([](const FCandidate& A,const FCandidate& B){return A.Value>B.Value;});
	for(const auto& Candidate:Candidates)
	{
		for(const auto& Gun:R->Weapons)
		{
			const auto* Part=R->Part(Gun.PartKey);FVector Aim;float Time=0.f;
			if(Part && Part->IsAlive() && DroneAim(Gun,Candidate.Drone,Aim,Time) && ClearShot(Gun,Aim,Time,Candidate.Drone)){DroneTarget=Candidate.Drone;break;}
		}
		if(DroneTarget.IsValid())break;
	}
	if(Previous!=DroneTarget)DroneSeen=0.f;
}

FRobotDisarmFacts ARobotAIController::DisarmFacts(float EnemyDistM) const
{
	FRobotDisarmFacts F;
	const ARobotPawn* R = Robot();
	if (!R) return F;
	const int32 Main = R->MainGunIndex();
	F.bMainGunLost = R->Weapons.IsValidIndex(Main) && !R->GunIntact(R->Weapons[Main]);
	for (const FRobotWeapon& W : R->Weapons)
		if (R->GunIntact(W) && W.Fit.Def.Range > 0.f && W.Fit.Def.Range <= FRobotDisarmRules::CloseGunRangeM) F.ShortGunRangeM = FMath::Max(F.ShortGunRangeM, W.Fit.Def.Range);
	F.Health01 = R->Health01();
	F.EnemyDistM = EnemyDistM;
	if (const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
		for (ARobotPawn* X : C->AllRobots())
			if (X && X != R && X->Team == R->Team && !X->IsOut() && !X->bSafe)
				F.AllyDistM = FMath::Min(F.AllyDistM, float(FVector::Dist2D(X->GetActorLocation(), R->GetActorLocation()) / RD_M));
	return F;
}

/* Tactics, re-thought twice a second:
   heal  - hurt, and has a way to patch up: back off behind a pillar
   kite  - faster and out-ranges the enemy: stay just outside its guns
   flank - nimble against a slow-turning enemy: circle round to its back
   rush  - short-range guns: close in fast, weaving
   hold  - otherwise: hold the best range and circle
   Lost the main gun (RobotDisarmPlan.h), whatever the level:
   cover - back off behind a pillar, as heal does
   guard - stay by the nearest ally, behind it from the enemy
   close - close in with the short-range gun it still has, as rush does */
FString ARobotAIController::Decide()
{
	ARobotPawn* R = Robot();
	ARobotPawn* T = Target.Get();
	if (!R || !T) return TEXT("hold");
	const bool Visible=HasCurrentVisual();
	bool bKnown=false;const FVector Known=KnownTargetPoint(bKnown);
	const float Dist = FVector::Dist(R->GetActorLocation(),Known) / RD_M;
	const ERobotDisarmPlan WasPlan = DisarmPlan;
	DisarmPlan = CVarDisarmPlan.GetValueOnGameThread() > 0 ? FRobotDisarmRules::Choose(DisarmFacts(Dist), DisarmPlan) : ERobotDisarmPlan::None;
	if (DisarmPlan != ERobotDisarmPlan::None)
	{
		if (DisarmPlan != WasPlan)
			UE_LOG(LogTemp, Display, TEXT("AI_DISARMED %s: main gun lost, now %s (tactic was %s, enemy %.0f m)"), *R->RobotName, FRobotDisarmRules::Tactic(DisarmPlan), *Tactic, Dist);
		return FRobotDisarmRules::Tactic(DisarmPlan);
	}
	if (FMath::FRand() > L.Tactics) return TEXT("hold");
	const float Me = R->Health01(), Them = Visible?T->Health01():1.f;
	const float Core = R->Torso().Hp / R->Torso().MaxHp;
	const URobotModuleComponent* MC = URobotModuleComponent::Of(R);
	const bool bFixer = (R->SuperId == TEXT("repair") && R->SuperCd <= 2.f) || (MC && MC->HasFixer()); // repair super or a working repair / patch drone
	const bool bShieldDown = MC && MC->HasShield() && !MC->ShieldUp() && MC->ShieldReboot > 2.f;
	const FAIRulesDef& Tune = AiRulesOf(this);
	const bool bHurt = Core < Tune.HurtCore || Me < Tune.HurtHealth;
	HealCd = FMath::Max(0.f, HealCd - 0.5f);
	if (Tactic == TEXT("heal")) { HealT += 0.5f; if (HealT > Tune.HealMaxTime) { HealCd = Tune.HealCooldown; HealT = 0.f; } }
	else HealT = 0.f;
	const bool bCanHeal = HealCd <= 0.f;
	if (bCanHeal && Tactic == TEXT("heal") && (bFixer || bShieldDown) && (Core < Tune.HealStayCore || Me < Tune.HealStayHealth) && Dist > Tune.HealMinDist) return TEXT("heal"); // stay until patched up
	if (bCanHeal && ((bHurt && bFixer && Me < Them + Tune.HealMargin && Dist > Tune.HealMinDist) || (bShieldDown && Me < Them && Dist > Tune.ShieldHealDist))) return TEXT("heal");
	if(!Visible)return TEXT("hold");
	// a ready Ground slam only works up close: go in for the stamp while healthy
	if (R->SuperId == TEXT("slam") && R->SuperReady() && Me > 0.45f && Dist < 45.f && !R->IsImmobile()) return TEXT("rush");
	const float MyReach = R->Reach(), TheirReach = T->Reach();
	const bool bFaster = R->Stats.Speed > T->Stats.Speed * Tune.FasterRatio;
	if (MyReach <= Tune.RushReach) return TEXT("rush");
	if (bFaster && MyReach > TheirReach + Tune.KiteReachMargin) return TEXT("kite");
	if (R->Stats.Turn > T->Stats.Turn * Tune.FlankTurnRatio && bFaster) return TEXT("flank");
	return TEXT("hold");
}

TOptional<FVector2D> ARobotAIController::GuardSpot(const FVector2D& EnemyAt) const
{
	// some 9 m behind the nearest living ally from the enemy, and 3 m to the side this pilot circles
	const ARobotPawn* R = Robot();
	const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!R || !C) return TOptional<FVector2D>();
	const ARobotPawn* Ally = nullptr; float Near = 1.e12f;
	for (ARobotPawn* X : C->AllRobots())
		if (X && X != R && X->Team == R->Team && !X->IsOut() && !X->bSafe)
			if (const float D2 = float(FVector::DistSquared2D(X->GetActorLocation(), R->GetActorLocation())); D2 < Near) { Near = D2; Ally = X; }
	if (!Ally) return TOptional<FVector2D>();
	const FVector2D A = V2(Ally->GetActorLocation());
	const FVector2D Away = (A - EnemyAt).GetSafeNormal();
	return A + Away * 900.f + FVector2D(-Away.Y, Away.X) * (300.f * OrbitDir);
}

TOptional<FVector2D> ARobotAIController::CoverFrom(const FVector2D& Tp) const
{
	ARobotArena* A = ARobotArena::Find(this);
	ARobotPawn* R = Robot();
	if (!A || !R) return TOptional<FVector2D>();
	const FVector2D P = V2(R->GetActorLocation());
	TOptional<FVector2D> Best; float Bd = 1e12f;
	for (const FVector2D& Pl : A->Pillars)
	{
		const FVector2D D = Pl - Tp;
		const float Dl = FMath::Max(1.f, D.Size());
		const FVector2D C = Pl + D / Dl * 420.f;
		const float Score = FVector2D::Distance(C, P) + (FVector2D::Distance(C, Tp) < 1200.f ? 3000.f : 0.f);
		if (Score < Bd) { Bd = Score; Best = C; }
	}
	return Best;
}

void ARobotAIController::MakeDetour(const FVector2D& P)
{
	ARobotPawn* R = Robot();
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!R || !C) return;
	const float Fx = FMath::Cos(R->HullYaw), Fy = FMath::Sin(R->HullYaw);
	const float Side = SlideSide != 0.f ? SlideSide : (FMath::RandBool() ? 1.f : -1.f);
	SlideSide = -Side; SlideT = C->Time; // try the other way round next time
	FRobotDetour D;
	D.P = FVector2D(P.X - Fx * 200.f - Fy * Side * 700.f, P.Y - Fy * 200.f + Fx * Side * 700.f);
	D.Until = C->Time + 3.5f;
	Detour = D;
}

void ARobotAIController::RefreshTeamTarget()
{
	ARobotPawn* R=Robot();auto* C=URobotCombatSubsystem::Get(this);if(!R || !C)return;
	ARobotPawn* Previous=Target.Get();ARobotPawn* Best=nullptr;float Score=-1.f;
	// The team's focus target and a guard's threat weigh more; so does an enemy that is nearly finished.
	// Without a team brain (rd.AI.TeamBrain) the choice is exactly the old one: nearest, in plain view, the one already engaged.
	const FRobotTeamBrain* Brain=FRobotTeamBrain::Peek(this,R->Team);const FRobotTeamOrder* Order=Brain?Brain->Order(R):nullptr;
	ARobotPawn* Focus=Order?Order->Focus.Get():nullptr;const bool Guarding=Order && Order->Role==ERobotTeamRole::Guard;
	float Nearest=1.e9f,FocusValue=-1.f,FocusDistance=0.f;bool PreviousSeen=false;const double Now=GetWorld()->GetTimeSeconds();
	for(ARobotPawn* Candidate:C->AllRobots())
	{
		if(!IsValid(Candidate) || Candidate==R || Candidate->Team==R->Team || Candidate->IsOut() || Candidate->bSafe || Candidate->IsActorBeingDestroyed())continue;
		const float Distance=FVector::Dist2D(R->GetActorLocation(),Candidate->GetActorLocation())/RD_M;
		// With rd.AI.Vision: an enemy counts when this pilot notices it (its view cone, close, firing nearby, or
		// the one it is tracking), when a teammate has spotted it (the team radar), or when the minimap shows it.
		// Without: any enemy in line of sight all round, as before.
		const bool bCone=RobotPerception::UsesCone(R);FVector Reported;
		const bool bEyes=bCone?(Candidate==Previous?HasCurrentVisual():RobotPerception::Noticed(R,Candidate)):RobotPerception::VisibleTarget(R,Candidate);
		const bool bShotBy=bCone && RobotPerception::UnderFireFrom(R,Candidate);
		const bool bRadar=bCone && !bEyes && (bShotBy || (Brain && Brain->Known(Candidate,Reported,2.f)) || RobotPerception::OnRadar(R,Candidate));
		if(!bEyes && !bRadar)continue;
		float Value=1.f/(Distance+12.f);
		if(bRadar)Value*=.5f; // something to turn towards, not yet something to shoot
		if(bShotBy)Value*=2.f; // whoever is shooting at us comes first
		Value*=VisiblePoint(R,Candidate,R->TorsoPos(),Candidate->TorsoPos())?1.5f:1.f;
		if(Candidate==Previous)Value*=1.25f;
		if(Brain)Value*=1.f+.5f*L.Tactics*(1.f-Candidate->Health01());
		Nearest=FMath::Min(Nearest,Distance);
		if(Candidate->IsCamoHidden() && Distance>22.f)Value*=.25f;
		if(Candidate==Focus){FocusValue=Value;FocusDistance=Distance;}
		if(Candidate==Previous && bEyes)PreviousSeen=true;
		if(Value>Score){Score=Value;Best=Candidate;}
	}
	if(Brain)
	{
		// Every change of target costs the reaction time and the swing of the torso again. Measured: a side that
		// kept changing shot less than one that did not. So a target in sight is kept for a few seconds,
		// and the team's focus target is easier to stay on than to switch to.
		const bool OnFocus=Previous==Focus && PreviousSeen;
		if(PreviousSeen && Now-TargetSince<3.)Best=Previous;
		// Shoot what the team shoots when that is practical for this robot: in its reach, and not far beyond a
		// nearer enemy that would otherwise be left alone at its back.
		else if(FocusValue>0.f && Focus!=Best && FocusDistance<=FMath::Max(R->Reach()*.95f,20.f)
			&& FocusDistance<=(OnFocus?Nearest*2.5f+12.f:Nearest*1.6f+8.f)
			&& (OnFocus || FocusValue*(Guarding?2.4f:1.f+1.2f*L.Tactics)>=Score))Best=Focus;
	}
	if(!Best && IsValid(Focus) && !Focus->IsOut() && !Focus->IsActorBeingDestroyed())Best=Focus; // nobody in sight: go for the one the team is fighting
	if(!Best && IsValid(Previous) && !Previous->IsOut())Best=Previous;
	// Keep navigation/objective steering alive when no enemy is visible. This
	// handle supplies no location: unseen movement and aim still use memory only.
	if(!Best)for(ARobotPawn* Candidate:C->AllRobots())
		if(IsValid(Candidate) && Candidate->Team!=R->Team && !Candidate->IsOut() && !Candidate->IsActorBeingDestroyed()){Best=Candidate;break;}
	Target=Best;R->Enemy=Best;
	if(Best!=Previous){MemoryTarget.Reset();LastSeenAt=-1.e9;Seen=Hid=0.f;Zone=TEXT("torso");ZoneT=0.f;R->AimTarget=FRobotAimTarget();TargetSince=Now;}
}

void ARobotAIController::Tick(float Dt)
{
	Super::Tick(Dt);
	ARobotPawn* R = Robot();
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!R || !C || R->Parts.Num() == 0) return;
	FRobotInput& I = R->Input;
	const FRobotDuelData& DD = URobotDuelDataSubsystem::D(this);
	// What the team knows and wants (RobotTeamBrain.h). Thought through here at most twice a second.
	FRobotTeamBrain* Brain = C->bFighting && !R->IsOut() ? FRobotTeamBrain::For(R) : nullptr;
	if(const auto* G=GetWorld()->GetAuthGameMode<ARobotDuelGameMode>())if(G->IsTeamBattle())
	{
		if(R->IsOut() || G->State!=ERobotMatchState::Fight){I=FRobotInput();return;}
		RetargetT-=Dt;
		if(RetargetT<=0.f || !Target.IsValid() || Target->IsOut() || Target->Team==R->Team){RefreshTeamTarget();RetargetT=.5f;}
	}

	TacT -= Dt;
	if (TacT <= 0.f)
	{
		TacT = 0.5f;
		Tactic = Decide();
		if (InWave > 0.f && (Tactic == TEXT("heal") || Tactic == TEXT("kite")) && R->Health01() > 0.3f) Tactic = TEXT("hold"); // in a group attack: stay in the fight
	}
	const FRobotTeamOrder* Ord = Brain ? Brain->Order(R) : nullptr;
	if (Ord && Tactic != TEXT("heal") && DisarmPlan == ERobotDisarmPlan::None)
	{
		if (Ord->Role == ERobotTeamRole::Flank) Tactic = TEXT("flank"); // the team's flanker goes for the enemy's back
		else if (Ord->Role == ERobotTeamRole::Guard && Tactic == TEXT("kite")) Tactic = TEXT("hold"); // covering an ally: stay by it
	}
	if (R->IsOut()) { I = FRobotInput(); return; }
	ARobotPawn* T = Target.Get();
	if (!T) { I.Throttle = I.Turn = I.Strafe = 0.f; I.bFireL = I.bFireR = I.bFireS = false; I.bKneel = false; return; }
	DroneRetargetT-=Dt;
	if(DroneRetargetT<=0.f || (DroneTarget.IsValid() && !DroneTarget->bAlive)){RefreshDroneTarget();DroneRetargetT=.25f;}

	// What this pilot remembered before looking again: a prepared shot needs the target to be where it was.
	const bool bHadMemory = MemoryTarget.Get() == T;
	const FVector MemoryPoint = LastSeenPoint;
	const double MemoryAt = LastSeenAt;
	ObserveTarget();
	const bool CurrentVisual=HasCurrentVisual();
	// A script (the tactical stand) may steer this pilot: where to walk and look, which part to aim at, when to fire.
	FRobotPilotOrder Scripted;
	if (Script.IsValid()) Script->Order(*this, CurrentVisual, Dt, Scripted);
	bIgnoreHeat = Scripted.bIgnoreHeatLimit;
	bool bKnown=false;
	const FVector P=R->GetActorLocation(),Tp=KnownTargetPoint(bKnown);
	FVector2D To = V2(Tp) - V2(P);
	const float Dist = To.Size() / RD_M;
	To.Normalize();

	// Choose a useful visible target, then let each gun solve its own interception.
	ZoneT -= Dt;
	if (ZoneT <= 0.f && CurrentVisual) { Zone = PickZone(); ZoneT = FMath::FRandRange(0.8f, 1.6f); }
	if (!Scripted.Zone.IsNone()) Zone = Scripted.Zone; // a part that is gone falls back to the torso (GetWeaponAim)
	// Unseen: look where it was last seen, or where a teammate reports it. Only real memory is ever fired at.
	FVector Scan=R->GetActorForwardVector();
	if(RobotPerception::UsesCone(R))
	{
		const double Now=GetWorld()->GetTimeSeconds();
		// Listening: something moving or firing that nobody has seen. The loudest one gives a rough place to look,
		// off by about a fifth of its distance, for two and a half seconds; the eyes do the rest.
		HearT-=Dt;
		if(HearT<=0.f)
		{
			HearT=0.3f;const ARobotPawn* Loudest=nullptr;float Best=0.f;
			for(const ARobotPawn* X:C->AllRobots())
			{
				if(!X || X->Team==R->Team || X->IsOut() || RobotPerception::Noticed(R,X))continue;
				const float Loud=RobotPerception::Heard(R,X);
				if(Loud>Best){Best=Loud;Loudest=X;}
			}
			if(Loudest && (Loudest!=HeardWho.Get() || Now>HeardUntil-1.5))
			{
				const float Far=float(FVector::Dist2D(P,Loudest->GetActorLocation()));const float A=FMath::FRand()*2.f*PI;
				HeardPoint=Loudest->GetActorLocation()+FVector(FMath::Cos(A),FMath::Sin(A),0.f)*Far*0.2f*FMath::Sqrt(FMath::FRand());
				HeardWho=Loudest;HeardUntil=Now+2.5;
			}
		}
		if(R->IncomingFrom.IsValid() && Now-R->IncomingAt<3.){Scan=(R->IncomingOrigin-R->TorsoPos()).GetSafeNormal2D();if(Scan.IsNearlyZero())Scan=R->GetActorForwardVector();} // under fire: look where it came from
		else if(Now<HeardUntil){Scan=(HeardPoint-R->TorsoPos()).GetSafeNormal2D();if(Scan.IsNearlyZero())Scan=R->GetActorForwardVector();}
		else
		{
			// nothing to go on: sweep the view cone left and right of the way the legs face, as a person looks round
			const float Yaw=R->HullYaw+0.9f*FMath::Sin(float(Now)*0.6f+float(R->GetUniqueID()%17));
			Scan=FVector(FMath::Cos(Yaw),FMath::Sin(Yaw),0.f);
		}
	}
	const FVector Zp=(!CurrentVisual && MemoryTarget.Get()!=T && Scripted.LookAt.IsSet())?FVector(Scripted.LookAt->X,Scripted.LookAt->Y,R->TorsoPos().Z):CurrentVisual?TargetPoint(Zone):MemoryTarget.Get()==T?RememberedAim():bKnown?FVector(Tp.X,Tp.Y,R->TorsoPos().Z):R->TorsoPos()+Scan*2000;
	if (CurrentVisual && Seen <= 0.f)
	{
		// The target has just come into sight. The aim settles from how far it had to jump (the last aim point was the
		// memory, a guess or the scan). The shot is prepared when this pilot made the sighting: it stepped into the line
		// (it moves, the target hardly does) to a target still where it was remembered a moment ago.
		SettleW = FMath::Clamp((float(FVector::Dist(AimPt, Zp) / RD_M) - 1.f) / 3.f, 0.f, 1.f);
		bPrepared = bHadMemory && GetWorld()->GetTimeSeconds() - MemoryAt < 10.0
			&& FVector::Dist2D(MemoryPoint, LastSeenPoint) < 3.f * RD_M
			&& R->Vel.Size2D() > T->Vel.Size2D() + 0.5f;
		ErrT = 0.f; // draw the aim error for the new sighting now
	}
	else if (!CurrentVisual) bPrepared = false;
	ErrT -= Dt;
	if (ErrT <= 0.f)
	{
		ErrT = FMath::FRandRange(0.3f, 0.6f);
		const URobotModulesSubsystem* Screens = URobotModulesSubsystem::Get(this);
		const auto* Drone=DroneTarget.Get();const FVector AimPosition=Drone?Drone->GetActorLocation():Zp;
		const bool bSmoke=Screens && Screens->InSmoke(AimPosition);
		const float AimDistance=Drone?float(FVector::Dist(R->TorsoPos(),AimPosition)/RD_M):Dist;
		const float S=L.AimError*AimSpreadScale()*FMath::Max(.5f,AimDistance/30.f)*(!Drone && CurrentVisual && T->IsCamoHidden()?3.f:1.f)*(bSmoke?3.f:1.f);
		ErrWant = FVector(Gauss() * S, Gauss() * S, Gauss() * S * 0.25f);
	}
	Err = FMath::Lerp(Err, ErrWant, 1.f - FMath::Exp(-Dt * 5.f));
	AimPt = Zp + Err * RD_M;
	int32 BestPriority = -1;
	for (const FRobotWeapon& W : R->Weapons)
	{
		const FRobotPart* Gun = R->Part(W.PartKey);
		if (!Gun || !Gun->IsAlive()) continue;
		const int32 Priority = W.Fit.Def.IsHitscan() ? 3 : W.Fit.Def.Kind == TEXT("bullet") ? 2 : 1;
		FVector GunAim; FName GunZone;
		if (Priority > BestPriority && GetWeaponAim(W, GunAim, GunZone, false)) { AimPt = GunAim; BestPriority = Priority; }
	}
	if(DroneTarget.IsValid() || !CurrentVisual)R->AimTarget=FRobotAimTarget();else {R->AimTarget.Robot=T;R->AimTarget.Key=Zone;}
	I.bHasAim = true;
	I.Aim = AimPt;

	// line of sight vs cover
	const FVector Eye = R->TorsoPos();
	const bool bLos=CurrentVisual;
	// Perception already combines physical cover, actual foliage, cloak and weather.
	Seen = bLos ? Seen + Dt : 0.f;
	bool DroneVisible=false;
	if(const auto* Drone=DroneTarget.Get())
	{
		const FVector Ray=Drone->GetActorLocation()-Eye;FHitResult Hit;
		DroneVisible=!C->FirstHit(Eye,Ray.GetSafeNormal(),Ray.Size()/RD_M+.1f,R,Hit) || Hit.GetActor()==Drone;
		if(const auto* Sc=ARobotVillageScenery::Get();Sc && Sc->GetWorld()==GetWorld())DroneVisible&=Sc->FoliageTransmission(Eye,Drone->GetActorLocation())>=.25f;
	}
	DroneSeen=DroneVisible?DroneSeen+Dt:0.f;

	// movement: hold preferred range, orbit, avoid cover and the wall
	const FAIRulesDef& Tune = DD.AiRules;
	OrbitT -= Dt;
	if (OrbitT <= 0.f) { OrbitDir *= -1.f; OrbitT = FMath::FRandRange(Tune.OrbitSwapMin, FMath::Max(Tune.OrbitSwapMin, Tune.OrbitSwapMax)); }
	Hid = bLos ? 0.f : Hid + Dt;
	float WantR = InWave > 0.f ? FMath::Min(RangeM, InWave) : RangeM, OrbitK = 1.f;
	if (Ord) WantR = FMath::Min(WantR * FMath::Clamp(Ord->RangeScale, 0.7f, 1.5f), FMath::Max(WantR, R->Reach() * 0.9f)); // the team plan: closer for a push, further for a line
	if (Tactic == TEXT("kite") && CurrentVisual) { WantR = FMath::Min(R->Reach() * Tune.KiteReachShare, T->Reach() + Tune.KiteStandOff); OrbitK = Tune.KiteOrbit; }
	else if (Tactic == TEXT("rush") || Tactic == TEXT("close")) { WantR = FMath::Min(RangeM, Tune.RushRange); OrbitK = Tune.RushOrbit; }
	else if (Tactic == TEXT("flank") && CurrentVisual)
	{
		// circle the way that gets behind the enemy's torso
		WantR = RangeM * Tune.FlankRangeShare; OrbitK = Tune.FlankOrbit;
		const FVector2D Ef(FMath::Cos(T->TorsoYaw), FMath::Sin(T->TorsoYaw));
		const float Side = Ef.X * -To.Y - Ef.Y * -To.X;
		OrbitDir = Side > 0.f ? -1.f : 1.f;
		OrbitT = FMath::Max(OrbitT, 1.f);
	}
	// heal, cover and guard keep away from the fight; they are not sent anywhere else and do not chase
	const bool bHoldBack = Tactic == TEXT("heal") || Tactic == TEXT("cover") || Tactic == TEXT("guard");
	if (Ord && Ord->bSpread && CurrentVisual && Tactic != TEXT("rush") && Tactic != TEXT("flank") && !bHoldBack && DisarmPlan == ERobotDisarmPlan::None)
	{
		// Front plates are the thick ones. Pilots shooting the same enemy spread round it so that it cannot
		// face them all: each circles away from the teammate nearest to it on that circle.
		const float Mine = float(FMath::Atan2(P.Y - Tp.Y, P.X - Tp.X));
		float Gap = PI;
		for (ARobotPawn* X : C->AllRobots())
		{
			if (X == R || X->Team != R->Team || X->IsOut() || X->Enemy.Get() != T) continue;
			const FVector Xp = X->GetActorLocation();
			if (FVector::Dist2D(Xp, Tp) > 6000.f) continue;
			const float Off = WrapAng(float(FMath::Atan2(Xp.Y - Tp.Y, Xp.X - Tp.X)) - Mine);
			if (FMath::Abs(Off) < FMath::Abs(Gap)) Gap = Off;
		}
		// Only the direction is chosen, and only while a teammate is close on the circle: a pilot that kept
		// circling faster lost sight of its target behind cover more often than it gained a side shot.
		if (FMath::Abs(Gap) < 0.8f) { OrbitDir = Gap > 0.f ? 1.f : -1.f; OrbitT = FMath::Max(OrbitT, 1.f); }
	}
	if (Hid > Tune.ChaseAfter && !bHoldBack) { WantR = Tune.ChaseRange; OrbitK = Tune.ChaseOrbit; } // the enemy is hiding: go round the cover after it
	const float Radial = FMath::Clamp((Dist - WantR) / FMath::Max(4.f, WantR), -1.f, 1.f);
	const FVector2D Tang = FVector2D(-To.Y, To.X) * (OrbitDir * L.Orbit * OrbitK * (bLos ? Tune.OrbitSeen : Tune.OrbitUnseen));
	FVector2D Mv = To * (Radial * Tune.RadialGain) + Tang;
	if (Tactic == TEXT("rush") || Tactic == TEXT("close")) Mv += FVector2D(-To.Y, To.X) * (FMath::Sin(C->Time * 2.3f + R->Team) * Tune.RushWeave); // weave on the way in

	// Somewhere to walk to: the war mode's goal first, otherwise the team's order.
	//  - a firm order (flank, regroup, fall back, cover an ally) is followed by a pilot that is not in a fight of
	//    its own: nothing in sight, or its target beyond the reach of its guns. Measured in the arena: every
	//    second a pilot walks somewhere instead of shooting costs more than the position gains;
	//  - a search goes all the way to its point while nobody is in sight;
	//  - closing in on a reported enemy only brings the pilot within fighting distance. From there its own way of
	//    holding a range and working round cover takes over: walking up to the spot itself gets it killed.
	TOptional<FVector2D> Travel = Scripted.MoveTo.IsSet() ? Scripted.MoveTo : Goal;
	const float ArriveCm = Scripted.MoveTo.IsSet() ? FMath::Max(30.f, Scripted.Arrive) : 250.f;
	// Lost its main gun (RobotDisarmPlan.h), with nothing else to walk to and no script steering it: "close" walks the
	// map's way to the enemy until the short gun it has left reaches, and "guard" walks to its place by the ally while it
	// is well away from it. Holding a range and circling, as rush does, left a pilot circling where it lost its gun (the
	// review: 36 m from the enemy at the loss, 37 m ten seconds later), and stepping backwards to the ally at reverse
	// speed kept it some 30 m from an ally on the move.
	bool bDisarmWalk = false, bGuardFar = false;
	if (!Travel.IsSet() && !Leash.IsSet() && !Script.IsValid() && !R->IsImmobile())
	{
		if (DisarmPlan == ERobotDisarmPlan::Close && bKnown && Dist > DisarmFacts(Dist).ShortGunRangeM * 0.8f)
		{
			Travel = V2(Tp); bDisarmWalk = true;
		}
		else if (DisarmPlan == ERobotDisarmPlan::Guard)
		{
			if (const TOptional<FVector2D> Spot = GuardSpot(V2(Tp)))
			{
				const float SpotM = FVector2D::Distance(Spot.GetValue(), V2(P)) / RD_M;
				if (SpotM > 6.f) { Travel = Spot; bDisarmWalk = true; bGuardFar = SpotM > 12.f; }
			}
		}
	}
	if (!Travel.IsSet() && !Leash.IsSet() && Ord && Ord->Move.IsSet() && !bHoldBack && !R->IsImmobile())
	{
		const float Away = FVector2D::Distance(Ord->Move.GetValue(), V2(P)) / RD_M;
		const bool bGo = Ord->bHardMove ? (!CurrentVisual || Dist > FMath::Max(R->Reach() * 0.9f, 15.f))
			: Ord->Role == ERobotTeamRole::Search ? !CurrentVisual
			: (!CurrentVisual && Away > FMath::Max(RangeM * 1.25f, 20.f));
		if (bGo) Travel = Ord->Move;
	}
	// On a route that was checked against the map's real collision the pilot walks it. The older helpers below
	// (a side step when the straight-line distance stops shrinking, sliding along the block in front) are for
	// walking blind: on a route round a building they kept pulling it off the route, and it never arrived.
	// Only the nudge away from a block it is touching stays.
	bool bRouted = false;
	if (Travel.IsSet())
	{
		// The map's route grid (FRobotNav) hands out the next corner; without a route this leaves the goal as it is.
		FVector2D Via = Travel.GetValue();
		bRouted = FRobotNav::Steer(this, V2(P), Travel.GetValue(), Via) && FRobotNav::FromCollision(this);
		const FVector2D G = Via - V2(P);
		Mv = FVector2D::Distance(Travel.GetValue(), V2(P)) < ArriveCm ? FVector2D::ZeroVector : G.GetSafeNormal() * 1.3f;
	}
	else if (Leash.IsSet() && !bHoldBack)
	{
		// holding a place: fight as usual, but never follow the enemy out of the circle
		const FVector2D Off = V2(P) - Leash.GetValue();
		const float Od = Off.Size(), Soft = LeashR * 0.7f;
		if (Od > Soft) Mv -= Off.GetSafeNormal() * FMath::Clamp((Od - Soft) / FMath::Max(100.f, LeashR - Soft), 0.f, 2.f) * 1.6f;
	}
	else if (Tactic == TEXT("heal") || Tactic == TEXT("cover"))
	{
		const TOptional<FVector2D> Cv = CoverFrom(V2(Tp));
		const FVector2D G = Cv.IsSet() ? Cv.GetValue() - V2(P) : -To;
		Mv = (Cv.IsSet() && G.Size() < 150.f) ? FVector2D::ZeroVector : G.GetSafeNormal() * 1.3f;
	}
	else if (Tactic == TEXT("guard"))
	{
		// near its place by the ally (further off it walks there, above): small steps, facing the enemy
		if (const TOptional<FVector2D> Spot = GuardSpot(V2(Tp)))
		{
			const FVector2D G = Spot.GetValue() - V2(P);
			Mv = G.Size() < 200.f ? FVector2D::ZeroVector : G.GetSafeNormal() * 1.3f;
		}
		else Mv = -To * 1.3f;
	}
	// keep clear of teammates: steer away from any inside 7 m
	for (ARobotPawn* X : C->AllRobots())
	{
		if (X == R || X->Team != R->Team || X->IsOut()) continue;
		const FVector2D D = V2(P) - V2(X->GetActorLocation());
		const float Dd = D.Size() / RD_M;
		if (Dd < 7.f && Dd > 0.01f) Mv += D.GetSafeNormal() * ((7.f - Dd) / 7.f * 1.6f);
	}
	// Fighting from cover (RobotCoverPlan.h, rd.AI.Cover): in an arena duel a pilot that holds its range or kites does it
	// from behind a block, stepping out past its end to shoot and back. It goes before the team's order to close in, which
	// would walk it out of cover whenever the enemy is out of sight; a war goal, a script's place, a leash, backing off to
	// heal, rushing and flanking come first.
	const bool bCoverFight = CoverOn() && bKnown && !T->IsOut() && !T->bSafe && !Goal.IsSet() && !Scripted.MoveTo.IsSet() && !Leash.IsSet()
		&& !bFlee && InWave <= 0.f && !R->IsImmobile() && (Tactic == TEXT("hold") || Tactic == TEXT("kite")) && Dist <= R->Reach() * Tune.CoverReachShare;
	bool bCoverWay = false;
	if (!bCoverFight) Cover.Drop();
	else if (FightFromCover(P, Tp, Dt, CurrentVisual, Mv, bCoverWay)) { Travel.Reset(); bRouted = false; }
	else bCoverWay = false;
	// no progress toward the goal for 3 s: take a detour to one side
	if (bRouted) ProgD = -1.f;
	else if (Travel.IsSet())
	{
		ProgT -= Dt;
		const float Gd = FVector2D::Distance(Travel.GetValue(), V2(P)) / RD_M;
		if (ProgT <= 0.f) { if (ProgD >= 0.f && Gd > 4.f && ProgD - Gd < 1.5f && !Detour.IsSet()) MakeDetour(V2(P)); ProgD = Gd; ProgT = 3.f; }
	}
	if (Detour.IsSet())
	{
		const FVector2D D = Detour->P - V2(P);
		if (C->Time > Detour->Until || D.Size() < 150.f) Detour.Reset();
		else { Mv = D.GetSafeNormal() * 1.3f; bCoverWay = false; }
	}
	// obstacles: measure to the nearest point of each block; heading into one, slide along its face instead
	if (ARobotArena* A = ARobotArena::Find(this))
	{
		for (const FArenaBlock& S : A->Blocks)
		{
			if (S.bRingWall) continue;
			const float Dx = (P.X - S.C.X) / RD_M, Dy = (P.Y - S.C.Y) / RD_M;
			// Large houses and long fences must also steer travellers. Test their
			// bounding radius before measuring the actual nearest point of the face.
			const float NearRadius = S.Half.Size() / RD_M + 14.f;
			if (Dx * Dx + Dy * Dy > NearRadius * NearRadius) continue;
			const float Co = FMath::Cos(S.Yaw), Sn = FMath::Sin(S.Yaw);
			const float Lx = Dx * Co + Dy * Sn, Ly = -Dx * Sn + Dy * Co;
			const float Qx = FMath::Clamp(Lx, -S.Half.X / RD_M, S.Half.X / RD_M), Qy = FMath::Clamp(Ly, -S.Half.Y / RD_M, S.Half.Y / RD_M);
			const float Cx = Qx * Co - Qy * Sn, Cy = Qx * Sn + Qy * Co;
			float Ex = Dx - Cx, Ey = Dy - Cy, Dd = FMath::Sqrt(Ex * Ex + Ey * Ey);
			if (Dd < 1e-3f) { Ex = Dx; Ey = Dy; Dd = FMath::Max(0.001f, FMath::Sqrt(Dx * Dx + Dy * Dy)); }
			const float Nx = Ex / Dd, Ny = Ey / Dd, Clear = Dd - 1.9f;
			if (Clear > 3.5f) continue;
			const float Into = Mv.X * Nx + Mv.Y * Ny;
			// On a checked route the route decides the way, and so does the way to a cover spot, which is beside a block:
			// this rule kept a pilot circling its block 5 m out and never at its spot. Only the nudge off a wall below stays.
			if (Into < 0.f && !bRouted && !bCoverWay)
			{
				Mv.X -= Nx * Into; Mv.Y -= Ny * Into;
				const float Tx = -Ny, Ty = Nx, Along = Mv.X * Tx + Mv.Y * Ty;
				if (SlideSide == 0.f || C->Time - SlideT > 2.f) SlideSide = FMath::Abs(Along) > 0.15f ? FMath::Sign(Along) : (FMath::RandBool() ? 1.f : -1.f);
				SlideT = C->Time;
				const float K = FMath::Max(0.9f, FMath::Abs(Along)) * SlideSide;
				Mv.X = Mv.X - Tx * Along + Tx * K; Mv.Y = Mv.Y - Ty * Along + Ty * K;
			}
			if (Clear < 1.2f) { Mv.X += Nx * (1.2f - Clear) * 1.2f; Mv.Y += Ny * (1.2f - Clear) * 1.2f; }
		}
		const float Rc = V2(P).Size() / RD_M, Ar = A->RadiusCm / RD_M;
		if (Rc > Ar - 7.f) { const FVector2D In = -V2(P).GetSafeNormal(); Mv += In * ((Rc - Ar + 7.f) / 3.f); }
	}

	// Steering. The legs stay facing the enemy closely enough for the torso to reach it:
	// the way to go is driven forward or in reverse, and the hull is kept within ~70% of the twist limit of the enemy.
	const float Ml = Mv.Size();
	const FVector AimTo=DroneTarget.IsValid()?DroneTarget->GetActorLocation()-P:FVector(To.X,To.Y,0);
	const float EnemyYaw = FMath::Atan2(AimTo.Y,AimTo.X), MoveYaw = FMath::Atan2(Mv.Y, Mv.X), Lim = R->Stats.TwistLimit * DEG * 0.7f;
	float Face = FMath::Abs(WrapAng(MoveYaw - EnemyYaw)) <= PI / 2.f ? MoveYaw : MoveYaw + PI;
	// Travelling: face the way we go, unless the enemy in sight is close or one of our guns can hit it from here
	// (then the legs keep walking to the goal, forwards or backwards, and the torso fights).
	bool bEngage = false;
	if (bLos && Travel.IsSet() && Dist >= 40.f && LongShots())
		for (const FRobotWeapon& W : R->Weapons)
		{
			const FRobotPart* Gun = R->Part(W.PartKey);
			if (!Gun || !Gun->IsAlive()) continue;
			if ((Dist <= W.Fit.Def.Range && W.Fit.Def.Kind != TEXT("flame")) || HitChance(W, T, Dist) >= CVarMinHit.GetValueOnGameThread()) { bEngage = true; break; }
		}
	// A guard far from its ally turns and walks there: backing up at reverse speed it fell behind an ally on the move.
	if (Travel.IsSet() && !DroneTarget.IsValid() && (bFlee || bGuardFar || !(bLos && (Dist < 40.f || bEngage)))) Face = Ml < 0.25f ? R->HullYaw : MoveYaw;
	else Face = EnemyYaw + FMath::Clamp(WrapAng(Face - EnemyYaw), -Lim, Lim);
	const float Diff = WrapAng(Face - R->HullYaw), MRel = WrapAng(MoveYaw - R->HullYaw), Fwd = FMath::Cos(MRel);
	const FLegsDef* Lg = DD.Legs.Find(R->Loadout.Legs);
	if (Unstick > 0.f) { Unstick -= Dt; I.Throttle = -LastThr; I.Turn = 0.f; I.Strafe = 0.f; }
	else
	{
		I.Turn = FMath::Clamp(Diff * 2.2f, -1.f, 1.f);
		I.Throttle = Ml < 0.25f ? 0.f : Fwd > 0.35f ? 1.f : Fwd < -0.35f ? -1.f : 0.f;
		I.Strafe = (Lg && Lg->Strafe > 0.f && Ml >= 0.25f) ? FMath::Clamp(FMath::Sin(MRel), -1.f, 1.f) * 0.8f : 0.f;
		if (I.Throttle != 0.f) LastThr = I.Throttle;
		if (FMath::Abs(I.Throttle) > 0.5f && R->Vel.Size2D() < 0.6f)
		{
			Stuck += Dt;
			if (Stuck > 1.2f) { Unstick = FMath::FRandRange(0.6f, 1.0f); Stuck = 0.f; MakeDetour(V2(P)); }
		}
		else Stuck = 0.f;
	}
	// Map goals at the level's pace (FAIDef goalPace): a Rookie walks to a beacon, a crate or the team's search point more
	// slowly. Only with no enemy in sight, never while fleeing and never on a script's own move (the tactical stand).
	const float Pace = PaceFor(L, Travel.IsSet() && !Scripted.MoveTo.IsSet() && !bDisarmWalk, bLos, bFlee);
	I.Throttle *= Pace; I.Strafe *= Pace;
	// lost a leg: it cannot go anywhere, so it stops trying and turns to bring its guns to bear instead
	if (R->IsImmobile())
	{
		I.Throttle = 0.f; I.Strafe = 0.f; Stuck = 0.f; Unstick = 0.f;
		I.Turn = FMath::Clamp(WrapAng(EnemyYaw - R->HullYaw) * 2.2f, -1.f, 1.f);
	}

	// kneeling behind low cover (RobotKneel.h): the script's order, else this pilot's own rule (rd.AI.Kneel)
	bool bKneel = false;
	if (Scripted.Kneel.IsSet()) bKneel = Scripted.Kneel.GetValue();
	else if (KneelOn() && R->KneelPose.bCan)
	{
		KneelThinkT -= Dt;
		if (KneelThinkT <= 0.f) { KneelThinkT = 0.25f; bKneelHelps = CurrentVisual && KneelHelps(R, T); }
		KneelUnseen = CurrentVisual ? 0.f : KneelUnseen + Dt;
		KneelDownFor = R->Kneel.IsDown() ? KneelDownFor + Dt : 0.f;
		FRobotKneelFacts F;
		F.bCan = R->CanKneel();
		F.bDown = R->Kneel.bGoingDown;
		F.bSees = CurrentVisual;
		F.DistM = bKnown ? Dist : -1.f;
		F.ReachM = R->Reach();
		F.bHullDown = bKneelHelps;
		F.bHold = !bFlee && !Travel.IsSet() && Tactic != TEXT("rush") && Tactic != TEXT("close") && Tactic != TEXT("flank") && Tactic != TEXT("kite") && Tactic != TEXT("heal");
		F.UnseenS = KneelUnseen;
		F.DownS = KneelDownFor;
		bKneel = FRobotKneelRule().Want(F);
	}
	I.bKneel = bKneel;
	// going down, down, getting up, or stopping to go down: the legs hold still and the torso does the turning
	if (bKneel || R->Kneel.Holds()) { I.Throttle = 0.f; I.Strafe = 0.f; I.Turn = 0.f; Stuck = 0.f; Unstick = 0.f; }

	// fire control
	const bool bHeatOk = R->Heat < R->Stats.HeatCap * L.HeatLimit || L.HeatLimit >= 1.f || Scripted.bIgnoreHeatLimit;
	const float Reaction = L.Reaction * (bPrepared ? FMath::Clamp(L.PeekReaction, 0.f, 1.f) : 1.f);
	const bool bReady=!Scripted.bHoldFire && bHeatOk && (DroneTarget.IsValid()?DroneVisible && DroneSeen>L.Reaction:((bLos && Seen>Reaction) || CanSuppressTarget()) && !T->bSafe && !T->IsOut());
	auto Grp = [&](TCHAR G)
	{
		for (const FRobotWeapon& W : R->Weapons)
		{
			if (W.Group != G) continue;
			const FRobotPart* Pt = R->Part(W.PartKey);
			FVector GunAim; FName GunZone;
			if (!Pt || !Pt->IsAlive() || !WeaponHeatOk(W) || !GetWeaponAim(W, GunAim, GunZone)) continue;
			// Beyond its authored range a gun is fired only when enough rounds can still hit: no spraying at a
			// target that every round will miss, while heat builds that the next close fight needs.
			if (DroneTarget.IsValid() || !LongShots()) return true;
			const float Far = float(FVector::Dist(W.Muzzle->GetComponentLocation(), T->TorsoPos()) / RD_M);
			if (Far <= W.Fit.Def.Range || HitChance(W, T, Far) >= CVarMinHit.GetValueOnGameThread()) return true;
		}
		return false;
	};
	I.bFireL = bReady && Grp('L');
	I.bFireR = bReady && Grp('R');
	I.bFireS = bReady && Grp('S');

	// superpower
	if (R->SuperReady() && CurrentVisual && !T->bSafe && !T->IsOut() && FMath::FRand() < Dt * 1.2f)
	{
		const FString& Id = R->SuperId;
		const float Reach = R->Reach(), H = R->Health01();
		const FVector To3(To.X, To.Y, 0.f);
		if ((Id == TEXT("hunter") && bLos && Dist < 80.f) || (Id == TEXT("overdrive") && bLos && Dist < Reach * 0.9f) || (Id == TEXT("barrage") && Dist > 14.f && Dist < 90.f)) I.bSuper = true;
		else if (Id == TEXT("dash") && (bFlee || (Dist > Reach * 0.6f && Dist < Reach + 25.f && H > 0.5f) || (bLos && H < 0.6f && FMath::FRand() < 0.35f)))
		{
			// close in, run away, or jink out of the line of fire
			if (bFlee) R->DashWant = -To3;
			else if (Dist > Reach * 0.6f && H > 0.5f) R->DashWant = To3;
			else R->DashWant = FVector(-To.Y, To.X, 0.f) * (FMath::RandBool() ? 1.f : -1.f);
			I.bSuper = true;
		}
		else if (Id == TEXT("fortress") && (bLos || Dist < 35.f) && Dist < Reach * 1.1f && !bFlee && (H < 0.8f || Dist < 30.f)) I.bSuper = true;
		else if (Id == TEXT("pounce") && !bFlee && bLos && Dist > 12.f && Dist < 36.f && H > 0.35f)
		{
			const FSuperDef* Pd = DD.Supers.Find(TEXT("pounce"));
			R->PounceWant = TPair<FVector, float>(To3, FMath::Clamp(Dist - 7.f, 6.f, Pd ? Pd->Range : 18.f));
			I.bSuper = true;
		}
		else if (Id == TEXT("pounce") && bFlee)
		{
			const FSuperDef* Pd = DD.Supers.Find(TEXT("pounce"));
			R->PounceWant = TPair<FVector, float>(-To3, Pd ? Pd->Range : 18.f);
			I.bSuper = true;
		}
		else if (Id == TEXT("cloak") && ((bLos && Dist < Reach * 1.05f && H < 0.9f) || bFlee || H < 0.5f)) I.bSuper = true;
		else if (Id == TEXT("repair") && (H < 0.6f || R->Torso().Hp < R->Torso().MaxHp * 0.55f || R->Burns.Num() >= 2)) I.bSuper = true;
		else if (Id == TEXT("emp"))
		{
			const FSuperDef* E = DD.Supers.Find(TEXT("emp"));
			if (Dist < (E ? E->Radius : 26.f) * 0.85f) I.bSuper = true;
		}
		else if (Id == TEXT("spotter"))
		{
			// reveal and mark just before trading fire, or to strip a camo
			const FSuperDef* Sp = DD.Supers.Find(TEXT("spotter"));
			if (Dist < (Sp ? Sp->Range : 120.f) * 0.8f && (T->CloakT > 0.f || (bLos && Dist < Reach * 1.1f))) I.bSuper = true;
		}
		else if (Id == TEXT("bulwark") && !bFlee && bLos && Dist > 8.f && Dist < FMath::Max(Reach * 1.3f, 45.f)) I.bSuper = true; // the wall goes up between it and the enemy it aims at
		else if (Id == TEXT("decoy") && (bFlee || H < 0.75f || (bLos && Dist < FMath::Max(Reach * 1.5f, 50.f) && FMath::FRand() < 0.4f)))
		{
			// send the copy off sideways, so it draws fire away from where the robot really goes
			R->DashWant = FVector(-To.Y, To.X, 0.f) * (FMath::RandBool() ? 1.f : -1.f);
			I.bSuper = true;
		}
		else if (Id == TEXT("slam"))
		{
			// stamp when the enemy is close enough to be thrown back
			const FSuperDef* Sl = DD.Supers.Find(TEXT("slam"));
			if (Dist < (Sl ? Sl->Radius : 10.f) * 0.95f && !R->IsImmobile()) I.bSuper = true;
		}
	}
	// Spotter out of sight: find the enemy the team has lost track of (at its last known place)
	else if (R->SuperId == TEXT("spotter") && R->SuperReady() && !CurrentVisual && bKnown && !T->bSafe && !T->IsOut() && FMath::FRand() < Dt * 0.4f)
	{
		const FSuperDef* Sp = DD.Supers.Find(TEXT("spotter"));
		if (Dist < (Sp ? Sp->Range : 120.f) * 0.8f) I.bSuper = true;
	}
}

FVector ARobotAIController::KnownTargetPoint(bool& bKnown) const
{
	const ARobotPawn* R = Robot(); const ARobotPawn* T = Target.Get();
	bKnown = false;
	if (!R) return FVector::ZeroVector;
	if (T)
	{
		bKnown = true;
		if (HasCurrentVisual()) return T->GetActorLocation();
		if (MemoryTarget.Get() == T) return LastSeenPoint;
		// A teammate's report is as good as a radio call: it moves the pilot, it does not aim its guns.
		FVector Reported;
		if (const FRobotTeamBrain* Brain = FRobotTeamBrain::Peek(this, R->Team)) if (Brain->Known(T, Reported, 6.f)) return Reported;
		if (RobotPerception::UsesCone(R) && RobotPerception::OnRadar(R, T)) return T->GetActorLocation();
		if (RobotPerception::UsesCone(R) && RobotPerception::UnderFireFrom(R, T)) return R->IncomingOrigin; // where its rounds came from
	}
	bKnown = false;
	return R->GetActorLocation() + R->GetActorForwardVector() * 1200.f;
}

bool ARobotAIController::CoverOn() const
{
	const int32 V = CVarCover.GetValueOnGameThread();
	const ARobotPawn* R = Robot();
	if (!R || L.Tactics < AiRulesOf(this).CoverMinTactics || !(V == 1 || (V == 2 && R->Team == 0) || (V == 3 && R->Team == 1))) return false;
	const UWorld* W = GetWorld();
	const ARobotDuelGameMode* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
	const ARobotArena* A = ARobotArena::Find(this);
	return G && A && !G->bLargeMap && !G->IsTeamBattle() && !A->bWarMap;
}

bool ARobotAIController::KneelOn() const
{
	const int32 V = CVarKneel.GetValueOnGameThread();
	const ARobotPawn* R = Robot();
	return R && !Script.IsValid() && L.Tactics >= 0.5f && (V == 1 || (V == 2 && R->Team == 0) || (V == 3 && R->Team == 1));
}

bool ARobotAIController::KneelHelps(const ARobotPawn* R, const ARobotPawn* T) const
{
	const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!C || !R || !T || !R->KneelPose.bCan || !R->Part(TEXT("torso")) || !T->Part(TEXT("torso"))) return false;
	// the robot as it would stand, and as it would be down on both knees, from where it is drawn now
	const float NowCm = R->KneelDropCm();
	const FVector Standing(0.f, 0.f, NowCm), Knelt(0.f, 0.f, NowCm - R->KneelPose.DropCm);
	float H = 2.f;
	if (const FChassisDef* Ch = URobotDuelDataSubsystem::D(this).Chassis.Find(R->Loadout.Chassis)) H = Ch->Size.H;
	const FVector Low = R->PartPos(TEXT("torso")) - FVector(0.f, 0.f, H * 0.25f * RD_M); // the lower half of the hull
	const FVector Eye = T->TorsoPos();
	// out of the target's sight behind something that is not a robot (a robot in the way moves on)
	auto Hidden = [&](const FVector& Point)
	{
		const FVector Ray = Point - Eye;
		FHitResult Hit;
		if (!C->FirstHit(Eye, Ray.GetSafeNormal(), float(Ray.Size()) / RD_M, T, Hit)) return false;
		return Hit.GetActor() != R && !Cast<ARobotPawn>(Hit.GetActor());
	};
	if (Hidden(Low + Standing) || !Hidden(Low + Knelt)) return false; // standing already hides it, or kneeling hides no more
	// and a gun still has a clear line over the cover from down there
	const FVector Aim = T->PartPos(TEXT("torso"));
	for (const FRobotWeapon& W : R->Weapons)
	{
		const FRobotPart* Gun = R->Part(W.PartKey);
		if (!Gun || !Gun->IsAlive() || !W.Muzzle) continue;
		const FVector From = W.Muzzle->GetComponentLocation() + Knelt;
		const FVector Ray = Aim - From;
		FHitResult Hit;
		if (!C->FirstHit(From, Ray.GetSafeNormal(), float(Ray.Size()) / RD_M, R, Hit) || Hit.GetActor() == T) return true;
	}
	return false;
}

FRobotCoverRhythm::FRules ARobotAIController::CoverRules() const
{
	// a careful pilot (DATA.ai tactics) shows itself for less time; a slow one waits longer behind the block
	FRobotCoverRhythm::FRules Rules;
	const FAIRulesDef& Tune = AiRulesOf(this);
	const float Care = FMath::Clamp(L.Tactics, 0.f, 1.f);
	Rules.Exposure = Tune.CoverExposure + Tune.CoverExposureCare * (1.f - Care);
	Rules.Rest = Tune.CoverRest + Tune.CoverRestCare * (1.f - Care) + L.Reaction;
	Rules.Wound = Tune.CoverWound;
	Rules.OutTimeout = Tune.CoverOutTimeout;
	Rules.Quiet = Tune.CoverQuiet;
	Rules.Push = Tune.CoverPush;
	return Rules;
}

FRobotCoverBody ARobotAIController::CoverBody(const ARobotPawn* Who)
{
	FRobotCoverBody Body;
	if (!Who) return Body;
	const FVector At = Who->GetActorLocation();
	float Side = 0.f, Top = 0.f;
	for (const FName Key : { FName(TEXT("torso")), FName(TEXT("cockpit")), FName(TEXT("armL")), FName(TEXT("armR")) })
	{
		if (!Who->Part(Key)) continue;
		const FVector Pos = Who->PartPos(Key);
		Side = FMath::Max(Side, float(FVector::Dist2D(Pos, At)));
		Top = FMath::Max(Top, float(Pos.Z));
	}
	Body.Eye = float(Who->TorsoPos().Z) / RD_M;
	Body.HalfW = Side / RD_M + 0.5f;
	Body.Top = FMath::Max(Body.Eye, Top / RD_M) + 0.6f;
	return Body;
}

void ARobotAIController::CoverGun(bool& bReady, bool& bHot) const
{
	bReady = true; bHot = false;
	const ARobotPawn* R = Robot();
	if (!R) return;
	const FRobotWeapon* Main = nullptr;
	float Biggest = -1.f;
	for (const FRobotWeapon& W : R->Weapons)
	{
		const FRobotPart* Gun = R->Part(W.PartKey);
		if (!Gun || !Gun->IsAlive()) continue;
		const FWeaponDef& Def = W.Fit.Def;
		const float Pull = Def.Damage * FMath::Max(1, Def.Pellets) * FMath::Max(1, Def.Salvo);
		if (Pull > Biggest) { Biggest = Pull; Main = &W; }
	}
	const float Limit = R->Stats.HeatCap * FMath::Min(L.HeatLimit, 1.f);
	bHot = R->bOverheated || R->Heat >= Limit * 0.9f || (Main && (Main->bThermalLocked || Main->HeatFraction() > 0.85f));
	bReady = Main && Main->Cd <= 0.f && Main->RecoveryLeft <= 0.f && !Main->bThermalLocked && Main->HasShotHeatRoom() && RobotWeaponHeatBudget::CoreRoom(*R, *Main) && WeaponHeatOk(*Main);
}

bool ARobotAIController::FightFromCover(const FVector& P, const FVector& Tp, float Dt, bool bSees, FVector2D& Mv, bool& bKnownWay)
{
	bKnownWay = false;
	const ARobotPawn* R = Robot();
	const ARobotPawn* T = Target.Get();
	const UWorld* W = GetWorld();
	const ARobotDuelGameMode* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
	const ARobotArena* A = ARobotArena::Find(this);
	if (!R || !T || !G || !A) { Cover.Drop(); return false; }
	if (CoverArena.Get() != A)
	{
		// the blocks as the data has them (RobotArenaLayout.h), for the layout this arena was built from
		const FMapDef& Map = G->MapDefInPlay();
		CoverSolids = FRobotArenaLayout::Blocks(Map);
		CoverRadius = Map.Radius;
		CoverArena = A;
		CoverSpot.Reset();
		CoverPickT = 0.f;
	}
	const float Health = R->Health01();
	const bool bHurt = R->Tally.Dmg > CoverDealt + 0.01f || Health < CoverHealth - 0.001f;
	CoverDealt = R->Tally.Dmg; CoverHealth = Health;
	const FVector2D Enemy = CoverMetres(V2(Tp));
	CoverPickT -= Dt;
	// a spot is kept until the enemy has moved some way, or the pilot is seen where it hides
	const FAIRulesDef& Tune = AiRulesOf(this);
	if (CoverPickT <= 0.f && (!CoverSpot.IsSet() || FVector2D::Distance(Enemy, CoverVs) > Tune.CoverRepick || CoverExposed > Tune.CoverSeenRepick))
	{
		CoverPickT = 1.f;
		FRobotCoverAsk Ask;
		Ask.Radius = CoverRadius;
		Ask.MaxRange = FMath::Max(15.f, R->Reach() * 0.95f);
		Ask.MinRange = FMath::Min(10.f, Ask.MaxRange * 0.5f);
		Ask.WantRange = FMath::Clamp(RangeM, Ask.MinRange, Ask.MaxRange);
		const TOptional<FRobotCoverSpot> Was = CoverSpot;
		CoverSpot = FRobotCoverPlan::Pick(CoverSolids, Ask, CoverMetres(V2(P)), CoverBody(R), Enemy, CoverBody(T));
		if (CoverSpot.IsSet() && (!Was.IsSet() || FVector2D::Distance(Was->Hide, CoverSpot->Hide) > 1.f)) ++Cover.Spots;
		CoverVs = Enemy;
		CoverExposed = 0.f;
	}
	if (!CoverSpot.IsSet()) { Cover.Drop(); return false; }
	const FVector2D Hide = CoverCm(CoverSpot->Hide);
	const bool bAtHide = FVector2D::Distance(Hide, V2(P)) < 150.f;
	CoverExposed = Cover.Step == ERobotCoverStep::Hide && bAtHide && bSees ? CoverExposed + Dt : 0.f;
	FRobotCoverRhythm::FInput In;
	In.Dt = Dt; In.bAtHide = bAtHide; In.bSeen = bSees; In.Health = Health; In.bHurt = bHurt;
	CoverGun(In.bReady, In.bHot);
	if (!Cover.Update(In, CoverRules())) return false;
	// To the hide spot or out to the peek. Straight when nothing stands in the way: the route grid closes the cells
	// within 2.5 m of a block, so its route can end a cell short of a spot. Otherwise round the blocks on the grid.
	const FVector2D WantM = Cover.Step == ERobotCoverStep::Out ? CoverSpot->Peek : CoverSpot->Hide;
	const FVector2D Want = CoverCm(WantM);
	FVector2D Via = Want;
	bKnownWay = FRobotCoverPlan::WalkClear(CoverSolids, CoverMetres(V2(P)), WantM);
	if (!bKnownWay) bKnownWay = FRobotNav::Steer(this, V2(P), Want, Via);
	Mv = FVector2D::Distance(Want, V2(P)) < 120.f ? FVector2D::ZeroVector : (Via - V2(P)).GetSafeNormal() * 1.3f;
	return true;
}

bool ARobotAIController::LongShots() const
{
	const int32 V = CVarLongShots.GetValueOnGameThread();
	const ARobotPawn* R = Robot();
	return V == 1 || (R && ((V == 2 && R->Team == 0) || (V == 3 && R->Team == 1)));
}

float ARobotAIController::HitChance(const FRobotWeapon& W, const ARobotPawn* T, float DistM) const
{
	const ARobotPawn* R = Robot();
	if (!R || !T || !T->Body) return 0.f;
	const FWeaponDef& D = W.Fit.Def;
	if (D.Kind == TEXT("flame")) return DistM <= D.Range ? 1.f : 0.f;
	// what can be hit: the robot's box, and for a blast also the ground round it
	const FVector Ext = T->Body->GetScaledBoxExtent() / RD_M;
	float HalfW = FMath::Max(0.5f, float(Ext.X + Ext.Y) * 0.5f), HalfH = FMath::Max(0.5f, float(Ext.Z));
	if (D.IsSplashy() && D.Splash > 0.f) { HalfW += D.Splash * 0.5f; HalfH += D.Splash * 0.5f; }
	// The gun's scatter as ARobotPawn::Fire draws it (a half-normal angle of 0.6 times the graded cone):
	// about 0.42 of the cone per axis.
	const float Cone = D.Spread * FMath::Max(0.7f, 1.45f - 0.15f * W.Fit.Grade - 0.06f * W.Fit.Level) * DEG;
	const float Scatter = 0.42f * Cone * DistM;
	// The pilot's own aim error, as it is drawn in Tick (the vertical part a quarter of it).
	const float Skill = L.AimError * AimSpreadScale() * FMath::Max(0.5f, DistM / 30.f) * (T->IsCamoHidden() ? 3.f : 1.f);
	// The part of the target's movement this pilot does not lead.
	const float Miss = !D.IsHitscan() && D.Speed > 0.f ? (1.f - FMath::Clamp(L.Lead, 0.f, 1.f)) * float(T->Vel.Size2D()) * DistM / D.Speed : 0.f;
	float Sx = FMath::Sqrt(Skill * Skill + Scatter * Scatter + Miss * Miss), Sz = FMath::Sqrt(FMath::Square(Skill * 0.25f) + Scatter * Scatter);
	if (D.bGuided || R->Stats.Mod(TEXT("guidance"))) { Sx *= 0.5f; Sz *= 0.5f; } // the seeker takes up much of the error
	return FMath::Clamp(Erf(HalfW / (Sx * UE_SQRT_2 + 1.e-3f)) * Erf(HalfH / (Sz * UE_SQRT_2 + 1.e-3f)), 0.f, 1.f);
}

bool ARobotAIController::WeaponHeatOk(const FRobotWeapon& W) const
{
	const ARobotPawn* R = Robot();
	if (!R || bIgnoreHeat || L.HeatLimit >= 1.f || W.SalvoLeft > 0) return true;
	// The gun: not the shot after which its next pulse would not fit, when that latches it below one pulse of room.
	const FRobotThermalProfile P = W.ThermalProfile();
	if (W.LatchBites() && W.LocalHeat + 2.f * P.PulseHeat > P.Capacity + KINDA_SMALL_NUMBER) return false;
	// The core: not the shot after which no gun it feeds fits any more.
	const float Cost = RobotWeaponHeatBudget::CoreCost(*R, W);
	if (Cost <= 0.f || R->HeatResume <= 0.f) return true;
	float Least = Cost;
	for (const FRobotWeapon& Gun : R->Weapons)
	{
		const FRobotPart* Part = R->Part(Gun.PartKey);
		const float GunCost = RobotWeaponHeatBudget::CoreCost(*R, Gun);
		if (Part && Part->IsAlive() && GunCost > 0.f) Least = FMath::Min(Least, GunCost);
	}
	return R->Heat + Cost + Least <= FMath::Max(1.f, R->Stats.HeatCap) + KINDA_SMALL_NUMBER;
}

float ARobotAIController::AimSpreadScale(const FAIDef& Level, float SeenS, float Weight, float Speed01)
{
	const float Settle = 1.f + FMath::Max(0.f, Level.SettleAmp) * FMath::Clamp(Weight, 0.f, 1.f) * FMath::Exp(-FMath::Max(0.f, SeenS) / FMath::Max(0.05f, Level.SettleTime));
	const float Move = 1.f + FMath::Max(0.f, Level.MoveBloom) * FMath::Clamp(Speed01, 0.f, 1.f);
	return Settle * Move;
}

float ARobotAIController::AimSpreadScale() const
{
	const ARobotPawn* R = Robot();
	if (!R) return 1.f;
	return AimSpreadScale(L, Seen, SettleW, float(R->Vel.Size2D()) / FMath::Max(1.f, R->Stats.Speed));
}

float ARobotAIController::GoalThinkOf(const FAIDef& Level)
{
	return FMath::Clamp(Level.GoalThink, 0.5f, 4.f);
}

float ARobotAIController::GoalPaceOf(const FAIDef& Level)
{
	return FMath::Clamp(Level.GoalPace, 0.6f, 1.f);
}

float ARobotAIController::PaceFor(const FAIDef& Level, bool bMapGoal, bool bEnemyInSight, bool bFleeing)
{
	return bMapGoal && !bEnemyInSight && !bFleeing ? GoalPaceOf(Level) : 1.f;
}
