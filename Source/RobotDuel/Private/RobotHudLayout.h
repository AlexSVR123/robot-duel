#pragma once
#include "CoreMinimal.h"

namespace RobotHudLayout
{
	constexpr float ColumnWidth=286.f, Edge=8.f;
	inline float Scale(float Height,float UiScale)
	{
		return FMath::Clamp(Height/1080.f,.75f,1.35f)*FMath::Clamp(UiScale/1.35f,.9f,1.08f);
	}
}
