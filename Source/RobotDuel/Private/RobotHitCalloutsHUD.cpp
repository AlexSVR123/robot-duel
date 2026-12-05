// Hit feedback on screen (RobotHitCallouts.h, issues #146 and #157): the damage counts with their stamps, the banners
// of match moments, the announcer's match cues, and the hidden developer page of the settings screen with its preview
// stage.
#include "RobotDuelHUD.h"
#include "RobotHitCallouts.h"
#include "RobotDevSettings.h"
#include "RobotAnnouncer.h"
#include "RobotLocale.h"
#include "RobotNames.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "RobotVideoSettings.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/ScopeExit.h"

namespace
{
	const FLinearColor HitInk(0.92f, 0.94f, 0.95f);
	const FLinearColor HitMute(0.68f, 0.73f, 0.77f);
	const FLinearColor HitAccent(0.84f, 0.62f, 0.1f);
	const FLinearColor HitGold(1.f, 0.8f, 0.28f);

	FLinearColor Ramp4(const FLinearColor (&Ramp)[4], float At)
	{
		const float H = FMath::Clamp(At, 0.f, 3.f);
		const int32 I = FMath::Min(2, FMath::FloorToInt(H));
		return FMath::Lerp(Ramp[I], Ramp[I + 1], H - float(I));
	}

	/** The burst meter's colour: warm white, then yellow, orange and red as the windowed damage climbs the burst tiers. */
	FLinearColor HeatColor(float Heat)
	{
		static const FLinearColor Ramp[4] = { FLinearColor(1.f, .97f, .9f), FLinearColor(1.f, .86f, .3f), FLinearColor(1.f, .55f, .15f), FLinearColor(1.f, .2f, .12f) };
		return Ramp4(Ramp, Heat);
	}

	/** The count's colour (FRobotDamageCount::Danger): light grey on a healthy part, then yellow, orange and red. */
	FLinearColor PartColor(float Danger)
	{
		static const FLinearColor Ramp[4] = { FLinearColor(.86f, .88f, .9f), FLinearColor(1.f, .86f, .3f), FLinearColor(1.f, .55f, .15f), FLinearColor(1.f, .2f, .12f) };
		return Ramp4(Ramp, Danger);
	}

	FLinearColor StampColor(const FRobotHitCallout& C)
	{
		switch (C.Kind)
		{
		case ERobotHitEvent::Burst: return HeatColor(float(FMath::Clamp(C.Count, 1, 3)));
		case ERobotHitEvent::Disarmed: case ERobotHitEvent::CockpitBreach: return FLinearColor(1.f, .36f, .24f);
		default: return FLinearColor(1.f, .62f, .2f);
		}
	}

	FLinearColor BannerColor(const FRobotHitCallout& B)
	{
		switch (B.Kind)
		{
		case ERobotHitEvent::Kill: return B.Count >= 3 ? FLinearColor(1.f, .32f, .18f) : B.Count == 2 ? FLinearColor(1.f, .56f, .18f) : HitGold;
		case ERobotHitEvent::Streak: case ERobotHitEvent::LastStanding: return FLinearColor(1.f, .3f, .2f);
		case ERobotHitEvent::Payback: return FLinearColor(.92f, .48f, 1.f);
		case ERobotHitEvent::HeldLine: return FLinearColor(.5f, 1.f, .6f);
		case ERobotHitEvent::PointTaken: return FLinearColor(.45f, .86f, 1.f);
		case ERobotHitEvent::PointLost: return FLinearColor(1.f, .38f, .32f);
		case ERobotHitEvent::FirstKill: return FLinearColor(1.f, .9f, .52f);
		case ERobotHitEvent::StreakEnded: return FLinearColor(.75f, .9f, 1.f);
		default: return FRobotHitCallouts::IsStamp(B.Kind) ? StampColor(B) : HitGold;
		}
	}

	/** What the settings preview can show, in the order of its buttons. Kind None is the counter demo, or with a Share
	 *  one hit that takes that much of a fresh part. */
	struct FPreviewItem { ERobotHitEvent Kind; int32 Count; float Share = 0.f; };
	const FPreviewItem PreviewItems[] =
	{
		{ ERobotHitEvent::None, 0 }, { ERobotHitEvent::None, 0, .45f }, { ERobotHitEvent::None, 0, .95f },
		{ ERobotHitEvent::Burst, 1 }, { ERobotHitEvent::Burst, 2 }, { ERobotHitEvent::Burst, 3 },
		{ ERobotHitEvent::ArmOff, 0 }, { ERobotHitEvent::LegOff, 0 }, { ERobotHitEvent::GunOff, 0 }, { ERobotHitEvent::Disarmed, 0 }, { ERobotHitEvent::CockpitBreach, 0 },
		{ ERobotHitEvent::Kill, 1 }, { ERobotHitEvent::Kill, 2 }, { ERobotHitEvent::Kill, 3 }, { ERobotHitEvent::Kill, 4 },
		{ ERobotHitEvent::FirstKill, 1 }, { ERobotHitEvent::Streak, -1 }, { ERobotHitEvent::Streak, -2 }, { ERobotHitEvent::Streak, -3 },
		{ ERobotHitEvent::StreakEnded, 5 }, { ERobotHitEvent::Payback, 1 }, { ERobotHitEvent::LastStanding, 1 }, { ERobotHitEvent::HeldLine, 3 },
		{ ERobotHitEvent::PointTaken, 0 }, { ERobotHitEvent::PointLost, 0 },
		{ ERobotHitEvent::Engage, 0 }, { ERobotHitEvent::Victory, 0 }, { ERobotHitEvent::Defeat, 0 },
	};

	int32 PreviewCount(const FPreviewItem& Item, const FRobotHitTuning& T)
	{
		return Item.Count < 0 ? T.Streak[FMath::Clamp(-Item.Count - 1, 0, 2)] : Item.Count;
	}

	/** The counter demo: a 2.6 s stream of hits that climbs through the burst tiers, ten hits a second. */
	float DemoHit(int32 Step)
	{
		return Step < 10 ? 9.f : Step < 18 ? 23.f : 38.f;
	}
	/** It wears down one made-up part of 600 health, so the colour runs from grey to a pulsing red. */
	float DemoLeft(int32 Step)
	{
		float Dealt = 0.f;
		for (int32 I = 0; I <= Step; ++I) Dealt += DemoHit(I);
		return FMath::Max(0.f, 1.f - Dealt / 600.f);
	}
	constexpr int32 DemoSteps = 26;
	constexpr double DemoGap = .1;
	const TCHAR* PreviewEnemy = TEXT("Red 2");
	const TCHAR* PreviewPoint = TEXT("Alpha");
}

float ARobotDuelHUD::HitsText(const FString& Shown, float X, float Y, const FLinearColor& Col, float Px, int32 Align, float Glow, float* OutWidth)
{
	if (Shown.IsEmpty() || Col.A <= .003f) { if (OutWidth) *OutWidth = 0.f; return 0.f; }
	// the large engine font has no Cyrillic: Russian callouts use the medium font at the same height
	bool bUnicode = false;
	for (const TCHAR C : Shown) if (C > 127) { bUnicode = true; break; }
	UFont* F = bUnicode ? GEngine->GetMediumFont() : GEngine->GetLargeFont();
	float W1 = 0.f, H1 = 0.f;
	GetTextSize(TEXT("0"), W1, H1, F, 1.f);
	const float Sc = Px / FMath::Max(1.f, H1);
	float Tw = 0.f, Th = 0.f;
	GetTextSize(Shown, Tw, Th, F, Sc);
	if (Align == 1) X -= Tw * .5f;
	else if (Align == 2) X -= Tw;
	Y -= Th * .5f; // centred on Y
	if (Glow > 0.f)
	{
		FLinearColor G = Col; G.A = Col.A * .2f * FMath::Min(Glow, 1.5f);
		const float O = FMath::Max(1.f, Px * .055f);
		for (const FVector2D D : { FVector2D(-1, 0), FVector2D(1, 0), FVector2D(0, -1), FVector2D(0, 1), FVector2D(-.7, -.7), FVector2D(.7, -.7), FVector2D(-.7, .7), FVector2D(.7, .7) })
			DrawText(Shown, G, X + float(D.X) * O, Y + float(D.Y) * O, F, Sc);
	}
	DrawText(Shown, FLinearColor(0.f, 0.f, 0.f, .72f * Col.A), X + FMath::Max(1.f, Px * .05f), Y + FMath::Max(1.f, Px * .06f), F, Sc);
	DrawText(Shown, Col, X, Y, F, Sc);
	if (OutWidth) *OutWidth = Tw;
	return Th;
}

FVector2D ARobotDuelHUD::HitsScreenPoint(const FVector& World, float Margin, bool& bEdge)
{
	bEdge = false;
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	APlayerController* PC = GetOwningPlayerController();
	FVector CamLoc; FRotator CamRot;
	if (PC) PC->GetPlayerViewPoint(CamLoc, CamRot);
	const FVector Dir = World - CamLoc;
	const FRotationMatrix M(CamRot);
	const bool bFront = PC && FVector::DotProduct(Dir, M.GetScaledAxis(EAxis::X)) > 1.f;
	if (bFront)
	{
		const FVector P = Project(World);
		if (P.Z > 0.f && P.X >= Margin && P.X <= W - Margin && P.Y >= Margin && P.Y <= H - Margin) return FVector2D(P.X, P.Y);
	}
	// off screen: held inside the edge, on the side the enemy is
	FVector2D D(FVector::DotProduct(Dir, M.GetScaledAxis(EAxis::Y)), -FVector::DotProduct(Dir, M.GetScaledAxis(EAxis::Z)));
	if (D.SizeSquared() < 1.) D = FVector2D(0., 1.);
	D.Normalize();
	const double Hx = FMath::Max(1.f, W * .5f - Margin), Hy = FMath::Max(1.f, H * .5f - Margin);
	const double T = FMath::Min(FMath::Abs(D.X) > 1.e-4 ? Hx / FMath::Abs(D.X) : 1.e9, FMath::Abs(D.Y) > 1.e-4 ? Hy / FMath::Abs(D.Y) : 1.e9);
	bEdge = true;
	return FVector2D(W * .5f, H * .5f) + D * T;
}

void ARobotDuelHUD::DrawHitCounter(FRobotHitCounter& C, const FVector2D& At, float Size, float Alpha, bool bName, double Now, const FRobotHitTuning& T)
{
	const float U = FMath::Clamp(Canvas->ClipY / 1080.f, .75f, 1.6f) * Size;
	const float Vis = C.Count.Visibility(Now, T.Hold, T.Fade);
	const float A = Vis * Alpha;
	if (A <= .01f) return;
	const ARobotPawn* Victim = C.Victim.Get();
	const bool bOut = Victim && Victim->IsOut();
	const float Windowed = C.Count.Windowed(Now, T.BurstWindow);
	const float Heat = FRobotDamageCount::Heat(Windowed, T);
	// the kick: every hit punches the figure up for a tenth of a second, harder for bigger hits
	const float Since = float(FMath::Max(0., Now - C.Count.Last));
	const float Kick = FMath::Exp(-Since / .09f) * FMath::Clamp(.16f + C.Count.LastAmount / 90.f, .16f, .7f);
	const float Rise = (1.f - Vis) * 14.f * U;
	const float X = float(At.X), Y = float(At.Y) - Rise;
	// the part the latest hit landed on (#157): grey while it holds, then yellow, orange and red as it runs out;
	// nearly gone, the figure pulses
	const float Danger = bOut ? 0.f : FRobotDamageCount::Danger(C.Count.PartLeft, T);
	const float Pulse = !bOut && FRobotDamageCount::IsLow(C.Count.PartLeft, T) ? .5f + .5f * FMath::Sin(float(Now) * 2.f * PI * 2.2f) : 0.f;
	// one hit that took a big share of a part (the killing blow too): the figure slams up and burns white-hot, then
	// settles on its colour
	const float Power = FRobotDamageCount::BigPower(C.Count.HeavyShare, T);
	const float HeavyAge = float(Now - C.Count.HeavyAt);
	const bool bFlash = Power > 0.f && HeavyAge >= 0.f && HeavyAge < 1.f;
	const float Swell = bFlash ? (.3f + .7f * Power) * FMath::Exp(-HeavyAge / .14f) : 0.f;
	const float Burn = bFlash ? FMath::Exp(-HeavyAge / .3f) : 0.f;
	FLinearColor Col = bOut ? HitGold : PartColor(Danger);
	if (Pulse > 0.f) Col = FMath::Lerp(Col, FLinearColor(1.f, .62f, .52f), .4f * Pulse);
	if (Burn > .005f) Col = FMath::Lerp(Col, FLinearColor(1.f, .98f, .9f), FMath::Min(.9f, Burn * (.55f + .45f * Power)));
	Col.A = A;
	// size says it too, for eyes that don't tell these colours apart: a worn part's figure is bigger and the last of it pulses
	const float Px = 34.f * U * (1.f + Kick + .14f * Danger / 3.f + .08f * Pulse + Swell);
	// the meter and the stamps keep their places through the pulse and the slam
	const float LayoutPx = 34.f * U * (1.f + Kick + .14f * Danger / 3.f + .08f);
	const FString Figure = FString::FromInt(FMath::RoundToInt(C.Count.Shown));
	if (Burn > .02f)
	{
		// a soft bloom behind the figure, wider for a bigger share
		FLinearColor Bloom = Col; Bloom.A = A * .3f * Burn * Power;
		HitsText(Figure, X, Y, Bloom, Px * (1.15f + .35f * Power * (1.f - Burn)), 1, 1.5f);
	}
	float NumW = 0.f;
	HitsText(Figure, X, Y, Col, Px, 1, .35f + Danger * .2f + Kick * 1.5f + .4f * Pulse + Burn * 2.5f * Power, &NumW);
	if (Burn > .02f)
	{
		// streaks fly out to both sides as the flash lands
		const float Reach = (30.f + 110.f * Power) * U * FMath::Clamp(HeavyAge / .12f, 0.f, 1.f);
		const float Thick = (2.f + 3.f * Power) * U * Burn, Gap = NumW * .5f + 10.f * U;
		FLinearColor Streak = Col; Streak.A = A * Burn * (.5f + .5f * Power);
		DrawRect(Streak, X - Gap - Reach, Y - Thick * .5f, Reach, Thick);
		DrawRect(Streak, X + Gap, Y - Thick * .5f, Reach, Thick);
	}
	// taken out: a gold cross before the figure
	if (bOut)
	{
		const float Cx = X - NumW * .5f - 14.f * U, R = 7.f * U;
		FLinearColor Mark = HitGold; Mark.A = A;
		DrawLine(Cx - R, Y - R, Cx + R, Y + R, Mark, 3.f * U);
		DrawLine(Cx - R, Y + R, Cx + R, Y - R, Mark, 3.f * U);
	}
	// what the last half second added, to the right; a big hit's own damage, bigger, while it burns
	const float Recent = FMath::Max(C.Count.Windowed(Now, .45f), Burn > .02f ? C.Count.HeavyAmount : 0.f);
	if (Recent > 0.f && Since < .6f)
	{
		FLinearColor Add = Col; Add.A = A * FMath::Clamp(1.f - Since / .6f, 0.f, 1.f);
		HitsText(FString::Printf(TEXT("+%d"), FMath::Max(1, FMath::RoundToInt(Recent))), X + NumW * .5f + 8.f * U, Y - Px * .28f - Since * 20.f * U, Add, Px * .42f * (1.f + .6f * Power * Burn), 0, .2f + Burn * Power);
	}
	// the burst meter: damage inside the window against the top tier, with marks at the two lower tiers
	{
		const float Bw = FMath::Max(70.f * U, NumW * LayoutPx / Px), Bh = 4.f * U, Bx = X - Bw * .5f, By = Y + LayoutPx * .58f;
		const float Top = FMath::Max(1.f, T.Burst[2]);
		DrawRect(FLinearColor(0.f, 0.f, 0.f, .45f * A), Bx, By, Bw, Bh);
		FLinearColor Fill = HeatColor(Heat); Fill.A = .9f * A;
		DrawRect(Fill, Bx, By, Bw * FMath::Clamp(Windowed / Top, 0.f, 1.f), Bh);
		for (int32 I = 0; I < 2; ++I)
		{
			const float Tx = Bx + Bw * FMath::Clamp(T.Burst[I] / Top, 0.f, 1.f);
			DrawRect(FLinearColor(1.f, 1.f, 1.f, .55f * A), Tx - .5f * U, By - 1.f * U, 1.2f * U, Bh + 2.f * U);
		}
		if (bName && !C.Name.IsEmpty())
			HitsText(RobotNames::Shown(GetWorld(), C.Name), X, By + Bh + 11.f * U, FLinearColor(HitMute.R, HitMute.G, HitMute.B, .9f * A), 13.f * U, 1, 0.f);
	}
	// stamps: bursts and broken parts slam in above the figure, newest nearest
	float Sy = Y - LayoutPx * .78f;
	for (int32 I = C.Stamps.Num() - 1; I >= 0; --I)
	{
		const FRobotHitCallout& St = C.Stamps[I];
		const float Life = St.Kind == ERobotHitEvent::Burst ? T.CalloutTime * .75f : T.CalloutTime;
		const float Age = float(Now - St.At);
		if (Age < 0.f || Age > Life) continue;
		const float In = FMath::Clamp(Age / .05f, 0.f, 1.f), Out = FMath::Clamp((Life - Age) / .35f, 0.f, 1.f);
		const float Slam = 1.f + .9f * FMath::Exp(-Age / .07f);
		const float Shake = St.Kind == ERobotHitEvent::Burst && St.Count >= 3 ? FMath::Sin(Age * 90.f) * 2.5f * U * FMath::Exp(-Age / .25f) : 0.f;
		FLinearColor Sc = StampColor(St); Sc.A = Alpha * In * Out;
		const FString Word = FRobotLocale::Tr(FRobotHitCallouts::Headline(St.Kind, St.Count, T));
		float Sw = 0.f;
		const float SPx = 19.f * U * Slam;
		// a hot bar behind the word as it lands
		const float Flash = FMath::Exp(-Age / .18f);
		HitsText(Word, X + Shake, Sy, Sc, SPx, 1, .8f + Flash, &Sw);
		if (Flash > .02f)
		{
			FLinearColor Bar = Sc; Bar.A *= .35f * Flash;
			DrawRect(Bar, X - Sw * .5f - 8.f * U, Sy + SPx * .45f, Sw + 16.f * U, 2.f * U);
		}
		Sy -= 24.f * U;
	}
}

void ARobotDuelHUD::DrawHitCallouts(const ARobotPawn* Pilot, const FVector2D& Sight, float BannerX, const FVector2D* FixedAnchor)
{
	if (!Canvas || !GetWorld()) return;
	FRobotAnnouncer::Tick(GetWorld()); // the voice keeps going over a paused match, too
	const double Now = GetWorld()->GetRealTimeSeconds();
	const float Dt = FMath::Clamp(float(Now - HitsDrawnAt), 0.f, .1f);
	HitsDrawnAt = Now;
	if (Pilot && !FRobotHitCallouts::Find(Pilot)) return;
	FRobotHitFeed& F = FRobotHitCallouts::Feed(Pilot);
	const FRobotHitTuning T = FRobotHitTuning::Current();
	const float H = Canvas->ClipY;
	const float U = FMath::Clamp(H / 1080.f, .75f, 1.6f);

	// ---- damage counts
	F.Counters.RemoveAll([&](const FRobotHitCounter& C) { return !C.Count.IsLive(Now, T.Hold, T.Fade) && Now - C.Count.Last > T.Hold + T.Fade + T.CalloutTime; });
	for (FRobotHitCounter& C : F.Counters)
	{
		// the figure rolls up: quickly toward the total, never slower than 40 a second
		const float Gap = C.Count.Total - C.Count.Shown;
		if (Gap <= .5f) C.Count.Shown = C.Count.Total;
		else C.Count.Shown += FMath::Min(Gap, FMath::Max(Gap * (1.f - FMath::Exp(-Dt / .07f)), 40.f * Dt));
	}
	if (T.Place != ERobotCounterPlace::Off)
	{
		TArray<FRobotHitCounter*> Live;
		for (FRobotHitCounter& C : F.Counters) if (C.Count.IsLive(Now, T.Hold, T.Fade)) Live.Add(&C);
		Live.Sort([](const FRobotHitCounter& A, const FRobotHitCounter& B) { return A.Count.Last > B.Count.Last; });
		if (T.Place == ERobotCounterPlace::AboveCrosshair)
		{
			// the newest count over the crosshair; up to two more, smaller, to its sides. Names say whose is which.
			for (int32 I = 0; I < Live.Num() && I < 3; ++I)
			{
				const float Side = I == 0 ? 0.f : (I == 1 ? 1.f : -1.f);
				const FVector2D At(Sight.X + Side * 150.f * U, Sight.Y - 82.f * U);
				DrawHitCounter(*Live[I], At, I == 0 ? 1.f : .62f, I == 0 ? 1.f : .75f, true, Now, T);
			}
		}
		else
		{
			const float Margin = 70.f * U;
			for (int32 I = 0; I < Live.Num() && I < 5; ++I)
			{
				FRobotHitCounter& C = *Live[I];
				FVector2D Target = C.Anchor;
				bool bEdge = false;
				if (FixedAnchor) Target = *FixedAnchor + FVector2D(0.f, I * 90.f * U);
				else if (const ARobotPawn* V = C.Victim.Get())
				{
					// up and to the right of the hull, so the figure never covers what you shoot at
					APlayerController* PC = GetOwningPlayerController();
					FVector CamLoc; FRotator CamRot;
					if (PC) PC->GetPlayerViewPoint(CamLoc, CamRot);
					const FRotationMatrix M(CamRot);
					const FVector Spot = V->TorsoPos() + M.GetScaledAxis(EAxis::Z) * 170.f + M.GetScaledAxis(EAxis::Y) * 150.f;
					Target = HitsScreenPoint(Spot, Margin, bEdge);
				}
				if (!C.bAnchored) { C.Anchor = Target; C.bAnchored = true; }
				else C.Anchor += (Target - C.Anchor) * (1.f - FMath::Exp(-Dt * 16.f));
				DrawHitCounter(C, C.Anchor, bEdge ? .8f : 1.f, 1.f, false, Now, T);
			}
		}
	}

	// ---- banners: match moments at the top of the screen, the newest on top
	if (!T.bCallouts || FRobotVideo::Get().AnnouncerLevel < 0.f) return;
	F.Banners.RemoveAll([&](const FRobotHitCallout& B) { return Now - B.At > T.CalloutTime; });
	float By = H * .215f;
	for (int32 I = F.Banners.Num() - 1, Slot = 0; I >= 0; --I, ++Slot)
	{
		const FRobotHitCallout& B = F.Banners[I];
		const float Age = float(Now - B.At), Life = T.CalloutTime;
		if (Age < 0.f || Age > Life) continue;
		const float In = FMath::Clamp(Age / .08f, 0.f, 1.f), Out = FMath::Clamp((Life - Age) / .4f, 0.f, 1.f);
		const float Small = Slot == 0 ? 1.f : .6f;
		const float Slam = 1.f + .55f * FMath::Exp(-Age / .06f) + .05f * FMath::Sin(FMath::Min(Age, .3f) / .3f * PI) * FMath::Exp(-Age / .2f);
		const float A = In * Out * (Slot == 0 ? 1.f : .7f);
		const float Y = By - (1.f - Out) * 18.f * U;
		FLinearColor Col = BannerColor(B); Col.A = A;
		const FString Word = FRobotLocale::Tr(FRobotHitCallouts::Headline(B.Kind, B.Count, T));
		const float Px = 46.f * U * Small * Slam;
		// a dark band behind, and a bright line that sweeps out from the middle as the word lands
		DrawRect(FLinearColor(0.f, 0.f, 0.f, .26f * A), BannerX - 330.f * U * Small, Y - Px * .62f, 660.f * U * Small, Px * 1.24f + (Slot == 0 ? 44.f * U : 0.f));
		float Tw = 0.f;
		HitsText(Word, BannerX, Y, Col, Px, 1, 1.f + 1.5f * FMath::Exp(-Age / .15f), &Tw);
		const float Sweep = (Tw + 70.f * U * Small) * FMath::Clamp(Age / .18f, 0.f, 1.f);
		FLinearColor Line = Col; Line.A = A * (.45f + .55f * FMath::Exp(-Age / .4f));
		DrawRect(Line, BannerX - Sweep * .5f, Y + Px * .52f, Sweep, FMath::Max(1.5f, 3.f * U * Small));
		if (Slot == 0)
		{
			// the line under it: whom, how many, which point; then the facts that rode along
			FRobotDisplay Sub;
			switch (B.Kind)
			{
			case ERobotHitEvent::Streak: Sub = FRobotLocale::Format(TEXT("%d in a row"), B.Count); break;
			case ERobotHitEvent::HeldLine: Sub = FRobotLocale::Format(TEXT("%d attackers held off"), B.Count); break;
			case ERobotHitEvent::PointTaken: case ERobotHitEvent::PointLost: Sub = FRobotDisplay(B.Name); break;
			case ERobotHitEvent::FirstKill: case ERobotHitEvent::LastStanding:
			case ERobotHitEvent::Kill: case ERobotHitEvent::StreakEnded: case ERobotHitEvent::Payback:
				if (!B.Name.IsEmpty()) Sub = FRobotDisplay::Ready(RobotNames::Shown(GetWorld(), B.Name));
				break;
			default: if (!B.Name.IsEmpty()) Sub = FRobotDisplay::Ready(RobotNames::Shown(GetWorld(), B.Name)); break;
			}
			float Ly = Y + Px * .52f + 16.f * U;
			if (!Sub.IsEmpty())
			{
				HitsText(FRobotLocale::Shown(Sub), BannerX, Ly, FLinearColor(HitInk.R, HitInk.G, HitInk.B, .9f * A), 17.f * U, 1, 0.f);
				Ly += 22.f * U;
			}
			if (B.Extras.Num())
			{
				FString Extra;
				for (int32 E = 0; E < B.Extras.Num(); ++E)
				{
					if (E) Extra += TEXT("   +   ");
					Extra += FRobotLocale::Tr(FRobotHitCallouts::Headline(B.Extras[E], B.ExtraCounts.IsValidIndex(E) ? B.ExtraCounts[E] : 0, T));
				}
				HitsText(Extra, BannerX, Ly, FLinearColor(HitAccent.R, HitAccent.G, HitAccent.B, A), 18.f * U, 1, .4f);
			}
			By += Px + 72.f * U;
		}
		else By += Px + 16.f * U;
	}
}

void ARobotDuelHUD::HitsMatchCue(uint8 State, int32 LocalTeam, int32 WinningTeam)
{
	if (State == HitsLastState) return;
	const uint8 Prev = HitsLastState;
	HitsLastState = State;
	if (LocalTeam == INDEX_NONE || !GetWorld()) return;
	if (State == uint8(ERobotMatchState::Fight) && Prev == uint8(ERobotMatchState::Countdown)) FRobotHitCallouts::Cue(GetWorld(), ERobotHitEvent::Engage);
	if (State == uint8(ERobotMatchState::Over) && Prev == uint8(ERobotMatchState::Fight) && WinningTeam != INDEX_NONE)
		FRobotHitCallouts::Cue(GetWorld(), WinningTeam == LocalTeam ? ERobotHitEvent::Victory : ERobotHitEvent::Defeat);
}

// ------------------------------------------------------------------ the hidden developer page

void ARobotDuelHUD::HitsPreview(int32 Index)
{
	if (!GetWorld() || Index < 0 || Index >= int32(UE_ARRAY_COUNT(PreviewItems))) return;
	const FPreviewItem& Item = PreviewItems[Index];
	if (Item.Kind == ERobotHitEvent::None && Item.Share > 0.f)
	{
		// a part of 100 health, whole until this hit
		FRobotHitCallouts::PreviewHit(GetWorld(), 100.f * Item.Share, PreviewEnemy, 1.f - Item.Share, Item.Share);
		return;
	}
	if (Item.Kind == ERobotHitEvent::None)
	{
		FRobotHitCallouts::ClearPreview();
		HitsDemoStart = GetWorld()->GetRealTimeSeconds();
		HitsDemoStep = 0;
		return;
	}
	const FRobotHitTuning T = FRobotHitTuning::Current();
	const bool bPoint = Item.Kind == ERobotHitEvent::PointTaken || Item.Kind == ERobotHitEvent::PointLost;
	FRobotHitCallouts::PreviewShow(GetWorld(), Item.Kind, PreviewCount(Item, T), bPoint ? PreviewPoint : PreviewEnemy);
}

void ARobotDuelHUD::DrawHitsDev(ARobotPlayerController* PC)
{
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	const float S0 = S;
	S = FMath::Clamp(H / 1080.f, .75f, 1.4f);
	ON_SCOPE_EXIT { S = S0; };
	TGuardValue<bool> ReadableSettings(bStatusText, true);
	TGuardValue<float> FixedFont(HudTextScale, 1.f);
	const FRobotHitTuning T = FRobotHitTuning::Current();
	const double Now = GetWorld() ? GetWorld()->GetRealTimeSeconds() : 0.;
	// the counter demo feeds the preview, ten hits a second
	while (HitsDemoStart > 0. && HitsDemoStep < DemoSteps && Now - HitsDemoStart >= HitsDemoStep * DemoGap)
	{
		FRobotHitCallouts::PreviewHit(GetWorld(), DemoHit(HitsDemoStep), PreviewEnemy, DemoLeft(HitsDemoStep));
		++HitsDemoStep;
	}

	DrawRect(FLinearColor(0.f, 0.f, 0.f, .4f), 0.f, 0.f, W, H);
	const float Px = 16.f * S, Py = 16.f * S, Pw = FMath::Min(760.f * S, W * .54f), Ph = H - 32.f * S;
	Panel(Px, Py, Pw, Ph, FLinearColor(.03f, .04f, .05f, .95f), FLinearColor(HitAccent.R, HitAccent.G, HitAccent.B, .6f));
	Text(TEXT("DEVELOPER SETTINGS"), Px + 20.f * S, Py + 14.f * S, HitInk, 1.1f, 0, true, Pw - 40.f * S);
	Text(TEXT("Hidden page. Changes apply at once and are saved. Each row is also a console variable, named after its hint."), Px + 20.f * S, Py + 50.f * S, HitMute, .72f, 0, false, Pw - 40.f * S);
	const int32 N = FRobotDevSettings::RowCount();
	// Reserve the preview grid and footer too: the extra motion row must fit at 1280x720.
	const float RowH = FMath::Min(29.f * S, (Ph - 432.f * S) / float(N));
	const float Top = Py + 80.f * S, CellX = Px + 12.f * S, CellW = Pw - 24.f * S;
	const float ValueX = Px + Pw * .56f, ValueW = Pw - (ValueX - Px) - 20.f * S, Ab = 28.f * S;
	FString Hint;
	for (int32 R = 0; R < N; ++R)
	{
		const bool bRowEditable = FRobotDevSettings::CanEdit(GetWorld(), R);
		const float Y = Top + R * RowH;
		const bool bFocus = PC->HitsDevRow == R, bHot = Hovered(CellX, Y, CellW, RowH - 3.f * S);
		if (bFocus || bHot) DrawRect(FLinearColor(1.f, 1.f, 1.f, bFocus ? .07f : .035f), CellX, Y, CellW, RowH - 3.f * S);
		if (bFocus) DrawRect(HitAccent, CellX, Y, 3.f * S, RowH - 3.f * S);
		const bool bChanged = FRobotDevSettings::Changed(GetWorld(), R);
		Text(FRobotDevSettings::Label(R), CellX + 10.f * S, Y + 5.f * S, bChanged ? HitAccent : (bFocus ? HitInk : FLinearColor(.8f, .84f, .87f)), .76f, 0, false, ValueX - CellX - 20.f * S);
		for (int32 K = 0; K < 2; ++K)
		{
			const float Ax = K == 0 ? ValueX : ValueX + ValueW - Ab;
			const bool bA = bRowEditable && Hovered(Ax, Y + 2.f * S, Ab, RowH - 7.f * S);
			DrawRect(bA ? FLinearColor(.3f, .35f, .4f, .95f) : FLinearColor(.16f, .19f, .22f, .9f), Ax, Y + 2.f * S, Ab, RowH - 7.f * S);
			Text(K == 0 ? TEXT("<") : TEXT(">"), Ax + Ab * .5f, Y + 4.f * S, bRowEditable ? HitInk : HitMute * .5f, .85f, 1);
			if (bRowEditable) AddButton(Ax, Y + 2.f * S, Ab, RowH - 7.f * S, TEXT("vhits_set"), R * 2 + K);
		}
		Text(FRobotDevSettings::Value(GetWorld(), R), ValueX + ValueW * .5f, Y + 5.f * S, HitInk, .8f, 1, false, ValueW - Ab * 2.f - 8.f * S);
		if (bHot || (bFocus && Hint.IsEmpty()))
			Hint = FRobotLocale::Tr(FRobotDevSettings::Hint(GetWorld(), R)) + TEXT("   (") + FRobotDevSettings::ConsoleName(R) + TEXT(")");
	}
	float Y = Top + N * RowH + 6.f * S;
	int32 Lines = 0;
	for (const FString& Line : Wrap(FRobotDisplay::Ready(Hint), .72f, Pw - 40.f * S))
	{
		if (++Lines > 2) break;
		Text(FRobotDisplay::Ready(Line), Px + 20.f * S, Y, HitMute, .72f);
		Y += 19.f * S;
	}
	Y = Top + N * RowH + 50.f * S;
	Text(TEXT("PREVIEW: CLICK TO SEE AND HEAR"), Px + 20.f * S, Y, HitAccent, .76f);
	Y += 26.f * S;
	const int32 Cols = 4, Items = int32(UE_ARRAY_COUNT(PreviewItems));
	const float Gap = 6.f * S, Bw = (Pw - 40.f * S - Gap * (Cols - 1)) / Cols, Bh = 26.f * S;
	for (int32 I = 0; I < Items; ++I)
	{
		const FPreviewItem& Item = PreviewItems[I];
		const float Bx = Px + 20.f * S + (I % Cols) * (Bw + Gap), Byy = Y + (I / Cols) * (Bh + Gap);
		const FRobotDisplay Label = Item.Kind != ERobotHitEvent::None ? FRobotDisplay(FRobotHitCallouts::Headline(Item.Kind, PreviewCount(Item, T), T))
			: Item.Share > 0.f ? FRobotLocale::Format(TEXT("Big hit: %d%% of a part"), FMath::RoundToInt(Item.Share * 100.f))
			: FRobotDisplay(TEXT("Damage counter demo"));
		TextButton(Bx, Byy, Bw, Bh, Label, TEXT("vhits_preview"), I, FLinearColor(.14f, .17f, .2f, .95f), HitInk, .7f);
	}
	const float Fy = Py + Ph - 50.f * S, Fw = 200.f * S, Fh = 36.f * S;
	TextButton(Px + 20.f * S, Fy, Fw, Fh, TEXT("Defaults"), TEXT("vhits_defaults"), 0, FLinearColor(.14f, .16f, .19f, .95f), HitInk, .85f);
	TextButton(Px + Pw - 20.f * S - Fw, Fy, Fw, Fh, TEXT("Back (Esc)"), TEXT("vhits_close"), 0, FLinearColor(HitAccent.R, HitAccent.G, HitAccent.B, .95f), FLinearColor(.05f, .05f, .05f), .85f);

	// ---- the stage on the right: a made-up enemy and a crosshair, with the real drawing on them
	const float StageX = Px + Pw + 16.f * S, StageW = W - StageX - 16.f * S;
	if (StageW < 200.f * S) return;
	const float Cx = StageX + StageW * .5f, Cy = H * .58f;
	Outline(StageX, Py, StageW, Ph, FLinearColor(1.f, 1.f, 1.f, .12f), 1.f);
	Text(FRobotLocale::Format(TEXT("Counter: %s"), *FRobotLocale::Tr(FRobotHitTuning::Value(ERobotHitTune::CounterPlace))), StageX + 12.f * S, Py + 10.f * S, HitMute, .72f, 0, false, StageW - 24.f * S);
	// the enemy: a plain hull and head, so the over-enemy anchor has something to sit on
	const FVector2D Enemy(Cx - 30.f * S, Cy - 40.f * S);
	DrawRect(FLinearColor(.5f, .2f, .18f, .5f), Enemy.X - 46.f * S, Enemy.Y - 34.f * S, 92.f * S, 68.f * S);
	DrawRect(FLinearColor(.5f, .2f, .18f, .5f), Enemy.X - 16.f * S, Enemy.Y - 56.f * S, 32.f * S, 20.f * S);
	DrawRect(FLinearColor(.5f, .2f, .18f, .4f), Enemy.X - 40.f * S, Enemy.Y + 36.f * S, 22.f * S, 60.f * S);
	DrawRect(FLinearColor(.5f, .2f, .18f, .4f), Enemy.X + 18.f * S, Enemy.Y + 36.f * S, 22.f * S, 60.f * S);
	const FVector2D Sight(Cx - 30.f * S, Cy - 30.f * S);
	Circle(Sight.X, Sight.Y, 15.f * S, FLinearColor(1.f, 1.f, 1.f, .5f), 2.f * S);
	const FVector2D Anchor(Enemy.X + 90.f * S, Enemy.Y - 70.f * S);
	DrawHitCallouts(nullptr, Sight, Cx, &Anchor);
}
