// Generated art for the village map: ground layers, leaves, grass, bark, house walls and roofs (see RobotVillageArt.h).
#include "RobotVillageArt.h"

#include "RobotArt.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "UObject/UObjectGlobals.h"
#include "HAL/IConsoleManager.h"

namespace
{
	const TCHAR* VTerrainName = TEXT("M_RD_VTerrain");
	const TCHAR* VFoliageName = TEXT("M_RD_VFoliage");
	FString VPath(const FString& Name) { return FRobotArt::Folder() / Name; }

	UMaterialInterface* VLoad(TWeakObjectPtr<UMaterialInterface>& Cache, double& LastTry, const TCHAR* Name)
	{
		const double Now = FPlatformTime::Seconds();
		if (!Cache.IsValid() && Now - LastTry > 3.0)
		{
			LastTry = Now;
			Cache = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, *(VPath(Name) + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet));
		}
		return Cache.Get();
	}
}

UMaterialInterface* FRobotVillageArt::TerrainMaterial() { static TWeakObjectPtr<UMaterialInterface> M; static double T = -10.0; return VLoad(M, T, VTerrainName); }
UMaterialInterface* FRobotVillageArt::FoliageMaterial() { static TWeakObjectPtr<UMaterialInterface> M; static double T = -10.0; return VLoad(M, T, VFoliageName); }
UMaterialInterface* FRobotVillageArt::WinterTerrainMaterial() { static TWeakObjectPtr<UMaterialInterface> M; static double T = -10.0; return VLoad(M, T, TEXT("M_RD_WTerrain")); }

#if !WITH_EDITOR
void FRobotVillageArt::EnsureGenerated() {}
void FRobotVillageArt::EnsureWinterGenerated() {}
#else

#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionAdd.h"
#include "Materials/MaterialExpressionAppendVector.h"
#include "Materials/MaterialExpressionConstant3Vector.h"
#include "Materials/MaterialExpressionDotProduct.h"
#include "Materials/MaterialExpressionLinearInterpolate.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionPerInstanceRandom.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSine.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionTime.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionSubtract.h"
#include "Materials/MaterialExpressionSaturate.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "MaterialEditingLibrary.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	// ---- noise (same recipe as the arena art, own copy so this file stands alone) ----
	uint32 VHash(int32 X, int32 Y, int32 Seed)
	{
		uint32 H = uint32(X) * 374761393u + uint32(Y) * 668265263u + uint32(Seed) * 1442695041u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return H ^ (H >> 16);
	}
	float VRand(int32 X, int32 Y, int32 Seed) { return (VHash(X, Y, Seed) & 0xffffff) / float(0xffffff); }
	/** tileable value noise, U V in 0..1 */
	float VNoise(float U, float V, int32 Period, int32 Seed)
	{
		const float X = U * Period, Y = V * Period;
		const int32 X0 = FMath::FloorToInt(X), Y0 = FMath::FloorToInt(Y);
		const float Fx = X - X0, Fy = Y - Y0;
		const float Sx = Fx * Fx * (3.f - 2.f * Fx), Sy = Fy * Fy * (3.f - 2.f * Fy);
		auto L = [&](int32 I, int32 J) { return VRand(((I % Period) + Period) % Period, ((J % Period) + Period) % Period, Seed); };
		return FMath::Lerp(FMath::Lerp(L(X0, Y0), L(X0 + 1, Y0), Sx), FMath::Lerp(L(X0, Y0 + 1), L(X0 + 1, Y0 + 1), Sx), Sy);
	}
	float VFbm(float U, float V, int32 Period, int32 Octaves, int32 Seed)
	{
		float Sum = 0.f, Amp = 0.5f, Norm = 0.f;
		for (int32 o = 0; o < Octaves; ++o) { Sum += VNoise(U, V, Period << o, Seed + o * 31) * Amp; Norm += Amp; Amp *= 0.5f; }
		return Sum / Norm;
	}
	float VSmooth(float E0, float E1, float X) { const float T = FMath::Clamp((X - E0) / (E1 - E0), 0.f, 1.f); return T * T * (3.f - 2.f * T); }

	/** small CPU painter, display colours 0..1; everything wraps round the edges so tiling textures stay seamless */
	struct FVPaint
	{
		int32 W, H;
		TArray<FLinearColor> Px;
		FVPaint(int32 InW, int32 InH, const FLinearColor& Fill) : W(InW), H(InH) { Px.Init(Fill, W * H); }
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
		void Line(float X0, float Y0, float X1, float Y1, float W0, float W1, const FLinearColor& C0, const FLinearColor& C1, float A)
		{
			const float R = FMath::Max(W0, W1) * 0.5f + 1.f;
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
					const float Wd = FMath::Lerp(W0, W1, T);
					Over(x, y, FMath::Lerp(C0, C1, T), A * FMath::Clamp(Wd * 0.5f + 0.5f - Dist, 0.f, 1.f));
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
		/** a leaf: an ellipse along angle Ang, lighter down its middle, a darker midrib */
		void Leaf(float Cx, float Cy, float Len, float Wid, float Ang, const FLinearColor& C, float A)
		{
			const float Co = FMath::Cos(Ang), Sn = FMath::Sin(Ang), R = Len * 0.5f + 1.f;
			for (int32 y = FMath::FloorToInt(Cy - R); y <= FMath::CeilToInt(Cy + R); ++y)
				for (int32 x = FMath::FloorToInt(Cx - R); x <= FMath::CeilToInt(Cx + R); ++x)
				{
					const float Dx = x + 0.5f - Cx, Dy = y + 0.5f - Cy;
					const float Lx = (Dx * Co + Dy * Sn) / (Len * 0.5f), Ly = (-Dx * Sn + Dy * Co) / (Wid * 0.5f);
					// pointed at both ends: narrower toward the tips
					const float Taper = 1.f - Lx * Lx;
					if (Taper <= 0.f) continue;
					const float E = Ly * Ly / FMath::Max(Taper, 0.01f);
					const float Cov = FMath::Clamp((1.f - E) * Wid * 0.5f, 0.f, 1.f);
					if (Cov <= 0.f) continue;
					const float Shade = 0.82f + 0.3f * (1.f - FMath::Abs(Ly)) - (FMath::Abs(Ly) < 0.12f ? 0.12f : 0.f) + Lx * 0.06f;
					Over(x, y, C * Shade, A * Cov);
				}
		}
		void Grain(float Amount, int32 Period, int32 Seed)
		{
			for (int32 y = 0; y < H; ++y)
				for (int32 x = 0; x < W; ++x)
				{
					const float N = VFbm((x + 0.5f) / W, (y + 0.5f) / H, Period, 3, Seed) - 0.5f;
					const float F = (VRand(x, y, Seed + 7) - 0.5f) * 0.5f;
					Mul(x, y, 1.f + (N + F) * Amount);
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
	FLinearColor VGrey(float K) { return FLinearColor(K, K, K, 1.f); }

	// ---- assets ----
	bool VExists(const FString& Name) { return FPackageName::DoesPackageExist(VPath(Name)); }
	void VSave(UObject* Asset)
	{
		UPackage* Pkg = Asset->GetPackage();
		Pkg->MarkPackageDirty();
		FAssetRegistryModule::AssetCreated(Asset);
		const FString File = FPackageName::LongPackageNameToFilename(Pkg->GetName(), FPackageName::GetAssetPackageExtension());
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		Args.SaveFlags = SAVE_NoError;
		if (!UPackage::SavePackage(Pkg, Asset, *File, Args)) UE_LOG(LogTemp, Warning, TEXT("Robot Duel: could not save %s"), *File);
	}
	UTexture2D* VLoadTex(const FString& Name)
	{
		return Cast<UTexture2D>(StaticLoadObject(UTexture2D::StaticClass(), nullptr, *(VPath(Name) + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet));
	}
	UTexture2D* VTexture(const FString& Name, const TArray<FColor>& Px, int32 W, int32 H, bool bAlpha, bool bNormal)
	{
		if (VExists(Name)) return VLoadTex(Name);
		UPackage* Pkg = CreatePackage(*VPath(Name));
		Pkg->FullyLoad();
		UTexture2D* T = NewObject<UTexture2D>(Pkg, *Name, RF_Public | RF_Standalone | RF_Transactional);
		T->Source.Init(W, H, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Px.GetData()));
		T->SRGB = !bNormal;
		T->CompressionSettings = bNormal ? TC_Normalmap : TC_Default;
		T->CompressionNoAlpha = !bAlpha;
		T->LODGroup = TEXTUREGROUP_World;
		T->AddressX = TA_Wrap;
		T->AddressY = TA_Wrap;
		T->PostEditChange();
		VSave(T);
		return T;
	}
	UTexture2D* VTexture(const FString& Name, const FVPaint& P, bool bAlpha) { return VExists(Name) ? VLoadTex(Name) : VTexture(Name, P.ToColors(), P.W, P.H, bAlpha, false); }

	/** a tangent-space normal map from a height field (wraps) */
	TArray<FColor> VNormals(const TArray<float>& Ht, int32 W, int32 H, float Strength)
	{
		TArray<FColor> Out;
		Out.SetNumUninitialized(W * H);
		auto At = [&](int32 X, int32 Y) { X = ((X % W) + W) % W; Y = ((Y % H) + H) % H; return Ht[Y * W + X]; };
		for (int32 y = 0; y < H; ++y)
			for (int32 x = 0; x < W; ++x)
			{
				const float Dx = (At(x + 1, y) - At(x - 1, y)) * Strength, Dy = (At(x, y + 1) - At(x, y - 1)) * Strength;
				FVector N(-Dx, -Dy, 1.f);
				N.Normalize();
				Out[y * W + x] = FColor(uint8(FMath::Clamp(N.X * 127.5f + 127.5f, 0.f, 255.f)), uint8(FMath::Clamp(N.Y * 127.5f + 127.5f, 0.f, 255.f)), uint8(FMath::Clamp(N.Z * 127.5f + 127.5f, 0.f, 255.f)), 255);
			}
		return Out;
	}

	// ---- the textures ----
	/** a cluster of leaves on transparent ground, densest in the middle, a few twigs */
	FVPaint PaintLeaves()
	{
		const int32 S = 512;
		FVPaint P(S, S, FLinearColor(0.36f, 0.42f, 0.24f, 0.f));
		for (int32 i = 0; i < 14; ++i)
		{
			const float A = VRand(i, 1, 801) * 2.f * PI, L = S * (0.18f + 0.22f * VRand(i, 2, 801));
			P.Line(S * 0.5f, S * 0.5f, S * 0.5f + FMath::Cos(A) * L, S * 0.5f + FMath::Sin(A) * L, 5.f, 1.5f, FLinearColor(0.32f, 0.25f, 0.18f), FLinearColor(0.4f, 0.33f, 0.22f), 1.f);
		}
		for (int32 i = 0; i < 520; ++i)
		{
			// gaussian-ish spread round the centre
			const float R = FMath::Sqrt(-2.f * FMath::Loge(FMath::Max(1e-4f, VRand(i, 3, 803)))) * 0.17f, A = VRand(i, 4, 803) * 2.f * PI;
			const float X = S * (0.5f + FMath::Cos(A) * R), Y = S * (0.5f + FMath::Sin(A) * R);
			if (X < 14.f || Y < 14.f || X > S - 14.f || Y > S - 14.f) continue;
			const float T = VRand(i, 5, 803);
			const FLinearColor C = FMath::Lerp(FLinearColor(0.55f, 0.66f, 0.36f), FLinearColor(0.78f, 0.86f, 0.5f), T) * (0.75f + 0.35f * VRand(i, 6, 803));
			P.Leaf(X, Y, 20.f + 16.f * VRand(i, 7, 803), 8.f + 6.f * VRand(i, 8, 803), A + (VRand(i, 9, 803) - 0.5f) * 1.6f, C, 1.f);
		}
		return P;
	}

	/** grass blades growing up and down from the middle line (the card stands half sunk, so either way up works) */
	FVPaint PaintBlades()
	{
		const int32 S = 256;
		FVPaint P(S, S, FLinearColor(0.45f, 0.55f, 0.3f, 0.f));
		for (int32 i = 0; i < 150; ++i)
		{
			const float X = 10.f + VRand(i, 1, 811) * (S - 20.f), Hh = S * 0.5f * (0.35f + 0.6f * VRand(i, 2, 811));
			const float Lean = (VRand(i, 3, 811) - 0.5f) * Hh * 0.6f, Wd = 2.5f + 3.f * VRand(i, 4, 811);
			const FLinearColor Base = FLinearColor(0.42f, 0.5f, 0.28f) * (0.8f + 0.3f * VRand(i, 5, 811));
			const FLinearColor Tip = VRand(i, 6, 811) < 0.25f ? FLinearColor(0.85f, 0.8f, 0.52f) : FLinearColor(0.7f, 0.82f, 0.45f);
			for (float Sg : { -1.f, 1.f })
			{
				// two strokes: a straight lower half and a bending upper half
				const float Mx = X + Lean * 0.35f, My = S * 0.5f - Sg * Hh * 0.5f;
				P.Line(X, S * 0.5f, Mx, My, Wd, Wd * 0.7f, Base, FMath::Lerp(Base, Tip, 0.5f), 1.f);
				P.Line(Mx, My, X + Lean, S * 0.5f - Sg * Hh, Wd * 0.7f, 0.6f, FMath::Lerp(Base, Tip, 0.5f), Tip, 1.f);
			}
		}
		return P;
	}

	/** grass ground seen from above: luminance with a little hue (the material tints it) */
	FVPaint PaintGround()
	{
		const int32 S = 512;
		FVPaint P(S, S, VGrey(0.8f));
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float U = (x + 0.5f) / S, V = (y + 0.5f) / S;
				const float K = 0.72f + 0.28f * VFbm(U, V, 6, 4, 821);
				const float Hue = VFbm(U, V, 3, 3, 823) - 0.5f;
				P.At(x, y) = FLinearColor(K * (1.f + Hue * 0.18f), K, K * (1.f - Hue * 0.25f), 1.f);
			}
		for (int32 i = 0; i < 2600; ++i)
		{
			const float X = VRand(i, 1, 825) * S, Y = VRand(i, 2, 825) * S, A = VRand(i, 3, 825) * 2.f * PI, L = 5.f + 9.f * VRand(i, 4, 825);
			const bool bLight = VRand(i, 5, 825) < 0.55f;
			P.Line(X, Y, X + FMath::Cos(A) * L, Y + FMath::Sin(A) * L, 1.6f, 0.6f, VGrey(bLight ? 1.f : 0.5f), VGrey(bLight ? 1.1f : 0.6f), 0.35f);
		}
		P.Grain(0.08f, 64, 827);
		return P;
	}

	/** bare earth: soil, pebbles, cracks */
	FVPaint PaintDirt(TArray<float>* OutHeight)
	{
		const int32 S = 512;
		FVPaint P(S, S, VGrey(0.8f));
		TArray<float> Ht; Ht.Init(0.f, S * S);
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float U = (x + 0.5f) / S, V = (y + 0.5f) / S;
				const float K = 0.7f + 0.3f * VFbm(U, V, 8, 4, 831);
				P.At(x, y) = FLinearColor(K, K * 0.97f, K * 0.92f, 1.f);
				Ht[y * S + x] = VFbm(U, V, 16, 3, 833) * 0.6f;
			}
		for (int32 i = 0; i < 700; ++i)
		{
			const float X = VRand(i, 1, 835) * S, Y = VRand(i, 2, 835) * S, R = 1.5f + 5.f * FMath::Square(VRand(i, 3, 835));
			const float K = 0.6f + 0.6f * VRand(i, 4, 835);
			P.Disc(X, Y + 1.f, R, VGrey(0.35f), 0.4f); // shadow
			P.Disc(X, Y, R, FLinearColor(K, K * 0.96f, K * 0.9f), 1.f);
			for (int32 y = FMath::FloorToInt(Y - R); y <= FMath::CeilToInt(Y + R); ++y)
				for (int32 x = FMath::FloorToInt(X - R); x <= FMath::CeilToInt(X + R); ++x)
				{
					const float D = FVector2D::Distance(FVector2D(x + 0.5f, y + 0.5f), FVector2D(X, Y));
					if (D < R) { float& Hv = Ht[(((y % S) + S) % S) * S + (((x % S) + S) % S)]; Hv = FMath::Max(Hv, 0.6f + FMath::Sqrt(1.f - FMath::Square(D / R)) * R * 0.25f); }
				}
		}
		for (int32 i = 0; i < 30; ++i)
		{
			float X = VRand(i, 1, 837) * S, Y = VRand(i, 2, 837) * S, A = VRand(i, 3, 837) * 2.f * PI;
			for (int32 k = 0; k < 6; ++k)
			{
				const float L = 8.f + 14.f * VRand(i, k + 10, 837), Nx = X + FMath::Cos(A) * L, Ny = Y + FMath::Sin(A) * L;
				P.Line(X, Y, Nx, Ny, 1.6f, 1.0f, VGrey(0.4f), VGrey(0.45f), 0.6f);
				X = Nx; Y = Ny; A += (VRand(i, k + 20, 837) - 0.5f) * 1.4f;
			}
		}
		P.Grain(0.1f, 64, 839);
		if (OutHeight) *OutHeight = Ht;
		return P;
	}

	/** ploughed / sown rows across U */
	FVPaint PaintRows()
	{
		const int32 S = 256;
		FVPaint P(S, S, VGrey(0.8f));
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float U = (x + 0.5f) / S, V = (y + 0.5f) / S;
				const float Row = 0.5f + 0.5f * FMath::Cos(V * 2.f * PI * 16.f);
				const float K = (0.62f + 0.38f * Row) * (0.85f + 0.3f * VFbm(U, V, 8, 3, 841));
				P.At(x, y) = FLinearColor(K, K, K * 0.95f, 1.f);
			}
		P.Grain(0.12f, 32, 843);
		return P;
	}

	/** bark: vertical furrows (T_VBark) or white birch with dark dashes (T_VBirch) */
	FVPaint PaintBark(bool bBirch)
	{
		const int32 S = 256;
		FVPaint P(S, S, VGrey(bBirch ? 0.92f : 0.7f));
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float U = (x + 0.5f) / S, V = (y + 0.5f) / S;
				const float F = VFbm(U, V * 0.25f, 16, 3, bBirch ? 851 : 853);
				const float K = bBirch ? 0.86f + 0.12f * F : 0.45f + 0.55f * VSmooth(0.3f, 0.7f, F);
				P.At(x, y) = FLinearColor(K, K * (bBirch ? 0.99f : 0.92f), K * (bBirch ? 0.96f : 0.85f), 1.f);
			}
		if (bBirch)
			for (int32 i = 0; i < 90; ++i)
			{
				const float X = VRand(i, 1, 855) * S, Y = VRand(i, 2, 855) * S, L = 6.f + 26.f * VRand(i, 3, 855);
				P.Line(X, Y, X + L, Y + (VRand(i, 4, 855) - 0.5f) * 3.f, 1.5f + 3.f * VRand(i, 5, 855), 1.f, VGrey(0.12f), VGrey(0.2f), 0.9f);
			}
		P.Grain(0.1f, 32, 857);
		return P;
	}

	/** walls of horizontal round logs: each log lit on top, dark caulked seams */
	FVPaint PaintLogs()
	{
		const int32 S = 512, N = 11;
		FVPaint P(S, S, VGrey(0.7f));
		for (int32 y = 0; y < S; ++y)
		{
			const float T = FMath::Fmod(float(y) / S * N, 1.f);
			const float Round = FMath::Sin(T * PI);
			for (int32 x = 0; x < S; ++x)
			{
				const float U = (x + 0.5f) / S;
				const float Grain = VFbm(U * 0.3f, (y + 0.5f) / S * 4.f, 16, 3, 861);
				float K = (0.42f + 0.5f * FMath::Pow(Round, 0.6f) - 0.1f * T) * (0.85f + 0.3f * Grain);
				if (Round < 0.18f) K *= 0.45f;
				P.At(x, y) = FLinearColor(K, K, K, 1.f);
			}
		}
		P.Grain(0.08f, 32, 863);
		return P;
	}

	/** brick courses with mortar */
	FVPaint PaintBrick()
	{
		const int32 S = 512, Rows = 34, Cols = 9;
		FVPaint P(S, S, VGrey(0.92f));
		const float Rh = float(S) / Rows, Cw = float(S) / Cols;
		for (int32 r = 0; r < Rows; ++r)
			for (int32 c = 0; c <= Cols; ++c)
			{
				const float X0 = c * Cw - (r % 2) * Cw * 0.5f, Y0 = r * Rh;
				const float K = 0.72f + 0.22f * VRand(r, c % Cols, 871);
				P.Rect(X0 + 1.5f, Y0 + 1.5f, X0 + Cw - 1.5f, Y0 + Rh - 1.5f, VGrey(K), 1.f);
			}
		P.Grain(0.12f, 64, 873);
		return P;
	}

	/** horizontal siding boards */
	FVPaint PaintSiding()
	{
		const int32 S = 256, N = 14;
		FVPaint P(S, S, VGrey(0.9f));
		for (int32 y = 0; y < S; ++y)
		{
			const float T = FMath::Fmod(float(y) / S * N, 1.f);
			const float K = 0.8f + 0.18f * T - (T > 0.94f ? 0.3f : 0.f);
			for (int32 x = 0; x < S; ++x) P.At(x, y) = VGrey(K);
		}
		P.Grain(0.05f, 32, 881);
		return P;
	}

	/** corrugated asbestos slate sheets: waves across U, overlapping rows */
	FVPaint PaintSlate()
	{
		const int32 S = 256;
		FVPaint P(S, S, VGrey(0.8f));
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float U = (x + 0.5f) / S, V = (y + 0.5f) / S;
				const float Wave = 0.5f + 0.5f * FMath::Sin(U * 2.f * PI * 10.f);
				const float Row = FMath::Fmod(V * 4.f, 1.f);
				float K = (0.62f + 0.3f * Wave) * (0.8f + 0.3f * VFbm(U, V, 8, 4, 891));
				if (Row > 0.95f) K *= 0.6f;
				K *= FMath::Lerp(1.f, 0.75f, VSmooth(0.6f, 0.85f, VFbm(U, V, 4, 3, 893))); // lichen and grime
				P.At(x, y) = FLinearColor(K, K * 1.01f, K * 0.97f, 1.f);
			}
		return P;
	}

	FVPaint PaintPlaster()
	{
		const int32 S = 256;
		FVPaint P(S, S, VGrey(0.9f));
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float U = (x + 0.5f) / S, V = (y + 0.5f) / S;
				float K = 0.86f + 0.12f * VFbm(U, V, 8, 4, 901);
				K *= FMath::Lerp(1.f, 0.82f, VSmooth(0.65f, 0.9f, VFbm(U * 0.5f, V * 2.f, 4, 3, 903))); // damp streaks
				P.At(x, y) = VGrey(K);
			}
		return P;
	}

	/** asphalt: aggregate, patched repairs, cracks */
	FVPaint PaintAsphalt()
	{
		const int32 S = 512;
		FVPaint P(S, S, VGrey(0.8f));
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float U = (x + 0.5f) / S, V = (y + 0.5f) / S;
				float K = 0.75f + 0.2f * VFbm(U, V, 32, 2, 911) + (VRand(x, y, 913) - 0.5f) * 0.25f;
				K *= FMath::Lerp(1.f, 0.72f, VSmooth(0.62f, 0.66f, VFbm(U, V, 3, 3, 915))); // darker patches
				P.At(x, y) = VGrey(K);
			}
		for (int32 i = 0; i < 16; ++i)
		{
			float X = VRand(i, 1, 917) * S, Y = VRand(i, 2, 917) * S, A = VRand(i, 3, 917) * 2.f * PI;
			for (int32 k = 0; k < 9; ++k)
			{
				const float L = 10.f + 20.f * VRand(i, k + 10, 917), Nx = X + FMath::Cos(A) * L, Ny = Y + FMath::Sin(A) * L;
				P.Line(X, Y, Nx, Ny, 1.8f, 1.2f, VGrey(0.3f), VGrey(0.35f), 0.8f);
				X = Nx; Y = Ny; A += (VRand(i, k + 20, 917) - 0.5f) * 1.2f;
			}
		}
		return P;
	}

	/** vertical fence boards with dark gaps */
	FVPaint PaintBoards()
	{
		const int32 S = 256, N = 12;
		FVPaint P(S, S, VGrey(0.8f));
		for (int32 x = 0; x < S; ++x)
		{
			const int32 B = x * N / S;
			const float T = FMath::Fmod(float(x) / S * N, 1.f);
			const float Tone = 0.7f + 0.25f * VRand(B, 0, 921);
			for (int32 y = 0; y < S; ++y)
			{
				const float G = VFbm(T * 0.2f + B * 0.37f, (y + 0.5f) / S, 16, 3, 923);
				float K = Tone * (0.8f + 0.35f * G);
				if (T > 0.92f) K *= 0.25f;
				P.At(x, y) = FLinearColor(K, K * 0.97f, K * 0.92f, 1.f);
			}
		}
		return P;
	}

	/** spruce needles: dark, ragged horizontal tiers, for the cone layers */
	FVPaint PaintNeedles()
	{
		const int32 S = 256;
		FVPaint P(S, S, VGrey(0.6f));
		for (int32 i = 0; i < 1800; ++i)
		{
			const float X = VRand(i, 1, 931) * S, Y = VRand(i, 2, 931) * S, L = 6.f + 10.f * VRand(i, 3, 931), A = PI * 0.5f + (VRand(i, 4, 931) - 0.5f) * 1.2f;
			P.Line(X, Y, X + FMath::Cos(A) * L, Y + FMath::Sin(A) * L, 1.8f, 0.8f, VGrey(0.4f + 0.5f * VRand(i, 5, 931)), VGrey(0.8f), 0.7f);
		}
		P.Grain(0.15f, 32, 933);
		return P;
	}

	// ---- material graphs ----
	template <class T> T* VNode(UMaterial* M, int32 X, int32 Y)
	{
		// Standalone -game has no GEditor. Build the collection without editor UI notifications.
		auto* E=NewObject<T>(M,NAME_None,RF_Transactional);E->Material=M;
		E->UpdateMaterialExpressionGuid(true,false);E->UpdateParameterGuid(true,false);
		const int32 Index=M->GetExpressionCollection().Expressions.Num();
		E->MaterialExpressionEditorX=X?X:-1000+(Index%4)*240;E->MaterialExpressionEditorY=Y?Y:(Index/4)*200;
		M->GetExpressionCollection().AddExpression(E);return E;
	}
	UMaterialExpressionScalarParameter* VScalar(UMaterial* M, const TCHAR* Name, float Def, int32 X, int32 Y)
	{
		auto* E = VNode<UMaterialExpressionScalarParameter>(M, X, Y); E->ParameterName = Name; E->DefaultValue = Def; return E;
	}
	UMaterialExpressionVectorParameter* VVec(UMaterial* M, const TCHAR* Name, const FLinearColor& Def, int32 X, int32 Y)
	{
		auto* E = VNode<UMaterialExpressionVectorParameter>(M, X, Y); E->ParameterName = Name; E->DefaultValue = Def; return E;
	}
	UMaterialExpressionTextureSampleParameter2D* VTexP(UMaterial* M, const TCHAR* Name, UTexture* Def, bool bNormal, int32 X, int32 Y)
	{
		auto* E = VNode<UMaterialExpressionTextureSampleParameter2D>(M, X, Y);
		E->ParameterName = Name; E->Texture = Def; E->SamplerType = bNormal ? SAMPLERTYPE_Normal : SAMPLERTYPE_Color;
		return E;
	}
	// output indices: texture samples RGB 0, R 1, G 2, B 3, A 4; vertex colour the same
	UMaterialExpression* VMul(UMaterial* M, UMaterialExpression* A, int32 Ao, UMaterialExpression* B, int32 Bo)
	{
		auto* E = VNode<UMaterialExpressionMultiply>(M, 0, 0);
		if (A) E->A.Connect(Ao, A);
		if (B) E->B.Connect(Bo, B);
		return E;
	}
	UMaterialExpression* VMulC(UMaterial* M, UMaterialExpression* A, int32 Ao, float K)
	{
		auto* E = VNode<UMaterialExpressionMultiply>(M, 0, 0);
		E->A.Connect(Ao, A); E->ConstB = K;
		return E;
	}
	UMaterialExpression* VAdd(UMaterial* M, UMaterialExpression* A, int32 Ao, UMaterialExpression* B, int32 Bo)
	{
		auto* E = VNode<UMaterialExpressionAdd>(M, 0, 0);
		E->A.Connect(Ao, A); E->B.Connect(Bo, B);
		return E;
	}
	UMaterialExpression* VLerp(UMaterial* M, UMaterialExpression* A, int32 Ao, float Ca, UMaterialExpression* B, int32 Bo, float Cb, UMaterialExpression* Al, int32 Alo)
	{
		auto* E = VNode<UMaterialExpressionLinearInterpolate>(M, 0, 0);
		E->ConstA = Ca; E->ConstB = Cb;
		if (A) E->A.Connect(Ao, A);
		if (B) E->B.Connect(Bo, B);
		if (Al) E->Alpha.Connect(Alo, Al);
		return E;
	}
	UMaterial* VNewMaterial(const FString& Name)
	{
		UPackage* Pkg = CreatePackage(*VPath(Name));
		Pkg->FullyLoad();
		return NewObject<UMaterial>(Pkg, *Name, RF_Public | RF_Standalone | RF_Transactional);
	}
	void VFinish(UMaterial* M)
	{
		M->PostEditChange();
		VSave(M);
	}
	void VOut(UMaterial* M, UMaterialExpression* E, int32 O, EMaterialProperty P) { if (FExpressionInput* In = M->GetExpressionInputForProperty(P)) In->Connect(O, E); }

	void MakeTerrain(UTexture2D* Ground, UTexture2D* Dirt, UTexture2D* Rows, UTexture2D* Normal)
	{
		if (VExists(VTerrainName)) return;
		UMaterial* M = VNewMaterial(VTerrainName);
		auto* TC = VNode<UMaterialExpressionTextureCoordinate>(M, 0, 0); // UV0 in metres
		auto* VC = VNode<UMaterialExpressionVertexColor>(M, 0, 0);
		auto* UvG = VMul(M, TC, 0, VScalar(M, TEXT("GrassTiling"), 0.31f, 0, 0), 0);
		auto* UvM = VMul(M, TC, 0, VScalar(M, TEXT("MacroTiling"), 0.023f, 0, 0), 0);
		auto* UvD = VMul(M, TC, 0, VScalar(M, TEXT("DirtTiling"), 0.42f, 0, 0), 0);
		auto* UvF = VMul(M, TC, 0, VScalar(M, TEXT("FieldTiling"), 0.16f, 0, 0), 0);
		auto* G = VTexP(M, TEXT("GrassTex"), Ground, false, 0, 0); G->Coordinates.Connect(0, UvG);
		auto* Gm = VTexP(M, TEXT("GrassTex"), Ground, false, 0, 0); Gm->Coordinates.Connect(0, UvM);
		auto* D = VTexP(M, TEXT("DirtTex"), Dirt, false, 0, 0); D->Coordinates.Connect(0, UvD);
		auto* F = VTexP(M, TEXT("FieldTex"), Rows, false, 0, 0); F->Coordinates.Connect(0, UvF);
		auto* N = VTexP(M, TEXT("NormalTex"), Normal, true, 0, 0); N->Coordinates.Connect(0, UvD);
		auto* CG = VMul(M, G, 0, VVec(M, TEXT("GrassColor"), FLinearColor(0.16f, 0.24f, 0.07f), 0, 0), 0);
		auto* CY = VMul(M, G, 0, VVec(M, TEXT("DryColor"), FLinearColor(0.33f, 0.3f, 0.13f), 0, 0), 0);
		auto* CD = VMul(M, D, 0, VVec(M, TEXT("DirtColor"), FLinearColor(0.21f, 0.15f, 0.09f), 0, 0), 0);
		auto* CF = VMul(M, F, 0, VVec(M, TEXT("FieldColor"), FLinearColor(0.27f, 0.21f, 0.12f), 0, 0), 0);
		auto* C1 = VLerp(M, CG, 0, 0.f, CY, 0, 0.f, VC, 1);
		auto* C2 = VLerp(M, C1, 0, 0.f, CD, 0, 0.f, VC, 2);
		auto* C3 = VLerp(M, C2, 0, 0.f, CF, 0, 0.f, VC, 4);
		auto* Macro = VLerp(M, nullptr, 0, 0.74f, nullptr, 0, 1.22f, Gm, 1);
		auto* C4 = VMul(M, C3, 0, Macro, 0);
		auto* C5 = VMul(M, C4, 0, VC, 3);
		VOut(M, C5, 0, MP_BaseColor);
		auto* Rough = VLerp(M, nullptr, 0, 0.95f, nullptr, 0, 0.85f, VC, 2);
		VOut(M, Rough, 0, MP_Roughness);
		VOut(M, N, 0, MP_Normal);
		VFinish(M);
	}

	void MakeFoliage(UTexture2D* Leaves)
	{
		if (VExists(VFoliageName)) return;
		UMaterial* M = VNewMaterial(VFoliageName);
		M->BlendMode = BLEND_Masked;
		M->OpacityMaskClipValue = 0.42f;
		M->TwoSided = true;
		M->SetShadingModel(MSM_TwoSidedFoliage);
		M->bUsedWithInstancedStaticMeshes = true;
		auto* TC = VNode<UMaterialExpressionTextureCoordinate>(M, 0, 0);
		auto* T = VTexP(M, TEXT("LeafTex"), Leaves, false, 0, 0); T->Coordinates.Connect(0, TC);
		auto* Pir = VNode<UMaterialExpressionPerInstanceRandom>(M, 0, 0);
		auto* Tint = VLerp(M, VVec(M, TEXT("Color"), FLinearColor(0.32f, 0.42f, 0.16f), 0, 0), 0, 0.f, VVec(M, TEXT("Color2"), FLinearColor(0.42f, 0.48f, 0.18f), 0, 0), 0, 0.f, Pir, 0);
		auto* Base = VMul(M, T, 0, Tint, 0);
		VOut(M, Base, 0, MP_BaseColor);
		VOut(M, T, 4, MP_OpacityMask);
		auto* Sss = VMul(M, Base, 0, VVec(M, TEXT("Translucency"), FLinearColor(0.9f, 1.1f, 0.4f), 0, 0), 0);
		VOut(M, Sss, 0, MP_SubsurfaceColor);
		VOut(M, VScalar(M, TEXT("Roughness"), 0.72f, 0, 0), 0, MP_Roughness);
		// wind: two sines of time, phased by world position and per instance, scaled by Sway (cm)
		auto* Wp = VNode<UMaterialExpressionWorldPosition>(M, 0, 0);
		auto* K = VNode<UMaterialExpressionConstant3Vector>(M, 0, 0); K->Constant = FLinearColor(0.0021f, 0.0017f, 0.0009f);
		auto* Dot = VNode<UMaterialExpressionDotProduct>(M, 0, 0); Dot->A.Connect(0, Wp); Dot->B.Connect(0, K);
		auto* Tm = VNode<UMaterialExpressionTime>(M, 0, 0);
		auto* Tsp = VMul(M, Tm, 0, VScalar(M, TEXT("SwaySpeed"), 0.45f, 0, 0), 0);
		auto* Ph = VAdd(M, VAdd(M, Tsp, 0, Dot, 0), 0, Pir, 0);
		auto* S1 = VNode<UMaterialExpressionSine>(M, 0, 0); S1->Period = 1.f; S1->Input.Connect(0, Ph);
		auto* Ph2 = VMulC(M, Ph, 0, 2.37f);
		auto* S2 = VNode<UMaterialExpressionSine>(M, 0, 0); S2->Period = 1.f; S2->Input.Connect(0, Ph2);
		auto* S3 = VMul(M, S1, 0, S2, 0);
		auto* A2 = VNode<UMaterialExpressionAppendVector>(M, 0, 0); A2->A.Connect(0, VAdd(M, S1, 0, VMulC(M, S2, 0, 0.35f), 0)); A2->B.Connect(0, VMulC(M, S2, 0, 0.8f));
		auto* A3 = VNode<UMaterialExpressionAppendVector>(M, 0, 0); A3->A.Connect(0, A2); A3->B.Connect(0, VMulC(M, S3, 0, 0.4f));
		auto* Wpo = VMul(M, A3, 0, VScalar(M, TEXT("Sway"), 4.f, 0, 0), 0);
		VOut(M, Wpo, 0, MP_WorldPositionOffset);
		VFinish(M);
	}

	// ---- winter: wind-rippled snow and frost-split granite ----
	/** fine snow seen from above: wind ripples (sastrugi) and soft hummocks; luminance with a cold tint */
	FVPaint PaintSnow(TArray<float>& Ht)
	{
		const int32 S = 512;
		FVPaint P(S, S, VGrey(0.92f));
		Ht.Init(0.f, S * S);
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float U = (x + 0.5f) / S, V = (y + 0.5f) / S;
				const float Hum = VFbm(U, V, 3, 4, 901);
				const float Warp = VFbm(U, V, 4, 3, 903);
				const float Rip = FMath::Sin(2.f * PI * (11.f * V + 1.4f * Warp + 0.3f * U)) * VSmooth(0.35f, 0.7f, VFbm(U, V, 2, 2, 905));
				const float Fine = VFbm(U, V, 32, 2, 907) - 0.5f;
				const float H = Hum * 0.7f + Rip * 0.09f + Fine * 0.05f;
				Ht[y * S + x] = H;
				const float K = 0.86f + 0.12f * Hum + 0.04f * Rip + Fine * 0.05f;
				P.At(x, y) = FLinearColor(K * 0.965f, K * 0.985f, K, 1.f);
			}
		// a few glints: ice crystals catching the light
		for (int32 i = 0; i < 900; ++i)
		{
			const int32 X = int32(VRand(i, 1, 909) * S), Y = int32(VRand(i, 2, 909) * S);
			P.Over(X, Y, FLinearColor(1.f, 1.f, 1.f), 0.6f);
		}
		return P;
	}
	/** granite: grains, lichen-dark patches, frost cracks, faint bedding bands */
	FVPaint PaintRock(TArray<float>& Ht)
	{
		const int32 S = 512;
		FVPaint P(S, S, VGrey(0.6f));
		Ht.Init(0.f, S * S);
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float U = (x + 0.5f) / S, V = (y + 0.5f) / S;
				const float Big = VFbm(U, V, 4, 4, 921), Mid = VFbm(U, V, 16, 3, 923), Grain = VRand(x, y, 925);
				const float Band = 0.5f + 0.5f * FMath::Sin(2.f * PI * (5.f * V + 0.8f * Big));
				float K = 0.48f + 0.3f * Big + 0.12f * Mid + (Grain - 0.5f) * 0.16f + Band * 0.05f;
				if (Grain > 0.985f) K += 0.25f; // feldspar flecks
				if (Grain < 0.012f) K -= 0.2f;  // mica
				const float Lichen = VSmooth(0.62f, 0.78f, VFbm(U, V, 6, 3, 927));
				P.At(x, y) = FLinearColor(K * (1.f - Lichen * 0.12f), K * (1.f - Lichen * 0.05f), K * (0.98f - Lichen * 0.1f), 1.f);
				Ht[y * S + x] = Big * 0.9f + Mid * 0.35f + Band * 0.08f;
			}
		for (int32 i = 0; i < 46; ++i)
		{
			float X = VRand(i, 1, 931) * S, Y = VRand(i, 2, 931) * S, A = VRand(i, 3, 931) * 2.f * PI;
			for (int32 k = 0; k < 7; ++k)
			{
				const float L = 10.f + 26.f * VRand(i, 10 + k, 931);
				const float X1 = X + FMath::Cos(A) * L, Y1 = Y + FMath::Sin(A) * L;
				P.Line(X, Y, X1, Y1, 2.4f, 0.8f, VGrey(0.16f), VGrey(0.22f), 0.85f);
				for (float t = 0.f; t <= 1.f; t += 0.02f)
				{
					const int32 Px = int32(FMath::Lerp(X, X1, t)), Py = int32(FMath::Lerp(Y, Y1, t));
					Ht[(((Py % S) + S) % S) * S + (((Px % S) + S) % S)] -= 0.25f;
				}
				X = X1; Y = Y1; A += (VRand(i, 20 + k, 931) - 0.5f) * 1.3f;
			}
		}
		P.Grain(0.1f, 64, 933);
		return P;
	}
	void MakeWinterTerrain(UTexture2D* Snow, UTexture2D* SnowN, UTexture2D* Rock, UTexture2D* RockN, UTexture2D* Track)
	{
		const TCHAR* Name = TEXT("M_RD_WTerrain");
		if (VExists(Name)) return;
		UMaterial* M = VNewMaterial(Name);
		auto* TC = VNode<UMaterialExpressionTextureCoordinate>(M, 0, 0); // UV0 in metres
		auto* VC = VNode<UMaterialExpressionVertexColor>(M, 0, 0);
		auto* UvS = VMul(M, TC, 0, VScalar(M, TEXT("SnowTiling"), 0.21f, 0, 0), 0);
		auto* UvM = VMul(M, TC, 0, VScalar(M, TEXT("MacroTiling"), 0.016f, 0, 0), 0);
		auto* UvR = VMul(M, TC, 0, VScalar(M, TEXT("RockTiling"), 0.33f, 0, 0), 0);
		auto* UvT = VMul(M, TC, 0, VScalar(M, TEXT("TrackTiling"), 0.45f, 0, 0), 0);
		auto* Sn = VTexP(M, TEXT("SnowTex"), Snow, false, 0, 0); Sn->Coordinates.Connect(0, UvS);
		auto* SnM = VTexP(M, TEXT("SnowTex"), Snow, false, 0, 0); SnM->Coordinates.Connect(0, UvM);
		auto* Rk = VTexP(M, TEXT("RockTex"), Rock, false, 0, 0); Rk->Coordinates.Connect(0, UvR);
		auto* Tr = VTexP(M, TEXT("TrackTex"), Track, false, 0, 0); Tr->Coordinates.Connect(0, UvT);
		auto* NS = VTexP(M, TEXT("SnowNormal"), SnowN, true, 0, 0); NS->Coordinates.Connect(0, UvS);
		auto* NR = VTexP(M, TEXT("RockNormal"), RockN, true, 0, 0); NR->Coordinates.Connect(0, UvR);
		auto* CSnow = VMul(M, Sn, 0, VVec(M, TEXT("SnowColor"), FLinearColor(0.93f, 0.95f, 1.f), 0, 0), 0);
		auto* CShade = VMul(M, Sn, 0, VVec(M, TEXT("ShadeColor"), FLinearColor(0.7f, 0.79f, 0.93f), 0, 0), 0);
		auto* CRock = VMul(M, Rk, 0, VVec(M, TEXT("RockColor"), FLinearColor(0.2f, 0.2f, 0.21f), 0, 0), 0);
		auto* CTrack = VMul(M, Tr, 0, VVec(M, TEXT("TrackColor"), FLinearColor(0.55f, 0.58f, 0.64f), 0, 0), 0);
		auto* Cover = VScalar(M, TEXT("SnowCover"), 0.f, 0, 0);
		// rock shows where the vertex colour says, less of it as fresh snow builds up, and the snow line follows the rock's own grain
		auto* G15 = VMulC(M, VC, 2, 1.5f);
		auto* Cv = VMulC(M, Cover, 0, 1.15f);
		auto* Sub1 = VNode<UMaterialExpressionSubtract>(M, 0, 0); Sub1->A.Connect(0, G15); Sub1->B.Connect(0, Cv);
		auto* Grain = VMulC(M, Rk, 1, 0.5f);
		auto* Sub2 = VNode<UMaterialExpressionSubtract>(M, 0, 0); Sub2->A.Connect(0, Sub1); Sub2->B.Connect(0, Grain);
		auto* Sat = VNode<UMaterialExpressionSaturate>(M, 0, 0); Sat->Input.Connect(0, VAdd(M, Sub2, 0, VScalar(M, TEXT("RockBias"), 0.15f, 0, 0), 0));
		auto* TrackK = VLerp(M, nullptr, 0, 1.f, nullptr, 0, 0.15f, Cover, 0);
		auto* TrackA = VMul(M, VC, 4, TrackK, 0);
		auto* C1 = VLerp(M, CSnow, 0, 0.f, CShade, 0, 0.f, VC, 1);
		auto* C2 = VLerp(M, C1, 0, 0.f, CTrack, 0, 0.f, TrackA, 0);
		auto* C3 = VLerp(M, C2, 0, 0.f, CRock, 0, 0.f, Sat, 0);
		auto* Macro = VLerp(M, nullptr, 0, 0.86f, nullptr, 0, 1.1f, SnM, 1);
		auto* C4 = VMul(M, VMul(M, C3, 0, Macro, 0), 0, VC, 3);
		VOut(M, C4, 0, MP_BaseColor);
		auto* R1 = VLerp(M, nullptr, 0, 0.56f, nullptr, 0, 0.8f, TrackA, 0);
		auto* R2 = VLerp(M, R1, 0, 0.f, nullptr, 0, 0.9f, Sat, 0);
		VOut(M, R2, 0, MP_Roughness);
		auto* Nn = VLerp(M, NS, 0, 0.f, NR, 0, 0.f, Sat, 0);
		VOut(M, Nn, 0, MP_Normal);
		VFinish(M);
	}

	bool bVRunning = false;
}

void FRobotVillageArt::EnsureGenerated()
{
	if (bVRunning || IsRunningCommandlet()) return;
	if (VExists(VTerrainName) && VExists(VFoliageName) && VExists(TEXT("T_VNeedles"))) return;
	TGuardValue<bool> Guard(bVRunning, true);
	UE_LOG(LogTemp, Display, TEXT("Robot Duel: generating village ground, foliage and house art (first run only)"));
	UTexture2D* Leaves = VTexture(TEXT("T_VLeaves"), PaintLeaves(), true);
	VTexture(TEXT("T_VBlades"), PaintBlades(), true);
	UTexture2D* Ground = VTexture(TEXT("T_VGround"), PaintGround(), false);
	TArray<float> DirtH;
	UTexture2D* Dirt = VExists(TEXT("T_VDirt")) ? VLoadTex(TEXT("T_VDirt")) : VTexture(TEXT("T_VDirt"), PaintDirt(&DirtH), false);
	UTexture2D* Normal = nullptr;
	if (VExists(TEXT("T_VGroundN"))) Normal = VLoadTex(TEXT("T_VGroundN"));
	else
	{
		if (!DirtH.Num()) PaintDirt(&DirtH);
		Normal = VTexture(TEXT("T_VGroundN"), VNormals(DirtH, 512, 512, 2.2f), 512, 512, false, true);
	}
	UTexture2D* Rows = VTexture(TEXT("T_VRows"), PaintRows(), false);
	VTexture(TEXT("T_VBark"), PaintBark(false), false);
	VTexture(TEXT("T_VBirch"), PaintBark(true), false);
	VTexture(TEXT("T_VLogs"), PaintLogs(), false);
	VTexture(TEXT("T_VBrick"), PaintBrick(), false);
	VTexture(TEXT("T_VSiding"), PaintSiding(), false);
	VTexture(TEXT("T_VSlate"), PaintSlate(), false);
	VTexture(TEXT("T_VPlaster"), PaintPlaster(), false);
	VTexture(TEXT("T_VAsphalt"), PaintAsphalt(), false);
	VTexture(TEXT("T_VBoards"), PaintBoards(), false);
	VTexture(TEXT("T_VNeedles"), PaintNeedles(), false);
	MakeTerrain(Ground, Dirt, Rows, Normal);
	MakeFoliage(Leaves);
}

void FRobotVillageArt::EnsureWinterGenerated()
{
	if (bVRunning || IsRunningCommandlet()) return;
	if (VExists(TEXT("M_RD_WTerrain"))) return;
	TGuardValue<bool> Guard(bVRunning, true);
	UE_LOG(LogTemp, Display, TEXT("Robot Duel: generating the winter snow and rock art (first run only)"));
	TArray<float> SnowH, RockH;
	UTexture2D* Snow = VExists(TEXT("T_WSnow")) ? VLoadTex(TEXT("T_WSnow")) : nullptr;
	if (!Snow || !VExists(TEXT("T_WSnowN"))) { FVPaint P = PaintSnow(SnowH); if (!Snow) Snow = VTexture(TEXT("T_WSnow"), P, false); }
	UTexture2D* SnowN = VExists(TEXT("T_WSnowN")) ? VLoadTex(TEXT("T_WSnowN")) : VTexture(TEXT("T_WSnowN"), VNormals(SnowH, 512, 512, 1.6f), 512, 512, false, true);
	UTexture2D* Rock = VExists(TEXT("T_WRock")) ? VLoadTex(TEXT("T_WRock")) : nullptr;
	if (!Rock || !VExists(TEXT("T_WRockN"))) { FVPaint P = PaintRock(RockH); if (!Rock) Rock = VTexture(TEXT("T_WRock"), P, false); }
	UTexture2D* RockN = VExists(TEXT("T_WRockN")) ? VLoadTex(TEXT("T_WRockN")) : VTexture(TEXT("T_WRockN"), VNormals(RockH, 512, 512, 3.f), 512, 512, false, true);
	UTexture2D* Track = VExists(TEXT("T_VRows")) ? VLoadTex(TEXT("T_VRows")) : VTexture(TEXT("T_VRows"), PaintRows(), false);
	MakeWinterTerrain(Snow, SnowN, Rock, RockN, Track);
}

static FAutoConsoleCommand GRobotWinterArtCmd(
	TEXT("rd.GenerateWinterArt"),
	TEXT("Robot Duel: build the winter snow / rock textures and the M_RD_WTerrain material if they are missing."),
	FConsoleCommandDelegate::CreateStatic(&FRobotVillageArt::EnsureWinterGenerated));

static FAutoConsoleCommand GRobotVillageArtCmd(
	TEXT("rd.GenerateVillageArt"),
	TEXT("Robot Duel: build the village ground, foliage and house textures and materials if they are missing."),
	FConsoleCommandDelegate::CreateStatic(&FRobotVillageArt::EnsureGenerated));

#endif // WITH_EDITOR
