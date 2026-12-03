#include "RobotFx.h"
#include "RobotNet.h"
#include "RobotScars.h"
#include "RobotProjectile.h"
#include "RobotAtmosphere.h"
#include "RobotWinterLayout.h"
#include "Components/PrimitiveComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Materials/MaterialInterface.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"

namespace
{
	const FName SurfaceTags[]={TEXT("ImpactSoil"),TEXT("ImpactConcrete"),TEXT("ImpactBrick"),TEXT("ImpactWood"),TEXT("ImpactMetal"),TEXT("ImpactGlass"),TEXT("ImpactAsphalt"),TEXT("ImpactSnow"),TEXT("ImpactIce")};
	float J(float A,float B){return FMath::FRandRange(A,B);}
	FVector Outside(FVector V,const FVector& N)
	{
		const float Dot=FVector::DotProduct(V,N);if(Dot<0.f)V-=2.f*Dot*N;
		return (V+N*.025f).GetSafeNormal();
	}
}

void FRobotFx::TagSurface(UPrimitiveComponent* C,const FString& Hint)
{
	if(!C)return;
	FString Name=Hint.ToLower();float Metallic=0.f;
	if(auto* M=C->GetMaterial(0))
	{
		UTexture* T=nullptr;if(M->GetTextureParameterValue(FMaterialParameterInfo(TEXT("BaseTex")),T) && T)Name+=TEXT(" ")+T->GetName().ToLower();
		M->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Metallic")),Metallic);
	}
	if(auto* S=Cast<UStaticMeshComponent>(C))if(S->GetStaticMesh())Name+=TEXT(" ")+S->GetStaticMesh()->GetName().ToLower();
	ERobotImpactSurface Surface=ERobotImpactSurface::Concrete;
	// Frostpeak's keyed surfaces first: "office" and "device" must not read as ice.
	if(Name.Contains(TEXT("fp_ice")))Surface=ERobotImpactSurface::Ice;
	else if(Name.Contains(TEXT("fp_snow")) || Name.Contains(TEXT("w_drift")))Surface=ERobotImpactSurface::Snow;
	else if(Name.Contains(TEXT("fp_rock")) || Name.Contains(TEXT("fp_concrete")))Surface=ERobotImpactSurface::Concrete;
	else if(Name.Contains(TEXT("fp_metal")))Surface=ERobotImpactSurface::Metal;
	else if(Name.Contains(TEXT("glass")))Surface=ERobotImpactSurface::Glass;
	else if(Name.Contains(TEXT("wood")) || Name.Contains(TEXT("timber")) || Name.Contains(TEXT("bark")) || Name.Contains(TEXT("trunk")) || Name.Contains(TEXT("tree")) || Name.Contains(TEXT("oak")) || Name.Contains(TEXT("birch")) || Name.Contains(TEXT("door")))Surface=ERobotImpactSurface::Wood;
	else if(Name.Contains(TEXT("asphalt")) || Hint==TEXT("street"))Surface=ERobotImpactSurface::Asphalt;
	else if(Name.Contains(TEXT("brick")) || Name.Contains(TEXT("chimney")))Surface=ERobotImpactSurface::Brick;
	else if(Metallic>=.45f || Name.Contains(TEXT("metal")) || Name.Contains(TEXT("lamppole")) || Name.Contains(TEXT("lamparm")))Surface=ERobotImpactSurface::Metal;
	else if(Name.Contains(TEXT("grass")) || Name.Contains(TEXT("dirt")) || Name.Contains(TEXT("soil")) || Name.Contains(TEXT("sand")) || Name.Contains(TEXT("field")) || Name.Contains(TEXT("v_bed")) || Name.Contains(TEXT("v_island")) || Name.Contains(TEXT("shoulder")) || Name.Contains(TEXT("hay")) || Name.Contains(TEXT("hedge")) || Name.Contains(TEXT("leaves")))Surface=ERobotImpactSurface::Soil;
	C->ComponentTags.AddUnique(SurfaceTags[int32(Surface)]);
	// How soil holds a foot (FRobotTread::FootingAt): loose sand and churned mud give more than turf.
	if(Surface==ERobotImpactSurface::Soil)
	{
		if(Name.Contains(TEXT("sand")) || Name.Contains(TEXT("dune")))C->ComponentTags.AddUnique(TEXT("FootSand"));
		else if(Name.Contains(TEXT("mud")) || Name.Contains(TEXT("v_bed")) || Name.Contains(TEXT("v_dirt")) || Name.Contains(TEXT("ploughed")))C->ComponentTags.AddUnique(TEXT("FootMud"));
	}
	// These authored road/lawn/pavement overlays were decorative. Query collision
	// lets bullets strike their visible surface without changing robot movement.
	if(Name.Contains(TEXT("asphalt")) || Name.Contains(TEXT("paving")) || Name.Contains(TEXT("grass")) || Name.Contains(TEXT("v_dirt")) || Name.Contains(TEXT("shoulder")) || Name.Contains(TEXT("v_bed")) || Name.Contains(TEXT("v_island")))C->ComponentTags.AddUnique(TEXT("ImpactGroundLayer"));
}

ERobotImpactSurface FRobotFx::SurfaceAt(const FHitResult& Hit)
{
	const auto* C=Hit.GetComponent();if(!C)return ERobotImpactSurface::Concrete;
	// Frostpeak's ground is one mesh of snow, ice and rock: the layout says which was struck.
	if(C->ComponentHasTag(TEXT("FrostGround")))
	{
		const float X=Hit.ImpactPoint.Y*.01f,Z=Hit.ImpactPoint.X*.01f;
		if(RobotWinter::OnIce(X,Z) || RobotWinter::OnIcefall(X,Z))return ERobotImpactSurface::Ice;
		if(RobotWinter::InAdit(FVector2D(X,Z)))return ERobotImpactSurface::Concrete;
		return Hit.ImpactNormal.Z<.74f && RobotWinter::RockDepth(X,Z)>-1.f?ERobotImpactSurface::Concrete:ERobotImpactSurface::Snow;
	}
	// Legacy metal tags are explicit overrides, except authored glass panes.
	if(C->ComponentHasTag(SurfaceTags[int32(ERobotImpactSurface::Glass)]))return ERobotImpactSurface::Glass;
	if(C->ComponentHasTag(TEXT("Metal")))return ERobotImpactSurface::Metal;
	for(int32 I=0;I<UE_ARRAY_COUNT(SurfaceTags);++I)if(C->ComponentHasTag(SurfaceTags[I]))return ERobotImpactSurface(I);
	if(C->ComponentHasTag(TEXT("Soft")))return ERobotImpactSurface::Wood;
	return Hit.ImpactNormal.Z>.7f?ERobotImpactSurface::Soil:ERobotImpactSurface::Concrete;
}

UStaticMesh* FRobotShapes::Shard()
{
	static TWeakObjectPtr<UStaticMesh> Cached;if(Cached.IsValid())return Cached.Get();
	// A faceted, asymmetric octahedron replaces repeated little perfect cubes.
	FMeshDescription D;FStaticMeshAttributes A(D);A.Register();A.GetVertexInstanceUVs().SetNumChannels(1);
	const FVector3f V[]={FVector3f(-49,1,0),FVector3f(45,-3,1),FVector3f(0,-38,0),FVector3f(10,52,0),FVector3f(-3,4,41),FVector3f(8,-3,-47)};
	FVertexID Id[6];for(int32 I=0;I<6;++I){Id[I]=D.CreateVertex();A.GetVertexPositions()[Id[I]]=V[I];}
	const int32 Faces[][3]={{4,0,2},{4,2,1},{4,1,3},{4,3,0},{5,2,0},{5,1,2},{5,3,1},{5,0,3}};
	const FPolygonGroupID Group=D.CreatePolygonGroup();A.GetPolygonGroupMaterialSlotNames()[Group]=TEXT("Fragment");
	for(const auto& Face:Faces)
	{
		int32 F[3]={Face[0],Face[1],Face[2]};FVector3f N=FVector3f::CrossProduct(V[F[1]]-V[F[0]],V[F[2]]-V[F[0]]).GetSafeNormal();
		if(FVector3f::DotProduct(N,V[F[0]]+V[F[1]]+V[F[2]])<0.f){Swap(F[1],F[2]);N=-N;}
		TArray<FVertexInstanceID> VI;for(int32 I=0;I<3;++I){const auto X=D.CreateVertexInstance(Id[F[I]]);VI.Add(X);A.GetVertexInstanceNormals()[X]=N;A.GetVertexInstanceTangents()[X]=FVector3f::CrossProduct(N,FMath::Abs(N.Z)<.9f?FVector3f(0,0,1):FVector3f(0,1,0)).GetSafeNormal();A.GetVertexInstanceBinormalSigns()[X]=1.f;A.GetVertexInstanceColors()[X]=FVector4f(1,1,1,1);A.GetVertexInstanceUVs().Set(X,0,FVector2f(I==1?1.f:0.f,I==2?1.f:0.f));}D.CreatePolygon(Group,VI);
	}
	auto* Mesh=NewObject<UStaticMesh>(GetTransientPackage());Mesh->GetStaticMaterials().Add(FStaticMaterial(FRobotShapes::Material(),TEXT("Fragment")));
	UStaticMesh::FBuildMeshDescriptionsParams Params;Params.bFastBuild=true;Params.bBuildSimpleCollision=false;Params.bCommitMeshDescription=false;Params.bMarkPackageDirty=false;
	TArray<const FMeshDescription*> Descriptions{&D};Mesh->BuildFromMeshDescriptions(Descriptions,Params);Cached=Mesh;return Mesh;
}

void FRobotFx::WorldImpact(const UObject* W,const FHitResult& Hit,const FVector& Incoming,float Damage,ERobotImpactSurface Surface,float IncomingSpeedMs)
{
	FRobotNetFxScope NetRec(W, [&]{ FRobotNetEvent E(ERobotNetEv::WorldImpact); E.SetA(Hit.ImpactPoint).SetN(Hit.ImpactNormal).SetB(Incoming.GetSafeNormal() * 1000.f).SetF(0, Damage).SetU2(uint8(Surface)); if (FMath::IsFinite(IncomingSpeedMs) && IncomingSpeedMs > 0.f) E.SetF(1, IncomingSpeedMs); return E; });
	if(Damage<=0.f || !FMath::IsFinite(Damage))return;
	auto* H=ARobotFxHost::Get(W);if(!H)return;
	const FVector N=Hit.ImpactNormal.GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector),Dir=Incoming.GetSafeNormal(UE_SMALL_NUMBER,-N),Origin=Hit.ImpactPoint+N*2.f;
	FVector Tangent=FVector::VectorPlaneProject(Dir,N).GetSafeNormal();if(Tangent.IsNearlyZero())Tangent=FVector::CrossProduct(N,FMath::Abs(N.Z)<.9f?FVector::UpVector:FVector::ForwardVector).GetSafeNormal();
	const float Cos=FMath::Clamp(-FVector::DotProduct(Dir,N),0.f,1.f),Graze=1.f-Cos*Cos;
	const FVector Axis=(N*(1.f-.82f*Graze)+Tangent*(1.5f*Graze)).GetSafeNormal();
	// Keep even the starter gun's contact legible from the battle camera. This is
	// excavated surface material, so its volume is not a second damage calculation.
	const float E=FMath::Sqrt(FMath::Clamp(Damage/24.f,.36f,2.5f)),Detail=H->FineDetail();
	if(Surface==ERobotImpactSurface::Metal)
	{
		ImpactDebris(W,Hit.ImpactPoint,Dir,N,Damage,false,false,ERobotBlastSurface::Metal,IncomingSpeedMs);
		// Dirty painted cover sheds a short oxide/paint cloud as well as sparks.
		for(int32 I=0;I<2;++I)
		{
			FRobotParticle P;P.Look=ERobotFxLook::Smoke;P.Pos=Origin+N*8.f;
			P.Vel=Outside(FMath::VRandCone(Axis,.65f),N)*J(2.f,5.f)*E;P.Drag=3.5f;P.Gravity=.4f;
			P.Size0=FVector(.2f,.16f,.13f)*E;P.Size1=FVector(.95f,.75f,.65f)*E;
			P.Color0=P.Color1=FLinearColor(.38f,.39f,.4f);P.Alpha0=.5f;P.FadeIn=.015f;P.Hold=.16f;P.Life=J(.65f,1.1f);H->Spawn(P);
		}
	}
	else
	{
		const bool Snow=Surface==ERobotImpactSurface::Snow,Ice=Surface==ERobotImpactSurface::Ice;
		const bool Soil=Surface==ERobotImpactSurface::Soil || Snow,Wood=Surface==ERobotImpactSurface::Wood,Glass=Surface==ERobotImpactSurface::Glass || Ice;
		const ERobotFxLook Look=Snow?ERobotFxLook::Snow:Ice?ERobotFxLook::Ice:Soil?ERobotFxLook::Soil:Wood?ERobotFxLook::Wood:Glass?ERobotFxLook::Glass:Surface==ERobotImpactSurface::Brick?ERobotFxLook::Brick:Surface==ERobotImpactSurface::Asphalt?ERobotFxLook::Asphalt:ERobotFxLook::Rubble;
		const int32 Count=FMath::Clamp(FMath::RoundToInt((Soil?12.f+10.f*E:9.f+11.f*E)*Detail),Soil?12:9,26);
		const int32 Large=Soil?5:3;
		for(int32 I=0;I<Count;++I)
		{
			FRobotParticle P;P.Look=Look;P.Shape=ERobotFxShape::Shard;P.Pos=Origin+N*J(.3f,1.5f);
			const FVector Spray=Outside(FMath::VRandCone(Axis,FMath::Lerp(1.05f,.28f,Graze)),N);
			P.Vel=Spray*J(I<Large?2.5f:6.f,I<Large?8.f:18.f)*E;P.Gravity=9.8f;P.Drag=I<Large?J(.15f,.5f):J(.8f,1.8f);
			P.bWorldCollision=I<Large;P.bFloor=!P.bWorldCollision;P.Restitution=Soil?.12f:Wood?.18f:.3f;P.SurfaceFriction=Soil?.42f:.65f;
			const float Size=J(I<Large?(Soil?.055f:.025f):.006f,I<Large?(Soil?.135f:.075f):.025f)*E;
			P.Size0=Wood?FVector(Size*J(2.4f,4.8f),Size*.28f,Size*.13f):FVector(Size*J(.7f,1.4f),Size*J(.5f,1.2f),Size*(Glass?.1f:J(.45f,.9f)));
			P.Size1=P.Size0*(I<Large?.95f:.65f);P.Life=I<Large?J(1.1f,1.7f):J(.4f,.8f);P.Rot=FMath::VRand().ToOrientationQuat();P.Spin=J(-24.f,24.f);H->Spawn(P);
		}
		const FLinearColor Dust=Snow?FLinearColor(.9f,.93f,.98f):Ice?FLinearColor(.78f,.9f,.95f):Soil?FLinearColor(.43f,.33f,.21f):Wood?FLinearColor(.42f,.30f,.17f):Surface==ERobotImpactSurface::Brick?FLinearColor(.49f,.25f,.15f):Surface==ERobotImpactSurface::Asphalt?FLinearColor(.22f,.215f,.2f):FLinearColor(.56f,.55f,.51f);
		const int32 Clouds=Ice?6:Glass?3:FMath::Clamp(FMath::RoundToInt((7.f+4.f*E)*Detail),6,12);
		for(int32 I=0;I<Clouds;++I)
		{
			FRobotParticle P;P.Look=ERobotFxLook::Smoke;const FVector Spray=Outside(FMath::VRandCone(Axis,FMath::Lerp(.9f,.38f,Graze)),N);
			const bool Burst=I<3;
			P.Pos=Origin+Spray*J(1.f,9.f)+N*7.f*E;P.Vel=Spray*J(Burst?3.f:1.2f,Burst?8.f:3.6f)*E;P.Drag=Burst?J(3.5f,5.5f):J(1.8f,3.f);P.Gravity=Soil?(Burst?.85f:.35f):.5f;P.WindBorne=Burst?.25f:.8f;
			const float S=E*(Glass?.4f:Wood?.8f:1.f)*J(.85f,1.3f);
			P.Size0=(Soil?FVector(.48f,.36f,.29f):FVector(.26f,.19f,.17f))*S;
			P.Size1=(Soil?FVector(J(1.8f,2.8f),J(1.3f,2.1f),J(.95f,1.65f)):FVector(J(1.1f,1.8f),J(.8f,1.3f),J(.75f,1.15f)))*S;
			P.Color0=Dust*J(.75f,.95f);P.Color1=Dust*1.05f;P.Alpha0=Glass?.24f:Wood?J(.42f,.58f):Soil?J(.7f,.88f):J(.55f,.78f);
			P.FadeIn=Burst?.008f:.09f;P.Hold=Burst?.08f:.2f;P.Life=Burst?J(.4f,.7f):J(1.15f,1.8f);H->Spawn(P);
		}
	}
	if(auto* Sc=ARobotScars::Get(W))Sc->AddSurfaceChip(Hit.GetComponent(),Hit.ImpactPoint,N,Dir,Damage,Surface);
	if(Surface!=ERobotImpactSurface::Metal && Surface!=ERobotImpactSurface::Glass && Surface!=ERobotImpactSurface::Snow && Surface!=ERobotImpactSurface::Ice)
		if(auto* Air=URobotAtmosphereSubsystem::Get(W))Air->AddCloud(ERobotAerosol::Dust,Origin+Axis*12.f,.35f+E*.22f,.4f,2.f,Axis*.35f);
}
