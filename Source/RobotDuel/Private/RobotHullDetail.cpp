#include "RobotHullDetail.h"
#include "RobotHullDetailShapes.h"
#include "RobotPawn.h"
#include "RobotArt.h"
#include "RobotSound.h"
#include "RobotProjectile.h"
#include "RobotDuelGameMode.h"
#include "RobotWeather.h"
#include "RobotDesertWeather.h"
#include "RobotTropicalWeather.h"
#include "RobotMarsWeather.h"
#include "Camera/PlayerCameraManager.h"
#include "Components/StaticMeshComponent.h"
#include "Components/AudioComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/World.h"
#include "Engine/StaticMesh.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundWaveProcedural.h"
#include "PhysicsEngine/BodySetup.h"

struct FRobotHullCooling
{
	RDHull::Cooling Drive;
	float AmbientC = 18.f, WeatherIn = 0.f;
	uint64 Frame = MAX_uint64;
};

namespace
{
	const FName HullZone(TEXT("torso"));
	TArray<TWeakObjectPtr<ARobotPawn>> LampOwners;
	UStaticMesh* BakeHull(const RDCore::Kit& Kit, const FString& Key)
	{
		static TMap<FString,UStaticMesh*> Cache;
		if (UStaticMesh** Found = Cache.Find(Key)) return *Found;
		if (Kit.T.empty()) return nullptr;
		FMeshDescription MD; FStaticMeshAttributes A(MD); A.Register();
		auto Pos = A.GetVertexPositions(); auto Norm = A.GetVertexInstanceNormals();
		auto Tan = A.GetVertexInstanceTangents(); auto Sign = A.GetVertexInstanceBinormalSigns();
		auto UV = A.GetVertexInstanceUVs(); UV.SetNumChannels(1);
		const FPolygonGroupID Group = MD.CreatePolygonGroup();
		A.GetPolygonGroupMaterialSlotNames()[Group] = FName(TEXT("Fittings"));
		for (const RDCore::Tri& T : Kit.T)
		{
			FVertexInstanceID V[3];
			for (int32 I=0; I<3; ++I)
			{
				const auto& P=T.P[I]; const auto& N=T.N[I]; const FVertexID Id=MD.CreateVertex();
				Pos[Id]=FVector3f(float(P.X*RD_M),float(P.Y*RD_M),float(P.Z*RD_M));
				V[I]=MD.CreateVertexInstance(Id); const FVector3f Nv(float(N.X),float(N.Y),float(N.Z));
				Norm[V[I]]=Nv;
				Tan[V[I]]=FVector3f::CrossProduct(FMath::Abs(Nv.Z)<.9f?FVector3f(0,0,1):FVector3f(1,0,0),Nv).GetSafeNormal();
				Sign[V[I]]=1.f;
				const FVector3f An(FMath::Abs(Nv.X),FMath::Abs(Nv.Y),FMath::Abs(Nv.Z));
				UV.Set(V[I],0, An.X>=An.Y&&An.X>=An.Z?FVector2f(float(P.Y),float(-P.Z)):An.Y>=An.Z?FVector2f(float(P.X),float(-P.Z)):FVector2f(float(P.X),float(P.Y)));
			}
			// Same winding convention as the existing runtime core kit.
			const FVertexInstanceID Back[3]={V[0],V[2],V[1]};
			MD.CreateTriangle(Group,MakeArrayView(V,3)); MD.CreateTriangle(Group,MakeArrayView(Back,3));
		}
		UStaticMesh* Mesh=NewObject<UStaticMesh>(GetTransientPackage(),NAME_None,RF_Transient);
		Mesh->GetStaticMaterials().Add(FStaticMaterial(FRobotShapes::Material(),FName(TEXT("Fittings"))));
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bMarkPackageDirty=false; Params.bUseHashAsGuid=true; Params.bBuildSimpleCollision=false;
		Params.bCommitMeshDescription=false; Params.bFastBuild=true;
		TArray<const FMeshDescription*> Desc; Desc.Add(&MD);
		if (!Mesh->BuildFromMeshDescriptions(Desc,Params)) return nullptr;
		if (!Kit.Boxes.empty())
		{
			Mesh->CreateBodySetup();
			if(UBodySetup* Body=Mesh->GetBodySetup())
			{
				Body->CollisionTraceFlag=CTF_UseSimpleAsComplex;
				for(const auto& Box:Kit.Boxes)
				{
					const auto Center=(Box.first+Box.second)*(.5*RD_M), Size=(Box.second-Box.first)*RD_M;
					FKBoxElem Shape(float(Size.X),float(Size.Y),float(Size.Z));Shape.Center=FVector(Center.X,Center.Y,Center.Z);Body->AggGeom.BoxElems.Add(Shape);
				}
				Body->CreatePhysicsMeshes();
			}
		}
		Mesh->AddToRoot(); Cache.Add(Key,Mesh); return Mesh;
	}

	// A dedicated small axial fan synthesized from periodic blade tones and air bands.
	// The two-second PCM is shared, seamless and independent of weapons and lift-fan audio.
	const TArray<int16>& FanPcm()
	{
		static const TArray<int16> Pcm=[]
		{
			TArray<int16> P; constexpr int32 Rate=24000, N=Rate*2; P.SetNumUninitialized(N);
			for (int32 I=0; I<N; ++I)
			{
				const double T=double(I)/Rate;
				double Air=0.;
				for (int32 B=0; B<28; ++B)
				{
					const double F=92.+B*47.+(B*B%23);
					Air+=FMath::Sin(float(2.*PI*F*T+B*2.39996))*(.014/(1.+B*.07));
				}
				const double S=.12*FMath::Sin(float(2.*PI*116.*T))+.045*FMath::Sin(float(2.*PI*232.*T+.4))+.025*FMath::Sin(float(2.*PI*58.*T))+Air;
				P[I]=int16(FMath::Clamp(S,-.5,.5)*27000.);
			}
			return P;
		}();
		return Pcm;
	}
	UAudioComponent* StartFan(USceneComponent* Parent)
	{
		static TArray<TWeakObjectPtr<UAudioComponent>> Active;
		Active.RemoveAll([](const auto& A)
		{
			if(!A.IsValid())return true;
			const UAudioComponent* C=A.Get();
			// A stopped component can remain a valid UObject until GC. Paused emitters still own their slot.
			return C->HasAnyFlags(RF_BeginDestroyed|RF_FinishDestroyed)||!C->IsRegistered()
				||C->GetPlayState()==EAudioComponentPlayState::Stopped;
		});
		if (!Parent || Active.Num()>=8 || FRobotSound::Volume<=0.f || !Parent->GetWorld() || Parent->GetWorld()->GetNetMode()==NM_DedicatedServer) return nullptr;
		USoundWaveProcedural* Wave=NewObject<USoundWaveProcedural>(GetTransientPackage());
		Wave->SetSampleRate(24000); Wave->NumChannels=1; Wave->Duration=10000.f; Wave->SoundGroup=SOUNDGROUP_Effects;
		const TArray<int16>& P=FanPcm(); const uint8* Bytes=reinterpret_cast<const uint8*>(P.GetData()); const int32 Count=P.Num()*sizeof(int16);
		Wave->QueueAudio(Bytes,Count);
		Wave->OnSoundWaveProceduralUnderflow.BindLambda([Bytes,Count](USoundWaveProcedural* W,int32){W->QueueAudio(Bytes,Count);});
		USoundAttenuation* Falloff=NewObject<USoundAttenuation>(GetTransientPackage());
		Falloff->Attenuation.bAttenuate=true; Falloff->Attenuation.bSpatialize=true;
		Falloff->Attenuation.AttenuationShape=EAttenuationShape::Sphere;
		Falloff->Attenuation.AttenuationShapeExtents=FVector(90.f); Falloff->Attenuation.FalloffDistance=2400.f;
		Falloff->Attenuation.DistanceAlgorithm=EAttenuationDistanceModel::NaturalSound;
		UAudioComponent* A=UGameplayStatics::SpawnSoundAttached(Wave,Parent,NAME_None,FVector::ZeroVector,FRotator::ZeroRotator,EAttachLocation::KeepRelativeOffset,true,.001f,.6f,0.f,Falloff,nullptr,false);
		if (A) Active.Add(A);
		return A;
	}
	float EnvironmentC(const UObject* Context)
	{
		if (const ARobotWeather* W=ARobotWeather::Find(Context)) return W->TemperatureC();
		if (const ARobotDesertWeather* W=ARobotDesertWeather::Find(Context)) return W->TemperatureC();
		if (const ARobotTropicalWeather* W=ARobotTropicalWeather::Find(Context)) return W->TemperatureC();
		if (const ARobotMarsWeather* W=ARobotMarsWeather::Find(Context)) return W->TemperatureC();
		return 18.f;
	}
}

FRobotPaintColors RobotHullDetail::FactoryPaint(const FString& Chassis,int32 Team)
{
	FRobotPaintColors C=FRobotCosmetics::TeamColors(Team);
	const auto& P=RDHull::Of(TCHAR_TO_UTF8(*Chassis));
	// A matte naval blue / oxide red factory coating, with bone unit marks and graphite mechanics.
	// Team hues remain unchanged; a selected paint still uses the cosmetics' own readability limits.
	const float Shade=P.Predator?.73f:P.Fans==2?.80f:.86f;
	C.Primary*=Shade; C.Primary.A=1.f;
	C.Dark=FMath::Lerp(C.Dark,FLinearColor(.038f,.045f,.048f),.45f);
	C.Accent=FMath::Lerp(C.Accent,FLinearColor(.63f,.61f,.48f),P.Predator?.30f:.16f);
	C.Tile=FMath::Lerp(C.Tile,C.Primary,.24f);
	return C;
}

void ARobotPawn::BuildHullDetails()
{
	ClearHullDetails();
	if (!TorsoPivot) return;
	const FChassisDef* C=URobotDuelDataSubsystem::D(this).Chassis.Find(Loadout.Chassis); if(!C)return;
	const RDHull::Design Design=RDHull::Build(TCHAR_TO_UTF8(*Loadout.Chassis),C->Size.W,C->Size.H,C->Size.D);
	const FString Prefix=FString::Printf(TEXT("%s_%.3f_%.3f_%.3f_"),*Loadout.Chassis,C->Size.W,C->Size.H,C->Size.D);
	if(GetNetMode()==NM_DedicatedServer)
	{
		// Guards now participate in authoritative bullet traces. Build precisely the same per-solid
		// collision as clients, without cosmetic fittings, lights, sound or material instances.
		if(UStaticMesh* Mesh=BakeHull(Design.Paint,Prefix+TEXT("paint")))
		{
			UStaticMeshComponent* Guard=NewObject<UStaticMeshComponent>(this);
			Guard->ComponentTags.Add(TEXT("RobotModel"));Guard->ComponentTags.Add(TEXT("RDHullDetail"));Guard->ComponentTags.Add(TEXT("RDHullGuard"));
			Guard->SetupAttachment(TorsoPivot);Guard->SetStaticMesh(Mesh);Guard->SetHiddenInGame(true);Guard->SetCastShadow(false);
			// Match the client guard's shot-only collision without creating cosmetic components.
			Guard->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			Guard->SetCollisionObjectType(ECC_WorldDynamic);
			Guard->SetCollisionResponseToAllChannels(ECR_Ignore);
			Guard->SetCollisionResponseToChannel(ECC_Visibility,ECR_Block);
			Guard->SetGenerateOverlapEvents(false);Guard->SetCanEverAffectNavigation(false);Guard->RegisterComponent();
			HitZones.Add(Guard,FHitZoneRef{HullZone,INDEX_NONE});
			if(FRobotPart* Core=Parts.Find(HullZone))Core->Meshes.Add(Guard);
		}
		return;
	}
	HullCooling=MakeShared<FRobotHullCooling>(); HullCooling->AmbientC=EnvironmentC(this);
	auto Add=[&](const RDCore::Kit& K,const TCHAR* Name,const FLinearColor& Color,const FRobotSurface& Surface,const FVector& At=FVector::ZeroVector)
	{
		UStaticMesh* Mesh=BakeHull(K,Prefix+Name); if(!Mesh)return (UStaticMeshComponent*)nullptr;
		UStaticMeshComponent* M=AddShape(Mesh,TorsoPivot,At,FVector(1.f),Color,HullZone);
		if(M)
		{
			const bool Guard=!K.Boxes.empty();
			M->SetCollisionEnabled(Guard?ECollisionEnabled::QueryOnly:ECollisionEnabled::NoCollision);
			if(Guard)M->ComponentTags.Add(TEXT("RDHullGuard"));
			M->SetGenerateOverlapEvents(false);M->SetCanEverAffectNavigation(false);M->ComponentTags.Add(TEXT("RDHullDetail"));M->SetMaterial(0,FRobotArt::Surface(this,Surface));
		}
		return M;
	};
	Add(Design.Paint,TEXT("paint"),Pal.Primary,FRobotSurface(Pal.Primary,.26f,.66f).Detail(TEXT("Grain"),4.f,.18f));
	Add(Design.Rubber,TEXT("seals"),Pal.Dark,FRobotSurface(Pal.Dark,.04f,.82f));
	const FLinearColor Steel(.29f,.32f,.34f);
	Add(Design.Steel,TEXT("fittings"),Steel,FRobotSurface(Steel,.72f,.42f));
	Add(Design.Marks,TEXT("unitmarks"),Pal.Accent,FRobotSurface(Pal.Accent,.05f,.72f));
	const FLinearColor Lens=Design.Lamps.empty()?Pal.Glow*.28f:FLinearColor(.50f,.43f,.29f);
	if(auto* Optics=Add(Design.Optics,TEXT("optics"),Lens,FRobotSurface(Lens,.15f,.12f).Glow(Lens,1.2f)))Optics->ComponentTags.Add(TEXT("RDGlow"));
	for(const RDCore::V3& F:Design.Fans)
		if(auto* Rotor=Add(Design.Rotor,TEXT("rotor"),Steel,FRobotSurface(Steel,.68f,.43f),FVector(F.X,F.Y,F.Z)))
		{Rotor->ComponentTags.Add(TEXT("RDHullFan"));HullFans.Add(Rotor);}
	for(const RDCore::V3& L:Design.Lamps)
	{
		USpotLightComponent* Lamp=NewObject<USpotLightComponent>(this);
		Lamp->SetupAttachment(TorsoPivot);Lamp->ComponentTags.Add(TEXT("RobotModel"));Lamp->ComponentTags.Add(TEXT("RDHullHeadlight"));
		Lamp->SetRelativeLocation(FVector(L.X,L.Y,L.Z)*RD_M);Lamp->SetRelativeRotation(FRotator(-7.f,0.f,0.f));
		Lamp->SetIntensityUnits(ELightUnits::Lumens);Lamp->SetIntensity(1400.f);Lamp->SetAttenuationRadius(1400.f);
		Lamp->SetInnerConeAngle(20.f);Lamp->SetOuterConeAngle(34.f);Lamp->SetCastShadows(false);
		Lamp->SetLightColor(FLinearColor(1.f,.88f,.69f));Lamp->SetVisibility(false);Lamp->RegisterComponent();HullHeadlights.Add(Lamp);
	}
	if(HullHeadlights.Num())
	{
		LampOwners.RemoveAll([](const auto& P){return !P.IsValid();});LampOwners.AddUnique(this);
	}
}

void ARobotPawn::ClearHullDetails()
{
	if(HullFanSound){HullFanSound->Stop();HullFanSound->DestroyComponent();HullFanSound=nullptr;}
	for(auto& Light:HullHeadlights)if(IsValid(Light)){Light->DestroyComponent();}HullHeadlights.Reset();
	HullFans.Reset();HullCooling.Reset();
}

float ARobotPawn::HullFanRpm() const {return HullCooling?float(HullCooling->Drive.Speed*1000.):0.f;}
float ARobotPawn::HullAmbientC() const {return HullCooling?HullCooling->AmbientC:18.f;}
int32 ARobotPawn::HullFanCount() const {return HullFans.Num();}

void ARobotPawn::TickHullDetails(float Dt)
{
	if(!HullCooling||HullCooling->Frame==GFrameCounter)return;HullCooling->Frame=GFrameCounter;
	const auto* G=GetWorld()?GetWorld()->GetAuthGameMode<ARobotDuelGameMode>():nullptr;
	const bool Paused=UGameplayStatics::IsGamePaused(this)||(G&&G->IsSimulationPaused());
	if(HullFanSound)HullFanSound->SetPaused(Paused);
	if(Paused)return;
	HullCooling->WeatherIn-=Dt;
	if(HullCooling->WeatherIn<=0.f){HullCooling->WeatherIn=1.f;HullCooling->AmbientC=EnvironmentC(this);}
	const FRobotPart* Core=Parts.Find(HullZone);
	const bool Alive=!bDead&&!bKO&&Core&&!Core->bDestroyed&&!Core->bDetached;
	HullCooling->Drive.Step(Heat/FMath::Max(1.f,Stats.HeatCap),HullCooling->AmbientC,Alive,Dt);
	const float Speed=float(HullCooling->Drive.Speed);
	for(const auto& Rotor:HullFans)if(Rotor.IsValid())Rotor->SetRelativeRotation(FRotator(0.f,0.f,float(HullCooling->Drive.Angle)));
	const FVector Listener=UGameplayStatics::GetPlayerCameraManager(this,0)?UGameplayStatics::GetPlayerCameraManager(this,0)->GetCameraLocation():FVector(BIG_NUMBER);
	const double Distance=FVector::DistSquared(Listener,GetActorLocation());
	int32 Nearer=0;
	for(const auto& Weak:LampOwners)if(const ARobotPawn* Other=Weak.Get())
		if(Other!=this&&!Other->IsActorBeingDestroyed()&&Other->GetWorld()==GetWorld()&&Other->HullHeadlights.Num()&&!Other->IsOut()&&!Other->bCloakLook)
		{
			const FRobotPart* OtherCore=Other->Parts.Find(HullZone);
			if(!OtherCore||OtherCore->bDestroyed||OtherCore->bDetached)continue;
			const double D=FVector::DistSquared(Listener,Other->GetActorLocation());
			if(D<Distance||(D==Distance&&Other->GetUniqueID()<GetUniqueID()))++Nearer;
		}
	// At most four nearby lit frames (eight short-range shadowless lights) in a busy match.
	for(auto& Lamp:HullHeadlights)if(IsValid(Lamp))Lamp->SetVisibility(Alive&&!bCloakLook&&Distance<FMath::Square(3500.f)&&Nearer<4);
	const bool Audible=Alive&&Speed>.025f&&!bCloakLook&&FVector::DistSquared(Listener,GetActorLocation())<FMath::Square(2600.f);
	if(!Audible){if(HullFanSound){HullFanSound->Stop();HullFanSound->DestroyComponent();HullFanSound=nullptr;}return;}
	if(!HullFanSound)HullFanSound=StartFan(TorsoPivot);
	if(HullFanSound)
	{
		HullFanSound->SetVolumeMultiplier(Speed*Speed*.24f*FRobotSound::Volume*(1.f-FRobotSound::CabinMuffle*.45f));
		HullFanSound->SetPitchMultiplier(FMath::Max(.15f,Speed));
	}
}
