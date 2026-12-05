// ARobotPawn online: spawn record, packed health, input prediction with server reconciliation, snapshot
// interpolation for the other robots, and the owner's predicted shots. See RobotNet.h for the design.
#include "RobotPawn.h"
#include "RobotWeaponHeatBudget.h"
#include "RobotNet.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "RobotFx.h"
#include "RobotSound.h"
#include "RobotWeaponFx.h"
#include "RobotWeaponReticles.h"
#include "RobotPartLockTelemetry.h"
#include "RobotPlayerController.h"
#include "RobotModules.h"
#include "RobotAtmosphere.h"
#include "RobotDuelData.h"
#include "RobotWar.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "Engine/World.h"

namespace
{
	constexpr float DEG = PI / 180.f;
	bool SeqNewer(uint16 A, uint16 B) { return int16(uint16(A - B)) > 0; }
	float Gauss()
	{
		float U = 0.f, V = 0.f;
		while (U <= 0.f) U = FMath::FRand();
		while (V <= 0.f) V = FMath::FRand();
		return FMath::Sqrt(-2.f * FMath::Loge(U)) * FMath::Cos(2.f * PI * V);
	}
	FVector Spread(const FVector& Dir, float AngRad)
	{
		if (AngRad <= 0.f) return Dir;
		const float A = FMath::Abs(Gauss()) * AngRad * 0.6f, Phi = FMath::FRand() * 2.f * PI;
		const FVector U = FVector::CrossProduct(Dir, FMath::Abs(Dir.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		const FVector W = FVector::CrossProduct(Dir, U);
		return (Dir * FMath::Cos(A) + (U * FMath::Cos(Phi) + W * FMath::Sin(Phi)) * FMath::Sin(A)).GetSafeNormal();
	}
	uint8 Q255(float F) { return uint8(FMath::Clamp(FMath::RoundToInt(F * 255.f), 0, 255)); }
	int8 Q127(float F) { return int8(FMath::Clamp(FMath::RoundToInt(F * 127.f), -127, 127)); }
	uint16 Tenths(float S) { return uint16(FMath::Clamp(FMath::RoundToInt(S * 10.f), 0, 65535)); }
}

void ARobotPawn::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(ARobotPawn, NetSpawn);
	DOREPLIFETIME(ARobotPawn, NetMove);
	DOREPLIFETIME(ARobotPawn, NetHealth);
	DOREPLIFETIME_CONDITION(ARobotPawn, NetRotary, COND_SkipOwner);
	DOREPLIFETIME_CONDITION(ARobotPawn, NetMastery, COND_OwnerOnly); // a pilot's mastery is their own business
}

bool ARobotPawn::IsNetRemoteHuman() const
{
	const APlayerController* PC = Cast<APlayerController>(GetController());
	return PC && !PC->IsLocalController();
}

// ------------------------------------------------------------------ spawn record

void ARobotPawn::NetWriteSpawn()
{
	FRobotNetSpawn& S = NetSpawn;
	S.Team = int8(Team);
	S.Name = RobotName;
	S.Chassis = Loadout.Chassis; S.Legs = Loadout.Legs; S.Reactor = Loadout.Reactor; S.Armor = Loadout.Armor;
	S.Slots.Reset(); S.Guns.Reset();
	for (const TPair<FString, FString>& W : Loadout.Weapons) { S.Slots.Add(W.Key); S.Guns.Add(W.Value); }
	S.Modules = Loadout.Modules;
	// the same questions ComputeStats asks the item-state function
	S.Items.Reset();
	auto Add = [&](const TCHAR* Cat, const FString& Id)
	{
		if (Id.IsEmpty() || !StateFn) return;
		const FItemState St = StateFn(Cat, Id);
		FRobotNetItem& I = S.Items.AddDefaulted_GetRef();
		I.Cat = Cat; I.Id = Id; I.Grade = uint8(St.Grade); I.Level = uint8(St.Level); I.Mk = uint8(St.Mk);
	};
	Add(TEXT("chassis"), Loadout.Chassis); Add(TEXT("legs"), Loadout.Legs); Add(TEXT("reactors"), Loadout.Reactor); Add(TEXT("armor"), Loadout.Armor);
	for (const FString& M : Loadout.Modules) Add(TEXT("modules"), M);
	for (const TPair<FString, FString>& W : Loadout.Weapons) Add(TEXT("weapons"), W.Value);
	if(!FRobotNet::IsClient(this))if(const auto* War=ARobotWar::Find(this)){const int32 Index=War->EconomyIndex(this);if(Index>=0)for(const auto& P:War->Economy(Index).Pmk){auto& Item=S.Items.AddDefaulted_GetRef();Item.Cat=TEXT("salvage");Item.Id=P.Key;Item.Level=uint8(FMath::Clamp(P.Value,0,255));}}
}

void ARobotPawn::OnRep_NetSpawn()
{
	if (!bNetBuilt) { NetBuildFromSpawn(); return; }
	// a person took the seat (or left it): the robot changes into their cosmetics
	if (!(AppliedLook == NetSpawn.Look)) ApplyLook();
	// perks taken after the robot was built
	for (int32 i = NetPerksApplied; i < NetSpawn.PerkIds.Num(); ++i)
		AddPerk(NetSpawn.PerkIds[i], NetSpawn.PerkMks.IsValidIndex(i) ? NetSpawn.PerkMks[i] : 1);
	NetPerksApplied = NetSpawn.PerkIds.Num();
}

void ARobotPawn::NetBuildFromSpawn()
{
	if (bNetBuilt || NetSpawn.Chassis.IsEmpty()) return;
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	if (!D.Chassis.Contains(NetSpawn.Chassis) || !D.Legs.Contains(NetSpawn.Legs)) return; // data mismatch: different game versions
	FRobotLoadout Lo;
	Lo.Chassis = NetSpawn.Chassis; Lo.Legs = NetSpawn.Legs; Lo.Reactor = NetSpawn.Reactor; Lo.Armor = NetSpawn.Armor;
	Lo.Weapons.Reset();
	for (int32 i = 0; i < NetSpawn.Slots.Num() && i < NetSpawn.Guns.Num(); ++i) Lo.Weapons.Add(NetSpawn.Slots[i], NetSpawn.Guns[i]);
	Lo.Modules = NetSpawn.Modules;
	const TArray<FRobotNetItem> Items = NetSpawn.Items;
	InitRobot(NetSpawn.Team, Lo, [Items](const FString& Cat, const FString& Id)
	{
		for (const FRobotNetItem& I : Items) if (I.Cat == Cat && I.Id == Id) { FItemState S; S.Grade = I.Grade; S.Level = I.Level; S.Mk = I.Mk; return S; }
		return FItemState();
	}, NetSpawn.Name);
	bNetBuilt = true;
	if (!NetSpawn.Look.IsPlain()) ApplyLook();
	if (URobotNetSubsystem* Net = URobotNetSubsystem::Get(this)) Net->Register(this, NetSpawn.NetId);
	for (int32 i = 0; i < NetSpawn.PerkIds.Num(); ++i) AddPerk(NetSpawn.PerkIds[i], NetSpawn.PerkMks.IsValidIndex(i) ? NetSpawn.PerkMks[i] : 1);
	NetPerksApplied = NetSpawn.PerkIds.Num();
	// Structural salvage upgrades change part HP and armour after ComputeStats on the server.
	for(auto& Pair:Parts){auto& P=Pair.Value;const FString Key=P.Kind==ERobotPartKind::Arm?TEXT("arm:")+Loadout.Chassis:P.Kind==ERobotPartKind::Leg?TEXT("leg:")+Loadout.Legs:FString();for(const auto& Item:Items)if(Item.Cat==TEXT("salvage") && Item.Id==Key){P.MaxHp*=1.f+D.War.Salvage.PartHp*Item.Level;P.Hp=P.MaxHp;P.Armor+=D.War.Salvage.PartArmor*Item.Level;break;}}
	// stand where the server says, then take the current damage
	const FVector L = NetMove.Time > 0.f ? NetMove.Loc : GetActorLocation();
	Place(FVector2D(L.X, L.Y), NetMove.Time > 0.f ? NetMove.HullYaw : FMath::DegreesToRadians(GetActorRotation().Yaw));
	if (NetMove.Time > 0.f) { SetActorLocation(L); TorsoYaw = NetMove.TorsoYaw; Pitch = PitchWant = NetMove.Pitch; NetVisualGuns=NetMove.Guns; NetBuffer.Add(NetMove); }
	NetApplyHealth(FRobotNetHealth());
	OnRep_NetRotary();
}

// ------------------------------------------------------------------ server

void ARobotPawn::NetServerTick(float Dt)
{
	const float Now = GetWorld()->GetTimeSeconds();
	NetRotaryT += Dt;
	if (NetRotaryT >= 0.075f || NetRotary.Num() != Weapons.Num())
	{
		NetRotaryT = 0.f;
		NetRotary.SetNum(Weapons.Num());
		for (int32 I = 0; I < Weapons.Num(); ++I)
		{
			const FRobotWeapon& W = Weapons[I];
			FRobotNetRotor& R = NetRotary[I];
			R.Speed = Q255(W.Rotary.Speed01);
			R.Phase = uint16(FMath::RoundToInt(W.Rotary.PhaseDegrees / 360.f * 65535.f));
			R.bDrive = W.Rotary.bDrive;
			R.ShotSequence = W.ShotSequence;
		}
	}
	// movement: only when something changed (or the pilot needs its acknowledgement), and at least twice a second
	NetMoveT += Dt;
	const FVector L = GetActorLocation();
	TArray<FRobotNetGunPose> Guns;
	for(const auto& W:Weapons)
	{
		if(Guns.Num()==FRobotNetGunPose::MaxGuns)break;
		const auto* Mount=W.Muzzle?W.Muzzle->GetAttachParent():nullptr;
		Guns.Add(FRobotNetGunPose::FromRotation(Mount?Mount->GetRelativeRotation():FRotator::ZeroRotator));
	}
	const bool bMoved = !L.Equals(NetMove.Loc, 0.5f) || FMath::Abs(FMath::FindDeltaAngleRadians(HullYaw, NetMove.HullYaw)) > 0.002f
		|| FMath::Abs(FMath::FindDeltaAngleRadians(TorsoYaw, NetMove.TorsoYaw)) > 0.002f || FMath::Abs(Pitch - NetMove.Pitch) > 0.002f || NetLastAck != NetMove.Ack || Guns!=NetMove.Guns;
	if (bMoved || NetMoveT > 0.5f)
	{
		NetMoveT = 0.f;
		FRobotNetMove M;
		M.Loc = L; M.Vel = Vel; M.HullYaw = HullYaw; M.TorsoYaw = TorsoYaw; M.Pitch = Pitch;
		M.Time = Now; M.Ack = NetLastAck; M.bForced = DashT > 0.f || PounceT > 0.f;
		M.Guns=MoveTemp(Guns);
		NetMove = M;
	}

	// damage: packed, assigned only when it differs (the engine then sends just the changed fields)
	FRobotNetHealth H;
	H.PartHp.SetNumUninitialized(NetPartKeys.Num());
	H.PartFlags.SetNumUninitialized(NetPartKeys.Num());
	for (int32 i = 0; i < NetPartKeys.Num(); ++i)
	{
		const FRobotPart* P = Parts.Find(NetPartKeys[i]);
		uint8 F = 0;
		if (P)
		{
			if (P->bDestroyed) F |= 1;
			if (P->bDetached) F |= 2;
			for (const FRobotBurn& B : Burns) if (B.Key == P->Key && B.Tile == INDEX_NONE) { F |= 4; break; }
		}
		H.PartHp[i] = P ? Q255(P->Hp / FMath::Max(1.f, P->MaxHp)) : 0;
		H.PartFlags[i] = F;
	}
	H.TileHp.SetNumUninitialized(Tiles.Num());
	H.TileFlags.SetNumUninitialized(Tiles.Num());
	for (int32 i = 0; i < Tiles.Num(); ++i)
	{
		const FArmorTile& T = Tiles[i];
		uint8 F = (T.bAlive ? 1 : 0) | (T.bEra ? 2 : 0);
		for (const FRobotBurn& B : Burns) if (B.Tile == i) { F |= 4; break; }
		H.TileHp[i] = Q255(T.Hp / FMath::Max(1.f, T.MaxHp));
		H.TileFlags[i] = F;
	}
	H.GunHeat.SetNumUninitialized(Weapons.Num());
	H.GunFlags.SetNumUninitialized(Weapons.Num());
	for (int32 i = 0; i < Weapons.Num(); ++i)
	{
		H.GunHeat[i] = Q255(Weapons[i].HeatFraction());
		// Reuse the low seven flag bits for authoritative readiness without enlarging snapshots.
		H.GunFlags[i] = (Weapons[i].bThermalLocked ? 128 : 0) | uint8(FMath::RoundToInt(RobotWeaponReticles::Readiness(*this,&Weapons[i]).Fraction*127.f));
	}
	H.PilotHp = FMath::RoundToFloat(PilotHp * 10.f) / 10.f;
	H.PilotMax = PilotMax;
	H.Heat = Q255(Heat / FMath::Max(1.f, Stats.HeatCap));
	uint16 Bits = 0;
	auto Bit = [&Bits](int32 I, bool b) { if (b) Bits |= uint16(1u << I); };
	Bit(0, bDead); Bit(1, bKO); Bit(2, bOverheated); Bit(3, bSafe); Bit(4, OdT > 0.f); Bit(5, DashT > 0.f); Bit(6, FortT > 0.f);
	Bit(7, CloakT > 0.f); Bit(8, JamT > 0.f); Bit(9, PounceT > 0.f); Bit(10, RepT > 0.f);
	Bit(13, SpotT > 0.f); Bit(14, MarkT > 0.f); Bit(15, SlowT > 0.f);
	if (ModuleComp && ModuleComp->HasShield()) { Bit(11, ModuleComp->ShieldUp()); Bit(12, ModuleComp->IsShieldBroken()); H.ShieldHp = FMath::RoundToFloat(ModuleComp->ShieldHp); }
	H.Bits = Bits;
	H.SuperCd = Tenths(SuperCd);
	H.SuperBusy = Tenths(SuperBusy);
	H.SuperCharges = uint8(FMath::Clamp(SuperCharges, 0, 255));
	H.FxTurn = FxTurn;
	H.TallyDmg = FMath::RoundToInt(Tally.Dmg); H.TallyShots = Tally.Shots; H.TallyHits = Tally.Hits;
	H.TallyParts = uint16(Tally.Parts); H.TallyPlates = uint16(Tally.Plates); H.TallyRics = uint16(Tally.Rics); H.TallyDrones = uint16(Tally.Drones);
	H.Kills = uint16(Tally.Kills); H.Deaths = uint16(Tally.Deaths); H.Captures = uint16(Tally.Captures);
	{
		// the results table: whole seconds are enough, so these change at most once a second
		auto U16 = [](float V) { return uint16(FMath::Clamp(FMath::FloorToInt(V), 0, 65535)); };
		auto U8 = [](int32 V) { return uint8(FMath::Clamp(V, 0, 255)); };
		H.Assists = uint16(FMath::Clamp(Tally.Assists, 0, 65535));
		H.PointSec = U16(Tally.PointTime); H.ContestSec = U16(Tally.ContestTime);
		H.AliveSec = U16(Tally.AliveTime); H.CombatSec = U16(Tally.CombatTime);
		H.BestStreak = U8(Tally.BestStreak); H.BestChain = U8(Tally.BestChain);
		H.LastStanding = U8(Tally.LastStanding); H.HeldLine = U8(Tally.HeldLine);
		H.Feats = Tally.bFirstKill ? 1 : 0;
		H.DistanceM = U16(Tally.Distance); H.PursuitSec = U16(Tally.PursuitTime);
		H.NearPointSec = U16(Tally.NearPointTime); H.PressureSec = U16(Tally.PressureTime);
		H.Loot = uint16(FMath::Clamp(Tally.Loot, 0, 65535));
	}
	if (!(H == NetHealth)) NetHealth = MoveTemp(H);

	// the pilot's own mastery tallies: read once when the match ends, so twice a second is plenty
	NetMasteryT -= Dt;
	if (NetMasteryT <= 0.f && IsNetRemoteHuman())
	{
		NetMasteryT = 0.5f;
		TMap<FString, FRobotItemTally> Totals;
		MasteryTotals(Totals);
		TArray<FRobotNetTally> New;
		for (const TPair<FString, FRobotItemTally>& T : Totals)
		{
			FRobotNetTally& N = New.AddDefaulted_GetRef();
			N.Key = T.Key; N.Dmg = FMath::RoundToInt(T.Value.Dmg); N.Kills = uint16(FMath::Clamp(T.Value.Kills, 0, 65535));
		}
		New.Sort([](const FRobotNetTally& A, const FRobotNetTally& B) { return A.Key < B.Key; });
		if (New != NetMastery) NetMastery = MoveTemp(New);
	}
}

void ARobotPawn::NetResetPilot()
{
	// A guest who rejoins, or takes a seat another guest flew in this life, numbers its moves from 1 again: with the
	// old pilot's acknowledgement kept, ServerMoves would drop them until they passed it, minutes later (#3).
	NetLastAck = 0;
	NetBudget = 0.f;
	NetBudgetT = -1.f;
	NetForcedT = -1.f;
	// whoever flew it last (a guest, or the AI that held the seat) lets go of the triggers and the lock
	Input = FRobotInput();
	AimTarget = FRobotAimTarget();
}

void ARobotPawn::NetDropStaleInput()
{
	const float Now = GetWorld()->GetTimeSeconds();
	// the friend's game sends no moves while a dash or a pounce carries the robot (it follows the server instead)
	if (DashT > 0.f || PounceT > 0.f) NetForcedT = Now;
	// NetBudgetT is when the last batch of moves arrived (ServerMoves); none yet after a new pilot took over
	if (NetBudgetT < 0.f || Now - FMath::Max(NetBudgetT, NetForcedT) < NetStaleInputSeconds) return;
	Input = FRobotInput();
	AimTarget = FRobotAimTarget();
}

void ARobotPawn::ServerMoves_Implementation(const TArray<FRobotNetInput>& Moves)
{
	if (!IsNetRemoteHuman() || Parts.Num() == 0) return;
	// a client cannot run more simulation time than really passed (plus a small burst after a hitch)
	const float Now = GetWorld()->GetTimeSeconds();
	if (NetBudgetT < 0.f) NetBudgetT = Now;
	NetBudget = FMath::Min(NetBudget + (Now - NetBudgetT), 0.35f);
	NetBudgetT = Now;
	for (const FRobotNetInput& M : Moves)
	{
		if (!SeqNewer(M.Seq, NetLastAck) && NetLastAck != 0) continue;
		float Dt = FMath::Clamp(M.Dt, 0.f, 0.05f);
		Dt = FMath::Min(Dt, NetBudget);
		NetBudget -= Dt;
		NetApplyInput(M, true);
		if (auto* PC = Cast<ARobotPlayerController>(GetController()))
			FRobotPartLockTelemetry::Observe(*PC, Dt, Input.bPartLock ? AimTarget.Robot.Get() : nullptr, AimTarget.Key, Input.bPartLock);
		if (Dt > 0.f) { TimeAlive += 0.f; UpdateMovement(Dt); }
		NetLastAck = M.Seq;
		NetViewTime = M.ViewTime;
	}
}

void ARobotPawn::NetApplyInput(const FRobotNetInput& M, bool bServer)
{
	Input.Throttle = M.Throttle / 127.f;
	Input.Turn = M.Turn / 127.f;
	Input.Strafe = M.Strafe / 127.f;
	Input.bHasAim = (M.Buttons & 1) != 0;
	Input.Aim = M.Aim;
	Input.bFireL = (M.Buttons & 2) != 0;
	Input.bFireR = (M.Buttons & 4) != 0;
	Input.bFireS = (M.Buttons & 8) != 0;
	Input.bPartLock = (M.Buttons & 64) && (M.Buttons & 32) && Input.bHasAim;
	Input.PartLockVelocity = Input.bPartLock ? FRobotNetInput::BoundedPartLockVelocity(M.PartLockVelocity) : FVector::ZeroVector;
	if (!bServer) return;
	Input.bPartLock = false; Input.PartLockVelocity = FVector::ZeroVector;
	if (M.Buttons & 16) Input.bSuper = true; // kept until TickSuper uses it
	AimTarget = FRobotAimTarget();
	if (M.Buttons & 32)
		if (ARobotPawn* T = FRobotNet::RobotById(this, M.TargetId))
			if (T != this && T->NetPartKeys.IsValidIndex(M.TargetPart)) { AimTarget.Robot = T; AimTarget.Key = T->NetPartKeys[M.TargetPart]; }
	if ((M.Buttons & 64) && Input.bHasAim)
		if (ARobotPawn* T = AimTarget.Robot.Get(); T && T->Team != Team && !T->IsOut())
		{
			const FRobotPart* Part = T->Part(AimTarget.Key);
			const FName Key = AimTarget.Key;
			const bool bMajor = Key == TEXT("torso") || Key == TEXT("cockpit") || Key == TEXT("armL") || Key == TEXT("armR") || Key == TEXT("legL") || Key == TEXT("legR");
			if (bMajor && Part && !Part->bDestroyed && !Part->bDetached && Part->Hp > 0.f)
			{
				Input.bPartLock = true;
				Input.PartLockVelocity = FRobotNetInput::BoundedPartLockVelocity(M.PartLockVelocity);
			}
		}
}

// ------------------------------------------------------------------ client

FRobotNetInput ARobotPawn::NetMakeInput(float Dt)
{
	FRobotNetInput M;
	if (++NetSeq == 0) NetSeq = 1;
	M.Seq = NetSeq;
	M.Dt = FMath::RoundToInt(Dt * 10000.f) / 10000.f; // the same steps the wire uses, so both sides simulate the same frame
	M.Throttle = Q127(Input.Throttle); M.Turn = Q127(Input.Turn); M.Strafe = Q127(Input.Strafe);
	uint8 B = 0;
	if (Input.bHasAim) B |= 1;
	if (Input.bFireL) B |= 2;
	if (Input.bFireR) B |= 4;
	if (Input.bFireS) B |= 8;
	if (Input.bSuper) { B |= 16; Input.bSuper = false; }
	M.Aim = FVector(FMath::RoundToFloat(Input.Aim.X), FMath::RoundToFloat(Input.Aim.Y), FMath::RoundToFloat(Input.Aim.Z));
	if (const URobotNetSubsystem* Net = URobotNetSubsystem::Get(this)) M.ViewTime = Net->ViewTime();
	if (ARobotPawn* T = AimTarget.Robot.Get())
	{
		const int32 Pi = T->NetPartKeys.IndexOfByKey(AimTarget.Key);
		if (Pi != INDEX_NONE && FRobotNet::IdOf(T)) { B |= 32; M.TargetId = FRobotNet::IdOf(T); M.TargetPart = uint8(Pi); }
	}
	M.Buttons = B;
	if (Input.bPartLock && (B & 32))
	{
		M.Buttons |= 64;
		M.PartLockVelocity = FRobotNetInput::BoundedPartLockVelocity(Input.PartLockVelocity);
	}
	return M;
}

void ARobotPawn::NetClientTick(float Dt)
{
	if (!bNetBuilt) return;
	Dt = FMath::Min(Dt, 0.05f);
	TimeAlive += Dt;
	const bool bMine = IsLocallyControlled();
	if (bMine && !NetMove.bForced) NetPredict(Dt);
	else if (bMine) NetFollowServer(Dt);
	else NetInterpolate(Dt);
	if (bMine) if (const auto* War = ARobotWar::Find(this); War && War->UsesTeamCourtyards()) bSafe = War->IsShopProtected(this);
	NetCosmetics(Dt);
	UpdateDamageJoints(Dt);
	// correction smoothing: the body is where the simulation says, the model eases over from where it was
	if (Visual) Visual->SetRelativeLocation(Visual->GetRelativeLocation() - NetSmoothApplied);
	NetSmooth *= FMath::Exp(-12.f * Dt);
	if (NetSmooth.SizeSquared() < 0.25f) NetSmooth = FVector::ZeroVector;
	NetSmoothApplied = GetActorQuat().UnrotateVector(NetSmooth);
	// the walk is told where the model will be drawn this frame, so a planted foot stays put while the model eases over
	GaitShift = NetSmooth;
	SyncVisual(Dt);
	SyncVisual(Dt);
	if (Visual) Visual->SetRelativeLocation(Visual->GetRelativeLocation() + NetSmoothApplied);
	if (bMine) NetPredictFire(Dt);
}

void ARobotPawn::NetPredict(float Dt)
{
	// the controller has filled Input for this frame (it ticks before its pawn)
	FNetSavedMove& S = NetSaved.AddDefaulted_GetRef();
	S.In = NetMakeInput(Dt);
	S.SentAt = GetWorld()->GetTimeSeconds();
	NetApplyInput(S.In, false);
	if (S.In.Dt > 0.f) UpdateMovement(S.In.Dt);
	S.Loc = GetActorLocation();
	S.HullYaw = HullYaw;
	++NetUnsent;
	NetSendT += Dt;
	if (NetSendT >= 1.f / 60.f || NetUnsent >= 4)
	{
		NetSendT = 0.f;
		// the new moves, plus the two before them again: one lost packet never loses an input
		TArray<FRobotNetInput> Out;
		const int32 First = FMath::Max(0, NetSaved.Num() - NetUnsent - 2);
		for (int32 i = First; i < NetSaved.Num(); ++i) Out.Add(NetSaved[i].In);
		NetUnsent = 0;
		ServerMoves(Out);
	}
	if (NetSaved.Num() > 300) NetSaved.RemoveAt(0, NetSaved.Num() - 300);
}

void ARobotPawn::OnRep_NetMove()
{
	if (!bNetBuilt) return;
	if (URobotNetSubsystem* Net = URobotNetSubsystem::Get(this)) Net->NoteServerTime(NetMove.Time);
	if (IsLocallyControlled()) { NetReconcile(); return; }
	if (NetBuffer.Num() && NetMove.Time <= NetBuffer.Last().Time) return; // old or repeated
	NetBuffer.Add(NetMove);
	if (NetBuffer.Num() > 40) NetBuffer.RemoveAt(0, NetBuffer.Num() - 40);
}

void ARobotPawn::NetNoteShot(const FVector& At)
{
	UWorld* World = GetWorld();
	if (!World || GetNetMode() != NM_Client || !bNetBuilt || IsLocallyControlled()) return; // the owner stamps its own shots
	// the event says where the server's robot fired; this one is drawn a little in the past, so offsets from the body are compared
	const FVector Off = At - (NetMove.Time > 0.f ? NetMove.Loc : GetActorLocation());
	int32 Best = INDEX_NONE;
	double BestD = FMath::Square(400.0);
	for (int32 I = 0; I < Weapons.Num(); ++I)
	{
		const FRobotWeapon& W = Weapons[I];
		if (!W.Muzzle || RobotRotary::Spec(W.Fit).IsRotary()) continue; // a rotary gun's shots come with its spin (OnRep_NetRotary)
		const double D = FVector::DistSquared(W.Muzzle->GetComponentLocation() - GetActorLocation(), Off);
		if (D < BestD) { BestD = D; Best = I; }
	}
	if (Best != INDEX_NONE) Weapons[Best].LastShot = float(World->GetTimeSeconds());
}

void ARobotPawn::OnRep_NetRotary()
{
	if (!bNetBuilt || IsLocallyControlled()) return;
	for (int32 I = 0; I < Weapons.Num() && I < NetRotary.Num(); ++I)
	{
		FRobotWeapon& W = Weapons[I];
		if (!RobotRotary::Spec(W.Fit).IsRotary()) continue;
		const FRobotNetRotor& R = NetRotary[I];
		W.Rotary.Speed01 = R.Speed / 255.f;
		W.Rotary.PhaseDegrees = R.Phase * (360.f / 65535.f);
		W.Rotary.bDrive = R.bDrive;
		if (W.ShotSequence != R.ShotSequence && GetWorld()) W.LastShot = float(GetWorld()->GetTimeSeconds());
		W.ShotSequence = R.ShotSequence;
		if (const auto* Carriers = GunSpinners.Find(W.PartKey))
			for (const auto& Weak : *Carriers) if (USceneComponent* Carrier = Weak.Get())
				Carrier->SetRelativeRotation(FQuat(FVector::ForwardVector, FMath::DegreesToRadians(W.Rotary.PhaseDegrees)));
	}
}

void ARobotPawn::NetReconcile()
{
	if (NetMove.bForced) { NetSaved.Reset(); NetUnsent = 0; return; } // a dash or pounce: follow the server until it ends
	int32 Idx = INDEX_NONE;
	for (int32 i = 0; i < NetSaved.Num(); ++i) if (NetSaved[i].In.Seq == NetMove.Ack) { Idx = i; break; }
	if (Idx == INDEX_NONE)
	{
		// nothing of ours confirmed yet (just spawned): take the server's state if we are far off
		if (NetSaved.Num() == 0 && !GetActorLocation().Equals(NetMove.Loc, 50.f)) { SetActorLocation(NetMove.Loc); HullYaw = NetMove.HullYaw; TorsoYaw = NetMove.TorsoYaw; Vel = NetMove.Vel; }
		return;
	}
	if (URobotNetSubsystem* Net = URobotNetSubsystem::Get(this))
		Net->Rtt = FMath::Lerp(Net->Rtt, float(GetWorld()->GetTimeSeconds() - NetSaved[Idx].SentAt), 0.1f);
	const FNetSavedMove Acked = NetSaved[Idx];
	NetSaved.RemoveAt(0, Idx + 1);
	NetUnsent = FMath::Min(NetUnsent, NetSaved.Num());
	const bool bClose = Acked.Loc.Equals(NetMove.Loc, 2.f) && FMath::Abs(FMath::FindDeltaAngleRadians(Acked.HullYaw, NetMove.HullYaw)) < 0.01f;
	if (bClose) return;
	// mispredicted (a hit pushed us, a crash, a lag spike): restart from the server's state and replay what it has not seen
	const FVector Before = GetActorLocation();
	const FRobotInput Live = Input;
	SetActorLocation(NetMove.Loc);
	HullYaw = NetMove.HullYaw; TorsoYaw = NetMove.TorsoYaw; Pitch = NetMove.Pitch; Vel = NetMove.Vel;
	SetActorRotation(FRotator(0.f, FMath::RadiansToDegrees(HullYaw), 0.f));
	for (FNetSavedMove& S : NetSaved)
	{
		NetApplyInput(S.In, false);
		if (S.In.Dt > 0.f) UpdateMovement(S.In.Dt);
		S.Loc = GetActorLocation();
		S.HullYaw = HullYaw;
	}
	Input = Live;
	NetSmooth += Before - GetActorLocation();
	if (NetSmooth.Size() > 400.f) NetSmooth = FVector::ZeroVector; // too far to ease: just be there
}

void ARobotPawn::NetFollowServer(float Dt)
{
	const float K = 1.f - FMath::Exp(-18.f * Dt);
	const FVector Ahead = NetMove.Loc + NetMove.Vel * RD_M * FMath::Clamp(GetWorld()->GetTimeSeconds() - 0.f, 0.f, 0.f);
	SetActorLocation(FMath::Lerp(GetActorLocation(), Ahead, K));
	HullYaw += FMath::FindDeltaAngleRadians(HullYaw, NetMove.HullYaw) * K;
	TorsoYaw += FMath::FindDeltaAngleRadians(TorsoYaw, NetMove.TorsoYaw) * K;
	Pitch = PitchWant = NetMove.Pitch;
	Vel = NetMove.Vel;
	SetActorRotation(FRotator(0.f, FMath::RadiansToDegrees(HullYaw), 0.f));
	// keep the input queue empty while forced; the new moves start from here when it ends
	Input.bSuper = false;
}

void ARobotPawn::NetInterpolate(float Dt)
{
	const URobotNetSubsystem* Net = URobotNetSubsystem::Get(this);
	if (!Net || NetBuffer.Num() == 0) return;
	const float T = Net->ViewTime();
	FRobotNetMove S;
	if (T <= NetBuffer[0].Time) S = NetBuffer[0];
	else if (T >= NetBuffer.Last().Time)
	{
		// starved (packet loss): carry on along the last velocity for a moment, then wait
		S = NetBuffer.Last();
		const float Ex = FMath::Min(T - S.Time, 0.25f);
		S.Loc += FVector(S.Vel.X, S.Vel.Y, 0.f) * RD_M * Ex;
	}
	else
	{
		int32 i = 0;
		while (i < NetBuffer.Num() - 2 && NetBuffer[i + 1].Time < T) ++i;
		const FRobotNetMove& A = NetBuffer[i];
		const FRobotNetMove& B = NetBuffer[i + 1];
		const float K = FMath::Clamp((T - A.Time) / FMath::Max(0.001f, B.Time - A.Time), 0.f, 1.f);
		S = B;
		S.Loc = FMath::Lerp(A.Loc, B.Loc, K);
		S.Vel = FMath::Lerp(A.Vel, B.Vel, K);
		S.HullYaw = A.HullYaw + FMath::FindDeltaAngleRadians(A.HullYaw, B.HullYaw) * K;
		S.TorsoYaw = A.TorsoYaw + FMath::FindDeltaAngleRadians(A.TorsoYaw, B.TorsoYaw) * K;
		S.Pitch = FMath::Lerp(A.Pitch, B.Pitch, K);
		if(A.Guns.Num()==B.Guns.Num())for(int32 J=0;J<S.Guns.Num();++J)
			S.Guns[J]=FRobotNetGunPose::FromRotation(FMath::Lerp(A.Guns[J].Rotation(),B.Guns[J].Rotation(),K));
		// keep two states before the drawn time, drop older ones
		if (i > 1) NetBuffer.RemoveAt(0, i - 1);
	}
	HullYaw = FMath::UnwindRadians(S.HullYaw);
	TorsoYaw = FMath::UnwindRadians(S.TorsoYaw);
	Pitch = PitchWant = S.Pitch;
	Vel = S.Vel;
	SetActorLocationAndRotation(S.Loc, FRotator(0.f, FMath::RadiansToDegrees(HullYaw), 0.f));
	NetVisualGuns=MoveTemp(S.Guns);
	Input.bHasAim = false; // remote mount poses come from the same interpolated snapshot as the body
}

void ARobotPawn::OnRep_NetHealth(const FRobotNetHealth& Old)
{
	if (!bNetBuilt) return;
	NetApplyHealth(Old);
}

void ARobotPawn::NetApplyHealth(const FRobotNetHealth& Old)
{
	const FRobotNetHealth& H = NetHealth;
	const bool bWasDead = bDead, bWasKO = bKO;
	bDead = (H.Bits & 1) != 0;
	bKO = (H.Bits & 2) != 0;
	// burning parts and plates: kept as local burns (no damage on a client) for the flames and the tint
	TArray<FRobotBurn> NewBurns;
	auto AddBurn = [&NewBurns](FName Key, int32 Tile) { FRobotBurn B; B.Key = Key; B.Tile = Tile; B.T = 1e6f; NewBurns.Add(B); };
	for (int32 i = 0; i < NetPartKeys.Num() && i < H.PartFlags.Num(); ++i) if (H.PartFlags[i] & 4) AddBurn(NetPartKeys[i], INDEX_NONE);
	for (int32 i = 0; i < Tiles.Num() && i < H.TileFlags.Num(); ++i) if (H.TileFlags[i] & 4) AddBurn(Tiles[i].Zone, i);
	Burns = NewBurns;

	for (int32 i = 0; i < NetPartKeys.Num() && i < H.PartHp.Num() && i < H.PartFlags.Num(); ++i)
	{
		const FName Key = NetPartKeys[i];
		FRobotPart* P = Parts.Find(Key);
		if (!P) continue;
		const uint8 F = H.PartFlags[i];
		const bool bWasDestroyed = P->bDestroyed;
		P->Hp = H.PartHp[i] / 255.f * P->MaxHp;
		P->bDestroyed = (F & 1) != 0;
		if ((F & 2) && !P->bDetached) DetachPart(Key, bDead ? 2.2f : 1.f);
		if (P->Kind == ERobotPartKind::Cockpit && P->bDestroyed && !bWasDestroyed) OnCockpitBroken();
		TintPart(Key);
	}
	for (int32 i = 0; i < Tiles.Num() && i < H.TileHp.Num() && i < H.TileFlags.Num(); ++i)
	{
		FArmorTile& T = Tiles[i];
		const bool bAlive = (H.TileFlags[i] & 1) != 0;
		T.bEra = (H.TileFlags[i] & 2) != 0;
		if (!bAlive) { if (T.bAlive) BreakTile(i); continue; }
		T.Hp = H.TileHp[i] / 255.f * T.MaxHp;
		SetTileStage(i);
	}
	RobotWeaponHeatBudget::SyncResume(*this, URobotDuelDataSubsystem::D(this).Rules.OverheatResume);
	for (int32 i = 0; i < Weapons.Num() && i < H.GunHeat.Num() && i < H.GunFlags.Num(); ++i)
	{
		FRobotWeapon& W = Weapons[i];
		W.LocalHeat = H.GunHeat[i] / 255.f * W.ThermalProfile().Capacity;
		W.bThermalLocked = (H.GunFlags[i] & 128) != 0;
		// A locked gun with the latch on waits for its resume heat here too (it unlocks at once if already below).
		W.bHeatLatched = W.bThermalLocked && W.HeatResume > 0.f;
	}
	PilotHp = H.PilotHp;
	PilotMax = FMath::Max(1.f, H.PilotMax);
	Heat = H.Heat / 255.f * Stats.HeatCap;
	bOverheated = (H.Bits & 4) != 0;
	bSafe = (H.Bits & 8) != 0;
	auto Timer = [&H](int32 Bit, float& T) { T = (H.Bits & (1u << Bit)) ? FMath::Max(T, 0.5f) : 0.f; };
	Timer(4, OdT); Timer(5, DashT); Timer(6, FortT); Timer(8, JamT); Timer(9, PounceT); Timer(10, RepT);
	Timer(13, SpotT); Timer(14, MarkT); Timer(15, SlowT);
	if (const FSuperDef* Slam = SlowT > 0.f ? URobotDuelDataSubsystem::D(this).Supers.Find(TEXT("slam")) : nullptr) SlowMult = Slam->Slow; else SlowMult = 1.f;
	const bool bCloak = (H.Bits & (1u << 7)) != 0;
	if (bCloak && CloakT <= 0.f) { CloakT = 1.f; SetCloakLook(true); }
	else if (!bCloak && CloakT > 0.f) { CloakT = 0.f; SetCloakLook(false); }
	SuperCd = H.SuperCd / 10.f;
	SuperBusy = H.SuperBusy / 10.f;
	SuperCharges = H.SuperCharges;
	FxTurn = H.FxTurn;
	if (ModuleComp && ModuleComp->HasShield()) ModuleComp->NetShield(H.ShieldHp, (H.Bits & (1u << 11)) != 0, (H.Bits & (1u << 12)) != 0);
	Tally.Dmg = H.TallyDmg; Tally.Shots = H.TallyShots; Tally.Hits = H.TallyHits; Tally.Parts = H.TallyParts;
	Tally.Plates = H.TallyPlates; Tally.Rics = H.TallyRics; Tally.Drones = H.TallyDrones;
	Tally.Kills = H.Kills; Tally.Deaths = H.Deaths; Tally.Captures = H.Captures;
	Tally.Assists = H.Assists; Tally.PointTime = H.PointSec; Tally.ContestTime = H.ContestSec;
	Tally.AliveTime = H.AliveSec; Tally.CombatTime = H.CombatSec;
	Tally.BestStreak = H.BestStreak; Tally.BestChain = H.BestChain; Tally.LastStanding = H.LastStanding; Tally.HeldLine = H.HeldLine;
	Tally.bFirstKill = (H.Feats & 1) != 0;
	Tally.Distance = H.DistanceM; Tally.PursuitTime = H.PursuitSec; Tally.NearPointTime = H.NearPointSec; Tally.PressureTime = H.PressureSec; Tally.Loot = H.Loot;
	if (bDead && !bWasDead) { Burns.Reset(); OnDestroyed(); }
	else if (bKO && !bWasKO) { TArray<FName> Keys; Parts.GetKeys(Keys); for (const FName& K : Keys) TintPart(K); }
}

// ------------------------------------------------------------------ client: local effects from the replicated state

void ARobotPawn::NetCosmetics(float Dt)
{
	// dust behind a walking robot
	NetDustT -= Dt;
	if (!IsOut() && Vel.Size2D() > 1.5f && NetDustT <= 0.f)
	{
		NetDustT = 0.65f;
		if (auto* Air = URobotAtmosphereSubsystem::Get(this))
			Air->AddCloud(ERobotAerosol::Dust, GetActorLocation() - FVector(0.f, 0.f, HalfHeightM * RD_M - 35.f), Loadout.Legs == TEXT("tracks") ? 1.2f : 0.7f, 0.15f, 3.f, FVector(0.1f, 0.f, 0.05f));
	}
	// burning plates and parts
	for (const FRobotBurn& B : Burns)
	{
		AddSoot(B.Key, B.Tile, Dt);
		if (FMath::FRand() < Dt * 14.f)
			FRobotFx::BurningPart(this,B.Key,B.Tile);
	}
	// a wreck smoulders, wrecked parts trail smoke
	if (bDead)
	{
		if (FMath::FRand() < Dt * 7.f) FRobotFx::Smoke(this, TorsoPos() + FMath::VRand() * 60.f, 2.2f, 3.2f, 0.07f, FVector(0, 0, 2.2f));
		if (FMath::FRand() < Dt * 3.f) FRobotFx::BurningPart(this,TEXT("torso"),INDEX_NONE,1.3f);
	}
	else
		for (const TPair<FName, FRobotPart>& KV : Parts)
			if (KV.Value.bDestroyed && !KV.Value.bDetached && FMath::FRand() < Dt * 2.5f)
				FRobotFx::Smoke(this, PartPos(KV.Key), 1.1f, 1.8f, 0.1f, FVector(0, 0, 1.6f));
	// hot guns smoke, fusion guns spin and glow
	for (FRobotWeapon& W : Weapons)
	{
		W.HeatFxTime -= Dt;
		const FRobotPart* GunPart = Parts.Find(W.PartKey);
		if (!IsLocallyControlled())
		{
			const FRobotPart* MountPart = Parts.Find(FName(*W.Fit.Slot));
			const URobotCombatSubsystem* Combat = URobotCombatSubsystem::Get(this);
			const bool bOperational = Combat && Combat->bFighting && !IsOut() && !IsShopSafe() && GunPart && !GunPart->bDestroyed && !GunPart->bDetached
				&& (!MountPart || (!MountPart->bDestroyed && !MountPart->bDetached));
			UpdateRotaryWeapon(W, Dt, W.Rotary.bDrive, bOperational);
		}
		if (W.HeatFraction() > 0.75f && W.Muzzle && GunPart && !GunPart->bDestroyed && W.HeatFxTime <= 0.f)
		{
			W.HeatFxTime = 0.45f;
			FRobotFx::Smoke(this, W.ShotOrigin(), 0.35f, 0.8f, 0.4f, FVector(0.f, 0.f, 0.5f));
		}
		if (W.Fit.Def.FuseTier >= 2 || GunSpinners.Contains(W.PartKey)) TickFusedLook(W, Dt);
	}
	TickHeatCues(Dt); // the same steam, hiss and ready chirp as the host draws, from the replicated heat and locks
}

// ------------------------------------------------------------------ client: your own shots, drawn at once

void ARobotPawn::NetPredictFire(float Dt)
{
	const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	const bool bActive = C && C->bFighting && !IsOut() && !IsShopSafe() && JamT <= 0.f;
	const FSuperDef* Od = OdT > 0.f ? URobotDuelDataSubsystem::D(this).Supers.Find(TEXT("overdrive")) : nullptr;
	const FSuperDef* Fort=FortT>0.f?URobotDuelDataSubsystem::D(this).Supers.Find(TEXT("fortress")):nullptr;
	Heat=FMath::Max(0.f,Heat-Stats.Cooling*FxCooling*(Fort?Fort->Cooling:1.f)*Dt);
	RobotWeaponHeatBudget::SyncResume(*this, URobotDuelDataSubsystem::D(this).Rules.OverheatResume);
	NetGunCd.SetNumZeroed(Weapons.Num());
	NetGunSalvo.SetNumZeroed(Weapons.Num());
	NetGunSalvoT.SetNumZeroed(Weapons.Num());
	for (int32 i = 0; i < Weapons.Num(); ++i)
	{
		FRobotWeapon& W = Weapons[i];
		NetGunCd[i] -= Dt;
		const FRobotPart* P = Parts.Find(W.PartKey);
		const auto* Coolant=Stats.Mod(TEXT("coolant"));
		const float HealthCooling=P?FMath::Lerp(.35f,1.f,FMath::Clamp(P->Hp/FMath::Max(1.f,P->MaxHp),0.f,1.f)):1.f;
		W.CoolWeapon(Dt,FxCooling*HealthCooling*(Coolant?Coolant->S.Cooling:1.f)*(Fort?Fort->Cooling:1.f));
		const FRobotPart* MountPart = Parts.Find(FName(*W.Fit.Slot));
		const bool bOperational = C && C->bFighting && !IsOut() && !IsShopSafe() && P && !P->bDestroyed && !P->bDetached
			&& (!MountPart || (!MountPart->bDestroyed && !MountPart->bDetached));
		const bool bTrigger = W.Group == 'L' ? Input.bFireL : W.Group == 'R' ? Input.bFireR : Input.bFireS;
		UpdateRotaryWeapon(W, Dt, bTrigger && JamT <= 0.f && W.HasShotHeatRoom(W.ThermalProfile().Capacity/255.f) && RobotWeaponHeatBudget::CoreRoom(*this, W, false, Stats.HeatCap/255.f), bOperational);
		if (!W.Muzzle || !bOperational) { NetGunSalvo[i] = 0; continue; }
		bool FiredSalvo=false;
		if (NetGunSalvo[i] > 0)
		{
			NetGunSalvoT[i] -= Dt;
			if (!bActive) NetGunSalvo[i] = 0;
			else if(W.HasShotHeatRoom(W.ThermalProfile().Capacity/255.f) && W.RecoveryLeft<=0.f && NetGunSalvoT[i] <= 0.f) { NetFireLook(W);W.AddShotHeat();FiredSalvo=true; --NetGunSalvo[i]; NetGunSalvoT[i] = W.Fit.Def.SalvoGap; }
		}
		const FRobotRotarySpec Rotor = RobotRotary::Spec(W.Fit);
		// Match authority's tolerance for roundoff at exact frame divisors, without changing other weapon cadence.
		const float CooldownTolerance = Rotor.IsRotary() ? 1.e-6f : 0.f;
		if (!bActive || !bTrigger || !W.Rotary.IsReady(Rotor) || FiredSalvo || NetGunSalvo[i]>0 || !W.HasShotHeatRoom(W.ThermalProfile().Capacity/255.f) || !RobotWeaponHeatBudget::CoreRoom(*this,W,false,Stats.HeatCap/255.f) || W.RecoveryLeft>0.f || NetGunCd[i] > CooldownTolerance) continue;
		const float Cd = 1.f / FMath::Max(0.01f, W.Fit.Def.FireRate * (Od ? Od->Fire : 1.f) * (Rotor.IsRotary() ? W.Rotary.Speed01 : 1.f));
		NetGunCd[i] = W.Fit.Def.IsEnergy() ? FMath::Max(Cd, W.ThermalProfile().Recovery) : Cd;
		NetFireLook(W);
		W.AddShotHeat();
		Heat=FMath::Min(Stats.HeatCap,Heat+RobotWeaponHeatBudget::CoreCost(*this,W));
		NetGunSalvo[i] = W.Fit.Def.Salvo - 1;
		NetGunSalvoT[i] = W.Fit.Def.SalvoGap;
	}
}

void ARobotPawn::NetFireLook(FRobotWeapon& W)
{
	const FWeaponDef& D = W.Fit.Def;
	const FVector O = W.ShotOrigin();
	const FVector Base = W.ShotDirection();
	const float SpreadK = FMath::Max(0.7f, 1.45f - 0.15f * W.Fit.Grade - 0.06f * W.Fit.Level);
	for (int32 p = 0; p < FMath::Max(1, D.Pellets); ++p)
	{
		const FVector Dir = Spread(Base, D.Spread * SpreadK * DEG * (D.bHold ? 0.35f : 1.f));
		if (D.IsHitscan()) { NetPredictHitscan(D, O, Dir); continue; }
		FActorSpawnParameters SP;
		SP.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ARobotProjectile* Pr = GetWorld()->SpawnActor<ARobotProjectile>(ARobotProjectile::StaticClass(), O, Dir.Rotation(), SP);
		if (!Pr) continue;
		FRobotShot Shot;
		Shot.Def = D; Shot.WeaponKey = W.PartKey; Shot.Mk = W.Fit.Level + 1;
		Pr->bCosmetic = true;
		Pr->Init(this, Shot, O, Dir);
		if ((D.bGuided || Stats.Mod(TEXT("guidance"))) && AimTarget.IsSet() && D.Kind != TEXT("flame"))
			Pr->SetHoming(AimTarget.Robot.Get(), AimTarget.Key, D.IsSplashy() ? 75.f : 40.f, FMath::Cos(65.f * DEG));
	}
	PlayShotLook(W, O, Base);
	if (D.bHold)
	{
		// this client draws its own beam, so it also runs its sound; the spot's heat is estimated from how still it stays
		FHitResult Hit;
		const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
		const bool bHit = C && C->FirstHit(O, Base, D.Range, this, Hit);
		const bool bMetal = bHit && (Cast<ARobotPawn>(Hit.GetActor()) || (Hit.GetComponent() && Hit.GetComponent()->ComponentHasTag(TEXT("Metal"))));
		FRobotSound::Beam(this, int32(&W - Weapons.GetData()), W.Fit.Level, D.HoldTime, D.FuseTier >= 1, O, bHit ? FVector(Hit.ImpactPoint) : O + Base * D.Range * RD_M, bHit, bMetal);
	}
	W.LastShot = float(GetWorld()->GetTimeSeconds());
	++W.ShotSequence;
}

void ARobotPawn::NetPredictHitscan(const FWeaponDef& D, const FVector& O, const FVector& Dir)
{
	const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!C) return;
	FHitResult Hit;
	const bool bHit = C->FirstHit(O, Dir, D.Range, this, Hit);
	const FVector End = bHit ? FVector(Hit.ImpactPoint) : O + Dir * D.Range * RD_M;
	if (FRobotWeaponFx::Hitscan(this, D, O, End, bHit, Hit)) return; // a fusion gun draws its own shot
	const FLinearColor Col = URobotDuelDataSubsystem::HexColor(D.Col, D.Kind == TEXT("rail") ? FLinearColor(0.62f, 0.89f, 1.f) : D.Kind == TEXT("arc") ? FLinearColor(0.78f, 0.66f, 1.f) : FLinearColor(1.f, 0.35f, 0.29f));
	if (D.Kind == TEXT("rail"))
	{
		FRobotFx::Beam(this, O, End, Col, 0.16f * (D.bHeavy ? 1.5f : 1.f), 0.35f);
		FRobotFx::Beam(this, O, End, FLinearColor::White, 0.05f, 0.2f);
	}
	else if (D.Kind == TEXT("arc"))
	{
		const int32 N = FMath::Max(3, FMath::RoundToInt(FVector::Dist(O, End) / (2.2f * RD_M)));
		FVector Prev = O;
		for (int32 i = 1; i <= N; ++i)
		{
			FVector P = FMath::Lerp(O, End, float(i) / N);
			if (i < N) P += FMath::VRand() * 40.f;
			FRobotFx::Beam(this, Prev, P, Col, D.BoltW > 0.f ? D.BoltW : 0.07f, 0.12f);
			Prev = P;
		}
	}
	else FRobotFx::Beam(this, O, End, Col, D.BeamW > 0.f ? D.BeamW : 0.09f, D.bHold ? 0.06f : 0.12f);
}
