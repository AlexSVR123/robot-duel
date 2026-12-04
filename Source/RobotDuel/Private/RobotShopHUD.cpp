#include "RobotDuelHUD.h"
#include "RobotWar.h"
#include "RobotPawn.h"
#include "RobotDuelData.h"
#include "RobotBallistics.h"
#include "RobotCombat.h"
#include "RobotHudInput.h"
#include "RobotControlHints.h"
#include "RobotShopKeyboard.h"
#include "RobotPlayerController.h"
#include "RobotNet.h"
#include "RobotGarage.h"
#include "Engine/Canvas.h"

namespace
{
	const FLinearColor ShopInk(.94f,.96f,.98f),ShopMuted(.64f,.72f,.78f),ShopGold(1.f,.77f,.28f),ShopBlue(.32f,.78f,.95f);
	const FLinearColor ShopEdge(.24f,.34f,.41f,.9f),ShopCard(.065f,.09f,.115f,.98f);
	TMap<TWeakObjectPtr<const ARobotDuelHUD>,uint64> HandChoiceFrames;
	void RememberHand(const ARobotDuelHUD* H)
	{
		if(HandChoiceFrames.Num()>8)for(auto It=HandChoiceFrames.CreateIterator();It;++It)if(!It.Key().IsValid())It.RemoveCurrent();
		HandChoiceFrames.Add(TWeakObjectPtr<const ARobotDuelHUD>(H),GFrameCounter);
	}
	int32 GunGroup(const FWeaponDef& W){return W.Kind==TEXT("flame") || W.Pellets>1?4:W.IsEnergy()?2:W.IsSplashy()?3:1;}
	// Two shop captions are a phrase in Russian and would not sit in the original control. The English label is unchanged.
	// "Kinetic" stays the damage-type name everywhere else. "Service" stays the word used in longer sentences.
	FRobotDisplay ShopLabel(const TCHAR* English)
	{
		if(FRobotLocale::IsRussian())
		{
			if(FCString::Strcmp(English,TEXT("Kinetic"))==0)return FRobotDisplay::Ready(FRobotLocale::Tr(TEXT("Kinetic chip")));
			if(FCString::Strcmp(English,TEXT("Service"))==0)return FRobotDisplay::Ready(FRobotLocale::Tr(TEXT("Service tab")));
		}
		return FRobotDisplay(English);
	}
	bool GroupMatches(const FWeaponDef& W,int32 Group){const int32 G=GunGroup(W);return !Group || G==Group || (Group==5 && (G==1 || G==4));}
	const TCHAR* CategoryName(int32 N)
	{
		const TCHAR* Names[]={TEXT("Categories"),TEXT("Guns"),TEXT("Rockets / explosives"),TEXT("Energy weapons"),TEXT("Modules"),TEXT("Fusion"),TEXT("Service"),TEXT("MK levels"),TEXT("Start here"),TEXT("All weapons")};return Names[FMath::Clamp(N,0,9)];
	}
	int32 CategoryFor(int32 Tab,int32 Group)
	{return Tab==0?(Group==2?3:Group==3?2:Group==0?9:1):Tab==1?4:Tab==4?5:Tab==2?6:Tab==3?7:8;}
	FString KeyboardSignature(const FWarSide& P,int32 Tab,int32 Group,int32 Page,int32 Slot,bool Affordable)
	{
		FString Out=FString::Printf(TEXT("%d/%d/%d/%d/%d|%s|%s|%s|%s"),Tab,Group,Page,Slot,Affordable?1:0,*P.Lo.Chassis,*P.Lo.Legs,*P.Lo.Reactor,*P.Lo.Armor);
		TArray<FString> Keys;P.Lo.Weapons.GetKeys(Keys);Keys.Sort();for(const auto& K:Keys)Out+=TEXT("|")+K+TEXT("=")+P.Lo.Weapons.FindRef(K);
		for(const auto& Id:P.Lo.Modules)Out+=TEXT("|m=")+Id;
		for(const auto* Map:{&P.Mk,&P.Wl,&P.Pmk}){Keys.Reset();Map->GetKeys(Keys);Keys.Sort();for(const auto& K:Keys)Out+=TEXT("|")+K+TEXT("=")+FString::FromInt(Map->FindRef(K));Out+=TEXT(";");}
		return Out;
	}
	ARobotWar* KeyboardWar(const UObject* Context)
	{
		auto* W=ARobotWar::Find(Context);if(!W || !W->bShopOpen || W->bHangar || W->bWatch || W->LocalEconomyIndex()<0)return nullptr;
		auto* R=W->Commander(W->LocalEconomyIndex());return R && !R->IsOut() && W->CanUseArmory(R)?W:nullptr;
	}
	FString MountName(const FString& S){return S==TEXT("armL")?TEXT("Left arm"):S==TEXT("armR")?TEXT("Right arm"):S==TEXT("shoulderL")?TEXT("L shoulder"):S==TEXT("shoulderR")?TEXT("R shoulder"):S;}
	FString ShortMount(const FString& S){return S==TEXT("armL")?TEXT("L HAND"):S==TEXT("armR")?TEXT("R HAND"):S==TEXT("shoulderL")?TEXT("L SHLDR"):S==TEXT("shoulderR")?TEXT("R SHLDR"):S;}
	TCHAR MountInput(const FString& S){return S==TEXT("armL")?'L':S==TEXT("armR")?'R':'S';}
	int32 DisplayCost(const FWarQuote& Q,int32 CatalogPrice){return Q.bOk || Q.bShort || Q.Cost>0?Q.Cost:CatalogPrice;}
	FString GunName(const FRobotDuelData& D,const FString& Id,bool Short=false){const auto* W=D.Weapons.Find(Id);return W?(Short && !W->bFused && !W->ShortName.IsEmpty()?W->ShortName:W->Name):TEXT("EMPTY");}
	const FFusionRecipe* Recipe(const FRobotDuelData& D,const FString& Id){const int32 I=Id.StartsWith(TEXT("f:"))?FCString::Atoi(*Id.Mid(2)):-1;return D.Fusions.IsValidIndex(I)?&D.Fusions[I]:nullptr;}
	bool ReadyPair(const FWarSide& P,const FFusionRecipe& F){const FString A=P.Lo.Weapons.FindRef(TEXT("armL")),B=P.Lo.Weapons.FindRef(TEXT("armR"));return (A==F.A && B==F.B) || (A==F.B && B==F.A);}
	FString TierName(int32 Tier){return Tier==1?TEXT("I"):Tier==2?TEXT("II"):Tier==3?TEXT("III"):FString::FromInt(Tier);}
	struct FIngredientFit{FString Id,Slot,Current;bool Have=false,TwoHands=false;};
	FIngredientFit IngredientFit(const FRobotDuelData& D,const FWarSide& P,const FFusionRecipe& F,int32 Index)
	{
		FIngredientFit Out;const FString Need[]={F.A,F.B},Hands[]={TEXT("armL"),TEXT("armR")};Out.Id=Need[Index];const auto* Ch=D.Chassis.Find(P.Lo.Chassis);if(!Ch)return Out;
		Out.TwoHands=Ch->Slots.Contains(Hands[0]) && Ch->Slots.Contains(Hands[1]);bool Used[2]={};int32 Assigned[2]={-1,-1};
		for(int32 I=0;I<2;++I)for(int32 H=0;H<2;++H)if(!Used[H] && P.Lo.Weapons.FindRef(Hands[H])==Need[I]){Used[H]=true;Assigned[I]=H;break;}
		Out.Have=Assigned[Index]>=0;int32 Target=Assigned[Index];
		if(Target<0)for(int32 H=0;H<2;++H)if(!Used[H] && Ch->Slots.Contains(Hands[H]) && P.Lo.Weapons.FindRef(Hands[H]).IsEmpty()){Target=H;break;}
		if(Target<0)for(int32 H=0;H<2;++H)if(!Used[H] && Ch->Slots.Contains(Hands[H])){Target=H;break;}
		if(Target>=0){Out.Slot=Hands[Target];Out.Current=P.Lo.Weapons.FindRef(Out.Slot);}return Out;
	}
}

bool ARobotDuelHUD::ShopBack()
{
	const bool WasRoot=!ShopKeys || ShopKeys->bCategories;
	if(!ShopKeys)ShopKeys=MakeShared<FRobotShopKeyboardState>();
	ShopKeys->bCategories=true;ShopKeys->Category=0;ShopKeys->Batch=0;ShopKeys->Note.Reset();ShopKeys->Invalidate();return !WasRoot;
}

bool ARobotDuelHUD::OpenShopCategory(int32 Category)
{
	if(Category<1 || Category>9 || !KeyboardWar(this))return false;
	const int32 Tab=Category<=3 || Category==9?0:Category==4?1:Category==5?4:Category==6?2:Category==7?3:5;
	ShopAction(TEXT("shop_tab"),Tab);ShopGroup=Category==1?5:Category==2?3:Category==3?2:0;
	ShopKeys->bCategories=false;ShopKeys->Category=Category;ShopKeys->Batch=0;ShopKeys->Note.Reset();ShopKeys->Invalidate();return true;
}

bool ARobotDuelHUD::ShopBuyExact(const FWarItem& Item,bool bConfirmed,int32 ExpectedCost)
{
	auto* War=KeyboardWar(this);if(!War)return false;if(!ShopKeys)ShopKeys=MakeShared<FRobotShopKeyboardState>();auto& K=*ShopKeys;
	const int32 Buyer=War->LocalEconomyIndex();const auto& P=War->Economy(Buyer);const auto Q=War->Quote(Buyer,Item);
	if(!Q.bOk){K.Note=Q.Why;K.Invalidate();return true;}
	if(ExpectedCost>=0 && ExpectedCost!=Q.Cost){K.Note=TEXT("Purchase changed. Select the item again.");K.Invalidate();return true;}
	const FString Existing=Item.T==EWarItem::Weapon || Item.T==EWarItem::Fuse?P.Lo.Weapons.FindRef(Item.Slot):FString();
	const bool NeedsConfirmation=(Item.T==EWarItem::Weapon && !Existing.IsEmpty()) || Item.T==EWarItem::Fuse || Item.T==EWarItem::Mk;
	if(NeedsConfirmation && !bConfirmed)
	{
		K.Invalidate();K.bPending=true;K.Pending=Item;K.PendingCost=Q.Cost;K.PendingExisting=Existing;K.PendingStamp=K.Stamp;
		K.PendingSignature=KeyboardSignature(P,ShopTab,ShopGroup,ShopPage,ShopSlot,bShopAffordableOnly);K.Note.Reset();return true;
	}
	if(FRobotNet::IsClient(this))
	{
		if(auto* PC=Cast<ARobotPlayerController>(GetOwningPlayerController()))PC->ServerShopChecked(uint8(Item.T),Item.Slot,Item.Id,bConfirmed?K.PendingStamp:K.Stamp,Q.Cost);
		K.Invalidate();K.Note=TEXT("Waiting for server");return true;
	}
	const FString Name=War->ItemName(Item,Buyer);const auto Result=War->Buy(Buyer,Item);K.Invalidate();
	K.Note=Result.bOk?FRobotLocale::Source(TEXT("Bought: %s (%d credits)"),*Name,Result.Cost):Result.Why;
	if(Result.bOk)if(auto* Combat=URobotCombatSubsystem::Get(this))Combat->Log(K.Note,ShopGold);
	return true;
}

bool ARobotDuelHUD::ShopKeyboardReady() const
{
	return !ShopKeys || ShopKeys->bCategories || ShopKeys->bPending
		|| (ShopKeys->Frame!=MAX_uint64 && GFrameCounter>=ShopKeys->Frame && GFrameCounter-ShopKeys->Frame<=1);
}

bool ARobotDuelHUD::ShopNumber(int32 Digit)
{
	if(Digit==0)return ShopBack();auto* War=KeyboardWar(this);if(!War || Digit<1 || Digit>9)return false;
	if(!ShopKeys)ShopKeys=MakeShared<FRobotShopKeyboardState>();auto& K=*ShopKeys;
	if(K.bCategories)return OpenShopCategory(Digit);
	if(K.bPending)return true; // only Enter or an explicit cancellation can approve replacement
	const auto& P=War->Economy(War->LocalEconomyIndex());
	if(K.War.Get()!=War || K.Buyer!=War->LocalEconomyIndex() || K.Frame==MAX_uint64 || GFrameCounter<K.Frame || GFrameCounter-K.Frame>1 || K.Signature!=KeyboardSignature(P,ShopTab,ShopGroup,ShopPage,ShopSlot,bShopAffordableOnly))
	{K.Note=TEXT("Shop changed. Choose from the refreshed page.");K.Invalidate();return true;}
	if(!K.Entries.IsValidIndex(Digit-1))return true;const auto Entry=K.Entries[Digit-1];K.Invalidate();
	if(Entry.Tab==5){ShopAction(TEXT("shop_start_pick"),Entry.Arg);return true;}
	ShopSelection=Entry.Id;bShopFocusSelection=false;
	if(Entry.Tab==4 || Entry.Tab==3){K.Note=Entry.Tab==4?TEXT("Recipe selected. Enter reviews assembly."):TEXT("MK increases automatically from matching salvage.");return true;}
	if(Entry.Tab==2 && Entry.Id==TEXT("fusion")){OpenShopCategory(5);return true;}
	const FWarItem Item=Entry.Tab==0?FWarItem::Gun(Entry.Slot,Entry.Id):Entry.Tab==1?(P.Lo.Modules.Contains(Entry.Id)?FWarItem::MkUp(Entry.Id):FWarItem::Mod(Entry.Id)):FWarItem::Fix();
	return ShopBuyExact(Item,false,Entry.Cost);
}

bool ARobotDuelHUD::ShopConfirm()
{
	auto* War=KeyboardWar(this);if(!War)return false;if(!ShopKeys)return true;auto& K=*ShopKeys;
	if(K.Frame==MAX_uint64 || GFrameCounter<K.Frame || GFrameCounter-K.Frame>1)return true;
	if(!K.bPending)
	{
		if(K.bCategories || ShopTab!=4)return true;
		const auto& D=URobotDuelDataSubsystem::D(this);const auto* F=Recipe(D,ShopSelection);const auto* Ch=D.Chassis.Find(War->Economy(War->LocalEconomyIndex()).Lo.Chassis);
		if(F && Ch && Ch->Slots.IsValidIndex(ShopSlot))return ShopBuyExact(FWarItem::Assemble(Ch->Slots[ShopSlot],int32(F-D.Fusions.GetData())));
		return true;
	}
	const FWarItem Item=K.Pending;const auto& P=War->Economy(War->LocalEconomyIndex());const auto Q=War->Quote(War->LocalEconomyIndex(),Item);
	if(K.PendingSignature!=KeyboardSignature(P,ShopTab,ShopGroup,ShopPage,ShopSlot,bShopAffordableOnly) || !Q.bOk || Q.Cost!=K.PendingCost)
	{K.Invalidate();K.Note=TEXT("Purchase changed. Select the item again.");return true;}
	K.bPending=false;return ShopBuyExact(Item,true,K.PendingCost);
}

bool ARobotDuelHUD::ShopKeyboardPage(int32 Direction)
{
	if(!KeyboardWar(this) || !Direction)return false;if(!ShopKeys || ShopKeys->bCategories)return true;
	if(ShopTab==4)
	{
		const int32 Batches=FMath::Max(1,FMath::DivideAndRoundUp(ShopCardIds.Num(),8)),Next=ShopKeys->Batch+(Direction<0?-1:1);
		if(Next>=0 && Next<Batches){ShopKeys->Batch=Next;ShopKeys->Invalidate();return true;}
		ShopAction(TEXT("shop_page"),Direction<0?-1:1);ShopKeys->Batch=Direction<0?MAX_int32:0;return true;
	}
	ShopAction(TEXT("shop_page"),Direction<0?-1:1);return true;
}

#if !UE_BUILD_SHIPPING
int32 ARobotDuelHUD::ReviewShopCategory()const{return ShopKeys?ShopKeys->Category:0;}
bool ARobotDuelHUD::ReviewShopCategories()const{return !ShopKeys || ShopKeys->bCategories;}
bool ARobotDuelHUD::ReviewShopConfirmation()const{return ShopKeys && ShopKeys->bPending;}
TArray<FString> ARobotDuelHUD::ReviewShopNumberedIds()const{TArray<FString> Out;if(ShopKeys)for(const auto& E:ShopKeys->Entries)Out.Add(E.Id);return Out;}
FString ARobotDuelHUD::ReviewShopNumberedMount(int32 Index)const{return ShopKeys && ShopKeys->Entries.IsValidIndex(Index)?ShopKeys->Entries[Index].Slot:FString();}
#endif

void ARobotDuelHUD::ShopAction(FName Action,int32 Arg)
{
	if(Action==TEXT("shop_categories")){ShopBack();return;}
	if(Action==TEXT("shop_category")){OpenShopCategory(Arg);return;}
	if(Action==TEXT("shop_confirm")){ShopConfirm();return;}
	if(Action==TEXT("shop_cancel_confirm")){if(ShopKeys){ShopKeys->Invalidate();ShopKeys->Note.Reset();}return;}
	if(!ShopKeys)ShopKeys=MakeShared<FRobotShopKeyboardState>();ShopKeys->bCategories=false;ShopKeys->Invalidate();ShopKeys->Batch=0;ShopKeys->Note.Reset();
	if(Action==TEXT("shop_start_pick"))
	{
		if(!ShopCardIds.IsValidIndex(Arg))return;
		const FString Entry=ShopCardIds[Arg];if(!Entry.StartsWith(TEXT("w:")) && !Entry.StartsWith(TEXT("m:")))return;
		ShopTab=Entry.StartsWith(TEXT("m:"))?1:0;ShopGroup=ShopPage=0;ShopSelection=Entry.Mid(2);
		bShopAffordableOnly=false;bShopFocusSelection=true;ShopRecipeHistory.Reset();return;
	}
	if(Action==TEXT("shop_plan"))
	{
		// the saved build's next step, opened in the catalog where the person buys it like anything else
		auto* War=KeyboardWar(this);if(!War)return;
		const auto& D=URobotDuelDataSubsystem::D(this);const int32 Buyer=War->LocalEconomyIndex();const auto& P=War->Economy(Buyer);const auto& Build=FRobotGarage::BuildInPlay();
		FWarItem Item;FRobotBuildStep Step;
		const int32 At=FRobotGarage::NextStep(D,Build,P,[War,Buyer](const FWarItem& I){return War->Quote(Buyer,I);},&Item);
		if(At==INDEX_NONE || !FRobotGarage::ParseStep(Build[At],Step))return;
		if(const auto* Ch=D.Chassis.Find(P.Lo.Chassis); Ch && !Step.Slot.IsEmpty())
			if(const int32 Mount=Ch->Slots.Find(Step.Slot);Mount!=INDEX_NONE){ShopSlot=Mount;bShopSlotExplicit=true;RememberHand(this);}
		if(Step.Kind==FRobotBuildStep::EKind::Fuse){if(Item.Id.StartsWith(TEXT("f:")))ShopAction(TEXT("shop_recipe_open"),FCString::Atoi(*Item.Id.Mid(2)));return;}
		ShopTab=Step.Kind==FRobotBuildStep::EKind::Gun?0:1;ShopGroup=ShopPage=0;ShopSelection=Step.Id;
		bShopAffordableOnly=false;bShopFocusSelection=true;ShopRecipeHistory.Reset();ShopKeys->Category=CategoryFor(ShopTab,ShopGroup);return;
	}
	if(Action==TEXT("shop_affordable")){bShopAffordableOnly=!bShopAffordableOnly;ShopPage=0;ShopSelection.Reset();bShopFocusSelection=false;return;}
	if(Action==TEXT("shop_hangar"))
	{
		if(auto* W=ARobotWar::Find(this); W && W->UsesTeamCourtyards() && !W->HasFixedTeams() && W->HangarOpen())
			if(const auto* R=W->Commander(W->LocalEconomyIndex()); R && !R->IsOut() && W->AtBase(R) && R->IsShopSafe()) W->bHangar=true;
		return;
	}
	if(Action==TEXT("shop_recipe_open"))
	{
		const auto& D=URobotDuelDataSubsystem::D(this);if(!D.Fusions.IsValidIndex(Arg))return;const FString Next=TEXT("f:")+FString::FromInt(Arg);
		if(ShopTab==4 && Recipe(D,ShopSelection) && ShopSelection!=Next)ShopRecipeHistory.Add(ShopSelection);
		ShopTab=4;ShopGroup=ShopPage=0;ShopSelection=Next;bShopFocusSelection=true;return;
	}
	if(Action==TEXT("shop_recipe_back")){if(!ShopRecipeHistory.IsEmpty()){ShopSelection=ShopRecipeHistory.Pop();ShopTab=4;ShopGroup=ShopPage=0;bShopFocusSelection=true;}return;}
	if(Action==TEXT("shop_ingredient_open") || Action==TEXT("shop_ingredient_buy"))
	{
		auto* War=ARobotWar::Find(this);const auto& D=URobotDuelDataSubsystem::D(this);const int32 RecipeIndex=Arg/2,Part=Arg%2;
		if(!War || War->LocalEconomyIndex()<0 || Arg<0 || !D.Fusions.IsValidIndex(RecipeIndex) || ShopTab!=4 || ShopSelection!=TEXT("f:")+FString::FromInt(RecipeIndex))return;
		const auto Fit=IngredientFit(D,War->Economy(War->LocalEconomyIndex()),D.Fusions[RecipeIndex],Part);
		if(Action==TEXT("shop_ingredient_open"))
		{
			if(D.War.Prices.Weapons.Contains(Fit.Id)){const int32 AssemblyHand=ShopSlot;ShopRecipeHistory.Add(ShopSelection);ShopTab=ShopGroup=ShopPage=0;ShopSelection=Fit.Id;bShopAffordableOnly=false;bShopFocusSelection=true;const auto* Ch=D.Chassis.Find(War->Economy(War->LocalEconomyIndex()).Lo.Chassis);if(Ch){ShopSlot=Ch->Slots.IsValidIndex(AssemblyHand)?AssemblyHand:Ch->Slots.Find(Fit.Slot);bShopSlotExplicit=ShopSlot>=0;RememberHand(this);}}
			else for(int32 I=0;I<D.Fusions.Num();++I)if(D.Fusions[I].Result==Fit.Id){ShopAction(TEXT("shop_recipe_open"),I);break;}
			return;
		}
		auto* R=War->Commander(War->LocalEconomyIndex());if(!War->bShopOpen || War->bHangar || War->bWatch || !R || R->IsOut() || !War->CanUseArmory(R) || Fit.Have || !Fit.TwoHands || Fit.Slot.IsEmpty() || !D.War.Prices.Weapons.Contains(Fit.Id))return;
		const auto Q=War->Buy(War->LocalEconomyIndex(),FWarItem::Gun(Fit.Slot,Fit.Id));if(Q.bOk){bShopFocusSelection=true;if(auto* C=URobotCombatSubsystem::Get(this))C->Log(FString::Printf(TEXT("Bought ingredient: %s (%d credits)"),*GunName(D,Fit.Id),Q.Cost),ShopGold);}return;
	}
	if(Action==TEXT("shop_tab")){ShopRecipeHistory.Reset();bShopFocusSelection=false;ShopTab=FMath::Clamp(Arg,0,5);ShopGroup=0;ShopPage=0;ShopSelection.Reset();}
	else if(Action==TEXT("shop_group")){ShopGroup=FMath::Max(0,Arg);ShopPage=0;ShopSelection.Reset();}
	else if(Action==TEXT("shop_page")){ShopPage=FMath::Max(0,ShopPage+Arg);if(ShopTab!=4)ShopSelection.Reset();}
	else if(Action==TEXT("shop_select") && ShopCardIds.IsValidIndex(Arg)){ShopSelection=ShopCardIds[Arg];if(ShopTab==4){ShopPage=0;bShopFocusSelection=true;}if(ShopTab==2 && ShopSelection==TEXT("fusion")){ShopTab=4;ShopGroup=ShopPage=0;ShopSelection.Reset();}}
	else if(Action==TEXT("shop_slot")){ShopSlot=FMath::Max(0,Arg);bShopSlotExplicit=true;RememberHand(this);if(ShopTab!=0 && ShopTab!=4){ShopTab=ShopGroup=ShopPage=0;ShopSelection.Reset();}}
	ShopKeys->Category=CategoryFor(ShopTab,ShopGroup);
}

void ARobotDuelHUD::DrawShopCategories(ARobotWar* War,float Y0,float X,float Width)
{
	Text(TEXT("SHOP CATEGORIES"),X,Y0+91.f*S,ShopInk,1.f,0,false,Width);
	Text(TEXT("Choose a category with 1-9, then choose an item with 1-8."),X,Y0+132.f*S,ShopMuted,.88f,0,false,Width);
	const TCHAR* Icons[]={TEXT("mg"),TEXT("rockets"),TEXT("laser"),TEXT("coolant"),TEXT("autocannon"),TEXT("repairDrone"),TEXT("armor"),TEXT("basicMg"),TEXT("hmg")};
	const float Gap=14.f*S,CardW=(Width-2.f*Gap)/3.f,CardH=150.f*S;
	for(int32 I=0;I<9;++I)
	{
		const float CX=X+(I%3)*(CardW+Gap),CY=Y0+(190.f+(I/3)*168.f)*S;Panel(CX,CY,CardW,CardH,ShopCard,ShopEdge);
		Text(FString::FromInt(I+1),CX+16.f*S,CY+15.f*S,ShopGold,1.1f);DrawLoadoutIcon(Icons[I],I==3 || I==5 || I==6,CX+CardW-64.f*S,CY+18.f*S,45.f*S,ShopInk);
		Text(CategoryName(I+1),CX+16.f*S,CY+82.f*S,ShopInk,.93f,0,false,CardW-32.f*S);AddButton(CX,CY,CardW,CardH,TEXT("shop_category"),I+1);
	}
	Text(FRobotLocale::Format(TEXT("%s closes the shop. Unspent credits are kept."),*RobotControlHints::Key(ERobotAimBinding::Shop)),X,Y0+744.f*S,ShopMuted,.88f,0,false,Width);
}

void ARobotDuelHUD::DrawShopKeys(ARobotWar* War,float X0,float Y0)
{
	if(!ShopKeys)ShopKeys=MakeShared<FRobotShopKeyboardState>();auto& K=*ShopKeys;
	const int32 Buyer=War->LocalEconomyIndex();const auto& P=War->Economy(Buyer);const auto* Ch=URobotDuelDataSubsystem::D(this).Chassis.Find(P.Lo.Chassis);if(!Ch)return;
	const FString Signature=KeyboardSignature(P,ShopTab,ShopGroup,ShopPage,ShopSlot,bShopAffordableOnly);
	if(K.bPending && (K.War.Get()!=War || K.PendingSignature!=Signature)){K.Invalidate();K.Note=TEXT("Purchase changed. Select the item again.");}
	K.War=War;K.Buyer=Buyer;K.Frame=GFrameCounter;K.Signature=Signature;K.Stamp=FRobotShopKeyboardState::LoadoutStamp(P);K.Entries.Reset();
	if(!K.bCategories)
	{
		K.Category=CategoryFor(ShopTab,ShopGroup);const int32 Batches=ShopTab==4?FMath::Max(1,FMath::DivideAndRoundUp(ShopCardIds.Num(),8)):1;
		K.Batch=FMath::Clamp(K.Batch,0,Batches-1);const int32 First=K.Batch*8;
		for(int32 I=First;I<FMath::Min(First+8,ShopCardIds.Num());++I)
		{
			FRobotShopKeyboardState::FEntry Entry;Entry.Id=ShopCardIds[I];Entry.Tab=ShopTab;Entry.Arg=I;
			Entry.Slot=Ch->Slots.IsValidIndex(ShopSlot)?Ch->Slots[ShopSlot]:FString();
			if(ShopTab==0)Entry.Cost=War->Quote(Buyer,FWarItem::Gun(Entry.Slot,Entry.Id)).Cost;
			if(ShopTab==1)Entry.Cost=War->Quote(Buyer,P.Lo.Modules.Contains(Entry.Id)?FWarItem::MkUp(Entry.Id):FWarItem::Mod(Entry.Id)).Cost;
			if(ShopTab==2 && Entry.Id==TEXT("repair"))Entry.Cost=War->Quote(Buyer,FWarItem::Fix()).Cost;
			K.Entries.Add(Entry);
			const FName Action=ShopTab==5?FName(TEXT("shop_start_pick")):FName(TEXT("shop_select"));
			for(const auto& B:Buttons)if(B.Action==Action && B.Arg==I)
			{
				const float BX=ShopTab==4?B.Box.Min.X+9.f*S:B.Box.Max.X-30.f*S,BY=ShopTab==4?B.Box.Max.Y-27.f*S:B.Box.Min.Y+5.f*S;DrawRect(FLinearColor(.02f,.04f,.06f,.96f),BX,BY,25.f*S,24.f*S);Text(FString::FromInt(K.Entries.Num()),BX+12.5f*S,BY+2.f*S,ShopGold,.86f,1);break;
			}
		}
		const FString Trail=FString::Printf(TEXT("%d  %s"),K.Category,*FRobotLocale::Tr(CategoryName(K.Category)));
		TextButton(X0+204.f*S,Y0+70.f*S,310.f*S,19.f*S,FRobotDisplay::Ready(Trail),TEXT("shop_categories"),0,ShopCard,ShopBlue,.76f);
		DrawRect(FLinearColor(.025f,.038f,.05f,.99f),X0+198.f*S,Y0+765.f*S,1042.f*S,28.f*S);
		const FString Hint=K.bPending?TEXT("Enter confirms / 0 cancels"):ShopTab==4?TEXT("1-8 select / Enter assemble / [ ] recipes / 0 categories"):ShopTab==5?TEXT("1-4 view upgrade / 0 categories"):ShopTab==3?TEXT("1-8 view MK / 0 categories"):TEXT("1-8 buy item / [ ] page / 0 categories");
		Text(Hint,X0+974.f*S,Y0+771.f*S,ShopMuted,.76f,2,false,765.f*S);
		if(ShopTab==4)Text(FString::Printf(TEXT("Keys %d / %d"),K.Batch+1,Batches),X0+1238.f*S,Y0+771.f*S,ShopGold,.76f,2,false,210.f*S);
	}
	if(!K.Note.IsEmpty())Text(K.Note,X0+22.f*S,Y0+47.f*S,ShopGold,.78f,0,false,1020.f*S);
	if(K.bPending)
	{
		Buttons.Reset(); // modal confirmation must not leave underlying buy buttons clickable
		const float X=X0+302.f*S,Y=Y0+275.f*S,W=785.f*S;Panel(X,Y,W,230.f*S,FLinearColor(.025f,.04f,.055f,.995f),ShopGold);
		Text(TEXT("CONFIRM PURCHASE"),X+22.f*S,Y+18.f*S,ShopGold,1.f,0,false,W-44.f*S);
		Text(War->ItemName(K.Pending,Buyer),X+22.f*S,Y+57.f*S,ShopInk,.96f,0,false,W-44.f*S);
		Text(K.PendingExisting.IsEmpty()?TEXT("This upgrade consumes credits."):FRobotLocale::Source(TEXT("Replaces %s: %s"),*MountName(K.Pending.Slot),*GunName(URobotDuelDataSubsystem::D(this),K.PendingExisting)),X+22.f*S,Y+95.f*S,ShopMuted,.88f,0,false,W-44.f*S);
		Text(FString::Printf(TEXT("%d cr"),K.PendingCost),X+W-22.f*S,Y+132.f*S,ShopGold,.98f,2);
		TextButton(X+22.f*S,Y+171.f*S,340.f*S,38.f*S,TEXT("Enter: confirm"),TEXT("shop_confirm"),0,FLinearColor(.15f,.40f,.47f),ShopInk,.92f);
		TextButton(X+380.f*S,Y+171.f*S,340.f*S,38.f*S,TEXT("Cancel"),TEXT("shop_cancel_confirm"),0,ShopCard,ShopMuted,.92f);
	}
}

void ARobotDuelHUD::DrawShopStart(ARobotWar* War,float Y0,float X,float Width)
{
	const auto& D=URobotDuelDataSubsystem::D(this);const int32 Economy=War->LocalEconomyIndex();const auto& P=War->Economy(Economy);
	const auto* Ch=D.Chassis.Find(P.Lo.Chassis);if(!Ch)return;
	Text(TEXT("CHOOSE YOUR OPENING"),X,Y0+91.f*S,ShopInk,1.f,0,false,Width);
	Text(TEXT("Pick an upgrade, or save. The complete catalog is always available."),X,Y0+130.f*S,ShopMuted,.88f,0,false,Width);
	bool HasStarter=false;for(const auto& Gun:P.Lo.Weapons)HasStarter|=Gun.Value==TEXT("basicMg");
	const float SaveY=Y0+172.f*S;Panel(X,SaveY,Width,152.f*S,ShopCard,ShopEdge);
	DrawLoadoutIcon(HasStarter?TEXT("basicMg"):TEXT("armor"),!HasStarter,X+17.f*S,SaveY+24.f*S,58.f*S,ShopInk);
	Text(TEXT("Save for later"),X+94.f*S,SaveY+16.f*S,ShopInk,1.f,0,false,Width-360.f*S);
	Text(FString::Printf(TEXT("Keep %d cr"),FMath::FloorToInt(P.Credits)),X+Width-18.f*S,SaveY+16.f*S,ShopGold,.95f,2,false,240.f*S);
	Text(TEXT("Keep your equipment and all unspent credits."),X+94.f*S,SaveY+53.f*S,ShopMuted,.88f,0,false,Width-400.f*S);
	const auto Saving=Wrap(HasStarter?TEXT("The free starter MG can fight while you save. Fusion uses purchased weapons."):TEXT("Unspent credits stay with you after death. Purchases and upgrades carry through respawn."),.82f,Width-400.f*S);
	for(int32 I=0;I<FMath::Min(2,Saving.Num());++I)Text(FRobotDisplay::Ready(Saving[I]),X+94.f*S,SaveY+(85.f+I*24.f)*S,ShopMuted,.82f,0,false,Width-400.f*S);
	TextButton(X+Width-276.f*S,SaveY+98.f*S,258.f*S,38.f*S,TEXT("Keep credits / close"),TEXT("closeshop"),0,ShopCard,ShopBlue,.9f);
	struct FStartChoice{const TCHAR* Id;const TCHAR* Role;const TCHAR* Hint;bool Module;};
	const FStartChoice Choices[]={
		{TEXT("mg"),TEXT("Crossfire"),TEXT("Add a second gun and keep a cash reserve."),false},
		{TEXT("scatter"),TEXT("Close pressure"),TEXT("A close-range option. Spread reduces distant hits."),false},
		{TEXT("laser"),TEXT("Precision"),TEXT("Direct energy fire. Damage weakens with distance."),false},
		{TEXT("coolant"),TEXT("Cooling"),TEXT("Improve cooling while keeping your current weapons."),true}
	};
	const float CardW=(Width-14.f*S)*.5f,CardH=168.f*S;
	for(int32 I=0;I<UE_ARRAY_COUNT(Choices);++I)
	{
		const auto& Choice=Choices[I];const FString Id=Choice.Id;const auto* Gun=D.Weapons.Find(Id);const auto* Mod=D.Modules.Find(Id);
		if(Choice.Module?!Mod:!Gun)continue;
		const float CX=X+(I%2)*(CardW+14.f*S),CY=Y0+(345.f+(I/2)*182.f)*S;Panel(CX,CY,CardW,CardH,ShopCard,ShopEdge);
		const FString Slot=Ch->Slots.IsValidIndex(ShopSlot)?Ch->Slots[ShopSlot]:FString();
		const FWarItem Item=Choice.Module?(P.Lo.Modules.Contains(Id)?FWarItem::MkUp(Id):FWarItem::Mod(Id)):FWarItem::Gun(Slot,Id);
		const auto Q=War->Quote(Economy,Item);const int32 BasePrice=Choice.Module?D.War.Prices.Modules.FindRef(Id):D.War.Prices.Weapons.FindRef(Id);
		const int32 Price=DisplayCost(Q,BasePrice);
		DrawLoadoutIcon(Id,Choice.Module,CX+16.f*S,CY+18.f*S,42.f*S,ShopInk);
		Text(Choice.Role,CX+76.f*S,CY+15.f*S,ShopBlue,.96f,0,false,CardW-200.f*S);
		Text(FString::Printf(TEXT("%d cr"),Price),CX+CardW-16.f*S,CY+17.f*S,ShopGold,.9f,2,false,115.f*S);
		Text(Choice.Module?Mod->Name:Gun->Name,CX+76.f*S,CY+45.f*S,ShopInk,.86f,0,false,CardW-235.f*S);
		const FString Balance=Q.bOk?FString::Printf(TEXT("%d cr left"),FMath::FloorToInt(P.Credits-Q.Cost)):Q.bShort?FString::Printf(TEXT("Save %d cr"),FMath::CeilToInt(Q.Cost-P.Credits)):Q.Why;
		Text(Balance,CX+CardW-16.f*S,CY+45.f*S,Q.bOk?ShopMuted:ShopGold,.82f,2,false,140.f*S);
		const auto Hint=Wrap(Choice.Hint,.82f,CardW-32.f*S);for(int32 L=0;L<FMath::Min(2,Hint.Num());++L)Text(FRobotDisplay::Ready(Hint[L]),CX+16.f*S,CY+(77.f+L*22.f)*S,ShopMuted,.82f,0,false,CardW-32.f*S);
		const int32 Token=ShopCardIds.Add((Choice.Module?TEXT("m:"):TEXT("w:"))+Id);
		TextButton(CX+16.f*S,CY+127.f*S,CardW-32.f*S,29.f*S,TEXT("View / choose mount"),TEXT("shop_start_pick"),Token,ShopCard,ShopInk,.85f);
		if(Hovered(CX,CY,CardW,CardH))ItemTooltip=Q.bOk?FString::Printf(TEXT("After purchase: %d cr"),FMath::FloorToInt(P.Credits-Q.Cost)):Q.Why;
	}
	TextButton(X,Y0+720.f*S,240.f*S,38.f*S,TEXT("All weapons"),TEXT("shop_tab"),0,ShopCard,ShopBlue,.88f);
	TextButton(X+254.f*S,Y0+720.f*S,240.f*S,38.f*S,TEXT("All modules"),TEXT("shop_tab"),1,ShopCard,ShopBlue,.88f);
	Text(TEXT("Opening money is granted once per match. Saving is a valid choice."),X,Y0+771.f*S,ShopMuted,.82f,0,false,Width);
}

void ARobotDuelHUD::DrawShopPlan(ARobotWar* War,float X0,float Y,float W)
{
	const auto& Build=FRobotGarage::BuildInPlay();const int32 Buyer=War?War->LocalEconomyIndex():INDEX_NONE;
	if(Build.IsEmpty() || Buyer<0)return;
	const auto& D=URobotDuelDataSubsystem::D(this);const auto& P=War->Economy(Buyer);
	FWarItem Item;FWarQuote Q;FRobotBuildStep Step;
	// only Quote is asked: the plan changes no price, no credits and no loadout
	const int32 At=FRobotGarage::NextStep(D,Build,P,[War,Buyer](const FWarItem& I){return War->Quote(Buyer,I);},&Item,&Q);
	const float H=44.f*S,LabelW=320.f*S,ButtonW=186.f*S;
	Panel(X0,Y,W,H,FLinearColor(.025f,.038f,.05f,.98f),ShopEdge);DrawRect(ShopGold,X0,Y,3.f*S,H);
	Text(FRobotLocale::Format(TEXT("SAVED BUILD  %s"),*FRobotGarage::NameInPlay()),X0+16.f*S,Y+12.f*S,ShopGold,.82f,0,false,LabelW-24.f*S,true);
	if(At==INDEX_NONE || !FRobotGarage::ParseStep(Build[At],Step))
	{
		Text(TEXT("Every step of the saved build is done."),X0+LabelW,Y+12.f*S,ShopMuted,.82f,0,false,W-LabelW-16.f*S,true);
		return;
	}
	Text(FRobotLocale::Format(TEXT("Next, step %d of %d: %s"),At+1,Build.Num(),*FRobotGarage::Describe(D,Step)),X0+LabelW,Y+12.f*S,ShopInk,.82f,0,false,W-LabelW-ButtonW-170.f*S,true);
	const FString Cost=Q.bOk?FRobotLocale::Source(TEXT("%d cr"),Q.Cost):FRobotLocale::Source(TEXT("Save %d cr"),FMath::Max(1,FMath::CeilToInt(Q.Cost-P.Credits)));
	Text(Cost,X0+W-ButtonW-16.f*S,Y+12.f*S,Q.bOk?ShopGold:ShopMuted,.82f,2,false,150.f*S,true);
	TextButton(X0+W-ButtonW-6.f*S,Y+6.f*S,ButtonW,H-12.f*S,TEXT("Show in the shop"),TEXT("shop_plan"),0,ShopCard,ShopBlue,.8f);
}

void ARobotDuelHUD::DrawShop(ARobotWar* War)
{
	if(!War || War->LocalEconomyIndex()<0)return;
	const auto& D=URobotDuelDataSubsystem::D(this);const auto& P=War->Economy(War->LocalEconomyIndex());const auto* R=War->Commander(War->LocalEconomyIndex());const auto* Ch=D.Chassis.Find(P.Lo.Chassis);if(!Ch)return;
	FString Signature=P.Lo.Chassis;for(const auto& Slot:Ch->Slots)Signature+=TEXT("|")+Slot+TEXT(":")+P.Lo.Weapons.FindRef(Slot);
	const uint64* Choice=HandChoiceFrames.Find(TWeakObjectPtr<const ARobotDuelHUD>(this));const bool FreshChoice=Choice && GFrameCounter>=*Choice && GFrameCounter-*Choice<=1;
	if(Signature!=ShopLoadoutSignature || LastShopFrame==MAX_uint64 || GFrameCounter>LastShopFrame+1){if(!FreshChoice)bShopSlotExplicit=false;ShopLoadoutSignature=Signature;}LastShopFrame=GFrameCounter;
	if(!bShopSlotExplicit)
	{
		ShopSlot=-1;for(const TCHAR* Hand:{TEXT("armL"),TEXT("armR")}){const int32 I=Ch->Slots.Find(Hand);if(I!=INDEX_NONE && P.Lo.Weapons.FindRef(Hand).IsEmpty()){ShopSlot=I;break;}}
		if(ShopSlot<0)for(int32 I=0;I<Ch->Slots.Num();++I)if(P.Lo.Weapons.FindRef(Ch->Slots[I]).IsEmpty()){ShopSlot=I;break;}if(ShopSlot<0)ShopSlot=0;
	}
	War->ShopItems.Reset();ShopCardIds.Reset();const float OldS=S;constexpr float PW=1260.f,PH=800.f;
	const float PlanH=FRobotGarage::BuildInPlay().IsEmpty()?0.f:52.f; // a garage robot's saved build, in a strip under the window
	S=FMath::Min(OldS,FMath::Min(Canvas->ClipX/(PW+20.f),Canvas->ClipY/(PH+PlanH+20.f)));
	ON_SCOPE_EXIT{S=OldS;};
	const float X0=(Canvas->ClipX-PW*S)*.5f,Y0=(Canvas->ClipY-(PH+PlanH)*S)*.5f;
	auto Finish=[&]{if(PlanH>0.f)DrawShopPlan(War,X0,Y0+(PH+8.f)*S,PW*S);DrawShopKeys(War,X0,Y0);S=OldS;};
	Panel(X0,Y0,PW*S,PH*S,FLinearColor(.025f,.038f,.05f,.98f),ShopEdge);DrawRect(ShopBlue,X0,Y0,PW*S,3.f*S);
	const bool bHire=War->UsesTeamCourtyards() && !War->HasFixedTeams() && War->HangarOpen() && R && War->AtBase(R) && R->IsShopSafe();
	// Keep the translated title clear of the hire button and opening countdown.
	const float TitleMax=(bHire || War->OpeningPurchasePhase()?510.f-22.f-14.f:920.f-22.f-16.f)*S;
	Text(War->OpeningPurchasePhase()?TEXT("PREPARE YOUR LOADOUT"):TEXT("SALVAGE / ARMORY"),X0+22.f*S,Y0+16.f*S,ShopInk,War->OpeningPurchasePhase()?1.12f:1.18f,0,false,TitleMax,true);
	if(War->OpeningPurchasePhase())if(const auto* G=ARobotDuelGameMode::View(this))Text(FString::Printf(TEXT("Battle in %d s"),FMath::CeilToInt(G->Countdown)),X0+700.f*S,Y0+20.f*S,ShopBlue,.94f,2,false,200.f*S);
	if(bHire)TextButton(X0+510.f*S,Y0+14.f*S,190.f*S,40.f*S,TEXT("Hire robots"),TEXT("shop_hangar"),0,ShopCard,ShopInk,.9f);
	Text(FString::Printf(TEXT("%d cr"),FMath::FloorToInt(P.Credits)),X0+920.f*S,Y0+20.f*S,ShopGold,1.05f,2);
	TextButton(X0+1088.f*S,Y0+14.f*S,150.f*S,40.f*S,FRobotLocale::Format(TEXT("Close  [%s]"),*RobotControlHints::Key(ERobotAimBinding::Shop)),TEXT("closeshop"),0,ShopCard,ShopInk,.9f);
	DrawRect(ShopEdge,X0+20.f*S,Y0+68.f*S,1220.f*S,1.f);
	// Fixed-size window: categories and pages replace the former dense all-items list.
	const TCHAR* Tabs[]={TEXT("Start here"),TEXT("Weapons"),TEXT("Modules"),TEXT("Fusion"),TEXT("Service"),TEXT("MK levels")};const int32 TabIds[]={5,0,1,4,2,3};
	const TCHAR* TabIcons[]={TEXT("basicMg"),TEXT("mg"),TEXT("coolant"),TEXT("autocannon"),TEXT("repairDrone"),TEXT("armor")};
	for(int32 I=0;I<6;++I)
	{
		const float Y=Y0+(92.f+I*45.f)*S;const bool Sel=ShopTab==TabIds[I];
		DrawRect(Sel?FLinearColor(.10f,.25f,.31f):ShopCard,X0+16.f*S,Y,164.f*S,40.f*S);if(Sel)DrawRect(ShopBlue,X0+16.f*S,Y,3.f*S,40.f*S);
		DrawLoadoutIcon(TabIcons[I],I==2 || I>=4,X0+27.f*S,Y+8.f*S,25.f*S,Sel?ShopBlue:ShopMuted,true);Text(ShopLabel(Tabs[I]),X0+61.f*S,Y+10.f*S,Sel?ShopInk:ShopMuted,.88f,0,false,113.f*S,true);AddButton(X0+16.f*S,Y,164.f*S,40.f*S,TEXT("shop_tab"),TabIds[I]);
	}
	Text(TEXT("YOUR FRAME"),X0+25.f*S,Y0+380.f*S,ShopMuted,.82f,0,false,150.f*S,true);
	Text(Ch->Name,X0+25.f*S,Y0+409.f*S,ShopInk,.9f,0,false,150.f*S,true);
	if(R){Text(FString::Printf(TEXT("%.1f / %.1f t"),R->Stats.PayloadUsed,R->Stats.Capacity),X0+25.f*S,Y0+439.f*S,ShopMuted,.82f,0,false,150.f*S,true);}
	int32 Sockets=0;for(const auto& Id:P.Lo.Modules)Sockets+=!Id.IsEmpty();Text(FString::Printf(TEXT("Sockets  %d / %d"),Sockets,Ch->Sockets),X0+25.f*S,Y0+469.f*S,ShopMuted,.82f,0,false,150.f*S,true);
	Text(TEXT("YOUR MOUNTS"),X0+25.f*S,Y0+500.f*S,ShopMuted,.82f,0,false,150.f*S,true);
	for(int32 I=0;I<Ch->Slots.Num();++I)
	{
		const FString Id=P.Lo.Weapons.FindRef(Ch->Slots[I]);const bool Empty=Id.IsEmpty();const float X=X0+23.f*S,Y=Y0+(530.f+I*64.f)*S;
		const auto C=Empty?FLinearColor(.37f,.94f,.62f):ShopInk;Panel(X,Y,155.f*S,62.f*S,ShopCard,ShopSlot==I?ShopBlue:Empty?C:ShopEdge);
		Text(ShortMount(Ch->Slots[I]),X+6.f*S,Y+3.f*S,ShopMuted,.82f,0,false,87.f*S,true);RobotHudInput::Draw(*this,MountInput(Ch->Slots[I]),X+100.f*S,Y+3.f*S,47.f*S,20.f*S,ShopMuted);
		if(!Empty)DrawLoadoutIcon(Id,false,X+6.f*S,Y+31.f*S,18.f*S,MkColor(P.Wl.FindRef(Id)+1));
		Text(Empty?TEXT("EMPTY"):GunName(D,Id),X+(Empty?6.f:30.f)*S,Y+31.f*S,C,.82f,0,false,(Empty?143.f:120.f)*S,true);AddButton(X,Y,155.f*S,62.f*S,TEXT("shop_slot"),I);
		if(Hovered(X,Y,155.f*S,62.f*S))ItemTooltip=FRobotDisplay::Ready(FRobotLocale::Tr(MountName(Ch->Slots[I]))+TEXT(": ")+FRobotLocale::Tr(GunName(D,Id))+(Empty?FRobotLocale::Tr(TEXT(" - free mount")):FString::Printf(TEXT(" MK%d"),P.Wl.FindRef(Id)+1)));
	}
	const float CX=X0+204.f*S,CW=746.f*S,RX=X0+974.f*S,RW=264.f*S;
	if(!ShopKeys || ShopKeys->bCategories){DrawShopCategories(War,Y0,CX,RX+RW-CX);Finish();return;}
	if(ShopTab==5){DrawShopStart(War,Y0,CX,RX+RW-CX);Finish();return;}
	if(ShopTab==4){DrawFusionTree(War,X0,Y0,CX,CW,RX,RW);Finish();return;}
	const TCHAR* Title=ShopTab==0?TEXT("WEAPON CATALOG"):ShopTab==1?TEXT("MODULE CATALOG"):ShopTab==2?TEXT("FIELD SERVICE"):ShopTab==4?TEXT("FUSION TIERS I / II / III"):TEXT("WEAPON MK UPGRADES");
	const bool bBack=!ShopRecipeHistory.IsEmpty();
	const bool bPriceFilter=ShopTab==0 || ShopTab==1;
	const float BackW=210.f*S,PriceFilterW=bPriceFilter?252.f*S:0.f;
	Text(Title,CX,Y0+91.f*S,ShopInk,1.f,0,false,CW-PriceFilterW-(bBack?BackW+12.f*S:0.f),true);
	if(bBack)TextButton(CX+CW-PriceFilterW-BackW,Y0+86.f*S,BackW,34.f*S,TEXT("Back to recipe"),TEXT("shop_recipe_back"),0,ShopCard,ShopBlue,.82f);
	if(ShopTab==0 || ShopTab==1)TextButton(CX+CW-240.f*S,Y0+86.f*S,240.f*S,34.f*S,bShopAffordableOnly?TEXT("Affordable only: ON"):TEXT("Affordable only: OFF"),TEXT("shop_affordable"),0,bShopAffordableOnly?FLinearColor(.12f,.33f,.40f):ShopCard,bShopAffordableOnly?ShopInk:ShopMuted,.82f);
	// Widths are the original chips. A label that is still wider shrinks inside the chip; the row does not grow.
	auto FilterButtons=[&](const TArray<const TCHAR*>& Labels,const TArray<float>& Widths,float Gap,const FLinearColor& OnFill,const FLinearColor& OnInk,const FLinearColor& OffInk)
	{
		float X=CX;
		for(int32 I=0;I<Labels.Num() && I<Widths.Num();++I)
		{
			TextButton(X,Y0+128.f*S,Widths[I]*S,40.f*S,ShopLabel(Labels[I]),TEXT("shop_group"),I,ShopGroup==I?OnFill:ShopCard,ShopGroup==I?OnInk:OffInk,.85f);
			X+=(Widths[I]+Gap)*S;
		}
	};
	auto Intro=[&](const FRobotDisplay& Line)
	{
		const TArray<FString> Rows=Wrap(Line,.86f,CW);const int32 N=FMath::Min(2,Rows.Num());
		for(int32 I=0;I<N;++I)Text(FRobotDisplay::Ready(Rows[I]),CX,Y0+(137.f+I*20.f)*S,ShopMuted,.86f,0,false,CW,true);
		if(Rows.Num()>N && Hovered(CX,Y0+137.f*S,CW,44.f*S))ItemTooltip=FRobotDisplay::Ready(FRobotLocale::Shown(Line));
	};
	TArray<FString> Items;
	if(ShopTab==0)
	{
		const TCHAR* Groups[]={TEXT("All"),TEXT("Guns"),TEXT("Energy"),TEXT("Explosive"),TEXT("Close range")};const int32 GroupIds[]={0,5,2,3,4};
		const float Widths[]={72,133,122,152,180};float GX=CX;
		for(int32 I=0;I<5;++I){const int32 Id=GroupIds[I];TextButton(GX,Y0+128.f*S,Widths[I]*S,40.f*S,ShopLabel(Groups[I]),TEXT("shop_group"),Id,ShopGroup==Id?FLinearColor(.12f,.33f,.40f):ShopCard,ShopGroup==Id?ShopInk:ShopMuted,.85f);GX+=(Widths[I]+9.f)*S;}
		for(const auto& Price:D.War.Prices.Weapons)if(const auto* W=D.Weapons.Find(Price.Key))if(!W->bWarOnly && GroupMatches(*W,ShopGroup))
		{
			if(!bShopAffordableOnly){Items.Add(Price.Key);continue;}
			const FString Slot=Ch->Slots.IsValidIndex(ShopSlot)?Ch->Slots[ShopSlot]:FString();const auto Q=War->Quote(War->LocalEconomyIndex(),FWarItem::Gun(Slot,Price.Key));
			if(DisplayCost(Q,Price.Value)<=P.Credits)Items.Add(Price.Key);
		}
		Items.Sort([&](const FString& A,const FString& B){const int32 AP=D.War.Prices.Weapons.FindRef(A),BP=D.War.Prices.Weapons.FindRef(B);if(AP!=BP)return AP<BP;const int32 Name=D.Weapons.FindChecked(A).Name.Compare(D.Weapons.FindChecked(B).Name,ESearchCase::IgnoreCase);return Name?Name<0:A<B;});
	}
	else if(ShopTab==1)
	{
		FilterButtons({TEXT("All"),TEXT("Passive"),TEXT("Active"),TEXT("Drones")},{138.f,138.f,138.f,138.f},12.f,FLinearColor(.12f,.33f,.40f),ShopInk,ShopMuted);
		for(const auto& Price:D.War.Prices.Modules)if(const auto* M=D.Modules.Find(Price.Key))if(!M->Mk.IsEmpty())
		{
			const int32 Group=M->Type==TEXT("drone")?3:M->Type==TEXT("active")?2:1;
			if(ShopGroup && ShopGroup!=Group)continue;
			if(!bShopAffordableOnly){Items.Add(Price.Key);continue;}
			const auto Q=War->Quote(War->LocalEconomyIndex(),P.Lo.Modules.Contains(Price.Key)?FWarItem::MkUp(Price.Key):FWarItem::Mod(Price.Key));
			if(DisplayCost(Q,Price.Value)<=P.Credits)Items.Add(Price.Key);
		}
		Items.Sort([&](const FString& A,const FString& B){const int32 AP=D.War.Prices.Modules.FindRef(A),BP=D.War.Prices.Modules.FindRef(B);if(AP!=BP)return AP<BP;const int32 Name=D.Modules.FindChecked(A).Name.Compare(D.Modules.FindChecked(B).Name,ESearchCase::IgnoreCase);return Name?Name<0:A<B;});
	}
	else if(ShopTab==4)
	{
		FilterButtons({TEXT("All recipes"),TEXT("For my weapons")},{175.f,220.f},13.f,ShopBlue,ShopInk,ShopInk);
		const FString A=P.Lo.Weapons.FindRef(TEXT("armL")),B=P.Lo.Weapons.FindRef(TEXT("armR"));
		for(int32 I=0;I<D.Fusions.Num();++I){const auto& F=D.Fusions[I];if(!ShopGroup || F.A==A || F.B==A || F.A==B || F.B==B)Items.Add(TEXT("f:")+FString::FromInt(I));}
		Items.Sort([&](const FString& AId,const FString& BId){const auto* ARecipe=Recipe(D,AId);const auto* BRecipe=Recipe(D,BId);const bool AR=ReadyPair(P,*ARecipe),BR=ReadyPair(P,*BRecipe);return AR!=BR?AR:D.Weapons.FindChecked(ARecipe->Result).FuseTier<D.Weapons.FindChecked(BRecipe->Result).FuseTier;});
		if(Items.IsEmpty()){const auto Rows=Wrap(TEXT("No recipe for these weapons. Buy catalogue guns first."),.9f,CW);for(int32 I=0;I<FMath::Min(3,Rows.Num());++I)Text(FRobotDisplay::Ready(Rows[I]),CX,Y0+(220.f+I*22.f)*S,ShopMuted,.9f,0,false,CW,true);}
	}
	else if(ShopTab==2){Items={TEXT("repair"),TEXT("fusion")};Intro(TEXT("Repair the frame, or open the fusion recipe browser."));}
	else
	{
		for(const auto& Gun:P.Lo.Weapons)Items.AddUnique(TEXT("w:")+Gun.Value);Items.Add(TEXT("arm:")+P.Lo.Chassis);Items.Add(TEXT("leg:")+P.Lo.Legs);
		Items.Sort(); // replicated map insertion order must not renumber the same salvage list
		Intro(FString::Printf(TEXT("%d matching salvage pieces = next MK automatically. No shop payment."),D.War.Salvage.Need));
	}
	constexpr int32 PerPage=8;const int32 Pages=FMath::Max(1,FMath::DivideAndRoundUp(Items.Num(),PerPage));ShopPage=FMath::Clamp(ShopPage,0,Pages-1);
	if(bShopFocusSelection){const int32 Selected=Items.Find(ShopSelection);if(Selected>=0)ShopPage=Selected/PerPage;bShopFocusSelection=false;}
	const int32 First=ShopPage*PerPage,Last=FMath::Min(Items.Num(),First+PerPage);if(!Items.Contains(ShopSelection) && !Items.IsEmpty())ShopSelection=Items[First];
	if(Items.IsEmpty())
	{
		ShopSelection.Reset();Text(TEXT("No items match these filters."),CX,Y0+228.f*S,ShopMuted,.94f,0,false,CW);
		if(bShopAffordableOnly)TextButton(CX,Y0+271.f*S,240.f*S,40.f*S,TEXT("Show all prices"),TEXT("shop_affordable"),0,ShopCard,ShopBlue,.88f);
	}
	const float CardW=(CW-14.f*S)*.5f,CardH=118.f*S,GridY=Y0+190.f*S;
	for(int32 I=First;I<Last;++I)
	{
		const FString& Id=Items[I];const int32 Local=I-First;const float X=CX+(Local%2)*(CardW+14.f*S),Y=GridY+(Local/2)*(CardH+12.f*S);const bool Selected=Id==ShopSelection;
		Panel(X,Y,CardW,CardH,Selected?FLinearColor(.075f,.17f,.21f,.98f):ShopCard,Selected?ShopBlue:ShopEdge);
		FString Name,Sub,Price,Icon=Id;int32 MK=1;bool Module=ShopTab==1;
		if(ShopTab==0){const auto& V=D.Weapons.FindChecked(Id);Name=V.Name;Sub=FString::Printf(TEXT("Best %.0fm / %.1ft"),V.Range,V.Weight);const FString Slot=Ch->Slots.IsValidIndex(ShopSlot)?Ch->Slots[ShopSlot]:FString();const auto Q=War->Quote(War->LocalEconomyIndex(),FWarItem::Gun(Slot,Id));Price=FString::Printf(TEXT("%d cr"),DisplayCost(Q,D.War.Prices.Weapons.FindRef(Id)));MK=P.Wl.FindRef(Id)+1;}
		else if(ShopTab==4){const auto* F=Recipe(D,Id);const auto& V=D.Weapons.FindChecked(F->Result);Name=TEXT("Tier ")+TierName(V.FuseTier)+TEXT(": ")+V.Name;Sub=GunName(D,F->A)+TEXT(" + ")+GunName(D,F->B);Price=ReadyPair(P,*F)?TEXT("READY"):FString::Printf(TEXT("%d cr"),URobotDuelDataSubsystem::FusionCost(D,*F));Icon=F->Result;}
		else if(ShopTab==1){const auto& V=D.Modules.FindChecked(Id);Name=V.Name;MK=FMath::Max(1,P.Mk.FindRef(Id));Sub=FString::Printf(TEXT("%s  /  %.1f t"),*V.Type,V.Weight);Price=P.Lo.Modules.Contains(Id)?FString::Printf(TEXT("MK%d fitted"),MK):FString::Printf(TEXT("%d cr"),D.War.Prices.Modules.FindRef(Id));}
		else if(ShopTab==2){Name=Id==TEXT("repair")?TEXT("Full repair"):TEXT("Weapon fusion");Sub=Id==TEXT("repair")?TEXT("Parts, plates and pilot"):TEXT("Combine matching arm guns");Price=Id==TEXT("repair")?FString::Printf(TEXT("%d cr"),War->RepairCost(R)):TEXT("View recipe");Icon=Id==TEXT("repair")?TEXT("repairDrone"):TEXT("autocannon");Module=Id==TEXT("repair");}
		else {Name=War->LootLabel(Id);MK=War->SalvageLevel(P,Id)+1;Sub=FString::Printf(TEXT("%d / %d pieces"),War->SalvageCount(War->LocalEconomyIndex(),Id),D.War.Salvage.Need);Price=FString::Printf(TEXT("MK%d"),MK);Icon=Id.StartsWith(TEXT("w:"))?Id.Mid(2):TEXT("armor");Module=!Id.StartsWith(TEXT("w:"));}
		DrawLoadoutIcon(Icon,Module,X+14.f*S,Y+17.f*S,38.f*S,MkColor(MK));
		const auto Lines=Wrap(Name,.91f,CardW-110.f*S);for(int32 L=0;L<FMath::Min(2,Lines.Num());++L)Text(FRobotDisplay::Ready(Lines[L]),X+66.f*S,Y+(15.f+L*24.f)*S,ShopInk,.91f,0,false,CardW-110.f*S,true);
		float PriceW=0.f,PriceH=0.f;const FString PriceShown=FRobotLocale::Shown(FRobotDisplay(Price));GetTextSize(PriceShown,PriceW,PriceH,GEngine->GetMediumFont(),TextFontScale(.85f));
		const float PriceBox=FMath::Clamp(PriceW+6.f*S,48.f*S,CardW*.46f),SubBox=FMath::Max(36.f*S,CardW-26.f*S-PriceBox);
		Text(Sub,X+14.f*S,Y+76.f*S,ShopMuted,.82f,0,false,SubBox,true);Text(FRobotDisplay::Ready(PriceShown),X+CardW-12.f*S,Y+76.f*S,ShopGold,.85f,2,false,PriceBox,true);
		const int32 Index=ShopCardIds.Add(Id);AddButton(X,Y,CardW,CardH,TEXT("shop_select"),Index);if(Hovered(X,Y,CardW,CardH))ItemTooltip=FRobotDisplay::Ready(FRobotLocale::Tr(Name)+TEXT(" | ")+FRobotLocale::Tr(Sub));
	}
	Text(FString::Printf(TEXT("%d items"),Items.Num()),CX,Y0+728.f*S,ShopMuted,.82f);
	if(!ShopRecipeHistory.IsEmpty())TextButton(CX+180.f*S,Y0+718.f*S,210.f*S,38.f*S,TEXT("Back to recipe"),TEXT("shop_recipe_back"),0,ShopCard,ShopBlue,.82f);
	TextButton(CX+CW-228.f*S,Y0+718.f*S,54.f*S,38.f*S,TEXT("<"),TEXT("shop_page"),-1,ShopCard,ShopInk,.9f);Text(FString::Printf(TEXT("%d / %d"),ShopPage+1,Pages),CX+CW-113.f*S,Y0+729.f*S,ShopMuted,.85f,1);TextButton(CX+CW-54.f*S,Y0+718.f*S,54.f*S,38.f*S,TEXT(">"),TEXT("shop_page"),1,ShopCard,ShopInk,.9f);
	Panel(RX,Y0+91.f*S,RW,665.f*S,FLinearColor(.045f,.065f,.082f,.98f),ShopEdge);
	if(!ShopSelection.IsEmpty())
	{
		const FString Id=ShopSelection;const auto* Fusion=ShopTab==4?Recipe(D,Id):nullptr;FString Name=Fusion?TEXT("Tier ")+TierName(D.Weapons.FindChecked(Fusion->Result).FuseTier)+TEXT(": ")+GunName(D,Fusion->Result):ShopTab==0?D.Weapons.FindRef(Id).Name:ShopTab==1?D.Modules.FindRef(Id).Name:ShopTab==2?(Id==TEXT("repair")?TEXT("Full repair"):TEXT("Weapon fusion")):War->LootLabel(Id);
		const auto Lines=Wrap(Name,1.f,RW-28.f*S);for(int32 I=0;I<FMath::Min(3,Lines.Num());++I)Text(FRobotDisplay::Ready(Lines[I]),RX+14.f*S,Y0+(108.f+I*24.f)*S,ShopInk,1.f,0,false,RW-28.f*S,true);
		if(Lines.Num()>3 && Hovered(RX+14.f*S,Y0+108.f*S,RW-28.f*S,72.f*S))ItemTooltip=FRobotDisplay::Ready(FRobotLocale::Tr(Name));
		const bool Module=ShopTab==1 || (ShopTab==2 && Id==TEXT("repair")) || (ShopTab==3 && !Id.StartsWith(TEXT("w:")));const FString Icon=Fusion?Fusion->Result:ShopTab<2?Id:ShopTab==2?(Module?TEXT("repairDrone"):TEXT("autocannon")):Id.StartsWith(TEXT("w:"))?Id.Mid(2):TEXT("armor");
		const float IconSize=(Fusion?44.f:68.f)*S;const int32 MK=ShopTab==1?FMath::Max(1,P.Mk.FindRef(Id)):ShopTab==0?P.Wl.FindRef(Id)+1:1;DrawLoadoutIcon(Icon,Module,RX+(RW-IconSize)*.5f,Y0+194.f*S,IconSize,MkColor(MK));
		float DY=Y0+(Fusion?246.f:281.f)*S;FWarItem Item;bool CanPurchase=false;
		auto Detail=[&](const FString& Label,const FString& Value)
		{
			const float Gap=8.f*S,Row=RW-28.f*S,LabelMax=Row*.58f,ValueMax=Row-LabelMax-Gap;
			Text(Label,RX+14.f*S,DY,ShopMuted,.82f,0,false,LabelMax,true);Text(Value,RX+RW-14.f*S,DY,ShopInk,.88f,2,false,ValueMax,true);DY+=31.f*S;
		};
		if(ShopTab==0)
		{
			const auto& V=D.Weapons.FindChecked(Id);Detail(TEXT("Damage"),FString::Printf(TEXT("%.0f"),V.Damage));Detail(TEXT("Fire rate"),FString::Printf(TEXT("%.1f /s"),V.FireRate));Detail(TEXT("Best use"),FString::Printf(TEXT("%.0f m"),V.Range));Detail(TEXT("Reach"),FRobotBallistics::Unlimited(V)?TEXT("Unlimited"):TEXT("Fuel jet"));Detail(TEXT("Payload"),FString::Printf(TEXT("%.1f t"),V.Weight));
			DY+=12.f*S;Text(TEXT("FIT TO MOUNT"),RX+14.f*S,DY,ShopMuted,.82f);DY+=32.f*S;ShopSlot=FMath::Clamp(ShopSlot,0,FMath::Max(0,Ch->Slots.Num()-1));
			for(int32 I=0;I<Ch->Slots.Num();++I){const auto Equipped=P.Lo.Weapons.FindRef(Ch->Slots[I]);const bool Empty=Equipped.IsEmpty();const float BX=RX+(14.f+(I%2)*122.f)*S,BY=DY+(I/2)*78.f*S;DrawRect(ShopSlot==I?FLinearColor(.13f,.32f,.39f):ShopCard,BX,BY,114.f*S,70.f*S);Outline(BX,BY,114.f*S,70.f*S,Empty?FLinearColor(.37f,.94f,.62f):ShopEdge);Text(ShortMount(Ch->Slots[I]),BX+57.f*S,BY+3.f*S,ShopInk,.82f,1,false,106.f*S,true);Text(Empty?TEXT("EMPTY"):GunName(D,Equipped,true),BX+57.f*S,BY+36.f*S,Empty?FLinearColor(.37f,.94f,.62f):ShopMuted,.82f,1,false,106.f*S,true);AddButton(BX,BY,114.f*S,70.f*S,TEXT("shop_slot"),I);if(Hovered(BX,BY,114.f*S,70.f*S))ItemTooltip=FRobotDisplay::Ready(FRobotLocale::Tr(MountName(Ch->Slots[I]))+TEXT(": ")+FRobotLocale::Tr(GunName(D,Equipped)));}
			if(Ch->Slots.IsValidIndex(ShopSlot))
			{
				const auto Slot=Ch->Slots[ShopSlot];Item=FWarItem::Gun(Slot,Id);CanPurchase=true;
				const auto Current=P.Lo.Weapons.FindRef(Slot);
				if((Slot==TEXT("armL") || Slot==TEXT("armR")) && !Current.IsEmpty())
				{
					const int32 Match=D.Fusions.IndexOfByPredicate([&](const FFusionRecipe& F){return (F.A==Current && F.B==Id)||(F.A==Id && F.B==Current);});
					if(Match>=0)
					{
						// Buying a partner can complete a recipe directly in this hand.
						// Keep the ordinary replacement as an explicit separate choice.
						const auto Fuse=FWarItem::Assemble(Slot,Match);const auto FQ=War->Quote(War->LocalEconomyIndex(),Fuse),RQ=War->Quote(War->LocalEconomyIndex(),Item);
						Text(TEXT("COMBINE IN THIS HAND"),RX+14.f*S,Y0+640.f*S,ShopBlue,.82f,0,false,RW-28.f*S,true);
						Text(TEXT("-> ")+GunName(D,D.Fusions[Match].Result),RX+14.f*S,Y0+667.f*S,ShopInk,.82f,0,false,RW-28.f*S,true);
						const int32 RawIndex=War->ShopItems.Add(Item),FuseIndex=War->ShopItems.Add(Fuse);
						const float BX=RX+14.f*S,BW=RW-28.f*S;
						TextButton(BX,Y0+696.f*S,BW,25.f*S,RQ.bOk?FString::Printf(TEXT("Replace only / %d cr"),RQ.Cost):RQ.Why,TEXT("buy"),RawIndex,ShopCard,ShopMuted,.82f);if(!RQ.bOk)Buttons.Last().bEnabled=false;
						TextButton(BX,Y0+727.f*S,BW,29.f*S,FQ.bOk?FString::Printf(TEXT("Buy + fuse / %d cr"),FQ.Cost):FQ.bShort?FString::Printf(TEXT("Fusion needs %d cr"),FMath::CeilToInt(FQ.Cost-P.Credits)):FQ.Why,TEXT("buy"),FuseIndex,FQ.bOk?FLinearColor(.17f,.58f,.67f):ShopCard,FQ.bOk?ShopInk:ShopMuted,.82f);if(!FQ.bOk)Buttons.Last().bEnabled=false;
						CanPurchase=false;
					}
				}
			}
		}
		else if(ShopTab==1)
		{
			const auto& V=D.Modules.FindChecked(Id);Detail(TEXT("Type"),V.Type);Detail(TEXT("Payload"),FString::Printf(TEXT("%.1f t"),V.Weight));Detail(TEXT("Current MK"),P.Lo.Modules.Contains(Id)?FString::Printf(TEXT("MK%d"),MK):TEXT("Not fitted"));
			const auto Description=Wrap(V.Desc,.86f,RW-28.f*S);const float DescTop=DY;DY+=12.f*S;int32 DescDrawn=0;const float CopyBottom=Y0+630.f*S;for(int32 I=0;I<Description.Num() && DY+14.f*S<=CopyBottom;++I){Text(FRobotDisplay::Ready(Description[I]),RX+14.f*S,DY,ShopMuted,.86f);DY+=25.f*S;++DescDrawn;}if(DescDrawn<Description.Num() && Hovered(RX+14.f*S,DescTop,RW-28.f*S,FMath::Max(20.f*S,DY-DescTop)))ItemTooltip=FRobotDisplay::Ready(FRobotLocale::Tr(V.Desc));
			Item=P.Lo.Modules.Contains(Id)?FWarItem::MkUp(Id):FWarItem::Mod(Id);CanPurchase=true;
		}
		else if(Fusion)
		{
			Text(TEXT("REQUIRED ARM PAIR"),RX+14.f*S,DY,ShopMuted,.82f);DY+=32.f*S;
			const int32 RecipeIndex=FCString::Atoi(*Id.Mid(2));
			for(int32 I=0;I<2;++I)
			{
				const auto Fit=IngredientFit(D,P,*Fusion,I);const int32 Token=RecipeIndex*2+I;const float BX=RX+14.f*S,BW=RW-28.f*S;
				const float TextH=Text(GunName(D,Fit.Id),BX,DY,ShopBlue,.85f,0,false,BW,true);DrawLine(BX,DY+TextH+1.f*S,BX+BW,DY+TextH+1.f*S,ShopBlue*.7f,1.f);AddButton(BX,DY,BW,29.f*S,TEXT("shop_ingredient_open"),Token);
				FString Label,Hint;bool Enabled=false;FName Action=TEXT("shop_ingredient_buy");int32 ButtonArg=Token;FLinearColor Fill=ShopCard;
				if(Fit.Have)Label=TEXT("Fitted ")+ShortMount(Fit.Slot);
				else if(!Fit.TwoHands)Label=TEXT("Needs two hands");
				else if(!D.War.Prices.Weapons.Contains(Fit.Id)){for(int32 J=0;J<D.Fusions.Num();++J)if(D.Fusions[J].Result==Fit.Id){Label=TEXT("Craft ingredient");Action=TEXT("shop_recipe_open");ButtonArg=J;Enabled=true;break;}if(Label.IsEmpty())Label=TEXT("Not sold");}
				else
				{
					const auto Q=War->Quote(War->LocalEconomyIndex(),FWarItem::Gun(Fit.Slot,Fit.Id));const bool Replace=!Fit.Current.IsEmpty();Enabled=Q.bOk;
					Label=Q.bOk?FString::Printf(TEXT("%s / %d cr"),Replace?TEXT("Replace"):Fit.Slot==TEXT("armL")?TEXT("Buy L"):TEXT("Buy R"),Q.Cost):Q.bShort?FString::Printf(TEXT("Need %d cr"),FMath::CeilToInt(Q.Cost-P.Credits)):Q.Why;
					Hint=Replace?TEXT("Replace ")+MountName(Fit.Slot)+TEXT(": ")+GunName(D,Fit.Current):TEXT("Fit in empty ")+MountName(Fit.Slot);if(Enabled)Fill=Replace?FLinearColor(.48f,.25f,.08f):FLinearColor(.10f,.30f,.35f);
				}
				const float BY=DY+31.f*S;if(Enabled)TextButton(BX,BY,BW,32.f*S,Label,Action,ButtonArg,Fill,ShopInk,.82f);else {DrawRect(ShopCard,BX,BY,BW,32.f*S);Text(Label,BX+BW*.5f,BY+4.f*S,Fit.Have?FLinearColor(.37f,.94f,.62f):ShopMuted,.82f,1,false,BW-8.f*S,true);AddButton(BX,BY,BW,32.f*S,Action,ButtonArg,false);}
				if(Hovered(BX,DY,BW,64.f*S))ItemTooltip=FRobotDisplay::Ready(FRobotLocale::Tr(GunName(D,Fit.Id))+TEXT(" | ")+FRobotLocale::Tr(Hint.IsEmpty()?Label:Hint)+FRobotLocale::Tr(TEXT(". Click the name to view the weapon or its recipe.")));DY+=72.f*S;
			}
			const auto& Result=D.Weapons.FindChecked(Fusion->Result);Detail(TEXT("Base DPS"),FString::Printf(TEXT("%.0f"),Result.Damage*FMath::Max(1,Result.Pellets)*Result.FireRate));Detail(TEXT("Best use"),FString::Printf(TEXT("%.0f m"),Result.Range));
			const int32 ResultLevel=FMath::Max(P.Wl.FindRef(Fusion->Result),URobotDuelDataSubsystem::FusedLevel(D,P.Wl.FindRef(Fusion->A),P.Wl.FindRef(Fusion->B)));Detail(TEXT("Result MK"),FString::Printf(TEXT("MK%d"),ResultLevel+1));DY+=10.f*S;
			for(const TCHAR* Line:{TEXT("Result: RIGHT hand"),TEXT("LEFT hand: EMPTY"),TEXT("MK from salvage")}){const float Height=Text(Line,RX+14.f*S,DY,ShopMuted,.82f,0,false,RW-28.f*S,true);DY+=FMath::Max(28.f*S,Height+3.f*S);}
			if(ReadyPair(P,*Fusion)){Item=FWarItem::Fuse();CanPurchase=true;}
			else Text(TEXT("Equip this pair to fuse"),RX+14.f*S,Y0+657.f*S,ShopGold,.82f,0,false,RW-28.f*S,true);
		}
		else if(ShopTab==2)
		{
			Item=Id==TEXT("repair")?FWarItem::Fix():FWarItem::Fuse();CanPurchase=true;const FString DescSource=Id==TEXT("repair")?TEXT("Restore damaged components, armor plates and the pilot. Your current weapons and modules stay fitted."):TEXT("Fit a compatible pair in the left and right arms. Fusion creates the recipe's stronger weapon.");const auto Description=Wrap(DescSource,.9f,RW-28.f*S);const float DescTop=DY;int32 DescDrawn=0;const float CopyBottom=Y0+630.f*S;for(const auto& Line:Description){if(DY+14.f*S>CopyBottom)break;Text(FRobotDisplay::Ready(Line),RX+14.f*S,DY,ShopMuted,.9f);DY+=27.f*S;++DescDrawn;}if(DescDrawn<Description.Num() && Hovered(RX+14.f*S,DescTop,RW-28.f*S,FMath::Max(20.f*S,DY-DescTop)))ItemTooltip=FRobotDisplay::Ready(FRobotLocale::Tr(DescSource));
		}
		else {Detail(TEXT("Current MK"),FString::Printf(TEXT("MK%d"),War->SalvageLevel(P,Id)+1));Detail(TEXT("Collected"),FString::Printf(TEXT("%d / %d"),War->SalvageCount(War->LocalEconomyIndex(),Id),D.War.Salvage.Need));Detail(TEXT("Next"),War->SalvageLevel(P,Id)+1<D.War.Salvage.MaxMk?FString::Printf(TEXT("MK%d"),War->SalvageLevel(P,Id)+2):TEXT("MAX"));const FString SalvageNote=TEXT("Pick up matching weapon pieces during combat. The next MK applies automatically; it is not a credit purchase.");const auto SalvageLines=Wrap(SalvageNote,.86f,RW-28.f*S);const float NoteTop=DY;int32 NoteDrawn=0;const float CopyBottom=Y0+630.f*S;for(const auto& L:SalvageLines){if(DY+18.f*S+14.f*S>CopyBottom)break;Text(FRobotDisplay::Ready(L),RX+14.f*S,DY+18.f*S,ShopMuted,.86f);DY+=27.f*S;++NoteDrawn;}if(NoteDrawn<SalvageLines.Num() && Hovered(RX+14.f*S,NoteTop,RW-28.f*S,FMath::Max(20.f*S,DY+18.f*S-NoteTop)))ItemTooltip=FRobotDisplay::Ready(FRobotLocale::Tr(SalvageNote));}
		if(CanPurchase)
		{
			const auto Q=War->Quote(War->LocalEconomyIndex(),Item);const int32 Index=War->ShopItems.Add(Item);const FString Current=Item.T==EWarItem::Weapon?P.Lo.Weapons.FindRef(Item.Slot):FString();const bool Replace=!Current.IsEmpty();const FString Reason=Q.bOk?(Replace?TEXT("REPLACES ")+GunName(D,Current):Item.T==EWarItem::Weapon?TEXT("Fits EMPTY ")+MountName(Item.Slot):Fusion?TEXT("Both inputs consumed"):TEXT("Ready to fit")):Q.Why;
			const auto ReasonLines=Wrap(Reason,.82f,RW-28.f*S);const int32 ReasonN=FMath::Min(2,ReasonLines.Num());for(int32 I=0;I<ReasonN;++I)Text(FRobotDisplay::Ready(ReasonLines[I]),RX+14.f*S,Y0+(645.f+I*24.f)*S,Q.bOk?ShopBlue:ShopMuted,.82f,0,false,RW-28.f*S,true);if(ReasonLines.Num()>ReasonN && Hovered(RX+14.f*S,Y0+645.f*S,RW-28.f*S,48.f*S))ItemTooltip=FRobotDisplay::Ready(FRobotLocale::Shown(FRobotDisplay(Reason)));
			const float BX=RX+14.f*S,BY=Y0+702.f*S,BW=RW-28.f*S;const FString Label=Q.bOk?FString::Printf(TEXT("%s / %d cr"),Fusion?TEXT("Fuse"):Replace?TEXT("Replace"):TEXT("Buy"),Q.Cost):Q.bShort?FString::Printf(TEXT("Need %d cr"),FMath::CeilToInt(Q.Cost-P.Credits)):Q.Why;
			if(Q.bOk)TextButton(BX,BY,BW,42.f*S,Label,TEXT("buy"),Index,FLinearColor(.17f,.58f,.67f),FLinearColor(.02f,.04f,.05f),.94f);
			else {DrawRect(ShopCard,BX,BY,BW,42.f*S);Text(Label,BX+BW*.5f,BY+11.f*S,ShopMuted,.86f,1,false,BW-10.f*S,true);}
		}
	}
	Text(ShopTab==4?TEXT("Tier I + matching partner -> Tier II; another recipe -> Tier III. MK is separate."):TEXT("Empty hands are selected first. Choose an occupied mount only to replace it."),CX,Y0+771.f*S,ShopMuted,.82f,0,false,PW*S-(CX-X0)-24.f*S,true);
	Finish();
}
