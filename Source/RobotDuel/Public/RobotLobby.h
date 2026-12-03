// Public lobbies: what a hosted lobby tells the lobby list, and how people are split across the two teams.
//
//   Listing    a host marks the lobby public or friends-only. A public lobby is a public Steam lobby carrying
//              two extra values: "RDPUBLIC" = 1 (the list asks Steam for exactly that) and "RDINFO", the packed
//              text below (map, mode, seats, the host's rank, the game version). Friends-only is a Steam
//              friends-only lobby: friends and invited people get in, and it is in nobody's list.
//   Trust      everything read from the list was written by a stranger's game. Unpack accepts only whole,
//              in-range values and drops the lobby otherwise; names are trimmed to plain printable text.
//   Rank       the pilot rank each person's own game reports (RobotProfile.h). It is shown beside the name and
//              used to split people across teams, and for nothing else: it never reaches a robot's numbers.
//              It is experience, not skill, and nobody checks it. There is no skill rating and no ranked queue,
//              because every match runs on its host's PC.
//
// No engine state in this file, so the rules are tested without Steam (RobotLobbyTest.cpp). See docs/ONLINE.md.
#pragma once

#include "CoreMinimal.h"

struct ROBOTDUEL_API FRobotLobbyInfo
{
	/** Raise when the packed text changes meaning. A lobby written in another format is not listed. */
	static constexpr int32 Format = 2;
	/** Map cards the list can name (ARobotDuelGameMode::MapChoices). */
	static constexpr int32 Maps = 8;
	/** The highest rank a lobby accepts from anyone; far above the real table, it only bounds the number. */
	static constexpr int32 MaxRank = 99;

	bool bPublic = false;
	FString Version;
	int32 Map = 0;
	/** false = duel (2 seats), true = 3 vs 3 (6 seats). Online has no 5 vs 5. */
	bool bTeam = false;
	bool bSector = false;
	int32 Seats = 2;
	int32 Humans = 1;
	int32 HostRank = 0;
	bool bInMatch = false;
	/** The host locked every pilot into the cockpit view (no camera behind the robot) for this lobby. */
	bool bCockpitOnly = false;

	int32 OpenSeats() const { return FMath::Max(0, Seats - Humans); }
	/** Everything but bPublic, as one line of text for the session. */
	FString Pack() const;
	/** False unless Text is a complete, in-range lobby in this build's format. */
	static bool Unpack(const FString& Text, FRobotLobbyInfo& Out);
	bool operator==(const FRobotLobbyInfo& O) const;
	bool operator!=(const FRobotLobbyInfo& O) const { return !(*this == O); }

	/** The project version from DefaultGame.ini, cleaned for the packed text. */
	static FString LocalVersion();
	/** Letters, digits and . - _ only, at most 24 characters. */
	static FString CleanVersion(const FString& In);
	/** A host name from the list: no control characters, trimmed, at most 32 characters, never empty. */
	static FString CleanName(const FString& In);
	static int32 CleanRank(int32 Rank) { return FMath::Clamp(Rank, 0, MaxRank); }
};

struct ROBOTDUEL_API FRobotLobbyBalance
{
	/** Splits the people who want to fly across the two teams.
	 *
	 *  Ranks lists them in a fixed order (the order they joined, the host first). The result has one entry per
	 *  person: 0 = blue, 1 = red, INDEX_NONE = no seat left, this person watches. The first PerTeam * 2 people
	 *  get seats. Among them the two sides differ by at most one person, and within that the rank totals are as
	 *  close as they can be (each person counts rank + 1, so a newcomer still weighs something). Equal splits
	 *  resolve the same way every time, with the first person on blue, so calling it again never reshuffles a
	 *  lobby that has not changed. The AI fills every seat left over, so both sides always field PerTeam robots. */
	static TArray<int32> Split(const TArray<int32>& Ranks, int32 PerTeam);
};
