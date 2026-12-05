#include "RobotPlayerController.h"
#include "RobotMenuSession.h"
#include "RobotBallistics.h"
#include "RobotAimZoom.h"
#include "RobotCockpit.h"
#include "RobotModules.h"
#include "RobotPartLockTelemetry.h"

#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotCosmetics.h"
#include "RobotDuelGameMode.h"
#include "RobotDuelHUD.h"
#include "RobotGarage.h"
#include "RobotHitCallouts.h"
#include "RobotDevSettings.h"
#include "RobotDuelData.h"
#include "RobotWar.h"
#include "RobotVideoSettings.h"
#include "RobotWeaponRange.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/CameraActor.h"
#include "Misc/App.h"
#include "Misc/ScopeExit.h"
#include "InputKeyEventArgs.h"
#include "GameFramework/InputSettings.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "Engine/Console.h"
#include "InputCoreTypes.h"
#include "HAL/IConsoleManager.h"
#include "RobotNet.h"
#include "RobotOnline.h"
#include "GameFramework/PlayerState.h"
#include "HAL/PlatformApplicationMisc.h"
#include "UnrealClient.h"

namespace
{
	const FKey ShopDigits[] = {EKeys::Zero,EKeys::One,EKeys::Two,EKeys::Three,EKeys::Four,EKeys::Five,EKeys::Six,EKeys::Seven,EKeys::Eight,EKeys::Nine};
	const FKey ShopPadDigits[] = {EKeys::NumPadZero,EKeys::NumPadOne,EKeys::NumPadTwo,EKeys::NumPadThree,EKeys::NumPadFour,EKeys::NumPadFive,EKeys::NumPadSix,EKeys::NumPadSeven,EKeys::NumPadEight,EKeys::NumPadNine};
	constexpr int32 ShopBackInput=10,ShopPreviousPageInput=11,ShopNextPageInput=12,ShopConfirmInput=13;
	bool FreshShopKey(const ARobotPlayerController& PC,const FKey& Key)
	{
		return PC.IsPilotKeyDown(Key) && PC.WasInputKeyJustPressed(Key);
	}
	bool ShopKey(const FKey& Key)
	{
		for(int32 I=0;I<10;++I)if(Key==ShopDigits[I] || Key==ShopPadDigits[I])return true;
		return Key==EKeys::Enter || Key==EKeys::BackSpace || Key==EKeys::LeftBracket || Key==EKeys::RightBracket
			|| Key==EKeys::Escape || Key==EKeys::Tab || Key==FRobotVideo::BindingKey(ERobotAimBinding::Shop);
	}
}

ARobotPlayerController::ARobotPlayerController()
{
	bShowMouseCursor = false;
	PrimaryActorTick.bTickEvenWhenPaused = true;
	bShouldPerformFullTickWhenPaused = true;
}

void ARobotPlayerController::BeginPlay()
{
	Super::BeginPlay();
	if (!IsLocalController()) return; // a friend's controller on the host: their own game sets up their screen
	GetWorld()->bIsCameraMoveableWhenPaused = true;
	SetUIMode(true);
	FRobotVideo::LoadAndApply(GetWorld()); // saved brightness, gamma, quality, UI size, volume
}

void ARobotPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	FRobotPartLock::Reset(*this,TEXT("world_closed"));
	FRobotPartLockTelemetry::Report(*this,TEXT("world_closed"));
	FRobotPartLockTelemetry::Clear(*this);
	Super::EndPlay(EndPlayReason);
}

void ARobotPlayerController::ServerSetCosmetics_Implementation(const TArray<FString>& Slots, const TArray<FString>& Items)
{
	// Looks only. Every id is checked against this host's data, and a robot is only ever dressed through
	// FRobotCosmetics::Resolve, which checks again that each item fits the frame or gun it is on.
	NetCosmetics = FRobotCosmetics::FromClient(URobotDuelDataSubsystem::D(this), Slots, Items, PlayerState);
	if (ARobotPawn* Robot = Cast<ARobotPawn>(GetPawn())) Robot->RefreshPilotLook();
}

TMap<FString, FString> ARobotPlayerController::PilotCosmetics() const
{
	return IsLocalController() ? FRobotCosmetics::LocalWorn(this) : NetCosmetics;
}

bool ARobotPlayerController::IsPilotKeyDown(const FKey& Key) const
{
	return !PilotKeysNeedPress.Contains(Key) && IsInputKeyDown(Key);
}

bool ARobotPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
	if(bSettingsOpen && bRebindingPartLock)
	{
		// The click/Enter that began capture was forwarded before listening began.
		// Its release must still clear the engine's cached down state.
		if(Params.Event==IE_Released){PilotKeysNeedPress.Remove(Params.Key);return Super::InputKey(Params);}
		if(Params.Event==IE_Pressed || Params.Event==IE_DoubleClick)
		{
			if(Params.Key==EKeys::Escape)
			{
				bRebindingPartLock=false;PartLockBindMessage=TEXT("Binding cancelled.");
			}
			// Backspace is never a binding itself, so it can unassign an optional one.
			else if(Params.Key==EKeys::BackSpace && FRobotVideo::ClearAimKey(ERobotAimBinding(PartLockRebindAction)))
			{
				bRebindingPartLock=false;PartLockBindMessage=TEXT("Key cleared.");
			}
			else if(FRobotVideo::SetAimKey(Params.Key,ERobotAimBinding(PartLockRebindAction)))
			{
				bRebindingPartLock=false;PartLockBindMessage=TEXT("Key saved.");
				ResetPilotInput();PilotKeysNeedPress.Add(Params.Key);
			}
			else PartLockBindMessage=TEXT("That key is reserved or already assigned. Choose another key, or Escape to cancel.");
		}
		return true; // never forward a capture key or its repeats to gameplay/UI navigation
	}
	if(Params.Event==IE_Pressed && !IsInputKeyDown(Params.Key) && !bSettingsOpen)
	{
		const auto* G=GM();const auto* War=G?G->War.Get():nullptr;const auto* Pilot=Cast<ARobotPawn>(GetPawn());
		const auto* Viewport=GetWorld()?GetWorld()->GetGameViewport():nullptr;
		const bool Console=Viewport && Viewport->ViewportConsole && Viewport->ViewportConsole->ConsoleActive();
		if(War && Pilot && !War->bWatch && !War->bOver && !War->bHangar && !G->IsWatchMode() && !G->IsPlayerSpectating()
			&& !G->IsSimulationPaused() && !IsInputKeyDown(EKeys::LeftAlt) && !Console && !ARobotWeaponRange::Find(this)
			&& (War->bShopOpen || !G->Perk.bOpen) && (G->State==ERobotMatchState::Fight || War->OpeningPurchasePhase())
			&& War->CanUseArmory(Pilot))
		{
			int32 Input=INDEX_NONE;
			for(int32 I=0;I<10;++I)if(Params.Key==ShopDigits[I] || Params.Key==ShopPadDigits[I]){Input=I;break;}
			if(War->bShopOpen)
			{
				if(Params.Key==EKeys::BackSpace)Input=ShopBackInput;
				else if(Params.Key==EKeys::LeftBracket)Input=ShopPreviousPageInput;
				else if(Params.Key==EKeys::RightBracket)Input=ShopNextPageInput;
				else if(Params.Key==EKeys::Enter)Input=ShopConfirmInput;
			}
			if(Input!=INDEX_NONE && ShopInputQueue.Num()<4)ShopInputQueue.Emplace(Input,FPlatformTime::Seconds());
		}
	}
	if(Params.Event==IE_Repeat && ShopKey(Params.Key))
		if(const auto* G=GM();G && G->War && G->War->bShopOpen)return true;
	if(Params.Event==IE_Pressed || Params.Event==IE_DoubleClick || Params.Event==IE_Released)
		PilotKeysNeedPress.Remove(Params.Key);
	else if(Params.Event==IE_Repeat && PilotKeysNeedPress.Contains(Params.Key))
		return true; // An OS repeat is not a new press after respawn/focus/UI handover.
	return Super::InputKey(Params);
}

int32 ARobotPlayerController::TakeShopInput(bool bPageReady)
{
	const double Now=FPlatformTime::Seconds();
	while(!ShopInputQueue.IsEmpty() && Now-ShopInputQueue[0].Value>2.)ShopInputQueue.RemoveAt(0);
	if(ShopInputQueue.IsEmpty())return INDEX_NONE;
	const int32 Next=ShopInputQueue[0].Key;
	if(!bPageReady && ((Next>=1 && Next<=9) || Next==ShopConfirmInput))return INDEX_NONE;
	const int32 Digit=ShopInputQueue[0].Key;ShopInputQueue.RemoveAt(0);return Digit;
}

void ARobotPlayerController::ResetPilotInput(bool bResetViewControls)
{
	if(!IsLocalController())return;
	const FKey Controls[]={EKeys::W,EKeys::S,EKeys::A,EKeys::D,EKeys::Q,EKeys::E,
		EKeys::LeftMouseButton,EKeys::RightMouseButton,EKeys::SpaceBar,EKeys::Gamepad_RightShoulder};
	for(const FKey& Key:Controls)PilotKeysNeedPress.Add(Key);
	for(int32 I=0;I<int32(ERobotAimBinding::Count);++I)PilotKeysNeedPress.Add(FRobotVideo::BindingKey(ERobotAimBinding(I)));
	PilotKeysNeedPress.Add(EKeys::Z);PilotKeysNeedPress.Add(EKeys::X);
	for(int32 I=0;I<10;++I){PilotKeysNeedPress.Add(ShopDigits[I]);PilotKeysNeedPress.Add(ShopPadDigits[I]);}
	for(const FKey& Key:{EKeys::Enter,EKeys::BackSpace,EKeys::LeftBracket,EKeys::RightBracket,EKeys::Escape,EKeys::Tab,EKeys::B})PilotKeysNeedPress.Add(Key);
	if(bResetViewControls)
	{
		const FKey ViewKeys[]={EKeys::LeftShift,EKeys::RightShift,EKeys::LeftControl,EKeys::RightControl,EKeys::LeftAlt,EKeys::RightAlt};
		for(const FKey& Key:ViewKeys)PilotKeysNeedPress.Add(Key);
		TArray<FInputActionKeyMapping> Zoom;
		GetDefault<UInputSettings>()->GetActionMappingByName(TEXT("RobotZoom"),Zoom);
		for(const auto& Binding:Zoom)PilotKeysNeedPress.Add(Binding.Key);
		FRobotAimZoom::Reset(*this);
	}
	if(auto* P=Cast<ARobotPawn>(GetPawn())){P->Input=FRobotInput();P->AimTarget=FRobotAimTarget();}
	RotationInput=FRotator::ZeroRotator;
	FRobotPartLock::Reset(*this,TEXT("input_context"));
	CrosshairRobot.Reset();AimLabel.Reset();bAimOnEnemy=false;
}

void ARobotPlayerController::RefreshPilotInputContext()
{
	if(!IsLocalController())return;
	const auto* G=GM();const auto* P=Cast<ARobotPawn>(GetPawn());const auto* Local=G?G->LocalRobot():nullptr;
	constexpr uint16 Paused=8;
	uint16 Context=bSettingsOpen?2:0;
	if(G && (G->State==ERobotMatchState::Menu || G->State==ERobotMatchState::Over))Context|=1;
	if(G && G->War && G->War->bShopOpen)Context|=4;
	if(G && G->IsSimulationPaused())Context|=Paused;
	if(IsInputKeyDown(EKeys::LeftAlt))Context|=16;
	if((P && P->IsOut()) || (Local && Local->IsOut()))Context|=32;
	if(G && G->IsWatchMode())Context|=64;
	if(G && G->Perk.bOpen && !G->Perk.bWar)Context|=128;
	if(ARobotWeaponRange::Find(this))Context|=256;
	if(const auto* Viewport=GetWorld()?GetWorld()->GetGameViewport():nullptr)
		if(Viewport->ViewportConsole && Viewport->ViewportConsole->ConsoleActive())Context|=512;
	// Do not use pawn identity or a brief null pawn here: online equipment refits
	// replace the actor too, but must preserve genuine held movement/zoom.
	if(!bPilotInputContextSet){bPilotInputContextSet=true;PilotInputContext=Context;if(Context)ResetPilotInput();return;}
	const uint16 Changed=PilotInputContext^Context;
	if(Changed)
	{
		// Opening a shop retains the following quick item tap; all other handovers cancel typeahead.
		if((Changed & ~uint16(4)) || !(Context & 4))ShopInputQueue.Reset();
		PilotInputContext=Context;ResetPilotInput((Changed & ~Paused)!=0);
	}
}

void ARobotPlayerController::FlushPressedKeys()
{
	ShopInputQueue.Reset();
	if(bRebindingPartLock){bRebindingPartLock=false;PartLockBindMessage=TEXT("Binding cancelled.");}
	Super::FlushPressedKeys();
	// Unreal calls this when the viewport loses focus. Ignore repeats until a
	// real key-down, even if a release was swallowed outside the game.
	ResetPilotInput();
}

void ARobotPlayerController::ClientResetPilotInput_Implementation()
{
	FlushPressedKeys();
	RefreshPilotInputContext();
}

void ARobotPlayerController::OpenSettings()
{
	if (bSettingsOpen) return;
	bSettingsOpen = true;
	bAimSettingsOpen=false;bRebindingPartLock=false;PartLockBindMessage.Reset();
	bHitsDevOpen=false;
	FRobotAimZoom::Reset(*this);
	ARobotDuelGameMode* G = GM();
	// freeze your own fight while you change things (AI vs AI keeps running so you can see the effect)
	bPausedForSettings = false;
	if (G && !FRobotNet::IsOnline(this) && G->State != ERobotMatchState::Menu && G->State != ERobotMatchState::Over && !G->IsWatchMode() && !G->IsSimulationPaused())
	{
		G->ToggleSimulationPause();
		bPausedForSettings = true;
	}
	if (ARobotPawn* P = Cast<ARobotPawn>(GetPawn())) P->Input = FRobotInput();
	RefreshPilotInputContext();
}

void ARobotPlayerController::CloseSettings()
{
	if (!bSettingsOpen) return;
	bSettingsOpen = false;
	bAimSettingsOpen=false;bRebindingPartLock=false;
	bHitsDevOpen=false;
	LeaveAsk.Reset();
	if (ARobotDuelGameMode* G = GM()) if (bPausedForSettings && G->IsSimulationPaused()) G->ToggleSimulationPause();
	bPausedForSettings = false;
	RefreshPilotInputContext(); // every fire channel must be re-pressed after closing the screen
}

bool ARobotPlayerController::MatchInProgress() const
{
	const ARobotDuelGameMode* G = GM();
	return G && FRobotLeaveAsk::Asks(G->State);
}

void ARobotPlayerController::AskLeaveMatch(bool bFromFight)
{
	// issue #168: no way out of a match in progress without a confirmation; a finished match is simply left
	if (!MatchInProgress()) { LeaveMatch(); return; }
	if (LeaveAsk.Open(bSettingsOpen, bFromFight)) OpenSettings(); // pauses an offline fight while the question is up
	bAimSettingsOpen=false;bRebindingPartLock=false;bHitsDevOpen=false;PartLockBindMessage.Reset();
}

void ARobotPlayerController::StayInMatch()
{
	if (LeaveAsk.Stay()) CloseSettings();
}

void ARobotPlayerController::LeaveMatch()
{
	CloseSettings(); // drops the question too
	// an online client's game mode only presents the host's match: leaving is leaving the online game, and its robot
	// passes to the AI
	if (FRobotNet::IsClient(this)) { if (URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(this)) On->Leave(this); return; }
	if (ARobotDuelGameMode* G = GM()) G->EnterMenu();
}

void ARobotPlayerController::BeginAimKeyBinding(int32 Binding)
{
	if(!bSettingsOpen || Binding<0 || Binding>=int32(ERobotAimBinding::Count))return;
	bAimSettingsOpen=true;PartLockRebindAction=Binding;AimSettingsRow=Binding+1;
	bRebindingPartLock=true;
	PartLockBindMessage=FRobotVideo::IsOptionalBinding(ERobotAimBinding(Binding)) ? TEXT("Press a key. Backspace leaves it unassigned, Escape cancels.") : TEXT("Press a key... Esc cancels");
	ResetPilotInput();
}

void ARobotPlayerController::TickSettings(ARobotDuelGameMode* G)
{
	SetUIMode(true);
	if (ARobotPawn* P = Cast<ARobotPawn>(GetPawn())) P->Input = FRobotInput();
	if(bRebindingPartLock)return;
	if (const FHudButton* B = ClickedButton()) { const FHudButton Copy = *B; DoButton(G, Copy); return; }
	if (LeaveAsk.bOpen)
	{
		// issue #168: Enter leaves, Esc or Backspace stays; a match that ended meanwhile takes the question away
		if (!MatchInProgress()) StayInMatch();
		else if (WasInputKeyJustPressed(EKeys::Enter)) LeaveMatch();
		else if (WasInputKeyJustPressed(EKeys::Escape) || WasInputKeyJustPressed(EKeys::BackSpace)) StayInMatch();
		return;
	}
	// hidden hit-feedback tuning (RobotHitCallouts.h): Ctrl+Shift+H on the settings screen
	if(WasInputKeyJustPressed(EKeys::H) && (IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl))
		&& (IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift)))
	{
		bHitsDevOpen=!bHitsDevOpen;bAimSettingsOpen=false;PartLockBindMessage.Reset();
		return;
	}
	if(bHitsDevOpen)
	{
		const int32 N=FRobotDevSettings::RowCount();
		HitsDevRow=FMath::Clamp(HitsDevRow,0,N-1);
		if(WasInputKeyJustPressed(EKeys::Up) || WasInputKeyJustPressed(EKeys::W))HitsDevRow=(HitsDevRow+N-1)%N;
		if(WasInputKeyJustPressed(EKeys::Down) || WasInputKeyJustPressed(EKeys::S))HitsDevRow=(HitsDevRow+1)%N;
		const int32 Dir=(WasInputKeyJustPressed(EKeys::Right) || WasInputKeyJustPressed(EKeys::D)?1:0)-(WasInputKeyJustPressed(EKeys::Left) || WasInputKeyJustPressed(EKeys::A)?1:0);
		if(Dir)FRobotDevSettings::Step(GetWorld(),HitsDevRow,Dir);
		if(WasInputKeyJustPressed(EKeys::Escape) || WasInputKeyJustPressed(EKeys::BackSpace))bHitsDevOpen=false;
		else if(WasInputKeyJustPressed(EKeys::O))CloseSettings();
		return;
	}
	if(bAimSettingsOpen)
	{
		const int32 N=FRobotVideo::AimRowCount();
		AimSettingsRow=FMath::Clamp(AimSettingsRow,0,N-1);
		const int32 PreviousRow=AimSettingsRow;
		if(WasInputKeyJustPressed(EKeys::Up) || WasInputKeyJustPressed(EKeys::W))AimSettingsRow=(AimSettingsRow+N-1)%N;
		if(WasInputKeyJustPressed(EKeys::Down) || WasInputKeyJustPressed(EKeys::S))AimSettingsRow=(AimSettingsRow+1)%N;
		if(AimSettingsRow!=PreviousRow)PartLockBindMessage.Reset();
		const int32 Dir=(WasInputKeyJustPressed(EKeys::Right)?1:0)-(WasInputKeyJustPressed(EKeys::Left)?1:0);
		const ERobotVideoRow Setting=FRobotVideo::AimRowSetting(AimSettingsRow);
		ERobotAimBinding Binding=ERobotAimBinding::Activate;
		const bool KeyRow=FRobotVideo::AimRowBinding(AimSettingsRow,Binding);
		if(Dir && !KeyRow && Setting!=ERobotVideoRow::Count)FRobotVideo::Step(GetWorld(),Setting,Dir);
		if(WasInputKeyJustPressed(EKeys::Enter))
		{
			if(KeyRow)BeginAimKeyBinding(int32(Binding));
			else if(Setting!=ERobotVideoRow::Count)FRobotVideo::Step(GetWorld(),Setting,1);
		}
		if(WasInputKeyJustPressed(EKeys::Escape) || WasInputKeyJustPressed(EKeys::BackSpace)){bAimSettingsOpen=false;PartLockBindMessage.Reset();}
		else if(WasInputKeyJustPressed(EKeys::O))CloseSettings();
		return;
	}
	const int32 N = FRobotVideo::MainRowCount();
	SettingsRow=FMath::Clamp(SettingsRow,0,N-1);
	if (WasInputKeyJustPressed(EKeys::Up) || WasInputKeyJustPressed(EKeys::W)) SettingsRow = (SettingsRow + N - 1) % N;
	if (WasInputKeyJustPressed(EKeys::Down) || WasInputKeyJustPressed(EKeys::S)) SettingsRow = (SettingsRow + 1) % N;
	const int32 Dir = (WasInputKeyJustPressed(EKeys::Right) || WasInputKeyJustPressed(EKeys::D) ? 1 : 0) - (WasInputKeyJustPressed(EKeys::Left) || WasInputKeyJustPressed(EKeys::A) ? 1 : 0);
	if (Dir != 0) FRobotVideo::Step(GetWorld(), ERobotVideoRow(SettingsRow), Dir);
	if(WasInputKeyJustPressed(EKeys::Enter) && SettingsRow==int32(ERobotVideoRow::PartLock)){bAimSettingsOpen=true;AimSettingsRow=0;PartLockBindMessage.Reset();return;}
	if (WasInputKeyJustPressed(EKeys::Escape) || WasInputKeyJustPressed(EKeys::O) || WasInputKeyJustPressed(EKeys::Enter)) CloseSettings();
}

void ARobotPlayerController::RdSettings() { OpenSettings(); }

ARobotDuelGameMode* ARobotPlayerController::GM() const
{
	return ARobotDuelGameMode::View(this);
}

ARobotPawn* ARobotPlayerController::TargetedEnemy() const
{
	const auto* Pilot=Cast<ARobotPawn>(GetPawn());
	auto* Target=CrosshairRobot.Get();
	return Pilot && !Pilot->IsOut() && IsValid(Target) && !Target->IsActorBeingDestroyed() && !Target->IsOut() && Target->Team!=Pilot->Team ? Target : nullptr;
}

void ARobotPlayerController::SetUIMode(bool bUI)
{
	if (bUIModeSet && bUI == bUIMode) return;
	bUIModeSet = true;
	bUIMode = bUI;
	if (bUI)
	{
		FInputModeGameAndUI M;
		M.SetHideCursorDuringCapture(false);
		M.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
		SetInputMode(M);
		bShowMouseCursor = true;
	}
	else
	{
		SetInputMode(FInputModeGameOnly());
		bShowMouseCursor = false;
	}
}

const FHudButton* ARobotPlayerController::ClickedButton()
{
	ARobotDuelHUD* Hud = Cast<ARobotDuelHUD>(GetHUD());
	MousePos=FVector2D(-1.,-1.);
	if (!Hud || !Hud->CanvasMousePosition(MousePos) || !WasInputKeyJustPressed(EKeys::LeftMouseButton)) return nullptr;
	return Hud->ButtonAt(MousePos);
}

void ARobotPlayerController::DoButton(ARobotDuelGameMode* G, const FHudButton& B)
{
	if (!B.bEnabled) return;
	if (DoNetButton(B)) return;
	if (!G && B.Action != TEXT("settings") && !B.Action.ToString().StartsWith(TEXT("v"))) return; // online client: the host runs the match
	if (B.Action.ToString().StartsWith(TEXT("menu_"))) { if (ARobotDuelHUD* H = Cast<ARobotDuelHUD>(GetHUD())) H->MenuAction(B.Action, B.Arg); return; }
	if (B.Action == TEXT("weaponlab")) { ARobotWeaponRange::Open(GetWorld()); return; }
	if (B.Action == TEXT("corearmordemo"))
	{
		RobotCoreDemo::Open(GetWorld(),{TEXT("gauss"),TEXT("dynamic")});
		return;
	}
	if (B.Action == TEXT("corearmor"))
	{
		if (auto* Variable=IConsoleManager::Get().FindConsoleVariable(TEXT("rd.CoreDynamicArmor")))
		{
			Variable->Set(Variable->GetInt()==0?1:0,ECVF_SetByConsole);
			UE_LOG(LogTemp,Display,TEXT("CORE_ARMOR_UI enabled=%d; existing panel damage retained"),Variable->GetInt());
		}
		return;
	}
	if (B.Action == TEXT("settings")) { OpenSettings(); return; }
	if(B.Action==TEXT("vaim_open")){bAimSettingsOpen=true;AimSettingsRow=0;PartLockBindMessage.Reset();return;}
	if(B.Action==TEXT("vaim_close")){bAimSettingsOpen=false;bRebindingPartLock=false;PartLockBindMessage.Reset();return;}
	if(B.Action==TEXT("vbind_partlock")){BeginAimKeyBinding(B.Arg);return;}
	if(B.Action==TEXT("vhits_set") && B.Arg>=0 && B.Arg/2<FRobotDevSettings::RowCount())
	{
		HitsDevRow=B.Arg/2;FRobotDevSettings::Step(GetWorld(),HitsDevRow,(B.Arg%2)?1:-1);return;
	}
	if(B.Action==TEXT("vhits_preview")){if(auto* H=Cast<ARobotDuelHUD>(GetHUD()))H->HitsPreview(B.Arg);return;}
	if(B.Action==TEXT("vhits_defaults")){FRobotDevSettings::ResetAll(GetWorld());return;}
	if(B.Action==TEXT("vhits_close")){bHitsDevOpen=false;return;}
	if (B.Action == TEXT("vset"))
	{
		SettingsRow=B.Arg/2;
		if(bAimSettingsOpen){AimSettingsRow=FMath::Max(0,FRobotVideo::AimRowOf(ERobotVideoRow(SettingsRow)));PartLockBindMessage.Reset();}
		FRobotVideo::Step(GetWorld(),ERobotVideoRow(SettingsRow),(B.Arg%2)?1:-1);return;
	}
	if (B.Action == TEXT("vclose")) { CloseSettings(); return; }
	if (B.Action == TEXT("vdefaults")) { FRobotVideo::ResetDefaults(GetWorld()); return; }
	if (B.Action == TEXT("vmenu")) { AskLeaveMatch(false); return; } // issue #168: a match in progress asks first
	if (B.Action == TEXT("vleave")) { if (B.Arg) LeaveMatch(); else StayInMatch(); return; }
	if (B.Action == TEXT("perk")) { if (G) G->PickPerk(B.Arg); return; }
	if (B.Action == TEXT("pause")) { G->ToggleSimulationPause(); return; }
	if (B.Action == TEXT("speed")) { if (ARobotDuelGameMode::SimulationSpeeds().IsValidIndex(B.Arg)) G->SetSimulationSpeed(ARobotDuelGameMode::SimulationSpeeds()[B.Arg]); return; }
	if (B.Action == TEXT("camera")) { G->SetWatchCam(ERobotWatchCam(B.Arg)); return; }
	if (B.Action == TEXT("watchcabin")) { G->ToggleWatchCockpit(); return; }
	if (B.Action == TEXT("robotcamera")) { G->CycleInspectionRobot(B.Arg); return; }
	if (B.Action == TEXT("inspect")) { bInspectResults = !bInspectResults; return; }
	if (B.Action == TEXT("controls")) { RdControls(); return; }
	if (B.Action == TEXT("mode")) { G->MenuFocus = ERobotMenuRow::Mode; G->SetMode(ERobotMatchMode(B.Arg)); }
	else if (B.Action == TEXT("map")) { G->MenuFocus = ERobotMenuRow::Map; G->SetMapChoice(B.Arg); }
	else if (B.Action == TEXT("step")) { G->MenuFocus = B.Row; G->MenuStep(B.Row, B.Arg); }
	else if (B.Action == TEXT("start") || B.Action == TEXT("rematch")) G->StartMatch();
	else if (B.Action == TEXT("rematchrobot")) G->StepRematchRobot(B.Arg == 1 ? 1 : -1); // issue #82: another robot for the rematch
	else if (B.Action == TEXT("menu")) AskLeaveMatch(false);
	else if (B.Action == TEXT("quit")) { if (URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(this)) On->HostClosing(); ConsoleCommand(TEXT("quit")); }
	else if (B.Action == TEXT("closeshop")) { if (G->War) G->War->CloseShop(); }
	else if(B.Action.ToString().StartsWith(TEXT("shop_"))){if(auto* H=Cast<ARobotDuelHUD>(GetHUD()))H->ShopAction(B.Action,B.Arg);}
	else if (B.Action == TEXT("buy") && G->War && G->War->ShopItems.IsValidIndex(B.Arg))
	{
		ARobotWar* W = G->War;
		const FWarItem It = W->ShopItems[B.Arg];
		const FString Name = W->ItemName(It, W->LocalEconomyIndex());
		const FWarQuote Q = W->Buy(W->LocalEconomyIndex(), It);
		if (Q.bOk)
			if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
				C->Log(FString::Printf(TEXT("Bought: %s (%d credits)"), *Name, Q.Cost), FLinearColor(1.f, 0.88f, 0.54f));
	}
	else if (B.Action == TEXT("hire") && G->War) ServerHire(B.Arg);
}

void ARobotPlayerController::TickMenu(ARobotDuelGameMode* G)
{
	SetUIMode(true);
	if (const FHudButton* B = ClickedButton()) { bTypingAddress = false; const FHudButton Copy = *B; DoButton(G, Copy); return; }
	if (bTypingAddress) { TickAddressBox(); return; }

	// keyboard: each menu page has its own navigation (RobotMenuHUD.cpp)
	if (ARobotDuelHUD* H = Cast<ARobotDuelHUD>(GetHUD())) H->MenuKeys(this, G);
}

void ARobotPlayerController::TickResults(ARobotDuelGameMode* G)
{
	SetUIMode(true);
	if (const FHudButton* B = ClickedButton()) { const FHudButton Copy = *B; DoButton(G, Copy); return; }
	if (WasInputKeyJustPressed(EKeys::Enter)) { G->StartMatch(); return; }
	// the match is over: no question. Tab does not leave (issue #168), so a late press meant for the live table cannot
	if (WasInputKeyJustPressed(EKeys::M) || WasInputKeyJustPressed(EKeys::Escape)) { G->EnterMenu(); return; }
	// issue #82: Left/Right pick another robot for the rematch while the results are on screen (not while inspecting)
	if (!bInspectResults)
	{
		const int32 Dir = (WasInputKeyJustPressed(EKeys::Right) ? 1 : 0) - (WasInputKeyJustPressed(EKeys::Left) ? 1 : 0);
		if (Dir != 0) G->StepRematchRobot(Dir);
	}
}

void ARobotPlayerController::TickWatch(ARobotDuelGameMode* G, float Dt)
{
	if (WasInputKeyJustPressed(EKeys::One)) G->SetWatchCam(ERobotWatchCam::FollowBlue);
	if (WasInputKeyJustPressed(EKeys::Two)) G->SetWatchCam(ERobotWatchCam::FollowRed);
	if (WasInputKeyJustPressed(EKeys::Three)) G->SetWatchCam(ERobotWatchCam::Overview);
	if (WasInputKeyJustPressed(EKeys::Four)) G->SetWatchCam(ERobotWatchCam::Free);
	if (WasInputKeyJustPressed(EKeys::C)) G->SetWatchCam(ERobotWatchCam((int32(G->WatchCam) + 1) % 4));
	if (WasInputKeyJustPressed(EKeys::Five)) G->ToggleWatchCockpit(); // into the cabin of the robot followed, and out again
	if (WasInputKeyJustPressed(EKeys::N)) G->CycleInspectionRobot(1);
	if (WasInputKeyJustPressed(EKeys::V)) G->CycleInspectionRobot(-1);
	float Mx = 0.f, My = 0.f;
	GetInputMouseDelta(Mx, My);
	const float ZoomLook=FRobotAimZoom::MouseScale(*this);
	if (FRobotCockpit::Watching(*this))
	{
		// in a robot's cabin the right mouse button (or the wheel button) turns the spectator's head, as C does for a
		// pilot; let go and it swings back to where the robot aims
		const float Look = MouseSensitivity * 10.f * FRobotVideo::Get().MouseSens * ZoomLook;
		FRobotCockpit::LookAround(*this, IsPilotKeyDown(EKeys::RightMouseButton) || IsPilotKeyDown(EKeys::MiddleMouseButton), Mx * Look, My * Look);
		return;
	}
	if (G->WatchCam == ERobotWatchCam::Free)
	{
		if (ACameraActor* Camera = G->FreeInspectionCamera())
		{
			FRotator Rotation = Camera->GetActorRotation();
			if (IsPilotKeyDown(EKeys::RightMouseButton))
			{
				Rotation.Yaw += Mx * MouseSensitivity * 6.f * ZoomLook;
				Rotation.Pitch = FMath::Clamp(Rotation.Pitch + My * MouseSensitivity * 6.f * ZoomLook, -89.f, 89.f);
				Camera->SetActorRotation(Rotation);
			}
			if (!FRobotAimZoom::Active(*this) && WasInputKeyJustPressed(EKeys::MouseScrollUp)) FreeCameraSpeed = FMath::Min(10000.f, FreeCameraSpeed * 1.25f);
			if (!FRobotAimZoom::Active(*this) && WasInputKeyJustPressed(EKeys::MouseScrollDown)) FreeCameraSpeed = FMath::Max(100.f, FreeCameraSpeed / 1.25f);
			auto K = [this](const FKey& Key) { return IsPilotKeyDown(Key) ? 1.f : 0.f; };
			const FVector Move = Camera->GetActorForwardVector() * (K(EKeys::W) - K(EKeys::S)) + Camera->GetActorRightVector() * (K(EKeys::D) - K(EKeys::A)) + FVector::UpVector * (K(EKeys::E) - K(EKeys::Q));
			Camera->AddActorWorldOffset(Move.GetClampedToMaxSize(1.f) * FreeCameraSpeed * ((IsPilotKeyDown(EKeys::LeftControl) || IsPilotKeyDown(EKeys::RightControl)) ? 3.f : 1.f) * Dt);
		}
		return;
	}
	if (IsPilotKeyDown(EKeys::RightMouseButton)) G->WatchYaw += Mx * MouseSensitivity * 6.f * ZoomLook;
	if (!FRobotAimZoom::Active(*this) && WasInputKeyJustPressed(EKeys::MouseScrollUp)) G->WatchZoom = FMath::Max(0.5f, G->WatchZoom * 0.9f);
	if (!FRobotAimZoom::Active(*this) && WasInputKeyJustPressed(EKeys::MouseScrollDown)) G->WatchZoom = FMath::Min(2.2f, G->WatchZoom * 1.1f);
}

void ARobotPlayerController::PlayerTick(float Dt)
{
	Super::PlayerTick(Dt);
	if(!IsLocalController())return;
	// a garage robot wears its own look (RobotGarage.h); the lobby confirms a pick a moment after it is made, so the
	// look is sent again once the seat has the robot's preset
	if (GetNetMode() == NM_Client)
		if (const FString Robot = FRobotGarage::LocalRobot(this); Robot != LookRobot) { LookRobot = Robot; ++FRobotCosmetics::Revision; }
	// a client tells the host what it wears: once after joining, and again only if it changes
	if (SentCosmetics != FRobotCosmetics::Revision && GetNetMode() == NM_Client)
	{
		SentCosmetics = FRobotCosmetics::Revision;
		TArray<FString> Slots, Items;
		for (const TPair<FString, FString>& Worn : FRobotCosmetics::LocalWorn(this)) { Slots.Add(Worn.Key); Items.Add(Worn.Value); }
		ServerSetCosmetics(Slots, Items);
	}
	// and the name and marks of its garage robot, when a match has added to them
	if (GetNetMode() == NM_Client && SentGarage != FRobotGarage::Revision)
		if (const ARobotNetGameState* GS = ARobotNetGameState::Get(this))
			if (const int32 Mine = GS->SlotOf(PlayerState); GS->Slots.IsValidIndex(Mine))
			{
				SentGarage = FRobotGarage::Revision; // told once a seat exists, so a change made before that is not lost
				FString Robot;
				int32 Marks = 0;
				if (FRobotGarage::LocalPlate(this, Robot, Marks)) ServerPickRobot(GS->Slots[Mine].Preset, Robot, uint8(FMath::Clamp(Marks, 0, 255)));
			}
	// and its pilot rank, for the lobby: once after joining, and again when a match raises it
	if (GetNetMode() == NM_Client)
		if (const int32 Rank = PilotRank(); Rank != SentRank) { SentRank = Rank; ServerSetPilotRank(Rank); }
	// and, while it watches, which robot it follows: the host then sends the fight round that robot
	if (GetNetMode() == NM_Client)
	{
		const ARobotDuelGameMode* View = GM();
		const bool bWatching = View && (View->State == ERobotMatchState::Countdown || View->State == ERobotMatchState::Fight) && (View->IsWatchMode() || View->IsPlayerSpectating());
		ARobotPawn* Follow = bWatching ? View->ViewedRobot() : nullptr;
		if (!bSentWatched || Follow != NetWatched.Get()) { bSentWatched = true; NetWatched = Follow; ServerWatchRobot(Follow); }
	}
	RefreshPilotInputContext();
	ON_SCOPE_EXIT { RefreshPilotInputContext(); }; // actions can change context during this frame
	// Include every early-return path: menu, inspection, focus/UI handover and
	// death cannot keep following a target or accumulate imaginary lock time.
	bool bPartLockUpdated=false;
	ON_SCOPE_EXIT
	{
		if(!bPartLockUpdated)FRobotPartLock::Reset(*this,TEXT("pilot_inactive"));
		const auto* Mode=GM();
		const bool InMatch=Mode && (Mode->State==ERobotMatchState::Countdown || Mode->State==ERobotMatchState::Fight);
		if(!bPartLockMatchActive && InMatch)FRobotPartLockTelemetry::Clear(*this);
		const auto& Lock=PartLock;
		if(IsLocalController())FRobotPartLockTelemetry::Observe(*this,Dt,Lock.Target.Get(),Lock.Key,Lock.bVisible);
		if(bPartLockMatchActive && !InMatch)FRobotPartLockTelemetry::Report(*this,TEXT("match_end"));
		bPartLockMatchActive=InMatch;
	};
	FRobotAimZoom::Update(*this,float(FApp::GetDeltaTime()));
	FRobotCockpit::Update(*this);
	if (auto* Lab = ARobotWeaponRange::Find(this)) { SetUIMode(true); Lab->HandleInput(this, float(FApp::GetDeltaTime())); return; }
	ARobotDuelGameMode* G = GM();
	if(const auto* Viewport=GetWorld()?GetWorld()->GetGameViewport():nullptr)
		if(Viewport->ViewportConsole && Viewport->ViewportConsole->ConsoleActive())
		{
			if(auto* Pilot=Cast<ARobotPawn>(GetPawn()))Pilot->Input=FRobotInput();
			return;
		}
	// issue #168: Tab held during a match shows every pilot's place so far. The shop and the settings come first: the
	// press that closes the shop does not also open the table, which waits for a fresh press.
	if (bSettingsOpen || (G && G->War && G->War->bShopOpen) || !IsInputKeyDown(EKeys::Tab) || !MatchInProgress()) bLiveTable = false;
	else if (WasInputKeyJustPressed(EKeys::Tab)) bLiveTable = true;
	if (bSettingsOpen) { TickSettings(G); return; }
	if (FRobotNet::IsClient(this) && (!G || G->State==ERobotMatchState::Menu || G->State==ERobotMatchState::Over) && TickClient(Dt)) return;
	// O anywhere, or Esc during a match (Esc still closes the shop first), opens the settings
	const bool bShopUp = G && G->War && G->War->bShopOpen;
	if (WasInputKeyJustPressed(EKeys::O) || (G && !bShopUp && WasInputKeyJustPressed(EKeys::Escape) && (G->State == ERobotMatchState::Countdown || G->State == ERobotMatchState::Fight)))
	{
		OpenSettings();
		return;
	}
	if (G && G->State == ERobotMatchState::Menu) { TickMenu(G); return; }
	if (G)
	{
		if (WasInputKeyJustPressed(EKeys::H)) RdControls();
		if (!bShopUp)
		{
			if (WasInputKeyJustPressed(EKeys::P)) G->ToggleSimulationPause();
			if (WasInputKeyJustPressed(EKeys::LeftBracket)) G->StepSimulationSpeed(-1);
			if (WasInputKeyJustPressed(EKeys::RightBracket)) G->StepSimulationSpeed(1);
			if (WasInputKeyJustPressed(EKeys::Backslash)) G->SetSimulationSpeed(1.f);
		}
		if (G->State == ERobotMatchState::Over)
		{
			if (WasInputKeyJustPressed(EKeys::I)) bInspectResults = !bInspectResults;
			TickWatch(G, FMath::Clamp(float(FApp::GetDeltaTime()), 0.f, 0.1f));
			TickResults(G); return;
		}
	}
	ARobotWar* War = G ? G->War.Get() : nullptr;
	auto* ShopHud=Cast<ARobotDuelHUD>(GetHUD());
	const bool Opening=War && War->OpeningPurchasePhase();
	const bool OpeningEnded=bOpeningShopWasActive && !Opening && War && OpeningShopSeen.Get()==War;
	bOpeningShopWasActive=Opening;
	if(OpeningEnded)
	{
		ShopInputQueue.Reset();War->CloseShop();ResetPilotInput();SetUIMode(false);return;
	}
	auto HandleOpenShop=[&]()
	{
		if(!War || !War->bShopOpen)return false;
		SetUIMode(true);
		if(auto* Pilot=Cast<ARobotPawn>(GetPawn()))Pilot->Input=FRobotInput();
		if(FreshShopKey(*this,FRobotVideo::BindingKey(ERobotAimBinding::Shop)) || FreshShopKey(*this,EKeys::Tab)){ShopInputQueue.Reset();War->CloseShop();return true;}
		if(FreshShopKey(*this,EKeys::Escape))
		{
			ShopInputQueue.Reset();
			if(War->bHangar || !ShopHud || !ShopHud->ShopBack())War->CloseShop();
			return true;
		}
		if(!War->bHangar && ShopHud)
		{
			if(const FHudButton* Button=ClickedButton()){ShopInputQueue.Reset();const FHudButton Copy=*Button;DoButton(G,Copy);return true;}
			const int32 Input=TakeShopInput(ShopHud->ShopKeyboardReady());
			if(Input==ShopBackInput){ShopHud->ShopBack();return true;}
			if(Input==ShopConfirmInput){ShopHud->ShopConfirm();return true;}
			if(Input==ShopPreviousPageInput || Input==ShopNextPageInput){ShopHud->ShopKeyboardPage(Input==ShopPreviousPageInput?-1:1);return true;}
			if(Input>=0 && Input<=9){ShopHud->ShopNumber(Input);return true;}
		}
		if(const FHudButton* Button=ClickedButton()){const FHudButton Copy=*Button;DoButton(G,Copy);}
		return true;
	};
	// The visible shop owns its digits; an obscured War perk popup cannot also consume them.
	if(HandleOpenShop())return;
	// perk cards: 1 / 2 / 3 or a click. The battle-start pick holds the countdown and shows the cursor;
	// a war perk round keeps the fight going (keys, or Alt + click)
	if (G && G->Perk.bOpen && !G->IsSimulationPaused())
	{
		const FKey Keys[3] = { EKeys::One, EKeys::Two, EKeys::Three };
		for (int32 j = 0; j < 3; ++j) if (FreshShopKey(*this,Keys[j]) || FreshShopKey(*this,ShopPadDigits[j+1]))
		{
			G->PickPerk(j);
			if(auto* Pilot=Cast<ARobotPawn>(GetPawn()))Pilot->Input=FRobotInput();
			return; // the same press cannot open a category even if PickPerk closes the popup
		}
		if (!G->Perk.bWar)
		{
			SetUIMode(true);
			if (ARobotPawn* P = Cast<ARobotPawn>(GetPawn())) P->Input = FRobotInput();
			if (const FHudButton* B = ClickedButton()) { const FHudButton Copy = *B; DoButton(G, Copy); }
			return;
		}
	}
	// Salvage war: B opens the shop (inside a blue dome) or the hangar (at your base, or while you wait to respawn)
	if (War && !War->bWatch && Opening && OpeningShopSeen.Get()!=War
		&& War->CanUseArmory(Cast<ARobotPawn>(GetPawn())))
	{
		OpeningShopSeen=War;
		if (!War->bShopOpen) War->ToggleShop();
		if(ShopHud)ShopHud->ShopBack();
	}
	if (War && !War->bWatch && FreshShopKey(*this,FRobotVideo::BindingKey(ERobotAimBinding::Shop)))
	{
		const FString Hint = War->ToggleShop();
		if(War->bShopOpen && !War->bHangar && ShopHud)ShopHud->ShopBack();
		if(War->bShopOpen)
		{
			SetUIMode(true);
			if(auto* Pilot=Cast<ARobotPawn>(GetPawn()))Pilot->Input=FRobotInput();
			return; // the opening B press cannot also close the shop or hangar
		}
		if (!Hint.IsEmpty())
			if (ARobotPawn* P = Cast<ARobotPawn>(GetPawn()))
				if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this)) C->Float(P->TorsoPos() + FVector(0, 0, 260.f), Hint, FLinearColor(0.75f, 0.94f, 1.f), 1.f);
	}
	if(HandleOpenShop())return;
	const int32 Category=TakeShopInput();
	if(War && ShopHud && Category>=1 && Category<=9 && !War->bWatch && !War->bOver
		&& !G->IsWatchMode() && !G->IsPlayerSpectating() && !G->IsSimulationPaused() && !G->Perk.bOpen
		&& (G->State==ERobotMatchState::Fight || War->OpeningPurchasePhase())
		&& War->CanUseArmory(Cast<ARobotPawn>(GetPawn())))
	{
		War->bShopOpen=true;War->bHangar=false;
		ShopHud->OpenShopCategory(Category);
		SetUIMode(true);
		if(auto* Pilot=Cast<ARobotPawn>(GetPawn()))Pilot->Input=FRobotInput();
		return; // opening digit is never also an item purchase
	}
	const bool bInspection = G && (G->IsWatchMode() || G->IsPlayerSpectating() || G->IsSimulationPaused());
	const bool bCursor = bInspection || IsInputKeyDown(EKeys::LeftAlt);
	SetUIMode(bCursor);
	if (bCursor)
		if (const FHudButton* B = ClickedButton())
		{
			const FHudButton Copy = *B; DoButton(G, Copy);
			PilotKeysNeedPress.Add(EKeys::LeftMouseButton);
			if (ARobotPawn* Pilot = Cast<ARobotPawn>(GetPawn())) Pilot->Input = FRobotInput();
			return;
		}
	if (G && WasInputKeyJustPressed(EKeys::M)) { AskLeaveMatch(true); return; } // issue #168: leaving asks first; Tab shows the table
	if (bInspection)
	{
		if (ARobotPawn* Pilot = Cast<ARobotPawn>(GetPawn())) Pilot->Input = FRobotInput();
		TickWatch(G, FMath::Clamp(float(FApp::GetDeltaTime()), 0.f, 0.1f)); return;
	}
	if (bCursor) { if (ARobotPawn* Pilot = Cast<ARobotPawn>(GetPawn())) Pilot->Input = FRobotInput(); return; }
	const auto FreshBinding=[&](ERobotAimBinding Binding){return FreshShopKey(*this,FRobotVideo::BindingKey(Binding));};
	if (FreshBinding(ERobotAimBinding::CockpitView)) FRobotCockpit::Toggle(*this);

	// mouse look: turns the camera; the torso follows the camera's aim point
	float Mx = 0.f, My = 0.f;
	GetInputMouseDelta(Mx, My);
	const float ZoomLook=FRobotAimZoom::MouseScale(*this);
	const bool LookingAround=IsPilotKeyDown(FRobotVideo::BindingKey(ERobotAimBinding::FreeLook)) || IsPilotKeyDown(EKeys::MiddleMouseButton);
	// The engine multiplies mouse axes by the camera field of view, so the same hand movement
	// reports less travel while zoomed. Gestures undo that and depend on the hand alone; the
	// camera look below keeps the engine's value.
	const auto* InputRules=GetDefault<UInputSettings>();
	const float GestureScale=FRobotPartLock::GestureInputScale(InputRules && InputRules->bEnableFOVScaling,
		PlayerCameraManager?PlayerCameraManager->GetFOVAngle():70.f);
	const FVector2D MouseGesture(Mx*GestureScale,-My*GestureScale);
	const float RealInputDt=float(FApp::GetDeltaTime());
	// The stick supplies the same directional gesture; a dead zone avoids drift. It is passed
	// separately because only a mouse movement can flick or sweep the lock away.
	const FVector2D Stick(GetInputAnalogKeyState(EKeys::Gamepad_RightX),-GetInputAnalogKeyState(EKeys::Gamepad_RightY));
	FVector2D StickGesture=FVector2D::ZeroVector;
	if(Stick.SizeSquared()>.25f*.25f)StickGesture=Stick.GetSafeNormal()*((Stick.Size()-.25f)/.75f)*240.f*FMath::Clamp(RealInputDt,0.f,.25f);
	const bool LockHeld=IsPilotKeyDown(FRobotVideo::PartLockKey()) || IsPilotKeyDown(EKeys::Gamepad_RightShoulder);
	const auto* AimViewport=GetWorld()->GetGameViewport();
	bool AimFocused=AimViewport && AimViewport->Viewport && AimViewport->Viewport->HasFocus() && AimViewport->Viewport->IsForegroundWindow();
#if !UE_BUILD_SHIPPING
	AimFocused|=bPartLockReviewInput;
#endif
	bool Locked=false;
	if(LookingAround || !AimFocused)
	{
		PilotKeysNeedPress.Add(FRobotVideo::PartLockKey());
		PilotKeysNeedPress.Add(EKeys::Gamepad_RightShoulder);
		FRobotPartLock::Reset(*this,LookingAround?TEXT("free_look"):TEXT("viewport_inactive"));
	}
	else
	{
		Locked=FRobotPartLock::Update(*this,Dt,MouseGesture,LockHeld,RealInputDt,StickGesture);
		if(!PartLock.bFlickReleasedThisUpdate && FRobotPartLock::Enabled() && (LockHeld || FRobotPartLock::AlwaysMode()))
		{
			// Drop target: aim by hand at once, from this very frame's mouse movement.
			if(FRobotVideo::BindingKey(ERobotAimBinding::Dismount).IsValid() && FreshBinding(ERobotAimBinding::Dismount))
			{if(FRobotPartLock::Dismount(*this))Locked=false;}
			else if(FreshBinding(ERobotAimBinding::LeftTarget))Locked=FRobotPartLock::CycleTarget(*this,-1) || Locked;
			else if(FreshBinding(ERobotAimBinding::RightTarget))Locked=FRobotPartLock::CycleTarget(*this,1) || Locked;
			else if(FreshBinding(ERobotAimBinding::Cockpit))Locked=FRobotPartLock::SelectPart(*this,TEXT("cockpit")) || Locked;
			else if(FreshBinding(ERobotAimBinding::Core))Locked=FRobotPartLock::SelectPart(*this,TEXT("torso")) || Locked;
			// Arms and legs go by where they are on the screen, like the mouse gestures: the left
			// key takes the one on the left whichever way the enemy is facing.
			else if(FreshBinding(ERobotAimBinding::LeftArm))Locked=FRobotPartLock::SelectSide(*this,false,-1) || Locked;
			else if(FreshBinding(ERobotAimBinding::RightArm))Locked=FRobotPartLock::SelectSide(*this,false,1) || Locked;
			else if(FreshBinding(ERobotAimBinding::LeftLeg))Locked=FRobotPartLock::SelectSide(*this,true,-1) || Locked;
			else if(FreshBinding(ERobotAimBinding::RightLeg))Locked=FRobotPartLock::SelectSide(*this,true,1) || Locked;
		}
	}
	bPartLockUpdated=true;
	FRotator R = GetControlRotation();
	const float Look = MouseSensitivity * 10.f * FRobotVideo::Get().MouseSens * ZoomLook;
	// Free look turns the pilot's head and leaves the guns where they point.
	if (!FRobotCockpit::LookAround(*this, LookingAround, Mx * Look, My * Look) && !Locked)
	{
		R.Yaw += Mx * Look;
		R.Pitch = FMath::Clamp(FRotator::NormalizeAxis(R.Pitch + My * Look), -55.f, 30.f);
	}
	R.Roll = 0.f;
	// camera shake from big hits and blasts
	if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this))
	{
		if (C->Shake > 0.01f && !FRobotCockpit::Active(*this)) // in the cabin a blast throws the pilot's head about and leaves the aim alone
		{
			R.Yaw += FMath::FRandRange(-1.f, 1.f) * C->Shake * 0.5f * ZoomLook;
			R.Pitch += FMath::FRandRange(-1.f, 1.f) * C->Shake * 0.5f * ZoomLook;
		}
		C->Shake = FMath::Max(0.f, C->Shake - Dt * 2.5f);
	}
	SetControlRotation(R);

	ARobotPawn* P = Cast<ARobotPawn>(GetPawn());
	if (!P || !PlayerCameraManager) return;

	// aim: trace from the camera through the crosshair
	const FVector CamLoc = PlayerCameraManager->GetCameraLocation();
	// with the head turned away the guns keep aiming where they pointed, not where the pilot looks
	const FVector CamDir = FRobotCockpit::Looking(*this) ? GetControlRotation().Vector() : PlayerCameraManager->GetCameraRotation().Vector();
	FHitResult Hit;
	FCollisionQueryParams Q(SCENE_QUERY_STAT(RobotAim), false);
	Q.AddIgnoredActor(P);
	if (const URobotModuleComponent* MC = URobotModuleComponent::Of(P)) for (const ARobotDrone* D : MC->Drones) if (IsValid(D)) Q.AddIgnoredActor(D); // your own drones do not catch the crosshair
	const FVector Far=CamLoc+CamDir*FRobotBallistics::SceneReachM(this,CamLoc)*RD_M;
	const float AimFrom = FRobotCockpit::Active(*this) ? 60.f : 300.f; // the cabin camera already sits at the front of the robot
	AimPoint = GetWorld()->LineTraceSingleByChannel(Hit, CamLoc + CamDir * AimFrom, Far, ECC_Visibility, Q) ? FVector(Hit.ImpactPoint) : Far;
	bAimOnEnemy = false;
	CrosshairRobot.Reset(); // Hold Alt keeps this target available while inspecting its panel.
	AimLabel.Reset();
	P->AimTarget = FRobotAimTarget();
	if(auto* Drone=Cast<ARobotDrone>(Hit.GetActor()))if(Drone->bAlive)
	{
		auto* OwnerRobot=Drone->Robot.Get();bAimOnEnemy=OwnerRobot && !OwnerRobot->IsOut() && OwnerRobot->Team!=P->Team;
		if(bAimOnEnemy)CrosshairRobot=OwnerRobot;
		AimLabel=FString::Printf(TEXT("%s  /  %.0f / %.0f HP"),*ARobotDrone::Label(Drone->Kind),Drone->Hp,Drone->MaxHp);
	}
	if (ARobotPawn* T = Cast<ARobotPawn>(Hit.GetActor()); T && !T->IsOut())
	{
		if(T->Team!=P->Team && !T->IsOut()){CrosshairRobot=T;bAimOnEnemy=true;}
		if (const FHitZoneRef* Z = T->ZoneOf(Hit.GetComponent()))
		{
			if (T->Team != P->Team) { P->AimTarget.Robot = T; P->AimTarget.Key = Z->Zone; bAimOnEnemy = true; }
			if (const FRobotPart* Part = T->Part(Z->Zone))
				AimLabel = Z->Tile != INDEX_NONE ? FString::Printf(TEXT("%s plate"), *Part->Label) : Part->Label;
		}
	}
	FRobotPartLock::ApplyAim(*this,*P);

	FRobotInput& I = P->Input;
	auto K = [this](const FKey& Key) { return IsPilotKeyDown(Key) ? 1.f : 0.f; };
	if (FRobotVideo::Get().bArcadeControls) ArcadeSteer(P, K(EKeys::W) - K(EKeys::S), K(EKeys::D) - K(EKeys::A), R.Yaw);
	else
	{
		I.Throttle = K(EKeys::W) - K(EKeys::S);
		I.Turn = K(EKeys::D) - K(EKeys::A);
		I.Strafe = K(EKeys::X) - K(EKeys::Z);
	}
	I.bHasAim = true;
	I.Aim = AimPoint;
	I.bFireL = IsPilotKeyDown(EKeys::LeftMouseButton);
	I.bFireR = IsPilotKeyDown(EKeys::RightMouseButton);
	I.bFireS = IsPilotKeyDown(EKeys::SpaceBar);
	if (FreshBinding(ERobotAimBinding::Power)) I.bSuper = true;
}

void ARobotPlayerController::ArcadeSteer(ARobotPawn* P, float Fwd, float Side, float CamYawDeg)
{
	// Arcade steering: W/A/S/D give a direction on the ground relative to the camera; the legs turn
	// toward it by themselves and walk that way. S alone backs up (the legs keep facing the camera).
	// Standing still, the legs only turn when the camera swings past the torso's twist range.
	// The robot's own turn rate, top speed and lost-leg rules still apply (UpdateMovement).
	FRobotInput& I = P->Input;
	const float Cam = FMath::DegreesToRadians(CamYawDeg);
	auto Wrap = [](float A) { return FMath::UnwindRadians(A); };
	float MobSpeed = 1.f, MobTurn = 1.f;
	P->Mobility(MobSpeed, MobTurn);
	const float Rate = FMath::Max(0.05f, P->Stats.Turn * MobTurn * P->FxTurn) * PI / 180.f; // rad/s at full Turn
	auto TurnToward = [&](float Want) { return FMath::Clamp(Wrap(Want - P->HullYaw) / (Rate * 0.12f), -1.f, 1.f); };
	const FVector2D Dir(Fwd, Side);
	I.Strafe = 0.f;
	if (Dir.IsNearlyZero())
	{
		I.Throttle = 0.f;
		const float Lim = FMath::Max(10.f, P->Stats.TwistLimit) * PI / 180.f;
		const float Off = Wrap(Cam - P->HullYaw);
		I.Turn = FMath::Abs(Off) > Lim * 0.8f ? TurnToward(Cam - FMath::Sign(Off) * Lim * 0.5f) : 0.f;
		return;
	}
	const FVector2D N = Dir.GetSafeNormal();
	const float MoveYaw = Wrap(Cam + FMath::Atan2(N.Y, N.X)); // UE yaw: +Y is to the right of +X
	const bool bReverse = Fwd < 0.f; // S, S+A, S+D: back up while facing the camera's side of things
	const float Want = bReverse ? Wrap(MoveYaw + PI) : MoveYaw;
	const float Err = Wrap(Want - P->HullYaw);
	I.Turn = TurnToward(Want);
	// drive once roughly lined up; turn on the spot when the target is far off to the side
	const float Along = FMath::Max(0.f, FMath::Cos(Err));
	I.Throttle = (bReverse ? -1.f : 1.f) * FMath::Clamp(Along * 1.25f - 0.1f, 0.f, 1.f);
	// legs that can sidestep slide toward the wanted direction while they turn (no effect on tracks)
	I.Strafe = (bReverse ? -1.f : 1.f) * FMath::Clamp(FMath::Sin(Err) * 1.5f, -1.f, 1.f);
}

namespace
{
	int32 PickPreset(const UObject* W, int32 Preset)
	{
		const int32 N = URobotDuelDataSubsystem::D(W).Presets.Num();
		return Preset >= 0 && Preset < N ? Preset : (N ? FMath::RandRange(0, N - 1) : 0);
	}
}

void ARobotPlayerController::RdPlayer(int32 Preset) { if (ARobotDuelGameMode* G = GM()) { G->PlayerPreset = Preset; G->ShownA = PickPreset(this, Preset); G->bUseCustomLoadouts = false; G->StartMatch(); } }
void ARobotPlayerController::RdEnemy(int32 Preset) { if (ARobotDuelGameMode* G = GM()) { G->EnemyPreset = Preset; G->ShownB = PickPreset(this, Preset); G->bUseCustomLoadouts = false; G->StartMatch(); } }
void ARobotPlayerController::RdDifficulty(const FString& Level) { if (ARobotDuelGameMode* G = GM()) { G->Difficulty = Level.ToLower(); G->StartMatch(); } }
void ARobotPlayerController::RdWatch() { if (ARobotDuelGameMode* G = GM()) { G->Mode = ERobotMatchMode::Watch; G->StartMatch(); } }
void ARobotPlayerController::RdDuel() { if (ARobotDuelGameMode* G = GM()) { G->Mode = ERobotMatchMode::VsAI; G->StartMatch(); } }
void ARobotPlayerController::RdTeam3v3() { if(ARobotDuelGameMode* G=GM()){if(auto* Lab=ARobotWeaponRange::Find(this))Lab->Destroy();G->SetMode(ERobotMatchMode::Team3v3);G->StartMatch();} }
void ARobotPlayerController::RdWar() { if (ARobotDuelGameMode* G = GM()) { G->bLargeMap = true; G->bCityMap = false; G->bVillageMap = false; G->bWinterMap = false; G->bDesertMap = false; G->bTropicalMap = false; G->bMarsMap = false; G->StartMatch(); } }
void ARobotPlayerController::RdCity() { if (ARobotDuelGameMode* G = GM()) { G->bLargeMap = true; G->bCityMap = true; G->bVillageMap = false; G->bWinterMap = false; G->bDesertMap = false; G->bTropicalMap = false; G->bMarsMap = false; G->StartMatch(); } }
void ARobotPlayerController::RdVillage() { if (ARobotDuelGameMode* G = GM()) { G->bLargeMap = true; G->bCityMap = false; G->bVillageMap = true; G->bWinterMap = false; G->bDesertMap = false; G->bTropicalMap = false; G->bMarsMap = false; G->StartMatch(); } }
void ARobotPlayerController::RdWinter() { if (ARobotDuelGameMode* G = GM()) { if (!G->IsOnlineHost()) G->SetMode(ERobotMatchMode::Team5v5); G->SetMapChoice(4); G->StartMatch(); } }
void ARobotPlayerController::RdArena() { if (ARobotDuelGameMode* G = GM()) { G->bLargeMap = false; G->StartMatch(); } }
void ARobotPlayerController::RdUiScale(float Scale) { if (ARobotDuelHUD* H = Cast<ARobotDuelHUD>(GetHUD())) H->UiScale = FMath::Clamp(Scale, 0.6f, 2.5f); }
void ARobotPlayerController::RdSpeed(float Multiplier) { if (auto* G = GM()) G->SetSimulationSpeed(Multiplier); }
void ARobotPlayerController::RdPause() { if (auto* G = GM()) G->ToggleSimulationPause(); }
void ARobotPlayerController::RdControls() { bInspectionControlsVisible = !bInspectionControlsVisible; }
void ARobotPlayerController::RdCamera(const FString& Mode)
{
	if (auto* G = GM())
	{
		if (Mode.Equals(TEXT("free"), ESearchCase::IgnoreCase)) G->SetWatchCam(ERobotWatchCam::Free);
		else if (Mode.Equals(TEXT("blue"), ESearchCase::IgnoreCase)) G->SetWatchCam(ERobotWatchCam::FollowBlue);
		else if (Mode.Equals(TEXT("red"), ESearchCase::IgnoreCase)) G->SetWatchCam(ERobotWatchCam::FollowRed);
		else if (Mode.Equals(TEXT("next"), ESearchCase::IgnoreCase)) G->CycleInspectionRobot(1);
		else if (Mode.Equals(TEXT("previous"), ESearchCase::IgnoreCase)) G->CycleInspectionRobot(-1);
		else if (Mode.Equals(TEXT("cabin"), ESearchCase::IgnoreCase)) { if (!G->bWatchCockpit) G->ToggleWatchCockpit(); }
		else G->SetWatchCam(ERobotWatchCam::Overview);
	}
}
void ARobotPlayerController::RdRestart() { if (ARobotDuelGameMode* G = GM()) G->StartMatch(); }
void ARobotPlayerController::RdMenu() { if (ARobotDuelGameMode* G = GM()) G->EnterMenu(); }
void ARobotPlayerController::RdPresets()
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	for (int32 i = 0; i < D.Presets.Num(); ++i)
	{
		const FPresetDef& P = D.Presets[i];
		ClientMessage(FString::Printf(TEXT("%d: %s (%s, %s)"), i, *P.Name, *D.Chassis.FindRef(P.Loadout.Chassis).Name, *D.Legs.FindRef(P.Loadout.Legs).Name));
	}
}

// ------------------------------------------------------------------ online

void ARobotPlayerController::ClientNetEvents_Implementation(const TArray<FRobotNetEvent>& Events)
{
	if (URobotNetSubsystem* Net = URobotNetSubsystem::Get(this)) Net->Replay(Events);
}

void ARobotPlayerController::ClientNetEventsReliable_Implementation(const TArray<FRobotNetEvent>& Events)
{
	if (URobotNetSubsystem* Net = URobotNetSubsystem::Get(this)) Net->Replay(Events);
}

void ARobotPlayerController::ClientNetProps_Implementation(const TArray<FRobotNetProp>& Props)
{
	if (URobotNetSubsystem* Net = URobotNetSubsystem::Get(this)) Net->ApplyProps(Props);
}

void ARobotPlayerController::ServerTakeSlot_Implementation(int32 Index)
{
	if (ARobotDuelGameMode* G = GM()) G->NetTakeSlot(PlayerState, Index);
}

void ARobotPlayerController::ServerStepPreset_Implementation(int32 Dir)
{
	if (ARobotDuelGameMode* G = GM()) G->NetStepPreset(PlayerState, FMath::Clamp(Dir, -1, 1));
}

void ARobotPlayerController::ServerPickRobot_Implementation(int32 Preset, const FString& Robot, uint8 Marks)
{
	ARobotDuelGameMode* G = GM();
	const ARobotNetGameState* GS = ARobotNetGameState::Get(this);
	if (!G || !GS || (GS->MatchState != ERobotMatchState::Menu && GS->MatchState != ERobotMatchState::Over)) return; // the lobby and the results only
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	// shown, never stored: a plain name and a bounded count. The preset is checked like any lobby pick.
	NetGarageName = Robot.Len() <= 256 ? FRobotGarage::CleanName(Robot, FRobotGarage::NameLength(D)) : FString();
	NetGarageMarks = NetGarageName.IsEmpty() ? 0 : FMath::Clamp(int32(Marks), 0, FMath::Max(0, D.Garage.MaxMarks));
	G->NetPickPreset(PlayerState, Preset);
	if (ARobotPawn* RobotPawn = Cast<ARobotPawn>(GetPawn())) RobotPawn->RefreshPilotLook();
}

FString ARobotPlayerController::PilotRobot() const
{
	if (!IsLocalController()) return NetGarageName;
	FString Name;
	int32 Marks = 0;
	FRobotGarage::LocalPlate(this, Name, Marks);
	return Name;
}

int32 ARobotPlayerController::PilotMarks() const
{
	if (!IsLocalController()) return NetGarageMarks;
	FString Name;
	int32 Marks = 0;
	return FRobotGarage::LocalPlate(this, Name, Marks) ? Marks : 0;
}

bool ARobotPlayerController::DoNetButton(const FHudButton& B)
{
	const FString A = B.Action.ToString();
	if (!A.StartsWith(TEXT("net"))) return false;
	URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(this);
	ARobotDuelGameMode* G = GM();
	if (A == TEXT("nethoststeam")) { if (On) On->Host(G, true); }
	else if (A == TEXT("nethostip")) { if (On) On->Host(G, false); }
	else if (A == TEXT("netaddress")) bTypingAddress = true;
	else if (A == TEXT("netjoin")) { if (On) On->JoinIP(this, On->JoinAddress); }
	else if (A == TEXT("netinvite")) { if (On) On->ShowInvite(); }
	else if (A == TEXT("netleave")) { if (On) On->Leave(this); }
	else if (A == TEXT("netslot")) { if (G && !FRobotNet::IsClient(this)) G->NetTakeSlot(PlayerState, B.Arg); else ServerTakeSlot(B.Arg); }
	else if (A == TEXT("netspectate")) { ServerSpectate(); } else if (A == TEXT("netpreset")) { if (G && !FRobotNet::IsClient(this)) G->NetStepPreset(PlayerState, B.Arg); else FRobotGarage::StepClient(this, B.Arg); }
	// public lobbies: the list, the host's switches and tools, and closing a notice
	else if (A == TEXT("netfind")) { if (On) On->FindLobbies(); }
	else if (A == TEXT("netjoinlobby")) { if (On) On->JoinLobby(B.Arg); }
	else if (A == TEXT("netpublic")) { if (On) On->SetPublicLobby(B.Arg != 0); }
	else if (A == TEXT("netbalance")) { if (G && G->IsOnlineHost()) G->SetBalanceTeams(B.Arg != 0); }
	else if (A == TEXT("netcockpit")) { if (G && G->IsOnlineHost()) G->SetCockpitOnly(B.Arg != 0); }
	else if (A == TEXT("netnotice")) { if (On) On->Notice.Reset(); }
	else if (A == TEXT("netkick"))
	{
		// the host only, and only on the second press within four seconds: a slip of the mouse removes nobody
		const double Now = GetWorld()->GetRealTimeSeconds();
		if (!G || !G->IsOnlineHost()) {}
		else if (RemoveAsk == B.Arg && Now - RemoveAskAt < 4.) { RemoveAsk = INDEX_NONE; G->NetRemovePlayer(B.Arg); }
		else { RemoveAsk = B.Arg; RemoveAskAt = Now; }
	}
	return true;
}

void ARobotPlayerController::TickAddressBox()
{
	URobotOnlineSubsystem* On = URobotOnlineSubsystem::Get(this);
	if (!On) { bTypingAddress = false; return; }
	FString& T = On->JoinAddress;
	static const FKey Digits[10] = { EKeys::Zero, EKeys::One, EKeys::Two, EKeys::Three, EKeys::Four, EKeys::Five, EKeys::Six, EKeys::Seven, EKeys::Eight, EKeys::Nine };
	static const FKey Pad[10] = { EKeys::NumPadZero, EKeys::NumPadOne, EKeys::NumPadTwo, EKeys::NumPadThree, EKeys::NumPadFour, EKeys::NumPadFive, EKeys::NumPadSix, EKeys::NumPadSeven, EKeys::NumPadEight, EKeys::NumPadNine };
	const bool bShift = IsInputKeyDown(EKeys::LeftShift) || IsInputKeyDown(EKeys::RightShift);
	const bool bCtrl = IsInputKeyDown(EKeys::LeftControl) || IsInputKeyDown(EKeys::RightControl);
	for (int32 i = 0; i < 10; ++i) if (WasInputKeyJustPressed(Digits[i]) || WasInputKeyJustPressed(Pad[i])) T.AppendChar(TCHAR('0' + i));
	if (WasInputKeyJustPressed(EKeys::Period) || WasInputKeyJustPressed(EKeys::Decimal)) T.AppendChar(TEXT('.'));
	if (bShift && WasInputKeyJustPressed(EKeys::Semicolon)) T.AppendChar(TEXT(':'));
	if (WasInputKeyJustPressed(EKeys::BackSpace) && T.Len()) T.LeftChopInline(1);
	if (bCtrl && WasInputKeyJustPressed(EKeys::V))
	{
		FString Clip;
		FPlatformApplicationMisc::ClipboardPaste(Clip);
		for (const TCHAR C : Clip.TrimStartAndEnd()) if (FChar::IsAlnum(C) || C == TEXT('.') || C == TEXT(':') || C == TEXT('-')) T.AppendChar(C);
	}
	T = T.Left(64);
	if (WasInputKeyJustPressed(EKeys::Enter)) { bTypingAddress = false; On->JoinIP(this, T); }
	if (WasInputKeyJustPressed(EKeys::Escape)) bTypingAddress = false;
}

bool ARobotPlayerController::TickClient(float Dt)
{
	const ARobotNetGameState* GS = ARobotNetGameState::Get(this);
	if (WasInputKeyJustPressed(EKeys::O) || (WasInputKeyJustPressed(EKeys::Escape) && GS && GS->MatchState != ERobotMatchState::Menu)) { OpenSettings(); return true; }
	const ARobotPawn* Mine = Cast<ARobotPawn>(GetPawn());
	const bool bFlying = GS && Mine && !Mine->IsOut() && (GS->MatchState == ERobotMatchState::Fight || (GS->MatchState == ERobotMatchState::Countdown && !GS->bWaitingForPerk));
	if (bFlying && !IsInputKeyDown(EKeys::LeftAlt)) return false; // pilot your robot (the normal controls)
	// lobby, waiting, out of the fight or results: the cursor and the buttons
	SetUIMode(true);
	if (ARobotPawn* P = Cast<ARobotPawn>(GetPawn())) P->Input = FRobotInput();
	if (const FHudButton* B = ClickedButton()) { const FHudButton Copy = *B; DoButton(nullptr, Copy); }
	if (GS && GS->MatchState == ERobotMatchState::Menu)
	{
		const int32 Dir = (WasInputKeyJustPressed(EKeys::Right) || WasInputKeyJustPressed(EKeys::D) ? 1 : 0) - (WasInputKeyJustPressed(EKeys::Left) || WasInputKeyJustPressed(EKeys::A) ? 1 : 0);
		if (Dir) FRobotGarage::StepClient(this, Dir); // this PC's garage robots, Random, then the presets
	}
	return true;
}
