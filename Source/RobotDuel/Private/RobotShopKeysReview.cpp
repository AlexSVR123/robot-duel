#include "RobotDuelGameMode.h"
#include "RobotDuelHUD.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotWar.h"
#include "RobotModules.h"
#include "RobotCombat.h"
#include "RobotLocale.h"
#include "RobotVideoSettings.h"
#include "RobotShopKeyboard.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/PlayerInput.h"
#include "InputKeyEventArgs.h"
#include "HAL/IConsoleManager.h"
#include "HAL/FileManager.h"
#include "Misc/CommandLine.h"
#include "Misc/DateTime.h"
#include "Misc/FileHelper.h"
#include "Misc/Guid.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"

#if !UE_BUILD_SHIPPING
namespace
{
struct FShopKeysReview
{
	struct FStep { FString Name; TFunction<void()> Run; bool Picture = false; };
	TWeakObjectPtr<UWorld> World;
	TWeakObjectPtr<ARobotPlayerController> Controller;
	TArray<FStep> Steps;
	TArray<FString> Images;
	FString Dir, LanguageBefore, FirstGunId, FirstGunMount, ReplacementId, ReplacementMount, FirstModuleId;
	float Before = 0.f, AfterGun = 0.f, ReplacementCost = 0.f, ModuleCost = 0.f;
	int32 Passed = 0, Failed = 0, Index = -1;
	double Began = 0., Ready = 0.;
	bool Capture = false, Quit = false, Finished = false, ShotQueued = false, HaveFixture = false;
	bool WasGameTick = true, WasControllerTick = true, WasTest = false, WasCustom = false, WasHud = true;
	ERobotMatchMode OldMode = ERobotMatchMode::VsAI;
	ERobotBattleRule OldRule = ERobotBattleRule::SectorControl;
	int32 OldMap = 0;
	float OldSpeed = 1.f;
	FRobotLoadout OldPlayer, OldEnemy;
	FWarSide TypeaheadBefore;
	FRobotVideo VideoBefore;
	bool TraceKeys=false;

	UWorld* W() const { return World.Get(); }
	ARobotPlayerController* PC() const { return Controller.Get(); }
	ARobotDuelGameMode* G() const { return W() ? W()->GetAuthGameMode<ARobotDuelGameMode>() : nullptr; }
	ARobotWar* War() const { return G() ? G()->War.Get() : nullptr; }
	ARobotDuelHUD* HUD() const { return PC() ? Cast<ARobotDuelHUD>(PC()->GetHUD()) : nullptr; }
	ARobotPawn* Pilot() const { return PC() ? Cast<ARobotPawn>(PC()->GetPawn()) : nullptr; }
	bool Neutral() const
	{
		const auto* R = Pilot();
		return R && FMath::IsNearlyZero(R->Input.Throttle) && FMath::IsNearlyZero(R->Input.Turn)
			&& FMath::IsNearlyZero(R->Input.Strafe) && !R->Input.bFireL && !R->Input.bFireR && !R->Input.bFireS;
	}
	void Line(const FString& Text)
	{
		FFileHelper::SaveStringToFile(Text + LINE_TERMINATOR, *(Dir / TEXT("checks.txt")),
			FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM, &IFileManager::Get(), FILEWRITE_Append);
		UE_LOG(LogTemp, Display, TEXT("%s"), *Text);
	}
	void Check(bool Good, const TCHAR* Label)
	{
		Good ? ++Passed : ++Failed;
		Line(FString::Printf(TEXT("SHOP_KEYS_TEST %s: %s"), Good ? TEXT("PASS") : TEXT("FAIL"), Label));
	}
	void Key(const FKey& Input, EInputEvent Event)
	{
		PC()->InputKey(FInputKeyEventArgs(W()->GetGameViewport()->Viewport,
			FInputDeviceId::CreateFromInternalId(0), Input, Event, FPlatformTime::Cycles64()));
	}
	void Quiet()
	{
		G()->SetActorTickEnabled(false);
		if (War()) War()->SetActorTickEnabled(false);
		PC()->SetActorTickEnabled(false);
		for (ARobotPawn* Robot : G()->Robots) if (Robot)
		{
			Robot->SetActorTickEnabled(false);
			if (auto* C = Robot->GetController()) C->SetActorTickEnabled(false);
			if (auto* M = URobotModuleComponent::Of(Robot)) M->SetComponentTickEnabled(false);
		}
	}
	void Frame()
	{
		if(TraceKeys)InputTrace(TEXT("before-tick"));
		// PlayerTick's parent processes the engine stack once; a second explicit
		// ProcessInputStack would erase fresh-key edges before the pilot sees them.
		PC()->PlayerTick(1.f / 60.f);
		if(TraceKeys)InputTrace(TEXT("after-tick"));
		Quiet(); // buying replaces the pawn; freeze that new pawn too
	}
	void InputTrace(const TCHAR* When)
	{
		Line(FString::Printf(TEXT("SHOP_INPUT %s paused=%d settings=%d state=%d watch=%d shop=%d perk=%d picked=%d credits=%.0f before=%.0f one=%d/%d/%d four=%d/%d/%d bind=%s shopkey=%d/%d/%d"),
			When,W()->IsPaused(),PC()->bSettingsOpen,int32(G()->State),G()->IsWatchMode(),War()->bShopOpen,G()->Perk.bOpen,G()->Perk.Picked,War()->Economy(0).Credits,Before,
			PC()->IsInputKeyDown(EKeys::One),PC()->IsPilotKeyDown(EKeys::One),PC()->WasInputKeyJustPressed(EKeys::One),
			PC()->IsInputKeyDown(EKeys::Four),PC()->IsPilotKeyDown(EKeys::Four),PC()->WasInputKeyJustPressed(EKeys::Four),
			*FRobotVideo::BindingKey(ERobotAimBinding::Shop).ToString(),PC()->IsInputKeyDown(FRobotVideo::BindingKey(ERobotAimBinding::Shop)),PC()->IsPilotKeyDown(FRobotVideo::BindingKey(ERobotAimBinding::Shop)),PC()->WasInputKeyJustPressed(FRobotVideo::BindingKey(ERobotAimBinding::Shop))));
	}
	void Press(const FKey& Input) { Key(Input, IE_Pressed); Frame(); }
	void Release(const FKey& Input) { Key(Input, IE_Released); Frame(); }
	void Tap(const FKey& Input) { Press(Input); Release(Input); }
	void Add(const TCHAR* Name, TFunction<void()> Run, bool Picture = false)
	{
		Steps.Add({Name, MoveTemp(Run), Picture});
	}
	bool SetUp()
	{
		auto* Game = G(); auto* Player = PC(); auto* H = HUD();
		if (!Game || !Player || !Player->PlayerInput || !H || !W()->GetGameViewport() || !W()->GetGameViewport()->Viewport) return false;
		WasGameTick = Game->IsActorTickEnabled(); WasControllerTick = Player->IsActorTickEnabled();
		WasTest = Game->bTestDuel; WasCustom = Game->bUseCustomLoadouts; WasHud = H->bShowHUD;
		OldMode = Game->Mode; OldMap = Game->MapChoice(); OldRule = Game->BattleRule; OldSpeed = Game->SimulationSpeed;
		OldPlayer = Game->PlayerLoadout; OldEnemy = Game->EnemyLoadout; LanguageBefore = FRobotLocale::Language();
		VideoBefore=FRobotVideo::Get();HaveFixture = true;
		Game->EnterMenu(); Game->bTestDuel = true; Game->SetMode(ERobotMatchMode::Team3v3); Game->SetMapChoice(1);
		Game->bUseCustomLoadouts = true;
		FRobotLoadout FrameLo; FrameLo.Chassis = TEXT("brawler"); FrameLo.Legs = TEXT("walker");
		FrameLo.Reactor = TEXT("standard"); FrameLo.Armor = TEXT("light");
		Game->PlayerLoadout = Game->EnemyLoadout = FrameLo;
		Game->SetSimulationSpeed(1.f); Game->StartMatch(); Quiet();
		if (!War() || !Pilot() || War()->Shops.IsEmpty()) return false;
		Player->FlushPressedKeys(); Frame(); // consume the original preparation auto-open once
		Check(War()->bShopOpen, TEXT("preparation opens the initial category menu before battle"));
		Key(EKeys::W, IE_Pressed); Key(EKeys::LeftMouseButton, IE_Pressed); Frame();
		Game->Countdown = 0.f; Game->Tick(.016f); Frame(); // normal transition closes the opening armory
		Check(!War()->bShopOpen && Neutral(), TEXT("combat start closes an open preparation shop and clears held pilot inputs"));
		Key(EKeys::W, IE_Repeat); Key(EKeys::LeftMouseButton, IE_Repeat); Frame();
		Check(Neutral() && !Player->IsPilotKeyDown(EKeys::W), TEXT("held-key repeats cannot resume movement or fire after the preparation UI closes"));
		Key(EKeys::W, IE_Released); Key(EKeys::LeftMouseButton, IE_Released); Frame();
		Key(EKeys::W, IE_Pressed); Frame();
		Check(Player->IsPilotKeyDown(EKeys::W), TEXT("a genuine new key press is accepted after the preparation handover"));
		Quiet();
		Pilot()->Place(War()->Shops[0], 0.f); Pilot()->bSafe = true;
		War()->T = 10.f; War()->Sides[0].Credits = 5000.f; War()->CloseShop();
		Player->MousePos = FVector2D(-1., -1.); Player->FlushPressedKeys(); Frame();
		FRobotVideo::Get().ShopKeyName=EKeys::B.GetFName();
		H->bShowHUD = true; FRobotLocale::SetLanguage(TEXT("en"));
		Check(Game->State == ERobotMatchState::Fight && War()->CanUseArmory(Pilot()), TEXT("a living local War pilot is in a legal armory, with a disposable test wallet"));
		return true;
	}
	void Plan()
	{
		Add(TEXT("authority-purchase-race"), [this]
		{
			const FWarSide Saved = War()->Economy(0);
			const uint32 Stamp = FRobotShopKeyboardState::LoadoutStamp(Saved);
			const auto First = War()->Quote(0, FWarItem::Gun(TEXT("armR"), TEXT("mg")));
			const auto Second = War()->Quote(0, FWarItem::Gun(TEXT("armR"), TEXT("hmg")));
			Check(First.bOk && Second.bOk && Saved.Lo.Weapons.FindRef(TEXT("armR")).IsEmpty(),
				TEXT("two initial server requests are quoted against the same empty mount"));
			PC()->ServerShopChecked_Implementation(uint8(EWarItem::Weapon), TEXT("armR"), TEXT("mg"), Stamp, First.Cost); Quiet();
			const float Charged = Saved.Credits - First.Cost;
			Check(War()->Economy(0).Credits == Charged && War()->Economy(0).Lo.Weapons.FindRef(TEXT("armR")) == TEXT("mg"),
				TEXT("the checked authority path accepts the first valid free-mount purchase"));
			PC()->ServerShopChecked_Implementation(uint8(EWarItem::Weapon), TEXT("armR"), TEXT("hmg"), Stamp, Second.Cost); Quiet();
			Check(War()->Economy(0).Credits == Charged && War()->Economy(0).Lo.Weapons.FindRef(TEXT("armR")) == TEXT("mg"),
				TEXT("a second request with the stale empty-mount stamp cannot replace or spend again"));
			War()->Economy(0) = Saved; War()->SwapRobot(0, false); Quiet(); Frame();
		});
		Add(TEXT("fast-category-item-prefix"), [this]
		{
			TypeaheadBefore=War()->Economy(0);War()->CloseShop();PC()->FlushPressedKeys();Frame();
			Key(EKeys::Three,IE_Pressed);Key(EKeys::Three,IE_Released);
			Key(EKeys::One,IE_Pressed);Key(EKeys::One,IE_Released);Frame();
			Check(War()->bShopOpen && HUD()->ReviewShopCategory()==3 && War()->Economy(0).Credits==TypeaheadBefore.Credits,
				TEXT("fast category and item taps before one tick open only the requested category first"));
		});
		Add(TEXT("fast-category-item-transaction"), [this]
		{
			const auto Ids=HUD()->ReviewShopNumberedIds();const FString Mount=HUD()->ReviewShopNumberedMount(0);
			const auto Quote=!Ids.IsEmpty()?War()->Quote(0,FWarItem::Gun(Mount,Ids[0])):FWarQuote();Frame();
			Check(!Ids.IsEmpty() && Quote.bOk && War()->Economy(0).Lo.Weapons.FindRef(Mount)==Ids[0]
				&& War()->Economy(0).Credits==TypeaheadBefore.Credits-Quote.Cost,
				TEXT("the queued fresh item tap buys from the newly rendered category exactly once"));
			War()->Economy(0)=TypeaheadBefore;War()->SwapRobot(0,false);Quiet();War()->CloseShop();PC()->FlushPressedKeys();Frame();
		});
		Add(TEXT("fast-navigation-prefix"), [this]
		{
			Tap(EKeys::One);Before=War()->Economy(0).Credits;
			Key(EKeys::BackSpace,IE_Pressed);Key(EKeys::BackSpace,IE_Released);
			Key(EKeys::Three,IE_Pressed);Key(EKeys::Three,IE_Released);Frame();
			Check(HUD()->ReviewShopCategories() && War()->Economy(0).Credits==Before,
				TEXT("a fast Backspace then category digit processes navigation before any old-page purchase"));
		});
		Add(TEXT("fast-navigation-category"), [this]
		{
			Frame();Check(HUD()->ReviewShopCategory()==3 && War()->Economy(0).Credits==Before,
				TEXT("the following queued digit opens Energy from categories without spending"));
			War()->CloseShop();PC()->FlushPressedKeys();Frame();
		});
		Add(TEXT("01-numbered-guns"), [this]
		{
			Before = War()->Sides[0].Credits;
			Press(EKeys::One);
			Check(War()->bShopOpen && HUD()->ReviewShopCategory() == 1 && War()->Sides[0].Credits == Before,
				TEXT("one opens Guns without also buying numbered item one"));
		}, true);
		Add(TEXT("opening-key-repeat"), [this]
		{
			Check(!HUD()->ReviewShopNumberedIds().IsEmpty(), TEXT("the rendered guns page exposes numbered real item ids"));
			Key(EKeys::One, IE_Repeat); Frame(); Frame();
			Check(War()->Sides[0].Credits == Before && War()->Sides[0].Lo.Weapons.Num() == 1,
				TEXT("holding or repeating the opening digit cannot buy the first gun"));
			Release(EKeys::One);
		});
		Add(TEXT("buy-free-hand"), [this]
		{
			const auto Ids = HUD()->ReviewShopNumberedIds();
			if (Ids.IsEmpty()) { Check(false, TEXT("a visible first gun is available for the transaction")); return; }
			FirstGunId = Ids[0]; FirstGunMount = HUD()->ReviewShopNumberedMount(0);
			const auto Q = War()->Quote(0, FWarItem::Gun(FirstGunMount, FirstGunId));
			Before = War()->Sides[0].Credits;
			Check(Q.bOk && War()->Sides[0].Lo.Weapons.FindRef(FirstGunMount).IsEmpty(), TEXT("first numbered gun is quoted for an empty mount"));
			Press(EKeys::One);
			AfterGun = Before - Q.Cost;
			Check(War()->Sides[0].Credits == AfterGun && War()->Sides[0].Lo.Weapons.FindRef(FirstGunMount) == FirstGunId
				&& War()->Sides[0].Lo.Weapons.FindRef(TEXT("armL")) == TEXT("basicMg"),
				TEXT("item digit buys once into the free hand, spends its quote and preserves the free starter"));
		});
		Add(TEXT("purchase-repeat"), [this]
		{
			Key(EKeys::One, IE_Repeat); Frame(); Frame();
			Check(War()->Sides[0].Credits == AfterGun && !HUD()->ReviewShopConfirmation(), TEXT("repeating a purchase digit cannot buy again or stage a replacement"));
			Release(EKeys::One); Tap(EKeys::Zero);
			Check(HUD()->ReviewShopCategories(), TEXT("zero returns from items to numbered categories without spending"));
		}, true);
		Add(TEXT("02-numbered-rockets"), [this]
		{
			int32 Categories = 0; bool Inside = true; int32 Width = 0, Height = 0; PC()->GetViewportSize(Width, Height);
			for (const auto& B : HUD()->ReviewButtons())
			{
				Categories += B.Action == TEXT("shop_category");
				Inside &= B.Box.Min.X >= 0.f && B.Box.Min.Y >= 0.f && B.Box.Max.X <= Width && B.Box.Max.Y <= Height;
			}
			Check(Categories == 9 && Inside, TEXT("all nine numbered category controls are inside the viewport"));
			Tap(EKeys::Two);
		}, true);
		Add(TEXT("explosive-category"), [this]
		{
			bool Explosives = HUD()->ReviewShopCategory() == 2 && !HUD()->ReviewShopNumberedIds().IsEmpty();
			const auto& D = URobotDuelDataSubsystem::D(W());
			for (const auto& Id : HUD()->ReviewShopNumberedIds())
				if (const auto* Gun = D.Weapons.Find(Id)) Explosives &= Gun->IsSplashy(); else Explosives = false;
			Check(Explosives, TEXT("category two contains actual explosive weapon requests"));
			Tap(EKeys::Zero);
		});
		Add(TEXT("open-energy"), [this] { Tap(EKeys::Three); });
		Add(TEXT("prefer-empty-mount"), [this]
		{
			const FString Automatic = HUD()->ReviewShopNumberedMount(0);
			Check(!Automatic.IsEmpty() && War()->Sides[0].Lo.Weapons.FindRef(Automatic).IsEmpty(),
				TEXT("another category continues to prefer the remaining empty shoulder instead of replacing either arm"));
			const auto* Chassis = URobotDuelDataSubsystem::D(W()).Chassis.Find(War()->Sides[0].Lo.Chassis);
			const int32 Slot = Chassis ? Chassis->Slots.Find(FirstGunMount) : INDEX_NONE;
			Check(Slot != INDEX_NONE, TEXT("the earlier purchased arm is an explicit replacement target"));
			if (Slot != INDEX_NONE) HUD()->ShopAction(TEXT("shop_slot"), Slot);
		});
		Add(TEXT("03-replacement-confirmation"), [this]
		{
			const auto Ids = HUD()->ReviewShopNumberedIds();
			if (Ids.IsEmpty()) { Check(false, TEXT("the energy page has a numbered gun")); return; }
			ReplacementId = Ids[0]; ReplacementMount = HUD()->ReviewShopNumberedMount(0);
			const auto* Gun = URobotDuelDataSubsystem::D(W()).Weapons.Find(ReplacementId);
			const auto Q = War()->Quote(0, FWarItem::Gun(ReplacementMount, ReplacementId));
			ReplacementCost = Q.Cost; Before = War()->Sides[0].Credits;
			Check(Gun && Gun->IsEnergy() && Q.bOk && ReplacementMount == FirstGunMount
				&& !War()->Sides[0].Lo.Weapons.FindRef(ReplacementMount).IsEmpty(),
				TEXT("category three quotes energy weapons against the now-occupied mount"));
			Tap(EKeys::One);
			Check(HUD()->ReviewShopConfirmation() && War()->Sides[0].Credits == Before
				&& War()->Sides[0].Lo.Weapons.FindRef(ReplacementMount) != ReplacementId,
				TEXT("an occupied weapon requires confirmation; its item digit alone cannot replace or spend"));
		}, true);
		Add(TEXT("reject-changed-confirmation"), [this]
		{
			War()->Sides[0].Credits = 0.f; Tap(EKeys::Enter);
			Check(!HUD()->ReviewShopConfirmation() && War()->Sides[0].Credits == 0.f
				&& War()->Sides[0].Lo.Weapons.FindRef(ReplacementMount) != ReplacementId,
				TEXT("confirmation revalidation rejects a wallet that no longer funds the purchase"));
			War()->Sides[0].Credits = Before;
		});
		Add(TEXT("restage-replacement"), [this]
		{
			Tap(EKeys::One);
			Check(HUD()->ReviewShopConfirmation() && War()->Sides[0].Credits == Before,
				TEXT("a refreshed item selection can stage the replacement again without spending"));
		});
		Add(TEXT("confirm-replacement"), [this]
		{
			Tap(EKeys::Enter);
			Check(!HUD()->ReviewShopConfirmation() && War()->Sides[0].Credits == Before - ReplacementCost
				&& War()->Sides[0].Lo.Weapons.FindRef(ReplacementMount) == ReplacementId,
				TEXT("Enter re-quotes and commits exactly the displayed weapon replacement"));
			Before = War()->Sides[0].Credits;
			Key(EKeys::Enter, IE_Repeat); Frame(); Release(EKeys::Enter);
			Check(War()->Sides[0].Credits == Before, TEXT("repeated Enter after confirmation cannot debit a second time"));
			Tap(EKeys::Zero);
		});
		Add(TEXT("open-modules"), [this] { War()->Sides[0].Credits = 0.f; Tap(EKeys::Four); });
		Add(TEXT("04-numbered-modules"), [this]
		{
			const auto Ids = HUD()->ReviewShopNumberedIds();
			if (Ids.IsEmpty()) { Check(false, TEXT("the modules page has a numbered item")); return; }
			FirstModuleId = Ids[0]; Before = War()->Sides[0].Credits;
			const auto Q = War()->Quote(0, FWarItem::Mod(FirstModuleId)); ModuleCost = Q.Cost;
			G()->BeginPerkOffer(true, 1);
			Check(G()->Perk.bOpen, TEXT("a real war perk offer is available for input-priority checks"));
			Tap(EKeys::One);
			Check(War()->Sides[0].Credits == Before && !War()->Sides[0].Lo.Modules.Contains(FirstModuleId),
				TEXT("an unaffordable numbered module cannot spend money or fit equipment"));
			Check(G()->Perk.Picked < 0, TEXT("an open shop consumes its digit without selecting a hidden war perk"));
			G()->FinishPerks(); War()->Sides[0].Credits = 5000.f;
		}, true);
		Add(TEXT("buy-module"), [this]
		{
			Before = War()->Sides[0].Credits; Tap(EKeys::One);
			Check(War()->Sides[0].Lo.Modules.Contains(FirstModuleId) && War()->Sides[0].Credits == Before - ModuleCost,
				TEXT("a new affordable module buys directly through its numbered card"));
			War()->CloseShop(); Frame(); G()->BeginPerkOffer(true, 1); Before = War()->Sides[0].Credits;
			TraceKeys=true;PC()->OpenSettings(); Tap(EKeys::One);
			Check(PC()->bSettingsOpen && !War()->bShopOpen && G()->Perk.Picked < 0 && War()->Sides[0].Credits == Before,
				TEXT("Settings consumes digits without opening an armory, spending or picking an obscured perk"));
			PC()->CloseSettings(); Frame();
		});
		Add(TEXT("closed-shop-perk-priority"), [this]
		{
			Check(G()->Perk.bOpen && !War()->bShopOpen, TEXT("the visible perk offer is outside the shop"));
			Tap(EKeys::One);
			Check(G()->Perk.Picked == 0 && !War()->bShopOpen && War()->Sides[0].Credits == Before,
				TEXT("a closed-shop perk digit chooses the perk and cannot also open Guns"));
			G()->FinishPerks();Before=War()->Economy(0).Credits; // an unpicked War offer legitimately awards skip credits
			Pilot()->Place(FVector2D(160000.f, 160000.f), 0.f); Pilot()->bSafe = false; Frame();
			Check(!War()->CanUseArmory(Pilot()), TEXT("the pilot has left every legal armory"));
			Tap(EKeys::Four);
			Check(!War()->bShopOpen && War()->Sides[0].Credits == Before, TEXT("category shortcuts cannot buy or open an armory in the field"));
			Pilot()->Place(War()->Shops[0], 0.f); Pilot()->bSafe = true; Frame(); Tap(EKeys::B);
		});
		Add(TEXT("05-categories-russian"), [this]
		{
			Check(War()->bShopOpen, TEXT("B still opens the mouse-accessible shop"));
			Tap(EKeys::Zero); FRobotLocale::SetLanguage(TEXT("ru"));
		}, true);
		Add(TEXT("spectator-priority"), [this]
		{
			War()->CloseShop(); G()->Mode = ERobotMatchMode::Team3v3Watch; War()->bWatch = true;
			G()->WatchCam = ERobotWatchCam::Free; Frame(); Tap(EKeys::One);
			Check(G()->WatchCam == ERobotWatchCam::FollowBlue && !War()->bShopOpen,
				TEXT("spectator one remains the blue camera shortcut, not an armory action"));
		});
	}
	void Restore()
	{
		if (!HaveFixture) return; HaveFixture = false;
		FRobotVideo::Get()=VideoBefore;
		FRobotLocale::SetLanguage(LanguageBefore);
		if (!W() || W()->bIsTearingDown) return;
		if (PC()) { PC()->FlushPressedKeys(); PC()->SetActorTickEnabled(WasControllerTick); }
		if (HUD()) HUD()->bShowHUD = WasHud;
		if (G())
		{
			G()->bTestDuel = WasTest; G()->bUseCustomLoadouts = WasCustom;
			G()->PlayerLoadout = OldPlayer; G()->EnemyLoadout = OldEnemy;
			G()->Mode = OldMode; G()->BattleRule = OldRule; G()->SetMapChoice(OldMap);
			G()->EnterMenu(); G()->SetSimulationSpeed(OldSpeed); G()->SetActorTickEnabled(WasGameTick);
		}
	}
	bool End()
	{
		if (Finished) return false; Finished = true;
		for (const auto& File : Images) Check(IFileManager::Get().FileExists(*(Dir / File)), TEXT("requested screenshot exists in this unique run"));
		Line(TEXT("UNVERIFIED physical_keyboard_mouse=1 separate_host_client=1"));
		Line(FString::Printf(TEXT("SHOP_KEYS_TEST_COMPLETE passed=%d failed=%d images=%d"), Passed, Failed, Images.Num()));
		Restore(); if (Quit) FPlatformMisc::RequestExit(false); return false;
	}
	bool Tick()
	{
		if (!W() || W()->bIsTearingDown) { Restore(); return false; }
		const double Now = FPlatformTime::Seconds();
		if (Now - Began > 180.) { Check(false, TEXT("review finishes within its real-time watchdog")); return End(); }
		if (Now < Ready) return true;
		if (Index < 0)
		{
			if (!G() || !W()->GetFirstPlayerController()) { Ready = Now + .1; return true; }
			Controller = Cast<ARobotPlayerController>(W()->GetFirstPlayerController());
			if (!HUD() || !PC()->PlayerInput) { Ready = Now + .1; return true; }
			if (!SetUp()) { Check(false, TEXT("review fixture initialises")); return End(); }
			Plan(); Index = 0; Steps[Index].Run(); Ready = Now + (Capture ? 6. : .5); return true;
		}
		if (Index >= Steps.Num()) return End();
		if (!ShotQueued)
		{
			if (Capture && Steps[Index].Picture)
			{
				const FString File = Steps[Index].Name + TEXT(".png"); Images.Add(File);
				FScreenshotRequest::RequestScreenshot(Dir / File, false, false);
			}
			ShotQueued = true; Ready = Now + .3; return true;
		}
		++Index; ShotQueued = false;
		if (Index >= Steps.Num()) return End();
		Steps[Index].Run(); Ready = Now + .5; return true;
	}
};

TWeakPtr<FShopKeysReview> Active;
void Run(const TArray<FString>& Args, UWorld* World)
{
	if (!World || World->GetNetMode() != NM_Standalone || Active.IsValid()) return;
	FString Profile;
	if (!FParse::Value(FCommandLine::Get(), TEXT("RDProfileDir="), Profile) || Profile.IsEmpty())
	{
		UE_LOG(LogTemp, Error, TEXT("SHOP_KEYS_TEST_REJECTED: use an offline disposable process with -RDProfileDir=<scratch>")); return;
	}
	auto Review = MakeShared<FShopKeysReview>(); Active = Review; Review->World = World;
	Review->Capture = Args.Contains(TEXT("capture")); Review->Quit = Args.Contains(TEXT("quit"));
	Review->Began = FPlatformTime::Seconds(); Review->Ready = Review->Began + .5;
	const FString Root = FPaths::ProjectSavedDir() / TEXT("ShopKeysReview");
	Review->Dir = Root / (FDateTime::UtcNow().ToString(TEXT("%Y%m%d-%H%M%S")) + TEXT("-") + FGuid::NewGuid().ToString(EGuidFormats::Digits).Left(8));
	IFileManager::Get().MakeDirectory(*Review->Dir, true);
	FFileHelper::SaveStringToFile(Review->Dir, *(Root / TEXT("latest.txt")));
	Review->Line(TEXT("START real_engine_keys=1 real_shop_transactions=1 physical_input=0 online=0 explicit_profile_dir=1"));
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([Review](float) { return Review->Tick(); }));
}
FAutoConsoleCommandWithWorldAndArgs Command(TEXT("rd.ShopKeysReview"),
	TEXT("Disposable offline numbered-shop engine-input/transaction review. [capture] [quit]"),
	FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Run));
}
#endif
