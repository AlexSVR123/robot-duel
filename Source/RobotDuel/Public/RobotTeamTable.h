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

/** A row's short blink: red when its robot loses health, green when it deals damage. */
struct ROBOTDUEL_API FRobotTeamRowFlash
{
	float PreviousHealth=-1.f,PreviousDamage=-1.f;
	float HurtStrength=0.f,DealtStrength=0.f;
	double HurtAt=-100.,DealtAt=-100.;
	/** Health is 0..1 of the robot, Damage its running damage total, Durability the hit points that total is judged against. */
	void Feed(float Health,float Damage,float Durability,double Now);
	/** 0..1 brightness left of a blink of this strength that started at At. */
	static float Level(float Strength,double At,double Now);
	/** How hard one change blinks: a quarter of the robot's health at once is the full blink. */
	static float Severity(float Fraction);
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
