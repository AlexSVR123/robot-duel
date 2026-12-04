# Saved pilot profile

The game keeps one profile per player: experience and rank, codex entries, mastery counts, contract progress, the bot campaign run and records, equipped cosmetics and the garage robots. Code: `RobotProfile.h` / `RobotProfile.cpp`; test: `RobotDuel.Profile.SaveLoad`.

The profile is loaded and saved only on the player's own PC, is never replicated, and a host cannot write a client's profile.

Mastery (`gunMastery`, `frameMastery`, `gunKills`, `frameKills`), equipped cosmetics (`cosmetics`) and granted items (`unlocked`) are described in [COSMETICS.md](COSMETICS.md). The profile never decides whether a paid cosmetic is owned: Steam does.

The garage (`garage`, `garageNext`: robots of the pilot's own with a name, a look, a record and a saved build) is described in [GARAGE.md](GARAGE.md).

The bot campaign's run in progress (`campaignRun`) and its records (`campaigns`) are described in [CAMPAIGN.md](CAMPAIGN.md). A run is the one thing in the profile that holds a robot's state, and only the campaign reads it: a fight gets a copy when it starts, and the run is removed when it ends.

## Power stays inside the match

This is a project rule for every feature: **everything that changes a robot's numbers resets, and everything that is stored never changes them.** The owner decided it on 4 December 2026 ([#13](https://github.com/AlexSVR123/robot-duel/issues/13)), from the [progression analysis](https://claude.ai/artifact/XKTuH1gYzF914H6RNPiZAA).

- In a match against people every robot starts on basic gear and `startCredits`. Credits, guns, fusions, MK levels, salvage and perks reset when the match ends.
- Nothing saved in the profile and nothing sold may change a robot's numbers in a match against people.
- No loot boxes, timers, expiring rewards, or in-game currency bought with money.

| What | How long it lives | Changes power against people |
| --- | --- | --- |
| Credits, guns, fusions, modules, MK levels, perks, salvage | One match | Yes: that is the game |
| A robot on a bot campaign run: its guns, MK levels, fusions, damage and credits ([#132](https://github.com/AlexSVR123/robot-duel/issues/132)) | One run of several fights against bots, cleared when it ends; only the campaign reads it | No: there are no people in it |
| The garage: named robots, their look, their record of matches and wins, marks on the hull ([#131](https://github.com/AlexSVR123/robot-duel/issues/131)) | Always | No |
| Saved builds: a plan of purchases and fusions for quick buying in a match | Always | No: it saves clicks, not credits |
| Rank, mastery, codex, contracts, cosmetics | Always | No |
| Gear grades from Common to Legendary | Never the player's: bots in contracts and the host handicap only | No |

Test every new idea with one question: **would a veteran be stronger than a newcomer in the first second of a match against people?** If yes, the idea goes into the bot campaign or is rejected.

All 13 frames are open from the start ([#13](https://github.com/AlexSVR123/robot-duel/issues/13), [#17](https://github.com/AlexSVR123/robot-duel/issues/17)): a frame lock would be the one place where the profile limits a choice in a match against people. Older builds wrote `frames` and `tokens` for unlocking frames. This build does not read them; a profile that has them loads, and they are written back untouched like any other field this build does not know.

### The check

`Tools/check_repository.py` guards the rule on every push, in the GitHub source check and in the ASUS light branch check. It reads source text only, so it needs no Unreal build. It fails when:

1. A file that is not in `PROFILE_USERS` names `RobotProfile.h` or one of its types (`FRobotProfile`, `FRobotProfileStore`, `URobotProfileSubsystem`, `ERobotProfileLoad`). Comments and strings do not count. The list holds the files that use the profile for progress and display today: the profile itself, rewards and rank, mastery, codex, contracts, cosmetics, the bot campaign and garage, gun wear, the hangar page and lobby seats by rank, with their tests.
2. A file that decides a fight is put into `PROFILE_USERS`. `FIGHT_FILES` names them: damage, armour and guns; aiming, range and heat; shop and economy; AI; robots, input and network state; match rules (`RobotDuelGameMode`, `RobotDuelData`, `RobotWar`, `RobotCombat`, `RobotProjectile`, `RobotAIController`, `RobotWeaponThermal` and the rest).
3. A file that decides a fight calls a function of a `PROFILE_USERS` file that reads the profile, directly or through helpers in the listed files, unless the function is a bridge in `PROFILE_BRIDGES`. Each bridge says what it hands over. Core bridges are: `ARobotDuelGameMode::AwardLocalPlayer` adds a finished match to the profile; `ARobotPlayerController::PilotRank` gives the rank shown beside a name and used to seat players; `FRobotCodex::Observe` notes the guns the local robot built; `FRobotCosmetics::LocalWorn` gives the cosmetic slots this PC wears; and, for bot campaign fights only, `ARobotDuelGameMode::FinishCampaignFight` gives the run the robot a won fight left, or ends and pays the run, and `ARobotDuelGameMode::EndCampaign` settles a campaign fight left before its end as lost. A campaign fight starts from a copy of the run taken on the campaign page (`ARobotDuelGameMode::StartCampaignFight`), so the war itself never reads the profile.

The garage adds four display and bookkeeping bridges:

- `FRobotGarage::Observe` caches the selected robot's name and purchase plan for display, observes purchases and records a finished match. It changes no fighting numbers and buys nothing.
- `FRobotGarage::LocalRobot` supplies the local garage id for choosing a look.
- `FRobotGarage::LocalPlate` supplies a name and cosmetic kill marks.
- `FRobotGarage::StepClient` steps through garage names and existing presets in the client lobby, sending the chosen preset, name and cosmetic marks to the host. It sends no saved gear.

To add something that is stored:

1. Answer the one question above.
2. Keep the code that reads the profile in its own files and add them to `PROFILE_USERS` with a reason. A header forward-declares `struct FRobotProfile;`; only a `.cpp` includes `RobotProfile.h`.
3. If a file that decides a fight has to call it, for example the shop pointing at the next step of a saved build, add the function to `PROFILE_BRIDGES` with what it hands over. A bridge hands over a look, a name, a rank or a plan, never a number a robot fights with. A bot campaign function that sets up a run's robot says in its reason that it runs only for campaign fights against bots.

The check follows calls by name. It does not see a read behind a function pointer, a delegate or a timer, so the review of a new bridge still matters.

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

`profile.json` has a `version`. To add an optional field, read and write it in `FRobotProfile`; no version change is needed, and older builds keep fields they do not know. To retire a field, stop reading and writing it: files that have it keep it as a field this build does not know, as `frames` and `tokens` are kept. To change what an existing field means, raise `FRobotProfile::CurrentVersion` and add a step to `Migrations` in `RobotProfile.cpp`.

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
