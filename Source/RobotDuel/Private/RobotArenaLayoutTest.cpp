// The duel arena's named layouts and the core kit, checked straight from Content/Data/RobotDuelData.json without a world:
// the classic arena is still DATA.arena and online still builds it; the "proving" layout is mirrored, its spawns are clear
// and out of each other's sight, the AI has a route through the centre and one through the flank choke, the four covers hide
// every kit frame and can be left both ways, the lane is long and open, the flank is out of sight of the centre and the
// close-quarters corners are close. The "outpost" layout (the tactical stand's assault, TA01) is mirrored, its posts are
// held behind a low line that hides a defender's legs and not its guns, the attack's staging area is out of sight of every
// post, and the attack has a route to the objective. The kit robots use only the kit and are not overloaded. See
// docs/TACTICS.md.
// The thresholds are the ones the layout was designed to (the same checks were run on the data before it went in).
#include "RobotArenaLayout.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "RobotDuelData.h"
#include "JsonObjectConverter.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace RobotArenaLayoutTest
{
	using FBlock = FRobotArenaLayout::FBlock;
	/** The eye heights a robot looks from (the kit frames' cockpits, low to high). */
	const float Eyes[] = { 3.4f, 3.9f, 4.4f, 4.7f };

	/** A kit frame on walker legs, as ARobotPawn sizes its body: half width W / 2 + 0.55, top at hip + H + 0.6. */
	struct FKitFrame { FString Id; float HalfW = 0.f, Top = 0.f; };

	FVector2D At(const FWarZone& Z) { return FVector2D(Z.CX, Z.CZ); }
	bool Near(const TArray<FBlock>& B, const FVector2D& P, float Pad, float MinHeight = 0.5f) { return FRobotArenaLayout::NearBlock(B, P, Pad, MinHeight); }
	bool Blocked(const TArray<FBlock>& B, const FVector2D& A, float Ha, const FVector2D& C, float Hc) { return FRobotArenaLayout::SightBlocked(B, FVector(A.X, A.Y, Ha), FVector(C.X, C.Y, Hc)); }
	float AngleDeg(const FVector2D& V, const FVector2D& Dir) { return FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(float(FVector2D::DotProduct(V.GetSafeNormal(), Dir)), -1.f, 1.f))); }
	/** Half the block's extent along x. */
	float HalfAlongX(const FBlock& K)
	{
		const float Y = FMath::DegreesToRadians(K.YawDeg);
		return float(FMath::Abs(FMath::Sin(Y)) * K.Half.X + FMath::Abs(FMath::Cos(Y)) * K.Half.Y);
	}
	/** Two yaws that are mirror images across the x axis (z -> -z) for a box that looks the same turned 180 degrees. */
	bool MirrorYaw(float A, float B) { const float S = FMath::Fmod(FMath::Abs(A + B), 180.f); return S < 0.01f || S > 179.99f; }
	bool Same(float A, float B) { return FMath::Abs(A - B) < 0.01f; }

	/** Every pillar, wall, container, crate and barrel has a twin at (x, -z). */
	bool Mirrored(const FMapDef& M)
	{
		bool bMirror = true;
		for (const FVector2D& P : M.Pillars) bMirror &= M.Pillars.ContainsByPredicate([&](const FVector2D& Q) { return Same(P.X, Q.X) && Same(P.Y, -Q.Y); });
		for (const FVector2D& P : M.Barrels) bMirror &= M.Barrels.ContainsByPredicate([&](const FVector2D& Q) { return Same(P.X, Q.X) && Same(P.Y, -Q.Y); });
		for (const FMapWall& W : M.LowWalls) bMirror &= M.LowWalls.ContainsByPredicate([&](const FMapWall& Q) { return Same(W.X, Q.X) && Same(W.Z, -Q.Z) && Same(W.Length, Q.Length) && MirrorYaw(W.Rot, Q.Rot); });
		for (const FMapCrate& C : M.Crates) bMirror &= M.Crates.ContainsByPredicate([&](const FMapCrate& Q) { return Same(C.X, Q.X) && Same(C.Z, -Q.Z) && C.Stack == Q.Stack; });
		for (const FMapContainer& C : M.Containers) bMirror &= M.Containers.ContainsByPredicate([&](const FMapContainer& Q) { return Same(C.X, Q.X) && Same(C.Z, -Q.Z) && C.Height == Q.Height && MirrorYaw(C.Rot, Q.Rot) && Same(C.Twist, -Q.Twist); });
		return bMirror;
	}

	/** Fraction of the area ahead of P (toward Dir, within Cone degrees, 10 - 55 m away) that P can see at eye height. */
	float ForwardView(const TArray<FBlock>& B, float R, const FVector2D& P, const FVector2D& Dir, float EnemySide, float Cone)
	{
		int32 Seen = 0, All = 0;
		for (int32 X = -38; X <= 38; X += 3)
			for (int32 Z = -38; Z <= 38; Z += 3)
			{
				const FVector2D G(X, Z), V = G - P;
				if ((Z > 0) != (EnemySide > 0.f) || G.SizeSquared() > FMath::Square(R - 2.f)) continue;
				if (V.Size() < 10.f || V.Size() > 55.f || AngleDeg(V, Dir) > Cone) continue;
				++All;
				Seen += Blocked(B, P, 3.9f, G, 3.9f) ? 0 : 1;
			}
		return All ? float(Seen) / All : 0.f;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotArenaLayoutTest, "RobotDuel.Arena.ProvingLayout", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotArenaLayoutTest::RunTest(const FString&)
{
	using namespace RobotArenaLayoutTest;
	FRobotDuelData D; FString Json;
	if (!TestTrue(TEXT("game data loads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json")))
		&& FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;

	// ---- the classic arena is untouched, and is what online builds
	const FMapDef& Classic = D.Arena;
	TestTrue(TEXT("classic arena keeps its data: 34 m, spawns 24 m out, 4 pillars, 4 low walls, 9 crates, 4 barrels, no containers"),
		Same(Classic.Radius, 34.f) && Same(Classic.SpawnDistance, 24.f) && Classic.Pillars.Num() == 4 && Classic.LowWalls.Num() == 4 && Classic.Crates.Num() == 9 && Classic.Barrels.Num() == 4 && Classic.Containers.Num() == 0);
	TestTrue(TEXT("an empty, \"classic\" or unknown layout id builds DATA.arena"),
		&FRobotArenaLayout::Find(D, FString()) == &Classic && &FRobotArenaLayout::Find(D, TEXT("classic")) == &Classic && &FRobotArenaLayout::Find(D, TEXT("no_such_layout")) == &Classic);
	TestTrue(TEXT("online (host or client) always builds the classic arena, whatever layout is asked for"), &FRobotArenaLayout::InPlay(D, TEXT("proving"), true) == &Classic);
	const FMapDef* Found = D.ArenaLayouts.Find(TEXT("proving"));
	if (!TestNotNull(TEXT("DATA.arenaLayouts has \"proving\""), Found)) return false;
	TestTrue(TEXT("offline builds the chosen layout"), &FRobotArenaLayout::InPlay(D, TEXT("proving"), false) == Found);
	TestTrue(TEXT("the layout list starts with classic and has proving"), FRobotArenaLayout::Ids(D).Num() >= 2 && FRobotArenaLayout::Ids(D)[0] == FRobotArenaLayout::Classic && FRobotArenaLayout::Ids(D).Contains(TEXT("proving")));

	const FMapDef& M = *Found;
	const TArray<FBlock> B = FRobotArenaLayout::Blocks(M);
	const float R = M.Radius, S = M.SpawnDistance;
	const FVector2D BlueSpawn(0.f, -S), RedSpawn(0.f, S);
	auto Mark = [&](const TCHAR* Name) -> FVector2D
	{
		const FWarZone* Z = FRobotArenaLayout::Mark(M, Name);
		TestNotNull(*FString::Printf(TEXT("proving marks %s"), Name), Z);
		return Z ? At(*Z) : FVector2D::ZeroVector;
	};

	// ---- mirrored: every piece has a twin at (x, -z)
	TestTrue(TEXT("proving is mirrored: every pillar, wall, container, crate and barrel has a twin on the other side"), Mirrored(M));

	// ---- spawns: clear of solid pieces and out of each other's sight
	TestTrue(TEXT("both spawns are 5 m clear of solid pieces and 8 m inside the ring"), !Near(B, BlueSpawn, 5.f) && !Near(B, RedSpawn, 5.f) && S + 8.f <= R);
	{
		int32 Leaks = 0;
		const float Targets[] = { 3.4f, 3.9f, 4.4f, 4.7f, 1.f, 5.5f };
		for (float E1 : Eyes) for (float E2 : Targets) for (int32 D1 = -2; D1 <= 2; D1 += 2) for (int32 D2 = -2; D2 <= 2; D2 += 2)
			Leaks += Blocked(B, BlueSpawn + FVector2D(D1, 0.f), E1, RedSpawn + FVector2D(D2, 0.f), E2) ? 0 : 1;
		TestEqual(TEXT("no line of sight from one spawn to the other (eyes and bodies, 2 m either side)"), Leaks, 0);
	}

	// ---- the kit frames, as the cover and choke checks size them
	TArray<FKitFrame> Frames;
	const float WalkerHip = D.Legs.Contains(TEXT("walker")) ? D.Legs[TEXT("walker")].HipMult : 1.f;
	for (const TCHAR* Id : { TEXT("scout"), TEXT("brawler"), TEXT("juggernaut") })
	{
		const FChassisDef* Ch = D.Chassis.Find(Id);
		if (!TestNotNull(*FString::Printf(TEXT("frame %s exists"), Id), Ch)) return false;
		Frames.Add({ Id, Ch->Size.W * 0.5f + 0.55f, Ch->Hip * WalkerHip + Ch->Size.H + 0.6f });
	}
	const float HeavyWidth = 2.f * Frames.Last().HalfW;

	// ---- the choke: about one heavy frame wide
	{
		const FVector2D C = Mark(TEXT("choke"));
		auto Free = [&](float X) { return !Near(B, FVector2D(X, C.Y), 0.f); };
		const float Step = 0.05f;
		float Lo = C.X, Hi = C.X;
		while (Free(Lo - Step) && Lo > C.X - 10.f) Lo -= Step;
		while (Free(Hi + Step) && Hi < C.X + 10.f) Hi += Step;
		const float Width = Hi - Lo;
		AddInfo(FString::Printf(TEXT("choke %.2f m wide, the heavy frame %.2f m"), Width, HeavyWidth));
		TestTrue(TEXT("the choke is open and one heavy frame wide (up to 1.5 m more)"), Free(C.X) && HeavyWidth <= Width + 2.f * Step && Width <= HeavyWidth + 1.5f);
	}

	// ---- the AI's routes: through the centre and through the flank choke
	{
		const float F1 = FRobotArenaLayout::RouteLength(M, B, BlueSpawn, Mark(TEXT("choke"))), F2 = FRobotArenaLayout::RouteLength(M, B, Mark(TEXT("choke")), RedSpawn);
		const float C1 = FRobotArenaLayout::RouteLength(M, B, BlueSpawn, Mark(TEXT("mid_blue"))), C2 = FRobotArenaLayout::RouteLength(M, B, Mark(TEXT("mid_blue")), Mark(TEXT("mid_red"))), C3 = FRobotArenaLayout::RouteLength(M, B, Mark(TEXT("mid_red")), RedSpawn);
		AddInfo(FString::Printf(TEXT("routes on the AI grid: flank %.0f m, centre %.0f m"), F1 + F2, C1 + C2 + C3));
		TestTrue(TEXT("the AI has a route from spawn to spawn through the flank choke"), F1 > 0.f && F2 > 0.f);
		TestTrue(TEXT("the AI has a route from spawn to spawn through the centre"), C1 > 0.f && C2 > 0.f && C3 > 0.f);
		TestTrue(TEXT("the flank is a real choice: at most 1.6 times the centre route"), F1 > 0.f && F2 > 0.f && C1 > 0.f && C2 > 0.f && C3 > 0.f && F1 + F2 <= 1.6f * (C1 + C2 + C3));
	}

	// ---- the open lane: 50 m or more with clear sight along it
	{
		const FVector2D A = Mark(TEXT("lane_s")), C = Mark(TEXT("lane_n"));
		bool bOpen = true;
		for (float E : Eyes) bOpen &= !Blocked(B, A, E, C, E);
		TestTrue(FString::Printf(TEXT("the open lane is at least 50 m (%.0f m) with clear sight along it"), FVector2D::Distance(A, C)), FVector2D::Distance(A, C) >= 50.f && bOpen);
	}

	// ---- the flank route is out of sight of the central lane
	{
		const FVector2D Fs = Mark(TEXT("flank_s")), Fn = Mark(TEXT("flank_n"));
		int32 Leaks = 0;
		for (int32 T = 0; T <= 10; ++T)
		{
			const FVector2D F = FMath::Lerp(Fs, Fn, T / 10.f);
			for (int32 X : { -7, -4, 4, 7 })
				for (int32 Z = -10; Z <= 10; Z += 2)
				{
					if (Near(B, FVector2D(X, Z), 0.5f, 2.f)) continue;
					for (float E : Eyes) Leaks += Blocked(B, FVector2D(X, Z), E, F, E) ? 0 : 1;
				}
		}
		TestEqual(TEXT("nobody in the central lane can see the flank route"), Leaks, 0);
	}

	// ---- covers: each hides every kit frame from the enemy's half, and can be left both ways
	for (const TCHAR* Name : { TEXT("cover_bw"), TEXT("cover_be"), TEXT("cover_rw"), TEXT("cover_re") })
	{
		const FVector2D C = Mark(Name);
		const FVector2D Enemy = C.Y < 0.f ? RedSpawn : BlueSpawn;
		const FVector2D Dir = (Enemy - C).GetSafeNormal(), Side(-Dir.Y, Dir.X);
		for (const FKitFrame& Fr : Frames)
		{
			// the frame's body: its middle from knee to top and both sides from half height to top
			TArray<FVector2D> Body = { { 0.f, 1.f }, { 0.f, .5f * Fr.Top }, { 0.f, .75f * Fr.Top }, { 0.f, Fr.Top } };
			for (float O : { -Fr.HalfW, Fr.HalfW }) for (float H : { .5f * Fr.Top, .75f * Fr.Top, Fr.Top }) Body.Add({ O, H });
			int32 Views = 0, Seen = 0;
			for (int32 X = -38; X <= 38; X += 2)
				for (int32 Z = -38; Z <= 38; Z += 2)
				{
					const FVector2D G(X, Z), V = G - C;
					if (G.SizeSquared() > FMath::Square(R - 2.f) || (Z > 0) != (Enemy.Y > 0.f)) continue;
					if (V.Size() < 12.f || V.Size() > 55.f || AngleDeg(V, Dir) > 25.f || Near(B, G, 1.f)) continue;
					++Views;
					bool bSeen = false;
					for (float E : Eyes) for (const FVector2D& P : Body) bSeen |= !Blocked(B, G, E, C + Side * P.X, float(P.Y));
					Seen += bSeen ? 1 : 0;
				}
			TestTrue(FString::Printf(TEXT("%s hides a %s (%.1f m wide, %.1f m tall) from all %d places ahead of it in the enemy's half"), Name, *Fr.Id, 2.f * Fr.HalfW, Fr.Top, Views), Views > 0 && Seen == 0);
		}
		// the wall the cover stands behind, and a way out past each end of it
		float MinX = TNumericLimits<float>::Max(), MaxX = -MinX;
		for (const FBlock& K : B)
			if (K.Hi > 5.f && FMath::Abs(K.C.Y - C.Y) < 5.f && FMath::Abs(K.C.X - C.X) < 9.f) { MinX = FMath::Min(MinX, float(K.C.X) - HalfAlongX(K)); MaxX = FMath::Max(MaxX, float(K.C.X) + HalfAlongX(K)); }
		if (!TestTrue(FString::Printf(TEXT("%s stands behind a wall"), Name), MinX < MaxX)) continue;
		for (const FVector2D& Out : { FVector2D(MinX - 2.8f, C.Y), FVector2D(MaxX + 2.8f, C.Y) })
		{
			bool bWalk = !Near(B, Out, 1.6f) && Out.SizeSquared() <= FMath::Square(R - 2.f);
			for (int32 K = 0; K <= 40; ++K) bWalk &= !Near(B, FMath::Lerp(C, Out, K / 40.f), 1.6f);
			const float View = ForwardView(B, R, Out, Dir, Enemy.Y, 35.f);
			TestTrue(FString::Printf(TEXT("%s can be left past the wall's end at x = %.1f, and that spot looks ahead (%.0f%% of the view)"), Name, Out.X, View * 100.f), bWalk && View >= .05f);
		}
	}

	// ---- close quarters: sight lines under 20 m
	for (const TCHAR* Name : { TEXT("cq_blue"), TEXT("cq_red") })
	{
		const FWarZone* Z = FRobotArenaLayout::Mark(M, Name);
		if (!TestNotNull(*FString::Printf(TEXT("proving marks %s"), Name), Z)) continue;
		TArray<float> Lines;
		for (int32 X = FMath::FloorToInt(Z->CX - Z->R); X <= FMath::CeilToInt(Z->CX + Z->R); ++X)
			for (int32 Zz = FMath::FloorToInt(Z->CZ - Z->R); Zz <= FMath::CeilToInt(Z->CZ + Z->R); ++Zz)
			{
				const FVector2D P(X, Zz);
				if (FVector2D::Distance(P, At(*Z)) > Z->R || Near(B, P, 1.f)) continue;
				for (int32 K = 0; K < 24; ++K)
				{
					const float A = 2.f * PI * K / 24.f;
					float Free = 60.f;
					for (int32 I = 1; I <= 120; ++I)
					{
						const FVector2D Q = P + FVector2D(FMath::Sin(A), FMath::Cos(A)) * (I * .5f);
						if (Q.SizeSquared() > R * R || Blocked(B, P, 3.9f, Q, 3.9f)) { Free = I * .5f; break; }
					}
					Lines.Add(Free);
				}
			}
		Lines.Sort();
		const float Median = Lines.Num() ? Lines[Lines.Num() / 2] : 999.f;
		TestTrue(FString::Printf(TEXT("%s is close quarters: the median sight line is %.1f m, under 20 m"), Name, Median), Lines.Num() > 0 && Median < 20.f);
	}

	// ---- the core kit: its own list, only the kit's frames and guns, every frame and gun used, nobody overloaded
	{
		const TSet<FString> KitFrames = { TEXT("scout"), TEXT("brawler"), TEXT("juggernaut") };
		const TSet<FString> KitGuns = { TEXT("autocannon"), TEXT("railgun"), TEXT("laser"), TEXT("scatter"), TEXT("rockets"), TEXT("mg") };
		TestTrue(TEXT("six to eight kit robots"), D.KitPresets.Num() >= 6 && D.KitPresets.Num() <= 8);
		TSet<FString> Ids, FramesUsed, GunsUsed;
		for (const FPresetDef& P : D.KitPresets)
		{
			const FRobotLoadout& Lo = P.Loadout;
			TestTrue(TEXT("kit robot has a new id and a name: ") + P.Id, !P.Id.IsEmpty() && !Ids.Contains(P.Id) && !P.Name.IsEmpty());
			Ids.Add(P.Id);
			const FChassisDef* Ch = D.Chassis.Find(Lo.Chassis);
			bool bKit = Ch && KitFrames.Contains(Lo.Chassis) && D.Legs.Contains(Lo.Legs) && D.Reactors.Contains(Lo.Reactor) && D.Armor.Contains(Lo.Armor) && Lo.Weapons.Num() > 0;
			for (const TPair<FString, FString>& W : Lo.Weapons) bKit &= KitGuns.Contains(W.Value) && D.Weapons.Contains(W.Value) && Ch && Ch->Slots.Contains(W.Key);
			TestTrue(P.Id + TEXT(": a kit frame and kit guns, each in a slot the frame has"), bKit);
			FramesUsed.Add(Lo.Chassis);
			for (const TPair<FString, FString>& W : Lo.Weapons) GunsUsed.Add(W.Value);
			const FRobotStats St = URobotDuelDataSubsystem::ComputeStats(D, Lo, [](const FString&, const FString&) { return FItemState(); });
			TestFalse(FString::Printf(TEXT("%s is not overloaded on basic gear (%.0f of %.0f)"), *P.Id, St.PayloadUsed, St.Capacity), St.bOverloaded);
			TestFalse(P.Id + TEXT(": not also a menu preset's name"), D.Presets.ContainsByPredicate([&](const FPresetDef& Q) { return Q.Name == P.Name; }));
		}
		TestTrue(TEXT("every kit frame is used"), FramesUsed.Num() == KitFrames.Num());
		TestTrue(TEXT("every kit gun is used"), GunsUsed.Num() == KitGuns.Num());
		TestTrue(TEXT("a kit robot can be found by id and by number"), D.KitPresets.Num() > 1 && FRobotArenaLayout::KitIndex(D, D.KitPresets[1].Id) == 1 && FRobotArenaLayout::KitIndex(D, TEXT("1")) == 1 && FRobotArenaLayout::KitIndex(D, TEXT("no_such_kit")) == INDEX_NONE);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotOutpostLayoutTest, "RobotDuel.Arena.OutpostLayout", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotOutpostLayoutTest::RunTest(const FString&)
{
	using namespace RobotArenaLayoutTest;
	FRobotDuelData D; FString Json;
	if (!TestTrue(TEXT("game data loads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json")))
		&& FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	const FMapDef* Found = D.ArenaLayouts.Find(TEXT("outpost"));
	if (!TestNotNull(TEXT("DATA.arenaLayouts has \"outpost\""), Found)) return false;
	TestTrue(TEXT("offline builds it, online still builds the classic arena"), &FRobotArenaLayout::InPlay(D, TEXT("outpost"), false) == Found && &FRobotArenaLayout::InPlay(D, TEXT("outpost"), true) == &D.Arena);
	TestTrue(TEXT("the layout list has outpost"), FRobotArenaLayout::Ids(D).Contains(TEXT("outpost")));

	const FMapDef& M = *Found;
	const TArray<FBlock> B = FRobotArenaLayout::Blocks(M);
	const float R = M.Radius, S = M.SpawnDistance;
	TestTrue(TEXT("outpost is mirrored: every pillar, wall, container, crate and barrel has a twin on the other side"), Mirrored(M));
	auto Mark = [&](const FString& Name) -> const FWarZone*
	{
		const FWarZone* Z = FRobotArenaLayout::Mark(M, Name);
		TestNotNull(*FString::Printf(TEXT("outpost marks %s"), *Name), Z);
		return Z;
	};
	// blue holds the south (z < 0) and the attack on it starts in red's staging area; red is the mirror image
	TArray<FVector2D> Posts;
	for (int32 I = 1; I <= 5; ++I)
	{
		const FWarZone* Pb = Mark(FString::Printf(TEXT("post_blue_%d"), I));
		const FWarZone* Pr = Mark(FString::Printf(TEXT("post_red_%d"), I));
		if (Pb) Posts.Add(At(*Pb));
		TestTrue(*FString::Printf(TEXT("post %d is mirrored"), I), Pb && Pr && Same(Pb->CX, Pr->CX) && Same(Pb->CZ, -Pr->CZ) && Pb->CZ < 0.f);
	}
	const FWarZone* Goal = Mark(TEXT("objective_blue"));
	const FWarZone* GoalRed = Mark(TEXT("objective_red"));
	const FWarZone* Staging = Mark(TEXT("staging_red"));
	const FWarZone* StagingBlue = Mark(TEXT("staging_blue"));
	if (!Goal || !GoalRed || !Staging || !StagingBlue || Posts.Num() != 5) return false;
	TestTrue(TEXT("the objectives and staging areas are mirrored"), Same(Goal->CX, GoalRed->CX) && Same(Goal->CZ, -GoalRed->CZ) && Same(Goal->R, GoalRed->R)
		&& Same(Staging->CX, StagingBlue->CX) && Same(Staging->CZ, -StagingBlue->CZ) && Staging->CZ > 0.f);

	// ---- the spawns: clear, inside the ring and out of each other's sight
	{
		const FVector2D BlueSpawn(0.f, -S), RedSpawn(0.f, S);
		TestTrue(TEXT("both spawns are 2 m clear of solid pieces and 6 m inside the ring"), !Near(B, BlueSpawn, 2.f) && !Near(B, RedSpawn, 2.f) && S + 6.f <= R);
		int32 Leaks = 0;
		for (float E1 : Eyes) for (float E2 : { 1.f, 3.4f, 4.7f, 5.5f }) for (int32 D1 = -2; D1 <= 2; D1 += 2) for (int32 D2 = -2; D2 <= 2; D2 += 2)
			Leaks += Blocked(B, BlueSpawn + FVector2D(D1, 0.f), E1, RedSpawn + FVector2D(D2, 0.f), E2) ? 0 : 1;
		TestEqual(TEXT("no line of sight from one spawn to the other"), Leaks, 0);
	}

	// ---- the posts: held (clear of the AI's wall nudge, 1.9 + 1.2 m), behind a line that hides the legs and not the guns
	for (const FVector2D& P : Posts)
	{
		TestTrue(*FString::Printf(TEXT("post (%.1f, %.1f) is 3.1 m clear of every block and inside the ring"), P.X, P.Y), !Near(B, P, 3.1f) && P.Size() < R - 3.f);
		int32 All = 0, Legs = 0, Guns = 0;
		for (int32 X = -45; X <= 45; X += 3)
			for (int32 Z = -45; Z <= 45; Z += 3)
			{
				const FVector2D G(X, Z);
				const float Dist = FVector2D::Distance(G, P);
				if (Z <= -10 || G.SizeSquared() > FMath::Square(R - 2.f) || Dist < 15.f || Dist > 60.f) continue;
				++All;
				Legs += Blocked(B, G, 3.9f, P, 1.2f) ? 1 : 0;
				Guns += Blocked(B, G, 3.9f, P, 3.9f) ? 0 : 1;
			}
		const float Hidden = All ? float(Legs) / All : 0.f, Seen = All ? float(Guns) / All : 0.f;
		TestTrue(*FString::Printf(TEXT("post (%.1f, %.1f): legs hidden from %.0f%% of the places ahead, guns over the line seen from %.0f%%"), P.X, P.Y, Hidden * 100.f, Seen * 100.f), All > 0 && Hidden >= .75f && Seen >= .6f);
	}

	// ---- the staging area: clear, and out of sight of every post (eyes to bodies, 2 m either side of each start)
	{
		int32 Leaks = 0;
		bool bClear = true;
		for (int32 Dx = -8; Dx <= 8; Dx += 4)
		{
			const FVector2D Start(Staging->CX + Dx, Staging->CZ);
			bClear &= !Near(B, Start, 1.5f) && Start.Size() < R - 3.f;
			for (const FVector2D& P : Posts)
				for (float E1 : Eyes) for (float E2 : { 1.f, 3.4f, 3.9f, 4.4f, 4.7f, 5.5f }) for (int32 Side = -2; Side <= 2; Side += 2)
					Leaks += Blocked(B, P, E1, Start + FVector2D(Side, 0.f), E2) ? 0 : 1;
		}
		TestTrue(TEXT("the staging area has room for five starts 4 m apart, 1.5 m clear of every block"), bClear);
		TestEqual(TEXT("no post can see into the staging area"), Leaks, 0);
	}

	// ---- the objective: open, inside the ring, behind the posts, and the attack has a way to it
	{
		const FVector2D G = At(*Goal);
		TestTrue(TEXT("the objective is open (no block inside it) and inside the ring"), !Near(B, G, Goal->R) && G.Size() + Goal->R <= R - 2.f);
		for (const FVector2D& P : Posts)
		{
			const float Back = FRobotArenaLayout::RouteLength(M, B, P, G);
			TestTrue(*FString::Printf(TEXT("post (%.1f, %.1f) is outside the objective and %.0f m from it on foot (at most 30)"), P.X, P.Y, Back), FVector2D::Distance(P, G) > Goal->R && Back > 0.f && Back <= 30.f);
		}
		for (int32 Dx = -8; Dx <= 8; Dx += 4)
		{
			const FVector2D Start(Staging->CX + Dx, Staging->CZ);
			const float Route = FRobotArenaLayout::RouteLength(M, B, Start, G), Straight = FVector2D::Distance(Start, G);
			TestTrue(*FString::Printf(TEXT("the attack has a route from (%.0f, %.0f) to the objective: %.0f m, at most 1.4 times the straight %.0f m"), Start.X, Start.Y, Route, Straight), Route > 0.f && Route <= 1.4f * Straight);
		}
	}
	return true;
}

// The parapet line (TC05, issue #158): a mirrored row of single containers, 2.6 m high, across each half. The marks
// parapet_bw / parapet_rw are the places TC05 fights from: clear of the AI's wall nudge (3.1 m), 3.25 m behind a
// container that only reaches a walker's waist, so two robots standing at the marks see each other over both rows
// while a point 1.5 m up behind the far row is hidden. The AI can walk from spawn to spawn and from a spawn to its mark.
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRobotParapetLayoutTest, "RobotDuel.Arena.ParapetLayout", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRobotParapetLayoutTest::RunTest(const FString&)
{
	using namespace RobotArenaLayoutTest;
	FRobotDuelData D; FString Json;
	if (!TestTrue(TEXT("game data loads"), FFileHelper::LoadFileToString(Json, *(FPaths::ProjectContentDir() / TEXT("Data/RobotDuelData.json")))
		&& FJsonObjectConverter::JsonObjectStringToUStruct(Json, &D, 0, 0))) return false;
	const FMapDef* Found = D.ArenaLayouts.Find(TEXT("parapet"));
	if (!TestNotNull(TEXT("DATA.arenaLayouts has \"parapet\""), Found)) return false;
	const FMapDef& M = *Found;
	const TArray<FBlock> B = FRobotArenaLayout::Blocks(M);
	const float R = M.Radius, S = M.SpawnDistance;
	const FVector2D BlueSpawn(0.f, -S), RedSpawn(0.f, S);

	bool bMirror = true, bSingle = true;
	for (const FMapContainer& C : M.Containers)
	{
		bMirror &= M.Containers.ContainsByPredicate([&](const FMapContainer& Q) { return Same(C.X, Q.X) && Same(C.Z, -Q.Z) && C.Height == Q.Height && MirrorYaw(C.Rot, Q.Rot) && Same(C.Twist, -Q.Twist); });
		if (FMath::Abs(C.Z) > 10.f) bSingle &= C.Height == 1;
	}
	TestTrue(TEXT("parapet is mirrored: every container has a twin at (x, -z)"), bMirror && M.Pillars.Num() == 0 && M.LowWalls.Num() == 0);
	TestTrue(TEXT("the parapet rows are single containers (2.6 m), below every eye height"), bSingle);
	TestTrue(TEXT("both spawns are 5 m clear of solid pieces and 8 m inside the ring"), !Near(B, BlueSpawn, 5.f) && !Near(B, RedSpawn, 5.f) && S + 8.f <= R);
	TestTrue(TEXT("the AI has a route from spawn to spawn round the parapets"), FRobotArenaLayout::RouteLength(M, B, BlueSpawn, RedSpawn) > 0.f);

	const FWarZone* Bw = FRobotArenaLayout::Mark(M, TEXT("parapet_bw"));
	const FWarZone* Rw = FRobotArenaLayout::Mark(M, TEXT("parapet_rw"));
	if (!TestNotNull(TEXT("parapet marks parapet_bw"), Bw) || !TestNotNull(TEXT("parapet marks parapet_rw"), Rw)) return false;
	TestTrue(TEXT("the two marks are mirror images"), Same(Bw->CX, Rw->CX) && Same(Bw->CZ, -Rw->CZ));
	for (const FWarZone* Z : { Bw, Rw })
	{
		const FVector2D P = At(*Z), Ahead(0.f, Z->CZ < 0.f ? 1.f : -1.f);
		const FVector2D Spawn = Z->CZ < 0.f ? BlueSpawn : RedSpawn;
		TestTrue(FString::Printf(TEXT("%s is clear of the AI's wall nudge (3.1 m)"), *Z->Name), !Near(B, P, 3.1f));
		TestTrue(FString::Printf(TEXT("%s stands behind a container no taller than 2.6 m, 3 - 4.5 m ahead"), *Z->Name),
			Near(B, P + Ahead * 4.5f, 0.f) && !Near(B, P + Ahead * 3.f, 0.f) && !Near(B, P + Ahead * 4.5f, 0.f, 2.7f));
		TestTrue(FString::Printf(TEXT("the AI can walk from its spawn to %s"), *Z->Name), FRobotArenaLayout::RouteLength(M, B, Spawn, P) > 0.f);
	}
	TestFalse(TEXT("standing at the marks, two robots see each other over both rows (eyes 3.4 m)"), Blocked(B, At(*Bw), 3.4f, At(*Rw), 3.4f));
	TestTrue(TEXT("from one mark at 3.9 m, a point 1.5 m up at the other mark is behind its parapet"), Blocked(B, At(*Rw), 3.9f, At(*Bw), 1.5f) && Blocked(B, At(*Bw), 3.9f, At(*Rw), 1.5f));
	return true;
}
#endif
