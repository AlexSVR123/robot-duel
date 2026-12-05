#include "RobotWar.h"
#include "RobotLocale.h"
#include "RobotHitCallouts.h"
#include "RobotMatchStats.h"
#include "RobotDiagnostics.h"
#include "RobotCodex.h"
#include "RobotOnline.h"
#include "RobotPlayerController.h"
#include "RobotNet.h"
#include "RobotFusionAssembly.h"
#include "RobotOpeningLoadout.h"
#include "RobotControlHints.h"

#include "RobotWarAI.h"
#include "RobotPawn.h"
#include "RobotModules.h"
#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotCombat.h"
#include "RobotFx.h"
#include "RobotProjectile.h"
#include "RobotDuelGameMode.h"
#include "RobotVillageScenery.h"
#include "RobotVillageBattle.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"

namespace
{
	FVector2D V2(const FVector& V) { return FVector2D(V.X, V.Y); }
	float DistM(const FVector2D& A, const FVector2D& B) { return FVector2D::Distance(A, B) / RD_M; }
	float DistM(const ARobotPawn* A, const FVector2D& B) { return DistM(V2(A->GetActorLocation()), B); }
	float DistM(const ARobotPawn* A, const ARobotPawn* B) { return FVector::Dist(A->GetActorLocation(), B->GetActorLocation()) / RD_M; }
	/** distance from the map centre, m */
	float CentreM(const ARobotPawn* R) { return V2(R->GetActorLocation()).Size() / RD_M; }
	FItemStateFn Common() { return [](const FString&, const FString&) { return FItemState(); }; }
	FString MmSs(float S) { const int32 I = FMath::Max(0, FMath::FloorToInt(S)); return FString::Printf(TEXT("%d:%02d"), I / 60, I % 60); }
	template <typename T> void Shuffle(TArray<T>& A) { for (int32 i = A.Num() - 1; i > 0; --i) A.Swap(i, FMath::RandRange(0, i)); }
	template <typename T> T Pick(const TArray<T>& A) { return A[FMath::RandRange(0, A.Num() - 1)]; }
	const FLinearColor Gold(1.f, 0.88f, 0.54f);
	const FLinearColor Cyan(0.5f, 0.9f, 1.f);
	/** Modules the shop can sell: every module with MK data (passive, drones and active ones are all ported). */
	bool Works(const FRobotDuelData& D, const FString& Id) { const FModuleDef* M = D.Modules.Find(Id); return M && M->Mk.Num() > 0; }
	int32 UsedSockets(const FRobotLoadout& Lo) { int32 N = 0; for (const FString& M : Lo.Modules) if (!M.IsEmpty()) ++N; return N; }
}

ARobotWar::ARobotWar()
{
	PrimaryActorTick.bCanEverTick = true;
	Root = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
	RootComponent = Root;
}

ARobotWar* ARobotWar::Find(const UObject* WorldContext)
{
	UWorld* W = WorldContext ? WorldContext->GetWorld() : nullptr;
	if (!W) return nullptr;
	for (TActorIterator<ARobotWar> It(W); It; ++It) if (!It->IsActorBeingDestroyed()) return *It;
	return nullptr;
}

ARobotPawn* ARobotWar::Commander(int32 Idx) const
{
	return GM && GM->Robots.IsValidIndex(Idx) ? GM->Robots[Idx].Get() : nullptr;
}

bool ARobotWar::HasFixedTeams() const
{
    return GM && GM->IsTeamBattle();
}

bool ARobotWar::OpeningPurchasePhase() const
{
	return GM && GM->State == ERobotMatchState::Countdown && T == 0.f && !bOver
		&& URobotDuelDataSubsystem::D(this).War.OpeningSeconds > 0.f;
}

bool ARobotWar::CanUseArmory(const ARobotPawn* R) const
{
	if (!R || R->IsOut()) return false;
	if (R->IsShopSafe()) return true;
	if (!OpeningPurchasePhase()) return false;
	if (AtBase(R)) return true;
	// Fixed-team wing spawns sit outside the commander's small repair/hire
	// circle. Their own deployment pad is equally eligible during preparation.
	const int32 Idx = EconomyIndex(R);
	return HasFixedTeams() && Idx >= 2 && R->Team >= 0 && R->Team < 2
		&& DistM(R, Bases[R->Team] + WingOffset(Idx, R->Team))
			< URobotDuelDataSubsystem::D(this).War.Hangar.Radius;
}

int32 ARobotWar::EconomyIndex(const ARobotPawn* R) const
{
    if (!R || !GM) return INDEX_NONE;
    const int32 Idx = GM->Robots.IndexOfByKey(R);
	return Idx >= 0 && Idx < MaxEconomies ? Idx : INDEX_NONE;
}

FVector2D ARobotWar::WingOffset(int32 Idx, int32 Team) const
{
	if (Idx < 2) return FVector2D::ZeroVector;
	// wings 2/3 stand 10 m either side of the commander, 4/5 at 20 m, and so on; a step back for each pair
	const int32 Slot = (Idx - 2) / 2, Pair = Slot / 2;
	const float Lane = (Pair + 1) * 10.f * ((Slot % 2) ? 1.f : -1.f);
	return ARobotArena::ToUE(Lane, (Team ? -2.f : 2.f) * (1.f + Pair * 0.6f));
}

float ARobotWar::SpawnProtectionRemaining(const ARobotPawn* R) const
{
	const int32 Idx=EconomyIndex(R);return Idx>=0 && !bOver?FMath::Max(0.f,Economy(Idx).SpawnBoostUntil-T):0.f;
}

float ARobotWar::SpawnDamageTaken(const ARobotPawn* R) const
{
	const int32 Idx=EconomyIndex(R);if(Idx<0 || bOver)return 1.f;
	if(T<Economy(Idx).SpawnGraceUntil)return 0.f;
	return T<Economy(Idx).SpawnBoostUntil?.8f:1.f;
}

float ARobotWar::SpawnWeaponMultiplier(const ARobotPawn* R)
{
	const ARobotWar* W=R?Find(R):nullptr;return W && W->SpawnProtectionRemaining(R)>0.f?1.2f:1.f;
}

ARobotPawn* ARobotWar::SpawnWing(int32 Idx)
{
    const int32 Team = Idx % 2, Slot = (Idx - 2) / 2;
    FWarSide& P = Economy(Idx);
    const FVector2D Off = WingOffset(Idx, Team);
    ARobotPawn* R = SpawnPawn(Team, P.Lo, StateFn(Idx), FString::Printf(TEXT("%s %d"), Team ? TEXT("Red") : TEXT("Blue"), Slot + 2), Bases[Team] + Off, BaseYaw[Team]);
    if (!R) return nullptr;
    GM->Robots[Idx] = R;
    Mercs.Add(R);
    R->Enemy = Commander(1 - Team);
    MakePilot(R, R->Enemy.Get(), P.Skill, Team, false);
    return R;
}

void ARobotWar::EndPlay(const EEndPlayReason::Type Reason)
{
	if(GetNetMode()==NM_Client){Super::EndPlay(Reason);return;} // replicated pawns are borrowed by the client HUD
	for (ARobotWarAI* P : Pilots) if (P) { P->UnPossess(); P->Destroy(); }
	Pilots.Reset();
	for (ARobotPawn* M : Mercs) if (M) M->Destroy();
	Mercs.Reset();
	for (ARobotPawn* M : Wrecks) if (IsValid(M)) M->Destroy();
	Wrecks.Reset();
	Super::EndPlay(Reason);
}

// ------------------------------------------------------------------ set-up

FItemStateFn ARobotWar::StateFn(int32 Idx, const TMap<FString, int32>* MkOver) const
{
	const TMap<FString, int32> Mk = MkOver ? *MkOver : Economy(Idx).Mk;
	const TMap<FString, int32> Wl = Economy(Idx).Wl;
	const int32 MaxL = URobotDuelDataSubsystem::D(this).Upgrades.MaxLevel;
	// Only the bots of a bot campaign fight have a gear floor; Common +0 MK1 is no floor at all.
	const FItemState Gear = Economy(Idx).Gear;
	const bool bGear = Gear.Grade > 0 || Gear.Level > 0 || Gear.Mk > 1;
	return [Mk, Wl, MaxL, Gear, bGear](const FString& Cat, const FString& Id)
	{
		FItemState S;
		if (Cat == TEXT("modules")) { const int32* M = Mk.Find(Id); S.Mk = M ? *M : 1; }
		else if (Cat == TEXT("weapons")) { const int32* L = Wl.Find(Id); S.Level = FMath::Min(MaxL, L ? *L : 0); }
		if (bGear)
		{
			S.Grade = FMath::Max(S.Grade, Gear.Grade);
			S.Level = FMath::Min(MaxL, FMath::Max(S.Level, Gear.Level));
			S.Mk = FMath::Max(S.Mk, Gear.Mk);
		}
		return S;
	};
}

ARobotPawn* ARobotWar::SpawnPawn(int32 Team, const FRobotLoadout& Lo, const FItemStateFn& Fn, const FString& Name, const FVector2D& XY, float Yaw)
{
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ARobotPawn* R = GetWorld()->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(), FVector(XY.X, XY.Y, 400.f), FRotator::ZeroRotator, P);
	if (!R) return nullptr;
	R->InitRobot(Team, Lo, Fn, Name);
	R->Place(XY, Yaw);
	if (UsesTeamCourtyards()) R->bSafe = IsShopProtected(R);
	return R;
}

ARobotWarAI* ARobotWar::MakePilot(ARobotPawn* R, ARobotPawn* Tg, const FString& Level, int32 Team, bool bMerc)
{
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ARobotWarAI* AI = GetWorld()->SpawnActor<ARobotWarAI>(ARobotWarAI::StaticClass(), FTransform::Identity, P);
	if (!AI) return nullptr;
	AI->Team = Team;
	AI->bMerc = bMerc;
	AI->Level = Level;
	AI->Possess(R);
	AI->Setup(Tg, Level);
	AI->SetControlRotation(FRotator(-12.f, FMath::RadiansToDegrees(R->TorsoYaw), 0.f));
	Pilots.Add(AI);
	return AI;
}

ARobotWarAI* ARobotWar::PilotOf(const ARobotPawn* R) const
{
	for (ARobotWarAI* P : Pilots) if (P && P->GetPawn() == R) return P;
	return nullptr;
}

void ARobotWar::Begin(ARobotDuelGameMode* InGM, bool bInWatch, const FRobotLoadout& FrameA, const FRobotLoadout& FrameB, const FString& SkillA, const FString& SkillB, const FString& NameA, const FString& NameB, const TArray<FRobotLoadout>* IndividualFrames)
{
	GM = InGM;
	bWatch = bInWatch;
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FMapDef& Map = GM ? GM->WarMapDef() : D.WarMap;
	Bases[0] = ARobotArena::ToUE(0.f, -Map.SpawnDistance);
	Bases[1] = ARobotArena::ToUE(0.f, Map.SpawnDistance);
	BaseYaw[0] = 0.f; BaseYaw[1] = PI;
	Shops.Reset();
	for (const FVector2D& S : Map.Shops) Shops.Add(ARobotArena::ToUE(S.X, S.Y));

	// Original pilots get a one-time opening budget and a free MG. Later hires
	// use the separate recruit budget; refits/respawns preserve their wallet.
	const FRobotLoadout* In[2] = { &FrameA, &FrameB };
	const FString* Sk[2] = { &SkillA, &SkillB };
	for (int32 i = 0; i < 2; ++i)
	{
		Sides[i] = FRobotOpeningLoadout::NewParticipant(D,
			IndividualFrames && IndividualFrames->IsValidIndex(i) ? (*IndividualFrames)[i] : *In[i],
			*Sk[i], ERobotWarEntry::Original);
		Sides[i].Gear = StartGear[i];
	}
	// A bot campaign fight: the player's robot comes back as the last fight of the run left it (RobotCampaign.h).
	if (CarriedStart.IsSet())
	{
		const FString Skill = Sides[0].Skill;
		Sides[0] = CarriedStart.GetValue();
		Sides[0].Skill = Skill;
		Sides[0].Gear = StartGear[0];
	}
	GenOffers();
	DropT = D.War.Drop.First;

	ARobotPawn* A = SpawnPawn(0, Sides[0].Lo, StateFn(0), NameA, Bases[0], BaseYaw[0]);
	ARobotPawn* B = SpawnPawn(1, Sides[1].Lo, StateFn(1), NameB, Bases[1], BaseYaw[1]);
	if (!A || !B) return;
	GM->Robots.Reset();
	GM->Robots.Add(A); GM->Robots.Add(B);
	A->Enemy = B; B->Enemy = A;
	if (CarriedStart.IsSet())
	{
		// what it earned in salvage and perk rounds stays on the frame, as it does through a respawn
		ApplySalvage(A);
		for (const TPair<FString, int32>& Pk : Sides[0].Perks) A->AddPerk(Pk.Key, Pk.Value);
	}
	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	if (bWatch || !PC) MakePilot(A, B, SkillA, 0, false);
	else { PC->Possess(A); PC->SetControlRotation(FRotator(-12.f, 0.f, 0.f)); }
	if (ARobotWarAI* AI = MakePilot(B, A, SkillB, 1, false)) AI->bDriveCamera = true;
    if (HasFixedTeams())
    {
        const int32 N = FMath::Clamp(GM->TeamSize() * 2, 2, MaxEconomies);
        GM->Robots.SetNum(N);
        for (int32 Idx = 2; Idx < N; ++Idx)
        {
            Economy(Idx) = FRobotOpeningLoadout::NewParticipant(D,
                IndividualFrames && IndividualFrames->IsValidIndex(Idx) ? (*IndividualFrames)[Idx] : *In[Idx % 2],
                *Sk[Idx % 2], ERobotWarEntry::Original);
            Economy(Idx).Gear = StartGear[Idx % 2];
            SpawnWing(Idx);
        }
    }
	for(int32 Idx=0;Idx<GM->Robots.Num();++Idx){Economy(Idx).SpawnBoostUntil=5.f;Economy(Idx).SpawnGraceUntil=1.f;}
	BuildSectorZones();
	InitPoints();
}

// ------------------------------------------------------------------ queries

const FWarZone* ARobotWar::ZoneAt(const FVector& P) const
{
	const float Xm = P.Y / RD_M, Zm = P.X / RD_M; // prototype (x, z)
	for (const FWarZone& Z : ZoneList())
	{
		const float Dx = Xm - Z.CX, Dz = Zm - Z.CZ;
		if (Z.HalfX > 0.f ? (FMath::Abs(Dx) < Z.HalfX && FMath::Abs(Dz) < Z.HalfZ) : Dx * Dx + Dz * Dz < Z.R * Z.R) return &Z;
	}
	return nullptr;
}

const TArray<FWarZone>& ARobotWar::ZoneList() const
{
	if(IsSectorControl() && SectorZones.Num())return SectorZones;
	if (GM && GM->WarMapDef().Zones.Num()) return GM->WarMapDef().Zones;
	return URobotDuelDataSubsystem::D(this).War.Zones;
}

FVector2D ARobotWar::FarmPoint(float MinM, float MaxM, int32 Team) const
{
	const TArray<FWarZone>& Zs = ZoneList();
	if (PointZones.Num())
	{
		// a map with control points: go and take or hold one. Points the team does not own weigh most,
		// the richer ones more; a little spread inside the circle so a squad does not stack on one spot
		float Sum = 0.f;
		TArray<float> Wt;
		for (int32 i = 0; i < PointZones.Num(); ++i)
		{
			const FWarZone& Z = Zs[PointZones[i]];
			float W = Z.Rate * (Team >= 0 && PointOwner.IsValidIndex(i) && PointOwner[i] == Team ? 0.45f : 1.f);
			if (Team >= 0 && PointCount.IsValidIndex(i) && (Team ? PointCount[i].X : PointCount[i].Y) > 0) W *= 1.6f; // the enemy is taking it: answer
			Wt.Add(W); Sum += W;
		}
		float Pick = FMath::FRand() * Sum;
		int32 Bi = 0;
		for (int32 i = 0; i < Wt.Num(); ++i) { Pick -= Wt[i]; if (Pick <= 0.f) { Bi = i; break; } }
		const FWarZone& Z = Zs[PointZones[Bi]];
		const float A = FMath::FRand() * 2.f * PI, Rr = FMath::Sqrt(FMath::FRand()) * Z.R * 0.7f;
		return ARobotArena::ToUE(Z.CX + FMath::Cos(A) * Rr, Z.CZ + FMath::Sin(A) * Rr);
	}
	if (Zs.Num() && Zs[0].HalfX > 0.f)
	{
		// along the strip, spread a few times further than the ring radius would be, kept off the curbs
		const float Along = FMath::Min(Zs[0].HalfX * 0.75f, MaxM * 3.f), Across = Zs[0].HalfZ * 0.6f;
		return ARobotArena::ToUE(FMath::FRandRange(-Along, Along), FMath::FRandRange(-Across, Across));
	}
	const float A = FMath::FRand() * 2.f * PI, R = FMath::FRandRange(MinM, MaxM) * RD_M;
	return FVector2D(FMath::Cos(A) * R, FMath::Sin(A) * R);
}

float ARobotWar::RateOf(const ARobotPawn* R) const
{
	if (!R || R->IsOut() || R->IsShopSafe()) return 0.f;
	const FWarZone* Z = ZoneAt(R->GetActorLocation());
	return Z ? Z->Rate : URobotDuelDataSubsystem::D(this).War.BaseRate;
}

FVector2D ARobotWar::NearestShop(const ARobotPawn* R, float& OutDistM) const
{
	FVector2D Best = FVector2D::ZeroVector; OutDistM = 1e9f;
	if (!R) return Best;
	if (UsesTeamCourtyards() && R->Team >= 0 && R->Team < 2)
	{
		const FVector2D Court = RobotAlesino::Battle::BaseCourt(R->Team);
		Best = ARobotArena::ToUE(Court.X, Court.Y);
		const FVector2D P(R->GetActorLocation().Y / RD_M, R->GetActorLocation().X / RD_M);
		const FVector2D D = P - Court, H = RobotAlesino::Battle::BaseHalf();
		OutDistM = FVector2D(FMath::Max(0.f, FMath::Abs(D.X) - H.X), FMath::Max(0.f, FMath::Abs(D.Y) - H.Y)).Size();
		return Best;
	}
	for (const FVector2D& S : Shops) { const float D = DistM(R, S); if (D < OutDistM) { OutDistM = D; Best = S; } }
	return Best;
}

bool ARobotWar::UsesTeamCourtyards() const
{
	return GM && GM->bVillageMap && RobotAlesino::Battle::Enabled();
}

bool ARobotWar::ShopContains(const FVector2D& PosCm, int32 Team, float PadM) const
{
	if (PosCm.ContainsNaN() || !FMath::IsFinite(PadM)) return false;
	if (UsesTeamCourtyards())
	{
		const FVector2D P(PosCm.Y / RD_M, PosCm.X / RD_M);
		const float Pad = FMath::Max(0.f, PadM);
		const FVector2D Half = RobotAlesino::Battle::BaseHalf() + FVector2D(Pad, Pad);
		for (int32 CourtTeam = 0; CourtTeam < 2; ++CourtTeam) if (Team == INDEX_NONE || Team == CourtTeam)
		{
			const FVector2D D = P - RobotAlesino::Battle::BaseCourt(CourtTeam);
			if (FMath::Abs(D.X) < Half.X && FMath::Abs(D.Y) < Half.Y) return true;
		}
		return false;
	}
	const float Radius = URobotDuelDataSubsystem::D(this).War.ShopRadius + FMath::Max(0.f, PadM);
	for (const FVector2D& S : Shops) if (DistM(PosCm, S) < Radius) return true;
	return false;
}

bool ARobotWar::IsShopProtected(const ARobotPawn* R) const
{
	return R && !R->IsOut() && ShopContains(V2(R->GetActorLocation()), R->Team);
}

bool ARobotWar::AtBase(const ARobotPawn* R) const
{
	return R && R->Team >= 0 && R->Team < 2 && DistM(R, Bases[R->Team]) < URobotDuelDataSubsystem::D(this).War.Hangar.Radius;
}

int32 ARobotWar::KillTarget() const
{
	return GM ? GM->WarKillTarget() : URobotDuelDataSubsystem::D(this).War.KillTarget;
}

float ARobotWar::TimeLimit() const
{
	return GM ? GM->WarTimeLimit() : URobotDuelDataSubsystem::D(this).War.TimeLimit;
}

bool ARobotWar::HangarOpen() const
{
	return T >= URobotDuelDataSubsystem::D(this).War.Hangar.OpensAt || Sides[0].Kills + Sides[1].Kills > 0;
}

int32 ARobotWar::MercsOut(int32 Team) const
{
	int32 N = 0;
	for (const ARobotPawn* M : Mercs) if (M && M->Team == Team && !M->IsOut()) ++N;
	return N;
}

int32 ARobotWar::RepairCost(const ARobotPawn* R) const
{
	const FWarDef& W = URobotDuelDataSubsystem::D(this).War;
	if (!R) return 0;
	float Miss = 0.f;
	for (const TPair<FName, FRobotPart>& KV : R->Parts) Miss += KV.Value.bDestroyed ? KV.Value.MaxHp : KV.Value.MaxHp - KV.Value.Hp;
	for (const FArmorTile& Tl : R->Tiles) Miss += Tl.bAlive ? Tl.MaxHp - Tl.Hp : Tl.MaxHp;
	Miss += (R->PilotMax - R->PilotHp) * W.PilotRepair;
	return Miss < 8.f ? 0 : FMath::Max(FMath::RoundToInt(W.RepairMin), FMath::RoundToInt(Miss * W.RepairPerHp));
}

FWarQuote ARobotWar::Quote(int32 Idx, const FWarItem& It) const
{
	return QuoteFor(Idx, It, Economy(Idx));
}

FWarQuote ARobotWar::QuoteFor(int32 Idx, const FWarItem& It, const FWarSide& P) const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FWarDef& W = D.War;
	FWarQuote Q;
	Q.Lo = P.Lo; Q.Mk = P.Mk;
	int32 Cost = 0, Refund = 0;
	const FChassisDef* Ch = D.Chassis.Find(Q.Lo.Chassis);
	if (!Ch) { Q.Why = TEXT("?"); return Q; }
	switch (It.T)
	{
	case EWarItem::Weapon:
	{
		const int32* Pr = W.Prices.Weapons.Find(It.Id);
		if (!Ch->Slots.Contains(It.Slot) || !Pr) { Q.Why = TEXT("No slot"); return Q; }
		const FString* Cur = Q.Lo.Weapons.Find(It.Slot);
		if (Cur && *Cur == It.Id) { Q.Why = TEXT("Fitted"); return Q; }
		Cost = *Pr;
		if (Cur) { const int32 Wp = URobotDuelDataSubsystem::WeaponPrice(D, *Cur); if (Wp > 0) Refund = FMath::RoundToInt(Wp * W.SellBack); }
		Q.Lo.Weapons.Add(It.Slot, It.Id);
		break;
	}
	case EWarItem::Module:
	{
		if (Q.Lo.Modules.Contains(It.Id)) { Q.Why = TEXT("Owned"); return Q; }
		for (const TPair<FString, int32>& Pk : P.Perks) if (Pk.Key == It.Id) { Q.Why = TEXT("Perk"); return Q; }
		if (UsedSockets(Q.Lo) >= Ch->Sockets) { Q.Why = TEXT("No free socket"); return Q; }
		const int32 J = Q.Lo.Modules.IndexOfByKey(FString());
		if (J == INDEX_NONE) Q.Lo.Modules.Add(It.Id); else Q.Lo.Modules[J] = It.Id;
		Q.Mk.Add(It.Id, 1);
		const int32* Pr = W.Prices.Modules.Find(It.Id);
		Cost = Pr ? *Pr : 0;
		break;
	}
	case EWarItem::Mk:
	{
		if (!Q.Lo.Modules.Contains(It.Id)) { Q.Why = TEXT("Not fitted"); return Q; }
		const int32* Mp = Q.Mk.Find(It.Id);
		const int32 M = Mp ? *Mp : 1;
		if (M >= D.Upgrades.MaxMk) { Q.Why = FString::Printf(TEXT("MK%d max"), M); return Q; }
		Cost = W.Prices.Mk.IsValidIndex(M) ? W.Prices.Mk[M] : 900;
		Q.Mk.Add(It.Id, M + 1);
		break;
	}
	case EWarItem::Fuse:
	{
		if(!It.Id.IsEmpty() || !It.Slot.IsEmpty())
		{
			if((It.Slot!=TEXT("armL") && It.Slot!=TEXT("armR")) || !Ch->Slots.Contains(It.Slot) || !It.Id.StartsWith(TEXT("f:")) || !It.Id.Mid(2).IsNumeric()){Q.Why=TEXT("Choose a hand and a valid recipe");return Q;}
			const int32 Index=FCString::Atoi(*It.Id.Mid(2));
			if(!D.Fusions.IsValidIndex(Index)){Q.Why=TEXT("Unknown recipe");return Q;}
			const FString Current=P.Lo.Weapons.FindRef(It.Slot),Result=D.Fusions[Index].Result;
			if(Current==Result){Q.Why=TEXT("Fitted in this hand");return Q;}
			auto Plan=RobotFusionAssembly::Plan(D,Index,Current,P.Wl);
			if(!Plan && !Current.IsEmpty())if(const auto* Old=D.Weapons.Find(Current);Old && !Old->bFused)
			{
				Plan=RobotFusionAssembly::Plan(D,Index,FString(),P.Wl);
				Refund=FMath::RoundToInt(URobotDuelDataSubsystem::WeaponPrice(D,Current)*W.SellBack);
			}
			if(!Plan){Q.Why=Current.IsEmpty()?TEXT("Recipe unavailable"):TEXT("Use an empty hand or a matching ingredient");return Q;}
			Q.bAssembly=true;Q.PartsCost=Plan->Parts;Q.RecipesCost=Plan->Fees;Q.ReusedIngredient=Plan->Reused?Current:FString();
			Cost=Plan->Cost();Q.LevelId=Result;Q.Level=Plan->Level;Q.Lo.Weapons.Add(It.Slot,Result);
			break;
		}
		const FString* A = Q.Lo.Weapons.Find(TEXT("armL"));
		const FString* B = Q.Lo.Weapons.Find(TEXT("armR"));
		const FFusionRecipe* F = A && B ? URobotDuelDataSubsystem::RecipeFor(D, *A, *B) : nullptr;
		if (!F) { Q.Why = TEXT("No matching pair"); return Q; }
		Cost = URobotDuelDataSubsystem::FusionCost(D, *F);
		// Snapshot levels before editing the map: Remove invalidates A and Add can replace B.
		const int32 InputLevelA=P.Wl.FindRef(*A),InputLevelB=P.Wl.FindRef(*B);
		// the two hand guns become one gun in the right hand; the left hand is free for the next gun
		Q.Lo.Weapons.Add(TEXT("armR"), F->Result);
		Q.Lo.Weapons.Remove(TEXT("armL"));
		// MK: the inputs' average minus one (two MK2 guns give MK1); a gun type already known at a higher MK keeps it
		Q.LevelId = F->Result;
		Q.Level=FMath::Max(P.Wl.FindRef(F->Result),URobotDuelDataSubsystem::FusedLevel(D,InputLevelA,InputLevelB));
		break;
	}
	default:
		Cost = RepairCost(Commander(Idx));
		if (!Cost) { Q.Why = TEXT("No damage"); return Q; }
		Q.bFix = true;
		break;
	}
	Q.Cost = FMath::Max(0, Cost - Refund);
	if (It.T == EWarItem::Weapon || It.T == EWarItem::Module || It.T == EWarItem::Fuse)
	{
		const FItemStateFn ProjectedState = [&](const FString& Cat, const FString& Id)
		{
			FItemState S;
			if (Cat == TEXT("modules")) S.Mk = Q.Mk.Contains(Id) ? Q.Mk.FindRef(Id) : 1;
			else if (Cat == TEXT("weapons")) S.Level = FMath::Min(D.Upgrades.MaxLevel, Id == Q.LevelId && Q.Level >= 0 ? Q.Level : P.Wl.FindRef(Id));
			return S;
		};
		if (URobotDuelDataSubsystem::ComputeStats(D, Q.Lo, ProjectedState).bOverloaded) { Q.Why = TEXT("Too heavy"); return Q; }
	}
	if (P.Credits < Q.Cost) { Q.Why = FString::Printf(TEXT("Need %d"), Q.Cost); Q.bShort = true; return Q; }
	Q.bOk = true;
	return Q;
}

FString ARobotWar::ItemName(const FWarItem& It, int32 Idx) const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	auto WName = [&](const FString& Id) { const FWeaponDef* Wd = D.Weapons.Find(Id); return Wd ? Wd->Name : Id; };
	auto MName = [&](const FString& Id) { const FModuleDef* M = D.Modules.Find(Id); return M ? M->Name : Id; };
	switch (It.T)
	{
	case EWarItem::Weapon: return WName(It.Id);
	case EWarItem::Module: return MName(It.Id);
	case EWarItem::Mk: { const int32* M = Economy(Idx).Mk.Find(It.Id); return FString::Printf(TEXT("%s MK%d"), *MName(It.Id), (M ? *M : 1) + 1); }
	case EWarItem::Fuse:
	{
		if(It.Id.StartsWith(TEXT("f:")) && It.Id.Mid(2).IsNumeric())
		{
			const int32 Index=FCString::Atoi(*It.Id.Mid(2));
			if(D.Fusions.IsValidIndex(Index))return TEXT("Assemble: ")+WName(D.Fusions[Index].Result)+(It.Slot==TEXT("armL")?TEXT(" (LMB)"):TEXT(" (RMB)"));
		}
		const FString* A = Economy(Idx).Lo.Weapons.Find(TEXT("armL"));
		const FString* B = Economy(Idx).Lo.Weapons.Find(TEXT("armR"));
		const FFusionRecipe* F = A && B ? URobotDuelDataSubsystem::RecipeFor(D, *A, *B) : nullptr;
		return FString::Printf(TEXT("Fusion: %s"), F ? *WName(F->Result) : TEXT("hand guns"));
	}
	default: return TEXT("Full repair");
	}
}

int32 ARobotWar::Value(const FWarSide& P) const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FWarPrices& Pr = D.War.Prices;
	int32 V = 0;
	for (const TPair<FString, FString>& W : P.Lo.Weapons) V += URobotDuelDataSubsystem::WeaponPrice(D, W.Value);
	for (const FString& Id : P.Lo.Modules)
	{
		if (Id.IsEmpty()) continue;
		V += Pr.Modules.FindRef(Id);
		const int32* Mk = P.Mk.Find(Id);
		for (int32 m = 1; m < (Mk ? *Mk : 1); ++m) V += Pr.Mk.IsValidIndex(m) ? Pr.Mk[m] : 0;
	}
	for (const TPair<FString, int32>& K : P.Wl) V += K.Value * 250;
	for (const TPair<FString, int32>& K : P.Pmk) V += K.Value * 250;
	V += P.Perks.Num() * 150;
	return V;
}

int32 ARobotWar::Bounty(float V) const
{
	return FMath::RoundToInt(URobotDuelDataSubsystem::D(this).War.BountyShare * V / 10.f) * 10;
}

ARobotPawn* ARobotWar::NearestHostile(const ARobotPawn* R, float MaxDM) const
{
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!C || !R) return nullptr;
	ARobotPawn* Best = nullptr; float Bd = MaxDM;
	for (ARobotPawn* X : C->AllRobots())
	{
		if (X->Team == R->Team || X->IsOut() || X->IsShopSafe()) continue;
		const float D = DistM(R, X);
		if (D < Bd) { Bd = D; Best = X; }
	}
	return Best;
}

float ARobotWar::RobotPower(const ARobotPawn* X) const
{
	if (!X || X->IsOut() || X->Parts.Num() == 0) return 0.f;
	float TileHp = 0.f; for (const FArmorTile& Tl : X->Tiles) TileHp += Tl.MaxHp;
	const float Tough = FMath::Sqrt(X->Torso().MaxHp + TileHp) / 10.f;
	return (20.f + X->Stats.Dps) * Tough * X->Health01();
}

float ARobotWar::OwnPower(const ARobotPawn* R) const
{
	return R && R->Parts.Num() ? (20.f + R->Stats.Dps) * FMath::Sqrt(R->Torso().MaxHp * 1.5f) / 10.f : 0.f;
}

float ARobotWar::OfferPower(FWarOffer& O) const
{
	if (O.Power < 0.f)
	{
		const FRobotStats St = URobotDuelDataSubsystem::ComputeStats(URobotDuelDataSubsystem::D(this), O.Lo, Common());
		O.Dps = St.Dps; O.Core = St.Hp.Torso;
		O.Power = (20.f + St.Dps) * FMath::Sqrt(St.Hp.Torso * 1.5f) / 10.f;
	}
	return O.Power;
}

bool ARobotWar::Behind(int32 Team) const
{
	if(IsSectorControl())return Reserves[Team]<Reserves[1-Team] || PointsHeld(Team)<PointsHeld(1-Team);
	const ARobotPawn* Me = Commander(Team);
	const ARobotPawn* Them = Commander(1 - Team);
	auto Centre = [](const ARobotPawn* R) { return R && !R->IsOut() && CentreM(R) < 36.f; };
	return Sides[Team].Kills < Sides[1 - Team].Kills || (Centre(Them) && !Centre(Me)) || MercsOut(1 - Team) > MercsOut(Team);
}

TOptional<int32> ARobotWar::MercGoal(int32 Team) const
{
	const FWarHangar& H = URobotDuelDataSubsystem::D(this).War.Hangar;
	if ((!HangarOpen() && T < H.OpensAt - 30.f) || MercsOut(Team) >= H.MaxAlive || !Offers.Num()) return TOptional<int32>();
	int32 J = 0;
	if (T >= H.OpensAt) { J = Offers.IndexOfByPredicate([](const FWarOffer& O) { return O.Tier != TEXT("basic"); }); if (J == INDEX_NONE) J = 0; }
	return FMath::RoundToInt(Offers[J].Price * (1.f + H.PriceGrowth * Sides[Team].Hired) / 10.f) * 10;
}

TOptional<int32> ARobotWar::PartnerGoal(int32 Team, bool bAny)
{
	const FWarHangar& H = URobotDuelDataSubsystem::D(this).War.Hangar;
	if (!HangarOpen() || MercsOut(Team) >= H.MaxAlive) return TOptional<int32>();
	const float Own = OwnPower(Commander(Team));
	TOptional<int32> C;
	for (FWarOffer& O : Offers)
	{
		const float Pw = OfferPower(O);
		if (!bAny && Pw < Own * 0.9f) continue;
		const int32 Cost = FMath::RoundToInt(O.Price * (1.f + H.PriceGrowth * Sides[Team].Hired) / 10.f) * 10;
		if (Pw < Own * 1.2f && Cost > Sides[Team].Credits) continue;
		if (!C.IsSet() || Cost < C.GetValue()) C = Cost;
	}
	return C;
}

TOptional<int32> ARobotWar::HireNowCost(int32 Team) const
{
	TOptional<int32> C;
	for (int32 j = 0; j < Offers.Num(); ++j) { const FWarQuote Q = MercQuote(Team, j); if (Q.bOk && (!C.IsSet() || Q.Cost < C.GetValue())) C = Q.Cost; }
	return C;
}

FWarQuote ARobotWar::MercQuote(int32 Team, int32 J) const
{
	const FWarHangar& H = URobotDuelDataSubsystem::D(this).War.Hangar;
	FWarQuote Q;
	if (HasFixedTeams()) { Q.Why = TEXT("Fixed team roster; robots respawn automatically"); return Q; }
	if (!Offers.IsValidIndex(J)) { Q.Why = TEXT("Gone"); return Q; }
	if (!HangarOpen()) { Q.Why = FString::Printf(TEXT("Opens at first blood or %s"), *MmSs(H.OpensAt)); return Q; }
	if (MercsOut(Team) >= H.MaxAlive) { Q.Why = FString::Printf(TEXT("%d robots out"), H.MaxAlive); return Q; }
	Q.Cost = FMath::RoundToInt(Offers[J].Price * (1.f + H.PriceGrowth * Sides[Team].Hired) / 10.f) * 10;
	if (Sides[Team].Credits < Q.Cost) { Q.Why = FString::Printf(TEXT("Need %d"), Q.Cost); Q.bShort = true; return Q; }
	Q.bOk = true;
	return Q;
}

// ------------------------------------------------------------------ salvage keys

bool ARobotWar::SalvageFits(const ARobotPawn* R, const FString& Key) const
{
	if (!R || EconomyIndex(R) == INDEX_NONE) return false;
	FString Kind, Id;
	if (!Key.Split(TEXT(":"), &Kind, &Id)) return false;
	if (Kind == TEXT("w")) { for (const TPair<FString, FString>& W : R->Loadout.Weapons) if (W.Value == Id) return true; return false; }
	return Kind == TEXT("arm") ? R->Loadout.Chassis == Id : R->Loadout.Legs == Id;
}

bool ARobotWar::LootFits(const ARobotPawn* R, const FWarLoot& Q) const
{
	for (const FString& K : Q.Keys) if (SalvageFits(R, K)) return true;
	return false;
}

int32 ARobotWar::SalvageLevel(const FWarSide& P, const FString& Key) const
{
	FString Kind, Id;
	Key.Split(TEXT(":"), &Kind, &Id);
	return Kind == TEXT("w") ? P.Wl.FindRef(Id) : P.Pmk.FindRef(Key);
}

int32 ARobotWar::SalvageCount(int32 Team, const FString& Key) const
{
	return Team >= 0 && Team < 2 ? Sides[Team].Salv.FindRef(Key) : 0;
}

FString ARobotWar::LootLabel(const FString& Key) const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	FString Kind, Id;
	Key.Split(TEXT(":"), &Kind, &Id);
	if (Kind == TEXT("w")) { const FWeaponDef* W = D.Weapons.Find(Id); return W ? W->Name : Id; }
	if (Kind == TEXT("arm")) { const FChassisDef* C = D.Chassis.Find(Id); return (C ? C->Name.Replace(TEXT(" frame"), TEXT("")) : Id) + TEXT(" arm"); }
	const FLegsDef* L = D.Legs.Find(Id);
	FString N = L ? L->Name : Id;
	if (N.EndsWith(TEXT("s"))) N.LeftChopInline(1);
	return N;
}

// ------------------------------------------------------------------ buying

void ARobotWar::Give(int32 Team, float N)
{
	if (Team < 0 || Team >= MaxEconomies) return;
	Economy(Team).Credits += N;
	Economy(Team).Earned += N;
}

FWarQuote ARobotWar::Buy(int32 Idx, const FWarItem& Item)
{
	if(Idx<0 || Idx>=MaxEconomies){FWarQuote Rejected;Rejected.Why=TEXT("No player slot");return Rejected;}
	if(Item.T==EWarItem::Fuse && Idx==LocalEconomyIndex())
	{
		// the codex wants to know which recipe the player asked for; it records nothing by itself
		const FRobotDuelData& Data=URobotDuelDataSubsystem::D(this);const FWarSide& Side=Economy(Idx);
		const FFusionRecipe* Pair=URobotDuelDataSubsystem::RecipeFor(Data,Side.Lo.Weapons.FindRef(TEXT("armL")),Side.Lo.Weapons.FindRef(TEXT("armR")));
		const int32 Asked=Item.Id.StartsWith(TEXT("f:")) && Item.Id.Mid(2).IsNumeric()?FCString::Atoi(*Item.Id.Mid(2)):Pair?int32(Pair-Data.Fusions.GetData()):INDEX_NONE;
		FRobotCodex::NoteRequest(this,Asked);
	}
	if(FRobotNet::IsClient(this)){FWarQuote Pending; if(Idx==LocalEconomyIndex())if(auto* PC=Cast<ARobotPlayerController>(GetWorld()->GetFirstPlayerController())){PC->ServerShop(uint8(Item.T),Item.Slot,Item.Id);Pending.Why=TEXT("Waiting for server");}return Pending;}
	const FWarQuote Q = Quote(Idx, Item);
	if (!Q.bOk) return Q;
	PurchaseNotice(Idx, (Item.T == EWarItem::Mk ? TEXT("Upgrade: ") : TEXT("Bought: ")) + ItemName(Item, Idx), Item.T==EWarItem::Fuse?Q.LevelId:Item.Id, Item.T == EWarItem::Module || Item.T == EWarItem::Mk);
	FWarSide& P = Economy(Idx);
	P.Credits -= Q.Cost;
	P.Lo = Q.Lo;
	P.Mk = Q.Mk;
	if (Q.Level >= 0) P.Wl.Add(Q.LevelId, Q.Level);
	SwapRobot(Idx, false, Q.bFix);
	return Q;
}

void ARobotWar::PurchaseNotice(int32 Idx, const FString& Text, const FString& IconId, bool bModule)
{
	FRobotDiagnostics::Event(this,TEXT("purchase"),FString::Printf(TEXT("slot=%d %s"),Idx,*Text));
	FWarPurchaseNotice N;N.Text=Text;N.IconId=IconId;N.bModule=bModule;N.AtReal=GetWorld()->GetRealTimeSeconds();
	auto& Notices=Economy(Idx).Purchases;
	Notices.Add(MoveTemp(N));
	if(Notices.Num()>8)Notices.RemoveAt(0,Notices.Num()-8);
}

void ARobotWar::ApplySalvage(ARobotPawn* R)
{
	if (!R || R->Team < 0 || R->Team > 1) return;
	const FSalvageRules& S = URobotDuelDataSubsystem::D(this).War.Salvage;
	const int32 Idx = EconomyIndex(R);
	if (Idx == INDEX_NONE) return;
	const FWarSide& P = Economy(Idx);
	for (TPair<FName, FRobotPart>& KV : R->Parts)
	{
		FRobotPart& Pt = KV.Value;
		const FString Key = Pt.Kind == ERobotPartKind::Arm ? TEXT("arm:") + R->Loadout.Chassis : Pt.Kind == ERobotPartKind::Leg ? TEXT("leg:") + R->Loadout.Legs : FString();
		const int32 L = Key.IsEmpty() ? 0 : P.Pmk.FindRef(Key);
		if (!L) continue;
		Pt.MaxHp *= 1.f + S.PartHp * L;
		Pt.Hp = Pt.MaxHp;
		Pt.Armor += S.PartArmor * L;
	}
}

void ARobotWar::Retire(ARobotPawn* Old, bool bWreck)
{
	if (!Old) return;
	Old->Input=FRobotInput();Old->AimTarget=FRobotAimTarget();
	if (AController* C = Old->GetController()) C->UnPossess();
	if (bWreck) { Old->SetLifeSpan(10.f); Wrecks.Add(Old); Wrecks.RemoveAll([](const TObjectPtr<ARobotPawn>& P) { return !IsValid(P); }); } // the wreck smoulders for a while
	else Old->Destroy();
}

ARobotPawn* ARobotWar::SwapRobot(int32 Idx, bool bRespawn, bool bFresh)
{
	ARobotPawn* Old = Commander(Idx);
	if (!Old || !GM) return Old;
	FRobotDiagnostics::Event(this,bRespawn?TEXT("respawn_begin"):TEXT("refit_begin"),FString::Printf(TEXT("slot=%d robot=%s"),Idx,*Old->RobotName));
	const int32 Team = Old->Team;
    ARobotPawn* Other = Commander(1 - Team);
    const FVector2D Off = WingOffset(Idx, Team);
    const FVector2D XY = bRespawn ? Bases[Team] + Off : V2(Old->GetActorLocation());
    const float Yaw = bRespawn ? BaseYaw[Team] : Old->HullYaw;
	AController* Ctl = Old->GetController();
	const FRotator PreviousView=Ctl?Ctl->GetControlRotation():FRotator::ZeroRotator;
	ARobotPawn* R = SpawnPawn(Team, Economy(Idx).Lo, StateFn(Idx), Old->RobotName, XY, Yaw);
	if (!R) return Old;
	GM->Robots[Idx] = R;
	R->bSafe = UsesTeamCourtyards() ? IsShopProtected(R) : !bRespawn && Old->bSafe;
	if(bRespawn){Economy(Idx).SpawnBoostUntil=T+5.f;Economy(Idx).SpawnGraceUntil=T+1.f;}
	ApplySalvage(R);
	for (const TPair<FString, int32>& Pk : Economy(Idx).Perks) R->AddPerk(Pk.Key, Pk.Value); // perk modules stay for the whole war
	if (!bRespawn)
	{
		// Salvage MK upgrades also rebuild this actor during movement. Keep the
		// foot position (including airborne height), momentum and held controls.
		FVector Location=Old->GetActorLocation();Location.Z+=(R->HalfHeightM-Old->HalfHeightM)*RD_M;
		R->SetActorLocation(Location);R->Vel=Old->Vel;R->Input=Old->Input;
		if(auto* NewModules=URobotModuleComponent::Of(R))NewModules->CopyDroneStateFrom(URobotModuleComponent::Of(Old));
		// a purchase: same place, same damage (destroyed parts come back at 10%), lost plates stay lost
		R->TorsoYaw = Old->TorsoYaw; R->Pitch = Old->Pitch;
		R->Heat = Old->Heat; R->bOverheated = Old->bOverheated; R->SuperCd = Old->SuperCd;
		if (R->SuperId == Old->SuperId) { R->SuperCharges = Old->SuperCharges; R->SuperCredit = Old->SuperCredit; }
		if (bFresh) R->PilotHp = R->PilotMax;
		else
		{
			R->PilotHp = FMath::Min(Old->PilotHp, R->PilotMax);
			TArray<FName> Keys; R->Parts.GetKeys(Keys);
			for (const FName& K : Keys)
			{
				const FRobotPart* O = Old->Parts.Find(K);
				FRobotPart& Pt = R->Parts.FindChecked(K);
				if (!O) continue;
				if (!Pt.Slot.IsEmpty())
				{
					const FString* A = Old->Loadout.Weapons.Find(Pt.Slot);
					const FString* B = R->Loadout.Weapons.Find(Pt.Slot);
					if (!A || !B || *A != *B) continue; // a new gun comes fresh
				}
				Pt.Hp = Pt.MaxHp * (O->bDestroyed ? 0.1f : O->Hp / FMath::Max(1.f, O->MaxHp));
				R->TintPart(K);
			}
			if (R->Tiles.Num() == Old->Tiles.Num())
				for (int32 j = 0; j < R->Tiles.Num(); ++j)
				{
					const FArmorTile& O = Old->Tiles[j];
					FArmorTile& Tl = R->Tiles[j];
					if (!O.bAlive)
					{
						Tl.bAlive = false; Tl.Hp = 0.f;
						if (Tl.Mesh) { Tl.Mesh->SetVisibility(false); Tl.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
						continue;
					}
					Tl.Hp = Tl.MaxHp * O.Hp / FMath::Max(1.f, O.MaxHp);
					R->SetTileStage(j);
				}
		}
	}
	R->InheritTallies(*Old); R->SetNetPilot(Old->NetSpawn.Pilot); R->RefreshNetLoadout();
    if (Idx >= 2)
    {
        Mercs.Remove(Old); Mercs.Add(R);
        if(const int32* Price=MercPrice.Find(Old)){const int32 Value=*Price;MercPrice.Remove(Old);MercPrice.Add(R,Value);}
    }
    R->Enemy = Other;
    if (Other && Other->Enemy == Old) Other->Enemy = R;
	Retire(Old, bRespawn);
	if (Ctl)
	{
		Ctl->Possess(R);
		if(bRespawn)if(auto* PC=Cast<ARobotPlayerController>(Ctl))PC->ClientResetPilotInput();
		if(!bRespawn)Ctl->SetControlRotation(PreviousView);
		if(auto* PC=Cast<APlayerController>(Ctl);PC && !PC->IsLocalController())PC->ClientSetRotation(bRespawn?FRotator(-12.f,FMath::RadiansToDegrees(R->TorsoYaw),0.f):PreviousView,true);
		if (ARobotWarAI* AI = Cast<ARobotWarAI>(Ctl)) AI->Setup(Other, AI->Level);
	}
	for (ARobotWarAI* P : Pilots) if (P && P->Target.Get() == Old) P->Aim(R);
	FRobotDiagnostics::Event(this,bRespawn?TEXT("respawn_end"):TEXT("refit_end"),FString::Printf(TEXT("slot=%d robot=%s"),Idx,*R->RobotName));
	return R;
}

// ------------------------------------------------------------------ hangar

void ARobotWar::GenOffers()
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FWarDef& W = D.War;
	const FWarHangar& H = W.Hangar;
	Offers.Reset();
	TArray<FString> Names = H.Names; Shuffle(Names);
	const TArray<FString> Arms = { TEXT("mg"), TEXT("autocannon"), TEXT("minigun"), TEXT("laser"), TEXT("cwLaser"), TEXT("scatter"), TEXT("flamer"), TEXT("arc"), TEXT("needler"), TEXT("grenade"), TEXT("hmg") };
	const TArray<FString> Shoulders = { TEXT("rockets"), TEXT("railgun"), TEXT("mortar"), TEXT("grenade"), TEXT("atgm") };
	TArray<FString> Mods;
	for (const TPair<FString, int32>& M : W.Prices.Modules) if (Works(D, M.Key)) Mods.Add(M.Key);
	const TArray<FString> Basic = { TEXT("scout"), TEXT("brawler"), TEXT("raider"), TEXT("specter"), TEXT("hornet"), TEXT("panther"), TEXT("corvid") };
	const TArray<FString> Mid = { TEXT("scout"), TEXT("brawler"), TEXT("raider"), TEXT("specter"), TEXT("hornet"), TEXT("warden"), TEXT("panther"), TEXT("corvid"), TEXT("heron") };
	const TArray<FString> Heavy = { TEXT("brawler"), TEXT("warden"), TEXT("juggernaut"), TEXT("juggernaut"), TEXT("titan"), TEXT("anvil"), TEXT("heron") };
	const TArray<FString> LegsAny = { TEXT("walker"), TEXT("walker"), TEXT("tracks"), TEXT("hover"), TEXT("strider") };
	TArray<FString> Plan = { TEXT("basic"), TEXT("basic"), TEXT("mid"), TEXT("mid"), TEXT("mid"), TEXT("mid"), TEXT("heavy"), TEXT("heavy"), TEXT("heavy"), TEXT("heavy") };
	Plan.SetNum(FMath::Min(Plan.Num(), H.Offers));
	for (const FString& Tier : Plan)
	{
		for (int32 n = 0; n < 40; ++n)
		{
			const FString Chassis = Pick(Tier == TEXT("basic") ? Basic : Tier == TEXT("mid") ? Mid : Heavy);
			const FChassisDef* Ch = D.Chassis.Find(Chassis);
			if (!Ch) continue;
			FRobotLoadout Lo;
			Lo.Chassis = Chassis;
			Lo.Legs = Chassis == TEXT("panther") ? FString(TEXT("paws")) : Pick(LegsAny);
			Lo.Reactor = (Chassis == TEXT("juggernaut") || Chassis == TEXT("titan") || Chassis == TEXT("warden") || Chassis == TEXT("anvil")) ? TEXT("heavy") : TEXT("standard");
			Lo.Armor = Tier == TEXT("basic") ? (FMath::RandBool() ? TEXT("none") : TEXT("light")) : Tier == TEXT("mid") ? Pick(TArray<FString>{ TEXT("light"), TEXT("composite"), TEXT("sloped") }) : Pick(TArray<FString>{ TEXT("composite"), TEXT("sloped"), TEXT("heavy") });
			if (!D.Legs.Contains(Lo.Legs) || !D.Armor.Contains(Lo.Armor) || !D.Reactors.Contains(Lo.Reactor)) continue;
			if (Tier == TEXT("basic")) Lo.Weapons.Add(TEXT("armL"), FMath::FRand() < 0.6f ? TEXT("basicMg") : TEXT("mg"));
			else
			{
				Lo.Weapons.Add(TEXT("armL"), Pick(Arms));
				Lo.Weapons.Add(TEXT("armR"), Pick(Arms));
				if (Tier == TEXT("heavy")) for (const FString& Sl : Ch->Slots) if (Sl.StartsWith(TEXT("shoulder"))) Lo.Weapons.Add(Sl, Pick(Shoulders));
			}
			const int32 Nm = Tier == TEXT("basic") ? 0 : Tier == TEXT("mid") ? (FMath::RandBool() ? 1 : 0) : FMath::Min(Ch->Sockets, 1 + FMath::RandRange(0, 1));
			TArray<FString> M = Mods; Shuffle(M);
			M.SetNum(FMath::Min(M.Num(), FMath::Min(Nm, Ch->Sockets)));
			Lo.Modules = M;
			if (URobotDuelDataSubsystem::ComputeStats(D, Lo, Common()).bOverloaded) continue;
			float Gear = 0.f;
			for (const TPair<FString, FString>& Wp : Lo.Weapons) { const int32* P = W.Prices.Weapons.Find(Wp.Value); Gear += P ? *P : 100; }
			for (const FString& Id : Lo.Modules) Gear += W.Prices.Modules.FindRef(Id);
			FWarOffer O;
			O.Name = Names.Num() ? Names.Pop() : FString(TEXT("Drifter"));
			O.Tier = Tier;
			O.Lo = Lo;
			O.Price = FMath::RoundToInt((H.Frame.FindRef(Chassis) + H.Armor.FindRef(Lo.Armor) + Gear * H.GearShare) / 50.f) * 50;
			OfferPower(O);
			Offers.Add(O);
			break;
		}
	}
	Offers.Sort([](const FWarOffer& A, const FWarOffer& B) { return A.Price < B.Price; });
}

FWarQuote ARobotWar::Hire(int32 Team, int32 J)
{
	const FWarQuote Q = MercQuote(Team, J);
	if (!Q.bOk) return Q;
	FWarSide& P = Sides[Team];
	const FWarOffer& O = Offers[J];
	const int32 K = MercsOut(Team);
	P.Credits -= Q.Cost;
	P.Hired++;
	const FString Side = bWatch ? (Team ? TEXT("Red ") : TEXT("Blue ")) : Team ? TEXT("Enemy ") : TEXT("Your ");
	const FVector2D Off = ARobotArena::ToUE(K ? 5.f : -5.f, Team ? -4.f : 4.f);
	ARobotPawn* R = SpawnPawn(Team, O.Lo, Common(), Side + O.Name, Bases[Team] + Off, BaseYaw[Team]);
	if (!R) return Q;
	// A hired robot owns its future income and purchases, just like a 3v3 starter.
	int32 Idx=2+Team;
	while(Idx<6 && GM->Robots.IsValidIndex(Idx) && IsValid(GM->Robots[Idx]))Idx+=2;
	if(Idx>=6){R->Destroy();P.Credits+=Q.Cost;--P.Hired;return Q;}
	GM->Robots.SetNum(FMath::Max(GM->Robots.Num(),Idx+1));
	GM->Robots[Idx]=R;
	Economy(Idx)=FRobotOpeningLoadout::NewParticipant(URobotDuelDataSubsystem::D(this),O.Lo,P.Skill,ERobotWarEntry::Hired);
	Economy(Idx).SpawnBoostUntil=T+5.f;Economy(Idx).SpawnGraceUntil=T+1.f;
	Mercs.Add(R);
	MercPrice.Add(R, O.Price);
	ARobotPawn* Foe = Commander(1 - Team);
	R->Enemy = Foe;
	MakePilot(R, Foe, Sides[Team].Skill, Team, false);
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
	{
		const FString Hired = Team == 0 && !bWatch
			? FRobotLocale::Source(TEXT("You hired %s (%d credits)"), *O.Name, Q.Cost)
			: Team
				? FRobotLocale::Source(TEXT("Red side hired %s (%d credits)"), *O.Name, Q.Cost)
				: FRobotLocale::Source(TEXT("Blue side hired %s (%d credits)"), *O.Name, Q.Cost);
		C->Log(Hired, R->TeamColor, Team, true);
	}
	return Q;
}

void ARobotWar::AiHire(int32 Team)
{
	ARobotPawn* Me = Commander(Team);
	if (HasFixedTeams() || !HangarOpen() || bOver || !Me || !(Me->IsOut() || AtBase(Me))) return;
	const bool bBehind = Behind(Team);
	const float Own = OwnPower(Me);
	const bool bRich = !NextBuy(Team) || Sides[Team].Credits > 2500.f;
	int32 Best = INDEX_NONE; float Bp = 0.f;
	for (int32 j = 0; j < Offers.Num(); ++j)
	{
		const FWarQuote Q = MercQuote(Team, j);
		if (!Q.bOk) continue;
		const float Pw = OfferPower(Offers[j]);
		if (!bBehind && !bRich && Pw < Own * 0.9f) continue;
		if (Pw > Bp) { Bp = Pw; Best = j; }
	}
	if (Best != INDEX_NONE) Hire(Team, Best);
}

// ------------------------------------------------------------------ the AI's shopping

void ARobotWar::MakePlan(int32 Idx)
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	FWarSide& P = Economy(Idx);
	P.bPlanMade = true;
	P.Plan.Reset();
	const FChassisDef* Ch = D.Chassis.Find(P.Lo.Chassis);
	if (!Ch) return;
	TArray<FString> Arm = { TEXT("autocannon"), TEXT("minigun"), TEXT("laser"), TEXT("cwLaser"), TEXT("scatter"), TEXT("mg"), TEXT("flamer"), TEXT("needler"), TEXT("grenade"), TEXT("hmg") };
	TArray<FString> Sho = { TEXT("rockets"), TEXT("railgun"), TEXT("mortar"), TEXT("arc"), TEXT("grenade"), TEXT("atgm") };
	TArray<FString> Mods = { TEXT("apRounds"), TEXT("incendiary"), TEXT("guidance"), TEXT("coolant"), TEXT("deflector"), TEXT("reactiveArmor") };
	Mods.RemoveAll([&](const FString& M) { return !Works(D, M) || !D.War.Prices.Modules.Contains(M); });
	Shuffle(Arm); Shuffle(Sho); Shuffle(Mods);
	Mods.SetNum(FMath::Min(Mods.Num(), Ch->Sockets));
	// Plan every intermediate purchase with the real quote rules. In particular, the
	// catalyst must fit BEFORE fusion frees a hand; a final gun fitting is not enough.
	const TMap<FString, int32>& Pw = D.War.Prices.Weapons;
	struct FPath { FWarSide Buyer; TArray<FWarItem> Items; int32 Cost = 0, Tier = 0; FString Result; };
	auto Stage = [&](FPath& Path, const FWarItem& It) -> bool
	{
		// An ingredient already fitted in the right mount costs nothing and is kept.
		if (It.T == EWarItem::Weapon && Path.Buyer.Lo.Weapons.FindRef(It.Slot) == It.Id) return true;
		const FWarQuote Q = QuoteFor(Idx, It, Path.Buyer);
		if (!Q.bOk) return false;
		Path.Cost += Q.Cost; Path.Items.Add(It);
		Path.Buyer.Lo = Q.Lo; Path.Buyer.Mk = Q.Mk;
		if (Q.Level >= 0) Path.Buyer.Wl.Add(Q.LevelId, Q.Level);
		return true;
	};
	FPath Start; Start.Buyer = P; Start.Buyer.Credits = 1000000.f;
	TArray<FPath> Paths;
	TFunction<void(const FPath&, const FString&, const FString&)> Climb;
	Climb = [&](const FPath& Path, const FString& Main, const FString& Slot)
	{
		const FWeaponDef* Def = D.Weapons.Find(Main);
		if (!Def || Def->FuseTier < 1) return;
		FPath Here = Path; Here.Tier = Def->FuseTier; Here.Result = Main; Paths.Add(Here);
		if (Def->FuseTier >= 3) return;
		for (const FFusionRecipe& F : D.Fusions)
		{
			const FString* Other = F.A == Main ? &F.B : F.B == Main ? &F.A : nullptr;
			const FWeaponDef* Result = D.Weapons.Find(F.Result);
			if (!Other || !Pw.Contains(*Other) || !Result || Result->FuseTier <= Def->FuseTier) continue;
			FPath Next = Path;
			if (Stage(Next, FWarItem::Gun(Slot == TEXT("armR") ? TEXT("armL") : TEXT("armR"), *Other)) && Stage(Next, FWarItem::Fuse()))
				Climb(Next, F.Result, TEXT("armR"));
		}
	};
	bool HasFusion = false;
	for (const FString& Slot : { FString(TEXT("armL")), FString(TEXT("armR")) })
	{
		const FString Main = P.Lo.Weapons.FindRef(Slot);
		if (const FWeaponDef* Def = D.Weapons.Find(Main)) if (Def->FuseTier > 0) { HasFusion = true; Climb(Start, Main, Slot); }
	}
	// Resume an existing fusion instead of selling it to restart a random build.
	if (!HasFusion) for (const FFusionRecipe& F : D.Fusions) if (Pw.Contains(F.A) && Pw.Contains(F.B))
		for (int32 Order = 0; Order < 2; ++Order)
		{
			FPath Seed = Start;
			if (Stage(Seed, FWarItem::Gun(TEXT("armL"), Order ? F.B : F.A)) && Stage(Seed, FWarItem::Gun(TEXT("armR"), Order ? F.A : F.B)) && Stage(Seed, FWarItem::Fuse()))
				Climb(Seed, F.Result, TEXT("armR"));
		}
	TArray<FWarItem> Core;
	if (Paths.Num())
	{
		int32 BestTier = 0;
		for (const FPath& Path : Paths) BestTier = FMath::Max(BestTier, Path.Tier);
		TArray<FString> Results;
		for (const FPath& Path : Paths) if (Path.Tier == BestTier) Results.AddUnique(Path.Result);
		// Choose a weapon family once, then use its cheapest legal route. Keep variety
		// between pilots without random coin flips abandoning fusion II or III.
		const FString Result = Pick(Results);
		const FPath* Best = nullptr;
		for (const FPath& Path : Paths) if (Path.Tier == BestTier && Path.Result == Result && (!Best || Path.Cost < Best->Cost)) Best = &Path;
		Core = Best->Items;
	}
	FPath Planned = Start;
	for (int32 i = 0; i < Core.Num(); ++i)
	{
		Stage(Planned, Core[i]);
		// One early support module is useful, but only if EVERY remaining ingredient
		// and fusion still fits. Optional gear must never consume reserved payload.
		if (Core[i].T == EWarItem::Fuse && D.Weapons.FindChecked(Planned.Buyer.Lo.Weapons.FindRef(TEXT("armR"))).FuseTier == 1)
			for (const FString& M : Mods)
			{
				FPath Trial = Planned;
				bool Fits = Stage(Trial, FWarItem::Mod(M));
				for (int32 j = i + 1; Fits && j < Core.Num(); ++j) Fits = Stage(Trial, Core[j]);
				if (Fits) { Stage(Planned, FWarItem::Mod(M)); break; }
			}
	}
	// Finish the build after its main fusion. Tight frames keep the strongest
	// feasible chain and omit optional equipment rather than exceeding capacity.
	for (const FString& Slot : { FString(TEXT("armR")), FString(TEXT("armL")) }) if (Planned.Buyer.Lo.Weapons.FindRef(Slot).IsEmpty() || Planned.Buyer.Lo.Weapons.FindRef(Slot) == TEXT("basicMg"))
		for (const FString& Id : Arm) if (Stage(Planned, FWarItem::Gun(Slot, Id))) break;
	int32 S = 0;
	for (const FString& Slot : Ch->Slots) if (Slot.StartsWith(TEXT("shoulder")) && Planned.Buyer.Lo.Weapons.FindRef(Slot).IsEmpty())
		for (int32 j = 0; j < Sho.Num(); ++j) if (Stage(Planned, FWarItem::Gun(Slot, Sho[(S + j) % Sho.Num()]))) { ++S; break; }
	for (const FString& M : Mods) Stage(Planned, FWarItem::Mod(M));
	const TArray<FString> FittedMods = Planned.Buyer.Lo.Modules;
	for (int32 k = 0; k < 2; ++k) for (const FString& M : FittedMods) Stage(Planned, FWarItem::MkUp(M));
	P.Plan = MoveTemp(Planned.Items);
}

const FWarItem* ARobotWar::NextBuy(int32 Idx, int32* OutCost)
{
	FWarSide& P = Economy(Idx);
	if (!P.bPlanMade) MakePlan(Idx);
	bool Replanned = false;
	while (P.Plan.Num())
	{
		const FWarQuote Q = Quote(Idx, P.Plan[0]);
		if (Q.bOk || Q.bShort)
		{
			if (OutCost)
			{
				*OutCost = Q.Cost;
				// Save for the ingredient AND its immediately following fusion service,
				// rather than making a shop trip that leaves two unfused guns equipped.
				if (P.Plan[0].T == EWarItem::Weapon && P.Plan.IsValidIndex(1) && P.Plan[1].T == EWarItem::Fuse)
				{
					FWarSide After = P; After.Lo = Q.Lo; After.Mk = Q.Mk; After.Credits = 1000000.f;
					const FWarQuote Fusion = QuoteFor(Idx, P.Plan[1], After);
					if (Fusion.bOk) *OutCost += Fusion.Cost;
				}
			}
			return &P.Plan[0];
		}
		// Loot, perks or a player's earlier purchases can invalidate a saved chain.
		// Rebuild from the current hands once; never silently throw away the fusion.
		if (!Replanned && (P.Plan[0].T == EWarItem::Fuse || Q.Why == TEXT("Too heavy"))) { MakePlan(Idx); Replanned = true; continue; }
		P.Plan.RemoveAt(0);
	}
	return nullptr;
}

int32 ARobotWar::AiShop(int32 Idx)
{
	FWarSide& P = Economy(Idx);
	ARobotPawn* R = Commander(Idx);
	if (!CanUseArmory(R)) return 0;
	int32 Bought = 0; bool bFresh = false;
	TArray<FString> Names;
	const float Core = R->Torso().Hp / R->Torso().MaxHp;
	if (Core < 0.85f || RepairCost(R) > 120)
	{
		const FWarQuote Q = Quote(Idx, FWarItem::Fix());
		if (Q.bOk) { P.Credits -= Q.Cost; bFresh = true; ++Bought; Names.Add(TEXT("repairs")); PurchaseNotice(Idx,TEXT("Full repair")); }
	}
	for (int32 n = 0; n < 12; ++n)
	{
		const FWarItem* Nx = NextBuy(Idx);
		if (!Nx) break;
		const FWarItem It = *Nx;
		const FWarQuote Q = Quote(Idx, It);
		if (!Q.bOk) break;
		Names.Add(ItemName(It, Idx));
		PurchaseNotice(Idx,(It.T==EWarItem::Mk?TEXT("Upgrade: "):TEXT("Bought: "))+Names.Last(),It.Id,It.T==EWarItem::Module || It.T==EWarItem::Mk);
		P.Credits -= Q.Cost; P.Lo = Q.Lo; P.Mk = Q.Mk;
		if (Q.Level >= 0) P.Wl.Add(Q.LevelId, Q.Level);
		P.Plan.RemoveAt(0);
		++Bought;
	}
	P.ShopCd = T + 12.f;
	if (Bought)
	{
		const FString Name = R->RobotName;
		const FLinearColor Col = R->TeamColor;
		SwapRobot(Idx, false, bFresh);
		if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this)) C->Log(FString::Printf(TEXT("%s bought %s"), *Name, *FString::Join(Names, TEXT(", "))), Col, R->Team, true);
	}
	return Bought;
}

// ------------------------------------------------------------------ the player's shop

FString ARobotWar::ToggleShop()
{
	if (bShopOpen) { bShopOpen = false; return FString(); }
	ARobotPawn* R = Commander(LocalEconomyIndex());
	if (bWatch || bOver || !R || !GM) return FString();
	if (OpeningPurchasePhase() && CanUseArmory(R)) { bShopOpen = true; bHangar = false; return FString(); }
	if (GM->State != ERobotMatchState::Fight) return FString();
	if (UsesTeamCourtyards() && R->IsShopSafe()) { bShopOpen = true; bHangar = false; return FString(); }
	if (R->IsOut() || AtBase(R)) { bShopOpen = true; bHangar = true; return FString(); }
	if (!R->IsShopSafe())
	{
		float D = 0.f; NearestShop(R, D);
		return UsesTeamCourtyards() ? FRobotLocale::Source(TEXT("Your service yard is %d m away"), FMath::RoundToInt(D))
			: FRobotLocale::Source(TEXT("Shops are under the blue domes (nearest %d m)"), FMath::RoundToInt(D));
	}
	bShopOpen = true; bHangar = false;
	return FString();
}

FString ARobotWar::PlayerHint() const
{
	const ARobotPawn* A = Commander(LocalEconomyIndex());
	if (bWatch || !A || bOver) return FString();
	const FWarHangar& H = URobotDuelDataSubsystem::D(this).War.Hangar;
	if (A->IsOut())
	{
		const int32 Sec = FMath::Max(0, FMath::CeilToInt(Economy(LocalEconomyIndex()).RespawnAt - T));
		return HangarOpen() ? FRobotLocale::Source(TEXT("Respawning at your base in %d s   %s: hire robots"), Sec,*RobotControlHints::Key(ERobotAimBinding::Shop)) : FRobotLocale::Source(TEXT("Respawning at your base in %d s"), Sec);
	}
	if (bShopOpen) return FString();
	if (UsesTeamCourtyards() && A->IsShopSafe()) return FRobotLocale::Source(TEXT("Service yard: weapons locked, protection active   %s: shop"),*RobotControlHints::Key(ERobotAimBinding::Shop));
	if (AtBase(A)) return HangarOpen() ? FRobotLocale::Source(TEXT("Base: free repairs here   %s: hire robots"),*RobotControlHints::Key(ERobotAimBinding::Shop)) : FRobotLocale::Source(TEXT("Base: free repairs here. The hangar opens at first blood or %s"), *MmSs(H.OpensAt));
	if (A->IsShopSafe()) return UsesTeamCourtyards() ? FRobotLocale::Source(TEXT("Service yard: weapons locked, protection active   %s: shop"),*RobotControlHints::Key(ERobotAimBinding::Shop)) : FRobotLocale::Source(TEXT("Inside the shop dome nobody can shoot or be hurt   %s: shop"),*RobotControlHints::Key(ERobotAimBinding::Shop));
	float D = 0.f; NearestShop(A, D);
	return D < 30.f ? FRobotLocale::Source(TEXT("Shop %d m"), FMath::RoundToInt(D)) : FString();
}

// ------------------------------------------------------------------ markers (loot, scrap, drops)

void ARobotWar::AddToMarker(FWarMarker& M, UStaticMesh* Mesh, const FVector& Base, const FVector& Off, const FVector& ScaleM, const FRotator& Rot, bool bGlow, const FLinearColor& Col, float Bright)
{
	if (!Mesh) return;
	UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(this);
	C->SetStaticMesh(Mesh);
	C->SetMobility(EComponentMobility::Movable);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCastShadow(!bGlow);
	C->SetupAttachment(Root);
	C->RegisterComponent();
	C->SetWorldLocationAndRotation(Base + Off, Rot);
	C->SetWorldScale3D(ScaleM);
	if (bGlow && FRobotArt::HasArt())
	{
		C->SetMaterial(0, FRobotArt::FxAdd(this));
		C->SetCustomPrimitiveDataVector4(0, FVector4(Col.R * Bright, Col.G * Bright, Col.B * Bright, 1.f));
	}
	else if (bGlow) C->SetMaterial(0, FRobotShapes::Tinted(this, Col));
	else C->SetMaterial(0, FRobotArt::Surface(this, FRobotSurface(Col, 0.45f, 0.55f)));
	M.Comps.Add(C);
	M.Off.Add(Off);
	M.bGlow.Add(bGlow);
	M.Color = Col;
}

void ARobotWar::MoveMarker(FWarMarker& M, const FVector& Base, float Spin)
{
	for (int32 i = 0; i < M.Comps.Num(); ++i)
		if (UStaticMeshComponent* C = M.Comps[i].Get())
		{
			C->SetWorldLocation(Base + M.Off[i]);
			if (Spin != 0.f) C->AddWorldRotation(FRotator(0.f, Spin, 0.f));
		}
}

void ARobotWar::GlowMarker(FWarMarker& M, float Bright, float Alpha)
{
	if (!FRobotArt::HasArt()) return;
	for (int32 i = 0; i < M.Comps.Num(); ++i)
		if (M.bGlow[i]) if (UStaticMeshComponent* C = M.Comps[i].Get())
			C->SetCustomPrimitiveDataVector4(0, FVector4(M.Color.R * Bright, M.Color.G * Bright, M.Color.B * Bright, Alpha));
}

void ARobotWar::FreeMarker(FWarMarker& M)
{
	for (TWeakObjectPtr<UStaticMeshComponent>& C : M.Comps) if (C.IsValid()) C->DestroyComponent();
	M.Comps.Reset(); M.Off.Reset(); M.bGlow.Reset();
}

FWarMarker ARobotWar::MakeLootMarker(const FVector& Pos, const FLinearColor& Col, bool bScrap)
{
	FWarMarker M;
	if (bScrap)
	{
		// a small pile of scrap
		const FLinearColor Cs[] = { FLinearColor(0.36f, 0.29f, 0.23f), FLinearColor(0.17f, 0.19f, 0.2f), FLinearColor(0.49f, 0.52f, 0.55f) };
		for (int32 i = 0; i < 5; ++i)
			AddToMarker(M, FRobotShapes::Cube(), Pos, FVector(FMath::FRandRange(-50.f, 50.f), FMath::FRandRange(-50.f, 50.f), 12.f + i * 7.f),
				FVector(FMath::FRandRange(0.3f, 0.9f), FMath::FRandRange(0.3f, 0.8f), FMath::FRandRange(0.12f, 0.35f)),
				FRotator(FMath::FRandRange(-20.f, 20.f), FMath::FRandRange(0.f, 180.f), FMath::FRandRange(-20.f, 20.f)), false, Cs[i % 3]);
	}
	AddToMarker(M, FRobotShapes::Cylinder(), Pos, FVector(0, 0, 160.f), FVector(0.35f, 0.35f, 3.2f), FRotator::ZeroRotator, true, Col, 2.f);
	AddToMarker(M, FRobotShapes::Cube(), Pos, FVector(0, 0, 220.f), FVector(0.32f), FRotator(45.f, 0.f, 45.f), true, Col, 6.f);
	M.Color = Col;
	return M;
}

FWarMarker ARobotWar::MakeDropMarker(const FVector& Pos)
{
	FWarMarker M;
	const FLinearColor Crate(0.79f, 0.58f, 0.16f), Band(0.11f, 0.12f, 0.13f), Cloth(0.91f, 0.89f, 0.82f), Lamp(1.f, 0.88f, 0.54f);
	AddToMarker(M, FRobotShapes::Cube(), Pos, FVector(0, 0, 55.f), FVector(1.4f, 1.4f, 1.1f), FRotator::ZeroRotator, false, Crate);
	AddToMarker(M, FRobotShapes::Cube(), Pos, FVector(0, 0, 25.f), FVector(1.44f, 1.44f, 0.12f), FRotator::ZeroRotator, false, Band);
	AddToMarker(M, FRobotShapes::Cube(), Pos, FVector(0, 0, 85.f), FVector(1.44f, 1.44f, 0.12f), FRotator::ZeroRotator, false, Band);
	AddToMarker(M, FRobotShapes::Sphere(), Pos, FVector(0, 0, 500.f), FVector(4.f, 4.f, 1.8f), FRotator::ZeroRotator, false, Cloth); // parachute (index 3)
	AddToMarker(M, FRobotShapes::Cube(), Pos, FVector(0, 0, 116.f), FVector(0.5f, 0.5f, 0.12f), FRotator::ZeroRotator, true, Lamp, 5.f);
	AddToMarker(M, FRobotShapes::Cylinder(), Pos, FVector(0, 0, 3500.f), FVector(0.7f, 0.7f, 70.f), FRotator::ZeroRotator, true, FLinearColor(1.f, 0.83f, 0.42f), 0.6f); // light beam
	M.Color = Lamp;
	return M;
}

bool ARobotWar::Blocked(const FVector2D& P, float PadCm) const
{
	ARobotArena* A = ARobotArena::Find(this);
	if (!A) return false;
	for (const FArenaBlock& B : A->Blocks)
	{
		if (B.bRingWall || FMath::Max(B.Half.X, B.Half.Y) > 1000.f) continue;
		if (FVector2D::Distance(B.C, P) < FMath::Max(B.Half.X, B.Half.Y) + PadCm) return true;
	}
	return false;
}

// ------------------------------------------------------------------ supply drops

void ARobotWar::SpawnDrop()
{
	const FWarDrop& D = URobotDuelDataSubsystem::D(this).War.Drop;
	FVector2D P = FVector2D::ZeroVector;
	for (int32 n = 0; n < 12; ++n)
	{
		const float A = FMath::FRand() * 2.f * PI, R = 6.f + FMath::Sqrt(FMath::FRand()) * (D.Radius - 6.f);
		P = ARobotArena::ToUE(FMath::Sin(A) * R, FMath::Cos(A) * R);
		if (!Blocked(P, 250.f)) break;
	}
	FWarDropCrate Q;
	Q.P = P;
	Q.Value = D.Credits;
	Q.M = MakeDropMarker(FVector(P.X, P.Y, 4200.f));
	Drops.Add(Q);
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this)) C->Log(TEXT("Supply drop incoming"), Gold);
}

void ARobotWar::TickDrops(float Dt)
{
	const FWarDrop& D = URobotDuelDataSubsystem::D(this).War.Drop;
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	const bool bFight = GM && GM->State == ERobotMatchState::Fight;
	for (int32 i = Drops.Num() - 1; i >= 0; --i)
	{
		FWarDropCrate& Q = Drops[i];
		Q.T += Dt;
		if (!Q.bLanded)
		{
			const float K = FMath::Min(1.f, Q.T / FMath::Max(0.1f, D.Fall));
			MoveMarker(Q.M, FVector(Q.P.X, Q.P.Y, 4200.f * (1.f - K)), Dt * 35.f);
			if (K >= 1.f)
			{
				Q.bLanded = true;
				if (Q.M.Comps.IsValidIndex(3) && Q.M.Comps[3].IsValid()) Q.M.Comps[3]->SetVisibility(false);
				for (int32 n = 0; n < 6; ++n) FRobotFx::Smoke(this, FVector(Q.P.X, Q.P.Y, 30.f) + FMath::VRand() * 60.f, 1.4f, 1.4f, 0.35f, FVector(0, 0, 0.6f));
			}
			continue;
		}
		GlowMarker(Q.M, 1.f + 0.35f * FMath::Sin(Q.T * 4.f), 1.f);
		if (!bFight || !C) continue;
		for (ARobotPawn* R : C->AllRobots())
		{
			if (R->IsOut() || DistM(R, Q.P) > D.Pickup) continue;
			Give(EconomyIndex(R) >= 0 ? EconomyIndex(R) : R->Team, Q.Value);
			const FVector P(Q.P.X, Q.P.Y, 200.f);
			C->FxSparks(P, Gold, 1.6f);
			C->Log(FString::Printf(TEXT("%s: supply drop"), *R->RobotName), R->TeamColor, R->Team, true);
			FreeMarker(Q.M);
			Drops.RemoveAt(i);
			break;
		}
	}
}

// ------------------------------------------------------------------ salvage

void ARobotWar::AddLoot(const TArray<FString>& Keys, const FVector& Pos, bool bField)
{
	if (!Keys.Num()) return;
	bool bWeapon = false;
	for (const FString& K : Keys) if (K.StartsWith(TEXT("w:"))) bWeapon = true;
	FWarLoot Q;
	Q.Keys = Keys;
	Q.Pos = Pos;
	Q.bField = bField;
	Q.M = MakeLootMarker(Pos, bWeapon ? FLinearColor(1.f, 0.7f, 0.28f) : FLinearColor(0.5f, 0.9f, 1.f), bField);
	Loot.Add(Q);
}

void ARobotWar::WatchDetached()
{
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!C) return;
	for (ARobotPawn* R : C->AllRobots())
	{
		TSet<FName>& Seen = SeenDetached.FindOrAdd(R);
		for (const TPair<FName, FRobotPart>& KV : R->Parts)
		{
			const FRobotPart& P = KV.Value;
			if (!P.bDetached || Seen.Contains(KV.Key)) continue;
			Seen.Add(KV.Key);
			TArray<FString> Keys;
			if (P.Kind == ERobotPartKind::Arm)
			{
				Keys.Add(TEXT("arm:") + R->Loadout.Chassis);
				if (const FString* W = R->Loadout.Weapons.Find(KV.Key.ToString())) Keys.Add(TEXT("w:") + *W);
			}
			else if (P.Kind == ERobotPartKind::Leg) Keys.Add(TEXT("leg:") + R->Loadout.Legs);
			else if (P.Kind == ERobotPartKind::Weapon) { if (const FString* W = R->Loadout.Weapons.Find(P.Slot)) Keys.Add(TEXT("w:") + *W); }
			if (!Keys.Num()) continue;
			// the piece lands beside the robot
			const FVector Side = (R->PartPos(KV.Key) - R->GetActorLocation()).GetSafeNormal2D();
			FVector Pos = R->GetActorLocation() + (Side.IsNearlyZero() ? FMath::VRand().GetSafeNormal2D() : Side) * FMath::FRandRange(200.f, 350.f);
			FVector Ground;
			Pos.Z = FRobotFx::GroundUnder(this, FVector(Pos.X, Pos.Y, Pos.Z + 300.f), 3000.f, Ground) ? Ground.Z : 0.f;
			AddLoot(Keys, Pos, false);
		}
	}
	for (auto It = SeenDetached.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();
}

FString ARobotWar::ScrapKey() const
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	if (FMath::FRand() < D.War.Salvage.Field.Match)
	{
		const ARobotPawn* R = Commander(FMath::RandRange(0, 1));
		if (R)
		{
			TArray<FString> Ks;
			for (const TPair<FString, FString>& W : R->Loadout.Weapons) Ks.Add(TEXT("w:") + W.Value);
			Ks.Add(TEXT("arm:") + R->Loadout.Chassis);
			Ks.Add(TEXT("leg:") + R->Loadout.Legs);
			return Pick(Ks);
		}
	}
	const float V = FMath::FRand();
	if (V < 0.6f) { TArray<FString> W; D.War.Prices.Weapons.GetKeys(W); W.Add(TEXT("basicMg")); return TEXT("w:") + Pick(W); }
	if (V < 0.8f) { TArray<FString> Ch; D.Chassis.GetKeys(Ch); return TEXT("arm:") + Pick(Ch); }
	TArray<FString> L; D.Legs.GetKeys(L); return TEXT("leg:") + Pick(L);
}

void ARobotWar::SpawnScrap()
{
	const FSalvageField& F = URobotDuelDataSubsystem::D(this).War.Salvage.Field;
	for (int32 n = 0; n < 25; ++n)
	{
		const float A = FMath::FRand() * 2.f * PI, Rr = FMath::FRandRange(F.RMin, F.RMax);
		const FVector2D P = ARobotArena::ToUE(FMath::Sin(A) * Rr, FMath::Cos(A) * Rr);
		bool bBad = Blocked(P, 200.f);
		if (ShopContains(P, INDEX_NONE, 3.f)) bBad = true;
		for (const FVector2D& B : Bases) if (DistM(P, B) < 14.f) bBad = true;
		if (bBad) continue;
		AddLoot({ ScrapKey() }, FVector(P.X, P.Y, 0.f), true);
		return;
	}
}

void ARobotWar::PickLoot(ARobotPawn* R, FWarLoot& Q)
{
	const FSalvageRules& S = URobotDuelDataSubsystem::D(this).War.Salvage;
	const int32 Idx = EconomyIndex(R);
	if (Idx == INDEX_NONE) return;
	FWarSide& P = Economy(Idx);
	++R->Tally.Loot; // the results table's activity
	TArray<FString> Got, Ups;
	for (const FString& Key : Q.Keys)
	{
		if (!SalvageFits(R, Key)) continue;
		const int32 Lvl = SalvageLevel(P, Key);
		if (Lvl >= S.MaxMk - 1) { Got.Add(FString::Printf(TEXT("%s (already MK%d)"), *LootLabel(Key), S.MaxMk)); continue; }
		int32& N = P.Salv.FindOrAdd(Key);
		++N;
		if (N >= S.Need)
		{
			N = 0;
			FString Kind, Id; Key.Split(TEXT(":"), &Kind, &Id);
			if (Kind == TEXT("w")) P.Wl.Add(Id, Lvl + 1); else P.Pmk.Add(Key, Lvl + 1);
			Ups.Add(FString::Printf(TEXT("%s is now MK%d"), *LootLabel(Key), Lvl + 2));
			PurchaseNotice(Idx,Ups.Last(),Kind==TEXT("w")?Id:FString());
		}
		else Got.Add(FString::Printf(TEXT("%s salvage %d/%d"), *LootLabel(Key), N, S.Need));
	}
	Q.bAlive = false;
	FreeMarker(Q.M);
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!C) return;
	const FVector Pos = R->TorsoPos() + FVector(0, 0, 240.f);
	C->FxSparks(Pos, Ups.Num() ? Gold : Cyan, 1.2f);
	if (Ups.Num())
	{
		const FString Msg = FString::Join(Ups, TEXT(", "));
		C->Log(FString::Printf(TEXT("%s: %s"), *R->RobotName, *Msg), R->TeamColor, R->Team, true);
		SwapRobot(Idx, false);
	}
	else if (Got.Num())
	{
		const FString Msg = FString::Join(Got, TEXT(", "));
		C->Log(FString::Printf(TEXT("%s: %s"), *R->RobotName, *Msg), R->TeamColor, R->Team, true);
	}
}

void ARobotWar::TickLoot(float Dt)
{
	const FSalvageRules& S = URobotDuelDataSubsystem::D(this).War.Salvage;
	const bool bFight = GM && GM->State == ERobotMatchState::Fight;
	const ARobotPawn* Me = Commander(0);
	for (int32 i = Loot.Num() - 1; i >= 0; --i)
	{
		FWarLoot& Q = Loot[i];
		Q.T += Dt;
		if (!Q.bAlive || (!Q.bField && Q.T > S.Life)) { FreeMarker(Q.M); Loot.RemoveAt(i); continue; }
		// bright when it fits your robot, faint otherwise; blinks before it is gone
		const bool bFit = bWatch || (Me && LootFits(Me, Q));
		const float Fade = !Q.bField && Q.T > S.Life - 8.f ? (FMath::Sin(Q.T * 10.f) > 0.f ? 1.f : 0.3f) : 1.f;
		GlowMarker(Q.M, (bFit ? 1.f : 0.3f) * Fade * (1.f + 0.2f * FMath::Sin(Q.T * 3.f + i)), 1.f);
		if (Q.M.Comps.Num()) if (UStaticMeshComponent* Gem = Q.M.Comps.Last().Get()) { Gem->AddWorldRotation(FRotator(0.f, Dt * 115.f, 0.f)); Gem->SetWorldLocation(Q.Pos + FVector(0, 0, 220.f + FMath::Sin(Q.T * 3.f + i) * 15.f)); }
		if (!bFight || Q.T < 1.2f) continue;
		for (int32 k = 0; k < GM->Robots.Num(); ++k)
		{
			ARobotPawn* R = Commander(k);
			if (!R || R->IsOut() || !LootFits(R, Q)) continue;
			if (DistM(R, V2(Q.Pos)) < S.Pickup) { PickLoot(R, Q); break; }
		}
		if (!Q.bAlive) Loot.RemoveAt(i);
	}
}

// ------------------------------------------------------------------ income, base repair

void ARobotWar::TickIncome(float Dt)
{
	const FWarDef& W = URobotDuelDataSubsystem::D(this).War;
	const bool bFight = GM && GM->State == ERobotMatchState::Fight;
	for (int32 i = 0; i < GM->Robots.Num(); ++i)
	{
		ARobotPawn* R = Commander(i);
		if (!R) continue;
		R->bSafe = IsShopProtected(R);
		if (!bFight) continue;
		FWarSide& P = Economy(i);
		P.Rate = RateOf(R);
		if (P.Rate > 0.f && PointOwner.Num()) P.Rate += PointBonus * PointsHeld(R->Team); // team income from the control points it holds
		Give(i, P.Rate * Dt);
		const float Dd = R->Tally.Dmg - P.LastDmg;
		if (Dd > 0.f) Give(i, FMath::Min(Dd, 150.f) * W.PerDamage);
		P.LastDmg = R->Tally.Dmg;
		if (R->Tally.Drones > P.LastDrones) Give(i, (R->Tally.Drones - P.LastDrones) * W.PerDrone); // bounty for drones shot down
		P.LastDrones = R->Tally.Drones;
	}
}

void ARobotWar::BaseRepair(float Dt)
{
	const FWarBaseRepair& B = URobotDuelDataSubsystem::D(this).War.BaseRepair;
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!C) return;
	for (ARobotPawn* R : C->AllRobots())
	{
		if (R->IsOut() || !AtBase(R)) continue;
		bool bAny = false;
		TArray<FName> Keys; R->Parts.GetKeys(Keys);
		for (const FName& K : Keys)
		{
			FRobotPart& P = R->Parts.FindChecked(K);
			if (P.bDetached || P.bDestroyed || P.Hp >= P.MaxHp) continue;
			P.Hp = FMath::Min(P.MaxHp, P.Hp + P.MaxHp * B.Part * Dt);
			R->TintPart(K);
			bAny = true;
		}
		for (int32 j = 0; j < R->Tiles.Num(); ++j)
		{
			FArmorTile& Tl = R->Tiles[j];
			if (!Tl.bAlive || Tl.Hp >= Tl.MaxHp) continue;
			Tl.Hp = FMath::Min(Tl.MaxHp, Tl.Hp + Tl.MaxHp * B.Tile * Dt);
			bAny = true;
		}
		if (R->PilotHp < R->PilotMax) { R->PilotHp = FMath::Min(R->PilotMax, R->PilotHp + B.Pilot * Dt); bAny = true; }
		if (bAny && FMath::FRand() < Dt * 1.7f) FRobotFx::Sparks(this, R->TorsoPos() + FMath::VRand() * 100.f, FLinearColor(0.42f, 1.f, 0.6f), 0.5f);
	}
}

// ------------------------------------------------------------------ kills

void ARobotWar::OnRobotOut(ARobotPawn* R, const FString& Reason)
{
	if (!R || bOver) return;
	if (IsMerc(R) && !HasFixedTeams()) MercDown(R, Reason);
	else if (EconomyIndex(R) != INDEX_NONE) Down(R, Reason);
}

void ARobotWar::Down(ARobotPawn* Loser, const FString& Reason)
{
	const FWarDef& W = URobotDuelDataSubsystem::D(this).War;
	const int32 L = Loser->Team, K = 1 - L;
	const int32 Idx = EconomyIndex(Loser);
	if (Idx == INDEX_NONE) return;
	FWarSide& Fallen = Economy(Idx);
	if (Fallen.RespawnAt >= 0.f) return; // already counted
	Sides[K].Kills++;
	const int32 Steal = FMath::RoundToInt(Fallen.Credits * W.KillSteal);
	Fallen.Credits -= Steal;
	const int32 Extra = Bounty(Value(Fallen));
	const int32 Pay = FMath::RoundToInt(W.KillBonus) + Extra + Steal;
	const auto* Combat=URobotCombatSubsystem::Get(this);
	ARobotPawn* Killer=Combat?Combat->DefeatSource.Get():nullptr;
	const int32 Paid=Killer && Killer->Team==K?EconomyIndex(Killer):INDEX_NONE;
	if(Paid==INDEX_NONE)Killer=Commander(K);
	Give(Paid!=INDEX_NONE?Paid:K, Pay);
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
	{
		C->Log(FString::Printf(TEXT("%s > %s"), Killer ? *Killer->RobotName : TEXT("?"), *Loser->RobotName), Killer ? Killer->TeamColor : Gold);
		C->Float(Loser->TorsoPos() + FVector(0, 0, 250.f), FRobotLocale::Source(TEXT("+%d credits"), Pay), Gold, 1.4f);
	}
	if (!IsSectorControl() && Sides[K].Kills >= KillTarget())
	{
		bOver = true;
		bShopOpen = false;
		GM->EndMatch(Loser, FString::Printf(TEXT("Salvage war won %d to %d"), Sides[K].Kills, Sides[L].Kills));
		return;
	}
	Fallen.RespawnAt = T + W.Respawn;
}

void ARobotWar::MercDown(ARobotPawn* M, const FString& Reason)
{
	const FWarHangar& H = URobotDuelDataSubsystem::D(this).War.Hangar;
	const int32 Other = 1 - M->Team;
	const int32 Pay = FMath::RoundToInt(H.Bounty) + Bounty(MercPrice.FindRef(M));
	const auto* Combat=URobotCombatSubsystem::Get(this);
	const ARobotPawn* Killer=Combat?Combat->DefeatSource.Get():nullptr;
	const int32 Paid=Killer && Killer->Team==Other?EconomyIndex(Killer):INDEX_NONE;
	Give(Paid!=INDEX_NONE?Paid:Other, Pay);
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
	{
		C->Float(M->TorsoPos() + FVector(0, 0, 250.f), FRobotLocale::Source(TEXT("+%d credits"), Pay), Gold, 1.2f);
		const FString Who = bWatch ? (Other ? TEXT("Red") : TEXT("Blue")) : Other ? TEXT("the AI") : TEXT("you");
		const ARobotPawn* O = Commander(Other);
		C->Log(FString::Printf(TEXT("%s > %s"), Killer ? *Killer->RobotName : *Who, *M->RobotName), O ? O->TeamColor : Gold);
	}
	Mercs.Remove(M);
	MercPrice.Remove(M);
	const int32 Idx=EconomyIndex(M);
	if(Idx>=2){GM->Robots[Idx]=nullptr;Economy(Idx)=FWarSide();}
	if (ARobotWarAI* P = PilotOf(M)) { Pilots.Remove(P); P->UnPossess(); P->Destroy(); }
	Retire(M, true);
}

void ARobotWar::TimeUp()
{
	if(IsSectorControl())return; // reserves and overtime are resolved by TickSector
	ARobotPawn* A = Commander(0);
	ARobotPawn* B = Commander(1);
	if (!A || !B) return;
	const int32 Ka = Sides[0].Kills, Kb = Sides[1].Kills;
	ARobotPawn* Loser = Ka != Kb ? (Ka < Kb ? A : B) : (A->Tally.Dmg < B->Tally.Dmg ? A : B);
	bOver = true;
	bShopOpen = false;
	GM->EndMatch(Loser, Ka == Kb ? FString::Printf(TEXT("Time up: %d kills each, more damage dealt"), Ka) : FString::Printf(TEXT("Time up: %d kills to %d"), FMath::Max(Ka, Kb), FMath::Min(Ka, Kb)));
}

// ------------------------------------------------------------------ squads

float ARobotWar::WaveRange(const ARobotPawn* R) const
{
	return FMath::Clamp(R->Reach() * 0.55f, 12.f, 30.f);
}

void ARobotWar::SquadTick()
{
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!C) return;
	for (int32 Team = 0; Team < 2; ++Team)
	{
		TArray<ARobotPawn*> Mine;
		bool bAnyUp = false;
		for (ARobotPawn* M : Mercs)
		{
			if (!M || M->Team != Team || M->IsOut()) continue;
			bAnyUp = true;
			const ARobotWarAI* P = PilotOf(M);
			if (!(P && (P->bRetreat || P->Mode == EWarAIMode::Shop || P->Mode == EWarAIMode::Retreat))) Mine.Add(M);
		}
		if (!bAnyUp) { bHasSquad[Team] = false; continue; }
		FWarSquad& S = Squads[Team];
		if (!bHasSquad[Team]) { S = FWarSquad(); S.State = ESquadState::Rush; S.T0 = T; S.N = Mine.Num(); bHasSquad[Team] = true; }
		ARobotPawn* Boss = Commander(Team);
		const bool bHuman = Boss && Boss->IsPlayerControlled();
		ARobotPawn* Lead = bHuman && Boss && !Boss->IsOut() && !AtBase(Boss) ? Boss : nullptr;
		const ARobotWarAI* Bc = Boss ? PilotOf(Boss) : nullptr;
		const bool bBossIn = !bHuman && Boss && !Boss->IsOut() && Bc && Bc->Mode != EWarAIMode::Shop && Bc->Mode != EWarAIMode::Base && Bc->Mode != EWarAIMode::Retreat;
		TArray<ARobotPawn*> Mem;
		if (Lead || bBossIn) Mem.Add(Boss);
		Mem.Append(Mine);
		if (!Mem.Num()) continue;
		FVector2D Cn = FVector2D::ZeroVector;
		for (ARobotPawn* M : Mem) Cn += V2(M->GetActorLocation());
		Cn /= Mem.Num();
		const FVector2D B = Bases[Team];
		S.Mem.Reset(); for (ARobotPawn* M : Mem) S.Mem.Add(M);
		S.Lead = Lead; S.C = Cn;
		S.Rally = B.GetSafeNormal() * 36.f * RD_M;
		TArray<ARobotPawn*> Foes;
		for (ARobotPawn* X : C->AllRobots()) if (X->Team != Team && !X->IsOut() && !X->IsShopSafe()) Foes.Add(X);
		float Ours = 0.f, Best = 0.f;
		for (ARobotPawn* M : Mem) { const float Pw = RobotPower(M); Ours += Pw; Best = FMath::Max(Best, Pw); }
		int32 AtRally = 0; for (ARobotPawn* M : Mem) if (DistM(M, S.Rally) < 16.f) ++AtRally;
		float Theirs = 0.f, Local = 0.f; int32 NCentre = 0, NNear = 0;
		for (ARobotPawn* X : Foes)
		{
			if (CentreM(X) < 40.f) { Theirs += RobotPower(X); ++NCentre; }
			if (DistM(X, Cn) < 45.f) { Local += RobotPower(X); ++NNear; }
		}
		const bool bStrong = Theirs > Best * (S.State == ESquadState::Gather || S.State == ESquadState::Push ? 0.6f : 0.9f);
		const FString SideName = HasFixedTeams() ? (Team ? TEXT("Red squad") : TEXT("Blue squad")) : bWatch ? (Team ? TEXT("Red side") : TEXT("Blue side")) : Team ? TEXT("The enemy group") : TEXT("Your hired robots");
		auto Go = [&](ESquadState St, const TCHAR* Msg, bool bNow)
		{
			if (S.State == St || (!bNow && T - S.T0 < 5.f)) return;
			S.State = St; S.T0 = T;
			if (Msg && Boss) C->Log(FString::Printf(TEXT("%s %s"), *SideName, Msg), Boss->TeamColor);
		};
		if (Lead) S.State = ESquadState::Escort;
		else
		{
			if (S.State == ESquadState::Escort) Go(bStrong ? ESquadState::Gather : ESquadState::Rush, nullptr, true);
			if (Mine.Num() > S.N && bStrong && !(NNear && Local > 0.f)) Go(ESquadState::Gather, nullptr, false);
			if (S.State == ESquadState::Rush && bStrong && Mem.Num() >= 2 && !(NNear && Local < Ours)) Go(ESquadState::Gather, TEXT("regroups: the centre is held by something strong"), false);
			if (S.State == ESquadState::Gather)
			{
				if (!bStrong) Go(ESquadState::Rush, NCentre ? TEXT("rushes the centre (weak defence)") : TEXT("rushes the centre (nobody there)"), false);
				else if (Mem.Num() >= 2 && ((AtRally == Mem.Num() && Ours >= Theirs * 0.75f) || T - S.T0 > 30.f)) Go(ESquadState::Push, *FString::Printf(TEXT("attacks together (%d robots)"), Mem.Num()), false);
			}
			else if (S.State == ESquadState::Push)
			{
				if (!bStrong) Go(ESquadState::Rush, nullptr, false);
				else if (NNear && Ours < Local * 0.45f) Go(ESquadState::Gather, TEXT("falls back to regroup"), true);
				else if (Mem.Num() < 2 && !NNear) Go(ESquadState::Gather, nullptr, false);
			}
			else if (S.State == ESquadState::Rush && NNear && Ours < Local * 0.45f && Mem.Num() >= 2) Go(ESquadState::Gather, TEXT("falls back to regroup"), true);
		}
		S.N = Mine.Num();
		// focus fire: the weakest hostile in reach of the group, the nearest otherwise
		ARobotPawn* Tg = nullptr; float Sc = 1e9f;
		for (ARobotPawn* X : Foes)
		{
			const float D = DistM(X, Cn), V = D + (D < 50.f ? RobotPower(X) / FMath::Max(1.f, Best) * 25.f : 1000.f);
			if (V < Sc) { Sc = V; Tg = X; }
		}
		S.Target = Tg;
		S.Td = Tg ? DistM(Tg, Cn) : 1e9f;
		S.Tp = RobotPower(Tg);
	}
}

FSquadOrder ARobotWar::SquadOrder(const ARobotPawn* R) const
{
	FSquadOrder O;
	if(IsSectorControl())return O; // independent objective assignments replace the commander deathball
	if (!R || R->Team < 0 || R->Team > 1 || !bHasSquad[R->Team]) return O;
	const FWarSquad& S = Squads[R->Team];
	const int32 K = S.Mem.IndexOfByPredicate([R](const TWeakObjectPtr<ARobotPawn>& M) { return M.Get() == R; });
	if (K == INDEX_NONE || S.Lead.Get() == R) return O;
	O.T = nullptr;
	const FVector2D P = V2(R->GetActorLocation());
	const int32 N = S.Mem.Num();
	const float Lat = (K - (N - 1) * 0.5f) * 7.f * RD_M;
	ARobotPawn* Near = NearestHostile(R, 26.f);
	// a spot "back" cm behind (ax, ay) along the direction (dx, dy), spread sideways by the member's place in the line
	auto Spot = [Lat](const FVector2D& A, const FVector2D& Dir, float BackCm)
	{
		const FVector2D U = Dir.GetSafeNormal();
		return FVector2D(A.X - U.X * BackCm - U.Y * Lat, A.Y - U.Y * BackCm + U.X * Lat);
	};
	// a member order is "valid" when either a goal or a target is set; an empty order means "not in a squad"
	auto Fight = [&](ARobotPawn* X, float Wave) { FSquadOrder F; F.T = X; F.Wave = Wave; F.Goal.Reset(); return F; };
	auto Move = [&](const FVector2D& G, ARobotPawn* X, float Wave) { FSquadOrder F; F.Goal = G; F.T = X; F.Wave = Wave; return F; };
	if (S.State == ESquadState::Escort && S.Lead.IsValid())
	{
		const ARobotPawn* L = S.Lead.Get();
		ARobotPawn* Tg = NearestHostile(L, 55.f);
		if (!Tg) Tg = Near;
		if (Tg) return Fight(Tg, 0.f);
		const FVector2D Lp = V2(L->GetActorLocation());
		return Move(Spot(Lp, -Lp, 700.f), nullptr, 0.f);
	}
	ARobotPawn* Tg = S.Target.Get();
	if (!Near && (S.State == ESquadState::Gather || !Tg || S.Td > 55.f))
	{
		// a landed supply drop close by: the member nearest to it goes and grabs it
		const FWarDropCrate* Best = nullptr; float Bd = 40.f;
		for (const FWarDropCrate& Q : Drops) if (Q.bLanded) { const float D = DistM(P, Q.P); if (D < Bd) { Bd = D; Best = &Q; } }
		if (Best)
		{
			bool bMine = true;
			for (const TWeakObjectPtr<ARobotPawn>& M : S.Mem) if (M.IsValid() && M.Get() != R && DistM(M.Get(), Best->P) < Bd) bMine = false;
			if (bMine) return Move(Best->P, nullptr, 0.f);
		}
	}
	if (S.State == ESquadState::Gather) return Near ? Fight(Near, 0.f) : Move(Spot(S.Rally, -S.Rally, 0.f), nullptr, 0.f);
	if (!Tg || (S.State == ESquadState::Rush && S.Td > 70.f)) return Near ? Fight(Near, 0.f) : Move(Spot(FVector2D::ZeroVector, -S.Rally, 400.f), nullptr, 0.f); // take and hold the centre side by side
	const FVector2D Tp = V2(Tg->GetActorLocation());
	const float D = DistM(P, Tp), Wave = N >= 2 ? WaveRange(R) : 0.f;
	if (Near && Near != Tg && DistM(R, Near) < 16.f) return Fight(Near, Wave);
	// shared pace: against anything tough nobody commits ahead of the slowest member
	if (N >= 2 && (S.State == ESquadState::Push || S.Tp > RobotPower(R) * 0.7f) && D > 22.f)
	{
		float Far = 0.f;
		for (const TWeakObjectPtr<ARobotPawn>& M : S.Mem) if (M.IsValid()) Far = FMath::Max(Far, DistM(M.Get(), Tp));
		if (D < Far - 12.f) return Move(S.C, Tg, Wave);
	}
	if (D < FMath::Max(38.f, Wave + 6.f)) return Fight(Tg, Wave);
	return Move(Spot(Tp, Tp - S.C, 1200.f), Tg, Wave);
}

// ------------------------------------------------------------------ frame

void ARobotWar::Tick(float Dt)
{
	Super::Tick(Dt);
	if (!GM) return;
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FWarDef& W = D.War;
	if (OpeningPurchasePhase())
	{
		// Original AI can shop on the same base and budget as a human. Do this
		// once, without advancing battle time, passive income or objectives.
		for (int32 Idx = 0; Idx < GM->Robots.Num(); ++Idx)
			if (auto* R = Commander(Idx); R && R->GetController() && !R->IsPlayerControlled()
				&& !Economy(Idx).bOpeningBought)
			{
				Economy(Idx).bOpeningBought = true;
				AiShop(Idx);
			}
		return;
	}
	TickIncome(Dt);
	TickPoints(Dt);
	WatchDetached();
	TickDrops(Dt);
	TickLoot(Dt);
	if (GM->State != ERobotMatchState::Fight || bOver) return;
	T += Dt;
	TickSector(Dt);
	if(bOver)return;

	const FSalvageField& F = W.Salvage.Field;
	if (!bScrapInit) { bScrapInit = true; ScrapT = F.Every; for (int32 n = 0; n < F.Count; ++n) SpawnScrap(); }
	ScrapT -= Dt;
	if (ScrapT <= 0.f)
	{
		ScrapT = F.Every;
		int32 N = 0; for (const FWarLoot& Q : Loot) if (Q.bField && Q.bAlive) ++N;
		if (N < F.Count) SpawnScrap();
	}
	DropT -= Dt;
	if (DropT <= 0.f) { DropT = W.Drop.Every; if (Drops.Num() < W.Drop.Max) SpawnDrop(); }

	// respawns
	for (int32 i = 0; i < GM->Robots.Num(); ++i)
		if (Economy(i).RespawnAt >= 0.f && T >= Economy(i).RespawnAt)
		{
			Economy(i).RespawnAt = -1.f;
			if (i == LocalEconomyIndex() && bHangar) bShopOpen = false;
			if (ARobotPawn* R = SwapRobot(i, true))
			{
				if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this)) C->Log(FString::Printf(TEXT("%s respawned"), *R->RobotName), R->TeamColor, R->Team, true);
				GM->NetSeatWaitingGuests(); // a guest who joined while this seat's robot was out takes it now (the AI respawned it)
			}
		}

	// the player's shop closes when you leave the dome / base
	if (bShopOpen)
	{
		const ARobotPawn* A = Commander(LocalEconomyIndex());
		if (!A || (bHangar ? !(A->IsOut() || AtBase(A)) : (A->IsOut() || !A->IsShopSafe()))) bShopOpen = false;
	}

	BaseRepair(Dt);
	// a perk round every perkEvery seconds
	if (NextPerk < 0.f) NextPerk = W.PerkEvery;
	if (!GM->Perk.bOpen && T >= NextPerk) { NextPerk += FMath::Max(10.f, W.PerkEvery); BeginWarPerk(); }
	SqT -= Dt; if (SqT <= 0.f) { SqT = 0.5f; SquadTick(); }
	HireT -= Dt;
	if (HireT <= 0.f) { HireT = 1.f; for (int32 i = 0; i < 2; ++i) if (!Commander(i) || !Commander(i)->IsPlayerControlled()) AiHire(i); }
	if (T >= TimeLimit()) TimeUp();
}

// ------------------------------------------------------------------ perk rounds

void ARobotWar::BeginWarPerk()
{
	if (GM && GM->IsOnlineHost()) { const auto& OnlineData=URobotDuelDataSubsystem::D(this); ++PerkRound; GM->BeginOnlinePerks(true,FMath::Clamp(PerkRound,1,FMath::Max(1,OnlineData.Upgrades.MaxMk))); return; }
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	++PerkRound;
	const int32 Mk = FMath::Clamp(PerkRound, 1, FMath::Max(1, D.Upgrades.MaxMk));
	auto AiPick = [&](int32 i)
	{
		ARobotPawn* R = Commander(i);
		if (!R || !GM) return;
		const TArray<FString> Offer = GM->PerkOffer(R);
		if (!Offer.Num()) return;
		const FString Id = Pick(Offer);
		OnPerkPicked(i, Id, Mk);
		R->AddPerk(Id, Mk);
		if (C) C->Log(FString::Printf(TEXT("%s: %s MK%d"), *R->RobotName, *D.Modules.FindRef(Id).Name, Mk), R->TeamColor, R->Team, true);
	};
	for(int32 Idx=1;GM && Idx<GM->Robots.Num();++Idx)AiPick(Idx);
	if (bWatch) { AiPick(0); if (C) C->Log(FString::Printf(TEXT("Perk round %d (MK%d)"), PerkRound, Mk), Gold); return; }
	if (GM) GM->BeginPerkOffer(true, Mk);
	if (C && GM && GM->Perk.bOpen) C->Log(FString::Printf(TEXT("Perk round %d: pick 1, 2 or 3 (MK%d)"), PerkRound, Mk), Gold);
}

void ARobotWar::OnPerkPicked(int32 Idx, const FString& Id, int32 Mk)
{
	if (!GM || !GM->Robots.IsValidIndex(Idx)) return;
	Economy(Idx).Perks.Add(TPair<FString, int32>(Id, Mk));
	const auto* Def=URobotDuelDataSubsystem::D(this).Modules.Find(Id);
	PurchaseNotice(Idx,FString::Printf(TEXT("Perk: %s MK%d"),Def?*Def->Name:*Id,Mk),Id,true);
}

void ARobotWar::OnPerkSkipped(int32 Idx)
{
	const float N = URobotDuelDataSubsystem::D(this).War.PerkSkipCredits;
	Give(Idx, N);
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this)) C->Log(FRobotLocale::Source(TEXT("No perk taken: +%d credits"), FMath::RoundToInt(N)), Gold);
}

// ------------------------------------------------------------------ control points

namespace
{
	FLinearColor PointColor(int32 Owner) { return Owner == 0 ? FLinearColor(0.25f, 0.6f, 1.f) : Owner == 1 ? FLinearColor(1.f, 0.36f, 0.22f) : FLinearColor(0.85f, 0.92f, 1.f); }
}

void ARobotWar::InitPoints()
{
	for (FWarMarker& M : PointMarks) FreeMarker(M);
	PointMarks.Reset(); PointZones.Reset(); PointProg.Reset(); PointOwner.Reset(); PointCount.Reset();
	const TArray<FWarZone>& Zs = ZoneList();
	for (int32 i = 0; i < Zs.Num(); ++i)
	{
		if (!Zs[i].bCapture) continue;
		PointZones.Add(i); PointProg.Add(0.f); PointOwner.Add(INDEX_NONE); PointCount.Add(FIntPoint::ZeroValue);
		const FVector2D C = ARobotArena::ToUE(Zs[i].CX,Zs[i].CZ);
		const FVector Base(C.X,C.Y,FRobotGround::Z(C.X,C.Y));
		FWarMarker M;const FLinearColor Col=PointColor(INDEX_NONE);
		AddToMarker(M,FRobotShapes::Cylinder(),Base,FVector(0,0,260),FVector(.12f,.12f,5.2f),FRotator::ZeroRotator,true,Col,.5f);
		AddToMarker(M,FRobotShapes::Cube(),Base,FVector(0,0,550),FVector(.65f),FRotator(45,0,45),true,Col,1.4f);
		// Discrete luminous ticks show the real capture radius on uneven ground.
		for(int32 K=0;K<40;++K)
		{
			const float A=K*2.f*PI/40.f;const FVector2D Q=C+FVector2D(FMath::Cos(A),FMath::Sin(A))*Zs[i].R*RD_M;
			AddToMarker(M,FRobotShapes::Cube(),FVector(Q,FRobotGround::Z(Q.X,Q.Y)+12),FVector::ZeroVector,FVector(.85f,.1f,.045f),FRotator(0,FMath::RadiansToDegrees(A)+90,0),true,Col,.8f);
		}
		M.Color=Col;PointMarks.Add(M);
	}
}

void ARobotWar::TickPoints(float Dt)
{
	if (!PointZones.Num() || !GM) return;
	const bool bFight = GM->State == ERobotMatchState::Fight && !bOver;
	const TArray<FWarZone>& Zs = ZoneList();
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	for (int32 p = 0; p < PointZones.Num(); ++p)
	{
		if (!Zs.IsValidIndex(PointZones[p])) continue;
		const FWarZone& Z = Zs[PointZones[p]];
		const FVector2D Cc = ARobotArena::ToUE(Z.CX, Z.CZ);
		int32 N[2] = { 0, 0 };
		if (C)
			for (ARobotPawn* R : C->AllRobots())
				if (IsValid(R) && !R->IsOut() && R->Team >= 0 && R->Team < 2 && DistM(R, Cc) < Z.R) ++N[R->Team];
		PointCount[p] = FIntPoint(N[0], N[1]);
		if (bFight && C && N[0] + N[1] > 0) // the results table: time on the point, contested or not
			for (ARobotPawn* R : C->AllRobots())
				if (IsValid(R) && !R->IsOut() && R->Team >= 0 && R->Team < 2 && DistM(R, Cc) < Z.R) FRobotMatchStats::NotePoint(*R, Dt, N[0] > 0 && N[1] > 0);
		const int32 OldOwner = PointOwner[p];
		if (bFight && (N[0] == 0) != (N[1] == 0))
		{
			// one side alone on the point: the bar swings its way, faster with more robots (up to three count)
			const int32 Team = N[0] ? 0 : 1;
			const float Sign = Team ? 1.f : -1.f, Speed = 0.09f * FMath::Min(3, N[Team]) * CaptureBoost(Team);
			PointProg[p] = FMath::Clamp(PointProg[p] + Sign * Speed * Dt, -1.f, 1.f);
			if (OldOwner != INDEX_NONE && OldOwner != Team && PointProg[p]*Sign >= 0.f) PointOwner[p] = INDEX_NONE; // lost at the middle
			if (FMath::Abs(PointProg[p]) >= 1.f) PointOwner[p] = Team;
			if (PointOwner[p] == Team && OldOwner != Team && C) // pilot experience: everyone who stood on the point when it was taken
				for (ARobotPawn* R : C->AllRobots())
					if (IsValid(R) && !R->IsOut() && R->Team == Team && DistM(R, Cc) < Z.R)
					{
						++R->Tally.Captures;
						FRobotHitCallouts::ReportPointTaken(R, Z.Name); // the callout (RobotHitCallouts.h)
					}
		}
		if (PointOwner[p] != OldOwner && OldOwner != INDEX_NONE) FRobotHitCallouts::ReportPointLost(GetWorld(), OldOwner, Z.Name);
		if (PointOwner[p] != OldOwner && C)
		{
			if (PointOwner[p] == INDEX_NONE) C->Log(OldOwner ? FRobotLocale::Source(TEXT("Red team lost %s"), *Z.Name) : FRobotLocale::Source(TEXT("Blue team lost %s"), *Z.Name), Gold);
			else C->Log(PointOwner[p] ? FRobotLocale::Source(TEXT("Red captured %s"), *Z.Name) : FRobotLocale::Source(TEXT("Blue captured %s"), *Z.Name), PointColor(PointOwner[p]));
		}
		}
	RefreshPointVisuals(Dt);
}

void ARobotWar::RefreshPointVisuals(float Dt)
{
	const float Now=GetWorld()->GetTimeSeconds();
	for(int32 p=0;p<PointZones.Num();++p)
	{
		if(!PointOwner.IsValidIndex(p)||!PointProg.IsValidIndex(p)||!PointCount.IsValidIndex(p))continue;
		const int32 N[2]={PointCount[p].X,PointCount[p].Y};
		if (PointMarks.IsValidIndex(p))
		{
			FWarMarker& M = PointMarks[p];
			const bool bContested = N[0] > 0 && N[1] > 0;
			const int32 Leaning = PointProg[p] > 0.05f ? 1 : PointProg[p] < -0.05f ? 0 : INDEX_NONE;
			const FLinearColor Want = PointOwner[p] != INDEX_NONE ? PointColor(PointOwner[p]) : FMath::Lerp(PointColor(INDEX_NONE), PointColor(Leaning), FMath::Abs(PointProg[p]) * 0.6f);
			M.Color = Want;
			const float Pulse = bContested ? 0.55f + 0.45f * FMath::Sin(Now * 9.f) : (N[0] + N[1] > 0 ? 0.85f + 0.15f * FMath::Sin(Now * 4.f) : 1.f);
			if (FRobotArt::HasArt())
				for (int32 k = 0; k < M.Comps.Num(); ++k)
					if (UStaticMeshComponent* Mc = M.Comps[k].Get())
					{
						const float B = (k==0?.5f:k==1?1.4f:.8f)*Pulse;
						Mc->SetCustomPrimitiveDataVector4(0, FVector4(Want.R * B, Want.G * B, Want.B * B, 1.f));
						if (k == 1) Mc->AddWorldRotation(FRotator(0.f, Dt * 40.f, 0.f));
					}
		}
	}
}
