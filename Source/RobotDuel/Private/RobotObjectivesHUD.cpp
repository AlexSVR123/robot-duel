#include "RobotDuelHUD.h"
#include "RobotLocale.h"
#include "RobotHudLayout.h"
#include "RobotWar.h"
#include "RobotPawn.h"
#include "RobotArena.h"
#include "RobotVillageScenery.h"
#include "RobotPlayerController.h"
#include "Engine/Canvas.h"
#include "Camera/PlayerCameraManager.h"

namespace
{
	const FLinearColor Blue(.2f,.65f,1.f),Red(1.f,.3f,.22f),White(.9f,.94f,1.f),Amber(1.f,.76f,.18f),Muted(.64f,.73f,.8f);
	FLinearColor TeamColor(int32 T){return T==0?Blue:T==1?Red:White;}
	FString Clock(float T){const int32 I=FMath::Max(0,FMath::CeilToInt(T));return FString::Printf(TEXT("%02d:%02d"),I/60,I%60);}
}

void ARobotDuelHUD::DrawControlBadge(ARobotWar* War,int32 P,float X,float Y,float R,bool Small)
{
	if(!War->PointOwner.IsValidIndex(P))return;
	const bool Contest=War->PointContested(P);
	const int32 Holder=War->PointOwner[P],Attacker=War->PointCapturer(P);
	const FLinearColor Color=TeamColor(Holder);
	// Dark centre remains legible on sand, snow and sky. Ring colour and letter
	// identify the same objective in the world, score strip and minimap.
	DrawRect(FLinearColor(.015f,.028f,.045f,.94f),X-R*.82f,Y-R*.82f,R*1.64f,R*1.64f);
	Circle(X,Y,R,Color,2.f*S,32);
	const float Progress=War->CaptureFraction(P);
	if(Attacker!=INDEX_NONE && (Attacker!=Holder || Progress<.999f))
	{
		const auto Col=TeamColor(Attacker);const int32 Segs=FMath::CeilToInt(48*Progress);
		for(int32 I=0;I<Segs;++I)
		{
			const float A=-PI*.5f+2.f*PI*I/48.f,B=-PI*.5f+2.f*PI*FMath::Min(float(I+1),48*Progress)/48.f;
			DrawLine(X+FMath::Cos(A)*(R+3*S),Y+FMath::Sin(A)*(R+3*S),X+FMath::Cos(B)*(R+3*S),Y+FMath::Sin(B)*(R+3*S),Col,3.f*S);
		}
	}
	if(Contest)
	{
		const float Alpha=.6f+.4f*FMath::Abs(FMath::Sin(GetWorld()->GetRealTimeSeconds()*4));
		Circle(X,Y,R+3*S,FLinearColor(Amber.R,Amber.G,Amber.B,Alpha),3*S,32);
		Text(TEXT("!"),X+R,Y-R-5*S,Amber,Small?.55f:.65f,1);
	}
	Text(War->PointLetter(P),X,Y-(Small?8.f:10.f)*S,Color,Small?.66f:.9f,1);
	if(Hovered(X-R,Y-R,R*2,R*2) && War->PointZones.IsValidIndex(P))
	{
		const auto& Z=War->ZoneList()[War->PointZones[P]];
		ItemTooltip=FRobotLocale::Format(TEXT("%s - %s\n%s%s"),*War->PointLetter(P),*FRobotLocale::Tr(Z.Name),*FRobotLocale::Tr(Holder==0?TEXT("Blue control"):Holder==1?TEXT("Red control"):TEXT("Neutral")),Contest?*FRobotLocale::Tr(TEXT(" / contested")):TEXT(""));
	}
}

void ARobotDuelHUD::DrawObjectives(ARobotDuelGameMode* G,ARobotWar* War)
{
	const float W=Canvas->ClipX,H=Canvas->ClipY,OriginalScale=S;
	TGuardValue<float> Layout(S,RobotHudLayout::Scale(H,UiScale));
	TGuardValue<float> Font(HudTextScale,FMath::Clamp(HudTextScale,.9f,1.25f));
	TGuardValue<bool> Readable(bStatusText,true);
	const float Width=500*S,X=(W-Width)*.5f,Y=8*S;
	const int32 Majority=War->PointZones.Num()/2+1;
	const FLinearColor Fill(.018f,.034f,.052f,.88f),Edge(.3f,.46f,.57f,.5f);
	Panel(X,Y,Width,110*S,Fill,Edge);
	Text(TEXT("SECTOR CONTROL"),X+10*S,Y+5*S,White,.72f,0,false,Width*.5f);
	Text(War->bSectorOvertime?TEXT("OVERTIME"):Clock(War->TimeLimit()-War->T),X+Width-10*S,Y+5*S,War->bSectorOvertime?Amber:White,.76f,2);
	for(int32 Team=0;Team<2;++Team)
	{
		const float Bx=Team==0?X+10*S:X+Width-190*S;
		const float Rate=War->DrainRate(Team);const FLinearColor Col=TeamColor(Team);
		Bar(Bx,Y+32*S,180*S,7*S,War->Reserves[Team]/ARobotWar::StartingReserves,Col);
		Text(FRobotLocale::Format(TEXT("%s  %d"),*FRobotLocale::Tr(Team==0?TEXT("BLUE"):TEXT("RED")),FMath::CeilToInt(War->Reserves[Team])),Team==0?Bx:Bx+180*S,Y+44*S,Col,.76f,Team==0?0:2,false,180*S);
		if(Rate>0)Text(FString::Printf(TEXT("-%.1f/s"),Rate),Team==0?Bx+180*S:Bx,Y+44*S,Amber,.65f,Team==0?2:0);
	}
	const float Step=44*S,Start=W*.5f-(War->PointZones.Num()-1)*Step*.5f;
	for(int32 I=0;I<War->PointZones.Num();++I)DrawControlBadge(War,I,Start+I*Step,Y+82*S,14*S);
	const int32 Local=War->LocalEconomyIndex();
	const auto* R=G->LocalRobot();
	FString Footer;
	if(Local>=0)
	{
		const auto& Wallet=War->Economy(Local);
		Footer=FRobotLocale::Source(TEXT("%d cr"),FMath::FloorToInt(Wallet.Credits));
	}
	else Footer=FRobotLocale::Source(TEXT("Hold %d / %d"),Majority,War->PointZones.Num());
	Text(Footer,X+10*S,Y+82*S,Muted,.66f,0,false,(Width-War->PointZones.Num()*44*S)*.5f-14*S);
	const int32 Held=R?War->PointsHeld(R->Team):War->PointsHeld(0);
	Text(FRobotLocale::Format(TEXT("%d / %d held"),Held,War->PointZones.Num()),X+Width-10*S,Y+82*S,Held>=Majority?TeamColor(R?R->Team:0):Muted,.66f,2,false,100*S);
	if(War->bShopOpen)return;

	// HUD beacons remain visible through terrain; edge chevrons lead the player
	// to offscreen objectives. Ground rings still show the exact capture radius.
	APlayerController* PC=GetOwningPlayerController();
	const FVector Camera=PC && PC->PlayerCameraManager?PC->PlayerCameraManager->GetCameraLocation():FVector::ZeroVector;
	const FRotator View=PC && PC->PlayerCameraManager?PC->PlayerCameraManager->GetCameraRotation():FRotator::ZeroRotator;
	TArray<FBox2D> Placed;
	for(int32 I=0;I<War->PointZones.Num();++I)
	{
		const auto& Z=War->ZoneList()[War->PointZones[I]];const auto C=ARobotArena::ToUE(Z.CX,Z.CZ);
		const FVector Anchor(C,FRobotGround::Z(C.X,C.Y)+780);
		const FVector Projected=Project(Anchor);
		const float Left=RobotHudLayout::ColumnWidth*S+22*S,Right=W-Left,Top=154*S,Bottom=H-120*S;
		FVector2D Screen(Projected.X,Projected.Y);bool Off=Projected.Z<=0 || Screen.X<Left || Screen.X>Right || Screen.Y<Top || Screen.Y>Bottom;
		FVector2D Dir;
		if(Off)
		{
			const FVector LocalDirection=View.UnrotateVector(Anchor-Camera);
			Dir=FVector2D(LocalDirection.Y,-LocalDirection.Z);
			if(LocalDirection.X<0)Dir.Y=FMath::Max(100.f,FMath::Abs(Dir.Y));
			if(Dir.IsNearlyZero())Dir=FVector2D(0,1);
			Dir.Normalize();const FVector2D Centre(W*.5f,(Top+Bottom)*.5f);
			const float Kx=FMath::Abs(Dir.X)>.001f?(Right-Left)*.5f/FMath::Abs(Dir.X):1.e6f;
			const float Ky=FMath::Abs(Dir.Y)>.001f?(Bottom-Top)*.5f/FMath::Abs(Dir.Y):1.e6f;
			Screen=Centre+Dir*FMath::Min(Kx,Ky);
		}
		const bool Contested=War->PointContested(I);
		const float LabelHalf=(Contested?62.f:40.f)*S,LabelBottom=(Contested?64.f:44.f)*S;
		for(int32 Try=0;Try<12;++Try)
		{
			const FBox2D Bounds(Screen-FVector2D(LabelHalf,19*S),Screen+FVector2D(LabelHalf,LabelBottom));
			const auto* Overlap=Placed.FindByPredicate([&](const FBox2D& Prev){return Prev.Intersect(Bounds);});
			if(!Overlap)break;
			Screen.Y=Overlap->Max.Y+26*S;
			if(Screen.Y+LabelBottom>Bottom){Screen.Y=Top+19*S;Screen.X=FMath::Clamp(Screen.X+90*S,Left,Right);}
		}
		Placed.Add(FBox2D(Screen-FVector2D(LabelHalf,19*S),Screen+FVector2D(LabelHalf,LabelBottom)));
		DrawControlBadge(War,I,Screen.X,Screen.Y,15*S);
		if(Off)
		{
			const FVector2D Tip=Screen+Dir*25*S,Side(-Dir.Y,Dir.X),Back=Tip-Dir*7*S;
			DrawLine(Tip.X,Tip.Y,Back.X+Side.X*5*S,Back.Y+Side.Y*5*S,TeamColor(War->PointOwner[I]),2*S);
			DrawLine(Tip.X,Tip.Y,Back.X-Side.X*5*S,Back.Y-Side.Y*5*S,TeamColor(War->PointOwner[I]),2*S);
		}
		const float Distance=FVector::Dist(R && !R->IsOut()?R->GetActorLocation():Camera,FVector(C,FRobotGround::Z(C.X,C.Y)))/RD_M;
		Text(FString::Printf(TEXT("%.0fm"),Distance),Screen.X,Screen.Y+21*S,White,.65f,1);
		if(War->PointContested(I))Text(TEXT("CONTESTED"),Screen.X,Screen.Y+39*S,Amber,.59f,1);
	}

	// Prominent local feedback shows neutralization separately from capture.
	const int32 Here=War->PointAt(R);
	if(Here!=INDEX_NONE)
	{
		const auto& Z=War->ZoneList()[War->PointZones[Here]];const bool Contest=War->PointContested(Here);
		const bool Owned=War->PointOwner[Here]==R->Team;
		const float Signed=War->PointProg[Here]*(R->Team==0?-1.f:1.f);
		const bool Neutralize=Signed<0;
		const FString State=Contest?TEXT("CONTESTED"):Owned?TEXT("SECURED"):Neutralize?TEXT("NEUTRALIZING"):TEXT("CAPTURING");
		const auto Col=Contest?Amber:TeamColor(R->Team);
		const float Bx=W*.5f-172*S;
		float By=H*.69f;
		if(const auto* Pilot=Cast<ARobotPlayerController>(PC);Pilot && Pilot->bInspectionControlsVisible && (G->IsWatchMode() || G->IsPlayerSpectating() || G->IsSimulationPaused() || G->State==ERobotMatchState::Over)) // the camera panel is only up outside live piloting
		{
			const float ControlScale=FMath::Min(OriginalScale,W/710.f); // as DrawInspectionControls
			float ControlTop=H-258.f*ControlScale;
			if(H<900.f)ControlTop=FMath::Min(ControlTop,H-310.f*ControlScale);
			By=FMath::Min(H-84*S,ControlTop+142.f*ControlScale+10*S);
		}
		Panel(Bx,By,344*S,65*S,Fill,Col);
		Text(FRobotLocale::Format(TEXT("%s  /  %s"),*War->PointLetter(Here),*FRobotLocale::Tr(Z.Name)),W*.5f,By+5*S,White,.82f,1,false,324*S);
		// the comeback rule at work (ARobotWar::CaptureBoost): the trailing side sees its faster capture as a number
		const float Boost=War->CaptureBoost(R->Team);
		Text(!Contest && !Owned && Boost>1.f?FString::Printf(TEXT("%s  x%.1f"),*FRobotLocale::Tr(State),Boost):State,Bx+12*S,By+28*S,Col,.72f,0,false,255*S);
		const float Fraction=Owned?1.f:Neutralize?1+Signed:Signed;
		Text(Contest?TEXT("PAUSED"):FString::Printf(TEXT("%d%%"),FMath::FloorToInt(FMath::Clamp(Fraction,0.f,1.f)*100)),Bx+332*S,By+28*S,Col,.72f,2);
		Bar(Bx+12*S,By+54*S,320*S,5*S,Fraction,Col);
	}
}
