// Hot metal: the glow of a gun barrel that has been fired until it overheats.
//
// One additive material that is laid over a gun's own model as its overlay material (the engine draws the mesh a
// second time with it), so the glow follows the real shape of the barrel and needs no extra geometry. It only
// lights the front of the gun: nothing behind HotFrom, full strength at HotTo, both measured along the gun in the
// model's own units, so the breech stays dark while the muzzle glows. HotColor is the colour times the brightness;
// RobotGunFeel.cpp sets all three per gun.
//
// Like the other generated art the asset is built by the editor the first time it is missing and is then an
// ordinary file (Content/RobotDuel/Generated/V1/M_RD_HotMetalV1.uasset). Until it exists HotMetalMaterial() is null
// and barrels simply do not glow.
#include "RobotArt.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "HAL/PlatformTime.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	const TCHAR* HotName = TEXT("M_RD_HotMetalV1");
	FString HotPath() { return FRobotArt::Folder() / HotName; }
}

UMaterialInterface* FRobotArt::HotMetalMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> Cached;
	static double NextTry = 0.0;
	if (Cached.IsValid()) return Cached.Get();
	// a packaged game made before the asset existed has none: ask the disk now and then, not for every hot gun
	const double Now = FPlatformTime::Seconds();
	if (Now < NextTry) return nullptr;
	NextTry = Now + 5.0;
	Cached = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, *(HotPath() + TEXT(".") + HotName), nullptr, LOAD_NoWarn | LOAD_Quiet));
	return Cached.Get();
}

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTransformPosition.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	template<class T> T* HotNode(UMaterial* M)
	{
		auto* N = NewObject<T>(M, NAME_None, RF_Transactional); N->Material = M;
		N->UpdateMaterialExpressionGuid(true, false); N->UpdateParameterGuid(true, false); M->GetExpressionCollection().AddExpression(N); return N;
	}
}

void FRobotArt::EnsureHotMetalGenerated()
{
	if (FPackageName::DoesPackageExist(HotPath())) return;
	UE_LOG(LogTemp, Display, TEXT("Robot Duel: generating the hot metal material"));
	auto* M = NewObject<UMaterial>(CreatePackage(*HotPath()), HotName, RF_Public | RF_Standalone);
	M->BlendMode = BLEND_Additive; M->TwoSided = false; M->SetShadingModel(MSM_Unlit);

	// where this pixel sits along the gun, in the model's own space
	auto* World = HotNode<UMaterialExpressionWorldPosition>(M);
	auto* Local = HotNode<UMaterialExpressionTransformPosition>(M);
	Local->TransformSourceType = TRANSFORMPOSSOURCE_World; Local->TransformType = TRANSFORMPOSSOURCE_Local;
	Local->Input.Connect(0, World);
	auto* From = HotNode<UMaterialExpressionScalarParameter>(M); From->ParameterName = TEXT("HotFrom"); From->DefaultValue = 80.f;
	auto* To = HotNode<UMaterialExpressionScalarParameter>(M); To->ParameterName = TEXT("HotTo"); To->DefaultValue = 180.f;
	auto* Color = HotNode<UMaterialExpressionVectorParameter>(M); Color->ParameterName = TEXT("HotColor"); Color->DefaultValue = FLinearColor(0.f, 0.f, 0.f, 1.f);

	auto* Glow = HotNode<UMaterialExpressionCustom>(M);
	Glow->OutputType = CMOT_Float3; Glow->Inputs.Reset();
	auto Feed = [Glow](const TCHAR* Pin, UMaterialExpression* Node) { FCustomInput I; I.InputName = Pin; I.Input.Connect(0, Node); Glow->Inputs.Add(I); };
	Feed(TEXT("P"), Local); Feed(TEXT("From"), From); Feed(TEXT("To"), To); Feed(TEXT("Col"), Color);
	// metal conducts: the heat fades evenly back from the muzzle, a little faster near the cold end
	Glow->Code = TEXT("float t = saturate((P.x - From) / max(1.0, To - From)); t = t * t * (3.0 - 2.0 * t);\nreturn Col.rgb * t;");
	M->GetExpressionInputForProperty(MP_EmissiveColor)->Connect(0, Glow);

	M->PreEditChange(nullptr); M->PostEditChange();
	auto* Package = M->GetPackage(); Package->MarkPackageDirty(); FAssetRegistryModule::AssetCreated(M);
	FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone;
	UPackage::SavePackage(Package, M, *FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), Args);
}
#else
void FRobotArt::EnsureHotMetalGenerated() {}
#endif
