// Cinderwake: map metres (x across, z between the bases). Gameplay geometry is 180-degree symmetric.
#pragma once
#include "CoreMinimal.h"

namespace RobotDesert
{
	constexpr float Radius=155.f, Spawn=121.f;
	inline float Smooth(float A,float B,float X) { float T=FMath::Clamp((X-A)/(B-A),0.f,1.f);return T*T*(3.f-2.f*T); }
	inline float Bell(float X,float W) { return FMath::Exp(-X*X/(W*W)); }
	inline float Height(float X,float Z)
	{
		const float R=FMath::Sqrt(X*X+Z*Z);
		// Broad asymmetric dune profiles, mirrored by rotation for equal approach slopes.
		const float Wave=FMath::Sin(X*.071f+Z*.028f)*FMath::Sin(Z*.053f-X*.019f);
		float H=2.8f*Wave+1.1f*FMath::Cos(X*.12f)*FMath::Cos(Z*.097f);
		H+=5.5f*Bell(FMath::Abs(X)-92.f,29.f)*Bell(Z,95.f);
		H-=4.5f*Bell(X,68.f)*Bell(Z,34.f); // ship's impact furrow
		H+=6.f*Bell(R-136.f,16.f)*(1.f-.45f*Bell(X,36.f));
		// Bases are level yards; the access slope blends over 15m, never a hard step.
		for(float S:{-1.f,1.f}) H=FMath::Lerp(1.2f,H,Smooth(17.f,33.f,FVector2D::Distance({X,Z},{0.f,S*Spawn})));
		// Three salvage pads, kept navigable without flattening the whole wreck basin.
		for(float C:{-76.f,0.f,76.f}) H=FMath::Lerp(C==0.f?-3.5f:2.f,H,Smooth(12.f,24.f,FVector2D::Distance({X,Z},{C,0.f})));
		const float Rim=Smooth(151.f,210.f,R);
		H+=Rim*(26.f+12.f*FMath::Sin(X*.011f)*FMath::Sin(Z*.017f));
		H+=Smooth(240.f,420.f,R)*(25.f+18.f*FMath::Cos(X*.009f)*FMath::Cos(Z*.012f));
		return H;
	}
	inline FVector2D Shop(int32 I) { return I?FVector2D(32.f,89.f):FVector2D(-32.f,-89.f); }
	inline FVector At(float X,float Z,float H) {return FVector(Z*100.f,X*100.f,H*100.f);}
}
