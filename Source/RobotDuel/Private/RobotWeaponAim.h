#pragma once
#include "CoreMinimal.h"
class ARobotPawn;
struct FRobotWeapon;

namespace RobotWeaponAim
{
 constexpr float MinPitch=-.6f,MaxPitch=.5f,MaxYaw=15.f;
 struct FSolution
 {
  FVector Point=FVector::ZeroVector;
  FRotator Rotation=FRotator::ZeroRotator;
  float ErrorDegrees=0;
  float FlightSeconds=0;
  bool Solved=false,Limited=false;
  bool Converging()const{return Solved && !Limited && ErrorDegrees>.35f;}
 };
 // The physical gun and its HUD use the same trajectory and damaged-parent frame.
 FSolution Solve(const ARobotPawn& Robot,const FRobotWeapon& Gun,const FVector& Target);
 // A leg's scene pivot is at its foot; guidance must aim at its physical assembly.
 FVector PartPoint(const ARobotPawn& Robot,FName Key);
}
