#include "RobotDuelGameMode.h"
#include "RobotDuelHUD.h"
#include "RobotWar.h"
#include "RobotWeather.h"
#include "RobotWinterArt.h"
#include "RobotPawn.h"
#include "RobotOnline.h"
#include "RobotCombat.h"
#include "RobotVideoSettings.h"
#include "RobotDiagnostics.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "GameFramework/PlayerController.h"
#include "Containers/Ticker.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/App.h"
#include "NiagaraSystem.h"
#include "DynamicRHI.h"
#include "HAL/IConsoleManager.h"
#include "GameFramework/GameUserSettings.h"

namespace {
struct FFrostPack : TSharedFromThis<FFrostPack> {
 TWeakObjectPtr<UWorld> W; int32 Phase=0,Pass=0,Fail=0; double At=0; TArray<float> Frames;
 ARobotDuelGameMode* G()const{return W->GetAuthGameMode<ARobotDuelGameMode>();}
 void Check(bool Ok,const FString& S){Ok?++Pass:++Fail;FRobotDiagnostics::Event(W.Get(),Ok?TEXT("frost_pack_pass"):TEXT("frost_pack_fail"),S);}
 void StartBattle(bool Five){auto* M=G();M->EnterMenu();M->SetMode(Five?ERobotMatchMode::Team5v5Watch:ERobotMatchMode::Team3v3Watch);M->BattleRule=ERobotBattleRule::SectorControl;M->SetMapChoice(4);M->StartMatch();M->FinishPerks();M->Countdown=0;M->Tick(.016f);M->SetWatchCam(ERobotWatchCam::FollowBlue);At=FPlatformTime::Seconds();}
 void Bench(const TCHAR* Label){if(Frames.IsEmpty())return;Frames.Sort();const float Median=Frames[Frames.Num()/2],P95=Frames[FMath::Min(Frames.Num()-1,FMath::FloorToInt(Frames.Num()*.95f))];FRobotDiagnostics::Event(W.Get(),TEXT("frost_pack_perf"),FString::Printf(TEXT("%s samples=%d frame_ms_median=%.2f p95_ms=%.2f fps_median=%.2f render_scale=%.2f quality=%d"),Label,Frames.Num(),Median,P95,1000.f/FMath::Max(.01f,Median),FRobotVideo::Get().RenderScale,FRobotVideo::Get().Quality));Frames.Reset();}
 bool Step(){
  if(!W.IsValid() || !G())return false;
  auto* M=G();auto* Wx=ARobotWeather::Find(W.Get());const double Now=FPlatformTime::Seconds();
  if(Phase==0){auto& V=FRobotVideo::Get();int32 Width=1280,Height=800,Quality=3;float Scale=.5f;FParse::Value(FCommandLine::Get(),TEXT("RDFrostWidth="),Width);FParse::Value(FCommandLine::Get(),TEXT("RDFrostHeight="),Height);FParse::Value(FCommandLine::Get(),TEXT("RDFrostQuality="),Quality);FParse::Value(FCommandLine::Get(),TEXT("RDFrostScale="),Scale);V.Resolution=FIntPoint(Width,Height);V.RenderScale=FMath::Clamp(Scale,0.f,1.f);V.Quality=FMath::Clamp(Quality,0,4);V.bVSync=false;V.FrameLimit=0;FRobotVideo::ApplyDisplay();if(auto* S=GEngine->GetGameUserSettings()){float N,P,Min,Max;S->GetResolutionScaleInformationEx(N,P,Min,Max);FRobotDiagnostics::Event(W.Get(),TEXT("frost_pack_render"),FString::Printf(TEXT("rhi=%s feature_level=%d size=%dx%d render_percent=%.1f quality=%d"),GDynamicRHI?GDynamicRHI->GetName():TEXT("none"),int32(GMaxRHIFeatureLevel),Width,Height,P,V.Quality));}StartBattle(true);Phase=1;return true;}
  if(Phase==1){if(Now-At<5.)return true;Check(M->Robots.Num()==10 && M->War && M->War->PointZones.Num()==3 && M->SectorPointCount()==3,TEXT("native 5v5 has ten robots and exactly three capture points"));Check(FRobotWinterArt::HasArt() && FRobotWinterArt::Collection() && FRobotWinterArt::Conifer(TEXT("spruce_far"),TEXT("needles")),TEXT("cooked terrain, snow collection and tree meshes are available"));Check(LoadObject<UNiagaraSystem>(nullptr,TEXT("/Game/Winter/FX/NS_FP_Snow.NS_FP_Snow")) && LoadObject<UNiagaraSystem>(nullptr,TEXT("/Game/Winter/FX/NS_FP_Veil.NS_FP_Veil")),TEXT("both cooked storm Niagara systems load"));Check(Wx!=nullptr,TEXT("winter weather actor exists"));At=Now;Phase=2;return true;}
  if(Phase==2){Frames.Add(float(FApp::GetDeltaTime())*1000.f);if(Now-At<12.)return true;Bench(TEXT("clear_5v5"));Wx->Jump(ERobotStormPhase::Peak,true);At=Now;Phase=3;return true;}
  if(Phase==3){if(Now-At>2.)Frames.Add(float(FApp::GetDeltaTime())*1000.f);if(Now-At<14.)return true;Bench(TEXT("whiteout_5v5"));Check(Wx->Phase()==ERobotStormPhase::Peak && FMath::IsNearlyEqual(ARobotWeather::SightFor(1.f),20.f,.01f),TEXT("peak whiteout limits sight to twenty metres"));Check(Wx->St.Fresh>.05f,TEXT("real simulation accumulates fresh snow"));Wx->Jump(ERobotStormPhase::Clearing,false);At=Now;Phase=4;return true;}
  if(Phase==4){if(Now-At<23.)return true;Check(Wx->Phase()==ERobotStormPhase::Calm && Wx->St.Fresh>.05f,TEXT("storm clears and accumulated snow persists"));StartBattle(false);Phase=5;return true;}
  if(Phase==5){if(Now-At<3.)return true;Check(M->Robots.Num()==6 && M->War && M->War->PointZones.Num()==3 && M->SectorPointCount()==3,TEXT("native 3v3 has six robots and exactly three points"));M->EnterMenu();if(auto* PC=W->GetFirstPlayerController())if(auto* H=Cast<ARobotDuelHUD>(PC->GetHUD()))H->MenuPage=0;FRobotDiagnostics::Event(W.Get(),TEXT("frost_pack_complete"),FString::Printf(TEXT("passed=%d failed=%d"),Pass,Fail));FPlatformMisc::RequestExit(false);return false;}
  return true;
 }
};
ERobotStormPhase RepPhase(const FRobotWeatherNet& N){const float T=N.Clock-N.StormStart;if(T<0)return ERobotStormPhase::Calm;if(T<N.Warn)return ERobotStormPhase::Warning;if(T<N.Warn+N.Front)return ERobotStormPhase::Front;if(T<N.Warn+N.Front+N.Peak)return ERobotStormPhase::Peak;if(T<N.Warn+N.Front+N.Peak+N.Clear)return ERobotStormPhase::Clearing;return ERobotStormPhase::Calm;}
}
void RobotFrostPackageReview(UWorld* W){static TWeakObjectPtr<UWorld> Started;if(!W || Started.Get()==W)return;Started=W;auto T=MakeShared<FFrostPack>();T->W=W;FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float){return T->Step();}));}

// Real listen server plus two independent native clients, one joining at the peak.
void RobotFrostNetPackageReview(UWorld* W){
 static bool Requested=false,Running=false,Ready=false,Finished=false;static int32 Checks=0,Failures=0,Phases=0,MostPlayers=0;static double At=0,Last=0;
 const bool Host=FParse::Param(FCommandLine::Get(),TEXT("RDFrostHost"));auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();const double Now=FPlatformTime::Seconds();
 if(Finished)return;MostPlayers=FMath::Max(MostPlayers,W->GetNumPlayerControllers());if(!At)At=Now;
 if(!Requested && Now-At>.5){Requested=true;if(auto* On=URobotOnlineSubsystem::Get(W)){if(Host && G){G->SetMode(ERobotMatchMode::Team3v3Watch);G->SetMapChoice(4);G->BattleRule=ERobotBattleRule::SectorControl;On->Host(G,false);}else if(!Host){FString Address=TEXT("127.0.0.1:7808");FParse::Value(FCommandLine::Get(),TEXT("RDFrostAddress="),Address);On->JoinIP(W->GetFirstPlayerController(),Address);}}return;}
 if(Host && W->GetNetMode()==NM_ListenServer && !Ready){Ready=true;At=Now;FRobotDiagnostics::Event(W,TEXT("frost_net_listen"),TEXT("ready for native clients"));}
 if(Host && Ready && G && !Running && W->GetNumPlayerControllers()>=2){G->StartMatch();G->FinishPerks();G->Countdown=0;G->Tick(.016f);G->State=ERobotMatchState::Fight;if(G->War)G->War->SetActorTickEnabled(false);for(ARobotPawn* R:G->Robots){R->SetActorTickEnabled(false);R->bSafe=true;}if(auto* C=URobotCombatSubsystem::Get(W))C->bFighting=false;if(auto* Wx=ARobotWeather::Find(W))Wx->StormIn(2.f);Running=true;At=Now;}
 auto* GS=ARobotNetGameState::Get(W);auto* Wx=ARobotWeather::Find(W);
 if(GS && Wx && GS->MatchState==ERobotMatchState::Fight && Now-Last>1.){
  Last=Now;const auto P=Wx->Phase();bool Ok=GS->MapChoice==4 && GS->Control.Owner.Num()==3 && FMath::Abs(Wx->St.StormStart-GS->Weather.StormStart)<.1f && FMath::Abs(Wx->St.Clock-GS->Weather.Clock)<2.f && FMath::Abs(Wx->St.Fresh-GS->Weather.Fresh)<.08f;
  const float Edge=Wx->PhaseLeft();if(Edge>2.f)Ok=Ok && P==RepPhase(GS->Weather);
  if(P==ERobotStormPhase::Peak)Ok=Ok && FMath::IsNearlyEqual(ARobotWeather::SightFor(Wx->StormAt(FVector2D::ZeroVector)),20.f,.1f);
  ++Checks;if(!Ok)++Failures;Phases|=1<<int32(P);FRobotDiagnostics::Event(W,Ok?TEXT("frost_net_pass"):TEXT("frost_net_fail"),FString::Printf(TEXT("host=%d phase=%d clock=%.2f authoritative=%.2f snow=%.3f"),Host,int32(P),Wx->St.Clock,GS->Weather.Clock,Wx->St.Fresh));
 }
 const bool Done=Host?(Running && Now-At>78.):(Checks>=22 && (Phases&(1<<int32(ERobotStormPhase::Clearing)))!=0);
 if(Done || Now-At>125.){Finished=true;const bool Good=Checks>=20 && Failures==0 && (!Host || MostPlayers>=3);FRobotDiagnostics::Event(W,Good?TEXT("frost_net_complete"):TEXT("frost_net_failed"),FString::Printf(TEXT("host=%d checks=%d failures=%d phases=%d clients=%d"),Host,Checks,Failures,Phases,W->GetNumPlayerControllers()));FPlatformMisc::RequestExit(false);}
}
