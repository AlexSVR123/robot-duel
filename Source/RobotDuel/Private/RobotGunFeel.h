// Guns that feel fired, on every robot in view (RobotGunFeel.cpp).
//
//   slide   Each shot throws the gun back in its cradle and a buffer brings it forward again: a siege cannon comes
//           back a hand's breadth and takes a third of a second over it, a machine gun chatters a few centimetres.
//   blast   The plain guns get a muzzle blast sized to the round: a tongue of flame, side jets from a cannon's
//           brake, a pressure ring in the air, powder smoke thrown forward, dust lifted off the ground under a low
//           barrel. Rail guns crack a ring of ionised air, rockets blow smoke out behind the tube. The tier II and
//           III guns keep their own muzzle effects (RobotWeaponFx.cpp) and only gain the slide and the shimmer.
//   after   Powder smoke keeps curling off a muzzle that has just fired a burst.
//   sound   The report itself is the recorded one (RobotSound.h). A gun with a breech and a buffer adds what the
//           recording has not got: the knock of the recoil for a listener close by, and the clack of the barrel
//           coming home, a sharp one right after an autocannon's shot and a slow heavy one after a mortar's.
//           Made on this machine from the clips in RobotCockpitSound.cpp; rd.GunFeelSound 0 leaves them out.
//   heat    Hot air shimmers in front of a muzzle that has just fired and over any barrel that runs hot
//           (RobotHazeArt.cpp; without that material the shimmer is left out). A gun fired until it overheats
//           glows: dull red from the muzzle back, then orange, then yellow just before it locks out, and it
//           fades as the gun cools (RobotHotMetalArt.cpp, laid over the gun's own model; rd.HotBarrels 0 = off).
//   brass   Machine guns, cannon, shotguns and mortars throw their spent cases out of the breech, sized to the
//           round; they tumble, fall and bounce (rd.Casings 0 = off).
//
// Looks only. The cradle moves along its own barrel line, so a shot leaves on the same line as before, and nothing
// is sent over the network: the muzzle recipes call Shot() on every machine that draws the shot (the host, a
// client's own predicted fire, and the shots a client is told about). rd.GunFeel 0 switches it all off.
#pragma once

#include "CoreMinimal.h"

class UWorld;
struct FWeaponDef;

struct FRobotGunFeel
{
	/** A shot has left a muzzle at O along Dir. D is the gun when the caller knows it; otherwise it is found from the
	 *  muzzle's place, and Scale / bEnergy (as FRobotFx::Muzzle takes them) stand in when no robot gun is there. */
	static void Shot(const UObject* W, const FVector& O, const FVector& Dir, const FWeaponDef* D, float Scale, bool bEnergy);
	/** Once a frame, from the effect host. Dt is 0 while the game is paused. */
	static void Tick(UWorld* World, float Dt);
	/** Put every gun back in battery and forget it (a new match). */
	static void Clear(UWorld* World);

	/** How hard one shot of this gun kicks, 0.03..1: the same measure the cockpit uses for its recoil. */
	static float Kick(const FWeaponDef& D);
	/** How far that kick throws the gun back in its cradle (cm). Beams and flames do not move it. */
	static float TravelCm(float Kick, bool bRocket);
	/** How fast the buffer brings it forward again (1/s): light guns snap back, heavy ones settle. */
	static float ReturnRate(float Kick) { return FMath::Lerp(24.f, 6.f, FMath::Clamp(Kick, 0.f, 1.f)); }
	/** Has this kind of gun an action to hear: a breech that knocks back and a barrel that clacks home? */
	static bool HasAction(const FString& Kind, float Kick);
	/** How the clack of the barrel coming home is tuned: high for a light cannon, low for a siege gun. */
	static float ActionPitch(float Kick) { return FMath::Lerp(1.3f, 0.75f, FMath::Clamp(Kick, 0.f, 1.f)); }
	/** The spent case of one shot: length and diameter in metres, zero for guns that leave none. */
	static FVector2D CaseSize(const FWeaponDef& D);
	/** How strongly a barrel glows, 0..1, for a gun at this share of its heat limit: nothing below a third. */
	static float HeatGlow(float HeatFraction) { return FMath::SmoothStep(0.3f, 0.95f, HeatFraction); }
	/** The colour of that glow times its brightness: dull red, orange, then yellow. */
	static FLinearColor HotColor(float Glow);
	/** One frame of the slide. X is how far back the gun sits (cm); Push is above 0 while the shot still drives it. */
	static void Slide(float& X, float& Push, float Travel, float Return, float Dt);
	/** Local burnt-powder residue: a short cold shot leaves little; sustained fire builds a bounded dose. */
	static float PowderDose(float Previous, float Kick, float HeatFraction);
	/** Dose disperses with simulation time and reaches zero after a bounded cool-down. */
	static float CoolPowder(float Dose, float Dt);
};
