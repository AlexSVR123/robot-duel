// Sculpted cores (Corvid, Anvil, Heron): turns the designs in RobotCoreShapes.h into runtime static meshes
// and assembles them on the robot with the same parts, armour tiles, pivots and gun mounts as the other frames.
//
// Each design piece becomes one UStaticMesh, built once per process from a mesh description and kept for reuse.
// Pieces carry box collision (one box per solid shape) so shots hit the right part, plate or cockpit.

#include "RobotPawn.h"
#include "RobotArt.h"
#include "RobotProjectile.h" // FRobotShapes
#include "RobotCoreShapes.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "PhysicsEngine/BodySetup.h"
#include "UObject/Package.h"

namespace
{
	const FName CoreNTorso(TEXT("torso"));
	const FName CoreNCockpit(TEXT("cockpit"));

	/** Triangles are written with both windings (each with the outward normal), so faces show whatever winding the renderer expects. */
	UStaticMesh* BakeKit(const RDCore::Kit& K, const RDCore::V3& Origin, const FString& Name)
	{
		static TMap<FString, UStaticMesh*> Cache;
		if (UStaticMesh** Found = Cache.Find(Name)) return *Found;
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
				const RDCore::V3 P = (Tr.P[I] - Origin) * RD_M;
				const FVector3f N = FVector3f(float(Tr.N[I].X), float(Tr.N[I].Y), float(Tr.N[I].Z)).GetSafeNormal();
				const FVertexID V = MD.CreateVertex();
				Pos[V] = FVector3f(float(P.X), float(P.Y), float(P.Z));
				const FVertexInstanceID VI = MD.CreateVertexInstance(V);
				Nrm[VI] = N;
				const FVector3f Ref = FMath::Abs(N.Z) < 0.9f ? FVector3f(0.f, 0.f, 1.f) : FVector3f(1.f, 0.f, 0.f);
				Tan[VI] = FVector3f::CrossProduct(Ref, N).GetSafeNormal();
				Sgn[VI] = 1.f;
				// box projection in metres, by the dominant axis of the normal
				const FVector3f An(FMath::Abs(N.X), FMath::Abs(N.Y), FMath::Abs(N.Z));
				const RDCore::V3& W = Tr.P[I];
				const FVector2f UV = An.X >= An.Y && An.X >= An.Z ? FVector2f(float(W.Y), float(-W.Z))
					: An.Y >= An.Z ? FVector2f(float(W.X), float(-W.Z)) : FVector2f(float(W.X), float(W.Y));
				UVs.Set(VI, 0, UV * 0.5f);
				Ids[I] = VI;
			}
			const FVertexInstanceID Front[3] = { Ids[0], Ids[1], Ids[2] };
			const FVertexInstanceID Back[3] = { Ids[0], Ids[2], Ids[1] };
			MD.CreateTriangle(Group, MakeArrayView(Front, 3));
			MD.CreateTriangle(Group, MakeArrayView(Back, 3));
		}

		UPackage* Pkg = GetTransientPackage();
		UStaticMesh* SM = NewObject<UStaticMesh>(Pkg, MakeUniqueObjectName(Pkg, UStaticMesh::StaticClass(), FName(*(TEXT("SM_RDCore_") + Name))), RF_Transient);
		// The imported-slot-name constructor parameter is editor-only. The runtime
		// slot name is sufficient for generated meshes in packaged games too.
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
			UE_LOG(LogTemp, Warning, TEXT("Robot Duel: could not build core mesh %s"), *Name);
			Cache.Add(Name, nullptr);
			return nullptr;
		}

		// hit collision: one box per solid shape, used for complex traces too (no triangle cooking at runtime)
		SM->CreateBodySetup();
		if (UBodySetup* BS = SM->GetBodySetup())
		{
			BS->CollisionTraceFlag = CTF_UseSimpleAsComplex;
			BS->AggGeom.BoxElems.Reset();
			std::vector<std::pair<RDCore::V3, RDCore::V3>> Boxes = K.Boxes;
			std::sort(Boxes.begin(), Boxes.end(), [](const std::pair<RDCore::V3, RDCore::V3>& A, const std::pair<RDCore::V3, RDCore::V3>& B)
			{
				const RDCore::V3 Sa = A.second - A.first, Sb = B.second - B.first;
				return Sa.X * Sa.Y * Sa.Z > Sb.X * Sb.Y * Sb.Z;
			});
			if (Boxes.size() > 48) Boxes.resize(48);
			for (const std::pair<RDCore::V3, RDCore::V3>& B : Boxes)
			{
				const RDCore::V3 C = ((B.first + B.second) * 0.5 - Origin) * RD_M, S = (B.second - B.first) * RD_M;
				FKBoxElem E(FMath::Max(2.f, float(S.X)), FMath::Max(2.f, float(S.Y)), FMath::Max(2.f, float(S.Z)));
				E.Center = FVector(C.X, C.Y, C.Z);
				BS->AggGeom.BoxElems.Add(E);
			}
			if (BS->AggGeom.BoxElems.Num() == 0)
			{
				const FBox Bb = SM->GetBoundingBox();
				FKBoxElem E(FMath::Max(2.f, float(Bb.GetSize().X)), FMath::Max(2.f, float(Bb.GetSize().Y)), FMath::Max(2.f, float(Bb.GetSize().Z)));
				E.Center = Bb.GetCenter();
				BS->AggGeom.BoxElems.Add(E);
			}
			BS->CreatePhysicsMeshes();
		}
		SM->AddToRoot(); // shared by every robot with this frame for the rest of the session
		Cache.Add(Name, SM);
		return SM;
	}

	const RDCore::Model& CoreModel(const FString& Id)
	{
		static TMap<FString, TSharedPtr<RDCore::Model>> Models;
		if (TSharedPtr<RDCore::Model>* Found = Models.Find(Id)) return **Found;
		TSharedPtr<RDCore::Model> M = MakeShared<RDCore::Model>(RDCore::Build(TCHAR_TO_UTF8(*Id)));
		Models.Add(Id, M);
		return *M;
	}

	FVector ToUE(const RDCore::V3& V) { return FVector(V.X, V.Y, V.Z); }
}

bool ARobotPawn::IsSculptedCore(const FString& ChassisId)
{
	return RDCore::IsSculpted(TCHAR_TO_UTF8(*ChassisId));
}

bool ARobotPawn::BuildSculptedCore()
{
	if (!IsSculptedCore(Loadout.Chassis)) return false;
	const RDCore::Model& Model = CoreModel(Loadout.Chassis);
	if (Model.Pieces.empty()) return false;

	const FLinearColor Steel = URobotDuelDataSubsystem::HexColor(TEXT("#6b737c"));
	const bool bAegis=Loadout.Chassis==TEXT("aegis");
	const FLinearColor TileCol = FMath::Lerp(Pal.Tile, Pal.Primary, 0.45f);
	auto SurfaceFor = [&](RDCore::ELayer L, FLinearColor& OutColor) -> FRobotSurface
	{
		switch (L)
		{
		case RDCore::ELayer::Paint: OutColor = bAegis?FMath::Lerp(Pal.Primary*.6f,FLinearColor(.06f,.075f,.09f),.2f):Pal.Primary; return FRobotSurface(OutColor, bAegis?.5f:.35f, bAegis?.48f:.42f).Detail(TEXT("Grain"), 3.f, bAegis?.24f:.25f);
		case RDCore::ELayer::Dark: OutColor = Pal.Dark; return FRobotSurface(OutColor, 0.5f, 0.55f).Detail(TEXT("Grain"), 4.f, 0.3f);
		case RDCore::ELayer::Steel: OutColor = Steel; return FRobotSurface(OutColor, 0.85f, 0.32f);
		case RDCore::ELayer::Accent: OutColor = Pal.Accent; return FRobotSurface(OutColor, 0.1f, 0.5f);
		case RDCore::ELayer::Glow: OutColor = Pal.Glow; return FRobotSurface(OutColor, 0.f, 0.4f).Glow(Pal.Glow, 4.f);
		case RDCore::ELayer::Glass: OutColor = Pal.Glow * 0.25f; OutColor.A = 1.f; return FRobotSurface(OutColor, 0.2f, 0.08f).Glow(Pal.Glow, 1.2f);
		default: OutColor = TileCol; return FRobotSurface(OutColor, 0.4f, 0.45f).Detail(TEXT("Grain"), 3.f, 0.3f);
		}
	};

	// adds one design piece under Parent; Mirror builds the left arm's copy
	auto AddPiece = [&](const RDCore::Piece& P, USceneComponent* Parent, FName Zone, bool bMirror)
	{
		if (P.Layer == RDCore::ELayer::Plate && !Stats.bHasTile) return;
		const FString Name = Loadout.Chassis + TEXT("_") + UTF8_TO_TCHAR(P.Key.c_str()) + (bMirror ? TEXT("_L") : TEXT(""));
		const RDCore::V3 Loc = bMirror ? RDCore::MirY(P.Loc) : P.Loc;
		UStaticMesh* Mesh = bMirror ? BakeKit(P.K.Mirrored(), Loc, Name) : BakeKit(P.K, Loc, Name);
		if (!Mesh) return;
		FLinearColor Col;
		const FRobotSurface Surf = SurfaceFor(P.Layer, Col);
		int32 TileIdx = INDEX_NONE;
		if (P.Layer == RDCore::ELayer::Plate)
		{
			TileIdx = Tiles.Num();
			FArmorTile T;
			T.Zone = Zone;
			T.bFront = P.bFront;
			T.Base = Col;
			Tiles.Add(T);
		}
		UStaticMeshComponent* M = AddShape(Mesh, Parent, ToUE(Loc), FVector(1.f), Col, Zone, TileIdx);
		if (!M) return;
		if(bAegis)M->ComponentTags.Add(TEXT("AegisArt"));
		// the Aegis hull is a darkened team colour: a paint moves it by the same share (RobotLook.cpp)
		if (bAegis && P.Layer == RDCore::ELayer::Paint) NotePaint(M, EPaintRole::Primary, 0.48f);
		M->SetMaterial(0, FRobotArt::Surface(this, Surf));
		if (P.Layer == RDCore::ELayer::Glow || P.Layer == RDCore::ELayer::Glass)
		{
			M->ComponentTags.Add(TEXT("RDGlow"));
			M->SetCastShadow(false);
		}
		if (P.Layer == RDCore::ELayer::Glass && Zone == CoreNCockpit) CockpitGlass.Add(M);
		if (TileIdx != INDEX_NONE) Tiles[TileIdx].Mesh = M;
	};

	TorsoPivot = AddPivot(Visual, FVector(0, 0, HipM), TEXT("torsoPivot"));
	// torso and cockpit pieces (the hull comes first, so it becomes the core's aim point)
	for (const RDCore::Piece& P : Model.Pieces)
		if (P.Zone != RDCore::EZone::Arm)
			AddPiece(P, TorsoPivot, P.Zone == RDCore::EZone::Cockpit ? CoreNCockpit : CoreNTorso, false);
	if(bAegis)
	{
		if(auto* Part=Parts.Find(CoreNTorso))Part->Aim=AddPivot(TorsoPivot,FVector(.15f,0,1.18f),TEXT("aegisCoreAim"));
		if(auto* Part=Parts.Find(CoreNCockpit))Part->Aim=AddPivot(TorsoPivot,FVector(.82f,0,2.23f),TEXT("aegisSensorAim"));
	}

	TMap<FString, const FFittedWeapon*> BySlot;
	for (const FFittedWeapon& Wp : Stats.Weapons) BySlot.Add(Wp.Slot, &Wp);
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const bool bLeft = Side == 0; // left = -Y, the mirrored copy
		const FString Slot = bLeft ? TEXT("armL") : TEXT("armR");
		const FName Zone(*Slot);
		const RDCore::V3 PivotM = bLeft ? RDCore::MirY(Model.ArmPivot) : Model.ArmPivot;
		USceneComponent* Arm = AddPivot(TorsoPivot, ToUE(PivotM), FName(*(TEXT("arm_") + Slot)));
		for (const RDCore::Piece& P : Model.Pieces)
			if (P.Zone == RDCore::EZone::Arm) AddPiece(P, Arm, Zone, bLeft);
		if (FRobotPart* Part = Parts.Find(Zone)) Part->Aim = Arm;
		const RDCore::V3 MountM = bLeft ? RDCore::MirY(Model.ArmMount) : Model.ArmMount;
		USceneComponent* Mount = AddPivot(Arm, ToUE(MountM), FName(*(TEXT("mount_") + Slot)));
		if (const FFittedWeapon* const* Wp = BySlot.Find(Slot)) BuildWeapon(**Wp, Mount, FName(*(TEXT("w_") + Slot)), float(Model.GunScale));
	}
	for (int32 Side = 0; Side < 2; ++Side)
	{
		const FString Slot = Side == 0 ? TEXT("shoulderL") : TEXT("shoulderR");
		const FFittedWeapon* const* Wp = BySlot.Find(Slot);
		if (!Wp) continue;
		const RDCore::V3 MountM = Side == 0 ? RDCore::MirY(Model.ShoulderMount) : Model.ShoulderMount;
		USceneComponent* Mount = AddPivot(TorsoPivot, ToUE(MountM), FName(*(TEXT("mount_") + Slot)));
		BuildWeapon(**Wp, Mount, FName(*(TEXT("w_") + Slot)), 1.f);
	}
	UE_LOG(LogTemp, Log, TEXT("Robot Duel: sculpted %s core built for %s (%d damageable meshes, %d plates)"), *Loadout.Chassis, *RobotName, HitZones.Num(), Tiles.Num());
	return true;
}
