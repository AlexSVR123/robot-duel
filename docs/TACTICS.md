# Tactics: arena layouts, the core kit and test duels

Playtests and the tactical stand need one small, mirrored place to fight and a narrow set of robots with nothing that
changes them during a match, so that a result says something about decisions rather than loadout luck or map size.
This page covers the three pieces that give that: named layouts of the duel arena, the core kit of fixed robots, and
the test duel that puts them together; and the tactical stand that runs A/B experiments on them. Code: `RobotArenaLayout.h/.cpp`, `RobotTestDuel.cpp`, the Workshop page in
`RobotMenuHUD.cpp`, and the `layout=` / `bluekit=` / `redkit=` arguments of `rd.BotMatch` (`RobotBotMatch.cpp`).

## Arena layouts

Map 0, the duel arena, can be built from more than one layout. `arena` in `Content/Data/RobotDuelData.json` is the
layout called `classic`: the normal menu, contracts, online and every existing review build it, and nothing about it
has changed. Other layouts live in `arenaLayouts`, keyed by id:

```json
"arenaLayouts": {
  "proving": {
    "name": "Proving ground",
    "radius": 40, "wallHeight": 3.4, "spawnDistance": 30,
    "pillars": [ { "x": 14, "y": -27 } ],
    "lowWalls": [ { "x": 0, "z": -7, "length": 4, "rot": 0 } ],
    "containers": [ { "x": -2.75, "z": 0, "rot": 0, "height": 3, "colorIdx": 1, "twist": 0 } ],
    "crates": [ { "x": -23, "z": -19, "stack": 0 } ],
    "barrels": [], "shops": [],
    "marks": [ { "name": "choke", "cx": -18.5, "cz": 0, "r": 2.25 } ]
  }
}
```

A layout has the same fields as `arena` and is built by the same `ARobotArena::Build`, from the same pieces: pillars
(3 x 3 x 7 m, turned 45 degrees), low walls (1 m thick, 1.6 m high), containers (2.5 x 6.1 x 2.6 m a level), crates and
barrels. Coordinates are prototype metres: `x` across, `z` toward red; pillars and barrels write `z` as `y`. Two fields
are new and optional:

- `twist` on a container: degrees each level above the first is turned. It defaults to 9, the loose stack every
  existing map has. Use 0 for a straight stack that mirrors exactly.
- `marks`: named places (`name`, `cx`, `cz`, `r`). The game does not read them; the layout test and the tactical stand
  use them to find the covers, the choke and the rest.

Which layout is built is part of the match setup (`ARobotDuelGameMode::ArenaLayout`, read through `ArenaDef()` and
`MapDefInPlay()`). Only a test duel or a bot run sets it, and going back to the menu puts `classic` back.

**Online always plays the classic arena.** The host and every client build `arena` whatever layout is asked for, so
the two ends of a connection can never build different arenas (`FRobotArenaLayout::InPlay`). A test duel cannot be
started while hosting: it is refused with a status message and a `TEST_DUEL refused` log line. The layout test checks
that online resolves to the classic arena.

### Adding a layout

1. Add an entry to `arenaLayouts` with a new id and a `name`. Use only the pieces above; no new art is needed.
2. Keep it mirrored for the two sides: every piece needs a twin at `(x, -z)` (a turned piece: the twin's `rot` is the
   negative, and straight container stacks use `twist: 0`).
3. Add `marks` for whatever a test should find.
4. Run `python3 Tools/check_repository.py` for the JSON, and the automation tests on the branch check. If the layout is
   meant for the stand, add its checks to `RobotArenaLayoutTest.cpp` the way `proving` has them.

`FRobotArenaLayout` answers the geometry questions straight from the data, without a world: `Blocks` gives the solid
pieces with the sizes `ARobotArena::Build` gives them, `SightBlocked` tests a straight line, and `RouteLength` measures
the AI's route on the same 2.5 m grid `FRobotNav` builds for the arena (cells closed where a robot-sized box from knee to
head height touches a solid piece, eight directions, no corner cutting). Keep `Blocks` in step with `ARobotArena::Build`.

## The proving ground

![Proving ground, drawn from the data](images/proving-layout.svg)

Radius 40 m (the classic arena is 34 m), spawns 30 m from the centre. Built from containers, four pillars, four low
walls and crates; no barrels. `RobotDuel.Arena.ProvingLayout` checks, from the data:

| What | Mark | Check |
| --- | --- | --- |
| Spawns | | 5 m clear of solid pieces; no line of sight between them (eyes and bodies, 2 m either side) |
| Covers, two per side | `cover_bw`, `cover_be`, `cover_rw`, `cover_re` | hide a Scout, a Brawler and a Juggernaut (walker legs, the pawn's body box) from every place 12 to 55 m ahead in the enemy's half; can be left past both ends of the wall and see ahead from there |
| Flank choke | `choke` | about one heavy frame wide: 4.5 m against the Juggernaut's 4.2 m |
| Routes | `mid_blue`, `mid_red`, `choke` | the AI has a route from spawn to spawn through the centre (about 74 m) and through the flank choke (about 90 m) |
| Flank | `flank_s`, `flank_n` | out of sight of anybody in the central lane |
| Open lane | `lane_s`, `lane_n` | 54 m with clear sight along it |
| Close quarters | `cq_blue`, `cq_red` | median sight line about 8.5 m, under 20 m |
| Mirror | | every piece has a twin at `(x, -z)` |

The picture above is drawn from the data. A capture from the game is a step for the PC that runs Unreal (see below).

## The outpost

![Outpost, drawn from the data](images/outpost-layout.svg)

The layout of the stand's assault (TA01, issue #159): a place where one side holds a line and the other has to come
and take it. Radius 48 m, spawns 40 m from the centre. Each half is the same, mirrored: a line of five low containers
(one level, 2.6 m) 18.2 m out from the centre, five posts 4.4 m behind it, the objective (r 4.5 m) 7.4 m behind the
centre post, and a tall staging wall (four containers three levels high) 36 m out with room behind it for the attack's
starts. Four pillars and four low walls break up the middle. Blue holds the south half; an attack on blue starts in red's
staging area, and the stand mirrors everything when red holds. `RobotDuel.Arena.OutpostLayout` checks, from the data:

| What | Mark | Check |
| --- | --- | --- |
| Spawns | | 2 m clear of solid pieces and 6 m inside the ring; no line of sight between them |
| Posts, five per side | `post_blue_1` to `_5`, `post_red_1` to `_5` | 3.1 m clear of every block (the AI's wall nudge); hull-down: a robot's legs (1.2 m) are hidden from at least 75% of the places 15 to 60 m ahead, and its guns (3.9 m) seen from at least 60% (from the data: 81-90% and 70-82%) |
| Staging area | `staging_blue`, `staging_red` | room for five starts 4 m apart, 1.5 m clear; no post sees into it (eyes to bodies, 2 m either side of each start) |
| Objective | `objective_blue`, `objective_red` | open and inside the ring; every post outside it and at most 30 m from it on foot (8 to 28 m); a route from every start, at most 1.4 times the straight line (about 86-93 m against 71 m) |
| Mirror | | every piece and mark has a twin at `(x, -z)` |

A line that hides the legs and not the guns is what holding a position means here: the defender trades with only its
upper body showing, while an attacker crossing the open middle shows all of itself.

## The parapet line

`parapet` (issue #158, TC05) is a layout for one question: what kneeling behind waist-high cover is worth. Radius 40 m,
spawns 30 m out. Each half has a row of five single containers across it at `z = ±16` (2.6 m high, 6.1 m long, 4.4 m
gaps), and a two-level stack stands on each flank at `x = ±30`. Nothing else: no pillars, low walls, crates or barrels.
A container is as high as the hip of a Brawler on walker legs (2.5 m), so a standing robot looks over the row and
fights over it with its legs hidden; kneeling ([ROBOT_ANIMATION.md](ROBOT_ANIMATION.md), "Kneeling") also hides the
lower half of its hull. Low walls (1.6 m) are below a kneeling robot's hips and hide nothing more, and a two-level stack
(5.2 m) already hides a standing robot, which is why the row is single containers.

`RobotDuel.Arena.ParapetLayout` checks, from the data: the layout is mirrored; the rows are single containers; both
spawns are 5 m clear of solid pieces; the AI has a route from spawn to spawn and from each spawn to its mark; the marks
`parapet_bw` and `parapet_rw` (`x = -10.5`, `z = ±20.5`, where TC05 fights) are clear of the AI's 3.1 m wall nudge with a
2.6 m container 3 to 4.5 m ahead; standing at the marks, two robots see each other over both rows, while a point 1.5 m
up behind the far row is hidden.

## The core kit

Three frames (`scout`, `brawler`, `juggernaut`) and six guns (`autocannon`, `railgun`, `laser`, `scatter`, `rockets`,
`mg`). `kitPresets` in the data holds the fixed robots built only from them. They are a list of their own, so the 17
menu presets and their indexes are untouched. Kit robots carry no modules.

| Id | Name | Frame, legs | Guns |
| --- | --- | --- | --- |
| `kit_scout_close` | Scout / scatter + MG | scout, hover | MG, scatter |
| `kit_scout_laser` | Scout / twin laser | scout, walker | laser, laser |
| `kit_brawler_gun` | Brawler / autocannon | brawler, walker | autocannon, MG, rockets |
| `kit_brawler_laser` | Brawler / laser | brawler, walker | laser, laser, rockets |
| `kit_brawler_rail` | Brawler / railgun | brawler, walker | railgun, autocannon, rockets |
| `kit_jugg_rail` | Juggernaut / railgun battery | juggernaut, tracks | autocannon, autocannon, railgun, rockets |
| `kit_jugg_close` | Juggernaut / close assault | juggernaut, walker | scatter, scatter, MG, rockets |

Long range: the railgun robots. Close range: `kit_scout_close`, `kit_jugg_close`. Energy: the laser robots. Ballistic:
`kit_brawler_gun`, `kit_jugg_rail`. The test checks that every robot uses only the kit, fits its frame's slots and is
not overloaded on basic gear, and that every kit frame and gun is used. Robots can be named by id or by number (0 is the
first) wherever a kit robot is asked for.

## Test duels

A test duel is one of your kit robots against one of the bot's on a layout, at a bot level you pick. Between the spawn
and the result nothing changes a robot:

- every item is on the basic grade (Common, level 0, MK 1) on both sides, whatever the menu's gear rows say;
- no fusion (no merged gun), no perk offers for anyone, no drops or shops (the duel arena has none);
- no rewards, rank, mastery, codex or contract progress, and the profile is not written. This is the same way out
  `FRobotRewards::Blocked()` gives scripted runs (`bTestDuel` in `RobotRewards.cpp` and `RobotCodex.cpp`).

Start one from **Workshop, Test duel**: pick the layout, your robot, the enemy robot and the bot level (Rookie, Veteran,
Ace), then **Start the test duel**. Rematch keeps the same setup. Leaving to the menu ends it and puts the menu's own
mode, map, gear, fusion and robots back. The first line of the battle log names the layout and both robots.

In editor and development builds the console does the same:

```
rd.TestDuel layout=proving blue=kit_brawler_rail red=kit_jugg_close skill=normal
rd.TestDuel layout=proving blue=2 red=5 watch        (bot against bot)
```

## Bot matches on a layout

`rd.BotMatch` takes three more arguments. With any of them, every map 0 match of the run is a test duel:

- `layout=<id>`: the arena layout (default `classic`);
- `bluekit=<kit id or number>`, `redkit=<kit id or number>`: a kit robot per side. A side without one gets the other
  side's; with neither, both sides get the same random kit robot each match. Kits replace `preset=`.

The large maps ignore all three, and the other arguments keep their meaning. Each `BOT_MATCH` line gains
`layout=`, `blue_kit=` and `red_kit=` (`-` outside a test duel). The ten duels the proving layout asks for:

```
rd.BotMatch map=0 layout=proving size=1 bluekit=kit_brawler_gun redkit=kit_brawler_gun skill=normal repeat=10 quit
```

A packaged build takes the same with commas: `-RDBotMatch=map=0,layout=proving,size=1,skill=normal,repeat=10`.

`cover=0|1|2|3` sets `rd.AI.Cover` for the run (fighting from cover, [AI.md](AI.md): off, which is the default, both
sides, blue only, red only); the value stays set after the run. Every `BOT_MATCH` line carries `cover=` (the share of
each side's pilot time spent with a spot, blue/red), `hide=` (the share spent standing at the hide spot), `peeks=`
(how often each side stepped out to shoot) and `spots=` (how often a pilot was given another spot). For an A/B run of
the cover itself, `cover=2` against `cover=3` with the same kits on both sides.

`kneel=0|1|2|3` sets `rd.AI.Kneel` the same way (kneeling behind low cover, [AI.md](AI.md): off, the default, both
sides, blue only, red only). Every `BOT_MATCH` line carries `kneel=` (the share of each side's pilot time spent down
or on the way, blue/red) and `kneels=` (how many times each side's robots got all the way down). Only frames with
`kneel` timings on walker legs kneel (the Brawler), so give both sides Brawler kits. The 3 against 3 and 5 against 5
runs of issue #158:

```
rd.BotMatch map=0 layout=parapet size=3+5 bluekit=kit_brawler_gun redkit=kit_brawler_gun skill=normal kneel=2 repeat=10 quit
rd.BotMatch map=0 layout=parapet size=3+5 bluekit=kit_brawler_gun redkit=kit_brawler_gun skill=normal kneel=3 repeat=10 quit
rd.BotMatch map=0 layout=parapet size=3+5 bluekit=kit_brawler_gun redkit=kit_brawler_gun skill=normal kneel=0 repeat=10 quit
```

## The tactical stand

The stand asks whether one way of playing a situation beats another: policy A against policy B, flown by the same AI
pilot, with the real combat code, the `proving` layout (or the scenario's own `layout`) and the core kit; an
assault (below) instead pits a team holding positions on the `outpost` layout against as many attackers. It measures
the game and never changes it. No balance number, AI default or data file is edited by a run: a sweep, an override or
a launch value changes a loaded value (or a console variable) for the run and puts it back, test duels pay nothing,
and the command-line form refuses to start without `-RDProfileDir=`. A
scenario that does not pass is a valid result, reported with its cause; it is never tuned until it passes.

Code: `RobotTacticalLab.cpp` (the runner), `RobotTacticalStats.cpp` (data, bootstrap, verdict, knobs),
`RobotTacticalPolicy.h/.cpp` (the policies), `RobotTacticalSight.h/.cpp` (what a policy may know), the pilot script
hook in `RobotAIController.h` ([AI.md](AI.md)) and `RestartTestDuel` in `RobotTestDuel.cpp`. Data:
`Content/Data/Tactics/TacticalStand.json`. Tests: `RobotDuel.Tactics.*` in `RobotTacticalLabTest.cpp`.

### Running it

Editor and development builds, console:

```
rd.TacticalLab scenario=all suite=smoke                       (16 blocks per scenario at Veteran)
rd.TacticalLab scenario=TC01+TC04 suite=decide level=all      (50 blocks at Rookie, Veteran and Ace)
rd.TacticalLab scenario=TC03 sweep=arm_hp                     (each swept value, 16 blocks at the sweep's level)
rd.TacticalLab scenario=all suite=smoke control               (A against A: the stand's own noise)
rd.TacticalLab scenario=TL01 suite=smoke                      (the level ladder: Rookie against Veteran, 16 blocks)
rd.TacticalLab scenario=TL01 sweep=aim_error                  (the ladder at each swept Rookie aim error)
rd.TacticalLab scenario=TA01 suite=smoke                      (the assault: 1v1, 3v3 and 5v5, defence on each side)
rd.TacticalLab scenario=TA01 sweep=move_bloom                 (the assault at each swept AI aim penalty for moving)
rd.TacticalLab stop                                           (ends a run; what was measured is still written)
```

Other arguments: `observe=panel|cues` (TC04 only one way), `blocks=N` (fewer or more blocks than the suite),
`seed=N` (the first seed, instead of the suite's or the sweep's), `out=<folder>`, `commit=<sha>` (recorded in the
manifest; otherwise read from `.git`), `tick=N` (game ticks per game second, default `tickRate` from the data; `tick=0`
goes back to real time times `speed`), `speed=N` (time dilation, used only with `tick=0`), `tag=<name>` (added to the
run id) and `quit` (leave the game when the run is done). Lists take `+`. The launch values below change the game
itself for one run.

Any build, including the packaged Shipping game on the ASUS PC (the game quits when the run is done):

```
RobotDuel.exe -RDTacticalLab=scenario=all,suite=smoke,commit=<sha> -RDProfileDir=D:/Builds/RobotDuel/Tactics/profile -nullrhi -unattended
```

Results go to `D:/Builds/RobotDuel/Tactics/<run id>/` on Windows (`Saved/Tactics/` elsewhere, or `out=`). The run id
is the UTC start time and the suite, sweep, `grid` or `control`, then the `tag=`. Each episode is also a
`TACTICAL_LAB_EPISODE` line in the log, and the run ends with one `TACTICAL_LAB_COMPLETE` line with every verdict.

### Launch values

Any number the game plays with can be changed for one run from the command line, with no new build and no edit to a
data file: the stand sets it when the run starts and puts it back when it ends.

```
rd.TacticalLab scenario=TC01 suite=smoke set=reactors.standard.cooling:22                (one value for the whole run)
rd.TacticalLab scenario=TC01 suite=smoke set=ai.normal.peekReaction:x0.5+rules.movement.reverse:0.7
rd.TacticalLab scenario=TC01+TC04 vary=reactors.standard.cooling:28/22/18 blocks=32      (a sweep given at launch)
rd.TacticalLab scenario=TC01 vary=legs.walker.speed:x0.8..x1.2@5+a.exposure:1/1.5/2     (a 5 x 3 grid, 15 points)
rd.TacticalLab scenario=TC01 suite=decide pace=100                                      (the movement pace, 50 to 100)
rd.TacticalLab scenario=TC01 suite=smoke stand=D:/Builds/RobotDuel/Tactics/tc01-wide.json (another stand file)
rd.TacticalLab knobs                                                                     (lists every knob, below)
RobotDuel.exe -RDTacticalLab=scenario=TC01,vary=aiRules.coverExposure:1/1.5/2,blocks=32,tag=cover -RDProfileDir=<dir> -nullrhi -unattended
```

- **A knob** is what a sweep names: a value of the game data by its JSON path (`weapons.laser.localHeatCapacity`,
  `chassis.brawler.hp.arm`, `ai.normal.peekReaction`, `rules.critChance`), including the shared AI rules
  `aiRules.<name>` and the movement rules `rules.movement.<name>` ([AI.md](AI.md), "Shared rules"); a console variable
  as `cvar.<name>` (`cvar.rd.AI.Cover`, `cvar.rd.AI.MinHitChance`); or a parameter of a policy, `a.<param>`,
  `b.<param>` or `enemy.<param>`, which goes into that policy's parameters in every chosen scenario.
- **A value** is a number, or `x` and a factor on the value the knob holds when the run starts (`x1.2`; data knobs and
  console variables only).
- **`set=knob:value+knob:value`** holds those values for the whole run, after the stand file's `overrides`.
- **`vary=knob:v1/v2/v3+knob:v1/v2`** plays every combination of the values (the last knob turns fastest), each as a
  sweep value is played: its own blocks with the same seeds (`blocks=` and `seed=`, else the suite's), at the deciding
  level unless `level=` says otherwise. A value may be a range, `lo..hi@n`: n values evenly from lo to hi, both
  included (`18..28@6` is 18, 20, 22, 24, 26, 28; `x0.8..x1.2@5` is five factors). At most 1024 points; it cannot be
  combined with `sweep=`. The report gives each grid's table and its largest leads; `episodes.csv` and `summary.csv`
  carry the knobs and values in their `knob` and `value` columns, `;` between several, with `grid` as the sweep.
- **`pace=N`** is `set=cvar.rd.MovementPercent:N` (50 to 100): the legs' speed and acceleration, dash and pounce scaled
  from the data, as the developer setting does. Console variables are set before the data, so a leg knob in the same
  `set=` lands on the paced value; do not vary the pace and set a leg knob in the same run, as each new pace rebuilds
  the legs from the data. The run's pace is in the report and the manifest whether `pace=` was given or not.
- **`stand=<file>`** reads another stand file (absolute, or under the project folder) instead of
  `Content/Data/Tactics/TacticalStand.json`: a copy with a moved cover or a new scenario for one experiment. The
  manifest records its path and checksum.
- Everything is checked before the first episode: a path that does not resolve, a console variable the game does not
  have, a policy parameter the policy does not read, a knob both set and varied. In the packaged game the spec cannot
  hold spaces or commas (commas separate its arguments).
- **`rd.TacticalLab knobs`** (or `-RDTacticalLab=knobs`) writes `knobs-<time>.csv` to the results folder: every knob
  of the game data with its value, every `rd.*` console variable, and each scenario's policy
  parameters (an empty value is the policy's own default).

### What a run does

- **Blocks.** One seed is one block of four episodes: A with the subject on blue, B on blue, A on red, B on red (red
  mirrors every place across the centre line). Both situations of a scenario get the same seeds. The suites are
  `smoke` (16 blocks) and `decide` (50 blocks); a sweep has its own block count and seeds.
- **Levels.** `rookie`, `veteran` and `ace` are DATA.ai `easy`, `normal` and `hard`: the subject's pilot (aim error,
  reaction, heat limit). In an A/B scenario the enemy always flies at `enemyLevel` (Veteran), so that only the executor
  changes. A level ladder flies its own two levels (below).
- **Episode.** A test duel in watch mode with both kit robots on their marks, the enemy's core lowered when the
  situation says so, no countdown, and the fight run with a fixed step. It ends at the scenario's window, or when
  either robot is out.
- **Fixed step.** With `tickRate` (60 since stand file version 3) every tick advances exactly 1/60 s of game time,
  as a player at 60 fps sees it, and the engine does not wait for the wall clock, so a build beside the run, or a
  faster or slower PC, no longer changes the size of a tick and a run needs no build lock. It does not make a fight
  repeatable: work that finishes on another thread, such as the core armor's mesh rebuild in `RobotCoreArmor.cpp`,
  lands on whichever frame it is ready, and that depends on the machine and its load. The same seed then gives the
  same start but a different fight (a TC01 smoke run repeated on one PC changed every row and won 23 against 25), so
  read a verdict only as A against B within one run, and take the stand's noise from a `control` run on the same
  machine and load, not from a repeat. Before version 3 the stand ran real frame time times `speed` (4), so
  every tick covered four frames of game time and a busy machine coarsened the fight; those results are not
  comparable with fixed-step ones. The manifest records `tickRate`.
- **Overrides.** `overrides` in the data (now `rules.critChance = 0`, so a lucky crit does not decide a 12 s window)
  are set for the run and put back after it; the manifest records them. An override may also be a console variable
  (`cvar.<name>`). `critChance` only governs the shipped random
  crits: keep `rd.CritMode` at -1 or 0 for a stand run, as zone crits (issue #82) ignore it.
- **Fair information.** A policy is told its own robot as its own HUD shows it and the enemy through
  `RobotTacticalSight::Gate` only: nothing of the enemy while it is out of sight except its public kit and gunfire
  heard within 100 m; in sight, its place, the parts seen gone, and either the target panel (core heat, OVERHEAT,
  gun heat and lock, the damage doll) or only the world cues (smoke above 75% gun heat, an energy gun's glow and the
  gas it vents when locked). The policy files may include nothing but `CoreMinimal.h` and each other and may not name
  the robot, the pilot, the world or the data; `Tools/check_repository.py` and `RobotDuel.Tactics.FairInformation`
  check that. The pilot that carries a policy out still has its own perception, aim and heat limit, and before it
  has ever seen the enemy it looks toward where the enemy started (both robots are on show before a test duel).

### The scenarios

| Id | A | B | Own situation | Opposing situation | Success |
|---|---|---|---|---|---|
| TC01 v2 | peek: out of cover past the container's end when its biggest single round (the railgun) is ready, back after firing | stand at the same spot and trade | kit_brawler_gun holding its ground 32 m away | kit_jugg_close closing in | a trade won: alive at 20 s with at least 15% of the enemy core (torso and its plates) taken and more of it than of its own, or the enemy out |
| TC03 v2 | disarm: the arm carrying the enemy's main gun (most damage per second in reach), then the core | core only | a mirror match, kit_brawler_rail against kit_brawler_rail, 36 m in the open lane | the same with the enemy's core at 30% | the enemy out, the subject not, within 60 s |
| TC04 v3 | bait: show itself until the enemy runs hot, then push it in the open from 12 m | push at once: walk at the enemy and fight it in the open from 12 m | kit_brawler_laser firing past its heat limit, the subject's own core already at 25% | kit_brawler_gun (ballistic, barely heats) firing the same way, the subject at full health | as TC03 |
| TC05 v1 | kneel: walk to the place 3.25 m behind a parapet container, go down on both knees and fight from there, getting up for an enemy seen closer than 15 m | stand at the same place and trade | on `parapet`: kit_brawler_gun against kit_brawler_gun holding its ground in the open 30 m away | kit_jugg_close coming round the parapet | as TC01 (a trade won) |
| TL01 v1 | the plain AI (`ai`) | (none: a level ladder) | Rookie against Veteran, the same kit robot on both sides: kit_scout_close, kit_brawler_gun and kit_jugg_rail, from the layout's spawns | (none) | the Rookie wins (the enemy out, the Rookie not) within 120 s; PASS when it does so at most 15% of the time |
| TA01 v1 | the defence holds its posts (`anchor`, leash 1.5 m) | (none: an assault) | 1v1, 3v3 and 5v5 on the outpost, kit_brawler_gun on every robot, the attack plays `assault` | (none) | the defence wins (every attacker out, or the objective still held at 180 s); PASS when it does so more than 50% and less than 80% of the time |

TC04 is judged twice: reading the target panel and reading world cues only. TC04 v3 starts the subject handicapped in
its own situation (`subjectCore` 0.25): in v2 both plays won 96-97% of it at Veteran, so the bait had no room to show
anything, while a push lost a median 23% of its own core there (the bait 13%). The sweeps: TC01 `a.exposure` (seconds
in sight before stepping back), `ai.normal.peekReaction` (the prepared shot, 1 = off) and `ai.normal.settleAmp` (aim
settling after a sighting, 0 = off; [AI.md](AI.md), "Aim"); TC03 `chassis.brawler.hp.arm` and `a.aimAt` (the arm or
the gun itself); TC04 `weapons.laser.localHeatCapacity` (the derived store is 52) and `rules.overheatResume` (the
overheat latch, 0 = off; [DEVELOPMENT_NOTES.md](DEVELOPMENT_NOTES.md), "Heat and weapon loss you can read at a
distance"); TC05 `chassis.brawler.kneel.down` (the time it takes to go down, the price of kneeling) and `a.rise` (the
distance A gets up at, 0 = never).

TC05 is the first scenario on a layout of its own: a scenario's `layout` replaces the stand's for its episodes, its
places are checked against that layout, and the manifest records it. Kneeling is offline only, and the stand plays
offline.

Version 2 (issue #121) answers the first smoke run, where no tactic paid off: TC01 rewarded the rate of damage over
12 s, which standing in the open always wins, and timed the peek to the rocket pod; TC03 was a lopsided match (12%
for both plays) and seldom ended in 30 s; TC04's push was the plain AI, which fought from cover like the bait did,
and a locked gun fired again as soon as one pulse fitted, so there was no window to bait.

The policies: `ai` (the plain AI, no orders), `push` (walks at the enemy, its start `x`, `z` until it has seen it,
and fights from `range` metres in the open), `anchor`, `stand`, `peek` (`timeTo` 0 times the peek to the biggest
pull, 1 to the biggest single round), `core`, `disarm`, `bait` (`range` 0 hands the push to the plain AI, above 0
pushes as `push` does; `flinch` 0 keeps it out for its whole `exposure` when it is shot at, where 1, the default, sends
it back at the first shot; its notes add `flinched`, the showings fire cut short, and `gun_heat_max` and
`core_heat_max`, the hottest the panel showed the enemy's live guns and core before the push, -1 without a panel) and
`kneel` (walks to `x`, `z`, goes down within `arrive` metres of it, and gets up while an enemy in sight is closer
than `rise` metres, down again past `rise + 3`; `rise` 0 never gets up). The pilot carries a kneel order out only when
the robot can kneel ([AI.md](AI.md)); the policy sees `bCanKneel` and how far down it is.

TC04 v3's bait never saw its enemy run hot: in the cooling sweep (main-73, December 2026) every bait episode, at every
value and in both situations, pushed on its time limit (`cue=limit`). It steps back at the first shot, so the enemy
fires only for moments at a time and its guns cool between showings. `flinch` and the heat notes are there to find out
how long a showing has to be before the bait can work, for example
`set=a.flinch:0 vary=a.exposure:1.2/2.4/3.6` (see "Launch values"; an `exposure` near `timeout`, 5 s by default, needs a longer `timeout` too).

### Level ladder

A ladder scenario (`"kind": "ladder"`, issue #145) asks a different question: does a bot level lose to the one above
it? Its subject flies `level` and its enemy `enemyLevel` (stand levels, the enemy higher), in one or more `duel`
situations, whatever `level=` says. The subject plays `a` in every episode and there is no `b`, so a block is each duel
four times, twice from each side. Success is the scenario's metric for the lower level (TL01: `won_alive`, the enemy out
and the subject not), and every episode of a block counts together.

- **PASS**: the top of the 95% percentile bootstrap interval of the lower level's success rate, over blocks, is at or
  under the scenario's `ceiling` (TL01: 15%, which a Rookie that wins about one duel in ten or fewer passes with 16
  blocks).
- **FAIL**: even the bottom of the interval is above the ceiling.
- **INCONCLUSIVE**: neither, or fewer than `verdict.minBlocks` blocks.

`TL01` is the owner's rule that a Rookie should almost never beat the next level up: three mirror duels of core kit
robots (light close-range, medium ballistic, heavy long-range) from the proving ground's spawns, 60 m apart with the
centre containers between them, both pilots on the plain AI. Its sweep `aim_error` runs the Rookie's
`ai.easy.aimError` through 2.6 (the value before issue #145), 3.4 (today's), 4.2 and 5, ten blocks each. In the report a
ladder gets one table: each duel and all of them, with the episodes the lower level won, the higher level won and those
still open at the window, and the rate with its interval; `summary.csv` has a row per duel and an `all` row with the
verdict (`runs_a` and `rate_a` are every episode and the lower level's rate, `diff`, `lo` and `hi` the mean block rate
and its interval). `scenario=all` runs the ladder too, 192 more episodes in a smoke run.

### Assault

An assault scenario (`"kind": "assault"`, issue #159) asks whether holding a position pays: a team of defenders on
posts against as many attackers with the same robots at the same level. The owner's expectation is that five defenders
beat five attackers with the same equipment; TA01 asks it at 1v1, 3v3 and 5v5 on the `outpost` layout (above).

- **Places.** A scenario names its layout (`"layout": "outpost"`; without it, the stand's own). Each situation is one
  team size (`size` 1, 3 or 5: the game's duel, 3v3 and 5v5 watch modes) with one `posts` entry per defender, one
  `starts` entry per attacker and the objective `zone` (`x`, `z`, `r`), all in the defence-on-blue frame. Robot N of
  each team (in spawn order, the leader first) gets post N and start N. The stand checks every post is 3.1 m clear of
  every block, every start 1.5 m clear, both mirrored; that no post is inside the objective, and every start is 25 m
  or more from every post.
- **Plays.** The defence is `a` (`anchor`: walk to its post and fight from there; or `ai`). The attack is each
  situation's `enemyPolicy` (`assault`: walk to the objective while no defender is in sight, fight where it is as the
  AI does when one is, hold the objective once inside; `rush` 1 keeps walking under fire; or `ai`). The stand gives each
  robot its own post or the objective as `x`, `z` (and `r`), so the data leaves those out. Both teams fly the suite's
  level (`level=`), and the team brain picks targets for both as it does in a team battle.
- **End.** The attack wins when every defender is out, or when at least one attacker has stood in the objective with
  no living defender in it for `capture` seconds (TA01: 10; a defender in the objective pauses the count, and it starts
  again from 0 when no attacker is left inside). The defence wins when every attacker is out, or when the `window` runs
  out (TA01: 180 s) with the objective still held.
- **Blocks.** One seed is one block: each team size with the defence on blue and on red, so a block of TA01 is six
  episodes (two of each size). Each size is judged on its own.
- **Verdict.** On the defence's win rate, a percentile bootstrap over blocks at `decideLevel`:
  - **PASS**: the whole interval is above `floor` (TA01: 50%, an edge over an even fight) and under `ceiling` (TA01:
    80%, so that a held line can still be taken; the defence should pay off when it has had time to set up, not be a
    wall).
  - **FAIL**: the top of the interval is at or under the floor (no edge), or the bottom at or over the ceiling (too
    strong).
  - **INCONCLUSIVE**: neither, or fewer than `verdict.minBlocks` blocks.
- **Report.** One table per assault: each team size with its episodes, how the defence won (attackers out, window)
  and how the attack won (defenders out, objective taken), the defence's rate with its interval, the mean fight length
  and the verdict, with the share of each team put out. A second table, "How the window decides", reads the same
  episodes with a shorter window (60, 90, ... s): an attack win after that time would have been a defence win, so it
  shows how much of the defence's rate is only the clock. Sweeps and a `vary=` grid get a table with a column per
  team size.
- **Launch values.** `set=` and `vary=` reach an assault's policies (`set=enemy.rush:1`, `vary=a.leash:1.5/5`) and
  the game data as in any scenario; `b.` and the places (`a.x`, `enemy.r`, ...) are refused, since an assault has no B
  and the stand gives every robot its post or the objective.
- **CSV.** In `episodes.csv` an assault row is the defence's: `success` is a defence win, `subject_alive` any
  defender alive, `enemy_out` every attacker out, `core_lost` the share of attackers out, `own_core_lost` the share of
  defenders out, `dealt` and `taken` the damage each team dealt, `shots` and `hits` the defence's; `end` is
  `defenders_out`, `captured`, `attackers_out`, `window` or `over`; the notes hold the alive counts, the seconds the
  objective was held without a defender (`hold_s`), the attackers' seconds in it, and each attacker's first sight of a
  defender and arrival at the objective. In `summary.csv` a row per team size: `runs_a` and `rate_a` the episodes and
  the defence's rate, `diff`, `lo` and `hi` the mean block rate and its interval, `mean_core_lost_a` and `_b` the share
  of attackers and of defenders out.

TA01's sweeps: `move_bloom` (`ai.normal.moveBloom`, the AI's aim penalty while it moves: 0, the shipped 0.5, 1 and
1.5; the attack moves and the defence mostly does not, so this is the nearest the game has to a cost for shooting on
the move), `rush` (`enemy.rush`: attackers that keep walking under fire) and `leash` (`a.leash`: defenders that may
leave their post by up to 5 m). Kneeling (TC05, issue #158) is not in TA01 v1: once it is in the game, a v2 can let the
defence kneel at its posts.

### Reading the report

A run folder holds:

- `manifest.json`: commit, build, engine, data and stand versions (with the stand file's path and checksum), arguments,
  overrides, the launch values (`set`: each knob as given and the value it got; `vary`: the axes; `gridPoints`), the
  movement pace (`movementPace`), levels, the seeds and knob values of each scenario, sweep value and grid point,
  episode counts and wall times. It is written at the start with `"status": "running"` and again at the end
  (`complete` or `stopped`).
- `episodes.csv`: one row per episode, written as it ends: scenario, sweep value, level, observation, situation,
  block, seed, arm (A or B), side, kits, whether it counted, success, alive, enemy out, share of the enemy core
  taken, duration, how it ended (`window`, `enemy_out`, `subject_out`, `over`, `no_start`, `stopped`; an assault's
  own ends are under "Assault"), damage dealt and
  taken, shots and hits, each policy's own notes (peeks, the gun it chose to disarm, when and why it pushed), the wall
  time, and last the share of the subject's own core lost (`own_core_lost`, 1 when it is out).
- `summary.csv`: per scenario, sweep value, level, observation and situation: blocks, rates of A and B, the mean
  block difference A - B with its bootstrap interval, mean core taken and duration, and the verdict with its cause.
- `report.md`: the same for people, with each sweep's table, where the answer flips and the range of values where A
  is the better play (a proposal in words; nothing is changed).

The verdict is taken at `decideLevel` (Veteran) for each observation:

- **PASS**: in the own situation A is at least 20 points ahead (`verdict.margin`) and the lower end of the 95%
  percentile bootstrap interval over blocks is above zero; in the opposing situation B is as good or better (A at
  most 5 points ahead, `verdict.equalTolerance`, and the interval's top below 20).
- **FAIL**: the interval rules out a 20-point lead in the own situation, or shows A clearly ahead in the opposing one.
- **INCONCLUSIVE**: neither, or fewer than `verdict.minBlocks` (10) blocks.
- **NOT_IMPLEMENTED**: the scenario names a policy the code does not have; nothing is run.

Other levels get the same verdict for reading, not for deciding. A control run (`control`) plays A in both arms: its
differences show how far two runs of the same play land apart, and should sit near zero with an interval that holds
it. Episodes cut short by `stop` are written down but not counted.

### Adding a scenario

1. Write the question as A against B in two situations: the one A is for, and an opposing one where A should not help.
2. Add it to `scenarios` in `TacticalStand.json`: `id`, `version` (raise it whenever its meaning changes), `metric`
   (`alive_core`, `trade` or `won_alive`), `window`, `coreShare`, `observe`, `layout` (optional: an arena layout of its
   own instead of the stand's), the `a` and `b` policies with their parameters,
   the two `situations` (`role` own / opposing, kit robots, places in the subject-on-blue frame, `enemyPolicy`,
   `enemyCore`, and `subjectCore` to start the subject handicapped when both plays would otherwise win nearly every
   fight), and a sweep. Places must be 3.1 m clear of every block (closer, the AI's wall nudge pushes the
   robot off its mark) and inside the ring; the stand checks this and much else before it runs.
3. If it needs a new policy, add it to `RobotTacticalPolicy.cpp` (and its parameter names to `ParamNames`). It reads
   only `FRobotTacticalView`. Until then the scenario reports NOT_IMPLEMENTED.
4. Run `RobotDuel.Tactics.*` and `python Tools/check_repository.py`, then a smoke run with `blocks=4` to see it work,
   and raise the stand's `version`.

A ladder or an assault has its own fields and checks (above); `RobotDuel.Tactics.Ladder` and `RobotDuel.Tactics.Assault`
show what each refuses.

### Not covered

Latency matrices, hidden seed sets, tick-exact reproducibility (the same seed gives the same start, not the same
frames or the same result), the other nine scenarios of spec 0.2, and any balance change.

## What needs the PC that runs Unreal

The automation test runs on the branch check. These need the game itself:

1. Ten bot duels on `proving` at Veteran, as above, with the duration of each (`duration_s` in the `BOT_MATCH` lines).
   If the median falls outside roughly 60 to 180 s, report it; do not tune balance for it.
2. A test duel from the menu with a scratch profile, to see that it pays nothing and leaves the profile alone:
   start the game with `-RDProfileDir=<empty folder>`, play a test duel to the end, and check that the folder's
   profile has no experience, rank, mastery or codex change.
3. A top-down capture of `proving`: `rd.TestDuel layout=proving watch`, press 4 for the free camera, fly up over the
   centre and look down, then `HighResShot 1`.
