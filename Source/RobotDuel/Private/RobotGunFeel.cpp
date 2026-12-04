#include "RobotGunFeel.h"
#include "RobotCockpitShapes.h" // RDCab::Recoil: one measure of a gun's kick, for the cabin and for the gun itself
#include "RobotArt.h"
#include "RobotCockpitSound.h" // the synthesised clips: the knock of recoil and the clack of the barrel coming home
#include "RobotCombat.h"
#include "RobotDuelData.h"
#include "RobotDuelTypes.h"
#include "RobotGunWear.h"
#include "RobotMuzzleFlash.h"
#include "RobotFx.h"
#include "RobotNet.h"
#include "RobotPawn.h"
#include "RobotSound.h"
#include "RobotWeaponFx.h"
#include "RobotWeaponHeatLook.h"
#include "RobotHeatCue.h"
#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"

// See RobotGunFeel.h. Units as in the effect code: positions in cm, sizes in metres, velocities in m/s.

namespace
{
	TAutoConsoleVariable<int32> CVarGunFeel(TEXT("rd.GunFeel"), 1,
		TEXT("Robot Duel: 1 = guns slide back when they fire, with muzzle blast, powder smoke, ground dust and heat shimmer. 0 = the plain muzzle flash only."), ECVF_Default);

	TAutoConsoleVariable<int32> CVarGunFeelSound(TEXT("rd.GunFeelSound"), 1,
		TEXT("Robot Duel: 1 = a heavy gun adds the knock of its recoil and the clack of its barrel coming home to its report. 0 = the report only."), ECVF_Default);

	TAutoConsoleVariable<int32> CVarCasings(TEXT("rd.Casings"), 1,
		TEXT("Robot Duel: 1 = machine guns, cannon, shotguns and mortars throw out their spent cases. 0 = none."), ECVF_Default);
	TAutoConsoleVariable<int32> CVarHotBarrels(TEXT("rd.HotBarrels"), 1,
		TEXT("Robot Duel: 1 = a gun that runs hot glows from the muzzle back. 0 = no glow."), ECVF_Default);
	TAutoConsoleVariable<int32> CVarMuzzleResidue(TEXT("rd.MuzzleResidue"), 1,
		TEXT("Robot Duel: small ballistic muzzle gas/powder flecks and heat-dependent smoke after a burst."), ECVF_Default);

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
		/** When it last threw out a case: a rotary gun shows a stream of brass, not every round. */
		float LastCase = -9.f;
		float LastGas = -9.f;
		int32 SmokeBarrel = 0;
	};
	TArray<FGun> Guns;
	float ShimmerT = 0.f;
	TMap<TWeakObjectPtr<USceneComponent>, float> LastHeatPulse;

	/** A gun whose barrel is hot enough to see. */
	struct FHot
	{
		TWeakObjectPtr<ARobotPawn> Robot;
		int32 Gun = 0;
		TWeakObjectPtr<UStaticMeshComponent> Mesh;
		TWeakObjectPtr<UMaterialInstanceDynamic> Mat;
		float Glow = 0.f;
	};
	TArray<FHot> HotGuns;

	/** Sculpted barrels and independent rotary tubes, with imported guns as fallback. */
	TArray<UStaticMeshComponent*, TInlineAllocator<12>> GunModels(const ARobotPawn& Robot, const FRobotWeapon& W)
	{
		TArray<UStaticMeshComponent*, TInlineAllocator<12>> Models;
		const FRobotPart* Part = Robot.Part(W.PartKey);
		const USceneComponent* Mount = W.Muzzle ? W.Muzzle->GetAttachParent() : nullptr;
		if (!Part || !Mount) return Models;
		for (UStaticMeshComponent* M : Part->Meshes)
			if (M && M->GetStaticMesh() && M->IsAttachedTo(Mount) &&
				(M->ComponentHasTag(TEXT("RotaryBarrel")) || M->ComponentHasTag(TEXT("PhysicalBarrel")) || M->ComponentHasTag(TEXT("RDGunBarrel")))) Models.Add(M);
		if (!Models.IsEmpty()) return Models;
		for (UStaticMeshComponent* M : Part->Meshes)
			if (M && M->GetAttachParent() == Mount && M->GetStaticMesh() && M->GetStaticMesh()->GetName().StartsWith(TEXT("SM_BastionGun"))) Models.Add(M);
		return Models;
	}
	/** How hot this gun should look right now: nothing for a wreck, a cloaked robot or a rocket pod. */
	float WantGlow(const ARobotPawn& Robot, const FRobotWeapon& W)
	{
		if (CVarHotBarrels.GetValueOnGameThread() <= 0 || CVarGunFeel.GetValueOnGameThread() <= 0) return 0.f;
		if (Robot.IsOut() || Robot.CloakT > 0.f || W.Fit.Def.Kind == TEXT("rocket")) return 0.f;
		const FRobotPart* Part = Robot.Part(W.PartKey);
		if (!Part || Part->bDestroyed || Part->bDetached) return 0.f;
		const float Material = FRobotWeaponHeatLook::Sample(W.Fit.Def, W.HeatFraction()).Glow;
		// rd.HeatCues: a gun past half heat, and every locked gun, glows enough to read at fighting distance (RobotHeatCue.h)
		return FRobotHeatCue::Enabled() ? FMath::Max(Material, FRobotHeatCue::ReadGlow(W.HeatFraction(), W.bThermalLocked)) : Material;
	}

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

	/** A tongue of burning gas from Base along Dir: a torn flame card (RobotMuzzleFlash.cpp) about L1 metres long;
	 *  a thin glowing box only if the flame art is missing. */
	void Tongue(ARobotFxHost* H, const FVector& Base, const FVector& Dir, float L0, float L1, float W0, float W1, const FLinearColor& C0, const FLinearColor& C1, float Life, const FVector& Carry = FVector::ZeroVector)
	{
		if (RobotMuzzleFlash::Card(H, Base, Dir, FMath::Lerp(L0, L1, 0.6f) * FMath::FRandRange(0.8f, 1.15f), W0 * 2.2f, C0, C1, Life, Carry)) return;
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
		P.WindBorne = 0.7f; P.BuoyancyDelay = 0.08f;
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

FVector2D FRobotGunFeel::CaseSize(const FWeaponDef& D)
{
	// nothing to throw out: a rail slug is caseless, a rocket takes its motor along, the rest burn no powder
	if (D.Kind != TEXT("bullet") && D.Kind != TEXT("shell")) return FVector2D::ZeroVector;
	// the charge behind one shot decides the calibre; a shotgun shell carries all its pellets
	const float Charge = FMath::Max(0.f, D.Damage) * FMath::Max(1, D.Pellets);
	const float Diameter = FMath::Clamp(0.026f + 0.0105f * FMath::Sqrt(Charge), 0.03f, 0.2f);
	return FVector2D(Diameter * (D.Kind == TEXT("shell") ? 2.4f : 3.2f), Diameter); // a mortar's case is short and fat
}

FLinearColor FRobotGunFeel::HotColor(float Glow)
{
	const float G = FMath::Clamp(Glow, 0.f, 1.f);
	if (G <= 0.f) return FLinearColor(0.f, 0.f, 0.f, 1.f);
	const FLinearColor Dull(0.55f, 0.04f, 0.01f), Orange(1.f, 0.28f, 0.04f), Yellow(1.f, 0.72f, 0.32f);
	FLinearColor C = G < 0.6f ? FMath::Lerp(Dull, Orange, G / 0.6f) : FMath::Lerp(Orange, Yellow, (G - 0.6f) / 0.4f);
	C *= 0.25f + 5.f * G * G; // a dull glow first, bright enough to bloom when the gun is about to lock out
	C.A = 1.f;
	return C;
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

float FRobotGunFeel::PowderDose(float Previous, float Kick, float HeatFraction)
{
	return FMath::Clamp(FMath::Max(FMath::Max(0.f, Previous) + 0.08f + 0.22f * FMath::Sqrt(FMath::Clamp(Kick, 0.f, 1.f)),
		0.65f * FMath::Clamp(HeatFraction, 0.f, 1.f)), 0.f, 1.f);
}

float FRobotGunFeel::CoolPowder(float Dose, float Dt)
{
	return FMath::Clamp(Dose - 0.48f * FMath::Max(0.f, Dt), 0.f, 1.f);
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
	if (Owner && Gun && Def) FRobotGunWear::Shot(Owner, Gun->PartKey, *Def); // each shot leaves a little more soot at the muzzle
	const FString Kind = Def ? Def->Kind : FString(bEnergy ? TEXT("beam") : TEXT("bullet"));
	const float K = Def ? Kick(*Def) : float(RDCab::Recoil(TCHAR_TO_UTF8(*Kind), FMath::Max(0.f, (Scale - 0.8f) / 0.004f), 1, 0.0));
	const bool bPowder = Kind == TEXT("bullet") || Kind == TEXT("shell");
	const bool bRocket = Kind == TEXT("rocket");
	const bool bOwnShow = D && FRobotWeaponFx::Style(*D) != ERobotGunFx::None; // a fusion gun brings its own blast
	FGun* ResidueGun = nullptr;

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
			if (bPowder && CVarMuzzleResidue.GetValueOnGameThread() > 0)
			{
				G->Warm = PowderDose(G->Warm, K, Gun->HeatFraction());
				// Follow a real barrel tip as its carrier coasts and its mount recoils.
				USceneComponent* Tip = Gun->Muzzle.Get();
				float BestTip = TNumericLimits<float>::Max();
				for (USceneComponent* Candidate : Gun->BarrelMuzzles)
					if (Candidate)
					{
						const float Distance = float(FVector::DistSquared(Candidate->GetComponentLocation(), O));
						if (Distance < BestTip) { BestTip = Distance; Tip = Candidate; }
					}
				G->Muzzle = Tip;
			}
			G->LastShot = float(World->GetTimeSeconds());
			ResidueGun = G;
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

	// Short, forward propellant gas and a few incandescent powder grains.
	// They are local visual particles, not sensor-obscuring smoke or impact sparks.
	const float NowGas = float(World->GetTimeSeconds());
	if (bPowder && bClose && CVarMuzzleResidue.GetValueOnGameThread() > 0 &&
		(!ResidueGun || NowGas - ResidueGun->LastGas >= 0.035f / Fine))
	{
		if (ResidueGun) ResidueGun->LastGas = NowGas;
		const FVector Carry = Owner ? Owner->Vel : FVector::ZeroVector;
		Puff(H, O + Dir * 4.f, Carry + Dir * R(3.f, 7.f) + Up * 0.12f,
			0.035f + 0.05f * Sq, 0.14f + 0.35f * Sq, R(0.15f, 0.24f), FLinearColor(0.6f, 0.61f, 0.63f), 0.12f + 0.08f * K);
		if (Far < 40.f && FMath::FRand() < (0.15f + 0.32f * K) * Fine)
		{
			const int32 Grains = K > 0.65f && FMath::FRand() < 0.2f ? 2 : 1;
			for (int32 Grain = 0; Grain < Grains; ++Grain)
			{
				FRobotParticle P;
				P.Pos = O + Dir * 6.f;
				P.Vel = Carry + Dir * R(4.f, 11.f) + Rt * R(-0.4f, 0.4f) + Up * R(-0.2f, 0.3f);
				P.Gravity = 3.f; P.Drag = 3.2f; P.WindBorne = 0.25f;
				P.Size0 = FVector(R(0.007f, 0.012f)); P.Size1 = FVector(0.001f);
				P.Stretch = 0.002f; P.Color0 = FLinearColor(4.f, 1.9f, 0.5f); P.Color1 = FLinearColor(0.3f, 0.035f, 0.002f);
				P.Alpha0 = 0.65f; P.Life = R(0.06f, 0.13f);
				H->Spawn(P);
			}
		}
	}

	// ---- brass: the spent case is thrown clear of the breech, to the outside of the arm
	if (bPowder && Gun && Owner && Def && Far < 60.f && CVarCasings.GetValueOnGameThread() > 0)
		if (const USceneComponent* Mount = Gun->Muzzle->GetAttachParent())
		{
			FGun* G = Guns.FindByPredicate([Mount](const FGun& Other) { return Other.Mount.Get() == Mount; });
			const float Now = float(World->GetTimeSeconds());
			const FVector2D Case = CaseSize(*Def);
			if (G && Case.X > 0.f && Now - G->LastCase >= 0.11f * (2.f - Fine))
			{
				G->LastCase = Now;
				const FVector Breech = Mount->GetComponentLocation(), Fwd = Mount->GetForwardVector(), UpV = Mount->GetUpVector();
				const FVector Out = Mount->GetRightVector() * (Gun->Fit.Slot.EndsWith(TEXT("L")) ? -1.f : 1.f);
				FRobotParticle C;
				C.Look = ERobotFxLook::Brass; C.Shape = ERobotFxShape::Cube;
				C.Pos = Breech + Fwd * (float(FVector::Dist(Breech, O)) * 0.22f) + Out * (18.f + Case.Y * 60.f) + UpV * 6.f;
				C.Vel = Owner->Vel + Out * R(2.2f, 4.f) + UpV * R(1.5f, 3.f) - Fwd * R(0.3f, 1.5f); // the robot's own speed carries it along
				C.Gravity = 9.8f; C.Drag = 0.15f; C.bFloor = true;
				C.Size0 = C.Size1 = FVector(Case.X, Case.Y, Case.Y);
				C.Rot = FRotationMatrix::MakeFromX(Fwd).ToQuat() * FQuat(FVector::ForwardVector, R(-PI, PI));
				C.Spin = R(8.f, 20.f) * (FMath::RandBool() ? 1.f : -1.f); // end over end
				C.Life = R(1.5f, 2.2f);
				H->Spawn(C);
			}
		}
	if (!bOwnShow)
	{
		if (bPowder)
		{
			// the tongue: longer than it is wide and gone in a twentieth of a second, so it never hides the target
			// (the flash itself, petals and all, is FRobotFx::Muzzle's; this is the long reach of a big round's gas)
			const FVector Carry = Owner ? Owner->Vel : FVector::ZeroVector;
			if (K > 0.12f)
				Tongue(H, O, Dir, 0.2f + 0.5f * Sq, 0.5f + 2.2f * K, 0.07f + 0.16f * Sq, 0.03f, Hot(Fire, 0.5f, 7.f), Hot(Fire, 0.f, 1.5f), 0.04f + 0.03f * K, Carry);
			if (K > 0.28f)
				// a cannon's brake throws part of the blast out sideways
				for (int32 S = -1; S <= 1; S += 2)
					Tongue(H, O - Dir * 8.f, (Rt * float(S) + Dir * 0.25f + Up * FMath::FRandRange(-0.15f, 0.15f)).GetSafeNormal(), 0.15f, 0.5f + 1.1f * K, 0.08f, 0.03f, Hot(Fire, 0.35f, 6.f), Hot(Fire, 0.f, 1.2f), 0.05f, Carry);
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
			H->Flash(O + Dir * 30.f, Ion, 1.f + 1.5f * K, 9.f, 0.07f); // ahead of the rails, so it does not burn the gun white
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
	// A thin gas pulse, separate from the slower plume over hot metal. Cap each
	// muzzle's pulse rate so rapid fire cannot stack opaque-looking lens bubbles.
	if (bClose && Def)
	{
		bool Pulse = false;
		if (Gun && Gun->Muzzle)
		{
			float& Last = LastHeatPulse.FindOrAdd(TWeakObjectPtr<USceneComponent>(Gun->Muzzle.Get()), -10.f);
			if (NowGas - Last >= .14f) { Last = NowGas; Pulse = true; }
		}
		else Pulse = FMath::FRand() < .2f * Fine;
		if (Pulse)
		{
			const auto HeatLook = FRobotWeaponHeatLook::Sample(*Def, Gun ? Gun->HeatFraction() : .3f);
			FRobotFx::Haze(W, O + Dir * (25.f + 35.f * K), .55f + .5f * Sq,
				.18f + .12f * HeatLook.SourceHeat, .018f + .025f * HeatLook.SourceHeat,
				(Owner ? Owner->Vel : FVector::ZeroVector) + Dir * (1.f + 2.f * K) + FVector(0.f, 0.f, .4f));
		}
	}
}

void FRobotGunFeel::Tick(UWorld* World, float Dt)
{
	if (!World) return;
	const bool bOn = CVarGunFeel.GetValueOnGameThread() > 0;
	const float Now = float(World->GetTimeSeconds());
	for (auto It = LastHeatPulse.CreateIterator(); It; ++It) if (!It.Key().IsValid()) It.RemoveCurrent();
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
		G.Warm = CoolPowder(G.Warm, Dt);
		if (Robot->IsOut() || Robot->CloakT > 0.f || CVarMuzzleResidue.GetValueOnGameThread() <= 0) G.Warm = 0.f;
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
		if (G.Warm <= 0.035f || Now - G.LastShot < 0.08f || Dt <= 0.f || !Muzzle || !bViewer) continue;
		G.SmokeT -= Dt;
		if (G.SmokeT > 0.f) continue;
		if (G.Warm > 0.45f)
			for (const FRobotWeapon& Gun : Robot->Weapons)
				if (Gun.PartKey == G.Part && Gun.BarrelMuzzles.Num())
				{
					Muzzle = Gun.BarrelMuzzles[G.SmokeBarrel++ % Gun.BarrelMuzzles.Num()].Get();
					break;
				}
		if (!Muzzle || !Muzzle->IsVisible()) continue;
		const FVector At = Muzzle->GetComponentLocation();
		if (FVector::DistSquared(Eye, At) > FMath::Square(60.f * RD_M)) continue;
		if (!H) H = ARobotFxHost::Get(World);
		if (!H) continue;
		G.SmokeT = FMath::Lerp(0.24f, 0.1f, G.Warm) / H->FineDetail();
		Puff(H, At + Muzzle->GetForwardVector() * 2.f, Robot->Vel * 0.7f + Muzzle->GetForwardVector() * R(0.12f, 0.4f) + FVector(R(-0.1f, 0.1f), R(-0.1f, 0.1f), R(0.22f, 0.5f)),
			0.035f + 0.055f * G.Kick, 0.18f + 0.25f * G.Kick, R(0.55f, 0.95f), Powder, 0.18f * FMath::Clamp(G.Warm * 1.4f, 0.f, 1.f));
	}

	// ---- barrels that glow: the heat soaks in quickly and leaves slowly
	for (int32 I = HotGuns.Num() - 1; I >= 0; --I)
	{
		FHot& Barrel = HotGuns[I];
		const ARobotPawn* Robot = Barrel.Robot.Get();
		UStaticMeshComponent* Mesh = Barrel.Mesh.Get();
		UMaterialInstanceDynamic* Mat = Barrel.Mat.Get();
		if (Mesh && Mesh->GetWorld() != World) continue;
		const float Want = Robot && Mesh && Mat && Robot->Weapons.IsValidIndex(Barrel.Gun) ? WantGlow(*Robot, Robot->Weapons[Barrel.Gun]) : 0.f;
		if (Want <= 0.f && (!Robot || !Mesh || !Mat || Robot->IsOut() || Robot->CloakT > 0.f)) Barrel.Glow = 0.f; // a wreck or a cloak goes dark at once
		else Barrel.Glow += (Want - Barrel.Glow) * (1.f - FMath::Exp(-Dt / (Want > Barrel.Glow ? 0.35f : 1.6f)));
		if (Barrel.Glow < 0.01f && Want <= 0.f)
		{
			if (Mesh && Mesh->GetOverlayMaterial() == Mat) Mesh->SetOverlayMaterial(nullptr);
			HotGuns.RemoveAtSwap(I);
			continue;
		}
		Mat->SetVectorParameterValue(TEXT("HotColor"), HotColor(Barrel.Glow));
	}

	// ---- hot barrels shimmer: lasers and flame throwers as much as cannon
	ShimmerT -= Dt;
	if (!bOn || Dt <= 0.f || ShimmerT > 0.f || !bViewer) return;
	ShimmerT = 0.16f;
	const URobotCombatSubsystem* C = URobotCombatSubsystem::Get(World);
	if (!C) return;
	UMaterialInterface* HotMetal = CVarHotBarrels.GetValueOnGameThread() > 0 ? FRobotArt::HotMetalMaterial() : nullptr;
	const bool bHaze = FRobotArt::HazeMaterial() != nullptr;
	if (!HotMetal && !bHaze) return;
	for (ARobotPawn* Robot : C->AllRobots())
	{
		if (!Robot) continue;
		const float Away = float(FVector::DistSquared(Eye, Robot->GetActorLocation()));
		// a gun that has just become hot enough to see gets its glow: the overlay is fitted to where its muzzle is
		if (HotMetal && Away < FMath::Square(160.f * RD_M))
			for (int32 I = 0; I < Robot->Weapons.Num(); ++I)
			{
				const FRobotWeapon& Gun = Robot->Weapons[I];
				if (WantGlow(*Robot, Gun) <= 0.02f) continue;
				for (UStaticMeshComponent* Mesh : GunModels(*Robot, Gun))
				{
					if (Mesh->GetOverlayMaterial() || HotGuns.ContainsByPredicate([Mesh](const FHot& Other) { return Other.Mesh.Get() == Mesh; })) continue;
					UMaterialInstanceDynamic* Mat = UMaterialInstanceDynamic::Create(HotMetal, Mesh);
					if (!Mat) continue;
					// A standalone tube's local cylinder axis differs from an imported gun's X.
					// Heat its metal uniformly; the receiver/clamps are deliberately not tagged.
					const bool Tube = !Mesh->ComponentHasTag(TEXT("RDGunArt")) &&
						(Mesh->ComponentHasTag(TEXT("RotaryBarrel")) || Mesh->ComponentHasTag(TEXT("PhysicalBarrel")));
					const float Front = float(Mesh->GetComponentTransform().InverseTransformPosition(Gun.Muzzle->GetComponentLocation()).X);
					Mat->SetScalarParameterValue(TEXT("HotFrom"), Tube ? -100.f : Front * 0.45f);
					Mat->SetScalarParameterValue(TEXT("HotTo"), Tube ? -99.f : Front);
					Mat->SetVectorParameterValue(TEXT("HotColor"), FLinearColor(0.f, 0.f, 0.f, 1.f));
					Mesh->SetOverlayMaterial(Mat);
					FHot& Barrel = HotGuns.AddDefaulted_GetRef();
					Barrel.Robot = Robot; Barrel.Gun = I; Barrel.Mesh = Mesh; Barrel.Mat = Mat;
				}
			}
		if (!bHaze || Away > FMath::Square(60.f * RD_M)) continue;
		for (const FRobotWeapon& Gun : Robot->Weapons)
		{
			const auto HeatLook = FRobotWeaponHeatLook::Sample(Gun.Fit.Def, Gun.HeatFraction());
			if (HeatLook.Strength <= .01f || !Gun.Muzzle) continue;
			const FRobotPart* Part = Robot->Part(Gun.PartKey);
			if (!Part || Part->bDestroyed || Part->bDetached) continue;
			const FVector Up = Gun.Muzzle->GetUpVector(), Side = Gun.Muzzle->GetRightVector();
			FRobotFx::Haze(World, Gun.Muzzle->GetComponentLocation() - Gun.Muzzle->GetForwardVector() * R(12.f, 80.f)
				+ Side * R(-15.f, 15.f) + Up * R(8.f, 22.f), HeatLook.SizeM * R(.9f, 1.1f),
				HeatLook.Life, HeatLook.Strength, Robot->Vel * .7f + FVector(0.f, 0.f, HeatLook.RiseMs));
		}
	}
}

void FRobotGunFeel::Clear(UWorld* World)
{
	for (auto It = LastHeatPulse.CreateIterator(); It; ++It)
		if (!It.Key().IsValid() || It.Key()->GetWorld() == World) It.RemoveCurrent();
	for (int32 I = HotGuns.Num() - 1; I >= 0; --I)
	{
		UStaticMeshComponent* Mesh = HotGuns[I].Mesh.Get();
		if (Mesh && Mesh->GetWorld() != World) continue;
		if (Mesh && Mesh->GetOverlayMaterial() == HotGuns[I].Mat.Get()) Mesh->SetOverlayMaterial(nullptr);
		HotGuns.RemoveAtSwap(I);
	}
	for (int32 I = Guns.Num() - 1; I >= 0; --I)
	{
		USceneComponent* Mount = Guns[I].Mount.Get();
		if (Mount && Mount->GetWorld() != World) continue;
		if (Mount) Mount->SetRelativeLocation(Guns[I].Rest);
		Guns.RemoveAtSwap(I);
	}
}
