#include "RobotWinterArt.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetRegistry/IAssetRegistry.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"

namespace
{
	TArray<UStaticMesh*>& WinterParts(const TCHAR* Id)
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
			TArray<UStaticMesh*> Found;
			for (const TCHAR* Root : { TEXT("/Game/Winter/Meshes/"), TEXT("/Game/Mars/Meshes/"), TEXT("/Game/Tropical/Meshes/") })
			{
				TArray<FAssetData> Assets;
				R.GetAssetsByPath(FName(*(FString(Root) + Id)), Assets, true);
				for (const FAssetData& A : Assets)
					if (A.AssetClassPath == UStaticMesh::StaticClass()->GetClassPathName())
						if (UStaticMesh* M = Cast<UStaticMesh>(A.GetAsset()))
						{
							const FString N = M->GetName();
							if (N.Contains(TEXT("LOD")) && !N.Contains(TEXT("LOD0"))) continue;
							Found.Add(M);
						}
				if (Found.Num()) break;
			}
			Found.Sort([](const UStaticMesh& A, const UStaticMesh& B) { return A.GetBounds().BoxExtent.SizeSquared() > B.GetBounds().BoxExtent.SizeSquared(); });
			for (UStaticMesh* M : Found) C.Add(M);
		}
		Out.Reset();
		for (const auto& W : C) if (W.IsValid()) Out.Add(W.Get());
		return Out;
	}
}

UStaticMesh* FRobotWinterArt::Mesh(const TCHAR* Id, int32 Index)
{
	TArray<UStaticMesh*>& P = WinterParts(Id);
	return P.Num() ? P[FMath::Abs(Index) % P.Num()] : nullptr;
}
int32 FRobotWinterArt::MeshCount(const TCHAR* Id) { return WinterParts(Id).Num(); }

UStaticMesh* FRobotWinterArt::Conifer(const TCHAR* Variant, const TCHAR* Part)
{
	const FString N = FString::Printf(TEXT("SM_FP_%s_%s"), Variant, Part);
	return LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Winter/Meshes/conifer/%s.%s"), *N, *N), nullptr, LOAD_NoWarn | LOAD_Quiet);
}

UMaterialInterface* FRobotWinterArt::Material(const TCHAR* Name)
{
	return LoadObject<UMaterialInterface>(nullptr, *FString::Printf(TEXT("/Game/Winter/Materials/%s.%s"), Name, Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
}

UMaterialParameterCollection* FRobotWinterArt::Collection()
{
	static TWeakObjectPtr<UMaterialParameterCollection> C;
	if (!C.IsValid()) C = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Winter/Materials/MPC_Frost.MPC_Frost"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	return C.Get();
}

bool FRobotWinterArt::HasArt() { return Material(TEXT("M_FP_Terrain")) != nullptr; }

void FRobotWinterArt::SetWeather(const UObject* World, float Fresh, float Storm, const FVector2D& WindUE, float WindK)
{
	UWorld* W = World ? World->GetWorld() : nullptr;
	UMaterialParameterCollection* C = Collection();
	if (!W || !C) return;
	if (UMaterialParameterCollectionInstance* I = W->GetParameterCollectionInstance(C))
	{
		I->SetScalarParameterValue(TEXT("Fresh"), Fresh);
		I->SetScalarParameterValue(TEXT("Storm"), Storm);
		I->SetScalarParameterValue(TEXT("WindX"), WindUE.X);
		I->SetScalarParameterValue(TEXT("WindY"), WindUE.Y);
		I->SetScalarParameterValue(TEXT("WindK"), WindK);
	}
}
