#include "RobotArt.h"

#include "RobotProjectile.h" // FRobotShapes fallback
#include "RobotGunWear.h"
#include "RobotVillageArt.h"
#include "Materials/MaterialInterface.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Engine/Texture.h"
#include "Engine/Texture2D.h"
#include "UObject/UObjectGlobals.h"

#if WITH_EDITOR
#include "MaterialEditingLibrary.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionFresnel.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#include "HAL/IConsoleManager.h"
#endif

// ------------------------------------------------------------------ runtime access

FString FRobotArt::Folder()
{
	return FString::Printf(TEXT("/Game/RobotDuel/Generated/V%d"), ArtVersion);
}

namespace
{
	template <class T>
	T* LoadGenerated(const FString& Name)
	{
		const FString Path = FRobotArt::Folder() / Name + TEXT(".") + Name;
		return Cast<T>(StaticLoadObject(T::StaticClass(), nullptr, *Path, nullptr, LOAD_NoWarn | LOAD_Quiet));
	}

	UMaterialInterface* CachedMaterial(TWeakObjectPtr<UMaterialInterface>& Cache, double& LastTry, const TCHAR* Name)
	{
		// retry now and then while missing (the editor may still be generating it), never every call
		const double Now = FPlatformTime::Seconds();
		if (!Cache.IsValid() && Now - LastTry > 3.0)
		{
			LastTry = Now;
			Cache = LoadGenerated<UMaterialInterface>(Name);
		}
		return Cache.Get();
	}
}

UMaterialInterface* FRobotArt::SurfaceMaterial() { static TWeakObjectPtr<UMaterialInterface> M; static double T = -10.0; return CachedMaterial(M, T, TEXT("M_RD_Surface")); }
UMaterialInterface* FRobotArt::DecalMaterial() { static TWeakObjectPtr<UMaterialInterface> M; static double T = -10.0; return CachedMaterial(M, T, TEXT("M_RD_Decal")); }
UMaterialInterface* FRobotArt::FxAddMaterial() { static TWeakObjectPtr<UMaterialInterface> M; static double T = -10.0; return CachedMaterial(M, T, TEXT("M_RD_FxAdd")); }
UMaterialInterface* FRobotArt::FxSmokeMaterial() { static TWeakObjectPtr<UMaterialInterface> M; static double T = -10.0; return CachedMaterial(M, T, TEXT("M_RD_FxSmoke")); }

bool FRobotArt::HasArt() { return SurfaceMaterial() && FxAddMaterial() && FxSmokeMaterial() && DecalMaterial(); }

UTexture* FRobotArt::Tex(FName Name)
{
	if (Name.IsNone()) return nullptr;
	struct FEntry { TWeakObjectPtr<UTexture> Tex; double LastTry = -10.0; };
	static TMap<FName, FEntry> Cache;
	FEntry& E = Cache.FindOrAdd(Name);
	const double Now = FPlatformTime::Seconds();
	if (!E.Tex.IsValid() && Now - E.LastTry > 3.0)
	{
		E.LastTry = Now;
		E.Tex = LoadGenerated<UTexture>(TEXT("T_") + Name.ToString());
	}
	return E.Tex.Get();
}

UMaterialInstanceDynamic* FRobotArt::Surface(UObject* Outer, const FRobotSurface& S)
{
	UMaterialInterface* Base = SurfaceMaterial();
	if (!Base) return FRobotShapes::Tinted(Outer, S.EmissiveStrength > 0.f ? S.Emissive : S.Color);
	UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, Outer);
	M->SetVectorParameterValue(TEXT("Color"), S.Color);
	M->SetScalarParameterValue(TEXT("Metallic"), S.Metallic);
	M->SetScalarParameterValue(TEXT("Roughness"), S.Roughness);
	M->SetVectorParameterValue(TEXT("Emissive"), S.Emissive);
	M->SetScalarParameterValue(TEXT("EmissiveStrength"), S.EmissiveStrength);
	if (UTexture* T = Tex(S.BaseTex)) M->SetTextureParameterValue(TEXT("BaseTex"), T);
	M->SetScalarParameterValue(TEXT("Tiling"), S.Tiling);
	if (UTexture* T = Tex(S.DetailTex))
	{
		M->SetTextureParameterValue(TEXT("DetailTex"), T);
		M->SetScalarParameterValue(TEXT("DetailTiling"), S.DetailTiling);
		M->SetScalarParameterValue(TEXT("DetailAmount"), S.DetailAmount);
	}
	return M;
}

UMaterialInstanceDynamic* FRobotArt::Decal(UObject* Outer, FName Texture, const FLinearColor& Tint, float Roughness)
{
	UMaterialInterface* Base = DecalMaterial();
	if (!Base) return FRobotShapes::Tinted(Outer, Tint);
	UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, Outer);
	M->SetVectorParameterValue(TEXT("Color"), Tint);
	M->SetScalarParameterValue(TEXT("Roughness"), Roughness);
	if (UTexture* T = Tex(Texture)) M->SetTextureParameterValue(TEXT("BaseTex"), T);
	return M;
}

static UMaterialInterface* FxInstance(UMaterialInterface* Base, UObject* Outer, FName Mask, bool bSoftEdge)
{
	if (!Base) return FRobotShapes::Material();
	if (Mask.IsNone() && bSoftEdge) return Base;
	UMaterialInstanceDynamic* M = UMaterialInstanceDynamic::Create(Base, Outer);
	if (UTexture* T = FRobotArt::Tex(Mask)) M->SetTextureParameterValue(TEXT("MaskTex"), T);
	M->SetScalarParameterValue(TEXT("SoftEdge"), bSoftEdge ? 1.f : 0.f);
	return M;
}
UMaterialInterface* FRobotArt::FxAdd(UObject* Outer, FName Mask, bool bSoftEdge) { return FxInstance(FxAddMaterial(), Outer, Mask, bSoftEdge); }
UMaterialInterface* FRobotArt::FxSmoke(UObject* Outer, FName Mask, bool bSoftEdge) { return FxInstance(FxSmokeMaterial(), Outer, Mask, bSoftEdge); }

// ------------------------------------------------------------------ editor: asset generation

#if !WITH_EDITOR
void FRobotArt::EnsureGenerated() {}
#else

namespace RobotArtGen
{
	// ---- small CPU painter (colours are display / sRGB values 0..1) ----
	FLinearColor Hx(const TCHAR* H)
	{
		const FColor C = FColor::FromHex(H);
		return FLinearColor(C.R / 255.f, C.G / 255.f, C.B / 255.f, 1.f);
	}

	uint32 Hash(int32 X, int32 Y, int32 Seed)
	{
		uint32 H = uint32(X) * 374761393u + uint32(Y) * 668265263u + uint32(Seed) * 1442695041u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return H ^ (H >> 16);
	}
	float Rand01(int32 X, int32 Y, int32 Seed) { return (Hash(X, Y, Seed) & 0xffffff) / float(0xffffff); }

	/** Tileable value noise; U, V in 0..1, Period lattice cells across the texture. */
	float VNoise(float U, float V, int32 Period, int32 Seed)
	{
		const float X = U * Period, Y = V * Period;
		const int32 X0 = FMath::FloorToInt(X), Y0 = FMath::FloorToInt(Y);
		const float Fx = X - X0, Fy = Y - Y0;
		const float Sx = Fx * Fx * (3.f - 2.f * Fx), Sy = Fy * Fy * (3.f - 2.f * Fy);
		auto L = [&](int32 I, int32 J) { return Rand01(((I % Period) + Period) % Period, ((J % Period) + Period) % Period, Seed); };
		const float A = FMath::Lerp(L(X0, Y0), L(X0 + 1, Y0), Sx);
		const float B = FMath::Lerp(L(X0, Y0 + 1), L(X0 + 1, Y0 + 1), Sx);
		return FMath::Lerp(A, B, Sy);
	}
	float Fbm(float U, float V, int32 Period, int32 Octaves, int32 Seed)
	{
		float Sum = 0.f, Amp = 0.5f, Norm = 0.f;
		for (int32 o = 0; o < Octaves; ++o)
		{
			Sum += VNoise(U, V, Period << o, Seed + o * 31) * Amp;
			Norm += Amp;
			Amp *= 0.5f;
		}
		return Sum / Norm;
	}
	float Smooth(float E0, float E1, float X) { const float T = FMath::Clamp((X - E0) / (E1 - E0), 0.f, 1.f); return T * T * (3.f - 2.f * T); }

	struct FPaint
	{
		int32 W, H;
		TArray<FLinearColor> Px;
		FPaint(int32 InW, int32 InH, const FLinearColor& Fill) : W(InW), H(InH) { Px.Init(Fill, W * H); }
		FLinearColor& At(int32 X, int32 Y) { X = ((X % W) + W) % W; Y = ((Y % H) + H) % H; return Px[Y * W + X]; }
		void Over(int32 X, int32 Y, const FLinearColor& C, float A)
		{
			if (A <= 0.f) return;
			A = FMath::Min(A, 1.f);
			FLinearColor& D = At(X, Y);
			D.R = FMath::Lerp(D.R, C.R, A); D.G = FMath::Lerp(D.G, C.G, A); D.B = FMath::Lerp(D.B, C.B, A);
			D.A = A + D.A * (1.f - A);
		}
		void Mul(int32 X, int32 Y, float K) { FLinearColor& D = At(X, Y); D.R *= K; D.G *= K; D.B *= K; }
		void Rect(float X0, float Y0, float X1, float Y1, const FLinearColor& C, float A)
		{
			for (int32 y = FMath::FloorToInt(Y0); y < FMath::CeilToInt(Y1); ++y)
				for (int32 x = FMath::FloorToInt(X0); x < FMath::CeilToInt(X1); ++x)
					Over(x, y, C, A);
		}
		/** Anti-aliased thick line (wraps round the edges, so tiling textures stay seamless). */
		void Line(float X0, float Y0, float X1, float Y1, float Width, const FLinearColor& C, float A)
		{
			const float R = Width * 0.5f + 1.f;
			const int32 MinX = FMath::FloorToInt(FMath::Min(X0, X1) - R), MaxX = FMath::CeilToInt(FMath::Max(X0, X1) + R);
			const int32 MinY = FMath::FloorToInt(FMath::Min(Y0, Y1) - R), MaxY = FMath::CeilToInt(FMath::Max(Y0, Y1) + R);
			const FVector2D P0(X0, Y0), P1(X1, Y1), D = P1 - P0;
			const float L2 = FMath::Max(D.SizeSquared(), 1e-4);
			for (int32 y = MinY; y <= MaxY; ++y)
				for (int32 x = MinX; x <= MaxX; ++x)
				{
					const FVector2D P(x + 0.5f, y + 0.5f);
					const float T = FMath::Clamp(FVector2D::DotProduct(P - P0, D) / L2, 0.f, 1.f);
					const float Dist = FVector2D::Distance(P, P0 + D * T);
					Over(x, y, C, A * FMath::Clamp(Width * 0.5f + 0.5f - Dist, 0.f, 1.f));
				}
		}
		void Disc(float Cx, float Cy, float R, const FLinearColor& C, float A)
		{
			for (int32 y = FMath::FloorToInt(Cy - R - 1); y <= FMath::CeilToInt(Cy + R + 1); ++y)
				for (int32 x = FMath::FloorToInt(Cx - R - 1); x <= FMath::CeilToInt(Cx + R + 1); ++x)
				{
					const float Dist = FVector2D::Distance(FVector2D(x + 0.5f, y + 0.5f), FVector2D(Cx, Cy));
					Over(x, y, C, A * FMath::Clamp(R + 0.5f - Dist, 0.f, 1.f));
				}
		}
		/** Grain overlay: multiplies brightness by 1 +- Amount with fine tileable noise. */
		void Grain(float Amount, int32 Period, int32 Seed)
		{
			for (int32 y = 0; y < H; ++y)
				for (int32 x = 0; x < W; ++x)
				{
					const float N = Fbm((x + 0.5f) / W, (y + 0.5f) / H, Period, 3, Seed) - 0.5f;
					const float F = (Rand01(x, y, Seed + 7) - 0.5f) * 0.5f;
					Mul(x, y, 1.f + (N + F) * Amount);
				}
		}
		/** Faint horizontal brushed streaks. */
		void Streaks(int32 N, float Alpha, int32 Seed)
		{
			for (int32 i = 0; i < N; ++i)
			{
				const float Y = Rand01(i, 1, Seed) * H, X = Rand01(i, 2, Seed) * W, L = 20.f + Rand01(i, 3, Seed) * W * 0.35f;
				const bool bLight = Rand01(i, 4, Seed) < 0.5f;
				Line(X, Y, X + L, Y + (Rand01(i, 5, Seed) - 0.5f) * 2.f, 0.8f + Rand01(i, 6, Seed), bLight ? FLinearColor::White : FLinearColor::Black, Alpha * (0.4f + Rand01(i, 7, Seed)));
			}
		}
		TArray<FColor> ToColors() const
		{
			TArray<FColor> Out;
			Out.SetNumUninitialized(Px.Num());
			for (int32 i = 0; i < Px.Num(); ++i)
			{
				const FLinearColor& C = Px[i];
				Out[i] = FColor(uint8(FMath::Clamp(C.R, 0.f, 1.f) * 255.f + 0.5f), uint8(FMath::Clamp(C.G, 0.f, 1.f) * 255.f + 0.5f),
					uint8(FMath::Clamp(C.B, 0.f, 1.f) * 255.f + 0.5f), uint8(FMath::Clamp(C.A, 0.f, 1.f) * 255.f + 0.5f));
			}
			return Out;
		}
	};

	// ---- asset helpers ----
	bool Exists(const FString& Name) { return FPackageName::DoesPackageExist(FRobotArt::Folder() / Name); }

	void Save(UObject* Asset)
	{
		UPackage* Pkg = Asset->GetPackage();
		Pkg->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(Asset);
		const FString File = FPackageName::LongPackageNameToFilename(Pkg->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		Args.SaveFlags = SAVE_NoError;
		if (!UPackage::SavePackage(Pkg, Asset, *File, Args))
			UE_LOG(LogTemp, Warning, TEXT("Robot Duel: could not save %s"), *File);
	}

	UTexture2D* MakeTexture(const FString& Name, const FPaint& P, bool bAlpha)
	{
		if (Exists(Name)) return LoadGenerated<UTexture2D>(Name);
		UPackage* Pkg = CreatePackage(*(FRobotArt::Folder() / Name));
		Pkg->FullyLoad();
		UTexture2D* T = NewObject<UTexture2D>(Pkg, *Name, RF_Public | RF_Standalone | RF_Transactional);
		const TArray<FColor> Px = P.ToColors();
		T->Source.Init(P.W, P.H, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Px.GetData()));
		T->SRGB = true;
		T->CompressionSettings = TC_Default;
		T->CompressionNoAlpha = !bAlpha;
		T->LODGroup = TEXTUREGROUP_World;
		T->AddressX = TA_Wrap;
		T->AddressY = TA_Wrap;
		T->PostEditChange();
		Save(T);
		return T;
	}

	// ---- the textures ----
	FPaint PaintGrain()
	{
		const int32 S = 512;
		FPaint P(S, S, FLinearColor(0.86f, 0.86f, 0.86f, 1.f));
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float U = (x + 0.5f) / S, V = (y + 0.5f) / S;
				const float Big = Fbm(U, V, 4, 4, 11), Mid = Fbm(U, V, 16, 3, 23);
				float K = 0.9f + (Mid - 0.5f) * 0.22f;
				K *= FMath::Lerp(1.f, 0.78f, Smooth(0.55f, 0.8f, Big)); // grime patches
				P.At(x, y) = FLinearColor(K, K, K, 1.f);
			}
		P.Streaks(500, 0.05f, 5);
		P.Grain(0.08f, 64, 3);
		return P;
	}

	FPaint PaintPanels()
	{
		// a 2 x 2 block of floor plates: seams, bevel highlight, corner bolts, oil stains
		const int32 S = 512, Half = S / 2;
		FPaint P(S, S, FLinearColor::White);
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float U = (x + 0.5f) / S, V = (y + 0.5f) / S;
				const int32 Panel = (x / Half) + 2 * (y / Half);
				const float Tone = 0.86f + (Rand01(Panel, 0, 77) - 0.5f) * 0.1f;
				float K = Tone + (Fbm(U, V, 8, 4, 41) - 0.5f) * 0.16f;
				K *= FMath::Lerp(1.f, 0.72f, Smooth(0.62f, 0.85f, Fbm(U, V, 4, 3, 91))); // oil stains
				P.At(x, y) = FLinearColor(K, K, K, 1.f);
			}
		for (int32 k = 0; k < 2; ++k)
		{
			const float C = k * Half;
			P.Rect(C - 2, 0, C + 2, S, FLinearColor(0.25f, 0.25f, 0.25f), 0.9f);
			P.Rect(0, C - 2, S, C + 2, FLinearColor(0.25f, 0.25f, 0.25f), 0.9f);
			P.Rect(C + 2, 0, C + 3, S, FLinearColor::White, 0.25f);
			P.Rect(0, C + 2, S, C + 3, FLinearColor::White, 0.25f);
		}
		for (int32 py = 0; py < 2; ++py)
			for (int32 px = 0; px < 2; ++px)
				for (int32 cy = 0; cy < 2; ++cy)
					for (int32 cx = 0; cx < 2; ++cx)
					{
						const float X = px * Half + (cx ? Half - 16.f : 16.f), Y = py * Half + (cy ? Half - 16.f : 16.f);
						P.Disc(X, Y, 5.f, FLinearColor(0.35f, 0.35f, 0.35f), 0.9f);
						P.Disc(X - 1.f, Y - 1.f, 2.f, FLinearColor::White, 0.35f);
					}
		P.Grain(0.07f, 64, 9);
		return P;
	}

	FPaint PaintMarkings()
	{
		// arena floor paint over a unit disc: hazard ring at the edge, centre circles, a cross. Alpha = paint coverage.
		const int32 S = 2048;
		FPaint P(S, S, FLinearColor(1.f, 1.f, 1.f, 0.f));
		const FLinearColor Yel = Hx(TEXT("d6a92a")), Blk = Hx(TEXT("1b1b1b")), Wht = Hx(TEXT("e6e6dc"));
		const float Px1 = 1.5f / (S * 0.5f); // one and a half pixels in disc units, for anti-aliasing
		auto Band = [&](float R, float R0, float R1) { return Smooth(R0 - Px1, R0 + Px1, R) * (1.f - Smooth(R1 - Px1, R1 + Px1, R)); };
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float Dx = (x + 0.5f) / (S * 0.5f) - 1.f, Dy = (y + 0.5f) / (S * 0.5f) - 1.f;
				const float R = FMath::Sqrt(Dx * Dx + Dy * Dy);
				const float Wear = FMath::Clamp(0.45f + 0.75f * Fbm((x + 0.5f) / S, (y + 0.5f) / S, 32, 3, 61), 0.f, 1.f);
				FLinearColor C = Wht;
				float A = 0.f;
				// outer hazard band, 64 segments
				if (const float B = Band(R, 0.955f, 0.99f); B > 0.f)
				{
					const float Ang = FMath::Atan2(Dy, Dx) / (2.f * PI) + 0.5f;
					C = (FMath::FloorToInt(Ang * 64.f) % 2) ? Blk : Yel;
					A = B;
				}
				else if (const float L = Band(R, 0.938f, 0.946f); L > 0.f) { C = Wht; A = L * 0.6f; }
				else if (const float C1 = Band(R, 0.228f, 0.240f); C1 > 0.f) { C = Wht; A = C1 * 0.6f; }
				else if (const float C2 = Band(R, 0.583f, 0.589f); C2 > 0.f) { C = Wht; A = C2 * 0.5f; }
				// diagonal cross in the middle
				const float Rx = (Dx + Dy) * 0.70710678f, Ry = (Dx - Dy) * 0.70710678f;
				const float Arm1 = Smooth(0.117f + Px1, 0.117f - Px1, FMath::Abs(Rx)) * Smooth(0.0176f + Px1, 0.0176f - Px1, FMath::Abs(Ry));
				const float Arm2 = Smooth(0.117f + Px1, 0.117f - Px1, FMath::Abs(Ry)) * Smooth(0.0176f + Px1, 0.0176f - Px1, FMath::Abs(Rx));
				const float Cross = FMath::Max(Arm1, Arm2) * 0.65f;
				if (Cross > A) { C = Yel; A = Cross; }
				C.A = A * Wear;
				P.Px[y * S + x] = C;
			}
		return P;
	}

	FPaint PaintStripe()
	{
		// the ring wall: dark upper band, hazard chevrons below (as in the prototype), grime streaks
		const int32 W = 512, H = 128, Top = 76;
		FPaint P(W, H, Hx(TEXT("3d4246")));
		const FLinearColor Yel = Hx(TEXT("d6a92a"));
		for (int32 y = Top + 4; y < H; ++y)
		{
			const float T = float(y - (Top + 4)) / float(H - (Top + 4));
			for (int32 x = 0; x < W; ++x)
			{
				const float Xs = x - 48.f * (1.f - T);
				const float M = FMath::Fmod(Xs + 960.f, 96.f);
				const float Cov = FMath::Clamp(FMath::Min(M, 48.f - M) + 0.5f, 0.f, 1.f);
				P.Over(x, y, Yel, Cov);
			}
		}
		P.Rect(0, 0, W, Top, Hx(TEXT("1a1c1e")), 1.f);
		P.Rect(0, Top, W, Top + 3, Hx(TEXT("5a6066")), 1.f);
		P.Rect(0, Top + 3, W, Top + 4, FLinearColor::Black, 0.5f);
		for (int32 i = 0; i < 40; ++i) // rust / grime streaks running down
		{
			const float X = Rand01(i, 0, 17) * W, L = 20.f + Rand01(i, 1, 17) * 60.f;
			P.Line(X, Top + 4.f, X + (Rand01(i, 2, 17) - 0.5f) * 4.f, Top + 4.f + L, 2.f + Rand01(i, 3, 17) * 4.f, Hx(TEXT("3a2a1c")), 0.18f);
		}
		P.Grain(0.12f, 32, 13);
		return P;
	}

	FPaint PaintRibs()
	{
		const int32 W = 256, H = 128;
		FPaint P(W, H, FLinearColor(0.66f, 0.66f, 0.66f, 1.f));
		for (int32 x = 0; x < W; x += 16)
		{
			P.Rect(x, 0, x + 6, H, FLinearColor(0.38f, 0.38f, 0.38f), 0.8f);
			P.Rect(x + 6, 0, x + 7, H, FLinearColor::White, 0.25f);
		}
		P.Rect(0, 0, W, 6, FLinearColor(0.3f, 0.3f, 0.3f), 1.f);
		P.Rect(0, H - 6, W, H, FLinearColor(0.3f, 0.3f, 0.3f), 1.f);
		P.Streaks(80, 0.05f, 29);
		P.Grain(0.14f, 16, 21);
		return P;
	}

	FPaint PaintCrate()
	{
		const int32 S = 256;
		FPaint P(S, S, FLinearColor(0.72f, 0.72f, 0.72f, 1.f));
		for (int32 y = 26; y < S - 26; y += 34) P.Rect(22, y, S - 22, y + 2, FLinearColor(0.35f, 0.35f, 0.35f), 0.7f); // planks
		P.Line(22, 22, S - 22, S - 22, 20.f, FLinearColor(0.6f, 0.6f, 0.6f), 1.f); // brace
		P.Line(22, 22, S - 22, S - 22, 22.f, FLinearColor::Black, 0.15f);
		P.Line(22, 22, S - 22, S - 22, 18.f, FLinearColor(0.62f, 0.62f, 0.62f), 1.f);
		const FLinearColor Frame(0.5f, 0.5f, 0.5f);
		P.Rect(0, 0, S, 22, Frame, 1.f); P.Rect(0, S - 22, S, S, Frame, 1.f);
		P.Rect(0, 0, 22, S, Frame, 1.f); P.Rect(S - 22, 0, S, S, Frame, 1.f);
		P.Rect(22, 22, S - 22, 24, FLinearColor::Black, 0.35f); P.Rect(22, 22, 24, S - 22, FLinearColor::Black, 0.35f);
		P.Rect(0, 0, S, 2, FLinearColor::White, 0.3f); P.Rect(0, 0, 2, S, FLinearColor::White, 0.3f);
		for (const FVector2D& B : { FVector2D(11, 11), FVector2D(S - 11, 11), FVector2D(11, S - 11), FVector2D(S - 11, S - 11) })
			P.Disc(B.X, B.Y, 4.f, FLinearColor(0.3f, 0.3f, 0.3f), 1.f);
		P.Grain(0.16f, 16, 37);
		return P;
	}

	FPaint PaintRing()
	{
		const int32 S = 256;
		FPaint P(S, S, FLinearColor(1.f, 1.f, 1.f, 0.f));
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float Dx = (x + 0.5f) / (S * 0.5f) - 1.f, Dy = (y + 0.5f) / (S * 0.5f) - 1.f, R = FMath::Sqrt(Dx * Dx + Dy * Dy);
				const float M = FMath::Max(Smooth(0.72f, 0.88f, R) * (1.f - Smooth(0.93f, 0.99f, R)), 0.08f * (1.f - Smooth(0.85f, 0.9f, R)));
				P.Px[y * S + x] = FLinearColor(M, M, M, M);
			}
		return P;
	}

	FPaint PaintScorch()
	{
		const int32 S = 256;
		FPaint P(S, S, FLinearColor(0.f, 0.f, 0.f, 0.f));
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float U = (x + 0.5f) / S, V = (y + 0.5f) / S;
				const float Dx = U * 2.f - 1.f, Dy = V * 2.f - 1.f, R = FMath::Sqrt(Dx * Dx + Dy * Dy);
				const float N = Fbm(U, V, 6, 4, 53);
				float M = 1.f - Smooth(0.3f, 0.92f, R + (N - 0.5f) * 0.55f);
				M *= 0.75f + 0.25f * Fbm(U, V, 24, 2, 59);
				if (R > 0.55f && R < 1.f && Rand01(x / 6, y / 6, 61) > 0.985f) M = FMath::Max(M, 0.7f); // splatter specks
				P.Px[y * S + x] = FLinearColor(M, M, M, M);
			}
		return P;
	}

	// ---- material graph helpers ----
	using UMEL = UMaterialEditingLibrary;

	template <class T>
	T* Node(UMaterial* M, int32 X, int32 Y) { return Cast<T>(UMEL::CreateMaterialExpression(M, T::StaticClass(), X, Y)); }

	UMaterialExpressionScalarParameter* Scalar(UMaterial* M, const TCHAR* Name, float Def, int32 X, int32 Y, int32 CpdIndex = -1)
	{
		UMaterialExpressionScalarParameter* E = Node<UMaterialExpressionScalarParameter>(M, X, Y);
		E->ParameterName = Name;
		E->DefaultValue = Def;
		if (CpdIndex >= 0) { E->bUseCustomPrimitiveData = true; E->PrimitiveDataIndex = uint8(CpdIndex); }
		return E;
	}
	UMaterialExpressionVectorParameter* Vec(UMaterial* M, const TCHAR* Name, const FLinearColor& Def, int32 X, int32 Y, int32 CpdIndex = -1)
	{
		UMaterialExpressionVectorParameter* E = Node<UMaterialExpressionVectorParameter>(M, X, Y);
		E->ParameterName = Name;
		E->DefaultValue = Def;
		if (CpdIndex >= 0) { E->bUseCustomPrimitiveData = true; E->PrimitiveDataIndex = uint8(CpdIndex); }
		return E;
	}
	UMaterialExpressionTextureSampleParameter2D* TexParam(UMaterial* M, const TCHAR* Name, UTexture* Def, int32 X, int32 Y)
	{
		UMaterialExpressionTextureSampleParameter2D* E = Node<UMaterialExpressionTextureSampleParameter2D>(M, X, Y);
		E->ParameterName = Name;
		E->Texture = Def;
		E->SamplerType = SAMPLERTYPE_Color;
		return E;
	}
	/** Output index by name ("" = first). Texture samples: RGB 0, R 1, G 2, B 3, A 4. */
	int32 OutIndex(UMaterialExpression* E, const TCHAR* Name)
	{
		if (!E || !Name || !*Name) return 0;
		const TArray<FExpressionOutput>& Outs = E->GetOutputs();
		for (int32 i = 0; i < Outs.Num(); ++i)
			if (Outs[i].OutputName.ToString().Equals(Name, ESearchCase::IgnoreCase)) return i;
		static const TCHAR* Known[] = { TEXT("RGB"), TEXT("R"), TEXT("G"), TEXT("B"), TEXT("A") };
		for (int32 i = 0; i < 5; ++i) if (FCString::Stricmp(Name, Known[i]) == 0) return FMath::Min(i, FMath::Max(0, Outs.Num() - 1));
		return 0;
	}
	void Link(FExpressionInput& In, UMaterialExpression* From, const TCHAR* Out) { if (From) In.Connect(OutIndex(From, Out), From); }
	void ToProperty(UMaterial* M, UMaterialExpression* From, const TCHAR* Out, EMaterialProperty P)
	{
		if (FExpressionInput* In = M->GetExpressionInputForProperty(P)) Link(*In, From, Out);
	}
	UMaterialExpression* Mul(UMaterial* M, UMaterialExpression* A, const TCHAR* AOut, UMaterialExpression* B, const TCHAR* BOut, int32 X, int32 Y)
	{
		UMaterialExpressionMultiply* E = Node<UMaterialExpressionMultiply>(M, X, Y);
		Link(E->A, A, AOut);
		Link(E->B, B, BOut);
		return E;
	}
	/** Lerp(A, B, Alpha); a null input uses the given constant. */
	UMaterialExpression* Lerp(UMaterial* M, UMaterialExpression* A, const TCHAR* AOut, float ConstA, UMaterialExpression* B, const TCHAR* BOut, float ConstB,
		UMaterialExpression* Alpha, const TCHAR* AlphaOut, int32 X, int32 Y)
	{
		UMaterialExpressionLinearInterpolate* E = Node<UMaterialExpressionLinearInterpolate>(M, X, Y);
		E->ConstA = ConstA;
		E->ConstB = ConstB;
		Link(E->A, A, AOut);
		Link(E->B, B, BOut);
		Link(E->Alpha, Alpha, AlphaOut);
		return E;
	}

	UMaterial* NewMaterial(const FString& Name)
	{
		UPackage* Pkg = CreatePackage(*(FRobotArt::Folder() / Name));
		Pkg->FullyLoad();
		return NewObject<UMaterial>(Pkg, *Name, RF_Public | RF_Standalone | RF_Transactional);
	}
	void Finish(UMaterial* M)
	{
		UMEL::LayoutMaterialExpressions(M);
		UMEL::RecompileMaterial(M);
		Save(M);
	}

	void MakeSurface(UTexture* White)
	{
		const FString Name = TEXT("M_RD_Surface");
		if (Exists(Name)) return;
		UMaterial* M = NewMaterial(Name);
		M->SetUsageByFlag(MATUSAGE_InstancedStaticMeshes,true);
		auto* Col = Vec(M, TEXT("Color"), FLinearColor(0.5f, 0.5f, 0.5f), -900, -300);
		auto* Met = Scalar(M, TEXT("Metallic"), 0.1f, -400, 0);
		auto* Rough = Scalar(M, TEXT("Roughness"), 0.75f, -600, 150);
		auto* Em = Vec(M, TEXT("Emissive"), FLinearColor::Black, -600, 350);
		auto* EmS = Scalar(M, TEXT("EmissiveStrength"), 0.f, -600, 500);
		auto* TC = Node<UMaterialExpressionTextureCoordinate>(M, -1500, -100);
		auto* Til = Scalar(M, TEXT("Tiling"), 1.f, -1500, 0);
		auto* DTil = Scalar(M, TEXT("DetailTiling"), 4.f, -1500, 150);
		auto* DAmt = Scalar(M, TEXT("DetailAmount"), 0.f, -900, 250);
		auto* UV1 = Mul(M, TC, TEXT(""), Til, TEXT(""), -1300, -100);
		auto* UV2 = Mul(M, TC, TEXT(""), DTil, TEXT(""), -1300, 100);
		auto* BaseT = TexParam(M, TEXT("BaseTex"), White, -1100, -150);
		auto* DetT = TexParam(M, TEXT("DetailTex"), White, -1100, 100);
		Link(BaseT->Coordinates, UV1, TEXT(""));
		Link(DetT->Coordinates, UV2, TEXT(""));
		auto* DL = Lerp(M, nullptr, TEXT(""), 1.f, DetT, TEXT("RGB"), 0.f, DAmt, TEXT(""), -700, 100);
		auto* C1 = Mul(M, Col, TEXT(""), BaseT, TEXT("RGB"), -600, -200);
		auto* C2 = Mul(M, C1, TEXT(""), DL, TEXT(""), -300, -150);
		ToProperty(M, C2, TEXT(""), MP_BaseColor);
		// roughness wobbles with the detail texture: darker grime = rougher
		auto* RV = Lerp(M, nullptr, TEXT(""), 1.3f, nullptr, TEXT(""), 0.8f, DetT, TEXT("R"), -700, 250);
		auto* RK = Lerp(M, nullptr, TEXT(""), 1.f, RV, TEXT(""), 0.f, DAmt, TEXT(""), -500, 250);
		auto* R2 = Mul(M, Rough, TEXT(""), RK, TEXT(""), -300, 200);
		ToProperty(M, R2, TEXT(""), MP_Roughness);
		ToProperty(M, Met, TEXT(""), MP_Metallic);
		auto* E = Mul(M, Em, TEXT(""), EmS, TEXT(""), -300, 400);
		ToProperty(M, E, TEXT(""), MP_EmissiveColor);
		Finish(M);
	}

	void MakeDecal(UTexture* White)
	{
		const FString Name = TEXT("M_RD_Decal");
		if (Exists(Name)) return;
		UMaterial* M = NewMaterial(Name);
		M->BlendMode = BLEND_Masked;
		M->OpacityMaskClipValue = 0.35f;
		auto* Col = Vec(M, TEXT("Color"), FLinearColor::White, -700, -200);
		auto* Rough = Scalar(M, TEXT("Roughness"), 0.8f, -400, 100);
		auto* BaseT = TexParam(M, TEXT("BaseTex"), White, -800, 0);
		auto* C = Mul(M, Col, TEXT(""), BaseT, TEXT("RGB"), -400, -150);
		ToProperty(M, C, TEXT(""), MP_BaseColor);
		ToProperty(M, Rough, TEXT(""), MP_Roughness);
		ToProperty(M, BaseT, TEXT("A"), MP_OpacityMask);
		Finish(M);
	}

	/** Shared graph of the two effect materials: colour and fade from Custom Primitive Data, a mask, a soft rim. */
	void MakeFx(UTexture* White, bool bAdditive)
	{
		const FString Name = bAdditive ? TEXT("M_RD_FxAdd") : TEXT("M_RD_FxSmoke");
		if (Exists(Name)) return;
		UMaterial* M = NewMaterial(Name);
		M->BlendMode = bAdditive ? BLEND_Additive : BLEND_Translucent;
		M->SetShadingModel(bAdditive ? MSM_Unlit : MSM_DefaultLit);
		M->TwoSided = true;
		auto* FxC = Vec(M, TEXT("FxColor"), FLinearColor(1.f, 0.6f, 0.2f, 1.f), -900, -250, 0);
		auto* FxA = Scalar(M, TEXT("FxAlpha"), 1.f, -900, -50, 3);
		auto* Mask = TexParam(M, TEXT("MaskTex"), White, -900, 100);
		auto* Fr = Node<UMaterialExpressionFresnel>(M, -900, 350);
		Fr->Exponent = 2.2f;
		Fr->BaseReflectFraction = 0.f;
		auto* SoftP = Scalar(M, TEXT("SoftEdge"), 1.f, -900, 500);
		auto* Inv = Lerp(M, nullptr, TEXT(""), 1.f, nullptr, TEXT(""), 0.f, Fr, TEXT(""), -700, 350);
		auto* Soft = Lerp(M, nullptr, TEXT(""), 1.f, Inv, TEXT(""), 0.f, SoftP, TEXT(""), -500, 400);
		auto* K1 = Mul(M, FxA, TEXT(""), Mask, TEXT("R"), -600, 0);
		auto* K2 = Mul(M, K1, TEXT(""), Soft, TEXT(""), -350, 100);
		if (bAdditive)
		{
			auto* E = Mul(M, FxC, TEXT(""), K2, TEXT(""), -150, -100);
			ToProperty(M, E, TEXT(""), MP_EmissiveColor);
		}
		else
		{
			ToProperty(M, FxC, TEXT(""), MP_BaseColor);
			ToProperty(M, K2, TEXT(""), MP_Opacity);
			auto* Rough = Scalar(M, TEXT("Roughness"), 1.f, -300, 300);
			ToProperty(M, Rough, TEXT(""), MP_Roughness);
		}
		Finish(M);
	}

	bool bRunning = false;
}

void FRobotArt::EnsureGenerated()
{
	using namespace RobotArtGen;
	if (bRunning || IsRunningCommandlet()) return;
	EnsureSmokeGenerated();
	EnsureFlameGenerated();
	EnsureHazeGenerated();
	EnsureHotMetalGenerated();
	EnsureShieldGenerated(); // the energy shield's honeycomb field (RobotShieldField.cpp)
	FRobotGunWear::EnsureGenerated(); // the worn gun material (RobotGunWear.cpp)
	EnsureScarsGenerated();
	FRobotVillageArt::EnsureGenerated(); // the village's ground, foliage and house textures (RobotVillageArt.cpp)
	if (Exists(TEXT("M_RD_Surface")) && Exists(TEXT("M_RD_Decal")) && Exists(TEXT("M_RD_FxAdd")) && Exists(TEXT("M_RD_FxSmoke"))) return;
	TGuardValue<bool> Guard(bRunning, true);
	UE_LOG(LogTemp, Display, TEXT("Robot Duel: generating arena and effect art in %s (first run only)"), *Folder());

	FPaint WhiteP(4, 4, FLinearColor::White);
	UTexture2D* White = MakeTexture(TEXT("T_White"), WhiteP, false);
	MakeTexture(TEXT("T_Grain"), PaintGrain(), false);
	MakeTexture(TEXT("T_Panels"), PaintPanels(), false);
	MakeTexture(TEXT("T_Markings"), PaintMarkings(), true);
	MakeTexture(TEXT("T_Stripe"), PaintStripe(), false);
	MakeTexture(TEXT("T_Ribs"), PaintRibs(), false);
	MakeTexture(TEXT("T_Crate"), PaintCrate(), false);
	MakeTexture(TEXT("T_Ring"), PaintRing(), true);
	MakeTexture(TEXT("T_Scorch"), PaintScorch(), true);

	MakeSurface(White);
	MakeDecal(White);
	MakeFx(White, true);
	MakeFx(White, false);
	FRobotGunWear::EnsureGenerated(); // on a first run it waits for T_White, made just above
}

static FAutoConsoleCommand GRobotArtCmd(
	TEXT("rd.GenerateArt"),
	TEXT("Robot Duel: build the generated arena / effect textures and materials if they are missing."),
	FConsoleCommandDelegate::CreateStatic(&FRobotArt::EnsureGenerated));

#endif // WITH_EDITOR
