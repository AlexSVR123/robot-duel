# Match results table

Issue #161. After a match every pilot sits in one table, sorted by how much they did for the match, so a pilot can see where they stood against everyone else. The code is `RobotMatchStats.h/.cpp` (what the match counts per robot), `RobotMatchScore.h/.cpp` (score, activity, places and awards), `RobotMatchTableHUD.cpp` (the table) and `RobotInsignia.h/.cpp` (rank insignia, award badges and the bot chip, drawn from vector paths). The rules are `rules.matchScore` and `rules.matchAwards` in `Content/Data/RobotDuelData.json`.

## What the table shows

| Column | What it is |
| --- | --- |
| Place | 1 to N by match score. Ties: more kills, then more damage, then fewer deaths. Places 1 to 3 get taller rows, bigger text and a gold, silver or bronze disc. |
| Rank | A person's rank insignia, with a green arrow when the match gave them a new rank. An AI robot shows a chip with "AI" and its skill under the name. |
| Pilot | The pilot's name, YOU on your own row, and the robot under it. |
| Score | The match score (below). Point at the column header for the rules, at a row for that pilot's breakdown. |
| Damage, K / A / D | Damage to enemy robots; kills, assists and deaths. |
| Holding | Time on control points, and captures for the top 3. Only on maps with points. |
| Activity | 0 to 100% (below). |
| Share | The pilot's share of their team's score, with a bar. Only when a team has more than one pilot. |
| Awards | Up to `maxShown` badges, the most prestigious first, then `+N`. Point at one for why it was won. |

In team matches a line above the table shows what decides the mode, so it always agrees with the result (issue #172): reserves left in Sector Control, kills in salvage war, robots still standing in an elimination. It used to sum the pilots' scores, which said the losers did better when they won the fighting and lost the beacons. The places rank each pilot's own play, so a losing team can hold the top places; the line's tooltip says so. The end reasons under the title name the team ("Sector Control: Red team's reserves ran out", "Blue team wiped out"), because both sides read them. On the online host the table stops short of the seat list; a client sees the same table above its Leave button.

## During the match

Issue #168. Holding Tab in the countdown or the fight shows the same table, titled MATCH SO FAR, over the battle: the places, numbers and awards as they stand, from the same replicated tallies, so the host, offline games and online clients see the same thing. Releasing Tab hides it. The Tab press that closes the shop does not open it. Awards are the ones earned so far: MVP marks the current leader. The rank cell stays empty for the local pilot offline until the match ends, because the HUD never reads the profile; online, people show the rank their game reported in the lobby.

## Match score

`perDamage` per point of damage, `perKill`, `perAssist`, `perPart` (a part destroyed), `perCapture`, `perPointSecond` for a second on a point (`perContestSecond` when the point is contested), `perLoot` per salvage picked up in salvage war, `perActivity` times the activity, and `perDeath` per death in modes with respawns only. An assist is at least `assistShare` of the robot's strength in the last `assistWindow` seconds before someone else took it out. The experience a match pays follows this score: see [EXPERIENCE.md](EXPERIENCE.md). Beacons decide Sector Control, so a capture (100) is worth about a kill with its damage and a second on a point (2, contested 3) about a second of fighting; a real match showed the old 40 and 0.8 left the places to the fighting (EXPERIENCE.md, "A real match").

## Activity

Activity rewards the pilot who kept fighting even when the kills went to someone else. Each part is the pilot's value against the best value in the match, so the best pilot of a part gets 1 for it. Parts nobody scored on are left out. The parts and their weights (`matchScore.activity`):

| Part | Weight | Value |
| --- | --- | --- |
| Kill participation | 3 | (kills + assists) / team kills |
| Share of team damage | 2 | damage / team damage; this is where a sniper scores |
| Distance covered | 1 | metres moved |
| Closing on enemies | 1 | seconds moving at a walk or faster toward the nearest enemy within `pursuitRange` metres |
| Time up | 2 | seconds alive |
| Time in combat | 1 | share of time alive with a hit dealt or taken in the last `combatWindow` seconds |
| Near control points | 1.5 | seconds within `nearPointScale` times a point's radius, on maps with points |
| Pressure on points | 1.5 | seconds after hitting an enemy who stands on a point, or fighting near a point your team holds, on maps with points |
| Salvage picked up | 1 | salvage picked up, on salvage maps |

## Awards

Awards need at least `minPilots` pilots, except streaks, multi-kills, Last one standing and Held the line, which come from the moment itself (they reuse the hit-feedback events, see [HIT_FEEDBACK.md](HIT_FEEDBACK.md)).

| Award | Won by |
| --- | --- |
| MVP | Place 1 with a score above 0 |
| Immortal | No deaths, with at least `immortalShare` of the average score |
| Assassin I to III | The most kills, at least `assassinMinKills`, and `tierRatios` times the average |
| Wrecker I to III | The most damage, `tierRatios` times the average |
| Surgeon | The most parts destroyed, at least `surgeonMinParts` |
| Guardian I to III | The most time on points, at least `guardianSeconds` |
| Conqueror | The most captures, at least `conquerorMinCaptures` |
| Wingman | The most assists, at least `wingmanMinAssists` |
| Marksman | The best accuracy, at least `marksmanMinAccuracy`, among pilots with `marksmanMinShots` shots and at least average damage |
| First strike | The first kill of the match |
| Heavy metal, War machine, Doomsday | A kill streak of `streaks` |
| Double scrap, Triple scrap, Scrap storm | Kills in quick succession, `chains` |
| Last one standing, Held the line | As the hit-feedback banners |

## The rank arrow online

Each seat keeps `StartRank`, the rank it had before the match ended (`FRobotNetSlot`). It is frozen while the match is over, so the arrow shows for every person who ranked up, not only on the local machine. Offline the arrow comes from the local match summary. The HUD never reads the profile.

## Tests

`RobotDuel.MatchScore.*` covers the score terms, activity, places and awards; `RobotDuel.Insignia.*` covers the path parser and the polygon fill used for the icons. The table itself has not been checked in a running game.
