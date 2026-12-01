#include "RobotDuelHUD.h"
#include "RobotPawn.h"
#include "Engine/World.h"

void ARobotDuelHUD::UpdatePartDamageFeedback(ARobotDuelGameMode* G)
{
	const double Now=GetWorld()->GetRealTimeSeconds();
	for(auto It=PartDamageFlashes.CreateIterator();It;++It)if(!It.Key().IsValid())It.RemoveCurrent();
	for(const ARobotPawn* R:G->Robots)
	{
		if(!IsValid(R))continue;
		auto& RobotFlashes=PartDamageFlashes.FindOrAdd(R);
		for(const auto& Pair:R->Parts)
		{
			const auto& Part=Pair.Value;
			float Hp=Part.bDestroyed || Part.bDetached?0.f:FMath::Clamp(Part.Hp,0.f,Part.MaxHp),Max=Part.MaxHp;
			// Armor-only damage should light up the part it protects as well.
			for(const auto& Tile:R->Tiles)if(Tile.Zone==Pair.Key){Max+=Tile.MaxHp;Hp+=Tile.bAlive?FMath::Clamp(Tile.Hp,0.f,Tile.MaxHp):0.f;}
			if(Pair.Key==TEXT("cockpit")){Hp+=FMath::Clamp(R->PilotHp,0.f,R->PilotMax);Max+=R->PilotMax;}
			auto* Flash=RobotFlashes.Find(Pair.Key);
			if(!Flash){FRobotPartDamageFlash Initial;Initial.PreviousHp=Hp;Initial.PreviousMax=Max;RobotFlashes.Add(Pair.Key,Initial);continue;}
			const float Lost=Flash->PreviousHp-Hp;
			// Refits and stat/perk changes establish a new baseline, rather than faking a hit.
			if(Lost>.01f && FMath::IsNearlyEqual(Max,Flash->PreviousMax,.1f))
			{
				const float Severity=FMath::Clamp(FMath::Sqrt(FMath::Max(Lost/FMath::Max(1.f,Max*.25f),Lost/160.f)),.12f,1.f);
				const float Recent=Now-Flash->AtReal<.18?Flash->Strength*.5f:0.f;
				Flash->Strength=FMath::Min(1.f,FMath::Max(Severity,Recent)+Severity*.12f);Flash->AtReal=Now;
			}
			Flash->PreviousHp=Hp;Flash->PreviousMax=Max;
		}
	}
}

void ARobotDuelHUD::DrawPartDamageFlash(const ARobotPawn& R,FName Part,float X,float Y,float W,float H,float SizeScale)
{
	const auto* RobotFlashes=PartDamageFlashes.Find(&R);if(!RobotFlashes)return;
	const auto* Flash=RobotFlashes->Find(Part);if(!Flash || Flash->Strength<=0.f)return;
	const float Age=GetWorld()->GetRealTimeSeconds()-Flash->AtReal,Duration=.65f+.55f*Flash->Strength;
	if(Age<0.f || Age>=Duration)return;
	const float Envelope=FMath::Pow(1.f-Age/Duration,1.2f);
	const float Blink=.4f+.6f*FMath::Square(FMath::Cos(Age*PI*3.f));
	const float Alpha=Flash->Strength*Envelope*Blink;
	const float Unit=FMath::Clamp(S,.85f,1.4f)*SizeScale,Pad=1.1f*Unit;
	const float Thickness=(1.2f+4.f*Flash->Strength)*Unit;
	DrawRect(FLinearColor(1.f,.035f,.015f,.18f*Alpha),X,Y,W,H);
	Outline(X-Pad,Y-Pad,W+2.f*Pad,H+2.f*Pad,FLinearColor(1.f,.065f,.03f,Alpha),Thickness);
}
