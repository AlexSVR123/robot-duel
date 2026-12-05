#include "RobotDuelData.h"
#include "RobotMovementPace.h"
#include "RobotDevSettings.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "JsonObjectConverter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotMovementPaceTest, "RobotDuel.Balance.MovementPace",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotMovementPaceTest::RunTest(const FString&)
{
	FRobotDuelData Current;
	FString Json;
	if (!TestTrue(TEXT("game balance data loads"), FFileHelper::LoadFileToString(Json,
		*(FPaths::ProjectContentDir()/TEXT("Data/RobotDuelData.json")))
		&& FJsonObjectConverter::JsonObjectStringToUStruct(Json,&Current,0,0))) return false;
	// Authored JSON stays at original speed. The runtime catalog applies the developer pace exactly once.
	FRobotDuelData Previous=Current;
	FRobotMovementBaseline Baseline; Baseline.Capture(Previous);
	Baseline.Apply(Current, FRobotMovementPace::DefaultPercent);
	struct FLegBaseline { const TCHAR* Id; float Speed,Accel,Turn,Strafe; };
	const FLegBaseline Legs[]={{TEXT("walker"),9.f,14.f,105.f,.45f},
		{TEXT("tracks"),7.2f,9.f,78.f,0.f},{TEXT("strider"),10.8f,13.f,118.f,.65f},
		{TEXT("paws"),11.8f,17.f,135.f,.6f},{TEXT("hover"),12.5f,10.f,125.f,.9f}};
	for (const auto& Before:Legs)
	{
		auto* Now=Current.Legs.Find(Before.Id);
		if (!TestNotNull(TEXT("each locomotion type exists"),Now)) return false;
		TestTrue(TEXT("cruising speed and acceleration are 85%, with the same acceleration time"),
			FMath::IsNearlyEqual(Now->Speed,Before.Speed*.85f,.00001f) && FMath::IsNearlyEqual(Now->Accel,Before.Accel*.85f,.00001f)
			&& FMath::IsNearlyEqual(Now->Speed/Now->Accel,Before.Speed/Before.Accel,.00001f));
		TestTrue(TEXT("hull turning and sidestep ratio retain their original tuning"),
			Now->Turn==Before.Turn && Now->Strafe==Before.Strafe);
		Previous.Legs[Before.Id].Speed=Before.Speed;Previous.Legs[Before.Id].Accel=Before.Accel;
	}
	int32 Checked=0;
	for (const auto& Preset:Current.Presets) for (const auto& Before:Legs) for (int32 Tier:{0,2})
	{
		FRobotLoadout Lo=Preset.Loadout;Lo.Legs=Before.Id;
		const FItemStateFn Gear=[Tier](const FString&,const FString&){FItemState S;S.Grade=Tier;S.Level=Tier;S.Mk=Tier+1;return S;};
		const FRobotStats Now=URobotDuelDataSubsystem::ComputeStats(Current,Lo,Gear);
		const FRobotStats Old=URobotDuelDataSubsystem::ComputeStats(Previous,Lo,Gear);
		TestTrue(TEXT("every frame/load/upgrade combination keeps the same 85% locomotion ratio"),
			FMath::IsNearlyEqual(Now.Speed,Old.Speed*.85f,.0001f) && FMath::IsNearlyEqual(Now.Accel,Old.Accel*.85f,.0001f));
		TestTrue(TEXT("movement reduction cannot change steering, gun traversal, heat budgets or damage rate"),
			Now.Turn==Old.Turn && Now.TwistRate==Old.TwistRate && Now.TwistLimit==Old.TwistLimit
			&& Now.HeatCap==Old.HeatCap && Now.Cooling==Old.Cooling && Now.Dps==Old.Dps && Now.HeatRate==Old.HeatRate);
		++Checked;
	}
	TestTrue(TEXT("the comparison exercises real catalog loadouts"),Checked>0);
	const auto* Dash=Current.Supers.Find(TEXT("dash"));const auto* Jump=Current.Supers.Find(TEXT("pounce"));
	TestTrue(TEXT("dash covers 85% distance in its existing duration and cooldown"),
		Dash && FMath::IsNearlyEqual(Dash->Speed,24.f*.85f,.00001f) && Dash->Time==1.2f && Dash->Cooldown==12.f);
	TestTrue(TEXT("pounce reduces horizontal reach while preserving gravity, height and cooldown"),
		Jump && FMath::IsNearlyEqual(Jump->Range,18.f*.85f,.00001f) && Jump->Vy==7.f && Jump->Cooldown==16.f);
	// Moving the setting repeatedly never compounds the earlier 70% reduction or introduces drift.
	for (int32 Cycle=0;Cycle<100;++Cycle) for(float Percent:{50.f,70.f,85.f,100.f})
	{
		Baseline.Apply(Current,Percent);
		for (const auto& Before:Legs)
			if (!TestTrue(TEXT("every setting starts from the original authored motion"),
				Current.Legs[Before.Id].Speed==Previous.Legs[Before.Id].Speed*(Percent/100.f)
				&& Current.Legs[Before.Id].Accel==Previous.Legs[Before.Id].Accel*(Percent/100.f))) return false;
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotMovementDeveloperTest, "RobotDuel.Balance.MovementDeveloperSetting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotMovementDeveloperTest::RunTest(const FString&)
{
	TestEqual(TEXT("the new default is 15% below original speed"),FRobotMovementPace::DefaultPercent,85.f);
	TestEqual(TEXT("each page step is five percentage points"),FRobotMovementPace::StepPercent,5.f);
	TestEqual(TEXT("invalid low speed is clamped"),FRobotMovementPace::Sanitize(-100.f),50.f);
	TestEqual(TEXT("invalid high speed is clamped"),FRobotMovementPace::Sanitize(1000.f),100.f);
	for(float Local:{50.f,70.f,85.f,100.f}) for(float Host:{50.f,70.f,85.f,100.f})
	{
		TestEqual(TEXT("a client ignores its own movement preference"),FRobotMovementPace::Resolve(true,Local,Host),Host);
		TestEqual(TEXT("offline/host uses the developer preference"),FRobotMovementPace::Resolve(false,Local,Host),Local);
	}
	TestEqual(TEXT("movement extends the existing page"),FRobotDevSettings::RowCount(),int32(ERobotHitTune::Count)+1);
	TestEqual(TEXT("the new row names its own console variable"),FRobotDevSettings::ConsoleName(FRobotDevSettings::MovementRow()),FString(TEXT("rd.MovementPercent")));
	TestEqual(TEXT("hit feedback rows retain their positions"),FRobotDevSettings::ConsoleName(0),FRobotHitTuning::ConsoleName(ERobotHitTune::CounterPlace));
	return true;
}
#endif

#if !UE_BUILD_SHIPPING
#include "RobotPawn.h"
#include "RobotMule.h"
#include "RobotCombat.h"
#include "RobotPlayerController.h"
#include "Engine/World.h"
#include "GameFramework/WorldSettings.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/ScopeExit.h"
#include "Containers/Ticker.h"
#include "UnrealClient.h"

namespace
{
void RunMovementPaceTest(const TArray<FString>& Args,UWorld* World)
{
	FString Profile;
	if (!World || World->GetNetMode()!=NM_Standalone
		|| !FParse::Value(FCommandLine::Get(),TEXT("RDProfileDir="),Profile) || Profile.IsEmpty())
	{UE_LOG(LogTemp,Error,TEXT("MOVEMENT_PACE_TEST_REJECTED: use a disposable offline -RDProfileDir="));return;}
	auto* PaceVar=IConsoleManager::Get().FindConsoleVariable(TEXT("rd.MovementPercent"));
	if(!PaceVar)return;
	const float PreviousPace=PaceVar->GetFloat();PaceVar->Set(85.f,ECVF_SetByConsole);
	ON_SCOPE_EXIT{PaceVar->Set(PreviousPace,ECVF_SetByConsole);};
	auto* Combat=URobotCombatSubsystem::Get(World);if(!Combat || !URobotDuelDataSubsystem::Get(World))return;
	int32 Passed=0,Failed=0;
	auto Check=[&](bool Good,const FString& Label){Good?++Passed:++Failed;UE_LOG(LogTemp,Display,TEXT("MOVEMENT_PACE_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),*Label);};
	const bool FightingBefore=Combat->bFighting;Combat->bFighting=true;
	const float DilationBefore=World->GetWorldSettings()->TimeDilation;
	TArray<ARobotPawn*> Fixtures;
	ON_SCOPE_EXIT{for(auto* R:Fixtures)if(IsValid(R))R->Destroy();Combat->bFighting=FightingBefore;};
	FActorSpawnParameters Spawn;Spawn.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto Make=[&](const TCHAR* Legs,bool Reference,bool Armed)
	{
		FRobotLoadout Lo;Lo.Legs=Legs;if(Armed)Lo.Weapons.Add(TEXT("armL"),TEXT("mg"));
		auto* R=World->SpawnActor<ARobotPawn>(ARobotPawn::StaticClass(),FTransform::Identity,Spawn);
		if(R){Fixtures.Add(R);R->InitRobot(0,Lo,FItemStateFn(),TEXT("Movement acceptance"));R->SetActorTickEnabled(false);R->SuperId.Reset();
			if(Reference){R->Stats.Speed/=.85f;R->Stats.Accel/=.85f;}}
		return R;
	};
	for(const TCHAR* Leg:{TEXT("walker"),TEXT("tracks"),TEXT("strider"),TEXT("paws"),TEXT("hover")})
	{
		auto* Slow=Make(Leg,false,false);auto* Old=Make(Leg,true,false);
		if(!Slow || !Old){Check(false,TEXT("movement fixtures spawn"));continue;}
		for(int32 Mode=0;Mode<3;++Mode)
		{
			Slow->Place(FVector2D(100000,100000),0.f);Old->Place(FVector2D(100000,104000),0.f);
			const FVector StartSlow=Slow->GetActorLocation(),StartOld=Old->GetActorLocation();
			for(auto* R:{Slow,Old}){R->Vel=FVector::ZeroVector;R->Input=FRobotInput();R->Input.Throttle=Mode==0?1.f:Mode==1?-1.f:0.f;R->Input.Strafe=Mode==2?1.f:0.f;}
			for(int32 Tick=0;Tick<120;++Tick){Slow->Tick(1.f/60.f);Old->Tick(1.f/60.f);}
			const double NewTravel=FVector::Dist2D(StartSlow,Slow->GetActorLocation()),OldTravel=FVector::Dist2D(StartOld,Old->GetActorLocation());
			Check(FMath::Abs(NewTravel-.85*OldTravel)<.15,FString::Printf(TEXT("%s mode%d actual travel is 85%% (%.2f/%.2f cm)"),Leg,Mode,NewTravel,OldTravel));
		}
		Slow->Destroy();Old->Destroy();Fixtures.Remove(Slow);Fixtures.Remove(Old);
	}
	auto* Mule=World->SpawnActor<ARobotMule>(ARobotMule::StaticClass(),FTransform::Identity,Spawn);
	if(Mule)
	{
		Fixtures.Add(Mule);Mule->SetActorLocation(FVector(100000,110000,110));Mule->BuildMule(0,false);Mule->SetActorTickEnabled(false);
		const TArray<FVector> Route={FVector(100000,110000,110),FVector(110000,110000,110)};
		Mule->ConfigureLane(Route,nullptr,0.f);
		for(int32 Tick=0;Tick<120;++Tick)Mule->Tick(1.f/60.f);
		Check(FMath::IsNearlyEqual(Mule->Stats.Speed,2.975f,.0001f) && FMath::Abs(Mule->Vel.Size2D()-2.975)<.02,
			TEXT("factory infantry actually marches at 85% speed, using its displayed stats"));
		Check(Mule->Weapons.Num()==1 && Mule->Weapons[0].Fit.Def.FireRate==8.f && Mule->Weapons[0].Fit.Def.Speed==400.f,
			TEXT("factory infantry retains its gun cadence and projectile speed"));
	}
	else Check(false,TEXT("factory infantry fixture spawns"));
	auto* Slow=Make(TEXT("walker"),false,true);auto* Old=Make(TEXT("walker"),true,true);
	if(Slow && Old && Slow->Weapons.Num()==1 && Old->Weapons.Num()==1)
	{
		Slow->Place(FVector2D(100000,100000),0.f);Old->Place(FVector2D(100000,104000),0.f);
		for(auto* R:{Slow,Old}){R->Input=FRobotInput();R->Input.Throttle=1.f;R->Input.bFireL=true;R->Input.bHasAim=true;R->Input.Aim=R->TorsoPos()+FVector(100000,0,0);}
		for(int32 Tick=0;Tick<90;++Tick){Slow->Tick(1.f/60.f);Old->Tick(1.f/60.f);}
		const auto& A=Slow->Weapons[0];const auto& B=Old->Weapons[0];
		Check(A.ShotSequence>0 && A.ShotSequence==B.ShotSequence,TEXT("moving slower preserves actual gun discharge cadence"));
		Check(FMath::IsNearlyEqual(A.LocalHeat,B.LocalHeat,.0001f) && FMath::IsNearlyEqual(A.Cd,B.Cd,.0001f)
			&& FMath::IsNearlyEqual(A.RecoveryLeft,B.RecoveryLeft,.0001f),TEXT("gun heat, cooldown and recovery use their original clock"));
		Check(A.Fit.Def.Speed==B.Fit.Def.Speed,TEXT("the fitted projectile keeps its original launch speed"));
		const float Speed=Slow->Stats.Speed,Hp=Slow->Parts.FindChecked(TEXT("torso")).Hp,Heat=Slow->Heat,Cd=A.Cd;
		const uint32 Shots=A.ShotSequence;Slow->Input=FRobotInput();
		PaceVar->Set(70.f,ECVF_SetByConsole);Slow->Tick(0.f);
		Check(FMath::IsNearlyEqual(Slow->Stats.Speed,Speed*70.f/85.f,.0001f),TEXT("live developer changes update an existing robot exactly once"));
		PaceVar->Set(100.f,ECVF_SetByConsole);Slow->Tick(0.f);
		PaceVar->Set(85.f,ECVF_SetByConsole);Slow->Tick(0.f);
		Check(FMath::IsNearlyEqual(Slow->Stats.Speed,Speed,.0001f) && Slow->Parts.FindChecked(TEXT("torso")).Hp==Hp
			&& Slow->Heat==Heat && Slow->Weapons[0].Cd==Cd && Slow->Weapons[0].ShotSequence==Shots,
			TEXT("pace changes preserve damage, heat, gun cooldown and discharge count"));
	}
	else Check(false,TEXT("armed clock fixtures spawn"));
	Check(World->GetWorldSettings()->TimeDilation==DilationBefore,TEXT("movement change never changes global simulation time"));
	UE_LOG(LogTemp,Display,TEXT("MOVEMENT_PACE_TEST_COMPLETE passed=%d failed=%d"),Passed,Failed);
	if(Args.Contains(TEXT("page")))
	{
		// Startup ExecCmds can run before the controller/HUD begins play. Wait on real frames,
		// then keep the process alive until the captured page actually reaches disk.
		const TWeakObjectPtr<UWorld> ReviewWorld(World);
		const FString Picture=Profile/TEXT("MovementDeveloperPage.png");
		const bool QuitAfter=Args.Contains(TEXT("quit"));
		const double Started=FPlatformTime::Seconds();
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda(
			[ReviewWorld,Picture,QuitAfter,Started,Opened=0.,Requested=false](float) mutable
			{
				const double Now=FPlatformTime::Seconds();
				if(Now-Started>60. || !ReviewWorld.IsValid())
				{
					UE_LOG(LogTemp,Error,TEXT("MOVEMENT_PAGE_TEST_FAILED: controller/HUD or screenshot not ready"));
					if(QuitAfter)FPlatformMisc::RequestExit(false);
					return false;
				}
				if(Opened==0.)
				{
					auto* PC=Cast<ARobotPlayerController>(ReviewWorld->GetFirstPlayerController());
					if(!PC || !PC->HasActorBegunPlay() || !PC->GetHUD())return true;
					PC->OpenSettings();PC->bHitsDevOpen=true;PC->HitsDevRow=FRobotDevSettings::MovementRow();
					Opened=Now;
					return true;
				}
				if(!Requested && Now-Opened>2.){FScreenshotRequest::RequestScreenshot(Picture,false,false);Requested=true;}
				if(Requested && IFileManager::Get().FileSize(*Picture)>0)
				{
					UE_LOG(LogTemp,Display,TEXT("MOVEMENT_PAGE_TEST_COMPLETE screenshot=%s"),*Picture);
					if(QuitAfter)FPlatformMisc::RequestExit(false);
					return false;
				}
				return true;
			}));
		return;
	}
	if(Args.Contains(TEXT("quit")))FPlatformMisc::RequestExit(false);
}
FAutoConsoleCommandWithWorldAndArgs MovementPaceCommand(TEXT("rd.MovementPaceTest"),TEXT("Disposable offline movement/weapon-clock regression. [page] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunMovementPaceTest));
}
#endif
