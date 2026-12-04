// The hangar's garage tab: the person's own robots (RobotGarage.h).
//
//   Left     the robots, each with the preset it is built on, its matches and its marks, and a button for a new one.
//   Middle   the selected robot: its name (typed in place, in any keyboard layout), the preset it is built on, its
//            record, its own paint, finish and gun skins, and its saved build for the war shop.
//   Right    the robot on show is the selected robot in its own look. "Fly it in the next match" keeps it as the
//            match's robot; otherwise the robot chosen before is put back when the page is left.
//
// Drawn in the menu's design units (RobotMenuHUD.cpp). The page reads and writes the local profile only, and
// nothing chosen here changes a robot's numbers.
#include "RobotDuelHUD.h"

#include "RobotCosmetics.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotGarage.h"
#include "RobotLocale.h"
#include "RobotProfile.h"
#include "RobotRewards.h"
#include "RobotVideoSettings.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "GenericPlatform/ICursor.h"
#include "HAL/PlatformApplicationMisc.h"
#include "Widgets/DeclarativeSyntaxSupport.h"
#include "Widgets/SLeafWidget.h"
#include "Widgets/SViewport.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Widgets/SWindow.h"
#endif

namespace
{
	const FLinearColor GFill(0.03f, 0.04f, 0.05f, 0.9f);
	const FLinearColor GCard(0.045f, 0.06f, 0.075f, 0.94f);
	const FLinearColor GEdge(0.4f, 0.47f, 0.53f, 0.38f);
	const FLinearColor GInk(0.93f, 0.95f, 0.96f);
	const FLinearColor GSoft(0.8f, 0.84f, 0.87f);
	const FLinearColor GMute(0.66f, 0.71f, 0.75f);
	const FLinearColor GDim(0.42f, 0.46f, 0.5f);
	const FLinearColor GAccent(0.9f, 0.68f, 0.14f);
	const FLinearColor GGold(1.f, 0.77f, 0.28f);
	const FLinearColor GGreen(0.37f, 0.9f, 0.58f);

	float GarageFont(float Px) { return Px * FMath::Clamp(FRobotVideo::Get().HudTextScale, .8f, 1.4f); }
	FString Num(int64 N) { return FText::AsNumber(N).ToString(); }
	int32 WrapIndex(int32 V, int32 N) { return N > 0 ? ((V % N) + N) % N : 0; }

	class FGarageTyping;

	/** Character events go to the focused widget, not to input preprocessors. Canvas still draws the box. */
	class SGarageCharacterInput : public SLeafWidget
	{
	public:
		SLATE_BEGIN_ARGS(SGarageCharacterInput) {}
			SLATE_ARGUMENT(TWeakPtr<FGarageTyping>, Typing)
		SLATE_END_ARGS()
		void Construct(const FArguments& Args) { Typing = Args._Typing; SetVisibility(EVisibility::HitTestInvisible); }
		virtual bool SupportsKeyboardFocus() const override { return true; }
		virtual FReply OnKeyChar(const FGeometry& Geometry, const FCharacterEvent& Event) override;
		virtual FVector2D ComputeDesiredSize(float) const override { return FVector2D::ZeroVector; }
		virtual int32 OnPaint(const FPaintArgs&, const FGeometry&, const FSlateRect&, FSlateWindowElementList&, int32 LayerId, const FWidgetStyle&, bool) const override { return LayerId; }
	private:
		TWeakPtr<FGarageTyping> Typing;
	};

	/** The name box. Its letters come from Slate's character events, so every keyboard layout types its own
	 *  alphabet. While it is open and drawn, every key belongs to it; it lets go by itself two frames after the
	 *  garage tab stops drawing it, so it can never keep the keyboard from a match. */
	class FGarageTyping : public IInputProcessor
	{
	public:
		TWeakObjectPtr<const ARobotDuelHUD> Owner;
		FString Text;
		int32 MaxLength = 20;
		uint64 DrawnFrame = 0;
		bool bActive = false, bCommit = false, bCancel = false;
		TSharedPtr<SGarageCharacterInput> InputWidget;
		TWeakObjectPtr<UGameViewportClient> Viewport;

		bool Live() const { return bActive && Owner.IsValid() && GFrameCounter - DrawnFrame <= 2; }
		void End()
		{
			bActive = false;
			if (InputWidget.IsValid())
			{
				if (FSlateApplication::IsInitialized() && InputWidget->HasKeyboardFocus())
					FSlateApplication::Get().SetUserFocusToGameViewport(0);
				if (Viewport.IsValid()) Viewport->RemoveViewportWidgetContent(InputWidget.ToSharedRef());
				InputWidget.Reset();
			}
			Viewport.Reset();
		}
		virtual void Tick(const float DeltaTime, FSlateApplication& SlateApp, TSharedRef<ICursor> Cursor) override
		{
			if (!Live()) { End(); return; }
			// A Canvas button runs inside the viewport's mouse handler, which can take focus back after BeginTyping.
			// Recover that focus on the next tick, without taking it from a console or another Slate control.
			if (InputWidget.IsValid() && Viewport.IsValid() && SlateApp.GetKeyboardFocusedWidget() == Viewport->GetGameViewportWidget())
				SlateApp.SetKeyboardFocus(InputWidget);
		}
		bool Character(const FCharacterEvent& Event)
		{
			if (!Live()) return false;
			const TCHAR C = Event.GetCharacter();
			if (C >= 32 && C != 127 && Text.Len() < MaxLength) Text.AppendChar(C);
			return true;
		}
		virtual bool HandleKeyDownEvent(FSlateApplication& SlateApp, const FKeyEvent& Event) override
		{
			if (!Live() || !InputWidget.IsValid() || !InputWidget->HasKeyboardFocus()) return false;
			const FKey Key = Event.GetKey();
			if (Key == EKeys::BackSpace) { if (Text.Len()) Text.LeftChopInline(1); }
			else if (Key == EKeys::Enter) bCommit = true;
			else if (Key == EKeys::Escape) bCancel = true;
			else if (Key == EKeys::V && Event.IsControlDown())
			{
				FString Clip;
				FPlatformApplicationMisc::ClipboardPaste(Clip);
				Text = (Text + Clip.Replace(TEXT("\r"), TEXT(" ")).Replace(TEXT("\n"), TEXT(" "))).Left(MaxLength);
			}
			return true;
		}
	};
	FReply SGarageCharacterInput::OnKeyChar(const FGeometry& Geometry, const FCharacterEvent& Event)
	{
		const TSharedPtr<FGarageTyping> State = Typing.Pin();
		return State.IsValid() && State->Character(Event) ? FReply::Handled() : FReply::Unhandled();
	}
	TSharedPtr<FGarageTyping> GTyping;

	FGarageTyping* Typing()
	{
		if (!GTyping.IsValid() && FSlateApplication::IsInitialized())
		{
			GTyping = MakeShared<FGarageTyping>();
			FSlateApplication::Get().RegisterInputPreProcessor(GTyping);
		}
		return GTyping.Get();
	}

	bool TypingFor(const ARobotDuelHUD* H) { return GTyping.IsValid() && GTyping->bActive && GTyping->Owner.Get() == H; }

	void BeginTyping(const ARobotDuelHUD* H, const FString& Text, int32 MaxLength)
	{
		FGarageTyping* T = Typing();
		if (!T) return;
		T->End();
		UGameViewportClient* Viewport = H && H->GetWorld() ? H->GetWorld()->GetGameViewport() : nullptr;
		if (!Viewport) return;
		T->Owner = H;
		T->Text = Text.Left(MaxLength);
		T->MaxLength = MaxLength;
		T->DrawnFrame = GFrameCounter;
		T->bActive = true;
		T->bCommit = T->bCancel = false;
		T->Viewport = Viewport;
		T->InputWidget = SNew(SGarageCharacterInput).Typing(GTyping);
		Viewport->AddViewportWidgetContent(T->InputWidget.ToSharedRef());
		FSlateApplication::Get().SetKeyboardFocus(T->InputWidget);
	}

	/** One of a robot's own look slots, as the garage tab lists them. */
	struct FLookSlot
	{
		FString Slot, Kind, Target, Label;
		bool bReady = false; // Label is already display text
	};

	TArray<FLookSlot> LookSlots(const FRobotDuelData& D, int32 Preset)
	{
		TArray<FLookSlot> Out;
		if (!D.Presets.IsValidIndex(Preset)) return Out;
		const FRobotLoadout& Lo = D.Presets[Preset].Loadout;
		Out.Add({ FRobotCosmetics::SlotKey(TEXT("paint"), Lo.Chassis), TEXT("paint"), Lo.Chassis, TEXT("Paint") });
		Out.Add({ FRobotCosmetics::SlotKey(TEXT("finish"), Lo.Chassis), TEXT("finish"), Lo.Chassis, TEXT("Finish") });
		TArray<FString> Guns;
		for (const TPair<FString, FString>& W : Lo.Weapons) Guns.AddUnique(W.Value);
		for (const FString& Gun : Guns)
		{
			const FWeaponDef* Def = D.Weapons.Find(Gun);
			if (!Def) continue;
			Out.Add({ FRobotCosmetics::SlotKey(TEXT("gunSkin"), Gun), TEXT("gunSkin"), Gun, FRobotLocale::Format(TEXT("%s skin"), *FRobotLocale::Tr(Def->Name)).Text, true });
		}
		return Out;
	}

	/** None, then every item that fits the slot and is the person's to wear now. */
	TArray<FString> LookOptions(const FRobotDuelData& D, const FRobotProfile& Profile, const FLookSlot& Slot)
	{
		TArray<FString> Out;
		Out.Add(FString());
		for (const FCosmeticItem& Item : D.Cosmetics.Items)
			if (FRobotCosmetics::Fits(D, Item, Slot.Kind, Slot.Target) && FRobotCosmetics::Owned(D, Profile, Item, Slot.Target, FRobotCosmetics::Store())) Out.Add(Item.Id);
		return Out;
	}
}

#if WITH_DEV_AUTOMATION_TESTS
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotGarageTypingTest, "RobotDuel.Profile.GarageTyping", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotGarageTypingTest::RunTest(const FString&)
{
	if (!TestTrue(TEXT("Slate is available for name entry"), FSlateApplication::IsInitialized())) return false;
	FSlateApplication& Slate = FSlateApplication::Get();
	const TSharedPtr<SWidget> PreviousFocus = Slate.GetKeyboardFocusedWidget();
	const TSharedRef<FGarageTyping> State = MakeShared<FGarageTyping>();
	State->Owner = GetDefault<ARobotDuelHUD>();
	State->DrawnFrame = GFrameCounter;
	State->MaxLength = 4;
	State->bActive = true;
	State->InputWidget = SNew(SGarageCharacterInput).Typing(State);
	const TSharedRef<SWindow> Window = SNew(SWindow).ClientSize(FVector2D(32., 32.))[State->InputWidget.ToSharedRef()];
	Slate.AddWindow(Window, false);
	Slate.RegisterInputPreProcessor(State, 0);
	TestTrue(TEXT("the Canvas name receiver can take keyboard focus"), Slate.SetKeyboardFocus(State->InputWidget));
	auto Type = [&](TCHAR Character) { return Slate.ProcessKeyCharEvent(FCharacterEvent(Character, FModifierKeysState(), 0, false)); };
	auto Key = [&](const FKey& Pressed) { return Slate.ProcessKeyDownEvent(FKeyEvent(Pressed, FModifierKeysState(), 0, false, 0, 0)); };
	for (TCHAR Character : FString(TEXT("\x0413\x0440\x043E\x043C"))) TestTrue(TEXT("Slate routes Cyrillic to the name box"), Type(Character));
	TestEqual(TEXT("characters arrive without keyboard-layout translation"), State->Text, FString(TEXT("\x0413\x0440\x043E\x043C")));
	Type(TEXT('x'));
	TestEqual(TEXT("typing stops at the configured name length"), State->Text.Len(), 4);
	TestTrue(TEXT("Backspace belongs to name editing"), Key(EKeys::BackSpace));
	Type(TEXT('A'));
	Type(TEXT('\r'));
	TestEqual(TEXT("Backspace edits once; control characters do not enter the name"), State->Text, FString(TEXT("\x0413\x0440\x043E" "A")));
	TestTrue(TEXT("Enter belongs to name editing"), Key(EKeys::Enter));
	TestTrue(TEXT("Enter requests saving"), State->bCommit);
	TestTrue(TEXT("Escape belongs to name editing"), Key(EKeys::Escape));
	TestTrue(TEXT("Escape requests cancelling"), State->bCancel);
	State->DrawnFrame = GFrameCounter - 3;
	TestFalse(TEXT("an undrawn garage no longer consumes characters"), Type(TEXT('z')));
	TestFalse(TEXT("an undrawn garage no longer consumes shortcuts"), State->HandleKeyDownEvent(Slate, FKeyEvent(EKeys::Enter, FModifierKeysState(), 0, false, 0, 0)));
	State->End();
	TestFalse(TEXT("closing releases the character widget"), State->InputWidget.IsValid());
	Slate.UnregisterInputPreProcessor(State);
	Slate.DestroyWindowImmediately(Window);
	Slate.SetKeyboardFocus(PreviousFocus);
	return true;
}
#endif

void ARobotDuelHUD::GarageTypingEnd()
{
	if (TypingFor(this)) GTyping->End();
}

void ARobotDuelHUD::GarageShow(ARobotDuelGameMode* G)
{
	if (!G || G->bClientPresentation || G->State != ERobotMatchState::Menu) return;
	FRobotGarage::Offer(G);
	const FRobotGaragePick* Pick = G->GaragePicks.FindByPredicate([this](const FRobotGaragePick& P) { return P.Id == GarageSel; });
	if (!Pick) return;
	if (HangarSavedPreset == MIN_int32) { HangarSavedPreset = G->PlayerPreset; HangarSavedGarage = G->PlayerGarage; } // put back when the page is left
	G->PickPlayerRobot(Pick->Preset, Pick->Id);
}

void ARobotDuelHUD::GarageKeys(int32 DirY)
{
	URobotProfileSubsystem* ProfileSystem = URobotProfileSubsystem::Get(this);
	if (!ProfileSystem || TypingFor(this)) return;
	const FRobotProfile& Profile = ProfileSystem->Profile();
	if (Profile.Garage.IsEmpty()) return;
	const int32 At = FRobotGarage::Find(Profile, GarageSel);
	GarageAction(TEXT("menu_hangar_garage_sel"), WrapIndex(At == INDEX_NONE ? 0 : At + DirY, Profile.Garage.Num()));
}

void ARobotDuelHUD::GarageAction(FName Action, int32 Arg)
{
	ARobotDuelGameMode* G = ARobotDuelGameMode::View(this);
	URobotDuelDataSubsystem* DataSystem = URobotDuelDataSubsystem::Get(this);
	URobotProfileSubsystem* ProfileSystem = URobotProfileSubsystem::Get(this);
	if (!G || G->bClientPresentation || !DataSystem || !DataSystem->IsLoaded() || !ProfileSystem) return;
	const FRobotDuelData& D = DataSystem->GetData();
	FRobotProfile& Profile = ProfileSystem->Profile();
	const double Now = GetWorld()->GetRealTimeSeconds();
	auto Note = [&](const FString& Why) { GarageNote = Why; GarageNoteAt = Now; };
	auto Keep = [&]()
	{
		if (!FRobotRewards::Blocked()) ProfileSystem->Save(); // scripted runs never write a profile
		FRobotGarage::Offer(G);
	};
	const FString A = Action.ToString();
	if (A != TEXT("menu_hangar_garage_name_ok")) GarageTypingEnd(); // any other click closes the name box without saving
	if (A != TEXT("menu_hangar_garage_delete")) GarageDeleteAsk = -100.;

	if (A == TEXT("menu_hangar_garage_sel"))
	{
		if (Profile.Garage.IsValidIndex(Arg)) { GarageSel = Profile.Garage[Arg].Id; GarageShow(G); }
		return;
	}
	if (A == TEXT("menu_hangar_garage_new"))
	{
		FString Why;
		const FString Id = FRobotGarage::Create(D, Profile, D.Presets.IsValidIndex(G->ShownA) ? G->ShownA : 0, FString(), &Why);
		if (Id.IsEmpty()) { Note(Why); return; }
		GarageSel = Id;
		Keep();
		GarageShow(G);
		BeginTyping(this, Profile.Garage.Last().Name, FRobotGarage::NameLength(D)); // name it straight away; Enter keeps the name offered
		return;
	}
	const int32 Sel = FRobotGarage::Find(Profile, GarageSel);
	if (Sel == INDEX_NONE) return;
	const FString Id = Profile.Garage[Sel].Id;
	const int32 Preset = FRobotGarage::PresetIndex(D, Profile.Garage[Sel].Preset, Profile.Garage[Sel].Frame, Profile.Garage[Sel].Legs);

	if (A == TEXT("menu_hangar_garage_name")) { BeginTyping(this, Profile.Garage[Sel].Name, FRobotGarage::NameLength(D)); return; }
	if (A == TEXT("menu_hangar_garage_name_ok"))
	{
		const FString Typed = TypingFor(this) ? GTyping->Text : FString();
		FString Why;
		if (!TypingFor(this)) return;
		if (!FRobotGarage::Rename(D, Profile, Id, Typed, &Why)) { GTyping->bCommit = false; Note(Why); return; } // the box stays open
		GarageTypingEnd();
		Keep();
		G->RefreshPreviewLook(); // the name on the robot on show
		return;
	}
	if (A == TEXT("menu_hangar_garage_name_cancel")) return;
	if (A == TEXT("menu_hangar_garage_base"))
	{
		if (D.Presets.IsEmpty() || !FRobotGarage::Rebase(D, Profile, Id, WrapIndex((Preset == INDEX_NONE ? 0 : Preset) + (Arg < 0 ? -1 : 1), D.Presets.Num()))) return;
		Keep();
		GarageShow(G);
		return;
	}
	if (A == TEXT("menu_hangar_garage_look"))
	{
		const TArray<FLookSlot> Slots = LookSlots(D, Preset);
		const int32 SlotIndex = Arg / 2;
		if (Arg < 0 || !Slots.IsValidIndex(SlotIndex)) return;
		const TArray<FString> Options = LookOptions(D, Profile, Slots[SlotIndex]);
		const int32 At = FMath::Max(0, Options.Find(Profile.Garage[Sel].Look.FindRef(Slots[SlotIndex].Slot)));
		FString Why;
		if (!FRobotGarage::Equip(D, Profile, Id, Slots[SlotIndex].Slot, Options[WrapIndex(At + (Arg % 2 ? 1 : -1), Options.Num())], FRobotCosmetics::Store(), &Why)) { Note(Why); return; }
		Keep();
		G->RefreshPreviewLook();
		return;
	}
	if (A == TEXT("menu_hangar_garage_use"))
	{
		if (Preset == INDEX_NONE) return;
		G->PickPlayerRobot(Preset, Id);
		HangarSavedPreset = MIN_int32; // leaving the page keeps it
		HangarSavedGarage.Reset();
		Note(TEXT("This robot flies in your next match."));
		return;
	}
	if (A == TEXT("menu_hangar_garage_delete"))
	{
		// only on the second press within four seconds: a slip of the mouse deletes nothing
		if (Now - GarageDeleteAsk >= 4.) { GarageDeleteAsk = Now; return; }
		GarageDeleteAsk = -100.;
		const bool bShown = G->PlayerGarage == Id;
		FRobotGarage::Remove(Profile, Id);
		if (HangarSavedGarage == Id) HangarSavedGarage.Reset();
		Keep();
		GarageSel = Profile.Garage.Num() ? Profile.Garage[FMath::Min(Sel, Profile.Garage.Num() - 1)].Id : FString();
		if (!GarageSel.IsEmpty()) GarageShow(G);
		else if (bShown && HangarSavedPreset != MIN_int32) { G->PickPlayerRobot(HangarSavedPreset, HangarSavedGarage); HangarSavedPreset = MIN_int32; HangarSavedGarage.Reset(); }
		else if (bShown) G->RefreshPreviewLook();
		return;
	}
	if (A == TEXT("menu_hangar_garage_savebuild"))
	{
		if (FRobotGarage::LastPurchases().IsEmpty()) return;
		FRobotGarage::SaveBuild(D, Profile, Id, FRobotGarage::LastPurchases());
		Keep();
		Note(TEXT("Build saved. In a war, the shop points at its next step."));
		return;
	}
	if (A == TEXT("menu_hangar_garage_clearbuild"))
	{
		FRobotGarage::SaveBuild(D, Profile, Id, TArray<FString>());
		Keep();
	}
}

void ARobotDuelHUD::DrawMenuGarage(ARobotDuelGameMode* G)
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	URobotProfileSubsystem* ProfileSystem = URobotProfileSubsystem::Get(this);
	if (!ProfileSystem) return;
	const double Now = GetWorld()->GetRealTimeSeconds();
	FRobotGarage::Offer(G);

	// the name box: Enter and Esc arrive through Slate
	if (TypingFor(this))
	{
		GTyping->DrawnFrame = GFrameCounter;
		if (GTyping->bCommit) GarageAction(TEXT("menu_hangar_garage_name_ok"), 0);
		else if (GTyping->bCancel) GarageTypingEnd();
	}
	const FRobotProfile& Profile = ProfileSystem->Profile();
	if (FRobotGarage::Find(Profile, GarageSel) == INDEX_NONE)
	{
		// open on the robot chosen for the match, else the first one
		GarageSel = FRobotGarage::Find(Profile, G->PlayerGarage) != INDEX_NONE ? G->PlayerGarage : Profile.Garage.Num() ? Profile.Garage[0].Id : FString();
		if (!GarageSel.IsEmpty()) GarageShow(G);
	}
	// the robot the next match will fly: the one chosen before this page borrowed the robot on show
	const FString NextRobot = HangarSavedPreset != MIN_int32 ? HangarSavedGarage : G->PlayerGaragePick() ? G->PlayerGarage : FString();

	// ---- the robots
	const float L = 64.f, Top = 150.f, LW = 430.f, Bottom = MDH - 36.f;
	MenuPanel(L, Top, LW, Bottom - Top, GFill, GEdge);
	const int32 Slots = FRobotGarage::Slots(D);
	MenuText(FRobotLocale::Format(TEXT("YOUR ROBOTS   %d / %d"), Profile.Garage.Num(), Slots), L + 20.f, Top + 14.f, GMute, 15.f, 0, LW - 40.f);
	float Y = Top + 14.f + GarageFont(15.f) * 1.7f;
	const float RowH = FMath::Max(66.f, GarageFont(19.f) * 1.25f + GarageFont(14.f) * 1.3f + 22.f);
	for (int32 I = 0; I < Profile.Garage.Num() && Y + RowH < Bottom - 130.f; ++I)
	{
		const FRobotGarageRobot& R = Profile.Garage[I];
		const float X = L + 8.f, W = LW - 16.f, H = RowH - 6.f;
		const bool bSel = R.Id == GarageSel, bHot = MenuHot(X, Y, W, H), bNext = R.Id == NextRobot;
		MenuPanel(X, Y, W, H, bSel ? FLinearColor(0.1f, 0.14f, 0.18f, 0.96f) : bHot ? FLinearColor(0.09f, 0.11f, 0.14f, 0.96f) : GCard, bSel ? FLinearColor(GAccent.R, GAccent.G, GAccent.B, 0.95f) : GEdge);
		if (bNext) MenuRect(GGreen, X, Y, 4.f, H);
		const int32 Preset = FRobotGarage::PresetIndex(D, R.Preset, R.Frame, R.Legs);
		const int32 Marks = FRobotGarage::Marks(D.Garage, R.Record);
		const float MarkH = 14.f, MarksW = Marks ? Marks * MarkH * 0.42f + 10.f : 0.f;
		const float TagW = bNext ? 96.f : 0.f;
		MenuText(FRobotDisplay::Ready(R.Name), X + 14.f, Y + 6.f, bSel ? GInk : GSoft, 19.f, 0, W - 28.f - TagW);
		if (bNext) MenuText(TEXT("NEXT MATCH"), X + W - 12.f, Y + 9.f, GGreen, 12.f, 2, TagW);
		const FString Base = D.Presets.IsValidIndex(Preset) ? D.Presets[Preset].Name : FString(TEXT("Preset missing in this build"));
		const float Ly = Y + H - GarageFont(14.f) * 1.3f - 6.f;
		MenuText(FRobotLocale::Format(TEXT("%s   |   %d matches"), *FRobotLocale::Tr(Base), R.Record.Matches), X + 14.f, Ly, GMute, 14.f, 0, W - 28.f - MarksW);
		if (Marks) DrawMarks(Marks, (X + W - 6.f - MarksW) * MU, (Ly + 2.f) * MU, MarkH * MU, GGold);
		MenuHit(X, Y, W, H, TEXT("menu_hangar_garage_sel"), I);
		Y += RowH;
	}
	if (Profile.Garage.IsEmpty())
		Y = MenuWrap(TEXT("No robots yet. A garage robot fights with exactly the numbers of the preset it is built on; its name, look, record and saved build are yours."), L + 20.f, Y + 4.f, LW - 40.f, GDim, 15.f, 19.f) + 12.f;
	const bool bRoom = Profile.Garage.Num() < Slots;
	MenuButton(L + 8.f, Y + 4.f, LW - 16.f, 44.f, bRoom ? TEXT("New robot") : TEXT("The garage is full"), TEXT("menu_hangar_garage_new"), 0, 1, false, bRoom && !FRobotRewards::Blocked(), 18.f);
	MenuWrap(TEXT("A new robot is built on the robot chosen for the match. Every frame is open to every pilot."), L + 20.f, Y + 58.f, LW - 40.f, GDim, 14.f, 18.f);

	// ---- the selected robot
	const float MX = L + LW + 18.f, MW = 660.f, MY = 104.f, Pad = 20.f, Inner = MW - Pad * 2.f;
	MenuPanel(MX, MY, MW, Bottom - MY, GFill, GEdge);
	MenuRect(GAccent, MX, MY, MW, 4.f);
	const int32 Sel = FRobotGarage::Find(Profile, GarageSel);
	float My = MY + 16.f;
	if (Sel == INDEX_NONE)
	{
		MenuText(TEXT("GARAGE"), MX + Pad, My, GInk, 28.f, 0, Inner);
		My += GarageFont(28.f) * 1.5f;
		MenuWrap(TEXT("Build a robot of your own: give it a name and a look, and it keeps a record of every match it flies. Online, the other pilots see its name and look."), MX + Pad, My, Inner, GMute, 16.f, 21.f);
	}
	else
	{
		const FRobotGarageRobot& R = Profile.Garage[Sel];
		const int32 Preset = FRobotGarage::PresetIndex(D, R.Preset, R.Frame, R.Legs);
		// name
		if (TypingFor(this))
		{
			const float Bh = 46.f, Bw = Inner - 232.f;
			MenuPanel(MX + Pad, My, Bw, Bh, FLinearColor(0.08f, 0.1f, 0.12f, 0.96f), GAccent);
			const bool bBlink = FMath::Frac(Now * 1.6) < 0.5;
			MenuText(FRobotDisplay::Ready(GTyping->Text + (bBlink ? TEXT("|") : TEXT(""))), MX + Pad + 12.f, My + (Bh - GarageFont(22.f) * 1.12f) * 0.5f, GInk, 22.f, 0, Bw - 24.f);
			MenuButton(MX + Pad + Bw + 10.f, My, 106.f, Bh, TEXT("Save"), TEXT("menu_hangar_garage_name_ok"), 0, 1, false, true, 17.f);
			MenuButton(MX + Pad + Bw + 126.f, My, 106.f, Bh, TEXT("Cancel"), TEXT("menu_hangar_garage_name_cancel"), 0, 0, false, true, 17.f);
			My += Bh + 6.f;
			MenuText(FRobotLocale::Format(TEXT("Up to %d letters. Enter saves, Esc cancels."), FRobotGarage::NameLength(D)), MX + Pad, My, GDim, 14.f, 0, Inner);
			My += GarageFont(14.f) * 1.6f;
		}
		else
		{
			MenuText(FRobotDisplay::Ready(R.Name), MX + Pad, My, GInk, 28.f, 0, Inner - 160.f);
			MenuButton(MX + MW - Pad - 150.f, My + 2.f, 150.f, 38.f, TEXT("Rename"), TEXT("menu_hangar_garage_name"), 0, 0, false, !FRobotRewards::Blocked(), 16.f);
			My += FMath::Max(GarageFont(28.f) * 1.3f, 46.f);
		}

		// the preset it is built on
		const float Lw = 170.f, Sx = MX + Pad + Lw, Sw = Inner - Lw, Arrow = 40.f;
		MenuText(TEXT("BUILT ON"), MX + Pad, My + 11.f, GMute, 15.f, 0, Lw - 10.f);
		MenuButton(Sx, My, Arrow, 40.f, TEXT("<"), TEXT("menu_hangar_garage_base"), -1, 0, false, true, 20.f);
		MenuButton(Sx + Sw - Arrow, My, Arrow, 40.f, TEXT(">"), TEXT("menu_hangar_garage_base"), 1, 0, false, true, 20.f);
		MenuText(D.Presets.IsValidIndex(Preset) ? D.Presets[Preset].Name : FString(TEXT("Preset missing in this build")), Sx + Sw * 0.5f, My + 9.f, GInk, 19.f, 1, Sw - Arrow * 2.f - 16.f);
		My += 48.f;
		if (D.Presets.IsValidIndex(Preset))
		{
			const FRobotLoadout& Lo = D.Presets[Preset].Loadout;
			const FChassisDef* Ch = D.Chassis.Find(Lo.Chassis);
			const FLegsDef* Lg = D.Legs.Find(Lo.Legs);
			MenuText(FRobotLocale::Format(TEXT("Frame: %s   |   Legs: %s"), *FRobotLocale::Tr(Ch ? Ch->Name : Lo.Chassis), *FRobotLocale::Tr(Lg ? Lg->Name : Lo.Legs)), MX + Pad, My, GMute, 15.f, 0, Inner);
			My += GarageFont(15.f) * 1.45f;
		}
		My = MenuWrap(TEXT("It fights with this preset's frame, legs and guns on basic gear, exactly like anyone who picks the preset."), MX + Pad, My, Inner, GDim, 14.f, 18.f) + 12.f;

		// record
		const FGarageRules& Rules = D.Garage;
		const int32 Marks = FRobotGarage::Marks(Rules, R.Record);
		MenuText(TEXT("ROBOT RECORD"), MX + Pad, My, GMute, 15.f, 0, Inner);
		My += GarageFont(15.f) * 1.5f;
		MenuText(FRobotLocale::Format(TEXT("%d matches   |   %d wins   |   %d kills   |   %d parts destroyed"), R.Record.Matches, R.Record.Wins, R.Record.Kills, R.Record.Parts), MX + Pad, My, GInk, 17.f, 0, Inner);
		My += GarageFont(17.f) * 1.45f;
		const FRobotDisplay MarkLine = FRobotLocale::Format(TEXT("%s damage dealt   |   marks: %d / %d, one for every %d kills"), *Num(R.Record.Damage), Marks, FMath::Max(0, Rules.MaxMarks), FMath::Max(1, Rules.KillsPerMark));
		MenuText(MarkLine, MX + Pad, My, GMute, 15.f, 0, Inner - 90.f);
		if (Marks) DrawMarks(Marks, (MX + MW - Pad - 84.f) * MU, (My + 2.f) * MU, 15.f * MU, GGold);
		My += GarageFont(15.f) * 1.8f;

		// look
		MenuText(TEXT("LOOK"), MX + Pad, My, GMute, 15.f, 0, 170.f);
		MenuText(TEXT("Banner and title are the pilot's and go on every robot."), MX + MW - Pad, My + 1.f, GDim, 13.f, 2, Inner - 180.f);
		My += GarageFont(15.f) * 1.5f;
		const TArray<FLookSlot> Looks = LookSlots(D, Preset);
		const float Rh = 38.f, LabelW = 210.f, Vx = MX + Pad + LabelW, Vw = Inner - LabelW;
		for (int32 I = 0; I < Looks.Num(); ++I)
		{
			const FLookSlot& Slot = Looks[I];
			const FString WornId = R.Look.FindRef(Slot.Slot);
			const FCosmeticItem* Item = FRobotCosmetics::Find(D, WornId);
			const bool bWearable = Item && FRobotCosmetics::Fits(D, *Item, Slot.Kind, Slot.Target) && FRobotCosmetics::Owned(D, Profile, *Item, Slot.Target, FRobotCosmetics::Store());
			MenuText(Slot.bReady ? FRobotDisplay::Ready(Slot.Label) : FRobotDisplay(Slot.Label), MX + Pad, My + 9.f, GSoft, 16.f, 0, LabelW - 12.f);
			MenuButton(Vx, My, 36.f, Rh - 4.f, TEXT("<"), TEXT("menu_hangar_garage_look"), I * 2, 0, false, true, 18.f);
			MenuButton(Vx + Vw - 36.f, My, 36.f, Rh - 4.f, TEXT(">"), TEXT("menu_hangar_garage_look"), I * 2 + 1, 0, false, true, 18.f);
			const FString Value = bWearable ? Item->Name : FString(TEXT("None"));
			MenuText(Value, Vx + Vw * 0.5f, My + 8.f, bWearable ? GInk : GMute, 16.f, 1, Vw - 88.f);
			My += Rh;
		}
		My += 10.f;

		// the saved build
		const float By = Bottom - 58.f;
		MenuText(TEXT("SAVED BUILD"), MX + Pad, My, GMute, 15.f, 0, 260.f);
		MenuText(TEXT("for the war shop on the large maps"), MX + MW - Pad, My + 1.f, GDim, 13.f, 2, Inner - 270.f);
		My += GarageFont(15.f) * 1.5f;
		const float ButtonsY = By - 54.f;
		if (R.Build.IsEmpty())
			MenuWrap(TEXT("No build saved. After a war on a large map, save the purchases you made there: the shop then points at the next one, and you still buy every step yourself."), MX + Pad, My, Inner, GDim, 14.f, 18.f);
		else
		{
			const float LineH = GarageFont(14.f) * 1.35f, ColW = (Inner - 16.f) * 0.5f;
			const int32 PerCol = FMath::Max(1, FMath::FloorToInt((ButtonsY - 8.f - GarageFont(15.f) * 1.5f - My) / LineH)); // a line is kept for the note
			const int32 Shown = FMath::Min(R.Build.Num(), PerCol * 2);
			for (int32 I = 0; I < Shown; ++I)
			{
				FRobotBuildStep Step;
				const FString Line = FRobotGarage::ParseStep(R.Build[I], Step) ? FRobotGarage::Describe(D, Step) : R.Build[I];
				const bool bLast = I == Shown - 1 && Shown < R.Build.Num();
				const FRobotDisplay Text = bLast ? FRobotLocale::Format(TEXT("+%d more"), R.Build.Num() - Shown + 1) : FRobotDisplay::Ready(FString::Printf(TEXT("%d. %s"), I + 1, *Line));
				MenuText(Text, MX + Pad + (I / PerCol) * (ColW + 16.f), My + (I % PerCol) * LineH, bLast ? GDim : GSoft, 14.f, 0, ColW);
			}
		}
		const int32 Last = FRobotGarage::LastPurchases().Num();
		MenuButton(MX + Pad, ButtonsY, Inner * 0.62f, 40.f, Last ? FRobotLocale::Source(TEXT("Save last war's purchases (%d)"), Last) : FString(TEXT("No war purchases to save yet")), TEXT("menu_hangar_garage_savebuild"), 0, 0, false, Last > 0, 15.f);
		MenuButton(MX + Pad + Inner * 0.62f + 10.f, ButtonsY, Inner * 0.38f - 10.f, 40.f, TEXT("Clear build"), TEXT("menu_hangar_garage_clearbuild"), 0, 2, false, R.Build.Num() > 0, 15.f);

		// fly it, or delete it
		const bool bNext = NextRobot == R.Id, bAsk = Now - GarageDeleteAsk < 4.;
		MenuButton(MX + Pad, By, 330.f, 44.f, bNext ? TEXT("Flies in your next match") : TEXT("Fly it in the next match"), TEXT("menu_hangar_garage_use"), 0, 1, false, !bNext && D.Presets.IsValidIndex(Preset), 17.f);
		MenuButton(MX + MW - Pad - 230.f, By, 230.f, 44.f, bAsk ? TEXT("Sure? Click again") : TEXT("Delete robot"), TEXT("menu_hangar_garage_delete"), 0, bAsk ? 1 : 2, false, !FRobotRewards::Blocked(), 16.f);
	}
	if (Now - GarageNoteAt < 4. && !GarageNote.IsEmpty()) MenuText(GarageNote, MX + MW * 0.5f, Bottom - 58.f - 54.f - GarageFont(15.f) * 1.4f, GAccent, 15.f, 1, Inner);

	// ---- the robot on show
	const float RX = MX + MW + 18.f, RW = MDW - 64.f - RX;
	if (RW > 160.f)
		MenuWrap(Sel == INDEX_NONE ? TEXT("The robot on show is the one chosen for the match.") : TEXT("The robot on show is this robot, in its own look."), RX, 110.f, RW, GMute, 15.f, 19.f);
	G->MenuShowTeam = 0;
	G->MenuCamShift = 0.31f;
}
