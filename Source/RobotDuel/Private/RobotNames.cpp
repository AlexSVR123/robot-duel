#include "RobotNames.h"
#include "RobotHudInput.h"
#include "RobotLocale.h"
#include "RobotPawn.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerState.h"

namespace
{
	// Names of the people seen in this world: the pilots of its robots and, in
	// an online match, everyone connected, with a seat or watching. When a
	// player leaves, the AI takes the robot and the pilot field is cleared, but
	// the robot and the battle log keep the name that player typed.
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
		auto AddPerson = [](const FString& Typed)
		{
			if (!Typed.IsEmpty() && SeenPeople.Num() < SeenPeopleMax && !HasName(SeenPeople, Typed)) SeenPeople.Add(Typed);
		};
		for (TActorIterator<ARobotPawn> It(World); It; ++It) AddPerson(It->NetSpawn.Pilot);
		// The engine's own list of the players of an online match. It is the
		// only place that names somebody who watches without a seat, and it
		// reaches every PC with the match as it is. Offline it holds nobody but
		// the local player, whose robot the game calls "You".
		if (World->GetNetMode() != NM_Standalone)
			if (const AGameStateBase* State = World->GetGameState())
				for (const APlayerState* Player : State->PlayerArray)
					if (IsValid(Player) && !Player->IsABot()) AddPerson(Player->GetPlayerName());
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
	// A weapon tooltip is several sentences: the gun, the robot on the next
	// line, then each stat line. "Heat" and "Fire" are not substituted inside
	// a longer line, so each stat line is one template. The first line is the
	// gun even when a person in the match is called the same thing; that name
	// is kept as typed only on the robot's line. A teammate card is one
	// sentence of several lines ("Damage dealt:", not "Damage 12.0").
	int32 Break = INDEX_NONE;
	const bool bWeapon = Source.Contains(TEXT("\nHeat "), ESearchCase::CaseSensitive)
		|| Source.Contains(TEXT("\nFire "), ESearchCase::CaseSensitive)
		|| (Source.Contains(TEXT("\nDamage "), ESearchCase::CaseSensitive)
			&& !Source.Contains(TEXT("\nDamage dealt:"), ESearchCase::CaseSensitive))
		|| Source.Contains(TEXT("\nBest use "), ESearchCase::CaseSensitive)
		|| Source.Contains(TEXT("\nFuel jet"), ESearchCase::CaseSensitive)
		|| Source.Contains(TEXT("\nBlast core"), ESearchCase::CaseSensitive);
	const bool bSplit = bWeapon
		|| (Source.FindChar(TEXT('\n'), Break) && FRobotLocale::LedByName(Source.Mid(Break + 1), SeenPeople, SeenLabels));
	if (bSplit)
	{
		TArray<FString> Lines;
		Source.ParseIntoArrayLines(Lines, false);
		FString Out;
		for (int32 i = 0; i < Lines.Num(); ++i)
		{
			if (i > 0) Out += TEXT("\n");
			Out += (i > 0 && FRobotLocale::LedByName(Lines[i], SeenPeople, SeenLabels))
				? FRobotLocale::TrLine(Lines[i], SeenPeople, SeenLabels)
				: FRobotLocale::Tr(Lines[i]);
		}
		return Out;
	}
	return FRobotLocale::TrLine(Source, SeenPeople, SeenLabels);
}
}
