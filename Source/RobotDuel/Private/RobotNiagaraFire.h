#pragma once
#include "CoreMinimal.h"
class UWorld;class ARobotFxHost;class UNiagaraComponent;class USceneComponent;struct FWeaponDef;
namespace RobotNiagaraFire
{
bool Ready();
bool Jet(const UObject* Context,const FWeaponDef& Weapon,const FVector& Origin,const FVector& Direction);
bool Surface(const UObject* Context,USceneComponent* Surface,const FVector& Root,const FVector& Normal,const FVector& Velocity,float Scale);
bool Ground(const UObject* Context,const FVector& Root,float Scale);
bool Burst(const UObject* Context,const FVector& Root,const FVector& Velocity,float Width,float Length,float Life,float Intensity);
void Tick(ARobotFxHost* Host,float DeltaSeconds);
void Clear(UWorld* World);
struct FStats { int32 Active=0,Jets=0,Surfaces=0,Bursts=0,Components=0,Dropped=0; };
FStats Stats(const UObject* Context);
TArray<UNiagaraComponent*> Components(const UObject* Context);
}
