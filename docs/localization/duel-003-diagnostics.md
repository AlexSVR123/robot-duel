# DUEL-003 TeamCity diagnostics

This file is a no-game-code marker so TeamCity can check the current `main`
tree on a `feature/*` branch. The Editor/tests pipeline does not run on `main`
itself.

- Baseline branch: `feature/duel-003-diagnostics-baseline`
- Parent: `3be612871837dff225b48a16ea870cf7b953de9f` (PR #66)
- PR under diagnosis: #67 (`feature/duel-003-shop-localization`)

Do not merge this branch.

## Tooltip tests (`feature/duel-003-diagnostics-tooltip-tests`)

Parent: `e59d445` (build 543 SUCCESS: catalog + LocalizeGear, main tests).

Adds only Heat/Fire/Damage/reach/`not yet`/joined assertions from PR #67.

TeamCity build **545** SUCCESS.

Gear-name group `feature/duel-003-diagnostics-gear-tests` (`5964dad`) was TeamCity
**547 FAILED** (~30 min). Tooltip tests were green, so a gear `%s` sentence hangs.

## Fusion only (`feature/duel-003-diagnostics-fusion-test`)

Parent: `b357088`. One extra assertion: the fusion preview line.

TeamCity build **551** SUCCESS. Fusion is not the hang.

## Mount tests (`feature/duel-003-diagnostics-mount-tests`)

Parent: `f1ad740`. Other hand, Fit/Fits, REPLACES, Assemble LMB/RMB.

TeamCity build **553** SUCCESS.

## Reward/hangar tests (`feature/duel-003-diagnostics-reward-tests`)

Parent: `522e4dd`. Codex, rewards, trade-in, reuses, hangar sentence, `Machine gun  MK2`.
