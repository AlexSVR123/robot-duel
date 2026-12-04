#include "RobotTeamTable.h"
#include "RobotLocale.h"
#include "RobotNames.h"
#include "RobotDuelHUD.h"
#include "RobotHudLayout.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Misc/ScopeExit.h"
#include "Engine/World.h"

TArray<FRobotTeamRow> FRobotTeamTable::Rows(const ARobotDuelGameMode* G,int32 Team)
{
	TArray<FRobotTeamRow> Out;if(!G)return Out;
	for(int32 I=0;I<G->Robots.Num();++I)
	{
		const auto* R=G->Robots[I].Get();if(!IsValid(R) || R->IsActorBeingDestroyed() || R->Team!=Team)continue;
		FRobotTeamRow Row;Row.Robot=R;Row.Slot=I;Row.Kills=R->Tally.Kills;Row.Deaths=R->Tally.Deaths;
		Row.Damage=FMath::IsFinite(R->Tally.Dmg)?FMath::Max(0.f,R->Tally.Dmg):0.f;Row.Health=R->IsOut()?0.f:R->Health01();Out.Add(Row);
	}
	Out.Sort([](const FRobotTeamRow& A,const FRobotTeamRow& B)
	{
		if(A.Damage!=B.Damage)return A.Damage>B.Damage;
		if(A.Kills!=B.Kills)return A.Kills>B.Kills;
		if(A.Deaths!=B.Deaths)return A.Deaths<B.Deaths;
		return A.Slot<B.Slot; // deterministic order when performance is tied
	});
	for(int32 I=0;I<Out.Num();++I)Out[I].Rank=I+1;
	return Out;
}

FString FRobotTeamTable::DamageLabel(float Damage)
{
	if(Damage>=1000000.f)return FString::Printf(TEXT("%.1fm"),Damage/1000000.f);
	if(Damage>=10000.f)return FString::Printf(TEXT("%.0fk"),Damage/1000.f);
	if(Damage>=1000.f)return FString::Printf(TEXT("%.1fk"),Damage/1000.f);
	return FString::Printf(TEXT("%.0f"),Damage);
}

float FRobotTeamRowFlash::Severity(float Fraction)
{
	return Fraction>0.f?FMath::Clamp(FMath::Sqrt(Fraction/.25f),.18f,1.f):0.f;
}

float FRobotTeamRowFlash::Level(float Strength,double At,double Now)
{
	// stronger blinks also last longer; every blink fades out instead of cutting off
	const float Age=float(Now-At),Duration=.55f+.75f*Strength;
	return Strength>0.f && Age>=0.f && Age<Duration?Strength*FMath::Pow(1.f-Age/Duration,1.4f):0.f;
}

void FRobotTeamRowFlash::Feed(float Health,float Damage,float Durability,double Now)
{
	auto Add=[Now](float& Strength,double& At,float Fraction)
	{
		// steady fire builds on the blink still showing, so a beam reads stronger than one of its ticks
		const float New=Severity(Fraction);
		Strength=FMath::Min(1.f,FMath::Max(New,Level(Strength,At,Now))+New*.2f);At=Now;
	};
	// a respawn, repair or new match only moves the baseline
	if(PreviousHealth>=0.f && PreviousHealth-Health>.0005f)Add(HurtStrength,HurtAt,PreviousHealth-Health);
	if(PreviousDamage>=0.f && Damage-PreviousDamage>.01f)Add(DealtStrength,DealtAt,(Damage-PreviousDamage)/FMath::Max(1.f,Durability));
	PreviousHealth=Health;PreviousDamage=Damage;
}

namespace
{
	// Polled from values every machine already has (health and damage totals replicate), so joined clients blink too.
	TMap<TWeakObjectPtr<const ARobotPawn>,FRobotTeamRowFlash> RowFlashes;
	float Durability(const ARobotPawn& R)
	{
		float Sum=R.PilotMax;
		for(const auto& Part:R.Parts)Sum+=Part.Value.MaxHp;
		for(const auto& Tile:R.Tiles)Sum+=Tile.MaxHp;
		return Sum;
	}
}

float ARobotDuelHUD::DrawTeamTable(ARobotDuelGameMode* G,float LeftTop,float RightTop,int32 LeftTeam)
{
	const float H=Canvas->ClipY,W=Canvas->ClipX;
	TGuardValue<float> TableScale(S,RobotHudLayout::Scale(H,UiScale));
	TGuardValue<float> Font(HudTextScale,HudTextScale*.9f);TGuardValue<bool> Status(bStatusText,true);
	const float Cw=RobotHudLayout::ColumnWidth*S;
	const float FontPx=20.f*FMath::Clamp(H/1080.f,.85f,1.4f)*FMath::Clamp(HudTextScale,.8f,1.4f);
	const float TitleH=FMath::Max(25.f*S,FontPx+6.f*S),HeadingH=FontPx+4.f*S;
	const float RowH=FMath::Max(25.f*S,FontPx+6.f*S);
	const auto* PC=Cast<ARobotPlayerController>(GetOwningPlayerController());
	const auto* Highlight=G->IsWatchMode() || G->IsPlayerSpectating()?G->ViewedRobot():PC?Cast<ARobotPawn>(PC->GetPawn()):nullptr;
	float Bottom=0.f;
	const double Now=GetWorld()->GetRealTimeSeconds();
	for(auto It=RowFlashes.CreateIterator();It;++It)if(!It.Key().IsValid())It.RemoveCurrent();
	for(int32 Team=0;Team<2;++Team)
	{
		const auto Rows=FRobotTeamTable::Rows(G,Team);const bool Left=Team==LeftTeam;
		// a pilot sees their own team's situation; a spectator of the whole match sees both
		const bool Blinks=Left || G->IsWatchMode();
		const float X=Left?8.f*S:W-Cw-8.f*S,Top=(Left?LeftTop:RightTop)+6.f*S;
		const auto Color=Team==0?FLinearColor(.29f,.58f,.85f):FLinearColor(.84f,.35f,.25f);
		const float Height=TitleH+HeadingH+Rows.Num()*RowH+7.f*S;Bottom=FMath::Max(Bottom,Top+Height);
		Panel(X,Top,Cw,Height,FLinearColor(.02f,.03f,.045f,.93f),Color);
		Text(FString::Printf(TEXT("%s  %d / %d"),*FRobotLocale::Tr(Team==0?TEXT("BLUE"):TEXT("RED")),G->AliveOnTeam(Team),Rows.Num()),X+9.f*S,Top+5.f*S,Color,.85f,0,false,Cw-18.f*S);
		if(Hovered(X,Top,Cw,TitleH))ItemTooltip=TEXT("Team rank: damage dealt, then kills, then fewer deaths. Exact ties keep their starting order. K/D = kills/deaths.");
		auto WidthOf=[&](const FString& Value){float Tw=0,Th=0;GetTextSize(Value,Tw,Th,GEngine->GetMediumFont(),TextFontScale(.82f));return Tw;};
		const float Pad=7.f*S,Gap=5.f*S,RankW=FMath::Max(WidthOf(TEXT("#")),WidthOf(TEXT("5")));
		float DmgW=WidthOf(FRobotLocale::Tr(TEXT("DMG"))),KDW=WidthOf(TEXT("K/D")),HPW=WidthOf(TEXT("100%"));
		for(const auto& Row:Rows){DmgW=FMath::Max(DmgW,WidthOf(FRobotTeamTable::DamageLabel(Row.Damage)));KDW=FMath::Max(KDW,WidthOf(FString::Printf(TEXT("%d/%d"),Row.Kills,Row.Deaths)));}
		const float NameW=FMath::Max(1.f,Cw-2.f*Pad-4.f*Gap-RankW-DmgW-KDW-HPW);
		const float NameX=X+Pad+RankW+Gap,Dmg=NameX+NameW+Gap+DmgW,KD=Dmg+Gap+KDW,HP=X+Cw-Pad;
		{
			const float Y=Top+TitleH;const FLinearColor Gray(.63f,.7f,.76f);
			Text(TEXT("#"),X+Pad,Y,Gray,.82f);Text(NameW>=WidthOf(TEXT("ROBOT"))?TEXT("ROBOT"):TEXT("BOT"),NameX,Y,Gray,.82f,0,false,NameW);Text(TEXT("DMG"),Dmg,Y,Gray,.82f,2);Text(TEXT("K/D"),KD,Y,Gray,.82f,2);Text(TEXT("HP"),HP,Y,Gray,.82f,2);
		}
		for(int32 I=0;I<Rows.Num();++I)
		{
			const auto& Row=Rows[I];const auto& R=*Row.Robot;const float Y=Top+TitleH+HeadingH+I*RowH;
			const auto Ink=R.IsOut()?FLinearColor(.55f,.61f,.65f):FLinearColor(.92f,.94f,.95f);
			if(&R==Highlight)DrawRect(FLinearColor(Color.R,Color.G,Color.B,.16f),X+4.f*S,Y-1.f*S,Cw-8.f*S,RowH);
			{
				auto& Flash=RowFlashes.FindOrAdd(&R);Flash.Feed(Row.Health,Row.Damage,Durability(R),Now);
				const float Hurt=Blinks?FRobotTeamRowFlash::Level(Flash.HurtStrength,Flash.HurtAt,Now):0.f;
				const float Dealt=Blinks?FRobotTeamRowFlash::Level(Flash.DealtStrength,Flash.DealtAt,Now):0.f;
				// taking damage is the more urgent news: red fills the row, green stays a lighter wash with an edge on the damage side
				if(Dealt>.01f)
				{
					DrawRect(FLinearColor(.12f,.95f,.3f,.3f*Dealt),X+4.f*S,Y-1.f*S,Cw-8.f*S,RowH);
					DrawRect(FLinearColor(.2f,1.f,.4f,.9f*Dealt),X+Cw-4.f*S-(2.f+3.f*Dealt)*S,Y-1.f*S,(2.f+3.f*Dealt)*S,RowH);
				}
				if(Hurt>.01f)
				{
					DrawRect(FLinearColor(1.f,.06f,.03f,.5f*Hurt),X+4.f*S,Y-1.f*S,Cw-8.f*S,RowH);
					DrawRect(FLinearColor(1.f,.12f,.06f,.95f*Hurt),X+4.f*S,Y-1.f*S,(2.f+3.f*Hurt)*S,RowH);
				}
			}
			Text(FString::FromInt(Row.Rank),X+Pad,Y,Row.Rank==1?FLinearColor(1.f,.8f,.36f):Color,.82f);
			Text(FRobotDisplay::Ready(RobotNames::Shown(R)),NameX,Y,Ink,.82f,0,false,NameW);
			const FString Health=R.IsOut()?TEXT("OUT"):FString::Printf(TEXT("%.0f%%"),Row.Health*100.f);
			Text(Health,HP,Y,R.IsOut()?FLinearColor(.8f,.4f,.32f):HpColor(Row.Health),.82f,2);
			Text(FRobotTeamTable::DamageLabel(Row.Damage),Dmg,Y,Ink,.82f,2);Text(FString::Printf(TEXT("%d/%d"),Row.Kills,Row.Deaths),KD,Y,Ink,.82f,2);
			Bar(X+9.f*S,Y+RowH-4.f*S,Cw-18.f*S,2.f*S,Row.Health,Color);
			if(Hovered(X,Y,Cw,RowH))ItemTooltip=FString::Printf(TEXT("%s / team rank #%d\nDamage dealt: %.0f\nKills: %d / Deaths: %d\nRank: damage, kills, then fewer deaths."),*R.RobotName,Row.Rank,Row.Damage,Row.Kills,Row.Deaths);
#if !UE_BUILD_SHIPPING
			TeamRegions.Add({FBox2D(FVector2D(X,Y),FVector2D(X+Cw,Y+RowH)),Row,true});
#endif
		}
	}
	return Bottom;
}

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotTeamRowFlashTest,"RobotDuel.Hud.TeamRowFlash",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FRobotTeamRowFlashTest::RunTest(const FString&)
{
	FRobotTeamRowFlash F;F.Feed(1.f,0.f,1000.f,10.);
	TestTrue(TEXT("the first sample is only a baseline"),F.HurtStrength==0.f && F.DealtStrength==0.f);
	F.Feed(.98f,0.f,1000.f,11.);const float Light=F.HurtStrength;
	FRobotTeamRowFlash Heavy;Heavy.Feed(1.f,0.f,1000.f,10.);Heavy.Feed(.7f,0.f,1000.f,11.);
	TestTrue(TEXT("losing health blinks red only"),Light>0.f && F.DealtStrength==0.f);
	TestTrue(TEXT("a bigger share of health blinks harder"),Heavy.HurtStrength>Light+.3f && Heavy.HurtStrength<=1.f);
	TestTrue(TEXT("the blink fades out and ends"),FRobotTeamRowFlash::Level(Light,11.,11.)>FRobotTeamRowFlash::Level(Light,11.,11.3) && FRobotTeamRowFlash::Level(Light,11.,11.3)>0.f && FRobotTeamRowFlash::Level(Light,11.,13.)==0.f);
	TestTrue(TEXT("a harder blink lasts longer"),FRobotTeamRowFlash::Level(1.f,0.,1.)>0.f && FRobotTeamRowFlash::Level(.2f,0.,1.)==0.f);
	F.Feed(.98f,40.f,1000.f,20.);const float Small=F.DealtStrength;
	FRobotTeamRowFlash Big;Big.Feed(1.f,0.f,1000.f,10.);Big.Feed(1.f,300.f,1000.f,11.);
	TestTrue(TEXT("dealing damage blinks green, harder for more damage"),Small>0.f && Big.DealtStrength>Small+.3f && Big.HurtStrength==0.f);
	const float HurtBefore=F.HurtStrength;F.Feed(1.f,0.f,1000.f,30.);
	TestTrue(TEXT("a respawn or a new match does not blink"),F.HurtStrength==HurtBefore && F.DealtStrength==Small);
	FRobotTeamRowFlash Beam;Beam.Feed(1.f,0.f,1000.f,0.);for(int32 I=1;I<=30;++I)Beam.Feed(1.f-I*.002f,0.f,1000.f,I*.016);
	TestTrue(TEXT("steady fire builds a stronger blink than one tick"),Beam.HurtStrength>FRobotTeamRowFlash::Severity(.002f)+.2f);
	return true;
}
#endif
