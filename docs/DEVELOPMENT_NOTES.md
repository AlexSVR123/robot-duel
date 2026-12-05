> Historical development notes. Some early instructions describe older builds. Start with the repository README for current setup.

# Robot Duel: Unreal Engine 5.8 port

This is the browser prototype (`robot-duel/index.html`) moved to an Unreal Engine 5.8 C++ project.
All game data and rules come from the prototype. Robots are still built at runtime from engine cubes and cylinders.
The arena, lighting, effects and UI use generated materials and textures (see *Graphics* below).

## First-time setup (Windows)

1. Install **Unreal Engine 5.8** from the Epic Games Launcher.
2. Install **Visual Studio 2022** with the workloads **Game development with C++** and **Desktop development with C++**.
   In the installer, under *Individual components*, also tick the Windows 10/11 SDK and *.NET Framework 4.8 SDK* if they are not ticked.
3. Right-click `RobotDuel.uproject` and pick **Generate Visual Studio project files**.
   (If that option is missing, open the Epic Games Launcher once, then try again.)
4. Double-click `RobotDuel.uproject`. Unreal asks to build the `RobotDuel` module: click **Yes**. The first build takes a few minutes.
   If it fails, open `RobotDuel.sln` in Visual Studio, build *Development Editor / Win64*, and send me the first errors from the Output window.
5. In the editor: **File > New Level > Empty Level**, then **File > Save Current Level As** and save it as `Content/Maps/Arena`.
   (The project is set to open this map. The game mode builds the arena, the lights and the robots itself, so the level can stay empty.)
6. Press **Play**. The main menu comes up over the arena: pick a mode (Fight the AI or Watch AI vs AI), a map (Arena or Large war map), both robots and the AI skill, then **Start**.

## Updating to a new version of these files

Close the editor, copy the new files over the old ones, then double-click `RobotDuel.uproject` and click **Yes** to rebuild.
The first start after this update also does two one-off jobs, so give it a few minutes:

* it builds the generated art into `Content/RobotDuel/Generated/V1` (the Output Log says "Robot Duel: generating arena and effect art");
* the new lighting settings (Lumen, virtual shadow maps) make Unreal compile its shaders again ("Compiling shaders" in the bottom right).

If the arena still looks plain grey, open the console (backtick key) in the editor and run `rd.GenerateArt`, then press Play again.

## Controls

| Key | Action |
| --- | --- |
| W / A / S / D | Arcade (default): move where the camera looks. W forward, A / D left / right, S back up; the legs turn toward that direction by themselves |
| Mouse | Turn the camera and aim; the torso twists toward the crosshair, and the legs follow when you look past the torso's twist range |
| Left / right mouse | Left / right arm guns |
| Space | Shoulder guns |
| F | Superpower |
| V | Cockpit view and back to the chase camera (also Settings > Pilot view) |
| C or mouse wheel button (hold) | In the cockpit: look around with the pilot's head. The guns stay where they point |
| B | Salvage war: open the shop at your base or a shop dome, or the hangar at base (Esc or Tab closes it) |
| Tab (hold) | Table of every pilot's place in the match so far (the results table) |
| M | Leave the match: asks first, as does **Leave match** in the settings |
| Esc (in a match) or O (anywhere) | Settings: brightness, gamma, contrast, glow, motion blur, quality, resolution, display mode, render scale, VSync, frame cap, HUD size, volume, controls scheme, mouse sensitivity, zoom levels |
| Enter | Rematch after the results |

Settings > Controls switches to **Classic (tank)** steering: W / S drive forward / reverse, A / D turn the legs, Q / E sidestep (legs that can strafe). The same screen has **Mouse sensitivity**. In both schemes the robot keeps its own turn rate and top speed: tracks turn slowly, hover pods quickly, and legs that can sidestep slide toward the new direction while they turn. A robot that has lost a leg still cannot move, only turn on the spot.

Main menu: mouse, or arrow keys to pick a row and left / right to change it, Enter to start.

Watching AI vs AI: **1** follows blue, **2** follows red, **3** (or **C** to cycle) goes back to the overview camera that frames both robots. The mouse turns the overview, the wheel zooms. **5** sits you in the cabin of the robot you follow (see **Spectator's seat** under Cockpit view); the same keys work after your robot is out, while you wait to respawn and while you watch online.

Console (press the backtick key, the one left of 1):

* `RdPresets` lists the 12 builds. `RdPlayer 8` gives you the Panther, `RdEnemy 2` sets the opponent (`-1` = random).
* `RdDifficulty easy|normal|hard`, `RdWatch` (AI vs AI), `RdDuel`, `RdWar` (play on the large war map), `RdArena` (back to the small arena), `RdRestart`, `RdMenu`, `RdUiScale 1.35` (menu and HUD size; 1 = the old small text).
* `rd.GenerateArt` (editor) builds the generated materials and textures if they are missing.

You can also set the presets, difficulty, mode or full custom loadouts on the game mode (World Settings, or a Blueprint child of `RobotDuelGameMode`).

## What is ported

| Prototype system | Unreal |
| --- | --- |
| All data: 9 frames, 5 leg types, reactors, armour kits, 36 guns incl. all 24 fusion recipes, 15 modules, 9 superpowers, grades, upgrade and MK rules, AI levels, presets, both maps, every Salvage war rule and price | `Content/Data/RobotDuelData.json`, loaded into typed structs (`RobotDuelTypes.h`) by `URobotDuelDataSubsystem` |
| `computeStats` (payload, load penalty, speed/accel/turn, grade multipliers, AP rounds, coolant, deflector) | `URobotDuelDataSubsystem::ComputeStats` |
| Fusion recipes, fusion cost, shop prices | `RecipeFor`, `FusionCost`, `WeaponPrice` |
| Damage model: armour vs pen with slope, ricochet chance and bounces, armour plates (front grid, cracks, break off, bleed, overflow, pierce-through), penetration, limb overflow to the core, cockpit and pilot bleed, crits, fires, reactive armour, splash with plates shielding parts, blast push and pilot jolt, rams, explosive barrels | `URobotCombatSubsystem` (`RobotCombat.cpp`) |
| Robot: parts, plates, legs damage slowing it, hull and torso twist, pitch, heat and overheat lock, salvos, spread by grade, ballistic drop compensation, recoil, guidance computer and guided missiles | `ARobotPawn` |
| Gun kinds: bullet, rocket, shell, rail, beam, flame, arc (chains), plasma, cluster bomblets, incendiary fused guns | `ARobotProjectile` and `URobotCombatSubsystem::Hitscan` |
| Superpowers: Hunter missile, Overdrive, Siege barrage, Afterburner dash (two charges), Fortress mode, Pounce, Adaptive camo, EMP pulse, Field repair, Spotter, Ground slam, Bulwark, Decoy (one per frame) | `ARobotPawn::UseSuper` / `SlamLand`; recharge, charges and action credit in `RobotSuperClock.h` (`rules.superCharge`); the Bulwark wall and the Decoy copy are actors in `RobotSuperActors.h` (walls are traced by hand in `URobotCombatSubsystem::FirstHit`) |
| Tactical AI: target-zone choice, aim error and lead, heal / kite / flank / rush / hold, line of sight, hiding behind pillars, sliding round cover, unsticking, heat discipline, super use, plus hooks for war goals and group attacks | `ARobotAIController` |
| Arena and war map layout, crates, barrels, shops, earning rings, bases | `ARobotArena` |
| Main menu (mode, both robots, AI skill for each side), battle HUD, results and credits | `ARobotDuelHUD`, `ARobotDuelGameMode`, `ARobotPlayerController` |
| AI vs AI spectator camera | `ARobotDuelGameMode::UpdateSpectator` |
| Salvage war: income rings and centre control, damage income, two shops (guns for any slot with sell-back, passive modules, MK upgrades, fusing, full repair), safe shop domes, supply drops, salvage from fallen guns and limbs plus scrap piles (3 pieces = +1 MK, up to MK6), free base repair, base hangar with 10 hireable AI robots, kills with bounties, respawns, kill target and timer (the menu's Rounds row picks 3 to 1,000 kills to win with progressively larger steps: 3, 5, 8, 10, 15, 20, 30, 50, 75, 100, 150, 200, 300, 500, 750, 1,000; the time limit scales with it) | `ARobotWar` (`RobotWar.h/.cpp`) |
| Active modules: repair, patch, gun, laser, rocket and kamikaze drones (they can be shot down; blasts, arc bolts and point defence hurt them), energy shield (soaks hits before the armour, lasers and rails partly burn through, flames pass, heats the reactor, collapses and reboots), smoke launcher (shots into or out of the screen scatter 3.5x, the AI aims worse at a robot inside it, lasers lose power in it), point defence (shoots down rockets, shells and drones) | `URobotModuleComponent`, `ARobotDrone`, `URobotModulesSubsystem` (`RobotModules.h/.cpp`) |
| Perks: battle-start pick of 1 of 3 modules at MK2 (or +30% pilot health), a war perk round every 2 minutes (MK1, MK2, MK3, kept through respawns, skip = credits) | `RobotPerks.cpp` (game mode), `ARobotWar::BeginWarPerk`, `ARobotPawn::AddPerk` |
| War AI: farm the centre, shopping plan aiming for a fusion pair, retreat to repair, grab drops and salvage, save up and hire when behind; hired robots fight as a squad (rush, gather, push, focus fire, escort the player) | `ARobotWarAI` (`RobotWarAI.h/.cpp`) plus `ARobotWar::SquadTick` |

## Not ported yet (next steps)

1. **Garage**: building a robot, item grades and upgrades, saving credits (a `USaveGame`). For now pick presets or set loadouts on the game mode.
2. **Flying a drone yourself** (the prototype's T key) and the AI deliberately shooting at enemy drones (point defence, splash and arc bolts already hit them).
3. Robot models: drones, the shield bubble and the point-defence tracer are drawn on their own; the robot meshes have no drone docks or turret yet.

## Craters, scorch and breaking concrete

- **Blast marks** are decals, so they work on any surface: the floor, concrete blocks, walls and houses. A ground hit leaves a crater: a dark pit with a raised, broken lip, lit by a normal map. Lumps of earth lie around it. A hit on a wall leaves a chipped hollow, and lumps of concrete fall at the foot of the wall.
- **The soot follows the shot.** A round coming straight down leaves a round soot mark with ragged rays. A shallow hit stretches the soot along the flight and pushes it forward, and a skimming round adds a long smear past the blast. The crater gets longer too.
- **Lingering fires.** Incendiary blasts always leave fires; big blasts on the ground often do, and walls sometimes. The flames die down over several seconds and flicker light onto the ground. Then the spot smoulders, with glowing embers and a thinning column of smoke. Marks fade after about two minutes, and the oldest are recycled.
- **Chipped concrete.** Bullets and shells chip the walls and blocks they hit. Each hit leaves a small chipped hollow and throws off grey chips, and heavier rounds drop a lump at the foot of the wall.
- **Breaking blocks.** Concrete pillars, low walls, advertising columns and the fountain have hit points. Every quarter of damage knocks the top off: the block gets lower, and the broken slab tumbles away as physics chunks, with dust and a crack. A block is never knocked lower than a stump. Blasts damage nearby blocks too. Everything is restored when a new match starts.
- The decal material and textures (M_RD_Scar, T_ScarCrater, T_ScarCraterN, T_ScarBurn, T_ScarStreak) are generated by the editor the first time it opens the project, next to the other generated art. If they are missing, the old flat burn marks are used.

## Cutting laser (continuous beam)

`cwLaser` ("Cutting laser", data flag `bHold`) holds its beam on while the trigger is down instead of firing pulses. It
is redrawn 15 times a second and each tick deals a small share of damage. Keeping it on one spot (within about 35 cm,
measured in the struck part's own space so tracking a moving robot still counts) heats the spot: damage ramps up to
`holdMax` (3x) over `holdTime` (1.8 s), and armour penetration rises up to 2.2x. Moving off the spot drains most of the
heat. The gun has its own heat store (`localHeatCapacity` 46, `localCoolingRate` 5), good for about 7 s of continuous fire.
Damage numbers are shown as one running total every 0.4 s instead of per tick. The gun heats itself as it fires (the
HUD's gun heat bar): every energy gun's emitter glows dull red, orange, then white-hot with its heat; a hot cutter loses
up to 35% power and its beam spreads (thermal lensing); at 85% it warns "Overheating"; at 100% it locks and vents
steam. Like every gun, once it locks it stays locked until it has cooled to `rules.overheatResume` (35%) of its store
(see "Heat and weapon loss you can read at a distance" below), so holding it at its limit costs a real pause.

At the spot (RobotLaser.cpp, `HeldSpotFx`): a white-hot point and a glowing pool; droplets of melt blown out of the pool
that arc down under gravity; melt running down walls; a light local smoke plume that leaves along the surface normal,
tipped a little back toward the gun, then rises; flickers of flame from burning coatings once the spot is hot; a small
orange light. The plume also dims the beam slightly through the atmosphere model, like real plume shielding.

Scars (ARobotScars::AddMelt, decal M_RD_Melt from RobotScarArt.cpp, generated on first editor run):
- On armour, the decal is attached to the struck part and rides with it. It shows a pool of bare rippled metal, a raised
  beaded rim and heat-tint rings (straw, bronze, purple, blue, oxide).
- It glows orange while hot (`Glow` parameter) and cools over about 3 s. Holding on it again widens it and reheats it.
- A slanted beam stretches it into an oval along the beam's line.
- On concrete it is a dark glassy fused patch with soot above it, and it slowly wears down breakable blocks.

Where to find it: the "Cutter" duel preset (cutting laser + autocannon), the war shop (850), and the war hangar offers.

## Heat and weapon loss you can read at a distance

Issue #80: what another robot's gun heat and a lost gun look like from 20 to 60 m (`RobotHeatCues.cpp`, the events in
`RobotHeatCue.h`).

- **A heat lock is a latch (issue #121).** The shot that leaves no room in a gun's store for its next pulse locks
  the gun (`bHeatLatched`), and it stays locked until it has cooled to `rules.overheatResume` (35%) of the store, not
  just by one pulse: a pulse laser fired until it locks waits about 5.8 s, an autocannon about 6 s. The core does the
  same: once no gun it feeds can fit its next shot (or it is full), it is OVERHEAT and every gun that costs core heat
  waits until the core is down to 35% of its cap (`RobotWeaponHeatBudget::CoreRoom`, `ReleaseCore`). A gun whose
  store holds barely more than one pulse unlocks when its next shot fits, latch or not. Veteran and Ace pilots never
  take the shot that would latch a gun or the core (`ARobotAIController::WeaponHeatOk`, their heat limit below 1);
  Rookies, and the tactical stand's wasteful anchor, do. The target panel's OVERHEAT and the cues below show the
  window. Before #121 a lock was a throttle: the gun unlocked as soon as one pulse fitted and held at its limit only
  fired slower (an autocannon every 0.64 s instead of 0.42, a pulse laser every 1.12 s instead of 0.31), so baiting an
  enemy into overheating gave nothing; `rules.overheatResume 0` brings that back. Online, the lock bit each gun
  already sends is read as the latch on the other machines; nothing new is sent.
- **Hot:** the barrel glow follows heat from half heat up (`FRobotHeatCue::ReadGlow`), on top of the grey smoke a
  gun gives off above 75%. A thin wisp of steam as it passes 85%.
- **Locked:** white steam jets out of both sides of the barrel and up, with a hiss (`ERobotCabinShot::Vent`), once
  when the gun reaches its limit. It keeps trailing steam while it stays locked, so a held trigger gives one vent, not one
  per shot. A core that overheats (every gun locked)
  vents the same way from the back of the torso, louder and lower.
- **Ready:** once a gun has stayed unlocked a little longer than its own shot interval (at least 0.45 s,
  `FRobotHeatCue::ReadyDelay`), a green flash at the muzzle and a two-note chirp. A gun whose heat store holds
  less than two pulses (guided missile, heavy plasma cannon, heavy mortar, mass driver, thunder mortar,
  earthshaker) locks after every shot as its normal cadence and shows none of this.
- **A lost gun:** the empty mount throws sparks and a little smoke for the rest of the fight, so the missing side
  reads from any angle. The attacker gets a notice under the crosshair for 2.8 s: "MAIN GUN DESTROYED", "ARM AND
  GUN DESTROYED" or "GUN DESTROYED", with the robot and what it lost (`RobotLossFeedback.h`). The main gun is the
  one with the highest damage rate (`ARobotPawn::MainGunIndex`).
- **Online:** every machine draws the cues from the heat it already has (`FRobotNetHealth` carries each gun's heat
  and lock and the core's heat and overheat), so nothing new is sent. The server sends the notice to the attacking
  player (`ClientPartLost`).
- **Cost:** cues are drawn only for robots within 150 m of the camera. The steam goes through the shared particle
  pool (1,100 particles) and the sounds through the local cabin voices (at most 6 at once).

Switches and tools:

- `rd.HeatCues 0` turns the cues off (as before: the old lock smoke and sparks come back).
- `rules.targetPanel` in the data (default `"full"`, as before) and `rd.TargetPanel` (-1 the data, 0 cues only,
  1 full) choose what the target panel shows about an enemy. `"cues"` hides its core heat bar and percentage, its
  guns' heat bars and percentages, its pilot's health and the weakest-part readout: its steam and glowing guns are
  what you go by. Your own robot, allies and a spectator's view always show everything.
- `rd.AI.DisarmPlan`: what an AI pilot does after losing its main gun (see `docs/AI.md`).
- `rd.HeatLossReview [heat] [loss] [disarm] [perf] [capture] [quit]` makes the evidence and writes it to
  `Saved/HeatLossReview`: an autocannon and a pulse laser from 20, 40 and 60 m, cold, hot, locked and ready; the
  Skirmisher (Scout), Line holder (Brawler) and Siege tank (Juggernaut) from the front, the side and the rear before
  and after losing the right arm, with the attacker's notice; AI pilots after losing their main gun with
  `rd.AI.DisarmPlan` 1 and 0, with where every robot is each half second (`disarm.tsv`); 3v3 frame time with
  `rd.HeatCues` 1 and 0 in turn every 6 s for a minute, seen from one fixed camera over the whole arena, every part
  and pilot with fifty times its hit points so that
  all six robots fight, heat up and vent to the end (`perf.tsv`, with the CPU time of the cue code itself, which a
  frame-time difference in a busy match cannot show; `perf_segments.tsv` has each 6 s stretch, so the spread between
  stretches with the same setting shows the noise). In the guard case the ally holds its ground. It checks what it shows
  (`checks.txt`). Run it in a rendered game, not with `-nullrhi`, for the pictures and the GPU time.
- Tests: `RobotDuel.Readability.HeatCue`, `RobotDuel.Readability.HeatCueOnRealGuns` (the real heat code with the
  trigger held, for every gun), `RobotDuel.AI.DisarmedPlan`, `RobotDuel.HUD.TargetPanelSetting`.

## Zone crits and the rematch with a build change

Issue #82, both behind switches that ship off, so the game plays as before until they are turned on.

**Crits by zone** (`RobotCritZones.h`; `rules.critMode`, default `"random"`; `rd.CritMode` -1 the data, 0 random,
1 zone). The four effects and their numbers do not change (`rules.crits`: reactor breach cools 30% slower, gyro damage
turns 30% slower, ammo cook-off does 35 core damage, cockpit jolt does 5 to the pilot); only what sets them off does.

- **Random (default, as before):** a hit that leaves the core below `critBelowCore` (60%) rolls `critChance` (8%), and
  the effect is drawn at random. The random stream is used exactly as before, and the log line is "Name: Reactor breach".
- **Zone:** no roll. A direct hit that reaches a weak zone sets off that zone's effect every time, when the part it hit
  is below `critBelowCore` of its own HP after the hit:

  | zone | what counts | effect |
  |---|---|---|
  | rear hull | the core, hit by a round travelling within 60 degrees of the way the torso faces | reactor breach |
  | leg | a leg, track or lift pod | gyro damaged |
  | ammo feed | a gun that fires rounds (not a laser, plasma or arc gun), or the arm that carries one | ammo cook-off |
  | cockpit | the cockpit | cockpit jolt |

  "Reaches" means the round met the part itself or pierced the plate in front of it. Splash, fire, rams and limb
  overflow never set off a zone crit, and each effect comes at most once per robot and life. The victim's log says
  "Name: Reactor breach (rear hull hit)", and the attacker gets a CRITICAL HIT notice under the weapon-loss notice for
  2.8 s naming the robot, the effect and the zone (`FRobotLossFeedback::ReportCrit`, `ClientCritDealt` online).
- **AI:** in zone mode the AI's choice of part to aim at (`ARobotAIController::PickZone`) favours a weak zone whose
  part is already below the line and whose effect the target has not had: the ammo feed most, then a leg, the
  cockpit, and the rear hull when it is behind the target. In random mode its choice is as before.
- **Online:** crits are decided on the host only, as before, so the host's mode is in force for both players; the log
  line travels as it always has and the notice goes to the attacking client.
- `critChance` does nothing in zone mode. The tactical stand's override `rules.critChance = 0` therefore keeps crits
  out of its episodes only in random mode: run the stand with `rd.CritMode` at -1 or 0 (docs/TACTICS.md).

**Rematch with a build change** (`RobotRematch.cpp`, `RobotLossCause.h`; `rules.bRematchBuild`, default false;
`rd.RematchBuild` -1 the data, 0 off, 1 on).

- On the results screen of an offline duel against the AI (a test duel too), the row "Rematch robot" picks another
  robot for the rematch with Left/Right or the arrow buttons; the name turns amber when it differs from the robot just
  played. Enter (Rematch) then plays the same opponent at the same level on the same map and arena layout. The
  rematch is the ordinary one: both robots are built anew, so HP, plates, heat, crits, the match facts and the
  reward start at zero and the pilot's input is neutral. In a normal duel the pick is the next preset; in a test duel,
  the next kit robot. It is not offered in a Salvage war, a team battle, a contract, training, with custom loadouts,
  or online: the online host's results screen says that the robot change is offline only, as each player picks a
  robot in the lobby.
- When the player at this PC loses, one line under the end reason names the main cause, picked by priority from facts
  the robot keeps during the match (`ARobotPawn::Facts`): every gun it still had locked by heat when it went out;
  the cockpit broken open and then the pilot knocked out; the main gun lost; immobilised; overheated three times or
  more; the first crit it took; otherwise "Out-damaged: dealt 340, took 610". Times are match time ("Main gun lost at
  0:42"). Both the line and the robot row are English in code and translated by `ru.json`.

Evidence and tests:

- `RobotDuel.Combat.CritZones`: the switch, the shipped defaults and numbers, every zone and effect, reach, the line,
  once per effect, the rear arc, and random mode giving the old answer with the roll drawn only below the line.
- `RobotDuel.Results.LossCause`: each cause and the priority between them, the clock, and the Russian lines.
- `rd.CritRematchReview [capture] [quit]`, from the command line (it refuses to run otherwise, so its duels never pay
  experience into a profile): zone crits through real hits on a real robot's parts and plates, random crits as before,
  four lost duels that each end on a different cause (main gun, immobilised, a zone crit, the damage race) with the
  results screen captured, a robot change and the rematch it starts checked for a clean start against the same
  opponent. It writes `Saved/CritRematchReview/checks.txt` and, with `capture`, the pictures. Run it in a rendered
  game, not with `-nullrhi`, for the pictures.

## City park map

The third map card, *City park war*, is a Salvage war in a sunny city park (console: `RdCity`). It works for both modes, *Fight the AI* and *Watch AI vs AI*.
- **Main road** across the middle, between the bases: the best income in the game (20 credits/s, the yard's core ring pays 16). It is wide open and swept by fire from both sides. The only cover is the parked cars along the curbs and two cars dumped across the lanes. A thin gold glow marks where the paying strip ends. The shops stand on small squares at both ends of the road.
- **Pavements** (9/s): trees, street lamps, benches, a bus stop and advertising columns that give full cover.
- **Courtyards** behind the houses (4/s): a playground, a fountain square with a car park, bins with gas bottles (explosive barrels), and a fenced sports court. Hedges and low fences give cover too.
- A row of houses on each side, with alleys and zebra crossings out to the road, and a home square round each base. The two halves are the same map turned round the centre.
- The AI farms along the road instead of the centre ring. The minimap shows the strips and the house footprints.
- Everything is built in code from engine shapes (Source/RobotDuel/Private/RobotCity.cpp), like the other maps, and can be replaced with a hand-made level later.

## Gear and MK levels

Every gun has a grade (Common, Uncommon, Rare, Epic, Legendary: more damage and HP, less weight) and an upgrade level shown as MK1-MK6. Modules have MK1-MK3. The robot panel shows each gun's grade colour and MK, and a line with every module's MK.
- **Duels**: the menu rows *Your gear* and *Enemy gear* set the grade and level of everything on each robot (Common +0 up to Legendary +5, modules MK1-MK3). They stand in for the prototype's garage, where you bought upgrades with credits, until the garage is ported.
- Each MK level adds +4% damage and HP. Low-damage guns (base DPS 45 or less: salvage MG, mortar, cluster launcher, arc projector, guided missile, heavy mortar, grenade launcher, railgun, cutting laser, firebomb launcher, pulse laser) gain +10% damage per MK instead (`upgrades.lowDps` / `lowDpsPerLevel` in the data).
- **Salvage war**: guns and limbs go up one MK for every 3 matching salvage pieces, and modules are upgraded in the shop (MK2, MK3 buttons).

## Weapon fusion

Two hand guns that match a recipe are rebuilt into a matched pair of a stronger gun. For example, Machine gun + Flamethrower gives an Incendiary MG. A fused gun shows FUSION next to its name in the robot panel.
- **Duels**: the *Your fusion* and *Enemy fusion* menu rows set each side. *Auto* (the default) uses the hand guns' own recipe. If there is none, it keeps one hand gun and swaps its partner for a matching one, and skips any recipe that would overload the robot. You can also pick any of the 24 recipes directly, or turn fusion off.
- **Salvage war**: the shop shows *Fuse* when your two hand guns match a recipe. The AI plans its purchases around a fusion pair most of the time.

| Hand guns | Fused pair |
|---|---|
| Machine gun + Flamethrower | Incendiary MG |
| Heavy machine gun + Flamethrower | Incendiary HMG |
| Scatter cannon + Flamethrower | Dragon's breath |
| Flamethrower + Flamethrower | Napalm projector |
| Pulse laser + Flamethrower | Light plasma gun |
| Pulse laser + Arc projector | Heavy plasma cannon |
| Pulse laser + Railgun | Heavy plasma cannon |
| Pulse laser + Pulse laser | Beam lance |
| Arc projector + Arc projector | Tesla cannon |
| Needle gun + Arc projector | Coilgun |
| Needle gun + Needle gun | Flechette rifle |
| Rotary cannon + Rotary cannon | Vulcan cannon |
| Rotary cannon + Machine gun | Vulcan cannon |
| Machine gun + Machine gun | Storm MG |
| Autocannon + Heavy machine gun | Battle cannon |
| Autocannon + Autocannon | Twin-feed autocannon |
| Mortar + Grenade launcher | Heavy mortar |
| Mortar + Mortar | Heavy mortar |
| Grenade launcher + Grenade launcher | Cluster launcher |
| Grenade launcher + Flamethrower | Firebomb launcher |
| Rocket pod + Rocket pod | Rocket storm |
| Rocket pod + Guided missile | Swarm missiles |
| Railgun + Railgun | Gauss cannon |
| Scatter cannon + Scatter cannon | Breacher shotgun |

## Losing a leg

Destroying either leg (or one track, or one lift pod) immobilises the robot: it cannot drive, strafe, dash or pounce.
It can still pivot slowly on the spot (track 35%, pod 30%, leg 22% of its turn rate; 10% with both gone), twist its
torso and fire every gun. A damaged but working leg still slows it as before (`rules.legDamagedMin`);
`legDestroyed` / `legsBothDestroyed` are no longer used. The AI stops trying to move and turns its hull to keep the
enemy in its guns' arc.

## Village war map: Alesino in autumn

The fourth map card (or the `RdVillage` / `rd.Alesino` console commands) is the agro-town Alesino (Smolevichi district, Minsk region) in mid October, after rain, under a low sun. The rules, the paying zones, the shops, the modes and the capture points are the Village's own; the place, the art, the wind and the cars and poles are new. The map is code: `RobotVillage.cpp` (the village), `RobotVillageLayout.h/.inl` (the plan), `RobotVillageGround.cpp` (terrain and roads), `RobotAutumnScenery.cpp` (trees, grass, litter, light), `RobotAutumnWind.*` (the wind and the flying leaves), `RobotArenaProps.cpp` (cars, poles, wires).

- **Layout, true scale:** `Tools/Alesino/layout.py` is the single source. The satellite picture is fitted to OpenStreetMap geometry by eleven control points (0.3045 m per pixel, worst residual 3.5 m) and written to `RobotVillageLayout.inl`; `python -I Tools/Alesino/layout.py overlay ContentSource/Alesino/reference-alesino-satellite.png ContentSource/Alesino/alesino-osm-extract.json` also draws the plan over the picture (`Saved/AlesinoReview/plan`). x runs up Ulitsa Tsentralnaya to the north-west, z across it to the south-west. The first Village had x the other way and was a mirror image of its picture (a map point (x, z) stands at Unreal (z, x), which turns the other way round); that is fixed. On the map: Tsentralnaya (180 m between its junctions, the paying strip), the Raduzhnaya turning loop (blue base), Ozyornaya, the church plot with its fire pond, the fenced greenhouse farm and the service lane (red base), 18 houses inside the 105 m ring and 25 more beyond it as scenery.
- **Adapted for play** (the picture's own blur is two to three metres): the shop pads stand 5.5 m further in than the street's ends so that no kiosk stands on a road; the service lane is drawn up to 4.2 m further from the long tunnels, so the widest chassis (4.7 m) walks it without touching them; poles traced on the carriageway are stepped onto the verge and none stands before the church steps; trees and props keep off the bases and the shop pads. Sides of buildings the pictures do not show are plausible, not surveyed.
- **Church of the Nativity of Christ:** modelled from the photograph (red brick on a plinth, round gables with fan lights and brick arches, dentil cornice, blue roof and drum, gilded onion domes and crosses, arched windows with light surrounds, steps under a dark wrought-iron canopy). Its walls are breakable panels like a house's.
- **Houses:** six families from one kit of metre-true pieces (`Tools/Alesino/make_kit.py`): agro-town cottages, brick houses, old log and boarded houses, sheds, garages, the big brick house. Roofs have thickness, gables, eaves, soffits, ridge caps, gutters and chimneys; walls have plinths, porches, recessed windows with frames, glass and curtains. A wall panel breaks in steps to a ragged stub, then to a hole; when a third of the walls are gone the roof comes down in pieces. Nothing is left hanging and nothing invisible stays in the way.
- **Greenhouses:** arched tunnels with ribs, purlins, end walls with doors and a milky cover you can see the frame through. Robots flatten them, shots tear them.
- **Ground and roads:** flat farmland with gentle swells on a 1 m grid; grass that is still green in the open, dry and trodden by the yards, mud and wet soil in the hollows. Roads have ragged edges, verge dirt, ruts, puddles where the ground is low and leaf litter where the wind leaves it: downwind of the crowns, in the lee of houses, along fences.
- **Trees:** birch, maple, lime, oak, apple and shrubs with real trunks and branch skeletons and three LODs (`make_trees.py`); each stands at its own stage of October, from green to bare. Fire shakes leaves off a crown and bares it; a new match puts them back.
- **One wind** (`ARobotAutumnWind`): a steady 2 to 4 m/s from the west-south-west and gusts of 6 to 9 m/s that last 3 to 7 s and come 15 to 35 s apart. A gust is a front crossing the map at 12 m/s, so trees, grass, puddles and loose leaves at one place answer it together, later than those upwind, and less in the lee of a house. Leaves in the air are a pool of 16 Niagara emitters moved round the camera (crowns that still carry leaves, ground where they lie thick, bursts from shells, blasts and robots' feet): a few hundred mesh leaves at most, no actor, no physics body, no trace per leaf; an emitter's leaves live only as long as their way downwind is clear of buildings. Sounds (wind, gust, rustle, dry leaves, a creaking branch) are placed in the world. The gusts are a pure function of the match's replicated time, so every machine is in the same gust and a late guest too; pause stops the wind, the materials and the leaves together and slow motion slows them together (`rd.AlesinoTime`). The wind never touches ballistics or movement.
- **Cars and poles never stand in the way:** each is one mesh of object type WorldDynamic that ignores every channel but Visibility. Robots, the camera boom, physics rubble and the AI's probes pass through; shots, sight lines and blasts meet them. None is in Blocks, Footprints or Pillars. A robot that walks onto a car crumples it to a wreck it drives over; a pole goes over away from the robot and its three wires drop and lie on the ground. Fire does the same in steps. The state is a breakable's stage: it reaches clients as the usual break event, a late guest reads it from `ARobotNetGameState::BreakStages` (a pole's last stage also says which way it fell), and a new match stands everything up again.
- **Soft cover:** fences and greenhouses block sight but are flattened when a robot drives through them.
- **Zones:** the main road pays the most income (20), the roadside strip pays 9 and the yards pay 4. Shops sit near the two ends of the road.
- **Restart:** every house, roof, fence, car and pole is rebuilt for each match, and the trees get their leaves back.
- **Light:** a low sun from the south-west (21 degrees up), cool sky light, broken cloud, thin non-volumetric haze, modest bloom.
- **Art** (all made by the scripts in `Tools/Alesino` or CC0 from Poly Haven; `Content/Alesino/LICENSES.md` lists every source): `download_alesino.py` (textures, md5-checked), `make_kit.py`, `make_church.py`, `make_trees.py`, `make_foliage_tex.py`, `make_sounds.py`; meshes are imported by the game (`-ExecCmds="rd.AlesinoImport quit"`), textures and materials by `UnrealEditor-Cmd.exe RobotDuel.uproject -run=pythonscript -script=Tools/Alesino/import_alesino.py` (`ALESINO_STEPS=materials` rebuilds only the materials, `add` imports new texture sets first), the leaf system by `rd.AlesinoFx quit`. `/Game/Alesino` is in `DirectoriesToAlwaysCook`.
- **Checks** (development builds; results in `Saved/AlesinoReview`): `rd.AlesinoDrive [quick] [quit]` drives every chassis straight through a car and a pole, both ways, whole and wrecked, as the player's robot and under the AI, checks every car and pole against the contract and walks each chassis along the roads, the bases and the shop pads (`drive.txt`); `rd.AlesinoNet server | client [late]` does it across three processes with the wind (`net.txt`); `rd.AlesinoBattle [3v3] [quit]` watches a full-AI battle by numbers; `rd.AlesinoTime` checks pause and slow motion; `rd.AlesinoShots`, `rd.AlesinoBench` and `rd.AlesinoFilm` (run with `-deterministicaudio -usefixedtimestep -fps=30`, then `Tools/Alesino/make_film.py` and `film_to_mp4.ps1`) make the pictures, the numbers and the film with sound; `rd.AlesinoWind calm|gust|auto` holds the wind.
- **Terrain under it** (`RobotVillageGround.cpp`): no hills, as the place has none. The street, the shop pads and the bases stay level; the church stands on a low mound; the pond is cut into the ground. The mesh is 1 m fine inside the ring and its chunks have collision. Robots ride the surface through `FRobotGround::Z`, and the AI's 2D steering is unchanged.
- **Reaction of the trees** (`RobotVillageScenery.cpp`, as before): each crown is a spring; a shell or rocket flying past pushes it away from its path and it sways back; a blast throws it back, shakes leaves off and bares it.
- **Hooks in shared files:** the arena, pawn, projectile, weapon-fx and fx code ask `FRobotGround` for the ground height, and passing rounds and blasts reach the trees. `ARobotArena` breakables carry what the Alesino kit needs (the stub a panel is swapped for, the mesh its rubble uses, a car or a pole instead of concrete, the footprint a robot must step on to flatten it). `ProceduralMeshComponent` is enabled in the `.uproject` and `Build.cs`. Without `/Game/Alesino` the map is bare ground and the log says so.

## Modules and perks

- **Drones** fly round their robot. Repair drones heal the most damaged part or plate with a beam from a limited pool. Patch drones land on the part and weld it. Gun, laser and rocket drones join in when the enemy is within their range and circle it while they shoot. Kamikaze drones are launched one at a time when the enemy is within 24 m and home in on its core. Every drone has its own health, and point defence, blasts, arc bolts and ordinary shots can bring it down. In a Salvage war, each drone you shoot down pays a bounty.
- **Energy shield**: a bubble round the robot. Bullets, rockets, shells and blasts hit the field first, then it recharges after a short delay. Lasers (35%) and railguns (55%) partly burn through. Flames pass straight through. Damage the field soaks heats the reactor. When the field runs out it collapses and reboots at half strength. The HUD panel shows a shield bar.
  - **Look** (`RobotShieldField.h/.cpp`): a faint light-blue honeycomb shell of 1002 cells (a Goldberg sphere built at runtime, no asset), drawn by the generated material `M_RD_ShieldFieldV2`. Idle it shows only thin cell edges up close and a soft rim; past 15 m it fades, so from afar it is hard to tell whether a robot has a field at all. A hit lights the struck cell and its neighbours brighter and bluer, flashes their outlines, sends a ring of lit edges across the field and dents the shell a few centimetres (the shell moves; there is no screen-space refraction, which made the bubble a glass ball holding a shrunken copy of the scene). There are no sparks: nothing metal was hit. A hitscan shot the field soaks whole is drawn to the field, not to the armour. Online clients get each hit as a `ShieldHit` event and stop their copies of rounds at the field.
  - **Own rounds** go out through the field. Like a synchroniser timing a gun through a propeller, the field opens the one cell in front of the muzzle for about 0.1 s (dark inside a bright frame); a burst holds it open. Nothing gets in through it.
  - `rd.ShieldField 0` brings back the old glowing ellipsoid (also used until the generated material exists). `rd.ShieldReview [capture] [quit]` checks real machine gun rounds against the field (no sparks or chips, it lights up, armour untouched, the window opens for its own round) and photographs the old and new look to `Saved/ShieldReview`; the automation test `RobotDuel.Fx.ShieldField` checks the cells and the hit bookkeeping.
- **Smoke launcher** pops a screen when the core is dropping fast or the robot is badly hurt with the enemy close.
- **Point defence** shoots at the nearest enemy rocket, shell or drone in range.
- **Perks**: at the start of a duel you get three cards. Click one or press 1, 2 or 3 within 5 seconds, and the countdown waits for you. If you don't pick, your pilot starts with +30% health. In a Salvage war a perk round comes every 2 minutes, and the fight goes on while you pick. If you skip, you get credits instead.

## Settings

The **Settings** screen opens with the button on the main menu, with O at any time, or with Esc during a match. Opening it pauses your own match; AI vs AI keeps running so you can see the effect. Every change applies at once and is saved to `Saved/Config/Windows/GameUserSettings.ini`, so it is restored the next time you start (`FRobotVideo` in `RobotVideoSettings.h/.cpp`).

- **Picture**: brightness (exposure in stops), gamma, contrast, glow (bloom) and motion blur. These sit in their own top-priority post-process volume, so they work on top of the arena's look. A grey ramp helps you set brightness and gamma. The defaults start slightly darker than before (brightness -0.5, gamma 0.92).
- **Display**: overall graphics quality (Low to Cinematic), resolution, display mode, render scale, VSync and a frame rate cap. Resolution and display mode only take effect in the standalone game, because the editor's play window keeps its own size.
- **Interface and sound**: HUD and text size, and master volume.
- **Defaults** resets everything except your resolution and display mode.

## Sound

All game sound is synthesized by `Tools/make_sounds.py` into `Content/Audio/*.wav` (207 files, including the shield, drone, smoke-launcher and point-defence sounds) and played by `FRobotSound` (`RobotSound.h/.cpp`). There's no import step, because the game reads the .wav files at runtime.

- **Guns**: 13 families (MG, minigun, HMG, cannon, shotgun, rocket, mortar, grenade, rail, laser, flame, arc, plasma). Each has 6 MK tones: every MK is deeper, heavier and has a longer echo. From MK3 a bigger metal report is added, and from MK5 a sub-bass shove.
- **Rockets** carry a smooth flight whoosh that follows them and fades when they hit.
- **Impacts** depend on what was hit. Robots and barrels ring like metal, walls and rocks crack like concrete with debris, and level ground thuds like earth. Glancing hits whine off as ricochets.
- **Explosions** are chosen by what went off before how big it was (`FRobotSound::BlastSound`; `URobotCombatSubsystem::Explode` takes the gun family). A grenade is a hard, bright crack with fragments whirring off (`expl_grenade`); a rocket is a deep shove with a burning propellant "whoomp" and a rolling tail (`expl_rocket`); plasma has no explosive crack at all: an electric snap, a pressure "thoom", a falling ionised whine and boiling-metal hiss (`expl_plasma`, and `expl_plasmaheavy` for the heavy cannon). Mortars, barrels and drones size by radius (small, medium, large); fire blasts keep their own. Destroyed parts and destroyed robots get their own heavy layers.
- **The Cutter** (held beams: `cwLaser`, `twinCutter`) has a continuous sound instead of a repeated report (`FRobotSound::Beam`): `cutter_start` when the emitter strikes, the `cutter_hum` loop at the muzzle, the `cutter_burn` loop (arc-welding fry, boiling melt, vapour hiss, spatter) where the beam sits, louder and higher as the spot heats through, and `cutter_stop` when it powers down. Online the server sends a `SndBeam` event with each shot and every client keeps its own loops; the firing robot's client runs its own and estimates the heat from how still the spot stays. The mix numbers are mirrored by `class Mix` in `Tools/make_beam_sounds.py`, which also renders listening demos (`python3 Tools/make_beam_sounds.py preview <dir> [old Content/Audio]`).
- **Footsteps** (`RobotTread.h/.cpp`, clips from `Tools/make_step_sounds.py`) are played in layers, so every build sounds like its own weight, legs and frame:
  - `leg_servo_<legs>`: the actuator carrying the leg through its swing, pitched by how quick the swing is;
  - `step_mech_<legs>`: the foot landing in stages (heel or claw, sole, toe plates) and its damper compressing and letting go. Walker, strider and feline legs each have their own;
  - `step_<ground>_<l|m|h>`: what the ground answers. Hard (asphalt, concrete, rock, ice), soil, snow and metal decks sound different, and a light (under 38 t), middle (under 60 t) or heavy machine uses its own bank.
  Weight sets how loud, how low and how far each layer carries (20 t to 90 t); each frame also retunes all layers by up to 6 percent (`FRobotTreadMix::Voice`), so two builds of the same weight still differ. A quick patter is quieter per step than a slow tread. The mix numbers live in `FRobotTreadMix` and are mirrored by `class Mix` in the Python tool, which renders listening demos with `python3 Tools/make_step_sounds.py preview <dir>`.
- **Reactor hum**: each robot carries a quiet looping electrical hum (`hum_light`, `hum_standard`, `hum_heavy`, by reactor), lower for heavier machines and rising a little under load. Tracks (`tracks_loop`) and hover pods (`hover_loop`) have a running loop instead of steps. Loops only run while a listener is in range, and are silent in the menu.
- **Prints**: on soil, sand and snow feet leave prints and tracks leave ruts (`ARobotScars::AddPrint`, art painted in memory by `RobotPrints.cpp`). They fade in under a minute and have their own pool, so they never push out craters.
- The walk advances once per frame. `SyncVisual` runs twice a frame and used to advance it twice, which doubled the number of footfalls and made planted feet slide.
- Sounds fall off naturally with distance and lose their top end far away. A voice cap keeps big fights clean.

To change a sound, edit the recipe in `Tools/make_sounds.py` and run `python3 Tools/make_sounds.py` (needs numpy).
For a packaged build, add `+DirectoriesToAlwaysStageAsNonUFS=(Path="Audio")` under `[/Script/UnrealEd.ProjectPackagingSettings]` in `Config/DefaultGame.ini`. Playing in the editor needs nothing.

## Graphics

* **Generated art** (`RobotArt.h/.cpp`): on first start the editor paints a few textures (floor plates, arena markings, hazard stripes, container ribs, crate faces, grime, a ring and a scorch mask) and builds four master materials in `Content/RobotDuel/Generated/V1`: `M_RD_Surface` (lit, colour / metal / roughness / glow / base and detail textures), `M_RD_Decal` (painted floor markings), `M_RD_FxAdd` (additive glow) and `M_RD_FxSmoke` (lit smoke). They are ordinary assets: open and tweak them, or point the code at hand-made ones with the same parameter names. Bump `FRobotArt::ArtVersion` to rebuild them from code.
* **Lighting** (`ARobotArena::SpawnLights`, `Config/DefaultEngine.ini`): Lumen global illumination and reflections, virtual shadow maps, TSR, a low dusk sun with sky atmosphere, sky light, volumetric height fog, four floodlight towers with volumetric spot lights, and an unbound post-process volume (bloom, vignette, grading, a touch of grain and fringe). A hand-made level that has its own sun or post-process volume keeps them.
* **Arena** (`ARobotArena`): painted floor plates with arena markings, hazard-striped ring wall with a cap and a light strip, tiered stands with light strips, floodlight towers, concrete pillars with hazard caps and warning lamps, barriers, ribbed containers, textured crates, banded barrels, glowing team spawn rings; on the war map glowing earning rings, a light column at the centre, shop domes and beacons.
* **Effects** (`RobotFx.h/.cpp`): one pooled host per world runs mesh particles and flash lights. Glowing tracers, rocket flames with smoke trails and lights, plasma bolts with halos, flame puffs that cool from white to dark red, hot beams with a halo, spark showers, fireballs with smoke, debris and embers, ground shock rings, scorch marks that fade after 30 s, fire licking off burning parts, smoke from wrecked parts and wrecks. All recipes are in `FRobotFx`; swap any of them for a Niagara system later.

## Where real art is still needed

* **Robots** (left as they are for now): `ARobotPawn::BuildModel` and `BuildWeapon` make one mesh per hit zone. Keep that idea with real art: each part (cockpit, core, arms, legs, each gun) and each armour plate should be its own static mesh component (or a skeletal mesh with one physics body per part) registered in `HitZones`, so hits still know what they struck. Muzzles are scene components named `muzzle_<slot>`. They still use the engine's `BasicShapeMaterial`.
* **Arena**: still built from boxes at runtime. Replace with a real level when you have one; keep the cover in the same places (or update the JSON) so the AI's cover logic matches.
* **Animation**: legs bob; there is no walk cycle, track scroll or hover thrust yet.

## Notes

* Units: the data stays in metres, seconds and tonnes like the prototype. Code converts metres to Unreal centimetres with `RD_M = 100`.
  The prototype's ground point `(x, z)` is Unreal `(X = z, Y = x)`; yaw angles carry over unchanged.
* Tuning: edit `Content/Data/RobotDuelData.json` (or re-export it from the prototype) and restart Play. No rebuild needed.
* Built without access to the Unreal compiler, so expect the first build to need a few small fixes. Send the errors and I will fix them.

## Online play with friends

Play over the internet: a duel (1 vs 1) or 3 vs 3 with any mix of people and AI, on Arena, Salvage Yard, Sunshine City or Village. For example,
two people on blue with one AI against three AI, or one person on each side with AI wingmen. AI flies every slot
that no one takes.

**How it works.** The host's game is a listen server: it runs every robot, the AI, all damage and the match rules,
and the host plays on it too. Friends' games are clients. The design keeps the game responsive at normal internet
pings:

- **Your robot responds instantly.** Your client moves your robot from your keys and mouse straight away. It sends
  your inputs 60 times a second, repeating the last few so a lost packet costs nothing. When the server's answer
  comes back, the client replays any inputs the server has not confirmed yet. Small differences are smoothed out
  over a few frames.
- **Your guns flash, sound and send their tracers immediately.** The server decides what they hit.
- **Hits are lag compensated.** When you fire a hitscan gun, the server moves the other robots back to where you
  saw them when you pulled the trigger (up to 300 ms), checks the hit, then puts them back. Your rockets and shells
  start a little further along their flight to make up for half your ping.
- **Other robots move smoothly.** They are drawn 100 ms in the past from a buffer of server snapshots, so packet
  jitter doesn't show.
- **Effects take very little bandwidth.** The server never sends particles or physics. It sends short effect events
  (a blast here, sparks there, this gun fired), a few bytes each, 30 times a second. Events far from you are dropped,
  and when a packet is full the small ones go first. Each client then builds the effects itself. Debris, smoke,
  gait and damaged-part smoke come from the robot state each client already has. Broken concrete and a collapsing
  house are sent once, reliably. Crates and barrels are sent as positions only while they move.

**Host.** Set up the match in the main menu (map, Duel or 3 vs 3, robots, gear, AI skill). Then use the Play with
friends panel on the right:

- **Host on Steam:** friends join through your Steam invite (lobby button "Invite Steam friend") or from your Steam
  friends list. Steam relays the traffic, so you don't need to forward a port.
- **Host by IP:** friends type your address. The lobby shows your local address, which works on the same network.
  Over the internet, give them your public IP and forward **UDP port 7777** on your router to your PC. Also allow
  the game through Windows Firewall when it asks.

In the lobby, each slot is a person or AI. A friend who joins takes a free AI slot. Anyone can click **Take** on
another AI slot to move there, and use **< >** to pick their own robot. The mode cards switch between duel and
3 vs 3. Press **Start** when everyone is in. After a match, Enter starts a rematch and Esc goes back to the lobby.
A friend who leaves mid-match hands their robot to the AI.

**Join.** On the main menu, click the address box under "Join a friend", type or paste (Ctrl+V) the host's address
(`1.2.3.4` or `1.2.3.4:7777`), and press Join. Or accept the host's Steam invite.

**Test on one PC.** In the editor, open Play's options (the three dots next to Play): set Number of Players to 2 and
Net Mode to **Play As Listen Server**, then press Play. The first window is the host's lobby and the second is a
connected friend. Set it to 4 to test three people in 3 vs 3. Steam is not used in the editor.

**Test with a friend.** Package the game (Platforms > Windows > Package Project) and give your friend the same build.
Both of you must run the same version. With Steam running on both PCs, the plugin uses Valve's test App ID 480
("Spacewar"), so invites work without your own Steam app. Replace `SteamDevAppId` in `Config/DefaultEngine.ini`
before you release on Steam. Without Steam, use Host by IP and Join by IP. If a direct IP join fails while Steam is
running, start both games with `-nosteam`.

**Maps and mixed teams.** Arena uses elimination. Salvage Yard, Sunshine City and Village use the existing war rules: each pilot owns their credits, shopping, salvage upgrades and purchased loadout, and respawns at their base. The host selects the map and mode; any of the two or six pilot slots may be a person or AI. The host can also spectate. Click Take to occupy an AI slot, or Spectate to leave your slot. A late join takes over the seat's living AI robot at once, or when the fight starts or the seat's robot respawns (docs/ONLINE.md); disconnecting returns it to AI control, including economic AI on large maps.

Purchases are re-quoted and paid on the server against the wallet of the requesting pilot. Clients receive the authoritative loadout, credits and teammate purchase notices. Every human chooses their own battle-start and war-round perks. The countdown waits for all human battle-start offers. Pause and slow motion remain disabled online.

The client rebuilds the selected deterministic map and receives current destruction stages as well as live break events. Server snapshots include wallets, supply drops, salvage pickups and the current combatants (old wrecks do not become extra roster entries). Steam and direct IP use explicitly selected transports; accepting another Steam invite waits for the current session to close before joining.

**Developer verification.** Two separate processes can run the development-only rd.OnlineCheck server and rd.OnlineCheck client commands. The server must be a listen server and the client must connect to it. These checks exercise both modes on all four maps, remote red-team slots, actual movement acknowledgements, per-player purchases, replicated structural upgrades, native damage, respawns, AI takeover on disconnect, and two rejoins (into a living arena robot, and while a war robot is out). Steam invitations still require an end-to-end test with two separate Steam accounts; a successful local IP check does not prove Steam connectivity.


### Optical aim zoom

Hold either Shift key for smooth 2.5x optical zoom in the pilot, follow, overview or free camera. While held, the mouse wheel selects 1.5x, 2x, 2.5x, 3x, 4x or 6x. Release to return smoothly to the original lens. The view uses a real FOV change, keeping the camera position, center aim ray, HUD scale and weapon physics intact. Look sensitivity and angular hit shake compensate for magnification. Overview auto-orbit stops while zoom is held; free-camera acceleration uses Ctrl.

**Settings > Zoom levels** (#170) chooses how Shift works. **1** (the default) is the held zoom above. With **2** or **3**, each fresh press of Shift steps to the next level and stays there after the key is released: level 1 is 2.5x, level 2 is 4x, level 3 is 6x, and the press after the last level returns to the normal lens (2 levels: 2.5x → 4x → normal; 3 levels: 2.5x → 4x → 6x → normal). Holding the key does not repeat the step. While zoomed, the wheel moves between the chosen levels without leaving the zoom. The zoom marks show the step beside the lens, e.g. `4.0x  2/3`. Everything that releases the held zoom (below), and a switch between cockpit and chase view, returns a stepped zoom to the normal lens; the next press starts again at level 1.

The zoom is local in online play and also works during paused offline inspection. Menus, the shop, settings, console input and lost window focus release it, requiring a fresh press afterwards. A refit preserves the held optical setting. Default bindings are the RobotZoom action mappings in Config/DefaultInput.ini; remapping that action is honored. Development command rd.ZoomReview [capture] [quit] checks native key states, actual projection magnification, frame-rate independence, context gates, camera restoration, remapping, a real shop refit and the 2- and 3-level press cycle. It runs the held checks on 1 level whatever the saved setting is and puts the setting back afterwards. The automation test `RobotDuel.Zoom.Levels` covers the cycle rules and the saved value.


### Manual guided-missile launch

Player-fired guided rockets (including Guided missile and both Tandem rounds) point their physical launcher along the crosshair line. They do not automatically lob toward a distant ballistic landing point. A valid seeker lock steers the missile after launch; without one it follows its launch velocity, with drag and gravity after motor burnout. The shared gun pose also drives online prediction and authoritative remote-player fire. Unguided projectile drop compensation and AI interception retain their existing behavior.

Development command rd.MissileLaunchTest [quit] exercises native arm/shoulder launches at 40 m and 180 m, both delayed Tandem rounds, real homing, lock loss, and unpowered flight.

All rocket motors now carry 50% more fuel: the previous motor burn duration is multiplied by 1.5, including its lower and upper bounds. This is shared by actual projectiles, client flight and AI trajectory prediction. Guided missile and Tandem motor time increases from about 1.78 s to 2.66 s; cruise speed and warhead stats are unchanged.

### Starter MG balance and recorded ballistic audio

Salvage MG fires at 9.1 rounds/s, up from 7 (+30%): 27.3 nominal DPS instead of 21. The other 23 bullet weapons retain higher nominal DPS, including burst rounds and pellets, and higher penetration. At equal grade/MK they also retain an on-target advantage under the armor and local barrel heat formulas. Shotguns remain close-range weapons; nominal DPS assumes the pellets connect.

Bullet reports now use real CC0 firearm recordings, with four variations for each of six sound families at MK1–MK6. Needle/Flechette have a separate sharp report; HMG and cannon get more chamber pressure and higher MKs gain weight. Repeating reports use short gated tails without added echo. Rotary guns play one sound for each actual shot, and immediate identical take repeats are avoided.

Run python Tools/build_ballistic_audio.py to rebuild only the 144 ballistic reports. The general make_sounds.py builder also uses this recorded bank. Recordings: The Free Firearm Sound Library by Ben Jaszczak, Brian Nelson, Kevin Heras and Matthew Nanney, CC0-1.0. Source URLs, exact excerpts, checksums and license are in Tools/AudioSources/Ballistic/.

### Wide splash with solid cover

The authored Splash value is now the compact blast core. Light fragments and pressure extend to five times that value: Tandem/Guided reach 11 m, rocket pods 21 m, grenades 16 m and mortars 25 m. The damage envelope is continuous and piecewise linear: 100% at the center, 35% at half the authored radius, 20% at its edge, then a straight fade to zero at five radii. These factors still pass through the existing per-part splash share, armor, shields and exposure; they are not full warhead damage applied to every robot.

Solid collision blocks the expanded damage, shield drain and momentum. Five finite rays sample exposed edges; a robot section also shields the sections behind it. Destructible walls and roofs resolve all exposure before any wall breaks, and only ignore the receiving component, so other walls owned by the same arena actor still block the blast. A newly opened physical breach can admit later blasts. Village foliage also respects opaque cover and terrain.

The outer band cannot trigger full-strength reactor/ammunition critical chains or minimum-strength gun-joint kicks from tiny fragments. Pressure impulse in that band is gentle. Visual fireball size remains tied to the core. This is a gameplay approximation with a readable weak tail, not a calibrated physical overpressure solver.

Development command rd.BlastTest quit covers 11 m Tandem reach, real low damage at 10 m, wall/shield/drone protection, monotonic falloff, critical suppression, two destructible walls sharing one actor, breach sequencing, contact fuzes, cluster bomblets, Hunter internal charges and radial Chaos impulses.

### Compact battle HUD

Robot status panels and team score tables share narrow columns at the screen edges. Armour and pilot status share a row; module readiness and complete weapon details remain available on hover. Teammate cards keep finances, health, equipment icons and one fading purchase notice. At 1080p, four teammates use a two-column block at the lower left; short viewports use a shallow strip. The camera controls still hide/show with H and clear that strip when expanded.

The event feed shows at most three recent single-line notifications, fading after 3.6 simulation seconds. Economy and pickup messages carry a team tag through the network event, so the local HUD hides the opposing team's messages. Kills, objective changes and critical hits use shorter text. Long floating pickup labels are removed; numeric damage feedback remains. Destroyed robots do not turn the crosshair red, receive a weapon target lock, keep an enemy health panel or retain a live pin.

### Input handover

Respawn and viewport focus loss clear cached gameplay input. Death, menus, shop, Settings, pause and Alt inspection also clear pilot commands; press a held gameplay control again after returning. OS key-repeat cannot re-arm a pre-handover press. All three weapon channels are covered. A pause-only transition preserves optical zoom for inspection, while an ordinary equipment or salvage refit keeps legitimate held movement and zoom. Online respawn sends a reliable input reset to the owning client.

Development check: rd.InputResetTest quit exercises actual engine key states through three real War respawns, missing releases, repeats, UI transitions, focus flushing, fresh-press recovery and a normal refit.

## Cinderwake desert battlefield

Cinderwake is the sixth map in the menu (second row, middle). It supports duel, player + AI team modes and full-AI spectator matches, using the existing individual economies, shops, capture income and respawns.

The 310m battlefield surrounds a fractured alien hull. The centre breach, drive well and salvage rig are capture objectives. Two protected spawn yards, lateral shop routes and staggered cover provide multiple approaches. The terrain and main cover positions give both teams paired approaches; surface damage and geological detail vary visually. Robots and projectile collision use the same 2m terrain grid.

Wind-driven dust stays in world space. A clear/windy period changes gradually into a sandstorm, shortening AI and enemy-panel visibility along with the rendered haze. The scene batches repeated debris, supports, cables and dust into instances. Curved shell sections and sandstone outcrops use procedural geometry; shared PBR sand and rock materials add surface detail, with generated fallback materials in /Game/RobotDuel/Generated/CinderwakeV2.

Console shortcuts:
- `rd.Cinderwake`: start full-AI 5v5.
- `rd.Cinderwake player`: start player 5v5.
- `rd.Cinderwake menu`: select the map without starting.
- `rd.Sand clear` / `rd.Sand storm`: blend the desert weather.
- `rd.DesertReview capture quit`: native map/gameplay checks and visual captures in Saved/CinderwakeReview.

## Coral Cove tropical beach

Coral Cove is the seventh map card. It works for the duel, 3 vs 3 and 5 vs 5 (player or full AI) with the usual economy, shops, capture income and respawns. A turquoise lagoon and palm beach lie to the east, sand dunes with a fishing hamlet in the middle, and a jungle hill with ruined limestone sun-temple arches to the west. Five capture points reward distinct routes: Tidal battery (coastal sea-wall cover), Relay market (central communications mast), Sun temple (high-ground courtyard), and two mirrored mangrove sluices. The terrain and major gameplay cover are mirror symmetric between the teams; 10 m travel corridors stay clear of decorative palms and undergrowth.

- The bamboo huts are destructible houses (wall panels break, the thatch roof caves in). The pier deck spans can be shot apart.
- Palms are living trees: passing rounds and blasts make them sway, fronds tear off, fire catches and spreads, and they burn to black trunks.
- Lighting follows the greater of elapsed-time progress and leading-team score progress: each round begins at 06:30 and passes through warm sunset into moonlit night by the finish. The host and clients derive the clock from replicated match time/score; menu/rematch resets to morning and late joins initialize at the current phase. Practical lights fade on at dusk, with a star field, morning ground mist and bounded fireflies. Squalls follow deterministic match-time windows and shorten visibility.
- Chamfered masonry, breakable flank cover, harbour bastions, a lighthouse, a parabolic relay dish and instanced grass give each objective its own silhouette. Materials are regenerated with `Tools/Tropical/rework_cove.py`; it reads existing CC0 textures and does not download assets.
- Art: CC0 Poly Haven / ambientCG models, textures and HDRI imported into `/Game/Tropical` (licenses and sources in `Content/Tropical/LICENSES.md`). The palms are generated meshes. Re-import with `UnrealEditor-Cmd.exe RobotDuel.uproject -run=pythonscript -script=Tools/Tropical/import_tropical.py` (downloads in `Saved/TropicalDownloads`), then `Tools/Tropical/fixup_tropical.py`.
- The map itself is generated in code: `RobotTropical*.cpp` / `RobotTropicalLayout.h`.

Console shortcuts:
- `rd.CoralCove` (full-AI 5v5), `rd.CoralCove player`, `rd.CoralCove menu`.
- `rd.Squall sun` / `rd.Squall squall`: blend the weather.
- `rd.CoveTime 0`, `.77`, `1`: preview morning, sunset or night; `-1` restores the match clock.
- `rd.TropicalReview capture quit`: gameplay checks and screenshots in Saved/Screenshots/Tropical.

## Outdoor blast and laser audio

Explosion/destruction clips use dry shock/pressure and irregular debris tails, with no baked room response or delayed duplicate booms. Laser MK1-MK6 use heavier electrical discharges and progressively stronger low-mid body. Run `python Tools/make_sounds.py outdoor_energy` to regenerate only these 22 clips (the plasma, rocket and grenade hits and the cutter come from `python Tools/make_beam_sounds.py`); recorded ballistic reports and armor impacts are preserved. `rd.SoundReview quit` checks the bank and quiet playback in an audio-enabled game.


## AI fusion progression

Each AI economy now chooses a complete, legal fusion path up to tier III for its starting frame. The planner evaluates every ingredient purchase and merge with the same quotes used by the player shop. It keeps an existing fused weapon, resumes a broken plan from the current hands, and reserves staging payload before optional gear. One early support module is allowed only if all remaining recipe steps still fit. A tight frame uses the highest feasible tier.

Pilots budget for a catalyst plus its fusion fee together. Non-emergency hires and module upgrades follow the main fusion progression; the AI still needs its own earned credits and uses the normal shop prices. Weapon damage, fusion costs and player rules are unchanged.

`rd.FusionAIReview quit` audits every preset and chassis over 32 random seeds, tests resuming all tier-II weapons from either hand, and exercises the real 5v5 shop/rebuild path with independent wallets.

## Turbulent fire, richer environment impacts and diagnostics

Burning parts, map fires and fuel projectiles use an original 32-frame turbulent flame atlas with separate smoke and embers. Soft camera-oriented cards retain their world-space flow direction; their animation follows simulation time, including pause and slow motion. Environment bullet hits produce a faster initial dust jet, a slower settling plume and more material-specific fragments. Fine-particle counts reduce near the existing pool cap; the world-collision trace budget is unchanged.

Local diagnostic session logs are written to `Saved/Diagnostics/RobotDuel-<UTC timestamp>-pid<id>.log`. They record map/match changes, purchases, refits/respawns and a snapshot every 10 seconds of process memory, free system memory, actor count, live/pooled effects, pause/speed and the maximum recent simulation frame. Each entry is appended and closed immediately. Normal shutdown writes `clean_exit`; its absence indicates interruption, including a forced close during development. Unreal crash reports include RD.SessionLog, RD.LastAction, RD.MapMode, RD.Memory and RD.Effects. This logger writes locally and does not initiate uploads. `rd.Diagnostics` flushes a snapshot and prints the path.

## Uneven tracers and plasma that lands

**Bullets.** Every round still shows a trace, but no two are alike: each rolls its own streak length, width, brightness, burn flicker and a slight colour shift when it is fired (`ARobotProjectile::SetupLook`). About one in three burns clean and bright. Now and then (10-20% of shots, shared between a shotgun's pellets) a few grains of unburnt powder leave the muzzle with the round and die within a few metres (`FRobotPlasmaFx::MuzzleGrains`). All of this is drawn locally by each machine; flight, aim and damage are unchanged.

**Plasma in flight.** A bolt is pinched off at the muzzle as a drop with a tail and draws itself into a ball in about a third of a second, with a small damped wobble and constant volume (`RobotPlasma::ShapeAt`). A few droplets break off the tail while it closes.

**Plasma on impact.** The existing contact + blast damage is unchanged. On top of it the bolt lands as a hot, thick mass (`FRobotPlasmaFx::Splat`): it flattens and smears along its flight, throws heavy drops, creeps down steep faces, and leaves a print that cools from orange to dull red over about three seconds above a lasting melt scar (three overlapping `ARobotScars::AddMelt` patches; on a robot they ride on the struck part). The server sends one `PlasmaSplat` event per landing.

**Grazing hits.** A bolt has a width: its centre and four rim points are traced (`ARobotProjectile::Graze`; the rim is only traced when a hostile robot is beside the flight path). If only some of the five meet the robot, that share of the damage, blast radius and impulse lands on it, and 70% of the rest leaves as a loose spray on the side that missed. The spray is a real server-side round (`FRobotShot::bSpray`): slower, half the penetration, cooled to nothing within 6-14 m, so it can burn a robot standing behind or mark the wall there, and it never splits again. Online, the server alone decides both parts; clients only draw the spray from its `Proj` event. Walls and the ground always take the whole bolt, so shooting past your own cover is unaffected.

Check: `Automation RunTests RobotDuel.Combat.Plasma` (shape, energy bookkeeping of the split, the event's wire trip).

## Sculpted grenades and mortar bombs; the spectator's view on the minimap

Lobbed rounds (kind `shell`) are no longer a grey block. `RobotShellShapes.h` turns them on a lathe from a profile:
launcher grenades with a copper driving band, filling band, ogive nose and a knurled fuze (cluster and carpet
carriers in grey with ejection seams and a time-fuze ring, the firebomb red with a filler plug), fin-stabilised
mortar bombs with bourrelet grooves, propellant horseshoes and eight braced fins (heavy, thunder and earthshaker
larger and painted apart, the barrage superpower's shell too) and slim bomblets. `RobotShellArt.cpp` builds one
shared mesh per material layer and hangs them on the round; grenades spin from the rifling and carry a small base
tracer, bombs barely roll. The model comes from the weapon definition alone, so a client's copy matches the host's.
`rd.SculptedShells 0` brings back the block. `python -I Tools/Shells/preview.py` draws the models without the engine.

While spectating (AI matches, or after the player is out) the minimap draws the outline of what the screen shows:
the four screen corners projected onto the ground, the camera as a dot and the sides of its view (`RobotMinimapView.h`).

`rd.ShellReview capture quit` photographs both in the engine into `Saved/ShellReview` (minimap in three camera
modes, rounds seen from the cockpit, every model close up). Tests: `RobotDuel.Shells.Models`, `RobotDuel.Hud.MinimapView`.

## Aegis assault chassis

Aegis is an original selectable frame/preset: a layered breastplate and raised collar around a recessed sensor head, rounded shoulder housings, twin rear heat exchangers, hydraulic actuators and four real weapon mounts. It reuses normal armour, cockpit, limb and weapon damage zones and the Fortress super. Its 42-tonne payload, 430 core HP and moderate mobility trade capacity and protection for a little more speed than Juggernaut. All instances share the generated meshes.

Checks/previews: `rd.FireReview capture quit`, `rd.WorldImpactTest capture quit`, `rd.AegisReview capture quit`. Images are saved under `Saved/FireReview`, `Saved/WorldImpactReview` and `Saved/AegisReview` respectively.

## Sculpted guns

Every gun on every frame is a sculpted model built in code, like the Corvid, Anvil, Heron and Aegis frames. `Source/RobotDuel/Private/RobotGunShapes.h` (plain C++, no engine types) designs one model per weapon from its family and a few numbers (damage, rate of fire, pellets, salvo, fusion tier); `RobotGunArt.cpp` bakes it into shared runtime meshes and `ARobotPawn::BuildWeapon` hangs it on the mount.

- **Families:** machine guns and autocannons (receiver, slotted barrel shroud, stepped barrel, ported brake, gas line or recoil cylinders, sealed ammunition pod with a link chute, optic), twin guns, needlers (accelerator sleeve with lit bands), shotguns (three bores in a muzzle block, vented heat shield, tube magazine), rotary cannons (a barrel cluster that really turns, drive motor, yoke), mortars (banded tube, rifling, twin recoil buffers), revolver launchers (six-chamber cylinder, indexing ram), rail guns (two blades with a lit gap, spacers, bus bars, capacitor banks), coil guns (barrel through lit coils on tie rods), flamethrowers (strapped tanks, braided hoses, finned lance, flared nozzle, pilot igniter, gauge), lasers (heat sink, focusing rings, lens), plasma guns (containment bottle with lit windows, magnetic rings, three-prong muzzle), arc projectors (insulator stack, curved electrodes) and rocket pods (one shell round the tubes, liners, rocket noses, louvres, seeker blister, elevation ram).
- **Fit to the surface:** strips, panels and light lines on a receiver are turned to the flank's curve and set into it (`RDGun::FlankStrip`), and the keel under it is narrow enough to meet the housing steeply; a shallow crossing of two faceted shells drew a saw-tooth seam. A pale glow colour (white, lilac) is dimmed so it keeps its shape instead of blooming into a white blob.
- **Size and layers:** each model is designed at 1/1.25 of its length (1/1.1 for rocket pods) and grown uniformly, so it has a mech's girth and still ends at its muzzle. It is up to eight meshes by material: `Barrel` (gunmetal barrel, shroud and receiver nose; tagged `RDGunBarrel`, the part that should glow when hot), `Body` (the rear housing only, which takes the frame's paint and gun skins, so a gun reads two-tone), `Dark`, `Steel`, `Accent` (the weapon's colour), `Glow` (lit; goes dark with the part) and the turning `SpinBarrel` / `SpinSteel` of rotary guns. All carry the tag `RDGunArt`. Only the barrel and the body have hit boxes.
- **Unchanged on purpose:** the muzzle of each family stays at `RDGun::Front(kind)` (1.75 m bullet, 0.98 rocket, 1.83 shell, 2.0 rail, 1.29 flame, 1.32 energy, before the mount's scale), so aiming, recoil, heat, shell ejection and the cockpit fit are untouched. Tier II/III guns no longer get the add-ons of `RobotWeaponLook.cpp` (`BuildFusedLook`, still used with `rd.SculptedGuns 0`): their housing is washed with the gun's colour, the flank seam becomes a light line in it (two lines at tier III), and the family's own lit parts carry the rest. Plain rotary cannons (not only fused ones) now spin while firing.
- `rd.SculptedGuns 0` returns to the imported `SM_BastionGun*` meshes for robots built afterwards.
- **Checks:** automation `RobotDuel.Guns.Sculpted` builds every weapon in the data file and checks the model ends at the muzzle, stays slim enough for the arm and the cockpit, stays in the triangle budget (2,500 to 16,000) and has barrel, housing, metal and lit layers. In the game, `rd.GunReview [capture] [quit]` seats the player's robot in a match against the AI with each of fourteen gun sets (duel fusion off, since it would swap the right hand gun for a merged one), checks that every mount carries the gun under review, shared meshes, hit boxes, that each model ends at its muzzle and that every layer but the lights has the worn-metal material, and with `capture` saves eight pictures per set to `Saved/GunReview` (the pilot's view from the cockpit; the right arm's whole gun from the side and its front half from about 1.1 m, first as bought (`side-new`, `close-new`), then the side part way through its life (`side-used`) and after a long career and a dusty match (`side-worn`, `close-worn`); the view along it over the arm; the whole robot). Pictures wait for shaders still compiling. On sets 8 and 9 a shadow probe photographs the close view and the whole robot under several shadow and light settings (`probe-a-base-close` … `probe-f-csm-robot`: the project's local-light dither against the engine's 2 and its neighbours 6 and 12, the floodlights' shadows off, and cascaded shadow maps for comparison; the robot pictures show whether the dither lets light leak where parts touch), logs each as `GUN_REVIEW probe` with how much light the sun and each floodlight put on the gun, and puts everything back. The log line `GUN_REVIEW render:` names the RHI, resolution and shadow and anti-aliasing settings the pictures were taken with. Without the engine, `python -I Tools/Guns/preview.py [weapon ids]` draws the same shapes to `Saved/Guns/guns.png` for judging form only.
- **Stepped shadow edges on round parts:** rings, barrels and armour at about 1 m showed a staircase along their shadow edges. They are the arena floodlights' shadows, not the sun's: review run 8 showed the steps go when the floodlights cast no shadow and stay when the sun casts none. The four floodlights are spot lights about 50 m from the robots and at dusk give about 14 lux against the sun's 5, and a local light's virtual shadow map is at most 16k across, several millimetres a texel at that range, so a finer local LOD bias or a softer light changes nothing. `Config/DefaultEngine.ini` sets `r.Shadow.Virtual.SMRT.TexelDitherScaleLocal=8` (the engine's 2 leaves the steps, 4 still shows some): the lookup is dithered over 8 texels and the temporal filter settles it into a smooth edge. Runs 4 to 7 tried only the sun's settings (resolution, rays, dither, size, screen ray, a normal bias from 0.5 to 32), which is why they found nothing. `RDGun::Lathe` gives round parts at most about 0.9 cm a facet (24 sides for anything wider than a thin pipe, up to 48), which keeps them round at about 1 m.
- **Wear:** guns show their age (`RobotGunWear.cpp`), display only. Every layer but the lights uses the generated master material `M_RD_WornGunV3`, which has all the parameters of `M_RD_Surface` (so paint, gun skins and damage tint are unchanged) plus `Wear`, `Dust` and `Soot` (0..1). Its masks are procedural, in the model's own space so they ride with the gun: paint chipped where the surface bends sharply and, rarely, in the open (painted layers show bare steel, bare metal is polished bright), fine scuffs along the faces that run along the gun, grime in soft stains (heavier underneath), a soft film of dust in the map's colour on what faces up (thicker in broad drifts, thin on edges, blown off near the muzzle; it also makes the metal matte), soot from the muzzle back. Even at its newest a gun is not one flat colour: tone and sheen vary slowly and there are handling smudges. **Wear** starts at about 0.06 for a gun just bought; your own guns carry their career (the gun's mastery points: about 0.17 at 8,000, 0.35 at 25,000, 0.61 at 150,000); a gun bought or fitted during a match is new; other pilots' guns get a used look of their own; every shot adds a little. **Dust** starts each match nearly clean and settles over it, faster on the move and on dusty maps (Mars ×2, desert ×1.8, village ×1.1, coast ×0.7, snow ×0.4). **Soot** builds up shot by shot, faster for shells and rockets. `rd.GunWear 0` builds guns with the plain material again; `rd.GunWearForce <wear> <dust> <soot>` shows every gun at those values (no arguments: back to normal). Automation: `RobotDuel.Guns.Wear`. When the material's code changes, bump its name (`V4`, …) so existing projects regenerate it.

## MARS 2230 crater mining station

MARS 2230 is the eighth map card. It works for the duel, 3 vs 3 and 5 vs 5 (player or full AI), Salvage war and Sector Control. An abandoned rare-metal mine sits in a shallow crater. The play area has a 310 m radius, twice Coral Cove's, so the control points stand 160-170 m apart.

- **Landmark:** a tilted electromagnetic mass driver. Its rails start in a breech above the loading pad and climb on A-frame pylons over the east crater rim, about 170 m high at the muzzle. The coils light up in a charge sweep every 28 s, and the breech capacitor glows with it.
- **Lanes:** a centre lane from each base to the pad, with a container screen that breaks the base-to-base line. To the east, an industrial yard: containers, pylon feet, the 5 m ore terrace and a maintenance hangar. To the west, a winding rock pass with rock shelves and an overlook. Cross links run at |z| about 90 m and 190 m. Gameplay geometry is mirror symmetric across the middle, so both teams get the same distances, cover and heights. Decoration differs between the halves.
- **Points:** the Loading pad (centre), the Pump station (west, tanks, a pipe rack and a nodding pump jack in a rock basin) and the Research module (east, a toppled laboratory broken in two on a plateau) are the three 3v3 Sector Control beacons. The North and South drill rigs, on knolls between the centre and the west pass, are added for 5v5. A Salvage war uses all five.
- **Weather:** a low warm sun, a dusty butterscotch sky (the sky atmosphere is tuned for thin air with suspended dust), cool technical lamps. Dust fronts arrive on a fixed match-time cycle, so online copies agree, and shorten sight to about 150 m for the AI and the enemy HUD. Low dust streams, gust grains and occasional dust devils stay near the ground.
- **Art:** CC0 Poly Haven scans and textures imported into `/Game/Mars` (sources in `Content/Mars/LICENSES.md`). The layered regolith terrain material and a wear/dust structure master (paint worn to bare metal, dust on top faces and at the base) are built by `Tools/Mars/import_mars.py`. Download with `python -I Tools/Mars/download_mars.py`, then run `UnrealEditor-Cmd.exe RobotDuel.uproject -run=pythonscript -script=Tools/Mars/import_mars.py` (`MARS_STEPS=materials` rebuilds only the materials). The map itself is code: `RobotMars*.cpp` / `RobotMarsLayout.h`.
- **Packaging:** `/Game/Mars` is in `DirectoriesToAlwaysCook`.

Console shortcuts:
- `rd.Mars` (full-AI 5v5), `rd.Mars player`, `rd.Mars 3v3`, `rd.Mars sector`, `rd.Mars menu`.
- `rd.MarsDust front` / `rd.MarsDust calm` / `rd.MarsDust auto`.
- `rd.MarsReview [capture] [quit] [quick]`: layout and fairness checks, live AI matches, screenshots in `Saved/Screenshots/Mars` (report in `review.txt` there).
- `rd.MapBench 6 7 quit`: the same full-AI 5v5 benchmark on Coral Cove and MARS 2230 (`Saved/MapBench/bench.txt`).

## Cockpit view

**V** in a fight, or Settings > Pilot view, puts the camera in the pilot's seat (`RobotCockpit.h/.cpp`). It is local to the player's own PC: nothing is replicated, so it is the same for the host and for a friend who joined, and nobody else sees the cabin.

- **View:** the robot's torso and cockpit meshes are hidden from its own pilot (they keep their shadow); arms, guns and legs stay, so the barrels in the picture are the barrels that fire. The eye is placed per robot so both arm guns end in the lower corner windows, whatever their length (`RDCab::MakeFit` in `RobotCockpitShapes.h`). On a wide frame with short guns the corner pillars step aside instead of hiding a muzzle.
- **Cabin:** a frame of boxes in one of seven shapes chosen from the chassis: bubble canopy (Scout, Raider), faceted canopy (Specter), prow (Corvid), low visor (Panther), cupola (Brawler, Hornet, Heron), armoured slit (Juggernaut, Titan, Warden, Anvil) and sensor head (Aegis). Light frames see a lot, heavy frames look through a slot. The cabin turns with the torso, so it lags behind a fast look to the side.
- **Motion:** the cabin rides part of the walk cycle and the pilot's head hangs in it on damped springs driven by acceleration, turning, footfalls, the recoil of each of the robot's guns and every hit taken (from the side it came from). Blast shake buffets the head instead of walking the aim off. Settings > Cockpit motion scales all of it; Steady switches it off.
- **Console:** a lamp per gun (ready, cycling, locked out), an eight-step heat bar and a caution lamp that flashes on a hit and blinks when the pilot is badly hurt or the canopy is gone.
- **Threat ring:** eight small lamps round the caution lamp, laid out like a compass seen from above (the far lamp is "ahead of the torso"). The lamp on the side a hit came from lights red, bright for a quarter of a second and then fading over two and a half. A round that only passed close lights amber; those are known only on the machine that runs the fight (`ARobotPawn::IncomingAt`), so a friend who joined sees the red lamps only.
- **Damage:** the windscreen cracks. A star of cracks appears where a hit on the canopy landed, as seen from the eye, bigger for a harder hit (drawn into the windscreen, see **Glass**; a cabin without its windscreen layers draws `RDCab::MakeCrack` instead: a chip, five to seven kinked rays, some rungs, thin pale boxes in the plane of the glass). The pane gets its first star as soon as the canopy itself is damaged, another for every further fifth of its strength, and one at once under a heavy blow, eight at most; when the canopy is destroyed it stars over twice more and shards fly into the cabin. Hard hits throw sparks from the brow on the side they landed, and a broken canopy or a badly hurt pilot gets a spit of sparks with a crackle every few seconds. Each robot cracks the same way every time (the seed is its name).
- **Glass:** the windscreen is a sheet against the back of the frame (`RobotGlassShapes.h`, std only; `RobotCabinGlass.cpp` in the game), a stack of thin layers that each show a grey picture in a colour set every frame. They use the two shared effect materials (`M_RD_FxAdd` for what glows, `M_RD_FxSmoke` for what darkens) with pictures made at run time as their masks, so there is no new material and nothing to generate or commit. *Dust* is a film over the pane, thick and uneven along the frame and heaviest along the console and rails where it settles, thinner inside the two fans the wipers reach, with the ridge a blade leaves at the end of its sweep and dried runs under the brow; it is painted once per robot off the game thread (a fifth of a second) from the robot's name, so a robot's glass is always dirty the same way. It takes a little of the view away and glows when the sun is ahead, as a dirty windscreen does; the sun itself shows through with a soft glare that is wider the dirtier the glass. Dust climbs from a third to full over about seven minutes of driving (tracks and hover throw up more). *Mud*: the ground throws a speck every seventy metres or so and a hard hit throws a blot with drops and a run; after a dozen the oldest thins out. *Cracks*: a blow draws a crushed spot, seven to twelve rays that wander and fork, and rungs between neighbours. Every piece of crack goes into one of three pictures by the way it runs, because its broken faces point across it; a face shows only while it throws the sun, or a muzzle flash, at the eye. So with the sun up on the right one set of rays is alight, with the sun high ahead another, and with the sun behind the robot or behind a building all that is left is a faint dark trace. The head moves with the walk, so the glints live. The sun is the level's directional light, checked for cover five times a second; the sky is its sky light.
- **Finish:** frame, panels and paint are one solid each (`RobotCabinShell.h`): the boxes of the layout with every edge bevelled so it catches the light, plus fittings that never show in the windscreen with the head at rest (bolt heads along the brow, two conduits with clamps over each side window, ribs under it, a seat with arm rests and two control sticks, found by looking about with C). The layout, what is covered and where the guns show, is still `RDCab::MakeCabin`; lamps stay single boxes because each is lit on its own.
- **Free look:** hold **C** or the mouse wheel button and the mouse turns the pilot's head (115 degrees to either side, 55 up and down) instead of the guns. The torso and the guns stay on the point they aimed at, the crosshair gives way to a small mark on that point, and the head swings back when the key is let go. Side windows, roof and back wall are part of every cabin, so there is a room to look round in.
- **Sound** (`RobotCockpitSound.cpp`, all made in code): reactor hum that rises with the load, a geared whine while the torso twists or the view tilts, a lower one while the legs turn, track rumble or lift fans, a thump through the frame for each of your shots (panned to the gun's side), hits ringing on the hull, and the overheat tone. Sounds from outside are dulled while the canopy is whole; once it is destroyed the fight and the wind come in.
- **Spectator's seat:** a spectator (AI vs AI, a team battle after your robot is out, the respawn wait, watching online on the host or a client) can sit in the cabin of the robot the camera follows: **5** or the **5 Cabin** button in the camera panel, `RdCamera cabin` in the console. From the overview or the free camera it takes a robot of your own side. **1**, **2**, **N** and **V** keep the seat and move it to that robot, **3** and **4** (and **5** again) go back outside, and a new match always starts outside. It is that robot's own cabin, built on the spectator's PC only (`ARobotDuelGameMode::WatchedCabin`, which `ApplyViewTarget` makes the view target): frame, glass, lamps, motion, cracks and sound, the torso and canopy hidden from that view only. The eye looks where the robot aims (torso yaw and gun pitch, `ARobotPawn::TorsoYaw` / `Pitch`, which every machine has) rather than where a controller points, so it is the same for an AI, a friend's robot and your own wreck. Holding the right mouse button (or the wheel button) turns the spectator's head; letting go swings it back. A cabin sat down in mid-fight already shows as many stars of cracks as its canopy's wear calls for (for a pilot pressing V late too). Online, a client tells the host which robot it follows (`ARobotPlayerController::ServerWatchRobot`) and the host culls effect and sound events round that robot instead of round the client's wreck; a client stamps the guns of robots flown elsewhere when their muzzle events arrive (`ARobotPawn::NetNoteShot`), so the cabin kicks with each shot and the gun lamps blink. Near misses (amber threat lamps) stay host-only, as for a pilot.
- `rd.Cockpit.Fov` changes the lens (the cabins are laid out for 90 degrees). Aim zoom works as in the chase camera. `rd.Cockpit.Glass 0` builds cabins without the windscreen layers (cracks are then plain bars) and `rd.Cockpit.Finish 0` builds them from plain boxes, both read when a cockpit is built; `rd.Cockpit.GlassGlow` scales everything on the glass that glows (1 as designed) and `rd.Cockpit.GlassDust` fixes how dusty it is (0..1; below 0, the default, it gathers dust).

To judge the cabins without the engine run `Tools\Cockpit\preview.cmd`: it draws every frame's cabin with its guns to `Saved\Cockpit\cockpits.bmp` (add a yaw and a pitch in degrees to look around, and the word `damage` after them for cracked glass and a lit threat lamp). In the game, `rd.CockpitReview [capture] [quit]` sits in every frame's cockpit in a real match, checks that the view comes from the eye and that both arm muzzles are in the picture, then cracks the glass, lights the threat ring from the left and turns the pilot's head that way, and with `capture` saves a resting, a firing and a damaged screenshot of each to `Saved/CockpitReview`. `rd.SpectatorCockpitReview [capture] [quit]` starts a 3 vs 3 AI vs AI match, takes the seat with **5**, checks that the view is the followed robot's eye looking where it aims, that its pin is hidden, that next and previous robot move the seat, that the head turns and swings back, that a worn canopy is cracked at once, that the free camera and the overview leave it and that a pilot's view is untouched; then, in a 3 vs 3 team battle, it destroys your robot, sits you in the teammate you watch and destroys that one to see the seat move on. With `capture` it saves the cabins to `Saved/SpectatorCockpit`. Online seats (a client in a host's robot) are checked by hand. Automation: `RobotDuel.Cockpit.*`. `Tools\Cockpit\glass.cmd [style] [sun yaw] [sun height] [dust] [blows] [mud]` draws the windscreen alone to `Saved\Cockpit\glass.bmp` with the game's own dust, mud and crack pictures and the game's own sums for the light; the cabin and the world in that picture are stand-ins.

## Guns that feel fired

`RobotGunFeel.h/.cpp`, for every robot in view and in both camera modes. Looks only: nothing is replicated and no shot changes its line.

- **Slide:** each shot throws the gun back in its cradle along its own barrel line and a buffer brings it forward again. The travel comes from the round (impulse, damage, pellets): a few centimetres of chatter for a machine gun, about a hand's breadth and a third of a second for a siege gun. Beams, arcs and flame throwers do not move; a rocket pod only rocks.
- **Muzzle blast** for the plain guns, sized to the round: a tongue of flame, side jets from a cannon's brake, a pressure ring in the air, powder smoke thrown forward that hangs and drifts, and a skirt of dust under a barrel that fires close to the ground. Rail guns crack two rings of ionised air, rockets blow smoke out of the back of the pod. The tier II and III guns keep their own effects from `RobotWeaponFx.cpp`.
- **After the burst:** powder smoke keeps curling off the muzzle for a second or two.
- **Heat shimmer:** hot air bends the picture in front of a muzzle that has just fired and over any barrel whose heat is above 30 percent (lasers and flame throwers included). It uses one generated material, `M_RD_HeatHazeV1` (`RobotHazeArt.cpp`), built by the editor the first time it is missing, like the other generated art. Without that asset the shimmer is simply left out.
- **Sound of the action:** the report stays the recorded one from `RobotSound`. Guns with a breech and a buffer (autocannon and heavier, shotguns, mortars, rail guns) add two synthesised layers from `RobotCockpitSound.cpp`: the knock of the recoil for a listener within 50 m, and the clack of the barrel coming home, 0.1 s after an autocannon's shot and 0.3 s after a mortar's, tuned lower for heavier guns. They are made on each machine and not replicated. In the cockpit your own guns already knock through the frame, so only the clack is added there.
- **Spent cases:** machine guns, cannons, shotguns and mortars throw a brass case out of the side of the gun at every shot (a fast gun at most nine a second), sized to the round: about 5 cm across for a machine gun, 11 cm for a siege gun, 20 cm for the heaviest mortar. They tumble, take the robot's own speed along, bounce on the ground and are gone after two seconds. Rail guns, rockets and energy weapons have none. Cases are particles of the effects host (`ERobotFxLook::Brass`), drawn within 60 m of the camera and thinned out when the particle pool runs full.
- **Hot barrels:** a gun whose own heat passes 30 percent of its limit starts to glow from the muzzle back, dull red first, orange, then bright yellow just before it locks out, and cools over a second and a half once it rests. The glow is a second, additive material (`M_RD_HotMetalV1`, `RobotHotMetalArt.cpp`, generated like the haze) laid over the real gun model as an overlay, so the gun's own materials are not touched; it fades along the barrel in the model's own space. Rocket pods do not glow, a cloaked robot's guns do not give it away, and without the generated asset the glow is left out.
- `rd.GunFeel 0` switches all of it off, `rd.GunFeelSound 0` only the two sound layers, `rd.Casings 0` the spent cases, `rd.HotBarrels 0` the glow, `rd.Haze 0..1` sets the strength of the shimmer. Automation: `RobotDuel.Weapons.GunFeel`.
