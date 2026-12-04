# Tactics: arena layouts, the core kit and test duels

Playtests and the tactical stand need one small, mirrored place to fight and a narrow set of robots with nothing that
changes them during a match, so that a result says something about decisions rather than loadout luck or map size.
This page covers the three pieces that give that: named layouts of the duel arena, the core kit of fixed robots, and
the test duel that puts them together. Code: `RobotArenaLayout.h/.cpp`, `RobotTestDuel.cpp`, the Workshop page in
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

## What needs the PC that runs Unreal

The automation test runs on the branch check. These need the game itself:

1. Ten bot duels on `proving` at Veteran, as above, with the duration of each (`duration_s` in the `BOT_MATCH` lines).
   If the median falls outside roughly 60 to 180 s, report it; do not tune balance for it.
2. A test duel from the menu with a scratch profile, to see that it pays nothing and leaves the profile alone:
   start the game with `-RDProfileDir=<empty folder>`, play a test duel to the end, and check that the folder's
   profile has no experience, rank, mastery or codex change.
3. A top-down capture of `proving`: `rd.TestDuel layout=proving watch`, press 4 for the free camera, fly up over the
   centre and look down, then `HighResShot 1`.
