// Editor-only authoring for the Alesino (Village) art:
//   rd.AlesinoImport [quit]   reads every Saved/AlesinoGenerated/meshes/*.rdm written by Tools/Alesino (meshlib.py:
//                             vertices with normals, two UV sets and colours, triangles by material slot, LODs,
//                             simple collision boxes) and builds the static meshes in /Game/Alesino/Meshes.
// A material slot named like an asset in /Game/Alesino/Materials gets that material; the map code assigns the rest.
#if WITH_EDITOR
#include "CoreMinimal.h"
#include "Engine/StaticMesh.h"
#include "StaticMeshAttributes.h"
#include "MeshDescription.h"
#include "PhysicsEngine/BodySetup.h"
#include "Materials/MaterialInterface.h"
#include "Materials/Material.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "DistanceFieldAtlas.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Serialization/MemoryReader.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	// (rd.CityImport points the same importer at /Game/City: Tools/City, Saved/CityGenerated/meshes)
	const TCHAR* AlMeshFolder = TEXT("/Game/Alesino/Meshes/");
	const TCHAR* AlMatFolder = TEXT("/Game/Alesino/Materials/");
	const TCHAR* AlSourceDir = TEXT("AlesinoGenerated/meshes");
	enum : uint32 { RdmBox = 1, RdmComplex = 2, RdmNoCollision = 4, RdmTwoSidedDF = 8, RdmNoDF = 16 };

	struct FRdmVert { FVector3f P, N; FVector2f U0, U1; uint8 C[4]; };
	struct FRdmTri { uint32 I[3]; uint8 Slot; };
	struct FRdmLod { float Screen = 1.f; TArray<FRdmVert> V; TArray<FRdmTri> T; };
	struct FRdmMesh { FString Name; uint32 Flags = 0; TArray<FString> Slots; TArray<FBox3f> Boxes; TArray<FRdmLod> Lods; };

	FString RdmStr(FArchive& Ar)
	{
		uint16 N = 0; Ar << N;
		TArray<uint8> B; B.SetNumUninitialized(N);
		if (N) Ar.Serialize(B.GetData(), N);
		return FString(FUTF8ToTCHAR(reinterpret_cast<const ANSICHAR*>(B.GetData()), N));
	}

	bool RdmRead(const FString& File, TArray<FRdmMesh>& Out)
	{
		TArray<uint8> Bytes;
		if (!FFileHelper::LoadFileToArray(Bytes, *File) || Bytes.Num() < 8) return false;
		FMemoryReader Ar(Bytes);
		uint8 Magic[4]; Ar.Serialize(Magic, 4);
		if (FMemory::Memcmp(Magic, "RDM2", 4) != 0) return false;
		uint32 Count = 0; Ar << Count;
		for (uint32 M = 0; M < Count && !Ar.IsError(); ++M)
		{
			FRdmMesh Mesh;
			Mesh.Name = RdmStr(Ar);
			uint8 NLod = 0, NSlot = 0, NBox = 0;
			Ar << Mesh.Flags << NLod << NSlot;
			for (int32 S = 0; S < NSlot; ++S) Mesh.Slots.Add(RdmStr(Ar));
			Ar << NBox;
			for (int32 B = 0; B < NBox; ++B)
			{
				float F[6]; Ar.Serialize(F, sizeof(F));
				Mesh.Boxes.Add(FBox3f(FVector3f(F[0] - F[3], F[1] - F[4], F[2] - F[5]), FVector3f(F[0] + F[3], F[1] + F[4], F[2] + F[5])));
			}
			for (int32 L = 0; L < NLod; ++L)
			{
				FRdmLod& Lod = Mesh.Lods.AddDefaulted_GetRef();
				uint32 NV = 0, NT = 0;
				Ar << Lod.Screen << NV << NT;
				if (NV > 4000000 || NT > 8000000) return false;
				Lod.V.SetNumUninitialized(NV);
				for (uint32 I = 0; I < NV; ++I)
				{
					FRdmVert& V = Lod.V[I];
					Ar.Serialize(&V.P, 12); Ar.Serialize(&V.N, 12); Ar.Serialize(&V.U0, 8); Ar.Serialize(&V.U1, 8); Ar.Serialize(V.C, 4);
				}
				Lod.T.SetNumUninitialized(NT);
				for (uint32 I = 0; I < NT; ++I) { Ar.Serialize(Lod.T[I].I, 12); Ar.Serialize(&Lod.T[I].Slot, 1); }
			}
			Out.Add(MoveTemp(Mesh));
		}
		return !Ar.IsError();
	}

	UMaterialInterface* RdmMaterial(const FString& Slot)
	{
		if (UMaterialInterface* M = LoadObject<UMaterialInterface>(nullptr, *(FString(AlMatFolder) + Slot + TEXT(".") + Slot), nullptr, LOAD_NoWarn | LOAD_Quiet)) return M;
		return UMaterial::GetDefaultMaterial(MD_Surface);
	}

	UStaticMesh* RdmBuild(const FRdmMesh& Src)
	{
		const FString Path = FString(AlMeshFolder) + Src.Name;
		UPackage* Pkg = CreatePackage(*Path);
		Pkg->FullyLoad();
		if (UObject* Old = StaticFindObject(UObject::StaticClass(), Pkg, *Src.Name))
			Old->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
		UStaticMesh* SM = NewObject<UStaticMesh>(Pkg, *Src.Name, RF_Public | RF_Standalone);
		SM->SetNumSourceModels(Src.Lods.Num());
		SM->bAutoComputeLODScreenSize = false;
		for (int32 L = 0; L < Src.Lods.Num(); ++L)
		{
			const FRdmLod& Lod = Src.Lods[L];
			FMeshDescription* MD = SM->CreateMeshDescription(L);
			FStaticMeshAttributes Attr(*MD);
			Attr.Register();
			Attr.GetVertexInstanceUVs().SetNumChannels(2);
			auto Pos = Attr.GetVertexPositions();
			auto Nrm = Attr.GetVertexInstanceNormals();
			auto UVs = Attr.GetVertexInstanceUVs();
			auto Col = Attr.GetVertexInstanceColors();
			auto SlotNames = Attr.GetPolygonGroupMaterialSlotNames();
			TArray<FPolygonGroupID> Groups;
			for (const FString& S : Src.Slots) { const FPolygonGroupID G = MD->CreatePolygonGroup(); SlotNames[G] = FName(*S); Groups.Add(G); }
			MD->ReserveNewVertices(Lod.V.Num()); MD->ReserveNewVertexInstances(Lod.V.Num()); MD->ReserveNewPolygons(Lod.T.Num()); MD->ReserveNewEdges(Lod.T.Num() * 3);
			TArray<FVertexInstanceID> Inst; Inst.Reserve(Lod.V.Num());
			for (const FRdmVert& V : Lod.V)
			{
				const FVertexID Vid = MD->CreateVertex();
				Pos[Vid] = V.P;
				const FVertexInstanceID Id = MD->CreateVertexInstance(Vid);
				Nrm[Id] = V.N.GetSafeNormal();
				UVs.Set(Id, 0, V.U0); UVs.Set(Id, 1, V.U1);
				Col[Id] = FVector4f(V.C[0] / 255.f, V.C[1] / 255.f, V.C[2] / 255.f, V.C[3] / 255.f);
				Inst.Add(Id);
			}
			for (const FRdmTri& T : Lod.T)
			{
				if (!Inst.IsValidIndex(T.I[0]) || !Inst.IsValidIndex(T.I[1]) || !Inst.IsValidIndex(T.I[2]) || !Groups.IsValidIndex(T.Slot)) continue;
				if (T.I[0] == T.I[1] || T.I[1] == T.I[2] || T.I[0] == T.I[2]) continue;
				// the file's triangles are counter-clockwise about their normal; Unreal's front faces are clockwise
				MD->CreatePolygon(Groups[T.Slot], { Inst[T.I[0]], Inst[T.I[2]], Inst[T.I[1]] });
			}
			FStaticMeshSourceModel& Model = SM->GetSourceModel(L);
			FMeshBuildSettings& B = Model.BuildSettings;
			B.bRecomputeNormals = false; B.bRecomputeTangents = true; B.bUseMikkTSpace = true;
			B.bGenerateLightmapUVs = false; B.bRemoveDegenerates = true; B.bBuildReversedIndexBuffer = false;
			B.bUseFullPrecisionUVs = false; B.bUseHighPrecisionTangentBasis = false;
			B.bGenerateDistanceFieldAsIfTwoSided = (Src.Flags & RdmTwoSidedDF) != 0;
			Model.ScreenSize.Default = Lod.Screen;
			SM->CommitMeshDescription(L);
		}
		for (const FString& S : Src.Slots) SM->GetStaticMaterials().Add(FStaticMaterial(RdmMaterial(S), FName(*S), FName(*S)));
		SM->SetImportVersion(EImportStaticMeshVersion::LastVersion);
		SM->NaniteSettings.bEnabled = false;
		SM->bGenerateMeshDistanceField = (Src.Flags & RdmNoDF) == 0;
		SM->CreateBodySetup();
		if (UBodySetup* BS = SM->GetBodySetup())
		{
			BS->AggGeom.EmptyElements();
			if (Src.Flags & RdmNoCollision) BS->CollisionTraceFlag = CTF_UseSimpleAsComplex; // nothing simple: no collision at all
			else if (Src.Flags & RdmComplex) BS->CollisionTraceFlag = CTF_UseComplexAsSimple;
			else
			{
				TArray<FBox3f> Boxes = Src.Boxes;
				if (!Boxes.Num() && Src.Lods.Num())
				{
					FBox3f All(ForceInit);
					for (const FRdmVert& V : Src.Lods[0].V) All += V.P;
					Boxes.Add(All);
				}
				for (const FBox3f& Bx : Boxes)
				{
					FKBoxElem E(Bx.GetSize().X, Bx.GetSize().Y, Bx.GetSize().Z);
					E.Center = FVector(Bx.GetCenter());
					BS->AggGeom.BoxElems.Add(E);
				}
				BS->CollisionTraceFlag = CTF_UseSimpleAsComplex;
			}
			BS->InvalidatePhysicsData();
			BS->CreatePhysicsMeshes();
		}
		SM->Build(true);
		SM->PostEditChange();
		Pkg->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(SM);
		FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone; Args.SaveFlags = SAVE_NoError;
		const FString File = FPackageName::LongPackageNameToFilename(Pkg->GetName(), FPackageName::GetAssetPackageExtension());
		if (!UPackage::SavePackage(Pkg, SM, *File, Args)) { UE_LOG(LogTemp, Error, TEXT("ALESINO_IMPORT could not save %s"), *File); return nullptr; }
		return SM;
	}

	void AlesinoImport(const TArray<FString>& Args, UWorld*)
	{
		const FString Dir = FPaths::ProjectSavedDir() / AlSourceDir;
		TArray<FString> Files;
		IFileManager::Get().FindFiles(Files, *(Dir / TEXT("*.rdm")), true, false);
		int32 Built = 0, Failed = 0, Tris = 0;
		const FString Only = Args.Num() && Args[0] != TEXT("quit") ? Args[0] : FString();
		for (const FString& F : Files)
		{
			if (!Only.IsEmpty() && !F.Contains(Only)) continue;
			TArray<FRdmMesh> Meshes;
			if (!RdmRead(Dir / F, Meshes)) { UE_LOG(LogTemp, Error, TEXT("ALESINO_IMPORT cannot read %s"), *F); ++Failed; continue; }
			for (const FRdmMesh& M : Meshes)
			{
				if (!M.Lods.Num() || !M.Lods[0].T.Num()) { ++Failed; continue; }
				if (UStaticMesh* SM = RdmBuild(M))
				{
					++Built; Tris += M.Lods[0].T.Num();
					const FBoxSphereBounds B = SM->GetBounds();
					UE_LOG(LogTemp, Display, TEXT("ALESINO_IMPORT %s lods=%d tris=%d slots=%d extent=(%.0f, %.0f, %.0f)"), *M.Name, M.Lods.Num(), M.Lods[0].T.Num(), M.Slots.Num(), B.BoxExtent.X, B.BoxExtent.Y, B.BoxExtent.Z);
				}
				else ++Failed;
			}
		}
		if (GDistanceFieldAsyncQueue) GDistanceFieldAsyncQueue->BlockUntilAllBuildsComplete();
		UE_LOG(LogTemp, Display, TEXT("ALESINO_IMPORT_COMPLETE meshes=%d failed=%d lod0_tris=%d"), Built, Failed, Tris);
		if (Args.Contains(TEXT("quit"))) FPlatformMisc::RequestExit(false);
	}
	void CityImport(const TArray<FString>& Args, UWorld* W)
	{
		AlMeshFolder = TEXT("/Game/City/Meshes/"); AlMatFolder = TEXT("/Game/City/Materials/"); AlSourceDir = TEXT("CityGenerated/meshes");
		AlesinoImport(Args, W);
		AlMeshFolder = TEXT("/Game/Alesino/Meshes/"); AlMatFolder = TEXT("/Game/Alesino/Materials/"); AlSourceDir = TEXT("AlesinoGenerated/meshes");
	}
	FAutoConsoleCommandWithWorldAndArgs CityImportCmd(TEXT("rd.CityImport"), TEXT("Build /Game/City/Meshes from Saved/CityGenerated/meshes/*.rdm (Tools/City). [file filter] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CityImport));
	FAutoConsoleCommandWithWorldAndArgs AlesinoImportCmd(TEXT("rd.AlesinoImport"), TEXT("Build /Game/Alesino/Meshes from Saved/AlesinoGenerated/meshes/*.rdm. [file filter] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AlesinoImport));
}
#endif
