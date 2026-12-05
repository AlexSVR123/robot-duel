#include "RobotPawn.h"
#include "RobotSuperClock.h"
#include "RobotSuperActors.h"
#include "RobotWeaponHeatBudget.h"
#include "RobotWeaponAim.h"
#include "RobotPartLockTelemetry.h"
#include "RobotWeaponFx.h"
#include "RobotAIController.h"
#include "RobotSound.h"
#include "RobotTread.h"

#include "RobotCombat.h"
#include "RobotCoreArmor.h"
#include "RobotProjectile.h"
#include "RobotCosmetics.h"
#include "RobotHullDetail.h"
#include "RobotFx.h"
#include "RobotAtmosphere.h"
#include "RobotModules.h"
#include "RobotWar.h"
#include "RobotVillageScenery.h"
#include "Components/DecalComponent.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Camera/CameraComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/Material.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Engine/OverlapResult.h"
#include "Engine/CollisionProfile.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "RobotNet.h"
#include "GameFramework/PlayerState.h"
#include "Misc/ScopeExit.h"

namespace
{
	const FName NTorso(TEXT("torso"));
	const FName NCockpit(TEXT("cockpit"));
	const FName NLegL(TEXT("legL"));
	const FName NLegR(TEXT("legR"));
	constexpr float DEG = PI / 180.f;
	TAutoConsoleVariable<int32> CVarCoreDynamicArmor(TEXT("rd.CoreDynamicArmor"),0,
		TEXT("Experimental live mesh armor on front Core tiles. 0: conventional new panels; 1: convert on first kinetic impact. Existing damage is retained."),ECVF_Default);

	float WrapAng(float A) { return FMath::UnwindRadians(A); }
	float Gauss()
	{
		float U = 0.f, V = 0.f;
		while (U <= 0.f) U = FMath::FRand();
		while (V <= 0.f) V = FMath::FRand();
		return FMath::Sqrt(-2.f * FMath::Loge(U)) * FMath::Cos(2.f * PI * V);
	}
	/** Scatter a direction inside a cone of about AngRad (gaussian, most shots near the centre). */
	FVector SpreadDir(const FVector& Dir, float AngRad)
	{
		if (AngRad <= 0.f) return Dir;
		const float A = FMath::Abs(Gauss()) * AngRad * 0.6f, Phi = FMath::FRand() * 2.f * PI;
		const FVector U = FVector::CrossProduct(Dir, FMath::Abs(Dir.Z) < 0.9f ? FVector::UpVector : FVector::ForwardVector).GetSafeNormal();
		const FVector W = FVector::CrossProduct(Dir, U);
		return (Dir * FMath::Cos(A) + (U * FMath::Cos(Phi) + W * FMath::Sin(Phi)) * FMath::Sin(A)).GetSafeNormal();
	}
	float SpreadK(const FRobotWeapon& W) { return FMath::Max(0.7f, 1.45f - 0.15f * W.Fit.Grade - 0.06f * W.Fit.Level); }
	FLinearColor Hex(const FString& H, const FLinearColor& F = FLinearColor::White) { return URobotDuelDataSubsystem::HexColor(H, F); }

	void SetupHitMesh(UStaticMeshComponent* M)
	{
		// robot meshes are only for shots: traces on Visibility hit them, movement never does
		M->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		M->SetCollisionObjectType(ECC_WorldDynamic);
		M->SetCollisionResponseToAllChannels(ECR_Ignore);
		M->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		M->SetGenerateOverlapEvents(false);
		M->SetCanEverAffectNavigation(false);
	}
	void SwapDamageMesh(UStaticMeshComponent* Component, UStaticMesh* Mesh)
	{
		// FBX can reorder unused material slots when the armor shell is stripped away.
		// Match by name so the exposed steel keeps steel, and team paint keeps its color.
		TMap<FName, UMaterialInterface*> Materials;
		if (const UStaticMesh* Previous = Component->GetStaticMesh())
			for (int32 I = 0; I < Previous->GetStaticMaterials().Num(); ++I)
				Materials.Add(Previous->GetStaticMaterials()[I].MaterialSlotName, Component->GetMaterial(I));
		Component->SetStaticMesh(Mesh);
		Component->EmptyOverrideMaterials();
		for (int32 I = 0; I < Mesh->GetStaticMaterials().Num(); ++I)
			if (UMaterialInterface** Found = Materials.Find(Mesh->GetStaticMaterials()[I].MaterialSlotName)) Component->SetMaterial(I, *Found);
	}
}

ARobotPawn::ARobotPawn()
{
	PrimaryActorTick.bCanEverTick = true;
	bUseControllerRotationYaw = false;
	bUseControllerRotationPitch = false;
	bUseControllerRotationRoll = false;
	AutoPossessAI = EAutoPossessAI::Disabled;
	// online: the server owns the robot; movement goes through NetMove (prediction and interpolation), not the engine's
	bReplicates = true;
	SetReplicatingMovement(false);
	bAlwaysRelevant = true;
	SetNetUpdateFrequency(45.f);
	SetMinNetUpdateFrequency(20.f);
	NetPriority = 3.f;

	Body = CreateDefaultSubobject<UBoxComponent>(TEXT("Body"));
	RootComponent = Body;
	Body->SetBoxExtent(FVector(100.f, 100.f, 200.f));
	Body->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Body->SetCollisionObjectType(ECC_Pawn);
	Body->SetCollisionResponseToAllChannels(ECR_Block);
	Body->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	Body->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
	Body->SetCollisionResponseToChannel(ECC_PhysicsBody, ECR_Ignore);
	Body->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Ignore);
	Body->SetHiddenInGame(true);

	Visual = CreateDefaultSubobject<USceneComponent>(TEXT("Visual"));
	Visual->SetupAttachment(Body);

	CameraArm = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraArm"));
	CameraArm->SetupAttachment(Body);
	CameraArm->TargetArmLength = 1300.f;
	CameraArm->SocketOffset = FVector(0.f, 0.f, 350.f);
	CameraArm->bUsePawnControlRotation = true;
	CameraArm->bEnableCameraLag = true;
	CameraArm->CameraLagSpeed = 10.f;
	CameraArm->ProbeChannel = ECC_Camera;

	Camera = CreateDefaultSubobject<UCameraComponent>(TEXT("Camera"));
	Camera->SetupAttachment(CameraArm);
	Camera->SetFieldOfView(70.f);
}

const FRulesDef& ARobotPawn::Rules() const { return URobotDuelDataSubsystem::D(this).Rules; }

// ------------------------------------------------------------------ setup

void ARobotPawn::InitRobot(int32 InTeam, const FRobotLoadout& InLoadout, const FItemStateFn& GetState, const FString& InName)
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	if (!D.Chassis.Contains(InLoadout.Chassis) || !D.Legs.Contains(InLoadout.Legs)) return;
	StopWeaponMotion();
	struct FPreservedAttachment { TWeakObjectPtr<USceneComponent> Component; FName Parent; FTransform Relative; };
	TArray<FPreservedAttachment> PreservedAttachments;
	for (FArmorTile& Tile : Tiles) if (Tile.CoreArmor) { Tile.CoreArmor->DeactivateArmor(); Tile.CoreArmor->DestroyComponent(); }
	for (UDecalComponent* Mark : DamageMarks) if (IsValid(Mark)) Mark->DestroyComponent();
	if (Visual)
	{
		TArray<USceneComponent*> OldModel;
		Visual->GetChildrenComponents(true, OldModel);
		// Cabins and other independently managed attachments can live under a model
		// pivot. Preserve those roots; only components built by this pawn are replaced.
		for (USceneComponent* Component : OldModel)
			if (IsValid(Component) && !Component->ComponentHasTag(TEXT("RobotModel")) && Component->GetAttachParent()
				&& Component->GetAttachParent()->ComponentHasTag(TEXT("RobotModel")))
			{
				PreservedAttachments.Add({ Component, Component->GetAttachParent()->GetFName(), Component->GetRelativeTransform() });
				Component->AttachToComponent(Visual, FAttachmentTransformRules::KeepWorldTransform);
			}
		for (int32 I = OldModel.Num() - 1; I >= 0; --I)
			if (IsValid(OldModel[I]) && OldModel[I]->ComponentHasTag(TEXT("RobotModel"))) OldModel[I]->DestroyComponent();
	}
	ClearHullDetails();
	Weapons.Reset(); Parts.Reset(); Tiles.Reset(); Mounts.Reset(); HitZones.Reset(); BaseColors.Reset(); CockpitGlass.Reset();
	GunGlows.Reset(); GunSpinners.Reset(); GunBarrelMuzzles.Reset(); DamageMarks.Reset();
	NetGunCd.Reset(); NetGunSalvo.Reset(); NetGunSalvoT.Reset(); NetRotaryT = 0.f;
	Team = InTeam;
	RobotName = InName;
	Loadout = InLoadout;
	StateFn = GetState ? GetState : FItemStateFn([](const FString&, const FString&) { return FItemState(); });
	Stats = URobotDuelDataSubsystem::ComputeStats(D, Loadout, StateFn);
	AppliedMovementPacePercent = D.MovementPacePercent;

	// The body colours come from one place, so the cosmetics' readability rules judge the colours robots really have.
	const FRobotPaintColors Plain = RobotHullDetail::FactoryPaint(Loadout.Chassis, Team);
	Pal = FRobotPalette{ Plain.Primary, Plain.Dark, Plain.Accent, Team == 0 ? Hex(TEXT("#7fe6ff")) : Hex(TEXT("#ffd27a")), Plain.Tile };
	TeamPal = Pal;
	AppliedLook = FRobotNetLook();
	PaintSlots.Reset();
	TeamColor = Team == 0 ? Hex(TEXT("#4b93d8")) : Hex(TEXT("#d65a40"));

	const FChassisDef& Ch = D.Chassis.FindChecked(Loadout.Chassis);
	const FLegsDef& Lg = D.Legs.FindChecked(Loadout.Legs);
	HipM = Ch.Hip * Lg.HipMult;
	HalfHeightM = (HipM + Ch.Size.H + 0.6f) * 0.5f;
	// kneeling (RobotKneel.h): a frame that has the timings, on walker legs, gets its pose; a new robot stands
	KneelDef = Ch.Kneel;
	KneelPose = Loadout.Legs == TEXT("walker") && Ch.Kneel.Down > 0.f ? RobotLegFit::Kneel(RobotLegFit::ELegs::Walker, Loadout.Chassis == TEXT("aegis"), HipM) : RobotLegFit::FKneelPose();
	Kneel = FRobotKneel();
	const float HY = Ch.Size.W * 0.5f + 0.55f;
	const float HX = FMath::Max(Ch.Size.D * 0.5f + 0.35f, Loadout.Legs == TEXT("tracks") ? 1.5f : 1.0f);
	Body->SetBoxExtent(FVector(HX, HY, HalfHeightM) * RD_M);
	Visual->SetRelativeLocation(FVector(0.f, 0.f, -HalfHeightM * RD_M));
	CameraArm->TargetArmLength = 900.f + Ch.Size.D * 220.f;
	CameraArm->SocketOffset = FVector(0.f, 0.f, (HipM + Ch.Size.H) * 90.f);

	// parts
	const FString* LegNames = nullptr;
	static const FString Paws[] = { TEXT("Left legs"), TEXT("Right legs") };
	static const FString Two[] = { TEXT("Left leg"), TEXT("Right leg") };
	static const FString Trk[] = { TEXT("Left track"), TEXT("Right track") };
	static const FString Pod[] = { TEXT("Left pod"), TEXT("Right pod") };
	LegNames = Loadout.Legs == TEXT("paws") ? Paws : Loadout.Legs == TEXT("tracks") ? Trk : Loadout.Legs == TEXT("hover") ? Pod : Two;
	auto Mk = [this](FName Key, ERobotPartKind Kind, float Hp, float Armor, const FString& Label, const FString& Slot = FString())
	{
		FRobotPart P; P.Key = Key; P.Kind = Kind; P.Hp = P.MaxHp = FMath::Max(1.f, Hp); P.Armor = Armor; P.Label = Label; P.Slot = Slot; P.Ric = Stats.RicPart;
		Parts.Add(Key, P);
	};
	Mk(NCockpit, ERobotPartKind::Cockpit, Stats.Hp.Cockpit, Stats.Armor.Cockpit, TEXT("Cockpit"));
	Mk(NTorso, ERobotPartKind::Torso, Stats.Hp.Torso, Stats.Armor.Torso, TEXT("Core"));
	Mk(TEXT("armL"), ERobotPartKind::Arm, Stats.Hp.Arm, Stats.Armor.Arm, TEXT("Left arm"));
	Mk(TEXT("armR"), ERobotPartKind::Arm, Stats.Hp.Arm, Stats.Armor.Arm, TEXT("Right arm"));
	Mk(NLegL, ERobotPartKind::Leg, Stats.Hp.Leg, Stats.Armor.Leg, LegNames[0]);
	Mk(NLegR, ERobotPartKind::Leg, Stats.Hp.Leg, Stats.Armor.Leg, LegNames[1]);
	for (const FFittedWeapon& W : Stats.Weapons)
		Mk(FName(*(TEXT("w_") + W.Slot)), ERobotPartKind::Weapon, W.Hp, Stats.WeaponArmor, W.Def.Name, W.Slot);

	BuildModel();
	BuildHullDetails();
	for (const FPreservedAttachment& Attachment : PreservedAttachments)
		if (USceneComponent* Component = Attachment.Component.Get())
			if (const auto* NewParent = Mounts.Find(Attachment.Parent))
			{
				Component->AttachToComponent(NewParent->Get(), FAttachmentTransformRules::KeepRelativeTransform);
				Component->SetRelativeTransform(Attachment.Relative);
			}

	// plates: each has its own HP and armour; the chest grid is the thick main armour
	const FFrontPlateRules& FP = D.Rules.FrontPlate;
	for (FArmorTile& T : Tiles)
	{
		T.MaxHp = T.Hp = Stats.TileHp * (T.bFront ? FP.Hp : 1.f);
		T.Armor = Stats.TileArmor * (T.bFront ? FP.Armor : 1.f);
		T.Ric = Stats.TileRic;
	}

	for (const FFittedWeapon& W : Stats.Weapons)
	{
		FRobotWeapon RW;
		RW.Fit = W;
		RW.PartKey = FName(*(TEXT("w_") + W.Slot));
		RW.Group = W.Slot == TEXT("armL") ? 'L' : W.Slot == TEXT("armR") ? 'R' : 'S';
		if (TObjectPtr<USceneComponent>* Mz = Mounts.Find(FName(*(TEXT("muzzle_") + W.Slot)))) RW.Muzzle = *Mz;
		if (const auto* Tips = GunBarrelMuzzles.Find(RW.PartKey)) RW.BarrelMuzzles = *Tips;
		Weapons.Add(RW);
	}
	PilotHp = PilotMax = Stats.PilotHp;

	SuperId = Ch.SuperId;
	SuperCharges = 0; SuperCredit = 0.f;
	if (const FSuperDef* S = D.Supers.Find(SuperId)) { SuperDef = *S; SuperCd = S->Cooldown * 0.4f; }
	else SuperId.Reset();

	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this)) C->RegisterRobot(this);

	// drones, shield, smoke launcher, point defence
	if (!ModuleComp)
	{
		ModuleComp = NewObject<URobotModuleComponent>(this, TEXT("Modules"));
		ModuleComp->RegisterComponent();
	}
	ModuleComp->Setup(this);

	// online: a shared part order, and on the server the record the clients build this robot from
	Parts.GetKeys(NetPartKeys);
	NetPartKeys.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
	if (!FRobotNet::IsClient(this))
	{
		if (URobotNetSubsystem* Net = URobotNetSubsystem::Get(this)) NetSpawn.NetId = Net->AssignId(this);
		NetWriteSpawn();
	}
}

void ARobotPawn::AddPerk(const FString& Id, int32 Mk)
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FModuleDef* Def = D.Modules.Find(Id);
	if (!Def || Def->Mk.Num() == 0 || Stats.Mod(*Id)) return;
	FFittedModule F;
	F.Id = Id;
	F.Mk = FMath::Clamp(Mk, 1, Def->Mk.Num());
	F.Weight = 0.f; // perks need no socket and weigh nothing
	F.S = Def->Mk[F.Mk - 1];
	Stats.Modules.Add(F);
	PerkIds.Add(Id);
	// passive modules that were baked into the stats when the robot was built
	if (Id == TEXT("apRounds"))
		for (FRobotWeapon& W : Weapons) if (W.Fit.Def.Kind == TEXT("bullet") || W.Fit.Def.IsSplashy()) W.Fit.Pen += F.S.Pen;
	if (Id == TEXT("coolant")) Stats.Cooling *= F.S.Cooling;
	if (Id == TEXT("deflector"))
	{
		for (TPair<FName, FRobotPart>& KV : Parts) KV.Value.Ric = FMath::Min(0.95f, KV.Value.Ric + F.S.Ric);
		for (FArmorTile& T : Tiles) T.Ric = FMath::Min(0.95f, T.Ric + F.S.Ric);
	}
	if (ModuleComp) ModuleComp->AddModule(F);
	if (!FRobotNet::IsClient(this)) { NetSpawn.PerkIds.Add(Id); NetSpawn.PerkMks.Add(uint8(F.Mk)); }
}

void ARobotPawn::Place(const FVector2D& XY, float Yaw)
{
	HullYaw = TorsoYaw = Yaw;
	// the village has real ground: stand on it, and slide over it by height rather than by collision
	FRobotGround::IgnoreTerrain(Body);
	SetActorLocationAndRotation(FVector(XY.X, XY.Y, FRobotGround::Z(XY.X, XY.Y) + HalfHeightM * RD_M + 2.f), FRotator(0.f, FMath::RadiansToDegrees(Yaw), 0.f));
	if (Controller) Controller->SetControlRotation(FRotator(-12.f, FMath::RadiansToDegrees(Yaw), 0.f));
	Gait.Reset(); // set down here: it stands square, it did not walk here
	SyncVisual(0.f);
}

void ARobotPawn::EndPlay(const EEndPlayReason::Type Reason)
{
	ClearHullDetails();
	StopWeaponMotion();
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this)) C->UnregisterRobot(this);
	if (URobotNetSubsystem* Net = URobotNetSubsystem::Get(this)) Net->Unregister(this);
	Super::EndPlay(Reason);
}

// ------------------------------------------------------------------ modular hard-surface model

void ARobotPawn::SetMeshColor(UStaticMeshComponent* M, const FLinearColor& C)
{
	if (!M) return;
	for (FArmorTile& T : Tiles) if (T.Mesh == M && T.CoreArmor)
	{
		T.CoreArmor->SetArmorTint(C);
		if (auto* DynamicMaterial=Cast<UMaterialInstanceDynamic>(T.CoreArmor->GetMaterial(0))) DynamicMaterial->SetScalarParameterValue(TEXT("Cloak"),bCloakLook?1.f:0.f);
	}
	if (M->ComponentHasTag(TEXT("BastionArt")))
	{
		const FLinearColor Base = BaseColors.FindRef(M);
		const float BaseBrightness = FMath::Max3(Base.R, Base.G, Base.B);
		const float CurrentBrightness = FMath::Max3(C.R, C.G, C.B);
		float Strength = FMath::Clamp(CurrentBrightness / FMath::Max(0.001f, BaseBrightness), 0.f, 1.f);
		const FRobotPart* CockpitPart = Parts.Find(NCockpit);
		if (CockpitGlass.Contains(M) && (bDead || bKO || (CockpitPart && CockpitPart->bDestroyed))) Strength = 0.f;
		for (int32 Slot = 0; Slot < M->GetNumMaterials(); ++Slot)
			if (UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(M->GetMaterial(Slot)))
			{
				MID->SetScalarParameterValue(TEXT("Damage"), 1.f - Strength);
				MID->SetScalarParameterValue(TEXT("Cloak"), bCloakLook ? 1.f : 0.f);
			}
		return;
	}
	if (UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(M->GetMaterial(0)))
	{
		MID->SetVectorParameterValue(TEXT("Color"), C);
		// sculpted-core lights and canopies dim with their part and go out when it breaks
		if (M->ComponentHasTag(TEXT("RDGlow")))
		{
			const FLinearColor Base = BaseColors.FindRef(M);
			const float R = FMath::Clamp(FMath::Max3(C.R, C.G, C.B) / FMath::Max(0.001f, FMath::Max3(Base.R, Base.G, Base.B)), 0.f, 1.f);
			const bool bGlass = CockpitGlass.Contains(M);
			MID->SetScalarParameterValue(TEXT("EmissiveStrength"), (bGlass ? 1.2f : 4.f) * R * R);
		}
	}
}

URobotCoreArmor* ARobotPawn::EnsureCoreArmor(int32 TileIndex,bool bForce)
{
	if (!Tiles.IsValidIndex(TileIndex)) return nullptr;
	FArmorTile& T=Tiles[TileIndex];
	if (T.CoreArmor) return T.CoreArmor;
	if ((!bForce && CVarCoreDynamicArmor.GetValueOnGameThread()==0) || T.Zone!=NTorso || !T.bFront || !T.bAlive || !T.Mesh) return nullptr;
	T.CoreArmor=URobotCoreArmor::Create(this,TileIndex,T.Mesh);
	if (!T.CoreArmor) return nullptr;
	T.CoreObservedHp=T.Hp;
	HitZones.Add(T.CoreArmor.Get(),FHitZoneRef{T.Zone,TileIndex});
	T.Mesh->SetVisibility(false);
	T.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	T.CoreArmor->SetCastShadow(!bCloakLook);
	T.CoreArmor->SetArmorTint(bCloakLook?FLinearColor(.12f,.14f,.16f):T.Base*(1.f-T.Stage*.16f));
	return T.CoreArmor;
}

UStaticMeshComponent* ARobotPawn::AddShape(UStaticMesh* Mesh, USceneComponent* Parent, const FVector& LocM, const FVector& SizeM,
	const FLinearColor& Color, FName Zone, int32 Tile, const FRotator& Rot, bool bTintArmor)
{
	UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(this);
	M->ComponentTags.Add(TEXT("RobotModel"));
	M->SetStaticMesh(Mesh);
	M->SetupAttachment(Parent);
	M->SetRelativeLocation(LocM * RD_M);
	M->SetRelativeRotation(Rot);
	M->SetRelativeScale3D(SizeM);
	if (Mesh && Mesh->GetName().StartsWith(TEXT("SM_Bastion")))
	{
		M->ComponentTags.Add(TEXT("BastionArt"));
		const TArray<FStaticMaterial>& Slots = Mesh->GetStaticMaterials();
		for (int32 Slot = 0; Slot < Slots.Num(); ++Slot)
		{
			UMaterialInterface* Base = Mesh->GetMaterial(Slot);
			if (!Base) continue;
			const FString SlotName = Slots[Slot].MaterialSlotName.ToString();
			UMaterialInstanceDynamic* MID = UMaterialInstanceDynamic::Create(Base, this);
			if (SlotName.Contains(TEXT("Team")) || (bTintArmor && SlotName.Contains(TEXT("Armor"))))
				MID->SetVectorParameterValue(TEXT("Color"), Color);
			if (SlotName.Contains(TEXT("Light"))) MID->SetVectorParameterValue(TEXT("Color"), Pal.Glow);
			if (SlotName.Contains(TEXT("Glass"))) MID->SetVectorParameterValue(TEXT("Color"), Pal.Glow * 0.11f);
			M->SetMaterial(Slot, MID);
		}
	}
	else M->SetMaterial(0, FRobotShapes::Tinted(this, Color));
	SetupHitMesh(M);
	M->RegisterComponent();
	HitZones.Add(M, FHitZoneRef{ Zone, Tile });
	BaseColors.Add(M, Color);
	// which palette colour it was built with, so a paint scheme can recolour it later (RobotLook.cpp)
	const EPaintRole PaintRole = Tile != INDEX_NONE ? EPaintRole::Plate : Color.Equals(TeamPal.Primary) ? EPaintRole::Primary
		: Color.Equals(TeamPal.Dark) ? EPaintRole::Dark : Color.Equals(TeamPal.Accent) ? EPaintRole::Accent : EPaintRole::None;
	if (PaintRole != EPaintRole::None) { NotePaint(M, PaintRole); PaintSlots.FindChecked(M).bTintArmor = bTintArmor; }
	if (Tile == INDEX_NONE)
		if (FRobotPart* P = Parts.Find(Zone)) { P->Meshes.Add(M); if (!P->Aim) P->Aim = M; }
	return M;
}

UStaticMeshComponent* ARobotPawn::AddRobotMesh(const TCHAR* AssetName, USceneComponent* Parent, const FVector& LocM,
	const FVector& SizeM, const FLinearColor& Color, FName Zone, int32 Tile, const FRotator& Rot, bool bTintArmor)
{
	static TMap<FName, TWeakObjectPtr<UStaticMesh>> MeshCache;
	TWeakObjectPtr<UStaticMesh>& Cached = MeshCache.FindOrAdd(FName(AssetName));
	if (!Cached.IsValid())
	{
		const FString Path = FString::Printf(TEXT("/Game/RobotArt/Meshes/%s.%s"), AssetName, AssetName);
		Cached = LoadObject<UStaticMesh>(nullptr, *Path);
	}
	return Cached.IsValid() ? AddShape(Cached.Get(), Parent, LocM, SizeM, Color, Zone, Tile, Rot, bTintArmor) : nullptr;
}

UStaticMeshComponent* ARobotPawn::AddBox(USceneComponent* Parent, const FVector& LocM, const FVector& SizeM, const FLinearColor& Color, FName Zone, int32 Tile, const FRotator& Rot)
{
	if (UStaticMeshComponent* M = AddRobotMesh(TEXT("SM_BastionBevelBox"), Parent, LocM, SizeM, Color, Zone, Tile, Rot, true)) return M;
	return AddShape(FRobotShapes::Cube(), Parent, LocM, SizeM, Color, Zone, Tile, Rot);
}

UStaticMeshComponent* ARobotPawn::AddCyl(USceneComponent* Parent, const FVector& LocM, float RadiusM, float LengthM, const FLinearColor& Color, FName Zone, bool bAlongX)
{
	if (UStaticMeshComponent* M = AddRobotMesh(TEXT("SM_BastionCylinder"), Parent, LocM, FVector(RadiusM * 2.f, RadiusM * 2.f, LengthM),
		Color, Zone, INDEX_NONE, bAlongX ? FRotator(-90.f, 0.f, 0.f) : FRotator::ZeroRotator)) return M;
	return AddShape(FRobotShapes::Cylinder(), Parent, LocM, FVector(RadiusM * 2.f, RadiusM * 2.f, LengthM), Color, Zone, INDEX_NONE,
		bAlongX ? FRotator(-90.f, 0.f, 0.f) : FRotator::ZeroRotator);
}

USceneComponent* ARobotPawn::AddPivot(USceneComponent* Parent, const FVector& LocM, FName Name)
{
	USceneComponent* S = NewObject<USceneComponent>(this, Name);
	S->ComponentTags.Add(TEXT("RobotModel"));
	S->SetupAttachment(Parent);
	S->SetRelativeLocation(LocM * RD_M);
	S->RegisterComponent();
	Mounts.Add(Name, S);
	return S;
}

void ARobotPawn::AddPlate(USceneComponent* Parent, FName Zone, const FVector& LocM, const FVector& SizeM, bool bFront)
{
	if (!Stats.bHasTile) return;
	const int32 Idx = Tiles.Num();
	const FLinearColor Col = FMath::Lerp(Pal.Tile, Pal.Primary, 0.45f);
	FArmorTile T;
	T.Zone = Zone;
	T.bFront = bFront;
	T.Base = Col;
	Tiles.Add(T);
	FVector PlateScale = SizeM;
	FRotator PlateRotation = LocM.X < 0.f ? FRotator(0.f, 180.f, 0.f) : FRotator::ZeroRotator;
	if (SizeM.Y < SizeM.X && SizeM.Y < SizeM.Z)
	{
		PlateScale = FVector(SizeM.Y, SizeM.X, SizeM.Z);
		PlateRotation = FRotator(0.f, LocM.Y < 0.f ? -90.f : 90.f, 0.f);
	}
	else if (SizeM.Z < SizeM.X && SizeM.Z < SizeM.Y)
	{
		PlateScale = FVector(SizeM.Z, SizeM.Y, SizeM.X);
		PlateRotation = FRotator(LocM.Z < 0.f ? -90.f : 90.f, 0.f, 0.f);
	}
	Tiles[Idx].Mesh = AddRobotMesh(TEXT("SM_BastionPlate"), Parent, LocM, PlateScale, Col, Zone, Idx, PlateRotation);
	if (!Tiles[Idx].Mesh) Tiles[Idx].Mesh = AddBox(Parent, LocM, SizeM, Col, Zone, Idx);
}

void ARobotPawn::AddLegParts(USceneComponent* Shin, USceneComponent* Thigh, FName Zone, RobotLegFit::ELegs Legs, bool bAegis, float LegHipM, float Side)
{
	// everything is laid out on the straight leg; what rides on the thigh is put on the knee's pivot instead
	const FVector KneeM(0.f, 0.f, RobotLegFit::Knee(Legs, LegHipM).AtM);
	TArray<RobotLegFit::FShell> Bones;
	RobotLegFit::Bones(Legs, LegHipM, Bones);
	const bool bPads = Legs == RobotLegFit::ELegs::Paws;
	for (const RobotLegFit::FShell& Bn : Bones)
	{
		USceneComponent* On = Bn.bThigh ? Thigh : Shin;
		const FVector At = Bn.bThigh ? Bn.LocM - KneeM : Bn.LocM;
		if (bPads || !AddRobotMesh(Bn.bThigh ? TEXT("SM_BastionThigh") : TEXT("SM_BastionShin"), On, At, Bn.SizeM, Pal.Primary, Zone, INDEX_NONE, Bn.Rot))
			AddBox(On, At, Bn.SizeM, Pal.Dark, Zone, INDEX_NONE, Bn.Rot);
	}
	TArray<RobotLegFit::FShell> List;
	RobotLegFit::Shells(Legs, bAegis, LegHipM, Side, List);
	for (const RobotLegFit::FShell& Sh : List)
	{
		USceneComponent* On = Sh.bThigh ? Thigh : Shin;
		const FVector At = Sh.bThigh ? Sh.LocM - KneeM : Sh.LocM;
		if (Sh.bTile) AddPlate(On, Zone, At, Sh.SizeM, false);
		else AddBox(On, At, Sh.SizeM, Pal.Primary, Zone, INDEX_NONE, Sh.Rot);
	}
}

void ARobotPawn::BuildModel()
{
	bGaitInit = false; // the legs are rebuilt: the walk starts over, standing square
	LegRigs.Reset();
	Soot.Reset(); // a rebuilt robot is clean
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FChassisDef& Ch = D.Chassis.FindChecked(Loadout.Chassis);
	const float W = Ch.Size.W, H = Ch.Size.H, Dp = Ch.Size.D, Hip = HipM, As = Ch.ArmScale;
	const FLinearColor Joint = Hex(TEXT("#2b3036"));
	const FString& Lt = Loadout.Legs;

	// ---- legs ----
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const float S = Side == 0 ? -1.f : 1.f; // left = -Y
		const FName Zone = Side == 0 ? NLegL : NLegR;
		const bool bTracks = Lt == TEXT("tracks");
		USceneComponent* G = AddPivot(Visual, FVector(0.f, S * (bTracks ? W * 0.5f + 0.05f : W * 0.32f), 0.f), FName(*FString::Printf(TEXT("leg_%d"), Side)));
		if (bTracks)
		{
			AddBox(G, FVector(0, 0, Hip * 0.5f), FVector(Dp + 1.6f, 0.9f, Hip), Pal.Dark, Zone);
			AddBox(G, FVector(0, S * 0.47f, Hip * 0.5f), FVector(Dp + 1.2f, 0.06f, Hip * 0.6f), Joint, Zone);
			for (int32 k = 0; k < 3; ++k) AddPlate(G, Zone, FVector((k - 1) * (Dp + 1.2f) / 3.f, S * 0.5f, Hip * 0.6f), FVector((Dp + 1.f) / 3.f, 0.08f, Hip * 0.45f), false);
			AddPlate(G, Zone, FVector((Dp + 1.6f) * 0.5f + 0.04f, 0, Hip * 0.55f), FVector(0.08f, 0.8f, Hip * 0.5f), false);
			AddPlate(G, Zone, FVector(-(Dp + 1.6f) * 0.5f - 0.04f, 0, Hip * 0.55f), FVector(0.08f, 0.8f, Hip * 0.5f), false);
		}
		else if (Lt == TEXT("hover"))
		{
			AddBox(G, FVector(0, 0, Hip * 0.75f), FVector(0.35f, 0.35f, Hip * 0.5f), Joint, Zone);
			AddBox(G, FVector(0, 0, Hip * 0.35f), FVector(1.6f, 1.0f, Hip * 0.5f), Pal.Dark, Zone);
			AddCyl(G, FVector(0, 0, Hip * 0.08f), 0.45f, 0.12f, Pal.Glow, Zone, false);
			AddPlate(G, Zone, FVector(0, S * 0.54f, Hip * 0.35f), FVector(1.3f, 0.08f, Hip * 0.4f), false);
			AddPlate(G, Zone, FVector(0.84f, 0, Hip * 0.35f), FVector(0.08f, 0.8f, Hip * 0.4f), false);
			AddPlate(G, Zone, FVector(-0.84f, 0, Hip * 0.35f), FVector(0.08f, 0.8f, Hip * 0.4f), false);
			AddPlate(G, Zone, FVector(0, 0, Hip * 0.62f), FVector(1.3f, 0.8f, 0.08f), false);
		}
		else if (Lt == TEXT("paws"))
		{
			for (int32 k = 0; k < 2; ++k)
			{
				// each of the four legs steps for itself: it turns about its own foot, and its pad stays on the ground
				const float X = (k == 0 ? 1.f : -1.f) * Dp * 0.35f;
				// the hock half way up folds back, so the top of the leg stays on its hip however low the body rides
				const RobotLegFit::FKnee Hock = RobotLegFit::Knee(RobotLegFit::ELegs::Paws, Hip);
				USceneComponent* L = AddPivot(G, FVector(X, 0, 0), FName(*FString::Printf(TEXT("leg_%d_%d"), Side, k)));
				USceneComponent* Upper = AddPivot(L, FVector(0, 0, Hock.AtM), FName(*FString::Printf(TEXT("thigh_%d_%d"), Side, k)));
				USceneComponent* Pad = AddPivot(L, FVector::ZeroVector, FName(*FString::Printf(TEXT("sole_%d_%d"), Side, k)));
				AddLegParts(L, Upper, Zone, RobotLegFit::ELegs::Paws, false, Hip, S);
				if (UStaticMeshComponent* Drum = AddCyl(L, FVector(0, 0, Hock.AtM), 0.19f, 0.54f, FLinearColor(.42f, .45f, .48f), Zone, false))
					Drum->SetRelativeRotation(FRotator(0.f, 0.f, 90.f)); // the hock's drum, across the leg
				const RobotLegFit::FShell PadBox = RobotLegFit::Sole(RobotLegFit::ELegs::Paws);
				AddBox(Pad, PadBox.LocM, PadBox.SizeM, Joint, Zone);
				// a trot: each fore foot goes with the hind foot across from it
				FLegRig Rig; Rig.Leg = L; Rig.Thigh = Upper; Rig.Knee = Hock; Rig.Sole = Pad; Rig.Group = (Side + k) % 2;
				Rig.Rest = (G->GetRelativeLocation() + L->GetRelativeLocation());
				LegRigs.Add(Rig);
			}
		}
		else // walker, strider
		{
			const bool bStrider = Lt == TEXT("strider");
			const RobotLegFit::ELegs Kind = bStrider ? RobotLegFit::ELegs::Strider : RobotLegFit::ELegs::Walker;
			// G is the shin, turning about the ankle; the thigh turns about the knee, so its top stays on the hip
			const RobotLegFit::FKnee Knee = RobotLegFit::Knee(Kind, Hip);
			USceneComponent* Thigh = AddPivot(G, FVector(0, 0, Knee.AtM), FName(*FString::Printf(TEXT("thigh_%d"), Side)));
			// bones, plates and guards come from RobotLegFit, which RobotLegFitTest walks to prove none of them cuts into
			// the foot, into each other across the knee, or further into the hull than it leaves room for
			const bool bAegisLegs = Loadout.Chassis == TEXT("aegis");
			AddLegParts(G, Thigh, Zone, Kind, bAegisLegs, Hip, S);
			// the foot hangs on an ankle of its own: the leg leans and turns over it while the sole stays flat where it was put down
			USceneComponent* Sole = AddPivot(G, FVector::ZeroVector, FName(*FString::Printf(TEXT("sole_%d"), Side)));
			const RobotLegFit::FShell SoleBox = RobotLegFit::Sole(Kind);
			if (!AddRobotMesh(TEXT("SM_BastionFoot"), Sole, SoleBox.LocM, SoleBox.SizeM, Joint, Zone))
				AddBox(Sole, SoleBox.LocM, SoleBox.SizeM, Joint, Zone);
			FLegRig Rig; Rig.Leg = G; Rig.Thigh = Thigh; Rig.Knee = Knee; Rig.Sole = Sole; Rig.Group = Side;
			Rig.Rest = G->GetRelativeLocation();
			if (bAegisLegs)
			{
				// New assault frame: exposed paired actuators behind the knee guard, from the thigh down to the shin (high on
				// the leg, clear of the foot). UpdateGait re-aims them as the knee folds.
				for (float Edge : { -1.f, 1.f })
				{
					FLegRod R;
					R.Top = FVector(-.20f, Edge * .30f, Hip * .77f) * RD_M;
					R.Low = FVector(.04f, Edge * .32f, Hip * .34f) * RD_M;
					const float Len = float(FVector::Dist(R.Top, R.Low));
					R.SleeveAtCm = Len * .2f;
					const FRotator Turn = FRotationMatrix::MakeFromZ(R.Low - R.Top).Rotator();
					if (auto* Rod = AddCyl(G, (R.Top + R.Low) * .5f / RD_M, .035f, Len / RD_M, FLinearColor(.42f, .45f, .48f), Zone, false)) { Rod->SetRelativeRotation(Turn); R.Rod = Rod; }
					if (auto* Sleeve = AddCyl(G, FMath::Lerp(R.Top, R.Low, .2f) / RD_M, .058f, Len * .39f / RD_M, Joint, Zone, false)) { Sleeve->SetRelativeRotation(Turn); R.Sleeve = Sleeve; }
					Rig.Rods.Add(R);
				}
			}
			LegRigs.Add(Rig);
		}
		if (FRobotPart* P = Parts.Find(Zone)) P->Aim = G;
	}

	// sculpted frames build their own torso, cockpit, arms and mounts
	if (BuildSculptedCore()) return;

	// ---- torso ----
	TorsoPivot = AddPivot(Visual, FVector(0, 0, Hip), TEXT("torsoPivot"));
	UStaticMeshComponent* Core = AddRobotMesh(TEXT("SM_BastionTorso"), TorsoPivot, FVector(0, 0, H * 0.5f), FVector(Dp, W, H), Pal.Primary, NTorso);
	const bool bDetailedCore = Core != nullptr;
	if (!Core) Core = AddBox(TorsoPivot, FVector(0, 0, H * 0.5f), FVector(Dp, W, H), Pal.Primary, NTorso);
	if (FRobotPart* P = Parts.Find(NTorso)) P->Aim = Core;
	if (!bDetailedCore) AddBox(TorsoPivot, FVector(-Dp * 0.5f - 0.1f, 0, H * 0.55f), FVector(0.2f, W * 0.6f, H * 0.25f), Pal.Glow * 0.5f, NTorso);
	// front grid (thick main armour)
	{
		const int32 Cols = FMath::Max(1, Ch.PlateCols), Rows = FMath::Max(1, Ch.PlateRows);
		const float GW = W * 0.8f / Cols, GH = H * 0.7f / Rows;
		for (int32 c = 0; c < Cols; ++c)
			for (int32 r = 0; r < Rows; ++r)
				AddPlate(TorsoPivot, NTorso, FVector(Dp * 0.5f + 0.05f, -W * 0.4f + GW * (c + 0.5f), H * 0.18f + GH * (r + 0.5f)), FVector(0.1f, GW * 0.92f, GH * 0.92f), true);
	}
	for (int32 Side = 0; Side < 2; ++Side) // 4 per flank
	{
		const float S = Side == 0 ? -1.f : 1.f;
		for (int32 c = 0; c < 2; ++c)
			for (int32 r = 0; r < 2; ++r)
				AddPlate(TorsoPivot, NTorso, FVector(-Dp * 0.2f + c * Dp * 0.4f, S * (W * 0.5f + 0.04f), H * 0.32f + r * H * 0.36f), FVector(Dp * 0.36f, 0.08f, H * 0.32f), false);
	}
	for (int32 c = 0; c < 2; ++c) // 4 back
		for (int32 r = 0; r < 2; ++r)
			AddPlate(TorsoPivot, NTorso, FVector(-Dp * 0.5f - 0.04f, -W * 0.22f + c * W * 0.44f, H * 0.3f + r * H * 0.4f), FVector(0.08f, W * 0.4f, H * 0.32f), false);
	for (int32 k = 0; k < 2; ++k) // 2 roof
		AddPlate(TorsoPivot, NTorso, FVector(-Dp * 0.22f + k * Dp * 0.44f, 0, H + 0.04f), FVector(Dp * 0.4f, W * 0.7f, 0.08f), false);
	for (int32 k = 0; k < 2; ++k) // 2 pelvis
		AddPlate(TorsoPivot, NTorso, FVector(Dp * 0.5f + 0.04f, (k ? 1.f : -1.f) * W * 0.2f, H * 0.07f), FVector(0.08f, W * 0.32f, H * 0.12f), false);

	// ---- cockpit ----
	{
		FVector Sz, Loc;
		const FString& St = Ch.CockpitStyle;
		if (St == TEXT("top")) { Sz = FVector(Dp * 0.45f, W * 0.45f, H * 0.35f); Loc = FVector(Dp * 0.12f, 0, H + Sz.Z * 0.5f); }
		else if (St == TEXT("collar")) { Sz = FVector(Dp * 0.35f, W * 0.4f, H * 0.3f); Loc = FVector(Dp * 0.3f, 0, H + Sz.Z * 0.4f); }
		else if (St == TEXT("cat")) { Sz = FVector(Dp * 0.3f, W * 0.55f, H * 0.45f); Loc = FVector(Dp * 0.5f + Sz.X * 0.35f, 0, H * 0.62f); }
		else { Sz = FVector(Dp * 0.3f, W * 0.5f, H * 0.35f); Loc = FVector(Dp * 0.5f + Sz.X * 0.3f, 0, H * 0.72f); }
		UStaticMeshComponent* Ck = AddRobotMesh(TEXT("SM_BastionCockpit"), TorsoPivot, Loc, Sz, Pal.Dark, NCockpit);
		const bool bDetailedCockpit = Ck != nullptr;
		if (!Ck) Ck = AddBox(TorsoPivot, Loc, Sz, Pal.Dark, NCockpit);
		if (FRobotPart* P = Parts.Find(NCockpit)) P->Aim = Ck;
		if (bDetailedCockpit) CockpitGlass.Add(Ck);
		else CockpitGlass.Add(AddBox(TorsoPivot, Loc + FVector(Sz.X * 0.5f + 0.02f, 0, Sz.Z * 0.1f), FVector(0.06f, Sz.Y * 0.8f, Sz.Z * 0.5f), Pal.Glow, NCockpit));
		AddPlate(TorsoPivot, NCockpit, Loc + FVector(0, -(Sz.Y * 0.5f + 0.04f), 0), FVector(Sz.X * 0.8f, 0.08f, Sz.Z * 0.7f), false);
		AddPlate(TorsoPivot, NCockpit, Loc + FVector(0, Sz.Y * 0.5f + 0.04f, 0), FVector(Sz.X * 0.8f, 0.08f, Sz.Z * 0.7f), false);
	}

	// ---- arms and their guns ----
	TMap<FString, const FFittedWeapon*> BySlot;
	for (const FFittedWeapon& Wp : Stats.Weapons) BySlot.Add(Wp.Slot, &Wp);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const float S = Side == 0 ? -1.f : 1.f;
		const FString Slot = Side == 0 ? TEXT("armL") : TEXT("armR");
		const FName Zone(*Slot);
		USceneComponent* Arm = AddPivot(TorsoPivot, FVector(0, S * (W * 0.5f + 0.4f * As), H * 0.6f), FName(*(TEXT("arm_") + Slot)));
		if (!AddRobotMesh(TEXT("SM_BastionArm"), Arm, FVector::ZeroVector, FVector(0.9f, 0.6f, 1.0f) * As, Pal.Primary, Zone))
			AddBox(Arm, FVector::ZeroVector, FVector(0.9f, 0.6f, 1.0f) * As, Pal.Primary, Zone);
		AddBox(Arm, FVector(0, -S * 0.3f * As, 0.3f * As), FVector(0.4f, 0.3f, 0.4f) * As, Joint, Zone);
		AddPlate(Arm, Zone, FVector(0, S * (0.3f * As + 0.04f), 0), FVector(0.7f, 0.08f, 0.8f) * As, false);
		AddPlate(Arm, Zone, FVector(0, 0, 0.5f * As + 0.04f), FVector(0.7f, 0.5f, 0.08f) * As, false);
		AddPlate(Arm, Zone, FVector(-0.45f * As - 0.04f, 0, 0), FVector(0.08f, 0.5f, 0.8f) * As, false);
		AddPlate(Arm, Zone, FVector(0, 0, -0.5f * As - 0.04f), FVector(0.7f, 0.5f, 0.08f) * As, false);
		if (FRobotPart* P = Parts.Find(Zone)) P->Aim = Arm;
		USceneComponent* Mount = AddPivot(Arm, FVector(0.45f * As, 0, -0.1f * As), FName(*(TEXT("mount_") + Slot)));
		if (const FFittedWeapon* const* Wp = BySlot.Find(Slot)) BuildWeapon(**Wp, Mount, FName(*(TEXT("w_") + Slot)), FMath::Max(0.75f, As));
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FString Slot = Side == 0 ? TEXT("shoulderL") : TEXT("shoulderR");
		const FFittedWeapon* const* Wp = BySlot.Find(Slot);
		if (!Wp) continue;
		const float S = Side == 0 ? -1.f : 1.f;
		USceneComponent* Mount = AddPivot(TorsoPivot, FVector(Dp * 0.05f, S * W * 0.3f, H + 0.35f), FName(*(TEXT("mount_") + Slot)));
		AddBox(Mount, FVector(-0.2f, 0, -0.2f), FVector(0.5f, 0.4f, 0.3f), Joint, FName(*(TEXT("w_") + Slot)));
		BuildWeapon(**Wp, Mount, FName(*(TEXT("w_") + Slot)), 1.f);
	}
	if (bDetailedCore) UE_LOG(LogTemp, Log, TEXT("Robot Duel: Bastion art loaded for %s (%d damageable meshes)"), *RobotName, HitZones.Num());
}

void ARobotPawn::BuildWeapon(const FFittedWeapon& Wp, USceneComponent* Mount, FName Zone, float Sc)
{
	const FWeaponDef& D = Wp.Def;
	const FString& K = D.Kind;
	const FLinearColor Gun = Hex(TEXT("#3b4148")), Dk = Hex(TEXT("#23272b"));
	const FLinearColor Acc = D.Col.IsEmpty() ? Pal.Accent : Hex(D.Col);
	float Front = 0.5f; // where the muzzle sits (m, before scale)
	const TCHAR* WeaponArt = TEXT("SM_BastionGunBullet");
	Front = 1.75f;
	if (K == TEXT("rocket")) { WeaponArt = TEXT("SM_BastionGunRocket"); Front = 0.98f; }
	else if (K == TEXT("shell")) { WeaponArt = TEXT("SM_BastionGunCannon"); Front = 1.83f; }
	else if (K == TEXT("rail")) { WeaponArt = TEXT("SM_BastionGunRail"); Front = 2.0f; }
	else if (K == TEXT("flame")) { WeaponArt = TEXT("SM_BastionGunFlame"); Front = 1.29f; }
	else if (K == TEXT("beam") || K == TEXT("plasma") || K == TEXT("arc")) { WeaponArt = TEXT("SM_BastionGunEnergy"); Front = 1.32f; }
	// sculpted model first (RobotGunArt.cpp, which carries its own tier II/III look); the muzzle stays at the family's Front
	float SculptedFront = Front;
	if (BuildSculptedGun(Wp, Mount, Zone, Sc, SculptedFront))
	{
		AddPivot(Mount, FVector(SculptedFront, 0, 0) * Sc, FName(*(TEXT("muzzle_") + Wp.Slot)));
		return;
	}
	if (RobotRotary::Spec(Wp).IsRotary()) { BuildRotaryWeapon(Wp, Mount, Zone, Sc); return; }
	if (Wp.Id == TEXT("twinHmg")) { BuildTwinWeapon(Wp, Mount, Zone, Sc); return; }
	if (UStaticMeshComponent* GunMesh = AddRobotMesh(WeaponArt, Mount, FVector::ZeroVector, FVector(Sc), D.bFused ? Acc : Pal.Primary, Zone))
	{
		// the gun body takes a gun skin; without one a shop gun follows the frame's paint and a fused gun keeps its own colour
		NotePaint(GunMesh, EPaintRole::GunBody, D.bFused ? 0.f : 1.f);
		if (D.FuseTier >= 2) BuildFusedLook(Wp, Mount, Zone, Sc, Front);
		AddPivot(Mount, FVector(Front + 0.05f, 0, 0) * Sc, FName(*(TEXT("muzzle_") + Wp.Slot)));
		return;
	}

	if (K == TEXT("rocket"))
	{
		const float N = D.Salvo >= 8 ? 1.3f : 1.f;
		AddBox(Mount, FVector(0.3f, 0, 0) * Sc, FVector(0.9f, 0.7f * N, 0.7f) * Sc, Gun, Zone);
		AddBox(Mount, FVector(0.76f, 0, 0) * Sc, FVector(0.04f, 0.55f * N, 0.55f) * Sc, Dk, Zone);
		Front = 0.8f;
	}
	else if (K == TEXT("shell"))
	{
		AddBox(Mount, FVector(0.2f, 0, 0) * Sc, FVector(0.8f, 0.5f, 0.5f) * Sc, Gun, Zone);
		AddCyl(Mount, FVector(0.8f, 0, 0) * Sc, 0.16f * Sc * (D.bHeavy ? 1.3f : 1.f), 0.8f * Sc, Dk, Zone);
		Front = 1.2f;
	}
	else if (K == TEXT("rail"))
	{
		AddBox(Mount, FVector(0.2f, 0, 0) * Sc, FVector(1.0f, 0.32f, 0.38f) * Sc, Gun, Zone);
		AddBox(Mount, FVector(1.1f, 0.1f, 0) * Sc, FVector(1.8f, 0.06f, 0.16f) * Sc, Dk, Zone);
		AddBox(Mount, FVector(1.1f, -0.1f, 0) * Sc, FVector(1.8f, 0.06f, 0.16f) * Sc, Dk, Zone);
		AddBox(Mount, FVector(1.1f, 0, 0) * Sc, FVector(1.6f, 0.04f, 0.04f) * Sc, Acc, Zone);
		Front = 2.0f;
	}
	else if (K == TEXT("beam") || K == TEXT("plasma"))
	{
		AddBox(Mount, FVector(0.2f, 0, 0) * Sc, FVector(0.8f, 0.36f, 0.36f) * Sc, Gun, Zone);
		AddCyl(Mount, FVector(0.75f, 0, 0) * Sc, (K == TEXT("plasma") ? 0.16f : 0.1f) * Sc, 0.5f * Sc, Dk, Zone);
		AddCyl(Mount, FVector(1.0f, 0, 0) * Sc, (K == TEXT("plasma") ? 0.2f : 0.12f) * Sc, 0.06f * Sc, Acc, Zone);
		Front = 1.05f;
	}
	else if (K == TEXT("flame"))
	{
		AddCyl(Mount, FVector(0.1f, 0, 0.12f) * Sc, 0.2f * Sc, 0.7f * Sc, Hex(TEXT("#8a3a1a")), Zone);
		AddCyl(Mount, FVector(0.6f, 0, -0.05f) * Sc, 0.07f * Sc, 0.6f * Sc, Dk, Zone);
		Front = 0.9f;
	}
	else if (K == TEXT("arc"))
	{
		AddBox(Mount, FVector(0.15f, 0, 0) * Sc, FVector(0.7f, 0.4f, 0.4f) * Sc, Gun, Zone);
		for (int32 i = 0; i < (D.Chains > 1 ? 4 : 3); ++i) AddCyl(Mount, FVector(0.55f + i * 0.14f, 0, 0) * Sc, 0.15f * Sc, 0.06f * Sc, Acc, Zone);
		Front = 1.0f;
	}
	else // bullets: MG, autocannon, scatter, rotary, needler, HMG...
	{
		const float R = FMath::Clamp(0.04f + D.Damage / 260.f, 0.05f, 0.18f) * (D.Pellets > 1 ? 1.6f : 1.f);
		const float L = FMath::Clamp(0.5f + D.Range / 90.f, 0.6f, 1.4f);
		AddBox(Mount, FVector(0.15f, 0, 0) * Sc, FVector(0.8f, 0.36f, 0.42f) * Sc, Gun, Zone);
		if (D.FireRate >= 15.f) for (int32 i = 0; i < 3; ++i) AddCyl(Mount, FVector(0.55f + L * 0.5f, 0, (i - 1) * 0.08f) * Sc, 0.035f * Sc, L * Sc, Dk, Zone);
		else AddCyl(Mount, FVector(0.55f + L * 0.5f, 0, 0) * Sc, R * Sc, L * Sc, Dk, Zone);
		Front = 0.55f + L;
	}
	if (D.bFused) AddBox(Mount, FVector(0.15f, 0, 0.23f) * Sc, FVector(0.5f, 0.38f, 0.05f) * Sc, Acc, Zone); // fused guns: coloured band
	if (D.FuseTier >= 2) BuildFusedLook(Wp, Mount, Zone, Sc, Front);
	AddPivot(Mount, FVector(Front + 0.05f, 0, 0) * Sc, FName(*(TEXT("muzzle_") + Wp.Slot)));
	if (FRobotPart* P = Parts.Find(Zone)) if (P->Meshes.Num()) P->Aim = P->Meshes[0];
}

// ------------------------------------------------------------------ queries

FVector ARobotPawn::TorsoPos() const
{
	float H = 2.f;
	if (const FChassisDef* Ch = URobotDuelDataSubsystem::D(this).Chassis.Find(Loadout.Chassis)) H = Ch->Size.H;
	return GetActorLocation() + FVector(0.f, 0.f, (-HalfHeightM + HipM + H * 0.7f) * RD_M - KneelDropCm());
}

FVector ARobotPawn::PartPos(FName Key) const
{
	const FRobotPart* P = Parts.Find(Key);
	return (P && P->Aim) ? P->Aim->GetComponentLocation() : TorsoPos();
}

int32 ARobotPawn::NearestTile(FName Key, const FVector& Pos, float RadiusCm) const
{
	int32 Best = INDEX_NONE; float Bd = RadiusCm;
	for (int32 i = 0; i < Tiles.Num(); ++i)
	{
		const FArmorTile& T = Tiles[i];
		if (!T.bAlive || T.Zone != Key || !T.Mesh) continue;
		const float D = FVector::Dist(T.Mesh->GetComponentLocation(), Pos);
		if (D < Bd) { Bd = D; Best = i; }
	}
	return Best;
}

void ARobotPawn::Mobility(float& OutSpeed, float& OutTurn) const
{
	const FRulesDef& R = Rules();
	const FRobotPart* L[2] = { Parts.Find(NLegL), Parts.Find(NLegR) };
	int32 Gone = 0;
	for (const FRobotPart* P : L) if (P && P->bDestroyed) ++Gone;
	// A robot cannot walk on one leg, drive on one track or fly level on one lift pod: losing either one
	// immobilises it. What is left can still pivot it slowly on the spot (a track turns it, a leg shuffles it,
	// a pod nudges it), and the torso still twists and every gun still fires. With both gone it can barely turn.
	if (Gone > 0)
	{
		OutSpeed = 0.f;
		const FString& Lt = Loadout.Legs;
		OutTurn = Gone == 2 ? 0.1f : Lt == TEXT("tracks") ? 0.35f : Lt == TEXT("hover") ? 0.3f : 0.22f;
		return;
	}
	float F = 1.f;
	for (const FRobotPart* P : L) if (P) F *= 1.f - (1.f - R.LegDamagedMin) * (1.f - P->Hp / P->MaxHp);
	OutSpeed = F;
	OutTurn = 1.f;
}

bool ARobotPawn::IsImmobile() const
{
	for (const FName& K : { NLegL, NLegR }) if (const FRobotPart* P = Parts.Find(K)) if (P->bDestroyed) return true;
	return false;
}

bool ARobotPawn::CanKneel() const
{
	if (!KneelPose.bCan || KneelDef.Down <= 0.f || IsOut() || IsImmobile() || DashT > 0.f || PounceT > 0.f || FRobotNet::IsOnline(this)) return false;
	const FVector L = GetActorLocation();
	return L.Z <= FRobotGround::Z(L.X, L.Y) + HalfHeightM * RD_M + 12.f; // on the ground, not in a leap
}

float ARobotPawn::KneelDropCm() const
{
	return Kneel.Holds() ? RobotLegFit::KneelAt(KneelPose, Kneel.Weight()).DropCm : 0.f;
}

float ARobotPawn::Health01() const
{
	const FRobotPart& T = Torso();
	const float C = T.Hp / T.MaxHp, Pl = PilotHp / FMath::Max(1.f, PilotMax);
	float Tl = C;
	if (Tiles.Num())
	{
		float Alive = 0.f, Max = 0.f;
		for (const FArmorTile& X : Tiles) { Alive += X.bAlive ? X.Hp : 0.f; Max += X.MaxHp; }
		Tl = Max > 0.f ? Alive / Max : C;
	}
	return C * 0.45f + Pl * 0.35f + Tl * 0.2f;
}

float ARobotPawn::Reach() const
{
	const FRobotWeapon* Best = nullptr; float Bd = -1.f;
	for (const FRobotWeapon& W : Weapons)
	{
		const FRobotPart* P = Parts.Find(W.PartKey);
		if (!P || P->bDestroyed) continue;
		const float D = W.Fit.Damage * W.Fit.Def.Pellets * W.Fit.Def.Salvo * W.Fit.Def.FireRate;
		if (D > Bd) { Bd = D; Best = &W; }
	}
	return Best ? Best->Fit.Def.Range : 0.f;
}

bool ARobotPawn::SuperReady() const
{
	const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if ((SuperId == TEXT("dash") || SuperId == TEXT("pounce")) && (IsImmobile() || Kneel.Holds())) return false; // nothing left to push off with, or on its knees
	return !SuperId.IsEmpty() && FRobotSuperClock::Ready(SuperCd, SuperCharges, SuperMaxCharges()) && SuperBusy <= 0.f && C && C->bFighting && !IsOut() && !IsShopSafe();
}

void ARobotPawn::CreditSuperAction(float Amount, bool bTaken)
{
	if (SuperId.IsEmpty() || FRobotNet::IsClient(this)) return;
	const FSuperChargeRules& R = Rules().SuperCharge;
	FRobotSuperClock::Earn(Amount, bTaken ? R.PerTaken : R.PerDealt, R.Bank, SuperCd, SuperCharges, SuperMaxCharges(), SuperCredit);
}

// ------------------------------------------------------------------ tick

bool ARobotPawn::IsShopSafe() const
{
	if (const auto* War = ARobotWar::Find(this); War && War->UsesTeamCourtyards()) return War->IsShopProtected(this);
	return bSafe;
}

void ARobotPawn::Tick(float Dt)
{
	Super::Tick(Dt);
	if (Parts.Num() == 0) return; // not initialised
	RefreshMovementPace();
	if (FRobotNet::IsClient(this)) { NetClientTick(Dt); return; } // online client: predicted or interpolated, no game logic
	const float WeaponDt = Dt;
	Dt = FMath::Min(Dt, 0.05f);
	TimeAlive += Dt;
	// kneeling (RobotKneel.h): down or up at the frame's pace; a wreck stays as it fell
	if (!IsOut()) Kneel.Step(Dt, Input.bKneel, CanKneel(), float(Vel.Size2D()), KneelDef.Down, KneelDef.Up);
	if (!IsNetRemoteHuman()) UpdateMovement(Dt); // a friend's robot moves as its inputs arrive (ServerMoves)
	else NetDropStaleInput(); // and its guns stop when they stop arriving
	if (const auto* War = ARobotWar::Find(this); War && War->UsesTeamCourtyards()) bSafe = War->IsShopProtected(this);
	TrailDustTime -= Dt;
	if (!IsOut() && Vel.Size2D() > 1.5f && TrailDustTime <= 0.f)
	{
		FRobotNetMute ClientsMakeTheirOwnDust;
		TrailDustTime = 0.65f;
		if (auto* Air = URobotAtmosphereSubsystem::Get(this))
			Air->AddCloud(ERobotAerosol::Dust, GetActorLocation() - FVector(0.f, 0.f, HalfHeightM * RD_M - 35.f), Loadout.Legs == TEXT("tracks") ? 1.2f : 0.7f, 0.15f, 3.f, FVector(0.1f, 0.f, 0.05f));
	}
	UpdateDamageJoints(Dt);
	SyncVisual(Dt); // Muzzles must use this frame's damaged joint pose.
	UpdateWeapons(WeaponDt);
	TickHeatCues(Dt); // steam, hiss and ready chirp from this frame's heat (RobotHeatCues.cpp)
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (C && C->bFighting && !IsOut())
	{
		TickSuper(Dt);
		TickPassiveModules(Dt);
	}
	TickBurns(Dt);
	SyncVisual(Dt);
	if (FRobotNet::IsOnline(this)) NetServerTick(Dt);
}

void ARobotPawn::RefreshMovementPace()
{
	const auto& Data = URobotDuelDataSubsystem::D(this);
	if (AppliedMovementPacePercent == Data.MovementPacePercent) return;
	const float Ratio = Data.MovementPacePercent / AppliedMovementPacePercent;
	Stats.Speed *= Ratio; Stats.Accel *= Ratio;
	Vel.X *= Ratio; Vel.Y *= Ratio;
	PounceV *= Ratio;
	if (PounceWant.IsSet()) PounceWant.GetValue().Value *= Ratio;
	if (SuperId == TEXT("dash")) { if (const auto* Def = Data.Supers.Find(SuperId)) SuperDef.Speed = Def->Speed; }
	if (SuperId == TEXT("pounce")) { if (const auto* Def = Data.Supers.Find(SuperId)) SuperDef.Range = Def->Range; }
	AppliedMovementPacePercent = Data.MovementPacePercent;
}

void ARobotPawn::UpdateMovement(float Dt)
{
	RefreshMovementPace(); // also the server-input and client prediction/replay paths
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FLegsDef& Lg = D.Legs.FindChecked(Loadout.Legs);
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	const bool bActive = !IsOut() && C && C->bFighting;
	float MobSpeed, MobTurn;
	Mobility(MobSpeed, MobTurn);
	const FRobotInput& I = Input;
	// on its knees, on the way down or up, or stopping to go down: the legs hold the hull, which neither walks nor turns
	const bool bLegsFree = bActive && !Kneel.Holds() && !(I.bKneel && CanKneel());
	const float Thr = bLegsFree ? FMath::Clamp(I.Throttle, -1.f, 1.f) : 0.f;
	const float Trn = bLegsFree ? FMath::Clamp(I.Turn, -1.f, 1.f) : 0.f;
	const float Str = bLegsFree ? FMath::Clamp(I.Strafe, -1.f, 1.f) : 0.f;

	HullYaw = WrapAng(HullYaw + Trn * Stats.Turn * DEG * MobTurn * FxTurn * Dt);
	const FVector Fwd(FMath::Cos(HullYaw), FMath::Sin(HullYaw), 0.f), Right(-FMath::Sin(HullYaw), FMath::Cos(HullYaw), 0.f);
	float Vf = FVector::DotProduct(Vel, Fwd), Vr = FVector::DotProduct(Vel, Right);
	const FSuperDef* Od = OdT > 0.f ? D.Supers.Find(TEXT("overdrive")) : nullptr;
	const FSuperDef* Fort = FortT > 0.f ? D.Supers.Find(TEXT("fortress")) : nullptr;
	const float Top = Stats.Speed * MobSpeed * (Od ? Od->Speed : 1.f) * (Fort ? Fort->Speed : 1.f) * (SlowT > 0.f ? SlowMult : 1.f);
	const FMovementRules& MoveRule = D.Rules.Movement; // reverse share, braking and the damaged-legs floor (DATA.rules.movement)
	const float Tf = Thr * Top * (Thr < 0.f ? MoveRule.Reverse : 1.f);
	const bool bBraking = FMath::Abs(Vf) > 0.5f && FMath::Sign(Tf - Vf) != FMath::Sign(Vf);
	const float A = Stats.Accel * FMath::Max(MoveRule.AccelFloor, MobSpeed) * (bBraking ? MoveRule.Brake : 1.f) * (IsOut() ? 0.6f : 1.f);
	Vf += FMath::Clamp(Tf - Vf, -A * Dt, A * Dt);
	if (Lg.Strafe > 0.f && Str != 0.f) Vr += FMath::Clamp(Str * Top * Lg.Strafe - Vr, -A * Dt, A * Dt);
	else Vr *= FMath::Exp(-Lg.Grip * Dt);
	const float Vz = Vel.Z;
	Vel = Fwd * Vf + Right * Vr;
	Vel.Z = Vz;
	if (MobSpeed <= 0.f) DashT = 0.f; // a leg lost mid-dash ends it (a leap already in the air still lands)
	if (DashT > 0.f)
	{
		const FSuperDef* Dash = D.Supers.Find(TEXT("dash"));
		const float K = FMath::Min(1.f, DashT / 0.25f), Sp = Dash ? Dash->Speed : 24.f;
		Vel.X = FMath::Lerp(Vel.X, DashDir.X * Sp, K);
		Vel.Y = FMath::Lerp(Vel.Y, DashDir.Y * Sp, K);
	}
	if (PounceT > 0.f) { Vel.X = PounceV.X; Vel.Y = PounceV.Y; }

	// torso twist toward the aim point, limited by twist rate and twist range
	const float Lim = Stats.TwistLimit * DEG;
	if (bActive && I.bHasAim)
	{
		const FVector P = GetActorLocation();
		const float Dx = I.Aim.X - P.X, Dy = I.Aim.Y - P.Y, Want = FMath::Atan2(Dy, Dx);
		const float Rel = FMath::Clamp(WrapAng(Want - HullYaw), -Lim, Lim);
		const float Diff = WrapAng(HullYaw + Rel - TorsoYaw), Step = Stats.TwistRate * DEG * FxTurn * Dt;
		TorsoYaw = WrapAng(TorsoYaw + FMath::Clamp(Diff, -Step, Step));
		AimYawErr = WrapAng(Want - TorsoYaw);
		const FVector Tp = TorsoPos();
		PitchWant = FMath::Clamp(FMath::Atan2(I.Aim.Z - Tp.Z, FMath::Max(100.f, FMath::Sqrt(Dx * Dx + Dy * Dy))), -0.6f, 0.5f);
	}
	const float Rel = WrapAng(TorsoYaw - HullYaw);
	if (FMath::Abs(Rel) > Lim) TorsoYaw = WrapAng(HullYaw + FMath::Clamp(Rel, -Lim, Lim));
	Pitch += FMath::Clamp(PitchWant - Pitch, -2.2f * Dt, 2.2f * Dt);

	// vertical: only leaps leave the ground (the ground is the village terrain's height, 0 on the flat maps)
	const FVector L0 = GetActorLocation();
	const float GroundZ = FRobotGround::Z(L0.X, L0.Y) + HalfHeightM * RD_M + 2.f;
	if (GetActorLocation().Z > GroundZ + 1.f || Vel.Z > 0.f) Vel.Z -= 14.f * Dt;
	else Vel.Z = 0.f;

	// move with sweep, slide along what we hit, ram other robots
	SetActorRotation(FRotator(0.f, FMath::RadiansToDegrees(HullYaw), 0.f));
	const FVector Delta = Vel * Dt * RD_M;
	FHitResult Hit;
	AddActorWorldOffset(Delta, true, &Hit);
	if (Hit.bStartPenetrating)
	{
		AddActorWorldOffset(Hit.Normal * (Hit.PenetrationDepth + 1.f), false);
	}
	else if (Hit.bBlockingHit)
	{
		FVector N = Hit.Normal; N.Z = 0.f; N.Normalize();
		if (ARobotPawn* Other = Cast<ARobotPawn>(Hit.GetActor()))
			HandleRam(Other, FMath::Abs(FVector::DotProduct(Vel - Other->Vel, N)));
		const float Into = FVector::DotProduct(Vel, N);
		if (Into < 0.f) { Vel.X -= N.X * Into; Vel.Y -= N.Y * Into; }
		FVector Rem = Delta * (1.f - Hit.Time);
		Rem -= N * FVector::DotProduct(Rem, N);
		AddActorWorldOffset(Rem, true);
	}
	FVector L = GetActorLocation();
	const float GroundZ1 = FRobotGround::Z(L.X, L.Y) + HalfHeightM * RD_M + 2.f;
	if (L.Z < GroundZ1)
	{
		L.Z = GroundZ1; SetActorLocation(L); Vel.Z = 0.f;
	}
	else if (Vel.Z <= 0.f && PounceT <= 0.f && L.Z < GroundZ1 + 30.f && FRobotGround::HasTerrain())
	{
		// walking down a slope: keep the feet on the ground instead of hopping off every crest
		L.Z = GroundZ1; SetActorLocation(L); Vel.Z = 0.f;
	}

	// shove loose crates, barrels and debris out of the way
	const float Sp2 = Vel.Size2D();
	if (Sp2 > 0.5f)
	{
		TArray<FOverlapResult> Ov;
		FCollisionObjectQueryParams Obj; Obj.AddObjectTypesToQuery(ECC_PhysicsBody);
		const float Rad = Body->GetScaledBoxExtent().Size2D() + 40.f;
		GetWorld()->OverlapMultiByObjectType(Ov, GetActorLocation(), FQuat::Identity, Obj, FCollisionShape::MakeSphere(Rad));
		for (const FOverlapResult& O : Ov)
		{
			UPrimitiveComponent* Pc = O.GetComponent();
			if (!Pc || !Pc->IsSimulatingPhysics()) continue;
			FVector Dir = Pc->GetComponentLocation() - GetActorLocation(); Dir.Z = 0.f;
			const float Dd = Dir.Size();
			if (Dd < 1.f) continue;
			Dir /= Dd;
			if (FVector::DotProduct(Dir, Vel.GetSafeNormal2D()) < -0.2f) continue;
			Pc->SetPhysicsLinearVelocity(Dir * FMath::Max(Sp2 * 1.2f, 2.f) * RD_M + FVector(0, 0, 150.f));
		}
	}
	RamCd -= Dt;
}

void ARobotPawn::HandleRam(ARobotPawn* Other, float Imp)
{
	if (FRobotNet::IsClient(this)) return; // the server decides crashes
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	const FRamRules& R = Rules().Ram;
	if (!C || !C->bFighting || RamCd > 0.f || Imp < R.MinSpeed || Other->Team == Team) return;
	RamCd = Other->RamCd = R.Cooldown;
	const float Over = Imp - R.MinSpeed;
	for (int32 k = 0; k < 2; ++k)
	{
		ARobotPawn* T = k ? Other : this;
		ARobotPawn* O = k ? this : Other;
		const float MassRatio = FMath::Clamp(O->Stats.Mass / FMath::Max(1.f, T->Stats.Mass), 0.4f, 2.5f);
		const float Dm = Over * R.DamagePerMs * MassRatio;
		C->ApplyPartDamage(T, NTorso, Dm * 0.5f, O);
		for (const FName& Lk : { NLegL, NLegR }) { const FRobotPart* P = T->Part(Lk); if (P && !P->bDestroyed) C->ApplyPartDamage(T, Lk, Dm * 0.25f, O); }
		C->HurtPilot(T, Over * R.PilotPerMs * MassRatio, O);
		C->Float(T->TorsoPos(), FString::Printf(TEXT("Crash %d"), FMath::RoundToInt(Dm)), FLinearColor(0.95f, 0.76f, 0.19f), 1.1f);
		if (T->IsPlayerControlled()) C->Shake = FMath::Max(C->Shake, 0.6f);
	}
	C->FxSparks((GetActorLocation() + Other->GetActorLocation()) * 0.5f, FLinearColor(1.f, 0.83f, 0.54f), 2.f);
}

// ------------------------------------------------------------------ weapons

bool ARobotPawn::CanFire(const FRobotWeapon& W, bool bSalvo) const
{
	const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	const FRobotPart* P = Parts.Find(W.PartKey);
	const FRobotPart* Mount=Parts.Find(FName(*W.Fit.Slot));
	return !IsOut() && !IsShopSafe() && JamT <= 0.f && !Kneel.InMotion() && W.HasShotHeatRoom() && RobotWeaponHeatBudget::CoreRoom(*this,W,bSalvo) && P && !P->bDestroyed && !P->bDetached && (!Mount || (!Mount->bDestroyed && !Mount->bDetached)) && C && C->bFighting;
}

void ARobotPawn::UpdateWeapons(float Dt)
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	const bool bActive = !IsOut() && C && C->bFighting;
	const FSuperDef* Fort = FortT > 0.f ? D.Supers.Find(TEXT("fortress")) : nullptr;
	const FSuperDef* Od = OdT > 0.f ? D.Supers.Find(TEXT("overdrive")) : nullptr;
	const ARobotAIController* Ai = Cast<ARobotAIController>(GetController());
	Heat = FMath::Max(0.f, Heat - Stats.Cooling * FxCooling * (Fort ? Fort->Cooling : 1.f) * Dt);
	RobotWeaponHeatBudget::SyncResume(*this, D.Rules.OverheatResume);
	RobotWeaponHeatBudget::ReleaseCore(*this);

	for (FRobotWeapon& W : Weapons)
	{
		W.Cd -= Dt;
		const FRobotPart* GunPart = Parts.Find(W.PartKey);
		const float HealthCooling = GunPart ? FMath::Lerp(0.35f, 1.f, FMath::Clamp(GunPart->Hp / GunPart->MaxHp, 0.f, 1.f)) : 1.f;
		const FFittedModule* Coolant = Stats.Mod(TEXT("coolant"));
		W.CoolWeapon(Dt, FxCooling * HealthCooling * (Coolant ? Coolant->S.Cooling : 1.f) * (Fort ? Fort->Cooling : 1.f));
		W.HeatFxTime -= Dt;
		if (W.HeatFraction() > 0.75f && W.Muzzle && GunPart && !GunPart->bDestroyed && W.HeatFxTime <= 0.f)
		{
			W.HeatFxTime = 0.45f;
			FRobotFx::Smoke(this, W.ShotOrigin(), 0.35f, 0.8f, 0.4f, FVector(0.f, 0.f, 0.5f));
		}
		// energy guns heat themselves: the emitter glows dull red, then orange, then white as it soaks up heat;
		// Vent only until there is enough thermal headroom for the next pulse.
		if (W.Fit.Def.IsEnergy() && W.Muzzle && GunPart && !GunPart->bDestroyed)
		{
			const float Hf = W.HeatFraction();
			const FVector Mz = W.Muzzle->GetComponentLocation();
			W.GlowFxT -= Dt;
			if (Hf > 0.15f && W.GlowFxT <= 0.f)
			{
				W.GlowFxT = 0.05f;
				const FLinearColor Glow = Hf < 0.5f ? FMath::Lerp(FLinearColor(0.5f, 0.05f, 0.01f), FLinearColor(1.f, 0.3f, 0.05f), (Hf - 0.15f) / 0.35f)
					: FMath::Lerp(FLinearColor(1.f, 0.3f, 0.05f), FLinearColor(1.f, 0.85f, 0.6f), (Hf - 0.5f) / 0.5f);
				FRobotParticle G;
				G.Pos = Mz;
				G.Size0 = G.Size1 = FVector(0.1f + 0.14f * Hf);
				G.Color0 = Glow * (1.f + 6.f * Hf * Hf); G.Color1 = G.Color0 * 0.6f;
				G.Life = 0.08f;
				if (ARobotFxHost* Fh = ARobotFxHost::Get(this)) Fh->Spawn(G);
			}
			if (Hf < 0.6f) W.bHeatWarned = false;
			else if (Hf > 0.85f && !W.bHeatWarned && !W.bThermalLocked)
			{
				W.bHeatWarned = true;
				if (C) C->Float(Mz + FVector(0, 0, 40.f), TEXT("Overheating"), FLinearColor(1.f, 0.55f, 0.2f), 0.85f);
			}
			if (W.bThermalLocked && !W.bWasLocked)
			{
				if (C) { C->Float(Mz + FVector(0, 0, 50.f), TEXT("Overheated: cooling"), FLinearColor(1.f, 0.3f, 0.25f), 1.f); C->Log(FString::Printf(TEXT("%s: %s overheated, emitter shut down to cool"), *RobotName, *W.Fit.Def.Name), TeamColor); }
				if (!FRobotHeatCue::Enabled()) // otherwise TickHeatCues vents it, on every machine
				{
					FRobotFx::Smoke(this, Mz, 0.6f, 1.6f, 0.55f, FVector(0, 0, 1.6f)); // vented hot gas (light grey)
					FRobotFx::Sparks(this, Mz, FLinearColor(1.f, 0.5f, 0.2f), 0.8f);
				}
			}
			if (W.bThermalLocked && W.HeatFxTime <= 0.f && !FRobotHeatCue::Enabled()) { W.HeatFxTime = 0.3f; FRobotFx::Smoke(this, Mz, 0.3f, 0.9f, 0.6f, FVector(0, 0, 1.f)); }
		}
		// the results screen's loss-cause line (RobotLossCause.h): a gun that locks after every shot (its store holds
		// fewer than two pulses) is firing at its cadence, not overheating
		if (W.bThermalLocked && !W.bWasLocked) { const FRobotThermalProfile Thermal = W.ThermalProfile(); if (FRobotHeatCue::ShowsLock(Thermal.Capacity, Thermal.PulseHeat)) ++Facts.Overheats; }
		W.bWasLocked = W.bThermalLocked;
		const FRobotPart* MountPart = Parts.Find(FName(*W.Fit.Slot));
		const bool bOperational = bActive && !IsShopSafe() && GunPart && !GunPart->bDestroyed && !GunPart->bDetached
			&& (!MountPart || (!MountPart->bDestroyed && !MountPart->bDetached));
		const bool bTrigger = W.Group == 'L' ? Input.bFireL : W.Group == 'R' ? Input.bFireR : Input.bFireS;
		UpdateRotaryWeapon(W, Dt, bTrigger && JamT <= 0.f && W.HasShotHeatRoom() && RobotWeaponHeatBudget::CoreRoom(*this, W), bOperational);
		if (W.Fit.Def.FuseTier >= 2) TickFusedLook(W, Dt);
		FVector AiAim; FName AiZone;
		const bool bAimReady = !Ai || (Ai->GetWeaponAim(W, AiAim, AiZone) && Ai->WeaponHeatOk(W));
		bool FiredSalvo=false;
		if (W.SalvoLeft > 0)
		{
			W.SalvoT -= Dt;
			if(!bActive || bSafe || JamT>0 || !GunPart || GunPart->bDestroyed || GunPart->bDetached)W.SalvoLeft=0;
			else if (CanFire(W,true) && bAimReady && W.SalvoT <= 0.f && W.RecoveryLeft <= 0.f) { Fire(W);FiredSalvo=true; --W.SalvoLeft; W.SalvoT = W.Fit.Def.SalvoGap; }
		}
		const FRobotRotarySpec Rotor = RobotRotary::Spec(W.Fit);
		// Exact frame divisors (24 Hz at 120 FPS) can leave positive float roundoff after subtracting the last step.
		const float CooldownTolerance = Rotor.IsRotary() ? 1.e-6f : 0.f;
		if (bActive && bTrigger && bAimReady && W.Rotary.IsReady(Rotor) && !FiredSalvo && W.SalvoLeft<=0 && W.Cd <= CooldownTolerance && W.RecoveryLeft <= 0.f && CanFire(W, false))
		{
			W.Cd = 1.f / FMath::Max(0.01f, W.Fit.Def.FireRate * (Od ? Od->Fire : 1.f) * (Rotor.IsRotary() ? W.Rotary.Speed01 : 1.f));
			if (!Od) Heat=FMath::Min(Stats.HeatCap,Heat+RobotWeaponHeatBudget::CoreCost(*this,W));
			Fire(W);
			W.SalvoLeft = W.Fit.Def.Salvo - 1;
			W.SalvoT = W.Fit.Def.SalvoGap;
			// Full, or (with the latch) too full for any gun it feeds: locked until it cools (ReleaseCore).
			if (!bOverheated && (Heat >= Stats.HeatCap || (HeatResume > 0.f && !Od && RobotWeaponHeatBudget::CoreFull(*this))))
			{
				bOverheated = true;
				++Facts.Overheats;
				C->Log(FString::Printf(TEXT("%s overheated: weapons locked"), *RobotName), TeamColor);
			}
		}
	}
}

FRobotAimTarget ARobotPawn::LockTarget() const
{
	if (ARobotPawn* A = AimTarget.Robot.Get())
	{
		if (A->IsCamoHidden()) return FRobotAimTarget(); // camo: nothing to lock on to (unless a Spotter revealed it)
		if (!A->bDead) return AimTarget;
	}
	ARobotPawn* En = Enemy.Get();
	if (!En || En->bDead || !Input.bHasAim) return FRobotAimTarget();
	FRobotAimTarget Out; float Bd = 500.f * 500.f;
	for (const TPair<FName, FRobotPart>& P : En->Parts)
	{
		if (P.Value.bDetached) continue;
		const float Dd = FVector::DistSquared(En->PartPos(P.Key), Input.Aim);
		if (Dd < Bd) { Bd = Dd; Out.Robot = En; Out.Key = P.Key; }
	}
	return Out;
}

void ARobotPawn::Fire(FRobotWeapon& W)
{
	if (!W.Muzzle) return;
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!C) return;
	const FRobotDuelData& Data = URobotDuelDataSubsystem::D(this);
	// online: this robot's shot events carry its id (its own client already drew them), and a friend's shots are lag
	// compensated: the other robots go back to where the friend saw them, rounds start half a ping further along
	TGuardValue<TWeakObjectPtr<ARobotPawn>> NetGun(FRobotNet::FireSource, TWeakObjectPtr<ARobotPawn>(this));
	FRobotNetUnmute NetShotsAreSent;
	URobotNetSubsystem* NetLag = IsNetRemoteHuman() ? URobotNetSubsystem::Get(this) : nullptr;
	float NetAhead = 0.f;
	if (NetLag)
	{
		NetLag->Rewind(this, NetViewTime);
		if (const APlayerState* PS = GetPlayerState()) NetAhead = FMath::Clamp(PS->GetPingInMilliseconds() * 0.0005f, 0.f, 0.12f);
	}
	TGuardValue<float> NetForward(FRobotNet::ForwardTime, NetAhead);
	ON_SCOPE_EXIT { if (NetLag) NetLag->Restore(); };
	const FWeaponDef& D = W.Fit.Def;
	const FVector O = W.ShotOrigin();
	const FVector TorsoFwd(FMath::Cos(TorsoYaw), FMath::Sin(TorsoYaw), 0.f);
	FVector Aim = Input.bHasAim ? Input.Aim : TorsoPos() + TorsoFwd * 4000.f;
	const ARobotAIController* Ai = Cast<ARobotAIController>(GetController());
	FName ShotZone;
	if (Ai && !Ai->GetWeaponAim(W, Aim, ShotZone, false)) return;
	const float Dist = FMath::Max(400.f, FVector::Dist2D(Aim, O));
	FVector T = Ai || FMath::Abs(AimYawErr) < 4.f * DEG ? Aim : FVector(O.X + TorsoFwd.X * Dist, O.Y + TorsoFwd.Y * Dist, Aim.Z);
	// Manually aimed guided missiles leave along the sight line. Solving their
	// unpowered ballistic arc here lofted unlocked ATGM/Tandem salvos skyward.
	// Their seeker owns subsequent steering; motor burnout still applies gravity.
	if(!Ai && !(D.Kind==TEXT("rocket") && D.bGuided))
	{
		FVector Solved;float Flight=0.f;
		const FVector Motion = Input.bPartLock ? FRobotNetInput::BoundedPartLockVelocity(Input.PartLockVelocity) : FVector::ZeroVector;
		if(ARobotAIController::SolveIntercept(O,T,Motion,D,Input.bPartLock?1.f:0.f,Solved,Flight))T=Solved;
	}
	FVector Base = (T - O).GetSafeNormal();
	// The AI's rotary servo already follows its per-weapon interception solution.
	// Fire along the real bore, including servo lag and the inherited damaged joint.
	const bool bPhysicalRotary = Ai && RobotRotary::Spec(W.Fit).IsRotary();
	if((!Ai || bPhysicalRotary) && W.Muzzle->GetAttachParent())Base=W.ShotDirection();
	// Other AI weapons retain their existing synthetic shoulder adjustment.
	if (Ai && !bPhysicalRotary)if (const FRobotPart* Arm = Parts.Find(FName(*W.Fit.Slot)))
		if (Arm->Kind == ERobotPartKind::Arm)
			Base = FRotator(Arm->JointAngle.Y, Arm->JointAngle.Z, 0.f).RotateVector(Base).GetSafeNormal();

	const FFittedModule* Guid = Stats.Mod(TEXT("guidance"));
	FRobotAimTarget Tg = (Guid || D.bGuided) && D.Speed > 0.f ? LockTarget() : FRobotAimTarget();
	if (Ai && Tg.IsSet()) { if (ShotZone.IsNone()) Tg = FRobotAimTarget(); else Tg.Key = ShotZone; }
	ARobotPawn* AimR = AimTarget.Robot.Get();
	const FSuperDef* Fort = FortT > 0.f ? Data.Supers.Find(TEXT("fortress")) : nullptr;
	// firing into or out of a smoke screen scatters the shots; a dug-in fortress aims tighter
	const URobotModulesSubsystem* Screens = URobotModulesSubsystem::Get(this);
	const bool bSmoke = Screens && (Screens->InSmoke(O) || Screens->InSmoke(Aim));
	const float SmokeK = (bSmoke ? 3.5f : 1.f) * (Fort ? Fort->Spread : 1.f) * (AimR && AimR->IsCamoHidden() ? 1.8f : 1.f);

	FRobotShot Shot;
	const float SpawnPower=ARobotWar::SpawnWeaponMultiplier(this);
	Shot.Def = D; Shot.Damage = W.Fit.Damage*SpawnPower; Shot.Pen = W.Fit.Pen; Shot.Grade = W.Fit.Grade; Shot.WeaponKey = W.PartKey; Shot.Mk = W.Fit.Level + 1;
	// Snapshot the launch bonus for delayed burn and cluster effects as well.
	Shot.Def.Cluster.Damage*=SpawnPower;Shot.Def.Burn.Dps*=SpawnPower;Shot.Def.Incend.Dps*=SpawnPower;
	W.AddShotHeat();
	FRobotPartLockTelemetry::AcceptedShot(*this, Shot);

	// homing: the guidance computer bends bullets and rockets, guided missiles steer by themselves
	float Turn = 0.f, Cone = -2.f; bool bHome = false;
	if (Tg.IsSet())
	{
		if (Guid && D.Kind != TEXT("flame")) { Turn = D.IsSplashy() ? Guid->S.RocketTurn : Guid->S.Turn; Cone = FMath::Cos(Guid->S.Cone * DEG); bHome = true; }
		else if (D.bGuided) { Turn = D.IsSplashy() ? 75.f : 0.f; Cone = FMath::Cos(65.f * DEG); bHome = true; }
	}

	for (int32 p = 0; p < FMath::Max(1, D.Pellets); ++p)
	{
		Shot.PartLockRound = p;
		const float Ang = (D.Spread * SpreadK(W) * SmokeK * DEG + ArmAimError(W) * DEG) * (D.bHold ? 0.35f : 1.f); // precision emitters keep their authored accuracy
		const FVector Dir = SpreadDir(Base, Ang);
		Tally.Shots++;
		if (D.IsHitscan()) C->Hitscan(this, Shot, O, Dir);
		else C->SpawnProjectile(this, Shot, O, Dir, bHome ? Tg.Robot.Get() : nullptr, Tg.Key, Turn, Cone);
	}
	PlayShotLook(W, O, Base);
	// recoil
	if (D.Impulse > 0.f && D.Kind != TEXT("rocket") && Stats.Mass > 0.f)
	{
		const float K = D.Impulse * 0.35f * D.Pellets / Stats.Mass;
		Vel.X -= Base.X * K; Vel.Y -= Base.Y * K;
	}
	W.LastShot = float(GetWorld()->GetTimeSeconds());
	++W.ShotSequence;
}

void ARobotPawn::PlayShotLook(const FRobotWeapon& W, const FVector& O, const FVector& Base)
{
	const FWeaponDef& D = W.Fit.Def;
	// a held beam (the Cutter) has a continuous sound of its own, fed from where its shot lands (FRobotSound::Beam)
	if (!D.bHold) FRobotSound::Fire(this, D, W.Fit.Level, O, W.Muzzle.Get());
	FRobotWeaponFx::ShotLook(this, D, O, Base); // the flash: the gun's own, or the generic one of its kind (RobotMuzzleFlash.cpp)
}

// ------------------------------------------------------------------ superpowers

void ARobotPawn::TickSuper(float Dt)
{
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (JamT > 0.f) { JamT -= Dt; if (FMath::FRand() < Dt * 6.f) C->FxSparks(TorsoPos() + FMath::VRand() * 100.f, FLinearColor(0.62f, 0.85f, 1.f), 0.6f); }
	// what other robots' powers left on this one
	if (SpotT > 0.f) SpotT -= Dt;
	if (MarkT > 0.f) { MarkT -= Dt; if (FMath::FRand() < Dt * 3.f) C->FxSparks(TorsoPos() + FVector(0.f, 0.f, 160.f), FLinearColor(1.f, 0.35f, 0.25f), 0.4f); }
	if (SlowT > 0.f) { SlowT -= Dt; if (SlowT <= 0.f) SlowMult = 1.f; }
	if (SuperId.IsEmpty()) return;
	if (CloakT > 0.f) { CloakT -= Dt; if (CloakT <= 0.f) SetCloakLook(false); }
	if (RepT > 0.f) { RepT -= Dt; RepairTick(Dt); }
	if (OdT > 0.f) OdT -= Dt;
	if (DashT > 0.f) DashT -= Dt;
	if (PounceT > 0.f) { PounceT -= Dt; if (PounceT <= 0.f) PounceLand(); }
	if (FortT > 0.f) FortT -= Dt;
	if (SuperBusy > 0.f) SuperBusy -= Dt;
	else FRobotSuperClock::Step(Dt, SuperDef.Cooldown, SuperMaxCharges(), Rules().SuperCharge.Boost, SuperCd, SuperCharges, SuperCredit);
	if (Input.bSuper)
	{
		Input.bSuper = false;
		ARobotPawn* En = Enemy.Get();
		if (SuperReady() && En && !En->bDead) UseSuper();
	}
}

void ARobotPawn::UseSuper()
{
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	ARobotPawn* En = Enemy.Get();
	const FSuperDef& D = SuperDef;
	FRobotSuperClock::Spend(D.Cooldown, SuperMaxCharges(), SuperCd, SuperCharges);
	C->Float(TorsoPos() + FVector(0, 0, 220.f), D.Name, FLinearColor(1.f, 0.88f, 0.54f), 1.3f);
	C->Log(FString::Printf(TEXT("%s: %s!"), *RobotName, *D.Name), TeamColor);
	UE_LOG(LogTemp, Display, TEXT("SUPER_USE t=%.1f team=%d robot=%s super=%s hp=%.2f"), C->Time, Team, *RobotName, *SuperId, Health01());
	const FVector P = GetActorLocation();

	if (SuperId == TEXT("hunter"))
	{
		// a launcher unfolds on the back, then one armour-piercing missile hunts the enemy
		SuperBusy = D.Deploy + 0.2f;
		TWeakObjectPtr<ARobotPawn> Self = this;
		C->Later(D.Deploy, [Self]()
		{
			ARobotPawn* R = Self.Get();
			URobotCombatSubsystem* CC = R ? URobotCombatSubsystem::Get(R) : nullptr;
			ARobotPawn* E = R ? R->Enemy.Get() : nullptr;
			if (!R || !CC || R->IsOut() || !E || E->bDead) return;
			const FSuperDef& H = R->SuperDef;
			FRobotShot S;
			S.Def.Name = H.Name; S.Def.Kind = TEXT("rocket"); S.Def.bHunter = true; S.Def.Speed = H.Speed0; S.Def.Drop = 0.f; S.Def.Range = 220.f;
			S.Def.Splash = H.Splash; S.Def.Impulse = 45.f; S.Def.Pen = H.Pen; S.Def.Damage = H.Damage; S.Def.Ric = 0.f;
			S.Damage = H.Damage*ARobotWar::SpawnWeaponMultiplier(R); S.Pen = H.Pen; S.bNoMods = true;
			const FVector O = R->TorsoPos() + FVector(0, 0, 150.f);
			const FVector Dir = ((E->TorsoPos() - O).GetSafeNormal() + FVector(0, 0, 0.5f)).GetSafeNormal();
			CC->SpawnProjectile(R, S, O, Dir, E, NTorso, H.Turn, -2.f);
			CC->FxFlash(O, FLinearColor(0.75f, 0.94f, 1.f), 3.f, 10.f);
		});
	}
	else if (SuperId == TEXT("overdrive"))
	{
		OdT = D.Time; SuperBusy = D.Time;
		Heat = FMath::Max(0.f, Heat - Stats.HeatCap * 0.3f);
	}
	else if (SuperId == TEXT("barrage") && En)
	{
		SuperBusy = D.Delay + D.Shells * D.Gap;
		const FVector Ce = En->GetActorLocation() + FVector(En->Vel.X, En->Vel.Y, 0.f) * D.Delay * 0.6f * RD_M;
		const FVector Mark(Ce.X, Ce.Y, 10.f);
		C->FxBlast(Mark, D.Spread * 0.5f, FLinearColor(1.f, 0.23f, 0.16f));
		FRobotShot S;
		S.Def.Name = D.Name; S.Def.Kind = TEXT("shell"); S.Def.Speed = 48.f; S.Def.Drop = 1.f; S.Def.Range = 400.f;
		S.Def.Splash = D.Splash; S.Def.Impulse = 50.f; S.Def.Pen = D.Pen; S.Def.Damage = D.Damage; S.Def.Ric = 0.2f;
		S.Damage = D.Damage; S.Pen = D.Pen; S.bNoMods = true;
		TWeakObjectPtr<ARobotPawn> Self = this;
		const float Spread = D.Spread;
		for (int32 k = 0; k < D.Shells; ++k)
		{
			C->Later(FMath::Max(0.05f, D.Delay - 0.9f + k * D.Gap), [Self, S, Mark, Spread]()
			{
				ARobotPawn* R = Self.Get();
				URobotCombatSubsystem* CC = R ? URobotCombatSubsystem::Get(R) : nullptr;
				if (!CC) return;
				const float A = FMath::FRandRange(0.f, 2.f * PI), Rr = FMath::Sqrt(FMath::FRand()) * Spread * RD_M;
				const FVector Tgt(Mark.X + FMath::Cos(A) * Rr, Mark.Y + FMath::Sin(A) * Rr, 0.f);
				const FVector O = Tgt + FVector(FMath::FRandRange(-400.f, 400.f), FMath::FRandRange(-400.f, 400.f), 4200.f);
				FRobotShot Fired=S;Fired.Damage*=ARobotWar::SpawnWeaponMultiplier(R);
				CC->SpawnProjectile(R, Fired, O, (Tgt - O).GetSafeNormal());
			});
		}
	}
	else if (SuperId == TEXT("dash"))
	{
		const float Sp = Vel.Size2D();
		DashDir = Sp > 1.5f ? FVector(Vel.X / Sp, Vel.Y / Sp, 0.f) : FVector(FMath::Cos(HullYaw), FMath::Sin(HullYaw), 0.f);
		if (DashWant.IsSet()) { DashDir = DashWant.GetValue().GetSafeNormal2D(); DashWant.Reset(); }
		DashT = D.Time; SuperBusy = D.Time;
		C->FxFlash(TorsoPos(), FLinearColor(1.f, 0.7f, 0.35f), 3.f, 8.f);
	}
	else if (SuperId == TEXT("fortress"))
	{
		FortT = D.Time; SuperBusy = D.Time;
		C->FxBlast(FVector(P.X, P.Y, 10.f), 2.f, FLinearColor(1.f, 0.81f, 0.35f));
	}
	else if (SuperId == TEXT("pounce"))
	{
		FVector Dir; float Rng;
		if (PounceWant.IsSet()) { Dir = PounceWant.GetValue().Key; Rng = PounceWant.GetValue().Value; PounceWant.Reset(); }
		else if (Input.bHasAim) { Dir = Input.Aim - P; Dir.Z = 0.f; Rng = FMath::Clamp(Dir.Size() / RD_M - 6.f, 6.f, D.Range); }
		else { Dir = FVector(FMath::Cos(HullYaw), FMath::Sin(HullYaw), 0.f); Rng = D.Range; }
		Dir = Dir.GetSafeNormal2D();
		const float T = 2.f * D.Vy / 14.f;
		PounceT = T; PounceV = Dir * (Rng / T); Vel.Z = D.Vy; SuperBusy = T;
	}
	else if (SuperId == TEXT("cloak"))
	{
		CloakT = D.Time; SuperBusy = D.Time;
		SetCloakLook(true);
		AimTarget = FRobotAimTarget();
		for (ARobotPawn* O : C->AllRobots()) if (O->AimTarget.Robot.Get() == this) O->AimTarget = FRobotAimTarget(); // locks break
	}
	else if (SuperId == TEXT("repair"))
	{
		RepT = D.Time; SuperBusy = D.Time;
		C->FxFlash(TorsoPos(), FLinearColor(0.62f, 1.f, 0.75f), 3.f, 9.f);
	}
	else if (SuperId == TEXT("emp"))
	{
		SuperBusy = 0.6f;
		const FVector Me = TorsoPos();
		C->FxBlast(Me, D.Radius * 0.5f, FLinearColor(0.56f, 0.83f, 1.f));
		for (ARobotPawn* O : C->AllRobots())
		{
			if (O->Team == Team || O->bDead || FVector::Dist(O->TorsoPos(), Me) > D.Radius * RD_M) continue;
			O->JamT = D.Jam;
			C->Float(O->TorsoPos() + FVector(0, 0, 240.f), TEXT("Jammed"), FLinearColor(0.62f, 0.85f, 1.f), 1.1f);
		}
		for (TActorIterator<ARobotProjectile> It(GetWorld()); It; ++It)
		{
			ARobotPawn* Own = It->ShotOwner.Get();
			if (Own && Own->Team != Team) It->ClearHoming(); // guided missiles lose their lock
		}
	}
	else if (SuperId == TEXT("spotter"))
	{
		// the sensor head sweeps: every enemy in range is shown to the whole team, the one under the aim is marked
		SuperBusy = 0.5f;
		const FVector Me = TorsoPos();
		C->FxBlast(Me + FVector(0.f, 0.f, 120.f), 2.5f, FLinearColor(1.f, 0.45f, 0.3f));
		ARobotPawn* Marked = AimTarget.Robot.Get();
		if (!Marked || Marked->IsOut() || Marked->Team == Team) Marked = En;
		for (ARobotPawn* O : C->AllRobots())
		{
			if (O == this || O->Team == Team || O->IsOut() || FVector::Dist(O->TorsoPos(), Me) > D.Range * RD_M) continue;
			O->SpotT = FMath::Max(O->SpotT, D.Time);
			if (O != Marked) C->Float(O->TorsoPos() + FVector(0.f, 0.f, 260.f), TEXT("Spotted"), FLinearColor(1.f, 0.55f, 0.4f), 1.1f);
		}
		if (Marked && !Marked->IsOut() && FVector::Dist(Marked->TorsoPos(), Me) <= D.Range * RD_M)
		{
			Marked->MarkT = FMath::Max(Marked->MarkT, D.Time);
			Marked->SpotT = FMath::Max(Marked->SpotT, D.Time);
			C->Float(Marked->TorsoPos() + FVector(0.f, 0.f, 290.f), TEXT("Marked"), FLinearColor(1.f, 0.3f, 0.22f), 1.3f);
		}
	}
	else if (SuperId == TEXT("slam"))
	{
		// the frame rears up, then stamps: a shock ring runs along the ground
		SuperBusy = D.Windup + 0.3f;
		C->FxFlash(TorsoPos(), FLinearColor(1.f, 0.7f, 0.35f), 2.f, 6.f);
		TWeakObjectPtr<ARobotPawn> Self = this;
		C->Later(FMath::Max(0.05f, D.Windup), [Self]() { if (ARobotPawn* R = Self.Get()) R->SlamLand(); });
	}
	else if (SuperId == TEXT("bulwark"))
	{
		// an energy wall springs up ahead: the enemy's shots stop on it, this side's go straight through
		SuperBusy = 0.4f;
		FActorSpawnParameters Spawn; Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (ARobotBulwark* Wall = GetWorld()->SpawnActor<ARobotBulwark>(ARobotBulwark::StaticClass(), GetActorTransform(), Spawn)) Wall->Init(this, D);
	}
	else if (SuperId == TEXT("decoy"))
	{
		// a hologram copy runs on the way the robot was going; locks on the real one break
		SuperBusy = 0.3f;
		const float Sp = Vel.Size2D();
		FVector Way = Sp > 1.5f ? FVector(Vel.X / Sp, Vel.Y / Sp, 0.f) : FVector(FMath::Cos(HullYaw), FMath::Sin(HullYaw), 0.f);
		if (DashWant.IsSet()) { Way = DashWant.GetValue().GetSafeNormal2D(); DashWant.Reset(); }
		FActorSpawnParameters Spawn; Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (ARobotDecoy* Copy = GetWorld()->SpawnActor<ARobotDecoy>(ARobotDecoy::StaticClass(), GetActorTransform(), Spawn)) Copy->Init(this, D, Way, Stats.Speed);
		for (ARobotPawn* O : C->AllRobots()) if (O->Team != Team && O->AimTarget.Robot.Get() == this) O->AimTarget = FRobotAimTarget();
		for (TActorIterator<ARobotProjectile> It(GetWorld()); It; ++It) if (It->HomingOn() == this) It->ClearHoming();
		C->FxFlash(TorsoPos(), FLinearColor(0.56f, 0.83f, 1.f), 2.5f, 6.f);
	}
}

void ARobotPawn::SlamLand()
{
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!C || IsOut() || !C->bFighting) return;
	const FSuperDef& D = SuperDef;
	const FVector P = GetActorLocation();
	const FVector Ground(P.X, P.Y, P.Z - HalfHeightM * RD_M + 20.f);
	C->Shake = FMath::Max(C->Shake, 0.6f);
	C->FxBlast(Ground, D.Radius * 0.45f, FLinearColor(0.62f, 0.52f, 0.4f));
	for (ARobotPawn* T : C->AllRobots())
	{
		if (T == this || T->IsOut() || T->Team == Team || T->bSafe) continue;
		const FVector Tp = T->GetActorLocation();
		const float Dx = (Tp.X - P.X) / RD_M, Dy = (Tp.Y - P.Y) / RD_M, Dd = FMath::Sqrt(Dx * Dx + Dy * Dy);
		if (Dd > D.Radius || FMath::Abs(Tp.Z - P.Z) / RD_M > 4.f) continue; // on a ledge or in the air: the ring passes under it
		// the legs take the shock
		for (const FName& Leg : { NLegL, NLegR })
		{
			const FRobotPart* LegPart = T->Part(Leg);
			if (!LegPart || !LegPart->IsAlive()) continue;
			const FVector Lp = T->PartPos(Leg);
			FArmorResult Out;
			C->DamagePart(T, Leg, D.Damage * 0.5f, D.Pen, -1.f, this, &Lp, false, Out);
		}
		if (T->IsOut()) continue;
		// plates on the side facing the stamp crack
		const FVector2D Away = FVector2D(Dx, Dy).GetSafeNormal();
		for (int32 i = 0; i < T->Tiles.Num(); ++i)
		{
			if (!T->Tiles[i].bAlive || !T->Tiles[i].Mesh) continue;
			const FVector2D Off(T->Tiles[i].Mesh->GetComponentLocation() - Tp);
			if (FVector2D::DotProduct(Off.GetSafeNormal(), Away) > -0.2f) continue;
			const float CrackHp = T->Tiles[i].MaxHp * D.Crack;
			C->DamageTileRaw(T, i, CrackHp, this, 0.f, true);
		}
		if (T->IsOut()) continue;
		// thrown back, aim knocked off, legs dragging for a moment
		const float Push = D.Shove * (1.f - Dd / D.Radius * 0.5f) / FMath::Max(Dd, 0.5f);
		T->Vel.X += Dx * Push; T->Vel.Y += Dy * Push;
		T->TorsoYaw = WrapAng(T->TorsoYaw + FMath::FRandRange(-0.6f, 0.6f));
		T->AimTarget = FRobotAimTarget();
		T->SlowT = FMath::Max(T->SlowT, D.SlowTime); T->SlowMult = D.Slow;
		C->Float(T->TorsoPos() + FVector(0.f, 0.f, 240.f), TEXT("Staggered"), FLinearColor(1.f, 0.88f, 0.54f), 1.1f);
	}
}

void ARobotPawn::PounceLand()
{
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	const FSuperDef* D = URobotDuelDataSubsystem::D(this).Supers.Find(TEXT("pounce"));
	if (!C || !D) return;
	C->Shake = FMath::Max(C->Shake, 0.45f);
	const FVector P = GetActorLocation();
	C->FxBlast(FVector(P.X, P.Y, 20.f), 1.8f, FLinearColor(0.55f, 0.5f, 0.42f));
	if (bDead) return;
	for (ARobotPawn* T : C->AllRobots())
	{
		if (T == this || T->bDead || T->Team == Team) continue;
		const float Dx = (T->GetActorLocation().X - P.X) / RD_M, Dy = (T->GetActorLocation().Y - P.Y) / RD_M, Dd = FMath::Sqrt(Dx * Dx + Dy * Dy);
		if (Dd > D->Radius) continue;
		const float K = D->Shove * (1.f - Dd / D->Radius * 0.5f) / FMath::Max(Dd, 0.5f);
		T->Vel.X += Dx * K; T->Vel.Y += Dy * K;
		T->TorsoYaw = WrapAng(T->TorsoYaw + FMath::FRandRange(-0.6f, 0.6f));
		T->AimTarget = FRobotAimTarget();
		C->Float(T->TorsoPos() + FVector(0, 0, 240.f), TEXT("Staggered"), FLinearColor(1.f, 0.88f, 0.54f), 1.1f);
	}
}

void ARobotPawn::RepairTick(float Dt)
{
	if (bDead || IsOut()) return;
	const FSuperDef& D = SuperDef;
	const float F = Dt / FMath::Max(0.1f, D.Time);
	TArray<FName> Keys; Parts.GetKeys(Keys);
	for (const FName& K : Keys)
	{
		FRobotPart& P = Parts[K];
		if (P.bDetached || P.bDestroyed) continue;
		if (P.Hp < P.MaxHp) { P.Hp = FMath::Min(P.MaxHp, P.Hp + P.MaxHp * D.Part * F); TintPart(K); }
	}
	for (int32 i = 0; i < Tiles.Num(); ++i)
		if (Tiles[i].bAlive && Tiles[i].Hp < Tiles[i].MaxHp) { Tiles[i].Hp = FMath::Min(Tiles[i].MaxHp, Tiles[i].Hp + Tiles[i].MaxHp * D.Tile * F); SetTileStage(i); }
	if (PilotHp < PilotMax) PilotHp = FMath::Min(PilotMax, PilotHp + D.Pilot * F);
	for (FRobotBurn& B : Burns) B.T = FMath::Min(B.T, 0.01f);
	if (FMath::FRand() < Dt * 10.f)
		if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this)) C->FxSparks(PartPos(Keys[FMath::RandRange(0, Keys.Num() - 1)]), FLinearColor(0.42f, 1.f, 0.6f), 0.8f);
}

void ARobotPawn::TickPassiveModules(float Dt)
{
	// Active modules (drones, shield, smoke, point defence, kamikaze) run in URobotModuleComponent (RobotModules.cpp).
}

// ------------------------------------------------------------------ fire

namespace
{
	/** Soot dulls and blackens paint; at full soot only a trace of the colour is left. */
	FLinearColor Sooted(const FLinearColor& C, float Soot)
	{
		return FMath::Lerp(C, FLinearColor(0.035f, 0.033f, 0.03f), 0.78f * FMath::Clamp(Soot, 0.f, 1.f));
	}
}

void ARobotPawn::AddSoot(FName Key, int32 Tile, float Dt)
{
	// about six seconds of open flame blacken a plate completely; repaint only on a visible step
	const float Step = FMath::Max(0.f, Dt) / 6.f;
	if (Tiles.IsValidIndex(Tile))
	{
		FArmorTile& T = Tiles[Tile];
		const float Was = T.Soot;
		T.Soot = FMath::Min(1.f, Was + Step);
		if (FMath::FloorToInt(Was * 10.f) != FMath::FloorToInt(T.Soot * 10.f) && T.bAlive && T.Mesh && !bCloakLook)
		{
			FLinearColor C = Sooted(T.Base * (1.f - T.Stage * 0.16f), T.Soot); C.A = 1.f;
			SetMeshColor(T.Mesh, C);
		}
		return;
	}
	float& S = Soot.FindOrAdd(Key);
	const float Was = S;
	S = FMath::Min(1.f, Was + Step);
	if (FMath::FloorToInt(Was * 10.f) != FMath::FloorToInt(S * 10.f)) TintPart(Key);
}

void ARobotPawn::TickBurns(float Dt)
{
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	if (!C) return;
	// a robot on fire walking through the trees can set them alight (the server decides)
	if (Burns.Num() && !bDead && FMath::FRand() < Dt * 2.f) FRobotGround::Heat(TorsoPos(), 3.f, 0.05f);
	const FRulesDef& R = Rules();
	for (int32 i = Burns.Num() - 1; i >= 0; --i)
	{
		if (!Burns.IsValidIndex(i)) continue;
		FRobotBurn& B = Burns[i];
		B.T -= Dt;
		const FRobotPart* Part = Parts.Find(B.Key);
		if (B.T <= 0.f || !Part || !Part->IsAlive() || bDead)
		{
			const FName K = B.Key;
			Burns.RemoveAt(i);
			TintPart(K);
			continue;
		}
		if (B.Tile != INDEX_NONE && !Tiles[B.Tile].bAlive) B.Tile = INDEX_NONE;
		AddSoot(B.Key, B.Tile, Dt);
		// flames licking off the burning plate or part (online clients draw these themselves)
		if (FMath::FRand() < Dt * 14.f)
			if (FRobotNetMute Local; true) FRobotFx::BurningPart(this,B.Key,B.Tile);
		if (!C->bFighting) continue;
		const float Raw = B.Dps * Dt;
		const int32 Tile = B.Tile;
		const FName Key = B.Key;
		ARobotPawn* Src = B.Src.Get();
		const float Dealt = Tile != INDEX_NONE ? C->DamageTileRaw(this, Tile, Raw, Src)
			: C->ApplyPartDamage(this, Key, URobotDuelDataSubsystem::ResolveArmor(R, Raw, 0.f, Part->Armor * R.BurnArmorFactor, -1.f).Dmg, Src);
		if (Src && Src != this) Src->Tally.Dmg += Dealt;
		URobotCombatSubsystem::CreditSupers(this, Src, Dealt, Key);
		if (bDead || !Burns.IsValidIndex(i)) break; // the fire finished us: burns were cleared
		FRobotBurn& B2 = Burns[i];
		B2.Acc += Dealt; B2.Ft -= Dt;
		if (B2.Ft <= 0.f)
		{
			B2.Ft = 0.7f;
			const FVector Pos = Tile != INDEX_NONE && Tiles[Tile].Mesh ? Tiles[Tile].Mesh->GetComponentLocation() : PartPos(Key);
			if (B2.Acc >= 0.5f) C->Float(Pos, FString::Printf(TEXT("%d"), FMath::RoundToInt(B2.Acc)), FLinearColor(1.f, 0.6f, 0.23f), 0.8f);
			B2.Acc = 0.f;
			C->FxSparks(Pos, FLinearColor(1.f, 0.45f, 0.1f), 1.4f);
		}
	}
	// smoke: a wreck smoulders, wrecked parts trail thin smoke (online clients draw these themselves)
	FRobotNetMute LocalSmoke;
	if (bDead)
	{
		if (FMath::FRand() < Dt * 7.f) FRobotFx::Smoke(this, TorsoPos() + FMath::VRand() * 60.f, 2.2f, 3.2f, 0.07f, FVector(0, 0, 2.2f));
		if (FMath::FRand() < Dt * 3.f) FRobotFx::BurningPart(this,TEXT("torso"),INDEX_NONE,1.3f);
	}
	else
	{
		for (const TPair<FName, FRobotPart>& KV : Parts)
			if (KV.Value.bDestroyed && !KV.Value.bDetached && FMath::FRand() < Dt * 2.5f)
				FRobotFx::Smoke(this, PartPos(KV.Key), 1.1f, 1.8f, 0.1f, FVector(0, 0, 1.6f));
	}
}

// ------------------------------------------------------------------ visuals

void ARobotPawn::TintPart(FName Key)
{
	const FRobotPart* P = Parts.Find(Key);
	if (!P || bCloakLook) return;
	if (P->Kind == ERobotPartKind::Arm && !P->bDetached && P->Hp / P->MaxHp < 0.42f && !P->bShellOpen)
	{
		if (UStaticMesh* Broken = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/RobotArt/Damage/SM_BastionArmExposed.SM_BastionArmExposed")))
			for (UStaticMeshComponent* M : P->Meshes)
				if (M && M->GetStaticMesh() && M->GetStaticMesh()->GetName() == TEXT("SM_BastionArm"))
				{ SwapDamageMesh(M, Broken); Parts.FindChecked(Key).bShellOpen = true; break; }
	}
	const float F = P->bDestroyed ? 0.f : P->Hp / P->MaxHp;
	bool bBurning = false;
	for (const FRobotBurn& B : Burns) if (B.Key == Key) { bBurning = true; break; }
	for (UStaticMeshComponent* M : P->Meshes)
	{
		if (!M) continue;
		const FLinearColor* Base = BaseColors.Find(M);
		if (!Base) continue;
		if (CockpitGlass.Contains(M) && (P->bDestroyed || bKO)) { SetMeshColor(M, FLinearColor(0.02f, 0.02f, 0.02f)); continue; }
		FLinearColor C = *Base * (bDead ? 0.18f : 0.35f + 0.65f * F);
		// what has burnt is black with soot; while the flames are on it the metal also shows their glow
		if (const float* Black = Soot.Find(Key)) C = Sooted(C, *Black);
		if (bBurning) C = FMath::Lerp(C, FLinearColor(1.f, 0.42f, 0.1f), 0.22f);
		C.A = 1.f;
		SetMeshColor(M, C);
	}
}

void ARobotPawn::SetTileStage(int32 Idx)
{
	if (!Tiles.IsValidIndex(Idx)) return;
	FArmorTile& T = Tiles[Idx];
	if (!T.bAlive) return;
	if (T.CoreArmor)
	{
		// Repairs restore actual protection only once the surviving panel has been
		// fully repaired. An ordinary zero-damage hit must never refill a cavity.
		if (T.Hp>T.CoreObservedHp+UE_SMALL_NUMBER && T.Hp>=T.MaxHp-UE_SMALL_NUMBER) T.CoreArmor->ResetArmor();
		T.CoreObservedHp=T.Hp;
		const auto& Cr=Rules().TileCrack;const float F=T.Hp/FMath::Max(1.f,T.MaxHp);
		T.Stage=(Cr.Num()<2 || F>Cr[0])?0:F>Cr[1]?1:2;
		if (!bCloakLook) { FLinearColor C=Sooted(T.Base*(1.f-T.Stage*.16f),T.Soot);C.A=1.f;SetMeshColor(T.Mesh,C); }
		return;
	}
	const TArray<float>& Cr = Rules().TileCrack;
	const float R = T.Hp / T.MaxHp;
	const int32 S = (Cr.Num() < 2 || R > Cr[0]) ? 0 : R > Cr[1] ? 1 : 2;
	if (S == T.Stage) return;
	if (!T.bHasRestTransform && T.Mesh) { T.RestTransform = T.Mesh->GetRelativeTransform(); T.bHasRestTransform = true; }
	T.Stage = S;
	if (T.Mesh && T.Mesh->ComponentHasTag(TEXT("BastionArt")))
	{
		const TCHAR* Asset = S == 0 ? TEXT("SM_BastionPlate") : S == 1 ? TEXT("SM_BastionPlateBent") : TEXT("SM_BastionPlateTorn");
		const FString Path = FString::Printf(TEXT("/Game/RobotArt/%s/%s.%s"), S == 0 ? TEXT("Meshes") : TEXT("Damage"), Asset, Asset);
		if (UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *Path)) SwapDamageMesh(T.Mesh, Mesh);
		// Bent fasteners let the plate peel away; preserve its authored orientation on every face.
		FTransform Bent = T.RestTransform;
		Bent.ConcatenateRotation(FRotator(0.f, S * 2.5f, S * 4.f).Quaternion());
		T.Mesh->SetRelativeTransform(Bent);
	}
	if (!bCloakLook) { FLinearColor C = Sooted(T.Base * (1.f - S * 0.16f), T.Soot); C.A = 1.f; SetMeshColor(T.Mesh, C); }
}

static void SpawnDebrisFrom(ARobotPawn* Robot, UStaticMeshComponent* Src, const FVector& Out, float Power, const FRobotPart* Part, bool bPlate)
{
	UWorld* W = Robot ? Robot->GetWorld() : nullptr;
	if (!W || !Src || !Src->IsVisible() || !Src->GetStaticMesh()) return;
	// Bound expensive rigid bodies across long matches.
	TArray<AActor*> Old;
	for (TActorIterator<AActor> It(W); It; ++It) if (It->ActorHasTag(TEXT("RobotDamageDebris"))) Old.Add(*It);
	if (Old.Num() >= 64) Old[0]->Destroy();
	FActorSpawnParameters P;
	P.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AActor* A = W->SpawnActor<AActor>(AActor::StaticClass(), Src->GetComponentTransform(), P);
	if (!A) return;
	A->Tags.Add(TEXT("RobotDamageDebris"));
	UStaticMeshComponent* M = NewObject<UStaticMeshComponent>(A);
	M->SetStaticMesh(Src->GetStaticMesh());
	for (int32 Slot = 0; Slot < Src->GetNumMaterials(); ++Slot)
	{
		UMaterialInterface* SourceMaterial = Src->GetMaterial(Slot);
		if (!SourceMaterial) continue;
		UMaterialInstanceDynamic* DebrisMaterial = UMaterialInstanceDynamic::Create(SourceMaterial->GetMaterial(), A);
		DebrisMaterial->CopyMaterialUniformParameters(SourceMaterial);
		DebrisMaterial->SetScalarParameterValue(TEXT("Damage"), 0.85f);
		M->SetMaterial(Slot, DebrisMaterial);
	}
	A->SetRootComponent(M);
	M->SetWorldTransform(Src->GetComponentTransform());
	M->SetMobility(EComponentMobility::Movable);
	M->SetCollisionProfileName(UCollisionProfile::PhysicsActor_ProfileName);
	M->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
	M->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
	M->RegisterComponent();
	const FVector Extent = M->Bounds.BoxExtent * 2.f / RD_M;
	const float Area = FMath::Max3(Extent.X * Extent.Y, Extent.X * Extent.Z, Extent.Y * Extent.Z);
	const float MassKg = bPlate ? FMath::Clamp(Area * 26.f, 3.f, 65.f) : FMath::Clamp(Robot->Stats.Mass * 1000.f * 0.015f, 20.f, 450.f);
	M->SetMassOverrideInKg(NAME_None, MassKg);
	M->SetLinearDamping(0.12f); M->SetAngularDamping(0.7f);
	M->BodyInstance.bUseCCD = true;
	M->SetSimulatePhysics(true);
	M->SetPhysicsLinearVelocity(Robot->Vel * RD_M);
	const bool bRecent = Part && W->GetTimeSeconds() - Part->ImpactTime < 0.3f;
	const FVector ForceDir = bRecent ? Part->ImpactDir : Out;
	const float Momentum = bRecent ? Part->ImpactImpulse * 1000.f * 0.3f : MassKg * 1.5f;
	const FVector Impulse = (ForceDir * FMath::Min(Momentum, MassKg * 9.f) + Out * MassKg * 0.8f) * Power * RD_M;
	const FVector Point = bRecent ? Part->ImpactPoint : M->GetCenterOfMass();
	M->AddImpulseAtLocation(Impulse, Point);
	// Marks stay on the plate when it breaks free.
	TArray<USceneComponent*> Children; Src->GetChildrenComponents(false, Children);
	for (USceneComponent* C : Children) if (UDecalComponent* Decal = Cast<UDecalComponent>(C))
	{ Decal->Rename(nullptr, A); Decal->AttachToComponent(M, FAttachmentTransformRules::KeepWorldTransform); }
	A->SetLifeSpan(18.f);
}

void ARobotPawn::BreakTile(int32 Idx)
{
	if (!Tiles.IsValidIndex(Idx) || !Tiles[Idx].bAlive) return;
	FArmorTile& T = Tiles[Idx];
	T.bAlive = false;
	if (T.CoreArmor) T.CoreArmor->DeactivateArmor();
	if (T.Mesh)
	{
		FVector Out = T.Mesh->GetComponentLocation() - TorsoPos(); Out.Z = 0.f; Out.Normalize();
		SpawnDebrisFrom(this, T.Mesh, Out, 0.6f, Parts.Find(T.Zone), true);
		T.Mesh->SetVisibility(false);
		T.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
}

void ARobotPawn::DetachPart(FName Key, float Power)
{
	FRobotPart* P = Parts.Find(Key);
	if (!P || P->bDetached) return;
	for (FRobotWeapon& W : Weapons) if (W.PartKey == Key || FName(*W.Fit.Slot) == Key)
	{
		W.Rotary.Speed01 = 0.f; W.Rotary.bDrive = false;
		FRobotSound::StopRotary(W.Muzzle.Get());
	}
	if (P->Kind == ERobotPartKind::Arm && SpawnBrokenArm(Key, Power)) return;
	P->bDetached = true;
	const FVector C = TorsoPos();
	int32 N = 0;
	for (UStaticMeshComponent* M : P->Meshes)
	{
		if (!M) continue;
		FVector Out = M->GetComponentLocation() - C; Out.Z = 0.f; Out.Normalize();
		if (N++ < 8) SpawnDebrisFrom(this, M, Out, Power, P, false);
		M->SetVisibility(false);
		M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	}
	for (FArmorTile& T : Tiles)
	{
		if (T.Zone != Key || !T.bAlive) continue;
		T.bAlive = false;
		if (T.CoreArmor) T.CoreArmor->DeactivateArmor();
		if (T.Mesh) { T.Mesh->SetVisibility(false); T.Mesh->SetCollisionEnabled(ECollisionEnabled::NoCollision); }
	}
}

void ARobotPawn::OnCockpitBroken()
{
	for (UStaticMeshComponent* G : CockpitGlass) SetMeshColor(G, FLinearColor(0.02f, 0.02f, 0.02f));
}

void ARobotPawn::OnDestroyed()
{
	StopWeaponMotion();
	if (CloakT > 0.f) { CloakT = 0.f; SetCloakLook(false); }
	OnCockpitBroken();
	TArray<FName> Keys; Parts.GetKeys(Keys);
	for (const FName& K : Keys) TintPart(K);
	for (FArmorTile& T : Tiles) if (T.bAlive && T.Mesh) { FLinearColor C = T.Base * 0.2f; C.A = 1.f; SetMeshColor(T.Mesh, C); }
	Input = FRobotInput();
}

void ARobotPawn::SetCloakLook(bool bOn)
{
	// Placeholder camo: everything goes a flat dark grey and stops casting shadows.
	// With real art, swap to a translucent / refraction material instance here.
	bCloakLook = bOn;
	for (FArmorTile& T : Tiles) if (T.CoreArmor) { T.CoreArmor->SetCastShadow(!bOn);if (bOn) T.CoreArmor->SetArmorTint(FLinearColor(.12f,.14f,.16f)); }
	TArray<UStaticMeshComponent*> All;
	GetComponents<UStaticMeshComponent>(All);
	for (UStaticMeshComponent* M : All)
	{
		if (M->ComponentHasTag(TEXT("RobotFx"))) continue; // the shield bubble keeps its own look
		M->SetCastShadow(!bOn);
		if (bOn) SetMeshColor(M, FLinearColor(0.12f, 0.14f, 0.16f));
	}
	if (!bOn)
	{
		TArray<FName> Keys; Parts.GetKeys(Keys);
		for (const FName& K : Keys) TintPart(K);
		for (int32 i = 0; i < Tiles.Num(); ++i) { FArmorTile& T = Tiles[i]; if (T.Mesh) { FLinearColor C = Sooted(T.Base * (1.f - T.Stage * 0.16f), T.Soot); C.A = 1.f; SetMeshColor(T.Mesh, C); } }
	}
}

void ARobotPawn::RefreshTint()
{
	if (bCloakLook) return; // the cloak ends by redrawing everything from the base colours
	TArray<FName> Keys; Parts.GetKeys(Keys);
	for (const FName& K : Keys) TintPart(K);
	for (FArmorTile& T : Tiles)
	{
		if (!T.Mesh || !T.bAlive) continue;
		FLinearColor C = bDead ? T.Base * 0.2f : Sooted(T.Base * (1.f - T.Stage * 0.16f), T.Soot);
		C.A = 1.f;
		SetMeshColor(T.Mesh, C);
	}
}

namespace
{
	/** The map under a robot's feet, as the walk asks about it. */
	struct FRobotFootGround : FRobotGaitGround
	{
		const ARobotPawn& Robot;
		explicit FRobotFootGround(const ARobotPawn& In) : Robot(In) {}
		// robots stand 2 cm over the ground's height (ARobotPawn::Place), and so do their feet
		virtual float Height(const FVector2D& At) const override { return FRobotGround::Z(At.X, At.Y) + 2.f; }
		virtual ERobotFooting Footing(const FVector2D& At) const override { return FRobotTread::FootingAt(Robot, FVector(At.X, At.Y, Height(At))); }
	};

	/** Which way the ground faces under P (flat maps: up). */
	FVector GroundUp(const FVector2D& P)
	{
		if (!FRobotGround::HasTerrain()) return FVector::UpVector;
		const float E = 40.f;
		return FVector(FRobotGround::Z(P.X - E, P.Y) - FRobotGround::Z(P.X + E, P.Y), FRobotGround::Z(P.X, P.Y - E) - FRobotGround::Z(P.X, P.Y + E), 2.f * E).GetSafeNormal();
	}
}

void ARobotPawn::UpdateGait(float Dt)
{
	TObjectPtr<USceneComponent>* Legs[2] = { Mounts.Find(TEXT("leg_0")), Mounts.Find(TEXT("leg_1")) };
	if (!Legs[0] || !Legs[1] || !*Legs[0] || !*Legs[1] || !Visual) return;
	// SyncVisual poses the robot twice a frame. The walk advances on the first pass only; the second poses the legs
	// again from the same feet (the hull may have been moved in between).
	if (GaitFrame == GFrameCounter) Dt = 0.f;
	else
	{
		GaitFrame = GFrameCounter;
		const FVector Feet[2] = { (*Legs[0])->GetComponentLocation(), (*Legs[1])->GetComponentLocation() };
		FRobotTread::Drive(*this, Dt, Feet); // reactor hum, track and pod noise, ruts
	}
	if (LegRigs.Num() == 0) return; // tracks and hover pods do not step
	const float HipCm = HipM * RD_M;
	if (!bGaitInit)
	{
		// walkers and striders stand on a sole a metre long, set a little ahead of the ankle; a cat on short pads
		const bool bPads = Loadout.Legs == TEXT("paws");
		Gait.Setup(HipCm, bPads ? 45.f : 65.f, bPads ? 15.f : 35.f, FMath::Lerp(0.8f, 1.25f, FRobotTreadMix::MassK(Stats.Mass)) * (bPads ? 0.6f : 1.f));
		for (const FLegRig& R : LegRigs) Gait.AddFoot(FVector2D(R.Rest.X, R.Rest.Y), R.Group);
		bGaitInit = true;
	}

	// ---- walk: over the ground the model is drawn on (online, the model is eased over to the body after a correction)
	const FTransform Frame = Visual->GetComponentTransform();
	const FVector La = GetActorLocation();
	const FRobotPart* L0 = Parts.Find(NLegL);
	const FRobotPart* L1 = Parts.Find(NLegR);
	FRobotGait::FInput In;
	In.Hull = Frame.GetLocation() + GaitShift;
	In.Yaw = FMath::DegreesToRadians(Frame.Rotator().Yaw);
	In.Dt = Dt;
	// in the air (leap, pounce), a wreck, or both legs shot away: the legs hang under the hips and go where the hull goes
	In.bHang = La.Z > FRobotGround::Z(La.X, La.Y) + HalfHeightM * RD_M + 12.f || PounceT > 0.f || IsOut() || (L0 && L1 && L0->bDestroyed && L1->bDestroyed);
	const FRobotFootGround Ground(*this);
	Gait.Update(In, Ground);
	GaitPhase = Gait.Phase;
	GaitWeight = Gait.Weight;

	// ---- what the feet did: a footfall, an actuator taking a leg forward, the print a foot leaves behind it
	bool bLanded[2] = { false, false }, bLifted[2] = { false, false };
	const bool bPads = Loadout.Legs == TEXT("paws");
	for (int32 E = 0; E < Gait.NumEvents; ++E)
	{
		const FRobotGaitEvent& Ev = Gait.Events[E];
		const int32 G = Gait.Feet[Ev.Foot].Group;
		const FVector At(Ev.Pos.X, Ev.Pos.Y, Ev.Z);
		if (Ev.Kind == FRobotGaitEvent::Land)
		{
			// the feet of a pair come down as one: one sound for both
			if (Ev.bStride && !bLanded[G]) FRobotTread::Footfall(*this, At, FMath::Max(Gait.StepsPerSec, 1.f), FMath::Lerp(0.6f, 1.f, Gait.Weight));
			bLanded[G] = true;
			FRobotTread::Skid(*this, Ev);
		}
		else
		{
			if (Ev.bStride && !bLifted[G]) FRobotTread::Swing(*this, At, Gait.SwingSec);
			bLifted[G] = true;
			FRobotTread::Print(*this, Ev, bPads);
		}
	}

	// ---- pose: each leg from its foot up to its hip, the knee folded as far as the top of the thigh must come down to
	// stay on the hip, the sole flat on the ground; the body rides on the legs. Kneeling (RobotLegFit::Kneel) brings the
	// hips down, and each foot steps back from where it stands and rolls onto its toe, heel up.
	const RobotLegFit::FKneelStep KneelNow = RobotLegFit::KneelAt(KneelPose, Kneel.Weight());
	const FVector HullAhead = Frame.GetRotation().GetForwardVector().GetSafeNormal2D();
	for (int32 I = 0; I < LegRigs.Num() && I < Gait.NumFeet; ++I)
	{
		const FLegRig& Rig = LegRigs[I];
		USceneComponent* Leg = Rig.Leg.Get();
		USceneComponent* Thigh = Rig.Thigh.Get();
		USceneComponent* Sole = Rig.Sole.Get();
		if (!Leg || !Leg->GetAttachParent()) continue;
		const FRobotGaitFoot& F = Gait.Feet[I];
		const FVector Foot = FVector(F.Pos.X, F.Pos.Y, F.Z) - GaitShift - HullAhead * KneelNow.BackCm + FVector(0.f, 0.f, KneelNow.AnkleUpCm);
		const FVector Hip = Frame.TransformPosition(Rig.Rest + FVector(0.f, 0.f, Gait.BodyCm - KneelNow.DropCm));
		const FTransform Parent = Leg->GetAttachParent()->GetComponentTransform();
		// the sole keeps the heading it was put down with and lies on the ground (on its slope, where there is one).
		// RobotLegFit::Pose is shared with RobotLegFitTest, which checks every such pose for plates cutting into the
		// foot or into each other across the knee, and for the top of the leg leaving its hip.
		const FQuat Flat = FQuat(FRotator(FMath::RadiansToDegrees(F.Pitch), FMath::RadiansToDegrees(F.Yaw), 0.f));
		const FQuat OnGround = FQuat::FindBetweenNormals(FVector::UpVector, GroundUp(F.Pos)) * Flat * FQuat(FRotator(-KneelNow.ToeDownDeg, 0.f, 0.f));
		const RobotLegFit::FPose P = RobotLegFit::Pose(Parent.InverseTransformVector(Hip - Foot), HipCm, Rig.Knee, Parent.GetRotation(), OnGround);
		Leg->SetRelativeLocationAndRotation(Parent.InverseTransformPosition(Foot), P.Shin);
		if (Thigh) Thigh->SetRelativeRotation(P.Thigh);
		if (Sole) Sole->SetRelativeRotation(P.Sole);
		// actuators across the knee: the top end rides round the knee with the thigh, the rod stretches to the shin
		const FVector KneeCm(0.f, 0.f, Rig.Knee.AtM * RD_M);
		for (const FLegRod& R : Rig.Rods)
		{
			const FVector Top = KneeCm + P.Thigh.RotateVector(R.Top - KneeCm);
			const FVector Dir = (R.Low - Top).GetSafeNormal(UE_SMALL_NUMBER, -FVector::UpVector);
			const FQuat Turn = FRotationMatrix::MakeFromZ(Dir).ToQuat();
			if (USceneComponent* Rod = R.Rod.Get())
			{
				Rod->SetRelativeLocationAndRotation((Top + R.Low) * 0.5f, Turn);
				FVector Scale = Rod->GetRelativeScale3D();
				Scale.Z = float(FVector::Dist(Top, R.Low)) / RD_M;
				Rod->SetRelativeScale3D(Scale);
			}
			if (USceneComponent* Sleeve = R.Sleeve.Get()) Sleeve->SetRelativeLocationAndRotation(Top + Dir * R.SleeveAtCm, Turn);
		}
	}
	if (TorsoPivot) TorsoPivot->SetRelativeLocation(FVector(0.f, 0.f, Gait.BodyCm - KneelNow.DropCm));
}

void ARobotPawn::SyncVisual(float Dt)
{
	TickHullDetails(Dt);
	if (TorsoPivot) TorsoPivot->SetRelativeRotation(FRotator(0.f, FMath::RadiansToDegrees(WrapAng(TorsoYaw - HullYaw)), 0.f));
		for (const auto& Entry : Parts)
		if (Entry.Value.Kind == ERobotPartKind::Arm && Entry.Value.Aim && !Entry.Value.bDetached)
		{
			const FVector& A = Entry.Value.JointAngle;
			Entry.Value.Aim->SetRelativeRotation(FRotator(A.Y, A.Z, A.X));
		}
	const ARobotAIController* Ai = Cast<ARobotAIController>(GetController());
	for (const FRobotWeapon& W : Weapons)
	{
		USceneComponent* Mount = W.Muzzle ? W.Muzzle->GetAttachParent() : nullptr;
		if (!Mount) continue;
		// Remote mounts use the same authoritative articulated pose as the server,
		// including servo lag and each weapon's ballistic/convergence solution.
		const int32 GunIndex=int32(&W-Weapons.GetData());
		if(GetNetMode()==NM_Client && !IsLocallyControlled() && NetVisualGuns.IsValidIndex(GunIndex))
		{Mount->SetRelativeRotation(NetVisualGuns[GunIndex].Rotation());continue;}
		FVector Aim; FName AimZone;bool Solved=false;
		if(Ai)Solved=Ai->GetWeaponAim(W,Aim,AimZone,false);
		else if(Input.bHasAim)
		{
			Aim=RobotWeaponAim::Solve(*this,W,Input.Aim).Point;Solved=true;
		}
		if (Solved)
		{
			// Each human and AI gun uses its own muzzle and trajectory, including
			// direct rays for laser/arc/rail and elevation compensation for bullets.
			// Modest lateral convergence lets the physical barrels agree with the firing computer.
			const FVector Dir = (Aim - W.Muzzle->GetComponentLocation()).GetSafeNormal();
			// The shoulder is a separate articulated parent. A torso-space angle applied
			// as a local angle left one damaged arm permanently pointing below the sight.
			const FVector Local=(!Ai && Mount->GetAttachParent())?Mount->GetAttachParent()->GetComponentTransform().InverseTransformVectorNoScale(Dir):FVector(FMath::Cos(-TorsoYaw)*Dir.X-FMath::Sin(-TorsoYaw)*Dir.Y,FMath::Sin(-TorsoYaw)*Dir.X+FMath::Cos(-TorsoYaw)*Dir.Y,Dir.Z);
			const float WantPitch = FMath::Clamp(FMath::Atan2(Local.Z,Local.Size2D()),RobotWeaponAim::MinPitch,RobotWeaponAim::MaxPitch)/DEG;
			const float WantYaw = FMath::Clamp(FMath::Atan2(Local.Y,Local.X),-RobotWeaponAim::MaxYaw*DEG,RobotWeaponAim::MaxYaw*DEG)/DEG;
			const FRotator Pose = Mount->GetRelativeRotation();
			const float Step = 2.2f / DEG * FMath::Max(0.f, Dt) * 0.5f; // SyncVisual runs twice each frame
			Mount->SetRelativeRotation(FRotator(Pose.Pitch + FMath::Clamp(WantPitch - Pose.Pitch, -Step, Step),
				Pose.Yaw + FMath::Clamp(WantYaw - Pose.Yaw, -Step, Step), 0.f));
		}
		else Mount->SetRelativeRotation(FRotator(FMath::RadiansToDegrees(Pitch), 0.f, 0.f));
	}

	UpdateGait(Dt);
	if (Loadout.Legs == TEXT("hover") && Visual)
		Visual->SetRelativeLocation(FVector(0.f, 0.f, -HalfHeightM * RD_M + FMath::Sin(TimeAlive * 3.f) * 6.f));
	// legs gone: the robot sinks
	const FRobotPart* L0 = Parts.Find(NLegL);
	const FRobotPart* L1 = Parts.Find(NLegR);
	if (Visual && L0 && L1 && L0->bDestroyed && L1->bDestroyed)
		Visual->SetRelativeLocation(FVector(0.f, 0.f, -HalfHeightM * RD_M - HipM * 0.6f * RD_M));
}
