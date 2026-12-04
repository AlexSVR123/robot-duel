#include "RobotOpeningLoadout.h"

float FRobotOpeningLoadout::PreparationSeconds(const FWarDef& Rules)
{
	return FMath::IsFinite(Rules.OpeningSeconds) ? FMath::Clamp(Rules.OpeningSeconds, 3.f, 60.f) : 3.f;
}

float FRobotOpeningLoadout::Credits(const FWarDef& Rules, ERobotWarEntry Entry)
{
	const float Amount = Entry == ERobotWarEntry::Original ? Rules.OpeningCredits : Rules.StartCredits;
	return FMath::IsFinite(Amount) ? FMath::Max(0.f, Amount) : 0.f;
}

FWarSide FRobotOpeningLoadout::NewParticipant(const FRobotDuelData& Data, const FRobotLoadout& Frame,
	const FString& Skill, ERobotWarEntry Entry)
{
	FWarSide State;
	State.Skill = Skill;
	State.Credits = Credits(Data.War, Entry);
	if (Entry == ERobotWarEntry::Hired)
	{
		State.bOpeningBought = true;
		State.Lo = Frame; // the hire price already includes the advertised equipment
		return State;
	}
	State.Lo.Chassis = Frame.Chassis;
	State.Lo.Legs = Frame.Legs;
	State.Lo.Reactor = Frame.Reactor;
	State.Lo.Armor = Frame.Armor;
	if (const FChassisDef* Chassis = Data.Chassis.Find(Frame.Chassis))
		if (!Chassis->Slots.IsEmpty()) State.Lo.Weapons.Add(Chassis->Slots[0], TEXT("basicMg"));
	return State;
}
