// Where incoming fire comes from, for the person at the controls: a short red arc round the middle of the screen
// pointing at where a round that hit them or passed close came from, and an orange double arc for a rocket, shell
// or plasma bolt seen coming. It shows the direction only, never an enemy behind cover, and it is the same
// information AI pilots get (ARobotPawn::IncomingFrom, RobotVision.cpp). Each arc fades over three seconds.
#include "RobotDuelHUD.h"
#include "RobotPawn.h"
#include "Engine/Canvas.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Camera/PlayerCameraManager.h"

namespace
{
	constexpr double ArcLife = 3.0;
	constexpr float ArcHalfRad = 16.f * PI / 180.f, MergeRad = 20.f * PI / 180.f;
}

void ARobotDuelHUD::DrawIncomingArcs(ARobotDuelGameMode* G)
{
	APlayerController* PC = GetOwningPlayerController();
	const ARobotPawn* Me = PC ? Cast<ARobotPawn>(PC->GetPawn()) : nullptr;
	const UWorld* W = GetWorld();
	if (!G || !W || !Me || Me->IsOut() || G->IsWatchMode() || G->State != ERobotMatchState::Fight) { IncomingArcs.Reset(); IncomingRobot.Reset(); return; }
	const double Now = W->GetTimeSeconds();
	if (IncomingRobot.Get() != Me) { IncomingArcs.Reset(); IncomingRobot = Me; IncomingSeenAt = Me->IncomingAt; }
	// a new round since the last frame: add an arc, or brighten one that already points that way
	if (Me->IncomingAt != IncomingSeenAt && Now - Me->IncomingAt < ArcLife)
	{
		IncomingSeenAt = Me->IncomingAt;
		const FVector D = Me->IncomingOrigin - Me->GetActorLocation();
		const float Bearing = float(FMath::Atan2(D.Y, D.X));
		FRobotIncomingArc* Same = IncomingArcs.FindByPredicate([&](const FRobotIncomingArc& A) { return FMath::Abs(FMath::UnwindRadians(A.Bearing - Bearing)) < MergeRad; });
		if (Same) { Same->Bearing = Bearing; Same->At = Me->IncomingAt; Same->bTraced |= Me->bIncomingTraced; }
		else IncomingArcs.Add({ Bearing, Me->IncomingAt, Me->bIncomingTraced });
	}
	IncomingArcs.RemoveAll([&](const FRobotIncomingArc& A) { return Now - A.At >= ArcLife; });
	if (IncomingArcs.IsEmpty() || !Canvas) return;
	// on screen, up is where the camera looks
	const float CamYaw = PC->PlayerCameraManager ? FMath::DegreesToRadians(float(PC->PlayerCameraManager->GetCameraRotation().Yaw)) : Me->TorsoYaw;
	const float Cx = Canvas->ClipX * 0.5f, Cy = Canvas->ClipY * 0.5f, Radius = FMath::Min(Canvas->ClipX, Canvas->ClipY) * 0.3f;
	for (const FRobotIncomingArc& A : IncomingArcs)
	{
		const float Age = float(Now - A.At);
		const float Alpha = FMath::Clamp(Age < 0.4f ? 1.f : 1.f - (Age - 0.4f) / float(ArcLife - 0.4), 0.f, 1.f);
		const float Rel = FMath::UnwindRadians(A.Bearing - CamYaw);
		const FLinearColor Col = A.bTraced ? FLinearColor(1.f, 0.66f, 0.16f, 0.95f * Alpha) : FLinearColor(1.f, 0.24f, 0.18f, 0.9f * Alpha);
		const int32 Rings = A.bTraced ? 2 : 1;
		for (int32 Ring = 0; Ring < Rings; ++Ring)
		{
			const float R = Radius + Ring * 9.f * S;
			constexpr int32 Segs = 10;
			for (int32 K = 0; K < Segs; ++K)
			{
				const float A0 = Rel - ArcHalfRad + 2.f * ArcHalfRad * K / Segs, A1 = Rel - ArcHalfRad + 2.f * ArcHalfRad * (K + 1) / Segs;
				DrawLine(Cx + FMath::Sin(A0) * R, Cy - FMath::Cos(A0) * R, Cx + FMath::Sin(A1) * R, Cy - FMath::Cos(A1) * R, Col, (A.bTraced ? 5.f : 4.f) * S);
			}
		}
	}
}
