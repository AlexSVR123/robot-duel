#include "RobotPartLockHUD.h"
#include "RobotPartLock.h"
#include "RobotPartOutline.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotLocale.h"
#include "RobotCanvasInput.h"
#include "RobotVideoSettings.h"
#include "Camera/PlayerCameraManager.h"
#include "CanvasItem.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "PhysicsEngine/BodySetup.h"
#include "TextureResource.h"

namespace
{
	using RobotPartOutline::FPoint;
	using RobotPartOutline::FLoop;

	TAutoConsoleVariable<int32> CVarOutline(TEXT("rd.PartLock.Outline"), 2,
		TEXT("Selected part contour: 0 off, 1 one box per mesh, 2 follow each mesh's hit shapes where it has them."));

	/** Hit shapes of one mesh that take part in the contour, largest first. Small ones add noise, not shape. */
	constexpr int32 MaxShapesPerMesh = 16;
	constexpr int32 MaxPieces = 72;
	/** Occlusion traces per frame, the same order as the older span-by-span contour. */
	constexpr int32 MaxContourPoints = 160;

	bool ProjectCanvas(const UCanvas& Canvas,const ARobotPlayerController& PC,const FVector& World,FVector2D& Screen)
	{
		FRobotCanvasInput Mapping;
		Mapping.Capture(const_cast<ARobotPlayerController*>(&PC),&Canvas);
		FVector2D ViewportPoint;
		return PC.ProjectWorldLocationToScreen(World,ViewportPoint,false) && Mapping.Map(ViewportPoint,Screen);
	}

	/** One capture of the view per contour. Points may land outside the canvas: the shape is kept whole and clipped when drawn. */
	struct FContourView
	{
		const ARobotPlayerController* PC = nullptr;
		FVector2D Origin = FVector2D::ZeroVector;
		FVector Eye = FVector::ZeroVector, Forward = FVector::ForwardVector;
		bool Project(const FVector& World, FVector2D& Screen) const
		{
			// A point behind the eye projects mirrored, so its piece is left out as a whole.
			if (FVector::DotProduct(World - Eye, Forward) < 10.) return false;
			FVector2D ViewportPoint;
			if (!PC->ProjectWorldLocationToScreen(World, ViewportPoint, false) || ViewportPoint.ContainsNaN()) return false;
			Screen = ViewportPoint - Origin;
			return true;
		}
	};

	/** The convex silhouette of a set of corners given in the mesh's own space. */
	bool AddPiece(const FContourView& View, const FTransform& ToWorld, const TArray<FVector>& Local, TArray<TArray<FPoint>>& Pieces)
	{
		TArray<FPoint> Corners;
		Corners.Reserve(Local.Num());
		for (const FVector& Corner : Local)
		{
			FPoint Point;
			Point.World = ToWorld.TransformPosition(Corner);
			if (!View.Project(Point.World, Point.Screen)) return false;
			Corners.Add(Point);
		}
		TArray<FPoint> Silhouette = RobotPartOutline::Hull(MoveTemp(Corners));
		if (Silhouette.Num() < 3) return false;
		Pieces.Add(MoveTemp(Silhouette));
		return true;
	}

	void BoxCorners(const FTransform& Placement, const FVector& Half, TArray<FVector>& Out)
	{
		Out.Reset();
		for (int32 I = 0; I < 8; ++I)
			Out.Add(Placement.TransformPosition(FVector((I & 1) ? Half.X : -Half.X, (I & 2) ? Half.Y : -Half.Y, (I & 4) ? Half.Z : -Half.Z)));
	}

	void AddMesh(const FContourView& View, const UStaticMeshComponent* Mesh, int32 Detail, TArray<TArray<FPoint>>& Pieces)
	{
		if (!IsValid(Mesh) || !Mesh->IsVisible() || Mesh->bHiddenInGame) return;
		const FTransform& ToWorld = Mesh->GetComponentTransform();
		FVector Lo, Hi;
		Mesh->GetLocalBounds(Lo, Hi);
		TArray<FVector> Local;
		const int32 Before = Pieces.Num();
		UStaticMesh* Asset = Mesh->GetStaticMesh();
		if (const UBodySetup* Body = Asset && Detail > 1 ? Asset->GetBodySetup() : nullptr)
		{
			// The hit shapes are what a shot can strike, and several of them follow a part far
			// more closely than one box around the whole mesh.
			const TArray<FKBoxElem>& Boxes = Body->AggGeom.BoxElems;
			TArray<int32> Order;
			for (int32 I = 0; I < Boxes.Num(); ++I) Order.Add(I);
			Order.Sort([&Boxes](int32 A, int32 B)
			{
				return double(Boxes[A].X) * Boxes[A].Y * Boxes[A].Z > double(Boxes[B].X) * Boxes[B].Y * Boxes[B].Z;
			});
			FBox Covered(ForceInit);
			for (int32 I = 0; I < Order.Num() && I < MaxShapesPerMesh; ++I)
			{
				const FKBoxElem& Box = Boxes[Order[I]];
				BoxCorners(FTransform(Box.Rotation, Box.Center), FVector(Box.X, Box.Y, Box.Z) * .5, Local);
				for (const FVector& Corner : Local) Covered += Corner;
				AddPiece(View, ToWorld, Local, Pieces);
			}
			const TArray<FKConvexElem>& Hulls = Body->AggGeom.ConvexElems;
			for (int32 I = 0; I < Hulls.Num() && I < MaxShapesPerMesh; ++I)
			{
				const FTransform Placement = Hulls[I].GetTransform();
				Local.Reset();
				for (int32 V = 0; V < Hulls[I].VertexData.Num() && V < 96; ++V) Local.Add(Placement.TransformPosition(Hulls[I].VertexData[V]));
				if (Local.Num() < 4) continue;
				for (const FVector& Corner : Local) Covered += Corner;
				AddPiece(View, ToWorld, Local, Pieces);
			}
			// Hit shapes much smaller than the drawn mesh would outline something the player
			// cannot see. Then the plain box is the more honest shape.
			const FVector Whole = Hi - Lo, Seen = Covered.IsValid ? Covered.GetSize() : FVector::ZeroVector;
			if (Seen.X < Whole.X * .55 || Seen.Y < Whole.Y * .55 || Seen.Z < Whole.Z * .55) Pieces.SetNum(Before);
		}
		if (Pieces.Num() == Before)
		{
			BoxCorners(FTransform((Lo + Hi) * .5), (Hi - Lo) * .5, Local);
			AddPiece(View, ToWorld, Local, Pieces);
		}
	}

	/** One anti-aliased line along a contour: a solid core with a soft edge on both sides. */
	void Stroke(TArray<FCanvasUVTri>& Out, const FLoop& Loop, const TArray<float>& Alpha, double Half, double Feather, const FLinearColor& Colour)
	{
		const TArray<FPoint>& P = Loop.Points;
		const int32 N = P.Num();
		if (N < 2 || Alpha.Num() != N) return;
		TArray<FVector2D> Side;
		Side.Reserve(N);
		for (int32 I = 0; I < N; ++I)
		{
			const bool bFirst = !Loop.bClosed && I == 0, bLast = !Loop.bClosed && I == N - 1;
			const FVector2D Here = P[I].Screen;
			FVector2D In = (Here - P[bFirst ? I : (I + N - 1) % N].Screen).GetSafeNormal();
			FVector2D Away = (P[bLast ? I : (I + 1) % N].Screen - Here).GetSafeNormal();
			if (In.IsNearlyZero()) In = Away;
			if (Away.IsNearlyZero()) Away = In;
			const FVector2D N0(In.Y, -In.X), N1(Away.Y, -Away.X);
			FVector2D Mid = (N0 + N1).GetSafeNormal();
			if (Mid.IsNearlyZero()) Mid = N0;
			// Keeps the width through a bend, without a spike on a sharp one.
			Side.Add(Mid / FMath::Max(.5, FVector2D::DotProduct(Mid, N0)));
		}
		const double Rail[4] = {Half + Feather, Half, -Half, -Half - Feather};
		const float Solid[4] = {0.f, 1.f, 1.f, 0.f};
		const FVector2D UV(.5, .5);
		const int32 Spans = Loop.bClosed ? N : N - 1;
		for (int32 I = 0; I < Spans; ++I)
		{
			const int32 J = (I + 1) % N;
			if (Alpha[I] <= .01f && Alpha[J] <= .01f) continue;
			for (int32 Band = 0; Band < 3; ++Band)
			{
				FLinearColor NearOuter = Colour, NearInner = Colour, FarOuter = Colour, FarInner = Colour;
				NearOuter.A *= Alpha[I] * Solid[Band]; NearInner.A *= Alpha[I] * Solid[Band + 1];
				FarOuter.A *= Alpha[J] * Solid[Band]; FarInner.A *= Alpha[J] * Solid[Band + 1];
				FCanvasUVTri Tri;
				Tri.V0_UV = Tri.V1_UV = Tri.V2_UV = UV;
				Tri.V0_Pos = P[I].Screen + Side[I] * Rail[Band]; Tri.V0_Color = NearOuter;
				Tri.V1_Pos = P[J].Screen + Side[J] * Rail[Band]; Tri.V1_Color = FarOuter;
				Tri.V2_Pos = P[J].Screen + Side[J] * Rail[Band + 1]; Tri.V2_Color = FarInner;
				Out.Add(Tri);
				Tri.V1_Pos = Tri.V2_Pos; Tri.V1_Color = FarInner;
				Tri.V2_Pos = P[I].Screen + Side[I] * Rail[Band + 1]; Tri.V2_Color = NearInner;
				Out.Add(Tri);
			}
		}
	}

	void Submit(UCanvas& Canvas, const TArray<FCanvasUVTri>& Triangles, const FTexture* White)
	{
		if (Triangles.IsEmpty() || !White) return;
		FCanvasTriangleItem Item(FVector2D::ZeroVector, FVector2D::ZeroVector, FVector2D::ZeroVector, White);
		Item.TriangleList = Triangles;
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas.DrawItem(Item);
	}

	void DrawContour(AHUD& HUD, UCanvas& Canvas, ARobotPlayerController& PC, const ARobotPawn& Target, const FRobotPart& Part,
		FName Key, float S, const FLinearColor& Red)
	{
		const int32 Detail = CVarOutline.GetValueOnGameThread();
		FRobotCanvasInput Mapping;
		Mapping.Capture(&PC, &Canvas);
		if (Detail <= 0 || !Mapping.bValid || !PC.PlayerCameraManager || !PC.GetWorld()) return;
		FContourView View;
		View.PC = &PC; View.Origin = Mapping.Origin;
		View.Eye = PC.PlayerCameraManager->GetCameraLocation();
		View.Forward = PC.PlayerCameraManager->GetCameraRotation().Vector();

		// Everything a shot at this selection can strike: the part's meshes, its surviving
		// plates and a gun mounted on it. Each piece keeps its own silhouette.
		TArray<TArray<FPoint>> Pieces;
		for (const auto& Mesh : Part.Meshes) AddMesh(View, Mesh, Detail, Pieces);
		for (const auto& Tile : Target.Tiles) if (Tile.Zone == Key && Tile.bAlive) AddMesh(View, Tile.Mesh, 1, Pieces);
		for (const FName Gun : {FName(TEXT("w_armL")), FName(TEXT("w_armR")), FName(TEXT("w_shoulderL")), FName(TEXT("w_shoulderR"))})
		{
			if (FRobotPartLock::MajorPart(Gun) != Key) continue;
			const FRobotPart* Mounted = Target.Part(Gun);
			if (!Mounted || Mounted->bDetached) continue;
			for (const auto& Mesh : Mounted->Meshes) AddMesh(View, Mesh, Detail, Pieces);
		}
		if (Pieces.IsEmpty()) return;
		if (Pieces.Num() > MaxPieces)
		{
			Pieces.Sort([](const TArray<FPoint>& A, const TArray<FPoint>& B) { return RobotPartOutline::Area(A) > RobotPartOutline::Area(B); });
			Pieces.SetNum(MaxPieces);
		}

		// A fresh selection draws in from slightly outside for a moment, so a change of part is seen.
		const double Since = PC.PartLock.ChangedAt >= 0. ? FPlatformTime::Seconds() - PC.PartLock.ChangedAt : 1.;
		const double Pulse = Since >= 0. && Since < .22 ? FMath::Square(1. - Since / .22) : 0.;
		const double Margin = (2.5 + 7. * Pulse) * S;
		for (TArray<FPoint>& Piece : Pieces) Piece = RobotPartOutline::Grow(Piece, Margin);
		const TArray<FLoop> Loops = RobotPartOutline::Union(Pieces, 36. * S * S);

		double Perimeter = 0.;
		for (const FLoop& Loop : Loops)
			for (int32 I = 0; I + 1 < Loop.Points.Num() + (Loop.bClosed ? 1 : 0); ++I)
				Perimeter += FVector2D::Distance(Loop.Points[I].Screen, Loop.Points[(I + 1) % Loop.Points.Num()].Screen);
		const double Step = FMath::Max(10. * S, Perimeter / MaxContourPoints);

		// Whatever stands between the eye and the contour hides that stretch of it, so a part
		// behind cover is not drawn through the wall. The robot never hides its own contour, and
		// the ground a foot stands on only touches it.
		FCollisionQueryParams Query(SCENE_QUERY_STAT(PartLockContour), false, PC.GetPawn());
		const FVector Centre = Target.PartPos(Key);
		const FTexture* White = Canvas.DefaultTexture ? Canvas.DefaultTexture->GetResource() : nullptr;
		const FLinearColor Shade(0.f, 0.f, 0.f, .5f);
		const double Half = (.85 + .5 * Pulse) * S;
		TArray<FCanvasUVTri> Under, Over;
		TArray<float> Seen, Alpha;
		for (const FLoop& Raw : Loops)
		{
			const FLoop Loop = RobotPartOutline::Resample(RobotPartOutline::Round(RobotPartOutline::Weld(Raw, 3. * S), 5. * S), Step);
			const int32 N = Loop.Points.Num();
			if (N < 2) continue;
			Seen.SetNumUninitialized(N);
			for (int32 I = 0; I < N; ++I)
			{
				const FVector Point = Loop.Points[I].World + (Centre - Loop.Points[I].World) * .15;
				const double Distance = FVector::Dist(View.Eye, Point);
				FHitResult Hit;
				Seen[I] = Distance < 1. || !PC.GetWorld()->LineTraceSingleByChannel(Hit, View.Eye, Point, ECC_Visibility, Query)
					|| Hit.GetActor() == &Target || Hit.Distance > Distance - 40. ? 1.f : 0.f;
			}
			// A hidden stretch fades out over two spans instead of ending in a cut.
			Alpha.SetNumUninitialized(N);
			for (int32 I = 0; I < N; ++I)
			{
				const int32 Prev = Loop.bClosed ? (I + N - 1) % N : FMath::Max(I - 1, 0);
				const int32 Next = Loop.bClosed ? (I + 1) % N : FMath::Min(I + 1, N - 1);
				Alpha[I] = (Seen[Prev] + 2.f * Seen[I] + Seen[Next]) * .25f;
			}
			if (White)
			{
				Stroke(Under, Loop, Alpha, Half + 1.3 * S, 1.2 * S, Shade);
				Stroke(Over, Loop, Alpha, Half, 1., Red);
				continue;
			}
			const int32 Spans = Loop.bClosed ? N : N - 1;
			for (int32 I = 0; I < Spans; ++I)
			{
				const FVector2D A = Loop.Points[I].Screen, B = Loop.Points[(I + 1) % N].Screen;
				if (Alpha[I] < .5f || Alpha[(I + 1) % N] < .5f) continue;
				HUD.DrawLine(A.X, A.Y, B.X, B.Y, FLinearColor(0, 0, 0, .55f), 3.f * S);
				HUD.DrawLine(A.X, A.Y, B.X, B.Y, Red, 1.3f * S);
			}
		}
		Submit(Canvas, Under, White);
		Submit(Canvas, Over, White);
	}
}

FVector2D RobotPartLockHUD::AimScreen(const UCanvas& Canvas,const ARobotPlayerController& PC)
{
	FVector2D Point(Canvas.ClipX*.5f,Canvas.ClipY*.5f);
	if(FRobotPartLock::Enabled() && PC.PartLock.Active() && PC.PartLock.bVisible)
	{
		FVector2D Projected;
		if(ProjectCanvas(Canvas,PC,PC.PartLock.LastVisiblePoint,Projected))Point=Projected;
	}
	return Point;
}

void RobotPartLockHUD::Draw(AHUD& HUD,UCanvas& Canvas,ARobotPlayerController& PC,float Scale,float FontScale)
{
	const auto& Lock=PC.PartLock;
	if(!FRobotPartLock::Enabled() || !PC.IsLocalController() || !Lock.Target.IsValid())return;
	const auto* Target=Lock.Target.Get();
	const auto* Part=Target->Part(Lock.Key);
	if(!Part || Part->bDestroyed || Part->bDetached || Target->IsOut())return;
	const float S=FMath::Clamp(Scale,.6f,2.f);
	const FLinearColor Red(1.f,.13f,.09f,.82f),Dim(.8f,.5f,.42f,.8f);
	// Screen-space contour of the selected part as it is now: its pieces, its surviving
	// plates and its gun, so gait and damage change the shape. This is deliberately a
	// thin outline without a solid fill that could hide incoming damage.
	if(Lock.bVisible)DrawContour(HUD,Canvas,PC,*Target,*Part,Lock.Key,S,Red);
	// The label stays at a fixed HUD position while visibility is lost. It must
	// never project the current hidden part position (which would reveal motion),
	// so the name is the one recorded while the part was last seen.
	FString Label=FRobotLocale::Tr(Lock.bVisible?TEXT("TRACKING"):TEXT("TRACK LOST"))+TEXT(" · ")+FRobotLocale::Tr(Lock.Label.IsEmpty()?Part->Label:Lock.Label);
	// Hold mode shows the key that keeps the lock. Always mode has no such key.
	if(!FRobotPartLock::AlwaysMode())Label+=FString::Printf(TEXT("  [%s]"),*FRobotVideo::PartLockKey().GetDisplayName().ToString());
	float W=0,H=0;HUD.GetTextSize(Label,W,H,GEngine->GetMediumFont(),FontScale);
	HUD.DrawText(Label,Lock.bVisible?Red:Dim,(Canvas.ClipX-W)*.5f,Canvas.ClipY*.5f+69.f*S,GEngine->GetMediumFont(),FontScale);
}
