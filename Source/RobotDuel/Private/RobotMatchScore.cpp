#include "RobotMatchScore.h"
#include "RobotDuelTypes.h"
#include "RobotLocale.h"

namespace
{
	template<typename T>
	TArray<T> Three(const TArray<T>& Data, T A, T B, T C)
	{
		if (Data.Num() >= 3) return TArray<T>{ Data[0], Data[1], Data[2] };
		return TArray<T>{ A, B, C };
	}

	/** The highest tier (1..3) whose threshold Value reaches, else 0. */
	template<typename T>
	int32 TierOf(float Value, const TArray<T>& Thresholds)
	{
		int32 Tier = 0;
		for (int32 I = 0; I < Thresholds.Num() && I < 3; ++I) if (Value >= float(Thresholds[I]) - KINDA_SMALL_NUMBER) Tier = I + 1;
		return Tier;
	}

	/** One decimal, with the separator of the language on screen. */
	FString Dec(float V)
	{
		FString Out = FString::Printf(TEXT("%.1f"), V);
		if (Out.EndsWith(TEXT(".0"))) Out.LeftChopInline(2);
		if (FRobotLocale::IsRussian()) Out.ReplaceCharInline(TEXT('.'), TEXT(','));
		return Out;
	}

	FString Clock(float Seconds)
	{
		const int32 S = FMath::Max(0, FMath::FloorToInt(Seconds));
		return FString::Printf(TEXT("%d:%02d"), S / 60, S % 60);
	}

	bool Top(float Value, float Best) { return Value > 0.f && Value >= Best - 0.001f; }
}

TArray<float> FRobotMatchScore::TierRatios(const FMatchAwardRules& Rules) { return Three<float>(Rules.TierRatios, 1.5f, 2.f, 3.f); }
TArray<float> FRobotMatchScore::GuardianSeconds(const FMatchAwardRules& Rules) { return Three<float>(Rules.GuardianSeconds, 120.f, 240.f, 360.f); }
TArray<int32> FRobotMatchScore::Streaks(const FMatchAwardRules& Rules) { return Three<int32>(Rules.Streaks, 3, 5, 7); }
TArray<int32> FRobotMatchScore::Chains(const FMatchAwardRules& Rules) { return Three<int32>(Rules.Chains, 2, 3, 4); }

float FRobotMatchScore::CombatShare(const FRobotScoreLine& L)
{
	return L.AliveTime > 0.f ? FMath::Clamp(L.CombatTime / L.AliveTime, 0.f, 1.f) : 0.f;
}

TArray<float> FRobotMatchScore::Activities(const FMatchScoreRules& R, const TArray<FRobotScoreLine>& Lines, const FRobotScoreMode& Mode, TArray<TArray<FRobotActivityPart>>* OutParts)
{
	const int32 N = Lines.Num();
	TMap<int32, float> TeamKills, TeamDamage;
	for (const FRobotScoreLine& L : Lines)
	{
		TeamKills.FindOrAdd(L.Team) += FMath::Max(0, L.Kills);
		TeamDamage.FindOrAdd(L.Team) += FMath::IsFinite(L.Damage) ? FMath::Max(0.f, L.Damage) : 0.f;
	}
	auto Pct = [](float V) { return FString::Printf(TEXT("%d%%"), FMath::RoundToInt(V * 100.f)); };
	struct FPart { const TCHAR* Label; float Weight; TFunction<float(const FRobotScoreLine&)> Value; TFunction<FString(float)> Show; };
	const FMatchActivityWeights& W = R.Activity;
	TArray<FPart> Parts;
	Parts.Add({ TEXT("Kill participation"), W.KillParticipation, [&TeamKills](const FRobotScoreLine& L) { const float K = TeamKills.FindRef(L.Team); return K > 0.f ? FMath::Max(0, L.Kills + L.Assists) / K : 0.f; }, Pct });
	Parts.Add({ TEXT("Share of team damage"), W.DamageShare, [&TeamDamage](const FRobotScoreLine& L) { const float D = TeamDamage.FindRef(L.Team); return D > 0.f && FMath::IsFinite(L.Damage) ? FMath::Max(0.f, L.Damage) / D : 0.f; }, Pct });
	Parts.Add({ TEXT("Distance covered"), W.Distance, [](const FRobotScoreLine& L) { return L.Distance; }, [](float V) { return FString::Printf(TEXT("%d m"), FMath::RoundToInt(V)); } });
	Parts.Add({ TEXT("Closing on enemies"), W.Pursuit, [](const FRobotScoreLine& L) { return L.PursuitTime; }, Clock });
	Parts.Add({ TEXT("Time up"), W.Survival, [](const FRobotScoreLine& L) { return L.AliveTime; }, Clock });
	Parts.Add({ TEXT("Time in combat"), W.Combat, [](const FRobotScoreLine& L) { return CombatShare(L); }, Pct });
	if (Mode.bPoints)
	{
		Parts.Add({ TEXT("Near control points"), W.NearPoints, [](const FRobotScoreLine& L) { return L.NearPointTime; }, Clock });
		Parts.Add({ TEXT("Pressure on points"), W.PointPressure, [](const FRobotScoreLine& L) { return L.PressureTime; }, Clock });
	}
	if (Mode.bLoot) Parts.Add({ TEXT("Salvage picked up"), W.Loot, [](const FRobotScoreLine& L) { return float(L.Loot); }, [](float V) { return FString::FromInt(FMath::RoundToInt(V)); } });

	TArray<float> Sum, Weight;
	Sum.Init(0.f, N); Weight.Init(0.f, N);
	if (OutParts) { OutParts->Reset(); OutParts->SetNum(N); }
	for (const FPart& P : Parts)
	{
		if (!(P.Weight > 0.f)) continue;
		float Best = 0.f;
		TArray<float> Values;
		for (const FRobotScoreLine& L : Lines)
		{
			const float V = P.Value(L);
			Values.Add(FMath::IsFinite(V) ? FMath::Max(0.f, V) : 0.f);
			Best = FMath::Max(Best, Values.Last());
		}
		if (Best <= 0.f) continue; // nobody did any of it: it says nothing about anyone
		for (int32 I = 0; I < N; ++I)
		{
			const float Of = Values[I] / Best;
			Sum[I] += P.Weight * Of;
			Weight[I] += P.Weight;
			if (OutParts) (*OutParts)[I].Add({ P.Label, P.Show(Values[I]), Of, P.Weight });
		}
	}
	TArray<float> Out;
	for (int32 I = 0; I < N; ++I) Out.Add(Weight[I] > 0.f ? FMath::Clamp(Sum[I] / Weight[I], 0.f, 1.f) : 0.f);
	return Out;
}

float FRobotMatchScore::Score(const FMatchScoreRules& R, const FRobotScoreLine& L, const FRobotScoreMode& Mode, float Activity, TArray<FRobotScoreTerm>* OutTerms)
{
	float Total = 0.f;
	auto Add = [&](const TCHAR* Label, float Amount, float Points)
	{
		if (!FMath::IsFinite(Points) || FMath::IsNearlyZero(Points)) return;
		Total += Points;
		if (OutTerms) OutTerms->Add({ Label, Amount, Points });
	};
	const float Damage = FMath::IsFinite(L.Damage) ? FMath::Max(0.f, L.Damage) : 0.f;
	Add(TEXT("Damage"), Damage, Damage * R.PerDamage);
	Add(TEXT("Kills"), float(L.Kills), L.Kills * R.PerKill);
	Add(TEXT("Assists"), float(L.Assists), L.Assists * R.PerAssist);
	Add(TEXT("Parts destroyed"), float(L.Parts), L.Parts * R.PerPart);
	Add(TEXT("Captures"), float(L.Captures), L.Captures * R.PerCapture);
	const float Contest = FMath::Clamp(L.ContestTime, 0.f, FMath::Max(0.f, L.PointTime));
	Add(TEXT("Time on points"), FMath::Max(0.f, L.PointTime), (FMath::Max(0.f, L.PointTime) - Contest) * R.PerPointSecond + Contest * R.PerContestSecond);
	if (Mode.bLoot) Add(TEXT("Salvage picked up"), float(FMath::Max(0, L.Loot)), FMath::Max(0, L.Loot) * R.PerLoot);
	const float Active = FMath::IsFinite(Activity) ? FMath::Clamp(Activity, 0.f, 1.f) : 0.f;
	Add(TEXT("Activity"), Active * 100.f, Active * R.PerActivity);
	if (Mode.bRespawns) Add(TEXT("Deaths"), float(L.Deaths), L.Deaths * R.PerDeath);
	return FMath::Max(0.f, Total);
}

ERobotTeamFigure FRobotMatchScore::TeamFigure(const FRobotScoreMode& Mode)
{
	return Mode.bPoints ? ERobotTeamFigure::Reserves : Mode.bRespawns ? ERobotTeamFigure::Kills : ERobotTeamFigure::Standing;
}

TArray<FRobotScoreRow> FRobotMatchScore::Rank(const FMatchScoreRules& Rules, const FMatchAwardRules& Awards, const TArray<FRobotScoreLine>& Lines, const FRobotScoreMode& Mode)
{
	const TArray<float> Active = Activities(Rules, Lines, Mode);
	TArray<float> Scores;
	TMap<int32, float> TeamTotal;
	for (int32 I = 0; I < Lines.Num(); ++I)
	{
		Scores.Add(Score(Rules, Lines[I], Mode, Active[I]));
		TeamTotal.FindOrAdd(Lines[I].Team) += Scores.Last();
	}
	TArray<FRobotScoreRow> Rows;
	for (int32 I = 0; I < Lines.Num(); ++I)
	{
		FRobotScoreRow& Row = Rows.AddDefaulted_GetRef();
		Row.Source = I;
		Row.Score = Scores[I];
		Row.Activity = Active[I];
		const float Team = TeamTotal.FindRef(Lines[I].Team);
		Row.Share = Team > 0.f ? Scores[I] / Team : 0.f;
	}
	Rows.Sort([&Lines](const FRobotScoreRow& A, const FRobotScoreRow& B)
	{
		const FRobotScoreLine& La = Lines[A.Source];
		const FRobotScoreLine& Lb = Lines[B.Source];
		if (!FMath::IsNearlyEqual(A.Score, B.Score, 0.01f)) return A.Score > B.Score;
		if (La.Kills != Lb.Kills) return La.Kills > Lb.Kills;
		if (!FMath::IsNearlyEqual(La.Damage, Lb.Damage, 0.01f)) return La.Damage > Lb.Damage;
		if (La.Deaths != Lb.Deaths) return La.Deaths < Lb.Deaths;
		return A.Source < B.Source; // a fixed order when the match was even
	});
	for (int32 P = 0; P < Rows.Num(); ++P)
	{
		Rows[P].Place = P + 1;
		Rows[P].Awards = AwardsFor(Awards, Lines, Scores, Rows[P].Source, P + 1, Mode);
	}
	return Rows;
}

TArray<FRobotAwardWon> FRobotMatchScore::AwardsFor(const FMatchAwardRules& A, const TArray<FRobotScoreLine>& Lines, const TArray<float>& Scores, int32 Index, int32 Place, const FRobotScoreMode& Mode)
{
	TArray<FRobotAwardWon> Out;
	if (!Lines.IsValidIndex(Index) || !Scores.IsValidIndex(Index)) return Out;
	const int32 N = Lines.Num();
	const FRobotScoreLine& L = Lines[Index];
	const bool bMany = N >= FMath::Max(1, A.MinPilots);
	float SumScore = 0.f, SumKills = 0.f, SumDamage = 0.f;
	float MaxKills = 0.f, MaxDamage = 0.f, MaxParts = 0.f, MaxPoint = 0.f, MaxCaptures = 0.f, MaxAssists = 0.f;
	for (int32 I = 0; I < N; ++I)
	{
		const FRobotScoreLine& O = Lines[I];
		SumScore += Scores.IsValidIndex(I) ? Scores[I] : 0.f;
		SumKills += O.Kills; SumDamage += O.Damage;
		MaxKills = FMath::Max(MaxKills, float(O.Kills)); MaxDamage = FMath::Max(MaxDamage, O.Damage);
		MaxParts = FMath::Max(MaxParts, float(O.Parts)); MaxPoint = FMath::Max(MaxPoint, O.PointTime);
		MaxCaptures = FMath::Max(MaxCaptures, float(O.Captures)); MaxAssists = FMath::Max(MaxAssists, float(O.Assists));
	}
	const float AvgScore = SumScore / FMath::Max(1, N), AvgKills = SumKills / FMath::Max(1, N), AvgDamage = SumDamage / FMath::Max(1, N);
	auto Won = [&Out](ERobotMatchAward Kind, int32 Tier, float Value, float Average = 0.f) { Out.Add({ Kind, Tier, Value, Average }); };
	const TArray<float> Ratios = TierRatios(A);
	auto RatioTier = [&Ratios](float Value, float Average)
	{
		if (Average <= 0.f) return 0;
		TArray<float> Need;
		for (const float R : Ratios) Need.Add(R * Average);
		return TierOf(Value, Need);
	};
	if (bMany)
	{
		if (Place == 1 && Scores[Index] > 0.f) Won(ERobotMatchAward::MVP, 0, Scores[Index]);
		if (L.Deaths == 0 && Scores[Index] > 0.f && Scores[Index] >= A.ImmortalShare * AvgScore) Won(ERobotMatchAward::Immortal, 0, Scores[Index], AvgScore);
		if (Top(L.Kills, MaxKills) && L.Kills >= A.AssassinMinKills)
			if (const int32 T = RatioTier(L.Kills, AvgKills)) Won(ERobotMatchAward::Assassin, T, L.Kills, AvgKills);
		if (Top(L.Damage, MaxDamage))
			if (const int32 T = RatioTier(L.Damage, AvgDamage)) Won(ERobotMatchAward::Wrecker, T, L.Damage, AvgDamage);
		if (Top(L.Parts, MaxParts) && L.Parts >= A.SurgeonMinParts) Won(ERobotMatchAward::Surgeon, 0, L.Parts);
		if (Mode.bPoints && Top(L.PointTime, MaxPoint))
			if (const int32 T = TierOf(L.PointTime, GuardianSeconds(A))) Won(ERobotMatchAward::Guardian, T, L.PointTime);
		if (Mode.bPoints && Top(L.Captures, MaxCaptures) && L.Captures >= A.ConquerorMinCaptures) Won(ERobotMatchAward::Conqueror, 0, L.Captures);
		if (Top(L.Assists, MaxAssists) && L.Assists >= A.WingmanMinAssists) Won(ERobotMatchAward::Wingman, 0, L.Assists);
		// the best aim among those who fired enough and did at least average damage with it
		auto Aim = [&A, AvgDamage](const FRobotScoreLine& O) { return O.Shots >= FMath::Max(1, A.MarksmanMinShots) && O.Damage >= AvgDamage ? float(O.Hits) / O.Shots : -1.f; };
		float BestAim = -1.f;
		for (const FRobotScoreLine& O : Lines) BestAim = FMath::Max(BestAim, Aim(O));
		const float Mine = Aim(L);
		if (Mine >= A.MarksmanMinAccuracy && Mine >= BestAim - 0.0001f) Won(ERobotMatchAward::Marksman, 0, Mine, float(L.Shots));
		if (L.bFirstKill) Won(ERobotMatchAward::FirstStrike, 0, 1.f);
	}
	if (const int32 T = TierOf(L.BestStreak, Streaks(A))) Won(ERobotMatchAward::Streak, T, L.BestStreak);
	if (const int32 T = TierOf(L.BestChain, Chains(A))) Won(ERobotMatchAward::MultiKill, T, L.BestChain);
	if (L.LastStanding > 0) Won(ERobotMatchAward::LastStanding, 0, L.LastStanding);
	if (L.HeldLine > 0) Won(ERobotMatchAward::HeldLine, 0, L.HeldLine);
	Out.StableSort([](const FRobotAwardWon& X, const FRobotAwardWon& Y) { return Prestige(X) > Prestige(Y); });
	return Out;
}

int32 FRobotMatchScore::Prestige(const FRobotAwardWon& W)
{
	switch (W.Kind)
	{
	case ERobotMatchAward::MVP: return 100;
	case ERobotMatchAward::Immortal: return 90;
	case ERobotMatchAward::LastStanding: return 80;
	case ERobotMatchAward::Assassin: return 70 + W.Tier;
	case ERobotMatchAward::Wrecker: return 66 + W.Tier;
	case ERobotMatchAward::Streak: return 60 + W.Tier;
	case ERobotMatchAward::Guardian: return 56 + W.Tier;
	case ERobotMatchAward::MultiKill: return 52 + W.Tier;
	case ERobotMatchAward::Surgeon: return 48;
	case ERobotMatchAward::Conqueror: return 47;
	case ERobotMatchAward::Wingman: return 46;
	case ERobotMatchAward::Marksman: return 45;
	case ERobotMatchAward::HeldLine: return 44;
	case ERobotMatchAward::FirstStrike: return 40;
	default: return 0;
	}
}

FString FRobotMatchScore::AwardName(const FRobotAwardWon& W)
{
	static const TCHAR* Roman[] = { TEXT(""), TEXT(" I"), TEXT(" II"), TEXT(" III") };
	const TCHAR* Tier = Roman[FMath::Clamp(W.Tier, 0, 3)];
	switch (W.Kind)
	{
	case ERobotMatchAward::MVP: return TEXT("MVP");
	case ERobotMatchAward::Immortal: return TEXT("Immortal");
	case ERobotMatchAward::Assassin: return FString(TEXT("Assassin")) + Tier;
	case ERobotMatchAward::Wrecker: return FString(TEXT("Wrecker")) + Tier;
	case ERobotMatchAward::Surgeon: return TEXT("Surgeon");
	case ERobotMatchAward::Guardian: return FString(TEXT("Guardian")) + Tier;
	case ERobotMatchAward::Conqueror: return TEXT("Conqueror");
	case ERobotMatchAward::Wingman: return TEXT("Wingman");
	case ERobotMatchAward::Marksman: return TEXT("Marksman");
	case ERobotMatchAward::FirstStrike: return TEXT("First strike");
	case ERobotMatchAward::Streak: return W.Tier >= 3 ? TEXT("Doomsday") : W.Tier == 2 ? TEXT("War machine") : TEXT("Heavy metal");
	case ERobotMatchAward::MultiKill: return W.Tier >= 3 ? TEXT("Scrap storm") : W.Tier == 2 ? TEXT("Triple scrap") : TEXT("Double scrap");
	case ERobotMatchAward::LastStanding: return TEXT("Last one standing");
	case ERobotMatchAward::HeldLine: return TEXT("Held the line");
	default: return FString();
	}
}

FString FRobotMatchScore::AwardReason(const FMatchAwardRules& A, const FRobotAwardWon& W)
{
	const TArray<float> R = TierRatios(A);
	const FString Ratios = FRobotLocale::Source(TEXT("I: x%s, II: x%s, III: x%s the average"), *Dec(R[0]), *Dec(R[1]), *Dec(R[2]));
	const float Times = W.Average > 0.f ? W.Value / W.Average : 0.f;
	switch (W.Kind)
	{
	case ERobotMatchAward::MVP:
		return FRobotLocale::Source(TEXT("The best score of the match: %d points."), FMath::RoundToInt(W.Value));
	case ERobotMatchAward::Immortal:
		return FRobotLocale::Source(TEXT("Never destroyed, with %d points (match average %d)."), FMath::RoundToInt(W.Value), FMath::RoundToInt(W.Average));
	case ERobotMatchAward::Assassin:
		return FRobotLocale::Source(TEXT("%d kills, the most in the match: %s times the average (%s)."), FMath::RoundToInt(W.Value), *Dec(Times), *Dec(W.Average))
			+ TEXT("\n") + Ratios + FRobotLocale::Source(TEXT(", at least %d kills"), A.AssassinMinKills);
	case ERobotMatchAward::Wrecker:
		return FRobotLocale::Source(TEXT("%d damage, the most in the match: %s times the average (%d)."), FMath::RoundToInt(W.Value), *Dec(Times), FMath::RoundToInt(W.Average))
			+ TEXT("\n") + Ratios;
	case ERobotMatchAward::Surgeon:
		return FRobotLocale::Source(TEXT("%d parts destroyed, the most in the match (at least %d)."), FMath::RoundToInt(W.Value), A.SurgeonMinParts);
	case ERobotMatchAward::Guardian:
	{
		const TArray<float> G = GuardianSeconds(A);
		return FRobotLocale::Source(TEXT("%s on control points, the most in the match."), *Clock(W.Value))
			+ TEXT("\n") + FRobotLocale::Source(TEXT("I: %s, II: %s, III: %s"), *Clock(G[0]), *Clock(G[1]), *Clock(G[2]));
	}
	case ERobotMatchAward::Conqueror:
		return FRobotLocale::Source(TEXT("%d control points taken, the most in the match (at least %d)."), FMath::RoundToInt(W.Value), A.ConquerorMinCaptures);
	case ERobotMatchAward::Wingman:
		return FRobotLocale::Source(TEXT("%d assists, the most in the match (at least %d)."), FMath::RoundToInt(W.Value), A.WingmanMinAssists);
	case ERobotMatchAward::Marksman:
		return FRobotLocale::Source(TEXT("%d%% of %d shots hit: the best aim of the match, with at least average damage."), FMath::RoundToInt(W.Value * 100.f), FMath::RoundToInt(W.Average));
	case ERobotMatchAward::FirstStrike:
		return TEXT("The first kill of the match.");
	case ERobotMatchAward::Streak:
	{
		const TArray<int32> S = Streaks(A);
		return FRobotLocale::Source(TEXT("%d kills without being destroyed."), FMath::RoundToInt(W.Value))
			+ TEXT("\n") + FRobotLocale::Source(TEXT("I: %d, II: %d, III: %d in a row"), S[0], S[1], S[2]);
	}
	case ERobotMatchAward::MultiKill:
	{
		const TArray<int32> C = Chains(A);
		return FRobotLocale::Source(TEXT("%d kills in quick succession."), FMath::RoundToInt(W.Value))
			+ TEXT("\n") + FRobotLocale::Source(TEXT("I: %d, II: %d, III: %d in a row"), C[0], C[1], C[2]);
	}
	case ERobotMatchAward::LastStanding:
		return TEXT("The last robot of the team up, and took out the last enemy.");
	case ERobotMatchAward::HeldLine:
		return W.Value > 1.f ? FRobotLocale::Source(TEXT("Survived several attackers at once, %d times."), FMath::RoundToInt(W.Value)) : FString(TEXT("Survived several attackers at once."));
	default: return FString();
	}
}
