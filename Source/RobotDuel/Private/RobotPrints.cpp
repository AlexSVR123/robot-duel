// Prints in soft ground (ARobotScars::AddPrint): what a foot or a track leaves in soil, sand and snow.
//
// Each kind of print is a height field painted in memory: the pressed floor with the tread standing in it, and the rim
// of ground pushed up round the edge. From it come the two textures the scar decal (M_RD_Scar) takes: shade + coverage,
// and a normal map, so the sun lights the wall of the print and its rim. Nothing is saved; the textures are made the
// first time a print of that kind is needed and kept by the scar keeper.
#include "RobotScars.h"
#include "RobotArt.h"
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
	/** Distance outside a box with rounded corners (below zero inside); centre C, half size B, corner radius R. */
	float PBox(float X, float Y, float Cx, float Cy, float Bx, float By, float R)
	{
		const float Dx = FMath::Abs(X - Cx) - (Bx - R), Dy = FMath::Abs(Y - Cy) - (By - R);
		return FMath::Sqrt(FMath::Square(FMath::Max(Dx, 0.f)) + FMath::Square(FMath::Max(Dy, 0.f))) + FMath::Min(FMath::Max(Dx, Dy), 0.f) - R;
	}
	/** The same for an ellipse, near enough for a soft edge. */
	float POval(float X, float Y, float Cx, float Cy, float Rx, float Ry)
	{
		const float K = FMath::Sqrt(FMath::Square((X - Cx) / Rx) + FMath::Square((Y - Cy) / Ry));
		return (K - 1.f) * FMath::Min(Rx, Ry);
	}

	/**
	 * One print at X (heel -1 .. toe +1) and Y (-1 .. 1). D = distance outside the pressed shape (below zero inside),
	 * Tread = 0..1 how far the pattern on the sole stands proud of the pressed floor there.
	 */
	void PrintAt(ERobotPrint Kind, float X, float Y, float& D, float& Tread)
	{
		Tread = 0.f;
		if (Kind == ERobotPrint::Sole)
		{
			// as the foot lands: the heel block, the sole that takes the weight, two toe plates
			const float Heel = PBox(X, Y, -0.63f, 0.f, 0.22f, 0.70f, 0.10f);
			const float Sole = PBox(X, Y, 0.05f, 0.f, 0.36f, 0.78f, 0.10f);
			const float Toes = FMath::Min(PBox(X, Y, 0.70f, -0.41f, 0.17f, 0.36f, 0.08f), PBox(X, Y, 0.70f, 0.41f, 0.17f, 0.36f, 0.08f));
			D = FMath::Min3(Heel, Sole, Toes);
			if (Sole < 0.f) Tread = 0.5f + 0.5f * FMath::Sin((X + 0.31f) / 0.72f * 2.f * PI * 4.f); // four bars across the sole
			else if (Heel < 0.f) Tread = FMath::Abs(Y) < 0.08f ? 1.f : 0.f;                         // a rib down the heel
		}
		else if (Kind == ERobotPrint::Pad)
		{
			const float Pad = POval(X, Y, -0.25f, 0.f, 0.46f, 0.62f);
			float Toes = 10.f;
			const float Tx[4] = { 0.40f, 0.60f, 0.60f, 0.40f }, Ty[4] = { -0.66f, -0.23f, 0.23f, 0.66f };
			for (int32 I = 0; I < 4; ++I) Toes = FMath::Min(Toes, POval(X, Y, Tx[I], Ty[I], 0.21f, 0.18f));
			D = FMath::Min(Pad, Toes);
		}
		else
		{
			// a track runs on past both ends of the picture: grousers across it, four to a length, so lengths join
			D = FMath::Abs(Y) - 0.84f;
			Tread = PSmooth(0.15f, 0.35f, 0.5f + 0.5f * FMath::Sin(X * 2.f * PI * 2.f)) * (FMath::Abs(Y) < 0.74f ? 1.f : 0.f);
		}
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

	/** Paints one kind of print: Shade (rgb shade, a = coverage) and its normal map. */
	void PaintPrint(ERobotPrint Kind, UTexture2D*& Shade, UTexture2D*& Normal)
	{
		const int32 S = PrintSize;
		TArray<float> Hf; Hf.SetNumZeroed(S * S);
		TArray<FColor> Col; Col.SetNumUninitialized(S * S);
		const bool bTrack = Kind == ERobotPrint::Tread;
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				const float X = (x + 0.5f) / S * 2.f - 1.f, Y = (y + 0.5f) / S * 2.f - 1.f;
				float D, Tread;
				PrintAt(Kind, X, Y, D, Tread);
				const float Grain = PGrain(x, y, 17) - 0.5f;
				const float In = 1.f - PSmooth(-0.05f, 0.02f, D);                  // 1 on the pressed floor, a short wall at its edge
				const float Rim = FMath::Exp(-FMath::Square((D - 0.05f) / 0.06f)); // ground squeezed out round it
				Hf[y * S + x] = -In * (1.f - 0.35f * Tread) + 0.30f * Rim * (1.f - In) + 0.05f * Grain;
				// keep clear of the picture's edge (a track fades only at its two sides)
				const float Edge = bTrack ? 1.f - PSmooth(0.90f, 1.f, FMath::Abs(Y)) : (1.f - PSmooth(0.90f, 1.f, FMath::Abs(X))) * (1.f - PSmooth(0.90f, 1.f, FMath::Abs(Y)));
				const float Cover = FMath::Clamp(FMath::Max(In, 0.75f * (1.f - PSmooth(0.f, 0.16f, D))), 0.f, 1.f) * Edge;
				// packed ground is darker, the loose rim round it paler (the value is stored as sRGB, like the crater art)
				const float Sh = FMath::Clamp(FMath::Lerp(0.97f, 0.68f + 0.12f * Tread, In) + 0.05f * Grain, 0.f, 1.f);
				Col[y * S + x] = FLinearColor(Sh, Sh, Sh, Cover).ToFColor(false);
			}
		TArray<FColor> Nrm; Nrm.SetNumUninitialized(S * S);
		const float K = 26.f; // bump strength: the wall of the print comes out steep, the tread bars gentle
		for (int32 y = 0; y < S; ++y)
			for (int32 x = 0; x < S; ++x)
			{
				auto Hs = [&](int32 I, int32 J) { return Hf[FMath::Clamp(J, 0, S - 1) * S + FMath::Clamp(I, 0, S - 1)]; };
				const float Dx = (Hs(x + 1, y) - Hs(x - 1, y)) * 0.5f, Dy = (Hs(x, y + 1) - Hs(x, y - 1)) * 0.5f;
				FVector N(-Dx * K, Dy * K, 1.f); // the same handedness as the crater art (RobotScarArt.cpp)
				N.Normalize();
				Nrm[y * S + x] = FColor(uint8(FMath::RoundToInt((N.X * 0.5f + 0.5f) * 255.f)), uint8(FMath::RoundToInt((N.Y * 0.5f + 0.5f) * 255.f)), uint8(FMath::RoundToInt((N.Z * 0.5f + 0.5f) * 255.f)), 255);
			}
		Shade = PrintTexture(Col, false);
		Normal = PrintTexture(Nrm, true);
	}
}

void ARobotScars::AddPrint(ERobotPrint Kind, const FVector& Pos, const FVector& Normal, const FVector& Along, float HalfAlongCm, float HalfAcrossCm, bool bSnow)
{
	const FName Key(*FString::Printf(TEXT("print_%d_%d"), int32(Kind), bSnow ? 1 : 0));
	UMaterialInstanceDynamic* M = nullptr;
	if (TObjectPtr<UMaterialInstanceDynamic>* Found = Mats.Find(Key)) M = *Found;
	else
	{
		UMaterialInterface* Base = FRobotArt::ScarMaterial();
		if (!Base) return; // decal art not generated yet: no prints
		// the two textures of this kind sit side by side in PrintArt: [Kind * 2] shade, [Kind * 2 + 1] normal
		const int32 Slot = int32(Kind) * 2;
		if (PrintArt.Num() < Slot + 2) PrintArt.SetNum(Slot + 2);
		if (!PrintArt[Slot] || !PrintArt[Slot + 1])
		{
			UTexture2D* Shade = nullptr; UTexture2D* Bump = nullptr;
			PaintPrint(Kind, Shade, Bump);
			PrintArt[Slot] = Shade; PrintArt[Slot + 1] = Bump;
		}
		if (!PrintArt[Slot] || !PrintArt[Slot + 1]) return;
		M = UMaterialInstanceDynamic::Create(Base, this);
		M->SetTextureParameterValue(TEXT("BaseTex"), PrintArt[Slot]);
		M->SetTextureParameterValue(TEXT("NormalTex"), PrintArt[Slot + 1]);
		// packed snow lies in its own blue shadow; pressed earth is darker and damp
		M->SetVectorParameterValue(TEXT("Color"), bSnow ? FLinearColor(1.f, 1.07f, 1.2f) : FLinearColor(0.36f, 0.29f, 0.22f));
		M->SetScalarParameterValue(TEXT("Opacity"), bSnow ? 0.85f : 0.72f);
		M->SetScalarParameterValue(TEXT("Roughness"), bSnow ? 0.55f : 0.96f);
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
	D->SetFadeOut(bSnow ? 40.f : 26.f, 14.f, false); // snow keeps a print longer than loose earth
	Prints.Add(D);
}
