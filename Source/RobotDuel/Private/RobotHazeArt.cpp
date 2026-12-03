// Heat shimmer: hot air that bends the picture behind it (above a hot barrel, in front of a muzzle that has just fired).
//
// One translucent material that draws nothing itself and only refracts. The wobble comes from a few sines over the
// puff's own surface and time, so it needs no texture and its ripples grow with the puff. Each puff is a sphere: the
// bend is strongest where the sphere faces the camera and fades to nothing at its rim, so no outline shows. Custom
// primitive data 3 is the puff's strength (the effect host's FxAlpha), so one material serves every puff.
//
// Like the other generated art the asset is built by the editor the first time it is missing and is then an
// ordinary file (Content/RobotDuel/Generated/V1/M_RD_HeatHazeV1.uasset) that has to be committed to reach a packaged
// game. Until it exists HazeMaterial() is null and the effects fall back to a thin wisp of smoke.
#include "RobotArt.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "HAL/PlatformTime.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	const TCHAR* HazeName = TEXT("M_RD_HeatHazeV1");
	FString HazePath() { return FRobotArt::Folder() / HazeName; }
}

UMaterialInterface* FRobotArt::HazeMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> Cached;
	static double NextTry = 0.0;
	if (Cached.IsValid()) return Cached.Get();
	// a packaged game made before the asset was committed has none: ask the disk now and then, not for every puff
	const double Now = FPlatformTime::Seconds();
	if (Now < NextTry) return nullptr;
	NextTry = Now + 5.0;
	Cached = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, *(HazePath() + TEXT(".") + HazeName), nullptr, LOAD_NoWarn | LOAD_Quiet));
	return Cached.Get();
}

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCameraVectorWS.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	template<class T> T* HazeNode(UMaterial* M)
	{
		auto* N = NewObject<T>(M, NAME_None, RF_Transactional); N->Material = M;
		N->UpdateMaterialExpressionGuid(true, false); N->UpdateParameterGuid(true, false); M->GetExpressionCollection().AddExpression(N); return N;
	}
	UMaterialExpressionScalarParameter* HazeScalar(UMaterial* M, const TCHAR* Name, float Default)
	{
		auto* N = HazeNode<UMaterialExpressionScalarParameter>(M); N->ParameterName = Name; N->DefaultValue = Default; return N;
	}
	UMaterialExpressionCustom* HazeCode(UMaterial* M, ECustomMaterialOutputType Out, const TCHAR* Code, const TArray<TPair<FName, UMaterialExpression*>>& In)
	{
		auto* N = HazeNode<UMaterialExpressionCustom>(M); N->OutputType = Out; N->Inputs.Reset();
		for (const auto& Pair : In) { FCustomInput I; I.InputName = Pair.Key; I.Input.Connect(0, Pair.Value); N->Inputs.Add(I); }
		N->Code = Code;
		return N;
	}
}

void FRobotArt::EnsureHazeGenerated()
{
	if (FPackageName::DoesPackageExist(HazePath())) return;
	UE_LOG(LogTemp, Display, TEXT("Robot Duel: generating the heat shimmer material"));
	auto* M = NewObject<UMaterial>(CreatePackage(*HazePath()), HazeName, RF_Public | RF_Standalone);
	M->BlendMode = BLEND_Translucent; M->TwoSided = false; M->SetShadingModel(MSM_Unlit);
	M->RefractionMethod = RM_PixelNormalOffset; // the bend follows the wobbling normal below; a refraction of 1 bends nothing

	auto* Time = HazeNode<UMaterialExpressionTime>(M);
	auto* Normal = HazeNode<UMaterialExpressionVertexNormalWS>(M);
	auto* View = HazeNode<UMaterialExpressionCameraVectorWS>(M);
	auto* Strength = HazeScalar(M, TEXT("FxAlpha"), 1.f); Strength->bUseCustomPrimitiveData = true; Strength->PrimitiveDataIndex = 3;
	auto* Ior = HazeScalar(M, TEXT("HazeIor"), 1.16f);
	auto* Tint = HazeScalar(M, TEXT("HazeTint"), 0.03f);
	auto* Ripple = HazeScalar(M, TEXT("HazeRipple"), 7.f); // about two ripples across the puff
	auto* Speed = HazeScalar(M, TEXT("HazeSpeed"), 5.f);

	// hot air rises: the pattern runs upward and never repeats exactly
	auto* Wobble = HazeCode(M, CMOT_Float3,
		TEXT("float3 p = normalize(N) * Ripple; float t = Clock * Speed;\n")
		TEXT("float a = sin(p.x * 1.7 + p.z * 2.3 - t) + sin(p.y * 2.1 - p.z * 1.3 - t * 1.31);\n")
		TEXT("float b = cos(p.y * 1.9 + p.z * 2.9 - t * 0.83) + cos(p.x * 2.3 - p.z * 1.7 - t * 1.17);\n")
		TEXT("return normalize(float3(a, b, 4.0));"),
		{ { TEXT("N"), Normal }, { TEXT("Clock"), Time }, { TEXT("Ripple"), Ripple }, { TEXT("Speed"), Speed } });
	M->GetExpressionInputForProperty(MP_Normal)->Connect(0, Wobble);

	// 1 in the middle of the puff as the camera sees it, 0 at its rim
	const TCHAR* Facing = TEXT("float f = saturate(dot(normalize(N), normalize(V))); f = f * f * (3.0 - 2.0 * f);\n");
	auto* Bend = HazeCode(M, CMOT_Float1, *(FString(Facing) + TEXT("return lerp(1.0, Ior, f * saturate(A));")),
		{ { TEXT("N"), Normal }, { TEXT("V"), View }, { TEXT("A"), Strength }, { TEXT("Ior"), Ior } });
	M->GetExpressionInputForProperty(MP_Refraction)->Connect(0, Bend);
	// a trace of grey so the shimmer reads as gas; the picture is otherwise only bent
	auto* Veil = HazeCode(M, CMOT_Float1, *(FString(Facing) + TEXT("return f * saturate(A) * Tint;")),
		{ { TEXT("N"), Normal }, { TEXT("V"), View }, { TEXT("A"), Strength }, { TEXT("Tint"), Tint } });
	M->GetExpressionInputForProperty(MP_Opacity)->Connect(0, Veil);

	M->PreEditChange(nullptr); M->PostEditChange();
	auto* Package = M->GetPackage(); Package->MarkPackageDirty(); FAssetRegistryModule::AssetCreated(M);
	FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone;
	UPackage::SavePackage(Package, M, *FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), Args);
}
#else
void FRobotArt::EnsureHazeGenerated() {}
#endif
