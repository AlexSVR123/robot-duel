# Combat balance

The balance study behind these numbers is a separate document. This file lists the knobs in the data and how to measure them.

## Goals

- Equal loadouts kill each other in 5 to 8 s of perfect aim at every stage of a match.
- The strongest bought loadout kills no more than about 2x faster than the weakest.
- Every fusion is a step up from its stronger input, never a step down, at every MK level.
- A good shot (cockpit, rear) is worth more than a tier of gear.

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
| `kill_times` | The first 40 kills as first-hit/burst seconds, then `+N` for the rest |

A life follows a robot through war refits (a new pawn that keeps its damage) and ends at its death. Example (editor build):
`rd.BotMatch map=1+2+3 size=3 rule=elim time=600 speed=4 repeat=3 seed=11 quit`
