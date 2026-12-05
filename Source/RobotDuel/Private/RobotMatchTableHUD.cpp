// The results table (issue #161): every pilot of the finished match in one list, ranked by match score
// (RobotMatchScore.h). A row shows the place (a gold, silver or bronze medal for the first three, drawn larger), the
// pilot's rank insignia with a green arrow for a rank gained in this match (the AI's chip for a bot), the pilot and robot,
// the score, damage, kills / assists / deaths, time holding control points (only where there are points), activity, the
// share of the team's score (only in team matches) and the match awards. Hovering a row explains its score, a badge says
// why it was earned, and the column headings say what they count. The host, offline games and online clients draw it
// from the same replicated tallies.
#include "RobotDuelHUD.h"
#include "RobotAIController.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotInsignia.h"
#include "RobotLocale.h"
#include "RobotMatchScore.h"
#include "RobotMatchStats.h"
#include "RobotNames.h"
#include "RobotNet.h"
#include "RobotOnline.h"
#include "RobotPawn.h"
#include "RobotRewards.h"
#include "RobotWar.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"

namespace
{
	const FLinearColor TableMute(0.60f, 0.65f, 0.69f);
	const FLinearColor TableInk(0.92f, 0.94f, 0.95f);
	const FLinearColor TableGold(0.95f, 0.76f, 0.31f);
	const FLinearColor TableSilver(0.79f, 0.83f, 0.86f);
	const FLinearColor TableBronze(0.80f, 0.54f, 0.32f);
	const FLinearColor TableLine(0.16f, 0.20f, 0.25f);
	const FLinearColor BlueSide(0.29f, 0.58f, 0.85f), RedSide(0.84f, 0.35f, 0.25f);
	const FLinearColor BlueName(0.49f, 0.72f, 0.94f), RedName(0.94f, 0.55f, 0.45f);
	const float TeamLineH = 34.f, HeadH = 30.f, RowGap = 5.f;

	struct FTablePilot
	{
		const ARobotPawn* Robot = nullptr;
		bool bHuman = false, bLocal = false, bPromoted = false;
		/** The pilot rank when it is known (the local player's from the reward, another person's from the lobby). */
		int32 Rank = INDEX_NONE;
		/** The AI's level, English source ("Ace"); empty when unknown. */
		FString Level;
	};

	struct FTable
	{
		TArray<FTablePilot> Pilots;
		TArray<FRobotScoreLine> Lines;
		TArray<FRobotScoreRow> Rows;
		TArray<TArray<FRobotActivityPart>> Parts;
		FRobotScoreMode Mode;
		bool bTeams = false;
	};

	bool Counted(const ARobotPawn* R) { return FRobotMatchStats::Counted(R); }

	FString Clock(float Seconds)
	{
		const int32 Sec = FMath::Max(0, FMath::FloorToInt(FMath::IsFinite(Seconds) ? Seconds : 0.f));
		return FString::Printf(TEXT("%d:%02d"), Sec / 60, Sec % 60);
	}

	FString Whole(float V) { return FText::AsNumber(FMath::RoundToInt(FMath::IsFinite(V) ? V : 0.f)).ToString(); }

	FString Percent(float Fraction) { return FString::Printf(TEXT("%d%%"), FMath::RoundToInt(100.f * FMath::Clamp(FMath::IsFinite(Fraction) ? Fraction : 0.f, 0.f, 1.f))); }

	float RowHeight(int32 Place, float S, float K) { return (Place == 1 ? 74.f : Place <= 3 ? 64.f : 42.f) * S * K; }

	/** English source lines, each translated on its own, then joined: a multi-line text is not one catalog entry. */
	FString TrLines(const FString& Source)
	{
		TArray<FString> Lines;
		Source.ParseIntoArray(Lines, TEXT("\n"), false);
		FString Out;
		for (const FString& L : Lines) Out += (Out.IsEmpty() ? TEXT("") : TEXT("\n")) + FRobotLocale::Tr(L);
		return Out;
	}

	FTable BuildTable(const UObject* Ctx, const ARobotDuelGameMode* G)
	{
		FTable T;
		if (!G) return T;
		const FRobotDuelData& D = URobotDuelDataSubsystem::D(Ctx);
		T.Mode = FRobotMatchStats::ModeOf(*G);
		// online, a seat says who is a person and what rank their game reported, before and after this match
		const ARobotNetGameState* GS = G->IsOnlineHost() || FRobotNet::IsClient(Ctx) ? ARobotNetGameState::Get(Ctx) : nullptr;
		const ARobotPawn* Me = G->IsWatchMode() ? nullptr : G->LocalRobot();
		int32 Count[2] = { 0, 0 };
		for (int32 I = 0; I < G->Robots.Num(); ++I)
		{
			const ARobotPawn* R = G->Robots[I].Get();
			if (!Counted(R)) continue;
			FTablePilot& P = T.Pilots.AddDefaulted_GetRef();
			P.Robot = R;
			P.bLocal = R == Me;
			const FRobotNetSlot* Seat = nullptr;
			if (GS) for (int32 Sl = 0; Sl < GS->Slots.Num(); ++Sl) if (GS->RobotIndexForSlot(Sl) == I) { Seat = &GS->Slots[Sl]; break; }
			if (Seat)
			{
				P.bHuman = Seat->IsHuman();
				if (P.bHuman && Seat->Rank >= 0) { P.Rank = Seat->Rank; P.bPromoted = Seat->StartRank >= 0 && Seat->Rank > Seat->StartRank; }
			}
			else P.bHuman = P.bLocal;
			if (P.bLocal && G->Summary.bValid) { P.bHuman = true; P.Rank = G->Summary.RankAfter; P.bPromoted = G->Summary.RankAfter > G->Summary.RankBefore; }
			if (!P.bHuman)
			{
				if (const ARobotAIController* AI = Cast<ARobotAIController>(R->GetController())) P.Level = AI->L.Name;
				else if (GS) P.Level = GS->Skill; // a client has no AI controllers: online every bot flies at the lobby's level
			}
			T.Lines.Add(FRobotMatchStats::LineOf(*R));
			if (R->Team >= 0 && R->Team < 2) ++Count[R->Team];
		}
		T.bTeams = Count[0] > 1 || Count[1] > 1;
		T.Rows = FRobotMatchScore::Rank(D.Rules.MatchScore, D.Rules.MatchAwards, T.Lines, T.Mode);
		FRobotMatchScore::Activities(D.Rules.MatchScore, T.Lines, T.Mode, &T.Parts);
		return T;
	}
}

float ARobotDuelHUD::MatchTableHeight(const ARobotDuelGameMode* G, float RowScale) const
{
	if (!G) return 0.f;
	int32 N = 0, Count[2] = { 0, 0 };
	for (const TObjectPtr<ARobotPawn>& R : G->Robots)
		if (Counted(R.Get())) { ++N; if (R->Team >= 0 && R->Team < 2) ++Count[R->Team]; }
	if (N == 0) return 0.f;
	float H = (Count[0] > 1 || Count[1] > 1 ? TeamLineH : 0.f) * S + HeadH * S;
	for (int32 P = 1; P <= N; ++P) H += RowHeight(P, S, RowScale) + RowGap * S * RowScale;
	return H;
}

float ARobotDuelHUD::DrawMatchTable(const ARobotDuelGameMode* G, float X, float Y, float W, float RowScale)
{
	const FTable T = BuildTable(this, G);
	if (T.Rows.IsEmpty() || !Canvas) return 0.f;
	const FRobotDuelData& D = URobotDuelDataSubsystem::D(this);
	const FMatchScoreRules& Rules = D.Rules.MatchScore;
	const FMatchAwardRules& AwardRules = D.Rules.MatchAwards;
	const FRewardRules& Rewards = D.Rules.Rewards;
	const float K = FMath::Clamp(RowScale, 0.5f, 1.f), Top = Y;
	UFont* Font = GEngine->GetMediumFont();
	auto LineH = [&](float Scale) { float Tw = 0.f, Th = 0.f; GetTextSize(TEXT("Ag"), Tw, Th, Font, TextFontScale(Scale)); return Th; };
	auto WidthOf = [&](const FString& Shown, float Scale) { float Tw = 0.f, Th = 0.f; GetTextSize(Shown, Tw, Th, Font, TextFontScale(Scale)); return Tw; };
	// small print the HUD's own Text would not go down to: tier marks on badges, the AI chip, the YOU tag
	auto Tiny = [&](const FString& Shown, float Tx, float Ty, const FLinearColor& Col, float Px, int32 Align)
	{
		float Tw = 0.f, Th = 0.f;
		GetTextSize(TEXT("Ag"), Tw, Th, Font, 1.f);
		const float Sc = Px / FMath::Max(Th, 1.f);
		GetTextSize(Shown, Tw, Th, Font, Sc);
		DrawText(Shown, Col, Align == 1 ? Tx - Tw * 0.5f : Align == 2 ? Tx - Tw : Tx, Ty - Th * 0.5f, Font, Sc);
		return Tw;
	};

	// the two teams over the table: what decides the mode (issue #172), not the sum of the pilots' scores, so the line
	// always agrees with the result; the places below rank each pilot's own play
	if (T.bTeams)
	{
		const ERobotTeamFigure Figure = FRobotMatchScore::TeamFigure(T.Mode);
		const ARobotWar* War = G->War;
		int32 N[2] = { 0, 0 };
		for (int32 Team = 0; Team < 2; ++Team)
		{
			if (Figure == ERobotTeamFigure::Reserves && War) N[Team] = FMath::CeilToInt(FMath::Max(0.f, War->Reserves[Team]));
			else if (Figure == ERobotTeamFigure::Kills && War) N[Team] = War->Economy(Team).Kills;
			else for (const FTablePilot& P : T.Pilots) if (P.Robot->Team == Team && !P.Robot->IsOut()) ++N[Team];
		}
		FRobotDisplay BlueLine, RedLine;
		const TCHAR* Tip = nullptr;
		switch (Figure)
		{
		case ERobotTeamFigure::Reserves:
			BlueLine = FRobotLocale::Format(TEXT("Blue team reserves: %d"), N[0]);
			RedLine = FRobotLocale::Format(TEXT("Red team reserves: %d"), N[1]);
			Tip = TEXT("Reserves left. A team loses reserves while the enemy holds most of the beacons; the first to run out, or the one with fewer at the time limit, loses. The places below rank each pilot's own play, so a losing team can hold the top places.");
			break;
		case ERobotTeamFigure::Kills:
			BlueLine = FRobotLocale::Format(TEXT("Blue team kills: %d"), N[0]);
			RedLine = FRobotLocale::Format(TEXT("Red team kills: %d"), N[1]);
			Tip = TEXT("Team kills: the first team to reach the target wins, or the team with more at the time limit. The places below rank each pilot's own play, so a losing team can hold the top places.");
			break;
		default:
			BlueLine = FRobotLocale::Format(TEXT("Blue team robots standing: %d"), N[0]);
			RedLine = FRobotLocale::Format(TEXT("Red team robots standing: %d"), N[1]);
			Tip = TEXT("Robots still standing: the team that loses its last robot loses. The places below rank each pilot's own play, so a losing team can hold the top places.");
			break;
		}
		const float Mid = X + W * 0.5f;
		Text(BlueLine, Mid - 24.f * S, Y, BlueName, 0.95f, 2);
		Text(TEXT("vs"), Mid, Y, TableMute, 0.85f, 1);
		Text(RedLine, Mid + 24.f * S, Y, RedName, 0.95f, 0);
		if (Hovered(X, Y, W, TeamLineH * S)) ItemTooltip = Tip;
		Y += TeamLineH * S;
	}

	// columns, from the right; a number is right-aligned on its column's right edge
	const bool bHold = T.Mode.bPoints, bShare = T.bTeams;
	const int32 MaxShown = FMath::Clamp(AwardRules.MaxShown, 1, 6);
	const float Pad = 14.f * S, Gap = 10.f * S, Badge = 30.f * S * FMath::Max(K, 0.8f), BadgeStep = Badge + 8.f * S;
	float Right = X + W - Pad;
	const float AwardsW = MaxShown * BadgeStep, AwardsX = Right - AwardsW; Right = AwardsX - Gap;
	const float ShareW = 100.f * S, ShareR = Right; if (bShare) Right -= ShareW + Gap;
	const float ActW = 96.f * S, ActR = Right; Right -= ActW + Gap;
	const float HoldW = 100.f * S, HoldR = Right; if (bHold) Right -= HoldW + Gap;
	const float KadW = 104.f * S, KadR = Right; Right -= KadW + Gap;
	const float DmgW = 90.f * S, DmgR = Right; Right -= DmgW + Gap;
	const float ScoreW = 90.f * S, ScoreR = Right; Right -= ScoreW + Gap;
	const float PlaceC = X + Pad + 26.f * S, RankX = X + Pad + 52.f * S + Gap, RankW = 70.f * S;
	const float PilotX = RankX + RankW + Gap, PilotW = FMath::Max(120.f * S, Right - PilotX);

	// headings, each with what it counts
	{
		const float Hy = Y + (HeadH * S - LineH(0.82f)) * 0.5f;
		auto Head = [&](const TCHAR* Label, float Hx, float Hw, int32 Align, const FRobotDisplay& Tip)
		{
			Text(Label, Hx, Hy, TableMute, 0.82f, Align, false, Hw, true);
			const float Left = Align == 2 ? Hx - Hw : Hx;
			if (!Tip.IsEmpty() && Hovered(Left, Y, Hw, HeadH * S)) ItemTooltip = Tip;
		};
		Head(TEXT("PLACE"), X + Pad, 52.f * S, 0, FRobotDisplay(TEXT("Place by match score. Ties: more kills, then more damage, then fewer deaths.")));
		Head(TEXT("RANK"), RankX, RankW, 0, FRobotDisplay(TEXT("Pilot rank from experience. A green arrow: a new rank this match.")));
		Head(TEXT("PILOT"), PilotX, PilotW, 0, FRobotDisplay());
		Head(TEXT("SCORE"), ScoreR, ScoreW, 2, FRobotDisplay::Ready(FRobotLocale::Format(TEXT("Damage x%s, kill %d, assist %d, part %d, capture %d, a second on a point %s (contested %s), activity up to %d."),
			*FString::SanitizeFloat(Rules.PerDamage), FMath::RoundToInt(Rules.PerKill), FMath::RoundToInt(Rules.PerAssist), FMath::RoundToInt(Rules.PerPart), FMath::RoundToInt(Rules.PerCapture),
			*FString::SanitizeFloat(Rules.PerPointSecond), *FString::SanitizeFloat(Rules.PerContestSecond), FMath::RoundToInt(Rules.PerActivity)).Text
			+ (T.Mode.bLoot ? FString(TEXT("\n")) + FRobotLocale::Format(TEXT("A salvage pickup: %d."), FMath::RoundToInt(Rules.PerLoot)).Text : FString())
			+ (T.Mode.bRespawns ? FString(TEXT("\n")) + FRobotLocale::Format(TEXT("A death: %d."), FMath::RoundToInt(Rules.PerDeath)).Text : FString())));
		Head(TEXT("DAMAGE"), DmgR, DmgW, 2, FRobotDisplay(TEXT("Damage dealt to enemy robots.")));
		Head(TEXT("K / A / D"), KadR, KadW, 2, FRobotDisplay(TEXT("Kills / assists / deaths. An assist: at least a tenth of the robot's strength in the last 15 seconds before someone else took it out.")));
		if (bHold) Head(TEXT("HOLDING"), HoldR, HoldW, 2, FRobotDisplay(TEXT("Time on control points. A contested second counts double in the score.")));
		Head(TEXT("ACTIVITY"), ActR, ActW, 2, FRobotDisplay(TEXT("Kill participation, share of the team's damage, distance, closing on enemies, time up and in combat, and near points or salvage where the map has them. Each part against the best pilot of the match.")));
		if (bShare) Head(TEXT("SHARE"), ShareR, ShareW, 2, FRobotDisplay(TEXT("Share of the team's match score.")));
		Head(TEXT("AWARDS"), AwardsX, AwardsW, 0, FRobotDisplay(TEXT("Awards of this match, the most prestigious first. Point at one to see why.")));
		DrawRect(TableLine, X, Y + HeadH * S - 1.f * S, W, 1.f * S);
		Y += HeadH * S;
	}

	for (const FRobotScoreRow& Row : T.Rows)
	{
		const FTablePilot& Pi = T.Pilots[Row.Source];
		const FRobotScoreLine& L = T.Lines[Row.Source];
		const ARobotPawn& R = *Pi.Robot;
		const int32 Place = Row.Place;
		Y += RowGap * S * K;
		const float Rh = RowHeight(Place, S, K), Mid = Y + Rh * 0.5f;
		const FLinearColor Side = L.Team == 1 ? RedSide : BlueSide, NameCol = L.Team == 1 ? RedName : BlueName;
		const FLinearColor Medal = Place == 1 ? TableGold : Place == 2 ? TableSilver : TableBronze;
		if (Place <= 3)
		{
			DrawRect(FLinearColor(Medal.R, Medal.G, Medal.B, Place == 1 ? 0.10f : 0.06f), X, Y, W, Rh);
			if (Place == 1) Outline(X, Y, W, Rh, FLinearColor(Medal.R, Medal.G, Medal.B, 0.45f), 1.f * S);
		}
		else if (Place % 2 == 0) DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.03f), X, Y, W, Rh);
		if (Pi.bLocal) DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.05f), X, Y, W, Rh);
		DrawRect(Side, X, Y, 5.f * S, Rh);

		// place: a medal for the first three
		if (Place <= 3)
		{
			const float Mr = (Place == 1 ? 23.f : 20.f) * S * FMath::Max(K, 0.75f);
			FRobotInsignia::Disc(*Canvas, PlaceC, Mid, Mr, Medal);
			const float Ps = Place == 1 ? 1.1f : 0.95f;
			Text(FRobotDisplay::Ready(FString::FromInt(Place)), PlaceC, Mid - LineH(Ps) * 0.5f, FLinearColor(0.07f, 0.06f, 0.04f), Ps, 1);
		}
		else Text(FRobotDisplay::Ready(FString::FromInt(Place)), PlaceC, Mid - LineH(0.9f) * 0.5f, TableMute, 0.9f, 1);

		// rank insignia, or the AI's chip
		const float Is = (Place == 1 ? 40.f : Place <= 3 ? 36.f : 30.f) * S * FMath::Max(K, 0.75f);
		bool bOverCell = false;
		if (Pi.bHuman && Pi.Rank >= 0)
		{
			FRobotInsignia::Rank(*Canvas, Pi.Rank, RankX, Mid - Is * 0.5f, Is);
			if (Pi.bPromoted) FRobotInsignia::Promoted(*Canvas, RankX + Is + 3.f * S, Mid - 8.f * S, 16.f * S);
			if (Hovered(RankX, Y, RankW, Rh))
			{
				bOverCell = true;
				FString Tip = FRobotLocale::Tr(FRobotRewards::RankName(Rewards, Pi.Rank));
				if (Pi.bPromoted) Tip += TEXT("\n") + FRobotLocale::Tr(TEXT("A new rank this match."));
				ItemTooltip = FRobotDisplay::Ready(Tip);
			}
		}
		else if (!Pi.bHuman)
		{
			FRobotInsignia::Bot(*Canvas, RankX, Mid - Is * 0.5f, Is, TableMute);
			Tiny(FRobotLocale::Tr(TEXT("AI")), RankX + Is * 0.5f, Mid, TableMute, Is * 0.3f, 1);
			if (Hovered(RankX, Y, RankW, Rh))
			{
				bOverCell = true;
				ItemTooltip = FRobotDisplay::Ready(Pi.Level.IsEmpty() ? FRobotLocale::Tr(TEXT("The AI flies this robot.")) : FRobotLocale::Format(TEXT("The AI flies this robot: %s."), *FRobotLocale::Tr(Pi.Level)).Text);
			}
		}

		// pilot, robot, and rank or AI level
		{
			const FString Pilot = RobotNames::Pilot(R), Robot = RobotNames::Shown(R);
			FString Sub = Pilot != Robot ? Robot : FString();
			FString RankLine;
			if (!Pi.bHuman) RankLine = Pi.Level.IsEmpty() ? FRobotLocale::Tr(TEXT("AI")) : FRobotLocale::Format(TEXT("AI | %s"), *FRobotLocale::Tr(Pi.Level)).Text;
			else if (Pi.Rank >= 0)
				RankLine = Pi.bPromoted ? FRobotLocale::Format(TEXT("new rank: %s"), *FRobotLocale::Tr(FRobotRewards::RankName(Rewards, Pi.Rank))).Text : FRobotLocale::Tr(FRobotRewards::RankName(Rewards, Pi.Rank));
			const float Ns = Place == 1 ? 1.15f : Place <= 3 ? 1.f : 0.9f;
			const bool bTwoLines = Place <= 3;
			const float NameY = bTwoLines ? Mid - (LineH(Ns) + LineH(0.82f)) * 0.5f : Mid - LineH(Ns) * 0.5f;
			float NameW = FMath::Min(WidthOf(Pilot, Ns), PilotW * (bTwoLines ? 0.8f : 0.55f));
			Text(FRobotDisplay::Ready(Pilot), PilotX, NameY, NameCol, Ns, 0, false, NameW + 1.f);
			if (Pi.bLocal)
			{
				// a YOU tag after the name
				const FString You = FRobotLocale::Tr(TEXT("YOU"));
				const float Th = 14.f * S, Tx = PilotX + NameW + 8.f * S, Tw = FMath::Max(Th * 1.6f, (float)You.Len() * Th * 0.62f + 8.f * S);
				DrawRect(NameCol, Tx, NameY + LineH(Ns) * 0.5f - Th * 0.5f, Tw, Th);
				Tiny(You, Tx + Tw * 0.5f, NameY + LineH(Ns) * 0.5f, FLinearColor(0.04f, 0.05f, 0.06f), Th * 0.8f, 1);
				NameW += Tw + 8.f * S;
			}
			const float SubX = bTwoLines ? PilotX : PilotX + NameW + 12.f * S, SubY = bTwoLines ? NameY + LineH(Ns) : Mid - LineH(0.82f) * 0.5f;
			const float SubW = FMath::Max(0.f, PilotX + PilotW - SubX);
			float Used = 0.f;
			if (!Sub.IsEmpty() && SubW > 20.f * S)
			{
				const FString Lead = RankLine.IsEmpty() ? Sub : Sub + TEXT("  |  ");
				Text(FRobotDisplay::Ready(Lead), SubX, SubY, TableMute, 0.82f, 0, false, SubW);
				Used = FMath::Min(WidthOf(Lead, 0.82f), SubW);
			}
			if (!RankLine.IsEmpty() && SubW - Used > 20.f * S)
				Text(FRobotDisplay::Ready(RankLine), SubX + Used, SubY, Pi.bPromoted ? FRobotInsignia::PromotedColor() : TableMute, 0.82f, 0, false, SubW - Used);
		}

		// the numbers
		const float Big = Place == 1 ? 1.5f : Place <= 3 ? 1.25f : 1.f, Num = Place <= 3 ? 1.f : 0.88f;
		Text(FRobotDisplay::Ready(Whole(Row.Score)), ScoreR, Mid - LineH(Big) * 0.5f, Place == 1 ? TableGold : TableInk, Big, 2);
		Text(FRobotDisplay::Ready(Whole(L.Damage)), DmgR, Mid - LineH(Num) * 0.5f, TableInk, Num, 2);
		Text(FRobotDisplay::Ready(FString::Printf(TEXT("%d / %d / %d"), L.Kills, L.Assists, L.Deaths)), KadR, Mid - LineH(Num) * 0.5f, TableInk, Num, 2);
		if (bHold)
		{
			const bool bCaptures = L.Captures > 0 && Place <= 3;
			const float Hy = bCaptures ? Mid - (LineH(Num) + LineH(0.82f)) * 0.5f : Mid - LineH(Num) * 0.5f;
			Text(FRobotDisplay::Ready(Clock(L.PointTime)), HoldR, Hy, TableInk, Num, 2);
			if (bCaptures) Text(FRobotLocale::Format(TEXT("captures: %d"), L.Captures), HoldR, Hy + LineH(Num), TableMute, 0.82f, 2, false, HoldW);
		}
		Text(FRobotDisplay::Ready(Percent(Row.Activity)), ActR, Mid - LineH(Num) * 0.5f, TableInk, Num, 2);
		if (bShare)
		{
			const float Sy = Mid - (LineH(Num) + 8.f * S) * 0.5f, BarW = ShareW * 0.8f, BarY = Sy + LineH(Num) + 4.f * S;
			Text(FRobotDisplay::Ready(Percent(Row.Share)), ShareR, Sy, TableInk, Num, 2);
			DrawRect(FLinearColor(1.f, 1.f, 1.f, 0.08f), ShareR - BarW, BarY, BarW, 4.f * S);
			const float Fill = BarW * FMath::Clamp(Row.Share, 0.f, 1.f);
			DrawRect(Side, ShareR - Fill, BarY, Fill, 4.f * S);
		}

		// awards, the most prestigious first; past the room a "+N" says how many more
		{
			const int32 N = Row.Awards.Num();
			const bool bMore = N > MaxShown;
			const int32 Shown = bMore ? MaxShown - 1 : N;
			auto Explain = [&AwardRules](const FRobotAwardWon& A)
			{
				return FRobotLocale::Tr(FRobotMatchScore::AwardName(A)) + TEXT("\n") + TrLines(FRobotMatchScore::AwardReason(AwardRules, A));
			};
			for (int32 I = 0; I < Shown; ++I)
			{
				const FRobotAwardWon& A = Row.Awards[I];
				const float Bx = AwardsX + I * BadgeStep, By = Mid - Badge * 0.5f;
				FRobotInsignia::Award(*Canvas, A.Kind, A.Tier, Bx, By, Badge);
				if (A.Tier > 0)
				{
					FString Mark = A.Tier >= 3 ? TEXT("III") : A.Tier == 2 ? TEXT("II") : TEXT("I");
					if (A.Kind == ERobotMatchAward::Streak) Mark = FString::FromInt(FRobotMatchScore::Streaks(AwardRules)[FMath::Clamp(A.Tier, 1, 3) - 1]);
					else if (A.Kind == ERobotMatchAward::MultiKill) Mark = FString::Printf(TEXT("x%d"), FRobotMatchScore::Chains(AwardRules)[FMath::Clamp(A.Tier, 1, 3) - 1]);
					const float Mh = 12.f * S, Mw = FMath::Max(Mh, Mark.Len() * Mh * 0.55f + 4.f * S), Mx = Bx + Badge - Mw * 0.6f, My = By + Badge - Mh * 0.7f;
					const FLinearColor Metal = FRobotInsignia::AwardColor(A.Kind, A.Tier);
					DrawRect(FLinearColor(0.04f, 0.05f, 0.06f, 0.95f), Mx, My, Mw, Mh);
					Outline(Mx, My, Mw, Mh, Metal, 1.f);
					Tiny(Mark, Mx + Mw * 0.5f, My + Mh * 0.5f, Metal, Mh * 0.82f, 1);
				}
				if (Hovered(Bx, By, Badge, Badge)) { bOverCell = true; ItemTooltip = FRobotDisplay::Ready(Explain(A)); }
			}
			if (bMore)
			{
				const float Mx = AwardsX + Shown * BadgeStep;
				Text(FRobotDisplay::Ready(FString::Printf(TEXT("+%d"), N - Shown)), Mx, Mid - LineH(0.9f) * 0.5f, TableMute, 0.9f);
				if (Hovered(Mx, Y, BadgeStep, Rh))
				{
					bOverCell = true;
					FString Tip;
					for (int32 I = Shown; I < N; ++I) Tip += (Tip.IsEmpty() ? TEXT("") : TEXT("\n\n")) + Explain(Row.Awards[I]);
					ItemTooltip = FRobotDisplay::Ready(Tip);
				}
			}
		}

		// the rest of the row explains its score and activity
		if (!bOverCell && Hovered(X, Y, W, Rh))
		{
			TArray<FRobotScoreTerm> Terms;
			FRobotMatchScore::Score(Rules, L, T.Mode, Row.Activity, &Terms);
			FString Tip = RobotNames::Pilot(R) + TEXT("  |  ") + FRobotLocale::Format(TEXT("Score: %d"), FMath::RoundToInt(Row.Score)).Text;
			for (const FRobotScoreTerm& Term : Terms)
			{
				const FString Label = Term.Label;
				const FString Amount = Label == TEXT("Damage") ? Whole(Term.Amount) : Label == TEXT("Time on points") ? Clock(Term.Amount)
					: Label == TEXT("Activity") ? FString::Printf(TEXT("%d%%"), FMath::RoundToInt(Term.Amount)) : FString::FromInt(FMath::RoundToInt(Term.Amount));
				const int32 Points = FMath::RoundToInt(Term.Points);
				Tip += FString::Printf(TEXT("\n%s: %s  (%s%d)"), *FRobotLocale::Tr(Label), *Amount, Points > 0 ? TEXT("+") : TEXT(""), Points);
			}
			if (T.Parts.IsValidIndex(Row.Source) && T.Parts[Row.Source].Num() > 0)
			{
				Tip += TEXT("\n\n") + FRobotLocale::Format(TEXT("Activity %d%%. In brackets: against the best pilot of the match."), FMath::RoundToInt(Row.Activity * 100.f)).Text;
				for (const FRobotActivityPart& Part : T.Parts[Row.Source])
					Tip += FString::Printf(TEXT("\n%s: %s  (%d%%)"), *FRobotLocale::Tr(Part.Label), *FRobotLocale::Tr(Part.Shown), FMath::RoundToInt(Part.Of * 100.f));
			}
			if (L.Shots > 0) Tip += TEXT("\n\n") + FRobotLocale::Format(TEXT("Accuracy: %d%% of %d shots"), FMath::RoundToInt(100.f * L.Hits / L.Shots), L.Shots).Text;
			ItemTooltip = FRobotDisplay::Ready(Tip);
		}
		Y += Rh;
	}
	return Y - Top;
}
