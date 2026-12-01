# Building Robot Duel

## Prerequisites

The maintained target is Windows x64 with Unreal Engine 5.8 installed separately through Epic. Visual Studio needs the C++ game and desktop workloads and the toolchain/SDK recommended by the installed engine. Other platforms are not validated.

Install Git LFS, clone the repository, and run `git lfs pull`. A `.uasset` beginning with `version https://git-lfs.github.com/spec/v1` is a pointer, not the asset: finish the LFS download before opening the project.

Set `UE_ROOT` to the engine folder, then run `Tools/Build.ps1` followed by `Tools/PrepareAssets.ps1`. The latter launches UnrealEditor with an offscreen empty world and waits for three authoring completion markers plus all six output assets. It requires the editor build, the supplied fire atlases and materials, and the engine's enabled Niagara plugin. It does not need the raw asset downloads in Saved.

If PowerShell script execution is blocked, invoke these local scripts with `powershell -NoProfile -ExecutionPolicy Bypass -File ...` as in the README; no machine-wide policy change is needed.

## Targets

```powershell
.\Tools\Build.ps1 -Target RobotDuelEditor -Configuration Development
.\Tools\Build.ps1 -Target RobotDuel -Configuration Shipping
.\Tools\PrepareAssets.ps1
.\Tools\Package.ps1
```

`Build.ps1` defaults to two compiler actions at a time to keep memory use reasonable; change `-MaxParallelActions` on a larger machine. Unreal regenerates Intermediate, Binaries, DerivedDataCache and Saved locally. They are never versioned.

`Package.ps1` builds editor code, authors missing effects, then uses BuildCookRun for Win64 Shipping, cook, pak/IoStore and staging. Default output: `Releases/Windows`; use `-OutputDirectory` to choose another folder. A packaged game is separate from this source repository. A release ZIP must contain the full packaged directory, not just its EXE.

## Playing and diagnostics

`Content/Maps/Arena.umap` is the entry level. The game mode creates the chosen battlefield at runtime. Open the project, wait for shaders, then press Play to reach the menu. Factory Assault is separate: open `Content/FactoryAssault/FoundryLane.umap` and press Play.

For direct IP networking launch both peers with `-nosteam`. Host with **Host by IP**; join with `host:7777`. Public hosting requires UDP 7777 to reach the host. Both peers must have the same build. Do not publish your home IP, router credentials or personal settings in issues or commits.

For reproducible reports include the commit, map, mode, team size, graphics settings, GPU and precise steps. Review `Saved/Logs`, `Saved/Diagnostics` and `Saved/Crashes` locally, and attach only the relevant, redacted excerpt. These directories can include personal paths, addresses and settings.

## Resource authoring

Imported game assets are already in Content. Map-specific generators and importers are in `Tools/Alesino`, `Tools/Winter`, `Tools/Tropical` and `Tools/Mars`. They can require extra Python libraries and the original downloads under Saved. They are optional tools for rebuilding art, not prerequisites for normal C++ development. `Tools/export_data.js` is a historical browser-prototype data importer; the prototype HTML is not required to build this game.

The user-supplied satellite reference is not distributed. `Tools/Alesino/layout.py` can regenerate the layout without it; the optional overlay command needs a legally obtained local reference image. OpenStreetMap extract attribution and ODbL terms are recorded in THIRD_PARTY_NOTICES.

## Validation

Run `python Tools/check_repository.py` before a pull request, build the editor after C++ changes, and test the affected mode. CI checks repository hygiene and Python/JSON syntax without downloading LFS assets or installing Unreal. A green CI check is not an engine compilation or playtest.

The publication baseline was built as Development Editor and Win64 Shipping, cooked, and smoke-tested on Village in packaged 5v5 AI mode on 2026-12-01. This does not claim every mode or multiplayer combination has been tested.
