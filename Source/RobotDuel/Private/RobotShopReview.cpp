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
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/DateTime.h"
#include "Misc/Guid.h"
#include "Misc/FileHelper.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FShopReview
	{
		TWeakObjectPtr<UWorld> W;FTimerHandle Timer;int32 Phase=-20,Pass=0,Fail=0,CapturedPhase=0;bool Quit=false,Capture=false;double Ready=0.;FString Dir;float TextBefore=1.f;
		FString LanguageBefore;float OpeningWallet=0.f;FRobotLoadout OpeningLoadout;int32 Choice=0,AllCards=0;TArray<int32> ChoiceTokens;
		TArray<FString> Images;
		FFusionRecipe FusionSteps[3];
		void Check(bool Good,const TCHAR* Label){Good?++Pass:++Fail;UE_LOG(LogTemp,Display,TEXT("SHOP_UI_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Label);}
		void Picture(const TCHAR* Name){const FString File=Dir/(FString(Name)+TEXT(".png"));Images.Add(File);FScreenshotRequest::RequestScreenshot(File,false,false);}
		void Snap(const TCHAR*){} // the pre-action capture below is kept stable for a rendered frame
		void Step()
		{
			if(!W.IsValid() || W->GetRealTimeSeconds()<Ready)return;auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();auto* PC=Cast<ARobotPlayerController>(W->GetFirstPlayerController());auto* H=PC?Cast<ARobotDuelHUD>(PC->GetHUD()):nullptr;if(!G || !PC || !H)return;
			if(Capture && (Phase==-19 || Phase==-18 || Phase==-13) && CapturedPhase!=Phase)
			{
				const TCHAR* Name=Phase==-19?TEXT("00-start-english"):Phase==-18?TEXT("00-start-russian"):TEXT("00-affordable-filter");Picture(Name);CapturedPhase=Phase;Ready=W->GetRealTimeSeconds()+.2;return;
			}
			if(Phase==-20)
			{
				LanguageBefore=FRobotLocale::Language();FRobotLocale::SetLanguage(TEXT("en"));G->EnterMenu();G->SetMode(ERobotMatchMode::Team3v3);G->SetMapChoice(3);G->StartMatch();G->SetActorTickEnabled(false);G->War->SetActorTickEnabled(false);
				for(ARobotPawn* R:G->Robots)if(R){R->SetActorTickEnabled(false);R->Input=FRobotInput();if(auto* C=R->GetController())C->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R))M->SetComponentTickEnabled(false);}
				PC->SetActorTickEnabled(false);PC->MousePos=FVector2D(-1,-1);TextBefore=H->HudTextScale;H->HudTextScale=1.f;G->War->bShopOpen=true;G->War->bHangar=false;H->ShopAction(TEXT("shop_tab"),5);
				OpeningWallet=G->War->Sides[0].Credits;OpeningLoadout=G->War->Sides[0].Lo;
				Check(OpeningWallet==URobotDuelDataSubsystem::D(W.Get()).War.OpeningCredits,TEXT("fresh participant receives the configured opening budget without fixture money"));
				Check(G->War->OpeningPurchasePhase() && G->War->CanUseArmory(G->Robots[0]),TEXT("opening armory is usable at the team's base during preparation"));
				Ready=W->GetRealTimeSeconds()+(Capture?6.:.4);Phase=-19;return;
			}
			if(Phase==-19 || Phase==-18)
			{
				ChoiceTokens.Reset();int32 Save=0;bool Inside=true;int32 Width=0,Height=0;PC->GetViewportSize(Width,Height);
				for(const auto& B:H->ReviewButtons()){if(B.Action==TEXT("shop_start_pick"))ChoiceTokens.Add(B.Arg);Save+=B.Action==TEXT("closeshop");Inside&=B.Box.Min.X>=0 && B.Box.Min.Y>=0 && B.Box.Max.X<=Width && B.Box.Max.Y<=Height;}
				Check(ChoiceTokens.Num()==4 && Save>=2,TEXT("starter page has four real item navigation actions and an explicit save/close action"));Check(Inside,TEXT("starter controls stay inside the viewport in both supported languages"));
				Check(G->War->Sides[0].Credits==OpeningWallet && G->War->Sides[0].Lo.Weapons.OrderIndependentCompareEqual(OpeningLoadout.Weapons),TEXT("viewing the opening page does not buy equipment or consume the budget"));
				if(Phase==-19){FRobotLocale::SetLanguage(TEXT("ru"));Phase=-18;}else{FRobotLocale::SetLanguage(TEXT("en"));Choice=0;Phase=-17;}Ready=W->GetRealTimeSeconds()+.4;return;
			}
			if(Phase==-17)
			{
				ChoiceTokens.Reset();for(const auto& B:H->ReviewButtons())if(B.Action==TEXT("shop_start_pick"))ChoiceTokens.Add(B.Arg);
				Check(ChoiceTokens.IsValidIndex(Choice),TEXT("each recommendation retains a valid rendered navigation token"));
				if(ChoiceTokens.IsValidIndex(Choice))H->ShopAction(TEXT("shop_start_pick"),ChoiceTokens[Choice]);Phase=-16;Ready=W->GetRealTimeSeconds()+.4;return;
			}
			if(Phase==-16)
			{
				const TCHAR* Expected[]={TEXT("mg"),TEXT("scatter"),TEXT("laser"),TEXT("coolant")};
				bool Found=false,Empty=true;for(const auto& Item:G->War->ShopItems)if(Item.Id==Expected[Choice]){Found=true;if(Item.T==EWarItem::Weapon)Empty&=G->War->Sides[0].Lo.Weapons.FindRef(Item.Slot).IsEmpty();}
				Check(Found && Empty,TEXT("recommendation opens an ordinary purchase for the requested item, selecting an empty weapon hand"));
				Check(G->War->Sides[0].Credits==OpeningWallet && G->War->Sides[0].Lo.Weapons.OrderIndependentCompareEqual(OpeningLoadout.Weapons) && G->War->Sides[0].Lo.Modules==OpeningLoadout.Modules,TEXT("recommendation navigation cannot silently purchase, replace or fit a module"));
				H->ShopAction(TEXT("shop_tab"),5);++Choice;Phase=Choice<4?-17:-15;Ready=W->GetRealTimeSeconds()+.4;return;
			}
			if(Phase==-15)
			{
				int32 Close=0;for(const auto& B:H->ReviewButtons())Close+=B.Action==TEXT("closeshop");Check(Close>=2,TEXT("the save card uses the existing close-shop action"));
				G->War->CloseShop();Check(!G->War->bShopOpen && G->War->Sides[0].Credits==OpeningWallet && G->War->Sides[0].Lo.Weapons.OrderIndependentCompareEqual(OpeningLoadout.Weapons),TEXT("the shared save/close handler retains all credits and existing equipment"));
				G->War->bShopOpen=true;G->War->Sides[0].Credits=75.f;H->ShopAction(TEXT("shop_tab"),0);Phase=-14;Ready=W->GetRealTimeSeconds()+.4;return;
			}
			if(Phase==-14)
			{
				AllCards=0;for(const auto& B:H->ReviewButtons())AllCards+=B.Action==TEXT("shop_select");Check(AllCards>0,TEXT("unaffordable weapons remain discoverable when the budget filter is off"));
				H->ShopAction(TEXT("shop_affordable"),0);Phase=-13;Ready=W->GetRealTimeSeconds()+.4;return;
			}
			if(Phase==-13)
			{
				int32 Cards=0,Reset=0;for(const auto& B:H->ReviewButtons()){Cards+=B.Action==TEXT("shop_select");Reset+=B.Action==TEXT("shop_affordable");}
				Check(Cards==0 && Reset>=2,TEXT("low-budget filtering removes unaffordable cards and exposes a clear reset action"));
				H->ShopAction(TEXT("shop_affordable"),0);Phase=-12;Ready=W->GetRealTimeSeconds()+.4;return;
			}
			if(Phase==-12)
			{
				int32 Cards=0;for(const auto& B:H->ReviewButtons())Cards+=B.Action==TEXT("shop_select");Check(Cards==AllCards,TEXT("turning the budget filter off restores the same catalog page"));
				G->War->Sides[0].Credits=OpeningWallet;H->HudTextScale=TextBefore;FRobotLocale::SetLanguage(LanguageBefore);Phase=0;Ready=W->GetRealTimeSeconds()+.2;return;
			}
			if(Capture && Phase>=11 && Phase<=14 && CapturedPhase!=Phase){const TCHAR* Names[]={TEXT("10-fusion-tier-I"),TEXT("11-free-hand-after-fusion"),TEXT("12-fusion-tier-II"),TEXT("13-fusion-tier-III")};Picture(Names[Phase-11]);CapturedPhase=Phase;Ready=W->GetRealTimeSeconds()+.2;return;}
			if(Capture && Phase>=1 && Phase<=9 && CapturedPhase!=Phase)
			{
				const TCHAR* Names[]={TEXT("01-weapons"),TEXT("02-energy"),TEXT("03-modules"),TEXT("04-service"),TEXT("05-salvage"),TEXT("06-settings"),TEXT("07-hangar"),TEXT("08-battle-text-120"),TEXT("09-shop-text-120")};Picture(Names[Phase-1]);CapturedPhase=Phase;Ready=W->GetRealTimeSeconds()+.2;return;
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
			for(const auto& File:Images)Check(IFileManager::Get().FileExists(*File),TEXT("requested screenshot exists in this unique review run"));
			W->GetTimerManager().ClearTimer(Timer);FRobotLocale::SetLanguage(LanguageBefore);UE_LOG(LogTemp,Display,TEXT("SHOP_UI_TEST_COMPLETE passed=%d failed=%d images=%d"),Pass,Fail,Images.Num());if(Quit)FPlatformMisc::RequestExit(false);
		}
	};
	TSharedPtr<FShopReview> Active;
	void Run(const TArray<FString>& A,UWorld* W)
	{
		if(!W || W->GetNetMode()!=NM_Standalone || (Active && Active->Timer.IsValid()))return;
		FString Profile;if(!FParse::Value(FCommandLine::Get(),TEXT("RDProfileDir="),Profile) || Profile.IsEmpty())
		{UE_LOG(LogTemp,Error,TEXT("SHOP_UI_TEST_REJECTED: launch an offline disposable process with -RDProfileDir=<scratch directory>"));return;}
		auto T=MakeShared<FShopReview>();T->W=W;T->Quit=A.Contains(TEXT("quit"));T->Capture=A.Contains(TEXT("capture"));T->Ready=W->GetRealTimeSeconds()+.2;
		const FString Root=FPaths::ProjectSavedDir()/TEXT("ShopReview");T->Dir=Root/(FDateTime::UtcNow().ToString(TEXT("%Y%m%d-%H%M%S"))+TEXT("-")+FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8));
		IFileManager::Get().MakeDirectory(*T->Dir,true);FFileHelper::SaveStringToFile(T->Dir,*(Root/TEXT("latest.txt")));UE_LOG(LogTemp,Display,TEXT("SHOP_UI_TEST_START dir=%s physical_input=0 online=0 explicit_profile_dir=1"),*T->Dir);Active=T;
		W->GetTimerManager().SetTimer(T->Timer,[T]{T->Step();},.016f,true);
	}
	FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.ShopReview"),TEXT("Opening choices, catalog navigation and real purchases; requires offline disposable -RDProfileDir=. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
