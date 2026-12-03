#include "RobotHudInput.h"
#include "RobotPawn.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/PlayerController.h"
#include "RobotDuelGameMode.h"
#include "Engine/Engine.h"

namespace RobotHudInput
{
const TCHAR* Label(TCHAR Group){return Group=='L'?TEXT("LMB"):Group=='R'?TEXT("RMB"):TEXT("SPACE");}
void Draw(AHUD& H,TCHAR Group,float X,float Y,float W,float Height,const FLinearColor& C)
{
    const float S=Height/22.f;
    H.DrawRect(FLinearColor(.045f,.065f,.08f,.92f),X,Y,W,Height);
    const float In=3*S,MouseW=12*S;
    if(Group=='L' || Group=='R')
    {
        const float MX=X+In,MY=Y+3*S,MH=16*S;
        H.DrawRect(FLinearColor(C.R,C.G,C.B,.14f*C.A),MX,MY,MouseW,MH);
        H.DrawRect(C,MX+(Group=='R'?MouseW*.5f:0),MY,MouseW*.5f,7*S);
        H.DrawLine(MX,MY,MX+MouseW,MY,C,S);H.DrawLine(MX,MY+MH,MX+MouseW,MY+MH,C,S);
        H.DrawLine(MX,MY,MX,MY+MH,C,S);H.DrawLine(MX+MouseW,MY,MX+MouseW,MY+MH,C,S);
        H.DrawLine(MX+MouseW*.5f,MY,MX+MouseW*.5f,MY+7*S,FLinearColor(.03f,.05f,.06f),S);
    }
    const float TX=X+(Group=='S'?3.f:18.f)*S,Avail=W-(TX-X)-3*S;
    float TW=0,TH=0;H.GetTextSize(Label(Group),TW,TH,GEngine->GetSmallFont(),1);
    const float FontScale=FMath::Min(Avail/FMath::Max(1.f,TW),Height*.64f/FMath::Max(1.f,TH));
    H.DrawText(Label(Group),C,TX+(Avail-TW*FontScale)*.5f,Y+(Height-TH*FontScale)*.5f,GEngine->GetSmallFont(),FontScale);
    if(Group=='S')H.DrawLine(X+4*S,Y+Height-3*S,X+W-4*S,Y+Height-3*S,C,S);
}
FString PlayerName(const ARobotPawn& R)
{
    const auto* PS=R.GetPlayerState();
    FString Name=!R.NetSpawn.Pilot.IsEmpty()?R.NetSpawn.Pilot:PS?PS->GetPlayerName():R.RobotName;
    if(Name.IsEmpty())Name=R.RobotName;
    Name.ReplaceInline(TEXT("\r"),TEXT(" "));Name.ReplaceInline(TEXT("\n"),TEXT(" "));Name.ReplaceInline(TEXT("\t"),TEXT(" "));
    return Name.TrimStartAndEnd().Left(48);
}
bool ShowsKeys(const AHUD& Hud,const ARobotPawn& R)
{
    const auto* PC=Hud.GetOwningPlayerController();
    if(!PC || PC->GetPawn()!=&R || R.IsOut())return false;
    const auto* G=ARobotDuelGameMode::View(&Hud);
    return !G || (!G->IsWatchMode() && !G->IsPlayerSpectating());
}
}
