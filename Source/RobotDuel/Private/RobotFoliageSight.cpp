#include "RobotPerception.h"
#include "RobotSuperActors.h"
#include "RobotVillageScenery.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotWeather.h"
#include "RobotDesertWeather.h"
#include "RobotTropicalWeather.h"
#include "RobotMarsWeather.h"

namespace
{
	float Chord(const FVector& A,const FVector& B,const FVector& Centre,const FVector& Radii)
	{
		const FVector P=(A-Centre)/Radii,D=(B-A)/Radii;
		const double AA=D.SizeSquared(),BB=FVector::DotProduct(P,D),CC=P.SizeSquared()-1;
		if(AA<1.e-10)return 0;const double Disc=BB*BB-AA*CC;if(Disc<=0)return 0;
		const double Root=FMath::Sqrt(Disc),Lo=FMath::Max(0.,(-BB-Root)/AA),Hi=FMath::Min(1.,(-BB+Root)/AA);
		return float(FMath::Max(0.,Hi-Lo)*(B-A).Size()/100.);
	}
}

void ARobotVillageScenery::AddFoliageScreen(const FVector& Centre,const FVector& Radii,float Density)
{
	FoliageScreens.Add({Centre,Radii.ComponentMax(FVector(10)),FMath::Max(0.f,Density)});
}

float ARobotVillageScenery::FoliageTransmission(const FVector& A,const FVector& B) const
{
	float Optical=0;
	for(const auto& Tree:Trees)
	{
		if(Tree.bBurnt)continue;
		if(Chord(A,B,Tree.Crown,FVector(FMath::Max(Tree.CrownR,Tree.Height*.7f)))<=0)continue;
		float Thickest=0;
		const float Angle=Tree.Tilt.Size();
		const FQuat Q=Angle>1.e-5f?FQuat(FVector(-Tree.Tilt.Y,Tree.Tilt.X,0)/Angle,Angle):FQuat::Identity;
		for(const auto& Cluster:Tree.Clusters)if(!Cluster.bGone)
		{
			const FVector C=Tree.Pivot+Q.RotateVector(Cluster.Rest-Tree.Pivot)+Cluster.Off;
			const float LeafRadius=FMath::Max(10.f,Cluster.Radius);
			Thickest=FMath::Max(Thickest,Chord(A,B,C,FVector(LeafRadius,LeafRadius,LeafRadius*(Tree.Look==3?.65f:.9f))));
		}
		// Alesino's autumn crowns hide less the barer they are; their limbs alone never hide a robot
		Optical+=Thickest*(Tree.Look==3?.75f:.6f)*FMath::Clamp(1.f-Tree.Char,.0f,1.f)*(Tree.bLeafy?FMath::Clamp(1.f-Tree.Bare,0.f,1.f):1.f);
		if(Optical>3.f)return FMath::Exp(-Optical);
	}
	for(const auto& Screen:FoliageScreens)
	{
		Optical+=Chord(A,B,Screen.Centre,Screen.Radii)*Screen.Density;
		if(Optical>3.f)break;
	}
	return FMath::Exp(-Optical);
}

namespace RobotPerception
{
	bool VisiblePoint(const ARobotPawn* R,const ARobotPawn* T,const FVector& Origin,const FVector& Point)
	{
		if(!R || !T || T->IsOut())return false;const float Dist=FVector::Dist(Origin,Point)/RD_M;
		const auto* Cloak=URobotDuelDataSubsystem::D(R).Supers.Find(TEXT("cloak"));
		if(T->IsCamoHidden() && Dist>(Cloak?Cloak->Seen:22.f))return false;
		// Weather supplies a distance limit; actual tree cover is traced below,
		// rather than hiding a whole circular wood irrespective of sight height.
		// Frostpeak: the storm where the watcher and the target stand (not where the local camera is), so the AI on the server is as blind as a person there.
		if(const auto* W=ARobotWeather::Find(R)){const float Sight=ARobotWeather::SightFor(FMath::Max(W->StormAt(FVector2D(Origin.Y*.01f,Origin.X*.01f)),W->StormAt(FVector2D(Point.Y*.01f,Point.X*.01f))));if(Sight>0 && Dist>Sight)return false;}
		if(const auto* W=ARobotDesertWeather::Find(R);W && Dist>W->Sight())return false;
		if(const auto* W=ARobotTropicalWeather::Find(R);W && Dist>W->Sight())return false;
		if(const auto* W=ARobotMarsWeather::Find(R);W && Dist>W->Sight())return false;
		const auto* C=URobotCombatSubsystem::Get(R);if(!C)return false;
		const FVector Ray=Point-Origin;FHitResult Hit;
		if(C->FirstHit(Origin,Ray.GetSafeNormal(),Ray.Size()/RD_M,R,Hit) && Hit.GetActor()!=T)return false;
		if(const auto* Sc=ARobotVillageScenery::Get();Sc && Sc->GetWorld()==R->GetWorld())
			if(Sc->FoliageTransmission(Origin,Point)<.25f)return false;
		return true;
	}
	bool VisibleTarget(const ARobotPawn* R,const ARobotPawn* T,FVector* SeenPoint)
	{
		if(!R || !T)return false;
		// a pilot a Corvid's decoy fooled watches the copy instead, unless the real robot is right on top of it
		if(ARobotDecoy::Fooling(R,T) && FVector::Dist2D(R->GetActorLocation(),T->GetActorLocation())>12.f*RD_M)return false;
		for(const FName Key:{FName(TEXT("torso")),FName(TEXT("cockpit")),FName(TEXT("armL")),FName(TEXT("armR"))})
		{
			const auto* Part=T->Part(Key);if(!Part || !Part->IsAlive())continue;const FVector P=T->PartPos(Key);
			if(VisiblePoint(R,T,R->TorsoPos(),P)){if(SeenPoint)*SeenPoint=P;return true;}
		}
		return false;
	}
}
