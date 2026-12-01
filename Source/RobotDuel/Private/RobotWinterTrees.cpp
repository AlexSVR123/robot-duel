// Frostpeak's conifers: the generated spruces and pines (Tools/Winter/make_conifer.py, imported to /Game/Winter) as
// living trees of ARobotVillageScenery. Each tree is four instances: the trunk (stands still, solid), the needle
// cards (one cluster: the crown sways, shivers when a shell passes, burns away), the snow on the boughs (shaken
// off, settles back in a storm) and the charred trunk a fire leaves. Trees outside the field are plain instances.
#include "RobotVillageScenery.h"
#include "RobotWinterArt.h"
#include "RobotArt.h"
#include "RobotFx.h"
#include "RobotDuelData.h"
#include "RobotProjectile.h" // FRobotShapes
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Math/RandomStream.h"

namespace
{
	struct FConiferKind { const TCHAR* Name; float Height, Reach, CrownZ, Freq; bool bNeedles; };
	const FConiferKind GConifers[] = {
		{ TEXT("spruce_a"), 14.5f, 3.3f, 0.5f, 0.55f, true },
		{ TEXT("spruce_b"), 17.8f, 2.5f, 0.55f, 0.5f, true },
		{ TEXT("spruce_c"), 10.5f, 3.4f, 0.55f, 0.6f, true },
		{ TEXT("spruce_y"), 5.6f, 1.7f, 0.5f, 0.95f, true },
		{ TEXT("pine_a"), 14.f, 3.4f, 0.78f, 0.6f, true },
		{ TEXT("pine_b"), 7.6f, 3.f, 0.7f, 0.8f, true },
		{ TEXT("snag"), 8.2f, 1.5f, 0.6f, 0.9f, false },
	};
}

int32 ARobotVillageScenery::ConiferKinds() { return UE_ARRAY_COUNT(GConifers); }

void ARobotVillageScenery::Conifer(const FVector2D& P, int32 Kind, float Sc, float YawDeg, bool bSolid, bool bFar)
{
	Kind = FMath::Clamp(Kind, 0, int32(UE_ARRAY_COUNT(GConifers)) - 1);
	const FConiferKind& K = GConifers[Kind];
	const FVector Base(P.Y * 100.f, P.X * 100.f, H(P) * 100.f - 12.f);
	const FTransform X(FRotator(0.f, YawDeg, 0.f), Base, FVector(Sc));
	UMaterialInterface* Bark = FRobotWinterArt::Material(Kind == 6 ? TEXT("MI_FP_BarkDead") : TEXT("MI_FP_Bark"));
	UMaterialInterface* Needles = FRobotWinterArt::Material(TEXT("M_FP_Needles"));
	UMaterialInterface* Snow = FRobotWinterArt::Material(TEXT("M_FP_TreeSnow"));
	UMaterialInterface* Char = FRobotWinterArt::Material(TEXT("MI_FP_Char"));
	if (bFar)
	{
		// beyond the field: one cheap spruce, no shadow from the needles' snow, no life
		const int32 G = 5000 + FMath::FloorToInt((P.X + 3000.f) / 220.f) + 40 * FMath::FloorToInt((P.Y + 3000.f) / 220.f);
		UStaticMesh* Tm = FRobotWinterArt::Conifer(TEXT("spruce_far"), TEXT("trunk"));
		UStaticMesh* Nm = FRobotWinterArt::Conifer(TEXT("spruce_far"), TEXT("needles"));
		UStaticMesh* Sm = FRobotWinterArt::Conifer(TEXT("spruce_far"), TEXT("snow"));
		if (!Nm || !Needles) { Tree(P, 3, Sc * 1.1f, false, true); return; }
		if (Tm && Bark) Add(FName(*FString::Printf(TEXT("cft_%d"), G)), Tm, Bark, X, false, false);
		const FName FarNeedleKey(*FString::Printf(TEXT("cfn_%d"), G));
		Add(FarNeedleKey, Nm, Needles, X, false, false);
		if(UInstancedStaticMeshComponent* C=Isms.FindRef(FarNeedleKey)){C->SetAffectDistanceFieldLighting(false);C->SetWorldPositionOffsetDisableDistance(12000);}
		if (Sm && Snow) Add(FName(*FString::Printf(TEXT("cfs_%d"), G)), Sm, Snow, X, false, false);
		return;
	}
	UStaticMesh* Tm = FRobotWinterArt::Conifer(K.Name, TEXT("trunk"));
	UStaticMesh* Nm = K.bNeedles ? FRobotWinterArt::Conifer(K.Name, TEXT("needles")) : nullptr;
	UStaticMesh* Sm = K.bNeedles ? FRobotWinterArt::Conifer(K.Name, TEXT("snow")) : nullptr;
	if (!Tm || !Bark || (K.bNeedles && (!Nm || !Needles)))
	{
		// the art is not imported: the old spruce stands in
		Tree(P, 3, Sc * K.Height / 13.f, bSolid, false);
		return;
	}
	const int32 G = TreeGroup(P);
	auto Key = [&](const TCHAR* Part) { return FName(*FString::Printf(TEXT("c%d%s_%d"), Kind, Part, G)); };

	FTree T;
	T.Base = Base; T.bFar = false; T.Look = 3;
	T.Height = K.Height * Sc * 100.f;
	T.Freq = K.Freq / FMath::Sqrt(Sc);
	T.Mass = Sc * K.Height / 13.f;
	T.Pivot = Base + FVector(0.f, 0.f, T.Height * 0.12f);
	T.Crown = Base + FVector(0.f, 0.f, T.Height * K.CrownZ);
	T.CrownR = K.Reach * Sc * 100.f;
	FCluster Cl; Cl.Rest = T.Crown; Cl.Radius = T.CrownR;
	T.Clusters.Add(Cl);
	auto Part = [&](FName PartKey, UStaticMesh* Mesh, UMaterialInterface* M, const FTransform& Tx, int32 Cluster, bool bShadow, bool bCollide, uint8 PartKind)
	{
		if (!Mesh || !M) return;
		FTransform Shown = Tx;
		if (PartKind == 3) Shown.SetScale3D(FVector(0.001f));
		const int32 I = Add(PartKey, Mesh, M, Shown, bCollide, bShadow);
		if (I == INDEX_NONE) return;
		if (TObjectPtr<UInstancedStaticMeshComponent>* C = Isms.Find(PartKey))
		{
			if(PartKind==1 || PartKind==2){C->Get()->SetAffectDistanceFieldLighting(false);C->Get()->SetWorldPositionOffsetDisableDistance(14000);}
			FPart Pt; Pt.Ism = C->Get(); Pt.Index = I; Pt.Rest = Tx; Pt.Cluster = Cluster; Pt.Kind = PartKind;
			T.Parts.Add(Pt);
		}
	};
	// the trunk never moves (its instance is not a part), so it can carry the collision
	Add(Key(bSolid ? TEXT("tc") : TEXT("t")), Tm, Bark, X, bSolid, true);
	if(bSolid)if(UInstancedStaticMeshComponent* C=Isms.FindRef(Key(TEXT("tc"))))C->ComponentTags.AddUnique(TEXT("NavTreeTrunk"));
	Part(Key(TEXT("n")), Nm, Needles, X, 0, true, false, 1);
	Part(Key(TEXT("s")), Sm, Snow, X, 0, false, false, 2);
	FTransform Xc = X; Xc.SetScale3D(FVector(Sc * 1.03f, Sc * 1.03f, Sc));
	Part(Key(TEXT("ch")), Tm, Char, Xc, -2, true, false, 3);
	const int32 Ti = Trees.Add(MoveTemp(T));
	TreeCells.FindOrAdd(FIntPoint(FMath::FloorToInt(Base.X / 2000.f), FMath::FloorToInt(Base.Y / 2000.f))).Add(Ti);
}
