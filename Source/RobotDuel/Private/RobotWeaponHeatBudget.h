#pragma once
#include "RobotPawn.h"

namespace RobotWeaponHeatBudget
{
inline float CoreCost(const ARobotPawn& R,const FRobotWeapon& W,bool Salvo=false)
{return Salvo || R.OdT>0.f?0.f:FMath::Clamp(W.Fit.Def.Heat,0.f,FMath::Max(1.f,R.Stats.HeatCap));}
inline bool CoreRoom(const ARobotPawn& R,const FRobotWeapon& W,bool Salvo=false,float Tolerance=KINDA_SMALL_NUMBER)
{return CoreCost(R,W,Salvo)<=0.f || R.Heat+CoreCost(R,W,Salvo)<=FMath::Max(1.f,R.Stats.HeatCap)+Tolerance;}
inline float LocalReadiness(const FRobotWeapon& W)
{const auto P=W.ThermalProfile();return P.PulseHeat<=0?1.f:FMath::Clamp((P.Capacity-W.LocalHeat)/P.PulseHeat,0.f,1.f);}
inline float CoreReadiness(const ARobotPawn& R,const FRobotWeapon& W)
{const float Cost=CoreCost(R,W,W.SalvoLeft>0);return Cost<=0?1.f:FMath::Clamp((R.Stats.HeatCap-R.Heat)/Cost,0.f,1.f);}
}
