// Prints in soft ground (ARobotScars::AddPrint): what a foot or a track leaves in soil, sand and snow.
//
// Each print is a height field painted in memory: the pressed floor with the tread standing in it, and the rim of
// ground pushed up round the edge. A foot that slid while it stood leaves the picture of what it swept
// (RobotPrintArt.h), one picture for each rounded slide. From the height field come the two textures the scar decal
// (M_RD_Scar) takes: shade + coverage, and a normal map, so the sun lights the wall of the print and its rim. Nothing
// is saved; the textures are made the first time a print of that shape is needed and kept by the scar keeper.
#include "RobotScars.h"
#include "RobotArt.h"
#include "RobotPrintArt.h"
#include "Components/DecalComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/Texture2D.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "TextureResource.h"

namespace
{
	constexpr int32 PrintSize = 128;

	float PSmooth(float E0, float E1, float X) { const float T = FMath::Clamp((X - E0) / (E1 - E0), 0.f, 1.f); return T * T * (3.f - 2.f * T); }
	/** Cheap repeatable grain, 0..1. */
	float PGrain(int32 X, int32 Y, int32 Seed)
	{
		uint32 H = uint32(X) * 374761393u + uint32(Y) * 668265263u + uint32(Seed) * 1442695041u;
		H = (H ^ (H >> 13)) * 1274126177u;
		return float((H ^ (H >> 16)) & 0xffffu) / 65535.f;
	}
	/**
	 * A length of track at X (-1 .. 1 along it) and Y (-1 .. 1 across). D = distance outside the pressed shape (below
	 * zero inside), Tread = 0..1 how far the grousers stand proud of the pressed floor there.
	 */
	void TrackAt(float X, float Y, float& D, float& Tread)
	{
		// a track runs on past both ends of the picture: grousers across it, four to a length, so lengths join
		D = FMath::Abs(Y) - 0.84f;
		Tread = PSmooth(0.15f, 0.35f, 0.5f + 0.5f * FMath::Sin(X * 2.f * PI * 2.f)) * (FMath::Abs(Y) < 0.74f ? 1.f : 0.f);
	}

	UTexture2D* PrintTexture(const TArray<FColor>& Px, bool bNormal)
	{
		UTexture2D* T = UTexture2D::CreateTransient(PrintSize, PrintSize, PF_B8G8R8A8);
		if (!T || !T->GetPlatformData() || T->GetPlatformData()->Mips.IsEmpty()) return nullptr;
		T->SRGB = !bNormal;
		T->Filter = TF_Bilinear;
		T->AddressX = T->AddressY = TA_Clamp;
		T->NeverStream = true;
		FTexture2DMipMap& Mip = T->GetPlatformData()->Mips[0];
		void* Data = Mip.BulkData.Lock(LOCK_READ_WRITE);
		FMemory::Memcpy(Data, Px.GetData(), SIZE_T(PrintSize) * PrintSize * sizeof(FColor)); // FColor is stored B, G, R, A
		Mip.BulkData.Unlock();
		T->UpdateResource();
		return T;
	}

	/** The two textures of a height field: Kx, Ky = bump strength along and across (the same slope whatever the picture's size). */
	void PrintTextures(const TArray<float>& Hf, const TArray<FColor>& Col, float Kx, float Ky, UTexture2D*& Shade, UTexture2D*& Normal)
	{
		const int32 S = PrintSize;
		TArray<FColor> Nrm; Nrm.SetNumUninitialized(S * S);
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				auto Hs = [&](int32 I, int32 J) { return Hf[FMath::Clamp(J, 0, S - 1) * S + FMath::Clamp(I, 0, S - 1)]; };
				const float Dx = (Hs(x + 1, y) - Hs(x - 1, y)) * 0.5f, Dy = (Hs(x, y + 1) - Hs(x, y - 1)) * 0.5f;
				FVector N(-Dx * Kx, Dy * Ky, 1.f); // the same handedness as the crater art (RobotScarArt.cpp)
				N.Normalize();
				Nrm[y * S + x] = FColor(uint8(FMath::RoundToInt((N.X * 0.5f + 0.5f) * 255.f)), uint8(FMath::RoundToInt((N.Y * 0.5f + 0.5f) * 255.f)), uint8(FMath::RoundToInt((N.Z * 0.5f + 0.5f) * 255.f)), 255);
			}
		Shade = PrintTexture(Col, false);
		Normal = PrintTexture(Nrm, true);
	}

	/** Paints a length of track: Shade (rgb shade, a = coverage) and its normal map. */
	void PaintTrack(UTexture2D*& Shade, UTexture2D*& Normal)
	{
		const int32 S = PrintSize;
		TArray<float> Hf; Hf.SetNumZeroed(S * S);
		TArray<FColor> Col; Col.SetNumUninitialized(S * S);
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float X = (x + 0.5f) / S * 2.f - 1.f, Y = (y + 0.5f) / S * 2.f - 1.f;
				float D, Tread;
				TrackAt(X, Y, D, Tread);
				const float Grain = PGrain(x, y, 17) - 0.5f;
				const float In = 1.f - PSmooth(-0.05f, 0.02f, D);                  // 1 on the pressed floor, a short wall at its edge
				const float Rim = FMath::Exp(-FMath::Square((D - 0.05f) / 0.06f)); // ground squeezed out round it
				Hf[y * S + x] = -In * (1.f - 0.35f * Tread) + 0.30f * Rim * (1.f - In) + 0.05f * Grain;
				// a track fades only at its two sides: lengths join end to end
				const float Edge = 1.f - PSmooth(0.90f, 1.f, FMath::Abs(Y));
				const float Cover = FMath::Clamp(FMath::Max(In, 0.75f * (1.f - PSmooth(0.f, 0.16f, D))), 0.f, 1.f) * Edge;
				// packed ground is darker, the loose rim round it paler (the value is stored as sRGB, like the crater art)
				const float Sh = FMath::Clamp(FMath::Lerp(0.97f, 0.68f + 0.12f * Tread, In) + 0.05f * Grain, 0.f, 1.f);
				Col[y * S + x] = FLinearColor(Sh, Sh, Sh, Cover).ToFColor(false);
			}
		PrintTextures(Hf, Col, 26.f, 26.f, Shade, Normal); // the wall of the rut comes out steep, the grousers gentle
	}

	/** Paints a foot's print, swept the way the foot slid (RobotPrintArt.h). Fills in the picture's size on the ground. */
	void PaintFoot(FRobotPrintVariant& V, UTexture2D*& Shade, UTexture2D*& Normal)
	{
		const int32 S = PrintSize;
		RobotPrintArt::FSmear Smear;
		Smear.Skid = V.Skid; Smear.Push = V.Push; Smear.Twist = V.Twist;
		float Margin = 0.f;
		RobotPrintArt::Quantize(Smear, Margin); // the smear is rounded already: this only asks for its margin
		RobotPrintArt::FPicture Pic;
		RobotPrintArt::Paint(V.Kind == ERobotPrint::Pad ? RobotPrintArt::KindPad : RobotPrintArt::KindSole, Smear, Margin, S, Pic);
		V.HalfAlongCm = Pic.HalfAlongCm; V.HalfAcrossCm = Pic.HalfAcrossCm;
		TArray<FColor> Col; Col.SetNumUninitialized(S * S);
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float X = (x + 0.5f) / S * 2.f - 1.f, Y = (y + 0.5f) / S * 2.f - 1.f;
				const float Edge = (1.f - PSmooth(0.92f, 1.f, FMath::Abs(X))) * (1.f - PSmooth(0.92f, 1.f, FMath::Abs(Y))); // keep clear of the picture's edge
				const float Sh = FMath::Clamp(Pic.Shade[y * S + x], 0.f, 1.f);
				Col[y * S + x] = FLinearColor(Sh, Sh, Sh, FMath::Clamp(Pic.Cover[y * S + x], 0.f, 1.f) * Edge).ToFColor(false);
			}
		// one unit of height is the full depth of the print: the slope is the same however much margin the picture has
		const float BumpCm = 17.f;
		PrintTextures(Pic.Height, Col, BumpCm / (2.f * Pic.HalfAlongCm / S), BumpCm / (2.f * Pic.HalfAcrossCm / S), Shade, Normal);
	}

	struct FPrintTint { FLinearColor Color; float Opacity, Roughness, HoldSec, FadeSec; };
	const FPrintTint& PrintTint(ERobotPrintGround Ground)
	{
		static const FPrintTint Tints[] = {
			{ FLinearColor(0.36f, 0.29f, 0.22f), 0.72f, 0.96f, 26.f, 14.f }, // pressed earth is darker and damp
			{ FLinearColor(0.21f, 0.16f, 0.12f), 0.86f, 0.42f, 34.f, 16.f }, // mud: darker still, and wet enough to shine
			{ FLinearColor(0.62f, 0.50f, 0.36f), 0.50f, 0.98f, 20.f, 12.f }, // sand keeps its own colour and soon slumps
			{ FLinearColor(1.f, 1.07f, 1.2f), 0.85f, 0.55f, 40.f, 14.f },    // packed snow lies in its own blue shadow
		};
		return Tints[FMath::Clamp(int32(Ground), 0, 3)];
	}
}

int32 ARobotScars::PrintPicture(const FRobotPrintVariant& Want)
{
	int32 Smeared = 0, Near = INDEX_NONE;
	float NearCost = 0.f;
	for (int32 I = 0; I < PrintVariants.Num(); ++I)
	{
		const FRobotPrintVariant& V = PrintVariants[I];
		if (!V.IsPlain()) ++Smeared;
		if (V.Kind != Want.Kind || !PrintArt.IsValidIndex(I * 2 + 1) || !PrintArt[I * 2] || !PrintArt[I * 2 + 1]) continue;
		const float Cost = float((V.Skid - Want.Skid).Size() + (V.Push - Want.Push).Size()) + 60.f * FMath::Abs(V.Twist - Want.Twist);
		if (Cost < 0.01f) return I;
		if (Near == INDEX_NONE || Cost < NearCost) { Near = I; NearCost = Cost; }
	}
	// a smeared picture takes a few milliseconds to paint: one a frame, and only so many in all
	if (!Want.IsPlain() && Want.Kind != ERobotPrint::Tread)
	{
		if (Smeared >= MaxPrintPictures || PrintPaintFrame == GFrameCounter)
		{
			if (Near != INDEX_NONE) return Near;
			FRobotPrintVariant Plain;
			Plain.Kind = Want.Kind;
			return PrintPicture(Plain);
		}
		PrintPaintFrame = GFrameCounter;
	}
	FRobotPrintVariant V = Want;
	UTexture2D* Shade = nullptr; UTexture2D* Bump = nullptr;
	if (V.Kind == ERobotPrint::Tread) PaintTrack(Shade, Bump); else PaintFoot(V, Shade, Bump);
	if (!Shade || !Bump) return INDEX_NONE;
	const int32 I = PrintVariants.Add(V);
	PrintArt.SetNum(PrintVariants.Num() * 2);
	PrintArt[I * 2] = Shade; PrintArt[I * 2 + 1] = Bump;
	return I;
}

void ARobotScars::AddPrint(ERobotPrint Kind, const FVector& Pos, const FVector& Normal, const FVector& Along, float HalfAlongCm, float HalfAcrossCm, ERobotPrintGround Ground)
{
	if (!FRobotArt::ScarMaterial()) return; // decal art not generated yet: no prints
	FRobotPrintVariant Want;
	Want.Kind = Kind;
	LayPrint(PrintPicture(Want), Pos, Normal, Along, HalfAlongCm, HalfAcrossCm, Ground);
}

void ARobotScars::AddFootPrint(ERobotPrint Kind, const FVector& Pos, const FVector& Normal, const FVector& Along, ERobotPrintGround Ground, const FVector2D& SkidCm, const FVector2D& PushCm, float TwistRad)
{
	if (Kind == ERobotPrint::Tread || !FRobotArt::ScarMaterial()) return;
	const FVector N = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	FVector T = FVector::VectorPlaneProject(Along, N).GetSafeNormal();
	if (T.IsNearlyZero()) T = FVector::CrossProduct(N, FVector::RightVector).GetSafeNormal();
	// the picture's own frame: +X toward the toes, +Y to the foot's right (the decal's Z and Y in LayPrint)
	const FVector R = FVector::CrossProduct(N, T);
	const auto Local = [&](const FVector2D& V) { const FVector W(V.X, V.Y, 0.f); return FVector2D(FVector::DotProduct(W, T), FVector::DotProduct(W, R)); };
	RobotPrintArt::FSmear Smear;
	Smear.Skid = Local(SkidCm); Smear.Push = Local(PushCm); Smear.Twist = TwistRad;
	float Margin = 0.f;
	const RobotPrintArt::FSmear Q = RobotPrintArt::Quantize(Smear, Margin);
	FRobotPrintVariant Want;
	Want.Kind = Kind; Want.Skid = Q.Skid; Want.Push = Q.Push; Want.Twist = Q.Twist;
	const int32 Picture = PrintPicture(Want);
	if (!PrintVariants.IsValidIndex(Picture)) return;
	LayPrint(Picture, Pos, N, T, PrintVariants[Picture].HalfAlongCm, PrintVariants[Picture].HalfAcrossCm, Ground);
}

void ARobotScars::LayPrint(int32 Picture, const FVector& Pos, const FVector& Normal, const FVector& Along, float HalfAlongCm, float HalfAcrossCm, ERobotPrintGround Ground)
{
	if (!PrintVariants.IsValidIndex(Picture) || !PrintArt.IsValidIndex(Picture * 2 + 1)) return;
	const FPrintTint& Tint = PrintTint(Ground);
	const FName Key(*FString::Printf(TEXT("print_%d_%d"), Picture, int32(Ground)));
	UMaterialInstanceDynamic* M = nullptr;
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = Mats.Find(Key)) M = *Found;
	else
	{
		UMaterialInterface* Base = FRobotArt::ScarMaterial();
		if (!Base || !PrintArt[Picture * 2] || !PrintArt[Picture * 2 + 1]) return;
		M = UMaterialInstanceDynamic::Create(Base, this);
		M->SetTextureParameterValue(TEXT("BaseTex"), PrintArt[Picture * 2]);
		M->SetTextureParameterValue(TEXT("NormalTex"), PrintArt[Picture * 2 + 1]);
		M->SetVectorParameterValue(TEXT("Color"), Tint.Color);
		M->SetScalarParameterValue(TEXT("Opacity"), Tint.Opacity);
		M->SetScalarParameterValue(TEXT("Roughness"), Tint.Roughness);
		Mats.Add(Key, M);
	}
	if (!M) return;

	Prints.RemoveAll([](const TObjectPtr<UDecalComponent>& D) { return !IsValid(D); });
	while (Prints.Num() >= MaxPrints) { if (IsValid(Prints[0])) Prints[0]->DestroyComponent(); Prints.RemoveAt(0); }
	const FVector N = Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
	FVector T = FVector::VectorPlaneProject(Along, N).GetSafeNormal();
	if (T.IsNearlyZero()) T = FVector::CrossProduct(N, FVector::RightVector).GetSafeNormal();
	UDecalComponent* D = NewObject<UDecalComponent>(this);
	D->SetupAttachment(RootComponent);
	D->SetUsingAbsoluteLocation(true);
	D->SetUsingAbsoluteRotation(true);
	D->SetUsingAbsoluteScale(true);
	D->SetDecalMaterial(M);
	// as ARobotScars::Mark: the decal projects along its X, the picture's U (heel to toe) runs along its Z.
	// A shallow box: the print belongs to the ground, not to the foot standing in it.
	D->DecalSize = FVector(9.f, HalfAcrossCm, HalfAlongCm);
	D->SortOrder = 0; // under craters and soot
	D->SetFadeScreenSize(0.004f);
	D->RegisterComponent();
	D->SetWorldLocationAndRotation(Pos + N * 1.f, FRotationMatrix::MakeFromXZ(-N, T).Rotator());
	D->SetFadeOut(Tint.HoldSec, Tint.FadeSec, false); // snow and mud keep a print longer than loose earth or sand
	Prints.Add(D);
}
