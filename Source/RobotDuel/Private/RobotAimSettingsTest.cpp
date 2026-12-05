#include "RobotVideoSettings.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "GameFramework/InputSettings.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotAimSettingsBindingTest, "RobotDuel.PartLock.SettingsBindings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotAimSettingsBindingTest::RunTest(const FString&)
{
	const FRobotVideo Previous = FRobotVideo::Get();
	ON_SCOPE_EXIT { FRobotVideo::Get() = Previous; };
	FRobotVideo::Get() = FRobotVideo();
	TestTrue(TEXT("auto aim and automatic acquisition are opt-in"),
		!FRobotVideo::Get().bPartLock && !FRobotVideo::Get().bPartLockAlways);
	// The drop target key is optional and starts unassigned (an invalid key).
	const FKey Defaults[] = {EKeys::Y,EKeys::Q,EKeys::E,FKey(),EKeys::R,EKeys::T,EKeys::F,EKeys::G,
		EKeys::C,EKeys::V,EKeys::J,EKeys::K,EKeys::N,EKeys::B};
	static_assert(UE_ARRAY_COUNT(Defaults) == FRobotVideo::BindingCount(), "All controls need defaults");
	TSet<FKey> Seen;
	for (int32 Index=0; Index<FRobotVideo::BindingCount(); ++Index)
	{
		const auto Binding=ERobotAimBinding(Index);
		if (FRobotVideo::IsOptionalBinding(Binding))
		{
			TestTrue(FString::Printf(TEXT("optional control starts unassigned: %s"), *FRobotVideo::BindingName(Binding)),
				!FRobotVideo::BindingKey(Binding).IsValid() && FRobotVideo::BindingValue(Binding)==TEXT("Not set"));
			continue;
		}
		TestTrue(FString::Printf(TEXT("default control is correct and available: %s"), *FRobotVideo::BindingName(Binding)),
			FRobotVideo::BindingKey(Binding)==Defaults[Index]
			&& FRobotVideo::IsAllowedAimKey(Defaults[Index],Binding) && !Seen.Contains(Defaults[Index]));
		Seen.Add(Defaults[Index]);
	}
	TestTrue(TEXT("only the drop target key is optional"),
		FRobotVideo::IsOptionalBinding(ERobotAimBinding::Dismount) && !FRobotVideo::IsOptionalBinding(ERobotAimBinding::Activate)
		&& !FRobotVideo::IsOptionalBinding(ERobotAimBinding::Shop));
	TestFalse(TEXT("a required control cannot be cleared"),FRobotVideo::ClearAimKey(ERobotAimBinding::Activate));
	TestEqual(TEXT("main settings keep their rows: the original 22, the announcer and zoom levels"),FRobotVideo::MainRowCount(),24);
	TestEqual(TEXT("the controls subpage covers mode, fourteen bindings and three sliders"),FRobotVideo::AimRowCount(),18);
	{
		ERobotAimBinding First=ERobotAimBinding::Shop, Last=ERobotAimBinding::Activate, Unused=ERobotAimBinding::Activate;
		TestTrue(TEXT("the first and last key rows are the first and last bindings"),
			FRobotVideo::AimRowBinding(1,First) && First==ERobotAimBinding::Activate
			&& FRobotVideo::AimRowBinding(FRobotVideo::BindingCount(),Last) && Last==ERobotAimBinding::Shop);
		TestTrue(TEXT("mode and slider rows are not key rows"),
			!FRobotVideo::AimRowBinding(0,Unused) && !FRobotVideo::AimRowBinding(FRobotVideo::BindingCount()+1,Unused)
			&& !FRobotVideo::AimRowBinding(FRobotVideo::AimRowCount(),Unused));
		TestTrue(TEXT("mode first, then part switch, release and lock-on radius"),
			FRobotVideo::AimRowSetting(0)==ERobotVideoRow::PartLock
			&& FRobotVideo::AimRowSetting(FRobotVideo::BindingCount()+1)==ERobotVideoRow::PartLockSensitivity
			&& FRobotVideo::AimRowSetting(FRobotVideo::BindingCount()+2)==ERobotVideoRow::PartLockRelease
			&& FRobotVideo::AimRowSetting(FRobotVideo::BindingCount()+3)==ERobotVideoRow::PartLockRadius
			&& FRobotVideo::AimRowSetting(1)==ERobotVideoRow::Count);
		for (const ERobotVideoRow Row:{ERobotVideoRow::PartLock,ERobotVideoRow::PartLockSensitivity,ERobotVideoRow::PartLockRelease,ERobotVideoRow::PartLockRadius})
			TestTrue(TEXT("every auto aim setting has its own row"),FRobotVideo::AimRowSetting(FRobotVideo::AimRowOf(Row))==Row);
		TestEqual(TEXT("a main-page setting has no row on the auto aim page"),FRobotVideo::AimRowOf(ERobotVideoRow::Gamma),int32(INDEX_NONE));
		const FRobotVideo Fresh;
		TestTrue(TEXT("release sensitivity and lock-on radius start at 100 percent"),
			FMath::IsNearlyEqual(Fresh.PartLockReleaseSensitivity,1.f) && FMath::IsNearlyEqual(Fresh.PartLockRadius,1.f));
	}
	TestTrue(TEXT("a free keyboard key and a side mouse button may activate auto aim"),
		FRobotVideo::IsAllowedAimKey(EKeys::U,ERobotAimBinding::Activate)
		&& FRobotVideo::IsAllowedAimKey(EKeys::ThumbMouseButton,ERobotAimBinding::Activate));
	for (const FKey Key:Defaults)
		if(Key!=EKeys::Y) TestFalse(TEXT("activation cannot duplicate any other control"),
			FRobotVideo::IsAllowedAimKey(Key,ERobotAimBinding::Activate));
	for (const FKey Key:{EKeys::W,EKeys::A,EKeys::S,EKeys::D,EKeys::SpaceBar,EKeys::LeftMouseButton,
		EKeys::RightMouseButton,EKeys::MiddleMouseButton,EKeys::Escape,EKeys::O,EKeys::H,EKeys::P,EKeys::Tab,
		EKeys::M,EKeys::One,EKeys::NumPadOne,EKeys::LeftShift,EKeys::LeftControl,EKeys::LeftAlt,
		EKeys::Z,EKeys::X,EKeys::AnyKey,EKeys::Gamepad_LeftX,EKeys::MouseX})
		TestFalse(FString::Printf(TEXT("existing control or non-discrete key stays reserved: %s"),*Key.ToString()),
			FRobotVideo::IsAllowedAimKey(Key,ERobotAimBinding::Activate));
	const FName Before=FRobotVideo::Get().PartLockKeyName;
	TestFalse(TEXT("a rejected assignment reports failure"),FRobotVideo::SetAimKey(EKeys::W,ERobotAimBinding::Activate));
	TestEqual(TEXT("a rejected assignment preserves the previous key"),FRobotVideo::Get().PartLockKeyName,Before);
	FRobotVideo Candidate;
	Candidate.bPartLock=true; // Previous enabled profiles retain Hold mode; automatic acquisition remains opt-in.
	Candidate.PartLockKeyName=EKeys::U.GetFName();
	Candidate.PartLockLeftKeyName=EKeys::L.GetFName();
	Candidate.PartLockRightKeyName=EKeys::ThumbMouseButton2.GetFName();
	FRobotVideo::SanitizeAimBindings(Candidate);
	TestTrue(TEXT("valid independent saved keyboard/mouse bindings and legacy Hold mode survive normalization"),
		Candidate.PartLockKeyName==EKeys::U.GetFName()
		&& Candidate.PartLockLeftKeyName==EKeys::L.GetFName()
		&& Candidate.PartLockRightKeyName==EKeys::ThumbMouseButton2.GetFName()
		&& Candidate.bPartLock && !Candidate.bPartLockAlways);
	Candidate.ShopKeyName=Candidate.PartLockCoreKeyName;
	FRobotVideo::SanitizeAimBindings(Candidate);
	TestTrue(TEXT("duplicates between aiming and displaced controls restore a complete safe set"),
		Candidate.PartLockKeyName==EKeys::Y.GetFName() && Candidate.PartLockLeftKeyName==EKeys::Q.GetFName()
		&& Candidate.ShopKeyName==EKeys::B.GetFName() && Candidate.PartLockCoreKeyName==EKeys::T.GetFName());
	Candidate.PartLockKeyName=FName(TEXT("NotARealInputKey"));
	FRobotVideo::SanitizeAimBindings(Candidate);
	TestEqual(TEXT("unknown saved input cannot become a live binding"),Candidate.PartLockKeyName,EKeys::Y.GetFName());
	Candidate.PartLockLeftKeyName=EKeys::W.GetFName();
	FRobotVideo::SanitizeAimBindings(Candidate);
	TestEqual(TEXT("saved values cannot steal movement controls"),Candidate.PartLockLeftKeyName,EKeys::Q.GetFName());
	FRobotVideo::Get().ShopKeyName=EKeys::U.GetFName();
	TestTrue(TEXT("moving the shop key frees B for another action"),FRobotVideo::IsAllowedAimKey(EKeys::B,ERobotAimBinding::Activate));
	FRobotVideo::Get()=FRobotVideo();
	// An assigned drop target key is an ordinary binding: it owns its key. Memory only, no ini.
	FRobotVideo::Get().PartLockDismountKeyName=EKeys::ThumbMouseButton.GetFName();
	TestTrue(TEXT("an assigned drop target key is live and named"),
		FRobotVideo::BindingKey(ERobotAimBinding::Dismount)==EKeys::ThumbMouseButton
		&& FRobotVideo::BindingValue(ERobotAimBinding::Dismount)!=TEXT("Not set"));
	TestFalse(TEXT("its key cannot also hold auto aim"),FRobotVideo::IsAllowedAimKey(EKeys::ThumbMouseButton,ERobotAimBinding::Activate));
	FRobotVideo::Get()=FRobotVideo();
	FRobotVideo Optional;
	Optional.PartLockKeyName=EKeys::U.GetFName();
	Optional.PartLockDismountKeyName=FName(TEXT("NotARealInputKey"));
	FRobotVideo::SanitizeAimBindings(Optional);
	TestTrue(TEXT("an unusable saved drop target key is unassigned without resetting the other controls"),
		Optional.PartLockDismountKeyName.IsNone() && Optional.PartLockKeyName==EKeys::U.GetFName());
	Optional.PartLockDismountKeyName=EKeys::W.GetFName();
	FRobotVideo::SanitizeAimBindings(Optional);
	TestTrue(TEXT("a saved drop target key cannot steal movement either"),
		Optional.PartLockDismountKeyName.IsNone() && Optional.PartLockKeyName==EKeys::U.GetFName());
	Optional.PartLockDismountKeyName=EKeys::L.GetFName();
	FRobotVideo::SanitizeAimBindings(Optional);
	TestEqual(TEXT("a valid saved drop target key survives normalization"),Optional.PartLockDismountKeyName,EKeys::L.GetFName());
	// A future/configured action also stays safe. This changes memory only, no ini.
	UInputSettings* Input=GetMutableDefault<UInputSettings>();
	const FInputActionKeyMapping Mapping(TEXT("RobotAimSettingsBindingTest"),EKeys::U);
	const bool Existed=Input->GetActionMappings().Contains(Mapping);
	if(!Existed) Input->AddActionMapping(Mapping,false);
	ON_SCOPE_EXIT { if(!Existed) Input->RemoveActionMapping(Mapping,false); };
	TestFalse(TEXT("keys already used by a configured action are rejected"),
		FRobotVideo::IsAllowedAimKey(EKeys::U,ERobotAimBinding::Activate));
	return true;
}
#endif
