// Shared centimetre-sized, chamfered masonry. Built once, instanced throughout Coral Cove.
#pragma once
#include "RobotCoreShapes.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "PhysicsEngine/BodySetup.h"

namespace RobotTropical
{
inline UStaticMesh* BakeCoveMesh(const RDCore::Kit& K,const TCHAR* Name,bool Solid)
{
 UStaticMesh* Mesh=nullptr;
 FMeshDescription D;FStaticMeshAttributes A(D);A.Register();
 auto Positions=A.GetVertexPositions();auto Normals=A.GetVertexInstanceNormals();
 auto Tangents=A.GetVertexInstanceTangents();auto Signs=A.GetVertexInstanceBinormalSigns();auto UV=A.GetVertexInstanceUVs();UV.SetNumChannels(1);
 const FPolygonGroupID G=D.CreatePolygonGroup();A.GetPolygonGroupMaterialSlotNames()[G]=TEXT("Stone");
 for(const auto& T:K.T)
 {
  FVertexInstanceID IDs[3];
  for(int I=0;I<3;++I)
  {
   const auto& P=T.P[I];const auto& N=T.N[I];auto V=D.CreateVertex();Positions[V]=FVector3f(P.X*100,P.Y*100,P.Z*100);
   auto VI=D.CreateVertexInstance(V);const FVector3f NN(N.X,N.Y,N.Z);Normals[VI]=NN;
   Tangents[VI]=FVector3f::CrossProduct(FMath::Abs(NN.Z)>.9f?FVector3f(1,0,0):FVector3f(0,0,1),NN).GetSafeNormal();Signs[VI]=1;
   UV.Set(VI,0,FVector2f(P.X+P.Y,P.Z));IDs[I]=VI;
  }
  const FVertexInstanceID Front[]={IDs[0],IDs[1],IDs[2]},Back[]={IDs[0],IDs[2],IDs[1]};
  D.CreateTriangle(G,MakeArrayView(Front,3));if(Solid)D.CreateTriangle(G,MakeArrayView(Back,3));
 }
 Mesh=NewObject<UStaticMesh>(GetTransientPackage(),FName(Name),RF_Transient);
 Mesh->GetStaticMaterials().Add(FStaticMaterial(FRobotShapes::Material(),TEXT("Stone")));
 UStaticMesh::FBuildMeshDescriptionsParams P;P.bFastBuild=true;P.bCommitMeshDescription=false;P.bMarkPackageDirty=false;P.bBuildSimpleCollision=false;
 TArray<const FMeshDescription*> L{&D};Mesh->BuildFromMeshDescriptions(L,P);
 if(Solid){Mesh->CreateBodySetup();auto* Body=Mesh->GetBodySetup();Body->CollisionTraceFlag=CTF_UseSimpleAsComplex;Body->AggGeom.BoxElems.Add(FKBoxElem(98,98,98));Body->CreatePhysicsMeshes();}
 Mesh->AddToRoot();return Mesh;
}

inline UStaticMesh* MasonryMesh()
{
 static UStaticMesh* Mesh=nullptr;if(!Mesh){RDCore::Kit K;K.Block({0,0,0},{.5,.5,.5},.045);Mesh=BakeCoveMesh(K,TEXT("SM_CoralMasonry"),true);}return Mesh;
}
inline UStaticMesh* MeadowMesh()
{
 static UStaticMesh* Mesh=nullptr;if(Mesh)return Mesh;RDCore::Kit K;K.bCollide=false;
 for(int I=0;I<16;++I)
 {
  const double A=I*2.39996,H=.43+.3*(.5+.5*std::sin(I*7.13));
  const RDCore::V3 Dir(std::cos(A),std::sin(A),0),Side(-Dir.Y,Dir.X,0),Base=Dir*(.09+.11*std::sin(I*3.1));
  auto Point=[&](double T,double S){const double W=.025*std::pow((std::max)(0.0,1-T),.6)*(.7+.3*std::sin(T*3.14));return Base+Dir*(.32*T*T)+Side*(S*W)+RDCore::V3(0,0,H*T-.11*T*T*T+std::fabs(S)*.007);};
  for(int J=0;J<5;++J){const double T0=J/5.,T1=(J+1)/5.;const auto A0=Point(T0,-1),B0=Point(T0,1),C=Point(T1,1),D=Point(T1,-1);K.Face(A0,B0,C,D,(A0+B0+C+D)*.25-RDCore::V3(0,0,.1));}
 }
 Mesh=BakeCoveMesh(K,TEXT("SM_CoralMeadowTuft"),false);return Mesh;
}
}
