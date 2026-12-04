#pragma once
#include "RobotPawn.h"

namespace RobotWeaponHeatBudget
{
inline float CoreCost(const ARobotPawn& R,const FRobotWeapon& W,bool Salvo=false)
{return Salvo || R.OdT>0.f?0.f:FMath::Clamp(W.Fit.Def.Heat,0.f,FMath::Max(1.f,R.Stats.HeatCap));}
/** The core overheated with rules.overheatResume above 0: guns that cost core heat wait for it to cool to that share. */
inline bool CoreLatched(const ARobotPawn& R){return R.bOverheated && R.HeatResume>0.f;}
inline bool CoreRoom(const ARobotPawn& R,const FRobotWeapon& W,bool Salvo=false,float Tolerance=KINDA_SMALL_NUMBER)
{const float Cost=CoreCost(R,W,Salvo);return Cost<=0.f || (!CoreLatched(R) && R.Heat+Cost<=FMath::Max(1.f,R.Stats.HeatCap)+Tolerance);}
inline float LocalReadiness(const FRobotWeapon& W)
{
	const auto P=W.ThermalProfile();if(P.PulseHeat<=0)return 1.f;
	if(W.bHeatLatched && W.HeatResume>0.f)return FMath::Clamp((P.Capacity-W.LocalHeat)/FMath::Max(KINDA_SMALL_NUMBER,P.Capacity-W.LatchHeat()),0.f,1.f);
	return FMath::Clamp((P.Capacity-W.LocalHeat)/P.PulseHeat,0.f,1.f);
}
inline float CoreReadiness(const ARobotPawn& R,const FRobotWeapon& W)
{
	const float Cost=CoreCost(R,W,W.SalvoLeft>0);if(Cost<=0)return 1.f;
	const float Cap=FMath::Max(1.f,R.Stats.HeatCap);
	if(CoreLatched(R))return FMath::Clamp((Cap-R.Heat)/FMath::Max(KINDA_SMALL_NUMBER,Cap*(1.f-R.HeatResume)),0.f,1.f);
	return FMath::Clamp((R.Stats.HeatCap-R.Heat)/Cost,0.f,1.f);
}
/** No live gun that costs core heat can fit its next shot (the core is full for every gun it feeds). */
inline bool CoreFull(const ARobotPawn& R)
{
	bool bAny=false;
	for(const FRobotWeapon& Gun:R.Weapons)
	{
		const FRobotPart* Part=R.Parts.Find(Gun.PartKey);
		if(!Part || !Part->IsAlive() || CoreCost(R,Gun)<=0.f)continue;
		bAny=true;
		if(R.Heat+CoreCost(R,Gun)<=FMath::Max(1.f,R.Stats.HeatCap)+KINDA_SMALL_NUMBER)return false;
	}
	return bAny;
}
/** Called after the core cooled. A latched core unlocks at HeatResume of its cap; without the latch the flag only
 *  says that no gun fits, and it clears as soon as one does. */
inline void ReleaseCore(ARobotPawn& R)
{
	if(!R.bOverheated)return;
	if(R.HeatResume>0.f){if(R.Heat<=R.HeatResume*FMath::Max(1.f,R.Stats.HeatCap)+KINDA_SMALL_NUMBER)R.bOverheated=false;return;}
	for(const FRobotWeapon& Gun:R.Weapons)if(CoreRoom(R,Gun)){R.bOverheated=false;return;}
}
/** rules.overheatResume, clamped, for the robot and each of its guns. */
inline void SyncResume(ARobotPawn& R,float Resume)
{
	R.HeatResume=FMath::Clamp(Resume,0.f,.95f);
	for(FRobotWeapon& Gun:R.Weapons)Gun.HeatResume=R.HeatResume;
}
}
