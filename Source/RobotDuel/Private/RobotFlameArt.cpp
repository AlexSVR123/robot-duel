#include "RobotArt.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"

namespace
{
	const TCHAR* FlameName = TEXT("M_RD_FlowFlameV3");
	const TCHAR* AtlasName = TEXT("T_RD_TurbulentFlameV2");
	FString FlamePath(const TCHAR* Name) { return FRobotArt::Folder() / Name; }
}

UMaterialInterface* FRobotArt::FlameMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> Cached;
	if (!Cached.IsValid()) Cached = LoadObject<UMaterialInterface>(nullptr, *(FlamePath(FlameName) + TEXT(".") + FlameName));
	return Cached.Get();
}

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "ImageUtils.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionDepthFade.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	void SaveFlame(UObject* Asset)
	{
		auto* Package = Asset->GetPackage(); Package->MarkPackageDirty(); FAssetRegistryModule::AssetCreated(Asset);
		FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone;
		UPackage::SavePackage(Package, Asset, *FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), Args);
	}
	UTexture2D* MakeFlameAtlas()
	{
		const FString Path = FlamePath(AtlasName);
		if (FPackageName::DoesPackageExist(Path)) return LoadObject<UTexture2D>(nullptr, *(Path + TEXT(".") + AtlasName));
		constexpr int32 TW = 192, TH = 320, Cols = 8, Rows = 4, Width = TW * Cols, Height = TH * Rows;
		TArray<FColor> Pixels; Pixels.Init(FColor::Transparent, Width * Height);
		for (int32 Frame = 0; Frame < Cols * Rows; ++Frame)
		{
			const float Time = Frame / 32.f * 1.1f;
			for (int32 Y = 0; Y < TH; ++Y) for (int32 X = 0; X < TW; ++X)
			{
				const float U = (X + .5f) / TW, V = (Y + .5f) / TH, H = 1.f - V, Across = (U - .5f) * 2.f;
				float Density = 0.f;
				for (int32 Tongue = 0; Tongue < 3; ++Tongue)
				{
					const float Phase = Tongue * 2.31f;
					const float Top = .75f + .17f * FMath::Sin(Time * 5.f + Phase);
					const float Up = H / Top;
					if (Up >= 1.f) continue;
					const FVector Q(Across * 3.3f + Phase * 5.f, H * 5.f - Time * 5.5f, Time * .85f + 31.f);
					const float Swirl = FMath::PerlinNoise3D(Q * .7f);
					const float Fine = FMath::PerlinNoise3D(Q * 2.7f + FVector(13, 5, 19));
					const float Centre = (Tongue - 1) * .21f * (1.f - Up * .65f) + (.12f * FMath::Sin(Up * 8.f - Time * 7.f + Phase) + Swirl * .19f) * Up;
					const float Span = (.24f + .035f * FMath::Sin(Phase)) * FMath::Pow(1.f - Up, .63f) * (1.f + Swirl * .5f);
					const float Body = 1.f - FMath::Abs(Across - Centre) / FMath::Max(.014f, Span);
					const float D = FMath::Clamp((Body + Fine * (.16f + Up * .75f) + Swirl * .2f - .13f) * 2.6f, 0.f, 1.f);
					Density = FMath::Max(Density, D * (1.f-FMath::SmoothStep(.83f,1.f,Up)));
				}
				Density *= FMath::SmoothStep(0.f, .035f, H) * (1.f-FMath::SmoothStep(.94f,1.f,H));
				const FVector Eddy(Across*4.7f+17.f,H*7.2f-Time*8.f,Time*1.1f+7.f);
				const float Coarse=FMath::PerlinNoise3D(Eddy),Fine=FMath::PerlinNoise3D(Eddy*2.2f+FVector(9,3,5));
				Density=FMath::Clamp(Density*(.74f+Coarse*.5f+Fine*.25f),0.f,1.f);
				const float Heat = FMath::Clamp(Density * .62f + (1.f - H) * .25f+Coarse*.12f, 0.f, 1.f);
				FLinearColor Color = Heat < .65f ? FMath::Lerp(FLinearColor(.38f,.018f,.002f),FLinearColor(1.f,.24f,.008f),Heat/.65f)
					: FMath::Lerp(FLinearColor(1.f,.24f,.008f),FLinearColor(1.f,.7f,.22f),(Heat-.65f)/.35f);
				Color.A = FMath::Pow(Density, .8f);
				Pixels[((Frame / Cols) * TH + Y) * Width + (Frame % Cols) * TW + X] = Color.ToFColor(true);
			}
		}
		auto* Texture = NewObject<UTexture2D>(CreatePackage(*Path), AtlasName, RF_Public | RF_Standalone);
		Texture->Source.Init(Width, Height, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels.GetData()));
		Texture->SRGB = true; Texture->CompressionNoAlpha = false; Texture->AddressX = Texture->AddressY = TA_Clamp;
		Texture->LODGroup = TEXTUREGROUP_Effects; Texture->PostEditChange(); SaveFlame(Texture);
		TArray64<uint8> Png; FImageUtils::PNGCompressImageArray(Width, Height, Pixels, Png);
		FFileHelper::SaveArrayToFile(Png, *(FPaths::ProjectSavedDir() / TEXT("FlameAtlas.png")));
		return Texture;
	}
	template<class T> T* FlameNode(UMaterial* M)
	{
		auto* N = NewObject<T>(M, NAME_None, RF_Transactional); N->Material = M;
		N->UpdateMaterialExpressionGuid(true,false); N->UpdateParameterGuid(true,false); M->GetExpressionCollection().AddExpression(N); return N;
	}
	UMaterialExpressionScalarParameter* FlameScalar(UMaterial* M,const TCHAR* Name,int32 Index)
	{
		auto* N=FlameNode<UMaterialExpressionScalarParameter>(M);N->ParameterName=Name;N->bUseCustomPrimitiveData=true;N->PrimitiveDataIndex=Index;return N;
	}
	UMaterialExpressionMultiply* FlameMul(UMaterial* M,UMaterialExpression* A,UMaterialExpression* B)
	{
		auto* N=FlameNode<UMaterialExpressionMultiply>(M);N->A.Connect(0,A);N->B.Connect(0,B);return N;
	}
}

void FRobotArt::EnsureFlameGenerated()
{
	if (FPackageName::DoesPackageExist(FlamePath(FlameName))) return;
	UE_LOG(LogTemp,Display,TEXT("Robot Duel: generating turbulent flame flipbook art"));
	auto* Atlas=MakeFlameAtlas();auto* M=NewObject<UMaterial>(CreatePackage(*FlamePath(FlameName)),FlameName,RF_Public|RF_Standalone);
	M->BlendMode=BLEND_Translucent;M->TwoSided=true;M->SetShadingModel(MSM_Unlit);M->bEnableResponsiveAA=true;
	auto* Texture=FlameNode<UMaterialExpressionTextureObjectParameter>(M);Texture->ParameterName=TEXT("FlameAtlas");Texture->Texture=Atlas;
	auto* UV=FlameNode<UMaterialExpressionTextureCoordinate>(M);
	auto* Frame=FlameScalar(M,TEXT("FlameOffset"),4);auto* Age=FlameScalar(M,TEXT("FlameAge"),5);
	auto* Sample=FlameNode<UMaterialExpressionCustom>(M);Sample->OutputType=CMOT_Float4;Sample->Inputs.Reset();
	for(const auto& Pair:TArray<TPair<FName,UMaterialExpression*>>{{TEXT("Atlas"),Texture},{TEXT("UV"),UV},{TEXT("Offset"),Frame},{TEXT("Age"),Age}})
	{FCustomInput I;I.InputName=Pair.Key;I.Input.Connect(0,Pair.Value);Sample->Inputs.Add(I);}
	Sample->Code=TEXT("float frame=Offset+Age*29.0; float a=fmod(floor(frame),32.0);float b=fmod(a+1.0,32.0);\n")
		TEXT("float2 uv=clamp(UV,float2(.005,.004),float2(.995,.996));float2 ta=float2(fmod(a,8.0),floor(a/8.0));float2 tb=float2(fmod(b,8.0),floor(b/8.0));\n")
		TEXT("return lerp(Texture2DSample(Atlas,AtlasSampler,(uv+ta)/float2(8.0,4.0)),Texture2DSample(Atlas,AtlasSampler,(uv+tb)/float2(8.0,4.0)),frac(frame));");
	auto* RGB=FlameNode<UMaterialExpressionComponentMask>(M);RGB->R=RGB->G=RGB->B=true;RGB->A=false;RGB->Input.Connect(0,Sample);
	auto* Alpha=FlameNode<UMaterialExpressionComponentMask>(M);Alpha->R=Alpha->G=Alpha->B=false;Alpha->A=true;Alpha->Input.Connect(0,Sample);
	auto* Color=FlameNode<UMaterialExpressionVectorParameter>(M);Color->ParameterName=TEXT("FxColor");Color->bUseCustomPrimitiveData=true;Color->PrimitiveDataIndex=0;
	M->GetExpressionInputForProperty(MP_EmissiveColor)->Connect(0,FlameMul(M,RGB,Color));
	auto* Fade=FlameNode<UMaterialExpressionDepthFade>(M);Fade->FadeDistanceDefault=12.f;Fade->InOpacity.Connect(0,FlameMul(M,Alpha,FlameScalar(M,TEXT("FxAlpha"),3)));
	M->GetExpressionInputForProperty(MP_Opacity)->Connect(0,Fade);
	// Quadratic tip displacement leaves the source edge fixed to the surface.
	// World-space flow makes the upper flame curl backwards independently of camera angle.
	auto* Bend=FlameNode<UMaterialExpressionVectorParameter>(M);Bend->ParameterName=TEXT("FlameBendCm");Bend->DefaultValue=FLinearColor::Transparent;Bend->bUseCustomPrimitiveData=true;Bend->PrimitiveDataIndex=8;
	auto* Curve=FlameNode<UMaterialExpressionCustom>(M);Curve->OutputType=CMOT_Float3;
	{FCustomInput I;I.InputName=TEXT("UV");I.Input.Connect(0,UV);Curve->Inputs.Add(I);}
	{FCustomInput I;I.InputName=TEXT("Bend");I.Input.Connect(0,Bend);Curve->Inputs.Add(I);}
	Curve->Code=TEXT("float h=saturate(1.0-UV.y);return Bend.xyz*h*h;");
	M->GetExpressionInputForProperty(MP_WorldPositionOffset)->Connect(0,Curve);
	M->PreEditChange(nullptr);M->PostEditChange();SaveFlame(M);
}
#else
void FRobotArt::EnsureFlameGenerated() {}
#endif
