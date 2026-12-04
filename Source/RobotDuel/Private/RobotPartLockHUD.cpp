#include "RobotPartLockHUD.h"
#include "RobotPartLock.h"
#include "RobotPlayerController.h"
#include "RobotPawn.h"
#include "RobotLocale.h"
#include "RobotCanvasInput.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"

namespace
{
	struct FContourPoint { FVector2D Screen; FVector World; };
	bool ProjectCanvas(const UCanvas& Canvas,const ARobotPlayerController& PC,const FVector& World,FVector2D& Screen)
	{
		FRobotCanvasInput Mapping;
		Mapping.Capture(const_cast<ARobotPlayerController*>(&PC),&Canvas);
		FVector2D ViewportPoint;
		return PC.ProjectWorldLocationToScreen(World,ViewportPoint,false) && Mapping.Map(ViewportPoint,Screen);
	}
	double Cross(const FVector2D& A,const FVector2D& B,const FVector2D& C)
	{return (B.X-A.X)*(C.Y-A.Y)-(B.Y-A.Y)*(C.X-A.X);}
	TArray<FContourPoint> Hull(TArray<FContourPoint> Points)
	{
		Points.Sort([](const FContourPoint& A,const FContourPoint& B){return A.Screen.X==B.Screen.X?A.Screen.Y<B.Screen.Y:A.Screen.X<B.Screen.X;});
		TArray<FContourPoint> Out;
		for(const auto& P:Points)
		{
			while(Out.Num()>1 && Cross(Out[Out.Num()-2].Screen,Out.Last().Screen,P.Screen)<=0)Out.Pop();
			Out.Add(P);
		}
		const int32 Lower=Out.Num();
		for(int32 I=Points.Num()-2;I>=0;--I)
		{
			while(Out.Num()>Lower && Cross(Out[Out.Num()-2].Screen,Out.Last().Screen,Points[I].Screen)<=0)Out.Pop();
			Out.Add(Points[I]);
		}
		if(Out.Num()>1)Out.Pop();
		return Out;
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
	// Screen-space contour from the selected part's current mesh bounds, including
	// its own plates, so gait and damage change its shape. This is deliberately a
	// thin outline without a solid fill that could hide incoming damage.
	if(Lock.bVisible && PC.PlayerCameraManager)
	{
		TArray<FContourPoint> Points;
		auto AddMesh=[&](const UStaticMeshComponent* Mesh)
		{
			if(!IsValid(Mesh) || !Mesh->IsVisible() || Mesh->bHiddenInGame)return;
			FVector Lo,Hi;Mesh->GetLocalBounds(Lo,Hi);
			for(int32 I=0;I<8;++I)
			{
				const FVector World=Mesh->GetComponentTransform().TransformPosition(FVector((I&1)?Hi.X:Lo.X,(I&2)?Hi.Y:Lo.Y,(I&4)?Hi.Z:Lo.Z));
				FVector2D Screen;
				if(ProjectCanvas(Canvas,PC,World,Screen))Points.Add({Screen,World});
			}
		};
		for(const auto& Mesh:Part->Meshes)AddMesh(Mesh);
		for(const auto& Tile:Target->Tiles)if(Tile.Zone==Lock.Key && Tile.bAlive)AddMesh(Tile.Mesh);
		const auto Contour=Hull(MoveTemp(Points));
		FCollisionQueryParams Query(SCENE_QUERY_STAT(PartLockContour),false,PC.GetPawn());
		const FVector Eye=PC.PlayerCameraManager->GetCameraLocation();
		for(int32 I=0;I<Contour.Num();++I)
		{
			const auto& A=Contour[I];const auto& B=Contour[(I+1)%Contour.Num()];
			// Clip individual spans against scene depth instead of exposing the full
			// selected limb outline when only a small piece is outside a wall.
			const int32 Segments=FMath::Clamp(FMath::CeilToInt(FVector2D::Distance(A.Screen,B.Screen)/12.f),1,24);
			for(int32 K=0;K<Segments;++K)
			{
				const float T0=float(K)/Segments,T1=float(K+1)/Segments;
				const FVector Mid=FMath::Lerp(A.World,B.World,(T0+T1)*.5f);
				FHitResult Hit;
				if(PC.GetWorld()->LineTraceSingleByChannel(Hit,Eye,Mid,ECC_Visibility,Query))
				{
					if(Hit.GetActor()!=Target)continue;
					const auto* Zone=Target->ZoneOf(Hit.GetComponent());
					if(!Zone || FRobotPartLock::MajorPart(Zone->Zone)!=Lock.Key)continue;
				}
				const auto P=FMath::Lerp(A.Screen,B.Screen,T0),Q=FMath::Lerp(A.Screen,B.Screen,T1);
				if(P.X<0 || P.Y<0 || Q.X<0 || Q.Y<0 || P.X>Canvas.ClipX || Q.X>Canvas.ClipX || P.Y>Canvas.ClipY || Q.Y>Canvas.ClipY)continue;
				HUD.DrawLine(P.X,P.Y,Q.X,Q.Y,FLinearColor(0,0,0,.55f),3.f*S);
				HUD.DrawLine(P.X,P.Y,Q.X,Q.Y,Red,1.3f*S);
			}
		}
	}
	// The label stays at a fixed HUD position while visibility is lost. It must
	// never project the current hidden part position (which would reveal motion).
	const FString Label=FRobotLocale::Tr(Lock.bVisible?TEXT("TRACKING"):TEXT("TRACK LOST"))+TEXT(" · ")+FRobotLocale::Tr(Part->Label)+TEXT("  [T]");
	float W=0,H=0;HUD.GetTextSize(Label,W,H,GEngine->GetMediumFont(),FontScale);
	HUD.DrawText(Label,Lock.bVisible?Red:Dim,(Canvas.ClipX-W)*.5f,Canvas.ClipY*.5f+69.f*S,GEngine->GetMediumFont(),FontScale);
}
