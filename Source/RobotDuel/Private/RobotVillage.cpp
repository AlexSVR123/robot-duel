// The Village war map: the agro-town of Alesino (Smolevichi district, Minsk region) in mid October, after rain.
//
// The plan is the user's reference picture, registered against OpenStreetMap and digitised at true scale
// (RobotVillageLayout.h / .inl, made by Tools/Alesino/layout.py, which also draws the overlay of this plan on the
// picture): Ulitsa Tsentralnaya is the asphalt street through the middle (exposed, but it pays the most), the church
// of the Nativity of Christ stands on its north-east side, the Raduzhnaya turning loop with the new cottages lies
// beyond it (the blue base), the fenced farm with the big brick house and the greenhouses is on the south-west
// side, a service lane behind it ends at the red base. Roads, yards and fields carry on beyond the boundary.
//
// What stands on it is built from the generated kit of /Game/Alesino (RobotAutumnArt.h, Tools/Alesino):
//  - houses in families (agro-town cottages in siding, brick houses, old wooden houses with carved window surrounds,
//    sheds, garages, the big brick house): wall panels about 3 m wide are unit meshes with real window and door
//    openings, each a breakable piece that turns into a ragged stub when hit and falls in steps; roofs are real
//    sheets with soffits and fascias on gable ends, a ridge, gutters and chimneys, and cave in when shot through or
//    when a third of the walls are gone (ARobotArena::FArenaHouse);
//  - the church after its photograph: brick panels with round-headed windows that break like a house's, and the
//    vaulted blue roof, drum, gilded domes and apse above them, which fall with the roof;
//  - polycarbonate greenhouses on hoops (fire shatters them, robots crush them), picket, sheet, mesh and pole fences;
//  - parked cars and line poles with sagging wires, which never stand in a robot's way (RobotArenaProps.cpp);
//  - birches, maples, limes, oaks, apples and shrubs in their autumn colours (ARobotVillageScenery::Leafy), tired
//    grass and fallen leaves where the wind leaves them (the ground knows: RobotVillageGround.cpp).
// The wind that moves all of it is ARobotAutumnWind.
//
// Coordinates: map metres (x up the street to the north-west, z across it toward the red base in the south-west);
// Unreal X = z, Unreal Y = x (ARobotArena::ToUE). See RobotVillageLayout.h for why +x is north-west.

#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotAutumnArt.h"
#include "RobotAutumnWind.h"
#include "RobotFx.h"
#include "RobotProjectile.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotVillageScenery.h"
#include "RobotVillageLayout.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/StaticMesh.h"
#include "Math/RandomStream.h"
#include "HAL/IConsoleManager.h"

#if !UE_BUILD_SHIPPING
static TAutoConsoleVariable<int32> CVarVillageTactics(TEXT("rd.VillageTactics"), 1,
	TEXT("Authored Village battle yards, shops, tower and sheltered sector beacons. 0 = surveyed legacy baseline; rebuild the map after changing."));
#endif

bool RobotAlesino::Battle::Enabled()
{
#if UE_BUILD_SHIPPING
	return true;
#else
	return CVarVillageTactics.GetValueOnAnyThread() != 0;
#endif
}

namespace
{
	FLinearColor VHex(const TCHAR* H) { return URobotDuelDataSubsystem::HexColor(H); }
	/** map metres (x, z) and height -> Unreal cm */
	FVector VAt(float X, float Z, float H) { return FVector(Z * RD_M, X * RD_M, H * RD_M); }
	FVector VAt(const FVector2D& P, float H) { return VAt(P.X, P.Y, H); }
	/** a piece whose own Y runs along map angle A (boxes, roof sheets, fence sections, greenhouse bays) */
	FRotator YawY(float A, float Pitch = 0.f) { return FRotator(Pitch, -A, 0.f); }
	/** a piece whose own +X points along map angle A (a wall panel's outside, a car's nose, the church's altar end) */
	FRotator YawX(float A) { return FRotator(0.f, 90.f - A, 0.f); }
	float AngleOf(const FVector2D& D) { return FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)); }
	/** a polyline moved sideways by D metres (left of its direction is +) */
	TArray<FVector2D> VOffset(const TArray<FVector2D>& P, float D)
	{
		TArray<FVector2D> Out;
		for (int32 i = 0; i < P.Num(); ++i)
		{
			const FVector2D Dd = (P[FMath::Min(i + 1, P.Num() - 1)] - P[FMath::Max(i - 1, 0)]).GetSafeNormal();
			Out.Add(P[i] + FVector2D(-Dd.Y, Dd.X) * D);
		}
		return Out;
	}
	const RobotAlesino::FAlHouse* HouseNamed(const TCHAR* Name)
	{
		for (const RobotAlesino::FAlHouse& H : RobotAlesino::GAlHouses) if (FCString::Strcmp(H.Name, Name) == 0) return &H;
		return nullptr;
	}
	/** a point by a house: Along its long axis from the centre, Across to the side (m) */
	FVector2D HousePoint(const RobotAlesino::FAlHouse& H, float Along, float Across)
	{
		return FVector2D(H.X, H.Z) + RobotAlesino::Dir(H.Deg) * Along + RobotAlesino::Dir(H.Deg + 90.f) * Across;
	}
	/** a mesh's material slot by name, and what goes in it */
	struct FAlSlot { const TCHAR* Key; UMaterialInterface* Value; };
	/** does a building's footprint reach into a base's yard (the five starting lanes and room to turn)? */
	bool InBaseYard(const FVector2D& C, float Deg, float HalfL, float HalfW)
	{
		using namespace RobotAlesino;
		const FVector2D Ax = Dir(Deg), Ac = Dir(Deg + 90.f);
		for (float I : { -1.f, 0.f, 1.f })
			for (float J : { -1.f, 0.f, 1.f })
			{
				const FVector2D P = C + Ax * (I * HalfL) + Ac * (J * HalfW);
				if (FMath::Abs(P.X) < 24.5f && FMath::Abs(FMath::Abs(P.Y) - (Spawn + 1.f)) < 4.6f) return true;
			}
		for (float Sg : { -1.f, 1.f })
			for (float X = -24.f; X <= 24.f; X += 4.f)
				for (float Dz : { -4.f, 0.f, 4.f })
					if (InRect(FVector2D(X, Sg * (Spawn + 1.f) + Dz), C, Deg, HalfL, HalfW, 0.5f)) return true;
		return false;
	}
}

FMapDef URobotDuelDataSubsystem::MakeVillageMap(const FRobotDuelData& Data)
{
	using namespace RobotAlesino;
	FMapDef M;
	M.Theme = TEXT("village");
	M.Radius = Radius;
	M.WallHeight = 2.f;
	M.SpawnDistance = Spawn;
	M.Barrel = Data.WarMap.Barrel;
	// A returning robot shops in its own sheltered respawn courtyard, across all five starting lanes.
	M.Shops = Battle::Enabled() ? TArray<FVector2D>{ Battle::BaseCourt(0), Battle::BaseCourt(1) }
		: TArray<FVector2D>{ FVector2D(GAlShopX[0], GAlShopZ[0]), FVector2D(GAlShopX[1], GAlShopZ[1]) };
	if (Battle::Enabled())
	{
		M.SectorPoints = UE_ARRAY_COUNT(Battle::BeaconSpecs);
		for (const Battle::FBeaconSpec& B : Battle::BeaconSpecs)
		{
			FWarZone Z; Z.Name = B.Name; Z.CX = B.C.X; Z.CZ = B.C.Y; Z.R = B.R; Z.bCapture = true; Z.Color = TEXT("#ffc53d");
			M.SectorBeacons.Add(Z);
		}
	}
	auto Zone = [&](const TCHAR* Name, float Rate, float Hx, float Hz, const TCHAR* Col)
	{
		FWarZone Z; Z.Name = Name; Z.Rate = Rate; Z.HalfX = Hx; Z.HalfZ = Hz; Z.R = 0.f; Z.Color = Col;
		M.Zones.Add(Z);
	};
	// the asphalt is open to fire from the yards on both sides, and pays the most
	Zone(TEXT("Main road"), 20.f, 62.f, 4.5f, TEXT("#ffc53d"));
	Zone(TEXT("Roadside"), 9.f, 78.f, 14.f, TEXT("#e0a23a"));
	Zone(TEXT("Yards"), 4.f, 100.f, 60.f, TEXT("#9a7b45"));
	// boxes and gas bottles in the yards: by the sheds, the garages and the back doors
	struct FSpot { const TCHAR* House; float Along, Across; int32 Stack; };
	auto Spot = [&](const FSpot& Sp, FVector2D& Out)
	{
		const FAlHouse* H = HouseNamed(Sp.House);
		if (!H) return false;
		Out = HousePoint(*H, FMath::Sign(Sp.Along) * (H->L * 0.5f) + Sp.Along, Sp.Across);
		return Clear(Out, 2.f) && !InBuilding(Out, 1.f) && RoadDist(Out) > 1.f && Out.Size() < Radius - 4.f;
	};
	static const FSpot Crates[] = {
		{ TEXT("packing_shed"), 2.2f, -2.f, 0 }, { TEXT("packing_shed"), 2.2f, -0.6f, 0 }, { TEXT("packing_shed"), 2.2f, -1.3f, 1 },
		{ TEXT("garage_w"), 2.4f, 2.6f, 0 }, { TEXT("garage_e"), -2.4f, -2.6f, 0 }, { TEXT("yard_shed"), 2.f, 1.f, 0 },
		{ TEXT("big_house"), -2.6f, 4.f, 0 }, { TEXT("plot_house"), 2.4f, 2.f, 0 }, { TEXT("red_house"), -2.4f, -3.f, 0 }, { TEXT("teal_cottage_w"), 2.4f, 3.f, 0 },
	};
	for (const FSpot& Sp : Crates)
	{
		FVector2D P;
		if (!Spot(Sp, P)) continue;
		FMapCrate Cr; Cr.X = P.X; Cr.Z = P.Y; Cr.Stack = Sp.Stack; M.Crates.Add(Cr);
	}
	static const FSpot Bottles[] = { { TEXT("garage_w"), -2.2f, -2.f, 0 }, { TEXT("yard_shed"), -2.f, -1.5f, 0 }, { TEXT("packing_shed"), -2.2f, 2.5f, 0 },
		{ TEXT("bluegrey_house"), 2.2f, 2.f, 0 }, { TEXT("dark_house"), -2.2f, 2.f, 0 } };
	for (const FSpot& Sp : Bottles)
	{
		FVector2D P;
		if (Spot(Sp, P)) M.Barrels.Add(P);
	}
	return M;
}

// ------------------------------------------------------------------ the ground under the layout

bool VillageInField(float X, float Z); // RobotVillageGround.cpp

FVillageGroundSpec VillageGroundSpec(const FMapDef& Map)
{
	using namespace RobotAlesino;
	FVillageGroundSpec S;
	S.Radius = Map.Radius;
	// Tsentralnaya is level between its two junctions and a little beyond
	S.MainX0 = -(StreetHalf + 4.f);
	S.MainX1 = StreetHalf + 4.f;
	for (const FAlRoad& Rd : GAlRoads)
	{
		FVillageGroundSpec::FLine L;
		L.P = Rd.P;
		L.W = Rd.W + (Rd.Kind == 0 ? 2.5f : 0.f);
		L.Kind = Rd.Kind;
		S.Roads.Add(L);
	}
	{
		// the turning loop as a closed ring
		FVillageGroundSpec::FLine L;
		const float Rm = (GAlLoopR + GAlLoopIsland) * 0.5f;
		for (int32 k = 0; k <= 16; ++k) L.P.Add(FVector2D(GAlLoopX, GAlLoopZ) + Dir(k * 22.5f) * Rm);
		L.W = GAlLoopR - GAlLoopIsland + 2.f;
		S.Roads.Add(L);
	}
	auto Pad = [&](const FVector2D& C, float Deg, float HalfL, float HalfW)
	{
		FVillageGroundSpec::FPad P; P.C = C; P.Deg = Deg; P.HalfL = HalfL; P.HalfW = HalfW;
		S.Pads.Add(P);
	};
	for (const FAlHouse& H : GAlHouses) Pad(FVector2D(H.X, H.Z), H.Deg, H.L * 0.5f, H.W * 0.5f);
	// the church with its steps and apse
	Pad(FVector2D(GAlChurchX, GAlChurchZ) - Dir(GAlChurchDeg) * 1.5f, GAlChurchDeg, 10.5f, 5.6f);
	for (const FAlRect& T : GAlTubes) Pad(FVector2D(T.X, T.Z), T.Deg, T.L * 0.5f, T.W * 0.5f);
	// the bases: the middle lane and the +/-10 and +/-20 m lanes beside it
	for (float Sg : { -1.f, 1.f })
		for (float X : { -14.f, 0.f, 14.f }) S.Discs.Add(FVector(X, Sg * (Map.SpawnDistance + 1.f), 13.f));
	for (const FVector2D& Sp : Map.Shops) S.Discs.Add(FVector(Sp.X, Sp.Y, 7.f));
	if (Battle::Enabled())
	{
		for (const Battle::FCoverSpec& C : Battle::CoverSpecs) Pad(C.C, C.Deg, C.L * .5f + .8f, C.W * .5f + .8f);
		for (const Battle::FBeaconSpec& B : Battle::BeaconSpecs) S.Discs.Add(FVector(B.C.X, B.C.Y, B.R + 2.f));
		S.Discs.Add(FVector(Battle::TowerCenter().X, Battle::TowerCenter().Y, Battle::TowerPadRadius));
	}
	return S;
}

void ARobotArena::BuildVillage(const FMapDef& Map, bool bWar)
{
	using namespace RobotAlesino;
	using A = FRobotAutumnArt;
	const float R = Map.Radius, SpawnM = Map.SpawnDistance;
	ARobotVillageScenery* S = ARobotVillageScenery::Get();
	if (!S || !S->bAutumn)
	{
		UE_LOG(LogTemp, Warning, TEXT("Village: the Alesino art (/Game/Alesino) is missing, the map is bare ground"));
		return;
	}
	FRandomStream Rng(1964);
	UStaticMesh* Cube = FRobotShapes::Cube();
	UStaticMesh* Cyl = FRobotShapes::Cylinder();
	auto Gnd = [S](const FVector2D& P) { return S->H(P); };
	auto MI = [](const TCHAR* N) { return FRobotAutumnArt::Mat(N); };
	auto SM = [](const TCHAR* N) { return FRobotAutumnArt::Mesh(N); };
	using FSlots = TArray<FAlSlot>;
	struct FWeatherContext { bool Active = false; float Base = 0.f, Eave = 0.f, Seed = 0.f; } Weather;
	struct FWeatherScope
	{
		FWeatherContext& Ref; FWeatherContext Previous;
		FWeatherScope(FWeatherContext& In, float Base, float Eave, float Seed) : Ref(In), Previous(In) { Ref = { true, Base, Eave, Seed }; }
		~FWeatherScope() { Ref = Previous; }
	};

	// what a shot does to a piece is read from its surface tag: say what it is made of
	auto Retag = [](UPrimitiveComponent* C, const TCHAR* Hint)
	{
		if (!C) return;
		C->ComponentTags.RemoveAll([](const FName& T) { const FString N = T.ToString(); return N.StartsWith(TEXT("Impact")) && N != TEXT("ImpactGroundLayer"); });
		FRobotFx::TagSurface(C, Hint);
	};
	// a piece of its own (it can break, fall or be hidden), its mesh's slots dressed by name
	auto Live = [&](UStaticMesh* Mesh, const FVector& Loc, const FRotator& Rot, const FVector& Size, const FSlots& Sl, bool bCollide, const TCHAR* Hint, bool bShadow = true) -> UStaticMeshComponent*
	{
		if (!Mesh) return nullptr;
		UStaticMeshComponent* C = Piece(Mesh, nullptr, Loc, Rot, Size, Sl.Num() ? Sl[0].Value : nullptr, bCollide, bShadow);
		for (const FAlSlot& P : Sl) A::Slot(C, P.Key, P.Value);
		if (Weather.Active) A::Weathering(C, Weather.Base, Weather.Eave, Weather.Seed);
		Retag(C, Hint);
		return C;
	};
	// a piece that only stands there: one instance in a batch shared by everything with the same mesh and materials
	TSet<FName> Dressed;
	auto Static = [&](UStaticMesh* Mesh, const FVector& Loc, const FRotator& Rot, const FVector& Size, const FSlots& Sl, bool bShadow = true, float CullM = 0.f, bool bCollide = false)
	{
		if (!Mesh || !Sl.Num() || !Sl[0].Value) return;
		FString K = Mesh->GetName();
		for (const FAlSlot& P : Sl) { K += TEXT("|"); K += P.Value ? P.Value->GetName() : TEXT("-"); }
		if (bCollide) K += TEXT("|c");
		if (!bShadow) K += TEXT("|n");
		const FName Key(*K);
		const int32 Instance = S->Add(Key, Mesh, Sl[0].Value, FTransform(Rot, Loc, Size), bCollide, bShadow, CullM);
		if (Weather.Active) A::Weathering(S->Batch(Key), Weather.Base, Weather.Eave, Weather.Seed, Instance);
		if (Dressed.Contains(Key)) return;
		Dressed.Add(Key);
		if (UInstancedStaticMeshComponent* C = S->Batch(Key)) for (const FAlSlot& P : Sl) A::Slot(C, P.Key, P.Value);
	};
	auto Put = [&](bool bLive, UStaticMesh* Mesh, const FVector& Loc, const FRotator& Rot, const FVector& Size, const FSlots& Sl, bool bCollide, const TCHAR* Hint, bool bShadow = true) -> UStaticMeshComponent*
	{
		if (bLive) return Live(Mesh, Loc, Rot, Size, Sl, bCollide, Hint, bShadow);
		Static(Mesh, Loc, Rot, Size, Sl, bShadow);
		return nullptr;
	};
	// robots walk through it and flatten it, shots knock it down (fences, greenhouses, woodpiles)
	auto Soft = [&](UStaticMeshComponent* C, float Hp, const FVector2D& Half = FVector2D::ZeroVector) -> int32
	{
		if (!C) return INDEX_NONE;
		C->SetCollisionObjectType(ECC_WorldDynamic);
		C->ComponentTags.Add(TEXT("Soft"));
		const int32 Bi = Breakable(C, Hp);
		if (Bi != INDEX_NONE) { FArenaBreakable& B = Breakables[Bi]; B.bFull = true; B.bTrample = true; B.TrampleHalf = Half; Trample.Add(Bi); }
		return Bi;
	};

	// ---- materials
	UMaterialInterface* MAsphalt = MI(TEXT("MI_AL_Asphalt"));
	UMaterialInterface* MPath = MI(TEXT("MI_AL_PathConcrete"));
	UMaterialInterface* MGravel = MI(TEXT("MI_AL_Gravel"));
	UMaterialInterface* MDirt = MI(TEXT("MI_AL_DirtLane"));
	UMaterialInterface* MBed = MI(TEXT("MI_AL_Bed"));
	UMaterialInterface* MSand = MI(TEXT("MI_AL_Sand"));
	UMaterialInterface* MInner = MI(TEXT("MI_AL_Inner"));
	UMaterialInterface* MFloor = MI(TEXT("MI_AL_Floor"));
	UMaterialInterface* MPlinth = MI(TEXT("MI_AL_Plinth"));
	UMaterialInterface* MConcrete = MI(TEXT("MI_AL_Concrete"));
	UMaterialInterface* MGlass = MI(TEXT("MI_AL_Glass"));
	UMaterialInterface* MGlassPlain = MI(TEXT("MI_AL_GlassPlain"));
	UMaterialInterface* MMetal = MI(TEXT("MI_AL_Metal"));
	UMaterialInterface* MIron = MI(TEXT("MI_AL_Iron"));
	UMaterialInterface* MPost = MI(TEXT("MI_AL_PostSteel"));
	UMaterialInterface* MSoffit = MI(TEXT("MI_AL_Soffit"));
	UMaterialInterface* MTrimWhite = MI(TEXT("MI_AL_TrimWhite"));
	UMaterialInterface* MTrimWood = MI(TEXT("MI_AL_TrimWood"));
	UMaterialInterface* MPlanksOld = MI(TEXT("MI_AL_PlanksOld"));
	UMaterialInterface* MPlanksBrown = MI(TEXT("MI_AL_PlanksBrown"));
	UMaterialInterface* MBrickRed = MI(TEXT("MI_AL_BrickRed"));
	static const TCHAR* WallNames[] = { TEXT("MI_AL_SidingCream"), TEXT("MI_AL_BrickRed"), TEXT("MI_AL_BrickYellow"), TEXT("MI_AL_Logs"), TEXT("MI_AL_PlasterWhite"),
		TEXT("MI_AL_PlasterGrey"), TEXT("MI_AL_SheetWall"), TEXT("MI_AL_PlanksGreen"), TEXT("MI_AL_PlanksBlue") };
	static const TCHAR* WallHints[] = { TEXT("wood siding"), TEXT("brick"), TEXT("brick"), TEXT("wood logs"), TEXT("plaster"), TEXT("plaster"), TEXT("metal sheet"), TEXT("wood boards"), TEXT("wood boards") };
	UMaterialInterface* MWall[9];
	for (int32 i = 0; i < 9; ++i) MWall[i] = MI(WallNames[i]);
	UMaterialInterface* MRoof[10];
	for (int32 i = 0; i < 10; ++i) MRoof[i] = MI(*FString::Printf(TEXT("MI_AL_Roof%d"), i));
	UMaterialInterface* MPaint[7];
	for (int32 i = 0; i < 7; ++i) MPaint[i] = MI(*FString::Printf(TEXT("MI_AL_CarPaint%d"), i));
	static const TCHAR* TrimNames[] = { TEXT("MI_AL_TrimWhite"), TEXT("MI_AL_TrimBlue"), TEXT("MI_AL_TrimGreen"), TEXT("MI_AL_TrimBrown") };
	UMaterialInterface* MTrim[4];
	for (int32 i = 0; i < 4; ++i) MTrim[i] = MI(TrimNames[i]);

	// ---- meshes of the kit
	UStaticMesh* WallPlain = SM(TEXT("U_WallPlain"));
	UStaticMesh* WallWinA = SM(TEXT("U_WallWindowA"));
	UStaticMesh* WallWinB = SM(TEXT("U_WallWindowB"));
	UStaticMesh* WallWinC = SM(TEXT("U_WallWindowC"));
	UStaticMesh* WallDoorA = SM(TEXT("U_WallDoorA"));
	UStaticMesh* WallDoorB = SM(TEXT("U_WallDoorB"));
	UStaticMesh* WallGate = SM(TEXT("U_WallGate"));
	UStaticMesh* WallBroken[2] = { SM(TEXT("U_WallBroken")), SM(TEXT("U_WallBrokenB")) };
	UStaticMesh* GableWin = SM(TEXT("U_Gable"));
	UStaticMesh* GablePlain = SM(TEXT("U_GablePlain"));
	UStaticMesh* RoofSheet = SM(TEXT("U_RoofSheet"));
	UStaticMesh* RidgeCap = SM(TEXT("U_RidgeCap"));
	UStaticMesh* Gutter = SM(TEXT("U_Gutter"));
	UStaticMesh* Chimney[2] = { SM(TEXT("U_Chimney")), SM(TEXT("U_ChimneyB")) };
	UStaticMesh* PorchCanopy = SM(TEXT("U_PorchCanopy"));
	UStaticMesh* Steps = SM(TEXT("U_Steps"));

	// ================================================================== enduring battle-yard masonry
	// Reinforced stock bays and old brick yard walls fit the village without relying on a house surviving the match.
	// Only the rectangular core collides; coping and recessed piers do not quietly narrow the authored portals.
	if (Battle::Enabled())
	{
		for (const Battle::FCoverSpec& C : Battle::CoverSpecs)
		{
			const FVector2D Along = Dir(C.Deg);
			const float G = Gnd(C.C), Seed = Hash01(C.C, 383);
			const FWeatherScope Context(Weather, G * RD_M, (G + C.H) * RD_M, Seed);
			UStaticMeshComponent* Body = Solid(VAt(C.C, G + C.H * .5f - .2f), FVector(C.W, C.L, C.H + .4f), -C.Deg, MBrickRed);
			if (Body)
			{
				Retag(Body, TEXT("brick masonry"));
				Body->ComponentTags.Add(TEXT("VillagePermanentCover"));
				Body->ComponentTags.Add(TEXT("VillageTacticalCover"));
				Body->ComponentTags.Add(C.Role == Battle::ECoverRole::Base ? TEXT("VillageBaseCover") : TEXT("VillagePocketCover"));
				A::Weathering(Body, G * RD_M, (G + C.H) * RD_M, Seed);
				Pillars.Add(FVector2D(Body->GetComponentLocation()));
				Footprints.Add(Blocks.Last());
			}
			Live(Cube, VAt(C.C, G + C.H - .02f), YawY(C.Deg), FVector(C.W + .14f, C.L, .18f), { { TEXT(""), MConcrete } }, false, TEXT("concrete coping"));
			Live(Cube, VAt(C.C, G + .28f), YawY(C.Deg), FVector(C.W + .04f, C.L, .56f), { { TEXT(""), MPlinth } }, false, TEXT("concrete foundation"));
			const int32 Bays = FMath::Max(1, FMath::RoundToInt(C.L / 4.f));
			for (int32 i = 0; i <= Bays; ++i)
			{
				const FVector2D P = C.C + Along * FMath::Clamp(-C.L * .5f + C.L * i / Bays, -C.L * .5f + .24f, C.L * .5f - .24f);
				Live(Cube, VAt(P, G + C.H * .5f), YawY(C.Deg), FVector(C.W + .08f, .42f, C.H), { { TEXT(""), MConcrete } }, false, TEXT("concrete pier"));
			}
		}
		BuildVillageTower();
	}

	// ================================================================== roads
	// Draped strips with ragged edges; where two meet the higher one lies over the other's faded end, and the surface
	// is mapped by world position, so there is no seam. Lift order: gravel verge < lanes < side roads < the street.
	{
		const TArray<FVector2D> Main = { FVector2D(-(StreetHalf + 4.f), 0.f), FVector2D(StreetHalf + 4.f, 0.f) };
		for (const FAlRoad& Rd : GAlRoads)
		{
			if (Rd.Kind == 0)
			{
				S->Road(Rd.P, Rd.W + 2.4f, 0.016f, MGravel, 0.f, 0.9f, 0.9f, 0.f);
				S->Road(Rd.P, Rd.W, 0.036f, MAsphalt, 0.03f, 0.45f, 0.5f, 0.f);
			}
			else if (Rd.Kind == 1) S->Road(Rd.P, Rd.W, 0.02f, MDirt, 0.f, 1.f, 0.8f, 1.f);
			else if (Rd.Kind == 2) S->Road(Rd.P, Rd.W, 0.03f, MPath, 0.f, 0.16f, 0.45f, 0.f, 1.2f);
			else S->Road(Rd.P, Rd.W, 0.024f, MGravel, 0.012f, 0.9f, 0.7f, 0.6f);
		}
		S->Road(Main, StreetW + 2.6f, 0.02f, MGravel, 0.f, 0.9f, 0.9f, 0.f, 2.f);
		S->Road(Main, StreetW, 0.05f, MAsphalt, 0.04f, 0.45f, 0.5f, 0.f, 2.f);
		// the two junctions: an apron of asphalt that rounds the corners
		for (float Sg : { -1.f, 1.f }) S->RoadPatch(FVector2D(Sg * 90.22f, 0.f), 0.f, 15.f, 15.f, 0.043f, MAsphalt, true, 2.2f, 0.5f, 0.35f);
		// the Raduzhnaya turning loop: an asphalt ring round a grass island
		{
			TArray<FVector2D> Ring;
			const float Rm = (GAlLoopR + GAlLoopIsland) * 0.5f;
			for (int32 k = 0; k <= 40; ++k) Ring.Add(FVector2D(GAlLoopX, GAlLoopZ) + Dir(k * 9.f) * Rm);
			S->Road(Ring, GAlLoopR - GAlLoopIsland + 2.f, 0.016f, MGravel, 0.f, 0.8f, 0.9f, 0.f, 1.5f, true);
			S->Road(Ring, GAlLoopR - GAlLoopIsland, 0.036f, MAsphalt, 0.02f, 0.45f, 0.5f, 0.f, 1.5f, true);
		}
		// a worn broken centre line on the street
		UMaterialInterface* MLine = MI(TEXT("MI_AL_TrimWhite"));
		for (float X = -StreetHalf + 5.f; X < StreetHalf - 5.f; X += 9.f)
			if (Hash01(FVector2D(X, 0.f), 7) > 0.18f)
				Inst(TEXT("al_dash"), Cube, MLine, VAt(X, 0.f, Gnd(FVector2D(X, 0.f)) + 0.092f), YawY(0.f), FVector(0.11f, 2.6f + Hash01(FVector2D(X, 1.f), 9) * 0.5f, 0.006f), false, false);
		// the bases: a gravel yard across the five starting lanes
		for (float Sg : { -1.f, 1.f }) S->RoadPatch(FVector2D(0.f, Sg * (SpawnM + 1.f)), 0.f, 50.f, 12.f, 0.022f, MGravel, false, 2.f, 0.8f, 0.4f);
	}
	// yards, beds and slabs marked in the picture. Kind: 0 a dug bed, 1 sand or straw, 2 a concrete slab, 3 a gravel yard
	for (const FAlRect& B : GAlBeds)
	{
		const FVector2D C(B.X, B.Z);
		if (!Clear(C, 3.f)) continue;
		UMaterialInterface* M = B.Kind == 0 ? MBed : B.Kind == 1 ? MSand : B.Kind == 2 ? MPath : MGravel;
		S->RoadPatch(C, B.Deg, B.L, B.W, B.Kind == 2 ? 0.03f : 0.026f, M, false, B.Kind == 2 ? 0.12f : 0.6f, B.Kind == 0 ? 0.9f : 0.5f, B.Kind == 0 ? 0.45f : 0.3f);
	}
	// the fire pond's water
	S->Pond(MI(TEXT("M_AL_Water")));

	// ================================================================== trees
	auto Plant = [&](const FVector2D& P, int32 Species, float Sc, bool bSolid, bool bFar)
	{
		// birch, maple, lime, oak, apple, shrub; (a spruce in the table stands as a lime: no conifers in these yards)
		static const int32 First[] = { 0, 2, 4, 6, 7, 9, 4 }, Count[] = { 2, 2, 2, 1, 2, 2, 2 };
		const int32 Sp = FMath::Clamp(Species, 0, 6);
		const int32 Kind = First[Sp] + FMath::Min(int32(Hash01(P, 17) * Count[Sp]), Count[Sp] - 1);
		S->Leafy(P, Kind, Sc * FMath::Lerp(0.92f, 1.08f, Hash01(P, 19)), Hash01(P, 23) * 360.f, bSolid && Sp != 5, bFar);
	};
	for (const FAlTree& T : GAlTrees)
	{
		const FVector2D P(T.X, T.Z);
		if (!Clear(P, 3.f) || InBuilding(P, 1.2f) || RoadDist(P) < 0.6f) continue;
		const float Rr = P.Size();
		if (FMath::Abs(Rr - R - 1.2f) < 2.f) continue; // not in the boundary line
		Plant(P, T.Species, T.Scale, Rr < R, Rr > R + 30.f);
	}

	// ================================================================== houses
	// A gable roof on a body L long (along Ang) and W wide: two sheets, the ridge, gutters, gable ends, chimneys.
	auto GableRoof = [&](int32 Hi, bool bLive, const FVector2D& C, float Z0, float Ang, float L, float W, float WallH, float Pitch, UMaterialInterface* Rm, UMaterialInterface* Gm,
		UMaterialInterface* Trim, bool bMetal, bool bAttic, int32 Chimneys, const TCHAR* GableHint, int32 Seed)
	{
		const float Oe = 0.5f, Og = 0.42f, Th = FMath::DegreesToRadians(Pitch), Tn = FMath::Tan(Th), Cs = FMath::Cos(Th);
		const float Hw = W * 0.5f, Run = Hw + Oe, Rise = Hw * Tn, SlabW = Run / Cs + 0.05f, Len = L + Og * 2.f;
		const FVector2D Ax = Dir(Ang), Ac = Dir(Ang + 90.f);
		UMaterialInterface* Fascia = MI(Seed % 3 == 0 ? TEXT("MI_AL_FasciaBrown") : TEXT("MI_AL_Fascia"));
		auto Keep = [&](UStaticMeshComponent* Pc, bool bSolid)
		{
			if (!Pc || !Houses.IsValidIndex(Hi)) return;
			if (bSolid) { Pc->ComponentTags.Add(TEXT("Roof")); Pc->ComponentTags.Add(TEXT("RoofSolid")); if (bMetal) Pc->ComponentTags.Add(TEXT("Metal")); }
			Houses[Hi].Roof.Add(Pc);
		};
		const TCHAR* RoofHint = bMetal ? TEXT("metal roof") : TEXT("slate roof");
		for (float Sg : { -1.f, 1.f })
		{
			// a sheet: centred half way down its slope, pitched about the ridge (its own Y)
			const FVector2D P = C + Ac * (Sg * Run * 0.5f);
			const float Zc = WallH + (Hw - Run * 0.5f) * Tn + 0.08f / Cs;
			Keep(Put(bLive, RoofSheet, VAt(P, Z0 + Zc), FRotator(-Sg * Pitch, -Ang, 0.f), FVector(SlabW, Len, 0.16f), { { TEXT("roof"), Rm }, { TEXT("soffit"), MSoffit }, { TEXT("fascia"), Fascia } }, bLive, RoofHint), true);
			Keep(Put(bLive, Gutter, VAt(C + Ac * (Sg * (Run + 0.06f)), Z0 + WallH - Oe * Tn + 0.01f), YawY(Ang), FVector(0.14f, Len, 0.07f), { { TEXT("metal"), MMetal } }, false, TEXT("metal"), false), false);
			// a downpipe at one end of each eave
			const FVector2D Dp = C + Ac * (Sg * (Hw + 0.09f)) + Ax * (Sg * (L * 0.5f - 0.12f));
			const float Zt = WallH - 0.12f;
			Keep(Put(bLive, Cyl, VAt(Dp, Z0 + Zt * 0.5f), FRotator::ZeroRotator, FVector(0.085f, 0.085f, Zt), { { TEXT(""), MMetal } }, false, TEXT("metal"), false), false);
		}
		Keep(Put(bLive, RidgeCap, VAt(C, Z0 + WallH + Rise + 0.1f / Cs + 0.02f), YawY(Ang), FVector(0.38f, Len + 0.04f, 0.13f), { { TEXT("roof"), Rm } }, false, RoofHint, false), false);
		for (float Sg : { -1.f, 1.f })
		{
			const FVector Loc = VAt(C + Ax * (Sg * (L * 0.5f - 0.13f)), Z0 + WallH + Rise * 0.5f);
			Keep(Put(bLive, bAttic ? GableWin : GablePlain, Loc, YawX(Ang + (Sg > 0.f ? 0.f : 180.f)), FVector(0.25f, W - 0.04f, Rise),
				{ { TEXT("wall"), Gm }, { TEXT("inner"), MInner }, { TEXT("trim"), Trim }, { TEXT("glass"), MGlassPlain } }, false, GableHint), false);
		}
		for (int32 k = 0; k < Chimneys; ++k)
		{
			// through the slope near the ridge; its top stands clear of the ridge
			const float Off = W * (k == 0 ? 0.16f : -0.2f), Alo = L * (k == 0 ? 0.2f : -0.28f);
			const float RoofZ = WallH + (Hw - FMath::Abs(Off)) * Tn, Top = WallH + Rise + 0.75f, Bot = RoofZ - 0.35f;
			Keep(Put(bLive, Chimney[(Seed + k) % 2], VAt(C + Ax * Alo + Ac * Off, Z0 + (Top + Bot) * 0.5f), YawY(Ang), FVector(0.62f, 0.62f, Top - Bot),
				{ { TEXT("brick"), MBrickRed }, { TEXT("cap"), MConcrete } }, false, TEXT("brick chimney")), false);
		}
		if (Houses.IsValidIndex(Hi)) Houses[Hi].RoofMax = Houses[Hi].RoofHp = Houses[Hi].RoofMax + L * W * 3.5f;
	};

	// One house of the table. Live = inside the field: every wall panel breaks, the roof falls. Otherwise it only stands
	// there (beyond the boundary), built from the same pieces as shared instances; bBlock = it reaches into the field,
	// so robots and shots must still meet it.
	int32 HouseNo = 0;
	auto House = [&](const FAlHouse& Hs, bool bLive, bool bBlock)
	{
		++HouseNo;
		float L = Hs.L, W = Hs.W, Ang = Hs.Deg;
		if (W > L) { Swap(L, W); Ang += 90.f; }
		const FVector2D C(Hs.X, Hs.Z), Ax = Dir(Ang), Ac = Dir(Ang + 90.f);
		const float Z0 = Gnd(C);
		const int32 Seed = int32(Hash01(C, 3) * 9973.f);
		const FWeatherScope Context(Weather, Z0 * RD_M, (Z0 + Hs.WallH) * RD_M, Hash01(C, 3));
		const int32 Fam = FMath::Clamp(Hs.Family, 0, 5), Wi = FMath::Clamp(Hs.Wall, 0, 8), Ri = FMath::Clamp(Hs.Roof, 0, 9);
		// ---- what kind of house it is
		const bool bWood = Fam == 2, bShed = Fam == 3, bGarage = Fam == 4, bBig = Fam == 5;
		const float Plinth = bShed ? 0.12f : bGarage ? 0.15f : bWood ? 0.36f : bBig ? 0.6f : 0.48f;
		const float Pitch = bShed ? 16.f : bGarage ? 20.f : bWood ? 37.f : bBig ? 27.f : Fam == 1 ? 32.f : 30.f;
		const float PanelHp = bShed ? 140.f : bGarage ? 240.f : bWood ? 200.f : bBig ? 380.f : Fam == 1 ? 320.f : 260.f;
		UMaterialInterface* Wm = MWall[Wi];
		UMaterialInterface* Rm = MRoof[Ri];
		UMaterialInterface* Trim = bWood ? MTrim[Seed % 4] : (Fam == 1 && Seed % 3 == 0) ? MTrim[3] : MTrimWhite;
		UMaterialInterface* Shut = MTrim[(Seed / 4 + 1) % 4];
		UMaterialInterface* DoorM = MI(bWood || bShed ? TEXT("MI_AL_DoorWood") : bGarage ? TEXT("MI_AL_DoorGate") : TEXT("MI_AL_Door"));
		UStaticMesh* WinMesh = bWood ? WallWinB : (bBig || (Fam == 1 && Seed % 2 == 0)) ? WallWinC : WallWinA;
		UStaticMesh* DoorMesh = bGarage ? WallGate : (bWood || bShed) ? WallDoorB : WallDoorA;
		const bool bMetalRoof = Ri != 5 && Ri != 8;
		const TCHAR* Hint = WallHints[Wi];
		const float T = 0.3f, Hp = Hs.WallH - Plinth;

		const int32 Hi = bLive ? Houses.AddDefaulted() : INDEX_NONE;
		if (bLive)
		{
			Houses[Hi].Center = VAt(C, Z0 + Hs.WallH * 0.5f);
			Houses[Hi].RoofMax = 0.f;
			FArenaBlock Fp; Fp.C = FVector2D(C.Y * RD_M, C.X * RD_M); Fp.Half = FVector2D(W, L) * RD_M * 0.5f; Fp.Yaw = FMath::DegreesToRadians(-Ang);
			Footprints.Add(Fp);
		}
		else if (bBlock) Blocker(VAt(C, Z0 + Hs.WallH * 0.5f), FVector(W, L, Hs.WallH + 1.f), -Ang);
		// the plinth reaches well into the ground, so the house never floats where its levelled pad meets a slope;
		// the floor inside shows through the windows and once a wall is down
		Put(bLive, Cube, VAt(C, Z0 + Plinth * 0.5f - 0.6f), YawY(Ang), FVector(W + 0.14f, L + 0.14f, Plinth + 1.2f), { { TEXT(""), MPlinth } }, false, TEXT("concrete plinth"));
		if (bLive) Live(Cube, VAt(C, Z0 + Plinth + 0.02f), YawY(Ang), FVector(W - 0.5f, L - 0.5f, 0.06f), { { TEXT(""), MFloor } }, false, TEXT("wood floor"), false);

		// ---- the door looks to the nearest road: a garage's gate from a gable end, a house's door from a long side
		int32 DoorSide = 1;
		{
			float Best = 1e9f;
			for (int32 Side = 0; Side < 4; ++Side)
			{
				const bool bLong = Side < 2;
				const float Sg = (Side % 2 == 0) ? -1.f : 1.f;
				const FVector2D Probe = C + (bLong ? Ac * Sg * (W * 0.5f + 5.f) : Ax * Sg * (L * 0.5f + 5.f));
				const float D = RoadDist(Probe) + (bLong == bGarage ? 8.f : 0.f) + (InBuilding(Probe, 1.f) ? 30.f : 0.f);
				if (D < Best) { Best = D; DoorSide = Side; }
			}
		}
		// ---- walls: panels about 3 m wide, each with its window or door built into the mesh
		for (int32 Side = 0; Side < 4; ++Side)
		{
			const bool bLong = Side < 2;
			const float Len = bLong ? L : W - T * 2.f;
			const float Sg = (Side % 2 == 0) ? -1.f : 1.f;
			const FVector2D Out = bLong ? Ac * Sg : Ax * Sg, Along = bLong ? Ax : Ac;
			const FVector2D Mid = C + Out * ((bLong ? W : L) * 0.5f - T * 0.5f);
			const float OutDeg = AngleOf(Out);
			const int32 N = FMath::Max(1, FMath::RoundToInt(Len / 3.f));
			const float Pw = Len / N;
			for (int32 i = 0; i < N; ++i)
			{
				const FVector2D P = Mid + Along * (-Len * 0.5f + Pw * (i + 0.5f));
				const bool bDoor = Side == DoorSide && i == N / 2;
				bool bWin = !bDoor && Pw > 1.9f && (bLong ? (N <= 2 || i % 2 == (N % 2 == 0 ? 0 : 1)) : (N == 1 || i == N / 2));
				if (bShed) bWin = !bDoor && Side == (DoorSide ^ 1) && i == 0;
				if (bGarage) bWin = !bDoor && bLong && i == N / 2 && Side == 0;
				UStaticMesh* Mesh = bDoor ? DoorMesh : bWin ? WinMesh : WallPlain;
				const FSlots Sl = { { TEXT("wall"), Wm }, { TEXT("inner"), MInner }, { TEXT("trim"), Trim }, { TEXT("glass"), MGlass }, { TEXT("shutter"), Shut }, { TEXT("door"), DoorM }, { TEXT("metal"), MMetal } };
				const FVector Loc = VAt(P, Z0 + Plinth + Hp * 0.5f);
				const FVector Size(T, Pw + 0.02f, Hp);
				if (!bLive) { Static(Mesh, Loc, YawX(OutDeg), Size, Sl); continue; }
				UStaticMeshComponent* Wp = Live(Mesh, Loc, YawX(OutDeg), Size, Sl, true, Hint);
				if (!Wp) continue;
				FArenaBlock Bk; Bk.C = FVector2D(Loc.X, Loc.Y); Bk.Half = FVector2D(Size.X, Size.Y) * RD_M * 0.5f; Bk.Yaw = FMath::DegreesToRadians(90.f - OutDeg);
				const int32 BlockIdx = Blocks.Add(Bk);
				TArray<UStaticMeshComponent*> Tops;
				if (bDoor && !bGarage)
				{
					// the porch: steps up to the plinth and, on a dwelling, a little pitched canopy on brackets (it goes with the wall)
					const FVector2D Face = P + Out * (T * 0.5f);
					Live(Steps, VAt(Face + Out * 0.5f, Z0 + Plinth * 0.5f), YawX(OutDeg), FVector(1.f, 1.6f, FMath::Max(Plinth, 0.14f)), { { TEXT("concrete"), MConcrete } }, false, TEXT("concrete"));
					if (!bShed) Tops.Add(Live(PorchCanopy, VAt(Face + Out * 0.55f, Z0 + Plinth + Hp * 0.86f + 0.3f), YawX(OutDeg), FVector(1.1f, 1.9f, 0.6f),
						{ { TEXT("roof"), Rm }, { TEXT("fascia"), MSoffit }, { TEXT("wood"), bWood ? Trim : MTrimWood } }, false, TEXT("wood")));
				}
				const int32 Bi = Breakable(Wp, PanelHp, Tops);
				if (Bi != INDEX_NONE)
				{
					FArenaBreakable& B = Breakables[Bi];
					B.bFull = true; B.House = Hi;
					B.Broken = WallBroken[(i + Side) % 2];
					B.BlockIdx = BlockIdx; B.BlockC = Bk.C;
					Houses[Hi].Walls.Add(Bi);
				}
			}
		}
		// ---- the roof: the ceiling under it falls with it, so the sky never shows through a window
		if (bLive) if (UStaticMeshComponent* Ceil = Live(Cube, VAt(C, Z0 + Hs.WallH - 0.05f), YawY(Ang), FVector(W - 0.62f, L - 0.62f, 0.1f), { { TEXT(""), MInner } }, false, TEXT("wood"), false)) Houses[Hi].Roof.Add(Ceil);
		UMaterialInterface* Gm = bWood ? (Seed % 2 ? MPlanksOld : Wm) : (Fam == 1 && Seed % 2) ? MPlanksBrown : Wm;
		const TCHAR* GableHint = (bWood || (Fam == 1 && Seed % 2)) ? TEXT("wood boards") : Hint;
		GableRoof(Hi, bLive, C, Z0, Ang, L, W, Hs.WallH, Pitch, Rm, Gm, Trim, bMetalRoof, !bShed && !bGarage, bShed || bGarage ? 0 : bBig ? 2 : 1, GableHint, Seed);
		// the big house: a second roof across the middle, its gables over the long walls
		if (bBig) GableRoof(Hi, bLive, C, Z0, Ang + 90.f, W + 0.5f, L * 0.56f, Hs.WallH, Pitch, Rm, Gm, Trim, bMetalRoof, true, 0, GableHint, Seed + 1);
		return Hi;
	};
	for (const FAlHouse& Hs : GAlHouses)
	{
		const FVector2D C(Hs.X, Hs.Z);
		const float HalfL = FMath::Max(Hs.L, Hs.W) * 0.5f, HalfW = FMath::Min(Hs.L, Hs.W) * 0.5f, Reach = FMath::Sqrt(HalfL * HalfL + HalfW * HalfW);
		if (InBaseYard(C, Hs.Deg, Hs.L * 0.5f, Hs.W * 0.5f)) { UE_LOG(LogTemp, Display, TEXT("Village: %s stands in a base yard and is left out"), Hs.Name); continue; }
		const bool bLive = C.Size() + Reach < R - 1.5f, bBlock = !bLive && C.Size() - Reach < R + 1.f;
		House(Hs, bLive, bBlock);
		// lilac and currant bushes about the yard, a rowan or an apple by an old house
		for (int32 b = 0; b < 2; ++b)
		{
			const FVector2D Bp = C + Dir(Hs.Deg + 55.f + b * 160.f + Hash01(C, 40 + b) * 30.f) * (HalfL + 2.6f + Hash01(C, 44 + b) * 2.f);
			if (!Clear(Bp, 2.f) || InBuilding(Bp, 1.6f) || RoadDist(Bp) < 1.5f || FMath::Abs(Bp.Size() - R - 1.2f) < 2.f) continue;
			Plant(Bp, 5, 0.85f + Hash01(Bp, 3) * 0.5f, false, Bp.Size() > R + 30.f);
		}
	}

	// ================================================================== the church of the Nativity of Christ
	// Its own frame (Tools/Alesino/make_church.py, cm): +X toward the altar, the entrance and its steps at -X toward
	// the street, +Y the side with the small porch (the right hand looking to the altar). The body's walls are panels
	// that break like a house's; the vaulted roof, the drum and its dome, the corner domes and the apse fall together
	// when the roof gives way. The steps and the iron canopy stand on their own.
	{
		const float XW = -650.f, XE = 450.f, HY = 460.f, PLINTH = 90.f, WALL = 540.f, XC = -100.f, RB = 320.f, CT = 50.f;
		const FVector2D Cm(GAlChurchX, GAlChurchZ), O = Cm - Dir(GAlChurchDeg) * 0.5f;
		const float Z0 = Gnd(Cm);
		const FWeatherScope Context(Weather, Z0 * RD_M, Z0 * RD_M + WALL, Hash01(Cm, 3));
		const FRotator Rot = YawX(GAlChurchDeg);
		const FVector Org = VAt(O, Z0);
		auto CAt = [&](float Lx, float Ly, float Lz) { return Org + Rot.RotateVector(FVector(Lx, Ly, Lz)); };
		const int32 Hi = Houses.AddDefaulted();
		Houses[Hi].Center = CAt(XC, 0.f, 380.f);
		{
			FArenaBlock Fp; const FVector Mid = CAt((XW + XE) * 0.5f, 0.f, 0.f);
			Fp.C = FVector2D(Mid.X, Mid.Y); Fp.Half = FVector2D((XE - XW) * 0.5f, HY); Fp.Yaw = FMath::DegreesToRadians(Rot.Yaw);
			Footprints.Add(Fp);
		}
		UMaterialInterface* Brick = MI(TEXT("MI_AL_ChurchBrick"));
		UMaterialInterface* White = MI(TEXT("MI_AL_ChurchWhite"));
		UMaterialInterface* Stone = MI(TEXT("MI_AL_ChurchStone"));
		UMaterialInterface* CInner = MI(TEXT("MI_AL_ChurchInner"));
		UMaterialInterface* CGlass = MI(TEXT("MI_AL_ChurchGlass"));
		UMaterialInterface* CDoor = MI(TEXT("MI_AL_ChurchDoor"));
		// the stone plinth (the floor is 0.9 m above the ground) and the floor
		Live(Cube, CAt((XW + XE) * 0.5f, 0.f, PLINTH * 0.5f - 60.f), Rot, FVector((XE - XW) / 100.f, HY * 2.f / 100.f, (PLINTH + 120.f) / 100.f), { { TEXT(""), Stone } }, true, TEXT("concrete stone"));
		Live(Cube, CAt((XW + XE) * 0.5f, 0.f, PLINTH + 2.f), Rot, FVector((XE - XW - 110.f) / 100.f, (HY * 2.f - 110.f) / 100.f, 0.05f), { { TEXT(""), Stone } }, false, TEXT("concrete stone"), false);
		// the walls. Facing = the panel's outward direction in the church's frame (deg: 0 = +X, 90 = +Y)
		const float Hp = WALL - PLINTH;
		int32 PanelNo = 0;
		const FSlots ChurchSl = { { TEXT("wall"), Brick }, { TEXT("inner"), CInner }, { TEXT("trim"), White }, { TEXT("glass"), CGlass }, { TEXT("door"), CDoor }, { TEXT("metal"), MIron } };
		auto Panel = [&](UStaticMesh* Mesh, float Lx, float Ly, float Facing, float Width, float Zc = -1.f, float Hh = -1.f) -> int32
		{
			if (Hh < 0.f) { Hh = Hp; Zc = PLINTH + Hp * 0.5f; }
			const FVector Loc = CAt(Lx, Ly, Zc);
			const FRotator Pr(0.f, Rot.Yaw + Facing, 0.f);
			const FVector Size(CT / 100.f, Width / 100.f + 0.01f, Hh / 100.f);
			UStaticMeshComponent* Wp = Live(Mesh, Loc, Pr, Size, ChurchSl, true, TEXT("brick"));
			if (!Wp) return INDEX_NONE;
			FArenaBlock Bk; Bk.C = FVector2D(Loc.X, Loc.Y); Bk.Half = FVector2D(Size.X, Size.Y) * RD_M * 0.5f; Bk.Yaw = FMath::DegreesToRadians(Pr.Yaw);
			const int32 BlockIdx = Blocks.Add(Bk);
			const int32 Bi = Breakable(Wp, 650.f);
			if (Bi == INDEX_NONE) return INDEX_NONE;
			FArenaBreakable& B = Breakables[Bi];
			B.bFull = true; B.House = Hi; B.Broken = WallBroken[PanelNo++ % 2]; B.BlockIdx = BlockIdx; B.BlockC = Bk.C;
			Houses[Hi].Walls.Add(Bi);
			return Bi;
		};
		UStaticMesh* CWall = SM(TEXT("U_ChurchWall"));
		UStaticMesh* CWin = SM(TEXT("U_ChurchWindow"));
		UStaticMesh* CDoorMesh = SM(TEXT("U_ChurchDoor"));
		const float Wl = (XE - XW) / 4.f;
		for (int32 i = 0; i < 4; ++i)
			for (float Sy : { -1.f, 1.f })
			{
				const float Lx = XW + Wl * (i + 0.5f), Ly = Sy * (HY - CT * 0.5f);
				if (i == 3 && Sy > 0.f)
				{
					// the side door under its little porch: a plain door below; the brick above it goes with it
					const int32 Bi = Panel(WallDoorB, Lx, Ly, 90.f, Wl, PLINTH + 127.f, 254.f);
					UStaticMeshComponent* Over = Live(CWall, CAt(Lx, Ly, PLINTH + 254.f + (Hp - 254.f) * 0.5f), FRotator(0.f, Rot.Yaw + 90.f, 0.f), FVector(CT / 100.f, Wl / 100.f + 0.01f, (Hp - 254.f) / 100.f), ChurchSl, true, TEXT("brick"));
					if (Bi != INDEX_NONE && Over) Breakables[Bi].Tops.Add(Over);
				}
				else Panel(i % 2 == 0 ? CWin : CWall, Lx, Ly, 90.f * Sy, Wl);
			}
		const float Ww = (2.f * HY - 2.f * CT) / 3.f;
		for (int32 i = 0; i < 3; ++i)
		{
			Panel(i == 1 ? CDoorMesh : CWall, XW + CT * 0.5f, -HY + CT + Ww * (i + 0.5f), 180.f, Ww);
			Panel(CWall, XE - CT * 0.5f, -HY + CT + Ww * (i + 0.5f), 0.f, Ww);
		}
		// what stands on the walls and falls with the roof
		auto Top = [&](const TCHAR* Mesh, const FVector& Loc, bool bMetal)
		{
			UStaticMeshComponent* Pc = Live(SM(Mesh), Loc, Rot, FVector::OneVector, {}, true, bMetal ? TEXT("metal roof") : TEXT("brick"));
			if (!Pc) return;
			Pc->ComponentTags.Add(TEXT("Roof")); Pc->ComponentTags.Add(TEXT("RoofSolid")); Pc->ComponentTags.Add(TEXT("RealSize"));
			if (bMetal) Pc->ComponentTags.Add(TEXT("Metal"));
			Houses[Hi].Roof.Add(Pc);
		};
		Top(TEXT("ChurchRoof"), CAt(0.f, 0.f, 0.f), true);
		Top(TEXT("ChurchDrum"), CAt(0.f, 0.f, 0.f), true);
		for (float Sx : { -1.f, 1.f })
			for (float Sy : { -1.f, 1.f }) Top(TEXT("ChurchDomeSmall"), CAt(XC + Sx * (RB + 96.f), Sy * (HY - 86.f), WALL + 60.f), true);
		Top(TEXT("ChurchApse"), CAt(XE, 0.f, 0.f), false);
		Houses[Hi].RoofMax = Houses[Hi].RoofHp = 1100.f;
		// the west steps with their cheek walls, pots and the wrought-iron canopy; the side porch
		Live(SM(TEXT("ChurchPorch")), CAt(XW, 0.f, 0.f), Rot, FVector::OneVector, {}, true, TEXT("concrete stone"));
		Live(SM(TEXT("ChurchSidePorch")), CAt(250.f, HY, 0.f), Rot, FVector::OneVector, {}, true, TEXT("concrete stone"));
		// the AI steers round the steps and the apse too
		auto Know = [&](float Lx, float Ly, float HalfX, float HalfY)
		{
			FArenaBlock Bk; const FVector Loc = CAt(Lx, Ly, 0.f);
			Bk.C = FVector2D(Loc.X, Loc.Y); Bk.Half = FVector2D(HalfX, HalfY); Bk.Yaw = FMath::DegreesToRadians(Rot.Yaw);
			Blocks.Add(Bk);
		};
		Know(XW - 155.f, 0.f, 155.f, 250.f);
		Know(XE + 150.f, 0.f, 150.f, 300.f);
		Know(250.f, HY + 100.f, 95.f, 100.f);
	}

	// ================================================================== greenhouses
	// Polycarbonate tunnels on steel hoops, four metres to a bay; each bay shatters under fire and is crushed by a
	// robot walking into it. The end walls carry the door and a vent flap and go with their bay.
	{
		UStaticMesh* Bay = SM(TEXT("U_GreenhouseBay"));
		UStaticMesh* End = SM(TEXT("U_GreenhouseEnd"));
		UMaterialInterface* Poly = MI(TEXT("M_AL_Poly"));
		const FSlots Sl = { { TEXT("poly"), Poly }, { TEXT("metal"), MPost }, { TEXT("wood"), MPlanksOld } };
		for (const FAlRect& T : GAlTubes)
		{
			const FVector2D C(T.X, T.Z);
			if (!Clear(C, T.L * 0.5f) || C.Size() + T.L * 0.5f > R - 1.5f) continue;
			const float W = FMath::Clamp(T.W, 4.f, 8.5f), Hh = FMath::Clamp(W * 0.5f, 2.3f, 3.4f);
			const int32 N = FMath::Max(1, FMath::RoundToInt(T.L / 4.f));
			const float Bl = T.L / N;
			const FVector2D Ax = Dir(T.Deg);
			// the beds inside: dug soil either side of a trodden path
			for (float Sg : { -1.f, 1.f }) S->RoadPatch(C + Dir(T.Deg + 90.f) * (Sg * W * 0.27f), T.Deg, T.L - 0.8f, W * 0.34f, 0.03f, MBed, false, 0.15f, 0.9f, 0.25f);
			for (int32 i = 0; i < N; ++i)
			{
				const FVector2D P = C + Ax * (-T.L * 0.5f + Bl * (i + 0.5f));
				UStaticMeshComponent* G = Live(Bay, VAt(P, Gnd(P) + Hh * 0.5f), YawY(T.Deg), FVector(W, Bl + 0.02f, Hh), Sl, true, TEXT("glass poly"));
				const int32 Bi = Soft(G, 60.f);
				if (Bi == INDEX_NONE) continue;
				Breakables[Bi].Chunk = Cube; Breakables[Bi].ChunkScale = FVector(0.3f, 1.f, 0.03f);
				for (float Sg : { -1.f, 1.f })
				{
					if ((Sg < 0.f && i != 0) || (Sg > 0.f && i != N - 1)) continue;
					const FVector2D Pe = P + Ax * (Sg * (Bl * 0.5f - 0.03f));
					if (UStaticMeshComponent* E = Live(End, VAt(Pe, Gnd(P) + Hh * 0.5f), YawX(T.Deg + (Sg > 0.f ? 0.f : 180.f)), FVector(0.08f, W, Hh), Sl, false, TEXT("glass poly")))
						Breakables[Bi].Tops.Add(E);
				}
			}
		}
	}

	// ================================================================== fences
	// In sections of about 3 m. Shots knock them down and robots walk straight through them (flattening them): they
	// are cover from sight, not walls. Kind: 0 wooden pickets, 1 profiled steel sheet, 2 welded mesh, 3 a pole fence.
	{
		UStaticMesh* Picket = SM(TEXT("U_FencePicket"));
		UStaticMesh* Rail = SM(TEXT("U_FenceRail"));
		UMaterialInterface* MPicket = MI(TEXT("MI_AL_PlanksFence"));
		UMaterialInterface* MSheet = MI(TEXT("MI_AL_SheetFence"));
		UMaterialInterface* MMesh = MI(TEXT("M_AL_Mesh"));
		UMaterialInterface* MWoodPost = MI(TEXT("MI_AL_WoodPost"));
		for (const FAlFence& F : GAlFences)
			for (int32 i = 0; i + 1 < F.P.Num(); ++i)
			{
				const FVector2D A0 = F.P[i], D = F.P[i + 1] - A0;
				const float Len = D.Size(), Ang = AngleOf(D);
				const int32 N = FMath::Max(1, FMath::RoundToInt(Len / 3.f));
				const float Sl = Len / N;
				// the good side faces the nearer road
				const FVector2D Nrm = Dir(Ang + 90.f), MidP = A0 + D * 0.5f;
				const bool bFlip = RoadDist(MidP + Nrm * 3.f) > RoadDist(MidP - Nrm * 3.f);
				for (int32 k = 0; k < N; ++k)
				{
					const FVector2D P = A0 + D * ((k + 0.5f) / N), Pp = A0 + D * (float(k) / N);
					if (!Clear(P, 1.f) || P.Size() > R - 1.5f || InBuilding(P, 0.4f)) continue;
					if (RoadDist(P) < 0.4f) continue; // gateways where a road or a path goes through
					if (k % 9 == 4 && F.Kind != 1) continue; // and a gap in a long run now and then
					const float G = Gnd(P);
					UStaticMeshComponent* Sc = nullptr;
					float Hp = 70.f;
					if (F.Kind == 0)
						Sc = Live(Picket, VAt(P, G + 0.66f), YawY(Ang + (bFlip ? 180.f : 0.f)), FVector(0.08f, Sl, 1.3f), { { TEXT("wood"), MPicket } }, true, TEXT("wood fence"));
					else if (F.Kind == 3)
						Sc = Live(Rail, VAt(P, G + 0.62f), YawY(Ang), FVector(0.12f, Sl, 1.25f), { { TEXT("wood"), MWoodPost } }, true, TEXT("wood fence")), Hp = 45.f;
					else
					{
						const bool bSheet = F.Kind == 1;
						const float H = bSheet ? 1.9f : 1.6f;
						Sc = Live(Cube, VAt(P, G + H * 0.5f + 0.04f), YawY(Ang), FVector(bSheet ? 0.035f : 0.02f, Sl - 0.04f, H), { { TEXT(""), bSheet ? MSheet : MMesh } }, true, bSheet ? TEXT("metal sheet") : TEXT("metal mesh"));
						Hp = bSheet ? 110.f : 50.f;
						Inst(TEXT("al_fpost"), Cube, MPost, VAt(Pp, Gnd(Pp) + H * 0.5f + 0.05f), YawY(Ang), FVector(0.06f, 0.06f, H + 0.14f), false);
						if (bSheet && Sc) Sc->ComponentTags.Add(TEXT("Metal"));
					}
					Soft(Sc, Hp);
				}
			}
	}

	// ================================================================== parked cars and the power line
	// Neither is in Blocks or collides with a pawn or the camera (RobotArenaProps.cpp): a robot drives straight over
	// a car, which crumples, and through a pole, which goes over and drops its wires.
	{
		static const TCHAR* CarNames[] = { TEXT("CarSaloon"), TEXT("CarHatch"), TEXT("CarVan"), TEXT("CarPickup") };
		for (const FAlCar& Cr : GAlCars)
		{
			const FVector2D P(Cr.X, Cr.Z);
			const int32 K = FMath::Clamp(Cr.Kind, 0, 3);
			if (P.Size() > R + 4.f)
			{
				// beyond the boundary it is scenery, like the houses out there: nothing reaches it
				if (!InBuilding(P, 1.f))
					Static(SM(CarNames[K]), VAt(P, Gnd(P) + 0.01f), YawX(Cr.Deg), FVector::OneVector, { { TEXT("paint"), MPaint[FMath::Abs(Cr.Color) % 7] }, { TEXT("glass"), MI(TEXT("MI_AL_CarGlass")) },
						{ TEXT("tyre"), MI(TEXT("MI_AL_Tyre")) }, { TEXT("hub"), MI(TEXT("MI_AL_Hub")) }, { TEXT("plastic"), MI(TEXT("MI_AL_Plastic")) }, { TEXT("lamp"), MI(TEXT("MI_AL_HeadLamp")) },
						{ TEXT("tail"), MI(TEXT("MI_AL_TailLamp")) }, { TEXT("dark"), MI(TEXT("MI_AL_Dark")) }, { TEXT("plate"), MI(TEXT("MI_AL_Plate")) } });
				continue;
			}
			if (!Clear(P, 3.f) || P.Size() > R - 4.f || InBuilding(P, 1.f)) continue;
			AddCar(SM(CarNames[K]), SM(*FString::Printf(TEXT("%sCrushed"), CarNames[K])), VAt(P, Gnd(P) + 0.01f), YawX(Cr.Deg), MPaint[FMath::Abs(Cr.Color) % 7]);
		}
		UStaticMesh* PoleMesh = SM(TEXT("PoleLine"));
		UStaticMesh* PoleLamp = SM(TEXT("PoleLamp"));
		UStaticMesh* PoleStrut = SM(TEXT("PoleStrut"));
		for (const FAlPoleLine& Ln : GAlPoles)
		{
			// poles every Spacing metres along the line
			TArray<FVector2D> Pts; TArray<float> Angs;
			float Carry = Ln.Spacing * 0.5f;
			for (int32 i = 0; i + 1 < Ln.P.Num(); ++i)
			{
				const FVector2D A0 = Ln.P[i], B0 = Ln.P[i + 1];
				const float L = FVector2D::Distance(A0, B0);
				for (float T = Carry; T < L; T += Ln.Spacing) { Pts.Add(FMath::Lerp(A0, B0, T / L)); Angs.Add(AngleOf(B0 - A0)); }
				Carry = FMath::Fmod(Carry - L, Ln.Spacing); if (Carry < 0.f) Carry += Ln.Spacing;
			}
			if (!Pts.Num()) continue;
			// a pole stands on the verge, not on the carriageway (the line was traced along the road's edge in the
			// picture, a metre or two either way): step it off to the nearer side
			for (int32 i = 0; i < Pts.Num(); ++i)
			{
				if (RoadDist(Pts[i]) >= 1.3f) continue;
				const FVector2D Nrm = Dir(Angs[i] + 90.f), P0 = Pts[i];
				const float Side = RoadDist(P0 + Nrm * 0.5f) >= RoadDist(P0 - Nrm * 0.5f) ? 1.f : -1.f;
				bool bFound = false;
				for (float Sg : { Side, -Side })
				{
					for (float D = 0.5f; D <= 9.f && !bFound; D += 0.5f)
					{
						const FVector2D Q = P0 + Nrm * (Sg * D);
						if (RoadDist(Q) >= 1.3f && !InBuilding(Q, 1.5f)) { Pts[i] = Q; bFound = true; }
					}
					if (bFound) break;
				}
			}
			// and none right in front of the church's steps: one that falls there is moved along its line
			{
				const FVector2D Front = FVector2D(GAlChurchX, GAlChurchZ) - Dir(GAlChurchDeg) * 14.f;
				for (int32 i = 0; i < Pts.Num(); ++i)
				{
					if (!InRect(Pts[i], Front, GAlChurchDeg, 8.f, 10.f)) continue;
					const FVector2D Along = Dir(Angs[i]), P0 = Pts[i];
					for (float K = 1.f; K <= 16.f; K += 1.f)
					{
						if (!InRect(P0 + Along * K, Front, GAlChurchDeg, 8.f, 10.f)) { Pts[i] = P0 + Along * (K + 1.f); break; }
						if (!InRect(P0 - Along * K, Front, GAlChurchDeg, 8.f, 10.f)) { Pts[i] = P0 - Along * (K + 1.f); break; }
					}
				}
			}
			// the lamps' arms (the poles' own +Y) reach toward the road the line follows: one side for the whole line,
			// or the wires would cross from pole to pole
			int32 Votes = 0;
			for (int32 i = 0; i < Pts.Num(); ++i) Votes += RoadDist(Pts[i] + Dir(Angs[i] - 90.f) * 3.f) < RoadDist(Pts[i] - Dir(Angs[i] - 90.f) * 3.f) ? 1 : -1;
			const float Turn = Votes >= 0 ? 0.f : 180.f;
			int32 Prev = INDEX_NONE, Kept = 0;
			FVector2D PrevP = FVector2D::ZeroVector;
			for (int32 i = 0; i < Pts.Num(); ++i)
			{
				const FVector2D P = Pts[i];
				const bool bOk = Clear(P, 2.f) && !InBuilding(P, 1.5f) && RoadDist(P) > 0.5f && P.Size() < R + 150.f && FMath::Abs(P.Size() - R - 1.2f) > 1.5f;
				if (!bOk) { Prev = INDEX_NONE; continue; }
				const bool bEnd = i == 0 || i == Pts.Num() - 1;
				const bool bLamp = Ln.Lamps > 0 && !bEnd && (Kept % Ln.Lamps) == 0;
				// old poles lean a little
				const FRotator Rot = YawX(Angs[i] + Turn) + FRotator((Hash01(P, 5) - 0.5f) * 2.4f, 0.f, (Hash01(P, 6) - 0.5f) * 2.4f);
				const int32 Pi = AddPole(bEnd ? PoleStrut : bLamp ? PoleLamp : PoleMesh, VAt(P, Gnd(P) - 0.05f), Rot);
				++Kept;
				if (Pi != INDEX_NONE && Prev != INDEX_NONE && FVector2D::Distance(P, PrevP) < Ln.Spacing * 1.7f) AddSpan(Prev, Pi);
				Prev = Pi; PrevP = P;
			}
		}
	}

	// ================================================================== the yards, each for what it is used
	{
		UStaticMesh* Woodpile = SM(TEXT("Woodpile"));
		UStaticMesh* Well = SM(TEXT("Well"));
		UStaticMesh* Bench = SM(TEXT("Bench"));
		UStaticMesh* Bale = SM(TEXT("HayBale"));
		const FSlots PileSl = { { TEXT("bark"), MI(TEXT("MI_AL_BarkBrown")) }, { TEXT("endgrain"), MI(TEXT("MI_AL_EndGrain")) } };
		const FSlots BaleSl = { { TEXT("hay"), MI(TEXT("MI_AL_Hay")) } };
		auto Free = [&](const FVector2D& P, float Rad) { return Clear(P, Rad) && !InBuilding(P, Rad * 0.5f) && RoadDist(P) > Rad * 0.6f && P.Size() < R - Rad - 1.5f; };
		int32 Wells = 0;
		for (const FAlHouse& Hs : GAlHouses)
		{
			const FVector2D C(Hs.X, Hs.Z);
			const float HalfL = FMath::Max(Hs.L, Hs.W) * 0.5f, HalfW = FMath::Min(Hs.L, Hs.W) * 0.5f, Ang = Hs.L >= Hs.W ? Hs.Deg : Hs.Deg + 90.f;
			if (C.Size() + HalfL > R - 2.f) continue;
			const int32 Seed = int32(Hash01(C, 3) * 9973.f);
			const FVector2D Ax = Dir(Ang), Ac = Dir(Ang + 90.f);
			if (Hs.Family == 2 || Hs.Family == 3)
			{
				// firewood stacked along an end wall: shots scatter it, a robot walks through it
				const float Sg = Seed % 2 ? 1.f : -1.f;
				const FVector2D P = C + Ax * (Sg * (HalfL + 0.45f)) + Ac * ((Hash01(C, 51) - 0.5f) * HalfW);
				if (Free(P, 1.6f))
					Soft(Live(Woodpile, VAt(P, Gnd(P)), YawY(Ang + 90.f), FVector::OneVector, PileSl, true, TEXT("wood logs")), 90.f, FVector2D(26.f, 152.f));
			}
			if (Hs.Family == 2)
			{
				// a bench under the windows, and a well in two of the old yards
				const FVector2D P = C + Ac * (HalfW + 0.7f) + Ax * (HalfL * 0.45f);
				if (Free(P, 1.f)) Live(Bench, VAt(P, Gnd(P)), YawY(Ang + 90.f), FVector::OneVector, { { TEXT("wood"), MPlanksBrown }, { TEXT("metal"), MIron } }, false, TEXT("wood"));
				const FVector2D Wp = C - Ac * (HalfW + 5.f) + Ax * (HalfL * 0.3f);
				if (Wells < 2 && Free(Wp, 2.5f))
				{
					++Wells;
					Live(Well, VAt(Wp, Gnd(Wp)), YawY(Ang + 20.f), FVector::OneVector, { { TEXT("wood"), MPlanksOld }, { TEXT("roof"), MRoof[5] }, { TEXT("metal"), MIron } }, true, TEXT("wood logs"));
					FArenaBlock Bk; Bk.C = FVector2D(Wp.Y * RD_M, Wp.X * RD_M); Bk.Half = FVector2D(70.f, 70.f); Bk.Yaw = FMath::DegreesToRadians(-(Ang + 20.f));
					Blocks.Add(Bk);
				}
			}
			if (Hs.Family == 3 || Hs.Family == 5)
			{
				// straw bales by the sheds and behind the big house
				for (int32 b = 0; b < 3; ++b)
				{
					const FVector2D P = C - Ax * (HalfL + 2.f + b * 1.5f) + Ac * ((Hash01(C, 60 + b) - 0.5f) * HalfW * 1.6f);
					if (Free(P, 1.4f)) Soft(Live(Bale, VAt(P, Gnd(P)), YawY(Ang + Hash01(P, 2) * 180.f), FVector::OneVector, BaleSl, true, TEXT("hay")), 80.f, FVector2D(62.f, 60.f));
				}
			}
			if (Hs.Family == 4)
			{
				// a garage's apron of gravel in front of its gate
				const FVector2D P = C + Ax * (RoadDist(C + Ax * (HalfL + 5.f)) < RoadDist(C - Ax * (HalfL + 5.f)) ? 1.f : -1.f) * (HalfL + 2.6f);
				S->RoadPatch(P, Ang, 6.f, HalfW * 2.f, 0.02f, MGravel, false, 1.4f, 0.8f, 0.35f);
			}
		}
	}

	// ================================================================== the boundary
	// The fight ends at a fence line all round: pickets by the yards, a pole fence along the fields with a hedge
	// growing through it, striped barriers where a street or a lane runs on out of the field (the ring wall itself
	// is not drawn; it stands exactly in this line).
	{
		UStaticMesh* Picket = SM(TEXT("U_FencePicket"));
		UStaticMesh* Rail = SM(TEXT("U_FenceRail"));
		UStaticMesh* Barrier = SM(TEXT("RoadBarrier"));
		const FSlots PicketSl = { { TEXT("wood"), MI(TEXT("MI_AL_PlanksFence")) } }, RailSl = { { TEXT("wood"), MI(TEXT("MI_AL_WoodPost")) } };
		const FSlots BarSl = { { TEXT("paint"), MI(TEXT("MI_AL_BarrierRed")) }, { TEXT("trim"), MTrimWhite }, { TEXT("metal"), MPost } };
		const int32 NSeg = 212;
		const float Rr = R + 1.25f, SegL = 2.f * PI * Rr / NSeg;
		for (int32 i = 0; i < NSeg; ++i)
		{
			const float An = (i + 0.5f) / NSeg * 360.f;
			const FVector2D P = Dir(An) * Rr;
			const float G = Gnd(P), Tan = An + 90.f;
			if (InBuilding(P, 0.6f)) continue;
			if (RoadDist(P) < 0.9f)
			{
				Static(Barrier, VAt(P, G), YawY(Tan), FVector(1.f, SegL / 3.2f, 1.f), BarSl, true, 0.f, false);
				continue;
			}
			if (InBuilding(P, 16.f)) Static(Picket, VAt(P, G + 0.7f), YawY(Tan), FVector(0.08f, SegL + 0.02f, 1.4f), PicketSl, true);
			else
			{
				Static(Rail, VAt(P, G + 0.62f), YawY(Tan), FVector(0.12f, SegL + 0.02f, 1.25f), RailSl, true);
				// the hedge: a shrub against every second or third section, just outside the line
				if (Hash01(P, 71) < 0.42f) Plant(Dir(An + Hash01(P, 72) * 0.6f) * (Rr + 0.9f + Hash01(P, 73) * 1.4f), 5, 0.8f + Hash01(P, 74) * 0.7f, false, true);
			}
		}
	}

	// ================================================================== beyond the boundary
	TArray<FVector2D> FarHouses;
	// The village carries on: more houses along the roads' continuations, trees in the yards and along the field
	// edges, woods further off. Nothing here can be reached; it is built from shared instances.
	{
		int32 Extra = 0;
		for (int32 Try = 0; Try < 260 && Extra < 30; ++Try)
		{
			const float An = Rng.FRand() * 360.f, Dd = R + 26.f + Rng.FRand() * 150.f;
			const FVector2D C = Dir(An) * Dd;
			const float RoadD = RoadDist(C);
			if (RoadD < 7.f || RoadD > 34.f || InBuilding(C, 14.f) || VillageInField(C.X, C.Y)) continue;
			FAlHouse Hs;
			Hs.Name = TEXT("far");
			Hs.X = C.X; Hs.Z = C.Y;
			Hs.L = Rng.FRandRange(9.f, 13.5f); Hs.W = Rng.FRandRange(7.5f, 10.5f);
			Hs.Deg = Rng.FRandRange(0.f, 180.f);
			Hs.WallH = Rng.FRandRange(2.7f, 3.1f);
			const float Q = Rng.FRand();
			Hs.Family = Q < 0.45f ? 2 : Q < 0.75f ? 0 : Q < 0.9f ? 1 : 3;
			static const int32 WallsOf[4][3] = { { 0, 0, 4 }, { 1, 2, 5 }, { 3, 7, 8 }, { 6, 3, 3 } };
			Hs.Wall = WallsOf[Hs.Family == 3 ? 3 : Hs.Family][Rng.RandRange(0, 2)];
			Hs.Roof = Hs.Family == 2 ? (Rng.FRand() < 0.6f ? 5 : 8) : Rng.RandRange(0, 9);
			Hs.bInside = false;
			// (it is not in the table, so nothing else knows it stands here: keep it clear of the others by hand)
			bool bFree = true;
			for (const FVector2D& O : FarHouses) if (FVector2D::Distance(O, C) < 26.f) { bFree = false; break; }
			if (!bFree) continue;
			FarHouses.Add(C);
			House(Hs, false, false);
			for (int32 b = 0; b < 3; ++b)
			{
				const FVector2D Tp = C + Dir(Hs.Deg + 40.f + b * 115.f) * (Hs.L * 0.5f + 4.f + Rng.FRand() * 5.f);
				if (RoadDist(Tp) > 2.f && !InBuilding(Tp, 2.f)) Plant(Tp, b == 0 ? 4 : b == 1 ? 0 : 5, Rng.FRandRange(0.9f, 1.25f), false, true);
			}
			++Extra;
		}
		// trees along the roads out of the village and at the field edges
		for (int32 i = 0; i < 110; ++i)
		{
			const float An = Rng.FRand() * 360.f, Dd = R + 5.f + Rng.FRand() * 90.f;
			const FVector2D P = Dir(An) * Dd;
			bool bNear = false;
			for (const FVector2D& O : FarHouses) if (FVector2D::Distance(O, P) < 9.f) { bNear = true; break; }
			if (bNear || RoadDist(P) < 3.f || InBuilding(P, 3.f) || VillageInField(P.X, P.Y)) continue;
			const float Q = Rng.FRand();
			Plant(P, Q < 0.4f ? 0 : Q < 0.6f ? 2 : Q < 0.78f ? 1 : Q < 0.86f ? 3 : 4, Rng.FRandRange(0.95f, 1.3f), false, true);
		}
		// woods further off, in clumps, thinning toward the fields
		for (int32 i = 0; i < 420; ++i)
		{
			const float An = Rng.FRand() * 360.f, Dd = R + 110.f + FMath::Sqrt(Rng.FRand()) * 330.f;
			const FVector2D P = Dir(An) * Dd;
			if (VillageInField(P.X, P.Y) || RoadDist(P) < 5.f) continue;
			if (FMath::Sin(P.X * 0.021f) * FMath::Cos(P.Y * 0.017f) + Hash01(P, 2) * 0.6f < 0.1f) continue;
			const float Q = Rng.FRand();
			Plant(P, Q < 0.55f ? 0 : Q < 0.75f ? 2 : Q < 0.9f ? 1 : 3, Rng.FRandRange(1.f, 1.35f), false, true);
		}
	}

	// ================================================================== grass and fallen leaves
	{
		const FVector2D Loop(GAlLoopX, GAlLoopZ);
		auto Ground = [&](const FVector2D& P) -> int32
		{
			if (Battle::Enabled())
			{
				if (FVector2D::Distance(P, Battle::TowerCenter()) < Battle::TowerPadRadius) return 0;
				for (const Battle::FCoverSpec& C : Battle::CoverSpecs)
					if (InRect(P, C.C, C.Deg, C.L * .5f + .5f, C.W * .5f + .5f)) return 0;
				for (int32 Team = 0; Team < 2; ++Team)
					if (InRect(P, Battle::BaseCourt(Team), 0.f, Battle::BaseHalf().X, Battle::BaseHalf().Y)) return 1;
				for (const Battle::FBeaconSpec& B : Battle::BeaconSpecs)
					if (FVector2D::Distance(P, B.C) < B.R + 1.f) return 1;
			}
			if (InBuilding(P, 0.35f)) return 0;
			if (FMath::Abs(P.Size() - R - 1.2f) < 0.9f) return 1;
			for (const FVector2D& O : FarHouses) if (FVector2D::Distance(O, P) < 8.5f) return 0;
			int32 Kind = 0;
			const float Rd = RoadDist(P, &Kind);
			if (Rd < (Kind == 0 ? 1.3f : 0.3f)) return 1;
			for (const FVector2D& Sp : Map.Shops) if (FVector2D::Distance(P, Sp) < 8.f) return 1;
			if (FMath::Abs(P.X) < 25.f && FMath::Abs(FMath::Abs(P.Y) - (SpawnM + 1.f)) < 6.f) return 1;
			for (const FAlRect& B : GAlBeds) if (InRect(P, FVector2D(B.X, B.Z), B.Deg, B.L * 0.5f, B.W * 0.5f, 0.3f)) return 1;
			return 2;
		};
		S->AutumnScatter(Ground);
	}

	// ---- the wind: one steady breeze and its gusts for the trees, the grass and the leaves in the air
	if (ARobotAutumnWind* Wind = ARobotAutumnWind::Create(this))
	{
		Spawned.Add(Wind);
		// What a piece is swapped for later (a crushed car, a wall's ragged stub, the whole car a new match puts back)
		// is referenced by nothing until then: without a holder the garbage collector takes it before it is needed.
		for (const FArenaBreakable& B : Breakables)
			for (UStaticMesh* M : { B.Broken.Get(), B.Whole.Get(), B.Chunk.Get() }) if (M) Wind->Keep.AddUnique(M);
	}

	// Sector Control shows only its actual beacons. The income-strip edging in other war modes follows the relief.
	const ARobotDuelGameMode* Match = ARobotDuelGameMode::View(this);
	if (bWar && !(Match && Match->IsSectorControl()))
	{
		const FLinearColor Gold = VHex(TEXT("#ffc53d"));
		if (Battle::Enabled())
		{
			auto Edge = [&](const FVector2D& A0, const FVector2D& B0, float Width, float Bright)
			{
				const int32 N = FMath::CeilToInt(FVector2D::Distance(A0, B0) / 2.f);
				for (int32 i = 0; i < N; ++i)
				{
					const FVector2D A1 = FMath::Lerp(A0, B0, float(i) / N), B1 = FMath::Lerp(A0, B0, float(i + 1) / N);
					const FVector A2 = VAt(A1, Gnd(A1) + .1f), B2 = VAt(B1, Gnd(B1) + .1f), D = B2 - A2;
					if (UStaticMeshComponent* Line = GlowShape(Cube, (A2 + B2) * .5f, FVector(Width, D.Size() / RD_M + .015f, .02f), Gold, Bright))
						Line->SetWorldRotation(FQuat::FindBetweenNormals(FVector::RightVector, D.GetSafeNormal()));
				}
			};
			for (float Sg : { 1.f, -1.f })
			{
				Edge(FVector2D(-62.f, Sg * 4.4f), FVector2D(62.f, Sg * 4.4f), .1f, .8f);
				Edge(FVector2D(Sg * 62.f, -4.5f), FVector2D(Sg * 62.f, 4.5f), .16f, 1.1f);
			}
		}
		else for (float Sg : { 1.f, -1.f })
		{
			GlowShape(Cube, VAt(0.f, Sg * 4.4f, Gnd(FVector2D(0.f, Sg * 4.4f)) + .1f), FVector(.1f, 124.f, .02f), Gold, .8f);
			GlowShape(Cube, VAt(Sg * 62.f, 0.f, Gnd(FVector2D(Sg * 62.f, 0.f)) + .11f), FVector(9.f, .16f, .02f), Gold, 1.1f);
		}
	}
}
