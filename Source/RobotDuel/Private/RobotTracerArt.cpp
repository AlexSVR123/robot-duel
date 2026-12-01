#include "RobotTracerArt.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#if WITH_EDITOR
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#endif

namespace
{
const TCHAR* Package=TEXT("/Game/RobotDuel/Generated/V1/M_RD_BulletTraceV4");
#if WITH_EDITOR
template<class T>T* Node(UMaterial* M)
{auto* N=NewObject<T>(M);N->Material=M;N->UpdateMaterialExpressionGuid(true,false);N->UpdateParameterGuid(true,false);M->GetExpressionCollection().AddExpression(N);return N;}
void Generate()
{
    if(FPackageName::DoesPackageExist(Package))return;
    auto* M=NewObject<UMaterial>(CreatePackage(Package),TEXT("M_RD_BulletTraceV4"),RF_Public|RF_Standalone);
    M->BlendMode=BLEND_Translucent;M->TwoSided=true;M->SetShadingModel(MSM_Unlit);M->bEnableResponsiveAA=true;M->TranslucencyPass=MTP_AfterDOF;
    auto* UV=Node<UMaterialExpressionTextureCoordinate>(M);
    auto* C=Node<UMaterialExpressionVectorParameter>(M);C->ParameterName=TEXT("TraceColor");C->bUseCustomPrimitiveData=true;C->PrimitiveDataIndex=0;
    auto* A=Node<UMaterialExpressionScalarParameter>(M);A->ParameterName=TEXT("TraceOpacity");A->bUseCustomPrimitiveData=true;A->PrimitiveDataIndex=3;
    auto* Draw=Node<UMaterialExpressionCustom>(M);Draw->OutputType=CMOT_Float4;
    for(const auto& P:TArray<TPair<FName,UMaterialExpression*>>{{TEXT("UV"),UV},{TEXT("Tint"),C},{TEXT("Opacity"),A}})
    {FCustomInput I;I.InputName=P.Key;I.Input.Connect(0,P.Value);Draw->Inputs.Add(I);}
    Draw->Code=TEXT("float d=abs(UV.y*2.-1.);float edge=1.-smoothstep(.78,1.,d);float cap=smoothstep(0.,.12,UV.x)*(1.-smoothstep(.985,1.,UV.x));")
        TEXT("float core=1.-smoothstep(.1,.45,d);float3 warm=lerp(float3(.012,.006,.003),max(Tint.rgb,float3(.45,.16,.025))*1.65,core);")
        TEXT("warm+=float3(1.35,.95,.46)*core*pow(saturate(UV.x),4.);return float4(warm,saturate(Opacity)*edge*cap);");
    auto* RGB=Node<UMaterialExpressionComponentMask>(M);RGB->R=RGB->G=RGB->B=true;RGB->Input.Connect(0,Draw);
    auto* Alpha=Node<UMaterialExpressionComponentMask>(M);Alpha->R=Alpha->G=Alpha->B=false;Alpha->A=true;Alpha->Input.Connect(0,Draw);
    M->GetExpressionInputForProperty(MP_EmissiveColor)->Connect(0,RGB);M->GetExpressionInputForProperty(MP_Opacity)->Connect(0,Alpha);
    M->PreEditChange(nullptr);M->PostEditChange();FAssetRegistryModule::AssetCreated(M);M->GetPackage()->MarkPackageDirty();
    FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;UPackage::SavePackage(M->GetPackage(),M,*FPackageName::LongPackageNameToFilename(Package,FPackageName::GetAssetPackageExtension()),Args);
}
#endif
}
UMaterialInterface* RobotTracerArt::Material()
{
#if WITH_EDITOR
    Generate();
#endif
    static TWeakObjectPtr<UMaterialInterface> Cached;
    if(!Cached.IsValid())Cached=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/RobotDuel/Generated/V1/M_RD_BulletTraceV4.M_RD_BulletTraceV4"));
    return Cached.Get();
}
