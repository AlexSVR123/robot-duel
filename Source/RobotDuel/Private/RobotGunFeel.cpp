#include "RobotGunFeel.h"
#include "RobotCockpitShapes.h" // RDCab::Recoil: one measure of a gun's kick, for the cabin and for the gun itself
#include "RobotArt.h"
#include "RobotCockpitSound.h" // the synthesised clips: the knock of recoil and the clack of the barrel coming home
#include "RobotCombat.h"
#include "RobotDuelData.h"
#include "RobotDuelTypes.h"
#include "RobotFx.h"
#include "RobotNet.h"
#include "RobotPawn.h"
#include "RobotSound.h"
#include "RobotWeaponFx.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

// See RobotGunFeel.h. Units as in the effect code: positions in cm, sizes in metres, velocities in m/s.

namespace
{
	TAutoConsoleVariable<int32> CVarGunFeel(TEXT("rd.GunFeel"), 1,
		TEXT("Robot Duel: 1 = guns slide back when they fire, with muzzle blast, powder smoke, ground dust and heat shimmer. 0 = the plain muzzle flash only."), ECVF_Default);

	TAutoConsoleVariable<int32> CVarGunFeelSound(TEXT("rd.GunFeelSound"), 1,
		TEXT("Robot Duel: 1 = a heavy gun adds the knock of its recoil and the clack of its barrel coming home to its report. 0 = the report only."), ECVF_Default);

	/** A gun that has fired lately. */
	struct FGun
	{
		TWeakObjectPtr<USceneComponent> Mount;  // the cradle the gun elevates in: the muzzle's parent
		TWeakObjectPtr<USceneComponent> Muzzle;
		TWeakObjectPtr<ARobotPawn> Robot;
		FName Part;
		FVector Rest = FVector::ZeroVector;     // where the cradle sits on its arm when the gun is in battery
		float X = 0.f, Push = 0.f, Travel = 0.f, Return = 12.f;
		float Kick = 0.f;
		/** 0..1: how much powder it has burnt in the last seconds. Smoke curls off the muzzle while this lasts. */
		float Warm = 0.f, SmokeT = 0.f, LastShot = -9.f;
		/** The barrel is on its way back and has not yet been heard to come home. */
		bool bClack = false;
	};
	TArray<FGun> Guns;
	float ShimmerT = 0.f;

	float R(float A, float B) { return FMath::FRandRange(A, B); }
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
	/** Where the picture is drawn from: effects nobody can see are not made. */
	bool Viewer(const UWorld* World, FVector& Eye)
	{
		const APlayerController* PC = World ? World->GetFirstPlayerController() : nullptr;
		if (!PC) return false;
		FRotator Rot;
		PC->GetPlayerViewPoint(Eye, Rot);
		return true;
	}

	/** A tongue of burning gas from Base along Dir: grows from L0 to L1 metres while it fades. */
	void Tongue(ARobotFxHost* H, const FVector& Base, const FVector& Dir, float L0, float L1, float W0, float W1, const FLinearColor& C0, const FLinearColor& C1, float Life)
	{
		FRobotParticle P;
		P.Shape = ERobotFxShape::Cube;
		P.Pos = Base + Dir * (L0 + L1) * 0.25f * RD_M;
		P.Rot = FRotationMatrix::MakeFromX(Dir).ToQuat() * FQuat(FVector::ForwardVector, R(-PI, PI));
		P.Size0 = FVector(L0, W0, W0); P.Size1 = FVector(L1, W1, W1);
		P.Color0 = C0; P.Color1 = C1; P.Alpha0 = 0.85f; P.Life = Life;
		H->Spawn(P);
	}
	/** The pressure front as a thin ring that opens across the barrel line (or flat on the ground) and is gone. */
	void AirRing(ARobotFxHost* H, const FVector& Pos, const FVector& Normal, float R0, float R1, const FLinearColor& C, float Life, float Alpha)
	{
		FRobotParticle P;
		P.Look = ERobotFxLook::Ring; P.Shape = ERobotFxShape::Plane;
		P.Pos = Pos; P.Rot = FRotationMatrix::MakeFromZ(Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector)).ToQuat();
		P.Size0 = FVector(R0 * 2.f, R0 * 2.f, 1.f); P.Size1 = FVector(R1 * 2.f, R1 * 2.f, 1.f);
		P.Color0 = C; P.Color1 = C * 0.2f; P.Alpha0 = Alpha; P.Life = Life;
		H->Spawn(P);
	}
	/** Powder smoke or dust. Drawn only: unlike FRobotFx::Smoke it hides nothing from sensors and is not sent to clients. */
	void Puff(ARobotFxHost* H, const FVector& Pos, const FVector& Vel, float S0, float S1, float Life, const FLinearColor& Tone, float Alpha)
	{
		FRobotParticle P;
		P.Look = ERobotFxLook::Smoke;
		P.Pos = Pos; P.Vel = Vel; P.Drag = 1.7f; P.Gravity = -0.25f;
		P.Size0 = FVector(S0); P.Size1 = FVector(S1);
		P.Color0 = P.Color1 = Tone;
		P.Alpha0 = Alpha; P.FadeIn = 0.08f; P.Life = Life;
		H->Spawn(P);
	}
	const FLinearColor Powder(0.42f, 0.42f, 0.44f), Dust(0.36f, 0.30f, 0.22f), Fire(1.f, 0.62f, 0.26f), Ion(0.62f, 0.89f, 1.f);

	/** The blast of a gun close to the ground lifts a skirt of dust under its muzzle. */
	void GroundBlast(const UObject* W, ARobotFxHost* H, const FVector& O, const FVector& Dir, float Kick)
	{
		FVector G;
		if (!FRobotFx::GroundUnder(W, O + Dir * 120.f, 380.f, G)) return;
		const float K = Kick * FMath::Clamp(1.2f - float(O.Z - G.Z) / 380.f, 0.2f, 1.f); // a high barrel only stirs it
		FVector Flat(Dir.X, Dir.Y, 0.f);
		Flat = Flat.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
		for (int32 I = 0; I < 4; ++I)
		{
			const FVector Out = Flat.RotateAngleAxis(R(-75.f, 75.f), FVector::UpVector);
			Puff(H, G + Out * R(30.f, 110.f) + FVector(0.f, 0.f, 15.f), Out * R(2.f, 5.f) * K + FVector(0.f, 0.f, R(0.3f, 0.9f)), 0.25f, 0.8f + 1.2f * K, R(1.2f, 2.f), Dust, 0.3f);
		}
		AirRing(H, G + FVector(0.f, 0.f, 4.f), FVector::UpVector, 0.3f, 1.4f + 2.4f * K, FLinearColor(0.6f, 0.5f, 0.4f), 0.22f, 0.22f);
	}
}

float FRobotGunFeel::Kick(const FWeaponDef& D)
{
	return float(RDCab::Recoil(TCHAR_TO_UTF8(*D.Kind), D.Damage, FMath::Max(1, D.Pellets), D.Impulse));
}

float FRobotGunFeel::TravelCm(float Kick, bool bRocket)
{
	if (Kick <= 0.05f) return 0.f; // beams, arcs and flame throwers have nothing to throw back
	return FMath::Lerp(1.f, 26.f, FMath::Pow(FMath::Clamp(Kick, 0.f, 1.f), 0.9f)) * (bRocket ? 0.25f : 1.f); // the rocket leaves; its pod only rocks
}

bool FRobotGunFeel::HasAction(const FString& Kind, float Kick)
{
	// a breech and a buffer: cannon, shotguns, mortars and rail guns. Machine guns cycle too fast to pick out, and
	// nothing slides in a rocket pod or a plasma coil.
	return Kick >= 0.18f && (Kind == TEXT("bullet") || Kind == TEXT("shell") || Kind == TEXT("rail"));
}

void FRobotGunFeel::Slide(float& X, float& Push, float Travel, float Return, float Dt)
{
	if (Dt <= 0.f) return;
	if (Push > 0.f)
	{
		// thrown back within a couple of frames, whatever the frame rate
		X = FMath::Lerp(X, Travel, 1.f - FMath::Exp(-Dt * 90.f));
		Push -= Dt * 28.f;
	}
	else X *= FMath::Exp(-Dt * Return); // then the buffer eases it forward
}

void FRobotGunFeel::Shot(const UObject* W, const FVector& O, const FVector& InDir, const FWeaponDef* D, float Scale, bool bEnergy)
{
	if (CVarGunFeel.GetValueOnGameThread() <= 0) return;
	UWorld* World = W ? W->GetWorld() : nullptr;
	if (!World || !World->IsGameWorld() || World->GetNetMode() == NM_DedicatedServer) return;
	const FVector Dir = InDir.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);

	// ---- whose muzzle was that? The host and your own guns name the robot; a shot a client is told about only has its place.
	ARobotPawn* Owner = nullptr;
	const FRobotWeapon* Gun = nullptr;
	{
		float Best = FMath::Square(FRobotNet::bReplaying ? 300.f : 90.f); // a robot seen over the network is drawn a moment behind
		auto Try = [&](ARobotPawn* Robot)
		{
			for (const FRobotWeapon& G : Robot->Weapons)
			{
				if (!G.Muzzle) continue;
				const float Dq = float(FVector::DistSquared(G.Muzzle->GetComponentLocation(), O));
				if (Dq < Best) { Best = Dq; Owner = Robot; Gun = &G; }
			}
		};
		if (const ARobotPawn* Self = Cast<ARobotPawn>(W)) Try(const_cast<ARobotPawn*>(Self));
		else if (const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(W))
			for (ARobotPawn* Robot : C->AllRobots())
				if (Robot && FVector::DistSquared(Robot->GetActorLocation(), O) < FMath::Square(2000.f)) Try(Robot);
	}
	const FWeaponDef* Def = D ? D : Gun ? &Gun->Fit.Def : nullptr;
	const FString Kind = Def ? Def->Kind : FString(bEnergy ? TEXT("beam") : TEXT("bullet"));
	const float K = Def ? Kick(*Def) : float(RDCab::Recoil(TCHAR_TO_UTF8(*Kind), FMath::Max(0.f, (Scale - 0.8f) / 0.004f), 1, 0.0));
	const bool bPowder = Kind == TEXT("bullet") || Kind == TEXT("shell");
	const bool bRocket = Kind == TEXT("rocket");
	const bool bOwnShow = D && FRobotWeaponFx::Style(*D) != ERobotGunFx::None; // a fusion gun brings its own blast

	// ---- the gun is thrown back in its cradle
	const float Travel = TravelCm(K, bRocket);
	if (Gun && Owner && Travel > 0.f && !(Def && Def->bHold))
		if (USceneComponent* Mount = Gun->Muzzle->GetAttachParent())
		{
			FGun* G = Guns.FindByPredicate([Mount](const FGun& Other) { return Other.Mount.Get() == Mount; });
			if (!G)
			{
				G = &Guns.AddDefaulted_GetRef();
				G->Mount = Mount; G->Muzzle = Gun->Muzzle.Get(); G->Robot = Owner; G->Part = Gun->PartKey;
				G->Rest = Mount->GetRelativeLocation();
			}
			G->Travel = Travel; G->Return = ReturnRate(K); G->Push = 1.f; G->Kick = K;
			G->bClack = FRobotGunFeel::HasAction(Kind, K);
			if (bPowder) G->Warm = FMath::Min(1.f, G->Warm + 0.1f + 0.5f * K);
			G->LastShot = float(World->GetTimeSeconds());
		}

	// ---- what the shot does to the air
	ARobotFxHost* H = ARobotFxHost::Get(W);
	FVector Eye;
	if (!H || !Viewer(World, Eye)) return;
	const float Far = float(FVector::Dist(Eye, O)) / RD_M;
	if (Far > 180.f) return;
	// the knock of the recoil under the report. In the cabin your own guns already come through the frame (RobotCockpit.cpp).
	if (HasAction(Kind, K) && K > 0.3f && Far < 50.f && CVarGunFeelSound.GetValueOnGameThread() > 0
		&& !(FRobotSound::CabinMuffle > 0.f && FVector::DistSquared(O, FRobotSound::CabinPos) < FMath::Square(700.f)))
		FRobotCabinSound::PlayAt(World, K > 0.55f ? ERobotCabinShot::ThumpLarge : ERobotCabinShot::ThumpMedium, O, 0.22f + 0.4f * K, 1.f + R(-0.05f, 0.05f));
	const bool bClose = Far < 70.f;
	const float Sq = FMath::Sqrt(K), Fine = H->FineDetail();
	FVector Rt, Up;
	Basis(Dir, Rt, Up);
	if (!bOwnShow)
	{
		if (bPowder)
		{
			// the tongue: longer than it is wide and gone in a twentieth of a second, so it never hides the target
			Tongue(H, O, Dir, 0.2f + 0.5f * Sq, 0.5f + 2.2f * K, 0.07f + 0.16f * Sq, 0.03f, Hot(Fire, 0.5f, 9.f), Hot(Fire, 0.f, 1.5f), 0.04f + 0.03f * K);
			if (K > 0.28f)
			{
				// a cannon's brake throws part of the blast out sideways
				for (int32 S = -1; S <= 1; S += 2)
					Tongue(H, O - Dir * 8.f, (Rt * float(S) + Dir * 0.25f).GetSafeNormal(), 0.15f, 0.5f + 1.1f * K, 0.08f, 0.03f, Hot(Fire, 0.35f, 7.f), Hot(Fire, 0.f, 1.2f), 0.05f);
				AirRing(H, O + Dir * 12.f, Dir, 0.12f, 0.6f + 1.6f * K, FLinearColor(1.f, 0.9f, 0.75f), 0.09f, 0.3f);
			}
			// powder smoke: thrown forward, then it hangs and drifts
			const int32 Puffs = !bClose ? (K > 0.3f ? 1 : 0) : K > 0.45f ? 3 : K > 0.18f ? 2 : FMath::FRand() < 0.3f * Fine ? 1 : 0;
			for (int32 I = 0; I < Puffs; ++I)
				Puff(H, O + Dir * R(15.f, 60.f) * (1.f + K), Dir * R(1.5f, 4.f) * (0.6f + K) + Up * R(0.1f, 0.5f) + Rt * R(-0.5f, 0.5f),
					0.12f + 0.25f * Sq, 0.5f + 1.3f * Sq, R(0.9f, 1.6f) + K, Powder, 0.3f);
			if (K > 0.18f) H->Flash(O + Dir * 25.f, Fire, 0.5f + 3.f * K, 4.f + 8.f * K, 0.05f + 0.04f * K);
			if (K > 0.3f && bClose) GroundBlast(W, H, O, Dir, K);
		}
		else if (Kind == TEXT("rail"))
		{
			// no powder: the slug leaves a crack of ionised air, one ring at the rails and one a little down the line
			AirRing(H, O + Dir * 10.f, Dir, 0.1f, 0.9f + K, Ion, 0.1f, 0.5f);
			AirRing(H, O + Dir * 90.f, Dir, 0.08f, 0.6f + 0.7f * K, Ion, 0.13f, 0.35f);
			H->Flash(O, Ion, 1.5f + 2.f * K, 9.f, 0.07f);
			if (K > 0.3f && bClose) GroundBlast(W, H, O, Dir, K * 0.7f);
		}
		else if (Kind == TEXT("plasma"))
			AirRing(H, O + Dir * 8.f, Dir, 0.08f, 0.35f + 0.5f * K, Def ? URobotDuelDataSubsystem::HexColor(Def->Col, FLinearColor(0.45f, 1.f, 0.6f)) : FLinearColor(0.45f, 1.f, 0.6f), 0.08f, 0.4f);
		else if (bRocket && bClose)
		{
			// the motor lights in the tube: smoke out of the back of the pod
			for (int32 I = 0; I < 2; ++I)
				Puff(H, O - Dir * R(90.f, 160.f), -Dir * R(3.f, 6.f) + Up * R(0.2f, 0.8f) + Rt * R(-0.6f, 0.6f), 0.3f, 1.1f, R(1.2f, 1.8f), Powder, 0.3f);
			H->Flash(O - Dir * 60.f, Fire, 1.2f, 6.f, 0.08f);
		}
	}
	// hot gas in front of the muzzle bends the picture for a moment: every heavy shot, one light shot in four
	if (bClose && (K > 0.12f || FMath::FRand() < 0.25f * Fine))
		FRobotFx::Haze(W, O + Dir * (30.f + 60.f * K), 0.35f + 0.9f * Sq, 0.35f + 0.5f * K, 0.5f + 0.5f * Sq, Dir * (1.f + 3.f * K) + FVector(0.f, 0.f, 0.7f));
}

void FRobotGunFeel::Tick(UWorld* World, float Dt)
{
	if (!World) return;
	const bool bOn = CVarGunFeel.GetValueOnGameThread() > 0;
	const float Now = float(World->GetTimeSeconds());
	FVector Eye = FVector::ZeroVector;
	const bool bViewer = Viewer(World, Eye);
	ARobotFxHost* H = nullptr;
	for (int32 I = Guns.Num() - 1; I >= 0; --I)
	{
		FGun& G = Guns[I];
		USceneComponent* Mount = G.Mount.Get();
		const ARobotPawn* Robot = G.Robot.Get();
		if (!Mount || !Robot) { Guns.RemoveAtSwap(I); continue; }
		if (Mount->GetWorld() != World) continue;
		const FRobotPart* Part = Robot->Part(G.Part);
		if (!Part || Part->bDestroyed || Part->bDetached) { Guns.RemoveAtSwap(I); continue; } // a wrecked gun stays as it fell
		Slide(G.X, G.Push, G.Travel, G.Return, Dt);
		G.Warm = FMath::Max(0.f, G.Warm - Dt * 0.4f);
		const bool bDone = !bOn || (G.Push <= 0.f && G.X < 0.02f && G.Warm <= 0.f);
		if (bDone) G.X = 0.f;
		// back along its own barrel line, so the muzzle still points where the shot goes
		Mount->SetRelativeLocation(G.Rest - Mount->GetRelativeRotation().RotateVector(FVector::ForwardVector) * G.X);
		if (bDone) { Guns.RemoveAtSwap(I); continue; }

		// home again: the barrel meets its stop, a light cannon with a sharp clack, a siege gun with a slow heavy one
		if (G.bClack && G.Push <= 0.f && G.X < G.Travel * 0.2f)
		{
			G.bClack = false;
			const FVector At = Mount->GetComponentLocation();
			if (bViewer && Dt > 0.f && CVarGunFeelSound.GetValueOnGameThread() > 0 && FVector::DistSquared(Eye, At) < FMath::Square(70.f * RD_M))
				FRobotCabinSound::PlayAt(World, ERobotCabinShot::Breech, At, 0.2f + 0.45f * G.Kick, ActionPitch(G.Kick) + R(-0.04f, 0.04f));
		}

		// smoke still curling off the muzzle of a gun that has just fired a burst
		const USceneComponent* Muzzle = G.Muzzle.Get();
		if (G.Warm <= 0.12f || Now - G.LastShot < 0.1f || Dt <= 0.f || !Muzzle || !bViewer) continue;
		G.SmokeT -= Dt;
		if (G.SmokeT > 0.f) continue;
		G.SmokeT = R(0.05f, 0.11f) / FMath::Max(0.3f, G.Warm);
		const FVector At = Muzzle->GetComponentLocation();
		if (FVector::DistSquared(Eye, At) > FMath::Square(60.f * RD_M)) continue;
		if (!H) H = ARobotFxHost::Get(World);
		if (!H) continue;
		Puff(H, At, Muzzle->GetForwardVector() * R(0.2f, 0.6f) + FVector(R(-0.15f, 0.15f), R(-0.15f, 0.15f), R(0.5f, 0.9f)),
			0.06f + 0.08f * G.Kick, 0.3f + 0.4f * G.Kick, R(0.9f, 1.5f), Powder, 0.2f * FMath::Min(1.f, G.Warm * 1.5f));
	}

	// ---- hot barrels shimmer: lasers and flame throwers as much as cannon
	ShimmerT -= Dt;
	if (!bOn || Dt <= 0.f || ShimmerT > 0.f || !bViewer) return;
	ShimmerT = 0.09f;
	if (!FRobotArt::HazeMaterial()) return;
	const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(World);
	if (!C) return;
	for (const ARobotPawn* Robot : C->AllRobots())
	{
		if (!Robot || FVector::DistSquared(Eye, Robot->GetActorLocation()) > FMath::Square(60.f * RD_M)) continue;
		for (const FRobotWeapon& Gun : Robot->Weapons)
		{
			const float Heat = Gun.HeatFraction();
			if (Heat < 0.3f || !Gun.Muzzle || FMath::FRand() > (Heat - 0.3f) / 0.7f) continue;
			const FRobotPart* Part = Robot->Part(Gun.PartKey);
			if (!Part || Part->bDestroyed || Part->bDetached) continue;
			FRobotFx::Haze(World, Gun.Muzzle->GetComponentLocation() - Gun.Muzzle->GetForwardVector() * R(0.f, 70.f) + FVector(0.f, 0.f, 12.f),
				R(0.3f, 0.55f), R(0.6f, 0.9f), FMath::Clamp(Heat * 1.1f - 0.1f, 0.f, 1.f), FVector(0.f, 0.f, R(0.7f, 1.2f)));
		}
	}
}

void FRobotGunFeel::Clear(UWorld* World)
{
	for (int32 I = Guns.Num() - 1; I >= 0; --I)
	{
		USceneComponent* Mount = Guns[I].Mount.Get();
		if (Mount && Mount->GetWorld() != World) continue;
		if (Mount) Mount->SetRelativeLocation(Guns[I].Rest);
		Guns.RemoveAtSwap(I);
	}
}
