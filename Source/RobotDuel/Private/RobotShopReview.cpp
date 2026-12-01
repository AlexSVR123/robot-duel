#include "RobotDuelGameMode.h"
#include "RobotDuelHUD.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotModules.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FShopReview
	{
		TWeakObjectPtr<UWorld> W;FTimerHandle Timer;int32 Phase=0,Pass=0,Fail=0,CapturedPhase=0;bool Quit=false,Capture=false;double Ready=0.;FString Dir;float TextBefore=1.f;
		FFusionRecipe FusionSteps[3];
		void Check(bool Good,const TCHAR* Label){Good?++Pass:++Fail;UE_LOG(LogTemp,Display,TEXT("SHOP_UI_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Label);}
		void Snap(const TCHAR*){} // the pre-action capture below is kept stable for a rendered frame
		void Step()
		{
			if(!W.IsValid() || W->GetRealTimeSeconds()<Ready)return;auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();auto* PC=Cast<ARobotPlayerController>(W->GetFirstPlayerController());auto* H=Cast<ARobotDuelHUD>(PC->GetHUD());
			if(Capture && Phase>=11 && Phase<=14 && CapturedPhase!=Phase){const TCHAR* Names[]={TEXT("10-fusion-tier-I"),TEXT("11-free-hand-after-fusion"),TEXT("12-fusion-tier-II"),TEXT("13-fusion-tier-III")};FScreenshotRequest::RequestScreenshot(Dir/(FString(Names[Phase-11])+TEXT(".png")),false,false);CapturedPhase=Phase;Ready=W->GetRealTimeSeconds()+.2;return;}
			if(Capture && Phase>=1 && Phase<=9 && CapturedPhase!=Phase)
			{
				const TCHAR* Names[]={TEXT("01-weapons"),TEXT("02-energy"),TEXT("03-modules"),TEXT("04-service"),TEXT("05-salvage"),TEXT("06-settings"),TEXT("07-hangar"),TEXT("08-battle-text-120"),TEXT("09-shop-text-120")};FScreenshotRequest::RequestScreenshot(Dir/(FString(Names[Phase-1])+TEXT(".png")),false,false);CapturedPhase=Phase;Ready=W->GetRealTimeSeconds()+.2;return;
			}
			if(Phase==0)
			{
				G->EnterMenu();G->SetMode(ERobotMatchMode::Team3v3);G->SetMapChoice(3);G->StartMatch();G->Countdown=0.f;G->Tick(.016f);G->SetActorTickEnabled(false);G->War->SetActorTickEnabled(false);G->War->T=10.f;G->War->Sides[0].Credits=10000.f;G->War->bShopOpen=true;G->War->bHangar=false;
				for(ARobotPawn* R:G->Robots){R->SetActorTickEnabled(false);R->Input=FRobotInput();if(auto* C=R->GetController())C->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R))M->SetComponentTickEnabled(false);}G->Robots[0]->Place(G->War->Shops[0],0.f);G->Robots[0]->bSafe=true;PC->SetActorTickEnabled(false);PC->MousePos=FVector2D(-1,-1);TextBefore=H->HudTextScale;H->HudTextScale=1.f;H->ShopAction(TEXT("shop_tab"),0);Ready=W->GetRealTimeSeconds()+(Capture?6.:.2);Phase=1;return;
			}
			if(Phase==1)
			{
				int32 Groups=0,Cards=0;bool Inside=true;int32 Width=0,Height=0;PC->GetViewportSize(Width,Height);for(const auto& B:H->ReviewButtons())if(B.Action.ToString().StartsWith(TEXT("shop_"))){Groups+=B.Action==TEXT("shop_group");Cards+=B.Action==TEXT("shop_select");Inside&=B.Box.Min.X>=0 && B.Box.Min.Y>=0 && B.Box.Max.X<=Width && B.Box.Max.Y<=Height;}
				Check(Groups==5 && Cards>0 && Cards<=8,TEXT("weapons have five real filters and a bounded page of selectable cards"));Check(Inside,TEXT("all catalog controls remain inside the original window/viewport"));Check(!G->War->ShopItems.IsEmpty() && G->War->Sides[0].Lo.Weapons.FindRef(G->War->ShopItems[0].Slot).IsEmpty(),TEXT("opening the catalogue chooses a free hand instead of replacing the starter gun"));Snap(TEXT("01-weapons"));H->ShopAction(TEXT("shop_group"),2);Ready=W->GetRealTimeSeconds()+.4;Phase=2;return;
			}
			if(Phase==2)
			{
				Check(!G->War->ShopItems.IsEmpty() && G->War->ShopItems[0].T==EWarItem::Weapon && URobotDuelDataSubsystem::D(W.Get()).Weapons.FindChecked(G->War->ShopItems[0].Id).IsEnergy(),TEXT("energy filter exposes an actual energy weapon purchase"));Snap(TEXT("02-energy"));const FWarItem Item=G->War->ShopItems[0];const auto OldWeapons=G->War->Sides[0].Lo.Weapons;const float Before=G->War->Sides[0].Credits;const auto Quote=G->War->Buy(0,Item);Check(Quote.bOk && G->War->Sides[0].Credits==Before-Quote.Cost && G->Robots[0]->Loadout.Weapons.FindRef(Item.Slot)==Item.Id,TEXT("catalog item uses the real quote, spends exact credits and fits the chosen mount"));bool Kept=true;for(const auto& K:OldWeapons)Kept&=G->War->Sides[0].Lo.Weapons.FindRef(K.Key)==K.Value;Check(Kept,TEXT("buying into a free hand preserves every previously fitted weapon"));G->Robots[0]->SetActorTickEnabled(false);H->ShopAction(TEXT("shop_tab"),1);Ready=W->GetRealTimeSeconds()+.4;Phase=3;return;
			}
			if(Phase==3){int32 Groups=0;for(const auto& B:H->ReviewButtons())Groups+=B.Action==TEXT("shop_group");Check(Groups==4,TEXT("modules expose passive, active and drone groups"));Snap(TEXT("03-modules"));H->ShopAction(TEXT("shop_tab"),2);Ready=W->GetRealTimeSeconds()+.4;Phase=4;return;}
			if(Phase==4){Snap(TEXT("04-service"));H->ShopAction(TEXT("shop_tab"),3);Ready=W->GetRealTimeSeconds()+.4;Phase=5;return;}
			if(Phase==5){Snap(TEXT("05-salvage"));G->War->bShopOpen=false;PC->bSettingsOpen=true;Ready=W->GetRealTimeSeconds()+.4;Phase=6;return;}
			if(Phase==6){Snap(TEXT("06-settings"));PC->bSettingsOpen=false;G->War->bShopOpen=true;G->War->bHangar=true;Ready=W->GetRealTimeSeconds()+.4;Phase=7;return;}
			if(Phase==7){Snap(TEXT("07-hangar"));G->War->bShopOpen=false;H->HudTextScale=1.2f;Ready=W->GetRealTimeSeconds()+.4;Phase=8;return;}
			if(Phase==8){Snap(TEXT("08-battle-text-120"));G->War->bShopOpen=true;G->War->bHangar=false;H->ShopAction(TEXT("shop_tab"),0);Ready=W->GetRealTimeSeconds()+.4;Phase=9;return;}
			if(Phase==9){Snap(TEXT("09-shop-text-120"));H->HudTextScale=TextBefore;Ready=W->GetRealTimeSeconds()+.4;Phase=10;return;}
			if(Phase==10)
			{
				const auto& D=URobotDuelDataSubsystem::D(W.Get());bool Found=false;
				for(const auto& A:D.Fusions)if(D.Weapons.FindChecked(A.Result).FuseTier==1 && !Found)for(const auto& B:D.Fusions)if((B.A==A.Result || B.B==A.Result) && D.Weapons.FindChecked(B.Result).FuseTier==2 && !Found)for(const auto& C:D.Fusions)if((C.A==B.Result || C.B==B.Result) && D.Weapons.FindChecked(C.Result).FuseTier==3){FusionSteps[0]=A;FusionSteps[1]=B;FusionSteps[2]=C;Found=true;break;}
				Check(Found,TEXT("data contains a complete purchasable fusion progression I to II to III"));if(!Found){Phase=15;return;}
				G->War->Sides[0].Credits=100000.f;Check(G->War->Buy(0,FWarItem::Gun(TEXT("armL"),FusionSteps[0].A)).bOk && G->War->Buy(0,FWarItem::Gun(TEXT("armR"),FusionSteps[0].B)).bOk,TEXT("both first-tier recipe inputs fit the two real hands"));
				G->War->Sides[0].Wl.Add(FusionSteps[0].A,2);G->War->Sides[0].Wl.Add(FusionSteps[0].B,2);G->Robots[0]->SetActorTickEnabled(false);H->ShopAction(TEXT("shop_tab"),4);Ready=W->GetRealTimeSeconds()+.4;Phase=11;return;
			}
			if(Phase==11 || Phase==13 || Phase==14)
			{
				const int32 Step=Phase==11?0:Phase==13?1:2;auto* War=G->War.Get();const auto& D=URobotDuelDataSubsystem::D(W.Get());Check(!War->ShopItems.IsEmpty() && War->ShopItems[0].T==EWarItem::Fuse,TEXT("fusion browser exposes a real purchase only for the equipped recipe"));
				const float Before=War->Sides[0].Credits;const auto Q=War->Buy(0,FWarItem::Fuse());Check(Q.bOk && War->Sides[0].Credits==Before-Q.Cost && War->Sides[0].Lo.Weapons.FindRef(TEXT("armR"))==FusionSteps[Step].Result && !War->Sides[0].Lo.Weapons.Contains(TEXT("armL")),TEXT("fusion consumes both inputs, charges exact credits, places result right and leaves left empty"));
				if(Step==0)Check(Q.Level==URobotDuelDataSubsystem::FusedLevel(D,2,2),TEXT("fusion inherits input MK levels before removing or replacing either weapon"));
				G->Robots[0]->SetActorTickEnabled(false);
				if(Step==0){H->ShopAction(TEXT("shop_tab"),0);Phase=12;}
				else if(Step==1){const auto& Next=FusionSteps[2];const FString Partner=Next.A==FusionSteps[1].Result?Next.B:Next.A;Check(War->Buy(0,FWarItem::Gun(TEXT("armL"),Partner)).bOk,TEXT("the final-tier ingredient fits the freed left hand"));G->Robots[0]->SetActorTickEnabled(false);H->ShopAction(TEXT("shop_tab"),4);Phase=14;}
				else {H->HudTextScale=TextBefore;H->ShopAction(TEXT("shop_slot"),0);Phase=15;}Ready=W->GetRealTimeSeconds()+.4;return;
			}
			if(Phase==12){auto* War=G->War.Get();Check(!War->ShopItems.IsEmpty() && War->ShopItems[0].Slot==TEXT("armL"),TEXT("after fusion the catalogue automatically selects the newly freed left hand"));H->ShopAction(TEXT("shop_slot"),1);Phase=120;Ready=W->GetRealTimeSeconds()+.4;return;}
			if(Phase==120){auto* War=G->War.Get();Check(!War->ShopItems.IsEmpty() && War->ShopItems[0].Slot==TEXT("armR") && !War->Sides[0].Lo.Weapons.FindRef(TEXT("armR")).IsEmpty(),TEXT("an explicit occupied-hand selection overrides automatic empty-hand selection"));const auto& Next=FusionSteps[1];const FString Partner=Next.A==FusionSteps[0].Result?Next.B:Next.A;Check(War->Buy(0,FWarItem::Gun(TEXT("armL"),Partner)).bOk,TEXT("the tier-II partner can be bought without replacing the fused right-hand gun"));G->Robots[0]->SetActorTickEnabled(false);H->ShopAction(TEXT("shop_tab"),4);Ready=W->GetRealTimeSeconds()+.4;Phase=13;return;}
			if(Phase==15)Check(!G->War->ShopItems.IsEmpty() && G->War->ShopItems.Last().T==EWarItem::Fuse && G->War->ShopItems.Last().Slot==TEXT("armL"),TEXT("clicking an empty hand in Fusion keeps the tree open for that assembly target"));
			W->GetTimerManager().ClearTimer(Timer);UE_LOG(LogTemp,Display,TEXT("SHOP_UI_TEST_COMPLETE passed=%d failed=%d"),Pass,Fail);if(Quit)FPlatformMisc::RequestExit(false);
		}
	};
	TSharedPtr<FShopReview> Active;
	void Run(const TArray<FString>& A,UWorld* W){if(!W)return;auto T=MakeShared<FShopReview>();T->W=W;T->Quit=A.Contains(TEXT("quit"));T->Capture=A.Contains(TEXT("capture"));T->Ready=W->GetRealTimeSeconds()+.2;T->Dir=FPaths::ProjectSavedDir()/TEXT("ShopReview");IFileManager::Get().MakeDirectory(*T->Dir,true);Active=T;W->GetTimerManager().SetTimer(T->Timer,[T]{T->Step();},.016f,true);}
	FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.ShopReview"),TEXT("Catalog navigation, real purchase, fixed window size and readable UI capture. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
