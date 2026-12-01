// The sunny city park map for the Salvage war: a main road across the middle (exposed, but it pays the most),
// pavements with trees, lamps, benches and a bus stop, parked cars along the curbs, and on each side a row of
// houses with courtyards behind them (playground, fountain and car park, bins and a sports court), with cover.
// The two halves are point-mirrored through the centre, so both teams get the same map.
//
// Coordinates here are the prototype's ground metres (x across the map, z towards the red base),
// as everywhere else in the map data: Unreal X = z, Unreal Y = x (see ARobotArena::ToUE).
// The data half (shops, zones, crates, barrels) is URobotDuelDataSubsystem::MakeCityMap; the art is ARobotArena::BuildCity.

#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotProjectile.h"
#include "RobotFx.h"
#include "RobotDuelData.h"
#include "RobotEnvironmentArt.h"
#include "Components/StaticMeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Math/RandomStream.h"

namespace
{
	FLinearColor CHex(const TCHAR* H) { return URobotDuelDataSubsystem::HexColor(H); }
	/** prototype ground point (x, z) and height h in metres -> Unreal cm */
	FVector CityAt(float X, float Z, float H) { return FVector(Z * RD_M, X * RD_M, H * RD_M); }

	struct FCityBuilding { float X, Z, Sx, Sz, H; int32 Col; bool bFront; };
	// one half of the map (blue side, z < 0); the other half is the same turned 180 degrees round the centre
	const FCityBuilding GBuildings[] = {
		{ -58.f, -20.f, 28.f, 12.f, 14.f, 0, true },  // front row along the road
		{ -12.f, -20.f, 28.f, 12.f, 18.f, 1, true },
		{  33.f, -20.f, 26.f, 12.f, 11.f, 2, true },
		{ -47.f, -64.f, 34.f, 12.f, 15.f, 3, false }, // back row, the base road runs between them
		{  41.f, -64.f, 30.f, 12.f, 12.f, 4, false },
		{ -81.f, -41.f, 10.f, 22.f, 10.f, 2, false }, // side wings closing the courtyards
		{  69.f, -39.f, 10.f, 18.f,  9.f, 0, false },
	};
	// alley mouths between the front houses: zebra crossings over the road
	const float GCrossings[] = { -35.f, 11.f };
	// parked along the blue curb (x)
	const float GParked[] = { -64.f, -58.5f, -44.f, -24.f, -18.5f, 1.f, 18.f, 28.f, 33.5f, 52.f };
	// advertising columns: full-height cover the AI hides behind
	const FVector2D GColumns[] = { { -46.f, -11.f }, { 22.f, -11.2f }, { -38.f, -42.f }, { 12.f, -38.f }, { 24.f, -36.f } };
	// the earning strips: |x| < HalfX, |z| < HalfZ
	constexpr float GRoadHalf = 8.5f, GRoadLen = 70.f, GWalkHalf = 14.f;
}

FMapDef URobotDuelDataSubsystem::MakeCityMap(const FRobotDuelData& Data)
{
	FMapDef M;
	M.Theme = TEXT("city");
	M.Radius = 105.f;
	M.WallHeight = 3.2f;
	M.SpawnDistance = Data.WarMap.SpawnDistance > 0.f ? Data.WarMap.SpawnDistance : 88.f;
	M.Barrel = Data.WarMap.Barrel;
	// shops on little squares at both ends of the main road
	M.Shops = { FVector2D(-78.f, 0.f), FVector2D(78.f, 0.f) };
	auto Zone = [&](const TCHAR* Name, float Rate, float Hx, float Hz, const TCHAR* Col)
	{
		FWarZone Z; Z.Name = Name; Z.Rate = Rate; Z.HalfX = Hx; Z.HalfZ = Hz; Z.R = 0.f; Z.Color = Col;
		M.Zones.Add(Z);
	};
	// the best pay of any map is out on the open road; the war yard's core ring pays 16
	Zone(TEXT("Main road"), 20.f, GRoadLen, GRoadHalf, TEXT("#ffc53d"));
	Zone(TEXT("Pavements"), 9.f, 80.f, GWalkHalf, TEXT("#e0a23a"));
	Zone(TEXT("Courtyards"), 4.f, 100.f, 58.f, TEXT("#9a7b45"));
	// loose boxes by the bins, the playground and the car park; gas bottles by the bins (explosive barrels)
	const FVector3f Crates[] = { { 54.f, -36.f, 0 }, { 55.3f, -36.f, 0 }, { 54.6f, -36.f, 1 }, { -64.f, -38.f, 0 }, { -62.7f, -38.f, 0 },
		{ -24.f, -46.f, 0 }, { -24.f, -44.7f, 0 }, { -24.f, -45.3f, 1 }, { 8.f, -12.f, 0 } };
	const FVector2D Barrels[] = { { 58.f, -35.5f }, { 52.f, -29.5f }, { -70.f, -54.f }, { 20.f, -55.f } };
	for (int32 s = 0; s < 2; ++s)
	{
		const float Sg = s == 0 ? 1.f : -1.f;
		for (const FVector3f& C : Crates) { FMapCrate Cr; Cr.X = C.X * Sg; Cr.Z = C.Y * Sg; Cr.Stack = int32(C.Z); M.Crates.Add(Cr); }
		for (const FVector2D& B : Barrels) M.Barrels.Add(B * Sg);
	}
	return M;
}

void ARobotArena::Inst(FName Key, UStaticMesh* Mesh, UMaterialInterface* M, const FVector& LocCm, const FRotator& Rot, const FVector& SizeM, bool bCollide, bool bShadow)
{
	UInstancedStaticMeshComponent* C = nullptr;
	if (TObjectPtr<UInstancedStaticMeshComponent>* Found = Isms.Find(Key)) C = Found->Get();
	if (!C)
	{
		C = NewObject<UInstancedStaticMeshComponent>(this);
		C->SetStaticMesh(Mesh);
		if(M)C->SetMaterial(0, M); // keep the authored bark/foliage slots on tree assets
		FString ImpactHint=Key.ToString();for(const auto& Pair:Mats)if(Pair.Value==M){ImpactHint+=TEXT(" ")+Pair.Key.ToString();break;}FRobotFx::TagSurface(C,ImpactHint);
		C->SetMobility(EComponentMobility::Movable);
		C->SetupAttachment(RootComponent.Get());
		C->SetCollisionProfileName(bCollide ? UCollisionProfile::BlockAll_ProfileName : UCollisionProfile::NoCollision_ProfileName);
		if(!bCollide && (Key.ToString().Contains(TEXT("lamppole")) || Key.ToString().Contains(TEXT("lamparm")) || Key.ToString().Contains(TEXT("bench"))))
		{
			C->SetCollisionEnabled(ECollisionEnabled::QueryOnly);C->SetCollisionObjectType(ECC_WorldStatic);C->SetCollisionResponseToAllChannels(ECR_Ignore);C->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
		}
		C->SetCastShadow(bShadow);
		C->SetCanEverAffectNavigation(false);
		C->RegisterComponent();
		Isms.Add(Key, C);
	}
	C->AddInstance(FTransform(Rot, LocCm, SizeM), true);
}

void ARobotArena::Blocker(const FVector& LocCm, const FVector& SizeM, float YawDeg)
{
	if (UStaticMeshComponent* C = Solid(LocCm, SizeM, YawDeg, nullptr, true))
	{
		C->SetVisibility(false);
		C->SetHiddenInGame(true);
		C->SetCastShadow(false);
	}
}

void ARobotArena::BuildCity(const FMapDef& Map, bool bWar)
{
	const float R = Map.Radius;
	FRandomStream Rng(5150);
	UStaticMesh* Cube = FRobotShapes::Cube();
	UStaticMesh* Cyl = FRobotShapes::Cylinder();
	UStaticMesh* Ball = FRobotShapes::Sphere();

	// ---- materials
	auto Plain = [&](const TCHAR* Key, const TCHAR* Col, float Met, float Rough, FName Tex = NAME_None, float Tile = 1.f)
	{
		FRobotSurface S(CHex(Col), Met, Rough);
		if (!Tex.IsNone()) S.Base(Tex, Tile);
		S.Detail(TEXT("Grain"), 3.f, 0.4f);
		return Mat(FName(Key), S);
	};
	UMaterialInterface* MAsphalt = RobotEnvironmentArt::Surface(this,TEXT("Asphalt"),FLinearColor::White,1.2f,.94f);
	UMaterialInterface* MPaving = RobotEnvironmentArt::Surface(this,TEXT("Paving"),FLinearColor(.95f,.92f,.86f),1.5f);
	UMaterialInterface* MPlaza = RobotEnvironmentArt::Surface(this,TEXT("Paving"),FLinearColor(1.f,.95f,.87f),1.f);
	UMaterialInterface* MCurb = Plain(TEXT("curb"), TEXT("#d6d2c8"), 0.f, 0.8f);
	UMaterialInterface* MWhite = Plain(TEXT("roadwhite"), TEXT("#e8e6df"), 0.f, 0.6f);
	UMaterialInterface* MYellowL = Plain(TEXT("roadyellow"), TEXT("#e4b83a"), 0.f, 0.6f);
	UMaterialInterface* MGlass = Mat(TEXT("glass"), FRobotSurface(CHex(TEXT("#253b46")), 0.2f, 0.23f));
	UMaterialInterface* MSill = Plain(TEXT("sill"), TEXT("#efeae0"), 0.f, 0.7f);
	UMaterialInterface* MRoof = Plain(TEXT("roof"), TEXT("#575b5f"), 0.2f, 0.75f, TEXT("Panels"), 3.f);
	UMaterialInterface* MPlinth = Plain(TEXT("plinth"), TEXT("#7d7468"), 0.f, 0.85f);
	UMaterialInterface* MDoor = Plain(TEXT("door"), TEXT("#4a3426"), 0.1f, 0.6f);
	static const TCHAR* Plasters[] = { TEXT("#e9d9b2"), TEXT("#d98f6c"), TEXT("#a6bfd0"), TEXT("#ece6da"), TEXT("#cdb27a") };
	static const TCHAR* Awnings[] = { TEXT("#c2463a"), TEXT("#2f7a5e"), TEXT("#2f5d9e"), TEXT("#d9a33a") };
	UMaterialInterface* MPlaster[5];
	for (int32 i = 0; i < 5; ++i) MPlaster[i] = RobotEnvironmentArt::Surface(this,TEXT("Plaster"),CHex(Plasters[i])*1.3f,.9f,.9f);
	static const TCHAR* Paints[] = { TEXT("#b8342a"), TEXT("#2f5d9e"), TEXT("#e8e8e4"), TEXT("#e0b030"), TEXT("#26282a"), TEXT("#a7adb3"), TEXT("#3c6e4a") };
	UMaterialInterface* MPaint[7];
	for (int32 i = 0; i < 7; ++i) MPaint[i] = Mat(FName(*FString::Printf(TEXT("paint%d"), i)), FRobotSurface(CHex(Paints[i]), 0.6f, 0.28f));
	UMaterialInterface* MCarGlass = Mat(TEXT("carglass"), FRobotSurface(CHex(TEXT("#1c2630")), 0.8f, 0.06f));
	UMaterialInterface* MTyre = Plain(TEXT("tyre"), TEXT("#1b1b1b"), 0.f, 0.9f);
	UMaterialInterface* MHeadlight = Mat(TEXT("headlight"), FRobotSurface(CHex(TEXT("#fff6e0")), 0.f, 0.2f).Glow(CHex(TEXT("#fff1c8")), 2.f));
	UMaterialInterface* MTail = Mat(TEXT("taillight"), FRobotSurface(CHex(TEXT("#a0141a")), 0.f, 0.3f).Glow(CHex(TEXT("#ff2a2a")), 1.f));
	UMaterialInterface* MBark = Plain(TEXT("bark"), TEXT("#5b4231"), 0.f, 0.95f);
	static const TCHAR* Leaves[] = { TEXT("#4f7d32"), TEXT("#5f9139"), TEXT("#3f6e2c") };
	UMaterialInterface* MLeaf[3];
	for (int32 i = 0; i < 3; ++i) MLeaf[i] = Mat(FName(*FString::Printf(TEXT("leaf%d"), i)), FRobotSurface(CHex(Leaves[i]), 0.f, 0.9f).Base(TEXT("Grain"), 2.f).Detail(TEXT("Grain"), 6.f, 0.7f));
	UMaterialInterface* MHedge = Mat(TEXT("hedge"), FRobotSurface(CHex(TEXT("#3e6a2a")), 0.f, 0.95f).Base(TEXT("Grain"), 3.f).Detail(TEXT("Grain"), 9.f, 0.8f));
	UMaterialInterface* MPole = Plain(TEXT("citypole"), TEXT("#3a4046"), 0.7f, 0.4f);
	UMaterialInterface* MLampHead = Mat(TEXT("streetlamp"), FRobotSurface(CHex(TEXT("#fff6dd")), 0.f, 0.3f).Glow(CHex(TEXT("#fff1c8")), 3.f));
	UMaterialInterface* MWood = Plain(TEXT("benchwood"), TEXT("#8a6a45"), 0.f, 0.7f);
	UMaterialInterface* MConcrete = Plain(TEXT("cityconcrete"), TEXT("#b4b1aa"), 0.f, 0.9f);
	UMaterialInterface* MWater = Mat(TEXT("water"), FRobotSurface(CHex(TEXT("#3f7fa8")), 0.3f, 0.04f).Glow(CHex(TEXT("#7fc6ff")), 0.3f));
	UMaterialInterface* MColumn = Plain(TEXT("adcolumn"), TEXT("#ddd4bd"), 0.f, 0.8f, TEXT("Panels"), 2.f);
	UMaterialInterface* MColumnCap = Plain(TEXT("adcap"), TEXT("#2f5a46"), 0.4f, 0.5f);
	UMaterialInterface* MBin[2] = { Plain(TEXT("bin0"), TEXT("#2f6a3c"), 0.4f, 0.5f), Plain(TEXT("bin1"), TEXT("#2f4f7a"), 0.4f, 0.5f) };
	UMaterialInterface* MCourt = Plain(TEXT("court"), TEXT("#a5523c"), 0.f, 0.8f);
	UMaterialInterface* MFence = Mat(TEXT("fence"), FRobotSurface(CHex(TEXT("#6f777d")), 0.7f, 0.45f).Base(TEXT("Ribs"), 6.f));
	static const TCHAR* Toys[] = { TEXT("#d23c2c"), TEXT("#e8b830"), TEXT("#2f6fc0") };
	UMaterialInterface* MToy[3];
	for (int32 i = 0; i < 3; ++i) MToy[i] = Plain(*FString::Printf(TEXT("toy%d"), i), Toys[i], 0.3f, 0.5f);
	UMaterialInterface* MSand = Plain(TEXT("sand"), TEXT("#d8c48e"), 0.f, 0.95f);

	// ---- helpers (prototype metres; pieces axis-aligned unless a yaw is given)
	auto Box = [&](float X, float Z, float Sx, float Sz, float H, float Base, UMaterialInterface* M, bool bCollide = false, bool bShadow = true)
	{
		return Piece(Cube, nullptr, CityAt(X, Z, Base + H * 0.5f), FRotator::ZeroRotator, FVector(Sz, Sx, H), M, bCollide, bShadow);
	};
	// both halves: (x, z) and (-x, -z); the mirrored copy is turned 180 degrees
	auto Both = [&](TFunctionRef<void(float Sg, float YawAdd)> Fn) { Fn(1.f, 0.f); Fn(-1.f, 180.f); };
	auto Pillar = [&](const FVector2D& XY, float RadM)
	{
		Pillars.Add(XY);
		FArenaBlock B; B.C = XY; B.Half = FVector2D(RadM, RadM) * RD_M; Blocks.Add(B);
	};

	// ---- the main road, the parking strips, curbs, pavements and markings
	const float Far = R + 4.f;
	Box(0.f, 0.f, Far * 2.f, GRoadHalf * 2.f, 0.04f, -0.01f, MAsphalt, false, false);
	for (float Sg : { 1.f, -1.f })
	{
		Box(0.f, Sg * (GRoadHalf + 0.12f), Far * 2.f, 0.24f, 0.16f, 0.f, MCurb, false, false);
		Box(0.f, Sg * (GRoadHalf + 0.24f + (GWalkHalf - 1.f - GRoadHalf) * 0.5f), Far * 2.f, GWalkHalf - 1.f - GRoadHalf, 0.1f, 0.f, MPaving, false, false);
		// parking line and lane dashes
		Box(0.f, Sg * 6.f, Far * 2.f, 0.14f, 0.012f, 0.03f, MWhite, false, false);
		for (float X = -Far + 4.f; X < Far - 4.f; X += 9.f) Inst(TEXT("dash"), Cube, MWhite, CityAt(X, Sg * 3.f, 0.036f), FRotator::ZeroRotator, FVector(0.14f, 3.f, 0.012f), false, false);
		// the double yellow centre line
		Box(0.f, Sg * 0.16f, Far * 2.f, 0.12f, 0.012f, 0.03f, MYellowL, false, false);
	}
	// zebra crossings at the alley mouths
	Both([&](float Sg, float) {
		for (float Cx : GCrossings)
			for (float Zb = -5.5f; Zb <= 5.6f; Zb += 1.f) Inst(TEXT("zebra"), Cube, MWhite, CityAt(Sg * Cx, Zb, 0.036f), FRotator::ZeroRotator, FVector(0.5f, 4.f, 0.012f), false, false);
	});
	// the paying strip is marked by a thin gold glow along the curbs and across the road at its ends
	if (bWar)
	{
		const FLinearColor Gold = CHex(TEXT("#ffc53d"));
		for (float Sg : { 1.f, -1.f })
		{
			GlowShape(Cube, CityAt(0.f, Sg * (GRoadHalf - 0.1f), 0.05f), FVector(0.12f, GRoadLen * 2.f, 0.02f), Gold, 0.9f);
			GlowShape(Cube, CityAt(Sg * GRoadLen, 0.f, 0.05f), FVector(GRoadHalf * 2.f, 0.18f, 0.02f), Gold, 1.2f);
		}
	}

	// ---- houses: plaster walls, window rows with sills, a darker plinth, a flat roof with plant boxes,
	// awnings over the shop fronts on the road, a door on the courtyard side.
	// Collision is cut into invisible blocks no wider than 10 m so the AI's obstacle steering sees them.
	auto Window = [&](float X,float Z,float H,bool bAlongX,bool bBalcony,float Facing)
	{
		const FVector Centre=CityAt(X,Z,H);const FVector Along=bAlongX?FVector(0,1,0):FVector(1,0,0);
		const FVector Out=bAlongX?FVector(Facing,0,0):FVector(0,Facing,0);
		const FRotator Rot=bAlongX?FRotator::ZeroRotator:FRotator(0,90,0);
		Inst(TEXT("window"),Cube,MGlass,Centre,Rot,FVector(.035f,1.3f,1.7f),false,false);
		for(float S:{-1.f,1.f})
		{
			Inst(TEXT("window_frame"),Cube,MSill,Centre+Along*(S*71.f)+Out*7.f,Rot,FVector(.15f,.11f,1.94f));
			Inst(TEXT("window_frame"),Cube,MSill,Centre+FVector(0,0,S*91.f)+Out*7.f,Rot,FVector(.15f,1.53f,.11f));
		}
		Inst(TEXT("window_frame"),Cube,MSill,Centre+Out*8.f,Rot,FVector(.12f,.05f,1.7f));
		Inst(TEXT("window_frame"),Cube,MSill,Centre+Out*8.f+FVector(0,0,20.f),Rot,FVector(.12f,1.3f,.05f));
		if(bBalcony)
		{
			Inst(TEXT("balcony_slab"),Cube,MConcrete,Centre+Out*47.f-FVector(0,0,102.f),Rot,FVector(1.05f,1.9f,.14f));
			Inst(TEXT("balcony_rail"),Cube,MPole,Centre+Out*95.f-FVector(0,0,8.f),Rot,FVector(.055f,1.9f,.055f));
			for(int32 I=-3;I<=3;++I)Inst(TEXT("balcony_rail"),Cube,MPole,Centre+Out*95.f+Along*(I*28.f)-FVector(0,0,53.f),Rot,FVector(.04f,.04f,.9f));
			for(float S:{-1.f,1.f})Inst(TEXT("balcony_rail"),Cube,MPole,Centre+Out*50.f+Along*(S*91.f)-FVector(0,0,8.f),Rot,FVector(.95f,.045f,.045f));
		}
	};
	auto House = [&](const FCityBuilding& B, float Sg)
	{
		const float X = B.X * Sg, Z = B.Z * Sg;
		Box(X, Z, B.Sx, B.Sz, B.H, 0.f, MPlaster[B.Col % 5]);
		Box(X, Z, B.Sx + 0.12f, B.Sz + 0.12f, 1.1f, 0.f, MPlinth);
		Box(X, Z, B.Sx + 0.5f, B.Sz + 0.5f, 0.45f, B.H, MRoof);
		// Raised cornice, coping and a shallow parapet give the roof a constructed edge.
		for(float Side:{-1.f,1.f})
		{
			Box(X,Z+Side*(B.Sz*.5f-.1f),B.Sx,.2f,.7f,B.H+.4f,MPlaster[B.Col%5]);
			Box(X+Side*(B.Sx*.5f-.1f),Z,.2f,B.Sz,.7f,B.H+.4f,MPlaster[B.Col%5]);
			Box(X,Z+Side*(B.Sz*.5f+.03f),B.Sx+.25f,.24f,.12f,B.H+1.08f,MSill);
			Box(X+Side*(B.Sx*.5f+.03f),Z,.24f,B.Sz+.25f,.12f,B.H+1.08f,MSill);
			for(float End:{-1.f,1.f})Inst(TEXT("facade_corner"),Cube,MSill,CityAt(X+End*(B.Sx*.5f-.1f),Z+Side*(B.Sz*.5f+.045f),B.H*.5f),FRotator::ZeroRotator,FVector(.16f,.3f,B.H));
		}
		for (int32 k = 0; k < 2; ++k)
			Inst(TEXT("roofbox"), Cube, MRoof, CityAt(X + Rng.FRandRange(-B.Sx, B.Sx) * 0.3f, Z + Rng.FRandRange(-B.Sz, B.Sz) * 0.25f, B.H + 1.1f), FRotator::ZeroRotator,
				FVector(Rng.FRandRange(2.f, 3.5f), Rng.FRandRange(2.f, 4.f), 1.3f));
		const int32 Nx = FMath::Max(1, FMath::CeilToInt(B.Sx / 9.5f)), Nz = FMath::Max(1, FMath::CeilToInt(B.Sz / 9.5f));
		for (int32 i = 0; i < Nx; ++i)
			for (int32 j = 0; j < Nz; ++j)
				Blocker(CityAt(X - B.Sx * 0.5f + B.Sx / Nx * (i + 0.5f), Z - B.Sz * 0.5f + B.Sz / Nz * (j + 0.5f), B.H * 0.5f), FVector(B.Sz / Nz, B.Sx / Nx, B.H));
		// windows on all four faces
		const int32 Floors = FMath::Max(1, FMath::FloorToInt((B.H - 1.6f) / 3.2f));
		for (int32 f = 0; f < Floors; ++f)
		{
			const float Wz = 2.3f + f * 3.2f;
			if(f>0)for(float Side:{-1.f,1.f})
			{
				Inst(TEXT("facade_band"),Cube,MSill,CityAt(X,Z+Side*(B.Sz*.5f+.05f),Wz-1.35f),FRotator::ZeroRotator,FVector(.13f,B.Sx,.10f));
				Inst(TEXT("facade_band"),Cube,MSill,CityAt(X+Side*(B.Sx*.5f+.05f),Z,Wz-1.35f),FRotator::ZeroRotator,FVector(B.Sz,.13f,.10f));
			}
			for (float Side : { -1.f, 1.f })
			{
				const int32 Cx = FMath::Max(1, FMath::FloorToInt((B.Sx - 2.f) / 3.f));
				for (int32 i = 0; i < Cx; ++i)
				{
					const float Wx = X - (B.Sx - 2.f) * 0.5f + (B.Sx - 2.f) / Cx * (i + 0.5f), Fz = Z + Side * (B.Sz * 0.5f + 0.03f);
					Window(Wx,Fz,Wz,true,f>0 && f<3 && i%3==1,Side);
					Inst(TEXT("sill"), Cube, MSill, CityAt(Wx, Z + Side * (B.Sz * 0.5f + 0.1f), Wz - 0.92f), FRotator::ZeroRotator, FVector(0.26f, 1.55f, 0.12f), false, false);
				}
				const int32 Cz = FMath::Max(1, FMath::FloorToInt((B.Sz - 2.f) / 3.f));
				for (int32 i = 0; i < Cz; ++i)
				{
					const float Wzz = Z - (B.Sz - 2.f) * 0.5f + (B.Sz - 2.f) / Cz * (i + 0.5f);
					Window(X+Side*(B.Sx*.5f+.03f),Wzz,Wz,false,false,Side);
					Inst(TEXT("sill"), Cube, MSill, CityAt(X + Side * (B.Sx * 0.5f + 0.1f), Wzz, Wz - 0.92f), FRotator::ZeroRotator, FVector(1.55f, 0.26f, 0.12f), false, false);
				}
			}
		}
		// front row: shop awnings facing the road, a door facing the courtyard
		const float ToRoad = Z < 0.f ? 1.f : -1.f;
		if (B.bFront)
		{
			const int32 Na = FMath::Max(1, FMath::FloorToInt(B.Sx / 7.f));
			for (int32 i = 0; i < Na; ++i)
			{
				const float Ax = X - B.Sx * 0.5f + B.Sx / Na * (i + 0.5f);
				const int32 Ci = (B.Col + i) % 4;
				Inst(FName(*FString::Printf(TEXT("awning%d"), Ci)), Cube, Plain(*FString::Printf(TEXT("awn%d"), Ci), Awnings[Ci], 0.f, 0.8f),
						CityAt(Ax, Z + ToRoad * (B.Sz * 0.5f + 0.7f), 3.4f), FRotator(-ToRoad*9.f, 0.f, 0.f), FVector(1.4f, B.Sx / Na - 1.f, 0.12f));
					const FVector Shop=CityAt(Ax,Z+ToRoad*(B.Sz*.5f+.025f),1.65f);
					Inst(TEXT("shop_glass"),Cube,MGlass,Shop,FRotator::ZeroRotator,FVector(.035f,B.Sx/Na-1.4f,2.35f),false,false);
					for(float S:{-1.f,1.f})Inst(TEXT("shop_frame"),Cube,MPole,Shop+FVector(0,S*(B.Sx/Na-1.3f)*50.f,0),FRotator::ZeroRotator,FVector(.16f,.10f,2.55f));
					Inst(TEXT("shop_frame"),Cube,MPole,Shop+FVector(0,0,120.f),FRotator::ZeroRotator,FVector(.16f,B.Sx/Na-1.2f,.10f));
			}
		}
		Inst(TEXT("door"), Cube, MDoor, CityAt(X, Z - ToRoad * (B.Sz * 0.5f + 0.04f), 1.15f), FRotator::ZeroRotator, FVector(0.12f, 1.8f, 2.3f), false, false);
		for(float S:{-1.f,1.f})Inst(TEXT("entrance_frame"),Cube,MSill,CityAt(X+S*.99f,Z-ToRoad*(B.Sz*.5f+.10f),1.23f),FRotator::ZeroRotator,FVector(.3f,.18f,2.46f));
		Inst(TEXT("entrance_frame"),Cube,MSill,CityAt(X,Z-ToRoad*(B.Sz*.5f+.10f),2.48f),FRotator::ZeroRotator,FVector(.3f,2.16f,.18f));
	};
	Both([&](float Sg, float) { for (const FCityBuilding& B : GBuildings) House(B, Sg); });

	// ---- trees: a trunk (solid when Solid) and three leafy balls
	auto Tree = [&](float X, float Z, float Sc, bool bSolid)
	{
		const int32 Variant=Rng.RandRange(0,2);const TCHAR* Name=Variant==0?TEXT("SM_OakA"):Variant==1?TEXT("SM_OakB"):TEXT("SM_Birch");
		if(auto* TreeMesh=RobotEnvironmentArt::Mesh(Name))
		{
			Inst(FName(*FString::Printf(TEXT("city_tree_%d_%d"),Variant,int32(bSolid))),TreeMesh,nullptr,CityAt(X,Z,0.f),FRotator(0.f,Rng.FRandRange(0,360),0.f),FVector(Sc*Rng.FRandRange(.92f,1.04f),Sc,Sc*Rng.FRandRange(.92f,1.08f)),bSolid);
			return;
		}
		Inst(bSolid ? FName(TEXT("trunkC")) : FName(TEXT("trunk")), Cyl, MBark, CityAt(X, Z, 1.7f * Sc), FRotator::ZeroRotator, FVector(0.42f * Sc, 0.42f * Sc, 3.4f * Sc), bSolid);
		const int32 Li = Rng.RandRange(0, 2);
		for (int32 k = 0; k < 3; ++k)
		{
			const float A = k * 2.1f + Rng.FRand(), Off = 0.9f * Sc;
			Inst(FName(*FString::Printf(TEXT("leaves%d"), (Li + k) % 3)), Ball, MLeaf[(Li + k) % 3],
				CityAt(X + FMath::Cos(A) * Off, Z + FMath::Sin(A) * Off, (4.3f + k * 0.5f) * Sc), FRotator::ZeroRotator, FVector(Rng.FRandRange(3.f, 4.f) * Sc));
		}
	};
	// ---- parked cars: the body blocks shots and robots (leg-high cover), the cabin is glass with a painted roof
	auto Car = [&](float X, float Z, float YawDeg, int32 Col)
	{
		const FVector C = CityAt(X, Z, 0.f);
		const FRotator Rot(0.f, YawDeg, 0.f);
		auto At = [&](float Lx, float Ly, float Lz) { return C + Rot.RotateVector(FVector(Lx, Ly, Lz) * RD_M); };
		UMaterialInterface* Pm = MPaint[Col % 7];
		Solid(At(0.f, 0.f, 0.78f), FVector(4.4f, 1.9f, 0.95f), YawDeg, Pm)->ComponentTags.Add(TEXT("Metal"));
		Piece(Cube, nullptr, At(-0.25f, 0.f, 1.55f), Rot, FVector(2.3f, 1.7f, 0.62f), MCarGlass, true)->ComponentTags.Add(TEXT("Metal"));
		Inst(FName(*FString::Printf(TEXT("carroof%d"), Col % 7)), Cube, Pm, At(-0.25f, 0.f, 1.9f), Rot, FVector(2.15f, 1.62f, 0.09f));
		for (float Wx : { -1.4f, 1.4f })
			for (float Wy : { -0.86f, 0.86f })
				Inst(TEXT("wheel"), Cyl, MTyre, At(Wx, Wy, 0.34f), FRotator(0.f, YawDeg, 90.f), FVector(0.68f, 0.68f, 0.24f));
		for (float Wy : { -0.65f, 0.65f })
		{
			Inst(TEXT("headlight"), Cube, MHeadlight, At(2.21f, Wy, 0.9f), Rot, FVector(0.04f, 0.32f, 0.14f), false, false);
			Inst(TEXT("taillight"), Cube, MTail, At(-2.21f, Wy, 0.92f), Rot, FVector(0.04f, 0.3f, 0.12f), false, false);
		}
	};
	auto Lamp = [&](float X, float Z, float ArmDir)
	{
		Inst(TEXT("lamppole"), Cyl, MPole, CityAt(X, Z, 3.f), FRotator::ZeroRotator, FVector(0.16f, 0.16f, 6.f), false);
		Inst(TEXT("lamparm"), Cube, MPole, CityAt(X, Z + ArmDir * 0.7f, 5.95f), FRotator::ZeroRotator, FVector(1.4f, 0.1f, 0.1f), false);
		Inst(TEXT("lamphead"), Cube, MLampHead, CityAt(X, Z + ArmDir * 1.3f, 5.85f), FRotator::ZeroRotator, FVector(0.7f, 0.35f, 0.14f), false, false);
	};
	auto Bench = [&](float X, float Z, float YawDeg)
	{
		const FVector C = CityAt(X, Z, 0.f);
		const FRotator Rot(0.f, YawDeg, 0.f);
		Inst(TEXT("benchseat"), Cube, MWood, C + Rot.RotateVector(FVector(0.f, 0.f, 45.f)), Rot, FVector(0.5f, 1.8f, 0.08f));
		Inst(TEXT("benchseat"), Cube, MWood, C + Rot.RotateVector(FVector(-25.f, 0.f, 80.f)), Rot, FVector(0.06f, 1.8f, 0.4f));
		for (float Ly : { -0.75f, 0.75f }) Inst(TEXT("benchleg"), Cube, MPole, C + Rot.RotateVector(FVector(0.f, Ly * RD_M, 22.f)), Rot, FVector(0.45f, 0.08f, 0.44f), false);
	};
	auto Hedge = [&](float X, float Z, float Sx, float Sz) { Solid(CityAt(X, Z, 0.6f), FVector(Sz, Sx, 1.2f), 0.f, MHedge)->ComponentTags.Add(TEXT("Soft")); };

	Both([&](float Sg, float YawAdd)
	{
		auto P = [&](float X, float Z) { return FVector2D(X * Sg, Z * Sg); };
		// pavement trees, lamps and benches (not in front of the alleys or the bus stop)
		for (float X = -66.f; X <= 66.f; X += 12.f)
		{
			bool bClear = FMath::Abs(X + 4.f) > 4.f;
			for (float Cx : GCrossings) bClear &= FMath::Abs(X - Cx) > 5.f;
			if (bClear) { const FVector2D T = P(X, -11.9f); Tree(T.X, T.Y, Rng.FRandRange(0.95f, 1.2f), true); }
			const FVector2D L = P(X + 6.f, -9.3f);
			Lamp(L.X, L.Y, Sg);
			if (bClear && FMath::Abs(X) > 10.f) { const FVector2D Bn = P(X + 2.5f, -12.6f); Bench(Bn.X, Bn.Y, YawAdd + 0.f); }
		}
		// bus stop: glass back wall and a roof
		{
			const FVector2D Bw = P(-4.f, -12.9f), Br = P(-4.f, -11.9f);
			Solid(CityAt(Bw.X, Bw.Y, 1.25f), FVector(0.12f, 5.f, 2.5f), 0.f, MCarGlass)->ComponentTags.Add(TEXT("Metal"));
			Box(Br.X, Br.Y, 5.4f, 2.2f, 0.12f, 2.6f, MPole);
			for (float Lx : { -2.5f, 2.5f }) { const FVector2D Pp = P(-4.f + Lx, -12.9f); Inst(TEXT("lamppole"), Cyl, MPole, CityAt(Pp.X, Pp.Y, 1.3f), FRotator::ZeroRotator, FVector(0.12f, 0.12f, 2.6f)); }
		}
		// parked cars along the curb, two dumped across the road
		int32 Ci = Sg > 0.f ? 0 : 3;
		for (float X : GParked) { const FVector2D C = P(X, -7.3f); Car(C.X, C.Y, 90.f + YawAdd + Rng.FRandRange(-2.f, 2.f), Ci++); }
		{ const FVector2D C = P(-28.f, -2.6f); Car(C.X, C.Y, 90.f + 18.f + YawAdd, Ci++); }
		{ const FVector2D C = P(48.f, -3.1f); Car(C.X, C.Y, 90.f - 14.f + YawAdd, Ci++); }

		// advertising columns (full cover)
		for (const FVector2D& Cl : GColumns)
		{
			const FVector2D Q = P(Cl.X, Cl.Y);
			UStaticMeshComponent* Col = Piece(Cyl, nullptr, CityAt(Q.X, Q.Y, 2.4f), FRotator::ZeroRotator, FVector(2.2f, 2.2f, 4.8f), MColumn, true);
			UStaticMeshComponent* Cap = Piece(Cyl, nullptr, CityAt(Q.X, Q.Y, 4.95f), FRotator::ZeroRotator, FVector(2.5f, 2.5f, 0.3f), MColumnCap, false);
			Breakable(Col, 500.f, { Cap });
			Pillar(FVector2D(Q.Y * RD_M, Q.X * RD_M), 1.1f);
		}

		// west courtyard: playground with a sandpit, swings and a slide, hedges, trees, a bench
		{
			const FVector2D Sp = P(-58.f, -44.f);
			Box(Sp.X, Sp.Y, 7.f, 5.f, 0.12f, 0.f, MSand, false, false);
			for (float Lx : { -2.5f, 2.5f })
				for (float Lz : { -0.8f, 0.8f }) { const FVector2D Q = P(-50.f + Lx, -38.f + Lz); Inst(TEXT("toyleg"), Cyl, MToy[0], CityAt(Q.X, Q.Y, 1.3f), FRotator::ZeroRotator, FVector(0.14f, 0.14f, 2.6f)); }
			const FVector2D Sw = P(-50.f, -38.f);
			Box(Sw.X, Sw.Y, 5.4f, 0.14f, 0.14f, 2.6f, MToy[1]);
			const FVector2D Sl = P(-64.f, -48.f);
			Box(Sl.X, Sl.Y, 1.6f, 1.6f, 2.2f, 0.f, MToy[2], true);
			Piece(Cube, nullptr, CityAt(Sl.X, Sl.Y + Sg * 2.f, 1.1f), FRotator(Sg * 32.f, 0.f, 0.f), FVector(4.2f, 0.9f, 0.1f), MToy[1], false);
			const FVector2D H1 = P(-44.f, -32.f), H2 = P(-70.f, -52.f);
			Hedge(H1.X, H1.Y, 8.f, 1.f); Hedge(H2.X, H2.Y, 1.f, 8.f);
			for (const FVector2D& T : { P(-71.f, -31.f), P(-40.f, -52.f), P(-60.f, -55.f), P(-33.f, -30.f) }) Tree(T.X, T.Y, Rng.FRandRange(1.f, 1.3f), true);
			const FVector2D Bn = P(-56.f, -33.f); Bench(Bn.X, Bn.Y, YawAdd);
		}
		// centre courtyard: a round fountain in a little square of trees, the car park behind it
		{
			const FVector2D F = P(-2.f, -42.f);
			Box(F.X, F.Y, 16.f, 14.f, 0.06f, 0.f, MPlaza, false, false);
			Piece(Cyl, nullptr, CityAt(F.X, F.Y, 0.4f), FRotator::ZeroRotator, FVector(7.f, 7.f, 0.8f), MConcrete, true);
			Piece(Cyl, nullptr, CityAt(F.X, F.Y, 0.78f), FRotator::ZeroRotator, FVector(6.3f, 6.3f, 0.06f), MWater, false, false);
			UStaticMeshComponent* Stem = Piece(Cyl, nullptr, CityAt(F.X, F.Y, 1.5f), FRotator::ZeroRotator, FVector(0.9f, 0.9f, 3.f), MConcrete, true);
			UStaticMeshComponent* Dish = Piece(Cyl, nullptr, CityAt(F.X, F.Y, 3.05f), FRotator::ZeroRotator, FVector(2.2f, 2.2f, 0.2f), MConcrete, false);
			Breakable(Stem, 300.f, { Dish });
			Pillar(FVector2D(F.Y * RD_M, F.X * RD_M), 3.5f);
			for (const FVector2D& T : { P(-10.f, -35.f), P(6.f, -35.f), P(-10.f, -49.f), P(6.f, -49.f) }) Tree(T.X, T.Y, Rng.FRandRange(0.9f, 1.1f), true);
			for (const FVector2D& Bn : { P(-2.f, -35.5f), P(-2.f, -48.5f) }) Bench(Bn.X, Bn.Y, YawAdd + 90.f);
			const FVector2D Lot = P(-1.f, -54.f);
			Box(Lot.X, Lot.Y, 40.f, 7.f, 0.04f, 0.f, MAsphalt, false, false);
			int32 Pc = Sg > 0.f ? 2 : 5;
			for (float X : { -20.f, -16.8f, 14.f, 17.2f }) { const FVector2D C = P(X, -54.f); Car(C.X, C.Y, YawAdd + Rng.FRandRange(-3.f, 3.f), Pc++); }
			for (float X : { -18.4f, -15.2f, 12.4f, 15.6f, 18.8f })
			{
				const FVector2D Ln = P(X, -54.f);
				Inst(TEXT("bayline"), Cube, MWhite, CityAt(Ln.X, Ln.Y, 0.03f), FRotator::ZeroRotator, FVector(5.f, 0.12f, 0.012f), false, false);
			}
			const FVector2D H1 = P(-14.f, -30.f), H2 = P(10.f, -30.f);
			Hedge(H1.X, H1.Y, 6.f, 1.f); Hedge(H2.X, H2.Y, 6.f, 1.f);
		}
		// east courtyard: bins by the side wing, a fenced sports court with two hoops, trees
		{
			for (float Lz : { -30.f, -32.6f, -35.2f })
			{
				const FVector2D Q = P(60.f, Lz);
				Solid(CityAt(Q.X, Q.Y, 0.7f), FVector(2.f, 1.3f, 1.4f), 0.f, MBin[FMath::RoundToInt(-Lz) % 2])->ComponentTags.Add(TEXT("Metal"));
				Inst(TEXT("binlid"), Cube, MPole, CityAt(Q.X, Q.Y, 1.45f), FRotator::ZeroRotator, FVector(2.05f, 1.35f, 0.1f));
			}
			const FVector2D Ct = P(40.f, -42.f);
			Box(Ct.X, Ct.Y, 16.f, 11.f, 0.05f, 0.f, MCourt, false, false);
			for (float Lz : { -36.3f, -47.7f })
				for (float Lx : { 35.f, 45.f })
				{
					const FVector2D Q = P(Lx, Lz);
					Solid(CityAt(Q.X, Q.Y, 0.6f), FVector(0.12f, 6.f, 1.2f), 0.f, MFence)->ComponentTags.Add(TEXT("Metal"));
				}
			for (float Lx : { 32.6f, 47.4f })
			{
				const FVector2D Q = P(Lx, -42.f), Bd = P(Lx + (Lx < 40.f ? 0.4f : -0.4f), -42.f);
				Inst(TEXT("hoop"), Cyl, MPole, CityAt(Q.X, Q.Y, 1.6f), FRotator::ZeroRotator, FVector(0.14f, 0.14f, 3.2f));
				Inst(TEXT("board"), Cube, MSill, CityAt(Bd.X, Bd.Y, 3.3f), FRotator::ZeroRotator, FVector(1.8f, 0.06f, 1.1f));
			}
			for (const FVector2D& T : { P(28.f, -54.f), P(52.f, -54.f), P(28.f, -30.f), P(50.f, -29.5f) }) Tree(T.X, T.Y, Rng.FRandRange(1.f, 1.3f), true);
		}
		// home square round the base with a ring of trees
		{
			const FVector2D Bq = P(0.f, -Map.SpawnDistance);
			Piece(Cyl, nullptr, CityAt(Bq.X, Bq.Y, 0.02f), FRotator::ZeroRotator, FVector(26.f, 26.f, 0.04f), MPlaza, false, false);
			for (int32 k = 0; k < 8; ++k)
			{
				const float A = (k + 0.5f) / 8.f * PI; // the outer half only
				const FVector2D T = P(FMath::Cos(A) * 15.f, -Map.SpawnDistance - FMath::Sin(A) * 9.f);
				Tree(T.X, T.Y, 1.1f, false);
			}
			const FVector2D Lr = P(0.f, -Map.SpawnDistance + 16.f);
			Box(Lr.X, Lr.Y, 16.f, 32.f, 0.04f, 0.f, MAsphalt, false, false); // the road out of the base
		}
	});

	// ---- outside the wall: a ring of trees and the town around the park (windows face the park)
	for (int32 i = 0; i < 44; ++i)
	{
		const float A = (i + Rng.FRand() * 0.6f) / 44.f * 2.f * PI, Rr = R + Rng.FRandRange(4.f, 8.f);
		Tree(FMath::Sin(A) * Rr, FMath::Cos(A) * Rr, Rng.FRandRange(1.1f, 1.6f), false);
	}
	const int32 NT = 26;
	for (int32 i = 0; i < NT; ++i)
	{
		const float A = (i + 0.5f) / NT * 2.f * PI;
		const float Rr = R + Rng.FRandRange(20.f, 30.f), W = Rng.FRandRange(16.f, 25.f), Dp = Rng.FRandRange(14.f, 20.f), H = Rng.FRandRange(22.f, 58.f);
		const FVector C = CityAt(FMath::Sin(A) * Rr, FMath::Cos(A) * Rr, 0.f);
		const float Yaw = FMath::RadiansToDegrees(FMath::Atan2(C.Y, C.X)); // local X points away from the park
		const FRotator Rot(0.f, Yaw, 0.f);
		auto At = [&](float Lx, float Ly, float Lz) { return C + Rot.RotateVector(FVector(Lx, Ly, Lz) * RD_M); };
		Piece(Cube, nullptr, At(0.f, 0.f, H * 0.5f), Rot, FVector(Dp, W, H), MPlaster[(i * 3) % 5], false);
		Piece(Cube, nullptr, At(0.f, 0.f, H + 0.25f), Rot, FVector(Dp + 0.5f, W + 0.5f, 0.5f), MRoof, false);
		const int32 Floors = FMath::FloorToInt((H - 2.f) / 3.4f), Cols = FMath::FloorToInt((W - 2.f) / 3.f);
		for (int32 f = 0; f < Floors; ++f)
			for (int32 c = 0; c < Cols; ++c)
				Inst(TEXT("farwindow"), Cube, MGlass, At(-Dp * 0.5f - 0.04f, -(W - 2.f) * 0.5f + (W - 2.f) / Cols * (c + 0.5f), 2.4f + f * 3.4f), Rot, FVector(0.1f, 1.4f, 1.8f), false, false);
	}
}
