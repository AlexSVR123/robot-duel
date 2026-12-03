// The windscreen of one cabin in the game: the layers of RobotGlassShapes.h as thin panes in front of the pilot,
// their pictures as textures, the light they are given every frame and the dirt they gather.
#pragma once

#include "CoreMinimal.h"
#include "Async/Future.h"
#include "RobotGlassShapes.h"

class ARobotPawn;
class USceneComponent;
class UStaticMeshComponent;
class UTexture2D;
class ULightComponent;
class USkyLightComponent;
class UStaticMesh;
namespace RDCore { struct Kit; }

/** A solid of the cabin (RobotCabinShell.h, metres, cabin space) as a mesh made at run time. It has no collision:
 *  nothing but the pilot's eye meets it. Null when it is empty or cannot be built. */
UStaticMesh* RobotCabinBakeKit(const RDCore::Kit& K);

class FRobotCabinGlass
{
public:
	/** Null when the effect materials are missing or rd.Cockpit.Glass is 0: the cabin then has no pane, as before. */
	static TSharedPtr<FRobotCabinGlass> Make(ARobotPawn* P, USceneComponent* Cabin, const RDCab::Fit& Fit, uint32 Seed);

	void Show(bool bShow);
	/** A blow that shows from the eye in direction Toward (cabin space), Strength 0..1. From the side or behind it
	 *  cracks the pane anywhere. */
	void Crack(const FVector& Toward, float Strength);
	/** Mud or soot thrown at the pane from direction Toward (cabin space); Size is the width of the blot (m). */
	void Splat(const FVector& Toward, float Size);
	/** A flash of light close ahead (a gun of your own, a blast), 0..1. */
	void Flash(float Strength, const FLinearColor& Color);
	/** Once a frame while the view is taken. Eye is the camera's place in the world. */
	void Tick(ARobotPawn& P, float Dt, const FVector& Eye);

	int32 Stars() const { return NumStars; }
	int32 Splats() const { return NumSplats; }
	float DustLevel() const { return float(Soil.Dust); }
	int32 Layers() const { return Panes.Num(); }
	/** True once the dust picture has been painted and sent to the graphics card. */
	bool DustReady() const { return bDustReady; }
	const RDGlass::Pane& Sheet() const { return Pane; }

private:
	enum ELayer { DustBody, Grime, DustGlow, Glint0, Glare = Glint0 + RDGlass::GlintClasses, NumLayers };
	void Tint(int32 Layer, const RDCab::V3& Color, double Alpha);
	void FindLights(UWorld* W);

	RDCab::Fit Fit;
	RDGlass::Pane Pane;
	uint32 Seed = 1;
	TWeakObjectPtr<USceneComponent> Cabin;
	TArray<TWeakObjectPtr<UStaticMeshComponent>> Panes;
	TArray<TWeakObjectPtr<UTexture2D>> Textures;
	/** The pictures as last drawn; the same order as Textures: dust, grime, the glints, the glare. */
	TArray<TSharedPtr<RDGlass::Canvas>> Pictures;
	TSharedPtr<RDGlass::Canvas, ESPMode::ThreadSafe> DustWork;
	TFuture<void> DustJob;
	bool bDustReady = false;

	RDGlass::Soil Soil;
	int32 NumStars = 0, NumSplats = 0;
	FLinearColor FlashNow = FLinearColor::Black;
	TWeakObjectPtr<ULightComponent> Sun;
	TWeakObjectPtr<USkyLightComponent> Sky;
	float SunSeen = 1.f, SunSeenWant = 1.f, NextLook = 0.f, NextLights = 0.f;
};
