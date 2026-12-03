#include "RobotNames.h"
#include "RobotHudInput.h"
#include "RobotLocale.h"
#include "RobotPawn.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerState.h"

namespace
{
	// Names seen as a pilot's name in this world. When a player leaves, the AI
	// takes the robot and the pilot field is cleared, but the robot and the
	// battle log keep the name that player typed.
	TArray<FString> SeenPeople;
	// Names of the robots no person flies, as the game wrote them.
	TArray<FString> SeenLabels;
	TWeakObjectPtr<UWorld> SeenWorld;
	uint64 SeenFrame = MAX_uint64;
	constexpr int32 SeenPeopleMax = 64;

	// FString::operator== ignores case. "Major" and "major" are two names.
	bool HasName(const TArray<FString>& Names, const FString& Name)
	{
		for (const FString& Known : Names)
			if (Known.Equals(Name, ESearchCase::CaseSensitive)) return true;
		return false;
	}

	void CollectNames(UWorld* World)
	{
		if (SeenWorld.Get() != World)
		{
			SeenWorld = World;
			SeenPeople.Reset();
			SeenLabels.Reset();
			SeenFrame = MAX_uint64;
		}
		if (!World || SeenFrame == GFrameCounter) return;
		SeenFrame = GFrameCounter;
		for (TActorIterator<ARobotPawn> It(World); It; ++It)
		{
			const FString& Typed = It->NetSpawn.Pilot;
			if (!Typed.IsEmpty() && SeenPeople.Num() < SeenPeopleMax && !HasName(SeenPeople, Typed)) SeenPeople.Add(Typed);
		}
		SeenLabels.Reset();
		for (TActorIterator<ARobotPawn> It(World); It; ++It)
		{
			const FString& Label = It->RobotName;
			if (!Label.IsEmpty() && !HasName(SeenPeople, Label) && !HasName(SeenLabels, Label)) SeenLabels.Add(Label);
		}
	}
}

namespace RobotNames
{
bool IsPerson(UWorld* World, const FString& Name)
{
	CollectNames(World);
	return HasName(SeenPeople, Name);
}

FString Shown(UWorld* World, const FString& Name)
{
	return FRobotLocale::Name(Name, IsPerson(World, Name)).Text;
}

FString Shown(const ARobotPawn& Robot)
{
	const FString& Typed = Robot.NetSpawn.Pilot;
	const bool bPerson = (!Typed.IsEmpty() && Typed.Equals(Robot.RobotName, ESearchCase::CaseSensitive)) || IsPerson(Robot.GetWorld(), Robot.RobotName);
	return FRobotLocale::Name(Robot.RobotName, bPerson).Text;
}

FString Pilot(const ARobotPawn& Robot)
{
	const FString Name = RobotHudInput::PlayerName(Robot);
	const APlayerState* State = Robot.GetPlayerState();
	const bool bTyped = !Robot.NetSpawn.Pilot.IsEmpty() || (State && !State->GetPlayerName().IsEmpty());
	return FRobotLocale::Name(Name, bTyped || IsPerson(Robot.GetWorld(), Robot.RobotName)).Text;
}

FString Line(UWorld* World, const FString& Source)
{
	if (!FRobotLocale::IsRussian()) return Source;
	CollectNames(World);
	return FRobotLocale::TrLine(Source, SeenPeople, SeenLabels);
}

FString Tooltip(UWorld* World, const FString& Source)
{
	if (!FRobotLocale::IsRussian()) return Source;
	CollectNames(World);
	int32 Break = INDEX_NONE;
	// A weapon's tooltip names the weapon first and its robot on the second line.
	if (Source.FindChar(TEXT('\n'), Break) && !FRobotLocale::LedByName(Source, SeenPeople, SeenLabels))
	{
		const FString Rest = Source.Mid(Break + 1);
		if (FRobotLocale::LedByName(Rest, SeenPeople, SeenLabels))
			return FRobotLocale::Tr(Source.Left(Break)) + TEXT("\n") + FRobotLocale::TrLine(Rest, SeenPeople, SeenLabels);
	}
	return FRobotLocale::TrLine(Source, SeenPeople, SeenLabels);
}
}
