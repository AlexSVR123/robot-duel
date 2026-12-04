#include "RobotZoomWeaponView.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "RobotCoreArmor.h"
#include "RobotArt.h"
#include "RobotProjectile.h"
#include "RobotWeaponFx.h"
#include "RobotDuelData.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"

namespace
{
 const FName ReferenceTag(TEXT("RobotZoomReference"));
 bool LivePart(const FRobotPart& Part) { return !Part.bDestroyed && !Part.bDetached; }
}

URobotZoomWeaponView::URobotZoomWeaponView()
{
 PrimaryComponentTick.bCanEverTick = true;
 PrimaryComponentTick.bStartWithTickEnabled = false;
 PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void URobotZoomWeaponView::Restore()
{
 for (auto& Entry : Hidden) if (UPrimitiveComponent* M = Entry.Key.Get())
 {
  M->SetOwnerNoSee((Entry.Value & 1) != 0);
  M->bCastHiddenShadow = (Entry.Value & 2) != 0;
  M->MarkRenderStateDirty();
 }
 Hidden.Reset();
 for (UStaticMeshComponent* M : Copies) if (IsValid(M)) M->DestroyComponent();
 Copies.Reset(); Sources.Reset();
 for(auto& Muzzle:Muzzles)for(UStaticMeshComponent* Piece:Muzzle.Pieces)if(IsValid(Piece))Piece->DestroyComponent();
 Muzzles.Reset();
 if (IsValid(Lens))
 {
  Lens->SetFirstPersonFieldOfView(OldFov);
  Lens->SetEnableFirstPersonFieldOfView(OldEnableFov);
 }
 Lens = nullptr; Robot = nullptr;
 SetComponentTickEnabled(false);
}

void URobotZoomWeaponView::UpdateView(ARobotPawn* Pawn, UCameraComponent* Camera, float ReferenceFov)
{
 if (!IsValid(Pawn) || !IsValid(Camera)) { Restore(); return; }
 if (Robot != Pawn || Lens != Camera)
 {
  Restore(); Robot = Pawn; Lens = Camera;
  OldFov = Lens->FirstPersonFieldOfView;
  OldEnableFov = Lens->bEnableFirstPersonFieldOfView;
 }
 Lens->SetFirstPersonFieldOfView(ReferenceFov);
 Lens->SetEnableFirstPersonFieldOfView(true);
 SyncMeshes();
 SyncMuzzles();
 SetComponentTickEnabled(true);
}

void URobotZoomWeaponView::SyncMuzzles()
{
 if(!IsValid(Robot))return;
 const float Now=Robot->GetWorld()->GetTimeSeconds();
 TSet<FName> Wanted;
 for(const FRobotWeapon& Gun:Robot->Weapons)
 {
  const FRobotPart* Part=Robot->Part(Gun.PartKey);
  const FString& Kind=Gun.Fit.Def.Kind;
  // Continuous emitters keep their existing world channel; never invent a
  // powder flash for a held cutter, flame jet or electrical arc.
  if(Gun.Group=='S' || !Part || !LivePart(*Part) || !Gun.Muzzle ||
     Kind==TEXT("beam") || Kind==TEXT("flame") || Kind==TEXT("arc"))continue;
  Wanted.Add(Gun.PartKey);
  auto* Entry=Muzzles.FindByPredicate([&](const auto& E){return E.Part==Gun.PartKey;});
  if(!Entry)
  {
   FRobotZoomMuzzleReference& NewEntry=Muzzles.AddDefaulted_GetRef();NewEntry.Part=Gun.PartKey;Entry=&NewEntry;
   const bool Energy=Kind==TEXT("rail") || Kind==TEXT("plasma");
   const ERobotGunFx Style=FRobotWeaponFx::Style(Gun.Fit.Def);
   const bool Petals=Style==ERobotGunFx::Rotary || Style==ERobotGunFx::Thermite;
   const int32 Count=Energy?1:3;
   for(int32 I=0;I<Count;++I)
   {
    UStaticMeshComponent* Piece=NewObject<UStaticMeshComponent>(Robot,NAME_None,RF_Transient);
    Piece->SetupAttachment(Gun.Muzzle);Piece->SetStaticMesh(Petals?FRobotShapes::Cube():FRobotShapes::Sphere());
    Piece->SetMaterial(0,FRobotArt::FxAdd(Robot)); // same additive material as the world's muzzle particles
    const float Scale=FMath::Clamp(FRobotWeaponFx::Power(Gun.Fit.Def),.65f,1.5f);
    Piece->SetRelativeLocation(FVector(I==0?9.f:15.f,0,0)*Scale);
    Piece->SetRelativeRotation(FRotator(I==1?10.f:0.f,I==2?-10.f:0.f,0.f));
    Piece->SetRelativeScale3D(FVector(I==0?.24f:.14f,.055f,.055f)*Scale);
    Piece->SetCollisionEnabled(ECollisionEnabled::NoCollision);Piece->SetGenerateOverlapEvents(false);
    Piece->SetCanEverAffectNavigation(false);Piece->SetCastShadow(false);Piece->bReceivesDecals=false;
    Piece->SetOnlyOwnerSee(true);Piece->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
    Piece->ComponentTags.Add(TEXT("RobotZoomMuzzleReference"));Piece->ComponentTags.Add(TEXT("RobotFx"));
    Piece->SetVisibility(false);Piece->RegisterComponent();Entry->Pieces.Add(Piece);
   }
  }
  if(Entry->SeenShot!=Gun.LastShot)
  {
   Entry->SeenShot=Gun.LastShot;
   // Match the short generic gas/lens pulse, without a second world light or
   // replicated event. The authoritative flash/projectile remains untouched.
   Entry->Until=Gun.LastShot+((Kind==TEXT("rail") || Kind==TEXT("plasma"))?.035f:.03f);
   FRobotWeapon LastGun=Gun;if(LastGun.ShotSequence>0)--LastGun.ShotSequence;
   Entry->Tip=LastGun.ShotMuzzle();if(!Entry->Tip.IsValid())Entry->Tip=Gun.Muzzle;
  }
  const float Life=(Kind==TEXT("rail") || Kind==TEXT("plasma"))?.035f:.03f;
  const float Fade=FMath::Clamp((Entry->Until-Now)/Life,0.f,1.f);
  const FLinearColor Base=URobotDuelDataSubsystem::HexColor(Gun.Fit.Def.Col,FLinearColor(1.f,.75f,.4f));
  const FLinearColor Color=FMath::Lerp(Base,FLinearColor::White,.15f)*((Kind==TEXT("rail") || Kind==TEXT("plasma"))?2.5f:3.5f);
  for(UStaticMeshComponent* Piece:Entry->Pieces)
  {
   USceneComponent* Tip=Entry->Tip.IsValid()?Entry->Tip.Get():Gun.Muzzle.Get();
   if(Piece->GetAttachParent()!=Tip)Piece->AttachToComponent(Tip,FAttachmentTransformRules::KeepRelativeTransform);
   Piece->SetCustomPrimitiveDataVector4(0,FVector4(Color.R,Color.G,Color.B,.75f*Fade));
   Piece->SetVisibility(Fade>0.f && Robot->CloakT<=0.f && Gun.Muzzle->IsVisible());
  }
 }
 for(int32 I=Muzzles.Num()-1;I>=0;--I)if(!Wanted.Contains(Muzzles[I].Part))
 {
  for(UStaticMeshComponent* Piece:Muzzles[I].Pieces)if(IsValid(Piece))Piece->DestroyComponent();
  Muzzles.RemoveAtSwap(I);
 }
}

void URobotZoomWeaponView::SyncMeshes()
{
 if (!IsValid(Robot)) return;
 TSet<UStaticMeshComponent*> Wanted;
 TSet<UPrimitiveComponent*> Hide;
 // Only the flying pilot's installed arms and guns are redrawn. Detached parts
 // immediately return to normal world rendering; no replacement can take a hit.
 for (const FRobotWeapon& W : Robot->Weapons)
 {
  const FRobotPart* Gun = Robot->Part(W.PartKey);
  const FRobotPart* Arm = Robot->Part(FName(*W.Fit.Slot));
  if (W.Group == 'S' || !Gun || !LivePart(*Gun) || !Arm || !LivePart(*Arm)) continue;
  for (const FRobotPart* Part : {Gun, Arm})
   for (UStaticMeshComponent* M : Part->Meshes)
    if (IsValid(M) && M->GetStaticMesh()) Wanted.Add(M);
 }
 // A zoomed chase-view torso must not cover the unzoomed weapon reference.
 // Keep every physical mesh, collision and world shadow in its original place.
 for (const auto& Entry : Robot->Parts) if (LivePart(Entry.Value))
  for (UStaticMeshComponent* M : Entry.Value.Meshes) if (IsValid(M)) Hide.Add(M);
 for (const FArmorTile& T : Robot->Tiles) if (T.bAlive && Robot->Part(T.Zone) && LivePart(*Robot->Part(T.Zone)))
 {
  if (IsValid(T.Mesh)) Hide.Add(T.Mesh);
  if (IsValid(T.CoreArmor)) Hide.Add(T.CoreArmor);
 }
 for (auto It = Hidden.CreateIterator(); It; ++It)
  if (!It.Key().IsValid() || !Hide.Contains(It.Key().Get()))
  {
   if (UPrimitiveComponent* M = It.Key().Get())
   {
    M->SetOwnerNoSee((It.Value() & 1) != 0);
    M->bCastHiddenShadow = (It.Value() & 2) != 0;
    M->MarkRenderStateDirty();
   }
   It.RemoveCurrent();
  }
 for (UPrimitiveComponent* M : Hide)
 {
  if (!Hidden.Contains(M)) Hidden.Add(M, uint8(M->bOwnerNoSee ? 1 : 0) | uint8(M->bCastHiddenShadow ? 2 : 0));
  M->bCastHiddenShadow = true;
  M->SetOwnerNoSee(true);
 }
 for (int32 I = Sources.Num() - 1; I >= 0; --I)
  if (!Sources[I].IsValid() || !Wanted.Contains(Sources[I].Get()))
  {
   if (IsValid(Copies[I])) Copies[I]->DestroyComponent();
   Sources.RemoveAtSwap(I); Copies.RemoveAtSwap(I);
  }
 for (UStaticMeshComponent* Source : Wanted)
 {
  int32 I = Sources.IndexOfByPredicate([Source](const auto& Ref) { return Ref.Get() == Source; });
  if (I == INDEX_NONE)
  {
   UStaticMeshComponent* Copy = NewObject<UStaticMeshComponent>(Robot, NAME_None, RF_Transient);
   Copy->SetupAttachment(Source);
   Copy->SetRelativeTransform(FTransform::Identity);
   Copy->SetCollisionEnabled(ECollisionEnabled::NoCollision);
   Copy->SetGenerateOverlapEvents(false);
   Copy->SetCanEverAffectNavigation(false);
   Copy->SetCastShadow(false);
   Copy->SetOnlyOwnerSee(true);
   Copy->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
   Copy->bReceivesDecals = false;
   Copy->ComponentTags.Add(ReferenceTag);
   // Existing cloak/paint visitors must leave the proxy alone: its materials
   // are copied from their authoritative source below, including cloak MIDs.
   Copy->ComponentTags.Add(TEXT("RobotFx"));
   Copy->RegisterComponent();
   I = Sources.Add(Source); Copies.Add(Copy);
  }
  UStaticMeshComponent* Copy = Copies[I];
  if (Copy->GetStaticMesh() != Source->GetStaticMesh()) Copy->SetStaticMesh(Source->GetStaticMesh());
  for (int32 Slot = 0; Slot < Source->GetNumMaterials(); ++Slot)
   if (Copy->GetMaterial(Slot) != Source->GetMaterial(Slot)) Copy->SetMaterial(Slot, Source->GetMaterial(Slot));
  Copy->SetVisibility(Source->IsVisible());
  Copy->SetHiddenInGame(Source->bHiddenInGame);
 }
}

void URobotZoomWeaponView::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* Fn)
{
 Super::TickComponent(Dt, TickType, Fn);
 const ARobotPlayerController* PC = Cast<ARobotPlayerController>(GetOwner());
 if (!IsValid(Robot) || !PC || !PC->IsLocalController() || PC->GetPawn() != Robot ||
     PC->GetViewTarget() != Robot || Robot->IsOut() || !IsValid(Lens) || !Lens->IsActive())
 { Restore(); return; }
 SyncMeshes();
 SyncMuzzles();
}

void URobotZoomWeaponView::EndPlay(const EEndPlayReason::Type Reason)
{
 Restore();
 Super::EndPlay(Reason);
}
