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
    const float PixelM=Distance*2.f*FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(HorizontalFov,5.f,140.f)*.5f))/FMath::Max(128,ViewWidth);
    const float Zoom=FMath::Clamp((70.f-HorizontalFov)/45.f,0.f,1.f);
    const FVector Projected=Direction-ToEye*FVector::DotProduct(Direction,ToEye);
    Out.Along=Projected.GetSafeNormal(UE_SMALL_NUMBER,CameraUp.GetSafeNormal());
    Out.Across=FVector::CrossProduct(ToEye,Out.Along).GetSafeNormal();
    const float MotionLength=FMath::Min(Travel,FMath::Clamp(Speed*.012f,.5f,8.f));
    Out.Width=FMath::Clamp(FMath::Max(PhysicalWidth,PixelM*FMath::Lerp(3.8f,5.4f,Zoom)),.01f,.8f);
    Out.Length=FMath::Max(MotionLength*Projected.Size(),PixelM*FMath::Lerp(5.f,6.5f,Zoom));
    Out.Length=FMath::Min(Out.Length,FMath::Max(Travel,.03f));
    Out.Centre=Tip-Direction*(MotionLength*.5f*100.f);
    // Real finite flight streak, including a readable dot when the round is seen end-on.
    Out.Opacity=FMath::Clamp(Strength,0.f,1.f)*FMath::Lerp(1.05f,1.4f,Zoom)*FMath::SmoothStep(.08f,.6f,Travel);
    Out.Opacity=FMath::Clamp(Out.Opacity,0.f,.98f);return Out;
}
}
