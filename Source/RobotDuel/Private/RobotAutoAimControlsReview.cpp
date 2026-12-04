// Scripted engine-input and rendered settings checks, not physical mouse/gamepad acceptance.
#if !UE_BUILD_SHIPPING
#include "RobotDuelGameMode.h"
#include "RobotDuelHUD.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotModules.h"
#include "RobotVideoSettings.h"
#include "RobotLocale.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/PlayerInput.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "InputKeyEventArgs.h"
#include "UnrealClient.h"

namespace
{
const TCHAR* VideoSection=TEXT("/Script/RobotDuel.VideoSettings");

struct FAutoAimControlsReview
{
	struct FStep { FString Name; TFunction<void()> Run; bool Picture=false; };
	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<ARobotPlayerController> Controller;
	TArray<FStep> Steps;
	TArray<FString> Images;
	FString Dir,IniBefore,ScratchIni,IniContentsBefore,LanguageBefore,CommandLineBefore;
	FRobotVideo VideoBefore;
	FRobotLoadout PlayerBefore,EnemyBefore;
	ERobotMatchMode ModeBefore=ERobotMatchMode::VsAI;
	int32 MapBefore=0,Passed=0,Failed=0,Index=-1;
	double Began=0.,Ready=0.;uint64 PhaseFrame=0;
	bool Capture=false,Quit=false,Finished=false,Queued=false,HaveSettings=false,HaveFixture=false,HadIni=false,HaveCommandLineOverride=false;
	bool WasGameTick=true,WasControllerTick=true,WasTest=false,WasCustom=false,WasHud=true;
	float SpeedBefore=1.f;
	~FAutoAimControlsReview(){Restore();}
	UWorld* W()const{return World.Get();}
	ARobotDuelGameMode* G()const{return W()?W()->GetAuthGameMode<ARobotDuelGameMode>():nullptr;}
	ARobotPlayerController* PC()const{return Controller.Get();}
	ARobotDuelHUD* HUD()const{return PC()?Cast<ARobotDuelHUD>(PC()->GetHUD()):nullptr;}
	void Line(const FString& Text)
	{
		UE_LOG(LogTemp,Display,TEXT("%s"),*Text);
		FFileHelper::SaveStringToFile(Text+LINE_TERMINATOR,*(Dir/TEXT("checks.txt")),FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM,&IFileManager::Get(),FILEWRITE_Append);
	}
	void Check(bool Good,const TCHAR* Label){Good?++Passed:++Failed;Line(FString::Printf(TEXT("AUTO_AIM_CONTROLS_TEST %s: %s"),Good?TEXT("PASS"):TEXT("FAIL"),Label));}
	void Key(const FKey& Input,EInputEvent Event)
	{
		PC()->InputKey(FInputKeyEventArgs(W()->GetGameViewport()->Viewport,FInputDeviceId::CreateFromInternalId(0),Input,Event,FPlatformTime::Cycles64()));
	}
	void Frame()
	{
		PC()->PlayerTick(1.f/60.f); // Super::PlayerTick processes the engine input stack exactly once.
	}
	void Press(const FKey& Input){Key(Input,IE_Pressed);Frame();Key(Input,IE_Released);Frame();}
	void CheckBounds(bool Listening)
	{
		int32 Width=0,Height=0,Bindings=0;PC()->GetViewportSize(Width,Height);bool Inside=Width>0 && Height>0;
		for(const auto& B:HUD()->ReviewButtons())
		{
			Inside&=B.Box.Min.X>=0.f && B.Box.Min.Y>=0.f && B.Box.Max.X<=Width && B.Box.Max.Y<=Height;
			Bindings+=B.Action==TEXT("vbind_partlock");
		}
		Check(Inside,TEXT("rendered aiming controls remain inside the viewport"));
		Check(Listening?Bindings==0:Bindings>=FRobotVideo::BindingCount(),TEXT("all binding controls are available normally and cannot be clicked during capture"));
	}
	bool SetUp()
	{
		if(!G() || !PC() || !HUD() || !PC()->PlayerInput || !W()->GetGameViewport() || !GConfig)return false;
		// Finish the ordinary read-only settings load before redirecting any saves.
		FRobotVideo::LoadAndApply(W());VideoBefore=FRobotVideo::Get();LanguageBefore=FRobotLocale::Language();IniBefore=GGameUserSettingsIni;
		HadIni=FFileHelper::LoadFileToString(IniContentsBefore,*IniBefore);ScratchIni=FPaths::ConvertRelativePathToFull(Dir/TEXT("GameUserSettings.ini"));
		// UE5.8 ignores SetString for an unknown config filename. Register only
		// this unique disposable file before allowing any settings writes.
		if(GConfig->FindConfigFile(ScratchIni) || IFileManager::Get().FileExists(*ScratchIni)
			|| FPaths::ConvertRelativePathToFull(IniBefore).Equals(ScratchIni,ESearchCase::IgnoreCase))return false;
		HaveSettings=true;GConfig->Add(ScratchIni,FConfigFile());GGameUserSettingsIni=ScratchIni;
		// -Multiprocess normally suppresses config writes. Enable them only
		// while the global user-settings destination points at this scratch file.
		CommandLineBefore=FCommandLine::Get();HaveCommandLineOverride=true;
		FCommandLine::Append(TEXT(" -MultiprocessSaveConfig"));
		auto& V=FRobotVideo::Get();V.PartLockKeyName=EKeys::W.GetFName();FRobotVideo::SanitizeAimBindings(V);
		V.bPartLock=true;V.bPartLockAlways=false;V.PartLockSensitivity=1.f;V.Language=TEXT("en");FRobotLocale::SetLanguage(TEXT("en"));FRobotVideo::Save();
		WasGameTick=G()->IsActorTickEnabled();WasControllerTick=PC()->IsActorTickEnabled();WasTest=G()->bTestDuel;WasCustom=G()->bUseCustomLoadouts;
		PlayerBefore=G()->PlayerLoadout;EnemyBefore=G()->EnemyLoadout;ModeBefore=G()->Mode;MapBefore=G()->MapChoice();SpeedBefore=G()->SimulationSpeed;WasHud=HUD()->bShowHUD;HaveFixture=true;
		G()->EnterMenu();G()->SetMapChoice(0);G()->SetMode(ERobotMatchMode::VsAI);G()->SetSimulationSpeed(1.f);
		FRobotLoadout Kit;Kit.Chassis=TEXT("brawler");Kit.Legs=TEXT("walker");Kit.Reactor=TEXT("standard");Kit.Armor=TEXT("light");Kit.Weapons.Add(TEXT("armL"),TEXT("mg"));
		G()->bUseCustomLoadouts=true;G()->PlayerLoadout=G()->EnemyLoadout=Kit;G()->bTestDuel=true;G()->StartMatch();G()->FinishPerks();G()->Perk.bOpen=false;G()->State=ERobotMatchState::Fight;G()->SetActorTickEnabled(false);
		for(ARobotPawn* R:G()->Robots)if(R)
		{
			R->SetActorTickEnabled(false);R->Input=FRobotInput();R->Vel=FVector::ZeroVector;
			if(auto* C=R->GetController();C && C!=PC())C->SetActorTickEnabled(false);
			if(auto* M=URobotModuleComponent::Of(R))M->SetComponentTickEnabled(false);
		}
		PC()->SetActorTickEnabled(false);PC()->FlushPressedKeys();HUD()->bShowHUD=true;PC()->MousePos=FVector2D(-1.f,-1.f);PC()->OpenSettings();PC()->bAimSettingsOpen=true;PC()->AimSettingsRow=0;
		Check(Cast<ARobotPawn>(PC()->GetPawn())!=nullptr,TEXT("small offline arena fixture has a real local pilot"));
		Line(FString::Printf(TEXT("AUTO_AIM_CONTROLS_SETUP map=%s quality=%d settings_ini_redirected=1 physical_input=0 online=0"),*W()->GetMapName(),V.Quality));return true;
	}
	void Add(const TCHAR* Name,TFunction<void()> Action,bool Picture=false){Steps.Add({Name,MoveTemp(Action),Picture});}
	void Plan()
	{
		Add(TEXT("01-aim-settings-english"),[this]{FRobotLocale::SetLanguage(TEXT("en"));PC()->bAimSettingsOpen=true;},true);
		Add(TEXT("02-listening-english"),[this]
		{
			CheckBounds(false);PC()->BeginAimKeyBinding(int32(ERobotAimBinding::Activate));
			Check(PC()->bRebindingPartLock && PC()->PartLockRebindAction==int32(ERobotAimBinding::Activate),TEXT("the public capture action enters the real activation-key listener"));
		},true);
		Add(TEXT("03-capture-input"),[this]
		{
			CheckBounds(true);const FKey Previous=FRobotVideo::BindingKey(ERobotAimBinding::Activate);
			Press(EKeys::W);Check(PC()->bRebindingPartLock && FRobotVideo::BindingKey(ERobotAimBinding::Activate)==Previous,TEXT("reserved movement W is consumed and cannot replace the activation key"));
			Key(EKeys::U,IE_Repeat);Frame();Check(PC()->bRebindingPartLock && FRobotVideo::BindingKey(ERobotAimBinding::Activate)==Previous,TEXT("an OS repeat cannot accept a new key during capture"));
			Key(EKeys::U,IE_Pressed);Frame();Check(!PC()->bRebindingPartLock && FRobotVideo::BindingKey(ERobotAimBinding::Activate)==EKeys::U,TEXT("a fresh allowed key reaches InputKey and saves the new activation binding"));Key(EKeys::U,IE_Released);Frame();
			PC()->BeginAimKeyBinding(int32(ERobotAimBinding::Activate));Press(EKeys::Q);
			Check(PC()->bRebindingPartLock && FRobotVideo::BindingKey(ERobotAimBinding::Activate)==EKeys::U,TEXT("duplicate Q remains assigned to previous-target and cannot also activate aim"));
			Press(EKeys::Escape);Check(!PC()->bRebindingPartLock && PC()->bSettingsOpen && FRobotVideo::BindingKey(ERobotAimBinding::Activate)==EKeys::U,TEXT("Escape cancels capture without closing Settings or changing its saved binding"));
		});
		Add(TEXT("04-focus-flush"),[this]
		{
			const FKey Previous=FRobotVideo::BindingKey(ERobotAimBinding::RightTarget);PC()->BeginAimKeyBinding(int32(ERobotAimBinding::RightTarget));PC()->FlushPressedKeys();Frame();
			Check(!PC()->bRebindingPartLock && FRobotVideo::BindingKey(ERobotAimBinding::RightTarget)==Previous,TEXT("viewport focus-loss flushing cancels listening without assigning a key"));
			Key(EKeys::U,IE_Repeat);Frame();Check(!PC()->IsPilotKeyDown(EKeys::U),TEXT("a stale repeat after focus flush cannot reactivate the newly assigned gameplay key"));
			PC()->PartLockBindMessage.Reset();
		});
		Add(TEXT("05-aim-settings-russian"),[this]
		{
			auto& V=FRobotVideo::Get();FRobotVideo::Step(W(),ERobotVideoRow::PartLock,1);
			Check(V.bPartLock && V.bPartLockAlways,TEXT("the real mode-setting action advances Hold to Always"));
			FRobotVideo::Step(W(),ERobotVideoRow::PartLock,1);Check(!V.bPartLock && !V.bPartLockAlways,TEXT("the next mode action switches auto aim completely off"));
			FRobotVideo::Step(W(),ERobotVideoRow::PartLock,1);Check(V.bPartLock && !V.bPartLockAlways,TEXT("the mode-setting action restores Hold after Off"));
			FRobotVideo::Step(W(),ERobotVideoRow::PartLock,1);FRobotVideo::Step(W(),ERobotVideoRow::PartLockSensitivity,1);FRobotVideo::Step(W(),ERobotVideoRow::PartLockSensitivity,1);
			Check(FMath::IsNearlyEqual(V.PartLockSensitivity,1.5f),TEXT("two sensitivity-setting actions move the independent gain from100 to150 percent"));
			V.Language=TEXT("ru");FRobotLocale::SetLanguage(TEXT("ru"));FRobotVideo::Save();PC()->bAimSettingsOpen=true;PC()->AimSettingsRow=0;
		},true);
		Add(TEXT("06-persistence-and-input-barrier"),[this]
		{
			CheckBounds(false);if(GConfig)GConfig->Flush(false,ScratchIni);FConfigFile Saved;Saved.Read(ScratchIni);
			const FConfigSection* Section=Saved.FindSection(VideoSection);auto Value=[&](const TCHAR* Name){const FConfigValue* Found=Section?Section->Find(FName(Name)):nullptr;return Found?Found->GetValue():FString();};
			Check(IFileManager::Get().FileExists(*ScratchIni) && Value(TEXT("PartLockKey"))==TEXT("U"),TEXT("the actual saved ini contains the accepted key in the disposable location"));
			Check(Value(TEXT("PartLock")).ToBool() && Value(TEXT("PartLockAlways")).ToBool() && FMath::IsNearlyEqual(FCString::Atof(*Value(TEXT("PartLockSensitivity"))),1.5f),TEXT("enabled/Always mode and independent part sensitivity persist to disk"));
			PC()->CloseSettings();Frame();Check(!PC()->IsPilotKeyDown(EKeys::U),TEXT("closing the controls page does not turn the captured key into a held gameplay command"));
			Key(EKeys::U,IE_Repeat);Frame();Check(!PC()->IsPilotKeyDown(EKeys::U),TEXT("auto-repeat remains blocked after the UI closes"));
			Key(EKeys::U,IE_Released);Frame();Key(EKeys::U,IE_Pressed);Frame();Check(PC()->IsPilotKeyDown(EKeys::U),TEXT("a genuine release and fresh press restores the configured gameplay key"));Key(EKeys::U,IE_Released);Frame();
		});
	}
	void Restore()
	{
		if(HaveFixture && W() && !W()->bIsTearingDown)
		{
			HaveFixture=false;if(PC()){PC()->CloseSettings();PC()->FlushPressedKeys();PC()->SetActorTickEnabled(WasControllerTick);}
			if(G()){G()->EnterMenu();G()->bTestDuel=WasTest;G()->bUseCustomLoadouts=WasCustom;G()->PlayerLoadout=PlayerBefore;G()->EnemyLoadout=EnemyBefore;G()->SetMapChoice(MapBefore);G()->SetMode(ModeBefore);G()->SetSimulationSpeed(SpeedBefore);G()->SetActorTickEnabled(WasGameTick);}
			if(HUD())HUD()->bShowHUD=WasHud;
		}
		if(HaveSettings)
		{
			HaveSettings=false;
			if(GConfig){GConfig->Flush(false,ScratchIni);GConfig->Remove(ScratchIni);}
			// Restore the write-suppression policy before the ordinary path can
			// become a target again, including setup aborts and destructor cleanup.
			if(HaveCommandLineOverride){FCommandLine::Set(*CommandLineBefore);HaveCommandLineOverride=false;}
			GGameUserSettingsIni=IniBefore;FRobotVideo::Get()=VideoBefore;FRobotLocale::SetLanguage(LanguageBefore);
			if(W() && !W()->bIsTearingDown){FRobotVideo::ApplyPicture(W());if(PC())PC()->FlushPressedKeys();}
		}
	}
	bool End()
	{
		if(Finished)return false;Finished=true;
		if(Capture)for(const auto& File:Images)Check(IFileManager::Get().FileExists(*(Dir/File)),TEXT("requested image exists in this unique review run"));
		Restore();FString Contents;const bool HasIniNow=FFileHelper::LoadFileToString(Contents,*IniBefore);
		Check(HadIni?HasIniNow && Contents==IniContentsBefore:!HasIniNow,TEXT("the original GameUserSettings ini was not modified"));
		Line(TEXT("UNVERIFIED physical_keyboard_mouse=1 gamepad=1 separate_host_client=1"));Line(FString::Printf(TEXT("AUTO_AIM_CONTROLS_REVIEW_COMPLETE passed=%d failed=%d images=%d"),Passed,Failed,Images.Num()));
		if(Quit)FPlatformMisc::RequestExit(false);return false;
	}
	bool Tick()
	{
		if(!W() || W()->bIsTearingDown){Restore();return false;}const double Now=FPlatformTime::Seconds();
		if(Now-Began>180.){Check(false,TEXT("review finishes within 180 seconds"));return End();}if(Now<Ready)return true;
		if(Index<0)
		{
			if(!Controller.IsValid())Controller=Cast<ARobotPlayerController>(W()->GetFirstPlayerController());if(!G() || !PC() || !HUD()){Ready=Now+.1;return true;}
			if(!SetUp()){Check(false,TEXT("runtime controls fixture initializes"));return End();}Plan();Index=0;Steps[Index].Run();PhaseFrame=GFrameCounter;Ready=Now+.6;return true;
		}
		if(GFrameCounter<PhaseFrame+3)return true;
		if(!Queued)
		{
			if(Capture && Steps[Index].Picture){const FString File=Steps[Index].Name+TEXT(".png");Images.Add(File);FScreenshotRequest::RequestScreenshot(Dir/File,false,false);}
			Queued=true;PhaseFrame=GFrameCounter;Ready=Now+.3;return true;
		}
		++Index;Queued=false;if(Index>=Steps.Num())return End();Steps[Index].Run();PhaseFrame=GFrameCounter;Ready=Now+.5;return true;
	}
};

TWeakPtr<FAutoAimControlsReview> Active;
void Run(const TArray<FString>& Args,UWorld* World)
{
	if(!World || World->GetNetMode()!=NM_Standalone || Active.IsValid())return;FString Profile;
	if(!FParse::Value(FCommandLine::Get(),TEXT("RDProfileDir="),Profile) || Profile.IsEmpty())
	{UE_LOG(LogTemp,Error,TEXT("AUTO_AIM_CONTROLS_REVIEW_REJECTED: launch offline with disposable -RDProfileDir=<scratch directory>"));return;}
	auto Review=MakeShared<FAutoAimControlsReview>();Active=Review;Review->World=World;Review->Capture=Args.Contains(TEXT("capture"));Review->Quit=Args.Contains(TEXT("quit"));Review->Began=FPlatformTime::Seconds();Review->Ready=Review->Began+.5;
	const FString Root=FPaths::ProjectSavedDir()/TEXT("AutoAimControlsReview");Review->Dir=Root/(FDateTime::UtcNow().ToString(TEXT("%Y%m%d-%H%M%S"))+TEXT("-")+FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8));
	IFileManager::Get().MakeDirectory(*Review->Dir,true);FFileHelper::SaveStringToFile(Review->Dir,*(Root/TEXT("latest.txt")));Review->Line(TEXT("AUTO_AIM_CONTROLS_REVIEW_START actual_engine_input=1 physical_input=0 offline=1 explicit_profile_dir=1"));
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Review](float){return Review->Tick();}));
}
FAutoConsoleCommandWithWorldAndArgs Command(TEXT("rd.AutoAimControlsReview"),TEXT("Scripted key capture/settings persistence/UI review; requires offline disposable -RDProfileDir=. [capture] [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
