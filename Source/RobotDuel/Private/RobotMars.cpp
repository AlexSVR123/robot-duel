// MARS 2230: an abandoned rare-metal mining station in a shallow crater (layout: RobotMarsLayout.h).
// The visual centre is a tilted electromagnetic mass driver: its rails start in a breech above the loading pad
// and climb on A-frame pylons over the east crater rim. Below it: the loading pad (main point), a breech
// capacitor house, an industrial yard with containers, the ore terrace and a wrecked research module (point),
// and to the west a winding rock pass to the pump station (point). Two drill-rig knolls are the 5v5 points.
// Gameplay pieces come in mirrored pairs across z = 0; every solid piece the robots and rounds collide with is
// either an AI block or sits inside one. Repeated parts are instances; few dynamic lights, none casting shadows.
#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "RobotProjectile.h"
#include "RobotDuelData.h"
#include "RobotVillageScenery.h"
#include "RobotMarsLayout.h"
#include "RobotMarsArt.h"
#include "RobotMarsWeather.h"
#include "ProceduralMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	using namespace RobotMars;
	FVector MrGround(float X, float Z, float Up = 0.f) { FVector P = At(X, Z, 0.f); P.Z = FRobotGround::Z(P) + Up * 100.f; return P; }
	/** world yaw of a map direction at angle Phi (deg, from map +x toward +z) */
	float MrYaw(float Phi) { return 90.f - Phi; }

	struct FMrMesh
	{
		TArray<FVector> V, N; TArray<int32> T; TArray<FVector2D> UV; TArray<FLinearColor> C; TArray<FProcMeshTangent> Tan;
		void Quad(const FVector& A, const FVector& B, const FVector& D, const FVector& E, const FVector& Out)
		{
			FVector Nm = FVector::CrossProduct(B - A, E - A).GetSafeNormal();
			if (FVector::DotProduct(Nm, Out) < 0.f) Nm = -Nm;
			const int32 K = V.Num();
			for (const FVector& P : { A, B, D, E }) { V.Add(P); N.Add(Nm); UV.Add({ (P.X + P.Y) * .01f, P.Z * .01f }); C.Add(FLinearColor::White); Tan.Add(FProcMeshTangent(FVector::CrossProduct(Nm, FVector::UpVector).GetSafeNormal(SMALL_NUMBER, FVector::ForwardVector), false)); }
			if (FVector::DotProduct(FVector::CrossProduct(B - A, D - A), Nm) > 0.f) T.Append({ K, K + 2, K + 1, K, K + 3, K + 2 }); else T.Append({ K, K + 1, K + 2, K, K + 2, K + 3 });
		}
		UProceduralMeshComponent* Build(AActor* Owner, UMaterialInterface* M, bool bSolid, const TCHAR* Tag)
		{
			if (!V.Num()) return nullptr;
			auto* P = NewObject<UProceduralMeshComponent>(Owner); P->SetupAttachment(Owner->GetRootComponent()); P->SetMobility(EComponentMobility::Static); P->bUseAsyncCooking = false;
			P->SetCollisionProfileName(bSolid ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName); P->SetCanEverAffectNavigation(false);
			P->CreateMeshSection_LinearColor(0, V, T, N, UV, C, Tan, bSolid); P->SetMaterial(0, M); FRobotFx::TagSurface(P, Tag); P->ComponentTags.Add(TEXT("Metal")); P->RegisterComponent();
			return P;
		}
		/** a thick tube along Axis from Base, radius R, wall Th; Tear tears the far rim; Open is an angular gap (rad) */
		void Tube(const FVector& Base, const FVector& Axis, float Len, float R, float Th, int32 Seg, float Tear, float OpenFrom = 99.f, float OpenTo = 99.f)
		{
			const FVector Ax = Axis.GetSafeNormal(), U = FVector::CrossProduct(Ax, FVector::UpVector).GetSafeNormal(SMALL_NUMBER, FVector::RightVector), W = FVector::CrossProduct(U, Ax);
			auto Rim = [&](float A) { return Len * (1.f - Tear * (.5f + .5f * FMath::Sin(A * 5.f + 1.f)) * (.6f + .4f * FMath::Sin(A * 13.f))); };
			for (int32 I = 0; I < Seg; ++I)
			{
				const float A0 = I * 2.f * PI / Seg, A1 = (I + 1) * 2.f * PI / Seg;
				if (A0 >= OpenFrom && A1 <= OpenTo) continue;
				const FVector D0 = U * FMath::Cos(A0) + W * FMath::Sin(A0), D1 = U * FMath::Cos(A1) + W * FMath::Sin(A1);
				const float L0 = Rim(A0), L1 = Rim(A1);
				const FVector O0 = Base + D0 * R, O1 = Base + D1 * R, I0 = Base + D0 * (R - Th), I1 = Base + D1 * (R - Th);
				const FVector Mid = (D0 + D1).GetSafeNormal();
				Quad(O0, O1, O1 + Ax * L1, O0 + Ax * L0, Mid);
				Quad(I0, I1, I1 + Ax * L1, I0 + Ax * L0, -Mid);
				Quad(O0 + Ax * L0, O1 + Ax * L1, I1 + Ax * L1, I0 + Ax * L0, Ax);
				Quad(O0, O1, I1, I0, -Ax);
			}
		}
	};
}

FMapDef URobotDuelDataSubsystem::MakeMarsMap(const FRobotDuelData& Data)
{
	using namespace RobotMars;
	FMapDef M;
	M.Theme = TEXT("mars"); M.Radius = Radius; M.SpawnDistance = Spawn; M.WallHeight = 8.f; M.Barrel = Data.WarMap.Barrel;
	M.Shops = { Shop(0), Shop(1) };
	// the first three are the 3v3 Sector Control beacons; the drill knolls widen the front for 5v5
	struct FPt { const TCHAR* Name; float X, Z, R, Rate; const TCHAR* Col; };
	const FPt Pts[] = {
		{ TEXT("Loading pad"), 0.f, 0.f, PadR, 12.f, TEXT("#ffb35c") },
		{ TEXT("Pump station"), PumpX, 0.f, 15.f, 9.f, TEXT("#5fd6e6") },
		{ TEXT("Research module"), ModuleX, 0.f, 15.f, 9.f, TEXT("#c4b0ff") },
		{ TEXT("South drill rig"), DrillX, -DrillZ, 12.f, 5.f, TEXT("#ffe08a") },
		{ TEXT("North drill rig"), DrillX, DrillZ, 12.f, 5.f, TEXT("#ffe08a") } };
	for (const FPt& P : Pts) { FWarZone Z; Z.Name = P.Name; Z.CX = P.X; Z.CZ = P.Z; Z.R = P.R; Z.Rate = P.Rate; Z.Color = P.Col; Z.bCapture = true; M.Zones.Add(Z); }
	FWarZone Floor; Floor.Name = TEXT("Crater floor"); Floor.R = Radius - 6.f; Floor.Rate = 2.5f; Floor.Color = TEXT("#a8673f"); M.Zones.Add(Floor);
	for (float S : { -1.f, 1.f })
	{
		for (const FVector2D& P : { FVector2D(30, 70), FVector2D(-46, 58), FVector2D(92, 120), FVector2D(-140, 128), FVector2D(150, 60), FVector2D(-30, 200), FVector2D(70, 210) })
		{ FMapCrate C; C.X = P.X; C.Z = P.Y * S; M.Crates.Add(C); }
		M.Barrels.Add({ 124.f, S * 40.f }); M.Barrels.Add({ -140.f, S * 22.f }); M.Barrels.Add({ 28.f, S * 160.f });
	}
	return M;
}

void ARobotArena::BuildMars(const FMapDef& Map, bool bWar)
{
	using namespace RobotMars;
	auto Color = [](const TCHAR* C) { return URobotDuelDataSubsystem::HexColor(C); };
	auto Art = [&](const TCHAR* Name, FName Key, const FRobotSurface& Fallback) { UMaterialInterface* M = FRobotMarsArt::Material(Name); return M ? M : Mat(Key, Fallback); };
	UMaterialInterface* MWhite = Art(TEXT("MI_MR_PaintWhite"), TEXT("mrwhite"), FRobotSurface(Color(TEXT("#c9c3b8")), .1f, .7f).Base(TEXT("Panels"), 2.f));
	UMaterialInterface* MOrange = Art(TEXT("MI_MR_PaintOrange"), TEXT("mrorange"), FRobotSurface(Color(TEXT("#d4561c")), .1f, .65f).Base(TEXT("Panels"), 2.f));
	UMaterialInterface* MGrey = Art(TEXT("MI_MR_PaintGrey"), TEXT("mrgrey"), FRobotSurface(Color(TEXT("#55575a")), .3f, .6f).Base(TEXT("Panels"), 2.f));
	UMaterialInterface* MTeal = Art(TEXT("MI_MR_PaintTeal"), TEXT("mrteal"), FRobotSurface(Color(TEXT("#2b5a5e")), .2f, .65f).Base(TEXT("Panels"), 2.f));
	UMaterialInterface* MSteel = Art(TEXT("MI_MR_Steel"), TEXT("mrsteel"), FRobotSurface(Color(TEXT("#7a7672")), .85f, .45f).Detail(TEXT("Grain"), 4.f, .4f));
	UMaterialInterface* MRust = Art(TEXT("MI_MR_Rust"), TEXT("mrrust"), FRobotSurface(Color(TEXT("#7a4128")), .4f, .85f).Base(TEXT("Ribs"), 4.f));
	UMaterialInterface* MClad = Art(TEXT("MI_MR_Cladding"), TEXT("mrclad"), FRobotSurface(Color(TEXT("#a7a39a")), .3f, .7f).Base(TEXT("Ribs"), 6.f));
	UMaterialInterface* MConc = Art(TEXT("MI_MR_Concrete"), TEXT("mrconc"), FRobotSurface(Color(TEXT("#a0806b")), 0.f, .9f).Detail(TEXT("Grain"), 4.f, .5f));
	UMaterialInterface* MGrate = Art(TEXT("MI_MR_Grate"), TEXT("mrgrate"), FRobotSurface(Color(TEXT("#5a4639")), .6f, .6f).Base(TEXT("Ribs"), 8.f));
	UMaterialInterface* MRock = Art(TEXT("MI_MR_Rock"), TEXT("mrrock"), FRobotSurface(Color(TEXT("#7a4027")), 0.f, .92f).Detail(TEXT("Grain"), 6.f, .5f));
	UMaterialInterface* MStrata = Art(TEXT("MI_MR_Strata"), TEXT("mrstrata"), FRobotSurface(Color(TEXT("#8a4a2c")), 0.f, .92f).Base(TEXT("Ribs"), 10.f));
	UMaterialInterface* MDark = Mat(TEXT("mrdark"), FRobotSurface(Color(TEXT("#1c1a19")), .6f, .55f).Detail(TEXT("Grain"), 5.f, .4f));
	UMaterialInterface* MRubber = Mat(TEXT("mrrubber"), FRobotSurface(Color(TEXT("#141312")), 0.f, .85f));
	UMaterialInterface* MGlass = Mat(TEXT("mrglass"), FRobotSurface(Color(TEXT("#0d1418")), .9f, .12f).Glow(Color(TEXT("#1f3a44")), .6f));
	UMaterialInterface* MHazard = Mat(TEXT("mrhazard"), FRobotSurface(Color(TEXT("#d9a21c")), .1f, .6f).Base(TEXT("Stripe"), 6.f));
	UMaterialInterface* MSolar = Mat(TEXT("mrsolar"), FRobotSurface(Color(TEXT("#121c2c")), .7f, .2f).Base(TEXT("Panels"), 6.f));
	UMaterialInterface* MFar = Mat(TEXT("mrfar"), FRobotSurface(Color(TEXT("#3a2418")), .2f, .9f));
	auto Lamp = [&](const TCHAR* Key, const TCHAR* Hex, float Strength, float Blink) -> UMaterialInterface*
	{
		if (UMaterialInterface* Base = FRobotMarsArt::Material(TEXT("M_MR_Lamp")))
		{
			auto* M = UMaterialInstanceDynamic::Create(Base, this);
			M->SetVectorParameterValue(TEXT("Color"), Color(Hex)); M->SetScalarParameterValue(TEXT("Strength"), Strength); M->SetScalarParameterValue(TEXT("BlinkRate"), Blink);
			return M;
		}
		return Mat(Key, FRobotSurface(Color(Hex) * .1f, 0.f, .4f).Glow(Color(Hex), Strength));
	};
	UMaterialInterface* LCold = Lamp(TEXT("mrlcold"), TEXT("#a9dcff"), 9.f, 0.f);
	UMaterialInterface* LBeacon = Lamp(TEXT("mrlbeacon"), TEXT("#ff3a24"), 22.f, .55f);
	UMaterialInterface* LAmber = Lamp(TEXT("mrlamber"), TEXT("#ffae4a"), 7.f, 0.f);
	UMaterialInterface* LGreen = Lamp(TEXT("mrlgreen"), TEXT("#62ffb0"), 5.f, 1.3f);
	UStaticMesh* Cube = FRobotShapes::Cube();
	UStaticMesh* Cyl = FRobotShapes::Cylinder();
	UStaticMesh* Ball = FRobotShapes::Sphere();
	FRandomStream Rng(2230);
	int32 Scans = 0, Modules = 0, Rocks = 0;

	// ---- helpers
	// a box sized in metres: L along map direction Phi, W across, H tall, standing on the ground (Up lifts it)
	auto MBox = [&](float X, float Z, float Up, float L, float W, float H, float Phi, UMaterialInterface* M, bool bBlock) -> UStaticMeshComponent*
	{ return Solid(MrGround(X, Z, Up + H * .5f), FVector(L, W, H), MrYaw(Phi), M, bBlock); };
	auto Beam = [&](FName Key, const FVector& A, const FVector& B, float Wd, UMaterialInterface* M, bool bCyl = true, bool bCollide = false)
	{ const FVector D = B - A; Inst(Key, bCyl ? Cyl : Cube, M, (A + B) * .5f, FRotationMatrix::MakeFromZ(D.GetSafeNormal()).Rotator(), FVector(Wd, Wd, D.Size() * .01f), bCollide); };
	auto Light = [&](const FVector& P, const TCHAR* Hex, float I, float RadiusCm, FName Tag = NAME_None) -> UPointLightComponent*
	{
		auto* L = NewObject<UPointLightComponent>(this); L->SetupAttachment(RootComponent); L->SetWorldLocation(P); L->SetIntensity(I); L->SetAttenuationRadius(RadiusCm);
		L->SetLightColor(Color(Hex)); L->SetCastShadows(false); L->SetMobility(EComponentMobility::Movable); if (!Tag.IsNone()) L->ComponentTags.Add(Tag); L->RegisterComponent(); return L;
	};
	// a scanned model on the ground. SizeM > 0: longest horizontal side (m); < 0: scale on the scan
	auto Place = [&](UStaticMesh* Mesh, float X, float Z, float SizeM, float Yaw, float Sink, bool bCollide, bool bBlock, float Tilt = 0.f, UMaterialInterface* Over = nullptr) -> UStaticMeshComponent*
	{
		if (!Mesh) return nullptr;
		const FBox B = Mesh->GetBoundingBox(); const FVector E = B.GetExtent();
		const float S = SizeM < 0.f ? -SizeM : SizeM * 50.f / FMath::Max(1.f, FMath::Max(E.X, E.Y));
		const FRotator Rot(Tilt * Rng.FRandRange(-1.f, 1.f), Yaw, Tilt * Rng.FRandRange(-1.f, 1.f));
		// sit on the lowest ground under the footprint so nothing floats on a slope
		FVector Foot = MrGround(X, Z);
		{
			const float Rx = E.X * S * .01f * .7f, Ry = E.Y * S * .01f * .7f;
			for (const FVector2D& Q : { FVector2D(Rx, 0), FVector2D(-Rx, 0), FVector2D(0, Ry), FVector2D(0, -Ry), FVector2D(Rx, Ry) * .7f, FVector2D(-Rx, -Ry) * .7f, FVector2D(Rx, -Ry) * .7f, FVector2D(-Rx, Ry) * .7f })
			{
				const FVector2D Wq = FVector2D(Rot.RotateVector(FVector(Q.X, Q.Y, 0.f)));
				Foot.Z = FMath::Min(Foot.Z, FRobotGround::Z(Foot.X + Wq.X * 100.f, Foot.Y + Wq.Y * 100.f));
			}
		}
		const FVector Off = Rot.RotateVector(FVector(B.GetCenter().X, B.GetCenter().Y, B.Min.Z) * S);
		UStaticMeshComponent* C = Piece(Mesh, nullptr, Foot - Off - FVector(0, 0, E.Z * 2.f * S * Sink), Rot, FVector(S), Over, bCollide);
		if (C) { C->ComponentTags.Add(TEXT("Rock")); FRobotFx::TagSurface(C, TEXT("stone rock")); }
		if (bBlock && C)
		{
			FArenaBlock Bk; Bk.C = FVector2D(Foot); Bk.Half = FVector2D(E.X, E.Y) * S * .72f; Bk.Yaw = FMath::DegreesToRadians(Yaw); Blocks.Add(Bk); Pillars.Add(FVector2D(Foot));
		}
		++Scans;
		return C;
	};
	auto Pair = [&](TFunctionRef<void(float S)> Fn) { Fn(1.f); Fn(-1.f); };
	// mirror a map angle across z = 0
	auto MPhi = [](float Phi, float S) { return S > 0.f ? Phi : -Phi; };

	// ---- weather and station life
	{
		FActorSpawnParameters Params; Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		if (auto* Wx = GetWorld()->SpawnActor<ARobotMarsWeather>(ARobotMarsWeather::StaticClass(), FTransform::Identity, Params)) Spawned.Add(Wx);
	}

	// ================================================================== the mass driver
	const float Tn = FMath::Tan(FMath::DegreesToRadians(RailDeg));
	const FVector RailDir = FVector(0.f, FMath::Cos(FMath::DegreesToRadians(RailDeg)), FMath::Sin(FMath::DegreesToRadians(RailDeg)));
	const FVector RailUp = FVector::CrossProduct(FVector(1, 0, 0), RailDir).GetSafeNormal() * -1.f; // perpendicular, pointing up
	auto RailP = [&](float X, float Side, float Off) { return FVector(Side * 100.f, X * 100.f, RailH(X) * 100.f) + RailUp * (Off * 100.f); };
	{
		const FRotator RailRot = FRotationMatrix::MakeFromXZ(RailDir, RailUp).Rotator();
		// guide rails, a box spine underneath and a top cable duct, in 30 m segments
		for (float X = RailX0; X < RailEnd; X += 30.f)
		{
			const float L = FMath::Min(30.f, RailEnd - X) + .05f, Xm = X + L * .5f;
			const float Hs = L / FMath::Cos(FMath::DegreesToRadians(RailDeg));
			for (float Sd : { -3.4f, 3.4f })
			{
				Inst(TEXT("MRRail"), Cube, MSteel, RailP(Xm, Sd, 0.f), RailRot, FVector(Hs, 1.1f, 1.3f), X < 40.f);
				Inst(TEXT("MRRailCap"), Cube, MDark, RailP(Xm, Sd, .72f), RailRot, FVector(Hs, .5f, .18f));
			}
			Inst(TEXT("MRSpine"), Cube, MWhite, RailP(Xm, 0.f, -3.2f), RailRot, FVector(Hs, 3.2f, 2.4f), X < 40.f);
			Inst(TEXT("MRSpineStripe"), Cube, MOrange, RailP(Xm, 0.f, -3.2f) + FVector(0, 0, 0), RailRot, FVector(Hs, 3.26f, .35f));
			Inst(TEXT("MRDuct"), Cyl, MGrey, RailP(Xm, 2.2f, -1.6f), FRotationMatrix::MakeFromZ(RailDir).Rotator(), FVector(.55f, .55f, Hs));
		}
		// truss bays between the rails and the spine, with walkway grates on the low section
		for (float X = RailX0 + 3.f; X < RailEnd - 3.f; X += 6.f)
			for (float Sd : { -1.f, 1.f })
			{
				Beam(TEXT("MRTruss"), RailP(X, Sd * 3.4f, -.5f), RailP(X + 6.f, Sd * 1.4f, -2.2f), .28f, MSteel);
				Beam(TEXT("MRTruss"), RailP(X, Sd * 1.4f, -2.2f), RailP(X + 6.f, Sd * 3.4f, -.5f), .28f, MSteel);
				Beam(TEXT("MRTrussV"), RailP(X, Sd * 3.4f, -.5f), RailP(X, Sd * 1.4f, -2.2f), .35f, MGrey);
			}
		// electromagnet coils: rings of copper windings, dense near the breech; per-instance charge glow
		auto* Coils = NewObject<UInstancedStaticMeshComponent>(this);
		Coils->SetupAttachment(RootComponent); Coils->SetStaticMesh(Cube);
		if (UMaterialInterface* CM = FRobotMarsArt::Material(TEXT("M_MR_Coil"))) Coils->SetMaterial(0, CM); else Coils->SetMaterial(0, Mat(TEXT("mrcopper"), FRobotSurface(Color(TEXT("#8a4b2a")), .85f, .4f)));
		Coils->NumCustomDataFloats = 1; Coils->SetMobility(EComponentMobility::Movable); Coils->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		Coils->SetCanEverAffectNavigation(false); Coils->ComponentTags.Add(TEXT("MarsCoils")); Coils->RegisterComponent();
		const FVector Across(1, 0, 0); (void)Across; (void)Across;
		for (float X = RailX0 + 3.f; X < RailEnd - 4.f; X += (X < 170.f ? 6.f : 12.f))
		{
			const FRotator CR = FRotationMatrix::MakeFromXZ(RailDir, RailUp).Rotator();
			// a linear-motor stage: copper windings round each guide rail (they glow while charging) in a steel yoke
			for (float Sd : { -3.4f, 3.4f })
			{
				const int32 I = Coils->AddInstance(FTransform(CR, RailP(X, Sd, .1f), FVector(1.5f, 2.1f, 2.2f)), true);
				Coils->SetCustomDataValue(I, 0, .03f, false);
			}
			Inst(TEXT("MRYoke"), Cube, MGrey, RailP(X, 0.f, 1.55f), CR, FVector(1.1f, 9.6f, .8f));
			Inst(TEXT("MRYoke"), Cube, MGrey, RailP(X, 0.f, -1.3f), CR, FVector(1.1f, 9.6f, .7f));
			for (float Sd : { -4.75f, 4.75f }) Inst(TEXT("MRYoke"), Cube, MGrey, RailP(X, Sd, .1f), CR, FVector(1.1f, .7f, 3.6f));
		}
		// side trusses make the rail a bridge girder: top and bottom chords, verticals and diagonals in 7.5 m bays
		{
			const FRotator CR = FRotationMatrix::MakeFromXZ(RailDir, RailUp).Rotator();
			for (float X = RailX0; X < RailEnd; X += 30.f)
			{
				const float L = FMath::Min(30.f, RailEnd - X) + .05f, Xm = X + L * .5f, Hs = L / FMath::Cos(FMath::DegreesToRadians(RailDeg));
				for (float Sd : { -6.2f, 6.2f })
				{
					Inst(TEXT("MRChord"), Cube, MWhite, RailP(Xm, Sd, 2.4f), CR, FVector(Hs, .8f, .8f));
					Inst(TEXT("MRChord"), Cube, MWhite, RailP(Xm, Sd, -4.4f), CR, FVector(Hs, .9f, 1.f));
					Inst(TEXT("MRChordStripe"), Cube, MOrange, RailP(Xm, Sd * 1.005f, -4.4f), CR, FVector(Hs, .92f, .3f));
				}
				Inst(TEXT("MRDeck"), Cube, MGrate, RailP(Xm, 0.f, -4.6f), CR, FVector(Hs, 11.6f, .15f));
			}
			for (float X = RailX0 + 1.f; X < RailEnd - 7.f; X += 7.5f)
			{
				for (float Sd : { -6.2f, 6.2f })
				{
					Beam(TEXT("MRSideV"), RailP(X, Sd, -4.f), RailP(X, Sd, 2.f), .45f, MGrey);
					Beam(TEXT("MRSideD"), RailP(X, Sd, -4.f), RailP(X + 7.5f, Sd, 2.f), .35f, MSteel);
				}
				Beam(TEXT("MRCrossTop"), RailP(X, -6.2f, 2.4f), RailP(X, 6.2f, 2.4f), .4f, MGrey);
				Beam(TEXT("MRCrossLow"), RailP(X, -6.2f, -4.4f), RailP(X, 6.2f, -4.4f), .5f, MGrey);
			}
		}
		// A-frame pylons: splayed legs, cross beams every 14 m, a concrete foot each (the in-field feet are cover)
		for (float X : { 60.f, 196.f, 300.f, 410.f, 540.f, 665.f })
		{
			const float Top = RailH(X) - 4.6f, Spread = 9.f + Top * .14f;
			const bool bField = X < Radius;
			for (float Sd : { -1.f, 1.f })
			{
				const FVector Foot = MrGround(X, Sd * Spread, -.3f), Head = FVector(Sd * 230.f, X * 100.f, Top * 100.f);
				Beam(bField ? TEXT("MRLegC") : TEXT("MRLeg"), Foot, Head, 1.7f, MWhite, false, bField);
				Beam(TEXT("MRLegStripe"), Foot + (Head - Foot) * .02f, Foot + (Head - Foot) * .12f, 1.75f, MHazard, false);
				if (bField)
				{
					UStaticMeshComponent* F = MBox(X, Sd * Spread, -.4f, 5.f, 5.f, 1.9f, 0.f, MConc, true);
					if (F) F->ComponentTags.Add(TEXT("Concrete"));
					for (int32 K = 0; K < 4; ++K) Inst(TEXT("MRBolts"), Cyl, MSteel, MrGround(X + (K % 2 ? 1.8f : -1.8f), Sd * Spread + (K < 2 ? 1.8f : -1.8f), 1.6f), FRotator::ZeroRotator, FVector(.22f, .22f, .5f));
				}
				Inst(TEXT("MRBeacon"), Ball, LBeacon, Head + FVector(0, 0, 160.f), FRotator::ZeroRotator, FVector(.45f), false, false);
			}
			const float G = FRobotGround::Z(At(X, 0.f, 0.f)) * .01f;
			for (float Hc = G + 10.f; Hc < Top - 3.f; Hc += 14.f)
			{
				const float Tc = (Hc - G) / FMath::Max(1.f, Top - G), Sp = FMath::Lerp(Spread, 2.3f, Tc);
				Beam(TEXT("MRCross"), FVector(-Sp * 100.f, X * 100.f, Hc * 100.f), FVector(Sp * 100.f, X * 100.f, Hc * 100.f), .9f, MGrey, false);
				const float Hn = FMath::Min(Hc + 14.f, Top - 1.f), Tn2 = (Hn - G) / FMath::Max(1.f, Top - G), Sn = FMath::Lerp(Spread, 2.3f, Tn2);
				Beam(TEXT("MRBrace"), FVector(-Sp * 100.f, X * 100.f, Hc * 100.f), FVector(Sn * 100.f, X * 100.f, Hn * 100.f), .4f, MSteel);
				Beam(TEXT("MRBrace"), FVector(Sp * 100.f, X * 100.f, Hc * 100.f), FVector(-Sn * 100.f, X * 100.f, Hn * 100.f), .4f, MSteel);
			}
			Inst(TEXT("MRSaddle"), Cube, MGrey, FVector(0, X * 100.f, (Top + .8f) * 100.f), FRotator::ZeroRotator, FVector(1.6f, 3.f, 1.6f));
			Inst(TEXT("MRSaddle"), Cube, MGrey, FVector(0, X * 100.f, (Top + .2f) * 100.f), FRotator::ZeroRotator, FVector(9.2f, 2.f, 1.f));
		}
		// the muzzle: a heavy ring frame and a torn launch shroud over the far rim
		{
			const FVector C = RailP(RailEnd, 0.f, -.6f);
			for (int32 K = 0; K < 20; ++K)
			{
				const float A = K * 2.f * PI / 20.f; const FVector Dir = Across * FMath::Cos(A) + RailUp * FMath::Sin(A);
				Inst(TEXT("MRMuzzle"), Cube, MGrey, C + Dir * 820.f, FRotationMatrix::MakeFromXY(RailDir, FVector::CrossProduct(RailDir, Dir)).Rotator(), FVector(5.f, 2.8f, 1.4f), false, false);
			}
			Inst(TEXT("MRBeacon"), Ball, LBeacon, C + RailUp * 950.f, FRotator::ZeroRotator, FVector(1.2f), false, false);
			FMrMesh Shroud; Shroud.Tube(RailP(RailEnd - 40.f, 0.f, -.6f), RailDir, 36.f * 100.f, 760.f, 40.f, 28, .35f, 3.6f, 5.2f);
			Shroud.Build(this, MWhite, false, TEXT("metal"));
		}
		// a loading sled parked on the rail above the pad, a cargo canister still clamped under it
		{
			const FVector Sled = RailP(-6.f, 0.f, -5.7f);
			const FRotator SR = FRotationMatrix::MakeFromXZ(RailDir, RailUp).Rotator();
			Piece(Cube, nullptr, Sled, SR, FVector(11.f, 6.f, 1.6f), MOrange, true);
			for (float Sd : { -1.f, 1.f }) Piece(Cube, nullptr, Sled + FVector(Sd * 260.f, 0, -170.f), SR, FVector(9.f, .5f, 2.6f), MGrey, true);
			UStaticMeshComponent* Can = Piece(Cyl, nullptr, Sled - RailUp * 420.f, FRotationMatrix::MakeFromZ(RailDir).Rotator(), FVector(4.2f, 4.2f, 9.5f), MWhite, true);
			if (Can) Can->ComponentTags.Add(TEXT("Metal"));
			for (int32 K = -1; K <= 1; ++K) Inst(TEXT("MRCanBand"), Cyl, MOrange, Sled - RailUp * 420.f + RailDir * (K * 330.f), FRotationMatrix::MakeFromZ(RailDir).Rotator(), FVector(4.32f, 4.32f, .45f));
		}
	}

	// ================================================================== breech house (capacitor bank) west of the pad
	{
		const float X0 = -58.f, X1 = RailX0 + 1.f, Hh = 13.f, Wd = 18.f;
		const float Xc = (X0 + X1) * .5f, G = 1.f;
		UStaticMeshComponent* Body = MBox(Xc, 0.f, -.5f, X1 - X0, Wd, Hh, 0.f, MClad, true);
		if (Body) Body->ComponentTags.Add(TEXT("Metal"));
		// plinth, a structural frame of columns and a band of ribbed panels
		MBox(Xc, 0.f, -.6f, X1 - X0 + 1.2f, Wd + 1.2f, 1.4f, 0.f, MConc, false);
		for (float X = X0; X <= X1 + .1f; X += (X1 - X0) / 4.f)
			for (float Sd : { -1.f, 1.f }) Inst(TEXT("MRColumn"), Cube, MGrey, MrGround(X, Sd * (Wd * .5f + .2f), Hh * .5f), FRotator::ZeroRotator, FVector(.7f, .7f, Hh + .4f));
		for (float Sd : { -1.f, 1.f })
		{
			Inst(TEXT("MRBand"), Cube, MOrange, MrGround(Xc, Sd * (Wd * .5f + .15f), Hh - 1.4f), FRotator(0, MrYaw(0.f), 0), FVector(X1 - X0, .2f, .9f));
			// louvred vents and service doors at a robot's scale (6 m), with hazard frames
			for (int32 K = 0; K < 3; ++K) Inst(TEXT("MRVent"), Cube, MGrate, MrGround(X0 + 5.f + K * 9.f, Sd * (Wd * .5f + .12f), 8.5f), FRotator(0, MrYaw(0.f), 0), FVector(4.f, .12f, 2.2f));
			Inst(TEXT("MRDoor"), Cube, MDark, MrGround(Xc + 6.f, Sd * (Wd * .5f + .1f), 3.f), FRotator(0, MrYaw(0.f), 0), FVector(5.f, .14f, 6.f));
			Inst(TEXT("MRDoorFrame"), Cube, MHazard, MrGround(Xc + 6.f, Sd * (Wd * .5f + .14f), 6.2f), FRotator(0, MrYaw(0.f), 0), FVector(5.6f, .16f, .4f));
			// capacitor cans along each side: low cover between the pad and the pump route
			for (int32 K = 0; K < 4; ++K)
			{
				const float X = X0 + 3.5f + K * 6.5f, Zc = Sd * (Wd * .5f + 3.f);
				UStaticMeshComponent* Cn = Piece(Cyl, nullptr, MrGround(X, Zc, 1.6f), FRotator::ZeroRotator, FVector(3.2f, 3.2f, 3.2f), MWhite, true);
				if (Cn) Cn->ComponentTags.Add(TEXT("Metal"));
				Inst(TEXT("MRCapCap"), Cyl, MTeal, MrGround(X, Zc, 3.3f), FRotator::ZeroRotator, FVector(2.7f, 2.7f, .35f));
				Inst(TEXT("MRCapLamp"), Ball, LGreen, MrGround(X, Zc + Sd * 1.62f, 2.4f), FRotator::ZeroRotator, FVector(.18f), false, false);
				Beam(TEXT("MRCable"), MrGround(X, Zc, 3.4f), MrGround(X, Sd * (Wd * .5f + .2f), 9.5f), .22f, MRubber);
			}
			FArenaBlock Bk; Bk.C = FVector2D(At(X0 + 13.25f, Sd * (Wd * .5f + 3.f), 0)); Bk.Half = FVector2D(170.f, 1330.f); Blocks.Add(Bk);
		}
		// roof: parapet rails, heat exchangers, a turning radar on a mast
		for (float X = X0 + 1.f; X < X1; X += 2.5f)
			for (float Sd : { -1.f, 1.f }) Inst(TEXT("MRRailPost"), Cube, MOrange, MrGround(X, Sd * (Wd * .5f - .3f), Hh + .5f), FRotator::ZeroRotator, FVector(.1f, .1f, 1.1f), false, false);
		for (float Sd : { -1.f, 1.f }) Inst(TEXT("MRRailBar"), Cube, MOrange, MrGround(Xc, Sd * (Wd * .5f - .3f), Hh + 1.05f), FRotator(0, MrYaw(0.f), 0), FVector(X1 - X0 - 1.f, .08f, .08f), false, false);
		for (int32 K = 0; K < 3; ++K)
		{
			Inst(TEXT("MRExchanger"), Cube, MGrey, MrGround(X0 + 4.f + K * 6.f, -3.f, Hh + 1.f), FRotator(0, MrYaw(0.f), 0), FVector(4.f, 5.f, 2.f));
			Inst(TEXT("MRFan"), Cyl, MGrate, MrGround(X0 + 4.f + K * 6.f, -3.f, Hh + 2.05f), FRotator::ZeroRotator, FVector(3.4f, 3.4f, .1f));
		}
		Inst(TEXT("MRMast"), Cyl, MGrey, MrGround(X0 + 5.f, 5.f, Hh + 3.f), FRotator::ZeroRotator, FVector(.5f, .5f, 6.f));
		{
			UStaticMeshComponent* Dish = Piece(Cube, nullptr, MrGround(X0 + 5.f, 5.f, Hh + 6.4f), FRotator::ZeroRotator, FVector(1.2f, 7.f, .9f), MWhite, false);
			if (Dish) { Dish->SetMobility(EComponentMobility::Movable); Dish->ComponentTags.Add(TEXT("MarsRadar")); }
		}
		// the rail enters the house through a reinforced collar; the breech glows cold blue while it charges
		Inst(TEXT("MRCollar"), Cube, MGrey, RailP(RailX0 + 1.f, 0.f, -1.f), FRotationMatrix::MakeFromXZ(RailDir, RailUp).Rotator(), FVector(3.f, 10.f, 9.f));
		Light(RailP(RailX0 + 4.f, 0.f, -4.f), TEXT("#7fc8ff"), 2600.f, 3200.f, TEXT("MarsBreech"));
		// cable trays from the house to the pad and to the yard (flat, never in the way)
		for (float Sd : { -1.f, 1.f })
			for (float X = X1 + 1.f; X < -18.f; X += 4.f) Inst(TEXT("MRTray"), Cube, MGrate, MrGround(X + 2.f, Sd * 4.f, .12f), FRotator(0, MrYaw(0.f), 0), FVector(4.f, .9f, .2f), false, false);
		(void)G;
	}

	// ================================================================== the loading pad (main point)
	{
		// painted pad edge, hazard chevrons at the four entries, wheel tracks across it
		if (auto* Sc = ARobotVillageScenery::Get())
		{
			for (int32 J = 0; J < 36; ++J)
			{
				TArray<FVector2D> P; for (int32 K = 0; K < 4; ++K) { const float A = (J + K / 4.f * .55f) * 2.f * PI / 36.f; P.Add(FVector2D(FMath::Cos(A), FMath::Sin(A)) * (PadR + 2.5f)); }
				Sc->Ribbon(P, .45f, .03f, J % 2 ? MOrange : MWhite, 1.f);
			}
			UMaterialInterface* Tr = FRobotMarsArt::Material(TEXT("M_MR_Tracks"));
			if (Tr)
			{
				Sc->Ribbon({ { -16.f, -60.f }, { -6.f, -20.f }, { 4.f, 10.f }, { 18.f, 60.f } }, 3.f, .02f, Tr, 1.f);
				Sc->Ribbon({ { 60.f, -6.f }, { 20.f, -3.f }, { -10.f, 4.f }, { -22.f, 10.f } }, 3.f, .02f, Tr, 1.f);
				Sc->Ribbon({ { 0.f, -250.f }, { 2.f, -160.f }, { -3.f, -80.f }, { -12.f, -40.f } }, 3.f, .02f, Tr, 1.f);
				Sc->Ribbon({ { 0.f, 250.f }, { -2.f, 160.f }, { 4.f, 80.f }, { 14.f, 40.f } }, 3.f, .02f, Tr, 1.f);
				Sc->Ribbon({ { 20.f, 230.f }, { 100.f, 198.f }, { 136.f, 140.f }, { 124.f, 82.f }, { 148.f, 34.f }, { 158.f, 6.f } }, 3.f, .02f, Tr, 1.f);
				Sc->Ribbon({ { 20.f, -230.f }, { 100.f, -198.f }, { 136.f, -140.f }, { 124.f, -82.f }, { 148.f, -34.f }, { 158.f, -6.f } }, 3.f, .02f, Tr, 1.f);
				Sc->Ribbon({ { 14.f, 2.f }, { 80.f, 3.f }, { 150.f, 2.f } }, 3.f, .02f, Tr, 1.f);
			}
		}
		Pair([&](float S)
		{
			// centre screen: a 2-high container stack breaks the base-to-base line; robots fork round it
			for (int32 K = 0; K < 2; ++K)
			{
				UStaticMeshComponent* C = MBox(0.f, S * 46.f, K * 2.65f - .2f, 12.2f, 2.6f, 2.6f, K * 4.f, K ? MTeal : MOrange, K == 0);
				if (C) C->ComponentTags.Add(TEXT("Metal"));
				for (float E : { -6.1f, 6.1f }) Inst(TEXT("MRContEnd"), Cube, MGrey, MrGround(E, S * 46.f, K * 2.65f + 1.1f), FRotator(0, MrYaw(K * 4.f), 0), FVector(.15f, 2.7f, 2.7f));
			}
			// inside the ring: chest-high cargo frames and a fallen canister give partial cover with gaps between
			MBox(9.f, S * 8.f, -.1f, 5.6f, 1.3f, 1.8f, MPhi(22.f, S), MOrange, true);
			MBox(-9.5f, S * 7.f, -.1f, 1.3f, 5.2f, 1.8f, 0.f, MGrey, true);
			{
				UStaticMeshComponent* Can = Piece(Cyl, nullptr, MrGround(1.5f, S * 12.5f, 1.4f), FRotator(0.f, MrYaw(MPhi(-8.f, S)), 90.f), FVector(2.8f, 2.8f, 7.5f), MWhite, true);
				if (Can) Can->ComponentTags.Add(TEXT("Metal"));
				FArenaBlock Bk; Bk.C = FVector2D(At(1.5f, S * 12.5f, 0)); Bk.Half = FVector2D(140.f, 375.f); Bk.Yaw = FMath::DegreesToRadians(MrYaw(MPhi(-8.f, S))); Blocks.Add(Bk);
			}
			// approach cover outside the ring and the cold floodlight masts
			MBox(34.f, S * 22.f, -.2f, 12.2f, 2.6f, 2.6f, MPhi(75.f, S), MWhite, true);
			MBox(-36.f, S * 40.f, -.2f, 6.f, 2.6f, 2.6f, MPhi(-20.f, S), MOrange, true);
			for (float Xm : { -22.f, 24.f })
			{
				const float Zm = S * (Xm < 0 ? 33.f : 31.f);
				Inst(TEXT("MRMastC"), Cyl, MGrey, MrGround(Xm, Zm, 7.f), FRotator::ZeroRotator, FVector(.45f, .45f, 14.f), true);
				Inst(TEXT("MRMastHead"), Cube, MDark, MrGround(Xm, Zm, 14.2f), FRotator(0, MrYaw(0), 0), FVector(.9f, 2.4f, .7f));
				Inst(TEXT("MRFlood"), Cube, LCold, MrGround(Xm + (Xm < 0 ? .5f : -.5f), Zm, 13.9f), FRotator(0, MrYaw(0), 0), FVector(.1f, 2.2f, .5f), false, false);
				Light(MrGround(Xm * .7f, Zm * .7f, 12.f), TEXT("#bfe3ff"), 1500.f, 3200.f);
			}
			if (UStaticMesh* Fl = FRobotMarsArt::Mesh(TEXT("flood_lights"))) Place(Fl, 18.f, S * 15.5f, 2.6f, MrYaw(MPhi(200.f, S)), 0.f, false, false);
		});
	}

	// ================================================================== the east industrial yard
	{
		UMaterialInterface* ContM[] = { MOrange, MTeal, MWhite, MGrey };
		if (UMaterialInterface* Corr = FRobotMarsArt::Material(TEXT("MI_MR_Cladding")))
		{
			const FLinearColor Paint[] = { FLinearColor(.9f, .34f, .08f), FLinearColor(.14f, .38f, .4f), FLinearColor(.86f, .84f, .78f), FLinearColor(.5f, .16f, .1f) };
			for (int32 K = 0; K < 4; ++K) { auto* M = UMaterialInstanceDynamic::Create(Corr, this); M->SetVectorParameterValue(TEXT("Tint"), Paint[K]); M->SetScalarParameterValue(TEXT("Dust"), .32f); M->SetScalarParameterValue(TEXT("Tiling"), 1.1f); ContM[K] = M; }
		}
		struct FCont { float X, Z, Phi; int32 Levels, Col; };
		const FCont Cs[] = { { 78, 48, 10, 2, 0 }, { 118, 58, 80, 1, 1 }, { 156, 118, 25, 2, 2 }, { 96, 150, 70, 1, 3 }, { 182, 140, 0, 2, 1 },
			{ 204, 40, 90, 1, 0 }, { 168, 194, 40, 1, 2 }, { 60, 118, 0, 1, 3 }, { 40, 150, 60, 1, 0 }, { 214, 178, 115, 2, 3 } };
		Pair([&](float S)
		{
			for (const FCont& C : Cs)
				for (int32 K = 0; K < C.Levels; ++K)
				{
					const float Ph = MPhi(C.Phi + K * 6.f, S);
					UStaticMeshComponent* B = MBox(C.X, S * C.Z, K * 2.65f - .2f, 12.2f, 2.5f, 2.6f, Ph, ContM[(C.Col + K) % 4], K == 0);
					if (B) B->ComponentTags.Add(TEXT("Metal"));
					const FVector2D Ax(FMath::Cos(FMath::DegreesToRadians(Ph)), FMath::Sin(FMath::DegreesToRadians(Ph)));
					for (float E : { -6.1f, 6.1f })
					{
						Inst(TEXT("MRContEnd"), Cube, MGrey, MrGround(C.X + Ax.X * E, S * C.Z + Ax.Y * E, K * 2.65f + 1.1f), FRotator(0, MrYaw(Ph), 0), FVector(.15f, 2.6f, 2.7f));
						for (float Sd : { -1.2f, 1.2f }) Inst(TEXT("MRContPost"), Cube, MDark, MrGround(C.X + Ax.X * E - Ax.Y * Sd, S * C.Z + Ax.Y * E + Ax.X * Sd, K * 2.65f + 1.1f), FRotator(0, MrYaw(Ph), 0), FVector(.22f, .22f, 2.7f));
					}
				}
			// the ore terrace: hopper bins on top (cover with gaps) and an idle conveyor gantry toward the rail
			for (int32 K = 0; K < 3; ++K)
			{
				const float X = 193.f + K * 8.f, Z = S * (86.f + (K == 1 ? 7.f : 0.f));
				UStaticMeshComponent* H = MBox(X, Z, -.1f, 4.4f, 4.4f, 2.3f, 0.f, MRust, true); if (H) H->ComponentTags.Add(TEXT("Metal"));
				Inst(TEXT("MRHopperRim"), Cube, MHazard, MrGround(X, Z, 2.35f), FRotator(0, MrYaw(0), 0), FVector(4.6f, 4.6f, .18f));
				Inst(TEXT("MROre"), Ball, MRock, MrGround(X, Z, 2.2f), FRotator(0, Rng.FRandRange(0, 360), 0), FVector(3.6f, 3.6f, 1.2f));
			}
			{
				const FVector2D A(196.f, S * 90.f), B(118.f, S * 26.f);
				const int32 N = 7;
				for (int32 K = 0; K <= N; ++K)
				{
					const FVector2D P = FMath::Lerp(A, B, float(K) / N);
					if (LaneDistance(P.X, P.Y) < 6.f) continue;
					const FVector Fp = MrGround(P.X, P.Y, 0.f);
					Inst(TEXT("MRGantryLegC"), Cube, MGrey, Fp + FVector(0, 0, 400.f), FRotator(0, MrYaw(FMath::RadiansToDegrees(FMath::Atan2(B.Y - A.Y, B.X - A.X))), 0), FVector(.6f, .6f, 8.f), true);
					FArenaBlock Bk; Bk.C = FVector2D(Fp); Bk.Half = FVector2D(45.f, 45.f); Blocks.Add(Bk);
				}
				const FVector Pa = MrGround(A.X, A.Y, 8.4f), Pb = MrGround(B.X, B.Y, 8.4f);
				Beam(TEXT("MRConveyor"), Pa, Pb, 2.f, MRust, false);
				Beam(TEXT("MRConveyorBelt"), Pa + FVector(0, 0, 105.f), Pb + FVector(0, 0, 105.f), 1.4f, MRubber, false);
			}
			// the maintenance hangar near each base: corrugated walls, a 7 m door, a gantry crane inside
			{
				const float X = 150.f, Z = S * 214.f, Ph = MPhi(-30.f, S);
				UStaticMeshComponent* H = MBox(X, Z, -.4f, 26.f, 16.f, 11.f, Ph, MClad, true); if (H) H->ComponentTags.Add(TEXT("Metal"));
				const FVector2D Ax(FMath::Cos(FMath::DegreesToRadians(Ph)), FMath::Sin(FMath::DegreesToRadians(Ph))), Nx(-Ax.Y, Ax.X);
				const FVector2D Door = FVector2D(X, Z) - Nx * (S * 8.05f);
				Inst(TEXT("MRHangarDoor"), Cube, MDark, MrGround(Door.X, Door.Y, 3.6f), FRotator(0, MrYaw(Ph), 0), FVector(12.f, .15f, 7.2f));
				Inst(TEXT("MRDoorFrame"), Cube, MHazard, MrGround(Door.X, Door.Y, 7.4f), FRotator(0, MrYaw(Ph), 0), FVector(12.6f, .2f, .45f));
				Inst(TEXT("MRBand"), Cube, MOrange, MrGround(Door.X, Door.Y, 10.f), FRotator(0, MrYaw(Ph), 0), FVector(26.f, .2f, .8f));
				Inst(TEXT("MRRoof"), Cube, MGrey, MrGround(X, Z, 11.3f), FRotator(0, MrYaw(Ph), 0), FVector(27.f, 17.f, .6f));
				for (int32 K = 0; K < 4; ++K) Inst(TEXT("MRExchanger"), Cube, MGrey, MrGround(X + Ax.X * (K * 5.f - 7.5f), Z + Ax.Y * (K * 5.f - 7.5f), 12.2f), FRotator(0, MrYaw(Ph), 0), FVector(3.f, 3.f, 1.4f));
				Light(MrGround(Door.X - Nx.X * S * 2.f, Door.Y - Nx.Y * S * 2.f, 8.f), TEXT("#ffd6a0"), 900.f, 2200.f);
				Inst(TEXT("MRLampBox"), Cube, LAmber, MrGround(Door.X - Nx.X * S * .3f, Door.Y - Nx.Y * S * .3f, 8.2f), FRotator(0, MrYaw(Ph), 0), FVector(1.4f, .2f, .3f), false, false);
			}
			// fuel tanks lying on cradles and pipe runs along the yard edge
			for (int32 K = 0; K < 2; ++K)
			{
				const float X = 232.f + K * 9.f, Z = S * (118.f + K * 14.f);
				UStaticMeshComponent* T = Piece(Cyl, nullptr, MrGround(X, Z, 2.4f), FRotator(0.f, MrYaw(MPhi(60.f, S)) + 90.f, 90.f), FVector(4.4f, 4.4f, 14.f), MWhite, true);
				if (T) T->ComponentTags.Add(TEXT("Metal"));
				for (float E : { -4.5f, 4.5f }) Inst(TEXT("MRCradle"), Cube, MConc, MrGround(X + E * .5f, Z + S * E * .87f, .6f), FRotator(0, MrYaw(MPhi(60.f, S)), 0), FVector(1.2f, 4.f, 1.3f));
				FArenaBlock Bk; Bk.C = FVector2D(At(X, Z, 0)); Bk.Half = FVector2D(720.f, 230.f); Bk.Yaw = FMath::DegreesToRadians(MrYaw(MPhi(60.f, S))); Blocks.Add(Bk);
			}
			// a process pipe run on trestles along the yard edge (chest-high cover)
			for (int32 K = 0; K < 3; ++K)
			{
				UStaticMeshComponent* P = Piece(Cyl, nullptr, MrGround(226.f, S * (78.f), 1.5f + K * .95f), FRotator(0.f, MrYaw(MPhi(90.f, S)) + 90.f, 90.f), FVector(.85f, .85f, 34.f), K == 1 ? MOrange : MSteel, true);
				if (P) P->ComponentTags.Add(TEXT("Metal"));
			}
			for (float Zt = 63.f; Zt <= 93.f; Zt += 6.f) MBox(226.f, S * Zt, -.2f, 2.6f, .5f, 1.2f, 0.f, MGrey, false);
			{ FArenaBlock Bk; Bk.C = FVector2D(At(226.f, S * 78.f, 0)); Bk.Half = FVector2D(1700.f, 130.f); Blocks.Add(Bk); }
			if (UStaticMesh* Box = FRobotMarsArt::Mesh(TEXT("utility_box_01")))
				for (const FVector2D& P : { FVector2D(108, 34), FVector2D(70, 90), FVector2D(176, 92), FVector2D(124, 186) }) Place(Box, P.X, S * P.Y, 1.6f, Rng.FRandRange(0, 360), 0.f, true, false);
			if (UStaticMesh* Br = FRobotMarsArt::Mesh(TEXT("barrel_03")))
				for (int32 K = 0; K < 14; ++K) Place(Br, 186.f + (K % 4) * 1.4f + Rng.FRandRange(-.3f, .3f), S * (150.f + (K / 4) * 1.4f), 1.f, Rng.FRandRange(0, 360), 0.f, K < 6, false, K > 10 ? 80.f : 2.f);
		});
	}

	// ================================================================== the research module (east point)
	{
		const float X0 = ModuleX;
		Pair([&](float S)
		{
			// one long laboratory cylinder broke in two when it was toppled; each half lies across the plateau
			const float Phi = MPhi(18.f, S), Len = 12.f, Rr = 3.3f;
			const FVector2D Ax(FMath::Cos(FMath::DegreesToRadians(Phi)), FMath::Sin(FMath::DegreesToRadians(Phi)));
			const FVector2D C(X0 - 1.f, S * 9.5f);
			const FVector Base = MrGround(C.X - Ax.X * Len * .5f, C.Y - Ax.Y * Len * .5f, Rr - .5f);
			const FVector Axis = FVector(Ax.Y, Ax.X, 0.f) * (S > 0 ? 1.f : 1.f);
			FMrMesh Shell; Shell.Tube(Base, Axis, Len * 100.f, Rr * 100.f, 22.f, 30, .2f, S > 0 ? 3.9f : 0.2f, S > 0 ? 5.1f : 1.4f);
			Shell.Build(this, MWhite, true, TEXT("metal"));
			// ribs, an end bulkhead with a hatch, the inner lining, solar wings torn off nearby
			for (int32 K = 0; K <= 5; ++K)
			{
				const FVector P = Base + Axis * (K * Len * 20.f);
				Inst(TEXT("MRModRib"), Cyl, MGrey, P, FRotationMatrix::MakeFromZ(Axis).Rotator(), FVector(Rr * 2.f + .16f, Rr * 2.f + .16f, .35f));
			}
			Inst(TEXT("MRModEnd"), Cyl, MGrey, Base + Axis * 10.f, FRotationMatrix::MakeFromZ(Axis).Rotator(), FVector(Rr * 2.f - .2f, Rr * 2.f - .2f, .3f));
			Inst(TEXT("MRModHatch"), Cyl, MOrange, Base - Axis * 10.f, FRotationMatrix::MakeFromZ(Axis).Rotator(), FVector(2.2f, 2.2f, .2f));
			Inst(TEXT("MRModBand"), Cube, MOrange, Base + Axis * (Len * 50.f) + FVector(0, 0, Rr * 100.f - 5.f), FRotator(0, MrYaw(Phi), 0), FVector(Len * .9f, .8f, .12f));
			FArenaBlock Bk; Bk.C = FVector2D(At(C.X, C.Y, 0)); Bk.Half = FVector2D(Rr * 100.f, Len * 50.f); Bk.Yaw = FMath::DegreesToRadians(MrYaw(Phi) - 90.f); Blocks.Add(Bk);
			Pillars.Add(FVector2D(At(C.X, C.Y, 0)));
			// interior: lab racks visible through the break, a flickering cold lamp
			for (int32 K = 0; K < 3; ++K) Inst(TEXT("MRRack"), Cube, MDark, MrGround(C.X + Ax.X * (K * 2.5f - 2.5f), C.Y + Ax.Y * (K * 2.5f - 2.5f), 1.4f), FRotator(0, MrYaw(Phi), 0), FVector(1.2f, 2.f, 2.2f));
			Inst(TEXT("MRLampIn"), Cube, LCold, MrGround(C.X, C.Y, 5.4f), FRotator(0, MrYaw(Phi), 0), FVector(3.f, .3f, .1f), false, false);
			// solar wing: a flat lattice slab leaning on the plateau edge (low, see-through cover)
			const FVector Wing = MrGround(X0 + 10.f, S * 26.f, 1.2f);
			Piece(Cube, nullptr, Wing, FRotator(0.f, MrYaw(MPhi(-35.f, S)), S * 24.f), FVector(7.f, 3.f, .12f), MSolar, true);
			for (int32 K = 0; K < 6; ++K) Inst(TEXT("MRSolarFrame"), Cube, MGrey, Wing + FRotator(0.f, MrYaw(MPhi(-35.f, S)), S * 24.f).RotateVector(FVector((K - 2.5f) * 160.f, 0, 8.f)), FRotator(0.f, MrYaw(MPhi(-35.f, S)), S * 24.f), FVector(.08f, 3.6f, .08f));
			FArenaBlock Wb; Wb.C = FVector2D(Wing); Wb.Half = FVector2D(350.f, 130.f); Wb.Yaw = FMath::DegreesToRadians(MrYaw(MPhi(-35.f, S))); Blocks.Add(Wb);
			// a toppled antenna dish on the west edge of the plateau
			Piece(Cyl, nullptr, MrGround(X0 - 22.f, S * 31.f, 1.1f), FRotator(S * 58.f, MrYaw(MPhi(120.f, S)), 0.f), FVector(5.5f, 5.5f, .35f), MWhite, true);
			Inst(TEXT("MRDishArm"), Cyl, MGrey, MrGround(X0 - 20.f, S * 32.f, .8f), FRotator(70.f, MrYaw(MPhi(120.f, S)), 0), FVector(.35f, .35f, 4.f));
			FArenaBlock Db; Db.C = FVector2D(At(X0 - 22.f, S * 31.f, 0)); Db.Half = FVector2D(180.f, 260.f); Blocks.Add(Db);
			++Modules;
		});
		Light(MrGround(X0 - 1.f, 0.f, 6.f), TEXT("#9fd2ff"), 1100.f, 2600.f);
	}

	// ================================================================== the pump station (west point)
	{
		const float X0 = PumpX;
		// pump house behind the ring, its door facing the beacon, vents puffing now and then
		UStaticMeshComponent* House = MBox(X0 - 27.f, 0.f, -.4f, 14.f, 16.f, 8.5f, 0.f, MClad, true);
		if (House) House->ComponentTags.Add(TEXT("Metal"));
		Inst(TEXT("MRRoof"), Cube, MTeal, MrGround(X0 - 27.f, 0.f, 8.4f), FRotator(0, MrYaw(0), 0), FVector(15.f, 17.f, .5f));
		Inst(TEXT("MRBand"), Cube, MOrange, MrGround(X0 - 19.9f, 0.f, 6.8f), FRotator(0, MrYaw(90), 0), FVector(16.f, .2f, .7f));
		Inst(TEXT("MRDoor"), Cube, MDark, MrGround(X0 - 19.9f, 0.f, 2.8f), FRotator(0, MrYaw(90), 0), FVector(5.f, .14f, 5.6f));
		Inst(TEXT("MRDoorFrame"), Cube, MHazard, MrGround(X0 - 19.85f, 0.f, 5.8f), FRotator(0, MrYaw(90), 0), FVector(5.6f, .16f, .4f));
		for (float Sd : { -1.f, 1.f })
		{
			auto* V = NewObject<USceneComponent>(this); V->SetupAttachment(RootComponent); V->SetWorldLocation(MrGround(X0 - 30.f, Sd * 4.f, 10.f)); V->ComponentTags.Add(TEXT("MarsVent")); V->RegisterComponent();
			Inst(TEXT("MRStack"), Cyl, MGrey, MrGround(X0 - 30.f, Sd * 4.f, 9.2f), FRotator::ZeroRotator, FVector(1.1f, 1.1f, 2.f));
		}
		Light(MrGround(X0 - 18.5f, 0.f, 6.5f), TEXT("#a8e6ff"), 900.f, 2400.f);
		Inst(TEXT("MRLampBox"), Cube, LCold, MrGround(X0 - 19.7f, 0.f, 6.2f), FRotator(0, MrYaw(90), 0), FVector(1.6f, .2f, .3f), false, false);
		Pair([&](float S)
		{
			// two storage tanks inside the ring with a low pipe rack between tank and house: cover with gaps
			const FVector2D Tk(X0 + 6.f, S * 11.5f);
			UStaticMeshComponent* T = Piece(Cyl, nullptr, MrGround(Tk.X, Tk.Y, 3.4f), FRotator::ZeroRotator, FVector(6.f, 6.f, 7.f), MWhite, true);
			if (T) T->ComponentTags.Add(TEXT("Metal"));
			Inst(TEXT("MRTankBand"), Cyl, MTeal, MrGround(Tk.X, Tk.Y, 5.3f), FRotator::ZeroRotator, FVector(6.12f, 6.12f, .8f));
			Inst(TEXT("MRTankTop"), Cyl, MGrey, MrGround(Tk.X, Tk.Y, 7.f), FRotator::ZeroRotator, FVector(4.f, 4.f, .4f));
			for (float H = 1.f; H < 7.f; H += .8f) Inst(TEXT("MRLadder"), Cube, MOrange, MrGround(Tk.X + 3.05f, Tk.Y, H), FRotator(0, MrYaw(0), 0), FVector(.06f, .7f, .06f));
			FArenaBlock Bk; Bk.C = FVector2D(At(Tk.X, Tk.Y, 0)); Bk.Half = FVector2D(300.f, 300.f); Blocks.Add(Bk); Pillars.Add(Bk.C);
			// pipe rack: three pipes on low trestles (1.6 m), from the tank to the house
			for (float X = X0 - 13.f; X <= X0 - 5.f; X += 4.f) MBox(X, S * 10.5f, -.2f, .5f, 3.f, 1.4f, 0.f, MGrey, false);
			for (int32 K = 0; K < 3; ++K)
			{
				UStaticMeshComponent* P = Piece(Cyl, nullptr, MrGround(X0 - 9.f, S * (9.6f + K * .9f), 1.65f), FRotator(0.f, MrYaw(0) + 90.f, 90.f), FVector(.7f, .7f, 10.f), K == 1 ? MOrange : MSteel, true);
				if (P) P->ComponentTags.Add(TEXT("Metal"));
			}
			FArenaBlock Pr; Pr.C = FVector2D(At(X0 - 9.f, S * 10.5f, 0)); Pr.Half = FVector2D(170.f, 500.f); Blocks.Add(Pr);
			// overhead pipe bridge from the rack into the house (5.5 m up, robots pass beneath)
			Beam(TEXT("MRPipeBridge"), MrGround(X0 - 14.f, S * 10.5f, 5.6f), MrGround(X0 - 20.f, S * 6.f, 5.6f), .8f, MSteel, true);
			Inst(TEXT("MRPipeRiser"), Cyl, MSteel, MrGround(X0 - 14.f, S * 10.5f, 3.6f), FRotator::ZeroRotator, FVector(.8f, .8f, 4.f));
			// wellhead with a valve wheel beside the tank
			Inst(TEXT("MRWell"), Cyl, MRust, MrGround(X0 + 1.f, S * 17.5f, .8f), FRotator::ZeroRotator, FVector(1.6f, 1.6f, 1.6f), true);
			Inst(TEXT("MRValve"), Cyl, MOrange, MrGround(X0 + 1.f, S * 17.5f, 1.75f), FRotator::ZeroRotator, FVector(1.1f, 1.1f, .1f));
		});
		// the pump jack behind the house: a nodding walking beam on an A-frame (seen from the overlook)
		{
			const FVector Jb = MrGround(X0 - 44.f, 0.f, 0.f);
			MBox(X0 - 44.f, 0.f, -.2f, 7.f, 2.4f, 1.2f, 0.f, MConc, true);
			for (float Sd : { -1.f, 1.f }) Beam(TEXT("MRJackLeg"), Jb + FVector(Sd * 90.f, 0, 120.f), Jb + FVector(0, 0, 560.f), .4f, MOrange, false, true);
			UStaticMeshComponent* B = Piece(Cube, nullptr, Jb + FVector(0, 0, 590.f), FRotator::ZeroRotator, FVector(.5f, 8.f, .7f), MOrange, false);
			if (B) { B->SetMobility(EComponentMobility::Movable); B->ComponentTags.Add(TEXT("MarsPumpBeam")); }
			Inst(TEXT("MRJackHead"), Cube, MGrey, Jb + FVector(0, 400.f, 520.f), FRotator::ZeroRotator, FVector(.8f, 1.2f, 1.8f));
		}
	}

	// ================================================================== drill rigs (5v5 points)
	Pair([&](float S)
	{
		const float X0 = DrillX, Z0 = S * DrillZ;
		// lattice derrick beside the beacon (legs only are solid), a generator skid and drill-pipe stacks
		// the drill-rig link runs diagonally through the beacon: derrick, generator and pipe stack sit ~10 m to either side of it
		const FVector2D Dc(X0 - 6.5f, Z0 + S * 7.6f);
		for (float A : { -1.f, 1.f }) for (float B : { -1.f, 1.f })
		{
			const FVector F = MrGround(Dc.X + A * 2.6f, Dc.Y + B * 2.6f, 0.f), T = MrGround(Dc.X + A * .8f, Dc.Y + B * .8f, 20.f);
			Beam(TEXT("MRDerrickC"), F, T, .5f, MOrange, false, true);
			FArenaBlock Bk; Bk.C = FVector2D(F); Bk.Half = FVector2D(40.f, 40.f); Blocks.Add(Bk);
		}
		for (float H = 3.f; H < 19.f; H += 3.2f)
		{
			const float W = FMath::Lerp(2.6f, .8f, H / 20.f);
			for (int32 K = 0; K < 4; ++K)
			{
				const float A0 = K * PI * .5f + PI * .25f, A1 = A0 + PI * .5f;
				const FVector P0 = MrGround(Dc.X + FMath::Cos(A0) * W * 1.414f, Dc.Y + FMath::Sin(A0) * W * 1.414f, H), P1 = MrGround(Dc.X + FMath::Cos(A1) * W * 1.414f, Dc.Y + FMath::Sin(A1) * W * 1.414f, H);
				Beam(TEXT("MRDerrickBrace"), P0, P1, .2f, MSteel);
			}
		}
		Inst(TEXT("MRBeacon"), Ball, LBeacon, MrGround(Dc.X, Dc.Y, 20.6f), FRotator::ZeroRotator, FVector(.5f), false, false);
		UStaticMeshComponent* Gen = MBox(X0 + 6.5f, Z0 - S * 7.6f, -.2f, 6.f, 2.6f, 2.4f, MPhi(40.f, S), MTeal, true); if (Gen) Gen->ComponentTags.Add(TEXT("Metal"));
		Inst(TEXT("MRGenGrill"), Cube, MGrate, MrGround(X0 + 6.5f, Z0 - S * 7.6f, 2.45f), FRotator(0, MrYaw(MPhi(40.f, S)), 0), FVector(5.f, 2.f, .1f));

	});

	// ================================================================== spawn yards
	Pair([&](float S)
	{
		const float Z0 = S * Spawn;
		// a habitat module lies across the base exit: it screens the yard, three exits run round and past it
		{
			FMrMesh Hab; const FVector Base = MrGround(-12.f, Z0 - S * 24.f, 3.3f);
			Hab.Tube(Base, FVector(0, 1, 0), 24.f * 100.f, 340.f, 26.f, 28, 0.f);
			Hab.Build(this, MWhite, true, TEXT("metal"));
			for (int32 K = 0; K <= 4; ++K) Inst(TEXT("MRModRib"), Cyl, MGrey, Base + FVector(0, K * 600.f, 0), FRotator(0, 0, 90), FVector(7.f, 7.f, .4f));
			for (float E : { 0.f, 2400.f }) Inst(TEXT("MRModEnd"), Cyl, MGrey, Base + FVector(0, E, 0), FRotator(0, 0, 90), FVector(6.6f, 6.6f, .3f));
			Inst(TEXT("MRModBand"), Cube, MOrange, Base + FVector(0, 1200.f, 335.f), FRotator::ZeroRotator, FVector(.9f, 22.f, .12f));
			FArenaBlock Bk; Bk.C = FVector2D(At(0.f, Z0 - S * 24.f, 0)); Bk.Half = FVector2D(340.f, 1200.f); Blocks.Add(Bk);
			for (float X : { -7.f, 7.f }) Inst(TEXT("MRModWindow"), Cube, MGlass, Base + FVector(-S * 300.f, (X + 12.f) * 100.f, 120.f), FRotator::ZeroRotator, FVector(.1f, 2.4f, .8f), false, false);
		}
		// concrete blast barriers behind the yard (the exits ahead stay wide open)
		for (float Sd : { -1.f, 1.f })
		{
			if (UStaticMesh* Bar = FRobotMarsArt::Mesh(TEXT("concrete_road_barrier")))
				for (int32 K = 0; K < 4; ++K)
					if (UStaticMeshComponent* C = Place(Bar, Sd * (18.f + K * 3.3f), Z0 + S * (12.f + K * 1.2f), 3.2f, MrYaw(MPhi(Sd > 0 ? -20.f : 20.f, S)), 0.f, true, false)) C->ComponentTags.Add(TEXT("Concrete"));
			FArenaBlock Bk; Bk.C = FVector2D(At(Sd * 23.f, Z0 + S * 13.8f, 0)); Bk.Half = FVector2D(60.f, 680.f); Bk.Yaw = FMath::DegreesToRadians(MrYaw(MPhi(Sd > 0 ? -20.f : 20.f, S))); Blocks.Add(Bk);
		}
		// landing pad markings, a small hab dome and a lamp mast in each yard
		if (auto* Sc = ARobotVillageScenery::Get())
			for (int32 J = 0; J < 24; ++J)
			{
				TArray<FVector2D> P; for (int32 K = 0; K < 4; ++K) { const float A = (J + K / 4.f * .5f) * 2.f * PI / 24.f; P.Add(FVector2D(FMath::Cos(A) * 13.f, Z0 + FMath::Sin(A) * 13.f)); }
				Sc->Ribbon(P, .35f, .03f, MWhite, 1.f);
			}
		Piece(Ball, nullptr, MrGround(-34.f, Z0 + S * 16.f, -2.f), FRotator::ZeroRotator, FVector(14.f, 14.f, 9.f), MWhite, true);
		Inst(TEXT("MRDomeRing"), Cyl, MGrey, MrGround(-34.f, Z0 + S * 16.f, 0.f), FRotator::ZeroRotator, FVector(14.4f, 14.4f, .6f));
		{ FArenaBlock Bk; Bk.C = FVector2D(At(-34.f, Z0 + S * 16.f, 0)); Bk.Half = FVector2D(700.f, 700.f); Blocks.Add(Bk); }
		Inst(TEXT("MRMastC"), Cyl, MGrey, MrGround(22.f, Z0 + S * 12.f, 7.f), FRotator::ZeroRotator, FVector(.45f, .45f, 14.f), true);
		Inst(TEXT("MRFlood"), Cube, LCold, MrGround(22.f, Z0 + S * 12.f, 13.9f), FRotator(0, MrYaw(90), 0), FVector(.1f, 2.2f, .5f), false, false);
		Light(MrGround(14.f, Z0 + S * 6.f, 10.f), S < 0 ? TEXT("#8ec2ff") : TEXT("#ffb59a"), 900.f, 2600.f);
	});

	// ================================================================== geology
	{
		// canyon walls along the west pass: scanned layered boulders, every piece outside the 14 m corridors
		const TCHAR* WallIds[] = { TEXT("namaqualand_boulder_02"), TEXT("namaqualand_boulder_04"), TEXT("namaqualand_boulder_05"), TEXT("namaqualand_rocks_01") };
		const FVector2D West[] = { {-23, 235}, {-108, 206}, {-160, 155}, {-126, 101}, {-178, 52}, {-162, 0} };
		auto NearPoint = [&](float X, float Z, float Pad)
		{
			for (const FWarZone& Zn : Map.Zones) if (Zn.bCapture && FVector2D::Distance({ X, Z }, { Zn.CX, Zn.CZ }) < Zn.R + Pad) return true;
			return FVector2D::Distance({ X, FMath::Abs(Z) }, { 0.f, Spawn }) < 30.f;
		};
		struct FRockSpot { FVector2D P; float Size; float Yaw; int32 Id; };
		TArray<FRockSpot> Spots;
		for (int32 I = 0; I + 1 < UE_ARRAY_COUNT(West); ++I)
		{
			const FVector2D A = West[I], B = West[I + 1], D = (B - A).GetSafeNormal(), Nn(-D.Y, D.X);
			const float L = FVector2D::Distance(A, B);
			for (float T = 6.f; T < L; T += 13.f)
				for (float Sd : { -1.f, 1.f })
				{
					const float Off = 17.f + 4.f * FMath::Sin(T * .3f + I + Sd), Size = 13.f + 6.f * (.5f + .5f * FMath::Sin(T * .7f + I * 2.f + Sd * 3.f));
					const FVector2D P = A + D * T + Nn * (Sd * Off);
					if (LaneDistance(P.X, P.Y) < Size * .5f + 7.f || NearPoint(P.X, P.Y, 34.f) || P.Size() > Radius - 8.f) continue;
					Spots.Add({ P, Size, float(FMath::RadiansToDegrees(FMath::Atan2(D.X, D.Y))) + Sd * 90.f + T * 7.f, (I * 3 + int32(T)) % 4 });
				}
		}
		// extra outcrops round the pump basin, the shelves and the overlook (high ground keeps open flanks)
		const FRockSpot Hand[] = { { {-148, 30}, 11.f, 20.f, 0 }, { {-182, 26}, 12.f, 110.f, 1 }, { {-200, 12}, 9.f, 40.f, 2 }, { {-104, 52}, 10.f, 70.f, 3 },
			{ {-134, 66}, 9.f, 160.f, 0 }, { {-228, 56}, 14.f, 10.f, 1 }, { {-206, 64}, 8.f, 80.f, 2 }, { {-62, 118}, 8.f, 30.f, 3 }, { {-96, 150}, 9.f, 120.f, 0 },
			{ {-40, 108}, 7.f, 60.f, 2 }, { {-150, 104}, 11.f, 15.f, 1 } };
		for (const FRockSpot& H : Hand) if (LaneDistance(H.P.X, H.P.Y) >= H.Size * .5f + 5.f && !NearPoint(H.P.X, H.P.Y, 4.f)) Spots.Add(H);
		for (const FRockSpot& Sp : Spots)
			Pair([&](float S)
			{
				UStaticMesh* M = FRobotMarsArt::Mesh(WallIds[Sp.Id], 0);
				if (M) Place(M, Sp.P.X, S * Sp.P.Y, Sp.Size, S > 0 ? Sp.Yaw : 180.f - Sp.Yaw, .12f, true, true, 3.f);
				else { UStaticMeshComponent* B = MBox(Sp.P.X, S * Sp.P.Y, -.5f, Sp.Size, Sp.Size * .7f, Sp.Size * .45f, Sp.Yaw, MRock, true); (void)B; }
				++Rocks;
			});
		// the crater wall: layered outcrops of bedded rock ringing the boundary, their feet buried in the slope.
		// Each is a stepped, noise-broken mesh: hard beds stand out as ledges, soft beds are cut back.
		{
			FMrMesh Wall;
			auto Strata = [&](float X, float Z, float W, float Hh, int32 Seed)
			{
				FRandomStream Q(Seed); const float Ph = Q.FRand() * 6.28f; constexpr int32 Seg = 20, Ring = 16; const int32 Beds = 4 + Seed % 3;
				float G = 1.e9f; for (int32 K = 0; K < 8; ++K) { const float A = K * PI * .25f; G = FMath::Min(G, FRobotGround::Z(At(X + FMath::Cos(A) * W * .5f, Z + FMath::Sin(A) * W * .5f, 0))); }
				const FVector C(Z * 100.f, X * 100.f, G - 300.f);
				auto P = [&](int32 J, int32 K)
				{
					const float T = J / float(Ring), A = K * 2.f * PI / Seg, Bed = FMath::Frac(T * Beds), Hard = (FMath::FloorToInt(T * Beds) + Seed) % 2 ? 1.f : .86f;
					const float F = (.8f + .18f * FMath::Sin(A * 3.f + Ph) + .1f * FMath::Cos(A * 7.f + Ph * .7f)) * (1.f - .38f * T) * Hard * (1.f - .07f * Bed) + .03f * FMath::Sin(A * 11.f + T * 17.f);
					return C + FVector(FMath::Cos(A) * W * 50.f * F, FMath::Sin(A) * W * 42.f * F, Hh * 100.f * T + 300.f * T);
				};
				for (int32 J = 0; J < Ring; ++J) for (int32 K = 0; K < Seg; ++K)
				{
					const FVector A = P(J, K), B = P(J, K + 1), D = P(J + 1, K + 1), E = P(J + 1, K);
					Wall.Quad(A, B, D, E, ((A + B + D + E) * .25f - C - FVector(0, 0, Hh * 40.f)).GetSafeNormal());
				}
				const FVector Top = C + FVector(0, 0, (Hh + 3.f) * 100.f * .98f);
				for (int32 K = 0; K < Seg; ++K) Wall.Quad(P(Ring, K), P(Ring, K + 1), Top, Top, FVector::UpVector);
			};
			for (int32 I = 0; I < 46; ++I)
			{
				const float A = I * 2.f * PI / 46.f + .04f * FMath::Sin(I * 5.f);
				if (FMath::Abs(FMath::Sin(A)) > .94f && FMath::Cos(A) > 0.f) continue; // leave the rail's gap in the east wall
				const float D = Radius + 24.f + 12.f * FMath::Sin(I * 2.3f);
				Strata(FMath::Cos(A) * D, FMath::Sin(A) * D, 34.f + 12.f * FMath::Sin(I * 1.7f), 16.f + 9.f * (.5f + .5f * FMath::Sin(I * 0.9f)), 3100 + I);
			}
			Wall.Build(this, MStrata, false, TEXT("stone rock"));
		}		// scree and loose stones at the foot of the walls and rocks; regolith rocks on the open floor (no gameplay)
		for (int32 I = 0; I < 520; ++I)
		{
			const float A = Rng.FRandRange(0.f, 2.f * PI), D = FMath::Sqrt(Rng.FRand()) * (Radius + 30.f);
			const float X = FMath::Cos(A) * D, Z = FMath::Sin(A) * D;
			if (LaneDistance(X, Z) < 7.f || NearPoint(X, Z, 3.f)) continue;
			const bool bWest = X < -70.f;
			const TCHAR* Id = I % 3 == 0 ? TEXT("namaqualand_stones_01") : bWest || I % 3 == 1 ? TEXT("moon_rock_03") : TEXT("moon_rock_05");
			UStaticMesh* M = FRobotMarsArt::Mesh(Id, I % 4);
			if (!M) { Inst(TEXT("MRGravel"), Ball, MRock, MrGround(X, Z, .1f), FRotator(Rng.FRandRange(-20, 20), Rng.FRandRange(0, 360), 0), FVector(.8f, .6f, .3f)); continue; }
			const FBox B = M->GetBoundingBox(); const float Size = Rng.FRandRange(.6f, bWest ? 2.6f : 1.6f), S = Size * 50.f / FMath::Max(1.f, FMath::Max(B.GetExtent().X, B.GetExtent().Y));
			FVector P = MrGround(X, Z); P.Z -= B.Min.Z * S + B.GetExtent().Z * 2.f * S * .25f;
			Inst(FName(*FString::Printf(TEXT("MRScree_%s_%d"), Id, I % 4)), M, nullptr, P, FRotator(Rng.FRandRange(-12, 12), Rng.FRandRange(0, 360), Rng.FRandRange(-12, 12)), FVector(S), false, Size > 1.2f);
		}
		// a few big regolith boulders as cover on the open floor between the lanes
		const FRockSpot Boulders[] = { { {44, 100}, 6.f, 30.f, 0 }, { {-28, 168}, 5.f, 80.f, 0 }, { {84, 22}, 5.f, 10.f, 0 }, { {-20, 120}, 6.f, 150.f, 0 }, { {110, 170}, 6.f, 40.f, 0 } };
		for (const FRockSpot& Bd : Boulders)
			if (LaneDistance(Bd.P.X, Bd.P.Y) >= 6.f)
				Pair([&](float S) { if (UStaticMesh* M = FRobotMarsArt::Mesh(TEXT("moon_rock_01"))) Place(M, Bd.P.X, S * Bd.P.Y, Bd.Size, S > 0 ? Bd.Yaw : 180.f - Bd.Yaw, .15f, true, true); });
	}

	// ================================================================== distant silhouettes on the crater rim and beyond
	{
		struct FFar { float A, D, W, H; int32 Kind; };
		const FFar Far[] = { { 25.f, 900.f, 40.f, 90.f, 0 }, { 70.f, 1250.f, 120.f, 35.f, 1 }, { 140.f, 1050.f, 60.f, 60.f, 2 }, { 200.f, 1500.f, 200.f, 50.f, 1 },
			{ 250.f, 980.f, 30.f, 120.f, 0 }, { 300.f, 1350.f, 90.f, 70.f, 2 }, { 330.f, 820.f, 50.f, 40.f, 1 } };
		for (const FFar& F : Far)
		{
			const float A = FMath::DegreesToRadians(F.A), X = FMath::Cos(A) * F.D, Z = FMath::Sin(A) * F.D;
			const FVector G = MrGround(X, Z, 0.f);
			if (F.Kind == 0) { Piece(Cube, nullptr, G + FVector(0, 0, F.H * 50.f), FRotator(0, F.A, 0), FVector(F.W * .3f, F.W * .3f, F.H), MFar, false, false); Piece(Cube, nullptr, G + FVector(0, 0, F.H * 100.f + 300.f), FRotator(0, F.A, 0), FVector(F.W * .6f, F.W * .1f, 6.f), MFar, false, false); }
			else if (F.Kind == 1) Piece(Ball, nullptr, G, FRotator::ZeroRotator, FVector(F.W, F.W, F.H), MFar, false, false);
			else for (int32 K = 0; K < 4; ++K) Piece(Cyl, nullptr, G + FVector(K * 2400.f, 0, F.H * 50.f), FRotator::ZeroRotator, FVector(F.W * .25f, F.W * .25f, F.H * (.6f + K * .15f)), MFar, false, false);
			Inst(TEXT("MRFarBeacon"), Ball, LBeacon, G + FVector(0, 0, F.H * 100.f + 400.f), FRotator::ZeroRotator, FVector(2.f), false, false);
		}
	}

	// ================================================================== objective markers: posts at the ring with team-neutral lamps
	if (auto* Sc = ARobotVillageScenery::Get())
		for (const FWarZone& Z : Map.Zones)
		{
			if (!Z.bCapture) continue;
			UMaterialInterface* Glow = Lamp(*FString::Printf(TEXT("mrzone%d"), int32(Z.CX + Z.CZ)), *Z.Color, 5.f, 0.f);
			for (int32 J = 0; J < 30; ++J)
			{
				TArray<FVector2D> P; for (int32 K = 0; K < 4; ++K) { const float A = (J + K / 4.f * .6f) * 2.f * PI / 30.f; P.Add(FVector2D(Z.CX + FMath::Cos(A) * Z.R, Z.CZ + FMath::Sin(A) * Z.R)); }
				Sc->Ribbon(P, .18f, .04f, Glow, 1.f);
			}
			for (int32 J = 0; J < 6; ++J)
			{
				const float A = J * PI / 3.f + PI / 6.f;
				const FVector P = MrGround(Z.CX + FMath::Cos(A) * (Z.R + .8f), Z.CZ + FMath::Sin(A) * (Z.R + .8f), 0.f);
				Inst(TEXT("MRZonePost"), Cube, MGrey, P + FVector(0, 0, 90.f), FRotator(0, FMath::RadiansToDegrees(A), 0), FVector(.22f, .22f, 1.8f));
				Inst(TEXT("MRZoneLamp"), Cube, Glow, P + FVector(0, 0, 185.f), FRotator(0, FMath::RadiansToDegrees(A), 0), FVector(.3f, .3f, .22f), false, false);
			}
		}

	UE_LOG(LogTemp, Display, TEXT("MARS_BUILT radius=%.0fm scans=%d rocks=%d modules=%d blocks=%d art=%d"), Map.Radius, Scans, Rocks, Modules, Blocks.Num(), FRobotMarsArt::HasArt() ? 1 : 0);
	(void)bWar; (void)Tn;
}
