#include "RobotModules.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotCombat.h"
#include "Engine/World.h"

bool URobotModuleComponent::AtDroneServiceBase()const
{
	const auto* R=Robot.Get();const auto* W=ARobotWar::Find(this);return R && W && !R->IsOut() && W->AtBase(R) && R->Vel.Size2D()<.35f;
}
int32 URobotModuleComponent::MissingDrones()const
{
	int32 Count=bKz?FMath::Max(0,KzM.Stock-KzLeft):0;for(const auto& S:RestoreSlots)Count+=!S.Drone.IsValid() || !S.Drone->bAlive;return Count;
}
float URobotModuleComponent::DroneRebuildSeconds()const{return MissingDrones()>0?(1.f-DroneBuildProgress)*(AtDroneServiceBase()?20.f:90.f):0.f;}
void URobotModuleComponent::TickDroneRebuild(float Dt)
{
	if(!GetWorld() || GetWorld()->IsPaused() || Dt<=0.f)return;
	if(MissingDrones()==0){DroneBuildProgress=0.f;return;}
	DroneBuildProgress=FMath::Min(1.f,DroneBuildProgress+Dt/(AtDroneServiceBase()?20.f:90.f));if(DroneBuildProgress<1.f-1.e-5f)return;
	for(auto& S:RestoreSlots)if(!S.Drone.IsValid() || !S.Drone->bAlive)
	{
		TGuardValue<bool> Guard(bRebuildingDrone,true);S.Drone=SpawnDrone(S.Kind,S.Mk,S.Index);if(!S.Drone.IsValid())return;DroneBuildProgress=0.f;
		if(auto* C=URobotCombatSubsystem::Get(this))C->Log(ARobotDrone::Label(S.Kind)+TEXT(" rebuilt"),Robot->TeamColor);return;
	}
	if(bKz && KzLeft<KzM.Stock){++KzLeft;DroneBuildProgress=0.f;if(auto* C=URobotCombatSubsystem::Get(this))C->Log(TEXT("Kamikaze drone restocked"),Robot->TeamColor);}
}
void URobotModuleComponent::CopyDroneStateFrom(URobotModuleComponent* Old)
{
	if(!Old || Old==this)return;TSet<int32> Used;
	for(auto& New:RestoreSlots)for(int32 I=0;I<Old->RestoreSlots.Num();++I)
	{
		const auto& Before=Old->RestoreSlots[I];if(Used.Contains(I) || Before.Kind!=New.Kind || Before.Index!=New.Index)continue;Used.Add(I);
		if(auto* D=New.Drone.Get())
		{
			if(!Before.Drone.IsValid() || !Before.Drone->bAlive){D->bAlive=false;D->Destroy();New.Drone.Reset();}
			else {const auto* P=Before.Drone.Get();D->Hp=D->MaxHp*FMath::Clamp(P->Hp/FMath::Max(1.f,P->MaxHp),0.f,1.f);D->Guard.bReactiveSpent=P->Guard.bReactiveSpent;if(P->bFieldSet){D->bFieldSet=true;D->Guard.FieldHp=FMath::Min(P->Guard.FieldHp,D->FieldMax);D->FieldIdle=P->FieldIdle;}D->BornAt=P->BornAt;D->FirstHurtAt=P->FirstHurtAt;D->Pool=FMath::Min(D->Pool,P->Pool);D->SetActorLocation(P->GetActorLocation());D->Vel=P->Vel;}
		}
		break;
	}
	if(bKz && Old->bKz)KzLeft=FMath::Clamp(Old->KzLeft,0,KzM.Stock);
	for(int32 I=Old->Drones.Num()-1;I>=0;--I)if(auto* D=Old->Drones[I].Get())if(D->Kind==ERobotDroneKind::Kamikaze && D->bAlive){D->Robot=Robot;D->SetOwner(Robot.Get());Drones.Add(D);Old->Drones.RemoveAt(I);}
	DroneBuildProgress=MissingDrones()>0?Old->DroneBuildProgress:0.f;
}
