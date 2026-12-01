#include "RobotFireAir.h"
#include "RobotWeather.h"
#include "RobotDesertWeather.h"
#include "RobotTropicalWeather.h"
#include "RobotMarsWeather.h"
#include "RobotAutumnWind.h"
#include "Engine/World.h"

namespace
{
	struct FFireAir
	{
		TWeakObjectPtr<UWorld> World;
		uint64 Frame = MAX_uint64;
		double LookAgain = 0.;
		TWeakObjectPtr<ARobotDesertWeather> Sand;
		TWeakObjectPtr<ARobotTropicalWeather> Sea;
		TWeakObjectPtr<ARobotMarsWeather> Mars;
		TWeakObjectPtr<ARobotAutumnWind> Autumn;
		FVector Mean = FVector(.5f, .18f, 0.f);
		float Time = 0.f;
	};
	FFireAir GFireAir;

	FFireAir& Air(const UObject* Context)
	{
		FFireAir& A = GFireAir;
		UWorld* W = Context ? Context->GetWorld() : nullptr;
		if (!W) { A.Mean = FVector(.5f, .18f, 0.f); return A; }
		if (A.World.Get() == W && A.Frame == GFrameCounter) return A;
		const double Now = FPlatformTime::Seconds();
		if (A.World.Get() != W || Now >= A.LookAgain)
		{
			// the weather actors are found by iterating the world: do that every couple of seconds, not per flame
			A.World = W; A.LookAgain = Now + 2.;
			A.Sand = ARobotDesertWeather::Find(W);
			A.Sea = ARobotTropicalWeather::Find(W);
			A.Mars = ARobotMarsWeather::Find(W);
			A.Autumn = ARobotAutumnWind::Find(W);
		}
		A.Frame = GFrameCounter;
		A.Time = float(W->GetTimeSeconds()); // game time: the gusts stand still in a pause
		A.Mean = FVector(.5f, .18f, 0.f); // the arenas: barely moving air
		// the weather keeps its wind in map axes (x, z); the world is (Y, X)
		if (const ARobotWeather* Snow = ARobotWeather::Find(W)) A.Mean = FVector(Snow->WindDir.Y, Snow->WindDir.X, 0.f) * Snow->Now.Wind;
		else if (const ARobotAutumnWind* Leaves = A.Autumn.Get()) A.Mean = Leaves->Direction() * ARobotAutumnWind::SpeedMs(Leaves->BaseNow + Leaves->GustNow);
		else if (const ARobotDesertWeather* Dust = A.Sand.Get()) A.Mean = FVector(.85f, .33f, 0.f) * (1.f + Dust->Density * 3.f);
		else if (const ARobotTropicalWeather* Squall = A.Sea.Get()) A.Mean = FVector(.6f, -1.4f, 0.f) * (1.f + Squall->Rain);
		else if (const ARobotMarsWeather* Thin = A.Mars.Get()) A.Mean = FVector(.57f, .82f, 0.f) * (2.f + 4.5f * Thin->Density); // thin air pushes half as hard
		if (A.Mean.ContainsNaN()) A.Mean = FVector::ZeroVector;
		A.Mean.Z = 0.f;
		return A;
	}
}

FVector RobotFireAir::Wind(const UObject* Context)
{
	return Air(Context).Mean;
}

FVector RobotFireAir::WindAt(const UObject* Context, const FVector& P)
{
	const FFireAir& A = Air(Context);
	FVector Mean = A.Mean;
	// Alesino: the gust front that is crossing this very spot, and the lee of the houses
	if (const ARobotAutumnWind* Leaves = A.Autumn.Get()) Mean = Leaves->Direction() * ARobotAutumnWind::SpeedMs(Leaves->StrengthAt(P));
	const float Speed = Mean.Size();
	// Gusts a few seconds long travel over the ground, so two fires ten metres apart do not flicker in step.
	const float T = A.Time, U = float(P.X) * .00031f + float(P.Y) * .00023f;
	const float Gust = 1.f + .3f * FMath::PerlinNoise1D(T * .37f + U) + .14f * FMath::PerlinNoise1D(T * 1.9f + U * 3.1f + 11.f);
	const float Veer = .24f * FMath::PerlinNoise1D(T * .23f - U * 1.7f + 37.f);
	FVector Out = Mean.RotateAngleAxisRad(Veer, FVector::UpVector) * Gust;
	// eddies that are there even in still air
	const float Eddy = .22f + .07f * Speed;
	Out.X += Eddy * FMath::PerlinNoise1D(T * .9f + U * 5.f + 3.f);
	Out.Y += Eddy * FMath::PerlinNoise1D(T * .8f - U * 4.f + 71.f);
	Out.Z = 0.f;
	return Out.ContainsNaN() ? FVector::ZeroVector : Out;
}
