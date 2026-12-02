// Editor-only: authors the Niagara system of Sunshine City's air (rd.CityFx [quit]) into /Game/City/FX.
//   NS_SC_Air   one emitter of soft sprites (M_SC_Mote), CPU simulation in world space, built from the engine's
//               Fountain template. ARobotCityAir drives it through user parameters, so one system does three jobs:
//               dust sifting down from a broken edge, water dripping from a ledge, motes drifting in the light.
//               User.Rate, Lifetime, Radius, Velocity, Acceleration, Turbulence, Color, Size (x wide, y long).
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
	template<class T> FNiagaraVariable ScFxUser(UNiagaraSystem* S, const TCHAR* Name, const FNiagaraTypeDefinition& Type, const T& Value)
	{
		FNiagaraVariable V(Type, FName(Name)); S->GetExposedParameters().AddParameter(V); S->GetExposedParameters().SetParameterData(reinterpret_cast<const uint8*>(&Value), V); return V;
	}
	void ScFxLink(UNiagaraNodeFunctionCall* Call, const FString& Input, const FNiagaraVariable& Variable)
	{
		const FNiagaraParameterHandle Alias = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(FName(*(TEXT("Module.") + Input)), FName(*Call->GetFunctionName()));
		UEdGraphPin& Pin = FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(*Call, Alias, Variable.GetType(), FGuid(), FGuid()); Pin.BreakAllPinLinks();
		TSet<FNiagaraVariableBase> Known; Known.Add(Variable); FNiagaraStackGraphUtilities::SetLinkedParameterValueForFunctionInput(Pin, Variable, Known);
	}

	bool CityAirSystem()
	{
		UNiagaraEmitter* Template = LoadObject<UNiagaraEmitter>(nullptr, TEXT("/Niagara/DefaultAssets/Templates/Emitters/Fountain.Fountain"));
		UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/City/Materials/M_SC_Mote.M_SC_Mote"));
		if (!Template || !M) { UE_LOG(LogTemp, Error, TEXT("CITY_FX needs the Fountain template and M_SC_Mote (Tools/City/import_city.py)")); return false; }
		const FString Name = TEXT("NS_SC_Air"), Path = TEXT("/Game/City/FX/") + Name;
		if (UObject* Previous = LoadObject<UObject>(nullptr, *(Path + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet)) Previous->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
		UNiagaraSystem* S = NewObject<UNiagaraSystem>(CreatePackage(*Path), *Name, RF_Public | RF_Standalone);
		UNiagaraSystemFactoryNew::InitializeSystem(S, true);
		const FBox Bounds(FVector(-4000.f), FVector(4000.f));
		const FNiagaraVariable RateV = ScFxUser(S, TEXT("User.Rate"), FNiagaraTypeDefinition::GetFloatDef(), 0.f);
		const FNiagaraVariable Velocity = ScFxUser(S, TEXT("User.Velocity"), FNiagaraTypeDefinition::GetVec3Def(), FVector3f(0.f, 0.f, -40.f));
		const FNiagaraVariable Accel = ScFxUser(S, TEXT("User.Acceleration"), FNiagaraTypeDefinition::GetVec3Def(), FVector3f(0.f, 0.f, -100.f));
		const FNiagaraVariable LifeV = ScFxUser(S, TEXT("User.Lifetime"), FNiagaraTypeDefinition::GetFloatDef(), 4.f);
		const FNiagaraVariable RadiusV = ScFxUser(S, TEXT("User.Radius"), FNiagaraTypeDefinition::GetFloatDef(), 100.f);
		const FNiagaraVariable Turbulence = ScFxUser(S, TEXT("User.Turbulence"), FNiagaraTypeDefinition::GetFloatDef(), 60.f);
		const FNiagaraVariable Color = ScFxUser(S, TEXT("User.Color"), FNiagaraTypeDefinition::GetColorDef(), FLinearColor(0.6f, 0.58f, 0.52f, 0.3f));
		const FNiagaraVariable Size = ScFxUser(S, TEXT("User.Size"), FNiagaraTypeDefinition::GetVec2Def(), FVector2f(6.f, 6.f));
		UNiagaraEmitter* Copy = DuplicateObject<UNiagaraEmitter>(Template, S, TEXT("Air"));
		FVersionedNiagaraEmitterData* Data = Copy->GetLatestEmitterData();
		Data->SimTarget = ENiagaraSimTarget::CPUSim; Data->bLocalSpace = false;
		Data->CalculateBoundsMode = ENiagaraEmitterCalculateBoundMode::Fixed; Data->FixedBounds = Bounds;
		UNiagaraGraph* Graph = CastChecked<UNiagaraScriptSource>(Data->GraphSource)->NodeGraph.Get();
		TArray<UNiagaraNodeFunctionCall*> Calls;
		for (UEdGraphNode* N : Graph->Nodes) if (UNiagaraNodeFunctionCall* C = Cast<UNiagaraNodeFunctionCall>(N)) Calls.Add(C);
		for (UNiagaraNodeFunctionCall* C : Calls)
		{
			const FString Function = C->GetFunctionName();
			if (Function == TEXT("AddVelocity")) FNiagaraStackGraphUtilities::SetModuleIsEnabled(*C, false);
			if (Function == TEXT("SpawnRate")) ScFxLink(C, TEXT("SpawnRate"), RateV);
			if (Function == TEXT("GravityForce")) ScFxLink(C, TEXT("Gravity"), Accel);
			if (Function == TEXT("InitializeParticle")) { ScFxLink(C, TEXT("Lifetime Min"), LifeV); ScFxLink(C, TEXT("Lifetime Max"), LifeV); }
			if (Function == TEXT("ShapeLocation")) ScFxLink(C, TEXT("Sphere Radius"), RadiusV);
		}
		UNiagaraNodeOutput* Spawn = Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSpawnScript);
		const TArray<FNiagaraVariable> Values = { FNiagaraVariable(FNiagaraTypeDefinition::GetVec3Def(), TEXT("Particles.Velocity")), FNiagaraVariable(FNiagaraTypeDefinition::GetVec2Def(), TEXT("Particles.SpriteSize")),
			FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Particles.Lifetime")), FNiagaraVariable(FNiagaraTypeDefinition::GetColorDef(), TEXT("Particles.Color")) };
		UNiagaraNodeAssignment* Assignment = FNiagaraStackGraphUtilities::AddParameterModuleToStack(Values, *Spawn, INDEX_NONE, { TEXT("0,0,-40"), TEXT("6,6"), TEXT("4"), TEXT("1,1,1,0.3") });
		ScFxLink(Assignment, TEXT("Particles.Velocity"), Velocity); ScFxLink(Assignment, TEXT("Particles.SpriteSize"), Size); ScFxLink(Assignment, TEXT("Particles.Lifetime"), LifeV); ScFxLink(Assignment, TEXT("Particles.Color"), Color);
		if (UNiagaraNodeOutput* Update = Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript))
			if (UNiagaraScript* Noise = LoadObject<UNiagaraScript>(nullptr, TEXT("/Niagara/Modules/Update/Forces/CurlNoiseForce.CurlNoiseForce")))
			{
				UNiagaraNodeFunctionCall* Curl = FNiagaraStackGraphUtilities::AddScriptModuleToStack(Noise, *Update, 1);
				ScFxLink(Curl, TEXT("Noise Strength"), Turbulence);
			}
		for (UNiagaraRendererProperties* R : Data->GetRenderers())
			if (UNiagaraSpriteRendererProperties* Sp = Cast<UNiagaraSpriteRendererProperties>(R))
			{
				Sp->Material = M;
				// long sprites (drips) stand along the way they fall
				Sp->Alignment = ENiagaraSpriteAlignment::VelocityAligned;
			}
		FNiagaraEditorUtilities::AddEmitterToSystem(*S, *Copy, Copy->GetExposedVersion().VersionGuid);
		S->bFixedBounds = true; S->SetFixedBounds(Bounds);
		S->RequestCompile(true); S->WaitForCompilationComplete(true, false);
		S->MarkPackageDirty(); FAssetRegistryModule::AssetCreated(S);
		FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone;
		UPackage::SavePackage(S->GetPackage(), S, *FPackageName::LongPackageNameToFilename(S->GetPackage()->GetName(), FPackageName::GetAssetPackageExtension()), Args);
		return S->IsReadyToRun();
	}

	void CityFx(const TArray<FString>& Args, UWorld*)
	{
		UE_LOG(LogTemp, Display, TEXT("CITY_FX_COMPLETE success=%d"), CityAirSystem() ? 1 : 0);
		if (Args.Contains(TEXT("quit"))) FPlatformMisc::RequestExit(false);
	}
	FAutoConsoleCommandWithWorldAndArgs CityFxCmd(TEXT("rd.CityFx"), TEXT("Author Sunshine City's dust / drip / mote Niagara system. [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CityFx));
}
#endif
