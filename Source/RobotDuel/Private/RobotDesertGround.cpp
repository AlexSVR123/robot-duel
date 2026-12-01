#include "RobotVillageScenery.h"
#include "RobotDesertLayout.h"
#include "RobotDesertArt.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "ProceduralMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Async/ParallelFor.h"
#include "Materials/MaterialInstanceDynamic.h"

void ARobotVillageScenery::BuildDesertTerrain(const FMapDef& Map)
{
	FRobotDesertArt::EnsureGenerated();
	// 2m collision grid in the entire play area; gradually coarser beyond the rim.
	TArray<float> Axis;
	for(float P=-184.f;P<=184.f;P+=2.f) Axis.Add(P);
	float P=184.f,Step=2.f;
	while(P<1100.f){Step*=1.14f;P+=Step;Axis.Add(P);Axis.Insert(-P,0);}
	AX.Reset();AY.Reset();for(float V:Axis){AX.Add(V*100.f);AY.Add(V*100.f);}NX=AX.Num();NY=AY.Num();HGrid.SetNum(NX*NY);
	ParallelFor(NY,[&](int32 J){for(int32 I=0;I<NX;++I)HGrid[J*NX+I]=100.f*RobotDesert::Height(AY[J]*.01f,AX[I]*.01f);});
	UMaterialInterface* M=FRobotDesertArt::Ground();
	if(auto* Pbr=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Tropical/Materials/MI_TC_Sand.MI_TC_Sand"),nullptr,LOAD_NoWarn|LOAD_Quiet))
	{
		auto* Sand=UMaterialInstanceDynamic::Create(Pbr,this);Sand->SetVectorParameterValue(TEXT("Tint"),FLinearColor(.93f,.73f,.46f));Sand->SetScalarParameterValue(TEXT("Tiling"),5.f);M=Sand;
	}
	if(!M)M=FRobotArt::Surface(this,FRobotSurface(FLinearColor(.57f,.36f,.16f),0.f,.85f));
	for(int32 J0=0;J0<NY-1;J0+=48)for(int32 I0=0;I0<NX-1;I0+=48)
	{
		const int32 J1=FMath::Min(J0+48,NY-1),I1=FMath::Min(I0+48,NX-1),W=I1-I0+1;
		TArray<FVector> V,N;TArray<int32> T;TArray<FVector2D> UV;TArray<FLinearColor> C;TArray<FProcMeshTangent> Tan;
		for(int32 J=J0;J<=J1;++J)for(int32 I=I0;I<=I1;++I){V.Add({AX[I],AY[J],Hat(I,J)});N.Add(Normal(AX[I],AY[J]));UV.Add({AX[I]*.01f,AY[J]*.01f});C.Add(FLinearColor::White);Tan.Add(FProcMeshTangent(1,0,0));}
		for(int32 J=0;J<J1-J0;++J)for(int32 I=0;I<I1-I0;++I){const int32 A=J*W+I;T.Append({A,A+W+1,A+1,A,A+W,A+W+1});}
		const float Ex=FMath::Max(0.f,FMath::Max(AX[I0],-AX[I1])),Ey=FMath::Max(0.f,FMath::Max(AY[J0],-AY[J1]));
		const bool Collide=Ex*Ex+Ey*Ey<FMath::Square((Map.Radius+40.f)*100.f);
		auto* Mesh=NewObject<UProceduralMeshComponent>(this);Mesh->SetupAttachment(RootComponent);Mesh->SetMobility(EComponentMobility::Static);Mesh->bUseAsyncCooking=false;
		Mesh->SetCollisionProfileName(Collide?UCollisionProfile::BlockAll_ProfileName:UCollisionProfile::NoCollision_ProfileName);Mesh->SetCanEverAffectNavigation(false);
		Mesh->CreateMeshSection_LinearColor(0,V,T,N,UV,C,Tan,Collide);Mesh->SetMaterial(0,M);Mesh->ComponentTags.Add(TEXT("Ground"));FRobotFx::TagSurface(Mesh,TEXT("sand dirt terrain"));Mesh->RegisterComponent();Chunks.Add(Mesh);
	}
}
