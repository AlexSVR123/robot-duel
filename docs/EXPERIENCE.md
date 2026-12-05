# Experience per match

Issue #161. What a finished match pays a pilot in experience, why it is built this way, and how to check a change before it ships. The code is `FRobotRewards::Experience` in `RobotRewards.cpp`; the numbers are `rules.rewards` (and `rules.matchScore`, which the results table uses too) in `Content/Data/RobotDuelData.json`. [MATCH_RESULTS.md](MATCH_RESULTS.md) describes the table and its score.

## The formula

Experience = **result** + **match score × k** + **recognition**.

| Part | Arena (duel, 3v3) | Sector control | Salvage war | Data |
| --- | --- | --- | --- | --- |
| Result | win 350, loss 120 | win 230, loss 77 per minute | win 100, loss 35 per minute | `win`, `loss`; `winPerMinute`, `lossPerMinute`, up to `maxMinutes` (20) |
| Match score × k | k = 2 | k = 1.7 | k = 3 | `perScore` |
| Recognition | places 1, 2, 3: +15 / 10 / 5% of the score part; each award +3%, at most 4 awards | the same | the same | `recognition` |

- The match score is the pilot's number on the results table, so the table and the experience screen never disagree. Activity is part of the score (at most `matchScore.perActivity` = 100 points of it), not a separate payment.
- Recognition is paid only when at least `recognition.minPilots` (4) pilots are ranked. In a duel the first place is the winner anyway, and paying for it would pay the win twice.
- Recognition is at most 15% + 4 × 3% = 27% of the score part. A test keeps it at or under 30%.
- A loss pays about a third of a win in every mode (a test checks 28% to 40%).
- The experience screen shows one line per part: "Victory 350 | Match score 912 | 1st place 137 | Match awards 109".
- Sector control pays less per point and more for the result than the other large map (k = 1.7 against 3): its matches score far higher, because robots die and come back all match long, and without that a win would hardly matter there (see "A real match" below).
- Experience is still display only; rank thresholds did not change.

Tuning that came with it (in the score, so the table changed too): a salvage pickup in salvage war is worth 10 points (it used to count only towards activity). Issue #172 then raised the beacon terms: a capture is worth 100 points (was 40), a second on a control point 2 (3 when contested; was 0.8 and 1.5).

## A real match (issue #172)

The owner played Sector Control on Village (3v3 with bots, 10:32). Blue took places 1 and 2 and lost on reserves. The screen, under the numbers of the time:

| Pilot | Place | Score | Damage | K / A / D | On points | Captures |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| Blue 3 | 1 | 1,753 | 6,542 | 14 / 2 / 4 | 1:29 | 3 |
| The owner | 2 | 1,580 | 8,054 | 7 / 7 / 8 | 0:47 | 1 |
| Red 1 | 3 | 1,388 | 7,063 | 5 / 0 / 8 | 2:56 | 6 |
| Red 2 | 4 | 1,294 | 7,076 | 8 / 1 / 12 | 2:48 | |
| Red 3 | 5 | 1,192 | 4,870 | 7 / 2 / 4 | 2:17 | |
| Blue 2 | 6 | 867 | 4,266 | 3 / 4 / 8 | 2:01 | |

The owner's experience: Defeat 369, Match score 4,739, 2nd place 474, Match awards 569, together 6,151.

What it showed:

- **Beacons win the mode, and the score paid little for them.** A team loses reserves only while the enemy holds most beacons; kills and damage drain nothing. Red spent 8:01 on points against Blue's 4:17 and took about twice the captures, yet fighting earned about 2 points a second against 0.8 on a point, so the places followed the fighting. The beacon terms now pay about as much as fighting: 2 a second on a point (3 contested), 100 a capture, about what a kill is worth with its damage. Replayed with them, Red 1 moves to second, ahead of the owner.
- **The test rosters had far too little fighting for a mode with respawns.** The old hand-built Sector Control match had 600-4,200 damage and 10 deaths in 12 minutes; this one had 4,266-8,054 damage and 44 deaths in 10.5. So the score part swamped the result: a win would have paid the owner only 1.11 times more for the same play (the arena aims at 1.3-1.6), and the match paid about 585 a minute. The Sector Control roster is now at this scale, the real match is in the script too, and Sector Control pays k = 1.7 and 230 / 77 a minute: the same play pays 1.4 times more for a win, and experience per minute sits near the old formula's (371 and 446 against 346 and 462).
- **Salvage war probably has the same problem** (respawns, 10 minutes), but no real salvage war is on record yet; its roster and numbers wait for one.
- The results screen also read wrong for the losing side: "enemy reserves exhausted" on a defeat, and a team line that summed the pilots' scores (4,200 against 3,874 for the losers). The end reasons now name the team, and the team line shows what decides the mode (MATCH_RESULTS.md).

## Why not place and activity

The first idea was to pay mainly for the place on the table and for activity. Both are measured against the other pilots of the match, so the experience would follow who else was in the lobby instead of how the pilot played:

- **The same play pays differently.** Player X with the same line would earn 735 among strong pilots and 1206 among weak ones (+64%), so playing with or against strong pilots would cost experience.
- **A duel would pay the win twice.** The winner is always first, so an even duel (329 against 224 points) would pay 1248 against 396.
- **A place is a step.** Neighbouring places differ by a fixed amount even when their scores differ by one point.
- **Teammates become rivals.** The place is taken among everyone, so stealing a teammate's kill would pay better than helping.
- **Activity measures movement, not results.** Half of it is distance, chasing and time up; a passive pilot who only ran about would gain about 70 experience.
- **Easy bots guarantee first place.** Every match against rookies would pay the top place bonus.

So place and awards stay as recognition on the table and as a small share of the score part, and activity is one term of the score. Running about for activity now gains about 35 experience.

The old formula had a problem of its own: on the large maps a quarter of every war credit earned became experience, and most credits are passive income in a zone, so a pilot sitting in the salvage core out-earned everyone who fought (3879 against 2542 for the best pilot of the losing team). Credits no longer pay experience.

## Checks

`Tools/xp_sim.py` runs nine hand-built matches and one real one (issue #172) through the same score, activity, places, awards and experience as the game, with the numbers in the data file, and prints the checks below. It exits with 1 when a check fails. Run it after any change to `rules.rewards`, `rules.matchScore` or `rules.matchAwards`, or to the C++ it mirrors (copy a formula change into the script):

    python3 Tools/xp_sim.py
    python3 Tools/xp_sim.py --set rewards.perScore=2.5 --set matchScore.perPointSecond=1
    python3 Tools/xp_sim.py --markdown

`--set` tries a number without touching the data file. The rosters are written by hand: the numbers show proportions, not what a real match pays. The Village match is a real one, read off the results screen (activity as shown; captures below third place, parts and contested seconds backed out of the scores, which it reproduces).

| Check | Target | Value | |
| --- | --- | ---: | --- |
| Teammates where the lower place got more experience | 0 | 0 | ok |
| Best loser / passive winner, arena | > 1 | 2.08 | ok |
| Sniper of the losers / passive winner, sector control | > 1 | 1.05 | ok |
| Point holder of the losers / passive winner, sector control | > 1 | 1.15 | ok |
| Best loser / pilot sitting in the core (won), salvage war | > 1 | 1.71 | ok |
| Nearly the same play, won / lost (arena carries) | 1.3 to 1.6 | 1.48 | ok |
| Even duel, winner / loser | 1.3 to 1.8 | 1.78 | ok |
| Player X, the same play: weak lobby / strong lobby | 0.85 to 1.2 | 1.18 | ok |
| Running about for activity: extra experience for the passive pilot | under 60 | 35 | ok |
| Point holder / fragger of the winners, sector control | 0.8 or more | 0.92 | ok |
| Salvage collector / pilot sitting in the core, both won | > 1 | 1.43 | ok |
| The same play, won / lost (Village, real match) | 1.3 to 1.6 | 1.4 | ok |
| Village: Red 1 (6 captures) places above the owner (most damage, 1 capture) | > 0 | 1 | ok |

What the checks guard:

- Within a team, experience follows the table.
- The best pilot of the losing team out-earns a winner who did little, in every mode.
- A win still matters: nearly the same play pays 1.3 to 1.6 times more for a win, an even duel 1.3 to 1.8 times.
- The lobby matters little: the same line earns about the same among strong and weak pilots (most of the remaining 18% is the place and awards).
- Activity cannot be farmed by running about.
- Holding points pays nearly as well as fragging (0.92 of the top fragger).
- In Sector Control a win still matters at real-match scale (1.4 times for the same play), and beacon work outranks fighting of the same size (Red 1 above the owner in the Village match).
- Collecting salvage beats sitting in the core.

Experience per pilot-minute, old formula and new (the same matches):

| Match | Old | New |
| --- | ---: | ---: |
| arena_close | 180 | 196 |
| sector | 346 | 371 |
| village | 462 | 446 |
| salvage | 273 | 208 |

The salvage war pays less per minute than before; the difference is almost all the passive credit income that no longer counts.

## The test matches

"Old" is the formula before this change: arena result + 0.4 per damage + 30 per part; large maps result 150 / 50 per minute + kills, captures and 0.25 per war credit earned (credits estimated in the script). "New, by line" is what the experience screen shows. Awards: the table's awards (tiers as numbers).

#### Arena 3v3, a hard-won win (4 min)

| Pilot | Place | Score | Activity | Old | New | New, by line | Awards |
| --- | ---: | ---: | ---: | ---: | ---: | --- | --- |
| Carry (won) | 1 | 456 | 96% | 1250 | 1508 | Victory 350, Match score 912, 1st place 137, Match awards 109 | MVP, Immortal, Wrecker 1, Surgeon |
| Carry (lost) | 2 | 387 | 97% | 1020 | 1016 | Defeat 120, Match score 773, 2nd place 77, Match awards 46 | Wrecker 1, Surgeon |
| Support (won) | 3 | 311 | 81% | 880 | 1002 | Victory 350, Match score 621, 3rd place 31 |  |
| Average (lost) | 4 | 193 | 73% | 500 | 505 | Defeat 120, Match score 385 |  |
| Passive (won, hung back) | 5 | 69 | 29% | 500 | 488 | Victory 350, Match score 138 |  |
| First out (lost) | 6 | 32 | 17% | 180 | 184 | Defeat 120, Match score 64 |  |

#### The same win, but the passive pilot runs about for activity

| Pilot | Place | Score | Activity | Old | New | New, by line | Awards |
| --- | ---: | ---: | ---: | ---: | ---: | --- | --- |
| Carry (won) | 1 | 445 | 85% | 1250 | 1480 | Victory 350, Match score 890, 1st place 133, Match awards 107 | MVP, Immortal, Wrecker 1, Surgeon |
| Carry (lost) | 2 | 377 | 87% | 1020 | 994 | Defeat 120, Match score 754, 2nd place 75, Match awards 45 | Wrecker 1, Surgeon |
| Support (won) | 3 | 302 | 72% | 880 | 985 | Victory 350, Match score 605, 3rd place 30 |  |
| Average (lost) | 4 | 186 | 66% | 500 | 493 | Defeat 120, Match score 373 |  |
| Runner (won, little damage) | 5 | 86 | 46% | 500 | 523 | Victory 350, Match score 173 |  |
| First out (lost) | 6 | 30 | 15% | 180 | 179 | Defeat 120, Match score 59 |  |

#### Arena 3v3, a stomp (3 min)

| Pilot | Place | Score | Activity | Old | New | New, by line | Awards |
| --- | ---: | ---: | ---: | ---: | ---: | --- | --- |
| Best (won) | 1 | 403 | 93% | 1130 | 1375 | Victory 350, Match score 807, 1st place 121, Match awards 97 | MVP, Immortal, Wrecker 1, Surgeon |
| Second (won) | 2 | 339 | 89% | 1020 | 1117 | Victory 350, Match score 679, 2nd place 68, Match awards 20 | Immortal |
| Third (won) | 3 | 242 | 82% | 800 | 871 | Victory 350, Match score 483, 3rd place 24, Match awards 14 | Immortal |
| Best (lost) | 4 | 150 | 60% | 460 | 419 | Defeat 120, Match score 299 |  |
| Average (lost) | 5 | 86 | 41% | 290 | 293 | Defeat 120, Match score 173 |  |
| Worst (lost) | 6 | 35 | 25% | 160 | 189 | Defeat 120, Match score 69 |  |

#### Player X among strong pilots (arena 3v3, win, 5 min)

| Pilot | Place | Score | Activity | Old | New | New, by line | Awards |
| --- | ---: | ---: | ---: | ---: | ---: | --- | --- |
| Strong enemy 1 | 1 | 429 | 99% | 1170 | 1160 | Defeat 120, Match score 859, 1st place 129, Match awards 52 | MVP, Surgeon |
| Strong ally 1 | 2 | 428 | 88% | 1360 | 1343 | Victory 350, Match score 856, 2nd place 86, Match awards 51 | Immortal, Surgeon |
| Strong ally 2 | 3 | 381 | 81% | 1210 | 1149 | Victory 350, Match score 761, 3rd place 38 |  |
| Strong enemy 2 | 4 | 318 | 88% | 910 | 755 | Defeat 120, Match score 635 |  |
| Player X | 5 | 301 | 71% | 950 | 970 | Victory 350, Match score 602, Match awards 18 | Immortal |
| Strong enemy 3 | 6 | 209 | 49% | 720 | 537 | Defeat 120, Match score 417 |  |

#### Player X among weak pilots (arena 3v3, win, 5 min)

| Pilot | Place | Score | Activity | Old | New | New, by line | Awards |
| --- | ---: | ---: | ---: | ---: | ---: | --- | --- |
| Player X | 1 | 319 | 89% | 950 | 1141 | Victory 350, Match score 638, 1st place 96, Match awards 57 | MVP, Immortal, Wrecker 2 |
| Weak enemy 1 | 2 | 262 | 92% | 570 | 695 | Defeat 120, Match score 523, 2nd place 52 |  |
| Weak ally 1 | 3 | 172 | 52% | 610 | 712 | Victory 350, Match score 345, 3rd place 17 |  |
| Weak ally 2 | 4 | 150 | 50% | 540 | 660 | Victory 350, Match score 301, Match awards 9 | Immortal |
| Weak enemy 2 | 5 | 77 | 37% | 280 | 274 | Defeat 120, Match score 154 |  |
| Weak enemy 3 | 6 | 46 | 26% | 200 | 212 | Defeat 120, Match score 92 |  |

#### Duel, an even fight (2.5 min)

| Pilot | Place | Score | Activity | Old | New | New, by line | Awards |
| --- | ---: | ---: | ---: | ---: | ---: | --- | --- |
| Winner | 1 | 329 | 99% | 1020 | 1009 | Victory 350, Match score 659 |  |
| Loser | 2 | 224 | 69% | 700 | 568 | Defeat 120, Match score 448 |  |

#### Duel, a stomp (1 min)

| Pilot | Place | Score | Activity | Old | New | New, by line | Awards |
| --- | ---: | ---: | ---: | ---: | ---: | --- | --- |
| Winner | 1 | 335 | 100% | 1030 | 1020 | Victory 350, Match score 670 |  |
| Loser | 2 | 76 | 56% | 200 | 272 | Defeat 120, Match score 152 |  |

#### Sector Control 3v3 (12 min)

| Pilot | Place | Score | Activity | Old | New | New, by line | Awards |
| --- | ---: | ---: | ---: | ---: | ---: | --- | --- |
| Fragger (won) | 1 | 2206 | 86% | 7321 | 7522 | Victory 2760, Match score 3750, 1st place 562, Match awards 450 | MVP, Assassin 2, Wrecker 1, Surgeon, Streak 1 |
| Point holder (won) | 2 | 2068 | 68% | 5402 | 6943 | Victory 2760, Match score 3515, 2nd place 352, Match awards 316 | Guardian 2, Conqueror, Wingman |
| Point holder (lost) | 3 | 1601 | 61% | 3330 | 3782 | Defeat 924, Match score 2722, 3rd place 136 |  |
| Sniper (lost) | 4 | 1489 | 69% | 4273 | 3455 | Defeat 924, Match score 2531 |  |
| Charges in and dies (lost) | 5 | 473 | 48% | 1676 | 1728 | Defeat 924, Match score 804 |  |
| Passive at base (won) | 6 | 315 | 30% | 2881 | 3295 | Victory 2760, Match score 535 |  |

#### Village, Sector Control 3v3, a real match (10:32, Red won)

| Pilot | Place | Score | Activity | Old | New | New, by line | Awards |
| --- | ---: | ---: | ---: | ---: | ---: | --- | --- |
| Blue 3 | 1 | 2046 | 92% | 6151 | 5125 | Defeat 811, Match score 3479, 1st place 522, Match awards 313 | MVP, Assassin 1, Streak 1 |
| Red 1 | 2 | 1965 | 77% | 5847 | 6298 | Victory 2423, Match score 3341, 2nd place 334, Match awards 200 | Guardian 1, Conqueror |
| Owner (you) | 3 | 1702 | 83% | 4009 | 4024 | Defeat 811, Match score 2894, 3rd place 145, Match awards 174 | Surgeon, Wingman |
| Red 2 | 4 | 1622 | 79% | 5504 | 5180 | Victory 2423, Match score 2757 |  |
| Red 3 | 5 | 1480 | 75% | 5181 | 4939 | Victory 2423, Match score 2516 |  |
| Blue 2 | 6 | 1080 | 65% | 2536 | 2646 | Defeat 811, Match score 1835 |  |

#### Salvage War 3v3 (10 min)

| Pilot | Place | Score | Activity | Old | New | New, by line | Awards |
| --- | ---: | ---: | ---: | ---: | ---: | --- | --- |
| Fragger (won) | 1 | 896 | 86% | 4657 | 4412 | Victory 1000, Match score 2687, 1st place 403, Match awards 322 | MVP, Assassin 3, Wrecker 2, Surgeon, Streak 1 |
| Carry (lost) | 2 | 670 | 85% | 2542 | 2562 | Defeat 350, Match score 2011, 2nd place 201 |  |
| Salvage collector (won) | 3 | 362 | 57% | 2696 | 2139 | Victory 1000, Match score 1085, 3rd place 54 |  |
| Average (lost) | 4 | 336 | 56% | 1618 | 1358 | Defeat 350, Match score 1008 |  |
| Sits in the core (won) | 5 | 165 | 30% | 3879 | 1495 | Victory 1000, Match score 495 |  |
| Weak (lost) | 6 | 55 | 30% | 1012 | 516 | Defeat 350, Match score 166 |  |

## What to tune

- **The weight of a win.** Raise `win` / `winPerMinute` (or lower `perScore`) to make the result matter more. Order inside a team does not change. The duel and "nearly the same play" checks fail first.
- **Objectives.** `matchScore.perPointSecond`, `perContestSecond`, `perCapture` and `perLoot` move the point holder and the salvage collector against the fragger.
- **Recognition.** `recognition.first/second/third/perAward`; keep `first + perAward × maxAwards` at or under 0.3 (a test checks it), or a place becomes worth more than the play behind it.
- **Bot difficulty** is not part of the formula. A match against rookie bots pays the same per point as one against aces.
