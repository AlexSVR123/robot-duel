#include "RobotMarsArt.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"

namespace
{
	TArray<UStaticMesh*>& MarsParts(const TCHAR* Id)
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
			R.GetAssetsByPath(FName(*FString::Printf(TEXT("/Game/Mars/Meshes/%s"), Id)), Assets, true);
			TArray<UStaticMesh*> Found;
			for (const FAssetData& A : Assets)
				if (A.AssetClassPath == UStaticMesh::StaticClass()->GetClassPathName())
					if (UStaticMesh* M = Cast<UStaticMesh>(A.GetAsset()))
					{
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

UStaticMesh* FRobotMarsArt::Mesh(const TCHAR* Id, int32 Index)
{
	TArray<UStaticMesh*>& P = MarsParts(Id);
	return P.Num() ? P[FMath::Abs(Index) % P.Num()] : nullptr;
}
int32 FRobotMarsArt::MeshCount(const TCHAR* Id) { return MarsParts(Id).Num(); }
UMaterialInterface* FRobotMarsArt::Material(const TCHAR* Name)
{
	return LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Mars/Materials/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
}
bool FRobotMarsArt::HasArt() { return Material(TEXT("M_MR_Terrain")) != nullptr; }
