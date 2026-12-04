# Mastery and cosmetics

Two things that last between matches and never change a robot's numbers: mastery of each gun and frame, and the looks a pilot wears. Every pilot still starts every match on the same basic gear.

## Mastery

Code: `RobotMastery.h` / `RobotMastery.cpp`; test `RobotDuel.Profile.Mastery`.

Each gun and each frame collects the damage its pilot dealt with it and the kills they made with it, over the whole career. Points are `damage + kills x mastery.killPoints`. The thresholds in `mastery.gun` and `mastery.frame` of `Content/Data/RobotDuelData.json` turn points into levels; the number of thresholds is the top level (five), and `mastery.levelNames` names them. The thresholds in the file are a first guess and have not been tuned against real play.

Saved in the pilot profile (see [PROFILE.md](PROFILE.md)): `gunMastery` and `frameMastery` hold damage, `gunKills` and `frameKills` hold kills. Levels are worked out from them each time, so changing a threshold in the data changes levels at once.

### What counts

- A gun gets the damage and kills of its own shots: `FRobotGunCredit` is placed round the shot's resolution (`URobotCombatSubsystem::Hitscan`, `ArcChain`, `ARobotProjectile::Tick`) and adds what the robot's tally gained to the gun that fired.
- A frame gets everything the robot did while it was that frame. When a Salvage war refit changes the frame, `ARobotPawn::InheritTallies` banks the old frame's share first.
- Fire that keeps burning after the hit, drones, cluster bomblets, rams and superpowers count for the frame only, not for a gun.
- Damage to your own team counts for nothing (the game deals none).

### When it is saved

With experience, when the match ends, on the person's own PC: `ARobotDuelGameMode::AwardLocalPlayer` calls `FRobotMastery::Award`. Host, offline player and client all do this for themselves. The host keeps the tallies and sends each pilot only their own (`ARobotPawn::NetMastery`, owner only, at most twice a second); a client reads them one second after the match ends. Nothing is saved in watch mode, in training, or in scripted review and test runs. Leaving a match early saves no mastery for it, the same as experience.

The results screen shows up to four lines: level-ups and what they unlocked first, then the largest gains.

## Cosmetics

Code: `RobotCosmetics.h` / `RobotCosmetics.cpp` (rules), `RobotLook.cpp` (the robot), `RobotHangarHUD.cpp` (the menu page); test `RobotDuel.Profile.Cosmetics`.

### Slots

| Slot in the profile | Kind of item | What it changes |
| --- | --- | --- |
| `paint:<frame>` | `paint` | frame, trim and plate colours, and a small tint of the team colour |
| `finish:<frame>` | `finish` | metallic and roughness of the painted surfaces; a detail texture on the sculpted frames |
| `gun:<gun>` | `gunSkin` | colour, metallic and roughness of that gun's body |
| `banner` | `banner` | the strip behind the pilot's name |
| `title` | `title` | a few words after the pilot's name |

The profile's `cosmetics` map holds slot to item id. What is worn is decided every time from that map (`FRobotCosmetics::Worn`): an entry only shows while the item exists, fits the slot and is owned. Nothing is deleted from the profile when an item stops being owned.

A garage robot keeps its own `paint`, `finish` and gun slots in its `look` (see [GARAGE.md](GARAGE.md)) and wears them instead of the pilot's, checked by the same rules (`FRobotGarage::Worn`). The banner and title stay the pilot's on every robot.

### An item

One object in `cosmetics.items` of `RobotDuelData.json`, or in a pack file:

```json
{ "id": "paint.veteran", "kind": "paint", "name": "Veteran olive", "desc": "Field green frame and plates.",
  "unlock": { "type": "mastery", "key": "frame", "level": 3 },
  "dark": "#2b3024", "accent": "#d8dcc0", "tile": "#7f8a62" }
```

- `for`: frame ids or gun ids the item fits. Left out, it fits all of them.
- `unlock.type`: `free`; `mastery` (`key` is `frame` or `gun` for the level with the frame or gun it is worn on, `anyFrame` or `anyGun` for that level with any one); `codex` (`key` is a branch id); `rank` (`level` is the rank, 0 = first); `grant` (only when the profile's `unlocked` list names the item, for contracts and events).
- paint: `dark`, `accent`, `tile`, and `primary` with `primaryMix`.
- finish and gunSkin: `metallic`, `roughness`, and for a finish `detail` (a generated texture: `Grain`, `Panels`, `Ribs`), `detailTiling`, `detailAmount`. A gunSkin also has `color`.
- banner: `color`, `color2`, `pattern` (`solid`, `split`, `stripe`, `chevron`, `bars`), `emblem` (a gun id; its icon is the emblem).
- title: `text`.

A new item needs no code. The eight `emblem.codex.*` ids the codex reserved are banners here, each earned by finishing its branch.

### What a cosmetic may not do

A look is applied to a robot that is already built. Every mesh remembers which palette colour it was made with, and a look only changes numbers in the material instances the robot already owns: no mesh, hit zone, draw call or effect is added, moved or removed. On top of that:

- The team colour stays the main colour of the robot. `primaryMix` is cut to `cosmetics.rules.maxPrimaryMix` (0.25) whatever an item asks for.
- The glow of lights and canopies, the team bar and the overhead markers are never changed.
- A saturated body or gun colour must stay `cosmetics.rules.teamHueGuard` degrees of hue away from both team colours, so nobody can wear the other side's colour.
- Roughness may not go under 0.15 (no mirrors), and a banner sits under the team bar, never over it.

`FRobotCosmetics::Readable` checks one item; the test runs it on every item in the data and every pack, so a pack that breaks a rule fails the test. Coordinate changes to these limits with the readability audit (issue 9).

### Earned and paid

Earned items (`free`, `mastery`, `codex`, `rank`, `grant`) are decided from the person's own profile on their own PC.

Paid items come in packs. A pack is one file in `Content/Data/Cosmetics/`:

```json
{ "id": "supporter", "name": "Supporter Pack", "desc": "...", "steamAppId": 0,
  "items": [ { "id": "supporter.paint", "kind": "paint", "name": "Founder's livery", "dark": "#1a1c20" } ] }
```

- `steamAppId` is the App ID of the pack's add-on (DLC) on Steam. While it is 0 the pack is not on sale and nobody owns it. The price is set on Steam; no file in the game holds a price.
- Every item of a pack is locked to the pack when the file is loaded, whatever its `unlock` says, and a pack cannot replace an existing item id.
- A pack item is owned only while Steam reports the add-on as owned by the signed-in account (`ISteamApps::BIsDlcInstalled`, asked in `FRobotCosmetics::Store`). The profile is never asked: a pack item written into `cosmetics` or `unlocked` by hand is not worn, and neither is one after a refund.
- A new pack is a new file. No code, no in-game currency, no random box, no rotating shop and no timer.

`supporter.json` is the first pack: one paint, one finish, one gun skin, one banner and one title. Its colours are placeholders for the owner's art, and its `steamAppId` is 0 until the add-on exists on Steam.

### Online

A client sends the slots it wears to the host once after joining, and again only if they change (`ARobotPlayerController::ServerSetCosmetics`). The host keeps at most 160 entries, drops every id its own data does not have or that does not fit its slot, drops items of a pack that is not on sale, and drops a pack item when Steam tells the host outright that this player has no licence for the add-on (`ISteamUser::UserHasLicenseForApp`). When a person takes a robot (`ARobotPawn::PossessedBy`) the host works out what that robot wears (`FRobotCosmetics::Resolve`) and puts it in the robot's spawn record (`FRobotNetLook`: up to four item ids and one per gun, and a garage robot's name and marks), so every client draws the same robot. Bots wear nothing.

A host cannot grant a paid item: it never tells a client what that client owns. What a host can do is refuse to show one.

## The hangar

Main menu, Hangar. Four tabs: frames, guns, pilot and the garage ([GARAGE.md](GARAGE.md)). The list shows the mastery level of every frame and gun; the panel beside it shows the selected one's damage, kills and progress, and its slots as cards. A card is worn, can be worn, or says how the item is obtained. Clicking a card wears it; clicking the worn card takes it off.

Picking a frame or a gun puts a preset robot that has it on show, dressed in what is worn. The robot chosen for the match is put back when the page is left.

In a Development build:

- `rd.MenuPage 5 [tab]` opens the page (tab 0 frames, 1 guns, 2 pilot, 3 garage).
- `rd.LookPreview paint.veteran,finish.satin,gun.brass` dresses the blue robot on show in those items whatever the profile says. Display only; use it to review art. Change the robot or the map in the match setup to apply it again.

## Cost

A look adds no meshes, materials, draw calls or textures beyond the three generated detail textures the arena already loads. Applying one walks the robot's meshes once, when a person takes the seat. The spawn record grows by the item ids worn (sent once per robot), and the mastery tallies are a few dozen bytes sent to one pilot at most twice a second. Frame time with cosmetics has not been measured against the performance budgets (issue 4) yet.

## Not tested

- Any real Steam add-on: the project still uses the test App ID 480, which has no add-ons. Untested cases: owning the add-on, buying it while the game runs, a refund, Family Sharing, offline mode, and a second account on the same PC.
- The host's licence check. Steam only answers it for players it has authenticated to the host; whether the current Steam session setup does that is not verified. If it does not, the host shows what the client sent, and a modified client could show a paid look it does not own. That would be a look only.
- Online host and client: mastery reaching a client's profile, and one player seeing another's look, banner and title.
- A played match end to end, and a packaged build.
