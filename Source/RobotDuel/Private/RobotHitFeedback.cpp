#include "RobotHitFeedback.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "Engine/World.h"

namespace{TMap<TWeakObjectPtr<const ARobotPawn>,FRobotHitSignal> HitSignals;}

void FRobotHitFeedback::Confirm(ARobotPawn* Source,const ARobotPawn* Enemy,float Amount,bool Shield)
{
	// Callers confirm accepted contacts. A remote drone can be vulnerable while its owner is shop-safe.
	if(!IsValid(Source) || !IsValid(Enemy) || Amount<=0.f || !Source->IsPlayerControlled() || Source==Enemy || Source->Team==Enemy->Team || Source->GetWorld()!=Enemy->GetWorld())return;
	if(Source->GetNetMode()!=NM_Client)if(auto* PC=Cast<ARobotPlayerController>(Source->GetController());PC && !PC->IsLocalController()){PC->ClientConfirmedHit(const_cast<ARobotPawn*>(Enemy),Amount,Shield);return;}
	if(HitSignals.Num()>16)for(auto I=HitSignals.CreateIterator();I;++I)if(!I.Key().IsValid())I.RemoveCurrent();
	auto& S=HitSignals.FindOrAdd(Source);const double Now=Source->GetWorld()->GetRealTimeSeconds();const float Strength=FMath::Clamp(.35f+.65f*FMath::Sqrt(Amount/50.f),.35f,1.f);
	if(Now-S.Started>=.12){S.Started=Now;S.Strength=Strength;}else S.Strength=FMath::Max(S.Strength,Strength);
	S.Shield=Shield;++S.Serial;
}
FRobotHitSignal FRobotHitFeedback::Signal(const ARobotPawn* Source){const auto* S=HitSignals.Find(Source);return S?*S:FRobotHitSignal();}
FRobotHitPulse FRobotHitFeedback::Sample(const FRobotHitSignal& S,double Now)
{
	FRobotHitPulse Out;const float Age=float(Now-S.Started);if(Age<0.f || Age>.42f || !S.Serial)return Out;
	Out.Beat=FMath::Clamp(FMath::Exp(-FMath::Square((Age-.045f)/.025f))+.6f*FMath::Exp(-FMath::Square((Age-.17f)/.045f)),0.f,1.f)*S.Strength;
	Out.Opacity=FMath::Pow(1.f-Age/.42f,1.3f)*S.Strength;Out.Shield=S.Shield;return Out;
}
