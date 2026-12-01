// Village (Alesino):
//   rd.AlesinoBattle [3v3] [seconds N] [quit]   a full-AI Sector Control battle watched by numbers: where every robot
//                                               is every 10 s, captures, kills, robots that stop making way, and
//                                               what the fight does to the cars, the poles and the houses
//                                               (Saved/AlesinoReview/battle-5v5.txt or battle-3v3.txt)
//   rd.AlesinoFilm [quit]                       a frame sequence with the game's own sound, to Saved/AlesinoReview/film:
//                                               down the street in the steady breeze; a gust arrives while the camera
//                                               zooms in on a tree that stands in the open; the leaves it lifts run
//                                               over the ground and settle; a robot drives straight through the van
//                                               and the pole beside it. Run the game with
//                                               -deterministicaudio -usefixedtimestep -fps=30 (without -nosound and
//                                               without -benchmark, which switches the sound off): every frame is
//                                               then a thirtieth of a second of the game and of its sound.
//                                               Tools/Alesino/make_film.py joins the frames and film.wav.
#if !UE_BUILD_SHIPPING
#include "RobotArena.h"
#include "RobotAutumnArt.h"
#include "RobotAutumnWind.h"
#include "RobotCombat.h"
#include "RobotDuelData.h"
#include "RobotDuelGameMode.h"
#include "RobotModules.h"
#include "RobotPawn.h"
#include "RobotPlayerController.h"
#include "RobotSound.h"
#include "RobotVillageLayout.h"
#include "RobotVillageScenery.h"
#include "RobotWar.h"
#include "AudioDevice.h"
#include "AudioDeviceHandle.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Misc/App.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UnrealClient.h"
#if WITH_EDITOR
#include "ShaderCompiler.h"
#endif

namespace
{
	/** map metres (x up the street to the north-west, z across it toward the red base) lifted Up metres above the ground there */
	FVector FilmG(float X, float Z, float Up) { FVector P(Z * 100.f, X * 100.f, 0.f); P.Z = FRobotGround::Z(P) + Up * 100.f; return P; }
	FVector FilmG(const FVector2D& P, float Up) { return FilmG(P.X, P.Y, Up); }
	FString FilmDir() { const FString D = FPaths::ProjectSavedDir() / TEXT("AlesinoReview"); IFileManager::Get().MakeDirectory(*D, true); return D; }
	float Ease(float K) { K = FMath::Clamp(K, 0.f, 1.f); return K * K * (3.f - 2.f * K); }

	bool SaveWav(const FString& Path, TArrayView<const float> Data, int32 Ch, int32 Rate)
	{
		TArray<uint8> B; const int32 N = Data.Num();
		auto U32 = [&B](uint32 V) { B.Append(reinterpret_cast<const uint8*>(&V), 4); };
		auto U16 = [&B](uint16 V) { B.Append(reinterpret_cast<const uint8*>(&V), 2); };
		B.Append(reinterpret_cast<const uint8*>("RIFF"), 4); U32(36 + N * 2);
		B.Append(reinterpret_cast<const uint8*>("WAVEfmt "), 8); U32(16); U16(1); U16(uint16(Ch)); U32(Rate); U32(Rate * Ch * 2); U16(uint16(Ch * 2)); U16(16);
		B.Append(reinterpret_cast<const uint8*>("data"), 4); U32(N * 2);
		const int32 At = B.Num(); B.AddUninitialized(N * 2);
		int16* O = reinterpret_cast<int16*>(B.GetData() + At);
		for (int32 i = 0; i < N; ++i) O[i] = int16(FMath::Clamp(Data[i], -1.f, 1.f) * 32767.f);
		return FFileHelper::SaveArrayToFile(B, *Path);
	}

	// ------------------------------------------------------------------ the film
	struct FAlesinoFilm
	{
		TWeakObjectPtr<UWorld> W; bool Quit = false, bSound = false, bHero = false; int32 Phase = 0, FrameN = 0, Warm = 0, Waited = 0, GustN = 0; FString Dir;
		ARobotAutumnWind::FGust G0; float M0 = 0.f; // the match time at the film's first frame
		float TA = 9.f, TB0 = 9.f, TB = 0.f, TC = 0.f, TD = 0.f, TEnd = 0.f, ArriveB = 0.f, ArriveC = 0.f;
		FVector TreeB = FVector::ZeroVector, EyeB = FVector::ZeroVector;
		TWeakObjectPtr<ARobotPawn> Hero; FVector2D Car = FVector2D(0.09f, -2.71f), Litter = FVector2D(-20.f, -8.f), EyeC = FVector2D(-16.f, -8.f), EyeD = FVector2D(-7.f, 7.5f);
		FVector LookD = FVector::ZeroVector; double Started = 0;

		ARobotDuelGameMode* G() const { return W->GetAuthGameMode<ARobotDuelGameMode>(); }
		void Camera(const FVector& E, const FVector& L, float Fov)
		{
			G()->SetWatchCam(ERobotWatchCam::Free);
			if (ACameraActor* C = G()->FreeInspectionCamera())
			{
				C->SetActorLocationAndRotation(E, (L - E).Rotation());
				UCameraComponent* Cc = C->GetCameraComponent();
				Cc->SetFieldOfView(Fov);
				Cc->PostProcessSettings.bOverride_MotionBlurAmount = true; Cc->PostProcessSettings.MotionBlurAmount = 0.f;
				W->GetFirstPlayerController()->SetViewTarget(C);
			}
		}
		ARobotPawn* Player() const { APlayerController* PC = W->GetFirstPlayerController(); return PC ? Cast<ARobotPawn>(PC->GetPawn()) : nullptr; }
		void Start()
		{
			FMath::RandInit(4807); FMath::SRandInit(4807);
			ARobotDuelGameMode* Gm = G();
			Gm->EnterMenu(); Gm->SetMapChoice(3); Gm->SetMode(ERobotMatchMode::VsAI); Gm->bUseCustomLoadouts = false;
			Gm->StartMatch(); Gm->Countdown = 0; Gm->Tick(.016f);
			if (APlayerController* PC = W->GetFirstPlayerController()) { if (PC->GetHUD()) PC->GetHUD()->bShowHUD = false; PC->SetActorTickEnabled(false); }
			Hero = Player();
			if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(W.Get())) C->bFighting = false;
			// nobody on the map until the last shot
			for (ARobotPawn* R : Gm->Robots)
			{
				if (!R) continue;
				R->bSafe = true; R->SetActorTickEnabled(false); R->SetActorHiddenInGame(true);
				if (AController* Ct = R->GetController()) Ct->SetActorTickEnabled(false);
				if (URobotModuleComponent* M = URobotModuleComponent::Of(R)) { M->SetComponentTickEnabled(false); for (ARobotDrone* D : M->Drones) if (IsValid(D)) D->Destroy(); M->Drones.Reset(); }
				R->Place(FVector2D(R == Hero.Get() ? 9000.f : -9000.f, 0.f), 0.f);
			}
		}
		bool Sees(const FVector& From, const FVector& To) const
		{
			FHitResult H; FCollisionQueryParams Q;
			return !W->LineTraceSingleByChannel(H, From, To, ECC_Visibility, Q) || (H.GetComponent() && H.GetComponent()->ComponentHasTag(TEXT("Prop")));
		}
		/** where the shots stand, from the map as it is built */
		void Plan()
		{
			using namespace RobotAlesino;
			const ARobotVillageScenery* S = ARobotVillageScenery::Get();
			const FVector2D Wn = WindDir(), Cross(-Wn.Y, Wn.X);
			// When a gust's front reaches a map point, counted from when it crosses the middle of the map (12 m/s).
			auto Arrive = [&Wn](const FVector2D& P) { return FVector2D::DotProduct(P, Wn) / 12.f; };
			// ---- the crown for the zoom: a tree that still carries its leaves and stands in the open wind (in the
			// lee of the church or a house the leaves hardly stir: that is the wind's own rule, not a film's subject)
			TArray<ARobotVillageScenery::FLeafSource> Src;
			if (S) S->LeafSources(FVector::ZeroVector, 8800.f, Src);
			// how near the nearest trunk stands to a map point (a trunk in front of the lens is all a shot would show)
			auto TrunkDist = [&Src](const FVector2D& P, const ARobotVillageScenery::FLeafSource* Not = nullptr)
			{
				float Best = 1e9f;
				for (const ARobotVillageScenery::FLeafSource& O : Src) if (&O != Not) Best = FMath::Min(Best, float(FVector2D::Distance(FVector2D(O.Centre.Y * 0.01f, O.Centre.X * 0.01f), P)));
				return Best;
			};
			// anything solid within HalfM of a camera's place at Up metres (a trunk, bare trees too, a fence, a wall)
			auto Crowded = [this](const FVector2D& E, float HalfM, float Up)
			{
				return W->OverlapBlockingTestByChannel(FilmG(E, Up), FQuat::Identity, ECC_Visibility, FCollisionShape::MakeBox(FVector(HalfM * 100.f, HalfM * 100.f, 45.f)));
			};
			float BestTree = -1.f;
			int32 Trees = 0, Placed = 0;
			for (const ARobotVillageScenery::FLeafSource& T : Src)
			{
				const FVector2D P(T.Centre.Y * 0.01f, T.Centre.X * 0.01f);
				const float Open = 1.f - Shelter(P), High = (T.Centre.Z - T.GroundZ) * 0.01f;
				if (Open < 0.85f || T.Leaves < 0.4f || T.Radius < 250.f || High < 3.5f || Arrive(P) < -2.2f) continue;
				++Trees;
				int32 Near = 0;
				for (const ARobotVillageScenery::FLeafSource& O : Src) if (&O != &T && FVector::DistSquared2D(O.Centre, T.Centre) < FMath::Square(1400.f) && O.Leaves > 0.3f) ++Near;
				// yellow and orange read as October; a tall crown stands against the sky
				const float Colour = T.Turn > 0.38f && T.Turn < 0.8f ? 1.f : 0.45f;
				for (float Sg : { -1.f, 1.f })
				{
					// the camera across the wind from it and a little upwind: the leaves leave the crown across the picture.
					// (-Cross is the sun's side: the crown is lit from behind the camera)
					const FVector2D E = P + Cross * (Sg * 21.f) - Wn * 7.f;
					if (InBuilding(E, 2.f) || E.Size() > Radius - 8.f || Crowded(E, 3.f, 1.6f)) continue;
					const FVector Eye = FilmG(E, 2.2f);
					// the near face of the crown, not its middle: the trunk runs up through that
					const FVector Face = T.Centre + (Eye - T.Centre).GetSafeNormal2D() * (T.Radius * 0.7f);
					if (!Sees(Eye, Face) || !Sees(Eye, Face + FVector(0.f, 0.f, T.Radius * 0.5f))) continue;
					++Placed;
					const float Score = T.Leaves * Open * (T.Radius / 400.f) * FMath::Clamp((High - 2.f) / 4.f, 0.3f, 1.3f) * Colour * (1.f + 0.25f * FMath::Min(Near, 3)) * (Sg < 0.f ? 1.3f : 1.f);
					if (Score > BestTree) { BestTree = Score; TreeB = T.Centre; EyeB = Eye; ArriveB = Arrive(P); }
				}
			}
			UE_LOG(LogTemp, Display, TEXT("ALESINO_FILM crowns with leaves %d, of them in the open wind %d, camera places found %d"), Src.Num(), Trees, Placed);
			if (BestTree < 0.f) { TreeB = FilmG(-27.f, -15.f, 7.f); EyeB = FilmG(-62.f, -40.f, 3.f); ArriveB = 2.2f; }
			// ---- the thickest fallen leaves that lie in the open wind, at or downwind of that tree (the gust is
			// still blowing there when the film cuts to them)
			// (in the sun: the shadow of a crown High metres up lies 2.6 times that far along the light)
			const FVector2D Light(-0.14f, -0.99f);
			auto Shaded = [&Src, &Light](const FVector2D& P)
			{
				for (const ARobotVillageScenery::FLeafSource& O : Src)
				{
					const FVector2D Q = FVector2D(O.Centre.Y * 0.01f, O.Centre.X * 0.01f) + Light * (2.6f * (O.Centre.Z - O.GroundZ) * 0.01f);
					if (FVector2D::Distance(P, Q) < O.Radius * 0.013f) return true;
				}
				return false;
			};
			float Best = -1.f;
			for (float X = -80.f; S && X <= 80.f; X += 1.5f)
				for (float Z = -80.f; Z <= 80.f; Z += 1.5f)
				{
					const FVector2D P(X, Z);
					if (P.Size() > 82.f || InBuilding(P, 3.f) || RoadDist(P) < 1.5f || PondE(P) < 1.5f || !Clear(P, 2.f) || TrunkDist(P) < 3.f || Shaded(P) || Crowded(P, 2.5f, 1.2f)) continue;
					const float Open = 1.f - Shelter(P);
					if (Open < 0.8f || Arrive(P) < ArriveB - 0.4f) continue;
					const float L = S->LeafFall(P) * Open * Open - 0.004f * FMath::Abs(Arrive(P) - ArriveB - 1.f);
					if (L <= Best) continue;
					// the camera low, across the wind from them and a little upwind: the leaves cross the picture
					for (float Sg : { -1.f, 1.f })
					{
						const FVector2D E = P + Cross * (Sg * 4.4f) - Wn * 1.2f;
						if (InBuilding(E, 1.5f) || Crowded(E, 3.2f, 1.2f) || !Sees(FilmG(E, 0.6f), FilmG(P, 0.3f))) continue;
						Best = L; Litter = P; EyeC = E;
						break;
					}
				}
			ArriveC = Arrive(Litter);
			// the van parked on the street, and a place on the south verge that sees the robot come, hit it and go on
			if (const ARobotArena* A = ARobotArena::Find(W.Get()))
			{
				float Bd = 1e12f;
				for (int32 i = 0; i < A->NumBreakables(); ++i)
					if (A->BreakKind(i) == 1) { const FVector L = A->BreakLoc(i); const float D = L.SizeSquared2D(); if (D < Bd) { Bd = D; Car = FVector2D(L.Y * 0.01f, L.X * 0.01f); } }
			}
			for (const FVector2D& Off : { FVector2D(-7.f, 10.f), FVector2D(-9.f, 9.f), FVector2D(-5.f, 10.5f), FVector2D(-10.f, 11.5f), FVector2D(-3.f, 9.5f), FVector2D(-12.f, 8.5f), FVector2D(-6.f, 7.5f) })
			{
				const FVector2D E = Car + Off;
				const FVector Eye = FilmG(E, 2.f);
				if (InBuilding(E, 1.5f)) continue;
				if (Sees(Eye, FilmG(Car, 1.2f)) && Sees(Eye, FilmG(Car.X + 12.f, Car.Y - 1.f, 2.5f)) && Sees(Eye, FilmG(Car.X - 12.f, Car.Y - 1.f, 2.5f))) { EyeD = E; break; }
			}
			// a strong gust out of the match's first dozen, with a quiet stretch before it (the film starts in the breeze)
			GustN = 0;
			float BestGust = -1.f;
			for (int32 k = 0; k < 12; ++k)
			{
				const ARobotAutumnWind::FGust Gk = ARobotAutumnWind::GustOf(k);
				const float Quiet = k > 0 ? Gk.Start - (ARobotAutumnWind::GustOf(k - 1).Start + ARobotAutumnWind::GustOf(k - 1).Len) : Gk.Start + 12.f;
				if (Quiet < TA + 12.f) continue; // the one before must have left the map
				const float Score = Gk.Amp + 0.03f * Gk.Len;
				if (Score > BestGust) { BestGust = Score; GustN = k; }
			}
			G0 = ARobotAutumnWind::GustOf(GustN);
			// The gust crosses the middle of the map TA seconds into the film. The street until just before its front
			// reaches the tree; the crown through its rise and its height; the ground while it still blows there, as
			// it dies and for six seconds after; then the robot.
			TB0 = FMath::Max(TA + ArriveB - 1.4f, 6.f);
			TB = TA + ArriveB + 0.62f * G0.Len;
			TC = FMath::Max(TA + ArriveC + G0.Len + 6.f, TB + 7.f);
			TD = TC + 7.f;
			TEnd = TD + 3.5f;
			UE_LOG(LogTemp, Display, TEXT("ALESINO_FILM plan gust #%d start=%.1f len=%.1f amp=%.2f shots: street 0-%.1f, crown %.1f-%.1f (tree at map %.1f, %.1f, front %+.1f s), ground %.1f-%.1f (litter at map %.1f, %.1f, front %+.1f s), robot %.1f-%.1f (van at map %.1f, %.1f; camera %.1f, %.1f), end %.1f"),
				GustN, G0.Start, G0.Len, G0.Amp, TB0, TB0, TB, TreeB.Y * 0.01f, TreeB.X * 0.01f, ArriveB, TB, TC, Litter.X, Litter.Y, ArriveC, TC, TD, Car.X, Car.Y, EyeD.X, EyeD.Y, TEnd);
		}
		void Frame(float T)
		{
			if (T < TB0)
			{
				// down the street toward the church in the steady breeze
				const float K = Ease(T / TB0);
				Camera(FMath::Lerp(FilmG(36.f, 1.7f, 2.3f), FilmG(10.f, 2.3f, 2.1f), K), FMath::Lerp(FilmG(-6.f, -3.f, 3.2f), FilmG(-26.5f, -13.5f, 6.5f), K), 62.f);
			}
			else if (T < TB)
			{
				// the gust comes through a tree in the open: the camera goes in on its crown as the front arrives
				const float K = Ease((T - TB0) / 3.2f);
				Camera(EyeB, TreeB + FVector(0.f, 0.f, 60.f), FMath::Lerp(58.f, 27.f, K));
			}
			else if (T < TC)
			{
				// low over the fallen leaves: the gust runs them along the ground, dies, and they settle
				const float K = Ease((T - TB) / (TC - TB));
				const FVector E0 = FilmG(EyeC, 0.6f), L = FilmG(Litter, 0.25f);
				Camera(FMath::Lerp(E0, E0 + (L - E0).GetSafeNormal2D() * 70.f, K), L, 62.f);
			}
			else
			{
				// a robot comes down the street, straight through the parked van and the pole beside it
				ARobotPawn* R = Hero.Get();
				if (!bHero && R)
				{
					bHero = true;
					R->SetActorHiddenInGame(false); R->SetActorTickEnabled(true); R->bSafe = false;
					// its line runs between the van and the pole's foot, the hull wide enough for both
					R->Place(FVector2D((Car.Y - 1.05f) * 100.f, (Car.X + 17.f) * 100.f), -HALF_PI);
					R->Vel = FVector::ZeroVector;
					if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(W.Get())) C->bFighting = true;
					LookD = R->GetActorLocation() + FVector(0.f, 0.f, 220.f);
				}
				if (R)
				{
					const float Mx = R->GetActorLocation().Y * 0.01f;
					R->Input = FRobotInput(); R->Input.Throttle = Mx > Car.X - 22.f ? 1.f : 0.f;
					// (at the end: the wreck, and the pole lying beyond it with its wires on the ground)
					const FVector Want = T < TD ? R->GetActorLocation() + FVector(0.f, 0.f, 220.f) : FilmG(Car.X - 3.5f, Car.Y - 1.8f, 0.8f);
					LookD = FMath::Lerp(LookD, Want, T < TD ? 0.35f : 0.05f);
				}
				Camera(FilmG(EyeD, 2.f), LookD, T < TD ? 60.f : FMath::Lerp(60.f, 44.f, Ease((T - TD) / 3.f)));
			}
		}
		bool Tick(float Dt)
		{
			if (!W.IsValid()) return false;
			switch (Phase)
			{
			case 0: if (++Warm < 20) return true; Start(); Camera(FilmG(36.f, 1.7f, 2.3f), FilmG(-6.f, -3.f, 3.2f), 62.f); Warm = 0; Phase = 1; return true;
			case 1:
			{
				// shaders compiled, textures in, the exposure settled: look at each shot's place once on the way
				++Warm;
#if WITH_EDITOR
				if (GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0 && FPlatformTime::Seconds() - Started < 300.0)
				{
					if (++Waited % 150 == 1) UE_LOG(LogTemp, Display, TEXT("ALESINO_FILM waiting for %d shader jobs (%.0f s)"), GShaderCompilingManager->GetNumRemainingJobs(), FPlatformTime::Seconds() - Started);
					Warm = FMath::Min(Warm, 60); return true;
				}
#endif
				if (Warm == 61) Plan();
				if (Warm > 61 && Warm < 140) Camera(EyeB, TreeB, 40.f);
				else if (Warm >= 140 && Warm < 200) Camera(FilmG(EyeC, 0.6f), FilmG(Litter, 0.25f), 62.f);
				else if (Warm >= 200 && Warm < 260) Camera(FilmG(EyeD, 2.f), FilmG(Car, 1.2f), 60.f);
				else if (Warm >= 260) Camera(FilmG(36.f, 1.7f, 2.3f), FilmG(-6.f, -3.f, 3.2f), 62.f);
				if (Warm < 330) return true;
				// the match clock is the gust clock: set it so the first gust crosses the middle of the map TA seconds in
				M0 = G0.Start - TA;
				G()->MatchTime = M0;
				// The capture has no window in front, and the engine mutes a game that is not in front: it sets the
				// app volume to the unfocused multiplier (0) when the app deactivates. Keep the sound up for the film.
				FApp::SetUnfocusedVolumeMultiplier(1.f);
				FApp::SetVolumeMultiplier(1.f);
				if (IConsoleVariable* AppVolume = IConsoleManager::Get().FindConsoleVariable(TEXT("au.DisableAppVolume"))) AppVolume->Set(1, ECVF_SetByCode);
				if (FAudioDeviceHandle Dev = W->GetAudioDevice()) { Dev->StartRecording(nullptr, TEnd + 5.f); bSound = true; }
				UE_LOG(LogTemp, Display, TEXT("ALESINO_FILM recording: frame step %.4f s, sound %d, game volume %.2f"), FApp::GetDeltaTime(), bSound, FRobotSound::Volume);
				Phase = 2; return true;
			}
			case 2:
			{
				const float T = G()->MatchTime - M0;
				if (T < TEnd)
				{
					Frame(FMath::Max(T, 0.f));
					FScreenshotRequest::RequestScreenshot(Dir / FString::Printf(TEXT("f%04d.png"), FrameN++), false, false);
					if (FrameN % 60 == 0) if (const ARobotAutumnWind* Wn = ARobotAutumnWind::Find(W.Get()))
						UE_LOG(LogTemp, Display, TEXT("ALESINO_FILM t=%.1f frame=%d gust=%.2f base=%.2f leaves=%d budget=%.0f"), T, FrameN, Wn->GustNow, Wn->BaseNow, Wn->LeavesAlive(), Wn->LeafBudgetNow());
					return true;
				}
				int32 Samples = 0; float Ch = 2.f, Rate = 48000.f;
				if (bSound) if (FAudioDeviceHandle Dev = W->GetAudioDevice())
				{
					Audio::FAlignedFloatBuffer& Buf = Dev->StopRecording(nullptr, Ch, Rate);
					Samples = Buf.Num();
					if (Samples > 0) SaveWav(Dir / TEXT("film.wav"), TArrayView<const float>(Buf.GetData(), Buf.Num()), FMath::Max(1, FMath::RoundToInt(Ch)), FMath::RoundToInt(Rate));
				}
				UE_LOG(LogTemp, Display, TEXT("ALESINO_FILM_COMPLETE frames=%d seconds=%.1f sound_samples=%d channels=%.0f rate=%.0f sound_seconds=%.1f"), FrameN, TEnd, Samples, Ch, Rate, Ch > 0.f && Rate > 0.f ? Samples / (Ch * Rate) : 0.f);
				Warm = 0; Phase = 3; return true;
			}
			default:
				if (++Warm < 20) return true; // the last frames are on disk
				if (Quit) FPlatformMisc::RequestExit(false);
				return false;
			}
		}
	};
	void AlesinoFilm(const TArray<FString>& A, UWorld* W)
	{
		if (!W) return;
		auto T = MakeShared<FAlesinoFilm>(); T->W = W; T->Quit = A.Contains(TEXT("quit")); T->Started = FPlatformTime::Seconds();
		T->Dir = FilmDir() / TEXT("film"); IFileManager::Get().DeleteDirectory(*T->Dir, false, true); IFileManager::Get().MakeDirectory(*T->Dir, true);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float Dt) { return T->Tick(Dt); }));
	}
	FAutoConsoleCommandWithWorldAndArgs AlesinoFilmCmd(TEXT("rd.AlesinoFilm"), TEXT("Village (Alesino): a frame sequence with sound: the street, a gust in the birches, leaves on the ground, a robot through the van and the pole. [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AlesinoFilm));

	// ------------------------------------------------------------------ a real battle, watched by numbers
	struct FAlesinoBattle
	{
		TWeakObjectPtr<UWorld> W; bool Quit = false, b3 = false; int32 Phase = 0; float Wait = 1.f, Duration = 240.f, NextLog = 0.f; FString Out; double Started = 0;
		TArray<FVector2D> Last; TArray<float> Still; TArray<int32> Own; int32 Stalls = 0, StallsByProp = 0, OwnerChanges = 0, LeavesMax = 0, Seed = 4807, Preset = 1, Map = 3; bool bMirror = false;
		ARobotDuelGameMode* G() const { return W->GetAuthGameMode<ARobotDuelGameMode>(); }
		void Line(const FString& S) { UE_LOG(LogTemp, Display, TEXT("ALESINO_BATTLE %s"), *S); Out += S + TEXT("\n"); }
		/** cars, poles, other pieces broken at all, houses down */
		void Damage(int32& Cars, int32& CarsDown, int32& Poles, int32& PolesDown, int32& Pieces, int32& Houses) const
		{
			Cars = CarsDown = Poles = PolesDown = Pieces = Houses = 0;
			const ARobotArena* A = ARobotArena::Find(W.Get()); if (!A) return;
			for (int32 i = 0; i < A->NumBreakables(); ++i)
			{
				const int32 K = A->BreakKind(i), S = A->BreakStage(i);
				if (K == 1) { ++Cars; if (S >= 4) ++CarsDown; }
				else if (K == 2) { ++Poles; if (S >= 5) ++PolesDown; }
				else if (S > 0) ++Pieces;
			}
			for (int32 h = 0; h < A->NumHouses(); ++h) if (A->HouseDown(h)) ++Houses;
		}
		float NearestProp(const FVector& At) const
		{
			float Best = 1e9f;
			if (const ARobotArena* A = ARobotArena::Find(W.Get())) for (int32 i = 0; i < A->NumBreakables(); ++i) if (A->BreakKind(i) != 0) Best = FMath::Min(Best, float(FVector::Dist2D(A->BreakLoc(i), At)));
			return Best * 0.01f;
		}
		bool Tick(float Dt)
		{
			if (!W.IsValid()) return false;
			Dt = FMath::Min(Dt, 0.1f);
			if (Phase == 0)
			{
				Wait -= Dt; if (Wait > 0.f) return true;
				FMath::RandInit(Seed); FMath::SRandInit(Seed);
				G()->EnterMenu(); G()->SetMode(b3 ? ERobotMatchMode::Team3v3Watch : ERobotMatchMode::Team5v5Watch); G()->BattleRule = ERobotBattleRule::SectorControl; G()->SetMapChoice(Map);
				// mirror: both sides field the same robot, so what is left between them is the map's two halves (and luck)
				G()->bUseCustomLoadouts = bMirror;
				if (bMirror)
				{
					const FRobotDuelData& D = URobotDuelDataSubsystem::D(W.Get());
					const int32 Pi = D.Presets.IsValidIndex(Preset) ? Preset : 1;
					if (D.Presets.IsValidIndex(Pi)) G()->PlayerLoadout = G()->EnemyLoadout = D.Presets[Pi].Loadout;
				}
				G()->StartMatch(); G()->Countdown = 0; G()->Tick(.016f);
				if (APlayerController* PC = W->GetFirstPlayerController()) if (PC->GetHUD()) PC->GetHUD()->bShowHUD = false;
				{
					// who fights: the two sides are drawn at random, so a lopsided result may be the draw, not the map
					FString S = FString::Printf(TEXT("map=%d (%s) seed=%d teams:"), Map, *G()->MapName(Map), Seed);
					for (int32 i = 0; i < G()->Robots.Num(); ++i) if (const ARobotPawn* R = G()->Robots[i]) S += FString::Printf(TEXT(" %s%d=%s/%s"), R->Team ? TEXT("r") : TEXT("b"), i, *R->Loadout.Chassis, *R->Loadout.Legs);
					Line(S);
				}
				Phase = 1; return true;
			}
			ARobotWar* War = G()->War;
			if (!War || G()->State != ERobotMatchState::Fight) { if (G()->State == ERobotMatchState::Over) { Line(TEXT("the match ended before the time was up")); Phase = 2; } else return true; }
			const float T = War ? War->T : 0.f;
			if (Phase == 1 && War)
			{
				if (const ARobotAutumnWind* Wn = ARobotAutumnWind::Find(W.Get())) LeavesMax = FMath::Max(LeavesMax, Wn->LeavesAlive());
				if (Own.Num() != War->PointOwner.Num()) Own = War->PointOwner;
				for (int32 p = 0; p < War->PointOwner.Num(); ++p)
					if (Own[p] != War->PointOwner[p])
					{
						++OwnerChanges; Own[p] = War->PointOwner[p];
						Line(FString::Printf(TEXT("t=%.0f %s taken by %s"), T, War->PointZones.IsValidIndex(p) && War->ZoneList().IsValidIndex(War->PointZones[p]) ? *War->ZoneList()[War->PointZones[p]].Name : TEXT("a point"), Own[p] == 0 ? TEXT("blue") : Own[p] == 1 ? TEXT("red") : TEXT("nobody")));
					}
				if (T >= NextLog)
				{
					NextLog += 10.f;
					int32 Cars, CarsDown, Poles, PolesDown, Pieces, Houses; Damage(Cars, CarsDown, Poles, PolesDown, Pieces, Houses);
					FString S = FString::Printf(TEXT("t=%.0f cars down %d/%d, poles down %d/%d, other pieces broken %d, houses down %d |"), T, CarsDown, Cars, PolesDown, Poles, Pieces, Houses);
					if (Last.Num() != G()->Robots.Num()) { Last.Init(FVector2D::ZeroVector, G()->Robots.Num()); Still.Init(0.f, G()->Robots.Num()); }
					for (int32 i = 0; i < G()->Robots.Num(); ++i)
					{
						ARobotPawn* R = G()->Robots[i]; if (!R) continue;
						const FVector2D M(R->GetActorLocation().Y * 0.01f, R->GetActorLocation().X * 0.01f);
						const float Moved = FVector2D::Distance(M, Last[i]);
						const bool bIdle = !R->IsOut() && Moved < 3.f && War->PointAt(R) < 0 && !R->bSafe && !War->NearestHostile(R, 70.f);
						Still[i] = bIdle ? Still[i] + 10.f : 0.f;
						if (Still[i] >= 20.f)
						{
							const float Np = NearestProp(R->GetActorLocation());
							++Stalls; if (Np < 4.f) ++StallsByProp;
							Line(FString::Printf(TEXT("t=%.0f robot %d (%s) has not moved for %.0f s at map (%.0f, %.0f) with no enemy near; nearest car or pole %.1f m away"), T, i, R->Team ? TEXT("red") : TEXT("blue"), Still[i], M.X, M.Y, Np));
							Still[i] = 0.f;
						}
						Last[i] = M;
						S += FString::Printf(TEXT(" %s%d(%.0f,%.0f%s)"), R->Team ? TEXT("r") : TEXT("b"), i, M.X, M.Y, R->IsOut() ? TEXT(" out") : TEXT(""));
					}
					Line(S);
				}
				if (T < Duration) return true;
			}
			if (War)
			{
				int32 Cars, CarsDown, Poles, PolesDown, Pieces, Houses; Damage(Cars, CarsDown, Poles, PolesDown, Pieces, Houses);
				Line(FString::Printf(TEXT("SUMMARY mode=%s robots=%d match_seconds=%.0f points=%d owner_changes=%d kills blue=%d red=%d reserves=%.0f/%.0f stalls=%d stalls_by_a_car_or_pole=%d cars_down=%d/%d poles_down=%d/%d pieces_broken=%d houses_down=%d leaves_in_the_air_max=%d real_seconds=%.0f"),
					b3 ? TEXT("3v3") : TEXT("5v5"), G()->Robots.Num(), T, War->PointZones.Num(), OwnerChanges, War->Sides[0].Kills, War->Sides[1].Kills, War->Reserves[0], War->Reserves[1], Stalls, StallsByProp,
					CarsDown, Cars, PolesDown, Poles, Pieces, Houses, LeavesMax, FPlatformTime::Seconds() - Started));
				FString S = TEXT("kills/deaths:");
				for (int32 i = 0; i < G()->Robots.Num(); ++i) if (const ARobotPawn* R = G()->Robots[i]) S += FString::Printf(TEXT(" %s%d(%s) %d/%d"), R->Team ? TEXT("r") : TEXT("b"), i, *R->Loadout.Chassis, R->Tally.Kills, R->Tally.Deaths);
				Line(S);
			}
			FFileHelper::SaveStringToFile(Out, *(FilmDir() / FString::Printf(TEXT("battle-%s%s%s%s.txt"), b3 ? TEXT("3v3") : TEXT("5v5"), Map == 3 ? TEXT("") : *FString::Printf(TEXT("-map%d"), Map), bMirror ? *FString::Printf(TEXT("-mirror%d"), Preset) : TEXT(""), Seed == 4807 ? TEXT("") : *FString::Printf(TEXT("-seed%d"), Seed))));
			UE_LOG(LogTemp, Display, TEXT("ALESINO_BATTLE_COMPLETE"));
			if (Quit) FPlatformMisc::RequestExit(false);
			return false;
		}
	};
	void AlesinoBattle(const TArray<FString>& A, UWorld* W)
	{
		if (!W) return;
		auto T = MakeShared<FAlesinoBattle>(); T->W = W; T->Quit = A.Contains(TEXT("quit")); T->b3 = A.Contains(TEXT("3v3")); T->Started = FPlatformTime::Seconds();
		const int32 I = A.IndexOfByKey(TEXT("seconds")); if (I != INDEX_NONE && A.IsValidIndex(I + 1)) T->Duration = FMath::Clamp(FCString::Atof(*A[I + 1]), 30.f, 1800.f);
		const int32 Si = A.IndexOfByKey(TEXT("seed")); if (Si != INDEX_NONE && A.IsValidIndex(Si + 1)) T->Seed = FCString::Atoi(*A[Si + 1]);
		const int32 Mi = A.IndexOfByKey(TEXT("mirror")); if (Mi != INDEX_NONE) { T->bMirror = true; if (A.IsValidIndex(Mi + 1) && A[Mi + 1].IsNumeric()) T->Preset = FCString::Atoi(*A[Mi + 1]); }
		// (another map, to tell what is the Village's doing from what the game does on any map)
		const int32 Pi = A.IndexOfByKey(TEXT("map")); if (Pi != INDEX_NONE && A.IsValidIndex(Pi + 1)) T->Map = FMath::Clamp(FCString::Atoi(*A[Pi + 1]), 1, ARobotDuelGameMode::MapChoices - 1);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float Dt) { return T->Tick(Dt); }));
	}
	FAutoConsoleCommandWithWorldAndArgs AlesinoBattleCmd(TEXT("rd.AlesinoBattle"), TEXT("Village (Alesino): a full-AI Sector Control battle watched by numbers. [3v3] [seconds N] [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AlesinoBattle));

	// ------------------------------------------------------------------ pause and slow motion
	// rd.AlesinoTime [quit]: a gust is held; then two real seconds each of normal time, quarter speed and pause, and
	// one more second after the pause. One clock has to drive all of the weather: the wind actor's own clock, the
	// material clock in MPC_Autumn (the trees, the grass, the litter and the puddles bend by it) and the leaf
	// emitters' simulated time must advance together: by the same two seconds, by the same half second, not at all.
	// (Saved/AlesinoReview/time.txt)
	struct FAlesinoTime
	{
		TWeakObjectPtr<UWorld> W; bool Quit = false; int32 Phase = 0, Passed = 0, Failed = 0, L0 = 0; double At = 0, Until = 0, G0 = 0, Started = 0; uint64 F0 = 0; float C0 = 0.f, M0 = 0.f, A0 = 0.f; FString Out;
		ARobotDuelGameMode* G() const { return W->GetAuthGameMode<ARobotDuelGameMode>(); }
		void Line(const FString& S) { UE_LOG(LogTemp, Display, TEXT("ALESINO_TIME %s"), *S); Out += S + TEXT("\n"); }
		float Mpc() const
		{
			float V = 0.f;
			if (UMaterialParameterCollection* C = FRobotAutumnArt::Collection()) if (UMaterialParameterCollectionInstance* I = W->GetParameterCollectionInstance(C)) I->GetScalarParameterValue(TEXT("Clock"), V);
			return V;
		}
		void Mark(double Now, double Span)
		{
			const ARobotAutumnWind* Wn = ARobotAutumnWind::Find(W.Get()); if (!Wn) return;
			C0 = Wn->Clock; M0 = Mpc(); A0 = Wn->LeafSimAge(); L0 = Wn->LeavesAlive(); At = Now; Until = Now + Span;
			G0 = W->GetTimeSeconds(); F0 = GFrameCounter;
		}
		/** Rate: game seconds per real second that this stretch should run at */
		void Report(double Now, const TCHAR* What, float Rate)
		{
			const ARobotAutumnWind* Wn = ARobotAutumnWind::Find(W.Get()); if (!Wn) { Line(TEXT("no wind FAIL")); ++Failed; return; }
			// the game's own clock is the measure (it is what a pause stops and slow motion slows; a frame longer than
			// 0.4 s also counts as 0.4 s, by the engine's rule)
			const float Real = float(Now - At), Game = float(W->GetTimeSeconds() - G0);
			const float dC = Wn->Clock - C0, dM = Mpc() - M0, dA = Wn->LeafSimAge() - A0;
			const int32 Leaves = Wn->LeavesAlive(), Frames = int32(GFrameCounter - F0);
			// (a frame's step is the length of the frame before it: the two ends of a stretch may each be a frame out)
			const bool bRate = FMath::Abs(Game - Real * Rate) <= FMath::Max(0.12f, 2.5f * Rate * Real / FMath::Max(Frames, 1));
			const bool bOk = FMath::Abs(dC - Game) <= 0.02f && FMath::Abs(dM - Game) <= 0.02f && FMath::Abs(dA - Game) <= 0.05f && bRate && (Rate > 0.f || (Leaves == L0 && Game == 0.f));
			bOk ? ++Passed : ++Failed;
			Line(FString::Printf(TEXT("%-22s %.2f s of real time, %d frames: the game's clock +%.3f s, the wind's clock +%.3f s, the material clock +%.3f s, the leaf emitters +%.3f s; leaves in the air %d -> %d  %s"),
				What, Real, Frames, Game, dC, dM, dA, L0, Leaves, bOk ? TEXT("PASS") : TEXT("FAIL")));
		}
		bool Tick()
		{
			if (!W.IsValid()) return false;
			const double Now = FPlatformTime::Seconds();
			if (Now < Until) return true;
			switch (Phase)
			{
			case 0:
				FMath::RandInit(4807); FMath::SRandInit(4807);
				G()->EnterMenu(); G()->SetMode(ERobotMatchMode::Team3v3Watch); G()->SetMapChoice(3); G()->StartMatch(); G()->Countdown = 0; G()->Tick(.016f);
				if (APlayerController* PC = W->GetFirstPlayerController()) if (PC->GetHUD()) PC->GetHUD()->bShowHUD = false;
				if (URobotCombatSubsystem* C = URobotCombatSubsystem::Get(W.Get())) C->bFighting = false;
				for (ARobotPawn* R : G()->Robots) if (R) { R->bSafe = true; R->SetActorTickEnabled(false); R->SetActorHiddenInGame(true); }
				G()->SetWatchCam(ERobotWatchCam::Free);
				if (ACameraActor* C = G()->FreeInspectionCamera()) { const FVector E = FilmG(-62.f, -40.f, 3.f); C->SetActorLocationAndRotation(E, (FilmG(-27.f, -15.f, 7.f) - E).Rotation()); W->GetFirstPlayerController()->SetViewTarget(C); }
				if (ARobotAutumnWind* Wn = ARobotAutumnWind::Find(W.Get())) Wn->Forced = 1;
				Started = Now; Until = Now + 20.0; Phase = 1; return true;
			case 1:
#if WITH_EDITOR
				// not while shaders compile: the frames are too long to say anything (Niagara simulates 0.125 s of a longer frame)
				if (GShaderCompilingManager && GShaderCompilingManager->GetNumRemainingJobs() > 0 && Now - Started < 900.0) { Until = Now + 2.0; return true; }
#endif
				Mark(Now, 2.0); Phase = 2; return true;
			case 2: Report(Now, TEXT("normal time"), 1.f); UGameplayStatics::SetGlobalTimeDilation(W.Get(), 0.25f); Until = Now + 0.5; Phase = 3; return true;
			case 3: Mark(Now, 2.0); Phase = 4; return true;
			case 4: Report(Now, TEXT("slow motion, quarter"), 0.25f); UGameplayStatics::SetGlobalTimeDilation(W.Get(), 1.f); UGameplayStatics::SetGamePaused(W.Get(), true); Until = Now + 0.5; Phase = 5; return true;
			case 5: Mark(Now, 2.0); Phase = 6; return true;
			case 6: Report(Now, TEXT("pause"), 0.f); UGameplayStatics::SetGamePaused(W.Get(), false); Until = Now + 0.5; Phase = 7; return true;
			case 7: Mark(Now, 1.5); Phase = 8; return true;
			default:
				Report(Now, TEXT("after the pause"), 1.f);
				Line(FString::Printf(TEXT("COMPLETE passed=%d failed=%d"), Passed, Failed));
				FFileHelper::SaveStringToFile(Out, *(FilmDir() / TEXT("time.txt")));
				UE_LOG(LogTemp, Display, TEXT("ALESINO_TIME_COMPLETE passed=%d failed=%d"), Passed, Failed);
				if (Quit) FPlatformMisc::RequestExit(false);
				return false;
			}
		}
	};
	void AlesinoTime(const TArray<FString>& A, UWorld* W)
	{
		if (!W) return;
		auto T = MakeShared<FAlesinoTime>(); T->W = W; T->Quit = A.Contains(TEXT("quit")); T->Until = FPlatformTime::Seconds() + 1.0;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([T](float) { return T->Tick(); }));
	}
	FAutoConsoleCommandWithWorldAndArgs AlesinoTimeCmd(TEXT("rd.AlesinoTime"), TEXT("Village (Alesino): the wind, the materials and the leaves through slow motion and a pause. [quit]"), FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&AlesinoTime));
}
#endif
