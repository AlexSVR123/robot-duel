#include "RobotDiagnostics.h"
#include "RobotDuelGameMode.h"
#include "RobotFx.h"
#include "RobotNiagaraFire.h"
#include "RobotTracerArt.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotArt.h"
#include "RobotDuelData.h"
#include "RobotOnline.h"
#include "RobotTropicalWeather.h"
#include "RobotTropicalArt.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Components/StaticMeshComponent.h"
#include "GenericPlatform/GenericPlatformCrashContext.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformMemory.h"
#include "HAL/PlatformProcess.h"
#include "Misc/CoreDelegates.h"
#include "Misc/DateTime.h"
#include "Misc/EngineVersion.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "UnrealClient.h"

void RobotNetSyncReview(UWorld* World);
void RobotArmoryNetReview(UWorld* World);
void RobotNiagaraFirePackageReview(UWorld* World);
void RobotMenuPreviewPackageReview(UWorld* World);
void RobotFrostPackageReview(UWorld* World);
void RobotFrostNetPackageReview(UWorld* World);
void RobotMenuFlowPackageReview(UWorld* World);
bool RobotBotMatchPackageRun(UWorld* World);
bool RobotTacticalLabPackageRun(UWorld* World);

namespace
{
	TWeakObjectPtr<UWorld> DiagnosticWorld;
	FString DiagnosticPath;
	double Started=0.,LastSample=0.;float WorstFrame=0.f;bool Bound=false;
	void Record(const TCHAR* Category,FString Detail)
	{
		if(DiagnosticPath.IsEmpty())return;
		Detail.ReplaceInline(TEXT("\r"),TEXT(" "));Detail.ReplaceInline(TEXT("\n"),TEXT(" "));Detail.LeftInline(1600);
		const FString Text=FString::Printf(TEXT("%s elapsed=%.3f event=%s %s\n"),*FDateTime::UtcNow().ToIso8601(),FPlatformTime::Seconds()-Started,Category,*Detail);
		// Open/append/close commits each breadcrumb; an abrupt process exit does not
		// leave minutes of context in an unflushed application buffer.
		FFileHelper::SaveStringToFile(Text,*DiagnosticPath,FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,&IFileManager::Get(),FILEWRITE_Append|FILEWRITE_AllowRead);
		FGenericCrashContext::SetGameData(TEXT("RD.LastEvent"),FString(Category)+TEXT(" ")+Detail);
	}
	// Opt-in validation for the actual distributable, including Shipping builds
	// where the editor's review commands do not exist. Ordinary launches skip it.
	void PackageCheck(UWorld* W)
	{
		if(RobotBotMatchPackageRun(W))return; // -RDBotMatch=: unattended AI matches with behaviour counters (RobotBotMatch.cpp)
		if(RobotTacticalLabPackageRun(W))return; // -RDTacticalLab=: the tactical stand's A/B scenarios (RobotTacticalLab.cpp)
		if(FParse::Param(FCommandLine::Get(),TEXT("RDFrostReview"))){RobotFrostPackageReview(W);return;}
		if(FParse::Param(FCommandLine::Get(),TEXT("RDFrostNetReview"))){RobotFrostNetPackageReview(W);return;}
		if(FParse::Param(FCommandLine::Get(),TEXT("RDMenuFlowReview"))){RobotMenuFlowPackageReview(W);return;}
		if(FParse::Param(FCommandLine::Get(),TEXT("RDMenuPreviewReview"))){RobotMenuPreviewPackageReview(W);return;}
		if(FParse::Param(FCommandLine::Get(),TEXT("RDFireReview"))){RobotNiagaraFirePackageReview(W);return;}
		if(FParse::Param(FCommandLine::Get(),TEXT("RDArmoryNetReview"))){RobotArmoryNetReview(W);return;}
		if(FParse::Param(FCommandLine::Get(),TEXT("RDNetSyncReview"))){RobotNetSyncReview(W);return;}
		static const bool MapCheck=FParse::Param(FCommandLine::Get(),TEXT("RDPackCheck")),NetCheck=FParse::Param(FCommandLine::Get(),TEXT("RDPackNet"));
		if(!MapCheck && !NetCheck)return;
		static double At=0.;static int32 Phase=0,MostPlayers=0;static bool Good=false;
		const double Now=FPlatformTime::Seconds();
		if(NetCheck)
		{
			const bool Sector=FParse::Param(FCommandLine::Get(),TEXT("RDPackSector"));
			if(!At)At=Now;MostPlayers=FMath::Max(MostPlayers,W->GetNumPlayerControllers());
			const bool Host=FParse::Param(FCommandLine::Get(),TEXT("RDPackHost"));
			// Shipping deliberately ignores startup map/connection URLs. Exercise the
			// same transport selection and travel methods as the real menu instead.
			if(Phase==0 && Now-At>.5)
			{
				Phase=3;At=Now;
				if(auto* Online=URobotOnlineSubsystem::Get(W))
				{
					if(Host)
					{
						auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();
						if(Sector && G){G->SetMapChoice(6);G->SetMode(ERobotMatchMode::Team3v3);G->BattleRule=ERobotBattleRule::SectorControl;}
						Online->Host(G,false);
					}
					else{FString Address=TEXT("127.0.0.1:7798");FParse::Value(FCommandLine::Get(),TEXT("RDPackAddress="),Address);Online->JoinIP(W->GetFirstPlayerController(),Address);}
				}
				Record(TEXT("package_network_requested"),Host?TEXT("Host by IP"):TEXT("Join by IP"));
			}
			if(Sector && Host && Phase==3 && W->GetNetMode()==NM_ListenServer && MostPlayers>=2)
				if(auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();G && G->State==ERobotMatchState::Menu)
				{
					G->StartMatch();G->FinishPerks();G->State=ERobotMatchState::Fight;
					if(G->War){G->War->SetActorTickEnabled(false);G->War->PointOwner={INDEX_NONE,0,1};G->War->PointProg={-.45f,-1,1};G->War->PointCount={FIntPoint(1,1),FIntPoint(1,0),FIntPoint(0,1)};G->War->Reserves[0]=300;G->War->Reserves[1]=250;}
					Record(TEXT("package_sector_fixture"),TEXT("Tropical 3v3: contested A, blue B, red C, reserves 300/250"));
				}
			if(Phase==3 && Now-At>(Sector?(Host?100.:55.):(Host?25.:12.)))
			{
				Good=Host?(W->GetNetMode()==NM_ListenServer && MostPlayers>=2):W->GetNetMode()==NM_Client;
				if(Sector)
				{
					auto* GS=ARobotNetGameState::Get(W);
					Good=Good && GS && GS->MatchState==ERobotMatchState::Fight && GS->BattleRule==ERobotBattleRule::SectorControl && GS->Control.Owner.Num()==3 && GS->Control.Progress.Num()==3 && GS->Control.Occupancy.Num()==3;
					if(Good)Good=GS->Control.Owner[1]==0 && GS->Control.Owner[2]==1 && GS->Control.Occupancy[0]==FIntPoint(1,1) && FMath::IsNearlyEqual(GS->Control.Progress[0],-.45f) && GS->Control.Blue==300 && GS->Control.Red==250;
					Record(Good?TEXT("package_sector_net_pass"):TEXT("package_sector_net_fail"),TEXT("authoritative rule, world zones, capture progress, occupancy and team reserves on both peers"));
				}
				FRobotDiagnostics::Snapshot();Record(Good?TEXT("package_network_pass"):TEXT("package_network_fail"),FString::Printf(TEXT("host=%d net_mode=%d peak_player_controllers=%d"),Host,int32(W->GetNetMode()),MostPlayers));
				Phase=1;At=Now;
			}
		}
		else if(auto* G=W->GetAuthGameMode<ARobotDuelGameMode>())
		{
			if(Phase==0)
			{
				int32 Map=0;FParse::Value(FCommandLine::Get(),TEXT("RDPackMap="),Map);Map=FMath::Clamp(Map,0,6);
				const auto& D=URobotDuelDataSubsystem::D(W);G->PlayerPreset=D.Presets.IndexOfByPredicate([](const FPresetDef& P){return P.Loadout.Chassis==TEXT("aegis");});
				G->bUseCustomLoadouts=false;G->EnterMenu();G->SetMode(Map?ERobotMatchMode::Team5v5Watch:ERobotMatchMode::Watch);G->SetMapChoice(Map);G->StartMatch();G->FinishPerks();G->Countdown=0.f;G->Tick(.016f);
				float Day=0.f;if(Map==6 && FParse::Value(FCommandLine::Get(),TEXT("RDPackDay="),Day))if(auto* Wx=ARobotTropicalWeather::Find(W))Wx->SetDayPreview(Day);
				Record(TEXT("package_map_started"),G->MapName(Map));At=Now;Phase=2;
			}
			else if(Phase==2 && Now-At>6.)
			{
				TArray<FString> Wavs;IFileManager::Get().FindFiles(Wavs,*(FPaths::ProjectContentDir()/TEXT("Audio/*.wav")),true,false);
				int32 AegisMeshes=0;if(G->Robots.Num() && G->Robots[0]){TArray<UStaticMeshComponent*> Meshes;G->Robots[0]->GetComponents(Meshes);for(auto* Mesh:Meshes)AegisMeshes+=Mesh->ComponentHasTag(TEXT("AegisArt")) && Mesh->GetStaticMesh()!=nullptr;}
				Good=G->Robots.Num()==(G->MapChoice()?10:2) && G->Robots[0] && G->Robots[0]->Loadout.Chassis==TEXT("aegis") && AegisMeshes>=40 && FRobotArt::HasArt() && FRobotArt::FlameMaterial() && FRobotArt::SmokeCloudMaterial() && Wavs.Num()==322 && RobotNiagaraFire::Ready() && RobotTracerArt::Material();
				if(G->MapChoice()==6)Good=Good && G->War && G->War->PointZones.Num()==5 && FRobotTropicalArt::Material(TEXT("M_TC_NightStars")) && FRobotTropicalArt::Material(TEXT("M_TC_Meadow"));
				FRobotDiagnostics::Snapshot();Record(Good?TEXT("package_map_pass"):TEXT("package_map_fail"),FString::Printf(TEXT("map=%d robots=%d aegis_meshes=%d raw_audio_clips=%d art=%d flame=%d niagara=%d tracer=%d"),G->MapChoice(),G->Robots.Num(),AegisMeshes,Wavs.Num(),FRobotArt::HasArt(),FRobotArt::FlameMaterial()!=nullptr,RobotNiagaraFire::Ready(),RobotTracerArt::Material()!=nullptr));
				if(!FParse::Param(FCommandLine::Get(),TEXT("nullrhi"))){const FString Dir=FPaths::ProjectSavedDir()/TEXT("PackageCheck");IFileManager::Get().MakeDirectory(*Dir,true);FScreenshotRequest::RequestScreenshot(Dir/FString::Printf(TEXT("map-%d.png"),G->MapChoice()),false,false);}
				Phase=1;At=Now;
			}
		}
		if(Phase==1 && Now-At>1.)FPlatformMisc::RequestExit(false);
	}
	void PostTick(UWorld* World,ELevelTick,float Dt)
	{
		if(!DiagnosticWorld.IsValid() && World && World->IsGameWorld())DiagnosticWorld=World;
		if(World!=DiagnosticWorld.Get())return;WorstFrame=FMath::Max(WorstFrame,Dt);
		if(FPlatformTime::Seconds()-LastSample>=10.)FRobotDiagnostics::Snapshot();
		PackageCheck(World);
	}
}

void FRobotDiagnostics::Start(UWorld* World)
{
	DiagnosticWorld=World;
	if(DiagnosticPath.IsEmpty())
	{
		Started=FPlatformTime::Seconds();const FString Dir=FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()/TEXT("Diagnostics"));IFileManager::Get().MakeDirectory(*Dir,true);
		DiagnosticPath=Dir/FString::Printf(TEXT("RobotDuel-%s-pid%u.log"),*FDateTime::UtcNow().ToString(TEXT("%Y%m%d-%H%M%S")),FPlatformProcess::GetCurrentProcessId());
		FGenericCrashContext::SetGameData(TEXT("RD.SessionLog"),DiagnosticPath);
		FGenericCrashContext::SetGameData(TEXT("RD.Build"),TEXT(__DATE__ " " __TIME__));
		Record(TEXT("session_start"),TEXT("engine=")+FEngineVersion::Current().ToString()+TEXT(" build=")+TEXT(__DATE__ " " __TIME__)+TEXT(" content_dir=")+FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir())+TEXT(" engine_dir=")+FPaths::ConvertRelativePathToFull(FPaths::EngineDir()));
		UE_LOG(LogTemp,Display,TEXT("RD_DIAGNOSTICS local session log: %s"),*DiagnosticPath);
	}
	if(!Bound)
	{
		Bound=true;FWorldDelegates::OnWorldPostActorTick.AddStatic(&PostTick);
		FCoreDelegates::OnPreExit.AddLambda([]{FRobotDiagnostics::Snapshot();Record(TEXT("clean_exit"),TEXT("normal engine shutdown"));});
	}
	Record(TEXT("world_start"),World?World->GetName():TEXT("none"));Snapshot();
}

void FRobotDiagnostics::Event(const UObject* Context,const TCHAR* Category,const FString& Detail)
{
	if(Context && Context->GetWorld()!=DiagnosticWorld.Get())return;
	if(auto* W=DiagnosticWorld.Get())if(auto* G=W->GetAuthGameMode<ARobotDuelGameMode>())
		FGenericCrashContext::SetGameData(TEXT("RD.MapMode"),G->MapName(G->MapChoice())+TEXT(" / ")+G->ModeName(G->Mode));
	FGenericCrashContext::SetGameData(TEXT("RD.LastAction"),FString(Category)+TEXT(" ")+Detail.Left(1600));
	Record(Category,Detail);
}

void FRobotDiagnostics::Snapshot()
{
	LastSample=FPlatformTime::Seconds();auto* W=DiagnosticWorld.Get();if(!W)return;
	int32 Actors=0,LiveFx=0,PoolFx=0;for(TActorIterator<AActor> It(W);It;++It)++Actors;
	for(TActorIterator<ARobotFxHost> It(W);It;++It){LiveFx+=It->ParticleCount();PoolFx+=It->ParticlePoolCount();}
	const auto Memory=FPlatformMemory::GetStats();constexpr double MB=1024.*1024.;
	const FString Mem=FString::Printf(TEXT("process_mb=%.0f peak_mb=%.0f system_available_mb=%.0f"),Memory.UsedPhysical/MB,Memory.PeakUsedPhysical/MB,Memory.AvailablePhysical/MB);
	auto* G=W->GetAuthGameMode<ARobotDuelGameMode>();const FString Map=G?G->MapName(G->MapChoice()):W->GetMapName();
	const FString Mode=G?G->ModeName(G->Mode):TEXT("client");
	const FString State=FString::Printf(TEXT("map=%s mode=%s state=%d robots=%d actors=%d fx_live=%d fx_pool=%d net_mode=%d player_controllers=%d paused=%d speed=%.2f max_frame_ms=%.1f %s"),*Map,*Mode,G?int32(G->State):-1,G?G->Robots.Num():0,Actors,LiveFx,PoolFx,int32(W->GetNetMode()),W->GetNumPlayerControllers(),W->IsPaused(),G?G->SimulationSpeed:1.f,WorstFrame*1000.f,*Mem);
	Record(TEXT("snapshot"),State);
	FGenericCrashContext::SetGameData(TEXT("RD.MapMode"),Map+TEXT(" / ")+Mode);
	FGenericCrashContext::SetGameData(TEXT("RD.Memory"),Mem);
	FGenericCrashContext::SetGameData(TEXT("RD.Effects"),FString::Printf(TEXT("actors=%d fx_live=%d fx_pool=%d"),Actors,LiveFx,PoolFx));
	WorstFrame=0.f;
}

FString FRobotDiagnostics::LogPath(){return DiagnosticPath;}

#if !UE_BUILD_SHIPPING
namespace
{
	FAutoConsoleCommand DiagnosticCommand(TEXT("rd.Diagnostics"),TEXT("Flush a session/memory/effects snapshot and print the local log path."),FConsoleCommandDelegate::CreateLambda([]{FRobotDiagnostics::Snapshot();UE_LOG(LogTemp,Display,TEXT("RD_DIAGNOSTICS %s"),*FRobotDiagnostics::LogPath());}));
}
#endif
