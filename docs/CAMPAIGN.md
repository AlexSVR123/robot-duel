# Bot campaign

A campaign is a run of 5 to 7 fights against bots for a person playing alone. The robot keeps what it earned from one fight to the next, and the run ends at the first loss or after the last fight. Then nothing of it remains but pilot experience, cosmetics and the record. This follows the progression model in issue #13: every frame is open, strength exists only inside a match (#130), and a run is strength that lasts a few matches.

Data: `campaigns` in `Content/Data/RobotDuelData.json`. Rules: `RobotCampaign.h/.cpp`. Menu page: `RobotCampaignHUD.cpp`. Test: `RobotDuel.Profile.Campaign`.

## Maps

A campaign plays wars only: the large maps with Salvage war or Sector Control. What a run carries is the war's own economy (credits, module MK, gun levels, salvage), and the arena has fixed loadouts and no shop, so it has nothing to carry.

The sample campaign, Scrap Circuit, uses six maps: salvage yard, village, city, Coral Cove, Frostpeak (3 vs 3) and MARS 2230.

## What the robot carries

After a won fight the run keeps:

- the loadout: frame, legs, reactor, armour, guns, fused guns and modules;
- module MK bought, gun levels, arm and leg MK from salvage and salvage toward the next MK;
- perk modules taken in perk rounds;
- credits, plus the credits the fight pays (`credits`);
- the damage on parts, armour plates and the pilot.

The next fight starts the person's robot from that state instead of a bare frame and the opening credits (`ARobotWar::CarriedStart`). Salvage MK and perks are applied again at the start, so the robot is the one that left the last fight. A robot that was destroyed and respawned comes back whole, as respawns do in every war. A loadout that no longer fits the data (a removed gun or frame) starts on a bare frame instead.

Only the war reads the carried robot, from a copy made when the fight starts. Combat code never reads the profile.

## Repair

Between fights the page shows the damage and its price: the war's own repair cost times the campaign's `repairPrice`. Repair takes credits. Credits short of the full price buy back that share of the damage, on every part, plate and the pilot alike.

## Enemies

Fights get harder through bot skill and then through enemy gear (`enemyGear`, the same Common +0 to Legendary +5 ladder as contracts, `ARobotDuelGameMode::GearItem`). A run opens at the lowest bot level, Rookie (`easy`, [AI.md](AI.md) "Levels"): slow to its goals and poor at aiming. From one fight to the next neither may step down, and the last fight must be harder than the first. On a large map the gear step is a floor under every item the bots' side holds (`FWarSide::Gear`), so their shop buys start from it. `FRobotCampaign::Validate` checks all this when the data loads.

## Loss and quitting

A lost fight ends the run. So does a fight that never reached its end:

- leaving it for the menu (the "Leave the match?" question says the run ends, and asks for a confirmation);
- quitting the game during it;
- a crash.

The profile marks a fight as started, and the next time the game reaches the menu it settles an unfinished fight as lost. Between fights the run survives a quit and waits on the campaign page, which shows the robot it carries, its repair price and the next enemy, with Next fight and End the run. Ending a run pays what it has won so far.

## Rewards

Paid once, when the run ends:

- the `experience` and `rewards` of each fight the run won;
- the campaign's own `experience` and `rewards` for a run that won every fight.

Rewards are cosmetic ids of the `grant` unlock type, never currency or strength. A cosmetic already owned is not granted twice. Every fight is also an ordinary match against bots, with its usual match experience, mastery and weekly contract progress.

Nothing is paid in watch mode, training fixtures, online matches, a fight whose setup was changed, or scripted and test runs: those play on a scratch profile that is never saved (`FRobotRewards::Blocked`).

## Data

| Field | Meaning |
| --- | --- |
| `id`, `name`, `desc` | campaign id and the text on the page |
| `repairPrice` | multiplier on the war's repair cost, more than 0 and at most 10 |
| `experience`, `rewards` | paid for a run that wins every fight |
| `fights` | 5 to 7 fights in order |

A fight has the fields of a contract rung (see [CONTRACTS.md](CONTRACTS.md)): `id`, `name`, `map` (1 to 7), `rule`, `teamSize`, `skill`, `allySkill`, `enemyGear`, `enemy`, `rounds`, `experience`, `rewards`, plus `credits`, the run credits a win pays. Every number here is a first guess and has not been tuned by play.

## Profile

Two optional fields of `profile.json` (see [PROFILE.md](PROFILE.md)):

- `campaignRun`: the run in progress, or missing when there is none. Only the campaign code and its page read it, and the end of a run removes it.
- `campaigns`: counts that outlive runs: `runs:<id>` runs started, `best:<id>` most fights won in one run, `done:<id>` runs that won every fight.

`runs:<id>` gives the playtest number to watch: the share of players with at least two runs of a campaign.

## Co-op

Not yet. A run holds one robot, the local player's, and the campaign plays offline only. A second seat would add a second `FRobotRunRobot` to the run and a carried start for the second player's side.

## Review

- `rd.MenuPage 7` opens the campaign page; `rd.CampaignPreview <n>` shows it as if a run had won n fights with a damaged robot (display only, `-1` returns to the profile).
- `rd.Campaign [n]` starts campaign n, or the open run's next fight, from the menu. `rd.CampaignWin [lose]` ends the fight under way. Both are Development only.
- Test: `UnrealEditor-Cmd.exe RobotDuel.uproject -ExecCmds="Automation RunTests RobotDuel.Profile.Campaign; Quit" -unattended -nullrhi -nosteam`.
