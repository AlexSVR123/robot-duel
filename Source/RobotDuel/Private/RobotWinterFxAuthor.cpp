// Editor-only: authors the Frostpeak storm's Niagara systems (rd.FrostFxAuthor [quit]) into /Game/Winter/FX.
//   NS_FP_Snow   wind-driven flakes: CPU sprites spawned in a sphere that follows the camera, velocity aligned
//   NS_FP_Veil   big soft veils of blown snow that give the storm its depth
// Both are driven by ARobotWeather through user parameters (SpawnRate, Velocity, Lifetime, SpriteSize, Color,
// Turbulence), so the particle budget is the weather's: rate x lifetime.
#if WITH_EDITOR
#include "NiagaraSystem.h"
#include "NiagaraEmitter.h"
#include "NiagaraScript.h"
#include "NiagaraScriptSource.h"
#include "NiagaraGraph.h"
#include "NiagaraNodeFunctionCall.h"
#include "NiagaraNodeAssignment.h"
#include "NiagaraNodeOutput.h"
#include "NiagaraSystemFactoryNew.h"
#include "NiagaraEditorUtilities.h"
#include "NiagaraSpriteRendererProperties.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "Materials/MaterialInterface.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include "HAL/IConsoleManager.h"

namespace
{
const FString FxFolder=TEXT("/Game/Winter/FX/");
void FxSave(UObject* Asset)
{
    Asset->MarkPackageDirty();FAssetRegistryModule::AssetCreated(Asset);FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;
    UPackage::SavePackage(Asset->GetPackage(),Asset,*FPackageName::LongPackageNameToFilename(Asset->GetPackage()->GetName(),FPackageName::GetAssetPackageExtension()),Args);
}
template<class T>T* FxFresh(const FString& Name)
{
    const FString Path=FxFolder+Name;
    if(auto* Previous=LoadObject<UObject>(nullptr,*(Path+TEXT(".")+Name),nullptr,LOAD_NoWarn|LOAD_Quiet))Previous->Rename(nullptr,GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional);
    return NewObject<T>(CreatePackage(*Path),*Name,RF_Public|RF_Standalone);
}
template<class T>FNiagaraVariable FxUser(UNiagaraSystem* S,const TCHAR* Name,const FNiagaraTypeDefinition& Type,const T& Value)
{
    FNiagaraVariable V(Type,FName(Name));S->GetExposedParameters().AddParameter(V);S->GetExposedParameters().SetParameterData(reinterpret_cast<const uint8*>(&Value),V);return V;
}
void FxLink(UNiagaraNodeFunctionCall* Call,const FString& Input,const FNiagaraVariable& Variable)
{
    const auto Alias=FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(FName(*(TEXT("Module.")+Input)),FName(*Call->GetFunctionName()));
    auto& Pin=FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(*Call,Alias,Variable.GetType(),FGuid(),FGuid());Pin.BreakAllPinLinks();
    TSet<FNiagaraVariableBase> Known;Known.Add(Variable);FNiagaraStackGraphUtilities::SetLinkedParameterValueForFunctionInput(Pin,Variable,Known);
}
void FxRapidFloat(FVersionedNiagaraEmitterData* Data,const FString& Suffix,float Value)
{
    for(UNiagaraScript* Script:{Data->EmitterSpawnScriptProps.Script,Data->EmitterUpdateScriptProps.Script,Data->SpawnScriptProps.Script,Data->UpdateScriptProps.Script})
    {TArray<FNiagaraVariable> Vars;Script->RapidIterationParameters.GetParameters(Vars);for(const auto& V:Vars)if(V.GetName().ToString().EndsWith(Suffix) && V.GetType()==FNiagaraTypeDefinition::GetFloatDef())Script->RapidIterationParameters.SetParameterData(reinterpret_cast<const uint8*>(&Value),V);}
}
UNiagaraSystem* SnowSystem(const FString& Name,UMaterialInterface* M,float Radius,float Size,float Rate,float Life,float Turb,bool Aligned)
{
    auto* S=FxFresh<UNiagaraSystem>(Name);UNiagaraSystemFactoryNew::InitializeSystem(S,true);
    auto* Template=LoadObject<UNiagaraEmitter>(nullptr,TEXT("/Niagara/DefaultAssets/Templates/Emitters/Fountain.Fountain"));
    if(!Template)return nullptr;
    auto* Copy=DuplicateObject<UNiagaraEmitter>(Template,S,TEXT("SnowEmitterSource"));
    auto* Data=Copy->GetLatestEmitterData();Data->SimTarget=ENiagaraSimTarget::CPUSim;Data->bLocalSpace=false;Data->FixedBounds=FBox(FVector(-Radius*2.5f),FVector(Radius*2.5f));
    const auto Velocity=FxUser(S,TEXT("User.Velocity"),FNiagaraTypeDefinition::GetVec3Def(),FVector3f(600,0,-150));
    const auto SizeV=FxUser(S,TEXT("User.SpriteSize"),FNiagaraTypeDefinition::GetVec2Def(),FVector2f(Size,Size));
    const auto LifeV=FxUser(S,TEXT("User.Lifetime"),FNiagaraTypeDefinition::GetFloatDef(),Life);
    const auto RateV=FxUser(S,TEXT("User.SpawnRate"),FNiagaraTypeDefinition::GetFloatDef(),Rate);
    const auto Accel=FxUser(S,TEXT("User.Acceleration"),FNiagaraTypeDefinition::GetVec3Def(),FVector3f(0,0,0));
    const auto Turbulence=FxUser(S,TEXT("User.Turbulence"),FNiagaraTypeDefinition::GetFloatDef(),Turb);
    const auto NoiseScale=FxUser(S,TEXT("User.NoiseScale"),FNiagaraTypeDefinition::GetFloatDef(),.0025f);
    const auto Color=FxUser(S,TEXT("User.Color"),FNiagaraTypeDefinition::GetColorDef(),FLinearColor::White);
    UNiagaraGraph* Graph=CastChecked<UNiagaraScriptSource>(Data->GraphSource)->NodeGraph.Get();
    TArray<UNiagaraNodeFunctionCall*> Calls;for(UEdGraphNode* N:Graph->Nodes)if(auto* C=Cast<UNiagaraNodeFunctionCall>(N))Calls.Add(C);
    for(auto* C:Calls)
    {
        const FString Function=C->GetFunctionName();
        if(Function==TEXT("AddVelocity") || Function==TEXT("ScaleColor"))FNiagaraStackGraphUtilities::SetModuleIsEnabled(*C,false);
        if(Function==TEXT("SpawnRate"))FxLink(C,TEXT("SpawnRate"),RateV);
        if(Function==TEXT("GravityForce"))FxLink(C,TEXT("Gravity"),Accel);
        if(Function==TEXT("InitializeParticle")){FxLink(C,TEXT("Lifetime Min"),LifeV);FxLink(C,TEXT("Lifetime Max"),LifeV);}
    }
    auto* Spawn=Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSpawnScript);
    const TArray<FNiagaraVariable> Values={FNiagaraVariable(FNiagaraTypeDefinition::GetVec3Def(),TEXT("Particles.Velocity")),FNiagaraVariable(FNiagaraTypeDefinition::GetVec2Def(),TEXT("Particles.SpriteSize")),FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(),TEXT("Particles.Lifetime")),FNiagaraVariable(FNiagaraTypeDefinition::GetColorDef(),TEXT("Particles.Color"))};
    auto* Assignment=FNiagaraStackGraphUtilities::AddParameterModuleToStack(Values,*Spawn,INDEX_NONE,{TEXT("600,0,-150"),TEXT("6,6"),TEXT("3"),TEXT("1,1,1,1")});
    FxLink(Assignment,TEXT("Particles.Velocity"),Velocity);FxLink(Assignment,TEXT("Particles.SpriteSize"),SizeV);FxLink(Assignment,TEXT("Particles.Lifetime"),LifeV);FxLink(Assignment,TEXT("Particles.Color"),Color);
    FxRapidFloat(Data,TEXT("ShapeLocation.Sphere Radius"),Radius);FxRapidFloat(Data,TEXT("Drag.Drag"),.15f);
    FxRapidFloat(Data,TEXT("InitializeParticle.Sprite Rotation Angle Min"),-180.f);FxRapidFloat(Data,TEXT("InitializeParticle.Sprite Rotation Angle Max"),180.f);
    if(auto* Update=Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript))
        if(auto* Noise=LoadObject<UNiagaraScript>(nullptr,TEXT("/Niagara/Modules/Update/Forces/CurlNoiseForce.CurlNoiseForce")))
        {
            auto* Curl=FNiagaraStackGraphUtilities::AddScriptModuleToStack(Noise,*Update,1);
            FxLink(Curl,TEXT("Noise Strength"),Turbulence);FxLink(Curl,TEXT("Noise Frequency"),NoiseScale);
        }
    for(UNiagaraRendererProperties* Renderer:Data->GetRenderers())if(auto* Sprite=Cast<UNiagaraSpriteRendererProperties>(Renderer))
    {Sprite->Material=M;Sprite->FacingMode=ENiagaraSpriteFacingMode::FaceCamera;Sprite->Alignment=Aligned?ENiagaraSpriteAlignment::VelocityAligned:ENiagaraSpriteAlignment::Unaligned;}
    FNiagaraEditorUtilities::AddEmitterToSystem(*S,*Copy,Copy->GetExposedVersion().VersionGuid);
    S->bFixedBounds=true;S->SetFixedBounds(FBox(FVector(-Radius*2.5f),FVector(Radius*2.5f)));
    S->RequestCompile(true);S->WaitForCompilationComplete(true,false);FxSave(S);
    if(!S->IsReadyToRun()){UE_LOG(LogTemp,Error,TEXT("FROST_FX_AUTHOR invalid system %s"),*Name);return nullptr;}return S;
}
void FrostFxAuthor(const TArray<FString>& Args,UWorld*)
{
    auto* Flake=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Winter/Materials/M_FP_Flake.M_FP_Flake"));
    auto* Soft=LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/Winter/Materials/MI_FP_FlakeSoft.MI_FP_FlakeSoft"));
    if(!Flake || !Soft){UE_LOG(LogTemp,Error,TEXT("FROST_FX_AUTHOR needs M_FP_Flake and MI_FP_FlakeSoft (Tools/Winter/import_winter.py)"));if(Args.Contains(TEXT("quit")))FPlatformMisc::RequestExit(false);return;}
    const bool Good=SnowSystem(TEXT("NS_FP_Snow"),Flake,3200.f,6.f,240.f,3.f,900.f,true) && SnowSystem(TEXT("NS_FP_Veil"),Soft,6000.f,700.f,30.f,5.f,500.f,false);
    UE_LOG(LogTemp,Display,TEXT("FROST_FX_AUTHOR_COMPLETE success=%d"),Good);if(Args.Contains(TEXT("quit")))FPlatformMisc::RequestExit(false);
}
FAutoConsoleCommandWithWorldAndArgs FrostFxAuthorCommand(TEXT("rd.FrostFxAuthor"),TEXT("Author the Frostpeak storm's Niagara systems. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&FrostFxAuthor));
}
#endif
