#include "RobotDuelHUD.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotModules.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "TimerManager.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
	struct FIngredientReview
	{
		TWeakObjectPtr<UWorld> W;FTimerHandle Timer;int32 Phase=0,Passed=0,Failed=0,Recipe=-1,Duplicate=-1,Parent=-1,Child=-1,ChildPart=0,Price=0;
		bool Quit=false,Capture=false;int32 CapturedPhase=-1;double Ready=0;float Wallet=0;FString Dir,A,B;
		ARobotDuelGameMode* G()const{return W->GetAuthGameMode<ARobotDuelGameMode>();}
		ARobotWar* War()const{return G()->War;}
		ARobotDuelHUD* H()const{return Cast<ARobotDuelHUD>(W->GetFirstPlayerController()->GetHUD());}
		void Check(bool Ok,const TCHAR* Label){Ok?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("INGREDIENT_TEST %s: %s"),Ok?TEXT("PASS"):TEXT("FAIL"),Label);}
		void Next(int32 P){Phase=P;Ready=W->GetRealTimeSeconds()+.35;}
		void Snap(const TCHAR*){}
		void Freeze(){G()->SetActorTickEnabled(false);War()->SetActorTickEnabled(false);for(ARobotPawn* R:G()->Robots){R->SetActorTickEnabled(false);if(auto* C=R->GetController())C->SetActorTickEnabled(false);if(auto* M=URobotModuleComponent::Of(R))M->SetComponentTickEnabled(false);}War()->Commander(0)->bSafe=true;}
		void ClearHands(){War()->Sides[0].Lo.Weapons.Reset();War()->SwapRobot(0,false,true);Freeze();}
		bool HasAction(FName Action,int32 Arg)const{for(const auto& Button:H()->ReviewButtons())if(Button.Action==Action && Button.Arg==Arg)return true;return false;}
		void Step()
		{
			if(!W.IsValid() || W->GetRealTimeSeconds()<Ready)return;
			if(Capture && CapturedPhase!=Phase)
			{
				const TCHAR* Name=Phase==1?TEXT("01-missing-ingredients"):Phase==2?TEXT("02-one-ingredient"):Phase==5?TEXT("03-ready-to-fuse"):Phase==7?TEXT("04-duplicate-ready"):Phase==8?TEXT("05-insufficient-funds"):Phase==10?TEXT("06-nested-recipe"):nullptr;
				if(Name){FScreenshotRequest::RequestScreenshot(Dir/(FString(Name)+TEXT(".png")),false,false);CapturedPhase=Phase;Ready=W->GetRealTimeSeconds()+.15;return;}
			}
			const auto& D=URobotDuelDataSubsystem::D(W.Get());
			if(Phase==0)
			{
				for(int32 I=0;I<D.Fusions.Num();++I){const auto& F=D.Fusions[I];if(Recipe<0 && F.A!=F.B && F.A!=TEXT("mg") && F.B!=TEXT("mg") && D.War.Prices.Weapons.Contains(F.A) && D.War.Prices.Weapons.Contains(F.B))Recipe=I;if(Duplicate<0 && F.A==F.B && D.War.Prices.Weapons.Contains(F.A))Duplicate=I;
					for(int32 P=0;P<2 && Parent<0;++P){const FString Id=P?F.B:F.A;if(D.War.Prices.Weapons.Contains(Id))continue;for(int32 J=0;J<D.Fusions.Num();++J)if(D.Fusions[J].Result==Id){Parent=I;Child=J;ChildPart=P;break;}}}
				Check(Recipe>=0 && Duplicate>=0 && Parent>=0,TEXT("real data contains ordinary, duplicate and nested recipes"));if(Recipe<0 || Duplicate<0 || Parent<0){Next(99);return;}
				G()->EnterMenu();G()->SetMode(ERobotMatchMode::Team3v3);G()->SetMapChoice(3);G()->StartMatch();G()->Countdown=0;G()->Tick(.016f);War()->T=10;War()->Sides[0].Credits=100000;War()->bShopOpen=true;War()->bHangar=false;War()->bWatch=false;Freeze();
				ClearHands();War()->Sides[0].Lo.Weapons.Add(TEXT("armL"),TEXT("mg"));War()->SwapRobot(0,false,true);Freeze();H()->HudTextScale=1.2f;H()->ShopAction(TEXT("shop_recipe_open"),Recipe);A=D.Fusions[Recipe].A;B=D.Fusions[Recipe].B;Next(1);return;
			}
			if(Phase==1)
			{
				Check(HasAction(TEXT("shop_ingredient_open"),Recipe*2) && HasAction(TEXT("shop_ingredient_buy"),Recipe*2),TEXT("recipe renders a real ingredient link and direct buy button"));Snap(TEXT("01-missing-ingredients"));Wallet=War()->Sides[0].Credits;Price=War()->Quote(0,FWarItem::Gun(TEXT("armR"),A)).Cost;H()->ShopAction(TEXT("shop_ingredient_buy"),Recipe*2);Freeze();Next(2);return;
			}
			if(Phase==2)
			{
				Check(War()->Sides[0].Lo.Weapons.FindRef(TEXT("armR"))==A && War()->Sides[0].Lo.Weapons.FindRef(TEXT("armL"))==TEXT("mg") && War()->Sides[0].Credits==Wallet-Price,TEXT("direct purchase uses the empty hand, preserves the starter gun and charges exact quote"));Snap(TEXT("02-one-ingredient"));H()->ShopAction(TEXT("shop_ingredient_open"),Recipe*2);Next(3);return;
			}
			if(Phase==3)
			{
				Check(!War()->ShopItems.IsEmpty() && War()->ShopItems[0].Id==A && HasAction(TEXT("shop_recipe_back"),0),TEXT("ingredient name opens the correct catalog weapon with a return link"));H()->ShopAction(TEXT("shop_recipe_back"),0);Next(4);return;
			}
			if(Phase==4)
			{
				Check(HasAction(TEXT("shop_ingredient_buy"),Recipe*2+1),TEXT("back returns to the parent recipe"));Wallet=War()->Sides[0].Credits;Price=War()->Quote(0,FWarItem::Gun(TEXT("armL"),B)).Cost;H()->ShopAction(TEXT("shop_ingredient_buy"),Recipe*2+1);Freeze();Next(5);return;
			}
			if(Phase==5)
			{
				Check(War()->Sides[0].Lo.Weapons.FindRef(TEXT("armR"))==A && War()->Sides[0].Lo.Weapons.FindRef(TEXT("armL"))==B && War()->Sides[0].Credits==Wallet-Price,TEXT("second ingredient replaces the unrelated gun and preserves the matching ingredient"));Snap(TEXT("03-ready-to-fuse"));Wallet=War()->Sides[0].Credits;H()->ShopAction(TEXT("shop_ingredient_buy"),Recipe*2);Check(War()->Sides[0].Credits==Wallet,TEXT("clicking an already fitted ingredient cannot buy a redundant copy"));
				const auto Q=War()->Buy(0,FWarItem::Fuse());Check(Q.bOk && War()->Sides[0].Lo.Weapons.FindRef(TEXT("armR"))==D.Fusions[Recipe].Result && !War()->Sides[0].Lo.Weapons.Contains(TEXT("armL")),TEXT("purchased recipe inputs fuse through the actual transaction and free the left hand"));ClearHands();H()->ShopAction(TEXT("shop_recipe_open"),Duplicate);H()->ShopAction(TEXT("shop_ingredient_buy"),Duplicate*2);Freeze();Next(6);return;
			}
			if(Phase==6)
			{
				const FString Id=D.Fusions[Duplicate].A;Check(War()->Sides[0].Lo.Weapons.FindRef(TEXT("armL"))==Id && War()->Sides[0].Lo.Weapons.FindRef(TEXT("armR")).IsEmpty(),TEXT("one duplicate ingredient occupies exactly one hand"));H()->ShopAction(TEXT("shop_ingredient_buy"),Duplicate*2+1);Freeze();Next(7);return;
			}
			if(Phase==7)
			{
				const FString Id=D.Fusions[Duplicate].A;Check(War()->Sides[0].Lo.Weapons.FindRef(TEXT("armL"))==Id && War()->Sides[0].Lo.Weapons.FindRef(TEXT("armR"))==Id,TEXT("a duplicate recipe correctly requires and buys a second separate weapon"));Snap(TEXT("04-duplicate-ready"));War()->Sides[0].Lo.Weapons.Remove(TEXT("armR"));War()->SwapRobot(0,false,true);Freeze();War()->Sides[0].Credits=0;Next(8);return;
			}
			if(Phase==8)
			{
				H()->ShopAction(TEXT("shop_ingredient_buy"),Duplicate*2+1);Check(War()->Sides[0].Credits==0 && War()->Sides[0].Lo.Weapons.FindRef(TEXT("armR")).IsEmpty(),TEXT("insufficient funds cannot fit a weapon even when the action is called directly"));Snap(TEXT("05-insufficient-funds"));H()->ShopAction(TEXT("shop_recipe_open"),Parent);Next(9);return;
			}
			if(Phase==9){H()->ShopAction(TEXT("shop_ingredient_open"),Parent*2+ChildPart);Next(10);return;}
			if(Phase==10){Check(HasAction(TEXT("shop_ingredient_open"),Child*2),TEXT("a fused ingredient link opens its own crafting recipe"));Snap(TEXT("06-nested-recipe"));H()->ShopAction(TEXT("shop_recipe_back"),0);Next(11);return;}
			if(Phase==11)Check(HasAction(TEXT("shop_ingredient_open"),Parent*2) && War()->Sides[0].Credits==0,TEXT("nested recipe return preserves its parent and does not spend credits"));
			W->GetTimerManager().ClearTimer(Timer);UE_LOG(LogTemp,Display,TEXT("INGREDIENT_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);if(Quit)FPlatformMisc::RequestExit(false);
		}
	};
	TSharedPtr<FIngredientReview> Active;
	void Run(const TArray<FString>& Args,UWorld* W){if(!W)return;auto T=MakeShared<FIngredientReview>();T->W=W;T->Quit=Args.Contains(TEXT("quit"));T->Capture=Args.Contains(TEXT("capture"));T->Dir=FPaths::ProjectSavedDir()/TEXT("IngredientReview");IFileManager::Get().MakeDirectory(*T->Dir,true);T->Ready=W->GetRealTimeSeconds()+.2;Active=T;W->GetTimerManager().SetTimer(T->Timer,[T]{T->Step();},.016f,true);}
	FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.IngredientReview"),TEXT("Rendered ingredient links, exact transactions, free hand selection, duplicates and nested recipe checks. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
