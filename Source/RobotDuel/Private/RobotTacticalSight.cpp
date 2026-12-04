// RobotTacticalSight.h: what a person could see or hear of the enemy, from what is true about it.
#include "RobotTacticalSight.h"

namespace RobotTacticalSight
{
	FRobotTacticalEnemy Gate(const FRobotTacticalTruth& Truth, ERobotObserve Mode)
	{
		FRobotTacticalEnemy E;
		E.bVisible = Truth.bSees;
		const bool bFiring = Truth.LastShotAge < FiringS;
		// gunfire carries through walls; a muzzle flash only in sight
		E.bFiringHeard = bFiring && Truth.Distance < GunfireM;
		E.bFiringSeen = bFiring && Truth.bSees;
		// the kit is public: every gun, where it sits and its codex numbers
		for (const FRobotTacticalTruthGun& T : Truth.Guns)
		{
			FRobotTacticalGun& G = E.Guns.AddDefaulted_GetRef();
			G.Id = T.Id; G.Slot = T.Slot; G.Mount = T.Mount; G.Part = T.Part;
			G.Dps = T.Dps; G.Range = T.Range; G.bEnergy = T.bEnergy;
		}
		if (!Truth.bSees) return E;

		E.Pos = Truth.Pos;
		E.Dist = Truth.Distance;
		E.Lost = Truth.Lost;
		E.bPanel = Mode == ERobotObserve::Panel;
		if (E.bPanel)
		{
			E.CoreHeat = Truth.CoreHeat;
			E.bOverheated = Truth.bOverheated;
			E.Parts = Truth.Parts;
		}
		for (int32 I = 0; I < Truth.Guns.Num(); ++I)
		{
			const FRobotTacticalTruthGun& T = Truth.Guns[I];
			FRobotTacticalGun& G = E.Guns[I];
			G.bLost = T.bLost;
			if (T.bLost) continue; // a gun that is gone shows no heat and makes no smoke
			if (E.bPanel) { G.Heat = T.Heat; G.bLocked = T.bLocked; }
			G.bSmoke = T.Heat > SmokeAbove;
			if (T.bEnergy)
			{
				G.Glow = T.Heat > GlowWhite ? 3 : T.Heat > GlowOrange ? 2 : T.Heat > GlowDull ? 1 : 0;
				G.bVent = T.bLocked;
			}
		}
		return E;
	}

	FString Describe(const FRobotTacticalEnemy& E)
	{
		auto Flag = [](bool bOn) { return bOn ? 1 : 0; };
		FString S = FString::Printf(TEXT("visible=%d pos=%.3f,%.3f dist=%.3f seen=%d heard=%d panel=%d core=%.3f over=%d"),
			Flag(E.bVisible), E.Pos.X, E.Pos.Y, E.Dist, Flag(E.bFiringSeen), Flag(E.bFiringHeard), Flag(E.bPanel), E.CoreHeat, Flag(E.bOverheated));
		TArray<FName> Keys;
		E.Parts.GetKeys(Keys);
		Keys.Sort([](const FName& A, const FName& B) { return A.LexicalLess(B); });
		for (const FName& K : Keys) S += FString::Printf(TEXT(" part:%s=%.3f"), *K.ToString(), E.Parts.FindChecked(K));
		for (const FName& K : E.Lost) S += FString::Printf(TEXT(" lost:%s"), *K.ToString());
		for (const FRobotTacticalGun& G : E.Guns)
			S += FString::Printf(TEXT(" gun:%s/%s/%s/%s dps=%.3f range=%.3f energy=%d gone=%d heat=%.3f locked=%d smoke=%d glow=%d vent=%d"),
				*G.Id, *G.Slot.ToString(), *G.Mount.ToString(), *G.Part.ToString(), G.Dps, G.Range, Flag(G.bEnergy), Flag(G.bLost), G.Heat, Flag(G.bLocked), Flag(G.bSmoke), G.Glow, Flag(G.bVent));
		return S;
	}

	const TCHAR* ObserveName(ERobotObserve Mode)
	{
		return Mode == ERobotObserve::Panel ? TEXT("panel") : TEXT("cues");
	}

	bool ParseObserve(const FString& Name, ERobotObserve& Out)
	{
		if (Name.Equals(TEXT("panel"), ESearchCase::IgnoreCase)) { Out = ERobotObserve::Panel; return true; }
		if (Name.Equals(TEXT("cues"), ESearchCase::IgnoreCase)) { Out = ERobotObserve::Cues; return true; }
		return false;
	}
}
