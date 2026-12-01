// Editor-only inspection/authoring tools. Game damage and networking do not use these.
#if WITH_EDITOR
#include "NiagaraSystem.h"
#include "NiagaraComponent.h"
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
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionParticleRelativeTime.h"
#include "Materials/MaterialExpressionParticleRandom.h"
#include "Materials/MaterialExpressionParticleColor.h"
#include "Materials/MaterialExpressionComponentMask.h"
#include "Materials/MaterialExpressionDepthFade.h"
#include "Engine/Texture2D.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Misc/PackageName.h"
#include "UObject/SavePackage.h"
#include "NiagaraRendererProperties.h"
#include "HAL/IConsoleManager.h"
#include "Misc/Paths.h"
#include "Misc/FileHelper.h"
#include "UObject/UnrealType.h"
#include "RobotTracerArt.h"

namespace
{
const FString Folder=TEXT("/Game/RobotDuel/NiagaraFire/");
void Save(UObject* Asset)
{
    Asset->MarkPackageDirty();FAssetRegistryModule::AssetCreated(Asset);FSavePackageArgs Args;Args.TopLevelFlags=RF_Public|RF_Standalone;
    UPackage::SavePackage(Asset->GetPackage(),Asset,*FPackageName::LongPackageNameToFilename(Asset->GetPackage()->GetName(),FPackageName::GetAssetPackageExtension()),Args);
}
template<class T>T* Fresh(const FString& Name)
{
    const FString Path=Folder+Name;
    if(auto* Previous=LoadObject<UObject>(nullptr,*(Path+TEXT(".")+Name),nullptr,LOAD_NoWarn|LOAD_Quiet))Previous->Rename(nullptr,GetTransientPackage(),REN_DontCreateRedirectors|REN_NonTransactional);
    return NewObject<T>(CreatePackage(*Path),*Name,RF_Public|RF_Standalone);
}
template<class T>T* Node(UMaterial* M)
{auto* N=NewObject<T>(M);N->Material=M;N->UpdateMaterialExpressionGuid(true,false);N->UpdateParameterGuid(true,false);M->GetExpressionCollection().AddExpression(N);return N;}
UTexture2D* TightAtlas(UTexture2D* Source,const FString& Name)
{
    TArray64<uint8> Bytes;if(Source->Source.GetFormat()!=TSF_RGBA16F || !Source->Source.GetMipData(Bytes,0))return Source;
    const int32 Sheet=Source->Source.GetSizeX(),Size=Sheet/8;const auto* Pixels=reinterpret_cast<const FFloat16Color*>(Bytes.GetData());
    int32 MinX=Size,MinY=Size,MaxX=-1,MaxY=-1;
    for(int32 F=0;F<64;++F)for(int32 Y=0;Y<Size;++Y)for(int32 X=0;X<Size;++X)
    {
        const auto& P=Pixels[((F/8)*Size+Y)*Sheet+(F%8)*Size+X];
        if(FMath::Max3(float(P.R),float(P.G),float(P.B))>.015f && float(P.A)>.005f){MinX=FMath::Min(MinX,X);MaxX=FMath::Max(MaxX,X);MinY=FMath::Min(MinY,Y);MaxY=FMath::Max(MaxY,Y);}
    }
    if(MaxX<MinX)return Source;
    const float Side=FMath::Min(float(Size),FMath::Max(MaxX-MinX+1,MaxY-MinY+1)*1.12f),CX=(MinX+MaxX)*.5f,CY=(MinY+MaxY)*.5f;
    TArray<FFloat16Color> Result;Result.SetNumUninitialized(Sheet*Sheet);
    for(int32 F=0;F<64;++F)
    {
        auto Read=[&](int32 X,int32 Y){if(X<0 || Y<0 || X>=Size || Y>=Size)return FLinearColor::Transparent;const auto& P=Pixels[((F/8)*Size+Y)*Sheet+(F%8)*Size+X];return FLinearColor(float(P.R),float(P.G),float(P.B),float(P.A));};
        for(int32 Y=0;Y<Size;++Y)for(int32 X=0;X<Size;++X)
        {
            const float SX=CX+((X+.5f)/Size-.5f)*Side,SY=CY+((Y+.5f)/Size-.5f)*Side;const int32 IX=FMath::FloorToInt(SX),IY=FMath::FloorToInt(SY);
            const auto C=FMath::Lerp(FMath::Lerp(Read(IX,IY),Read(IX+1,IY),SX-IX),FMath::Lerp(Read(IX,IY+1),Read(IX+1,IY+1),SX-IX),SY-IY);
            Result[((F/8)*Size+Y)*Sheet+(F%8)*Size+X]=FFloat16Color(C);
        }
    }
    auto* Texture=Fresh<UTexture2D>(Name);Texture->Source.Init(Sheet,Sheet,1,1,TSF_RGBA16F,reinterpret_cast<const uint8*>(Result.GetData()));Texture->SRGB=false;Texture->CompressionSettings=TC_HDR;Texture->MipGenSettings=TMGS_NoMipmaps;Texture->LODGroup=TEXTUREGROUP_Effects;Texture->AddressX=Texture->AddressY=TA_Clamp;Texture->PostEditChange();Save(Texture);
    UE_LOG(LogTemp,Display,TEXT("NIAGARA_FIRE_ATLAS_CROP %s roi=(%d,%d)-(%d,%d) square=%.1f"),*Name,MinX,MinY,MaxX,MaxY,Side);return Texture;
}
UMaterial* Material(const FString& Name,UTexture2D* Atlas,bool Burst)
{
    auto* M=Fresh<UMaterial>(Name);M->BlendMode=Name.Contains(TEXT("Jet"))?BLEND_Translucent:BLEND_Additive;M->TwoSided=true;M->SetShadingModel(MSM_Unlit);M->bEnableResponsiveAA=true;
    M->SetUsageByFlag(MATUSAGE_NiagaraSprites,true);
    auto* Texture=Node<UMaterialExpressionTextureObjectParameter>(M);Texture->ParameterName=TEXT("PhysicalFireAtlas");Texture->Texture=Atlas;Texture->SamplerType=SAMPLERTYPE_LinearColor;
    auto* UV=Node<UMaterialExpressionTextureCoordinate>(M);auto* Age=Node<UMaterialExpressionParticleRelativeTime>(M);auto* Seed=Node<UMaterialExpressionParticleRandom>(M);auto* Tint=Node<UMaterialExpressionParticleColor>(M);
    auto* Sample=Node<UMaterialExpressionCustom>(M);Sample->OutputType=CMOT_Float4;
    for(const auto& P:TArray<TPair<FName,UMaterialExpression*>>{{TEXT("Atlas"),Texture},{TEXT("UV"),UV},{TEXT("Age"),Age},{TEXT("Seed"),Seed},{TEXT("Tint"),Tint}})
    {FCustomInput I;I.InputName=P.Key;I.Input.Connect(0,P.Value);Sample->Inputs.Add(I);}
    {FCustomInput I;I.InputName=TEXT("TintAlpha");I.Input.Connect(4,Tint);Sample->Inputs.Add(I);}
    Sample->Code=(Burst?TEXT("float frame=saturate(Age*(.88+Seed*.2))*63.;"):TEXT("float frame=fmod(Seed*64.+Age*55.,64.);"))+
        FString(TEXT("float a=floor(frame),b=fmod(a+1.,64.);float2 uv=clamp(UV,.004,.996);float2 ta=float2(fmod(a,8.),floor(a/8.)),tb=float2(fmod(b,8.),floor(b/8.));"))+
        TEXT("float4 c=lerp(Texture2DSample(Atlas,AtlasSampler,(uv+ta)/8.),Texture2DSample(Atlas,AtlasSampler,(uv+tb)/8.),frac(frame));")+
        TEXT("float raw=max(0.,max(c.r,max(c.g,c.b)));float radiance=log2(1.+raw*.05)*1.4;float heat=saturate(radiance*.16);float3 blackbody=lerp(float3(1.,.16,.008),float3(1.,.86,.4),pow(heat,1.4));c.rgb=radiance*blackbody;")+
        TEXT("float fade=smoothstep(0.,.055,Age)*(1.-smoothstep(.68,1.,Age));return float4(min(c.rgb,float3(6.,5.2,3.8))*.3*Tint.rgb,c.a*smoothstep(.15,.9,radiance)*fade*.8*TintAlpha);");
    if(Name.Contains(TEXT("Jet")))
    {
        // A dense liquid stream has a luminous continuous core. The old log-compressed
        // surface-fire shader suppressed it into a dark ribbon, regardless of particle tint.
        Sample->Code=TEXT("float frame=fmod(Seed*64.+Age*55.,64.);float a=floor(frame),b=fmod(a+1.,64.);float2 uv=clamp(UV,.004,.996);")
            TEXT("float2 ta=float2(fmod(a,8.),floor(a/8.)),tb=float2(fmod(b,8.),floor(b/8.));")
            TEXT("float4 c=lerp(Texture2DSample(Atlas,AtlasSampler,(uv+ta)/8.),Texture2DSample(Atlas,AtlasSampler,(uv+tb)/8.),frac(frame));")
            TEXT("float raw=max(c.r,max(c.g,c.b));float aging=saturate(Age*1.5);")
            TEXT("float wobble=(sin(UV.y*19.+Age*19.+Seed*31.)+.5*sin(UV.y*43.-Age*27.+Seed*53.))*.035*aging;")
            TEXT("float edge=abs(UV.x-.5+wobble);float rough=.55+.45*saturate(c.a*1.7+.35*sin(UV.y*31.+Age*23.+Seed*41.));")
            TEXT("float width=lerp(.045,.16,aging)*rough;float core=1.-smoothstep(width*.4,width,edge);")
            TEXT("float shell=(1.-smoothstep(.12+.22*aging,.23+.24*aging,edge))*c.a*saturate(raw*.7);")
            TEXT("float ends=smoothstep(0.,.12,UV.y)*(1.-smoothstep(.87,1.,UV.y));float fade=(1.-smoothstep(.82,1.,Age));")
            TEXT("float flutter=.87+.13*sin(Seed*73.+Age*23.+UV.y*27.);float heat=saturate(raw*.06);")
            TEXT("float3 fringe=lerp(float3(2.5,.22,.006),float3(9.,4.,.7),heat)*saturate(raw*.2);")
            TEXT("float hot=pow(core,3.);float3 fuel=lerp(float3(4.,.8,.025),float3(20.,14.,7.),hot);")
            TEXT("float3 rgb=fringe*.7+fuel*core*flutter;float opacity=saturate(shell*.7+core*.45);")
            TEXT("return float4(rgb*Tint.rgb,opacity*ends*fade*TintAlpha);");
    }
    auto* RGB=Node<UMaterialExpressionComponentMask>(M);RGB->R=RGB->G=RGB->B=true;RGB->Input.Connect(0,Sample);
    auto* A=Node<UMaterialExpressionComponentMask>(M);A->R=A->G=A->B=false;A->A=true;A->Input.Connect(0,Sample);
    auto* Depth=Node<UMaterialExpressionDepthFade>(M);Depth->FadeDistanceDefault=5;Depth->InOpacity.Connect(0,A);
    M->GetExpressionInputForProperty(MP_EmissiveColor)->Connect(0,RGB);M->GetExpressionInputForProperty(MP_Opacity)->Connect(0,Depth);
    M->PreEditChange(nullptr);M->PostEditChange();Save(M);return M;
}
template<class T>FNiagaraVariable User(UNiagaraSystem* S,const TCHAR* Name,const FNiagaraTypeDefinition& Type,const T& Value)
{
    FNiagaraVariable V(Type,FName(Name));S->GetExposedParameters().AddParameter(V);S->GetExposedParameters().SetParameterData(reinterpret_cast<const uint8*>(&Value),V);return V;
}
void Link(UNiagaraNodeFunctionCall* Call,const FString& Input,const FNiagaraVariable& Variable)
{
    const auto Alias=FNiagaraParameterHandle::CreateAliasedModuleParameterHandle(FName(*(TEXT("Module.")+Input)),FName(*Call->GetFunctionName()));
    auto& Pin=FNiagaraStackGraphUtilities::GetOrCreateStackFunctionInputOverridePin(*Call,Alias,Variable.GetType(),FGuid(),FGuid());Pin.BreakAllPinLinks();
    TSet<FNiagaraVariableBase> Known;Known.Add(Variable);FNiagaraStackGraphUtilities::SetLinkedParameterValueForFunctionInput(Pin,Variable,Known);
}
void RapidFloat(FVersionedNiagaraEmitterData* Data,const FString& Suffix,float Value)
{
    for(UNiagaraScript* Script:{Data->EmitterSpawnScriptProps.Script,Data->EmitterUpdateScriptProps.Script,Data->SpawnScriptProps.Script,Data->UpdateScriptProps.Script})
    {TArray<FNiagaraVariable> Vars;Script->RapidIterationParameters.GetParameters(Vars);for(const auto& V:Vars)if(V.GetName().ToString().EndsWith(Suffix) && V.GetType()==FNiagaraTypeDefinition::GetFloatDef())Script->RapidIterationParameters.SetParameterData(reinterpret_cast<const uint8*>(&Value),V);}
}
void RapidInt(FVersionedNiagaraEmitterData* Data,const FString& Suffix,int32 Value)
{
    for(UNiagaraScript* Script:{Data->EmitterSpawnScriptProps.Script,Data->EmitterUpdateScriptProps.Script,Data->SpawnScriptProps.Script,Data->UpdateScriptProps.Script})
    {TArray<FNiagaraVariable> Vars;Script->RapidIterationParameters.GetParameters(Vars);for(const auto& V:Vars)if(V.GetName().ToString().EndsWith(Suffix) && V.GetType()==FNiagaraTypeDefinition::GetIntDef())Script->RapidIterationParameters.SetParameterData(reinterpret_cast<const uint8*>(&Value),V);}
}
UNiagaraSystem* System(const FString& Name,UMaterialInterface* M,bool Burst)
{
    auto* S=Fresh<UNiagaraSystem>(Name);UNiagaraSystemFactoryNew::InitializeSystem(S,true);
    auto* Template=LoadObject<UNiagaraEmitter>(nullptr,Burst?TEXT("/Niagara/DefaultAssets/Templates/Emitters/SimpleSpriteBurst.SimpleSpriteBurst"):TEXT("/Niagara/DefaultAssets/Templates/Emitters/Fountain.Fountain"));
    if(!Template)return nullptr;
    auto* Copy=DuplicateObject<UNiagaraEmitter>(Template,S,TEXT("FireEmitterSource"));
    // This budget is roughly 3,500 live sprites at the cap. CPU simulation keeps
    // activation deterministic across editor/cooked shader caches; sprites still
    // render through Niagara's instanced renderer, with no live fluid grid.
    auto* Data=Copy->GetLatestEmitterData();Data->SimTarget=ENiagaraSimTarget::CPUSim;Data->bLocalSpace=false;Data->FixedBounds=FBox(FVector(-3500),FVector(3500));
    const auto Velocity=User(S,TEXT("User.Velocity"),FNiagaraTypeDefinition::GetVec3Def(),FVector3f(0,0,100));
    const auto Alignment=User(S,TEXT("User.Alignment"),FNiagaraTypeDefinition::GetVec3Def(),FVector3f(0,0,1));
    const auto Size=User(S,TEXT("User.SpriteSize"),FNiagaraTypeDefinition::GetVec2Def(),FVector2f(65,65));
    const auto Life=User(S,TEXT("User.Lifetime"),FNiagaraTypeDefinition::GetFloatDef(),.65f);
    const auto Rate=User(S,TEXT("User.SpawnRate"),FNiagaraTypeDefinition::GetFloatDef(),45.f);
    const auto Accel=User(S,TEXT("User.Acceleration"),FNiagaraTypeDefinition::GetVec3Def(),FVector3f(0,0,150));
    const auto Turbulence=User(S,TEXT("User.Turbulence"),FNiagaraTypeDefinition::GetFloatDef(),Name.Contains(TEXT("Jet"))?1100.f:240.f);
    const auto NoiseScale=User(S,TEXT("User.NoiseScale"),FNiagaraTypeDefinition::GetFloatDef(),.008f);
    UNiagaraGraph* Graph=CastChecked<UNiagaraScriptSource>(Data->GraphSource)->NodeGraph.Get();
    TArray<UNiagaraNodeFunctionCall*> Calls;for(UEdGraphNode* N:Graph->Nodes)if(auto* C=Cast<UNiagaraNodeFunctionCall>(N))Calls.Add(C);
    for(auto* C:Calls)
    {
        const FString Function=C->GetFunctionName();
        if(Function==TEXT("AddVelocity") || Function==TEXT("ScaleColor"))FNiagaraStackGraphUtilities::SetModuleIsEnabled(*C,false);
        if(Function==TEXT("SpawnRate"))Link(C,TEXT("SpawnRate"),Rate);
        if(Function==TEXT("GravityForce"))Link(C,TEXT("Gravity"),Accel);
        if(Function==TEXT("InitializeParticle"))
        {if(Burst)Link(C,TEXT("Lifetime"),Life);else{Link(C,TEXT("Lifetime Min"),Life);Link(C,TEXT("Lifetime Max"),Life);}}
    }
    auto* Spawn=Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleSpawnScript);
    const TArray<FNiagaraVariable> Values={FNiagaraVariable(FNiagaraTypeDefinition::GetVec3Def(),TEXT("Particles.Velocity")),FNiagaraVariable(FNiagaraTypeDefinition::GetVec2Def(),TEXT("Particles.SpriteSize")),FNiagaraVariable(FNiagaraTypeDefinition::GetFloatDef(),TEXT("Particles.Lifetime")),FNiagaraVariable(FNiagaraTypeDefinition::GetColorDef(),TEXT("Particles.Color")),FNiagaraVariable(FNiagaraTypeDefinition::GetVec3Def(),TEXT("Particles.SpriteAlignment"))};
    auto* Assignment=FNiagaraStackGraphUtilities::AddParameterModuleToStack(Values,*Spawn,INDEX_NONE,{TEXT("0,0,0"),TEXT("65,65"),TEXT(".65"),TEXT("1,1,1,1"),TEXT("0,0,1")});
    Link(Assignment,TEXT("Particles.Velocity"),Velocity);Link(Assignment,TEXT("Particles.SpriteSize"),Size);Link(Assignment,TEXT("Particles.Lifetime"),Life);
    Link(Assignment,TEXT("Particles.SpriteAlignment"),Alignment);
    const auto White=User(S,TEXT("User.Color"),FNiagaraTypeDefinition::GetColorDef(),FLinearColor::White);Link(Assignment,TEXT("Particles.Color"),White);
    RapidFloat(Data,TEXT("ShapeLocation.Sphere Radius"),5.f);RapidFloat(Data,TEXT("Drag.Drag"),.4f);
    RapidFloat(Data,TEXT("InitializeParticle.Sprite Rotation Angle Min"),-12.f);RapidFloat(Data,TEXT("InitializeParticle.Sprite Rotation Angle Max"),12.f);
    if(Burst)RapidInt(Data,TEXT("SpawnBurst_Instantaneous.Spawn Count"),6);
    if(auto* Update=Graph->FindEquivalentOutputNode(ENiagaraScriptUsage::ParticleUpdateScript))
        if(auto* Noise=LoadObject<UNiagaraScript>(nullptr,TEXT("/Niagara/Modules/Update/Forces/CurlNoiseForce.CurlNoiseForce")))
        {
            auto* Curl=FNiagaraStackGraphUtilities::AddScriptModuleToStack(Noise,*Update,1);
            Link(Curl,TEXT("Noise Strength"),Turbulence);Link(Curl,TEXT("Noise Frequency"),NoiseScale);
        }
    for(UNiagaraRendererProperties* Renderer:Data->GetRenderers())if(auto* Sprite=Cast<UNiagaraSpriteRendererProperties>(Renderer))
    {Sprite->Material=M;Sprite->FacingMode=ENiagaraSpriteFacingMode::FaceCamera;Sprite->Alignment=Name.Contains(TEXT("Surface"))?ENiagaraSpriteAlignment::CustomAlignment:Name.Contains(TEXT("Jet"))?ENiagaraSpriteAlignment::VelocityAligned:ENiagaraSpriteAlignment::Unaligned;if(Name.Contains(TEXT("Surface")))Sprite->PivotInUVSpace=FVector2D(.5,1.);}
    // This editor API also connects emitter spawn/update stages to the system
    // graph. AddEmitterHandle alone leaves those stages disconnected.
    FNiagaraEditorUtilities::AddEmitterToSystem(*S,*Copy,Copy->GetExposedVersion().VersionGuid);
    S->bFixedBounds=true;S->SetFixedBounds(FBox(FVector(-3500),FVector(3500)));
    S->RequestCompile(true);S->WaitForCompilationComplete(true,false);Save(S);
    if(!S->IsReadyToRun()){UE_LOG(LogTemp,Error,TEXT("NIAGARA_FIRE_AUTHOR invalid system %s"),*Name);return nullptr;}return S;
}
void Author(const TArray<FString>& Args,UWorld*)
{
    RobotTracerArt::Material();
    auto* Fire=LoadObject<UTexture2D>(nullptr,*(Folder+TEXT("T_RD_NiagaraFireV1.T_RD_NiagaraFireV1")));
    auto* Fuel=LoadObject<UTexture2D>(nullptr,*(Folder+TEXT("T_RD_NiagaraFuelBurstV1.T_RD_NiagaraFuelBurstV1")));
    if(!Fire || !Fuel){UE_LOG(LogTemp,Error,TEXT("NIAGARA_FIRE_AUTHOR requires both baked physical atlases"));return;}
    Fire=TightAtlas(Fire,TEXT("T_RD_NiagaraSurfaceTightV1"));Fuel=TightAtlas(Fuel,TEXT("T_RD_NiagaraFuelTightV1"));
    auto* Surface=Material(TEXT("M_RD_NiagaraSurfaceV1"),Fire,false);auto* Jet=Material(TEXT("M_RD_NiagaraJetV1"),Fire,false);auto* Burst=Material(TEXT("M_RD_NiagaraFuelV1"),Fuel,true);
    const bool Good=System(TEXT("NS_RD_SurfaceFireV1"),Surface,false) && System(TEXT("NS_RD_FuelJetV1"),Jet,false) && System(TEXT("NS_RD_FireBurstV1"),Burst,true);
    UE_LOG(LogTemp,Display,TEXT("NIAGARA_FIRE_AUTHOR_COMPLETE success=%d"),Good);if(Args.Contains(TEXT("quit")))FPlatformMisc::RequestExit(false);
}
FAutoConsoleCommandWithWorldAndArgs AuthorCommand(TEXT("rd.NiagaraFireAuthor"),TEXT("Author reusable Niagara fire systems from the baked physical atlases. [quit]"),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Author));
void Inspect(const TArray<FString>& Args,UWorld*)
{
    FString Report;
    for(const auto& Path:Args)
    {
        auto* Object=LoadObject<UObject>(nullptr,*Path);
        if(!Object){Report+=TEXT("MISSING ")+Path+TEXT("\n");continue;}
        Report+=TEXT("ASSET ")+Path+TEXT("\n");
        if(auto* System=Cast<UNiagaraSystem>(Object))
        {
            TArray<FNiagaraVariable> Variables;System->GetExposedParameters().GetParameters(Variables);
            for(const auto& V:Variables)Report+=TEXT("USER ")+V.GetName().ToString()+TEXT(" TYPE ")+V.GetType().GetName()+TEXT("\n");
            for(const auto& Handle:System->GetEmitterHandles())
            {
                Report+=TEXT("EMITTER ")+Handle.GetName().ToString()+TEXT("\n");
                if(auto* Data=Handle.GetEmitterData())if(auto* Source=Cast<UNiagaraScriptSource>(Data->GraphSource))
                    for(UEdGraphNode* Node:Source->NodeGraph->Nodes)if(auto* Call=Cast<UNiagaraNodeFunctionCall>(Node))
                        Report+=TEXT(" MODULE ")+Call->GetFunctionName()+TEXT(" ")+(Call->FunctionScript?Call->FunctionScript->GetPathName():TEXT("none"))+TEXT("\n");
            }
        }
        if(auto* Emitter=Cast<UNiagaraEmitter>(Object))
        {
            auto* Data=Emitter->GetLatestEmitterData();
            if(auto* Source=Cast<UNiagaraScriptSource>(Data->GraphSource))for(UEdGraphNode* Node:Source->NodeGraph->Nodes)
                if(auto* Call=Cast<UNiagaraNodeFunctionCall>(Node))Report+=TEXT("MODULE ")+Call->GetFunctionName()+TEXT(" ")+(Call->FunctionScript?Call->FunctionScript->GetPathName():TEXT("none"))+TEXT("\n");
            for(UNiagaraScript* Script:{Data->EmitterSpawnScriptProps.Script,Data->EmitterUpdateScriptProps.Script,Data->SpawnScriptProps.Script,Data->UpdateScriptProps.Script})
            {
                Report+=TEXT("SCRIPT ")+Script->GetPathName()+TEXT("\n");TArray<FNiagaraVariable> Variables;Script->RapidIterationParameters.GetParameters(Variables);
                for(const auto& V:Variables)Report+=TEXT(" RAPID ")+V.GetName().ToString()+TEXT(" TYPE ")+V.GetType().GetName()+TEXT("\n");
            }
        }
    }
    const FString Output=FPaths::ProjectSavedDir()/TEXT("NiagaraFireInspect.txt");FFileHelper::SaveStringToFile(Report,*Output);
    UE_LOG(LogTemp,Display,TEXT("NIAGARA_FIRE_INSPECT %s"),*Output);
}
FAutoConsoleCommandWithWorldAndArgs InspectCommand(TEXT("rd.NiagaraFireInspect"),TEXT("Inspect local Niagara templates for fire authoring."),FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Inspect));
}
#endif
