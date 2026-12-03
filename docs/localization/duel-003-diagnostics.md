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

## Gear-name tests (`feature/duel-003-diagnostics-gear-tests`)

Parent: `b357088` (build 545 SUCCESS). Adds `LocalizeGear` `%s` sentences: fusion,
mounts, assemble, rewards, hangar sentence, `Machine gun  MK2`. No Format/TrLine.
