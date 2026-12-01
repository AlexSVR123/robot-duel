// Village (Alesino): rd.AlesinoDrive [quick] [quit]
//
// The cars-and-poles contract, driven for real. For every chassis (every kind of legs is among their presets) a
// robot goes straight through a parked car and through the foot of a line pole, in both directions, over the whole
// thing and then back over what is left of it:
//   - as the player's own robot: the pawn a person drives, with its boom camera live; only the keys are replaced by
//     a held throttle (this command cannot press real keys);
//   - under the AI's own controller, sent to a point straight beyond the obstacle (its travel order, the one that
//     steers round whatever is in Blocks).
// Each run reports whether the robot got through, its slowest speed over the obstacle against its free speed just
// before it, how far it left its line, whether the camera boom met the obstacle, and what became of the obstacle.
// Before the runs it checks every car and pole of the map against the contract (object type and responses, nothing
// in Blocks, Footprints or Pillars, a pawn sweep passes through, the game's own shot trace hits), takes one car and
// one pole down by fire in steps, and has a new match stand them up again. For every chassis it also walks the
// robot's body along the street, the roads, the loop, both base yards and round the shops and lists what is in the
// way. Lines go to the log (ALESINO_DRIVE ...) and to Saved/AlesinoReview/drive.txt.
//
// rd.AlesinoNet server | client [late]: the same contract across three processes (see FAlesinoNet below).
#if !UE_BUILD_SHIPPING
#include "RobotAIController.h"
#include "RobotArena.h"
#include "RobotAutumnWind.h"
#include "RobotCombat.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotOnline.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "RobotVillageLayout.h"
#include "RobotVillageScenery.h"
#include "Components/BoxComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/SpringArmComponent.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "UObject/UObjectIterator.h"

namespace
{
	struct FAlesinoDrive
	{
		TWeakObjectPtr<UWorld> W; bool Quit = false, Quick = false; float Wait = 1.f, Held = 0.f; int32 Phase = 0;
		TArray<FRobotLoadout> Loads; TArray<FString> Names; int32 Li = 0, Run = 0;
		FString Out; int32 Checks = 0, Failed = 0;
		/** the body of the chassis in hand: half size, cm */
		FVector Ext = FVector(150.f);
		TArray<UPrimitiveComponent*> Ground; TSet<const UPrimitiveComponent*> Props;
		int32 Car = INDEX_NONE, Pole = INDEX_NONE; FVector2D CarDir = FVector2D(0.f, 1.f), PoleDir = FVector2D(0.f, 1.f);
		// the run in hand
		TWeakObjectPtr<ARobotPawn> Mover; TWeakObjectPtr<ARobotAIController> Pilot; bool bAI = false, bCar = false, bIntact = false;
		int32 Obst = INDEX_NONE; FVector ObstAt = FVector::ZeroVector; FVector2D Dir = FVector2D(0.f, 1.f);
		float T = 0.f, Free = 0.f, Slowest = 1e9f, Side = 0.f; bool bCam = false, bBoom = false, bOver = false;

		ARobotDuelGameMode* G() const { return W->GetAuthGameMode<ARobotDuelGameMode>(); }
		ARobotArena* Arena() const { return ARobotArena::Find(W.Get()); }
		void Line(const FString& S) { UE_LOG(LogTemp, Display, TEXT("ALESINO_DRIVE %s"), *S); Out += S + TEXT("\n"); }
		void Verdict(bool bPass) { ++Checks; if (!bPass) ++Failed; }

		void Collect()
		{
			const FRobotDuelData& D = URobotDuelDataSubsystem::D(W.Get());
			TSet<FString> Legs;
			TArray<FString> Keys; D.Chassis.GetKeys(Keys); Keys.Sort();
			for (const FString& K : Keys)
			{
				FRobotLoadout Lo; Lo.Chassis = K;
				if (const FPresetDef* P = D.Presets.FindByPredicate([&K](const FPresetDef& Pr) { return Pr.Loadout.Chassis == K; })) Lo = P->Loadout;
				Loads.Add(Lo); Names.Add(FString::Printf(TEXT("%s/%s"), *Lo.Chassis, *Lo.Legs)); Legs.Add(Lo.Legs);
			}
			// every kind of legs: any that the first preset of each chassis left out rides under a preset that has it
			TArray<FString> LegKeys; D.Legs.GetKeys(LegKeys); LegKeys.Sort();
			for (const FString& L : LegKeys)
			{
				if (Legs.Contains(L)) continue;
				FRobotLoadout Lo = Loads.Num() ? Loads[0] : FRobotLoadout();
				if (const FPresetDef* P = D.Presets.FindByPredicate([&L](const FPresetDef& Pr) { return Pr.Loadout.Legs == L; })) Lo = P->Loadout; else Lo.Legs = L;
				Loads.Add(Lo); Names.Add(FString::Printf(TEXT("%s/%s"), *Lo.Chassis, *Lo.Legs)); Legs.Add(L);
			}
			if (Quick && Loads.Num() > 2) { Loads.SetNum(2); Names.SetNum(2); }
		}
		void StartMatch()
		{
			FMath::RandInit(4807); FMath::SRandInit(4807);
			ARobotDuelGameMode* Gm = G();
			Gm->EnterMenu(); Gm->SetMapChoice(3); Gm->SetMode(ERobotMatchMode::VsAI); Gm->BattleRule = ERobotBattleRule::Elimination;
			Gm->bUseCustomLoadouts = true; Gm->PlayerLoadout = Loads[Li]; Gm->EnemyLoadout = Loads[Li];
			Gm->StartMatch(); Gm->Countdown = 0; Gm->Tick(.016f);
			if (APlayerController* PC = W->GetFirstPlayerController()) if (PC->GetHUD()) PC->GetHUD()->bShowHUD = false;
		}
		ARobotPawn* Player() const { APlayerController* PC = W->GetFirstPlayerController(); return PC ? Cast<ARobotPawn>(PC->GetPawn()) : nullptr; }
		ARobotPawn* Foe() const { ARobotPawn* P = Player(); for (ARobotPawn* R : G()->Robots) if (R && R != P) return R; return nullptr; }

		/** the terrain (robots ride over it by height, their sweeps ignore it) and the arena's floor slab */
		static bool IsGround(const UPrimitiveComponent* C)
		{
			if (!C) return true;
			if (C->IsA<UProceduralMeshComponent>() || C->ComponentHasTag(TEXT("Ground"))) return true;
			return !C->IsA<UInstancedStaticMeshComponent>() && C->IsA<UStaticMeshComponent>() && C->GetComponentScale().GetMax() > 150.f;
		}
		static FString Name(const UPrimitiveComponent* C)
		{
			if (!C) return TEXT("?");
			FString N = C->GetName();
			if (const UStaticMeshComponent* S = Cast<UStaticMeshComponent>(C)) if (S->GetStaticMesh()) N = S->GetStaticMesh()->GetName();
			// a plain box says nothing by its name: where it is and how big
			if (!C->IsA<UInstancedStaticMeshComponent>() && (N == TEXT("Cube") || N == TEXT("Cylinder")))
			{
				const FVector L = C->GetComponentLocation(), Sc = C->GetComponentScale();
				N += FString::Printf(TEXT("[%.1fx%.1fx%.1fm at map (%.1f, %.1f)%s]"), Sc.X, Sc.Y, Sc.Z, L.Y * 0.01f, L.X * 0.01f, C->IsVisible() ? TEXT("") : TEXT(" unseen"));
			}
			return N;
		}
		/** what a robot flattens by walking into it (fences, greenhouses, woodpiles: RobotVillage.cpp tags them) */
		static bool IsSoft(const UPrimitiveComponent* C) { return C && C->ComponentHasTag(TEXT("Soft")); }
		FCollisionQueryParams Query() const
		{
			FCollisionQueryParams Q; Q.bTraceComplex = false;
			for (ARobotPawn* R : G()->Robots) if (R) Q.AddIgnoredActor(R);
			Q.AddIgnoredComponents(Ground);
			return Q;
		}
		/** a square corridor Half wide, 13 m either way from At along D, at robot height: is it free for a pawn? */
		bool Corridor(const FVector& At, const FVector2D& D, float Half, FString* Why = nullptr) const
		{
			const float Len = 1300.f + Half;
			const FVector Mid(At.X, At.Y, FRobotGround::Z(At.X, At.Y) + 95.f), Go(D.X * Len, D.Y * Len, 0.f);
			FHitResult H;
			const FQuat Rot(FRotator(0.f, FMath::RadiansToDegrees(FMath::Atan2(D.Y, D.X)), 0.f));
			// as a robot's body meets the world: it ignores rubble, and the fences and greenhouses it flattens
			FCollisionResponseParams Body; Body.CollisionResponse.SetResponse(ECC_PhysicsBody, ECR_Ignore); Body.CollisionResponse.SetResponse(ECC_WorldDynamic, ECR_Ignore);
			if (!W->SweepSingleByChannel(H, Mid - Go, Mid + Go, Rot, ECC_Pawn, FCollisionShape::MakeBox(FVector(Half, Half, 75.f)), Query(), Body)) return true;
			if (Why) *Why = Name(H.GetComponent());
			return false;
		}
		/** the car or pole nearest the middle of the village with a free straight line through it */
		bool Pick(int32 Kind, int32& OutIdx, FVector2D& OutDir, int32 Except = INDEX_NONE) const
		{
			const ARobotArena* A = Arena(); if (!A) return false;
			TArray<int32> Idx;
			for (int32 i = 0; i < A->NumBreakables(); ++i) if (A->BreakKind(i) == Kind && A->BreakPiece(i) && i != Except) Idx.Add(i);
			Idx.Sort([A](int32 L, int32 R) { return A->BreakLoc(L).SizeSquared2D() < A->BreakLoc(R).SizeSquared2D(); });
			const float Half = FMath::Max(FMath::Max(Ext.X, Ext.Y) + 20.f, 340.f);
			for (int32 I : Idx)
				for (float Deg : { 90.f, 0.f, 45.f, 135.f })
				{
					const FVector2D D(FMath::Cos(FMath::DegreesToRadians(Deg)), FMath::Sin(FMath::DegreesToRadians(Deg)));
					if (Corridor(A->BreakLoc(I), D, Half)) { OutIdx = I; OutDir = D; return true; }
				}
			return false;
		}

		/** every car and pole of the map against the contract */
		void Static()
		{
			ARobotArena* A = Arena(); URobotCombatSubsystem* Cs = URobotCombatSubsystem::Get(W.Get()); if (!A || !Cs) return;
			int32 Cars = 0, Poles = 0, Bad = 0;
			for (int32 i = 0; i < A->NumBreakables(); ++i)
			{
				const int32 Kind = A->BreakKind(i); if (Kind == 0) continue;
				UStaticMeshComponent* C = A->BreakPiece(i); if (!C) continue;
				(Kind == 1 ? Cars : Poles)++;
				const FVector At = A->BreakLoc(i); const FVector2D At2(At.X, At.Y);
				FString Why;
				if (C->GetCollisionObjectType() != ECC_WorldDynamic) Why += TEXT(" object-type");
				if (C->GetCollisionEnabled() != ECollisionEnabled::QueryOnly) Why += TEXT(" not-query-only");
				if (C->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Ignore) Why += TEXT(" pawn-response");
				if (C->GetCollisionResponseToChannel(ECC_Camera) != ECR_Ignore) Why += TEXT(" camera-response");
				if (C->GetCollisionResponseToChannel(ECC_PhysicsBody) != ECR_Ignore) Why += TEXT(" physics-response");
				if (C->GetCollisionResponseToChannel(ECC_WorldStatic) != ECR_Ignore) Why += TEXT(" world-static-response");
				if (C->GetCollisionResponseToChannel(ECC_Visibility) != ECR_Block) Why += TEXT(" visibility-response");
				if (C->CanEverAffectNavigation()) Why += TEXT(" affects-navigation");
				for (const FArenaBlock& B : A->Blocks) if (FVector2D::Distance(B.C, At2) < 60.f) { Why += TEXT(" in-Blocks"); break; }
				for (const FArenaBlock& B : A->Footprints) if (FVector2D::Distance(B.C, At2) < 60.f) { Why += TEXT(" in-Footprints"); break; }
				for (const FVector2D& P : A->Pillars) if (FVector2D::Distance(P, At2) < 60.f) { Why += TEXT(" in-Pillars"); break; }
				// a robot-sized box swept straight through it on the pawn channel and the boom's probe: neither meets it
				const FVector Mid = At + FVector(0.f, 0.f, 200.f);
				for (const FVector& Along : { FVector(0.f, 600.f, 0.f), FVector(600.f, 0.f, 0.f) })
				{
					TArray<FHitResult> Hits; FCollisionQueryParams Q; Q.bTraceComplex = false;
					W->SweepMultiByChannel(Hits, Mid - Along, Mid + Along, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeBox(FVector(150.f, 150.f, 180.f)), Q);
					if (Hits.ContainsByPredicate([C](const FHitResult& H) { return H.GetComponent() == C; })) { Why += TEXT(" pawn-sweep-hits"); break; }
					Hits.Reset();
					W->SweepMultiByChannel(Hits, Mid - Along, Mid + Along, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(12.f), Q);
					if (Hits.ContainsByPredicate([C](const FHitResult& H) { return H.GetComponent() == C; })) { Why += TEXT(" camera-probe-hits"); break; }
				}
				// the game's own shot trace does meet it (from four sides: something else may stand in one line of fire)
				const FVector Aim = At + FVector(0.f, 0.f, Kind == 1 ? 70.f : 300.f);
				bool bShot = false;
				for (const FVector& From : { FVector(500.f, 0.f, 0.f), FVector(0.f, 500.f, 0.f), FVector(-500.f, 0.f, 0.f), FVector(0.f, -500.f, 0.f) })
				{
					FHitResult Shot;
					if (Cs->FirstHit(Aim + From, -From.GetSafeNormal(), 10.f, nullptr, Shot) && Shot.GetComponent() == C) { bShot = true; break; }
				}
				if (!bShot) Why += TEXT(" shot-misses");
				if (!Why.IsEmpty()) { ++Bad; Line(FString::Printf(TEXT("static FAIL %s #%d at map (%.1f, %.1f):%s"), Kind == 1 ? TEXT("car") : TEXT("pole"), i, At.Y * 0.01f, At.X * 0.01f, *Why)); }
			}
			Line(FString::Printf(TEXT("static cars=%d poles=%d bad=%d blocks=%d footprints=%d pillars=%d %s"), Cars, Poles, Bad, A->Blocks.Num(), A->Footprints.Num(), A->Pillars.Num(), Bad || !Cars || !Poles ? TEXT("FAIL") : TEXT("PASS")));
			Verdict(!Bad && Cars && Poles);
		}
		/** fire takes one down in steps; a new match stands it up */
		void Fire(int32 Kind, const TCHAR* What)
		{
			ARobotArena* A = Arena(); if (!A) return;
			int32 I = INDEX_NONE;
			for (int32 i = A->NumBreakables() - 1; i >= 0; --i) if (A->BreakKind(i) == Kind && A->BreakPiece(i)) { I = i; break; }
			UStaticMeshComponent* C = I != INDEX_NONE ? A->BreakPiece(I) : nullptr;
			if (!C) { Line(FString::Printf(TEXT("fire %s none-found FAIL"), What)); Verdict(false); return; }
			const FString Mesh0 = C->GetStaticMesh() ? C->GetStaticMesh()->GetName() : FString();
			const FQuat Rot0 = C->GetComponentQuat(); const FVector Loc0 = C->GetComponentLocation();
			FString Stages;
			for (int32 k = 0; k < 4; ++k)
			{
				A->HitStructure(C, Kind == 1 ? 112.f : 92.f, A->BreakLoc(I) + FVector(0.f, 0.f, 80.f), FVector(0.f, 1.f, 0.f));
				Stages += FString::Printf(TEXT("%d "), A->BreakStage(I));
			}
			const int32 Last = A->BreakStage(I);
			A->Tick(3.f); // the crumple / the fall plays out
			const FString Mesh1 = C->GetStaticMesh() ? C->GetStaticMesh()->GetName() : FString();
			const bool bDown = Kind == 1 ? (Last >= 4 && Mesh1.Contains(TEXT("Crushed"))) : (Last >= 5 && !C->GetComponentQuat().Equals(Rot0, 0.05f));
			A->ResetProps();
			const bool bBack = A->BreakStage(I) == 0 && C->GetStaticMesh() && C->GetStaticMesh()->GetName() == Mesh0 && C->GetComponentQuat().Equals(Rot0, 1e-3f) && C->GetComponentLocation().Equals(Loc0, 0.5f) && C->IsVisible();
			Line(FString::Printf(TEXT("fire %s #%d stages=[%s] mesh=%s->%s down=%d restored=%d %s"), What, I, *Stages.TrimEnd(), *Mesh0, *Mesh1, bDown, bBack, bDown && bBack ? TEXT("PASS") : TEXT("FAIL")));
			Verdict(bDown && bBack);
		}
		/** this chassis' body walked along the street, the roads, the loop, both base yards and round the shops */
		void Roads()
		{
			using namespace RobotAlesino;
			int32 Samples = 0, HardMain = 0, HardLane = 0, Soft = 0;
			TMap<FString, int32> What;
			const FCollisionQueryParams Q = Query();
			auto Probe = [&](const FVector2D& MapP, const FVector2D& MapDir, const TCHAR* Where, bool bMain)
			{
				if (MapP.Size() > Radius - 6.f) return;
				const FVector2D U = ARobotArena::ToUE(MapP.X, MapP.Y);
				const FVector Pos(U.X, U.Y, FRobotGround::Z(U.X, U.Y) + 95.f);
				const FQuat Rot(FRotator(0.f, FMath::RadiansToDegrees(FMath::Atan2(MapDir.X, MapDir.Y)), 0.f));
				TArray<FOverlapResult> Ov;
				// rubble (physics bodies) is nothing to a robot's body: it ignores them
				FCollisionResponseParams Body; Body.CollisionResponse.SetResponse(ECC_PhysicsBody, ECR_Ignore);
				W->OverlapMultiByChannel(Ov, Pos, Rot, ECC_Pawn, FCollisionShape::MakeBox(FVector(Ext.X, Ext.Y, 75.f)), Q, Body);
				++Samples;
				TSet<FString> Seen;
				for (const FOverlapResult& O : Ov)
				{
					if (!O.bBlockingHit || IsGround(O.GetComponent())) continue;
					const FString N = Name(O.GetComponent());
					if (Seen.Contains(N)) continue;
					Seen.Add(N);
					// what it flattens by walking into it (fences, greenhouses, woodpiles) does not stop it either
					const bool bSoft = IsSoft(O.GetComponent()) || O.GetComponent()->GetCollisionObjectType() == ECC_WorldDynamic;
					if (bSoft) ++Soft; else if (bMain) ++HardMain; else ++HardLane;
					int32& Cnt = What.FindOrAdd(FString::Printf(TEXT("%s:%s%s"), Where, *N, bSoft ? TEXT("(flattened)") : TEXT("")));
					if (++Cnt == 1 && !bSoft) Line(FString::Printf(TEXT("  in the way: %s on %s at map (%.1f, %.1f)"), *N, Where, MapP.X, MapP.Y));
				}
			};
			for (float X = -StreetHalf; X <= StreetHalf; X += 2.f) Probe(FVector2D(X, 0.f), FVector2D(1.f, 0.f), TEXT("street"), true);
			for (const FAlRoad& R : GAlRoads)
			{
				if (R.Kind == 2) continue; // footpaths are for people
				for (int32 i = 0; i + 1 < R.P.Num(); ++i)
				{
					const FVector2D D = R.P[i + 1] - R.P[i]; const float L = D.Size(); if (L < 0.5f) continue;
					for (float S = 0.f; S <= L; S += 2.f) Probe(R.P[i] + D * (S / L), D / L, R.Name, R.Kind == 0);
				}
			}
			const float Lr = (GAlLoopR + GAlLoopIsland) * 0.5f;
			for (int32 k = 0; k < 36; ++k)
			{
				const FVector2D Rd = RobotAlesino::Dir(k * 10.f);
				Probe(FVector2D(GAlLoopX, GAlLoopZ) + Rd * Lr, FVector2D(-Rd.Y, Rd.X), TEXT("loop"), true);
			}
			for (float Sg : { -1.f, 1.f })
				for (float X = -12.f; X <= 12.f; X += 3.f)
					for (float Dz : { -3.f, 0.f, 3.f }) Probe(FVector2D(X, Sg * Spawn + Dz), FVector2D(0.f, -Sg), Sg < 0.f ? TEXT("blue-base") : TEXT("red-base"), true);
			// a shop's pad, where a robot stands to buy (the shop's own kiosk is on its outer edge, 5.3 m out)
			for (int32 s = 0; s < 2; ++s)
				for (int32 k = 0; k < 8; ++k)
				{
					const FVector2D Rd = RobotAlesino::Dir(k * 45.f);
					Probe(FVector2D(GAlShopX[s], GAlShopZ[s]) + Rd * 2.5f, FVector2D(-Rd.Y, Rd.X), s ? TEXT("shop-1") : TEXT("shop-0"), true);
				}
			FString List;
			What.KeySort([](const FString& L, const FString& R) { return L < R; });
			for (const TPair<FString, int32>& P : What) List += FString::Printf(TEXT(" %s x%d"), *P.Key, P.Value);
			if (!List.IsEmpty()) List = TEXT(" |") + List;
			Line(FString::Printf(TEXT("routes %-20s body=%.0fx%.0fcm samples=%d hard-on-main=%d hard-on-lanes=%d flattened=%d %s%s"), *Names[Li], Ext.X * 2.f, Ext.Y * 2.f, Samples, HardMain, HardLane, Soft,
				HardMain ? TEXT("FAIL") : TEXT("PASS"), *List));
			Verdict(HardMain == 0);
		}
		/** the ground pieces a pawn's sweep ignores, and the cars and poles */
		void Scan()
		{
			const ARobotArena* A = Arena();
			Ground.Reset(); Props.Reset();
			for (TObjectIterator<UPrimitiveComponent> It; It; ++It) if (It->GetWorld() == W.Get() && IsGround(*It)) Ground.Add(*It);
			for (int32 i = 0; A && i < A->NumBreakables(); ++i) if (A->BreakKind(i) != 0 && A->BreakPiece(i)) Props.Add(A->BreakPiece(i));
		}
		/** a match is on with the chassis in hand: measure it, choose its obstacles */
		void Setup()
		{
			ARobotArena* A = Arena(); ARobotPawn* P = Player();
			Scan();
			if (P && P->Body) Ext = P->Body->GetScaledBoxExtent();
			if (Li == 0) { Static(); Fire(1, TEXT("car")); Fire(2, TEXT("pole")); }
			Roads();
			Car = Pole = INDEX_NONE;
			const bool bC = Pick(1, Car, CarDir), bP = Pick(2, Pole, PoleDir);
			if (!bC) { Line(FString::Printf(TEXT("%s: no car with a free straight line through it FAIL"), *Names[Li])); Verdict(false); }
			if (!bP) { Line(FString::Printf(TEXT("%s: no pole with a free straight line through it FAIL"), *Names[Li])); Verdict(false); }
			if (A && Li == 0)
			{
				if (bC) Line(FString::Printf(TEXT("car #%d at map (%.1f, %.1f), line along Unreal (%.2f, %.2f)"), Car, A->BreakLoc(Car).Y * 0.01f, A->BreakLoc(Car).X * 0.01f, CarDir.X, CarDir.Y));
				if (bP) Line(FString::Printf(TEXT("pole #%d at map (%.1f, %.1f), line along Unreal (%.2f, %.2f)"), Pole, A->BreakLoc(Pole).Y * 0.01f, A->BreakLoc(Pole).X * 0.01f, PoleDir.X, PoleDir.Y));
			}
		}

		void Freeze(ARobotPawn* R, const FVector2D& At)
		{
			if (!R) return;
			R->Input = FRobotInput(); R->Vel = FVector::ZeroVector;
			R->SetActorTickEnabled(false);
			if (AController* C = R->GetController()) C->SetActorTickEnabled(false);
			R->Place(At, 0.f);
		}
		void Begin()
		{
			ARobotArena* A = Arena(); ARobotPawn* P = Player(); ARobotPawn* F = Foe();
			if (!A || !P || !F) { Line(TEXT("run skipped: no arena or robots FAIL")); Verdict(false); Phase = 5; return; }
			bAI = Run >= 8; bCar = (Run % 8) < 4;
			const int32 K = Run % 4; // 0: one way over the whole thing, 1: back over what is left, 2: the other way over a whole one, 3: back
			bIntact = K == 0 || K == 2;
			Obst = bCar ? Car : Pole;
			if (Obst == INDEX_NONE) { Phase = 5; return; }
			Dir = (bCar ? CarDir : PoleDir) * ((K == 0 || K == 3) ? -1.f : 1.f);
			if (bIntact) A->ResetProps();
			ObstAt = A->BreakLoc(Obst);
			const FVector2D O2(ObstAt.X, ObstAt.Y);
			const float Yaw = FMath::Atan2(Dir.Y, Dir.X);
			// the other robot waits at the far base, out of the way and out of sight
			const FVector2D Far = FVector2D::Distance(O2, FVector2D(9000.f, 0.f)) > FVector2D::Distance(O2, FVector2D(-9000.f, 0.f)) ? FVector2D(9000.f, 0.f) : FVector2D(-9000.f, 0.f);
			for (ARobotPawn* R : G()->Robots) if (R) R->bSafe = false;
			if (!bAI)
			{
				Freeze(F, Far);
				if (APlayerController* PC = W->GetFirstPlayerController()) PC->SetActorTickEnabled(false); // nobody at the keys: the throttle is held below
				P->SetActorTickEnabled(true);
				P->Place(O2 - Dir * 1200.f, Yaw);
				P->Vel = FVector::ZeroVector;
				Mover = P;
			}
			else
			{
				Freeze(P, Far);
				F->SetActorTickEnabled(true);
				// The AI's own driving: a fresh plain pilot with a travel order straight across, the steering every AI
				// robot uses (ARobotAIController with a Goal: the part that goes round whatever is in Blocks). The war
				// layer above it only chooses where to go, and would send this one shopping instead.
				if (AController* Old = F->GetController()) Old->SetActorTickEnabled(false);
				FActorSpawnParameters Sp; Sp.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
				ARobotAIController* Ai = W->SpawnActor<ARobotAIController>(ARobotAIController::StaticClass(), FTransform::Identity, Sp);
				F->Place(O2 - Dir * 1200.f, Yaw);
				F->Vel = FVector::ZeroVector; F->Input = FRobotInput();
				if (Ai) { Ai->Possess(F); Ai->Setup(P, TEXT("normal")); Ai->Goal = O2 + Dir * 1100.f; }
				Pilot = Ai;
				Mover = F;
			}
			if (URobotCombatSubsystem* Cs = URobotCombatSubsystem::Get(W.Get())) Cs->bFighting = true;
			T = 0.f; Free = 0.f; Slowest = 1e9f; Side = 0.f; bCam = false; bBoom = false; bOver = false;
			Phase = 4;
		}
		void Step(float Dt)
		{
			ARobotPawn* R = Mover.Get(); ARobotArena* A = Arena();
			if (!R || !A) { Phase = 5; return; }
			T += Dt;
			if (!bAI) { R->Input = FRobotInput(); R->Input.Throttle = 1.f; }
			const FVector L = R->GetActorLocation();
			const FVector2D Rel(L.X - ObstAt.X, L.Y - ObstAt.Y);
			const float Along = FVector2D::DotProduct(Rel, Dir), Across = Rel.X * -Dir.Y + Rel.Y * Dir.X;
			const float Speed = R->Vel.X * Dir.X + R->Vel.Y * Dir.Y; // m/s along the line
			const float Reach = FMath::Max(Ext.X, Ext.Y);
			if (Along < -Reach - 200.f) Free = FMath::Max(Free, Speed);
			if (FMath::Abs(Along) < Reach + 100.f)
			{
				Slowest = FMath::Min(Slowest, Speed); Side = FMath::Max(Side, FMath::Abs(Across));
				if (FMath::Abs(Across) < FMath::Max(Ext.Y - 20.f, 60.f)) bOver = true;
			}
			if (!bAI && R->CameraArm && FMath::Abs(Along) < 900.f)
			{
				// the boom's own probe, from the robot to where the camera wants to be: a car or a pole must never stop it
				if (R->CameraArm->IsCollisionFixApplied()) bBoom = true;
				FHitResult H; FCollisionQueryParams Q; Q.AddIgnoredActor(R);
				if (W->SweepSingleByChannel(H, R->CameraArm->GetComponentLocation(), R->CameraArm->GetUnfixedCameraPosition(), FQuat::Identity, R->CameraArm->ProbeChannel, FCollisionShape::MakeSphere(R->CameraArm->ProbeSize), Q)
					&& Props.Contains(H.GetComponent())) bCam = true;
			}
			const bool bThrough = Along > Reach + (bAI ? 300.f : 400.f);
			if (!bThrough && T < 14.f && !R->IsOut()) return;
			// ---- the verdict
			const int32 Stage = A->BreakStage(Obst);
			const UStaticMeshComponent* C = A->BreakPiece(Obst);
			const FString Mesh = C && C->GetStaticMesh() ? C->GetStaticMesh()->GetName() : FString();
			const bool bDown = bCar ? (Stage >= 4 && Mesh.Contains(TEXT("Crushed"))) : Stage >= 5;
			const float Ratio = Free > 0.1f && Slowest < 1e8f ? Slowest / Free : 0.f;
			const float RatioMin = bAI ? 0.8f : 0.9f, SideMax = bAI ? 150.f : 60.f;
			const bool bPass = bThrough && bOver && bDown && Ratio > RatioMin && Side < SideMax && !bCam;
			FString Note;
			if (!bThrough) Note += TEXT(" did-not-get-through");
			if (!bOver) Note += TEXT(" went-round");
			if (Ratio <= RatioMin) Note += TEXT(" slowed");
			if (Side >= SideMax) Note += TEXT(" pushed-aside");
			if (bCam) Note += TEXT(" camera-met-it");
			if (!bDown) Note += TEXT(" obstacle-still-standing");
			Line(FString::Printf(TEXT("run %-20s %-6s %-4s %-7s dir=(%+.2f,%+.2f) through=%d over=%d free=%.1fm/s slowest=%.1fm/s ratio=%.2f off-line=%.0fcm boom-short=%d stage=%d t=%.1fs %s%s"),
				*Names[Li], bAI ? TEXT("AI") : TEXT("player"), bCar ? TEXT("car") : TEXT("pole"), bIntact ? TEXT("whole") : TEXT("remains"), Dir.X, Dir.Y, bThrough, bOver, Free, Slowest < 1e8f ? Slowest : 0.f, Ratio, Side, bBoom,
				Stage, T, bPass ? TEXT("PASS") : TEXT("FAIL"), *Note));
			Verdict(bPass);
			if (ARobotAIController* Ai = Pilot.Get()) { Ai->UnPossess(); Ai->Destroy(); }
			Pilot = nullptr;
			R->Input = FRobotInput();
			Phase = 5;
		}
		bool Tick(float Dt)
		{
			if (!W.IsValid()) return false;
			Dt = FMath::Min(Dt, 0.1f);
			if (Phase == 4) { Step(Dt); return true; }
			Wait -= Dt; if (Wait > 0.f) return true;
			switch (Phase)
			{
			case 0:
				Collect();
				Line(FString::Printf(TEXT("loadouts=%d"), Loads.Num()));
				Phase = Loads.Num() ? 1 : 9; return true;
			case 1: StartMatch(); Phase = 2; Wait = 2.f; Held = 0.f; return true;
			case 2:
			{
				// the fight is on by the game's own doing (a perk pick may hold the start)
				const URobotCombatSubsystem* Cs = URobotCombatSubsystem::Get(W.Get());
				if ((!Cs || !Cs->bFighting) && (Held += 0.5f) < 15.f) { Wait = 0.5f; return true; }
				Setup(); Run = 0; Phase = 3; return true;
			}
			case 3: Begin(); return true;
			case 5:
				if (++Run < 16) { Phase = 3; Wait = 0.25f; return true; }
				if (++Li < Loads.Num()) { Phase = 1; return true; }
				Phase = 9; return true;
			default:
				Line(FString::Printf(TEXT("COMPLETE checks=%d failed=%d"), Checks, Failed));
				{
					const FString Folder = FPaths::ProjectSavedDir() / TEXT("AlesinoReview");
					IFileManager::Get().MakeDirectory(*Folder, true);
					FFileHelper::SaveStringToFile(Out, *(Folder / TEXT("drive.txt")));
				}
				UE_LOG(LogTemp, Display, TEXT("ALESINO_DRIVE_COMPLETE checks=%d failed=%d"), Checks, Failed);
				if (Quit) FPlatformMisc::RequestExit(false);
				return false;
			}
		}
	};
	void AlesinoDrive(const TArray<FString>& A, UWorld* W)
	{
		if (!W) return;
		auto T = MakeShared<FAlesinoDrive>(); T->W = W; T->Quit = A.Contains(TEXT("quit")); T->Quick = A.Contains(TEXT("quick"));
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float Dt) { return T->Tick(Dt); }));
	}
	FAutoConsoleCommandWithWorldAndArgs AlesinoDriveCmd(TEXT("rd.AlesinoDrive"), TEXT("Village (Alesino): every chassis straight through a car and a pole, player and AI; routes and bases. [quick] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AlesinoDrive));

	// ------------------------------------------------------------------ three processes: the village over the network
	// rd.AlesinoNet server        a listen server: waits for a guest, starts 3v3 on the Village, shoots one car and one
	//                             pole down, puts the guest's robot on a line through another car and another pole,
	//                             waits for a late guest, lets the wind blow over all three for a while, then starts a
	//                             new match (everything stands again)
	// rd.AlesinoNet client        joins, takes a slot, holds the throttle whenever the host puts its robot on a line
	// rd.AlesinoNet client late   joins while the match runs, after the destruction
	// Every process logs the wind once a second (gust clock, steady strength, gust): the three logs must agree.
	struct FAlesinoNet
	{
		TWeakObjectPtr<UWorld> W; bool Server = false, Late = false, Finished = false; int32 Phase = 0, Passed = 0, Failed = 0;
		double Started = 0, At = 0, LogAt = 0;
		FAlesinoDrive Tool;
		// the host
		int32 FireCar = INDEX_NONE, FirePole = INDEX_NONE, DriveCar = INDEX_NONE, DrivePole = INDEX_NONE;
		FVector2D CarDir = FVector2D(0.f, 1.f), PoleDir = FVector2D(0.f, 1.f), Dir = FVector2D(0.f, 1.f);
		TWeakObjectPtr<ARobotPawn> Guest; bool bCarRun = true, bOver = false; double T0 = 0; float Free = 0.f, Slowest = 1e9f, Side = 0.f; FVector ObstAt = FVector::ZeroVector;
		// a guest
		bool bFirst = false, bBroken = false, bWind = false, bNext = false, bHold = false, bPrev = false; int32 Drives = 0, Snaps = 0, SnapsElse = 0;
		FVector Prev = FVector::ZeroVector, From = FVector::ZeroVector; double FightAt = 0, HoldAt = 0, BrokenAt = 0, NextAt = 0;
		float CFree = 0.f, CSlow = 1e9f, LastTime = 0.f;

		const TCHAR* Role() const { return Server ? TEXT("SERVER") : Late ? TEXT("LATE") : TEXT("CLIENT"); }
		void Check(bool B, const FString& S) { B ? ++Passed : ++Failed; UE_LOG(LogTemp, Display, TEXT("ALESINO_NET %s %s: %s"), Role(), B ? TEXT("PASS") : TEXT("FAIL"), *S); }
		void End() { Finished = true; UE_LOG(LogTemp, Display, TEXT("ALESINO_NET_COMPLETE role=%s passed=%d failed=%d"), Role(), Passed, Failed); FPlatformMisc::RequestExit(false); }
		int32 Guests() const { int32 N = 0; for (FConstPlayerControllerIterator It = W->GetPlayerControllerIterator(); It; ++It) if (It->Get() && !It->Get()->IsLocalController()) ++N; return N; }
		void WindLine(double Now, float MatchTime)
		{
			const ARobotAutumnWind* Wind = ARobotAutumnWind::Find(W.Get());
			if (!Wind || Now < LogAt) return;
			LogAt = Now + 0.2;
			UE_LOG(LogTemp, Display, TEXT("ALESINO_NET %s wind match_time=%.2f gust_clock=%.2f base=%.3f gust=%.3f"), Role(), MatchTime, Wind->GustClock, Wind->BaseNow, Wind->GustNow);
		}
		/** the cars and poles of this machine's village: none in the way of a pawn or a camera, all of them open to fire */
		static bool Contract(const ARobotArena* A, int32& Cars, int32& Poles)
		{
			bool bOk = true; Cars = Poles = 0;
			for (int32 i = 0; A && i < A->NumBreakables(); ++i)
			{
				const int32 K = A->BreakKind(i); if (K == 0) continue;
				const UStaticMeshComponent* C = A->BreakPiece(i); if (!C) continue;
				(K == 1 ? Cars : Poles)++;
				if (C->GetCollisionObjectType() != ECC_WorldDynamic || C->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Ignore || C->GetCollisionResponseToChannel(ECC_Camera) != ECR_Ignore
					|| C->GetCollisionEnabled() == ECollisionEnabled::QueryAndPhysics || C->GetCollisionEnabled() == ECollisionEnabled::PhysicsOnly) bOk = false;
				if (A->BreakStage(i) == 0 && (C->GetCollisionEnabled() != ECollisionEnabled::QueryOnly || C->GetCollisionResponseToChannel(ECC_Visibility) != ECR_Block)) bOk = false;
			}
			return bOk && Cars > 0 && Poles > 0;
		}
		/** cars and poles that are down, and whether each looks it (a crushed car, a pole on the ground) */
		static int32 Down(const ARobotArena* A, bool& bLooks)
		{
			int32 N = 0; bLooks = true;
			for (int32 i = 0; A && i < A->NumBreakables(); ++i)
			{
				const int32 K = A->BreakKind(i); if (K == 0) continue;
				const UStaticMeshComponent* C = A->BreakPiece(i); if (!C) continue;
				const int32 S = A->BreakStage(i);
				if (K == 1 ? S < 4 : S < 5) continue;
				++N;
				if (K == 1) { if (!C->GetStaticMesh() || !C->GetStaticMesh()->GetName().Contains(TEXT("Crushed"))) bLooks = false; }
				else if (C->GetUpVector().Z > 0.6f) bLooks = false;
			}
			return N;
		}
		/** the AI pilots stand still for this check: nothing but the checks themselves breaks anything */
		static void Still(ARobotDuelGameMode* G)
		{
			for (ARobotPawn* R : G->Robots)
				if (R) if (ARobotAIController* Ai = Cast<ARobotAIController>(R->GetController())) { Ai->SetActorTickEnabled(false); R->Input = FRobotInput(); }
		}
		ARobotPawn* GuestRobot() const
		{
			for (FConstPlayerControllerIterator It = W->GetPlayerControllerIterator(); It; ++It)
				if (APlayerController* PC = It->Get()) if (!PC->IsLocalController()) if (ARobotPawn* R = Cast<ARobotPawn>(PC->GetPawn())) return R;
			return nullptr;
		}
		void StartDrive(bool bCar, double Now)
		{
			ARobotArena* A = ARobotArena::Find(W.Get()); ARobotPawn* R = Guest.Get(); if (!A || !R) return;
			bCarRun = bCar; ObstAt = A->BreakLoc(bCar ? DriveCar : DrivePole); Dir = bCar ? CarDir : PoleDir;
			const FVector2D O2(ObstAt.X, ObstAt.Y);
			R->Place(O2 - Dir * 1200.f, FMath::Atan2(Dir.Y, Dir.X)); R->Vel = FVector::ZeroVector;
			T0 = Now; Free = 0.f; Slowest = 1e9f; Side = 0.f; bOver = false;
			UE_LOG(LogTemp, Display, TEXT("ALESINO_NET SERVER put the guest's robot on a line through %s #%d"), bCar ? TEXT("car") : TEXT("pole"), bCar ? DriveCar : DrivePole);
		}
		/** the host's copy of the guest's robot, moved by the guest's own inputs: true once the run is over */
		bool DriveStep(double Now)
		{
			ARobotArena* A = ARobotArena::Find(W.Get()); ARobotPawn* R = Guest.Get();
			if (!A || !R) { Check(false, TEXT("the guest's robot is there for the drive")); return true; }
			const FVector L = R->GetActorLocation(); const FVector2D Rel(L.X - ObstAt.X, L.Y - ObstAt.Y);
			const float Along = FVector2D::DotProduct(Rel, Dir), Across = Rel.X * -Dir.Y + Rel.Y * Dir.X, Speed = R->Vel.X * Dir.X + R->Vel.Y * Dir.Y;
			const float Reach = FMath::Max(Tool.Ext.X, Tool.Ext.Y);
			if (Along < -Reach - 200.f) Free = FMath::Max(Free, Speed);
			if (FMath::Abs(Along) < Reach + 100.f)
			{
				Slowest = FMath::Min(Slowest, Speed); Side = FMath::Max(Side, FMath::Abs(Across));
				if (FMath::Abs(Across) < FMath::Max(Tool.Ext.Y - 20.f, 60.f)) bOver = true;
			}
			const bool bThrough = Along > Reach + 300.f;
			if (!bThrough && Now - T0 < 16.0) return false;
			const int32 Stage = A->BreakStage(bCarRun ? DriveCar : DrivePole);
			const float Ratio = Free > 0.1f && Slowest < 1e8f ? Slowest / Free : 0.f;
			Check(bThrough && bOver && Ratio > 0.85f && Side < 150.f && (bCarRun ? Stage >= 4 : Stage >= 5),
				FString::Printf(TEXT("on the host the guest's robot went straight through the %s: through=%d over=%d, slowest %.1f of %.1f m/s, %.0f cm off its line, the %s is at stage %d"),
					bCarRun ? TEXT("car") : TEXT("pole"), bThrough, bOver, Slowest < 1e8f ? Slowest : 0.f, Free, Side, bCarRun ? TEXT("car") : TEXT("pole"), Stage));
			return true;
		}
		void StepServer(double Now)
		{
			auto* G = W->GetAuthGameMode<ARobotDuelGameMode>(); auto* GS = ARobotNetGameState::Get(W.Get());
			if (!G || !GS) return;
			ARobotArena* A = ARobotArena::Find(W.Get());
			if (G->State == ERobotMatchState::Fight) WindLine(Now, G->MatchTime);
			switch (Phase)
			{
			case 0: if (Guests() < 1) return; G->EnterMenu(); G->SetMode(ERobotMatchMode::Team3v3); G->SetMapChoice(3); Phase = 1; At = Now + 3.0; return;
			case 1: if (Now < At) return; G->StartMatch(); Phase = 2; return;
			case 2:
			{
				if (G->State != ERobotMatchState::Fight || !A || !ARobotAutumnWind::Find(W.Get())) return;
				Still(G);
				int32 Cars = 0, Poles = 0; const bool bOk = Contract(A, Cars, Poles);
				Check(bOk, FString::Printf(TEXT("the host's village has %d cars and %d poles, none of them in the way of a pawn or a camera"), Cars, Poles));
				Phase = 3; At = Now + 4.0; return;
			}
			case 3:
			{
				if (Now < At || !A) return;
				for (int32 i = A->NumBreakables() - 1; i >= 0; --i)
				{
					if (A->BreakKind(i) == 1 && FireCar == INDEX_NONE) FireCar = i;
					if (A->BreakKind(i) == 2 && FirePole == INDEX_NONE) FirePole = i;
				}
				for (int32 I : { FireCar, FirePole })
					if (UStaticMeshComponent* C = A->BreakPiece(I)) for (int32 k = 0; k < 4; ++k) A->HitStructure(C, 120.f, A->BreakLoc(I) + FVector(0.f, 0.f, 80.f), FVector(0.f, 1.f, 0.f));
				Check(A->BreakStage(FireCar) >= 4 && A->BreakStage(FirePole) >= 5, FString::Printf(TEXT("fire on the host took car #%d to stage %d and pole #%d to stage %d"), FireCar, A->BreakStage(FireCar), FirePole, A->BreakStage(FirePole)));
				Phase = 4; At = Now + 2.5; return;
			}
			case 4:
			{
				if (Now < At || !A) return;
				Check(GS->BreakStages.IsValidIndex(FireCar) && GS->BreakStages.IsValidIndex(FirePole) && GS->BreakStages[FireCar] == A->BreakStage(FireCar) && GS->BreakStages[FirePole] == A->BreakStage(FirePole),
					TEXT("both broken stages are in the replicated state"));
				Guest = GuestRobot();
				Tool.W = W; Tool.Scan();
				if (Guest.IsValid() && Guest->Body) Tool.Ext = Guest->Body->GetScaledBoxExtent();
				const bool bLines = Guest.IsValid() && Tool.Pick(1, DriveCar, CarDir, FireCar) && Tool.Pick(2, DrivePole, PoleDir, FirePole);
				Check(bLines, TEXT("the guest has a robot in the match, and a car and a pole have a free straight line through them"));
				if (!bLines) { UE_LOG(LogTemp, Display, TEXT("ALESINO_NET SERVER_READY_FOR_LATE")); Phase = 8; At = Now + 150.0; return; }
				StartDrive(true, Now); Phase = 5; return;
			}
			case 5: if (!DriveStep(Now)) return; Phase = 6; At = Now + 2.0; return;
			case 6: if (Now < At) return; StartDrive(false, Now); Phase = 7; return;
			case 7: if (!DriveStep(Now)) return; UE_LOG(LogTemp, Display, TEXT("ALESINO_NET SERVER_READY_FOR_LATE")); Phase = 8; At = Now + 150.0; return;
			case 8:
				if (Guests() < 2 && Now < At) return;
				Check(Guests() >= 2, TEXT("a second process joined after the destruction"));
				Phase = 9; At = Now + 50.0; return;
			case 9: if (Now < At) return; G->EnterMenu(); Phase = 10; At = Now + 4.0; return;
			case 10: if (Now < At) return; G->StartMatch(); Phase = 11; return;
			case 11:
			{
				if (G->State != ERobotMatchState::Fight || !A) return;
				Still(G);
				bool bLooks = true; const int32 N = Down(A, bLooks);
				Check(N == 0, FString::Printf(TEXT("a new match on the host: every car and pole stands again (%d down)"), N));
				Phase = 12; At = Now + 12.0; return;
			}
			default: if (Now >= At) End(); return;
			}
		}
		/** the guest's own robot, predicted on its own machine: the throttle is held whenever the host has put it on a line */
		void ClientDrive(ARobotPawn* P, APlayerController* PC, double Now, float Dt)
		{
			const FVector L = P->GetActorLocation();
			if (bPrev && !bHold && FVector::Dist2D(L, Prev) > 500.f)
			{
				bHold = true; From = L; ++Drives; CFree = 0.f; CSlow = 1e9f; Snaps = 0; SnapsElse = 0; HoldAt = Now;
				PC->SetActorTickEnabled(false); // nobody at the keys: the throttle is held below
				UE_LOG(LogTemp, Display, TEXT("ALESINO_NET CLIENT its robot was put on a line (%d): driving"), Drives);
			}
			else if (bHold)
			{
				P->Input = FRobotInput(); P->Input.Throttle = 1.f;
				const float D = FVector::Dist2D(L, From), Reach = P->Body ? FMath::Max(P->Body->GetScaledBoxExtent().X, P->Body->GetScaledBoxExtent().Y) : 200.f, Speed = P->Vel.Size2D();
				if (D > 150.f && D < 1200.f - Reach - 200.f) CFree = FMath::Max(CFree, Speed);
				if (FMath::Abs(D - 1200.f) < Reach + 100.f) CSlow = FMath::Min(CSlow, Speed);
				// A correction from the host shows as a jump the robot's own speed does not explain. One at the obstacle
				// would mean the two machines disagree about it; one in the first metres is the host's placing of the
				// robot arriving while it was still walking somewhere else.
				if (D > 150.f && FVector::Dist2D(L, Prev) > Speed * 100.f * Dt + 80.f)
				{
					if (FMath::Abs(D - 1200.f) < Reach + 300.f) ++Snaps; else ++SnapsElse;
					const FVector Step = L - Prev, Fwd = P->GetActorForwardVector();
					UE_LOG(LogTemp, Display, TEXT("ALESINO_NET CLIENT correction %.1f m along the run: moved %.0f cm in a %.0f ms frame at %.1f m/s (%.0f cm forward, %.0f cm sideways); ack=%u saved_dt_cap=0.05"),
						D * 0.01f, FVector::Dist2D(L, Prev), Dt * 1000.f, Speed, FVector::DotProduct(Step, Fwd), FVector::DotProduct(Step, FVector(-Fwd.Y, Fwd.X, 0.f)), P->NetMove.Ack);
				}
				if (D > 2000.f || Now - HoldAt > 14.0)
				{
					bHold = false; P->Input = FRobotInput(); PC->SetActorTickEnabled(true);
					const float Ratio = CFree > 0.1f && CSlow < 1e8f ? CSlow / CFree : 0.f;
					Check(D > 2000.f && Ratio > 0.85f && Snaps == 0, FString::Printf(TEXT("on its own screen the guest's robot drove %.0f m straight through the %s: slowest %.1f of %.1f m/s, %d corrections from the host at the %s (%d elsewhere on the run)"),
						D * 0.01f, Drives == 1 ? TEXT("car") : TEXT("pole"), CSlow < 1e8f ? CSlow : 0.f, CFree, Snaps, Drives == 1 ? TEXT("car") : TEXT("pole"), SnapsElse));
				}
			}
			Prev = L; bPrev = true;
		}
		void StepClient(double Now, float Dt)
		{
			auto* GS = ARobotNetGameState::Get(W.Get()); auto* PC = Cast<ARobotPlayerController>(W->GetFirstPlayerController());
			if (!GS || !PC) return;
			// the match clock starting over = the host began a new match
			if (bFirst && !bNext && GS->MatchTime + 5.f < LastTime) { bNext = true; UE_LOG(LogTemp, Display, TEXT("ALESINO_NET %s the host began a new match"), Role()); }
			LastTime = GS->MatchTime;
			if (!GS->bSceneReady || !GS->Presentation()) return;
			if (GS->MatchState == ERobotMatchState::Menu)
			{
				if (!Late && GS->SlotOf(PC->PlayerState) != 4 && Now >= At) { PC->ServerTakeSlot(4); At = Now + 0.4; }
				return;
			}
			if (PC->NetPerk.bOpen && PC->NetPerk.Picked < 0) PC->ServerPickPerk(0);
			ARobotArena* A = ARobotArena::Find(W.Get()); const ARobotAutumnWind* Wind = ARobotAutumnWind::Find(W.Get());
			if (!A || !Wind || GS->MapChoice != 3 || GS->MatchState != ERobotMatchState::Fight) return;
			WindLine(Now, GS->MatchTime);
			if (bNext)
			{
				if (NextAt == 0) NextAt = Now + 4.0;
				if (Now < NextAt) return;
				bool bLooks = true; const int32 N = Down(A, bLooks);
				Check(N == 0, FString::Printf(TEXT("a new match on this guest: every car and pole stands again (%d down)"), N));
				End(); return;
			}
			if (!bFirst)
			{
				bFirst = true; FightAt = Now;
				Check(W->GetAuthGameMode() == nullptr, TEXT("this process is a client: its village only follows the host"));
				int32 Cars = 0, Poles = 0; const bool bOk = Contract(A, Cars, Poles);
				Check(bOk, FString::Printf(TEXT("this guest's village has %d cars and %d poles, none of them in the way of a pawn or a camera"), Cars, Poles));
				UE_LOG(LogTemp, Display, TEXT("ALESINO_NET %s joined at match time %.1f"), Role(), GS->MatchTime);
				return;
			}
			if (!bWind && Now > FightAt + 8.0)
			{
				bWind = true;
				Check(FMath::Abs(Wind->GustClock - GS->MatchTime) < 0.6f, FString::Printf(TEXT("this guest's gust clock runs on the host's match time (%.2f against %.2f)"), Wind->GustClock, GS->MatchTime));
			}
			if (!bBroken)
			{
				const int32 Want = Late ? 4 : 2;
				int32 Srv = 0;
				for (int32 i = 0; i < GS->BreakStages.Num(); ++i) { const int32 K = A->BreakKind(i); if (K == 1 ? GS->BreakStages[i] >= 4 : K == 2 ? GS->BreakStages[i] >= 5 : false) ++Srv; }
				if (Srv >= Want && BrokenAt == 0) BrokenAt = Now + 5.0;
				if (BrokenAt > 0 && Now >= BrokenAt)
				{
					bool bLooks = true; const int32 N = Down(A, bLooks);
					bool bSame = true;
					for (int32 i = 0; i < A->NumBreakables(); ++i) if (A->BreakKind(i) != 0 && GS->BreakStages.IsValidIndex(i) && A->BreakStage(i) != GS->BreakStages[i]) bSame = false;
					if (!(N >= Want && bSame && bLooks) && Now < BrokenAt + 4.0) return; // a stage may be on its way: look again
					bBroken = true;
					Check(N >= Want && bSame && bLooks, FString::Printf(TEXT("%s: %d cars and poles are down here as on the host (same stages=%d, the cars crushed and the poles on the ground=%d)"),
						Late ? TEXT("joined after the destruction") : TEXT("saw the destruction happen"), N, bSame, bLooks));
				}
			}
			if (!Late) if (ARobotPawn* P = Cast<ARobotPawn>(PC->GetPawn())) if (P->bNetBuilt) ClientDrive(P, PC, Now, Dt);
		}
		void Step(float Dt)
		{
			if (!W.IsValid()) return;
			const double Now = W->GetRealTimeSeconds();
			if (Now - Started > 480.) { Check(false, TEXT("the three-process check completes within 480 seconds")); End(); return; }
			if (Server) StepServer(Now); else StepClient(Now, Dt);
		}
	};
	TSharedPtr<FAlesinoNet> RunningAlesinoNet;
	void AlesinoNet(const TArray<FString>& A, UWorld* W)
	{
		if (!W || A.IsEmpty()) return;
		RunningAlesinoNet = MakeShared<FAlesinoNet>(); auto T = RunningAlesinoNet;
		T->W = W; T->Server = A[0] == TEXT("server"); T->Late = A.Contains(TEXT("late")); T->Started = W->GetRealTimeSeconds();
		UE_LOG(LogTemp, Display, TEXT("ALESINO_NET_STARTED role=%s"), T->Role());
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float Dt)
		{
			// a guest's world changes when it travels to the host
			if (!T->Server && GEngine) for (const FWorldContext& Context : GEngine->GetWorldContexts())
				if (UWorld* NetWorld = Context.World(); NetWorld && NetWorld->GetNetMode() == NM_Client && NetWorld->GetGameState<ARobotNetGameState>())
					if (T->W != NetWorld) { T->W = NetWorld; T->Started = NetWorld->GetRealTimeSeconds(); }
			T->Step(Dt); return !T->Finished;
		}));
	}
	FAutoConsoleCommandWithWorldAndArgs AlesinoNetCmd(TEXT("rd.AlesinoNet"), TEXT("Village (Alesino): cars, poles and the wind across three processes. server | client [late]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AlesinoNet));
}
#endif
