# Experience per match

Issue #161. What a finished match pays a pilot in experience, why it is built this way, and how to check a change before it ships. The code is `FRobotRewards::Experience` in `RobotRewards.cpp`; the numbers are `rules.rewards` (and `rules.matchScore`, which the results table uses too) in `Content/Data/RobotDuelData.json`. [MATCH_RESULTS.md](MATCH_RESULTS.md) describes the table and its score.

## The formula

Experience = **result** + **match score × k** + **recognition**.

| Part | Arena (duel, 3v3) | Large maps (sector control, salvage war) | Data |
| --- | --- | --- | --- |
| Result | win 350, loss 120 | win 100, loss 35 per minute, up to 20 minutes | `win`, `loss`; `winPerMinute`, `lossPerMinute`, `maxMinutes` |
| Match score × k | k = 2 | k = 3 | `perScore` |
| Recognition | places 1, 2, 3: +15 / 10 / 5% of the score part; each award +3%, at most 4 awards | the same | `recognition` |

- The match score is the pilot's number on the results table, so the table and the experience screen never disagree. Activity is part of the score (at most `matchScore.perActivity` = 100 points of it), not a separate payment.
- Recognition is paid only when at least `recognition.minPilots` (4) pilots are ranked. In a duel the first place is the winner anyway, and paying for it would pay the win twice.
- Recognition is at most 15% + 4 × 3% = 27% of the score part. A test keeps it at or under 30%.
- A loss pays about a third of a win in every mode (a test checks 28% to 40%).
- The experience screen shows one line per part: "Victory 350 | Match score 912 | 1st place 137 | Match awards 109".
- Experience is still display only; rank thresholds did not change.

Tuning that came with it (in the score, so the table changed too): a second on a control point is worth 0.8 points (1.5 when contested; was 0.5 and 1), and a salvage pickup in salvage war is worth 10 points (it used to count only towards activity).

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

`Tools/xp_sim.py` runs nine hand-built matches through the same score, activity, places, awards and experience as the game, with the numbers in the data file, and prints the checks below. It exits with 1 when a check fails. Run it after any change to `rules.rewards`, `rules.matchScore` or `rules.matchAwards`, or to the C++ it mirrors (copy a formula change into the script):

    python3 Tools/xp_sim.py
    python3 Tools/xp_sim.py --set rewards.perScore=2.5 --set matchScore.perPointSecond=1
    python3 Tools/xp_sim.py --markdown

`--set` tries a number without touching the data file. The rosters are written by hand: the numbers show proportions, not what a real match pays.

| Check | Target | Value | |
| --- | --- | ---: | --- |
| Teammates where the lower place got more experience | 0 | 0 | ok |
| Best loser / passive winner, arena | > 1 | 2.08 | ok |
| Sniper of the losers / passive winner, sector control | > 1 | 1.54 | ok |
| Point holder of the losers / passive winner, sector control | > 1 | 1.67 | ok |
| Best loser / pilot sitting in the core (won), salvage war | > 1 | 1.71 | ok |
| Nearly the same play, won / lost (arena carries) | 1.3 to 1.6 | 1.48 | ok |
| Even duel, winner / loser | 1.3 to 1.8 | 1.78 | ok |
| Player X, the same play: weak lobby / strong lobby | 0.85 to 1.2 | 1.18 | ok |
| Running about for activity: extra experience for the passive pilot | under 60 | 35 | ok |
| Point holder / fragger of the winners, sector control | 0.8 or more | 0.87 | ok |
| Salvage collector / pilot sitting in the core, both won | > 1 | 1.43 | ok |

What the checks guard:

- Within a team, experience follows the table.
- The best pilot of the losing team out-earns a winner who did little, in every mode.
- A win still matters: nearly the same play pays 1.3 to 1.6 times more for a win, an even duel 1.3 to 1.8 times.
- The lobby matters little: the same line earns about the same among strong and weak pilots (most of the remaining 18% is the place and awards).
- Activity cannot be farmed by running about.
- Holding points pays nearly as well as fragging (0.87 of the top fragger).
- Collecting salvage beats sitting in the core.

Experience per pilot-minute, old formula and new (the same matches):

| Match | Old | New |
| --- | ---: | ---: |
| arena_close | 180 | 196 |
| sector | 237 | 240 |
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
| Fragger (won) | 1 | 1025 | 85% | 4702 | 5104 | Victory 1200, Match score 3074, 1st place 461, Match awards 369 | MVP, Assassin 3, Wrecker 2, Surgeon, Streak 1 |
| Point holder (won) | 2 | 913 | 67% | 3924 | 4461 | Victory 1200, Match score 2740, 2nd place 274, Match awards 247 | Guardian 3, Conqueror, Wingman |
| Point holder (lost) | 3 | 704 | 58% | 2120 | 2639 | Defeat 420, Match score 2113, 3rd place 106 |  |
| Sniper (lost) | 4 | 673 | 68% | 2499 | 2438 | Defeat 420, Match score 2018 |  |
| Charges in and dies (lost) | 5 | 209 | 44% | 1264 | 1047 | Defeat 420, Match score 627 |  |
| Passive at base (won) | 6 | 127 | 28% | 2548 | 1580 | Victory 1200, Match score 380 |  |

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
