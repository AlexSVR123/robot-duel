// Sculpted lobbed rounds: turns the designs in RobotShellShapes.h into runtime static meshes and hangs them on a
// round in flight (ARobotProjectile::SetupLook, kind "shell").
//
// One UStaticMesh per material layer of a model, built once per process and shared by every round. Rounds never
// collide by their mesh (the projectile traces its own path), so the meshes carry no collision. The paints are a
// handful of shared material instances, so a salvo of bomblets costs no new materials.

#include "RobotShellArt.h"
#include "RobotShellShapes.h"
#include "RobotArt.h"
#include "RobotDuelTypes.h"
#include "RobotProjectile.h" // FRobotShapes

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "GameFramework/Actor.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "UObject/Package.h"

namespace
{
	TAutoConsoleVariable<int32> CVarSculptedShells(TEXT("rd.SculptedShells"), 1,
		TEXT("1: grenades, mortar bombs and bomblets are the sculpted models of RobotShellShapes.h. 0: the old plain block. Applies to rounds fired afterwards."), ECVF_Default);

	/** Same recipe as the sculpted frames and guns: both windings (each with its outward normal), box-projected UVs. */
	UStaticMesh* ShellBake(const RDCore::Kit& K, const FString& Name)
	{
		if (K.T.empty()) return nullptr;
		FMeshDescription MD;
		FStaticMeshAttributes Attr(MD);
		Attr.Register();
		TVertexAttributesRef<FVector3f> Pos = Attr.GetVertexPositions();
		TVertexInstanceAttributesRef<FVector3f> Nrm = Attr.GetVertexInstanceNormals();
		TVertexInstanceAttributesRef<FVector3f> Tan = Attr.GetVertexInstanceTangents();
		TVertexInstanceAttributesRef<float> Sgn = Attr.GetVertexInstanceBinormalSigns();
		TVertexInstanceAttributesRef<FVector2f> UVs = Attr.GetVertexInstanceUVs();
		UVs.SetNumChannels(1);
		const FPolygonGroupID Group = MD.CreatePolygonGroup();
		Attr.GetPolygonGroupMaterialSlotNames()[Group] = FName(TEXT("Body"));
		MD.ReserveNewVertices(int32(K.T.size()) * 3);
		MD.ReserveNewVertexInstances(int32(K.T.size()) * 3);
		for (const RDCore::Tri& Tr : K.T)
		{
			FVertexInstanceID Ids[3];
			for (int32 I = 0; I < 3; ++I)
			{
				const RDCore::V3& W = Tr.P[I];
				const FVector3f N = FVector3f(float(Tr.N[I].X), float(Tr.N[I].Y), float(Tr.N[I].Z)).GetSafeNormal();
				const FVertexID V = MD.CreateVertex();
				Pos[V] = FVector3f(float(W.X * RD_M), float(W.Y * RD_M), float(W.Z * RD_M));
				const FVertexInstanceID VI = MD.CreateVertexInstance(V);
				Nrm[VI] = N;
				const FVector3f Ref = FMath::Abs(N.X) < 0.9f ? FVector3f(1.f, 0.f, 0.f) : FVector3f(0.f, 0.f, 1.f);
				Tan[VI] = FVector3f::CrossProduct(Ref, N).GetSafeNormal();
				Sgn[VI] = 1.f;
				const FVector3f An(FMath::Abs(N.X), FMath::Abs(N.Y), FMath::Abs(N.Z));
				const FVector2f UV = An.X >= An.Y && An.X >= An.Z ? FVector2f(float(W.Y), float(-W.Z))
					: An.Y >= An.Z ? FVector2f(float(W.X), float(-W.Z)) : FVector2f(float(W.X), float(W.Y));
				UVs.Set(VI, 0, UV * 4.f); // small parts: the surface grain stays fine
				Ids[I] = VI;
			}
			const FVertexInstanceID Front[3] = { Ids[0], Ids[1], Ids[2] };
			const FVertexInstanceID Back[3] = { Ids[0], Ids[2], Ids[1] };
			MD.CreateTriangle(Group, MakeArrayView(Front, 3));
			MD.CreateTriangle(Group, MakeArrayView(Back, 3));
		}
		UPackage* Pkg = GetTransientPackage();
		UStaticMesh* SM = NewObject<UStaticMesh>(Pkg, MakeUniqueObjectName(Pkg, UStaticMesh::StaticClass(), FName(*(TEXT("SM_RDShell_") + Name))), RF_Transient);
		SM->GetStaticMaterials().Add(FStaticMaterial(FRobotShapes::Material(), FName(TEXT("Body"))));
		UStaticMesh::FBuildMeshDescriptionsParams Params;
		Params.bMarkPackageDirty = false;
		Params.bUseHashAsGuid = true;
		Params.bBuildSimpleCollision = false;
		Params.bCommitMeshDescription = false;
		Params.bFastBuild = true;
		TArray<const FMeshDescription*> List;
		List.Add(&MD);
		if (!SM->BuildFromMeshDescriptions(List, Params))
		{
			UE_LOG(LogTemp, Warning, TEXT("Robot Duel: could not build shell mesh %s"), *Name);
			return nullptr;
		}
		SM->AddToRoot(); // shared by every round of this model for the rest of the session
		return SM;
	}

	const RDShell::Shell& ShellModel(int32 M)
	{
		static TMap<int32, TSharedPtr<RDShell::Shell>> Models;
		if (TSharedPtr<RDShell::Shell>* Found = Models.Find(M)) return **Found;
		TSharedPtr<RDShell::Shell> S = MakeShared<RDShell::Shell>(RDShell::Build(RDShell::EModel(M)));
		Models.Add(M, S);
		return *S;
	}

	/** Paint and band colours of each model: olive drab with the yellow high-explosive band, grey carriers,
	 *  red-brown incendiaries, a blue-grey cargo bomb and a black heavy bomb with red bands. */
	void ShellColours(RDShell::EModel M, FLinearColor& Paint, FLinearColor& Band)
	{
		using RDShell::EModel;
		const FLinearColor Yellow(0.62f, 0.42f, 0.04f);
		switch (M)
		{
		case EModel::Cluster: Paint = FLinearColor(0.36f, 0.38f, 0.35f); Band = Yellow; break;
		case EModel::Carpet: Paint = FLinearColor(0.19f, 0.20f, 0.19f); Band = FLinearColor(0.85f, 0.32f, 0.05f); break;
		case EModel::Firebomb: Paint = FLinearColor(0.30f, 0.045f, 0.03f); Band = FLinearColor(0.92f, 0.38f, 0.04f); break;
		case EModel::HeavyMortar: Paint = FLinearColor(0.23f, 0.19f, 0.11f); Band = Yellow; break; // khaki, two bands
		case EModel::Thunder: Paint = FLinearColor(0.13f, 0.18f, 0.24f); Band = FLinearColor(0.90f, 0.70f, 0.18f); break;
		case EModel::Earthshaker: Paint = FLinearColor(0.035f, 0.035f, 0.04f); Band = FLinearColor(0.62f, 0.05f, 0.03f); break;
		case EModel::Barrage: Paint = FLinearColor(0.20f, 0.21f, 0.21f); Band = FLinearColor(0.62f, 0.05f, 0.03f); break;
		default: Paint = FLinearColor(0.085f, 0.10f, 0.05f); Band = Yellow; break; // grenade, mortar, bomblet
		}
	}

	UMaterialInterface* ShellMaterial(int32 M, int32 Layer)
	{
		static TMap<int32, TWeakObjectPtr<UMaterialInstanceDynamic>> Cache;
		// the metals are shared by every model; the paints are the model's own
		const int32 Key = (Layer == RDShell::Paint || Layer == RDShell::Band) ? M * 16 + Layer : 1000 + Layer;
		if (TWeakObjectPtr<UMaterialInstanceDynamic>* Found = Cache.Find(Key)) if (Found->IsValid()) return Found->Get();
		FLinearColor Paint, Band;
		ShellColours(RDShell::EModel(M), Paint, Band);
		FRobotSurface S;
		switch (Layer)
		{
		case RDShell::Paint: S = FRobotSurface(Paint, 0.1f, 0.58f).Detail(TEXT("Grain"), 3.f, 0.18f); break;
		case RDShell::Band: S = FRobotSurface(Band, 0.05f, 0.6f).Detail(TEXT("Grain"), 3.f, 0.15f); break;
		case RDShell::Steel: S = FRobotSurface(FLinearColor(0.50f, 0.52f, 0.55f), 0.92f, 0.32f).Detail(TEXT("Grain"), 3.f, 0.1f); break;
		case RDShell::Copper: S = FRobotSurface(FLinearColor(0.80f, 0.42f, 0.22f), 0.95f, 0.28f); break;
		case RDShell::Dark: S = FRobotSurface(FLinearColor(0.035f, 0.035f, 0.04f), 0.5f, 0.45f); break;
		default: S = FRobotSurface(FLinearColor(0.42f, 0.37f, 0.25f), 0.f, 0.9f).Detail(TEXT("Grain"), 6.f, 0.25f); break; // cloth
		}
		UMaterialInstanceDynamic* Mat = FRobotArt::Surface(GetTransientPackage(), S);
		if (Mat) Mat->AddToRoot();
		Cache.Add(Key, Mat);
		return Mat;
	}
}

namespace RobotShellArt
{
	bool Enabled() { return CVarSculptedShells.GetValueOnGameThread() != 0; }

	int32 ModelFor(const FWeaponDef& D, FName WeaponKey)
	{
		using RDShell::EModel;
		if (D.Kind != TEXT("shell")) return -1;
		// bomblets leave their carrier slowly (7-11 m/s); the weapon key is the server's, the speed everyone's
		if (WeaponKey == TEXT("cluster_bomblet") || D.Speed < 15.f) return int32(EModel::Bomblet);
		if (D.Speed >= 39.f && D.Speed <= 45.f) // the grenade launchers (42 m/s)
		{
			if (D.bHasCluster) return int32(D.bHasIncend ? EModel::Carpet : EModel::Cluster);
			if (D.Blast == TEXT("fire") || D.bHasIncend) return int32(EModel::Firebomb);
			return int32(EModel::Grenade);
		}
		if (D.Speed >= 46.f) return int32(EModel::Barrage); // the barrage superpower's artillery shell
		if (D.Splash >= 8.5f) return int32(EModel::Earthshaker);
		if (D.bHasCluster) return int32(EModel::Thunder);
		if (D.bHeavy) return int32(EModel::HeavyMortar);
		return int32(EModel::Mortar);
	}

	UStaticMesh* LayerMesh(int32 M, int32 Layer)
	{
		if (M < 0 || M >= int32(RDShell::EModel::Count) || Layer < 0 || Layer >= RDShell::LayerCount) return nullptr;
		static TMap<int32, UStaticMesh*> Cache;
		const int32 Key = M * 16 + Layer;
		if (UStaticMesh** Found = Cache.Find(Key)) return *Found;
		UStaticMesh* SM = ShellBake(ShellModel(M).L[Layer], FString::Printf(TEXT("%s_%d"), UTF8_TO_TCHAR(RDShell::Name(RDShell::EModel(M))), Layer));
		Cache.Add(Key, SM);
		return SM;
	}

	bool Build(AActor* Round, USceneComponent* Parent, int32 M, TArray<TObjectPtr<UStaticMeshComponent>>& OutParts, FBuilt& Out)
	{
		if (!Round || !Parent || M < 0 || M >= int32(RDShell::EModel::Count)) return false;
		const RDShell::Shell& S = ShellModel(M);
		int32 Made = 0;
		for (int32 Layer = 0; Layer < RDShell::LayerCount; ++Layer)
		{
			UStaticMesh* SM = LayerMesh(M, Layer);
			if (!SM) continue;
			UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Round);
			C->SetupAttachment(Parent);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetCastShadow(false);
			C->SetStaticMesh(SM);
			C->SetMaterial(0, ShellMaterial(M, Layer));
			C->ComponentTags.Add(TEXT("RDShellArt"));
			C->RegisterComponent();
			OutParts.Add(C);
			++Made;
		}
		Out.BackCm = float(S.Back * RD_M);
		Out.RadiusCm = float(S.Radius * RD_M);
		Out.SpinDeg = float(S.Spin);
		Out.bTracer = M <= int32(RDShell::EModel::Carpet);
		return Made > 0;
	}
}
