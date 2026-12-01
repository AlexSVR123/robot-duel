#pragma once
#include "CoreMinimal.h"

class ARobotPawn;
class ARobotDuelGameMode;

struct FRobotTeamRow
{
	const ARobotPawn* Robot=nullptr;
	int32 Rank=0,Slot=INDEX_NONE,Kills=0,Deaths=0;
	float Damage=0.f,Health=0.f;
};

/** One ranking for both the visible table and its detailed hover readout. */
struct ROBOTDUEL_API FRobotTeamTable
{
	static TArray<FRobotTeamRow> Rows(const ARobotDuelGameMode* G,int32 Team);
	static FString DamageLabel(float Damage);
};

#if !UE_BUILD_SHIPPING
struct FRobotTeamHudRegion
{
	FBox2D Box;
	FRobotTeamRow Row;
	bool Wide=false;
};
#endif
