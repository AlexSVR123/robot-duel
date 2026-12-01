#pragma once
#include "CoreMinimal.h"
class UStaticMesh;

namespace RobotBurnFlow
{
	UStaticMesh* Ribbon();
	inline FVector Axis(const FVector& Flow,const FVector& Normal=FVector::ZeroVector)
	{
		FVector Direction=FVector::UpVector*2.8f+FVector(Flow.X,Flow.Y,0)*.25f+FVector(Normal.X,Normal.Y,0)*.9f;
		Direction-=Normal*FMath::Min(0.,FVector::DotProduct(Direction,Normal));
		return Direction.GetSafeNormal();
	}
	inline FVector Bend(const FVector& Flow,float Length,float Age,float Phase,const FVector& Normal=FVector::ZeroVector)
	{
		const FVector Horizontal(Flow.X,Flow.Y,0);
		const float Speed=Horizontal.Size();
		const FVector Back=Horizontal.GetSafeNormal(),Side(-Back.Y,Back.X,0);
		const float Lean=FMath::Clamp(Speed*.16f,0.f,.8f);
		FVector Curve=Back*Lean+FVector(Normal.X,Normal.Y,0)*.24f+Side*(.035f*FMath::Sin(Age*13.f+Phase));
		// Flow skims solid armour instead of bending the attached flame into it.
		Curve-=Normal*FMath::Min(0.,FVector::DotProduct(Curve,Normal));
		return Curve*Length*100.f;
	}
}
