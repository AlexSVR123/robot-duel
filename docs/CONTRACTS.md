# Contracts against bots

Contracts give a person playing alone something to work through: a ladder of set fights against bots, and a few weekly contracts. Everything lives in `contracts` of `Content/Data/RobotDuelData.json`; the rules are in `RobotContracts.h/.cpp`, the menu page in `RobotContractsHUD.cpp`.

## Fairness

- The person's own robot starts every contract on basic gear, like any other match. Nothing saved in the profile reaches a fight.
- Only the bots' side gets a higher gear step, using the same Common to Legendary ladder as the host's private handicap setting (`ARobotDuelGameMode::GearItem`). This is arena only: a large map starts everyone on a bare frame and ignores gear.
- A contract pays pilot experience and cosmetic ids (items with the unlock type `grant`). No currency, no random box, no strength, and nothing earned is ever taken back.

## Ladder

One rung is a map, a rule, a team size, a bot skill, an enemy gear step and the preset the enemy flies. Rungs are cleared in order; a cleared rung can be replayed for the ordinary match experience. Difficulty rises through bot skill first and through enemy gear only after the top skill. `FRobotContracts::Validate` checks this when the data loads and in the test.

| Field | Meaning |
| --- | --- |
| `map` | 0 arena, 1 salvage yard, 2 city, 3 village, 4 Frostpeak, 5 Cinderwake, 6 Coral Cove, 7 MARS 2230 |
| `rule` | `elimination` (arena), `salvageWar` or `sectorControl` (large maps) |
| `teamSize` | 1, 3 or 5 |
| `skill`, `allySkill` | a key of `ai`: easy, normal, hard |
| `enemyGear` | 0 Common +0 to 9 Legendary +5, arena only |
| `enemy` | preset name, empty for a random one |
| `rounds` | Salvage war kills to win |
| `experience`, `rewards` | paid once, on the first clear |

The gear steps and experience numbers are a first guess and have not been tuned by play.

## Weekly contracts

`perWeek` contracts of the `weekly` pool are offered each week, in rotation, so the same week always offers the same ones. A week runs Monday to Sunday by the PC's own clock, which works offline; changing the clock changes the week and that is accepted. An unfinished contract stays open for `stackWeeks` weeks, the week it was offered included, so a missed day or a missed week loses nothing. `weeklyMilestones` grant a cosmetic when enough weekly contracts have been finished over the whole career.

Metrics: `wins`, `matches`, `damage`, `kills`, `parts`, `captures`, `contracts` (contract fights won). `mode` limits a contract to `arena`, `war` (any large map), `salvage` or `sector`.

## Where progress is kept

In the pilot profile, field `contracts`: `rung:<id>` = 1 for a cleared rung, `week:<week>:<id>` = progress, `weeklyDone` = weekly contracts finished. Granted cosmetics go to `unlocked`. Progress is counted on the person's own PC when their match ends (`ARobotDuelGameMode::AwardLocalPlayer`), in offline matches against bots only. Watch mode, training fixtures, online matches and scripted runs count nothing.

## Review

- `rd.MenuPage 6` opens the page; `rd.ContractPreview <n>` shows it with the first n rungs cleared (display only); `rd.ContractWeek <n>` uses another week number.
- `rd.Contract <n>` starts rung n from the menu whatever the profile says.
- Test: `UnrealEditor-Cmd.exe RobotDuel.uproject -ExecCmds="Automation RunTests RobotDuel.Profile.Contracts; Quit" -unattended -nullrhi -nosteam`.
