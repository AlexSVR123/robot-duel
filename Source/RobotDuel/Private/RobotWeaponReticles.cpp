#include "RobotWeaponReticles.h"
#include "RobotLocale.h"
#include "RobotWeaponAim.h"
#include "RobotWeaponHeatBudget.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "RobotAIController.h"
#include "RobotCombat.h"
#include "RobotBallistics.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "GameFramework/HUD.h"

namespace RobotWeaponReticles
{
	FReadiness Readiness(const ARobotPawn& R,const FRobotWeapon* Gun)
	{
		FReadiness Out;Out.Empty=Gun==nullptr;if(!Gun)return Out;
		const auto* W=R.Part(Gun->PartKey);const auto* Arm=R.Part(FName(*Gun->Fit.Slot));
		Out.Broken=!W || W->bDestroyed || W->bDetached || !IsValid(Gun->Muzzle) || (Arm && (Arm->bDestroyed || Arm->bDetached));
		if(Out.Broken)return Out;
		const auto& Data=URobotDuelDataSubsystem::D(&R);const auto* Od=R.OdT>0?Data.Supers.Find(TEXT("overdrive")):nullptr;
		const float Cycle=1.f/FMath::Max(.01f,Gun->Fit.Def.FireRate*(Od?Od->Fire:1.f));
		const float Wait=Gun->SalvoLeft>0?Gun->SalvoT:Gun->Cd;
		const float Base=Gun->SalvoLeft>0?FMath::Max(.001f,Gun->Fit.Def.SalvoGap):Cycle;
		const auto Profile=Gun->ThermalProfile();
		Out.Fraction=1.f-FMath::Clamp(Wait/Base,0.f,1.f);
		if(Gun->RecoveryLeft>0)Out.Fraction=FMath::Min(Out.Fraction,1.f-FMath::Clamp(Gun->RecoveryLeft/FMath::Max(.001f,Profile.Recovery),0.f,1.f));
		const float LocalReady=RobotWeaponHeatBudget::LocalReadiness(*Gun),CoreReady=RobotWeaponHeatBudget::CoreReadiness(R,*Gun);
		Out.Hot=LocalReady<1.f-KINDA_SMALL_NUMBER || CoreReady<1.f-KINDA_SMALL_NUMBER;
		Out.Fraction=FMath::Min(Out.Fraction,FMath::Min(LocalReady,CoreReady));
		if(R.GetNetMode()==NM_Client)
		{
			const int32 Index=R.Weapons.IndexOfByPredicate([&](const FRobotWeapon& W){return &W==Gun;});
			if(R.NetHealth.GunFlags.IsValidIndex(Index))Out.Fraction=(R.NetHealth.GunFlags[Index]&127)/127.f;
		}
		if(R.bSafe || R.JamT>0 || R.IsOut())Out.Fraction=0;
		return Out;
	}
	struct FMarker { const FRobotWeapon* Gun=nullptr;FReadiness State;float Distance=0;bool Blocked=false,Solved=true,Limited=false,Converging=false; };
	void Draw(AHUD& Hud,UCanvas& Canvas,ARobotPawn& R,ARobotPlayerController& PC,float S,float FontScale)
	{
		const FVector2D Centre(Canvas.ClipX*.5f,Canvas.ClipY*.5f);FMarker Marks[2];
		auto* Combat=URobotCombatSubsystem::Get(&R);
		for(int32 I=0;I<2;++I)
		{
			auto& M=Marks[I];for(const auto& W:R.Weapons)if(W.Group==(I==0?'L':'R')){M.Gun=&W;break;}
			M.State=Readiness(R,M.Gun);
			if(M.Gun && !M.State.Broken)
			{
				const auto& D=M.Gun->Fit.Def;const FVector Origin=M.Gun->Muzzle->GetComponentLocation(),Forward=M.Gun->Muzzle->GetForwardVector();
				M.Distance=FVector::Dist(Origin,PC.AimPoint)/RD_M;
				const auto Aim=RobotWeaponAim::Solve(R,*M.Gun,PC.AimPoint);M.Solved=Aim.Solved;M.Limited=Aim.Limited;M.Converging=Aim.Converging();
				FVector Solved;float Flight=0;ARobotAIController::SolveIntercept(Origin,PC.AimPoint,FVector::ZeroVector,D,0,Solved,Flight);
				const bool Ballistic=!D.IsHitscan() && D.Speed>0;
				const float AimDistance=FRobotBallistics::Unlimited(D)?M.Distance:FMath::Min(M.Distance,D.Range);
				FVector End=Origin+Forward*AimDistance*RD_M,Previous=Origin;
				const int32 Segments=Ballistic?12:1;
				const float Duration=M.Solved?Flight:M.Distance/FMath::Max(1.f,D.Speed);
				for(int32 K=1;K<=Segments;++K)
				{
					if(Ballistic){float Travel=0,Drop=0;FRobotBallistics::Trajectory(D,Duration*K/Segments,Travel,Drop);End=Origin+Forward*Travel*RD_M-FVector(0,0,Drop*RD_M);}
					const FVector Ray=End-Previous;FHitResult Hit;
					if(Combat && Combat->FirstHit(Previous,Ray.GetSafeNormal(),Ray.Size()/RD_M,&R,Hit)){End=Hit.ImpactPoint;M.Blocked=FVector::Dist(Origin,End)<300;break;}
					Previous=End;
				}
			}
		}
		// One composite diamond: the left and right edges report each hand's
		// readiness independently, brightening from top to bottom without extra rings.
		for(int32 I=0;I<2;++I)
		{
			const auto& M=Marks[I];const float X=Centre.X,Y=Centre.Y,Q=11*S;
			const auto Bright=M.Limited?FLinearColor(1,.46f,.2f,.9f):M.State.Hot || M.Blocked || M.Converging?FLinearColor(1,.72f,.22f,.95f):FLinearColor(.92f,.98f,1,.95f);
			const FLinearColor Dim(.29f,.38f,.43f,.68f),Broken(1,.16f,.12f,.22f),Empty(.5f,.55f,.58f,.28f);
			const FVector2D P[]={FVector2D(X,Y-Q),FVector2D(X+(I==0?-Q:Q),Y),FVector2D(X,Y+Q)};
			const float Cut=Y-Q+2*Q*M.State.Fraction;
			for(int32 K=0;K<2;++K)
			{
				FVector2D A=P[K],B=P[K+1];
				if(!M.State.Broken && !M.State.Empty)Hud.DrawLine(A.X,A.Y,B.X,B.Y,FLinearColor(0,0,0,.7f),3.8f*S);
				Hud.DrawLine(A.X,A.Y,B.X,B.Y,M.State.Broken?Broken:M.State.Empty?Empty:Dim,1.6f*S);
				if(M.State.Broken || M.State.Empty || M.State.Fraction<=0 || (A.Y>Cut && B.Y>Cut))continue;
				if(A.Y>Cut)A=FMath::Lerp(A,B,(Cut-A.Y)/(B.Y-A.Y));
				else if(B.Y>Cut)B=FMath::Lerp(B,A,(Cut-B.Y)/(A.Y-B.Y));
				Hud.DrawLine(A.X,A.Y,B.X,B.Y,Bright,2.1f*S);
			}
		}
		const int32 ActiveIndex=R.Input.bFireR?1:R.Input.bFireL?0:Marks[0].Gun && !Marks[0].State.Broken?0:1;
		const auto& Active=Marks[ActiveIndex];
		if(Active.Gun && !Active.State.Broken)
		{
			FString Limited,Aligning;
			for(int32 I=0;I<2;++I)if(Marks[I].Gun && !Marks[I].State.Broken && Marks[I].Solved)
			{
				const FString Hand=I==0?TEXT("L"):TEXT("R");
				if(Marks[I].Limited)Limited+=(Limited.IsEmpty()?TEXT(""):TEXT("/"))+Hand;
				else if(Marks[I].Converging)Aligning+=(Aligning.IsEmpty()?TEXT(""):TEXT("/"))+Hand;
			}
			const FString Status=FRobotLocale::Tr(Active.Blocked?TEXT("MUZZLE BLOCKED"):!Active.Solved?TEXT("NO BALLISTIC SOLUTION"):!Limited.IsEmpty()?Limited+TEXT(" AIM LIMIT"):!Aligning.IsEmpty()?Aligning+TEXT(" ALIGNING"):FString::Printf(TEXT("%.0f m  /  best use %.0f m"),Active.Distance,Active.Gun->Fit.Def.Range));
			float W=0,H=0;Hud.GetTextSize(Status,W,H,GEngine->GetMediumFont(),FontScale);
			Hud.DrawText(Status,FLinearColor(.7f,.76f,.8f),Centre.X-W*.5f,Centre.Y+42*S,GEngine->GetMediumFont(),FontScale);
		}
	}
}
