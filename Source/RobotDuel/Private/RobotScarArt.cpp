// Generated art for blast and impact scars (see ARobotScars): a deferred decal material and its textures.
//
//   M_RD_Scar        deferred decal (translucent). Params: Color, Opacity, Roughness, BaseTex (rgb = shade, a = coverage),
//                    NormalTex (tangent-space bumps of the pit and rim). The decal's own lifetime fade multiplies the opacity.
//   T_ScarCrater     a pit with a raised, broken lip and lumps thrown out round it (shade + coverage)
//   T_ScarCraterN    its normal map, from the same height field, so the sun lights the bowl and the rim
//   T_ScarBurn       soot: a dense core with ragged rays running out of it
//   T_ScarStreak     a long soot smear, for rounds that skim the surface
//   T_ScarFlatN      flat normal, for the soot layers
//   T_ScarLichtenberg the branching burn figure a lightning strike leaves (Storm coil, Tempest coil)
//   M_RD_Melt        deferred decal for laser melt scars. Params: Color, Opacity, Metallic, Roughness, Glow, GlowColor,
//                    BaseTex, NormalTex, GlowTex. Emissive = GlowColor * Glow * GlowTex, so the scar cools by lowering Glow.
//   T_MeltScar       bare rippled metal in the middle, a raised beaded rim, a ring of heat tint (straw, purple, blue)
//   T_MeltScarN      its normal map
//   T_MeltGlow       where it glows while hot (the pool brightest)
//
// Built in the editor on first run next to the other generated art (FRobotArt::Folder()).
#include "RobotArt.h"
#include "Materials/MaterialInterface.h"
#include "Misc/PackageName.h"
#include "UObject/UObjectGlobals.h"

namespace
{
	const TCHAR* ScarMaterialName = TEXT("M_RD_Scar");
	const TCHAR* MeltMaterialName = TEXT("M_RD_Melt");
	FString ScarPath(const FString& Name) { return FRobotArt::Folder() / Name; }
}

UMaterialInterface* FRobotArt::ScarMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> Cached;
	static double LastTry = -10.0;
	const double Now = FPlatformTime::Seconds();
	if (!Cached.IsValid() && Now - LastTry > 3.0)
	{
		LastTry = Now;
		Cached = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, *(ScarPath(ScarMaterialName) + TEXT(".") + ScarMaterialName), nullptr, LOAD_NoWarn | LOAD_Quiet));
	}
	return Cached.Get();
}

UMaterialInterface* FRobotArt::MeltMaterial()
{
	static TWeakObjectPtr<UMaterialInterface> Cached;
	static double LastTry = -10.0;
	const double Now = FPlatformTime::Seconds();
	if (!Cached.IsValid() && Now - LastTry > 3.0)
	{
		LastTry = Now;
		Cached = Cast<UMaterialInterface>(StaticLoadObject(UMaterialInterface::StaticClass(), nullptr, *(ScarPath(MeltMaterialName) + TEXT(".") + MeltMaterialName), nullptr, LOAD_NoWarn | LOAD_Quiet));
	}
	return Cached.Get();
}

#if WITH_EDITOR
#include "AssetRegistry/AssetRegistryModule.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionDecalLifetimeOpacity.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace
{
	// ---- noise (same recipe as the arena art, own copy so this file stands alone) ----
	uint32 SHash(int32 X, int32 Y, int32 Seed)
	{
		uint32 H = uint32(X) * 374761393u + uint32(Y) * 668265263u + uint32(Seed) * 1442695041u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return H ^ (H >> 16);
	}
	float SRand(int32 X, int32 Y, int32 Seed) { return (SHash(X, Y, Seed) & 0xffffff) / float(0xffffff); }
	float SNoise(float U, float V, int32 Period, int32 Seed)
	{
		const float X = U * Period, Y = V * Period;
		const int32 X0 = FMath::FloorToInt(X), Y0 = FMath::FloorToInt(Y);
		const float Fx = X - X0, Fy = Y - Y0;
		const float Sx = Fx * Fx * (3.f - 2.f * Fx), Sy = Fy * Fy * (3.f - 2.f * Fy);
		auto L = [&](int32 I, int32 J) { return SRand(((I % Period) + Period) % Period, ((J % Period) + Period) % Period, Seed); };
		return FMath::Lerp(FMath::Lerp(L(X0, Y0), L(X0 + 1, Y0), Sx), FMath::Lerp(L(X0, Y0 + 1), L(X0 + 1, Y0 + 1), Sx), Sy);
	}
	float SFbm(float U, float V, int32 Period, int32 Octaves, int32 Seed)
	{
		float Sum = 0.f, Amp = 0.5f, Norm = 0.f;
		for (int32 o = 0; o < Octaves; ++o) { Sum += SNoise(U, V, Period << o, Seed + o * 31) * Amp; Norm += Amp; Amp *= 0.5f; }
		return Sum / Norm;
	}
	/** Noise round a circle: angle A (radians) -> 0..1, seamless at 2 pi. */
	float SRingNoise(float A, int32 Period, int32 Seed)
	{
		const float U = A / (2.f * PI);
		return SFbm(U - FMath::FloorToFloat(U), 0.37f, Period, 3, Seed);
	}
	float SSmooth(float E0, float E1, float X) { const float T = FMath::Clamp((X - E0) / (E1 - E0), 0.f, 1.f); return T * T * (3.f - 2.f * T); }

	void SaveScar(UObject* Asset)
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

	UTexture2D* ScarTexture(const FString& Name, int32 W, int32 H, const TArray<FColor>& Px, bool bNormal)
	{
		if (FPackageName::DoesPackageExist(ScarPath(Name)))
			return Cast<UTexture2D>(StaticLoadObject(UTexture2D::StaticClass(), nullptr, *(ScarPath(Name) + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet));
		UPackage* Pkg = CreatePackage(*ScarPath(Name));
		Pkg->FullyLoad();
		UTexture2D* T = NewObject<UTexture2D>(Pkg, *Name, RF_Public | RF_Standalone | RF_Transactional);
		T->Source.Init(W, H, 1, 1, TSF_BGRA8, reinterpret_cast<const uint8*>(Px.GetData()));
		T->SRGB = !bNormal;
		T->CompressionSettings = bNormal ? TC_Normalmap : TC_Default;
		T->CompressionNoAlpha = bNormal;
		T->LODGroup = TEXTUREGROUP_World;
		T->AddressX = T->AddressY = TA_Clamp;
		T->PostEditChange();
		SaveScar(T);
		return T;
	}
	FColor C8(float R, float G, float B, float A)
	{
		auto Q = [](float V) { return uint8(FMath::Clamp(V, 0.f, 1.f) * 255.f + 0.5f); };
		return FColor(Q(R), Q(G), Q(B), Q(A));
	}

	/** Crater height (-1 deep pit .. lip ~ +0.4) and coverage at a point; X, Y in -1..1. */
	void CraterAt(float X, float Y, float& Height, float& Cover, float& Shade)
	{
		const float R0 = FMath::Sqrt(X * X + Y * Y), A = FMath::Atan2(Y, X);
		const float U = X * 0.5f + 0.5f, V = Y * 0.5f + 0.5f;
		// the outline wobbles, so no two directions look the same
		const float Wob = (SRingNoise(A, 7, 3) - 0.5f) * 0.22f + (SFbm(U, V, 8, 3, 5) - 0.5f) * 0.12f;
		const float R = R0 * (1.f + Wob);
		const float Pit = R < 0.5f ? -(1.f - FMath::Square(R / 0.5f)) : 0.f;
		const float Lip = 0.42f * FMath::Exp(-FMath::Square((R - 0.54f) / 0.09f)) * (0.7f + 0.6f * SRingNoise(A, 11, 9));
		// lumps of thrown-out earth, thinning outward, plus rubble grain
		const float Lumps = FMath::Max(0.f, SFbm(U, V, 10, 3, 13) - 0.52f) * 1.4f * (1.f - SSmooth(0.55f, 0.95f, R));
		const float Grit = (SRand(int32(U * 512), int32(V * 512), 17) - 0.5f) * 0.05f;
		Height = Pit + Lip + Lumps * (R > 0.5f ? 1.f : 0.3f) + Grit + (SFbm(U, V, 24, 2, 19) - 0.5f) * 0.12f;
		// coverage: solid over the pit and the lip, ragged and spotty further out
		const float Edge = 1.f - SSmooth(0.62f, 0.98f, R + (SFbm(U, V, 12, 3, 23) - 0.5f) * 0.3f);
		const float Specks = R > 0.6f && SRand(int32(U * 128), int32(V * 128), 29) > 0.93f ? 0.8f * (1.f - SSmooth(0.8f, 1.f, R0)) : 0.f;
		Cover = FMath::Clamp(FMath::Max(Edge, Specks), 0.f, 1.f);
		// shade: the bottom of the pit is darkest and charred, the lip is torn earth, lit by the normal map
		Shade = FMath::Lerp(0.42f, 0.1f, SSmooth(0.5f, 0.05f, R)) * (0.85f + 0.3f * SFbm(U, V, 16, 3, 31));
		if (R > 0.62f) Shade *= 0.8f;
	}

	void MakeCrater()
	{
		if (FPackageName::DoesPackageExist(ScarPath(TEXT("T_ScarCraterN")))) return;
		const int32 S = 512;
		TArray<float> Hf; Hf.SetNumZeroed(S * S);
		TArray<FColor> Col; Col.SetNumUninitialized(S * S);
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				float H, Cv, Sh;
				CraterAt((x + 0.5f) / S * 2.f - 1.f, (y + 0.5f) / S * 2.f - 1.f, H, Cv, Sh);
				Hf[y * S + x] = H;
				Col[y * S + x] = C8(Sh * 1.05f, Sh * 0.95f, Sh * 0.85f, Cv);
			}
		TArray<FColor> Nrm; Nrm.SetNumUninitialized(S * S);
		const float K = 60.f; // bump strength: the pit wall comes out at roughly a 30 degree slope
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				auto Hs = [&](int32 I, int32 J) { return Hf[FMath::Clamp(J, 0, S - 1) * S + FMath::Clamp(I, 0, S - 1)]; };
				const float Dx = (Hs(x + 1, y) - Hs(x - 1, y)) * 0.5f, Dy = (Hs(x, y + 1) - Hs(x, y - 1)) * 0.5f;
				FVector N(-Dx * K, Dy * K, 1.f); // texture rows run down, the normal's green points up
				N.Normalize();
				Nrm[y * S + x] = C8(N.X * 0.5f + 0.5f, N.Y * 0.5f + 0.5f, N.Z * 0.5f + 0.5f, 1.f);
			}
		ScarTexture(TEXT("T_ScarCrater"), S, S, Col, false);
		ScarTexture(TEXT("T_ScarCraterN"), S, S, Nrm, true);
	}

	/** Broken entry lip and a shallower forward scoop; never a uniformly stretched bowl. */
	void MakeBlastCraters()
	{
		constexpr int32 S=256;
		for(int32 Level=0;Level<3;++Level)for(int32 Variant=0;Variant<4;++Variant)
		{
			const FString Name=FString::Printf(TEXT("T_ScarBlast_%d_%d"),Level,Variant);
			if(FPackageName::DoesPackageExist(ScarPath(Name+TEXT("N"))))continue;
			const float Oblique=Level==0?0.f:Level==1?.45f:.85f;const int32 Seed=173+Variant*101;
			TArray<float> Heights;Heights.SetNumZeroed(S*S);TArray<FColor> Colors,Normals;Colors.SetNumUninitialized(S*S);Normals.SetNumUninitialized(S*S);
			for(int32 Y=0;Y<S;++Y)for(int32 X=0;X<S;++X)
			{
				const float U=(X+.5f)/S,V=(Y+.5f)/S,Along=U*2.f-1.f+.22f*Oblique,Across=V*2.f-1.f;
				const float Angle=FMath::Atan2(Across,Along),Forward=SSmooth(0.f,.65f,Along);
				const float Length=.43f*(Along<0.f?1.f-.45f*Oblique:1.f+Oblique);
				const float Width=.40f*(1.f+.22f*Oblique*Forward);
				const float Wobble=(SRingNoise(Angle,7,Seed)-.5f)*.32f+(SFbm(U,V,9,3,Seed+3)-.5f)*.16f;
				const float R=FMath::Sqrt(FMath::Square(Along/Length)+FMath::Square(Across/Width))*(1.f+Wobble);
				const float Grain=SFbm(U,V,22,3,Seed+11),Patch=SRingNoise(Angle,11,Seed+17);
				const float Pit=-FMath::Pow(FMath::Max(0.f,1.f-R*R),.72f)*(1.f-.58f*Oblique*Forward);
				// Interrupted earth plates, with gaps between them instead of a bright doughnut rim.
				const float Lip=.24f*FMath::Exp(-FMath::Square((R-1.02f)/.105f))*SSmooth(.31f,.69f,Patch)*(.45f+Grain);
				const float Edge=1.f-SSmooth(.98f,1.48f,R+(Grain-.5f)*.28f);
				const float FanWidth=.12f+.5f*FMath::Max(0.f,Along);
				const float Fan=Oblique*SSmooth(.15f,.55f,Along)*(1.f-SSmooth(.60f,.98f,Along))*
					(1.f-SSmooth(FanWidth*.5f,FanWidth,FMath::Abs(Across)))*SSmooth(.48f,.72f,SFbm(U,V,17,3,Seed+23));
				const float Coverage=FMath::Clamp(FMath::Max(Edge*(R>.92f?.35f+.65f*Grain:1.f),Fan*.72f),0.f,1.f);
				const float Height=Pit+Lip+(Grain-.5f)*.09f*Edge;
				const float Shade=FMath::Lerp(.075f,.24f,SSmooth(.48f,1.2f,R))*(.72f+.5f*Grain)+Lip*.25f;
				Heights[Y*S+X]=Height;Colors[Y*S+X]=C8(Shade*1.08f,Shade*.92f,Shade*.74f,Coverage);
			}
			for(int32 Y=0;Y<S;++Y)for(int32 X=0;X<S;++X)
			{
				auto H=[&](int32 A,int32 B){return Heights[FMath::Clamp(B,0,S-1)*S+FMath::Clamp(A,0,S-1)];};
				FVector N(-(H(X+1,Y)-H(X-1,Y))*20.f,(H(X,Y+1)-H(X,Y-1))*20.f,1.f);N.Normalize();
				Normals[Y*S+X]=C8(N.X*.5f+.5f,N.Y*.5f+.5f,N.Z*.5f+.5f,1.f);
			}
			ScarTexture(Name,S,S,Colors,false);ScarTexture(Name+TEXT("N"),S,S,Normals,true);
		}
	}

	void MakeBurn()
	{
		const int32 S = 512;
		TArray<FColor> Col; Col.SetNumUninitialized(S * S);
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float X = (x + 0.5f) / S * 2.f - 1.f, Y = (y + 0.5f) / S * 2.f - 1.f, U = (x + 0.5f) / S, V = (y + 0.5f) / S;
				const float R = FMath::Sqrt(X * X + Y * Y), A = FMath::Atan2(Y, X);
				// soot core with a lumpy edge
				const float Core = 1.f - SSmooth(0.2f, 0.62f, R + (SFbm(U, V, 6, 4, 41) - 0.5f) * 0.45f);
				// rays: thin dark streaks thrown out by the blast, of uneven length
				const float Ray = FMath::Pow(SRingNoise(A, 23, 43), 3.f) * 2.2f;
				const float RayLen = 0.45f + 0.55f * SRingNoise(A, 9, 47);
				const float Rays = FMath::Clamp(Ray, 0.f, 1.f) * (1.f - SSmooth(RayLen * 0.6f, RayLen, R)) * SSmooth(0.1f, 0.35f, R);
				// faint outer haze of settled soot
				const float Haze = 0.35f * (1.f - SSmooth(0.4f, 0.98f, R)) * SFbm(U, V, 10, 3, 53);
				const float Cv = FMath::Clamp(FMath::Max3(Core * (0.8f + 0.2f * SFbm(U, V, 30, 2, 59)), Rays * 0.75f, Haze), 0.f, 1.f) * (1.f - SSmooth(0.92f, 1.f, R));
				const float Sh = FMath::Lerp(0.16f, 0.03f, Core); // brown-grey soot at the fringe, black in the middle
				Col[y * S + x] = C8(Sh * 1.15f, Sh * 1.f, Sh * 0.85f, Cv);
			}
		ScarTexture(TEXT("T_ScarBurn"), S, S, Col, false);
	}

	void MakeStreak()
	{
		const int32 W = 512, H = 128;
		TArray<FColor> Col; Col.SetNumUninitialized(W * H);
		for (int32 y = 0; y < H; ++y)
			for (int32 x = 0; x < W; ++x)
			{
				const float U = (x + 0.5f) / W, V = (y + 0.5f) / H, X = U * 2.f - 1.f, Y = V * 2.f - 1.f;
				const float Taper = 1.f - SSmooth(0.55f, 1.f, FMath::Abs(X));
				const float Width = 0.35f + 0.5f * Taper;
				const float Band = 1.f - SSmooth(Width * 0.4f, Width, FMath::Abs(Y + (SFbm(U, 0.5f, 6, 3, 61) - 0.5f) * 0.4f));
				const float Lines = 0.7f + 0.3f * SFbm(U * 0.25f, V, 4, 3, 67);
				const float Cv = FMath::Clamp(Band * Taper * Lines * (0.75f + 0.25f * SFbm(U, V, 20, 2, 71)), 0.f, 1.f);
				const float Sh = 0.05f + 0.08f * (1.f - Band);
				Col[y * W + x] = C8(Sh * 1.1f, Sh, Sh * 0.9f, Cv);
			}
		ScarTexture(TEXT("T_ScarStreak"), W, H, Col, false);
	}

	/** Lightning's burn figure: a charred spot in the middle and branching, tapering channels running out of it. */
	void MakeLichtenberg()
	{
		if (FPackageName::DoesPackageExist(ScarPath(TEXT("T_ScarLichtenberg")))) return;
		const int32 S = 512;
		TArray<float> Burn; Burn.SetNumZeroed(S * S);
		FRandomStream Rs(9137);
		auto Dab = [&](float X, float Y, float Rad, float K)
		{
			const int32 R0 = FMath::CeilToInt(Rad + 1.f);
			for (int32 j = -R0; j <= R0; ++j)
				for (int32 i = -R0; i <= R0; ++i)
				{
					const int32 Px = FMath::RoundToInt(X) + i, Py = FMath::RoundToInt(Y) + j;
					if (Px < 0 || Py < 0 || Px >= S || Py >= S) continue;
					const float D = FMath::Sqrt(float(i * i + j * j));
					const float V = K * (1.f - SSmooth(Rad * 0.4f, Rad + 0.8f, D));
					float& B = Burn[Py * S + Px];
					B = FMath::Max(B, V);
				}
		};
		// a branch walks outward with a wandering heading, thinning; now and then it forks
		TFunction<void(float, float, float, float, float, int32)> Branch = [&](float X, float Y, float A, float Len, float Wd, int32 Depth)
		{
			const float Step = 1.5f;
			for (float T = 0.f; T < Len && Wd > 0.35f; T += Step)
			{
				A += Rs.FRandRange(-0.35f, 0.35f);
				X += FMath::Cos(A) * Step; Y += FMath::Sin(A) * Step;
				const float Rr = FMath::Sqrt(FMath::Square(X - S * 0.5f) + FMath::Square(Y - S * 0.5f)) / (S * 0.5f);
				if (Rr > 0.96f) return;
				Dab(X, Y, Wd, 0.55f + 0.45f * (1.f - Rr));
				Wd *= 0.994f;
				if (Depth < 5 && Rs.FRand() < 0.022f) Branch(X, Y, A + Rs.FRandRange(0.4f, 0.9f) * (Rs.FRand() < 0.5f ? -1.f : 1.f), (Len - T) * Rs.FRandRange(0.4f, 0.8f), Wd * 0.7f, Depth + 1);
			}
		};
		const int32 Arms = 9;
		for (int32 k = 0; k < Arms; ++k)
			Branch(S * 0.5f, S * 0.5f, k * 2.f * PI / Arms + Rs.FRandRange(-0.3f, 0.3f), S * Rs.FRandRange(0.3f, 0.47f), Rs.FRandRange(3.f, 5.f), 0);
		TArray<FColor> Col; Col.SetNumUninitialized(S * S);
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float X = (x + 0.5f) / S * 2.f - 1.f, Y = (y + 0.5f) / S * 2.f - 1.f, U = (x + 0.5f) / S, V = (y + 0.5f) / S;
				const float Rr = FMath::Sqrt(X * X + Y * Y);
				const float Core = 1.f - SSmooth(0.04f, 0.16f, Rr + (SFbm(U, V, 8, 3, 83) - 0.5f) * 0.08f);
				const float Halo = 0.25f * (1.f - SSmooth(0.05f, 0.45f, Rr)) * SFbm(U, V, 12, 3, 89);
				const float B = Burn[y * S + x];
				const float Cv = FMath::Clamp(FMath::Max3(B, Core, Halo), 0.f, 1.f) * (1.f - SSmooth(0.94f, 1.f, Rr));
				// channels are black soot with a brown fringe; the strike point is glassy, a little lighter grey
				const float Sh = FMath::Lerp(FMath::Lerp(0.14f, 0.03f, B), 0.2f, Core * 0.6f);
				Col[y * S + x] = C8(Sh * 1.1f, Sh, Sh * 0.95f, Cv);
			}
		ScarTexture(TEXT("T_ScarLichtenberg"), S, S, Col, false);
	}

	template <class T> T* ScarNode(UMaterial* M, int32 X, int32 Y)
	{
		// built directly (not through the editor library), so it also works in a standalone -game first run
		auto* Node = NewObject<T>(M, NAME_None, RF_Transactional);
		Node->Material = M;
		Node->UpdateMaterialExpressionGuid(true, false);
		Node->MaterialExpressionEditorX = X;
		Node->MaterialExpressionEditorY = Y;
		M->GetExpressionCollection().AddExpression(Node);
		return Node;
	}

	void MakeMaterial(UTexture2D* Crater, UTexture2D* FlatN)
	{
		if (FPackageName::DoesPackageExist(ScarPath(ScarMaterialName))) return;
		UPackage* Pkg = CreatePackage(*ScarPath(ScarMaterialName));
		Pkg->FullyLoad();
		UMaterial* M = NewObject<UMaterial>(Pkg, ScarMaterialName, RF_Public | RF_Standalone | RF_Transactional);
		M->MaterialDomain = MD_DeferredDecal;
		M->BlendMode = BLEND_Translucent;
		auto* Col = ScarNode<UMaterialExpressionVectorParameter>(M, -900, -300); Col->ParameterName = TEXT("Color"); Col->DefaultValue = FLinearColor::White;
		auto* Op = ScarNode<UMaterialExpressionScalarParameter>(M, -900, 100); Op->ParameterName = TEXT("Opacity"); Op->DefaultValue = 1.f;
		auto* Rough = ScarNode<UMaterialExpressionScalarParameter>(M, -400, 300); Rough->ParameterName = TEXT("Roughness"); Rough->DefaultValue = 0.95f;
		auto* Base = ScarNode<UMaterialExpressionTextureSampleParameter2D>(M, -900, -100); Base->ParameterName = TEXT("BaseTex"); Base->Texture = Crater; Base->SamplerType = SAMPLERTYPE_Color;
		auto* Nrm = ScarNode<UMaterialExpressionTextureSampleParameter2D>(M, -900, 450); Nrm->ParameterName = TEXT("NormalTex"); Nrm->Texture = FlatN; Nrm->SamplerType = SAMPLERTYPE_Normal;
		auto* Life = ScarNode<UMaterialExpressionDecalLifetimeOpacity>(M, -900, 250);
		auto* Shade = ScarNode<UMaterialExpressionMultiply>(M, -500, -200); Shade->A.Connect(0, Col); Shade->B.Connect(0, Base);
		auto* O1 = ScarNode<UMaterialExpressionMultiply>(M, -500, 50); O1->A.Connect(4, Base); O1->B.Connect(0, Op); // texture output 4 = alpha
		auto* O2 = ScarNode<UMaterialExpressionMultiply>(M, -300, 100); O2->A.Connect(0, O1); O2->B.Connect(0, Life);
		M->GetExpressionInputForProperty(MP_BaseColor)->Connect(0, Shade);
		M->GetExpressionInputForProperty(MP_Opacity)->Connect(0, O2);
		M->GetExpressionInputForProperty(MP_Roughness)->Connect(0, Rough);
		M->GetExpressionInputForProperty(MP_Normal)->Connect(0, Nrm);
		M->PreEditChange(nullptr);
		M->PostEditChange();
		SaveScar(M);
	}

	/**
	 * Melt scar at X, Y in -1..1: Height (pool slightly sunk, rim raised), Glow mask, colour and coverage.
	 * The pool froze in ripples as the melt pulled back; the rim is beaded with blown-out droplets; outside it the
	 * steel shows temper colours by how hot it got: straw and bronze near the rim, purple, then blue, then grey oxide.
	 */
	void MeltAt(float X, float Y, float& Height, float& Glow, FLinearColor& Col, float& Cover)
	{
		const float R0 = FMath::Sqrt(X * X + Y * Y), A = FMath::Atan2(Y, X);
		const float U = X * 0.5f + 0.5f, V = Y * 0.5f + 0.5f;
		const float R = R0 * (1.f + (SRingNoise(A, 9, 101) - 0.5f) * 0.18f + (SFbm(U, V, 10, 3, 103) - 0.5f) * 0.08f);
		// pool: a shallow dish with frozen ripples
		const float Pool = R < 0.46f ? -0.25f * (1.f - FMath::Square(R / 0.46f)) : 0.f;
		const float Ripple = R < 0.48f ? 0.06f * FMath::Sin(R * 70.f + SFbm(U, V, 6, 2, 107) * 6.f) * (0.4f + R) : 0.f;
		// rim: a raised, lumpy bead of re-frozen metal
		const float Rim = 0.75f * FMath::Exp(-FMath::Square((R - 0.52f) / 0.075f)) * (0.6f + 0.8f * SRingNoise(A, 13, 109));
		// droplets frozen on round the rim
		const float Bead = (R > 0.5f && R < 0.85f && SFbm(U, V, 28, 2, 113) > 0.66f) ? 0.35f * (1.f - SSmooth(0.55f, 0.85f, R)) : 0.f;
		Height = Pool + Ripple + Rim + Bead + (SRand(int32(U * 512), int32(V * 512), 127) - 0.5f) * 0.03f;
		Glow = FMath::Clamp(FMath::Exp(-FMath::Square(R / 0.38f)) + 0.3f * FMath::Exp(-FMath::Square((R - 0.52f) / 0.08f)), 0.f, 1.f);
		// colour
		const float Ns = 0.9f + 0.2f * SFbm(U, V, 20, 2, 131);
		FLinearColor Bare(0.78f, 0.76f, 0.72f);         // freshly frozen bare metal
		FLinearColor RimC(0.5f, 0.47f, 0.43f);           // the darker, oxidised bead
		const FLinearColor Straw(0.78f, 0.62f, 0.32f), Bronze(0.6f, 0.38f, 0.22f), Purple(0.42f, 0.24f, 0.42f), Blue(0.22f, 0.3f, 0.55f), Oxide(0.2f, 0.19f, 0.18f);
		const float T = SSmooth(0.55f, 0.98f, R); // 0 at the rim .. 1 at the edge of the heat-affected ring
		FLinearColor Tint = T < 0.25f ? FMath::Lerp(Straw, Bronze, T / 0.25f) : T < 0.5f ? FMath::Lerp(Bronze, Purple, (T - 0.25f) / 0.25f) : T < 0.75f ? FMath::Lerp(Purple, Blue, (T - 0.5f) / 0.25f) : FMath::Lerp(Blue, Oxide, (T - 0.75f) / 0.25f);
		Col = (R < 0.46f ? Bare : R < 0.6f ? FMath::Lerp(Bare, RimC, SSmooth(0.44f, 0.56f, R)) : Tint) * Ns;
		Cover = 1.f - SSmooth(0.82f, 1.f, R + (SFbm(U, V, 12, 3, 137) - 0.5f) * 0.12f);
		if (R > 0.6f) Cover *= 0.85f; // the heat tint lets the paint read through a little
	}

	void MakeMelt()
	{
		if (FPackageName::DoesPackageExist(ScarPath(TEXT("T_MeltGlow")))) return;
		const int32 S = 256;
		TArray<float> Hf; Hf.SetNumZeroed(S * S);
		TArray<FColor> Col, Glw, Nrm;
		Col.SetNumUninitialized(S * S); Glw.SetNumUninitialized(S * S); Nrm.SetNumUninitialized(S * S);
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				float H, G, Cv; FLinearColor C;
				MeltAt((x + 0.5f) / S * 2.f - 1.f, (y + 0.5f) / S * 2.f - 1.f, H, G, C, Cv);
				Hf[y * S + x] = H;
				Col[y * S + x] = C8(C.R, C.G, C.B, Cv);
				Glw[y * S + x] = C8(G, G, G, 1.f);
			}
		const float K = 30.f;
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				auto Hs = [&](int32 I, int32 J) { return Hf[FMath::Clamp(J, 0, S - 1) * S + FMath::Clamp(I, 0, S - 1)]; };
				const float Dx = (Hs(x + 1, y) - Hs(x - 1, y)) * 0.5f, Dy = (Hs(x, y + 1) - Hs(x, y - 1)) * 0.5f;
				FVector N(-Dx * K, Dy * K, 1.f);
				N.Normalize();
				Nrm[y * S + x] = C8(N.X * 0.5f + 0.5f, N.Y * 0.5f + 0.5f, N.Z * 0.5f + 0.5f, 1.f);
			}
		ScarTexture(TEXT("T_MeltScar"), S, S, Col, false);
		ScarTexture(TEXT("T_MeltScarN"), S, S, Nrm, true);
		ScarTexture(TEXT("T_MeltGlow"), S, S, Glw, false);
	}

	void MakeMeltMaterial(UTexture2D* Base, UTexture2D* NormalT, UTexture2D* GlowT)
	{
		if (FPackageName::DoesPackageExist(ScarPath(MeltMaterialName))) return;
		UPackage* Pkg = CreatePackage(*ScarPath(MeltMaterialName));
		Pkg->FullyLoad();
		UMaterial* M = NewObject<UMaterial>(Pkg, MeltMaterialName, RF_Public | RF_Standalone | RF_Transactional);
		M->MaterialDomain = MD_DeferredDecal;
		M->BlendMode = BLEND_Translucent;
		auto* Col = ScarNode<UMaterialExpressionVectorParameter>(M, -900, -400); Col->ParameterName = TEXT("Color"); Col->DefaultValue = FLinearColor::White;
		auto* Op = ScarNode<UMaterialExpressionScalarParameter>(M, -900, 100); Op->ParameterName = TEXT("Opacity"); Op->DefaultValue = 1.f;
		auto* Met = ScarNode<UMaterialExpressionScalarParameter>(M, -400, 200); Met->ParameterName = TEXT("Metallic"); Met->DefaultValue = 1.f;
		auto* Rough = ScarNode<UMaterialExpressionScalarParameter>(M, -400, 300); Rough->ParameterName = TEXT("Roughness"); Rough->DefaultValue = 0.32f;
		auto* Glow = ScarNode<UMaterialExpressionScalarParameter>(M, -900, -600); Glow->ParameterName = TEXT("Glow"); Glow->DefaultValue = 0.f;
		auto* GlowC = ScarNode<UMaterialExpressionVectorParameter>(M, -900, -750); GlowC->ParameterName = TEXT("GlowColor"); GlowC->DefaultValue = FLinearColor(1.f, 0.38f, 0.08f);
		auto* BaseS = ScarNode<UMaterialExpressionTextureSampleParameter2D>(M, -900, -200); BaseS->ParameterName = TEXT("BaseTex"); BaseS->Texture = Base; BaseS->SamplerType = SAMPLERTYPE_Color;
		auto* NrmS = ScarNode<UMaterialExpressionTextureSampleParameter2D>(M, -900, 450); NrmS->ParameterName = TEXT("NormalTex"); NrmS->Texture = NormalT; NrmS->SamplerType = SAMPLERTYPE_Normal;
		auto* GlowS = ScarNode<UMaterialExpressionTextureSampleParameter2D>(M, -1200, -600); GlowS->ParameterName = TEXT("GlowTex"); GlowS->Texture = GlowT; GlowS->SamplerType = SAMPLERTYPE_Color;
		auto* Life = ScarNode<UMaterialExpressionDecalLifetimeOpacity>(M, -900, 250);
		auto* Shade = ScarNode<UMaterialExpressionMultiply>(M, -500, -300); Shade->A.Connect(0, Col); Shade->B.Connect(0, BaseS);
		auto* E1 = ScarNode<UMaterialExpressionMultiply>(M, -600, -650); E1->A.Connect(0, GlowC); E1->B.Connect(0, Glow);
		auto* E2 = ScarNode<UMaterialExpressionMultiply>(M, -400, -650); E2->A.Connect(0, E1); E2->B.Connect(1, GlowS); // output 1 = red
		auto* O1 = ScarNode<UMaterialExpressionMultiply>(M, -500, 50); O1->A.Connect(4, BaseS); O1->B.Connect(0, Op); // output 4 = alpha
		auto* O2 = ScarNode<UMaterialExpressionMultiply>(M, -300, 100); O2->A.Connect(0, O1); O2->B.Connect(0, Life);
		M->GetExpressionInputForProperty(MP_BaseColor)->Connect(0, Shade);
		M->GetExpressionInputForProperty(MP_EmissiveColor)->Connect(0, E2);
		M->GetExpressionInputForProperty(MP_Metallic)->Connect(0, Met);
		M->GetExpressionInputForProperty(MP_Opacity)->Connect(0, O2);
		M->GetExpressionInputForProperty(MP_Roughness)->Connect(0, Rough);
		M->GetExpressionInputForProperty(MP_Normal)->Connect(0, NrmS);
		M->PreEditChange(nullptr);
		M->PostEditChange();
		SaveScar(M);
	}

	UTexture2D* LoadScarTex(const TCHAR* Name)
	{
		return Cast<UTexture2D>(StaticLoadObject(UTexture2D::StaticClass(), nullptr, *(ScarPath(Name) + TEXT(".") + Name), nullptr, LOAD_NoWarn | LOAD_Quiet));
	}
}

void FRobotArt::EnsureScarsGenerated()
{
	if (!FPackageName::DoesPackageExist(ScarPath(TEXT("T_ScarLichtenberg")))) MakeLichtenberg(); // added later: made on its own when the rest exists
	if (FPackageName::DoesPackageExist(ScarPath(ScarMaterialName)) && FPackageName::DoesPackageExist(ScarPath(TEXT("T_ScarStreak"))) && FPackageName::DoesPackageExist(ScarPath(MeltMaterialName)) && FPackageName::DoesPackageExist(ScarPath(TEXT("T_ScarBlast_2_3N")))) return;
	UE_LOG(LogTemp, Display, TEXT("Robot Duel: generating crater and scorch decal art"));
	TArray<FColor> Flat; Flat.Init(FColor(128, 128, 255, 255), 16);
	UTexture2D* FlatN = ScarTexture(TEXT("T_ScarFlatN"), 4, 4, Flat, true);
	MakeCrater();
	MakeBlastCraters();
	MakeBurn();
	MakeStreak();
	UTexture2D* Crater = Cast<UTexture2D>(StaticLoadObject(UTexture2D::StaticClass(), nullptr, *(ScarPath(TEXT("T_ScarCrater")) + TEXT(".T_ScarCrater")), nullptr, LOAD_NoWarn | LOAD_Quiet));
	MakeMaterial(Crater, FlatN);
	MakeMelt();
	MakeMeltMaterial(LoadScarTex(TEXT("T_MeltScar")), LoadScarTex(TEXT("T_MeltScarN")), LoadScarTex(TEXT("T_MeltGlow")));
}
#else
void FRobotArt::EnsureScarsGenerated() {}
#endif
