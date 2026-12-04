# Saved pilot profile

The game keeps one profile per player: experience and rank, unlocked frames and tokens, codex entries, mastery counts, contract progress, equipped cosmetics and the garage robots. Code: `RobotProfile.h` / `RobotProfile.cpp`; test: `RobotDuel.Profile.SaveLoad`.

Nothing in the profile may change a robot's numbers in a match. It is loaded and saved only on the player's own PC, is never replicated, and a host cannot write a client's profile.

Mastery (`gunMastery`, `frameMastery`, `gunKills`, `frameKills`), equipped cosmetics (`cosmetics`) and granted items (`unlocked`) are described in [COSMETICS.md](COSMETICS.md). The profile never decides whether a paid cosmetic is owned: Steam does.

The garage (`garage`, `garageNext`: robots of the pilot's own with a name, a look, a record and a saved build) is described in [GARAGE.md](GARAGE.md).

## Where it is

`%LOCALAPPDATA%\RobotDuel\Profiles\<account>\`

| File | Meaning |
| --- | --- |
| `profile.json` | the profile |
| `profile.bak.json` | the save before the last one; used when `profile.json` is missing or damaged |
| `profile.corrupt.json` | a copy of the last damaged `profile.json`, for support |

`<account>` is the 64-bit Steam ID when Steam is signed in, otherwise `local` (offline and by-IP play). The first time a Steam account plays on a PC that only has a `local` profile, that profile is copied to the account.

The folder is the same for every build and install path, so a reinstall and the demo find the same profile. `-RDProfileDir=<folder>` moves the root, and `-UserDir=<folder>` moves it to `<folder>\Profiles`; use one of them for test runs and for a second instance on the same PC.

In a Development build, the console command `rd.Profile` prints the profile and its folder, and `rd.Profile xp 100` adds experience and saves.

## Versions

`profile.json` has a `version`. To add an optional field, read and write it in `FRobotProfile`; no version change is needed, and older builds keep fields they do not know. To change what an existing field means, raise `FRobotProfile::CurrentVersion` and add a step to `Migrations` in `RobotProfile.cpp`.

| Version | Change |
| --- | --- |
| 1 | the first saved profile |
| 2 | the garage (`garage`, `garageNext`). Nothing in a version 1 file changes meaning: the step only raises the version, and the pilot's `cosmetics` stay as they were. A new garage robot starts in what the pilot wears on its frame and guns. Test: `RobotDuel.Profile.Garage`. |

An older build that reads a version 2 file keeps the garage as a field it does not know, and writes it back unchanged.

## Steam Cloud

The profile uses Steam Auto-Cloud, which needs no game code. It is set up in Steamworks under Application, Steam Cloud, once the game has its own App ID (the project still uses the test ID 480, so this is not configured or tested yet):

- Root: `WinAppDataLocal`
- Subdirectory: `RobotDuel/Profiles/{64BitSteamID}`
- Pattern: `profile*.json`, not recursive
- For the demo, set the demo's shared cloud App ID to the full game so progress carries over on another PC as well.
