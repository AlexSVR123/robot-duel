# DUEL-003 TeamCity diagnostics

This file is a no-game-code marker so TeamCity can check the current `main`
tree on a `feature/*` branch. The Editor/tests pipeline does not run on `main`
itself.

- Baseline branch: `feature/duel-003-diagnostics-baseline`
- Parent: `3be612871837dff225b48a16ea870cf7b953de9f` (PR #66)
- PR under diagnosis: #67 (`feature/duel-003-shop-localization`)

Do not merge this branch.

## Catalog-only group (`feature/duel-003-diagnostics-catalog`)

Parent: `1b7ee48` (TeamCity build 526 SUCCESS).

This commit copies the PR #67 Russian catalog and allows `not yet` → «Не собрано»
in the case check. Game C++, HUD, `LocalizeGear`, and new locale assertions are
unchanged. Goal: see whether the larger dictionary alone makes Editor/Shipping
or `RobotDuel.*` fail.
