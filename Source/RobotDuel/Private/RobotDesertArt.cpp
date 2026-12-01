// Generated physically lit sand / sandstone. World-space detail holds its scale on every mesh.
#include "RobotDesertArt.h"
#include "RobotArt.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"

namespace { FString DesertPath(const TCHAR* N){return FString(TEXT("/Game/RobotDuel/Generated/CinderwakeV2/"))+N;} }
UMaterialInterface* FRobotDesertArt::Ground(){return LoadObject<UMaterialInterface>(nullptr,*(DesertPath(TEXT("M_CW_Sand"))+TEXT(".M_CW_Sand")));}
UMaterialInterface* FRobotDesertArt::Rock(){return LoadObject<UMaterialInterface>(nullptr,*(DesertPath(TEXT("M_CW_Rock"))+TEXT(".M_CW_Rock")));}
UMaterialInterface* FRobotDesertArt::Dust(){return LoadObject<UMaterialInterface>(nullptr,*(DesertPath(TEXT("M_CW_Dust"))+TEXT(".M_CW_Dust")));}

#if WITH_EDITOR
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialExpressionConstant.h"
#include "MaterialEditingLibrary.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
namespace
{
	template<class T>T* Node(UMaterial* M){auto* E=NewObject<T>(M);E->Material=M;E->UpdateMaterialExpressionGuid(true,false);E->UpdateParameterGuid(true,false);M->GetExpressionCollection().AddExpression(E);return E;}
	void Make(const TCHAR* Name,bool Rock)
	{
		if(FPackageName::DoesPackageExist(DesertPath(Name)))return;
		UPackage* P=CreatePackage(*DesertPath(Name));
		auto* M=NewObject<UMaterial>(P,Name,RF_Public|RF_Standalone|RF_Transactional);
		M->SetUsageByFlag(MATUSAGE_InstancedStaticMeshes,true);
		auto* Pos=Node<UMaterialExpressionWorldPosition>(M);
		auto Add=[&](const FString& Code,ECustomMaterialOutputType Type,EMaterialProperty Prop)
		{
			auto* C=Node<UMaterialExpressionCustom>(M);C->Code=Code;C->OutputType=Type;C->Inputs.Reset();FCustomInput I;I.InputName=TEXT("P");I.Input.Connect(0,Pos);C->Inputs.Add(I);
			if(auto* In=M->GetExpressionInputForProperty(Prop))In->Connect(0,C);
		};
		const FString Noise=TEXT("float3 p=P*.01; float n=sin(p.x*.19+sin(p.y*.17))*sin(p.y*.23+sin(p.x*.11)); float grain=frac(sin(dot(floor(p.xy*370),float2(12.9898,78.233)))*43758.5453); ");
		if(Rock)
		{
			Add(Noise+TEXT("float strata=pow(abs(sin(p.z*5.3+p.x*.13+sin(p.y*.21)*.5)),.23); float seams=pow(saturate(sin(p.x*.8+sin(p.z*1.7))*sin(p.y*.6)),12); return lerp(float3(.19,.085,.038),float3(.43,.25,.115),strata)*(.92+.12*n+.08*grain)*(1-seams*.4);"),CMOT_Float3,MP_BaseColor);
			Add(TEXT("float3 p=P*.01;return normalize(float3(.12*sin(p.x*8+p.z*3),.12*cos(p.y*7+p.z*4),1));"),CMOT_Float3,MP_Normal);
		}
		else
		{
			Add(Noise+TEXT("float rip=sin((p.x*.83+p.y*.32)*22+sin(p.y*1.1)*1.9);float macro=sin(p.x*.023)*sin(p.y*.029);float scar=exp(-pow(p.x/31,2)-pow(p.y/65,2));return lerp(float3(.52,.32,.13),float3(.68,.47,.24),.5+.15*n+.12*macro+.045*rip+.04*grain)*(1-scar*.36);"),CMOT_Float3,MP_BaseColor);
			Add(TEXT("float3 p=P*.01;float r=cos((p.x*.83+p.y*.32)*22+sin(p.y*1.1)*1.9);float fade=1/(1+length(ddx(p.xy))*4+length(ddy(p.xy))*4);return normalize(float3(-r*.16*fade,-r*.065*fade,1));"),CMOT_Float3,MP_Normal);
		}
		auto* Rough=Node<UMaterialExpressionConstant>(M);Rough->R=Rock?.88f:.78f;if(auto* In=M->GetExpressionInputForProperty(MP_Roughness))In->Connect(0,Rough);
		M->PostEditChange();FAssetRegistryModule::AssetCreated(M);P->MarkPackageDirty();
		FSavePackageArgs A;A.TopLevelFlags=RF_Public|RF_Standalone;A.SaveFlags=SAVE_NoError;
		UPackage::SavePackage(P,M,*FPackageName::LongPackageNameToFilename(P->GetName(),FPackageName::GetAssetPackageExtension()),A);
	}
}
void FRobotDesertArt::EnsureGenerated()
{
	Make(TEXT("M_CW_Sand"),false);Make(TEXT("M_CW_Rock"),true);
	if(!FPackageName::DoesPackageExist(DesertPath(TEXT("M_CW_Dust"))))
		if(auto* Base=FRobotArt::SmokeCloudMaterial())
		{
			auto* P=CreatePackage(*DesertPath(TEXT("M_CW_Dust")));
			auto* M=DuplicateObject<UMaterial>(Base->GetMaterial(),P,TEXT("M_CW_Dust"));M->SetFlags(RF_Public|RF_Standalone);M->SetUsageByFlag(MATUSAGE_InstancedStaticMeshes,true);M->PostEditChange();
			FAssetRegistryModule::AssetCreated(M);P->MarkPackageDirty();FSavePackageArgs A;A.TopLevelFlags=RF_Public|RF_Standalone;A.SaveFlags=SAVE_NoError;
			UPackage::SavePackage(P,M,*FPackageName::LongPackageNameToFilename(P->GetName(),FPackageName::GetAssetPackageExtension()),A);
		}
}
#else
void FRobotDesertArt::EnsureGenerated(){}
#endif
