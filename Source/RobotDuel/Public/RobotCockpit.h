// Cockpit view: the fight seen from the pilot's seat.
//
// Only on the PC of the person flying the robot; nothing is replicated, so it works the same for the host and
// for a friend who joined, and other players never see the cabin.
//
//   view     The eye sits inside the torso, placed per frame so both arm guns end in the lower corner windows
//            (RobotCockpitShapes.h). The robot's own torso and cockpit meshes are hidden from the pilot (they
//            still cast their shadow); arms, guns and legs stay, so the barrels you see are the barrels that fire.
//   cabin    Thirteen rooms fitted to their hulls: open canopy, predator visor, split bridge, protected slit,
//            EW/service racks and precision optics, with bolted instruments and service lighting. It turns with the torso, so it lags
//            behind a fast look to the side, and tilts with the view.
//   motion   The cabin rides the walk cycle; the pilot's head hangs in it on springs and is pushed by
//            acceleration, turning, footfalls, the recoil of each gun and every hit taken.
//   lamps    Console lamps show each gun (ready / cycling / locked out), heat, and a caution light. Round the
//            caution light a ring of eight lamps on an upright compass panel shows where fire
//            comes from: red on the side a hit came from, amber for a round that passed close.
//   damage   A hit on the canopy leaves a star of cracks in the glass where it struck, bigger for a harder hit;
//            when the canopy breaks the pane shatters. Hard hits and a failing cabin throw sparks from the frame.
//   look     Hold C (or the mouse wheel button) to look round with the pilot's head: the mouse turns the view,
//            the guns stay where they point, and the head swings back when the key is let go.
//   sound    RobotCockpitSound.cpp: reactor hum, torso and leg servos, tracks or lift fans, recoil carried through
//            the frame, hits ringing on the hull; the world outside is muffled while the canopy is whole.
//
// Settings > Pilot view, or V in a fight. An online host can lock it on for everyone (Cockpit view only, docs/ONLINE.md).
// Settings > Cockpit motion scales every movement (0 = steady).
//
// Spectators (AI vs AI, after your robot is out, the respawn wait, watching online) can sit in the cabin of the robot
// they follow: 5 or the Cabin button (ARobotDuelGameMode::WatchedCabin). It is that robot's own cabin, built on this
// PC only: its frame, glass, lamps, motion and sound, the eye looking where its guns aim (torso and gun pitch, not the
// spectator's mouse). Holding the right mouse button (or the wheel button) turns the spectator's head in it.
// rd.CockpitReview [capture] sits in every frame's cabin and checks the view; Tools\Cockpit\preview.cmd draws all
// the cabins without the engine.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "RobotCockpit.generated.h"

class APlayerController;
class ARobotPawn;
class ARobotPlayerController;
class UCameraComponent;
class UMaterialInstanceDynamic;
class UPrimitiveComponent;
class UPointLightComponent;
class USceneComponent;
class UStaticMeshComponent;
struct FRobotCabinSound;
struct FRobotCabinDamage;
class FRobotCabinGlass;

struct ROBOTDUEL_API FRobotCockpit
{
	/** Once a frame from the local player's controller: the robot it flies gets a cockpit when the view is wanted. */
	static void Update(ARobotPlayerController& PC);
	/** Switch between the chase camera and the cockpit (the V key); saved with the settings. */
	static void Toggle(ARobotPlayerController& PC);
	/** The host of this online match locked everyone into the cockpit (ARobotNetGameState::bCockpitOnly): the view is
	 *  on whatever the settings say, and V does nothing. Watching and waiting to respawn stay free (no robot is flown). */
	static bool Forced(const APlayerController& PC);
	/** The cockpit is wanted for this player: their setting, or the host's rule. */
	static bool Wanted(const APlayerController& PC);
	/** True while this player's picture is drawn from inside a cabin: their own robot's, or the one they watch. */
	static bool Active(const APlayerController& PC);
	/** The robot a spectator at this PC sits in (ARobotDuelGameMode::WatchedCabin), or null. */
	static ARobotPawn* Watched(const APlayerController& PC);
	/** True while this spectator's picture comes from the cabin of the robot they watch. */
	static bool Watching(const APlayerController& PC);
	/** Settings > Cockpit motion, 0..1.5. */
	static float Motion();
	/** Free look. The controller hands over this frame's mouse movement (degrees) while the look key is held;
	 *  true when the pilot's head took it, so the guns must not turn. False outside the cabin. */
	static bool LookAround(ARobotPlayerController& PC, bool bHeld, float YawDeg, float PitchDeg);
	/** True while the head is turned away from the guns: the middle of the screen is then not where they aim. */
	static bool Looking(const APlayerController& PC);
};

UCLASS()
class ROBOTDUEL_API URobotCockpitComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	URobotCockpitComponent();
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	bool IsEngaged() const { return bEngaged; }
	/** Engaged for a spectator who does not fly this robot: the eye follows the robot's aim, not a controller. */
	bool IsSpectated() const { return bEngaged && bSpectator; }
	/** The pilot's eye at rest in torso space (m), and the camera that draws the view. Valid once built. */
	FVector EyeRest() const { return EyeM; }
	UCameraComponent* EyeCamera() const { return Eye; }
	int32 CabinPieces() const { return PieceCount; }
	int32 InteriorLightCount() const { return InteriorLights.Num(); }
	/** Head offset from rest (m, cabin space) and view kick (pitch, yaw, roll in degrees). */
	FVector HeadOffset() const { return HeadX; }
	FVector ViewKick() const { return RotX; }
	/** A shove from outside the usual sources (reviews and tests): Dir in cabin space, Strength 0..1. */
	void Jolt(const FVector& Dir, float Strength);
	/** The head turned away from the guns by free look: degrees to the right and degrees up. */
	FVector2D HeadLook() const { return FVector2D(LookYaw, LookPitch); }
	bool IsLookingAround() const { return bEngaged && (LookYaw != 0.f || LookPitch != 0.f || LookHeld()); }
	void TurnHead(float YawDeg, float PitchDeg);
	/** A hit on the canopy that shows from the eye in direction Toward (cabin space), Strength 0..1: a star of cracks. */
	void CrackGlass(const FVector& Toward, float Strength);
	/** Stars of cracks in the pane so far, and the bars that draw them when the cabin has no windscreen layers. */
	int32 CrackStars() const;
	int32 CrackPieces() const { return Cracks.Num(); }
	/** Mud thrown at the windscreen from direction Toward (cabin space), Size metres across (reviews and tests). */
	void MuddyGlass(const FVector& Toward, float Size);
	/** The windscreen with its dust, mud and cracks; null when the cabin has none (reviews and tests). */
	const FRobotCabinGlass* Windscreen() const { return Glass.Get(); }
	/** A hit from this direction (cabin space, pointing at where it came from) lights the threat ring. */
	void ShowThreat(const FVector& From, bool bHurt);
	/** Which lamp of the threat ring is lit right now, -1 when none (reviews and tests). */
	int32 LitThreat() const;

private:
	ARobotPawn* Robot() const;
	void Build();
	void ClearCabin();
	void Engage();
	void Disengage();
	void HideHull(bool bHide);
	void TickMotion(ARobotPawn& P, float Dt, float Motion);
	void TickLamps(const ARobotPawn& P);
	void TickSound(ARobotPawn& P, float Dt);
	void TickDamage(ARobotPawn& P, float Dt);
	void Sparks(const ARobotPawn& P, const FVector& AtCabin, const FVector& DirCabin, int32 Count, float Power);
	bool LookHeld() const;

	UPROPERTY() TObjectPtr<USceneComponent> Mount;
	UPROPERTY() TObjectPtr<USceneComponent> Cabin;
	UPROPERTY() TObjectPtr<UCameraComponent> Eye;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Shell;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> LampMats;
	UPROPERTY() TArray<TObjectPtr<UPointLightComponent>> InteriorLights;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Cracks;
	UPROPERTY() TObjectPtr<UMaterialInstanceDynamic> CrackMat;
	TArray<int32> LampIds;
	int32 PieceCount = 0;
	TArray<TWeakObjectPtr<UPrimitiveComponent>> Hidden;
	TSharedPtr<FRobotCabinSound> Sound;
	TSharedPtr<FRobotCabinDamage> Damage;
	TSharedPtr<FRobotCabinGlass> Glass;

	bool bBuilt = false, bEngaged = false, bHavePrev = false, bSpectator = false;
	FString BuiltChassis;
	FVector EyeM = FVector::ZeroVector;
	FLinearColor Glow = FLinearColor::White;
	FLinearColor InteriorGlow = FLinearColor::White;
	/** Head on its springs: offset (m, cabin space) and speed; view kick (pitch, yaw, roll degrees) and its speed. */
	FVector HeadX = FVector::ZeroVector, HeadV = FVector::ZeroVector, RotX = FVector::ZeroVector, RotV = FVector::ZeroVector;
	FVector PrevVel = FVector::ZeroVector, Accel = FVector::ZeroVector;
	float CabinPitch = 0.f, DropMean = 0.f, PrevGait = 0.f, PrevTorsoYaw = 0.f, PrevHullYaw = 0.f, PrevViewPitch = 0.f;
	float TorsoRate = 0.f, HullRate = 0.f, PitchRate = 0.f, HideT = 0.f, LastClang = 0.f, CautionT = 0.f;
	float LookYaw = 0.f, LookPitch = 0.f;
	uint64 LookFrame = 0;
	TArray<float> LastShot;
	TMap<FName, float> LastImpact;
};
