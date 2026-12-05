#include "RobotDuelHUD.h"
#include "RobotLocale.h"
#include "RobotNames.h"
#include "Templates/Function.h"
#include "RobotWeaponReticles.h"
#include "RobotPartLockHUD.h"
#include "RobotHudLayout.h"
#include "RobotWeather.h"
#include "RobotDesertWeather.h"
#include "RobotTropicalWeather.h"
#include "RobotMarsWeather.h"
#include "RobotNet.h"
#include "RobotOnline.h"

#include "RobotPawn.h"
#include "RobotCombat.h"
#include "RobotDuelGameMode.h"
#include "RobotDuelData.h"
#include "RobotPlayerController.h"
#include "RobotWar.h"
#include "RobotArena.h"
#include "RobotVideoSettings.h"
#include "RobotModules.h"
#include "RobotWeaponRange.h"
#include "RobotBallistics.h"
#include "RobotAIController.h"
#include "RobotHitFeedback.h"
#include "RobotTargetPanel.h"
#include "RobotAimZoom.h"
#include "RobotControlHints.h"
#include "RobotCockpit.h"
#include "RobotCodex.h"
#include "RobotWeaponIcons.h"
#include "RobotHudInput.h"
#include "RobotSound.h"
#include "RobotMinimapView.h"
#include "RobotVillageScenery.h" // FRobotGround
#include "Camera/PlayerCameraManager.h"
#include "EngineUtils.h"
#include "Components/SceneComponent.h"
#include "GameFramework/PlayerState.h"
#include "Engine/Canvas.h"
#include "Misc/ScopeExit.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "HAL/IConsoleManager.h"

namespace
{
	const FLinearColor PanelFill(0.035f, 0.045f, 0.055f, 0.82f);
	const FLinearColor PanelEdge(0.35f, 0.42f, 0.48f, 0.35f);
	const FLinearColor Mute(0.68f, 0.73f, 0.77f);
	const FLinearColor Ink(0.92f, 0.94f, 0.95f);
	const FLinearColor Warn(0.95f, 0.76f, 0.19f);
	const FLinearColor Accent(0.84f, 0.62f, 0.1f);
	const FLinearColor Blue(0.29f, 0.58f, 0.85f);
	const FLinearColor Red(0.84f, 0.35f, 0.25f);

	FString Upper(const FString& In) { return In.ToUpper(); }
	int32 UsedSocketsHud(const FRobotLoadout& Lo) { int32 N = 0; for (const FString& M : Lo.Modules) if (!M.IsEmpty()) ++N; return N; }

	/** Free look in the cabin: while the pilot's head is turned away from the guns the middle of the screen is not
	 *  where they aim, so a small mark is drawn on the point they do aim at. True when it stands in for the crosshair. */
	bool DrawLookAimMark(AHUD& Hud, const ARobotPlayerController& PC, float W, float H, float S)
	{
		if (!FRobotCockpit::Looking(PC)) return false;
		const FVector At = Hud.Project(PC.AimPoint);
		if (At.Z > 0.f && At.X > 0.f && At.X < W && At.Y > 0.f && At.Y < H)
		{
			const FLinearColor Mark(1.f, 1.f, 1.f, 0.5f);
			const float Arm = 10.f * S;
			for (float Sign : { -1.f, 1.f })
			{
				Hud.DrawLine(At.X + Sign * Arm, At.Y, At.X + Sign * 3.f * S, At.Y, Mark, 2.f * S);
				Hud.DrawLine(At.X, At.Y + Sign * Arm, At.X, At.Y + Sign * 3.f * S, Mark, 2.f * S);
			}
			Hud.DrawRect(Mark, At.X - S, At.Y - S, 2.f * S, 2.f * S);
		}
		return true;
	}
}

// ------------------------------------------------------------------ helpers

FLinearColor ARobotDuelHUD::HpColor(float F)
{
	if (F <= 0.f) return FLinearColor(0.08f, 0.1f, 0.11f);
	return FLinearColor::LerpUsingHSV(FLinearColor(0.85f, 0.2f, 0.15f), FLinearColor(0.3f, 0.78f, 0.45f), FMath::Clamp(F, 0.f, 1.f));
}

void ARobotDuelHUD::Panel(float X, float Y, float W, float H, const FLinearColor& Fill, const FLinearColor& Edge)
{
	DrawRect(Fill, X, Y, W, H);
	Outline(X, Y, W, H, Edge);
	DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.05f), X, Y, W, FMath::Max(1.f, S)); // top sheen
}

void ARobotDuelHUD::Outline(float X, float Y, float W, float H, const FLinearColor& Col, float T)
{
	T *= FMath::Max(1.f, S);
	DrawRect(Col, X, Y, W, T);
	DrawRect(Col, X, Y + H - T, W, T);
	DrawRect(Col, X, Y, T, H);
	DrawRect(Col, X + W - T, Y, T, H);
}

void ARobotDuelHUD::Bar(float X, float Y, float W, float H, float Frac, const FLinearColor& Col)
{
	DrawRect(FLinearColor(0.12f, 0.15f, 0.18f, 0.95f), X, Y, W, H);
	const float F = FMath::Clamp(Frac, 0.f, 1.f);
	DrawRect(Col, X, Y, W * F, H);
	DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.18f), X, Y, W * F, FMath::Max(1.f, H * 0.3f)); // highlight
	for (int32 i = 1; i < 10; ++i) DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.35f), X + W * i / 10.f, Y, FMath::Max(1.f, S), H); // ticks
}

float ARobotDuelHUD::TextFontScale(float Scale, bool bBig)
{
	if (!bBig)
	{
		float Width = 0.f, Height = 0.f;
		GetTextSize(TEXT("Ag"), Width, Height, GEngine->GetMediumFont(), 1.f);
		const float Pixels = 20.f * FMath::Clamp(Canvas->ClipY / 1080.f, 0.85f, 1.4f) * FMath::Clamp(HudTextScale, 0.8f, 1.4f);
		return Pixels * FMath::Max(Scale, 0.82f) / (0.82f * FMath::Max(Height, 1.f));
	}
	return Scale*S*1.08f;
}

float ARobotDuelHUD::Text(const FRobotDisplay& Line, float X, float Y, const FLinearColor& Col, float Scale, int32 Align, bool bBig, float MaxW, bool bShrink)
{
	const FString Full = FRobotLocale::Shown(Line);
	// The large engine font is a bitmap and has no Cyrillic, so Russian titles use the medium font at the same scale.
	bool bUnicode = false;
	for (const TCHAR C : Full) if (C > 127) { bUnicode = true; break; }
	UFont* F = (bBig && !bUnicode) ? GEngine->GetLargeFont() : GEngine->GetMediumFont();
	float Sc = TextFontScale(Scale, bBig);
	float Tw = 0.f, Th = 0.f;
	FString Shown=Full;GetTextSize(Shown, Tw, Th, F, Sc);
	if (MaxW > 0.f && Tw > MaxW)
	{
		if (bBig || bShrink)
		{
			// A label may shrink to fit its own control. 0.72 keeps it readable; past that, the line elides and the hover tooltip has the rest.
			const float Floor = bBig ? 0.f : Sc * 0.72f;
			Sc = FMath::Max(Floor, Sc * MaxW / FMath::Max(Tw, 1.f));
			GetTextSize(Shown, Tw, Th, F, Sc);
		}
		if (!bBig && Tw > MaxW + 1.f)
		{
			int32 Lo=0,Hi=Full.Len();while(Lo<Hi){const int32 Mid=(Lo+Hi+1)/2;float TestW=0,TestH=0;GetTextSize(Full.Left(Mid)+TEXT("..."),TestW,TestH,F,Sc);if(TestW<=MaxW)Lo=Mid;else Hi=Mid-1;}Shown=Full.Left(Lo)+TEXT("...");GetTextSize(Shown,Tw,Th,F,Sc);
		}
	}
	if (Align == 1) X -= Tw * 0.5f;
	else if (Align == 2) X -= Tw;
	if(Shown!=Full && Hovered(X,Y,MaxW,Th))ItemTooltip=FRobotDisplay::Ready(Full);
	DrawText(Shown, FLinearColor(0, 0, 0, 0.75f * Col.A), X + 1.5f * S, Y + 1.5f * S, F, Sc);
	DrawText(Shown, Col, X, Y, F, Sc);
	return Th;
}

bool ARobotDuelHUD::Hovered(float X, float Y, float W, float H) const
{
	return Mouse.X >= X && Mouse.X <= X + W && Mouse.Y >= Y && Mouse.Y <= Y + H;
}

FHudButton& ARobotDuelHUD::AddButton(float X, float Y, float W, float H, FName Action, int32 Arg, bool bEnabled)
{
	FHudButton& B = Buttons.AddDefaulted_GetRef();
	B.Box = FBox2D(FVector2D(X, Y), FVector2D(X + W, Y + H));
	B.Action = Action;
	B.Arg = Arg;
	B.bEnabled = bEnabled;
	return B;
}

const FHudButton* ARobotDuelHUD::ButtonAt(const FVector2D& P) const
{
	for (int32 i = Buttons.Num() - 1; i >= 0; --i)
		if (Buttons[i].bEnabled && Buttons[i].Box.IsInside(P)) return &Buttons[i];
	return nullptr;
}

bool ARobotDuelHUD::CanvasMousePosition(FVector2D& P) const
{
	return CanvasInput.Read(GetOwningPlayerController(),P);
}

void ARobotDuelHUD::TextButton(float X, float Y, float W, float H, const FRobotDisplay& Label, FName Action, int32 Arg, const FLinearColor& Fill, const FLinearColor& TextCol, float TextScale)
{
	const bool bHot = Hovered(X, Y, W, H);
	FLinearColor F = Fill;
	if (bHot) { F = FMath::Lerp(Fill, FLinearColor::White, 0.15f); F.A = FMath::Max(Fill.A, 0.9f); }
	DrawRect(F, X, Y, W, H);
	Outline(X, Y, W, H, bHot ? FLinearColor(1.f, 1.f, 1.f, 0.6f) : FLinearColor(1.f, 1.f, 1.f, 0.12f));
	const FString Shown = FRobotLocale::Shown(Label);
	// The same inset as before: a label that already fits is drawn at the same size and place.
	const float Limit = FMath::Max(8.f, W - 8.f * S);
	float Sc = TextFontScale(TextScale), Tw = 0.f, Th = 0.f;
	GetTextSize(Shown, Tw, Th, GEngine->GetMediumFont(), Sc);
	if (Tw > Limit && Tw > 1.f)
	{
		const float Fitted = FMath::Max(Sc * 0.72f, Sc * Limit / Tw);
		GetTextSize(Shown, Tw, Th, GEngine->GetMediumFont(), Fitted);
	}
	Text(FRobotDisplay::Ready(Shown), X + W * .5f, Y + (H - Th) * .5f, TextCol, TextScale, 1, false, Limit, true);
	AddButton(X, Y, W, H, Action, Arg);
}

// ------------------------------------------------------------------ battle

ARobotPawn* ARobotDuelHUD::EnemyPanelRobot(ARobotDuelGameMode* G) const
{
	if(!G)return nullptr;
	const auto* Local=G->LocalRobot();const int32 MyTeam=Local?Local->Team:0;
	const bool Observer=G->IsWatchMode() || G->IsPlayerSpectating() || G->IsSimulationPaused() || G->State==ERobotMatchState::Over;
	if(Observer)
	{
		if(auto* Focus=G->ViewedRobot();Focus && !Focus->IsOut() && Focus->Team!=MyTeam)return Focus;
		auto* Enemy=G->TeamRobot(1-MyTeam);return Enemy && !Enemy->IsOut()?Enemy:nullptr;
	}
	const auto* PC=Cast<ARobotPlayerController>(GetOwningPlayerController());
	return PC?PC->TargetedEnemy():nullptr;
}

float ARobotDuelHUD::DrawRobotPanel(ARobotPawn* R, float X, float Y, float W)
{
	if (!R || R->Parts.Num() == 0) return Y;
	TGuardValue<float> CompactFont(HudTextScale,HudTextScale*.9f);
	TGuardValue<bool> StatusText(bStatusText, true);
	const float BodyPixels = 20.f * FMath::Clamp(Canvas->ClipY / 1080.f, .85f, 1.4f) * FMath::Clamp(HudTextScale,.8f,1.4f);
	const float Lh = FMath::CeilToFloat(BodyPixels) + 4.f * S, Pad = 8.f * S;
	const URobotModuleComponent* MC = R->ModuleComp;
	// Module readiness is available on icon hover; do not reserve an extra status row.
	TArray<FString> StatusLines;
	const float ModuleHeight = ModuleIconsHeight(*R, W - 2.f * Pad);
	const float WeaponRowHeight = FMath::Max(Lh + 4.f * S, BodyPixels + 9.f * S);
	const bool bSuperReady = R->SuperReady();
	FString SuperState = R->SuperBusy > 0.f ? FString(TEXT("active")) : bSuperReady ? FString(RobotHudInput::ShowsKeys(*this, *R) ? TEXT("READY (F)") : TEXT("ready")) : FString::Printf(TEXT("%ds"), FMath::CeilToInt(R->SuperCd));
	if (R->SuperMaxCharges() > 1) SuperState += FString::Printf(TEXT("  %d/%d"), R->SuperCharges, R->SuperMaxCharges()); // stored uses
	TArray<FString> SuperLines;if(!R->SuperId.IsEmpty())SuperLines.Add(R->SuperDef.Name+TEXT(": ")+SuperState);
	if(const auto* War=ARobotWar::Find(this))if(const float Left=War->SpawnProtectionRemaining(R);Left>0.f)
	{
		SuperLines.Add(FString::Printf(TEXT("SPAWN GUARD %ds"),FMath::CeilToInt(Left)));
	}
	const int32 Lines = 2 + SuperLines.Num() + (MC && MC->HasShield() ? 1 : 0);
	const float DollH = 112.f * S;
	const float HeaderH = FMath::Max(26.f * S, BodyPixels + 6.f * S);
	const float H = Lines * Lh + ModuleHeight + R->Weapons.Num() * WeaponRowHeight + DollH + HeaderH + 14.f * S;
	Panel(X, Y, W, H, FLinearColor(0.025f, 0.035f, 0.045f, 0.95f), PanelEdge);
	// the pilot's banner sits under the team bar, which stays the first thing read; their title follows the name
	DrawBanner(RobotBanner(*R), X, Y + 4.f * S, W, HeaderH - 2.f * S, 0.8f);
	DrawRect(R->TeamColor, X, Y, W, 4.f * S);
	float Yy = Y + 7.f * S;
	Text(FRobotDisplay::Ready(RobotPlate(*R)), X + Pad, Yy, Ink, 1.05f, 0, false, W * 0.55f);
	Text(FString::Printf(TEXT("%.0f t"), R->Stats.Mass), X + W - Pad, Yy, Mute, 0.85f, 2);
	if (const int32 Marks = R->Look().Marks) DrawMarks(Marks, X + W * 0.58f, Yy + 3.f * S, FMath::Max(8.f * S, BodyPixels * 0.7f), FLinearColor(1.f, 0.77f, 0.28f, 0.9f)); // a garage robot's record
	if (R->JamT > 0.f) Text(TEXT("JAMMED"), X + W * 0.62f, Yy, FLinearColor(0.62f, 0.85f, 1.f), 0.85f, 1);
	Yy += HeaderH;
	const float Bx = X + 68.f * S, Bw = W - 68.f * S - 49.f * S;

	// damage doll: a picture of the robot, every part painted by its health
	{
		// RobotBodyDoll.cpp: the frame as it is built, every part tinted by its health
		const float Y0 = Yy;
		DrawBodyDoll(*R, X + W * .42f, Y0 + 1.f * S, DollH - 4.f * S);
		// side readout: the weakest part, so the number you care about is always visible
		const FRobotPart* Worst = nullptr;
		static const TCHAR* DollKeys[] = { TEXT("cockpit"), TEXT("torso"), TEXT("armL"), TEXT("armR"), TEXT("legL"), TEXT("legR") };
		for (const TCHAR* K : DollKeys)
			if (const FRobotPart* P = R->Part(FName(K))) if (!P->bDetached && (!Worst || P->Hp / P->MaxHp < Worst->Hp / Worst->MaxHp)) Worst = P;
		if (Worst && Worst->Hp < Worst->MaxHp * 0.999f && !bPanelHidesExact)
		{
			const float F = Worst->bDestroyed ? 0.f : Worst->Hp / FMath::Max(1.f, Worst->MaxHp);
			Text(TEXT("Weakest"), X + W - Pad, Y0 + 10.f * S, Mute, 0.75f, 2);
			Text(Worst->Label, X + W - Pad, Y0 + 10.f * S + Lh, HpColor(F), 0.78f, 2, false, 80.f * S);
			Text(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(F * 100.f)), X + W - Pad, Y0 + 10.f * S + Lh * 2.f, HpColor(F), 0.8f, 2);
		}
		Yy += DollH;
	}
	// Armour and pilot share one row, with separate tracks underneath.
	int32 Alive = 0; for (const FArmorTile& T : R->Tiles) if (T.bAlive) ++Alive;
	const float Half=(W-2.f*Pad-10.f*S)*.5f;
	Text(R->Tiles.Num()?FString::Printf(TEXT("%s %d/%d"),*FRobotLocale::Tr(TEXT("Plates")),Alive,R->Tiles.Num()):TEXT("No plates"),X+Pad,Yy,Ink,.82f);
	if(!bPanelHidesExact)Text(FString::Printf(TEXT("%s %d"),*FRobotLocale::Tr(TEXT("Pilot")),FMath::RoundToInt(R->PilotHp)),X+W-Pad,Yy,Ink,.82f,2);
	Bar(X+Pad,Yy+Lh-4.f*S,Half,2.f*S,R->Tiles.Num()?float(Alive)/R->Tiles.Num():0.f,FLinearColor(.62f,.7f,.76f));
	if(!bPanelHidesExact)Bar(X+W-Pad-Half,Yy+Lh-4.f*S,Half,2.f*S,R->PilotHp/FMath::Max(1.f,R->PilotMax),FLinearColor(1.f,.88f,.54f));
	Yy+=Lh;
	const float Hf = R->Heat / FMath::Max(1.f, R->Stats.HeatCap);
	if (bPanelHidesExact)
	{
		// world cues only (RobotTargetPanel.h): the enemy's heat is read off its steam and glowing guns
		Text(TEXT("Heat"), X + Pad, Yy, Mute, 0.82f, 0, false, Bx - X - Pad - 4.f * S);
		Text(TEXT("watch its guns"), X + W - Pad, Yy, Mute, 0.8f, 2, false, W - (Bx - X) - Pad);
	}
	else
	{
		Text(R->bOverheated ? TEXT("OVERHEAT") : TEXT("Heat"), X + Pad, Yy, R->bOverheated ? Warn : Ink, 0.82f, 0, false, Bx - X - Pad - 4.f * S);
		Bar(Bx, Yy + 5.f * S, Bw, 9.f * S, Hf, R->bOverheated ? Warn : FLinearColor::LerpUsingHSV(FLinearColor(0.95f, 0.65f, 0.2f), FLinearColor(1.f, 0.25f, 0.1f), Hf));
		Text(FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Hf * 100.f)), X + W - Pad, Yy, Mute, 0.8f, 2);
	}
	Yy += Lh;
	// energy shield and the other active modules
	if (MC && MC->HasShield())
	{
		const bool bUp = MC->ShieldUp();
		const FLinearColor Sc = bUp ? FLinearColor(0.5f, 0.9f, 1.f) : FLinearColor(0.23f, 0.35f, 0.4f);
		Text(bUp ? TEXT("Shield") : TEXT("Rebooting"), X + Pad, Yy, bUp ? Ink : Mute, 0.82f, 0, false, Bx - X - Pad - 4.f * S);
		Bar(Bx, Yy + 5.f * S, Bw, 9.f * S, bUp ? MC->ShieldHp / FMath::Max(1.f, MC->ShieldMax) : 1.f - MC->ShieldReboot / FMath::Max(0.1f, MC->ShieldM.Reboot), Sc);
		Text(bUp ? FString::Printf(TEXT("%d"), FMath::RoundToInt(MC->ShieldHp)) : FString::Printf(TEXT("%ds"), FMath::CeilToInt(MC->ShieldReboot)), X + W - Pad, Yy, Mute, 0.8f, 2);
		Yy += Lh;
	}
	for (const FString& Line : StatusLines) { Text(Line, X + Pad, Yy, Mute, 0.82f,0,false,W-2.f*Pad); Yy += Lh; }
	DrawModuleIcons(*R, X + Pad, Yy, W - Pad * 2.f);
	Yy += ModuleHeight;
	Yy += 4.f * S;
	DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.08f), X + Pad, Yy - 3.f * S, W - Pad * 2.f, FMath::Max(1.f, S));
	// guns
	for (const FRobotWeapon& Weapon : R->Weapons)
	{
		DrawCompactWeapon(*R, Weapon, X + Pad, Yy, W - Pad * 2.f, WeaponRowHeight);
		Yy += WeaponRowHeight;
	}
	// superpower
	// Per-gun heat is separate from the shared chassis heat bar above.
	if (!SuperLines.IsEmpty())
	{
		if (bSuperReady) DrawRect(FLinearColor(Accent.R, Accent.G, Accent.B, 0.18f), X + 4.f * S, Yy - 2.f * S, W - 8.f * S, Lh * SuperLines.Num());
		for (const FString& Line : SuperLines) { const bool Spawn=Line.StartsWith(TEXT("SPAWN")) || Line.StartsWith(TEXT("+20%"));Text(Line, X + Pad, Yy,Spawn?FLinearColor(.55f,.85f,1.f):bSuperReady ? FLinearColor(1.f, 0.88f, 0.54f) : Mute, 0.82f,0,false,W-2.f*Pad); Yy += Lh; }
	}
	return Y+H;
}

void ARobotDuelHUD::DrawCombatFeed(ARobotDuelGameMode* G,int32 LocalTeam)
{
	CombatFeedMessages.Reset();
	const auto* C=URobotCombatSubsystem::Get(this);if(!C)return;
	TGuardValue<float> Layout(S,RobotHudLayout::Scale(Canvas->ClipY,UiScale));
	TGuardValue<float> Font(HudTextScale,HudTextScale*.9f);
	TArray<const FCombatLogLine*> Lines;
	for(int32 I=C->LogLines.Num()-1;I>=0 && Lines.Num()<3;--I)
	{
		const auto& L=C->LogLines[I];
		if(L.Age>=3.6f || (L.bTeamOnly && L.Team!=LocalTeam))continue;
		Lines.Add(&L);
	}
	const float Width=FMath::Min(384.f*S,Canvas->ClipX-2.f*(RobotHudLayout::ColumnWidth+24.f)*S);
	if(Width<120.f)return;
	const float X=(Canvas->ClipX-Width)*.5f;
	const float Pixels=20.f*FMath::Clamp(Canvas->ClipY/1080.f,.85f,1.4f)*FMath::Clamp(HudTextScale,.8f,1.4f);
	float Y=G && G->IsSectorControl()?126.f*S:G && G->War?24.f*S+2.f*FMath::Max(24.f*S,Pixels+4.f*S):10.f*S;
	for(int32 I=Lines.Num()-1;I>=0;--I)
	{
		const auto& L=*Lines[I];const float Alpha=FMath::Clamp((3.6f-L.Age)/.8f,0.f,1.f);
		const FString Shown = RobotNames::Line(GetWorld(), L.Text.Replace(TEXT("\n"), TEXT(" ")));
		float Tw=0,Th=0;GetTextSize(Shown,Tw,Th,GEngine->GetMediumFont(),TextFontScale(.82f));
		DrawRect(FLinearColor(.015f,.025f,.035f,.6f*Alpha),X,Y-2.f*S,Width,Th+5.f*S);
		FLinearColor Color=FMath::Lerp(L.Color,FLinearColor(1.f,1.f,1.f,L.Color.A),.3f);Color.A*=Alpha;
		Text(FRobotDisplay::Ready(Shown),X+7.f*S,Y,Color,.82f,0,false,Width-14.f*S);
		CombatFeedMessages.Add(L.Text);Y+=Th+7.f*S;
	}
}

void ARobotDuelHUD::DrawBattle(ARobotDuelGameMode* G)
{
	UpdatePartDamageFeedback(G);
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	DrawObserverMarkers(G);
	float LeftBottom=8.f,RightBottom=8.f;int32 LeftTeam=0;
	if (G->Robots.Num() >= 2)
	{
		const float OriginalScale = S;
		S = RobotHudLayout::Scale(H,UiScale);
		const float Pw = RobotHudLayout::ColumnWidth * S;
		const auto* Local=G->LocalRobot();const int32 MyTeam=Local?Local->Team:0;
		ARobotPawn* Left=G->TeamRobot(MyTeam);ARobotPawn* Right=EnemyPanelRobot(G);
		const bool Observer=G->IsWatchMode() || G->IsPlayerSpectating() || G->IsSimulationPaused() || G->State==ERobotMatchState::Over;
		if(Observer){if(auto* Focus=G->ViewedRobot();Focus && Focus->Team==MyTeam)Left=Focus;}
		else if(auto* Pilot=Cast<ARobotPawn>(GetOwningPlayerController()->GetPawn()))Left=Pilot;
		LeftBottom=DrawRobotPanel(Left,8.f*S,8.f*S,Pw);
		{
			// rules.targetPanel / rd.TargetPanel "cues": an enemy's exact heat and part numbers stay off the panel
			TGuardValue<bool> HideExact(bPanelHidesExact,Right && FRobotTargetPanel::HidesExact(FRobotTargetPanel::Mode(this),Right->Team!=MyTeam,Observer));
			RightBottom=DrawRobotPanel(Right,W-Pw-8.f*S,8.f*S,Pw);
		}
		LeftTeam=Left?Left->Team:0;
		if(!Right)
		{
			RightBottom=42.f*S;
			Panel(W-Pw-8.f*S,8.f*S,Pw,34.f*S,PanelFill,PanelEdge);
			Text(TEXT("Target an enemy"),W-Pw*.5f-8.f*S,14.f*S,Mute,.82f,1,false,Pw-16.f*S);
		}
		S = OriginalScale;
	}
	if(G->IsTeamBattle())DrawTeamTable(G,LeftBottom,RightBottom,LeftTeam);

	// floating numbers
	if (C)
		for (const FRobotFloatingText& F : C->Floaters)
		{
			const FVector P = Project(F.Pos);
			if (P.Z <= 0.f) continue;
			FLinearColor Col = F.Color; Col.A = FMath::Clamp(1.2f - F.Age, 0.f, 1.f);
			Text(F.Text, P.X, P.Y, Col, F.Size * 1.1f, 1);
		}

	DrawIncomingArcs(G); // where incoming fire comes from
	const auto* Local=G->LocalRobot();
	HitsMatchCue(uint8(G->State),Local && !G->IsWatchMode()?Local->Team:INDEX_NONE,G->WinningTeam); // "Engage!", "Victory!", "Defeat!"
	const int32 FeedTeam=Local?Local->Team:G->IsWatchMode() && G->ViewedRobot()?G->ViewedRobot()->Team:0;
	DrawSuperSignals(G->LocalRobot(),FeedTeam);
	DrawCombatFeed(G,FeedTeam);

	// crosshair
	ARobotPlayerController* PC = Cast<ARobotPlayerController>(GetOwningPlayerController());
	const bool bShop = G->War && G->War->bShopOpen;
	const bool bPilot = PC && PC->GetPawn() && !G->IsWatchMode() && !bShop && !G->IsPlayerSpectating() && !G->IsSimulationPaused() && G->State != ERobotMatchState::Over;
	if (bPilot) DrawLossNotice(Cast<ARobotPawn>(PC->GetPawn()), W, H); // your fire took out an enemy gun
	if (bPilot)
	{
		if(!DrawLookAimMark(*this,*PC,W,H,S)) // crosshair and gun marks, unless the pilot's head is turned away from the guns
		{
		const auto HitPulse=FRobotHitFeedback::Sample(FRobotHitFeedback::Signal(Cast<ARobotPawn>(PC->GetPawn())),GetWorld()->GetRealTimeSeconds());
		const FVector2D Sight=RobotPartLockHUD::AimScreen(*Canvas,*PC);
		const float Cx=Sight.X,Cy=Sight.Y,R=15.f*S*(1.f+.22f*HitPulse.Beat),Th=2.f*S*(1.f+.45f*HitPulse.Beat);
		const FLinearColor HitColor=HitPulse.Shield?FLinearColor(.35f,.9f,1.f):FLinearColor(1.f,.95f,.72f);
		const FLinearColor AimColor(1.f,1.f,1.f,.26f);
		FLinearColor Col=FMath::Lerp(AimColor,HitColor,HitPulse.Beat*.9f);Col.A*=HitPulse.Opacity;
		if(HitPulse.Opacity>.01f)
		{
		for (int32 i = 0; i < 24; ++i)
		{
			if (i % 6 == 0) continue; // gaps at the four ticks
			const float A0 = i / 24.f * 2.f * PI, A1 = (i + 1) / 24.f * 2.f * PI;
			DrawLine(Cx + FMath::Cos(A0) * R, Cy + FMath::Sin(A0) * R, Cx + FMath::Cos(A1) * R, Cy + FMath::Sin(A1) * R, Col, Th);
		}
		DrawLine(Cx - R - 9.f * S, Cy, Cx - R + 5.f * S, Cy, Col, Th);
		DrawLine(Cx + R - 5.f * S, Cy, Cx + R + 9.f * S, Cy, Col, Th);
		DrawLine(Cx, Cy - R - 9.f * S, Cx, Cy - R + 5.f * S, Col, Th);
		DrawLine(Cx, Cy + R - 5.f * S, Cx, Cy + R + 9.f * S, Col, Th);
		}
		DrawRect(AimColor, Cx - S, Cy - S, 2.f * S, 2.f * S);
		if(HitPulse.Opacity>0.f){FLinearColor Mark=HitColor;Mark.A=HitPulse.Opacity;for(float XSign:{-1.f,1.f})for(float YSign:{-1.f,1.f}){const float A=(R+6.f*S)*.7071f,B=(R+(13.f+3.f*HitPulse.Beat)*S)*.7071f;DrawLine(Cx+XSign*A,Cy+YSign*A,Cx+XSign*B,Cy+YSign*B,Mark,2.5f*S);}}
		if (!PC->AimLabel.IsEmpty()) Text(PC->AimLabel, Cx + 32.f * S, Cy + 12.f * S, FLinearColor(.92f,.95f,.97f,.9f), 0.85f);
		if(auto* Robot=Cast<ARobotPawn>(PC->GetPawn()))RobotWeaponReticles::Draw(*this,*Canvas,*Robot,*PC,S,TextFontScale(.82f));
		}

		Text(RobotControlHints::PilotDisplay(FRobotVideo::Get().bArcadeControls,G->War!=nullptr,false), W * 0.5f, H - 34.f * S, Mute, 0.82f, 1, false, W - 40.f);
		DrawHitCallouts(Cast<ARobotPawn>(PC->GetPawn()),RobotPartLockHUD::AimScreen(*Canvas,*PC),W*.5f); // damage counts, stamps and banners (RobotHitCallouts.h)
	}
	else if (!bShop)
	{
		Text(FRobotLocale::Format(TEXT("%s   |   1 blue   2 red   3 overview   4 free   5 cabin   Shift zoom   N / V robot   Tab places   M leave"), *RobotNames::Shown(GetWorld(), G->InspectionCameraLabel())), W * 0.5f, H - 34.f * S, Mute, 0.9f, 1, false, W - 40.f);
	}

	// Optical focus marks stay in HUD pixels; no stretched HUD or dark scope mask.
	if(PC && !bShop && G->State==ERobotMatchState::Fight && FRobotAimZoom::Opacity(*PC)>.02f)
	{
		const float A=FRobotAimZoom::Opacity(*PC),Cx=W*.5f,Cy=H*.5f,R=42.f*S,L=11.f*S;
		const FLinearColor Lens(.65f,.87f,1.f,A*.65f);
		for(float Xs:{-1.f,1.f})for(float Ys:{-1.f,1.f}){DrawLine(Cx+Xs*R,Cy+Ys*R,Cx+Xs*(R-L),Cy+Ys*R,Lens,1.3f*S);DrawLine(Cx+Xs*R,Cy+Ys*R,Cx+Xs*R,Cy+Ys*(R-L),Lens,1.3f*S);}
		// With several Zoom levels the step is shown beside the lens, e.g. "4.0x  2/3".
		const int32 ZoomCount=FRobotAimZoom::LevelCount(),ZoomStep=FRobotAimZoom::CycleStep(*PC);
		const FString ZoomText=FString::Printf(TEXT("%.1fx"),FRobotAimZoom::Magnification(*PC));
		Text(ZoomCount>1 && ZoomStep>0?ZoomText+FString::Printf(TEXT("  %d/%d"),ZoomStep,ZoomCount):ZoomText,Cx+51.f*S,Cy-42.f*S,Lens,.78f);
		if(!bPilot)DrawRect(Lens,Cx-S,Cy-S,2.f*S,2.f*S);
	}

	// countdown, then a short FIGHT! flash
	if (G->State == ERobotMatchState::Countdown && !(G->Perk.bOpen && !G->Perk.bWar))
	{
		const int32 N = FMath::CeilToInt(G->Countdown);
		const float Pulse = 1.f + 0.25f * FMath::Frac(G->Countdown);
		if (G->War && G->War->OpeningPurchasePhase())
		{
			if (!bShop)
			{
				Text(TEXT("PREPARE YOUR LOADOUT"), W*.5f, H*.25f, Accent, 1.3f, 1);
				Text(FString::FromInt(N), W*.5f, H*.31f, Ink, 2.f, 1, true);
				Text(FRobotLocale::Format(TEXT("%s: armory / Keep your credits to save for later"),*RobotControlHints::Key(ERobotAimBinding::Shop)), W*.5f, H*.40f, Mute, .9f, 1, false, W-40.f);
			}
		}
		else Text(FString::FromInt(N), W * 0.5f, H * 0.3f, Ink, 4.f * Pulse, 1, true);
	}
	else if (G->State == ERobotMatchState::Fight && G->MatchTime < 0.9f)
	{
		FLinearColor Col = Accent; Col.A = 1.f - G->MatchTime / 0.9f;
		Text(TEXT("FIGHT!"), W * 0.5f, H * 0.3f, Col, 3.5f + G->MatchTime, 1, true);
	}
	if (G->War) DrawWar(G, G->War);
	DrawTeamMates(G);
	if (G->Perk.bOpen && !bShop) { if(!G->Perk.bWar){ItemTooltip.Reset(); Buttons.Reset();} DrawPerks(G); }
}

TArray<FString> ARobotDuelHUD::Wrap(const FRobotDisplay& Line, float Scale, float MaxW)
{
	const FString Local = FRobotLocale::Shown(Line);
	TFunction<TArray<FString>(const FString&)> Words;
	Words = [&](const FString& Body) -> TArray<FString>
	{
		if (Body.Contains(TEXT("\n")))
		{
			TArray<FString> Paragraphs, Lines;
			Body.ParseIntoArrayLines(Paragraphs, false);
			for (const FString& Paragraph : Paragraphs)
			{
				if (Paragraph.IsEmpty()) Lines.Add(FString());
				else Lines.Append(Words(Paragraph));
			}
			return Lines;
		}
		TArray<FString> Parts, Lines;
		Body.ParseIntoArray(Parts, TEXT(" "));
		UFont* F = GEngine->GetMediumFont();
		const float Sc = TextFontScale(Scale);
		FString Cur;
		for (const FString& Wd : Parts)
		{
			const FString Try = Cur.IsEmpty() ? Wd : Cur + TEXT(" ") + Wd;
			float Tw = 0.f, Th = 0.f;
			GetTextSize(Try, Tw, Th, F, Sc);
			if (Tw > MaxW && !Cur.IsEmpty()) { Lines.Add(Cur); Cur = Wd; }
			else Cur = Try;
		}
		if (!Cur.IsEmpty()) Lines.Add(Cur);
		return Lines;
	};
	return Words(Local);
}

void ARobotDuelHUD::DrawPerks(ARobotDuelGameMode* G)
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FRobotPerkPick& P = G->Perk;
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	const int32 N = P.Ids.Num();
	if (!N) return;
	auto TypeName = [](const FString& T) { return T == TEXT("drone") ? FString(TEXT("Drone")) : T == TEXT("active") ? FString(TEXT("Active module")) : FString(TEXT("Passive module")); };
	if (!P.bWar)
	{
		// battle start: three cards in the middle of the screen
		const float Pw = 900.f * S, Ch = 250.f * S, Gap = 12.f * S;
		const float X0 = W * 0.5f - Pw * 0.5f, Y0 = H * 0.5f - 190.f * S;
		Panel(X0, Y0, Pw, 112.f * S + Ch + 20.f * S, FLinearColor(0.035f, 0.045f, 0.055f, 0.94f), PanelEdge);
		DrawRect(Warn, X0, Y0, Pw, 4.f * S);
		Text(TEXT("Pick a perk"), X0 + 20.f * S, Y0 + 14.f * S, Ink, 1.4f);
		Text(FRobotLocale::Format(TEXT("An extra module at MK%d for this battle only. Click a card or press 1, 2 or 3. No pick: your pilot starts with +%d%% health."),
			P.Mk, FMath::RoundToInt(D.Rules.Perk.SkipPilotBonus * 100.f)), X0 + 20.f * S, Y0 + 52.f * S, Mute, 0.8f, 0, false, Pw - 40.f * S);
		Bar(X0 + 20.f * S, Y0 + 84.f * S, Pw - 40.f * S, 8.f * S, P.T / FMath::Max(0.1f, P.Time), Warn);
		const float Cw = (Pw - 40.f * S - Gap * (N - 1)) / N;
		for (int32 j = 0; j < N; ++j)
		{
			const FModuleDef* M = D.Modules.Find(P.Ids[j]);
			if (!M) continue;
			const float Cx = X0 + 20.f * S + j * (Cw + Gap), Cy = Y0 + 108.f * S;
			const bool bOn = P.Picked == j, bHot = Hovered(Cx, Cy, Cw, Ch) && P.Picked < 0;
			Panel(Cx, Cy, Cw, Ch, bOn ? FLinearColor(0.1f, 0.17f, 0.13f, 0.95f) : bHot ? FLinearColor(0.12f, 0.14f, 0.16f, 0.95f) : FLinearColor(0.08f, 0.1f, 0.12f, 0.95f),
				bOn ? FLinearColor(0.3f, 0.78f, 0.45f) : bHot ? Warn : PanelEdge);
			DrawRect(FLinearColor(0.2f, 0.24f, 0.28f), Cx + 10.f * S, Cy + 10.f * S, 26.f * S, 26.f * S);
			Text(FString::FromInt(j + 1), Cx + 23.f * S, Cy + 12.f * S, Ink, 0.9f, 1);
			Text(FRobotLocale::Format(TEXT("%s  MK%d"), *FRobotLocale::Tr(M->Name), P.Mk), Cx + 46.f * S, Cy + 12.f * S, bOn ? FLinearColor(0.5f, 1.f, 0.65f) : Warn, 0.92f, 0, false, Cw - 56.f * S);
			Text(TypeName(M->Type), Cx + 12.f * S, Cy + 44.f * S, Mute, 0.75f);
			float Ly = Cy + 70.f * S;
			for (const FString& L : Wrap(M->Desc, 0.76f, Cw - 24.f * S)) { if (Ly > Cy + Ch - 22.f * S) break; Text(FRobotDisplay::Ready(L), Cx + 12.f * S, Ly, Ink, 0.76f); Ly += 20.f * S; }
			if (P.Picked < 0) AddButton(Cx, Cy, Cw, Ch, TEXT("perk"), j);
		}
		return;
	}
	// war perk round: a compact list in the bottom right; the fight goes on
	const float Pw = 440.f * S, Rh = 52.f * S;
	const float Ph = 74.f * S + N * (Rh + 6.f * S);
	const float X0 = W - Pw - 16.f * S, Y0 = H - Ph - 70.f * S;
	Panel(X0, Y0, Pw, Ph, FLinearColor(0.09f, 0.11f, 0.13f, 0.93f), PanelEdge);
	DrawRect(Warn, X0, Y0, Pw, 3.f * S);
	Text(FRobotLocale::Format(TEXT("Perk round %d: press 1, 2 or 3"), G->War ? G->War->PerkRound : 0), X0 + 12.f * S, Y0 + 10.f * S, Ink, 0.95f, 0, false, Pw - 24.f * S);
	Text(FRobotLocale::Format(TEXT("MK%d module for the rest of the war, no socket needed. Skip: +%d credits"), P.Mk, FMath::RoundToInt(D.War.PerkSkipCredits)), X0 + 12.f * S, Y0 + 36.f * S, Mute, 0.72f, 0, false, Pw - 24.f * S);
	Bar(X0 + 12.f * S, Y0 + 58.f * S, Pw - 24.f * S, 6.f * S, P.T / FMath::Max(0.1f, P.Time), Warn);
	for (int32 j = 0; j < N; ++j)
	{
		const FModuleDef* M = D.Modules.Find(P.Ids[j]);
		if (!M) continue;
		const float Cx = X0 + 12.f * S, Cy = Y0 + 72.f * S + j * (Rh + 6.f * S), Cw = Pw - 24.f * S;
		const bool bOn = P.Picked == j;
		Panel(Cx, Cy, Cw, Rh, bOn ? FLinearColor(0.1f, 0.17f, 0.13f, 0.95f) : FLinearColor(0.07f, 0.09f, 0.1f, 0.95f), bOn ? FLinearColor(0.3f, 0.78f, 0.45f) : PanelEdge);
		Text(FRobotLocale::Format(TEXT("%d   %s  MK%d"), j + 1, *FRobotLocale::Tr(M->Name), P.Mk), Cx + 10.f * S, Cy + 6.f * S, bOn ? FLinearColor(0.5f, 1.f, 0.65f) : Warn, 0.86f, 0, false, Cw - 20.f * S);
		Text(TypeName(M->Type), Cx + 10.f * S, Cy + 28.f * S, Mute, 0.72f, 0, false, Cw - 20.f * S);
		if (P.Picked < 0) AddButton(Cx, Cy, Cw, Rh, TEXT("perk"), j);
	}
}

// ------------------------------------------------------------------ results

float ARobotDuelHUD::ExperienceHeight(const ARobotDuelGameMode* G) const
{
	return G && G->Summary.bValid ? (96.f + 30.f * G->Summary.NewCodex.Num() + 22.f * (G->Summary.Mastery.Num() + G->Summary.Contracts.Num())) * S : 0.f;
}

void ARobotDuelHUD::DrawExperience(const ARobotDuelGameMode* G, float X, float Y, float Width)
{
	if (!G || !G->Summary.bValid) return;
	const FRobotMatchSummary& M = G->Summary;
	const FRewardRules& Rules = URobotDuelDataSubsystem::D(this).Rules.Rewards;
	auto Num = [](int64 N) { return FText::AsNumber(N).ToString(); };
	const float Cx = X + Width * 0.5f;
	const bool bRankUp = M.RankAfter > M.RankBefore;
	const FString RankLabel = FRobotLocale::IsRussian() ? FRobotLocale::Tr(FRobotRewards::RankName(Rules, M.RankAfter)) : Upper(FRobotRewards::RankName(Rules, M.RankAfter));
	FRobotDisplay XpLine = FRobotLocale::Format(TEXT("+%s XP"), *Num(M.Gained));
	if (bRankUp) XpLine = XpLine + FRobotLocale::Format(TEXT("   RANK UP: %s"), *RankLabel);
	Text(XpLine, Cx, Y, Warn, 1.05f, 1);
	FString Parts;
	// each label on its own: the joined line is no catalog entry, and a common word inside it is not looked up
	for (const FRobotRewardLine& L : M.Lines) Parts += FString::Printf(TEXT("%s%s %s"), Parts.IsEmpty() ? TEXT("") : TEXT("   |   "), *FRobotLocale::Tr(L.Label), *Num(L.Experience));
	Text(FRobotDisplay::Ready(Parts), Cx, Y + 30.f * S, Mute, 0.72f, 1, false, Width);
	int64 From = 0, To = 0;
	const bool bNext = FRobotRewards::RankSpan(Rules, M.RankAfter, From, To);
	const float BarY = Y + 56.f * S, BarH = 8.f * S;
	DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.1f), X, BarY, Width, BarH);
	DrawRect(Warn, X, BarY, Width * (bNext ? FMath::Clamp(float(double(M.After - From) / double(To - From)), 0.f, 1.f) : 1.f), BarH);
	Text(FRobotRewards::RankName(Rules, M.RankAfter), X, BarY + 14.f * S, Ink, 0.8f);
	Text(bNext ? FRobotLocale::Format(TEXT("%s / %s XP"), *Num(M.After), *Num(To)) : FRobotLocale::Format(TEXT("%s XP"), *Num(M.After)), Cx, BarY + 14.f * S, Mute, 0.72f, 1);
	if (bNext) Text(FRobotRewards::RankName(Rules, M.RankAfter + 1), X + Width, BarY + 14.f * S, Mute, 0.8f, 2);
	float Ly = Y + 96.f * S;
	// contract ladder and weekly contracts: what was cleared or unlocked stands out, plain progress is quiet
	for (const FString& Line : M.Contracts) { Text(Line, Cx, Ly, Line.StartsWith(TEXT("Weekly: ")) || Line.StartsWith(TEXT("and ")) || Line.StartsWith(TEXT("Next ")) ? Mute : Warn, 0.78f, 1, false, Width); Ly += 22.f * S; }
	for (const FString& Entry : M.NewCodex)
	{
		// a new fused gun, or a finished branch, with its icon
		FString Gun;
		const FString Line = FRobotCodex::Describe(URobotDuelDataSubsystem::D(this), Entry, Gun);
		const float Icon = 26.f * S; float Tw = 0.f, Th = 0.f;
		GetTextSize(Line, Tw, Th, GEngine->GetMediumFont(), TextFontScale(0.78f));
		Tw = FMath::Min(Tw, Width - Icon - 8.f * S);
		Text(Line, Cx + (Gun.IsEmpty() ? 0.f : Icon * 0.5f + 4.f * S), Ly + 3.f * S, Entry.StartsWith(TEXT("branch:")) ? Warn : Ink, 0.78f, 1, false, Width - Icon - 8.f * S);
		if (!Gun.IsEmpty()) FRobotWeaponIcons::Draw(Canvas, Gun, Cx - Tw * 0.5f - Icon * 0.5f - 4.f * S, Ly, Icon);
		Ly += 30.f * S;
	}
	for (const FString& Line : M.Mastery) { Text(Line, Cx, Ly, Ink, 0.78f, 1, false, Width); Ly += 22.f * S; }
}

void ARobotDuelHUD::DrawResults(ARobotDuelGameMode* G)
{
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.35f), 0.f, 0.f, W, H);
	const float Xp = ExperienceHeight(G);
	// issue #82, behind rules.bRematchBuild / rd.RematchBuild: the main cause of a loss in one line, and the robot the
	// rematch will give the player (offline duels against the AI only; the online host is told so)
	const FString Cause = G->LossCauseLine();
	const bool bPickRobot = G->CanChangeRematchRobot();
	const bool bOfflineOnly = !bPickRobot && G->RematchBuildEnabled() && G->IsOnlineHost();
	const float CauseH = Cause.IsEmpty() ? 0.f : 28.f * S, PickH = bPickRobot || bOfflineOnly ? 44.f * S : 0.f;
	// issue #161: one table of every pilot; on a short screen its rows squeeze rather than push the buttons off
	const float Fixed = 118.f * S + CauseH + 16.f * S + PickH + Xp + (Xp > 0.f ? 8.f * S : 0.f) + 74.f * S;
	float RowK = 1.f, TableH = MatchTableHeight(G, 1.f);
	if (TableH > 0.f && Fixed + TableH > H - 16.f * S) { RowK = FMath::Clamp((H - 16.f * S - Fixed) / TableH, 0.6f, 1.f); TableH = MatchTableHeight(G, RowK); }
	// the online host keeps the next match's seats on the right (DrawNetSlots in DrawHUD)
	const float RightEdge = G->IsOnlineHost() && ARobotNetGameState::Get(this) ? W - 444.f * S - 16.f * S : W - 16.f * S;
	const float Bw = FMath::Max(600.f * S, FMath::Min(1400.f * S, RightEdge - 16.f * S)), Bh = Fixed + TableH;
	const float Bx = FMath::Max(16.f * S, FMath::Min(W * 0.5f - Bw * 0.5f, RightEdge - Bw)), By = FMath::Max(8.f * S, H * 0.5f - Bh * 0.5f);
	const float Cx = Bx + Bw * 0.5f;
	const bool bVsAI = !G->IsWatchMode() && G->LocalRobot();
	const bool bWon = bVsAI && ((G->War || G->IsTeamBattle())?G->WinningTeam==G->LocalRobot()->Team:G->Winner == G->LocalRobot());
	const FLinearColor Band = bVsAI ? (bWon ? FLinearColor(0.3f, 0.75f, 0.45f) : FLinearColor(0.85f, 0.3f, 0.22f)) : (G->Winner ? G->Winner->TeamColor : Mute);
	Panel(Bx, By, Bw, Bh, FLinearColor(0.04f, 0.05f, 0.06f, 0.94f), PanelEdge);
	DrawRect(Band, Bx, By, Bw, 6.f * S);
	const FRobotDisplay Title = bVsAI ? FRobotDisplay(bWon ? TEXT("VICTORY") : TEXT("DEFEAT")) : G->IsTeamBattle() && G->WinningTeam>=0?FRobotDisplay(G->WinningTeam==0?TEXT("BLUE TEAM WINS"):TEXT("RED TEAM WINS")):(G->Winner?FRobotLocale::Format(TEXT("%s WINS"),*Upper(RobotNames::Shown(*G->Winner))):FRobotDisplay(TEXT("DRAW")));
	Text(Title, Cx, By + 22.f * S, Ink, 2.f, 1, true);
	const FString Clock = FString::Printf(TEXT("%d:%02d"), FMath::FloorToInt(G->MatchTime / 60.f), FMath::FloorToInt(G->MatchTime) % 60);
	Text(FRobotDisplay::Ready(RobotNames::Line(GetWorld(), G->EndReason) + TEXT("   |   ") + Clock), Cx, By + 82.f * S, Mute, 0.9f, 1, false, Bw - 48.f * S);
	if (!Cause.IsEmpty()) Text(Cause, Cx, By + 110.f * S, Warn, 0.82f, 1, false, Bw - 48.f * S);
	DrawMatchTable(G, Bx + 24.f * S, By + 118.f * S + CauseH, Bw - 48.f * S, RowK);
	bResultsTooltip = !ItemTooltip.IsEmpty();
	if (PickH > 0.f)
	{
		const float Py = By + Bh - 74.f * S - Xp - PickH + 4.f * S, Ah = 32.f * S, Aw = 44.f * S;
		if (bPickRobot)
		{
			const FLinearColor ArrowFill(0.16f, 0.19f, 0.22f, 0.95f);
			const float Px = Cx - 300.f * S, Nx = Px + 250.f * S, Nw = 310.f * S;
			Text(TEXT("Rematch robot  (Left/Right)"), Px, Py + 6.f * S, Mute, 0.82f);
			TextButton(Nx, Py, Aw, Ah, TEXT("<"), TEXT("rematchrobot"), 0, ArrowFill, Ink, 0.9f);
			Text(FRobotDisplay(G->RematchRobotName()), Nx + Nw * 0.5f, Py + 6.f * S, G->RematchRobotChanged() ? Warn : Ink, 0.85f, 1, false, Nw - Aw * 2.f - 12.f * S);
			TextButton(Nx + Nw - Aw, Py, Aw, Ah, TEXT(">"), TEXT("rematchrobot"), 1, ArrowFill, Ink, 0.9f);
		}
		else Text(TEXT("Robot change for the rematch is offline only: online, each player picks a robot in the lobby"), Cx, Py + 6.f * S, Mute, 0.78f, 1, false, Bw - 48.f * S);
	}
	const float XpW = FMath::Min(Bw - 80.f * S, 720.f * S);
	DrawExperience(G, Cx - XpW * 0.5f, By + Bh - 74.f * S - Xp, XpW); // takes the place of the old "+credits" line and the room added to the panel
	const float Btw = 250.f * S, Bth = 50.f * S, Bty = By + Bh - 70.f * S;
	// a campaign fight is fought once: Enter goes on to the run's page (StartMatch sends it there)
	TextButton(Cx - Btw - 10.f * S, Bty, Btw, Bth, G->CampaignFight != INDEX_NONE ? TEXT("Continue  (Enter)") : TEXT("Rematch  (Enter)"), TEXT("rematch"), 0, FLinearColor(Accent.R, Accent.G, Accent.B, 0.95f), FLinearColor(0.05f, 0.05f, 0.05f), 1.f);
	TextButton(Cx + 10.f * S, Bty, Btw, Bth, TEXT("Main menu  (Esc)"), TEXT("menu"), 0, FLinearColor(0.16f, 0.19f, 0.22f, 0.95f), Ink, 1.f);
}

void ARobotDuelHUD::DrawLiveTable(const ARobotDuelGameMode* G)
{
	// issue #168: Tab held in a match, the same table as the results with the places so far; rows squeeze on a short screen
	if (!G || !Canvas) return;
	const float W = Canvas->ClipX, H = Canvas->ClipY, Margin = 16.f * S, TitleH = 64.f * S, Foot = 18.f * S;
	float RowK = 1.f, TableH = MatchTableHeight(G, 1.f);
	if (TableH <= 0.f) return;
	const float Room = H - 2.f * Margin - TitleH - Foot;
	if (TableH > Room) { RowK = FMath::Clamp(Room / TableH, 0.6f, 1.f); TableH = MatchTableHeight(G, RowK); }
	const float Bw = FMath::Min(1400.f * S, W - 2.f * Margin), Bh = TitleH + TableH + Foot;
	const float Bx = W * 0.5f - Bw * 0.5f, By = FMath::Max(Margin, H * 0.5f - Bh * 0.5f);
	Panel(Bx, By, Bw, Bh, FLinearColor(0.04f, 0.05f, 0.06f, 0.9f), PanelEdge);
	DrawRect(Accent, Bx, By, Bw, 4.f * S);
	Text(TEXT("MATCH SO FAR"), W * 0.5f, By + 14.f * S, Ink, 1.3f, 1, true);
	DrawMatchTable(G, Bx + 24.f * S, By + TitleH, Bw - 48.f * S, RowK);
}

void ARobotDuelHUD::DrawLeaveAsk(const ARobotDuelGameMode* G)
{
	// issue #168: over the settings (their scale and fonts), and says what leaving costs here
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	const TCHAR* Cost = FRobotLeaveAsk::Cost(G && G->LeavingEndsCampaign(), FRobotNet::IsClient(this), G && G->IsOnlineHost());
	const FLinearColor Danger(0.85f, 0.3f, 0.22f);
	const float Pw = FMath::Min(640.f * S, W - 32.f * S), Pad = 28.f * S, LineH = 26.f * S, Bh = 46.f * S;
	const TArray<FString> Lines = Wrap(FRobotDisplay(Cost), 0.9f, Pw - 2.f * Pad);
	const float Ph = 80.f * S + Lines.Num() * LineH + 24.f * S + Bh + Pad;
	const float Px = (W - Pw) * 0.5f, Py = (H - Ph) * 0.5f;
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.5f), 0.f, 0.f, W, H);
	Panel(Px, Py, Pw, Ph, FLinearColor(0.04f, 0.05f, 0.06f, 0.98f), FLinearColor(Danger.R, Danger.G, Danger.B, 0.8f));
	DrawRect(Danger, Px, Py, Pw, 5.f * S);
	Text(TEXT("LEAVE THE MATCH?"), W * 0.5f, Py + 20.f * S, Ink, 1.4f, 1, true);
	float Y = Py + 80.f * S;
	for (const FString& Line : Lines) { Text(FRobotDisplay::Ready(Line), W * 0.5f, Y, Mute, 0.9f, 1); Y += LineH; }
	Y += 24.f * S;
	const float Bw = (Pw - 2.f * Pad - 16.f * S) * 0.5f;
	TextButton(Px + Pad, Y, Bw, Bh, TEXT("Leave  (Enter)"), TEXT("vleave"), 1, FLinearColor(0.55f, 0.18f, 0.14f, 0.95f), Ink, 0.95f);
	TextButton(Px + Pw - Pad - Bw, Y, Bw, Bh, TEXT("Stay  (Esc)"), TEXT("vleave"), 0, FLinearColor(Accent.R, Accent.G, Accent.B, 0.95f), FLinearColor(0.05f, 0.05f, 0.05f), 0.95f);
}

// ------------------------------------------------------------------ frame

void ARobotDuelHUD::DrawHUD()
{
	Super::DrawHUD();
	ON_SCOPE_EXIT { TidyRobotPins(); };
	Buttons.Reset();
	ItemTooltip.Reset();
	bResultsTooltip = false;
#if !UE_BUILD_SHIPPING
	WeaponRegions.Reset();TeamRegions.Reset();
#endif
	if (!Canvas) return;
	CanvasInput.Capture(GetOwningPlayerController(),Canvas);
	CanvasMousePosition(Mouse);
#if !UE_BUILD_SHIPPING
	if(ReviewMouse.IsSet())Mouse=ReviewMouse.GetValue();
#endif
	if (auto* Lab = ARobotWeaponRange::Find(this)) { Lab->Draw(Canvas, GetOwningPlayerController()); return; }
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	S = FMath::Clamp(H / 1080.f, 0.6f, 2.5f) * FMath::Clamp(UiScale, 0.6f, 2.5f);
	ARobotDuelGameMode* G = ARobotDuelGameMode::View(this);
	if (FRobotNet::IsClient(this) && (!G || G->State==ERobotMatchState::Menu || G->State==ERobotMatchState::Over) && URobotCombatSubsystem::Get(this) && URobotDuelDataSubsystem::Get(this) && URobotDuelDataSubsystem::Get(this)->IsLoaded())
	{
		ARobotNetGameState* GS = ARobotNetGameState::Get(this);
		if (GS) DrawNetClient(GS);
		else Text(TEXT("Connecting..."), W * 0.5f, H * 0.5f, Ink, 1.5f, 1);
		ARobotPlayerController* CPC = Cast<ARobotPlayerController>(GetOwningPlayerController());
		if (CPC && CPC->bSettingsOpen) { Buttons.Reset(); DrawSettings(nullptr, CPC); }
		else if (GS && GS->MatchState == ERobotMatchState::Over) DrawTooltipBox(); // the results table's hover text
		return;
	}
	if (!G || !URobotCombatSubsystem::Get(this) || !URobotDuelDataSubsystem::Get(this) || !URobotDuelDataSubsystem::Get(this)->IsLoaded())
	{
		Text(TEXT("Robot Duel: game data not loaded (see Output Log)"), W * 0.5f, H * 0.5f, Warn, 1.5f, 1);
		return;
	}
	if (DrawIconGallery() || DrawBodyGallery()) return;
	switch (G->State)
	{
	case ERobotMatchState::Menu: DrawMenu(G); break;
	case ERobotMatchState::Over:
		DrawBattle(G);
		if (const auto* PC = Cast<ARobotPlayerController>(GetOwningPlayerController())) { if (!PC->bInspectResults) { ItemTooltip.Reset(); Buttons.Reset(); DrawResults(G); } }
		if (G->IsOnlineHost()) if (ARobotNetGameState* GS = ARobotNetGameState::Get(this)) { const float Pw = 420.f * S; DrawNetSlots(GS, G, Canvas->ClipX - Pw - 24.f * S, 120.f * S, Pw); }
		break;
	default: DrawBattle(G); break;
	}
	ARobotPlayerController* SPC = Cast<ARobotPlayerController>(GetOwningPlayerController());
	if (SPC && SPC->bLiveTable && !SPC->bSettingsOpen && FRobotLeaveAsk::Asks(G->State))
	{
		// issue #168: Tab held; its rows explain themselves only to a visible cursor (Alt, or watching)
		const FRobotDisplay Before = ItemTooltip;
		DrawLiveTable(G);
		if (!SPC->bShowMouseCursor) ItemTooltip = Before;
	}
	if (SPC && SPC->bSettingsOpen) { Buttons.Reset(); DrawSettings(G, SPC); return; } // only the settings take clicks
	const bool bBlockingModal=(G->Perk.bOpen && !G->Perk.bWar) || (G->State==ERobotMatchState::Over && (!SPC || !SPC->bInspectResults));
	if(bBlockingModal && !bResultsTooltip)ItemTooltip.Reset(); // the results table explains its own rows and badges
	if (G->State != ERobotMatchState::Menu && !bBlockingModal && !(G->War && G->War->bShopOpen)) DrawInspectionControls(G);
	DrawTooltipBox();
}

void ARobotDuelHUD::DrawTooltipBox()
{
	if (!Canvas || ItemTooltip.IsEmpty()) return;
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	TGuardValue<bool> ReadableTooltip(bStatusText, true);
	const float Padding = 12.f;
	// The tooltip is kept as the English source and translated here, where the robots' names in it are known.
	// The box stays the original width. Its row height follows the measured glyphs, so a taller font does not clip.
	const FRobotDisplay TooltipText = ItemTooltip.bReady ? ItemTooltip : FRobotDisplay::Ready(RobotNames::Tooltip(GetWorld(), ItemTooltip.Text));
	const float Width = FMath::Min(420.f, W - 32.f);
	const auto Lines = Wrap(TooltipText, 0.82f, FMath::Max(40.f, Width - Padding * 2.f));
	UFont* TipFont = GEngine->GetMediumFont();
	const float TipScale = TextFontScale(0.82f);
	float LineH = 0.f;
	for (const FString& Line : Lines)
	{
		float Lw = 0.f, Lh = 0.f;
		GetTextSize(Line, Lw, Lh, TipFont, TipScale);
		LineH = FMath::Max(LineH, Lh);
	}
	if (LineH < 1.f) LineH = 16.f;
	const float RowHeight = LineH + 4.f;
	const float Height = FMath::Max(1, Lines.Num()) * RowHeight + Padding * 2.f;
	const float X = FMath::Clamp(float(Mouse.X + 18.f), 8.f, FMath::Max(8.f, W - Width - 8.f)), Y = FMath::Clamp(float(Mouse.Y + 20.f), 8.f, FMath::Max(8.f, H - Height - 8.f));
	Panel(X, Y, Width, Height, FLinearColor(0.025f, 0.035f, 0.045f, 0.98f), PanelEdge);
	float Ty = Y + Padding;
	for (const FString& Line : Lines) { Text(FRobotDisplay::Ready(Line), X + Padding, Ty, Ink, 0.82f); Ty += RowHeight; }
}

void ARobotDuelHUD::DrawSettings(ARobotDuelGameMode* G, ARobotPlayerController* PC)
{
	if (PC->bHitsDevOpen) { DrawHitsDev(PC); return; }
	if (PC->bAimSettingsOpen) { DrawAimSettings(G, PC); return; }
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	const int32 N = FRobotVideo::MainRowCount();
	const float RowH = 41.f;
	const float Pw0 = 1040.f, Ph0 = 1177.f; // 1136 for 23 rows, one row more for Zoom levels
	const float S0 = S;
	S = FMath::Min(FMath::Clamp(H / 1080.f, 0.85f, 1.4f), FMath::Min(W / (Pw0 + 40.f), H / (Ph0 + 40.f)));
	ON_SCOPE_EXIT { S = S0; };
	TGuardValue<bool> ReadableSettings(bStatusText, true);
	TGuardValue<float> FixedSettingsFont(HudTextScale, 1.f);
	DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.45f), 0.f, 0.f, W, H);
	const float Pw = Pw0 * S, Ph = Ph0 * S, Px = (W - Pw) * 0.5f, Py = (H - Ph) * 0.5f;
	Panel(Px, Py, Pw, Ph, FLinearColor(0.03f, 0.04f, 0.05f, 0.94f), FLinearColor(Accent.R, Accent.G, Accent.B, 0.6f));
	Text(TEXT("SETTINGS"), Px + 24.f * S, Py + 16.f * S, Ink, 1.5f, 0, true);
	Text(!G || G->State == ERobotMatchState::Menu || FRobotNet::IsOnline(this) ? TEXT("Changes apply at once and are saved") : TEXT("Match paused. Changes apply at once and are saved"), Px + Pw - 24.f * S, Py + 26.f * S, Mute, 0.75f, 2);

	// grey ramp for setting brightness and gamma: the two darkest steps should be just told apart
	const int32 Steps = 12;
	const float Rx = Px + 24.f * S, Ry = Py + 66.f * S, Rw = Pw - 48.f * S, Rh = 26.f * S;
	for (int32 i = 0; i < Steps; ++i)
	{
		const float L = FMath::Pow(float(i) / (Steps - 1), 2.2f); // perceptual steps
		DrawRect(FLinearColor(L, L, L, 1.f), Rx + Rw * i / Steps, Ry, Rw / Steps + 1.f, Rh);
	}
	Text(TEXT("Set brightness and gamma so the two darkest squares are just different and the scene looks right to you"), Px + Pw * 0.5f, Ry + Rh + 4.f * S, Mute, 0.7f, 1, false, Rw);

	const float Top = Py + 160.f * S, ColumnW = (Pw - 60.f * S) * 0.5f, Ab = 34.f * S;
	Text(TEXT("PICTURE"), Px + 28.f * S, Top - 28.f * S, Accent, 0.82f);
	Text(TEXT("DISPLAY"), Px + Pw * 0.5f + 12.f * S, Top - 28.f * S, Accent, 0.82f);
	const float InterfaceY = Top + 6.f * RowH * S + 38.f * S;
	Text(TEXT("INTERFACE, CONTROLS AND SOUND"), Px + 28.f * S, InterfaceY - 30.f * S, Accent, 0.82f);
	FString HintText;
	const bool BindingCapture = PC->bRebindingPartLock;
	for (int32 r = 0; r < N; ++r)
	{
		const ERobotVideoRow Row = ERobotVideoRow(r);
		const bool bDisplay = r >= int32(ERobotVideoRow::Quality) && r < int32(ERobotVideoRow::UiSize);
		const bool bInterface = r >= int32(ERobotVideoRow::UiSize);
		const float CellX = bDisplay ? Px + Pw * 0.5f + 8.f * S : Px + 20.f * S;
		const float CellW = bInterface ? Pw - 40.f * S : ColumnW;
		const float Y = bInterface ? InterfaceY + (r - int32(ERobotVideoRow::UiSize)) * RowH * S : Top + (bDisplay ? r - int32(ERobotVideoRow::Quality) : r) * RowH * S;
		const float Lx = CellX + 8.f * S, Vx = CellX + CellW * (bInterface ? 0.57f : 0.51f), Vw = CellX + CellW - Vx - 8.f * S;
		const bool bFocus = PC->SettingsRow == r;
		const bool bHot = Hovered(CellX, Y, CellW, (RowH - 4.f) * S);
		if (bFocus || bHot) DrawRect(FLinearColor(1.f, 1.f, 1.f, bFocus ? 0.07f : 0.035f), CellX, Y, CellW, (RowH - 4.f) * S);
		if (bFocus) DrawRect(Accent, CellX, Y, 4.f * S, (RowH - 4.f) * S);
		Text(FRobotVideo::RowName(Row), Lx, Y + 8.f * S, bFocus ? Ink : FLinearColor(0.8f, 0.84f, 0.87f), 0.82f, 0, false, Vx - Lx - 10.f * S);
		float ValueW = Vw;
		if (Row == ERobotVideoRow::PartLock)
		{
			const float ConfigureW = 156.f*S;
			ValueW -= ConfigureW + 12.f*S;
			TextButton(Vx+ValueW+12.f*S,Y+3.f*S,ConfigureW,30.f*S,TEXT("Configure..."),TEXT("vaim_open"),0,FLinearColor(.16f,.23f,.28f,.95f),Ink,.82f);
		}
		for (int32 k = 0; k < 2; ++k)
		{
			const float Ax = k == 0 ? Vx : Vx + ValueW - Ab;
			const bool bA = !BindingCapture && Hovered(Ax, Y + 3.f * S, Ab, 30.f * S);
			DrawRect(bA ? FLinearColor(0.3f, 0.35f, 0.4f, 0.95f) : FLinearColor(0.16f, 0.19f, 0.22f, 0.9f), Ax, Y + 3.f * S, Ab, 30.f * S);
			Text(k == 0 ? TEXT("<") : TEXT(">"), Ax + Ab * 0.5f, Y + 7.f * S, Ink, 1.f, 1);
			if (!BindingCapture) AddButton(Ax, Y + 3.f * S, Ab, 30.f * S, TEXT("vset"), r * 2 + k);
		}
		Text(FRobotVideo::RowValue(Row), Vx + ValueW * 0.5f, Y + 8.f * S, Ink, 0.95f, 1, false, ValueW - Ab * 2.f - 8.f * S);
		if (bHot || (bFocus && HintText.IsEmpty())) HintText = FRobotVideo::RowHint(Row);
	}
	float HintY = InterfaceY + float(N - int32(ERobotVideoRow::UiSize)) * RowH * S + 12.f * S;
	int32 HintLines=0;
	for (const FString& Line : Wrap(HintText, 0.82f, Pw - 56.f * S)) { if (++HintLines>3) break; Text(FRobotDisplay::Ready(Line), Px + 28.f * S, HintY, Mute, 0.82f); HintY += 22.f * S; }
	{
		TGuardValue<float> PreviewSize(HudTextScale, FRobotVideo::Get().HudTextScale);
		Text(TEXT("Text preview: Pilot 100   Gun heat 25%   Autocannon MK2"), Px + Pw * 0.5f, Py + Ph - 106.f * S, Ink, 0.82f, 1, false, Pw - 48.f * S);
	}

	// buttons
	const float By = Py + Ph - 58.f * S, Bh = 42.f * S, Bw = 190.f * S;
	TextButton(Px + 24.f * S, By, Bw, Bh, TEXT("Defaults"), TEXT("vdefaults"), 0, FLinearColor(0.14f, 0.16f, 0.19f, 0.95f), Ink, 0.9f);
	if (G && G->State != ERobotMatchState::Menu)
	{
		// issue #168: a match in progress is left only after a question; a finished one goes straight to the menu
		TextButton(Px + Pw * 0.5f - Bw * 0.5f, By, Bw, Bh, FRobotLeaveAsk::Asks(G->State) ? TEXT("Leave match") : TEXT("Main menu"), TEXT("vmenu"), 0, FLinearColor(0.14f, 0.16f, 0.19f, 0.95f), Ink, 0.9f);
	}
	TextButton(Px + Pw - 24.f * S - Bw, By, Bw, Bh, TEXT("Close  (Esc)"), TEXT("vclose"), 0, FLinearColor(Accent.R, Accent.G, Accent.B, 0.95f), FLinearColor(0.05f, 0.05f, 0.05f), 0.95f);
	if (PC->LeaveAsk.bOpen) { Buttons.Reset(); DrawLeaveAsk(G); } // only its two buttons take clicks
}

void ARobotDuelHUD::DrawAimSettings(ARobotDuelGameMode* G, ARobotPlayerController* PC)
{
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	// Room for the mode row, every binding, the three sliders and four lines of help.
	const float Pw0 = 1040.f, Ph0 = 1136.f + 48.f * float(FRobotVideo::AimRowCount() - 15), OldS = S;
	S = FMath::Min(FMath::Clamp(H/1080.f,.85f,1.4f),FMath::Min(W/(Pw0+40.f),H/(Ph0+40.f)));
	ON_SCOPE_EXIT { S = OldS; };
	TGuardValue<bool> ReadableSettings(bStatusText,true);
	TGuardValue<float> FixedSettingsFont(HudTextScale,1.f);
	DrawRect(FLinearColor(0.f,0.f,0.f,.45f),0.f,0.f,W,H);
	const float Pw=Pw0*S, Ph=Ph0*S, Px=(W-Pw)*.5f, Py=(H-Ph)*.5f;
	Panel(Px,Py,Pw,Ph,FLinearColor(.03f,.04f,.05f,.96f),FLinearColor(Accent.R,Accent.G,Accent.B,.6f));
	Text(TEXT("AUTO AIM AND CONTROLS"),Px+24.f*S,Py+20.f*S,Ink,1.35f,0,true);
	Text(TEXT("Click a key to reassign it. Changes are saved immediately."),Px+28.f*S,Py+70.f*S,Mute,.82f,0,false,Pw-56.f*S);
	const float RowH=48.f*S, Top=Py+122.f*S, CellX=Px+20.f*S, CellW=Pw-40.f*S;
	const float ValueX=Px+590.f*S, ValueW=Pw-618.f*S, ArrowW=38.f*S;
	const bool Capturing=PC->bRebindingPartLock;
	FString Hint;
	for(int32 Row=0;Row<FRobotVideo::AimRowCount();++Row)
	{
		const float Y=Top+Row*RowH;
		const bool Focus=PC->AimSettingsRow==Row, Hot=Hovered(CellX,Y,CellW,RowH-5.f*S);
		ERobotAimBinding Binding=ERobotAimBinding::Activate;
		const bool KeyRow=FRobotVideo::AimRowBinding(Row,Binding);
		const ERobotVideoRow Setting=FRobotVideo::AimRowSetting(Row);
		const FString Label=KeyRow ? FRobotVideo::BindingName(Binding) : FRobotVideo::RowName(Setting);
		if(Focus||Hot) DrawRect(FLinearColor(1.f,1.f,1.f,Focus?.07f:.035f),CellX,Y,CellW,RowH-5.f*S);
		if(Focus) DrawRect(Accent,CellX,Y,4.f*S,RowH-5.f*S);
		Text(Label,CellX+8.f*S,Y+11.f*S,Focus?Ink:FLinearColor(.8f,.84f,.87f),.86f,0,false,ValueX-CellX-24.f*S);
		if(KeyRow)
		{
			const bool Listening=Capturing && PC->PartLockRebindAction==int32(Binding);
			const FString Value=Listening ? (FRobotVideo::IsOptionalBinding(Binding) ? TEXT("Press a key... Backspace clears") : TEXT("Press a key... Esc cancels"))
				: FRobotVideo::BindingValue(Binding);
			DrawRect(Listening?FLinearColor(.12f,.30f,.35f,.98f):FLinearColor(.16f,.19f,.22f,.9f),ValueX,Y+4.f*S,ValueW,36.f*S);
			Text(Value,ValueX+ValueW*.5f,Y+11.f*S,Listening?Accent:Ink,.92f,1,false,ValueW-16.f*S);
			if(!Capturing) AddButton(ValueX,Y+4.f*S,ValueW,36.f*S,TEXT("vbind_partlock"),int32(Binding));
		}
		else
		{
			for(int32 Side=0;Side<2;++Side)
			{
				const float X=Side==0?ValueX:ValueX+ValueW-ArrowW;
				const bool Hover=!Capturing && Hovered(X,Y+4.f*S,ArrowW,36.f*S);
				DrawRect(Hover?FLinearColor(.3f,.35f,.4f,.95f):FLinearColor(.16f,.19f,.22f,.9f),X,Y+4.f*S,ArrowW,36.f*S);
				Text(Side==0?TEXT("<"):TEXT(">"),X+ArrowW*.5f,Y+10.f*S,Ink,1.f,1);
				if(!Capturing) AddButton(X,Y+4.f*S,ArrowW,36.f*S,TEXT("vset"),int32(Setting)*2+Side);
			}
			Text(FRobotVideo::RowValue(Setting),ValueX+ValueW*.5f,Y+11.f*S,Ink,.95f,1,false,ValueW-ArrowW*2.f-12.f*S);
		}
		if(Hot || (Focus&&Hint.IsEmpty())) Hint=KeyRow ? FRobotVideo::BindingHint(Binding) : FRobotVideo::RowHint(Setting);
	}
	if(Capturing) Hint=PC->PartLockBindMessage.IsEmpty() ? TEXT("Press an unused key or a mouse side button. Escape cancels. Movement, firing and menu keys stay reserved.") : PC->PartLockBindMessage;
	else if(!PC->PartLockBindMessage.IsEmpty()) Hint=PC->PartLockBindMessage;
	float HintY=Top+FRobotVideo::AimRowCount()*RowH+22.f*S;
	int32 Lines=0;
	for(const FString& Line:Wrap(Hint,.86f,Pw-56.f*S))
	{
		if(++Lines>4) break;
		Text(FRobotDisplay::Ready(Line),Px+28.f*S,HintY,Mute,.86f);
		HintY+=24.f*S;
	}
	const float By=Py+Ph-62.f*S, Bw=250.f*S, Bh=42.f*S, Bx=Px+Pw-24.f*S-Bw;
	if(!Capturing) TextButton(Bx,By,Bw,Bh,TEXT("Back (Esc)"),TEXT("vaim_close"),0,FLinearColor(Accent.R,Accent.G,Accent.B,.95f),FLinearColor(.05f,.05f,.05f),.9f);
	else
	{
		DrawRect(FLinearColor(.16f,.19f,.22f,.9f),Bx,By,Bw,Bh);
		Text(TEXT("Esc cancels key change"),Bx+Bw*.5f,By+11.f*S,Mute,.82f,1,false,Bw-16.f*S);
	}
}

void ARobotDuelHUD::DrawInspectionControls(ARobotDuelGameMode* G)
{
	const float OldScale = S;
	S = FMath::Min(S, Canvas->ClipX / 710.f);
	ON_SCOPE_EXIT { S = OldScale; };
	const float W = 560.f * S, X = (Canvas->ClipX - W) * 0.5f;
	float Y = Canvas->ClipY - (G->War ? 258.f : 208.f) * S;
	const bool bPaused = G->IsSimulationPaused();
	const bool bOnline = FRobotNet::IsOnline(this);
	const bool bInspect = G->IsWatchMode() || G->IsPlayerSpectating() || bPaused || G->State == ERobotMatchState::Over;
	// A pilot in the fight has no camera to choose: the camera panel is for spectators, the respawn wait, a pause and the results.
	if (!bInspect) return;
	const auto* PC = Cast<ARobotPlayerController>(PlayerOwner);
	if (PC && !PC->bInspectionControlsVisible)
	{
		const float Width = 220.f * S;
		TextButton((Canvas->ClipX - Width) * 0.5f, Y + 110.f * S, Width, 32.f * S,
			bPaused ? TEXT("PAUSED - Controls [H]") : TEXT("Camera & speed [H]"), TEXT("controls"), 0, PanelFill, bPaused ? Warn : Ink, 0.86f);
		return;
	}
	// Expanded controls must clear the shallow teammate strip at short resolutions.
	if(Canvas->ClipY<900.f && (G->War || G->IsTeamBattle()))Y=FMath::Min(Y,Canvas->ClipY-310.f*S);
	Panel(X, Y, W, 142.f * S, PanelFill, bPaused ? Warn : PanelEdge);
	const bool bCabin = PC && FRobotCockpit::Watching(*PC); // a spectator in the seat of the robot they follow
	Text(bCabin ? FRobotLocale::Format(TEXT("Cabin: %s"), *RobotNames::Shown(GetWorld(), G->InspectionCameraLabel()))
		: bInspect ? FRobotLocale::Format(TEXT("Camera: %s"), *RobotNames::Shown(GetWorld(), G->InspectionCameraLabel())) : FRobotDisplay(TEXT("Pilot camera")), X + 12.f * S, Y + 8.f * S, Ink, 0.85f, 0, false, 295.f * S);
	Text(bOnline?FRobotDisplay(TEXT("ONLINE 1x")):bPaused ? FRobotDisplay(TEXT("PAUSED")) : FRobotLocale::Format(TEXT("%.2gx SPEED"), G->SimulationSpeed), X + W - 91.f * S, Y + 8.f * S, bPaused ? Warn : Ink, 0.85f, 2);
	TextButton(X + W - 79.f * S, Y + 5.f * S, 67.f * S, 21.f * S, TEXT("[H]"), TEXT("controls"), 0, FLinearColor(0.12f, 0.15f, 0.18f, 0.95f), Ink, 0.75f);
	float Bx = X + 12.f * S;
	if (bInspect)
	{
		const TCHAR* Labels[] = { TEXT("1 Blue"), TEXT("2 Red"), TEXT("3 All"), TEXT("4 Free"), TEXT("5 Cabin"), TEXT("< Prev"), TEXT("Next >") };
		const ERobotWatchCam Modes[] = { ERobotWatchCam::FollowBlue, ERobotWatchCam::FollowRed, ERobotWatchCam::Overview, ERobotWatchCam::Free };
		for (int32 I = 0; I < 7; ++I)
		{
			const float Bw = (I < 5 ? 74.f : 62.f) * S;
			const bool bSelected = I < 4 ? G->WatchCam == Modes[I] : I == 4 ? bCabin : G->WatchCam == ERobotWatchCam::FollowRobot;
			const FName Action = I < 4 ? FName(TEXT("camera")) : I == 4 ? FName(TEXT("watchcabin")) : FName(TEXT("robotcamera"));
			TextButton(Bx, Y + 30.f * S, Bw, 30.f * S, Labels[I], Action, I < 4 ? int32(Modes[I]) : I == 4 ? 0 : (I == 5 ? -1 : 1), bSelected ? FLinearColor(0.19f, 0.31f, 0.4f, 0.95f) : FLinearColor(0.12f, 0.15f, 0.18f, 0.95f), Ink, 0.82f);
			if (I == 4 && G->State != ERobotMatchState::Countdown && G->State != ERobotMatchState::Fight) Buttons.Last().bEnabled = false; // the results are watched from outside
			Bx += Bw + 6.f * S;
		}
	}
	else Text(bOnline?TEXT("Online runs at 1x. Hold Alt to inspect the HUD."):TEXT("Pause to inspect robots. Hold Alt to click these controls."), Bx, Y + 36.f * S, Mute, 0.82f, 0, false, W - 24.f * S);
	Bx = X + 12.f * S;
	TextButton(Bx, Y + 66.f * S, 112.f * S, 32.f * S, bOnline?TEXT("Online 1x"):bPaused ? TEXT("Resume [P]") : TEXT("Pause [P]"), TEXT("pause"), 0, bPaused ? FLinearColor(Warn.R, Warn.G, Warn.B, 0.95f) : FLinearColor(0.16f, 0.19f, 0.22f, 0.95f), bPaused ? FLinearColor::Black : Ink, 0.85f);
	if(bOnline)Buttons.Last().bEnabled=false;
	Bx += 118.f * S;
	const auto Speeds = ARobotDuelGameMode::SimulationSpeeds();
	for (int32 I = 0; I < Speeds.Num(); ++I)
	{
		const bool bSelected = !bPaused && FMath::IsNearlyEqual(G->SimulationSpeed, Speeds[I]);
		FString SpeedLabel=FString::Printf(TEXT("%.2gx"),Speeds[I]);if(SpeedLabel.StartsWith(TEXT("0.")))SpeedLabel.RightChopInline(1);
		TextButton(Bx, Y + 66.f * S, 64.f * S, 32.f * S, SpeedLabel, TEXT("speed"), I, bSelected ? FLinearColor(Warn.R, Warn.G, Warn.B, 0.95f) : FLinearColor(0.16f, 0.19f, 0.22f, 0.95f), bSelected ? FLinearColor::Black : Ink, 0.85f);
		if(bOnline)Buttons.Last().bEnabled=false;
		Bx += 70.f * S;
	}
	const bool bFree = bInspect && G->WatchCam == ERobotWatchCam::Free;
	Text(bCabin ? TEXT("RMB look round  N / V other robot  5 back outside") : bFree ? TEXT("RMB look  WASD/QE move  Ctrl boost") : TEXT("RMB orbit  Wheel distance  Shift zoom"), X + W * 0.5f, Y + 112.f * S, Mute, 0.82f, 1, false, W - 20.f * S);
}

// ------------------------------------------------------------------ salvage war

namespace
{
	FString WarClock(float S) { const int32 I=FMath::Max(0,FMath::FloorToInt(S));return I>=3600?FString::Printf(TEXT("%d:%02d:%02d"),I/3600,(I/60)%60,I%60):FString::Printf(TEXT("%d:%02d"),I/60,I%60); }
	FString SlotShort(const FString& Slot)
	{
		if (Slot == TEXT("armL")) return TEXT("L");
		if (Slot == TEXT("armR")) return TEXT("R");
		if (Slot == TEXT("shoulderL")) return TEXT("LS");
		if (Slot == TEXT("shoulderR")) return TEXT("RS");
		return Slot;
	}
	FString SlotLong(const FString& Slot)
	{
		if (Slot == TEXT("armL")) return TEXT("left hand");
		if (Slot == TEXT("armR")) return TEXT("right hand");
		if (Slot == TEXT("shoulderL")) return TEXT("left shoulder");
		if (Slot == TEXT("shoulderR")) return TEXT("right shoulder");
		return Slot;
	}
	float GunDps(const FWeaponDef& W) { return W.Damage * W.Pellets * W.Salvo * W.FireRate; }
}

void ARobotDuelHUD::Circle(float Cx, float Cy, float R, const FLinearColor& Col, float Thick, int32 Segs)
{
	for (int32 i = 0; i < Segs; ++i)
	{
		const float A0 = i / float(Segs) * 2.f * PI, A1 = (i + 1) / float(Segs) * 2.f * PI;
		DrawLine(Cx + FMath::Cos(A0) * R, Cy + FMath::Sin(A0) * R, Cx + FMath::Cos(A1) * R, Cy + FMath::Sin(A1) * R, Col, Thick);
	}
}

void ARobotDuelHUD::DrawSuperSignals(ARobotPawn* Pilot, int32 ViewTeam)
{
	UWorld* World = GetWorld();
	if (!Canvas || !World) return;
	const float Now = World->GetRealTimeSeconds();
	// enemies a Spotter revealed to this team: a diamond over each, seen through walls; red while marked for extra damage
	for (TActorIterator<ARobotPawn> It(World); It; ++It)
	{
		ARobotPawn* O = *It;
		if (!O || O->Parts.Num() == 0 || O->IsOut() || O->SpotT <= 0.f || O->Team == ViewTeam) continue;
		const FVector P = Project(O->TorsoPos() + FVector(0.f, 0.f, 60.f));
		if (P.Z <= 0.f) continue;
		const bool bMarked = O->MarkT > 0.f;
		const float Pulse = 0.75f + 0.25f * FMath::Sin(Now * 7.f);
		const FLinearColor Col = bMarked ? FLinearColor(1.f, 0.3f, 0.22f, Pulse) : FLinearColor(1.f, 0.62f, 0.4f, 0.8f * Pulse);
		const float Size = (bMarked ? 26.f : 20.f) * S;
		Circle(P.X, P.Y, Size, Col, 2.f * S, 4);
		Text(bMarked ? TEXT("Marked") : TEXT("Spotted"), P.X, P.Y - Size - 22.f * S, Col, 0.7f, 1);
	}

	// the power of the robot being flown came ready: a ring round the crosshair and a beep
	if (!Pilot || Pilot->SuperId.IsEmpty() || Pilot->IsOut()) { SuperSignalRobot.Reset(); return; }
	const int32 Stock = Pilot->SuperMaxCharges() > 1 ? Pilot->SuperCharges : (Pilot->SuperCd <= 0.f ? 1 : 0);
	if (SuperSignalRobot.Get() != Pilot) SuperSignalRobot = Pilot;
	else if (Stock > SuperSignalStock)
	{
		SuperSignalAt = Now;
		FRobotNetMute ForThisScreenOnly; // a host's HUD must not send its beep to the other players
		FRobotSound::Play(this, TEXT("ui_beep"), Pilot->TorsoPos(), 0.8f, 60.f, 0.f, true);
	}
	SuperSignalStock = Stock;
	const float Age = Now - SuperSignalAt;
	if (Age < 0.f || Age >= 1.4f) return;
	const float Alpha = FMath::Clamp(1.4f - Age, 0.f, 1.f);
	const float Cx = Canvas->ClipX * 0.5f, Cy = Canvas->ClipY * 0.5f;
	Circle(Cx, Cy, (30.f + Age * 60.f) * S, FLinearColor(1.f, 0.88f, 0.54f, Alpha * 0.8f), 2.f * S);
	Text(Pilot->SuperDef.Name + TEXT(": READY (F)"), Cx, Cy + 58.f * S, FLinearColor(1.f, 0.88f, 0.54f, Alpha), 0.95f, 1);
}

void ARobotDuelHUD::DrawWar(ARobotDuelGameMode* G, ARobotWar* War)
{
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	const int32 LocalIdx=War->LocalEconomyIndex();
	ARobotPawn* A = War->Commander(LocalIdx>=0?LocalIdx:0);
	const FLinearColor Ca=Blue,Cb=Red;

	// Sector Control owns the score strip and persistent objective badges.
	if(G->IsSectorControl())DrawObjectives(G,War);
	else
	{
	TGuardValue<float> Layout(S,RobotHudLayout::Scale(H,UiScale));
	TGuardValue<float> Font(HudTextScale,HudTextScale*.9f);
	TGuardValue<bool> ReadableScore(bStatusText,true);
	const float Bw=444.f*S,Bx=(W-Bw)*.5f,By=8.f*S;
	const float Pixels=20.f*FMath::Clamp(H/1080.f,.85f,1.4f)*FMath::Clamp(HudTextScale,.8f,1.4f);
	const float Rh=FMath::Max(24.f*S,Pixels+4.f*S);
	Panel(Bx,By,Bw,2.f*Rh+8.f*S,PanelFill,PanelEdge);
	Text(FRobotLocale::Format(TEXT("Goal %d"),War->KillTarget()),Bx+8.f*S,By+4.f*S,Mute,.82f,0,false,130.f*S);
	Text(FString::Printf(TEXT("%d : %d"),War->Sides[0].Kills,War->Sides[1].Kills),W*.5f,By+4.f*S,Ink,.9f,1,false,150.f*S);
	Text(WarClock(War->TimeLimit()-War->T),Bx+Bw-8.f*S,By+4.f*S,Mute,.82f,2,false,110.f*S);
	if(LocalIdx<0 || War->bWatch)
	{
		Text(FRobotLocale::Format(TEXT("%d cr +%.0f/s"),FMath::FloorToInt(War->Sides[0].Credits),War->Sides[0].Rate),Bx+8.f*S,By+Rh+4.f*S,Ca,.82f,0,false,Bw*.48f);
		Text(FRobotLocale::Format(TEXT("%d cr +%.0f/s"),FMath::FloorToInt(War->Sides[1].Credits),War->Sides[1].Rate),Bx+Bw-8.f*S,By+Rh+4.f*S,Cb,.82f,2,false,Bw*.48f);
	}
	else
	{
		const auto& Wallet=War->Economy(LocalIdx);const auto* Zone=A?War->ZoneAt(A->GetActorLocation()):nullptr;
		const FString Where=!A || A->IsOut()?FRobotLocale::Format(TEXT("Respawn %ds"),FMath::Max(0,FMath::CeilToInt(Wallet.RespawnAt-War->T))).Text:A->bSafe?FRobotLocale::Tr(TEXT("Safe zone")):Zone?Zone->Name:FRobotLocale::Tr(TEXT("Field"));
		Text(FRobotLocale::Format(TEXT("%d cr"),FMath::FloorToInt(Wallet.Credits)),Bx+8.f*S,By+Rh+4.f*S,Warn,.9f,0,false,Bw*.4f);
		Text(FRobotLocale::Format(TEXT("+%.0f/s  %s"),Wallet.Rate,*Where),Bx+Bw-8.f*S,By+Rh+4.f*S,Mute,.82f,2,false,Bw*.58f);
	}
	}

	// hint line above the controls
	const FString Hint = G->IsWatchMode()?FString():A && A->bSafe ? FRobotLocale::Source(TEXT("Safe zone   %s: shop   No income"),*RobotControlHints::Key(ERobotAimBinding::Shop)) : War->PlayerHint();
	if (!Hint.IsEmpty() && !War->bShopOpen && !G->IsTeamBattle())
	{
		const FString Shown = FRobotLocale::Tr(Hint);
		float Tw = 0.f, Th = 0.f;
		GetTextSize(Shown,Tw,Th,GEngine->GetMediumFont(),TextFontScale(.82f));
		const float HintW=420.f*S,HintH=Th+10.f*S,HintY=H-80.f*S-HintH;
		Panel(W*.5f-HintW*.5f,HintY,HintW,HintH,FLinearColor(.02f,.03f,.04f,.8f),FLinearColor(.35f,.85f,1.f,.6f));
		Text(FRobotDisplay::Ready(Shown),W*.5f,HintY+7.f*S,FLinearColor(.75f,.94f,1.f),.82f,1,false,HintW-28.f*S);
	}

	// Minimap and objective status stay tucked into the lower-right corner.
	{
	TGuardValue<float> MapScale(S,RobotHudLayout::Scale(H,UiScale));
	TGuardValue<float> MapFont(HudTextScale,HudTextScale*.9f);
	const float Mr = 108.f * S;
	DrawMinimap(G, War, W - Mr - 12.f * S, H - Mr - 42.f * S, Mr);
	// control points and the weather, over the minimap
	{
		const ARobotWeather* Wx = ARobotWeather::Find(this);
		const ARobotDesertWeather* Sand = ARobotDesertWeather::Find(this);
		const ARobotTropicalWeather* Sea = ARobotTropicalWeather::Find(this);
		const ARobotMarsWeather* Dust = ARobotMarsWeather::Find(this);
		const int32 Np = G->IsSectorControl()?0:War->PointZones.Num();
		if (Np || Wx || Sand || Sea || Dust)
		{
			const float Pw = Mr * 2.f + 8.f * S, Px0 = W - Mr - 12.f * S - Mr - 4.f * S, Ph = (Np ? 34.f : 0.f) * S + ((Wx || Sand || Sea || Dust) ? 24.f : 0.f) * S + 10.f * S;
			const float Py0 = H - Mr - 42.f * S - Mr - 10.f * S - Ph;
			Panel(Px0, Py0, Pw, Ph, FLinearColor(0.03f, 0.04f, 0.05f, 0.75f), PanelEdge);
			float Yy = Py0 + 5.f * S;
			if (Np)
			{
				const float Cw2 = (Pw - 10.f * S) / Np;
				for (int32 i = 0; i < Np; ++i)
				{
					const FWarZone& Z = War->ZoneList()[War->PointZones[i]];
					const int32 Own = War->PointOwner[i];
					const FIntPoint Nc = War->PointCount[i];
					const FLinearColor Oc = Own == 0 ? Blue : Own == 1 ? Red : FLinearColor(0.6f, 0.65f, 0.7f);
					const float Cx0 = Px0 + 5.f * S + i * Cw2;
					DrawRect(FLinearColor(Oc.R, Oc.G, Oc.B, 0.35f), Cx0 + 2.f * S, Yy, Cw2 - 4.f * S, 30.f * S);
					// the capture bar: blue fills from the left, red from the right
					const float Pg = War->PointProg[i], Bw2 = (Cw2 - 8.f * S) * 0.5f * FMath::Abs(Pg);
					if (Pg < 0.f) DrawRect(Blue, Cx0 + 4.f * S + (Cw2 - 8.f * S) * 0.5f - Bw2, Yy + 25.f * S, Bw2, 3.f * S);
					else if (Pg > 0.f) DrawRect(Red, Cx0 + 4.f * S + (Cw2 - 8.f * S) * 0.5f, Yy + 25.f * S, Bw2, 3.f * S);
					const bool bFight = Nc.X > 0 && Nc.Y > 0;
					Text(bFight ? Z.Name + TEXT(" !") : Z.Name, Cx0 + Cw2 * 0.5f, Yy + 4.f * S, bFight ? Warn : Ink, 0.62f, 1, false, Cw2 - 6.f * S, true);
				}
				Yy += 34.f * S;
			}
			if (Wx) Text(Wx->Label(), Px0 + Pw * 0.5f, Yy, FLinearColor(0.78f, 0.9f, 1.f), 0.72f, 1, false, Pw - 10.f * S, true);
			// the whiteout's compact warning, top centre under the score
			if (Wx) { FString Storm; FLinearColor StormCol; if (Wx->Banner(Storm, StormCol)) { const float Bw = 330.f * S; Panel(W * .5f - Bw * .5f, 96.f * S, Bw, 26.f * S, FLinearColor(.02f, .03f, .04f, .7f), FLinearColor(StormCol.R, StormCol.G, StormCol.B, .7f)); Text(Storm, W * .5f, 100.f * S, StormCol, .8f, 1, false, Bw - 16.f * S); } }
			else if(Sand) Text(Sand->Label(), Px0+Pw*.5f,Yy,FLinearColor(1.f,.8f,.5f),.72f,1,false,Pw-10.f*S,true);
			else if (Sea) Text(Sea->Label(), Px0 + Pw * .5f, Yy, FLinearColor(.6f, .95f, .92f), .72f, 1, false, Pw - 10.f * S, true);
			else if (Dust) Text(Dust->Label(), Px0 + Pw * .5f, Yy, FLinearColor(1.f, .74f, .52f), .72f, 1, false, Pw - 10.f * S, true);
		}
	}

	}
	if (War->bShopOpen) { if (War->bHangar) DrawHangar(War); else DrawShop(War); }
}

void ARobotDuelHUD::DrawMinimap(ARobotDuelGameMode* G, ARobotWar* War, float Cx, float Cy, float Rpx)
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const float Rcm = G->WarMapDef().Radius * RD_M;
	const float K = (Rpx - 6.f * S) / FMath::Max(1.f, Rcm);
	const float LabelDisc = Rpx - 7.f * S;
	// A label stays on its marker. It moves only when a corner would cross the ring.
	auto PlaceLabel = [&](float& X, float& Y, float W, float H)
	{
		auto Outside = [&](float Cx0, float Top) -> bool
		{
			const float Left = Cx0 - W * 0.5f, Right = Cx0 + W * 0.5f, Bottom = Top + H;
			const FVector2D Corners[4] = { FVector2D(Left, Top), FVector2D(Right, Top), FVector2D(Left, Bottom), FVector2D(Right, Bottom) };
			for (const FVector2D& C : Corners)
				if (FVector2D::DistSquared(C, FVector2D(Cx, Cy)) > LabelDisc * LabelDisc) return true;
			return false;
		};
		if (!Outside(X, Y)) return;
		const FVector2D Mid(Cx, Cy);
		if (Outside(Mid.X, Mid.Y - H * 0.5f)) return;
		const FVector2D Delta(X - Cx, Y + H * 0.5f - Cy);
		float Lo = 0.f, Hi = 1.f;
		for (int32 Step = 0; Step < 12; ++Step)
		{
			const float T = (Lo + Hi) * 0.5f;
			const FVector2D At = Mid + Delta * T;
			if (Outside(At.X, At.Y - H * 0.5f)) Hi = T;
			else Lo = T;
		}
		const FVector2D At = Mid + Delta * Lo;
		X = At.X;
		Y = At.Y - H * 0.5f;
	};
	// seen from your base: the enemy base is at the top, your right is the map's +Y
	auto Px = [&](const FVector2D& P) { return FVector2D(Cx + P.Y * K, Cy - P.X * K); };
	Panel(Cx - Rpx - 4.f * S, Cy - Rpx - 4.f * S, Rpx * 2.f + 8.f * S, Rpx * 2.f + 8.f * S, FLinearColor(0.03f, 0.04f, 0.05f, 0.75f), PanelEdge);
	// Frostpeak Pass has no ring: its edge is the rock, drawn by the blocks below.
	if (G->WarMapDef().Theme != TEXT("winter")) Circle(Cx, Cy, Rcm * K, FLinearColor(0.29f, 0.34f, 0.38f), 2.f * S, 64);
	const float Rm = Rcm / RD_M;
	for (int32 Zi = 0; Zi < War->ZoneList().Num(); ++Zi)
	{
		const FWarZone& Z = War->ZoneList()[Zi];
		FLinearColor Zc = URobotDuelDataSubsystem::HexColor(Z.Color) * FLinearColor(1, 1, 1, 0.7f);
		if (Z.HalfX <= 0.f)
		{
			const FVector2D Zp = Px(ARobotArena::ToUE(Z.CX, Z.CZ));
			const int32 Pi = War->PointZones.IndexOfByKey(Zi);
			if (Pi != INDEX_NONE)
			{
				// control point: filled with the holder's colour, a letter on it
				const int32 Own = War->PointOwner[Pi];
				Zc = Own == 0 ? FLinearColor(0.3f, 0.62f, 1.f, 0.95f) : Own == 1 ? FLinearColor(1.f, 0.4f, 0.26f, 0.95f) : FLinearColor(0.85f, 0.9f, 0.95f, 0.85f);
				Circle(Zp.X, Zp.Y, Z.R * RD_M * K, Zc, 2.5f * S, 32);
				if(!G->IsSectorControl())
				{
					const FString Letter = War->PointLetter(Pi);
					float Lw = 0.f, Lh = 0.f;
					GetTextSize(Letter, Lw, Lh, GEngine->GetMediumFont(), TextFontScale(0.7f, false));
					float Lx = Zp.X, Ly = Zp.Y - 8.f * S;
					PlaceLabel(Lx, Ly, Lw, Lh);
					Text(Letter, Lx, Ly, Zc, 0.7f, 1);
				}
				continue;
			}
			Circle(Zp.X, Zp.Y, Z.R * RD_M * K, Zc, 1.5f * S, 48);
			continue;
		}
		// a strip across the map (prototype x = screen x), clipped to the ring
		const float Hz = FMath::Min(Z.HalfZ, Rm), Hx = FMath::Min(Z.HalfX, FMath::Sqrt(FMath::Max(0.f, Rm * Rm - Hz * Hz)));
		const float L = Cx - Hx * RD_M * K, Rr = Cx + Hx * RD_M * K, T = Cy - Hz * RD_M * K, B = Cy + Hz * RD_M * K;
		DrawLine(L, T, Rr, T, Zc, 1.5f * S); DrawLine(L, B, Rr, B, Zc, 1.5f * S);
		DrawLine(L, T, L, B, Zc, 1.5f * S); DrawLine(Rr, T, Rr, B, Zc, 1.5f * S);
	}
	if (ARobotArena* Ar = ARobotArena::Find(this))
		for (const FArenaBlock& Bk : Ar->Blocks)
		{
			if (Bk.bRingWall || FMath::Max(Bk.Half.X, Bk.Half.Y) > 4000.f) continue; // not the floor
			if (FMath::Min(Bk.Half.X, Bk.Half.Y) < 30.f || Bk.C.X > 1.e6f) continue; // thin wall panels and fences: the house outlines below stand for them
			const FVector2D P = Px(Bk.C);
			if (FMath::Max(Bk.Half.X, Bk.Half.Y) > 300.f && FMath::Abs(Bk.Yaw) < 0.01f)
			{
				// buildings and other big blocks as their footprint (screen x = map Y, screen y = -map X)
				const float Wd = FMath::Max(2.f, Bk.Half.Y * 2.f * K), Ht = FMath::Max(2.f, Bk.Half.X * 2.f * K);
				DrawRect(FLinearColor(0.42f, 0.44f, 0.44f, 0.75f), P.X - Wd * 0.5f, P.Y - Ht * 0.5f, Wd, Ht);
				continue;
			}
			DrawRect(FLinearColor(0.42f, 0.44f, 0.44f, 0.9f), P.X - 1.5f * S, P.Y - 1.5f * S, 3.f * S, 3.f * S);
		}
	if (ARobotArena* Ar = ARobotArena::Find(this))
		for (const FArenaBlock& Fp : Ar->Footprints)
		{
			// rotated house outline (map X up the screen, map Y across it)
			const float Co = FMath::Cos(Fp.Yaw), Sn = FMath::Sin(Fp.Yaw);
			FVector2D Q[4];
			for (int32 i = 0; i < 4; ++i)
			{
				const float Lx = (i == 0 || i == 3 ? -1.f : 1.f) * Fp.Half.X, Ly = (i < 2 ? -1.f : 1.f) * Fp.Half.Y;
				Q[i] = Px(Fp.C + FVector2D(Lx * Co - Ly * Sn, Lx * Sn + Ly * Co));
			}
			for (int32 i = 0; i < 4; ++i) DrawLine(Q[i].X, Q[i].Y, Q[(i + 1) % 4].X, Q[(i + 1) % 4].Y, FLinearColor(0.55f, 0.57f, 0.57f, 0.85f), 1.5f * S);
		}
	const float ShopR = D.War.ShopRadius * RD_M * K + 2.f * S;
	for (const FVector2D& Sp : War->Shops)
	{
		const FVector2D P = Px(Sp);
		Circle(P.X, P.Y, ShopR, FLinearColor(0.35f, 0.85f, 1.f), 2.f * S, 24);
		// "МАГАЗИН" is wider than the marker and leaves the ring. The short mark
		// stays inside the width of the English word. The circle is not moved.
		const FString ShopWord = FRobotLocale::IsRussian() ? FRobotLocale::Tr(TEXT("Shop mark")) : FString(TEXT("SHOP"));
		float Tw = 0.f, Th = 0.f;
		GetTextSize(ShopWord, Tw, Th, GEngine->GetMediumFont(), TextFontScale(0.6f, false));
		float Lx = P.X, Ly = P.Y - 8.f * S;
		PlaceLabel(Lx, Ly, Tw, Th);
		Text(FRobotDisplay::Ready(ShopWord), Lx, Ly, FLinearColor(0.75f, 0.95f, 1.f), 0.6f, 1);
	}
	for (int32 i = 0; i < 2; ++i)
	{
		const FVector2D P = Px(War->Bases[i]);
		const ARobotPawn* R = War->Commander(i);
		Circle(P.X, P.Y, 6.f * S, R ? R->TeamColor : Mute, 2.f * S, 16);
	}
	const ARobotPawn* Me = War->Commander(War->LocalEconomyIndex());
	for (const FWarLoot& Q : War->Loot)
		if (Q.bAlive && (War->bWatch || (Me && War->LootFits(Me, Q))))
		{
			const FVector2D P = Px(FVector2D(Q.Pos.X, Q.Pos.Y));
			DrawRect(FLinearColor(1.f, 0.7f, 0.28f), P.X - 2.5f * S, P.Y - 2.5f * S, 5.f * S, 5.f * S);
		}
	const float Pulse = 4.f + FMath::Sin(GetWorld()->GetTimeSeconds() * 6.f) * 1.5f;
	for (const FWarDropCrate& Q : War->Drops)
	{
		const FVector2D P = Px(Q.P);
		const float Q4 = Pulse * S;
		DrawLine(P.X, P.Y - Q4, P.X + Q4, P.Y, Warn, 2.f * S); DrawLine(P.X + Q4, P.Y, P.X, P.Y + Q4, Warn, 2.f * S);
		DrawLine(P.X, P.Y + Q4, P.X - Q4, P.Y, Warn, 2.f * S); DrawLine(P.X - Q4, P.Y, P.X, P.Y - Q4, Warn, 2.f * S);
	}
	// robots: hired ones as dots, commanders as arrows (the enemy only when it is close, in the rings or at a shop)
	auto Seen = [&](const ARobotPawn* X)
	{
		if (War->bWatch || (Me && X->Team == Me->Team)) return true;
		if (Me && ARobotWeather::Hides(this, X->GetActorLocation(), FVector::Dist(Me->GetActorLocation(), X->GetActorLocation()) / RD_M)) return false; // in the woods / lost in the snow
		return (Me && FVector::Dist(Me->GetActorLocation(), X->GetActorLocation()) < 7500.f) || War->ZoneAt(X->GetActorLocation()) || X->bSafe;
	};
	for (const ARobotPawn* M : War->Mercs)
	{
		if (!M || M->IsOut() || !Seen(M)) continue;
		const FVector2D P = Px(FVector2D(M->GetActorLocation().X, M->GetActorLocation().Y));
		DrawRect(M->TeamColor, P.X - 3.5f * S, P.Y - 3.5f * S, 7.f * S, 7.f * S);
	}
	for (int32 i = 1; i >= 0; --i)
	{
		const ARobotPawn* R = War->Commander(i);
		if (!R || R->IsOut() || !Seen(R)) continue;
		const FVector2D P = Px(FVector2D(R->GetActorLocation().X, R->GetActorLocation().Y));
		const FVector2D F(FMath::Sin(R->TorsoYaw), -FMath::Cos(R->TorsoYaw)); // torso direction on the map
		const FVector2D Sd(-F.Y, F.X);
		const float L = (i == 0 ? 9.f : 7.f) * S;
		const FVector2D Tip = P + F * L, Bl = P - F * L * 0.6f + Sd * L * 0.6f, Br = P - F * L * 0.6f - Sd * L * 0.6f;
		DrawLine(Tip.X, Tip.Y, Bl.X, Bl.Y, R->TeamColor, 2.5f * S); DrawLine(Bl.X, Bl.Y, Br.X, Br.Y, R->TeamColor, 2.5f * S); DrawLine(Br.X, Br.Y, Tip.X, Tip.Y, R->TeamColor, 2.5f * S);
	}
	if(G->IsSectorControl())for(int32 I=0;I<War->PointZones.Num();++I)
	{
		const auto& Z=War->ZoneList()[War->PointZones[I]];const FVector2D P=Px(ARobotArena::ToUE(Z.CX,Z.CZ));
		DrawControlBadge(War,I,P.X,P.Y,10.f*S,true);
	}

	// Spectating (AI matches, or out of the fight): the outline of what the screen shows, where its four corners
	// meet the ground, with the camera as a dot and the sides of its view running out to the near corners.
#if !UE_BUILD_SHIPPING
	ReviewMinimapView.Reset();
#endif
	const APlayerCameraManager* ViewCam = PlayerOwner ? PlayerOwner->PlayerCameraManager.Get() : nullptr;
	if ((G->IsWatchMode() || G->IsPlayerSpectating() || War->bWatch) && ViewCam && Canvas->ClipY > 0.f)
	{
		const FVector Eye = ViewCam->GetCameraLocation();
		const FRotator Rot = ViewCam->GetCameraRotation();
		// the ground under the middle of the view (the hill maps are not flat)
		float Gz = FRobotGround::Z(Eye.X, Eye.Y);
		const FVector Ahead = Rot.Vector();
		if (Ahead.Z < -0.05f && Eye.Z > Gz)
		{
			const FVector At = Eye + Ahead * ((Gz - Eye.Z) / Ahead.Z);
			Gz = FRobotGround::Z(At.X, At.Y);
		}
		// far enough to reach past the far side of the map from wherever the camera stands (the overview hangs
		// outside it); the outline is then cut to the round map
		FVector2D Ground[4];
		const float Reach = float(FVector2D(Eye.X, Eye.Y).Size()) + Rcm * 1.1f;
		RobotMinimapView::Footprint(Eye, Rot, ViewCam->GetFOVAngle(), Canvas->ClipX / Canvas->ClipY, Gz, Reach, Ground);
		const FVector2D Mid(Cx, Cy);
		const double Disc = Rpx - 3.f * S;
		// Drawing must also work in Shipping, where the review snapshot is not compiled.
		FVector2D ViewPoints[4];
		for (int32 I = 0; I < 4; ++I) ViewPoints[I] = Px(Ground[I]);
#if !UE_BUILD_SHIPPING
		ReviewMinimapView.Append(ViewPoints, UE_ARRAY_COUNT(ViewPoints));
#endif
		FVector2D Cam = Px(FVector2D(Eye.X, Eye.Y));
		const bool bCamInside = FVector2D::Distance(Cam, Mid) <= Disc;
		const FLinearColor Edge(1.f, 0.95f, 0.72f, 0.95f), Side(1.f, 0.95f, 0.72f, 0.45f);
		for (int32 I = 2; I <= 3; ++I)
		{
			FVector2D A = Cam, B = ViewPoints[I];
			if (RobotMinimapView::ClipSegmentToDisc(A, B, Mid, Disc)) DrawLine(A.X, A.Y, B.X, B.Y, Side, 1.f * S);
		}
		for (int32 I = 0; I < 4; ++I)
		{
			FVector2D A = ViewPoints[I], B = ViewPoints[(I + 1) % 4];
			if (RobotMinimapView::ClipSegmentToDisc(A, B, Mid, Disc)) DrawLine(A.X, A.Y, B.X, B.Y, Edge, 2.f * S);
		}
		// the camera; one standing off the map shows on the rim, in its direction
		if (!bCamInside && !Cam.Equals(Mid)) Cam = Mid + (Cam - Mid).GetSafeNormal() * Disc;
		const float Dot = bCamInside ? 1.f : 0.75f;
		DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.6f), Cam.X - 4.f * S * Dot, Cam.Y - 4.f * S * Dot, 8.f * S * Dot, 8.f * S * Dot);
		DrawRect(Edge, Cam.X - 2.5f * S * Dot, Cam.Y - 2.5f * S * Dot, 5.f * S * Dot, 5.f * S * Dot);
	}
}

void ARobotDuelHUD::DrawHangar(ARobotWar* War)
{
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FWarHangar& Hg = D.War.Hangar;
	const float S0 = S;
	const float Pw = 1100.f, Ph = 760.f;
	S = FMath::Min(S0, FMath::Min(Canvas->ClipX / (Pw + 20.f), Canvas->ClipY / (Ph + 20.f)));
	const float X0 = Canvas->ClipX * 0.5f - Pw * 0.5f * S, Y0 = Canvas->ClipY * 0.5f - Ph * 0.5f * S;
	Panel(X0, Y0, Pw * S, Ph * S, FLinearColor(0.035f, 0.045f, 0.055f, 0.95f), PanelEdge);
	DrawRect(Accent, X0, Y0, Pw * S, 4.f * S);
	Text(TEXT("BASE HANGAR"), X0 + 20.f * S, Y0 + 14.f * S, Ink, 1.3f);
	Text(FRobotLocale::Format(TEXT("%d credits"), FMath::FloorToInt(War->Economy(FMath::Max(0,War->LocalEconomyIndex())).Credits)), X0 + Pw * S * 0.5f, Y0 + 18.f * S, Warn, 1.1f, 1);
	TextButton(X0 + (Pw - 150.f) * S, Y0 + 12.f * S, 130.f * S, 36.f * S, FRobotLocale::Format(TEXT("Close (%s)"),*RobotControlHints::Key(ERobotAimBinding::Shop)), TEXT("closeshop"), 0, FLinearColor(0.16f, 0.19f, 0.22f, 0.95f), Ink, 0.9f);
	float Y = Y0 + 64.f * S;
	const float X = X0 + 20.f * S, Cw = (Pw - 40.f) * S;
	FString Out;
	for (const ARobotPawn* M : War->Mercs) if (M && M->Team == FMath::Max(0,War->LocalEconomyIndex())%2 && !M->IsOut()) { if (!Out.IsEmpty()) Out += TEXT(", "); Out += RobotNames::Shown(*M); }
	Text(TEXT("Hired robots are flown by the AI. In the field they follow you and shoot what you fight; otherwise they gather and attack together."), X, Y, Mute, 0.78f, 0, false, Cw);
	Y += 22.f * S;
	const FString Who = Out.IsEmpty() ? FRobotLocale::Tr(TEXT("none")) : Out;
	Text(War->HangarOpen()
		? FRobotLocale::Format(TEXT("No respawn, no kill points. Up to %d at once, each hire costs %d%% more than the last.   Out now: %s"), Hg.MaxAlive, FMath::RoundToInt(Hg.PriceGrowth * 100.f), *Who)
		: FRobotLocale::Format(TEXT("No respawn, no kill points. Up to %d at once, each hire costs %d%% more than the last. Opens at first blood or %s.   Out now: %s"), Hg.MaxAlive, FMath::RoundToInt(Hg.PriceGrowth * 100.f), *WarClock(Hg.OpensAt), *Who),
		X, Y, Mute, 0.78f, 0, false, Cw);
	Y += 36.f * S;
	auto WName = [&](const FString& Id) { const FWeaponDef* Wd = D.Weapons.Find(Id); return Wd ? Wd->Name : Id; };
	for (int32 j = 0; j < War->Offers.Num(); ++j)
	{
		FWarOffer& O = War->Offers[j];
		War->OfferPower(O);
		const FChassisDef* Ch = D.Chassis.Find(O.Lo.Chassis);
		const FLegsDef* Lg = D.Legs.Find(O.Lo.Legs);
		const FArmorKitDef* Ar = D.Armor.Find(O.Lo.Armor);
		FString Gear;
		for (const TPair<FString, FString>& Wp : O.Lo.Weapons) { if (!Gear.IsEmpty()) Gear += TEXT(", "); Gear += WName(Wp.Value); }
		for (const FString& Md : O.Lo.Modules) if (const FModuleDef* M = D.Modules.Find(Md)) Gear += TEXT(", ") + M->Name;
		if (j % 2 == 0) DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.035f), X - 6.f * S, Y - 3.f * S, Cw + 12.f * S, 56.f * S);
		Text(FRobotLocale::Format(TEXT("%s   %s   %s, %s, %s"), *FRobotLocale::Tr(O.Name), *FRobotLocale::Tr(O.Tier), Ch ? *FRobotLocale::Tr(Ch->Name) : TEXT("?"), Lg ? *FRobotLocale::Tr(Lg->Name.ToLower()) : TEXT("?"), Ar ? *FRobotLocale::Tr(Ar->Name.ToLower()) : TEXT("?")), X, Y, Ink, 0.88f, 0, false, Cw - 220.f * S);
		Text(FRobotLocale::Format(TEXT("%s   %.0f dps, core %.0f"), *FRobotLocale::Tr(Gear), O.Dps, O.Core), X, Y + 23.f * S, Mute, 0.75f, 0, false, Cw - 220.f * S);
		const FWarQuote Q = War->MercQuote(War->LocalEconomyIndex()>=0?War->LocalEconomyIndex()%2:0, j);
		const float Bx = X + Cw - 200.f * S, Bw = 200.f * S, Bh = 34.f * S;
		if (Q.bOk) TextButton(Bx, Y + 6.f * S, Bw, Bh, FRobotLocale::Format(TEXT("Hire  %d"), Q.Cost), TEXT("hire"), j, FLinearColor(Accent.R, Accent.G, Accent.B, 0.9f), FLinearColor(0.05f, 0.05f, 0.05f), 0.85f);
		else
		{
			DrawRect(FLinearColor(0.12f, 0.14f, 0.16f, 0.85f), Bx, Y + 6.f * S, Bw, Bh);
			Text(Q.bShort ? FRobotLocale::Format(TEXT("Hire  %d"), Q.Cost) : FRobotDisplay(Q.Why), Bx + Bw * 0.5f, Y + 12.f * S, Mute, 0.8f, 1, false, Bw - 8.f * S);
		}
		Y += 60.f * S;
	}
	S = S0;
}

// ================================================================== online

namespace
{
	const FLinearColor TeamBlue(0.35f, 0.62f, 1.f);
	const FLinearColor TeamRed(1.f, 0.42f, 0.35f);
	const FLinearColor BtnFill(0.14f, 0.16f, 0.19f, 0.95f);
	FString PresetText(const UObject* W, int32 Preset)
	{
		const FRobotDuelData& D = URobotDuelDataSubsystem::D(W);
		return D.Presets.IsValidIndex(Preset) ? D.Presets[Preset].Name : FString(TEXT("Random robot"));
	}
}

float ARobotDuelHUD::DrawNetSlots(ARobotNetGameState* GS, ARobotDuelGameMode* G, float X, float Y, float W)
{
	const APlayerController* PC = GetOwningPlayerController();
	const int32 Mine = GS->SlotOf(PC ? PC->PlayerState : nullptr);
	const bool bCanMove = GS->MatchState == ERobotMatchState::Menu || GS->MatchState == ERobotMatchState::Over;
	// A row holds two lines of text: the name, then the robot and the rank. Text keeps its own size (TextFontScale),
	// so the row grows with it instead of letting the lines run into each other.
	const float TextLine = 20.f * FMath::Clamp(Canvas->ClipY / 1080.f, 0.85f, 1.4f) * FMath::Clamp(HudTextScale, 0.8f, 1.4f);
	const float RowH = FMath::Max(48.f * S, TextLine * 2.2f + 4.f * S), RowIn = RowH - 4.f * S;
	// the host's own lobby: every other person gets a Remove button, which asks twice
	const ARobotPlayerController* HostPC = G && G->IsOnlineHost() ? Cast<ARobotPlayerController>(PC) : nullptr;
	const FRewardRules& RankRules = URobotDuelDataSubsystem::D(this).Rules.Rewards;
	bool bRankShown = false;
	auto RemoveButton = [&](const APlayerState* Who, float Bx, float By, float Bw, float Bh)
	{
		const int32 Id = Who->GetPlayerId();
		const bool bAsk = HostPC->RemoveAsk == Id && GetWorld()->GetRealTimeSeconds() - HostPC->RemoveAskAt < 4.;
		TextButton(Bx, By, Bw, Bh, bAsk ? TEXT("Sure?") : TEXT("Remove"), TEXT("netkick"), Id, bAsk ? FLinearColor(0.45f, 0.14f, 0.1f, 0.96f) : BtnFill, Ink, 0.82f);
	};
	for (int32 Team = 0; Team < 2; ++Team)
	{
		Text(Team == 0 ? TEXT("BLUE TEAM") : TEXT("RED TEAM"), X, Y, Team == 0 ? TeamBlue : TeamRed, 0.82f);
		Y += 24.f * S;
		for (int32 i = 0; i < GS->Slots.Num(); ++i)
		{
			const FRobotNetSlot& Sl = GS->Slots[i];
			if (Sl.Team != Team) continue;
			const bool bMe = i == Mine;
			Panel(X, Y, W, RowIn, bMe ? FLinearColor(0.1f, 0.13f, 0.16f, 0.92f) : PanelFill, bMe ? FLinearColor(Accent.R, Accent.G, Accent.B, 0.8f) : PanelEdge);
			DrawRect(Team == 0 ? TeamBlue : TeamRed, X, Y, 4.f * S, RowIn);
			const int32 Preset = G ? G->SlotPreset(i) : Sl.Preset;
			const FRobotDisplay Who = Sl.IsHuman() ? (bMe ? FRobotLocale::Format(TEXT("%s  (you)"), *Sl.Name) : FRobotDisplay::Ready(Sl.Name)) : FRobotDisplay(TEXT("AI pilot"));
			FString Robot = FRobotLocale::Tr(Sl.IsHuman() || G ? PresetText(this, Preset) : FString(TEXT("host's pick")));
			// a garage robot's own name, as its pilot typed it, before the preset it is built on
			if (Sl.IsHuman() && !Sl.Robot.IsEmpty()) Robot = Sl.Robot.Left(64) + TEXT("  (") + Robot + TEXT(")");
			if (Sl.IsHuman() && Sl.Rank >= 0)
			{
				// the person's pilot rank beside their robot (their own game's word: experience, not skill)
				Robot += TEXT("   |   ") + FRobotLocale::Tr(FRobotRewards::RankName(RankRules, Sl.Rank));
				bRankShown = true;
			}
			const float NameH = Text(Who, X + 14.f * S, Y + 2.f * S, Sl.IsHuman() ? Ink : Mute, 0.9f, 0, false, W * 0.5f);
			Text(FRobotDisplay::Ready(Robot), X + 14.f * S, Y + FMath::Max(21.f * S, 2.f * S + NameH), Mute, 0.72f, 0, false, W * 0.62f);
			const float Bh = 28.f * S, By = Y + (RowIn - Bh) * 0.5f;
			if (bMe && bCanMove)
			{
				const float Aw = 34.f * S;
				TextButton(X + W - Aw * 2.f - 14.f * S, By, Aw, Bh, TEXT("<"), TEXT("netpreset"), -1, BtnFill, Ink, 0.9f);
				TextButton(X + W - Aw - 8.f * S, By, Aw, Bh, TEXT(">"), TEXT("netpreset"), 1, BtnFill, Ink, 0.9f);
			}
			else if (Sl.IsHuman() && !bMe && HostPC && Sl.Player) RemoveButton(Sl.Player, X + W - 104.f * S, By, 96.f * S, Bh);
			// seats dealt by rank: nobody picks a side, but someone watching can still step in
			else if (!Sl.IsHuman() && bCanMove && !(GS->bBalanced && Mine >= 0))
				TextButton(X + W - 96.f * S, By, 88.f * S, Bh, TEXT("Take"), TEXT("netslot"), i, FLinearColor(0.16f, 0.3f, 0.4f, 0.95f), Ink, 0.85f);
			Y += RowH;
		}
		Y += 8.f * S;
	}
	// the host also sees who is connected without a seat, and can remove them too
	if (HostPC)
		for (const APlayerState* Who : GS->PlayerArray)
		{
			if (!IsValid(Who) || Who == HostPC->PlayerState || GS->SlotOf(Who) != INDEX_NONE || !Cast<APlayerController>(Who->GetOwner())) continue;
			const float Wh = 34.f * S;
			Panel(X, Y, W, Wh, PanelFill, PanelEdge);
			Text(FRobotDisplay::Ready(Who->GetPlayerName()), X + 14.f * S, Y + 7.f * S, Ink, 0.82f, 0, false, W * 0.4f);
			Text(TEXT("watching"), X + W * 0.47f, Y + 9.f * S, Mute, 0.7f, 0, false, W * 0.22f);
			RemoveButton(Who, X + W - 104.f * S, Y + 4.f * S, 96.f * S, Wh - 8.f * S);
			Y += Wh + 6.f * S;
		}
	if(bCanMove){TextButton(X,Y,W,30.f*S,Mine>=0?TEXT("Spectate / leave your slot"):TEXT("Spectating: take any AI slot to play"),TEXT("netspectate"),0,BtnFill,Mute,.8f);Y+=40.f*S;}
	if (GS->bBalanced || bRankShown)
	{
		// wherever a rank is on screen, say what it is and what it is not
		FString Note = FRobotLocale::Tr(TEXT("Rank shows experience, not skill. There is no skill rating: the host's PC runs the match."));
		if (GS->bBalanced) Note = FRobotLocale::Tr(TEXT("The game seats people by rank so both sides are even.")) + TEXT(" ") + Note;
		for (const FString& Line : Wrap(Note, 0.72f, W)) Y += Text(Line, X, Y, Mute, 0.72f) * 1.2f;
		Y += 8.f * S;
	}
	return Y;
}

void ARobotDuelHUD::DrawNetClient(ARobotNetGameState* GS)
{
	if(GS->MatchState!=ERobotMatchState::Menu && GS->Presentation()){auto* V=GS->Presentation();DrawBattle(V);DrawInspectionControls(V);if(GS->MatchState==ERobotMatchState::Over){ItemTooltip.Reset();TextButton(Canvas->ClipX*.5f-120.f*S,Canvas->ClipY-100.f*S,240.f*S,42.f*S,TEXT("Leave online"),TEXT("netleave"),0,PanelFill,Ink);DrawClientResults(V);}return;}
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	if (GS->MatchState == ERobotMatchState::Menu)
	{
		for (int32 i = 0; i < 32; ++i)
		{
			const float K = 1.f - float(i) / 32;
			DrawRect(FLinearColor(0.01f, 0.015f, 0.02f, 0.85f * K * K), i * (W * 0.5f / 32), 0.f, W * 0.5f / 32 + 1.f, H);
		}
		const float S0 = S;
		S = FMath::Min(S, H / 900.f);
		ON_SCOPE_EXIT { S = S0; };
		const float X = 64.f * S, Cw = 480.f * S;
		float Y = 36.f * S;
		Text(TEXT("ROBOT DUEL"), X, Y, Ink, 2.4f, 0, true);
		Y += 66.f * S;
		DrawRect(Accent, X, Y, 140.f * S, 4.f * S);
		Y += 14.f * S;
		Text(FRobotLocale::Format(TEXT("Online %s / %s"), GS->bTeamMode ? *FRobotLocale::Tr(TEXT("3 vs 3")) : *FRobotLocale::Tr(TEXT("duel")), GS->MapChoice && GS->BattleRule == ERobotBattleRule::SectorControl ? *FRobotLocale::Tr(TEXT("Sector Control")) : *FRobotLocale::Tr(TEXT("Elimination"))), X, Y, Mute, .9f);
		Y += 26.f * S;
		Text(FRobotLocale::Format(TEXT("AI skill %s   |   gear %s"), *FRobotLocale::Tr(GS->Skill), *FRobotLocale::Tr(GS->GearLabel)), X, Y, Mute, 0.75f, 0, false, Cw);
		Y += 26.f * S;
		Text(GS->bPublicLobby ? TEXT("Public lobby: anyone can join from the lobby list") : TEXT("Friends-only lobby"), X, Y, Mute, 0.75f, 0, false, Cw);
		Y += 26.f * S;
		if (GS->bCockpitOnly) { Text(FRobotLocale::Format(TEXT("Cockpit view only: everyone flies from the cabin, %s is off"),*RobotControlHints::Key(ERobotAimBinding::CockpitView)), X, Y, Warn, 0.75f, 0, false, Cw); Y += 26.f * S; }
		Y += 8.f * S;
		Y = DrawNetSlots(GS, nullptr, X, Y, Cw);
		Text(GS->bBalanced ? TEXT("Pick your robot with < >. The host's game deals the seats.") : TEXT("Pick your robot with < >, or Take an AI slot to switch places."), X, Y, Mute, 0.75f, 0, false, Cw);
		Y += 24.f * S;
		Text(TEXT("Waiting for the host to start the match..."), X, Y, Warn, 0.9f, 0, false, Cw);
		Y += 40.f * S;
		const float Hw = (Cw - 10.f * S) * 0.5f, Bh = 38.f * S;
		TextButton(X, Y, Hw, Bh, TEXT("Settings"), TEXT("settings"), 0, BtnFill, Ink, 0.85f);
		TextButton(X + Hw + 10.f * S, Y, Hw, Bh, TEXT("Leave"), TEXT("netleave"), 0, BtnFill, Ink, 0.85f);
		return;
	}
	DrawNetBattle(GS);
	if (GS->MatchState == ERobotMatchState::Over) DrawNetResults(GS);
}

void ARobotDuelHUD::DrawClientResults(ARobotDuelGameMode* V)
{
	// the finished match as the host ranked it (the tallies are replicated), and this person's own experience, added on their own PC
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	const float Xp = ExperienceHeight(V), XpBlock = Xp > 0.f ? Xp + 20.f * S : 0.f;
	const float Bottom = H - 112.f * S, Fixed = 104.f * S + XpBlock + 16.f * S; // above "Leave online"
	float RowK = 1.f, TableH = MatchTableHeight(V, 1.f);
	if (TableH > 0.f && Fixed + TableH > Bottom - 16.f * S) { RowK = FMath::Clamp((Bottom - 16.f * S - Fixed) / TableH, 0.6f, 1.f); TableH = MatchTableHeight(V, RowK); }
	const float Bw = FMath::Min(1400.f * S, W - 32.f * S), Bh = Fixed + TableH, Bx = W * 0.5f - Bw * 0.5f, By = FMath::Max(8.f * S, (Bottom - Bh) * 0.5f);
	const ARobotPawn* Me = V->LocalRobot();
	const bool bWon = Me && V->WinningTeam == Me->Team;
	Panel(Bx, By, Bw, Bh, FLinearColor(0.04f, 0.05f, 0.06f, 0.94f), PanelEdge);
	DrawRect(Me ? (bWon ? FLinearColor(0.3f, 0.75f, 0.45f) : FLinearColor(0.85f, 0.3f, 0.22f)) : Mute, Bx, By, Bw, 6.f * S);
	const FRobotDisplay Title = Me ? FRobotDisplay(bWon ? TEXT("VICTORY") : TEXT("DEFEAT")) : V->WinningTeam == 0 ? FRobotDisplay(TEXT("BLUE TEAM WINS")) : V->WinningTeam == 1 ? FRobotDisplay(TEXT("RED TEAM WINS")) : FRobotDisplay(TEXT("DRAW"));
	Text(Title, W * 0.5f, By + 16.f * S, Ink, 1.6f, 1, true);
	Text(FRobotDisplay::Ready(RobotNames::Line(GetWorld(), V->EndReason)), W * 0.5f, By + 66.f * S, Mute, 0.9f, 1, false, Bw - 48.f * S);
	DrawMatchTable(V, Bx + 24.f * S, By + 104.f * S, Bw - 48.f * S, RowK);
	if (Xp > 0.f)
	{
		const float XpW = FMath::Min(Bw - 80.f * S, 720.f * S);
		DrawExperience(V, W * 0.5f - XpW * 0.5f, By + 104.f * S + TableH + 20.f * S, XpW);
	}
}

void ARobotDuelHUD::DrawNetBattle(ARobotNetGameState* GS)
{
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	URobotCombatSubsystem* C = URobotCombatSubsystem::Get(this);
	ARobotPlayerController* PC = Cast<ARobotPlayerController>(GetOwningPlayerController());
	ARobotPawn* Mine = PC ? Cast<ARobotPawn>(PC->GetPawn()) : nullptr;
	const TArray<ARobotPawn*> All = GS->Robots();
	const int32 MySlot = GS->SlotOf(PC ? PC->PlayerState : nullptr);
	const int32 MyTeam = Mine ? Mine->Team : GS->Slots.IsValidIndex(MySlot) ? GS->Slots[MySlot].Team : 0;
	// left: your robot (or the teammate you watch), right: the enemy under the crosshair, else the nearest one
	ARobotPawn* Left = Mine && !Mine->IsOut() ? Mine : nullptr;
	if (!Left) for (ARobotPawn* R : All) if (R->Team == MyTeam && !R->IsOut()) { Left = R; break; }
	if (!Left) Left = Mine;
	ARobotPawn* Right = PC ? PC->TargetedEnemy() : nullptr;
	if (!Right && Left)
	{
		double Best = TNumericLimits<double>::Max();
		for (ARobotPawn* R : All)
			if (R->Team != Left->Team && !R->IsOut())
			{
				const double D = FVector::DistSquared(R->GetActorLocation(), Left->GetActorLocation());
				if (D < Best) { Best = D; Right = R; }
			}
	}
	{
		const float S0 = S;
		S = RobotHudLayout::Scale(H,UiScale);
		const float Pw = RobotHudLayout::ColumnWidth * S;
		DrawRobotPanel(Left,8.f*S,8.f*S,Pw);
		{
			TGuardValue<bool> HideExact(bPanelHidesExact,Right && FRobotTargetPanel::HidesExact(FRobotTargetPanel::Mode(this),Right->Team!=MyTeam,!Mine || Mine->IsOut()));
			DrawRobotPanel(Right,W-Pw-8.f*S,8.f*S,Pw);
		}
		S = S0;
	}
	if (Mine && !Mine->IsOut() && GS->MatchState != ERobotMatchState::Over) DrawLossNotice(Mine, W, H);
	HitsMatchCue(uint8(GS->MatchState), Mine ? Mine->Team : INDEX_NONE, GS->WinningTeam);
	// team roster (3 vs 3): who is still up
	if (GS->bTeamMode)
	{
		float Ry = H - 130.f * S;
		for (int32 Team = 0; Team < 2; ++Team)
		{
			FString Line = FRobotLocale::Tr(Team == 0 ? TEXT("Blue: ") : TEXT("Red: "));
			for (const ARobotPawn* R : All) if (R->Team == Team) Line += (R->IsOut() ? TEXT("x ") : TEXT("")) + RobotNames::Shown(*R) + TEXT("   ");
			Text(FRobotDisplay::Ready(Line), 18.f * S, Ry, Team == 0 ? TeamBlue : TeamRed, 0.75f, 0, false, W * 0.45f);
			Ry += 22.f * S;
		}
	}
	if (C)
	{
		for (const FRobotFloatingText& F : C->Floaters)
		{
			const FVector P = Project(F.Pos);
			if (P.Z <= 0.f) continue;
			FLinearColor Col = F.Color; Col.A = FMath::Clamp(1.2f - F.Age, 0.f, 1.f);
			Text(F.Text, P.X, P.Y, Col, F.Size * 1.1f, 1);
		}
		DrawCombatFeed(ARobotDuelGameMode::View(this),MyTeam);
	}
	const bool bPilot = Mine && !Mine->IsOut() && GS->MatchState != ERobotMatchState::Over;
	if (bPilot)
	{
		if(!DrawLookAimMark(*this,*PC,W,H,S)) // as in DrawBattle
		{
		const FVector2D Sight=RobotPartLockHUD::AimScreen(*Canvas,*PC);
		const float Cx = Sight.X, Cy = Sight.Y, R = 15.f * S, Th = 2.f * S;
		const auto Pulse=FRobotHitFeedback::Sample(FRobotHitFeedback::Signal(Mine),GetWorld()->GetRealTimeSeconds());
		const FLinearColor Col(1.f,1.f,.85f,Pulse.Opacity);
		if(Pulse.Opacity>.01f)
		{
		for (int32 i = 0; i < 24; ++i)
		{
			if (i % 6 == 0) continue;
			const float A0 = i / 24.f * 2.f * PI, A1 = (i + 1) / 24.f * 2.f * PI;
			DrawLine(Cx + FMath::Cos(A0) * R, Cy + FMath::Sin(A0) * R, Cx + FMath::Cos(A1) * R, Cy + FMath::Sin(A1) * R, Col, Th);
		}
		}
		DrawRect(FLinearColor(1,1,1,.26f),Cx-S,Cy-S,2*S,2*S);
		if (!PC->AimLabel.IsEmpty()) Text(PC->AimLabel, Cx + 32.f * S, Cy + 12.f * S, FLinearColor(.92f,.95f,.97f,.9f), 0.85f);
		RobotWeaponReticles::Draw(*this,*Canvas,*Mine,*PC,S,TextFontScale(.82f));
		}
		Text(RobotControlHints::PilotDisplay(FRobotVideo::Get().bArcadeControls,GS->bTeamMode,true,GS->bCockpitOnly), W * 0.5f, H - 34.f * S, Mute, 0.82f, 1, false, W - 40.f);
		DrawHitCallouts(Mine,RobotPartLockHUD::AimScreen(*Canvas,*PC),W*.5f);
	}
	else if (GS->MatchState != ERobotMatchState::Over)
		Text(Mine ? TEXT("Your robot is out: watching your team") : TEXT("Watching: you play from the next match"), W * 0.5f, H - 34.f * S, Mute, 0.9f, 1, false, W - 40.f);
	if (GS->MatchState == ERobotMatchState::Countdown)
	{
		if (GS->bWaitingForPerk) Text(TEXT("The host is picking a perk... (you got a random one)"), W * 0.5f, H * 0.3f, Ink, 1.2f, 1);
		else
		{
			const int32 N = FMath::Max(1, FMath::CeilToInt(GS->Countdown));
			Text(FString::FromInt(N), W * 0.5f, H * 0.3f, Ink, 4.f * (1.f + 0.25f * FMath::Frac(GS->Countdown)), 1, true);
		}
	}
	else if (GS->MatchState == ERobotMatchState::Fight && GS->MatchTime < 0.9f)
	{
		FLinearColor Col = Accent; Col.A = 1.f - GS->MatchTime / 0.9f;
		Text(TEXT("FIGHT!"), W * 0.5f, H * 0.3f, Col, 3.5f + GS->MatchTime, 1, true);
	}
}

void ARobotDuelHUD::DrawNetResults(ARobotNetGameState* GS)
{
	const float W = Canvas->ClipX, H = Canvas->ClipY;
	const APlayerController* PC = GetOwningPlayerController();
	const int32 MySlot = GS->SlotOf(PC ? PC->PlayerState : nullptr);
	const ARobotPawn* Mine = PC ? Cast<ARobotPawn>(PC->GetPawn()) : nullptr;
	const int32 MyTeam = Mine ? Mine->Team : GS->Slots.IsValidIndex(MySlot) ? GS->Slots[MySlot].Team : 0;
	const TArray<ARobotPawn*> All = GS->Robots();
	const float Pw = 620.f * S, Ph = (190.f + All.Num() * 30.f) * S, X = (W - Pw) * 0.5f, Y = H * 0.22f;
	Panel(X, Y, Pw, Ph, FLinearColor(0.02f, 0.03f, 0.04f, 0.92f), PanelEdge);
	const bool bWon = GS->WinningTeam == MyTeam;
	Text(GS->WinningTeam == INDEX_NONE ? TEXT("DRAW") : bWon ? TEXT("VICTORY") : TEXT("DEFEAT"), W * 0.5f, Y + 14.f * S, bWon ? Accent : Ink, 2.f, 1, true);
	Text(FRobotDisplay::Ready(RobotNames::Line(GetWorld(), GS->EndReason)), W * 0.5f, Y + 70.f * S, Mute, 0.85f, 1, false, Pw - 40.f * S);
	float Ry = Y + 104.f * S;
	Text(TEXT("Robot"), X + 24.f * S, Ry, Mute, 0.75f);
	Text(TEXT("Damage"), X + Pw * 0.62f, Ry, Mute, 0.75f, 2);
	Text(TEXT("Parts"), X + Pw * 0.78f, Ry, Mute, 0.75f, 2);
	Text(TEXT("Hits"), X + Pw - 24.f * S, Ry, Mute, 0.75f, 2);
	Ry += 26.f * S;
	for (const ARobotPawn* R : All)
	{
		const FLinearColor Col = R->Team == 0 ? TeamBlue : TeamRed;
		Text(FRobotDisplay::Ready(RobotPlate(*R) + FRobotLocale::Tr(R == Mine ? TEXT("  (you)") : TEXT(""))), X + 24.f * S, Ry, Col, 0.82f, 0, false, Pw * 0.45f);
		Text(FString::FromInt(FMath::RoundToInt(R->Tally.Dmg)), X + Pw * 0.62f, Ry, Ink, 0.82f, 2);
		Text(FString::FromInt(R->Tally.Parts), X + Pw * 0.78f, Ry, Ink, 0.82f, 2);
		Text(FString::Printf(TEXT("%d / %d"), R->Tally.Hits, R->Tally.Shots), X + Pw - 24.f * S, Ry, Ink, 0.82f, 2);
		Ry += 30.f * S;
	}
	Text(TEXT("Waiting for the host: rematch or back to the lobby"), W * 0.5f, Ry + 6.f * S, Warn, 0.82f, 1);
	TextButton(W * 0.5f - 90.f * S, Ry + 34.f * S, 180.f * S, 36.f * S, TEXT("Leave"), TEXT("netleave"), 0, BtnFill, Ink, 0.85f);
}
