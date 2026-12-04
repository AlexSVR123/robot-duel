#include "RobotDuelHUD.h"
#include "RobotWar.h"
#include "RobotPawn.h"
#include "RobotFusionAssembly.h"
#include "RobotHudInput.h"
#include "Engine/Canvas.h"

struct FRobotFusionShopCache
{
    FString Signature;
    const FRobotDuelData* Data=nullptr;
    TMap<FString,TSharedPtr<RobotFusionAssembly::FNode>> Plans;
};

namespace
{
const FLinearColor Ink(.94f,.96f,.98f),Muted(.64f,.72f,.78f),Gold(1,.77f,.28f),Blue(.32f,.78f,.95f),Green(.37f,.94f,.62f);
const FLinearColor Edge(.24f,.34f,.41f,.9f),Card(.065f,.09f,.115f,.98f);
FString Name(const FRobotDuelData& D,const FString& Id,bool Short=false)
{const auto* G=D.Weapons.Find(Id);return G?(Short && !G->bFused && !G->ShortName.IsEmpty()?G->ShortName:G->Name):TEXT("EMPTY");}
bool Pair(const FWarSide& P,const FFusionRecipe& F)
{const auto A=P.Lo.Weapons.FindRef(TEXT("armL")),B=P.Lo.Weapons.FindRef(TEXT("armR"));return (A==F.A && B==F.B)||(A==F.B && B==F.A);}
int32 Selected(const FRobotDuelData& D,const FString& Id)
{const int32 I=Id.StartsWith(TEXT("f:")) && Id.Mid(2).IsNumeric()?FCString::Atoi(*Id.Mid(2)):INDEX_NONE;return D.Fusions.IsValidIndex(I)?I:INDEX_NONE;}
}

void ARobotDuelHUD::DrawFusionTree(ARobotWar* War,float X0,float Y0,float CX,float CW,float RX,float RW)
{
    const auto& D=URobotDuelDataSubsystem::D(this);const int32 Buyer=War->LocalEconomyIndex();const auto& P=War->Economy(Buyer);const auto& Ch=D.Chassis.FindChecked(P.Lo.Chassis);
    if(!Ch.Slots.IsValidIndex(ShopSlot) || (Ch.Slots[ShopSlot]!=TEXT("armL") && Ch.Slots[ShopSlot]!=TEXT("armR")))
    {ShopSlot=Ch.Slots.Find(TEXT("armL"));if(ShopSlot<0)ShopSlot=Ch.Slots.Find(TEXT("armR"));}
    const FString Hand=Ch.Slots.IsValidIndex(ShopSlot)?Ch.Slots[ShopSlot]:FString(),Existing=P.Lo.Weapons.FindRef(Hand);
    FString Signature=P.Lo.Chassis;for(const auto& Slot:Ch.Slots)Signature+=TEXT("|")+Slot+TEXT(":")+P.Lo.Weapons.FindRef(Slot);
    TArray<FString> LevelKeys;P.Wl.GetKeys(LevelKeys);LevelKeys.Sort();for(const auto& Key:LevelKeys)Signature+=TEXT("|")+Key+TEXT(":")+FString::FromInt(P.Wl.FindRef(Key));
    if(!FusionCache)FusionCache=MakeShared<FRobotFusionShopCache>();
    if(FusionCache->Data!=&D || FusionCache->Signature!=Signature){FusionCache->Plans.Reset();FusionCache->Data=&D;FusionCache->Signature=Signature;}
    auto PlanFor=[&](int32 Index,const FString& Current)
    {
        const FString Key=Current+TEXT(":")+FString::FromInt(Index);if(const auto* Cached=FusionCache->Plans.Find(Key))return *Cached;
        auto N=RobotFusionAssembly::Plan(D,Index,Current,P.Wl);FusionCache->Plans.Add(Key,N);return N;
    };
    int32 Pick=Selected(D,ShopSelection);
    if(Pick<0)
    {
        for(int32 I=0;I<D.Fusions.Num();++I)if(Pair(P,D.Fusions[I])){Pick=I;break;}
        if(Pick<0 && !Existing.IsEmpty())for(int32 I=0;I<D.Fusions.Num();++I)if(PlanFor(I,Existing)){Pick=I;break;}
        if(Pick<0 && D.Fusions.Num())Pick=0;
        if(Pick>=0)ShopSelection=TEXT("f:")+FString::FromInt(Pick);
    }
    const bool bBack=!ShopRecipeHistory.IsEmpty();const float BackW=190.f*S;
    Text(TEXT("FUSION TECH TREE"),CX,Y0+91*S,Ink,1.f,0,false,bBack?CW-BackW-12.f*S:CW,true);
    if(bBack)TextButton(CX+CW-BackW,Y0+86*S,BackW,34*S,TEXT("Back to recipe"),TEXT("shop_recipe_back"),0,Card,Blue,.82f);
    TextButton(CX,Y0+128*S,175*S,40*S,TEXT("All branches"),TEXT("shop_group"),0,ShopGroup==0?FLinearColor(.12f,.33f,.4f):Card,Ink,.85f);
    TextButton(CX+187*S,Y0+128*S,220*S,40*S,TEXT("For my weapons"),TEXT("shop_group"),1,ShopGroup==1?FLinearColor(.12f,.33f,.4f):Card,Ink,.85f);
    const float HintMax=FMath::Max(40.f*S,CW-(187.f+220.f+12.f)*S);
    Text(TEXT("Select a node to assemble"),CX+CW,Y0+141*S,Muted,.8f,2,false,FMath::Min(320.f*S,HintMax),true);
    if(Pick<0)return;
    const auto& F=D.Fusions[Pick];
    auto Plan=PlanFor(Pick,Existing);
    if(!Plan && !Existing.IsEmpty())if(const auto* Old=D.Weapons.Find(Existing);Old && !Old->bFused)Plan=PlanFor(Pick,FString());
    auto DisplayPlan=Plan?Plan:PlanFor(Pick,FString());
    TSet<FString> Branch;RobotFusionAssembly::Dependencies(DisplayPlan,Branch);
    TMap<FString,int32> Representatives;
    auto Price=[&](int32 I){auto N=PlanFor(I,Existing);if(!N)N=PlanFor(I,FString());return N?N->Cost():MAX_int32;};
    for(int32 I=0;I<D.Fusions.Num();++I)
    {
        const auto& Recipe=D.Fusions[I];if(!D.Weapons.Contains(Recipe.Result))continue;
        if(ShopGroup)
        {
            bool Relevant=false;for(const TCHAR* Slot:{TEXT("armL"),TEXT("armR")}){const auto Id=P.Lo.Weapons.FindRef(Slot);Relevant|=!Id.IsEmpty() && bool(PlanFor(I,Id));}
            if(!Relevant && I!=Pick)continue;
        }
        int32* Previous=Representatives.Find(Recipe.Result);
        if(!Previous || I==Pick || (*Previous!=Pick && (Pair(P,Recipe) || (!Pair(P,D.Fusions[*Previous]) && Price(I)<Price(*Previous)))))Representatives.Add(Recipe.Result,I);
    }
    TArray<int32> Columns[3];for(const auto& Entry:Representatives)Columns[FMath::Clamp(D.Weapons.FindChecked(Entry.Key).FuseTier-1,0,2)].Add(Entry.Value);
    for(auto& Column:Columns)Column.Sort([&](int32 A,int32 B){const auto& RA=D.Fusions[A];const auto& RB=D.Fusions[B];const bool AA=Branch.Contains(RA.Result),BB=Branch.Contains(RB.Result);return AA!=BB?AA:Name(D,RA.Result)<Name(D,RB.Result);});
    constexpr int32 PerColumn=5;int32 Pages=1;for(const auto& Column:Columns)Pages=FMath::Max(Pages,FMath::DivideAndRoundUp(Column.Num(),PerColumn));
    if(bShopFocusSelection){ShopPage=0;bShopFocusSelection=false;}ShopPage=FMath::Clamp(ShopPage,0,Pages-1);
    const float Gap=12*S,ColW=(CW-Gap*2)/3,CardH=94*S,Top=Y0+213*S;
    TMap<FString,FBox2D> Boxes;
    for(int32 Col=0;Col<3;++Col)for(int32 Row=0;Row<PerColumn;++Row)
    {
        const int32 At=ShopPage*PerColumn+Row;if(!Columns[Col].IsValidIndex(At))continue;
        const auto& Id=D.Fusions[Columns[Col][At]].Result;const FVector2D Pos(CX+Col*(ColW+Gap),Top+Row*(CardH+9*S));Boxes.Add(Id,FBox2D(Pos,Pos+FVector2D(ColW,CardH)));
    }
    // Only the selected branch gets connectors, keeping the wider catalogue quiet.
    for(const auto& Entry:Representatives)
    {
        const auto& Recipe=D.Fusions[Entry.Value];const auto* To=Boxes.Find(Recipe.Result);if(!To || !Branch.Contains(Recipe.Result))continue;
        for(const auto& Ingredient:{Recipe.A,Recipe.B})if(const auto* From=Boxes.Find(Ingredient);From && From->Max.X<To->Min.X)
        {
            const FVector2D A(From->Max.X,From->GetCenter().Y),B(To->Min.X,To->GetCenter().Y);const float Mid=(A.X+B.X)*.5f;
            DrawLine(A.X,A.Y,Mid,A.Y,Blue*.65f,1.5f*S);DrawLine(Mid,A.Y,Mid,B.Y,Blue*.65f,1.5f*S);DrawLine(Mid,B.Y,B.X,B.Y,Blue*.65f,1.5f*S);
        }
    }
    for(int32 Col=0;Col<3;++Col)
    {
        const float X=CX+Col*(ColW+Gap);Text(FString::Printf(TEXT("TIER %s"),Col==0?TEXT("I"):Col==1?TEXT("II"):TEXT("III")),X,Y0+184*S,Col==0?Blue:Col==1?FLinearColor(.68f,.62f,1):Gold,.86f);
        for(int32 Row=0;Row<PerColumn;++Row)
        {
            const int32 At=ShopPage*PerColumn+Row;if(!Columns[Col].IsValidIndex(At))continue;const int32 Index=Columns[Col][At];const auto& Recipe=D.Fusions[Index];const auto Box=Boxes.FindChecked(Recipe.Result);const float Y=Box.Min.Y;const bool Active=Index==Pick;
            Panel(X,Y,ColW,CardH,Active?FLinearColor(.075f,.19f,.23f,.98f):Card,Active?Gold:Branch.Contains(Recipe.Result)?Blue:Edge);
            DrawLoadoutIcon(Recipe.Result,false,X+9*S,Y+10*S,28*S,MkColor(P.Wl.FindRef(Recipe.Result)+1));
            Text(Name(D,Recipe.Result,true),X+44*S,Y+8*S,Ink,.82f,0,false,ColW-51*S,true);
            Text(Name(D,Recipe.A,true)+TEXT(" + ")+Name(D,Recipe.B,true),X+9*S,Y+37*S,Muted,.73f,0,false,ColW-18*S,true);
            const auto N=PlanFor(Index,Existing);Text(FString::Printf(TEXT("%d cr"),Price(Index)),X+ColW-9*S,Y+64*S,N && N->Cost()<=P.Credits?Green:Muted,.78f,2,false,ColW-18*S);
            const int32 Token=ShopCardIds.Add(TEXT("f:")+FString::FromInt(Index));AddButton(X,Y,ColW,CardH,TEXT("shop_select"),Token);
            if(Hovered(X,Y,ColW,CardH))ItemTooltip=Name(D,Recipe.Result)+TEXT("\n")+Name(D,Recipe.A)+TEXT(" + ")+Name(D,Recipe.B)+TEXT("\nSelected hand only; all missing parts and recipe fees included.");
        }
    }
    Text(TEXT("BASE PARTS -> I -> II -> III"),CX,Y0+737*S,Muted,.76f);
    TextButton(CX+CW-205*S,Y0+729*S,44*S,32*S,TEXT("<"),TEXT("shop_page"),-1,Card,Ink,.82f);Text(FString::Printf(TEXT("%d / %d"),ShopPage+1,Pages),CX+CW-102*S,Y0+735*S,Muted,.82f,1);TextButton(CX+CW-44*S,Y0+729*S,44*S,32*S,TEXT(">"),TEXT("shop_page"),1,Card,Ink,.82f);
    Panel(RX,Y0+91*S,RW,665*S,FLinearColor(.045f,.065f,.082f,.98f),Edge);
    const auto Title=Wrap(Name(D,F.Result),.98f,RW-28*S);for(int32 L=0;L<FMath::Min(2,Title.Num());++L)Text(FRobotDisplay::Ready(Title[L]),RX+14*S,Y0+(108+L*24)*S,Ink,.98f,0,false,RW-28*S,true);
    if(Title.Num()>2 && Hovered(RX+14*S,Y0+108*S,RW-28*S,52*S))ItemTooltip=FRobotDisplay::Ready(FRobotLocale::Tr(Name(D,F.Result)));
    TArray<int32> Variants;for(int32 I=0;I<D.Fusions.Num();++I)if(D.Fusions[I].Result==F.Result)Variants.Add(I);
    if(Variants.Num()>1){const int32 Next=Variants[(Variants.Find(Pick)+1)%Variants.Num()];TextButton(RX+14*S,Y0+166*S,RW-28*S,28*S,FString::Printf(TEXT("Recipe %d / %d  >"),Variants.Find(Pick)+1,Variants.Num()),TEXT("shop_recipe_open"),Next,Card,Blue,.8f);}
    DrawLoadoutIcon(F.Result,false,RX+RW*.5f-25*S,Y0+207*S,50*S,MkColor(Plan?Plan->Level+1:1));
    Text(TEXT("ASSEMBLE IN"),RX+14*S,Y0+268*S,Muted,.8f);
    for(int32 H=0;H<2;++H)
    {
        const FString Slot=H==0?TEXT("armL"):TEXT("armR");const int32 Index=Ch.Slots.Find(Slot);const float X=RX+(14+H*122)*S;const bool Here=Slot==Hand;
        DrawRect(Here?FLinearColor(.13f,.32f,.39f):Card,X,Y0+294*S,114*S,60*S);Outline(X,Y0+294*S,114*S,60*S,Here?Blue:Edge);
        Text(H==0?TEXT("LEFT / LMB"):TEXT("RIGHT / RMB"),X+57*S,Y0+298*S,Ink,.78f,1,false,106*S);
        Text(Name(D,P.Lo.Weapons.FindRef(Slot),true),X+57*S,Y0+326*S,Here?Green:Muted,.73f,1,false,106*S);
        if(Index>=0)AddButton(X,Y0+294*S,114*S,60*S,TEXT("shop_slot"),Index);
    }
    const auto Item=FWarItem::Assemble(Hand,Pick);const auto Q=War->Quote(Buyer,Item);
    auto Bill=[&](const TCHAR* Label,int32 Value,float Y){Text(Label,RX+14*S,Y0+Y*S,Muted,.82f);Text(FString::Printf(TEXT("%d cr"),Value),RX+RW-14*S,Y0+Y*S,Ink,.85f,2);};
    Bill(TEXT("Missing parts"),Plan?Plan->Parts:0,369);Bill(TEXT("Recipe fees"),Plan?Plan->Fees:0,399);
    const bool ReplaceBase=Plan && !Existing.IsEmpty() && Q.ReusedIngredient.IsEmpty() && Existing!=F.Result;
    const FString InputBill=ReplaceBase?FString::Printf(TEXT("Trade-in: %s / -%d cr"),*Name(D,Existing,true),FMath::Max(0,Plan->Cost()-Q.Cost)):Q.ReusedIngredient.IsEmpty()?TEXT("Buys all missing ingredients"):TEXT("Reuses: ")+Name(D,Q.ReusedIngredient,true);
    Text(InputBill,RX+14*S,Y0+430*S,ReplaceBase?Gold:Q.ReusedIngredient.IsEmpty()?Muted:Green,.75f,0,false,RW-28*S);
    const FString Ingredients[]={F.A,F.B};for(int32 I=0;I<2;++I)
    {const float Y=Y0+(462+I*29)*S;Text(Name(D,Ingredients[I],true),RX+14*S,Y,Blue,.78f,0,false,RW-28*S);AddButton(RX+14*S,Y,RW-28*S,27*S,TEXT("shop_ingredient_open"),Pick*2+I);}
    Text(FString::Printf(TEXT("Result MK%d / %.1f t"),Plan?Plan->Level+1:1,D.Weapons.FindChecked(F.Result).Weight),RX+14*S,Y0+527*S,Ink,.82f,0,false,RW-28*S);
    const FString Other=Hand==TEXT("armL")?TEXT("armR"):TEXT("armL");Text(TEXT("Other hand kept: ")+Name(D,P.Lo.Weapons.FindRef(Other),true),RX+14*S,Y0+558*S,Green,.77f,0,false,RW-28*S);
    if(Pair(P,F))
    {
        const auto Legacy=War->Quote(Buyer,FWarItem::Fuse());const int32 Token=War->ShopItems.Add(FWarItem::Fuse());
        Text(TEXT("Optional: consume both fitted guns"),RX+14*S,Y0+602*S,Muted,.72f,0,false,RW-28*S);
        TextButton(RX+14*S,Y0+627*S,RW-28*S,34*S,FString::Printf(TEXT("Fuse pair / %d cr"),Legacy.Cost),TEXT("buy"),Token,Legacy.bOk?FLinearColor(.25f,.29f,.31f):Card,Legacy.bOk?Ink:Muted,.81f);
        if(!Legacy.bOk)Buttons.Last().bEnabled=false;
    }
    else if(!Q.bOk && !Q.bShort){const auto Lines=Wrap(Q.Why,.77f,RW-28*S);for(int32 I=0;I<FMath::Min(2,Lines.Num());++I)Text(FRobotDisplay::Ready(Lines[I]),RX+14*S,Y0+(613+I*28)*S,Gold,.77f,0,false,RW-28*S);}
    const int32 Token=War->ShopItems.Add(Item);const FString Button=Q.bOk?FString::Printf(TEXT("%s %s / %d cr"),ReplaceBase?TEXT("Replace"):TEXT("Assemble"),Hand==TEXT("armL")?TEXT("L"):TEXT("R"),Q.Cost):Q.bShort?FString::Printf(TEXT("Need %d cr"),FMath::CeilToInt(Q.Cost-P.Credits)):TEXT("Cannot assemble here");
    if(Q.bOk)TextButton(RX+14*S,Y0+702*S,RW-28*S,42*S,Button,TEXT("buy"),Token,FLinearColor(.17f,.58f,.67f),FLinearColor(.02f,.04f,.05f),.84f);
    else{DrawRect(Card,RX+14*S,Y0+702*S,RW-28*S,42*S);Text(Button,RX+RW*.5f,Y0+713*S,Muted,.81f,1,false,RW-38*S);}
    Text(TEXT("Assembly includes parts + every recipe fee. Only the selected hand changes. MK comes from salvage."),CX,Y0+777*S,Muted,.76f,0,false,CW+RW+24*S);
}
