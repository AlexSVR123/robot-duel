// Tests actual world traces and native projectile/hitscan damage, not just mesh appearance.
#include "RobotDynamicArmor.h"
#include "RobotWeaponRange.h"
#include "RobotCombat.h"
#include "RobotFx.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/StaticMeshComponent.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FDynamicArmorTest:TSharedFromThis<FDynamicArmorTest>
	{
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<ARobotRangePlate> Target;
		TWeakObjectPtr<ARobotRangeEmitter> Shooter;
		FTimerHandle Timer;int32 Phase=0,Passed=0,Failed=0,Shots=0,PreviousCuts=0,AngleIndex=0;
		float ReadyAt=0,CoreBefore=0,FirstPath=0;bool bQuit=false,bCapture=false;
		FString Dir;TArray<FString> Rows;
		URobotDynamicArmor* Solid()const{return Target.IsValid()?Target->DynamicPlate.Get():nullptr;}
		void Check(bool Good,const FString& Name){Good?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("DYNAMIC_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),*Name);}
		void Capture(const FString& Name){if(bCapture)FScreenshotRequest::RequestScreenshot(Dir/(Name+TEXT(".png")),true,false);}
		void FindActors()
		{
			for(TActorIterator<ARobotRangePlate> I(World.Get());I;++I)if(!I->IsActorBeingDestroyed() && I->DynamicPlate)Target=*I;
			for(TActorIterator<ARobotRangeEmitter> I(World.Get());I;++I)if(!I->IsActorBeingDestroyed())Shooter=*I;
		}
		FVector Origin(float Across=0)const{return Solid()->GetComponentTransform().TransformPosition(FVector(0,Across,0))-FVector(0,800,0);}
		bool Trace(FHitResult& Hit,float Across=0)const{return URobotCombatSubsystem::Get(World.Get())->FirstHit(Origin(Across),FVector(0,1,0),20.f,Shooter.Get(),Hit);}
		void Fire(const TCHAR* Id,float Across=0)
		{
			FRobotShot Shot;Shot.Def=URobotDuelDataSubsystem::D(World.Get()).Weapons.FindChecked(Id);Shot.Pen=Shot.Def.Pen;Shot.Damage=Shot.Def.Damage;Shot.bNoMods=true;
			auto* C=URobotCombatSubsystem::Get(World.Get());
			if(Shot.Def.Speed>0)C->SpawnProjectile(Shooter.Get(),Shot,Origin(Across),FVector(0,1,0));else C->Hitscan(Shooter.Get(),Shot,Origin(Across),FVector(0,1,0));
			++Shots;ReadyAt=World->GetTimeSeconds()+.15f;
		}
		void End()
		{
			World->GetTimerManager().ClearTimer(Timer);
			FFileHelper::SaveStringToFile(TEXT("stage,angle_deg,cuts,path_before_cm,path_after_cm,removed_kg,boolean_ms,collision_ms,volume_error,backer_hp,failed_cuts\n")+FString::Join(Rows,TEXT("\n"))+TEXT("\n"),*(Dir/TEXT("results.csv")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM);
			UE_LOG(LogTemp,Display,TEXT("DYNAMIC_TEST_COMPLETE passed=%d failed=%d csv=%s"),Passed,Failed,*(Dir/TEXT("results.csv")));
			if(bQuit){FTimerHandle Exit;World->GetTimerManager().SetTimer(Exit,[]{FPlatformMisc::RequestExit(false);},.4f,false);}
		}
		void Record(const TCHAR* Stage,int Angle)
		{
			auto* D=Solid();const float After=D->MaterialPath(Origin(),FVector(0,1,0));
			Rows.Add(FString::Printf(TEXT("%s,%d,%d,%.4f,%.4f,%.4f,%.3f,%.3f,%.7f,%.3f,%d"),Stage,Angle,D->Cuts,D->LastPathCm,After,D->RemovedKg,D->LastBooleanMs,D->LastCollisionMs,D->LastConservationError,Target->Torso().Hp,D->FailedCuts));
		}
		void Step()
		{
			if(!World.IsValid() || !Target.IsValid() || !Shooter.IsValid()){Check(false,TEXT("test actors remain valid"));End();return;}
			if(World->GetTimeSeconds()<ReadyAt)return;
			auto* D=Solid();FHitResult Hit;
			if(Phase==0)
			{
				Check(Trace(Hit) && Hit.GetComponent()==D,TEXT("fresh complex triangle collision blocks a native shot"));
				FirstPath=D->MaterialPath(Origin(),FVector(0,1,0));Check(FMath::IsNearlyEqual(FirstPath,8.f,.03f),TEXT("measured untouched solid is 8 cm thick"));
				Capture(TEXT("01-intact"));CoreBefore=Target->Torso().Hp;Fire(TEXT("mg"));Phase=1;return;
			}
			if(Phase==1)
			{
				Check(D->Cuts==1 && D->FailedCuts==0,TEXT("travelling stock MG round excises a real volume"));
				const float After=D->MaterialPath(Origin(),FVector(0,1,0));
				Check(After>0 && After<FirstPath-.1f,TEXT("world-ray remaining thickness decreases after the shallow hit"));
				Check(Trace(Hit) && Hit.GetComponent()==D,TEXT("shallow damage still stops the next ray at surviving metal"));
				Check(Target->Torso().Hp==CoreBefore,TEXT("a stopped first bullet does not damage the backing through intact metal"));
				bool Physics=false;for(AActor* A:D->Fragments)if(IsValid(A))if(auto* P=Cast<UPrimitiveComponent>(A->GetRootComponent()))Physics|=P->IsSimulatingPhysics() && P->GetMass()>0;
				Check(Physics,TEXT("removed metal exists as a massive moving rigid fragment"));
				Check(D->LastConservationError<.002f,TEXT("retained and removed volumes conserve the original solid"));
				Record(TEXT("first_weak_hit"),0);Capture(TEXT("02-shallow-cavity"));PreviousCuts=D->Cuts;Phase=2;ReadyAt=World->GetTimeSeconds()+.25f;return;
			}
			if(Phase==2)
			{
				if(Trace(Hit) && Hit.GetComponent()!=D)
				{
					Check(Hit.GetComponent()==Target->Backer,TEXT("repeated stock MG hits open a real collision hole to the backing"));
					Check(D->MaterialPath(Origin(),FVector(0,1,0))<.01f,TEXT("no solid remains along the breached ray"));
					Record(TEXT("weak_breach"),0);Capture(TEXT("03-repeated-hit-breach"));PreviousCuts=D->Cuts;CoreBefore=Target->Torso().Hp;Fire(TEXT("mg"));Phase=3;return;
				}
				if(Shots>28 || D->FailedCuts){Check(false,TEXT("repeated hits breach within the geometry budget"));Record(TEXT("weak_series_incomplete"),0);Capture(TEXT("03-incomplete-weak-series"));Phase=4;AngleIndex=0;ReadyAt=World->GetTimeSeconds()+.25f;return;}
				Fire(TEXT("mg"));return;
			}
			if(Phase==3)
			{
				Check(Target->Torso().Hp<CoreBefore && D->Cuts==PreviousCuts,TEXT("next travelling round bypasses the missing plate and damages backing normally"));
				Check(Trace(Hit,70) && Hit.GetComponent()==D,TEXT("adjacent untouched material still intercepts the next shot"));
				Check(FMath::IsNearlyEqual(D->MaterialPath(Origin(70),FVector(0,1,0)),8.f,.03f),TEXT("local hole does not weaken distant intact material"));
				Phase=4;AngleIndex=0;
			}
			if(Phase==4)
			{
				const int Angles[]={0,60,75};if(AngleIndex>=3){Capture(TEXT("07-oblique-finished"));End();return;}
				ARobotWeaponRange::Open(World.Get(),{TEXT("dynamic"),TEXT("gauss"),FString::FromInt(Angles[AngleIndex]),TEXT("detail")});FindActors();
				ReadyAt=World->GetTimeSeconds()+.25f;Phase=5;return;
			}
			if(Phase==5){CoreBefore=Target->Torso().Hp;Fire(TEXT("gauss"));Phase=6;return;}
			if(Phase==6)
			{
				const int Angles[]={0,60,75};const int Angle=Angles[AngleIndex];
				Check(D->Cuts==1 && D->ThroughCuts==1 && D->FailedCuts==0,FString::Printf(TEXT("native gauss shot makes a closed-mesh through-cut at %d degrees"),Angle));
				Check(Trace(Hit) && Hit.GetComponent()==Target->Backer,FString::Printf(TEXT("recooked collision admits the next shot at %d degrees"),Angle));
				Check(Target->Torso().Hp<CoreBefore,FString::Printf(TEXT("only residual penetration reaches the backing at %d degrees"),Angle));
				Check(D->LastConservationError<.002f,FString::Printf(TEXT("volume conservation survives oblique cutting at %d degrees"),Angle));
				Record(TEXT("gauss_breach"),Angle);Phase=7;ReadyAt=World->GetTimeSeconds()+.5f;return;
			}
			if(Phase==7)
			{
				const int Angles[]={0,60,75};Capture(FString::Printf(TEXT("%02d-gauss-%d-deg"),4+AngleIndex,Angles[AngleIndex]));
				Phase=8;ReadyAt=World->GetTimeSeconds()+.1f;return;
			}
			if(Phase==8)
			{
				// Explicit cutaway inspection image, separate from the ordinary view.
				// Physics and ballistic collision are identical; only loose debris is hidden.
				for(AActor* A:D->Fragments)if(IsValid(A))A->SetActorHiddenInGame(true);
				const int Angles[]={0,60,75};Capture(FString::Printf(TEXT("inspect-gauss-%d-no-debris"),Angles[AngleIndex]));Phase=9;ReadyAt=World->GetTimeSeconds()+.1f;return;
			}
			if(Phase==9)
			{
				for(AActor* A:D->Fragments)if(IsValid(A))A->SetActorHiddenInGame(false);
				CoreBefore=Target->Torso().Hp;PreviousCuts=D->Cuts;Fire(TEXT("mg"));Phase=10;return;
			}
			if(Phase==10)
			{
				const int Angles[]={0,60,75};const int Angle=Angles[AngleIndex];
				Check(Target->Torso().Hp<CoreBefore && D->Cuts==PreviousCuts,FString::Printf(TEXT("follow-up travelling MG bypasses gauss hole at %d degrees"),Angle));
				Check(Trace(Hit,70) && Hit.GetComponent()==D,FString::Printf(TEXT("adjacent intact armour remains solid at %d degrees"),Angle));
				Record(TEXT("followup_backing_hit"),Angle);++AngleIndex;Phase=4;ReadyAt=World->GetTimeSeconds()+.2f;return;
			}
		}
	};
	TSharedPtr<FDynamicArmorTest> RunningTest;
	void RunDynamicTest(const TArray<FString>& Args,UWorld* W)
	{
		if(!W)return;ARobotWeaponRange::Open(W,{TEXT("dynamic"),TEXT("mg"),TEXT("0"),TEXT("detail")});
		auto T=MakeShared<FDynamicArmorTest>();T->World=W;T->bQuit=Args.Contains(TEXT("quit"));T->bCapture=Args.Contains(TEXT("capture"));
		T->Dir=FPaths::ProjectSavedDir()/TEXT("WeaponRange/dynamic-test");IFileManager::Get().MakeDirectory(*T->Dir,true);T->FindActors();T->ReadyAt=W->GetTimeSeconds()+.8f;
		RunningTest=T;W->GetTimerManager().SetTimer(T->Timer,[T]{T->Step();},.08f,true);
	}
	FAutoConsoleCommandWithWorldAndArgs DynamicTest(TEXT("rd.DynamicArmorTest"),TEXT("Native dynamic-solid integration checks: repeated MG rounds, backing bypass, intact neighbours and oblique gauss cuts. [capture] [quit]."),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunDynamicTest));
}
#endif
