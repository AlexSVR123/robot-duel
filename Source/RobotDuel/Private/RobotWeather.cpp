// Mountain weather for Frostpeak Pass: the whiteout cycle. See RobotWeather.h.
#include "RobotWeather.h"
#include "RobotDesertWeather.h"
#include "RobotTropicalWeather.h"
#include "RobotMarsWeather.h"
#include "RobotWinterLayout.h"
#include "RobotWinterArt.h"

#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "RobotCombat.h"
#include "RobotDuelGameMode.h"
#include "RobotOnline.h"
#include "RobotProjectile.h" // FRobotShapes
#include "RobotSound.h"
#include "RobotVillageScenery.h"
#include "Components/AudioComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Camera/PlayerCameraManager.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"

namespace
{
	TWeakObjectPtr<ARobotWeather> GWeather;
	// the particle budget: wind-driven flakes in two layers round the camera (CPU, shelter aware), veils (the front's
	// wall, crest plumes, gust sheets), ground drift streamers; Niagara adds at most ~900 sprites on top (StepNiagara)
	constexpr int32 NearFlakes = 900, MidFlakes = 520, FlakeCount = NearFlakes + MidFlakes;
	constexpr int32 FrontVeils = 34, CrestVeils = 16, GustVeils = 26, VeilCount = FrontVeils + CrestVeils + GustVeils;
	constexpr int32 GroundCount = 90;
	constexpr float NearHalf = 1500.f, MidHalf = 4200.f;
	float Smooth01(float T) { T = FMath::Clamp(T, 0.f, 1.f); return T * T * (3.f - 2.f * T); }
	/** the look at the storm's height */
	FRobotWeatherLook Whiteout()
	{
		FRobotWeatherLook L;
		L.Sun = 0.7f; L.SunPitch = -30.f; L.SunColor = FLinearColor(0.86f, 0.9f, 1.f);
		L.Sky = 2.1f; L.SkyColor = FLinearColor(0.82f, 0.86f, 0.93f);
		L.Fog = 0.33f; L.FogFalloff = 0.004f; L.FogStart = 380.f; L.FogColor = FLinearColor(0.8f, 0.83f, 0.88f); L.VolFog = 1.5f;
		L.Snow = 1.f; L.Fall = 1.8f; L.Wind = 17.f; L.Sight = 20.f;
		L.Exposure = 0.1f; L.Saturation = 0.6f; L.Gain = FLinearColor(0.97f, 1.f, 1.05f);
		return L;
	}
	/** crests the wind tears spindrift from: map x, z and height above the ground there */
	const FVector3f GCrests[] = {
		{ -104.f, 30.f, 6.f }, { -104.f, -34.f, 6.f }, { 104.f, 32.f, 6.f }, { 104.f, -30.f, 6.f }, { -100.f, 160.f, 5.f }, { -100.f, -160.f, 5.f },
		{ 100.f, 160.f, 5.f }, { 100.f, -160.f, 5.f }, { -330.f, 120.f, 8.f }, { -330.f, -120.f, 8.f }, { -20.f, 185.f, 4.f }, { 20.f, -139.f, 4.f },
		{ -300.f, 230.f, 8.f }, { -300.f, -230.f, 8.f }, { -360.f, 20.f, 10.f }, { 0.f, 290.f, 8.f } };
}

// ------------------------------------------------------------------ looks

FRobotWeatherLook FRobotWeatherLook::Of(ERobotWeather W)
{
	FRobotWeatherLook L; // clear: a low amber sun, blue shade
	switch (W)
	{
	case ERobotWeather::Overcast:
		L.Sun = 3.6f; L.SunPitch = -22.f; L.SunColor = FLinearColor(0.92f, 0.93f, 1.f);
		L.Sky = 1.9f; L.SkyColor = FLinearColor(0.86f, 0.9f, 0.96f);
		L.Fog = 0.009f; L.FogFalloff = 0.045f; L.FogStart = 1800.f; L.FogColor = FLinearColor(0.72f, 0.76f, 0.83f); L.VolFog = 0.6f;
		L.Snow = 0.05f; L.Fall = 0.9f; L.Wind = 2.5f;
		L.Exposure = -0.1f; L.Saturation = 0.86f; L.Gain = FLinearColor(0.99f, 1.f, 1.02f);
		break;
	case ERobotWeather::Blizzard: return Whiteout();
	default: break;
	}
	return L;
}

FRobotWeatherLook FRobotWeatherLook::Lerp(const FRobotWeatherLook& A, const FRobotWeatherLook& B, float T)
{
	FRobotWeatherLook L;
	auto F = [T](float X, float Y) { return FMath::Lerp(X, Y, T); };
	L.Sun = F(A.Sun, B.Sun); L.SunPitch = F(A.SunPitch, B.SunPitch); L.SunColor = FMath::Lerp(A.SunColor, B.SunColor, T);
	L.Sky = F(A.Sky, B.Sky); L.SkyColor = FMath::Lerp(A.SkyColor, B.SkyColor, T);
	// fog thickens late and clears early, so the storm reads as a wall arriving rather than a fade
	const float Tf = B.Fog > A.Fog ? T * T * T : 1.f - FMath::Pow(1.f - T, 3.f);
	L.Fog = FMath::Lerp(A.Fog, B.Fog, Tf); L.FogFalloff = F(A.FogFalloff, B.FogFalloff); L.FogStart = FMath::Lerp(A.FogStart, B.FogStart, FMath::Sqrt(T));
	L.FogColor = FMath::Lerp(A.FogColor, B.FogColor, T); L.VolFog = F(A.VolFog, B.VolFog);
	L.Snow = F(A.Snow, B.Snow); L.Fall = F(A.Fall, B.Fall); L.Wind = F(A.Wind, B.Wind);
	L.Sight = A.Sight <= 0.f && B.Sight <= 0.f ? 0.f : F(A.Sight > 0.f ? A.Sight : 400.f, B.Sight > 0.f ? B.Sight : 400.f);
	L.Exposure = F(A.Exposure, B.Exposure); L.Saturation = F(A.Saturation, B.Saturation); L.Gain = FMath::Lerp(A.Gain, B.Gain, T);
	return L;
}

// ------------------------------------------------------------------ actor

ARobotWeather::ARobotWeather()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bTickEvenWhenPaused = false;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));
}

ARobotWeather* ARobotWeather::Find(const UObject* Context)
{
	ARobotWeather* W = GWeather.Get();
	return W && Context && W->GetWorld() == Context->GetWorld() && !W->IsActorBeingDestroyed() ? W : nullptr;
}

float ARobotWeather::SightFor(float K)
{
	// the same number the fog is tuned to: nothing until the storm bites, about 20 m at its height
	if (K < 0.3f) return 0.f;
	return FMath::Lerp(150.f, 20.f, Smooth01((K - 0.3f) / 0.6f));
}

bool ARobotWeather::Hides(const UObject* Context, const FVector& Target, float DistM)
{
	if (const auto* D=ARobotDesertWeather::Find(Context)) return DistM>D->Sight();
	if (const auto* T = ARobotTropicalWeather::Find(Context)) return DistM > T->Sight();
	if (const auto* M = ARobotMarsWeather::Find(Context)) return DistM > M->Sight();
	const ARobotWeather* W = Find(Context);
	if (!W) return false;
	const FVector2D P(Target.Y / 100.f, Target.X / 100.f); // map metres
	// the storm where the target stands (the front may not have reached it yet)
	const float Sight = SightFor(W->StormAt(P));
	if (Sight > 0.f && DistM > Sight) return true;
	// the woods hide only while they stand: a burnt-out stand of black trunks hides nothing
	if (DistM <= RobotWinter::HideRange || !RobotWinter::InWood(P)) return false;
	const ARobotVillageScenery* S = ARobotVillageScenery::Get();
	return !S || S->CoverAt(P, 7.f);
}

UInstancedStaticMeshComponent* ARobotWeather::MakeIsm(UStaticMesh* Mesh, UMaterialInterface* M, int32 N, TArray<FTransform>& X, bool bCustom)
{
	UInstancedStaticMeshComponent* C = NewObject<UInstancedStaticMeshComponent>(this);
	C->SetStaticMesh(Mesh);
	C->SetMaterial(0, M);
	C->SetMobility(EComponentMobility::Movable);
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	C->SetCastShadow(false);
	C->SetCanEverAffectNavigation(false);
	C->bAffectDistanceFieldLighting = false;
	C->SetupAttachment(RootComponent);
	if (bCustom) C->SetNumCustomDataFloats(2);
	C->RegisterComponent();
	X.Init(FTransform(FRotator::ZeroRotator, FVector(0, 0, -100000.f), FVector(0.001f)), N);
	C->AddInstances(X, false, true);
	return C;
}

void ARobotWeather::BeginPlay()
{
	Super::BeginPlay();
	GWeather = this;
	if (GetNetMode() != NM_DedicatedServer)
	{
		UMaterialInterface* FlakeM = FRobotWinterArt::Material(TEXT("M_FP_Flake"));
		if (!FlakeM) FlakeM = FRobotArt::Surface(this, FRobotSurface(FLinearColor(0.95f, 0.97f, 1.f), 0.f, 0.45f).Glow(FLinearColor(0.85f, 0.9f, 1.f), 0.45f));
		Flakes = MakeIsm(FRobotShapes::Plane(), FlakeM, FlakeCount, FlakeX, true);
		Veils = MakeIsm(FRobotShapes::Plane(), FlakeM, VeilCount, VeilX, true);
		Ground = MakeIsm(FRobotShapes::Plane(), FlakeM, GroundCount, GroundX, true);
		Flake.SetNum(FlakeCount);
		for (int32 i = 0; i < FlakeCount; ++i)
		{
			FFlake& F = Flake[i];
			F.Layer = i < NearFlakes ? 0 : 1;
			const float Hh = F.Layer ? MidHalf : NearHalf;
			F.P = FVector(FMath::FRandRange(-Hh, Hh), FMath::FRandRange(-Hh, Hh), FMath::FRandRange(-Hh * 0.4f, Hh * 0.7f));
			F.Speed = FMath::FRandRange(0.7f, 1.3f);
			F.Phase = FMath::FRandRange(0.f, 6.28f);
			// near: single flakes a couple of centimetres across; mid: soft clumps the eye reads as depth
			F.Size = F.Layer ? FMath::FRandRange(0.14f, 0.3f) : FMath::FRandRange(0.03f, 0.065f);
			Flakes->SetCustomDataValue(i, 0, F.Layer ? 0.8f : 1.f, false);
			Flakes->SetCustomDataValue(i, 1, F.Layer ? 0.6f : 0.f, false);
		}
		for (int32 i = 0; i < VeilCount; ++i) { Veils->SetCustomDataValue(i, 0, i < FrontVeils ? 0.55f : 0.32f, false); Veils->SetCustomDataValue(i, 1, 1.f, false); }
		for (int32 i = 0; i < GroundCount; ++i) { Ground->SetCustomDataValue(i, 0, 0.3f, false); Ground->SetCustomDataValue(i, 1, 1.f, false); }
		Flakes->MarkRenderStateDirty(); Veils->MarkRenderStateDirty(); Ground->MarkRenderStateDirty();
		// the Niagara layers (authored by rd.FrostFxAuthor): absent = the CPU layers alone carry the storm
		auto Fx = [&](const TCHAR* Path) -> UNiagaraComponent*
		{
			UNiagaraSystem* Sys = LoadObject<UNiagaraSystem>(nullptr, Path, nullptr, LOAD_NoWarn | LOAD_Quiet);
			if (!Sys) return nullptr;
			UNiagaraComponent* C = NewObject<UNiagaraComponent>(this);
			C->SetAsset(Sys);
			C->SetupAttachment(RootComponent);
			C->SetAutoActivate(false);
			C->SetAutoDestroy(false);
			C->SetCastShadow(false);
			C->RegisterComponent();
			return C;
		};
		SnowFx = Fx(TEXT("/Game/Winter/FX/NS_FP_Snow.NS_FP_Snow"));
		VeilFx = Fx(TEXT("/Game/Winter/FX/NS_FP_Veil.NS_FP_Veil"));
	}
	Restart();
}

FString ARobotWeather::Name(ERobotWeather W)
{
	switch (W)
	{
	case ERobotWeather::Overcast: return TEXT("Overcast");
	case ERobotWeather::Snowfall: return TEXT("Snowfall");
	case ERobotWeather::Blizzard: return TEXT("Whiteout");
	case ERobotWeather::Fog: return TEXT("Valley fog");
	default: return TEXT("Clear");
	}
}

// ------------------------------------------------------------------ the storm's clock

ERobotStormPhase ARobotWeather::Phase() const
{
	const float T = St.Clock - St.StormStart;
	if (T < 0.f) return ERobotStormPhase::Calm;
	if (T < St.Warn) return ERobotStormPhase::Warning;
	if (T < St.Warn + St.Front) return ERobotStormPhase::Front;
	if (T < St.Warn + St.Front + St.Peak) return ERobotStormPhase::Peak;
	if (T < St.Warn + St.Front + St.Peak + St.Clear) return ERobotStormPhase::Clearing;
	return ERobotStormPhase::Calm;
}

float ARobotWeather::PhaseLeft() const
{
	const float T = St.Clock - St.StormStart;
	if (T < 0.f) return -T;
	if (T < St.Warn) return St.Warn - T;
	if (T < St.Warn + St.Front) return St.Warn + St.Front - T;
	if (T < St.Warn + St.Front + St.Peak) return St.Warn + St.Front + St.Peak - T;
	return FMath::Max(0.f, St.Warn + St.Front + St.Peak + St.Clear - T);
}

float ARobotWeather::FrontX() const
{
	// the wall sets out from the glacier's head five seconds before the warning ends and crosses the pass in St.Front
	const float T = St.Clock - (St.StormStart + St.Warn - 5.f);
	const float V = (330.f + 800.f) / (5.f + FMath::Max(1.f, St.Front));
	return -800.f + V * T;
}

float ARobotWeather::StormAt(const FVector2D& MapP) const
{
	const float T = St.Clock - St.StormStart;
	if (T < 0.f) return 0.f;
	const float Total = St.Warn + St.Front + St.Peak + St.Clear;
	if (T >= Total) return 0.f;
	// the warning: wind and haze rise to a fifth of the storm
	const float Pre = 0.2f * Smooth01(T / FMath::Max(1.f, St.Warn));
	if (T < St.Warn + St.Front)
	{
		// behind the wall the storm is whole; the wall is some 50 m deep along the wind's own line
		const float Along = MapP.X * 1.f + MapP.Y * 0.f;
		return FMath::Lerp(Pre, 1.f, Smooth01((FrontX() - Along) / 50.f));
	}
	if (T < St.Warn + St.Front + St.Peak) return 1.f;
	return 1.f - Smooth01((T - St.Warn - St.Front - St.Peak) / FMath::Max(1.f, St.Clear));
}

void ARobotWeather::Jump(ERobotStormPhase To, bool bInHold)
{
	bHold = bInHold;
	switch (To)
	{
	case ERobotStormPhase::Warning: St.StormStart = St.Clock; break;
	case ERobotStormPhase::Front: St.StormStart = St.Clock - St.Warn; break;
	case ERobotStormPhase::Peak: St.StormStart = St.Clock - St.Warn - St.Front - 0.1f; break;
	case ERobotStormPhase::Clearing: St.StormStart = St.Clock - St.Warn - St.Front - St.Peak; break;
	default: St.StormStart = St.Clock + 1.e6f; bHold = false; break;
	}
	if (To != ERobotStormPhase::Calm) { ++St.Count; SaidCount = St.Count; SaidPhase = uint8(To); }
}

void ARobotWeather::StormIn(float Seconds) { St.StormStart = St.Clock + FMath::Max(0.f, Seconds); bHold = false; }

void ARobotWeather::Restart()
{
	St = FRobotWeatherNet();
	St.Base = uint8(FMath::FRand() < 0.7f ? ERobotWeather::Clear : ERobotWeather::Overcast);
	// the first whiteout 90-150 s into the fight
	St.StormStart = FMath::FRandRange(90.f, 150.f);
	St.Warn = 12.f; St.Front = 7.f; St.Peak = 25.f; St.Clear = 20.f;
	St.WindDeg = FMath::FRandRange(14.f, 30.f);
	bHold = false; Tail = 0.f; SaidCount = 255; SaidPhase = 0; Cover = 0.f; DriftShown = -1.f;
	Now = FRobotWeatherLook::Of(ERobotWeather(St.Base));
	Apply();
}

void ARobotWeather::ServerStep(float Dt)
{
	ARobotDuelGameMode* G = GetWorld()->GetAuthGameMode<ARobotDuelGameMode>();
	if (!G) return;
	const int32 State = int32(G->State);
	if (G->State == ERobotMatchState::Countdown && LastState != State) Restart();
	LastState = State;
	if (G->State != ERobotMatchState::Fight) return;
	const ERobotStormPhase Before = Phase();
	St.Clock += Dt;
	if (bHold) St.StormStart += Dt; // the phase stands still
	const float T = St.Clock - St.StormStart, Total = St.Warn + St.Front + St.Peak + St.Clear;
	// snow comes down behind the wall and through the peak: most of a full cover from the first storm, the rest from the second
	if (T > St.Warn + St.Front * 0.5f && T < St.Warn + St.Front + St.Peak + St.Clear * 0.4f)
		St.Fresh = FMath::Min(1.f, St.Fresh + 0.72f * Dt / (St.Front * 0.5f + St.Peak + St.Clear * 0.4f));
	else if (T < 0.f || T > Total)
		// the sun takes it back slowly: a fifth in ten minutes of clear sky
		St.Fresh = FMath::Max(0.f, St.Fresh - (St.Base == uint8(ERobotWeather::Clear) ? 0.02f : 0.006f) * Dt / 60.f);
	// the next one, three to five minutes after this one has cleared
	if (T > Total) { St.StormStart = St.Clock + FMath::FRandRange(180.f, 300.f); }
	const ERobotStormPhase After = Phase();
	if (After != Before && !bHold)
	{
		if (After == ERobotStormPhase::Warning) { ++St.Count; }
		if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
		{
			const TCHAR* Say = After == ERobotStormPhase::Warning ? TEXT("Whiteout coming off the glacier from the west. Sight will drop to about 20 m: pick your flank.")
				: After == ERobotStormPhase::Peak ? TEXT("Whiteout. Markers of your own team and the three points still show; the enemy is as blind as you are.")
				: After == ERobotStormPhase::Clearing ? TEXT("The storm is passing. Fresh snow lies over the pass.") : nullptr;
			if (Say) C->Log(FString::Printf(TEXT("Weather: %s"), Say), FLinearColor(0.72f, 0.88f, 1.f));
		}
	}
	if (ARobotNetGameState* GS = ARobotNetGameState::Get(this)) GS->Weather = St;
}

void ARobotWeather::Follow(float Dt)
{
	// a client: the server's state, with the clock run on locally between updates
	const ARobotNetGameState* GS = ARobotNetGameState::Get(this);
	if (!GS) return;
	const FRobotWeatherNet& N = GS->Weather;
	const float Local = St.Clock + (GS->MatchState == ERobotMatchState::Fight ? Dt : 0.f);
	const float Fresh = St.Fresh;
	const bool bInitialSnapshot=St.Clock<=0.f;
	St = N;
	St.Clock = FMath::Abs(N.Clock - Local) > 2.f ? N.Clock : FMath::Lerp(Local, N.Clock, FMath::Min(1.f, Dt * 2.f));
	St.Fresh = (bInitialSnapshot || FMath::Abs(N.Fresh - Fresh) > 0.3f) ? N.Fresh : FMath::FInterpTo(Fresh, N.Fresh, Dt, 1.5f);
}

FString ARobotWeather::Label() const
{
	const ERobotStormPhase P = Phase();
	const float Left = PhaseLeft();
	if (P == ERobotStormPhase::Warning || P == ERobotStormPhase::Front) return FString::Printf(TEXT("WHITEOUT in %.0f s  from the west"), P == ERobotStormPhase::Warning ? Left + St.Front * 0.5f : Left * 0.5f);
	if (P == ERobotStormPhase::Peak) return FString::Printf(TEXT("WHITEOUT  %.0f s  sight %.0f m"), Left, SightFor(1.f));
	if (P == ERobotStormPhase::Clearing) return FString::Printf(TEXT("Clearing  %.0f C  fresh snow"), Temp);
	const FString Wind = Now.Wind > 8.f ? TEXT("gale") : Now.Wind > 2.f ? TEXT("breeze") : TEXT("calm");
	FString S = FString::Printf(TEXT("%s  %.0f C  %s"), *Name(ERobotWeather(St.Base)), Temp, *Wind);
	if (Left < 600.f) S += FString::Printf(TEXT("  |  whiteout %d:%02d"), int32(Left) / 60, int32(Left) % 60);
	return S;
}

bool ARobotWeather::Banner(FString& Out, FLinearColor& Color) const
{
	const ERobotStormPhase P = Phase();
	if (P == ERobotStormPhase::Warning || P == ERobotStormPhase::Front)
	{
		Out = FString::Printf(TEXT("WHITEOUT FROM THE WEST  %.0f s"), P == ERobotStormPhase::Warning ? PhaseLeft() + St.Front * 0.5f : PhaseLeft() * 0.5f);
		Color = FLinearColor(1.f, 0.78f, 0.3f);
		return true;
	}
	if (P == ERobotStormPhase::Peak)
	{
		Out = FString::Printf(TEXT("WHITEOUT  %.0f s"), PhaseLeft());
		Color = FLinearColor(0.8f, 0.92f, 1.f);
		return true;
	}
	return false;
}

// ------------------------------------------------------------------ tick

void ARobotWeather::Tick(float Dt)
{
	Super::Tick(Dt);
	if (GetWorld()->GetAuthGameMode<ARobotDuelGameMode>()) ServerStep(Dt); else Follow(Dt);
	Vis += Dt;
	Cover = St.Fresh;
	const float Wr = FMath::DegreesToRadians(St.WindDeg);
	WindDir = FVector2D(FMath::Cos(Wr), FMath::Sin(Wr));

	APlayerController* PC = GetWorld()->GetFirstPlayerController();
	const bool bCam = PC && PC->PlayerCameraManager;
	const FVector Cam = bCam ? PC->PlayerCameraManager->GetCameraLocation() : LastCam;
	const FRotator CamRot = bCam ? PC->PlayerCameraManager->GetCameraRotation() : FRotator::ZeroRotator;
	const FVector2D CamMap(Cam.Y * 0.01f, Cam.X * 0.01f);
	CamK = StormAt(CamMap);
	// under a roof the storm is something you look out at: let the camera's own shelter ease in and out
	const float GroundZ = FRobotGround::Z(Cam.X, Cam.Y);
	const float Sh = Cam.Z < GroundZ + 1100.f ? RobotWinter::Shelter(CamMap) : 0.f;
	CamShelter = FMath::FInterpTo(CamShelter, Sh, Dt, 2.5f);
	// spindrift keeps streaming for a minute after the air has cleared
	Tail = Phase() == ERobotStormPhase::Peak || Phase() == ERobotStormPhase::Clearing ? 1.f : FMath::Max(0.f, Tail - Dt / 60.f);

	// gusts: the wind swings between a lull and a gust every few seconds
	GustT -= Dt;
	if (GustT <= 0.f) { GustT = FMath::FRandRange(1.5f, 4.f); GustK = FMath::FRandRange(-0.35f, 0.9f); }
	Gust = FMath::FInterpTo(Gust, GustK, Dt, 1.6f);

	Now = FRobotWeatherLook::Lerp(FRobotWeatherLook::Of(ERobotWeather(St.Base)), Whiteout(), CamK);
	Now.Sight = SightFor(CamK);
	Temp = FMath::Lerp(St.Base == uint8(ERobotWeather::Clear) ? -14.f : -10.f, -23.f, CamK);

	if (GetNetMode() == NM_DedicatedServer) return;
	ApplyT -= Dt;
	if (ApplyT <= 0.f) { ApplyT = 0.1f; Apply(); }
	StepFlakes(Dt, Cam, CamRot);
	StepVeils(Dt, Cam, CamRot);
	StepNiagara(Cam);
	StepDrifts();
	StepSound(Dt, Cam);
	LastCam = Cam;

	// the gale leans on the trees round the camera
	TreeT -= Dt;
	if (TreeT <= 0.f && Now.Wind > 6.f)
	{
		TreeT = 0.35f;
		const FVector WindV(WindDir.Y, WindDir.X, 0.f);
		const FVector A = Cam + FVector(FMath::FRandRange(-3500.f, 3500.f), FMath::FRandRange(-3500.f, 3500.f), 0.f);
		const FVector Ag(A.X, A.Y, FRobotGround::Z(A.X, A.Y) + 700.f);
		FRobotGround::AirPass(Ag - WindV * 1500.f, Ag + WindV * 1500.f, 0.3f + 0.5f * FMath::Max(0.f, Gust));
	}
}

void ARobotWeather::Apply()
{
	UWorld* W = GetWorld();
	if (!W) return;
	for (TActorIterator<ADirectionalLight> It(W); It; ++It)
	{
		It->SetActorRotation(FRotator(Now.SunPitch, 118.f, 0.f));
		if (UDirectionalLightComponent* L = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
		{
			L->SetIntensity(Now.Sun);
			L->SetLightColor(Now.SunColor);
		}
	}
	for (TActorIterator<ASkyLight> It(W); It; ++It)
		if (USkyLightComponent* C = It->GetLightComponent())
		{
			C->SetIntensity(Now.Sky);
			C->SetLightColor(Now.SkyColor);
		}
	for (TActorIterator<AExponentialHeightFog> It(W); It; ++It)
		if (UExponentialHeightFogComponent* F = It->GetComponent())
		{
			// the gust thickens and thins the murk a little, so the whiteout breathes instead of sitting as a flat veil
			F->SetFogDensity(Now.Fog * (1.f + 0.18f * Gust * CamK));
			F->SetFogHeightFalloff(Now.FogFalloff);
			F->SetStartDistance(Now.FogStart);
			F->SetFogInscatteringColor(Now.FogColor);
			F->SetVolumetricFogExtinctionScale(Now.VolFog);
			F->SetFogMaxOpacity(FMath::Lerp(1.f, 0.985f, CamK));
		}
	for (TActorIterator<APostProcessVolume> It(W); It; ++It)
	{
		if (It->Tags.Contains(TEXT("RobotVideoSettings"))) continue;
		FPostProcessSettings& S = It->Settings;
		S.bOverride_AutoExposureBias = true; S.AutoExposureBias = Now.Exposure;
		S.bOverride_ColorSaturation = true; S.ColorSaturation = FVector4(Now.Saturation, Now.Saturation, Now.Saturation * 1.03f, 1.f);
		S.bOverride_ColorGain = true; S.ColorGain = FVector4(Now.Gain.R, Now.Gain.G, Now.Gain.B, 1.f);
	}
	// the cloud deck drops and thickens as the storm comes on
	const float Kc = FMath::Max(CamK, Phase() == ERobotStormPhase::Warning ? Smooth01(1.f - PhaseLeft() / FMath::Max(1.f, St.Warn)) * 0.7f : 0.f);
	for (TActorIterator<AActor> It(W); It; ++It)
		if (It->Tags.Contains(TEXT("RobotClouds")))
			if (UVolumetricCloudComponent* C = It->FindComponentByClass<UVolumetricCloudComponent>())
			{
				C->SetLayerBottomAltitude(FMath::Lerp(3.6f, 1.4f, Kc));
				C->SetLayerHeight(FMath::Lerp(St.Base == uint8(ERobotWeather::Clear) ? 3.f : 7.f, 10.f, Kc));
			}
	// the materials: fresh snow, the storm, the wind (Unreal XY)
	const float WindK = FMath::Clamp(Now.Wind / 12.f, 0.05f, 1.5f) * (1.f + 0.35f * Gust);
	FRobotWinterArt::SetWeather(this, St.Fresh, CamK, FVector2D(WindDir.Y, WindDir.X), WindK);
	if (ARobotVillageScenery* Sc = ARobotVillageScenery::Get())
		if (FMath::Abs(Sc->SnowCover - St.Fresh) > 0.01f) Sc->SetSnowCover(St.Fresh);
}

void ARobotWeather::StepFlakes(float Dt, const FVector& Cam, const FRotator& CamRot)
{
	if (!Flakes) return;
	// light snow drifts down on an overcast day; in the storm every flake is out
	const float Any = FMath::Max(Now.Snow, CamK);
	if (Any < 0.01f && !Flakes->IsVisible()) return;
	if (Any < 0.01f) { Flakes->SetVisibility(false); return; }
	if (!Flakes->IsVisible()) Flakes->SetVisibility(true);
	const bool bJump = FVector::Dist(Cam, LastCam) > NearHalf;
	Dt = FMath::Min(Dt, 0.05f);
	const float Wind = Now.Wind * (1.f + 0.5f * Gust);
	const FVector WindV(WindDir.Y * Wind, WindDir.X * Wind, 0.f); // map (x, z) -> Unreal (Y, X), m/s
	const FVector Fwd = CamRot.Vector();
	for (int32 i = 0; i < FlakeCount; ++i)
	{
		FFlake& F = Flake[i];
		const float Hh = F.Layer ? MidHalf : NearHalf, Lo = -Hh * 0.45f, Hi = Hh * 0.7f;
		if (bJump) F.P = Cam + FVector(FMath::FRandRange(-Hh, Hh), FMath::FRandRange(-Hh, Hh), FMath::FRandRange(Lo, Hi));
		// driven by the wind, falling, and swirling: each flake rides its own slow eddy
		const float Sw = (0.5f + 0.5f * CamK) * (F.Layer ? 1.6f : 0.9f);
		const FVector Eddy(FMath::Sin(Vis * (0.9f + F.Speed) + F.Phase) * Sw, FMath::Cos(Vis * 1.3f + F.Phase * 1.7f) * Sw, FMath::Sin(Vis * 2.1f + F.Phase * 2.3f) * Sw * 0.8f);
		const FVector V = WindV * (0.65f + 0.35f * F.Speed) + Eddy + FVector(0.f, 0.f, -Now.Fall * F.Speed);
		F.P += V * Dt * 100.f;
		FVector Rel = F.P - Cam;
		if (Rel.X > Hh) F.P.X -= 2.f * Hh; else if (Rel.X < -Hh) F.P.X += 2.f * Hh;
		if (Rel.Y > Hh) F.P.Y -= 2.f * Hh; else if (Rel.Y < -Hh) F.P.Y += 2.f * Hh;
		if (Rel.Z > Hi) F.P.Z -= (Hi - Lo); else if (Rel.Z < Lo) F.P.Z += (Hi - Lo);
		Rel = F.P - Cam;
		const FVector2D Mp(F.P.Y * 0.01f, F.P.X * 0.01f);
		// how much of the storm is at this flake (the wall may be only half way across the view)
		const float K = FMath::Max(Now.Snow * 0.6f, StormAt(Mp));
		bool bShow = (float(i % 97) / 97.f) < K * 1.05f;
		if (bShow)
		{
			const float G = FRobotGround::Z(F.P.X, F.P.Y);
			if (F.P.Z < G + 8.f) bShow = false;
			// nothing falls through a roof: under the adit's rock, the bays and the halls the air is still
			else if (F.P.Z < G + 950.f && RobotWinter::Shelter(Mp) > 0.5f) bShow = false;
		}
		if (!bShow) { FlakeX[i].SetScale3D(FVector(0.001f)); FlakeX[i].SetLocation(F.P); continue; }
		// a billboard stretched along its own flight as the camera sees it
		const FVector Vs = (V - Fwd * FVector::DotProduct(V, Fwd));
		const float Sp = Vs.Size();
		const FVector Along = Sp > 0.05f ? Vs / Sp : FVector::UpVector;
		const float Streak = 1.f + FMath::Clamp(Sp * (F.Layer ? 0.05f : 0.085f), 0.f, F.Layer ? 1.4f : 2.6f);
		const float Near = FMath::Clamp((Rel.Size() - 70.f) / 140.f, 0.f, 1.f);
		const FQuat Rot = FRotationMatrix::MakeFromZX(-Fwd, Along).ToQuat();
		FlakeX[i] = FTransform(Rot, F.P, FVector(F.Size * Streak, F.Size, 1.f) * FMath::Max(Near, 0.001f));
	}
	Flakes->BatchUpdateInstancesTransforms(0, FlakeX, true, true, true);
}

void ARobotWeather::StepVeils(float Dt, const FVector& Cam, const FRotator& CamRot)
{
	if (!Veils || !Ground) return;
	const ERobotStormPhase Ph = Phase();
	const bool bOn = Ph != ERobotStormPhase::Calm || Tail > 0.01f || Now.Wind > 4.f;
	if (!bOn) { if (Veils->IsVisible()) { Veils->SetVisibility(false); Ground->SetVisibility(false); } return; }
	if (!Veils->IsVisible()) { Veils->SetVisibility(true); Ground->SetVisibility(true); }
	const FVector Fwd = CamRot.Vector();
	const FQuat Face = FRotationMatrix::MakeFromZX(-Fwd, FVector::UpVector).ToQuat();
	const FVector WindV(WindDir.Y, WindDir.X, 0.f);
	const FTransform Gone(FRotator::ZeroRotator, FVector(0, 0, -100000.f), FVector(0.001f));
	int32 I = 0;
	// ---- the wall: billows of blown snow standing 70 m high along the front as it crosses the pass
	const float Fx = FrontX();
	const bool bWall = (Ph == ERobotStormPhase::Warning && PhaseLeft() < 5.f) || Ph == ERobotStormPhase::Front;
	for (int32 k = 0; k < FrontVeils; ++k, ++I)
	{
		if (!bWall || Fx > 420.f) { VeilX[I] = Gone; continue; }
		const int32 Row = k % 2;
		const float Z = -330.f + (k / 2) * (660.f / (FrontVeils / 2 - 1)) + 14.f * FMath::Sin(Vis * 0.7f + k);
		const float X = Fx + 30.f + 16.f * FMath::Sin(Vis * 0.9f + k * 1.7f) - Row * 26.f;
		FVector P(Z * 100.f, X * 100.f, 0.f);
		P.Z = FMath::Max(FRobotGround::Z(P.X, P.Y), -500.f) + (Row ? 5200.f : 1700.f) + 400.f * FMath::Sin(Vis * 1.1f + k * 2.3f);
		const float Sz = (Row ? 82.f : 62.f) * (1.f + 0.12f * FMath::Sin(Vis * 1.3f + k));
		VeilX[I] = FTransform(Face, P, FVector(Sz * 1.15f, Sz, 1.f));
	}
	// ---- plumes torn off the crests: from the warning on, and for a minute after the storm
	const float Plume = FMath::Max3(Ph == ERobotStormPhase::Warning ? Smooth01(1.f - PhaseLeft() / FMath::Max(1.f, St.Warn)) : 0.f, Ph != ERobotStormPhase::Calm ? 1.f : 0.f, Tail * 0.8f);
	for (int32 k = 0; k < CrestVeils; ++k, ++I)
	{
		if (Plume < 0.02f) { VeilX[I] = Gone; continue; }
		const FVector3f& C = GCrests[k % UE_ARRAY_COUNT(GCrests)];
		const float Life = 5.f + (k % 3), Age = FMath::Fmod(Vis + k * 1.37f, Life), T = Age / Life;
		FVector P(C.Y * 100.f, C.X * 100.f, 0.f);
		P.Z = FRobotGround::Z(P.X, P.Y) + C.Z * 100.f + 500.f * T;
		P += WindV * (Age * 1300.f);
		const float Sz = (10.f + 26.f * T) * Plume;
		// (the plane's X runs across the view here: long along the wind, low)
		VeilX[I] = FTransform(Face, P, FVector(Sz * 1.9f, Sz * 0.7f, 1.f) * FMath::Sin(T * PI));
	}
	// ---- gust sheets: soft veils that sweep past at mid distance and give the whiteout its depth
	for (int32 k = 0; k < GustVeils; ++k, ++I)
	{
		if (CamK < 0.15f) { VeilX[I] = Gone; continue; }
		const float Life = 2.6f + (k % 4) * 0.5f, Age = FMath::Fmod(Vis + k * 0.61f, Life), T = Age / Life;
		const int32 Gen = FMath::FloorToInt((Vis + k * 0.61f) / Life);
		const float Rx = RobotWinter::LHash(k, Gen, 3) - 0.5f, Ry = RobotWinter::LHash(k, Gen, 4) - 0.5f;
		FVector P = Cam + FVector(Rx, Ry, 0.f) * 9000.f - WindV * 2500.f + WindV * (Age * Now.Wind * 100.f);
		const float G = FRobotGround::Z(P.X, P.Y);
		P.Z = G + 300.f + 900.f * RobotWinter::LHash(k, Gen, 5);
		const FVector2D Mp(P.Y * 0.01f, P.X * 0.01f);
		const float Open = (1.f - RobotWinter::Shelter(Mp)) * FMath::Clamp(((P - Cam).Size() - 900.f) / 900.f, 0.f, 1.f);
		const float Sz = (9.f + 9.f * RobotWinter::LHash(k, Gen, 6)) * CamK * Open * FMath::Sin(T * PI);
		VeilX[I] = FTransform(Face, P, FVector(FMath::Max(Sz * 2.4f, 0.001f), FMath::Max(Sz, 0.001f), 1.f));
	}
	Veils->BatchUpdateInstancesTransforms(0, VeilX, true, true, true);
	// ---- ground drift: long low streamers running over the snow with the wind, in world space round the camera
	const float Run = FMath::Max3(FMath::Clamp((Now.Wind - 3.f) / 9.f, 0.f, 1.f), CamK, Tail * 0.7f);
	const FQuat Flat = FRotator(0.f, FMath::RadiansToDegrees(FMath::Atan2(WindV.Y, WindV.X)), 0.f).Quaternion();
	for (int32 k = 0; k < GroundCount; ++k)
	{
		if (Run < 0.03f) { GroundX[k] = Gone; continue; }
		const float Life = 3.f + (k % 5) * 0.5f, Age = FMath::Fmod(Vis + k * 0.37f, Life), T = Age / Life;
		const int32 Gen = FMath::FloorToInt((Vis + k * 0.37f) / Life);
		const float Span = 13000.f;
		const FVector Cell(FMath::FloorToFloat(Cam.X / Span) * Span, FMath::FloorToFloat(Cam.Y / Span) * Span, 0.f);
		FVector P = Cell + FVector(RobotWinter::LHash(k, Gen, 7), RobotWinter::LHash(k, Gen, 8), 0.f) * Span * 2.f - FVector(Span * 0.5f, Span * 0.5f, 0.f);
		P += WindV * (Age * (500.f + Now.Wind * 70.f));
		const FVector2D Mp(P.Y * 0.01f, P.X * 0.01f);
		if (RobotWinter::Shelter(Mp) > 0.3f || RobotWinter::RockDepth(Mp.X, Mp.Y) > 2.f) { GroundX[k] = Gone; continue; }
		P.Z = FRobotGround::Z(P.X, P.Y) + 28.f + 30.f * T;
		const float A = FMath::Sin(T * PI) * Run;
		GroundX[k] = FTransform(Flat, P, FVector((7.f + 6.f * T) * A, (1.6f + 1.2f * T) * A, 1.f));
	}
	Ground->BatchUpdateInstancesTransforms(0, GroundX, true, true, true);
	(void)Dt;
}

void ARobotWeather::StepNiagara(const FVector& Cam)
{
	// Niagara: a sphere of wind-driven sprites that travels with the camera (world-space particles, so the emitter's
	// move never drags them along). Rate x lifetime caps it: 250 x 3 s flakes, 24 x 5 s veils.
	const float Open = 1.f - 0.9f * CamShelter;
	const float Wind = Now.Wind * (1.f + 0.5f * Gust);
	const FVector Vel(WindDir.Y * Wind * 100.f, WindDir.X * Wind * 100.f, -Now.Fall * 100.f);
	auto Drive = [&](UNiagaraComponent* C, float Rate, float Size, float Alpha, float Lead)
	{
		if (!C) return;
		if (Rate < 1.f) { if (C->IsActive()) C->Deactivate(); return; }
		if (!C->IsActive()) C->Activate(true);
		// lead the camera up the wind so the sprites are already in flight when they cross the view
		C->SetWorldLocation(Cam - FVector(WindDir.Y, WindDir.X, 0.f) * Lead);
		C->SetVariableFloat(TEXT("User.SpawnRate"), Rate);
		C->SetVariableVec3(TEXT("User.Velocity"), Vel);
		C->SetVariableVec2(TEXT("User.SpriteSize"), FVector2D(Size * (1.f + FMath::Min(2.f, Wind * 0.06f)), Size));
		C->SetVariableLinearColor(TEXT("User.Color"), FLinearColor(1.f, 1.f, 1.f, Alpha));
		C->SetVariableFloat(TEXT("User.Turbulence"), 300.f + 700.f * CamK);
	};
	Drive(SnowFx, 250.f * CamK * Open, 5.f, 0.9f, 1400.f);
	Drive(VeilFx, 24.f * FMath::Square(CamK) * Open, 650.f, 1.f, 2600.f);
}

void ARobotWeather::StepDrifts()
{
	// fresh drifts in the lee of every piece of cover: they grow with the storm's snow and stay. No collision, and
	// never higher than a robot's shin, so nothing a robot or the AI planned on changes.
	if (!bDriftsBuilt)
	{
		ARobotArena* A = ARobotArena::Find(this);
		ARobotVillageScenery* Sc = ARobotVillageScenery::Get();
		if (!A || !Sc || A->Pillars.Num() == 0) return;
		bDriftsBuilt = true;
		for (const FVector2D& P : A->Pillars)
		{
			if (DriftSpots.Num() >= 150) break;
			const FVector2D Mp(P.Y * 0.01f, P.X * 0.01f);
			// downwind of the cover, tapering away from it
			const FVector2D Lee = Mp + WindDir * 3.4f;
			if (RobotWinter::Blocked(Lee.X, Lee.Y, 1.f) || RobotWinter::Shelter(Lee) > 0.2f || RobotWinter::OnIce(Lee.X, Lee.Y) == false && RobotWinter::TrackDist(Lee) < 2.f) continue;
			FDriftSpot D;
			D.At = FVector(Lee.Y * 100.f, Lee.X * 100.f, Sc->H(Lee) * 100.f - 25.f);
			D.Size = FVector(FMath::FRandRange(5.f, 8.f), FMath::FRandRange(2.6f, 3.8f), FMath::FRandRange(1.f, 1.5f));
			D.Yaw = FMath::RadiansToDegrees(FMath::Atan2(WindDir.X, WindDir.Y)) + FMath::FRandRange(-12.f, 12.f);
			DriftSpots.Add(D);
		}
		// and long ones across the open ground, where the old dunes lie
		FRandomStream Rng(771);
		for (int32 i = 0; i < 500 && DriftSpots.Num() < 230; ++i)
		{
			const FVector2D Mp(Rng.FRandRange(-300.f, 250.f), Rng.FRandRange(-262.f, 262.f));
			if (RobotWinter::Blocked(Mp.X, Mp.Y, 5.f) || RobotWinter::Shelter(Mp) > 0.f || RobotWinter::TrackDist(Mp) < 5.f || RobotWinter::OnIce(Mp.X, Mp.Y)) continue;
			FDriftSpot D;
			D.At = FVector(Mp.Y * 100.f, Mp.X * 100.f, Sc->H(Mp) * 100.f - 30.f);
			D.Size = FVector(Rng.FRandRange(7.f, 13.f), Rng.FRandRange(3.f, 5.f), Rng.FRandRange(0.8f, 1.3f));
			D.Yaw = FMath::RadiansToDegrees(FMath::Atan2(WindDir.X, WindDir.Y)) + 90.f + Rng.FRandRange(-15.f, 15.f);
			DriftSpots.Add(D);
		}
		Drifts = MakeIsm(FRobotShapes::Sphere(), Sc->SnowMat(), DriftSpots.Num(), DriftX, false);
		Drifts->SetCastShadow(true);
	}
	if (!Drifts || FMath::Abs(DriftShown - St.Fresh) < 0.015f) return;
	DriftShown = St.Fresh;
	const float K = Smooth01(St.Fresh);
	for (int32 i = 0; i < DriftSpots.Num(); ++i)
	{
		const FDriftSpot& D = DriftSpots[i];
		DriftX[i] = K < 0.02f ? FTransform(FRotator::ZeroRotator, D.At - FVector(0, 0, 1000.f), FVector(0.001f))
			: FTransform(FRotator(0.f, D.Yaw, 0.f), D.At, FVector(D.Size.X * (0.6f + 0.4f * K), D.Size.Y * (0.6f + 0.4f * K), D.Size.Z * K));
	}
	Drifts->BatchUpdateInstancesTransforms(0, DriftX, true, true, true);
}

void ARobotWeather::StepSound(float Dt, const FVector& Cam)
{
	// the gale: a low moan that comes from up the wind, cross-faded takes, hissing gusts on top. Under a roof it is
	// a dull rumble. Kept well under the guns: at the storm's height it peaks near half a gun's level.
	const float Level = FMath::Max3(CamK, Tail * 0.25f, FMath::Clamp((Now.Wind - 3.f) / 14.f, 0.f, 1.f) * 0.5f);
	const float Vol = Level * (0.34f + 0.1f * Gust) * (1.f - 0.5f * CamShelter);
	const FVector From = Cam - FVector(WindDir.Y, WindDir.X, 0.f) * 2600.f + FVector(0, 0, 300.f);
	for (TWeakObjectPtr<UAudioComponent>& L : WindLoop)
		if (UAudioComponent* C = L.Get())
		{
			C->SetWorldLocation(From);
			C->SetVolumeMultiplier(FMath::Max(0.001f, Vol * FRobotSound::Volume));
		}
	LoopT -= Dt;
	if (Level > 0.03f && LoopT <= 0.f)
	{
		LoopT = 7.8f; // the takes are 9 s with soft ends: they overlap
		LoopI ^= 1;
		WindLoop[LoopI] = FRobotSound::Play(this, CamShelter > 0.5f ? TEXT("wind_shelter") : TEXT("wind_low"), From, FMath::Max(0.02f, Vol), 400.f, 0.04f, true);
	}
	GustSoundT -= Dt;
	if (CamK > 0.4f && GustSoundT <= 0.f)
	{
		GustSoundT = FMath::FRandRange(3.f, 6.5f);
		if (CamShelter < 0.6f) FRobotSound::Play(this, TEXT("wind_gust"), From + FVector(FMath::FRandRange(-1500.f, 1500.f), FMath::FRandRange(-1500.f, 1500.f), 0.f), 0.3f * CamK * (1.f - CamShelter), 300.f, 0.12f, false);
	}
}

// ------------------------------------------------------------------ console

namespace
{
	ARobotWeather* ConsoleWeather(UWorld* World, const TCHAR* Cmd)
	{
		ARobotWeather* W = nullptr;
		for (TActorIterator<ARobotWeather> It(World); It; ++It) { W = *It; break; }
		if (!W) { UE_LOG(LogTemp, Warning, TEXT("%s: no weather here (play Frostpeak Pass)"), Cmd); return nullptr; }
		if (!World->GetAuthGameMode<ARobotDuelGameMode>()) { UE_LOG(LogTemp, Warning, TEXT("%s: the host decides the weather"), Cmd); return nullptr; }
		return W;
	}
}

static FAutoConsoleCommandWithWorldAndArgs GRobotStormCmd(
	TEXT("rd.Storm"),
	TEXT("Frostpeak Pass: jump the whiteout to a phase. rd.Storm warn | front | peak | clear | calm | auto | in <seconds> [hold]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		ARobotWeather* W = ConsoleWeather(World, TEXT("rd.Storm"));
		if (!W) return;
		const FString A = Args.Num() ? Args[0].ToLower() : FString(TEXT("warn"));
		const bool bHold = Args.Contains(TEXT("hold"));
		if (A.StartsWith(TEXT("warn"))) W->Jump(ERobotStormPhase::Warning, bHold);
		else if (A.StartsWith(TEXT("front"))) W->Jump(ERobotStormPhase::Front, bHold);
		else if (A.StartsWith(TEXT("peak"))) W->Jump(ERobotStormPhase::Peak, bHold);
		else if (A.StartsWith(TEXT("clear"))) W->Jump(ERobotStormPhase::Clearing, bHold);
		else if (A.StartsWith(TEXT("calm"))) W->Jump(ERobotStormPhase::Calm, false);
		else if (A == TEXT("in")) W->StormIn(Args.Num() > 1 ? FCString::Atof(*Args[1]) : 10.f);
		else W->StormIn(FMath::FRandRange(90.f, 150.f));
		UE_LOG(LogTemp, Display, TEXT("rd.Storm: %s"), *W->Label());
	}));

static FAutoConsoleCommandWithWorldAndArgs GRobotSnowCoverCmd(
	TEXT("rd.SnowCover"),
	TEXT("Frostpeak Pass: set the fresh snow lying, 0..1."),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (ARobotWeather* W = ConsoleWeather(World, TEXT("rd.SnowCover")))
			W->St.Fresh = FMath::Clamp(Args.Num() ? FCString::Atof(*Args[0]) : 1.f, 0.f, 1.f);
	}));

static FAutoConsoleCommandWithWorldAndArgs GRobotWeatherCmd(
	TEXT("rd.Weather"),
	TEXT("Frostpeak Pass: the weather between storms. rd.Weather clear | overcast"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
	{
		if (ARobotWeather* W = ConsoleWeather(World, TEXT("rd.Weather")))
			W->St.Base = uint8(Args.Num() && Args[0].ToLower().StartsWith(TEXT("over")) ? ERobotWeather::Overcast : ERobotWeather::Clear);
	}));
