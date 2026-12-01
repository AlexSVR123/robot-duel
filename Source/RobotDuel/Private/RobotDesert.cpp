// Cinderwake: a split alien ark in a wind-carved desert basin. The two bases and all gameplay cover
// have rotational symmetry; damage, loose debris and geological detail break the visual repetition.
#include "RobotArena.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "RobotProjectile.h"
#include "RobotDuelData.h"
#include "RobotVillageScenery.h"
#include "RobotDesertLayout.h"
#include "RobotDesertArt.h"
#include "RobotDesertWeather.h"
#include "ProceduralMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "RobotTropicalArt.h"
#include "Engine/StaticMesh.h"

namespace
{
	using namespace RobotDesert;
	struct FDesertMesh
	{
		TArray<FVector> V,N;TArray<int32>T;TArray<FVector2D>UV;TArray<FLinearColor>C;TArray<FProcMeshTangent>Tan;
		void Tri(FVector A,FVector B,FVector D,FVector Nm,FLinearColor Col=FLinearColor::White)
		{
			if(FVector::DotProduct(FVector::CrossProduct(B-A,D-A),Nm)>0)Swap(B,D);
			const int32 K=V.Num();for(auto P:{A,B,D}){V.Add(P);N.Add(Nm);UV.Add({P.Y*.004f,P.Z*.004f+P.X*.001f});C.Add(Col);Tan.Add(FProcMeshTangent(FVector::CrossProduct(Nm,FVector(0,0,1)).GetSafeNormal(SMALL_NUMBER,FVector(1,0,0)),false));}T.Append({K,K+1,K+2});
		}
		void Quad(FVector A,FVector B,FVector D,FVector E,FVector Nm){Tri(A,B,D,Nm);Tri(A,D,E,Nm);}
		UProceduralMeshComponent* Build(AActor* Owner,UMaterialInterface* M,bool Solid,const TCHAR* Tag)
		{
			auto* P=NewObject<UProceduralMeshComponent>(Owner);P->SetupAttachment(Owner->GetRootComponent());P->SetMobility(EComponentMobility::Static);P->bUseAsyncCooking=false;
			P->SetCollisionProfileName(Solid?UCollisionProfile::BlockAll_ProfileName:UCollisionProfile::NoCollision_ProfileName);P->SetCanEverAffectNavigation(false);P->CreateMeshSection_LinearColor(0,V,T,N,UV,C,Tan,Solid);P->SetMaterial(0,M);FRobotFx::TagSurface(P,Tag);P->ComponentTags.Add(FName(Tag));P->RegisterComponent();return P;
		}
	};
	FVector Ground(float X,float Z,float Up=0){FVector P=At(X,Z,0);P.Z=FRobotGround::Z(P)+Up*100.f;return P;}
	FVector Hull(float X,float A,float Offset=0)
	{
		const float W=19.f*(.86f+.14f*FMath::Cos(X*.024f)),H=29.f*(.78f+.22f*FMath::Cos(X*.022f));
		return At(X,(W+Offset)*FMath::Cos(A)+X*.065f,(H+Offset)*FMath::Sin(A)-2.6f);
	}

	// Thick arc strip: smooth outside/inside, genuine broken end caps. No stretched cube approximation.
	void Shell(FDesertMesh& M,float X0,float X1,float A0,float A1,float Thick,int32 Steps,float Tear=0,float Offset=0)
	{
		for(int32 J=0;J<Steps;++J)
		{
			const float A=FMath::Lerp(A0,A1,float(J)/Steps),B=FMath::Lerp(A0,A1,float(J+1)/Steps);
			const float Jag0=Tear*(.6f*FMath::Sin(J*3.17f)+.4f*FMath::Cos(J*7.1f)),Jag1=Tear*(.6f*FMath::Sin((J+1)*3.17f)+.4f*FMath::Cos((J+1)*7.1f));
			FVector P=Hull(X0,A,Offset),Q=Hull(X1+Jag0,A,Offset),R=Hull(X1+Jag1,B,Offset),S=Hull(X0,B,Offset);
			const FVector Nm=FVector(FMath::Cos((A+B)*.5f),0,FMath::Sin((A+B)*.5f)).GetSafeNormal();
			M.Quad(P,Q,R,S,Nm);const FVector Pi=Hull(X0,A,Offset-Thick),Qi=Hull(X1+Jag0,A,Offset-Thick),Ri=Hull(X1+Jag1,B,Offset-Thick),Si=Hull(X0,B,Offset-Thick);
			M.Quad(Pi,Qi,Ri,Si,-Nm);M.Quad(Q,Qi,Ri,R,FVector(0,1,0));M.Quad(P,Pi,Si,S,FVector(0,-1,0));
			if(J==0)M.Quad(P,Q,Qi,Pi,FVector(0,0,-1));if(J==Steps-1)M.Quad(S,R,Ri,Si,FVector(0,0,1));
		}
	}
}

FMapDef URobotDuelDataSubsystem::MakeDesertMap(const FRobotDuelData& Data)
{
	FMapDef M;M.Theme=TEXT("desert");M.Radius=RobotDesert::Radius;M.SpawnDistance=RobotDesert::Spawn;M.WallHeight=8.f;M.Barrel=Data.WarMap.Barrel;M.Shops={RobotDesert::Shop(0),RobotDesert::Shop(1)};
	for(int32 I=0;I<3;++I){FWarZone Z;Z.Name=I==0?TEXT("Core breach"):I==1?TEXT("Drive well"):TEXT("Salvage rig");Z.CX=I==0?0.f:I==1?-76.f:76.f;Z.CZ=0;Z.R=I==0?13.f:16.f;Z.Rate=I==0?12.f:9.f;Z.Color=I==0?TEXT("#53e7c6"):TEXT("#ffbd63");Z.bCapture=true;M.Zones.Add(Z);}
	FWarZone Basin;Basin.Name=TEXT("Salvage field");Basin.R=138.f;Basin.Rate=3.f;Basin.Color=TEXT("#ac8455");M.Zones.Add(Basin);
	for(float S:{-1.f,1.f}){for(auto P:{FVector2D(42,39),FVector2D(80,14),FVector2D(28,82),FVector2D(9,46)}){FMapCrate C;C.X=P.X*S;C.Z=P.Y*S;M.Crates.Add(C);}M.Barrels.Add({S*84,S*21});M.Barrels.Add({S*44,S*43});}
	return M;
}

void ARobotArena::BuildDesert(const FMapDef& Map,bool bWar)
{
	using namespace RobotDesert;
	FRobotDesertArt::EnsureGenerated();
	auto Color=[](const TCHAR* C){return URobotDuelDataSubsystem::HexColor(C);};
	auto* HullMat=Mat(TEXT("CWAlienMetal"),FRobotSurface(Color(TEXT("#637674")),.24f,.52f).Base(TEXT("Panels"),.7f).Detail(TEXT("Grain"),9.f,.35f));
	auto* Ceramic=Mat(TEXT("CWArmorCeramic"),FRobotSurface(Color(TEXT("#b3b8a8")),.04f,.58f).Base(TEXT("Panels"),.45f).Detail(TEXT("Grain"),12.f,.26f));
	auto* Burn=Mat(TEXT("CWCharredMetal"),FRobotSurface(Color(TEXT("#171d21")),.18f,.74f).Base(TEXT("Ribs"),3.f).Detail(TEXT("Grain"),7.f,.6f));
	auto* Copper=Mat(TEXT("CWCopper"),FRobotSurface(Color(TEXT("#966348")),.82f,.38f).Detail(TEXT("Grain"),4.f,.35f));
	auto* Cyan=Mat(TEXT("CWConduit"),FRobotSurface(Color(TEXT("#193c3a")),.4f,.4f).Glow(Color(TEXT("#58ddbd")),1.6f));
	auto* Amber=Mat(TEXT("CWLamps"),FRobotSurface(Color(TEXT("#b47c2c")),.3f,.38f).Glow(Color(TEXT("#ffb75c")),2.f));
	auto* RockM=FRobotDesertArt::Rock();if(!RockM)RockM=Mat(TEXT("CWRock"),FRobotSurface(Color(TEXT("#8b5131")),0.f,.9f));
	if(auto* Pbr=FRobotTropicalArt::Material(TEXT("MI_TC_Rock")))
	{
		auto* Sandstone=UMaterialInstanceDynamic::Create(Pbr,this);Sandstone->SetVectorParameterValue(TEXT("Tint"),FLinearColor(1.05f,.72f,.43f));Sandstone->SetScalarParameterValue(TEXT("Tiling"),5.5f);RockM=Sandstone;
	}
	FRandomStream R(704191);
	FDesertMesh Ribs,Skin,Dark,Lines;
	for(int32 I=0;I<17;++I)
	{
		const float X=-68.f+I*8.5f;if(FMath::Abs(X)<9.f)continue;
		const float Broken=I==3||I==11?1.9f:2.94f;
		Shell(Ribs,X-.65f,X+.65f,.12f,Broken,1.05f,32);
		// Armour is peeled away at the fracture, and missing along several upper bays.
		if(I%4!=1 && I<16){Shell(Skin,X+1.1f,X+7.6f,.13f,I%3==0?1.3f:2.3f,.38f,26,I==7?2.8f:.4f);}
		if(I%3==0)Shell(Lines,X-.08f,X+.08f,.2f,Broken-.08f,.04f,32,0,.12f);
	}
	// Main fracture: two splintered tongues, opposite tilt and exposed dark inner laminates.
	Shell(Skin,-18.f,-10.f,.2f,1.28f,.5f,18,3.6f);Shell(Skin,11.f,18.f,1.8f,2.97f,.5f,18,2.5f);
	Shell(Dark,-63.f,-38.f,.24f,.72f,.25f,18);Shell(Dark,38.f,63.f,2.42f,2.9f,.25f,18);
	// Swept split prow blades and folded armour give the wreck a recognisable ship silhouette.
	FDesertMesh Fins,FinEdges;
	for(float S:{-1.f,1.f})
	{
		FVector A=At(S*65.f,S*7.f,7.f),B=At(S*52.f,S*14.f,24.f),C=At(S*35.f,S*37.f,48.f),D=At(S*27.f,S*20.f,18.f),E=At(S*41.f,S*5.f,6.f);
		const FVector Thick=FVector(S*55.f,S*20.f,0);
		for(auto Q:{TArray<FVector>{A,B,C},TArray<FVector>{A,C,D},TArray<FVector>{A,D,E}}){FVector N=FVector::CrossProduct(Q[1]-Q[0],Q[2]-Q[0]).GetSafeNormal();Fins.Tri(Q[0],Q[1],Q[2],N);Fins.Tri(Q[0]-Thick,Q[1]-Thick,Q[2]-Thick,-N);}
		TArray<FVector> P={A,B,C,D,E,A};for(int32 J=0;J<5;++J){auto N=FVector::CrossProduct(P[J+1]-P[J],Thick).GetSafeNormal();FinEdges.Quad(P[J],P[J+1],P[J+1]-Thick,P[J]-Thick,N);}
	}
	Fins.Build(this,Ceramic,true,TEXT("metal torn prow"));FinEdges.Build(this,Copper,true,TEXT("metal exposed laminate"));
	Ribs.Build(this,HullMat,true,TEXT("metal wreck ribs"));Skin.Build(this,Ceramic,true,TEXT("metal armor plate"));Dark.Build(this,Burn,true,TEXT("metal wreck"));Lines.Build(this,Cyan,false,TEXT("Conduit"));
	// Side sills have matched real collision and AI blocks, with wide traversable breaches.
	for(float S:{-1.f,1.f})for(float X:{-59.f,-34.f,34.f,59.f})
	{
		FVector P=Ground(X,S*18.f+X*.065f,2.3f);auto* B=Solid(P,FVector(2.2f,16.f,4.8f),0,HullMat);B->ComponentTags.Add(TEXT("Metal"));
		for(int32 J=0;J<9;++J)Inst(TEXT("CWFasteners"),FRobotShapes::Sphere(),Copper,P+FVector(S*115.f,(J-4)*170.f,85.f),FRotator::ZeroRotator,FVector(.12f,.12f,.12f));
	}
	// Curved cable runs hang from the torn bulkhead; joints and straps catch the side light.
	auto Beam=[&](FName Key,FVector A,FVector B,float Width,UMaterialInterface* M){const FVector D=B-A;Inst(Key,FRobotShapes::Cylinder(),M,(A+B)*.5f,FRotationMatrix::MakeFromZ(D).Rotator(),FVector(Width,Width,D.Size()*.01f),false);};
	for(int32 K=0;K<14;++K)
	{
		FVector Prev=Hull(-10.f,.5f+K*.14f,-1.1f);
		for(int32 J=1;J<=12;++J){float T=J/12.f;FVector P=FMath::Lerp(Hull(-10.f,.5f+K*.14f,-1.1f),Hull(11.f,.64f+K*.135f,-1.4f),T);P.Z-=FMath::Sin(T*PI)*(250.f+K*21.f);Beam(K%4==0?TEXT("CWCableGlow"):TEXT("CWCableCopper"),Prev,P,.09f+(K%3)*.025f,K%4==0?Cyan:Copper);Prev=P;}
	}
	// Alien drive rings: ovoid toroidal bulkheads, with deeply inset black cores and copper vanes.
	for(float S:{-1.f,1.f})
	{
		const FVector C=Ground(S*80.f,0,9.f);FDesertMesh Ring;
		for(int32 J=0;J<64;++J)
		{
			const float A=J*2*PI/64,B=(J+1)*2*PI/64;
			for(int32 K=0;K<8;++K){float U=K*2*PI/8,V=(K+1)*2*PI/8;auto P=[&](float T,float Q){return C+FVector((10.f+1.1f*FMath::Cos(Q))*FMath::Cos(T)*100.f,1.1f*FMath::Sin(Q)*100.f,(8.f+1.1f*FMath::Cos(Q))*FMath::Sin(T)*100.f);};FVector N(FMath::Cos((A+B)*.5f)*FMath::Cos((U+V)*.5f),FMath::Sin((U+V)*.5f),FMath::Sin((A+B)*.5f)*FMath::Cos((U+V)*.5f));Ring.Quad(P(A,U),P(B,U),P(B,V),P(A,V),N.GetSafeNormal());}
			if(J%4==0){FVector P=C+FVector(880.f*FMath::Cos(A),0,710.f*FMath::Sin(A));Inst(TEXT("CWDriveVanes"),FRobotShapes::Cube(),Copper,P,FRotator(-FMath::RadiansToDegrees(A),0,0),FVector(1.5f,1.6f,.35f));}
		}
		Ring.Build(this,HullMat,true,TEXT("metal drive ring"));
		Piece(FRobotShapes::Cylinder(),nullptr,C+FVector(0,S*45.f,0),FRotator(0,0,90),FVector(11.f,11.f,1.1f),Burn,false);
		// Fallen segmented armour becomes mid-height cover on each approach.
		for(int32 I=0;I<5;++I){const float X=S*(42.f+I*11.f),Z=S*(43.f+(I%2)*13.f);auto* B=Solid(Ground(X,Z,1.6f),FVector(2.1f,6.2f,3.2f),S*(22.f+I*16.f),I%2?HullMat:Ceramic);B->ComponentTags.Add(TEXT("Metal"));Breakable(B,1100.f);}
	}
	// Fluted sandstone outcrops. Each is a displaced mesh, not scaled spheres; blocks fit only the solid foot.
	FDesertMesh Rocks;
	auto Outcrop=[&](float X,float Z,float W,float H,int32 Seed,bool Block)
	{
		FRandomStream Q(Seed);const FVector C=Ground(X,Z,-.3f);const float Phase=Q.FRand()*6.28f;constexpr int32 Seg=18,Ring=12;
		auto P=[&](int32 J,int32 K){const float T=J/float(Ring),A=K*2*PI/Seg;const float F=(.78f+.20f*FMath::Sin(A*3+Phase)+.12f*FMath::Cos(A*5+Phase*.7f))*(1.f-.26f*T-.13f*T*T)+.025f*FMath::Sin(T*19+FMath::Cos(A*2+Phase));return C+FVector(FMath::Cos(A)*W*50.f*F+T*W*8.f*FMath::Sin(Phase),FMath::Sin(A)*W*37.f*F+T*W*7.f*FMath::Cos(Phase),H*100.f*T+H*12.f*FMath::Sin(A*3+Phase)*T);};
		for(int32 J=0;J<Ring;++J)for(int32 K=0;K<Seg;++K){auto A=P(J,K),B=P(J,K+1),D=P(J+1,K+1),E=P(J+1,K);FVector N=FVector::CrossProduct(B-A,E-A).GetSafeNormal();if(FVector::DotProduct(N,(A+B+D+E)*.25f-C-FVector(0,0,H*50.f))<0)N=-N;Rocks.Quad(A,B,D,E,N);}
		const FVector Top=C+FVector(0,0,H*100.f);for(int32 K=0;K<Seg;++K)Rocks.Tri(P(Ring,K),P(Ring,K+1),Top,FVector(0,0,1));
		if(Block){FArenaBlock B;B.C=FVector2D(C);B.Half=FVector2D(W*52.f,W*44.f);Blocks.Add(B);Pillars.Add(FVector2D(C));} // steering only; bullets and robots hit the actual rock mesh
	};
	int32 Seed=900;
	for(float S:{-1.f,1.f})
	{
		for(auto P:{FVector2D(32,76),FVector2D(-41,67),FVector2D(100,52),FVector2D(-111,36),FVector2D(71,91),FVector2D(-81,102),FVector2D(48,30),FVector2D(-48,34)})Outcrop(S*P.X,S*P.Y,14.f+(Seed%4)*1.4f,4.6f+(Seed%5)*.7f,Seed++,true);
		// Matched spawn shields give three exits. No direct fire corridor from the objectives into the yard.
		for(float X:{-18.f,18.f})Outcrop(S*X,S*96.f,13.f,8.5f,Seed++,true);
	}
	for(int32 I=0;I<9;++I){float A=I*2*PI/9+.08f*FMath::Sin(I*7.f);float D=211.f+(I%3)*22.f;Outcrop(FMath::Sin(A)*D,FMath::Cos(A)*D,90.f+(I%4)*17.f,31.f+(I%5)*5.f,Seed++,false);}
	Rocks.Build(this,RockM,true,TEXT("stone sandstone"));
	// A bounded set of scanned boulders adds fractured close-up silhouettes to the procedural geology.
	if(auto* Scan=FRobotTropicalArt::Mesh(TEXT("boulder_01")))
	{
		const FBox Bounds=Scan->GetBoundingBox();const FVector Ext=Bounds.GetSize();const float Scale=450.f/FMath::Max(Ext.X,Ext.Y);
		for(float S:{-1.f,1.f})for(auto P:{FVector2D(18,40),FVector2D(59,26),FVector2D(-64,42),FVector2D(105,24),FVector2D(-30,83),FVector2D(88,76)})
		{
			FVector Loc=Ground(S*P.X,S*P.Y,-.25f);Loc.Z-=Bounds.Min.Z*Scale;Inst(TEXT("CWScannedBoulders"),Scan,RockM,Loc,FRotator(0,R.FRand()*360,0),FVector(Scale),true);FArenaBlock B;B.C=FVector2D(Loc);B.Half=FVector2D(230.f);Blocks.Add(B);
		}
	}
	// Ground clutter is shared instances: basalt chips, bleached fragments and half-buried hull shards.
	for(int32 I=0;I<1450;++I)
	{
		float A=R.FRand()*2*PI,D=FMath::Sqrt(R.FRand())*152.f,X=FMath::Sin(A)*D,Z=FMath::Cos(A)*D;
		if(FMath::Abs(Z)>102.f && FMath::Abs(X)<23.f)continue;
		float Size=R.FRandRange(.13f,.65f);FVector P=Ground(X,Z,Size*.13f);
		Inst(I%4?TEXT("CWGravel"):TEXT("CWBuriedShards"),I%4?FRobotShapes::Sphere():FRobotShapes::Cube(),I%4?RockM:Burn,P,FRotator(R.FRandRange(-18,18),R.FRand()*360,R.FRandRange(-18,18)),FVector(Size*1.7f,Size,Size*.3f),false,I<500);
	}
	// Salvagers' protected camps: corrugated shelters, solar arrays, power cabling, crate racks, amber task lights.
	for(float S:{-1.f,1.f})
	{
		for(int32 J=0;J<3;++J){FVector P=Ground(S*(39.f+J*4.f),S*100.f,3.8f);Inst(TEXT("CWSolar"),FRobotShapes::Cube(),HullMat,P,FRotator(0,0,S*18.f),FVector(3.6f,5.f,.14f));for(int32 K=0;K<6;++K)Inst(TEXT("CWSolarGrid"),FRobotShapes::Cube(),Copper,P+FVector((K-2.5f)*55.f,0,11),FRotator::ZeroRotator,FVector(.025f,4.8f,.025f));Beam(TEXT("CWCampPosts"),P-FVector(0,0,340),P-FVector(0,0,15),.15f,Burn);}
		auto* Generator=Solid(Ground(S*-28.f,S*113.f,1.6f),FVector(4.4f,5.f,3.2f),S*12.f,Burn);Generator->ComponentTags.Add(TEXT("Metal"));
		for(int32 J=0;J<10;++J)Inst(TEXT("CWGeneratorVents"),FRobotShapes::Cube(),Copper,Ground(S*-28.f,S*113.f,1.8f)+FVector(228.f,(J-4.5f)*42.f,0),FRotator::ZeroRotator,FVector(.05f,.16f,1.4f));
		for(int32 J=0;J<3;++J){FVector P=Ground(S*(-14.f+J*14.f),S*110.f,5.8f);Beam(TEXT("CWLightPoles"),P-FVector(0,0,580),P,.12f,Burn);Inst(TEXT("CWLightHead"),FRobotShapes::Cube(),Amber,P,FRotator::ZeroRotator,FVector(.8f,.25f,.18f));}
	}
	// Draped, broken rings mark objectives without a towering opaque effect obscuring combat.
	if(auto* Sc=ARobotVillageScenery::Get())for(const auto& Z:Map.Zones)if(Z.bCapture)
	{
		for(int32 J=0;J<24;++J){TArray<FVector2D> P;for(int32 K=0;K<4;++K){float A=(J+(K/4.f)*.7f)*2*PI/24;P.Add(FVector2D(Z.CX+FMath::Cos(A)*Z.R,Z.CZ+FMath::Sin(A)*Z.R));}Sc->Ribbon(P,.16f,.035f,Z.CX==0?Cyan:Amber,1.f);}
		for(int32 J=0;J<4;++J){float A=J*PI*.5f;FVector P=Ground(Z.CX+FMath::Cos(A)*(Z.R+1),FMath::Sin(A)*(Z.R+1),1.8f);Beam(TEXT("CWObjectivePosts"),P-FVector(0,0,180),P,.11f,Burn);Inst(TEXT("CWObjectiveLamp"),FRobotShapes::Sphere(),Cyan,P,FRotator::ZeroRotator,FVector(.24f));}
	}
	// Exposed reactor cells: an inset mint glow with no blinding full-screen bloom.
	for(int32 I=0;I<3;++I){FVector P=Ground(-3.f+I*3.f,7.5f,2.5f);Piece(FRobotShapes::Cylinder(),nullptr,P,FRotator(0,0,18),FVector(1.4f,1.4f,4.8f),Burn,true);FArenaBlock B;B.C=FVector2D(P);B.Half=FVector2D(75.f,75.f);Blocks.Add(B);Piece(FRobotShapes::Cylinder(),nullptr,P+FVector(0,0,40),FRotator(0,0,18),FVector(1.43f,1.43f,2.2f),Cyan,false);auto* L=NewObject<UPointLightComponent>(this);L->SetWorldLocation(P);L->SetIntensity(480.f);L->SetAttenuationRadius(800.f);L->SetLightColor(Color(TEXT("#58ddbd")));L->SetCastShadows(false);L->RegisterComponent();}
	FActorSpawnParameters Params;Params.SpawnCollisionHandlingOverride=ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	if(auto* W=GetWorld()->SpawnActor<ARobotDesertWeather>(ARobotDesertWeather::StaticClass(),FTransform::Identity,Params))Spawned.Add(W);
	UE_LOG(LogTemp,Display,TEXT("CINDERWAKE_BUILT radius=%.0fm cover=%d terrain=2m instancedDebris=1450"),Map.Radius,Blocks.Num());
	(void)bWar;
}
