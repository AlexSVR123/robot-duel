# The garage

Refs #131. Robots of the pilot's own: each one has a name, its own look, a record of the matches it flew and a saved build for the war shop. A garage robot never fights with different numbers: it is built on one of the preset robots and gets exactly what anyone who picks that preset gets, on basic gear (see the progression model in #13 and the rule in #130).

Code: `RobotGarage.h` / `RobotGarage.cpp` (rules, the match it is flown in), `RobotGarageHUD.cpp` (the menu page), `RobotShopHUD.cpp` (the saved build in the shop); test `RobotDuel.Profile.Garage`.

## Rules in the data

`garage` in `Content/Data/RobotDuelData.json`:

| Field | Meaning |
| --- | --- |
| `slots` | how many robots a pilot can keep (6) |
| `nameLength` | the longest name, in characters (20) |
| `killsPerMark` | kills for one mark on the robot's name plate (5) |
| `maxMarks` | the most marks a plate shows (10) |
| `buildSteps` | the longest saved build (24) |

## A robot

Kept in the pilot profile (see [PROFILE.md](PROFILE.md)), field `garage`, a list of objects:

| Field | Meaning |
| --- | --- |
| `id` | `r1`, `r2`, ...; never reused while the profile lives (`garageNext` holds the next number) |
| `name` | as typed: printable characters, spaces folded, cut to `nameLength` |
| `preset` | the preset it is built on: the preset's `id`, or its name when it has none |
| `frame`, `legs` | the preset's frame and legs when the robot was built; used to find the preset again if the data renames it |
| `look` | its own slots: `paint:<frame>`, `finish:<frame>`, `gun:<gun>` to an item id |
| `record` | `matches`, `wins`, `kills`, `parts`, `damage` |
| `build` | the saved build, a list of step tokens (below) |
| `created` | when it was built (UTC, ISO 8601) |

Fields a robot does not know are kept, as everywhere in the profile. An entry without an id or a preset, or with an id already used, is dropped when the profile is read.

A robot whose preset is no longer in the data stays in the garage and keeps everything, but the menu does not offer it until it is built on another preset.

## The page

Main menu, Hangar, Garage tab (`rd.MenuPage 5 3` in a Development build).

- **New robot** builds a robot on the robot chosen for the match and opens its name. It starts in what the pilot wears today on that frame and its guns.
- **Name**: click it, type, Enter saves, Esc cancels. Ctrl+V pastes.
- **Built on** steps through the presets. Name, look, record and build stay.
- **Look**: paint, finish and one skin per gun of the preset. A slot offers only the items that fit it and are earned or owned now (the rules in [COSMETICS.md](COSMETICS.md)). Banner and title belong to the pilot and are worn by every robot.
- **Record**: matches, wins, kills, parts destroyed, damage dealt and marks.
- **Saved build**: the steps in order, **Save last war's purchases** and **Clear build**.
- **Fly it in the next match** chooses it for the next match. **Delete robot** asks for a second click within four seconds.

While the page is open the robot on show is the selected garage robot in its own look. The robot chosen for the match is put back when the page is left.

## Choosing a robot

Where the blue robot is chosen today (match setup, the online lobby), the choices are: every garage robot, then Random, then every preset. Presets stay as they were. A garage robot shows as `Name (Preset)`.

Test duels keep their kit robots and never fly a garage robot. Watch mode has no robot of the person's own.

## What counts for the record

The record grows on the owner's own PC when the match ends, at the same moment as experience (`ARobotDuelGameMode::OnLocalReward`, after `AwardLocalPlayer` has passed the same checks). The garage checks again and adds nothing for:

- watch mode,
- training (the menu's own session),
- test duels,
- scripted review and test runs (`FRobotRewards::Blocked`),
- a match flown in a preset.

A win is the robot's team winning. Kills, parts destroyed and damage are the robot's own tally. Leaving a match early adds nothing, the same as experience.

## Saved build

A build is a list of shop steps for the wars on the large maps:

| Token | Step |
| --- | --- |
| `gun:<mount>:<gun>` | buy a gun for a mount |
| `mod:<module>` | fit a module |
| `mk:<module>` | the next MK level of a module (one token per level) |
| `fuse:<mount>:<a>+<b>=<result>` | fuse two guns into the result on that mount |

During a war the garage watches the person's own side and notes each step the shop took (`FRobotGarage::Purchases`): a gun that appeared on a mount, a module fitted, an MK level bought. Repairs, salvage and perks are not shop steps. When the match ends those steps are kept until the game closes; on the garage page **Save last war's purchases** puts them into the selected robot.

In a war flown in a garage robot that has a build, the shop shows a strip above its list: the robot's name, the next step and its price, and **Show in the shop**, which opens the mount, the module or the recipe of that step. The next step is the first one in order that the side has not taken and that the shop sells now (`FRobotGarage::NextStep`); a step the person cannot afford yet is still the next one, and a step the shop refuses outright is passed over. The person still buys every step. The build is only read: it asks the shop for a quote (`ARobotWar::Quote`) and changes no price, no credits and no loadout.

## Online

A client tells the host which preset it flies, and the robot's name and marks (`ARobotPlayerController::ServerPickRobot`, only in the lobby and between matches). The host cleans the name, keeps the marks within `maxMarks`, and shows them; it stores nothing and never writes anyone's garage. The look goes the way every look goes ([COSMETICS.md](COSMETICS.md)): the client sends what it wears, which for a garage robot is that robot's own slots and the pilot's banner and title. The robot's name and marks travel in the robot's spawn record (`FRobotNetLook`), so every pilot sees them on the name plate, the target panel, the lobby and the results. Each PC adds to its own record.

## The boundary

The game mode holds only `FRobotGaragePick` values (id, name, preset index, marks) that `RobotGarage.cpp` copies out of the profile. Only `RobotGarage.cpp`, `RobotGarageHUD.cpp`, `RobotCosmetics.cpp` and the hangar page read the garage in the profile; the shop reads the session copy (`FRobotGarage::BuildInPlay`). Combat code never includes `RobotProfile.h` or names the garage: `RobotDuel.Profile.Garage` scans the combat files for it.

## Not tested

- Online: another pilot seeing a garage robot's name, marks and look, on the host and on a second client.
- Marks are drawn on the name plate, the target panel and the garage page; nothing is painted on the robot's hull.
- Typing a name with a Russian keyboard layout, and pasting.
- The shop strip in a real war, and **Show in the shop** for a fusion step.
- A played match end to end, and a packaged build.
