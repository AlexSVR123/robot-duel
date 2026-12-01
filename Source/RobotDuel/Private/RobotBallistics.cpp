#include "RobotBallistics.h"
#include "RobotDuelTypes.h"
#include "RobotArena.h"
#include "RobotVillageScenery.h"
#include "RobotCombat.h"
#include "RobotPawn.h"
#include "Engine/World.h"

namespace
{
	FBox SceneBox(const UObject* Context)
	{
		UWorld* W=Context?Context->GetWorld():nullptr;
		static TWeakObjectPtr<UWorld> CachedWorld;static uint64 Frame=MAX_uint64;static FBox StaticBounds(ForceInit);
		if(CachedWorld.Get()!=W || Frame!=GFrameCounter)
		{
			CachedWorld=W;Frame=GFrameCounter;StaticBounds=FBox(ForceInit);
			if(auto* A=ARobotArena::Find(Context))StaticBounds+=A->GetComponentsBoundingBox(true);
			if(auto* S=ARobotVillageScenery::Get())if(S->GetWorld()==W)StaticBounds+=S->GetComponentsBoundingBox(true);
			if(!StaticBounds.IsValid)StaticBounds=FBox(FVector(-10000,-10000,-1000),FVector(10000,10000,10000));
		}
		FBox B=StaticBounds;
		if(auto* C=URobotCombatSubsystem::Get(Context))for(auto* R:C->AllRobots())if(R)B+=FBox(R->GetActorLocation()-FVector(10000),R->GetActorLocation()+FVector(10000));
		return B;
	}
	void Coefficients(const FWeaponDef& D,float Age,float& Drag,float& Gravity)
	{
		const float Reference=FMath::Max(5.f,D.Range);
		Gravity=9.8f*D.Drop;
		if(D.Kind==TEXT("rocket")){const bool Motor=FRobotBallistics::Powered(D,Age);Drag=Motor?0.f:D.Speed*.18f/Reference;if(!Motor)Gravity=9.8f;}
		else if(D.Kind==TEXT("flame"))Drag=1.1f;
		else if(D.Kind==TEXT("bullet") || D.Kind==TEXT("shell"))Drag=D.Speed*.045f/Reference;
		else Drag=0.f; // plasma loses delivered energy continuously; no invented optical gravity
	}
}

bool FRobotBallistics::Unlimited(const FWeaponDef& D){return D.Kind!=TEXT("flame");}
// 50% more propellant extends each existing motor profile, including capped burns.
float FRobotBallistics::BurnSeconds(const FWeaponDef& D){return 1.5f*FMath::Clamp(.75f*D.Range/FMath::Max(1.f,D.Speed),.2f,5.f);}
bool FRobotBallistics::Powered(const FWeaponDef& D,float Age){return D.Kind==TEXT("rocket") && Age<BurnSeconds(D);}

void FRobotBallistics::Advance(const FWeaponDef& D,float Age,float Dt,FVector& P,FVector& V)
{
	float Remaining=FMath::Max(0.f,Dt);
	while(Remaining>UE_SMALL_NUMBER)
	{
		float Step=Remaining;const float Burn=BurnSeconds(D);if(D.Kind==TEXT("rocket") && Age<Burn)Step=FMath::Min(Step,Burn-Age);
		float K=0,G=0;Coefficients(D,Age+Step*.5f,K,G);const FVector A(0,0,-G);
		if(K<1.e-6f){P+=V*Step+A*(.5f*Step*Step);V+=A*Step;}
		else {const double Fade=FMath::Exp(-double(K)*Step),Travel=(1.-Fade)/K;P+=V*Travel+A*((Step-Travel)/K);V=V*Fade+A*Travel;}
		Age+=Step;Remaining-=Step;
	}
}
void FRobotBallistics::Trajectory(const FWeaponDef& D,float Time,float& Distance,float& Drop)
{
	FVector P=FVector::ZeroVector,V(D.Speed,0,0);Advance(D,0.f,Time,P,V);Distance=P.X;Drop=-P.Z;
}
float FRobotBallistics::EnergyEfficiency(const FWeaponDef& D,float DistanceM)
{
	const float R=FMath::Max(1.f,D.BeamFocusRangeM>0.f?D.BeamFocusRangeM:D.Range),X=FMath::Max(0.f,DistanceM)/R;
	if(D.Kind==TEXT("arc"))return FMath::Exp(-X/6.f)/(1.f+X*X);
	if(D.Kind==TEXT("plasma"))return FMath::Exp(-X*.5f)/(1.f+.25f*X*X);
	return FMath::Exp(-.0015f*FMath::Max(0.f,DistanceM))/(1.f+X*X);
}
float FRobotBallistics::KineticEfficiency(const FWeaponDef& D,float DistanceM)
{
	// A rail slug is traced instantaneously; retain an aerodynamic delivery estimate along that trace.
	return FMath::Exp(-.09f*FMath::Max(0.f,DistanceM)/FMath::Max(5.f,D.Range));
}
float FRobotBallistics::SceneReachM(const UObject* Context,const FVector& Origin)
{
	const FBox B=SceneBox(Context);const FVector Far=(B.Min-Origin).GetAbs().ComponentMax((B.Max-Origin).GetAbs());return float(Far.Size()/RD_M)+10.f;
}
bool FRobotBallistics::OutsideScene(const UObject* Context,const FVector& P,const FVector& V,bool Homing)
{
	const FBox B=SceneBox(Context).ExpandBy(50000.f);
	if(P.Z<B.Min.Z)return true; // beneath every loaded surface
	if(Homing)return false;
	// A gravity-driven shot above the map must be allowed to fall back into it.
	return (P.X<B.Min.X && V.X<=0) || (P.X>B.Max.X && V.X>=0) || (P.Y<B.Min.Y && V.Y<=0) || (P.Y>B.Max.Y && V.Y>=0);
}
