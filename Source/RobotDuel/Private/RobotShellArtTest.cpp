// Sculpted lobbed rounds (RobotShellShapes.h, RobotShellArt.cpp) and the spectator's view outline on the minimap
// (RobotMinimapView.h): every catalogue shell wears the model meant for it, the models are whole and sized like the
// old rounds, a client's copy of a round picks the same model, and the view outline lands where the camera looks.
#include "RobotDuelData.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotShellArt.h"
#include "RobotShellShapes.h"
#include "RobotMinimapView.h"
#include "Engine/StaticMesh.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotShellModelsTest, "RobotDuel.Shells.Models", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotShellModelsTest::RunTest(const FString&)
{
	using RDShell::EModel;
	FString Json;
	FRobotDuelData D;
	if (!TestTrue(TEXT("data file reads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json"))) && FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;

	// every catalogue shell, by the weapon definition alone (what a client's copy of the round knows)
	const TPair<const TCHAR*, EModel> Want[] = {
		{ TEXT("grenade"), EModel::Grenade }, { TEXT("cluster"), EModel::Cluster }, { TEXT("firebomb"), EModel::Firebomb }, { TEXT("carpet"), EModel::Carpet },
		{ TEXT("mortar"), EModel::Mortar }, { TEXT("heavyMortar"), EModel::HeavyMortar }, { TEXT("thunder"), EModel::Thunder }, { TEXT("earthshaker"), EModel::Earthshaker } };
	for (const TPair<const TCHAR*, EModel>& W : Want)
	{
		const FWeaponDef* Def = D.Weapons.Find(W.Key);
		if (!TestNotNull(*FString::Printf(TEXT("%s is in the catalogue"), W.Key), Def)) continue;
		TestEqual(*FString::Printf(TEXT("%s wears the %s model"), W.Key, UTF8_TO_TCHAR(RDShell::Name(W.Value))), RobotShellArt::ModelFor(*Def, NAME_None), int32(W.Value));
	}
	int32 Shells = 0;
	for (const TPair<FString, FWeaponDef>& KV : D.Weapons)
		if (KV.Value.Kind == TEXT("shell")) { ++Shells; TestTrue(*FString::Printf(TEXT("%s has a model"), *KV.Key), RobotShellArt::ModelFor(KV.Value, NAME_None) >= 0); }
	TestTrue(TEXT("the catalogue has shells to dress"), Shells >= 8);
	// a bomblet as the server makes it (the carrier's definition, slow) and as a client hears of it (no weapon key)
	FWeaponDef Bomblet = D.Weapons.FindChecked(TEXT("cluster"));
	Bomblet.Speed = 9.f; Bomblet.bHasCluster = false; Bomblet.Range = 18.f;
	TestEqual(TEXT("a bomblet is a bomblet on the server"), RobotShellArt::ModelFor(Bomblet, TEXT("cluster_bomblet")), int32(EModel::Bomblet));
	TestEqual(TEXT("a bomblet is a bomblet on a client"), RobotShellArt::ModelFor(Bomblet, NAME_None), int32(EModel::Bomblet));
	FWeaponDef Barrage; Barrage.Kind = TEXT("shell"); Barrage.Speed = 48.f; Barrage.Splash = 6.f;
	TestEqual(TEXT("the barrage superpower fires artillery shells"), RobotShellArt::ModelFor(Barrage, NAME_None), int32(EModel::Barrage));
	FWeaponDef Bullet = D.Weapons.FindChecked(TEXT("mg"));
	TestEqual(TEXT("a bullet wears no shell"), RobotShellArt::ModelFor(Bullet, NAME_None), -1);

	// the models: whole, round, sized like the rounds they replace, nose forward
	for (int32 M = 0; M < int32(EModel::Count); ++M)
	{
		const RDShell::Shell S = RDShell::Build(EModel(M));
		const FString Name = UTF8_TO_TCHAR(RDShell::Name(EModel(M)));
		size_t Tris = 0;
		for (const RDCore::Kit& K : S.L) Tris += K.T.size();
		TestTrue(*FString::Printf(TEXT("%s has real detail (%d triangles)"), *Name, int32(Tris)), Tris >= 800 && Tris <= 20000);
		TestTrue(*(Name + TEXT(" has paint, steel and a dark part")), !S.L[RDShell::Paint].T.empty() && !S.L[RDShell::Steel].T.empty() && !S.L[RDShell::Dark].T.empty());
		const double Len = S.Front - S.Back;
		const bool bBomblet = EModel(M) == EModel::Bomblet, bGrenade = M <= int32(EModel::Carpet);
		TestTrue(*FString::Printf(TEXT("%s is the size of its round (%.2f m long, %.2f m radius)"), *Name, Len, S.Radius),
			bBomblet ? (Len > 0.1 && Len < 0.25 && S.Radius < 0.05) : bGrenade ? (Len > 0.35 && Len < 0.65 && S.Radius > 0.08 && S.Radius < 0.12) : (Len > 0.7 && Len < 1.3 && S.Radius > 0.1 && S.Radius < 0.2));
		bool bFinite = true, bNormals = true;
		double MaxX = -1e9;
		for (const RDCore::Kit& K : S.L)
			for (const RDCore::Tri& T : K.T)
				for (int32 V = 0; V < 3; ++V)
				{
					bFinite &= FMath::IsFinite(T.P[V].X) && FMath::IsFinite(T.P[V].Y) && FMath::IsFinite(T.P[V].Z);
					bNormals &= FMath::Abs(RDCore::Len(T.N[V]) - 1.0) < 1e-3;
					MaxX = FMath::Max(MaxX, T.P[V].X);
				}
		TestTrue(*(Name + TEXT(" has finite points and unit normals")), bFinite && bNormals);
		TestTrue(*(Name + TEXT(" ends at its nose")), FMath::Abs(MaxX - S.Front) < 0.02);
		TestTrue(*(Name + TEXT(" turns in flight")), S.Spin > 0);
		// the engine meshes build, and are shared
		UStaticMesh* Body = RobotShellArt::LayerMesh(M, RDShell::Paint);
		TestNotNull(*(Name + TEXT(" paint layer becomes a static mesh")), Body);
		TestTrue(*(Name + TEXT(" meshes are built once and shared")), Body == RobotShellArt::LayerMesh(M, RDShell::Paint));
		if (Body) TestTrue(*(Name + TEXT(" mesh is the model's size")), FMath::Abs(Body->GetBoundingBox().GetSize().Y - S.Radius * 2 * RD_M) < 3.f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotMinimapViewTest, "RobotDuel.Hud.MinimapView", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotMinimapViewTest::RunTest(const FString&)
{
	using namespace RobotMinimapView;
	FVector2D G[4];
	// straight down from 100 m with a 90 degree, 16:9 view: a 200 m by 112.5 m rectangle under the camera
	TestEqual(TEXT("looking down, all four corners meet the ground"), Footprint(FVector(1000, 2000, 10000), FRotator(-90, 0, 0), 90.f, 16.f / 9.f, 0.f, 1.e6f, G), 4);
	const FBox2D Down(G, 4);
	TestTrue(TEXT("looking down, the view is centred under the camera"), Down.GetCenter().Equals(FVector2D(1000, 2000), 1.f));
	const FVector2D Size = Down.GetSize();
	TestTrue(*FString::Printf(TEXT("looking down, the view is 112.5 m along the heading and 200 m across (%.0f x %.0f cm)"), Size.X, Size.Y), FMath::IsNearlyEqual(Size.X, 11250.0, 5.0) && FMath::IsNearlyEqual(Size.Y, 20000.0, 5.0));
	// tilted 40 degrees down, heading +Y: a trapezoid, its far edge (top of the screen) wider and further away
	TestEqual(TEXT("tilted, all four corners meet the ground"), Footprint(FVector(0, 0, 3000), FRotator(-40, 90, 0), 70.f, 16.f / 9.f, 0.f, 1.e6f, G), 4);
	const double Far = (G[0].Y + G[1].Y) * 0.5, Near = (G[2].Y + G[3].Y) * 0.5;
	TestTrue(TEXT("tilted, the top of the screen is further ahead than the bottom"), Far > Near && Near > 0.0);
	TestTrue(TEXT("tilted, the far edge is wider than the near one"), FVector2D::Distance(G[0], G[1]) > FVector2D::Distance(G[2], G[3]));
	TestTrue(TEXT("tilted, screen left is the camera's left (heading +Y: left is +X)"), G[0].X > G[1].X && G[3].X > G[2].X);
	// level with the horizon: the top corners never meet the ground and stop at the limit
	TestEqual(TEXT("level view: only the lower corners meet the ground"), Footprint(FVector(0, 0, 500), FRotator(-10, 0, 0), 90.f, 16.f / 9.f, 0.f, 20000.f, G), 2);
	TestTrue(TEXT("level view: the upper corners stop at the distance limit"), FMath::IsNearlyEqual(G[0].Size(), 20000.0, 1.0) && FMath::IsNearlyEqual(G[1].Size(), 20000.0, 1.0));
	// clipping to the minimap square
	const FBox2D Box(FVector2D(0, 0), FVector2D(100, 100));
	FVector2D A(-50, 50), B(150, 50);
	TestTrue(TEXT("a line across the minimap is kept"), ClipSegment(A, B, Box) && A.Equals(FVector2D(0, 50), .01f) && B.Equals(FVector2D(100, 50), .01f));
	A = FVector2D(-50, -50); B = FVector2D(-10, 150);
	TestFalse(TEXT("a line beside the minimap is dropped"), ClipSegment(A, B, Box));
	A = FVector2D(-200, 0); B = FVector2D(200, 0);
	TestTrue(TEXT("a line through the round map is cut at its rim"), ClipSegmentToDisc(A, B, FVector2D(0, 0), 100.0) && A.Equals(FVector2D(-100, 0), .01f) && B.Equals(FVector2D(100, 0), .01f));
	A = FVector2D(-200, 150); B = FVector2D(200, 150);
	TestFalse(TEXT("a line past the round map is dropped"), ClipSegmentToDisc(A, B, FVector2D(0, 0), 100.0));
	A = FVector2D(10, 10); B = FVector2D(20, 20);
	TestTrue(TEXT("a line inside the round map is kept whole"), ClipSegmentToDisc(A, B, FVector2D(0, 0), 100.0) && A.Equals(FVector2D(10, 10), .01f) && B.Equals(FVector2D(20, 20), .01f));
	const TArray<FVector2D> Cut = ClipPolygon({ FVector2D(50, 50), FVector2D(150, 50), FVector2D(150, 150), FVector2D(50, 150) }, Box);
	TestTrue(TEXT("a view hanging off the corner is cut to the minimap"), Cut.Num() == 4 && FBox2D(Cut.GetData(), Cut.Num()).Max.Equals(FVector2D(100, 100), .01f));
	return true;
}
#endif
