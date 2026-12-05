# Hit feedback and the announcer

Issues #146 and #157. What a pilot is told about the damage their own fire does: a running damage count, burst and broken-part callouts, banners for the big moments of a match, and a voice that reads the important ones out. The code is `RobotHitCallouts.h/.cpp` (rules and facts), `RobotHitCalloutsHUD.cpp` (drawing and the hidden settings page) and `RobotAnnouncer.h/.cpp` (the voice).

## What the pilot sees

| Feedback | When | How it looks |
| --- | --- | --- |
| Damage count | Every hit of your fire on an enemy | One count per enemy. It rolls up to the true total, kicks on each hit and shows `+N` for the last half second. Its colour is the health left on the part your latest hit landed on (see below). A thin meter under it fills toward burst tier 3, with marks at tiers 1 and 2, and warms from white to red as the damage inside the burst window climbs. |
| Part health | Every hit that lands on a part | Light grey on a whole part, then yellow, orange and red as the part runs out; red at `PartLow` and under it, where the figure also pulses. The figure grows a little as the part wears down, so size and pulse say it too, not only colour. Finishing off a damaged part turns the count red at once. A hit on a shield leaves the colour as it was. |
| Big hit | One hit takes `BigHit` (40%) of a part's health or more | The figure slams up in size, burns white-hot with a bloom and streaks to both sides, then settles on its colour; its `+N` shows that hit's damage, bigger. The bigger the share, the bigger and brighter, most at 95% (a full railgun hit on an arm). |
| Hold and fade | No hit for `CounterHold` seconds | The count fades over `CounterFade` seconds and drifts up. A hit on the same enemy before it has gone brings it back with the same total. Once it has gone, the next hit starts a new count. |
| Burst | The damage on one enemy inside `BurstWindow` reaches `Burst1/2/3` | HEAVY FIRE (text only), SHREDDING, MELTDOWN slam onto the count. Each tier once per count. MELTDOWN shakes. |
| Broken part | Your fire breaks an arm, a leg, a gun, the main gun or the cockpit of a robot that is still in the fight | ARM OFF, LEG DOWN, GUN DOWN, DISARMED (the main gun, alone or with its arm), COCKPIT BREACH on the count. |
| Kill | You take an enemy out | SCRAPPED; DOUBLE SCRAP, TRIPLE SCRAP, SCRAP STORM for kills less than `MultiWindow` seconds apart. The count turns gold with a cross. |
| Streak | Kills without dying reach `Streak1/2/3` | HEAVY METAL, WAR MACHINE, DOOMSDAY. DOOMSDAY comes again every `Streak3 - Streak2` kills after that. |
| First strike | The first kill of the match | FIRST STRIKE. |
| Streak broken | You take out an enemy on a streak of `Streak1` or more | STREAK BROKEN, with its length. |
| Payback | You take out whoever last took you out | PAYBACK. |
| Last one standing | Your team has two or more robots, you are the only one up, and your kill leaves the enemy team with nobody up | LAST ONE STANDING. |
| Held the line | `OutnumberedBy` different enemies hurt you inside `OutnumberedWindow` seconds, and then you go `OutnumberedClear` seconds without a hit, still up | HELD THE LINE, with the number of attackers. |
| Control points | Your team takes a point with you on it; your team loses a point | POINT SECURED, POINT LOST, with the point's name. |
| Match | The fight starts; the match ends | The voice only: "Engage!", "Victory!", "Defeat!". The results screen has its own words. |

Facts that happen together become one banner: the most important one leads, and the rest ride on a line under it ("DOUBLE SCRAP" with "FIRST STRIKE + PAYBACK"). A bigger run of kills replaces the banner of a smaller one that is still up.

### One hit, and the part it landed on

A hit is everything one attacker's fire did to one robot in one frame: a rocket's splash over three plates or a shotgun's pellets are one hit, judged when the frame is over. The part that took most of it is the part the hit landed on; damage to the plates on a part counts for that part. Its health left is the part's own health (`FRobotPart::Hp / MaxHp`), none once it is broken or torn off; plates are not part of it, so a part whose plates still hold stays grey. The share for a big hit is that hit's damage on the part, plates included, against the part's full health.

### Where the count is drawn

The hidden setting `CounterPlace` chooses:

- **Over the enemy** (default): up and to the right of the enemy's hull, so it never covers what you are shooting at. It follows the enemy smoothly and stays inside the screen edge when the enemy is off screen. Up to five counts at once.
- **Above the crosshair**: the newest count sits above your aim; up to two more, smaller and with the enemy's name, sit to its sides.
- **Off**: no count. Bursts and broken parts then come as banners.

## The voice

Lines are `Content/Audio/Announcer/<id>.wav`, made by `Tools/make_announcer.py` (see the script for setup). The calls are our own words, spoken by the open Kokoro-82M text-to-speech model and reshaped into a deep, commanding arena voice; see `THIRD_PARTY_NOTICES.md`. English only for now.

How the script shapes the delivery:

- The pitch is retargeted around 68 Hz and the formants are lowered, so the voice sits well below the stock voices. A second and third take, a few cents apart, and a quiet layer an octave down make it bigger.
- The stress falls on the first syllable: it is the highest, loudest and longest part of the line; the rest is about 12% shorter and falls away.
- Each line has an intensity from 1 to 3 in `LINES`. Higher intensity means a bigger pitch jump on the stress, more drive and more hall: a plain kill is 1, "Doomsday!", "Scrap storm!" and "Victory!" are 3. "Point lost!" and "Defeat!" use a falling, heavier contour instead.
- Saturation, a presence lift, parallel compression and a look-ahead limiter keep the voice dense and loud enough to cut through gunfire.

| Id | Line | Id | Line |
| --- | --- | --- | --- |
| `engage` | Engage! | `held_line` | Held the line! |
| `kill` | Scrapped! | `point_taken` | Point secured! |
| `multi2` | Double scrap! | `point_lost` | Point lost! |
| `multi3` | Triple scrap! | `burst2` | Shredding! |
| `multi4` | Scrap storm! | `burst3` | Meltdown! |
| `first` | First strike! | `arm_off` | Arm off! |
| `streak3` | Heavy metal! | `leg_off` | Leg down! |
| `streak5` | War machine! | `gun_off` | Gun down! |
| `streak7` | Doomsday! | `disarmed` | Disarmed! |
| `streak_end` | Streak broken! | `cockpit` | Cockpit breach! |
| `payback` | Payback! | `victory` | Victory! |
| `last_standing` | Last one standing! | `defeat` | Defeat! |

How the voice keeps up with a fight:

- One line at a time, the most important first (`FRobotHitCallouts::Priority`), with `VoiceGap` seconds between lines. The next line waits only for the speech, not for the hall's tail.
- Lines that arrive within 0.3 s of each other are one moment. A moment says at most two things.
- A plain "Scrapped!" gives way to anything more said about the same kill ("Double scrap!", "Payback!"). A kill makes the burst and part lines of the same moment old news, so they are dropped.
- A line that has waited longer than `VoiceMaxAge` seconds is dropped instead of arriving late. At most four lines wait.
- The voice plays in your head (no distance, no cabin muffle), in real time, so it finishes over a paused match.

## Settings

**Announcer** on the settings screen (saved in `GameUserSettings.ini`): Off, Text only, or Voice 25-100% on top of the sound volume. Off hides the banners and stamps and mutes the voice; the damage count stays (it has its own switch below). Stepping to a voice level speaks a line so you can hear it.

**Hidden developer page**: on the settings screen press **Ctrl+Shift+H**. Every row is also a console variable `rd.Hits.<Name>`. Changes apply at once and are saved to `GameUserSettings.ini`, section `[RobotDuel.HitFeedback]`; only values that differ from the default are written, so a later change of a default reaches everyone who never touched that row. **Defaults** clears the section. The right half of the page is a stage with a made-up enemy and crosshair; the preview buttons play each callout there with its voice, and **Damage counter demo** fires a 2.6-second stream of hits that climbs through all three burst tiers while it wears one made-up part from whole to almost nothing, so the colour runs from grey to a pulsing red. **Big hit: 45% / 95% of a part** show the flash at both ends of its range.

| Row (`rd.Hits.*`) | Default | Range | Meaning |
| --- | --- | --- | --- |
| `CounterPlace` | 0 | 0 over the enemy, 1 above the crosshair, 2 off | Where the count is drawn. |
| `CounterHold` | 2 s | 0.5-8 | The count stays up this long after the last hit. |
| `CounterFade` | 1 s | 0.2-4 | Then fades over this long. |
| `PartLow` | 15% | 5-50% | Health left on the hit part at which the count is red and pulses. |
| `BigHit` | 40% | 20-100% | Share of a part's health one hit must take to flash the count. |
| `BurstWindow` | 1 s | 0.25-4 | The sliding window the burst tiers add damage over. |
| `Burst1` / `Burst2` / `Burst3` | 120 / 200 / 300 | 10-2000 | Damage inside the window for HEAVY FIRE, SHREDDING, MELTDOWN. |
| `MultiWindow` | 4 s | 1-15 | Most time between two kills of one run. |
| `Streak1` / `Streak2` / `Streak3` | 3 / 5 / 7 | 2-30 | Kills without dying for HEAVY METAL, WAR MACHINE, DOOMSDAY. |
| `OutnumberedBy` | 3 | 2-8 | Different attackers for HELD THE LINE. |
| `OutnumberedWindow` | 8 s | 2-30 | The time in which they must all hit you. |
| `OutnumberedClear` | 4 s | 1-15 | Time without a hit before it counts as held. |
| `CalloutTime` | 2.4 s | 1-6 | How long a banner or a stamp stays up (bursts: three quarters of it). |
| `VoiceGap` | 0.2 s | 0-1.5 | Silence between two lines. |
| `VoiceMaxAge` | 2.5 s | 0.5-6 | A line that waited longer is dropped. |
| `Callouts` | 1 | 0 or 1 | Banners and stamps on screen. 0 leaves the count and the voice. |

The burst thresholds are first values. In `RobotDuelData.json` one gun deals about 20 to 220 a second before armour, and a single heavy shell, rail slug or missile salvo 150 to 430. So tier 1 takes two or three guns firing together or one of the fastest guns, tier 2 a heavy hit or a full volley, and tier 3 an alpha strike or the biggest shells. Tune them on the hidden page after playing.

## Online and offline

The host (or the offline game) decides every fact. `URobotCombatSubsystem::CreditSupers` reports the dealt damage, the same figure as the "Damage dealt" statistic, after armour. `DestroyPart`, the cockpit break, `HurtPilot` and `DestroyRobot` report parts and kills; `ARobotWar::TickPoints` reports points. A person playing on the host's machine is told directly. A person playing online gets:

- `ClientDamageDealt(Victim, Total, PartLeft)`: unreliable, at most 15 times a second per enemy, with the running total and the health left on the part the latest hit landed on (0-250, 255 for none). A lost update is made good by the next one; a smaller total means a new battle on the host.
- `ClientHeavyHit(Victim, Total, PartLeft, Share, Amount)`: reliable, at once, for a hit that took a fifth of a part or more. It carries the same total, so the flash never lands before its damage; the pilot's own `BigHit` decides whether it flashes.
- `ClientHitEvent(Kind, Count, Victim, Name)`: reliable, one per fact. `Kind` is an `ERobotHitEvent`, so new kinds go at the end of the enum.

Bursts are judged where the count is drawn, from the hits as they arrive, in real time. Engage, Victory and Defeat come from the match state each machine already has. Kill runs, streaks, the first kill and payback start again with every battle (`ARobotDuelGameMode::ClearBattle`); a person keeps them through respawns, a bot by its team and name.

## Tests

`RobotDuel.HitFeedback.*` in `RobotHitCalloutsTest.cpp`: the count (hold, fade, revival, restart), the burst tiers, kill runs and streak tiers, holding the line, the hidden rows (ranges, steps, the counter placement) and that every line the game can ask for is on disk and short.
