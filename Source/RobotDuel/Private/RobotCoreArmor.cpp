#include "RobotCoreArmor.h"
#include "RobotCoreArmorMesh.h"
#include "RobotPawn.h"
#include "RobotArt.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "PhysicsEngine/AggregateGeom.h"
#include "Async/Async.h"
#include "HAL/PlatformTime.h"
#include "CoreGlobals.h"

using namespace UE::Geometry;
namespace
{
	// Game-thread counters; worker jobs own only snapshots and mesh values.
	int32 ActiveBuilds=0;
	uint64 LastCommitFrame=MAX_uint64;
	TArray<TWeakObjectPtr<AActor>> LiveFragments;
	TArray<TWeakObjectPtr<URobotCoreArmor>> Panels;
	bool ClipPlane(const FVector& O,const FVector& D,const FVector& N,double C,double& Enter,double& Exit,FVector& Normal)
	{
		const double Den=FVector::DotProduct(N,D),Num=C-FVector::DotProduct(N,O);
		if(FMath::Abs(Den)<1.e-10)return Num>=-1.e-6;
		const double T=Num/Den;
		if(Den<0){if(T>=Enter-1.e-6){Enter=FMath::Max(Enter,T);Normal=N.GetSafeNormal();}}else Exit=FMath::Min(Exit,T);
		return Enter<=Exit+1.e-6;
	}
	bool ClipBox(const FVector& O,const FVector& D,const FVector& Half,double& Enter,double& Exit)
	{
		FVector N;
		return ClipPlane(O,D,FVector(1,0,0),Half.X,Enter,Exit,N) && ClipPlane(O,D,FVector(-1,0,0),Half.X,Enter,Exit,N)
			&& ClipPlane(O,D,FVector(0,1,0),Half.Y,Enter,Exit,N) && ClipPlane(O,D,FVector(0,-1,0),Half.Y,Enter,Exit,N)
			&& ClipPlane(O,D,FVector(0,0,1),Half.Z,Enter,Exit,N) && ClipPlane(O,D,FVector(0,0,-1),Half.Z,Enter,Exit,N);
	}
}

const TArray<TWeakObjectPtr<URobotCoreArmor>>& URobotCoreArmor::ActivePanels(){return Panels;}

URobotCoreArmor* URobotCoreArmor::Create(ARobotPawn* Robot,int32 TileIndex,UStaticMeshComponent* Original)
{
	if(!Robot || !Original || !Original->GetStaticMesh() || !Robot->Tiles.IsValidIndex(TileIndex))return nullptr;
	auto* C=NewObject<URobotCoreArmor>(Robot);Robot->AddInstanceComponent(C);
	C->SetupAttachment(Original->GetAttachParent());C->SetMobility(EComponentMobility::Movable);
	C->PrimaryComponentTick.bCanEverTick=true;C->PrimaryComponentTick.bTickEvenWhenPaused=true;C->PrimaryComponentTick.TickGroup=TG_PostPhysics;
	C->SetCollisionEnabled(ECollisionEnabled::NoCollision);C->SetGenerateOverlapEvents(false);
	C->ComponentTags.Add(TEXT("Metal"));C->ComponentTags.Add(TEXT("DynamicCoreArmor"));
	const FBoxSphereBounds Bounds=Original->GetStaticMesh()->GetBounds();
	const FTransform Frame=Original->GetComponentTransform();
	const FVector Size=Bounds.BoxExtent*2.f*Frame.GetScale3D().GetAbs();
	FTransform PanelFrame(Frame.GetRotation(),Frame.TransformPosition(Bounds.Origin),FVector::OneVector);
	const float Outward=float(Size.X)*.5f;float Inward=-Outward;
	// Authored plate bounds include its rubber backing and fasteners. The backing
	// overlaps the Core body: treating it as armour would leave hidden metal after
	// a dent has already exposed the body's collider. Keep the outer face fixed and
	// fit the inner face outside every native torso collision mesh's local bounds.
	if(const auto* Part=Robot->Part(TEXT("torso")))for(const auto& M:Part->Meshes)
	{
		if(!M || M==Original || !M->GetStaticMesh() || M->GetCollisionResponseToChannel(ECC_Visibility)!=ECR_Block)continue;
		const FBox Box=M->GetStaticMesh()->GetBoundingBox();
		for(int K=0;K<8;++K)
		{
			const FVector Local(K&1?Box.Max.X:Box.Min.X,K&2?Box.Max.Y:Box.Min.Y,K&4?Box.Max.Z:Box.Min.Z);
			const FVector P=PanelFrame.InverseTransformPosition(M->GetComponentTransform().TransformPosition(Local));
			Inward=FMath::Max(Inward,float(P.X)+.1f);
		}
	}
	if(Inward>=Outward-.2f){C->DestroyComponent();return nullptr;}
	PanelFrame.SetLocation(PanelFrame.TransformPosition(FVector((Outward+Inward)*.5f,0,0)));
	C->ThicknessCm=Outward-Inward;C->WidthCm=FMath::Max(2.f,float(Size.Y));C->HeightCm=FMath::Max(2.f,float(Size.Z));
	C->BaseArmor=Robot->Tiles[TileIndex].Armor;
	// Keep approximately 2 cm detail, with a hard upper bound for every panel.
	C->GridY=FMath::Clamp(FMath::CeilToInt(C->WidthCm/2.f),12,24);
	C->GridZ=FMath::Clamp(FMath::CeilToInt(C->HeightCm/2.f),12,24);
	int32 ArmorSlot=0;
	const auto& Materials=Original->GetStaticMesh()->GetStaticMaterials();
	for(int32 I=0;I<Materials.Num();++I)if(Materials[I].MaterialSlotName.ToString().Contains(TEXT("Armor"))){ArmorSlot=I;break;}
	if(auto* Mat=Original->GetMaterial(ArmorSlot))
	{
		C->ArmorMaterial=UMaterialInstanceDynamic::Create(Mat->GetMaterial(),Robot);C->ArmorMaterial->CopyMaterialUniformParameters(Mat);C->SetMaterial(0,C->ArmorMaterial);
	}
	else C->SetMaterial(0,FRobotArt::Surface(Robot,FRobotSurface(Robot->Tiles[TileIndex].Base,.75f,.42f)));
	C->SetMaterial(1,FRobotArt::Surface(Robot,FRobotSurface(FLinearColor(.18f,.20f,.22f),.88f,.52f)));
	C->RegisterComponent();C->SetWorldTransform(PanelFrame);
	C->ResetArmor();return C;
}

void URobotCoreArmor::ResetArmor()
{
	Panels.AddUnique(this);
	++Generation;bActive=true;ReadyMesh.Reset();
	Front.Init(ThicknessCm*.5f,(GridY+1)*(GridZ+1));Back.Init(-ThicknessCm*.5f,Front.Num());
	AppliedFront=Front;AppliedBack=Back;Edits=Holes=0;++Revision;
	// A 12-triangle intact box avoids doing a full fine-grid build on the first hit.
	FRobotCoreArmorSnapshot S;S.NY=S.NZ=1;S.Width=WidthCm;S.Height=HeightCm;S.Thickness=ThicknessCm;
	S.Front.Init(ThicknessCm*.5f,4);S.Back.Init(-ThicknessCm*.5f,4);
	FRobotCoreArmorBuild B;BuildRobotCoreArmorMesh(S,B);SetMesh(MoveTemp(B.Mesh));Triangles=GetMesh()->TriangleCount();AppliedRevision=Revision;
	SetVisibility(true);SetComponentTickEnabled(PendingJobs>0);
}

void URobotCoreArmor::DeactivateArmor()
{
	Panels.Remove(this);
	bActive=false;++Generation;ReadyMesh.Reset();SetVisibility(false);SetComponentTickEnabled(false);
}
void URobotCoreArmor::SetArmorTint(const FLinearColor& Color)
{
	if(ArmorMaterial){ArmorMaterial->SetVectorParameterValue(TEXT("Color"),Color);ArmorMaterial->SetVectorParameterValue(TEXT("BaseColor"),Color);}
}
void URobotCoreArmor::EndPlay(const EEndPlayReason::Type Reason)
{
	DeactivateArmor();for(AActor* A:Fragments)if(IsValid(A))A->Destroy();Fragments.Reset();Super::EndPlay(Reason);
}

void URobotCoreArmor::Intervals(const FVector& Origin,const FVector& Direction,float MaxDistanceCm,TArray<FInterval>& Result)const
{
	Result.Reset();if(!bActive || Front.IsEmpty() || MaxDistanceCm<=0.f || Direction.IsNearlyZero())return;
	const FTransform Frame=GetComponentTransform();
	const FVector O=Frame.InverseTransformPosition(Origin),D=Frame.InverseTransformVector(Direction);
	double Begin=0,End=MaxDistanceCm;
	if(!ClipBox(O,D,FVector(ThicknessCm*.5f,WidthCm*.5f,HeightCm*.5f),Begin,End) || End-Begin<1.e-7)return;
	const double DY=WidthCm/GridY,DZ=HeightCm/GridZ;
	// Traverse only the cells crossed by the projected ray. A normal hit visits
	// one cell; a grazing shot visits at most GridY+GridZ, never the whole mesh.
	TArray<double,TInlineAllocator<70>> Events;Events.Add(Begin);Events.Add(End);
	if(FMath::Abs(D.Y)>1.e-10)for(int I=1;I<GridY;++I){const double T=(-WidthCm*.5+I*DY-O.Y)/D.Y;if(T>Begin && T<End)Events.Add(T);}
	if(FMath::Abs(D.Z)>1.e-10)for(int I=1;I<GridZ;++I){const double T=(-HeightCm*.5+I*DZ-O.Z)/D.Z;if(T>Begin && T<End)Events.Add(T);}
	Events.Sort();
	auto TestTriangle=[&](int A,int B,int C)
	{
		if(Front[A]-Back[A]<=.001f && Front[B]-Back[B]<=.001f && Front[C]-Back[C]<=.001f)return;
		auto Point=[&](int I,float X){return FVector(X,-WidthCm*.5+(I%(GridY+1))*DY,-HeightCm*.5+(I/(GridY+1))*DZ);};
		const FVector PA=Point(A,0),PB=Point(B,0),PC=Point(C,0);
		double Lo=Begin,Hi=End;FVector N=-D.GetSafeNormal();
		const FVector F0=Point(A,Front[A]),F1=Point(B,Front[B]),F2=Point(C,Front[C]);
		FVector NF=FVector::CrossProduct(F1-F0,F2-F0);if(NF.X<0)NF=-NF;
		const FVector B0=Point(A,Back[A]),B1=Point(B,Back[B]),B2=Point(C,Back[C]);
		FVector NB=FVector::CrossProduct(B1-B0,B2-B0);if(NB.X>0)NB=-NB;
		if(!ClipPlane(O,D,NF,FVector::DotProduct(NF,F0),Lo,Hi,N) || !ClipPlane(O,D,NB,FVector::DotProduct(NB,B0),Lo,Hi,N))return;
		const FVector V[]={PA,PB,PC};
		for(int E=0;E<3;++E){const FVector Edge=V[(E+1)%3]-V[E],Side(0,Edge.Z,-Edge.Y);if(!ClipPlane(O,D,Side,FVector::DotProduct(Side,V[E]),Lo,Hi,N))return;}
		if(Hi-Lo>1.e-6)Result.Add({Lo,Hi,Frame.TransformVectorNoScale(N).GetSafeNormal()});
	};
	for(int E=0;E+1<Events.Num();++E)
	{
		if(Events[E+1]-Events[E]<1.e-8)continue;
		const FVector Mid=O+D*((Events[E]+Events[E+1])*.5);
		const double FY=(Mid.Y+WidthCm*.5)/DY,FZ=(Mid.Z+HeightCm*.5)/DZ;
		const int Y=FMath::Clamp(FMath::FloorToInt(FY),0,GridY-1),Z=FMath::Clamp(FMath::FloorToInt(FZ),0,GridZ-1);
		// Include the neighbour on an exact grid boundary (including normal rays).
		const int Y0=FMath::Abs(FY-FMath::RoundToDouble(FY))<1.e-6?FMath::Max(0,Y-1):Y;
		const int Z0=FMath::Abs(FZ-FMath::RoundToDouble(FZ))<1.e-6?FMath::Max(0,Z-1):Z;
		for(int ZZ=Z0;ZZ<=Z;++ZZ)for(int YY=Y0;YY<=Y;++YY)
		{
			const int A=ZZ*(GridY+1)+YY,B=A+1,C=A+GridY+2,F=A+GridY+1;
			TestTriangle(A,B,C);TestTriangle(A,C,F);
		}
	}
	Result.Sort([](const FInterval& A,const FInterval& B){return A.Enter<B.Enter;});
	for(int I=1;I<Result.Num();)if(Result[I].Enter<=Result[I-1].Exit+1.e-5){Result[I-1].Exit=FMath::Max(Result[I-1].Exit,Result[I].Exit);Result.RemoveAt(I);}else ++I;
}

float URobotCoreArmor::MaterialPath(const FVector& Origin,const FVector& Direction)const
{
	TArray<FInterval> Hits;Intervals(Origin,Direction.GetSafeNormal(),100000.f,Hits);double Length=0;for(const auto& H:Hits)Length+=H.Exit-H.Enter;return float(Length);
}
bool URobotCoreArmor::TraceRay(const FVector& Origin,const FVector& Direction,float MaxDistanceCm,FHitResult& Hit)const
{
	const FVector Dir=Direction.GetSafeNormal();TArray<FInterval> Hits;Intervals(Origin,Dir,MaxDistanceCm,Hits);if(Hits.IsEmpty())return false;
	const auto& First=Hits[0];const FVector Point=Origin+Dir*First.Enter;
	Hit=FHitResult(GetOwner(),const_cast<URobotCoreArmor*>(this),Point,First.Normal);
	Hit.bBlockingHit=true;Hit.Distance=float(First.Enter);Hit.Time=Hit.Distance/FMath::Max(1.e-5f,MaxDistanceCm);Hit.TraceStart=Origin;Hit.TraceEnd=Origin+Dir*MaxDistanceCm;Hit.Location=Hit.ImpactPoint=Point;Hit.Normal=Hit.ImpactNormal=First.Normal;return true;
}

bool URobotCoreArmor::ApplyKineticHit(const FHitResult& Hit,const FVector& Direction,float Damage,float Pen,bool bRicochet)
{
	if(!bActive || Damage<=0.f)return false;const double Started=FPlatformTime::Seconds();
	const FTransform Frame=GetComponentTransform();const FVector Dir=Direction.GetSafeNormal(),P=Frame.InverseTransformPosition(Hit.ImpactPoint),D=Frame.InverseTransformVectorNoScale(Dir).GetSafeNormal();
	const float Path=MaterialPath(Hit.ImpactPoint-Dir*.05f,Dir),Armor=BaseArmor*Path/ThicknessCm;
	const bool Through=!bRicochet && Path>0.f && Pen>Armor;
	const float DY=WidthCm/GridY,DZ=HeightCm/GridZ,Cell=FMath::Max(DY,DZ);
	const float Radius=FMath::Clamp(2.f+FMath::Sqrt(Damage)*.46f,Cell*1.6f,FMath::Max(Cell*1.6f,FMath::Min(WidthCm,HeightCm)*.28f));
	const bool FromFront=D.X<0.f;
	FVector2D Along(D.Y,D.Z);const float Tangent=Along.Size();if(!Along.Normalize())Along=FVector2D(1,0);
	const FVector2D Side(-Along.Y,Along.X),Centre(P.Y,P.Z);
	const float Cos=FMath::Max(.15f,FMath::Abs(float(D.X)));
	// Calibrated to the existing game damage/plate durability: concentrated hits
	// can open a local path before the whole panel loses its native integrity.
	const float Depth=ThicknessCm*.18f*FMath::Clamp(Damage/10.f,.2f,2.f)*(.5f+.5f*FMath::Clamp(Pen/FMath::Max(1.f,Armor),0.f,1.f))*(bRicochet?.22f:1.f);
	const float Stretch=FMath::Clamp(1.f+Tangent/Cos*.55f,1.f,4.f);
	const float Trail=Through?ThicknessCm*Tangent/Cos:Radius*(Stretch-1.f);
	bool Changed=false;
	for(int Z=0;Z<=GridZ;++Z)for(int Y=0;Y<=GridY;++Y)
	{
		const int I=Z*(GridY+1)+Y;const FVector2D Offset(-WidthCm*.5f+Y*DY-Centre.X,-HeightCm*.5f+Z*DZ-Centre.Y);
		const float Forward=FVector2D::DotProduct(Offset,Along),Across=FVector2D::DotProduct(Offset,Side);
		// A sharp entrance and longer downstream tail follow the actual trajectory.
		const float Axial=Forward-FMath::Clamp(Forward,0.f,Trail);
		const float Ragged=1.f+.08f*FMath::Sin(Y*4.13f+Z*6.37f);
		const float Q=FMath::Sqrt(FMath::Square(Axial)+FMath::Square(Across))/(Radius*Ragged);
		if(Q>=1.45f)continue;
		const float Remaining=Front[I]-Back[I];if(Remaining<=.001f)continue;
		const float Weight=Q<1.f?1.f-Q*Q:FMath::Square((1.45f-Q)/.45f)*.1f;
		float Remove=Depth*Weight;
		if(Through)Remove=Remaining*(Q<=1.f?1.f:FMath::Clamp((1.45f-Q)/.45f,0.f,1.f));
		if(Remove<=.0001f)continue;
		if(FromFront)Front[I]=FMath::Max(Back[I],Front[I]-Remove);else Back[I]=FMath::Min(Front[I],Back[I]+Remove);
		Changed=true;
	}
	if(Changed){++Edits;++Revision;LastDirection=Dir;QueueBuild();}
	LastImpactMs=float((FPlatformTime::Seconds()-Started)*1000.);return Changed;
}

float URobotCoreArmor::RemainingFraction()const
{
	if(Front.IsEmpty())return 1.f;double Sum=0;
	for(int Z=0;Z<GridZ;++Z)for(int Y=0;Y<GridY;++Y)
	{
		const int A=Z*(GridY+1)+Y,B=A+1,C=A+GridY+2,D=A+GridY+1;
		Sum+=(2.*(Front[A]-Back[A])+Front[B]-Back[B]+2.*(Front[C]-Back[C])+Front[D]-Back[D])/6.;
	}
	return float(Sum/(GridY*GridZ*ThicknessCm));
}

void URobotCoreArmor::QueueBuild(){SetComponentTickEnabled(true);}
void URobotCoreArmor::TickComponent(float Dt,ELevelTick TickType,FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(Dt,TickType,TickFunction);if(!bActive)return;
	if(ReadyMesh && LastCommitFrame!=GFrameCounter)
	{
		auto Result=MoveTemp(ReadyMesh);
		if(Result->Generation==Generation && Result->Revision>AppliedRevision)
		{
			LastCommitFrame=GFrameCounter;const double Start=FPlatformTime::Seconds();
			SetMesh(MoveTemp(Result->Mesh));Triangles=GetMesh()->TriangleCount();Holes=Result->Holes;
			AppliedRevision=Result->Revision;AppliedFront=MoveTemp(Result->Front);AppliedBack=MoveTemp(Result->Back);
			LastBuildMs=float(Result->BuildMs);LastCollisionMs=0.f;
			if(Result->RemovedCm3>1.f && Result->Fragment.TriangleCount()>0)SpawnFragment(MoveTemp(Result->Fragment),Result->RemovedCm3);
			LastCommitMs=float((FPlatformTime::Seconds()-Start)*1000.);
		}
	}
	if(!ReadyMesh && PendingJobs==0 && AppliedRevision<Revision && ActiveBuilds<2)
	{
		FRobotCoreArmorSnapshot Snapshot;Snapshot.NY=GridY;Snapshot.NZ=GridZ;Snapshot.Width=WidthCm;Snapshot.Height=HeightCm;Snapshot.Thickness=ThicknessCm;
		Snapshot.Revision=Revision;Snapshot.Generation=Generation;Snapshot.Front=Front;Snapshot.Back=Back;Snapshot.PreviousFront=AppliedFront;Snapshot.PreviousBack=AppliedBack;
		++ActiveBuilds;++PendingJobs;const TWeakObjectPtr<URobotCoreArmor> Weak(this);
		Async(EAsyncExecution::ThreadPool,[Weak,Snapshot=MoveTemp(Snapshot)]()mutable
		{
			auto Result=MakeShared<FRobotCoreArmorBuild,ESPMode::ThreadSafe>();BuildRobotCoreArmorMesh(Snapshot,*Result);
			AsyncTask(ENamedThreads::GameThread,[Weak,Result]
			{
				--ActiveBuilds;
				if(auto* C=Weak.Get())
				{
					C->PendingJobs=FMath::Max(0,C->PendingJobs-1);
					if(C->bActive && Result->Generation==C->Generation){C->ReadyMesh=Result;C->SetComponentTickEnabled(true);}
					else if(C->bActive && C->AppliedRevision<C->Revision)C->QueueBuild();
				}
			});
		});
	}
	if(PendingJobs==0 && !ReadyMesh && AppliedRevision>=Revision)SetComponentTickEnabled(false);
}

void URobotCoreArmor::SpawnFragment(FDynamicMesh3&& Mesh,double VolumeCm3)
{
	Fragments.RemoveAll([](const TObjectPtr<AActor>& A){return !IsValid(A);});
	LiveFragments.RemoveAll([](const TWeakObjectPtr<AActor>& A){return !A.IsValid();});
	if(LiveFragments.Num()>=24)return;
	const FVector3d Centre=Mesh.GetBounds().Center();FKAggregateGeom Agg;FKConvexElem Hull;
	// Sample a bounded convex hull for physics; the render chip keeps the actual
	// removed surface. Debris never blocks native bullet queries.
	const int32 Stride=FMath::Max(1,Mesh.VertexCount()/48);int32 Index=0;
	for(int V:Mesh.VertexIndicesItr()){const FVector3d P=Mesh.GetVertex(V)-Centre;Mesh.SetVertex(V,P);if(Index++%Stride==0)Hull.VertexData.Add(FVector(P));}
	if(Hull.VertexData.Num()<4)return;Hull.UpdateElemBox();Agg.ConvexElems.Add(MoveTemp(Hull));
	auto* A=GetWorld()->SpawnActor<AActor>();if(!A)return;A->Tags.Add(TEXT("RobotDamageDebris"));A->Tags.Add(TEXT("CoreArmorFragment"));A->SetLifeSpan(6.f);
	auto* C=NewObject<UDynamicMeshComponent>(A);A->SetRootComponent(C);A->AddInstanceComponent(C);C->SetMobility(EComponentMobility::Movable);
	C->SetMaterial(0,GetMaterial(0));C->SetMaterial(1,GetMaterial(1));C->SetMesh(MoveTemp(Mesh));C->CollisionType=CTF_UseSimpleAsComplex;
	C->SetSimpleCollisionShapes(Agg,false);C->SetCollisionProfileName(TEXT("PhysicsActor"));C->SetCollisionResponseToChannel(ECC_Visibility,ECR_Ignore);C->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore);
	C->RegisterComponent();C->SetWorldTransform(FTransform(GetComponentQuat(),GetComponentTransform().TransformPosition(FVector(Centre))));C->UpdateCollision(false);
	const float Mass=FMath::Clamp(float(VolumeCm3*.00785),.02f,25.f);C->SetMassOverrideInKg(NAME_None,Mass);C->SetLinearDamping(.2f);C->SetAngularDamping(.4f);C->SetSimulatePhysics(true);
	C->SetPhysicsLinearVelocity(LastDirection*FMath::FRandRange(180.f,420.f));C->SetPhysicsAngularVelocityInRadians(FMath::VRand()*6.f);
	Fragments.Add(A);LiveFragments.Add(A);
}
