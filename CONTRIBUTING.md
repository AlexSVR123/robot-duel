# Contributing

Use GitHub Issues for bugs and proposals, and pull requests for changes. Start from `main`, create a focused branch, and describe the player-visible problem, resulting behaviour and how you checked it. Discuss a large system or map rewrite before starting it so parallel work does not overwrite another contributor.

## Source guide

| Area | Starting points |
| --- | --- |
| Rules, presets, economy data | `Content/Data/RobotDuelData.json`, `RobotDuelDataSubsystem` |
| Robot movement, aiming, parts | `RobotPawn`, `RobotPlayerController`, `RobotAimZoom` |
| Legs, walking, leg armour | `RobotGait`, `RobotLegFit`, `RobotTread`; read [docs/ROBOT_ANIMATION.md](docs/ROBOT_ANIMATION.md) before you design or change a robot |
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
