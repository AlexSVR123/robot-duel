#include "RobotLobby.h"
#include "Misc/ConfigCacheIni.h"

namespace
{
	/** A whole number written with digits only (no sign, no spaces), inside [Min, Max]. */
	bool ReadInt(const FString& S, int32 Min, int32 Max, int32& Out)
	{
		if (S.Len() < 1 || S.Len() > 4) return false;
		int32 V = 0;
		for (const TCHAR C : S)
		{
			if (C < TEXT('0') || C > TEXT('9')) return false;
			V = V * 10 + int32(C - TEXT('0'));
		}
		if (V < Min || V > Max) return false;
		Out = V;
		return true;
	}
}

FString FRobotLobbyInfo::CleanVersion(const FString& In)
{
	FString Out;
	for (const TCHAR C : In)
	{
		const bool bOk = (C >= TEXT('0') && C <= TEXT('9')) || (C >= TEXT('A') && C <= TEXT('Z')) || (C >= TEXT('a') && C <= TEXT('z')) || C == TEXT('.') || C == TEXT('-') || C == TEXT('_');
		if (bOk && Out.Len() < 24) Out.AppendChar(C);
	}
	return Out;
}

FString FRobotLobbyInfo::CleanName(const FString& In)
{
	FString Out;
	for (const TCHAR C : In)
	{
		if (C < 32 || C == 127) continue; // control characters, new lines
		if (Out.Len() < 32) Out.AppendChar(C);
	}
	Out.TrimStartAndEndInline();
	return Out.IsEmpty() ? FString(TEXT("Player")) : Out;
}

FString FRobotLobbyInfo::LocalVersion()
{
	FString V;
	if (GConfig) GConfig->GetString(TEXT("/Script/EngineSettings.GeneralProjectSettings"), TEXT("ProjectVersion"), V, GGameIni);
	return CleanVersion(V);
}

FString FRobotLobbyInfo::Pack() const
{
	return FString::Printf(TEXT("%d|%s|%d|%d|%d|%d|%d|%d|%d|%d"), Format, *CleanVersion(Version), Map, bTeam ? 1 : 0, bSector ? 1 : 0, Seats, Humans, HostRank, bInMatch ? 1 : 0, bCockpitOnly ? 1 : 0);
}

bool FRobotLobbyInfo::Unpack(const FString& Text, FRobotLobbyInfo& Out)
{
	if (Text.Len() > 96) return false;
	TArray<FString> P;
	Text.ParseIntoArray(P, TEXT("|"), false);
	if (P.Num() != 10) return false;
	int32 Fmt = 0, Team = 0, Sector = 0, InMatch = 0, Cockpit = 0;
	FRobotLobbyInfo I;
	if (!ReadInt(P[0], Format, Format, Fmt)) return false;
	if (P[1] != CleanVersion(P[1])) return false;
	I.Version = P[1];
	if (!ReadInt(P[2], 0, Maps - 1, I.Map) || !ReadInt(P[3], 0, 1, Team) || !ReadInt(P[4], 0, 1, Sector)) return false;
	I.bTeam = Team != 0;
	// the objective only exists on the large maps
	I.bSector = Sector != 0 && I.Map != 0;
	const int32 Want = I.bTeam ? 6 : 2;
	if (!ReadInt(P[5], Want, Want, I.Seats) || !ReadInt(P[6], 0, Want, I.Humans)) return false;
	if (!ReadInt(P[7], 0, MaxRank, I.HostRank) || !ReadInt(P[8], 0, 1, InMatch)) return false;
	I.bInMatch = InMatch != 0;
	if (!ReadInt(P[9], 0, 1, Cockpit)) return false;
	I.bCockpitOnly = Cockpit != 0;
	Out = I;
	return true;
}

bool FRobotLobbyInfo::operator==(const FRobotLobbyInfo& O) const
{
	return bPublic == O.bPublic && Version == O.Version && Map == O.Map && bTeam == O.bTeam && bSector == O.bSector
		&& Seats == O.Seats && Humans == O.Humans && HostRank == O.HostRank && bInMatch == O.bInMatch && bCockpitOnly == O.bCockpitOnly;
}

TArray<int32> FRobotLobbyBalance::Split(const TArray<int32>& Ranks, int32 PerTeam)
{
	TArray<int32> Out;
	Out.Init(INDEX_NONE, Ranks.Num());
	PerTeam = FMath::Clamp(PerTeam, 1, 8);
	const int32 N = FMath::Min(Ranks.Num(), PerTeam * 2);
	if (N == 0) return Out;
	// Every split with the first person on blue (even masks), smallest mask first: the first best one wins,
	// so the same people always land the same way. At most 2^15 tries; a real lobby has six people.
	int32 Best = 0, BestDiff = MAX_int32;
	for (int32 Mask = 0; Mask < (1 << N); Mask += 2)
	{
		int32 Red = 0, Sum[2] = { 0, 0 };
		for (int32 i = 0; i < N; ++i)
		{
			const int32 T = (Mask >> i) & 1;
			Red += T;
			Sum[T] += FRobotLobbyInfo::CleanRank(Ranks[i]) + 1;
		}
		const int32 Blue = N - Red;
		if (FMath::Abs(Blue - Red) > 1 || Blue > PerTeam || Red > PerTeam) continue;
		const int32 Diff = FMath::Abs(Sum[0] - Sum[1]);
		if (Diff < BestDiff) { BestDiff = Diff; Best = Mask; }
	}
	for (int32 i = 0; i < N; ++i) Out[i] = (Best >> i) & 1;
	return Out;
}
