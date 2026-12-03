#include "RobotDynamicArmor.h"
#include "RobotHitFeedback.h"
#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "RobotSound.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "Operations/MeshBoolean.h"
#include "Operations/LocalPlanarSimplify.h"
#include "MeshQueries.h"
#include "MeshBoundaryLoops.h"
#include "CompGeom/PolygonTriangulation.h"
#include "PhysicsEngine/AggregateGeom.h"
#include "UDynamicMesh.h"
#include "Engine/World.h"
#include "HAL/PlatformTime.h"

using namespace UE::Geometry;
namespace
{
	void Attributes(FDynamicMesh3& M,int32 Material)
	{
		M.EnableAttributes();M.Attributes()->EnableMaterialID();
		auto* UV=M.Attributes()->PrimaryUV();
		for(int32 T:M.TriangleIndicesItr())
		{
			M.Attributes()->GetMaterialID()->SetValue(T,Material);const FIndex3i V=M.GetTriangle(T);FIndex3i E;
			for(int K=0;K<3;++K){const FVector3d P=M.GetVertex(V[K]);E[K]=UV->AppendElement(FVector2f(float(P.Y/260.+.5),float(P.Z/220.+.5)));}UV->SetTriangle(T,E);
		}
		FMeshNormals::InitializeOverlayToPerTriangleNormals(M.Attributes()->PrimaryNormals());
	}
	void Tri(FDynamicMesh3& M,int A,int B,int C,const FVector3d& Out)
	{
		// GeometryCore uses Unreal's left-handed winding: edge2 cross edge1.
		if((M.GetVertex(C)-M.GetVertex(A)).Cross(M.GetVertex(B)-M.GetVertex(A)).Dot(Out)<0)Swap(B,C);
		M.AppendTriangle(A,B,C);
	}
	FDynamicMesh3 PlateMesh(float Thickness)
	{
		FDynamicMesh3 M;
		for(int X=0;X<2;++X)for(int Y=0;Y<2;++Y)for(int Z=0;Z<2;++Z)M.AppendVertex(FVector3d((X-.5)*Thickness,(Y-.5)*260.,(Z-.5)*220.));
		auto Face=[&](int A,int B,int C,int D,FVector3d N){Tri(M,A,B,C,N);Tri(M,A,C,D,N);};
		Face(0,1,3,2,FVector3d(-1,0,0));Face(4,6,7,5,FVector3d(1,0,0));
		Face(0,4,5,1,FVector3d(0,-1,0));Face(2,3,7,6,FVector3d(0,1,0));
		Face(0,2,6,4,FVector3d(0,0,-1));Face(1,5,7,3,FVector3d(0,0,1));
		Attributes(M,0);return M;
	}
	FDynamicMesh3 Bowl(const FVector3d& P,const FVector3d& N,const FVector3d& Along,double Depth,double Radius,int Seed,double Thickness)
	{
		FDynamicMesh3 M;const FVector3d Side=N.Cross(Along).GetSafeNormal();
		// Keep the excavating volume connected to the outside even at the bottom
		// of a deep existing cavity; its deepest point still advances only Depth.
		const double Rn=FMath::Max3(Depth*.8,Radius*.65,(Thickness*.5+.75-P.Dot(N)+Depth)*.5),Aspect=FMath::Min(2.8,1.+Depth*.06);
		const FVector3d Centre=P+N*(Rn-Depth);
		constexpr int Around=16,Lat=8;
		const int Top=M.AppendVertex(Centre+N*Rn),Bottom=M.AppendVertex(Centre-N*Rn);
		for(int L=1;L<Lat;++L)for(int I=0;I<Around;++I)
		{
			const double A=I*2.*PI/Around,B=L*PI/Lat;
			const double Rag=1.+.055*FMath::Sin(A*7.+Seed)+.035*FMath::Cos(A*11.-Seed);
			M.AppendVertex(Centre+N*(Rn*FMath::Cos(B))+(Along*(FMath::Cos(A)*Aspect)+Side*FMath::Sin(A))*(Radius*Rag*FMath::Sin(B)));
		}
		auto V=[](int L,int I){return 2+(L-1)*Around+(I+Around)%Around;};
		for(int I=0;I<Around;++I)
		{
			Tri(M,Top,V(1,I),V(1,I+1),M.GetVertex(V(1,I))-Centre);
			Tri(M,Bottom,V(Lat-1,I+1),V(Lat-1,I),M.GetVertex(V(Lat-1,I))-Centre);
			for(int L=1;L<Lat-1;++L)
			{
				const int A=V(L,I),B=V(L,I+1),C=V(L+1,I+1),D=V(L+1,I);
				const FVector3d Out=(M.GetVertex(A)+M.GetVertex(C))*.5-Centre;
				Tri(M,A,B,C,Out);Tri(M,A,C,D,Out);
			}
		}
		Attributes(M,1);return M;
	}
	FDynamicMesh3 Punch(const FVector3d& P,const FVector3d& D,const FVector3d& N,double Radius,double Thickness,int Seed)
	{
		FDynamicMesh3 M;
		FVector3d A=N-D*N.Dot(D);A.Normalize();if(A.IsNearlyZero())A=FVector3d(0,1,0);
		const FVector3d B=D.Cross(A).GetSafeNormal();
		const double Cos=FMath::Max(.12,FMath::Abs(D.X));
		const double Extra=Radius/Cos+3.,Length=Thickness/Cos+Extra*2.;
		const FVector3d Start=P-D*Extra;
		constexpr int Sides=24;
		for(int K=0;K<2;++K)for(int I=0;I<Sides;++I)
		{
			const double T=I*2.*PI/Sides,Rag=1.+.08*FMath::Sin(T*7.+Seed)+.045*FMath::Cos(T*11.-Seed);
			M.AppendVertex(Start+D*(Length*K)+(A*FMath::Cos(T)+B*FMath::Sin(T))*(Radius*Rag*(K?1.12:1.)));
		}
		const int Front=M.AppendVertex(Start),Back=M.AppendVertex(Start+D*Length);
		for(int I=0;I<Sides;++I)
		{
			int J=(I+1)%Sides;Tri(M,Front,J,I,-D);Tri(M,Back,Sides+I,Sides+J,D);
			const FVector3d Out=(M.GetVertex(I)+M.GetVertex(J))*.5-Start;
			Tri(M,I,J,Sides+J,Out);Tri(M,I,Sides+J,Sides+I,Out);
		}
		Attributes(M,1);return M;
	}
	double Volume(const FDynamicMesh3& M){return FMath::Abs(TMeshQueries<FDynamicMesh3>::GetVolumeArea(M).X);}
	void CompressPlanar(FDynamicMesh3& M)
	{
		FDynamicMesh3 Compact=M;const double Before=Volume(M);const auto Bounds=M.GetBounds();
		// Per-face normal/UV seams are regenerated below. Retaining those seams
		// would prevent geometric planar cleanup even with preservation disabled.
		Compact.DiscardAttributes();Compact.DiscardVertexNormals();
		TSet<int32> Edges;for(int E:Compact.EdgeIndicesItr())Edges.Add(E);
		FLocalPlanarSimplify::CollapseDegenerateEdges(Compact,Edges,true,1.e-6);
		FLocalPlanarSimplify Simplify;Simplify.SimplificationAngleTolerance=.001;Simplify.TryToImproveTriQualityThreshold=0;
		Simplify.bPreserveOverlayUVs=false;Simplify.bPreserveVertexUVs=false;Simplify.bPreserveVertexNormals=false;Simplify.bPreserveTriangleGroups=false;
		Simplify.SimplifyAlongEdges(Compact,Edges);Compact.CompactInPlace();
		if(Compact.IsClosed() && FMath::Abs(Volume(Compact)-Before)<FMath::Max(.00001,Before*1.e-8))
		{
			Attributes(Compact,1);
			for(int T:Compact.TriangleIndicesItr())
			{
				FVector3d A,B,C;Compact.GetTriVertices(T,A,B,C);
				if((FMath::Abs(A.X-Bounds.Max.X)<.0001 && FMath::Abs(B.X-Bounds.Max.X)<.0001 && FMath::Abs(C.X-Bounds.Max.X)<.0001) || (FMath::Abs(A.X-Bounds.Min.X)<.0001 && FMath::Abs(B.X-Bounds.Min.X)<.0001 && FMath::Abs(C.X-Bounds.Min.X)<.0001))Compact.Attributes()->GetMaterialID()->SetValue(T,0);
			}
			M=MoveTemp(Compact);
		}
	}
	bool SealBooleanGaps(FDynamicMesh3& M,double Radius)
	{
		if(M.IsClosed())return true;
		FDynamicMeshEditor Editor(&M);FDynamicMeshEditResult Split;Editor.SplitBowties(Split);
		FMeshBoundaryLoops Boundary(&M);if(Boundary.bAborted || Boundary.bSawOpenSpans)return false;
		for(const auto& Loop:Boundary.Loops)
		{
			if(Loop.Vertices.Num()<3 || Loop.Vertices.Num()>64)return false;
			TArray<FVector3d> Points;for(int V:Loop.Vertices)Points.Add(M.GetVertex(V));
			FVector3d Normal,Centre;const double Area=PolygonTriangulation::ComputePolygonPlane(Points,Normal,Centre);
			// Recover only local, planar missing faces from the boolean. Curved or
			// remote boundaries are not invented. Volume and through-ray checks below
			// independently prevent a cap from replacing removed material.
			if(FMath::Abs(Area)>Radius*Radius*4.)return false;
			for(const auto& P:Points)if((P-Centre).Length()>Radius*5. || FMath::Abs((P-Centre).Dot(Normal))>.005)return false;
			TArray<FIndex3i> Tris;PolygonTriangulation::TriangulateSimplePolygon(Points,Tris,true);
			for(const auto& Indices:Tris)
			{
				const FIndex3i Verts(Loop.Vertices[Indices.A],Loop.Vertices[Indices.B],Loop.Vertices[Indices.C]);
				const int T=M.AppendTriangle(Verts);if(T<0)return false;M.Attributes()->GetMaterialID()->SetValue(T,1);FIndex3i UV;
				for(int K=0;K<3;++K){const FVector3d P=M.GetVertex(Verts[K]);UV[K]=M.Attributes()->PrimaryUV()->AppendElement(FVector2f(float(P.Y/260.+.5),float(P.Z/220.+.5)));}M.Attributes()->PrimaryUV()->SetTriangle(T,UV);
			}
		}
		return M.IsClosed();
	}
	// Two-sided ray / triangle crossings. Pair unique crossings of the closed
	// solid, including separated ligaments; no decal or HP mask participates.
	double SolidPath(const FDynamicMesh3& M,const FVector3d& O,const FVector3d& D)
	{
		TArray<double> Hits;
		for(int T:M.TriangleIndicesItr())
		{
			FVector3d A,B,C;M.GetTriVertices(T,A,B,C);const FVector3d E=B-A,F=C-A,H=D.Cross(F);const double Det=E.Dot(H);
			if(FMath::Abs(Det)<1.e-10)continue;
			const double Inv=1./Det;const FVector3d S=O-A;const double U=S.Dot(H)*Inv;if(U< -1.e-7 || U>1.+1.e-7)continue;
			const FVector3d Q=S.Cross(E);const double V=D.Dot(Q)*Inv;if(V< -1.e-7 || U+V>1.+1.e-7)continue;
			const double Dist=F.Dot(Q)*Inv;if(Dist>=0 && Dist<5000)Hits.Add(Dist);
		}
		Hits.Sort();TArray<double> Unique;
		for(double T:Hits)if(Unique.IsEmpty() || T-Unique.Last()>.001)Unique.Add(T);
		double Total=0;for(int I=0;I+1<Unique.Num();I+=2)Total+=Unique[I+1]-Unique[I];return Total;
	}
}

bool URobotDynamicArmor::Supported(const FString& Id){return Id==TEXT("mg") || Id==TEXT("autocannon") || Id==TEXT("railgun") || Id==TEXT("gauss");}
URobotDynamicArmor* URobotDynamicArmor::Create(ARobotPawn* R,const FVector& Centre,const FQuat& Rotation)
{
	auto* C=NewObject<URobotDynamicArmor>(R);R->AddInstanceComponent(C);C->SetupAttachment(R->GetRootComponent());
	C->SetMobility(EComponentMobility::Movable);C->SetCollisionProfileName(TEXT("BlockAll"));C->ComponentTags.Add(TEXT("Metal"));
	C->bUseAsyncCooking=false;C->SetDeferredCollisionUpdatesEnabled(true,false);C->SetComplexAsSimpleCollisionEnabled(true,false);
	C->SetMaterial(0,FRobotArt::Surface(R,FRobotSurface(FLinearColor(.55f,.58f,.61f),.72f,.4f)));
	C->SetMaterial(1,FRobotArt::Surface(R,FRobotSurface(FLinearColor(.17f,.20f,.22f),.85f,.34f)));
	C->RegisterComponent();C->SetWorldTransform(FTransform(Rotation,Centre));C->ResetSolid();return C;
}
void URobotDynamicArmor::ResetSolid()
{
	for(AActor* A:Fragments)if(IsValid(A))A->Destroy();Fragments.Reset();
	Cuts=ThroughCuts=FailedCuts=0;RemovedKg=0;LastPathCm=ThicknessCm;LastArmor=BaseArmor;bLastThrough=false;
	SetMesh(PlateMesh(ThicknessCm));UpdateCollision(false);
}
float URobotDynamicArmor::MaterialPath(const FVector& Start,const FVector& Dir)const
{
	double Path=0;const FTransform T=GetComponentTransform();
	ProcessMesh([&](const FDynamicMesh3& M){Path=SolidPath(M,FVector3d(T.InverseTransformPosition(Start)),FVector3d(T.InverseTransformVectorNoScale(Dir).GetSafeNormal()));});return float(Path);
}
bool URobotDynamicArmor::Excise(const FHitResult& Hit,const FVector& Direction,float Depth,float Radius,bool Through)
{
	if(Cuts>=64){++FailedCuts;return false;} // Explicit prototype budget; retained solid remains authoritative.
	const double Begin=FPlatformTime::Seconds();const FTransform T=GetComponentTransform();
	const FVector3d P(T.InverseTransformPosition(Hit.ImpactPoint)),D(T.InverseTransformVectorNoScale(Direction).GetSafeNormal()),N(T.InverseTransformVectorNoScale(Hit.ImpactNormal).GetSafeNormal());
	// A deeply undermined rim tears away with the final plug. Keep this
	// prototype fracture profile outside the old cavity's overlapping lips.
	if(Through && LastPathCm*FMath::Abs(D.X)<ThicknessCm*.6f)Radius*=1.65f;
	FVector3d Along=D-N*D.Dot(N);if(!Along.Normalize())Along=FVector3d(0,1,0);
	FDynamicMesh3 Original;ProcessMesh([&](const FDynamicMesh3& M){Original=M;});
	const FVector3d PlateNormal(D.X<0?1.:-1.,0,0);
	FVector3d BowlAlong=D-PlateNormal*D.Dot(PlateNormal);if(!BowlAlong.Normalize())BowlAlong=FVector3d(0,1,0);
	FDynamicMesh3 Remain,Plug;
	const double Before=Volume(Original);double After=Before,Removed=0;bool Accepted=false;
	// Jagged fracture profiles have several equally valid shapes. A bounded retry
	// avoids committing a numerically broken boolean; impact point and depth stay fixed.
	for(int Attempt=0;Attempt<3 && !Accepted;++Attempt)
	{
		FDynamicMesh3 Cutter=Through?Punch(P,D,N,Radius,ThicknessCm,Cuts+Attempt*17):Bowl(P,PlateNormal,BowlAlong,Depth,Radius,Cuts+Attempt*17,ThicknessCm);
		Remain=FDynamicMesh3();Plug=FDynamicMesh3();
		FMeshBoolean Sub(&Original,&Cutter,&Remain,FMeshBoolean::EBooleanOp::Difference);
		FMeshBoolean Inter(&Original,&Cutter,&Plug,FMeshBoolean::EBooleanOp::Intersect);
		Sub.bSimplifyAlongNewEdges=Inter.bSimplifyAlongNewEdges=Attempt==2;
		const bool SubOK=Sub.Compute(),InterOK=Inter.Compute();
		const bool Good=(SubOK || Sub.CreatedBoundaryEdges.Num()>0) && (InterOK || Inter.CreatedBoundaryEdges.Num()>0) && SealBooleanGaps(Remain,Radius) && SealBooleanGaps(Plug,Radius) && Plug.TriangleCount()>0 && (!Through || SolidPath(Remain,P-D*.2,D)<.01);
		if(Good){CompressPlanar(Remain);CompressPlanar(Plug);}
		After=Volume(Remain);Removed=Volume(Plug);LastConservationError=float(FMath::Abs(Before-After-Removed)/FMath::Max(1.,Removed));
		Accepted=Good && Removed>.001 && LastConservationError<.002 && Remain.TriangleCount()<=16000;
		if(!Accepted)UE_LOG(LogTemp,Verbose,TEXT("DYNAMIC_ARMOR retry=%d good=%d sub=%d inter=%d closed=%d/%d tris=%d/%d boundary=%d/%d error=%.6f"),Attempt,Good,SubOK,InterOK,Remain.IsClosed(),Plug.IsClosed(),Remain.TriangleCount(),Plug.TriangleCount(),Sub.CreatedBoundaryEdges.Num(),Inter.CreatedBoundaryEdges.Num(),LastConservationError);
	}
	if(!Accepted){LastBooleanMs=float((FPlatformTime::Seconds()-Begin)*1000.);++FailedCuts;UE_LOG(LogTemp,Warning,TEXT("DYNAMIC_ARMOR rejected all candidates at cut=%d cpu_ms=%.3f; original solid and collision retained"),Cuts+1,LastBooleanMs);return false;}
	FMeshNormals::InitializeOverlayToPerTriangleNormals(Remain.Attributes()->PrimaryNormals());
	FMeshNormals::InitializeOverlayToPerTriangleNormals(Plug.Attributes()->PrimaryNormals());
	LastBooleanMs=float((FPlatformTime::Seconds()-Begin)*1000.);
	SetMesh(MoveTemp(Remain));const double Cook=FPlatformTime::Seconds();UpdateCollision(false);LastCollisionMs=float((FPlatformTime::Seconds()-Cook)*1000.);
	LastRemovedCm3=float(Removed);RemovedKg+=float(Removed*.00785);++Cuts;if(Through)++ThroughCuts;
	SpawnFragment(MoveTemp(Plug),Direction,Hit.ImpactNormal,Through);
	if(auto* R=Cast<ARobotPawn>(GetOwner()))if(R->Tiles.Num())R->Tiles[0].Hp=R->Tiles[0].MaxHp*float(After/(ThicknessCm*260.*220.));
	UE_LOG(LogTemp,Display,TEXT("DYNAMIC_ARMOR cut=%d through=%d path_cm=%.3f effective_armour=%.3f removed_cm3=%.3f boolean_ms=%.3f collision_ms=%.3f volume_error=%.7f"),Cuts,Through,LastPathCm,LastArmor,LastRemovedCm3,LastBooleanMs,LastCollisionMs,LastConservationError);
	return true;
}
void URobotDynamicArmor::SpawnFragment(FDynamicMesh3&& Mesh,const FVector& Dir,const FVector& Normal,bool Through)
{
	while(Fragments.Num()>=12){if(IsValid(Fragments[0]))Fragments[0]->Destroy();Fragments.RemoveAt(0);}
	const FVector3d Centre=Mesh.GetBounds().Center();const double Mass=FMath::Max(Volume(Mesh)*.00785,.02);
	FKAggregateGeom Agg;FKConvexElem Convex;
	for(int V:Mesh.VertexIndicesItr()){const FVector3d P=Mesh.GetVertex(V)-Centre;Mesh.SetVertex(V,P);Convex.VertexData.Add(FVector(P));}
	Convex.UpdateElemBox();Agg.ConvexElems.Add(Convex);
	auto* A=GetWorld()->SpawnActor<AActor>();A->Tags.Add(TEXT("RobotDamageDebris"));A->Tags.Add(TEXT("DynamicArmorFragment"));A->SetLifeSpan(15.f);
	auto* C=NewObject<UDynamicMeshComponent>(A);A->SetRootComponent(C);A->AddInstanceComponent(C);C->SetMobility(EComponentMobility::Movable);
	C->SetMaterial(0,GetMaterial(0));C->SetMaterial(1,GetMaterial(1));C->SetMesh(MoveTemp(Mesh));
	C->CollisionType=CTF_UseSimpleAsComplex;C->SetSimpleCollisionShapes(Agg,false);C->SetCollisionProfileName(TEXT("PhysicsActor"));
	C->SetCollisionResponseToChannel(ECC_Visibility,ECR_Ignore);C->SetCollisionResponseToChannel(ECC_Pawn,ECR_Ignore);C->BodyInstance.bUseCCD=true;C->RegisterComponent();
	C->SetWorldTransform(FTransform(GetComponentQuat(),GetComponentTransform().TransformPosition(FVector(Centre))));C->UpdateCollision(false);
	C->SetMassOverrideInKg(NAME_None,float(Mass));C->SetLinearDamping(.25f);C->SetAngularDamping(.4f);C->SetSimulatePhysics(true);
	C->SetPhysicsLinearVelocity((Through?Dir.GetSafeNormal():(Normal*.6f-Dir*.4f).GetSafeNormal())*FMath::FRandRange(240.f,650.f));
	C->SetPhysicsAngularVelocityInRadians(FMath::VRand()*5.f);Fragments.Add(A);
}
FImpactResult URobotDynamicArmor::Impact(URobotCombatSubsystem* C,ARobotPawn* Shooter,const FRobotShot& Shot,const FHitResult& Hit,const FVector& Direction,float Damage,int32 Bounces)
{
	FImpactResult Out;Out.bHitSomething=true;Out.Normal=Hit.ImpactNormal;auto* R=Cast<ARobotPawn>(GetOwner());
	if(!R || R->bSafe || R->bDead || C->Friendly(R,Shooter))return Out;
	FRobotHitFeedback::Confirm(Shooter,R,Damage);
	LastEntry=Hit.ImpactPoint;LastPathCm=MaterialPath(Hit.ImpactPoint-Direction*.2f,Direction);LastArmor=BaseArmor*LastPathCm/ThicknessCm;
	const auto& Rules=URobotDuelDataSubsystem::D(this).Rules;
	const float Cos=FMath::Abs(FVector::DotProduct(Direction,Hit.ImpactNormal));
	const bool Ric=Bounces<Rules.Ricochet.MaxBounces && FMath::FRand()<URobotDuelDataSubsystem::RicochetChance(Rules,.35f,Shot.Def.Ric,Cos,Shot.Pen,BaseArmor);
	const bool Through=!Ric && Shot.Pen>LastArmor;
	const float Radius=FMath::Clamp(2.5f+FMath::Sqrt(FMath::Max(0.f,Damage))*.75f,3.f,12.f);
	const float Depth=ThicknessCm*.16f*FMath::Clamp(Damage/10.f,.3f,2.f)*(.5f+.5f*FMath::Clamp(Shot.Pen/FMath::Max(1.f,LastArmor),0.f,1.f))*(Ric?.22f:1.f);
	bLastThrough=false;
	const bool Removed=Excise(Hit,Direction,Depth,Radius,Through);
	R->Torso().ImpactTime=GetWorld()->GetTimeSeconds();R->Torso().ImpactPoint=Hit.ImpactPoint;R->Torso().ImpactDir=Direction;
	if(Ric)++R->Tally.Rics;else if(Shooter)++Shooter->Tally.Hits;
	FRobotFx::ImpactDebris(this,Hit.ImpactPoint,Direction,Hit.ImpactNormal,Damage,Removed && Through,Ric,ERobotBlastSurface::Metal,Shot.Def.Speed);
	FRobotSound::Impact(this,ERobotSurface::Metal,Damage,Ric,Hit.ImpactPoint);
	Out.bRic=Ric;
	if(Removed)
	{
		bLastThrough=Through;Out.bPenetrated=Through;
		if(Through)
		{
			const float Fraction=FMath::Clamp((Shot.Pen-LastArmor)/FMath::Max(1.f,Shot.Pen),0.f,1.f);
			FHitResult Inner;
			// The newly cooked triangle collision must actually admit this ray.
			// Resolve only the residual shot, once, through the normal inner-part path.
			if(C->FirstHit(Hit.ImpactPoint-Direction*.1f,Direction,4.f,Shooter,Inner) && Inner.GetComponent()!=this)
			{
				FRobotShot Residual=Shot;Residual.Pen=FMath::Max(0.f,Shot.Pen-LastArmor);Residual.Damage=Damage*Fraction;
				C->Impact(Shooter,Residual,Inner,Direction,Residual.Damage,false,Bounces);
			}
		}
	}
	return Out;
}
void URobotDynamicArmor::EndPlay(const EEndPlayReason::Type Reason)
{
	for(AActor* A:Fragments)if(IsValid(A))A->Destroy();Fragments.Reset();Super::EndPlay(Reason);
}
