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

**Claim an issue before you write any code**, not when you open the PR; by then someone else may have started too.

1. Check that it is free. If it already has an assignee or `status: in progress`, or a comment says someone started, talk to them in the issue instead of starting parallel work.
2. Assign yourself. The workflow adds `status: in progress`; adding the label by hand assigns you instead. An agent working through the owner's account assigns that account.
3. Comment that you started, with the baseline commit and your branch; agents also give their model and effort and where they run (thread or session). Every agent here uses the same GitHub account, so this comment is what tells two agents apart.
4. Open a draft PR early and reference the issue in its description: `Fixes #N` when the PR completes every "Done when" item, otherwise `Refs #N`.

**When you stop without finishing,** unassign yourself and say in a comment where the work stands; the label goes with the last assignee. **When the code is merged but some checks cannot be run yet,** switch to `status: needs verification` and list what is left. Close an issue only when every "Done when" item has evidence.

The **Issue status** workflow (`.github/workflows/issue-status.yml`) keeps the labels honest:

- Assigning someone to an open issue adds `status: in progress`. Removing the last assignee removes it, unless an open PR still references the issue.
- A PR from this repository that references an open issue with `Fixes`, `Closes`, `Resolves`, `Refs`, `Part of` or `Implements` also marks it in progress, and assigns the PR author if nobody is assigned. `[Tracking]` issues are skipped. `Related: #N`, a bare `#N`, and anything inside code spans, code blocks or HTML comments change nothing.
- If that issue was already in progress in another open PR, or assigned to someone else, the workflow warns on the new PR.
- When the PR is merged and the issue stays open, the issue moves to `status: needs verification`. When the PR is closed without merging, `status: in progress` is removed. Either way, nothing changes while another open PR still references the issue.
- Closing an issue removes both `status:` labels.

## Power stays inside the match

A project rule that every change keeps: **everything that changes a robot's numbers resets, and everything that is stored never changes them.** In a match against people every robot starts on basic gear and `startCredits`, and nothing saved in the profile and nothing sold may change its numbers. Before you add anything that is stored between matches or sold, ask: would a veteran be stronger than a newcomer in the first second of a match against people? If yes, it goes into the bot campaign or is rejected.

[docs/PROFILE.md](docs/PROFILE.md) has the table of what is stored and what resets, and how to add a file that reads the profile. `python Tools/check_repository.py` fails when a file outside its list names the profile, or when combat, shop, AI, projectile, heat or match-rule code starts to read it.

## Source guide

| Area | Starting points |
| --- | --- |
| Rules, presets, economy data | `Content/Data/RobotDuelData.json`, `RobotDuelDataSubsystem` |
| Robot movement, aiming, parts | `RobotPawn`, `RobotPlayerController`, `RobotAimZoom` |
| Legs, knees, walking, leg armour, room for the hips under the hull | `RobotGait`, `RobotLegFit`, `RobotTread`; read [docs/ROBOT_ANIMATION.md](docs/ROBOT_ANIMATION.md) before you design or change a robot |
| Damage and weapons | `RobotCombat`, `RobotProjectile`, `RobotWeaponFx`, `RobotCoreArmor` |
| AI and purchases | `RobotAIController`, `RobotWar` |
| Match/menu/HUD | `RobotDuelGameMode`, `RobotDuelHUD`, other `RobotHud*` / `RobotMenu*` files; `RobotLeaveAsk` (leaving a match always asks first) |
| Results table and match experience: score, activity, awards, insignia | `RobotMatchStats`, `RobotMatchScore`, `RobotMatchTableHUD`, `RobotInsignia`, `RobotRewards`; [docs/MATCH_RESULTS.md](docs/MATCH_RESULTS.md), [docs/EXPERIENCE.md](docs/EXPERIENCE.md), `Tools/xp_sim.py` |
| Profile, contracts, bot campaign | `RobotProfile`, `RobotContracts`, `RobotCampaign`; [docs/PROFILE.md](docs/PROFILE.md), [docs/CONTRACTS.md](docs/CONTRACTS.md), [docs/CAMPAIGN.md](docs/CAMPAIGN.md) |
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
