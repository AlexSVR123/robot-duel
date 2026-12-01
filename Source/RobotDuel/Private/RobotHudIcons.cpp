#include "RobotDuelHUD.h"
#include "RobotHudInput.h"
#include "RobotWeaponHeatBudget.h"
#include "RobotHudLayout.h"
#include "RobotPawn.h"
#include "RobotDuelData.h"
#include "RobotWar.h"
#include "RobotModules.h"
#include "RobotWarAI.h"
#include "RobotBallistics.h"
#include "RobotBlastModel.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "Misc/ScopeExit.h"

namespace
{
	enum class EGlyph { MG, Cannon, Scatter, Rocket, Rail, Laser, Rotary, Flame, Mortar, Arc, Needle, Grenade, Plasma };
	struct FWeaponIcon { const TCHAR* Id; const TCHAR* Label; EGlyph Glyph; int32 Variant; };
	// The variants are visible mechanical differences, not random ID decorations.
	const FWeaponIcon Weapons[] = {
		{TEXT("mg"), TEXT("MG"), EGlyph::MG, 0}, {TEXT("autocannon"), TEXT("Autocannon"), EGlyph::Cannon, 0},
		{TEXT("scatter"), TEXT("Scatter"), EGlyph::Scatter, 0}, {TEXT("rockets"), TEXT("Rocket pod"), EGlyph::Rocket, 0},
		{TEXT("railgun"), TEXT("Railgun"), EGlyph::Rail, 0}, {TEXT("laser"), TEXT("Pulse laser"), EGlyph::Laser, 0}, {TEXT("cwLaser"), TEXT("Cutter"), EGlyph::Laser, 2},
		{TEXT("minigun"), TEXT("Rotary gun"), EGlyph::Rotary, 0}, {TEXT("flamer"), TEXT("Flamer"), EGlyph::Flame, 0},
		{TEXT("mortar"), TEXT("Mortar"), EGlyph::Mortar, 0}, {TEXT("arc"), TEXT("Arc"), EGlyph::Arc, 0},
		{TEXT("needler"), TEXT("Needler"), EGlyph::Needle, 0}, {TEXT("grenade"), TEXT("Grenades"), EGlyph::Grenade, 0},
		{TEXT("hmg"), TEXT("Heavy MG"), EGlyph::MG, 1}, {TEXT("atgm"), TEXT("ATGM"), EGlyph::Rocket, 1},
		{TEXT("basicMg"), TEXT("Salvage MG"), EGlyph::MG, 2}, {TEXT("incMg"), TEXT("Inc. MG"), EGlyph::MG, 3},
		{TEXT("incHmg"), TEXT("Inc. HMG"), EGlyph::MG, 4}, {TEXT("dragon"), TEXT("Dragon"), EGlyph::Scatter, 1},
		{TEXT("napalm"), TEXT("Napalm"), EGlyph::Flame, 1}, {TEXT("plasmaL"), TEXT("Plasma L"), EGlyph::Plasma, 0},
		{TEXT("plasmaH"), TEXT("Plasma H"), EGlyph::Plasma, 1}, {TEXT("lance"), TEXT("Lance"), EGlyph::Laser, 1},
		{TEXT("tesla"), TEXT("Tesla"), EGlyph::Arc, 1}, {TEXT("coil"), TEXT("Coilgun"), EGlyph::Rail, 1},
		{TEXT("flechette"), TEXT("Flechette"), EGlyph::Needle, 1}, {TEXT("vulcan"), TEXT("Vulcan"), EGlyph::Rotary, 1},
		{TEXT("stormMg"), TEXT("Storm MG"), EGlyph::MG, 5}, {TEXT("battle"), TEXT("Battle gun"), EGlyph::Cannon, 1},
		{TEXT("twinCannon"), TEXT("Twin AC"), EGlyph::Cannon, 2}, {TEXT("heavyMortar"), TEXT("Hvy mortar"), EGlyph::Mortar, 1},
		{TEXT("cluster"), TEXT("Cluster"), EGlyph::Grenade, 1}, {TEXT("firebomb"), TEXT("Firebomb"), EGlyph::Grenade, 2},
		{TEXT("rocketStorm"), TEXT("Rkt storm"), EGlyph::Rocket, 2}, {TEXT("swarm"), TEXT("Swarm"), EGlyph::Rocket, 3},
		{TEXT("gauss"), TEXT("Gauss"), EGlyph::Rail, 2}, {TEXT("breacher"), TEXT("Breacher"), EGlyph::Scatter, 2}
	};
	const TCHAR* Modules[] = { TEXT("incendiary"), TEXT("guidance"), TEXT("apRounds"), TEXT("coolant"), TEXT("repairDrone"), TEXT("patchDrone"), TEXT("attackDrone"), TEXT("laserDrone"), TEXT("rocketDrone"), TEXT("kamikaze"), TEXT("smokeLauncher"), TEXT("reactiveArmor"), TEXT("shield"), TEXT("deflector"), TEXT("pointDefense") };
	const FWeaponIcon* Weapon(const FString& Id) { for (const auto& W : Weapons) if (Id == W.Id) return &W; return nullptr; }
	TAutoConsoleVariable<int32> IconGallery(TEXT("rd.IconGallery"), 0, TEXT("Development icon contact sheet: 1 weapons, 2 modules."), ECVF_Default);
	const FLinearColor LabelColor(0.93f, 0.95f, 0.98f);
}

FLinearColor ARobotDuelHUD::MkColor(int32 Mk)
{
	const FLinearColor Colors[] = { FLinearColor::White, FLinearColor(0.32f, 0.95f, 0.48f), FLinearColor(0.25f, 0.68f, 1.f), FLinearColor(0.77f, 0.44f, 1.f), FLinearColor(1.f, 0.65f, 0.20f), FLinearColor(1.f, 0.28f, 0.35f) };
	return Colors[FMath::Clamp(Mk - 1, 0, UE_ARRAY_COUNT(Colors) - 1)];
}

void ARobotDuelHUD::DrawLoadoutIcon(const FString& Id, bool bModule, float X, float Y, float Size, const FLinearColor& Color)
{
	const float U = Size / 24.f, Stroke = FMath::Max(1.2f, Size / 16.f);
	auto L = [&](float A, float B, float C, float D, float Weight = 1.f) { DrawLine(X + A * U, Y + B * U, X + C * U, Y + D * U, Color, Stroke * Weight); };
	auto Box = [&](float A, float B, float W, float H) { L(A,B,A+W,B); L(A+W,B,A+W,B+H); L(A+W,B+H,A,B+H); L(A,B+H,A,B); };
	auto Ring = [&](float Cx, float Cy, float Radius) { for (int32 I=0; I<14; ++I) { float A=I*2.f*PI/14.f, B=(I+1)*2.f*PI/14.f; L(Cx+FMath::Cos(A)*Radius,Cy+FMath::Sin(A)*Radius,Cx+FMath::Cos(B)*Radius,Cy+FMath::Sin(B)*Radius); } };
	auto Bolt = [&](float Ox, float Oy) { L(Ox+5,Oy,Ox,Oy+5); L(Ox,Oy+5,Ox+4,Oy+5); L(Ox+4,Oy+5,Ox+1,Oy+10); };
	auto Fire = [&](float Ox, float Oy) { L(Ox,Oy+8,Ox-2,Oy+4); L(Ox-2,Oy+4,Ox+1,Oy); L(Ox+1,Oy,Ox+2,Oy+4); L(Ox+2,Oy+4,Ox+4,Oy+2); L(Ox+4,Oy+2,Ox+5,Oy+6); L(Ox+5,Oy+6,Ox+2,Oy+9); L(Ox+2,Oy+9,Ox,Oy+8); };
	auto Drone = [&]() { Box(8,9,8,6); L(8,9,4,5); L(16,9,20,5); L(8,15,4,19); L(16,15,20,19); L(1,5,7,5); L(17,5,23,5); L(1,19,7,19); L(17,19,23,19); };
	auto Missile = [&](float Cx, float Cy, float Length) { L(Cx,Cy-Length/2,Cx-2,Cy-Length/2+4); L(Cx,Cy-Length/2,Cx+2,Cy-Length/2+4); L(Cx-2,Cy-Length/2+4,Cx-2,Cy+Length/2); L(Cx+2,Cy-Length/2+4,Cx+2,Cy+Length/2); L(Cx-2,Cy+Length/2-3,Cx-4,Cy+Length/2+1); L(Cx+2,Cy+Length/2-3,Cx+4,Cy+Length/2+1); };
	if (bModule)
	{
		if (Id == TEXT("incendiary")) { Box(3,8,6,12); L(3,8,6,3); L(6,3,9,8); Fire(15,5); }
		else if (Id == TEXT("guidance")) { Ring(12,12,6); Ring(12,12,2); L(12,1,12,7); L(12,17,12,23); L(1,12,7,12); L(17,12,23,12); }
		else if (Id == TEXT("apRounds")) { L(4,4,4,20,1.8f); L(7,4,7,20); L(10,13,22,13); L(18,9,22,13); L(18,17,22,13); }
		else if (Id == TEXT("coolant")) { for(int32 I=0;I<6;++I) { float A=I*PI/3; FVector2D D(FMath::Cos(A),FMath::Sin(A)), N(-D.Y,D.X); L(12,12,12+D.X*9,12+D.Y*9); L(12+D.X*6,12+D.Y*6,12+D.X*4+N.X*2,12+D.Y*4+N.Y*2); } }
		else if (Id.EndsWith(TEXT("Drone")) && Id != TEXT("kamikaze"))
		{
			Drone();
			if(Id == TEXT("repairDrone")) { L(12,9,12,15); L(9,12,15,12); }
			else if(Id == TEXT("patchDrone")) { L(9,14,15,9); L(13,8,16,9); L(16,9,16,12); }
			else if(Id == TEXT("attackDrone")) { L(12,11,21,11); L(12,13,18,13); }
			else if(Id == TEXT("laserDrone")) { L(12,11,23,8); L(12,13,23,16); L(19,12,24,12); }
			else if(Id == TEXT("rocketDrone")) { Missile(12,12,10); }
		}
		else if (Id == TEXT("kamikaze")) { L(12,2,3,20); L(3,20,12,16); L(12,16,21,20); L(21,20,12,2); L(12,8,12,12); Ring(12,15,1); }
		else if (Id == TEXT("smokeLauncher")) { Box(2,12,7,8); L(4,12,4,9); Ring(14,8,4); Ring(20,6,3); L(9,18,13,13); }
		else if (Id == TEXT("reactiveArmor")) { Box(3,7,13,14); L(7,3,21,3); L(21,3,21,17); Bolt(11,6); }
		else if (Id == TEXT("shield")) { L(12,2,3,6); L(3,6,5,16); L(5,16,12,22); L(12,22,19,16); L(19,16,21,6); L(21,6,12,2); L(12,6,12,17); }
		else if (Id == TEXT("deflector")) { L(11,3,7,21,1.8f); L(2,8,10,12); L(10,12,21,5); L(17,5,21,5); L(21,5,20,9); L(14,18,22,13); }
		else if (Id == TEXT("pointDefense")) { Box(6,17,12,4); L(12,17,12,10); Ring(12,9,3); L(12,9,22,5); L(3,8,3,3); L(3,3,8,3); }
		else { Box(5,5,14,14); L(8,8,16,16); L(8,16,16,8); }
		return;
	}
	const FWeaponIcon* Description = Weapon(Id);
	if (!Description) { Box(3,9,12,6); L(15,11,23,11); L(7,15,5,21); return; }
	const int32 V = Description->Variant;
	switch(Description->Glyph)
	{
	case EGlyph::MG:
		Box(5,8,V==1||V==4 ? 12:10,V==1||V==4 ? 8:6); L(15,10,23,10); L(15,12,23,12); L(7,14,5,21); L(4,10,1,15);
		if(V!=2) { L(10,15,10,20); L(10,20,14,20); L(14,20,14,15); }
		if(V==1||V==4) { L(6,6,18,6); L(19,9,19,14); }
		if(V==2) { L(2,8,6,8); L(18,10,18,14); }
		if(V==3||V==4) Fire(18,14);
		if(V==5) Bolt(17,14);
		break;
	case EGlyph::Cannon:
		if(V==2) { Box(3,7,8,11); L(11,8,23,8,1.6f); L(11,15,23,15,1.6f); L(20,6,20,10); L(20,13,20,17); }
		else { Box(2,10,9,8); L(11,11,22,11, V==1?2.f:1.3f); L(11,15,22,15,V==1?2.f:1.3f); L(6,18,4,22); L(18,8,18,17); if(V==1){ Box(20,7,3,12); L(3,8,10,8); } }
		break;
	case EGlyph::Scatter:
		Box(2,11,10,6); L(12,12,18,10); L(12,16,18,18); L(6,17,4,21); L(20,7,23,5); L(20,14,24,14); L(20,21,23,23);
		if(V==1) Fire(11,1); if(V==2){ L(3,7,14,7,1.8f); Box(16,10,3,9); }
		break;
	case EGlyph::Rocket:
		if(V==1) { Missile(12,11,16); L(4,20,20,20); L(12,20,12,23); }
		else if(V==3) { Missile(6,13,10); Missile(17,8,12); L(12,17,19,23); L(12,17,6,23); }
		else { Box(3,5,18,14); for(int32 I=0;I<(V==2?6:3);++I) Ring(7+(I%3)*5, V==2?9+(I/3)*6:12,1.7f); L(7,20,17,20); }
		break;
	case EGlyph::Rail:
		Box(2,12,7,7); L(8,7,23,7); L(8,14,23,14); L(4,19,3,22);
		if(V==0){ L(10,9,20,9); L(10,12,20,12); }
		else if(V==1) { for(int32 I=0;I<4;++I) {L(10+I*3,5,10+I*3,16);} }
		else { Ring(13,10,5); Ring(19,10,4); L(1,10,8,10,2.f); }
		break;
	case EGlyph::Laser:
		Box(3,9,8,9); Ring(12,11,4); L(16,11,24,11); L(4,18,3,22);
		if(V==0) { L(19,7,23,5); L(19,15,23,17); }
		else if(V==2) { L(16,11,27,11,2.f); Ring(26,11,2); } // continuous beam held on a hot spot
		else { L(16,8,24,11); L(16,14,24,11); L(11,4,11,7); L(14,3,14,6); }
		break;
	case EGlyph::Rotary:
		Ring(8,12,6); for(int32 I=0;I<(V?5:3);++I) L(9,7+I*(V?2:4),23,7+I*(V?2:4)); L(20,5,20,19); L(6,18,4,23); if(V) Ring(7,12,2);
		break;
	case EGlyph::Flame:
		Box(2,5,6,15); Box(9,11,7,6); L(8,9,13,9); L(13,9,16,11); Fire(19,7);
		if(V) { L(4,2,7,2); Ring(13,19,3); }
		break;
	case EGlyph::Mortar:
		L(4,19,15,4,2.f); L(8,20,19,6,2.f); L(15,4,19,6); L(5,20,20,20); L(12,14,18,20);
		if(V) { L(1,17,11,2,2.f); L(11,2,14,3); L(4,22,21,22); }
		break;
	case EGlyph::Arc:
		Box(3,14,9,6); L(10,14,14,8); L(14,8,11,4); L(14,8,19,5); Bolt(17,9);
		if(V) { Ring(9,10,4); Bolt(2,1); L(17,3,23,2); }
		break;
	case EGlyph::Needle:
		Box(2,11,9,5); L(6,16,4,21); for(int32 I=0; I<(V?5:3);++I){float Yp=V?5+I*3:8+I*4; L(12,Yp,23,Yp); L(20,Yp-1,23,Yp);}
		break;
	case EGlyph::Grenade:
		Ring(8,14,5); Box(4,7,9,5); L(13,9,21,9); L(13,12,21,12); L(3,15,1,21);
		if(V==1) { Ring(18,3,1.5f); Ring(23,4,1.5f); Ring(21,18,1.5f); } if(V==2) Fire(18,14);
		break;
	case EGlyph::Plasma:
		Box(2,11,7,8); Ring(14,11,V?6:4); L(19,8,23,6); L(19,14,23,16); L(6,19,4,23);
		if(V){ Ring(14,11,2.5f); L(10,3,18,3); L(10,19,18,19); }
		break;
	}
}

FString ARobotDuelHUD::WeaponInfo(const ARobotPawn& R,const FRobotWeapon& Gun) const
{
	const auto& D=Gun.Fit.Def;const auto* Part=R.Part(Gun.PartKey);
	const FString Mount=Gun.Fit.Slot==TEXT("armL")?TEXT("Left arm"):Gun.Fit.Slot==TEXT("armR")?TEXT("Right arm"):Gun.Fit.Slot==TEXT("shoulderL")?TEXT("Left shoulder"):Gun.Fit.Slot==TEXT("shoulderR")?TEXT("Right shoulder"):TEXT("Weapon mount");
	const FString Fusion=D.bFused?TEXT(" / FUSION ")+URobotDuelDataSubsystem::TierLabel(D.FuseTier):TEXT("");
	FString Info=FString::Printf(TEXT("%s  MK%d%s\n%s / %s"),*D.Name,Gun.Fit.Level+1,*Fusion,*R.RobotName,*Mount);
	if(!D.Desc.IsEmpty())Info+=TEXT("\n")+D.Desc.Left(130)+(D.Desc.Len()>130?TEXT("..."):TEXT(""));
	Info+=FString::Printf(TEXT("\nDamage %.1f%s / hit | Penetration %.1f"),Gun.Fit.Damage,D.Pellets>1?*FString::Printf(TEXT(" x%d"),D.Pellets):TEXT(""),Gun.Fit.Pen);
	Info+=FString::Printf(TEXT("\nFire %.2f/s%s | Nominal DPS %.1f"),D.FireRate,D.Salvo>1?*FString::Printf(TEXT(" x%d burst"),D.Salvo):TEXT(""),Gun.Fit.Damage*D.Pellets*D.Salvo*D.FireRate);
	Info+=FRobotBallistics::Unlimited(D)?FString::Printf(TEXT("\nBest use %.0f m | Unlimited reach"),D.Range):FString::Printf(TEXT("\nFuel jet reach %.0f m"),D.Range);
	if(D.Speed>0.f)Info+=FString::Printf(TEXT(" | %.0f m/s"),D.Speed);
	if(D.Splash>0.f)Info+=FString::Printf(TEXT("\nBlast core %.1f m | light splash to %.1f m"),D.Splash,FRobotBlastModel::Reach(D.Splash));
	const bool Off=!Part || Part->bDestroyed;
	const FString State=Off?TEXT("Destroyed"):!Gun.HasShotHeatRoom()?FString::Printf(TEXT("Cooling for next shot: %.2f s"),Gun.HeatWaitSeconds()):!RobotWeaponHeatBudget::CoreRoom(R,Gun,Gun.SalvoLeft>0)?TEXT("Core cooling for next shot"):Gun.RecoveryLeft>0.f?FString::Printf(TEXT("Recovering %.2f s"),Gun.RecoveryLeft):TEXT("Ready to fire");
	Info+=FString::Printf(TEXT("\nHeat %.0f%% | %s"),Gun.HeatFraction()*100.f,*State);
	if(D.Kind==TEXT("beam"))Info+=FString::Printf(TEXT("\nBeam delivery %.0f%% | Dust/smoke loss %.0f%%"),Gun.LastBeamEfficiency*100.f,(1.f-Gun.LastDustTransmission)*100.f);
	if(R.IsPlayerControlled())Info+=Gun.Group=='L'?TEXT("\nFire: LMB"):Gun.Group=='R'?TEXT("\nFire: RMB"):TEXT("\nFire: Space");
	return Info;
}

void ARobotDuelHUD::DrawCompactWeapon(const ARobotPawn& R, const FRobotWeapon& Gun, float X, float Y, float W, float Height)
{
#if !UE_BUILD_SHIPPING
	WeaponRegions.Add({FBox2D(FVector2D(X,Y),FVector2D(X+W,Y+Height)),&R,Gun.Fit.Id});
#endif
	const FRobotPart* Part = R.Part(Gun.PartKey);
	const bool bOff = !Part || Part->bDestroyed;
	const int32 Mk = Gun.Fit.Level + 1;
	FLinearColor Tint = MkColor(Mk); if(bOff) Tint.A = 0.35f;
	const float IconSize = Height - 6.f * S, Gap = 7.f * S;
	DrawRect(FLinearColor(Tint.R * 0.09f, Tint.G * 0.09f, Tint.B * 0.09f, 0.9f), X, Y, IconSize, IconSize);
	DrawLoadoutIcon(Gun.Fit.Id, false, X+2.f*S, Y+2.f*S, IconSize-4.f*S, Tint);
	DrawPartDamageFlash(R,Gun.PartKey,X,Y,IconSize,IconSize,.7f);
	if(bOff) DrawLine(X, Y+IconSize, X+IconSize, Y, FLinearColor(1.f,0.3f,0.3f), 2.f*S);
	const float Load = FMath::Clamp(Gun.HeatFraction(), 0.f, 1.f);
	const FLinearColor HeatColor = bOff ? FLinearColor(0.55f,0.6f,0.65f) : Gun.bThermalLocked ? FLinearColor(1.f,0.3f,0.25f) : Gun.RecoveryLeft > 0.f ? FLinearColor(1.f,0.76f,0.25f) : HpColor(1.f-Load);
	const FString Status = bOff ? FString(TEXT("OFF")) : FString::Printf(TEXT("%.0f%%"), Load*100.f);
	float Sw=0.f, Sh=0.f; GetTextSize(Status,Sw,Sh,GEngine->GetMediumFont(),TextFontScale(0.82f));
	const float BindW=50.f*S,BindX=X+W-Sw-BindW-7.f*S;
	const float Tx=X+IconSize+Gap, Right=X+W, NameWidth=FMath::Max(12.f*S,BindX-Tx-5.f*S);
	RobotHudInput::Draw(*this,Gun.Group,BindX,Y,BindW,Height-8.f*S,bOff?FLinearColor(.55f,.6f,.65f,.45f):FLinearColor(.72f,.84f,.9f));
	const FString MkLabel=FString::Printf(TEXT(" MK%d"),Mk);
	float Mw=0.f,Mh=0.f; GetTextSize(MkLabel,Mw,Mh,GEngine->GetMediumFont(),TextFontScale(0.82f));
	const auto* Description=Weapon(Gun.Fit.Id);
	FString Name=Description ? FString(Description->Label) : Gun.Fit.Def.Name;
	float Nw=0.f,Nh=0.f;
	GetTextSize(Name,Nw,Nh,GEngine->GetMediumFont(),TextFontScale(0.82f));
	while(Name.Len()>1 && Nw+Mw>NameWidth) { Name.LeftChopInline(1); GetTextSize(Name+TEXT("…"),Nw,Nh,GEngine->GetMediumFont(),TextFontScale(0.82f)); }
	if(Name != (Description ? FString(Description->Label) : Gun.Fit.Def.Name)) Name+=TEXT("…");
	Text(Name,Tx,Y,bOff ? FLinearColor(0.55f,0.6f,0.65f) : LabelColor,0.82f);
	Text(MkLabel,Tx+Nw,Y,Tint,0.82f);
	Text(Status,Right,Y,HeatColor,0.82f,2);
	const float BarY=Y+Height-7.f*S, BarW=W-IconSize-Gap;
	DrawRect(FLinearColor(0.18f,0.22f,0.25f,0.9f),Tx,BarY,BarW,3.f*S);
	if(!bOff) DrawRect(HeatColor,Tx,BarY,BarW*Load,3.f*S);
	if(Hovered(X,Y,W,Height))
	{
		ItemTooltip=WeaponInfo(R,Gun);
	}
}

float ARobotDuelHUD::ModuleIconsHeight(const ARobotPawn& R, float Width) const
{
	if(R.Stats.Modules.IsEmpty()) return 0.f;
	const float Body=18.f*FMath::Clamp(Canvas->ClipY/1080.f,0.85f,1.4f);
	const float Tile=FMath::Max(24.f*S,Body*1.25f), Gap=4.f*S;
	const int32 Columns=FMath::Max(1,FMath::FloorToInt((Width+Gap)/(Tile+Gap)));
	return FMath::DivideAndRoundUp(R.Stats.Modules.Num(),Columns)*(Tile+Gap)+3.f*S;
}

void ARobotDuelHUD::DrawModuleIcons(const ARobotPawn& R, float X, float Y, float Width)
{
	const float Body=18.f*FMath::Clamp(Canvas->ClipY/1080.f,0.85f,1.4f);
	const float Tile=FMath::Max(24.f*S,Body*1.25f), Gap=4.f*S;
	const int32 Columns=FMath::Max(1,FMath::FloorToInt((Width+Gap)/(Tile+Gap)));
	const auto& Data=URobotDuelDataSubsystem::D(this);
	for(int32 I=0;I<R.Stats.Modules.Num();++I)
	{
		const auto& Module=R.Stats.Modules[I]; const auto* Def=Data.Modules.Find(Module.Id);
		const float Cx=X+(I%Columns)*(Tile+Gap), Cy=Y+(I/Columns)*(Tile+Gap);
		const auto Tint=MkColor(Module.Mk);
		DrawRect(FLinearColor(Tint.R*.08f,Tint.G*.08f,Tint.B*.08f,.95f),Cx,Cy,Tile,Tile);
		DrawLoadoutIcon(Module.Id,true,Cx+3.f*S,Cy+2.f*S,Tile-6.f*S,Tint);
		for(int32 P=0;P<FMath::Clamp(Module.Mk,1,6);++P) DrawRect(Tint,Cx+3.f*S+P*(Tile-6.f*S)/6.f,Cy+Tile-3.f*S,(Tile-6.f*S)/7.f,2.f*S);
		if(Hovered(Cx,Cy,Tile,Tile))
		{
			ItemTooltip=FString::Printf(TEXT("%s — MK%d"),Def?*Def->Name:*Module.Id,Module.Mk);
			if(Def && !Def->Desc.IsEmpty()) ItemTooltip+=TEXT(". ")+Def->Desc;
			if(R.ModuleComp){const FString Status=R.ModuleComp->StatusLine();if(!Status.IsEmpty())ItemTooltip+=TEXT("\n")+Status;}
		}
	}
}

void ARobotDuelHUD::DrawTeamMates(ARobotDuelGameMode* G)
{
	if(!G || (!G->IsTeamBattle() && !G->War) || (G->War && G->War->bShopOpen))return;
	const ARobotPawn* Me=G->LocalRobot();
	const int32 Team=G->IsWatchMode() && G->ViewedRobot()?G->ViewedRobot()->Team:Me?Me->Team:0;
	if(!Me)Me=G->ViewedRobot()?G->ViewedRobot():G->TeamRobot(Team);
	TArray<const ARobotPawn*> Mates;for(const ARobotPawn* R:G->Robots)if(R && R!=Me && R->Team==Team)Mates.Add(R);
	if(Mates.IsEmpty())return;
	TGuardValue<float> Layout(S,RobotHudLayout::Scale(Canvas->ClipY,UiScale));
	TGuardValue<float> Font(HudTextScale,HudTextScale*.9f);TGuardValue<bool> Readable(bStatusText,true);
	// Two columns keep 5v5 cards at the left edge. Short viewports use one shallow strip.
	const int32 Columns=Canvas->ClipY>=900.f && Mates.Num()>2?2:FMath::Min(4,Mates.Num());
	const int32 CardRows=FMath::DivideAndRoundUp(Mates.Num(),Columns);
	const float Cw=FMath::Min(220.f*S,(Canvas->ClipX-250.f*S-32.f*S-(Columns-1)*6.f*S)/Columns),Pad=7.f*S;
	const float Pixels=20.f*FMath::Clamp(Canvas->ClipY/1080.f,.85f,1.4f)*FMath::Clamp(HudTextScale,.8f,1.4f);
	const float Line=Pixels+3.f*S,Tile=22.f*S,Gap=3.f*S;
	const int32 IconCols=FMath::Max(1,FMath::FloorToInt((Cw-2.f*Pad+Gap)/(Tile+Gap)));
	int32 IconRows=1;for(const auto* R:Mates)IconRows=FMath::Max(IconRows,FMath::DivideAndRoundUp(R->Weapons.Num()+R->Stats.Modules.Num(),IconCols));
	const float GunY=2.f*Line+8.f*S,NoticeY=GunY+IconRows*(Tile+Gap)+3.f*S;
	const float Height=NoticeY+Line+5.f*S,BaseTop=Canvas->ClipY-42.f*S-CardRows*Height-(CardRows-1)*6.f*S;
	const double Now=GetWorld()->GetRealTimeSeconds();const auto& Data=URobotDuelDataSubsystem::D(this);
	for(int32 Card=0;Card<Mates.Num();++Card)
	{
		const auto& R=*Mates[Card];const float X=8.f*S+(Card%Columns)*(Cw+6.f*S),Top=BaseTop+(Card/Columns)*(Height+6.f*S);
		const int32 Idx=G->War?G->War->EconomyIndex(&R):INDEX_NONE;
		const FWarSide* Wallet=Idx>=0?&G->War->Economy(Idx):nullptr;
		if(Hovered(X,Top,Cw,Height))
		{
			ItemTooltip=R.RobotName+(Wallet?FString::Printf(TEXT(": %d credits, +%.0f/s"),FMath::FloorToInt(Wallet->Credits),Wallet->Rate):FString());
			if(Wallet)for(const auto& N:Wallet->Purchases)ItemTooltip+=TEXT("\n")+N.Text;
			if(G->War && G->War->SpawnProtectionRemaining(&R)>0.f)ItemTooltip+=TEXT("\nSpawn guard: +20% damage / 20% damage resistance");
		}
		const float Flash=Wallet && Wallet->Purchases.Num()?Wallet->Purchases.Last().Opacity(Now):0.f;
		Panel(X,Top,Cw,Height,FLinearColor(.02f,.035f,.05f,.9f),Flash>0.f?FLinearColor(.3f,.85f,.55f,.5f*Flash+.3f):FLinearColor(.28f,.48f,.65f,.7f));
		DrawRect(R.TeamColor,X,Top,2.f*S,Height);
		const float Health=R.IsOut()?0.f:R.Health01();const auto Tint=HpColor(Health);
		const float Ax=X+Pad,Ay=Top+5.f*S;
		auto BodyPart=[&](FName Key,float Bx,float By,float Bw,float Bh)
		{
			const auto* P=R.Part(Key);const float Hp=!R.IsOut() && P && !P->bDetached && !P->bDestroyed?P->Hp/FMath::Max(1.f,P->MaxHp):0.f;
			const float Px=Ax+Bx*S,Py=Ay+By*S,Pw=Bw*S,Ph=Bh*S;
			DrawRect(HpColor(Hp),Px,Py,Pw,Ph);DrawPartDamageFlash(R,Key,Px,Py,Pw,Ph,.5f);
		};
		BodyPart(TEXT("cockpit"),8,0,8,5);BodyPart(TEXT("torso"),5,7,14,9);
		BodyPart(TEXT("armL"),0,7,3,11);BodyPart(TEXT("armR"),21,7,3,11);
		BodyPart(TEXT("legL"),5,18,5,7);BodyPart(TEXT("legR"),14,18,5,7);
		Text(R.RobotName,X+35.f*S,Top+5.f*S,LabelColor,.82f,0,false,Cw-106.f*S);
		const FString Credits=!Wallet?FString(TEXT("Arena")):Wallet->Credits>=1000.f?FString::Printf(TEXT("%.1fk"),Wallet->Credits/1000.f):FString::FromInt(FMath::FloorToInt(Wallet->Credits));
		Text(Credits,X+Cw-Pad,Top+5.f*S,FLinearColor(1.f,.84f,.36f),.82f,2,false,66.f*S);
		Text(R.IsOut()?(Wallet?FString::Printf(TEXT("Back %ds"),FMath::Max(0,FMath::CeilToInt(Wallet->RespawnAt-G->War->T))):FString(TEXT("OUT"))):FString::Printf(TEXT("HP %.0f%%"),Health*100.f),X+35.f*S,Top+5.f*S+Line,R.IsOut()?FLinearColor(1.f,.5f,.35f):Tint,.82f,0,false,Cw-89.f*S);
		if(Wallet)Text(FString::Printf(TEXT("+%.0f/s"),Wallet->Rate),X+Cw-Pad,Top+5.f*S+Line,FLinearColor(.64f,.73f,.8f),.82f,2);
		Bar(X+Pad,Top+GunY-3.f*S,Cw-2.f*Pad,2.f*S,Health,Tint);
		auto Icon=[&](const FString& Id,bool Module,int32 Mk,float Ix,float Iy,bool Off)
		{
			FLinearColor Color=MkColor(Mk);if(Off)Color.A=.3f;
			DrawRect(FLinearColor(Color.R*.09f,Color.G*.09f,Color.B*.09f,.9f),Ix,Iy,Tile,Tile);
			DrawLoadoutIcon(Id,Module,Ix+3.f*S,Iy+2.f*S,Tile-6.f*S,Color);
			for(int32 P=0;P<FMath::Clamp(Mk,1,6);++P)DrawRect(Color,Ix+3.f*S+P*(Tile-6.f*S)/6.f,Iy+Tile-3.f*S,(Tile-6.f*S)/7.f,2.f*S);
			if(Wallet)for(int32 N=Wallet->Purchases.Num()-1;N>=0;--N){const auto& Notice=Wallet->Purchases[N];if(Notice.IconId==Id && Notice.bModule==Module && Notice.Opacity(Now)>0.f){Outline(Ix,Iy,Tile,Tile,FLinearColor(.4f,1.f,.65f,Notice.Opacity(Now)),1.5f*S);break;}}
			if(Off)DrawLine(Ix,Iy+Tile,Ix+Tile,Iy,FLinearColor(1.f,.35f,.25f),2.f*S);
			if(Hovered(Ix,Iy,Tile,Tile))
			{
				const auto* W=Data.Weapons.Find(Id);const auto* M=Data.Modules.Find(Id);
				ItemTooltip=R.RobotName+TEXT(": ")+(Module?(M?M->Name:Id):(W?W->Name:Id))+FString::Printf(TEXT(" MK%d%s"),Mk,Off?TEXT(" (disabled)"):TEXT(""));
			}
		};
		int32 Item=0;
		for(const auto& Gun:R.Weapons)
		{
			const auto* Part=R.Part(Gun.PartKey);
			Icon(Gun.Fit.Id,false,Gun.Fit.Level+1,X+Pad+(Item%IconCols)*(Tile+Gap),Top+GunY+(Item/IconCols)*(Tile+Gap),R.IsOut() || !Part || Part->bDestroyed);++Item;
		}
		for(const auto& M:R.Stats.Modules)
		{
			Icon(M.Id,true,M.Mk,X+Pad+(Item%IconCols)*(Tile+Gap),Top+GunY+(Item/IconCols)*(Tile+Gap),R.IsOut());++Item;
		}
		if(Wallet && G->War->SpawnProtectionRemaining(&R)>0.f)
			Text(FString::Printf(TEXT("Guard %ds"),FMath::CeilToInt(G->War->SpawnProtectionRemaining(&R))),X+Pad,Top+NoticeY,FLinearColor(.55f,.85f,1.f),.82f,0,false,Cw-2.f*Pad);
		else if(Wallet)for(int32 I=Wallet->Purchases.Num()-1;I>=0;--I)
		{
			const auto& N=Wallet->Purchases[I];const float Alpha=N.Opacity(Now);if(Alpha<=0.f)continue;
			DrawRect(FLinearColor(.16f,.75f,.38f,.15f*Alpha),X+4.f*S,Top+NoticeY-2.f*S,Cw-8.f*S,Line);
			Text(N.Text,X+Pad,Top+NoticeY,FLinearColor(.65f,1.f,.77f,Alpha),.82f,0,false,Cw-2.f*Pad);
			break;
		}
	}
}

bool ARobotDuelHUD::DrawIconGallery()
{
	const int32 Page=IconGallery.GetValueOnGameThread(); if(Page==0) return false;
	const float W=Canvas->ClipX,H=Canvas->ClipY;
	DrawRect(FLinearColor(.025f,.035f,.05f,.98f),0,0,W,H);
	TGuardValue<bool> Status(bStatusText,true); TGuardValue<float> Font(HudTextScale,.8f);
	Text(Page==1?TEXT("WEAPONS — unique silhouettes, MK1 white"):TEXT("MODULES — unique silhouettes"),W*.5f,8.f,LabelColor,.9f,1);
	const int32 Count=Page==1?UE_ARRAY_COUNT(Weapons):UE_ARRAY_COUNT(Modules), Columns=Page==1?6:5, Rows=FMath::DivideAndRoundUp(Count,Columns);
	const float CellW=(W-24.f)/Columns, CellH=(H-88.f)/Rows;
	for(int32 I=0;I<Count;++I)
	{
		const float X=12.f+(I%Columns)*CellW,Y=42.f+(I/Columns)*CellH, Size=FMath::Min(CellW*.4f,CellH*.66f);
		const FString Id=Page==1?Weapons[I].Id:Modules[I];
		DrawLoadoutIcon(Id,Page!=1,X+(CellW-Size)*.5f,Y,Size,FLinearColor::White);
		Text(Id,X+CellW*.5f,Y+Size+4.f,LabelColor,.82f,1,false,CellW-8.f);
	}
	for(int32 Mk=1;Mk<=6;++Mk) {float X=12.f+(Mk-1)*(W-24.f)/6.f; DrawLoadoutIcon(TEXT("mg"),false,X,H-33.f,24.f,MkColor(Mk)); Text(FString::Printf(TEXT("MK%d"),Mk),X+30.f,H-30.f,MkColor(Mk),.82f);}
	static bool Logged=false;
	if(!Logged)
	{
		Logged=true; int32 Missing=0; const auto& Data=URobotDuelDataSubsystem::D(this);
		for(const auto& Pair:Data.Weapons) if(!Weapon(Pair.Key)) ++Missing;
		for(const auto& Pair:Data.Modules) {bool Found=false; for(auto Id:Modules) Found|=Pair.Key==Id; if(!Found) ++Missing;}
		UE_LOG(LogTemp,Display,TEXT("HUD_ICON_COVERAGE weapons=%d modules=%d missing=%d"),Data.Weapons.Num(),Data.Modules.Num(),Missing);
	}
	return true;
}
