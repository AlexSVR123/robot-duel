#include "RobotFx.h"
#include "RobotArt.h"
#include "RobotCombat.h"
#include "RobotProjectile.h"
#include "RobotPawn.h"
#include "RobotDuelGameMode.h"
#include "RobotModules.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/TextRenderComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FWorldImpactCheck
	{
		TWeakObjectPtr<UWorld> W;FTimerHandle Timer;bool Capture=false,Quit=false;int32 Passed=0,Failed=0,Phase=0;double Ready=0.;FString Dir;
		void Check(bool Good,const TCHAR* Text){Good?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("WORLD_IMPACT_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Text);}
		UStaticMeshComponent* Panel(const FVector& At,const FVector& Size,ERobotImpactSurface Material)
		{
			static const TCHAR* Names[]={TEXT("soil"),TEXT("concrete"),TEXT("brick"),TEXT("wood"),TEXT("metal"),TEXT("glass"),TEXT("asphalt")};
			static const FLinearColor Colors[]={FLinearColor(.27f,.2f,.12f),FLinearColor(.54f,.53f,.5f),FLinearColor(.48f,.19f,.1f),FLinearColor(.39f,.25f,.12f),FLinearColor(.24f,.27f,.3f),FLinearColor(.24f,.38f,.4f),FLinearColor(.09f,.09f,.08f)};
			auto* Actor=W->SpawnActor<AActor>();auto* C=NewObject<UStaticMeshComponent>(Actor);Actor->SetRootComponent(C);Actor->AddInstanceComponent(C);C->SetStaticMesh(FRobotShapes::Cube());C->SetMaterial(0,FRobotArt::Surface(Actor,FRobotSurface(Colors[int32(Material)],Material==ERobotImpactSurface::Metal?.7f:0.f,.88f).Detail(TEXT("Grain"),3.f,.3f)));FRobotFx::TagSurface(C,Names[int32(Material)]);C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);C->SetCollisionObjectType(ECC_WorldStatic);C->SetCollisionResponseToAllChannels(ECR_Block);C->SetCastShadow(false);C->RegisterComponent();C->SetWorldLocation(At);C->SetWorldScale3D(Size);return C;
		}
		void Label(const FString& Text,const FVector& At,float Size=28.f)
		{
			auto* Actor=W->SpawnActor<AActor>();auto* C=NewObject<UTextRenderComponent>(Actor);Actor->SetRootComponent(C);C->SetText(FText::FromString(Text));C->SetWorldSize(Size);C->SetHorizontalAlignment(EHTA_Center);C->SetTextRenderColor(FColor::White);C->RegisterComponent();C->SetWorldLocationAndRotation(At,FRotator(0,180,0));
		}
		void Start()
		{
			auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();G->EnterMenu();G->SetMode(ERobotMatchMode::VsAI);G->SetMapChoice(0);G->StartMatch();G->FinishPerks();G->Countdown=0.f;G->Tick(.016f);G->SetActorTickEnabled(false);
			for(ARobotPawn* R:G->Robots){R->SetActorTickEnabled(false);R->SetActorHiddenInGame(true);R->Place(FVector2D(-5000,R->Team?5000:-5000),0.f);if(auto* C=R->GetController())C->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R)){M->SetComponentTickEnabled(false);for(ARobotDrone* D:M->Drones)if(IsValid(D))D->Destroy();}}
			auto* Combat=URobotCombatSubsystem::Get(W.Get());auto* Host=ARobotFxHost::Get(W.Get());Host->SetActorTickEnabled(false);TArray<FRobotParticle> Gallery;
			static const ERobotImpactSurface Order[]={ERobotImpactSurface::Soil,ERobotImpactSurface::Concrete,ERobotImpactSurface::Brick,ERobotImpactSurface::Wood,ERobotImpactSurface::Metal,ERobotImpactSurface::Asphalt,ERobotImpactSurface::Glass};
			static const TCHAR* Names[]={TEXT("SOIL"),TEXT("CONCRETE"),TEXT("BRICK"),TEXT("WOOD"),TEXT("STEEL"),TEXT("ASPHALT"),TEXT("GLASS")};
			for(int32 Col=0;Col<7;++Col)
			{
				float Flow[3]={};
				for(int32 Row=0;Row<3;++Row)
				{
					Host->Clear();const FVector Centre(0,(Col-3)*420.f,500.f+Row*450.f);auto* C=Panel(Centre,FVector(.1f,3.4f,3.4f),Order[Col]);
					const FVector Contact=Centre-FVector(5,0,0),N(-1,0,0);const float Angle=FMath::DegreesToRadians(Row==0?0.f:Row==1?45.f:75.f);const FVector Incoming(FMath::Cos(Angle),FMath::Sin(Angle),0);
					FHitResult Hit;const FVector Origin=Contact-Incoming*300.f;Check(Combat->FirstHit(Origin,Incoming,4.f,G->Robots[0],Hit) && Hit.GetComponent()==C,TEXT("native ballistic trace reaches the authored surface"));Check(FRobotFx::SurfaceAt(Hit)==Order[Col],TEXT("material recognition is independent of surface angle"));
					FMath::RandInit(8421+Col*17);FRobotShot Shot;Shot.Def=Combat->Data().Weapons.FindChecked(TEXT("mg"));Shot.Def.Ric=0.f;Shot.Def.Speed=250.f;Shot.Damage=30.f;Shot.Pen=20.f;Shot.bNoMods=true;
					auto* Projectile=Combat->SpawnProjectile(G->Robots[0],Shot,Origin,Incoming);for(int32 I=0;I<30 && !Projectile->IsActorBeingDestroyed();++I)Projectile->Tick(.001f);
					Check(Projectile->IsActorBeingDestroyed(),TEXT("actual travelling bullet resolves the environment collision"));
					int32 Solid=0,Dust=0;bool Outside=true,Faceted=true;FVector Sum=FVector::ZeroVector;
					for(const auto& P:Host->ReviewParticles())
					{
						if(P.Look==ERobotFxLook::Smoke)++Dust;
						if(P.Look!=ERobotFxLook::Smoke && P.Look!=ERobotFxLook::Glow){++Solid;Outside&=FVector::DotProduct(P.Vel,N)>=-.001f;Faceted&=Order[Col]==ERobotImpactSurface::Metal || P.Shape==ERobotFxShape::Shard;Sum+=P.Vel.GetSafeNormal();}
						if(P.Look!=ERobotFxLook::Glow || Order[Col]==ERobotImpactSurface::Metal)Gallery.Add(P);
					}
					Flow[Row]=Solid?Sum.Y/Solid:0.f;Check(Solid>=5 && Dust>=2 && Faceted,TEXT("contact creates material fragments and density dust, not only a flash"));Check(Outside,TEXT("all ejected solid material starts outside the contacted face"));
				}
				Check(Flow[2]>Flow[0]+.25f,TEXT("shallow incidence carries substantially more tangential fragment momentum"));Label(Names[Col],FVector(-12,(Col-3)*420.f,1640.f));
			}
			Label(TEXT("0 deg"),FVector(-20,-1550,500));Label(TEXT("45 deg"),FVector(-20,-1550,950));Label(TEXT("75 deg"),FVector(-20,-1550,1400));
			// Collision checks use raised geometry. A hard-coded Z=0 bounce cannot pass.
			Host->Clear();Panel(FVector(-900,2400,450),FVector(5,5,1),ERobotImpactSurface::Concrete);FRobotParticle Fragment;Fragment.Look=ERobotFxLook::Rubble;Fragment.Shape=ERobotFxShape::Shard;Fragment.Size0=Fragment.Size1=FVector(.04f);Fragment.Life=2.f;Fragment.bWorldCollision=true;Fragment.Pos=FVector(-900,2400,600);Fragment.Vel=FVector(0,0,-10);Fragment.Gravity=9.8f;Host->Spawn(Fragment);Host->Tick(.15f);
			Check(Host->ReviewParticles().Num()==1 && Host->ReviewParticles()[0].Pos.Z>=500.f && Host->ReviewParticles()[0].Vel.Z>=0.f,TEXT("solid fragments bounce on an elevated concrete surface"));
			Host->Clear();Panel(FVector(-700,3000,900),FVector(.1f,4,4),ERobotImpactSurface::Concrete);Fragment.Pos=FVector(-900,3000,900);Fragment.Vel=FVector(70,0,0);Fragment.Gravity=0.f;Host->Spawn(Fragment);Host->Tick(.05f);
			Check(Host->ReviewParticles()[0].Pos.X< -700.f && Host->ReviewParticles()[0].Vel.X<0.f,TEXT("fast solid fragments cannot pass through a thin vertical wall"));
			Host->Clear();auto* Visibility=IConsoleManager::Get().FindConsoleVariable(TEXT("rd.BulletTraceVisibility"));const float Saved=Visibility->GetFloat();Visibility->Set(.2f,ECVF_SetByConsole);
			FRobotShot Shot;Shot.Def=Combat->Data().Weapons.FindChecked(TEXT("mg"));Shot.Damage=Shot.Def.Damage;Shot.Pen=Shot.Def.Pen;Shot.Def.Speed=400.f;
			auto* Bullet=Combat->SpawnProjectile(G->Robots[0],Shot,FVector(-1800,0,2500),FVector::ForwardVector);Bullet->Tick(.02f);
			const auto& Data=Bullet->Mesh->GetCustomPrimitiveData().Data;Check(Data.Num()>=4 && FMath::IsNearlyEqual(Data[3],.2f) && !Bullet->Light->IsVisible() && !Bullet->Glow->IsVisible(),TEXT("ordinary bullet has a 20-percent trace without a point light or halo"));
			const FVector TracerVelocity=Bullet->Vel;Check(Bullet->Mesh->GetComponentScale().X<=3.01f && Bullet->Vel.Size()>380.f && Bullet->Shot.Damage==Shot.Damage,TEXT("trace length is bounded while the round retains its actual motion and launch damage"));Bullet->Destroy();
			Visibility->Set(0.f,ECVF_SetByConsole);Bullet=Combat->SpawnProjectile(G->Robots[0],Shot,FVector(-1800,0,2500),FVector::ForwardVector);Bullet->Tick(.02f);Check(Bullet->Mesh->GetCustomPrimitiveData().Data[3]==0.f && Bullet->Vel.Equals(TracerVelocity,.001f),TEXT("zero tracer visibility removes only its visual signal, not velocity"));Bullet->Destroy();Visibility->Set(Saved,ECVF_SetByConsole);
			Host->Clear();FMath::RandInit(754);FHitResult DirtHit;DirtHit.ImpactPoint=FVector(0,0,25);DirtHit.ImpactNormal=FVector::UpVector;
			FRobotFx::WorldImpact(W.Get(),DirtHit,FVector(.6f,0,-.8f),3.f,ERobotImpactSurface::Soil);
			int32 FineDust=0,Chips=0;float Spread=0.f;bool LitDust=true;
			for(const auto& P:Host->ReviewParticles()){if(P.Look==ERobotFxLook::Smoke){++FineDust;Spread=FMath::Max(Spread,P.Size1.X);LitDust&=P.Alpha0>=.5f && P.Shape==ERobotFxShape::Plane;}else if(P.Look==ERobotFxLook::Soil)++Chips;}
			Check(FineDust>=8 && Chips>=14 && Spread>.8f && LitDust,TEXT("even a starter bullet produces a readable dust burst and richer soil fragments"));
			Host->Clear();for(const auto& P:Gallery)Host->Spawn(P);Host->Tick(.045f);Combat->bFighting=false;
			G->SetWatchCam(ERobotWatchCam::Free);auto* Cam=G->FreeInspectionCamera();const FVector Eye(-2250,0,1650),Target(0,0,980);Cam->SetActorLocationAndRotation(Eye,(Target-Eye).Rotation());Cam->GetCameraComponent()->SetFieldOfView(80.f);auto* PC=W->GetFirstPlayerController();PC->SetActorTickEnabled(false);PC->SetViewTarget(Cam);PC->GetHUD()->bShowHUD=false;
			Ready=W->GetRealTimeSeconds()+(Capture?8.:.1);Phase=1;
		}
		void Step()
		{
			if(!W.IsValid() || W->GetRealTimeSeconds()<Ready)return;
			if(Phase==0){Start();return;}
			if(Capture && Phase==1){FScreenshotRequest::RequestScreenshot(Dir/TEXT("world-impacts-early.png"),false,false);Ready=W->GetRealTimeSeconds()+.4;Phase=2;return;}
			if(Capture && Phase==2){ARobotFxHost::Get(W.Get())->Tick(.14f);FScreenshotRequest::RequestScreenshot(Dir/TEXT("world-impacts-dust.png"),false,false);Ready=W->GetRealTimeSeconds()+.4;Phase=3;return;}
			if(Capture && Phase==3)
			{
				auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();auto* C=URobotCombatSubsystem::Get(W.Get());FRobotShot S;S.Def=C->Data().Weapons.FindChecked(TEXT("mg"));S.Def.Speed=400.f;S.Damage=S.Def.Damage;S.Pen=S.Def.Pen;
				for(int32 I=0;I<3;++I){auto* P=C->SpawnProjectile(G->Robots[0],S,FVector(-500,(I-1)*750.f-250.f,1770.f),FVector::RightVector);P->Tick(.01f);P->SetActorTickEnabled(false);}FScreenshotRequest::RequestScreenshot(Dir/TEXT("bullet-traces-20-percent.png"),false,false);Ready=W->GetRealTimeSeconds()+.4;Phase=4;return;
			}
			W->GetTimerManager().ClearTimer(Timer);UE_LOG(LogTemp,Display,TEXT("WORLD_IMPACT_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);if(Quit)FPlatformMisc::RequestExit(false);
		}
	};
	TSharedPtr<FWorldImpactCheck> Active;
	void Run(const TArray<FString>& Args,UWorld* W)
	{
		if(!W)return;auto T=MakeShared<FWorldImpactCheck>();T->W=W;T->Capture=Args.Contains(TEXT("capture"));T->Quit=Args.Contains(TEXT("quit"));T->Ready=W->GetRealTimeSeconds()+.2;T->Dir=FPaths::ProjectSavedDir()/TEXT("WorldImpactReview");IFileManager::Get().MakeDirectory(*T->Dir,true);Active=T;W->GetTimerManager().SetTimer(T->Timer,[T]{T->Step();},.016f,true);
	}
	FAutoConsoleCommandWithWorldAndArgs Test(TEXT("rd.WorldImpactTest"),TEXT("Native projectile contacts on 7 materials at 0/45/75 degrees, fragment collisions and subdued traces. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
