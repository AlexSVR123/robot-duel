#include "RobotBurnFlow.h"
#include "RobotProjectile.h"
#include "Engine/StaticMesh.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"

UStaticMesh* RobotBurnFlow::Ribbon()
{
	static TWeakObjectPtr<UStaticMesh> Cached;if(Cached.IsValid())return Cached.Get();
	FMeshDescription Description;FStaticMeshAttributes Attributes(Description);Attributes.Register();
	auto Positions=Attributes.GetVertexPositions();auto Normals=Attributes.GetVertexInstanceNormals();auto Tangents=Attributes.GetVertexInstanceTangents();auto Signs=Attributes.GetVertexInstanceBinormalSigns();auto UV=Attributes.GetVertexInstanceUVs();UV.SetNumChannels(1);
	const auto Group=Description.CreatePolygonGroup();Attributes.GetPolygonGroupMaterialSlotNames()[Group]=TEXT("Flame");
	constexpr int32 Width=2,Height=10;FVertexID Vertices[(Width+1)*(Height+1)];
	for(int32 Y=0;Y<=Height;++Y)for(int32 X=0;X<=Width;++X)
	{
		const auto V=Description.CreateVertex();Vertices[Y*(Width+1)+X]=V;
		// Atlas V=0 is the flame tip. Local +Y must point along the rising plume.
		Positions[V]=FVector3f((float(X)/Width-.5f)*100.f,(.5f-float(Y)/Height)*100.f,0);
	}
	auto Triangle=[&](int32 A,int32 B,int32 C)
	{
		FVertexInstanceID Corners[3];const int32 Indices[]={A,B,C};
		for(int32 I=0;I<3;++I){const int32 Index=Indices[I];const auto V=Description.CreateVertexInstance(Vertices[Index]);Normals[V]=FVector3f(0,0,1);Tangents[V]=FVector3f(1,0,0);Signs[V]=1;UV.Set(V,0,FVector2f(float(Index%(Width+1))/Width,float(Index/(Width+1))/Height));Corners[I]=V;}
		Description.CreateTriangle(Group,MakeArrayView(Corners,3));
	};
	for(int32 Y=0;Y<Height;++Y)for(int32 X=0;X<Width;++X){const int32 A=Y*(Width+1)+X,B=A+1,C=A+Width+1,D=C+1;Triangle(A,C,B);Triangle(B,C,D);}
	auto* Mesh=NewObject<UStaticMesh>(GetTransientPackage(),MakeUniqueObjectName(GetTransientPackage(),UStaticMesh::StaticClass(),TEXT("SM_RobotCurvedFlame")),RF_Transient);
	Mesh->GetStaticMaterials().Add(FStaticMaterial(FRobotShapes::Material(),TEXT("Flame")));
	UStaticMesh::FBuildMeshDescriptionsParams Params;Params.bFastBuild=true;Params.bMarkPackageDirty=false;Params.bUseHashAsGuid=true;Params.bCommitMeshDescription=false;Params.bBuildSimpleCollision=false;
	TArray<const FMeshDescription*> List;List.Add(&Description);
	if(!Mesh->BuildFromMeshDescriptions(List,Params)){UE_LOG(LogTemp,Error,TEXT("Could not build the curved flame ribbon"));return FRobotShapes::Plane();}
	Cached=Mesh;return Mesh;
}
