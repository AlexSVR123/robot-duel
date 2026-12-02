#include "RobotWeaponIcons.h"

#include "RobotWeaponIconArt.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"

namespace
{
	constexpr int32 Grid = 8; // 8 x 8 cells hold the 63 icons
	constexpr int32 Levels = 3;
	constexpr int32 Cells[Levels] = { 32, 64, 128 };
	constexpr int32 DetailSize = 320;

	RobotIconArt::EStyle ArtStyle(ERobotIconStyle S)
	{
		return S == ERobotIconStyle::Mono ? RobotIconArt::EStyle::Mono : S == ERobotIconStyle::Line ? RobotIconArt::EStyle::Line : RobotIconArt::EStyle::Color;
	}

	UTexture2D* MakeTexture(int32 Size, TFunctionRef<void(uint8*, int32)> Fill)
	{
		UTexture2D* T = UTexture2D::CreateTransient(Size, Size, PF_B8G8R8A8);
		if (!T || !T->GetPlatformData() || T->GetPlatformData()->Mips.IsEmpty()) return nullptr;
		T->SRGB = true;
		T->Filter = TF_Bilinear;
		T->AddressX = TA_Clamp;
		T->AddressY = TA_Clamp;
		T->NeverStream = true;
		FTexture2DMipMap& Mip = T->GetPlatformData()->Mips[0];
		uint8* Px = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
		FMemory::Memzero(Px, SIZE_T(Size) * Size * 4);
		Fill(Px, Size * 4);
		for (int32 i = 0; i < Size * Size; ++i) Swap(Px[i * 4], Px[i * 4 + 2]); // the painter writes RGBA
		Mip.BulkData.Unlock();
		T->UpdateResource();
		T->AddToRoot(); // lives for the session, like the other generated art
		return T;
	}

	struct FStore
	{
		TWeakObjectPtr<UTexture2D> Atlas[Levels][3];
		TWeakObjectPtr<UTexture2D> Detail;
		int32 DetailIcon = INDEX_NONE;
		ERobotIconStyle DetailStyle = ERobotIconStyle::Color;
	};
	FStore& Store() { static FStore S; return S; }

	UTexture2D* Atlas(int32 Level, ERobotIconStyle Style)
	{
		TWeakObjectPtr<UTexture2D>& Slot = Store().Atlas[Level][int32(Style)];
		if (UTexture2D* T = Slot.Get()) return T;
		const int32 Cell = Cells[Level];
		UTexture2D* T = MakeTexture(Cell * Grid, [&](uint8* Px, int32 Stride)
		{
			for (int32 i = 0; i < RobotIconArt::Count(); ++i)
				RobotIconArt::Paint(i, ArtStyle(Style), Px + (i / Grid) * Cell * Stride + (i % Grid) * Cell * 4, Cell, Stride);
		});
		Slot = T;
		return T;
	}

	UTexture2D* Detail(int32 Icon, ERobotIconStyle Style)
	{
		FStore& S = Store();
		if (UTexture2D* T = S.Detail.Get()) { if (S.DetailIcon == Icon && S.DetailStyle == Style) return T; T->RemoveFromRoot(); T->MarkAsGarbage(); }
		S.Detail = MakeTexture(DetailSize, [&](uint8* Px, int32 Stride) { RobotIconArt::Paint(Icon, ArtStyle(Style), Px, DetailSize, Stride); });
		S.DetailIcon = Icon;
		S.DetailStyle = Style;
		return S.Detail.Get();
	}
}

bool FRobotWeaponIcons::Has(const FString& WeaponId) { return RobotIconArt::Find(TCHAR_TO_ANSI(*WeaponId)) >= 0; }
int32 FRobotWeaponIcons::Count() { return RobotIconArt::Count(); }
FString FRobotWeaponIcons::Id(int32 Index) { return FString(ANSI_TO_TCHAR(RobotIconArt::Id(Index))); }

bool FRobotWeaponIcons::Draw(UCanvas* Canvas, const FString& WeaponId, float X, float Y, float Size, const FLinearColor& Tint, ERobotIconStyle Style)
{
	const int32 Icon = RobotIconArt::Find(TCHAR_TO_ANSI(*WeaponId));
	if (!Canvas || Icon < 0 || Size < 1.f) return false;
	UTexture2D* Tex = nullptr;
	FVector2D Uv0(0., 0.), Uv1(1., 1.);
	if (Size > Cells[Levels - 1] * 1.15f) Tex = Detail(Icon, Style);
	else
	{
		int32 Level = 0;
		while (Level < Levels - 1 && Cells[Level] < Size * 0.98f) ++Level;
		Tex = Atlas(Level, Style);
		const double Inset = 0.5 / (Cells[Level] * Grid), Step = 1. / Grid;
		Uv0 = FVector2D((Icon % Grid) * Step + Inset, (Icon / Grid) * Step + Inset);
		Uv1 = FVector2D((Icon % Grid + 1) * Step - Inset, (Icon / Grid + 1) * Step - Inset);
	}
	if (!Tex || !Tex->GetResource()) return false;
	// whole pixels when the tile is drawn 1:1, so the small HUD icons stay crisp
	FCanvasTileItem Tile(FVector2D(FMath::RoundToFloat(X), FMath::RoundToFloat(Y)), Tex->GetResource(), FVector2D(Size, Size), Uv0, Uv1, Tint);
	Tile.BlendMode = SE_BLEND_Translucent;
	Canvas->DrawItem(Tile);
	return true;
}
