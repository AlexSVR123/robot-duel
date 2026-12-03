// Protected team service yards. Painted boundaries match the actual rectangular
// safety footprint; equipment is behind the starting lanes, outside their exits.
#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotAutumnArt.h"
#include "RobotVillageBattle.h"
#include "RobotVillageScenery.h"
#include "RobotFx.h"
#include "RobotProjectile.h"
#include "Components/StaticMeshComponent.h"
#include "Components/TextRenderComponent.h"

void ARobotArena::BuildVillageCourtyardShops(const FMapDef& Map)
{
	using namespace RobotAlesino::Battle;
	if (Map.Theme != TEXT("village") || !Enabled()) return;
	const FVector2D Half = BaseHalf();
	const FLinearColor Cyan(.25f, .68f, .78f);
	auto* Ground = ARobotVillageScenery::Get();
	auto* Pad = FRobotAutumnArt::Mat(TEXT("MI_AL_PathConcrete"));
	auto* BodyMat = Mat(TEXT("village service equipment"), FRobotSurface(FLinearColor(.2f, .24f, .23f), .3f, .84f).Detail(TEXT("Grain"), 4.f, .55f));
	auto* RoofMat = FRobotAutumnArt::Mat(TEXT("MI_AL_TowerTank"));
	if (!RoofMat) RoofMat = BodyMat;
	for (int32 Team = 0; Team < 2; ++Team)
	{
		const FVector2D Court = BaseCourt(Team), U = ToUE(Court.X, Court.Y);
		Shops.Add(U);
		const float Sign = Team == 0 ? -1.f : 1.f;
		const FLinearColor TeamColor = Team == 0 ? FLinearColor(.2f, .43f, .75f) : FLinearColor(.74f, .25f, .17f);
		if (Ground && Pad) Ground->RoadPatch(Court, 0.f, Half.X * 2.f, Half.Y * 2.f, .055f, Pad, false, .35f, .5f, .04f);
		auto At = [&](const FVector2D& P, float H)
		{
			const FVector2D XY = ToUE(P.X, P.Y); return FVector(XY.X, XY.Y, FRobotGround::Z(XY.X, XY.Y) + H * RD_M);
		};
		auto Line = [&](const FVector2D& A, const FVector2D& B, const FLinearColor& Color, float Width)
		{
			const int32 Count = FMath::Max(1, FMath::CeilToInt(FVector2D::Distance(A, B) / 2.f));
			for (int32 I = 0; I < Count; ++I)
			{
				const FVector P = At(FMath::Lerp(A, B, float(I) / Count), .09f), Q = At(FMath::Lerp(A, B, float(I + 1) / Count), .09f);
				auto* C = GlowShape(FRobotShapes::Cube(), (P + Q) * .5f, FVector((Q - P).Size() / RD_M, Width, .018f), Color, .65f);
				C->SetWorldRotation((Q - P).Rotation()); C->ComponentTags.Add(TEXT("VillageServiceBoundary"));
			}
		};
		for (float S : {-1.f, 1.f})
		{
			Line(Court + FVector2D(-Half.X, S * Half.Y), Court + FVector2D(Half.X, S * Half.Y), Cyan, .065f);
			Line(Court + FVector2D(S * Half.X, -Half.Y), Court + FVector2D(S * Half.X, Half.Y), Cyan, .065f);
			// Colored lane markers read as team logistics paint, not another capture ring.
			for (float X : {-20.f, -10.f, 0.f, 10.f, 20.f})
				Line(Court + FVector2D(X - 2.4f, S * 3.3f), Court + FVector2D(X + 2.4f, S * 3.3f), TeamColor, .12f);
		}
		for (float X : {-Half.X, Half.X}) for (float Z : {-Half.Y, Half.Y})
		{
			const FVector2D P = Court + FVector2D(X, Z);
			Piece(FRobotShapes::Cube(), nullptr, At(P, 1.25f), FRotator::ZeroRotator, FVector(.17f, .17f, 2.5f), BodyMat, false);
			GlowShape(FRobotShapes::Cube(), At(P, 2.25f), FVector(.19f, .19f, .25f), Cyan, .8f);
		}
		// Repair lockers and awnings are behind the respawn lanes. The court's
		// protection needs no colliding roof or kiosk across a playable entrance.
		for (float X : {-16.f, 16.f})
		{
			const FVector2D K = Court + FVector2D(X, Sign * 6.f);
			auto* Locker = Solid(At(K, 1.55f), FVector(2.f, 5.6f, 3.1f), 0.f, BodyMat);
			Locker->ComponentTags.Add(TEXT("VillageServiceLocker")); FRobotFx::TagSurface(Locker, TEXT("metal locker"));
			const float Base = At(K, 0.f).Z;
			auto* Roof = Piece(FRobotShapes::Cube(), nullptr, At(K, 3.35f), FRotator(0.f, 0.f, Sign * 4.f), FVector(3.3f, 8.f, .16f), RoofMat, false);
			FRobotAutumnArt::Weathering(Roof, Base, Base + 335.f, Team * .4f + .2f);
			for (float Along : {-2.f, 0.f, 2.f})
			{
				const FVector2D Panel = K + FVector2D(Along, -Sign * 1.02f);
				Piece(FRobotShapes::Cube(), nullptr, At(Panel, 1.7f), FRotator::ZeroRotator, FVector(.07f, 1.65f, 2.35f), BodyMat, false);
				GlowShape(FRobotShapes::Cube(), At(Panel, 2.65f), FVector(.08f, 1.5f, .055f), Cyan, .5f);
			}
		}
	}
}
