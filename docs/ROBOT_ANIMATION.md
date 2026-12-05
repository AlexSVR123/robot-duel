# Robot animation: legs, knees, hips, feet and armour

Read this before you design a new frame, hull or leg type, or change how a robot's legs are built or how it walks. It explains how a stepping leg moves, where parts may and may not go, how much room the hull must leave over the hips, and which checks catch mistakes. The checklist at the end is the short version.

## How a stepping leg moves

Walkers, striders and paws step; tracks and hover pods do not. For a stepping leg:

- **The walk** (`RobotGait.h/.cpp`) decides where each foot is in the world, its heading, and its pitch. A planted foot belongs to the ground. It stays where it was put down while the hull travels and turns over it. In the swing it lifts, tips toes down (up to 15°) as it peels off, and toes up (up to 8°) before the heel lands. On mud, sand, snow and ice a planted foot is also twisted round by up to 0.5 rad as the hull turns.
- **The body** rides on the legs (`FRobotGait::BodyCm`). It sinks when a leg reaches far out, so that the reaching foot can still touch the ground, and the foot in the swing lifts towards the hull. Either way a foot is often much closer to its hip than the leg is long: by up to about half the hip height.
- **The pose** (`ARobotPawn::UpdateGait`, using `RobotLegFit::Pose`) draws each leg as two bones that fold at a knee half way up (`RobotLegFit::Knee`). The leg pivot (`leg_N`, or `leg_N_K` for paws) is the shin: it sits at the ankle and stands on the foot. The thigh has its own pivot at the knee (`thigh_N`, `thigh_N_K`). The knee folds just as far as the top of the thigh must come down to stay **on the hip**: forward like a person's on walkers and striders, back like a cat's hock on paws, always in the plane of the leg and the hull's forward. The sole has its own pivot at the ankle (`sole_N`, `sole_N_K`). It does not follow the leg: it lies flat on the ground, or on the slope, with the foot's heading and pitch.

So the shin and its sole turn against each other on every step, and the thigh turns about the hip. The walk lets a shin lean a long way over its own foot, and the knee fold a long way:

| Legs | Most lean of the shin over the sole seen by the check | Most fold of the knee | Most turn of the thigh from upright |
| --- | --- | --- | --- |
| Walker | 66° to 74° | 98° to 111° | 67° to 77° |
| Strider | 70° to 78° | 103° to 119° | 68° to 75° |
| Paws | 80° to 98° | 115° to 130° | 79° to 97° |

(All frames, the hardest moves on 14° slopes; in a run on flat ground the thigh turns about 40°.)

Anything bolted to the lower leg sweeps over the top of the foot as the shin leans. A plate hung too low passes through the toes at every stride. Anything on the thigh swings round the hip as the knee folds, and its top corners rise into the hull. A leg with no knee was worse: drawn stiff from the foot towards the hip, its top was pushed up into the hull by however much closer the foot came. Both bugs were fixed (see *What went wrong* below).

## Where leg parts live

| What | Where |
| --- | --- |
| Plates (tiles) and fixed guards on a stepping leg, the sole box, the keep-out heights, the hull's room over the hip | `RobotLegFit::Shells`, `RobotLegFit::Sole`, `RobotLegFit::ShinFloorM`, `RobotLegFit::HipRoomM` in `Source/RobotDuel/Public/RobotLegFit.h` and `Private/RobotLegFit.cpp` |
| The leg's own structure: thigh and shin meshes, the cat's upper and lower leg, and the knee | `RobotLegFit::Bones`, `RobotLegFit::Knee` |
| Building them on the robot | `ARobotPawn::BuildModel` calls `AddLegParts`, which puts what rides on the thigh (`FShell::bThigh`) on the knee's pivot. Do not add a bone, plate or guard to a stepping leg here by hand. |
| Other structure: the hock drum on paws, the Aegis actuator rods across the knee | `ARobotPawn::BuildModel`; `UpdateGait` re-aims the rods as the knee folds |
| Posing legs, knees and soles every frame | `ARobotPawn::UpdateGait` → `RobotLegFit::Pose` |
| The walk itself | `RobotGait.h/.cpp`, tested by `RobotGaitTest.cpp` |
| The HUD robot picture | `RobotBodyIconArt.cpp` mirrors the model by hand. Keep it in step. |
| Tile count used by the stats | `URobotDuelDataSubsystem::TileCount` (walker 10, strider 4, paws 8 leg tiles) |

## Rules

1. **Only the ankle may enter the foot.** The foot of the shin, the paw strut and the ankle joint are the part the foot is built round. Every plate, guard, bracket or decoration on a stepping leg must stay at least `RobotLegFit::ClearCm` (1 cm) clear of the sole in every pose.
2. **Below the knee, nothing comes lower than `ShinFloorM` (0.75 m above the ankle).** This is a height in metres, not a share of the hip height. The sole is the same size, 1.0 × 0.65 × 0.22 m (paws 0.6 × 0.45 × 0.2 m), on every frame, so a short-legged frame such as the Panther needs the same clearance as a Titan. The old layout put the shin plates at `Hip * 0.125`. That was 21 cm on a Panther and 36 cm on a Titan, and both cut into the foot. The knee leans the shin further over the foot than the stiff leg did, so the floor went up from 0.72 m.
3. **Put every leg bone, plate and guard in `RobotLegFit`** (`Bones`, `Shells`). Then the build and the check read the same numbers. A frame-specific part (such as the Aegis knee and shin guards) goes there behind a flag. Structure that cannot reach the foot or the hull (for example the Aegis actuator rods, from 0.88 m up to three quarters of the hip height) may stay in `BuildModel`. Say why in a comment.
4. **Nothing crosses the knee.** A part is either on the thigh (`bThigh`, from `Knee.AtM + Knee.GapM` up) or on the shin (up to `Knee.AtM - Knee.GapM`), never both: a plate across the knee is cut in two when it folds. Plates on the thigh and the shin that face the same way must also stand apart sideways (the thigh's side plate is outboard of the shin's), or they pass through each other as the knee folds past 90°.
5. **The top of the leg stays on its hip.** The hip is the point the hull is built round (`Rest` plus `BodyCm`, at `(0, ±0.32 W)` under the hull, paws also `±0.35 D` fore and aft). Pose every stepping leg with `RobotLegFit::Pose`: a leg drawn as one stiff rod from the foot is pushed up into the hull whenever the body rides down.
6. **The hull leaves `HipRoomM` (0.40 m) of room over each hip.** The thigh turns about the hip, so the corners at its top and the tops of the thigh plates swing up at the front, the back or the side: about 0.2 m in a run on flat ground, up to 0.38 m in the hardest moves on a slope. Over the thigh's footprint (about 0.65 m fore and aft and 0.8 m across, centred on the hip) the underside of the hull must be at least that high above the hip, or open: a hip well cut into the hull, an open waist under a narrow pelvis, or a hip drum round the hip's axis for the thigh to turn in. Cut the hull, not the leg.
7. **Tiles lie square on the leg.** `AddPlate` picks its own orientation and ignores rotation. A turned part must be a guard (`bTile = false`).
8. **Keep counts and pictures in step.** If the number of leg tiles changes, change `TileCount`. If plate positions change, change the HUD picture in `RobotBodyIconArt.cpp`.
9. **Changing the walk, the sole, the knee or the pose changes the envelope.** A longer stride, a longer reach (`ReachMaxCm`), a lower body, more toe pitch, a bigger sole, a knee moved up or down or a new way of posing the leg can all make a shin lean further over its foot or a thigh turn further under the hull. Rerun the checks. If they fail, move the parts or cut the hull. Raise `ShinFloorM` or `HipRoomM` only when the walk really needs it, and never by loosening `ClearCm` or `HipHoldCm`.
10. **The foot print follows the sole.** `RobotPrintArt` draws prints at the sole's size. If you change the sole, change the prints with it.

## Kneeling

A frame with `kneel` timings in the data (`chassis.<id>.kneel`: `down` and `up` seconds, issue #158) can go down on
both knees on walker legs; today only the Brawler (0.8 s down, 1.0 s up). It kneels as a machine would, not as a
person squats: the hips drop straight down, the knees fold forward to the ground, the toes stay planted and the soles
roll heel-up behind them. Striders and paws do not kneel (a hock folds the wrong way for it).

- **The pose** (`RobotLegFit::Kneel`) is searched for, not drawn by hand: for a toe pitch of 50 to 80 degrees and the
  knee from 5 cm above the ground up, the leg is posed with `RobotLegFit::Pose` (the top of the thigh stays on the hip,
  rule 5) and the lowest pose is kept whose lowest bone or plate stays `KneelFloorCm` (2 cm) off the ground. The robot
  rests on its front shin plates, like knee pads. For the Brawler the hips come down 0.91 m (2.5 m to 1.59 m), the knee
  folds about 102 degrees and the cockpit drops from about 5.2 m to about 4.3 m.
- **Going down and getting up** (`RobotLegFit::KneelAt`, weight `FRobotKneel::Weight`, a smooth step of the posture
  clock): the drop, how far the ankle moves back under the hull and the toe's pitch go with the weight. The ankle's
  height follows the toe on the ground, plus a lift of up to `KneelLiftCm` (6 cm) half way, so the toe never digs in.
  `UpdateGait` applies it on top of the walk: the foot back along the hull's forward and up, the sole pitched toe down,
  the hips and the torso pivot lowered. The hull's hit zones go down with the torso; the body box that meets the world
  does not change.
- **The cabin** goes down with the hull. The cockpit's walk bob (`RobotCockpit.cpp`) leaves the kneel out, so the
  view does not bob or settle as the robot goes down.
- **The price** (`FRobotKneel`, `RobotKneel.h`): a robot that wants to kneel first stops (below 0.6 m/s), no gun
  fires while it goes down or gets up, and while it is down or on the way the legs hold the hull: no walking, strafing
  or turning the hull, only the torso twists. Dash and pounce wait until it is up. Kneeling is offline only.

`RobotDuel.Legs.Kneel` checks every frame on walker legs: the pose exists for a frame with `kneel` timings, its drop is
30 to 45% of the hip height, its lowest part 2 to 3 cm off the ground with the knee no higher than 50 cm, the knee folds
80 to 115 degrees and the toe pitches 50 to 80. It also walks 51 steps of the blend each way: plates stay off the
ground on the way and bones and plates at the end, the toe stays within 6.5 cm of the ground and never below it, the
sole and knee gaps hold `ClearCm`, the thigh stays on its hip and nothing rises into the hull. Strider and paws must
not kneel. `RobotDuel.Kneel.Price` checks the price, `RobotDuel.Kneel.AiRule` the pilot's rule ([AI.md](AI.md)).

## Automated checks

All of these run on the ASUS branch check (TeamCity `RobotDuelChecks_EditorTests`) as part of `RobotDuel.*`:

- `RobotDuel.Legs.ArmourClearsTheFoot`: every frame in `RobotDuelData.json`, on walker, strider and paws legs, is walked through running, braking, turning on the spot and at speed, strafing, sidestepping, reversing, crawling, stop-and-go, a dash and a shove. It runs at three paces and three frame rates, on firm ground, mud and ice, and on 14° slopes up, down and across. Every frame, each leg is posed as the game poses it, and every shell is measured against the sole, and every shell on the thigh against every shell on the shin, with a box-against-box (separating axis) test. A failure names the robot, the parts, the move and how deep they cut. The test also checks that leg tiles match `TileCount`, and that the old shin plates would have been caught.
- `RobotDuel.Legs.HipStaysOutOfTheHull`: the same walk. Every frame, the top of the thigh must be within `HipHoldCm` (0.5 cm) of its hip whenever the foot is within reach, and no corner of a bone, plate or guard may rise above the hip by more than `HipRoomM`. A failure names the robot, the part, the move and how high it came. The test also checks that the old stiff leg would have been caught (on the Brawler it left its hip by a metre).
- `RobotDuel.Legs.BoxGap`: the measure itself on known boxes, and the knee on known poses: a straight leg stays straight, a near foot folds the knee forward (a hock back) with the top on the hip, a foot out of reach leaves the leg straight and short.
- `RobotDuel.Gait.*`: planted feet hold, soft ground slides a little, prints show the slide.

The checks cover each leg's own shells against its own sole and across its own knee, and how high the leg comes under the hull. They do **not** see the hull's art: they measure the room the leg needs (`HipRoomM`), and the hull must leave it (rule 6). They also do not cover one leg against the other leg (feet crossing in a hard strafe), arms or guns against the legs, the bones against the foot, or the Aegis actuator rods. Look at those in the game.

## Looking at it in the game

The automated check is necessary but not enough. Before you call a robot done:

- In PIE, slow the game down with the console command `slomo 0.25`. Put the chase camera low, beside the feet.
- Walk, run, brake hard, reverse, turn on the spot, sidestep both ways, and walk up, down and across a slope on a map with terrain. Walk on soft ground too (mud, sand or snow), where the feet twist as the hull turns.
- Watch the top of the toes and the heel while the foot is planted, at toe-off and just before landing.
- Watch the hips from the side and from below: the hip joint stays put under the hull, the thigh turns about it, and the top of the thigh and its plates do not show through the hull, even in the deepest crouch (sidestep on a slope, a hard reverse). Watch the knee: the plates above and below it do not pass through each other, and the Aegis actuators stay on both bones.
- Do it with the smallest and the largest frame on the legs you changed (Panther and Titan for walkers).
- For a visual change, attach before/after screenshots to the PR (see CONTRIBUTING.md).

## Checklist: new or changed robot

- [ ] Leg bones, plates and guards are in `RobotLegFit::Bones` and `RobotLegFit::Shells`, not added by hand in `BuildModel`.
- [ ] The leg bends at `RobotLegFit::Knee` and is posed with `RobotLegFit::Pose`: the top of the thigh stays on the hip. No stepping leg is posed as one stiff rod.
- [ ] Nothing crosses the knee: each part is on the thigh or on the shin, clear of the knee by `Knee.GapM`, and thigh and shin plates that face the same way stand apart sideways.
- [ ] Nothing below the knee is lower than `ShinFloorM`. Heights are in metres, not only shares of `Hip`.
- [ ] The hull leaves `HipRoomM` (0.40 m) of room above each hip over the thigh's footprint: a hip well, an open waist or a hip drum the thigh turns in. The hull is cut for the legs, not the legs shortened for the hull.
- [ ] Tiles are axis-aligned. Turned parts are guards (`bTile = false`).
- [ ] `TileCount` matches the number of leg tiles. The HUD picture (`RobotBodyIconArt.cpp`) matches the model.
- [ ] If you added a leg type: it is in `RobotLegFit::ELegs`, `Knee`, `Bones`, `Sole`, `Shells` and `Walk` (rest positions as in `BuildModel`), and in `LegFitLegs` in the test.
- [ ] If you changed the walk, the sole, the knee or the pose: `RobotDuel.Gait.*` and `RobotDuel.Legs.*` pass, and the PR says how the lean, the knee's fold and the rise under the hull changed.
- [ ] TeamCity `RobotDuelChecks_EditorTests` passed on the exact commit of the PR.
- [ ] Looked at it in the game at `slomo 0.25`, with the smallest and largest frame: planted, toe-off, landing, turning, strafing, slopes, mud; and the hips and knees from the side and from below in the deepest crouch.
- [ ] No leg crosses the other leg in a hard strafe, and no arm or gun hits a leg (not covered by the automated check).
- [ ] Before/after screenshots are in the PR for visual changes.

## What went wrong (December 2026)

On every frame with walker legs, the lower shin plates (front and side) started at `Hip * 0.125`, between 21 and 36 cm above the ankle. The foot is 22 cm deep. When the leg leaned forward over its planted foot, the plates' lower edges swept down through the toes. The Aegis frame's low shin guard (`Hip * 0.08`) did the same on both walker and strider legs. Strider and paw plates sit high on the leg and were never affected.

The fix moved those parts' lower edge to 0.72 m (`ShinFloorM`). It also moved all stepping-leg plates and guards into `RobotLegFit`, so the build and the check share one description, and added `RobotDuel.Legs.ArmourClearsTheFoot`. The check finds every walker cutting 21 to 29 cm into the foot with the old layout, and at least 4.8 cm of clearance with the new one.

Later the same month the hip joints were seen riding up into the hull as a robot walked (issue #88). The legs had no knee: `RobotLegFit::Pose` drew each leg as one stiff rod from the foot towards the hip, always as long as the hip is high. But the walk lets the body ride down over a reaching leg and lifts the other foot towards the hull, so the foot is often much closer to its hip than that. The top of the leg, with the hip joint on it, was pushed up into the hull by the difference: 0.6 to 1.3 m on walkers, up to 1.45 m on paws, in hard moves.

The fix gave every stepping leg a knee half way up (`RobotLegFit::Knee`, where the thigh and shin meshes already overlap and the HUD picture already drew a joint) and a thigh pivot on it. `RobotLegFit::Pose` now folds the knee until the top of the thigh is on the hip. Plates were kept off the knee (the walker's calf plate and the Aegis knee guard used to cross it), the thigh's side plate moved outboard of the shin's, the Aegis knee guard was narrowed, the cat's single tipped strut became an upper and a lower leg with a hock drum, and the shin floor went up to 0.75 m because the shin now leans further over the foot. `RobotDuel.Legs.HipStaysOutOfTheHull` was added. The check finds the stiff leg 0.6 to 1.45 m off its hip, and the leg with a knee on its hip in every frame, with at least 2.4 cm between every plate and the foot, at least 1.5 cm across the knee, and nothing more than 0.38 m above the hip. Room over the hips is now a rule for the hull (rule 6); the check does not see the hull art, so the existing hulls were not changed by it.
