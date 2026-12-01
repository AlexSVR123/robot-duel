#include "RobotBallistics.h"
#include "RobotPawn.h"
#include "RobotProjectile.h"
#include "RobotAIController.h"
#include "RobotAtmosphere.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING
namespace
{
	void Run(const TArray<FString>& Args,UWorld* W)
	{
		if(!W)return;int32 Pass=0,Fail=0;auto Check=[&](bool Good,const FString& Text){Good?++Pass:++Fail;UE_LOG(LogTemp,Display,TEXT("BALLISTICS_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),*Text);};
		auto* C=URobotCombatSubsystem::Get(W);const bool Before=C->bFighting;C->bFighting=true;const auto& Data=C->Data();
		FRobotLoadout Lo;Lo.Chassis=TEXT("brawler");Lo.Legs=TEXT("walker");Lo.Reactor=TEXT("standard");Lo.Armor=TEXT("light");
		auto* Owner=W->SpawnActor<ARobotPawn>();Owner->InitRobot(0,Lo,FItemStateFn(),TEXT("Flight test"));Owner->Place(FVector2D(40000,20000),0);Owner->SetActorTickEnabled(false);Owner->SuperId.Reset();
		for(const TCHAR* Id:{TEXT("mg"),TEXT("mortar"),TEXT("rockets"),TEXT("plasmaH")})
		{
			if(!Data.Weapons.Contains(Id)){Check(false,FString(Id)+TEXT(" exists"));continue;}
			FRobotShot Shot;Shot.Def=Data.Weapons.FindChecked(Id);Shot.bNoMods=true;Shot.Damage=Shot.Def.Damage;Shot.Pen=Shot.Def.Pen;
			const float T=Shot.Def.Range*1.25f/FMath::Max(1.f,Shot.Def.Speed)+.6f;auto* P=C->SpawnProjectile(Owner,Shot,FVector(40000,20000,30000),FVector::ForwardVector);P->SetActorTickEnabled(false);
			for(float Elapsed=0;Elapsed<T && !P->IsActorBeingDestroyed();){const float Dt=FMath::Min(1.f/60.f,T-Elapsed);P->Tick(Dt);Elapsed+=Dt;}
			Check(!P->IsActorBeingDestroyed() && P->PathDistanceM>Shot.Def.Range,FString(Id)+TEXT(" survives beyond its former range and expiry time"));
			Check(P->Life>100000.f,FString(Id)+TEXT(" has no range-derived lifetime or airburst"));
			if(Shot.Def.Kind==TEXT("rocket"))Check(!FRobotBallistics::Powered(Shot.Def,P->FlightAge) && P->Vel.X<Shot.Def.Speed && P->Vel.Z<0,TEXT("rocket coasts, slows and falls after motor burnout"));
			for(int32 Hz:{30,60,120}){FVector Pos=FVector::ZeroVector,V(Shot.Def.Speed,0,0),Reference=Pos,ReferenceV=V;FRobotBallistics::Advance(Shot.Def,0,T,Reference,ReferenceV);for(float Age=0;Age<T;){const float Dt=FMath::Min(1.f/Hz,T-Age);FRobotBallistics::Advance(Shot.Def,Age,Dt,Pos,V);Age+=Dt;}Check(Pos.Equals(Reference,.015f) && V.Equals(ReferenceV,.015f),FString::Printf(TEXT("%s trajectory is stable at %d Hz"),Id,Hz));}
			P->Destroy();
		}
		for(const TCHAR* Id:{TEXT("laser"),TEXT("cwLaser"),TEXT("arc"),TEXT("plasmaH")})
		{
			const auto& D=Data.Weapons.FindChecked(Id);const float R=D.Range,A=FRobotBallistics::EnergyEfficiency(D,.25f*R),B=FRobotBallistics::EnergyEfficiency(D,2.f*R),Far=FRobotBallistics::EnergyEfficiency(D,5.f*R);
			Check(A>B && B>Far && Far>0,FString(Id)+TEXT(" energy declines smoothly but remains nonzero beyond best-use distance"));
			Check(FMath::Abs(FRobotBallistics::EnergyEfficiency(D,R-.001f)-FRobotBallistics::EnergyEfficiency(D,R+.001f))<.0002f,FString(Id)+TEXT(" has no damage discontinuity at the old range"));
		}
		const auto& MG=Data.Weapons.FindChecked(TEXT("mg"));FVector Aim;float Time=0;const FVector Origin(40000,20000,30000),Target=Origin+FVector(MG.Range*2.f*RD_M,0,0);
		Check(ARobotAIController::SolveIntercept(Origin,Target,FVector::ZeroVector,MG,0,Aim,Time),TEXT("gunner solves a physical bullet intercept beyond the former range"));
		const auto& Beam=Data.Weapons.FindChecked(TEXT("laser"));auto* Air=URobotAtmosphereSubsystem::Get(W);Air->Clear();const FVector End=Origin+FVector(Beam.Range*3.f*RD_M,0,0);const auto Clear=Air->Transport(Origin,End,0,Beam.Range,false);Air->AddCloud(ERobotAerosol::Dust,(Origin+End)*.5f,4.f,1.f,5.f);const auto Dust=Air->Transport(Origin,End,50,Beam.Range);Check(Clear.Irradiance>0 && Dust.Irradiance<Clear.Irradiance,TEXT("an extended laser still traverses, attenuates in and heats dust"));Air->Clear();
		Check(FRobotBallistics::KineticEfficiency(Data.Weapons.FindChecked(TEXT("gauss")),500.f)>0,TEXT("rail delivery has a soft aerodynamic loss, never a nominal-range cutoff"));
		Owner->Destroy();C->bFighting=Before;UE_LOG(LogTemp,Display,TEXT("BALLISTICS_TEST_COMPLETE passed=%d failed=%d"),Pass,Fail);if(Args.Contains(TEXT("quit")))FPlatformMisc::RequestExit(false);
	}
	FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.BallisticsTest"),TEXT("Extended native flight, rocket burnout, frame-rate stability, energy falloff and intercept checks. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
