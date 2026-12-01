#pragma once
#include "CoreMinimal.h"

namespace RobotTracerVisual
{
struct FStreak { FVector Centre,Across,Along;float Width=0,Length=0,Opacity=0; };
inline FStreak Sample(const FVector& Tip,const FVector& Velocity,const FVector& Eye,const FVector& CameraUp,
                     float HorizontalFov,int32 ViewWidth,float PhysicalWidth,float Travel,float Speed,float Strength)
{
    FStreak Out;const FVector ToEye=(Eye-Tip).GetSafeNormal();
    const FVector Direction=Velocity.GetSafeNormal();
    const float Distance=FVector::Dist(Eye,Tip)*.01f;
    const float PixelM=Distance*2.f*FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(HorizontalFov,5.f,140.f)*.5f))/FMath::Max(320,ViewWidth);
    const float Zoom=FMath::Clamp((70.f-HorizontalFov)/45.f,0.f,1.f);
    const FVector Projected=Direction-ToEye*FVector::DotProduct(Direction,ToEye);
    Out.Along=Projected.GetSafeNormal(UE_SMALL_NUMBER,CameraUp.GetSafeNormal());
    Out.Across=FVector::CrossProduct(ToEye,Out.Along).GetSafeNormal();
    const float MotionLength=FMath::Min(Travel,FMath::Clamp(Speed*.006f,.35f,4.5f));
    Out.Width=FMath::Clamp(FMath::Max(PhysicalWidth,PixelM*FMath::Lerp(2.4f,3.1f,Zoom)),.008f,.45f);
    Out.Length=FMath::Max(MotionLength*Projected.Size(),PixelM*3.6f);
    Out.Length=FMath::Min(Out.Length,FMath::Max(Travel,.03f));
    Out.Centre=Tip-Direction*(MotionLength*.5f*100.f);
    // Real finite flight streak, including a readable dot when the round is seen end-on.
    Out.Opacity=FMath::Clamp(Strength,0.f,1.f)*FMath::Lerp(.95f,1.35f,Zoom)*FMath::SmoothStep(.2f,1.2f,Travel);
    Out.Opacity=FMath::Clamp(Out.Opacity,0.f,.95f);return Out;
}
}
