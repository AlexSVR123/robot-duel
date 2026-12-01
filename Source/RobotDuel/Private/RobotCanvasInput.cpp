#include "RobotCanvasInput.h"
#include "Engine/Canvas.h"
#include "GameFramework/PlayerController.h"
#include "SceneView.h"

void FRobotCanvasInput::Capture(APlayerController* PC,const UCanvas* Canvas)
{
	bValid=false;
	if(!PC || !Canvas || !Canvas->SceneView)return;
	PC->GetViewportSize(ViewportSize.X,ViewportSize.Y);
	const FIntPoint ViewOrigin=Canvas->SceneView->UnscaledViewRect.Min;
	// Mirrors UCanvas::ApplySafeZoneTransform, which runs before HUD drawing.
	const float PadX=FMath::Max(0.f,float(Canvas->SafeZonePadX)-Canvas->OrgX-ViewOrigin.X);
	const float PadY=FMath::Max(0.f,float(Canvas->SafeZonePadY)-Canvas->OrgY-ViewOrigin.Y);
	Origin=FVector2D(ViewOrigin)+FVector2D(PadX,PadY);
	Size=FVector2D(Canvas->ClipX,Canvas->ClipY);
	bValid=ViewportSize.X>0 && ViewportSize.Y>0 && Size.X>0 && Size.Y>0;
}

bool FRobotCanvasInput::Map(const FVector2D& ViewportPoint,FVector2D& CanvasPoint) const
{
	CanvasPoint=FVector2D(-1.,-1.);
	if(!bValid || ViewportPoint.ContainsNaN())return false;
	const FVector2D Local=ViewportPoint-Origin;
	if(Local.X<0. || Local.Y<0. || Local.X>=Size.X || Local.Y>=Size.Y)return false;
	CanvasPoint=Local;
	return true;
}

bool FRobotCanvasInput::Read(APlayerController* PC,FVector2D& CanvasPoint) const
{
	CanvasPoint=FVector2D(-1.,-1.);
	if(!PC || !bValid)return false;
	FIntPoint NowSize;PC->GetViewportSize(NowSize.X,NowSize.Y);
	// Do not activate old button rectangles between a resize and the next draw.
	if(NowSize!=ViewportSize)return false;
	float X=0.f,Y=0.f;
	return PC->GetMousePosition(X,Y) && Map(FVector2D(X,Y),CanvasPoint);
}
