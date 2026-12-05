# Robot Duel

A work-in-progress C++ mech combat game for **Unreal Engine 5.8**. Build a modular robot, fight alongside humans or AI, earn credits, and combine weapons into stronger fusion builds.

![Village in autumn](docs/images/village.png)

## What is here

- Duels, team battles, AI spectator modes, shops, individual wallets, upgrades and fusion recipes.
- Locational damage, breakable armour, ballistics, weapon heat, drones, explosions and Niagara effects.
- Arena and larger procedural maps: Village/Alesino, Frostpeak Pass, Coral Cove, Mars and others.
- IP/Steam networking code. This is an experimental game, with known performance and multiplayer limitations.
- An isolated **Factory Assault** prototype: two factories send small MULE infantry robots down one lane toward enemy headquarters. Its reward-distribution helper is implemented; pilot economy and multiplayer integration are still pending. Open `/Game/FactoryAssault/FoundryLane` to try it in the editor.

## Get the complete project

Install [Git LFS](https://git-lfs.com/) **before cloning**. Game resources are about 2.6 GB, in addition to the engine and build cache.

```powershell
git lfs install
git clone https://github.com/AlexSVR123/robot-duel.git
cd robot-duel
git lfs pull
git lfs fsck
```

GitHub's ordinary **Download ZIP** may contain LFS pointers instead of game resources. Use the commands above. There is no Unreal Engine installation in this repository.

## Build and run on Windows

1. Install **Unreal Engine 5.8** through the Epic Games Launcher.
2. Install **Visual Studio 2022** with **Game development with C++**, **Desktop development with C++**, and a Windows 10/11 SDK supported by that engine installation.
3. Open PowerShell in the cloned folder and run:

```powershell
$env:UE_ROOT = 'C:\Program Files\Epic Games\UE_5.8'
powershell -NoProfile -ExecutionPolicy Bypass -File .\Tools\Build.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File .\Tools\PrepareAssets.ps1
& "$env:UE_ROOT\Engine\Binaries\Win64\UnrealEditor.exe" "$PWD\RobotDuel.uproject" -nosteam
```

The first build and shader compilation can take a while. Close the editor before rebuilding C++ code. `PrepareAssets.ps1` recreates six Niagara systems from templates in **your own installed engine**; run it before playing or packaging a fresh clone. Textures, map meshes, materials, audio and the Arena entry level are included, so you do not need to create an empty map or re-download the art.

Press **Play** in the editor, then choose the map, mode and loadout in the main menu. For an IP match use `-nosteam` on both machines and the **same game build**. Steam currently uses Valve's development test App ID 480; this is not a published Steam release.

Package a Windows build:

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File .\Tools\Package.ps1
```

The result is written under the ignored `Releases/Windows` folder. [Detailed setup and troubleshooting](docs/BUILDING.md).

## Controls

| Input | Action |
| --- | --- |
| W / A / S / D | Move |
| Mouse | Aim / camera |
| LMB / RMB | Left / right arm weapons |
| Space | Shoulder weapons |
| Shift | Zoom: hold by default; with **Settings → Zoom levels** 2 or 3, each press steps 2.5x → 4x → 6x → normal |
| Y (hold) | Auto aim in Hold mode; Always mode acquires without holding a key |
| Q / E | Previous / next visible enemy while auto aim is enabled |
| R / T | Select the tracked enemy's head/cabin / core |
| F / G | Select the tracked enemy's left / right arm |
| C / V | Select the tracked enemy's left / right leg |
| J | Superpower |
| K | Cockpit view / chase camera, unless the host locked cockpit view |
| N or mouse wheel button (hold) | Look around; the guns stay on target |
| B | Shop or hangar when available |
| Z / X | Sidestep in Classic steering, if the legs support it |
| Esc | Settings; **Leave match** there asks for a confirmation |
| Tab (hold) | Table of every pilot's place in the match so far |
| M | Leave the match (asks for a confirmation) |

The thirteen pilot bindings from Y through B above are defaults. Change them in
**Settings → Auto aim → Configure...** (the **Auto aim and controls** page); the game displays your configured
keys in pilot/shop hints. Auto aim defaults to Off. That page also offers Hold /
Always mode and independent part-selection sensitivity. Conflicting keys are
rejected. The fixed middle-mouse free-look alternative remains available.

Camera and speed controls depend on player/spectator mode; spectator, menu and
lab keys keep their own meanings. Online matches run at normal speed. See
[part targeting](docs/PART_LOCK.md) and the [numbered shop](docs/SHOP_KEYS.md).

## Contribute

Fork the repository, work on a branch and open a pull request. Bug reports, balance tests, readable effects, map art, AI improvements and networking fixes are welcome. Read [CONTRIBUTING.md](CONTRIBUTING.md) for the source map, binary asset workflow and validation expectations.

[Historical development notes](docs/DEVELOPMENT_NOTES.md) contain more detail about individual systems; early sections may describe older builds.

## License and resources

Project-authored code, scripts, documentation, game data and original resources are provided under [MIT](LICENSE), subject to the exceptions in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md). Downloaded art and recorded sounds retain their CC0 licenses. OpenStreetMap data retains ODbL. Unreal Engine and Epic-provided content retain Epic's terms and are not relicensed under MIT.

The Google Maps reference screenshot is deliberately excluded. Village's playable assets and generated layout are included. The engine-derived Niagara systems are rebuilt locally rather than redistributed as editable assets.

Русский: это исходники игры. Для разработки установите Unreal Engine 5.8, Visual Studio с C++ и Git LFS, затем выполните команды сборки выше. Для участия используйте Issues и Pull Requests.
