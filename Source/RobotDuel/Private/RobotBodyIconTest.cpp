// The HUD robot picture (RobotBodyIconArt.h) is painted for every frame on every leg type, with every part on show.
#include "CoreMinimal.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotBodyIconArt.h"
#include "RobotDuelTypes.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotBodyIconTest, "RobotDuel.HUD.BodyPicture", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotBodyIconTest::RunTest(const FString&)
{
	using namespace RobotBodyIcon;
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	TestEqual(TEXT("frames"), D.Chassis.Num(), 13);
	TestEqual(TEXT("leg types"), D.Legs.Num(), 5);

	constexpr int32 Size = 96;
	TArray<uint8> Pixels;
	Pixels.SetNumZeroed(Size * Grid * Size * Grid * 4);
	const TCHAR* Names[] = { TEXT("cockpit"), TEXT("torso"), TEXT("left arm"), TEXT("right arm"), TEXT("left leg"), TEXT("right leg") };
	for (const auto& Frame : D.Chassis)
		for (const auto& Legs : D.Legs)
		{
			const FChassisDef& Ch = Frame.Value;
			const FTCHARToUTF8 Id(*Frame.Key), LegId(*Legs.Key), Style(*Ch.CockpitStyle);
			FSpec Spec;
			Spec.Chassis = Id.Get(); Spec.Legs = LegId.Get(); Spec.CockpitStyle = Style.Get();
			Spec.W = Ch.Size.W; Spec.H = Ch.Size.H; Spec.D = Ch.Size.D; Spec.Hip = Ch.Hip * Legs.Value.HipMult; Spec.ArmScale = Ch.ArmScale;
			Spec.PlateCols = Ch.PlateCols; Spec.PlateRows = Ch.PlateRows;
			Spec.Guns[0] = EGun::Bullet; Spec.Guns[1] = EGun::Rocket;
			if (Ch.Slots.Contains(TEXT("shoulderL"))) Spec.Guns[2] = EGun::Rail;
			if (Ch.Slots.Contains(TEXT("shoulderR"))) Spec.Guns[3] = EGun::Shell;
			const FIcon Icon = Paint(Spec, Size, Pixels.GetData(), Size * Grid * 4);
			const FString Robot = Frame.Key + TEXT(" on ") + Legs.Key;
			for (int32 P = Cockpit; P <= LegR; ++P)
			{
				const FPartInfo& Part = Icon.Parts[P];
				TestTrue(Robot + TEXT(": ") + Names[P] + TEXT(" is drawn"), Part.bVisible && Part.X1 - Part.X0 > 0.03f && Part.Y1 - Part.Y0 > 0.02f);
			}
			TestTrue(Robot + TEXT(": guns are drawn"), Icon.Parts[GunArmL].bVisible && Icon.Parts[GunArmR].bVisible);
			TestEqual(Robot + TEXT(": left shoulder gun"), Icon.Parts[GunShoulderL].bVisible, Spec.Guns[2] != EGun::None);
			TestEqual(Robot + TEXT(": right shoulder gun"), Icon.Parts[GunShoulderR].bVisible, Spec.Guns[3] != EGun::None);
			TestTrue(Robot + TEXT(": the torso has room for its hit points"), Icon.Parts[Torso].LabelW >= 0.1f);
			// the pilot's view: the left arm and leg sit on the left of the picture
			TestTrue(Robot + TEXT(": left is on the left"), Icon.Parts[ArmL].X0 < Icon.Parts[ArmR].X0 && Icon.Parts[LegL].X0 < Icon.Parts[LegR].X0);
			// the robot fills the picture: something touches near both the top and the bottom edge
			float Top = 1.f, Bottom = 0.f;
			for (const FPartInfo& Part : Icon.Parts) if (Part.bVisible) { Top = FMath::Min(Top, Part.Y0); Bottom = FMath::Max(Bottom, Part.Y1); }
			TestTrue(Robot + TEXT(": fills the picture"), Top < 0.08f && Bottom > 0.92f);
		}
	return true;
}
#endif
