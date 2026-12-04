// What a robot wears (RobotCosmetics.h) and what it has earned its pilot so far (RobotMastery.h).
//
// A look is applied to a robot that is already built: every mesh remembers which palette colour it was made with
// (ARobotPawn::NotePaint), so a paint scheme recolours it, a finish changes the metallic and roughness of the painted
// surfaces, and a gun skin does both for one gun body. Nothing is added or removed: the same meshes, the same
// materials, the same hit zones and the same draw calls, only different numbers in the material instances the robot
// already owns. The glow of lights and canopies is never touched.
#include "RobotPawn.h"

#include "RobotArt.h"
#include "RobotCosmetics.h"
#include "RobotGarage.h"
#include "RobotHullDetail.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotPlayerController.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	const FName NMetallic(TEXT("Metallic")), NRoughness(TEXT("Roughness")), NColor(TEXT("Color"));
	const FName NDetailTex(TEXT("DetailTex")), NDetailTiling(TEXT("DetailTiling")), NDetailAmount(TEXT("DetailAmount"));

	FLinearColor Solid(FLinearColor C)
	{
		C.R = FMath::Clamp(C.R, 0.f, 1.f); C.G = FMath::Clamp(C.G, 0.f, 1.f); C.B = FMath::Clamp(C.B, 0.f, 1.f); C.A = 1.f;
		return C;
	}

#if !UE_BUILD_SHIPPING
	/** rd.LookPreview paint.x,finish.y,...: the blue robot on show in the menu wears these items whatever the profile
	    says. Display only, for reviewing art; it is never used in a match. */
	TAutoConsoleVariable<FString> LookPreview(TEXT("rd.LookPreview"), TEXT(""), TEXT("Menu review: comma-separated cosmetic ids worn by the blue robot on show (display only)."), ECVF_Default);
#endif
}

void ARobotPawn::NotePaint(UStaticMeshComponent* M, EPaintRole PaintRole, float Weight)
{
	if (!M) return;
	FPaintSlot& Slot = PaintSlots.FindOrAdd(M);
	Slot.Role = PaintRole;
	Slot.Weight = Weight;
	if (const FLinearColor* Built = BaseColors.Find(M)) Slot.Built = *Built;
}

void ARobotPawn::ApplyLook()
{
	const FRobotNetLook Look = NetSpawn.Look;
	AppliedLook = Look;
	if (Parts.Num() == 0) return; // not built yet: InitRobot's caller applies it afterwards
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	auto Item = [&D](const FString& Id, const TCHAR* Kind, const FString& Target) -> const FCosmeticItem*
	{
		const FCosmeticItem* I = Id.IsEmpty() ? nullptr : FRobotCosmetics::Find(D, Id);
		return I && FRobotCosmetics::Fits(D, *I, Kind, Target) ? I : nullptr;
	};
	const FCosmeticItem* Finish = Item(Look.Finish, TEXT("finish"), Loadout.Chassis);
	const FCosmeticItem* Paint = Item(Look.Paint, TEXT("paint"), Loadout.Chassis);
	const FRobotPaintColors Painted = Paint ? FRobotCosmetics::Paint(D.Cosmetics.Rules, Paint, Team) : RobotHullDetail::FactoryPaint(Loadout.Chassis, Team);
	Pal.Primary = Painted.Primary; Pal.Dark = Painted.Dark; Pal.Accent = Painted.Accent; Pal.Tile = Painted.Tile; // never Glow
	const FLinearColor PrimaryShift = Pal.Primary - TeamPal.Primary;

	TMap<FName, const FCosmeticItem*> GunSkins; // by the gun's hit zone, "w_<slot>"
	int32 Index = 0;
	for (const TPair<FString, FString>& W : Loadout.Weapons)
	{
		if (Look.Guns.IsValidIndex(Index))
			if (const FCosmeticItem* Skin = Item(Look.Guns[Index], TEXT("gunSkin"), W.Value)) GunSkins.Add(FName(*(TEXT("w_") + W.Key)), Skin);
		++Index;
	}

	for (TPair<TWeakObjectPtr<UStaticMeshComponent>, FPaintSlot>& Pair : PaintSlots)
	{
		UStaticMeshComponent* M = Pair.Key.Get();
		if (!M) continue;
		FPaintSlot& Slot = Pair.Value;
		const FHitZoneRef* Zone = HitZones.Find(M);
		FLinearColor New = Slot.Built;
		const FCosmeticItem* Surface = nullptr; // the item whose metallic, roughness and detail this mesh takes
		switch (Slot.Role)
		{
		case EPaintRole::Primary: New = Slot.Built + PrimaryShift * Slot.Weight; Surface = Finish; break;
		case EPaintRole::Dark: New = Pal.Dark; break;
		case EPaintRole::Accent: New = Pal.Accent; break;
		case EPaintRole::Plate: New = FMath::Lerp(Pal.Tile, Pal.Primary, 0.45f); Surface = Finish; break;
		case EPaintRole::GunBody:
			New = Slot.Built + PrimaryShift * Slot.Weight;
			if (const FCosmeticItem* const* Skin = Zone ? GunSkins.Find(Zone->Zone) : nullptr)
			{
				Surface = *Skin;
				if (!Surface->Color.IsEmpty()) New = URobotDuelDataSubsystem::HexColor(Surface->Color, New);
			}
			break;
		default: continue;
		}
		New = Solid(New);
		BaseColors.Add(M, New);
		if (Zone && Tiles.IsValidIndex(Zone->Tile) && Tiles[Zone->Tile].Mesh == M) Tiles[Zone->Tile].Base = New;

		const bool bBastion = M->ComponentHasTag(TEXT("BastionArt"));
		const UStaticMesh* Mesh = M->GetStaticMesh();
		const int32 Materials = M->GetNumMaterials();
		if (Slot.Own.Num() < Materials) { const int32 From = Slot.Own.Num(); Slot.Own.SetNum(Materials); for (int32 I = From; I < Materials; ++I) Slot.Own[I] = FVector2D(-1., -1.); }
		for (int32 I = 0; I < Materials; ++I)
		{
			UMaterialInstanceDynamic* MID = Cast<UMaterialInstanceDynamic>(M->GetMaterial(I));
			if (!MID) continue;
			if (bBastion)
			{
				// imported art: only the team-coloured slots (and the armour shell where the builder tinted it) are paint
				const FString Name = Mesh && Mesh->GetStaticMaterials().IsValidIndex(I) ? Mesh->GetStaticMaterials()[I].MaterialSlotName.ToString() : FString();
				if (!Name.Contains(TEXT("Team")) && !(Slot.bTintArmor && Name.Contains(TEXT("Armor")))) continue;
				MID->SetVectorParameterValue(NColor, New);
			}
			else if (I > 0) continue; // built shapes have one material; RefreshTint below sets its colour
			if (Slot.Own[I].X < 0.)
			{
				if (!Surface) continue; // never changed: nothing to put back
				Slot.Own[I] = FVector2D(FMath::Max(0.f, MID->K2_GetScalarParameterValue(NMetallic)), MID->K2_GetScalarParameterValue(NRoughness));
				if (!bBastion) { Slot.DetailAmount = MID->K2_GetScalarParameterValue(NDetailAmount); Slot.DetailTiling = MID->K2_GetScalarParameterValue(NDetailTiling); }
			}
			MID->SetScalarParameterValue(NMetallic, Surface && Surface->Metallic >= 0.f ? FMath::Min(Surface->Metallic, 1.f) : float(Slot.Own[I].X));
			MID->SetScalarParameterValue(NRoughness, Surface && Surface->Roughness >= 0.f ? FMath::Min(Surface->Roughness, 1.f) : float(Slot.Own[I].Y));
			if (!bBastion && Slot.DetailAmount >= 0.f)
			{
				// sculpted frames: the detail layer of the painted surface (their own is the fine grain)
				UTexture* Detail = Surface && !Surface->Detail.IsEmpty() ? FRobotArt::Tex(FName(*Surface->Detail)) : nullptr;
				if (UTexture* Use = Detail ? Detail : FRobotArt::Tex(TEXT("Grain"))) MID->SetTextureParameterValue(NDetailTex, Use);
				MID->SetScalarParameterValue(NDetailTiling, Detail ? FMath::Clamp(Surface->DetailTiling, 0.25f, 16.f) : Slot.DetailTiling);
				MID->SetScalarParameterValue(NDetailAmount, Detail ? FMath::Clamp(Surface->DetailAmount, 0.f, 0.6f) : Slot.DetailAmount);
			}
		}
	}
	RefreshTint();
}

void ARobotPawn::SetLook(const FRobotNetLook& Look)
{
	if (FRobotNet::IsClient(this)) return; // a client draws what the server sent
	if (NetSpawn.Look == Look && AppliedLook == Look) return;
	NetSpawn.Look = Look;
	ApplyLook();
	ForceNetUpdate();
}

void ARobotPawn::RefreshPilotLook()
{
	if (FRobotNet::IsClient(this) || Parts.Num() == 0 || IsActorBeingDestroyed()) return;
	FRobotNetLook Look; // a bot wears nothing
	if (const ARobotPlayerController* PC = Cast<ARobotPlayerController>(GetController()))
	{
		Look = FRobotCosmetics::Resolve(URobotDuelDataSubsystem::D(this), PC->PilotCosmetics(), Loadout);
		// a garage robot's name and marks go on its name plate (RobotGarage.h)
		Look.Robot = PC->PilotRobot();
		Look.Marks = uint8(FMath::Clamp(Look.Robot.IsEmpty() ? 0 : PC->PilotMarks(), 0, 255));
	}
	SetLook(Look);
}

void ARobotPawn::PossessedBy(AController* NewController)
{
	Super::PossessedBy(NewController);
	if (!FRobotNet::IsClient(this)) NetResetPilot(); // the same robot can change hands mid-fight (join in progress, AI takeover)
	RefreshPilotLook();
}

void ARobotPawn::UnPossessed()
{
	Super::UnPossessed();
	if (!FRobotNet::IsClient(this)) NetResetPilot(); // a leaving pilot's held buttons do not stay pressed
	RefreshPilotLook();
}

// ------------------------------------------------------------------ the menu's robot on show

void ARobotDuelGameMode::RefreshPreviewLook()
{
	if (State != ERobotMatchState::Menu || bClientPresentation) return;
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	TMap<FString, FString> Slots = IsWatchMode() ? TMap<FString, FString>() : FRobotCosmetics::LocalWorn(this);
	for (ARobotPawn* R : Robots)
	{
		if (!R || R->Team != 0) continue; // the blue robot is "your robot"; the red one is the enemy's
#if !UE_BUILD_SHIPPING
		TArray<FString> Ids;
		LookPreview.GetValueOnGameThread().ParseIntoArray(Ids, TEXT(","), true);
		for (const FString& Raw : Ids)
		{
			const FString Id = Raw.TrimStartAndEnd();
			const FCosmeticItem* Item = FRobotCosmetics::Find(D, Id);
			if (!Item) continue;
			if (Item->Kind == TEXT("gunSkin")) { for (const TPair<FString, FString>& W : R->Loadout.Weapons) Slots.Add(FRobotCosmetics::SlotKey(Item->Kind, W.Value), Id); }
			else Slots.Add(FRobotCosmetics::SlotKey(Item->Kind, R->Loadout.Chassis), Id);
		}
#endif
		FRobotNetLook Look = FRobotCosmetics::Resolve(D, Slots, R->Loadout);
		int32 Marks = 0;
		if (!IsWatchMode() && FRobotGarage::LocalPlate(this, Look.Robot, Marks)) Look.Marks = uint8(FMath::Clamp(Marks, 0, 255));
		R->SetLook(Look);
	}
}

// ------------------------------------------------------------------ mastery tallies

void ARobotPawn::MasteryTotals(TMap<FString, FRobotItemTally>& Out) const
{
	TMap<FString, FRobotItemTally> Totals;
	if (FRobotNet::IsClient(this))
	{
		for (const FRobotNetTally& T : NetMastery) { FRobotItemTally& O = Totals.FindOrAdd(T.Key); O.Dmg = float(T.Dmg); O.Kills = T.Kills; }
	}
	else
	{
		Totals = ItemTally;
		if (!Loadout.Chassis.IsEmpty())
		{
			FRobotItemTally& Frame = Totals.FindOrAdd(TEXT("frame:") + Loadout.Chassis);
			Frame.Dmg += FMath::Max(0.f, Tally.Dmg - FrameMarkDmg);
			Frame.Kills += FMath::Max(0, Tally.Kills - FrameMarkKills);
		}
	}
	Out = MoveTemp(Totals);
}

void ARobotPawn::InheritTallies(const ARobotPawn& Old)
{
	Tally = Old.Tally;
	Old.MasteryTotals(ItemTally); // banks what the old robot's frame did, so a new frame starts its own count
	FrameMarkDmg = Tally.Dmg;
	FrameMarkKills = Tally.Kills;
}
