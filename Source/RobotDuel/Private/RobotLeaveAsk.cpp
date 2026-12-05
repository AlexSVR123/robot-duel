#include "RobotLeaveAsk.h"
#include "RobotDuelGameMode.h"

bool FRobotLeaveAsk::Asks(ERobotMatchState State)
{
	return State == ERobotMatchState::Countdown || State == ERobotMatchState::Fight;
}

const TCHAR* FRobotLeaveAsk::Cost(bool bCampaign, bool bOnlineClient, bool bOnlineHost)
{
	if (bCampaign) return TEXT("Leaving now loses this fight and ends the campaign run.");
	if (bOnlineClient) return TEXT("You leave the online game: the AI takes over your robot, and this fight earns you no experience.");
	if (bOnlineHost) return TEXT("The match ends for every player, and everyone goes back to the lobby.");
	return TEXT("The fight ends unfinished and earns no experience.");
}

bool FRobotLeaveAsk::Open(bool bSettingsOpen, bool bFromFightKey)
{
	bOpen = true;
	bFromFight = bFromFightKey && !bSettingsOpen;
	return !bSettingsOpen;
}

bool FRobotLeaveAsk::Stay()
{
	const bool bBackToFight = bOpen && bFromFight;
	Reset();
	return bBackToFight;
}
