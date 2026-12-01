// Rendered integration coverage: crosshair acquisition, marker visibility, panels,
// weapon hover information and the actual canvas transform used for button input.
#include "RobotDuelHUD.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotWar.h"
#include "RobotModules.h"
#include "RobotHitFeedback.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FHudReview
	{
		TWeakObjectPtr<UWorld> World;FTimerHandle Timer;int32 Phase=0,Passed=0,Failed=0,Shot=0;
		bool Quit=false,Capture=false;int32 CapturedPhase=-1;double Ready=0;FString Dir;TObjectPtr<ACameraActor> Camera;
		TWeakObjectPtr<ARobotPawn> First,Second;float OldTextScale=1.f;
		ARobotDuelGameMode* G()const{return World->GetAuthGameMode<ARobotDuelGameMode>();}
		ARobotPlayerController* PC()const{return Cast<ARobotPlayerController>(World->GetFirstPlayerController());}
		ARobotDuelHUD* H()const{return Cast<ARobotDuelHUD>(PC()->GetHUD());}
		void Check(bool Ok,const TCHAR* Label){Ok?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("HUD_REVIEW_TEST %s: %s"),Ok?TEXT("PASS"):TEXT("FAIL"),Label);}
		void Snap(const TCHAR*){} // Capture before changing state, not at the end of a mutation frame.
		void Next(int32 P,double Delay=.35){Phase=P;Ready=World->GetRealTimeSeconds()+Delay;}
		void Quiet()
		{
			G()->SetActorTickEnabled(false);if(G()->War)G()->War->SetActorTickEnabled(false);
			for(ARobotPawn* R:G()->Robots){R->SetActorTickEnabled(false);R->Input=FRobotInput();if(auto* C=R->GetController())C->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R))M->SetComponentTickEnabled(false);R->bSafe=false;}
			PC()->SetActorTickEnabled(false);
		}
		void Aim(ARobotPawn* R)
		{
			const FVector To=R?R->TorsoPos():First->TorsoPos()+FVector(0,0,10000);
			const FVector Eye=First->TorsoPos()+FVector(-1600,0,600);
			Camera->SetActorLocationAndRotation(Eye,(To-Eye).Rotation());
			PC()->SetViewTarget(Camera);PC()->PlayerCameraManager->UpdateCamera(.016f);PC()->PlayerTick(.016f);
		}
		void ButtonsMatch()
		{
			const auto& Space=H()->ReviewCanvasInput();bool Good=Space.bValid;int32 Compared=0,OldWrong=0;
			for(const auto& B:H()->ReviewButtons())if(B.bEnabled)
			{
				const FVector2D Center=B.Box.GetCenter(),Raw=Center+Space.Origin;FVector2D Local;
				const auto* Expected=H()->ButtonAt(Center);if(!Expected)continue;
				Good&=Space.Map(Raw,Local) && Local.Equals(Center,.01) && H()->ButtonAt(Local)==Expected;++Compared;
				OldWrong+=H()->ButtonAt(Raw)!=Expected;
			}
			Check(Good && Compared>=6,TEXT("rendered control centers map back to their exact button through the actual canvas origin"));
			if(Space.Origin.Size()>10.)Check(OldWrong>0,TEXT("the regression fixture reproduces the old raw-coordinate hit-test error"));
		}
		bool Hover(const ARobotPawn* R)
		{
			for(const auto& Area:H()->ReviewWeaponRegions())if(Area.Robot.Get()==R){H()->ReviewMouse=Area.Box.GetCenter();return true;}return false;
		}
		void Step()
		{
			if(!World.IsValid() || World->GetRealTimeSeconds()<Ready)return;
			if(Capture && Phase>=1 && Phase<=7 && CapturedPhase!=Phase)
			{
				const TCHAR* Names[]={TEXT("01-pilot-target"),TEXT("02-own-weapon-hover"),TEXT("03-enemy-weapon-hover"),TEXT("04-target-switched"),TEXT("05-no-target"),TEXT("06-spectator-all-pins"),TEXT("07-spectator-full-window")};
				FScreenshotRequest::RequestScreenshot(Dir/(FString(Names[Phase-1])+TEXT(".png")),false,false);CapturedPhase=Phase;Ready=World->GetRealTimeSeconds()+.15;return;
			}
			if(Phase==0)
			{
				G()->EnterMenu();G()->SetMode(ERobotMatchMode::Team3v3);G()->SetMapChoice(0);G()->StartMatch();G()->FinishPerks();G()->Countdown=0;G()->Tick(.016f);Quiet();
				First=G()->Robots[1];Second=G()->Robots[3];
				// An open strip outside the arena obstacles keeps target acquisition deterministic.
				int32 I=0;for(ARobotPawn* R:G()->Robots){R->Place(FVector2D((I%2)*2400.f,(I/2)*950.f-12000.f),I%2?PI:0.f);++I;}
				Camera=World->SpawnActor<ACameraActor>();Camera->GetCameraComponent()->SetConstraintAspectRatio(true);Camera->GetCameraComponent()->SetAspectRatio(2.4f);Camera->GetCameraComponent()->SetFieldOfView(72.f);
				Aim(First.Get());G()->MatchTime=10;URobotCombatSubsystem::Get(World.Get())->LogLines.Reset();OldTextScale=H()->HudTextScale;H()->HudTextScale=1.2f;Next(1,Capture?3.:.4);return;
			}
			if(Phase==1)
			{
				Check(PC()->TargetedEnemy()==First.Get(),TEXT("a real camera trace acquires the first enemy robot"));
				Check(H()->ReviewEnemyPanel(G())==First.Get(),TEXT("enemy health panel uses the crosshair target"));
				const auto Pins=H()->ReviewPinnedRobots();Check(Pins.Num()==3 && Pins.Contains(First.Get()) && !Pins.Contains(G()->Robots[0]),TEXT("pilot view marks exactly two teammates plus the targeted enemy, excluding self"));
				Check(H()->ReviewCanvasInput().Origin.Y>10.,TEXT("wide camera creates a real letterboxed HUD regression case"));ButtonsMatch();
				FVector2D Dummy;Check(!H()->ReviewCanvasInput().Map(FVector2D(10,0),Dummy),TEXT("black-bar input cannot activate a button"));
				Snap(TEXT("01-pilot-target"));Check(Hover(G()->Robots[0]),TEXT("own robot exposes a hover area over its weapon row"));
				auto* Feed=URobotCombatSubsystem::Get(World.Get());Feed->LogLines.Reset();
				Feed->Log(TEXT("Enemy pickup should be hidden"),First->TeamColor,1,true);
				Feed->Log(TEXT("Allied pickup"),G()->Robots[0]->TeamColor,0,true);
				Feed->Log(TEXT("Blue 1 > Red 1"),G()->Robots[0]->TeamColor);
				Next(2);return;
			}
			if(Phase==2)
			{
				const auto& Feed=H()->ReviewFeedMessages();Check(Feed.Contains(TEXT("Allied pickup")) && Feed.Contains(TEXT("Blue 1 > Red 1")) && !Feed.Contains(TEXT("Enemy pickup should be hidden")),TEXT("rendered event feed retains allied pickups and kills while hiding enemy pickups"));
				const auto& Info=H()->ReviewTooltip();Check(Info.Contains(G()->Robots[0]->RobotName) && Info.Contains(TEXT("Damage")) && Info.Contains(TEXT("Penetration")) && Info.Contains(TEXT("Nominal DPS")) && Info.Contains(TEXT("Heat")),TEXT("hovering the own weapon row renders fitted weapon stats and live heat"));
				Snap(TEXT("02-own-weapon-hover"));Check(Hover(First.Get()),TEXT("target enemy exposes hover areas for its displayed weapons"));Next(3);return;
			}
			if(Phase==3)
			{
				Check(H()->ReviewTooltip().Contains(First->RobotName) && H()->ReviewTooltip().Contains(First->Weapons[0].Fit.Def.Name),TEXT("enemy hover tooltip belongs to the actual displayed target"));
				Snap(TEXT("03-enemy-weapon-hover"));H()->ReviewMouse.Reset();Aim(Second.Get());Next(4);return;
			}
			if(Phase==4)
			{
				Check(PC()->TargetedEnemy()==Second.Get() && H()->ReviewEnemyPanel(G())==Second.Get(),TEXT("aiming at another enemy switches its health panel"));
				const auto Pins=H()->ReviewPinnedRobots();Check(Pins.Num()==3 && Pins.Contains(Second.Get()) && !Pins.Contains(First.Get()),TEXT("target switch removes the previous enemy pin"));
				Snap(TEXT("04-target-switched"));Aim(nullptr);Next(5);return;
			}
			if(Phase==5)
			{
				Check(!PC()->TargetedEnemy() && !H()->ReviewEnemyPanel(G()),TEXT("aiming away clears enemy selection instead of showing an unrelated opponent"));
				Check(H()->ReviewPinnedRobots().Num()==2,TEXT("with no target only teammates retain pins in battle"));
				Snap(TEXT("05-no-target"));G()->Mode=ERobotMatchMode::Watch;Camera->GetCameraComponent()->SetAspectRatio(.9f);
				Camera->SetActorLocationAndRotation(FVector(-1800,-13300,3300),FRotator(-25,38,0));PC()->PlayerCameraManager->UpdateCamera(.016f);Next(6);return;
			}
			if(Phase==6)
			{
				Check(H()->ReviewPinnedRobots().Num()==6,TEXT("spectator mode marks every living robot on both teams"));
				Check(H()->ReviewCanvasInput().Origin.X>10.,TEXT("portrait camera creates a real pillarbox regression case"));ButtonsMatch();
				TArray<UInstancedStaticMeshComponent*> Meshes;H()->GetComponents(Meshes);bool Safe=true;int32 Count=0;for(auto* M:Meshes)if(M->ComponentHasTag(TEXT("RobotOverheadPin"))){++Count;Safe&=M->GetCollisionEnabled()==ECollisionEnabled::NoCollision && !M->CastShadow;}
				Check(Safe && Count==24,TEXT("six reusable 3D pins use collision-free shadow-free primitives"));
				Snap(TEXT("06-spectator-all-pins"));Camera->GetCameraComponent()->SetConstraintAspectRatio(false);PC()->PlayerCameraManager->UpdateCamera(.016f);Next(7);return;
			}
			if(Phase==7)
			{
				Check(H()->ReviewCanvasInput().Origin.IsNearlyZero(),TEXT("unconstrained camera uses the full viewport with no artificial scaling"));ButtonsMatch();
				Snap(TEXT("07-spectator-full-window"));
				// Confirm the heartbeat has a strong beat, a smaller second beat and a complete fade.
				FRobotHitSignal S;S.Started=10;S.Strength=1;S.Serial=1;
				Check(FRobotHitFeedback::Sample(S,10.045).Beat>.95 && FRobotHitFeedback::Sample(S,10.11).Beat<.2 && FRobotHitFeedback::Sample(S,10.17).Beat>.55 && FRobotHitFeedback::Sample(S,10.5).Opacity==0,TEXT("confirmed-hit pulse has two beats and fully disappears"));
				G()->Mode=ERobotMatchMode::Team3v3;Aim(First.Get());
				const auto Before=FRobotHitFeedback::Signal(G()->Robots[0]).Serial;auto* Combat=URobotCombatSubsystem::Get(World.Get());
				const FVector To=First->TorsoPos(),O=To+FVector(-1000,0,0);FRobotShot ShotDef;ShotDef.Def=First->Weapons[0].Fit.Def;ShotDef.Damage=30;ShotDef.Pen=100;
				Combat->Hitscan(G()->Robots[0],ShotDef,O,(To-O).GetSafeNormal());
				Check(FRobotHitFeedback::Signal(G()->Robots[0]).Serial>Before,TEXT("an actual hostile armor hit confirms player crosshair feedback"));
				const auto Hit=FRobotHitFeedback::Signal(G()->Robots[0]).Serial;Combat->Hitscan(G()->Robots[0],ShotDef,O,FVector::UpVector);
				Check(FRobotHitFeedback::Signal(G()->Robots[0]).Serial==Hit,TEXT("a missed shot does not pulse the crosshair"));
				First->bDead=true;Aim(First.Get());
				Next(8);return;
			}
			if(Phase==8)
			{
				Check(!PC()->bAimOnEnemy && !PC()->TargetedEnemy() && !G()->Robots[0]->AimTarget.Robot.IsValid(),TEXT("aiming at a physical wreck never restores a red crosshair, enemy target or weapon lock"));
				Check(!H()->ReviewPinnedRobots().Contains(First.Get()),TEXT("the destroyed target loses its live HUD pin"));
				H()->HudTextScale=OldTextScale;H()->ReviewMouse.Reset();G()->EnterMenu();Next(9);return;
			}
			Check(H()->ReviewPinnedRobots().IsEmpty(),TEXT("returning to the menu removes all combat pins"));
			World->GetTimerManager().ClearTimer(Timer);if(Camera)Camera->Destroy();
			UE_LOG(LogTemp,Display,TEXT("HUD_REVIEW_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);if(Quit)FPlatformMisc::RequestExit(false);
		}
	};
	TSharedPtr<FHudReview> Active;
	void Run(const TArray<FString>& Args,UWorld* W)
	{
		if(!W)return;auto T=MakeShared<FHudReview>();T->World=W;T->Quit=Args.Contains(TEXT("quit"));T->Capture=Args.Contains(TEXT("capture"));T->Dir=FPaths::ProjectSavedDir()/TEXT("HudReview");IFileManager::Get().MakeDirectory(*T->Dir,true);T->Ready=W->GetRealTimeSeconds()+.2;Active=T;W->GetTimerManager().SetTimer(T->Timer,[T]{T->Step();},.016f,true);
	}
	FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.HudReview"),TEXT("Rendered pin, target panel, weapon hover and canvas hit-test integration checks. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
