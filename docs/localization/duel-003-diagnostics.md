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

TeamCity build **528** SUCCESS (~2 minutes). The catalog is not the hang.

## Catalog + locale tests (`feature/duel-003-diagnostics-tests`)

Parent: `1b7ee48` (build 526 SUCCESS).

PR `ru.json`, `not yet` case exception, and the new `RobotDuel.Locale.Dynamic`
assertions. No `LocalizeGear`, no HUD, no `RobotNames.cpp`. Expected: a fast
`TestEqual` failure if those assertions need `LocalizeGear` / case-sensitive
matching; a 30-minute FAILED if the new tests themselves hang.

TeamCity build **529** FAILED (~28 minutes from start, same window as PR #67
builds 519/521/523). Catalog alone was green, so the new locale assertions
plus the main matcher are enough to miss the 30-minute automation budget.

## LocalizeGear + templates (`feature/duel-003-diagnostics-localizegear`)

Parent: `1b7ee48` (build 526 SUCCESS).

Catalog, new locale assertions, and PR `RobotLocale.cpp` (`LocalizeGear`,
`GearLower`, case-sensitive `StartsWith`/`Contains`). No HUD, no `RobotNames.cpp`.

TeamCity build **531** ended as GitHub `error` at ~22 minutes (not the 30-minute
`failure` of build 529). Retrying the same tree; no game-code change.
