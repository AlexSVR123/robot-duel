#include "RobotWeaponAim.h"
#include "RobotPawn.h"
#include "RobotAIController.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"

FVector RobotWeaponAim::PartPoint(const ARobotPawn& Robot,FName Key)
{
 const auto* Part=Robot.Part(Key);
 if(Part && Part->Kind==ERobotPartKind::Leg && !Part->bDetached)
 {
  FBox Bounds(ForceInit);
  for(const auto& Mesh:Part->Meshes)
   if(IsValid(Mesh) && Mesh->IsVisible() && Mesh->GetCollisionEnabled()!=ECollisionEnabled::NoCollision)Bounds+=Mesh->Bounds.GetBox();
  if(Bounds.IsValid)return Bounds.GetCenter();
 }
 return Robot.PartPos(Key);
}

RobotWeaponAim::FSolution RobotWeaponAim::Solve(const ARobotPawn& Robot,const FRobotWeapon& Gun,const FVector& Target)
{
 FSolution S;S.Point=Target;
 const auto* Muzzle=Gun.Muzzle.Get();
 const auto* Mount=Muzzle?Muzzle->GetAttachParent():nullptr;
 if(!Mount)return S;
 const FVector Origin=Muzzle->GetComponentLocation();
 const auto& Def=Gun.Fit.Def;
 float Flight=0;
 S.Solved=Def.Kind==TEXT("rocket") && Def.bGuided;
 // The lock estimates motion only from consecutive visible observations. Free
 // aim keeps the original static-point solution; each muzzle solves its own arc.
 const FVector Velocity=Robot.Input.bPartLock?Robot.Input.PartLockVelocity:FVector::ZeroVector;
 if(!S.Solved)S.Solved=ARobotAIController::SolveIntercept(Origin,Target,Velocity,Def,Robot.Input.bPartLock?1.f:0.f,S.Point,Flight);
 S.FlightSeconds=Flight;
 if(!S.Solved)S.Point=Target; // Preserve the existing direct fallback if no trajectory exists.
 const FVector Dir=(S.Point-Origin).GetSafeNormal();
 const auto* Parent=Mount->GetAttachParent();
 const FVector Local=Parent?Parent->GetComponentTransform().InverseTransformVectorNoScale(Dir):FRotator(0,FMath::RadiansToDegrees(Robot.TorsoYaw),0).UnrotateVector(Dir);
 const float Pitch=FMath::RadiansToDegrees(FMath::Atan2(Local.Z,Local.Size2D()));
 const float Yaw=FMath::RadiansToDegrees(FMath::Atan2(Local.Y,Local.X));
 S.Rotation=FRotator(FMath::Clamp(Pitch,FMath::RadiansToDegrees(MinPitch),FMath::RadiansToDegrees(MaxPitch)),FMath::Clamp(Yaw,-MaxYaw,MaxYaw),0);
 S.Limited=FMath::Abs(S.Rotation.Pitch-Pitch)>.05f || FMath::Abs(S.Rotation.Yaw-Yaw)>.05f;
 S.ErrorDegrees=FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Dir,Muzzle->GetForwardVector()),-1.,1.)));
 return S;
}
