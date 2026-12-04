#include "RobotDuelHUD.h"
#include "RobotLocale.h"
#include "RobotNames.h"
#include "RobotHudInput.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotPlayerController.h"
#include "RobotArt.h"
#include "RobotProjectile.h"
#include "RobotCockpit.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"

namespace
{
	TAutoConsoleVariable<float> HealthPreview(TEXT("rd.ObserverHealthPreview"),-1.f,TEXT("Development pin health preview: -1 uses actual HP, otherwise 0..1."),ECVF_Cheat);
	constexpr int32 HaloSegments=48,MeshesPerPin=4;
	float StructuralHealth(const ARobotPawn& R)
	{
		if(R.IsOut())return 0.f;
		float Hp=FMath::Clamp(R.PilotHp,0.f,R.PilotMax),Maximum=FMath::Max(0.f,R.PilotMax);
		for(const auto& Pair:R.Parts)
		{
			const FRobotPart& P=Pair.Value;if(P.Kind==ERobotPartKind::Weapon)continue;
			Maximum+=FMath::Max(0.f,P.MaxHp);if(!P.bDetached)Hp+=FMath::Clamp(P.Hp,0.f,P.MaxHp);
		}
		return Maximum>0.f?FMath::Clamp(Hp/Maximum,0.f,1.f):0.f;
	}
	void BuildHalo(UInstancedStaticMeshComponent* C,int32 Count)
	{
		C->ClearInstances();constexpr float Radius=25.f,Width=4.f;
		for(int32 I=0;I<Count;++I)
		{
			const float A=PI*.5f-(I+.5f)*2.f*PI/HaloSegments;
			const float Length=2.f*Radius*FMath::Sin(PI/HaloSegments)*1.06f;
			C->AddInstance(FTransform(FRotator(0,FMath::RadiansToDegrees(A)+90.f,0),FVector(FMath::Cos(A)*Radius,FMath::Sin(A)*Radius,0),FVector(Length/100.f,Width/100.f,.018f)),false);
		}
	}
	void Tint(UInstancedStaticMeshComponent* C,const FLinearColor& Color)
	{
		if(auto* M=Cast<UMaterialInstanceDynamic>(C->GetMaterial(0))){M->SetVectorParameterValue(TEXT("Color"),Color*.35f);M->SetVectorParameterValue(TEXT("Emissive"),Color*.65f);}
	}
}

void ARobotDuelHUD::TidyRobotPins()
{
	const auto* G=ARobotDuelGameMode::View(this);
	const bool CombatView=bShowHUD && G && G->State!=ERobotMatchState::Menu;
	for(int32 I=0;I<PinRobots.Num();++I)
		if(!CombatView || !PinRobots[I].IsValid() || PinFrame[I]!=GFrameCounter)
			for(int32 K=0;K<MeshesPerPin;++K)if(auto* C=RobotPinMeshes[I*MeshesPerPin+K].Get();C && C->IsVisible())C->SetVisibility(false);
}

#if !UE_BUILD_SHIPPING
TArray<const ARobotPawn*> ARobotDuelHUD::ReviewPinnedRobots() const
{
	TArray<const ARobotPawn*> Out;
	for(int32 I=0;I<PinRobots.Num();++I)if(PinRobots[I].IsValid() && RobotPinMeshes[I*MeshesPerPin]->IsVisible())Out.Add(PinRobots[I].Get());
	return Out;
}
#endif

void ARobotDuelHUD::DrawObserverMarkers(ARobotDuelGameMode* G)
{
	if(!bShowHUD || !G || G->State==ERobotMatchState::Menu)return;
	auto* Combat=URobotCombatSubsystem::Get(this);auto* PC=Cast<ARobotPlayerController>(GetOwningPlayerController());if(!Combat || !PC)return;
	if(IsHidden())SetActorHiddenInGame(false);
	const bool Observer=G->IsWatchMode() || G->IsPlayerSpectating() || G->IsSimulationPaused() || G->State==ERobotMatchState::Over;
	const auto* Pilot=Cast<ARobotPawn>(PC->GetPawn());const auto* Target=PC->TargetedEnemy();
	const ARobotPawn* Seat=FRobotCockpit::Watching(*PC)?G->WatchedCabin():nullptr; // the robot a spectator sits in shows no pin over its own cabin
	FVector Eye;FRotator View;PC->GetPlayerViewPoint(Eye,View);
	const float Fov=PC->PlayerCameraManager?PC->PlayerCameraManager->GetFOVAngle():70.f;
	const float PixelToWorld=2.f*FMath::Tan(FMath::DegreesToRadians(Fov*.5f))/FMath::Max(1.f,Canvas->ClipX);
	TArray<FBox2D> NameBoxes;
	for(const ARobotPawn* Robot:Combat->AllRobots())
	{
		if(!IsValid(Robot) || Robot->IsActorBeingDestroyed() || Robot->IsOut())continue;
		if(!Observer && (!Pilot || Robot==Pilot || (Robot->Team!=Pilot->Team && Robot!=Target)))continue;
		if(Robot==Seat)continue;
		int32 Slot=PinRobots.IndexOfByPredicate([Robot](const TWeakObjectPtr<const ARobotPawn>& W){return W.Get()==Robot;});
		if(Slot==INDEX_NONE)Slot=PinRobots.IndexOfByPredicate([](const TWeakObjectPtr<const ARobotPawn>& W){return !W.IsValid();});
		if(Slot==INDEX_NONE)
		{
			Slot=PinRobots.AddDefaulted();PinHealth.Add(-1);PinFrame.Add(0);
			for(int32 K=0;K<MeshesPerPin;++K)
			{
				auto* C=NewObject<UInstancedStaticMeshComponent>(this);
				C->ComponentTags.Add(TEXT("RobotOverheadPin"));
				C->ComponentTags.Add(K==0?TEXT("PinHead"):K==1?TEXT("PinStem"):K==2?TEXT("HealthTrack"):TEXT("HealthFill"));
				C->SetStaticMesh(K==0?FRobotShapes::Sphere():K==1?FRobotShapes::Cylinder():FRobotShapes::Cube());
				C->SetMaterial(0,FRobotArt::Surface(this,FRobotSurface(FLinearColor::Black,0.f,.7f).Glow(FLinearColor::White,.65f)));
				C->SetCollisionEnabled(ECollisionEnabled::NoCollision);C->SetCastShadow(false);C->SetCanEverAffectNavigation(false);C->SetReceivesDecals(false);
				C->SetMobility(EComponentMobility::Movable);C->SetUsingAbsoluteLocation(true);C->SetUsingAbsoluteRotation(true);C->SetUsingAbsoluteScale(true);C->RegisterComponent();
				if(K<2)C->AddInstance(FTransform(FQuat::Identity,FVector::ZeroVector,K==0?FVector(.32f):FVector(.045f,.045f,.45f)),false);
				else if(K==2)BuildHalo(C,HaloSegments);
				RobotPinMeshes.Add(C);
			}
		}
		if(PinRobots[Slot].Get()!=Robot){PinRobots[Slot]=Robot;PinHealth[Slot]=-1;}
		PinFrame[Slot]=GFrameCounter;
		auto* Head=RobotPinMeshes[Slot*MeshesPerPin].Get();auto* Stem=RobotPinMeshes[Slot*MeshesPerPin+1].Get();
		auto* Track=RobotPinMeshes[Slot*MeshesPerPin+2].Get();auto* Fill=RobotPinMeshes[Slot*MeshesPerPin+3].Get();
		const FVector Crown=Robot->GetActorLocation()+FVector(0,0,Robot->HalfHeightM*RD_M+30.f);
		// Physical size nearby; a small minimum readable size at overview distance.
		const float Distance=FVector::Dist(Eye,Crown),Scale=FMath::Clamp(Distance*PixelToWorld*15.f/54.f,1.f,6.f);
		const FVector HeadAt=Crown+FVector(0,0,52.f*Scale);
		Head->SetWorldTransform(FTransform(FQuat::Identity,HeadAt,FVector(Scale)));
		Stem->SetWorldTransform(FTransform(FQuat::Identity,Crown+FVector(0,0,22.5f*Scale),FVector(Scale)));
		const FVector TowardEye=(Eye-HeadAt).GetSafeNormal();
		const FVector Right=View.RotateVector(FVector::RightVector),Up=FVector::CrossProduct(TowardEye,Right).GetSafeNormal();
		const FQuat Facing=FRotationMatrix::MakeFromXY(Right,Up).ToQuat();
		Track->SetWorldTransform(FTransform(Facing,HeadAt+TowardEye*(18.f*Scale),FVector(Scale)));
		Fill->SetWorldTransform(FTransform(Facing,HeadAt+TowardEye*(19.f*Scale),FVector(Scale)));
		const float Override=HealthPreview.GetValueOnGameThread(),Health=Override>=0.f?FMath::Clamp(Override,0.f,1.f):StructuralHealth(*Robot);
		const int32 Segments=FMath::RoundToInt(Health*HaloSegments);
		if(PinHealth[Slot]!=Segments){PinHealth[Slot]=Segments;BuildHalo(Fill,Segments);}
		const FLinearColor Team=Robot->Team==0?FLinearColor(.17f,.52f,1.f):FLinearColor(1.f,.18f,.13f);
		Tint(Head,Team);Tint(Stem,Team*.8f);Tint(Track,Robot==Target?FLinearColor(.6f,.64f,.68f):FLinearColor(.025f,.05f,.04f));Tint(Fill,FLinearColor(.13f,.95f,.28f));
		for(auto* C:{Head,Stem,Track,Fill})if(!C->IsVisible())C->SetVisibility(true);
		if(Observer || (Pilot && Robot!=Pilot && Robot->Team==Pilot->Team))
		{
			const FString Name=RobotNames::Pilot(*Robot);FVector2D Screen;
			if(!Name.IsEmpty() && PC->ProjectWorldLocationToScreen(HeadAt+FVector(0,0,42.f*Scale),Screen))
			{
				const float Font=.86f,Width=FMath::Min(260.f*S,Canvas->ClipX*.24f);
				float TW=0,TH=0;GetTextSize(Name,TW,TH,GEngine->GetMediumFont(),TextFontScale(Font));TW=FMath::Min(TW,Width);
				float X=Screen.X-TW*.5f,Y=Screen.Y-TH;FBox2D Box;
				for(int32 Attempt=0;Attempt<5;++Attempt)
				{
					Box=FBox2D(FVector2D(X-6*S,Y-3*S),FVector2D(X+TW+6*S,Y+TH+3*S));
					if(!NameBoxes.ContainsByPredicate([&](const FBox2D& Other){return Other.Intersect(Box);}))break;
					Y-=TH+7*S;
				}
				if(Box.Min.X>=0 && Box.Min.Y>=0 && Box.Max.X<=Canvas->ClipX && Box.Max.Y<=Canvas->ClipY)
				{
					NameBoxes.Add(Box);DrawRect(FLinearColor(.015f,.025f,.035f,.8f),Box.Min.X,Box.Min.Y,Box.GetSize().X,Box.GetSize().Y);
					DrawRect(Team,Box.Min.X,Box.Max.Y-2*S,Box.GetSize().X,2*S);
					Text(Name,X,Y,FLinearColor(.94f,.97f,1.f),Font,0,false,Width);
				}
			}
		}
	}
}
