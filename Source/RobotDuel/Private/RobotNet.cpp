#include "RobotNet.h"

#include "RobotPawn.h"
#include "RobotProjectile.h"
#include "RobotCombat.h"
#include "RobotFx.h"
#include "RobotScars.h"
#include "RobotWeaponFx.h"
#include "RobotPlasmaFx.h"
#include "RobotSound.h"
#include "RobotModules.h"
#include "RobotArena.h"
#include "RobotVillageScenery.h"
#include "RobotAtmosphere.h"
#include "RobotDuelData.h"
#include "RobotPlayerController.h"
#include "Engine/World.h"
#include "Engine/NetDriver.h"
#include "Engine/NetConnection.h"
#include "GameFramework/PlayerController.h"
#include "Components/PrimitiveComponent.h"
#include "Math/Float16.h"
#include "EngineUtils.h"

int32 FRobotNet::Depth = 0;
int32 FRobotNet::Mute = 0;
TWeakObjectPtr<ARobotPawn> FRobotNet::FireSource;
float FRobotNet::ForwardTime = 0.f;
bool FRobotNet::bReplaying = false;

namespace
{
	UWorld* WorldOf(const UObject* W) { return W ? W->GetWorld() : nullptr; }

	/** Shot visuals the firing robot's own client already drew. */
	bool IsShotEvent(const FRobotNetEvent& E)
	{
		switch (E.Type)
		{
		case ERobotNetEv::Muzzle: case ERobotNetEv::GunMuzzle: case ERobotNetEv::Beam: case ERobotNetEv::GunHitscan: case ERobotNetEv::Proj: return true;
		case ERobotNetEv::SndPlay: return E.Str.StartsWith(TEXT("fire_"));
		case ERobotNetEv::SndBeam: return true;
		default: return false;
		}
	}

	void SerHalf(FArchive& Ar, float& V)
	{
		FFloat16 H;
		if (Ar.IsSaving()) H = FFloat16(V);
		Ar << H;
		if (Ar.IsLoading()) V = H.GetFloat();
	}

	uint16 PackAngle(float Rad) { return uint16(FMath::Clamp(FMath::RoundToInt((FMath::UnwindRadians(Rad) / (2.f * PI) + 0.5f) * 65535.f), 0, 65535)); }
	float UnpackAngle(uint16 Q) { return (float(Q) / 65535.f - 0.5f) * 2.f * PI; }
}

// ------------------------------------------------------------------ wire formats

bool FRobotNetEvent::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = true;
	uint32 T = uint32(Type), M = Mask, Fl = Flags;
	Ar.SerializeInt(T, uint32(ERobotNetEv::Count) + 1);
	Ar.SerializeInt(M, 4096);
	Ar.SerializeInt(Fl, 32);
	if (Ar.IsLoading()) { Type = ERobotNetEv(T); Mask = uint16(M); Flags = uint8(Fl); }
	if (Mask & MA) bOutSuccess &= SerializePackedVector<10, 24>(A, Ar);
	if (Mask & MB) bOutSuccess &= SerializePackedVector<10, 24>(B, Ar);
	if (Mask & MN) bOutSuccess &= SerializeFixedVector<1, 16>(N, Ar);
	for (int32 i = 0; i < 4; ++i) if (Mask & (MF0 << i)) SerHalf(Ar, F[i]);
	if (Mask & MCol) { SerHalf(Ar, Col.R); SerHalf(Ar, Col.G); SerHalf(Ar, Col.B); if (Ar.IsLoading()) Col.A = 1.f; }
	if (Mask & MStr) Ar << Str;
	if (Mask & MU) Ar << U;
	if (Mask & MU2) Ar << U2;
	if (Mask & MSrc) { Ar << Src; Ar << Src2; }
	return true;
}

int32 FRobotNetEvent::Priority() const
{
	switch (Type)
	{
	case ERobotNetEv::Log: case ERobotNetEv::Proj: case ERobotNetEv::ProjEnd: case ERobotNetEv::Blast: case ERobotNetEv::BlastAt:
	case ERobotNetEv::SmokeScreen: case ERobotNetEv::GunBlast: case ERobotNetEv::Break: case ERobotNetEv::House:
	case ERobotNetEv::TreeFire:
		return 0;
	case ERobotNetEv::Muzzle: case ERobotNetEv::GunMuzzle: case ERobotNetEv::Beam: case ERobotNetEv::GunHitscan: case ERobotNetEv::Float:
	case ERobotNetEv::RobotMark: case ERobotNetEv::GunImpact: case ERobotNetEv::Flash: case ERobotNetEv::PlasmaSplat:
	case ERobotNetEv::SndBeam: case ERobotNetEv::ShieldHit:
		return 1;
	case ERobotNetEv::SndPlay: return F[1] >= 200.f ? 0 : 1;
	default: return 2;
	}
}

float FRobotNetEvent::CullCm() const
{
	switch (Type)
	{
	case ERobotNetEv::Sparks: case ERobotNetEv::ImpactDebris: case ERobotNetEv::WorldImpact: case ERobotNetEv::Smoke: case ERobotNetEv::Fire:
	case ERobotNetEv::Scorch: case ERobotNetEv::RobotKick: case ERobotNetEv::Aerosol:
		return 12000.f;
	case ERobotNetEv::Float: case ERobotNetEv::RobotMark: case ERobotNetEv::GunImpact: case ERobotNetEv::Muzzle: case ERobotNetEv::GunMuzzle:
	case ERobotNetEv::PlasmaSplat: case ERobotNetEv::ShieldHit:
		return 20000.f;
	case ERobotNetEv::SndPlay: return FMath::Max(2000.f, F[1] * 100.f);
	case ERobotNetEv::SndBeam: return 10000.f; // the hum carries 90 m
	default: return 0.f; // blasts, beams, rounds, log: always
	}
}

int32 FRobotNetEvent::WireBytes() const
{
	int32 Bytes = 3;
	if (Mask & MA) Bytes += 9;
	if (Mask & MB) Bytes += 9;
	if (Mask & MN) Bytes += 6;
	for (int32 i = 0; i < 4; ++i) if (Mask & (MF0 << i)) Bytes += 2;
	if (Mask & MCol) Bytes += 6;
	if (Mask & MStr) Bytes += 4 + Str.Len();
	if (Mask & MU) Bytes += 2;
	if (Mask & MU2) Bytes += 1;
	if (Mask & MSrc) Bytes += 2;
	return Bytes;
}

FVector FRobotNetInput::BoundedPartLockVelocity(const FVector& Velocity)
{
	return Velocity.ContainsNaN() ? FVector::ZeroVector : Velocity.GetClampedToMaxSize(100.);
}

bool FRobotNetInput::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = true;
	Ar << Seq;
	uint16 Q = Ar.IsSaving() ? uint16(FMath::Clamp(FMath::RoundToInt(Dt * 10000.f), 0, 65535)) : 0;
	Ar << Q;
	if (Ar.IsLoading()) Dt = Q / 10000.f;
	Ar << Throttle; Ar << Turn; Ar << Strafe; Ar << Buttons;
	if (Buttons & 1) bOutSuccess &= SerializePackedVector<1, 24>(Aim, Ar);
	Ar << ViewTime;
	if (Buttons & 32) { Ar << TargetId; Ar << TargetPart; }
	if (Buttons & 64)
	{
		FVector Motion = Ar.IsSaving() ? BoundedPartLockVelocity(PartLockVelocity) : FVector::ZeroVector;
		bOutSuccess &= SerializePackedVector<100, 20>(Motion, Ar);
		if (Ar.IsLoading()) PartLockVelocity = BoundedPartLockVelocity(Motion);
	}
	else if (Ar.IsLoading()) PartLockVelocity = FVector::ZeroVector;
	return true;
}

bool FRobotNetMove::NetSerialize(FArchive& Ar, UPackageMap* Map, bool& bOutSuccess)
{
	bOutSuccess = SerializePackedVector<10, 24>(Loc, Ar);
	bOutSuccess &= SerializePackedVector<100, 22>(Vel, Ar);
	uint16 H = PackAngle(HullYaw), T = PackAngle(TorsoYaw), P = PackAngle(Pitch);
	Ar << H; Ar << T; Ar << P;
	if (Ar.IsLoading()) { HullYaw = UnpackAngle(H); TorsoYaw = UnpackAngle(T); Pitch = UnpackAngle(P); }
	Ar << Time;
	Ar << Ack;
	uint8 F = bForced ? 1 : 0;
	Ar.SerializeBits(&F, 1);
	if (Ar.IsLoading()) bForced = (F & 1) != 0;
	uint32 Count=Ar.IsSaving()?FMath::Min(Guns.Num(),FRobotNetGunPose::MaxGuns):0;
	Ar.SerializeInt(Count,FRobotNetGunPose::MaxGuns+1);
	if(Ar.IsLoading())Guns.SetNum(Count);
	for(uint32 I=0;I<Count;++I){Ar<<Guns[I].Pitch;Ar<<Guns[I].Yaw;}
	bOutSuccess&=!Ar.IsError();
	return true;
}

// ------------------------------------------------------------------ helpers

bool FRobotNet::IsClient(const UObject* W)
{
	const UWorld* World = WorldOf(W);
	return World && World->GetNetMode() == NM_Client;
}

bool FRobotNet::IsOnline(const UObject* W)
{
	const UWorld* World = WorldOf(W);
	if (!World) return false;
	const ENetMode M = World->GetNetMode();
	return M == NM_Client || M == NM_ListenServer || M == NM_DedicatedServer;
}

bool FRobotNet::HasRemotes(const UObject* W)
{
	const UWorld* World = WorldOf(W);
	if (!World) return false;
	const ENetMode M = World->GetNetMode();
	if (M != NM_ListenServer && M != NM_DedicatedServer) return false;
	const UNetDriver* Driver = World->GetNetDriver();
	return Driver && Driver->ClientConnections.Num() > 0;
}

bool FRobotNet::ShouldRecord(const UObject* W)
{
	return Depth == 0 && Mute == 0 && !bReplaying && HasRemotes(W);
}

void FRobotNet::Record(const UObject* W, FRobotNetEvent&& E, bool bReliable)
{
	URobotNetSubsystem* S = URobotNetSubsystem::Get(W);
	if (!S) return;
	if (ARobotPawn* Gun = FireSource.Get())
		if (IsShotEvent(E)) { E.SetFlag(FRobotNetEvent::FFire, true); E.Src = IdOf(Gun); E.Mask |= FRobotNetEvent::MSrc; }
	S->Add(MoveTemp(E), bReliable);
}

uint8 FRobotNet::IdOf(const ARobotPawn* R)
{
	return R ? R->NetSpawn.NetId : 0;
}

ARobotPawn* FRobotNet::RobotById(const UObject* W, uint8 Id)
{
	const URobotNetSubsystem* S = Id ? URobotNetSubsystem::Get(W) : nullptr;
	return S ? S->Robot(Id) : nullptr;
}

void FRobotNet::PackWeapon(const UObject* W, const FWeaponDef& D, FRobotNetEvent& E)
{
	static TMap<FString, FString> NameToId;
	static const FRobotDuelData* Built = nullptr;
	const FRobotDuelData& Data = URobotDuelDataSubsystem::D(W);
	if (Built != &Data || NameToId.Num() == 0)
	{
		NameToId.Reset();
		for (const TPair<FString, FWeaponDef>& KV : Data.Weapons) NameToId.Add(KV.Value.Name, KV.Key);
		Built = &Data;
	}
	if (const FString* Id = NameToId.Find(D.Name))
		if (const FWeaponDef* C = Data.Weapons.Find(*Id))
			if (C->Kind == D.Kind && C->Fx == D.Fx && FMath::IsNearlyEqual(C->Speed, D.Speed) && C->bHunter == D.bHunter)
			{
				E.SetStr(*Id);
				return;
			}
	// not a catalogue gun (superpowers, bomblets, drones): its look, field by field
	E.SetStr(FString::Printf(TEXT("~%s|%s|%s|%s|%s|%d|%g|%g|%g|%g|%g|%d|%d|%g|%g|%d"), *D.Kind, *D.Fx, *D.Col, *D.Tracer, *D.Blast, D.FuseTier,
		D.Size, D.Damage, D.Speed, D.Drop, D.Splash, D.bHunter ? 1 : 0, D.bHeavy ? 1 : 0, D.Range, D.BeamW, D.Pellets));
}

FWeaponDef FRobotNet::UnpackWeapon(const UObject* W, const FRobotNetEvent& E)
{
	const FRobotDuelData& Data = URobotDuelDataSubsystem::D(W);
	if (!E.Str.StartsWith(TEXT("~")))
	{
		if (const FWeaponDef* C = Data.Weapons.Find(E.Str)) return *C;
		return FWeaponDef();
	}
	TArray<FString> P;
	E.Str.Mid(1).ParseIntoArray(P, TEXT("|"), false);
	FWeaponDef D;
	auto Fl = [&](int32 I, float Def) { return P.IsValidIndex(I) ? FCString::Atof(*P[I]) : Def; };
	if (P.IsValidIndex(0)) D.Kind = P[0];
	if (P.IsValidIndex(1)) D.Fx = P[1];
	if (P.IsValidIndex(2)) D.Col = P[2];
	if (P.IsValidIndex(3)) D.Tracer = P[3];
	if (P.IsValidIndex(4)) D.Blast = P[4];
	D.FuseTier = FMath::RoundToInt(Fl(5, 0.f));
	D.Size = Fl(6, 0.f); D.Damage = Fl(7, 1.f); D.Speed = Fl(8, 0.f); D.Drop = Fl(9, 0.f); D.Splash = Fl(10, 0.f);
	D.bHunter = Fl(11, 0.f) > 0.5f; D.bHeavy = Fl(12, 0.f) > 0.5f; D.Range = Fl(13, 40.f); D.BeamW = Fl(14, 0.f);
	D.Pellets = FMath::Max(1, FMath::RoundToInt(Fl(15, 1.f)));
	D.Name = D.Kind;
	return D;
}

FHitResult FRobotNet::MakeHit(const UObject* W, const FVector& Point, const FVector& Normal)
{
	FHitResult H;
	const FVector Nn = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	UWorld* World = WorldOf(W);
	if (World)
	{
		FCollisionQueryParams Q(SCENE_QUERY_STAT(RobotNetHit), true);
		if (World->LineTraceSingleByChannel(H, Point + Nn * 15.f, Point - Nn * 25.f, ECC_Visibility, Q) && FVector::DistSquared(H.ImpactPoint, Point) < 40.f * 40.f)
			return H;
	}
	H = FHitResult();
	H.bBlockingHit = true;
	H.ImpactPoint = H.Location = Point;
	H.ImpactNormal = H.Normal = Nn;
	H.TraceStart = Point + Nn * 15.f;
	H.TraceEnd = Point - Nn * 25.f;
	H.Time = 0.5f;
	return H;
}

// ------------------------------------------------------------------ subsystem

URobotNetSubsystem* URobotNetSubsystem::Get(const UObject* WorldContext)
{
	UWorld* W = WorldOf(WorldContext);
	return W ? W->GetSubsystem<URobotNetSubsystem>() : nullptr;
}

void URobotNetSubsystem::Add(FRobotNetEvent&& E, bool bReliable)
{
	if (Pending.Num() > 4000) Pending.RemoveAt(0, 1000); // nobody is listening for a while: keep the newest
	FPending& P = Pending.AddDefaulted_GetRef();
	P.E = MoveTemp(E);
	P.bReliable = bReliable;
}

uint8 URobotNetSubsystem::AssignId(ARobotPawn* R)
{
	for (int32 n = 0; n < 250; ++n)
	{
		NextId = NextId >= 250 ? 1 : NextId + 1;
		const TWeakObjectPtr<ARobotPawn>* Cur = Ids.Find(NextId);
		if (!Cur || !Cur->IsValid()) { Ids.Add(NextId, R); return NextId; }
	}
	return 0;
}

void URobotNetSubsystem::Register(ARobotPawn* R, uint8 Id)
{
	if (Id) Ids.Add(Id, R);
}

void URobotNetSubsystem::Unregister(ARobotPawn* R)
{
	for (auto It = Ids.CreateIterator(); It; ++It) if (It->Value.Get() == R || !It->Value.IsValid()) It.RemoveCurrent();
	Poses.Remove(R);
}

ARobotPawn* URobotNetSubsystem::Robot(uint8 Id) const
{
	const TWeakObjectPtr<ARobotPawn>* R = Ids.Find(Id);
	return R ? R->Get() : nullptr;
}

void URobotNetSubsystem::ResetMatch()
{
	for (auto& KV : ClientProjectiles) if (ARobotProjectile* P = KV.Value.Get()) P->Destroy();
	ClientProjectiles.Reset();
	Poses.Reset();
	SentProps.Reset();
	PropTargets.Reset();
}

void URobotNetSubsystem::Tick(float Dt)
{
	UWorld* W = GetWorld();
	if (!W) return;
	const ENetMode Mode = W->GetNetMode();
	if (Mode == NM_ListenServer || Mode == NM_DedicatedServer)
	{
		RecordPoses();
		if (!FRobotNet::HasRemotes(this)) { Pending.Reset(); return; }
		FlushT += Dt; PropT += Dt;
		if (FlushT >= 1.f / 30.f) { FlushT = 0.f; Flush(); }
		if (PropT >= 0.1f) { PropT = 0.f; SyncProps(); }
		return;
	}
	if (Mode != NM_Client) { Pending.Reset(); return; }
	// client: follow the server's crates and barrels
	ARobotArena* Arena = ARobotArena::Find(this);
	if (!Arena) return;
	const TArray<TObjectPtr<AActor>>& Props = Arena->NetProps();
	const float K = 1.f - FMath::Exp(-12.f * Dt);
	for (int32 i = 0; i < PropTargets.Num() && i < Props.Num(); ++i)
	{
		AActor* A = Props[i];
		const FPropFollow& T = PropTargets[i];
		if (!IsValid(A) || !T.bHas) continue;
		A->SetActorLocationAndRotation(FMath::Lerp(A->GetActorLocation(), T.Loc, K), FQuat::Slerp(A->GetActorQuat(), T.Rot, K));
	}
	for (auto It = ClientProjectiles.CreateIterator(); It; ++It) if (!It->Value.IsValid()) It.RemoveCurrent();
}

void URobotNetSubsystem::Flush()
{
	UWorld* W = GetWorld();
	if (!W || Pending.Num() == 0) return;
	for (FConstPlayerControllerIterator It = W->GetPlayerControllerIterator(); It; ++It)
	{
		ARobotPlayerController* PC = Cast<ARobotPlayerController>(It->Get());
		if (!PC || PC->IsLocalController() || !PC->GetNetConnection()) continue;
		const ARobotPawn* Mine = Cast<ARobotPawn>(PC->GetPawn());
		const uint8 Own = FRobotNet::IdOf(Mine);
		// a spectator sees and hears the fight round the robot it follows (ServerWatchRobot), not round its own wreck
		const ARobotPawn* Seen = (!Mine || Mine->IsOut()) && PC->NetWatched.IsValid() ? PC->NetWatched.Get() : Mine;
		const bool bEye = Seen != nullptr;
		const FVector Eye = Seen ? Seen->GetActorLocation() : FVector::ZeroVector;
		TArray<FRobotNetEvent> Rel;
		TArray<const FRobotNetEvent*> Cand;
		for (const FPending& P : Pending)
		{
			if (P.bReliable) { Rel.Add(P.E); continue; }
			if (Own && P.E.Flag(FRobotNetEvent::FFire) && P.E.Src == Own) continue; // the owner drew this shot itself
			const float Cull = P.E.CullCm();
			if (bEye && Cull > 0.f && (P.E.Mask & FRobotNetEvent::MA) && FVector::DistSquared(P.E.A, Eye) > Cull * Cull) continue;
			Cand.Add(&P.E);
		}
		Cand.StableSort([](const FRobotNetEvent& A, const FRobotNetEvent& B) { return A.Priority() < B.Priority(); });
		// up to three packets a flush; the third only carries must-arrive events
		TArray<FRobotNetEvent> Batch;
		int32 Bytes = 0, Sent = 0;
		for (const FRobotNetEvent* E : Cand)
		{
			if (Sent >= 2 && E->Priority() > 0) break;
			if (Sent >= 3) break;
			const int32 B = E->WireBytes();
			if (Bytes + B > 900 && Batch.Num())
			{
				PC->ClientNetEvents(Batch);
				Batch.Reset(); Bytes = 0; ++Sent;
				if (Sent >= 3 || (Sent >= 2 && E->Priority() > 0)) break;
			}
			Batch.Add(*E);
			Bytes += B;
		}
		if (Batch.Num() && Sent < 3) PC->ClientNetEvents(Batch);
		if (Rel.Num()) PC->ClientNetEventsReliable(Rel);
	}
	Pending.Reset();
}

void URobotNetSubsystem::SyncProps()
{
	ARobotArena* Arena = ARobotArena::Find(this);
	if (!Arena) return;
	const TArray<TObjectPtr<AActor>>& Props = Arena->NetProps();
	static double LastFull = 0.;
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bFull = Now - LastFull > 2.0;
	if (bFull) LastFull = Now;
	if (SentProps.Num() != Props.Num()) { SentProps.SetNum(Props.Num()); for (int32 i = 0; i < SentProps.Num(); ++i) { SentProps[i].Idx = uint16(i); SentProps[i].Loc = FVector(1e7f); } }
	TArray<FRobotNetProp> Out;
	for (int32 i = 0; i < Props.Num(); ++i)
	{
		AActor* A = Props[i];
		FRobotNetProp& S = SentProps[i];
		S.Idx = uint16(i);
		const bool bGone = !IsValid(A) || A->IsActorBeingDestroyed() || A->IsHidden();
		if (bGone)
		{
			if (!S.bGone || bFull) { S.bGone = true; Out.Add(S); }
			continue;
		}
		const FVector L = A->GetActorLocation();
		const FRotator R = A->GetActorRotation();
		if (S.bGone || bFull || FVector::DistSquared(L, S.Loc) > 4.f || !R.Equals(S.Rot, 1.f))
		{
			S.bGone = false; S.Loc = L; S.Rot = R;
			Out.Add(S);
		}
	}
	if (!Out.Num()) return;
	for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
		if (ARobotPlayerController* PC = Cast<ARobotPlayerController>(It->Get()))
			if (!PC->IsLocalController() && PC->GetNetConnection())
				for (int32 Start = 0; Start < Out.Num(); Start += 40)
					PC->ClientNetProps(TArray<FRobotNetProp>(Out.GetData() + Start, FMath::Min(40, Out.Num() - Start)));
}

void URobotNetSubsystem::ApplyProps(const TArray<FRobotNetProp>& In)
{
	ARobotArena* Arena = ARobotArena::Find(this);
	if (!Arena) return;
	const TArray<TObjectPtr<AActor>>& Props = Arena->NetProps();
	if (PropTargets.Num() < Props.Num()) PropTargets.SetNum(Props.Num());
	for (const FRobotNetProp& P : In)
	{
		if (!Props.IsValidIndex(P.Idx)) continue;
		AActor* A = Props[P.Idx];
		if (!IsValid(A)) continue;
		if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(A->GetRootComponent())) if (Prim->IsSimulatingPhysics()) Prim->SetSimulatePhysics(false);
		FPropFollow& T = PropTargets[P.Idx];
		if (P.bGone) { A->SetActorHiddenInGame(true); A->SetActorEnableCollision(false); T.bHas = false; continue; }
		if (A->IsHidden()) { A->SetActorHiddenInGame(false); A->SetActorEnableCollision(true); }
		T.Loc = P.Loc; T.Rot = P.Rot.Quaternion();
		if (!T.bHas || FVector::DistSquared(A->GetActorLocation(), T.Loc) > 500.f * 500.f) A->SetActorLocationAndRotation(T.Loc, T.Rot);
		T.bHas = true;
	}
}

// ------------------------------------------------------------------ lag compensation

void URobotNetSubsystem::RecordPoses()
{
	const float Now = GetWorld()->GetTimeSeconds();
	for (auto& KV : Ids)
	{
		ARobotPawn* R = KV.Value.Get();
		if (!R) continue;
		TArray<FRobotPoseSample>& H = Poses.FindOrAdd(R);
		FRobotPoseSample& S = H.AddDefaulted_GetRef();
		S.Time = Now; S.Loc = R->GetActorLocation(); S.HullYaw = R->HullYaw; S.TorsoYaw = R->TorsoYaw;
		int32 Old = 0;
		while (Old < H.Num() - 2 && H[Old + 1].Time < Now - 0.5f) ++Old;
		if (Old > 0) H.RemoveAt(0, Old);
	}
}

void URobotNetSubsystem::Rewind(const ARobotPawn* Shooter, float Time)
{
	Restore();
	const float Now = GetWorld()->GetTimeSeconds();
	Time = FMath::Clamp(Time, Now - 0.3f, Now);
	if (Now - Time < 0.008f) return;
	for (auto& KV : Poses)
	{
		ARobotPawn* R = KV.Key.Get();
		const TArray<FRobotPoseSample>& H = KV.Value;
		if (!R || R == Shooter || R->IsOut() || H.Num() < 2) continue;
		int32 I = 0;
		while (I < H.Num() - 2 && H[I + 1].Time < Time) ++I;
		const FRobotPoseSample& A = H[I];
		const FRobotPoseSample& B = H[I + 1];
		const float K = B.Time > A.Time ? FMath::Clamp((Time - A.Time) / (B.Time - A.Time), 0.f, 1.f) : 1.f;
		const FVector L = FMath::Lerp(A.Loc, B.Loc, K);
		const float Hy = A.HullYaw + FMath::FindDeltaAngleRadians(A.HullYaw, B.HullYaw) * K;
		const float Ty = A.TorsoYaw + FMath::FindDeltaAngleRadians(A.TorsoYaw, B.TorsoYaw) * K;
		FSaved& S = Rewound.AddDefaulted_GetRef();
		S.R = R; S.Loc = R->GetActorLocation(); S.HullYaw = R->HullYaw; S.TorsoYaw = R->TorsoYaw;
		R->SetActorLocationAndRotation(L, FRotator(0.f, FMath::RadiansToDegrees(Hy), 0.f), false, nullptr, ETeleportType::TeleportPhysics);
		if (R->TorsoPivot) R->TorsoPivot->SetRelativeRotation(FRotator(0.f, FMath::RadiansToDegrees(FMath::UnwindRadians(Ty - Hy)), 0.f));
	}
}

void URobotNetSubsystem::Restore()
{
	for (const FSaved& S : Rewound)
	{
		ARobotPawn* R = S.R.Get();
		if (!R) continue;
		R->SetActorLocationAndRotation(S.Loc, FRotator(0.f, FMath::RadiansToDegrees(S.HullYaw), 0.f), false, nullptr, ETeleportType::TeleportPhysics);
		if (R->TorsoPivot) R->TorsoPivot->SetRelativeRotation(FRotator(0.f, FMath::RadiansToDegrees(FMath::UnwindRadians(S.TorsoYaw - S.HullYaw)), 0.f));
	}
	Rewound.Reset();
}

// ------------------------------------------------------------------ client clock

void URobotNetSubsystem::NoteServerTime(float ServerTime)
{
	const double Local = GetWorld()->GetTimeSeconds();
	const double Sample = double(ServerTime) - Local;
	if (!bClockSet) { ClockOffset = Sample; bClockSet = true; return; }
	// packets only ever arrive late: trust the least delayed ones, drift down slowly when the route gets slower
	ClockOffset += (Sample - ClockOffset) * (Sample > ClockOffset ? 0.25 : 0.01);
}

float URobotNetSubsystem::ServerNow() const
{
	return float(GetWorld()->GetTimeSeconds() + ClockOffset);
}

// ------------------------------------------------------------------ client replay

void URobotNetSubsystem::Replay(const TArray<FRobotNetEvent>& Events)
{
	TGuardValue<bool> Guard(FRobotNet::bReplaying, true);
	for (const FRobotNetEvent& E : Events) ReplayOne(E);
}

void URobotNetSubsystem::ReplayOne(const FRobotNetEvent& E)
{
	UWorld* W = GetWorld();
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	const UObject* Ctx = this;
	const bool b1 = E.Flag(FRobotNetEvent::FB1), b2 = E.Flag(FRobotNetEvent::FB2);
	// a gun of a robot flown elsewhere went off: stamp it, so its cabin kicks for a spectator sitting in it
	if ((E.Type == ERobotNetEv::Muzzle || E.Type == ERobotNetEv::GunMuzzle) && E.Flag(FRobotNetEvent::FFire) && (E.Mask & FRobotNetEvent::MA))
		if (ARobotPawn* Gun = Robot(E.Src)) Gun->NetNoteShot(E.A);
	switch (E.Type)
	{
	case ERobotNetEv::WorldImpact:
		FRobotFx::WorldImpact(Ctx, FRobotNet::MakeHit(this, E.A, E.N), E.B / 1000.f, E.F[0], ERobotImpactSurface(E.U2), E.F[1]);
		break;
	case ERobotNetEv::Muzzle: FRobotFx::Muzzle(Ctx, E.A, E.N, E.Col, E.F[0], b1); break;
	case ERobotNetEv::Sparks: FRobotFx::Sparks(Ctx, E.A, E.Col, E.F[0], (E.Mask & FRobotNetEvent::MN) ? E.N : FVector::ZeroVector); break;
	case ERobotNetEv::ImpactDebris: FRobotFx::ImpactDebris(Ctx, E.A, E.B / 1000.f, E.N, E.F[0], b1, b2, ERobotBlastSurface(E.U2), E.F[1]); break;
	case ERobotNetEv::Beam: FRobotFx::Beam(Ctx, E.A, E.B, E.Col, E.F[0], E.F[1], E.F[2], b1); break;
	case ERobotNetEv::Aerosol: FRobotFx::Aerosol(Ctx, E.A, E.F[0], E.F[1], E.F[2], b1); break;
	case ERobotNetEv::Blast: FRobotFx::Blast(Ctx, E.A, E.F[0], E.Col); break;
	case ERobotNetEv::BlastAt:
	{
		FRobotBlastHit H;
		if (b1)
		{
			H.Normal = E.N; H.Dir = E.B / 1000.f; H.Surface = ERobotBlastSurface(E.U2);
			if (b2) { H.Point = E.A - E.N * 8.f; H.bHasPoint = true; }
		}
		FRobotFx::BlastAt(Ctx, E.A, E.F[0], E.Col, b1 ? &H : nullptr, E.F[1]);
		break;
	}
	case ERobotNetEv::Flash: FRobotFx::Flash(Ctx, E.A, E.Col, E.F[0], E.F[1], !b1); break;
	case ERobotNetEv::Fire:
		if(E.F[1]>0.f){if(auto* Scars=ARobotScars::Get(Ctx))Scars->AddFire(E.A,E.N,E.F[0],E.F[1],E.F[2]);}
		else FRobotFx::Fire(Ctx,E.A,E.F[0]);
		break;
	case ERobotNetEv::Smoke: FRobotFx::Smoke(Ctx, E.A, E.F[0], E.F[1], E.F[2], E.B / 100.f); break;
	case ERobotNetEv::Scorch: FRobotFx::Scorch(Ctx, E.A, E.F[0]); break;
	case ERobotNetEv::ShockRing: FRobotFx::ShockRing(Ctx, E.A, E.F[0], E.Col); break;
	case ERobotNetEv::GunMuzzle: FRobotWeaponFx::Muzzle(Robot(E.Src)?static_cast<const UObject*>(Robot(E.Src)):Ctx, FRobotNet::UnpackWeapon(this, E), E.A, E.N); break;
	case ERobotNetEv::GunHitscan: FRobotWeaponFx::Hitscan(Ctx, FRobotNet::UnpackWeapon(this, E), E.A, E.B, b1, FRobotNet::MakeHit(this, E.B, E.N)); break;
	case ERobotNetEv::GunImpact: FRobotWeaponFx::Impact(Ctx, FRobotNet::UnpackWeapon(this, E), FRobotNet::MakeHit(this, E.A, E.N), E.B / 1000.f, E.F[0], b1, b2, E.Flag(FRobotNetEvent::FB3)); break;
	case ERobotNetEv::GunBlast: FRobotWeaponFx::Blast(Ctx, FRobotNet::UnpackWeapon(this, E), E.A, E.F[0], E.N, b1); break;
	case ERobotNetEv::PlasmaSplat: FRobotPlasmaFx::Splat(Ctx, E.Col, E.F[1], FRobotNet::MakeHit(this, E.A, E.N), E.B / 1000.f, E.F[0], b1); break;
	case ERobotNetEv::SndPlay: FRobotSound::Play(Ctx, E.Str, E.A, E.F[0], E.F[1], E.F[2], b1); break;
	case ERobotNetEv::SndBeam:
		if (ARobotPawn* R = Robot(E.Src))
			FRobotSound::Beam(R, E.U, E.U2, E.F[1], E.Flag(FRobotNetEvent::FB3), E.A, E.B, b1, b2, E.F[0]);
		break;
	case ERobotNetEv::Log: if (C) C->Log(E.Str, E.Col, int32(E.U)-1, E.U2!=0); break;
	case ERobotNetEv::Float: if (C) C->Float(E.A, E.Str, E.Col, E.F[0]); break;
	case ERobotNetEv::RobotMark:
	case ERobotNetEv::RobotKick:
	{
		ARobotPawn* R = Robot(E.Src);
		if (!R) break;
		const FVector Pt = R->GetActorTransform().TransformPosition(E.A);
		const FVector Dir = (E.Mask & FRobotNetEvent::MN) ? E.N : FVector::ForwardVector;
		FHitResult H;
		FCollisionQueryParams Q(SCENE_QUERY_STAT(RobotNetMark), true);
		if (!R->ActorLineTraceSingle(H, Pt - Dir * 40.f, Pt + Dir * 40.f, ECC_Visibility, Q)) break;
		if (E.Type == ERobotNetEv::RobotMark) R->AddImpactMark(H, Dir, E.F[0], b1, b2);
		else R->RecordImpact(H, Dir, E.F[0], E.F[1], E.F[2], b1);
		break;
	}
	case ERobotNetEv::Proj:
	{
		ARobotPawn* Owner = Robot(E.Src);
		FRobotShot Shot;
		Shot.Def = FRobotNet::UnpackWeapon(this, E);
		Shot.WeaponKey = b1 ? FName(TEXT("drone_rocket")) : NAME_None;
		Shot.bSpray = b2; // a loose lump thrown off a plasma bolt that only clipped its target
		if (E.Mask & FRobotNetEvent::MU2) Shot.Mk = FMath::Max(1, int32(E.U2));
		const FVector Dir = E.B.GetSafeNormal();
		FActorSpawnParameters P;
		P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ARobotProjectile* Pr = W->SpawnActor<ARobotProjectile>(ARobotProjectile::StaticClass(), E.A, Dir.Rotation(), P);
		if (!Pr) break;
		Pr->bCosmetic = true;
		Pr->NetId = E.U;
		Pr->Init(Owner, Shot, E.A, Dir);
		Pr->Vel = E.B / 100.f;
		if (E.Mask & FRobotNetEvent::MF2) Pr->NetSetAge(E.F[2]);
		if (ARobotPawn* T = Robot(E.Src2)) Pr->SetHoming(T, TEXT("torso"), E.F[0], E.F[1]);
		ClientProjectiles.Add(E.U, Pr);
		break;
	}
	case ERobotNetEv::ProjEnd:
		if (TWeakObjectPtr<ARobotProjectile>* P = ClientProjectiles.Find(E.U)) { if (ARobotProjectile* Pr = P->Get()) Pr->Destroy(); ClientProjectiles.Remove(E.U); }
		break;
	case ERobotNetEv::SmokeScreen:
		if (URobotModulesSubsystem* M = URobotModulesSubsystem::Get(this))
		{
			URobotModulesSubsystem::FSmokeScreen S;
			S.Pos = E.A; S.RadiusCm = E.F[0] * RD_M; S.T = E.F[1]; S.Delay = E.F[2];
			M->Smokes.Add(S);
			if (URobotAtmosphereSubsystem* Air = URobotAtmosphereSubsystem::Get(this))
				Air->AddCloud(ERobotAerosol::Smoke, S.Pos + FVector(0.f, 0.f, 150.f), S.RadiusCm / RD_M, 0.45f, S.T, FVector::ZeroVector, false);
		}
		break;
	case ERobotNetEv::ShieldHit:
		if (ARobotPawn* R = Robot(E.Src))
			if (URobotModuleComponent* M = URobotModuleComponent::Of(R))
			{
				if (E.F[0] < 0.f) M->ShieldWindow(E.A); // its own round going out: the window opens
				else M->ShieldFlash(E.A, E.F[0]);
			}
		break;
	case ERobotNetEv::Break: if (ARobotArena* A = ARobotArena::Find(this)) A->NetBreak(E.U, E.U2, E.A, E.N); break;
	case ERobotNetEv::House: if (ARobotArena* A = ARobotArena::Find(this)) A->NetCollapse(E.U, E.N); break;
	case ERobotNetEv::TreeFire: if (ARobotVillageScenery* Trees = ARobotVillageScenery::Get()) if (Trees->GetWorld() == W) Trees->NetIgnite(E.U, E.F[0]); break;
	default: break;
	}
}
