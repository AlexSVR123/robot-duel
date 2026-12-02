#include "RobotCityArt.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "NiagaraSystem.h"

namespace
{
	// strong references: the map swaps nothing in later, but a mesh only an instance batch uses must not be collected
	// between two matches while the map is rebuilt
	template <class T> T* ScLoad(TMap<FString, TStrongObjectPtr<T>>& Cache, const TCHAR* Folder, const FString& Name)
	{
		if (TStrongObjectPtr<T>* F = Cache.Find(Name)) return F->Get();
		T* O = LoadObject<T>(nullptr, *FString::Printf(TEXT("/Game/City/%s/%s.%s"), Folder, *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (O) Cache.Add(Name, TStrongObjectPtr<T>(O));
		return O;
	}
}

UStaticMesh* FRobotCityArt::Mesh(const TCHAR* Name)
{
	static TMap<FString, TStrongObjectPtr<UStaticMesh>> Cache;
	return ScLoad(Cache, TEXT("Meshes"), FString(TEXT("SM_SC_")) + Name);
}

UMaterialInterface* FRobotCityArt::Mat(const TCHAR* Name)
{
	static TMap<FString, TStrongObjectPtr<UMaterialInterface>> Cache;
	return ScLoad(Cache, TEXT("Materials"), FString(Name));
}

UNiagaraSystem* FRobotCityArt::Fx(const TCHAR* Name)
{
	static TMap<FString, TStrongObjectPtr<UNiagaraSystem>> Cache;
	return ScLoad(Cache, TEXT("FX"), FString(Name));
}

bool FRobotCityArt::HasArt() { return Mat(TEXT("M_SC_Ground")) != nullptr && Mesh(TEXT("BayWindow")) != nullptr; }
