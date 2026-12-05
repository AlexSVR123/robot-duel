#include "RobotCockpit.h"
#include "RobotAimZoom.h"
#include "RobotCockpitShapes.h"
#include "RobotCockpitSound.h"
#include "RobotCabinGlass.h"
#include "RobotCabinShell.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "RobotOnline.h"
#include "RobotVideoSettings.h"
#include "RobotCombat.h"
#include "RobotCoreArmor.h"
#include "RobotSound.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "RobotProjectile.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotDuelTypes.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/SceneComponent.h"
#include "Components/PrimitiveComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

namespace
{
	const FName NTorso(TEXT("torso"));
	const FName NCockpit(TEXT("cockpit"));
	/** Cabin meshes carry the tag the cloak already leaves alone, so it does not repaint them or switch their shadows. */
	const FName NKeepLook(TEXT("RobotFx"));

	TAutoConsoleVariable<float> CVarCockpitFov(TEXT("rd.Cockpit.Fov"), float(RDCab::DesignFov),
		TEXT("Field of view of the cockpit camera in degrees. The cabins are laid out for 90: wider shows more frame, narrower less."), ECVF_Default);
	TAutoConsoleVariable<float> CVarCockpitLighting(TEXT("rd.Cockpit.Lighting"), 1.f,
		TEXT("0: cabin service lighting off for A/B review; 1: authored dim strips and two interior-only fill lights. Clamped 0..1.5."), ECVF_Default);

	/** Head springs: how fast they pull back (rad/s) and how much they overshoot (1 = not at all). */
	constexpr float HeadOmega = 18.f, HeadZeta = 0.6f, KickOmega = 22.f, KickZeta = 0.55f;
	/** The head never leaves this box around its rest point (m), and the view never kicks further than this (degrees). */
	constexpr float HeadLimit = 0.07f, KickLimit = 3.f;

	void Spring(FVector& X, FVector& V, const FVector& Target, const FVector& Drive, float Omega, float Zeta, float Dt)
	{
		RDCab::Spring(X.X, V.X, Target.X, Drive.X, Omega, Zeta, Dt);
		RDCab::Spring(X.Y, V.Y, Target.Y, Drive.Y, Omega, Zeta, Dt);
		RDCab::Spring(X.Z, V.Z, Target.Z, Drive.Z, Omega, Zeta, Dt);
	}

	/** Free look: how far the head turns from the guns (degrees), and how fast it swings back once the key is let go (1/s). */
	constexpr float LookYawLimit = 115.f, LookPitchLimit = 55.f, LookReturn = 10.f;
	/** Cracked glass: stars a pane can carry, how many of them wear alone may add, and a cap on the bars drawn. */
	constexpr int32 MaxStars = 8, MaxWearStars = 5, MaxCrackPieces = 130;
	/** Seconds a lamp of the threat ring stays lit. */
	constexpr float ThreatLife = 2.5f;

	FVector Random3() { return FVector(FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f), FMath::FRandRange(-1.f, 1.f)); }

	/** World direction into the cabin's own axes (X forward along the torso, Y to its right). */
	FVector ToCabin(const FVector& World, float TorsoYaw)
	{
		const float C = FMath::Cos(TorsoYaw), S = FMath::Sin(TorsoYaw);
		return FVector(C * World.X + S * World.Y, -S * World.X + C * World.Y, World.Z);
	}

	int32 LampOfSlot(const FString& Slot)
	{
		if (Slot == TEXT("armL")) return RDCab::LampArmL;
		if (Slot == TEXT("armR")) return RDCab::LampArmR;
		if (Slot == TEXT("shoulderL")) return RDCab::LampShoulderL;
		if (Slot == TEXT("shoulderR")) return RDCab::LampShoulderR;
		return RDCab::LampNone;
	}

	TAutoConsoleVariable<int32> CVarCockpitFinish(TEXT("rd.Cockpit.Finish"), 1,
		TEXT("1: the cabin's frame, panels and paint are solids with bevelled edges and fittings. 0: plain boxes. Read when a cockpit is built."), ECVF_Default);

	/** One box of the cabin, or with Solid a whole solid of it, hidden until the view is taken. Seen by the pilot
	 *  only; it takes no shots, throws no shadow and keeps out of the lighting of the world. */
	UStaticMeshComponent* CabinMesh(ARobotPawn* P, USceneComponent* Parent, const RDCab::Piece& Piece, UMaterialInterface* Mat, UStaticMesh* Solid = nullptr)
	{
		UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(P);
		M->SetStaticMesh(Solid ? Solid : FRobotShapes::Cube());
		M->SetupAttachment(Parent);
		if (!Solid)
		{
			M->SetRelativeLocation(FVector(Piece.Loc.X, Piece.Loc.Y, Piece.Loc.Z) * RD_M);
			M->SetRelativeRotation(FRotator(float(Piece.Pitch), float(Piece.Yaw), 0.f));
			M->SetRelativeScale3D(FVector(Piece.Size.X, Piece.Size.Y, Piece.Size.Z));
		}
		M->SetMaterial(0, Mat);
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		M->SetGenerateOverlapEvents(false);
		M->SetCanEverAffectNavigation(false);
		M->SetCastShadow(false);
		M->bReceivesDecals = false;
		M->bAffectDynamicIndirectLighting = false;
		M->bAffectDistanceFieldLighting = false;
		M->ComponentTags.Add(NKeepLook);
		M->SetOnlyOwnerSee(true);
		M->SetLightingChannels(true, false, true); // world light plus the pilot's isolated interior fill
		M->SetVisibility(false);
		M->RegisterComponent();
		return M;
	}

	/** Where sparks fall from: the brow over the windscreen, on one side (m, cabin space). */
	FVector BrowSpot(const RDCab::Fit& F, float Side)
	{
		return FVector(F.Depth - 0.06, Side * FMath::FRandRange(0.3f, 0.75f) * F.PillarU * F.Depth * RDCab::TanH, (F.BrowV - 0.02) * F.Depth * RDCab::TanV);
	}

	/** A robot gets a cabin of its own the first frame one is wanted for it: its pilot's, or a spectator's seat. */
	void Seat(ARobotPawn* P)
	{
		if (!P || P->Parts.Num() == 0 || !P->TorsoPivot || P->FindComponentByClass<URobotCockpitComponent>()) return;
		URobotCockpitComponent* C = NewObject<URobotCockpitComponent>(P);
		C->RegisterComponent();
		C->AddTickPrerequisiteActor(P); // the cabin is placed from this frame's walk pose, after the robot has moved
	}

	/** The person at this machine. Only they can sit in a robot they do not fly. */
	APlayerController* LocalViewer(const UWorld* World)
	{
		if (World)
			for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
				if (APlayerController* PC = It->Get(); PC && PC->IsLocalController()) return PC;
		return nullptr;
	}

	/** The cabin this player's picture comes from: the robot the camera shows, or else the one they fly. */
	URobotCockpitComponent* SeatOf(const APlayerController& PC)
	{
		const APlayerCameraManager* Cam = PC.PlayerCameraManager.Get();
		APawn* P = Cam ? Cast<APawn>(Cam->ViewTarget.Target) : nullptr;
		if (!P) P = PC.GetPawn();
		URobotCockpitComponent* C = P ? P->FindComponentByClass<URobotCockpitComponent>() : nullptr;
		return C && C->IsEngaged() ? C : nullptr;
	}
}

/** What the cabin remembers of the beating it took: the cracks in its glass and where fire last came from. */
struct FRobotCabinDamage
{
	RDCab::Fit Fit;
	/** Stars of cracks in the pane so far; each is drawn from Seed and its number, so a frame always cracks the same way. */
	int32 Stars = 0;
	uint32 Seed = 1;
	float LastStar = -100.f, LastSpark = -100.f, LastSplat = -100.f, SparkT = 1.f;
	bool bBroken = false;
	double IncomingSeen = -1.e9;
	/** Threat ring: when each lamp was last lit (world seconds), and whether by a hit (red) or a near miss (amber). */
	float ThreatAt[RDCab::HitSegments];
	bool bThreatHurt[RDCab::HitSegments];

	FRobotCabinDamage()
	{
		for (int32 I = 0; I < RDCab::HitSegments; ++I) { ThreatAt[I] = -100.f; bThreatHurt[I] = false; }
	}
};

// ------------------------------------------------------------------ the switch

float FRobotCockpit::Motion() { return FMath::Clamp(FRobotVideo::Get().CockpitMotion, 0.f, 1.5f); }

void FRobotCockpit::Update(ARobotPlayerController& PC)
{
	if (!PC.IsLocalController()) return;
	Seat(Watched(PC)); // a spectator sits in the cabin of the robot they follow
	if (!Wanted(PC)) return; // a cockpit that exists switches itself off
	// a refit or respawn hands the player a new robot: each gets its own cockpit the first frame it is flown
	Seat(Cast<ARobotPawn>(PC.GetPawn()));
}

void FRobotCockpit::Toggle(ARobotPlayerController& PC)
{
	if (Forced(PC)) return; // the host's rule: the cabin stays, and the saved choice is left as it was
	FRobotVideo& V = FRobotVideo::Get();
	V.bCockpitView = !V.bCockpitView;
	FRobotVideo::Save();
	Update(PC);
}

bool FRobotCockpit::Forced(const APlayerController& PC)
{
	const ARobotNetGameState* GS = ARobotNetGameState::Get(&PC);
	return GS && GS->bCockpitOnly;
}

bool FRobotCockpit::Wanted(const APlayerController& PC) { return FRobotVideo::Get().bCockpitView || Forced(PC); }

bool FRobotCockpit::Active(const APlayerController& PC) { return SeatOf(PC) != nullptr; }

ARobotPawn* FRobotCockpit::Watched(const APlayerController& PC)
{
	const ARobotDuelGameMode* G = ARobotDuelGameMode::View(&PC);
	return G && PC.IsLocalController() ? G->WatchedCabin() : nullptr;
}

bool FRobotCockpit::Watching(const APlayerController& PC)
{
	const URobotCockpitComponent* C = SeatOf(PC);
	return C && C->GetOwner() == Watched(PC);
}

bool FRobotCockpit::LookAround(ARobotPlayerController& PC, bool bHeld, float YawDeg, float PitchDeg)
{
	if (!bHeld) return false;
	URobotCockpitComponent* C = SeatOf(PC);
	if (!C) return false;
	C->TurnHead(YawDeg, PitchDeg);
	return true;
}

bool FRobotCockpit::Looking(const APlayerController& PC)
{
	const URobotCockpitComponent* C = SeatOf(PC);
	return C && C->IsLookingAround();
}

// ------------------------------------------------------------------ the cabin

URobotCockpitComponent::URobotCockpitComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = true;
	PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

ARobotPawn* URobotCockpitComponent::Robot() const { return Cast<ARobotPawn>(GetOwner()); }

void URobotCockpitComponent::Build()
{
	ARobotPawn* P = Robot();
	if (!P || !P->TorsoPivot) return;
	const FChassisDef* Ch = URobotDuelDataSubsystem::D(P).Chassis.Find(P->Loadout.Chassis);
	if (!Ch) return;

	RDCab::Frame Frame;
	Frame.Chassis = TCHAR_TO_UTF8(*P->Loadout.Chassis);
	Frame.Style = TCHAR_TO_UTF8(*Ch->CockpitStyle);
	Frame.W = Ch->Size.W; Frame.H = Ch->Size.H; Frame.D = Ch->Size.D;
	for (const FRobotWeapon& W : P->Weapons)
	{
		if (W.Group == 'S' || !W.Muzzle) continue;
		// the muzzle with arm and gun at rest: the pivots between it and the torso only shift, they are not scaled
		FVector Rest = FVector::ZeroVector;
		const USceneComponent* C = W.Muzzle;
		for (int32 Guard = 0; C && C != P->TorsoPivot && Guard < 8; ++Guard, C = C->GetAttachParent()) Rest += C->GetRelativeLocation();
		if (C == P->TorsoPivot) Frame.ArmMuzzles.push_back(RDCab::V3(Rest.X / RD_M, Rest.Y / RD_M, Rest.Z / RD_M));
	}
	const RDCab::Fit Fit = RDCab::MakeFit(Frame);
	const RDCab::V3 GuideColour = RDCab::GuideColour(Fit.Chassis);
	InteriorGlow = FLinearColor(float(GuideColour.X), float(GuideColour.Y), float(GuideColour.Z));
	EyeM = FVector(Fit.Eye.X, Fit.Eye.Y, Fit.Eye.Z);
	Glow = P->Pal.Glow;
	Damage = MakeShared<FRobotCabinDamage>();
	Damage->Fit = Fit;
	Damage->Seed = GetTypeHash(P->RobotName) | 1u;

	Mount = NewObject<USceneComponent>(P);
	Mount->SetupAttachment(P->TorsoPivot);
	Mount->SetRelativeLocation(EyeM * RD_M);
	Mount->RegisterComponent();
	Cabin = NewObject<USceneComponent>(P);
	Cabin->SetupAttachment(Mount);
	Cabin->RegisterComponent();
	Eye = NewObject<UCameraComponent>(P);
	Eye->SetupAttachment(Mount);
	Eye->bUsePawnControlRotation = true; // the pilot looks where the mouse points; the cabin follows as fast as the torso can
	Eye->SetFieldOfView(float(RDCab::DesignFov));
	Eye->SetConstraintAspectRatio(false);
	Eye->bAutoActivate = false;
	Eye->RegisterComponent();
	Eye->SetActive(false);

	FLinearColor Paint = P->Pal.Primary * 0.7f;
	Paint.A = 1.f;
	UMaterialInstanceDynamic* FrameMat = FRobotArt::Surface(P, FRobotSurface(FLinearColor(0.026f, 0.029f, 0.034f), 0.55f, 0.5f).Detail(TEXT("Grain"), 3.f, 0.3f));
	UMaterialInstanceDynamic* PanelMat = FRobotArt::Surface(P, FRobotSurface(FLinearColor(0.075f, 0.08f, 0.09f), 0.3f, 0.6f));
	UMaterialInstanceDynamic* PaintMat = FRobotArt::Surface(P, FRobotSurface(Paint, 0.35f, 0.42f).Detail(TEXT("Grain"), 3.f, 0.25f));
	// cracks are pale and catch a little light of their own, so they show against a dark wall and a bright sky alike
	CrackMat = FRobotArt::Surface(P, FRobotSurface(FLinearColor(0.62f, 0.68f, 0.72f), 0.f, 0.25f).Glow(FLinearColor(0.75f, 0.88f, 1.f), 0.5f));
	// Frame, panels and paint are one solid each, every edge bevelled and the fittings with them. A solid that
	// cannot be made falls back to the plain boxes it was made from. Lamps stay single: each is lit on its own.
	const std::vector<RDCab::Piece> Pieces = RDCab::MakeCabin(Fit);
	PieceCount = int32(Pieces.size());
	const bool bFinish = CVarCockpitFinish.GetValueOnGameThread() != 0;
	const TPair<RDCab::EMat, UMaterialInstanceDynamic*> Solids[] = { { RDCab::EMat::Frame, FrameMat }, { RDCab::EMat::Panel, PanelMat }, { RDCab::EMat::Paint, PaintMat } };
	for (const TPair<RDCab::EMat, UMaterialInstanceDynamic*>& Solid : Solids)
	{
		UStaticMesh* Mesh = bFinish ? RobotCabinBakeKit(RDCab::MakeShell(Fit, Solid.Key)) : nullptr;
		if (Mesh) { Shell.Add(CabinMesh(P, Cabin, RDCab::Piece(), Solid.Value, Mesh)); continue; }
		for (const RDCab::Piece& Piece : Pieces)
			if (Piece.Mat == Solid.Key) Shell.Add(CabinMesh(P, Cabin, Piece, Solid.Value));
	}
	for (const RDCab::Piece& Piece : Pieces)
	{
		if (Piece.Mat != RDCab::EMat::Lamp || Piece.Lamp >= RDCab::LampGuide) continue;
		UMaterialInstanceDynamic* Mat = FRobotArt::Surface(P, FRobotSurface(FLinearColor(0.02f, 0.02f, 0.02f), 0.f, 0.4f).Glow(Glow, 0.f));
		LampMats.Add(Mat);
		LampIds.Add(Piece.Lamp);
		Shell.Add(CabinMesh(P, Cabin, Piece, Mat));
	}
	// Each service circuit is one solid and one material, regardless of its diffuser segment count.
	for (int32 Role : { int32(RDCab::LampGuide), int32(RDCab::LampThermal), int32(RDCab::LampService) })
	{
		UMaterialInstanceDynamic* Mat = FRobotArt::Surface(P, FRobotSurface(FLinearColor(0.018f, 0.02f, 0.022f), 0.f, 0.6f).Glow(InteriorGlow, 0.f));
		LampMats.Add(Mat); LampIds.Add(Role);
		UStaticMesh* Mesh = RobotCabinBakeKit(RDCab::MakeLightingShell(Fit, Role));
		if (Mesh) Shell.Add(CabinMesh(P, Cabin, RDCab::Piece(), Mat, Mesh));
		else for (const RDCab::Piece& Piece : Pieces)
			if (Piece.Mat == RDCab::EMat::Lamp && Piece.Lamp == Role) Shell.Add(CabinMesh(P, Cabin, Piece, Mat));
	}
	// These are made only when the local player's cabin is built. Channel 2 lights only the opaque cabin
	// meshes, not the world, weapons or glass; no translucency, reflections, fog, indirect light or shadows.
	for (int32 I = 0; I < 2; ++I)
	{
		UPointLightComponent* L = NewObject<UPointLightComponent>(P);
		L->SetupAttachment(Cabin);
		L->SetRelativeLocation((I == 0 ? FVector(-0.18f, -0.30f, 0.24f) : FVector(0.27f, 0.29f, -0.36f)) * RD_M);
		L->SetMobility(EComponentMobility::Movable);
		L->SetIntensityUnits(ELightUnits::Lumens);
		L->SetIntensity(0.f); L->SetAttenuationRadius(150.f); L->SetSourceRadius(16.f);
		L->SetLightColor(InteriorGlow); L->SetCastShadows(false);
		L->SetLightingChannels(false, false, true);
		L->SetAffectTranslucentLighting(false); L->SetAffectReflection(false); L->SetAffectGlobalIllumination(false);
		L->SetVolumetricScatteringIntensity(0.f); L->SetIndirectLightingIntensity(0.f); L->SetSpecularScale(0.15f);
		L->SetVisibility(false); L->RegisterComponent();
		InteriorLights.Add(L);
	}
	// the windscreen: dust, mud and cracks on thin layers behind the frame. Without it cracks are plain bars
	Glass = FRobotCabinGlass::Make(P, Cabin, Fit, Damage->Seed);
	BuiltChassis = P->Loadout.Chassis;
	bBuilt = true;
	UE_LOG(LogTemp, Log, TEXT("Robot Duel: %s cockpit (%s) for %s, eye %.2f m forward and %.2f m above the hip, %d pieces"), *P->Loadout.Chassis,
		UTF8_TO_TCHAR(RDCab::StyleName(Fit.Style)), *P->RobotName, EyeM.X, EyeM.Z, PieceCount);
}

void URobotCockpitComponent::HideHull(bool bHide)
{
	ARobotPawn* P = Robot();
	if (!bHide || !P)
	{
		for (const TWeakObjectPtr<UPrimitiveComponent>& W : Hidden)
			if (UPrimitiveComponent* C = W.Get()) { C->bCastHiddenShadow = false; C->SetOwnerNoSee(false); }
		Hidden.Reset();
		return;
	}
	// torso and cockpit, with their plates, are what the pilot sits inside. They keep their shadow on the ground.
	auto Hide = [this](UPrimitiveComponent* C)
	{
		if (!IsValid(C) || C->bOwnerNoSee) return;
		C->bCastHiddenShadow = true;
		C->SetOwnerNoSee(true);
		Hidden.Add(C);
	};
	for (const FName& Key : { NTorso, NCockpit })
		if (const FRobotPart* Part = P->Part(Key))
			for (UStaticMeshComponent* M : Part->Meshes) Hide(M);
	for (const FArmorTile& T : P->Tiles)
		if (T.Zone == NTorso || T.Zone == NCockpit) { Hide(T.Mesh); Hide(T.CoreArmor); }
}

void URobotCockpitComponent::Engage()
{
	if (!bBuilt) Build();
	ARobotPawn* P = Robot();
	if (!bBuilt || !P) return;
	// Release zoom's owner-visibility snapshot before this view takes ownership
	// of hull visibility. Otherwise a chase/cabin switch can restore stale flags.
	if (auto* PC = Cast<ARobotPlayerController>(P->GetController())) FRobotAimZoom::Reset(*PC);
	bEngaged = true;
	if (P->Camera) P->Camera->SetActive(false);
	Eye->SetActive(true);
	for (UStaticMeshComponent* M : Shell) if (M) M->SetVisibility(true);
	for (UStaticMeshComponent* M : Cracks) if (M) M->SetVisibility(true);
	for (UPointLightComponent* L : InteriorLights) if (L) L->SetVisibility(true);
	if (Glass) Glass->Show(true);
	LookYaw = LookPitch = 0.f;
	LookFrame = 0;
	if (Damage) Damage->IncomingSeen = P->IncomingAt; // fire taken before the pilot sat down is not shown
	// a cabin sat down in mid-fight (a spectator's seat, or V pressed late) already shows the wear of its canopy;
	// later hits add to it as they land. A canopy already broken is shown by TickDamage.
	const FRobotPart* Canopy = P->Part(NCockpit);
	if (Damage && Canopy && !Canopy->bDestroyed && Canopy->MaxHp > 0.f)
	{
		const float Lost = 1.f - FMath::Clamp(Canopy->Hp / Canopy->MaxHp, 0.f, 1.f);
		const int32 Want = FMath::Min(FMath::CeilToInt(Lost * MaxWearStars), MaxWearStars);
		const RDCab::Glass G = RDCab::GlassOf(Damage->Fit);
		for (int32 I = 0; I < MaxWearStars && Damage->Stars < Want; ++I)
		{
			const int32 Before = Damage->Stars;
			CrackGlass(FVector(1., FMath::FRandRange(float(G.U0), float(G.U1)) * 0.7 * RDCab::TanH, FMath::FRandRange(float(G.V0), float(G.V1)) * 0.7 * RDCab::TanV), 0.2f + 0.5f * Lost);
			if (Damage->Stars == Before) break; // no room left for another star
		}
	}
	HideHull(true);
	HideT = 0.25f;
	HeadX = HeadV = RotX = RotV = Accel = FVector::ZeroVector;
	bHavePrev = false;
	LastShot.Reset();
	LastImpact.Reset();
	Sound = FRobotCabinSound::Make(P);
}

void URobotCockpitComponent::Disengage()
{
	ARobotPawn* P = Robot();
	if (P) if (auto* PC = Cast<ARobotPlayerController>(P->GetController())) FRobotAimZoom::Reset(*PC);
	bEngaged = false;
	if (Eye) { Eye->ClearAdditiveOffset(); Eye->bUsePawnControlRotation = true; Eye->SetActive(false); }
	if (P && P->Camera) P->Camera->SetActive(true);
	for (UStaticMeshComponent* M : Shell) if (M) M->SetVisibility(false);
	for (UStaticMeshComponent* M : Cracks) if (M) M->SetVisibility(false);
	for (UPointLightComponent* L : InteriorLights) if (L) { L->SetIntensity(0.f); L->SetVisibility(false); }
	if (Glass) Glass->Show(false);
	LookYaw = LookPitch = 0.f;
	LookFrame = 0;
	HideHull(false);
	if (Sound) { Sound->Stop(); Sound.Reset(); }
	FRobotSound::CabinMuffle = 0.f;
}

void URobotCockpitComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	ClearCabin();
	Super::EndPlay(Reason);
}

void URobotCockpitComponent::ClearCabin()
{
	if (bEngaged) Disengage();
	Glass.Reset(); Damage.Reset();
	if (IsValid(Mount))
	{
		TArray<USceneComponent*> Children;
		Mount->GetChildrenComponents(true, Children);
		for (int32 I = Children.Num() - 1; I >= 0; --I) if (IsValid(Children[I])) Children[I]->DestroyComponent();
		Mount->DestroyComponent();
	}
	for (UPointLightComponent* L : InteriorLights) if (IsValid(L)) L->DestroyComponent();
	InteriorLights.Reset();
	Mount = nullptr; Cabin = nullptr; Eye = nullptr; CrackMat = nullptr;
	Shell.Reset(); Cracks.Reset(); LampMats.Reset(); LampIds.Reset(); Hidden.Reset();
	BuiltChassis.Reset(); bBuilt = false;
}

void URobotCockpitComponent::Jolt(const FVector& Dir, float Strength)
{
	HeadV += Dir * (0.55f * Strength);
	RotV += FVector(-Dir.X * 6.f, Dir.Y * 10.f, Dir.Y * 16.f) * Strength;
}

// ------------------------------------------------------------------ free look

// the controller turns the head every frame the key is down; one frame of slack covers either tick order
bool URobotCockpitComponent::LookHeld() const { return LookFrame != 0 && GFrameCounter - LookFrame <= 1; }

void URobotCockpitComponent::TurnHead(float YawDeg, float PitchDeg)
{
	LookFrame = GFrameCounter;
	LookYaw = FMath::Clamp(LookYaw + YawDeg, -LookYawLimit, LookYawLimit);
	LookPitch = FMath::Clamp(LookPitch + PitchDeg, -LookPitchLimit, LookPitchLimit);
}

// ------------------------------------------------------------------ damage

void URobotCockpitComponent::CrackGlass(const FVector& Toward, float Strength)
{
	ARobotPawn* P = Robot();
	if (!bBuilt || !P || !Damage || !Cabin) return;
	if (Glass)
	{
		Glass->Crack(Toward, Strength);
		++Damage->Stars;
		return;
	}
	if (Cracks.Num() >= MaxCrackPieces) return;
	const RDCab::Glass G = RDCab::GlassOf(Damage->Fit);
	// where the hit shows on the pane; one from the side or from behind cracks it anywhere
	double U = FMath::FRandRange(float(G.U0), float(G.U1)) * 0.8, V = FMath::FRandRange(float(G.V0), float(G.V1)) * 0.8;
	const double Reach = Toward.Size();
	if (Reach > 1e-6 && Toward.X > 0.15 * Reach)
	{
		U = Toward.Y / (Toward.X * RDCab::TanH);
		V = Toward.Z / (Toward.X * RDCab::TanV);
	}
	const uint32 Seed = Damage->Seed + uint32(Damage->Stars) * 7919u;
	++Damage->Stars;
	for (const RDCab::Piece& Piece : RDCab::MakeCrack(Damage->Fit, U, V, 0.07 + 0.23 * FMath::Clamp(Strength, 0.f, 1.f), Seed))
	{
		if (Cracks.Num() >= MaxCrackPieces) break;
		UStaticMeshComponent* M = CabinMesh(P, Cabin, Piece, CrackMat);
		M->SetVisibility(bEngaged);
		Cracks.Add(M);
	}
}

void URobotCockpitComponent::Sparks(const ARobotPawn& P, const FVector& AtCabin, const FVector& DirCabin, int32 Count, float Power)
{
	ARobotFxHost* H = ARobotFxHost::Get(&P);
	if (!H || !Cabin) return;
	// the pilot's own show: nothing is sent to other players, who could not see into the cabin anyway
	const FTransform T = Cabin->GetComponentTransform();
	const FVector At = T.TransformPositionNoScale(AtCabin * RD_M), Dir = T.TransformVectorNoScale(DirCabin).GetSafeNormal();
	const FLinearColor Hot(1.f, 0.62f, 0.2f), Cool(1.f, 0.25f, 0.05f);
	for (int32 I = 0; I < Count; ++I)
	{
		FRobotParticle S;
		S.Look = ERobotFxLook::Glow; S.Shape = ERobotFxShape::Cube;
		S.Pos = At + Random3() * 2.f;
		S.Vel = P.Vel + (Dir * FMath::FRandRange(0.6f, 2.2f) + Random3() * 1.1f) * Power; // the cabin's own speed carries them along
		S.Gravity = 6.f; S.Drag = 1.5f;
		S.Size0 = FVector(0.014f, 0.005f, 0.005f); S.Size1 = FVector(0.005f, 0.003f, 0.003f);
		S.Stretch = 0.012f;
		S.Color0 = Hot * FMath::FRandRange(10.f, 18.f); S.Color1 = Cool * 3.f;
		S.Life = FMath::FRandRange(0.25f, 0.6f);
		H->Spawn(S);
	}
	H->Flash(At, Hot, 0.4f * Power, 2.5f, 0.08f);
}

void URobotCockpitComponent::ShowThreat(const FVector& From, bool bHurt)
{
	if (!Damage || !GetWorld() || From.SizeSquared2D() < 1e-8) return;
	const int32 I = RDCab::HitSegment(From.X, From.Y);
	const float Now = GetWorld()->GetTimeSeconds();
	// a round that only passed close does not take the red off a lamp that still shows a hit
	if (!bHurt && Damage->bThreatHurt[I] && Now - Damage->ThreatAt[I] < ThreatLife) return;
	Damage->ThreatAt[I] = Now;
	Damage->bThreatHurt[I] = bHurt;
}

int32 URobotCockpitComponent::CrackStars() const { return Damage ? Damage->Stars : 0; }

void URobotCockpitComponent::MuddyGlass(const FVector& Toward, float Size)
{
	if (Glass) Glass->Splat(Toward, Size);
}

int32 URobotCockpitComponent::LitThreat() const
{
	if (!Damage || !GetWorld()) return -1;
	const float Now = GetWorld()->GetTimeSeconds();
	int32 Best = -1;
	for (int32 I = 0; I < RDCab::HitSegments; ++I)
		if (Now - Damage->ThreatAt[I] < ThreatLife && (Best < 0 || Damage->ThreatAt[I] > Damage->ThreatAt[Best])) Best = I;
	return Best;
}

void URobotCockpitComponent::TickDamage(ARobotPawn& P, float Dt)
{
	if (!Damage) return;
	FRobotCabinDamage& D = *Damage;
	const float Now = GetWorld()->GetTimeSeconds();

	// ---- a round that passed close. Only the machine that runs the fight knows of those; a friend who joined sees the hits.
	if (P.IncomingAt != D.IncomingSeen)
	{
		D.IncomingSeen = P.IncomingAt;
		bool bJustHit = false; // the same round, already shown in red by the hit it made
		for (int32 I = 0; I < RDCab::HitSegments; ++I) bJustHit |= D.bThreatHurt[I] && Now - D.ThreatAt[I] < 0.3f;
		if (!bJustHit && double(Now) - P.IncomingAt < 1.) ShowThreat(ToCabin(P.IncomingOrigin - P.GetActorLocation(), P.TorsoYaw), false);
	}

	// ---- the canopy gives way: the pane stars over and bits of it fly into the cabin
	const FRobotPart* Canopy = P.Part(NCockpit);
	if (Canopy && Canopy->bDestroyed && !D.bBroken)
	{
		D.bBroken = true;
		const RDCab::Glass G = RDCab::GlassOf(D.Fit);
		for (int32 I = 0; I < 2; ++I)
			CrackGlass(FVector(1., FMath::FRandRange(float(G.U0), float(G.U1)) * 0.6 * RDCab::TanH, FMath::FRandRange(float(G.V0), float(G.V1)) * 0.6 * RDCab::TanV), 1.f);
		ARobotFxHost* H = bHavePrev ? ARobotFxHost::Get(&P) : nullptr; // not when the pilot sits down in a cabin that broke earlier
		if (H && Cabin)
		{
			const FTransform T = Cabin->GetComponentTransform();
			for (int32 I = 0; I < 10; ++I)
			{
				FRobotParticle S;
				S.Look = ERobotFxLook::Glass; S.Shape = ERobotFxShape::Shard;
				S.Pos = T.TransformPositionNoScale(FVector(G.Depth - 0.03, FMath::FRandRange(float(G.U0), float(G.U1)) * 0.8 * G.Depth * RDCab::TanH,
					FMath::FRandRange(float(G.V0), float(G.V1)) * 0.8 * G.Depth * RDCab::TanV) * RD_M);
				S.Vel = P.Vel + T.TransformVectorNoScale(FVector(FMath::FRandRange(-1.2f, -0.2f), FMath::FRandRange(-0.8f, 0.8f), FMath::FRandRange(-0.3f, 0.9f)));
				S.Gravity = 9.8f; S.Drag = 0.4f;
				S.Size0 = S.Size1 = FVector(FMath::FRandRange(0.012f, 0.03f));
				S.Rot = FQuat(Random3().GetSafeNormal(1e-4, FVector::UpVector), FMath::FRandRange(-PI, PI));
				S.Spin = FMath::FRandRange(-14.f, 14.f);
				S.Color0 = S.Color1 = FLinearColor(0.75f, 0.85f, 0.9f);
				S.Alpha0 = 1.f; S.Alpha1 = 1.f;
				S.Life = FMath::FRandRange(0.5f, 0.8f);
				H->Spawn(S);
			}
			const float Side = FMath::RandBool() ? 1.f : -1.f;
			Sparks(P, BrowSpot(D.Fit, Side), FVector(-0.3f, -Side * 0.3f, -1.f), 8, 1.2f);
			D.LastSpark = Now;
		}
	}

	// ---- a broken or failing cabin spits sparks now and then
	if (!P.IsOut() && (D.bBroken || P.PilotHp < P.PilotMax * 0.35f))
	{
		D.SparkT -= Dt;
		if (D.SparkT <= 0.f)
		{
			D.SparkT = FMath::FRandRange(1.2f, 4.f);
			const float Side = FMath::RandBool() ? 1.f : -1.f;
			Sparks(P, BrowSpot(D.Fit, Side), FVector(-0.3f, -Side * 0.3f, -1.f), 5, 0.8f);
			if (Sound) Sound->Crackle(Side * 0.6f);
		}
	}
}

void URobotCockpitComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	ARobotPawn* P = Robot();
	// InitRobot can preserve this independently managed attachment while replacing the hull. A chassis
	// change must replace its cabin and its two lights too; a weapon refit keeps the existing room.
	if (P && bBuilt && BuiltChassis != P->Loadout.Chassis) ClearCabin();
	// whose picture this is: the pilot's own, or that of the person at this machine watching from the seat
	const APlayerController* PC = P ? Cast<APlayerController>(P->GetController()) : nullptr;
	if (P && (!PC || !PC->IsLocalController())) PC = LocalViewer(GetWorld());
	const bool bWatch = P && PC && FRobotCockpit::Watched(*PC) == P;
	const APlayerCameraManager* Cam = PC ? PC->PlayerCameraManager.Get() : nullptr;
	// only once the picture has settled on this robot: while the camera still flies in from the overview, the
	// robot is shown whole from outside
	const bool bWant = P && P->Parts.Num() > 0 && P->TorsoPivot && PC && PC->IsLocalController()
		&& (bWatch || (P->GetController() == PC && FRobotCockpit::Wanted(*PC)))
		&& Cam && Cam->ViewTarget.Target == P && Cam->PendingViewTarget.Target == nullptr;
	bSpectator = bWatch; // nobody at this machine flies it now (a spectator is never seated in a robot they still fly)
	if (bWant != bEngaged) { if (bWant) Engage(); else Disengage(); }
	if (!bEngaged) return;

	const float Dt = FMath::Clamp(DeltaTime, 0.f, 0.05f);
	Eye->SetFieldOfView(FMath::Clamp(CVarCockpitFov.GetValueOnGameThread(), 60.f, 120.f));
	HideT -= Dt;
	if (HideT <= 0.f) { HideT = 0.25f; HideHull(true); } // a plate can change its mesh when it is first hit
	TickMotion(*P, Dt, FRobotCockpit::Motion());
	if (Glass) Glass->Tick(*P, Dt, Eye->GetComponentLocation());
	TickDamage(*P, Dt);
	TickLamps(*P);
	TickSound(*P, Dt);
	bHavePrev = true;
}

// ------------------------------------------------------------------ motion

void URobotCockpitComponent::TickMotion(ARobotPawn& P, float Dt, float Motion)
{
	const bool bTracks = P.Loadout.Legs == TEXT("tracks"), bHover = P.Loadout.Legs == TEXT("hover");
	const bool bLegged = !bTracks && !bHover;
	const float MassK = FMath::Clamp(P.Stats.Mass / 45.f, 0.3f, 1.3f); // as the footstep sound: heavier lands harder
	const float Blend = [Dt](float Seconds) { return 1.f - FMath::Exp(-Dt / Seconds); }(0.05f);

	// ---- the cabin rides the walk: the torso dips over each planted leg; the cabin takes part of that, the guns outside all of it
	// (kneeling is not a step: the cabin goes down with the hull, so its drop is left out)
	const float Drop = bLegged ? FMath::Max(0.f, P.HipM - (float(P.TorsoPivot->GetRelativeLocation().Z) + P.KneelDropCm()) / RD_M) : 0.f;
	if (!bHavePrev) DropMean = Drop;
	DropMean += (Drop - DropMean) * (1.f - FMath::Exp(-Dt / 0.5f));
	const float Bob = Drop - DropMean; // m; above zero = lower than the average of the last steps
	const float Ride = FMath::Clamp(0.5f * Motion, 0.f, 1.f);
	Mount->SetRelativeLocation(EyeM * RD_M + FVector(0.f, 0.f, Bob * (1.f - Ride) * RD_M));

	// ---- how the robot is moving
	// the view: a pilot looks where their mouse points; a spectator where this robot aims (torso and gun pitch),
	// which is replicated to every machine while its controller is not
	const FRotator Aim = bSpectator ? FRotator(FMath::RadiansToDegrees(P.Pitch), FMath::RadiansToDegrees(P.TorsoYaw), 0.f) : P.GetControlRotation();
	const float ViewPitch = FRotator::NormalizeAxis(Aim.Pitch);
	FVector WorldAcc = FVector::ZeroVector;
	float TorsoNow = 0.f, HullNow = 0.f, PitchNow = 0.f;
	if (bHavePrev && Dt > 1e-4f)
	{
		WorldAcc = ((P.Vel - PrevVel) / Dt).GetClampedToMaxSize(40.f); // a rammed wall or a rail shot is a spike: bounded, then smoothed
		TorsoNow = FMath::RadiansToDegrees(FMath::UnwindRadians(P.TorsoYaw - PrevTorsoYaw)) / Dt;
		HullNow = FMath::RadiansToDegrees(FMath::UnwindRadians(P.HullYaw - PrevHullYaw)) / Dt;
		PitchNow = (ViewPitch - PrevViewPitch) / Dt;
	}
	PrevVel = P.Vel; PrevTorsoYaw = P.TorsoYaw; PrevHullYaw = P.HullYaw; PrevViewPitch = ViewPitch;
	Accel = FMath::Lerp(Accel, WorldAcc, Blend);
	TorsoRate = FMath::Lerp(TorsoRate, FMath::Clamp(TorsoNow, -400.f, 400.f), Blend);
	HullRate = FMath::Lerp(HullRate, FMath::Clamp(HullNow, -400.f, 400.f), Blend);
	PitchRate = FMath::Lerp(PitchRate, FMath::Clamp(PitchNow, -400.f, 400.f), Blend);
	const FVector Acc = ToCabin(Accel, P.TorsoYaw);

	// ---- footfalls
	if (bLegged && bHavePrev && P.GaitWeight > 0.5f && !P.IsOut())
	{
		// UpdateGait: leg 0 (left) lands when the phase wraps, leg 1 half a cycle later
		const bool bLeft = P.GaitPhase < PrevGait, bRight = PrevGait < 0.5f && P.GaitPhase >= 0.5f;
		if (bLeft || bRight)
		{
			const float Side = bLeft ? -1.f : 1.f;
			HeadV += FVector(0.f, Side * 0.05f, -0.20f) * MassK;
			RotV += FVector(-5.f, 0.f, Side * 9.f) * MassK;
			if (Sound) Sound->Step(MassK, Side);
		}
	}
	PrevGait = P.GaitPhase;
	// tracks shake all the time they move
	if (bTracks) HeadV += FVector(0.2f, 1.f, 1.f) * Random3() * (FMath::Clamp(float(P.Vel.Size2D()) / FMath::Max(1.f, P.Stats.Speed), 0.f, 1.f) * 0.35f * FMath::Sqrt(Dt));

	// ---- blasts, rams and collapsing houses: the game's general shake request, as buffeting of the head
	if (const URobotCombatSubsystem* Combat = URobotCombatSubsystem::Get(&P))
		if (Combat->Shake > 0.01f)
		{
			const float K = Combat->Shake * FMath::Sqrt(Dt);
			HeadV += Random3() * (1.6f * K);
			RotV += Random3() * (110.f * K);
		}

	// ---- your own guns
	if (LastShot.Num() != P.Weapons.Num())
	{
		LastShot.SetNum(P.Weapons.Num());
		for (int32 I = 0; I < P.Weapons.Num(); ++I) LastShot[I] = P.Weapons[I].LastShot;
	}
	for (int32 I = 0; I < P.Weapons.Num(); ++I)
	{
		const FRobotWeapon& W = P.Weapons[I];
		if (W.LastShot <= LastShot[I] + 1e-4f) continue;
		const float Gap = W.LastShot - LastShot[I];
		LastShot[I] = W.LastShot;
		const FWeaponDef& D = W.Fit.Def;
		// a beam that fires every frame is a tremor, not a string of kicks
		const float R = float(RDCab::Recoil(TCHAR_TO_UTF8(*D.Kind), D.Damage, D.Pellets, D.Impulse)) * FMath::Clamp(Gap / 0.05f, 0.1f, 1.f);
		const float Side = (W.Fit.Slot.EndsWith(TEXT("L")) ? -1.f : 1.f) * (W.Group == 'S' ? 0.5f : 1.f); // shoulder guns sit nearer the middle
		HeadV += FVector(-0.45f, -Side * 0.10f, W.Group == 'S' ? -0.10f : 0.05f) * R;
		RotV += FVector(30.f, Side * 14.f, Side * 10.f) * R;
		if (Sound && Gap > 0.03f) Sound->Thump(R, Side);
		// the flash of your own gun lights the dust on the glass and the cracks in it
		if (Glass) Glass->Flash(FMath::Min(1.f, 0.2f + R), FLinearColor(2.4f, 1.7f, 1.0f));
	}

	// ---- hits taken: RecordImpact stamps the part on the host and on a client alike
	const float Now = GetWorld()->GetTimeSeconds();
	for (const TPair<FName, FRobotPart>& Entry : P.Parts)
	{
		const FRobotPart& Part = Entry.Value;
		float* Seen = LastImpact.Find(Entry.Key);
		if (!Seen) { LastImpact.Add(Entry.Key, Part.ImpactTime); continue; }
		if (Part.ImpactTime <= *Seen + 1e-4f) continue;
		const float Gap = Part.ImpactTime - *Seen;
		*Seen = Part.ImpactTime;
		const bool bCanopy = Entry.Key == NCockpit;
		const float J = float(RDCab::Jolt(Part.ImpactImpulse)) * (bCanopy ? 1.5f : Part.Kind == ERobotPartKind::Leg ? 0.6f : 1.f) * FMath::Clamp(Gap / 0.05f, 0.1f, 1.f);
		const FVector Dir = ToCabin(Part.ImpactDir, P.TorsoYaw);
		Jolt(Dir, J); // knocked the way the shot was going
		RotV += Random3() * (6.f * J);
		CautionT = Now + 0.5f;
		if (Sound && Now - LastClang > 0.07f) { LastClang = Now; Sound->Clang(J, -float(Dir.Y), bCanopy); }
		ShowThreat(-Dir, true); // the lamp on the side it came from
		if (!Damage) continue;
		if (Glass)
		{
			// a blow close by lights the glass for a moment, and a hard one throws soot and dirt at it
			const FVector Toward = Cabin->GetComponentTransform().InverseTransformVectorNoScale(Part.ImpactPoint - Eye->GetComponentLocation());
			Glass->Flash(0.6f * FMath::Min(J, 1.f), FLinearColor(2.2f, 1.5f, 0.9f));
			if (J > 0.45f && Now - Damage->LastSplat > 0.35f && FMath::FRand() < 0.6f)
			{
				Damage->LastSplat = Now;
				Glass->Splat(Toward, 0.012f + 0.03f * FMath::Min(J, 1.f));
			}
		}
		if (bCanopy)
		{
			// the pane cracks as the canopy wears down, and at once under a heavy blow
			const float Lost = Part.MaxHp > 0.f ? 1.f - FMath::Clamp(Part.Hp / Part.MaxHp, 0.f, 1.f) : 0.f;
			const bool bWear = Damage->Stars < FMath::CeilToInt(Lost * MaxWearStars), bBlow = J > 0.6f && Now - Damage->LastStar > 0.3f;
			if (Damage->Stars < MaxStars && (bWear || bBlow))
			{
				Damage->LastStar = Now;
				CrackGlass(Cabin->GetComponentTransform().InverseTransformVectorNoScale(Part.ImpactPoint - Eye->GetComponentLocation()), FMath::Max(J / 1.2f, 0.2f + 0.5f * Lost));
			}
		}
		if (J > (bCanopy ? 0.3f : 0.75f) && Now - Damage->LastSpark > 0.15f)
		{
			Damage->LastSpark = Now;
			const float Side = FMath::Abs(Dir.Y) > 0.2 ? (Dir.Y > 0. ? -1.f : 1.f) : FMath::RandBool() ? 1.f : -1.f; // the side the blow landed on
			Sparks(P, BrowSpot(Damage->Fit, Side), FVector(-0.3f, -Side * 0.3f, -1.f), FMath::Clamp(FMath::RoundToInt(3.f + 6.f * J), 3, 10), 0.7f + 0.6f * FMath::Min(J, 1.f));
		}
	}

	// ---- the head on its springs
	const FVector Rest(0.f, 0.f, 0.25f * Bob); // it stays up a little while the cabin dips
	Spring(HeadX, HeadV, Rest, FVector(-Acc.X, -Acc.Y, 0.f) * 0.7f, HeadOmega, HeadZeta, Dt); // pressed back when the robot pulls away, forward when it brakes
	const FVector Lean(FMath::Clamp(float(Acc.X) * 0.05f, -1.2f, 1.2f), 0.f, FMath::Clamp(TorsoRate * 0.008f + HullRate * 0.004f, -1.6f, 1.6f));
	Spring(RotX, RotV, Lean, FVector::ZeroVector, KickOmega, KickZeta, Dt);
	if (HeadX.ContainsNaN() || HeadV.ContainsNaN() || RotX.ContainsNaN() || RotV.ContainsNaN()) HeadX = HeadV = RotX = RotV = FVector::ZeroVector;
	HeadX = HeadX.BoundToCube(HeadLimit * 2.f);
	RotX = RotX.BoundToCube(KickLimit * 2.f);

	// ---- place the cabin and the eye
	CabinPitch = bHavePrev ? CabinPitch + (ViewPitch - CabinPitch) * (1.f - FMath::Exp(-Dt * 22.f)) : ViewPitch; // the tilt servo is a moment behind the eye
	Cabin->SetRelativeRotation(FRotator(CabinPitch, 0.f, 0.f));
	// free look: the head turns away from the guns while the key is held and swings back when it is let go
	if (!LookHeld() && (LookYaw != 0.f || LookPitch != 0.f))
	{
		const float Keep = FMath::Exp(-Dt * LookReturn);
		LookYaw *= Keep; LookPitch *= Keep;
		if (FMath::Abs(LookYaw) < 0.05f && FMath::Abs(LookPitch) < 0.05f) LookYaw = LookPitch = 0.f;
	}
	const bool bTurned = LookYaw != 0.f || LookPitch != 0.f;
	Eye->bUsePawnControlRotation = !bTurned && !bSpectator;
	if (bTurned || bSpectator) Eye->SetWorldRotation(FRotator(FMath::Clamp(ViewPitch + LookPitch, -80.f, 80.f), Aim.Yaw + LookYaw, 0.f));
	Eye->SetRelativeLocation(HeadX.BoundToCube(HeadLimit) * (Motion * RD_M));
	Eye->ClearAdditiveOffset();
	const FVector Kick = RotX.BoundToCube(KickLimit) * Motion;
	if (!Kick.IsNearlyZero(0.002f)) Eye->AddAdditiveOffset(FTransform(FRotator(Kick.X, Kick.Y, Kick.Z)), 0.f);
}

// ------------------------------------------------------------------ console lamps

void URobotCockpitComponent::TickLamps(const ARobotPawn& P)
{
	const float Now = GetWorld()->GetTimeSeconds();
	const bool bBlink = FMath::Fmod(Now, 0.4f) < 0.2f;
	const FLinearColor Red(1.f, 0.10f, 0.06f), Amber(1.f, 0.55f, 0.10f);
	const float Heat = P.Stats.HeatCap > 0.f ? FMath::Clamp(P.Heat / P.Stats.HeatCap, 0.f, 1.f) : 0.f;
	const FRobotPart* Canopy = P.Part(NCockpit);
	const float LightGain = FMath::Clamp(CVarCockpitLighting.GetValueOnGameThread(), 0.f, 1.5f);
	const bool bBreach = Canopy && Canopy->bDestroyed;
	const bool bService = bBreach || P.PilotHp < P.PilotMax * 0.35f || Now < CautionT;
	const float ServicePulse = 0.5f - 0.5f * FMath::Cos(Now * 2.f * PI * 0.85f);
	const float ThermalGain = 0.08f + Heat * Heat * 0.62f;
	if (InteriorLights.Num() == 2)
	{
		const bool bAlive = !P.IsOut();
		if (UPointLightComponent* L = InteriorLights[0]) { L->SetLightColor(InteriorGlow); L->SetIntensity(bAlive ? 10.f * LightGain : 0.f); }
		if (UPointLightComponent* L = InteriorLights[1])
		{
			L->SetLightColor(bService ? Red : Amber);
			L->SetIntensity(bAlive ? LightGain * (ThermalGain * 9.f + (bService ? ServicePulse * 4.f : 0.f)) : 0.f);
		}
	}
	// on a client the guns of a robot flown elsewhere are run by the host: only their shots arrive (NetNoteShot)
	const bool bProxy = P.GetNetMode() == NM_Client && !P.IsLocallyControlled();
	for (int32 I = 0; I < LampMats.Num(); ++I)
	{
		UMaterialInstanceDynamic* Mat = LampMats[I];
		if (!Mat) continue;
		const int32 Id = LampIds[I];
		FLinearColor Col = Glow;
		float Strength = 0.f;
		if (P.IsOut()) Strength = 0.f; // dead board
		else if (Id == RDCab::LampGuide) { Col = InteriorGlow; Strength = LightGain * 0.72f; }
		else if (Id == RDCab::LampThermal) { Col = FLinearColor::LerpUsingHSV(InteriorGlow * 0.35f, Amber, Heat); Strength = LightGain * ThermalGain; }
		else if (Id == RDCab::LampService) { Col = bBreach ? Red : Amber; Strength = bService ? LightGain * (0.12f + ServicePulse * 0.68f) : 0.f; }
		else if (Id >= RDCab::LampHit0 && Id < RDCab::LampHit0 + RDCab::HitSegments)
		{
			// threat ring: bright for a moment, then fading; red for a hit, amber for a round that passed close
			const int32 Segment = Id - RDCab::LampHit0;
			const float Age = Damage && Segment < RDCab::HitSegments ? Now - Damage->ThreatAt[Segment] : ThreatLife;
			Col = Damage && Segment < RDCab::HitSegments && Damage->bThreatHurt[Segment] ? Red : Amber;
			Strength = Age < 0.25f ? 8.f : Age < ThreatLife ? 5.f * (1.f - (Age - 0.25f) / (ThreatLife - 0.25f)) : 0.f;
		}
		else if (Id >= RDCab::LampHeat0 && Id < RDCab::LampHeat0 + RDCab::HeatSegments)
		{
			const int32 Segment = Id - RDCab::LampHeat0;
			Col = Segment >= 6 ? Red : Segment >= 4 ? Amber : Glow;
			Strength = Heat > (Segment + 0.5f) / float(RDCab::HeatSegments) ? 3.f : 0.12f;
			if (P.bOverheated && !bBlink) Strength = 0.12f;
		}
		else if (Id == RDCab::LampCaution)
		{
			const bool bHurt = P.PilotHp < P.PilotMax * 0.35f || (Canopy && Canopy->bDestroyed);
			Col = Red;
			Strength = Now < CautionT ? 6.f : bHurt && bBlink ? 4.f : 0.f;
		}
		else
			for (const FRobotWeapon& W : P.Weapons)
			{
				if (LampOfSlot(W.Fit.Slot) != Id) continue;
				const FRobotPart* Gun = P.Part(W.PartKey);
				if (!Gun || Gun->bDestroyed || Gun->bDetached) break; // the lamp of a lost gun stays dark
				if (W.bThermalLocked || P.bOverheated) { Col = Red; Strength = bBlink ? 5.f : 0.5f; }
				else if (W.Cd > 0.12f || W.SalvoLeft > 0 || W.HeatFraction() > 0.8f || (bProxy && Now - W.LastShot < 0.15f)) { Col = Amber; Strength = 1.4f; }
				else Strength = 4.f;
				break;
			}
		Mat->SetVectorParameterValue(TEXT("Emissive"), Col);
		Mat->SetScalarParameterValue(TEXT("EmissiveStrength"), Strength);
	}
}

// ------------------------------------------------------------------ sound

void URobotCockpitComponent::TickSound(ARobotPawn& P, float /*Dt*/)
{
	const FRobotPart* Canopy = P.Part(NCockpit);
	FRobotCabinMix Mix;
	Mix.bTracks = P.Loadout.Legs == TEXT("tracks");
	Mix.bHover = P.Loadout.Legs == TEXT("hover");
	Mix.bBreach = Canopy && Canopy->bDestroyed;
	if (!P.IsOut())
	{
		Mix.Speed = FMath::Clamp(float(P.Vel.Size2D()) / FMath::Max(1.f, P.Stats.Speed), 0.f, 1.f);
		const float Heat = P.Stats.HeatCap > 0.f ? FMath::Clamp(P.Heat / P.Stats.HeatCap, 0.f, 1.f) : 0.f;
		Mix.Power = FMath::Clamp(0.5f * Mix.Speed + 0.3f * FMath::Abs(P.Input.Throttle) + 0.25f * Heat, 0.f, 1.f);
		// the twist servo turns the torso against the legs; the tilt servo follows the view up and down
		Mix.TorsoRate = FMath::Clamp((FMath::Abs(TorsoRate - HullRate) + FMath::Abs(PitchRate) * 0.7f) / FMath::Max(40.f, P.Stats.TwistRate), 0.f, 1.f);
		Mix.HullRate = FMath::Clamp(FMath::Abs(HullRate) / FMath::Max(30.f, P.Stats.Turn), 0.f, 1.f);
		Mix.bAlarm = P.bOverheated;
	}
	if (Sound) Sound->Update(Mix);
	// armour and glass between the pilot and the fight; a broken canopy lets most of it back in
	FRobotSound::CabinMuffle = Mix.bBreach ? 0.3f : 1.f;
	FRobotSound::CabinPos = Eye->GetComponentLocation();
}
