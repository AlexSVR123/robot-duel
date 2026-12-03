# Robot animation: legs, feet and armour

Read this before you design a new frame or leg type, or change how a robot's legs are built or how it walks. It explains how a stepping leg moves, where parts may and may not go, and which checks catch mistakes. The checklist at the end is the short version.

## How a stepping leg moves

Walkers, striders and paws step; tracks and hover pods do not. For a stepping leg:

- **The walk** (`RobotGait.h/.cpp`) decides where each foot is in the world, its heading, and its pitch. A planted foot belongs to the ground. It stays where it was put down while the hull travels and turns over it. In the swing it lifts, tips toes down (up to 15°) as it peels off, and toes up (up to 8°) before the heel lands. On mud, sand, snow and ice a planted foot is also twisted round by up to 0.5 rad as the hull turns.
- **The pose** (`ARobotPawn::UpdateGait`, using `RobotLegFit::Pose`) draws each leg as a stiff rod from its foot to its hip. The leg pivot (`leg_N`, or `leg_N_K` for paws) sits at the ankle and leans towards the hip. The sole has its own pivot at the ankle (`sole_N`, `sole_N_K`). It does not follow the leg: it lies flat on the ground, or on the slope, with the foot's heading and pitch.
- **The body** rides on the legs (`FRobotGait::BodyCm`). It sinks when a leg reaches far out.

So the leg and its sole turn against each other on every step. The walk lets a leg lean a long way over its own foot:

| Legs | Most lean over the sole seen by the check (planted foot left behind, foot in the air, 14° slopes) |
| --- | --- |
| Walker | up to about 45° over a planted foot, up to 57° over a foot in the air |
| Strider | up to 65° |
| Paws | up to 74° |

Anything bolted to the lower leg sweeps over the top of the foot as the leg leans. A plate hung too low passes through the toes at every stride. This is the bug that was fixed for every walker and for the Aegis assault frame (see *What went wrong* below).

## Where leg parts live

| What | Where |
| --- | --- |
| Plates (tiles) and fixed guards on a stepping leg, the sole box, the keep-out height | `RobotLegFit::Shells`, `RobotLegFit::Sole`, `RobotLegFit::ShinFloorM` in `Source/RobotDuel/Public/RobotLegFit.h` and `Private/RobotLegFit.cpp` |
| Building them on the robot | `ARobotPawn::BuildModel` calls `AddLegShells`. Do not add a plate or guard to a stepping leg here by hand. |
| The leg's own structure: thigh, shin, the cat's strut, Aegis actuator rods | `ARobotPawn::BuildModel` |
| Posing legs and soles every frame | `ARobotPawn::UpdateGait` → `RobotLegFit::Pose` |
| The walk itself | `RobotGait.h/.cpp`, tested by `RobotGaitTest.cpp` |
| The HUD robot picture | `RobotBodyIconArt.cpp` mirrors the model by hand. Keep it in step. |
| Tile count used by the stats | `URobotDuelDataSubsystem::TileCount` (walker 10, strider 4, paws 8 leg tiles) |

## Rules

1. **Only the ankle may enter the foot.** The foot of the shin, the paw strut and the ankle joint are the part the foot is built round. Every plate, guard, bracket or decoration on a stepping leg must stay at least `RobotLegFit::ClearCm` (1 cm) clear of the sole in every pose.
2. **Below the knee, nothing comes lower than `ShinFloorM` (0.72 m above the ankle).** This is a height in metres, not a share of the hip height. The sole is the same size, 1.0 × 0.65 × 0.22 m (paws 0.6 × 0.45 × 0.2 m), on every frame, so a short-legged frame such as the Panther needs the same clearance as a Titan. The old layout put the shin plates at `Hip * 0.125`. That was 21 cm on a Panther and 36 cm on a Titan, and both cut into the foot.
3. **Put every leg plate and guard in `RobotLegFit::Shells`.** Then the build and the check read the same numbers. A frame-specific part (such as the Aegis knee and shin guards) goes there behind a flag. Structure that cannot reach the foot (for example the Aegis actuator rods, 0.88 m and up) may stay in `BuildModel`. Say why in a comment.
4. **Tiles lie square on the leg.** `AddPlate` picks its own orientation and ignores rotation. A turned part must be a guard (`bTile = false`).
5. **Keep counts and pictures in step.** If the number of leg tiles changes, change `TileCount`. If plate positions change, change the HUD picture in `RobotBodyIconArt.cpp`.
6. **Changing the walk, the sole or the pose changes the envelope.** A longer stride, a longer reach (`ReachMaxCm`), more toe pitch, a bigger sole or a new way of posing the leg can all make a leg lean further over its foot. Rerun the checks. If they fail, move the parts. Raise `ShinFloorM` only when the walk really needs it, and never by loosening `ClearCm`.
7. **The foot print follows the sole.** `RobotPrintArt` draws prints at the sole's size. If you change the sole, change the prints with it.

## Automated checks

All of these run on the ASUS branch check (TeamCity `RobotDuelChecks_EditorTests`) as part of `RobotDuel.*`:

- `RobotDuel.Legs.ArmourClearsTheFoot`: every frame in `RobotDuelData.json`, on walker, strider and paws legs, is walked through running, braking, turning on the spot and at speed, strafing, sidestepping, reversing, crawling, stop-and-go, a dash and a shove. It runs at three paces and three frame rates, on firm ground, mud and ice, and on 14° slopes up, down and across. Every frame, each leg is posed as the game poses it, and every shell is measured against the sole with a box-against-box (separating axis) test. A failure names the robot, the part, the move and how deep it cut. The test also checks that leg tiles match `TileCount`, and that the old layout would have been caught.
- `RobotDuel.Legs.BoxGap`: the measure itself on known boxes.
- `RobotDuel.Gait.*`: planted feet hold, soft ground slides a little, prints show the slide.

The check covers each leg's own shells against its own sole. It does **not** cover one leg against the other leg (feet crossing in a hard strafe), arms or guns against the legs, or the leg's own structure. Look at those in the game.

## Looking at it in the game

The automated check is necessary but not enough. Before you call a robot done:

- In PIE, slow the game down with the console command `slomo 0.25`. Put the chase camera low, beside the feet.
- Walk, run, brake hard, reverse, turn on the spot, sidestep both ways, and walk up, down and across a slope on a map with terrain. Walk on soft ground too (mud, sand or snow), where the feet twist as the hull turns.
- Watch the top of the toes and the heel while the foot is planted, at toe-off and just before landing.
- Do it with the smallest and the largest frame on the legs you changed (Panther and Titan for walkers).
- For a visual change, attach before/after screenshots to the PR (see CONTRIBUTING.md).

## Checklist: new or changed robot

- [ ] Leg plates and guards are in `RobotLegFit::Shells`, not added by hand in `BuildModel`.
- [ ] Nothing below the knee is lower than `ShinFloorM`. Heights are in metres, not only shares of `Hip`.
- [ ] Tiles are axis-aligned. Turned parts are guards (`bTile = false`).
- [ ] `TileCount` matches the number of leg tiles. The HUD picture (`RobotBodyIconArt.cpp`) matches the model.
- [ ] If you added a leg type: it is in `RobotLegFit::ELegs`, `Sole`, `Shells` and `Walk` (rest positions as in `BuildModel`), and in `LegFitLegs` in the test.
- [ ] If you changed the walk, the sole or the pose: `RobotDuel.Gait.*` and `RobotDuel.Legs.*` pass, and the PR says how the lean changed.
- [ ] TeamCity `RobotDuelChecks_EditorTests` passed on the exact commit of the PR.
- [ ] Looked at it in the game at `slomo 0.25`, with the smallest and largest frame: planted, toe-off, landing, turning, strafing, slopes, mud.
- [ ] No leg crosses the other leg in a hard strafe, and no arm or gun hits a leg (not covered by the automated check).
- [ ] Before/after screenshots are in the PR for visual changes.

## What went wrong (December 2026)

On every frame with walker legs, the lower shin plates (front and side) started at `Hip * 0.125`, between 21 and 36 cm above the ankle. The foot is 22 cm deep. When the leg leaned forward over its planted foot, the plates' lower edges swept down through the toes. The Aegis frame's low shin guard (`Hip * 0.08`) did the same on both walker and strider legs. Strider and paw plates sit high on the leg and were never affected.

The fix moved those parts' lower edge to 0.72 m (`ShinFloorM`). It also moved all stepping-leg plates and guards into `RobotLegFit`, so the build and the check share one description, and added `RobotDuel.Legs.ArmourClearsTheFoot`. The check finds every walker cutting 21 to 29 cm into the foot with the old layout, and at least 4.8 cm of clearance with the new one.
