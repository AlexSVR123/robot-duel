#include "RobotFx.h"
#include "RobotBurnFlow.h"
#include "RobotNiagaraFire.h"
#include "RobotPawn.h"
#include "RobotWeather.h"
#include "RobotDesertWeather.h"
#include "RobotTropicalWeather.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"

namespace
{
	float Random(float A,float B){return FMath::FRandRange(A,B);}
	FVector Wind(const UObject* W)
	{
		static TWeakObjectPtr<UWorld> CachedWorld;static uint64 Frame=MAX_uint64;static FVector Air;
		if(CachedWorld.Get()==W->GetWorld() && Frame==GFrameCounter)return Air;
		CachedWorld=W->GetWorld();Frame=GFrameCounter;Air=FVector(.12f,.04f,0);
		if(const auto* Snow=ARobotWeather::Find(W))Air=FVector(Snow->WindDir,0)*Snow->Now.Wind;
		else if(const auto* Sand=ARobotDesertWeather::Find(W))Air=FVector(.85f,.33f,0)*(1.f+Sand->Density*3.f);
		else if(const auto* Sea=ARobotTropicalWeather::Find(W))Air=FVector(.6f,-1.4f,0)*(1.f+Sea->Rain);
		return Air;
	}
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
	const FVector Air=Wind(W),Velocity=SourceVelocity.ContainsNaN()?FVector::ZeroVector:SourceVelocity.GetClampedToMaxSize(35);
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
	if(FMath::FRand()<.25f)
		Smoke(W,SurfacePos+Axis*(.4f*Scale*100.f),.7f*Scale,1.7f,.08f,Velocity*.45f+Air*.45f+FVector(0,0,1.35f));
	if(FMath::FRand()<.18f)
	{
		FRobotParticle E;E.Shape=ERobotFxShape::Shard;E.Pos=SurfacePos;E.Vel=Velocity*.65f+Air*.3f+N*.4f+FVector(Random(-.4f,.4f),Random(-.4f,.4f),Random(.8f,1.9f));
		E.Gravity=2.2f;E.Drag=.55f;E.bWorldCollision=true;E.Size0=FVector(.013f,.007f,.007f)*FMath::Sqrt(Scale);E.Size1=E.Size0*.2f;E.Stretch=.025f;
		E.Color0=FLinearColor(1.8f,.4f,.025f);E.Color1=FLinearColor(.2f,.01f,0);E.Life=Random(.45f,.9f);H->Spawn(E);
	}
}
