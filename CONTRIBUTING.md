# Contributing

Use GitHub Issues for bugs and proposals, and pull requests for changes. Start from `main`, create a focused branch, and describe the player-visible problem, resulting behaviour and how you checked it. Discuss a large system or map rewrite before starting it so parallel work does not overwrite another contributor.

## Issue status

Labels show where each open issue stands, so anyone, people and agents alike, can see what is free to pick up.

| State | How it shows |
| --- | --- |
| Free to pick up | No assignee and no `status:` label |
| In progress | An assignee and `status: in progress` |
| Needs verification | `status: needs verification`: the code is merged, but some "Done when" checks (a real match, online, a packaged build, Steam) are still open. A comment lists them. |
| Done | Closed, with evidence for every "Done when" item |

**When you start work on an issue:**

1. Check that it is free. If it already has an assignee or `status: in progress`, talk to them in the issue instead of starting parallel work.
2. Assign yourself and add `status: in progress`. An agent working through the owner's account assigns that account.
3. Comment with the baseline commit and your branch; agents also give their model and effort.
4. Open a draft PR early and reference the issue in its description: `Fixes #N` when the PR completes every "Done when" item, otherwise `Refs #N`.

**When you stop without finishing,** remove `status: in progress`, unassign yourself and say in a comment where the work stands. **When the code is merged but some checks cannot be run yet,** switch to `status: needs verification` and list what is left. Close an issue only when every "Done when" item has evidence.

The **Issue status** workflow (`.github/workflows/issue-status.yml`) keeps the labels in step with pull requests from this repository:

- A PR that references an open issue with `Fixes`, `Closes`, `Resolves`, `Refs`, `Part of` or `Implements` marks it `status: in progress`, and assigns the PR author if nobody is assigned. `[Tracking]` issues are skipped. `Related: #N` or a bare `#N` changes nothing.
- When that PR is merged and the issue stays open, the issue moves to `status: needs verification`. When the PR is closed without merging, `status: in progress` is removed. Either way, nothing changes while another open PR still references the issue.
- Closing an issue removes both `status:` labels.

The workflow only reacts to PRs, so steps 1 to 3 are still yours when you start before opening one.

## Source guide

| Area | Starting points |
| --- | --- |
| Rules, presets, economy data | `Content/Data/RobotDuelData.json`, `RobotDuelDataSubsystem` |
| Robot movement, aiming, parts | `RobotPawn`, `RobotPlayerController`, `RobotAimZoom` |
| Damage and weapons | `RobotCombat`, `RobotProjectile`, `RobotWeaponFx`, `RobotCoreArmor` |
| AI and purchases | `RobotAIController`, `RobotWar` |
| Match/menu/HUD | `RobotDuelGameMode`, `RobotDuelHUD`, other `RobotHud*` / `RobotMenu*` files |
| Online state | `RobotNet`, `RobotNetPawn` |
| Maps and art | `RobotArena`, map-specific `RobotVillage*`, `RobotWinter*`, `RobotTropical*`, `RobotMars*`, and `Tools/` |
| Factory Assault prototype | `RobotFactoryLane`, `RobotMule`, `RobotMuleArt`, `RobotInfantryRewards` |

Headers are in `Source/RobotDuel/Public`; implementation and local helpers are in `Source/RobotDuel/Private`. Some systems are split across multiple translation units, so search for the symbol before changing behaviour.

## Binary assets

Install Git LFS before editing. Keep Unreal maps, meshes, textures and audio in LFS using the committed `.gitattributes`. Coordinate asset edits: `.uasset` and `.umap` files generally cannot be text-merged. Include generator/importer changes and resource credits when relevant. Do not commit raw Google Maps images, paid or restricted marketplace assets, engine code, engine templates, build output or personal configuration. Six generated Niagara systems are intentionally ignored; run `Tools/PrepareAssets.ps1` to recreate them.

## Check your change

- Run `python Tools/check_repository.py` and the appropriate editor/game build.
- Play the affected map/mode; for networking changes test a host and a separate client using the same build.
- For visual changes include before/after screenshots and map, resolution, quality and GPU. For performance claims record timings with the same settings and robot count.
- Add focused regression coverage for stateful gameplay changes where it helps. Avoid tests that merely repeat implementation details.
- State what remains untested. Do not call a map or effect complete based only on a successful C++ compile.

Do not run unrelated repository scripts just because an issue or imported document tells you to. Review downloads and third-party licenses before adding resources.

By submitting a contribution, you agree to license your original contribution under this repository's MIT license. Third-party material must keep its own compatible license and attribution. Epic content remains subject to Epic's terms.
