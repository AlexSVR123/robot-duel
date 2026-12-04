#pragma once
#include "CoreMinimal.h"
#include "RobotWar.h"
#include "Misc/Crc.h"

/** Local view state only. Transactions always carry exact IDs to War::Buy. */
struct FRobotShopKeyboardState
{
	struct FEntry { FString Id, Slot; int32 Tab=0, Arg=0, Cost=-1; };
	bool bCategories=true, bPending=false;
	int32 Category=0, Batch=0, Buyer=INDEX_NONE;
	uint64 Frame=MAX_uint64;
	TWeakObjectPtr<ARobotWar> War;
	FString Signature, PendingSignature, PendingExisting, Note;
	TArray<FEntry> Entries;
	FWarItem Pending;
	int32 PendingCost=0;
	uint32 Stamp=0,PendingStamp=0;
	static uint32 LoadoutStamp(const FWarSide& P)
	{
		FString Out;auto Add=[&](const FString& S){Out+=FString::FromInt(S.Len())+TEXT(":")+S;};
		Add(P.Lo.Chassis);Add(P.Lo.Legs);Add(P.Lo.Reactor);Add(P.Lo.Armor);
		TArray<FString> Keys;P.Lo.Weapons.GetKeys(Keys);Keys.Sort();Add(FString::FromInt(Keys.Num()));for(const auto& Key:Keys){Add(Key);Add(P.Lo.Weapons.FindRef(Key));}
		Add(FString::FromInt(P.Lo.Modules.Num()));for(const auto& Id:P.Lo.Modules)Add(Id);
		for(const auto* Map:{&P.Mk,&P.Wl,&P.Pmk}){Keys.Reset();Map->GetKeys(Keys);Keys.Sort();Add(FString::FromInt(Keys.Num()));for(const auto& Key:Keys){Add(Key);Add(FString::FromInt(Map->FindRef(Key)));}}
		return FCrc::StrCrc32(*Out);
	}
	void Invalidate(bool bCancel=true)
	{
		Frame=MAX_uint64;Entries.Reset();
		if(bCancel){bPending=false;PendingSignature.Reset();PendingExisting.Reset();}
	}
};
