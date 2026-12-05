#include "RobotWar.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotWarAI.h"
#include "RobotArena.h"
#include "Engine/World.h"

bool ARobotWar::IsSectorControl() const { return GM && GM->IsSectorControl(); }

void ARobotWar::BuildSectorZones()
{
	SectorZones.Reset();
	Reserves[0]=Reserves[1]=StartingReserves;bSectorOvertime=false;
	if(!IsSectorControl())return;
	const FMapDef& Map=GM->WarMapDef();
	// A map may fix its own number of beacons (Frostpeak Pass: three in every team size).
	const int32 Count=GM->SectorPointCount();
	// Maps with authored beacons retain their landmarks. Other maps get three
	// cross-map objectives and two mirrored flanking objectives for larger teams.
	for(const auto& Z:Map.SectorBeacons)if(SectorZones.Num()<Count){SectorZones.Add(Z);SectorZones.Last().bCapture=true;}
	for(const auto& Z:Map.Zones)if(Z.bCapture && SectorZones.Num()<Count)SectorZones.Add(Z);
	const float Across=Map.Radius*.48f,Along=Map.SpawnDistance*.47f;
	const FVector2D Fallback[]={FVector2D(-Across,0),FVector2D(0,0),FVector2D(Across,0),FVector2D(0,-Along),FVector2D(0,Along)};
	for(int32 I=SectorZones.Num();I<Count;++I)
	{
		FWarZone Z;Z.CX=Fallback[I].X;Z.CZ=Fallback[I].Y;Z.R=12;Z.Rate=8;Z.Color=TEXT("#d9e7ee");Z.bCapture=true;
		Z.Name=I==0?TEXT("West relay"):I==1?TEXT("Central relay"):I==2?TEXT("East relay"):I==3?TEXT("South relay"):TEXT("North relay");
		SectorZones.Add(Z);
	}
	// Keep beacon centres out of building footprints. The ring can contain cover.
	if(const auto* A=ARobotArena::Find(this))for(auto& Z:SectorZones)
	{
		const FVector2D Desired=ARobotArena::ToUE(Z.CX,Z.CZ);
		auto Clear=[&](FVector2D P)
		{
			if(P.Size()>(Map.Radius-16)*RD_M)return false;
			for(const auto& B:A->Blocks)
			{
				if(B.bRingWall || B.C.Size()>1.e6f || FMath::Max(B.Half.X,B.Half.Y)>Map.Radius*RD_M*.8f)continue;
				const FVector2D D=P-B.C;
				const float X=D.X*FMath::Cos(B.Yaw)+D.Y*FMath::Sin(B.Yaw),Y=-D.X*FMath::Sin(B.Yaw)+D.Y*FMath::Cos(B.Yaw);
				if(FMath::Abs(X)<B.Half.X+180 && FMath::Abs(Y)<B.Half.Y+180)return false;
			}
			return true;
		};
		if(!Clear(Desired))
		{
			bool Found=false;
			for(float Radius=3;Radius<=24 && !Found;Radius+=3)for(int32 K=0;K<24;++K)
			{
				const float Ang=K*PI/12;const FVector2D Q=Desired+FVector2D(FMath::Cos(Ang),FMath::Sin(Ang))*Radius*RD_M;
				if(Clear(Q)){Z.CX=Q.Y/RD_M;Z.CZ=Q.X/RD_M;Found=true;break;}
			}
		}
	}
}

float ARobotWar::DrainRate(int32 Team) const
{
	if(!IsSectorControl() || Team<0 || Team>1 || PointZones.IsEmpty())return 0;
	const int32 Enemy=PointsHeld(1-Team),Majority=PointZones.Num()/2+1;
	return Enemy>=Majority?1.f+.5f*(Enemy-Majority):0.f;
}

float ARobotWar::CaptureBoost(int32 Team) const
{
	// The comeback rule: the side that holds fewer beacons than its enemy works a beacon half as fast again.
	// Taking the first one back is quicker than it was to lose it; level or ahead, nothing changes.
	if(!IsSectorControl() || Team<0 || Team>1)return 1.f;
	return PointsHeld(Team)<PointsHeld(1-Team)?UnderdogCapture:1.f;
}

float ARobotWar::BattleProgress() const
{
	const float Clock=FMath::Clamp(T/FMath::Max(1.f,TimeLimit()),0.f,1.f);
	return FMath::Max(Clock,IsSectorControl()?1.f-FMath::Min(Reserves[0],Reserves[1])/StartingReserves:float(FMath::Max(Sides[0].Kills,Sides[1].Kills))/FMath::Max(1,KillTarget()));
}

void ARobotWar::FinishSector(int32 Team,const FString& Reason)
{
	if(bOver || !GM || Team<0 || Team>1)return;
	bOver=true;bShopOpen=false;GM->WinningTeam=Team;
	GM->EndMatch(Commander(1-Team),Reason);
}

void ARobotWar::TickSector(float Dt)
{
	if(!IsSectorControl() || !GM || GM->State!=ERobotMatchState::Fight || bOver)return;
	for(int32 I=0;I<2;++I)Reserves[I]=FMath::Max(0.f,Reserves[I]-DrainRate(I)*FMath::Max(0.f,Dt));
	if(Reserves[0]<=0 || Reserves[1]<=0)
	{
		// the reason names the side that ran out: the results screen shows it to both teams (issue #172)
		FinishSector(Reserves[0]<=0?1:0,Reserves[0]<=0?TEXT("Sector Control: Blue team's reserves ran out"):TEXT("Sector Control: Red team's reserves ran out"));return;
	}
	if(T<TimeLimit())return;
	if(!FMath::IsNearlyEqual(Reserves[0],Reserves[1],.01f))
	{FinishSector(Reserves[0]>Reserves[1]?0:1,TEXT("Sector Control: more reserves at time limit"));return;}
	bSectorOvertime=true;
	for(int32 Team=0;Team<2;++Team)if(PointsHeld(Team)>PointZones.Num()/2)
	{FinishSector(Team,TEXT("Sector Control: majority secured in overtime"));return;}
}

int32 ARobotWar::PointAt(const ARobotPawn* R) const
{
	if(!R || R->IsOut())return INDEX_NONE;
	const FVector2D P(R->GetActorLocation());
	const auto& Zones=ZoneList();
	for(int32 I=0;I<PointZones.Num();++I)if(Zones.IsValidIndex(PointZones[I]))
	{
		const auto& Z=Zones[PointZones[I]];
		if(FVector2D::Distance(P,ARobotArena::ToUE(Z.CX,Z.CZ))<Z.R*RD_M)return I;
	}
	return INDEX_NONE;
}

int32 ARobotWar::PointCapturer(int32 P) const
{
	if(!PointCount.IsValidIndex(P) || PointContested(P))return INDEX_NONE;
	return PointCount[P].X>0?0:PointCount[P].Y>0?1:INDEX_NONE;
}

float ARobotWar::CaptureFraction(int32 P) const
{
	if(!PointProg.IsValidIndex(P) || !PointOwner.IsValidIndex(P))return 0;
	const int32 Team=PointCapturer(P);
	if(Team==INDEX_NONE)return FMath::Abs(PointProg[P]);
	const float Signed=PointProg[P]*(Team==0?-1.f:1.f);
	return Signed<0?1.f+Signed:Signed;
}

FVector2D ARobotWar::ControlGoal(const ARobotPawn* R) const
{
	if(!R || PointZones.IsEmpty())return FVector2D::ZeroVector;
	const int32 Team=R->Team;const auto& Zones=ZoneList();
	float Best=-1.e9f;int32 Choice=0;
	for(int32 I=0;I<PointZones.Num();++I)
	{
		const auto& Z=Zones[PointZones[I]];const FVector2D C=ARobotArena::ToUE(Z.CX,Z.CZ);
		const bool Owned=PointOwner[I]==Team;const FIntPoint N=PointCount[I];
		const int32 Friendly=Team==0?N.X:N.Y,Enemy=Team==0?N.Y:N.X;
		float Score=(Owned?6.f:55.f)+(Enemy>0?22.f:0.f)-FVector2D::Distance(FVector2D(R->GetActorLocation()),C)/RD_M*.22f;
		// One defender can hold a quiet beacon. Spread other pilots across objectives
		// using their existing destinations as reservations, not just current occupancy.
		int32 Assigned=0;
		for(const ARobotWarAI* P:Pilots)if(P && P->GetPawn()!=R && P->Team==Team && P->ObjectiveDestination().IsSet())
			if(FVector2D::Distance(P->ObjectiveDestination().GetValue(),C)<Z.R*RD_M)++Assigned;
		Score-=Assigned*23.f+Friendly*4.f;
		if(Owned && Enemy>0 && PointsHeld(Team)<=PointZones.Num()/2+1)Score+=45.f;
		if(Score>Best){Best=Score;Choice=I;}
	}
	const auto& Z=Zones[PointZones[Choice]];
	const float Angle=FMath::FRand()*2*PI,Radius=FMath::Sqrt(FMath::FRand())*Z.R*.45f;
	return ARobotArena::ToUE(Z.CX+FMath::Cos(Angle)*Radius,Z.CZ+FMath::Sin(Angle)*Radius);
}
