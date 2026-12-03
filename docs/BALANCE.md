# Combat balance

The balance study behind these numbers is a separate document. This file lists the knobs in the data and how to measure them.

## Goals

- Equal loadouts kill each other in 5 to 8 s of perfect aim at every stage of a match.
- The strongest bought loadout kills no more than about 2x faster than the weakest.
- Every fusion is a step up from its stronger input, never a step down.
- A good shot (cockpit, rear) is worth more than a tier of gear.

## Knobs in `Content/Data/RobotDuelData.json`

| Key | Value | What it does |
| --- | --- | --- |
| `fusionRules.gainKeep` | 0.25 | Each fused gun keeps this share of the damage gain the fusion tree gives it over its stronger input. 1 = the tree as written. |
| `fusionRules.gainKeepHeavy` | 0.4 | The same for `heavyKinds` (single big hits), so sniping and artillery stay worth it. |
| `fusionRules.heavyKinds` | rail, shell | Weapon kinds that use `gainKeepHeavy`. |
| `fusionRules.minGain` | 1.05 | A fusion always gives at least 5% more damage than its stronger input. |
| `fusionRules.heatFollow` | 0.8 | Heat per shot follows the damage scale to this power, so higher tiers sustain a little worse. |
| `rules.plateBypassMax` | 0.5 | At most this share of a piercing round's damage goes past the plate; the rest lands on the plate. |
| `weapons.basicMg.damage` | 4.8 | The salvage war starter gun (was 3). |

The compression runs once when the data loads (`CompressFusionGains` in `RobotDuelData.cpp`), so the shop, codex, AI and combat all see the same numbers. The weapon table keeps the values `Tools/fusion_tree.py` writes. Fire, incendiary and cluster damage scale with the direct damage. Fused guns never count as low-DPS for MK upgrades.

With these values each fused gun does 5% to 23% (median 9%) more damage than the stronger input of its best recipe, against 9% to 90% (median 32%) before. Weaker recipes for the same gun give bigger steps, as before.

## Measuring

Bot matches print one `BOT_MATCH` line each (`RobotBotMatch.cpp`). The balance fields:

| Field | Meaning |
| --- | --- |
| `timed_kills` | Kills where the victim was seen taking damage first |
| `ttk_median_s` | Median time from a robot's first hit to its death |
| `ttk_burst_median_s` | Median time from the last moment the victim was above 75% health to its death |
| `quick_kills` | Kills within 1 s of the first hit |
| `tier_kills` | Kills where the killer's best gun tier was above / equal to / below the victim's |
| `first_kill` | Side that scored first (compare with `result` for snowball) |
| `hot` | Share of firing time with the core or a gun overheated, per side |
| `tier1_s` .. `tier3_s` | Seconds until a side first carried a gun of that tier (-1: never) |
| `kill_times` | Every kill as first-hit/burst seconds |

Example (editor build): `rd.BotMatch map=1+2+3 size=3 rule=elim time=600 speed=4 repeat=3 seed=11 quit`
