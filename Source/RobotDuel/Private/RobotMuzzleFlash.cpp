#include "RobotMuzzleFlash.h"
#include "RobotFx.h"
#include "RobotArt.h"
#include "RobotPawn.h"
#include "RobotDuelTypes.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

// See RobotMuzzleFlash.h. Units: positions in cm, sizes in metres, velocities in m/s.

namespace
{
	FLinearColor Hot(const FLinearColor& C, float WhiteMix, float Bright)
	{
		FLinearColor O = FMath::Lerp(C, FLinearColor::White, WhiteMix) * Bright;
		O.A = 1.f;
		return O;
	}
	void Basis(const FVector& Dir, FVector& Right, FVector& Up)
	{
		Right = FVector::CrossProduct(FVector::UpVector, Dir);
		if (Right.SizeSquared() < 1e-4f) Right = FVector::RightVector;
		Right.Normalize();
		Up = FVector::CrossProduct(Dir, Right).GetSafeNormal();
	}
	/** A thin glowing box: the fallback tongue when the flame material is missing, and the corona's rays. */
	void Ray(ARobotFxHost* H, const FVector& Root, const FVector& Axis, float L0, float L1, float W0, float W1, const FLinearColor& C0, const FLinearColor& C1, float Life, const FVector& Carry)
	{
		FRobotParticle P;
		P.Shape = ERobotFxShape::Cube;
		P.Pos = Root + Axis * L0 * 0.5f * RD_M; // starts at the root (it grows about its middle)
		P.Rot = FRotationMatrix::MakeFromX(Axis).ToQuat() * FQuat(FVector::ForwardVector, FMath::FRandRange(-PI, PI));
		P.Vel = Carry;
		P.Size0 = FVector(L0, W0, W0); P.Size1 = FVector(L1, W1, W1);
		P.Color0 = C0; P.Color1 = C1; P.Alpha0 = 0.9f; P.Life = Life;
		H->Spawn(P);
	}
}

void RobotMuzzleFlash::Plan(const FRobotMuzzleFlash& F, const FVector& InDir, FRandomStream& Rng, TArray<FCard>& Out)
{
	Out.Reset();
	const FVector Dir = InDir.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	FVector Rt, Up; Basis(Dir, Rt, Up);
	auto Rand = [&Rng](float A, float B) { return Rng.FRandRange(A, B); };
	// most shots burn about alike; now and then one burns cleaner and gives hardly any flash
	const float S = Rng.FRand() < 0.14f ? Rand(0.45f, 0.65f) : Rand(0.8f, 1.2f);
	const float Bright = F.Bright * Rand(0.85f, 1.1f);
	const float Length = FMath::Max(0.05f, F.Length) * S * Rand(0.85f, 1.2f), Width = FMath::Max(0.03f, F.Width) * S * Rand(0.85f, 1.15f);
	const float Life = FMath::Clamp(F.Life, 0.02f, 0.15f);

	FCard Tongue;
	Tongue.Axis = Rng.VRandCone(Dir, FMath::DegreesToRadians(3.f)); // the tongue never leaves quite straight
	Tongue.Length = Length; Tongue.Width = Width; Tongue.Bright = Bright; Tongue.Life = Life * Rand(0.85f, 1.2f); Tongue.Root = 0.02f; Tongue.Part = 0;
	Out.Add(Tongue);
	FCard Core = Tongue;
	Core.Length = Length * Rand(0.4f, 0.55f); Core.Width = Width * 0.6f; Core.Bright = Bright * 1.25f; Core.Life = Tongue.Life * 0.7f; Core.Part = 1;
	Out.Add(Core);

	const int32 Petals = F.Petals <= 0 ? 0 : FMath::Clamp(F.Petals + Rng.RandRange(-1, 1), 2, 8);
	const float Roll0 = Rand(0.f, 2.f * PI), Step = Petals > 0 ? 2.f * PI / Petals : 0.f;
	for (int32 I = 0; I < Petals; ++I)
	{
		const float A = Roll0 + I * Step + Rand(-0.3f, 0.3f) * Step; // uneven spacing, never a perfect star
		const float Off = FMath::DegreesToRadians(FMath::Clamp(F.PetalAngle + Rand(-12.f, 12.f), 5.f, 85.f));
		FCard P;
		P.Axis = (Dir * FMath::Cos(Off) + (Rt * FMath::Cos(A) + Up * FMath::Sin(A)) * FMath::Sin(Off)).GetSafeNormal();
		P.Length = Length * F.PetalLength * Rand(0.5f, 1.3f); P.Width = Width * 0.5f * Rand(0.8f, 1.2f);
		P.Bright = Bright * Rand(0.65f, 0.9f); P.Life = Life * Rand(0.6f, 1.f); P.Root = 0.01f; P.Part = 2;
		Out.Add(P);
	}
	for (const FVector& Local : F.Ports)
	{
		const FVector Port = (Dir * Local.X + Rt * Local.Y + Up * Local.Z).GetSafeNormal();
		if (Port.IsNearlyZero() || F.PortLength <= 0.f) continue;
		FCard J;
		J.Axis = (Port + (Rt * Rand(-0.1f, 0.1f) + Up * Rand(-0.12f, 0.12f) + Dir * Rand(-0.05f, 0.1f))).GetSafeNormal();
		J.Length = F.PortLength * S * Rand(0.75f, 1.2f); J.Width = Width * 0.55f * Rand(0.85f, 1.15f);
		J.Bright = Bright * Rand(0.75f, 0.95f); J.Life = Life * Rand(0.8f, 1.1f); J.Root = 0.f; J.Part = 3;
		Out.Add(J);
	}
}

bool RobotMuzzleFlash::Card(ARobotFxHost* H, const FVector& Root, const FVector& InAxis, float Length, float Width, const FLinearColor& C0, const FLinearColor& C1, float Life, const FVector& Carry)
{
	if (!H || !FRobotArt::FlameMaterial()) return false;
	const FVector Axis = InAxis.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	// The card turns about its axis to face the camera, so a jet pointing at the viewer would otherwise be drawn at its
	// full length in whatever direction it happens to lean on screen. Shorten it as it turns toward the eye, and widen
	// it: seen end on, a jet is a short torn burst about as wide as it is long, not a thin stick and not nothing.
	if (const APlayerController* PC = H->GetWorld() ? H->GetWorld()->GetFirstPlayerController() : nullptr)
	{
		FVector Eye; FRotator View; PC->GetPlayerViewPoint(Eye, View);
		const float Along = FMath::Abs(float(FVector::DotProduct(Axis, (Eye - Root).GetSafeNormal(UE_SMALL_NUMBER, -View.Vector()))));
		const float Side = FMath::Max(0.3f, FMath::Sqrt(FMath::Max(0.f, 1.f - Along * Along)));
		Length *= Side;
		Width *= FMath::Lerp(1.6f, 1.f, (Side - 0.3f) / 0.7f);
	}
	FRobotParticle P;
	P.Look = ERobotFxLook::Flame; P.Shape = ERobotFxShape::Plane;
	// the card is centred; its root edge (cut straight in the flame art) starts a little inside the bore or brake port
	P.Pos = Root + Axis * Length * 0.37f * RD_M;
	P.FlameAxis = Axis;
	P.Vel = Carry + Axis * FMath::FRandRange(0.5f, 2.f);
	P.Size0 = FVector(Width, Length * 0.8f, 1.f); P.Size1 = FVector(Width * 0.75f, Length * 1.2f, 1.f);
	P.Color0 = C0; P.Color1 = C1; P.Alpha0 = 0.95f; P.Alpha1 = 0.f; P.Hold = 0.25f;
	P.Life = Life;
	H->Spawn(P);
	return true;
}

void RobotMuzzleFlash::Draw(const UObject* W, const FVector& O, const FVector& InDir, const FRobotMuzzleFlash& F)
{
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H) return;
	const FVector Dir = InDir.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	FRandomStream Rng(FMath::Rand());
	TArray<FCard> Cards;
	Plan(F, Dir, Rng, Cards);
	for (const FCard& C : Cards)
	{
		const FVector Root = O + C.Axis * C.Root * RD_M;
		const FLinearColor C0 = Hot(F.Color, C.Part == 1 ? 0.7f : 0.3f, C.Bright), C1 = Hot(F.Color, 0.f, C.Bright * 0.3f);
		if (!Card(H, Root, C.Axis, C.Length, C.Width, C0, C1, C.Life, F.Carry))
			Ray(H, Root, C.Axis, C.Length * 0.6f, C.Length, C.Width * 0.3f, C.Width * 0.1f, C0, C1, C.Life, F.Carry); // no flame art: thin tongues, still no ball
	}
	// the smoke the shot leaves: thrown forward, then it hangs and drifts (drawn only, hides nothing from sensors)
	if (F.Smoke > 0.f && FMath::FRand() < 0.45f + 0.55f * F.Smoke)
	{
		FVector Rt, Up; Basis(Dir, Rt, Up);
		FRobotParticle P;
		P.Look = ERobotFxLook::Smoke;
		P.Pos = O + Dir * FMath::FRandRange(8.f, 25.f);
		P.Vel = F.Carry + Dir * FMath::FRandRange(2.f, 5.f) * (0.5f + F.Smoke) + Up * FMath::FRandRange(0.1f, 0.5f) + Rt * FMath::FRandRange(-0.4f, 0.4f);
		P.Drag = 1.8f; P.Gravity = -0.25f; P.WindBorne = 0.7f; P.BuoyancyDelay = 0.08f;
		P.Size0 = FVector(0.05f + 0.12f * F.Smoke); P.Size1 = FVector(0.3f + 0.7f * F.Smoke);
		P.Color0 = P.Color1 = FLinearColor(0.56f, 0.56f, 0.58f);
		P.Alpha0 = 0.12f + 0.16f * F.Smoke; P.FadeIn = 0.06f; P.Life = FMath::FRandRange(0.5f, 0.9f) + 0.7f * F.Smoke;
		H->Spawn(P);
	}
}

void RobotMuzzleFlash::Corona(const UObject* W, const FVector& O, const FVector& InDir, const FLinearColor& Color, float SizeM, int32 Rays, float Life, float Bright, const FVector& Carry)
{
	ARobotFxHost* H = ARobotFxHost::Get(W);
	if (!H) return;
	const FVector Dir = InDir.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
	const float Th = FMath::Clamp(0.01f + 0.012f * SizeM, 0.008f, 0.03f);
	const int32 N = FMath::Clamp(Rays + FMath::RandRange(-1, 2), 3, 16);
	for (int32 I = 0; I < N; ++I)
	{
		// most rays leave forward; a few crawl out sideways across the emitter's face
		const FVector D = FMath::VRandCone(Dir, FMath::DegreesToRadians(I % 3 == 2 ? 85.f : 40.f));
		const float L = SizeM * FMath::FRandRange(0.3f, 1.f);
		Ray(H, O + D * 2.f, D, L * 0.8f, L, Th, Th * 0.3f, Hot(Color, 0.55f, Bright * FMath::FRandRange(0.7f, 1.1f)), Hot(Color, 0.f, Bright * 0.2f), Life * FMath::FRandRange(0.6f, 1.1f), Carry);
	}
}

FRobotMuzzleFlash RobotMuzzleFlash::ForKick(float Kick)
{
	const float K = FMath::Clamp(Kick, 0.f, 1.f), Sq = FMath::Sqrt(K);
	FRobotMuzzleFlash F;
	F.Length = 0.22f + 0.75f * Sq;
	F.Width = 0.13f + 0.25f * Sq;
	F.Petals = K < 0.15f ? 3 : K < 0.5f ? 4 : 5;
	F.PetalAngle = 50.f;
	F.PetalLength = 0.5f;
	F.Bright = 6.f + 3.f * K;
	F.Life = 0.04f + 0.035f * K;
	F.Smoke = 0.25f + 0.75f * K;
	return F;
}

FVector RobotMuzzleFlash::CarryOf(const UObject* W)
{
	const ARobotPawn* Robot = Cast<ARobotPawn>(W);
	return Robot ? Robot->Vel : FVector::ZeroVector;
}
