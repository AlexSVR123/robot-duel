#include "RobotMastery.h"

#include "RobotCombat.h"
#include "RobotCosmetics.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotProfile.h"
#include "RobotRewards.h"

namespace
{
	const int64 MaxCount = 1000000000; // the profile's own limit for a count

	FString Num(int64 N) { return FText::AsNumber(N).ToString(); }

	int32 BestLevel(const TArray<int32>& Thresholds, const FMasteryRules& Rules, const TMap<FString, int32>& Damage, const TMap<FString, int32>& Kills)
	{
		int32 Best = 0;
		for (const TPair<FString, int32>& D : Damage) Best = FMath::Max(Best, FRobotMastery::Level(Thresholds, FRobotMastery::Points(Rules, D.Value, Kills.FindRef(D.Key))));
		for (const TPair<FString, int32>& K : Kills) if (!Damage.Contains(K.Key)) Best = FMath::Max(Best, FRobotMastery::Level(Thresholds, FRobotMastery::Points(Rules, 0, K.Value)));
		return Best;
	}
}

int64 FRobotMastery::Points(const FMasteryRules& Rules, int64 Damage, int64 Kills)
{
	return FMath::Max<int64>(0, Damage) + FMath::RoundToInt64(double(FMath::Max<int64>(0, Kills)) * FMath::Max(0.f, Rules.KillPoints));
}

int32 FRobotMastery::Level(const TArray<int32>& Thresholds, int64 Points)
{
	int32 L = 0;
	int64 Last = 0;
	for (const int32 T : Thresholds)
	{
		if (T <= Last || Points < T) break; // thresholds must rise; a bad entry ends the ladder
		Last = T;
		++L;
	}
	return L;
}

int32 FRobotMastery::MaxLevel(const TArray<int32>& Thresholds)
{
	return Level(Thresholds, MAX_int64);
}

bool FRobotMastery::LevelSpan(const TArray<int32>& Thresholds, int32 InLevel, int64& OutFrom, int64& OutTo)
{
	OutFrom = InLevel > 0 && Thresholds.IsValidIndex(InLevel - 1) ? Thresholds[InLevel - 1] : 0;
	OutTo = OutFrom;
	if (!Thresholds.IsValidIndex(InLevel) || Thresholds[InLevel] <= OutFrom) return false;
	OutTo = Thresholds[InLevel];
	return true;
}

FString FRobotMastery::LevelName(const FMasteryRules& Rules, int32 InLevel)
{
	if (InLevel <= 0) return TEXT("Unranked");
	return Rules.LevelNames.IsValidIndex(InLevel - 1) ? Rules.LevelNames[InLevel - 1] : FString::Printf(TEXT("Level %d"), InLevel);
}

int64 FRobotMastery::GunPoints(const FMasteryRules& Rules, const FRobotProfile& Profile, const FString& Gun)
{
	return Points(Rules, Profile.GunMastery.FindRef(Gun), Profile.GunKills.FindRef(Gun));
}

int64 FRobotMastery::FramePoints(const FMasteryRules& Rules, const FRobotProfile& Profile, const FString& Frame)
{
	return Points(Rules, Profile.FrameMastery.FindRef(Frame), Profile.FrameKills.FindRef(Frame));
}

int32 FRobotMastery::GunLevel(const FMasteryRules& Rules, const FRobotProfile& Profile, const FString& Gun)
{
	return Level(Rules.Gun, GunPoints(Rules, Profile, Gun));
}

int32 FRobotMastery::FrameLevel(const FMasteryRules& Rules, const FRobotProfile& Profile, const FString& Frame)
{
	return Level(Rules.Frame, FramePoints(Rules, Profile, Frame));
}

bool FRobotMastery::Add(const FRobotDuelData& Data, FRobotProfile& Profile, const TMap<FString, FRobotItemTally>& Match, TArray<FString>* OutLines, int32 MaxLines)
{
	const FMasteryRules& Rules = Data.Mastery;
	struct FChange { FString Id, Name; bool bGun = false; int64 Gain = 0, Points = 0; int32 Before = 0, After = 0; };
	TArray<FChange> Changes;
	const int32 AnyGunBefore = BestLevel(Rules.Gun, Rules, Profile.GunMastery, Profile.GunKills);
	const int32 AnyFrameBefore = BestLevel(Rules.Frame, Rules, Profile.FrameMastery, Profile.FrameKills);

	for (const TPair<FString, FRobotItemTally>& Entry : Match)
	{
		FString Kind, Id;
		if (!Entry.Key.Split(TEXT(":"), &Kind, &Id) || Id.IsEmpty()) continue;
		const bool bGun = Kind == TEXT("gun");
		if (!bGun && Kind != TEXT("frame")) continue;
		const FWeaponDef* Gun = bGun ? Data.Weapons.Find(Id) : nullptr;
		const FChassisDef* Frame = bGun ? nullptr : Data.Chassis.Find(Id);
		if (!Gun && !Frame) continue; // not in this build's data: nothing to master
		const int64 Damage = FMath::IsFinite(Entry.Value.Dmg) ? FMath::RoundToInt64(FMath::Max(0.f, Entry.Value.Dmg)) : 0;
		const int64 Kills = FMath::Max(0, Entry.Value.Kills);
		if (Damage == 0 && Kills == 0) continue;
		TMap<FString, int32>& DamageMap = bGun ? Profile.GunMastery : Profile.FrameMastery;
		TMap<FString, int32>& KillMap = bGun ? Profile.GunKills : Profile.FrameKills;
		const TArray<int32>& Steps = bGun ? Rules.Gun : Rules.Frame;
		FChange C;
		C.Id = Id; C.bGun = bGun; C.Name = Gun ? Gun->Name : Frame->Name;
		const int64 Was = Points(Rules, DamageMap.FindRef(Id), KillMap.FindRef(Id));
		C.Before = Level(Steps, Was);
		if (Damage > 0) DamageMap.Add(Id, int32(FMath::Min<int64>(MaxCount, int64(DamageMap.FindRef(Id)) + Damage)));
		if (Kills > 0) KillMap.Add(Id, int32(FMath::Min<int64>(MaxCount, int64(KillMap.FindRef(Id)) + Kills)));
		C.Points = Points(Rules, DamageMap.FindRef(Id), KillMap.FindRef(Id));
		C.Gain = C.Points - Was;
		C.After = Level(Steps, C.Points);
		Changes.Add(MoveTemp(C));
	}
	if (Changes.IsEmpty()) return false;
	if (!OutLines) return true;

	// level-ups first (highest level first), then the largest gains
	Changes.Sort([](const FChange& A, const FChange& B)
	{
		const bool UpA = A.After > A.Before, UpB = B.After > B.Before;
		if (UpA != UpB) return UpA;
		if (UpA && A.After != B.After) return A.After > B.After;
		return A.Gain > B.Gain;
	});
	const int32 AnyGunAfter = BestLevel(Rules.Gun, Rules, Profile.GunMastery, Profile.GunKills);
	const int32 AnyFrameAfter = BestLevel(Rules.Frame, Rules, Profile.FrameMastery, Profile.FrameKills);
	TArray<FString> Lines, Unlocked;
	for (const FChange& C : Changes)
	{
		const TArray<int32>& Steps = C.bGun ? Rules.Gun : Rules.Frame;
		if (C.After > C.Before)
		{
			Lines.Add(FString::Printf(TEXT("%s mastery %d: %s"), *C.Name, C.After, *LevelName(Rules, C.After)));
			// what the new level lets the pilot wear on this frame or gun
			for (const FCosmeticItem& Item : Data.Cosmetics.Items)
				if (Item.Unlock.Type == TEXT("mastery") && Item.Unlock.Key == (C.bGun ? TEXT("gun") : TEXT("frame")) && Item.Unlock.Level > C.Before && Item.Unlock.Level <= C.After
					&& FRobotCosmetics::Fits(Data, Item, Item.Kind, C.Id))
					Unlocked.AddUnique(FString::Printf(TEXT("Unlocked for %s: %s"), *C.Name, *Item.Name));
		}
		else
		{
			int64 From = 0, To = 0;
			Lines.Add(LevelSpan(Steps, C.After, From, To)
				? FString::Printf(TEXT("%s mastery +%s   (level %d, %s / %s)"), *C.Name, *Num(C.Gain), C.After, *Num(C.Points), *Num(To))
				: FString::Printf(TEXT("%s mastery +%s   (level %d, top)"), *C.Name, *Num(C.Gain), C.After));
		}
	}
	for (const FCosmeticItem& Item : Data.Cosmetics.Items)
	{
		if (Item.Unlock.Type != TEXT("mastery")) continue;
		const bool bAnyGun = Item.Unlock.Key == TEXT("anyGun"), bAnyFrame = Item.Unlock.Key == TEXT("anyFrame");
		if ((bAnyGun && Item.Unlock.Level > AnyGunBefore && Item.Unlock.Level <= AnyGunAfter) || (bAnyFrame && Item.Unlock.Level > AnyFrameBefore && Item.Unlock.Level <= AnyFrameAfter))
			Unlocked.AddUnique(TEXT("Unlocked: ") + Item.Name);
	}
	// unlocks sit right under the level-ups; the plain gains fill what room is left
	int32 Ups = 0;
	for (const FChange& C : Changes) Ups += C.After > C.Before ? 1 : 0;
	for (int32 I = 0; I < Unlocked.Num(); ++I) Lines.Insert(Unlocked[I], FMath::Min(Ups + I, Lines.Num()));
	const int32 Room = FMath::Max(1, MaxLines);
	if (Lines.Num() > Room)
	{
		const int32 More = Lines.Num() - (Room - 1);
		Lines.SetNum(Room - 1);
		Lines.Add(FString::Printf(TEXT("and %d more in the hangar"), More));
	}
	OutLines->Append(Lines);
	return true;
}

void FRobotMastery::Award(ARobotDuelGameMode* G, FRobotProfile& Profile, FRobotMatchSummary& Summary)
{
	const ARobotPawn* Me = G ? G->LocalRobot() : nullptr;
	if (!Me) return;
	TMap<FString, FRobotItemTally> Match;
	Me->MasteryTotals(Match);
	Add(URobotDuelDataSubsystem::D(G), Profile, Match, &Summary.Mastery);
}

// ------------------------------------------------------------------ which gun did it

int32 FRobotGunCredit::Depth = 0;

FRobotGunCredit::FRobotGunCredit(ARobotPawn* InOwner, const FRobotShot& Shot)
{
	bOuter = Depth++ == 0;
	if (!bOuter || !InOwner || Shot.WeaponKey.IsNone()) return;
	Owner = InOwner;
	WeaponKey = Shot.WeaponKey;
	Dmg = InOwner->Tally.Dmg;
	Kills = InOwner->Tally.Kills;
}

FRobotGunCredit::~FRobotGunCredit()
{
	--Depth;
	ARobotPawn* R = bOuter ? Owner.Get() : nullptr;
	if (!R) return;
	const float MoreDmg = R->Tally.Dmg - Dmg;
	const int32 MoreKills = R->Tally.Kills - Kills;
	if (MoreDmg <= 0.f && MoreKills <= 0) return;
	// drones, bomblets and supers carry keys that are no gun on the robot: their work counts for the frame only
	for (const FRobotWeapon& W : R->Weapons)
		if (W.PartKey == WeaponKey && !W.Fit.Id.IsEmpty())
		{
			FRobotItemTally& T = R->ItemTally.FindOrAdd(TEXT("gun:") + W.Fit.Id);
			T.Dmg += FMath::Max(0.f, MoreDmg);
			T.Kills += FMath::Max(0, MoreKills);
			return;
		}
}
