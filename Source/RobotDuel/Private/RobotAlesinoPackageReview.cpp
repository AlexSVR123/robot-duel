// Opt-in check of the packaged game on the Village map (Alesino), Shipping included, where the rd.* review commands
// and -ExecCmds do not exist. Ordinary launches skip it:
//
//   RobotDuel.exe -RDAlesinoReview -RenderOffscreen -windowed -ResX=1280 -ResY=720
//
// It starts a full-AI 5v5 Sector Control battle on the Village and writes Saved/PackageCheck/alesino.txt and three
// pictures beside it: the cooked art, the leaf system, the wind and the sounds are there; every car and pole keeps
// the contract (pawns and the camera pass, shots meet them, none in Blocks); a car is crushed and a pole felled by
// fire after a full garbage collection and a new match's reset stands them up again; frame times with ten robots
// fighting in the steady breeze and in a held gust. Nothing is changed in the player's settings.
#include "RobotArena.h"
#include "RobotAutumnArt.h"
#include "RobotAutumnWind.h"
#include "RobotDiagnostics.h"
#include "RobotDuelGameMode.h"
#include "RobotPawn.h"
#include "RobotVideoSettings.h"
#include "RobotVillageLayout.h"
#include "RobotVillageScenery.h"
#include "RobotWar.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "DynamicRHI.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/DelayedAutoRegister.h"
#include "Misc/FileHelper.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "NiagaraSystem.h"
#include "UnrealClient.h"

namespace
{
	struct FAlesinoPack
	{
		TWeakObjectPtr<UWorld> W; int32 Phase = 0, Pass = 0, Fail = 0, LeavesMax = 0, Shot = 0; double At = 0, Born = FPlatformTime::Seconds();
		TArray<float> Frames; FString Out, Dir; float CalmMedian = 0.f;
		ARobotDuelGameMode* G() const { return W->GetAuthGameMode<ARobotDuelGameMode>(); }
		void Line(const FString& S) { Out += S + TEXT("\n"); FFileHelper::SaveStringToFile(Out, *(Dir / TEXT("alesino.txt")), FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM); }
		void Check(bool bOk, const FString& S)
		{
			bOk ? ++Pass : ++Fail;
			Line(FString(bOk ? TEXT("PASS  ") : TEXT("FAIL  ")) + S);
			FRobotDiagnostics::Event(W.Get(), bOk ? TEXT("alesino_pack_pass") : TEXT("alesino_pack_fail"), S);
		}
		void Camera(const FVector& E, const FVector& L, float Fov)
		{
			G()->SetWatchCam(ERobotWatchCam::Free);
			if (ACameraActor* C = G()->FreeInspectionCamera())
			{
				C->SetActorLocationAndRotation(E, (L - E).Rotation());
				C->GetCameraComponent()->SetFieldOfView(Fov);
				if (APlayerController* PC = W->GetFirstPlayerController()) PC->SetViewTarget(C);
			}
		}
		static FVector At3(float X, float Z, float Up) { FVector P(Z * 100.f, X * 100.f, 0.f); P.Z = FRobotGround::Z(P) + Up * 100.f; return P; }
		float Bench(const TCHAR* Label)
		{
			if (Frames.IsEmpty()) return 0.f;
			Frames.Sort();
			const float Median = Frames[Frames.Num() / 2], P95 = Frames[FMath::Min(Frames.Num() - 1, FMath::FloorToInt(Frames.Num() * 0.95f))];
			int32 Alive = 0; for (ARobotPawn* R : G()->Robots) if (R && !R->IsOut()) ++Alive;
			Line(FString::Printf(TEXT("BENCH %-22s frames=%d frame_ms_median=%.2f frame_ms_p95=%.2f fps_median=%.1f robots=%d alive=%d leaves_in_the_air_max=%d"), Label, Frames.Num(), Median, P95, 1000.f / FMath::Max(0.01f, Median), G()->Robots.Num(), Alive, LeavesMax));
			Frames.Reset(); LeavesMax = 0;
			return Median;
		}
		bool Step()
		{
			if (!W.IsValid() || !G()) return false;
			ARobotDuelGameMode* M = G();
			ARobotArena* A = ARobotArena::Find(W.Get());
			ARobotAutumnWind* Wn = ARobotAutumnWind::Find(W.Get());
			const double Now = FPlatformTime::Seconds();
			if (Wn) LeavesMax = FMath::Max(LeavesMax, Wn->LeavesAlive());
			switch (Phase)
			{
			case 0:
			{
				if (Now - Born < 1.5) return true;
				Dir = FPaths::ProjectSavedDir() / TEXT("PackageCheck");
				IFileManager::Get().MakeDirectory(*Dir, true);
				FIntPoint Size(0, 0); if (GEngine && GEngine->GameViewport && GEngine->GameViewport->Viewport) Size = GEngine->GameViewport->Viewport->GetSizeXY();
				const FRobotVideo& V = FRobotVideo::Get();
#if UE_BUILD_SHIPPING
				const TCHAR* Config = TEXT("Shipping");
#elif WITH_EDITOR
				const TCHAR* Config = TEXT("Editor");
#else
				const TCHAR* Config = TEXT("Development");
#endif
				Line(FString::Printf(TEXT("ALESINO PACKAGE CHECK  build=%s rhi=%s viewport=%dx%d quality=%d render_scale=%.2f seconds_since_start=%.1f"), Config, GDynamicRHI ? GDynamicRHI->GetName() : TEXT("none"), Size.X, Size.Y, V.Quality, V.RenderScale, Now - GStartTime));
				M->bUseCustomLoadouts = false;
				M->EnterMenu(); M->SetMode(ERobotMatchMode::Team5v5Watch); M->BattleRule = ERobotBattleRule::SectorControl; M->SetMapChoice(3);
				M->StartMatch(); M->FinishPerks(); M->Countdown = 0.f; M->Tick(.016f);
				if (APlayerController* PC = W->GetFirstPlayerController()) if (PC->GetHUD()) PC->GetHUD()->bShowHUD = false;
				Line(FString::Printf(TEXT("map started: %s, %.1f s after the process began"), *M->MapName(3), FPlatformTime::Seconds() - GStartTime));
				At = FPlatformTime::Seconds(); Phase = 1; return true;
			}
			case 1:
			{
				if (Now - At < 6.) return true;
				Check(M->Robots.Num() == 10 && M->War && M->War->PointZones.Num() == 5, FString::Printf(TEXT("a 5v5 battle runs: %d robots, %d capture points"), M->Robots.Num(), M->War ? M->War->PointZones.Num() : 0));
				Check(FRobotAutumnArt::HasArt() && FRobotAutumnArt::Collection() && FRobotAutumnArt::Mat(TEXT("M_AL_Terrain")) && FRobotAutumnArt::Mat(TEXT("M_AL_Foliage")) && FRobotAutumnArt::Mesh(TEXT("ChurchRoof")) && FRobotAutumnArt::Mesh(TEXT("U_GreenhouseBay")),
					TEXT("the cooked Alesino art is there: kit, church, terrain and foliage materials, the wind's parameter collection"));
				Check(LoadObject<UNiagaraSystem>(nullptr, TEXT("/Game/Alesino/FX/NS_AL_Leaves.NS_AL_Leaves")) != nullptr, TEXT("the cooked leaf system loads"));
				int32 Sounds = 0;
				for (const TCHAR* N : { TEXT("al_wind"), TEXT("al_gust"), TEXT("al_rustle"), TEXT("al_litter"), TEXT("al_creak"), TEXT("car_crush"), TEXT("glass_break"), TEXT("pole_fall") })
					if (IFileManager::Get().FileExists(*(FPaths::ProjectContentDir() / TEXT("Audio") / (FString(N) + TEXT(".wav"))))) ++Sounds;
				Check(Sounds == 8, FString::Printf(TEXT("the wind's, the car's and the pole's sounds are staged (%d of 8)"), Sounds));
				Check(Wn != nullptr && ARobotVillageScenery::Get() != nullptr, TEXT("the terrain and the wind exist"));
				// every car and pole: nothing a pawn or the camera meets, everything a shot does
				int32 Cars = 0, Poles = 0, Bad = 0;
				for (int32 i = 0; A && i < A->NumBreakables(); ++i)
				{
					const int32 K = A->BreakKind(i); if (K == 0) continue;
					const UStaticMeshComponent* C = A->BreakPiece(i); if (!C) continue;
					(K == 1 ? Cars : Poles)++;
					const FVector L = A->BreakLoc(i); const FVector2D L2(L.X, L.Y);
					bool bOk = C->GetCollisionObjectType() == ECC_WorldDynamic && C->GetCollisionEnabled() == ECollisionEnabled::QueryOnly && C->GetCollisionResponseToChannel(ECC_Pawn) == ECR_Ignore
						&& C->GetCollisionResponseToChannel(ECC_Camera) == ECR_Ignore && C->GetCollisionResponseToChannel(ECC_PhysicsBody) == ECR_Ignore && C->GetCollisionResponseToChannel(ECC_Visibility) == ECR_Block;
					for (const FArenaBlock& B : A->Blocks) if (FVector2D::Distance(B.C, L2) < 60.f) bOk = false;
					for (const FArenaBlock& B : A->Footprints) if (FVector2D::Distance(B.C, L2) < 60.f) bOk = false;
					if (!bOk) ++Bad;
				}
				Check(Cars > 0 && Poles > 0 && Bad == 0, FString::Printf(TEXT("%d cars and %d poles keep the contract: pawns, the camera and rubble pass, shots meet them, none is in Blocks or Footprints (%d wrong)"), Cars, Poles, Bad));
				if (Wn) Wn->Forced = 0;
				Camera(At3(70.f, 100.f, 75.f), At3(0.f, -5.f, 0.f), 62.f);
				At = Now; Phase = 2; return true;
			}
			case 2:
				// ten robots fighting, a fixed wide camera, the steady breeze
				if (Now - At > 3.) Frames.Add(float(FApp::GetDeltaTime()) * 1000.f);
				if (Now - At < 15.) return true;
				CalmMedian = Bench(TEXT("steady_breeze_wide"));
				if (Wn) Wn->Forced = 1;
				At = Now; Phase = 3; return true;
			case 3:
			{
				if (Now - At > 3.) Frames.Add(float(FApp::GetDeltaTime()) * 1000.f);
				if (Now - At < 15.) return true;
				const int32 Leaves = LeavesMax;
				const float Gust = Bench(TEXT("held_gust_wide"));
				Check(Leaves > 0, FString::Printf(TEXT("a gust puts leaves in the air (%d at most)"), Leaves));
				Check(CalmMedian > 0.f && Gust <= CalmMedian * 1.10f + 0.5f, FString::Printf(TEXT("the gust costs no more than a tenth of a frame: median %.2f ms against %.2f ms in the steady breeze (%+.1f%%)"), Gust, CalmMedian, CalmMedian > 0.f ? (Gust / CalmMedian - 1.f) * 100.f : 0.f));
				if (Wn) Wn->Forced = -1;
				// everything the map swaps in later must survive a full collection
				if (GEngine) GEngine->ForceGarbageCollection(true);
				At = Now; Phase = 4; return true;
			}
			case 4:
			{
				if (Now - At < 2.) return true;
				int32 Car = INDEX_NONE, Pole = INDEX_NONE;
				for (int32 i = 0; A && i < A->NumBreakables(); ++i)
				{
					if (A->BreakStage(i) != 0) continue;
					if (A->BreakKind(i) == 1 && Car == INDEX_NONE) Car = i;
					if (A->BreakKind(i) == 2 && Pole == INDEX_NONE) Pole = i;
				}
				UStaticMeshComponent* Cc = A ? A->BreakPiece(Car) : nullptr; UStaticMeshComponent* Pc = A ? A->BreakPiece(Pole) : nullptr;
				if (!Cc || !Pc) { Check(false, TEXT("a whole car and a standing pole are left to try")); At = Now; Phase = 5; return true; }
				const FString CarMesh = Cc->GetStaticMesh() ? Cc->GetStaticMesh()->GetName() : FString();
				const FQuat PoleRot = Pc->GetComponentQuat();
				for (int32 k = 0; k < 4; ++k) { A->HitStructure(Cc, 120.f, A->BreakLoc(Car) + FVector(0.f, 0.f, 80.f), FVector(0.f, 1.f, 0.f)); A->HitStructure(Pc, 120.f, A->BreakLoc(Pole) + FVector(0.f, 0.f, 80.f), FVector(0.f, 1.f, 0.f)); }
				A->Tick(3.f); // the crumple and the fall play out
				const FString Crushed = Cc->GetStaticMesh() ? Cc->GetStaticMesh()->GetName() : FString();
				Check(A->BreakStage(Car) >= 4 && Crushed.Contains(TEXT("Crushed")), FString::Printf(TEXT("after a garbage collection fire still crushes a car: stage %d, %s -> %s"), A->BreakStage(Car), *CarMesh, *Crushed));
				Check(A->BreakStage(Pole) >= 5 && Pc->GetUpVector().Z < 0.6f, FString::Printf(TEXT("fire fells a pole: stage %d, it lies on the ground"), A->BreakStage(Pole)));
				A->ResetProps();
				Check(A->BreakStage(Car) == 0 && A->BreakStage(Pole) == 0 && Cc->GetStaticMesh() && Cc->GetStaticMesh()->GetName() == CarMesh && Pc->GetComponentQuat().Equals(PoleRot, 1e-3f), TEXT("a new match's reset stands both up again as they were"));
				At = Now; Phase = 5; return true;
			}
			case 5:
			{
				// three pictures of what the packaged game draws
				if (Now - At < 1.2) return true;
				if (Shot >= 3) { At = Now; Phase = 6; return true; }
				if (Shot == 0) Camera(At3(70.f, 100.f, 75.f), At3(0.f, -5.f, 0.f), 62.f);
				else if (Shot == 1) Camera(At3(-37.5f, 7.5f, 1.8f), At3(-26.5f, -13.5f, 7.5f), 58.f);
				else Camera(At3(-72.f, 1.2f, 2.3f), At3(10.f, 0.f, 2.6f), 62.f);
				At = Now; Phase = 50; return true;
			}
			case 50:
				if (Now - At < 1.0) return true; // the camera's first frames settle
				{
					static const TCHAR* Names[3] = { TEXT("alesino-overview"), TEXT("alesino-church"), TEXT("alesino-street") };
					FScreenshotRequest::RequestScreenshot(Dir / (FString(Names[Shot]) + TEXT(".png")), false, false);
				}
				++Shot; At = Now; Phase = 5; return true;
			default:
				if (Now - At < 1.5) return true;
				Line(FString::Printf(TEXT("COMPLETE passed=%d failed=%d"), Pass, Fail));
				FRobotDiagnostics::Event(W.Get(), TEXT("alesino_pack_complete"), FString::Printf(TEXT("passed=%d failed=%d"), Pass, Fail));
				FPlatformMisc::RequestExit(false);
				return false;
			}
		}
	};
	bool AlesinoPackTick(float)
	{
		static TSharedPtr<FAlesinoPack> Run;
		if (!Run)
		{
			if (GEngine) for (const FWorldContext& C : GEngine->GetWorldContexts())
				if (UWorld* W = C.World()) if (W->IsGameWorld() && W->HasBegunPlay() && W->GetAuthGameMode<ARobotDuelGameMode>() && W->GetFirstPlayerController()) { Run = MakeShared<FAlesinoPack>(); Run->W = W; break; }
			return true;
		}
		return Run->Step();
	}
	FDelayedAutoRegisterHelper GAlesinoPackageReview(EDelayedRegisterRunPhase::EndOfEngineInit, []
	{
		if (FParse::Param(FCommandLine::Get(), TEXT("RDAlesinoReview"))) FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateStatic(&AlesinoPackTick));
	});
}
