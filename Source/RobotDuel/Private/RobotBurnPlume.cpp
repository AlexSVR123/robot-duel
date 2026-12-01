#include "RobotFx.h"
#include "RobotBurnFlow.h"
#include "RobotNiagaraFire.h"
#include "RobotPawn.h"
#include "RobotFireAir.h"
#include "RobotAtmosphere.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

namespace
{
	float Random(float A,float B){return FMath::FRandRange(A,B);}
}

void FRobotFx::FireSmoke(const UObject* W,const FVector& Pos,float SizeM,float Life,float Soot,const FVector& Vel,float Glow)
{
	if(!W || Pos.ContainsNaN() || Vel.ContainsNaN())return;
	// the same optical cloud an ordinary puff leaves, drifting off with the wind
	if(auto* Optical=URobotAtmosphereSubsystem::Get(W))Optical->AddCloud(ERobotAerosol::Smoke,Pos,SizeM*.5f,.12f,Life,RobotFireAir::Wind(W)*.7f+FVector(0,0,Vel.Z*.4f));
	auto* H=ARobotFxHost::Get(W);if(!H)return;
	Soot=FMath::Clamp(Soot,0.f,1.f);Glow=FMath::Clamp(Glow,0.f,1.f);
	FRobotParticle S;S.Look=ERobotFxLook::Smoke;S.Pos=Pos;S.Vel=Vel+FMath::VRand()*.25f;
	// Hot smoke climbs at about two metres a second and cools into the wind; soot is heavier and thicker.
	S.Drag=.75f;S.Gravity=-FMath::Lerp(1.1f,1.6f,Glow);S.WindBorne=1.f;
	S.Size0=FVector(SizeM*.32f);S.Size1=FVector(SizeM*Random(1.15f,1.5f));
	const float Grey=FMath::Lerp(.3f,.035f,Soot);const FLinearColor Cold(Grey,Grey,Grey*1.04f);
	// young smoke still carries the fire's light on its underside
	S.Color0=FMath::Lerp(Cold,FLinearColor(.6f,.21f,.05f),.55f*Glow);S.Color1=Cold;
	S.Alpha0=FMath::Lerp(.42f,.7f,Soot);S.FadeIn=.12f;S.Hold=.25f;S.Life=FMath::Max(.3f,Life);
	H->Spawn(S);
}

void FRobotFx::Ember(const UObject* W,const FVector& Pos,const FVector& Vel,float SizeM,float Life,float Fall)
{
	auto* H=W?ARobotFxHost::Get(W):nullptr;if(!H || Pos.ContainsNaN() || Vel.ContainsNaN())return;
	FRobotParticle E;E.Shape=ERobotFxShape::Shard;E.Pos=Pos;E.Vel=Vel;
	E.Gravity=Fall;E.Drag=.5f;E.WindBorne=.85f;E.bWorldCollision=Fall>1.f; // only what falls back needs the ground
	E.Size0=FVector(SizeM,SizeM*.5f,SizeM*.5f);E.Size1=E.Size0*.2f;E.Stretch=.025f;
	E.Color0=FLinearColor(2.4f,.6f,.035f);E.Color1=FLinearColor(.3f,.02f,.001f);E.Life=FMath::Max(.1f,Life);
	H->Spawn(E);
}

void FRobotFx::BurningPart(ARobotPawn* Robot,FName Key,int32 Tile,float Scale)
{
	if(!IsValid(Robot))return;
	const FRobotPart* Part=Robot->Part(Key);if(!Part || Part->bDetached)return;
	UStaticMeshComponent* Surface=nullptr;const FArmorTile* Plate=nullptr;
	if(Robot->Tiles.IsValidIndex(Tile) && Robot->Tiles[Tile].bAlive)
	{Plate=&Robot->Tiles[Tile];Surface=Plate->Mesh;}
	if(!Surface)
	{
		float Largest=-1;
		for(UStaticMeshComponent* C:Part->Meshes)if(IsValid(C) && C->GetStaticMesh() && C->IsVisible())
		{
			const FVector E=C->GetStaticMesh()->GetBoundingBox().GetExtent()*C->GetComponentScale().GetAbs();
			const float Size=E.X*E.Y*E.Z;if(Size>Largest){Largest=Size;Surface=C;}
		}
	}
	if(!Surface || !Surface->GetStaticMesh())return;
	const FBox Box=Surface->GetStaticMesh()->GetBoundingBox();
	const FVector Extent=Box.GetExtent(),Centre=Box.GetCenter();
	const FTransform Transform=Surface->GetComponentTransform();
	FVector Outward=Surface->GetComponentLocation()-Robot->TorsoPos();
	if(Key==TEXT("torso") || Outward.IsNearlyZero())Outward=Robot->GetActorForwardVector();
	const FVector LocalDirection=Transform.InverseTransformVectorNoScale(Outward).GetSafeNormal();
	int32 Axis=0;
	if(Plate)
	{
		const FVector Physical=Extent*Transform.GetScale3D().GetAbs();
		Axis=Physical.X<=Physical.Y && Physical.X<=Physical.Z?0:Physical.Y<=Physical.Z?1:2;
	}
	else {const FVector A=LocalDirection.GetAbs();Axis=A.X>=A.Y && A.X>=A.Z?0:A.Y>=A.Z?1:2;}
	const float Sign=LocalDirection[Axis]<0?-1.f:1.f;
	FVector Local=Centre;
	if(Plate && !Plate->LastHitLocal.IsNearlyZero())Local=Plate->LastHitLocal.ComponentMax(Box.Min).ComponentMin(Box.Max);
	for(int32 I=0;I<3;++I)if(I!=Axis)Local[I]=FMath::Clamp(Local[I]+Random(-.16f,.16f)*Extent[I],Box.Min[I]+Extent[I]*.1f,Box.Max[I]-Extent[I]*.1f);
	Local[Axis]=Centre[Axis]+Sign*Extent[Axis];
	FVector N=FVector::ZeroVector;N[Axis]=Sign;N=Transform.TransformVectorNoScale(N).GetSafeNormal();
	AttachedFire(Robot,Surface,Transform.TransformPosition(Local)+N*5.f,N,Robot->Vel,Scale);
}

void FRobotFx::AttachedFire(const UObject* W,USceneComponent* Source,const FVector& SurfacePos,const FVector& Normal,const FVector& SourceVelocity,float Scale)
{
	if(!IsValid(Source) || !W || Source->GetWorld()!=W->GetWorld() || SurfacePos.ContainsNaN())return;
	auto* H=ARobotFxHost::Get(W);if(!H)return;
	Scale=FMath::Clamp(Scale,.08f,4.f);
	const FVector Air=RobotFireAir::WindAt(W,SurfacePos),Velocity=SourceVelocity.ContainsNaN()?FVector::ZeroVector:SourceVelocity.GetClampedToMaxSize(35);
	const FVector Flow=Air-Velocity;
	const FVector N=Normal.GetSafeNormal(UE_SMALL_NUMBER,FVector::UpVector);
	const FVector Axis=RobotBurnFlow::Axis(Flow,N);
	FVector Side,Tangent;N.FindBestAxisVectors(Side,Tangent);
	const int32 Count=H->FineDetail()>.65f?2:1;
	const bool Niagara=RobotNiagaraFire::Surface(W,Source,SurfacePos,N,Velocity,Scale);
	for(int32 I=0;!Niagara && I<Count;++I)
	{
		const float Length=Random(.65f,1.1f)*Scale,Width=Random(.45f,.7f)*Scale;
		const FVector Root=SurfacePos+(Side*Random(-.09f,.09f)+Tangent*Random(-.07f,.07f))*Scale*100.f;
		FRobotParticle P;P.Look=ERobotFxLook::Flame;P.Shape=ERobotFxShape::Plane;P.bSurfaceFlame=true;
		P.FlameSource=Source;P.FlameLocalRoot=Source->GetComponentTransform().InverseTransformPosition(Root);P.FlamePreviousRoot=Root;
		P.FlameSourceVelocity=Velocity;P.FlameWind=Air;P.FlameFlow=Flow;P.FlameAxis=Axis;
		P.FlameNormal=N;P.FlameLocalNormal=Source->GetComponentTransform().InverseTransformVectorNoScale(N);
		P.Pos=Root+Axis*Length*.47f*100.f;P.Vel=Velocity*.72f+Air*.3f+FVector(0,0,1.15f);
		P.Size0=FVector(Width,Length,1);P.Size1=FVector(Width*.55f,Length*1.18f,1);
		P.Life=Random(.3f,.46f);P.FlameBindTime=FMath::Min(.115f,P.Life*.36f);
		const float Heat=Random(1.75f,2.15f);P.Color0=FLinearColor(1.f,.88f,.7f)*Heat;P.Color1=FLinearColor(.55f,.29f,.14f)*Heat;
		P.Alpha0=.85f;P.FadeIn=.025f;P.Hold=.15f;P.Drag=2.f;P.Gravity=-.7f;H->Spawn(P);
	}
	// Burning fuel, paint and cable make black, oily smoke. It leaves with part of the robot's own speed,
	// then the wind takes it, so a walking robot drags a sooty trail that bends downwind.
	if(FMath::FRand()<.25f)
		FireSmoke(W,SurfacePos+Axis*(.4f*Scale*100.f),.8f*Scale,Random(1.8f,2.6f),.85f,Velocity*.35f+Air*.4f+FVector(0,0,1.35f),.7f);
	if(FMath::FRand()<.18f)
		Ember(W,SurfacePos,Velocity*.65f+Air*.3f+N*.4f+FVector(Random(-.4f,.4f),Random(-.4f,.4f),Random(.8f,1.9f)),.013f*FMath::Sqrt(Scale),Random(.45f,.9f),2.2f);
}
