#include "RobotArt.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	const TCHAR* CloudMaterialName = TEXT("M_RD_CloudDensityV3");
	const TCHAR* CloudTextureName = TEXT("T_RD_CloudDensityV2");
	FString CloudPath(const TCHAR* Name) { return FRobotArt::Folder() / Name; }
}

UMaterialInterface* FRobotArt::SmokeCloudMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> Cached;
	if (!Cached.IsValid()) Cached = LoadObject<UMaterialInterface>(nullptr, *(CloudPath(CloudMaterialName) + TEXT(".") + CloudMaterialName));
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
	constexpr int32 TileSize = 256, AtlasSize = TileSize * 2;
	struct FCloudLobe { FVector Center, Radii; };
	struct FCloudVolume
	{
		TArray<FCloudLobe> Lobes;
		FVector Offset;
		explicit FCloudVolume(int32 Seed)
		{
			FRandomStream Random(Seed);
			Offset = FVector(Random.FRandRange(10.f, 90.f), Random.FRandRange(10.f, 90.f), Random.FRandRange(10.f, 90.f));
			for (int32 I = 0; I < 6; ++I)
			{
				FCloudLobe L;
				L.Center = I == 0 ? FVector::ZeroVector : Random.VRand() * Random.FRandRange(0.32f, 0.57f);
				L.Radii = FVector(Random.FRandRange(0.48f, 0.72f), Random.FRandRange(0.48f, 0.72f), Random.FRandRange(0.5f, 0.8f));
				Lobes.Add(L);
			}
		}
		float Density(const FVector& P) const
		{
			const FVector Q = P + Offset;
			const FVector Warp(FMath::PerlinNoise3D(Q * 1.7f), FMath::PerlinNoise3D(Q * 1.7f + FVector(19, 7, 3)), FMath::PerlinNoise3D(Q * 1.7f + FVector(5, 23, 11)));
			const FVector W = P + Warp * 0.22f;
			float Envelope = -1.f;
			for (const FCloudLobe& L : Lobes) Envelope = FMath::Max(Envelope, 1.f - ((W - L.Center) / L.Radii).SizeSquared());
			const float Detail = FMath::PerlinNoise3D(Q * 4.2f) * 0.42f + FMath::PerlinNoise3D(Q * 9.5f) * 0.18f + FMath::PerlinNoise3D(Q * 21.f) * 0.07f;
			return FMath::Clamp((Envelope + Detail - 0.08f) * 1.7f, 0.f, 1.f);
		}
	};

	bool SaveCloudAsset(UObject* Asset)
	{
		UPackage* Package = Asset->GetPackage();
		Package->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(Asset);
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		return UPackage::SavePackage(Package, Asset, *FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), Args);
	}

	UTexture2D* MakeCloudAtlas()
	{
		const FString Path = CloudPath(CloudTextureName);
		if (FPackageName::DoesPackageExist(Path)) return LoadObject<UTexture2D>(nullptr, *(Path + TEXT(".") + CloudTextureName));
		TArray<FColor> Pixels;
		Pixels.Init(FColor::Transparent, AtlasSize * AtlasSize);
		for (int32 Variant = 0; Variant < 4; ++Variant)
		{
			FCloudVolume Volume(5849 + Variant * 173);
			for (int32 Y = 0; Y < TileSize; ++Y)
			for (int32 X = 0; X < TileSize; ++X)
			{
				// Integrate a noisy 3D volume into a soft sprite, with self-shadowed lobes.
				// Empty borders stop neighboring atlas tiles bleeding into the silhouette.
				const float Px = ((X + 0.5f) / TileSize * 2.f - 1.f) * 1.45f;
				const float Py = ((Y + 0.5f) / TileSize * 2.f - 1.f) * 1.45f;
				float Transmittance = 1.f, Light = 0.f, Coverage = 0.f;
				for (int32 Z = 0; Z < 24; ++Z)
				{
					const FVector P(Px, Py, -1.4f + (Z + 0.5f) * (2.8f / 24.f));
					const float D = Volume.Density(P);
					if (D < 0.001f) continue;
					const float A = 1.f - FMath::Exp(-D * 0.34f);
					const float Ahead = Volume.Density(P + FVector(-0.14f, -0.18f, -0.12f));
					const float Shade = FMath::Clamp(0.55f + (D - Ahead) * 1.4f, 0.25f, 1.f);
					const float Weight = Transmittance * A;
					Light += Shade * Weight;
					Coverage += Weight;
					Transmittance *= 1.f - A;
				}
				const float Shade = Coverage > 0.0001f ? Light / Coverage : 0.65f;
				FLinearColor Color(Shade, Shade, Shade, Coverage);
				Pixels[((Variant / 2) * TileSize + Y) * AtlasSize + (Variant % 2) * TileSize + X] = Color.ToFColor(true);
			}
		}
		UPackage* Package = CreatePackage(*Path);
		UTexture2D* Texture = NewObject<UTexture2D>(Package, CloudTextureName, RF_Public | RF_Standalone);
		Texture->Source.Init(AtlasSize, AtlasSize, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Pixels.GetData()));
		Texture->SRGB = true;
		Texture->CompressionSettings = TC_Default;
		Texture->CompressionNoAlpha = false;
		Texture->AddressX = Texture->AddressY = TA_Clamp;
		Texture->LODGroup = TEXTUREGROUP_Effects;
		Texture->PostEditChange();
		SaveCloudAsset(Texture);
		// Keep the generated density atlas available for visual inspection.
		TArray64<uint8> Png;
		FImageUtils::PNGCompressImageArray(AtlasSize, AtlasSize, Pixels, Png);
		FFileHelper::SaveArrayToFile(Png, *(FPaths::ProjectSavedDir() / TEXT("SmokeDensityAtlas.png")));
		return Texture;
	}

	template<class T> T* CloudNode(UMaterial* M)
	{
		// The editor library notifies GEditor, which is absent in standalone -game.
		// Building the expression collection directly also supports first launch there.
		auto* Node = NewObject<T>(M, NAME_None, RF_Transactional);
		Node->Material = M;
		Node->UpdateMaterialExpressionGuid(true, false);
		Node->UpdateParameterGuid(true, false);
		const int32 Index = M->GetExpressionCollection().Expressions.Num();
		Node->MaterialExpressionEditorX = -1000 + (Index % 4) * 240;
		Node->MaterialExpressionEditorY = (Index / 4) * 200;
		M->GetExpressionCollection().AddExpression(Node);
		return Node;
	}
	UMaterialExpressionScalarParameter* CloudScalar(UMaterial* M, const TCHAR* Name, int32 Index)
	{
		auto* P = CloudNode<UMaterialExpressionScalarParameter>(M);
		P->ParameterName = Name; P->bUseCustomPrimitiveData = true; P->PrimitiveDataIndex = Index;
		return P;
	}
	UMaterialExpressionMultiply* CloudMultiply(UMaterial* M, UMaterialExpression* A, UMaterialExpression* B)
	{
		auto* P = CloudNode<UMaterialExpressionMultiply>(M); P->A.Connect(0, A); P->B.Connect(0, B); return P;
	}
	void MakeCloudMaterial(UTexture2D* Atlas)
	{
		const FString Path = CloudPath(CloudMaterialName);
		UPackage* Package = CreatePackage(*Path);
		auto* M = NewObject<UMaterial>(Package, CloudMaterialName, RF_Public | RF_Standalone);
		M->BlendMode = BLEND_Translucent;
		M->TwoSided = true;
		M->TranslucencyLightingMode = TLM_VolumetricNonDirectional;
		auto* Texture = CloudNode<UMaterialExpressionTextureObjectParameter>(M);
		Texture->ParameterName = TEXT("CloudAtlas"); Texture->Texture = Atlas;
		auto* UV = CloudNode<UMaterialExpressionTextureCoordinate>(M);
		auto* Variant = CloudScalar(M, TEXT("CloudVariant"), 4);
		auto* Age = CloudScalar(M, TEXT("CloudAge"), 5);
		auto* Phase = CloudScalar(M, TEXT("CloudPhase"), 6);
		auto* Sample = CloudNode<UMaterialExpressionCustom>(M);
		Sample->OutputType = CMOT_Float4;
		Sample->Description = TEXT("Advected, irregular density lobes");
		auto Input = [&](const TCHAR* Name, UMaterialExpression* Source)
		{
			FCustomInput I; I.InputName = Name; I.Input.Connect(0, Source); Sample->Inputs.Add(I);
		};
		Sample->Inputs.Reset();
		Input(TEXT("Cloud"), Texture); Input(TEXT("UV"), UV); Input(TEXT("Variant"), Variant); Input(TEXT("Age"), Age); Input(TEXT("Phase"), Phase);
		Sample->Code = TEXT("float2 tile = float2(fmod(floor(Variant + 0.5), 2.0), floor(Variant / 2.0));\n")
			TEXT("float2 warp = float2(sin(UV.y * 9.0 + Age * 0.9 + Phase), cos(UV.x * 8.0 - Age * 0.7 + Phase)) * 0.018;\n")
			TEXT("float2 uv = (clamp(UV + warp, 0.004, 0.996) + tile) * 0.5;\n")
			TEXT("return Texture2DSample(Cloud, CloudSampler, uv);");
		auto* RGB = CloudNode<UMaterialExpressionComponentMask>(M); RGB->R = RGB->G = RGB->B = true; RGB->A = false; RGB->Input.Connect(0, Sample);
		auto* Alpha = CloudNode<UMaterialExpressionComponentMask>(M); Alpha->R = Alpha->G = Alpha->B = false; Alpha->A = true; Alpha->Input.Connect(0, Sample);
		auto* Color = CloudNode<UMaterialExpressionVectorParameter>(M); Color->ParameterName = TEXT("FxColor"); Color->bUseCustomPrimitiveData = true; Color->PrimitiveDataIndex = 0;
		auto* Opacity = CloudScalar(M, TEXT("FxAlpha"), 3);
		auto* Shade = CloudMultiply(M, RGB, Color);
		M->GetExpressionInputForProperty(MP_BaseColor)->Connect(0, Shade);
		auto* Ambient = CloudNode<UMaterialExpressionMultiply>(M); Ambient->A.Connect(0, Shade); Ambient->ConstB = 0.12f;
		M->GetExpressionInputForProperty(MP_EmissiveColor)->Connect(0, Ambient);
		auto* Fade = CloudNode<UMaterialExpressionDepthFade>(M); Fade->FadeDistanceDefault = 65.f; Fade->InOpacity.Connect(0, CloudMultiply(M, Alpha, Opacity));
		auto* FadeDistance=CloudNode<UMaterialExpressionScalarParameter>(M);FadeDistance->ParameterName=TEXT("DepthFadeCm");FadeDistance->DefaultValue=65.f;Fade->FadeDistance.Connect(0,FadeDistance);
		M->GetExpressionInputForProperty(MP_Opacity)->Connect(0, Fade);
		M->PreEditChange(nullptr);
		M->PostEditChange();
		SaveCloudAsset(M);
	}
}

void FRobotArt::EnsureSmokeGenerated()
{
	if (FPackageName::DoesPackageExist(CloudPath(CloudMaterialName))) return;
	UE_LOG(LogTemp, Display, TEXT("Robot Duel: generating irregular smoke density art"));
	MakeCloudMaterial(MakeCloudAtlas());
}
#else
void FRobotArt::EnsureSmokeGenerated() {}
#endif
