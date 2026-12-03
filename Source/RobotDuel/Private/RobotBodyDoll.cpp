// The robot picture of the damage panel: every part of the real frame, tinted by its health.
//
// RobotBodyIconArt.cpp paints the picture from the robot's own geometry, one tile per part. This file keeps those
// atlases as textures (one per frame, leg type, gun set and pixel size, painted the first time it is needed) and
// draws them with the panel's readouts: health tint and level, armour plate rim, fire, damage flash, hit points.
#include "RobotDuelHUD.h"

#include "RobotBodyIconArt.h"
#include "RobotDuelData.h"
#include "RobotPawn.h"
#include "CanvasItem.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Texture2D.h"
#include "TextureResource.h"
#include "HAL/IConsoleManager.h"

namespace
{
	struct FDollAtlas
	{
		TWeakObjectPtr<UTexture2D> Texture;
		RobotBodyIcon::FIcon Icon;
		uint64 UsedFrame = 0;
	};
	TMap<FString, FDollAtlas>& DollAtlases() { static TMap<FString, FDollAtlas> Map; return Map; }
	constexpr int32 MaxDollAtlases = 24;

	RobotBodyIcon::EGun DollGun(const FString& Kind)
	{
		using RobotBodyIcon::EGun;
		return Kind == TEXT("rocket") ? EGun::Rocket : Kind == TEXT("shell") ? EGun::Shell : Kind == TEXT("rail") ? EGun::Rail
			: Kind == TEXT("flame") ? EGun::Flame : Kind == TEXT("beam") || Kind == TEXT("plasma") || Kind == TEXT("arc") ? EGun::Energy : EGun::Bullet;
	}

	int32 DollSlot(const FString& Slot)
	{
		return Slot == TEXT("armL") ? 0 : Slot == TEXT("armR") ? 1 : Slot == TEXT("shoulderL") ? 2 : Slot == TEXT("shoulderR") ? 3 : INDEX_NONE;
	}

	/** The picture of one build; painted on first use. */
	const FDollAtlas* DollAtlas(const FChassisDef& Ch, const FString& Chassis, const FString& Legs, float Hip, const RobotBodyIcon::EGun (&Guns)[4], int32 Size)
	{
		const FString Key = FString::Printf(TEXT("%s|%s|%.2f|%d%d%d%d|%d"), *Chassis, *Legs, Hip, int32(Guns[0]), int32(Guns[1]), int32(Guns[2]), int32(Guns[3]), Size);
		TMap<FString, FDollAtlas>& Map = DollAtlases();
		if (FDollAtlas* Found = Map.Find(Key); Found && Found->Texture.IsValid()) { Found->UsedFrame = GFrameCounter; return Found; }

		if (Map.Num() >= MaxDollAtlases)
		{
			// the least recently drawn picture makes room
			FString Oldest; uint64 Frame = MAX_uint64;
			for (const auto& Pair : Map) if (Pair.Value.UsedFrame < Frame) { Frame = Pair.Value.UsedFrame; Oldest = Pair.Key; }
			if (UTexture2D* Old = Map[Oldest].Texture.Get()) { Old->RemoveFromRoot(); Old->MarkAsGarbage(); }
			Map.Remove(Oldest);
		}

		const int32 Side = Size * RobotBodyIcon::Grid;
		UTexture2D* T = UTexture2D::CreateTransient(Side, Side, PF_B8G8R8A8);
		if (!T || !T->GetPlatformData() || T->GetPlatformData()->Mips.IsEmpty()) return nullptr;
		T->SRGB = true;
		T->Filter = TF_Bilinear;
		T->AddressX = TA_Clamp;
		T->AddressY = TA_Clamp;
		T->NeverStream = true;

		const FTCHARToUTF8 ChassisId(*Chassis), LegsId(*Legs), Cockpit(*Ch.CockpitStyle);
		RobotBodyIcon::FSpec Spec;
		Spec.Chassis = ChassisId.Get(); Spec.Legs = LegsId.Get(); Spec.CockpitStyle = Cockpit.Get();
		Spec.W = Ch.Size.W; Spec.H = Ch.Size.H; Spec.D = Ch.Size.D; Spec.Hip = Hip; Spec.ArmScale = Ch.ArmScale;
		Spec.PlateCols = Ch.PlateCols; Spec.PlateRows = Ch.PlateRows;
		for (int32 I = 0; I < 4; ++I) Spec.Guns[I] = Guns[I];

		FDollAtlas Entry;
		FTexture2DMipMap& Mip = T->GetPlatformData()->Mips[0];
		uint8* Px = static_cast<uint8*>(Mip.BulkData.Lock(LOCK_READ_WRITE));
		Entry.Icon = RobotBodyIcon::Paint(Spec, Size, Px, Side * 4);
		for (int32 I = 0; I < Side * Side; ++I) Swap(Px[I * 4], Px[I * 4 + 2]); // the painter writes RGBA
		Mip.BulkData.Unlock();
		T->UpdateResource();
		T->AddToRoot();
		Entry.Texture = T;
		Entry.UsedFrame = GFrameCounter;
		return &Map.Add(Key, Entry);
	}

	const FDollAtlas* DollAtlas(const ARobotPawn& R, int32 Size)
	{
		const FChassisDef* Ch = URobotDuelDataSubsystem::D(&R).Chassis.Find(R.Loadout.Chassis);
		if (!Ch) return nullptr;
		RobotBodyIcon::EGun Guns[4] = {};
		for (const FRobotWeapon& W : R.Weapons)
			if (const int32 Slot = DollSlot(W.Fit.Slot); Slot != INDEX_NONE) Guns[Slot] = DollGun(W.Fit.Def.Kind);
		return DollAtlas(*Ch, R.Loadout.Chassis, R.Loadout.Legs, R.HipM, Guns, Size);
	}

	/** One tile of a picture atlas: rows From..To of the Size-pixel tile, drawn at X, Y. */
	void DrawDollTile(UCanvas* Canvas, UTexture2D* Tex, int32 Size, float X, float Y, int32 Index, const FLinearColor& Tint, int32 From = 0, int32 To = -1)
	{
		if (To < 0) To = Size;
		if (To <= From || Tint.A <= 0.f || !Tex || !Tex->GetResource()) return;
		const double Step = 1. / RobotBodyIcon::Grid, U = (Index % RobotBodyIcon::Grid) * Step, V = (Index / RobotBodyIcon::Grid) * Step;
		FCanvasTileItem Item(FVector2D(X, Y + From), Tex->GetResource(), FVector2D(Size, To - From),
			FVector2D(U, V + Step * From / Size), FVector2D(U + Step, V + Step * To / Size), Tint);
		Item.BlendMode = SE_BLEND_Translucent;
		Canvas->DrawItem(Item);
	}

	TAutoConsoleVariable<int32> BodyGallery(TEXT("rd.BodyGallery"), 0, TEXT("Development sheet of the HUD robot pictures: 1 every frame, healthy and damaged."), ECVF_Default);
}

void ARobotDuelHUD::DrawBodyDoll(const ARobotPawn& R, float Cx, float Top, float Height)
{
	using namespace RobotBodyIcon;
	const int32 Size = FMath::Clamp(FMath::FloorToInt(Height), 48, 512);
	const FDollAtlas* Atlas = DollAtlas(R, Size);
	UTexture2D* Tex = Atlas ? Atlas->Texture.Get() : nullptr;
	if (!Tex || !Tex->GetResource()) return;
	const FIcon& Icon = Atlas->Icon;
	const float X0 = FMath::RoundToFloat(Cx - Size * 0.5f), Y0 = FMath::RoundToFloat(Top);
	auto Tile = [&](int32 Index, const FLinearColor& Tint, int32 From, int32 To) { DrawDollTile(Canvas, Tex, Size, X0, Y0, Index, Tint, From, To); };

	static const FName Keys[] = { TEXT("cockpit"), TEXT("torso"), TEXT("armL"), TEXT("armR"), TEXT("legL"), TEXT("legR") };
	FName PartKeys[PartCount];
	for (int32 P = 0; P <= LegR; ++P) PartKeys[P] = Keys[P];
	for (const FRobotWeapon& W : R.Weapons)
		if (const int32 Slot = DollSlot(W.Fit.Slot); Slot != INDEX_NONE) PartKeys[GunArmL + Slot] = W.PartKey;

	const double Now = GetWorld()->GetRealTimeSeconds();
	const float Pulse = 0.5f + 0.5f * FMath::Sin(Now * 9.f);
	const auto* Flashes = PartDamageFlashes.Find(&R);
	struct FState { const FRobotPart* Part = nullptr; float Hp01 = 0.f; bool bGone = false; };
	FState States[PartCount];

	// parts, tinted by health: full colour up to the health level, dimmed above it
	for (int32 P = 0; P < PartCount; ++P)
	{
		const FPartInfo& Info = Icon.Parts[P];
		const FRobotPart* Part = PartKeys[P].IsNone() ? nullptr : R.Part(PartKeys[P]);
		if (!Info.bVisible || !Part) continue;
		FState& St = States[P];
		St.Part = Part;
		St.Hp01 = Part->bDestroyed ? 0.f : FMath::Clamp(Part->Hp / FMath::Max(1.f, Part->MaxHp), 0.f, 1.f);
		St.bGone = Part->bDetached || (Part->bDestroyed && Part->Kind != ERobotPartKind::Cockpit && Part->Kind != ERobotPartKind::Torso);
		if (St.bGone) { Tile(P, FLinearColor(0.05f, 0.06f, 0.07f, 0.85f), 0, Size); continue; }
		const FLinearColor Full = HpColor(St.Hp01);
		const int32 PartTop = FMath::FloorToInt(Info.Y0 * Size), PartBottom = FMath::CeilToInt(Info.Y1 * Size);
		const int32 Level = FMath::Clamp(FMath::RoundToInt(FMath::Lerp(float(PartBottom), float(PartTop), St.Hp01)), 0, Size);
		Tile(P, FLinearColor(Full.R * 0.5f, Full.G * 0.5f, Full.B * 0.5f, 1.f), 0, Level);
		Tile(P, Full, Level, Size);
	}
	// rims: steel while the part's armour plates hold, fire when it burns, red when it has just been hit
	for (int32 P = 0; P < PartCount; ++P)
	{
		const FState& St = States[P];
		if (!St.Part || St.bGone) continue;
		int32 Plates = 0, Alive = 0;
		for (const FArmorTile& T : R.Tiles) if (T.Zone == PartKeys[P]) { ++Plates; if (T.bAlive) ++Alive; }
		if (Plates > 0 && Alive > 0) Tile(PartCount + P, FLinearColor(0.78f, 0.84f, 0.9f, 0.12f + 0.58f * Alive / Plates), 0, Size);
		bool bBurn = false;
		for (const FRobotBurn& Burn : R.Burns) if (Burn.Key == St.Part->Key) bBurn = true;
		if (bBurn) Tile(PartCount + P, FLinearColor(1.f, 0.5f, 0.12f, 0.45f + 0.55f * Pulse), 0, Size);
	}
	Tile(InkTile, FLinearColor::White, 0, Size);
	for (int32 P = 0; P < PartCount; ++P)
	{
		const auto* Flash = Flashes && States[P].Part ? Flashes->Find(PartKeys[P]) : nullptr;
		if (!Flash || Flash->Strength <= 0.f) continue;
		const float Age = Now - Flash->AtReal, Duration = 0.65f + 0.55f * Flash->Strength;
		if (Age < 0.f || Age >= Duration) continue;
		const float Alpha = Flash->Strength * FMath::Pow(1.f - Age / Duration, 1.2f) * (0.4f + 0.6f * FMath::Square(FMath::Cos(Age * PI * 3.f)));
		Tile(P, FLinearColor(1.f, 0.1f, 0.05f, 0.55f * Alpha), 0, Size);
		Tile(PartCount + P, FLinearColor(1.f, 0.16f, 0.1f, Alpha), 0, Size);
	}

	// a cross over what is destroyed, the gun's card under the mouse
	for (int32 P = 0; P < PartCount; ++P)
	{
		const FState& St = States[P];
		if (!St.Part) continue;
		const FPartInfo& Info = Icon.Parts[P];
		const float Bx = X0 + Info.X0 * Size, By = Y0 + Info.Y0 * Size, Bw = (Info.X1 - Info.X0) * Size, Bh = (Info.Y1 - Info.Y0) * Size;
		if (St.Part->bDestroyed || St.bGone)
		{
			const float Mx = Bx + Bw * 0.5f, My = By + Bh * 0.5f, Arm = FMath::Clamp(FMath::Min(Bw, Bh) * 0.42f, 3.f * S, 9.f * S);
			const FLinearColor Cross(0.95f, 0.3f, 0.25f, 0.95f);
			DrawLine(Mx - Arm, My - Arm, Mx + Arm, My + Arm, Cross, FMath::Max(1.5f, 1.6f * S));
			DrawLine(Mx + Arm, My - Arm, Mx - Arm, My + Arm, Cross, FMath::Max(1.5f, 1.6f * S));
		}
		if (P >= GunArmL && Hovered(Bx, By, Bw, Bh))
			for (const FRobotWeapon& Gun : R.Weapons) if (Gun.PartKey == PartKeys[P]) { ItemTooltip = WeaponInfo(R, Gun); break; }
	}

	// hit points: inside the hull when there is room, beside the part otherwise
	UFont* Font = GEngine->GetMediumFont();
	const float FontScale = TextFontScale(0.74f);
	const FLinearColor Shade(0.01f, 0.015f, 0.02f, 0.72f);
	auto Number = [&](int32 P, FString& Out, float& W, float& H)
	{
		const FState& St = States[P];
		if (!St.Part || St.bGone) return false;
		Out = St.Part->Kind == ERobotPartKind::Cockpit && St.Part->bDestroyed ? FString(TEXT("open")) : FString::FromInt(FMath::RoundToInt(St.Part->Hp));
		GetTextSize(Out, W, H, Font, FontScale);
		return true;
	};
	auto Put = [&](const FString& Num, float X, float Y, float W, float H, const FLinearColor& Col)
	{
		DrawRect(Shade, FMath::RoundToFloat(X - 2.f * S), FMath::RoundToFloat(Y), FMath::RoundToFloat(W + 4.f * S), FMath::RoundToFloat(H));
		DrawText(Num, Col, FMath::RoundToFloat(X), FMath::RoundToFloat(Y), Font, FontScale);
	};
	auto Lead = [&](float Ax, float Ay, float Bx, float By, const FLinearColor& Col)
	{
		DrawLine(Ax, Ay, Bx, By, FLinearColor(Col.R, Col.G, Col.B, 0.75f), FMath::Max(1.f, S));
		DrawRect(Col, FMath::RoundToFloat(Bx - 1.5f * S), FMath::RoundToFloat(By - 1.5f * S), FMath::RoundToFloat(3.f * S), FMath::RoundToFloat(3.f * S));
	};
	FString Num; float Nw = 0.f, Nh = 0.f;
	if (Number(Torso, Num, Nw, Nh))
	{
		const FPartInfo& Info = Icon.Parts[Torso];
		const bool bInside = Info.LabelW * Size >= Nw + 5.f * S && Info.LabelH * Size >= Nh * 0.8f;
		const float Mx = X0 + (bInside ? Info.LabelX : (Info.X0 + Info.X1) * 0.5f) * Size, My = Y0 + (bInside ? Info.LabelY : (Info.Y0 + Info.Y1) * 0.5f) * Size;
		Put(Num, Mx - Nw * 0.5f, My - Nh * 0.5f, Nw, Nh, FLinearColor(0.96f, 0.98f, 1.f));
	}
	if (Number(Cockpit, Num, Nw, Nh))
	{
		// top left corner of the picture, with a line to the cockpit
		const FPartInfo& Info = Icon.Parts[Cockpit];
		const FLinearColor Col = (HpColor(States[Cockpit].Hp01).Desaturate(0.25f) * 1.15f).CopyWithNewOpacity(1.f);
		const float Tx = X0 - 6.f * S - Nw, Ty = Y0 + 1.f * S;
		const float Px = X0 + (Info.X0 + Info.X1) * 0.5f * Size, Py = Y0 + (Info.Y0 + (Info.Y1 - Info.Y0) * 0.3f) * Size;
		Lead(Tx + Nw + 2.f * S, Ty + Nh * 0.5f, Px, Py, Col);
		Put(Num, Tx, Ty, Nw, Nh, Col);
	}
	for (int32 P = LegL; P <= LegR; ++P)
		if (Number(P, Num, Nw, Nh))
		{
			const FPartInfo& Info = Icon.Parts[P];
			const FLinearColor Col = (HpColor(States[P].Hp01).Desaturate(0.25f) * 1.15f).CopyWithNewOpacity(1.f);
			const float Ty = FMath::Min(Y0 + (Info.Y0 + (Info.Y1 - Info.Y0) * 0.62f) * Size - Nh * 0.5f, Y0 + Size - Nh);
			Put(Num, P == LegL ? X0 + Info.X0 * Size - 5.f * S - Nw : X0 + Info.X1 * Size + 5.f * S, Ty, Nw, Nh, Col);
		}
}

bool ARobotDuelHUD::DrawBodyGallery()
{
	using namespace RobotBodyIcon;
	if (BodyGallery.GetValueOnGameThread() == 0) return false;
	const auto& Data = URobotDuelDataSubsystem::D(this);
	const float Wd = Canvas->ClipX, Ht = Canvas->ClipY;
	DrawRect(FLinearColor(.025f, .035f, .05f, .98f), 0, 0, Wd, Ht);
	TGuardValue<bool> Status(bStatusText, true);
	Text(TEXT("HUD robot pictures: every frame, healthy (top) and damaged (bottom), at the 1080p panel size"), Wd * .5f, 8.f, FLinearColor(.93f, .95f, .98f), .9f, 1);
	const int32 Count = Data.Chassis.Num(), Columns = 7, Rows = FMath::DivideAndRoundUp(Count, Columns);
	const float CellW = (Wd - 24.f) / Columns, CellH = (Ht - 50.f) / Rows;
	const int32 Big = FMath::Clamp(FMath::FloorToInt(FMath::Min(CellW * .5f, CellH * .62f)), 48, 320), Small = FMath::Clamp(FMath::RoundToInt(108.f * Ht / 1080.f), 48, 256);
	// health of cockpit, torso, arms, legs, guns: a robot after a hard fight
	const float Hurt[PartCount] = { .75f, .45f, 0.f, .9f, .2f, .65f, 0.f, 1.f, .5f, 1.f };
	int32 I = 0;
	for (const auto& Pair : Data.Chassis)
	{
		const FChassisDef& Ch = Pair.Value;
		const FString Legs = Pair.Key == TEXT("panther") ? TEXT("paws") : TEXT("walker");
		const FLegsDef* Lg = Data.Legs.Find(Legs);
		EGun Guns[4] = { EGun::Bullet, EGun::Rocket, EGun::None, EGun::None };
		if (Ch.Slots.Contains(TEXT("shoulderL"))) Guns[2] = EGun::Rail;
		if (Ch.Slots.Contains(TEXT("shoulderR"))) Guns[3] = EGun::Shell;
		const float Cx = 12.f + (I % Columns) * CellW, Cy = 34.f + (I / Columns) * CellH;
		auto Draw = [&](int32 Size, float X, float Y, bool bHurt)
		{
			const FDollAtlas* Atlas = DollAtlas(Ch, Pair.Key, Legs, Ch.Hip * (Lg ? Lg->HipMult : 1.f), Guns, Size);
			UTexture2D* Tex = Atlas ? Atlas->Texture.Get() : nullptr;
			if (!Tex) return;
			X = FMath::RoundToFloat(X); Y = FMath::RoundToFloat(Y);
			for (int32 P = 0; P < PartCount; ++P)
			{
				if (!Atlas->Icon.Parts[P].bVisible) continue;
				const float Hp = bHurt ? Hurt[P] : 1.f;
				if (Hp <= 0.f) { DrawDollTile(Canvas, Tex, Size, X, Y, P, FLinearColor(.05f, .06f, .07f, .85f)); continue; }
				const FPartInfo& Info = Atlas->Icon.Parts[P];
				const FLinearColor Full = HpColor(Hp);
				const int32 Level = FMath::RoundToInt(FMath::Lerp(Info.Y1 * Size, Info.Y0 * Size, Hp));
				DrawDollTile(Canvas, Tex, Size, X, Y, P, FLinearColor(Full.R * .5f, Full.G * .5f, Full.B * .5f, 1.f), 0, Level);
				DrawDollTile(Canvas, Tex, Size, X, Y, P, Full, Level, Size);
				if (P < GunArmL) DrawDollTile(Canvas, Tex, Size, X, Y, PartCount + P, FLinearColor(.78f, .84f, .9f, bHurt ? .12f + .5f * Hp : .7f));
			}
			DrawDollTile(Canvas, Tex, Size, X, Y, InkTile, FLinearColor::White);
		};
		Draw(Big, Cx + CellW * .5f - Big, Cy, false);
		Draw(Big, Cx + CellW * .5f, Cy, true);
		Draw(Small, Cx + CellW * .5f - Small - 2.f, Cy + Big + 6.f, false);
		Draw(Small, Cx + CellW * .5f + 2.f, Cy + Big + 6.f, true);
		Text(Ch.Name, Cx + CellW * .5f, Cy + Big + Small + 10.f, FLinearColor(.93f, .95f, .98f), .8f, 1, false, CellW - 8.f);
		++I;
	}
	return true;
}
