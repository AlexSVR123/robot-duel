#include "RobotMuleArt.h"
#include "RobotCoreShapes.h"
#include "RobotProjectile.h"
#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "PhysicsEngine/BodySetup.h"
#include "Materials/Material.h"

namespace RobotMuleArt
{
	using namespace RDCore;
	struct Layer { Kit K; FLinearColor C; float R=.55f,M=.5f,E=0.f; };
	FLinearColor Hex(const TCHAR* S){return FLinearColor(FColor::FromHex(S));}
	UStaticMesh* Mesh(const FString& Piece,int32 Team)
	{
		static TMap<FString,UStaticMesh*> Cache;
		const FString Key=Piece+FString::FromInt(Team);
		if(auto** P=Cache.Find(Key))return *P;
		TArray<Layer> L;L.SetNum(6);
		L[0].C=Hex(TEXT("A8A58E"));L[0].R=.54f;L[0].M=.25f;
		L[1].C=Hex(TEXT("282E34"));L[1].R=.42f;L[1].M=.75f;
		L[2].C=Hex(TEXT("8C969C"));L[2].R=.24f;L[2].M=.92f;
		L[3].C=Hex(Team==0?TEXT("286EA5"):TEXT("AB4535"));L[3].R=.48f;L[3].M=.25f;
		L[4].C=Hex(TEXT("11191C"));L[4].R=.7f;L[4].M=.15f;
		L[5].C=Hex(Team==0?TEXT("49D9F0"):TEXT("F3AA63"));L[5].R=.16f;L[5].M=.15f;L[5].E=1.4f;
		Kit &Paint=L[0].K,&Dark=L[1].K,&Steel=L[2].K,&Mark=L[3].K,&Rubber=L[4].K,&Lens=L[5].K;
		auto Bolt=[&](V3 P,V3 Dir,double R=.012){Steel.Tube(P,P+Dir*.009,R,R,6);};
		if(Piece==TEXT("factory"))
		{
			// Walk-through front opening: collision is authored separately, never the facade's bounding box.
			Dark.Block(V3(0,0,.12),V3(7,7,.12),.08);
			Paint.Block(V3(-5.9,0,2.8),V3(.65,6.6,2.7),.18);
			for(double S:{-1.,1.})
			{
				Paint.Block(V3(0,S*6.1,2.7),V3(6.4,.65,2.5),.2);
				for(int I=0;I<7;++I){Steel.Block(V3(-5.5+I*1.75,S*6.82,2.9),V3(.07,.05,2.15),.02);}
				Dark.Block(V3(5.8,S*4.7,2.8),V3(.55,1.05,2.55),.12);
				Mark.Block(V3(6.38,S*4.7,2.7),V3(.025,.7,1.9),.02);
				Lens.Block(V3(6.43,S*3.95,3.8),V3(.04,.05,.65),.01);
				Steel.Tube(V3(-5.7,S*5.3,5.1),V3(5.7,S*5.3,5.1),.13,.13,10);
			}
			Paint.Block(V3(0,0,5.5),V3(6.8,6.6,.35),.15);
			Mark.Block(V3(6.5,0,5.1),V3(.08,3.7,.45),.05);
			for(int I=0;I<6;++I){Dark.Block(V3(-4.6+I*1.8,0,5.95),V3(.58,3.8,.12),.06);}
			for(double Y:{-2.2,2.2}){Steel.Tube(V3(-4.8,Y,.3),V3(5.4,Y,.3),.075,.075,8);}
			// Suspended assembly carriage and service gantry, visible through the open production bay.
			Steel.Block(V3(-1,0,4.75),V3(.7,4.7,.1),.04);Mark.Block(V3(-1,0,4.1),V3(.55,.7,.55),.08);
			for(double S:{-1.,1.}){Steel.Tube(V3(-1,S*.5,4),V3(0,S*.8,2.9),.09,.09,10);Dark.Tube(V3(0,S*.8,2.9),V3(1,S*.5,2.4),.10,.06,10);}
			Paint.Block(V3(-3.5,-7.4,1.5),V3(2.4,.7,1.3),.12);
			for(int I=0;I<9;++I)Dark.Block(V3(-5.4+I*.45,-8.12,1.5),V3(.09,.035,.85),.015);
			for(double Y:{-5.,5.}){Dark.Tube(V3(-4,Y,5.6),V3(-4,Y,8.5),.22,.22,14);Steel.Tube(V3(-4,Y,8.4),V3(-4,Y,8.7),.32,.32,14);}
		}
		else if(Piece==TEXT("hq"))
		{
			Dark.Block(V3(0,0,.2),V3(6.3,5.3,.2),.12);
			Paint.Block(V3(0,0,2.1),V3(5.6,4.6,1.9),.38,.92,.82);
			Paint.Block(V3(-1,0,4.3),V3(2.8,3.2,.7),.24,.85,.8);
			for(double S:{-1.,1.})
			{
				Dark.Block(V3(1,S*4.65,2.3),V3(3.3,.15,.7),.06);
				Mark.Block(V3(4.8,S*3.3,3),V3(.3,.85,.7),.1);
				for(int I=0;I<5;++I){Steel.Block(V3(-4+I*1.6,S*4.9,1.3),V3(.12,.12,1.05),.035);}
				Lens.Block(V3(5.65,S*2.7,2.9),V3(.025,.08,.58),.015);
			}
			Steel.Tube(V3(-2,0,4.5),V3(-2,0,8),.10,.065,12);
			Steel.Tube(V3(-2,-1.6,7.3),V3(-2,1.6,7.3),.06,.06,10);
			Dark.Tube(V3(2,0,3.9),V3(2,0,5.7),1.15,.95,20);
			for(int I=0;I<4;++I)Lens.Tube(V3(2,0,4.2+I*.35),V3(2,0,4.25+I*.35),1.17,1.17,20);
			Paint.Block(V3(2,0,5.9),V3(1.4,1.4,.22),.1);
		}
		else if(Piece==TEXT("pelvis"))
		{
			Dark.Block(V3(-.035,0,0),V3(.155,.235,.105),.035);
			Paint.Block(V3(.10,0,.01),V3(.105,.21,.09),.022,.88,.82);
			Mark.Block(V3(.209,0,.03),V3(.006,.105,.024),.004);
			// A load-bearing spine and telescopic waist close the mechanical chain to the chest.
			Dark.Tube(V3(-.045,0,.07),V3(-.045,0,.36),.083,.072,18);
			Paint.Block(V3(.075,0,.24),V3(.08,.14,.11),.023,.82,.9);
			for(double S:{-1.,1.}){Dark.Tube(V3(-.035,S*.15,.07),V3(-.035,S*.15,.22),.027,.027,12);Steel.Tube(V3(-.035,S*.15,.21),V3(-.035,S*.15,.37),.014,.014,12);}
			for(double S:{-1.,1.}){Steel.Tube(V3(0,.17*S,0),V3(0,.255*S,0),.065,.065,16);Bolt(V3(.18,.14*S,.06),V3(1,0,0));}
		}
		else if(Piece==TEXT("chest"))
		{
			Dark.Block(V3(-.04,0,.245),V3(.17,.255,.245),.04,.84,.9);
			Paint.Loft({SecT(-.15,.24,.18,.035,.49,.035,.045),SecT(.12,.29,.20,.01,.48,.035,.055),SecT(.245,.245,.17,.09,.42,.025,.04)},true,true);
			Paint.Block(V3(-.24,0,.19),V3(.09,.19,.23),.03);
			for(double S:{-1.,1.})
			{
				Mark.Block(V3(.207,S*.185,.33),V3(.018,.034,.105),.008,.85,.9);
				Steel.Tube(V3(-.10,S*.21,.04),V3(-.10,S*.21,.46),.016,.016,10);
				for(int I=0;I<5;++I)Dark.Block(V3(-.334,S*.09,.08+I*.048),V3(.006,.054,.009),.003);
				for(double Z:{.14,.38})Bolt(V3(.25,S*.13,Z),V3(1,0,0));
				Dark.Tube(V3(0,S*.22,.36),V3(0,S*.37,.36),.08,.08,16);
			}
			Rubber.Hose({V3(-.23,-.16,.04),V3(-.27,-.18,-.12),V3(-.10,-.19,-.20)},.017,8);
			Steel.Tube(V3(-.04,0,.47),V3(-.04,0,.66),.07,.06,16);
			Dark.Block(V3(.246,-.025,.23),V3(.008,.082,.044),.005);
			for(double Y:{-.088,.038})Bolt(V3(.258,Y,.23),V3(1,0,0),.006);
			Paint.Block(V3(-.16,.20,.52),V3(.05,.035,.045),.01);
			Steel.Tube(V3(-.16,.20,.55),V3(-.18,.20,.78),.004,.002,8);
		}
		else if(Piece==TEXT("head"))
		{
			Dark.Block(V3(.015,0,.015),V3(.135,.13,.115),.025,1.,.85);
			Paint.Block(V3(-.01,0,.085),V3(.13,.145,.055),.02);
			Paint.Block(V3(-.06,0,-.07),V3(.075,.13,.04),.014);
			Mark.Block(V3(-.015,0,.143),V3(.095,.045,.006),.003);
			Rubber.Block(V3(.152,0,.025),V3(.012,.10,.046),.01);
			for(double Y:{-.045,.045}){const double R=Y<0?.028:.017;Steel.Tube(V3(.153,Y,.027),V3(.169,Y,.027),R+.006,R+.004,20);Lens.Tube(V3(.170,Y,.027),V3(.175,Y,.027),R,R,20);}
			for(double S:{-1.,1.}){Steel.Tube(V3(-.01,S*.12,-.015),V3(-.01,S*.15,-.015),.04,.035,12);Bolt(V3(.08,S*.145,.08),V3(0,S,0),.008);}
		}
		else if(Piece==TEXT("thigh"))
		{
			Dark.Block(V3(.255,0,0),V3(.24,.065,.072),.018);
			Paint.Block(V3(.25,0,.018),V3(.19,.092,.084),.024,.8,.78);
			Mark.Block(V3(.25,-.094,.035),V3(.10,.006,.028),.004);
			Steel.Tube(V3(.05,.08,-.025),V3(.37,.08,-.025),.020,.020,12);
			Steel.Tube(V3(.37,.08,-.025),V3(.49,.08,-.025),.011,.011,12);
			Steel.Tube(V3(.49,-.09,0),V3(.49,.09,0),.060,.060,16);
			Bolt(V3(.49,-.099,0),V3(0,-1,0),.016);
		}
		else if(Piece==TEXT("shin"))
		{
			Dark.Block(V3(.235,0,0),V3(.23,.055,.055),.014,.85,.9);
			Paint.Block(V3(.245,0,.02),V3(.175,.080,.080),.02,.70,.75);
			Steel.Tube(V3(.07,-.075,-.02),V3(.32,-.075,-.02),.021,.021,12);
			Steel.Tube(V3(.32,-.075,-.02),V3(.46,-.075,-.02),.012,.012,12);
			Rubber.Hose({V3(.015,.06,-.04),V3(.16,.10,-.10),V3(.34,.08,-.07)},.012,8);
			Mark.Block(V3(.3,0,.104),V3(.085,.043,.007),.004);
			Steel.Tube(V3(.465,-.085,0),V3(.465,.085,0),.042,.042,14);
		}
		else if(Piece==TEXT("foot"))
		{
			Rubber.Block(V3(.065,0,.028),V3(.20,.115,.028),.012,1.,1.);
			Paint.Block(V3(.08,0,.070),V3(.185,.104,.042),.018,.9,.75);
			Dark.Block(V3(-.035,0,.12),V3(.075,.065,.045),.012);
			Steel.Tube(V3(-.035,-.085,.13),V3(-.035,.085,.13),.038,.038,12);
			for(int I=0;I<5;++I)Dark.Block(V3(-.07+I*.065,0,.007),V3(.016,.116,.007),.003);
			Mark.Block(V3(.24,0,.073),V3(.009,.07,.021),.004);
		}
		else if(Piece==TEXT("upperarm"))
		{
			Steel.Tube(V3(0,-.065,0),V3(0,.065,0),.060,.060,14);
			Dark.Block(V3(.17,0,0),V3(.15,.042,.042),.012);
			Paint.Block(V3(.14,0,.025),V3(.115,.075,.067),.02,.72,.72);
			Mark.Block(V3(.12,0,.096),V3(.075,.045,.005),.003);
			Steel.Tube(V3(.33,-.055,0),V3(.33,.055,0),.046,.046,14);
		}
		else if(Piece==TEXT("forearm"))
		{
			Dark.Block(V3(.19,0,0),V3(.18,.039,.045),.013);
			Paint.Block(V3(.19,0,.025),V3(.135,.06,.055),.017,.85,.75);
			Steel.Tube(V3(.05,.055,-.015),V3(.28,.055,-.015),.014,.014,10);
			Steel.Tube(V3(.28,.055,-.015),V3(.38,.055,-.015),.008,.008,10);
		}
		else if(Piece==TEXT("hand"))
		{
			Dark.Block(V3(0,0,0),V3(.045,.052,.048),.012);
			for(int I=0;I<3;++I)Steel.Block(V3(.04,-.034+I*.034,-.014),V3(.026,.010,.035),.005);
		}
		else if(Piece==TEXT("gun"))
		{
			Dark.Block(V3(.20,0,.035),V3(.23,.055,.066),.015,.88,.85);
			Steel.Block(V3(.18,0,.108),V3(.15,.028,.009),.004);
			for(int I=0;I<7;++I)Dark.Block(V3(.055+I*.038,0,.12),V3(.010,.029,.007),.002);
			Dark.Block(V3(.025,0,-.07),V3(.04,.025,.08),.009);
			Dark.Block(V3(-.05,0,.025),V3(.08,.048,.05),.012);
			Steel.Tube(V3(.39,0,.045),V3(.86,0,.045),.027,.020,18);
			Dark.Tube(V3(.42,0,.045),V3(.73,0,.045),.044,.038,18);
			for(int I=0;I<3;++I)Steel.Tube(V3(.44+I*.135,0,.045),V3(.45+I*.135,0,.045),.046,.046,18);
			Dark.Tube(V3(.39,0,-.025),V3(.75,0,-.025),.018,.015,14);
			Steel.Block(V3(.76,0,.10),V3(.015,.025,.045),.006);
			Dark.Tube(V3(.84,0,.045),V3(.91,0,.045),.034,.034,18);
			Rubber.Tube(V3(.911,0,.045),V3(.915,0,.045),.019,.019,18);
			Paint.Block(V3(.21,.105,-.07),V3(.105,.055,.095),.014);
			Mark.Block(V3(.21,.163,-.07),V3(.07,.004,.055),.003);
			Rubber.Hose({V3(.10,.04,.0),V3(.10,.09,.02),V3(.19,.13,-.01)},.025,8);
			Dark.Block(V3(.29,0,.145),V3(.047,.035,.025),.006);
			Lens.Tube(V3(.338,0,.145),V3(.343,0,.145),.016,.016,14);
			for(double X:{.06,.33})Bolt(V3(X,-.058,.04),V3(0,-1,0),.008);
		}
		FMeshDescription MD;FStaticMeshAttributes Attr(MD);Attr.Register();
		auto Pos=Attr.GetVertexPositions();auto Norm=Attr.GetVertexInstanceNormals();auto Tan=Attr.GetVertexInstanceTangents();auto Sgn=Attr.GetVertexInstanceBinormalSigns();auto UV=Attr.GetVertexInstanceUVs();auto Colors=Attr.GetVertexInstanceColors();UV.SetNumChannels(3);
		const auto Group=MD.CreatePolygonGroup();Attr.GetPolygonGroupMaterialSlotNames()[Group]=TEXT("MuleSurface");
		for(const Layer& A:L)for(const Tri& T:A.K.T)
		{
			FVertexInstanceID V[3];
			for(int I=0;I<3;++I)
			{
				const auto Id=MD.CreateVertex();const V3 P=T.P[I];Pos[Id]=FVector3f(P.X*100,P.Y*100,P.Z*100);V[I]=MD.CreateVertexInstance(Id);
				const FVector3f N=FVector3f(T.N[I].X,T.N[I].Y,T.N[I].Z).GetSafeNormal();Norm[V[I]]=N;
				Tan[V[I]]=FVector3f::CrossProduct(FMath::Abs(N.Z)<.9f?FVector3f(0,0,1):FVector3f(1,0,0),N).GetSafeNormal();Sgn[V[I]]=1.f;
				const FVector3f An(FMath::Abs(N.X),FMath::Abs(N.Y),FMath::Abs(N.Z));
				UV.Set(V[I],0,An.X>=An.Y && An.X>=An.Z?FVector2f(P.Y,-P.Z):An.Y>=An.Z?FVector2f(P.X,-P.Z):FVector2f(P.X,P.Y));
				UV.Set(V[I],1,FVector2f(A.R,A.M));UV.Set(V[I],2,FVector2f(A.E,0));Colors[V[I]]=FVector4f(A.C.R,A.C.G,A.C.B,1.f);
			}
			MD.CreateTriangle(Group,MakeArrayView(V,3));
		}
		UStaticMesh* SM=NewObject<UStaticMesh>(GetTransientPackage(),MakeUniqueObjectName(GetTransientPackage(),UStaticMesh::StaticClass(),FName(*(TEXT("SM_Mule_")+Key))),RF_Transient);
		SM->GetStaticMaterials().Add(FStaticMaterial(UMaterial::GetDefaultMaterial(MD_Surface),TEXT("MuleSurface")));
		UStaticMesh::FBuildMeshDescriptionsParams Params;Params.bMarkPackageDirty=false;Params.bBuildSimpleCollision=false;Params.bCommitMeshDescription=false;Params.bFastBuild=true;Params.bUseHashAsGuid=true;
		TArray<const FMeshDescription*> Descs;Descs.Add(&MD);
		if(!SM->BuildFromMeshDescriptions(Descs,Params))return nullptr;
		SM->CreateBodySetup();auto* BS=SM->GetBodySetup();BS->CollisionTraceFlag=CTF_UseSimpleAsComplex;
		const FBox B=SM->GetBoundingBox();const FVector Size=B.GetSize();FKBoxElem Box(FMath::Max(1.f,float(Size.X)),FMath::Max(1.f,float(Size.Y)),FMath::Max(1.f,float(Size.Z)));Box.Center=B.GetCenter();BS->AggGeom.BoxElems.Add(Box);BS->CreatePhysicsMeshes();
		SM->AddToRoot();Cache.Add(Key,SM);return SM;
	}
}
