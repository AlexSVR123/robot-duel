// Sculpted guns, checked without a picture: every weapon in the data file gets a sound model whose muzzle is where
// the game fires from, within the geometry budget, with something to hit.
#include "RobotGunShapes.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotDuelData.h"
#include "RobotDuelTypes.h"
#include "RobotGunWear.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotGunShapesTest, "RobotDuel.Guns.Sculpted", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotGunShapesTest::RunTest(const FString&)
{
	FRobotDuelData D;
	FString Json;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	TestTrue(TEXT("the game has weapons to model"), D.Weapons.Num() >= 60);
	// the muzzle distances the rest of the game is built on (recoil, heat, shell ejection, the cockpit fit test)
	TestEqual(TEXT("bullet guns fire from 1.75 m"), RDGun::Front("bullet"), 1.75);
	TestEqual(TEXT("rocket pods fire from 0.98 m"), RDGun::Front("rocket"), 0.98);
	TestEqual(TEXT("cannons and mortars fire from 1.83 m"), RDGun::Front("shell"), 1.83);
	TestEqual(TEXT("rail guns fire from 2 m"), RDGun::Front("rail"), 2.0);
	TestEqual(TEXT("flamethrowers fire from 1.29 m"), RDGun::Front("flame"), 1.29);
	TestEqual(TEXT("energy guns fire from 1.32 m"), RDGun::Front("plasma"), 1.32);
	int32 Spinning = 0;
	for (const TPair<FString, FWeaponDef>& Entry : D.Weapons)
	{
		const FWeaponDef& W = Entry.Value;
		RDGun::Spec S;
		S.Kind = TCHAR_TO_UTF8(*W.Kind); S.Id = TCHAR_TO_UTF8(*Entry.Key); S.Fx = TCHAR_TO_UTF8(*W.Fx);
		S.Damage = W.Damage; S.FireRate = W.FireRate; S.Range = W.Range; S.Pellets = W.Pellets; S.Salvo = W.Salvo; S.FuseTier = W.FuseTier;
		const RDGun::Gun G = RDGun::Build(S);
		const RDCore::Kit* Layers[] = { &G.Barrel, &G.Body, &G.Dark, &G.Steel, &G.Accent, &G.Glow, &G.SpinBarrel, &G.SpinSteel };
		size_t Triangles = 0;
		bool bFinite = true;
		double MaxX = -1e9, MinX = 1e9, MaxSide = 0;
		for (int32 L = 0; L < 8; ++L)
		{
			const double Shift = L >= 6 ? G.SpinX : 0.0; // the turning cluster is modelled about its pivot
			Triangles += Layers[L]->T.size();
			for (const RDCore::Tri& T : Layers[L]->T)
				for (const RDCore::V3& P : T.P)
				{
					bFinite &= std::isfinite(P.X) && std::isfinite(P.Y) && std::isfinite(P.Z);
					MaxX = FMath::Max(MaxX, P.X + Shift); MinX = FMath::Min(MinX, P.X + Shift);
					MaxSide = FMath::Max3(MaxSide, FMath::Abs(P.Y), FMath::Abs(P.Z));
				}
			for (const RDCore::Tri& T : Layers[L]->T)
				for (const RDCore::V3& N : T.N) bFinite &= FMath::IsNearlyEqual(RDCore::Len(N), 1.0, 0.01);
		}
		const FString Name = Entry.Key;
		TestTrue(*FString::Printf(TEXT("%s: every point and normal is sound"), *Name), bFinite);
		TestTrue(*FString::Printf(TEXT("%s: detailed but within budget (%d triangles)"), *Name, int32(Triangles)), Triangles >= 2500 && Triangles <= 16000);
		TestTrue(*FString::Printf(TEXT("%s: the model ends at the muzzle the game fires from (%.3f against %.3f)"), *Name, MaxX, G.Front), FMath::Abs(MaxX - G.Front) < 0.012);
		TestTrue(*FString::Printf(TEXT("%s: the breech stays on the mount (%.2f m behind it)"), *Name, -MinX), MinX > -0.3);
		TestTrue(*FString::Printf(TEXT("%s: slim enough to clear the arm and the cockpit (%.2f m off the bore)"), *Name, MaxSide), MaxSide < 0.48);
		TestTrue(*FString::Printf(TEXT("%s: has a barrel, a housing, dark and bright metal and lit parts"), *Name),
			!G.Body.T.empty() && !G.Dark.T.empty() && !G.Steel.T.empty() && !G.Glow.T.empty() && (!G.Barrel.T.empty() || !G.SpinBarrel.T.empty()));
		TestTrue(*FString::Printf(TEXT("%s: something to hit, in a handful of boxes"), *Name), G.Body.Boxes.size() + G.Barrel.Boxes.size() + G.SpinBarrel.Boxes.size() >= 1 && G.Dark.Boxes.empty() && G.Steel.Boxes.empty() && G.Glow.Boxes.empty());
		if (G.bSpin) { ++Spinning; TestTrue(*FString::Printf(TEXT("%s: the turning cluster has barrels"), *Name), !G.SpinBarrel.T.empty()); }
	}
	TestTrue(TEXT("rotary guns turn their barrels"), Spinning >= 5);
	return true;
}

// How used a gun looks (RobotGunWear.cpp): a gun just bought is clean but not perfect, a long career shows, and every
// weapon in the data file sooted a little by each shot, the heavy ones more.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotGunWearTest, "RobotDuel.Guns.Wear", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotGunWearTest::RunTest(const FString&)
{
	const float Fresh = FRobotGunWear::CareerWear(0), Veteran = FRobotGunWear::CareerWear(150000);
	TestTrue(*FString::Printf(TEXT("a gun just bought is nearly clean, never perfect (%.3f)"), Fresh), Fresh >= 0.04f && Fresh <= 0.1f);
	TestTrue(*FString::Printf(TEXT("a gun at top mastery is well worn (%.3f)"), Veteran), Veteran >= 0.5f && Veteran <= 0.7f);
	TestEqual(TEXT("negative points read as none"), FRobotGunWear::CareerWear(-50), Fresh);
	bool bRises = true; float Last = Fresh;
	for (int64 P : { 2000, 8000, 25000, 60000, 150000, 1000000 }) { const float Now = FRobotGunWear::CareerWear(P); bRises &= Now > Last && Now < 0.7f; Last = Now; }
	TestTrue(TEXT("wear grows with the gun's mastery points and levels off"), bRises);

	FRobotDuelData D;
	FString Json;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	TestTrue(TEXT("the data file has weapons"), D.Weapons.Num() > 0);
	for (const TPair<FString, FWeaponDef>& Entry : D.Weapons)
	{
		const float S = FRobotGunWear::SootPerShot(Entry.Value);
		TestTrue(*FString::Printf(TEXT("%s (%s): each shot leaves a little soot (%.4f)"), *Entry.Key, *Entry.Value.Kind, S), S > 0.f && S < 0.05f);
	}
	FWeaponDef Mg, Shell; Mg.Kind = TEXT("bullet"); Mg.Damage = 8.f; Shell.Kind = TEXT("shell"); Shell.Damage = 60.f;
	TestTrue(TEXT("a cannon shell soots more than a machine-gun round"), FRobotGunWear::SootPerShot(Shell) > FRobotGunWear::SootPerShot(Mg));
	return true;
}
#endif
