#include "RobotEnvironmentArt.h"
#include "RobotArt.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture.h"
#include "Materials/MaterialInstanceDynamic.h"
UStaticMesh* RobotEnvironmentArt::Mesh(const TCHAR* Name)
{
	static TMap<FString,TWeakObjectPtr<UStaticMesh>> Cache;
	TWeakObjectPtr<UStaticMesh>& M=Cache.FindOrAdd(Name);
	if(!M.IsValid())M=LoadObject<UStaticMesh>(nullptr,*FString::Printf(TEXT("/Game/Environment/Meshes/%s.%s"),Name,Name),nullptr,LOAD_NoWarn|LOAD_Quiet);
	return M.Get();
}
UMaterialInterface* RobotEnvironmentArt::Surface(UObject* Owner,const TCHAR* Texture,const FLinearColor& Color,float Tiling,float Roughness)
{
	auto* Base=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Environment/Materials/M_EnvironmentSurface.M_EnvironmentSurface"),nullptr,LOAD_NoWarn|LOAD_Quiet);
	if(!Base)return FRobotArt::Surface(Owner,FRobotSurface(Color,0.f,Roughness).Detail(TEXT("Grain"),4.f,.25f));
	auto* M=UMaterialInstanceDynamic::Create(Base,Owner);M->SetVectorParameterValue(TEXT("Color"),Color);M->SetScalarParameterValue(TEXT("Tiling"),Tiling);M->SetScalarParameterValue(TEXT("Roughness"),Roughness);
	for(bool bNormal:{false,true})
	{
		const FString Name=FString(TEXT("T_"))+Texture+(bNormal?TEXT("_N"):TEXT(""));
		if(auto* T=LoadObject<UTexture>(nullptr,*FString::Printf(TEXT("/Game/Environment/Textures/%s.%s"),*Name,*Name),nullptr,LOAD_NoWarn|LOAD_Quiet))M->SetTextureParameterValue(bNormal?TEXT("NormalTex"):TEXT("BaseTex"),T);
	}
	return M;
}
