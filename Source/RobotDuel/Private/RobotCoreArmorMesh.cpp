#include "RobotCoreArmorMesh.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "DynamicMesh/MeshNormals.h"
#include "HAL/PlatformTime.h"

using namespace UE::Geometry;

namespace
{
	constexpr double WeldThickness=.001;
	struct FGridShell
	{
		const FRobotCoreArmorSnapshot& Grid;
		const TArray<float>& Upper;
		const TArray<float>& Lower;
		FDynamicMesh3& Mesh;
		TArray<int32> UpperIds,LowerIds;
		bool bFragment=false;

		FGridShell(const FRobotCoreArmorSnapshot& InGrid,const TArray<float>& InUpper,const TArray<float>& InLower,FDynamicMesh3& InMesh,bool Fragment)
			:Grid(InGrid),Upper(InUpper),Lower(InLower),Mesh(InMesh),bFragment(Fragment)
		{
			UpperIds.Init(INDEX_NONE,Upper.Num());LowerIds.Init(INDEX_NONE,Lower.Num());
			if(!Mesh.HasAttributes())Mesh.EnableAttributes();
			Mesh.Attributes()->EnableMaterialID();
		}
		bool Empty(int32 Node)const{return double(Upper[Node])-Lower[Node]<=WeldThickness;}
		FVector3d Position(int32 Node,bool Top)const
		{
			const int32 Y=Node%(Grid.NY+1),Z=Node/(Grid.NY+1);
			const double X=Empty(Node)?(double(Upper[Node])+Lower[Node])*.5:Top?Upper[Node]:Lower[Node];
			return FVector3d(X,(double(Y)/Grid.NY-.5)*Grid.Width,(double(Z)/Grid.NZ-.5)*Grid.Height);
		}
		int32 Vertex(int32 Node,bool Top)
		{
			int32& Id=(Top && !Empty(Node))?UpperIds[Node]:LowerIds[Node];
			if(Id==INDEX_NONE)Id=Mesh.AppendVertex(Position(Node,Top));
			return Id;
		}
		void Face(int32 A,bool Atop,int32 B,bool Btop,int32 C,bool Ctop,int32 Material)
		{
			const FVector3d P=Position(A,Atop),Q=Position(B,Btop),R=Position(C,Ctop);
			const FVector3d N=(R-P).Cross(Q-P);
			if(N.SquaredLength()<1.e-14)return;
			int32 Id=Mesh.AppendTriangle(Vertex(A,Atop),Vertex(B,Btop),Vertex(C,Ctop));
			if(Id<0)
			{
				// Two skins may pinch on a fully depleted edge while metal survives
				// on both sides. That is a geometrically valid zero-width crack,
				// but four faces cannot share an FDynamicMesh edge. Preserve every
				// visible face with separate vertex IDs; analytical material remains
				// authoritative, and this render-only mesh is never used for CSG.
				Id=Mesh.AppendTriangle(Mesh.AppendVertex(P),Mesh.AppendVertex(Q),Mesh.AppendVertex(R));
			}
			if(Id>=0)Mesh.Attributes()->GetMaterialID()->SetValue(Id,Material);
		}
		int32 SurfaceMaterial(int32 A,int32 B,int32 C,bool Top)const
		{
			if(bFragment)return 1;
			const double Original=Grid.Thickness*(Top?.5:-.5);
			const auto& H=Top?Upper:Lower;
			return FMath::Abs(H[A]-Original)>.01 || FMath::Abs(H[B]-Original)>.01 || FMath::Abs(H[C]-Original)>.01?1:0;
		}
		void Prism(int32 A,int32 B,int32 C,int32* Holes)
		{
			if(Empty(A) && Empty(B) && Empty(C)){if(Holes)++*Holes;return;}
			// UE uses edge2 cross edge1 for outward triangle normals.
			Face(A,true,C,true,B,true,SurfaceMaterial(A,B,C,true));
			Face(A,false,B,false,C,false,SurfaceMaterial(A,B,C,false));
		}
		void Boundary(int32 A,int32 B)
		{
			Face(A,true,B,true,B,false,1);Face(A,true,B,false,A,false,1);
		}
		void Append(int32* Holes=nullptr)
		{
			for(int32 Z=0;Z<Grid.NZ;++Z)for(int32 Y=0;Y<Grid.NY;++Y)
			{
				const int32 A=Z*(Grid.NY+1)+Y,B=A+1,D=A+Grid.NY+1,C=D+1;
				Prism(A,B,C,Holes);Prism(A,C,D,Holes);
			}
			// Counterclockwise perimeter in the YZ parameter plane.
			for(int32 Y=0;Y<Grid.NY;++Y)
			{
				Boundary(Y,Y+1);
				const int32 A=Grid.NZ*(Grid.NY+1)+Y;Boundary(A+1,A);
			}
			for(int32 Z=0;Z<Grid.NZ;++Z)
			{
				Boundary(Z*(Grid.NY+1)+Grid.NY,(Z+1)*(Grid.NY+1)+Grid.NY);
				Boundary((Z+1)*(Grid.NY+1),Z*(Grid.NY+1));
			}
		}
	};

	void Attributes(FDynamicMesh3& Mesh,const FRobotCoreArmorSnapshot& Grid)
	{
		if(!Mesh.HasAttributes())Mesh.EnableAttributes();
		auto* UV=Mesh.Attributes()->PrimaryUV();
		for(int32 T:Mesh.TriangleIndicesItr())
		{
			const FIndex3i V=Mesh.GetTriangle(T);const FVector3d N=Mesh.GetTriNormal(T);
			const int32 Projection=FMath::Abs(N.X)>=FMath::Abs(N.Y) && FMath::Abs(N.X)>=FMath::Abs(N.Z)?0:FMath::Abs(N.Y)>=FMath::Abs(N.Z)?1:2;
			FIndex3i E;
			for(int32 K=0;K<3;++K)
			{
				const FVector3d P=Mesh.GetVertex(V[K]);
				const FVector2f U=Projection==0?FVector2f(float(P.Y/Grid.Width+.5),float(P.Z/Grid.Height+.5)):
					Projection==1?FVector2f(float(P.X/Grid.Thickness+.5),float(P.Z/Grid.Height+.5)):
					FVector2f(float(P.Y/Grid.Width+.5),float(P.X/Grid.Thickness+.5));
				E[K]=UV->AppendElement(U);
			}
			UV->SetTriangle(T,E);
		}
		FMeshNormals::InitializeOverlayToPerTriangleNormals(Mesh.Attributes()->PrimaryNormals());
	}

	double RemovedVolume(const FRobotCoreArmorSnapshot& Grid,const TArray<float>& Difference)
	{
		double Total=0.;const double TriangleArea=double(Grid.Width)*Grid.Height/(2.*Grid.NY*Grid.NZ);
		for(int32 Z=0;Z<Grid.NZ;++Z)for(int32 Y=0;Y<Grid.NY;++Y)
		{
			const int32 A=Z*(Grid.NY+1)+Y,B=A+1,D=A+Grid.NY+1,C=D+1;
			Total+=TriangleArea*(Difference[A]+Difference[B]+Difference[C]+Difference[A]+Difference[C]+Difference[D])/3.;
		}
		return Total;
	}
}

void BuildRobotCoreArmorMesh(const FRobotCoreArmorSnapshot& Snapshot,FRobotCoreArmorBuild& Out)
{
	const double Began=FPlatformTime::Seconds();
	Out.Mesh.Clear();Out.Fragment.Clear();Out.Front=Snapshot.Front;Out.Back=Snapshot.Back;
	Out.Revision=Snapshot.Revision;Out.Generation=Snapshot.Generation;Out.Holes=0;Out.RemovedCm3=0.;
	const int64 Nodes=(int64(Snapshot.NY)+1)*(int64(Snapshot.NZ)+1);
	if(Snapshot.NY<1 || Snapshot.NZ<1 || Snapshot.NY>32 || Snapshot.NZ>32 || Snapshot.Width<=0 || Snapshot.Height<=0 || Snapshot.Thickness<=0 || Snapshot.Front.Num()!=Nodes || Snapshot.Back.Num()!=Nodes)
	{
		Out.BuildMs=(FPlatformTime::Seconds()-Began)*1000.;return;
	}
	FGridShell(Snapshot,Snapshot.Front,Snapshot.Back,Out.Mesh,false).Append(&Out.Holes);
	if(Snapshot.PreviousFront.Num()==Nodes && Snapshot.PreviousBack.Num()==Nodes)
	{
		TArray<float> FrontUpper,BackLower,Difference;FrontUpper.SetNumUninitialized(int32(Nodes));BackLower.SetNumUninitialized(int32(Nodes));Difference.SetNumUninitialized(int32(Nodes));
		for(int32 I=0;I<Nodes;++I)
		{
			FrontUpper[I]=FMath::Max(Snapshot.PreviousFront[I],Snapshot.Front[I]);
			BackLower[I]=FMath::Min(Snapshot.PreviousBack[I],Snapshot.Back[I]);
			Difference[I]=(FrontUpper[I]-Snapshot.Front[I])+(Snapshot.Back[I]-BackLower[I]);
		}
		Out.RemovedCm3=RemovedVolume(Snapshot,Difference);
		if(Out.RemovedCm3>1.e-6)
		{
			FGridShell(Snapshot,FrontUpper,Snapshot.Front,Out.Fragment,true).Append();
			FGridShell(Snapshot,Snapshot.Back,BackLower,Out.Fragment,true).Append();
		}
	}
	Attributes(Out.Mesh,Snapshot);Attributes(Out.Fragment,Snapshot);
	Out.BuildMs=(FPlatformTime::Seconds()-Began)*1000.;
}
