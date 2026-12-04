#include "RobotAutumnArt.h"
#include "Components/MeshComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "NiagaraSystem.h"

namespace
{
	template <class T> T* AlLoad(TMap<FString, TWeakObjectPtr<T>>& Cache, const TCHAR* Folder, const FString& Name)
	{
		if (TWeakObjectPtr<T>* F = Cache.Find(Name)) if (F->IsValid()) return F->Get();
		T* O = LoadObject<T>(nullptr, *FString::Printf(TEXT("/Game/Alesino/%s/%s.%s"), Folder, *Name, *Name), nullptr, LOAD_NoWarn | LOAD_Quiet);
		if (O) Cache.Add(Name, O);
		return O;
	}
}

UStaticMesh* FRobotAutumnArt::Mesh(const TCHAR* Name)
{
	static TMap<FString, TWeakObjectPtr<UStaticMesh>> Cache;
	return AlLoad(Cache, TEXT("Meshes"), FString(TEXT("SM_AL_")) + Name);
}

UMaterialInterface* FRobotAutumnArt::Mat(const TCHAR* Name)
{
	static TMap<FString, TWeakObjectPtr<UMaterialInterface>> Cache;
	return AlLoad(Cache, TEXT("Materials"), FString(Name));
}

UNiagaraSystem* FRobotAutumnArt::Fx(const TCHAR* Name)
{
	static TMap<FString, TWeakObjectPtr<UNiagaraSystem>> Cache;
	return AlLoad(Cache, TEXT("FX"), FString(Name));
}

UMaterialParameterCollection* FRobotAutumnArt::Collection()
{
	static TWeakObjectPtr<UMaterialParameterCollection> C;
	if (!C.IsValid()) C = LoadObject<UMaterialParameterCollection>(nullptr, TEXT("/Game/Alesino/Materials/MPC_Autumn.MPC_Autumn"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	return C.Get();
}

bool FRobotAutumnArt::HasArt() { return Mat(TEXT("M_AL_Kit")) != nullptr && Mesh(TEXT("U_WallPlain")) != nullptr; }

void FRobotAutumnArt::Slot(UMeshComponent* C, const TCHAR* SlotName, UMaterialInterface* M)
{
	if (!C || !M) return;
	const int32 I = C->GetMaterialIndex(FName(SlotName));
	if (I != INDEX_NONE) C->SetMaterial(I, M);
}

void FRobotAutumnArt::Weathering(UMeshComponent* C, float BaseZcm, float EaveZcm, float Seed01, int32 InstanceIndex)
{
	if (!C || !FMath::IsFinite(BaseZcm) || !FMath::IsFinite(EaveZcm) || EaveZcm <= BaseZcm) return;
	const float Values[] = { BaseZcm, EaveZcm, FMath::IsFinite(Seed01) ? FMath::Clamp(Seed01, 0.f, 1.f) : 0.5f, 1.f };
	if (UInstancedStaticMeshComponent* I = Cast<UInstancedStaticMeshComponent>(C))
	{
		if (InstanceIndex < 0 || InstanceIndex >= I->GetInstanceCount()) return;
		if (I->NumCustomDataFloats < 4) I->SetNumCustomDataFloats(4);
		for (int32 N = 0; N < 4; ++N) I->SetCustomDataValue(InstanceIndex, N, Values[N], N == 3);
	}
	else for (int32 N = 0; N < 4; ++N) C->SetCustomPrimitiveDataFloat(N, Values[N]);
}

void FRobotAutumnArt::SetWind(const UObject* World, const FWind& Wd)
{
	UWorld* W = World ? World->GetWorld() : nullptr;
	UMaterialParameterCollection* C = Collection();
	if (!W || !C) return;
	if (UMaterialParameterCollectionInstance* I = W->GetParameterCollectionInstance(C))
	{
		I->SetScalarParameterValue(TEXT("WindX"), Wd.Dir.X);
		I->SetScalarParameterValue(TEXT("WindY"), Wd.Dir.Y);
		I->SetScalarParameterValue(TEXT("WindBase"), Wd.Base);
		I->SetScalarParameterValue(TEXT("Clock"), Wd.Clock);
		I->SetScalarParameterValue(TEXT("GustA0"), Wd.A0);
		I->SetScalarParameterValue(TEXT("GustT0"), Wd.T0);
		I->SetScalarParameterValue(TEXT("GustD0"), Wd.D0);
		I->SetScalarParameterValue(TEXT("GustA1"), Wd.A1);
		I->SetScalarParameterValue(TEXT("GustT1"), Wd.T1);
		I->SetScalarParameterValue(TEXT("GustD1"), Wd.D1);
		I->SetScalarParameterValue(TEXT("GustSpeed"), Wd.Speed);
		I->SetScalarParameterValue(TEXT("Wet"), Wd.Wet);
	}
}
