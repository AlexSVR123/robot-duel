// Parked cars and line poles of the village (Alesino). Neither ever stands in a robot's way:
//
//  - each is one static mesh component of object type WorldDynamic that ignores every channel but Visibility, so the
//    robots' sweeps (ECC_Pawn; the pawn ignores WorldDynamic besides), the camera boom (ECC_Camera), physics rubble,
//    the AI's ground probes (WorldStatic objects) and the route yield test (ECC_Pawn sweep) all pass through it,
//    while shots, sight lines and blast exposure (Visibility traces) meet the metal, glass and concrete they see;
//  - none is put in Blocks, Pillars or Footprints, so the AI's steering and cover logic do not know them;
//  - a robot that walks onto one flattens it (the trampling test of ARobotArena::Tick, on the server): a car
//    crumples to a wreck the robot drives over, a pole goes over away from the robot and its wires drop;
//  - fire does the same in steps (HitStructure / BlastStructures take its HP like any breakable piece);
//  - the state is a breakable's stage, so it reaches the clients as the same reliable Break event, a client that
//    joins later gets it from ARobotNetGameState::BreakStages, and a new match puts everything back.
//
// A pole's last stage also says which way it fell (ARobotArena::BreakTo: 5..12), so it lies the same way everywhere.
#include "RobotArena.h"
#include "RobotAutumnArt.h"
#include "RobotFx.h"
#include "RobotSound.h"
#include "RobotProjectile.h" // FRobotShapes
#include "RobotVillageScenery.h" // FRobotGround
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"

namespace
{
	/** shots, sight lines and blasts meet it; pawns, the camera, physics rubble and everything else pass through */
	void ShotsOnly(UStaticMeshComponent* C)
	{
		C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		C->SetCollisionObjectType(ECC_WorldDynamic);
		C->SetCollisionResponseToAllChannels(ECR_Ignore);
		C->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(false);
	}
	float PropHash(int32 I, int32 Salt)
	{
		uint32 H = uint32(I) * 374761393u + uint32(Salt) * 668265263u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return ((H ^ (H >> 16)) & 0xffff) / 65535.f;
	}
	void CarLooks(UStaticMeshComponent* C, int32 Stage)
	{
		using A = FRobotAutumnArt;
		// stage 1: the glass is gone; stage 2: the lamps are dead
		A::Slot(C, TEXT("glass"), A::Mat(Stage >= 1 ? TEXT("MI_AL_Dark") : TEXT("MI_AL_CarGlass")));
		A::Slot(C, TEXT("lamp"), A::Mat(Stage >= 2 ? TEXT("MI_AL_Plastic") : TEXT("MI_AL_HeadLamp")));
		A::Slot(C, TEXT("tail"), A::Mat(Stage >= 2 ? TEXT("MI_AL_Dark") : TEXT("MI_AL_TailLamp")));
	}
	/** the wires' three hooks on a pole, in its own space (Tools/Alesino/make_kit.py: pole()) */
	const FVector GWireHook[3] = { FVector(0.f, 34.f, 949.f), FVector(0.f, -34.f, 949.f), FVector(0.f, 34.f, 907.f) };
}

int32 ARobotArena::AddCar(UStaticMesh* Mesh, UStaticMesh* Crushed, const FVector& LocCm, const FRotator& Rot, UMaterialInterface* Paint)
{
	if (!Mesh) return INDEX_NONE;
	using A = FRobotAutumnArt;
	UStaticMeshComponent* C = Piece(Mesh, nullptr, LocCm, Rot, FVector::OneVector, nullptr, false, true);
	A::Slot(C, TEXT("paint"), Paint);
	A::Slot(C, TEXT("tyre"), A::Mat(TEXT("MI_AL_Tyre")));
	A::Slot(C, TEXT("hub"), A::Mat(TEXT("MI_AL_Hub")));
	A::Slot(C, TEXT("plastic"), A::Mat(TEXT("MI_AL_Plastic")));
	A::Slot(C, TEXT("dark"), A::Mat(TEXT("MI_AL_Dark")));
	A::Slot(C, TEXT("plate"), A::Mat(TEXT("MI_AL_Plate")));
	CarLooks(C, 0);
	ShotsOnly(C);
	C->ComponentTags.Add(TEXT("Metal")); // sparks, not chipped concrete
	C->ComponentTags.Add(TEXT("Prop"));
	const int32 Bi = Breakable(C, 420.f);
	if (Bi == INDEX_NONE) return INDEX_NONE;
	FArenaBreakable& B = Breakables[Bi];
	B.Kind = 1; B.bTrample = true; B.Broken = Crushed;
	const FVector Ext = Mesh->GetBoundingBox().GetExtent();
	B.TrampleHalf = FVector2D(Ext.X, Ext.Y) * 0.94f;
	Trample.Add(Bi);
	return Bi;
}

int32 ARobotArena::AddPole(UStaticMesh* Mesh, const FVector& LocCm, const FRotator& Rot)
{
	if (!Mesh) return INDEX_NONE;
	using A = FRobotAutumnArt;
	UStaticMeshComponent* C = Piece(Mesh, nullptr, LocCm, Rot, FVector::OneVector, nullptr, false, true);
	A::Slot(C, TEXT("concrete"), A::Mat(TEXT("MI_AL_PoleConcrete")));
	A::Slot(C, TEXT("metal"), A::Mat(TEXT("MI_AL_Iron")));
	A::Slot(C, TEXT("lamp"), A::Mat(TEXT("MI_AL_Insulator")));
	A::Slot(C, TEXT("dark"), A::Mat(TEXT("MI_AL_Dark")));
	ShotsOnly(C);
	C->ComponentTags.Add(TEXT("Prop"));
	const int32 Bi = Breakable(C, 340.f);
	if (Bi == INDEX_NONE) return INDEX_NONE;
	FArenaBreakable& B = Breakables[Bi];
	B.Kind = 2; B.bTrample = true;
	B.TrampleHalf = FVector2D(16.f, 19.f); // the shaft only: the lamp's arm is nine metres up
	Trample.Add(Bi);
	FArenaPole P; P.Breakable = Bi;
	B.Aux = Poles.Add(P);
	return B.Aux;
}

FVector ARobotArena::WireEnd(int32 Pole, int32 W) const
{
	if (!Poles.IsValidIndex(Pole) || !Breakables.IsValidIndex(Poles[Pole].Breakable)) return FVector::ZeroVector;
	const UStaticMeshComponent* C = Breakables[Poles[Pole].Breakable].C.Get();
	return C ? C->GetComponentTransform().TransformPosition(GWireHook[FMath::Clamp(W, 0, 2)]) : FVector::ZeroVector;
}

void ARobotArena::AddSpan(int32 PoleA, int32 PoleB)
{
	if (!Poles.IsValidIndex(PoleA) || !Poles.IsValidIndex(PoleB) || PoleA == PoleB) return;
	if (!WireIsm)
	{
		UMaterialInterface* M = FRobotAutumnArt::Mat(TEXT("MI_AL_Wire"));
		if (!M) return;
		WireIsm = NewObject<UInstancedStaticMeshComponent>(this);
		WireIsm->SetStaticMesh(FRobotShapes::Cylinder());
		WireIsm->SetMaterial(0, M);
		WireIsm->SetMobility(EComponentMobility::Movable);
		WireIsm->SetupAttachment(RootComponent);
		WireIsm->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
		WireIsm->SetCastShadow(false);
		WireIsm->SetCanEverAffectNavigation(false);
		WireIsm->RegisterComponent();
	}
	FArenaSpan S;
	S.PoleA = PoleA; S.PoleB = PoleB;
	S.First = WireIsm->GetInstanceCount();
	for (int32 i = 0; i < 3 * S.Segs; ++i) WireIsm->AddInstance(FTransform(FQuat::Identity, FVector::ZeroVector, FVector(0.001f)), true);
	const float D = FMath::Max(FVector::Dist(WireEnd(PoleA, 0), WireEnd(PoleB, 0)), 100.f), Sag = 45.f + D * 0.012f;
	S.Length = D + 8.f * Sag * Sag / (3.f * D);
	const int32 Si = WireSpans.Add(S);
	Poles[PoleA].Spans.Add(Si); Poles[PoleB].Spans.Add(Si);
	PoseSpan(Si);
}

void ARobotArena::PoseSpan(int32 Si)
{
	if (!WireSpans.IsValidIndex(Si) || !WireIsm) return;
	const FArenaSpan& S = WireSpans[Si];
	const bool bDownA = Breakables[Poles[S.PoleA].Breakable].Stage >= 4, bDownB = Breakables[Poles[S.PoleB].Breakable].Stage >= 4;
	for (int32 W = 0; W < 3; ++W)
	{
		FVector A = WireEnd(S.PoleA, W), B = WireEnd(S.PoleB, W);
		float D = FVector::Dist(A, B), Sag = 45.f + D * 0.012f;
		if (S.bSlack)
		{
			if (D > S.Length && bDownA != bDownB)
			{
				// pulled further than it is long: it tears off the falling pole and drops, still hanging from the other one
				if (bDownA) Swap(A, B);
				FVector Out = B - A; Out.Z = 0.f;
				const float Flat = Out.Size();
				Out = Flat > 1.f ? Out / Flat : FVector(1.f, 0.f, 0.f);
				const float Drop = FMath::Max(A.Z - FRobotGround::Z(A.X, A.Y), 100.f);
				const float Reach = FMath::Min(Flat, FMath::Sqrt(FMath::Max(S.Length * S.Length - Drop * Drop, 0.f)) * 0.82f);
				B = A + Out * Reach;
				B.Z = FRobotGround::Z(B.X, B.Y) + 3.f;
				D = FVector::Dist(A, B);
			}
			if (D < S.Length) Sag = FMath::Max(Sag, FMath::Sqrt(3.f * D * (S.Length - D) / 8.f));
		}
		FVector Prev = A;
		for (int32 k = 1; k <= S.Segs; ++k)
		{
			const float T = float(k) / S.Segs;
			FVector P = FMath::Lerp(A, B, T) - FVector(0.f, 0.f, 4.f * Sag * T * (1.f - T));
			if (S.bSlack) P.Z = FMath::Max(P.Z, FRobotGround::Z(P.X, P.Y) + 3.f);
			const FVector Dv = P - Prev;
			const float Len = Dv.Size();
			const FTransform X(Len > 0.5f ? FRotationMatrix::MakeFromZ(Dv / Len).ToQuat() : FQuat::Identity, (P + Prev) * 0.5f, FVector(0.024f, 0.024f, FMath::Max(Len, 0.5f) / 100.f));
			WireIsm->UpdateInstanceTransform(S.First + W * S.Segs + k - 1, X, true, false, true);
			Prev = P;
		}
	}
	WireIsm->MarkRenderStateDirty();
}

void ARobotArena::ReactProp(FArenaBreakable& B, int32 Stage, const FVector& Pt, const FVector& Dir)
{
	UStaticMeshComponent* C = B.C.Get();
	if (!C) return;
	const int32 Idx = int32(&B - Breakables.GetData());
	FVector Push = FVector(Dir.X, Dir.Y, 0.f).GetSafeNormal();
	// an animation already running on this piece ends where it was going
	for (int32 i = Reacts.Num() - 1; i >= 0; --i)
		if (Reacts[i].Breakable == Idx)
		{
			C->SetWorldLocationAndRotation(Reacts[i].ToLoc, Reacts[i].ToRot);
			C->SetWorldScale3D(Reacts[i].ToScale);
			Reacts.RemoveAtSwap(i);
		}
	FArenaReact R;
	R.Breakable = Idx;
	R.FromRot = C->GetComponentQuat(); R.FromLoc = C->GetComponentLocation(); R.FromScale = C->GetComponentScale();
	R.ToRot = R.FromRot; R.ToLoc = R.FromLoc; R.ToScale = R.FromScale;
	if (B.Kind == 1)
	{
		// ---- a car: glass out, then it sags on its tyres, then it is flattened to a wreck a robot drives over
		CarLooks(C, Stage);
		const float Side = PropHash(Idx, 1) < 0.5f ? -1.f : 1.f, Nose = PropHash(Idx, 2) - 0.5f;
		const float Roll = Side * (Stage >= 4 ? 5.5f : Stage == 3 ? 3.5f : Stage == 2 ? 2.f : 0.f);
		const float Pitch = Nose * (Stage >= 3 ? 5.f : Stage == 2 ? 2.f : 0.f);
		const float Squash = Stage >= 4 ? 0.6f : Stage == 3 ? 0.9f : Stage == 2 ? 0.96f : 1.f;
		if (Stage >= 4 && B.Broken.IsValid() && C->GetStaticMesh() != B.Broken.Get()) C->SetStaticMesh(B.Broken.Get());
		R.ToRot = B.BaseRot * FRotator(Pitch, 0.f, Roll).Quaternion();
		R.ToScale = FVector(B.BaseScale.X * (Stage >= 4 ? 1.03f : 1.f), B.BaseScale.Y * (Stage >= 4 ? 1.05f : 1.f), B.BaseScale.Z * Squash);
		R.ToLoc = B.BaseLoc - FVector(0.f, 0.f, Stage >= 4 ? 4.f : 0.f);
		R.Len = Stage >= 4 ? 0.22f : 0.3f;
		const FVector Mid = B.BaseLoc + FVector(0.f, 0.f, 70.f);
		if (Stage >= 4)
		{
			FRobotFx::Smoke(this, Mid, 2.6f, 2.2f, 0.3f, FVector(Push.X, Push.Y, 0.7f));
			FRobotFx::Sparks(this, Mid + FVector(0.f, 0.f, 30.f), FLinearColor(1.f, 0.8f, 0.5f), 1.4f, FVector::UpVector);
			FRobotSound::Impact(this, ERobotSurface::Metal, 320.f, false, Mid);
			FRobotSound::Play(this, TEXT("car_crush"), Mid, 1.f, 140.f, 0.06f, false);
		}
		else
		{
			FRobotFx::Sparks(this, Pt, FLinearColor(1.f, 0.85f, 0.6f), 0.8f, -Dir.GetSafeNormal());
			if (Stage == 1) FRobotSound::Play(this, TEXT("glass_break"), Pt, 0.8f, 110.f, 0.08f, false);
			FRobotSound::Impact(this, ERobotSurface::Metal, 90.f, false, Pt);
		}
	}
	else if (Stage >= 5)
	{
		// ---- a pole goes over: it turns about its foot until it lies along the ground, its wires go slack
		const float Ang = FMath::DegreesToRadians(float((Stage - 5) & 7) * 45.f);
		const FVector Fall(FMath::Cos(Ang), FMath::Sin(Ang), 0.f);
		const float Len = 940.f;
		const FVector Foot = B.BaseLoc, Tip = Foot + Fall * Len;
		// the ground under where its top lands decides how far it turns
		const FVector Lie = (FVector(Tip.X, Tip.Y, FRobotGround::Z(Tip.X, Tip.Y) + 14.f) - Foot).GetSafeNormal();
		const FVector Up = B.BaseRot.GetUpVector();
		R.ToRot = FQuat::FindBetweenNormals(Up, Lie) * B.BaseRot;
		R.Len = 1.25f;
		if (Poles.IsValidIndex(B.Aux)) for (int32 Si : Poles[B.Aux].Spans) if (WireSpans.IsValidIndex(Si)) WireSpans[Si].bSlack = true;
		FRobotFx::Smoke(this, Foot + FVector(0.f, 0.f, 40.f), 1.8f, 1.8f, 0.3f, FVector(Fall.X, Fall.Y, 0.5f));
		FRobotSound::Impact(this, ERobotSurface::Concrete, 200.f, false, Foot);
		FRobotSound::Play(this, TEXT("pole_fall"), Foot + FVector(0.f, 0.f, 300.f), 1.f, 160.f, 0.05f, false);
	}
	else
	{
		// chipped by fire but still standing: only the hit's own sparks and dust
		FRobotFx::Smoke(this, Pt, 0.9f, 1.2f, 0.3f, FVector(-Dir.X, -Dir.Y, 0.4f));
		FRobotSound::Impact(this, ERobotSurface::Concrete, 70.f, false, Pt);
		return;
	}
	while (Reacts.Num() >= 12) // a handful at a time: the oldest jumps to its end
	{
		const FArenaReact& Old = Reacts[0];
		if (Breakables.IsValidIndex(Old.Breakable)) if (UStaticMeshComponent* Oc = Breakables[Old.Breakable].C.Get())
		{
			Oc->SetWorldLocationAndRotation(Old.ToLoc, Old.ToRot); Oc->SetWorldScale3D(Old.ToScale);
			if (Breakables[Old.Breakable].Kind == 2 && Poles.IsValidIndex(Breakables[Old.Breakable].Aux)) for (int32 Si : Poles[Breakables[Old.Breakable].Aux].Spans) PoseSpan(Si);
		}
		Reacts.RemoveAt(0);
	}
	Reacts.Add(R);
}

void ARobotArena::StepReacts(float Dt)
{
	if (!Reacts.Num()) return;
	for (int32 i = Reacts.Num() - 1; i >= 0; --i)
	{
		FArenaReact& R = Reacts[i];
		if (!Breakables.IsValidIndex(R.Breakable)) { Reacts.RemoveAtSwap(i); continue; }
		FArenaBreakable& B = Breakables[R.Breakable];
		UStaticMeshComponent* C = B.C.Get();
		if (!C) { Reacts.RemoveAtSwap(i); continue; }
		const bool bPole = B.Kind == 2;
		R.T += Dt;
		// a pole falls faster and faster, thumps down, rocks once; a car just gives way
		const float Tail = bPole ? 0.4f : 0.f;
		const float S = FMath::Clamp(R.T / R.Len, 0.f, 1.f);
		float K = bPole ? FMath::Pow(S, 2.3f) : S * S * (3.f - 2.f * S);
		const bool bLanded = R.T >= R.Len;
		if (bPole && bLanded)
		{
			const float U = FMath::Clamp((R.T - R.Len) / Tail, 0.f, 1.f);
			K = 1.f - 0.035f * FMath::Sin(U * PI) * (1.f - U);
		}
		C->SetWorldLocationAndRotation(FMath::Lerp(R.FromLoc, R.ToLoc, K), FQuat::Slerp(R.FromRot, R.ToRot, K).GetNormalized());
		C->SetWorldScale3D(FMath::Lerp(R.FromScale, R.ToScale, K));
		if (bPole)
		{
			if (Poles.IsValidIndex(B.Aux)) for (int32 Si : Poles[B.Aux].Spans) PoseSpan(Si);
			if (bLanded && R.T - Dt < R.Len)
			{
				// the thump: dust along its length
				const FVector Up = C->GetUpVector();
				for (float F : { 0.3f, 0.65f, 0.95f }) FRobotFx::Smoke(this, C->GetComponentLocation() + Up * (940.f * F), 1.6f, 1.6f, 0.32f, FVector(0.f, 0.f, 0.5f));
				FRobotSound::Impact(this, ERobotSurface::Concrete, 260.f, false, C->GetComponentLocation() + Up * 600.f);
			}
		}
		if (R.T >= R.Len + Tail)
		{
			C->SetWorldLocationAndRotation(R.ToLoc, R.ToRot);
			C->SetWorldScale3D(R.ToScale);
			if (bPole && Poles.IsValidIndex(B.Aux)) for (int32 Si : Poles[B.Aux].Spans) PoseSpan(Si);
			Reacts.RemoveAtSwap(i);
		}
	}
}

void ARobotArena::RestoreProps()
{
	Reacts.Reset();
	for (FArenaBreakable& B : Breakables)
	{
		if (B.Kind == 0) continue;
		UStaticMeshComponent* C = B.C.Get();
		if (!C) continue;
		C->SetWorldLocationAndRotation(B.BaseLoc, B.BaseRot);
		C->SetWorldScale3D(B.BaseScale);
		C->SetVisibility(true);
		if (B.Kind == 1) CarLooks(C, 0);
	}
	for (int32 Si = 0; Si < WireSpans.Num(); ++Si) { WireSpans[Si].bSlack = false; PoseSpan(Si); }
}
