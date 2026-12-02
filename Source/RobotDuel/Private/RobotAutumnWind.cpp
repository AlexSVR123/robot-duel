#include "RobotAutumnWind.h"
#include "RobotAutumnArt.h"
#include "RobotArena.h"
#include "RobotCombat.h"
#include "RobotDuelGameMode.h"
#include "RobotNet.h"
#include "RobotPawn.h"
#include "RobotSound.h"
#include "RobotVillageLayout.h"
#include "RobotVillageScenery.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraEmitterInstance.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	const int32 GCrownSlots = 8, GGroundSlots = 4, GBurstSlots = 4;
	const float GFrontSpeed = 1200.f; // cm/s: how fast a gust's front crosses the map
	float Smooth01(float E0, float E1, float X) { const float T = FMath::Clamp((X - E0) / FMath::Max(E1 - E0, 1e-4f), 0.f, 1.f); return T * T * (3.f - 2.f * T); }
	/** the gust's envelope at one place, T seconds after its front arrived (the same curve as the materials': import_alesino.py, HELP) */
	float GustShape(float T, float Amp, float Len) { return T < 0.f ? 0.f : Amp * Smooth01(0.f, 1.3f, T) * (1.f - Smooth01(Len - 2.2f, Len, T)); }
	/** the leaf colour ramp of the foliage materials: 0 green .. 0.5 gold .. 0.7 orange .. 1 brown */
	FLinearColor LeafRamp(float T)
	{
		T = FMath::Clamp(T, 0.f, 1.f);
		FLinearColor C(0.20f, 0.32f, 0.07f);
		C = FMath::Lerp(C, FLinearColor(0.50f, 0.52f, 0.09f), FMath::Clamp(T / 0.30f, 0.f, 1.f));
		C = FMath::Lerp(C, FLinearColor(0.86f, 0.66f, 0.10f), FMath::Clamp((T - 0.30f) / 0.20f, 0.f, 1.f));
		C = FMath::Lerp(C, FLinearColor(0.88f, 0.40f, 0.07f), FMath::Clamp((T - 0.50f) / 0.20f, 0.f, 1.f));
		C = FMath::Lerp(C, FLinearColor(0.62f, 0.17f, 0.06f), FMath::Clamp((T - 0.70f) / 0.18f, 0.f, 1.f));
		C = FMath::Lerp(C, FLinearColor(0.33f, 0.19f, 0.09f), FMath::Clamp((T - 0.88f) / 0.12f, 0.f, 1.f));
		return C;
	}
	FRobotAutumnArt::FWind GNow;
}

ARobotAutumnWind::ARobotAutumnWind()
{
	PrimaryActorTick.bCanEverTick = true; // not while paused: the wind stops with the game
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

ARobotAutumnWind* ARobotAutumnWind::Find(const UObject* C)
{
	if (C && C->GetWorld()) for (TActorIterator<ARobotAutumnWind> I(C->GetWorld()); I; ++I) if (!I->IsActorBeingDestroyed()) return *I;
	return nullptr;
}

namespace
{
	float AlShelter(const FVector2D& P) { return RobotAlesino::Shelter(P); }
	bool AlInBuilding(const FVector2D& P, float Pad, float* H) { return RobotAlesino::InBuilding(P, Pad, H); }
}

ARobotAutumnWind* ARobotAutumnWind::Create(ARobotArena* Arena, const FLayout* Layout)
{
	UWorld* W = Arena ? Arena->GetWorld() : nullptr;
	if (!W || !FRobotAutumnArt::Collection()) return nullptr;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ARobotAutumnWind* A = W->SpawnActor<ARobotAutumnWind>(ARobotAutumnWind::StaticClass(), FTransform::Identity, P);
	if (!A) return nullptr;
	if (Layout) A->Map = *Layout; else A->Map.Dir = RobotAlesino::WindDir();
	if (!A->Map.Shelter) A->Map.Shelter = &AlShelter;
	if (!A->Map.InBuilding) A->Map.InBuilding = &AlInBuilding;
	const FVector2D D = A->Map.Dir; // map (x, z) -> Unreal (X = z, Y = x)
	A->WindDir = FVector(D.Y, D.X, 0.f).GetSafeNormal();
	// shelter behind the houses, the church and the greenhouses, once
	A->GridN = FMath::RoundToInt(-2.f * A->GridMin / A->GridStep) + 1;
	A->Shelter.SetNumZeroed(A->GridN * A->GridN);
	for (int32 J = 0; J < A->GridN; ++J)
		for (int32 I = 0; I < A->GridN; ++I)
			A->Shelter[J * A->GridN + I] = A->Map.Shelter(FVector2D(A->GridMin + I * A->GridStep, A->GridMin + J * A->GridStep));
	// the leaves in the air: a pool of emitters the wind moves round the camera
	A->LeafFx = FRobotAutumnArt::Fx(TEXT("NS_AL_Leaves"));
	if (A->LeafFx && W->GetNetMode() != NM_DedicatedServer)
	{
		const int32 N = GCrownSlots + GGroundSlots + GBurstSlots;
		A->Slots.SetNum(N);
		for (int32 i = 0; i < N; ++i)
		{
			UNiagaraComponent* C = NewObject<UNiagaraComponent>(A);
			C->SetAsset(A->LeafFx);
			C->SetAutoActivate(false);
			C->SetupAttachment(A->RootComponent);
			C->SetCastShadow(false);
			C->RegisterComponent();
			A->Pool.Add(C);
			A->Quiet(i);
		}
	}
	// trees that are shaken or torn hand their loose leaves to the wind
	if (ARobotVillageScenery* S = ARobotVillageScenery::Get())
	{
		TWeakObjectPtr<ARobotAutumnWind> Weak = A;
		S->OnShed = [Weak](const FVector& At, float RadiusCm, int32 N, const FVector& Push, float Turn) { if (ARobotAutumnWind* Wn = Weak.Get()) Wn->Burst(At, RadiusCm, N, Push, Turn); };
	}
	A->Tick(0.f);
	return A;
}

void ARobotAutumnWind::EndPlay(const EEndPlayReason::Type Reason)
{
	if (ARobotVillageScenery* S = ARobotVillageScenery::Get()) S->OnShed = nullptr;
	Super::EndPlay(Reason);
}

ARobotAutumnWind::FGust ARobotAutumnWind::GustOf(int32 Index)
{
	// a fixed sequence: every machine builds the same list (game thread only)
	static TArray<FGust> Cache;
	while (Cache.Num() <= Index && Cache.Num() < 4096)
	{
		const int32 I = Cache.Num();
		auto Rnd = [I](int32 Salt)
		{
			uint32 H = uint32(I) * 2654435761u + uint32(Salt) * 40503u + 0x9E3779B9u;
			H ^= H >> 15; H *= 2246822519u; H ^= H >> 13; H *= 3266489917u; H ^= H >> 16;
			return (H & 0xffffff) / float(0x1000000);
		};
		FGust G;
		// 15 to 35 s of the steady breeze between gusts (the first comes sooner), each 3.6 to 7 s long at one place
		G.Start = (I > 0 ? Cache[I - 1].Start + Cache[I - 1].Len + 15.f + Rnd(1) * 20.f : 9.f + Rnd(1) * 8.f);
		G.Len = 3.6f + Rnd(2) * 3.4f;
		G.Amp = 0.34f + Rnd(3) * 0.32f;
		Cache.Add(G);
	}
	return Cache.IsValidIndex(Index) ? Cache[Index] : FGust();
}

float ARobotAutumnWind::ShelterAt(const FVector& P) const
{
	if (GridN < 2) return 0.f;
	const float Fx = FMath::Clamp((P.Y * 0.01f - GridMin) / GridStep, 0.f, GridN - 1.001f), Fz = FMath::Clamp((P.X * 0.01f - GridMin) / GridStep, 0.f, GridN - 1.001f);
	const int32 I = int32(Fx), J = int32(Fz);
	const float U = Fx - I, V = Fz - J;
	return FMath::Lerp(FMath::Lerp(Shelter[J * GridN + I], Shelter[J * GridN + I + 1], U), FMath::Lerp(Shelter[(J + 1) * GridN + I], Shelter[(J + 1) * GridN + I + 1], U), V);
}

float ARobotAutumnWind::StrengthAt(const FVector& P) const
{
	const float Dl = (P.X * WindDir.X + P.Y * WindDir.Y) / GFrontSpeed;
	const float G = FMath::Max(GustShape(GNow.Clock - GNow.T0 - Dl, GNow.A0, GNow.D0), GustShape(GNow.Clock - GNow.T1 - Dl, GNow.A1, GNow.D1));
	return (GNow.Base + G) * (1.f - 0.75f * ShelterAt(P));
}

float ARobotAutumnWind::FreePath(const FVector& P, float HeightCm) const
{
	// a falling leaf loses about 30 cm of height for every metre it drifts
	for (float S = 150.f; S < 6000.f; S += 200.f)
	{
		const FVector Q = P + WindDir * S;
		float Hb = 0.f;
		if (Map.InBuilding(FVector2D(Q.Y * 0.01f, Q.X * 0.01f), 0.4f, &Hb) && Hb * 100.f + 60.f > HeightCm - S * 0.3f) return S;
	}
	return 6000.f;
}

int32 ARobotAutumnWind::LeavesAlive() const
{
	int32 N = 0;
	// (read on the game thread between ticks, for the review commands' counters only)
	for (const UNiagaraComponent* C : Pool)
		if (C && C->IsActive())
			if (FNiagaraSystemInstanceControllerConstPtr Ctl = C->GetSystemInstanceController())
				if (Ctl->IsValid()) if (const FNiagaraSystemInstance* Si = Ctl->GetSystemInstance_Unsafe())
					for (const FNiagaraEmitterInstanceRef& E : Si->GetEmitters()) N += E->GetNumParticles();
	return N;
}

float ARobotAutumnWind::LeafSimAge() const
{
	float Age = 0.f;
	for (const UNiagaraComponent* C : Pool)
		if (C && C->IsActive())
			if (FNiagaraSystemInstanceControllerConstPtr Ctl = C->GetSystemInstanceController())
				if (Ctl->IsValid()) if (const FNiagaraSystemInstance* Si = Ctl->GetSystemInstance_Unsafe()) Age = FMath::Max(Age, Si->GetAge());
	return Age;
}

void ARobotAutumnWind::Tick(float Dt)
{
	Super::Tick(Dt);
	Clock += Dt;
	Seconds += Dt;
	// ---- the gust clock: the match's own time while it is fought (replicated: every client is in the same gust,
	// one that joined late too); held at zero through the countdown; the wind's own time in the menu and afterwards
	const ARobotDuelGameMode* V = ARobotDuelGameMode::View(this);
	if (V && V->State == ERobotMatchState::Fight)
	{
		const float Mt = V->MatchTime;
		GustClock = FMath::Abs(GustClock + Dt - Mt) > 0.4f ? Mt : GustClock + Dt + (Mt - GustClock - Dt) * FMath::Min(1.f, Dt * 3.f);
	}
	else if (V && V->State == ERobotMatchState::Countdown) GustClock = 0.f;
	else GustClock += Dt;

	// ---- the two gusts that can be on the map at once: even ones in one slot, odd ones in the other. A gust is on
	// the map from when its front enters the upwind edge until its tail has left the downwind one.
	FRobotAutumnArt::FWind Wd;
	Wd.Dir = FVector2D(WindDir.X, WindDir.Y);
	Wd.Clock = Clock;
	Wd.Speed = GFrontSpeed;
	Wd.Base = 0.26f + 0.07f * FMath::Sin(GustClock * 0.11f) + 0.04f * FMath::Sin(GustClock * 0.043f + 1.7f);
	const float Cross = 13000.f / GFrontSpeed; // the map's half width against the wind, with a margin
	if (Forced < 0)
		for (int32 Slot = 0; Slot < 2; ++Slot)
		{
			FGust G;
			for (int32 K = Slot; K < 4096; K += 2) { G = GustOf(K); if (G.Start + G.Len + Cross > GustClock) break; }
			// on the material clock: the gust clock's "Start" seen from now
			const float T = Clock - (GustClock - G.Start);
			if (Slot == 0) { Wd.A0 = G.Amp; Wd.T0 = T; Wd.D0 = G.Len; } else { Wd.A1 = G.Amp; Wd.T1 = T; Wd.D1 = G.Len; }
		}
	else if (Forced > 0) { Wd.A0 = 0.6f; Wd.T0 = Clock - 60.f; Wd.D0 = 1.e6f; }
	GNow = Wd;
	BaseNow = Wd.Base;
	GustNow = FMath::Max(GustShape(Wd.Clock - Wd.T0, Wd.A0, Wd.D0), GustShape(Wd.Clock - Wd.T1, Wd.A1, Wd.D1));
	FRobotAutumnArt::SetWind(this, Wd);

	// ---- what a player sees and hears of it
	if (GetNetMode() == NM_DedicatedServer || Dt <= 0.f) return;
	APlayerCameraManager* Pcm = UGameplayStatics::GetPlayerCameraManager(this, 0);
	if (!Pcm) return;
	const FVector Cam = Pcm->GetCameraLocation();
	DirectT -= Dt;
	if (DirectT <= 0.f) { DirectT = 0.25f; Direct(Cam); }
	// robots wading through fallen leaves kick them up (a few a second at most, near the camera)
	StepT -= Dt;
	if (StepT <= 0.f && Pool.Num())
	{
		StepT = 0.22f;
		ARobotVillageScenery* S = ARobotVillageScenery::Get();
		URobotCombatSubsystem* Cs = URobotCombatSubsystem::Get(this);
		if (S && Cs)
			for (const ARobotPawn* R : Cs->AllRobots())
			{
				if (!IsValid(R) || R->IsOut()) continue;
				const FVector P = R->GetActorLocation();
				const float Sp = FVector(R->Vel.X, R->Vel.Y, 0.f).Size();
				if (Sp < 1.5f || FVector::DistSquared2D(P, Cam) > FMath::Square(6000.f)) continue;
				const float Lf = S->LeafFall(FVector2D(P.Y * 0.01f, P.X * 0.01f));
				if (Lf < 0.16f || FMath::FRand() > 0.35f + Lf) continue;
				const FVector Feet(P.X + FMath::FRandRange(-90.f, 90.f), P.Y + FMath::FRandRange(-90.f, 90.f), FRobotGround::Z(P.X, P.Y) + 10.f);
				Burst(Feet, 110.f, FMath::RoundToInt(4.f + Lf * 10.f), FVector(R->Vel.X, R->Vel.Y, 0.f) * 0.35f + FVector(0.f, 0.f, 1.6f), 0.55f + FMath::FRand() * 0.3f);
			}
	}
	Sounds(Dt, Cam);
}

void ARobotAutumnWind::Quiet(int32 Slot)
{
	if (!Pool.IsValidIndex(Slot) || !Pool[Slot]) return;
	static const FName Rates[4] = { TEXT("User.Rate0"), TEXT("User.Rate1"), TEXT("User.Rate2"), TEXT("User.Rate3") };
	for (const FName& R : Rates) Pool[Slot]->SetVariableFloat(R, 0.f);
	Slots[Slot].Rate = 0.f; Slots[Slot].bOn = false;
}

void ARobotAutumnWind::Feed(int32 Slot, const FVector& At, float GroundZ, float Radius, float Rate, float Life, const FVector& Vel, const FVector& Accel, float Turb, float Turn, int32 Shape, float Scale)
{
	if (!Pool.IsValidIndex(Slot) || !Pool[Slot]) return;
	UNiagaraComponent* C = Pool[Slot];
	static const FName Rates[4] = { TEXT("User.Rate0"), TEXT("User.Rate1"), TEXT("User.Rate2"), TEXT("User.Rate3") };
	static const FName NLife(TEXT("User.Lifetime")), NRadius(TEXT("User.Radius")), NVel(TEXT("User.Velocity")), NAcc(TEXT("User.Acceleration")), NTurb(TEXT("User.Turbulence")), NCol(TEXT("User.Color")), NScale(TEXT("User.Scale"));
	C->SetWorldLocation(At);
	if (!C->IsActive()) C->Activate(false);
	// one leaf shape per species; a mixed handful (Shape < 0) off the ground
	for (int32 e = 0; e < 4; ++e) C->SetVariableFloat(Rates[e], Shape < 0 ? Rate * 0.25f : e == Shape ? Rate : 0.f);
	C->SetVariableFloat(NLife, Life);
	C->SetVariableFloat(NRadius, Radius);
	C->SetVariableVec3(NVel, Vel);
	C->SetVariableVec3(NAcc, Accel);
	C->SetVariableFloat(NTurb, Turb);
	// the colour's alpha carries the height of the ground under the emitter: the leaf material lays a leaf flat
	// when it comes down to it (M_AL_LeafParticle), so nothing has to trace
	FLinearColor Col = LeafRamp(Turn) * 1.15f;
	Col.A = GroundZ / 10000.f + 0.5f;
	C->SetVariableLinearColor(NCol, Col);
	C->SetVariableVec3(NScale, FVector(Scale));
	Slots[Slot].Rate = Rate; Slots[Slot].Life = Life; Slots[Slot].Shape = Shape; Slots[Slot].bOn = Rate > 0.f;
}

void ARobotAutumnWind::Direct(const FVector& Cam)
{
	ARobotVillageScenery* S = ARobotVillageScenery::Get();
	GroundSpots.Reset();
	RustleVol = 0.f;
	if (!S) return;
	const float Drag = 1.5f; // the emitters' drag: a leaf takes the wind's speed within a second
	// ---- the nearest crowns that still carry leaves: a few fall all the time, many in a gust
	TArray<ARobotVillageScenery::FLeafSource> Src;
	S->LeafSources(Cam, 6500.f, Src);
	Src.Sort([&Cam](const ARobotVillageScenery::FLeafSource& A, const ARobotVillageScenery::FLeafSource& B) { return FVector::DistSquared2D(A.Centre, Cam) < FVector::DistSquared2D(B.Centre, Cam); });
	for (int32 i = 0; i < GCrownSlots; ++i)
	{
		if (!Src.IsValidIndex(i)) { Quiet(i); continue; }
		const ARobotVillageScenery::FLeafSource& T = Src[i];
		const float W = StrengthAt(T.Centre), Wind = SpeedMs(W) * 100.f * 0.8f, Fall = 135.f;
		const float Height = FMath::Max(T.Centre.Z - T.GroundZ, 100.f);
		float Rate = FMath::Min(T.Leaves * (0.22f + 28.f * FMath::Pow(FMath::Max(0.f, W - 0.34f), 1.6f)), 6.f);
		float Life = FMath::Clamp(Height / Fall + 1.6f, 2.5f, 9.f);
		// not through a wall: its leaves live only as long as the way downwind is clear
		const float Free = FreePath(T.Centre, Height);
		Life = FMath::Min(Life, FMath::Max(1.2f, Free / FMath::Max(Wind, 100.f)));
		if (Free < 300.f) Rate *= 0.3f;
		if (i < 2 && T.Leaves * (0.15f + 0.9f * W) > RustleVol) { RustleVol = T.Leaves * (0.15f + 0.9f * W); RustleAt = T.Centre; }
		if (!Pool.Num()) continue;
		Feed(i, T.Centre, T.GroundZ, T.Radius * 0.75f, Rate, Life, WindDir * (Wind * 0.4f) + FVector(0.f, 0.f, -30.f), WindDir * (Wind * Drag) + FVector(0.f, 0.f, -Fall * Drag),
			120.f + 520.f * W, T.Turn, T.Shape, 1.8f);
	}
	// ---- leaves on the ground: a gust lifts them where they lie thick and runs them along (each emitter moves to a
	// new spot every time, so the leaves come up all over the place the gust is passing)
	for (int32 g = 0; g < GGroundSlots; ++g)
	{
		const int32 Slot = GCrownSlots + g;
		FVector Best = FVector::ZeroVector;
		float BestScore = 0.f, BestW = 0.f;
		for (int32 k = 0; k < 5; ++k)
		{
			const FVector P = Cam + FVector(FMath::FRandRange(-4500.f, 4500.f), FMath::FRandRange(-4500.f, 4500.f), 0.f);
			const FVector2D Pm(P.Y * 0.01f, P.X * 0.01f);
			if (Map.InBuilding(Pm, 0.6f, nullptr)) continue;
			const float W = StrengthAt(P), Score = S->LeafFall(Pm) * FMath::Max(0.f, W - 0.42f);
			if (Score > BestScore) { BestScore = Score; Best = P; BestW = W; }
		}
		if (BestScore < 0.015f || !Pool.Num()) { Quiet(Slot); continue; }
		const float Gz = FRobotGround::Z(Best.X, Best.Y), Wind = SpeedMs(BestW) * 100.f * 0.7f;
		float Life = FMath::Min(3.4f, FMath::Max(1.f, FreePath(FVector(Best.X, Best.Y, Gz), 60.f) / FMath::Max(Wind, 100.f)));
		Feed(Slot, FVector(Best.X, Best.Y, Gz + 12.f), Gz + 3.f, 90.f, FMath::Min(34.f, 420.f * BestScore), Life, WindDir * (Wind * 0.5f) + FVector(0.f, 0.f, 150.f + 190.f * BestW),
			WindDir * (Wind * Drag) + FVector(0.f, 0.f, -210.f * Drag), 380.f + 500.f * BestW, 0.5f + FMath::FRand() * 0.4f, -1, 1.8f);
		GroundSpots.Add(Best);
	}
	// ---- bursts end by themselves
	for (int32 b = 0; b < GBurstSlots; ++b)
	{
		const int32 Slot = GCrownSlots + GGroundSlots + b;
		if (Slots.IsValidIndex(Slot) && Slots[Slot].bOn && Seconds > Slots[Slot].Until) Quiet(Slot);
	}
	LeafLoad = 0.f;
	for (const FSlot& Sl : Slots) LeafLoad += Sl.Rate * Sl.Life;
}

void ARobotAutumnWind::Burst(const FVector& At, float RadiusCm, int32 N, const FVector& Push, float Turn)
{
	if (!Pool.Num() || N <= 0) return;
	// a handful of emitters, each busy for a quarter of a second: a dozen bursts a second at most, the rest are dropped
	int32 Slot = INDEX_NONE;
	for (int32 b = 0; b < GBurstSlots; ++b)
	{
		const int32 Cand = GCrownSlots + GGroundSlots + (NextBurst + b) % GBurstSlots;
		if (!Slots[Cand].bOn) { Slot = Cand; NextBurst = (NextBurst + b + 1) % GBurstSlots; break; }
	}
	if (Slot == INDEX_NONE) return;
	if (APlayerCameraManager* Pcm = UGameplayStatics::GetPlayerCameraManager(this, 0)) if (FVector::DistSquared(Pcm->GetCameraLocation(), At) > FMath::Square(9000.f)) return;
	const float W = StrengthAt(At), Wind = SpeedMs(W) * 100.f * 0.8f, Drag = 1.5f;
	const float Gz = FRobotGround::Z(At.X, At.Y) + 3.f;
	const float Count = FMath::Clamp(float(N), 4.f, 40.f);
	Feed(Slot, At, Gz, FMath::Clamp(RadiusCm, 40.f, 350.f), Count / 0.25f, FMath::Clamp(FreePath(At, FMath::Max(At.Z - Gz, 60.f)) / FMath::Max(Wind, 100.f), 1.5f, 5.f),
		Push * 90.f + WindDir * (Wind * 0.4f) + FVector(0.f, 0.f, 90.f), WindDir * (Wind * Drag) + FVector(0.f, 0.f, -150.f * Drag), 500.f, Turn, At.Z - Gz > 250.f ? FMath::RandRange(0, 3) : -1, 1.8f);
	Slots[Slot].Until = Seconds + 0.25f;
}

void ARobotAutumnWind::Sounds(float Dt, const FVector& Cam)
{
	// every machine makes its own wind: nothing here is sent to the clients
	FRobotNetMute Local;
	const FVector Ear(Cam.X, Cam.Y, FRobotGround::Z(Cam.X, Cam.Y) + 300.f);
	const float Sh = ShelterAt(Ear), W = StrengthAt(Ear) / FMath::Max(1.f - 0.75f * Sh, 0.25f); // the open wind near the camera
	// ---- the wind itself, from upwind; quieter behind a house (and never an indoor ring: the bank's sounds are dry)
	const float Vol = (0.05f + 0.34f * W) * (1.f - 0.6f * Sh);
	const FVector From = Cam - WindDir * 2600.f + FVector(0.f, 0.f, 300.f);
	for (TWeakObjectPtr<UAudioComponent>& L : WindLoop)
		if (UAudioComponent* C = L.Get()) { C->SetWorldLocation(From); C->SetVolumeMultiplier(FMath::Max(0.001f, Vol * FRobotSound::Volume)); }
	LoopT -= Dt;
	if (LoopT <= 0.f)
	{
		LoopT = 7.6f; // the takes are 9 s with soft ends: they overlap
		LoopI ^= 1;
		WindLoop[LoopI] = FRobotSound::Play(this, TEXT("al_wind"), From, FMath::Max(0.02f, Vol), 400.f, 0.04f, true);
	}
	// ---- a gust arriving
	GustSoundT -= Dt;
	if (W > 0.56f && PrevCamStrength <= 0.56f && GustSoundT <= 0.f)
	{
		GustSoundT = 4.f;
		FRobotSound::Play(this, TEXT("al_gust"), From + FVector(FMath::FRandRange(-1200.f, 1200.f), FMath::FRandRange(-1200.f, 1200.f), 0.f), 0.42f * (1.f - 0.6f * Sh), 300.f, 0.1f, false);
	}
	PrevCamStrength = W;
	// ---- leaves rustling in the nearest crown that still has them
	for (TWeakObjectPtr<UAudioComponent>& L : RustleLoop)
		if (UAudioComponent* C = L.Get()) { C->SetWorldLocation(RustleAt); C->SetVolumeMultiplier(FMath::Max(0.001f, FMath::Min(RustleVol, 1.f) * 0.5f * FRobotSound::Volume)); }
	RustleT -= Dt;
	if (RustleT <= 0.f && RustleVol > 0.05f)
	{
		RustleT = 5.f; // 6 s takes, overlapped
		RustleI ^= 1;
		RustleLoop[RustleI] = FRobotSound::Play(this, TEXT("al_rustle"), RustleAt, FMath::Min(RustleVol, 1.f) * 0.5f, 70.f, 0.06f, false);
	}
	// ---- dry leaves running over the ground where a gust is lifting them
	LitterT -= Dt;
	if (LitterT <= 0.f && GroundSpots.Num())
	{
		LitterT = FMath::FRandRange(0.7f, 1.5f);
		FRobotSound::Play(this, TEXT("al_litter"), GroundSpots[FMath::RandRange(0, GroundSpots.Num() - 1)] + FVector(0.f, 0.f, 20.f), FMath::FRandRange(0.22f, 0.36f), 45.f, 0.12f, false);
	}
	// ---- a branch creaks in a strong gust
	CreakT -= Dt;
	if (CreakT <= 0.f && RustleVol > 0.05f)
	{
		CreakT = FMath::FRandRange(4.f, 9.f);
		if (StrengthAt(RustleAt) > 0.6f) FRobotSound::Play(this, TEXT("al_creak"), RustleAt - FVector(0.f, 0.f, 150.f), FMath::FRandRange(0.2f, 0.32f), 60.f, 0.1f, false);
	}
}
