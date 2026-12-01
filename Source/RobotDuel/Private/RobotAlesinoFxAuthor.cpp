// Editor-only: authors the Niagara system of Alesino's flying leaves (rd.AlesinoFx [info] [quit]) into /Game/Alesino/FX.
//   NS_AL_Leaves   four emitters of mesh particles, one per leaf shape (birch, lime, maple, oak: SM_AL_Leaf0..3 with
//                  M_AL_LeafParticle). CPU simulation in world space; a leaf is born in a sphere, takes the wind
//                  through a drag and a steady acceleration, and is stirred by curl noise. Its tumbling, gliding,
//                  lying down on the ground and fading in and out are in the material, so nothing collides or traces.
// ARobotAutumnWind drives it through user parameters (Rate0..3, Lifetime, Radius, Velocity, Acceleration, Turbulence,
// NoiseScale, Color, Scale), so the particle budget is the wind's: rate x lifetime over a small pool of components.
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
#include "NiagaraMeshRendererProperties.h"
#include "ViewModels/Stack/NiagaraStackGraphUtilities.h"
#include "ViewModels/Stack/NiagaraParameterHandle.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInterface.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include "HAL/IConsoleManager.h"

namespace
{
	const FString AlFxFolder = TEXT("/Game/Alesino/FX/");
	void AlFxSave(UObject* Asset)
	{
		Asset->MarkPackageDirty(); FAssetRegistryModule::AssetCreated(Asset);
		FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone;
		UPackage::SavePackage(Asset->GetPackage(), Asset, *FPackageName::LongPackageNameToFilename(Asset->GetPackage()->GetName(), FPackageName::GetAssetPackageExtension()), Args);
	}
	template<class T> T* AlFxFresh(const FString& Name)
	{
		const FString Path = AlFxFolder + Name;
		if (UObject* Previous = LoadObject<UObject>(nullptr, *(Path + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet)) Previous->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
		return NewObject<T>(CreatePackage(*Path), *Name, RF_Public | RF_Standalone);
	}
	template<class T> FNiagaraVariable AlFxUser(UNiagaraSystem* S, const TCHAR* Name, const FNiagaraTypeDefinition& Type, const T& Value)
	{
		FNiagaraVariable V(Type, FName(Name)); S->GetExposedParameters().AddParameter(V); S->GetExposedParameters().SetParameterData(reinterpret_cast<const uint8*>(&Value), V); return V;
	}
	void AlFxLink(UNiagaraNodeFunctionCall* Call, const FString& Input, const FNiagaraVariable& Variable)
	{
		const FNiagaraParameterHandle Alias = FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(FName(*(TEXT("Module.") + Input)), FName(*Call->GetFunctionName()));
		UEdGraphPin& Pin = FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(*Call, Alias, Variable.GetType(), FGuid(), FGuid()); Pin.BreakAllPinLinks();
		TSet<FNiagaraVariableBase> Known; Known.Add(Variable); FNiagaraStackGraphUtilities::SetLinkedParameterValueForFunctionInput(Pin, Variable, Known);
	}
	void AlFxRapidFloat(FVersionedNiagaraEmitterData* Data, const FString& Suffix, float Value, bool bInfo)
	{
		for (UNiagaraScript* Script : { Data->EmitterSpawnScriptProps.Script, Data->EmitterUpdateScriptProps.Script, Data->SpawnScriptProps.Script, Data->UpdateScriptProps.Script })
		{
			TArray<FNiagaraVariable> Vars; Script->RapidIterationParameters.GetParameters(Vars);
			for (const FNiagaraVariable& V : Vars)
			{
				if (bInfo) UE_LOG(LogTemp, Display, TEXT("ALESINO_FX_INFO param %s (%s)"), *V.GetName().ToString(), *V.GetType().GetName());
				if (V.GetName().ToString().EndsWith(Suffix) && V.GetType() == FNiagaraTypeDefinition::GetFloatDef()) Script->RapidIterationParameters.SetParameterData(reinterpret_cast<const uint8*>(&Value), V);
			}
		}
	}

	UNiagaraSystem* LeafSystem(bool bInfo)
	{
		UNiagaraEmitter* Template = LoadObject<UNiagaraEmitter>(nullptr, TEXT("/Niagara/DefaultAssets/Templates/Emitters/Fountain.Fountain"));
		UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Alesino/Materials/M_AL_LeafParticle.M_AL_LeafParticle"));
		if (!Template || !M) { UE_LOG(LogTemp, Error, TEXT("ALESINO_FX needs the Fountain template and M_AL_LeafParticle (Tools/Alesino/import_alesino.py)")); return nullptr; }
		UNiagaraSystem* S = AlFxFresh<UNiagaraSystem>(TEXT("NS_AL_Leaves"));
		UNiagaraSystemFactoryNew::InitializeSystem(S, true);
		const FBox Bounds(FVector(-9000.f), FVector(9000.f));
		const FNiagaraVariable Velocity = AlFxUser(S, TEXT("User.Velocity"), FNiagaraTypeDefinition::GetVec3Def(), FVector3f(200.f, 0.f, -40.f));
		const FNiagaraVariable Accel = AlFxUser(S, TEXT("User.Acceleration"), FNiagaraTypeDefinition::GetVec3Def(), FVector3f(300.f, 0.f, -200.f));
		const FNiagaraVariable LifeV = AlFxUser(S, TEXT("User.Lifetime"), FNiagaraTypeDefinition::GetFloatDef(), 5.f);
		const FNiagaraVariable RadiusV = AlFxUser(S, TEXT("User.Radius"), FNiagaraTypeDefinition::GetFloatDef(), 200.f);
		const FNiagaraVariable Turbulence = AlFxUser(S, TEXT("User.Turbulence"), FNiagaraTypeDefinition::GetFloatDef(), 250.f);
		const FNiagaraVariable NoiseScale = AlFxUser(S, TEXT("User.NoiseScale"), FNiagaraTypeDefinition::GetFloatDef(), 0.004f);
		const FNiagaraVariable Color = AlFxUser(S, TEXT("User.Color"), FNiagaraTypeDefinition::GetColorDef(), FLinearColor(0.8f, 0.6f, 0.1f, 0.5f));
		const FNiagaraVariable Scale = AlFxUser(S, TEXT("User.Scale"), FNiagaraTypeDefinition::GetVec3Def(), FVector3f(1.8f, 1.8f, 1.8f));
		for (int32 E = 0; E < 4; ++E)
		{
			UStaticMesh* Mesh = LoadObject<UStaticMesh>(nullptr, *FString::Printf(TEXT("/Game/Alesino/Meshes/SM_AL_Leaf%d.SM_AL_Leaf%d"), E, E));
			if (!Mesh) { UE_LOG(LogTemp, Error, TEXT("ALESINO_FX missing SM_AL_Leaf%d (rd.AlesinoImport)"), E); return nullptr; }
			const FNiagaraVariable RateV = AlFxUser(S, *FString::Printf(TEXT("User.Rate%d"), E), FNiagaraTypeDefinition::GetFloatDef(), 0.f);
			UNiagaraEmitter* Copy = DuplicateObject<UNiagaraEmitter>(Template, S, *FString::Printf(TEXT("Leaf%d"), E));
			FVersionedNiagaraEmitterData* Data = Copy->GetLatestEmitterData();
			Data->SimTarget = ENiagaraSimTarget::CPUSim; Data->bLocalSpace = false;
			Data->CalculateBoundsMode = ENiagaraEmitterCalculateBoundMode::Fixed; Data->FixedBounds = Bounds;
			UNiagaraGraph* Graph = CastChecked<UNiagaraScriptSource>(Data->GraphSource)->NodeGraph.Get();
			TArray<UNiagaraNodeFunctionCall*> Calls;
			for (UEdGraphNode* N : Graph->Nodes) if (UNiagaraNodeFunctionCall* C = Cast<UNiagaraNodeFunctionCall>(N)) Calls.Add(C);
			for (UNiagaraNodeFunctionCall* C : Calls)
			{
				const FString Function = C->GetFunctionName();
				if (bInfo && E == 0) UE_LOG(LogTemp, Display, TEXT("ALESINO_FX_INFO module %s"), *Function);
				if (Function == TEXT("AddVelocity") || Function == TEXT("ScaleColor")) FNiagaraStackGraphUtilities::SetModuleIsEnabled(*C, false);
				if (Function == TEXT("SpawnRate")) AlFxLink(C, TEXT("SpawnRate"), RateV);
				if (Function == TEXT("GravityForce")) AlFxLink(C, TEXT("Gravity"), Accel);
				if (Function == TEXT("InitializeParticle")) { AlFxLink(C, TEXT("Lifetime Min"), LifeV); AlFxLink(C, TEXT("Lifetime Max"), LifeV); }
				if (Function == TEXT("ShapeLocation")) AlFxLink(C, TEXT("Sphere Radius"), RadiusV);
			}
			UNiagaraNodeOutput* Spawn = Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSpawnScript);
			const TArray<FNiagaraVariable> Values = { FNiagaraVariable(FNiagaraTypeDefinition::GetVec3Def(), TEXT("Particles.Velocity")), FNiagaraVariable(FNiagaraTypeDefinition::GetVec3Def(), TEXT("Particles.Scale")),
				FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(), TEXT("Particles.Lifetime")), FNiagaraVariable(FNiagaraTypeDefinition::GetColorDef(), TEXT("Particles.Color")) };
			UNiagaraNodeAssignment* Assignment = FNiagaraStackGraphUtilities::AddParameterModuleToStack(Values, *Spawn, INDEX_NONE, { TEXT("200,0,-40"), TEXT("1.8,1.8,1.8"), TEXT("5"), TEXT("1,1,1,0.5") });
			AlFxLink(Assignment, TEXT("Particles.Velocity"), Velocity); AlFxLink(Assignment, TEXT("Particles.Scale"), Scale); AlFxLink(Assignment, TEXT("Particles.Lifetime"), LifeV); AlFxLink(Assignment, TEXT("Particles.Color"), Color);
			AlFxRapidFloat(Data, TEXT("Drag.Drag"), 1.5f, bInfo && E == 0);
			if (UNiagaraNodeOutput* Update = Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript))
				if (UNiagaraScript* Noise = LoadObject<UNiagaraScript>(nullptr, TEXT("/Niagara/Modules/Update/Forces/CurlNoiseForce.CurlNoiseForce")))
				{
					UNiagaraNodeFunctionCall* Curl = FNiagaraStackGraphUtilities::AddScriptModuleToStack(Noise, *Update, 1);
					AlFxLink(Curl, TEXT("Noise Strength"), Turbulence); AlFxLink(Curl, TEXT("Noise Frequency"), NoiseScale);
				}
			// leaves are meshes, not sprites
			const FGuid Version = Copy->GetExposedVersion().VersionGuid;
			TArray<UNiagaraRendererProperties*> Old = Data->GetRenderers();
			for (UNiagaraRendererProperties* R : Old) Copy->RemoveRenderer(R, Version);
			UNiagaraMeshRendererProperties* Mr = NewObject<UNiagaraMeshRendererProperties>(Copy, NAME_None, RF_Transactional);
			Mr->Meshes.Reset();
			Mr->Meshes.AddDefaulted_GetRef().Mesh = Mesh;
			Mr->bOverrideMaterials = true;
			Mr->OverrideMaterials.Reset();
			Mr->OverrideMaterials.AddDefaulted_GetRef().ExplicitMat = M;
			Mr->FacingMode = ENiagaraMeshFacingMode::Default;
			Mr->bCastShadows = false;
			Copy->AddRenderer(Mr, Version);
			FNiagaraEditorUtilities::AddEmitterToSystem(*S, *Copy, Version);
		}
		S->bFixedBounds = true; S->SetFixedBounds(Bounds);
		// The leaves keep the wind's time. By default Niagara simulates at most 0.125 s of a frame (a project-wide
		// setting), so below eight frames a second the leaves would run slower than the trees they fly past, which
		// follow the game's clock. A fixed step of a sixtieth of a second, as many as the frame holds, never drops time.
		if (FBoolProperty* Fixed = FindFProperty<FBoolProperty>(UNiagaraSystem::StaticClass(), TEXT("bFixedTickDelta"))) Fixed->SetPropertyValue_InContainer(S, true);
		if (FFloatProperty* Step = FindFProperty<FFloatProperty>(UNiagaraSystem::StaticClass(), TEXT("FixedTickDeltaTime"))) Step->SetPropertyValue_InContainer(S, 1.f / 60.f);
		S->RequestCompile(true); S->WaitForCompilationComplete(true, false); AlFxSave(S);
		if (!S->IsReadyToRun()) { UE_LOG(LogTemp, Error, TEXT("ALESINO_FX invalid system NS_AL_Leaves")); return nullptr; }
		return S;
	}

	void AlesinoFx(const TArray<FString>& Args, UWorld*)
	{
		const bool bGood = LeafSystem(Args.Contains(TEXT("info"))) != nullptr;
		UE_LOG(LogTemp, Display, TEXT("ALESINO_FX_COMPLETE success=%d"), bGood);
		if (Args.Contains(TEXT("quit"))) FPlatformMisc::RequestExit(false);
	}
	FAutoConsoleCommandWithWorldAndArgs AlesinoFxCmd(TEXT("rd.AlesinoFx"), TEXT("Author Alesino's flying-leaf Niagara system. [info] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AlesinoFx));
}
#endif
