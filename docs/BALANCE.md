# Combat balance

The balance study behind these numbers is a separate document. This file lists the knobs in the data and how to measure them.

## Goals

- Equal loadouts kill each other in 5 to 8 s of perfect aim at every stage of a match.
- The strongest bought loadout kills no more than about 2x faster than the weakest.
- Every fusion is a step up from its stronger input, never a step down, at every MK level.
- A good shot (cockpit, rear) is worth more than a tier of gear.

## Robot movement pace

Robot locomotion defaults to **85% of original speed and acceleration** (15% slower).
Reverse and sidestep ratios, load/upgrade/damage modifiers and time to reach cruising speed stay the same.
Hull/torso/gun turning, camera/mouse response, weapon fire rate, projectile speed, cooling, cooldowns and
match/economy clocks keep their existing rates. This is locomotion tuning, not global slow motion.

Open Settings, then **Ctrl+Shift+H** to open the developer page introduced in #148. Its
**Robot movement speed** row changes pace from **50% to 100% in 5-point steps**. Defaults restores 85%.
85% means 15% below the original speed, not 15% below the previous 70% release. The host/offline preference
is saved in `GameUserSettings.ini` under `[RobotDuel.Developer]`, `MovementPercent` (only non-default values).
The console variable `rd.MovementPercent 85` provides a session override; page changes persist.

The authored JSON keeps original motion. A baseline captured on data reload applies the chosen pace exactly
once to all five leg types, dash speed and maximum pounce distance. At 85%, dash is 20.4 m/s and pounce
reaches up to 15.3 m; vertical motion, duration and cooldown are unchanged. MULE infantry uses the same pace.
An existing robot updates only movement stats/velocity and cached movement powers; changing pace does not
rebuild parts, heal damage, reset weapons or alter heat. New purchases/spawns calculate the same pace.

Online, the host replicates its pace through the game state, including to late joiners. Clients display that
value and cannot edit the row; their saved preferences do not control the match. Client prediction refreshes
from the host pace, including replay. Network protocol **5** requires both peers to update.

`RobotDuel.Balance.MovementPace` checks the default and repeated 50/70/85/100% changes without compounding.
`RobotDuel.Balance.MovementDeveloperSetting` checks ranges, page integration and host/client precedence.
On ASUS, `rd.MovementPaceTest quit` in a disposable offline process with `-RDProfileDir=<scratch>` exercises
actual forward/reverse/strafe travel, infantry, unchanged weapon clocks and live changes without healing.
A separate host/client match and human pacing preference remain explicit gameplay acceptance checks.

## Knobs in `Content/Data/RobotDuelData.json`

| Key | Value | What it does |
| --- | --- | --- |
| `fusionRules.gainKeep` | 0.25 | Each fused gun keeps this share of the direct damage gain the fusion tree gives it over its stronger input. 1 = as authored. |
| `fusionRules.gainKeepHeavy` | 0.4 | The same for `heavyKinds` (single big hits), so sniping and artillery stay worth it. |
| `fusionRules.heavyKinds` | rail, shell | Weapon kinds that use `gainKeepHeavy`. |
| `fusionRules.minGain` | 1.05 | A fusion always does at least 5% more direct damage than its stronger input. |
| `fusionRules.heatFollow` | 0.8 | Heat per shot follows the damage scale to this power, so higher tiers sustain a little worse. |
| `rules.plateBypassMax` | 0.5 | At most this share of a piercing round's damage goes past an intact plate; the rest lands on the plate. The cap eases off as a plate is cut through. |
| `weapons.basicMg.damage` | 4.8 | The salvage war starter gun (was 3). |

Setting `gainKeep` and `gainKeepHeavy` to 1 and `plateBypassMax` to 1 gives back the old damage exactly.

## How the fusion compression works

`URobotDuelDataSubsystem::CompressFusionGains` (`RobotDuelData.cpp`) runs once when the data loads, so the shop, codex, AI and combat all see the same numbers. The weapon table in the JSON keeps the authored values that `Tools/fusion_tree.py` writes; code that reads the JSON itself calls `CompressFusionGains` to see the game's numbers. The `RobotDuel.Balance.Fusion` test checks the promises below.

- Guns are scaled tier by tier, so a tier II gun is compared with its already scaled tier I inputs.
- The gain is measured on direct damage (damage x pellets x salvo x fire rate), as the fusion tree measures it. Fire, incendiary and bomblet damage scale with it, and chain jumps follow the direct damage. These traits ride on top of the direct gain, as they did before.
- A fused gun starts one MK below its inputs (`FusedLevel`) and a low-DPS input gains 10% per MK instead of 4%, so the scale is also kept high enough that the fused gun matches its stronger input at every MK level. Which guns count as low-DPS is decided by their authored damage, as before.

With these values each fused gun does 5% to 29% (median 10%) more direct damage than the stronger input of its best recipe, against 9% to 90% (median 32%) before. Weaker recipes for the same gun give bigger steps, as before.

Known, and older than this change: counting bomblets, the Thunder mortar does about 0.6x the damage of the cluster launcher it is fused from, and the Earthshaker about 0.65x the carpet launcher.

## Drone armour

Guns grow through a match (fusion tiers, MK levels, grades), and drone hit points used to stay fixed, so late in a war any
tier III gun swatted drones in a burst or two. Now a drone grows with its own robot (`ARobotDrone::GearScale`,
`RobotModules.cpp`):

- Hit points x the tier factor of the robot's best gun x that gun's MK and grade damage bonus, between 1 and `maxScale`.
  The tier factors follow the median gun DPS growth per tier after the fusion compression (x1.31, x1.44, x1.58), so a
  drone lasts about as long against the median gun of its owner's tier at every stage. A refit (a new fused gun, a level
  bought) rebuilds the drones with the new factor and keeps their damage share.
- The robot's defensive modules cover its drones too, with the same rules as its plates and field:
  - **Deflector coating**: a bullet or rail round glances off a drone with `deflectChance` x the coating's ricochet bonus
    (MK1..3: 15/22/30%) and only scrapes it (`rules.ricochet.scrape`).
  - **Reactive armour**: each drone carries one reactive charge; the first hit of at least `reactiveMin` loses the
    module's cut (45/55/65%). A rebuilt drone has a fresh charge.
  - **Energy shield**: each drone has its own field of `fieldShare` of the robot's field hit points and recharge, with the
    robot field's pass and drain rules (lasers and rails partly burn through, flames pass).
- Kamikaze drones (flying bombs) get the hit point factor only, unless `bKamikazeModules` is set.

| Key in `rules.droneArmor` | Value | What it does |
| --- | --- | --- |
| `tierHp` | 1, 1.3, 1.45, 1.6 | Hit point factor by the best gun's fusion tier 0, I, II, III. |
| `levelFollow` | 1 | Share of that gun's MK / grade damage bonus that drones get as hit points. |
| `maxScale` | 2.5 | Cap on the whole hit point factor. |
| `fieldShare` | 0.2 | Each drone's field as a share of the robot's field (MK1..3: 32/44/60 hit points). |
| `deflectChance` | 1.5 | Glance chance per point of the coating's ricochet bonus. |
| `reactiveMin` | 18 | Smallest hit that sets the reactive charge off (the plates use the same 18). |
| `bKamikazeModules` | false | Whether flying bombs get the defensive modules too. |

The `RobotDuel.Balance.DroneArmor` test keeps `tierHp` within 15% of the median gun DPS growth of each tier and checks
the deflector, reactive charge and field rules. The console variable `rd.DroneArmor 0` turns all of it off, for an A/B
bot match in one build.

## Measuring

Bot matches print one `BOT_MATCH` line each (`RobotBotMatch.cpp`). The balance fields:

| Field | Meaning |
| --- | --- |
| `timed_kills` | Kills where the victim was seen taking damage first |
| `ttk_median_s` | Median time from a robot's first hit (any part, plate or pilot) to its death |
| `ttk_burst_median_s` | Median time from the last moment the victim was above 75% health (`Health01`) to its death |
| `quick_kills` | Kills within 1 s of the first hit |
| `tier_kills` | Kills where the killer's best gun tier was above / equal to / below the victim's |
| `first_kill` | Side that scored the first kill credited to an enemy (compare with `result` for snowball) |
| `hot` | Share of firing time with the core or a gun overheated, per side |
| `tier1_s` .. `tier3_s` | Seconds until a side first carried a gun of that tier (-1: never) |
| `drones_down` | Drones shot down by an enemy, lost by blue / red (kamikaze drones are left out) |
| `drone_ttk_median_s` | Median time from a drone's first hit to its loss |
| `drone_life_median_s` | Median time from a drone's launch to its loss |
| `drone_hp_median` | Median full hit points of the drones lost |
| `drone_ttk_by_tier` | Median first-hit-to-loss time and count, by the killer's best gun tier (`t0:median/count,...`) |
| `kill_times` | The first 25 kills as first-hit/burst seconds, then `+N` for the rest |

A life follows a robot through war refits (a new pawn that keeps its damage) and ends at its death. Example (editor build):
`rd.BotMatch map=1+2+3 size=3 rule=elim time=600 speed=4 repeat=3 seed=11 quit`
