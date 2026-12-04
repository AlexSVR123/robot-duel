# Player part targeting prototype

Issue: [#114](https://github.com/AlexSVR123/robot-duel/issues/114).

This is an experimental player control, disabled by default. It does not change
weapon damage, spread, heat, prices or AI accuracy. A selected part is an aiming
request; actual muzzle direction, traverse limits and projectile physics still
decide where a shot goes. There is no weapon-range cutoff on selection.

## Try it

1. Open Settings and enable **Part targeting (prototype)**, or enter
   `rd.PartLock 1` in the console. `rd.PartLock 0` forces it off;
   `rd.PartLock -1` follows the saved setting.
2. Start an offline test duel on the proving ground or classic arena.
3. Aim near a visible enemy and hold **T**. The visible major part nearest the
   crosshair is selected. The selectable parts are core, cabin, arms and legs;
   separate guns and armour plates are not additional gesture stops.
4. Move the mouse slowly or moderately in a part's direction on the screen to
   move the selection. Up from a leg leads to the core, then the cabin; a diagonal
   from the core selects a visible arm. Small movements are ignored. One
   deliberate movement causes one transition, rather than running through the
   whole robot.
5. The thin red outline shows the selected part. The existing two-hand diamond
   shows the real guns' aim/readiness. Left/right mouse still fire the two hands.
6. A fast, forceful mouse flick breaks the lock and applies that same movement
   to normal camera look immediately, even while **T** remains held. The part
   outline disappears and the diamond returns to free aim. Release T and press
   it again when looking at the next enemy to acquire that enemy deliberately.
7. Release **T** at any time for normal mouse aiming. The enemy does not get a new indicator
   saying which part is selected.

The prototype outline is a contour of the projected mesh bounds, with individual
spans clipped against scene depth. It is not a pixel-perfect post-process
silhouette of the visible metal surface.

The selection keeps the same part when its robot turns. Obstruction immediately
stops visible tracking and the outline; a brief grace period retains the choice,
not the hidden position. A long loss, destroyed part or invalid target releases
the lock. Release and press the key again to acquire after a forced release.

## Tuning

These are prototype settings, not validated balance targets:

| Console variable | Meaning |
| --- | --- |
| `rd.PartLock` | `-1`: saved setting, `0`: off, `1`: on |
| `rd.PartLock.GesturePixels` | Deliberate gesture threshold in sensitivity-scaled relative mouse travel |
| `rd.PartLock.FlickSpeed` | Minimum net mouse speed for breaking lock, relative counts per real second |
| `rd.PartLock.FlickTravel` | Minimum net travel in the detection window, rejecting small fast jitter |
| `rd.PartLock.FlickWindow` | Short detection window in real seconds, independent of simulation speed |
| `rd.PartLock.FollowSpeed` | Camera follow ceiling in degrees/second, also bounded by the robot's existing traverse rate |
| `rd.PartLock.Grace` | Seconds of lost visibility before release |
| `rd.PartLock.AcquireRadius` | Acquisition radius relative to the smaller screen dimension |

The default gamepad binding is **Right Shoulder** for holding the lock;
the **right stick** supplies
directional gestures with a dead zone. Device feel must be checked on real input
devices; scripted vectors do not establish that it feels good.

Part targeting introduced protocol 2; the current checked shop RPCs use network
protocol **3**. Host and clients must run an identical
updated build; the old protocol is not a supported mixed-version match.

## Diagnostic interpretation

At match end, `PART_LOCK_SUMMARY` records game-time lock exposure, visible
exposure, acquisitions, switches and accepted fire. A discrete discharge counts
once even when it produces multiple pellets; held-beam updates have separate
counters. The contact fraction uses **settled discharges**, with still-flying
rounds reported as pending, so they are not prematurely labelled misses.

`selected_region_hit_fraction` means at least one primary direct contact with
the major region selected at launch. A gun mounted on that arm belongs to the
same region, as does its armour. Splash, burn and chain damage are excluded.
It is not the fraction of damage dealt to bare arm HP. A delayed projectile
keeps its launch selection even after the player changes aim.

`PART_LOCK_PART_DESTROYED` reports time since that part was first selected and
who destroyed it. This is an observed interval, not proof the lock caused the
destruction. A client's own log reports the absence of authority accuracy data;
read the host's log for authoritative shot/contact counts.

## Automated rendered review

Build and run on ASUS, following `AGENTS.md`. Use an isolated authoring worktree
and `D:\Dev\BuildMachine\Start-BuildJob.ps1` for heavy work. Do not run the
rendered review alongside another GPU review or in a CI-owned checkout.

Launch the Development editor/game with a disposable `-RDProfileDir=` and:

```text
-ExecCmds="rd.PartLockReview capture quit" -unattended -nosound
```

Use a real renderer, not `-NullRHI`. The review refuses to start without an
explicit disposable profile directory, and cannot be used as an online match.
It stages actual robots and a collidable wall, calls the same runtime targeting
functions as the pilot, and writes a unique run under `Saved/PartLockReview/`.
`latest.txt` points to that run. `checks.txt` records individual outcomes and
the completion line; requested PNGs must also exist before the review reports
success. The review restores the CVar values it changed on completion or abort.

Scenarios include disabled baseline, a scripted T press through the engine's
real key state, initial leg selection, deliberate up and
diagonal gestures, jitter, retained identity through movement and turns, close
approach, a real obstruction, grace recovery and expiry, destroyed part, release,
focus-loss key flushing, a fast flick with immediate free-camera turning, and
fresh-press requirements after that flick. The flick fixture contrasts distributed
300-count/second selection motion with a rapid 180-count input packet.
Camera/weapon limits are checked in the native
runtime where possible. Read the recorded outcomes; this list is a test plan,
not a statement that a build has passed.

The runtime telemetry fixture fires one real pulse-laser discharge and one
travelling MG discharge. Only that MG fixture temporarily suppresses random
spread to make attribution repeatable. It switches from arm to core before the
MG projectile impacts, checks pending/settled bookkeeping and launch-selection
attribution, then destroys the arm through the normal damage path. These are
hook/correlation checks, not a measurement of player accuracy or disarming power.

## Checks requiring the owner

The following are not established by a successful compile, a native test or
scripted screenshots. Record the exact build and outcome when trying them:

- **Physical mouse:** acquire while moving and firing; select a leg, core,
  cabin and either arm; make tiny corrections; reverse a gesture quickly; check
  that the view is comfortable and the game does not switch parts by accident.
  Make a rapid turn while holding T: the lock should break immediately, leaving
  you free to look at another enemy; a release and fresh press must acquire it.
  Check that moderate selection motion does not cause an unwanted release.
- **Field of view and zoom:** repeat in cockpit and chase views, unzoomed and
  at the supported zoom levels. Check small distant robots, 1280x720 and
  1920x1080, and non-default Windows scaling.
- **Input lifecycle:** release T while firing; open/close shop or settings with
  T held; Alt-Tab; die and respawn; change maps or robot. A swallowed release must
  not leave the next robot aiming or firing on its own.
- **Gamepad:** hold the target button and make deliberate right-stick gestures;
  return the stick to neutral and repeat. Check stick drift and ordinary free look.
- **Host and separate client:** use the same build, aim at different major parts
  and fire both hands. Compare remote torso/gun orientation, real impacts,
  obstruction handling and part destruction. Repeat with latency/loss if available.
- **Fairness and fun:** compare new and experienced players using the same
  loadouts. Does deliberate disarming create a useful opportunity, and does
  aiming at the core remain sensible in other situations? Do players choose
  another match? A hit percentage alone does not answer these questions.

## Validation record

Implementation and validation are in progress. Populate the PR with exact-commit
ASUS build/test links, the review's completion line and inspected images. Keep
unexecuted physical-input, FOV and network checks explicitly unverified.
