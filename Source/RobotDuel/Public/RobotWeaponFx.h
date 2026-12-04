// Signature effects for the tier II and III fusion guns: muzzle, flight, impact, blast and the damage each leaves.
//
// Every line of the fusion tree has its own physical story, so the effect follows it instead of a generic flash:
//   thermite   (Hellfire, Reaper)        a star-shaped rotary flash, hot brass, sparkling thermite tracers; hits splash
//                                        white-hot metal that drips and leaves glowing pock marks that cool
//   precision  (Typhoon)                 a muzzle brake throwing two torn side jets and kicking up dust; deep punctures with a hot rim, spall blown out of the far side
//   rotary     (Shredder)                a waterfall of brass, a long tongue of flame, a hail of sparks and chips
//   dragon     (Dragon's maw)            a fireball cone of burning slugs with smoke trails; hits splash burning fuel
//   inferno / phoenix                    a small blue pilot spark at the nozzle, burning gel that sticks and keeps burning;
//                                        the Phoenix's jet is white-hot at its core and drips fire on the ground
//   he         (Siege, Warhammer)        a heavy torn muzzle blast with a smoke ring and a dust skirt; the shell bursts on
//                                        the plate (fragments, a scorched crater on walls and ground)
//   rail       (Rail carbine, Mass driver, Starfall)  a corona of rays and sabot petals at the muzzle; an ionised
//                                        corkscrew along the slug's path and a vapour trail that hangs in the air;
//                                        an incandescent hole on armour with molten spray out of the far side; a long
//                                        torn gouge across the ground
//   plasma     (Plasma repeater)         a magnetic ring flash, bolts shedding ionised wisps; hits leave a glassy melt
//   fusion     (Fusion lance, Sun lance) a lens flare, a shimmering hot channel round the beam, a vapour plume where
//                                        it bites and a melt pool
//   storm      (Storm coil, Tempest)     branching lightning that re-strikes two or three times, corona at the
//                                        emitter, Lichtenberg burn figures on the ground and walls, arc pitting on armour
//   missile    (Hydra, Hunter-killer, Doomsday)  backblast smoke and dust, a white-hot motor, a thick lingering trail,
//                                        a shock ring and fragments on impact
//   artillery  (Thunder, Carpet, Earthshaker)    a ground-shaking muzzle blast; a column of earth and a shock ring
//
// Muzzle flashes are torn flame cards or thin rays, new in shape each shot and never a ball (RobotMuzzleFlash.h).
// The style comes from the gun's "fx" field in the data, the strength from its fusion tier (III is bigger).
// Everything is built from the effect host's particles (RobotFx.h), the scar keeper's decals (RobotScars.h) and
// melt scars, so it stays cheap and needs no new assets beyond the Lichtenberg decal texture (RobotScarArt.cpp).
#pragma once

#include "CoreMinimal.h"
#include "RobotDuelTypes.h"

class ARobotPawn;
struct FHitResult;

enum class ERobotGunFx : uint8 { None, Thermite, Precision, Rotary, Dragon, Inferno, Phoenix, HighExplosive, Rail, Plasma, Fusion, Storm, Missile, Artillery };

struct ROBOTDUEL_API FRobotWeaponFx
{
	static ERobotGunFx Style(const FWeaponDef& D);
	/** 1 for tier II, about 1.45 for tier III. */
	static float Power(const FWeaponDef& D);

	/** At the muzzle, every shot. True when it replaced the generic flash. */
	static bool Muzzle(const UObject* W, const FWeaponDef& D, const FVector& O, const FVector& Dir);
	/** Everything a shot shows at the muzzle (no sound): the gun's own flash, or the generic one of its kind; a held
	 *  beam's lens glow. A flame thrower draws its jet here too. */
	static void ShotLook(const UObject* W, const FWeaponDef& D, const FVector& O, const FVector& Dir);
	/** A travelling round of this gun, every frame. Timer is the round's own countdown. VelMs in m/s. */
	static void Trail(const UObject* W, const FWeaponDef& D, const FVector& Pos, const FVector& VelMs, float Dt, float& Timer);
	/** A hitscan shot (rail, arc, beam). True when it drew the shot itself (the generic beam is skipped). */
	static bool Hitscan(const UObject* W, const FWeaponDef& D, const FVector& O, const FVector& End, bool bHit, const FHitResult& Hit);
	/** A round strikes something: a robot (bRobot) or the world. Adds the gun's own spectacle and damage marks. */
	static void Impact(const UObject* W, const FWeaponDef& D, const FHitResult& Hit, const FVector& Dir, float Dmg, bool bRobot, bool bPerforated, bool bKnownMetal = false);
	/** After the gun's shell, rocket or bolt has exploded at Pos (the blast itself is drawn by FRobotFx::BlastAt). */
	static void Blast(const UObject* W, const FWeaponDef& D, const FVector& Pos, float RadiusM, const FVector& Normal, bool bGround);
};
