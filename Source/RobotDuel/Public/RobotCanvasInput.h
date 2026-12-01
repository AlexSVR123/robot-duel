#pragma once

#include "CoreMinimal.h"

class APlayerController;
class UCanvas;

/** Mouse coordinates must use the same unscaled view origin as the rendered HUD.
 * A camera's letterbox/pillarbox, split-screen origin and safe zone are translations,
 * not a DPI or 3D render-resolution scale. Keep the transform of the drawn buttons. */
struct ROBOTDUEL_API FRobotCanvasInput
{
	FVector2D Origin=FVector2D::ZeroVector;
	FVector2D Size=FVector2D::ZeroVector;
	FIntPoint ViewportSize=FIntPoint::ZeroValue;
	bool bValid=false;
	void Capture(APlayerController* PC,const UCanvas* Canvas);
	bool Map(const FVector2D& ViewportPoint,FVector2D& CanvasPoint) const;
	bool Read(APlayerController* PC,FVector2D& CanvasPoint) const;
};
