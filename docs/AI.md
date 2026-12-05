# Bot pilots and team tactics

Every bot is an `ARobotAIController` (`RobotAIController.cpp`): it aims, leads, picks a body zone, manages
heat, steers round cover and uses its frame's superpower. In the Salvage war `ARobotWarAI` adds the economy on
top (farm, shop, repair, hire, beacons). Since issue 8 both sit under a **team brain** (`RobotTeamBrain.h`),
one per side, that works the same in a duel, 3 vs 3, 5 vs 5 and the war, on every map.

## What the team brain does

It thinks twice a second and never reads an enemy position that nobody on the team can see.

- **Shared sightings.** An enemy one pilot sees is known to the whole side for a few seconds (a radio call).
  A pilot with nobody in sight closes in on that place instead of circling where it stands, but only to
  fighting distance: from there its own range keeping and cover handling take over (walking up to the spot
  itself lost fights). Reports move a pilot and turn its torso; they are never fired at. Only a pilot's own
  last sighting can be suppressed.
- **Search.** With no sighting at all the side sweeps the map: the centre, the enemy's start, the two
  sides, then back. This is what ends the long silent openings on maps full of buildings.
- **Focus fire.** One enemy is the side's target: hurt, seen by several, cut off from its friends, close.
  A pilot joins in when that enemy is in its sight and reach and not far beyond a nearer one, so nobody
  turns its back on an enemy next to it. Pilots also prefer an enemy that is nearly finished, and keep a target
  they can see for a few seconds instead of switching. At most three pilots take the focus target, the ones
  nearest to it; in 5 vs 5 the rest take the next best one, because five robots on one enemy stand in each
  other's line of fire.
- **Spread round the target.** Front plates are 2.2 times as thick as the rest. Pilots shooting the same enemy
  circle away from the teammate nearest to them round it, so it cannot face them all.
- **A plan**, re-chosen when it stops working (the side is losing the exchange, or nobody has hurt anybody
  for ten seconds). Each side also leans to one plan per match, so two matches do not open the same way.

| Plan | When it scores well | What pilots do |
| --- | --- | --- |
| advance | nobody in sight | walk in a line abreast to the search point |
| focus | default, better when stronger | close in on the focus target together |
| pincer | three or more pilots, not weaker, faster helps | the fastest one or two go round a side to the enemy's back; the rest hold its attention |
| hold | out-ranging the enemy, or weaker | stand off at long range in a line, no chasing |
| skirmish | faster and weaker | pick the enemy that is on its own, fight at the edge of range |
| regroup | scattered over 40 m, or a loss while weaker | pull back to one rally point, then choose again |

- **Roles.** Besides the line and the flankers: a pilot that is badly hurt while healthier friends are up
  **falls back** behind them and keeps shooting from there; the nearest healthy pilot becomes its **guard**,
  takes on whoever threatens it and stands between them. A hurt person on the team gets a guard too.
- These orders never pull a pilot out of a fight it is in: they apply to a pilot with nothing in sight or with
  its target beyond the reach of its guns.
- Rookie bots only advance, focus and regroup. Veterans and aces use every plan.

Plan changes are written to the side's own combat log (never the enemy's) and to the game log as `AI_TEAM`.

## Routes

`FRobotNav` used to exist only on Frostpeak. Every other map now gets a route grid too (2.5 m cells), and it is
built from the map's real collision, not from the block list: at first use a robot-sized box, from knee to head
height above the ground, is tested in every cell against whatever a robot's body stops at. The block list only
knows boxes; rubble, ramps, lift shafts and kit pieces are found this way. If the test finds nothing at all the
grid falls back to the block list. The log line `ROUTE_GRID` says how many cells were closed.

A pilot on such a route simply walks it. The older helpers for walking blind (a side step when the straight-line
distance to the goal stops shrinking, sliding along the nearest block) are left out on a checked route: on a
route that has to go round a building they kept pulling the pilot off it. This was the cause of the long silent
openings on Sunshine City: pilots heading for the central beacon stood in front of the boulevard blocks.

## Salvage war and Sector Control

The war's own decisions (shop, repair at base, hire, beacons, squads of hired robots) keep priority: a war
goal always overrides a team order. The brain adds the focus target, and its orders apply whenever a war
pilot is in "fight" mode. In Sector Control a pilot standing on its beacon with an enemy close now fights
for the ring, moving inside it, instead of standing on one spot; it does not follow the enemy out. A pilot on
the way to a beacon keeps to it for up to 25 seconds instead of choosing afresh every few seconds, which had
pilots walking back and forth between two beacons.

## Switches and tools

- `rd.AI.TeamBrain 0` turns the team brain off (every pilot on its own, as before). `2` gives it to blue only,
  `3` to red only: that is how its worth is measured.
- `rd.AI.TeamPlan.Blue N` / `rd.AI.TeamPlan.Red N` make a side keep one plan while it has contact
  (1 focus, 2 pincer, 3 hold, 4 skirmish; -1 lets it choose), for comparing plans.
- `rd.AI.TeamParts` is a bit mask of the brain's parts, for finding out what each is worth: 1 focus, 2 fall
  back, 4 guard, 8 range by plan, 16 pincer, 32 hold, 64 skirmish, 128 regroup, 256 spread (511 = all).
- `rd.AI.RouteGrid 0` builds the route grid only on maps that make their own (applies when a map is next built).
- `rd.AI.Cover 1` turns on fighting from cover in arena duels (off by default for now); `2` gives it to blue only,
  `3` to red only (see "Fighting from cover" below).
- `rd.AI.Kneel 1` lets pilots on a frame that kneels go down on both knees behind low cover (off by default for now);
  `2` gives it to blue only, `3` to red only (see "Kneeling behind low cover" below).
- `rd.BotMatch map=0+2+5 size=1+3+5 rule=sector time=240 speed=4 seed=1 repeat=1 quit` plays unattended AI
  matches and prints one `BOT_MATCH` line each: time to the first sighting and the first damage, seconds spent
  pushing against something, the plans each side used, who won or was ahead. `map=all` runs all eight maps.
  Both sides get the same random robot each match (`preset=same`), so a result says something about the pilots.
  Add `trace` for one `BOT_TRACE` line per robot every ten seconds: where it is, its war mode, goal and route
  length, its target, whether it sees and shoots it, and who stands on which beacon.
  `layout=proving bluekit=<kit robot> redkit=<kit robot>` turns the arena matches into test duels: an arena
  layout and a fixed core kit robot per side, no perks or fusion ([TACTICS.md](TACTICS.md)).
- The packaged Shipping game has no console. Start it with `-RDBotMatch=map=2+5,size=3,time=240` for the same
  matches: the lines go to `Saved/Diagnostics` (`event=bot_match`), a picture of each match to `Saved/BotMatch`,
  and the game quits when they are done.
- A pilot can be steered by a script (`ARobotAIController::Script`, `IRobotPilotScript`): each frame it may give a
  place to walk to and how close to stop, where to look until the target has first been seen, the part to aim at,
  hold fire, or fire past the level's heat limit. The pilot's own perception, aim error, reaction and steering still
  fly the robot; a pilot without a script behaves exactly as before. Only the tactical stand uses it
  ([TACTICS.md](TACTICS.md), "The tactical stand").

## What the measurements say

With the brain on one side only and the original pilots on the other (same robots), the arena comes out level
(final code, 96 matches: 38 wins to 39; 3 vs 3 19 to 21, 5 vs 5 19 to 18). Team play there neither wins nor
loses matches on its own: a side that concentrates its fire also loses shots to target changes and to
teammates in the line of fire, and getting that wrong cost matches on the way (walking up to a reported enemy,
switching target too often, going passive when behind, five pilots on one enemy). The clear gains are on the
larger maps: pilots get where they are going and the sides meet. See pull request 35 for the numbers.

## What a pilot notices

A pilot used to react to any enemy in line of sight, all round, even one straight behind it. With
`rd.AI.Vision` (on by default) it notices what a person at the controls would (`RobotVision.cpp`):

- **its own eyes:** a clear line of sight inside a cone of ±60° round where its torso points (`rd.AI.ViewCone`).
  Once it has noticed its target it keeps tracking it while the line of sight holds, even outside the cone.
- **things nobody misses:** an enemy within 8 m, or one firing within 50 m with a clear line, from any side.
- **the team radar:** enemies a teammate has noticed, shared by the team brain for a few seconds.
- **the minimap a person has:** on the war maps, enemies within 75 m, on a beacon, or at a shop.
- **incoming fire:** a round that hits the robot or passes within 5 m of it (a tracer, a beam, a rail flash)
  tells it the direction the shooter is in, the distance only within a quarter. For three seconds that shooter is its first choice of target, it looks
  that way before anything only heard, and it notices the shooter inside a wider cone of ±100°.
  A slow round seen in flight (a rocket, a shell or grenade, a plasma bolt) that is coming within 15 m warns a
  robot up to 150 m away, as long as it can see the round: its trail leads straight back, so the shooter is
  noticed from any side if it is in sight.
- **hearing:** an enemy nobody has seen but that is moving (22 to 40 m by its mass, as the step sound carries;
  hover pods quieter) or firing (about 100 m), through walls. It only gives a rough place to look, off by about a
  fifth of the distance, for two and a half seconds: never a target, never fired at, not passed to the team.

A radar or minimap contact can make a pilot turn towards it; it fires only at what it actually sees. A pilot
with nothing to go on sweeps its view left and right of the way it walks. Line of sight is still what decides
whether a shot can be made. `rd.AI.Vision 0` is the old all-round sight, `2` and `3` one side only.
## Levels

A bot flies at one of three levels, DATA.ai `easy`, `normal` and `hard`: **Rookie**, **Veteran** and **Ace**. The menu,
test duels, contracts and the campaign pick one; the campaign and the contract ladder start at Rookie and climb.

| | Rookie | Veteran | Ace |
| --- | --- | --- | --- |
| aim error, metres per 30 m (`aimError`) | 3.4 | 1.3 | 0.55 |
| lead on a moving target (`lead`) | none | 0.6 | full |
| reaction (`reaction`, s) | 0.7 | 0.35 | 0.15 |
| aims at weak zones (`zoneSmart`) | never, the torso only | half the time | always |
| heat discipline (`heatLimit`) | none, rides into the latch | 0.85 | 0.8 |
| plans and cover (`tactics`) | advance, focus, regroup; no cover | all | all |
| settling after a sighting, bloom on the move | 4.5x, 1.3 s; 2x | 3x, 0.7 s; 1.5x | 2.5x, 0.5 s; 1.35x |
| decisions about the map (`goalThink`) | every 2 s | every 0.5 s | every 0.5 s |
| walking to a map goal (`goalPace`) | 80% throttle | full | full |

Since issue #145 Rookie is meant to lose: above all it cannot aim, and it is slow to the map's goals. Its aim error is
about two and a half times Veteran's, it settles longer after a sighting and its spread doubles at a run. By the aim
model alone, before the gun's own scatter, a settled Rookie standing still at 30 m puts about a third of its aim points
within 1.5 m to either side of the part it aims at, against three quarters for Veteran.

- **`goalThink`**: the seconds between a war pilot's decisions about the map (`ARobotWarAI::Think`): which beacon to go
  for, salvage, a supply drop, a shop trip, repair or retreat. A Rookie notices a beacon it lost or a new crate up to two
  seconds late. The code's default is 0.5 s, the pace every level had before (0.5 to 4 s).
- **`goalPace`**: the throttle while walking to a map goal with no enemy in sight: a war goal (beacon, crate, salvage,
  shop) or the team's order (search point, closing in on a reported enemy). It never slows a fight, a retreat or a
  stand script's own moves (0.6 to 1; `ARobotAIController::PaceFor`).

The tactical stand's level ladder `TL01` checks the result: a Rookie flying the same robot as a Veteran should win at
most about one duel in ten ([TACTICS.md](TACTICS.md), "Level ladder"). `RobotDuel.AI.Levels` checks the ordering and the
pacing arithmetic.

## Shared rules (`aiRules`)

What every pilot weighs the same way whatever its level is DATA `aiRules` (`FAIRulesDef`), so that the tactical stand
can turn each value at launch (`set=aiRules.rushReach:30`, `vary=aiRules.coverExposure:1/1.5/2`; [TACTICS.md](TACTICS.md),
"Launch values") without a new build. The values are the ones the code had before they were data, and
`RobotDuel.Tactics.Launch` checks that the data still holds them:

- **choosing a tactic** (`Decide`): hurt below `hurtCore` 0.5 of its core or `hurtHealth` 0.55 of its health; backing
  off to heal (`healMargin`, `healMinDist`, `shieldHealDist`, `healStayCore`, `healStayHealth`, `healMaxTime`,
  `healCooldown`); rush with a reach of at most `rushReach` 24 m; faster than the enemy by `fasterRatio` 1.12, kite
  with `kiteReachMargin` 6 m more reach, flank with `flankTurnRatio` 1.25 times its turn rate;
- **the range held** (`Tick`): kiting at `kiteReachShare` 0.9 of its reach or `kiteStandOff` 5 m beyond the enemy's,
  rushing to `rushRange` 7 m weaving by `rushWeave`, flanking at `flankRangeShare` 0.8, going round the cover after an
  enemy hidden for `chaseAfter` 2.5 s to `chaseRange` 7 m, how hard it circles (`kiteOrbit`, `rushOrbit`,
  `flankOrbit`, `chaseOrbit`, `orbitSeen`, `orbitUnseen`), walks in or out (`radialGain`) and turns the way it circles
  (`orbitSwapMin` to `orbitSwapMax` s);
- **fighting from cover** (below): who (`coverMinTactics`, `coverReachShare`), the peek's length (`coverExposure` plus
  `coverExposureCare` times one less `tactics`), the rest behind the block (`coverRest`, `coverRestCare`, plus the
  reaction), going back early (`coverWound`, `coverOutTimeout`), the stand-off breaker (`coverQuiet`, `coverPush`) and a
  new spot (`coverRepick` m, `coverSeenRepick` s).

How the legs answer the throttle, for every robot whoever drives it, is DATA `rules.movement` (`FMovementRules`): walking
backwards at `reverse` 0.55 of top speed, braking at `brake` 1.6 times the acceleration, damaged legs cutting
acceleration to no less than `accelFloor` 0.35.

## Long shots

A gun's authored range is where it is meant to be used, not where its rounds stop: bullets, shells, rockets
and beams fly on (flamers do stop at their range). Two rules decide whether a pilot uses that:

- Beyond its authored range a gun is fired only when at least 20% of its rounds are expected to hit
  (`rd.AI.MinHitChance`). The estimate (`ARobotAIController::HitChance`) combines the gun's scatter, the
  pilot's own aim error, the lead it misses on a moving target, and the target's size (plus blast radius).
  For a Veteran with the starter MG against a medium robot that is about 40% at 40 m, 20% at 60 m, 13% at 85 m.
- A pilot walking somewhere (a beacon, a shop, a team order) used to face the way it walks whenever the enemy
  was more than 40 m away, so its guns never lined up. It now keeps facing the enemy while any of its guns is
  within range or has that hit chance; the legs walk on towards the goal, forwards or backwards.

`rd.AI.LongShots 0` restores the old behaviour, `2` and `3` give the new one to one side only.

Found on the way: in the team wars the war AI and the pilot both pick the target and overrule each other.
Handing the choice to the pilot alone more than halved target changes (11 to 4.5 a minute) but did not raise
trigger time or damage, so that change was left out.

## Aim

A pilot's aim error is drawn round the part it aims at every 0.3 to 0.6 s: a normal spread of DATA.ai `aimError`
metres per 30 m (a quarter of it vertically, three times in smoke or against camouflage). Since issue #121 three things
change it (`ARobotAIController::AimSpreadScale`, the numbers per level in DATA.ai):

- **Settling after a sighting.** When the target comes into sight the aim has to jump to it from where it was (the
  memory of where the target was, a guess, or the scan). A jump of 1 m or less costs nothing; from 4 m on the spread
  starts `1 + settleAmp` times larger (Rookie 4.5, Veteran 3, Ace 2.5) and settles back with time constant
  `settleTime` (1.3, 0.7, 0.5 s). A pilot whose memory points where the enemy steps out is already settled.
- **Moving.** At full speed the spread is `1 + moveBloom` times larger (2, 1.5, 1.35), in proportion to speed.
- **The prepared shot.** The pilot who makes the sighting, stepping into the line (it moves, the target hardly does)
  to a target still within 3 m of where it remembered it, reacts in `reaction x peekReaction` (0.5, 0.3, 0.2 of its
  reaction time); the one who only sees it appear reacts in full. This is what makes a peek from cover pay against a
  robot that holds its ground.

The same scale goes into the hit chance of long shots. The code's defaults (`peekReaction` 1, `settleAmp` and
`moveBloom` 0) change nothing; the tactical stand sweeps `ai.normal.peekReaction` and `ai.normal.settleAmp`.
`RobotDuel.Heat.Latch` checks the arithmetic and the shipped numbers.

**Heat discipline.** With the overheat latch ([DEVELOPMENT_NOTES.md](DEVELOPMENT_NOTES.md), "Heat and weapon loss you
can read at a distance") a pilot whose `heatLimit` is below 1 (Veteran, Ace) holds a gun rather than fire the shot that
would latch it below one pulse of room, or the shot after which the core could not feed any gun
(`ARobotAIController::WeaponHeatOk`); it waits in cover until that gun is ready. Rookies, and a stand policy that fires
past the heat limit, ride their guns into the latch.

## Fighting from cover

On the classic arena and the `proving` layout a duel is two pilots walking at each other: a pilot uses a pillar or a
container only to heal behind it or when its route happens to pass one. With `rd.AI.Cover` on (it is **off by
default** until the bot duels show that it works, see the measurements below), a Veteran or Ace pilot (DATA.ai
`tactics` of 0.5 or more) that holds its range or kites fights from behind a block (`RobotCoverPlan.h`,
`ARobotAIController::FightFromCover`):

- **where:** behind a block at least 2 m tall, on the far side from its enemy, within a 30 m walk and inside its
  guns' reach, and far enough from every face (3.2 m) that the wall nudge leaves it there. The spot has to hide the
  whole body, sides and arms included, from the enemy's torso, which is where the pilots' sight traces start. The
  step out is the shortest one, 2 to 7 m sideways across the line to the enemy, that brings the enemy's torso back
  into sight. Of the spots that qualify it takes the shortest walk that keeps its preferred range.
- **when out:** when it has rested behind the block (0.6 s to 1.5 s plus its reaction time, less for a careful
  pilot), its main gun is ready (cool-down, recovery, heat room on the gun and the core) and it is not running hot.
- **when back:** after 1.5 to 2.5 s in the enemy's sight (a careful pilot less), at once when the peek costs it 8% of
  its health or it runs hot, and after 5 s out in any case.
- **a new spot:** when the enemy has moved more than 6 m, or the pilot is seen where it hides for most of a second.
- **no stand-off:** after 15 s in which neither robot has hurt the other it leaves the cover for 8 s and goes after
  the enemy, so that two careful pilots do not wait each other out.

It is limited to 1 v 1 arena duels: not the team battles, the war maps or the large maps, where the team brain and
the war goals do the moving. A pilot that is fleeing, on a scripted move or on its way to a goal does not use it,
nor one whose tactic is to rush in (short-range guns), to flank or to heal, nor one that has lost its main gun
(below). Rookies never do. The tactical stand's `ai` policy is the pilot's own play, so with the switch on its
episodes use cover as well. `RobotDuel.AI.CoverPlan` checks the geometry on the real data:
from the spawns and a sweep of enemy positions, at least three quarters of the `proving` cases and nine in ten of the
classic arena's find a spot for a scout, a brawler and a juggernaut, and every spot found hides the body, sees the
enemy from the peek, stays inside the ring and clear of the blocks.

A spot is beside a block, and two older rules of the pilot's steering keep it away from blocks: heading into a block
within 5.4 m of its face it slides along the face instead, and the route grid closes the cells within 2.5 m of a
block. So a pilot on its way to a spot or a peek walks straight whenever that way keeps 2.6 m from every block
(`FRobotCoverPlan::WalkClear`), otherwise by the route grid, and is not made to slide; the nudge off a wall it
touches stays.

`rd.AI.Cover 1` turns it on; `rd.BotMatch ... cover=1` does so for a run and `cover=2` gives it to blue only for an
A/B run. Each `BOT_MATCH` line says the share of pilot time spent with a spot (`cover=blue/red`) and of it standing at
the hide spot (`hide=`), the number of peeks (`peeks=`) and how often a pilot was given another spot (`spots=`).

**Measured** on the packaged build of `9d912bd`, the first version, `kit_brawler_gun` against itself at Veteran, ten
duels a run: on the classic arena the median duel went from 11.5 s to 36.5 s and every duel had peeks (three of ten
also had 9 to 30 s of pushing against a pillar); on `proving` it stayed at 11 s against 14.5 s, only one duel in ten
had a peek, and with cover on one side only that side won 5 of 20 and lost 14. The pilots held a spot for 60% of
the fight but hardly ever stood at it: the slide rule above turned them aside 5 m from their block, since every spot
is 3.2 to 5.3 m from one. That is what the straight walk fixes; it has not been measured yet, which is why the
switch is off by default.

## Kneeling behind low cover

A Brawler on walker legs can go down on both knees ([ROBOT_ANIMATION.md](ROBOT_ANIMATION.md), "Kneeling"): its hips
come down 0.91 m, which behind cover about as high as its hips hides the lower half of its hull while its arm guns
still clear the top. It pays for it in time: it stops first, its guns are silent for the 0.8 s down and the 1 s up,
and while down it cannot walk or turn its hull, only twist the torso. So kneeling pays only when there is time: a
long-range fight from behind something low, not a close one.

With `rd.AI.Kneel` on (it is **off by default**; `1` both sides, `2` blue only, `3` red only), a Veteran or Ace pilot
(`tactics` 0.5 or more) without a script decides four times a second (`FRobotKneelRule`, `RobotKneel.h`):

- **Down** when it sees its target 18 m or more away and within its reach, and kneeling helps here
  (`ARobotAIController::KneelHelps`, traced in the world): the target's eye sees the lower half of the hull standing
  but not kneeling, and a living gun's muzzle at the kneeling height has a clear line to the target's torso.
- **Up** when the target is closer than 14 m, unseen for more than 4 s, or more than 1.15 times the reach away, or when
  kneeling has stopped helping 1.5 s after going down (the target moved).
- **Never** while fleeing, travelling to a goal, or in the rush, close, flank, kite or heal tactics, and never when the
  robot cannot kneel (online, a dash or pounce, out of action, immobile, or off the ground).

While the pilot wants to kneel or is down, its throttle, strafe and hull turn are zero and the stuck timer rests. A
script (`FRobotPilotOrder::Kneel`, the tactical stand's `kneel` policy) decides instead of the rule.
`rd.BotMatch ... kneel=2` turns it on for blue only for a run; each `BOT_MATCH` line says the share of pilot time spent
down or on the way (`kneel=blue/red`) and how often each side went all the way down (`kneels=`). The 1 against 1 case
is the stand's TC05, on the `parapet` layout ([TACTICS.md](TACTICS.md)). `RobotDuel.Kneel.AiRule` tests the rule.

## After losing the main gun

Before, a pilot noticed a lost gun only through its reach (`ARobotPawn::Reach` skips broken guns): with nothing
left it rushed, with a short gun left it rushed, and with a longer gun left it went on as if nothing had happened.
Now a pilot whose main gun (the one with the highest damage rate) is gone picks one of three tactics
(`RobotDisarmPlan.h`), at the same twice-a-second re-think, whatever its level:

- **close** while it still has a gun of 30 m or less, has at least 45% health and the enemy is within 45 m: it
  walks the map's way to the enemy until that gun reaches (80% of its range), then closes in weaving, as rush does.
  It keeps to it down to 30% health and out to 60 m.
- **guard** otherwise, when an ally is within 60 m: it stays some 9 m behind the nearest ally from the enemy, a
  little to one side, and fires what it has left from there. More than 6 m from that place it walks the map's way
  there, and more than 12 m away it turns and walks forwards rather than backing up at reverse speed. It keeps to
  it out to 85 m.
- **cover** otherwise: it backs off behind cover from the enemy, as a hurt pilot going to heal does.

Covering and guarding pilots are not sent elsewhere by team orders, do not spread round the target and do not
chase an enemy that hides. The log gets one `AI_DISARMED` line each time a pilot's plan changes. `rd.AI.DisarmPlan
0` is the old behaviour. `rd.HeatLossReview disarm` plays each case in the arena with the switch on and off and
writes what the pilot did every half second to `Saved/HeatLossReview/disarm.tsv`; `RobotDuel.AI.DisarmedPlan` tests
the choice.

The first review run (ad5f066) found the "close" and "guard" moves too weak: a pilot that closed in weaving and
circling, as rush does, stayed some 36 m from an enemy that kept its range, and a guard backing up to its place at
reverse speed stayed some 30 m from an ally on the move. Both now walk to where they are going first.

## Not covered

Numbers are tuned by unattended matches, not by people playing against the bots. Online matches use the
same code on the host but were not exercised here.
