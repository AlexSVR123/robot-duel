#include "RobotWinterArt.h"
#if WITH_EDITOR
#include "Engine/StaticMesh.h"
#include "StaticMeshCompiler.h"
#include "StaticMeshAttributes.h"
#include "MeshDescription.h"
#include "HAL/IConsoleManager.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "Materials/Material.h"
#include "ShaderCompiler.h"
namespace {
void Author(const TArray<FString>& Args,UWorld*) {
 int32 Saved=0,Failed=0;
 const TCHAR* Variants[]={TEXT("spruce_a"),TEXT("spruce_b"),TEXT("spruce_c"),TEXT("spruce_y"),TEXT("pine_a"),TEXT("pine_b"),TEXT("spruce_far"),TEXT("snag")};
 const TCHAR* Parts[]={TEXT("trunk"),TEXT("needles"),TEXT("snow")};
 for(const TCHAR* V:Variants)for(const TCHAR* P:Parts){
  auto* SM=FRobotWinterArt::Conifer(V,P);if(!SM)continue;
  FMeshDescription* MD=SM->GetMeshDescription(0);if(!MD){++Failed;continue;}
  const int32 Tris=MD->Triangles().Num();if(Tris<1)continue;
  if(FString(V)==TEXT("pine_a") && FString(P)==TEXT("needles")){
   FStaticMeshAttributes Attr(*MD);auto UV=Attr.GetVertexInstanceUVs();float Lo=1.f,Hi=0.f;for(auto I:MD->VertexInstances().GetElementIDs()){Lo=FMath::Min(Lo,UV.Get(I,0).Y);Hi=FMath::Max(Hi,UV.Get(I,0).Y);}
   const bool Ok=Lo>=-.001f && Hi<=.501f;UE_LOG(LogTemp,Display,TEXT("FROST_PRO_UV %s pine_needle_v=%.3f..%.3f expected_atlas=0..0.5"),Ok?TEXT("PASS"):TEXT("FAIL"),Lo,Hi);if(!Ok)++Failed;
  }
  const int32 Count=Tris>=300?4:2;SM->Modify();SM->SetNumSourceModels(Count);SM->SetAutoComputeLODScreenSize(false);
  const float Fractions[]={1.f,.62f,.28f,.10f},Screens[]={1.f,.28f,.12f,.045f};
  for(int32 I=0;I<Count;++I){auto& M=SM->GetSourceModel(I);M.ReductionSettings.BaseLODModel=0;M.ReductionSettings.PercentTriangles=Fractions[I];M.ScreenSize.Default=Screens[I];M.BuildSettings.bGenerateLightmapUVs=false;}
  SM->Build(true);FStaticMeshCompilingManager::Get().FinishAllCompilation();SM->MarkPackageDirty();
  UPackage* Package=SM->GetOutermost();const FString Path=FPackageName::LongPackageNameToFilename(Package->GetName(),FPackageName::GetAssetPackageExtension());FSavePackageArgs A;A.TopLevelFlags=RF_Public|RF_Standalone;A.SaveFlags=SAVE_NoError;
  const bool Ok=UPackage::SavePackage(Package,SM,*Path,A);Ok?++Saved:++Failed;
  UE_LOG(LogTemp,Display,TEXT("FROST_PRO_LOD %s %s source_triangles=%d lods=%d"),Ok?TEXT("PASS"):TEXT("FAIL"),*SM->GetName(),Tris,Count);
 }
 if(GShaderCompilingManager)GShaderCompilingManager->FinishAllCompilation();
 UE_LOG(LogTemp,Display,TEXT("FROST_PRO_AUTHOR_COMPLETE saved=%d failed=%d"),Saved,Failed);
 if(Args.Contains(TEXT("quit")))FPlatformMisc::RequestExit(false);
}
FAutoConsoleCommandWithWorldAndArgs Cmd(TEXT("rd.WinterPolishAuthor"),TEXT("Build and save winter tree LODs; verify atlas coordinates. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Author));
}
#endif
