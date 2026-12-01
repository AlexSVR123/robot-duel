#include "RobotTropicalArt.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureCube.h"
#include "Materials/MaterialInterface.h"

namespace
{
	const TCHAR* Root = TEXT("/Game/Tropical");
	TArray<UStaticMesh*>& Parts(const TCHAR* Id)
	{
		static TMap<FString, TArray<TWeakObjectPtr<UStaticMesh>>> Cache;
		static TArray<UStaticMesh*> Out;
		TArray<TWeakObjectPtr<UStaticMesh>>& C = Cache.FindOrAdd(Id);
		bool bValid = C.Num() > 0;
		for (const auto& W : C) bValid &= W.IsValid();
		if (!bValid)
		{
			C.Reset();
			IAssetRegistry& R = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
			TArray<FAssetData> Assets;
			R.GetAssetsByPath(FName(*FString::Printf(TEXT("%s/Meshes/%s"), Root, Id)), Assets, true);
			TArray<UStaticMesh*> Found;
			for (const FAssetData& A : Assets)
				if (A.AssetClassPath == UStaticMesh::StaticClass()->GetClassPathName())
					if (UStaticMesh* M = Cast<UStaticMesh>(A.GetAsset()))
					{
						// LOD duplicates exported as their own nodes: keep the full-detail one
						const FString N = M->GetName();
						if (N.Contains(TEXT("LOD")) && !N.Contains(TEXT("LOD0"))) continue;
						Found.Add(M);
					}
			Found.Sort([](const UStaticMesh& A, const UStaticMesh& B) { return A.GetBounds().BoxExtent.SizeSquared() > B.GetBounds().BoxExtent.SizeSquared(); });
			for (UStaticMesh* M : Found) C.Add(M);
		}
		Out.Reset();
		for (const auto& W : C) if (W.IsValid()) Out.Add(W.Get());
		return Out;
	}
}

UStaticMesh* FRobotTropicalArt::Mesh(const TCHAR* Id, int32 Index)
{
	TArray<UStaticMesh*>& P = Parts(Id);
	return P.Num() ? P[FMath::Abs(Index) % P.Num()] : nullptr;
}
int32 FRobotTropicalArt::MeshCount(const TCHAR* Id) { return Parts(Id).Num(); }

UMaterialInterface* FRobotTropicalArt::Material(const TCHAR* Name)
{
	return LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("%s/Materials/%s.%s"), Root, Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
}
UStaticMesh* FRobotTropicalArt::PalmTrunk() { return LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Tropical/Meshes/palm/SM_TC_PalmTrunk.SM_TC_PalmTrunk"), nullptr, LOAD_NoWarn | LOAD_Quiet); }
UStaticMesh* FRobotTropicalArt::PalmFrond() { return LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Tropical/Meshes/palm/SM_TC_PalmFrond.SM_TC_PalmFrond"), nullptr, LOAD_NoWarn | LOAD_Quiet); }
UTextureCube* FRobotTropicalArt::BeachSky() { return LoadObject<UTextureCube>(nullptr, TEXT("/Game/Tropical/HDRI/HDR_TC_Beach.HDR_TC_Beach"), nullptr, LOAD_NoWarn | LOAD_Quiet); }
bool FRobotTropicalArt::HasArt() { return Material(TEXT("M_TC_Terrain")) != nullptr; }
