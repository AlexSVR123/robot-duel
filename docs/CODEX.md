# Fusion codex and weapon icons

## Codex

The codex is a collection goal that adds no strength: a picture of the whole fusion tree that fills in as the pilot builds each fused gun for the first time. Every recipe works in a match from the first minute; the codex only records.

Code: `RobotCodex.h` / `RobotCodex.cpp` (rules and recording), `RobotCodexHUD.cpp` (the page), test `RobotDuel.Profile.Codex`.

### What is saved

The `codex` array of the pilot profile (see [PROFILE.md](PROFILE.md)). An entry is either

- `a+b=result`, a recipe the pilot has used, or
- `result`, a fused gun that was seen on the pilot's robot when the recipe could not be told apart.

A gun counts as built when either form names it. Learning the recipe later replaces the bare id. No profile version change was needed: the field already existed.

### When it is recorded

`FRobotCodex::Observe` runs every frame on the player's own PC, from `ARobotDuelGameMode::Tick` (offline and host) and `TickPresentation` (client). It looks only at the local player's robot. When a fused gun appears on it, the gun is written to the profile and saved at once, so an early quit keeps it. The recipe comes from, in order: the fusion the player just asked the shop for, the two hand guns the robot carried before, the recipe chosen in the duel setup, or the gun's only recipe.

Nothing is recorded for bots, in watch mode, while spectating, in isolated training, or in scripted runs (`FRobotRewards::Blocked`). The profile is never replicated and a host cannot write a client's codex.

New entries of a match are shown on its results screen through `FRobotMatchSummary::NewCodex`.

### Branches and rewards

`codex.branches` in `Content/Data/RobotDuelData.json` groups the 47 fused guns into eight lines, each ending in one tier III gun. Every fused gun must be in exactly one branch (the test checks it). Each branch has a `reward` (a cosmetic reward id such as `emblem.codex.rotary`) and a `rewardName` for display. Each reward is a banner emblem in `cosmetics.items` with the same id, earned by finishing its branch and worn from the Hangar (see [COSMETICS.md](COSMETICS.md)). Whether it is earned is derived from the codex each time and not stored separately.

### Reviewing the page

Main menu, Codex. In a Development build:

- `rd.MenuPage 4` opens the page.
- `rd.CodexPreview <n>` shows it as if the first n recipes were built (display only, no profile is touched); `-1` returns to the real profile.

## Weapon icons

All 63 guns (16 shop guns, 47 fused guns) have their own icon. The icons are painted in code, so the repository holds no image files for them.

- `RobotWeaponIconArt.h` / `.cpp`: each icon is a short list of shapes in a 64 x 64 grid, drawn as distance fields. No engine headers.
- `RobotWeaponIcons.h` / `.cpp`: atlas textures (32, 64 and 128 px cells, painted on first use) and `FRobotWeaponIcons::Draw`, the one call that draws a gun on a Canvas. Styles: colour, mono (tintable) and outline.
- `ARobotDuelHUD::DrawLoadoutIcon` uses them for every gun, so the battle HUD, team cards, shop, fusion tree, results screen and codex share one set.

To add a gun: add a variant to its family function in `RobotWeaponIconArt.cpp` and a row to `Table` (the accent colour is the gun's `col` in the data). The codex test fails if a gun in the data has no icon.

To look at the whole set without the engine, run `Tools\Icons\preview.cmd`. It builds `Tools/Icons/preview.cpp` with the Visual Studio C++ tools and writes `Saved\Icons\icons.bmp`: every icon at 128 px, the small HUD sizes, the mono style and the outline style. In the game, `rd.IconGallery 1` shows the same set.
