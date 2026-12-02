#include "RobotCityAir.h"
#include "RobotArena.h"
#include "RobotAutumnWind.h"
#include "RobotCityArt.h"
#include "RobotVillageScenery.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraSystemInstance.h"
#include "NiagaraSystemInstanceController.h"
#include "NiagaraEmitterInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"

namespace
{
	const int32 GDripSlots = 5, GDustSlots = 3, GMoteSlot = GDripSlots + GDustSlots;
}

ARobotCityAir::ARobotCityAir()
{
	PrimaryActorTick.bCanEverTick = true;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

ARobotCityAir* ARobotCityAir::Create(ARobotArena* Arena)
{
	UWorld* W = Arena ? Arena->GetWorld() : nullptr;
	UNiagaraSystem* Sys = FRobotCityArt::Fx(TEXT("NS_SC_Air"));
	if (!W || !Sys || W->GetNetMode() == NM_DedicatedServer) return nullptr;
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ARobotCityAir* A = W->SpawnActor<ARobotCityAir>(ARobotCityAir::StaticClass(), FTransform::Identity, P);
	if (!A) return nullptr;
	A->Fx = Sys;
	for (int32 i = 0; i <= GMoteSlot; ++i)
	{
		UNiagaraComponent* C = NewObject<UNiagaraComponent>(A);
		C->SetAsset(Sys);
		C->SetAutoActivate(false);
		C->SetupAttachment(A->RootComponent);
		C->SetCastShadow(false);
		C->RegisterComponent();
		C->SetVariableFloat(TEXT("User.Rate"), 0.f);
		A->Pool.Add(C);
	}
	return A;
}

void ARobotCityAir::AddDrip(const FVector& At, float SpreadCm) { FSpot S; S.At = At; S.Spread = SpreadCm; Drips.Add(S); }
void ARobotCityAir::AddDust(const FVector& At, float SpreadCm) { FSpot S; S.At = At; S.Spread = SpreadCm; Dusts.Add(S); }

int32 ARobotCityAir::Alive(int32* OutActive) const
{
	int32 N = 0, Act = 0;
	// (read on the game thread between ticks, for the review commands' counters only)
	for (const UNiagaraComponent* C : Pool)
		if (C && C->IsActive())
		{
			++Act;
			if (FNiagaraSystemInstanceControllerConstPtr Ctl = C->GetSystemInstanceController())
				if (Ctl->IsValid()) if (const FNiagaraSystemInstance* Si = Ctl->GetSystemInstance_Unsafe())
					for (const FNiagaraEmitterInstanceRef& E : Si->GetEmitters()) N += E->GetNumParticles();
		}
	if (OutActive) *OutActive = Act;
	return N;
}

void ARobotCityAir::Feed(int32 Slot, const FVector& At, float Radius, float Rate, float Life, const FVector& Vel, const FVector& Accel, float Turb, const FLinearColor& Col, const FVector2D& Size)
{
	if (!Pool.IsValidIndex(Slot) || !Pool[Slot]) return;
	UNiagaraComponent* C = Pool[Slot];
	static const FName NRate(TEXT("User.Rate")), NLife(TEXT("User.Lifetime")), NRadius(TEXT("User.Radius")), NVel(TEXT("User.Velocity")), NAcc(TEXT("User.Acceleration")), NTurb(TEXT("User.Turbulence")), NCol(TEXT("User.Color")), NSize(TEXT("User.Size"));
	if (Rate <= 0.f) { C->SetVariableFloat(NRate, 0.f); return; }
	C->SetWorldLocation(At);
	if (!C->IsActive()) C->Activate(false);
	C->SetVariableFloat(NRate, Rate);
	C->SetVariableFloat(NLife, Life);
	C->SetVariableFloat(NRadius, Radius);
	C->SetVariableVec3(NVel, Vel);
	C->SetVariableVec3(NAcc, Accel);
	C->SetVariableFloat(NTurb, Turb);
	C->SetVariableLinearColor(NCol, Col);
	C->SetVariableVec2(NSize, Size);
}

void ARobotCityAir::Tick(float Dt)
{
	Super::Tick(Dt);
	DirectT -= Dt;
	if (DirectT > 0.f || !Pool.Num()) return;
	DirectT = 0.4f;
	APlayerCameraManager* Pcm = UGameplayStatics::GetPlayerCameraManager(this, 0);
	if (!Pcm) return;
	const FVector Cam = Pcm->GetCameraLocation();
	static const IConsoleVariable* Quality = IConsoleManager::Get().FindConsoleVariable(TEXT("sg.EffectsQuality"));
	const int32 Q = Quality ? Quality->GetInt() : 2;
	const float Scale = Q <= 0 ? 0.4f : Q == 1 ? 0.7f : 1.f;
	const float Reach = Q <= 0 ? 5000.f : 9000.f;
	const ARobotAutumnWind* Wind = ARobotAutumnWind::Find(this);
	auto Nearest = [&](const TArray<FSpot>& Spots, int32 N, TArray<int32>& Out)
	{
		TArray<int32> Idx;
		for (int32 i = 0; i < Spots.Num(); ++i) if (FVector::DistSquared(Spots[i].At, Cam) < Reach * Reach) Idx.Add(i);
		Idx.Sort([&](int32 A, int32 B) { return FVector::DistSquared(Spots[A].At, Cam) < FVector::DistSquared(Spots[B].At, Cam); });
		Idx.SetNum(FMath::Min(Idx.Num(), N));
		Out = Idx;
	};
	// ---- drips: short bright streaks falling straight (the wind barely moves a drop)
	TArray<int32> Near;
	Nearest(Drips, GDripSlots, Near);
	for (int32 s = 0; s < GDripSlots; ++s)
	{
		if (!Near.IsValidIndex(s)) { Feed(s, FVector::ZeroVector, 0.f, 0.f, 1.f, FVector::ZeroVector, FVector::ZeroVector, 0.f, FLinearColor::White, FVector2D::UnitVector); continue; }
		const FSpot& Sp = Drips[Near[s]];
		const float Fall = FMath::Max(Sp.At.Z - FRobotGround::Z(Sp.At.X, Sp.At.Y), 100.f);
		const float Life = FMath::Clamp(FMath::Sqrt(2.f * Fall / 980.f), 0.25f, 1.7f);
		Feed(s, Sp.At, Sp.Spread, 5.f * Scale, Life, FVector(0.f, 0.f, -60.f), FVector(0.f, 0.f, -980.f), 0.f, FLinearColor(0.62f, 0.68f, 0.72f, 0.5f), FVector2D(1.6f, 14.f));
	}
	// ---- dust: a thin sifting, a shower as a gust passes
	Nearest(Dusts, GDustSlots, Near);
	for (int32 s = 0; s < GDustSlots; ++s)
	{
		const int32 Slot = GDripSlots + s;
		if (!Near.IsValidIndex(s)) { Feed(Slot, FVector::ZeroVector, 0.f, 0.f, 1.f, FVector::ZeroVector, FVector::ZeroVector, 0.f, FLinearColor::White, FVector2D::UnitVector); continue; }
		const FSpot& Sp = Dusts[Near[s]];
		const float Wd = Wind ? Wind->StrengthAt(Sp.At) : 0.3f;
		const FVector Blow = Wind ? Wind->Direction() * ARobotAutumnWind::SpeedMs(Wd) * 60.f : FVector::ZeroVector;
		const float Rate = (1.5f + 60.f * FMath::Square(FMath::Max(0.f, Wd - 0.42f))) * Scale;
		Feed(Slot, Sp.At, Sp.Spread, Rate, 4.5f, Blow * 0.3f + FVector(0.f, 0.f, -40.f), Blow * 0.8f + FVector(0.f, 0.f, -120.f), 70.f + 200.f * Wd, FLinearColor(0.52f, 0.5f, 0.45f, 0.16f), FVector2D(34.f, 34.f));
	}
	// ---- motes round the camera, on the wind
	if (Q >= 1)
	{
		const float Wd = Wind ? Wind->StrengthAt(Cam) : 0.3f;
		const FVector Blow = Wind ? Wind->Direction() * ARobotAutumnWind::SpeedMs(Wd) * 100.f : FVector(60.f, 0.f, 0.f);
		Feed(GMoteSlot, Cam - Blow.GetSafeNormal() * 600.f + FVector(0.f, 0.f, 150.f), 1500.f, 14.f * Scale, 7.f, Blow * 0.5f, Blow * 0.4f + FVector(0.f, 0.f, -6.f), 90.f, FLinearColor(0.8f, 0.76f, 0.66f, 0.2f), FVector2D(2.6f, 2.6f));
	}
	else Feed(GMoteSlot, FVector::ZeroVector, 0.f, 0.f, 1.f, FVector::ZeroVector, FVector::ZeroVector, 0.f, FLinearColor::White, FVector2D::UnitVector);
}
