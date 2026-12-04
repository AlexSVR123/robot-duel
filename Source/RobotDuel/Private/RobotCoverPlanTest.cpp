// Fighting from cover (RobotCoverPlan.h), checked without a world: on a single tall block the spot is where it should be;
// on the proving layout and the classic arena, straight from Content/Data/RobotDuelData.json, a spot is found for most
// places of the two robots and every spot found is hidden from the enemy, its peek has the enemy in sight, and both are
// clear of blocks, inside the ring and within the walk and range asked. Then the rhythm: out only after resting at the
// spot with the main gun ready and cool, back after the exposure, at once when hurt or hot, and the cover given up for a
// while after a quiet spell. See docs/AI.md. The shares were measured on the data before the code went in.
#include "RobotCoverPlan.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotDuelData.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace
{
	/** A kit frame on walker legs, as ARobotPawn sizes its body: half width W / 2 + 0.55, top at hip + H + 0.6; it looks
	 *  from 0.9 m below its top. */
	FRobotCoverBody CoverTestFrame(const FRobotDuelData& Data, const TCHAR* Chassis)
	{
		FRobotCoverBody Body;
		const FChassisDef* Ch = Data.Chassis.Find(Chassis);
		const float WalkerHip = Data.Legs.Contains(TEXT("walker")) ? Data.Legs[TEXT("walker")].HipMult : 1.f;
		if (!Ch) return Body;
		Body.HalfW = Ch->Size.W * 0.5f + 0.55f;
		Body.Top = Ch->Hip * WalkerHip + Ch->Size.H + 0.6f;
		Body.Eye = Body.Top - 0.9f;
		return Body;
	}

	/** Every spot Pick gives, for robots placed over the layout: the share of placings with a spot, and whether each spot
	 *  found keeps the promises. Enemy in the red half on a 6 m grid; the pilot at its own spawn, halfway and mirrored. */
	struct FCoverTestSweep
	{
		int32 Tried = 0, Found = 0, Broken = 0;
		FString FirstBroken;
	};

	FCoverTestSweep CoverTestSweep(const FMapDef& Map, const FRobotCoverBody& Body)
	{
		FCoverTestSweep Out;
		const TArray<FRobotArenaLayout::FBlock> Solids = FRobotArenaLayout::Blocks(Map);
		const float R = Map.Radius, S = Map.SpawnDistance;
		FRobotCoverAsk Ask;
		Ask.Radius = R; Ask.MinRange = 10.f; Ask.MaxRange = 60.f; Ask.WantRange = 25.f; Ask.Search = 30.f;
		auto Open = [&Solids, R](const FVector2D& P) { return P.Size() <= R - FRobotCoverPlan::Edge && !FRobotArenaLayout::NearBlock(Solids, P, FRobotCoverPlan::Clear); };
		for (int32 Ex = -30; Ex <= 30; Ex += 6)
			for (int32 Ez = 6; Ez < int32(R) - 3; Ez += 6)
			{
				const FVector2D Enemy = FVector2D(float(Ex), float(Ez));
				if (!Open(Enemy)) continue;
				for (const FVector2D& Me : { FVector2D(0.f, -S), FVector2D(Ex * 0.5f, -10.f), FVector2D(float(-Ex), float(-Ez)) })
				{
					if (!Open(Me)) continue;
					++Out.Tried;
					const TOptional<FRobotCoverSpot> Spot = FRobotCoverPlan::Pick(Solids, Ask, Me, Body, Enemy, Body);
					if (!Spot.IsSet()) continue;
					++Out.Found;
					const float Range = float(FVector2D::Distance(Spot->Hide, Enemy));
					const bool bKept = FRobotCoverPlan::Hidden(Solids, Spot->Hide, Body, Enemy, Body.Eye)
						&& FRobotCoverPlan::Sees(Solids, Spot->Peek, Body.Eye, Enemy, Body.Eye)
						&& !FRobotCoverPlan::Sees(Solids, Spot->Hide, Body.Eye, Enemy, Body.Eye)
						&& Open(Spot->Hide) && Open(Spot->Peek) && FRobotCoverPlan::WalkClear(Solids, Spot->Hide, Spot->Peek)
						&& FVector2D::Distance(Spot->Hide, Me) <= Ask.Search + 0.01f && Range >= Ask.MinRange - 0.01f && Range <= Ask.MaxRange + 0.01f
						&& FVector2D::Distance(Spot->Hide, Spot->Peek) <= 7.01f;
					if (!bKept && ++Out.Broken == 1)
						Out.FirstBroken = FString::Printf(TEXT("me (%.1f, %.1f), enemy (%.1f, %.1f): hide (%.1f, %.1f), peek (%.1f, %.1f)"), Me.X, Me.Y, Enemy.X, Enemy.Y, Spot->Hide.X, Spot->Hide.Y, Spot->Peek.X, Spot->Peek.Y);
				}
			}
		return Out;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotCoverPlanTest, "RobotDuel.AI.CoverPlan", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotCoverPlanTest::RunTest(const FString&)
{
	// ---- one tall block: the spot is behind it, the peek a short step to the side
	{
		TArray<FRobotArenaLayout::FBlock> One;
		FRobotArenaLayout::FBlock Tall;
		Tall.C = FVector2D(0.f, 0.f); Tall.Half = FVector2D(1.5f, 1.5f); Tall.YawDeg = 0.f; Tall.Lo = 0.f; Tall.Hi = 10.f;
		One.Add(Tall);
		FRobotCoverBody Body; Body.HalfW = 0.8f; Body.Top = 5.f; Body.Eye = 4.f;
		const FVector2D Enemy(0.f, 20.f);
		TestTrue(TEXT("straight behind the block is hidden"), FRobotCoverPlan::Hidden(One, FVector2D(0.f, -5.f), Body, Enemy, 4.f));
		TestFalse(TEXT("5 m to the side is not"), FRobotCoverPlan::Hidden(One, FVector2D(5.f, -5.f), Body, Enemy, 4.f));
		TestFalse(TEXT("from behind the block the enemy is out of sight"), FRobotCoverPlan::Sees(One, FVector2D(0.f, -5.f), 4.f, Enemy, 4.f));
		TestTrue(TEXT("6 m to the side it is in sight"), FRobotCoverPlan::Sees(One, FVector2D(6.f, -5.f), 4.f, Enemy, 4.f));
		FRobotCoverAsk Ask; Ask.Radius = 40.f;
		const TOptional<FRobotCoverSpot> Spot = FRobotCoverPlan::Pick(One, Ask, FVector2D(0.f, -10.f), Body, Enemy, Body);
		if (TestTrue(TEXT("a spot is found behind the one block"), Spot.IsSet()))
		{
			TestTrue(TEXT("it is on the far side of the block from the enemy, clear of it"), Spot->Hide.Y < -1.5f - FRobotCoverPlan::Clear + 0.01f && FMath::Abs(Spot->Hide.X) < 1.5f);
			TestTrue(TEXT("its peek is 2 to 7 m to the side"), FMath::Abs(Spot->Peek.X - Spot->Hide.X) >= 1.99f && FVector2D::Distance(Spot->Peek, Spot->Hide) <= 7.01f);
		}
		TestTrue(TEXT("the straight way to a place behind the block is clear"), FRobotCoverPlan::WalkClear(One, FVector2D(0.f, -20.f), FVector2D(0.f, -5.f)));
		TestFalse(TEXT("the way through the block is not"), FRobotCoverPlan::WalkClear(One, FVector2D(0.f, -20.f), FVector2D(0.f, 20.f)));
		TestFalse(TEXT("nor a way that passes 1.5 m from its face"), FRobotCoverPlan::WalkClear(One, FVector2D(3.f, -20.f), FVector2D(3.f, 20.f)));
		TestTrue(TEXT("a way that passes 3.1 m from its face is"), FRobotCoverPlan::WalkClear(One, FVector2D(4.6f, -20.f), FVector2D(4.6f, 20.f)));
		FRobotArenaLayout::FBlock Wall = Tall; Wall.Hi = 1.6f;
		TArray<FRobotArenaLayout::FBlock> LowOnly; LowOnly.Add(Wall);
		TestFalse(TEXT("a low wall gives no spot"), FRobotCoverPlan::Pick(LowOnly, Ask, FVector2D(0.f, -10.f), Body, Enemy, Body).IsSet());
	}

	// ---- the arena layouts, from the data
	FRobotDuelData D; FString Json;
	if (!TestTrue(TEXT("game data loads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json")))
		&& FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	const FMapDef* Proving = D.ArenaLayouts.Find(TEXT("proving"));
	if (!TestNotNull(TEXT("the proving layout exists"), Proving)) return false;
	struct FCoverTestCase { const TCHAR* Name; const FMapDef* Map; float Share; };
	for (const FCoverTestCase& Case : { FCoverTestCase{ TEXT("proving"), Proving, 0.75f }, FCoverTestCase{ TEXT("classic"), &D.Arena, 0.9f } })
		for (const TCHAR* Chassis : { TEXT("scout"), TEXT("brawler"), TEXT("juggernaut") })
		{
			const FRobotCoverBody Body = CoverTestFrame(D, Chassis);
			const FCoverTestSweep Sweep = CoverTestSweep(*Case.Map, Body);
			const float Share = Sweep.Tried ? float(Sweep.Found) / float(Sweep.Tried) : 0.f;
			TestTrue(*FString::Printf(TEXT("%s, %s: a spot for at least %.0f%% of the placings (%d of %d)"), Case.Name, Chassis, Case.Share * 100.f, Sweep.Found, Sweep.Tried),
				Sweep.Tried >= 40 && Share >= Case.Share);
			TestTrue(*FString::Printf(TEXT("%s, %s: every spot is hidden, its peek sees the enemy, both clear and in range, the step out walkable (%d broken; first: %s)"), Case.Name, Chassis, Sweep.Broken, *Sweep.FirstBroken),
				Sweep.Broken == 0);
		}
	{
		// the proving layout's own question: spawn against spawn, out of sight of each other, there is a spot to fight from
		const FRobotCoverBody Body = CoverTestFrame(D, TEXT("brawler"));
		const TArray<FRobotArenaLayout::FBlock> Solids = FRobotArenaLayout::Blocks(*Proving);
		FRobotCoverAsk Ask; Ask.Radius = Proving->Radius;
		const FVector2D Blue(0.f, -Proving->SpawnDistance), Red(0.f, Proving->SpawnDistance);
		TestTrue(TEXT("proving: from the blue spawn there is a spot to fight the red spawn from"), FRobotCoverPlan::Pick(Solids, Ask, Blue, Body, Red, Body).IsSet());
	}

	// ---- the rhythm (steps of 0.25 s, exact in binary)
	{
		FRobotCoverRhythm::FRules Rules;
		Rules.Rest = 1.f; Rules.Exposure = 2.f; Rules.Wound = 0.08f; Rules.OutTimeout = 5.f; Rules.Quiet = 15.f; Rules.Push = 8.f;
		FRobotCoverRhythm Rh;
		FRobotCoverRhythm::FInput In;
		In.Dt = 0.25f; In.bReady = true; In.bHot = false; In.bSeen = false; In.Health = 1.f; In.bHurt = true;
		In.bAtHide = false;
		for (int32 I = 0; I < 12; ++I) Rh.Update(In, Rules);
		TestTrue(TEXT("on the way to the spot it hides and does not step out"), Rh.Step == ERobotCoverStep::Hide && Rh.Peeks == 0);
		In.bAtHide = true;
		for (int32 I = 0; I < 3; ++I) Rh.Update(In, Rules);
		TestTrue(TEXT("it rests at the spot first"), Rh.Step == ERobotCoverStep::Hide);
		Rh.Update(In, Rules);
		TestTrue(TEXT("after resting, gun ready and cool, it steps out"), Rh.Step == ERobotCoverStep::Out && Rh.Peeks == 1);
		TestEqual(TEXT("the second it stood at the spot is counted, the way there is not"), Rh.AtHide, 1.f);
		In.bSeen = true;
		for (int32 I = 0; I < 7; ++I) Rh.Update(In, Rules);
		TestTrue(TEXT("in sight, it stays out until the exposure"), Rh.Step == ERobotCoverStep::Out);
		Rh.Update(In, Rules);
		TestTrue(TEXT("after the exposure it steps back"), Rh.Step == ERobotCoverStep::Hide);
		In.bSeen = false; In.bHot = true;
		for (int32 I = 0; I < 12; ++I) Rh.Update(In, Rules);
		TestTrue(TEXT("running hot, it stays behind the block"), Rh.Step == ERobotCoverStep::Hide && Rh.Peeks == 1);
		In.bHot = false;
		Rh.Update(In, Rules);
		TestTrue(TEXT("cooled down, it steps out again"), Rh.Step == ERobotCoverStep::Out && Rh.Peeks == 2);
		In.Health = 0.9f;
		Rh.Update(In, Rules);
		TestTrue(TEXT("hurt on the way out, it goes back at once"), Rh.Step == ERobotCoverStep::Hide);
		In.Health = 0.9f; In.bReady = false;
		for (int32 I = 0; I < 8; ++I) Rh.Update(In, Rules);
		TestTrue(TEXT("with its main gun not ready it waits"), Rh.Step == ERobotCoverStep::Hide && Rh.Peeks == 2);
		In.bReady = true; In.bAtHide = false; In.bHurt = false;
		// quiet from here: 15 s without a hit either way gives the cover up for 8 s
		Rh.QuietT = 0.f;
		bool bStill = true;
		for (int32 I = 0; I < 59; ++I) bStill &= Rh.Update(In, Rules);
		TestTrue(TEXT("for 15 s of quiet it keeps the cover"), bStill);
		TestFalse(TEXT("then it gives the cover up"), Rh.Update(In, Rules));
		TestTrue(TEXT("and goes after the enemy"), Rh.Pushing() && Rh.Step == ERobotCoverStep::Off);
		int32 Off = 0;
		while (!Rh.Update(In, Rules) && Off < 100) ++Off;
		TestEqual(TEXT("for 8 s"), Off, 32);
		TestTrue(TEXT("then it takes cover again, the counters kept"), Rh.Step == ERobotCoverStep::Hide && Rh.Peeks == 2);
	}
	return true;
}
#endif
