// See RobotGunWear.h.
#include "RobotGunWear.h"

#include "RobotArt.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotMastery.h"
#include "RobotPawn.h"
#include "RobotProfile.h"

#include "Containers/Ticker.h"
#include "Engine/Texture.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "HAL/IConsoleManager.h"
#include "HAL/PlatformTime.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/Crc.h"
#include "Misc/PackageName.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	TAutoConsoleVariable<int32> CVarGunWear(TEXT("rd.GunWear"), 1,
		TEXT("Robot Duel: 1 = sculpted guns show wear, grime, dust and soot (applies to guns built afterwards). 0 = they always look new."), ECVF_Default);

	// bump the version when the material's code changes, so an existing project builds the new one
	const TCHAR* WornName = TEXT("M_RD_WornGunV3");
	FString WornPath() { return FRobotArt::Folder() / WornName; }

	const FName NWear(TEXT("Wear")), NDust(TEXT("Dust")), NSoot(TEXT("Soot")), NDustColor(TEXT("DustColor"));

	/** One gun on one robot. */
	struct FWorn
	{
		TWeakObjectPtr<ARobotPawn> Robot;
		FName Part;
		FString Gun;
		TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> Layers;
		float Wear = 0.06f, Dust = 0.03f, Soot = 0.f;
		/** What the materials were last given: they are only touched when a value has moved. */
		float SentWear = -1.f, SentDust = -1.f, SentSoot = -1.f;
		FLinearColor DustColor = FLinearColor(0.40f, 0.37f, 0.32f);
		FVector LastPos = FVector::ZeroVector;
		double LastTime = -1.0, Born = -1.0;
		/** Still finding out whether this is the local pilot's own gun (the robot may not be possessed yet). */
		bool bFindOwner = true;
	};
	TArray<FWorn> Worn;
	bool bForced = false;
	float ForcedWear = 0.f, ForcedDust = 0.f, ForcedSoot = 0.f;
	FTSTicker::FDelegateHandle TickHandle;

	float Hash01(const FString& S) { return float(FCrc::StrCrc32(*S) % 10007u) / 10007.f; }

	void Send(FWorn& E, bool bAlways)
	{
		const bool bW = bAlways || FMath::Abs(E.Wear - E.SentWear) > 0.004f;
		const bool bD = bAlways || FMath::Abs(E.Dust - E.SentDust) > 0.004f;
		const bool bS = bAlways || FMath::Abs(E.Soot - E.SentSoot) > 0.004f;
		if (!bW && !bD && !bS) return;
		for (const TWeakObjectPtr<UMaterialInstanceDynamic>& L : E.Layers)
			if (UMaterialInstanceDynamic* M = L.Get())
			{
				if (bW) M->SetScalarParameterValue(NWear, E.Wear);
				if (bD) M->SetScalarParameterValue(NDust, E.Dust);
				if (bS) M->SetScalarParameterValue(NSoot, E.Soot);
				if (bAlways) M->SetVectorParameterValue(NDustColor, E.DustColor);
			}
		if (bW) E.SentWear = E.Wear;
		if (bD) E.SentDust = E.Dust;
		if (bS) E.SentSoot = E.Soot;
	}

	/** How fast dust settles on this map, and its colour. */
	float MapDust(const UWorld* W, FLinearColor& OutColor)
	{
		OutColor = FLinearColor(0.40f, 0.37f, 0.32f);
		const ARobotDuelGameMode* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
		if (!G) return 1.f;
		if (G->bMarsMap) { OutColor = FLinearColor(0.50f, 0.30f, 0.19f); return 2.f; }
		if (G->bDesertMap) { OutColor = FLinearColor(0.56f, 0.47f, 0.34f); return 1.8f; }
		if (G->bWinterMap) { OutColor = FLinearColor(0.60f, 0.62f, 0.64f); return 0.4f; }
		if (G->bTropicalMap) { OutColor = FLinearColor(0.38f, 0.34f, 0.27f); return 0.7f; }
		if (G->bVillageMap) { OutColor = FLinearColor(0.42f, 0.38f, 0.31f); return 1.1f; }
		return 1.f;
	}

	/** True when this is the gun of the person at this PC (or their robot on show in the menu). */
	bool IsMine(const ARobotPawn& R)
	{
		const UWorld* W = R.GetWorld();
		const APlayerController* PC = W ? W->GetFirstPlayerController() : nullptr;
		if (PC && PC->GetPawn() == &R) return true;
		const ARobotDuelGameMode* G = W ? W->GetAuthGameMode<ARobotDuelGameMode>() : nullptr;
		return G && G->State == ERobotMatchState::Menu && R.Team == 0;
	}

	float OwnCareer(const ARobotPawn& R, const FString& Gun)
	{
		URobotProfileSubsystem* P = URobotProfileSubsystem::Get(&R);
		if (!P) return FRobotGunWear::CareerWear(0);
		return FRobotGunWear::CareerWear(FRobotMastery::GunPoints(URobotDuelDataSubsystem::D(&R).Mastery, P->Profile(), Gun));
	}

	bool Tick(float)
	{
		for (int32 I = Worn.Num() - 1; I >= 0; --I)
		{
			FWorn& E = Worn[I];
			ARobotPawn* R = E.Robot.Get();
			bool bAnyLayer = false;
			for (const TWeakObjectPtr<UMaterialInstanceDynamic>& L : E.Layers) bAnyLayer |= L.IsValid();
			if (!R || !bAnyLayer) { Worn.RemoveAtSwap(I); continue; }
			const UWorld* W = R->GetWorld();
			if (!W) continue;
			const double Now = W->GetTimeSeconds();
			if (bForced)
			{
				E.Wear = ForcedWear; E.Dust = ForcedDust; E.Soot = ForcedSoot;
				E.LastTime = Now; E.LastPos = R->GetActorLocation();
				Send(E, false);
				continue;
			}
			if (E.bFindOwner)
			{
				if (IsMine(*R)) { E.Wear = OwnCareer(*R, E.Gun); E.Soot = E.Wear * 0.35f; E.bFindOwner = false; }
				else if (Now - E.Born > 4.0) E.bFindOwner = false;
			}
			const float Dt = E.LastTime < 0.0 ? 0.f : float(FMath::Clamp(Now - E.LastTime, 0.0, 1.0));
			const FVector Pos = R->GetActorLocation();
			if (Dt > 0.f && !R->IsOut())
			{
				// dust settles all the time and faster on the move; the map decides how much there is in the air
				const float Speed = float(FVector::Dist2D(Pos, E.LastPos)) / RD_M / Dt;
				const float Rate = MapDust(W, E.DustColor) * (0.0022f + 0.0009f * FMath::Min(Speed, 8.f));
				E.Dust += (0.85f - E.Dust) * (1.f - FMath::Exp(-Rate * Dt));
				E.Wear += (1.f - E.Wear) * 0.00004f * Dt;
			}
			E.LastTime = Now; E.LastPos = Pos;
			Send(E, false);
		}
		if (Worn.Num() == 0) { TickHandle.Reset(); return false; } // nothing left to follow: the ticker lets go
		return true;
	}

#if !UE_BUILD_SHIPPING
	FAutoConsoleCommand GunWearForceCmd(TEXT("rd.GunWearForce"),
		TEXT("Robot Duel review: rd.GunWearForce <wear> <dust> <soot> shows every gun at these values (0..1); no arguments = back to normal."),
		FConsoleCommandWithArgsDelegate::CreateLambda([](const TArray<FString>& Args)
		{
			if (Args.Num() == 0) { FRobotGunWear::Force(-1.f, 0.f, 0.f); return; }
			FRobotGunWear::Force(FCString::Atof(*Args[0]), Args.Num() > 1 ? FCString::Atof(*Args[1]) : 0.f, Args.Num() > 2 ? FCString::Atof(*Args[2]) : 0.f);
		}));
#endif
}

UMaterialInterface* FRobotGunWear::Material()
{
	static TWeakObjectPtr<UMaterialInterface> Cached;
	static double NextTry = 0.0;
	if (Cached.IsValid()) return Cached.Get();
	const double Now = FPlatformTime::Seconds();
	if (Now < NextTry) return nullptr;
	NextTry = Now + 5.0;
	Cached = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, *(WornPath() + TEXT(".") + WornName), nullptr, LOAD_NoWarn | LOAD_Quiet));
	return Cached.Get();
}

UMaterialInstanceDynamic* FRobotGunWear::Make(UObject* Outer, const FRobotSurface& S, float Paint, float SootFrom, float SootTo, float Seed)
{
	UMaterialInterface* Base = CVarGunWear.GetValueOnGameThread() > 0 ? Material() : nullptr;
	if (!Base) return FRobotArt::Surface(Outer, S);
	UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, Outer);
	M->SetVectorParameterValue(TEXT("Color"), S.Color);
	M->SetScalarParameterValue(TEXT("Metallic"), S.Metallic);
	M->SetScalarParameterValue(TEXT("Roughness"), S.Roughness);
	M->SetVectorParameterValue(TEXT("Emissive"), S.Emissive);
	M->SetScalarParameterValue(TEXT("EmissiveStrength"), S.EmissiveStrength);
	if (UTexture* T = FRobotArt::Tex(S.DetailTex))
	{
		M->SetTextureParameterValue(TEXT("DetailTex"), T);
		M->SetScalarParameterValue(TEXT("DetailTiling"), S.DetailTiling);
		M->SetScalarParameterValue(TEXT("DetailAmount"), S.DetailAmount);
	}
	M->SetScalarParameterValue(TEXT("Paint"), Paint);
	M->SetScalarParameterValue(TEXT("SootFrom"), SootFrom);
	M->SetScalarParameterValue(TEXT("SootTo"), SootTo);
	M->SetScalarParameterValue(TEXT("Seed"), Seed);
	M->SetScalarParameterValue(NWear, 0.06f);
	M->SetScalarParameterValue(NDust, 0.f);
	M->SetScalarParameterValue(NSoot, 0.f);
	return M;
}

bool FRobotGunWear::IsWorn(const UMaterialInstanceDynamic* M)
{
	const UMaterialInterface* Base = Material();
	return M && Base && M->Parent == Base;
}

void FRobotGunWear::Track(ARobotPawn* Robot, FName Part, const FString& GunId, const TArray<UMaterialInstanceDynamic*>& Layers)
{
	if (!Robot) return;
	TArray<TWeakObjectPtr<UMaterialInstanceDynamic>> Mine;
	for (UMaterialInstanceDynamic* M : Layers) if (IsWorn(M)) Mine.Add(M);
	if (Mine.Num() == 0) return;
	const UWorld* W = Robot->GetWorld();
	const double Now = W ? W->GetTimeSeconds() : 0.0;

	FWorn* E = Worn.FindByPredicate([Robot, Part](const FWorn& X) { return X.Robot.Get() == Robot && X.Part == Part; });
	if (E && E->Gun == GunId)
	{
		// the same gun rebuilt: it keeps its history
		E->Layers = Mine; E->SentWear = E->SentDust = E->SentSoot = -1.f;
	}
	else
	{
		const bool bReplaced = E != nullptr;
		if (!E) E = &Worn.AddDefaulted_GetRef();
		E->Robot = Robot; E->Part = Part; E->Gun = GunId; E->Layers = Mine; E->Born = Now; E->LastTime = -1.0;
		E->SentWear = E->SentDust = E->SentSoot = -1.f;
		if (bReplaced)
		{
			// bought or fitted during the match: straight out of the crate
			E->Wear = 0.05f; E->Dust = 0.01f; E->Soot = 0.f; E->bFindOwner = false;
		}
		else
		{
			// until we know it is the pilot's own gun, it has the used look of someone else's
			const float H = Hash01(Robot->RobotName + Part.ToString() + GunId);
			E->Wear = 0.14f + 0.3f * H; E->Dust = 0.02f + 0.05f * H; E->Soot = E->Wear * 0.35f; E->bFindOwner = true;
		}
		MapDust(W, E->DustColor);
	}
	if (bForced) { E->Wear = ForcedWear; E->Dust = ForcedDust; E->Soot = ForcedSoot; E->bFindOwner = false; }
	Send(*E, true);
	if (!TickHandle.IsValid()) TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&Tick), 0.25f);
}

void FRobotGunWear::Shot(const ARobotPawn* Robot, FName Part, const FWeaponDef& Def)
{
	if (!Robot || bForced) return;
	FWorn* E = Worn.FindByPredicate([Robot, Part](const FWorn& X) { return X.Robot.Get() == Robot && X.Part == Part; });
	if (!E) return;
	E->Soot += (1.f - E->Soot) * SootPerShot(Def);
	E->Wear += (1.f - E->Wear) * 0.0001f;
}

void FRobotGunWear::Force(float InWear, float InDust, float InSoot)
{
	bForced = InWear >= 0.f;
	ForcedWear = FMath::Clamp(InWear, 0.f, 1.f); ForcedDust = FMath::Clamp(InDust, 0.f, 1.f); ForcedSoot = FMath::Clamp(InSoot, 0.f, 1.f);
	for (FWorn& E : Worn)
	{
		if (bForced) { E.Wear = ForcedWear; E.Dust = ForcedDust; E.Soot = ForcedSoot; }
		Send(E, true);
	}
}

float FRobotGunWear::CareerWear(int64 Points)
{
	return 0.06f + 0.56f * (1.f - FMath::Exp(-float(FMath::Max<int64>(Points, 0)) / 35000.f));
}

float FRobotGunWear::SootPerShot(const FWeaponDef& Def)
{
	const FString& K = Def.Kind;
	if (K == TEXT("shell")) return 0.025f;
	if (K == TEXT("rocket")) return 0.03f;
	if (K == TEXT("flame")) return 0.008f;
	if (K == TEXT("rail")) return 0.006f;
	if (K == TEXT("plasma")) return 0.004f;
	if (K == TEXT("arc")) return 0.003f;
	if (K == TEXT("beam")) return 0.002f;
	// bullets: the heavier the round, the more powder each one burns
	return 0.0035f * FMath::Clamp(Def.Damage / 20.f, 0.5f, 3.f);
}

bool FRobotGunWear::Current(const ARobotPawn* Robot, FName Part, float& OutWear, float& OutDust, float& OutSoot)
{
	const FWorn* E = Worn.FindByPredicate([Robot, Part](const FWorn& X) { return X.Robot.Get() == Robot && X.Part == Part; });
	if (!E) return false;
	OutWear = E->Wear; OutDust = E->Dust; OutSoot = E->Soot;
	return true;
}

// ------------------------------------------------------------------ editor: the master material

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionTransformPosition.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexNormalWS.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include <initializer_list>

namespace
{
	template<class T> T* WornNode(UMaterial* M)
	{
		auto* N = NewObject<T>(M, NAME_None, RF_Transactional); N->Material = M;
		N->UpdateMaterialExpressionGuid(true, false); N->UpdateParameterGuid(true, false); M->GetExpressionCollection().AddExpression(N); return N;
	}
	UMaterialExpressionScalarParameter* WornScalar(UMaterial* M, const TCHAR* Name, float Default)
	{
		auto* E = WornNode<UMaterialExpressionScalarParameter>(M); E->ParameterName = Name; E->DefaultValue = Default; return E;
	}
	UMaterialExpressionVectorParameter* WornVector(UMaterial* M, const TCHAR* Name, const FLinearColor& Default)
	{
		auto* E = WornNode<UMaterialExpressionVectorParameter>(M); E->ParameterName = Name; E->DefaultValue = Default; return E;
	}
	struct FWornPin { const TCHAR* Name; UMaterialExpression* From; };
	UMaterialExpressionCustom* WornCode(UMaterial* M, const TCHAR* Label, ECustomMaterialOutputType Type, const FString& Hlsl, std::initializer_list<FWornPin> Pins)
	{
		auto* C = WornNode<UMaterialExpressionCustom>(M);
		C->Description = Label; C->OutputType = Type; C->Code = Hlsl; C->Inputs.Reset();
		for (const FWornPin& Pin : Pins) { FCustomInput I; I.InputName = Pin.Name; I.Input.Connect(0, Pin.From); C->Inputs.Add(I); }
		return C;
	}

	/** Value noise, fractal noise and a coverage ramp, in object space so the pattern rides with the gun. Cv(n, p) marks
	 *  about the fraction p of the surface where the fractal noise n (mean 0.5, spread about 0.1) is highest. */
	const TCHAR* WornNoise =
		TEXT("struct RDW\n")
		TEXT("{\n")
		TEXT("	float Hs(float3 p) { p = frac(p * 0.3183099 + float3(0.71, 0.113, 0.419)); p *= 17.0; return frac(p.x * p.y * p.z * (p.x + p.y + p.z)); }\n")
		TEXT("	float Vn(float3 x)\n")
		TEXT("	{\n")
		TEXT("		float3 i = floor(x); float3 f = frac(x); f = f * f * (3.0 - 2.0 * f);\n")
		TEXT("		float a = lerp(lerp(Hs(i), Hs(i + float3(1, 0, 0)), f.x), lerp(Hs(i + float3(0, 1, 0)), Hs(i + float3(1, 1, 0)), f.x), f.y);\n")
		TEXT("		float b = lerp(lerp(Hs(i + float3(0, 0, 1)), Hs(i + float3(1, 0, 1)), f.x), lerp(Hs(i + float3(0, 1, 1)), Hs(i + float3(1, 1, 1)), f.x), f.y);\n")
		TEXT("		return lerp(a, b, f.z);\n")
		TEXT("	}\n")
		// a fixed rotation, so the noise lattice never lines up with the gun's flat faces (which drew square patches)
		TEXT("	float3 Rt(float3 p) { return float3(0.8 * p.y + 0.6 * p.z, -0.8 * p.x + 0.36 * p.y - 0.48 * p.z, -0.6 * p.x - 0.48 * p.y + 0.64 * p.z); }\n")
		TEXT("	float Fb(float3 x) { float s = 0.0; float a = 0.5; for (int k = 0; k < 4; k++) { s += a * Vn(x); x = Rt(x) * 2.03 + float3(17.1, 3.7, 9.2); a *= 0.5; } return s / 0.9375; }\n")
		TEXT("	float Cv(float n, float p, float soft) { p = clamp(p, 0.001, 0.98); float t = 0.5 + 0.06 * log((1.0 - p) / p); return smoothstep(t - soft, t + soft, n); }\n")
		TEXT("};\n")
		TEXT("RDW w;\n")
		TEXT("float3 qa = Pl + Seed * float3(37.17, 11.3, 23.9);\n") // along the gun's own axes, for scuffs that run along it
		TEXT("float3 q = w.Rt(qa);\n");

	/** x grime, y dust, z chipped paint and scuffs, w soot. */
	const TCHAR* WornMasks =
		TEXT("float curv = 0.0; float along = 1.0;\n")
		TEXT("#if !RAYHITGROUPSHADER\n")
		TEXT("float3 dpx = ddx(Pl); float3 dpy = ddy(Pl);\n")
		TEXT("float3 dn = abs(ddx(Nw)) + abs(ddy(Nw));\n")
		TEXT("curv = length(dn) / max(length(abs(dpx) + abs(dpy)), 0.0005);\n")
		// the face's own normal in the model's space: 1 on faces that run along the gun, 0 on its end faces
		TEXT("float3 nl = cross(dpx, dpy);\n")
		TEXT("along = 1.0 - abs(nl.x) / max(length(nl), 1e-6);\n")
		TEXT("#endif\n")
		// paint goes first where the surface bends sharply: bevels, bolt heads, the corners of the housing
		TEXT("float edge = smoothstep(0.22, 0.8, curv);\n")
		TEXT("float up = saturate((Nw.z - 0.1) / 0.55);\n")
		TEXT("float down = saturate(-Nw.z);\n")
		// grime in soft stains, heavier on what faces down
		TEXT("float grime = w.Cv(w.Fb(q * 0.09), Wear * (0.3 + 0.45 * down), 0.09) * 0.7;\n")
		// chipped paint: a new gun already has the odd nick on a corner; the rare chip in the open
		TEXT("float chipEdge = edge * w.Cv(w.Fb(q * 0.45 + 3.1), 0.02 + Wear * 0.6, 0.04);\n")
		TEXT("float spot = w.Cv(w.Fb(q * 0.6 + 2.0), Wear * 0.008, 0.012);\n")
		// fine scuffs along the gun, in patches, only on the faces that run along it
		TEXT("float s1 = 1.0 - abs(2.0 * w.Vn(float3(qa.x * 0.02, qa.y * 0.6, qa.z * 0.6) + 5.0) - 1.0);\n")
		TEXT("float zone = w.Cv(w.Fb(q * 0.05 + 7.0), 0.08 + Wear * 0.5, 0.08);\n")
		TEXT("float scuff = smoothstep(0.965, 0.99, s1) * zone * along * (0.25 + 0.75 * saturate(Wear * 1.6));\n")
		TEXT("float chip = saturate(chipEdge + spot + 0.4 * scuff);\n")
		// soot from the muzzle back
		TEXT("float muzzle = saturate((Pl.x - SootFrom) / max(1.0, SootTo - SootFrom));\n")
		TEXT("float soot = saturate(Soot * muzzle * muzzle * (0.7 + 0.6 * w.Fb(q * 0.25 + 21.0)));\n")
		// dust: a soft film on what faces up, thicker in broad drifts, broken up finely so it reads as powder; thin
		// on the edges it slides off, blown away near the muzzle, a trace on the sides
		TEXT("float drift = w.Fb(q * 0.06 + 13.0);\n")
		TEXT("float grain = w.Fb(q * 0.8 + 17.0);\n")
		TEXT("float film = Dust * up * sqrt(up) * (0.8 + 1.8 * (drift - 0.5)) * (0.7 + 0.6 * grain);\n")
		TEXT("float side = Dust * 0.1 * (1.0 - up) * (1.0 - down) * saturate(0.5 + 2.5 * (grain - 0.5));\n")
		TEXT("float dust = saturate((film + side) * (1.0 - 0.6 * edge) * (1.0 - 0.75 * soot));\n")
		TEXT("return float4(grime, dust, chip, soot);\n");

	/** x a broad, slow variation of tone and sheen, y handling smudges: even a new gun is not one flat colour. */
	const TCHAR* WornVariation =
		TEXT("float v = w.Fb(q * 0.06);\n")
		TEXT("float smudge = w.Cv(w.Fb(q * 0.18 + 31.0), 0.12, 0.06);\n")
		TEXT("return float2(v, smudge);\n");

	const TCHAR* WornColor =
		TEXT("float3 c = Col.rgb * lerp(float3(1, 1, 1), Det.rgb, DAmt);\n")
		TEXT("c *= 1.0 + 0.35 * (Vr.x - 0.5);\n")
		TEXT("float3 bare = lerp(c * 1.4 + 0.025, float3(0.42, 0.43, 0.45), saturate(Paint));\n")
		TEXT("c = lerp(c, bare, Mk.z * 0.85);\n")
		TEXT("c = lerp(c, c * 0.5 + float3(0.026, 0.022, 0.017), Mk.x);\n")
		TEXT("c = lerp(c, float3(0.022, 0.018, 0.014), Mk.w * 0.9);\n")
		TEXT("c = lerp(c, DustCol.rgb, Mk.y * 0.7);\n")
		TEXT("return c;\n");

	const TCHAR* WornRough =
		TEXT("float r = Rough * lerp(1.0, lerp(1.3, 0.8, Det.r), DAmt);\n")
		TEXT("r *= 1.0 + 0.6 * (Vr.x - 0.5);\n")
		TEXT("r += 0.1 * Vr.y;\n")
		TEXT("r = lerp(r, lerp(r * 0.7, 0.3, saturate(Paint)), Mk.z);\n")
		TEXT("r = lerp(r, 0.8, Mk.x);\n")
		TEXT("r = lerp(r, 0.9, Mk.w);\n")
		TEXT("r = lerp(r, 0.92, Mk.y);\n")
		TEXT("return saturate(r);\n");

	const TCHAR* WornMetal =
		TEXT("float m = Met;\n")
		TEXT("m = lerp(m, lerp(m, 1.0, saturate(Paint)), Mk.z);\n")
		TEXT("m = lerp(m, m * 0.35, Mk.x);\n")
		TEXT("m = lerp(m, 0.1, Mk.w);\n")
		TEXT("m = lerp(m, m * 0.1, Mk.y);\n")
		TEXT("return m;\n");
}

void FRobotGunWear::EnsureGenerated()
{
	if (FPackageName::DoesPackageExist(WornPath())) return;
	// loaded here, not through FRobotArt::Tex, whose cache would not look again for a texture made a moment ago
	UTexture* White = Cast<UTexture>(StaticLoadObject(UTexture::StaticClass(), nullptr, *(FRobotArt::Folder() / TEXT("T_White.T_White")), nullptr, LOAD_NoWarn | LOAD_Quiet));
	if (!White) return; // a first run: FRobotArt::EnsureGenerated calls again once it has made the textures
	UE_LOG(LogTemp, Display, TEXT("Robot Duel: generating the worn gun material"));
	auto* M = NewObject<UMaterial>(CreatePackage(*WornPath()), WornName, RF_Public | RF_Standalone);
	M->SetShadingModel(MSM_DefaultLit);

	// everything M_RD_Surface has, so paint, gun skins and damage tint set the same parameters
	auto* Col = WornVector(M, TEXT("Color"), FLinearColor(0.5f, 0.5f, 0.5f));
	auto* Met = WornScalar(M, TEXT("Metallic"), 0.5f);
	auto* Rough = WornScalar(M, TEXT("Roughness"), 0.5f);
	auto* Em = WornVector(M, TEXT("Emissive"), FLinearColor::Black);
	auto* EmS = WornScalar(M, TEXT("EmissiveStrength"), 0.f);
	auto* DTil = WornScalar(M, TEXT("DetailTiling"), 4.f);
	auto* DAmt = WornScalar(M, TEXT("DetailAmount"), 0.f);
	auto* TC = WornNode<UMaterialExpressionTextureCoordinate>(M);
	auto* UV = WornNode<UMaterialExpressionMultiply>(M); UV->A.Connect(0, TC); UV->B.Connect(0, DTil);
	auto* Det = WornNode<UMaterialExpressionTextureSampleParameter2D>(M);
	Det->ParameterName = TEXT("DetailTex"); Det->Texture = White; Det->SamplerType = SAMPLERTYPE_Color; Det->Coordinates.Connect(0, UV);
	// and how used the gun is
	auto* Wear = WornScalar(M, TEXT("Wear"), 0.06f);
	auto* Dust = WornScalar(M, TEXT("Dust"), 0.f);
	auto* Soot = WornScalar(M, TEXT("Soot"), 0.f);
	auto* SootFrom = WornScalar(M, TEXT("SootFrom"), 100.f);
	auto* SootTo = WornScalar(M, TEXT("SootTo"), 180.f);
	auto* Paint = WornScalar(M, TEXT("Paint"), 0.f);
	auto* Seed = WornScalar(M, TEXT("Seed"), 0.f);
	auto* DustCol = WornVector(M, TEXT("DustColor"), FLinearColor(0.40f, 0.37f, 0.32f));

	auto* World = WornNode<UMaterialExpressionWorldPosition>(M);
	auto* Local = WornNode<UMaterialExpressionTransformPosition>(M);
	Local->TransformSourceType = TRANSFORMPOSSOURCE_World; Local->TransformType = TRANSFORMPOSSOURCE_Local;
	Local->Input.Connect(0, World);
	auto* Nw = WornNode<UMaterialExpressionVertexNormalWS>(M);

	auto* Masks = WornCode(M, TEXT("Wear masks"), CMOT_Float4, FString(WornNoise) + WornMasks,
		{ { TEXT("Pl"), Local }, { TEXT("Nw"), Nw }, { TEXT("Wear"), Wear }, { TEXT("Dust"), Dust }, { TEXT("Soot"), Soot },
		  { TEXT("SootFrom"), SootFrom }, { TEXT("SootTo"), SootTo }, { TEXT("Seed"), Seed } });
	auto* Var = WornCode(M, TEXT("Wear variation"), CMOT_Float2, FString(WornNoise) + WornVariation, { { TEXT("Pl"), Local }, { TEXT("Seed"), Seed } });
	auto* Base = WornCode(M, TEXT("Worn colour"), CMOT_Float3, WornColor,
		{ { TEXT("Col"), Col }, { TEXT("Det"), Det }, { TEXT("DAmt"), DAmt }, { TEXT("Mk"), Masks }, { TEXT("Vr"), Var }, { TEXT("Paint"), Paint }, { TEXT("DustCol"), DustCol } });
	auto* RoughOut = WornCode(M, TEXT("Worn roughness"), CMOT_Float1, WornRough,
		{ { TEXT("Rough"), Rough }, { TEXT("Det"), Det }, { TEXT("DAmt"), DAmt }, { TEXT("Mk"), Masks }, { TEXT("Vr"), Var }, { TEXT("Paint"), Paint } });
	auto* MetalOut = WornCode(M, TEXT("Worn metallic"), CMOT_Float1, WornMetal, { { TEXT("Met"), Met }, { TEXT("Mk"), Masks }, { TEXT("Paint"), Paint } });
	auto* Glow = WornCode(M, TEXT("Emissive"), CMOT_Float3, TEXT("return Em.rgb * EmS;\n"), { { TEXT("Em"), Em }, { TEXT("EmS"), EmS } });
	M->GetExpressionInputForProperty(MP_BaseColor)->Connect(0, Base);
	M->GetExpressionInputForProperty(MP_Roughness)->Connect(0, RoughOut);
	M->GetExpressionInputForProperty(MP_Metallic)->Connect(0, MetalOut);
	M->GetExpressionInputForProperty(MP_EmissiveColor)->Connect(0, Glow);

	M->PreEditChange(nullptr); M->PostEditChange();
	auto* Package = M->GetPackage(); Package->MarkPackageDirty(); FAssetRegistryModule::AssetCreated(M);
	FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone;
	UPackage::SavePackage(Package, M, *FPackageName::LongPackageNameToFilename(Package->GetName(), FPackageName::GetAssetPackageExtension()), Args);
}
#else
void FRobotGunWear::EnsureGenerated() {}
#endif
