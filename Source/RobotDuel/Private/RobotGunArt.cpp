// Sculpted guns: turns the designs in RobotGunShapes.h into runtime static meshes and hangs them on a gun mount.
//
// One UStaticMesh per material layer of a weapon, built once per process and shared by every robot that carries
// that weapon. The barrel and the body carry box collision (one box per solid shape); the small parts never take a
// hit of their own. Physical carrier origins and bore ends come from the same model recipe as their mesh.
//
// rd.SculptedGuns 0 goes back to the imported SM_BastionGun* meshes for robots built after the change.

#include "RobotPawn.h"
#include "RobotArt.h"
#include "RobotDuelData.h"
#include "RobotProjectile.h" // FRobotShapes
#include "RobotGunShapes.h"
#include "RobotGunWear.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "HAL/IConsoleManager.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Misc/Crc.h"
#include "MeshDescription.h"
#include "StaticMeshAttributes.h"
#include "PhysicsEngine/BodySetup.h"
#include "UObject/Package.h"

namespace
{
	TAutoConsoleVariable<int32> CVarSculptedGuns(TEXT("rd.SculptedGuns"), 1,
		TEXT("1: guns are the sculpted models of RobotGunShapes.h. 0: the imported SM_BastionGun meshes. Applies to robots built afterwards."), ECVF_Default);

	/** Same recipe as the sculpted frames (RobotCoreArt.cpp): both windings, box-projected UVs in metres, box collision. */
	UStaticMesh* BakeGunKit(const RDCore::Kit& K, const FString& Name)
	{
		static TMap<FString, UStaticMesh*> Cache;
		if (UStaticMesh** Found = Cache.Find(Name)) return *Found;
		if (K.T.empty()) { Cache.Add(Name, nullptr); return nullptr; }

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
				const FVector3f Ref = FMath::Abs(N.Z) < 0.9f ? FVector3f(0.f, 0.f, 1.f) : FVector3f(1.f, 0.f, 0.f);
				Tan[VI] = FVector3f::CrossProduct(Ref, N).GetSafeNormal();
				Sgn[VI] = 1.f;
				const FVector3f An(FMath::Abs(N.X), FMath::Abs(N.Y), FMath::Abs(N.Z));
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
		UStaticMesh* SM = NewObject<UStaticMesh>(Pkg, MakeUniqueObjectName(Pkg, UStaticMesh::StaticClass(), FName(*(TEXT("SM_RDGun_") + Name))), RF_Transient);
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
			UE_LOG(LogTemp, Warning, TEXT("Robot Duel: could not build gun mesh %s"), *Name);
			Cache.Add(Name, nullptr);
			return nullptr;
		}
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
			if (Boxes.size() > 16) Boxes.resize(16);
			for (const std::pair<RDCore::V3, RDCore::V3>& B : Boxes)
			{
				const RDCore::V3 C = (B.first + B.second) * 0.5 * RD_M, S = (B.second - B.first) * RD_M;
				FKBoxElem E(FMath::Max(2.f, float(S.X)), FMath::Max(2.f, float(S.Y)), FMath::Max(2.f, float(S.Z)));
				E.Center = FVector(C.X, C.Y, C.Z);
				BS->AggGeom.BoxElems.Add(E);
			}
			BS->CreatePhysicsMeshes();
		}
		SM->AddToRoot(); // shared by every robot with this gun for the rest of the session
		Cache.Add(Name, SM);
		return SM;
	}

	RDGun::Spec SculptedGunSpec(const FFittedWeapon& Wp)
	{
		const FWeaponDef& D = Wp.Def;
		RDGun::Spec S;
		S.Kind = TCHAR_TO_UTF8(*D.Kind);
		S.Id = TCHAR_TO_UTF8(*Wp.Id);
		S.Fx = TCHAR_TO_UTF8(*D.Fx);
		S.Damage = D.Damage; S.FireRate = D.FireRate; S.Range = D.Range;
		S.Pellets = D.Pellets; S.Salvo = D.Salvo; S.FuseTier = D.FuseTier;
		return S;
	}

	const RDGun::Gun& SculptedGunModel(const RDGun::Spec& S, FString& OutKey)
	{
		static TMap<FString, TSharedPtr<RDGun::Gun>> Models;
		const auto Architecture = RobotWeaponArchitecture::ForWeapon(S.Kind, S.Id);
		// everything the shape depends on is in the key, so a rebalanced or upgraded weapon never reuses a stale mesh
		OutKey = FString::Printf(TEXT("v2_%s_%s_%s_%d_%d_%d_%d_%d_c%d_b%d_f%d"), UTF8_TO_TCHAR(S.Id.c_str()), UTF8_TO_TCHAR(S.Kind.c_str()), UTF8_TO_TCHAR(S.Fx.c_str()),
			FMath::RoundToInt32(float(S.Damage) * 10.f), FMath::RoundToInt32(float(S.FireRate) * 10.f), S.Pellets, S.Salvo, S.FuseTier,
			Architecture.Clusters, Architecture.BarrelsPerCluster, Architecture.FixedBarrels);
		if (TSharedPtr<RDGun::Gun>* Found = Models.Find(OutKey)) return **Found;
		TSharedPtr<RDGun::Gun> G = MakeShared<RDGun::Gun>(RDGun::Build(S));
		Models.Add(OutKey, G);
		return *G;
	}
}

bool ARobotPawn::SculptedGunsEnabled()
{
	return CVarSculptedGuns.GetValueOnGameThread() != 0;
}

bool ARobotPawn::BuildSculptedGun(const FFittedWeapon& Wp, USceneComponent* Mount, FName Zone, float Sc, float& OutFront)
{
	if (!SculptedGunsEnabled() || !Mount) return false;
	const FWeaponDef& D = Wp.Def;
	FString Key;
	const RDGun::Gun& G = SculptedGunModel(SculptedGunSpec(Wp), Key);
	if (G.Body.T.empty() && G.Barrel.T.empty()) return false;

	const FLinearColor Acc = D.Col.IsEmpty() ? Pal.Accent : URobotDuelDataSubsystem::HexColor(D.Col, Pal.Accent);
	// the rear housing: a shop gun follows the frame's paint; a fused gun keeps a dark housing washed with its own colour
	const FLinearColor BodyCol = D.bFused ? FMath::Lerp(FLinearColor(0.16f, 0.17f, 0.19f), Acc, 0.32f) : Pal.Primary;
	const FLinearColor Gunmetal = URobotDuelDataSubsystem::HexColor(TEXT("#474d55"));
	const FLinearColor DarkCol = URobotDuelDataSubsystem::HexColor(TEXT("#1b1e22"));
	const FLinearColor SteelCol = URobotDuelDataSubsystem::HexColor(TEXT("#8d959d"));
	const FLinearColor GlowCol = D.bFused || D.IsEnergy() ? Acc : Pal.Glow;

	// every layer but the lights wears the gun's history (RobotGunWear.cpp): soot from the muzzle back, in model cm
	const float SootFrom = float(G.Front * RD_M * 0.55), SootTo = float(G.Front * RD_M);
	const float Seed = float(FCrc::StrCrc32(*(RobotName + Zone.ToString())) % 1000u) / 100.f;
	TArray<UMaterialInstanceDynamic*> WornLayers;
	UStaticMeshComponent* First = nullptr;
	// Paint: 1 = painted, so its chips show bare steel. OriginX: where the layer's own origin sits along the gun (cm).
	auto Add = [&](const RDCore::Kit& K, const TCHAR* Layer, USceneComponent* Parent, const FVector& LocM, const FLinearColor& Col, const FRobotSurface& Surf, bool bGlow,
		float Paint, float OriginX) -> UStaticMeshComponent*
	{
		UStaticMesh* Mesh = BakeGunKit(K, Key + TEXT("_") + Layer);
		if (!Mesh) return nullptr;
		UStaticMeshComponent* M = AddShape(Mesh, Parent, LocM, FVector(Sc), Col, Zone);
		if (!M) return nullptr;
		UMaterialInstanceDynamic* Mat = bGlow ? FRobotArt::Surface(this, Surf) : FRobotGunWear::Make(this, Surf, Paint, SootFrom - OriginX, SootTo - OriginX, Seed);
		M->SetMaterial(0, Mat);
		if (!bGlow && Mat) WornLayers.Add(Mat);
		M->ComponentTags.Add(TEXT("RDGunArt"));
		if (K.Boxes.empty()) M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		if (bGlow)
		{
			M->ComponentTags.Add(TEXT("RDGlow"));
			M->SetCastShadow(false);
		}
		if (!First) First = M;
		return M;
	};

	// the barrel (with the shroud and the receiver's nose) comes first: it is the part's aim point and the mesh that glows when hot
	if (UStaticMeshComponent* M = Add(G.Barrel, TEXT("Barrel"), Mount, FVector::ZeroVector, Gunmetal, FRobotSurface(Gunmetal, 0.9f, 0.36f).Detail(TEXT("Grain"), 5.f, 0.18f), false, 0.f, 0.f))
		M->ComponentTags.Add(TEXT("RDGunBarrel"));
	if (UStaticMeshComponent* M = Add(G.Body, TEXT("Body"), Mount, FVector::ZeroVector, BodyCol, FRobotSurface(BodyCol, 0.3f, 0.5f).Detail(TEXT("Grain"), 3.f, 0.3f), false, 1.f, 0.f))
		NotePaint(M, EPaintRole::GunBody, D.bFused ? 0.f : 1.f); // a gun skin recolours the body; the frame's paint moves a shop gun with it
	Add(G.Dark, TEXT("Dark"), Mount, FVector::ZeroVector, DarkCol, FRobotSurface(DarkCol, 0.5f, 0.55f).Detail(TEXT("Grain"), 4.f, 0.3f), false, 0.5f, 0.f);
	Add(G.Steel, TEXT("Steel"), Mount, FVector::ZeroVector, SteelCol, FRobotSurface(SteelCol, 0.92f, 0.28f), false, 0.f, 0.f);
	Add(G.Accent, TEXT("Accent"), Mount, FVector::ZeroVector, Acc, FRobotSurface(Acc, 0.1f, 0.5f), false, 0.7f, 0.f);
	// a pale light (white, lilac) at full strength blooms into a flat white blob: dim it so its shape and colour still read
	const float GlowStrength = 4.f * FMath::Clamp(0.6f / FMath::Max(GlowCol.GetLuminance(), 0.01f), 0.55f, 1.f);
	Add(G.Glow, TEXT("Glow"), Mount, FVector::ZeroVector, GlowCol, FRobotSurface(GlowCol, 0.f, 0.4f).Glow(GlowCol, GlowStrength), true, 0.f, 0.f);
	if (G.bSpin)
	{
		// Only the carrier prototype turns. Housing, gearbox, cooling lines and yokes
		// remain on Mount, with one parallel shaft per cluster on the shared drive.
		for (size_t C = 0; C < G.Rotors.size(); ++C)
		{
			const auto& Rotor = G.Rotors[C];
			USceneComponent* Spin = AddPivot(Mount, FVector(Rotor.Centre.X, Rotor.Centre.Y, Rotor.Centre.Z) * Sc,
				FName(*FString::Printf(TEXT("%s_spin_%d"), *Zone.ToString(), int32(C))));
			GunSpinners.FindOrAdd(Zone).Add(Spin);
			const float SpinOrigin = float(Rotor.Centre.X * RD_M);
			if (UStaticMeshComponent* M = Add(G.SpinBarrel, TEXT("SpinBarrel"), Spin, FVector::ZeroVector, Gunmetal, FRobotSurface(Gunmetal, 0.9f, 0.36f).Detail(TEXT("Grain"), 5.f, 0.18f), false, 0.f, SpinOrigin))
			{
				M->ComponentTags.Add(TEXT("RDGunBarrel")); M->ComponentTags.Add(TEXT("RotaryBarrel"));
			}
			Add(G.SpinSteel, TEXT("SpinSteel"), Spin, FVector::ZeroVector, SteelCol, FRobotSurface(SteelCol, 0.92f, 0.28f), false, 0.f, SpinOrigin);
			for (const auto& Tip : Rotor.Muzzles)
			{
				auto& Tips = GunBarrelMuzzles.FindOrAdd(Zone);
				Tips.Add(AddPivot(Spin, FVector(Tip.X, Tip.Y, Tip.Z) * Sc,
					FName(*FString::Printf(TEXT("%s_barrel_%d"), *Zone.ToString(), Tips.Num()))));
			}
		}
	}
	else for (const auto& Tip : G.FixedMuzzles)
	{
		auto& Tips = GunBarrelMuzzles.FindOrAdd(Zone);
		Tips.Add(AddPivot(Mount, FVector(Tip.X, Tip.Y, Tip.Z) * Sc,
			FName(*FString::Printf(TEXT("%s_barrel_%d"), *Zone.ToString(), Tips.Num()))));
	}
	if (!First) return false;
	FRobotGunWear::Track(this, Zone, Wp.Id, WornLayers);
	OutFront = float(G.Front);
	return true;
}
